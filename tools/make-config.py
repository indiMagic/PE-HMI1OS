#!/usr/bin/env python3
"""Wrap an embrin.cfg text as the record the board keeps in flash.

  make-config.py embrin.cfg out.bin SEQUENCE
"""
import pathlib
import struct
import sys
import zlib

MAGIC = 0x47464345  # "ECFG", as in kernel/services/config/config.h
TEXT_MAX = 4096


def record(text: bytes, sequence: int) -> bytes:
    if len(text) > TEXT_MAX:
        raise ValueError(f"the file is {len(text)} bytes; the most is {TEXT_MAX}")
    return struct.pack("<IIII", MAGIC, sequence, len(text), zlib.crc32(text)) + text


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        data = record(pathlib.Path(sys.argv[1]).read_bytes(), int(sys.argv[3]))
    except (OSError, ValueError) as error:
        print(f"make-config: {error}", file=sys.stderr)
        return 1
    pathlib.Path(sys.argv[2]).write_bytes(data)
    return 0


if __name__ == "__main__":
    sys.exit(main())
