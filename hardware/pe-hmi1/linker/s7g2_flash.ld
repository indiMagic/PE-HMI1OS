/* PE-HMI1 (S7G2): the kernel runs in place from the 4 MB code flash. Kernel data in the lower
 * 384 KB of SRAM; the upper 256 KB (0x20040000) is the Pods' RAM and is not used here. */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 2M /* the upper 2 MB keeps Pods (src/pod_flash.c) */
    SRAM (rwx)  : ORIGIN = 0x1FFE0000, LENGTH = 384K
}

STACK_SIZE = 8K;
GPX_RAM_SIZE = 64K; /* for the 2D engine's display lists: it cannot read the high-speed SRAM at 0x1FFE0000 */

SECTIONS
{
    .isr_vector 0x00000000 : { KEEP(*(.isr_vector)) } > FLASH
    /* Option-setting memory (manual chapter 7): OFS0 at 0x400, OFS1 at 0x404 */
    .option_setting 0x00000400 : { KEEP(*(.option_setting)) } > FLASH
    .text 0x00000440 :
    {
        *(.text*)
        *(.rodata*)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
    } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    _etext = .;

    .data : AT(_etext)
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > SRAM

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > SRAM

    .heap (NOLOAD) : { . = ALIGN(8); end = .; PROVIDE(_end = .); }  > SRAM
    .gpx_ram (ORIGIN(SRAM) + LENGTH(SRAM) - STACK_SIZE - GPX_RAM_SIZE) (NOLOAD) :
    {
        _sgpx = .;
        . = _sgpx + GPX_RAM_SIZE;
        _egpx = .;
    } > SRAM
    .stack (ORIGIN(SRAM) + LENGTH(SRAM) - STACK_SIZE) (NOLOAD) :
    {
        _sstack = .;
        . += STACK_SIZE;
        _estack = .;
    } > SRAM
    /DISCARD/ : { *(.ARM.attributes) }
}
