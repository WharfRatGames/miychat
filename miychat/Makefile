# Native build + screenshot harness (the Miyoo build is build-miyoo.sh)
SRC = src/main.c src/gfx.c src/ui.c
CFLAGS ?= -O2 -Wall -Wextra
SDLC := $(shell sdl-config --cflags)
SDLL := $(shell sdl-config --libs)
build/miychat-native: $(SRC) src/gfx.h src/ui.h
	gcc $(CFLAGS) $(SDLC) -o $@ $(SRC) $(SDLL)
build/fonts.dat: tools/genfonts.py deps/dl/PixelifySans-VF.ttf
	python3 tools/genfonts.py deps/dl/PixelifySans-VF.ttf $@ 16:400 16:700 20:400 20:700 24:700
shots: build/miychat-native build/fonts.dat
	mkdir -p build/shots && SDL_VIDEODRIVER=dummy MC_ASSETS=build build/miychat-native --shots build/shots
.PHONY: shots
