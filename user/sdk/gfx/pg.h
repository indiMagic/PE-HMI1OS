/* Pod graphics: anti-aliased drawing into the Pod's frame in SDRAM, sent to the screen with
 * one system call. Lettering is Inter (SIL OFL), stored as distance fields. */
#ifndef EMBRIN_PG_H
#define EMBRIN_PG_H

#include <stdbool.h>
#include <stdint.h>

#include "embrin/kgate.h"

#define PG_W 800
/* The frame height: the area below the bar. A full screen Pod builds with -DPG_H=480. */
#ifndef PG_H
#define PG_H 432
#endif
#define PG_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define PG_WHITE 0xFFFFU

/* The shared palette. Flat colours: use the same value top and bottom. */
#define PG_BLACK  PG_RGB(0, 0, 0)
#define PG_CARD   PG_RGB(24, 24, 24)    /* panels; neutral in RGB565 */
#define PG_RAISED PG_RGB(58, 58, 60)    /* keys and buttons on a panel */
#define PG_GREY   PG_RGB(142, 142, 147) /* secondary text */
#define PG_BLUE   PG_RGB(10, 132, 255)
#define PG_GREEN  PG_RGB(48, 209, 88)
#define PG_ORANGE PG_RGB(255, 159, 10)
#define PG_RED    PG_RGB(255, 69, 58)
#define PG_YELLOW PG_RGB(255, 214, 10)

typedef struct {
    bool down;    /* finger on the screen */
    bool pressed; /* a new touch began since the last frame */
    int x, y;
} pg_touch_t;

/* A picture with up to 256 colours, made by tools/image2c.py. Declared const, it stays in flash. */
typedef struct {
    uint16_t width, height;
    const uint16_t *palette; /* RGB565 */
    const uint8_t *pixels;   /* one palette index each, row by row */
} pg_image_t;

/* Copies a picture into the frame with its top left corner at (x, y), each pixel scale wide. */
void pg_image(int x, int y, const pg_image_t *image, int scale);

/* The frame itself, PG_W x PG_H, row by row, for a Pod that composes pixels on its own. */
uint16_t *pg_pixels(void);
void pg_rect(int x, int y, int w, int h, uint16_t color);
/* Vertical gradient over the whole frame. */
void pg_background(uint16_t top, uint16_t bottom);
/* Rounded rectangle with a vertical gradient; alpha 0-255. */
void pg_round(int x, int y, int w, int h, int radius, uint16_t top, uint16_t bottom, int alpha);
void pg_circle(float cx, float cy, float radius, uint16_t color, int alpha);
/* A circle that fades out from its centre. */
void pg_glow(float cx, float cy, float radius, uint16_t color, int alpha);
/* A line with round ends. */
void pg_line(float x0, float y0, float x1, float y1, float width, uint16_t color);
/* Text with its top left corner at (x, y); size is the letter height in pixels. */
void pg_text(int x, int y, int size, uint16_t color, const char *text);
int pg_text_width(int size, const char *text);
void pg_text_centred(int cx, int y, int size, uint16_t color, const char *text);

/* Sends the whole frame, or part of it, to the screen. */
void pg_show(void);
void pg_show_rect(int x, int y, int w, int h);
/* Sleeps until the next frame is due and returns the touch state. */
pg_touch_t pg_frame(uint32_t period_ms);
uint32_t pg_random(uint32_t limit);

#endif
