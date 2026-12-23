# macOS i Linux. Wymaga SDL2: brew install sdl2 / apt install libsdl2-dev / dnf install SDL2-devel / pacman -S sdl2
ifeq ($(shell command -v sdl2-config 2>/dev/null),)
$(error Brak SDL2 (sdl2-config). macOS: brew install sdl2; Debian/Ubuntu: sudo apt install build-essential libsdl2-dev; Fedora: sudo dnf install gcc make SDL2-devel; Arch: sudo pacman -S base-devel sdl2)
endif
CFLAGS=-O2 -g -Iinc -w $(shell sdl2-config --cflags)
SDL_LIBS = $(shell sdl2-config --libs)
CORE = board.c cpu.c cskydec.c audio.c settings.c
U7_OUTPUT ?= u7emu
u7emu: machine.c sdl.c state.c $(CORE) board.h cpu.h cskydec.h audio.h state.h frontend.h
	$(CC) $(CFLAGS) -o "$(U7_OUTPUT)" machine.c sdl.c state.c $(CORE) $(SDL_LIBS)

.PHONY: test
test:
	@tmp=$$(mktemp -d) && trap 'rm -rf "$$tmp"' EXIT && \
		$(CC) $(CFLAGS) -o "$$tmp/coretest" coretest.c $(CORE) $(SDL_LIBS) && \
		env -u U7_NOSDL -u U7_NO_AUDIO SDL_AUDIODRIVER=dummy U7_FRAME_EVERY=0 \
			U7_PCM_OUT="$$tmp/pcm.raw" "$$tmp/coretest" 2>"$$tmp/log" && \
		cat "$$tmp/log" && grep -q 'DAC: próbek=128 niezerowych=2 SDL=128' "$$tmp/log" && \
		$(CC) $(CFLAGS) -o "$$tmp/sdltest" sdltest.c sdl.c settings.c $(SDL_LIBS) && \
		env -u U7_NOSDL -u U7_NOVIDEO SDL_VIDEODRIVER=dummy "$$tmp/sdltest"
