#ifndef RING3_H
#define RING3_H
/*
 * kernel/ring3.h — Ring 0 / Ring 3 Ayrımı (LightOS 3-beta'ya doğru)
 * ============================================================================
 * LightOS'un "her şey Ring 0'da, tek adres alanında" bare-metal mimarisinden
 * gerçek bir işletim sistemine geçişteki ikinci büyük adım (birincisi
 * CandleFS'ti). Bu dosya şunları kurar:
 *
 *   1. IDT (Interrupt Descriptor Table) — LightOS'ta bu ŞİMDİYE KADAR HİÇ
 *      yoktu. Herhangi bir CPU exception'ı doğrudan "double fault → triple
 *      fault → donanım reset" zincirine gidiyordu. Artık en azından syscall
 *      gate'i var.
 *   2. TSS (Task State Segment) — Ring 3'ten Ring 0'a her interrupt/syscall
 *      geçişinde CPU'nun hangi kernel stack'ine atlayacağını (RSP0) belirtir.
 *   3. Ring 3'e gerçek geçiş — `enter_ring3()`, verilen bir C fonksiyonunu
 *      GERÇEKTEN CPL=3'te çalıştırır. Bu bir simülasyon değildir: CPU'nun
 *      donanımsal ayrıcalık seviyesi değişir, Ring 3 kodu artık Ring 0'a
 *      ayrılmış bellek/portlara doğrudan erişemez.
 *   4. `int 0x80` syscall arayüzü — test syscall'ları ve ilk ELF modülünün
 *      serial write/exit hizmetleri.
 *   5. Ring 3'ten Ring 0'a "temiz dönüş" — gerçek bir scheduler/context-
 *      switch mekanizması henüz yok, ama SYS_EXIT syscall'ı geldiğinde
 *      kaydedilmiş kernel context'ine (RSP/callee-saved register'lar) geri
 *      dönerek enter_ring3()'ün normal bir C fonksiyonu gibi "dönmesini"
 *      sağlıyoruz.
 *
 * ÖNEMLİ — kapsam: Bu, mevcut shell/Notepad/Calculator gibi hiçbir
 * uygulamayı Ring 3'e TAŞIMIYOR. İlk bağımsız ELF uygulaması boot modülü
 * olarak çalıştırılır; GUI uygulamaları hâlâ Ring 0'dadır. Sayfa tabloları
 * henüz kullanıcı/çekirdek belleğini birbirinden ayırmaz.
 */
#include <stdint.h>
#include "../drivers/serial.h"

/* boot.asm'da tanımlı, GDT ve TSS'in gerçek bellek adresleri */
extern "C" uint8_t gdt64[];
extern "C" uint8_t tss64[];

/* ── IDT Gate yapısı (64-bit interrupt gate, 16 byte) ── */
struct IdtGate {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
};
struct IdtPtr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static IdtGate g_idt[256];
static IdtPtr  g_idt_ptr;

static void idt_set_gate(int n, uint64_t handler, uint16_t selector, uint8_t type_dpl){
    g_idt[n].offset_low  = (uint16_t)(handler & 0xFFFF);
    g_idt[n].selector    = selector;
    g_idt[n].ist         = 0;
    g_idt[n].type_attr   = type_dpl;
    g_idt[n].offset_mid  = (uint16_t)((handler >> 16) & 0xFFFF);
    g_idt[n].offset_high = (uint32_t)((handler >> 32) & 0xFFFFFFFF);
    g_idt[n].reserved    = 0;
}

/* ── Syscall numaraları ── */
#define SYS_WRITE_CHAR 1   /* rdi=karakter, rsi=renk(0xRRGGBB) */
#define SYS_EXIT       2   /* Ring 3 test fonksiyonu bitince Ring 0'a dön */
#define SYS_WRITE      3   /* rdi=user buffer, rsi=byte count (serial console) */

extern "C" uint32_t multiboot_mod_count;
extern "C" uint32_t multiboot_mod_addr;
extern "C" void* exception_stub_table[32];
static const uint64_t USER_APP_BASE  = 0x02000000ULL;
static const uint64_t USER_APP_LIMIT = 0x03000000ULL;

/* ── Ring 3'ten Ring 0'a "temiz dönüş" mekanizması ──
 * enter_ring3() çağrıldığı an CPU context'i (RSP, RIP, RFLAGS) tamamen
 * değişir; normal bir "ret" ile geri dönülemez, çünkü iretq stack'i
 * Ring 3'e çevirmiştir. Ring 3'e geçmeden HEMEN ÖNCE kernel'in o anki
 * RSP ve callee-saved register'larını (RBX,RBP,R12-R15) buraya
 * kaydediyoruz. SYS_EXIT syscall'ı geldiğinde bu context'i geri
 * yükleyip "ret" ile enter_ring3()'ü çağıran koda atlıyoruz — basit ama
 * gerçek bir "kullanıcı modundan çekirdeğe dönüş" (tek yönlü/tek
 * seferlik; gerçek bir scheduler değil). */
struct Ring0Context {
    uint64_t rsp, rbx, rbp, r12, r13, r14, r15;
    bool     valid;
};
static Ring0Context g_kernel_ctx;

extern "C" void ring3_return_to_kernel(){
    __asm__ volatile(
        "mov %0, %%rsp\n"
        "mov %1, %%rbx\n"
        "mov %2, %%rbp\n"
        "mov %3, %%r12\n"
        "mov %4, %%r13\n"
        "mov %5, %%r14\n"
        "mov %6, %%r15\n"
        "ret\n"
        :: "m"(g_kernel_ctx.rsp), "m"(g_kernel_ctx.rbx), "m"(g_kernel_ctx.rbp),
           "m"(g_kernel_ctx.r12), "m"(g_kernel_ctx.r13), "m"(g_kernel_ctx.r14),
           "m"(g_kernel_ctx.r15)
    );
}

/* Ring 3 kodunun syscall ile istediği şey burada, Ring 0'da işlenir.
 * Bu fonksiyon KERNEL modunda (CPL=0) çalışır. */
static volatile bool     g_ring3_test_done  = false;
static volatile uint64_t g_ring3_last_char  = 0;
static volatile uint64_t g_ring3_last_color = 0;

extern "C" void ring3_syscall_dispatch(uint64_t num, uint64_t arg1, uint64_t arg2){
    switch(num){
        case SYS_WRITE_CHAR:
            /* Kanıt amaçlı: Ring 3'ten gelen syscall argümanlarını Ring 0
             * tarafında gözlemlenebilir hale getiriyoruz. Gerçek font/
             * DrawString çizimine bağlamak bu dosyayı shell.cpp'ye
             * bağımlı kılardı — o bağ, uygulamaları gerçekten Ring 3'e
             * taşırken kurulacak. */
            g_ring3_last_char  = arg1;
            g_ring3_last_color = arg2;
            break;
        case SYS_WRITE: {
            uintptr_t p = (uintptr_t)arg1;
            uint64_t n = arg2;
            if(p < USER_APP_BASE || p >= USER_APP_LIMIT) break;
            if(n > 4096) n = 4096;
            if(n > USER_APP_LIMIT - p) n = USER_APP_LIMIT - p;
            for(uint64_t i=0;i<n;i++) serial_putc(COM1, ((const char*)p)[i]);
            break;
        }
        case SYS_EXIT:
            g_ring3_test_done = true;
            /* iretq ile Ring 3'e dönmek yerine kaydedilmiş kernel
             * context'ine atlıyoruz — Ring 3 kodu bir daha çalışmaz. */
            ring3_return_to_kernel();
            break; /* buraya asla ulaşılmaz */
        default:
            break;
    }
}

/* ── int 0x80 handler (assembly trampoline) ──
 * Sözleşmemiz: rax=syscall no, rdi=arg1, rsi=arg2.
 * ring3_syscall_dispatch(num,arg1,arg2) System V ABI'de rdi=num,
 * rsi=arg1, rdx=arg2 bekliyor — üç registerı da ara register'lar
 * (r8/r9/r10) üzerinden güvenli şekilde yeniden sıralıyoruz (doğrudan
 * zincirleme mov, ilk mov'un yazdığı değeri ikincisinin okumasına yol
 * açacağından KULLANILMIYOR). */
extern "C" void isr80_stub();
__asm__(
    ".global isr80_stub\n"
    "isr80_stub:\n"
    "   push %rax\n"
    "   push %rdi\n"
    "   push %rsi\n"
    "   push %rdx\n"
    "   push %rcx\n"
    "   push %r8\n"
    "   push %r9\n"
    "   push %r10\n"
    "   push %r11\n"
    "   mov %rax, %r8\n"
    "   mov %rdi, %r9\n"
    "   mov %rsi, %r10\n"
    "   mov %r8, %rdi\n"
    "   mov %r9, %rsi\n"
    "   mov %r10, %rdx\n"
    "   call ring3_syscall_dispatch\n"
    "   pop %r11\n"
    "   pop %r10\n"
    "   pop %r9\n"
    "   pop %r8\n"
    "   pop %rcx\n"
    "   pop %rdx\n"
    "   pop %rsi\n"
    "   pop %rdi\n"
    "   pop %rax\n"
    "   iretq\n"
);

/* ── IDT'yi kur ── */
static void idt_init(){
    for(int i=0;i<256;i++) idt_set_gate(i, 0, 0, 0);
    /* Preserve CPU exception routing when Ring 3 installs its syscall IDT.
     * Leaving these entries empty would turn a user fault into a triple fault. */
    for(int i=0;i<32;i++)
        idt_set_gate(i,(uint64_t)(uintptr_t)exception_stub_table[i],0x08,0x8E);
    /* 0x80: syscall gate. DPL=3 (Ring 3'ten çağrılabilsin — DPL=0 olsaydı
     * Ring 3 kodu int 0x80 tetiklediğinde #GP alırdı).
     * type_attr=0xEE = present(1) DPL(11) type(01110=64-bit interrupt gate) */
    idt_set_gate(0x80, (uint64_t)(uintptr_t)isr80_stub, 0x08, 0xEE);
    g_idt_ptr.limit = sizeof(g_idt)-1;
    g_idt_ptr.base  = (uint64_t)(uintptr_t)g_idt;
    __asm__ volatile("lidt %0" :: "m"(g_idt_ptr));
}

/* ── TSS'i kur ── */
static uint8_t g_ring0_stack[16384] __attribute__((aligned(16)));

static void tss_init(){
    uint64_t tss_addr = (uint64_t)(uintptr_t)tss64;
    uint8_t* gdt_tss = (uint8_t*)(uintptr_t)gdt64 + 0x28; /* .tss offset (boot.asm) */
    gdt_tss[2] = (uint8_t)(tss_addr & 0xFF);
    gdt_tss[3] = (uint8_t)((tss_addr >> 8) & 0xFF);
    gdt_tss[4] = (uint8_t)((tss_addr >> 16) & 0xFF);
    gdt_tss[7] = (uint8_t)((tss_addr >> 24) & 0xFF);
    *(uint32_t*)(gdt_tss+8) = (uint32_t)((tss_addr >> 32) & 0xFFFFFFFF);

    uint64_t rsp0 = (uint64_t)(uintptr_t)(g_ring0_stack + sizeof(g_ring0_stack));
    *(uint64_t*)((uint8_t*)(uintptr_t)tss64 + 4) = rsp0; /* TSS+4 = RSP0 alanı */

    __asm__ volatile("ltr %0" :: "r"((uint16_t)0x28));
}

/* ── Ring 3'e gerçek geçiş ── */
static uint8_t g_ring3_stack[16384] __attribute__((aligned(16)));

extern "C" void enter_ring3(void (*user_func)()){
    __asm__ volatile(
        "mov %%rsp, %0\n"
        "mov %%rbx, %1\n"
        "mov %%rbp, %2\n"
        "mov %%r12, %3\n"
        "mov %%r13, %4\n"
        "mov %%r14, %5\n"
        "mov %%r15, %6\n"
        : "=m"(g_kernel_ctx.rsp), "=m"(g_kernel_ctx.rbx), "=m"(g_kernel_ctx.rbp),
          "=m"(g_kernel_ctx.r12), "=m"(g_kernel_ctx.r13), "=m"(g_kernel_ctx.r14),
          "=m"(g_kernel_ctx.r15)
    );
    g_kernel_ctx.valid = true;

    uint64_t user_stack    = (uint64_t)(uintptr_t)(g_ring3_stack + sizeof(g_ring3_stack));
    uint64_t user_code_sel = 0x18 | 3; /* 0x1B, RPL=3 */
    uint64_t user_data_sel = 0x20 | 3; /* 0x23, RPL=3 */
    uint64_t rflags;
    __asm__ volatile("pushfq; pop %0" : "=r"(rflags));
    rflags |= 0x200; /* IF=1 */

    __asm__ volatile(
        "mov %w0, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "push %0\n"          /* SS */
        "push %1\n"          /* RSP */
        "push %2\n"          /* RFLAGS */
        "push %3\n"          /* CS */
        "push %4\n"          /* RIP */
        "iretq\n"
        :: "r"(user_data_sel), "r"(user_stack), "r"(rflags),
           "r"(user_code_sel), "r"((uint64_t)(uintptr_t)user_func)
        : "ax"
    );
    /* SYS_EXIT geldiğinde ring3_return_to_kernel() tam olarak BURAYA
     * ("ret" ile döneceği adrese) atlıyor. */
}

/* ── Ring 3'te çalışacak test fonksiyonu ──
 * GERÇEKTEN CPL=3'te çalışır: doğrudan outb/inb ya da VRAM yazımı
 * denese #GP alır. Tek yolu int 0x80 syscall'dır. */
extern "C" void ring3_test_function(){
    __asm__ volatile(
        "mov $1, %%rax\n"   /* SYS_WRITE_CHAR */
        "mov $65, %%rdi\n"  /* 'A' */
        "mov $0x00FF00, %%rsi\n"
        "int $0x80\n"
        ::: "rax","rdi","rsi"
    );
    __asm__ volatile(
        "mov $2, %%rax\n"   /* SYS_EXIT */
        "int $0x80\n"
        ::: "rax"
    );
    /* Buraya ULAŞILMAMALI (SYS_EXIT zaten Ring 0'a dönmüş olmalı).
     * Güvenlik ağı: kontrolsüz bir adrese düşmektense sonsuz hlt. */
    for(;;) __asm__ volatile("hlt");
}

/* ── Dışarıya açılan tek fonksiyon: Ring 3 kanıtını çalıştır ──
 * start_shell()'in başında, GUI hiçbir şey başlamadan önce çağrılır.
 * Mevcut shell/GUI akışını hiç etkilemez; sonucu serial log'a yazar. */
static void run_ring3_proof(){
    idt_init();
    tss_init();
    serial_log("ring3: IDT+TSS kuruldu, Ring 3'e geciliyor...");

    enter_ring3(ring3_test_function);

    /* Buraya ULAŞTIYSA: Ring 3 → syscall → Ring 0 dönüş zinciri gerçekten
     * çalışmış demektir — CPU fiilen CPL=3'e geçti, ayrıcalıksız modda
     * çalıştı, int 0x80 ile Ring 0'a syscall attı, context-switch ile
     * buraya (normal bir C fonksiyonu gibi) geri döndü. */
    if(g_ring3_test_done){
        serial_log("ring3: BASARILI - Ring 3'ten donduk, syscall calisti.");
        if(g_ring3_last_char==65 && g_ring3_last_color==0x00FF00){
            serial_log("ring3: syscall argumanlari DOGRU (char=65 'A', color=0x00FF00).");
        } else {
            serial_log("ring3: UYARI - syscall argumanlari beklenenden farkli.");
        }
    } else {
        serial_log("ring3: HATA - donduk ama g_ring3_test_done false.");
    }
}

struct UserElf64Header {
    uint8_t ident[16]; uint16_t type, machine; uint32_t version;
    uint64_t entry, phoff, shoff; uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} __attribute__((packed));
struct UserElf64ProgramHeader {
    uint32_t type, flags; uint64_t offset, vaddr, paddr, filesz, memsz, align;
} __attribute__((packed));
struct MultibootModule { uint32_t start, end, string, reserved; } __attribute__((packed));

/* Early userland loader: fixed-address ELF64 PT_LOAD segments. The current
 * boot page tables are shared and user-accessible; page-level isolation is a
 * later step, but this executes a standalone binary through Ring 3/syscalls. */
static bool load_and_run_user_elf(const uint8_t* image, uint32_t image_size){
    if(!image || image_size < sizeof(UserElf64Header)) return false;
    const UserElf64Header* eh=(const UserElf64Header*)image;
    if(eh->ident[0]!=0x7F || eh->ident[1]!='E' || eh->ident[2]!='L' || eh->ident[3]!='F' ||
       eh->ident[4]!=2 || eh->ident[5]!=1 || eh->type!=2 || eh->machine!=62 ||
       eh->phentsize!=sizeof(UserElf64ProgramHeader) || eh->phnum==0) return false;
    if(eh->phoff > image_size || (uint64_t)eh->phnum*eh->phentsize > image_size-eh->phoff) return false;
    const UserElf64ProgramHeader* ph=(const UserElf64ProgramHeader*)(image+eh->phoff);
    bool entry_loaded=false;
    for(uint16_t i=0;i<eh->phnum;i++){
        if(ph[i].type!=1) continue;
        if(ph[i].filesz>ph[i].memsz || ph[i].offset>image_size || ph[i].filesz>image_size-ph[i].offset ||
           ph[i].vaddr<USER_APP_BASE || ph[i].vaddr>=USER_APP_LIMIT ||
           ph[i].memsz>USER_APP_LIMIT-ph[i].vaddr) return false;
        uint8_t* dst=(uint8_t*)(uintptr_t)ph[i].vaddr;
        const uint8_t* src=image+ph[i].offset;
        for(uint64_t j=0;j<ph[i].filesz;j++) dst[j]=src[j];
        for(uint64_t j=ph[i].filesz;j<ph[i].memsz;j++) dst[j]=0;
        if(eh->entry>=ph[i].vaddr && eh->entry<ph[i].vaddr+ph[i].memsz) entry_loaded=true;
    }
    if(!entry_loaded) return false;
    serial_log("user ELF: entering Ring 3 module");
    enter_ring3((void(*)())(uintptr_t)eh->entry);
    return true;
}

static void run_first_user_module(){
    if(!multiboot_mod_count || !multiboot_mod_addr){ serial_log("user ELF: no Multiboot module supplied"); return; }
    const MultibootModule* mods=(const MultibootModule*)(uintptr_t)multiboot_mod_addr;
    const MultibootModule& m=mods[0];
    if(m.end<m.start || m.end==m.start){ serial_log("user ELF: invalid module bounds"); return; }
    if(load_and_run_user_elf((const uint8_t*)(uintptr_t)m.start,m.end-m.start))
        serial_log("user ELF: module returned to kernel");
    else serial_log("user ELF: rejected module (format/address bounds)");
}

#endif
