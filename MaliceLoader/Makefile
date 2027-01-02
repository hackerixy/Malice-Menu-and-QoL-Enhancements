ifndef PS5_PAYLOAD_SDK
$(error PS5_PAYLOAD_SDK is undefined)
endif
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
# The SDK wrappers need an llvm-config whose --bindir holds clang AND ld.lld.

MENU_ELF ?= ../MaliceMenu/MaliceMenu.elf
PLUGINS ?= ../MalicePlugins
PLUGINS_ELF := $(PLUGINS)/plugins.elf
MALICE_SRC ?= ../MaliceMenu/src
CFLAGS := -std=gnu17 -O2 -Wall -Ibuild -I"$(MALICE_SRC)" -I"$(PLUGINS)/src" -DPLUGINS_ELF='"$(abspath $(PLUGINS_ELF))"'

all: MaliceLoader.elf MaliceAutoLoader.elf

MENU_SYMS := g_orig g_args g_game_base g_fnGettimeofday g_fnUtcToLocal g_acq_orig pad_hook acq_hook script_hook g_cfg g_cars g_introOn g_skipLogos g_fnSound g_marks g_wear g_own g_radio g_replay g_plugins

build/menu_syms.h: $(MENU_ELF)
	@mkdir -p build
	@{ echo "/* generated from $(MENU_ELF) */"; echo "#pragma once"; \
	   for s in $(MENU_SYMS); do \
	       v=`$(NM) $(MENU_ELF) | awk -v s=$$s '$$3 == s { print $$1 }'`; \
	       [ -n "$$v" ] || { echo "missing symbol $$s in $(MENU_ELF)" >&2; exit 1; }; \
	   $(NM) $(MENU_ELF) | awk -v s=$$s '$$3 == s { printf "#define MENU_SYM_%s 0x%sul\\n", s, $$1 }' >> $@; \
	   done; } > $@

# ELFDR starts payload execution at e_entry, so explicitly point it at main().
MaliceLoader.elf: source/main.c source/radio.c source/radio.h source/menu_blob.S source/plugins.inc source/memory.inc source/memory_stub.S build/menu_syms.h $(MENU_ELF) $(PLUGINS_ELF)
	$(CC) $(CFLAGS) -Wl,-e,main -DMENU_ELF='"$(abspath $(MENU_ELF))"' -o $@ source/main.c source/radio.c source/menu_blob.S source/memory_stub.S -lkernel_sys

MaliceAutoLoader.elf: source/main.c source/radio.c source/radio.h source/menu_blob.S source/plugins.inc source/memory.inc source/memory_stub.S build/menu_syms.h $(MENU_ELF) $(PLUGINS_ELF)
	$(CC) $(CFLAGS) -Wl,-e,main -DAUTO_START -DMENU_ELF='"$(abspath $(MENU_ELF))"' -o $@ source/main.c source/radio.c source/menu_blob.S source/memory_stub.S -lkernel_sys

clean:
	rm -rf build MaliceLoader.elf MaliceAutoLoader.elf

.PHONY: clean
