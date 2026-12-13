; LightOS user-mode FPU/SSE context-switch demonstration.
bits 64
default rel

section .rodata
pattern: dq 0x1122334455667788, 0x8877665544332211
passed:  db "FPUStateDemo: SSE state survived 128 yields.",10
passed_end:
failed:  db "FPUStateDemo: SSE state was corrupted.",10
failed_end:

section .text
global _start
_start:
    movdqu xmm0, [pattern]
    mov ecx, 128
.yield_check:
    mov eax, 9                 ; LIGHTOS_SYS_YIELD
    int 0x80
    movdqu [observed], xmm0
    mov rax, [observed]
    cmp rax, [pattern]
    jne .fail
    mov rax, [observed+8]
    cmp rax, [pattern+8]
    jne .fail
    dec ecx
    jnz .yield_check

    mov eax, 3                 ; LIGHTOS_SYS_CONSOLE_WRITE
    lea rdi, [passed]
    mov esi, passed_end-passed
    int 0x80
    jmp .exit
.fail:
    mov eax, 3
    lea rdi, [failed]
    mov esi, failed_end-failed
    int 0x80
.exit:
    mov eax, 2                 ; LIGHTOS_SYS_EXIT
    int 0x80
    jmp .exit

section .bss
align 16
observed: resb 16
