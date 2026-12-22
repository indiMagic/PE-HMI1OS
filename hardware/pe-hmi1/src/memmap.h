/* Board memory map of the PE-HMI1. The Pod slot and Pod RAM must match ../pod_memory.cmake. */
#ifndef MEMMAP_H
#define MEMMAP_H

/* SRAM, 640 KB at 0x1FFE0000: the kernel, network and sound in the lower 384 KB, Pod RAM above. */
#define SRAM_ADDR 0x1FFE0000U
#define SRAM_SIZE 0x000A0000U
#define POD_RAM_ADDR 0x20040000U
#define POD_RAM_SIZE 0x00040000U

/* SDRAM, 32 MB at 0x90000000, used in full:
 *   0x90000000  1 MB  frame buffer 0 (800 x 480 RGB565 is 750 KB)
 *   0x90100000  1 MB  frame buffer 1
 *   0x90200000  1 MB  canvas, what is drawn on
 *   0x90300000  1 MB  the running Pod's drawing frame
 *   0x90400000  2 MB  the Pod store as it is on the eMMC: 30 places of 64 KB, then embrin.cfg (2 x 32 KB)
 *   0x90600000 10 MB  extra memory a running Pod may ask for (Radio uses 9)
 *   0x91000000 16 MB  the Pod slot: a Pod's code and constants, copied from the eMMC when it starts
 * There is no staging area: a .kpod file is checked and written to the eMMC as it is read. */
#define SDRAM_ADDR 0x90000000U
#define SDRAM_SIZE 0x02000000U
#define FRAMEBUFFER_0 SDRAM_ADDR
#define FRAMEBUFFER_1 (SDRAM_ADDR + 0x00100000U)
#define CANVAS_ADDR (SDRAM_ADDR + 0x00200000U)
#define POD_FRAME_ADDR (SDRAM_ADDR + 0x00300000U)
#define POD_FRAME_SIZE 0x00100000U
#define POD_STORE_ADDR (SDRAM_ADDR + 0x00400000U)
#define POD_STORE_BLOCK 0x00010000U
#define POD_STORE_COUNT 30U
#define CONFIG_COPY_ADDR (POD_STORE_ADDR + POD_STORE_BLOCK * POD_STORE_COUNT)
#define CONFIG_COPY_SIZE 0x00008000U
#define POD_BIG_ADDR (SDRAM_ADDR + 0x00600000U)
#define POD_BIG_SIZE 0x00A00000U
#define POD_SLOT_ADDR (SDRAM_ADDR + 0x01000000U)
#define POD_SLOT_SIZE 0x01000000U

_Static_assert(CONFIG_COPY_ADDR + 2U * CONFIG_COPY_SIZE <= POD_BIG_ADDR, "the Pod store does not fit its SDRAM area");
_Static_assert(POD_SLOT_ADDR + POD_SLOT_SIZE == SDRAM_ADDR + SDRAM_SIZE, "the SDRAM layout does not add up");
_Static_assert(POD_BIG_ADDR + POD_BIG_SIZE == POD_SLOT_ADDR, "the SDRAM layout does not add up");

#endif
