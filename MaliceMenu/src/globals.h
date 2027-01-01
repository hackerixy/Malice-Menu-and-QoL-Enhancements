#ifndef MALICE_GLOBALS_H
#define MALICE_GLOBALS_H
#include "types.h"
#include "offsets.h"

typedef struct DebugEvent {
	uint32_t frame;
	uint8_t kind, acquire_index;
	uint16_t detail;
	uint32_t elapsed;
} DebugEvent;
_Static_assert(sizeof(DebugEvent) == 12, "debug event size");
typedef struct LabelEntry {
	uint32_t hash;
	int32_t ready;
	char text[48];
} LabelEntry;
typedef struct WarpState {
	int32_t active;
	uint32_t reserved_04;
	uint64_t vehicle_id[2];
	float x, y, z;
	uint32_t reserved_24;
	uintptr_t vehicle;
	int32_t seat, attempts;
} WarpState;
_Static_assert(sizeof(WarpState) == 56, "warp state size");
_Static_assert(sizeof(LabelEntry) == 56, "label cache entry size");
typedef struct WardrobeVariantRow {
	uint32_t item_hash;
	uint32_t variants[8];
	uint32_t count;
} WardrobeVariantRow;
_Static_assert(sizeof(WardrobeVariantRow) == 40, "wardrobe variant row size");
typedef struct ModelState {
	int32_t state, retries, spawn, ticks;
	uint8_t request[16];        /* 0x10 appearance request token */
	uint8_t outfit_request[16]; /* 0x20 outfit appearance request */
	int32_t outfit_active, outfit_timeout;
	uint64_t model;
	uint8_t _pad_40[8];
	uint64_t saved_ped_id[2];
	uint64_t previous_ped_id[2]; /* the ped replaced by become(), restore target */
	uint64_t player_ped_id[2];
	float position[3];
	uint8_t _pad_84[4];
} ModelState;
_Static_assert(sizeof(ModelState) == 0x88, "model state size");
_Static_assert(offsetof(ModelState, outfit_active) == 0x30, "outfit counters");
_Static_assert(offsetof(ModelState, model) == 0x38, "model hash");
_Static_assert(offsetof(ModelState, position) == 0x78, "model position");
typedef struct ModelResult {
	void* entity;
	uint64_t entity_id[2];
} ModelResult;
_Static_assert(sizeof(ModelResult) == 0x18, "model result size");
typedef struct PreviewRow {
	int32_t index;        /* pool index of the tracked record, -1 when free */
	uint32_t identifier;  /* record identifier (record+0x100) */
	uint8_t flags[3];     /* record+0xf0..0xf2 */
	uint8_t _pad_0b;
	float x, y, z;        /* entity position (offset applied) */
	uint32_t model;       /* entity model hash (entity+0x20->0x68) */
	uint32_t _pad_1c;
	uintptr_t entity;     /* live vehicle entity, 0 when gone */
} PreviewRow;
_Static_assert(sizeof(PreviewRow) == 0x28, "preview row size");
typedef struct PreviewState {
	uint64_t magic;
	int32_t count;
	uint32_t _pad_0c;
	PreviewRow rows[16];
	char names[16][0x28];
	int32_t identifiers[16];
} PreviewState;
_Static_assert(sizeof(PreviewState) == 0x550, "preview state size");
_Static_assert(offsetof(PreviewState, names) == 0x290, "preview name cache");
_Static_assert(offsetof(PreviewState, identifiers) == 0x510, "preview identifiers");
/* Original compiler split g_tp.0, .1, .3 through .14. */
typedef struct TeleportState {
	uint8_t active, exact, reserved_02[2], phase, /* exact: the height is known, never look from the sky */
	    reserved_05[3];
	int32_t collision_ready_frames, phase_frames, scene_handle;
	float target_x, target_y, heading, probe_z, stream_z;
	float fallback_x, fallback_y, fallback_z, ground_z;
} TeleportState;
_Static_assert(offsetof(TeleportState, collision_ready_frames) == 8, "split teleport counters");
_Static_assert(offsetof(TeleportState, fallback_x) == 0x28, "split teleport position");
extern TeleportState g_tp;
/* Original compiler split g_tpSaved.0/.1/.2 and g_espOrgXY.0/.1. */
extern float g_tpSaved[3];
extern float g_espOrgXY[2];
extern int32_t g_wxHold;
extern char g_tmConsole[48];
extern int32_t g_vsIdx;
extern int32_t g_vsDist;
extern int32_t g_vsReplace;
extern int32_t g_vsInside;
extern int32_t g_vsPrefetch;
extern int32_t g_vsLongWait;
extern int32_t g_rgbR;
extern int32_t g_vcStyle;
extern int32_t g_espDist;
extern int32_t g_espLead;
extern int32_t g_espAnchor;
extern int32_t g_espOrg;
extern int32_t g_espVisible;
extern int32_t g_espLines;
extern int32_t g_espBox;
extern int32_t g_espColBox;
extern int32_t g_espBones;
extern int32_t g_espHead;
extern int32_t g_espPx;
extern int32_t g_iconsOn;
extern int32_t g_animOn;
extern int32_t g_font[3];
extern int32_t g_soundCount;
extern int32_t g_pv[7];
extern int32_t g_blipCount;
extern int32_t g_imgDictCount;
extern int32_t g_animCount;
extern int32_t g_dbgX;
extern int32_t g_dbgW;
extern int32_t g_dbgY;
extern int32_t g_dbgThrW;
extern int32_t g_dbgThrR;
extern ControlBlock* g_args;
extern int32_t g_scriptFrame;
extern int32_t g_frame;
extern int32_t g_reqUi;
extern uint64_t g_reqTxd;
extern uintptr_t g_acq_orig;
extern int32_t g_acqFrame;
extern int32_t g_acqIdx;
extern uintptr_t g_orig;
extern uintptr_t g_fnGettimeofday;
extern uintptr_t g_fnUtcToLocal;
extern uintptr_t g_vsReq;
extern uint8_t g_hookLog[64];
extern int32_t g_hookPos;
extern int32_t g_dbgOn;
extern int32_t g_evtPos;
extern DebugEvent g_evt[256];
extern uint64_t g_padTsc;
extern int32_t g_ui_active;
extern int32_t g_open;
extern uint32_t g_sndQueue[4];
extern uint32_t g_sndDue[4];
extern WarpState g_warp;
extern int32_t g_noShuffle;
extern int32_t g_tpReq;
extern bool g_tpHasSaved;
extern int32_t g_tpSeat;
extern int32_t g_tpPlace;
extern volatile int32_t g_mdlReq;
extern ModelState g_mdl;
extern int32_t g_mdlIdx;
extern ModelResult g_mdlRes;
extern int32_t g_ofReq;
extern int32_t g_wdReq;
extern int32_t g_wdVar;
extern int32_t g_wvScan;
extern int32_t g_rev;
extern int32_t g_page;
extern int32_t g_wvN;
extern int32_t g_wvVal[24];
extern int32_t g_wvCur[24];
extern WardrobeVariantRow g_wv[24];
extern char g_wvText[3840];
extern const char* g_wvOpts[192];
extern char g_wvName[2304];
extern int32_t g_bsScan;
extern int32_t g_bsVal[39];
extern int32_t g_bsCur[39];
extern int32_t g_bsN[39];
extern uint32_t g_bsItems[1248];
extern const char* g_bsName[39];
extern LabelEntry g_lbl[64];
extern int32_t g_lblNew;
#define PREVIEW_STATE_MAGIC UINT64_C(0x3156504858464700)
extern PreviewState g_pvLocal;
/* Preview storage is the scratch allocation at +0x5000, or the local fallback.
   The original emitted a private copy at every call site, so this lives in the
   header and is never an out-of-line symbol. */
static inline __attribute__((always_inline)) PreviewState* preview_state(void)
{
	uintptr_t ext = *(volatile const uintptr_t*)(uintptr_t)UI_EXT_POINTER_ADDRESS;
	return ext ? (PreviewState*)(ext + 0x5000) : &g_pvLocal;
}

static inline __attribute__((always_inline)) PreviewState* preview_get(void)
{
	PreviewState* state = preview_state();
	if (state->magic != PREVIEW_STATE_MAGIC) {
		uint8_t* bytes = (uint8_t*)state;
		for (unsigned i = 0; i < sizeof *state; ++i) bytes[i] = 0;
		state->magic = PREVIEW_STATE_MAGIC;
	}
	return state;
}
extern int32_t g_ncReq;
extern int32_t g_visVignette;
extern int32_t g_visDarkEdges;
extern int32_t g_visDof;
extern int32_t g_visLensFlare;
extern int32_t g_lkBloom;
extern int32_t g_lkBlur;
extern int32_t g_lkShake;
extern int32_t g_lkHaze;
extern int32_t g_lkTint;
extern int32_t g_fpsOn;
extern int32_t g_fpOn;
extern int32_t g_fpCar;
extern int32_t g_fpCycle, g_tpMap, g_tpRing; /* cycle.c */
void cycle_tick(void);
extern int32_t g_rpOn; /* mission.c */
extern char g_rpText[64];
void help_text(const char* text); /* hooks.c: a message of the game's own, script side */
void cycle_seen(int32_t mode, int32_t at);
bool cycle_first(void);
void cycle_pad(uint32_t* pad);
extern int32_t g_prOn;
extern int32_t g_gyOn;
extern int32_t g_gdBodies;
extern int32_t g_gdChance;
extern int32_t g_gdBlast;
extern int32_t g_stSmooth;
extern int32_t g_ncpOn;
extern int32_t g_ffOn; /* friendly fire (hook_hurt.inc) */
extern uintptr_t g_ffMe, g_goFriend;
extern int32_t g_ptBtn, g_ptLog;
extern uint32_t g_actLog[64][2], g_actN;
extern int32_t g_fovThird, g_fovFirst, g_gySens; /* percent, percent, 1..10 */
extern int32_t g_lkCross;
typedef struct CrossNote {
	uint64_t element;
	uint32_t changed, clock;
	int32_t type, style, lock;
	float alpha, size;
	uint8_t visible, aiming, empty, ready, first, parents, spare[2]; /* parents: bit n, the n-th one up is visible */
} CrossNote;
extern volatile int32_t g_crOn; /* written from the PC */
extern volatile int32_t g_crN;
extern volatile CrossNote g_crNote[64];
extern int32_t g_lkLog[16]; /* switched, refused, which, presets, camera, prone, steering, view mode, profile, gyro */
extern int32_t g_nfReq;
extern int32_t g_wFlood;
extern int32_t g_wLook;
extern int32_t g_wWave;
extern int32_t g_wxReq;
extern int32_t g_wxWind;
extern int32_t g_wxClouds;
extern int32_t g_fxReq;
extern int32_t g_tmReq;
extern int32_t g_tmSync;
extern int32_t g_tmH;
extern int32_t g_tmM;
extern int32_t g_tmFreeze;
extern int32_t g_vsDelete;
extern int32_t g_vsPhase, g_vsTimer, g_vsStatus, g_vsRet, g_vsFails, g_vsHits;
extern int32_t g_vfReason, g_vfPhase, g_vfStatus, g_vfRet, g_vfTimer;
extern float g_vfPx, g_vfPy, g_vfPz, g_vfDx, g_vfDy, g_vfSx, g_vfSy, g_vfSz;
extern float g_vfNear;
extern int32_t g_vfSeen;
extern uint64_t g_vfResult[12];
extern int32_t g_vfGuard, g_vfP1, g_vfP2;
extern uint64_t g_vfModel;
extern uint64_t g_vsModel;
extern uint64_t g_vsOld[2];
extern uint64_t g_vsLast[2];
extern int32_t g_rgbReq;
extern int32_t g_rgbZone;
extern int32_t g_rgbG;
extern int32_t g_rgbB;
extern int32_t g_vcReq;
extern int32_t g_vcCat;
extern int32_t g_vcScan;
extern int32_t g_vcRowN;
extern int32_t g_vcN;
extern uint64_t g_wdItems[2560];
extern uint8_t g_vcRows[111];
extern int32_t g_vWash;
extern int32_t g_vDirt;
extern int32_t g_vGod;
extern int32_t g_pGod;
extern int32_t g_pHealth;
extern int32_t g_pNoRagdoll;
extern int32_t g_pStamina;
extern int32_t g_pInvisible;
extern int32_t g_pReq;
extern bool g_gone; /* unloaded: the hooks only pass calls on */
extern int32_t g_slRun;
extern int32_t g_slJump;
extern int32_t g_slJumpHeight;
extern int32_t g_slForward;
extern int32_t g_slBlast;
extern int32_t g_slFreeze;
extern int32_t g_slRegen;
extern int32_t g_slBike;
extern int32_t g_slFocus;
extern int32_t g_slIgnore;
extern int32_t g_slReq;
extern int32_t g_ldLog[12]; /* what happened to the last "bring the other character" */
extern int32_t g_trCars;
extern int32_t g_trPeople;
extern int32_t g_trFlee;
extern int32_t g_trNoCops;
extern int32_t g_trFreeze;
extern int32_t g_trRiot;
extern int32_t g_trRiotMe;
extern int32_t g_fnWave;
extern int32_t g_fnWavePower;
extern int32_t g_fnField;
extern int32_t g_fnFieldSize;
extern int32_t g_fnFloat;
extern int32_t g_fnGrab;
extern int32_t g_fnThrow;
extern int32_t g_fnGravityGun;
extern int32_t g_fnFreezeGun;
extern int32_t g_fnTornado;
extern int32_t g_fnTornadoSize;
extern int32_t g_fnTornadoWay;
extern int32_t g_fnHole;
extern int32_t g_fnMeteor;
extern int32_t g_fnMeteorRate;
extern int32_t g_fnQuake;
extern int32_t g_fnQuakePower;
extern int32_t g_fnChain;
extern int32_t g_fnZombies;
extern int32_t g_fnZombieMe;
extern int32_t g_fnEject;
extern int32_t g_fnEjectSpeed;
extern int32_t g_fnRain;
extern int32_t g_fnCarGun;
extern int32_t g_fnCarsClear;
extern const char* const kTornadoSize[3];
extern const char* const kTornadoWay[3];
extern char g_slArmour[32];
extern int32_t g_dvPower;
extern int32_t g_dvTop;
extern int32_t g_dvBrake;
extern int32_t g_dvGrip;
extern int32_t g_dvHop;
extern int32_t g_dvRepair;
extern int32_t g_dvClean;
extern int32_t g_dvSolid;
extern int32_t g_dvFuelOn;
extern int32_t g_dvNoKey;
extern int32_t g_dvL2;
extern int32_t g_dvReq;
extern int32_t g_dvNitro;
/* intro.c; g_introOn is remembered by the loader's helper, not by the saved settings */
extern int32_t g_introOn;
/* Skip the game's logo movie at its next start: done by the auto loader, remembered like g_introOn. */
extern int32_t g_skipLogos;
#define SOUND_FNS 8
bool intro_sound_start(int64_t zero);
void intro_sound_stop(void);
bool intro_sound_busy(void);
extern uint64_t g_fnSound[SOUND_FNS]; /* the loader fills these in, see intro_sound.c */
extern volatile int32_t g_sndLog[5];  /* thread, port, port after init, output, blocks played */
extern volatile int32_t g_introPlay, g_introOpen;
extern int32_t g_unroll; /* rows of the main menu shown while it unrolls; 0 = all */
extern int32_t g_vsLimit;
extern char g_vsText[32];
extern int32_t g_adReq;
extern int32_t g_adSpeed;
extern int32_t g_adStyle;
extern int32_t g_adPad;
extern int32_t g_spOn;
extern int32_t g_spUnit;
extern int32_t g_spPlace;
extern int32_t g_spIn;
extern int32_t g_spNow;
extern int32_t g_qkBoost;
extern int32_t g_qkJump;
extern int32_t g_qkAuto;
extern int32_t g_qkRepair;
extern char g_adText[32];
extern char g_dvFuel[32];
extern int32_t g_wdNever;
extern int32_t g_wdLock;
extern int32_t g_wdIgnore;
extern int32_t g_wantedReq;
extern int32_t g_wpInfAmmo;
extern int32_t g_wpNoReload;
extern int32_t g_wpReq;
extern int32_t g_wpGroup;
extern int32_t g_wpOk;
extern int32_t g_wpFail;
extern int32_t g_wdStars;
extern char g_obText[96];
extern int32_t g_obReq;
extern int32_t g_cfgReq;
extern int32_t g_cfgAuto;
extern int32_t g_ptReq;
extern int32_t g_ptWhere;
extern int32_t g_ptSize;
extern int32_t g_ptMade;
extern int32_t g_ptFail;
extern int32_t g_ptWait;
extern int32_t g_ptLast;
extern int32_t g_stReq;
extern int32_t g_stAmount;
extern int32_t g_stLove;
extern int32_t g_stMuscle;
extern int32_t g_stWeight;
extern int32_t g_stOk;
extern int32_t g_stFail;
extern int32_t g_picTest;
extern double g_picSeen[8]; /* picture test results */
/* Shared with the loader's file helper (MaliceLoader/source/main.c, struct cfg_head). */
typedef struct CfgMail {
	int32_t request; /* menu: 1 write text to the file, 2 read the file into text */
	int32_t status;  /* helper: 1 done, 2 no file, 3 error */
	int32_t length;
	int32_t push; /* helper: 1 apply text, 2 start-up load was skipped */
	char text[0x2000];
} CfgMail;
extern CfgMail g_cfg;
/* Saved vehicles: from +0x10 on it is the file, see hook_cars.inc and the loader's cars_serve. */
#define SAVED_CARS 10
#define SAVED_PARTS 248
typedef struct SavedPart {
	uint32_t hash, category;
} SavedPart;
typedef struct SavedCar {
	uint64_t model; /* 0: empty */
	uint32_t count, spare[13];
	SavedPart part[SAVED_PARTS];
} SavedCar;
typedef struct CarMail {
	int32_t request, status, length, unused; /* as CfgMail */
	uint32_t magic, version, spare[2];
	SavedCar car[SAVED_CARS];
} CarMail;
_Static_assert(sizeof(SavedCar) == 2048 && sizeof(CarMail) == 0x5020, "saved vehicles layout");
extern CarMail g_cars;
/* Saved appearances (teleport_wear.inc) */
#define PAGE_LOOKS 81
#define PAGE_LOOK 82
#define LOOKS 10
#define LOOK_PIECES 124
typedef struct SavedLook {
	uint64_t model; /* 0: empty */
	uint32_t count, spare[5];
	uint32_t piece[LOOK_PIECES][2]; /* item, variant */
} SavedLook;
typedef struct WearMail {
	uint32_t magic, version;
	volatile int32_t changed, loaded; /* menu: counts up; helper: 1 = the file was read or there is none */
	volatile int32_t start, missions;  /* slot + 1, 0 = none */
	int32_t applying, spare;
	SavedLook look[LOOKS];
} WearMail;
_Static_assert(sizeof(SavedLook) == 1024 && sizeof(WearMail) == 10272, "the loader's WEAR_SIZE");
extern WearMail g_wear;
typedef struct WearOwn { /* what Jason and Lucia had on before they got another look (teleport_like.inc) */
	uint32_t magic, version;
	volatile int32_t changed, loaded;
	int32_t dressed, spare[3]; /* 1 Jason, 2 Lucia: wears a look, .look is their own */
	SavedLook look[2];
} WearOwn;
_Static_assert(sizeof(WearOwn) == 2080, "the loader's OWN_SIZE");
extern WearOwn g_own;
extern int32_t g_lookStay; /* another model is only a look, the player stays Jason or Lucia */
extern volatile int32_t g_wearReq; /* 1 save in an empty slot; 100 wear, 200 save over, 300 at start, 400 missions, 500 delete, + slot; 600 look like kModels[g_mdlIdx], 700 own look */
extern int32_t g_wearSlot;
extern char g_wearText[64];
extern uint64_t g_mdlKey; /* for g_mdlReq 4 any model, 5 only the real Jason or Lucia */
/* Plugins (plugins.c) */
#define PAGE_PLUGINS 79
#define PAGE_PLUGIN 80
extern int32_t g_plOn, g_plReq, g_plOpen; /* on/off, a pressed button, whose page is open */
extern volatile uint32_t g_plHide;        /* buttons the plugins keep from the game, as of frame g_plHideAt */
extern volatile int64_t g_plHideAt;
extern volatile uint32_t g_plPad;         /* the buttons as the game gets them, 0 while the menu is open */
void plugins_tick(void);
bool plugins_busy(void);
int people_near(int cars, float range, uint64_t (*out)[2], int most); /* hook_self.inc */
/* what plugins put into the world (hook_things.inc), one at a time */
int thing_make(int kind, uint64_t model, const float at[3], float heading);
int thing_made(uint64_t out[2]);
void thing_cancel(void);
bool thing_delete(const uint64_t id[2]);
void things_tick(void);
bool things_busy(void);
const struct HostText* plugin_texts(void); /* 0 while there is no host */
const struct HostPanel* plugin_panels(uint32_t* change);
void plugin_sound(uint32_t hash); /* intro.c */
bool plugin_play(const uint8_t* clip, uint32_t bytes, uint32_t block, float loud, const float* at); /* intro_sound.c */
bool plugin_hear(const float at[3], bool wall);
bool plugin_plate(const uint64_t id[2], char out[9]); /* hook_player.inc */
int plugin_arm(const uint64_t id[2], uint32_t hash); /* hook_player.inc */
int plugin_wear(uint64_t model); /* teleport_wear.inc: only the look of this person, 0 the own one; 1 accepted, 0 busy, -1 not possible */
int32_t plugin_items(int32_t page);
void plugin_item(int page, int index, MenuItem* item, char* label);
/* Malice Radio (radio.c), shared with the loader's radio_serve.  Positions count frames of 48 kHz stereo and never go back to 0. */
typedef struct RadioMail {
	uint64_t ring; /* helper: 16 bit stereo, size frames (a power of two) */
	uint32_t size, write;
	int32_t state, songs; /* state 1: the helper serves the radio; songs of the playlist */
	uint32_t titles;      /* counts changes of the texts */
	int32_t lists;        /* playlists, the one with all music included */
	char title[64], list[32];
	int32_t at;   /* the playlist's number, from 1 */
	uint32_t start; /* where the song written last begins */
	uint32_t read;     /* menu, from here on */
	int32_t want, shuffle;
	uint32_t next, previous, playlist; /* count presses */
	int32_t even, spare2;
} RadioMail;
_Static_assert(sizeof(RadioMail) == 168 && offsetof(RadioMail, read) == 136, "radio layout");
extern RadioMail g_radio;
extern int32_t g_rdOn, g_rdShuffle, g_rdEven, g_rdVolume, g_rdReq, g_rdSeen[8], g_rdAds, g_rdNews, g_rdEvery, g_rdBreak[8];
extern const uint32_t kAdverts[], kAdvertCount;
extern bool g_rdR2, g_rdL3;
extern char g_rdTitle[64], g_rdSongs[48], g_rdList[48];
extern const uint8_t kLogoColor[256][3], kLogoPixel[128 * 128];
void radio_tick(void);
bool radio_busy(void);
bool radio_wanted(void);
extern int32_t g_csReq, g_csSlot;
extern int32_t g_csLog[8]; /* last fit: on, wanted, parts now, extras taken off, fitted in pass 1, 2, 3 */
extern char g_csText[64];
extern char g_cfgText[64];
extern char g_stCashText[32], g_stBankText[32], g_stLoveText[32];
extern int32_t g_obAct;
extern int32_t g_obHold;
extern int32_t g_obHeight;
extern int32_t g_obTurn;
extern int32_t g_obTilt;
extern int32_t g_obGroup;
extern int32_t g_obMade;
extern int32_t g_obFail;
extern int32_t g_obTicks;
extern int32_t g_obSent;
extern int32_t g_pNoclip;
extern int32_t g_gmSpeed;
extern int32_t g_gmGravity;
extern int32_t g_padStick;
extern int32_t g_obSel;
extern int32_t g_obDist;
extern int32_t g_obFreeze;
extern int32_t g_pNoclipSpeed;
extern int32_t g_gdReq;
extern int32_t g_gdModel;
extern int32_t g_gdGun;
extern int32_t g_gdHold;
extern int32_t g_gdMade;
extern int32_t g_gdFail;
extern int32_t g_gdArmed;
extern int32_t g_anReq;
extern int32_t g_anWho;
extern int32_t g_anGroup;
extern int32_t g_gdHealth;
extern int32_t g_gdFight;
extern int32_t g_gdRide;
extern int32_t g_anIntro;
extern int32_t g_wdMax;
extern uint32_t g_wpLast, g_wpResult;
extern int32_t g_vTyres;
extern int32_t g_espOn;
extern int32_t g_espAnimals;
extern int32_t g_espDead;
extern int32_t g_espLeft;
extern int32_t g_espColLine;
extern int32_t g_espColBone;
extern float g_espDepth;
extern int32_t g_valRev;
extern int32_t g_scrollRev;
extern int32_t g_sel;
extern int32_t g_first;
extern int32_t g_imgDict;
extern int32_t g_placeCat;
extern int32_t g_secretCat;
extern int32_t g_modelCat;
extern int32_t g_ofCount;
extern int32_t g_wdN[3];
extern int32_t g_wdSex;
extern int32_t g_wdGroupN;
extern int32_t g_fxList;
extern int32_t g_vehClass;
extern int32_t g_vcGroup;
extern int32_t g_wdGroup;
extern int32_t g_wdCat;
extern int32_t g_fontTarget;
extern bool g_lblQuiet;
extern int32_t g_lblNext;
extern void* g_ofItems;
extern int32_t g_wdGroupFirst;
extern int32_t g_wdFirst[3];
extern int32_t g_pvShown;
extern int32_t g_blipSorted;
extern uint16_t g_blipOrder[1609];
extern const char* g_sepLbl[48];
extern float g_sepW[48];
extern uint32_t g_dbgSig[2];
extern int32_t g_handle0;
extern int32_t g_fakeFrames;
extern int32_t g_fakePad;
extern int32_t g_prevBack;
extern int32_t g_prevOk;
extern int32_t g_prevCombo;
extern int32_t g_depth;
extern int32_t g_stackPage[8];
extern int32_t g_stackSel[8];
extern int32_t g_navHeld;
extern int32_t g_navFrames;
extern int32_t g_lrHeld;
extern int32_t g_lrFrames;

#endif
