/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
ENTRY(_start)

SECTIONS
{
    . = 1M;
    __kernel_start = .;

    .multiboot_header : { KEEP(*(.multiboot)) }
    .text    : { *(.text*)   }
    .rodata  : { *(.rodata*) }
    .data    : { *(.data*)   }
    .init_array : { __init_array_start = .; KEEP(*engine/*.o(.init_array*)) KEEP(*engine/*.o(.ctors*)) __init_array_end = .; KEEP(*(.init_array*)) KEEP(*(.ctors*)) }
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }

    .bss : {
        __bss_start = .;
        *(.bss*) *(COMMON)
        __bss_end = .;
    }
    __kernel_end = .;
}
