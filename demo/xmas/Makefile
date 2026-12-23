# Świąteczne demo SPARKSOME dla BL-903 (C-SKY CK803). Wymaga csky-elf-gcc (runs/toolchain/prefix/bin).
# Gość gry BIG EATER (sdk): build/xmas.bin to obraz „gospodarz + gość” do dumpu.
TC      ?= ../../runs/toolchain/prefix/bin
CC      := $(TC)/csky-elf-gcc
OBJCOPY := $(TC)/csky-elf-objcopy
B       := build
NAME    := xmas
SP      := ../sparksome
CFLAGS  := -mcpu=ck803 -mlittle-endian -O2 -ffreestanding -fno-builtin -nostdlib -fno-tree-loop-distribute-patterns \
           -Wall -Wno-misleading-indentation -I. -I$(B) -I$(SP)/third_party/micromod -I$(SP)/third_party/font8x8
OBJS_EXTRA := $(B)/demo.o $(B)/micromod.o

all: $(B)/$(NAME).img

include ../../sdk/host.mk

$(B):
	mkdir -p $(B)
$(B)/logo.h: $(SP)/assets/sparksome_logo.svg $(SP)/tools/svg2logo.py | $(B)
	python3 -I $(SP)/tools/svg2logo.py $< 240 $@ > /dev/null
$(B)/sin.h: ../neonraid/tools/mksin.py | $(B)
	python3 -I $< $@
$(B)/jingle.mod: tools/makejingle.py | $(B)
	python3 -I $< $@
$(B)/music.h: $(B)/jingle.mod $(SP)/tools/bin2c.py
	python3 -I $(SP)/tools/bin2c.py $< music_mod $@
$(B)/demo.o: demo.c ../../sdk/platform.h ../../sdk/hw.h $(B)/logo.h $(B)/sin.h $(B)/music.h
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/micromod.o: $(SP)/third_party/micromod/micromod.c $(SP)/third_party/micromod/micromod.h | $(B)
	$(CC) $(CFLAGS) -w -c $< -o $@

clean:
	rm -rf $(B)
.PHONY: all clean
