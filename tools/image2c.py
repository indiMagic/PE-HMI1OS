#!/usr/bin/env python3
"""Turns a PNG or JPG into a pg_image_t that stays in flash: image2c.py <in> <out.c> <name> <w> <h>

The picture is cropped to fill w x h and reduced to 256 colours. Needs Pillow."""
import sys

from PIL import Image, ImageOps


def main(source, target, name, width, height):
    image = ImageOps.fit(Image.open(source).convert('RGB'), (width, height), Image.LANCZOS)
    image = image.quantize(256, dither=Image.Dither.FLOYDSTEINBERG)
    rgb = image.getpalette()[:768]
    rgb += [0] * (768 - len(rgb))
    palette = [((rgb[i] & 0xF8) << 8) | ((rgb[i + 1] & 0xFC) << 3) | (rgb[i + 2] >> 3)
               for i in range(0, 768, 3)]
    pixels = image.tobytes()

    def rows(values, per_line):
        return ''.join('    ' + ' '.join(f'{v},' for v in values[i:i + per_line]) + '\n'
                       for i in range(0, len(values), per_line))

    with open(target, 'w') as out:
        out.write(f'/* Made by tools/image2c.py. */\n#include "pg.h"\n\n'
                  f'static const uint16_t palette[256] = {{\n{rows(palette, 12)}}};\n\n'
                  f'static const uint8_t pixels[{len(pixels)}] = {{\n{rows(pixels, 24)}}};\n\n'
                  f'const pg_image_t {name} = {{{width}, {height}, palette, pixels}};\n')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), int(sys.argv[5]))
