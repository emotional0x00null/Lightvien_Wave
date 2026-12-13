# LightOS user binary milestone

The ISO now carries the kernel and the first standalone application as two
different files:

- `/boot/kernel.bin` is the LightOS kernel.
- `/system/apps/hello.elf` is an ELF64 x86-64 user program passed to GRUB as a
  Multiboot1 module.

At startup the kernel reads the first Multiboot module, validates its ELF
header and `PT_LOAD` ranges, copies its segments to the fixed user image range,
and enters its entry point at Ring 3. The initial syscall ABI is deliberately
small:

| Number | Inputs | Purpose |
| --- | --- | --- |
| `2` | — | Exit the one-shot program and return to the kernel |
| `3` | `RDI=buffer`, `RSI=length` | Write up to 4096 bytes to the serial console |

The sample is assembled and linked independently by `build.sh`; it is not
linked into `kernel.bin`.

## Current limits

This is the first binary-separation step, not yet a general process system.
Only the first Multiboot module is loaded. The program is linked for a fixed
address range, runs once, and exits synchronously. The boot page tables still
identity-map memory with user access enabled, so Ring 3 is not yet a secure
memory boundary. Ring 1 and Ring 2 are not currently used. CPU exceptions are
routed to the kernel panic handler after the syscall IDT is installed.
Existing GUI applications and drivers are still linked into the kernel
because they directly use kernel globals and drawing/filesystem
functions. Moving them requires expanding the syscall/API boundary and adding
memory isolation and process lifecycle support.

There is no USB host-controller or USB device driver in the current build.

To add another independent program, add a separate ELF build target and a
module entry in `grub.cfg`; the current loader will need a module selection
and process policy before it can run more than the first module.
