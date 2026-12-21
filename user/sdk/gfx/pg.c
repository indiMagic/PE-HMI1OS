#include "pg.h"

#include <math.h>
#include <string.h>

#include "pg_font.h"

static uint16_t frame[PG_W * PG_H] __attribute__((section(".frame")));

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

/* Blends color over one pixel; alpha 0-255. */
static inline void blend(int x, int y, uint16_t color, int alpha)
{
    if ((unsigned)x >= PG_W || (unsigned)y >= PG_H || alpha <= 0) {
        return;
    }
    uint16_t *p = &frame[y * PG_W + x];
    if (alpha >= 255) {
        *p = color;
        return;
    }
    uint32_t a = (uint32_t)alpha >> 3; /* 0-31 */
    uint32_t back = (*p | ((uint32_t)*p << 16)) & 0x07E0F81FU;
    uint32_t fore = (color | ((uint32_t)color << 16)) & 0x07E0F81FU;
    uint32_t mix = ((((fore - back) * a) >> 5) + back) & 0x07E0F81FU;
    *p = (uint16_t)(mix | (mix >> 16));
}

static uint16_t mix_colors(uint16_t a, uint16_t b, int t, int of)
{
    if (of <= 0) {
        return a;
    }
    int r = (a >> 11) + (((b >> 11) - (a >> 11)) * t) / of;
    int g = ((a >> 5) & 63) + ((((b >> 5) & 63) - ((a >> 5) & 63)) * t) / of;
    int bl = (a & 31) + (((b & 31) - (a & 31)) * t) / of;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

void pg_image(int x, int y, const pg_image_t *image, int scale)
{
    if (scale < 1) {
        return;
    }
    for (int row = y < 0 ? -y : 0; row < image->height * scale && y + row < PG_H; row++) {
        const uint8_t *from = &image->pixels[(row / scale) * image->width];
        uint16_t *to = &frame[(y + row) * PG_W];
        for (int col = x < 0 ? -x : 0; col < image->width * scale && x + col < PG_W; col++) {
            to[x + col] = image->palette[from[col / scale]];
        }
    }
}

uint16_t *pg_pixels(void)
{
    return frame;
}

void pg_rect(int x, int y, int w, int h, uint16_t color)
{
    int x1 = x + w > PG_W ? PG_W : x + w;
    int y1 = y + h > PG_H ? PG_H : y + h;

    for (int row = y < 0 ? 0 : y; row < y1; row++) {
        for (int col = x < 0 ? 0 : x; col < x1; col++) {
            frame[row * PG_W + col] = color;
        }
    }
}

void pg_background(uint16_t top, uint16_t bottom)
{
    for (int y = 0; y < PG_H; y++) {
        uint16_t c = mix_colors(top, bottom, y, PG_H - 1);
        uint32_t pair = c | ((uint32_t)c << 16);
        uint32_t *row = (uint32_t *)(void *)&frame[y * PG_W];
        for (int x = 0; x < PG_W / 2; x++) {
            row[x] = pair;
        }
    }
}

void pg_round(int x, int y, int w, int h, int radius, uint16_t top, uint16_t bottom, int alpha)
{
    for (int row = 0; row < h; row++) {
        uint16_t color = mix_colors(top, bottom, row, h - 1);
        float dy = 0.0f;
        if (row < radius) {
            dy = (float)(radius - row) - 0.5f;
        } else if (row >= h - radius) {
            dy = (float)(row - (h - radius)) + 0.5f;
        }
        for (int col = 0; col < w; col++) {
            float dx = 0.0f;
            if (col < radius) {
                dx = (float)(radius - col) - 0.5f;
            } else if (col >= w - radius) {
                dx = (float)(col - (w - radius)) + 0.5f;
            }
            int a = alpha;
            if (dx > 0.0f && dy > 0.0f) {
                a = (int)(clamp01((float)radius + 0.5f - sqrtf(dx * dx + dy * dy)) * (float)alpha);
            }
            blend(x + col, y + row, color, a);
        }
    }
}

static void disc(float cx, float cy, float radius, uint16_t color, int alpha, bool glow)
{
    for (int y = (int)(cy - radius - 1); y <= (int)(cy + radius + 1); y++) {
        for (int x = (int)(cx - radius - 1); x <= (int)(cx + radius + 1); x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy);
            float c;
            if (glow) {
                c = clamp01(1.0f - d / radius);
                c *= c;
            } else {
                c = clamp01(radius + 0.5f - d);
            }
            blend(x, y, color, (int)(c * (float)alpha));
        }
    }
}

void pg_circle(float cx, float cy, float radius, uint16_t color, int alpha)
{
    disc(cx, cy, radius, color, alpha, false);
}

void pg_glow(float cx, float cy, float radius, uint16_t color, int alpha)
{
    disc(cx, cy, radius, color, alpha, true);
}

void pg_line(float x0, float y0, float x1, float y1, float width, uint16_t color)
{
    float r = width / 2.0f, dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    int left = (int)((x0 < x1 ? x0 : x1) - r - 1), right = (int)((x0 > x1 ? x0 : x1) + r + 1);
    int top = (int)((y0 < y1 ? y0 : y1) - r - 1), bottom = (int)((y0 > y1 ? y0 : y1) + r + 1);

    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            float px = (float)x + 0.5f - x0, py = (float)y + 0.5f - y0;
            float t = len2 > 0.0f ? clamp01((px * dx + py * dy) / len2) : 0.0f;
            float ex = px - t * dx, ey = py - t * dy;
            float c = clamp01(r + 0.5f - sqrtf(ex * ex + ey * ey));
            blend(x, y, color, (int)(c * 255.0f));
        }
    }
}

/* The glyph for a character; '*', '~' and '<' stand for times, divide and backspace. */
static const pg_glyph_t *glyph(char c)
{
    unsigned n = (uint8_t)c;

    if (c == '*') {
        return &pg_glyphs[95];
    }
    if (c == '~') {
        return &pg_glyphs[96];
    }
    if (c == '<') {
        return &pg_glyphs[97];
    }
    return &pg_glyphs[(n < 32 || n > 126 ? '.' : n) - 32];
}

int pg_text_width(int size, const char *text)
{
    float scale = (float)size / PG_FONT_CAP, width = 0.0f;

    for (; *text; text++) {
        width += (float)glyph(*text)->advance / 16.0f * scale;
    }
    return (int)(width + 0.5f);
}

/* One glyph from its distance field, scaled to the size asked for. */
static void draw_glyph(const pg_glyph_t *g, float ox, float oy, float scale, uint16_t color)
{
    const uint8_t *d = pg_glyph_data + g->offset;
    float left = ox + (float)g->left * scale, top = oy + (float)g->top * scale;
    int x0 = (int)floorf(left), x1 = (int)ceilf(left + (float)g->w * scale);
    int y0 = (int)floorf(top), y1 = (int)ceilf(top + (float)g->h * scale);
    float step = 1.0f / scale;
    /* Field units to screen pixels. */
    float gain = (float)PG_FONT_SPREAD / 127.0f * scale;

    for (int y = y0; y < y1; y++) {
        float v = ((float)y + 0.5f - top) * step - 0.5f;
        v = v < 0.0f ? 0.0f : v > (float)(g->h - 1) ? (float)(g->h - 1) : v;
        int row = (int)v, below = row + 1 < g->h ? row + 1 : row;
        float fy = v - (float)row;
        for (int x = x0; x < x1; x++) {
            float u = ((float)x + 0.5f - left) * step - 0.5f;
            u = u < 0.0f ? 0.0f : u > (float)(g->w - 1) ? (float)(g->w - 1) : u;
            int col = (int)u, right = col + 1 < g->w ? col + 1 : col;
            float fx = u - (float)col;
            float a = d[row * g->w + col], b = d[row * g->w + right];
            float c = d[below * g->w + col], e = d[below * g->w + right];
            float upper = a + (b - a) * fx, lower = c + (e - c) * fx;
            float cover = clamp01((upper + (lower - upper) * fy - 128.0f) * gain + 0.5f);
            if (cover > 0.0f) {
                blend(x, y, color, (int)(cover * 255.0f));
            }
        }
    }
}

/* (x, y) is the top left of a capital letter; size is its height. */
void pg_text(int x, int y, int size, uint16_t color, const char *text)
{
    float scale = (float)size / PG_FONT_CAP, pen = (float)x;

    for (; *text; text++) {
        const pg_glyph_t *g = glyph(*text);
        if (g->w != 0) {
            draw_glyph(g, pen, (float)(y + size), scale, color);
        }
        pen += (float)g->advance / 16.0f * scale;
    }
}

void pg_text_centred(int cx, int y, int size, uint16_t color, const char *text)
{
    pg_text(cx - pg_text_width(size, text) / 2, y, size, color, text);
}

void pg_show(void)
{
    (void)kg_blit(0, 0, PG_W, PG_H, frame, PG_W);
}

void pg_show_rect(int x, int y, int w, int h)
{
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    w = x + w > PG_W ? PG_W - x : w;
    h = y + h > PG_H ? PG_H - y : h;
    if (w > 0 && h > 0) {
        (void)kg_blit(x, y, w, h, &frame[y * PG_W + x], PG_W);
    }
}

pg_touch_t pg_frame(uint32_t period_ms)
{
    static uint32_t next, seen;
    static bool started;
    uint32_t now = kg_time_ms();

    next += period_ms;
    if ((int32_t)(next - now) < 1 || next - now > period_ms) {
        next = now + 1;
    }
    kg_sleep_ms(next - now);

    uint32_t t = kg_touch();
    pg_touch_t touch = {KG_TOUCH_DOWN(t) != 0, started && KG_TOUCH_PRESS(t) != seen,
                        KG_TOUCH_X(t), KG_TOUCH_Y(t)};
    seen = KG_TOUCH_PRESS(t);
    started = true;
    return touch;
}

uint32_t pg_random(uint32_t limit)
{
    static uint32_t state;

    if (state == 0) {
        state = kg_time_ms() | 1U;
    }
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return limit ? state % limit : 0;
}
