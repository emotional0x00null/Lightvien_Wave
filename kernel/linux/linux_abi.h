/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
#ifndef LIGHTVIEN_LINUX_ABI_H
#define LIGHTVIEN_LINUX_ABI_H
/*
 * kernel/linux/linux_abi.h — Linux x86-64 system call compatibility layer.
 *
 * A Linux program (static or static-PIE, e.g. built with musl) executes the real `syscall`
 * instruction. The entry stub (see linux_syscall_init) builds the same TrapFrame as `int 0x80`
 * and enters proc_trap() with vector 0x81, which lands in linux_syscall() here. Linux numbers
 * are translated onto the existing process primitives (mmap/brk/futex/files/time).
 *
 * Linux file descriptors 0..2 are the console; descriptor N>=3 is the LightOS descriptor N-3.
 * Blocking calls rewind RIP by 2 (the size of `syscall`) and keep RAX untouched so the call is
 * re-issued when the thread is scheduled again, exactly like the native ABI does with `int 0x80`.
 */
#include <stdint.h>

/* ── console sink: everything a Linux program writes to fd 1/2 ───────────── */
static char     g_lcon[32768];
static uint32_t g_lcon_head=0;      /* total bytes ever written (ring: index = head % size) */
static void lx_console_put(const char* s,uint32_t n){
    for(uint32_t i=0;i<n;i++){
        char c=s[i];
        g_lcon[g_lcon_head%sizeof g_lcon]=c; g_lcon_head++;
        char b[2]={c,0}; if(c=='\n'||(c>=32&&c<127)) serial_puts(COM1,b);
    }
}

enum { LX_EPERM=1,LX_ENOENT=2,LX_EIO=5,LX_EBADF=9,LX_EAGAIN=11,LX_ENOMEM=12,LX_EFAULT=14,LX_EEXIST=17,
       LX_ENOTDIR=20,LX_EISDIR=21,LX_EINVAL=22,LX_EMFILE=24,LX_ENOTTY=25,LX_ESPIPE=29,LX_ERANGE=34,LX_ENOSYS=38 };
#define LX_ERR(e) ((uint64_t)(int64_t)-(int)(e))

struct LxTimespec { int64_t sec; int64_t nsec; };
struct LxStat {                       /* struct stat, x86-64 (144 bytes) */
    uint64_t st_dev, st_ino, st_nlink; uint32_t st_mode, st_uid, st_gid, pad0;
    uint64_t st_rdev; int64_t st_size, st_blksize, st_blocks;
    LxTimespec st_atim, st_mtim, st_ctim; int64_t unused[3];
};

static uint64_t lx_rng_state=0x9E3779B97F4A7C15ULL;
static uint64_t lx_random64(){
    uint64_t v;
    if(proc_has_rdrand() && proc_rdrand64(&v)) return v;
    uint32_t lo,hi; __asm__ volatile("rdtsc":"=a"(lo),"=d"(hi));
    lx_rng_state^=((uint64_t)hi<<32|lo)+0x9E3779B97F4A7C15ULL;
    lx_rng_state^=lx_rng_state<<13; lx_rng_state^=lx_rng_state>>7; lx_rng_state^=lx_rng_state<<17;
    return lx_rng_state*0x2545F4914F6CDD1DULL;
}

/* Run a native file syscall with a scratch frame; returns its raw result (-1 on failure). */
static uint64_t lx_native_file(Process* p,uint64_t num,uint64_t a1,uint64_t a2,uint64_t a3){
    TrapFrame tmp; memset(&tmp,0,sizeof tmp);
    if(!proc_file_syscall(p,&tmp,num,a1,a2,a3)) return (uint64_t)-1;
    return tmp.rax;
}
static inline bool lx_fd_ok(Process* p,uint64_t fd){
    return fd>=3 && fd-3<RING3_FD_COUNT && p->fds[fd-3].used;
}
static void lx_fill_stat(LxStat* st,uint32_t mode,uint64_t size,uint64_t ino){
    memset(st,0,sizeof *st);
    st->st_dev=1; st->st_ino=ino; st->st_nlink=1; st->st_mode=mode; st->st_size=(int64_t)size;
    st->st_blksize=4096; st->st_blocks=(int64_t)((size+511)/512);
}
static uint64_t lx_do_stat(Process* p,int fd,const char* path,uint64_t out){
    if(!user_range_writable(out,sizeof(LxStat))) return LX_ERR(LX_EFAULT);
    if(!path){
        if(fd<3){ lx_fill_stat((LxStat*)(uintptr_t)out,0020620,0,(uint64_t)fd+1); return 0; }
        if(!lx_fd_ok(p,(uint64_t)fd)) return LX_ERR(LX_EBADF);
        int inode=p->fds[fd-3].inode;
        lx_fill_stat((LxStat*)(uintptr_t)out,g_vfs.nodes[inode].type==VFS_DIR?040755:0100755,g_vfs.nodes[inode].size,(uint64_t)inode);
        return 0;
    }
    int inode=ring3_resolve_path(path);
    if(inode<0||inode>=CFS_MAX_INODES||!g_vfs.nodes[inode].used) return LX_ERR(LX_ENOENT);
    lx_fill_stat((LxStat*)(uintptr_t)out,g_vfs.nodes[inode].type==VFS_DIR?040755:0100755,g_vfs.nodes[inode].size,(uint64_t)inode);
    return 0;
}
static uint64_t lx_open(Process* p,uint64_t upath,uint64_t flags){
    char path[256]; if(!proc_user_string(upath,path,sizeof path)) return LX_ERR(LX_EFAULT);
    uint8_t f=0; uint32_t acc=(uint32_t)flags&3;
    if(acc==0) f=LIGHTOS_OPEN_READ; else if(acc==1) f=LIGHTOS_OPEN_WRITE; else f=LIGHTOS_OPEN_READ|LIGHTOS_OPEN_WRITE;
    if(flags&0x40)  f|=LIGHTOS_OPEN_CREATE|LIGHTOS_OPEN_WRITE;
    if(flags&0x200) f|=LIGHTOS_OPEN_TRUNC|LIGHTOS_OPEN_WRITE;
    if(flags&0x400) f|=LIGHTOS_OPEN_APPEND|LIGHTOS_OPEN_WRITE;
    /* pseudo devices */
    if(path[0]=='/'&&path[1]=='d'&&path[2]=='e'&&path[3]=='v'&&path[4]=='/') return LX_ERR(LX_ENOENT);
    int inode=ring3_resolve_path(path);
    if(inode>=0 && g_vfs.nodes[inode].type==VFS_DIR) return LX_ERR(LX_EISDIR);
    /* the native OPEN needs a user pointer: reuse the caller's string */
    uint64_t r=lx_native_file(p,SYS_OPEN,upath,f,0);
    if(r==(uint64_t)-1) return LX_ERR(inode<0?LX_ENOENT:LX_EIO);
    return r+3;
}

static uint64_t lx_sleep(TrapFrame* tf,uint64_t ms){
    /* The scheduler wakes the thread when its deadline passes (proc_run_round), so no re-issue is needed:
     * the syscall simply returns 0 once the thread runs again. */
    Process* p=g_current; UserThread* t=proc_active_thread(p);
    if(!t) return LX_ERR(LX_EINVAL);
    if(ms==0){ return 0; }
    t->deadline_ms=proc_now_ms()+ms; t->deadline_active=true; t->wait_event=false;
    tf->rax=0; proc_leave(tf,PS_BLOCKED); return 0;
}

static void lx_syscall(TrapFrame* tf){
    Process* p=g_current;
#ifdef LV_LINUXTEST
    serial_puts(COM1,"[lx] enter nr="); serial_hex(COM1,(uint32_t)tf->rax); serial_puts(COM1," rip="); serial_hex(COM1,(uint32_t)tf->rip); serial_puts(COM1,"\n");
#endif
    uint64_t nr=tf->rax,a1=tf->rdi,a2=tf->rsi,a3=tf->rdx,a4=tf->r10,a5=tf->r8,a6=tf->r9;
    (void)a6; uint64_t r=LX_ERR(LX_ENOSYS);
    switch(nr){
    case 0: { /* read */
        if(a1<3) { r=0; break; }
        if(!lx_fd_ok(p,a1)) { r=LX_ERR(LX_EBADF); break; }
        uint64_t n=lx_native_file(p,SYS_READ,a1-3,a2,a3); r=(n==(uint64_t)-1)?LX_ERR(LX_EFAULT):n; break; }
    case 1: { /* write */
        if(a1==1||a1==2){
            if(a3&&!user_range_readable(a2,a3)){ r=LX_ERR(LX_EFAULT); break; }
            lx_console_put((const char*)(uintptr_t)a2,(uint32_t)a3); r=a3; break; }
        if(a1==0){ r=LX_ERR(LX_EBADF); break; }
        if(!lx_fd_ok(p,a1)){ r=LX_ERR(LX_EBADF); break; }
        uint64_t n=lx_native_file(p,SYS_FILE_WRITE,a1-3,a2,a3); r=(n==(uint64_t)-1)?LX_ERR(LX_EIO):n; break; }
    case 2: r=lx_open(p,a1,a2); break;                      /* open */
    case 257: r=lx_open(p,a2,a3); break;                    /* openat (AT_FDCWD assumed) */
    case 3: /* close */
        if(a1<3){ r=0; break; }
        if(!lx_fd_ok(p,a1)){ r=LX_ERR(LX_EBADF); break; }
        r=(lx_native_file(p,SYS_CLOSE,a1-3,0,0)==(uint64_t)-1)?LX_ERR(LX_EIO):0; break;
    case 4: case 6: { char path[256]; r=proc_user_string(a1,path,sizeof path)?lx_do_stat(p,-1,path,a2):LX_ERR(LX_EFAULT); break; }
    case 5: r=lx_do_stat(p,(int)a1,0,a2); break;           /* fstat */
    case 262: { /* newfstatat */
        char path[256]; if(a2&&proc_user_string(a2,path,sizeof path)&&path[0]) r=lx_do_stat(p,-1,path,a3);
        else r=lx_do_stat(p,(int)a1,0,a3); break; }
    case 8: { /* lseek */
        if(a1<3){ r=LX_ERR(LX_ESPIPE); break; }
        if(!lx_fd_ok(p,a1)){ r=LX_ERR(LX_EBADF); break; }
        uint64_t n=lx_native_file(p,SYS_SEEK,a1-3,a2,a3); r=(n==(uint64_t)-1)?LX_ERR(LX_EINVAL):n; break; }
    case 20: { /* writev */
        if(!user_range_readable(a2,a3*16)){ r=LX_ERR(LX_EFAULT); break; }
        uint64_t total=0; const uint64_t* iov=(const uint64_t*)(uintptr_t)a2;
        for(uint64_t i=0;i<a3;i++){
            uint64_t base=iov[i*2],len=iov[i*2+1]; if(!len) continue;
            if(!user_range_readable(base,len)){ total=LX_ERR(LX_EFAULT); break; }
            if(a1==1||a1==2) lx_console_put((const char*)(uintptr_t)base,(uint32_t)len);
            else if(lx_fd_ok(p,a1)){ uint64_t n=lx_native_file(p,SYS_FILE_WRITE,a1-3,base,len); if(n==(uint64_t)-1){ total=LX_ERR(LX_EIO); break; } total+=n; continue; }
            else { total=LX_ERR(LX_EBADF); break; }
            total+=len;
        }
        r=total; break; }
    case 19: { /* readv */
        if(!user_range_readable(a2,a3*16)){ r=LX_ERR(LX_EFAULT); break; }
        uint64_t total=0; const uint64_t* iov=(const uint64_t*)(uintptr_t)a2;
        for(uint64_t i=0;i<a3;i++){
            uint64_t base=iov[i*2],len=iov[i*2+1]; if(!len) continue;
            if(a1<3) break;
            if(!lx_fd_ok(p,a1)){ total=LX_ERR(LX_EBADF); break; }
            uint64_t n=lx_native_file(p,SYS_READ,a1-3,base,len); if(n==(uint64_t)-1){ total=LX_ERR(LX_EFAULT); break; }
            total+=n; if(n<len) break;
        }
        r=total; break; }
    case 9: { /* mmap(addr,len,prot,flags,fd,off) */
        uint64_t len=a2,prot=a3,flags=a4; int64_t fd=(int64_t)a5;
        if(!len){ r=LX_ERR(LX_EINVAL); break; }
        if(flags&0x10){ r=LX_ERR(LX_ENOMEM); break; }   /* MAP_FIXED unsupported */
        uint8_t perm=0; if(prot&1) perm|=USER_PAGE_READ; if(prot&2) perm|=USER_PAGE_WRITE; if(prot&4) perm|=USER_PAGE_EXEC;
        uint64_t base;
        if(flags&0x20){ base=proc_mmap(p,len); if(base&&perm!=(USER_PAGE_READ|USER_PAGE_WRITE)) (void)proc_mprotect(p,base,len,perm); }
        else {
            if(fd<3||!lx_fd_ok(p,(uint64_t)fd)){ r=LX_ERR(LX_EBADF); break; }
            base=proc_mmap(p,len);                       /* private file mapping: copy the bytes in */
            if(base){
                int inode=p->fds[fd-3].inode; uint64_t off=a6,size=g_vfs.nodes[inode].size;
                if(off<size){ uint64_t n=size-off; if(n>len) n=len;
                    const uint8_t* src=(const uint8_t*)g_vfs.GetData(inode)+off;
                    (void)proc_copy_to_address_space(p,base,src,n); }
                if(perm!=(USER_PAGE_READ|USER_PAGE_WRITE)) (void)proc_mprotect(p,base,len,perm);
            }
        }
        r=base?base:LX_ERR(LX_ENOMEM); break; }
    case 10: { uint8_t perm=0; if(a3&1) perm|=USER_PAGE_READ; if(a3&2) perm|=USER_PAGE_WRITE; if(a3&4) perm|=USER_PAGE_EXEC;
        r=proc_mprotect(p,a1,a2,perm)?0:LX_ERR(LX_ENOMEM); break; }
    case 11: r=proc_munmap(p,a1,a2)?0:LX_ERR(LX_EINVAL); break;
    case 12: r=proc_set_brk(p,a1); break;
    case 28: case 25+1000: r=0; break;                      /* madvise */
    case 13: case 14: case 131: r=0; break;                 /* sigaction / sigprocmask / sigaltstack */
    case 16: r=LX_ERR(LX_ENOTTY); break;                    /* ioctl: not a tty */
    case 21: { char path[256]; if(!proc_user_string(a1,path,sizeof path)){ r=LX_ERR(LX_EFAULT); break; }
        int inode=ring3_resolve_path(path); r=(inode>=0)?0:LX_ERR(LX_ENOENT); break; }
    case 24: tf->rax=0; proc_leave(tf,PS_READY); return;   /* sched_yield */
    case 35: { /* nanosleep */
        if(!user_range_readable(a1,16)){ r=LX_ERR(LX_EFAULT); break; }
        const LxTimespec* ts=(const LxTimespec*)(uintptr_t)a1;
        uint64_t ms=(uint64_t)ts->sec*1000ULL+(uint64_t)ts->nsec/1000000ULL; if(!ms&&ts->nsec) ms=1;
        r=lx_sleep(tf,ms); if(r==0&&a2&&user_range_writable(a2,16)){ ((LxTimespec*)(uintptr_t)a2)->sec=0; ((LxTimespec*)(uintptr_t)a2)->nsec=0; }
        break; }
    case 230: { /* clock_nanosleep(clk,flags,req,rem) */
        if(!user_range_readable(a3,16)){ r=LX_ERR(LX_EFAULT); break; }
        const LxTimespec* ts=(const LxTimespec*)(uintptr_t)a3;
        uint64_t ms=(uint64_t)ts->sec*1000ULL+(uint64_t)ts->nsec/1000000ULL;
        if(a2&1){ uint64_t now=(a1==0)?rtc_unix_seconds()*1000ULL+proc_now_ms()%1000:proc_now_ms(); ms=ms>now?ms-now:0; }
        r=lx_sleep(tf,ms); break; }
    case 39: case 110: r=(nr==39)?(uint64_t)p->pid:1; break;  /* getpid / getppid */
    case 186: { UserThread* t=proc_active_thread(p); r=t?(uint64_t)t->tid:(uint64_t)p->pid; break; }
    case 102: case 104: case 107: case 108: r=0; break;     /* get{u,g,eu,eg}id */
    case 60: case 231: p->state=PS_ZOMBIE; proc_leave(tf,PS_ZOMBIE); return;   /* exit / exit_group */
    case 63: { /* uname */
        if(!user_range_writable(a1,65*6)){ r=LX_ERR(LX_EFAULT); break; }
        char* u=(char*)(uintptr_t)a1; memset(u,0,65*6);
        const char* f[6]={"Linux","lightvien","6.1.0-lightvien","#1 Lightvien","x86_64","(none)"};
        for(int i=0;i<6;i++){ for(int k=0;f[i][k];k++) u[i*65+k]=f[i][k]; }
        r=0; break; }
    case 72: r=0; break;                                    /* fcntl */
    case 79: { if(!user_range_writable(a1,2)||a2<2){ r=LX_ERR(LX_ERANGE); break; } ((char*)(uintptr_t)a1)[0]='/'; ((char*)(uintptr_t)a1)[1]=0; r=2; break; }
    case 80: r=0; break;                                    /* chdir */
    case 89: r=LX_ERR(LX_EINVAL); break;                    /* readlink */
    case 96: { /* gettimeofday */
        if(a1){ if(!user_range_writable(a1,16)){ r=LX_ERR(LX_EFAULT); break; }
            ((int64_t*)(uintptr_t)a1)[0]=(int64_t)rtc_unix_seconds(); ((int64_t*)(uintptr_t)a1)[1]=(int64_t)(proc_now_ms()%1000)*1000; }
        r=0; break; }
    case 201: { uint64_t t=rtc_unix_seconds(); if(a1&&user_range_writable(a1,8)) *(uint64_t*)(uintptr_t)a1=t; r=t; break; }
    case 228: case 229: { /* clock_gettime / clock_getres */
        if(!user_range_writable(a2,16)){ r=LX_ERR(LX_EFAULT); break; }
        LxTimespec* ts=(LxTimespec*)(uintptr_t)a2;
        if(nr==229){ ts->sec=0; ts->nsec=1000000; r=0; break; }
        if(a1==0){ ts->sec=(int64_t)rtc_unix_seconds(); ts->nsec=(int64_t)(proc_now_ms()%1000)*1000000; }
        else { uint64_t ms=proc_now_ms(); ts->sec=(int64_t)(ms/1000); ts->nsec=(int64_t)(ms%1000)*1000000; }
        r=0; break; }
    case 158: { /* arch_prctl */
        UserThread* t=proc_active_thread(p);
        if(a1==0x1002){ if(!t){ r=LX_ERR(LX_EINVAL); break; } t->fs_base=a2; proc_write_msr(0xC0000100u,a2); r=0; }
        else if(a1==0x1003){ if(!user_range_writable(a2,8)){ r=LX_ERR(LX_EFAULT); break; } *(uint64_t*)(uintptr_t)a2=proc_read_msr(0xC0000100u); r=0; }
        else r=LX_ERR(LX_EINVAL);
        break; }
    case 218: { UserThread* t=proc_active_thread(p); r=t?(uint64_t)t->tid:(uint64_t)p->pid; break; }  /* set_tid_address */
    case 273: r=0; break;                                   /* set_robust_list */
    case 334: r=LX_ERR(LX_ENOSYS); break;                   /* rseq */
    case 97: case 302: { /* getrlimit / prlimit64: report "unlimited" except the stack */
        uint64_t out=(nr==97)?a2:a4; if(out){ if(!user_range_writable(out,16)){ r=LX_ERR(LX_EFAULT); break; }
            ((uint64_t*)(uintptr_t)out)[0]=~0ULL; ((uint64_t*)(uintptr_t)out)[1]=~0ULL; }
        r=0; break; }
    case 318: { /* getrandom */
        if(!user_range_writable(a1,a2)){ r=LX_ERR(LX_EFAULT); break; }
        uint8_t* b=(uint8_t*)(uintptr_t)a1; for(uint64_t i=0;i<a2;){ uint64_t v=lx_random64(); for(int k=0;k<8&&i<a2;k++,i++){ b[i]=(uint8_t)v; v>>=8; } }
        r=a2; break; }
    case 202: { /* futex */
        uint32_t op=(uint32_t)(a2&127);
        UserThread* t=proc_active_thread(p);
        if(op==0||op==9){                                    /* WAIT / WAIT_BITSET */
            if(!t||(a1&3)||!user_range_readable(a1,4)){ r=LX_ERR(LX_EFAULT); break; }
            if(__atomic_load_n((uint32_t*)(uintptr_t)a1,__ATOMIC_SEQ_CST)!=(uint32_t)a3){ r=LX_ERR(LX_EAGAIN); break; }
            t->wait_futex=proc_futex_key(p,a1); if(!t->wait_futex){ r=LX_ERR(LX_EFAULT); break; }
            t->wait_event=false; t->wait_tid=0; tf->rax=0; proc_leave(tf,PS_BLOCKED); return;
        }
        if(op==1||op==10){                                   /* WAKE / WAKE_BITSET */
            if((a1&3)||!user_range_readable(a1,4)){ r=LX_ERR(LX_EFAULT); break; }
            uint64_t key=proc_futex_key(p,a1),woke=0;
            for(int pi=0;pi<PROC_MAX&&woke<a3;pi++){ Process* o=&g_procs[pi]; if(o->state==PS_FREE) continue;
                for(int i=0;i<USER_THREAD_MAX&&woke<a3;i++){ UserThread* th=&o->threads[i];
                    if(th->state==UTH_BLOCKED&&th->wait_futex==key){ th->wait_futex=0; th->state=UTH_READY; woke++; } }
                proc_refresh_state(o); }
            r=woke; break;
        }
        r=LX_ERR(LX_ENOSYS); break; }
    default: break;
    }
#ifdef LV_LINUXTEST
    serial_puts(COM1,"[lx] nr="); serial_hex(COM1,(uint32_t)nr); serial_puts(COM1," -> "); serial_hex(COM1,(uint32_t)r); serial_puts(COM1,"\n");
#endif
    tf->rax=r;
}

/* ── syscall entry ──────────────────────────────────────────────────────── */
extern "C" uint64_t g_lx_user_rsp;
extern "C" uint64_t g_lx_kstack_top;
uint64_t g_lx_user_rsp=0, g_lx_kstack_top=0;
extern "C" void lx_syscall_entry();
__asm__(
    ".global lx_syscall_entry\n"
    "lx_syscall_entry:\n"
    "   movq %rsp, g_lx_user_rsp(%rip)\n"      /* IF is masked by SFMASK, single CPU: safe */
    "   movq g_lx_kstack_top(%rip), %rsp\n"
    "   pushq $0x23\n"                          /* SS  (user data) */
    "   pushq g_lx_user_rsp(%rip)\n"            /* RSP */
    "   pushq %r11\n"                           /* RFLAGS (saved by SYSCALL) */
    "   pushq $0x1B\n"                          /* CS  (user code) */
    "   pushq %rcx\n"                           /* RIP (saved by SYSCALL) */
    "   pushq $0x81\n"                          /* vector: Linux syscall */
    "   jmp trap_common\n"
);
static void linux_syscall_init(uint64_t ring0_stack_top){
    g_lx_kstack_top=ring0_stack_top;
    proc_write_msr(0xC0000080u,proc_read_msr(0xC0000080u)|1ULL);               /* EFER.SCE */
    proc_write_msr(0xC0000081u,((uint64_t)0x08<<32)|((uint64_t)0x10<<48));     /* STAR: kernel CS=0x08, SS=0x10 */
    proc_write_msr(0xC0000082u,(uint64_t)(uintptr_t)lx_syscall_entry);         /* LSTAR */
    proc_write_msr(0xC0000084u,0x200|0x100|0x400);                             /* SFMASK: IF, TF, DF */
}
#endif
