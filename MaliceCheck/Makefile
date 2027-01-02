ifndef PS5_PAYLOAD_SDK
$(error PS5_PAYLOAD_SDK is undefined)
endif
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

MaliceCheck.elf: source/main.c
	$(CC) -std=gnu17 -O2 -Wall -Wextra -o $@ source/main.c -lkernel_sys

# Minimal ELFDR launch probe: no networking, threads, or game-memory access.
MaliceElfDrTest.elf: source/elfdr_test.c
	$(CC) -std=gnu17 -O0 -Wall -Wextra -Wl,-e,main -o $@ source/elfdr_test.c -lkernel_sys

clean:
	rm -f MaliceCheck.elf MaliceElfDrTest.elf

.PHONY: clean
