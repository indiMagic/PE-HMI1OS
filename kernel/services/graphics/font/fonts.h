/* Smooth fonts: 4 bits of coverage per pixel. */
#ifndef EMBRIN_FONTS_H
#define EMBRIN_FONTS_H

#include <stdint.h>

typedef struct {
    uint16_t offset; /* into the data */
    uint8_t w, h;
    int8_t left, top; /* from the pen position on the baseline */
    uint8_t advance;
} gfx_glyph_t;

typedef struct {
    const gfx_glyph_t *glyphs; /* characters 32 to 126 */
    const uint8_t *data;
} gfx_font_t;

extern const gfx_font_t gfx_font_label, gfx_font_title;

#endif
