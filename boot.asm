; Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
; ================================================================
; LightOS boot.asm — Multiboot1 → Long Mode (64-bit)
; ================================================================
; Kritik düzeltmeler:
;   1. Page table 0–4GB map (0xE0000000 dahil)
;   2. mcmodel=small → 1MB'de çalışır
;   3. Stack .data'da (BSS clear öncesi güvenli)
;   4. BSS kendi başlangıcından itibaren temizlenir
; ================================================================
bits 32

%macro BOOT_TRACE 1
    mov dx, 0x3F8
    mov al, %1
    out dx, al
%endmacro

; ── Multiboot ─────────────────────────────────────────────────
section .multiboot
    MAGIC    equ 0x1BADB002
    ; Ask GRUB for memory info and a linear framebuffer. UEFI has no VGA text
    ; mode to hand to a Multiboot1 kernel; requesting graphics is required for
    ; the kernel's own framebuffer console to work after GRUB transfers control.
    FLAGS    equ (1<<1) | (1<<2)
    CHECKSUM equ -(MAGIC+FLAGS)
    dd MAGIC, FLAGS, CHECKSUM
    dd 0,0,0,0,0     ; load fields unused
    dd 0              ; linear graphics mode
    dd 1024,768,32    ; requested framebuffer width, height, and depth

; ── Page Tables (4GB identity map, 2MB huge pages) ────────────
section .data
align 4
mb_info_saved: dd 0            ; BSS temizliği boyunca Multiboot ptr korunur
align 4096
pml4:   times 512 dq 0
align 4096
pdpt:   times 512 dq 0
align 4096
pd0:    times 512 dq 0    ; 0   – 1GB
align 4096
pd1:    times 512 dq 0    ; 1   – 2GB
align 4096
pd2:    times 512 dq 0    ; 2   – 3GB
align 4096
pd3:    times 512 dq 0    ; 3   – 4GB

; ── 64-bit GDT ────────────────────────────────────────────────
; Ring 0 (kernel) + Ring 3 (user) segment'leri + TSS.
; Ring 3 segment'ler olmadan CPU asla CPL=3'e geçemez; TSS ise Ring 3'ten
; Ring 0'a dönüşte (interrupt/syscall) kullanılacak kernel stack'ini
; (RSP0) tutar — bu olmadan Ring 3'te bir interrupt/syscall gelince CPU
; hangi stack'e geçeceğini bilemez ve #GP/#DF ile çöker.
align 16
gdt64:
    dq 0                            ; 0x00 null
.code: equ $ - gdt64
    dq 0x00AF9A000000FFFF           ; 0x08 kernel code (Ring 0, L=1)
.data: equ $ - gdt64
    dq 0x00CF92000000FFFF           ; 0x10 kernel data (Ring 0)
.ucode: equ $ - gdt64
    dq 0x00AFFA000000FFFF           ; 0x18 user code   (Ring 3, DPL=11, L=1)
.udata: equ $ - gdt64
    dq 0x00CFF2000000FFFF           ; 0x20 user data   (Ring 3, DPL=11)
.tss: equ $ - gdt64
    dw tss64_end - tss64 - 1        ; 0x28 TSS descriptor (16 byte, low half)
    dw 0                            ; base 15:0 (runtime'da patch edilir)
    db 0                            ; base 23:16
    db 0x89                         ; present, DPL=0, type=1001 (64-bit TSS avail)
    db 0                            ; limit 19:16 + flags
    db 0                            ; base 31:24
    dd 0                            ; base 63:32 (yüksek yarı — TSS 16 byte'lık descriptor)
    dd 0                            ; reserved
gdt64_ptr:
    dw $ - gdt64 - 1
    dq gdt64                        ; 64-bit base

; ── TSS (Task State Segment) ────────────────────────────────────
; 64-bit modda TSS'in tek zorunlu işi RSP0'ı (Ring 3'ten Ring 0'a her
; geçişte kullanılacak kernel stack tepe adresi) tutmak. IST alanları
; (Interrupt Stack Table) şimdilik kullanılmıyor, 0 bırakılıyor.
align 16
tss64:
    dd 0                    ; reserved
    dq 0                    ; RSP0 — runtime'da kernel stack tepe adresiyle doldurulur
    dq 0                    ; RSP1 (kullanılmıyor)
    dq 0                    ; RSP2 (kullanılmıyor)
    dq 0                    ; reserved
    times 7 dq 0            ; IST1-7 (kullanılmıyor)
    dq 0                    ; reserved
    dw 0                    ; reserved
    dw tss64_end - tss64    ; I/O map base (yok, tüm limit = disable I/O bitmap)
tss64_end:

; ── Stack (in .data → valid before BSS clear) ─────────────────
align 16
stack_bottom: times 65536 db 0
stack_top:
lowmem_choice: db 0

; ── 32-bit GDT (PM geçiş sonrası) ────────────────────────────
gdt32:
    dq 0
    dw 0xFFFF,0x0000,0x9A00,0x00CF   ; code 0x08
    dw 0xFFFF,0x0000,0x9200,0x00CF   ; data 0x10
gdt32_end:
gdt32_ptr:
    dw gdt32_end - gdt32 - 1
    dd gdt32

; ── BSS bounds ────────────────────────────────────────────────
section .bss
align 16
global __bss_start, __bss_end
__bss_start:
resb 0
__bss_end:
resb 0

; ── Entry ─────────────────────────────────────────────────────
section .text
global _start, gdt64, tss64
extern kernel_main

_start:
    cli
    mov esp, stack_top          ; stack .data'da, güvenli

    ; Keep a tiny serial trace available before any C code or framebuffer
    ; setup. It lets the QEMU terminal identify a failed boot stage.
    mov dx, 0x3F9
    xor al, al
    out dx, al
    mov dx, 0x3FB
    mov al, 0x80
    out dx, al
    mov dx, 0x3F8
    mov al, 1
    out dx, al
    mov dx, 0x3F9
    xor al, al
    out dx, al
    mov dx, 0x3FB
    mov al, 3
    out dx, al
    mov dx, 0x3FA
    mov al, 0xC7
    out dx, al
    mov dx, 0x3FC
    mov al, 0x0B
    out dx, al
    BOOT_TRACE 'A'

    ; GDT32 + segment reload
    lgdt [gdt32_ptr]
    BOOT_TRACE 'B'
    jmp 0x08:.r32
.r32:
    BOOT_TRACE 'C'
    mov ax,0x10
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax
    mov ss,ax
    BOOT_TRACE 'D'

    ; EBX sakla (multiboot info ptr)
    mov [mb_info_saved], ebx
    BOOT_TRACE 'E'

    ; Minimum RAM kontrolü kernel/page table kurulumundan önce yapılır.
    ; UEFI GRUB'ta mem_lower/mem_upper bazen eksik veya tutarsız olabildiği
    ; için önce Multiboot mmap içindeki kullanılabilir RAM aralıklarını topla.
    test dword [ebx], (1<<6)       ; Multiboot memory-map bilgisi var mı?
    jz .memory_fallback
    mov esi, [ebx+48]              ; mmap_addr
    mov ecx, [ebx+44]              ; mmap_length (byte)
    test esi, esi
    jz .memory_fallback
    test ecx, ecx
    jz .memory_fallback
    xor edi, edi                   ; toplam kullanılabilir RAM, alt 32 bit
    xor ebp, ebp                   ; toplam kullanılabilir RAM, üst 32 bit
.memory_map_loop:
    cmp ecx, 24                    ; size dword + en az 20 byte entry
    jb .memory_map_total
    mov eax, [esi]                 ; sonraki alanların byte sayısı
    cmp eax, 20
    jb .memory_check_done          ; bozuk mmap ise hatalı düşük RAM deme
    lea edx, [eax+4]
    cmp edx, ecx
    ja .memory_map_total
    cmp dword [esi+20], 1          ; type 1 = usable RAM
    jne .memory_map_next
    add edi, [esi+12]              ; region length low
    adc ebp, [esi+16]              ; region length high
.memory_map_next:
    add esi, edx
    sub ecx, edx
    jmp .memory_map_loop
.memory_map_total:
    test ebp, ebp
    jnz .memory_check_done         ; 4 GiB'den fazla kullanılabilir RAM
    cmp edi, 0x04000000            ; 64 MiB
    jae .memory_check_done
    BOOT_TRACE 'L'
    call lowmem_prompt
    jmp .memory_check_done
.memory_fallback:
    ; Eski/eksik GRUB sürümleri mmap vermiyorsa mem_lower + mem_upper kullan.
    test dword [ebx], 1
    jz .memory_check_done
    mov eax, [ebx+4]
    add eax, 1024
    add eax, [ebx+8]
    cmp eax, 65536
    jae .memory_check_done
    BOOT_TRACE 'L'
    call lowmem_prompt
.memory_check_done:
    BOOT_TRACE 'F'

    ; ── Page table kur ──────────────────────────────────────
    ; PML4[0] → pdpt
    ; NOT: 0x07 = Present|Writable|User(U/S). x86-64 paging'de her
    ; seviyede (PML4→PDPT→PD) U/S biti açık olmalı — tek bir seviyede
    ; kapalı kalırsa Ring 3 kodu o adrese hiç erişemez (page fault).
    ; Şu an tüm bellek tek adres alanında (kernel+uygulamalar aynı
    ; sayfalar) olduğundan tüm 0-4GB'ı user-accessible yapıyoruz; gerçek
    ; kernel/user ayrımı ileride process başına ayrı sayfa tabloları
    ; kurulduğunda inceltilecek.
    mov eax, pdpt
    or  eax, 0x07
    mov [pml4], eax

    ; PDPT[0..3] → pd0..pd3
    mov eax, pd0
    or  eax, 0x07
    mov [pdpt+0],  eax
    mov eax, pd1
    or  eax, 0x07
    mov [pdpt+8],  eax
    mov eax, pd2
    or  eax, 0x07
    mov [pdpt+16], eax
    mov eax, pd3
    or  eax, 0x07
    mov [pdpt+24], eax

    ; pd0: 0x000000 – 0x3FFFFFFF (512 × 2MB)
    mov ecx, 0
.pd0:
    mov eax, 0x200000
    mul ecx
    or  eax, 0x87          ; present+writable+huge
    mov [pd0 + ecx*8], eax
    inc ecx
    cmp ecx, 512
    jne .pd0

    ; pd1: 0x40000000 – 0x7FFFFFFF
    mov ecx, 0
.pd1:
    mov eax, 0x200000
    mul ecx
    add eax, 0x40000000
    or  eax, 0x87
    mov [pd1 + ecx*8], eax
    inc ecx
    cmp ecx, 512
    jne .pd1

    ; pd2: 0x80000000 – 0xBFFFFFFF
    mov ecx, 0
.pd2:
    mov eax, 0x200000
    mul ecx
    add eax, 0x80000000
    or  eax, 0x87
    mov [pd2 + ecx*8], eax
    inc ecx
    cmp ecx, 512
    jne .pd2

    ; pd3: 0xC0000000 – 0xFFFFFFFF  ← 0xE0000000 (VRAM) burada!
    mov ecx, 0
.pd3:
    mov eax, 0x200000
    mul ecx
    add eax, 0xC0000000
    or  eax, 0x87
    mov [pd3 + ecx*8], eax
    inc ecx
    cmp ecx, 512
    jne .pd3

; 32-bit protected mode pre-kernel RAM warning. Uses VGA text memory only,
; so it does not depend on the kernel framebuffer or its memory allocations.
    jmp boot_page_tables
lowmem_prompt:
    mov edi, 0xB8000
    mov ecx, 2000
    mov eax, 0x1F201F20          ; white on blue, two blank cells
    rep stosd
    mov esi, lowmem_line1
    mov edi, 8*80+7
    call lowmem_print
    mov esi, lowmem_line2
    mov edi, 10*80+27
    call lowmem_print
.menu:
    mov edi, 13*80
    mov ecx, 40
    mov eax, 0x1F201F20
    rep stosd
    mov edi, 14*80
    mov ecx, 40
    mov eax, 0x1F201F20
    rep stosd
    mov esi, lowmem_option0
    mov edi, 13*80+28
    cmp byte [lowmem_choice], 0
    jne .draw_first
    mov esi, lowmem_selected0
.draw_first:
    call lowmem_print
    mov esi, lowmem_option1
    mov edi, 14*80+27
    cmp byte [lowmem_choice], 1
    jne .draw_second
    mov esi, lowmem_selected1
.draw_second:
    call lowmem_print
.key_wait:
    in al, 0x64
    test al, 1
    jz .key_wait
    in al, 0x60
    cmp al, 0xE0
    je .key_wait
    test al, 0x80
    jnz .key_wait
    cmp al, 0x48                ; Up
    je .choose_boot
    cmp al, 0x16                ; U
    je .choose_boot
    cmp al, 0x50                ; Down
    je .choose_shutdown
    cmp al, 0x20                ; D
    je .choose_shutdown
    cmp al, 0x1C                ; Enter
    je .confirm
    jmp .key_wait
.choose_boot:
    mov byte [lowmem_choice], 0
    jmp .menu
.choose_shutdown:
    mov byte [lowmem_choice], 1
    jmp .menu
.confirm:
    cmp byte [lowmem_choice], 0
    je .prompt_return
    mov dx, 0x0604
    mov ax, 0x2000
    out dx, ax
    mov dx, 0xB004
    out dx, ax
    mov dx, 0x4004
    mov ax, 0x3400
    out dx, ax
.halt:
    hlt
    jmp .halt
.prompt_return:
    ret

; ESI=zero-terminated string, EDI=VGA text cell index.
lowmem_print:
    push eax
.print_next:
    lodsb
    test al, al
    jz .print_done
    mov ah, 0x1F                ; white foreground, blue background
    mov [0xB8000+edi*2], ax
    inc edi
    jmp .print_next
.print_done:
    pop eax
    ret

lowmem_line1: db "Your PC hardware doesn't supports the minimum system requirement",0
lowmem_line2: db "System halted TOO LOW MEM",0
lowmem_option0: db "   Boot LightOS anyway",0
lowmem_selected0: db ">  Boot LightOS anyway",0
lowmem_option1: db "   Shut Down (recommended)",0
lowmem_selected1: db ">  Shut Down (recommended)",0

boot_page_tables:
    ; ── Long Mode aktif ────────────────────────────────────
    ; CR3 = PML4
    mov eax, pml4
    mov cr3, eax

    ; CR4.PAE + SSE
    mov eax, cr4
    or  eax, (1<<5)|(1<<9)|(1<<10)
    mov cr4, eax

    ; EFER.LME + NXE
    mov ecx, 0xC0000080
    rdmsr
    or  eax, (1<<8)|(1<<11)
    wrmsr

    ; CR0: PG + PE + WP
    mov eax, cr0
    or  eax, (1<<31)|(1<<16)|(1<<0)
    mov cr0, eax

    ; 64-bit GDT ve far jump
    lgdt [gdt64_ptr]
    jmp 0x08:long_entry

; ── 64-bit giriş ──────────────────────────────────────────────
bits 64
long_entry:
    BOOT_TRACE 'G'
    mov ax, 0x10
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax
    mov ss,ax
    mov rsp, stack_top          ; 64-bit stack

    ; BSS temizle
    mov rdi, __bss_start
    mov rcx, __bss_end
    sub rcx, rdi
    jle .bss_done
    shr rcx, 3                  ; qword sayısı
    xor rax, rax
    rep stosq
.bss_done:

    ; FPU/SSE reset
    fninit
    
    ; kernel_main(mb_info*) — System V ABI: arg1 = rdi
    ; .data'da saklanan Multiboot ptr'yi rdi'ye geçir
    mov  edi, [mb_info_saved]   ; 32-bit write zero-extends rdi
    BOOT_TRACE 'H'
    call kernel_main

.hang:
    cli
    hlt
    jmp .hang
