# ios3ds launcher v2 (.3dsx) - needs devkitARM + libctru (DEVKITPRO set,
# e.g. `source ../../../rockbox-3ds/scripts/env.sh` or a normal devkitPro
# install).
#   make                  -> ../../build/launcher/ios3ds.3dsx
#   make CHANNEL=release  -> updater checks the newest GitHub release
#   make CHANNEL=main     -> updater checks the newest main commit (default)
ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO is not set)
endif
OUT   := ../../build/launcher
CTRU  := $(DEVKITPRO)/libctru
CC    := $(DEVKITPRO)/devkitARM/bin/arm-none-eabi-gcc
ARCH  := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

GIT_COMMIT := $(shell git -C ../.. rev-parse --short HEAD 2>/dev/null || echo unknown)
CHANNEL ?= main
LAUNCHER_CHANNEL ?= $(CHANNEL)
LAUNCHER_VERSION ?= $(shell git -C ../.. describe --always --tags --dirty 2>/dev/null || echo dev)
ifeq ($(strip $(LAUNCHER_VERSION)),)
LAUNCHER_VERSION := $(shell git -C ../.. describe --always --tags --dirty 2>/dev/null || echo dev)
endif

CFLAGS := -O2 -Wall -Wextra $(ARCH) -D__3DS__ -I$(CTRU)/include \
          -DIOS3DS_LAUNCHER_CHANNEL=\"$(LAUNCHER_CHANNEL)\" \
          -DIOS3DS_LAUNCHER_VERSION=\"$(LAUNCHER_VERSION)\" \
          -DIOS3DS_LAUNCHER_COMMIT=\"$(GIT_COMMIT)\"
LDFLAGS := -specs=3dsx.specs $(ARCH) -L$(CTRU)/lib
SOURCES := main.c ui.c slots.c update.c
OBJECTS := $(patsubst %.c,$(OUT)/%.o,$(SOURCES))

$(OUT)/ios3ds.3dsx: $(OUT)/ios3ds-launcher.elf $(OUT)/ios3ds.smdh
	$(DEVKITPRO)/tools/bin/3dsxtool $< $@ --smdh=$(OUT)/ios3ds.smdh

$(OUT)/ios3ds-launcher.elf: $(OBJECTS)
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJECTS) -lctru -lm -o $@

$(OUT)/%.o: %.c ui.h slots.h update.h
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/ios3ds.smdh:
	mkdir -p $(OUT)
	$(DEVKITPRO)/tools/bin/smdhtool --create "ios3ds" \
		"Boot iOS 4.2.1 (touch, updater, multi-rootfs)" "ios3ds" \
		$(CTRU)/default_icon.png $@

clean:
	rm -rf $(OUT)
.PHONY: clean
