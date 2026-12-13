# LightOS multitasking: apps as separate programs

Until now LightOS ran one Ring 3 ELF at a time and every real application was a
C++ object linked into `kernel.bin`. This change adds a real process model.

## What you get

* **Every app is its own ELF file** with its own address space (own page tables,
  own physical frames). A crash (page fault etc.) kills only that process.
* **Preemptive scheduling.** The PIT runs at 200 Hz (IRQ0). If a tick lands while a
  process is in Ring 3 the process is preempted, so a process that never yields
  (see the *Preempt* demo) cannot freeze the desktop.
* **Apps are files on disk.** At boot, each GRUB module is installed as
  `/Apps/<Name>/<Name>.elf` in CandleFS. The file explorer shows exactly what is on
  disk, and opening a `.elf` there starts it as a new process. Files are only
  rewritten when their content changed, so later boots load apps from disk.
* **Desktop integration.** A process creates a window and draws into a pixel
  surface it owns; the kernel blits it into a normal compositor window (title bar,
  drag, resize, minimize, taskbar, focus). Keyboard and mouse arrive as events.

## Programs shipped as ELFs

| App | What it shows |
|---|---|
| `Calculator` | window + mouse + keyboard events, blocks while idle (0% CPU) |
| `Preempt` | busy-loops forever without yielding; proves preemption |
| `TaskMonitor` | live process table via `SYS_PROC_LIST` (CPU %, memory, state) |
| `FPUStateDemo` | checks SSE state across yields |
| `ThreadDemo` | creates/joins two Ring 3 threads and checks futex mutex + per-thread FS base |

The old built-in apps (Notepad, Paint, Files, ...) still live in the kernel; the
same pattern can be used to move them out one by one.

## Writing an app

```c
#include "../liblightos/gfx.h"
void _start(void){
    lo_surface s = lo_window(300, 200, "Hello");
    lo_rect(&s, 0, 0, s.w, s.h, 0x203040);
    lo_text(&s, 10, 10, "my own process", 0xFFFFFF);
    lightos_win_present();
    for(;;){
        lightos_event ev;
        if(lightos_event_wait(&ev, -1)){          /* sleeps until input */
            if(ev.type == LIGHTOS_EVT_KEY) { /* ev.a = code point */ }
            if(ev.type == LIGHTOS_EVT_MOUSE_DOWN) { /* ev.a, ev.b = x, y */ }
        }
    }
}
```

1. Put `myapp_app.c` in `userland/apps/`, add it to the loop in `build.sh` step 6.
2. Add `module /system/apps/myapp.elf MyApp` to `grub.cfg`
   (`autostart` = also start at desktop, `run-once` = headless self-test, not installed).
3. Pass the `.elf` to `tools/make_disk_image.sh` in `build.sh` (already done for the demos).

### Syscalls (`userland/liblightos/syscall.h`)

`YIELD, SLEEP_MS, GETPID, GETTID, THREAD_CREATE, THREAD_JOIN, THREAD_EXIT,
FUTEX_WAIT, FUTEX_WAKE, TLS_SET, TLS_GET, TIME_MS, WIN_CREATE, WIN_PRESENT, WIN_TITLE, EVENT_WAIT,
SPAWN(path, argv), PROC_LIST` plus file I/O (`open/read/write/seek/close`), metadata
and directory listing, and path mutation (`mkdir/unlink/rmdir/rename`).
User threads share their process address space; each has a separate register/FPU
context and a 64 KiB stack. Static `PT_TLS` data is separately copied for each
thread and user ELFs use the local-exec TLS model. Futexes on ordinary pages
remain process-private; explicitly shared pages use physical-frame keys so a
different process can wake waiters. The mutex and condition-variable helpers
sleep/wake through futexes, but do not provide
priority inheritance, robust owner recovery, dynamic TLS, or a pthread ABI.
Futex waits return successfully after a wake without rechecking the word in the
kernel; callers must handle spurious wakes and recheck their condition. Sleep,
event-wait and join calls retry their syscall after waking so they can recheck
their completion condition. The condition-variable broadcast helper wakes all
matching waiters across the process table, including waiters on shared pages.
`lightos_spawnve` copies NULL-terminated argv/envp vectors of up to eight
strings each (each under 256 bytes) and builds an `argc`/`argv`/`envp` startup
stack with a 16-byte-aligned initial RSP. The auxiliary vector includes common
ELF header/entry, page-size, identity and secure-mode fields; `AT_RANDOM` is
added only when the CPU advertises RDRAND and both hardware reads succeed. This is not a complete
dynamic-loader ABI. `lightos_spawnv` is the no-environment convenience wrapper.

## Memory layout (identical VA in each process, different physical frames)

```
0x0000008000000000-+16 MiB  ELF image (text R-X, data/bss RW-, never W+X)
+16 MiB..+20 MiB            window surface (created by WIN_CREATE)
+20 MiB..+32 MiB            SYS_BRK heap (12 MiB max)
+32 MiB..stack              anonymous SYS_MMAP arena (extends to near 8 GiB)
top 64 KiB                   stack, with a guard page below
```

This sparse 8 GiB process range is in PML4 slot 1, separate from the kernel's low
identity map. User PD/PT pages and per-page metadata are allocated on demand.
Anonymous mappings reserve private RW/NX virtual ranges. Zero-filled physical
pages are allocated on first user access; a page fault maps the page and retries
the instruction. `lightos_mprotect` can set none, read, read/write or
read/execute on anonymous mappings and rejects writable-executable pages.
Read-only private CandleFS file backing and explicit anonymous shared-memory
objects are supported; copy-on-write and shared file mappings are not. Shared
objects are lazy and capped at 4 MiB each, eight globally. File descriptors are private to each process,
with LightOS-specific file metadata (`stat`/`fstat`) and at most 16 directory
entries per listing call.
`lightos_mmap_file(fd, length, offset)` reserves a read-only private view of
an open file descriptor; `lightos_mmap_file_exec` requests a read/execute view
for a future user-mode ELF loader. Both load CandleFS blocks on first access;
mapped inodes are pinned against writes and deletion. They are limited to
existing files, aligned offsets and
CandleFS's 256 KiB maximum file size. This demand-paging path is present in
source but is not yet verified by a build and boot in this environment.

## Files

| File | Role |
|---|---|
| `kernel/proc.h` | process table, address spaces, ELF loader, scheduler, syscalls, app installer |
| `kernel/ring3.h` | IDT/TSS/GDT, unified trap stub (syscall + timer), file syscalls |
| `apps/procwindow.h` | compositor window that shows a process's surface; keeps windows in sync |
| `userland/liblightos/` | syscall wrappers, 8x8 font, software drawing helpers |
| `tools/test_qemu.sh` | builds a test ISO (`NOBOOT=1` to only build it) |

## Known limits

* Max 8 processes, one window each, windows up to 1000x680.
* The kernel itself is not preemptible (only Ring 3 is), like early Unix.
* x87/MMX/SSE state is saved on trap entry and restored on return. Every user
  thread has a separate 512-byte FXSAVE image; user ELFs are built with SSE2
  enabled. `FPUStateDemo` checks XMM preservation across yields and `ThreadDemo`
  exercises thread creation, join, futex mutex, and FS-base isolation. Neither demo has been run in a
  booted LightOS in this environment.
* `SYS_BRK` and anonymous `mmap` provide a bounded 8 GiB virtual range backed
  by sparse page tables. Anonymous pages, read-only private CandleFS file
  mappings and shared-object pages are committed on first access. POSIX-compatible descriptor
  semantics, file-backed protection changes, writable file mappings, general POSIX shared-memory
  semantics and dynamically growing user stacks are not implemented, so this is
  not yet sufficient to run Chromium.
* CandleFS limits still apply: 16 entries per folder, 128 inodes, 256 KiB per file.
* The legacy 18.2 Hz "game tick" is now derived from the 200 Hz IRQ counter.
