AMIGA ?= /opt/amiga
CC = $(AMIGA)/bin/m68k-amigaos-gcc
AS = $(AMIGA)/bin/vasmm68k_mot
CFLAGS ?= -m68000 -O2 -Wall -Wextra -mcrt=nix13 -DAMITCP13_OS13
INCLUDES = -I/opt/amitcp13/include -I/opt/amiga-netinclude/include

BUILD_DIR = build
TARGET = $(BUILD_DIR)/MajaPlayer
SOURCES = src/main.c
ASM_OBJECTS = $(BUILD_DIR)/ptplayer_wrapper.o

.PHONY: all clean debug

all: $(TARGET)

debug: CFLAGS += -DMAJAPLAYER_DEBUG=1
debug: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# Use NDK 2+ declarations for gated library calls. Keep the 1.3 startup and runtime.
$(TARGET): $(SOURCES) tools/icon.py tools/check_chip.py src/deck.h src/workbench.h src/wb_layout.h src/display.h src/vu.h src/controls.h $(ASM_OBJECTS) | $(BUILD_DIR)
	$(CC) $(filter-out -mcrt=%,$(CFLAGS)) -mcrt=nix20 $(INCLUDES) -c $(SOURCES) -o $(BUILD_DIR)/main.o
	$(CC) $(CFLAGS) -o $@ $(BUILD_DIR)/main.o $(ASM_OBJECTS)
	python3 tools/check_chip.py $@
	python3 tools/icon.py

$(BUILD_DIR)/ptplayer_wrapper.o: src/ptplayer_wrapper.asm src/panel.raw src/reels.raw src/detail.raw thirdparty/minimod/ptplayer.asm thirdparty/minimod/ptplayer-oscompat.asm | $(BUILD_DIR)
	$(AS) -Fhunk -kick1hunks -quiet -Ithirdparty/minimod -o $@ $<

clean:
	rm -rf $(BUILD_DIR)

.PHONY: test
test: | $(BUILD_DIR)
	cc -std=c99 -O1 -fsanitize=undefined,bounds -fno-sanitize-recover=all tests/deck.c -o build/check
	build/check
	cc -std=c99 -O1 -fsanitize=undefined,bounds -fno-sanitize-recover=all tests/vu.c -o build/check-vu
	build/check-vu

.PHONY: test68k
test68k: | $(BUILD_DIR)
	python3 tests/replay.py
	$(AS) -Fhunk -kick1hunks -quiet -Ithirdparty/minimod -o build/replay.o build/test_wrapper.asm
	$(CC) -m68000 -mcrt=nix13 -O1 tests/replay.c build/replay.o -o build/check-replay
	vamos -C 68000 -m 4096 build/check-replay
	$(CC) -m68000 -mcrt=nix13 -O1 tests/vu.c -o build/check-vu68k
	vamos -C 68000 -m 4096 build/check-vu68k
	$(CC) -m68000 -mcrt=nix20 -O2 -c tests/display.c -o build/display.o
	$(CC) -m68000 -mcrt=nix13 build/display.o -o build/check-display
	vamos -C 68000 -m 4096 build/check-display
