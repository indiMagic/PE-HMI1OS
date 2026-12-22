/* SDRAM: Micron MT48LC16M16A2 (32 MB, 16 bit) on the S7G2 SDRAM controller, manual 15.6 and
 * figure 15.43. SDCLK = BCLK = 120 MHz (8.33 ns per clock). */
#include "board.h"
#include "memmap.h"
#include "port_s7g2.h"

/* Bus pins of the board (from the board's pin file): data, address and control. */
static const uint8_t sdram_pins[] = {
    PIN(1, 0), PIN(1, 1), PIN(1, 2), PIN(1, 3), PIN(1, 4), PIN(1, 5), PIN(1, 6), PIN(1, 7), /* D0-D7 */
    PIN(6, 12), PIN(6, 13), PIN(6, 14), PIN(6, 5), PIN(6, 4), PIN(6, 3), PIN(8, 0), PIN(8, 1), /* D8-D15 */
    PIN(1, 15), PIN(1, 14), PIN(1, 13), PIN(1, 12), PIN(1, 11), /* A1-A5 */
    PIN(3, 1), PIN(3, 2), PIN(3, 3), PIN(3, 4), PIN(3, 5), PIN(3, 6), PIN(3, 7), PIN(3, 8), PIN(3, 9), PIN(3, 10), /* A6-A15 */
    PIN(6, 8),  /* DQM1 (A0/BC0 pin) */
    PIN(6, 1),  /* DQM0 (WR1/BC1 pin) */
    PIN(6, 2),  /* SDCLK */
    PIN(6, 9),  /* CKE */
    PIN(6, 10), /* WE# */
    PIN(6, 11), /* SDCS# */
    PIN(3, 11), /* RAS# */
    PIN(3, 12), /* CAS# */
};

static void wait_idle(void)
{
    uint32_t guard = 1000000;
    while ((BSC_SDSR & 0x19U) != 0 && --guard) { /* MRSST, INIST, SRFST */
    }
}

static bool test(void)
{
    volatile uint32_t *ram = (volatile uint32_t *)SDRAM_ADDR;
    uint32_t words = SDRAM_SIZE / 4U;

    /* Data bus: walking one and its inverse, in one word. */
    for (uint32_t bit = 0; bit < 32; bit++) {
        ram[0] = 1UL << bit;
        ram[1] = ~(1UL << bit);
        if (ram[0] != (1UL << bit) || ram[1] != ~(1UL << bit)) {
            return false;
        }
    }
    /* Address bus: a word at every power of two, then each one read back. */
    for (uint32_t off = 1; off < words; off <<= 1) {
        ram[off] = 0xA5A50000UL ^ off;
    }
    ram[0] = 0x5A5A5A5AUL;
    for (uint32_t off = 1; off < words; off <<= 1) {
        if (ram[off] != (0xA5A50000UL ^ off)) {
            return false;
        }
    }
    /* A short filled block at the start and the end. */
    for (uint32_t i = 0; i < 4096; i++) {
        ram[i] = i * 2654435761UL;
        ram[words - 1 - i] = ~(i * 2654435761UL);
    }
    for (uint32_t i = 0; i < 4096; i++) {
        if (ram[i] != i * 2654435761UL || ram[words - 1 - i] != ~(i * 2654435761UL)) {
            return false;
        }
    }
    return true;
}

bool port_sdram_init(void)
{
    board_pins_begin();
    for (unsigned i = 0; i < sizeof sdram_pins; i++) {
        board_pin_function(sdram_pins[i], PSEL_BUS, PFS_DSCR_HIGH);
    }
    board_pins_end();

    board_sdclk_enable();               /* SDCLK out */
    BSC_SDCCR = 0x00;                   /* 16-bit bus, access still off */
    BSC_SDCMOD = 0;
    BSC_SDAMOD = 1;                     /* continuous access */
    /* tRCD 15 ns = 2, tRP 15 ns = 2, tRAS 37 ns = 5 (limit: RCD + CL), tWR 2, CL 3. */
    BSC_SDTR = (4UL << 16) | (1UL << 12) | (1UL << 9) | (1UL << 8) | 3UL;
    BSC_SDADR = 1;                      /* 9 column bits: 9-bit shift */
    BSC_SDRFCR = (uint16_t)((7U << 12) | 899U); /* 8 clocks per refresh, one every 900 clocks (7.5 us) */
    BSC_SDIR = (1U << 8) | (8U << 4) | 5U;      /* precharge 4 clocks, 8 refreshes 8 clocks apart */
    BSC_SDICR = 1;                      /* initialisation sequence */
    for (int i = 0; i < 4; i++) {
        (void)BSC_SDSR;
    }
    wait_idle();
    BSC_SDMOD = 0x0030;                 /* burst length 1, CAS latency 3 */
    wait_idle();
    BSC_SDRFEN = 1;                     /* auto refresh on */
    BSC_SDCCR = 0x01;                   /* access on */
    board_delay_us(100);
    return test();
}
