; Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
; Minimal standalone LightOS user program, loaded as an ELF64 Multiboot module.
bits 64
default rel

section .text
global _start
_start:
    mov rax, 3                  ; SYS_WRITE(buffer, byte_count)
    lea rdi, [message]
    mov rsi, message_end-message
    int 0x80

    mov rax, 2                  ; SYS_EXIT
    int 0x80
.halt:
    jmp .halt

section .rodata
message:     db "LightOS user ELF says hello", 10
message_end:
