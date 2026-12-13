/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
ENTRY(_start)
/* Separate R-X and R-W load segments plus a PT_TLS template. The kernel loader
 * rejects any page that would be both writable and executable. */
PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
    tls  PT_TLS FLAGS(4);
}
SECTIONS
{
    /* Keep Ring 3 ELF VAs in PML4 slot 1, separate from kernel's low identity map. */
    . = 0x0000008000000000 + SIZEOF_HEADERS;
    .text   : { *(.text*) }   :text
    .rodata : { *(.rodata*) } :text
    . = ALIGN(0x1000);
    .data   : { *(.data*) }   :data
    .tdata  : { *(.tdata*) } :data :tls
    .tbss   : { *(.tbss*) } :data :tls
    .bss    : { *(.bss*) *(COMMON) } :data
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
