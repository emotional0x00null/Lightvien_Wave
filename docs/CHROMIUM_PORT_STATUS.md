# Chromium port status

LightOS now has separate ELF processes, preemptive Ring 3 switching, process
windows/events, VFS file calls, and a small per-process `SYS_BRK` heap. These
are useful OS foundations, but they do not make Chromium runnable yet.

## Remaining blockers

- **Memory/runtime:** each process now has a private sparse 8 GiB high virtual range
  in its own PML4 slot, a 12 MiB `SYS_BRK` heap and a separate anonymous
  `mmap`/`munmap` arena extending toward the 8 GiB limit, plus a 64 KiB stack.
  Keeping user VAs separate from the kernel low identity map avoids aliasing
  physical memory. Page tables and per-page metadata are sparse. Anonymous
  `mmap` ranges are reserved virtually and zero-filled physical pages
  are committed on first access, including user page-fault retry. Anonymous
  regions can change permissions with `mprotect`, with W^X enforced. Process file
  descriptors now have independent per-process tables (128 open
  file slots per process), with LightOS-specific `stat`, `fstat` and bounded
  directory enumeration, plus path-based `mkdir`, `unlink`, empty-directory
  `rmdir` and `rename`. Child processes can receive up to eight copied argv
  and envp entries and start with an `argc`/`argv`/`envp` stack plus common ELF
  auxiliary entries; `AT_RANDOM` is included only when RDRAND is advertised
  and both hardware reads succeed.
  A complete dynamic-loader ABI and interpreter loading are still missing.
  Read-only file mapping by
  descriptor reads CandleFS data on page faults, supports read-only and
  read/execute protection, and pins mapped inodes against writes/deletion. It
  is not POSIX `mmap`, is bounded by CandleFS's 256 KiB file limit, and is unbuilt and
  unverified. There is no writable file mapping or complete dynamic loader.
  Anonymous shared objects (up to 4 MiB each, eight globally) can be inherited
  by child processes and mapped lazily. Static ELF
  `PT_TLS` is copied into each thread's mapping and the compiler uses the
  local-exec TLS model; dynamic-module TLS is not supported.
  Chromium still needs full POSIX mapping semantics, POSIX-compatible
  descriptor semantics, directory iteration/metadata behavior beyond the
  LightOS ABI, atomic rename durability guarantees, a dynamic loader, and much
  larger storage/files. Lazy page
  faults and this read-only file mapping are implemented in source but remain
  unbuilt and unverified in a booted system here.
- **CPU/threading:** x87/MMX/SSE state is saved/restored per user thread at
  traps and context switches, and user ELFs are built with SSE2 enabled. A
  small Ring 3 thread API (`create`, `join`, `exit`), process-private futexes
  and shared-page futex wakeups across processes,
  mutex, condition-variable, and FS-base helpers are implemented, with
  `ThreadDemo` exercising two workers and local-exec TLS. These are early
  foundations only: they have not been built or run here, lack dynamic TLS,
  robust cancellation and a POSIX/pthread ABI, and must not be treated as a
  Chromium-ready thread runtime. `FPUStateDemo` also
  remains unverified in a booted LightOS.
- **C/C++ platform layer:** LightOS syscalls are not POSIX. There is no complete
  libc/C++ runtime or Chromium `//base` port for files, clocks, processes,
  synchronization, dynamic TLS, crash handling, and dynamic libraries.
  Userland now has a small namespaced time shim for monotonic and RTC wall-clock
  reads plus millisecond-rounded sleep. It does not provide timezone handling,
  signal interruption or a complete POSIX clock ABI.
  A namespaced `mmap` shim now translates anonymous private mappings, read-only
  private file mappings and explicitly created shared-memory objects. Shared
  handles are inherited by child processes created with `spawn`. Writable file
  maps, fixed addresses, handle transfer to unrelated processes and mapping
  protection changes on file mappings remain unsupported. Shared objects are
  limited to 4 MiB each and eight objects system-wide.
  `userland/liblightos/elf_loader.c` now contains an unverified first-stage
  ELF64 `ET_DYN` loader for self-contained objects with only
  relative, local-symbol `R_X86_64_64`, `GLOB_DAT`, `JUMP_SLOT`, `PC32`,
  `32` and `32S` relocations when a SysV `DT_HASH` or GNU hash table is present,
  and decodes packed relative `DT_RELR` entries. It processes standard and PLT
  RELA tables, but strong references to external dependencies still fail. It applies
  segment protections with W^X,
  checks readable dynamic tables and executable entry/constructor addresses,
  and can call module init/fini routines. It rejects `DT_NEEDED`, unresolved
  strong symbols and dynamic TLS; it is not yet a `dlopen` implementation
  suitable for Chromium. It has not been compiled or exercised in LightOS.
  The process loader also accepts fixed-base, self-contained `ET_DYN` images
  with symbol-free `R_X86_64_RELATIVE` RELA/RELR entries. It rejects `PT_INTERP`,
  external dependencies, PLT relocations and every other relocation type, so
  normal dynamically linked Chromium builds still cannot start.
- **Network security:** LightSurf has a small HTTP client and limited TCP; there
  is no TLS, certificate validation, secure clock, robust multi-connection TCP,
  or HTTP/2 stack. Chromium cannot safely browse modern HTTPS sites without
  these.
- **Display/input:** current app windows are software pixel surfaces. There is
  no Chromium Ozone backend, Skia integration, clipboard, IME, or browser-scale
  event/render pipeline.
- **Storage/build:** CandleFS limits files to 256 KiB and directories to 16
  entries. Chromium's source, build artifacts, profile, and cache need much
  larger storage and a separate reproducible cross-build target.
- **Isolation:** current process separation is early-stage; Chromium needs a
  hardened syscall boundary and site/process sandbox before opening untrusted
  web content.

LightSurf now shows up to 16 KiB of rendered text from a static HTTP page and
rejects HTTPS with a clear message instead of treating it as plain HTTP. It is
not a Chromium engine. Next foundations include a complete C/C++ runtime and
dynamic loader, verified TLS and networking, and a browser display backend.
`MallocDemo`, `FPUStateDemo`, and `ThreadDemo` are
present as userland checks, but none has been run in this environment. A
Chromium source tree or runnable Chromium binary is not included in this
project, so Chromium cannot currently be launched on LightOS.
