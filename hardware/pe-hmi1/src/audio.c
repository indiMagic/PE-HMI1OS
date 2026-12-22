/* Sound on the PE-HMI1: DAC12 channel 0 (P0_14, manual chapter 47) feeds the WM9001 speaker
 * amplifier, switched on by PA_4 (AUDIO_EN). GPT32EH0 overflows 48000 times a second (PCLKD 120 MHz /
 * 2500, chapter 23); each overflow (ICU event 0xB6) makes DMAC channel 0 (chapter 17) move the next
 * sample from a ring buffer to the DAC. The ring is a power of two in size and aligned to it, so the
 * DMA source address wraps by itself (extended repeat area) and tells where playback is. No interrupts.
 * Nothing is allocated until a Pod starts sound. */
#include <malloc.h>
#include <string.h>

#include "board.h"
#include "embrin/port.h"

#define RING_FRAMES 16384U /* 341 ms at 48 kHz */
#define RING_BYTES (RING_FRAMES * 2U)
#define RING_AREA_BITS 15U /* SARA: 2^15 = 32 KB */
#define MIDDLE 2048U       /* 12-bit DAC: silence */

/* DMAC channel 0 (17.2) */
#define DMAC0 0x40005000UL
#define DMSAR REG32(DMAC0 + 0x00)
#define DMDAR REG32(DMAC0 + 0x04)
#define DMCRA REG32(DMAC0 + 0x08)
#define DMCRB REG16(DMAC0 + 0x0C)
#define DMTMD REG16(DMAC0 + 0x10)
#define DMINT REG8(DMAC0 + 0x13)
#define DMAMD REG16(DMAC0 + 0x14)
#define DMCNT REG8(DMAC0 + 0x1C)
#define DMAST REG8(0x40005200)
#define ICU_DELSR0 REG32(0x40006280)
#define EVENT_GPT0_OVF 0xB6U

/* GPT32EH0 (23.2) */
#define GPT0 0x40078000UL
#define GTWP REG32(GPT0 + 0x00)
#define GTCR REG32(GPT0 + 0x2C)
#define GTCNT REG32(GPT0 + 0x48)
#define GTPR REG32(GPT0 + 0x64)
#define GTPBR REG32(GPT0 + 0x68)

/* DAC12 (47.2) */
#define DADR0 REG16(0x4005E000)
#define DACR REG8(0x4005E004)
#define DADPR REG8(0x4005E005)
#define DAAMPCR REG8(0x4005E008)

#define MSTPD_GPT32EH (1UL << 5)
#define MSTPD_DAC12 (1UL << 20)
#define PIN_AUDIO_EN PIN(10, 4)
#define PIN_DA0 PIN(0, 14)

static uint16_t *ring;
static uint32_t written; /* frames handed in since start */
static uint32_t pending; /* of those, not yet played */
static uint32_t wpos;    /* ring index of the next frame to write */
static uint32_t last_r;  /* read position at the last update */
static uint32_t volume = 100;
static bool paused;

#define LEAD 96U /* 2 ms: new sound starts just ahead of the reader */

/* Where the DMA reads next, as a frame index into the ring. */
static uint32_t read_pos(void)
{
    return (DMSAR - (uint32_t)(uintptr_t)ring) / 2U % RING_FRAMES;
}

/* Counts what was played since the last call and turns it back into silence, so a Pod that stops
 * writing does not hear the ring again. Called often (every write and every "played"). */
static void update(void)
{
    const uint32_t r = read_pos();
    const uint32_t consumed = (r - last_r) % RING_FRAMES;
    for (uint32_t i = last_r; i != r; i = (i + 1U) % RING_FRAMES) {
        ring[i] = MIDDLE;
    }
    last_r = r;
    pending = consumed >= pending ? 0U : pending - consumed;
}

bool port_audio_start(void)
{
    if (ring != NULL) {
        return true;
    }
    ring = memalign(RING_BYTES, RING_BYTES);
    if (ring == NULL) {
        board_log("Audio: no memory for the ring");
        return false;
    }
    for (uint32_t i = 0; i < RING_FRAMES; i++) {
        ring[i] = MIDDLE;
    }
    written = pending = wpos = last_r = 0;
    paused = false;

    MSTPCRD &= ~(MSTPD_GPT32EH | MSTPD_DAC12);
    /* DMAC/DTC (MSTPCRA bit 22) run from reset. */
    board_pins_begin();
    PFS(0, 14) = PFS_ASEL;                 /* DA0: analog */
    board_pin_output(PIN_AUDIO_EN, true);  /* WM9001 on */
    board_pins_end();

    DADPR = 0;                             /* right-justified 12 bits */
    DADR0 = MIDDLE;
    DAAMPCR = 0x40;                        /* channel 0 output amplifier */
    DACR = 0x5F;                           /* DAE, DAOE0 (reserved bits written as 1) */
    board_delay_us(10);

    DMCNT = 0;
    DMSAR = (uint32_t)(uintptr_t)ring;
    DMDAR = (uint32_t)(uintptr_t)&DADR0;
    DMCRA = 0;                             /* free running */
    DMCRB = 0;
    DMTMD = (2U << 12) | (1U << 8) | 1U;   /* normal, no repeat area, 16 bits, started by a peripheral */
    DMAMD = (2U << 14) | (RING_AREA_BITS << 8) | (0U << 6); /* source increments and wraps; DAC fixed */
    DMINT = 0;
    ICU_DELSR0 = EVENT_GPT0_OVF;
    DMAST = 1;
    DMCNT = 1;                             /* DTE */

    GTWP = 0xA500U;                        /* write protection off (key A5) */
    GTCR = 0;                              /* saw wave, PCLKD / 1, stopped */
    GTPR = 2499U;                          /* 120 MHz / 2500 = 48 kHz */
    GTPBR = 2499U;
    GTCNT = 0;
    GTCR = 1U;                             /* CST: count (GTSTR needs GTSSR.CSTRT; CST is simpler) */
    board_log("Audio: started, 48 kHz on the speaker");
    return true;
}

uint32_t port_audio_write(const int16_t *samples, uint32_t frames)
{
    if (ring == NULL) {
        return 0;
    }
    update();
    if (pending == 0) { /* nothing queued (start, or the Pod was late): start just ahead of the reader */
        wpos = (last_r + LEAD) % RING_FRAMES;
    }
    const uint32_t room = RING_FRAMES - 2U * LEAD - pending;
    const uint32_t n = frames < room ? frames : room;
    for (uint32_t i = 0; i < n; i++) {
        /* Stereo to mono, volume, 16 to 12 bits around the middle. */
        int32_t v = ((int32_t)samples[2U * i] + samples[2U * i + 1U]) / 2;
        v = v * (int32_t)volume / 100;
        ring[wpos] = (uint16_t)((v >> 4) + (int32_t)MIDDLE);
        wpos = (wpos + 1U) % RING_FRAMES;
    }
    written += n;
    pending += n;
    return n;
}

uint32_t port_audio_played(void)
{
    if (ring == NULL) {
        return 0;
    }
    update();
    return written - pending;
}

void port_audio_pause(bool pause)
{
    if (ring == NULL || pause == paused) {
        return;
    }
    paused = pause;
    if (pause) {
        GTCR = 0;
        DADR0 = MIDDLE;
    } else {
        last_r = read_pos();
        GTCR = 1U;
    }
}

void port_audio_volume(uint32_t percent) { volume = percent > 100U ? 100U : percent; }

void port_audio_stop(void)
{
    if (ring == NULL) {
        return;
    }
    GTCR = 0;
    DMCNT = 0;
    DADR0 = MIDDLE;
    board_pins_begin();
    board_pin_output(PIN_AUDIO_EN, false);
    board_pins_end();
    DACR = 0x1F;
    MSTPCRD |= MSTPD_GPT32EH | MSTPD_DAC12;
    free(ring);
    ring = NULL;
}
