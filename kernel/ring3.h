/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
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
 * Kapsam: GUI uygulamaları ve sürücüler hâlâ Ring 0'dadır. İlk bağımsız ELF
 * için ayrı CR3 kökü kurulur; yalnızca ELF PT_LOAD sayfaları ve kullanıcı
 * stack'i Ring 3'e açılır, kernel eşlemeleri supervisor kalır. Genel allocator,
 * scheduler ve user-fault recovery henüz yoktur.
 */
#include <stdint.h>
#include "../drivers/serial.h"
#include "pm/page_alloc.h"
#include "../userland/liblightos/syscall.h"

/* FXSAVE areas shared with the Ring 3 trap/scheduler paths. */
extern "C" {
alignas(16) uint8_t g_fpu_trap_scratch[512];
alignas(16) uint8_t g_kernel_fpu_state[512];
volatile uint8_t g_kernel_fpu_valid=0;
}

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
#define SYS_WRITE_CHAR LIGHTOS_SYS_WRITE_CHAR
#define SYS_EXIT       LIGHTOS_SYS_EXIT
#define SYS_WRITE      LIGHTOS_SYS_CONSOLE_WRITE
#define SYS_OPEN       LIGHTOS_SYS_OPEN
#define SYS_READ       LIGHTOS_SYS_READ
#define SYS_CLOSE      LIGHTOS_SYS_CLOSE
#define SYS_FILE_WRITE LIGHTOS_SYS_FILE_WRITE
#define SYS_SEEK       LIGHTOS_SYS_SEEK

static bool vfs_save();

extern "C" uint32_t multiboot_mod_count;
extern "C" uint32_t multiboot_mod_addr;
extern "C" void* exception_stub_table[32];
static const uint64_t USER_APP_BASE  = 0x0000008000000000ULL; /* PML4 slot 1: isolated user range at 512 GiB */
static const uint64_t USER_PAGE_SIZE = 4096ULL;
static const uint32_t USER_STACK_PAGES = 16;
static const uint64_t USER_APP_LIMIT = USER_APP_BASE+0x200000000ULL; /* sparse 8 GiB process VA window */
static const uint64_t USER_STACK_PAGE = USER_APP_LIMIT-(USER_STACK_PAGES+1ULL)*USER_PAGE_SIZE;
static const uint32_t USER_APP_PAGE_COUNT =
    (uint32_t)((USER_APP_LIMIT-USER_APP_BASE)/USER_PAGE_SIZE);
static const uint8_t USER_PAGE_WRITE=1, USER_PAGE_EXEC=2, USER_PAGE_READ=4;
static volatile bool g_user_process_active = false;
static uint8_t proc_current_page_perm(uint32_t index); /* implemented by proc.h */
static bool proc_prepare_current_page(uint32_t index,bool write); /* implemented by proc.h */

/* Legacy synchronous Ring 3 uses this flat map. Scheduled processes query
 * their sparse permission metadata through proc_current_page_perm(). */
static const uint32_t LEGACY_USER_PAGE_COUNT=0x04000000u/(uint32_t)USER_PAGE_SIZE;
static uint8_t g_user_page_perms[LEGACY_USER_PAGE_COUNT];
static inline uint8_t ring3_user_perm(uint32_t index){
    if(index>=USER_APP_PAGE_COUNT) return 0;
    if(g_user_process_active) return proc_current_page_perm(index);
    return index<LEGACY_USER_PAGE_COUNT?g_user_page_perms[index]:0;
}

/* The initial runtime is single-process and synchronous. Keep descriptors
 * private to the currently running ELF and reset them at every launch. */
static const int RING3_FD_COUNT=128;
struct Ring3FileHandle { int inode; uint32_t offset; uint8_t flags; bool used; };
static Ring3FileHandle g_ring3_fds[RING3_FD_COUNT];
static bool g_ring3_vfs_dirty=false;
static uint8_t g_ring3_file_scratch[CFS_MAX_FILE_SIZE];
static bool ring3_flush_vfs();

static void ring3_reset_fds(){
    (void)ring3_flush_vfs();
    for(int i=0;i<RING3_FD_COUNT;i++){
        if(g_ring3_fds[i].used) g_vfs.CloseInode(g_ring3_fds[i].inode);
        g_ring3_fds[i].inode=-1;
        g_ring3_fds[i].offset=0;
        g_ring3_fds[i].flags=0;
        g_ring3_fds[i].used=false;
    }
}

static bool ring3_flush_vfs(){
    if(!g_ring3_vfs_dirty) return true;
    if(!vfs_save()) return false;
    g_ring3_vfs_dirty=false;
    return true;
}

static bool user_range_readable(uint64_t address,uint64_t length);

static bool user_range_writable(uint64_t address,uint64_t length){
    if(length==0) return true;
    if(address<USER_APP_BASE || address>=USER_APP_LIMIT ||
       length>USER_APP_LIMIT-address) return false;
    uint64_t last=address+length-1;
    for(uint64_t page=address&~(USER_PAGE_SIZE-1);page<=last;page+=USER_PAGE_SIZE){
        uint32_t index=(uint32_t)((page-USER_APP_BASE)/USER_PAGE_SIZE);
        if(index>=USER_APP_PAGE_COUNT || !(ring3_user_perm(index)&USER_PAGE_WRITE)) return false;
        if(g_user_process_active && !proc_prepare_current_page(index,true)) return false;
    }
    return true;
}

static int ring3_copy_path(uint64_t user_path,char* path,uint32_t capacity){
    if(capacity<2 || !user_range_readable(user_path,1)) return -1;
    uint32_t n=0;
    for(;n<capacity-1;n++){
        if(!user_range_readable(user_path+n,1)) return -1;
        char c=((const char*)(uintptr_t)user_path)[n];
        path[n]=c;
        if(c==0) return n>0?0:-1;
    }
    path[capacity-1]=0;
    return -1;
}

static int ring3_resolve_path(const char* path){
    if(!path || path[0]!='/') return -1;
    int current=0;
    uint32_t pos=1;
    while(path[pos]){
        char name[VFS_NAME_LEN]; uint32_t n=0;
        while(path[pos] && path[pos]!='/'){
            if(n>=VFS_NAME_LEN-1) return -1;
            name[n++]=path[pos++];
        }
        if(n==0) return -1;
        name[n]=0;
        if((n==1&&name[0]=='.') ||
           (n==2&&name[0]=='.'&&name[1]=='.')) return -1;
        current=g_vfs.FindChild(current,name);
        if(current<0 || !g_vfs.nodes[current].used) return -1;
        if(path[pos]){
            if(g_vfs.nodes[current].type!=VFS_DIR) return -1;
            pos++;
            if(!path[pos]) return -1;
        }
    }
    return current;
}

static int ring3_resolve_file(const char* path){
    int inode=ring3_resolve_path(path);
    return inode>=0 && g_vfs.nodes[inode].type==VFS_FILE?inode:-1;
}

static int ring3_create_file(const char* path){
    if(!path || path[0]!='/' || path[1]==0) return -1;
    int length=0,last_slash=-1;
    while(path[length]){
        if(length>=254) return -1;
        if(path[length]=='/') last_slash=length;
        length++;
    }
    if(last_slash<0 || last_slash==length-1) return -1;
    char parent_path[256],name[VFS_NAME_LEN];
    int parent_len=last_slash==0?1:last_slash;
    for(int i=0;i<parent_len;i++) parent_path[i]=path[i];
    parent_path[parent_len]=0;
    int name_len=length-last_slash-1;
    if(name_len<=0 || name_len>=VFS_NAME_LEN) return -1;
    for(int i=0;i<name_len;i++) name[i]=path[last_slash+1+i];
    name[name_len]=0;
    if((name_len==1&&name[0]=='.') ||
       (name_len==2&&name[0]=='.'&&name[1]=='.')) return -1;
    int parent=ring3_resolve_path(parent_path);
    if(parent<0 || g_vfs.nodes[parent].type!=VFS_DIR ||
       g_vfs.nodes[parent].child_count>=CFS_MAX_CHILDREN ||
       g_vfs.FindChild(parent,name)>=0) return -1;
    return g_vfs.CreateFile(parent,name);
}

static int ring3_create_directory(const char* path){
    if(!path || path[0]!='/' || path[1]==0) return -1;
    int length=0,last_slash=-1;
    while(path[length]){
        if(length>=254) return -1;
        if(path[length]=='/') last_slash=length;
        length++;
    }
    if(last_slash<0 || last_slash==length-1) return -1;
    char parent_path[256],name[VFS_NAME_LEN];
    int parent_len=last_slash==0?1:last_slash;
    for(int i=0;i<parent_len;i++) parent_path[i]=path[i];
    parent_path[parent_len]=0;
    int name_len=length-last_slash-1;
    if(name_len<=0 || name_len>=VFS_NAME_LEN) return -1;
    for(int i=0;i<name_len;i++) name[i]=path[last_slash+1+i];
    name[name_len]=0;
    if((name_len==1&&name[0]=='.') ||
       (name_len==2&&name[0]=='.'&&name[1]=='.')) return -1;
    int parent=ring3_resolve_path(parent_path);
    if(parent<0 || g_vfs.nodes[parent].type!=VFS_DIR ||
       g_vfs.nodes[parent].child_count>=CFS_MAX_CHILDREN ||
       g_vfs.FindChild(parent,name)>=0) return -1;
    return g_vfs.MkDir(parent,name);
}

static int ring3_mkdir_path(const char* path){
    int inode=ring3_create_directory(path);
    if(inode<0) return -1;
    g_ring3_vfs_dirty=true;
    return ring3_flush_vfs()?0:-1;
}

static int ring3_remove_path(const char* path,bool directory){
    int inode=ring3_resolve_path(path);
    if(inode<=0 || g_vfs.nodes[inode].type!=(directory?VFS_DIR:VFS_FILE)) return -1;
    if(directory && g_vfs.nodes[inode].child_count!=0) return -1;
    if(!g_vfs.RemoveNode(inode)) return -1; /* open or mapped files stay protected */
    g_ring3_vfs_dirty=true;
    return ring3_flush_vfs()?0:-1;
}

static int ring3_rename_path(const char* old_path,const char* new_path){
    int inode=ring3_resolve_path(old_path);
    if(inode<=0 || !new_path || new_path[0]!='/' || new_path[1]==0) return -1;
    int length=0,last_slash=-1;
    while(new_path[length]){
        if(length>=254) return -1;
        if(new_path[length]=='/') last_slash=length;
        length++;
    }
    if(last_slash<0 || last_slash==length-1) return -1;
    char parent_path[256],name[VFS_NAME_LEN];
    int parent_len=last_slash==0?1:last_slash;
    for(int i=0;i<parent_len;i++) parent_path[i]=new_path[i];
    parent_path[parent_len]=0;
    int name_len=length-last_slash-1;
    if(name_len<=0 || name_len>=VFS_NAME_LEN) return -1;
    for(int i=0;i<name_len;i++) name[i]=new_path[last_slash+1+i];
    name[name_len]=0;
    int parent=ring3_resolve_path(parent_path);
    if(parent<0 || !g_vfs.RenameNode(inode,parent,name)) return -1;
    g_ring3_vfs_dirty=true;
    return ring3_flush_vfs()?0:-1;
}

static bool user_range_readable(uint64_t address,uint64_t length){
    if(length==0) return true;
    if(address<USER_APP_BASE || address>=USER_APP_LIMIT ||
       length>USER_APP_LIMIT-address) return false;
    uint64_t last=address+length-1;
    for(uint64_t page=address&~(USER_PAGE_SIZE-1);page<=last;page+=USER_PAGE_SIZE){
        uint32_t index=(uint32_t)((page-USER_APP_BASE)/USER_PAGE_SIZE);
        if(index>=USER_APP_PAGE_COUNT || !(ring3_user_perm(index)&USER_PAGE_READ)) return false;
        if(g_user_process_active && !proc_prepare_current_page(index,false)) return false;
    }
    return true;
}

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
    uint64_t rflags;
};
static Ring0Context g_kernel_ctx __asm__("g_kernel_ctx") __attribute__((used)); /* written only by naked asm: keep it */
static uint64_t g_kernel_cr3 __asm__("g_kernel_cr3") __attribute__((used));

extern "C" __attribute__((naked,noreturn)) void ring3_return_to_kernel(){
    __asm__ volatile(
        "movq g_kernel_cr3(%rip), %rax\n"
        "movq %rax, %cr3\n"
        "movw $0x10, %ax\n"
        "movw %ax, %ds\n"
        "movw %ax, %es\n"
        "movw %ax, %fs\n"
        "movw %ax, %gs\n"
        "movq g_kernel_ctx(%rip), %rsp\n"
        "movq g_kernel_ctx+8(%rip), %rbx\n"
        "movq g_kernel_ctx+16(%rip), %rbp\n"
        "movq g_kernel_ctx+24(%rip), %r12\n"
        "movq g_kernel_ctx+32(%rip), %r13\n"
        "movq g_kernel_ctx+40(%rip), %r14\n"
        "movq g_kernel_ctx+48(%rip), %r15\n"
        "movq g_kernel_ctx+64(%rip), %rax\n"
        "pushq %rax\n"
        "popfq\n"
        "cmpb $0, g_kernel_fpu_valid(%rip)\n"
        "je 1f\n"
        "fxrstor64 g_kernel_fpu_state(%rip)\n"
        "1:\n"
        "retq\n"
    );
}

/* Ring 3 kodunun syscall ile istediği şey burada, Ring 0'da işlenir.
 * Bu fonksiyon KERNEL modunda (CPL=0) çalışır. */
static volatile bool     g_ring3_test_done  = false;
static volatile uint64_t g_ring3_last_char  = 0;
static volatile uint64_t g_ring3_last_color = 0;
static volatile bool     g_user_process_faulted = false;

extern "C" int proc_fault_hook(uint64_t vector,uint64_t error,uint64_t rip,uint64_t fault_address); /* kernel/proc.h */
extern "C" int ring3_try_fault_exit(uint64_t vector,uint64_t error,uint64_t rip,uint64_t fault_address){
    if(proc_fault_hook(vector,error,rip,fault_address)) return 1; /* handled demand fault */
    if(!g_user_process_active || !((volatile Ring0Context*)&g_kernel_ctx)->valid) return 0;
    g_user_process_faulted=true;
    (void)ring3_flush_vfs();
    serial_puts(COM1,"user ELF exception vector=");
    serial_hex(COM1,(uint32_t)vector);
    serial_puts(COM1," error=");
    serial_hex(COM1,(uint32_t)error);
    serial_puts(COM1," rip=");
    serial_hex(COM1,(uint32_t)rip);
    serial_puts(COM1,"; terminating user image\n");
    ring3_return_to_kernel();
}

extern "C" uint64_t ring3_syscall_dispatch(uint64_t num, uint64_t arg1, uint64_t arg2, uint64_t arg3){
    switch(num){
        case LIGHTOS_SYS_MKDIR:
        case LIGHTOS_SYS_UNLINK:
        case LIGHTOS_SYS_RMDIR: {
            char path[256];
            if(ring3_copy_path(arg1,path,sizeof(path))<0) return (uint64_t)-1;
            if(num==LIGHTOS_SYS_MKDIR) return (uint64_t)(int64_t)ring3_mkdir_path(path);
            return (uint64_t)(int64_t)ring3_remove_path(path,num==LIGHTOS_SYS_RMDIR);
        }
        case LIGHTOS_SYS_RENAME: {
            char old_path[256],new_path[256];
            if(ring3_copy_path(arg1,old_path,sizeof(old_path))<0 ||
               ring3_copy_path(arg2,new_path,sizeof(new_path))<0) return (uint64_t)-1;
            return (uint64_t)(int64_t)ring3_rename_path(old_path,new_path);
        }
        case SYS_WRITE_CHAR:
            /* Kanıt amaçlı: Ring 3'ten gelen syscall argümanlarını Ring 0
             * tarafında gözlemlenebilir hale getiriyoruz. Gerçek font/
             * DrawString çizimine bağlamak bu dosyayı shell.cpp'ye
             * bağımlı kılardı — o bağ, uygulamaları gerçekten Ring 3'e
             * taşırken kurulacak. */
            g_ring3_last_char  = arg1;
            g_ring3_last_color = arg2;
            return 0;
        case SYS_WRITE: {
            uintptr_t p = (uintptr_t)arg1;
            uint64_t n = arg2;
            if(p < USER_APP_BASE || p >= USER_APP_LIMIT) return (uint64_t)-1;
            if(n > 4096) n = 4096;
            if(!user_range_readable(p,n)) return (uint64_t)-1;
            for(uint64_t i=0;i<n;i++) serial_putc(COM1, ((const char*)p)[i]);
            return n;
        }
        case SYS_OPEN: {
            char path[256];
            if(ring3_copy_path(arg1,path,sizeof(path))<0) return (uint64_t)-1;
            int free_fd=-1;
            for(int fd=0;fd<RING3_FD_COUNT;fd++)
                if(!g_ring3_fds[fd].used){free_fd=fd;break;}
            if(free_fd<0 || (arg2&~0x1FULL)) return (uint64_t)-1;
            int inode=ring3_resolve_file(path);
            uint8_t flags=(uint8_t)arg2;
            if(flags==0) flags=LIGHTOS_OPEN_READ; /* legacy/default read-only */
            if((flags&~(LIGHTOS_OPEN_READ|LIGHTOS_OPEN_WRITE|LIGHTOS_OPEN_CREATE|
                        LIGHTOS_OPEN_TRUNC|LIGHTOS_OPEN_APPEND)) ||
               !(flags&(LIGHTOS_OPEN_READ|LIGHTOS_OPEN_WRITE)) ||
               ((flags&(LIGHTOS_OPEN_TRUNC|LIGHTOS_OPEN_APPEND|LIGHTOS_OPEN_CREATE)) &&
                !(flags&LIGHTOS_OPEN_WRITE))) return (uint64_t)-1;
            if(inode<0 && (flags&LIGHTOS_OPEN_CREATE)){
                inode=ring3_create_file(path);
                if(inode>=0) g_ring3_vfs_dirty=true;
            }
            if(inode<0) return (uint64_t)-1;
            if(g_vfs.nodes[inode].type!=VFS_FILE) return (uint64_t)-1;
            if(flags&LIGHTOS_OPEN_TRUNC){
                if(!g_vfs.WriteFileBytes(inode,(const uint8_t*)"",0)) return (uint64_t)-1;
                g_ring3_vfs_dirty=true;
            }
            if(!g_vfs.OpenInode(inode)) return (uint64_t)-1;
            g_ring3_fds[free_fd].inode=inode;
            g_ring3_fds[free_fd].offset=(flags&LIGHTOS_OPEN_APPEND)?g_vfs.nodes[inode].size:0;
            g_ring3_fds[free_fd].flags=flags;
            g_ring3_fds[free_fd].used=true;
            return (uint64_t)free_fd;
        }
        case SYS_READ: {
            int fd=(int)arg1;
            uint64_t dst=arg2, capacity=arg3;
            if(fd<0||fd>=RING3_FD_COUNT||!g_ring3_fds[fd].used) return (uint64_t)-1;
            if(!(g_ring3_fds[fd].flags&LIGHTOS_OPEN_READ)) return (uint64_t)-1;
            if(capacity>4096) capacity=4096;
            if(!user_range_writable(dst,capacity)) return (uint64_t)-1;
            int inode=g_ring3_fds[fd].inode;
            uint32_t size=g_vfs.nodes[inode].size;
            uint32_t offset=g_ring3_fds[fd].offset;
            if(offset>=size || capacity==0) return 0;
            uint32_t count=size-offset;
            if(count>capacity) count=(uint32_t)capacity;
            const uint8_t* data=(const uint8_t*)g_vfs.GetData(inode);
            for(uint32_t i=0;i<count;i++) ((uint8_t*)(uintptr_t)dst)[i]=data[offset+i];
            g_ring3_fds[fd].offset+=count;
            return count;
        }
        case SYS_FILE_WRITE: {
            int fd=(int)arg1;
            uint64_t src=arg2,count=arg3;
            if(fd<0||fd>=RING3_FD_COUNT||!g_ring3_fds[fd].used ||
               !(g_ring3_fds[fd].flags&LIGHTOS_OPEN_WRITE)) return (uint64_t)-1;
            if(count>4096) count=4096;
            if(!user_range_readable(src,count)) return (uint64_t)-1;
            if(count==0) return 0;
            int inode=g_ring3_fds[fd].inode;
            uint32_t size=g_vfs.nodes[inode].size;
            uint32_t offset=g_ring3_fds[fd].offset;
            if(g_ring3_fds[fd].flags&LIGHTOS_OPEN_APPEND) offset=size;
            if(offset>size || count>CFS_MAX_FILE_SIZE-offset) return (uint64_t)-1;
            const uint8_t* old=(const uint8_t*)g_vfs.GetData(inode);
            for(uint32_t i=0;i<size;i++) g_ring3_file_scratch[i]=old[i];
            for(uint32_t i=0;i<count;i++)
                g_ring3_file_scratch[offset+i]=((const uint8_t*)(uintptr_t)src)[i];
            uint32_t new_size=offset+(uint32_t)count;
            if(new_size<size) new_size=size;
            if(!g_vfs.WriteFileBytes(inode,g_ring3_file_scratch,(int)new_size))
                return (uint64_t)-1;
            g_ring3_fds[fd].offset=offset+(uint32_t)count;
            g_ring3_vfs_dirty=true;
            return count;
        }
        case SYS_SEEK: {
            int fd=(int)arg1;
            if(fd<0||fd>=RING3_FD_COUNT||!g_ring3_fds[fd].used) return (uint64_t)-1;
            int inode=g_ring3_fds[fd].inode;
            int64_t size=(int64_t)g_vfs.nodes[inode].size;
            int64_t base;
            if(arg3==0) base=0;
            else if(arg3==1) base=(int64_t)g_ring3_fds[fd].offset;
            else if(arg3==2) base=size;
            else return (uint64_t)-1;
            int64_t delta=(int64_t)arg2;
            if(delta < -base || delta > size-base) return (uint64_t)-1;
            g_ring3_fds[fd].offset=(uint32_t)(base+delta);
            return g_ring3_fds[fd].offset;
        }
        case SYS_CLOSE: {
            int fd=(int)arg1;
            if(fd<0||fd>=RING3_FD_COUNT||!g_ring3_fds[fd].used) return (uint64_t)-1;
            bool persisted=ring3_flush_vfs();
            g_vfs.CloseInode(g_ring3_fds[fd].inode);
            g_ring3_fds[fd].used=false;
            g_ring3_fds[fd].inode=-1;
            g_ring3_fds[fd].offset=0;
            g_ring3_fds[fd].flags=0;
            return persisted?0:(uint64_t)-1;
        }
        case SYS_EXIT:
            g_ring3_test_done = true;
            (void)ring3_flush_vfs();
            /* iretq ile Ring 3'e dönmek yerine kaydedilmiş kernel
             * context'ine atlıyoruz — Ring 3 kodu bir daha çalışmaz. */
            ring3_return_to_kernel();
            return 0; /* buraya asla ulaşılmaz */
        default:
            return (uint64_t)-1;
    }
    return (uint64_t)-1;
}

/* ── int 0x80 handler (assembly trampoline) ──
 * User ABI: rax=syscall no, rdi/rsi/rdx=arg1/arg2/arg3. C ABI receives
 * (num,arg1,arg2,arg3) in rdi/rsi/rdx/rcx. Scratch registers preserve the
 * arguments while they are rearranged; the syscall result is returned in RAX. */
extern "C" void isr80_stub();
extern "C" void irq0_stub();
extern "C" void proc_trap(void* trap_frame);
/* Unified trap entry for int 0x80 (syscall) and IRQ0 (PIT timer).
 *
 * Both push a synthetic vector number, then share one body that saves every
 * general-purpose register so the frame is a complete, restorable CPU state:
 *
 *     low  r15 r14 r13 r12 r11 r10 r9 r8 rbp rdi rsi rdx rcx rbx rax
 *          vector                                   <- pushed by the stub
 *     high rip cs rflags rsp ss                     <- pushed by the CPU
 *
 * (== struct TrapFrame in kernel/proc.h). The scheduler can therefore copy a
 * frame out, run something else, and later iretq into it: that is what makes
 * preemption and per-process context switching possible. For a same-privilege
 * interrupt the CPU omits rsp/ss; the C side never reads them in that case.
 * proc_trap() may not return (it can switch to the scheduler instead). */
__asm__(
    ".global isr80_stub\n"
    "isr80_stub:\n"
    "   pushq $0x80\n"
    "   jmp trap_common\n"
    ".global irq0_stub\n"
    "irq0_stub:\n"
    "   pushq $0x20\n"
    "   jmp trap_common\n"
    "trap_common:\n"
    "   push %rax\n   push %rbx\n   push %rcx\n   push %rdx\n"
    "   push %rsi\n   push %rdi\n   push %rbp\n"
    "   push %r8\n   push %r9\n   push %r10\n   push %r11\n"
    "   push %r12\n   push %r13\n   push %r14\n   push %r15\n"
    "   cld\n"                 /* user DF must not affect kernel C code */
    "   fxsave64 g_fpu_trap_scratch(%rip)\n" /* before C can change x87/SSE state */
    "   mov %rsp, %rdi\n"      /* arg0 = TrapFrame* */
    "   mov %rsp, %rbx\n"
    "   andq $-16, %rsp\n"     /* System V ABI alignment */
    "   call proc_trap\n"
    "   mov %rbx, %rsp\n"
    "   fxrstor64 g_fpu_trap_scratch(%rip)\n" /* ordinary IRQ/syscall return */
    "   pop %r15\n   pop %r14\n   pop %r13\n   pop %r12\n"
    "   pop %r11\n   pop %r10\n   pop %r9\n   pop %r8\n"
    "   pop %rbp\n   pop %rdi\n   pop %rsi\n   pop %rdx\n"
    "   pop %rcx\n   pop %rbx\n   pop %rax\n"
    "   addq $8, %rsp\n"       /* discard vector */
    "   iretq\n"
);

/* ── Klavye (IRQ1) kesmesi ──
 * ÖNCESİ: klavye tamamen POLLING ile okunuyordu (shell.cpp ana döngüsünde
 * her turda hal_inb(0x64)/hal_inb(0x60)). 8042 PS/2 denetleyicisinin çıkış
 * tamponu TEK BAYTLIKTIR: ana döngü bir turu (ekranı çizmek, ve artık
 * FireLight script'i çalıştırmak gibi işler dahil) bitirip tekrar poll
 * edene kadar yeni bir tuş vuruşu gelirse, ESKİ bayt üzerine YAZILIR ve
 * sessizce KAYBOLUR — "bazen klavye algılamıyor" şikayetinin sebebi budur.
 * ÇÖZÜM: IRQ1'i gerçek bir donanım kesmesiyle işle (tuş vuruşu geldiği ANDA,
 * ana döngü ne yapıyor olursa olsun yakalanır), küçük bir halka tampona
 * (ring buffer) yaz; ana döngü de artık 0x60'ı DOĞRUDAN okumak yerine bu
 * tamponu boşaltır. Fare (IRQ12/aux) bu değişiklikten etkilenmiyor —
 * IRQ12 unmask edilmiyor, polling'e aynen devam ediyor; bu yüzden iki yol
 * arasında çakışma/çifte-okuma riski yok. */
static const int KBD_RINGBUF_SIZE = 256;
static volatile uint8_t g_kbd_ringbuf[KBD_RINGBUF_SIZE];
static volatile uint8_t g_kbd_head = 0;
static volatile uint8_t g_kbd_tail = 0;

/* Tek üretici (ISR), tek tüketici (ana döngü) — kilitlenmeye gerek yok;
 * tek çekirdekli bir sistemde hizalı bayt okuma/yazma zaten atomiktir. */
static inline bool kbd_ringbuf_pop(uint8_t& out){
    if(g_kbd_tail==g_kbd_head) return false;
    out = g_kbd_ringbuf[g_kbd_tail];
    g_kbd_tail = (uint8_t)(g_kbd_tail+1);
    return true;
}

/* Producer entry for non-IRQ sources (USB keyboard in kernel/usb/). The PS/2 IRQ1
 * handler also writes g_kbd_head, so block interrupts while we do. */
static inline void kbd_ringbuf_push(uint8_t sc){
    uint64_t fl; __asm__ volatile("pushfq; popq %0; cli":"=r"(fl)::"memory");
    uint8_t next=(uint8_t)(g_kbd_head+1);
    if(next!=g_kbd_tail){ g_kbd_ringbuf[g_kbd_head]=sc; g_kbd_head=next; }
    if(fl&0x200) __asm__ volatile("sti":::"memory");
}

/* Non-blocking: next raw PS/2 set-1 scan code from the keyboard ring buffer, or -1.
 * Used by the setup/login screens (startup.h) so PS/2 AND USB keyboards both work there. */
extern "C" int su_kbd_pop(){ uint8_t d; return kbd_ringbuf_pop(d)?(int)d:-1; }

extern "C" void irq1_handle(){
    uint8_t sc = hal_inb(0x60);
    uint8_t next = (uint8_t)(g_kbd_head+1);
    if(next != g_kbd_tail){ /* tampon doluysa sessizce düşür (en kötü ihtimalle
                                 256 vuruşluk bir gecikmeden sonra kaybolur,
                                 eskisi gibi NEREDEYSE HER TURDA değil) */
        g_kbd_ringbuf[g_kbd_head] = sc;
        g_kbd_head = next;
    }
    hal_outb(0x20,0x20); /* master PIC'e EOI (End Of Interrupt) */
}

/* isr80_stub (yukarıda) ile BİREBİR AYNI, kanıtlanmış iskelet: scratch
 * register'ları kaydet, yığını 16-byte hizala, C fonksiyonunu çağır, geri
 * yükle, iretq. Donanım bu vektörde hata kodu PUSH ETMEZ (CPU exception'ların
 * bir kısmından farklı olarak), isr80_stub ile aynı çerçeve biçimini kullanmak
 * güvenlidir. */
extern "C" void irq1_stub();
__asm__(
    ".global irq1_stub\n"
    "irq1_stub:\n"
    "   push %rax\n"
    "   push %rdi\n"
    "   push %rsi\n"
    "   push %rdx\n"
    "   push %rcx\n"
    "   push %r8\n"
    "   push %r9\n"
    "   push %r10\n"
    "   push %r11\n"
    "   push %r12\n"
    "   fxsave64 g_fpu_trap_scratch(%rip)\n"
    "   cld\n"
    "   mov %rsp, %r12\n"
    "   andq $-16, %rsp\n"
    "   call irq1_handle\n"
    "   mov %r12, %rsp\n"
    "   fxrstor64 g_fpu_trap_scratch(%rip)\n"
    "   pop %r12\n"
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
    static bool idt_done=false;           /* called early (USB keyboard for setup/login) and by run_ring3_proof */
    if(idt_done) return;
    idt_done=true;
    for(int i=0;i<256;i++) idt_set_gate(i, 0, 0, 0);
    /* Preserve CPU exception routing when Ring 3 installs its syscall IDT.
     * Leaving these entries empty would turn a user fault into a triple fault. */
    for(int i=0;i<32;i++)
        idt_set_gate(i,(uint64_t)(uintptr_t)exception_stub_table[i],0x08,0x8E);
    /* 0x80: syscall gate. DPL=3 (Ring 3'ten çağrılabilsin — DPL=0 olsaydı
     * Ring 3 kodu int 0x80 tetiklediğinde #GP alırdı).
     * type_attr=0xEE = present(1) DPL(11) type(01110=64-bit interrupt gate) */
    idt_set_gate(0x80, (uint64_t)(uintptr_t)isr80_stub, 0x08, 0xEE);
    /* 0x21 = IRQ1 (klavye) PIC remap sonrası vektörü (bkz. kernel/init.c
     * pic_init: master PIC 0x20'den başlayacak şekilde remap edildi, yani
     * IRQ0->0x20, IRQ1->0x21, ...). type_attr=0x8E: present, DPL=0 (yalnızca
     * donanım/çekirdek tetikler, Ring 3'ten int $0x21 çağrılamaz), 64-bit
     * interrupt gate. */
    idt_set_gate(0x21, (uint64_t)(uintptr_t)irq1_stub, 0x08, 0x8E);
    /* 0x20 = IRQ0 (PIT). Preemptive multitasking heartbeat, see kernel/proc.h. */
    idt_set_gate(0x20, (uint64_t)(uintptr_t)irq0_stub, 0x08, 0x8E);
    g_idt_ptr.limit = sizeof(g_idt)-1;
    g_idt_ptr.base  = (uint64_t)(uintptr_t)g_idt;
    __asm__ volatile("lidt %0" :: "m"(g_idt_ptr));

    /* IDT'de gerçek bir handler kurulduktan SONRA IRQ1'i unmask et — ters
     * sırada yapılsaydı (maskeyi handler'dan önce kaldırmak), bu ikisi
     * arasındaki dar aralıkta bir tuşa basılırsa CPU boş/sıfırlanmış bir
     * IDT girişine düşüp #GP/triple-fault verirdi. Yalnızca IRQ1'i açıyoruz
     * (bit1); diğer tüm IRQ'lar (fare/IRQ12 dahil) maskeli kalmaya devam
     * ediyor — mevcut polling tabanlı fare kodu hiç değişmedi. */
    /* PIT channel 0, mode 3 (square wave), 200 Hz: 1193182 / 5966. */
    hal_outb(0x43, 0x36);
    hal_outb(0x40, (uint8_t)(5966 & 0xFF));
    hal_outb(0x40, (uint8_t)(5966 >> 8));
    uint8_t master_mask = hal_inb(0x21);
    hal_outb(0x21, master_mask & ~0x03); /* IRQ0 (timer) + IRQ1 (keyboard) */

    /* En son: global kesmeleri aç. Bu noktadan önce enable edilseydi, henüz
     * IDT/PIC tam kurulmamışken gelecek bir kesme sistemi çökertebilirdi. */
    __asm__ volatile("sti");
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

extern "C" __attribute__((naked,noinline)) void enter_ring3_with(
        void (*user_func)(), uint64_t user_stack, uint64_t user_cr3){
    __asm__ volatile(
        "movq %rsp, g_kernel_ctx(%rip)\n"
        "movq %rbx, g_kernel_ctx+8(%rip)\n"
        "movq %rbp, g_kernel_ctx+16(%rip)\n"
        "movq %r12, g_kernel_ctx+24(%rip)\n"
        "movq %r13, g_kernel_ctx+32(%rip)\n"
        "movq %r14, g_kernel_ctx+40(%rip)\n"
        "movq %r15, g_kernel_ctx+48(%rip)\n"
        "pushfq\n"
        "popq %rax\n"
        "movq %rax, g_kernel_ctx+64(%rip)\n"
        "movq %cr3, %rax\n"
        "movq %rax, g_kernel_cr3(%rip)\n"
        "movb $1, g_kernel_ctx+56(%rip)\n"
        "movq %rdi, %r8\n"   /* user entry */
        "movq %rsi, %r9\n"   /* user stack */
        "movq %rdx, %r10\n"  /* user CR3 */
        "movw $0x23, %ax\n"
        "movw %ax, %ds\n"
        "movw %ax, %es\n"
        "movw %ax, %fs\n"
        "movw %ax, %gs\n"
        "pushq $0x23\n"        /* SS */
        "pushq %r9\n"         /* RSP */
        "pushfq\n"
        "popq %rax\n"
        "orq $0x200, %rax\n"  /* IF=1 */
        "pushq %rax\n"        /* RFLAGS */
        "pushq $0x1b\n"        /* CS */
        "pushq %r8\n"         /* RIP */
        "movq %r10, %rax\n"
        "movq %rax, %cr3\n"
        "iretq\n"
    );
}

extern "C" void enter_ring3(void (*user_func)()){
    uint64_t user_stack=(uint64_t)(uintptr_t)(g_ring3_stack+sizeof(g_ring3_stack));
    uint64_t current_cr3;
    __asm__ volatile("mov %%cr3, %0":"=r"(current_cr3));
    enter_ring3_with(user_func,user_stack,current_cr3);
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

/* The ELF loader, process table, scheduler and boot-module installer now live in
 * kernel/proc.h (included by shell.cpp right after this header). */
#endif
