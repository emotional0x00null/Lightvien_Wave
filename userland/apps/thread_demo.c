/* Ring 3 thread, futex, and static TLS checks. */
#include "../liblightos/syscall.h"
#include "../liblightos/thread.h"

static lightos_mutex counter_lock=LIGHTOS_MUTEX_INITIALIZER;
static volatile int counter;
static volatile int tls_failures;
static __thread volatile int thread_tls_marker;
static void* thread_tls_bases[3];

static void worker(void* unused){
    int index=(int)(intptr_t)unused;
    thread_tls_marker=0x52494E33+index;
    thread_tls_bases[index]=lightos_tls_get();
    if(!thread_tls_bases[index] || thread_tls_marker!=0x52494E33+index)
        __atomic_add_fetch(&tls_failures,1,__ATOMIC_RELAXED);
    for(int i=0;i<100;i++){
        lightos_mutex_lock(&counter_lock);
        counter++;
        lightos_mutex_unlock(&counter_lock);
        lightos_yield();
        if(lightos_tls_get()!=thread_tls_bases[index] ||
           thread_tls_marker!=0x52494E33+index)
            __atomic_add_fetch(&tls_failures,1,__ATOMIC_RELAXED);
    }
}

void _start(void){
    static const char ok[]="ThreadDemo: threads, futex mutex, FS TLS passed.\n";
    static const char fail[]="ThreadDemo: thread/futex/TLS check failed.\n";
    thread_tls_marker=0x4D41494E;
    thread_tls_bases[0]=lightos_tls_get();
    if(!thread_tls_bases[0] || thread_tls_marker!=0x4D41494E){
        (void)lightos_console_write(fail,sizeof(fail)-1);
        lightos_exit(1);
    }
    long a=lightos_thread_create(worker,(void*)(intptr_t)1);
    long b=lightos_thread_create(worker,(void*)(intptr_t)2);
    if(a<0 || b<0 || lightos_thread_join(a)<0 || lightos_thread_join(b)<0 ||
       counter!=200 || tls_failures || thread_tls_marker!=0x4D41494E ||
       lightos_tls_get()!=thread_tls_bases[0] ||
       thread_tls_bases[0]==thread_tls_bases[1] ||
       thread_tls_bases[0]==thread_tls_bases[2] ||
       thread_tls_bases[1]==thread_tls_bases[2]){
        (void)lightos_console_write(fail,sizeof(fail)-1);
        lightos_exit(1);
    }
    (void)lightos_console_write(ok,sizeof(ok)-1);
    lightos_exit(0);
}
