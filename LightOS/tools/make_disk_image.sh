#!/usr/bin/env bash
# Create or update a BIOS + UEFI LightOS raw disk image without erasing
# CandleFS data. Requires WSL/Linux, GRUB PC + EFI modules, sfdisk, dosfstools,
# e2fsprogs, and loop-device support.
set -euo pipefail

if [[ $# -ne 3 ]]; then
    echo "Usage: $0 <kernel.bin> <hello.elf> <lightos.img>" >&2
    exit 2
fi

KERNEL=$(realpath "$1")
APP=$(realpath "$2")
IMAGE=$(realpath -m "$3")
IMAGE_DIR=$(dirname "$IMAGE")
mkdir -p "$IMAGE_DIR"

for tool in sfdisk losetup mkfs.ext2 mkfs.vfat mount umount grub-install dd; do
    command -v "$tool" >/dev/null || { echo "Missing required tool: $tool" >&2; exit 1; }
done
command -v sudo >/dev/null || { echo "This script needs sudo for loop devices and mounting." >&2; exit 1; }

format_boot=0
if [[ ! -e "$IMAGE" ]]; then
    # 64 MiB image: 20 MiB GRUB/boot ext2, a 28 MiB FAT32 ESP, then CandleFS.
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
        # Upgrade the previous 12 MiB boot / 36 MiB ESP layout in place.
        # CandleFS already begins at sector 100352, so its data is untouched.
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
            format_boot=1
        fi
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
    sudo mkfs.vfat -F 32 -s 1 "${LOOP}p2" >/dev/null
fi
EFI_MOUNT=$(mktemp -d)
sudo mount "${LOOP}p2" "$EFI_MOUNT"
sudo mount "${LOOP}p1" "$MOUNT_DIR"
sudo mkdir -p "$MOUNT_DIR/boot/grub" "$MOUNT_DIR/system/apps"
sudo cp "$KERNEL" "$MOUNT_DIR/boot/kernel.bin"
sudo cp "$APP" "$MOUNT_DIR/system/apps/hello.elf"
sudo cp "$(dirname "$0")/../grub.cfg" "$MOUNT_DIR/boot/grub/grub.cfg"
sudo grub-install --target=i386-pc --boot-directory="$MOUNT_DIR/boot" \
    --modules="part_msdos ext2 multiboot normal configfile sleep echo" \
    --recheck --force --no-floppy "$LOOP"
sudo grub-install --target=x86_64-efi --efi-directory="$EFI_MOUNT" \
    --boot-directory="$MOUNT_DIR/boot" --bootloader-id=LightOS \
    --modules="part_msdos fat ext2 multiboot normal configfile sleep echo" \
    --removable --no-nvram --recheck
if [[ ! -s "$EFI_MOUNT/EFI/BOOT/BOOTX64.EFI" ]]; then
    echo "UEFI loader was not created at EFI/BOOT/BOOTX64.EFI" >&2
    exit 1
fi
MBR_NONZERO=$(sudo dd if="$IMAGE" bs=1 count=440 status=none | od -An -tu1 | awk '{for(i=1;i<=NF;i++)if($i!=0){found=1;break}} END{print found+0}')
if [[ "$MBR_NONZERO" != "1" ]]; then
    echo "BIOS boot code is missing from the MBR" >&2
    exit 1
fi
sudo sync
echo "BIOS + UEFI bootable LightOS raw image ready: $IMAGE"
