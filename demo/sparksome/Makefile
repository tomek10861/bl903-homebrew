# Demo SPARKSOME dla BL-903 (C-SKY CK803). Wymaga csky-elf-gcc (runs/toolchain/prefix/bin).
# Program działa jako gość gry BIG EATER (sdk): build/sparksome.bin to obraz
# „gospodarz + gość” gotowy do włożenia do dumpu.
TC      ?= ../../runs/toolchain/prefix/bin
CC      := $(TC)/csky-elf-gcc
OBJCOPY := $(TC)/csky-elf-objcopy
B       := build
NAME    := sparksome
CFLAGS  := -mcpu=ck803 -mlittle-endian -O2 -ffreestanding -fno-builtin -nostdlib -fno-tree-loop-distribute-patterns \
           -Wall -Wno-misleading-indentation -I. -I$(B) -Ithird_party/micromod -Ithird_party/font8x8
LOGO_SVG ?= assets/sparksome_logo.svg
OBJS_EXTRA := $(B)/demo.o $(B)/micromod.o

all: $(B)/$(NAME).img

include ../../sdk/host.mk

$(B):
	mkdir -p $(B)
$(B)/logo.h: $(LOGO_SVG) tools/svg2logo.py | $(B)
	python3 -I tools/svg2logo.py $< 240 $@ > /dev/null
$(B)/tables.h: tools/mktables.py | $(B)
	python3 -I tools/mktables.py $@
$(B)/sparksome.mod: tools/makemod.py | $(B)
	python3 -I tools/makemod.py $@
$(B)/music.h: $(B)/sparksome.mod tools/bin2c.py
	python3 -I tools/bin2c.py $< music_mod $@

$(B)/demo.o: demo.c ../../sdk/platform.h ../../sdk/hw.h $(B)/logo.h $(B)/tables.h $(B)/music.h
	$(CC) $(CFLAGS) -I../../sdk -c $< -o $@
$(B)/micromod.o: third_party/micromod/micromod.c third_party/micromod/micromod.h | $(B)
	$(CC) $(CFLAGS) -w -c $< -o $@

clean:
	rm -rf $(B)
.PHONY: all clean
