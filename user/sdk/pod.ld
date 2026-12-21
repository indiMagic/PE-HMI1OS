/* Sections of a native Pod. The generated memory layout, included first, defines CODE
 * (this Pod's place in external flash), RAM (the Pod RAM area) and FRAME (for drawing). */
ENTRY(pod_start)

SECTIONS
{
    .text :
    {
        __pod_flash_addr = .;
        KEEP(*(.pod_header))
        . = ALIGN(4);
        __pod_icon_offset = ABSOLUTE(. - __pod_flash_addr);
        KEEP(*(.pod_icon))
        *(.text*)
        *(.glue_7)
        *(.glue_7t)
    } >CODE

    .rodata : { . = ALIGN(4); *(.rodata*) . = ALIGN(4); } >CODE
    .ARM.exidx : { *(.ARM.exidx*) } >CODE

    /* The stack is first: overflowing it leaves the Pod's RAM and faults. */
    .stack (NOLOAD) : { __pod_ram_addr = .; . = . + __pod_stack_size; } >RAM

    .data :
    {
        . = ALIGN(4);
        __data_start = .;
        *(.data*)
        . = ALIGN(4);
        __data_end = .;
    } >RAM AT>CODE
    __data_load = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        . = ALIGN(8);
        __bss_start__ = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(8);
        __bss_end__ = .;
    } >RAM

    .heap (NOLOAD) :
    {
        . = ALIGN(8);
        __heap_start = .;
        . = . + __pod_heap_size;
        __heap_end = .;
        end = __heap_start;
    } >RAM

    /* The drawing frame is apart from the Pod's RAM; the kernel clears it. */
    .frame (NOLOAD) : { *(.frame) } >FRAME

    __pod_image_size = __data_load + SIZEOF(.data) - __pod_flash_addr;
    __pod_ram_size = __heap_end - __pod_ram_addr;
}
