# Gra NEON RAID dla BL-903 (C-SKY CK803). Wymaga csky-elf-gcc (runs/toolchain/prefix/bin).
# Program działa jako gość gry BIG EATER (sdk): build/neonraid.bin to obraz
# „gospodarz + gość” gotowy do włożenia do dumpu. Micromod, czcionka i logo z demo/sparksome.
TC      ?= ../../runs/toolchain/prefix/bin
CC      := $(TC)/csky-elf-gcc
OBJCOPY := $(TC)/csky-elf-objcopy
SP      := ../sparksome
B       := build
NAME    := neonraid
CFLAGS  := -mcpu=ck803 -mlittle-endian -O2 -ffreestanding -fno-builtin -nostdlib -fno-tree-loop-distribute-patterns $(EXTRA) \
           -Wall -Wno-misleading-indentation -I$(B) -I$(SP)/third_party/micromod -I$(SP)/third_party/font8x8
OBJS_EXTRA := $(B)/game.o $(B)/micromod.o

all: $(B)/$(NAME).img

include ../../sdk/host.mk

$(B):
	mkdir -p $(B)
$(B)/logo.h: $(SP)/assets/sparksome_logo.svg $(SP)/tools/svg2logo.py | $(B)
	python3 -I $(SP)/tools/svg2logo.py $< 200 $@ > /dev/null
$(B)/slogo.h: $(SP)/assets/sparksome_logo.svg $(SP)/tools/svg2logo.py | $(B)
	python3 -I $(SP)/tools/svg2logo.py $< 64 $@.tmp > /dev/null
	sed -e 's/LOGO_/SLOGO_/g' -e 's/logo_/slogo_/g' $@.tmp > $@ && rm $@.tmp
$(B)/sin.h: tools/mksin.py | $(B)
	python3 -I tools/mksin.py $@
$(B)/neonraid.mod: tools/mkmusic.py $(SP)/tools/makemod.py | $(B)
	python3 -I tools/mkmusic.py $@
$(B)/music.h: $(B)/neonraid.mod $(SP)/tools/bin2c.py
	python3 -I $(SP)/tools/bin2c.py $< music_mod $@

$(B)/game.o: game.c ../../sdk/platform.h ../../sdk/hw.h $(B)/logo.h $(B)/slogo.h $(B)/sin.h $(B)/music.h
	$(CC) $(CFLAGS) -I../../sdk -c $< -o $@
$(B)/micromod.o: $(SP)/third_party/micromod/micromod.c $(SP)/third_party/micromod/micromod.h | $(B)
	$(CC) $(CFLAGS) -w -c $< -o $@

clean:
	rm -rf $(B)
.PHONY: all clean
