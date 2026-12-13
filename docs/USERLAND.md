# LightOS user programs

LightOS 3 loads standalone ELF64 programs as separate Ring 3 processes. The
current process manager, preemptive timer switching, window/event API, file
syscalls, and process limits are documented in [MULTITASKING.md](MULTITASKING.md).
The syscall numbers and freestanding wrappers are in
`userland/liblightos/syscall.h`; the kernel implementation is in
`kernel/proc.h` and `kernel/ring3.h`.

## Memory

Each process has a private sparse 8 GiB virtual range in PML4 slot 1: a 16 MiB ELF
image range, up to 4 MiB for one window surface, a 12 MiB `SYS_BRK` heap, and a
separate anonymous mapping arena extending to the 64 KiB stack and guard near
the 8 GiB limit. `lightos_brk(0)` queries the heap end;
`lightos_mmap` reserves zero-filled private pages on demand and
`lightos_munmap` releases a page-aligned range. First access commits a physical
page and retries the faulting instruction. `lightos_mprotect` changes page
permissions within anonymous mapping regions (none, read, read/write or
read/execute); write/execute combinations are rejected. `lightos_mmap_file(fd, length,
offset)` provides an aligned, read-only private mapping from an open CandleFS
file; `lightos_mmap_file_exec` creates a read/execute view for a user loader.
Both load on first access and pin the file against writes or removal while
mapped. These APIs are limited to existing files and CandleFS's 256 KiB file
maximum. File-backed `mprotect`, copy-on-write, writable/shared file maps, POSIX descriptors and a
dynamic loader are not implemented. The page-fault and file-map paths have not
yet been verified by a build and boot in this environment, and the memory
manager is still not Chromium-ready.

## Current ABI

The C header exposes console output, up to 128 per-process VFS file descriptors
with read/write/create/seek/close, `stat`/`fstat` metadata, bounded directory
enumeration, and absolute-path `mkdir`, `unlink`, empty-directory `rmdir` and
`rename`; process sleep/yield/time, path-based spawn with up to eight copied
arguments and eight environment strings, process listing, window creation/presentation,
input-event waiting, `brk`, and anonymous `mmap`/`munmap`. The freestanding
`userland/liblightos/stdlib.h` and `stdlib.c` provide a small
`malloc`/`calloc`/`realloc`/`free` layer protected by a futex mutex;
allocations at least 64 KiB use the mapping arena, and `MallocDemo` is installed
as a selectable app. The thread API currently provides create/join/exit,
process-private futexes plus cross-process futex keys for explicitly shared
pages, a blocking mutex, a sequence-based condition variable, and
per-thread local-exec TLS from ELF `PT_TLS`, but no dynamic TLS or robust owner
recovery. This is not a complete or hardened
libc/pthread implementation. It is a LightOS-specific ABI, not Linux or POSIX.
The process limit is 8; files are limited by CandleFS to 256 KiB and
each directory has 16 entries. User ELFs use the large code model and SSE2; the
trap/switch path saves and restores each thread's x87/MMX/SSE state.

`userland/liblightos/elf_loader.h` exposes a first-stage loader for self-contained
x86-64 `ET_DYN` modules. It handles `PT_LOAD`, `PT_DYNAMIC`, relative and
local-symbol RELA relocations (with SysV or GNU hash bounds), packed relative
`DT_RELR`, standard and PLT RELA tables, W^X page permissions and module
init/fini arrays. It rejects dependencies
(`DT_NEEDED`), unresolved strong symbols and dynamic TLS. This is not a
general dynamic linker and cannot load Chromium or its shared libraries yet.
The loader is included in the sample C app link step, but has not been compiled
or run in a booted system in this environment.

The kernel process loader accepts fixed-base, self-contained `ET_DYN` executables
with only symbol-free `R_X86_64_RELATIVE` RELA/RELR entries. It rejects
`PT_INTERP`, `DT_NEEDED`, PLT and other relocation types; this does not run
ordinary dynamically linked Chromium binaries.

`userland/liblightos/time_compat.h` provides namespaced `clock_gettime`-style,
`gettimeofday`-style and `nanosleep`-style helpers. Monotonic time uses the PIT
tick; wall time comes from CMOS RTC and has one-second resolution. This is not
a full libc time implementation and does not define timezone or signal behavior.

`userland/liblightos/mman_compat.h` maps anonymous private memory and read-only
private file mappings onto LightOS VM syscalls. Shared mappings use a
LightOS-created handle (passed through the `fd` argument) and are inherited by
child processes from `lightos_spawn`. Objects are capped at 4 MiB, with eight
system-wide; writable file mappings, fixed addresses, and POSIX signal behavior
are unavailable. The shim accepts `MAP_SHARED` and
`MAP_SHARED|MAP_ANONYMOUS` spellings when `fd` contains that LightOS handle;
there is no POSIX `shm_open`. Cross-process futex wakeups work on shared object
pages. This is a LightOS porting shim, not the full POSIX ABI.

`build.sh` builds the example programs separately from `kernel.bin`. GRUB
modules install selectable apps under `/Apps`; the file explorer can launch
those ELF files. The `HeapDemo` app exercises allocation, memory writes, and
release through `SYS_BRK`; `MallocDemo` exercises the allocator wrappers.
`FPUStateDemo` exercises per-thread SSE preservation across repeated yields;
`ThreadDemo` exercises create/join, futex mutex, and FS-base isolation.
