#!/usr/bin/env python3
"""Check a native Pod binary's header and write it out with its CRC-32 filled in."""
import struct
import sys
import zlib

HEADER = struct.Struct("<IHHHHIIIIIIIII32s")  # must match kernel/include/embrin/pod.h
MAGIC = 0x444F504B
CRC_OFFSET = 44
ICON_BYTES = 96 * 96 * 2


def pack(image: bytes) -> tuple[bytes, str]:
    """Return the image with its CRC set, and a one-line summary."""
    if len(image) < HEADER.size:
        raise ValueError("file is shorter than a Pod header")
    (magic, version, _arch, _major, _minor, flash, size, icon, ram, ram_size,
     stack, heap, entry, _crc, name) = HEADER.unpack_from(image)
    if magic != MAGIC or version != 2:
        raise ValueError("not a version 2 Pod image")
    if size != len(image):
        raise ValueError(f"header says {size} bytes, file has {len(image)}")
    if not flash + HEADER.size <= (entry & ~1) < flash + size or not entry & 1:
        raise ValueError("entry point is outside the image or not Thumb")
    if icon < HEADER.size or icon + ICON_BYTES > size:
        raise ValueError("icon is missing or outside the image")
    if stack + heap > ram_size:
        raise ValueError("memory sizes are inconsistent")
    if name[-1] != 0:
        raise ValueError("name is too long")

    out = bytearray(image)
    struct.pack_into("<I", out, CRC_OFFSET, 0)
    crc = zlib.crc32(out)
    struct.pack_into("<I", out, CRC_OFFSET, crc)
    text = name.split(b"\0")[0].decode()
    return bytes(out), (f"{text}: {size} bytes of flash at 0x{flash:08X}, {ram_size} bytes of RAM "
                        f"(stack {stack}, heap {heap}), CRC {crc:08X}")


ABS_WORDS = (2, 38)             # R_ARM_ABS32, R_ARM_TARGET1
ABS_HALVES = (43, 44, 47, 48)   # MOVW/MOVT: an address split between instructions
RELOC_MAGIC = 0x4F4C4552


def relocations(elf: bytes, image: bytes) -> list[int]:
    """Offsets in the image of every word that holds an address inside the image."""
    if elf[:4] != b"\x7fELF":
        raise ValueError("not an ELF file")
    phoff, shoff = struct.unpack_from("<II", elf, 28)
    phentsize, phnum, shentsize, shnum = struct.unpack_from("<HHHH", elf, 42)
    loads = []
    for i in range(phnum):
        kind, _off, vaddr, paddr, filesz = struct.unpack_from("<IIIII", elf, phoff + i * phentsize)
        if kind == 1 and filesz:
            loads.append((vaddr, paddr, filesz))
    sections = [struct.unpack_from("<10I", elf, shoff + i * shentsize) for i in range(shnum)]
    flash = struct.unpack_from("<I", image, 12)[0]
    found = set()
    for _name, kind, _flags, _addr, offset, size, link, info, _align, _entsize in sections:
        if kind != 9 or not sections[info][2] & 2:  # relocations of a section kept in memory
            continue
        symbols = sections[link][4]
        for at in range(offset, offset + size, 8):
            where, what = struct.unpack_from("<II", elf, at)
            how = what & 0xFF
            value = struct.unpack_from("<I", elf, symbols + (what >> 8) * 16 + 4)[0]
            if how in ABS_HALVES and flash <= value <= flash + len(image):
                raise ValueError(f"address 0x{where:08X} is built into instructions; "
                                 "compile with -mword-relocations")
            if how not in ABS_WORDS:
                continue
            for vaddr, paddr, filesz in loads:
                if vaddr <= where < vaddr + filesz:
                    place = paddr + (where - vaddr) - flash
                    if 0 <= place <= len(image) - 4:
                        word = struct.unpack_from("<I", image, place)[0]
                        if flash <= word <= flash + len(image):
                            found.add(place)
    return sorted(found)


def table(offsets: list[int]) -> bytes:
    """The relocation table that follows the image in a .kpod file."""
    body = struct.pack(f"<{len(offsets)}I", *offsets)
    return struct.pack("<III", RELOC_MAGIC, len(offsets), zlib.crc32(body)) + body


def main() -> int:
    if len(sys.argv) not in (3, 4):
        print("usage: kpod-pack.py <pod.bin> <pod.kpod> [pod.elf]", file=sys.stderr)
        return 2
    try:
        with open(sys.argv[1], "rb") as f:
            out, summary = pack(f.read())
        if len(sys.argv) == 4:
            with open(sys.argv[3], "rb") as f:
                offsets = relocations(f.read(), out)
            out += table(offsets)
            summary += f", movable ({len(offsets)} addresses)"
    except (OSError, ValueError) as error:
        print(f"kpod-pack: {error}", file=sys.stderr)
        return 1
    with open(sys.argv[2], "wb") as f:
        f.write(out)
    print(summary)
    return 0


if __name__ == "__main__":
    sys.exit(main())
