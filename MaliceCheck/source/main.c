/*
 * MaliceCheck v2: read-only diagnostics for Malice Menu on PS5.
 * It never writes to GTA VI memory. Game reads use kernel mdbg_copyout only.
 * The report is written to the first writable path below; every line is flushed.
 */
#include <ps5/kernel.h>
#include <ps5/mdbg.h>

#include <errno.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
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

static int run_diagnostics(void)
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

/* Malice Remote Diagnostics: LAN-only HTTP UI, read-only except rerunning checks. */
#define REMOTE_PORT 8787 /* Open only on the local PS5 network. */
static const char remote_dashboard[] = "<!doctype html><html><head><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><meta name=\"theme-color\" content=\"#10131b\"><title>Malice Remote Diagnostics</title><style>\n:root{color-scheme:dark;font-family:system-ui,-apple-system,sans-serif;background:#0b0e14;color:#edf1f7}*{box-sizing:border-box}body{margin:0;padding:22px;max-width:900px;margin:auto}.top{display:flex;align-items:center;gap:12px;margin:8px 0 22px}.mark{width:42px;height:42px;border-radius:13px;background:#c5ff45;color:#10131b;display:grid;place-items:center;font-weight:900;font-size:22px}h1{font-size:22px;margin:0}p{color:#9da8b8;margin:4px 0}.card{background:#151a24;border:1px solid #293142;border-radius:16px;padding:17px;margin:13px 0}.status{display:flex;align-items:center;justify-content:space-between;gap:10px}.pill{border-radius:99px;padding:6px 10px;background:#263142;color:#c5ff45;font-size:12px;font-weight:700}button{border:0;border-radius:12px;padding:13px 17px;background:#c5ff45;color:#10131b;font-weight:800;font-size:15px;width:100%;margin-top:12px}button:disabled{opacity:.5}pre{white-space:pre-wrap;overflow-wrap:anywhere;max-height:55vh;overflow:auto;background:#090c11;border-radius:11px;padding:13px;color:#c9d4e5;font-size:12px;line-height:1.5}.muted{font-size:12px;color:#8490a3}.row{display:flex;justify-content:space-between;gap:12px;align-items:center}.dot{width:8px;height:8px;border-radius:50%;background:#f0b44d;display:inline-block;margin-right:7px}</style></head><body>\n<div class=\"top\"><div class=\"mark\">M</div><div><h1>Malice Remote Diagnostics</h1><p>PS5 local network console</p></div></div>\n<div class=\"card\"><div class=\"status\"><strong>PS5 diagnostic service</strong><span class=\"pill\" id=\"conn\">CONNECTING</span></div><p id=\"state\">Checking connection…</p><button id=\"run\">Run Malice Check</button><p class=\"muted\">Runs read-only diagnostics. It does not modify GTA VI memory.</p></div>\n<div class=\"card\"><div class=\"row\"><strong>Diagnostic report</strong><span class=\"muted\" id=\"updated\">Waiting for report</span></div><pre id=\"log\">Waiting for PS5 report…</pre><button id=\"refresh\" style=\"background:#293142;color:#edf1f7\">Refresh report</button></div>\n<p class=\"muted\">Only use on your trusted home network. Service listens on port 8787.</p>\n<script>\nconst $=id=>document.getElementById(id);let busy=false;\nasync function load(){try{let r=await fetch('/api/log',{cache:'no-store'});if(!r.ok)throw Error(r.status);let t=await r.text();$('log').textContent=t||'No report has been written yet.';$('conn').textContent='CONNECTED';$('state').textContent='PS5 is reachable over your local Wi-Fi.';$('updated').textContent='Updated '+new Date().toLocaleTimeString()}catch(e){$('conn').textContent='OFFLINE';$('state').textContent='Cannot reach the PS5 diagnostic service.'}}\n$('run').onclick=async()=>{if(busy)return;busy=true;$('run').disabled=true;$('run').textContent='Running diagnostics…';$('state').textContent='Diagnostic request sent. Keep this page open.';try{let r=await fetch('/api/run',{method:'POST',cache:'no-store'});let t=await r.text();if(!r.ok)throw Error(t);$('state').textContent='Diagnostic run finished.';await load()}catch(e){$('state').textContent='Run failed: '+e.message}finally{busy=false;$('run').disabled=false;$('run').textContent='Run Malice Check'}};\n$('refresh').onclick=load;load();setInterval(load,5000);\n</script></body></html>";

static bool socket_send_all(int fd, const char *data, size_t length)
{
	while (length) {
		ssize_t sent = send(fd, data, length, 0);
		if (sent < 0 && errno == EINTR) continue;
		if (sent <= 0) return false;
		data += sent;
		length -= (size_t)sent;
	}
	return true;
}

static void http_reply(int fd, int code, const char *reason, const char *type,
                       const char *body, size_t length)
{
	char header[512];
	int n = snprintf(header, sizeof(header),
		"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
		"Cache-Control: no-store\r\nConnection: close\r\n"
		"X-Content-Type-Options: nosniff\r\n\r\n",
		code, reason, type, length);
	if (n > 0 && (size_t)n < sizeof(header)) {
		(void)socket_send_all(fd, header, (size_t)n);
		(void)socket_send_all(fd, body, length);
	}
}

static void serve_log(int fd)
{
	FILE *f = fopen("/data/malice-check.log", "rb");
	if (!f) {
		const char *msg = "No diagnostic report yet. Press Run Malice Check.";
		http_reply(fd, 200, "OK", "text/plain; charset=utf-8", msg, strlen(msg));
		return;
	}
	char *buffer = malloc(256u * 1024u);
	if (!buffer) {
		fclose(f);
		const char *msg = "Server memory allocation failed.";
		http_reply(fd, 500, "Internal Server Error", "text/plain", msg, strlen(msg));
		return;
	}
	size_t n = fread(buffer, 1, 256u * 1024u, f);
	fclose(f);
	http_reply(fd, 200, "OK", "text/plain; charset=utf-8", buffer, n);
	free(buffer);
}

static int start_remote_server(void)
{
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) return -1;
	int yes = 1;
	(void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
	struct sockaddr_in addr = {0};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(REMOTE_PORT);
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(fd, 4) != 0) {
		say("remote dashboard: bind/listen failed on port %d errno=%d", REMOTE_PORT, errno);
		close(fd);
		return -1;
	}
	return fd;
}

static void print_network_addresses(void)
{
	FILE *previous_log = g_log;
	FILE *append_log = fopen("/data/malice-check.log", "a");
	if (append_log) g_log = append_log;
	struct ifaddrs *interfaces = NULL;
	if (getifaddrs(&interfaces) != 0) {
		say("remote dashboard: find PS5 IP manually in Settings > Network > Connection Status");
		if (append_log) fclose(append_log);
		g_log = previous_log;
		return;
	}
	bool found = false;
	for (struct ifaddrs *it = interfaces; it; it = it->ifa_next) {
		if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET ||
		    (it->ifa_flags & IFF_LOOPBACK)) continue;
		struct sockaddr_in *a = (struct sockaddr_in *)it->ifa_addr;
		char ip[INET_ADDRSTRLEN];
		if (inet_ntop(AF_INET, &a->sin_addr, ip, sizeof(ip))) {
			char line[180];
			snprintf(line, sizeof(line), "PHONE DASHBOARD: http://%s:%d", ip, REMOTE_PORT);
			say("%s", line);
			notify(line);
			found = true;
		}
	}
	if (!found) say("remote dashboard: no non-loopback IPv4 address found; check PS5 network settings");
	freeifaddrs(interfaces);
	if (append_log) fclose(append_log);
	g_log = previous_log;
}

int main(void)
{
	notify("Malice Remote Diagnostics starting...");
	int server = start_remote_server();
	if (server < 0) {
		notify("Malice Remote: could not start Wi-Fi dashboard on port 8787.");
		return run_diagnostics();
	}
	say("Malice Remote Diagnostics listening on port %d", REMOTE_PORT);
	(void)run_diagnostics();
	print_network_addresses();
	notify("Malice Remote ready. Open the displayed PS5 IP on your phone, port 8787.");

	for (;;) {
		struct sockaddr_in client_addr;
		socklen_t client_len = sizeof(client_addr);
		int client = accept(server, (struct sockaddr *)&client_addr, &client_len);
		if (client < 0) {
			if (errno == EINTR) continue;
			say("remote dashboard: accept failed errno=%d", errno);
			usleep(250000);
			continue;
		}
		char request[4096];
		ssize_t got = recv(client, request, sizeof(request) - 1, 0);
		if (got > 0) {
			request[got] = 0;
			if (strncmp(request, "GET / ", 6) == 0 ||
			    strncmp(request, "GET /index.html ", 16) == 0) {
				http_reply(client, 200, "OK", "text/html; charset=utf-8",
				           remote_dashboard, sizeof(remote_dashboard) - 1);
			} else if (strncmp(request, "GET /api/log ", 13) == 0) {
				serve_log(client);
			} else if (strncmp(request, "POST /api/run ", 14) == 0) {
				(void)run_diagnostics();
				const char *msg = "{\"ok\":true,\"state\":\"completed\"}";
				http_reply(client, 200, "OK", "application/json", msg, strlen(msg));
			} else {
				const char *msg = "Not found";
				http_reply(client, 404, "Not Found", "text/plain", msg, strlen(msg));
			}
		}
		close(client);
	}
	close(server);
	return 0;
}
