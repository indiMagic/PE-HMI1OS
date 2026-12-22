/* USB host for one memory stick on USBHS (manual chapter 33), connector J3. Power switch enable is
 * PB_0 (USBHS_VBUSEN function, driven by DVSTCTR0.VBUSEN). The PHY runs from the 24 MHz clock on
 * EXTAL (PHYSET.CLKSEL = 24 MHz), so high speed works. Everything polls: control transfers on the
 * DCP, the stick's bulk endpoints on pipes 1 (IN) and 2 (OUT), bulk-only transport and SCSI. */
#include <string.h>

#include "board.h"
#include "usbh.h"

/* ---- Registers (33.2) ---- */
#define USBHS 0x40060000UL
#define U16(o) REG16(USBHS + (o))
#define SYSCFG U16(0x00)
#define BUSWAIT U16(0x02)
#define SYSSTS0 U16(0x04)
#define PLLSTA U16(0x06)
#define DVSTCTR0 U16(0x08)
#define CFIFO32 REG32(USBHS + 0x14)
#define CFIFO8 REG8(USBHS + 0x14)
#define CFIFOSEL U16(0x20)
#define CFIFOCTR U16(0x22)
#define INTSTS1 U16(0x42)
#define BRDYSTS U16(0x46)
#define NRDYSTS U16(0x48)
#define BEMPSTS U16(0x4A)
#define USBREQ U16(0x54)
#define USBVAL U16(0x56)
#define USBINDX U16(0x58)
#define USBLENG U16(0x5A)
#define DCPCFG U16(0x5C)
#define DCPMAXP U16(0x5E)
#define DCPCTR U16(0x60)
#define PIPESEL U16(0x64)
#define PIPECFG U16(0x68)
#define PIPEBUF U16(0x6A)
#define PIPEMAXP U16(0x6C)
#define PIPECTR(n) U16(0x70 + 2U * ((n) - 1U))
#define DEVADD(n) U16(0xD0 + 2U * (n))
#define PHYSET U16(0x3E)
#define LPSTS U16(0x102)

#define SYSCFG_USBE 0x0001U
#define SYSCFG_DRPD 0x0020U
#define SYSCFG_DCFM 0x0040U
#define SYSCFG_HSE 0x0080U
#define SYSCFG_CNEN 0x0100U
#define DVST_UACT 0x0010U
#define DVST_USBRST 0x0040U
#define DVST_VBUSEN 0x0200U
#define INTSTS1_SACK 0x0010U
#define INTSTS1_SIGN 0x0020U
#define CTR_SQSET 0x0080U
#define CTR_SQCLR 0x0100U
#define CTR_ACLRM 0x0200U
#define CTR_SUREQ 0x4000U
#define CTR_PBUSY 0x0020U
#define CTR_PID_MASK 0x0003U
#define PID_NAK 0U
#define PID_BUF 1U
#define FIFO_BVAL 0x8000U
#define FIFO_BCLR 0x4000U
#define FIFO_FRDY 0x2000U
#define FIFO_DTLN 0x0FFFU
#define SEL_ISEL 0x0020U
#define SEL_MBW8 0x0000U
#define SEL_MBW32 0x0800U

#define PIPE_IN 1U
#define PIPE_OUT 2U
#define ADDRESS 1U

typedef enum { OFF, WAIT_ATTACH, READY, FAILED } state_t;

static state_t state = OFF;
static uint32_t since; /* when the line state last changed, for debouncing */
static uint16_t speed; /* DEVADD.USBSPD: 1 low, 2 full, 3 high */
static uint16_t mps0;  /* control endpoint packet size */
static uint8_t ep_in, ep_out;
static uint16_t mps_in, mps_out;
static uint32_t tag = 1;
static uint32_t block_size, blocks;
static uint16_t dev_addr; /* 0 until SET_ADDRESS */

static bool wait_set(volatile uint16_t *reg, uint16_t mask, uint32_t ms)
{
    const uint32_t start = board_ms();
    while ((*reg & mask) == 0) {
        if (board_ms() - start > ms) {
            return false;
        }
    }
    return true;
}

/* ---- Controller start (33.3.3, figure 33.2) ---- */

static bool controller_start(void)
{
    MSTPCRB &= ~MSTPB_USBHS;
    board_pins_begin();
    board_pin_function(PIN(11, 0), PSEL_USBHS, 0); /* PB_0: USBHS_VBUSEN */
    board_pins_end();
    BUSWAIT = 4;                                   /* 6 cycles at PCLKA 120 MHz: 50 ns >= 40.8 ns */
    SYSCFG = SYSCFG_DCFM | SYSCFG_HSE;             /* host, high speed allowed; no resistors yet */
    PHYSET = (3U << 4) | 0x3U;                     /* 24 MHz input; still powered down and in reset */
    board_delay_us(2);
    PHYSET = (3U << 4) | 0x2U;                     /* DIRPD = 0 */
    board_delay_ms(1);
    PHYSET = (3U << 4);                            /* PLLRESET = 0 */
    LPSTS |= 0x4000U;                              /* SUSPENDM: PHY clock on */
    if (!wait_set(&PLLSTA, 1U, 100)) {
        board_log("USB: PHY PLL does not lock");
        return false;
    }
    SYSCFG = SYSCFG_DCFM | SYSCFG_HSE | SYSCFG_DRPD; /* host pull-downs on D+ and D- */
    board_delay_ms(2);
    SYSCFG = SYSCFG_DCFM | SYSCFG_HSE | SYSCFG_DRPD | SYSCFG_USBE;
    SYSCFG |= SYSCFG_CNEN;
    DVSTCTR0 = DVST_VBUSEN;                        /* port power on */
    return true;
}

void usbh_stop(void)
{
    if (state == OFF) {
        return;
    }
    DVSTCTR0 = 0;                                  /* power off, no SOF */
    SYSCFG = 0;
    MSTPCRB |= MSTPB_USBHS;
    state = OFF;
}

/* ---- Control transfers on the DCP ---- */

static void dcp_pid(uint16_t pid)
{
    DCPCTR = (uint16_t)((DCPCTR & ~CTR_PID_MASK & ~(CTR_SUREQ | CTR_SQSET | CTR_SQCLR)) | pid);
    if (pid == PID_NAK) {
        const uint32_t start = board_ms();
        while ((DCPCTR & CTR_PBUSY) != 0 && board_ms() - start < 10) {
        }
    }
}

static bool select_fifo(uint16_t pipe, uint16_t flags)
{
    CFIFOSEL = (uint16_t)(pipe | flags);
    const uint32_t start = board_ms();
    while ((CFIFOSEL & (0x000FU | SEL_ISEL)) != (pipe | (flags & SEL_ISEL))) {
        if (board_ms() - start > 10) {
            return false;
        }
    }
    return wait_set(&CFIFOCTR, FIFO_FRDY, 50);
}

/* Waits for "ready" on a pipe bit, or a stall/error (NRDY). */
static bool wait_pipe(volatile uint16_t *sts, uint16_t bit, uint32_t ms)
{
    const uint32_t start = board_ms();
    for (;;) {
        if ((*sts & bit) != 0) {
            *sts = (uint16_t)~bit;
            return true;
        }
        if ((NRDYSTS & bit) != 0) {
            NRDYSTS = (uint16_t)~bit;
            return false;
        }
        if (board_ms() - start > ms) {
            return false;
        }
    }
}

static uint32_t fifo_read(uint8_t *dst, uint32_t room)
{
    const uint32_t n = CFIFOCTR & FIFO_DTLN;
    uint32_t i = 0;
    for (; i + 4U <= n; i += 4U) {
        const uint32_t w = CFIFO32;
        if (i + 4U <= room) {
            memcpy(dst + i, &w, 4);
        }
    }
    if (i < n) {
        const uint32_t w = CFIFO32;
        for (uint32_t k = 0; i + k < n && i + k < room; k++) {
            dst[i + k] = (uint8_t)(w >> (8U * k));
        }
    }
    CFIFOCTR = FIFO_BCLR; /* whatever was not read */
    return n;
}

/* One control transfer; data_len bytes in (dir_in) or out. Returns bytes moved, or -1. */
static int32_t control(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint8_t *data,
                       uint16_t len)
{
    dcp_pid(PID_NAK);
    DCPMAXP = (uint16_t)((dev_addr << 12) | mps0);
    USBREQ = (uint16_t)((request << 8) | type);
    USBVAL = value;
    USBINDX = index;
    USBLENG = len;
    INTSTS1 = (uint16_t)~(INTSTS1_SACK | INTSTS1_SIGN);
    DCPCTR |= CTR_SUREQ;
    const uint32_t start = board_ms();
    while ((INTSTS1 & (INTSTS1_SACK | INTSTS1_SIGN)) == 0) {
        if (board_ms() - start > 500) {
            return -1;
        }
    }
    if ((INTSTS1 & INTSTS1_SIGN) != 0) {
        INTSTS1 = (uint16_t)~INTSTS1_SIGN;
        return -1;
    }
    INTSTS1 = (uint16_t)~INTSTS1_SACK;

    const bool in = (type & 0x80U) != 0;
    uint32_t done = 0;
    if (len != 0 && in) {
        DCPCFG = 0;                                 /* receive */
        DCPCTR |= CTR_SQSET;                        /* data stage starts with DATA1 */
        if (!select_fifo(0, SEL_MBW32)) {
            return -1;
        }
        CFIFOCTR = FIFO_BCLR;
        BRDYSTS = (uint16_t)~1U;
        dcp_pid(PID_BUF);
        while (done < len) {
            if (!wait_pipe(&BRDYSTS, 1U, 500) || !select_fifo(0, SEL_MBW32)) {
                dcp_pid(PID_NAK);
                return -1;
            }
            const uint32_t n = fifo_read(data + done, len - done);
            done += n;
            if (n < mps0) {
                break;                              /* short packet: the device has no more */
            }
        }
        dcp_pid(PID_NAK);
    } else if (len != 0) {
        DCPCFG = 0x0010U;                           /* transmit */
        DCPCTR |= CTR_SQSET;
        while (done < len) {
            if (!select_fifo(0, SEL_ISEL | SEL_MBW8)) {
                return -1;
            }
            const uint32_t n = len - done < mps0 ? len - done : mps0;
            for (uint32_t i = 0; i < n; i++) {
                CFIFO8 = data[done + i];
            }
            if (n < mps0) {
                CFIFOCTR = FIFO_BVAL;
            }
            BEMPSTS = (uint16_t)~1U;
            dcp_pid(PID_BUF);
            if (!wait_pipe(&BEMPSTS, 1U, 500)) {
                dcp_pid(PID_NAK);
                return -1;
            }
            dcp_pid(PID_NAK);
            done += n;
        }
    }

    /* Status stage: the opposite direction, a zero-length DATA1 packet. */
    if (in && len != 0) {
        DCPCFG = 0x0010U;
        DCPCTR |= CTR_SQSET;
        if (!select_fifo(0, SEL_ISEL | SEL_MBW8)) {
            return -1;
        }
        CFIFOCTR = FIFO_BVAL;                       /* zero-length packet */
        BEMPSTS = (uint16_t)~1U;
        dcp_pid(PID_BUF);
        const bool ok = wait_pipe(&BEMPSTS, 1U, 500);
        dcp_pid(PID_NAK);
        return ok ? (int32_t)done : -1;
    }
    DCPCFG = 0;
    DCPCTR |= CTR_SQSET;
    if (!select_fifo(0, SEL_MBW32)) {
        return -1;
    }
    CFIFOCTR = FIFO_BCLR;
    BRDYSTS = (uint16_t)~1U;
    dcp_pid(PID_BUF);
    const bool ok = wait_pipe(&BRDYSTS, 1U, 500);
    if (ok && select_fifo(0, SEL_MBW32)) {
        CFIFOCTR = FIFO_BCLR;
    }
    dcp_pid(PID_NAK);
    return ok ? (int32_t)done : -1;
}

/* ---- Bulk pipes ---- */

static void pipe_setup(uint16_t pipe, bool out, uint8_t ep, uint16_t mps, uint16_t bufnmb)
{
    PIPECTR(pipe) = PID_NAK;
    PIPESEL = pipe;
    PIPECFG = (uint16_t)((1U << 14) | (out ? 0x0010U : 0U) | (ep & 0x0FU)); /* bulk */
    PIPEBUF = (uint16_t)((7U << 10) | bufnmb);                           /* 512 bytes */
    PIPEMAXP = (uint16_t)((ADDRESS << 12) | mps);
    PIPESEL = 0;
    PIPECTR(pipe) = CTR_SQCLR;                                           /* DATA0 */
    PIPECTR(pipe) = CTR_ACLRM;
    PIPECTR(pipe) = 0;
}

static void pipe_pid(uint16_t pipe, uint16_t pid)
{
    PIPECTR(pipe) = pid;
    if (pid == PID_NAK) {
        const uint32_t start = board_ms();
        while ((PIPECTR(pipe) & CTR_PBUSY) != 0 && board_ms() - start < 10) {
        }
    }
}

static bool bulk_out(const uint8_t *data, uint32_t len)
{
    uint32_t done = 0;
    while (done < len) {
        if (!select_fifo(PIPE_OUT, SEL_MBW8)) {
            return false;
        }
        const uint32_t n = len - done < mps_out ? len - done : mps_out;
        for (uint32_t i = 0; i < n; i++) {
            CFIFO8 = data[done + i];
        }
        if (n < mps_out) {
            CFIFOCTR = FIFO_BVAL;
        }
        BEMPSTS = (uint16_t)~(1U << PIPE_OUT);
        pipe_pid(PIPE_OUT, PID_BUF);
        const bool ok = wait_pipe(&BEMPSTS, 1U << PIPE_OUT, 2000);
        pipe_pid(PIPE_OUT, PID_NAK);
        if (!ok) {
            return false;
        }
        done += n;
    }
    return true;
}

/* Reads exactly len bytes, or fewer if the device ends with a short packet; returns the count or -1. */
static int32_t bulk_in(uint8_t *data, uint32_t len)
{
    uint32_t done = 0;
    pipe_pid(PIPE_IN, PID_BUF);
    while (done < len) {
        if (!wait_pipe(&BRDYSTS, 1U << PIPE_IN, 3000) || !select_fifo(PIPE_IN, SEL_MBW32)) {
            pipe_pid(PIPE_IN, PID_NAK);
            return -1;
        }
        const uint32_t n = fifo_read(data + done, len - done);
        done += n;
        if (n < mps_in) {
            break;
        }
    }
    pipe_pid(PIPE_IN, PID_NAK);
    return (int32_t)done;
}

/* ---- Bulk-only transport and SCSI ---- */

static bool scsi(const uint8_t *cdb, uint8_t cdb_len, uint8_t *data, uint32_t len)
{
    uint8_t cbw[31] = {0x55, 0x53, 0x42, 0x43}; /* "USBC" */
    memcpy(cbw + 4, &tag, 4);
    memcpy(cbw + 8, &len, 4);
    cbw[12] = len != 0 ? 0x80U : 0U; /* data in */
    cbw[13] = 0;                     /* LUN 0 */
    cbw[14] = cdb_len;
    memcpy(cbw + 15, cdb, cdb_len);
    if (!bulk_out(cbw, sizeof cbw)) {
        return false;
    }
    if (len != 0 && bulk_in(data, len) < 0) {
        return false;
    }
    uint8_t csw[13];
    if (bulk_in(csw, sizeof csw) != 13 || memcmp(csw, "USBS", 4) != 0 || memcmp(csw + 4, &tag, 4) != 0) {
        return false;
    }
    tag++;
    return csw[12] == 0; /* passed */
}

static bool storage_start(void)
{
    static const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
    static const uint8_t ready[6] = {0x00, 0, 0, 0, 0, 0};
    static const uint8_t sense[6] = {0x03, 0, 0, 0, 18, 0};
    static const uint8_t capacity[10] = {0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint8_t buf[36];

    if (!scsi(inquiry, 6, buf, 36)) {
        board_log("USB: INQUIRY failed");
        return false;
    }
    for (int i = 0; i < 20; i++) { /* a stick may need a moment after power-up */
        if (scsi(ready, 6, NULL, 0)) {
            break;
        }
        (void)scsi(sense, 6, buf, 18);
        board_delay_ms(100);
    }
    if (!scsi(capacity, 10, buf, 8)) {
        board_log("USB: READ CAPACITY failed");
        return false;
    }
    blocks = ((uint32_t)buf[0] << 24 | (uint32_t)buf[1] << 16 | (uint32_t)buf[2] << 8 | buf[3]) + 1U;
    block_size = (uint32_t)buf[4] << 24 | (uint32_t)buf[5] << 16 | (uint32_t)buf[6] << 8 | buf[7];
    board_log("USB: memory stick, %lu MB, %lu-byte sectors", (unsigned long)(blocks / 2048U * (block_size / 512U)),
              (unsigned long)block_size);
    return block_size == 512U;
}

/* ---- Enumeration ---- */

static bool enumerate(void)
{
    uint8_t d[255];

    dev_addr = 0;
    mps0 = speed == 3U ? 64U : 8U;
    DEVADD(0) = (uint16_t)(speed << 6);
    if (control(0x80, 6, 0x0100, 0, d, 8) < 8) { /* GET_DESCRIPTOR device, first 8 bytes */
        board_log("USB: no device descriptor");
        return false;
    }
    mps0 = d[7];
    if (control(0x00, 5, ADDRESS, 0, NULL, 0) < 0) { /* SET_ADDRESS */
        board_log("USB: SET_ADDRESS failed");
        return false;
    }
    board_delay_ms(10);
    dev_addr = ADDRESS;
    DEVADD(ADDRESS) = (uint16_t)(speed << 6);
    if (control(0x80, 6, 0x0100, 0, d, 18) < 18) {
        return false;
    }
    const uint16_t vid = (uint16_t)(d[8] | d[9] << 8), pid = (uint16_t)(d[10] | d[11] << 8);
    if (control(0x80, 6, 0x0200, 0, d, 9) < 9) { /* configuration, header */
        return false;
    }
    uint16_t total = (uint16_t)(d[2] | d[3] << 8);
    total = total > sizeof d ? (uint16_t)sizeof d : total;
    const int32_t got = control(0x80, 6, 0x0200, 0, d, total);
    if (got < 9) {
        return false;
    }
    const uint8_t config = d[5];
    bool storage = false;
    ep_in = ep_out = 0;
    for (int32_t i = 0; i + 1 < got && d[i] != 0; i += d[i]) {
        if (d[i + 1] == 4) { /* interface */
            storage = d[i + 5] == 0x08 && d[i + 6] == 0x06 && d[i + 7] == 0x50;
        } else if (d[i + 1] == 5 && storage && (d[i + 3] & 3U) == 2U) { /* bulk endpoint */
            const uint16_t mps = (uint16_t)(d[i + 4] | d[i + 5] << 8);
            if ((d[i + 2] & 0x80U) != 0 && ep_in == 0) {
                ep_in = d[i + 2] & 0x0FU;
                mps_in = mps;
            } else if ((d[i + 2] & 0x80U) == 0 && ep_out == 0) {
                ep_out = d[i + 2] & 0x0FU;
                mps_out = mps;
            }
        }
    }
    board_log("USB: device %04X:%04X, %s speed", vid, pid, speed == 3U ? "high" : speed == 2U ? "full" : "low");
    if (ep_in == 0 || ep_out == 0) {
        board_log("USB: not a memory stick (bulk-only mass storage)");
        return false;
    }
    if (control(0x00, 9, config, 0, NULL, 0) < 0) { /* SET_CONFIGURATION */
        return false;
    }
    pipe_setup(PIPE_IN, false, ep_in, mps_in, 8);
    pipe_setup(PIPE_OUT, true, ep_out, mps_out, 16);
    return storage_start();
}

/* Resets the bus and reads the speed (33.3.x: USB bus reset in host controller mode). */
static bool port_reset(void)
{
    const uint16_t ls = (SYSSTS0 & 3U) == 2U; /* K state when idle: low speed */
    SYSCFG = (uint16_t)(ls ? (SYSCFG & ~SYSCFG_HSE) : (SYSCFG | SYSCFG_HSE));
    DVSTCTR0 = DVST_VBUSEN | DVST_USBRST;
    board_delay_ms(50);
    DVSTCTR0 = DVST_VBUSEN | DVST_UACT;
    const uint32_t start = board_ms();
    while ((DVSTCTR0 & 4U) != 0 && board_ms() - start < 100) { /* RHST = 1xx: reset still going */
    }
    board_delay_ms(20);
    speed = DVSTCTR0 & 3U;
    return speed != 0;
}

bool usbh_poll(void)
{
    switch (state) {
    case OFF:
        state = controller_start() ? WAIT_ATTACH : FAILED;
        since = board_ms();
        return false;
    case WAIT_ATTACH:
        if ((SYSSTS0 & 3U) == 0) { /* SE0: nothing plugged in */
            since = board_ms();
            return false;
        }
        if (board_ms() - since < 100) { /* settle */
            return false;
        }
        if (port_reset() && enumerate()) {
            state = READY;
            return true;
        }
        board_log("USB: the device could not be used");
        DVSTCTR0 = DVST_VBUSEN;
        state = FAILED;
        return false;
    case READY:
    case FAILED:
        if ((SYSSTS0 & 3U) == 0 && (DVSTCTR0 & 3U) == 0) { /* unplugged */
            if (state == READY) {
                board_log("USB: unplugged");
            }
            DVSTCTR0 = DVST_VBUSEN;
            state = WAIT_ATTACH;
            since = board_ms();
            return false;
        }
        return state == READY;
    }
    return false;
}

const char *usbh_open(uint32_t timeout_ms)
{
    const uint32_t start = board_ms();
    while (!usbh_poll()) {
        if (state == FAILED) {
            return "The USB device cannot be read (not a memory stick?)";
        }
        if (board_ms() - start > timeout_ms) {
            return "No USB drive plugged in";
        }
        board_delay_ms(5);
    }
    return NULL;
}

bool usbh_read(uint32_t lba, uint8_t *buffer, uint32_t count)
{
    while (count > 0 && state == READY) {
        const uint32_t n = count > 64U ? 64U : count;
        const uint8_t cdb[10] = {0x28, 0, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8),
                                 (uint8_t)lba, 0, (uint8_t)(n >> 8), (uint8_t)n, 0};
        if (!scsi(cdb, 10, buffer, n * 512U)) {
            return false;
        }
        lba += n;
        buffer += n * 512U;
        count -= n;
    }
    return count == 0;
}
