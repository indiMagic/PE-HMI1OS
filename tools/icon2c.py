#!/usr/bin/env python3
"""Turn a 96x96 PNG (8-bit RGB or RGBA, not interlaced) into the Pod icon array."""
import struct
import sys
import zlib

SIDE = 96


def read_png(data: bytes):
    """Return (width, height, rows of (r, g, b, a) pixels)."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG file")
    pos, idat, header = 8, b"", None
    while pos < len(data):
        length, kind = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += length + 12
    width, height, depth, colour, _, _, interlace = header
    if depth != 8 or colour not in (2, 6) or interlace:
        raise ValueError("need an 8-bit RGB or RGBA PNG without interlacing")
    bpp = 3 if colour == 2 else 4
    raw, stride = zlib.decompress(idat), width * bpp
    previous, rows = bytearray(stride), []
    for y in range(height):
        start = y * (stride + 1)
        method, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = previous[i]
            c = previous[i - bpp] if i >= bpp else 0
            if method == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                predicted = a if pa <= pb and pa <= pc else b if pb <= pc else c
            else:
                predicted = (0, a, b, (a + b) // 2)[method]
            line[i] = (line[i] + predicted) & 255
        previous = line
        rows.append([tuple(line[x:x + bpp]) + ((255,) if bpp == 3 else ()) for x in range(0, stride, bpp)])
    return width, height, rows


def rgb565(pixel, background=(16, 24, 40)):
    """Blend onto the Home background and pack to RGB565."""
    r, g, b = ((c * pixel[3] + bg * (255 - pixel[3])) // 255 for c, bg in zip(pixel, background))
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def main() -> int:
    with open(sys.argv[1], "rb") as f:
        width, height, rows = read_png(f.read())
    if (width, height) != (SIDE, SIDE):
        print(f"icon2c: icon must be {SIDE}x{SIDE}, not {width}x{height}", file=sys.stderr)
        return 1
    values = [rgb565(p) for row in rows for p in row]
    with open(sys.argv[2], "w") as f:
        f.write("#include <stdint.h>\n\n__attribute__((section(\".pod_icon\"), used))\n")
        f.write(f"const uint16_t pod_icon[{len(values)}] = {{\n")
        for i in range(0, len(values), 12):
            f.write("    " + ", ".join(f"0x{v:04X}" for v in values[i:i + 12]) + ",\n")
        f.write("};\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
