/* Cyfrowa część DAC TXW81x, z buforem DMA mono i wyjściem SDL2. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "cpu.h"
#include "frontend.h"

enum { ENABLE, DMA_CTRL, DMA_ADDR = 3, DMA_LEN = 5, STATUS = 9, IRQ_MASK, CLOCK };
enum { CODEC_CTRL = 0x7c / 4, CODEC_SRC, CODEC_DST, CODEC_LEN };
static uint32_t regs[CODEC_LEN + 1];
static uint32_t remaining, position, irq_position;
static uint32_t codec_remaining;
static unsigned rate, host_rate;
static uint64_t frames, nonzero, queued;
static SDL_AudioDeviceID device;
static int host_checked;
static FILE *capture;

void raise_irq(int n);

int audio_handles(uint32_t address)
{
    uint32_t offset = address - AUDIO_BASE;
    return offset < 0x30 || (offset >= 0x7c && offset < 0x8c);
}

static unsigned sample_rate(void)
{
    /* a = konfiguracja dzielnika w SDK, b i c = dwa pola zegara DAC. */
    static const unsigned rates[16] = {
        [0] = 48000, [1] = 24000, [2] = 12000,
        [4] = 44100, [5] = 22050, [6] = 11025,
        [8] = 32000, [9] = 16000, [10] = 8000,
    };
    return rates[regs[CLOCK] & 15];
}

static void output(int16_t *samples, size_t count)
{
    if (!host_checked) {
        const char *path = getenv("U7_PCM_OUT");
        if (path && !(capture = fopen(path, "wb"))) perror(path);
        host_checked = 1;
    }
    frames += count;
    for (size_t i = 0; i < count; i++) nonzero += samples[i] != 0;
    if (capture) fwrite(samples, sizeof *samples, count, capture);
    if (getenv("U7_NOSDL") || getenv("U7_NO_AUDIO")) return;
    unsigned playback_rate = rate * settings.speed / 100;
    if (host_rate != playback_rate) {
        if (device) SDL_CloseAudioDevice(device);
        host_rate = playback_rate;
        device = 0;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            SDL_AudioSpec want = { .freq = playback_rate, .format = AUDIO_S16SYS, .channels = 1, .samples = 256 };
            device = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        }
        if (device) SDL_PauseAudioDevice(device, 0);
        else fprintf(stderr, "SDL audio: %s\n", SDL_GetError());
    }
    if (!device || SDL_GetQueuedAudioSize(device) > playback_rate * sizeof *samples / 5) return;
    for (size_t i = 0; i < count; i++) samples[i] = samples[i] * settings.volume / 100;
    if (!SDL_QueueAudio(device, samples, count * sizeof *samples)) queued += count;
}

static uint32_t buffer_samples(void) { return (regs[DMA_LEN] & 0xffff) + 1; }

/* progi jak w sterowniku SDK (BIG EATER 0x38022de8): pole połowy = bajty/256 − 1,
   pole końca = bajty/128 − 1, czyli jednostka 64 próbek 16-bitowych */
static uint32_t half_period(void) { return (((regs[DMA_CTRL] >> 16) & 255) + 1) * 64; }
static uint32_t full_period(void) { return (((regs[DMA_CTRL] >> 24) & 255) + 1) * 64; }

static uint32_t segment_samples(void)
{
    uint32_t half = half_period(), full = full_period();
    uint32_t threshold = irq_position < half && half < full ? half : full;
    uint32_t count = buffer_samples() - position;
    return count < threshold - irq_position ? count : threshold - irq_position;
}

static void schedule(void)
{
    rate = sample_rate();
    if (rate && (regs[ENABLE] & 1) && (regs[DMA_CTRL] & 0x11) == 0x11) {
        if (position >= buffer_samples()) position = 0;
        if (irq_position >= full_period()) irq_position = 0;
        remaining = ((uint64_t)segment_samples() * 240000000 + rate - 1) / rate;
    } else {
        remaining = position = irq_position = 0;
    }
}

uint32_t audio_next_event(void)
{
    if (codec_remaining && (!remaining || codec_remaining < remaining)) return codec_remaining;
    return remaining;
}

static void decode_alaw(void)
{
    const uint32_t count = ((regs[CODEC_LEN] & 0xffff) + 1) * 2;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t in = (uint64_t)regs[CODEC_SRC] + i, out = (uint64_t)regs[CODEC_DST] + 2 * i;
        uint8_t *src = in <= UINT32_MAX ? mem_ptr(in) : NULL;
        if (!src || out >= UINT32_MAX || !mem_ptr(out) || !mem_ptr(out + 1)) break;
        unsigned code = *src ^ 0x55;
        unsigned segment = (code >> 4) & 7;
        int value = ((code & 15) << 4) + (segment ? 0x108 : 8);
        if (segment > 1) value <<= segment - 1;
        wr(out, (uint16_t)(code & 0x80 ? value : -value), 2);
    }
    regs[CODEC_CTRL] &= ~0x10u;
    regs[STATUS] |= 1u << 14;
    if (regs[IRQ_MASK] & (1u << 14)) raise_irq(15);
}

void audio_advance(uint32_t cycles)
{
    if (codec_remaining) {
        if (cycles >= codec_remaining) { codec_remaining = 0; decode_alaw(); }
        else codec_remaining -= cycles;
    }
    while (remaining && cycles >= remaining) {
        cycles -= remaining;
        const uint32_t segment = segment_samples();
        const uint32_t end = position + segment;
        if (end > position) {
            const uint32_t base = regs[DMA_ADDR];
            int16_t samples[256];
            while (position < end) {
                size_t count = end - position;
                if (count > sizeof samples / sizeof samples[0]) count = sizeof samples / sizeof samples[0];
                for (size_t i = 0; i < count; i++, position++) {
                    uint64_t addr = (uint64_t)base + 2 * position;
                    uint8_t *lo = addr < UINT32_MAX ? mem_ptr(addr) : NULL;
                    uint8_t *hi = lo ? mem_ptr(addr + 1) : NULL;
                    samples[i] = hi ? (int16_t)(*lo | (*hi << 8)) : 0;
                }
                output(samples, count);
            }
            irq_position += segment;
            if (irq_position == half_period()) regs[STATUS] |= 1;
            if (irq_position == full_period()) regs[STATUS] |= 2;
            if (regs[STATUS] & regs[IRQ_MASK] & 7) raise_irq(17);
        }
        schedule();
    }
    if (remaining) remaining -= cycles;
}

uint32_t audio_read(uint32_t address, int size)
{
    uint32_t offset = address - AUDIO_BASE;
    uint32_t value = regs[offset / 4] >> (8 * (offset & 3));
    return size == 4 ? value : value & ((1u << (size * 8)) - 1);
}

void audio_write(uint32_t address, uint32_t value, int size)
{
    uint32_t offset = address - AUDIO_BASE;
    unsigned reg = offset / 4;
    unsigned shift = 8 * (offset & 3);
    uint32_t mask = size == 4 ? UINT32_MAX : ((1u << (size * 8)) - 1) << shift;
    uint32_t old = regs[reg];
    uint32_t bits = (value << shift) & mask;
    if (reg == STATUS) regs[STATUS] &= ~bits;
    else regs[reg] = (old & ~mask) | bits;
    if (reg == IRQ_MASK) {
        if (regs[STATUS] & regs[IRQ_MASK] & 7) raise_irq(17);
        if (regs[STATUS] & regs[IRQ_MASK] & (1u << 14)) raise_irq(15);
    }
    if (reg == CODEC_CTRL && (regs[reg] & 0x11) == 0x11 && !(old & 0x10))
        codec_remaining = ((regs[CODEC_LEN] & 0xffff) + 1) * 2;
    if (reg == DMA_ADDR || reg == DMA_LEN) {
        position = 0;
        schedule();
    } else if ((reg == ENABLE && ((old ^ regs[reg]) & 1)) ||
               (reg == DMA_CTRL && ((old ^ regs[reg]) & 0xffff0011)) ||
               (reg == CLOCK && ((old ^ regs[reg]) & 15))) {
        schedule();
    }
}

void audio_reset(void)
{
    memset(regs, 0, sizeof regs);
    remaining = codec_remaining = position = irq_position = rate = 0;
    audio_flush();
}

void audio_flush(void)
{
    if (device) SDL_ClearQueuedAudio(device);
}

void audio_pause(int paused)
{
    if (device) SDL_PauseAudioDevice(device, paused);
}

size_t audio_state(StateRegion *regions)
{
    const StateRegion hardware[] = {
        REGION(regs), REGION(remaining), REGION(position), REGION(irq_position),
        REGION(codec_remaining), REGION(rate)
    };
    memcpy(regions, hardware, sizeof hardware);
    return sizeof hardware / sizeof hardware[0];
}

void audio_finish(void)
{
    fprintf(stderr, "DAC: próbek=%llu niezerowych=%llu SDL=%llu\n",
            (unsigned long long)frames, (unsigned long long)nonzero, (unsigned long long)queued);
    if (device) SDL_CloseAudioDevice(device);
    if (capture) fclose(capture);
}
