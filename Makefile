# ImageWriter II colour driver for macOS
CC      ?= clang
# Universal (Apple silicon + Intel) when the compiler can build for arm64.
# Older Xcode versions on Intel Macs can't, so those build Intel-only.
HAVE_ARM64 := $(shell echo 'int main(void){return 0;}' | $(CC) -arch arm64 -x c - -o /dev/null 2>/dev/null && echo yes)
ARCHS   ?= $(if $(HAVE_ARM64),-arch arm64) -arch x86_64
# Intel builds run on macOS 10.13 and later; arm64 always targets 11.0+.
MACOS_MIN ?= 10.13
CFLAGS  ?= -O2 -Wall -Wextra -Wno-unused-parameter
CFLAGS  += $(ARCHS) -mmacosx-version-min=$(MACOS_MIN) -Isrc
BUILD   := build

CORE    := src/iw2_color.c src/iw2_encode.c src/iw2_page.c
HDRS    := src/iw2.h src/mp2_tables.h src/iw2_sim.h

all: $(BUILD)/rastertoiw2 $(BUILD)/iw2serial $(BUILD)/iw2tool

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/rastertoiw2: src/rastertoiw2.c $(CORE) $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -Wno-deprecated-declarations -o $@ src/rastertoiw2.c $(CORE) -lcups -lcupsimage

$(BUILD)/iw2serial: src/iw2serial.c | $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/iw2serial.c

$(BUILD)/iw2tool: src/iw2tool.c src/iw2_sim.c $(CORE) $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/iw2tool.c src/iw2_sim.c $(CORE) -lz \
		-framework ApplicationServices -framework ImageIO -framework CoreFoundation

# Regenerate the tables from the original driver (needs the .sit extracted
# into legacy/, see README).
tables:
	python3 tools/extract_tables.py "legacy/MacPalette II/MacPalette II.rsrc" > src/mp2_tables.h

$(BUILD)/test_roundtrip: tests/test_roundtrip.c src/iw2_encode.c src/iw2_sim.c $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/test_roundtrip.c src/iw2_encode.c src/iw2_sim.c -lz

test: all $(BUILD)/test_roundtrip
	./tests/run_tests.sh

clean:
	rm -rf $(BUILD) out

.PHONY: all tables test clean
