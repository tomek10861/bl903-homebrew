/* Start programów SPARKSOME w trybie „gościa” (C-SKY ABIv2, CK803).

   Obraz na konsolę = oryginalny program BIG EATER (gospodarz) + nasz program
   doklejony za nim (tools/make_host_image.py). Gospodarz uruchamia się normalnie
   i jego SDK inicjalizuje sprzęt właściwy dla płytki: zegary, piny, panel LCD,
   podświetlenie i DAC. W pętli gry gospodarz woła funkcję wysyłania klatki;
   to wywołanie jest przekierowane do hook_entry. Dopóki DAC gospodarza nie
   ruszy, hook_entry czyści klatkę (ekran pozostaje czarny) i oddaje ją
   oryginalnej funkcji (HOST_SEND). Potem przejmuje procesor: wyłącza przerwania
   gospodarza, ustawia własne wektory i stos, zeruje .bss i woła main(). */
    .section .vectors, "ax"
    .balign 1024
    .global __vectors
__vectors:
    .long takeover
    .rept 127
    .long irq_entry
    .endr

/* licznik wywołań — w .data, bo .bss gościa leży w stercie gospodarza i przed
   przejęciem nie wolno go dotykać */
    .data
    .align 2
    .global hook_count
hook_count:
    .long 0

    .text
    .align 2
    .global hook_entry
hook_entry:
    lrw     r12, hook_count
    ldw     r13, (r12, 0)
    addi    r13, 1
    stw     r13, (r12, 0)
    cmphsi  r13, HOOK_MAX           /* awaryjnie: przejęcie po HOOK_MAX klatkach */
    bt      takeover
    cmphsi  r13, HOOK_MIN
    bf      1f
    lrw     r1, 0x40008000          /* DAC gospodarza już działa? */
    ldw     r1, (r1, 0)
    andi    r1, r1, 1
    bnez    r1, takeover
1:  mov     r1, r0                  /* czarna klatka gospodarza: 320×240×2 bajty */
    lrw     r2, 153600
    addu    r2, r1
    movi    r3, 0
2:  stw     r3, (r1, 0)
    stw     r3, (r1, 4)
    stw     r3, (r1, 8)
    stw     r3, (r1, 12)
    addi    r1, 16
    cmphs   r1, r2
    bf      2b
    lrw     r12, HOST_SEND          /* r0 i r15 nietknięte: zwykłe wywołanie oryginału */
    jmp     r12

    .global takeover
takeover:
    psrclr  ee, ie
    lrw     r0, 0xaaaa              /* karmienie watchdoga gospodarza (dalej w przerwaniu CORET) */
    lrw     r1, 0x40015004
    stw     r0, (r1, 0)
    lrw     r0, 0xffffffff          /* VIC: wyłączenie i skasowanie przerwań gospodarza */
    lrw     r1, 0xe000e180
    stw     r0, (r1, 0)
    stw     r0, (r1, 4)
    lrw     r1, 0xe000e280
    stw     r0, (r1, 0)
    stw     r0, (r1, 4)
    lrw     r0, __vectors
    mtcr    r0, cr<1, 0>            /* VBR */
    lrw     r0, __stack_top
    mov     sp, r0
    lrw     r1, __bss_start
    lrw     r2, __bss_end
    movi    r3, 0
3:  cmphs   r1, r2
    bt      4f
    stw     r3, (r1, 0)
    addi    r1, 4
    br      3b
4:  jbsr    platform_tick_start     /* takt 1 ms i watchdog przed main */
    jbsr    main
5:  br      5b

/* pętla oczekiwania: emulator rozpoznaje ją po znaczniku SPKIDLE (emu/machine.c)
   i przy adresie spk_idle+4 przeskakuje do następnego zdarzenia */
    .align 2
    .global spk_idle
spk_idle:
    nop
    nop
    rts

    .section .rodata
    .align 2
    .global spk_idle_marker
spk_idle_marker:
    .ascii  "SPKIDLE\0"
    .long   spk_idle

/* Wspólna obsługa wyjątków: zapis rejestrów ulotnych, numer wektora z PSR[23:16]
   przekazany do irq_dispatch(vec) w C. Bez zagnieżdżania. */
    .text
    .align 2
irq_entry:
    subi    sp, 32
    subi    sp, 32
    stm     r0-r13, (sp)
    stw     r15, (sp, 56)
    mfcr    r0, psr
    lsri    r0, r0, 16
    zextb   r0, r0
    jbsr    irq_dispatch
    ldw     r15, (sp, 56)
    ldm     r0-r13, (sp)
    addi    sp, 32
    addi    sp, 32
    rte
