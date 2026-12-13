ENTRY(_start)
PHDRS
{
    app PT_LOAD FLAGS(5);
}
SECTIONS
{
    . = 0x02000000 + SIZEOF_HEADERS;
    .text : { *(.text*) } :app
    .rodata : { *(.rodata*) } :app
    .data : { *(.data*) } :app
    .bss : { *(.bss*) *(COMMON) } :app
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
