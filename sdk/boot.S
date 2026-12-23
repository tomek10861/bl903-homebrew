/* Samodzielny start dla emulatora: własny zamiennik gry-gospodarza.
   Trafia na początek obrazu .img (0x38000000), ustawia DAC na 8 kHz jak na konsoli
   i skacze do takeover w start.S. NIE inicjalizuje panelu, zegarów ani pinów, więc
   obrazu .img nie wgrywaj do konsoli: do tego służy `make console`. */
    .section .vectors, "ax"
    .long   boot
    .global boot
boot:
    lrw     r0, 10                  /* kod 8 kHz w rejestrze CLOCK */
    lrw     r1, 0x4000802c
    stw     r0, (r1, 0)
    lrw     r0, TAKEOVER
    jmp     r0
