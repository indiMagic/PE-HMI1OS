/* Display: the 7" 800 x 480 panel on the GLCDC (manual chapter 58), and the FT5302 touch
 * controller on I2C1 pins, driven bit by bit so a stuck bus can always be cleared. */
#include <string.h>

#include "board.h"
#include "embrin/port.h"
#include "memmap.h"
#include "port_s7g2.h"

#define WIDTH 800U
#define HEIGHT 480U

/* Screen timing from the board's design (docs/PE-HMI1_notes.md): 1024 x 525, sync 20 / 10 lines,
 * back porch 46 / 23, dot clock 240 MHz / 8 = 30 MHz (about 56 Hz). */
#define H_TOTAL 1024U
#define V_TOTAL 525U
#define H_SYNC 20U
#define V_SYNC 10U
#define H_BACK 46U
#define V_BACK 23U

/* GLCDC pins: LCD_DATA00..23, LCD_CLK, TCON0 (HSYNC), TCON1 (VSYNC), TCON2 (DE). */
static const uint8_t lcd_pins[] = {
    PIN(8, 4), PIN(8, 3), PIN(8, 2), PIN(6, 6), PIN(6, 7), PIN(10, 0), PIN(10, 1), PIN(10, 10),
    PIN(10, 9), PIN(10, 8), PIN(6, 15), PIN(9, 5), PIN(9, 6), PIN(9, 7), PIN(9, 8), PIN(9, 1),
    PIN(5, 13), PIN(8, 5), PIN(10, 11), PIN(9, 14), PIN(9, 15), PIN(9, 9), PIN(9, 10), PIN(9, 2),
    PIN(9, 0),  /* LCD_CLK */
    PIN(3, 15), /* TCON0: HSYNC */
    PIN(3, 14), /* TCON1: VSYNC */
    PIN(3, 13), /* TCON2: DE */
};

/* The canvas is what the kernel draws on; showing a frame copies the rows that changed to a
 * scan buffer, and the GLCDC switches buffers at the next vertical blanking. */
static uint16_t *const canvas = (uint16_t *)CANVAS_ADDR;
static uint16_t *const scan[2] = {(uint16_t *)FRAMEBUFFER_0, (uint16_t *)FRAMEBUFFER_1};
static unsigned back = 1;
static bool swapping;
static uint32_t last_top, last_end = HEIGHT; /* the rows the other scan buffer got last */

static void glcdc_start(void)
{
    MSTPCRC &= ~MSTPC_GLCDC;
    board_pins_begin();
    for (unsigned i = 0; i < sizeof lcd_pins; i++) {
        board_pin_function(lcd_pins[i], PSEL_GLCDC, PFS_DSCR_HIGH);
    }
    board_pins_end();

    GLCDC_BG_EN = 1UL << 16;                    /* release the module from reset (SWRST = 1) */
    GLCDC_PANEL_CLK = (1UL << 8) | 8U;          /* PLL output / 8, not yet on */
    GLCDC_PANEL_CLK = (1UL << 8) | (1UL << 6) | 8U;

    GLCDC_BG_PERI = (V_TOTAL << 16) | H_TOTAL;     /* as the working Renesas demo writes it */
    GLCDC_BG_SYNC = (1UL << 16) | 1U;
    GLCDC_BG_VSIZE = ((V_BACK + 1U) << 16) | HEIGHT;
    GLCDC_BG_HSIZE = ((H_BACK + 1U) << 16) | WIDTH;
    GLCDC_BG_BGC = 0;

    GLCDC_GR1_FLMRD = 1;
    GLCDC_GR1_FLM1 = 3;                         /* 16-beat burst, the only setting */
    GLCDC_GR1_FLM2 = (uint32_t)scan[0];
    GLCDC_GR1_FLM3 = (uint32_t)(WIDTH * 2U) << 16;
    GLCDC_GR1_FLM5 = ((HEIGHT - 1U) << 16) | (WIDTH * 2U / 64U - 1U);
    GLCDC_GR1_FLM6 = 0;                         /* RGB565 */
    GLCDC_GR1_AB1 = 2;                          /* show this layer */
    GLCDC_GR1_AB2 = (V_BACK << 16) | HEIGHT;
    GLCDC_GR1_AB3 = (H_BACK << 16) | WIDTH;
    GLCDC_GR1_BASE = 0;
    /* Graphics 2 comes after graphics 1 and is not used: it must pass the layer below through. Its
     * reset value (DISPSEL = 0) shows its own background colour, black, over everything (58.2.16). */
    GLCDC_GR2_AB1 = 1;

    GLCDC_OUT_BRIGHT1 = 0x200;                  /* the reset values read back as 0 here; the demo has these */
    GLCDC_OUT_BRIGHT2 = 0x02000200;
    GLCDC_OUT_CONTRAST = 0x00808080;
    GLCDC_OUT_SET = 0;                          /* parallel RGB888 */
    GLCDC_OUT_CLKPHASE = 0;
    /* TCON (manual 58.2.50 to 58.2.55). The board wires TCON0 = HSYNC (P3_15), TCON1 = VSYNC (P3_14),
     * TCON2 = DE (P3_13). STVA2 drives pin TCON0, STVB2 pin TCON1, STHA2 pin TCON2 (SEL: 0 STVA,
     * 2 STHA, 7 DE). DE is the AND of STVB and STHB, so those two give the active window; positions
     * are counted from the sync position of BG_SYNC (line 1, pixel 1). */
    GLCDC_TCON_TIM = 0;
    GLCDC_TCON_STVA1 = V_SYNC;                          /* VSYNC: no delay, 10 lines */
    GLCDC_TCON_STHA1 = H_SYNC;                          /* HSYNC: no delay, 20 pixels */
    GLCDC_TCON_STVB1 = (V_BACK << 16) | HEIGHT; /* DE rows */
    GLCDC_TCON_STHB1 = (H_BACK << 16) | WIDTH;  /* DE columns */
    GLCDC_TCON_STVA2 = (1UL << 4) | 2U;                 /* pin TCON0 selects STHA; INV here makes VSYNC (STVA) active low */
    GLCDC_TCON_STVB2 = 0U;                              /* pin TCON1: STVA (polarity from STVA2) */
    GLCDC_TCON_STHA2 = (1UL << 4) | 7U;                 /* pin TCON2: DE; INV here makes the STHA signal (HSYNC) active low */
    GLCDC_TCON_STHB2 = 0;
    GLCDC_TCON_DE = 0;                          /* DE active high */

    GLCDC_OUT_VLATCH = 1;
    GLCDC_GR1_VEN = 1;
    GLCDC_GR2_VEN = 1;
    GLCDC_BG_EN = (1UL << 16) | (1UL << 8) | 1U; /* run, and take the settings at the next frame */
}

bool port_display_init(void)
{
    memset(canvas, 0, WIDTH * HEIGHT * 2U);
    memset(scan[0], 0, WIDTH * HEIGHT * 2U);
    memset(scan[1], 0, WIDTH * HEIGHT * 2U);
    glcdc_start();
    board_delay_ms(60);                         /* a few frames before the backlight */
    board_pins_begin();
    board_pin_output(PIN_LCD_PANEL_ON, true);
    board_pin_output(PIN_LCD_BACKLIGHT, true);
    board_pins_end();
    return true;
}

uint16_t *port_display_buffer(uint16_t *width, uint16_t *height)
{
    *width = WIDTH;
    *height = HEIGHT;
    return canvas;
}

void port_display_present_rows(uint16_t y, uint16_t rows)
{
    uint32_t top = y < HEIGHT ? y : HEIGHT;
    uint32_t end = rows > HEIGHT - top ? HEIGHT : top + rows;

    if (rows == 0) { /* a scrolling frame: take all of it */
        top = 0;
        end = HEIGHT;
    }
    /* Nothing may write to the buffer that is still on the screen. */
    uint32_t start = board_ms();
    while (swapping && (GLCDC_GR1_VEN & 1U) != 0 && board_ms() - start < 50U) {
    }
    uint32_t from = top < last_top ? top : last_top; /* this buffer also missed the last update */
    uint32_t to = end > last_end ? end : last_end;
    if (to > from && !port_gfx_copy(scan[back], WIDTH, HEIGHT, 0, (int)from, WIDTH, (int)(to - from),
                                    canvas + from * WIDTH, WIDTH)) {
        memcpy(scan[back] + from * WIDTH, canvas + from * WIDTH, (to - from) * WIDTH * 2U);
    }
    last_top = top;
    last_end = end;
    dsb();
    GLCDC_GR1_FLM2 = (uint32_t)scan[back];
    GLCDC_GR1_VEN = 1;                           /* take it at the next vertical blanking */
    back ^= 1U;
    swapping = true;
}

void port_display_present(void)
{
    port_display_present_rows(0, HEIGHT);
}

/* ---- FT5302 touch on I2C: SCL P2_5, SDA P2_6, 7-bit address 0x38 ---- */

#define TOUCH_ADDR 0x38U
#define I2C_HALF_US 3U

static inline void sda_low(void) { PORT_PDR(2) |= (1U << 6); }
static inline void sda_high(void) { PORT_PDR(2) &= (uint16_t)~(1U << 6); }
static inline void scl_low(void) { PORT_PDR(2) |= (1U << 5); }
static inline void scl_high(void) { PORT_PDR(2) &= (uint16_t)~(1U << 5); }
static inline bool sda_read(void) { return (PORT_PIDR(2) >> 6) & 1U; }

static void i2c_start(void)
{
    sda_high();
    scl_high();
    board_delay_us(I2C_HALF_US);
    sda_low();
    board_delay_us(I2C_HALF_US);
    scl_low();
}

static void i2c_stop(void)
{
    sda_low();
    board_delay_us(I2C_HALF_US);
    scl_high();
    board_delay_us(I2C_HALF_US);
    sda_high();
    board_delay_us(I2C_HALF_US);
}

static bool i2c_write(uint8_t b)
{
    for (int i = 7; i >= 0; i--) {
        if ((b >> i) & 1U) {
            sda_high();
        } else {
            sda_low();
        }
        board_delay_us(I2C_HALF_US);
        scl_high();
        board_delay_us(I2C_HALF_US);
        scl_low();
    }
    sda_high();
    board_delay_us(I2C_HALF_US);
    scl_high();
    board_delay_us(I2C_HALF_US);
    bool ack = !sda_read();
    scl_low();
    return ack;
}

static uint8_t i2c_read(bool ack)
{
    uint8_t b = 0;

    sda_high();
    for (int i = 0; i < 8; i++) {
        board_delay_us(I2C_HALF_US);
        scl_high();
        board_delay_us(I2C_HALF_US);
        b = (uint8_t)((b << 1) | (sda_read() ? 1U : 0U));
        scl_low();
    }
    if (ack) {
        sda_low();
    }
    board_delay_us(I2C_HALF_US);
    scl_high();
    board_delay_us(I2C_HALF_US);
    scl_low();
    sda_high();
    return b;
}

/* A slave left holding SDA low by an interrupted transfer lets go after nine clocks. */
static void i2c_clear(void)
{
    sda_high();
    for (int i = 0; i < 9 && !sda_read(); i++) {
        scl_low();
        board_delay_us(I2C_HALF_US);
        scl_high();
        board_delay_us(I2C_HALF_US);
    }
    i2c_stop();
}

static bool touch_read(uint8_t reg, uint8_t *out, unsigned count)
{
    bool ok;

    i2c_start();
    ok = i2c_write((uint8_t)(TOUCH_ADDR << 1)) && i2c_write(reg);
    if (ok) {
        i2c_start();
        ok = i2c_write((uint8_t)((TOUCH_ADDR << 1) | 1U));
    }
    if (ok) {
        for (unsigned i = 0; i < count; i++) {
            out[i] = i2c_read(i + 1U < count);
        }
    }
    i2c_stop();
    return ok;
}

static bool touch_write(uint8_t reg, uint8_t value)
{
    i2c_start();
    const bool ok = i2c_write((uint8_t)(TOUCH_ADDR << 1)) && i2c_write(reg) && i2c_write(value);
    i2c_stop();
    return ok;
}

/* The controller's interrupt output (P0_8, open drain, pulled up on the board). In polling mode
 * (ID_G_MODE 0xA4 = 0) it stays low exactly while a finger is on the glass. */
#define PIN_TOUCH_INT PIN(0, 8)

bool port_touch_init(void)
{
    uint8_t status[1];

    /* The controller measures the empty screen just after its reset. The backlight booster has just
     * started and is still settling; resetting the controller then leaves it with a false touch. */
    board_delay_ms(500);
    board_pins_begin();
    /* Both lines are released (input) and driven low by switching to output with PODR = 0. */
    board_pin_input(PIN_TOUCH_SCL, false);
    board_pin_input(PIN_TOUCH_SDA, false);
    PORT_PODR(2) &= (uint16_t)~((1U << 5) | (1U << 6));
    board_pin_output(PIN_TOUCH_RESET, false);
    board_delay_ms(10);
    board_pin_output(PIN_TOUCH_RESET, true);
    board_pins_end();
    board_delay_ms(250);                         /* the controller needs about 200 ms to start */
    i2c_clear();
    board_pins_begin();
    board_pin_input(PIN_TOUCH_INT, true);
    board_pins_end();
    /* Polling mode: the position registers keep the last touch after the finger has gone, so
     * only the interrupt line says whether something touches now. */
    if (!touch_write(0xA4, 0)) {
        return false;
    }
    return touch_read(0x02, status, 1);
}

/* True while a finger is on the glass. The FT5302 on this board is mounted in portrait: its x runs
 * down the 480-pixel height and its y across the 800-pixel width (measured by touching the four
 * corners: raw (40, 21) top left, (20, 787) top right, (450, 42) bottom left, (462, 764) bottom right). */
bool port_touch_state(uint16_t *x, uint16_t *y)
{
    uint8_t d[5];

    if (board_pin_read(PIN_TOUCH_INT)) { /* high: nothing touches */
        return false;
    }
    if (!touch_read(0x02, d, sizeof d)) {
        i2c_clear();
        return false;
    }
    if ((d[0] & 0x0FU) == 0 || (d[1] >> 6) == 1U) { /* none, or "lift up" */
        return false;
    }
    uint32_t py = (uint32_t)((d[1] & 0x0FU) << 8) | d[2]; /* the controller's x is the screen's y */
    uint32_t px = (uint32_t)((d[3] & 0x0FU) << 8) | d[4];
    *x = (uint16_t)(px < WIDTH ? px : WIDTH - 1U);
    *y = (uint16_t)(py < HEIGHT ? py : HEIGHT - 1U);
    return true;
}

bool port_touch(uint16_t *x, uint16_t *y)
{
    static bool down;
    bool pressed = port_touch_state(x, y);
    bool is_new = pressed && !down;

    down = pressed;
    return is_new;
}
