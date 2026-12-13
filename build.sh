#!/bin/bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"       # always run from the project folder
# shellcheck disable=SC1091
[[ -f .lightos.env ]] && { set -a; source .lightos.env; set +a; }

# LightOS has a monolithic kernel today, plus a first standalone Ring 3 ELF.
# Keep build products grouped by role so kernel, drivers, GUI apps and userland
# do not share a flat pile of object files.
CFLAGS="-ffreestanding -O2 -fno-builtin -nostdlib \
        -fno-stack-protector -fno-pie -fno-common \
        -msse2 -mfpmath=sse -mcmodel=small -mno-red-zone"
FLAGS="$CFLAGS -fno-exceptions -fno-rtti -fno-threadsafe-statics ${LIGHTOS_EXTRA_FLAGS:-}"  # e.g. LIGHTOS_EXTRA_FLAGS=-DLIGHTOS_FRAME_STATS logs avg frame time to serial

mkdir -p build/kernel build/drivers build/gui-apps build/userland iso_root/boot/grub iso_root/system/apps

echo "[1/8] Bootloader"
nasm -f elf64 boot.asm -o build/kernel/boot.o
nasm -f elf64 kernel/exceptions.asm -o build/kernel/exceptions.o

echo "[2/8] Kernel"
gcc $CFLAGS -c kernel/init.c -o build/kernel/init.o
gcc $CFLAGS -c kernel/pm/page_alloc.c -o build/kernel/page_alloc.o

echo "[3/8] Drivers (kernel-linked for now)"
g++ $FLAGS -c drivers/io.cpp                -o build/drivers/io.o
g++ $FLAGS -c drivers/keyboard/keyboard.cpp -o build/drivers/keyboard.o
g++ $FLAGS -c drivers/mouse/mouse.cpp       -o build/drivers/mouse.o

echo "[4/8] Existing GUI applications (kernel-linked for now)"
g++ $FLAGS -c apps/notepad.cpp    -o build/gui-apps/notepad.o
g++ $FLAGS -c apps/calculator.cpp -o build/gui-apps/calculator.o
g++ $FLAGS -c apps/filemgr.cpp    -o build/gui-apps/filemgr.o
g++ $FLAGS -c apps/settings.cpp   -o build/gui-apps/settings.o
g++ $FLAGS -c apps/terminal.cpp   -o build/gui-apps/terminal.o
g++ $FLAGS -c apps/paint.cpp      -o build/gui-apps/paint.o
mkdir -p build/gen
if command -v python3 >/dev/null 2>&1; then
    python3 tools/png_to_header.py  # assets/fsilogo.png varsa build/gen/fsilogo_png.h'ye göm, yoksa boş stub üret (build'i durdurmaz)
elif [[ ! -f build/gen/fsilogo_png.h ]]; then
    echo "[png_to_header] python3 bulunamadı, boş stub elle yazılıyor (fsilogo.png'siz de build durmasın diye)"
    printf '#ifndef FSILOGO_PNG_H\n#define FSILOGO_PNG_H\n#define FSILOGO_PNG_AVAILABLE 0\nstatic const unsigned char fsilogo_png_bytes[1]={0};\nstatic const unsigned int fsilogo_png_len=0;\n#endif\n' > build/gen/fsilogo_png.h
fi
g++ $FLAGS -Ibuild/gen -c apps/sysinfo.cpp    -o build/gui-apps/sysinfo.o
g++ $FLAGS -c apps/clock_app.cpp  -o build/gui-apps/clock_app.o
g++ $FLAGS -c apps/imageviewer.cpp -o build/gui-apps/imageviewer.o
g++ $FLAGS -c apps/mp4viewer.cpp -o build/gui-apps/mp4viewer.o
g++ $FLAGS -c apps/mp3_decoder.cpp -o build/gui-apps/mp3_decoder.o
g++ $FLAGS -c apps/firelight_editor.cpp -o build/gui-apps/firelight_editor.o
g++ $FLAGS -c apps/firelight_runner.cpp -o build/gui-apps/firelight_runner.o
g++ $FLAGS -c apps/bydoc.cpp -o build/gui-apps/bydoc.o

echo "[5/8] Shell"
mkdir -p build/gen assets/icons
if command -v python3 >/dev/null 2>&1; then
    python3 tools/ico_to_header.py  # assets/icons/<isim>.ico varsa göm, yoksa boş stub (eski piksel ikon kullanılır)
fi
g++ $FLAGS -Ibuild/gen -c shell.cpp -o build/kernel/shell.o

echo "[6/8] Standalone user ELFs"
nasm -f elf64 userland/apps/hello.asm -o build/userland/hello.o
ld -nostdlib -z max-page-size=0x1000 -T userland/app.ld \
   -o build/userland/hello.elf build/userland/hello.o
nasm -f elf64 userland/apps/fpu_state_demo.asm -o build/userland/fpu_state_demo.o
ld -nostdlib -z max-page-size=0x1000 -T userland/app.ld \
   -o build/userland/fpu-state.elf build/userland/fpu_state_demo.o
UCFLAGS="$CFLAGS -mcmodel=large -mstackrealign -ftls-model=local-exec -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables"
gcc $UCFLAGS -c userland/apps/vfs_read_demo.c -o build/userland/vfs_read_demo.o
ld -nostdlib -z max-page-size=0x1000 -T userland/app.ld \
   -o build/userland/vfs_read_demo.elf build/userland/vfs_read_demo.o
gcc $UCFLAGS -c userland/apps/vfs_write_demo.c -o build/userland/vfs_write_demo.o
ld -nostdlib -z max-page-size=0x1000 -T userland/app.ld \
   -o build/userland/vfs_write_demo.elf build/userland/vfs_write_demo.o

# User Ring 3 programs use SSE2. The trap/switch path stores each process's
# x87/MMX/SSE state through FXSAVE/FXRSTOR.
gcc $UCFLAGS -c userland/liblightos/stdlib.c -o build/userland/stdlib.o
gcc $UCFLAGS -c userland/liblightos/elf_loader.c -o build/userland/elf_loader.o
for app in calculator_app:calculator preempt_app:preempt taskmon_app:taskmon heap_app:heap malloc_demo:malloc thread_demo:threads; do
    src=${app%%:*}; out=${app##*:}
    gcc $UCFLAGS -c userland/apps/$src.c -o build/userland/$out.o
    ld -nostdlib -z max-page-size=0x1000 -T userland/app.ld \
       -o build/userland/$out.elf build/userland/$out.o \
       build/userland/stdlib.o build/userland/elf_loader.o
done

echo "[6b/8] Web engine (litehtml, incremental)"
tools/build_engine.sh

echo "[7/8] Link kernel"
ld -T linker.ld -o build/kernel/kernel.bin \
    build/kernel/boot.o build/kernel/exceptions.o build/kernel/init.o build/kernel/page_alloc.o \
    build/drivers/io.o build/drivers/keyboard.o build/drivers/mouse.o \
    build/kernel/shell.o \
    build/gui-apps/notepad.o build/gui-apps/calculator.o build/gui-apps/filemgr.o \
    build/gui-apps/settings.o build/gui-apps/terminal.o build/gui-apps/paint.o \
    build/gui-apps/sysinfo.o build/gui-apps/clock_app.o \
    build/gui-apps/imageviewer.o build/gui-apps/mp4viewer.o \
    build/gui-apps/mp3_decoder.o \
    build/gui-apps/firelight_editor.o build/gui-apps/firelight_runner.o build/gui-apps/bydoc.o \
    build/engine/*.o

if [[ "${LIGHTOS_STOP_BEFORE_IMAGE:-0}" == "1" ]]; then
    echo "Kernel and userland built (stopping before disk image, as requested)."
    exit 0
fi

echo "[8/8] Build bootable raw disk image (bootloader + kernel + apps + CandleFS data partition)"
APP_ELFS=(build/userland/vfs_read_demo.elf build/userland/vfs_write_demo.elf
          build/userland/calculator.elf build/userland/preempt.elf build/userland/taskmon.elf
          build/userland/heap.elf build/userland/malloc.elf build/userland/fpu-state.elf
          build/userland/threads.elf)
IMG="${LIGHTOS_IMAGE:-lightos.img}"
EFI=build/uefi/LightOSLoader.efi

# EDK II is located automatically (see tools/find_edk2.sh); no environment variable is required.
# shellcheck disable=SC1091
source tools/find_edk2.sh
HAVE_EFI=0
if EDK2_FOUND="$(lightos_find_edk2 "${EDK2_DIR:-}")"; then
    NEWER=""
    if [[ -f "$EFI" ]]; then
        NEWER="$(find uefi assets/lload.gif assets/lloadp.png -newer "$EFI" -print -quit 2>/dev/null || true)"
    fi
    if [[ -f "$EFI" && -z "$NEWER" && "${REBUILD_EDK2:-0}" != "1" ]]; then
        echo "[EDK2] $EFI is up to date (REBUILD_EDK2=1 forces a rebuild)"
    else
        echo "[EDK2] Build the native EDK II UEFI front-end ($EDK2_FOUND)"
        bash tools/build_edk2_loader.sh "$EDK2_FOUND" "$EFI"
    fi
    HAVE_EFI=1
elif [[ -f "$EFI" ]]; then
    echo "[EDK2] EDK II checkout not found, reusing the already built $EFI"
    HAVE_EFI=1
else
    lightos_find_edk2 "${EDK2_DIR:-}" >/dev/null || true   # refill the "tried" list for the message
    echo "WARNING: EDK II not found (looked in: ${LIGHTOS_EDK2_TRIED[*]})." >&2
    echo "         Continuing with the GRUB UEFI fallback: the image boots, but without the EDK2 GIF/PNG splash." >&2
    echo "         To get the splash: put EDK2_DIR=/path/to/edk2 in .lightos.env (see .lightos.env.example)." >&2
fi

if [[ "$HAVE_EFI" == "1" ]]; then
    SPLASH_ARG=()
    if [[ -f assets/lload.gif && -f assets/lloadp.png ]]; then
        echo "[EDK2] Pack GIF animation and PNG logo for UEFI GOP"
        bash tools/pack_uefi_splash.sh assets build/uefi/splash.bin
        SPLASH_ARG=(build/uefi/splash.bin)
    else
        echo "[EDK2] Splash assets not present; expected assets/lload.gif and assets/lloadp.png"
    fi
    bash tools/make_disk_image.sh build/kernel/kernel.bin build/userland/hello.elf "$IMG" \
        "$EFI" "${SPLASH_ARG[@]}" "${APP_ELFS[@]}"
else
    bash tools/make_disk_image.sh build/kernel/kernel.bin build/userland/hello.elf "$IMG" "${APP_ELFS[@]}"
fi

if [[ "${BUILD_ISO:-0}" == "1" ]]; then
    echo "[optional] Build ISO"
    bash tools/make_iso.sh LightOS.iso
fi

echo "${LIGHTOS_IMAGE:-lightos.img} is the primary boot image. Set BUILD_ISO=1 for an optional ISO."
