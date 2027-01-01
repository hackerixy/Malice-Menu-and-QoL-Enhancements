/* Malice plugins: Lua 5.4 inside the game.  One Lua state per plugin, all on the script thread. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PLUGINS 16
#define PLUGIN_ROWS 64                 /* menu rows of all plugins together */
#define PLUGIN_CHOICES 8
#define PLUGIN_MEMORY (704u << 10)     /* most one plugin may hold; three quarters of a place of 2 MB or more */
#define PLUGIN_STEPS 300000            /* Lua instructions in one callback */
#define PLUGIN_LOAD_STEPS 5000000      /* ... while its file runs for the first time */
#define PLUGIN_ERRORS 5                /* this many failed callbacks and it is stopped */
#define PLUGIN_TEXTS 56                /* texts on the screen, people and cars, marks on the map: of all plugins together */
#define PLUGIN_THINGS 64
#define PLUGIN_MARKS 64
#define PLUGIN_PANELS 24                /* boxes behind the texts */
#define PLUGIN_LETTERS 16              /* events from one plugin to the others that are on their way */
#define PLUGIN_PATH 64                 /* a file in a plugin's folder */
#define HOST_VERSION 12

typedef struct HostGame {
	uint64_t base;                                              /* where the game is in memory */
	void (*call)(uintptr_t handler, const uint64_t* args, int slots, uint64_t result[4]);
	void (*log)(int plugin, const char* text, size_t n);        /* plugin -1: the host itself */
	void (*notify)(const char* text);
	int (*near)(int cars, float range, uint64_t (*out)[2], int most); /* people or cars around the player, nearest first */
	uint32_t seed;
	/* one person or car at a time: 1 accepted, 0 busy, -1 no such model; then 0 not yet, 1 made, -1 failed */
	int (*make)(int car, uint64_t model, const float at[3], float heading);
	int (*made)(uint64_t out[2]);
	void (*cancel)(void);
	bool (*remove)(const uint64_t id[2]);
	int (*wear)(uint64_t model);                                /* the look of this person, 0 the own one: 1 accepted, 0 busy, -1 not possible */
	const char* (*label)(uint32_t hash);                        /* a text of the game, 0 while it is being looked up */
	void (*sound)(uint32_t hash);                               /* one of the sounds of the game's menus */
	bool (*play)(const uint8_t* clip, uint32_t bytes, uint32_t block, float loud, const float* at); /* block 0: 8000 Hz mu-law, else 16000 Hz ADPCM in such blocks;
	                                                               copied; false: another one is playing, or too long; at: where it comes from, 0: everywhere */
	int (*arm)(const uint64_t id[2], uint32_t weapon);           /* 2 has it and the ammunition is full, 1 on its way, 0 not possible */
	bool (*plate)(const uint64_t id[2], char out[9]);           /* the number plate of a car, false: none yet */
	bool (*hear)(const float at[3], bool wall);                  /* what plays comes from here now, false: nothing plays */
} HostGame;

typedef enum { PLUGIN_EMPTY, PLUGIN_RUNNING, PLUGIN_STOPPED } PluginState;

/* A row a plugin put into the menu.  The menu's drawing reads it on another thread: texts are always closed by a 0 at
 * the end, and rows are never moved. */
typedef struct PluginRow {
	int8_t slot;    /* -1: free */
	uint8_t type;   /* as the menu's rows: 0 button, 2 on/off, 3 number, 4 choice, 5 info, 6 heading */
	uint16_t order;
	int32_t value, min, max, step;
	int32_t pressed; /* the menu counts this up for a button */
	int32_t seen;
	char label[48], text[48];
	char choice[PLUGIN_CHOICES][20];
	const char* names[PLUGIN_CHOICES];
} PluginRow;

/* A text on the screen, read by the menu's drawing thread like the rows: change counts up after every change. */
typedef struct HostText {
	int8_t slot; /* -1: free */
	uint8_t align, size;
	uint32_t color, change;
	float x, y;
	char text[128];
	uint8_t outline; /* how thick, 0 none */
	uint8_t font;    /* 0: as always */
	uint32_t look; /* counts up when more than the place changed */
} HostText;

/* A box on the screen, behind the texts; places go from 0 to 1. */
typedef struct HostPanel {
	int8_t slot; /* -1: free */
	uint8_t alpha, round; /* 0 to 100; pixels of 3840 x 2160 */
	uint32_t color;
	float x, y, wide, high;
	uint8_t shape; /* HOST_BOX ... */
} HostPanel;
enum { HOST_BOX, HOST_UP, HOST_DOWN, HOST_LEFT, HOST_RIGHT, HOST_CROSS, HOST_RING, HOST_UP_DOWN,
       HOST_KEY_CROSS, HOST_KEY_CIRCLE, HOST_KEY_SQUARE, HOST_KEY_TRIANGLE, /* whole buttons as the game draws them, the color is the disc's */
       HOST_KEY_HELD, /* the ring around a button that is held; round: how full, 0 to 100 */
       HOST_FADE, /* a line that fades to the left */
       HOST_KEY_CAP, /* L2 itself; the color is its edge and its letters */
       HOST_SHAPES };

enum { FILE_MISSING = -1, FILE_TOO_BIG = -2, FILE_FAILED = -3, FILE_NO_MEMORY = -4 };

typedef struct HostTable {
	uint32_t version;
	void (*start)(void* heap, size_t bytes, const HostGame* game);
	bool (*load)(int slot, const char* name, const char* text, size_t n, const char* saved, size_t saved_n);
	void (*unload)(int slot);
	void (*tick)(double now, uint32_t buttons); /* seconds; once per script frame */
	PluginState (*state)(int slot);
	const char* (*error)(int slot);         /* why it stopped, "" when it did not */
	size_t (*memory)(int slot);
	size_t (*left)(void);
	void* (*get)(size_t n);                 /* memory for the menu's own use, while a file is on its way */
	void (*drop)(void* p);
	PluginRow* rows;
	char* (*take)(int slot, size_t* n);     /* what a plugin wants kept, 0 when nothing; the menu drops it once written */
	const HostText* texts;
	uint32_t (*hidden)(void);               /* buttons the plugins keep from the game */
	uint32_t (*wants)(int slot, char path[PLUGIN_PATH]); /* a file of its folder it waits for: a ticket, once; 0 none */
	bool (*give)(int slot, uint32_t ticket, char* text, int n); /* text from get(), or n FILE_...; false: the menu keeps the text */
	const HostPanel* panels;
	const uint32_t* panels_change;          /* counts up after every change */
	void (*stop)(bool give);                /* after the last unload.  give: nobody uses its memory any more */
	bool (*busy)(void);                     /* asynchronous host work still owns game callbacks or entity requests */
} HostTable;
const HostTable* host_entry(void);

/* natives_table.c, made by gen_plugin_tables.py */
extern const unsigned kNativeCount;
extern const uint32_t kNativeName[];     /* fnv1a of the name, sorted */
extern const uint32_t kNativeAt[];       /* address in the game >> 4 */
extern const uint16_t kNativeSig[];
extern const uint16_t kSigAt[];          /* signature -> its place in kSigText */
extern const char kSigText[];            /* result letter, one letter per argument, 0 */
