; Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
bits 64
section .text

extern kernel_exception_panic
extern g_fpu_trap_scratch
global exception_stub_table

%macro EXC_NOERR 1
global exception_stub_%1
exception_stub_%1:
    push qword 0
    push qword %1
    jmp exception_common
%endmacro

%macro EXC_ERR 1
global exception_stub_%1
exception_stub_%1:
    push qword %1
    jmp exception_common
%endmacro

EXC_NOERR 0
EXC_NOERR 1
EXC_NOERR 2
EXC_NOERR 3
EXC_NOERR 4
EXC_NOERR 5
EXC_NOERR 6
EXC_NOERR 7
EXC_ERR   8
EXC_NOERR 9
EXC_ERR   10
EXC_ERR   11
EXC_ERR   12
EXC_ERR   13
EXC_ERR   14
EXC_NOERR 15
EXC_NOERR 16
EXC_ERR   17
EXC_NOERR 18
EXC_NOERR 19
EXC_NOERR 20
EXC_ERR   21
EXC_NOERR 22
EXC_NOERR 23
EXC_NOERR 24
EXC_NOERR 25
EXC_NOERR 26
EXC_NOERR 27
EXC_NOERR 28
EXC_ERR   29
EXC_ERR   30
EXC_NOERR 31

exception_common:
    cld
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    fxsave64 [rel g_fpu_trap_scratch]
    mov r12, rsp
    mov rdi, [r12+120] ; vector
    mov rsi, [r12+128] ; error code
    mov rdx, [r12+136] ; instruction pointer
    mov rcx, [r12+144] ; code segment (CPL identifies user faults)
    xor r8, r8
    cmp rdi, 14
    jne .no_page_fault_address
    mov rax, cr2
    mov r8, rax
.no_page_fault_address:
    and rsp, -16
    call kernel_exception_panic
    mov rsp, r12
    fxrstor64 [rel g_fpu_trap_scratch]
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    add rsp, 16                  ; vector + error code
    iretq
.halt:
    cli
    hlt
    jmp .halt

section .rodata
align 8
exception_stub_table:
    dq exception_stub_0,  exception_stub_1,  exception_stub_2,  exception_stub_3
    dq exception_stub_4,  exception_stub_5,  exception_stub_6,  exception_stub_7
    dq exception_stub_8,  exception_stub_9,  exception_stub_10, exception_stub_11
    dq exception_stub_12, exception_stub_13, exception_stub_14, exception_stub_15
    dq exception_stub_16, exception_stub_17, exception_stub_18, exception_stub_19
    dq exception_stub_20, exception_stub_21, exception_stub_22, exception_stub_23
    dq exception_stub_24, exception_stub_25, exception_stub_26, exception_stub_27
    dq exception_stub_28, exception_stub_29, exception_stub_30, exception_stub_31
