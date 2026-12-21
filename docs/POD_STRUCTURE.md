<img src="brand/logo-horizontal.png" alt="EmbrinOS" width="280">

# EmbrinOS Pod structure standard

Indeep Sidhu · Codewave Labs, Canada · indeep@indeepsidhu.com

Version 1. Every native Pod follows this layout. One Pod runs at a time.

## Signature

A `.kpod` file is the image, its relocation table, then 68 bytes: the text `SIG1` and an ECDSA
P-256 signature (r, then s, 32 bytes each) of the SHA-256 of everything before. The Menu checks it
first and refuses the file if it is missing or wrong. It is not copied to flash, and a Pod already
in flash is not checked again when it starts.

## Areas of a Pod

| Area | Where (STM32H747I-DISCO) | Size | Pod may | Lifetime |
|---|---|---|---|---|
| Image: header, icon, code, constants | External QSPI flash, `0x90000000` to `0x96500000` | 808 blocks of 128 KB; one Pod up to 96 MB | read, execute | Until reinstalled |
| RAM: stack, data, bss, heap | Internal AXI SRAM, `0x24040000` | up to 256 KB | read, write | One run |
| Drawing frame | External SDRAM, `0xD0400000` | 1 MB | read, write | One run |

A Pod can reach nothing else. Code runs straight from flash and is never copied to RAM.

## Image in flash

```text
offset 0      +--------------------------+
              | header, 80 bytes         |
offset 80     +--------------------------+
              | icon, 96 x 96 RGB565     |  18,432 bytes
              +--------------------------+
              | .text    code            |
              | .rodata  constants       |
              | start values of .data    |
              +--------------------------+  at most 96 MB in total
```

### Where an image goes

A Pod takes whole 128 KB blocks, as many as its image and address table need, in one unbroken
run that may start at any block. It is fenced with several MPU regions (8 to 15), each with the
eighths outside the run switched off, so that exactly those blocks are open and a Pod cannot
reach its neighbours (`hardware/stm32h747-disco/src/mpu_cover.h`).

### Making room

Installed apps are not moved when one is removed. When an install finds no gap large enough,
but the free blocks together are enough, the Menu moves as few apps as it can. Each is copied
to free blocks and checked before the old copy is erased, so it is always whole somewhere; if
power fails between the two, it is listed twice and one can be removed.

### Moving a Pod (relocation)

A `.kpod` file is the image followed by a table of the words in it that hold addresses inside
the image: `"RELO"`, count, CRC-32 of the list, then one offset per word. The installer adds the
distance moved to each, sets `flash_addr` and the checksum again, and writes the image and, after it, the table, so that the Pod can be moved again.
Pods must be compiled with `-mword-relocations`. `PLACE` is only the block a Pod is linked for.

### Header (little-endian)

| Offset | Bytes | Field | Meaning |
|---|---|---|---|
| 0 | 4 | magic | `KPOD` |
| 4 | 2 | header_version | 2 |
| 6 | 2 | arch | 1 = ARMv7E-M |
| 8 | 2 | api_major | KGate version needed |
| 10 | 2 | api_minor | |
| 12 | 4 | flash_addr | Address of the header; the code is linked for it |
| 16 | 4 | image_size | Bytes in flash, header included |
| 20 | 4 | icon_offset | From the header |
| 24 | 4 | ram_addr | Start of the RAM area |
| 28 | 4 | ram_size | Stack + data + bss + heap |
| 32 | 4 | stack_size | At least 1024, a multiple of 8 |
| 36 | 4 | heap_size | |
| 40 | 4 | entry | Entry address, Thumb bit set |
| 44 | 4 | crc32 | CRC-32 of the image with this field as 0 |
| 48 | 32 | name | Up to 31 characters, zero-terminated |

## RAM

```text
0x24040000    +--------------------------+
              | stack   (16 KB default)  |  first, so an overflow faults
              +--------------------------+
              | .data   variables        |  copied from flash at start
              | .bss    zeroed variables |
              +--------------------------+
              | heap    (16 KB default)  |  malloc
              +--------------------------+  at most 256 KB
```

The memory protection unit works in powers of two, at least 32 KB, so a Pod is given its size
rounded up.

## Frame

The frame is where a Pod draws before the screen is updated: 800 x 432 pixels, RGB565, 675 KB.
It is in SDRAM because it does not fit in internal RAM. The drawing library places it there; a
Pod needs no code for it.

## Rules

1. Before a Pod starts, EmbrinOS writes zeros over the whole 256 KB RAM area and the whole 1 MB
   frame. It does so again when the Pod ends.
2. Nothing a Pod keeps in RAM survives it. There is no Pod storage in flash yet.
3. Pointers given to EmbrinOS must lie in the Pod's own image, RAM or frame.
4. A Pod that makes no system call for 5 seconds is stopped.
5. Never change an existing header field. New fields need a new header version.

## Declaring a Pod

```cmake
embrin_add_pod(<target> NAME <text> PLACE <block> ICON <png> SOURCES <files>
              [STACK <bytes>] [HEAP <bytes>])
```

| In C | Goes to |
|---|---|
| `const` data, string literals | flash |
| global or static with a start value | `.data` (and its start value in flash) |
| global or static without one | `.bss` |
| local variables | stack |
| `malloc` | heap |

The layout is produced by `user/sdk/pod.ld`. The addresses come from the board port
(`hardware/stm32h747-disco/pod_memory.cmake` and `src/memmap.h`, which must agree).
