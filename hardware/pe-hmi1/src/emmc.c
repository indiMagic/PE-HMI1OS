/* eMMC (Micron MTFC2GMDEA) on SDHI1, manual chapter 43. Pins: CLK P5_0, CMD P5_1, D0-D3 P5_2..P5_5,
 * RST# P9_3 (board notes). The module clock is PCLKA (120 MHz). Everything polls; no DMA. */
#include <stddef.h>

#include "board.h"
#include "emmc.h"

#define INFO1_RSPEND 0x01UL /* 43.2.9 */
#define INFO1_ACEND 0x04UL
#define INFO2_ERR 0x0000807FUL /* CMDE CRCE ENDE DTO ILW ILR RSPTO, and ILA (bit 15) */
#define INFO2_BRE 0x0100UL
#define INFO2_BWE 0x0200UL
#define INFO2_CBSY 0x4000UL
#define INFO2_CLKCTRLEN 0x2000UL

/* Response kinds for SD_CMD.RSPTP in extended mode (43.2.1) */
#define R_NONE 3UL
#define R_R1 4UL
#define R_R1B 5UL
#define R_R2 6UL
#define R_R3 7UL

/* Stands for "the EXT_CSD register" in place of a sector number (CMD8 has no address). */
#define EXT_CSD 0xFFFFFFFFUL

#define CLK_INIT 0x80U /* PCLKA / 512 = 234 kHz */
#define CLK_DATA 0x02U /* PCLKA / 8 = 15 MHz (the card allows 26 MHz in the default timing) */

static bool ready;
static bool sector_mode;
static uint32_t rca = 1;
static uint32_t total_sectors;

static void soft_reset(void)
{
    SDHI_SOFT_RST = 0;
    board_delay_us(10);
    SDHI_SOFT_RST = 1;
    board_delay_us(10);
}

static bool wait_flag(volatile uint32_t *reg, uint32_t mask, uint32_t ms)
{
    const uint32_t start = board_ms();
    while ((*reg & mask) == 0) {
        if ((SDHI_INFO2 & INFO2_ERR) != 0 || board_ms() - start > ms) {
            return false;
        }
    }
    return true;
}

static void clear_info(void)
{
    SDHI_INFO1 = 0;
    SDHI_INFO2 = ~(uint32_t)(INFO2_ERR | INFO2_BRE | INFO2_BWE) & 0xFFFFUL; /* clear: write 0 */
}

static void set_clock(uint32_t sel)
{
    const uint32_t start = board_ms();
    while ((SDHI_INFO2 & INFO2_CLKCTRLEN) == 0 && board_ms() - start < 100) {
    }
    SDHI_CLK_CTRL = 0x000;       /* stop, change divider, start */
    SDHI_CLK_CTRL = sel;
    SDHI_CLK_CTRL = sel | 0x100U; /* CLKEN */
    board_delay_us(100);
}

/* One command without data. Returns false on timeout or error; the response is in *resp (low 32 bits). */
static bool command(uint32_t index, uint32_t arg, uint32_t rsp, uint32_t *resp)
{
    const uint32_t start = board_ms();
    while ((SDHI_INFO2 & INFO2_CBSY) != 0) {
        if (board_ms() - start > 500) {
            return false;
        }
    }
    clear_info();
    SDHI_ARG = arg;
    SDHI_CMD = index | (rsp << 8);
    if (!wait_flag(&SDHI_INFO1, INFO1_RSPEND, 1000)) {
        board_log("eMMC: CMD%lu no response, info1 %04lX info2 %04lX", (unsigned long)index,
                  (unsigned long)SDHI_INFO1, (unsigned long)SDHI_INFO2);
        soft_reset();
        return false;
    }
    if (resp != NULL) {
        *resp = SDHI_RSP10;
    }
    if (rsp == R_R1B) { /* the card holds D0 low while busy: SDD0MON (SD_INFO2 bit 7) shows it */
        board_delay_us(20);
        const uint32_t busy_start = board_ms();
        while ((SDHI_INFO2 & 0x80UL) == 0) {
            if (board_ms() - busy_start > 3000) {
                board_log("eMMC: CMD%lu busy for too long", (unsigned long)index);
                soft_reset();
                return false;
            }
        }
    }
    SDHI_INFO1 = 0;
    return true;
}

static bool wait_ready_state(void)
{
    uint32_t status, tries = 0;
    do { /* CMD13: the card is back in transfer state and ready for data */
        if (!command(13, rca << 16, R_R1, &status)) {
            return false;
        }
        if ((status & 0x100U) != 0) { /* READY_FOR_DATA */
            return true;
        }
        board_delay_us(100);
    } while (++tries < 20000);
    return false;
}

static bool transfer(uint32_t lba, uint8_t *buf, const uint8_t *data, uint32_t count, bool read);

bool emmc_init(void)
{
    if (ready) {
        return true;
    }
    MSTPCRC &= ~MSTPC_SDHI1;
    board_pins_begin();
    board_pin_output(PIN(9, 3), false); /* RST# low */
    for (uint32_t i = 0; i < 6; i++) {
        board_pin_function(PIN(5, i), PSEL_SDHI, PFS_DSCR_HIGH);
    }
    board_pins_end();
    board_delay_us(1000);
    board_pins_begin();
    board_pin_output(PIN(9, 3), true);
    board_pins_end();
    board_delay_ms(2);

    soft_reset();
    SDHI_INFO1_MASK = 0xFFFFFFFFUL; /* polling: no interrupts */
    SDHI_INFO2_MASK = 0xFFFFFFFFUL;
    SDHI_DMAEN = 0;
    SDHI_OPTION = 0xC0EEU;          /* 1-bit bus, long timeouts */
    SDHI_SIZE = 512;
    SDHI_STOP = 0;
    set_clock(CLK_INIT);
    board_delay_ms(2);              /* 74+ clocks before CMD0 happen with the first command's 8 + idle clocks */

    uint32_t r = 0;
    if (!command(0, 0, R_NONE, NULL)) {
        board_log("eMMC: CMD0 failed");
        return false;
    }
    uint32_t tries = 0;
    do { /* CMD1: wait until the card has finished power-up; ask for sector addressing */
        if (!command(1, 0x40FF8000UL, R_R3, &r)) {
            return false;
        }
        if ((r & 0x80000000UL) != 0) {
            break;
        }
        board_delay_ms(5);
    } while (++tries < 400);
    if ((r & 0x80000000UL) == 0) {
        board_log("eMMC: CMD1 never ready, OCR %08lX", (unsigned long)r);
        return false;
    }
    sector_mode = (r & 0x40000000UL) != 0;
    if (!command(2, 0, R_R2, NULL) || !command(3, rca << 16, R_R1, &r) || !command(7, rca << 16, R_R1B, &r)) {
        board_log("eMMC: identify (CMD2/3/7) failed");
        return false;
    }
    set_clock(CLK_DATA);
    /* CMD6 SWITCH: write EXT_CSD[183] BUS_WIDTH = 1 (4-bit), then switch the host too */
    if (!command(6, (3UL << 24) | (183UL << 16) | (1UL << 8), R_R1B, &r)) {
        board_log("eMMC: CMD6 failed");
        return false;
    }
    SDHI_OPTION = 0x40EEU; /* 4-bit */
    if (!wait_ready_state()) {
        board_log("eMMC: not ready after CMD6, info2 %04lX", (unsigned long)SDHI_INFO2);
        return false;
    }
    ready = true;

    /* CMD8 SEND_EXT_CSD: SEC_COUNT is bytes 212..215 */
    static uint8_t ext[512] __attribute__((aligned(4)));
    if (!transfer(EXT_CSD, ext, NULL, 1, true)) {
        board_log("eMMC: EXT_CSD read failed, info1 %04lX info2 %04lX", (unsigned long)SDHI_INFO1,
                  (unsigned long)SDHI_INFO2);
        ready = false;
        return false;
    }
    total_sectors = (uint32_t)ext[212] | ((uint32_t)ext[213] << 8) | ((uint32_t)ext[214] << 16) |
                    ((uint32_t)ext[215] << 24);
    if (total_sectors == 0) {
        /* Cards of 2 GB or less use byte addressing and report 0 here (their size is in the CSD).
         * Only the first 1 GB is used. */
        total_sectors = 0x200000UL;
    }
    board_log("eMMC: %lu sectors, %s addressing", (unsigned long)total_sectors,
              sector_mode ? "sector" : "byte");
    return true;
}

uint32_t emmc_sectors(void) { return total_sectors; }

static void drain_word(uint8_t *dst, uint32_t w)
{
    dst[0] = (uint8_t)w;
    dst[1] = (uint8_t)(w >> 8);
    dst[2] = (uint8_t)(w >> 16);
    dst[3] = (uint8_t)(w >> 24);
}

static bool transfer(uint32_t lba, uint8_t *buf, const uint8_t *data, uint32_t count, bool read)
{
    const bool ext_csd = lba == EXT_CSD;
    if (!ready || count == 0 || count > 0xFFFFU) {
        return false;
    }
    const uint32_t start = board_ms();
    while ((SDHI_INFO2 & INFO2_CBSY) != 0) {
        if (board_ms() - start > 500) {
            return false;
        }
    }
    clear_info();
    SDHI_SIZE = 512;
    uint32_t cmd;
    if (count == 1) {
        cmd = (ext_csd ? 8U : read ? 17U : 24U) | (R_R1 << 8) | (1UL << 11) | (read ? (1UL << 12) : 0);
        SDHI_STOP = 0;
    } else {
        cmd = (read ? 18U : 25U) | (R_R1 << 8) | (1UL << 11) | (read ? (1UL << 12) : 0) | (1UL << 13);
        SDHI_SECCNT = count;
        SDHI_STOP = 0x100U; /* SEC: CMD12 is sent by the hardware after "count" blocks */
    }
    SDHI_ARG = ext_csd ? 0 : sector_mode ? lba : lba * 512U;
    SDHI_CMD = cmd;

    bool ok = true;
    for (uint32_t b = 0; b < count && ok; b++) {
        if (!wait_flag(&SDHI_INFO2, read ? INFO2_BRE : INFO2_BWE, 2000)) {
            ok = false;
            break;
        }
        SDHI_INFO2 = ~(uint32_t)(read ? INFO2_BRE : INFO2_BWE) & 0xFFFFUL;
        if (read) {
            for (uint32_t i = 0; i < 128; i++) {
                drain_word(buf + b * 512U + i * 4U, SDHI_BUF0);
            }
        } else {
            const uint8_t *s = data + b * 512U;
            for (uint32_t i = 0; i < 128; i++) {
                SDHI_BUF0 = (uint32_t)s[i * 4U] | ((uint32_t)s[i * 4U + 1U] << 8) |
                            ((uint32_t)s[i * 4U + 2U] << 16) | ((uint32_t)s[i * 4U + 3U] << 24);
            }
        }
    }
    if (ok) {
        ok = wait_flag(&SDHI_INFO1, INFO1_ACEND, 5000);
    }
    if (!ok) {
        soft_reset();
        SDHI_INFO1_MASK = 0xFFFFFFFFUL;
        SDHI_INFO2_MASK = 0xFFFFFFFFUL;
        SDHI_OPTION = 0x40EEU;
        SDHI_SIZE = 512;
        set_clock(CLK_DATA);
        uint32_t r;
        (void)command(12, 0, R_R1B, &r); /* a failed run may leave the card in the data state */
        return false;
    }
    SDHI_INFO1 = 0;
    SDHI_STOP = 0;
    return read ? true : wait_ready_state();
}

bool emmc_read(uint32_t lba, uint8_t *buffer, uint32_t count)
{
    while (count > 0) {
        const uint32_t n = count > 1024U ? 1024U : count;
        if (!transfer(lba, buffer, NULL, n, true)) {
            return false;
        }
        lba += n;
        buffer += n * 512U;
        count -= n;
    }
    return true;
}

bool emmc_write(uint32_t lba, const uint8_t *data, uint32_t count)
{
    while (count > 0) {
        const uint32_t n = count > 1024U ? 1024U : count;
        if (!transfer(lba, NULL, data, n, false)) {
            return false;
        }
        lba += n;
        data += n * 512U;
        count -= n;
    }
    return true;
}
