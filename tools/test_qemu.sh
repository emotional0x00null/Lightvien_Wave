#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
# Headless QEMU smoke test: builds an ISO whose GRUB entry autostarts the demo apps,
# boots it, optionally sends keys, and saves serial log + screenshots in /tmp.
# usage: tools/test_qemu.sh [seconds] [disk.img]
set -e
cd "$(dirname "$0")/.."
SECS=${1:-25}; DISK=${2:-}
rm -rf /tmp/isoroot && mkdir -p /tmp/isoroot/boot/grub /tmp/isoroot/system/apps
cp build/kernel/kernel.bin /tmp/isoroot/boot/; cp build/userland/*.elf /tmp/isoroot/system/apps/
sed -e 's/^\(    module .*Calculator\)$/\1 autostart/' \
    -e 's/^\(    module .*Preempt\)$/\1 autostart/' \
    -e 's/^\(    module .*TaskMonitor\)$/\1 autostart/' grub.cfg > /tmp/isoroot/boot/grub/grub.cfg
grub-mkrescue -o /tmp/LightOS.iso /tmp/isoroot >/dev/null 2>&1
[[ "${NOBOOT:-0}" == "1" ]] && { echo "ISO ready: /tmp/LightOS.iso"; exit 0; }
rm -f /tmp/ser.log /tmp/mon.sock
EXTRA=(); [[ -n "$DISK" ]] && EXTRA=(-drive file="$DISK",format=raw,if=ide,index=0 -boot d)
qemu-system-x86_64 -cdrom /tmp/LightOS.iso -m 256M -vga std -display none "${EXTRA[@]}" \
  -serial file:/tmp/ser.log -monitor unix:/tmp/mon.sock,server,nowait -no-reboot >/tmp/qemu.out 2>&1 &
echo $! > /tmp/qemu.pid
sleep 1
