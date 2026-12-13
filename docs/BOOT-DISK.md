# Booting from `lightos.img`

The primary build output is one 64 MiB raw disk image, `lightos.img`, with an
MBR partition table for legacy BIOS and x86-64 UEFI:

- Partition 1 (MBR type `0x83`, 20 MiB ext2): GRUB files, `kernel.bin`, and
  the standalone `hello.elf` module.
- Partition 2 (MBR type `0xEF`, 28 MiB FAT16): removable UEFI loader at
  `EFI/BOOT/BOOTX64.EFI`.
- Partition 3 (MBR type `0xDA`, 15 MiB): raw CandleFS persistent data.

GRUB in the image loads the kernel and module from partition 1. It no longer
shows staged progress bars; its `multiboot` file read is synchronous and there
is no byte-by-byte loading display. The EDK II loader displays the GIF/PNG
splash before handing off to GRUB when the image is built with `EDK2_DIR`.
The same GRUB configuration is installed for BIOS and UEFI.
The ATA PIO
driver reads the MBR after IDENTIFY and shifts CandleFS logical sectors to the
start of the `0xDA` partition. For earlier LightOS image layouts, the builder
moves the raw CandleFS partition to the new offset while preserving its data.
When updating an image with the current CandleFS offset, the builder recreates
only the ext2 boot and FAT16 EFI partitions; CandleFS remains at the same sector
offset and its contents are preserved. FAT16 is used because the 28 MiB EFI
partition is too small to contain the minimum cluster count for FAT32.
Older unpartitioned data images keep the original whole-disk LBA mapping.

File Manager paths use `A:\` as the displayed drive alias for CandleFS stored
inside `lightos.img`; for example, `A:\Users\Default\notes.txt`. These are
paths inside the LightOS image filesystem, not paths on the Windows host. The
current ATA driver mounts only partition 3; ext2 boot files and the FAT32 EFI
partition are not listed by File Manager yet.

## Build

In WSL2/Ubuntu install the build and image tools:

```bash
sudo apt install build-essential nasm grub-pc-bin grub-efi-amd64-bin grub-common e2fsprogs dosfstools fdisk util-linux ovmf
```

Then run:

```bash
export EDK2_DIR="$HOME/src/edk2"
./build.sh
```

The first build creates `lightos.img` and requires sudo for loop devices and
mounting. Later builds recognize the LightOS partition table and recreate only
the ext2 and EFI partitions; the CandleFS partition is preserved. `EDK2_DIR`
must point to an EDK II source checkout (`edksetup.sh` must exist there) to
include the UEFI splash loader.
Do not run the build while a VM has the image attached. To build the legacy optional ISO too, use
`BUILD_ISO=1 ./build.sh`.

## Run in QEMU

```bash
qemu-system-x86_64 -drive file=lightos.img,format=raw,if=ide -boot c \
  -m 256M -vga std -device rtl8139,netdev=n0 -netdev user,id=n0
```

Keep using the same image between boots so CandleFS data persists.

## Run with UEFI in QEMU

For the EDK II entry application and OVMF runner, see
[EDK2-UEFI.md](EDK2-UEFI.md). The regular build keeps a direct GRUB EFI
fallback unless `EDK2_DIR` is set.

```bash
qemu-system-x86_64 -bios /usr/share/OVMF/OVMF_CODE.fd \
  -drive file=lightos.img,format=raw,if=ide -boot c -m 256M -vga std \
  -device rtl8139,netdev=n0 -netdev user,id=n0 -serial stdio \
  -no-reboot -no-shutdown
```

OVMF paths vary by distribution. `-serial stdio` shows GRUB/kernel progress and
kernel exception panic details in the terminal. Firmware and GRUB failures that
occur before the kernel starts cannot be displayed as a kernel panic.

The kernel installs exception handlers for CPU vectors 0–31 as soon as its C
entry point starts. An exception logs its vector, error code, and instruction
address to COM1, paints a `KERNEL PANIC` screen when the Multiboot framebuffer
is available, then halts. Failures in firmware, MBR code, GRUB, or the assembly
transition before `kernel_main` remain bootloader/firmware failures.
