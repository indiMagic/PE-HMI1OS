# Where native Pods run on the PE-HMI1 (Renesas S7G2). Must match src/memmap.h.
# The eMMC cannot be executed from: a Pod is copied into this one SDRAM slot when it starts, so every
# Pod is linked for the same address and PLACE does not matter.
set(EMBRIN_POD_CPU -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard)  # single-precision FPU
set(EMBRIN_POD_FIXED_SLOT ON)
set(EMBRIN_POD_STORE 0x91000000)      # SDRAM, 16 MB aligned (one MPU region); code executes from here
set(EMBRIN_POD_PLACE_SIZE 0x00020000) # not used with a fixed slot
set(EMBRIN_POD_PLACES 128)            # not used with a fixed slot
set(EMBRIN_POD_MAX_SIZE 0x01000000)   # 16 MB: the part of a Pod that is copied to RAM
set(EMBRIN_POD_RAM 0x20040000)        # internal SRAM, upper 256 KB (aligned for one MPU region)
set(EMBRIN_POD_RAM_SIZE 0x00040000)
set(EMBRIN_POD_FRAME 0x90300000)      # SDRAM, for the Pod's drawing frame
set(EMBRIN_POD_FRAME_SIZE 0x00100000)
