#!/bin/bash
set -e

# LightOS has a monolithic kernel today, plus a first standalone Ring 3 ELF.
# Keep build products grouped by role so kernel, drivers, GUI apps and userland
# do not share a flat pile of object files.
CFLAGS="-ffreestanding -O2 -fno-builtin -nostdlib \
        -fno-stack-protector -fno-pie -fno-common \
        -msse2 -mfpmath=sse -mcmodel=small -mno-red-zone"
FLAGS="$CFLAGS -fno-exceptions -fno-rtti -fno-threadsafe-statics"

mkdir -p build/kernel build/drivers build/gui-apps build/userland iso_root/boot/grub iso_root/system/apps

echo "[1/8] Bootloader"
nasm -f elf64 boot.asm -o build/kernel/boot.o
nasm -f elf64 kernel/exceptions.asm -o build/kernel/exceptions.o

echo "[2/8] Kernel"
gcc $CFLAGS -c kernel/init.c -o build/kernel/init.o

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
g++ $FLAGS -c apps/sysinfo.cpp    -o build/gui-apps/sysinfo.o
g++ $FLAGS -c apps/clock_app.cpp  -o build/gui-apps/clock_app.o
g++ $FLAGS -c apps/imageviewer.cpp -o build/gui-apps/imageviewer.o
g++ $FLAGS -c apps/mp4viewer.cpp -o build/gui-apps/mp4viewer.o

echo "[5/8] Shell"
g++ $FLAGS -c shell.cpp -o build/kernel/shell.o

echo "[6/8] Standalone user ELF"
nasm -f elf64 userland/apps/hello.asm -o build/userland/hello.o
ld -nostdlib -z max-page-size=0x1000 -T userland/app.ld \
   -o build/userland/hello.elf build/userland/hello.o

echo "[7/8] Link kernel"
ld -T linker.ld -o build/kernel/kernel.bin \
    build/kernel/boot.o build/kernel/exceptions.o build/kernel/init.o \
    build/drivers/io.o build/drivers/keyboard.o build/drivers/mouse.o \
    build/kernel/shell.o \
    build/gui-apps/notepad.o build/gui-apps/calculator.o build/gui-apps/filemgr.o \
    build/gui-apps/settings.o build/gui-apps/terminal.o build/gui-apps/paint.o \
    build/gui-apps/sysinfo.o build/gui-apps/clock_app.o \
    build/gui-apps/imageviewer.o build/gui-apps/mp4viewer.o

echo "[8/8] Build bootable raw disk image (bootloader + kernel + apps + CandleFS data partition)"
bash tools/make_disk_image.sh build/kernel/kernel.bin build/userland/hello.elf "${LIGHTOS_IMAGE:-lightos.img}"

if [[ "${BUILD_ISO:-0}" == "1" ]]; then
    echo "[optional] Build ISO"
    cp build/kernel/kernel.bin iso_root/boot/kernel.bin
    cp build/userland/hello.elf iso_root/system/apps/hello.elf
    cp grub.cfg iso_root/boot/grub/grub.cfg
    grub-mkrescue -o LightOS.iso iso_root 2>/dev/null
fi

echo "${LIGHTOS_IMAGE:-lightos.img} is the primary boot image. Set BUILD_ISO=1 for an optional ISO."
