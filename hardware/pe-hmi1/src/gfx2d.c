/* WORK IN PROGRESS: on the board the engine still stops with a framebuffer bus error during the
 * first drawing; it then switches itself off and the kernel draws in software.
 *
 * 2D drawing on the S7G2's 2D Drawing Engine (manual chapter 56) through the TES D/AVE 2D driver
 * (third_party/dave2d, d1 layer in dave_port.c). The kernel calls port_gfx_fill and port_gfx_copy;
 * each returns when the engine is done, so the caller may touch the pixels right after. */
#include <stddef.h>

#include "board.h"
#include "dave_driver.h"
#include "embrin/port.h"

static d2_device *dev;
static d2_renderbuffer *rb;
static bool failed;

#define DRW_STATUS REG32(0x400E4000)
#define DRW_IRQCTL REG32(0x400E40C0)
#define DRW_BUSY 0x0BU /* BUSY ENUM, BUSY WRITE, DLIST ACTIVE (56.2.5) */

static bool wait_idle(uint32_t ms)
{
    const uint32_t t0 = board_ms();
    while ((DRW_STATUS & DRW_BUSY) != 0) {
        if (board_ms() - t0 > ms) {
            return false;
        }
    }
    return true;
}

/* An earlier run may have left the engine stuck; stop it as in 56.10 (a 1 x 1 box at an unmapped
 * address ends in a bus error), then clear its interrupt flags. */
static void recover(void)
{
    if ((DRW_STATUS & DRW_BUSY) != 0) {
        REG32(0x400E4078) = 0x00010001U; /* SIZE */
        REG32(0x400E4004) = 0;           /* CONTROL2 */
        REG32(0x400E4080) = 0xFFFFFFF0U; /* ORIGIN = UnmappedAddress */
        (void)wait_idle(50);
    }
    DRW_IRQCTL = 0x2CU; /* clear ENUMIRQ, DLISTIRQ, BUSIRQ */
}

static bool run_checked(void);

static bool start(void)
{
    if (dev != NULL) {
        return true;
    }
    if (failed) {
        return false;
    }
    REG32(0x40047004) &= ~(1UL << 6); /* MSTPC6: the engine's clock, before touching its registers */
    recover();
    if (!wait_idle(10)) {
        board_log("2D engine: stuck (status %08lX), drawing in software", (unsigned long)DRW_STATUS);
        failed = true;
        return false;
    }
    dev = d2_opendevice(d2_df_no_irq | d2_df_no_blitctxbackup);
    if (dev == NULL || d2_inithw(dev, 0) != D2_OK) {
        board_log("2D engine: start failed");
        failed = true;
        dev = NULL;
        return false;
    }
    rb = d2_newrenderbuffer(dev, 64, 64);
    if (rb == NULL) {
        failed = true;
        dev = NULL;
        return false;
    }
    d2_selectrenderbuffer(dev, rb);
    board_log("2D engine started");
    return true;
}

static d2_color rgb(uint16_t c)
{
    const uint32_t r = (c >> 11) & 31U, g = (c >> 5) & 63U, b = c & 31U;
    return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}

/* Runs the queued commands and waits, with a time limit, so a fault cannot hang the system. */
static bool run_checked(void)
{
    d2_executerenderbuffer(dev, rb, 0);
    if (!wait_idle(200)) {
        board_log("2D engine: timeout (status %08lX)", (unsigned long)DRW_STATUS);
        return false;
    }
    return true;
}

static void run(void)
{
    if (!run_checked()) {
        recover();
        failed = true;
        dev = NULL;
    }
}

/* The rounded box as pieces that do not overlap (so a transparent colour is blended once):
 * the middle rows, the bands between the corners, and four quarter circles clipped to their
 * corner squares. Only the circles are anti-aliased. */
static void shape(int x, int y, int w, int h, int r, int clip_w, int clip_h)
{
    if (r <= 0) {
        d2_setantialiasing(dev, 0);
        d2_renderbox(dev, D2_FIX4(x), D2_FIX4(y), D2_FIX4(w), D2_FIX4(h));
        return;
    }
    d2_setantialiasing(dev, 0);
    d2_renderbox(dev, D2_FIX4(x), D2_FIX4(y + r), D2_FIX4(w), D2_FIX4(h - 2 * r));
    d2_renderbox(dev, D2_FIX4(x + r), D2_FIX4(y), D2_FIX4(w - 2 * r), D2_FIX4(r));
    d2_renderbox(dev, D2_FIX4(x + r), D2_FIX4(y + h - r), D2_FIX4(w - 2 * r), D2_FIX4(r));
    d2_setantialiasing(dev, 1);
    const int cx[4] = {x + r, x + w - r, x + r, x + w - r};
    const int cy[4] = {y + r, y + r, y + h - r, y + h - r};
    const int qx[4] = {x, x + w - r, x, x + w - r};
    const int qy[4] = {y, y, y + h - r, y + h - r};
    for (int i = 0; i < 4; i++) {
        d2_cliprect(dev, qx[i], qy[i], qx[i] + r - 1, qy[i] + r - 1);
        d2_rendercircle(dev, D2_FIX4(cx[i]), D2_FIX4(cy[i]), D2_FIX4(r), 0);
    }
    d2_cliprect(dev, 0, 0, clip_w - 1, clip_h - 1);
}

bool port_gfx_fill(uint16_t *dst, uint32_t stride, uint32_t height, int x, int y, int w, int h,
                   uint16_t top, uint16_t bottom, uint8_t alpha, int radius)
{
    if (w <= 0 || h <= 0 || alpha == 0 || !start()) {
        return dev != NULL;
    }
    if (radius * 2 > w) {
        radius = w / 2;
    }
    if (radius * 2 > h) {
        radius = h / 2;
    }
    d2_framebuffer(dev, dst, (d2_s32)stride, stride, height, d2_mode_rgb565);
    d2_cliprect(dev, 0, 0, (d2_border)stride - 1, (d2_border)height - 1);
    d2_setblendmode(dev, d2_bm_alpha, d2_bm_one_minus_alpha);
    d2_setfillmode(dev, d2_fm_color);
    d2_setcolor(dev, 0, rgb(top));
    d2_setalpha(dev, alpha);
    d2_setalphamode(dev, alpha == 255U ? d2_am_opaque : d2_am_constant);
    shape(x, y, w, h, radius, (int)stride, (int)height);
    if (bottom != top) {
        /* The second colour over the first, from transparent at the top to opaque at the bottom. */
        d2_setcolor(dev, 0, rgb(bottom));
        d2_setalphagradient(dev, 0, D2_FIX4(x), D2_FIX4(y), 0, D2_FIX4(h));
        d2_setalphamode(dev, alpha == 255U ? d2_am_gradient1 : (d2_am_gradient1 | d2_am_constant));
        shape(x, y, w, h, radius, (int)stride, (int)height);
    }
    run();
    return true;
}

bool port_gfx_copy(uint16_t *dst, uint32_t stride, uint32_t height, int x, int y, int w, int h,
                   const uint16_t *src, uint32_t src_stride)
{
    if (w <= 0 || h <= 0 || !start()) {
        return dev != NULL;
    }
    d2_framebuffer(dev, dst, (d2_s32)stride, stride, height, d2_mode_rgb565);
    d2_cliprect(dev, 0, 0, (d2_border)stride - 1, (d2_border)height - 1);
    d2_setalphamode(dev, d2_am_opaque);
    d2_setblendmode(dev, d2_bm_one, d2_bm_zero);
    d2_setantialiasing(dev, 0);
    d2_setblitsrc(dev, (void *)src, (d2_s32)src_stride, w, h, d2_mode_rgb565);
    d2_blitcopy(dev, w, h, 0, 0, D2_FIX4(w), D2_FIX4(h), D2_FIX4(x), D2_FIX4(y), 0);
    run();
    return true;
}
