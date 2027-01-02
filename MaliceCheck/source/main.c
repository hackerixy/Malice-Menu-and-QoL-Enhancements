/*
 * MaliceCheck v2: read-only diagnostics for Malice Menu on PS5.
 * It never writes to GTA VI memory. Game reads use kernel mdbg_copyout only.
 * The report is written to the first writable path below; every line is flushed.
 */
#include <ps5/kernel.h>
#include <ps5/mdbg.h>

#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/user.h>
#include <unistd.h>

#define TITLE_ID "PPSA01547"
#define CTRL_ADDR 0x9200000000ul
#define PLAYER_PED_ID 0x06b98eb0ul
#define NATIVE_LOCK 0x00001040ul
#define ONACQUIRE_SLOT 0x0a226ec0ul
#define ONACQUIRE 0x0194fbf0ul
#define PAD_SLOT 0x0a346878ul
#define GAME_CLOCK 0x0dc08a38ul
#define LOCAL_PED 0x0dbf8000ul
#define MAX_PROC_BYTES (16u * 1024u * 1024u)
#define MAX_MAP_ENTRIES 4096u

typedef struct { char useless[45]; char message[3075]; } notify_request_t;
int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);
int sceKernelGetAppInfo(pid_t, void *);

static void notify(const char *message)
{
	static notify_request_t request;
	memset(&request, 0, sizeof(request));
	snprintf(request.message, sizeof(request.message), "%s", message);
	(void)sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

static FILE *g_log;
static const char *g_log_path;

__attribute__((format(printf, 1, 2)))
static void say(const char *format, ...)
{
	if (!g_log) return;
	va_list ap;
	va_start(ap, format);
	(void)vfprintf(g_log, format, ap);
	va_end(ap);
	(void)fputc('\n', g_log);
	(void)fflush(g_log);
	(void)fsync(fileno(g_log));
}

static bool open_report(void)
{
	/* Canonical destination requested for the PS5 diagnostic report. */
	static const char *const report_path = "/data/malice-check.log";
	int last_error = 0;
	errno = 0;
	FILE *f = fopen(report_path, "w");
	if (f) {
		g_log = f;
		g_log_path = report_path;
		return true;
	}
	last_error = errno;
	char message[256];
	snprintf(message, sizeof(message),
	         "Malice Check cannot create /data/malice-check.log (errno %d). Check /data access and payload permissions.", last_error);
	notify(message);
	return false;
}

static bool is_gta(pid_t pid)
{
	uint8_t info[0x200] = {0};
	if (sceKernelGetAppInfo(pid, info) != 0) return false;
	for (size_t i = 0; i <= sizeof(info) - sizeof(TITLE_ID); ++i)
		if (memcmp(info + i, TITLE_ID, sizeof(TITLE_ID) - 1) == 0) return true;
	return false;
}

static int find_game(void)
{
	int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
	size_t needed = 0;
	if (sysctl(mib, 4, NULL, &needed, NULL, 0) != 0) {
		say("process scan: sysctl size query failed, errno %d", errno);
		return -1;
	}
	if (needed == 0 || needed > MAX_PROC_BYTES) {
		say("process scan: unexpected process table size %zu", needed);
		return -1;
	}
	size_t capacity = needed + needed / 2 + 4096;
	uint8_t *buffer = malloc(capacity);
	if (!buffer) {
		say("process scan: allocation failed for %zu bytes", capacity);
		return -1;
	}
	size_t actual = capacity;
	if (sysctl(mib, 4, buffer, &actual, NULL, 0) != 0) {
		say("process scan: process table read failed, errno %d", errno);
		free(buffer);
		return -1;
	}

	int found = -1;
	size_t offset = 0;
	while (offset + sizeof(struct kinfo_proc) <= actual) {
		struct kinfo_proc *kp = (struct kinfo_proc *)(buffer + offset);
		size_t step = (size_t)kp->ki_structsize;
		if (step < sizeof(struct kinfo_proc) || step > actual - offset) {
			say("process scan: invalid kinfo_proc size %zu at offset %zu", step, offset);
			break;
		}
		if (strncmp(kp->ki_comm, "eboot.bin", sizeof(kp->ki_comm)) == 0) {
			bool match = is_gta(kp->ki_pid);
			say("process: eboot.bin pid=%d title_id=%s", kp->ki_pid, match ? "PPSA01547" : "not matched");
			if (match) { found = kp->ki_pid; break; }
		}
		offset += step;
	}
	say("process scan: inspected %zu/%zu bytes; GTA VI pid=%d", offset, actual, found);
	free(buffer);
	return found;
}

static void installed_version(void)
{
	static const char *const paths[] = {
		"/user/appmeta/" TITLE_ID "/param.json",
		"/system_data/priv/appmeta/" TITLE_ID "/param.json"
	};
	static const char *const keys[] = {
		"\"contentVersion\"", "\"masterVersion\"", "\"requiredSystemSoftwareVersion\""
	};
	char contents[0x10000];
	for (size_t p = 0; p < sizeof(paths) / sizeof(paths[0]); ++p) {
		FILE *f = fopen(paths[p], "r");
		if (!f) { say("version: cannot open %s (errno %d)", paths[p], errno); continue; }
		size_t n = fread(contents, 1, sizeof(contents) - 1, f);
		contents[n] = 0;
		bool read_error = ferror(f) != 0;
		fclose(f);
		say("version: read %zu bytes from %s%s", n, paths[p], read_error ? " (read error)" : "");
		for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); ++k) {
			char *at = strstr(contents, keys[k]);
			if (at) say("  %.*s", (int)strcspn(at, ",\r\n}"), at);
		}
		return;
	}
	say("version: param.json unavailable; confirm title/version in game settings");
}

static pid_t g_pid;

static bool read_game(const char *label, uint64_t address, void *out, size_t length)
{
	memset(out, 0, length);
	errno = 0;
	int result = mdbg_copyout(g_pid, (intptr_t)address, out, length);
	int saved_errno = errno;
	char hex[65] = {0};
	size_t shown = length < 16 ? length : 16;
	for (size_t i = 0; i < shown; ++i)
		snprintf(hex + i * 2, sizeof(hex) - i * 2, "%02x", ((const uint8_t *)out)[i]);
	if (result == 0) {
		say("  %-20s addr=0x%012lx read=OK bytes=%s", label, address, hex);
		return true;
	}
	say("  %-20s addr=0x%012lx read=FAIL result=%d errno=%d", label, address, result, saved_errno);
	return false;
}

static void inspect_base(const char *source, uint64_t base)
{
	uint8_t code[16];
	uint64_t pointer = 0, player = 0;
	uint32_t clock_value = 0;
	static const uint8_t expected[8] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56};
	say("image base (%s): 0x%lx", source, base);
	if (!base) { say("  base unavailable; skipped offset checks"); return; }

	if (read_game("PLAYER_PED_ID code", base + PLAYER_PED_ID, code, sizeof(code)))
		say("  code signature: %s", memcmp(code, expected, sizeof(expected)) == 0 ? "matches 01.003.001" : "DOES NOT MATCH 01.003.001");
	(void)read_game("native lock code", base + NATIVE_LOCK, code, sizeof(code));
	if (read_game("OnAcquire slot", base + ONACQUIRE_SLOT, &pointer, sizeof(pointer)))
		say("  OnAcquire pointer: base+0x%lx (%s)", pointer >= base ? pointer - base : 0,
		    pointer >= base && pointer - base == ONACQUIRE ? "expected" : "unexpected");
	(void)read_game("pad import slot", base + PAD_SLOT, &pointer, sizeof(pointer));
	(void)read_game("local player pointer", base + LOCAL_PED, &player, sizeof(player));
	if (read_game("game clock", base + GAME_CLOCK, &clock_value, sizeof(clock_value))) {
		uint32_t previous = clock_value, current = clock_value;
		unsigned changes = 0;
		for (unsigned i = 0; i < 30; ++i) {
			usleep(100000);
			if (mdbg_copyout(g_pid, (intptr_t)(base + GAME_CLOCK), &current, sizeof(current)) == 0 && current != previous)
				++changes;
			previous = current;
		}
		say("  clock sample: %u -> %u, changes=%u over 3s", clock_value, current, changes);
	}
}

struct __attribute__((packed)) packet { uint32_t magic, command, length; };
struct __attribute__((packed)) map_entry { char name[32]; uint64_t start, end, offset; uint16_t protection; };
_Static_assert(sizeof(struct map_entry) == 58, "unexpected ps5debug map entry size");

static bool read_exact(int socket_fd, void *destination, size_t length)
{
	uint8_t *p = destination;
	while (length) {
		ssize_t got = read(socket_fd, p, length);
		if (got < 0 && errno == EINTR) continue;
		if (got <= 0) return false;
		p += (size_t)got;
		length -= (size_t)got;
	}
	return true;
}

static uint64_t debugger_base(void)
{
	struct sockaddr_in address = {
		.sin_family = AF_INET,
		.sin_port = htons(744),
		.sin_addr.s_addr = htonl(INADDR_LOOPBACK)
	};
	struct timeval timeout = {3, 0};
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) { say("ps5debug: socket failed errno=%d", errno); return 0; }
	(void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	(void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
		say("ps5debug: unavailable on localhost:744 (errno %d)", errno);
		close(fd);
		return 0;
	}

	uint64_t base = 0;
	uint32_t status = 0, count = 0;
	struct __attribute__((packed)) {
		struct packet header;
		uint32_t pid;
	} request = {{0xFFAABBCCu, 0xBDAA0004u, 4}, (uint32_t)g_pid};

	if (write(fd, &request, sizeof(request)) != (ssize_t)sizeof(request) ||
	    !read_exact(fd, &status, sizeof(status)) || status != 0x80000000u ||
	    !read_exact(fd, &count, sizeof(count))) {
		say("ps5debug: protocol/map request failed status=0x%x errno=%d", status, errno);
		close(fd);
		return 0;
	}
	if (count > MAX_MAP_ENTRIES) {
		say("ps5debug: rejected implausible map entry count %u", count);
		close(fd);
		return 0;
	}
	say("ps5debug: connected; map entries=%u", count);
	for (uint32_t i = 0; i < count; ++i) {
		struct map_entry entry;
		if (!read_exact(fd, &entry, sizeof(entry))) {
			say("ps5debug: map truncated at entry %u errno=%d", i, errno);
			break;
		}
		entry.name[sizeof(entry.name) - 1] = 0;
		if (strcmp(entry.name, "executable") == 0) {
			say("  executable range 0x%lx-0x%lx prot=0x%x", entry.start, entry.end, entry.protection);
			if ((entry.protection & 4) && (!base || entry.start < base)) base = entry.start;
		}
	}
	close(fd);
	return base;
}

int main(void)
{
	notify("Malice Check v2 started. Preparing a diagnostic report...");
	if (!open_report()) return 1;

	say("Malice Check v2");
	say("report path: %s", g_log_path);
	say("firmware: 0x%x", kernel_get_fw_version());
	notify("Malice Check v2: report opened. Checking GTA VI process...");

	installed_version();
	g_pid = find_game();
	if (g_pid < 0) {
		say("RESULT: GTA VI process not found (title id %s)", TITLE_ID);
		fclose(g_log);
		g_log = NULL;
		char message[220];
		snprintf(message, sizeof(message), "Malice Check: GTA VI was not detected. Report: %s", g_log_path);
		notify(message);
		return 0;
	}

	notify("Malice Check v2: GTA VI found. Checking game memory and ps5debug...");
	uint32_t handle = 0;
	int module_result = kernel_dynlib_handle(g_pid, "eboot.bin", &handle);
	intptr_t kernel_base = module_result == 0 ? kernel_dynlib_mapbase_addr(g_pid, handle) : 0;
	say("kernel module lookup: result=%d handle=0x%x base=0x%lx", module_result, handle, (unsigned long)kernel_base);
	inspect_base("kernel module API", kernel_base > 0 ? (uint64_t)kernel_base : 0);

	uint64_t debug_base = debugger_base();
	if (debug_base && debug_base != (uint64_t)kernel_base)
		inspect_base("ps5debug map", debug_base);
	else if (debug_base)
		say("ps5debug and kernel module API report the same base");
	else
		say("ps5debug image base unavailable");

	uint64_t menu_magic = 0;
	if (read_game("menu control page", CTRL_ADDR, &menu_magic, sizeof(menu_magic)))
		say("menu page: %s (magic=0x%016lx)",
		    menu_magic == 0x324c4e454d534242ul ? "signature present" : "signature absent",
		    menu_magic);
	say("RESULT: diagnostic completed");
	(void)fflush(g_log);
	(void)fsync(fileno(g_log));
	fclose(g_log);
	g_log = NULL;

	/* Reopen the exact path and verify the completed report is non-empty. */
	FILE *verify = fopen("/data/malice-check.log", "rb");
	if (!verify) {
		notify("Malice Check FAILED: could not reopen /data/malice-check.log");
		return 2;
	}
	if (fseek(verify, 0, SEEK_END) != 0) {
		fclose(verify);
		notify("Malice Check FAILED: could not inspect /data/malice-check.log");
		return 3;
	}
	long report_bytes = ftell(verify);
	fclose(verify);
	if (report_bytes <= 0) {
		notify("Malice Check FAILED: /data/malice-check.log is empty");
		return 4;
	}

	char message[220];
	snprintf(message, sizeof(message), "Malice Check saved and verified: /data/malice-check.log (%ld bytes)", report_bytes);
	notify(message);
	return 0;
}
