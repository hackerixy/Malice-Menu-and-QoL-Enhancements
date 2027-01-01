/* Plugins: puts the plugin host (MalicePlugins, one ELF of its own) to work.  The loader's helper copies it into the memory
 * slot no menu is in, after the radio's ring, but only once plugins are switched on; until then nothing of it is in the
 * game.  Files come and go through g_plugins, one request at a time. */
#include "globals.h"
#include "items.h"
#include "mission.h"
#include "natives.h"
#include "offsets.h"
#include "runtime.h"
#include "scan.h"
#include "../../MalicePlugins/src/host.h"
#include "../../MalicePlugins/src/mail.h"

PluginMail g_plugins;
int32_t g_plOn, g_plReq, g_plOpen;
volatile uint32_t g_plPad, g_plHide;
volatile int64_t g_plHideAt;
static const HostTable* s_host;
static char s_text[64] = "Off";

typedef struct Script {
	char name[32];
	int32_t on;      /* the row in the menu */
	int32_t kept;    /* what the helper's file says */
	bool tried;      /* loaded, or not worth another try before it is switched off and on */
	bool told;
} Script;
static Script s_script[PLUGIN_FOUND];
static uint32_t s_found;

/* What is on its way. */
enum { IDLE, SCANNING, READING, READING_DATA, FETCHING, WRITING, SWITCHING, LOGGING };
#define FIRST_ROOM 0x6000 /* most files fit in here; a bigger one is asked for again */
static struct {
	int what, slot;
	uint32_t since, ticket; /* of the plugin that waits for a file of its folder */
	char *text, *saved;
	size_t n, saved_n;
} s_job;
static bool s_scan, s_deaf; /* a look at the folder is due; the helper does not answer */

/* ---- the log: /data/malice/plugins/log.txt ---- */
static char s_log[4096], s_sending[4096];
static uint32_t s_logged;
static void log_text(const char* text, size_t n)
{
	for (size_t i = 0; i < n && s_logged < sizeof s_log; ++i) s_log[s_logged++] = text[i];
}
static void log_word(const char* text)
{
	size_t n = 0;
	while (text[n]) ++n;
	log_text(text, n);
}
static void host_log(int slot, const char* text, size_t n)
{
	static int last = -2;
	static bool line = true;
	if (slot >= 0 && slot < PLUGIN_FOUND && (line || slot != last)) {
		log_word("[");
		log_word(s_script[slot].name);
		log_word("] ");
	}
	log_text(text, n);
	last = slot;
	line = n && text[n - 1] == '\n';
}

/* ---- what the host asks of the game ---- */
static void host_call(uintptr_t handler, const uint64_t* args, int slots, uint64_t result[4])
{
	NativeResult r = nat_result(handler, args, slots);
	for (int i = 0; i < 4; ++i) result[i] = r.slot[i];
}
static void host_notify(const char* text)
{
	static char kept[4][200]; /* the game may read it a little later */
	static unsigned turn;
	char* to = kept[turn++ % 4];
	size_t n = 0;
	for (; text[n] && n < sizeof kept[0] - 1; ++n) to[n] = text[n];
	to[n] = 0;
	help_text(to);
}

static size_t copy(char* to, size_t room, const char* from)
{
	size_t n = 0;
	for (; from[n] && n < room - 1; ++n) to[n] = from[n];
	to[n] = 0;
	return n;
}
static void status(const char* a, const char* b)
{
	size_t n = copy(s_text, sizeof s_text, a);
	copy(s_text + n, sizeof s_text - n, b);
	++g_rev;
}
static bool same(const char* a, const char* b)
{
	while (*a && *a == *b) ++a, ++b;
	return *a == *b;
}

static void ask(int what, int slot, int request, int kind, const void* buffer, size_t room, size_t length)
{
	s_job.what = what;
	s_job.slot = slot;
	s_job.since = (uint32_t)g_frame;
	g_plugins.kind = kind;
	g_plugins.length = (int32_t)length;
	g_plugins.buffer = (uint64_t)(uintptr_t)buffer;
	g_plugins.room = (uint32_t)room;
	for (unsigned i = 0; i < sizeof g_plugins.name; ++i) g_plugins.name[i] = slot >= 0 ? s_script[slot].name[i] : 0;
	g_plugins.status = MAIL_WAIT;
	__atomic_store_n(&g_plugins.request, request, __ATOMIC_RELEASE);
}
static void job_end(void)
{
	if (s_host) {
		s_host->drop(s_job.text);
		s_host->drop(s_job.saved);
	}
	s_job.text = s_job.saved = 0;
	s_job.what = IDLE;
}

/* A file out of the folder of a plugin that runs. */
static bool fetch_part(int slot, size_t room)
{
	s_job.n = room;
	s_job.text = s_host->get(room);
	if (!s_job.text) {
		s_host->give(slot, s_job.ticket, 0, FILE_NO_MEMORY);
		return false;
	}
	ask(FETCHING, slot, MAIL_READ, MAIL_PART, s_job.text, room, 0);
	return true;
}
static bool fetch_next(void)
{
	for (uint32_t i = 0; i < s_found; ++i) {
		uint32_t ticket = s_script[i].name[0] ? s_host->wants((int)i, g_plugins.path) : 0;
		if (!ticket) continue;
		s_job.ticket = ticket;
		return fetch_part((int)i, FIRST_ROOM);
	}
	return false;
}

/* The folder as the helper found it.  A plugin keeps its place, so what runs goes on. */
static void take_list(void)
{
	Script old[PLUGIN_FOUND];
	bool used[PLUGIN_FOUND] = {false}, stays[PLUGIN_FOUND] = {false};
	uint32_t n = g_plugins.found < PLUGIN_FOUND ? g_plugins.found : PLUGIN_FOUND;
	for (int i = 0; i < PLUGIN_FOUND; ++i) old[i] = s_script[i];
	for (uint32_t k = 0; k < n; ++k)
		for (uint32_t i = 0; i < s_found; ++i)
			if (old[i].name[0] && same(old[i].name, g_plugins.file[k].name)) stays[i] = used[k] = true;
	for (uint32_t i = 0; i < s_found; ++i)
		if (!stays[i]) {
			s_host->unload((int)i);
			s_script[i] = (Script){.on = 0};
		}
	uint32_t at = 0, most = s_found;
	for (uint32_t k = 0; k < n; ++k) {
		if (used[k]) continue;
		while (at < PLUGIN_FOUND && s_script[at].name[0]) ++at;
		if (at == PLUGIN_FOUND) break;
		copy(s_script[at].name, sizeof s_script[at].name, g_plugins.file[k].name);
		s_script[at].on = s_script[at].kept = g_plugins.file[k].on != 0;
		if (at + 1 > most) most = at + 1;
	}
	while (most && !s_script[most - 1].name[0]) --most;
	s_found = most;
	status(n ? "On" : "No plugins in /data/malice/plugins", "");
}

static void job_done(void)
{
	int slot = s_job.slot, answer = g_plugins.status, got = g_plugins.got;
	Script* p = slot >= 0 ? &s_script[slot] : 0;
	switch (s_job.what) {
	case SCANNING:
		if (answer == MAIL_DONE) take_list();
		else status("The plugins folder could not be read", "");
		break;
	case READING:
		if (answer != MAIL_DONE || got < 0 || (size_t)got > s_job.n) {
			status(p->name, ": the file could not be read");
			break;
		}
		s_job.n = (size_t)got;
		s_job.saved = s_host->get(PLUGIN_DATA_MOST);
		if (!s_job.saved) {
			status(p->name, ": not enough memory");
			break;
		}
		ask(READING_DATA, slot, MAIL_READ, MAIL_DATA, s_job.saved, PLUGIN_DATA_MOST, 0);
		return;
	case READING_DATA:
		if (p->on && s_host->load(slot, p->name, s_job.text, s_job.n, answer == MAIL_DONE && got > 0 ? s_job.saved : 0, answer == MAIL_DONE && got > 0 ? (size_t)got : 0))
			status("On", "");
		break;
	case FETCHING:
		if (answer == MAIL_BIG && got > FIRST_ROOM && got <= PLUGIN_FILE_MOST && s_job.n == FIRST_ROOM) {
			s_host->drop(s_job.text);
			s_job.text = 0;
			if (fetch_part(slot, (size_t)got)) return;
		} else if (answer == MAIL_DONE && got >= 0 && (size_t)got <= s_job.n) {
			if (s_host->give(slot, s_job.ticket, s_job.text, got)) s_job.text = 0;
		} else
			s_host->give(slot, s_job.ticket, 0, answer == MAIL_NONE ? FILE_MISSING : answer == MAIL_BIG ? FILE_TOO_BIG : FILE_FAILED);
		break;
	case WRITING:
		if (answer != MAIL_DONE) {
			log_word("could not save the data of ");
			log_word(p->name);
			log_word("\n");
		}
		break;
	case SWITCHING: break;
	case LOGGING: break;
	}
	job_end();
}

/* Data and log lines that are still waiting. */
static bool put_away(void)
{
	size_t n;
	for (uint32_t i = 0; i < s_found; ++i) {
		char* text = s_script[i].name[0] ? s_host->take((int)i, &n) : 0;
		if (!text) continue;
		s_job.text = text;
		ask(WRITING, (int)i, MAIL_WRITE, MAIL_DATA, text, 0, n);
		return true;
	}
	if (!s_logged) return false;
	n = s_logged;
	for (size_t i = 0; i < n; ++i) s_sending[i] = s_log[i];
	s_logged = 0;
	ask(LOGGING, -1, MAIL_LOG, 0, s_sending, 0, n);
	return true;
}

/* The next thing worth asking the helper for. */
static void job_next(void)
{
	if (s_scan) {
		s_scan = false;
		ask(SCANNING, -1, MAIL_SCAN, 0, 0, 0, 0);
		return;
	}
	if (put_away() || fetch_next()) return;
	for (uint32_t i = 0; i < s_found; ++i) {
		Script* p = &s_script[i];
		if (!p->name[0]) continue;
		if (p->on != p->kept) {
			p->kept = p->on;
			ask(SWITCHING, (int)i, MAIL_SWITCH, 0, 0, 0, (size_t)p->on);
			return;
		}
		if (!p->on || p->tried) continue;
		p->tried = true;
		p->told = false;
		int32_t size = 0;
		for (uint32_t k = 0; k < g_plugins.found && k < PLUGIN_FOUND; ++k)
			if (same(g_plugins.file[k].name, p->name)) size = g_plugins.file[k].size;
		if (size <= 0 || size > PLUGIN_FILE_MOST) {
			status(p->name, size > 0 ? ": the file is too big" : ": the file is empty");
			return;
		}
		s_job.n = (size_t)size + 1024; /* it may have grown a little since the folder was read */
		s_job.text = s_host->get(s_job.n);
		if (!s_job.text) {
			status(p->name, ": not enough memory");
			return;
		}
		ask(READING, (int)i, MAIL_READ, MAIL_SOURCE, s_job.text, s_job.n, 0);
		return;
	}
}

static double clock_now(void)
{
	static double now;
	static int64_t before;
	int64_t tv[2] = {0, 0};
	if (g_fnGettimeofday) ((int (*)(int64_t*, void*))(uintptr_t)g_fnGettimeofday)(tv, 0);
	int64_t us = tv[0] * 1000000 + tv[1], step = us - before;
	before = us;
	/* a pause, a loading screen: the plugins do not have to catch up */
	now += step < 0 ? 0 : step > 250000 ? 0.25 : (double)step * 1e-6;
	return now;
}

static void all_off(void)
{
	for (int i = 0; i < PLUGIN_FOUND; ++i) {
		if (s_host) s_host->unload(i);
		s_script[i].tried = false;
	}
}

bool plugins_busy(void)
{
	return s_host != 0 || things_busy();
}

void plugins_tick(void)
{
	bool leave = *(volatile uint32_t*)&g_args->stop != 0;
	int request = g_plReq;
	g_plReq = 0;
	things_tick();
	g_plugins.want = g_plOn && !leave;
	if (s_host && !g_plugins.want) {
		static bool off;
		if (!off) all_off();
		off = true;
		/* a text on its way goes into the host's memory: wait for it, then for what the plugins still wanted to keep */
		if (s_job.what != IDLE) {
			if (__atomic_load_n(&g_plugins.request, __ATOMIC_ACQUIRE) && (uint32_t)g_frame - s_job.since < 300) return;
			if (!g_plugins.request) job_end();
		}
		if (s_job.what == IDLE && put_away()) return;
		if (s_host->busy()) {
			s_host->tick(clock_now(), g_plPad);
			return;
		}
		off = false;
		s_host->stop(s_job.what == IDLE);
		s_job.what = IDLE;
		s_job.text = s_job.saved = 0;
		s_host = 0;
		s_found = 0;
		for (int i = 0; i < PLUGIN_FOUND; ++i) s_script[i] = (Script){.on = 0};
		status("Off", "");
		return;
	}
	if (!g_plugins.want) return;
	if (!s_host) {
		uint64_t entry = __atomic_load_n(&g_plugins.entry, __ATOMIC_ACQUIRE);
		static uint64_t before; /* seen whole: the same in two frames */
		bool whole = entry && entry == before;
		before = entry;
		if (!whole) {
			if (!same(s_text, "Starting")) status("Starting", "");
			return;
		}
		const HostTable* host = ((const HostTable* (*)(void))(uintptr_t)entry)();
		if (host->version != HOST_VERSION) return;
		const HostGame game = {MALICE_GAME_BASE, host_call, host_log, host_notify, people_near, (uint32_t)g_frame * 2654435761u + 1,
		                       thing_make, thing_made, thing_cancel, thing_delete, plugin_wear, lbl_text, plugin_sound, plugin_play, plugin_arm, plugin_plate, plugin_hear};
		host->start((void*)(uintptr_t)g_plugins.heap, g_plugins.heap_size, &game);
		s_host = host;
		s_scan = true;
		s_deaf = false;
	}
	if (request == 1) {
		s_scan = true;
		for (uint32_t i = 0; i < s_found; ++i)
			if (s_host->state((int)i) != PLUGIN_RUNNING) s_script[i].tried = false;
	} else if (request >= 1000 && request < 1000 + PLUGIN_ROWS)
		++s_host->rows[request - 1000].pressed;
	for (uint32_t i = 0; i < s_found; ++i) {
		Script* p = &s_script[i];
		bool being_read = s_job.what != IDLE && s_job.slot == (int)i;
		if (!p->on && p->tried && !being_read) {
			s_host->unload((int)i);
			p->tried = false;
			status("On", "");
		}
		if (p->on && s_host->state((int)i) == PLUGIN_STOPPED && !p->told) {
			p->told = true;
			status(p->name, " was stopped, see log.txt");
			help_text("A plugin was stopped because of an error. The reason is in /data/malice/plugins/log.txt");
		}
	}
	s_host->tick(clock_now(), g_plPad);
	g_plHide = s_host->hidden();
	g_plHideAt = g_frame;
	if (s_job.what != IDLE) {
		if (!__atomic_load_n(&g_plugins.request, __ATOMIC_ACQUIRE)) {
			s_deaf = false;
			job_done();
		} else if (!s_deaf && (uint32_t)g_frame - s_job.since > 1200) {
			s_deaf = true;
			status("The loader does not answer", "");
		}
	} else
		job_next();
}

/* ---- the pages; also called by the drawing thread ---- */
const HostText* plugin_texts(void)
{
	const HostTable* host = s_host;
	return host ? host->texts : 0;
}
const HostPanel* plugin_panels(uint32_t* change)
{
	const HostTable* host = s_host;
	*change = host ? __atomic_load_n(host->panels_change, __ATOMIC_ACQUIRE) : 0;
	return host ? host->panels : 0;
}
static int rows_of_slot(int slot)
{
	const HostTable* host = s_host;
	int n = 0;
	for (int i = 0; host && i < PLUGIN_ROWS; ++i) n += __atomic_load_n(&host->rows[i].slot, __ATOMIC_ACQUIRE) == slot;
	return n;
}
static const PluginRow* row_of_slot(int slot, int index)
{
	const HostTable* host = s_host;
	int before = -1;
	for (; host && index >= 0; --index) { /* in the order they were made */
		int best = -1;
		for (int i = 0; i < PLUGIN_ROWS; ++i)
			if (host->rows[i].slot == slot && host->rows[i].order > before && (best < 0 || host->rows[i].order < host->rows[best].order)) best = i;
		if (best < 0) return 0;
		if (!index) return &host->rows[best];
		before = host->rows[best].order;
	}
	return 0;
}
#define FIXED 3
int32_t plugin_items(int32_t page)
{
	if (page == PAGE_PLUGIN) {
		int n = rows_of_slot(g_plOpen);
		return n ? n : 1;
	}
	int n = FIXED;
	for (uint32_t i = 0; i < s_found; ++i)
		if (s_script[i].name[0]) n += 1 + (rows_of_slot((int)i) > 0);
	return n;
}
void plugin_item(int page, int index, MenuItem* item, char* label)
{
	*item = (MenuItem){.type = 5, .label = "", .text = ""};
	if (page == PAGE_PLUGIN) {
		const PluginRow* w = row_of_slot(g_plOpen, index);
		if (!w) {
			item->label = "This plugin is not running";
			return;
		}
		int32_t at = (int32_t)(w - s_host->rows);
		*item = (MenuItem){.type = w->type, .label = w->label};
		if (w->type == 0) {
			item->action = 51;
			item->arg = 1000 + at;
		} else if (w->type == 5)
			item->text = w->text;
		else if (w->type < 5) {
			item->value = (int32_t*)&w->value;
			item->min = w->min;
			item->max = w->max;
			item->step = w->step;
			item->names = w->names;
		}
		return;
	}
	if (index == 0) {
		*item = (MenuItem){.type = 2, .label = "Plugins", .value = &g_plOn};
		return;
	}
	if (index == 1) {
		*item = (MenuItem){.type = 5, .label = "Status", .text = s_text};
		return;
	}
	if (index == 2) {
		*item = (MenuItem){.type = 0, .action = 51, .arg = 1, .label = "Look for new plugins"};
		return;
	}
	index -= FIXED;
	for (uint32_t i = 0; i < s_found; ++i) {
		if (!s_script[i].name[0]) continue;
		if (!index--) {
			*item = (MenuItem){.type = 2, .label = s_script[i].name, .value = &s_script[i].on};
			return;
		}
		if (rows_of_slot((int)i) && !index--) {
			size_t n = copy(label, 60, s_script[i].name);
			copy(label + n, 60 - n, " options");
			*item = (MenuItem){.type = 1, .page = PAGE_PLUGIN, .arg = (int32_t)i, .label = label};
			return;
		}
	}
}
