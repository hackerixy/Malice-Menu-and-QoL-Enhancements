# Homebrew clang/LLD 22.1.8 = the toolchain recorded in the original's .comment (brew install llvm@22 lld@22).
CLANG := /opt/homebrew/opt/llvm@22/bin/clang
LD := /opt/homebrew/opt/lld@22/bin/ld.lld
# The original is one translation unit (every function local, cross-module inlining, definition-order layout).
# ThinLTO-free full LTO plus the version script (local: *) reproduces that: everything is internalised and inlined
# across modules. Entry points reached only by the loader (by symbol offset) are kept alive with -u; the loader-
# written globals are listed too so LTO cannot constant-fold their zero initialisers. teleport_tick/gfx_tick are
# out of line in the original (single callers: script_hook 0x467, acq_hook 0xc5f5); -u keeps them that way.
CFLAGS := -Isrc -target x86_64-pc-freebsd12-elf -ffreestanding -fno-builtin -nostdlib -fPIC -Oz -std=gnu17 -mavx2 -mfma -mbmi -mbmi2 -momit-leaf-frame-pointer -flto -Wall -Wextra
KEEP := g_plugins g_wear g_own g_marks g_txOn g_txN g_txSeen g_replay g_rpLog g_cyLog g_lgState g_lgTexture g_lgKey g_radio g_rdSeen g_rdR2 kTurtle g_skipLogos g_introOn g_fnSound g_sndLog g_introPlay script_hook pad_hook acq_hook teleport_tick gfx_tick g_orig g_args g_game_base g_fnGettimeofday g_fnUtcToLocal g_acq_orig g_ldLog g_cars g_csLog g_csText g_csReq g_csSlot g_lkLog g_ptBtn g_ptLog g_actLog g_actN
# Globals the code only writes (debug event ring, hook log, …): the original is a non-LTO TU where external-linkage
# globals cannot be dropped, so their stores stay. Under LTO they would be internalised and the stores deleted.
KEEP += g_vfNear g_vfSeen g_vfPx g_vfPy g_vfPz g_vfDx g_vfDy g_vfSx g_vfSy g_vfSz g_vfResult \
        g_vfReason g_vfPhase g_vfStatus g_vfRet g_vfTimer g_vfGuard g_vfP1 g_vfP2 g_vfModel \
        g_vsPhase g_vsTimer g_vsStatus g_vsRet g_vsFails g_vsHits g_vsModel \
        g_vsLast g_vsOld g_vsIdx g_vsReplace g_vsInside g_vsPrefetch g_vsLongWait g_vsDist \
        g_evt g_hookLog g_dbgOn g_padTsc g_dbgSig g_dbgX g_dbgW g_dbgY g_dbgThrW g_dbgThrR g_animOn g_iconsOn \
	g_vsDist g_fakeFrames g_fakePad g_wpOk g_wpFail g_wpLast g_wpResult g_gdMade g_gdFail g_gdArmed g_obMade g_obFail g_obTicks g_obSent g_cfg g_cfgText g_ptMade g_ptFail g_ptLast g_stOk g_stFail g_picSeen
LDFLAGS := -shared -Bsymbolic --pack-dyn-relocs=relr --no-undefined -z max-page-size=0x4000 --build-id=none -e menu_entry -T menu.ld $(addprefix -u ,$(KEEP))
SOURCES := $(wildcard src/*.c src/tables/*.c)
OBJECTS := $(patsubst src/%.c,build/%.o,$(SOURCES))

.PHONY: all clean
all: MaliceMenu.elf
MaliceMenu.elf: $(OBJECTS) menu.ld Makefile
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)
# Assembly that uses C symbols by name: LTO would not see that.
build/code_stubs.o: CFLAGS += -fno-lto
build/%.o: src/%.c Makefile
	@mkdir -p $(dir $@)
	$(CLANG) $(CFLAGS) -MMD -MP -c $< -o $@
clean:
	rm -rf build MaliceMenu.elf
-include $(OBJECTS:.o=.d)
