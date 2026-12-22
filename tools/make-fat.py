#!/usr/bin/env python3
"""Make a small FAT16 disk image holding some files, for the PE-HMI1 "J-Link drive".

  make-fat.py out.img FILE...

The image has no partition table, 512-byte clusters and the OEM name "EMBRJLNK", which the board
looks for. Each file gets a long name (calculator.kpod) and an 8.3 alias.
"""
import pathlib
import struct
import sys

SECTOR = 512
SECTORS = 16384 + 1 + 2 * 64 + 32  # 16384 data clusters (FAT16 needs at least 4085)
ROOT_ENTRIES = 512
FAT_SECTORS = 64


def short_name(path: pathlib.Path, index: int) -> tuple[bytes, bool]:
    """The 8.3 name, and whether a long name must go with it."""
    stem, ext = path.stem.upper(), path.suffix[1:].upper()
    if not (stem + ext).isascii():
        raise ValueError(f"{path.name}: needs an ASCII name")
    if 0 < len(stem) <= 8 and len(ext) <= 3 and path.name == path.name.upper():
        return stem.ljust(8).encode() + ext.ljust(3).encode(), False
    alias = f"{stem[:6]}~{index + 1}"[:8]  # .kpod does not fit 8.3: the long name carries it
    return alias.ljust(8).encode() + ext[:3].ljust(3).encode(), True


def long_entries(name: str, short: bytes) -> bytes:
    """The long-name entries that go before the short entry, last piece first."""
    check = 0
    for c in short:
        check = (((check & 1) << 7) + (check >> 1) + c) & 0xFF
    units = [ord(c) for c in name] + [0]
    units += [0xFFFF] * (-len(units) % 13)
    pieces = [units[i:i + 13] for i in range(0, len(units), 13)]
    out = b""
    for n in range(len(pieces), 0, -1):
        u = pieces[n - 1]
        order = n | (0x40 if n == len(pieces) else 0)
        out += (struct.pack("<B5HBBB6HH2H", order, *u[0:5], 0x0F, 0, check, *u[5:11], 0, *u[11:13]))
    return out


def build(files: list[pathlib.Path]) -> bytes:
    if len(files) > ROOT_ENTRIES:
        raise ValueError("too many files")
    image = bytearray(SECTORS * SECTOR)
    boot = struct.pack("<3s8sHBHBHHBHHHII", b"\xEB\x3C\x90", b"EMBRJLNK", SECTOR, 1, 1, 2,
                       ROOT_ENTRIES, SECTORS, 0xF8, FAT_SECTORS, 63, 255, 0, 0)
    boot += struct.pack("<BBBI11s8s", 0x80, 0, 0x29, 0x4A4C4E4B, b"JLINK DRIVE", b"FAT16   ")
    image[:len(boot)] = boot
    image[510:512] = b"\x55\xAA"

    fat = bytearray(FAT_SECTORS * SECTOR)
    struct.pack_into("<HH", fat, 0, 0xFFF8, 0xFFFF)
    root = bytearray(ROOT_ENTRIES * 32)
    data_start = 1 + 2 * FAT_SECTORS + ROOT_ENTRIES * 32 // SECTOR
    cluster = 2
    slot = 0
    for i, path in enumerate(files):
        content = path.read_bytes()
        count = max(1, (len(content) + SECTOR - 1) // SECTOR)
        if cluster + count - 2 > 16384:
            raise ValueError("the files do not fit")
        for c in range(cluster, cluster + count):
            struct.pack_into("<H", fat, c * 2, c + 1 if c + 1 < cluster + count else 0xFFFF)
        at = (data_start + cluster - 2) * SECTOR
        image[at:at + len(content)] = content
        short, needs_long = short_name(path, i)
        if needs_long:
            entries = long_entries(path.name, short)
            root[slot * 32:slot * 32 + len(entries)] = entries
            slot += len(entries) // 32
        struct.pack_into("<11sBBBHHHHHHHI", root, slot * 32, short, 0x20, 0, 0, 0, 0, 0, 0,
                         0, 0, cluster if content else 0, len(content))
        slot += 1
        if slot > ROOT_ENTRIES:
            raise ValueError("too many files")
        cluster += count
    for copy in range(2):
        at = (1 + copy * FAT_SECTORS) * SECTOR
        image[at:at + len(fat)] = fat
    at = (1 + 2 * FAT_SECTORS) * SECTOR
    image[at:at + len(root)] = root
    return bytes(image[:(data_start + cluster - 2) * SECTOR])  # the empty rest need not be sent


def main() -> int:
    if len(sys.argv) < 3:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        data = build([pathlib.Path(p) for p in sys.argv[2:]])
    except (OSError, ValueError) as error:
        print(f"make-fat: {error}", file=sys.stderr)
        return 1
    pathlib.Path(sys.argv[1]).write_bytes(data)
    print(f"{sys.argv[1]}: {len(sys.argv) - 2} files, {len(data) // 1024} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
