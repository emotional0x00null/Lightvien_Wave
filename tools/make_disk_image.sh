#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
# Create or update a BIOS + UEFI LightOS raw disk image without erasing
# CandleFS data. Requires WSL/Linux, GRUB PC + EFI modules, sfdisk, dosfstools,
# e2fsprogs, and loop-device support.
set -euo pipefail

if [[ $# -lt 3 ]]; then
    echo "Usage: $0 <kernel.bin> <hello.elf> <lightos.img> [LightOSLoader.efi] [splash.bin] [extra_app.elf ...]" >&2
    exit 2
fi

KERNEL=$(realpath "$1")
APP=$(realpath "$2")
IMAGE=$(realpath -m "$3")
shift 3

# Remaining args, in any order: at most one .efi (EDK2 loader), at most one
# .bin (splash), and any number of extra .elf modules to install next to
# hello.elf so the kernel's multi-module ELF loader has more than one
# isolated Ring 3 program to run at boot (see kernel/ring3.h run_user_modules()).
EDK2_LOADER=""
SPLASH=""
EXTRA_APPS=()
for arg in "$@"; do
    case "$arg" in
        *.efi) EDK2_LOADER=$(realpath "$arg") ;;
        *.bin) SPLASH=$(realpath "$arg") ;;
        *) EXTRA_APPS+=("$(realpath "$arg")") ;;
    esac
done
if [[ -n "$EDK2_LOADER" ]]; then
    [[ -s "$EDK2_LOADER" ]] || { echo "EDK2 loader is empty: $EDK2_LOADER" >&2; exit 1; }
fi
if [[ -n "$SPLASH" ]]; then
    [[ -s "$SPLASH" ]] || { echo "Splash data is empty: $SPLASH" >&2; exit 1; }
fi
if [[ -n "$EDK2_LOADER" && -z "$SPLASH" ]]; then
    echo "An EDK2 loader was requested without splash.bin; refusing a silent splash-less build." >&2
    exit 1
fi
IMAGE_DIR=$(dirname "$IMAGE")
mkdir -p "$IMAGE_DIR"

for tool in sfdisk losetup mkfs.ext2 mkfs.vfat mount umount grub-install dd; do
    command -v "$tool" >/dev/null || { echo "Missing required tool: $tool" >&2; exit 1; }
done
command -v sudo >/dev/null || { echo "This script needs sudo for loop devices and mounting." >&2; exit 1; }

format_boot=0
if [[ ! -e "$IMAGE" ]]; then
    # 64 MiB image: 20 MiB GRUB/boot ext2, a 28 MiB FAT16 ESP, then CandleFS.
    truncate -s 64M "$IMAGE"
    format_boot=1
    sudo sfdisk "$IMAGE" <<'PARTITIONS'
label: dos
unit: sectors

start=2048, size=40960, type=83, bootable
start=43008, size=57344, type=ef
start=100352, size=30720, type=da
PARTITIONS
else
    # Preserve old two-partition images by moving only their raw CandleFS
    # sectors to the new data-partition offset. CandleFS uses a small prefix.
    PT=$(sudo sfdisk --dump "$IMAGE")
    DA_LINE=$(printf '%s\n' "$PT" | grep -i 'type=da' | head -n1 || true)
    DA_START=$(printf '%s\n' "$DA_LINE" | sed -nE 's/.*start=[[:space:]]*([0-9]+),.*/\1/p')
    if [[ "$DA_START" == "10240" || "$DA_START" == "26624" || "$DA_START" == "83968" ]]; then
        echo "Updating old LightOS image layout while preserving CandleFS data..."
        DATA_BACKUP=$(mktemp -p "$IMAGE_DIR" .lightos-data.XXXXXX)
        NEW_IMAGE=$(mktemp -p "$IMAGE_DIR" .lightos-migrate.XXXXXX)
        dd if="$IMAGE" of="$DATA_BACKUP" bs=512 skip="$DA_START" count=30720 status=none
        truncate -s 64M "$NEW_IMAGE"
        sudo sfdisk "$NEW_IMAGE" <<'PARTITIONS'
label: dos
unit: sectors

start=2048, size=40960, type=83, bootable
start=43008, size=57344, type=ef
start=100352, size=30720, type=da
PARTITIONS
        dd if="$DATA_BACKUP" of="$NEW_IMAGE" bs=512 seek=100352 count=30720 conv=notrunc status=none
        mv "$NEW_IMAGE" "$IMAGE"
        rm -f "$DATA_BACKUP"
        format_boot=1
    elif [[ "$DA_START" == "100352" ]]; then
        # Keep CandleFS at the same offset. Reformat the boot and ESP regions;
        # the old 28 MiB FAT32 ESP had too few clusters for a valid FAT32 volume.
        BOOT_SIZE=$(printf '%s\n' "$PT" | grep -i 'type=83' | head -n1 | sed -nE 's/.*size=[[:space:]]*([0-9]+),.*/\1/p')
        ESP_SIZE=$(printf '%s\n' "$PT" | grep -i 'type=ef' | head -n1 | sed -nE 's/.*size=[[:space:]]*([0-9]+),.*/\1/p')
        if [[ "$BOOT_SIZE" != "40960" || "$ESP_SIZE" != "57344" ]]; then
            echo "Expanding GRUB/boot partition while preserving CandleFS data..."
            sudo sfdisk "$IMAGE" <<'PARTITIONS'
label: dos
unit: sectors

start=2048, size=40960, type=83, bootable
start=43008, size=57344, type=ef
start=100352, size=30720, type=da
PARTITIONS
        fi
        # Rebuild these generated partitions every image update. CandleFS at
        # LBA 100352 is preserved; FAT16 is valid for this small EFI volume.
        format_boot=1
    else
        echo "Refusing to overwrite unrecognized image: $IMAGE" >&2
        exit 1
    fi
fi

LOOP=$(sudo losetup --find --show --partscan "$IMAGE")
MOUNT_DIR=$(mktemp -d)
EFI_MOUNT=""
cleanup() {
    sudo umount "$MOUNT_DIR" 2>/dev/null || true
    if [[ -n "$EFI_MOUNT" ]]; then sudo umount "$EFI_MOUNT" 2>/dev/null || true; fi
    sudo losetup -d "$LOOP" 2>/dev/null || true
    rmdir "$MOUNT_DIR" 2>/dev/null || true
    if [[ -n "$EFI_MOUNT" ]]; then rmdir "$EFI_MOUNT" 2>/dev/null || true; fi
}
trap cleanup EXIT

if [[ "$format_boot" == "1" ]]; then
    sudo mkfs.ext2 -F "${LOOP}p1" >/dev/null
    sudo mkfs.vfat -F 16 -s 1 "${LOOP}p2" >/dev/null
fi
EFI_MOUNT=$(mktemp -d)
sudo mount "${LOOP}p2" "$EFI_MOUNT"
sudo mount "${LOOP}p1" "$MOUNT_DIR"
sudo mkdir -p "$MOUNT_DIR/boot/grub" "$MOUNT_DIR/system/apps"
sudo cp "$KERNEL" "$MOUNT_DIR/boot/kernel.bin"
sudo cp "$APP" "$MOUNT_DIR/system/apps/hello.elf"
for extra in "${EXTRA_APPS[@]:-}"; do
    [[ -n "$extra" ]] || continue
    sudo cp "$extra" "$MOUNT_DIR/system/apps/$(basename "$extra")"
done
sudo cp "$(dirname "$0")/../grub.cfg" "$MOUNT_DIR/boot/grub/grub.cfg"
sudo grub-install --target=i386-pc --boot-directory="$MOUNT_DIR/boot" \
    --modules="part_msdos ext2 multiboot normal configfile sleep echo" \
    --recheck --force --no-floppy "$LOOP"
sudo grub-install --target=x86_64-efi --efi-directory="$EFI_MOUNT" \
    --boot-directory="$MOUNT_DIR/boot" --bootloader-id=LightOS \
    --modules="part_msdos fat ext2 multiboot normal configfile sleep echo search search_fs_file" \
    --no-nvram --recheck
GRUB_EFI="$EFI_MOUNT/EFI/LightOS/grubx64.efi"
if [[ ! -s "$GRUB_EFI" ]]; then
    echo "GRUB UEFI loader missing at EFI/LightOS/grubx64.efi" >&2
    exit 1
fi
sudo mkdir -p "$EFI_MOUNT/EFI/BOOT" "$EFI_MOUNT/EFI/LightOS"
# GRUB's embedded prefix can vary depending on whether firmware launched the
# normal LightOS entry or the removable-media fallback copy. Install a small
# bootstrap config at both locations so it always finds the real config on
# the ext2 boot partition without requiring commands at the GRUB prompt.
EFI_GRUB_CFG=$(mktemp)
cat >"$EFI_GRUB_CFG" <<'GRUB_EFI_CFG'
insmod part_msdos
insmod ext2
insmod search
insmod search_fs_file
search --no-floppy --file --set=root /boot/grub/grub.cfg
set prefix=($root)/boot/grub
configfile ($root)/boot/grub/grub.cfg
GRUB_EFI_CFG
sudo cp "$EFI_GRUB_CFG" "$EFI_MOUNT/EFI/BOOT/grub.cfg"
sudo cp "$EFI_GRUB_CFG" "$EFI_MOUNT/EFI/LightOS/grub.cfg"
rm -f "$EFI_GRUB_CFG"
if [[ -n "$SPLASH" ]]; then
    sudo cp "$SPLASH" "$EFI_MOUNT/EFI/LightOS/splash.bin"
fi
if [[ -n "$EDK2_LOADER" ]]; then
    # EDK2 app is the removable-media entry point; it chainloads GRUB, which
    # retains LightOS's existing Multiboot kernel handoff.
    sudo cp "$EDK2_LOADER" "$EFI_MOUNT/EFI/BOOT/BOOTX64.EFI"
else
    # GRUB fallback for users who have not built the optional EDK2 front-end.
    sudo cp "$GRUB_EFI" "$EFI_MOUNT/EFI/BOOT/BOOTX64.EFI"
fi
if [[ ! -s "$EFI_MOUNT/EFI/BOOT/BOOTX64.EFI" ]]; then
    echo "UEFI fallback loader was not installed at EFI/BOOT/BOOTX64.EFI" >&2
    exit 1
fi
if [[ -n "$EDK2_LOADER" ]] && ! sudo cmp -s "$EDK2_LOADER" "$EFI_MOUNT/EFI/BOOT/BOOTX64.EFI"; then
    echo "Installed UEFI fallback is not the requested EDK2 loader." >&2
    exit 1
fi
if [[ -n "$SPLASH" ]] && ! sudo cmp -s "$SPLASH" "$EFI_MOUNT/EFI/LightOS/splash.bin"; then
    echo "Installed EFI splash does not match the packed splash input." >&2
    exit 1
fi
MBR_NONZERO=$(sudo dd if="$IMAGE" bs=1 count=440 status=none | od -An -tu1 | awk '{for(i=1;i<=NF;i++)if($i!=0){found=1;break}} END{print found+0}')
if [[ "$MBR_NONZERO" != "1" ]]; then
    echo "BIOS boot code is missing from the MBR" >&2
    exit 1
fi
sudo sync
if [[ -n "$EDK2_LOADER" ]]; then
    echo "UEFI entry verified: EDK2 LightOSLoader.efi + EFI/LightOS/splash.bin"
else
    echo "UEFI entry verified: GRUB fallback (no EDK2 splash loader)"
fi
echo "BIOS + UEFI bootable LightOS raw image ready: $IMAGE"
