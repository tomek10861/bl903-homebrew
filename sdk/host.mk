# Wspólne reguły budowy programu-gościa (sdk/start.S) i obrazu z gospodarzem.
# Program ustawia przed dołączeniem: NAME (nazwa wyjścia), OBJS_EXTRA (własne obiekty), B, TC, CC, OBJCOPY.
CM        := ../../sdk
ROOT      := ../..
HOST      ?= $(ROOT)/analysis/code/code_BIG EATER.bin
HOST_SHA  := a89357655e4377bd4e29df8609fce074aee3c0ca829a1a8071559cb349aca1fe
HOST_SEND := 0x38017048
HOST_CALL := 0x380095a8
NM        := $(TC)/csky-elf-nm
CFLAGS    += -I$(CM) -DHOST_SEND=$(HOST_SEND) -DHOOK_MIN=3 -DHOOK_MAX=400
SYM        = $(NM) $(B)/$(NAME).elf | awk '$$3 == "$(1)" { print "0x" $$1 }'

$(B)/start.o: $(CM)/start.S | $(B)
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/platform.o: $(CM)/platform.c $(CM)/platform.h $(CM)/hw.h | $(B)
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/$(NAME).elf: $(B)/start.o $(B)/platform.o $(OBJS_EXTRA) $(CM)/link.ld
	$(CC) $(CFLAGS) -T $(CM)/link.ld -o $@ $(B)/start.o $(B)/platform.o $(OBJS_EXTRA) -lgcc
$(B)/$(NAME).raw: $(B)/$(NAME).elf
	$(OBJCOPY) -O binary -R .bss $< $@
# obraz dla emulatora: własny start (boot.S) + program, bez kodu konsoli
$(B)/boot.raw: $(CM)/boot.S $(B)/$(NAME).elf
	$(CC) $(CFLAGS) -DTAKEOVER=$$($(call SYM,takeover)) -Wl,--section-start=.vectors=0x38000000 -Wl,-e,boot -o $(B)/boot.elf $<
	$(OBJCOPY) -O binary $(B)/boot.elf $@
$(B)/$(NAME).img: $(B)/$(NAME).raw $(B)/boot.raw $(ROOT)/tools/make_emu_image.py
	python3 -I $(ROOT)/tools/make_emu_image.py --boot $(B)/boot.raw --guest $< --guest-base $$($(call SYM,__vectors)) --out $@

# obraz na konsolę: gospodarz BIG EATER z Twojego dumpu + program (nie publikować)
console: $(B)/$(NAME).bin
.PHONY: console
$(B)/$(NAME).bin: $(B)/$(NAME).raw $(ROOT)/tools/make_host_image.py
	python3 -I $(ROOT)/tools/make_host_image.py --host "$(HOST)" --host-sha $(HOST_SHA) \
	    --guest $< --guest-base $$($(call SYM,__vectors)) --hook $$($(call SYM,hook_entry)) \
	    --call $(HOST_CALL) --send $(HOST_SEND) --out $@
