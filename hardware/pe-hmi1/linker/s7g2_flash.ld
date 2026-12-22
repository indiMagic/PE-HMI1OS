/* PE-HMI1 (S7G2): the kernel runs in place from the 4 MB code flash. Kernel data in the lower
 * 384 KB of SRAM; the upper 256 KB (0x20040000) is the Pods' RAM and is not used here. */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 4M
    SRAM (rwx)  : ORIGIN = 0x1FFE0000, LENGTH = 384K
}

STACK_SIZE = 8K;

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
    .stack (ORIGIN(SRAM) + LENGTH(SRAM) - STACK_SIZE) (NOLOAD) :
    {
        _sstack = .;
        . += STACK_SIZE;
        _estack = .;
    } > SRAM
    /DISCARD/ : { *(.ARM.attributes) }
}
