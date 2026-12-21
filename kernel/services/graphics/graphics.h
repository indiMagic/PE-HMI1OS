/* Drawing into the port's framebuffer. The graphics service is its only user (GFX-02). */
#ifndef EMBRIN_GRAPHICS_H
#define EMBRIN_GRAPHICS_H

#include <stdint.h>

#define GFX_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

typedef struct {
    int x, y, w, h;
} gfx_rect_t;

void gfx_size(int *width, int *height);
gfx_rect_t gfx_screen(void);
/* Fills rect, clipped to clip and the screen. */
void gfx_fill(gfx_rect_t clip, gfx_rect_t rect, uint16_t color);
/* Draws len characters with transparent background; large selects the title font. */
void gfx_text(gfx_rect_t clip, int x, int y, const char *text, int len, uint16_t color, int large);
/* Draws a w by h RGB565 image at (x, y) with rounded corners, clipped to the screen. */
void gfx_image_rounded(int x, int y, int w, int h, int radius, const uint16_t *pixels);
/* Copies a rectangle of pixels to (x, y), clipped to clip and the screen. */
void gfx_blit(gfx_rect_t clip, int x, int y, int w, int h, int stride, const uint16_t *pixels);
int gfx_text_width(const char *text, int len, int large);
/* Tells that rows were drawn by other means, so that they are shown. */
void gfx_touched(int y, int rows);
/* Shows what has been drawn since the last call, if anything. */
void gfx_present(void);
/* Like gfx_present for a moving picture: the next frame must repaint all this one drew. */
void gfx_flip(void);

#endif
