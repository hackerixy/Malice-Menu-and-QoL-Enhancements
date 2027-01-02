/* The plugins' post box: the menu asks, the loader's helper answers, because the game itself cannot open files.
 * Used by the menu (plugins.c) and the loader (plugins.c). */
#pragma once
#include <stdint.h>
#ifndef PLUGIN_DIR /* the PC test has its own */
#define PLUGIN_DIR "/data/malice/plugins"
#endif
#define PLUGIN_FILE_MOST 0x40000 /* 256 KB of text */
#define PLUGIN_DATA_MOST 0x4000
#define PLUGIN_FOUND 16
enum { MAIL_SCAN = 1, MAIL_READ, MAIL_WRITE, MAIL_SWITCH, MAIL_LOG };
enum { MAIL_SOURCE, MAIL_DATA, MAIL_PART }; /* PART: path in the plugin's folder */
enum { MAIL_WAIT, MAIL_DONE, MAIL_NONE, MAIL_FAILED, MAIL_BIG }; /* status; NONE: there is no such file, BIG: got is its size */
typedef struct PluginMail {
	/* the menu writes */
	int32_t want; /* 1: the host is needed in memory */
	int32_t request, kind, length;
	uint64_t buffer; /* where the text is or goes */
	uint32_t room, pad;
	char name[32], path[64];
	/* the helper writes */
	int32_t status, got;
	uint64_t entry, heap; /* the host's entry and its memory, once it is there */
	uint32_t heap_size, found;
	struct {
		char name[32];
		int32_t size, on;
	} file[PLUGIN_FOUND];
} PluginMail;
_Static_assert(sizeof(PluginMail) == 128 + 8 + 16 + 8 + 40 * PLUGIN_FOUND, "plugin mail layout");
