#include "graphics.h"

#include <stdbool.h>
#include <stdint.h>

#include "font/fonts.h"
#include "embrin/port.h"

/* The rows drawn since the last present: [dirty_top, dirty_end). */
static int dirty_top, dirty_end;

static void mark(int top, int end)
{
    if (top < end) {
        dirty_top = dirty_end == 0 || top < dirty_top ? top : dirty_top;
        dirty_end = end > dirty_end ? end : dirty_end;
    }
}

void gfx_size(int *width, int *height)
{
    uint16_t w, h;
    (void)port_display_buffer(&w, &h);
    *width = w;
    *height = h;
}

gfx_rect_t gfx_screen(void)
{
    gfx_rect_t r = {0, 0, 0, 0};
    gfx_size(&r.w, &r.h);
    return r;
}

/* Boards without 2D hardware: the software paths below draw instead. */
__attribute__((weak)) bool port_gfx_fill(uint16_t *dst, uint32_t stride, uint32_t height, int x, int y, int w,
                                         int h, uint16_t top, uint16_t bottom, uint8_t alpha, int radius)
{
    (void)dst; (void)stride; (void)height; (void)x; (void)y; (void)w; (void)h;
    (void)top; (void)bottom; (void)alpha; (void)radius;
    return false;
}
__attribute__((weak)) bool port_gfx_copy(uint16_t *dst, uint32_t stride, uint32_t height, int x, int y, int w,
                                         int h, const uint16_t *src, uint32_t src_stride)
{
    (void)dst; (void)stride; (void)height; (void)x; (void)y; (void)w; (void)h; (void)src; (void)src_stride;
    return false;
}

static int max_of(int a, int b) { return a > b ? a : b; }
static int min_of(int a, int b) { return a < b ? a : b; }

void gfx_fill(gfx_rect_t clip, gfx_rect_t rect, uint16_t color)
{
    uint16_t width, height;
    uint16_t *buffer = port_display_buffer(&width, &height);
    int x0 = max_of(max_of(rect.x, clip.x), 0);
    int y0 = max_of(max_of(rect.y, clip.y), 0);
    int x1 = min_of(min_of(rect.x + rect.w, clip.x + clip.w), width);
    int y1 = min_of(min_of(rect.y + rect.h, clip.y + clip.h), height);
    const uint32_t two = color | ((uint32_t)color << 16);

    if (x0 < x1 && y0 < y1 &&
        port_gfx_fill(buffer, width, height, x0, y0, x1 - x0, y1 - y0, color, color, 255, 0)) {
        mark(y0, y1);
        return;
    }
    for (int y = y0; y < y1 && x0 < x1; y++) {
        uint16_t *to = buffer + y * width + x0;
        int count = x1 - x0;
        if (((uintptr_t)to & 2U) != 0) {
            *to++ = color;
            count--;
        }
        for (; count >= 2; count -= 2, to += 2) {
            *(uint32_t *)(void *)to = two;
        }
        if (count > 0) {
            *to = color;
        }
    }
    if (x0 < x1) {
        mark(y0, y1);
    }
}

/* Word copies: the C library's small memcpy moves one byte at a time. */
static void copy_row(uint16_t *to, const uint16_t *from, int count)
{
    if (count > 0 && ((uintptr_t)to & 2U) != 0) {
        *to++ = *from++;
        count--;
    }
    if (((uintptr_t)from & 2U) == 0) {
        for (; count >= 2; count -= 2, to += 2, from += 2) {
            *(uint32_t *)(void *)to = *(const uint32_t *)(const void *)from;
        }
    }
    while (count-- > 0) {
        *to++ = *from++;
    }
}

/* Mixes color over one screen pixel; alpha 0-16. */
static uint16_t mix(uint16_t back, uint16_t color, unsigned alpha)
{
    uint32_t b = (back | ((uint32_t)back << 16)) & 0x07E0F81FU;
    uint32_t f = (color | ((uint32_t)color << 16)) & 0x07E0F81FU;
    uint32_t m = ((((f - b) * (alpha * 2U)) >> 5) + b) & 0x07E0F81FU;

    return (uint16_t)(m | (m >> 16));
}

/* How much of pixel (col, row) a w by h rectangle with rounded corners covers, 0-16. */
static unsigned corner_cover(int col, int row, int w, int h, int radius)
{
    int dx = col < radius ? radius - col : col >= w - radius ? col - (w - radius - 1) : 0;
    int dy = row < radius ? radius - row : row >= h - radius ? row - (h - radius - 1) : 0;

    if (dx == 0 || dy == 0) {
        return 16;
    }
    unsigned cover = 0;
    for (int sy = 0; sy < 4; sy++) {
        for (int sx = 0; sx < 4; sx++) {
            /* Eighths of a pixel from the corner's centre. */
            int x = dx * 8 - 7 + sx * 2, y = dy * 8 - 7 + sy * 2;
            cover += x * x + y * y <= radius * radius * 64;
        }
    }
    return cover;
}

void gfx_image_rounded(int x, int y, int w, int h, int radius, const uint16_t *pixels)
{
    uint16_t width, height;
    uint16_t *buffer = port_display_buffer(&width, &height);

    const int first = max_of(-x, 0), last = min_of(w, width - x);

    for (int row = max_of(-y, 0); row < h && y + row < height; row++) {
        /* Rows between the corners are copied whole. */
        if (row >= radius && row < h - radius) {
            if (first < last) {
                copy_row(buffer + (y + row) * width + x + first, pixels + row * w + first,
                         last - first);
            }
            continue;
        }
        for (int col = first; col < last; col++) {
            uint16_t *to = &buffer[(y + row) * width + x + col];
            unsigned cover = radius > 0 ? corner_cover(col, row, w, h, radius) : 16U;
            if (cover == 16U) {
                *to = pixels[row * w + col];
            } else if (cover > 0) {
                *to = mix(*to, pixels[row * w + col], cover);
            }
        }
    }
    mark(max_of(y, 0), min_of(y + h, height));
}

void gfx_blit(gfx_rect_t clip, int x, int y, int w, int h, int stride, const uint16_t *pixels)
{
    uint16_t width, height;
    uint16_t *buffer = port_display_buffer(&width, &height);
    int x0 = max_of(max_of(x, clip.x), 0);
    int y0 = max_of(max_of(y, clip.y), 0);
    int x1 = min_of(min_of(x + w, clip.x + clip.w), width);
    int y1 = min_of(min_of(y + h, clip.y + clip.h), height);

    if (x0 < x1 && y0 < y1 &&
        port_gfx_copy(buffer, width, height, x0, y0, x1 - x0, y1 - y0, pixels + (y0 - y) * stride + (x0 - x),
                      (uint32_t)stride)) {
        mark(y0, y1);
        return;
    }
    for (int row = y0; row < y1; row++) {
        copy_row(buffer + row * width + x0, pixels + (row - y) * stride + (x0 - x), x1 - x0);
    }
    mark(y0, y1);
}

static const gfx_glyph_t *glyph_of(const gfx_font_t *font, char c)
{
    unsigned n = (uint8_t)c;
    return &font->glyphs[(n < 32 || n > 126 ? '.' : n) - 32];
}

int gfx_text_width(const char *text, int len, int large)
{
    const gfx_font_t *font = large ? &gfx_font_title : &gfx_font_label;
    int total = 0;

    for (int i = 0; i < len; i++) {
        total += glyph_of(font, text[i])->advance;
    }
    return total;
}

void gfx_text(gfx_rect_t clip, int x, int y, const char *text, int len, uint16_t color, int large)
{
    const gfx_font_t *font = large ? &gfx_font_title : &gfx_font_label;
    const int baseline = y + (large ? 19 : 13);
    uint16_t width, height;
    uint16_t *buffer = port_display_buffer(&width, &height);
    const int x0 = max_of(clip.x, 0), y0 = max_of(clip.y, 0);
    const int x1 = min_of(clip.x + clip.w, width), y1 = min_of(clip.y + clip.h, height);

    for (int i = 0; i < len; i++) {
        const gfx_glyph_t *g = glyph_of(font, text[i]);
        const uint8_t *data = font->data + g->offset;
        for (int row = 0; row < g->h; row++) {
            for (int col = 0; col < g->w; col++) {
                int n = row * g->w + col, px = x + g->left + col, py = baseline + g->top + row;
                unsigned a = (n & 1) ? data[n / 2] & 15U : data[n / 2] >> 4;
                if (a != 0 && px >= x0 && px < x1 && py >= y0 && py < y1) {
                    uint16_t *to = &buffer[py * width + px];
                    *to = mix(*to, color, a + (a >> 3)); /* 0-15 to 0-16 */
                }
            }
        }
        x += g->advance;
    }
    /* A title is at most 32 pixels from y to the foot of its descenders. */
    mark(max_of(y, y0), min_of(y + 32, y1));
}

void gfx_touched(int y, int rows)
{
    mark(y, y + rows);
}

void gfx_flip(void)
{
    if (dirty_end != 0) {
        port_display_present_rows(0, 0);
        dirty_top = dirty_end = 0;
    }
}

void gfx_present(void)
{
    if (dirty_end != 0) {
        port_display_present_rows((uint16_t)dirty_top, (uint16_t)(dirty_end - dirty_top));
        dirty_top = dirty_end = 0;
    }
}
