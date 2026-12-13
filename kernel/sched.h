/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_SCHED_H
#define LIGHTOS_SCHED_H
/*
 * kernel/sched.h — LightOS'un ilk thread scheduler'ı (roadmap madde 2'nin
 * ilk, gerçek ve derlenebilir parçası).
 * ============================================================================
 * KAPSAM VE DÜRÜST SINIRLAR:
 *
 *   Bu KOOPERATİF (cooperative) bir scheduler'dır, TIMER-TABANLI (preemptive)
 *   DEĞİLDİR. Bir thread kendi isteğiyle scheduler_yield() çağırmadığı sürece
 *   CPU'yu bırakmaz. Gerçek bir preemptive scheduler, PIT'i (Programmable
 *   Interval Timer) programlayıp IRQ0'ı (vektör 0x20) unmask edip timer
 *   kesmesinde context-switch yapmayı gerektirir — bu da IDT/PIC/interrupt
 *   dönüş yolunu değiştiren, yanlış yapılırsa gerçek donanımda sessizce
 *   triple-fault'a yol açabilecek bir değişikliktir. Bu geliştirme ortamında
 *   QEMU/gerçek donanımda boot-test YAPAMIYORUM (yalnızca derleme/link
 *   doğrulaması yapabiliyorum) — bu yüzden önce daha güvenli, interrupt'a
 *   dokunmayan bu temeli kurdum. Preemptive timer kesmesi bir SONRAKİ adımdır.
 *
 *   Bu dosya şunu KANITLAR: birden fazla thread, her biri kendi yığınında
 *   (stack), register state'i gerçekten kaydedilip/geri yüklenerek dönüşümlü
 *   çalışabiliyor (run_scheduler_proof()'un serial log çıktısındaki
 *   iç içe geçmiş "tick" sırası buna kanıttır — sıralı/run-to-completion
 *   olsaydı A'nın 3 tick'i art arda, sonra B'ninkiler gelirdi).
 *
 *   Context switch, standart x86-64 callee-saved register + rsp takası
 *   yöntemidir (thread_switch): tıpkı kernel/ring3.h'deki
 *   ring3_return_to_kernel/enter_ring3_with'in kullandığı "RSP + callee-saved
 *   register'ları kaydet/geri yükle" fikrinin genel amaçlı, N-thread'li hali.
 */
#include <stdint.h>
#include "../drivers/serial.h"

enum ThreadState : uint8_t {
    THREAD_UNUSED  = 0,
    THREAD_READY   = 1,
    THREAD_RUNNING = 2,
    THREAD_DONE    = 3,
};

struct Thread {
    uint64_t rsp;        /* thread çalışmıyorken: kaydedilmiş stack pointer */
    void (*entry)();     /* ilk çalıştırmada thread_trampoline'ın çağıracağı fonksiyon */
    uint8_t state;
};

static const int      SCHED_MAX_THREADS = 8;
static const uint32_t SCHED_STACK_SIZE  = 16384; /* thread başına 16 KiB yığın */

static Thread   g_sched_threads[SCHED_MAX_THREADS];
static int      g_sched_count         = 0;
static int      g_sched_current       = 0;
static Thread*  g_sched_current_thread = nullptr;
alignas(16) static uint8_t g_sched_stacks[SCHED_MAX_THREADS][SCHED_STACK_SIZE];

/* ── Çekirdek context switch ──
 * rdi = &eski_thread->rsp (buraya mevcut rsp kaydedilir)
 * rsi = yeni_thread->rsp  (buradan rsp yüklenir)
 * Callee-saved register'ları (rbp,rbx,r12-r15) çağıranın yığınına push'lar,
 * rsp'yi değiştirir, yeni yığından aynı register'ları pop'lar, ret eder.
 * "ret" ile atlanan adres: ya bu thread'in daha önce yield ederken bıraktığı
 * yer, ya da ilk çalıştırmaysa thread_create()'in yığına koyduğu
 * thread_trampoline adresi. */
extern "C" __attribute__((naked)) void thread_switch(uint64_t* old_rsp_slot, uint64_t new_rsp){
    __asm__ volatile(
        "push %rbp\n"
        "push %rbx\n"
        "push %r12\n"
        "push %r13\n"
        "push %r14\n"
        "push %r15\n"
        "movq %rsp, (%rdi)\n"
        "movq %rsi, %rsp\n"
        "pop %r15\n"
        "pop %r14\n"
        "pop %r13\n"
        "pop %r12\n"
        "pop %rbx\n"
        "pop %rbp\n"
        "ret\n"
    );
}

static void thread_exit();

/* Her thread ilk kez çalıştığında buraya "ret" ile düşer (gerçek bir 'call'
 * olmadığı için normal bir fonksiyon gibi girilir, ama yığın thread_create()
 * tarafından öyle hazırlanmıştır ki bu bir sorun değildir). */
static void thread_trampoline(){
    Thread* t = g_sched_current_thread;
    if(t && t->entry) t->entry();
    thread_exit();
}

static void scheduler_init(){
    for(int i=0;i<SCHED_MAX_THREADS;i++){
        g_sched_threads[i].state = THREAD_UNUSED;
        g_sched_threads[i].entry = nullptr;
        g_sched_threads[i].rsp   = 0;
    }
    /* index 0 = scheduler_init()'i çağıran mevcut bağlam (ör. start_shell).
     * Gerçek bir stack kurulumuna gerek yok: zaten çalışıyor. */
    g_sched_threads[0].state = THREAD_RUNNING;
    g_sched_count = 1;
    g_sched_current = 0;
    g_sched_current_thread = &g_sched_threads[0];
}

/* Yeni bir kooperatif kernel thread'i kaydet. İlk "ret" ile thread_trampoline'a
 * düşecek şekilde yığını elle kurar (bkz. dosya başındaki push/pop sırası). */
static bool thread_create(void (*entry)()){
    if(g_sched_count>=SCHED_MAX_THREADS || !entry) return false;
    int idx = g_sched_count++;
    uint8_t* top = g_sched_stacks[idx] + SCHED_STACK_SIZE;
    uint64_t* sp = (uint64_t*)(void*)top;
    *(--sp) = (uint64_t)(uintptr_t)&thread_trampoline; /* 'ret' hedefi */
    *(--sp) = 0; /* rbp */
    *(--sp) = 0; /* rbx */
    *(--sp) = 0; /* r12 */
    *(--sp) = 0; /* r13 */
    *(--sp) = 0; /* r14 */
    *(--sp) = 0; /* r15 */
    g_sched_threads[idx].rsp   = (uint64_t)(uintptr_t)sp;
    g_sched_threads[idx].entry = entry;
    g_sched_threads[idx].state = THREAD_READY;
    return true;
}

static bool scheduler_has_runnable_worker(){
    for(int i=1;i<g_sched_count;i++)
        if(g_sched_threads[i].state==THREAD_READY || g_sched_threads[i].state==THREAD_RUNNING)
            return true;
    return false;
}

/* Sıradaki çalıştırılabilir thread'e (round-robin) geç. Kimse yoksa (ya da
 * tek çalıştırılabilir olan çağıran thread'in kendisiyse) hiçbir şey yapmadan
 * döner — bu yüzden preemptive olmayan bir scheduler'da sonsuz döngüye
 * girmez, sadece "bu sefer kimseye devredemedim" anlamına gelir. */
static void scheduler_yield(){
    if(g_sched_count<=1) return;
    int next=g_sched_current;
    for(int i=0;i<g_sched_count;i++){
        next=(next+1)%g_sched_count;
        if(g_sched_threads[next].state==THREAD_READY || g_sched_threads[next].state==THREAD_RUNNING)
            break;
    }
    if(next==g_sched_current) return;

    Thread* old = &g_sched_threads[g_sched_current];
    Thread* nw  = &g_sched_threads[next];
    if(old->state==THREAD_RUNNING) old->state=THREAD_READY;
    nw->state = THREAD_RUNNING;
    g_sched_current = next;
    g_sched_current_thread = nw;
    thread_switch(&old->rsp, nw->rsp);
}

/* entry() normal şekilde "return" ettiğinde thread_trampoline buraya düşer.
 * Thread'i DONE işaretleyip CPU'yu kalıcı olarak bırakır — bir daha asla
 * çalıştırılmaz. Not: index 0 (ana/kernel bağlamı) hiçbir zaman thread_exit()
 * çağırmamalıdır; o scheduler'ı süren taraftır, scheduler'ın bir "ürünü" değil. */
static void thread_exit(){
    g_sched_current_thread->state = THREAD_DONE;
    for(;;) scheduler_yield();
}

/* ── Kanıt: 3 kooperatif thread, iç içe geçmiş şekilde çalışır ──
 * start_shell()'in başında, GUI hiçbir şeyi etkilemeden çağrılır; sonucu
 * yalnızca serial log'a yazar. Log'daki A/B/C tick sırasına bakarak gerçek
 * context-switch olup olmadığı doğrulanabilir (sıralı çalışsaydı
 * "A0 A1 A2 B0 B1 B2 C0 C1 C2" olurdu; kooperatif round-robin ile
 * "A0 B0 C0 A1 B1 C1 A2 B2 C2" olmalı). */
static void sched_demo_thread_a(){
    for(int i=0;i<3;i++){
        serial_puts(COM1,"sched: thread A tick "); serial_hex(COM1,(uint32_t)i); serial_puts(COM1,"\n");
        scheduler_yield();
    }
}
static void sched_demo_thread_b(){
    for(int i=0;i<3;i++){
        serial_puts(COM1,"sched: thread B tick "); serial_hex(COM1,(uint32_t)i); serial_puts(COM1,"\n");
        scheduler_yield();
    }
}
static void sched_demo_thread_c(){
    for(int i=0;i<3;i++){
        serial_puts(COM1,"sched: thread C tick "); serial_hex(COM1,(uint32_t)i); serial_puts(COM1,"\n");
        scheduler_yield();
    }
}

static void run_scheduler_proof(){
    scheduler_init();
    bool ok = thread_create(sched_demo_thread_a)
            & thread_create(sched_demo_thread_b)
            & thread_create(sched_demo_thread_c);
    if(!ok){ serial_log("sched: FAILED to create demo threads"); return; }
    serial_log("sched: cooperative scheduler created 3 worker threads");
    while(scheduler_has_runnable_worker()) scheduler_yield();
    serial_log("sched: all demo threads finished, back on kernel/boot thread");
}

#endif
