# EDK II and OVMF boot path

LightOS has an EDK II UEFI application at `uefi/LightOSPkg/LightOSLoader`.
The removable-media entry point (`EFI/BOOT/BOOTX64.EFI`) reads a GOP splash,
then starts GRUB from `EFI/LightOS/grubx64.efi`. GRUB continues to load the
current Multiboot kernel; the kernel itself has not yet been migrated to the
UEFI boot protocol. BIOS boot remains available.

## UEFI boot splash

Place the artwork at `assets/lload.gif` (animation) and
`assets/lloadp.png` (center logo). With `EDK2_DIR` set, `build.sh` uses ffmpeg
to pack bounded RGB frames into `build/uefi/splash.bin` and installs it at
`EFI/LightOS/splash.bin` on the EFI System Partition. The EDK II application
draws the logo centered and plays the GIF frames near the bottom using GOP.
The GIF is played before control passes to GRUB. GRUB then loads the kernel,
so this is currently a UEFI pre-boot animation rather than a kernel-integrated
progress animation.

## Build

Get the source and build its tools in WSL/Linux:

```sh
git clone --recursive https://github.com/tianocore/edk2.git "$HOME/src/edk2"
cd "$HOME/src/edk2"
make -C BaseTools
```

If EDK II is already checked out, initialize/update its submodules and build
BaseTools there. Follow TianoCore's official
[EDK II Linux build instructions](https://www.tianocore.org/tianocore-wiki.github.io/build-tooling/build-workflows/common_instructions.html).
Then build the LightOS image with:

```sh
EDK2_DIR="$HOME/src/edk2" ./build.sh
bash tools/run_uefi.sh lightos.img
```

Both commands above are required for the EDK II UEFI loader and splash: the
build installs `LightOSLoader.efi` as `EFI/BOOT/BOOTX64.EFI`, and
`run_uefi.sh` starts QEMU with OVMF. A normal `qemu-system-x86_64 -drive ...`
launch uses SeaBIOS unless OVMF firmware is explicitly supplied, so it cannot
run the UEFI splash. With the splash assets in the project, `build.sh` now
stops with a clear error if `EDK2_DIR` is missing instead of silently making
an image without the EDK II splash loader.

If OVMF reports `BdsDxe: failed to load Boot...` and falls through to PXE, it
did not find a usable EFI System Partition/loader. The 28 MiB ESP is formatted
as FAT16 because it is below FAT32's minimum cluster count; rebuilding with
the current image script recreates the boot and EFI partitions and reinstalls
the fallback loader while preserving CandleFS data. PulseAudio client warnings
are host audio setup messages and do not explain an EFI boot failure.

## Run under EDK II firmware in QEMU

OVMF is TianoCore's EDK II firmware for virtual machines. Install the OVMF
firmware package, then run:

```sh
bash tools/run_uefi.sh lightos.img
```

The script finds the matching OVMF code and variable-store images, copies the
variable store to a temporary file, and starts a 128 MiB QEMU machine with an
E1000 NIC. Set `OVMF_CODE` and `OVMF_VARS` if your distribution stores these
files elsewhere. See TianoCore's [OVMF documentation](https://www.tianocore.org/tianocore-wiki.github.io/development/tutorials-howto/how_to_build_ovmf.html).

To build OVMF firmware from the same EDK II source tree instead of using the
distribution's prebuilt firmware:

```sh
EDK2_DIR="$HOME/src/edk2" bash tools/build_ovmf.sh
OVMF_CODE="$PWD/build/uefi/ovmf/OVMF_CODE.fd" \
OVMF_VARS="$PWD/build/uefi/ovmf/OVMF_VARS.fd" \
  bash tools/run_uefi.sh lightos.img
```

## Browser work still required

The EDK II firmware provides the platform boot environment; it does not supply
LightOS with browser networking or Linux compatibility. LightSurf still uses
the small in-kernel TCP/HTTP client. HTTPS/TLS certificate validation,
retransmission/congestion control, full HTML/CSS/JavaScript, larger streamed
files, and a POSIX/Linux process/syscall ABI are outstanding. Chromium cannot
run until those OS-level facilities exist; placing its Linux package on the
image is insufficient.

## File Explorer storage scope

The current File Explorer browses the writable CandleFS data partition in
`lightos.img`. On a fresh disk the kernel now writes its initial folders and
starter files to that partition during first boot. The separate ext2 boot
partition and FAT EFI System Partition are not mounted by the current kernel,
so their GRUB, kernel, and EFI files do not appear in File Explorer yet.
