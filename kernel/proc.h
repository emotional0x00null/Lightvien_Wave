/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_PROC_H
#define LIGHTOS_PROC_H
/*
 * kernel/proc.h — LightOS multitasking core
 * ============================================================================
 * Before this file existed, LightOS ran ONE Ring 3 ELF at a time, synchronously,
 * and every real application was a C++ object linked into the kernel binary.
 * This header turns Ring 3 into a real process model:
 *
 *   - every program is its own ELF file with its OWN address space (own PML4,
 *     own physical frames). Programs cannot see each other's memory.
 *   - the PIT fires IRQ0 at 200 Hz. If that tick lands while a process is in
 *     Ring 3, the process is preempted: its complete CPU state (TrapFrame) is
 *     saved and the kernel main loop (which is also the GUI loop) runs. A
 *     process that spins forever can therefore never freeze the desktop.
 *   - processes talk to the desktop through syscalls: create a window, draw
 *     into a pixel surface they own, wait for keyboard/mouse events.
 *   - apps are FILES. At boot, every app the bootloader hands over is
 *     installed into the CandleFS tree as /Apps/<Name>/<Name>.elf, so the file
 *     explorer shows exactly what is on disk, and an app can be started by
 *     opening its .elf file.
 *
 * Scheduling model (deliberately simple, like early Unix): the kernel itself is
 * not preemptible. The GUI loop calls proc_run_round() once per iteration; that
 * gives every READY process one slice (until the next timer tick, a blocking
 * syscall, or exit). Sleep, event-wait and join rewind the saved RIP onto the
 * `int 0x80` so they can recheck their completion condition after waking.
 * Futex wait instead returns from the syscall when explicitly woken.
 */
#include <stdint.h>
#include "clock.h"

extern "C" void* memcpy(void* dst,const void* src,unsigned long n) noexcept;
extern "C" void* memset(void* dst,int value,unsigned long n) noexcept;

/* Syscall numbers (YIELD..PROC_LIST) live in userland/liblightos/syscall.h, the
 * ABI header shared with Ring 3 programs; ring3.h already includes it. */

enum { EVT_NONE=0, EVT_KEY=1, EVT_MOUSE_DOWN=2, EVT_MOUSE_UP=3, EVT_MOUSE_MOVE=4 };
struct UserEvent { uint32_t type; int32_t a, b, c; };   /* 16 bytes, shared with userland */
struct UserProcInfo { uint32_t pid, state, cpu_ms, mem_kb; char name[32]; }; /* 48 bytes */

/* ── CPU state saved by trap_common in ring3.h (layout must match that stub) ── */
struct TrapFrame {
    uint64_t r15,r14,r13,r12,r11,r10,r9,r8,rbp,rdi,rsi,rdx,rcx,rbx,rax;
    uint64_t vector;
    uint64_t rip,cs,rflags,rsp,ss;
};

enum ProcState { PS_FREE=0, PS_READY=1, PS_RUNNING=2, PS_BLOCKED=3, PS_ZOMBIE=4 };

/* Sparse virtual layout of every process (same VA, demand allocated frames):
 *   USER_APP_BASE .. +16 MiB  ELF image (text/data/bss)
 *   +16 MiB .. +20 MiB       window surface
 *   +20 MiB .. +32 MiB       SYS_BRK heap
 *   +32 MiB ..stack          anonymous SYS_MMAP arena
 *   top 64 KiB                stack; preceding page is a guard              */
static const uint64_t USER_ELF_LIMIT      = USER_APP_BASE+0x01000000ULL;
static const uint32_t USER_ELF_PAGE_COUNT = (uint32_t)((USER_ELF_LIMIT-USER_APP_BASE)/USER_PAGE_SIZE);
static const uint64_t USER_SURF_BASE      = USER_APP_BASE+0x01000000ULL;
static const uint32_t USER_SURF_MAX_PAGES = 1024;                 /* 4 MiB */
static const uint64_t USER_HEAP_BASE      = USER_SURF_BASE+(uint64_t)USER_SURF_MAX_PAGES*USER_PAGE_SIZE;
static const uint64_t USER_MMAP_BASE      = USER_APP_BASE+0x02000000ULL;
static const uint64_t USER_STACK_BASE     = USER_APP_LIMIT-(uint64_t)USER_STACK_PAGES*USER_PAGE_SIZE;
static const uint64_t USER_MMAP_LIMIT     = USER_STACK_BASE-USER_PAGE_SIZE; /* guard page before stack */
static const uint64_t USER_HEAP_LIMIT     = USER_MMAP_BASE;
static const uint32_t PROC_PT_COUNT       = (uint32_t)((USER_APP_LIMIT-USER_APP_BASE)>>21); /* 2 MiB each */
static const uint32_t USER_PDPT_COUNT     = (uint32_t)((USER_APP_LIMIT-USER_APP_BASE+(1ULL<<30)-1)>>30);
static const uint32_t PROC_TABLE_FRAMES   = 7; /* kernel map + PML4 + user PDPT; user tables are sparse */
static const uint32_t SURF_FIRST_PAGE     = (uint32_t)((USER_SURF_BASE-USER_APP_BASE)/USER_PAGE_SIZE);

static const int PROC_MAX = 8;
static const int PROC_EVQ = 64;
static const int USER_THREAD_MAX = 8;
static const int VM_REGION_MAX = 512;
static const uint32_t USER_THREAD_STACK_SIZE = 64u*1024u;
static const uint32_t USER_TLS_MAX_SIZE = 64u*1024u;
static const uint32_t SHM_OBJECT_MAX = 8;
static const uint32_t SHM_HANDLE_MAX = 16;
static const uint32_t SHM_OBJECT_MAX_PAGES = 1024; /* 4 MiB per object */

enum UserThreadState : uint8_t { UTH_UNUSED=0, UTH_READY=1, UTH_RUNNING=2, UTH_BLOCKED=3, UTH_DONE=4 };
struct VmRegion {
    uint32_t first_page,page_count;
    uint8_t perm;
    bool used;
    int32_t file_inode;       /* -1 for anonymous memory */
    uint32_t file_offset,file_length;
    int16_t shm_object;       /* -1 for non-shared mappings */
    uint32_t shm_page_offset;
};
struct SharedMemoryHandle { int16_t object; bool used; };
struct UserThread {
    int      tid;
    uint8_t  state;
    bool     wait_event;
    int      wait_tid;
    uint64_t wait_futex;
    uint64_t deadline_ms;
    bool     deadline_active;
    bool     timed_out;          /* scheduler woke us because the deadline passed */
    uint64_t fs_base;
    uint64_t stack_base;
    uint64_t tls_alloc_base;
    uint64_t tls_alloc_size;
    TrapFrame tf;
    uint8_t  fpu_state[512] __attribute__((aligned(16)));
};

struct Process {
    int      state;
    int      pid;
    char     name[32];
    uint64_t cr3;
    uint64_t tbl[PROC_TABLE_FRAMES];
    uint64_t user_pds[USER_PDPT_COUNT];
    uint64_t user_pts[PROC_PT_COUNT];
    uint64_t frame_meta[PROC_PT_COUNT];
    uint64_t perm_meta[PROC_PT_COUNT];
    VmRegion vm_regions[VM_REGION_MAX];
    Ring3FileHandle fds[RING3_FD_COUNT];
    SharedMemoryHandle shm_handles[SHM_HANDLE_MAX];

    UserEvent evq[PROC_EVQ];
    uint8_t  ev_head, ev_tail;

    uint64_t deadline_ms;       /* wake-up time for SLEEP / EVENT_WAIT timeout */
    bool     deadline_active;

    bool     has_win;           /* process owns a window surface */
    bool     win_new;           /* desktop has not created its window yet */
    bool     dirty;             /* surface was presented since last draw */
    uint32_t win_w, win_h;
    char     win_title[40];
    uint64_t heap_brk;
    uint64_t tls_vaddr;
    uint64_t tls_filesz;
    uint64_t tls_memsz;
    uint64_t tls_align;
    UserThread threads[USER_THREAD_MAX];
    uint8_t  thread_count;
    uint8_t  thread_cursor;
    uint8_t  active_thread;
    int      next_tid;

    bool     faulted;
    uint64_t cpu_ticks;
    uint32_t mapped_pages;
};

static Process  g_procs[PROC_MAX];
static Process* g_current = 0;
static int      g_next_pid = 1;
struct SharedMemoryObject {
    bool used;
    uint16_t handle_refs,mapping_refs;
    uint32_t page_count;
    uint64_t frames[SHM_OBJECT_MAX_PAGES];
};
static SharedMemoryObject g_shm_objects[SHM_OBJECT_MAX];
static volatile uint32_t g_irq_ticks = 0;     /* 200 Hz since idt_init() */
static uint32_t g_slice_start = 0;

static inline uint64_t proc_now_ms(){ return (uint64_t)g_irq_ticks*5ULL; }

static inline uint64_t proc_read_msr(uint32_t msr){
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(msr));
    return ((uint64_t)hi<<32)|lo;
}
static inline void proc_write_msr(uint32_t msr,uint64_t value){
    __asm__ volatile("wrmsr"::"c"(msr),"a"((uint32_t)value),"d"((uint32_t)(value>>32)));
}

static Process* proc_find(int pid){
    if(pid<=0) return 0;
    for(int i=0;i<PROC_MAX;i++)
        if(g_procs[i].state!=PS_FREE && g_procs[i].pid==pid) return &g_procs[i];
    return 0;
}

/* ───────────────────────── address spaces ───────────────────────── */
static const uint64_t PROC_ADDR_MASK = 0x000FFFFFFFFFF000ULL;
static const uint8_t PAGE_META_SHARED_FRAME = 0x40u; /* permission metadata ownership marker */

static uint64_t proc_new_frame(){
    uint64_t f=page_alloc_frame();
    if(!f) return 0;
    uint64_t* q=(uint64_t*)(uintptr_t)f;
    for(int i=0;i<512;i++) q[i]=0;
    return f;
}

static bool proc_ensure_page_meta(Process* p,uint32_t page){
    if(page>=USER_APP_PAGE_COUNT) return false;
    uint32_t chunk=page/512;
    if(!p->frame_meta[chunk]){
        p->frame_meta[chunk]=proc_new_frame();
        if(!p->frame_meta[chunk]) return false;
    }
    if(!p->perm_meta[chunk]){
        p->perm_meta[chunk]=proc_new_frame();
        if(!p->perm_meta[chunk]) return false;
    }
    return true;
}
static uint64_t proc_page_frame(Process* p,uint32_t page){
    if(page>=USER_APP_PAGE_COUNT) return 0;
    uint64_t meta=p->frame_meta[page/512];
    return meta?((uint64_t*)(uintptr_t)meta)[page%512]:0;
}
static uint64_t proc_futex_key(Process* p,uint64_t address){
    if(address<USER_APP_BASE || address>=USER_APP_LIMIT) return 0;
    uint32_t page=(uint32_t)((address-USER_APP_BASE)/USER_PAGE_SIZE);
    uint64_t frame=proc_page_frame(p,page);
    if(!frame) return 0;
    uint64_t pm=p->perm_meta[page/512];
    uint8_t raw=pm?((uint8_t*)(uintptr_t)pm)[page%512]:0;
    if(raw&PAGE_META_SHARED_FRAME)
        return 0x4000000000000000ULL | (frame&PROC_ADDR_MASK) | (address&(USER_PAGE_SIZE-1));
    return 0x8000000000000000ULL |
           (((uint64_t)(uint32_t)p->pid&0x7FFFFFULL)<<40) |
           (address&0x000000FFFFFFFFFFULL);
}
static uint8_t proc_page_perm(Process* p,uint32_t page){
    if(page>=USER_APP_PAGE_COUNT) return 0;
    uint64_t meta=p->perm_meta[page/512];
    uint8_t raw=meta?((uint8_t*)(uintptr_t)meta)[page%512]:0;
    if(raw&0x80u) return raw&0x07u; /* explicit mmap/mprotect override, including NONE */
    uint8_t perm=raw;
    if(perm) return perm;
    for(int i=0;i<VM_REGION_MAX;i++){
        VmRegion* r=&p->vm_regions[i];
        if(r->used && page>=r->first_page && page-r->first_page<r->page_count) return r->perm;
    }
    return 0;
}
static bool proc_set_page_frame(Process* p,uint32_t page,uint64_t frame){
    if(!proc_ensure_page_meta(p,page)) return false;
    ((uint64_t*)(uintptr_t)p->frame_meta[page/512])[page%512]=frame;
    return true;
}
static bool proc_set_page_perm(Process* p,uint32_t page,uint8_t perm){
    if(perm&~0x07u) return false;
    if(!proc_ensure_page_meta(p,page)) return false;
    ((uint8_t*)(uintptr_t)p->perm_meta[page/512])[page%512]=perm;
    return true;
}
static bool proc_set_page_perm_override(Process* p,uint32_t page,uint8_t perm){
    if(perm&~0x07u || !proc_ensure_page_meta(p,page)) return false;
    uint8_t* slot=&((uint8_t*)(uintptr_t)p->perm_meta[page/512])[page%512];
    *slot=(uint8_t)(0x80u|(*slot&PAGE_META_SHARED_FRAME)|perm);
    return true;
}
static VmRegion* proc_shared_region_for_page(Process* p,uint32_t page){
    for(int i=0;i<VM_REGION_MAX;i++){
        VmRegion* r=&p->vm_regions[i];
        if(r->used && r->shm_object>=0 && page>=r->first_page &&
           page-r->first_page<r->page_count) return r;
    }
    return 0;
}
static int proc_region_slot(Process* p){
    for(int i=0;i<VM_REGION_MAX;i++) if(!p->vm_regions[i].used) return i;
    return -1;
}
static int proc_region_containing(Process* p,uint32_t first,uint32_t count){
    uint64_t end=(uint64_t)first+count;
    for(int i=0;i<VM_REGION_MAX;i++){
        VmRegion* r=&p->vm_regions[i];
        if(r->used && first>=r->first_page && end<=(uint64_t)r->first_page+r->page_count) return i;
    }
    return -1;
}
static void proc_shm_maybe_free(int object){
    if(object<0 || object>=SHM_OBJECT_MAX) return;
    SharedMemoryObject* o=&g_shm_objects[object];
    if(!o->used || o->handle_refs || o->mapping_refs) return;
    for(uint32_t i=0;i<o->page_count;i++) if(o->frames[i]) page_free_frame(o->frames[i]);
    memset(o,0,sizeof(*o));
}
static void proc_shm_release_mapping(int object){
    if(object<0 || object>=SHM_OBJECT_MAX) return;
    SharedMemoryObject* o=&g_shm_objects[object];
    if(o->used && o->mapping_refs) o->mapping_refs--;
    proc_shm_maybe_free(object);
}
static void proc_shm_release_handle(Process* p,uint32_t slot){
    if(slot>=SHM_HANDLE_MAX || !p->shm_handles[slot].used) return;
    int object=p->shm_handles[slot].object;
    p->shm_handles[slot].used=false; p->shm_handles[slot].object=-1;
    if(object>=0 && object<SHM_OBJECT_MAX && g_shm_objects[object].used &&
       g_shm_objects[object].handle_refs) g_shm_objects[object].handle_refs--;
    proc_shm_maybe_free(object);
}
static uint8_t proc_current_page_perm(uint32_t page){
    return g_current?proc_page_perm(g_current,page):0;
}
static bool proc_user_string(uint64_t uptr,char* out,uint32_t cap);

static void proc_free_resources(Process* p){
    for(int i=0;i<VM_REGION_MAX;i++){
        VmRegion* r=&p->vm_regions[i];
        if(r->used && r->file_inode>=0) g_vfs.UnpinReadOnlyMapping(r->file_inode);
        if(r->used && r->shm_object>=0) proc_shm_release_mapping(r->shm_object);
        r->used=false;
    }
    for(uint32_t i=0;i<SHM_HANDLE_MAX;i++) proc_shm_release_handle(p,i);
    for(uint32_t c=0;c<PROC_PT_COUNT;c++){
        uint64_t fm=p->frame_meta[c],pm=p->perm_meta[c];
        if(fm){
            uint64_t* frames=(uint64_t*)(uintptr_t)fm;
            uint8_t* perms=pm?(uint8_t*)(uintptr_t)pm:0;
            for(uint32_t i=0;i<512;i++)
                if(frames[i] && (!perms || !(perms[i]&PAGE_META_SHARED_FRAME))) page_free_frame(frames[i]);
            page_free_frame(fm); p->frame_meta[c]=0;
        }
        if(pm){ page_free_frame(pm); p->perm_meta[c]=0; }
        if(p->user_pts[c]){ page_free_frame(p->user_pts[c]); p->user_pts[c]=0; }
    }
    for(uint32_t i=0;i<USER_PDPT_COUNT;i++){
        if(p->user_pds[i]){ page_free_frame(p->user_pds[i]); p->user_pds[i]=0; }
    }
    for(uint32_t i=0;i<PROC_TABLE_FRAMES;i++){
        if(p->tbl[i]) page_free_frame(p->tbl[i]);
        p->tbl[i]=0;
    }
    p->cr3=0; p->has_win=false; p->mapped_pages=0;
}

/* Private page tables. PML4 slot 0 retains the kernel's supervisor identity
 * map; slot 1 contains a separate, sparse user PDPT/PD/PT hierarchy.
 * Keeping user virtual addresses outside the kernel's low 4 GiB identity map
 * means the kernel can safely use any allocated physical frame while a user
 * CR3 is active. User PD/PT pages and per-2 MiB frame/permission metadata are
 * allocated only for ranges actually mapped into the process. */
static bool proc_build_aspace(Process* p){
    for(uint32_t i=0;i<PROC_TABLE_FRAMES;i++){
        p->tbl[i]=proc_new_frame();
        if(!p->tbl[i]){ proc_free_resources(p); return false; }
    }
    uint64_t kcr3; __asm__ volatile("mov %%cr3,%0":"=r"(kcr3));
    const uint64_t* kpml4=(const uint64_t*)(uintptr_t)(kcr3&PROC_ADDR_MASK);
    if(!(kpml4[0]&1)){ proc_free_resources(p); return false; }
    const uint64_t* kpdpt=(const uint64_t*)(uintptr_t)(kpml4[0]&PROC_ADDR_MASK);

    uint64_t* pml4=(uint64_t*)(uintptr_t)p->tbl[0];
    uint64_t* pdpt=(uint64_t*)(uintptr_t)p->tbl[1];
    pml4[0]=p->tbl[1]|0x3ULL; /* supervisor-only kernel map */
    for(int i=0;i<4;i++){
        uint64_t de=kpdpt[i];
        if(!(de&1)) continue;
        const uint64_t* old_pd=(const uint64_t*)(uintptr_t)(de&PROC_ADDR_MASK);
        uint64_t* pd=(uint64_t*)(uintptr_t)p->tbl[2+i];
        for(int j=0;j<512;j++) pd[j]=old_pd[j]&~4ULL;   /* supervisor only */
        pdpt[i]=p->tbl[2+i]|0x3ULL;
    }
    uint64_t* user_pdpt=(uint64_t*)(uintptr_t)p->tbl[6];
    pml4[(USER_APP_BASE>>39)&511]=p->tbl[6]|0x7ULL;
    (void)user_pdpt;
    p->cr3=p->tbl[0];
    return true;
}

static bool proc_map_page(Process* p,uint32_t page,uint8_t perm){
    if(page>=USER_APP_PAGE_COUNT || !proc_page_frame(p,page) || !proc_ensure_page_meta(p,page)) return false;
    uint64_t va=USER_APP_BASE+(uint64_t)page*USER_PAGE_SIZE;
    uint32_t t=(uint32_t)((va>>21)-(USER_APP_BASE>>21));
    uint32_t pdpt_index=t/512,pd_index=t%512,slot=(uint32_t)((va>>12)&511);
    if(pdpt_index>=USER_PDPT_COUNT) return false;
    uint64_t* user_pdpt=(uint64_t*)(uintptr_t)p->tbl[6];
    if(!p->user_pds[pdpt_index]){
        p->user_pds[pdpt_index]=proc_new_frame();
        if(!p->user_pds[pdpt_index]) return false;
        user_pdpt[((USER_APP_BASE>>30)&511)+pdpt_index]=p->user_pds[pdpt_index]|0x7ULL;
    }
    uint64_t* user_pd=(uint64_t*)(uintptr_t)p->user_pds[pdpt_index];
    if(!p->user_pts[t]){
        p->user_pts[t]=proc_new_frame();
        if(!p->user_pts[t]) return false;
        user_pd[pd_index]=p->user_pts[t]|0x7ULL;
    }
    uint64_t e=(proc_page_frame(p,page)&PROC_ADDR_MASK)|0x5ULL;
    if(perm&USER_PAGE_WRITE) e|=2ULL;
    if(!(perm&USER_PAGE_EXEC)) e|=(1ULL<<63);
    uint64_t* pte=&((uint64_t*)(uintptr_t)p->user_pts[t])[slot];
    if(!(*pte&1ULL)) p->mapped_pages++;
    *pte=e;
    if(p==g_current) __asm__ volatile("invlpg (%0)"::"r"(va):"memory");
    return true;
}

static bool proc_materialize_page(Process* p,uint32_t page){
    if(page>=USER_APP_PAGE_COUNT) return false;
    uint8_t perm=proc_page_perm(p,page);
    if(!perm) return false;
    if(proc_page_frame(p,page)){
        uint32_t t=page/512,slot=page%512;
        if(p->user_pts[t] && (((uint64_t*)(uintptr_t)p->user_pts[t])[slot]&1ULL)) return true;
        return proc_map_page(p,page,perm);
    }
    VmRegion* shared=proc_shared_region_for_page(p,page);
    if(shared){
        int object=shared->shm_object;
        if(object<0 || object>=SHM_OBJECT_MAX || !g_shm_objects[object].used) return false;
        uint64_t object_page=(uint64_t)shared->shm_page_offset+(page-shared->first_page);
        SharedMemoryObject* o=&g_shm_objects[object];
        if(object_page>=o->page_count) return false;
        bool new_frame=false;
        if(!o->frames[object_page]){
            o->frames[object_page]=proc_new_frame();
            if(!o->frames[object_page]) return false;
            new_frame=true;
        }
        if(!proc_set_page_frame(p,page,o->frames[object_page])){
            if(new_frame){page_free_frame(o->frames[object_page]);o->frames[object_page]=0;}
            return false;
        }
        if(!proc_set_page_perm_override(p,page,perm)){
            (void)proc_set_page_frame(p,page,0);
            return false;
        }
        ((uint8_t*)(uintptr_t)p->perm_meta[page/512])[page%512]|=PAGE_META_SHARED_FRAME;
        if(!proc_map_page(p,page,perm)){
            (void)proc_set_page_frame(p,page,0);
            ((uint8_t*)(uintptr_t)p->perm_meta[page/512])[page%512]&=(uint8_t)~PAGE_META_SHARED_FRAME;
            return false;
        }
        return true;
    }
    uint64_t frame=proc_new_frame();
    if(!frame) return false;
    if(!proc_set_page_frame(p,page,frame)){ page_free_frame(frame); return false; }
    for(int i=0;i<VM_REGION_MAX;i++){
        VmRegion* r=&p->vm_regions[i];
        if(!r->used || r->file_inode<0 || page<r->first_page || page-r->first_page>=r->page_count) continue;
        uint64_t relative=(uint64_t)(page-r->first_page)*USER_PAGE_SIZE;
        if(relative<r->file_length){
            uint32_t count=(uint32_t)(r->file_length-relative);
            if(count>USER_PAGE_SIZE) count=(uint32_t)USER_PAGE_SIZE;
            if(!g_vfs.ReadInodeBytes(r->file_inode,r->file_offset+(uint32_t)relative,
                                     (uint8_t*)(uintptr_t)frame,count)){
                (void)proc_set_page_frame(p,page,0); page_free_frame(frame); return false;
            }
        }
        break;
    }
    if(!proc_map_page(p,page,perm)){
        (void)proc_set_page_frame(p,page,0); page_free_frame(frame); return false;
    }
    return true;
}
static bool proc_prepare_current_page(uint32_t page,bool write){
    if(!g_current) return false;
    uint8_t perm=proc_page_perm(g_current,page);
    if(!perm || (write && !(perm&USER_PAGE_WRITE))) return false;
    return proc_materialize_page(g_current,page);
}

static bool proc_set_page_protection(Process* p,uint32_t page,uint8_t perm){
    if(!proc_page_frame(p,page)) return true;
    if(perm) return proc_map_page(p,page,perm);
    uint64_t va=USER_APP_BASE+(uint64_t)page*USER_PAGE_SIZE;
    uint32_t t=(uint32_t)((va>>21)-(USER_APP_BASE>>21)),slot=(uint32_t)((va>>12)&511);
    if(t>=PROC_PT_COUNT || !p->user_pts[t]) return true;
    uint64_t* pte=&((uint64_t*)(uintptr_t)p->user_pts[t])[slot];
    if(*pte&1ULL){
        *pte=0;
        if(p->mapped_pages) p->mapped_pages--;
        if(p==g_current) __asm__ volatile("invlpg (%0)"::"r"(va):"memory");
    }
    return true;
}

static void proc_unmap_heap_page(Process* p,uint32_t page){
    if(page>=USER_APP_PAGE_COUNT) return;
    uint64_t pm=p->perm_meta[page/512];
    bool shared=pm && ((((uint8_t*)(uintptr_t)pm)[page%512]&PAGE_META_SHARED_FRAME)!=0);
    if(pm) ((uint8_t*)(uintptr_t)pm)[page%512]=0;
    if(!proc_page_frame(p,page)) return;
    uint64_t va=USER_APP_BASE+(uint64_t)page*USER_PAGE_SIZE;
    uint32_t t=(uint32_t)((va>>21)-(USER_APP_BASE>>21)), slot=(uint32_t)((va>>12)&511);
    bool was_mapped=false;
    if(p->user_pts[t]){
        uint64_t* pte=&((uint64_t*)(uintptr_t)p->user_pts[t])[slot];
        was_mapped=(*pte&1ULL)!=0; *pte=0;
    }
    uint64_t frame=proc_page_frame(p,page);
    (void)proc_set_page_frame(p,page,0);
    if(was_mapped && p->mapped_pages) p->mapped_pages--;
    if(p==g_current){
        __asm__ volatile("invlpg (%0)"::"r"(va):"memory");
    }
    if(!shared) page_free_frame(frame);
}

static bool proc_alloc_user_page(Process* p,uint32_t page,uint8_t perm){
    uint64_t frame=proc_new_frame();
    if(!frame) return false;
    if(!proc_set_page_frame(p,page,frame)) { page_free_frame(frame); return false; }
    if(!proc_set_page_perm(p,page,perm)){
        (void)proc_set_page_frame(p,page,0); page_free_frame(frame); return false;
    }
    if(!proc_map_page(p,page,perm)){ proc_unmap_heap_page(p,page); return false; }
    return true;
}

static uint64_t proc_set_brk(Process* p,uint64_t requested){
    if(!requested) return p->heap_brk;
    if(requested<USER_HEAP_BASE || requested>USER_HEAP_LIMIT) return p->heap_brk;
    uint64_t old_end=(p->heap_brk+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1);
    uint64_t new_end=(requested+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1);
    if(new_end>old_end){
        uint64_t va=old_end;
        for(;va<new_end;va+=USER_PAGE_SIZE){
            uint32_t page=(uint32_t)((va-USER_APP_BASE)/USER_PAGE_SIZE);
            if(page>=USER_APP_PAGE_COUNT || proc_page_frame(p,page) || proc_page_perm(p,page)) break;
            if(!proc_alloc_user_page(p,page,USER_PAGE_READ|USER_PAGE_WRITE)) break;
        }
        if(va<new_end){
            for(uint64_t undo=old_end;undo<va;undo+=USER_PAGE_SIZE){
                uint32_t page=(uint32_t)((undo-USER_APP_BASE)/USER_PAGE_SIZE);
                proc_unmap_heap_page(p,page);
            }
            return p->heap_brk;
        }
    }else if(new_end<old_end){
        for(uint64_t va=new_end;va<old_end;va+=USER_PAGE_SIZE){
            uint32_t page=(uint32_t)((va-USER_APP_BASE)/USER_PAGE_SIZE);
            proc_unmap_heap_page(p,page);
        }
    }
    p->heap_brk=requested;
    return p->heap_brk;
}

/* Reserve private anonymous RW/NX virtual memory. Physical pages are committed
 * on the first user access or when the kernel prepares a syscall buffer. */
static uint64_t proc_mmap(Process* p,uint64_t length){
    if(!length || length>USER_MMAP_LIMIT-USER_MMAP_BASE) return 0;
    if(length>UINT64_MAX-(USER_PAGE_SIZE-1)) return 0;
    uint64_t rounded=(length+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1);
    uint32_t pages=(uint32_t)(rounded/USER_PAGE_SIZE);
    int slot=proc_region_slot(p);
    if(slot<0) return 0;
    for(uint64_t first=USER_MMAP_BASE;first+rounded<=USER_MMAP_LIMIT;first+=USER_PAGE_SIZE){
        uint32_t first_page=(uint32_t)((first-USER_APP_BASE)/USER_PAGE_SIZE);
        bool overlap=false;
        uint64_t end=first+rounded;
        for(int i=0;i<VM_REGION_MAX;i++){
            VmRegion* r=&p->vm_regions[i];
            if(!r->used) continue;
            uint64_t r_start=USER_APP_BASE+(uint64_t)r->first_page*USER_PAGE_SIZE;
            uint64_t r_end=r_start+(uint64_t)r->page_count*USER_PAGE_SIZE;
            if(first<r_end && r_start<end){
                first=r_end-USER_PAGE_SIZE; overlap=true; break;
            }
        }
        if(overlap) continue;
        if((uint64_t)first_page+pages>USER_APP_PAGE_COUNT) return 0;
        p->vm_regions[slot].first_page=first_page;
        p->vm_regions[slot].page_count=pages;
        p->vm_regions[slot].perm=USER_PAGE_READ|USER_PAGE_WRITE;
        p->vm_regions[slot].used=true;
        p->vm_regions[slot].file_inode=-1;
        p->vm_regions[slot].file_offset=0;
        p->vm_regions[slot].file_length=0;
        p->vm_regions[slot].shm_object=-1;
        p->vm_regions[slot].shm_page_offset=0;
        return first;
    }
    return 0;
}

static bool proc_munmap(Process* p,uint64_t address,uint64_t length);
static int proc_shm_create(Process* p,uint64_t length){
    if(!length || length>UINT64_MAX-(USER_PAGE_SIZE-1)) return -1;
    uint64_t rounded=(length+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1);
    uint64_t pages=rounded/USER_PAGE_SIZE;
    if(!pages || pages>SHM_OBJECT_MAX_PAGES) return -1;
    int handle=-1,object=-1;
    for(int i=0;i<SHM_HANDLE_MAX;i++) if(!p->shm_handles[i].used){handle=i;break;}
    for(int i=0;i<SHM_OBJECT_MAX;i++) if(!g_shm_objects[i].used){object=i;break;}
    if(handle<0 || object<0) return -1;
    SharedMemoryObject* o=&g_shm_objects[object];
    memset(o,0,sizeof(*o));
    o->used=true; o->page_count=(uint32_t)pages; o->handle_refs=1;
    p->shm_handles[handle].object=(int16_t)object;
    p->shm_handles[handle].used=true;
    return handle;
}

static bool proc_shm_close(Process* p,uint64_t handle){
    if(handle>=SHM_HANDLE_MAX || !p->shm_handles[handle].used) return false;
    proc_shm_release_handle(p,(uint32_t)handle);
    return true;
}

static uint64_t proc_shm_map(Process* p,uint64_t handle,uint64_t length,uint64_t offset){
    if(handle>=SHM_HANDLE_MAX || !p->shm_handles[handle].used || !length ||
       (offset&(USER_PAGE_SIZE-1)) || length>UINT64_MAX-(USER_PAGE_SIZE-1)) return 0;
    int object=p->shm_handles[handle].object;
    if(object<0 || object>=SHM_OBJECT_MAX || !g_shm_objects[object].used ||
       g_shm_objects[object].mapping_refs==0xFFFFu) return 0;
    uint64_t rounded=(length+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1);
    if(offset>(uint64_t)g_shm_objects[object].page_count*USER_PAGE_SIZE ||
       rounded>(uint64_t)g_shm_objects[object].page_count*USER_PAGE_SIZE-offset) return 0;
    uint64_t base=proc_mmap(p,rounded);
    if(!base) return 0;
    uint32_t first=(uint32_t)((base-USER_APP_BASE)/USER_PAGE_SIZE);
    int region=proc_region_containing(p,first,(uint32_t)(rounded/USER_PAGE_SIZE));
    if(region<0){(void)proc_munmap(p,base,rounded);return 0;}
    VmRegion* r=&p->vm_regions[region];
    r->shm_object=(int16_t)object;
    r->shm_page_offset=(uint32_t)(offset/USER_PAGE_SIZE);
    g_shm_objects[object].mapping_refs++;
    return base;
}

static bool proc_munmap(Process* p,uint64_t address,uint64_t length){
    if(!length || (address&(USER_PAGE_SIZE-1)) || address<USER_MMAP_BASE ||
       address>=USER_MMAP_LIMIT || length>UINT64_MAX-(USER_PAGE_SIZE-1)) return false;
    uint64_t rounded=(length+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1);
    if(rounded>USER_MMAP_LIMIT-address) return false;
    uint32_t first=(uint32_t)((address-USER_APP_BASE)/USER_PAGE_SIZE);
    uint32_t pages=(uint32_t)(rounded/USER_PAGE_SIZE);
    int region=proc_region_containing(p,first,pages);
    if(region<0) return false;
    VmRegion* r=&p->vm_regions[region];
    VmRegion old=*r;
    uint32_t old_first=r->first_page,old_end=old_first+r->page_count,end=first+pages;
    if(first>old_first && end<old_end){
        int split=proc_region_slot(p);
        if(split<0) return false;
        if(old.file_inode>=0 && !g_vfs.PinReadOnlyMapping(old.file_inode)) return false;
        p->vm_regions[split]=old;
        p->vm_regions[split].first_page=end;
        p->vm_regions[split].page_count=old_end-end;
        if(old.shm_object>=0){
            p->vm_regions[split].shm_page_offset+=end-old_first;
            g_shm_objects[old.shm_object].mapping_refs++;
        }
        if(old.file_inode>=0){
            uint32_t delta=(end-old_first)*(uint32_t)USER_PAGE_SIZE;
            p->vm_regions[split].file_offset+=delta;
            p->vm_regions[split].file_length=old.file_length>delta?old.file_length-delta:0;
            uint32_t left=(first-old_first)*(uint32_t)USER_PAGE_SIZE;
            if(r->file_length>left) r->file_length=left;
        }
        r->page_count=first-old_first;
    }else if(first==old_first && end<old_end){
        r->first_page=end; r->page_count=old_end-end;
        if(r->shm_object>=0) r->shm_page_offset+=pages;
        if(r->file_inode>=0){
            uint32_t delta=pages*(uint32_t)USER_PAGE_SIZE;
            r->file_offset+=delta;
            r->file_length=r->file_length>delta?r->file_length-delta:0;
        }
    }else if(first>old_first && end==old_end){
        r->page_count=first-old_first;
        if(r->file_inode>=0){
            uint32_t keep=(first-old_first)*(uint32_t)USER_PAGE_SIZE;
            if(r->file_length>keep) r->file_length=keep;
        }
    }else{
        r->used=false; r->page_count=0;
        if(r->file_inode>=0) g_vfs.UnpinReadOnlyMapping(r->file_inode);
        if(r->shm_object>=0) proc_shm_release_mapping(r->shm_object);
    }
    for(uint32_t i=0;i<pages;i++) proc_unmap_heap_page(p,first+i);
    return true;
}

static bool proc_mprotect(Process* p,uint64_t address,uint64_t length,uint8_t perm){
    if(!length || (address&(USER_PAGE_SIZE-1)) || address<USER_MMAP_BASE ||
       address>=USER_MMAP_LIMIT || length>UINT64_MAX-(USER_PAGE_SIZE-1) ||
       (perm&~0x07u) || ((perm&USER_PAGE_WRITE)&&(perm&USER_PAGE_EXEC)) ||
       ((perm&(USER_PAGE_WRITE|USER_PAGE_EXEC))&&!(perm&USER_PAGE_READ))) return false;
    uint64_t rounded=(length+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1);
    if(rounded>USER_MMAP_LIMIT-address) return false;
    uint32_t first=(uint32_t)((address-USER_APP_BASE)/USER_PAGE_SIZE);
    uint32_t pages=(uint32_t)(rounded/USER_PAGE_SIZE);
    int region=proc_region_containing(p,first,pages);
    if(region<0 || p->vm_regions[region].file_inode>=0) return false;
    for(uint32_t i=0;i<pages;i++)
        if(!proc_ensure_page_meta(p,first+i)) return false;
    for(uint32_t i=0;i<pages;i++){
        uint32_t page=first+i;
        if(!proc_set_page_perm_override(p,page,perm)) return false;
        if(!proc_set_page_protection(p,page,perm)) return false;
    }
    return true;
}

static uint64_t proc_mmap_file(Process* p,uint64_t fd,uint64_t length,uint64_t offset,uint8_t perm){
    if(!length || (offset&(USER_PAGE_SIZE-1)) || offset>UINT32_MAX) return 0;
    if(fd>=RING3_FD_COUNT || !p->fds[fd].used ||
       !(p->fds[fd].flags&LIGHTOS_OPEN_READ)) return 0;
    int inode=p->fds[fd].inode;
    if(inode<0 || inode>=CFS_MAX_INODES || !g_vfs.nodes[inode].used ||
       offset>g_vfs.nodes[inode].size ||
       length>(uint64_t)g_vfs.nodes[inode].size-offset) return 0;
    uint64_t base=proc_mmap(p,length);
    if(!base) return 0;
    int region=proc_region_containing(p,(uint32_t)((base-USER_APP_BASE)/USER_PAGE_SIZE),
        (uint32_t)(((length+USER_PAGE_SIZE-1)&~(USER_PAGE_SIZE-1))/USER_PAGE_SIZE));
    if(region<0 || !g_vfs.PinReadOnlyMapping(inode)){
        (void)proc_munmap(p,base,length);
        return 0;
    }
    VmRegion* r=&p->vm_regions[region];
    r->perm=perm;
    r->file_inode=inode;
    r->file_offset=(uint32_t)offset;
    r->file_length=(uint32_t)length;
    return base;
}

static bool proc_tls_sizes(Process* p,uint64_t* rounded,uint64_t* allocation){
    *rounded=0; *allocation=0;
    if(!p->tls_memsz) return true;
    uint64_t align=p->tls_align?p->tls_align:1;
    if(p->tls_memsz>USER_TLS_MAX_SIZE || align>USER_PAGE_SIZE || (align&(align-1))) return false;
    if(p->tls_memsz>UINT64_MAX-(align-1)) return false;
    *rounded=(p->tls_memsz+align-1)&~(align-1);
    if(*rounded>UINT64_MAX-USER_PAGE_SIZE) return false;
    *allocation=*rounded+USER_PAGE_SIZE; /* FS base stays inside a mapped page */
    return true;
}

static bool proc_copy_user_bytes(Process* p,uint64_t dst,uint64_t src,uint64_t length){
    while(length){
        if(dst<USER_APP_BASE || src<USER_APP_BASE ||
           dst>=USER_APP_LIMIT || src>=USER_APP_LIMIT) return false;
        uint32_t di=(uint32_t)((dst-USER_APP_BASE)/USER_PAGE_SIZE);
        uint32_t si=(uint32_t)((src-USER_APP_BASE)/USER_PAGE_SIZE);
        if(di>=USER_APP_PAGE_COUNT || si>=USER_APP_PAGE_COUNT) return false;
        uint64_t src_frame=proc_page_frame(p,si);
        if(!src_frame) return false;
        uint64_t dst_frame=proc_page_frame(p,di);
        if(!dst_frame){
            if(!proc_materialize_page(p,di)) return false;
            dst_frame=proc_page_frame(p,di);
        }
        if(!dst_frame) return false;
        uint64_t doff=dst&(USER_PAGE_SIZE-1), soff=src&(USER_PAGE_SIZE-1);
        uint64_t chunk=USER_PAGE_SIZE-doff;
        if(chunk>USER_PAGE_SIZE-soff) chunk=USER_PAGE_SIZE-soff;
        if(chunk>length) chunk=length;
        memcpy((uint8_t*)(uintptr_t)dst_frame+doff,
               (const uint8_t*)(uintptr_t)src_frame+soff,(unsigned long)chunk);
        dst+=chunk; src+=chunk; length-=chunk;
    }
    return true;
}

static bool proc_setup_thread_tls(Process* p,UserThread* thread){
    uint64_t rounded,allocation;
    if(!proc_tls_sizes(p,&rounded,&allocation)) return false;
    if(!allocation){ thread->fs_base=0; return true; }
    uint64_t base=proc_mmap(p,allocation);
    if(!base) return false;
    if(p->tls_filesz && !proc_copy_user_bytes(p,base+rounded-p->tls_memsz,p->tls_vaddr,p->tls_filesz)){
        (void)proc_munmap(p,base,allocation); return false;
    }
    thread->tls_alloc_base=base;
    thread->tls_alloc_size=allocation;
    thread->fs_base=base+rounded;
    return true;
}

static bool proc_elf_vaddr_to_file(const UserElf64ProgramHeader* ph,uint16_t phnum,
                                  uint64_t address,uint64_t length,uint32_t image_size,
                                  uint64_t* file_offset){
    for(uint16_t i=0;i<phnum;i++){
        if(ph[i].type!=1 || address<ph[i].vaddr) continue;
        uint64_t delta=address-ph[i].vaddr;
        if(delta>ph[i].filesz || length>ph[i].filesz-delta ||
           ph[i].offset>image_size || delta>image_size-ph[i].offset ||
           length>image_size-ph[i].offset-delta) continue;
        *file_offset=ph[i].offset+delta;
        return true;
    }
    return false;
}

static bool proc_elf_reloc_target(Process* p,const UserElf64ProgramHeader* ph,
                                  uint16_t phnum,uint64_t raw_target,uint64_t bias,
                                  uint64_t* actual_target){
    if(raw_target&7u || raw_target>UINT64_MAX-bias) return false;
    for(uint16_t i=0;i<phnum;i++){
        if(ph[i].type!=1 || !(ph[i].flags&2) || raw_target<ph[i].vaddr) continue;
        uint64_t delta=raw_target-ph[i].vaddr;
        if(delta>ph[i].memsz || sizeof(uint64_t)>ph[i].memsz-delta) continue;
        uint64_t va=raw_target+bias;
        if(va<USER_APP_BASE || va>=USER_ELF_LIMIT || sizeof(uint64_t)>USER_ELF_LIMIT-va)
            return false;
        uint32_t page=(uint32_t)((va-USER_APP_BASE)/USER_PAGE_SIZE);
        if(!proc_page_frame(p,page)) return false;
        *actual_target=va;
        return true;
    }
    return false;
}

static bool proc_elf_read_u64(Process* p,uint64_t address,uint64_t* value){
    uint32_t page=(uint32_t)((address-USER_APP_BASE)/USER_PAGE_SIZE);
    uint64_t frame=proc_page_frame(p,page);
    if(!frame || (address&(USER_PAGE_SIZE-1))>USER_PAGE_SIZE-sizeof(uint64_t)) return false;
    memcpy(value,(const void*)(uintptr_t)(frame+(address&(USER_PAGE_SIZE-1))),sizeof(*value));
    return true;
}
static bool proc_elf_write_u64(Process* p,uint64_t address,uint64_t value){
    uint32_t page=(uint32_t)((address-USER_APP_BASE)/USER_PAGE_SIZE);
    uint64_t frame=proc_page_frame(p,page);
    if(!frame || (address&(USER_PAGE_SIZE-1))>USER_PAGE_SIZE-sizeof(uint64_t)) return false;
    memcpy((void*)(uintptr_t)(frame+(address&(USER_PAGE_SIZE-1))),&value,sizeof(value));
    return true;
}

static bool proc_apply_elf_relative_rela(Process* p,const uint8_t* image,
        uint32_t image_size,const UserElf64Header* eh,const UserElf64ProgramHeader* ph,
        uint64_t bias){
    const UserElf64ProgramHeader* dynamic=0;
    for(uint16_t i=0;i<eh->phnum;i++) if(ph[i].type==2){
        if(dynamic || ph[i].filesz>ph[i].memsz || ph[i].filesz%16 ||
           ph[i].offset>image_size || ph[i].filesz>image_size-ph[i].offset) return false;
        dynamic=&ph[i];
    }
    if(!dynamic) return true;
    uint64_t dyn_file_off=0;
    if(!proc_elf_vaddr_to_file(ph,eh->phnum,dynamic->vaddr,dynamic->filesz,
                              image_size,&dyn_file_off) || dyn_file_off!=dynamic->offset)
        return false;
    struct ProcDyn { int64_t tag; uint64_t value; };
    const ProcDyn* entries=(const ProcDyn*)(image+dynamic->offset);
    uint64_t rela_va=0,rela_size=0,rela_ent=0,relr_va=0,relr_size=0,relr_ent=0;
    bool have_rela=false,have_rela_size=false,have_rela_ent=false,terminated=false;
    bool have_relr=false,have_relr_size=false,have_relr_ent=false;
    for(uint64_t i=0;i<dynamic->filesz/sizeof(ProcDyn);i++){
        int64_t tag=entries[i].tag; uint64_t value=entries[i].value;
        if(tag==0){ terminated=true; break; }
        switch(tag){
        case 1:  /* DT_NEEDED: unresolved external dependency */
        case 22: /* DT_TEXTREL */
            return false;
        case 2:  /* DT_PLTRELSZ */
        case 17: /* DT_REL */
        case 18: /* DT_RELSZ */
        case 23: /* DT_JMPREL */
        case 35: if(have_relr_size) return false; have_relr_size=true; relr_size=value; break;
        case 36: if(have_relr) return false; have_relr=true; relr_va=value; break;
        case 37: if(have_relr_ent) return false; have_relr_ent=true; relr_ent=value; break;
        case 7: if(have_rela) return false; have_rela=true; rela_va=value; break;
        case 8: if(have_rela_size) return false; have_rela_size=true; rela_size=value; break;
        case 9: if(have_rela_ent) return false; have_rela_ent=true; rela_ent=value; break;
        }
    }
    if(!terminated) return false;
    if((have_rela||have_rela_size||have_rela_ent) &&
       (!have_rela||!have_rela_size||!have_rela_ent||rela_ent!=24)) return false;
    if((have_relr||have_relr_size||have_relr_ent) &&
       (!have_relr||!have_relr_size||!have_relr_ent||relr_ent!=8)) return false;
    if(rela_size){
    uint64_t file_off=0;
    if(!have_rela || !have_rela_ent || rela_ent!=24 || rela_size%24 ||
       !proc_elf_vaddr_to_file(ph,eh->phnum,rela_va,rela_size,image_size,&file_off)) return false;
    struct ProcRela { uint64_t offset,info; int64_t addend; };
    const ProcRela* relas=(const ProcRela*)(image+file_off);
    uint64_t count=rela_size/sizeof(ProcRela);
    for(uint64_t i=0;i<count;i++){
        uint32_t type=(uint32_t)relas[i].info;
        uint32_t symbol=(uint32_t)(relas[i].info>>32);
        uint64_t target=0;
        if(type!=8 || symbol!=0 || relas[i].addend<0 ||
           (uint64_t)relas[i].addend>UINT64_MAX-bias ||
           !proc_elf_reloc_target(p,ph,eh->phnum,relas[i].offset,bias,&target)) return false;
        uint64_t value=bias+(uint64_t)relas[i].addend;
        if(relas[i].addend && (value<USER_APP_BASE || value>=USER_ELF_LIMIT)) return false;
        if(!proc_elf_write_u64(p,target,value)) return false;
    }
    }
    if(!relr_size) return !have_relr_ent || relr_ent==8;
    uint64_t relr_file_off=0;
    if(!have_relr || !have_relr_ent || relr_ent!=8 || relr_size%8 ||
       !proc_elf_vaddr_to_file(ph,eh->phnum,relr_va,relr_size,image_size,&relr_file_off)) return false;
    const uint64_t* relr=(const uint64_t*)(image+relr_file_off);
    uint64_t cursor=0;
    for(uint64_t i=0;i<relr_size/8;i++){
        uint64_t entry=relr[i];
        if((entry&1u)==0){
            uint64_t target=0,value=0;
            if(entry>UINT64_MAX-bias ||
               !proc_elf_reloc_target(p,ph,eh->phnum,entry,bias,&target) ||
               !proc_elf_read_u64(p,target,&value) || value>UINT64_MAX-bias) return false;
            value+=bias;
            if((value && (value<USER_APP_BASE || value>=USER_ELF_LIMIT)) ||
               !proc_elf_write_u64(p,target,value) || entry>UINT64_MAX-8) return false;
            cursor=entry+8;
        }else{
            uint64_t bitmap=entry>>1;
            for(uint32_t bit=0;bit<63;bit++) if(bitmap&(1ULL<<bit)){
                uint64_t delta=(uint64_t)bit*8;
                if(cursor>UINT64_MAX-delta) return false;
                uint64_t raw=cursor+delta,target=0,value=0;
                if(!proc_elf_reloc_target(p,ph,eh->phnum,raw,bias,&target) ||
                   !proc_elf_read_u64(p,target,&value) || value>UINT64_MAX-bias) return false;
                value+=bias;
                if((value && (value<USER_APP_BASE || value>=USER_ELF_LIMIT)) ||
                   !proc_elf_write_u64(p,target,value)) return false;
            }
            if(cursor>UINT64_MAX-63*8ULL) return false;
            cursor+=63*8ULL;
        }
    }
    return true;
}

/* Validates an ELF64 image fully before touching anything, then loads it. */
static bool proc_load_elf(Process* p,const uint8_t* image,uint32_t image_size){
    if(!image || image_size < sizeof(UserElf64Header)) return false;
    const UserElf64Header* eh=(const UserElf64Header*)image;
    if(eh->ident[0]!=0x7F || eh->ident[1]!='E' || eh->ident[2]!='L' || eh->ident[3]!='F' ||
       eh->ident[4]!=2 || eh->ident[5]!=1 || eh->ident[6]!=1 ||
       (eh->type!=2 && eh->type!=3) || eh->machine!=62 || eh->version!=1 ||
       eh->ehsize!=sizeof(UserElf64Header) ||
       eh->phentsize!=sizeof(UserElf64ProgramHeader) || eh->phnum==0) return false;
    uint64_t load_bias=eh->type==3?USER_APP_BASE:0;
    if(eh->phoff > image_size || (uint64_t)eh->phnum*eh->phentsize > image_size-eh->phoff) return false;
    const UserElf64ProgramHeader* ph=(const UserElf64ProgramHeader*)(image+eh->phoff);

    const UserElf64ProgramHeader* tls=0;
    for(uint16_t i=0;i<eh->phnum;i++){
        if(ph[i].type==3) return false; /* PT_INTERP: interpreter loader is not implemented */
        if(ph[i].type!=7) continue; /* PT_TLS */
        if(tls) return false; /* static executable currently supports one TLS module */
        tls=&ph[i];
        if(tls->filesz>tls->memsz) return false;
        if(!tls->memsz){ if(tls->filesz) return false; continue; }
        uint64_t align=tls->align?tls->align:1;
        if(tls->vaddr>UINT64_MAX-load_bias) return false;
        if(align>1 && (load_bias&(align-1))) return false;
        uint64_t tls_va=tls->vaddr+load_bias;
        if(tls->offset>image_size ||
           tls->filesz>image_size-tls->offset ||
           tls_va<USER_APP_BASE || tls_va>=USER_ELF_LIMIT ||
           tls->memsz>USER_ELF_LIMIT-tls_va ||
           tls->memsz>USER_TLS_MAX_SIZE || align>USER_PAGE_SIZE ||
           (align&(align-1)) || (tls->vaddr&(align-1))!=(tls->offset&(align-1)))
            return false;
    }

    bool entry_loaded=false, have_load=false;
    for(uint16_t i=0;i<eh->phnum;i++){
        if(ph[i].type!=1) continue;
        const UserElf64ProgramHeader& s=ph[i];
        if(s.memsz==0) continue;                       /* empty segment (e.g. no .data): nothing to map */
        if(s.filesz>s.memsz || s.offset>image_size || s.filesz>image_size-s.offset ||
           s.vaddr>UINT64_MAX-load_bias) return false;
        uint64_t s_va=s.vaddr+load_bias;
        if(s_va<USER_APP_BASE || s_va>=USER_ELF_LIMIT ||
           s.memsz>USER_ELF_LIMIT-s_va) return false;
        if(s.align>1 && ((s.align&(s.align-1))!=0 ||
           (s.vaddr&(s.align-1))!=(s.offset&(s.align-1)) ||
           (load_bias&(s.align-1)))) return false;
        if(s.memsz==0) continue;
        if(!(s.flags&4) || (s.flags&~7u) || ((s.flags&1)&&(s.flags&2))) return false;
        uint64_t s_end=s.vaddr+s.memsz;
        for(uint16_t j=0;j<i;j++){
            if(ph[j].type!=1 || ph[j].memsz==0) continue;
            uint64_t q_end=ph[j].vaddr+ph[j].memsz;
            if(s.vaddr<q_end && ph[j].vaddr<s_end) return false;
        }
        have_load=true;
        if((s.flags&1) && eh->entry>=s.vaddr && eh->entry<s_end) entry_loaded=true;
        uint64_t runtime_end=s_va+s.memsz;
        for(uint64_t pg=s_va&~(USER_PAGE_SIZE-1); pg<=((runtime_end-1)&~(USER_PAGE_SIZE-1)); pg+=USER_PAGE_SIZE){
            uint32_t idx=(uint32_t)((pg-USER_APP_BASE)/USER_PAGE_SIZE);
            uint8_t perm=USER_PAGE_READ;
            if(s.flags&1) perm|=USER_PAGE_EXEC;
            if(s.flags&2) perm|=USER_PAGE_WRITE;
            uint8_t comb=(uint8_t)(proc_page_perm(p,idx)|perm);
            if((comb&USER_PAGE_WRITE)&&(comb&USER_PAGE_EXEC)) return false;
            if(!proc_set_page_perm(p,idx,comb)) return false;
        }
    }
    if(!have_load || !entry_loaded) return false;
    if(tls && tls->memsz){
        bool contained=false;
        for(uint16_t i=0;i<eh->phnum;i++){
            if(ph[i].type!=1 || !ph[i].memsz) continue;
            uint64_t load_file_end=ph[i].offset+ph[i].filesz;
            uint64_t tls_file_end=tls->offset+tls->filesz;
            uint64_t load_mem_end=ph[i].vaddr+ph[i].memsz;
            uint64_t tls_mem_end=tls->vaddr+tls->memsz;
            if(tls->offset>=ph[i].offset && tls_file_end<=load_file_end &&
               tls->vaddr>=ph[i].vaddr && tls_mem_end<=load_mem_end &&
               tls->offset-ph[i].offset==tls->vaddr-ph[i].vaddr){
                contained=true; break;
            }
        }
        if(!contained) return false;
        p->tls_vaddr=tls->vaddr+load_bias; p->tls_filesz=tls->filesz;
        p->tls_memsz=tls->memsz; p->tls_align=tls->align?tls->align:1;
    }

    uint32_t stack_first=USER_APP_PAGE_COUNT-USER_STACK_PAGES;
    for(uint32_t i=stack_first;i<USER_APP_PAGE_COUNT;i++)
        if(!proc_set_page_perm(p,i,USER_PAGE_READ|USER_PAGE_WRITE)) return false;

    if(!proc_build_aspace(p)) return false;
    for(uint32_t i=0;i<USER_ELF_PAGE_COUNT;i++){
        uint8_t perm=proc_page_perm(p,i);
        if(perm && !proc_alloc_user_page(p,i,perm)){ proc_free_resources(p); return false; }
    }
    for(uint32_t i=stack_first;i<USER_APP_PAGE_COUNT;i++)
        if(!proc_alloc_user_page(p,i,USER_PAGE_READ|USER_PAGE_WRITE)){ proc_free_resources(p); return false; }
    for(uint16_t i=0;i<eh->phnum;i++){
        if(ph[i].type!=1 || ph[i].memsz==0) continue;
        const uint8_t* src=image+ph[i].offset;
        for(uint64_t j=0;j<ph[i].filesz;j++){
            uint64_t va=ph[i].vaddr+load_bias+j;
            uint32_t page=(uint32_t)((va-USER_APP_BASE)/USER_PAGE_SIZE);
            uint64_t frame=proc_page_frame(p,page);
            if(!frame){ proc_free_resources(p); return false; }
            ((uint8_t*)(uintptr_t)frame)[va&(USER_PAGE_SIZE-1)]=src[j];
        }
    }

    if(!proc_apply_elf_relative_rela(p,image,image_size,eh,ph,load_bias)){
        proc_free_resources(p); return false;
    }

    UserThread& main=p->threads[0];
    if(eh->entry>UINT64_MAX-load_bias){ proc_free_resources(p); return false; }
    main.tf.rip=eh->entry+load_bias; main.tf.cs=0x1B; main.tf.ss=0x23;
    main.tf.rflags=0x202;                       /* IF=1 so the PIT can preempt */
    main.tf.rsp=USER_APP_LIMIT-8;               /* zero return slot, ABI-aligned */
    main.tid=1; main.state=UTH_READY;
    p->thread_count=1; p->thread_cursor=0; p->active_thread=0; p->next_tid=2;
    p->heap_brk=USER_HEAP_BASE;
    /* FXSAVE image with architectural x87/MXCSR reset values. */
    memset(main.fpu_state,0,sizeof(main.fpu_state));
    main.fpu_state[0]=0x7F; main.fpu_state[1]=0x03; /* x87 control word = 0x037f */
    main.fpu_state[24]=0x80; main.fpu_state[25]=0x1F; /* MXCSR = 0x1f80 */
    if(!proc_setup_thread_tls(p,&main)){ proc_free_resources(p); return false; }
    return true;
}

static bool proc_copy_to_address_space(Process* p,uint64_t address,const void* source,uint64_t length){
    if(address<USER_APP_BASE || address>=USER_APP_LIMIT || length>USER_APP_LIMIT-address)
        return false;
    const uint8_t* src=(const uint8_t*)source;
    uint64_t copied=0;
    while(copied<length){
        uint64_t va=address+copied;
        uint32_t page=(uint32_t)((va-USER_APP_BASE)/USER_PAGE_SIZE);
        uint64_t frame=proc_page_frame(p,page);
        if(!frame) return false;
        uint32_t offset=(uint32_t)(va&(USER_PAGE_SIZE-1));
        uint64_t part=USER_PAGE_SIZE-offset;
        if(part>length-copied) part=length-copied;
        uint8_t* dst=(uint8_t*)(uintptr_t)(frame+offset);
        for(uint64_t i=0;i<part;i++) dst[i]=src[copied+i];
        copied+=part;
    }
    return true;
}

static bool proc_has_rdrand(){
    uint32_t a=1,b=0,c=0,d=0;
    __asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    (void)b; (void)d;
    return (c&(1u<<30))!=0;
}
static bool proc_rdrand64(uint64_t* value){
    for(int attempt=0;attempt<10;attempt++){
        unsigned char ok=0;
        uint64_t sample=0;
        __asm__ volatile("rdrand %0; setc %1":"=&r"(sample),"=qm"(ok));
        if(ok){ *value=sample; return true; }
    }
    return false;
}

static bool proc_setup_initial_stack(Process* p,const UserElf64Header* eh,
                                    const char* const argv[],uint32_t argc,
                                    const char* const envp[],uint32_t envc,
                                    uint64_t load_bias){
    if(!eh || argc>8 || envc>8) return false;
    UserThread* main=&p->threads[0];
    uint64_t sp=USER_APP_LIMIT-16;
    uint64_t argp[8]={0},envptr[8]={0};
    uint32_t arglen[8],envlen[8];
    uint8_t random_bytes[16];
    uint64_t random_va=0,random_words[2];
    bool have_random=proc_has_rdrand() && proc_rdrand64(&random_words[0]) &&
                     proc_rdrand64(&random_words[1]);
    if(have_random){
        memcpy(random_bytes,random_words,sizeof(random_bytes));
    }
    for(uint32_t i=0;i<argc;i++){
        if(!argv || !argv[i]) return false;
        uint32_t n=0;
        while(n<256 && argv[i][n]) n++;
        if(n==256) return false;
        arglen[i]=n+1;
    }
    for(uint32_t i=0;i<envc;i++){
        if(!envp || !envp[i]) return false;
        uint32_t n=0;
        while(n<256 && envp[i][n]) n++;
        if(n==256) return false;
        envlen[i]=n+1;
    }
    for(uint32_t i=argc;i>0;i--){
        uint32_t k=i-1;
        if(sp<USER_APP_BASE+arglen[k]) return false;
        sp-=arglen[k];
        argp[k]=sp;
        if(!proc_copy_to_address_space(p,sp,argv[k],arglen[k])) return false;
    }
    for(uint32_t i=envc;i>0;i--){
        uint32_t k=i-1;
        if(sp<USER_APP_BASE+envlen[k]) return false;
        sp-=envlen[k];
        envptr[k]=sp;
        if(!proc_copy_to_address_space(p,sp,envp[k],envlen[k])) return false;
    }
    if(have_random){
        sp=(sp-sizeof(random_bytes))&~0xFULL;
        random_va=sp;
        if(!proc_copy_to_address_space(p,sp,random_bytes,sizeof(random_bytes))) return false;
    }

    /* Calculate the program-header virtual address for ELF runtimes. */
    uint64_t phdr_va=0;
    uint64_t phdr_size=(uint64_t)eh->phnum*eh->phentsize;
    const UserElf64ProgramHeader* ph=(const UserElf64ProgramHeader*)
        ((const uint8_t*)eh+eh->phoff);
    for(uint16_t i=0;i<eh->phnum;i++){
        if(ph[i].type!=1 || eh->phoff<ph[i].offset ||
           eh->phoff-ph[i].offset>ph[i].filesz ||
           phdr_size>ph[i].filesz-(eh->phoff-ph[i].offset)) continue;
        uint64_t raw_phdr=ph[i].vaddr+(eh->phoff-ph[i].offset);
        if(raw_phdr>UINT64_MAX-load_bias) continue;
        phdr_va=raw_phdr+load_bias;
        break;
    }
    bool have_phdr=phdr_va>=USER_APP_BASE && phdr_va<USER_ELF_LIMIT &&
                   phdr_size<=USER_ELF_LIMIT-phdr_va;
    if(have_phdr){
        uint64_t end=phdr_va+phdr_size;
        for(uint64_t va=phdr_va&~(USER_PAGE_SIZE-1);va<end;va+=USER_PAGE_SIZE){
            uint32_t page=(uint32_t)((va-USER_APP_BASE)/USER_PAGE_SIZE);
            if(page>=USER_APP_PAGE_COUNT || !(proc_page_perm(p,page)&USER_PAGE_READ) ||
               !proc_page_frame(p,page)){ have_phdr=false; break; }
        }
    }
    struct ProcAux { uint64_t type,value; } aux[16];
    uint32_t auxc=0;
    if(have_phdr){ aux[auxc++]={3,phdr_va}; }
    aux[auxc++]={4,eh->phentsize};
    aux[auxc++]={5,eh->phnum};
    aux[auxc++]={6,USER_PAGE_SIZE};
    aux[auxc++]={7,0}; /* no separate interpreter image is loaded yet */
    aux[auxc++]={9,eh->entry+load_bias};
    aux[auxc++]={11,0}; aux[auxc++]={12,0}; /* uid/euid */
    aux[auxc++]={13,0}; aux[auxc++]={14,0}; /* gid/egid */
    aux[auxc++]={23,0}; /* AT_SECURE */
    aux[auxc++]={31,argc?argp[0]:0}; /* AT_EXECFN */
    if(have_random) aux[auxc++]={25,random_va}; /* AT_RANDOM */
    aux[auxc++]={0,0}; /* AT_NULL */

    uint64_t table_words=1ULL+argc+1ULL+envc+1ULL+(uint64_t)auxc*2;
    uint64_t table_bytes=table_words*8;
    if(sp<USER_APP_BASE+table_bytes) return false;
    /* ELF process entry starts with a 16-byte-aligned stack. The userland C
     * build enables stack realignment for its direct `_start` functions. */
    sp=(sp-table_bytes)&~0xFULL;
    uint64_t words[64];
    uint32_t w=0;
    words[w++]=argc;
    for(uint32_t i=0;i<argc;i++) words[w++]=argp[i];
    words[w++]=0;
    for(uint32_t i=0;i<envc;i++) words[w++]=envptr[i];
    words[w++]=0;
    for(uint32_t i=0;i<auxc;i++){ words[w++]=aux[i].type; words[w++]=aux[i].value; }
    if(!proc_copy_to_address_space(p,sp,words,(uint64_t)w*8)) return false;
    main->tf.rsp=sp;
    return true;
}

static int proc_spawn_image(const uint8_t* image,uint32_t size,const char* name,
                            const char* const argv[]=0,uint32_t argc=0,
                            const char* const envp[]=0,uint32_t envc=0){
    Process* p=0;
    for(int i=0;i<PROC_MAX;i++) if(g_procs[i].state==PS_FREE){ p=&g_procs[i]; break; }
    if(!p){ serial_log("proc: process table full"); return -1; }
    memset(p,0,sizeof(Process));
    if(!proc_load_elf(p,image,size)){
        serial_puts(COM1,"proc: rejected ELF for "); serial_puts(COM1,name?name:"?"); serial_puts(COM1,"\n");
        proc_free_resources(p);
        memset(p,0,sizeof(Process));
        return -1;
    }
    const UserElf64Header* eh=(const UserElf64Header*)image;
    uint64_t load_bias=eh->type==3?USER_APP_BASE:0;
    if(!proc_setup_initial_stack(p,eh,argv,argc,envp,envc,load_bias)){
        serial_puts(COM1,"proc: invalid ELF startup arguments\n");
        proc_free_resources(p);
        memset(p,0,sizeof(Process));
        return -1;
    }
    int n=0; while(name && name[n] && n<31){ p->name[n]=name[n]; n++; } p->name[n]=0;
    p->pid=g_next_pid++;
    for(int i=0;i<RING3_FD_COUNT;i++){ p->fds[i].inode=-1; p->fds[i].used=false; }
    if(g_current && g_current!=p){
        for(uint32_t i=0;i<SHM_HANDLE_MAX;i++){
            SharedMemoryHandle* h=&g_current->shm_handles[i];
            if(!h->used || h->object<0 || h->object>=SHM_OBJECT_MAX) continue;
            SharedMemoryObject* o=&g_shm_objects[h->object];
            if(!o->used || o->handle_refs==0xFFFFu) continue;
            o->handle_refs++;
            p->shm_handles[i]=*h;
        }
    }
    p->state=PS_READY;
    serial_puts(COM1,"proc: spawned pid="); serial_hex(COM1,(uint32_t)p->pid);
    serial_puts(COM1," name="); serial_puts(COM1,p->name); serial_puts(COM1,"\n");
    return p->pid;
}

static int proc_spawn_vfs(int inode,const char* const argv[]=0,uint32_t argc=0,
                          const char* const envp[]=0,uint32_t envc=0){
    if(inode<0 || inode>=CFS_MAX_INODES || !g_vfs.nodes[inode].used ||
       g_vfs.nodes[inode].type!=VFS_FILE) return -1;
    uint32_t size=g_vfs.nodes[inode].size;
    const uint8_t* data=(const uint8_t*)g_vfs.GetData(inode); /* valid until next GetData; loader copies at once */
    return proc_spawn_image(data,size,g_vfs.nodes[inode].name,argv,argc,envp,envc);
}

static void proc_leave(TrapFrame* tf,int new_state);

static bool proc_user_executable(uint64_t address){
    if(address<USER_APP_BASE || address>=USER_APP_LIMIT) return false;
    uint32_t page=(uint32_t)((address-USER_APP_BASE)/USER_PAGE_SIZE);
    return page<USER_APP_PAGE_COUNT && (proc_page_perm(g_current,page)&USER_PAGE_EXEC)!=0;
}

static UserThread* proc_active_thread(Process* p){
    return p&&p->active_thread<USER_THREAD_MAX?&p->threads[p->active_thread]:0;
}

static void proc_wake_joiners(Process* p,int tid){
    for(int i=0;i<USER_THREAD_MAX;i++){
        UserThread* t=&p->threads[i];
        if(t->state==UTH_BLOCKED && t->wait_tid==tid){
            t->wait_tid=0; t->deadline_active=false; t->state=UTH_READY;
        }
    }
}

static void proc_refresh_state(Process* p){
    if(!p || p->state==PS_FREE || p->state==PS_ZOMBIE) return;
    bool ready=false,blocked=false;
    for(int i=0;i<USER_THREAD_MAX;i++){
        if(p->threads[i].state==UTH_READY || p->threads[i].state==UTH_RUNNING) ready=true;
        else if(p->threads[i].state==UTH_BLOCKED) blocked=true;
    }
    p->state=ready?PS_READY:(blocked?PS_BLOCKED:PS_ZOMBIE);
}

static int proc_pick_thread(Process* p){
    for(int step=1;step<=USER_THREAD_MAX;step++){
        int i=(p->thread_cursor+step)%USER_THREAD_MAX;
        if(p->threads[i].state==UTH_READY) return i;
    }
    return -1;
}

static int proc_thread_create(Process* p,uint64_t trampoline,uint64_t entry,uint64_t arg){
    if(!proc_user_executable(trampoline) || !proc_user_executable(entry)) return -1;
    int slot=-1;
    for(int i=1;i<USER_THREAD_MAX;i++)
        if(p->threads[i].state==UTH_UNUSED){slot=i;break;}
    if(slot<0) return -1;
    UserThread* t=&p->threads[slot];
    memset(t,0,sizeof(*t));
    uint64_t stack=proc_mmap(p,USER_THREAD_STACK_SIZE);
    if(!stack) return -1;
    t->stack_base=stack;
    if(!proc_setup_thread_tls(p,t)){
        (void)proc_munmap(p,stack,USER_THREAD_STACK_SIZE);
        memset(t,0,sizeof(*t)); return -1;
    }
    t->tid=p->next_tid++;
    if(p->next_tid<=0) p->next_tid=2;
    t->state=UTH_READY;
    t->tf.rip=trampoline; t->tf.cs=0x1B; t->tf.ss=0x23;
    t->tf.rflags=0x202; t->tf.rsp=stack+USER_THREAD_STACK_SIZE-8;
    t->tf.rdi=entry; t->tf.rsi=arg;
    t->fpu_state[0]=0x7F; t->fpu_state[1]=0x03;
    t->fpu_state[24]=0x80; t->fpu_state[25]=0x1F;
    p->thread_count++;
    return t->tid;
}

static void proc_thread_exit(TrapFrame* tf){
    Process* p=g_current; UserThread* t=proc_active_thread(p);
    if(!t){ p->state=PS_ZOMBIE; ring3_return_to_kernel(); }
    memcpy(t->fpu_state,g_fpu_trap_scratch,sizeof(t->fpu_state));
    t->fs_base=proc_read_msr(0xC0000100u); /* IA32_FS_BASE */
    memcpy(&t->tf,tf,sizeof(TrapFrame));
    int tid=t->tid;
    uint64_t stack=t->stack_base;
    uint64_t tls_base=t->tls_alloc_base,tls_size=t->tls_alloc_size;
    t->state=UTH_DONE; t->wait_event=false; t->wait_tid=0;
    t->wait_futex=0; t->deadline_active=false; t->timed_out=false;
    if(stack){ (void)proc_munmap(p,stack,USER_THREAD_STACK_SIZE); t->stack_base=0; }
    if(tls_base&&tls_size){ (void)proc_munmap(p,tls_base,tls_size); t->tls_alloc_base=0; t->tls_alloc_size=0; }
    proc_wake_joiners(p,tid);
    proc_refresh_state(p);
    ring3_return_to_kernel();
}

static void proc_thread_join(TrapFrame* tf,int tid){
    Process* p=g_current; UserThread* self=proc_active_thread(p); UserThread* target=0;
    if(!self || tid==self->tid){ tf->rax=(uint64_t)-1; return; }
    for(int i=0;i<USER_THREAD_MAX;i++)
        if(p->threads[i].tid==tid && p->threads[i].state!=UTH_UNUSED){target=&p->threads[i];break;}
    if(!target){ tf->rax=(uint64_t)-1; return; }
    if(target->state==UTH_DONE){
        target->state=UTH_UNUSED; target->tid=0;
        if(p->thread_count>1) p->thread_count--;
        tf->rax=0; return;
    }
    self->wait_tid=tid;
    tf->rip-=2; /* restart join after the target wakes this thread */
    proc_leave(tf,PS_BLOCKED);
}

/* ───────────────────────── switching ───────────────────────── */
/* Enter a process: save the kernel's callee-saved context (the same slot
 * ring3_return_to_kernel() restores), load the process CR3, then iretq from its
 * TrapFrame. Control comes back as a normal return from this function when the
 * process is preempted / blocks / exits / faults. */
extern "C" __attribute__((naked,noinline)) void proc_enter(TrapFrame* tf,uint64_t cr3,uint8_t* fpu_state,uint64_t fs_base){
    __asm__ volatile(
        "fxsave64 g_kernel_fpu_state(%rip)\n"
        "movq %rsp, g_kernel_ctx(%rip)\n"
        "movq %rbx, g_kernel_ctx+8(%rip)\n"
        "movq %rbp, g_kernel_ctx+16(%rip)\n"
        "movq %r12, g_kernel_ctx+24(%rip)\n"
        "movq %r13, g_kernel_ctx+32(%rip)\n"
        "movq %r14, g_kernel_ctx+40(%rip)\n"
        "movq %r15, g_kernel_ctx+48(%rip)\n"
        "pushfq\n popq %rax\n"
        "movq %rax, g_kernel_ctx+64(%rip)\n"
        "movq %cr3, %rax\n"
        "movq %rax, g_kernel_cr3(%rip)\n"
        "movb $1, g_kernel_ctx+56(%rip)\n"
        "cli\n"
        "movq %rsi, %cr3\n"
        "fxrstor64 (%rdx)\n"
        "movb $1, g_kernel_fpu_valid(%rip)\n"
        "movq %rdi, %rsp\n"          /* the TrapFrame becomes the stack */
        "movw $0x23, %ax\n"
        "movw %ax, %ds\n movw %ax, %es\n movw %ax, %fs\n movw %ax, %gs\n"
        "movq %rcx, %rax\n"
        "movl $0xC0000100, %ecx\n"
        "movq %rax, %rdx\n shrq $32, %rdx\n"
        "wrmsr\n"                    /* restore this thread's TLS base */
        "popq %r15\n popq %r14\n popq %r13\n popq %r12\n"
        "popq %r11\n popq %r10\n popq %r9\n popq %r8\n"
        "popq %rbp\n popq %rdi\n popq %rsi\n popq %rdx\n"
        "popq %rcx\n popq %rbx\n popq %rax\n"
        "addq $8, %rsp\n"            /* vector */
        "iretq\n"
    );
}

static void proc_activate(Process* p){
    g_current=p; p->state=PS_RUNNING;
    g_user_process_active=true;
    g_slice_start=g_irq_ticks;
}
static void proc_deactivate(Process* p){
    (void)p;
    g_current=0;
    g_user_process_active=false;
}

static void proc_reap(Process* p){
    (void)ring3_flush_vfs();
    for(int i=0;i<RING3_FD_COUNT;i++) if(p->fds[i].used){
        g_vfs.CloseInode(p->fds[i].inode);
        p->fds[i].used=false; p->fds[i].inode=-1;
    }
    serial_puts(COM1,"proc: reaped pid="); serial_hex(COM1,(uint32_t)p->pid);
    serial_puts(COM1,p->faulted?" (faulted)\n":" (exited)\n");
    proc_free_resources(p);
    p->state=PS_FREE; p->pid=0;
}

/* One scheduling round: every READY process gets a slice. Called from the GUI loop. */
static void proc_run_round(){
    uint64_t now=proc_now_ms();
    for(int i=0;i<PROC_MAX;i++){
        Process* p=&g_procs[i];
        if(p->state==PS_FREE) continue;
        for(int t=0;t<USER_THREAD_MAX;t++){
            UserThread* th=&p->threads[t];
            if(th->state==UTH_BLOCKED && th->deadline_active && now>=th->deadline_ms){
                th->deadline_active=false; th->timed_out=true; th->wait_event=false; th->state=UTH_READY;
            }
        }
        proc_refresh_state(p);
        if(p->state==PS_ZOMBIE){ proc_reap(p); continue; }
        if(p->state!=PS_READY) continue;
        int thread_index=proc_pick_thread(p);
        if(thread_index<0){ proc_refresh_state(p); continue; }
        p->active_thread=(uint8_t)thread_index;
        p->thread_cursor=(uint8_t)thread_index;
        UserThread* thread=&p->threads[thread_index];
        thread->state=UTH_RUNNING;
        proc_activate(p);
        proc_enter(&thread->tf,p->cr3,thread->fpu_state,thread->fs_base);
        g_kernel_fpu_valid=0;
        proc_deactivate(p);
        if(thread->state==UTH_RUNNING) thread->state=UTH_READY;
        proc_refresh_state(p);
        if(p->state==PS_ZOMBIE) proc_reap(p);
    }
}

static void proc_kill(int pid){
    Process* p=proc_find(pid);
    if(p && p->state!=PS_ZOMBIE && p!=g_current){ p->state=PS_ZOMBIE; }
}

static void proc_push_event(Process* p,uint32_t type,int32_t a,int32_t b,int32_t c){
    if(!p || p->state==PS_FREE || p->state==PS_ZOMBIE) return;
    uint8_t next=(uint8_t)((p->ev_head+1)%PROC_EVQ);
    if(next==p->ev_tail) return;               /* queue full: drop newest */
    p->evq[p->ev_head].type=type; p->evq[p->ev_head].a=a;
    p->evq[p->ev_head].b=b;       p->evq[p->ev_head].c=c;
    p->ev_head=next;
    for(int i=0;i<USER_THREAD_MAX;i++){
        UserThread* t=&p->threads[i];
        if(t->state==UTH_BLOCKED && t->wait_event){
            t->wait_event=false; t->deadline_active=false; t->state=UTH_READY;
        }
    }
    proc_refresh_state(p); /* awakened threads retry EVENT_WAIT and compete for the shared queue */
}

/* Leave Ring 3 for the scheduler. Saves the interrupted state first. */
static void proc_leave(TrapFrame* tf,int new_state){
    Process* p=g_current; UserThread* t=proc_active_thread(p);
    if(!t){ p->state=PS_ZOMBIE; ring3_return_to_kernel(); }
    /* trap_common saved the interrupted user FPU/SSE image before entering C. */
    memcpy(t->fpu_state,g_fpu_trap_scratch,sizeof(t->fpu_state));
    t->fs_base=proc_read_msr(0xC0000100u);
    memcpy(&t->tf,tf,sizeof(TrapFrame));
    if(new_state==PS_ZOMBIE){ p->state=PS_ZOMBIE; }
    else if(new_state==PS_BLOCKED){ t->state=UTH_BLOCKED; proc_refresh_state(p); }
    else { t->state=UTH_READY; t->wait_event=false; proc_refresh_state(p); }
    ring3_return_to_kernel();
}

/* ───────────────────────── syscalls ───────────────────────── */
static bool proc_user_string(uint64_t uptr,char* out,uint32_t cap){
    if(!cap) return false;
    for(uint32_t i=0;i<cap-1;i++){
        if(!user_range_readable(uptr+i,1)) return false;
        char c=((const char*)(uintptr_t)uptr)[i];
        out[i]=c; if(!c) return true;
    }
    out[cap-1]=0; return false;
}

static bool proc_copy_string_vector(uint64_t user_vector,char storage[8][256],
                                   const char* copied[8],uint32_t* count){
    *count=0;
    if(!user_vector) return true;
    for(uint32_t i=0;i<8;i++){
        uint64_t slot=user_vector+(uint64_t)i*sizeof(uint64_t);
        if(slot<user_vector || !user_range_readable(slot,sizeof(uint64_t))) return false;
        uint64_t ptr=0;
        memcpy(&ptr,(const void*)(uintptr_t)slot,sizeof(ptr));
        if(!ptr) return true;
        if(!proc_user_string(ptr,storage[i],256)) return false;
        copied[i]=storage[i];
        *count=i+1;
    }
    /* Require a terminator after the maximum vector length, instead of
     * silently ignoring further argv/envp entries. */
    uint64_t slot=user_vector+8ULL*sizeof(uint64_t),terminator=1;
    if(slot<user_vector || !user_range_readable(slot,sizeof(uint64_t))) return false;
    memcpy(&terminator,(const void*)(uintptr_t)slot,sizeof(terminator));
    return terminator==0;
}

/* Process-owned file descriptors for Ring 3 programs. The legacy synchronous
 * proof runner retains ring3_syscall_dispatch's separate descriptor table. */
static bool proc_file_syscall(Process* p,TrapFrame* tf,uint64_t num,
                              uint64_t a1,uint64_t a2,uint64_t a3){
    Ring3FileHandle* fds=p->fds;
    if(num==LIGHTOS_SYS_MKDIR || num==LIGHTOS_SYS_UNLINK ||
       num==LIGHTOS_SYS_RMDIR || num==LIGHTOS_SYS_RENAME){
        char path[256],new_path[256];
        if(!proc_user_string(a1,path,sizeof(path))){tf->rax=(uint64_t)-1;return true;}
        int result;
        if(num==LIGHTOS_SYS_MKDIR) result=ring3_mkdir_path(path);
        else if(num==LIGHTOS_SYS_RENAME){
            if(!proc_user_string(a2,new_path,sizeof(new_path))) result=-1;
            else result=ring3_rename_path(path,new_path);
        }else result=ring3_remove_path(path,num==LIGHTOS_SYS_RMDIR);
        tf->rax=(uint64_t)(int64_t)result; return true;
    }
    if(num==LIGHTOS_SYS_LISTDIR){
        char path[256];
        if(!proc_user_string(a1,path,sizeof(path))){tf->rax=(uint64_t)-1;return true;}
        int dir=ring3_resolve_path(path);
        if(dir<0||g_vfs.nodes[dir].type!=VFS_DIR){tf->rax=(uint64_t)-1;return true;}
        uint64_t capacity=a3;
        if(capacity>CFS_MAX_CHILDREN) capacity=CFS_MAX_CHILDREN;
        if(!user_range_writable(a2,capacity*sizeof(lightos_dirent))){
            tf->rax=(uint64_t)-1;return true;
        }
        lightos_dirent* out=(lightos_dirent*)(uintptr_t)a2;
        uint64_t count=0;
        for(int i=0;i<g_vfs.nodes[dir].child_count&&count<capacity;i++){
            int child=g_vfs.nodes[dir].children[i];
            if(child<0||child>=CFS_MAX_INODES||!g_vfs.nodes[child].used) continue;
            out[count].inode=(uint32_t)child;
            out[count].mode=g_vfs.nodes[child].type==VFS_DIR?0x4000u:0x8000u;
            int n=0; while(n<VFS_NAME_LEN-1&&g_vfs.nodes[child].name[n]){
                out[count].name[n]=g_vfs.nodes[child].name[n]; n++;
            }
            out[count].name[n]=0;
            count++;
        }
        tf->rax=count; return true;
    }
    if(num==LIGHTOS_SYS_FSTAT || num==LIGHTOS_SYS_STAT){
        int inode=-1;
        if(num==LIGHTOS_SYS_FSTAT){
            int fd=(int)a1;
            if(fd>=0&&fd<RING3_FD_COUNT&&fds[fd].used) inode=fds[fd].inode;
        }else{
            char path[256];
            if(proc_user_string(a1,path,sizeof(path))) inode=ring3_resolve_path(path);
        }
        if(inode<0||inode>=CFS_MAX_INODES||!g_vfs.nodes[inode].used||
           !user_range_writable(a2,sizeof(lightos_stat))){tf->rax=(uint64_t)-1;return true;}
        lightos_stat* out=(lightos_stat*)(uintptr_t)a2;
        out->size=g_vfs.nodes[inode].size;
        out->mode=g_vfs.nodes[inode].type==VFS_DIR?0x4000u:0x8000u;
        out->inode=(uint32_t)inode;
        tf->rax=0; return true;
    }
    if(num==SYS_OPEN){
        char path[256];
        if(!proc_user_string(a1,path,sizeof(path)) || (a2&~0x1FULL)){
            tf->rax=(uint64_t)-1; return true;
        }
        int fd=-1;
        for(int i=0;i<RING3_FD_COUNT;i++) if(!fds[i].used){fd=i;break;}
        if(fd<0){tf->rax=(uint64_t)-1;return true;}
        uint8_t flags=(uint8_t)a2;
        if(flags==0) flags=LIGHTOS_OPEN_READ;
        if((flags&~(LIGHTOS_OPEN_READ|LIGHTOS_OPEN_WRITE|LIGHTOS_OPEN_CREATE|
                    LIGHTOS_OPEN_TRUNC|LIGHTOS_OPEN_APPEND)) ||
           !(flags&(LIGHTOS_OPEN_READ|LIGHTOS_OPEN_WRITE)) ||
           ((flags&(LIGHTOS_OPEN_TRUNC|LIGHTOS_OPEN_APPEND|LIGHTOS_OPEN_CREATE)) &&
            !(flags&LIGHTOS_OPEN_WRITE))){tf->rax=(uint64_t)-1;return true;}
        int inode=ring3_resolve_file(path);
        if(inode<0 && (flags&LIGHTOS_OPEN_CREATE)){
            inode=ring3_create_file(path);
            if(inode>=0) g_ring3_vfs_dirty=true;
        }
        if(inode<0 || g_vfs.nodes[inode].type!=VFS_FILE){tf->rax=(uint64_t)-1;return true;}
        if((flags&LIGHTOS_OPEN_TRUNC) && !g_vfs.WriteFileBytes(inode,(const uint8_t*)"",0)){
            tf->rax=(uint64_t)-1;return true;
        }
        if(!g_vfs.OpenInode(inode)){tf->rax=(uint64_t)-1;return true;}
        if(flags&LIGHTOS_OPEN_TRUNC) g_ring3_vfs_dirty=true;
        fds[fd].inode=inode;
        fds[fd].offset=(flags&LIGHTOS_OPEN_APPEND)?g_vfs.nodes[inode].size:0;
        fds[fd].flags=flags; fds[fd].used=true;
        tf->rax=(uint64_t)fd; return true;
    }
    if(num==SYS_READ){
        int fd=(int)a1;
        if(fd<0||fd>=RING3_FD_COUNT||!fds[fd].used||
           !(fds[fd].flags&LIGHTOS_OPEN_READ)){tf->rax=(uint64_t)-1;return true;}
        int inode=fds[fd].inode;
        uint32_t size=g_vfs.nodes[inode].size,offset=fds[fd].offset;
        if(offset>=size||a3==0){tf->rax=0;return true;}
        uint32_t count=size-offset;
        if(count>a3) count=(uint32_t)a3;
        if(count>4096) count=4096;
        if(!user_range_writable(a2,count) ||
           !g_vfs.ReadInodeBytes(inode,offset,(uint8_t*)(uintptr_t)a2,count)){
            tf->rax=(uint64_t)-1;return true;
        }
        fds[fd].offset+=count; tf->rax=count; return true;
    }
    if(num==SYS_FILE_WRITE){
        int fd=(int)a1; uint64_t count=a3;
        if(fd<0||fd>=RING3_FD_COUNT||!fds[fd].used||
           !(fds[fd].flags&LIGHTOS_OPEN_WRITE)){tf->rax=(uint64_t)-1;return true;}
        if(count>4096) count=4096;
        if(!user_range_readable(a2,count)){tf->rax=(uint64_t)-1;return true;}
        if(!count){tf->rax=0;return true;}
        int inode=fds[fd].inode;
        uint32_t size=g_vfs.nodes[inode].size,offset=fds[fd].offset;
        if(fds[fd].flags&LIGHTOS_OPEN_APPEND) offset=size;
        if(offset>size||count>CFS_MAX_FILE_SIZE-offset){tf->rax=(uint64_t)-1;return true;}
        const uint8_t* old=(const uint8_t*)g_vfs.GetData(inode);
        for(uint32_t i=0;i<size;i++) g_ring3_file_scratch[i]=old[i];
        for(uint32_t i=0;i<count;i++) g_ring3_file_scratch[offset+i]=((const uint8_t*)(uintptr_t)a2)[i];
        uint32_t new_size=offset+(uint32_t)count;
        if(new_size<size) new_size=size;
        if(!g_vfs.WriteFileBytes(inode,g_ring3_file_scratch,(int)new_size)){
            tf->rax=(uint64_t)-1;return true;
        }
        fds[fd].offset=offset+(uint32_t)count;
        g_ring3_vfs_dirty=true; tf->rax=count; return true;
    }
    if(num==SYS_SEEK){
        int fd=(int)a1;
        if(fd<0||fd>=RING3_FD_COUNT||!fds[fd].used){tf->rax=(uint64_t)-1;return true;}
        int64_t size=(int64_t)g_vfs.nodes[fds[fd].inode].size,base;
        if(a3==0) base=0; else if(a3==1) base=fds[fd].offset;
        else if(a3==2) base=size; else {tf->rax=(uint64_t)-1;return true;}
        int64_t delta=(int64_t)a2;
        if(delta < -base || delta > size-base){tf->rax=(uint64_t)-1;return true;}
        fds[fd].offset=(uint32_t)(base+delta); tf->rax=fds[fd].offset; return true;
    }
    if(num==SYS_CLOSE){
        int fd=(int)a1;
        if(fd<0||fd>=RING3_FD_COUNT||!fds[fd].used){tf->rax=(uint64_t)-1;return true;}
        bool persisted=ring3_flush_vfs();
        g_vfs.CloseInode(fds[fd].inode);
        fds[fd].used=false;fds[fd].inode=-1;fds[fd].offset=0;fds[fd].flags=0;
        tf->rax=persisted?0:(uint64_t)-1;return true;
    }
    return false;
}

static uint64_t proc_sys_win_create(uint64_t w,uint64_t h,uint64_t title){
    Process* p=g_current;
    if(p->has_win) return 0;
    if(w<96||w>1000||h<64||h>680) return 0;
    uint32_t pages=(uint32_t)((w*h*4+USER_PAGE_SIZE-1)/USER_PAGE_SIZE);
    if(pages>USER_SURF_MAX_PAGES) return 0;
    for(uint32_t i=0;i<pages;i++){
        uint32_t idx=SURF_FIRST_PAGE+i;
        if(!proc_alloc_user_page(p,idx,USER_PAGE_READ|USER_PAGE_WRITE)){
            for(uint32_t k=0;k<=i;k++) proc_unmap_heap_page(p,SURF_FIRST_PAGE+k);
            return 0;
        }
    }
    p->win_w=(uint32_t)w; p->win_h=(uint32_t)h;
    if(title && proc_user_string(title,p->win_title,sizeof(p->win_title))){}
    else { const char* d=p->name; int n=0; while(d[n]&&n<39){p->win_title[n]=d[n];n++;} p->win_title[n]=0; }
    p->has_win=true; p->win_new=true; p->dirty=true;
    uint64_t c3; __asm__ volatile("mov %%cr3,%0":"=r"(c3)); __asm__ volatile("mov %0,%%cr3"::"r"(c3):"memory");
    return USER_SURF_BASE;
}

static void proc_syscall(TrapFrame* tf){
    Process* p=g_current;
    uint64_t num=tf->rax, a1=tf->rdi, a2=tf->rsi, a3=tf->rdx;
    if(proc_file_syscall(p,tf,num,a1,a2,a3)) return;
    switch(num){
    case LIGHTOS_SYS_EXIT:
        p->state=PS_ZOMBIE;
        proc_leave(tf,PS_ZOMBIE);
        return;
    case LIGHTOS_SYS_YIELD:
        tf->rax=0; proc_leave(tf,PS_READY); return;
    case LIGHTOS_SYS_GETPID: tf->rax=(uint64_t)p->pid; return;
    case LIGHTOS_SYS_GETTID: {
        UserThread* t=proc_active_thread(p);
        tf->rax=t?(uint64_t)t->tid:(uint64_t)-1; return;
    }
    case LIGHTOS_SYS_TIME_MS: tf->rax=proc_now_ms(); return;
    case LIGHTOS_SYS_REALTIME_MS: tf->rax=rtc_unix_seconds()*1000ULL; return;
    case LIGHTOS_SYS_SHM_CREATE:
        tf->rax=(uint64_t)(int64_t)proc_shm_create(p,a1); return;
    case LIGHTOS_SYS_SHM_CLOSE:
        tf->rax=proc_shm_close(p,a1)?0:(uint64_t)-1; return;
    case LIGHTOS_SYS_SHM_MAP:
        tf->rax=proc_shm_map(p,a1,a2,a3); return;
    case LIGHTOS_SYS_SLEEP_MS:
        {
        UserThread* t=proc_active_thread(p);
        if(!t){ tf->rax=(uint64_t)-1; return; }
        if(t->timed_out){ t->timed_out=false; tf->rax=0; return; }   /* woken by the scheduler: sleep is over */
        if(!t->deadline_active){ t->deadline_ms=proc_now_ms()+a1; t->deadline_active=true; }
        if(proc_now_ms()>=t->deadline_ms){ t->deadline_active=false; tf->rax=0; return; }
        t->wait_event=false;
        tf->rip-=2; proc_leave(tf,PS_BLOCKED); return;      /* restart `int 0x80` on wake */
        }
    case LIGHTOS_SYS_WIN_CREATE: tf->rax=proc_sys_win_create(a1,a2,a3); return;
    case LIGHTOS_SYS_WIN_PRESENT: p->dirty=true; tf->rax=0; return;
    case LIGHTOS_SYS_WIN_TITLE:
        tf->rax=proc_user_string(a1,p->win_title,sizeof(p->win_title))?0:(uint64_t)-1; return;
    case LIGHTOS_SYS_EVENT_WAIT: {
        /* a1=UserEvent* out, a2=timeout ms (0=poll, -1=wait forever) */
        if(p->ev_head!=p->ev_tail){
            if(!user_range_writable(a1,sizeof(UserEvent))){ tf->rax=(uint64_t)-1; return; }
            *(UserEvent*)(uintptr_t)a1=p->evq[p->ev_tail];
            p->ev_tail=(uint8_t)((p->ev_tail+1)%PROC_EVQ);
            UserThread* t=proc_active_thread(p); if(t){t->deadline_active=false;t->timed_out=false;t->wait_event=false;}
            tf->rax=1; return;
        }
        if(a2==0){ tf->rax=0; return; }
        if(a2!=(uint64_t)-1){
            UserThread* t=proc_active_thread(p);
            if(!t){ tf->rax=(uint64_t)-1; return; }
            if(t->timed_out){ t->timed_out=false; tf->rax=0; return; }
            if(!t->deadline_active){ t->deadline_ms=proc_now_ms()+a2; t->deadline_active=true; }
            if(proc_now_ms()>=t->deadline_ms){ t->deadline_active=false; tf->rax=0; return; }
        } else { UserThread* t=proc_active_thread(p); if(t)t->deadline_active=false; }
        { UserThread* t=proc_active_thread(p); if(t)t->wait_event=true; }
        tf->rip-=2; proc_leave(tf,PS_BLOCKED); return;
    }
    case LIGHTOS_SYS_THREAD_CREATE:
        tf->rax=(uint64_t)(int64_t)proc_thread_create(p,a1,a2,a3); return;
    case LIGHTOS_SYS_THREAD_EXIT:
        proc_thread_exit(tf); return;
    case LIGHTOS_SYS_THREAD_JOIN:
        proc_thread_join(tf,(int)a1); return;
    case LIGHTOS_SYS_FUTEX_WAIT: {
        /* Process-private futexes use pid+VA keys; shared-page futexes use the
         * physical frame+offset so another process can wake this waiter. */
        UserThread* t=proc_active_thread(p);
        if(!t || (a1&3) || !user_range_readable(a1,sizeof(uint32_t))){
            tf->rax=(uint64_t)-14; return;
        }
        if(__atomic_load_n((uint32_t*)(uintptr_t)a1,__ATOMIC_SEQ_CST)!=(uint32_t)a2){
            tf->rax=(uint64_t)-11; return;
        }
        t->wait_futex=proc_futex_key(p,a1);
        if(!t->wait_futex){tf->rax=(uint64_t)-14;return;}
        t->wait_event=false; t->wait_tid=0;
        /* A futex wake completes this wait even if the word still equals the
         * expected value. Returning through the syscall instruction would
         * incorrectly re-check and sleep again. */
        tf->rax=0;
        proc_leave(tf,PS_BLOCKED); return;
    }
    case LIGHTOS_SYS_FUTEX_WAKE: {
        if((a1&3) || !user_range_readable(a1,sizeof(uint32_t))){
            tf->rax=(uint64_t)-14; return;
        }
        uint64_t key=proc_futex_key(p,a1);
        if(!key){tf->rax=(uint64_t)-14;return;}
        uint64_t woke=0;
        for(int pi=0;pi<PROC_MAX && woke<a2;pi++){
            Process* owner=&g_procs[pi];
            if(owner->state==PS_FREE) continue;
            for(int i=0;i<USER_THREAD_MAX && woke<a2;i++){
                UserThread* t=&owner->threads[i];
                if(t->state==UTH_BLOCKED && t->wait_futex==key){
                    t->wait_futex=0; t->state=UTH_READY; woke++;
                }
            }
            proc_refresh_state(owner);
        }
        tf->rax=woke; return;
    }
    case LIGHTOS_SYS_TLS_SET: {
        UserThread* t=proc_active_thread(p);
        if(!t || (a1 && !user_range_writable(a1,1))){ tf->rax=(uint64_t)-14; return; }
        t->fs_base=a1;
        proc_write_msr(0xC0000100u,a1); /* IA32_FS_BASE */
        tf->rax=0; return;
    }
    case LIGHTOS_SYS_TLS_GET:
        tf->rax=proc_read_msr(0xC0000100u); return;
    case LIGHTOS_SYS_SPAWN: {
        char path[256];
        if(!proc_user_string(a1,path,sizeof(path))){ tf->rax=(uint64_t)-1; return; }
        int inode=ring3_resolve_file(path);
        char arg_storage[8][256],env_storage[8][256];
        const char* argv[8],*envp[8];
        uint32_t argc=0,envc=0;
        bool args_ok=proc_copy_string_vector(a2,arg_storage,argv,&argc) &&
                     proc_copy_string_vector(a3,env_storage,envp,&envc);
        int pid=(inode<0||!args_ok)?-1:proc_spawn_vfs(inode,argv,argc,envp,envc);
        tf->rax=(uint64_t)(int64_t)pid;
        return;
    }
    case LIGHTOS_SYS_PROC_LIST: {
        uint64_t cap=a2; if(cap>PROC_MAX) cap=PROC_MAX;
        if(!user_range_writable(a1,cap*sizeof(UserProcInfo))){ tf->rax=(uint64_t)-1; return; }
        UserProcInfo* out=(UserProcInfo*)(uintptr_t)a1; uint64_t n=0;
        for(int i=0;i<PROC_MAX && n<cap;i++){
            Process* q=&g_procs[i];
            if(q->state==PS_FREE) continue;
            out[n].pid=(uint32_t)q->pid; out[n].state=(uint32_t)q->state;
            out[n].cpu_ms=(uint32_t)(q->cpu_ticks*5); out[n].mem_kb=q->mapped_pages*4;
            int k=0; while(q->name[k]&&k<31){out[n].name[k]=q->name[k];k++;} out[n].name[k]=0;
            n++;
        }
        tf->rax=n; return;
    }
    case LIGHTOS_SYS_BRK:
        tf->rax=proc_set_brk(p,a1); return;
    case LIGHTOS_SYS_MMAP:
        tf->rax=proc_mmap(p,a1); return;
    case LIGHTOS_SYS_MUNMAP:
        tf->rax=proc_munmap(p,a1,a2)?0:(uint64_t)-1; return;
    case LIGHTOS_SYS_MPROTECT: {
        uint64_t allowed=LIGHTOS_PROT_READ|LIGHTOS_PROT_WRITE|LIGHTOS_PROT_EXEC;
        if(a3&~allowed){
            tf->rax=(uint64_t)-1; return;
        }
        uint8_t prot=(uint8_t)a3,perm=0;
        if(prot&LIGHTOS_PROT_READ) perm|=USER_PAGE_READ;
        if(prot&LIGHTOS_PROT_WRITE) perm|=USER_PAGE_WRITE;
        if(prot&LIGHTOS_PROT_EXEC) perm|=USER_PAGE_EXEC;
        tf->rax=proc_mprotect(p,a1,a2,perm)?0:(uint64_t)-1; return;
    }
    case LIGHTOS_SYS_MMAP_FILE:
        tf->rax=proc_mmap_file(p,a1,a2,a3,USER_PAGE_READ); return;
    case LIGHTOS_SYS_MMAP_FILE_EXEC:
        tf->rax=proc_mmap_file(p,a1,a2,a3,USER_PAGE_READ|USER_PAGE_EXEC); return;
    default:
        tf->rax=ring3_syscall_dispatch(num,a1,a2,a3);   /* file I/O + console (ring3.h) */
        return;
    }
}

#include "linux/linux_abi.h"
extern "C" void proc_trap(void* frame){
    TrapFrame* tf=(TrapFrame*)frame;
    if(tf->vector==0x20){
        g_irq_ticks++;
        hal_outb(0x20,0x20);                       /* EOI first: we may not return */
        if(!(tf->cs&3) || !g_current) return;      /* tick in kernel mode: just count it */
        g_current->cpu_ticks++;
        if(g_irq_ticks!=g_slice_start) proc_leave(tf,PS_READY);   /* preempt */
        return;
    }
    if(!g_current){                                 /* legacy Ring 3 proof path */
        tf->rax=ring3_syscall_dispatch(tf->rax,tf->rdi,tf->rsi,tf->rdx);
        return;
    }
    if(tf->vector==0x81){ lx_syscall(tf); return; }   /* Linux ABI: `syscall` instruction */
    proc_syscall(tf);
}

extern "C" int proc_fault_hook(uint64_t vector,uint64_t error,uint64_t rip,uint64_t fault_address){
    if(!g_current) return 0;
    if(vector==14 && !(error&1ULL) && (error&4ULL) &&
       fault_address>=USER_APP_BASE && fault_address<USER_APP_LIMIT){
        uint32_t page=(uint32_t)((fault_address-USER_APP_BASE)/USER_PAGE_SIZE);
        uint8_t perm=proc_page_perm(g_current,page);
        bool write=(error&2ULL)!=0,execute=(error&16ULL)!=0;
        if(perm && (!write || (perm&USER_PAGE_WRITE)) &&
           (!execute || (perm&USER_PAGE_EXEC)) && proc_materialize_page(g_current,page))
            return 1; /* retry the faulting user instruction */
    }
    UserThread* t=proc_active_thread(g_current);
    if(t && g_current->active_thread!=0){
        serial_puts(COM1,"proc: pid="); serial_hex(COM1,(uint32_t)g_current->pid);
        serial_puts(COM1," tid="); serial_hex(COM1,(uint32_t)t->tid);
        serial_puts(COM1," thread fault vector="); serial_hex(COM1,(uint32_t)vector);
        serial_puts(COM1," error="); serial_hex(COM1,(uint32_t)error);
        serial_puts(COM1," rip="); serial_hex(COM1,(uint32_t)rip);
        serial_puts(COM1,"; terminating only this thread\n");
        int tid=t->tid; uint64_t stack=t->stack_base;
        uint64_t tls_base=t->tls_alloc_base,tls_size=t->tls_alloc_size;
        t->fs_base=proc_read_msr(0xC0000100u);
        t->state=UTH_DONE; t->stack_base=0;
        if(stack) (void)proc_munmap(g_current,stack,USER_THREAD_STACK_SIZE);
        if(tls_base&&tls_size) (void)proc_munmap(g_current,tls_base,tls_size);
        proc_wake_joiners(g_current,tid);
        proc_refresh_state(g_current);
        ring3_return_to_kernel();
    }
    g_current->faulted=true;
    serial_puts(COM1,"proc: pid="); serial_hex(COM1,(uint32_t)g_current->pid);
    serial_puts(COM1," faulted vector="); serial_hex(COM1,(uint32_t)vector);
    serial_puts(COM1," error="); serial_hex(COM1,(uint32_t)error);
    serial_puts(COM1," rip="); serial_hex(COM1,(uint32_t)rip);
    serial_puts(COM1,"; only this process is terminated\n");
    g_current->state=PS_ZOMBIE;
    ring3_return_to_kernel();
    return 1;
}

/* ───────────────────────── app installation ───────────────────────── */
/* GRUB module command line:  "<Name> [autostart] [run-once]"
 *   default    : install to /Apps/<Name>/<Name>.elf (visible in the explorer)
 *   autostart  : also start it when the desktop comes up
 *   run-once   : do not install, just run it headless once at boot (self-tests) */
struct BootApp { char name[32]; bool autostart; };
static BootApp g_autostart[PROC_MAX];
static int     g_autostart_count=0;

static bool proc_bytes_equal(const uint8_t* a,const uint8_t* b,uint32_t n){
    for(uint32_t i=0;i<n;i++) if(a[i]!=b[i]) return false;
    return true;
}

static int proc_find_app_inode(const char* name){
    int apps=g_vfs.FindChild(0,"Apps");
    if(apps<0) return -1;
    int dir=g_vfs.FindChild(apps,name);
    if(dir<0 || g_vfs.nodes[dir].type!=VFS_DIR) return -1;
    char file[VFS_NAME_LEN]; int n=0;
    while(name[n]&&n<VFS_NAME_LEN-5){file[n]=name[n];n++;}
    file[n++]='.';file[n++]='e';file[n++]='l';file[n++]='f';file[n]=0;
    return g_vfs.FindChild(dir,file);
}

static void proc_boot_init(){
    /* User VAs live in PML4 slot 1, outside the kernel's low physical map. */
    for(int i=0;i<PROC_MAX;i++) g_procs[i].state=PS_FREE;
    linux_syscall_init((uint64_t)(uintptr_t)(g_ring0_stack+sizeof(g_ring0_stack)));   /* Linux `syscall` entry */

    if(!multiboot_mod_count || !multiboot_mod_addr){
        serial_log("proc: no boot modules");
        return;
    }
    uint32_t count=multiboot_mod_count; if(count>16) count=16;
    const MultibootModule* mods=(const MultibootModule*)(uintptr_t)multiboot_mod_addr;
    bool changed=false;
    int apps=g_vfs.FindChild(0,"Apps");
    if(apps<0) apps=g_vfs.MkDir(0,"Apps");

    for(uint32_t i=0;i<count;i++){
        const MultibootModule& m=mods[i];
        if(m.end<=m.start) continue;
        const uint8_t* img=(const uint8_t*)(uintptr_t)m.start; uint32_t size=m.end-m.start;

        /* parse command line */
        char name[32]; name[0]=0; bool autostart=false, run_once=false;
        const char* cl=(const char*)(uintptr_t)m.string; int pos=0;
        if(cl){
            int n=0; while(cl[pos]&&cl[pos]!=' '&&n<31) name[n++]=cl[pos++]; name[n]=0;
            while(cl[pos]){
                while(cl[pos]==' ') pos++;
                char tok[16]; int t=0; while(cl[pos]&&cl[pos]!=' '&&t<15) tok[t++]=cl[pos++]; tok[t]=0;
                if(tok[0]=='a'&&tok[1]=='u') autostart=true;     /* "autostart" */
                if(tok[0]=='r'&&tok[1]=='u') run_once=true;      /* "run-once" */
            }
        }
        if(!name[0]) continue;
        if(run_once){ proc_spawn_image(img,size,name); continue; }

        int dir=g_vfs.FindChild(apps,name);
        if(dir<0){ dir=g_vfs.MkDir(apps,name); changed=true; }
        if(dir<0){ serial_log("proc: could not create app folder"); continue; }
        char file[VFS_NAME_LEN]; int n=0;
        while(name[n]&&n<VFS_NAME_LEN-5){file[n]=name[n];n++;}
        file[n++]='.';file[n++]='e';file[n++]='l';file[n++]='f';file[n]=0;
        int ino=g_vfs.FindChild(dir,file);
        bool same=false;
        if(ino>=0 && g_vfs.nodes[ino].size==size){
            same=proc_bytes_equal((const uint8_t*)g_vfs.GetData(ino),img,size);
        }
        if(!same){
            if(ino<0) ino=g_vfs.CreateFile(dir,file);
            if(ino>=0 && g_vfs.WriteFileBytes(ino,img,(int)size)){
                changed=true;
                serial_puts(COM1,"proc: installed /Apps/"); serial_puts(COM1,name);
                serial_puts(COM1,"/"); serial_puts(COM1,file); serial_puts(COM1,"\n");
            } else serial_log("proc: install failed (VFS full or file too large)");
        }
        if(autostart && g_autostart_count<PROC_MAX){
            int k=0; while(name[k]&&k<31){g_autostart[g_autostart_count].name[k]=name[k];k++;}
            g_autostart[g_autostart_count].name[k]=0; g_autostart_count++;
        }
    }
    if(changed && g_disk.present){
        serial_log(vfs_save()?"proc: app files persisted to CandleFS":"proc: ERROR persisting app files");
    }
    /* Autostart apps are launched from what is now ON DISK/VFS, not from the module. */
    for(int i=0;i<g_autostart_count;i++){
        int ino=proc_find_app_inode(g_autostart[i].name);
        if(ino>=0) proc_spawn_vfs(ino);
    }
}

#endif
