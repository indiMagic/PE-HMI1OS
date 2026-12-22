/* PE-HMI1 board support: clocks (manual chapter 9), pins (chapter 20), serial log (chapter 25). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "board.h"

uint32_t SystemCoreClock = 8000000UL; /* the reset clock until board_clock_init succeeds */

static void prcr_open(void) { SYS_PRCR = PRCR_KEY | 0x03U; }  /* PRC0 clock, PRC1 low power */
static void prcr_close(void) { SYS_PRCR = PRCR_KEY; }

/* 24 MHz oscillator on EXTAL -> /2 -> PLL x20 = 240 MHz. Dividers: ICLK 240, PCLKA 120,
 * PCLKB 60, PCLKC 60, PCLKD 120, FCLK 60, BCLK (SDCLK) 120. The register codes are
 * 0 = 1/1, 1 = 1/2, 2 = 1/4, 3 = 1/8 (9.2.1). */
bool board_clock_init(void)
{
    prcr_open();
    SYS_MOSCCR = 1;                  /* stopped: MOMCR may only be written now */
    SYS_MOMCR = 0x40;                /* MOSEL = 1: an external clock input (the board has a 24 MHz oscillator chip) */
    SYS_MOSCWTCR = 0x05;
    SYS_MOSCCR = 0;                  /* start */
    uint32_t guard = 2000000;
    while ((SYS_OSCSF & OSCSF_MOSCSF) == 0 && --guard) {
    }
    if (guard == 0) {
        prcr_close();
        return false;
    }
    SYS_PLLCR = 1;                   /* the PLL must be stopped to set it up */
    SYS_PLLCCR = (uint16_t)((39U << 8) | (0U << 4) | 1U); /* PLLMUL = x20.0 (0x13 is x10.0, +1 per half step: 0x27), main clock, input /2 (9.2.4) */
    SYS_PLLCR = 0;
    guard = 2000000;
    while ((SYS_OSCSF & OSCSF_PLLSF) == 0 && --guard) {
    }
    if (guard == 0) {
        SYS_PLLCR = 1;
        prcr_close();
        return false;
    }
    FCACHE_FLWT = 2;                 /* 2 wait states above 160 MHz (55.2) */
    SYS_SCKDIVCR = (2UL << 28) | (0UL << 24) | (1UL << 16) | (1UL << 12) | (2UL << 8) | (2UL << 4) | 1UL;
    SYS_SCKSCR = 5;                  /* the PLL */
    prcr_close();
    /* The cache holds garbage after power-up: empty it before it is switched on (55.2). */
    FCACHE_FCACHEE = 0;
    FCACHE_FCACHEIV = 1;
    for (guard = 100000; (FCACHE_FCACHEIV & 1U) != 0 && --guard;) {
    }
    FCACHE_FCACHEE = 1;
    SystemCoreClock = CPU_HZ;
    return true;
}

/* SDCKOCR is protected like the other clock registers (PRC0). */
void board_sdclk_enable(void)
{
    prcr_open();
    SYS_SDCKOCR = 1;
    prcr_close();
}

void board_pins_begin(void)
{
    PWPR = 0x00;   /* B0WI = 0 ... */
    PWPR = 0x40;   /* ... then PFSWE = 1 (20.5.1) */
}

void board_pins_end(void)
{
    PWPR = 0x00;
    PWPR = 0x80;
}

void board_pin_function(uint32_t pin, uint32_t psel, uint32_t flags)
{
    volatile uint32_t *r = &PFS(PIN_PORT(pin), PIN_NUM(pin));
    *r = 0;                                         /* PMR = 0 first */
    *r = PFS_PSEL(psel) | flags;
    *r = PFS_PSEL(psel) | flags | PFS_PMR;
}

void board_pin_output(uint32_t pin, bool level)
{
    PFS(PIN_PORT(pin), PIN_NUM(pin)) = PFS_PDR | (level ? PFS_PODR : 0U);
}

void board_pin_input(uint32_t pin, bool pull_up)
{
    PFS(PIN_PORT(pin), PIN_NUM(pin)) = pull_up ? PFS_PCR : 0U;
}

bool board_pin_read(uint32_t pin)
{
    return (PORT_PIDR(PIN_PORT(pin)) >> PIN_NUM(pin)) & 1U;
}

void board_led(bool green, bool on)
{
    board_pins_begin();
    board_pin_output(green ? PIN_LED_GREEN : PIN_LED_RED, on);
    board_pins_end();
}

void board_cycles_init(void)
{
    DEMCR |= 1UL << 24;     /* TRCENA */
    DWT_CYCCNT = 0;
    DWT_CTRL |= 1U;         /* CYCCNTENA */
}

void board_delay_us(uint32_t us)
{
    uint32_t start = DWT_CYCCNT;
    uint32_t cycles = us * (SystemCoreClock / 1000000UL);
    while (DWT_CYCCNT - start < cycles) {
    }
}

void board_delay_ms(uint32_t ms)
{
    while (ms--) {
        board_delay_us(1000);
    }
}

/* Counts from the cycle counter until FreeRTOS runs; the kernel's own tick takes over. */
uint32_t board_ms(void)
{
    static uint32_t base, last, high;
    uint32_t now = DWT_CYCCNT;
    if (now < last) {
        high++;
    }
    last = now;
    (void)base;
    return (uint32_t)((((uint64_t)high << 32) | now) / (SystemCoreClock / 1000UL));
}

/* SCI1 (RS-232 through the ISL41387, RXD P7_8, TXD P7_9) */
static bool uart_ok;

void board_uart_init(void)
{
    MSTPCRB &= ~MSTPB_SCI1;
    board_pins_begin();
    board_pin_output(PIN_RS232_ON, true);
    board_pin_function(PIN(7, 9), PSEL_SCI_ODD, PFS_DSCR_MID);
    board_pin_function(PIN(7, 8), PSEL_SCI_ODD, 0);
    board_pins_end();
    SCI1_SCR = 0;
    SCI1_SMR = 0;                 /* asynchronous, 8N1, PCLKB / 1 */
    SCI1_SEMR = 0x10;             /* ABCS = 1: 8 clocks per bit */
    SCI1_BRR = 32;                /* 60 MHz / (16 x 33) = 113.6 kbit/s (1.4 % off 115200) */
    board_delay_us(50);
    SCI1_SCR = 0x20;              /* TE */
    uart_ok = true;
}

static char ring[2048];
static uint32_t ring_used;

static void put(char c)
{
    ring[ring_used % sizeof ring] = c;
    ring_used++;
    if (uart_ok) {
        uint32_t guard = 200000;
        while ((SCI1_SSR & 0x80U) == 0 && --guard) {
        }
        SCI1_TDR = (uint8_t)c;
    }
}

void board_log(const char *fmt, ...)
{
    char line[160];
    va_list ap;

    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 2, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if ((size_t)n > sizeof line - 3) {
        n = (int)sizeof line - 3;
    }
    line[n++] = '\r';
    line[n++] = '\n';
    for (int i = 0; i < n; i++) {
        put(line[i]);
    }
}

const char *board_log_ring(uint32_t *length)
{
    *length = ring_used < sizeof ring ? ring_used : sizeof ring;
    return ring;
}

_Noreturn void board_panic(void)
{
    irq_disable();
    board_led(false, true);
    board_log("PANIC");
    for (;;) {
        __asm volatile("wfi");
    }
}
