# Native build + screenshot harness (the Miyoo build is build-miyoo.sh)
MONO = deps/monocypher/monocypher.c deps/monocypher/monocypher-ed25519.c
SRC = $(wildcard src/*.c) $(MONO)
CFLAGS ?= -O2 -Wall -Wextra
SDLC := $(shell sdl-config --cflags)
SDLL := $(shell sdl-config --libs)
build/miychat-native: $(SRC) $(wildcard src/*.h)
	gcc $(CFLAGS) -DOTA_ALLOW_PUBKEY_ENV $(SDLC) -o $@ $(SRC) $(SDLL)
build/fonts.dat: tools/genfonts.py assets/fontsrc/VT323-Regular.ttf
	python3 tools/genfonts.py assets/fontsrc/VT323-Regular.ttf $@ 16:400 16:700 20:400 20:700 24:700
	python3 tools/genfonts.py --all assets/fontsrc build/fonts >/dev/null
shots: build/miychat-native build/fonts.dat
	mkdir -p build/shots && SDL_VIDEODRIVER=dummy MC_ASSETS=build build/miychat-native --shots build/shots
.PHONY: shots
