/* RSPI0 (SPI A) as a CMSIS-Driver SPI master for the GT202 Wi-Fi module (QCA4002).
 * Pins (board manual 8.3): MISOA P4_10, MOSIA P4_11, RSPCKA P4_12 (PSEL 00110b), slave select
 * P4_13 as a plain output (active low), asserted for each Send / Receive / Transfer.
 * Registers: S7G2 User's Manual Rev 1.50, chapter 38 (SPI): SPCR 38.2.1, SSLP 38.2.2, SPPCR 38.2.3,
 * SPSR 38.2.4, SPDR 38.2.5, SPBR 38.2.8, SPDCR 38.2.9, SPCR2 38.2.13, SPCMD0 38.2.14.
 * Clock synchronous (3-wire) mode, 8-bit frames, full duplex, polled: each call finishes before it
 * returns and then signals "transfer complete", which is what the driver waits for. */
#include <stddef.h>

#include "Driver_SPI.h"
#include "board.h"

#define SPI0_BASE 0x40072000UL
#define SPCR REG8(SPI0_BASE + 0x00)
#define SSLP REG8(SPI0_BASE + 0x01)
#define SPPCR REG8(SPI0_BASE + 0x02)
#define SPSR REG8(SPI0_BASE + 0x03)
#define SPDR_HA REG16(SPI0_BASE + 0x04)
#define SPSCR REG8(SPI0_BASE + 0x08)
#define SPBR REG8(SPI0_BASE + 0x0A)
#define SPDCR REG8(SPI0_BASE + 0x0B)
#define SPCKD REG8(SPI0_BASE + 0x0C)
#define SSLND REG8(SPI0_BASE + 0x0D)
#define SPND REG8(SPI0_BASE + 0x0E)
#define SPCR2 REG8(SPI0_BASE + 0x0F)
#define SPCMD0 REG16(SPI0_BASE + 0x10)

#define SPCR_SPMS 0x01U /* clock synchronous (no SSL from the SPI) */
#define SPCR_MSTR 0x08U
#define SPCR_SPE 0x40U
#define SPSR_OVRF 0x01U
#define SPSR_SPTEF 0x20U
#define SPSR_SPRF 0x80U
#define SPCMD_CPHA 0x0001U
#define SPCMD_CPOL 0x0002U
#define SPCMD_SPB_8 0x0700U

#define MSTPB_SPI0 (1UL << 19) /* MSTPCRB, manual 11.2.3 */
#define PSEL_SPI 0x06U
#define PCLKA_HZ 120000000UL
#define MAX_HZ 15000000UL      /* SPBR 3: PCLKA / 8 */

#define PIN_SPI_MISO PIN(4, 10)
#define PIN_SPI_MOSI PIN(4, 11)
#define PIN_SPI_CLK PIN(4, 12)
#define PIN_SPI_SS PIN(4, 13)

#define BYTE_TIMEOUT_CYCLES 240000U /* 1 ms at 240 MHz, far longer than one byte */

static ARM_SPI_SignalEvent_t signal_event;
static uint32_t count;
static bool powered;

static void ss(bool active)
{
    if (active) {
        PORT_PODR(4) &= (uint16_t)~(1U << 13);
    } else {
        PORT_PODR(4) |= (uint16_t)(1U << 13);
    }
}

/* One byte out and one in; false if the SPI does not finish it. */
static bool exchange(uint8_t out, uint8_t *in)
{
    uint32_t start = DWT_CYCCNT;
    while ((SPSR & SPSR_SPTEF) == 0U) {
        if (DWT_CYCCNT - start > BYTE_TIMEOUT_CYCLES) {
            return false;
        }
    }
    SPDR_HA = out;
    start = DWT_CYCCNT;
    while ((SPSR & SPSR_SPRF) == 0U) {
        if (DWT_CYCCNT - start > BYTE_TIMEOUT_CYCLES) {
            return false;
        }
    }
    const uint8_t b = (uint8_t)SPDR_HA;
    if (in != NULL) {
        *in = b;
    }
    return true;
}

static int32_t run(const uint8_t *out, uint8_t *in, uint32_t num)
{
    if (!powered || num == 0U) {
        return ARM_DRIVER_ERROR_PARAMETER;
    }
    bool ok = true;
    ss(true);
    for (count = 0; count < num && ok; count++) {
        ok = exchange(out != NULL ? out[count] : 0U, in != NULL ? &in[count] : NULL);
    }
    ss(false);
    if (!ok) {
        SPSR = 0; /* clear any error flags */
        return ARM_DRIVER_ERROR_TIMEOUT;
    }
    if (signal_event != NULL) {
        signal_event(ARM_SPI_EVENT_TRANSFER_COMPLETE);
    }
    return ARM_DRIVER_OK;
}

static int32_t spi_initialize(ARM_SPI_SignalEvent_t cb)
{
    signal_event = cb;
    return ARM_DRIVER_OK;
}

static int32_t spi_uninitialize(void)
{
    signal_event = NULL;
    return ARM_DRIVER_OK;
}

static int32_t spi_power(ARM_POWER_STATE state)
{
    if (state == ARM_POWER_FULL) {
        MSTPCRB &= ~MSTPB_SPI0;
        board_pins_begin();
        board_pin_output(PIN_SPI_SS, true); /* not selected */
        board_pin_function(PIN_SPI_MISO, PSEL_SPI, 0);
        board_pin_function(PIN_SPI_MOSI, PSEL_SPI, PFS_DSCR_MID);
        board_pin_function(PIN_SPI_CLK, PSEL_SPI, PFS_DSCR_MID);
        board_pins_end();
        SPCR = 0;
        SSLP = 0;
        SPPCR = 0;
        SPSCR = 0;   /* one command (SPCMD0) per sequence */
        SPDCR = 0;   /* one frame, halfword access to SPDR_HA */
        SPCKD = 0;
        SSLND = 0;
        SPND = 0;
        SPCR2 = 0;
        powered = true;
        return ARM_DRIVER_OK;
    }
    if (state == ARM_POWER_OFF) {
        SPCR = 0;
        powered = false;
        board_pins_begin();
        board_pin_input(PIN_SPI_MISO, false);
        board_pin_input(PIN_SPI_MOSI, false);
        board_pin_input(PIN_SPI_CLK, false);
        board_pin_input(PIN_SPI_SS, true);
        board_pins_end();
        MSTPCRB |= MSTPB_SPI0;
        return ARM_DRIVER_OK;
    }
    return ARM_DRIVER_ERROR_UNSUPPORTED;
}

static int32_t spi_send(const void *data, uint32_t num) { return run(data, NULL, num); }
static int32_t spi_receive(void *data, uint32_t num) { return run(NULL, data, num); }
static int32_t spi_transfer(const void *out, void *in, uint32_t num) { return run(out, in, num); }
static uint32_t spi_count(void) { return count; }

static int32_t spi_control(uint32_t control, uint32_t arg)
{
    if (!powered) {
        return ARM_DRIVER_ERROR;
    }
    const uint32_t mode = control & ARM_SPI_CONTROL_Msk;
    if (mode == ARM_SPI_MODE_INACTIVE) {
        SPCR = 0;
        return ARM_DRIVER_OK;
    }
    if (mode != ARM_SPI_MODE_MASTER || (control & ARM_SPI_DATA_BITS_Msk) != ARM_SPI_DATA_BITS(8) ||
        (control & ARM_SPI_LSB_MSB) != 0U) {
        return ARM_DRIVER_ERROR_UNSUPPORTED;
    }
    /* Bit rate = PCLKA / (2 x (SPBR + 1) x 2^BRDV); never above the asked rate. */
    uint32_t hz = arg > MAX_HZ ? MAX_HZ : arg;
    if (hz < 300000U) {
        hz = 300000U;
    }
    uint32_t n = (PCLKA_HZ + 2U * hz - 1U) / (2U * hz) - 1U; /* ceiling */
    uint32_t brdv = 0;
    while (n > 255U && brdv < 3U) {
        brdv++;
        n = (PCLKA_HZ / (1UL << brdv) + 2U * hz - 1U) / (2U * hz) - 1U;
    }
    uint16_t cmd = (uint16_t)(SPCMD_SPB_8 | (brdv << 2));
    const uint32_t format = control & ARM_SPI_FRAME_FORMAT_Msk;
    if (format == ARM_SPI_CPOL0_CPHA1 || format == ARM_SPI_CPOL1_CPHA1) {
        cmd |= SPCMD_CPHA;
    }
    if (format == ARM_SPI_CPOL1_CPHA0 || format == ARM_SPI_CPOL1_CPHA1) {
        cmd |= SPCMD_CPOL;
    }
    SPCR = 0;               /* MSTR / SPMS change only while SPE = 0 */
    SPBR = (uint8_t)n;
    SPCMD0 = cmd;
    SPCR = SPCR_MSTR | SPCR_SPMS;
    SPCR = SPCR_MSTR | SPCR_SPMS | SPCR_SPE;
    (void)SPSR;
    return ARM_DRIVER_OK;
}

ARM_DRIVER_SPI Driver_SPI0 = {
    spi_initialize, spi_uninitialize, spi_power, spi_send, spi_receive, spi_transfer, spi_count, spi_control,
};
