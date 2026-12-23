/* Regresje interpretera i MMIO bez uruchamiania firmware. */
#include <assert.h>
#include "cpu.h"
#include "audio.h"

uint32_t (*mmio_read_hook)(uint32_t, int, int *);
int (*mmio_write_hook)(uint32_t, uint32_t, int);
uint32_t mmio_read(uint32_t a, int sz)
{
    int handled;
    uint32_t value = mmio_read_hook(a, sz, &handled);
    assert(handled);
    return value;
}
void mmio_write(uint32_t a, uint32_t v, int sz) { assert(mmio_write_hook(a, v, sz)); }
void sdl_present(uint16_t (*screen)[320]) { (void)screen; }
int sdl_poll(void) { return 0; }
uint32_t adkey_read(uint32_t a) { (void)a; return 0xfff; }
uint32_t keys, keys2;

int board_irq(void);
void board_advance(uint32_t n);
uint32_t board_next_event(void);

int main(void)
{
    const uint32_t ram = 0x20000000, vic = 0xe000e100, lcd = 0x40007000;
    mem_map(ram, 0x20000);
    cpu.code_lo = ram;
    cpu.code_hi = ram + 0x20000;
    wr(ram, 0x30023001, 4); /* movi r0, 1; movi r0, 2 */
    cpu.pc = ram + 2;
    assert(step() == 0 && cpu.r[0] == 2);
    wr(ram, 0x30043003, 4);
    cpu.pc = ram + 2;
    assert(step() == 0 && cpu.r[0] == 4);
    wr(ram + 0xfffe, 0xabcd1234, 4);
    assert(rd(ram + 0xfffe, 4) == 0xabcd1234);

    const uint32_t timer = 0xe000e010;
    wr(timer + 4, 240000, 4);
    wr(timer, 3, 4);
    wr(lcd + 0x38, ram, 4);
    wr(lcd + 0x40, 1, 4);
    wr(lcd + 4, 1u << 20, 4);
    assert(board_next_event() == 20000);
    board_advance(19999);
    assert(!(rd(lcd + 0x18, 4) & 1));
    board_advance(board_next_event());
    assert(rd(lcd + 0x18, 4) & 1);
    wr(lcd + 0x18, 1, 4);
    assert(!(rd(lcd + 0x18, 4) & 1));

    cpu.cr[1] = ram;
    wr(ram + 36 * 4, ram + 0x400, 4);
    wr(vic, 1u << 4, 4);
    set_psr(0x80000000);
    assert(!board_irq());
    set_psr(0x80000040);
    cpu.waiting = 1;
    uint32_t resume = cpu.pc;
    assert(board_irq() && !cpu.waiting && cpu.pc == ram + 0x400);
    assert(cpu.cr[4] == resume && cpu.cr[2] == 0x80000040);
    assert(!(rd(vic + 0x100, 4) & (1u << 4)));

    /* A-law według G.711, dwa bajty wejścia w jednym słowie kodeka. */
    const uint32_t audio = AUDIO_BASE;
    wr(ram + 0x420, 0x55d5, 2);
    wr(audio + 0x28, 1u << 14, 4);
    wr(audio + 0x80, ram + 0x420, 4);
    wr(audio + 0x84, ram + 0x430, 4);
    wr(audio + 0x88, 0, 4);
    wr(audio + 0x7c, 0x11, 4);
    assert(board_next_event() == 2);
    board_advance(2);
    assert(rd(ram + 0x430, 4) == 0xfff80008);
    assert(rd(vic + 0x100, 4) & (1u << 15));
    assert(rd(audio + 0x24, 4) == (1u << 14));
    wr(audio + 0x24, 1u << 14, 4);
    assert(rd(audio + 0x24, 4) == 0);

    /* Jednostka progów DAC to 64 próbki (jak w SDK, BIG EATER 0x38022de8):
       pole połowy 0 -> 64 próbki, pole pełnego okresu 1 -> 128 próbek. */
    wr(timer, 0, 4);
    wr(audio + 0x2c, 10, 4);
    wr(audio + 0x28, 3, 4);
    wr(audio + 0x0c, ram + 0x430, 4);
    wr(audio + 0x14, 127, 4);
    wr(audio + 0x04, 0x01000011, 4);
    wr(audio, 1, 4);
    assert(board_next_event() == 1920000);
    board_advance(1920000);
    assert((rd(audio + 0x24, 4) & 3) == 1);
    wr(audio + 0x24, 1, 4);
    board_advance(1920000);
    assert((rd(audio + 0x24, 4) & 3) == 2);
    assert(rd(vic + 0x100, 4) & (1u << 17));
    audio_finish();
    return 0;
}
