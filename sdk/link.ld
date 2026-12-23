/* Program-gość: linkowany zaraz za obrazem gospodarza (BIG EATER kończy się
   w 0x3802D510). Kod i dane muszą się skończyć przed 0x38063D10 — do tego
   adresu gospodarz niczego nie zapisuje przed przejęciem (sprawdza to
   tools/make_host_image.py). .bss leży dalej, w stercie gospodarza, i jest
   zerowane dopiero przy przejęciu. */
OUTPUT_ARCH(csky)
ENTRY(takeover)
MEMORY {
    PSRAM (rwx) : ORIGIN = 0x3802d800, LENGTH = 0x3d2800
}
SECTIONS {
    .text : {
        KEEP(*(.vectors))
        *(.text .text.*)
        *(.rodata .rodata.*)
        KEEP(*(.rodata))
        . = ALIGN(4);
    } > PSRAM
    .data : { *(.data .data.*) *(.sdata .sdata.*) . = ALIGN(4); } > PSRAM
    __image_end = .;
    .bss (NOLOAD) : {
        . = ALIGN(16);
        __bss_start = .;
        *(.bss .bss.*) *(.sbss .sbss.*) *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > PSRAM
    /* SRAM po przejęciu: bufor ramki 0x20010000 (150 KB), audio 0x20036000,
       stos 0x20037000..0x2003f000; DFPA (0x20043800) zostaje nietknięte */
    __stack_top = 0x2003f000;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
