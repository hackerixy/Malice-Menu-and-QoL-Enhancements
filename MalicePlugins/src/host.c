/* Runs the plugins: a memory limit and a step limit each, and an error only ever ends the callback it was in. */
#include "host.h"
#include "heap.h"
#include <string.h>
#include "lauxlib.h"
#include "lualib.h"
#include "ldo.h"
#include "lmem.h"
#include "lstate.h"
#include "lundump.h"

typedef struct Plugin {
	lua_State* L;
	size_t used;
	int errors, fire, vec, seen; /* registry places */
	char* keep; /* from the heap: what to write to its file */
	size_t keep_n;
	uint32_t steps, limit;
	uint32_t hide; /* buttons the game must not see */
	uint32_t ticket; /* the file it waits for */
	char* file;      /* from the heap */
	int file_n;
	bool wanted, there, listens;
	char path[PLUGIN_PATH];
	PluginState state;
	char name[32], why[200];
} Plugin;
static Plugin s_plugin[PLUGINS];
static size_t s_most = PLUGIN_MEMORY;
static HostGame s_game;
static double s_now;
static uint32_t s_buttons;
static PluginRow s_row[PLUGIN_ROWS];
static uint16_t s_order;
static int s_running = -1;
/* A sound needs one large piece, and after a while there is none: one is set aside for the file that is being read. */
#define CLIP_ROOM (39 << 10)
/* ---- memory out of the game's own pools, only in a build with PLUGIN_POOL (make POOL=1) ----
 * The loader's place has some 780 KB.  One large piece is asked for at the start and given back at the end.  Files still
 * arrive in the loader's place and are copied: nobody but the host itself writes into the game's pool.
 * Two pools, made at 0x4070ad0 and 0x4070cc0 in the game's code; where to look was learned from VIModLoader
 * (https://github.com/flashierpeak/VIModLoader). */
#define POOL_BYTES ((size_t)4 << 20)
#define POOL_SPARE ((uint64_t)64 << 20) /* so much stays for the game */
#define POOL_A 0xe28e510u
#define POOL_B 0xe28f790u
#define POOL_CLASS 0xa335058u
#define POOL_GET 0x11f4e0u   /* (pool, bytes, alignment): locks by itself, 0 when there is no room */
#define POOL_GIVE 0xa79580u  /* (pool, pointer) */
#define FILE_ROOM 0x21000u   /* in the loader's place: one file, behind it a plugin's saved data */
#define SAVED_ROOM 0x4000u
static char *s_pool, *s_place; /* the piece, 0: none; the loader's place */
static uint64_t s_poolOf;
static bool s_placeOut[2];
#ifdef PLUGIN_POOL
static char* word(char* to, const char* from)
{
	while (*from) *to++ = *from++;
	return to;
}
static char* megabytes(char* to, uint64_t bytes)
{
	char d[24];
	int n = sizeof d;
	uint64_t v = bytes >> 20;
	d[--n] = 0;
	do d[--n] = (char)('0' + v % 10);
	while (v /= 10);
	return word(to, d + n);
}
static void pool_take(size_t place)
{
	static const uint32_t pools[2] = {POOL_A, POOL_B};
	char line[300], *to = word(line, "memory: pools of the game, free of all in MB:");
	uint64_t most = 0, base = s_game.base;
	s_poolOf = 0;
	for (int i = 0; i < 2; ++i) {
		const uint64_t* p = (const uint64_t*)(base + pools[i]);
		const uint64_t *fn = (const uint64_t*)p[0], begin = p[4], size = p[0x1230 / 8], used = p[0x1238 / 8], rest = p[0x1240 / 8];
		if (p[0] != base + POOL_CLASS || fn[0] != base + POOL_GET || fn[2] != base + POOL_GIVE || !begin || size < (uint64_t)16 << 20 ||
		    size > (uint64_t)8 << 30 || used > size || rest > size) {
			to = word(to, " not as expected;");
			continue;
		}
		to = word(megabytes(word(megabytes(word(to, " "), rest), " of "), size), ";");
		if (rest >= POOL_SPARE + POOL_BYTES && rest > most) most = rest, s_poolOf = (uint64_t)p;
	}
	if (s_poolOf && place >= FILE_ROOM + SAVED_ROOM) s_pool = ((char* (*)(uint64_t, size_t, size_t))(base + POOL_GET))(s_poolOf, POOL_BYTES, 32);
	to = word(to, s_pool ? " plugins have 4 MB of it\n" : " plugins keep the small place\n");
	s_game.log(-1, line, (size_t)(to - line));
}
#endif
static void host_stop(bool give)
{
	char* p = s_pool;
	s_pool = 0;
	if (p && give) ((void (*)(uint64_t, void*))(s_game.base + POOL_GIVE))(s_poolOf, p);
}
static int place_of(const void* p) /* 0 the file, 1 the saved data, -1 not in the loader's place */
{
	return !s_pool || !p ? -1 : p == s_place ? 0 : p == s_place + FILE_ROOM ? 1 : -1;
}
static char* s_clip;
static bool s_clipOut;
static void* file_get(size_t n)
{
	if (n < 0x2000 || n > CLIP_ROOM || !s_clip || s_clipOut) return heap_get(n);
	s_clipOut = true;
	return s_clip;
}
static void file_drop(void* p)
{
	if (p && p == s_clip) s_clipOut = false;
	else heap_drop(p);
}
static HostText s_text[PLUGIN_TEXTS];
static HostPanel s_panel[PLUGIN_PANELS];
static uint32_t s_panels, s_ticket;
static struct {
	uint32_t to; /* one bit for each plugin */
	char* text;  /* name, 0, values as Lua */
	size_t n;
} s_letter[PLUGIN_LETTERS];
static int s_letters;
static struct {
	int8_t slot; /* whose uniform the player wears, -1 nobody's */
	bool due;
	uint64_t model;
} s_look = {.slot = -1};
/* What a plugin put into the game goes when the plugin goes. */
static struct {
	int8_t slot; /* -1: free */
	int kind;
	uint64_t id[2];
} s_made[PLUGIN_THINGS];
static struct {
	int8_t slot;
	int32_t id;
} s_mark[PLUGIN_MARKS];
static struct {
	int slot; /* who waits for one, -1 nobody */
	int kind;
	uint32_t ticket, done;
	bool good;
	uint64_t id[2];
} s_maker = {.slot = -1};
extern const char kPrelude[];
extern const unsigned kPreludeSize;
static const char kEntity[] = "game object";

void malice_print(const char* text, size_t n)
{
	s_game.log(s_running, text, n);
}
unsigned malice_seed(void)
{
	return s_game.seed = s_game.seed * 1664525u + 1013904223u;
}
/* Only text: a made-up binary chunk could do anything to the game. */
LClosure* luaU_undump(lua_State* L, ZIO* z, const char* name)
{
	(void)z, (void)name;
	lua_pushliteral(L, "compiled Lua files are not accepted, use the text");
	luaD_throw(L, LUA_ERRSYNTAX);
}
int luaU_dump(lua_State* L, const Proto* f, lua_Writer w, void* data, int strip)
{
	(void)L, (void)f, (void)w, (void)data, (void)strip;
	return 1;
}

static void* allocate(void* who, void* p, size_t old, size_t n)
{
	Plugin* g = who;
	if (!p) old = 0; /* then it is a type, not a size */
	if (!n) {
		heap_drop(p);
		g->used -= old;
		return 0;
	}
	if (n > old && g->used - old + n > s_most) return 0;
	void* q = p ? heap_resize(p, old, n) : heap_get(n);
	if (q) g->used += n - old;
	return q;
}
static Plugin* plugin_of(lua_State* L)
{
	void* p;
	lua_getallocf(L, &p);
	return p;
}
/* Past the limit it fires at every instruction, so a pcall in a loop cannot swallow it for ever. */
static void step_hook(lua_State* L, lua_Debug* ar)
{
	(void)ar;
	Plugin* g = plugin_of(L);
	g->steps += (uint32_t)lua_gethookcount(L);
	if (g->steps <= g->limit) return;
	lua_sethook(L, step_hook, LUA_MASKCOUNT, 1);
	luaL_error(L, "took too long (is there a loop without an end?)");
}

/* ---- things of the game ---- */
static void push_entity(lua_State* L, const uint64_t id[2])
{
	if (!(id[0] | id[1])) {
		lua_pushnil(L);
		return;
	}
	/* the same thing is the same value, so it can be compared and be a key in a table */
	lua_rawgeti(L, LUA_REGISTRYINDEX, plugin_of(L)->seen);
	lua_pushlstring(L, (const char*)id, 16);
	lua_pushvalue(L, -1);
	if (lua_rawget(L, -3) == LUA_TUSERDATA) {
		lua_replace(L, -3);
		lua_pop(L, 1);
		return;
	}
	lua_pop(L, 1);
	memcpy(lua_newuserdatauv(L, 16, 0), id, 16);
	luaL_setmetatable(L, kEntity);
	lua_pushvalue(L, -2);
	lua_pushvalue(L, -2);
	lua_rawset(L, -5);
	lua_replace(L, -3);
	lua_pop(L, 1);
}
static int entity_text(lua_State* L)
{
	const uint64_t* id = luaL_checkudata(L, 1, kEntity);
	lua_pushfstring(L, "game object %p", (void*)(uintptr_t)(id[0] ^ id[1]));
	return 1;
}

static uint32_t joaat(const char* s, size_t n)
{
	uint32_t h = 0;
	for (size_t i = 0; i < n; ++i) {
		unsigned char c = (unsigned char)s[i];
		h += c - 'A' < 26u ? c | 32u : c;
		h += h << 10;
		h ^= h >> 6;
	}
	h += h << 3;
	h ^= h >> 11;
	return h + (h << 15);
}
/* The game's 64 bit key of a person, car or thing: MurmurHash3 (x64, 128 bit, the first half), Austin Appleby, public domain. */
static uint64_t rotated(uint64_t x, int n)
{
	return x << n | x >> (64 - n);
}
static uint64_t mixed(uint64_t x)
{
	x = (x ^ x >> 33) * 0xff51afd7ed558ccdu;
	x = (x ^ x >> 33) * 0xc4ceb9fe1a85ec53u;
	return x ^ x >> 33;
}
static uint64_t model_key(const char* s, size_t n)
{
	const uint64_t c1 = 0x87c37b91114253d5u, c2 = 0x4cf5ad432745937fu;
	uint64_t a = 0, b = 0;
	for (size_t at = 0; at < n; at += 16) {
		uint64_t k[2] = {0, 0};
		for (size_t i = 0; i < 16 && at + i < n; ++i) {
			unsigned char c = (unsigned char)s[at + i];
			k[i >> 3] |= (uint64_t)(c - 'A' < 26u ? c | 32u : c) << (i & 7) * 8;
		}
		bool whole = at + 16 <= n;
		a ^= rotated(k[0] * c1, 31) * c2;
		if (whole) a = (rotated(a, 27) + b) * 5 + 0x52dce729;
		b ^= rotated(k[1] * c2, 33) * c1;
		if (whole) b = (rotated(b, 31) + a) * 5 + 0x38495ab5;
	}
	a ^= n;
	b ^= n;
	a += b;
	b += a;
	return mixed(a) + mixed(b);
}
static int model(lua_State* L)
{
	size_t n;
	const char* s = luaL_checklstring(L, 1, &n);
	lua_pushinteger(L, (lua_Integer)model_key(s, n));
	return 1;
}
static int hash(lua_State* L)
{
	size_t n;
	const char* s = luaL_checklstring(L, 1, &n);
	lua_pushinteger(L, joaat(s, n));
	return 1;
}

static uint32_t float_bits(double v)
{
	union {
		float f;
		uint32_t u;
	} b = {(float)v};
	return b.u;
}
static int bad(lua_State* L, int arg, const char* want)
{
	return luaL_error(L, "%s: argument %d must be %s, got %s", lua_tostring(L, lua_upvalueindex(2)), arg, want, luaL_typename(L, arg));
}
static double component(lua_State* L, int arg, const char* key, int place)
{
	int kind = lua_getfield(L, arg, key);
	if (kind != LUA_TNUMBER) {
		lua_pop(L, 1);
		kind = lua_rawgeti(L, arg, place);
	}
	if (kind != LUA_TNUMBER) bad(L, arg, "a position (vec)");
	double v = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return v;
}
static void push_vec(lua_State* L, const float* f)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, plugin_of(L)->vec);
	for (int i = 0; i < 3; ++i) lua_pushnumber(L, f[i]);
	lua_call(L, 3, 1);
}
/* malice.out.NAME stands for a place the game writes a result to; the result comes after the function's own. */
static const char kOut[] = "ihfbve";
#define OUTS 6
typedef union Cell {
	uint64_t q[8];
	float f[16];
} Cell;
/* game.NAME(...): upvalues are the place in the table and the name. */
static void push_result(lua_State* L, char type, const uint64_t* q, const float* f)
{
	switch (type) {
	case 'b': lua_pushboolean(L, (q[0] & 0xff) != 0); return;
	case 'i': lua_pushinteger(L, (int32_t)q[0]); return;
	case 'h': lua_pushinteger(L, (uint32_t)q[0]); return;
	case 'f': lua_pushnumber(L, f[0]); return;
	case 'e': push_entity(L, q); return;
	case 'v': push_vec(L, f); return;
	default: lua_pushinteger(L, (lua_Integer)q[0]); return;
	}
}
static int call_native(lua_State* L)
{
	unsigned at = (unsigned)lua_tointeger(L, lua_upvalueindex(1));
	const char* sig = kSigText + kSigAt[kNativeSig[at]];
	uint64_t slot[56] = {0}, result[4] = {0};
	int slots = 0, given = lua_gettop(L), a = 1, outs = 0;
	_Alignas(16) Cell out[OUTS] = {0};
	char kind[OUTS];
	for (const char* t = sig + 1; *t; ++t, ++a) {
		int type = lua_type(L, a);
		const uint64_t* id = type == LUA_TUSERDATA ? luaL_testudata(L, a, kEntity) : 0;
		if (a > given) return luaL_error(L, "%s: argument %d is missing", lua_tostring(L, lua_upvalueindex(2)), a);
		switch (*t) {
		case 'e':
			if (!id) return bad(L, a, "a game object (a person, car or thing)");
			slot[slots++] = id[0];
			slot[slots++] = id[1];
			break;
		case 'v':
			if (type != LUA_TTABLE) return bad(L, a, "a position (vec)");
			slot[slots] = float_bits(component(L, a, "x", 1)) | (uint64_t)float_bits(component(L, a, "y", 2)) << 32;
			slot[slots + 1] = float_bits(component(L, a, "z", 3));
			slots += 2;
			break;
		case 'f':
			if (type != LUA_TNUMBER) return bad(L, a, "a number");
			slot[slots++] = float_bits(lua_tonumber(L, a));
			break;
		case 'b':
			if (type != LUA_TBOOLEAN && type != LUA_TNUMBER) return bad(L, a, "true or false");
			slot[slots++] = type == LUA_TBOOLEAN ? (uint64_t)lua_toboolean(L, a) : lua_tonumber(L, a) != 0;
			break;
		case 'h':
		case 'm':
			if (type == LUA_TSTRING) {
				size_t n;
				const char* s = lua_tolstring(L, a, &n);
				slot[slots++] = *t == 'm' ? model_key(s, n) : joaat(s, n);
				break;
			} /* fallthrough */
		case 'i':
			if (!lua_isinteger(L, a) && !(type == LUA_TNUMBER && lua_tointegerx(L, a, 0) == lua_tonumber(L, a)))
				return bad(L, a, *t != 'i' ? "a name or a whole number" : "a whole number");
			slot[slots++] = (uint64_t)lua_tointeger(L, a);
			break;
		default: /* unknown: goes by what it is */
			if (type == LUA_TLIGHTUSERDATA) {
				if (outs == OUTS) return luaL_error(L, "%s: too many results", lua_tostring(L, lua_upvalueindex(2)));
				kind[outs] = *(const char*)lua_touserdata(L, a);
				slot[slots++] = (uint64_t)(uintptr_t)&out[outs++];
			} else if (id) {
				slot[slots++] = id[0];
				if (t[1] != 'a') return luaL_error(L, "%s: no room for a game object at argument %d", lua_tostring(L, lua_upvalueindex(2)), a);
				slot[slots++] = id[1];
				++t;
			} else if (type == LUA_TBOOLEAN)
				slot[slots++] = (uint64_t)lua_toboolean(L, a);
			else if (lua_isinteger(L, a))
				slot[slots++] = (uint64_t)lua_tointeger(L, a);
			else if (type == LUA_TNUMBER)
				slot[slots++] = float_bits(lua_tonumber(L, a));
			else
				return bad(L, a, "a number, true, false or a game object");
		}
	}
	if (given >= a) return luaL_error(L, "%s takes %d arguments, got %d", lua_tostring(L, lua_upvalueindex(2)), a - 1, given);
	s_game.call(s_game.base + ((uint64_t)kNativeAt[at] << 4), slot, slots, result);
	union {
		uint64_t q[2];
		float f[4];
	} r = {{result[0], result[1]}};
	if (*sig != 'V') push_result(L, *sig, r.q, r.f);
	for (int i = 0; i < outs; ++i) push_result(L, kind[i], out[i].q, out[i].f);
	return (*sig != 'V') + outs;
}
static int native_index(const char* name, size_t n)
{
	uint32_t h = 0x811c9dc5u;
	for (size_t i = 0; i < n; ++i) h = (h ^ (unsigned char)name[i]) * 0x01000193u;
	unsigned lo = 0, hi = kNativeCount;
	while (lo < hi) {
		unsigned mid = (lo + hi) / 2;
		if (kNativeName[mid] < h) lo = mid + 1;
		else hi = mid;
	}
	return lo < kNativeCount && kNativeName[lo] == h ? (int)lo : -1;
}
/* For the host itself: 0 when this game has no such function. */
static uint64_t ask(const char* name, const uint64_t* args, int slots)
{
	uint64_t result[4] = {0};
	int at = native_index(name, strlen(name));
	if (at >= 0) s_game.call(s_game.base + ((uint64_t)kNativeAt[at] << 4), args, slots, result);
	return result[0];
}
static int find_native(lua_State* L) /* game.__index */
{
	size_t n;
	const char* name = luaL_checklstring(L, 2, &n);
	int at = native_index(name, n);
	if (at < 0) return luaL_error(L, "the game has no function called %s", name);
	lua_pushinteger(L, at);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, call_native, 2);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, -2);
	lua_rawset(L, 1); /* next time it is found at once */
	return 1;
}

/* ---- running ---- */
static int with_trace(lua_State* L)
{
	const char* text = luaL_tolstring(L, 1, 0);
	luaL_traceback(L, L, text, 1);
	return 1;
}
static void failed(Plugin* g, const char* text)
{
	size_t n = text ? strlen(text) : 0;
	if (!n) text = "unknown error", n = 13;
	s_game.log((int)(g - s_plugin), text, n);
	s_game.log((int)(g - s_plugin), "\n", 1);
	const char* line = memchr(text, '\n', n);
	n = line ? (size_t)(line - text) : n;
	if (n > sizeof g->why - 1) n = sizeof g->why - 1;
	memcpy(g->why, text, n);
	g->why[n] = 0;
	++g->errors;
}
static void fresh_steps(Plugin* g, lua_State* L, uint32_t limit)
{
	g->steps = 0;
	g->limit = limit;
	lua_sethook(L, step_hook, LUA_MASKCOUNT, 1000);
}
static int guarded(lua_State* L) /* host.call(what, fn, ...) */
{
	Plugin* g = plugin_of(L);
	fresh_steps(g, L, PLUGIN_STEPS);
	lua_pushcfunction(L, with_trace);
	lua_replace(L, 1);
	if (lua_pcall(L, lua_gettop(L) - 2, 0, 1) != LUA_OK) {
		lua_sethook(L, step_hook, LUA_MASKCOUNT, 1000);
		failed(g, lua_tostring(L, -1));
	}
	fresh_steps(g, L, PLUGIN_STEPS);
	return 0;
}
static int report(lua_State* L) /* host.report(task, error) */
{
	lua_State* task = lua_tothread(L, 1);
	luaL_traceback(L, task ? task : L, luaL_tolstring(L, 2, 0), 0);
	failed(plugin_of(L), lua_tostring(L, -1));
	return 0;
}
static int now(lua_State* L)
{
	lua_pushnumber(L, s_now);
	return 1;
}
static int notify(lua_State* L)
{
	s_game.notify(luaL_checkstring(L, 1));
	return 0;
}
static int buttons(lua_State* L)
{
	lua_pushinteger(L, s_buttons);
	return 1;
}
static int hide(lua_State* L)
{
	plugin_of(L)->hide = (uint32_t)luaL_checkinteger(L, 1);
	return 0;
}
static int near(lua_State* L) /* host.near(cars, range) */
{
	uint64_t found[64][2];
	int n = s_game.near(lua_toboolean(L, 1), (float)luaL_checknumber(L, 2), found, 64);
	lua_createtable(L, n, 0);
	for (int i = 0; i < n; ++i) {
		push_entity(L, found[i]);
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}
static int keep(lua_State* L) /* host.keep(text): written by the menu when it gets to it */
{
	Plugin* g = plugin_of(L);
	size_t n;
	const char* text = luaL_checklstring(L, 1, &n);
	if (n > 0x4000) return luaL_error(L, "too much to save (%d KB, 16 KB fit)", (int)(n >> 10));
	char* copy = heap_get(n + 1);
	if (!copy) return luaL_error(L, "not enough memory to save");
	memcpy(copy, text, n);
	heap_drop(g->keep);
	g->keep = copy;
	g->keep_n = n;
	return 0;
}

/* ---- the files of a plugin that is a folder ---- */
static int fetch(lua_State* L) /* host.fetch(path) */
{
	Plugin* g = plugin_of(L);
	size_t n;
	const char* path = luaL_checklstring(L, 1, &n);
	if (!n || n >= PLUGIN_PATH || strlen(path) != n) return luaL_error(L, "a file's name must have 1 to %d letters", PLUGIN_PATH - 1);
	file_drop(g->file);
	g->file = 0;
	g->there = false;
	memcpy(g->path, path, n + 1);
	g->ticket = ++s_ticket ? s_ticket : ++s_ticket;
	g->wanted = true;
	return 0;
}
static uint32_t little(const uint8_t* p)
{
	return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
/* Plays a wav file; 0, or what is wrong with it. */
static const char* play_clip(const uint8_t* wav, uint32_t n, float loud, const float* at, bool* played)
{
	bool fits = false;
	uint32_t block = 0;
	if (n > 44 && !memcmp(wav, "RIFF", 4))
		for (uint32_t i = 12; n - i >= 8;) {
			uint32_t size = little(wav + i + 4), room = n - i - 8;
			const uint8_t* in = wav + i + 8;
			if (!memcmp(wav + i, "data", 4)) {
				if (!fits) break;
				if (size > room) size = room;
				if (size > 38400) return "is longer than 4.8 seconds";
				*played = s_game.play(in, size, block, loud, at);
				return 0;
			}
			if (size > room) break;
			if (!memcmp(wav + i, "fmt ", 4) && size >= 16) { /* one channel: mu-law, or ADPCM with 4 bits */
				fits = little(in) == 0x10007 && little(in + 4) == 8000;
				if (little(in) == 0x10011 && little(in + 4) == 16000 && in[14] == 4) {
					block = in[12] | (uint32_t)in[13] << 8;
					fits = block >= 8;
				}
			}
			i += 8 + size;
			if (size & 1 && i < n) ++i;
		}
	return "is not a wav file with one channel and 16000 Hz ADPCM or 8000 Hz mu-law";
}
/* The names of local variables are only for error messages, which still have the file and the line.  A large plugin needs the room. */
static void forget_names(lua_State* L, Proto* p)
{
	luaM_freearray(L, p->locvars, (size_t)p->sizelocvars);
	p->locvars = 0;
	p->sizelocvars = 0;
	for (int i = 0; i < p->sizep; ++i) forget_names(L, p->p[i]);
}
/* A large plugin: one byte for every instruction, only there for the line in an error.  Errors name the file and the function. */
#define NO_LINES ((size_t)200 << 10)
static void forget_lines(lua_State* L, Proto* p)
{
	luaM_freearray(L, p->lineinfo, (size_t)p->sizelineinfo);
	luaM_freearray(L, p->abslineinfo, (size_t)p->sizeabslineinfo);
	p->lineinfo = 0;
	p->abslineinfo = 0;
	p->sizelineinfo = p->sizeabslineinfo = 0;
	for (int i = 0; i < p->sizep; ++i) forget_lines(L, p->p[i]);
}
static int fetched(lua_State* L) /* host.fetched(as code or "clip", name, loudness, x, y, z): false; or true and the text or function, nil when missing, false and why */
{
	Plugin* g = plugin_of(L);
	float loud = (float)luaL_optnumber(L, 3, 1), at[3];
	bool placed = lua_isnumber(L, 4);
	for (int i = 0; i < 3; ++i) at[i] = (float)lua_tonumber(L, 4 + i);
	lua_settop(L, 2);
	lua_pushboolean(L, g->there);
	if (!g->there) return 1;
	int results = 2;
	if (g->file_n < 0) {
		if (g->file_n == FILE_MISSING) lua_pushnil(L);
		else {
			lua_pushboolean(L, 0);
			lua_pushstring(L, g->file_n == FILE_TOO_BIG ? "the file is too big (128 KB fit)" : g->file_n == FILE_NO_MEMORY ? "not enough memory" : "the file could not be read");
			results = 3;
		}
	} else if (lua_type(L, 1) == LUA_TSTRING) { /* 1 it plays, 0 it cannot now */
		bool played = false;
		const char* wrong = play_clip((const uint8_t*)g->file, (uint32_t)g->file_n, loud, placed ? at : 0, &played);
		if (wrong) {
			lua_pushboolean(L, 0);
			lua_pushstring(L, wrong);
			results = 3;
		} else lua_pushinteger(L, played);
	} else if (!lua_toboolean(L, 1))
		lua_pushlstring(L, g->file, (size_t)g->file_n);
	else if (luaL_loadbufferx(L, g->file, (size_t)g->file_n, luaL_checkstring(L, 2), "t") != LUA_OK) {
		lua_pushboolean(L, 0);
		lua_insert(L, -2);
		results = 3;
	} else {
		Proto* p = clLvalue(s2v(L->top.p - 1))->p;
		forget_names(L, p);
		if (g->used > NO_LINES) forget_lines(L, p);
	}
	file_drop(g->file);
	g->file = 0;
	g->there = false;
	return results;
}
static int long_go(lua_State* L) /* host.long(): the start of a plugin may take longer than a frame's work */
{
	fresh_steps(plugin_of(L), L, PLUGIN_LOAD_STEPS);
	return 0;
}
static int broken(lua_State* L) /* host.broken(task, error): it did not get through its start, so it is stopped */
{
	Plugin* g = plugin_of(L);
	fresh_steps(g, L, PLUGIN_STEPS);
	report(L);
	g->errors = PLUGIN_ERRORS;
	return 0;
}

/* ---- events between plugins ---- */
static int listen(lua_State* L)
{
	plugin_of(L)->listens = true;
	return 0;
}
static int send(lua_State* L) /* host.send(name 0 values): to every other plugin that listens, before its next tick */
{
	size_t n;
	const char* text = luaL_checklstring(L, 1, &n);
	uint32_t to = 0;
	for (int i = 0; i < PLUGINS; ++i)
		if (&s_plugin[i] != plugin_of(L) && s_plugin[i].state == PLUGIN_RUNNING && s_plugin[i].listens) to |= 1u << i;
	if (!to) return 0;
	if (n > 0x1000) return luaL_error(L, "too much in one event (%d KB, 4 KB fit)", (int)(n >> 10));
	char* copy = s_letters < PLUGIN_LETTERS ? heap_get(n) : 0;
	if (!copy) return luaL_error(L, "too many events at once");
	memcpy(copy, text, n);
	s_letter[s_letters].to = to;
	s_letter[s_letters].text = copy;
	s_letter[s_letters++].n = n;
	return 0;
}
static int letter(lua_State* L) /* host.letter(place) */
{
	lua_Integer i = luaL_checkinteger(L, 1);
	if (i < 0 || i >= s_letters) return 0;
	lua_pushlstring(L, s_letter[i].text, s_letter[i].n);
	return 1;
}
static int thing_id(lua_State* L) /* host.id(thing): 16 letters */
{
	lua_pushlstring(L, luaL_checkudata(L, 1, kEntity), 16);
	return 1;
}
static int thing_of(lua_State* L)
{
	size_t n;
	uint64_t id[2];
	const char* s = luaL_checklstring(L, 1, &n);
	if (n != sizeof id) return 0;
	memcpy(id, s, sizeof id);
	push_entity(L, id);
	return 1;
}

/* host.grapple(who, whom, move): the game wants these in a block of memory; prelude.lua checks that both are people */
static int grapple(lua_State* L)
{
	_Alignas(16) struct {
		uint64_t who[2], whom[2];
		uint8_t how[4];
		uint32_t move, rest[8]; /* +0x28 up to +0x44 */
	} block = {0};
	_Static_assert(sizeof block >= 0x44 && __builtin_offsetof(__typeof__(block), move) == 0x24, "as the game reads it");
	memcpy(block.who, luaL_checkudata(L, 1, kEntity), sizeof block.who);
	memcpy(block.whom, luaL_checkudata(L, 2, kEntity), sizeof block.whom);
	block.move = (uint32_t)luaL_checkinteger(L, 3);
	bool at_once = lua_toboolean(L, 4); /* no walking up to them first */
	for (int i = 0; i < 3; ++i) block.how[i] = (uint8_t)luaL_optinteger(L, 5 + i, 0);
	for (int i = 0; i < 7; ++i) block.rest[i] = (uint32_t)luaL_optinteger(L, 8 + i, 0);
	uint64_t at = (uint64_t)(uintptr_t)&block;
	ask(at_once ? "TASK_PUT_PED_DIRECTLY_INTO_GRAPPLE" : "TASK_GRAPPLE", &at, 1);
	return 0;
}

/* ---- the player's look, texts of the game ---- */
static int plate(lua_State* L) /* host.plate(car) */
{
	char text[9];
	if (!s_game.plate(luaL_checkudata(L, 1, kEntity), text)) return 0;
	lua_pushstring(L, text);
	return 1;
}
static int arm(lua_State* L) /* host.arm(person, weapon) */
{
	const uint64_t* id = luaL_checkudata(L, 1, kEntity);
	lua_pushinteger(L, s_game.arm(id, (uint32_t)luaL_checkinteger(L, 2)));
	return 1;
}
static int wear(lua_State* L) /* host.wear(model or nil) */
{
	int slot = (int)(plugin_of(L) - s_plugin);
	uint64_t key = 0;
	size_t n;
	if (lua_type(L, 1) == LUA_TSTRING) {
		const char* s = lua_tolstring(L, 1, &n);
		key = model_key(s, n);
	} else if (!lua_isnoneornil(L, 1))
		key = (uint64_t)luaL_checkinteger(L, 1);
	if (!key && s_look.slot != slot) return 0;
	if (key && s_look.slot >= 0 && s_look.slot != slot) return luaL_error(L, "another plugin has dressed the player");
	int answer = s_game.wear(key);
	if (answer >= 0) {
		s_look.slot = key ? (int8_t)slot : -1;
		s_look.model = key;
		s_look.due = !answer;
	}
	lua_pushboolean(L, answer >= 0);
	return 1;
}
static void look_tick(void)
{
	if (s_look.due && s_game.wear(s_look.model)) s_look.due = false;
}
static int label(lua_State* L)
{
	lua_pushstring(L, s_game.label((uint32_t)luaL_checkinteger(L, 1))); /* 0 makes nil */
	return 1;
}
static int hear(lua_State* L) /* host.hear(x, y, z, behind a wall): what plays comes from there; false when nothing plays */
{
	float at[3];
	for (int i = 0; i < 3; ++i) at[i] = (float)luaL_checknumber(L, 1 + i);
	lua_pushboolean(L, s_game.hear(at, lua_toboolean(L, 4)));
	return 1;
}
static int sound(lua_State* L)
{
	s_game.sound((uint32_t)luaL_checkinteger(L, 1));
	return 0;
}
/* ---- rows in the menu ---- */
static void put_text(char* to, size_t room, const char* from, size_t n)
{
	if (n > room - 1)
		for (n = room - 1; n && ((unsigned char)from[n] & 0xc0) == 0x80;) --n;
	for (size_t i = 0; i < n; ++i) to[i] = from[i] == '<' ? '(' : from[i] == '>' ? ')' : from[i] == '&' ? '+' : from[i]; /* the text is HTML */
	memset(to + n, 0, room - n);
}
static void put_arg(lua_State* L, int arg, char* to, size_t room)
{
	size_t n = 0;
	const char* s = lua_isnoneornil(L, arg) ? "" : luaL_tolstring(L, arg, &n);
	put_text(to, room, s, n);
}
static PluginRow* row_of(lua_State* L)
{
	lua_Integer i = luaL_checkinteger(L, 1);
	if (i < 1 || i > PLUGIN_ROWS || s_row[i - 1].slot != plugin_of(L) - s_plugin) luaL_error(L, "this menu row is gone");
	return &s_row[i - 1];
}
static int32_t whole(lua_State* L, int arg)
{
	return lua_type(L, arg) == LUA_TBOOLEAN ? lua_toboolean(L, arg) : (int32_t)luaL_optinteger(L, arg, 0);
}
static int row(lua_State* L) /* host.row(type, label, value, min, max, step, text, choices) */
{
	int i = 0;
	lua_settop(L, 8); /* put_arg leaves its texts on top */
	while (i < PLUGIN_ROWS && s_row[i].slot >= 0) ++i;
	if (i == PLUGIN_ROWS) return luaL_error(L, "the menu has no room for more rows (%d for all plugins)", PLUGIN_ROWS);
	PluginRow* w = &s_row[i];
	uint8_t type = (uint8_t)luaL_checkinteger(L, 1);
	put_arg(L, 2, w->label, sizeof w->label);
	w->value = w->seen = whole(L, 3); /* 0 for a button, like pressed */
	w->min = whole(L, 4);
	w->max = whole(L, 5);
	w->step = whole(L, 6);
	w->pressed = 0;
	put_arg(L, 7, w->text, sizeof w->text);
	if (type == 4) {
		int n = (int)luaL_len(L, 8);
		if (n < 1 || n > PLUGIN_CHOICES) return luaL_error(L, "a choice needs 1 to %d names", PLUGIN_CHOICES);
		for (int k = 0; k < PLUGIN_CHOICES; ++k) {
			lua_rawgeti(L, 8, k + 1);
			put_arg(L, lua_gettop(L), w->choice[k], sizeof w->choice[k]);
			w->names[k] = w->choice[k];
		}
		w->max = n - 1;
	}
	if (type == 3 && w->step < 1) w->step = 1;
	if (type == 3 || type == 4) w->value = w->seen = w->value < w->min ? w->min : w->value > w->max ? w->max : w->value;
	w->order = s_order++;
	w->type = type;
	__atomic_store_n(&w->slot, (int8_t)(plugin_of(L) - s_plugin), __ATOMIC_RELEASE);
	lua_pushinteger(L, i + 1);
	return 1;
}
static int row_get(lua_State* L)
{
	lua_pushinteger(L, row_of(L)->value);
	return 1;
}
static int row_set(lua_State* L)
{
	PluginRow* w = row_of(L);
	if (w->type == 5)
		put_arg(L, 2, w->text, sizeof w->text);
	else {
		int32_t v = whole(L, 2);
		if (w->type != 2) v = v < w->min ? w->min : v > w->max ? w->max : v;
		w->value = w->seen = v;
	}
	return 0;
}
static int row_label(lua_State* L)
{
	PluginRow* w = row_of(L);
	put_arg(L, 2, w->label, sizeof w->label);
	return 0;
}
static int row_drop(lua_State* L)
{
	row_of(L)->slot = -1;
	return 0;
}

/* ---- people, cars, marks on the map, texts on the screen ---- */
static bool gone(const uint64_t id[2])
{
	return !(ask("DOES_ENTITY_EXIST", id, 2) & 0xff);
}

/* Object creation uses the same verified engine queue as Malice Menu's Object Spooner.
 * These build-specific offsets and the request layout are shared with hook_object.inc. */
typedef struct HostObjectCallbacks { uint64_t none[16]; } HostObjectCallbacks;
typedef struct HostObjectSpawn {
	int phase, ticks, skips, result;
	uint64_t hash, id[2];
	float at[3], fx, fy;
	intptr_t skip[8];
	bool cancel;
} HostObjectSpawn;
static HostObjectSpawn s_object;
static _Alignas(16) uint32_t s_object_out[16][8];
static unsigned s_object_next_out;

static void object_world(intptr_t object, float* out)
{
	const float* at = (const float*)(object + 0x70);
	const int16_t* sector = (const int16_t*)(object + 0x7c);
	out[0] = at[0] + (float)sector[0] * 32.0f;
	out[1] = at[1] + (float)sector[1] * 32.0f;
	out[2] = at[2];
}
static intptr_t object_find(uint64_t hash, const float* at, float range, const intptr_t* skip, int skips)
{
	uintptr_t game = (uintptr_t)s_game.base;
	uint8_t* pool = *(uint8_t**)(game + 0xdc08000);
	if (!pool) return 0;
	uint8_t* base = *(uint8_t**)pool;
	uint32_t stride = *(uint32_t*)(pool + 8), capacity = *(uint32_t*)(pool + 0xc);
	uint32_t live = *(uint32_t*)(pool + 0x28);
	uint32_t* slots = *(uint32_t**)(pool + 0x20);
	if (!base || !slots || !live || capacity >= 0x40000) return 0;
	intptr_t best = 0;
	float near = range * range;
	for (uint32_t i = 0; i < capacity; ++i) {
		if (~slots[i] & live) continue;
		intptr_t object = (intptr_t)(base + (uintptr_t)stride * i);
		uint8_t* model = *(uint8_t**)(object + 0x20);
		if (!model || *(uint64_t*)(model + 0x60) != hash) continue;
		bool skipped = false;
		for (int k = 0; k < skips; ++k) skipped |= skip[k] == object;
		if (skipped) continue;
		float p[3];
		object_world(object, p);
		float x = p[0] - at[0], y = p[1] - at[1], d = x * x + y * y;
		if (d < near) near = d, best = object;
	}
	return best;
}
static int object_submit(uint64_t hash, const float* at, float fx, float fy, void* out)
{
	static _Alignas(32) uint8_t request[0x100];
	static _Alignas(16) uint8_t none[16];
	uintptr_t game = (uintptr_t)s_game.base;
	uintptr_t manager = *(uintptr_t*)(game + 0xd61ba00);
	if (!manager || *(uint32_t*)(manager + 0x18) == *(uint32_t*)(manager + 0x1c)) return -2;
	memset(request, 0, sizeof request);
	memset(none, 0, sizeof none);
	const float matrix[16] = {fy, -fx, 0, 0, fx, fy, 0, 0, 0, 0, 1, 0, at[0], at[1], at[2], 0};
	memcpy(request + 0x10, matrix, sizeof matrix);
	request[0x50] = 2;
	*(uint32_t*)(request + 0x54) = 0x3fffff;
	*(uint32_t*)(request + 0x58) = 0xffffffff;
	*(uint32_t*)(request + 0x5c) = 0x3fffff;
	*(uint64_t*)(request + 0x60) = hash;
	*(uint32_t*)(request + 0x68) = 0x1ffff;
	*(uint32_t*)(request + 0x70) = 5;
	*(float*)(request + 0x78) = 1.0f;
	uint32_t script_id = 0;
	((void (*)(uint32_t*))(game + 0x141750))(&script_id);
	*(uint32_t*)(request + 0x7c) = script_id;
	memset(request + 0x88, 0xff, 16);
	*(uint64_t*)(request + 0x98) = UINT64_C(0xdffffffff);
	*(uint16_t*)(request + 0xa1) = 0x821;
	*(uint16_t*)(request + 0xb8) = 1;
	return ((int (*)(uintptr_t, void*, int, void*, void*, int, HostObjectCallbacks))(game + 0x17a1cb0))(
	    manager, request, 0, none, out, 0, (HostObjectCallbacks){{0}});
}
static void object_heading(float heading, float* fx, float* fy)
{
	const float pi = 3.14159265f, half = 1.57079633f;
	float a = -heading * 0.01745329252f;
	while (a > pi) a -= 2.0f * pi;
	while (a < -pi) a += 2.0f * pi;
	float sign = 1.0f;
	if (a > half) a = pi - a, sign = -1.0f;
	else if (a < -half) a = -pi - a, sign = -1.0f;
	float q = a * a, q2 = q * q;
	*fx = a * (1.0f - q / 6.0f + q2 / 120.0f - q2 * q / 5040.0f);
	*fy = sign * (1.0f - q / 2.0f + q2 / 24.0f - q2 * q / 720.0f);
}
static int object_make(uint64_t hash, const float* at, float heading)
{
	HostObjectSpawn* s = &s_object;
	if (s->phase || s->result) return 0;
	uint64_t arg[2] = {hash, 0};
	if (!(ask("IS_MODEL_VALID", arg, 1) & 0xff) || !(ask("_IS_MODEL_AN_OBJECT", arg, 1) & 0xff)) return -1;
	s->hash = hash;
	memcpy(s->at, at, sizeof s->at);
	object_heading(heading, &s->fx, &s->fy);
	s->phase = 1;
	s->ticks = s->skips = s->result = 0;
	s->cancel = false;
	memset(s->id, 0, sizeof s->id);
	ask("REQUEST_MODEL", arg, 2);
	return 1;
}
static bool object_delete(const uint64_t id[2])
{
	uintptr_t game = (uintptr_t)s_game.base;
	intptr_t body = ((intptr_t (*)(const uint64_t*))(game + 0x05c6ca0))(id);
	if (!body) return false;
	uint8_t type = *(uint8_t*)(body + 0x30);
	if (type == 2 || type == 3) return false;
	((void (*)(intptr_t))(game + 0x2707b70))(body);
	return true;
}
static void object_cancel(void)
{
	HostObjectSpawn* s = &s_object;
	s->cancel = true;
	if (s->phase == 1) {
		uint64_t arg[1] = {s->hash};
		ask("SET_MODEL_AS_NO_LONGER_NEEDED", arg, 1);
		s->phase = 0;
		s->result = 0;
	} else if (!s->phase) {
		if (s->result > 0) object_delete(s->id);
		s->result = 0;
	}
}
static int object_made(uint64_t out[2])
{
	HostObjectSpawn* s = &s_object;
	if (s->phase || !s->result) return 0;
	int result = s->result;
	if (result > 0) out[0] = s->id[0], out[1] = s->id[1];
	s->result = 0;
	memset(s->id, 0, sizeof s->id);
	return result;
}
static void object_tick(void)
{
	HostObjectSpawn* s = &s_object;
	if (!s->phase) return;
	uint64_t arg[2] = {s->hash, 0};
	if (s->phase == 3) {
		if (++s->ticks < 8) return;
		s->phase = 0;
		if (s->cancel) {
			if (s->result > 0) object_delete(s->id);
			s->result = 0;
			memset(s->id, 0, sizeof s->id);
		}
		return;
	}
	if (s->cancel && s->phase == 1) {
		ask("SET_MODEL_AS_NO_LONGER_NEEDED", arg, 1);
		s->phase = 0;
		return;
	}
	++s->ticks;
	if (s->phase == 1) {
		if (!(ask("HAS_MODEL_LOADED", arg, 1) & 0xff)) {
			if (s->ticks % 30 == 0) ask("REQUEST_MODEL", arg, 2);
			if (s->ticks < 180) return;
			goto failed;
		}
		s->skips = 0;
		while (s->skips < 8) {
			intptr_t old = object_find(s->hash, s->at, 1000.0f, s->skip, s->skips);
			if (!old) break;
			s->skip[s->skips++] = old;
		}
		if (s->skips == 8 && object_find(s->hash, s->at, 1000.0f, s->skip, s->skips)) goto failed;
		uint32_t* out = s_object_out[s_object_next_out++ & 15];
		memset(out, 0, sizeof s_object_out[0]);
		int sent = object_submit(s->hash, s->at, s->fx, s->fy, out);
		if (sent >= 0) {
			s->phase = 2;
			s->ticks = 0;
			return;
		}
		if (s->ticks < 180) return;
		goto failed;
	}
	{
		intptr_t object = object_find(s->hash, s->at, 3.0f, s->skip, s->skips);
		if (object) {
			uintptr_t game = (uintptr_t)s_game.base;
			((void (*)(intptr_t, uint64_t*, int))(game + 0x0740400))(object, s->id, 2);
			if (s->id[0] || s->id[1]) {
				uint64_t ground[4] = {s->id[0], s->id[1], 0, 0}, result[4] = {0};
				s_game.call(game + 0x6b3a5c0, ground, 4, result);
				ask("SET_MODEL_AS_NO_LONGER_NEEDED", arg, 1);
				s->phase = 3;
				s->ticks = 0;
				s->result = 1;
				return;
			}
		}
		if (s->ticks < 300) return;
	}
failed:
	ask("SET_MODEL_AS_NO_LONGER_NEEDED", arg, 1);
	if (s->phase == 2) {
		s->phase = 3;
		s->ticks = 0;
		s->result = -1;
		return;
	}
	s->phase = 0;
	if (s->cancel) s->result = 0;
	else s->result = -1;
}

static void maker_tick(void)
{
	object_tick();
	uint64_t id[2] = {0};
	int made = s_maker.slot >= 0 ? (s_maker.kind == 2 ? object_made(id) : s_game.made(id)) : 0;
	if (!made) return;
	s_maker.good = made > 0;
	s_maker.id[0] = id[0];
	s_maker.id[1] = id[1];
	s_maker.done = s_maker.ticket;
	for (int i = 0; made > 0 && i < PLUGIN_THINGS; ++i) {
		if (s_made[i].slot >= 0) continue;
		s_made[i].slot = (int8_t)s_maker.slot;
		s_made[i].kind = s_maker.kind;
		s_made[i].id[0] = id[0];
		s_made[i].id[1] = id[1];
		break;
	}
	s_maker.slot = -1;
}
static int spawn(lua_State* L) /* host.spawn(kind, model, x, y, z, heading): 0 person, 1 car, 2 object */
{
	uint64_t key;
	size_t n;
	const char* name = luaL_tolstring(L, 2, &n);
	if (lua_type(L, 2) == LUA_TSTRING) key = model_key(name, n);
	else key = (uint64_t)luaL_checkinteger(L, 2);
	const float at[3] = {(float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4), (float)luaL_checknumber(L, 5)};
	int kind = (int)luaL_checkinteger(L, 1);
	if (kind < 0 || kind > 2) return luaL_argerror(L, 1, "kind must be 0 (person), 1 (car), or 2 (object)");
	if (s_maker.slot >= 0) return 0;
	int room = 0;
	for (int i = 0; i < PLUGIN_THINGS; ++i) room += s_made[i].slot < 0;
	for (int i = 0; !room && i < PLUGIN_THINGS; ++i)
		if (gone(s_made[i].id)) s_made[i].slot = -1, ++room;
	if (!room) return luaL_error(L, "too many spawned entities (%d for all plugins), delete some first", PLUGIN_THINGS);
	int answer = kind == 2 ? object_make(key, at, (float)luaL_optnumber(L, 6, 0)) : s_game.make(kind, key, at, (float)luaL_optnumber(L, 6, 0));
	if (!answer) return 0;
	if (answer < 0) return luaL_error(L, "the game has no %s called %s", kind == 0 ? "person" : kind == 1 ? "car" : "object", name);
	s_maker.slot = (int)(plugin_of(L) - s_plugin);
	s_maker.kind = kind;
	lua_pushinteger(L, ++s_maker.ticket);
	return 1;
}
static int spawned(lua_State* L) /* host.spawned(ticket): nil not yet, false it could not be made */
{
	uint32_t ticket = (uint32_t)luaL_checkinteger(L, 1);
	if (ticket == s_maker.ticket && s_maker.done != ticket) return 0;
	if (s_maker.done == ticket && s_maker.good) push_entity(L, s_maker.id);
	else lua_pushboolean(L, 0);
	return 1;
}
static int let_go(lua_State* L) /* host.let_go(thing, delete) */
{
	const uint64_t* id = luaL_checkudata(L, 1, kEntity);
	bool ok = !lua_toboolean(L, 2);
	if (!ok) ok = s_game.remove(id) || object_delete(id);
	for (int i = 0; ok && i < PLUGIN_THINGS; ++i)
		if (s_made[i].slot >= 0 && s_made[i].id[0] == id[0] && s_made[i].id[1] == id[1]) s_made[i].slot = -1;
	lua_pushboolean(L, ok);
	return 1;
}
static int target(lua_State* L)
{
	static uint64_t id[2] __attribute__((aligned(16)));
	uint64_t args[2] = {ask("GET_PLAYER_INDEX", 0, 0), (uint64_t)(uintptr_t)id};
	id[0] = id[1] = 0;
	if (!(ask("GET_ENTITY_PLAYER_IS_FREE_AIMING_AT", args, 2) & 0xff)) {
		id[0] = id[1] = 0;
		if (!(ask("GET_PLAYER_TARGET_ENTITY", args, 2) & 0xff)) return 0;
	}
	push_entity(L, id);
	return 1;
}

static void mark_remove(int i)
{
	/* it takes the place where the number is, and writes there */
	static uint64_t cell[2] __attribute__((aligned(16)));
	cell[0] = (uint32_t)s_mark[i].id;
	cell[1] = 0;
	const uint64_t args[1] = {(uint64_t)(uintptr_t)cell};
	s_mark[i].slot = -1;
	ask("REMOVE_BLIP", args, 1);
}
static int mark_of(lua_State* L)
{
	lua_Integer i = luaL_checkinteger(L, 1);
	if (i < 1 || i > PLUGIN_MARKS || s_mark[i - 1].slot != plugin_of(L) - s_plugin) luaL_error(L, "this mark is gone");
	return (int)i - 1;
}
static int mark(lua_State* L) /* host.mark(style, x, y, z): its place here and its number in the game */
{
	int i = 0;
	size_t n;
	const char* style = luaL_checklstring(L, 1, &n);
	while (i < PLUGIN_MARKS && s_mark[i].slot >= 0) ++i;
	if (i == PLUGIN_MARKS) return luaL_error(L, "too many marks on the map (%d for all plugins)", PLUGIN_MARKS);
	const uint64_t args[3] = {joaat(style, n), float_bits(luaL_checknumber(L, 2)) | (uint64_t)float_bits(luaL_checknumber(L, 3)) << 32,
	                          float_bits(luaL_checknumber(L, 4))};
	int32_t id = (int32_t)ask("BLIP_ADD_FOR_COORDS", args, 3);
	if (!id || id == -1) return 0;
	s_mark[i].id = id;
	s_mark[i].slot = (int8_t)(plugin_of(L) - s_plugin);
	lua_pushinteger(L, i + 1);
	lua_pushinteger(L, id);
	return 2;
}
static int mark_on(lua_State* L) /* host.mark_on(place, thing): it follows; the number may be a new one */
{
	int i = mark_of(L);
	const uint64_t* id = luaL_checkudata(L, 2, kEntity);
	/* the last three as the game's own scripts give them */
	const uint64_t args[6] = {(uint32_t)s_mark[i].id, id[0], id[1], 0x48C76438, 0, 1};
	int32_t now_id = (int32_t)ask("_0x62918CED7CBC0752", args, 6);
	if (now_id && now_id != -1) s_mark[i].id = now_id;
	lua_pushinteger(L, s_mark[i].id);
	return 1;
}
static int mark_drop(lua_State* L)
{
	mark_remove(mark_of(L));
	return 0;
}

static HostText* text_of(lua_State* L)
{
	lua_Integer i = luaL_checkinteger(L, 1);
	if (i < 1 || i > PLUGIN_TEXTS || s_text[i - 1].slot != plugin_of(L) - s_plugin) luaL_error(L, "this text is gone");
	return &s_text[i - 1];
}
static void text_changed(HostText* t)
{
	__atomic_fetch_add(&t->change, 1, __ATOMIC_RELEASE);
}
static int text(lua_State* L)
{
	int i = 0;
	while (i < PLUGIN_TEXTS && s_text[i].slot >= 0) ++i;
	if (i == PLUGIN_TEXTS) return luaL_error(L, "too many texts on the screen (%d for all plugins)", PLUGIN_TEXTS);
	s_text[i].text[0] = 0;
	__atomic_store_n(&s_text[i].slot, (int8_t)(plugin_of(L) - s_plugin), __ATOMIC_RELEASE);
	lua_pushinteger(L, i + 1);
	return 1;
}
static uint8_t small(lua_State* L, int arg, lua_Integer most);
static int text_put(lua_State* L) /* host.text_put(place, text, x, y, size, align, color, outline, font): only what is different is drawn again */
{
	HostText *t = text_of(L), next = {.slot = t->slot};
	next.x = (float)luaL_checknumber(L, 3);
	next.y = (float)luaL_checknumber(L, 4);
	lua_Integer size = luaL_checkinteger(L, 5), align = luaL_checkinteger(L, 6);
	next.size = (uint8_t)(size < 16 ? 16 : size > 250 ? 250 : size);
	next.align = (uint8_t)(align < 0 || align > 2 ? 0 : align);
	next.color = (uint32_t)luaL_checkinteger(L, 7) & 0xffffff;
	next.outline = lua_isnumber(L, 8) ? small(L, 8, 30) : lua_toboolean(L, 8) ? 6 : 0;
	next.font = lua_isnoneornil(L, 9) ? 0 : small(L, 9, 30);
	if (next.font && next.font < 7) next.font = 0;
	put_arg(L, 2, next.text, sizeof next.text);
	bool same = next.size == t->size && next.align == t->align && next.color == t->color && next.outline == t->outline && next.font == t->font && !strcmp(next.text, t->text);
	if (same && next.x == t->x && next.y == t->y) return 0;
	t->x = next.x, t->y = next.y;
	if (!same) {
		t->size = next.size, t->align = next.align, t->color = next.color, t->outline = next.outline, t->font = next.font;
		memcpy(t->text, next.text, sizeof t->text);
		++t->look;
	}
	text_changed(t);
	return 0;
}
static int text_drop(lua_State* L)
{
	HostText* t = text_of(L);
	t->slot = -1;
	text_changed(t);
	return 0;
}
static HostPanel* panel_of(lua_State* L)
{
	lua_Integer i = luaL_checkinteger(L, 1);
	if (i < 1 || i > PLUGIN_PANELS || s_panel[i - 1].slot != plugin_of(L) - s_plugin) luaL_error(L, "this panel is gone");
	return &s_panel[i - 1];
}
static void panels_changed(void)
{
	__atomic_fetch_add(&s_panels, 1, __ATOMIC_RELEASE);
}
static int panel(lua_State* L)
{
	int i = 0;
	while (i < PLUGIN_PANELS && s_panel[i].slot >= 0) ++i;
	if (i == PLUGIN_PANELS) return luaL_error(L, "too many panels on the screen (%d for all plugins)", PLUGIN_PANELS);
	s_panel[i] = (HostPanel){.slot = (int8_t)(plugin_of(L) - s_plugin)};
	lua_pushinteger(L, i + 1);
	return 1;
}
static uint8_t small(lua_State* L, int arg, lua_Integer most)
{
	lua_Integer v = luaL_checkinteger(L, arg);
	return (uint8_t)(v < 0 ? 0 : v > most ? most : v);
}
static int panel_put(lua_State* L) /* host.panel_put(place, x, y, wide, high, color, alpha, round, shape) */
{
	HostPanel *p = panel_of(L), next = {.slot = p->slot};
	next.x = (float)luaL_checknumber(L, 2);
	next.y = (float)luaL_checknumber(L, 3);
	next.wide = (float)luaL_checknumber(L, 4);
	next.high = (float)luaL_checknumber(L, 5);
	next.color = (uint32_t)luaL_checkinteger(L, 6) & 0xffffff;
	next.alpha = small(L, 7, 100);
	next.round = small(L, 8, 200);
	next.shape = small(L, 9, HOST_SHAPES - 1);
	if (next.x == p->x && next.y == p->y && next.wide == p->wide && next.high == p->high && next.color == p->color && next.alpha == p->alpha &&
	    next.round == p->round && next.shape == p->shape)
		return 0;
	*p = next;
	panels_changed();
	return 0;
}
static int panel_drop(lua_State* L)
{
	panel_of(L)->slot = -1;
	panels_changed();
	return 0;
}
/* The plugin is going: so does everything it put into the game, people before the cars they may sit in. */
static void take_back(int slot)
{
	if (s_maker.slot == slot) {
		if (s_maker.kind == 2) object_cancel(); else s_game.cancel();
		s_maker.slot = -1;
		s_maker.done = s_maker.ticket;
		s_maker.good = false;
	}
	for (int i = 0; i < PLUGIN_TEXTS; ++i)
		if (s_text[i].slot == slot) s_text[i].slot = -1, text_changed(&s_text[i]);
	for (int i = 0; i < PLUGIN_PANELS; ++i)
		if (s_panel[i].slot == slot) s_panel[i].slot = -1, panels_changed();
	if (s_look.slot == slot) {
		s_look.slot = -1;
		s_look.model = 0;
		s_look.due = !s_game.wear(0);
	}
	file_drop(s_plugin[slot].file);
	s_plugin[slot].file = 0;
	s_plugin[slot].wanted = s_plugin[slot].there = s_plugin[slot].listens = false;
	s_plugin[slot].ticket = 0;
	for (int i = 0; i < PLUGIN_MARKS; ++i)
		if (s_mark[i].slot == slot) mark_remove(i);
	for (int kind = 0; kind < 3; ++kind)
		for (int i = 0; i < PLUGIN_THINGS; ++i) {
			if (s_made[i].slot != slot || s_made[i].kind != kind) continue;
			s_made[i].slot = -1;
			if (kind == 2) object_delete(s_made[i].id); else s_game.remove(s_made[i].id);
		}
}
static const luaL_Reg kHost[] = {{"clock", now},       {"call", guarded},   {"report", report},     {"hash", hash},
                                 {"notify", notify},   {"buttons", buttons}, {"hide", hide}, {"near", near},        {"keep", keep},
                                 {"row", row},         {"row_get", row_get}, {"row_set", row_set},  {"row_label", row_label},
                                 {"row_drop", row_drop}, {"model", model},    {"spawn", spawn},      {"spawned", spawned},
                                 {"let_go", let_go},   {"target", target},   {"mark", mark},        {"mark_on", mark_on},
                                 {"mark_drop", mark_drop}, {"text", text},   {"text_put", text_put}, {"text_drop", text_drop},
                                 {"panel", panel},     {"panel_put", panel_put}, {"panel_drop", panel_drop}, {"fetch", fetch},
                                 {"fetched", fetched}, {"long", long_go},    {"broken", broken},    {"listen", listen},
                                 {"send", send},       {"letter", letter},   {"id", thing_id},      {"thing", thing_of},
                                 {"wear", wear},       {"label", label},     {"sound", sound}, {"hear", hear},     
                                 {"grapple", grapple},  {"arm", arm},         {"plate", plate},
                                 {0, 0}};

typedef struct Source {
	const char *name, *text, *saved;
	size_t n, saved_n;
} Source;
static int open_plugin(lua_State* L)
{
	static const luaL_Reg libs[] = {{"_G", luaopen_base},         {"string", luaopen_string}, {"table", luaopen_table},
	                                {"math", luaopen_math},       {"utf8", luaopen_utf8},     {"coroutine", luaopen_coroutine},
	                                {0, 0}};
	const Source* s = lua_touserdata(L, 1);
	Plugin* g = plugin_of(L);
	for (const luaL_Reg* l = libs; l->func; ++l) {
		luaL_requiref(L, l->name, l->func, 1);
		lua_pop(L, 1);
	}
	/* there is no clock here: without this every plugin would throw the same dice */
	lua_getglobal(L, "math");
	lua_getfield(L, -1, "randomseed");
	lua_pushinteger(L, malice_seed());
	lua_call(L, 1, 0);
	lua_pop(L, 1);
	luaL_newmetatable(L, kEntity);
	lua_pushcfunction(L, entity_text);
	lua_setfield(L, -2, "__tostring");
	lua_pushliteral(L, "locked");
	lua_setfield(L, -2, "__metatable");
	lua_newtable(L); /* seen, weak */
	lua_newtable(L);
	lua_pushliteral(L, "v");
	lua_setfield(L, -2, "__mode");
	lua_setmetatable(L, -2);
	g->seen = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L); /* game */
	lua_newtable(L);
	lua_pushcfunction(L, find_native);
	lua_setfield(L, -2, "__index");
	lua_setmetatable(L, -2);
	lua_setglobal(L, "game");
	if (luaL_loadbufferx(L, kPrelude, kPreludeSize, "=sdk", "t") != LUA_OK) return lua_error(L);
	forget_names(L, clLvalue(s2v(L->top.p - 1))->p);
	luaL_newlib(L, kHost);
	if (s->saved) {
		lua_pushlstring(L, s->saved, s->saved_n);
		lua_setfield(L, -2, "saved");
	}
	lua_newtable(L); /* malice.out */
	static const char* const names[] = {"int", "hash", "float", "bool", "vec", "thing"};
	for (int i = 0; i < 6; ++i) {
		lua_pushlightuserdata(L, (void*)&kOut[i]);
		lua_setfield(L, -2, names[i]);
	}
	lua_setfield(L, -2, "out");
	lua_call(L, 1, 3);
	int start = luaL_ref(L, LUA_REGISTRYINDEX);
	g->vec = luaL_ref(L, LUA_REGISTRYINDEX);
	g->fire = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_rawgeti(L, LUA_REGISTRYINDEX, start);
	luaL_unref(L, LUA_REGISTRYINDEX, start);
	if (luaL_loadbufferx(L, s->text, s->n, s->name, "t") != LUA_OK) return lua_error(L);
	lua_call(L, 1, 0); /* in a task of its own, so that it can wait for its other files */
	return 0;
}
static void close_plugin(Plugin* g)
{
	if (g->L) lua_close(g->L);
	g->L = 0;
	for (int i = 0; i < PLUGIN_ROWS; ++i)
		if (s_row[i].slot == g - s_plugin) s_row[i].slot = -1;
	take_back((int)(g - s_plugin));
}
/* Everything that may need memory happens in here: an error outside a protected call would end the game. */
static int fire_inside(lua_State* L)
{
	const char* event = lua_touserdata(L, 1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, plugin_of(L)->fire);
	lua_pushstring(L, event);
	lua_pushinteger(L, (lua_Integer)(intptr_t)lua_touserdata(L, 2));
	lua_call(L, 2, 0);
	return 0;
}
static void fire(int slot, const char* event, int arg)
{
	Plugin* g = &s_plugin[slot];
	lua_State* L = g->L;
	int was = s_running;
	s_running = slot;
	fresh_steps(g, L, PLUGIN_STEPS);
	lua_settop(L, 0);
	lua_pushcfunction(L, with_trace);
	lua_pushcfunction(L, fire_inside);
	lua_pushlightuserdata(L, (void*)event);
	lua_pushlightuserdata(L, (void*)(intptr_t)arg);
	if (lua_pcall(L, 2, 0, 1) != LUA_OK) failed(g, lua_tostring(L, -1));
	lua_settop(L, 0);
	s_running = was;
}
/* Its own clean-up gets one go, also when it is stopped for its errors. */
static void stop(int slot, PluginState to)
{
	fire(slot, "unload", 0);
	close_plugin(&s_plugin[slot]);
	s_plugin[slot].state = to;
}

static void host_unload(int slot);
static void host_start(void* memory, size_t bytes, const HostGame* game)
{
	s_game = *game;
	s_pool = 0;
	s_place = memory;
	s_placeOut[0] = s_placeOut[1] = false;
#ifdef PLUGIN_POOL
	pool_take(bytes);
	if (s_pool) memory = s_pool, bytes = POOL_BYTES;
#endif
	heap_start(memory, bytes);
	s_most = bytes >= 2u << 20 ? bytes / 4 * 3 : PLUGIN_MEMORY;
	s_clip = heap_get(CLIP_ROOM);
	s_clipOut = false;
	memset(s_plugin, 0, sizeof s_plugin);
	for (int i = 0; i < PLUGIN_ROWS; ++i) s_row[i].slot = -1;
	for (int i = 0; i < PLUGIN_TEXTS; ++i) s_text[i].slot = -1;
	for (int i = 0; i < PLUGIN_PANELS; ++i) s_panel[i].slot = -1;
	for (int i = 0; i < PLUGIN_MARKS; ++i) s_mark[i].slot = -1;
	for (int i = 0; i < PLUGIN_THINGS; ++i) s_made[i].slot = -1;
	s_maker.slot = s_look.slot = -1;
	s_look.due = false;
	s_letters = 0;
	s_running = -1;
	s_buttons = 0;
}
static bool host_load(int slot, const char* name, const char* text, size_t n, const char* saved, size_t saved_n)
{
	if (slot < 0 || slot >= PLUGINS) return false;
	host_unload(slot);
	Plugin* g = &s_plugin[slot];
	size_t len = strnlen(name, sizeof g->name - 2);
	g->name[0] = '=';
	memcpy(g->name + 1, name, len);
	g->name[1 + len] = 0;
	g->state = PLUGIN_STOPPED;
	lua_State* L = g->L = lua_newstate(allocate, g);
	if (!L) {
		failed(g, "there is not enough memory left for this plugin");
		return false;
	}
	lua_gc(L, LUA_GCINC, 130, 200, 0); /* tidies up early: memory is what is short here, not time */
	Source s = {g->name, text, saved, n, saved_n};
	s_running = slot;
	fresh_steps(g, L, PLUGIN_LOAD_STEPS);
	lua_pushcfunction(L, with_trace);
	lua_pushcfunction(L, open_plugin);
	lua_pushlightuserdata(L, &s);
	bool ok = lua_pcall(L, 1, 0, 1) == LUA_OK;
	if (ok && g->errors >= PLUGIN_ERRORS) { /* reported already */
		ok = false;
		close_plugin(g);
	} else if (!ok) {
		failed(g, lua_tostring(L, -1));
		close_plugin(g);
	} else {
		g->state = PLUGIN_RUNNING;
		lua_settop(L, 0);
	}
	s_running = -1;
	return ok;
}
static void host_unload(int slot)
{
	if (slot < 0 || slot >= PLUGINS) return;
	if (s_plugin[slot].state == PLUGIN_RUNNING) stop(slot, PLUGIN_EMPTY);
	char* text = s_plugin[slot].keep; /* the menu still has to fetch it */
	size_t n = s_plugin[slot].keep_n;
	memset(&s_plugin[slot], 0, sizeof(Plugin));
	s_plugin[slot].keep = text;
	s_plugin[slot].keep_n = n;
}
static void host_tick(double at, uint32_t pad)
{
	s_now = at;
	s_buttons = pad;
	maker_tick();
	look_tick();
	int letters = s_letters; /* what is sent from now on has to wait for the next time */
	for (int i = 0; i < PLUGINS; ++i) {
		if (s_plugin[i].state != PLUGIN_RUNNING) continue;
		for (int k = 0; k < letters; ++k)
			if (s_letter[k].to >> i & 1) fire(i, "letter", k);
		for (int k = 0; k < PLUGIN_ROWS; ++k) {
			PluginRow* w = &s_row[k];
			int32_t* now_at = w->type ? &w->value : &w->pressed;
			if (w->slot != i || *now_at == w->seen) continue;
			w->seen = *now_at;
			fire(i, "row", k + 1);
		}
		fire(i, "tick", 0);
		if (s_plugin[i].errors >= PLUGIN_ERRORS) stop(i, PLUGIN_STOPPED);
	}
	for (int k = 0; k < letters; ++k) heap_drop(s_letter[k].text);
	s_letters -= letters;
	memmove(s_letter, s_letter + letters, (size_t)s_letters * sizeof s_letter[0]);
}
static PluginState host_state(int slot)
{
	return s_plugin[slot].state;
}
static const char* host_error(int slot)
{
	return s_plugin[slot].why;
}
static uint32_t host_hidden(void)
{
	uint32_t all = 0;
	for (int i = 0; i < PLUGINS; ++i)
		if (s_plugin[i].state == PLUGIN_RUNNING) all |= s_plugin[i].hide;
	return all;
}
static size_t host_memory(int slot)
{
	return s_plugin[slot].used;
}
static char* host_take(int slot, size_t* n)
{
	char* text = s_plugin[slot].keep;
	*n = s_plugin[slot].keep_n;
	s_plugin[slot].keep = 0;
	return text;
}
static uint32_t host_wants(int slot, char path[PLUGIN_PATH])
{
	Plugin* g = &s_plugin[slot];
	if (g->state != PLUGIN_RUNNING || !g->wanted) return 0;
	g->wanted = false;
	memcpy(path, g->path, PLUGIN_PATH);
	return g->ticket;
}
static bool host_give(int slot, uint32_t ticket, char* text, int n)
{
	Plugin* g = &s_plugin[slot];
	if (g->state != PLUGIN_RUNNING || !ticket || g->ticket != ticket) return false;
	file_drop(g->file);
	g->file = n < 0 ? 0 : text;
	g->file_n = n;
	g->there = true;
	return n >= 0;
}
/* What the menu asks for, while a file is on its way. */
static void* menu_get(size_t n)
{
	if (!s_pool) return file_get(n);
	int i = s_placeOut[0];
	if (s_placeOut[i] || n > (i ? SAVED_ROOM : FILE_ROOM)) return 0;
	s_placeOut[i] = true;
	return s_place + (i ? FILE_ROOM : 0);
}
static void menu_drop(void* p)
{
	int i = place_of(p);
	if (i >= 0) s_placeOut[i] = false;
	else file_drop(p);
}
static bool menu_give(int slot, uint32_t ticket, char* text, int n)
{
	if (n < 0 || place_of(text) < 0) return host_give(slot, ticket, text, n);
	char* mine = file_get(n ? (size_t)n : 1);
	if (mine) memcpy(mine, text, (size_t)n);
	menu_drop(text);
	if (!host_give(slot, ticket, mine, mine ? n : FILE_NO_MEMORY)) file_drop(mine);
	return true; /* the text is not the menu's any more */
}
static bool host_busy(void)
{
	return s_object.phase != 0 || s_object.result != 0;
}
__attribute__((visibility("default"), used)) const HostTable* host_entry(void)
{
	static HostTable t; /* filled in here: nothing for the loader to relocate that could be forgotten */
	t = (HostTable){HOST_VERSION, host_start, host_load,   host_unload, host_tick, host_state,   host_error,
	                host_memory,  heap_left,  menu_get,    menu_drop,   s_row,     host_take, s_text, host_hidden,
	                host_wants,   menu_give,  s_panel,     &s_panels, host_stop, host_busy};
	return &t;
}
