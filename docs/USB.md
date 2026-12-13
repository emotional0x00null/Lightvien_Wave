# USB (xHCI) stack

Three layers, header-only, in `kernel/usb/`:

| File | Layer |
|---|---|
| `hid_parser.h` | HID report-descriptor parser and report decoders. No kernel dependencies; unit-tested on a PC (`tools/test_hid_parser.cpp`). |
| `xhci.h` | Host controller driver and USB core: PCI discovery, BIOS/UEFI handoff, reset, rings, slots/contexts, enumeration **including USB hubs**, hot-plug. |
| `usb_hid.h` | HID class driver. |

Polled from the GUI loop (`xhci_poll()`), also while the setup/login screens wait for a key, so a USB
keyboard works there too. Diagnostics without a serial cable: the System Information "USB:" row, the tray `^`
panel, and the Terminal command **`lsusb`** (every device with port path, VID:PID, speed and driver).

## What it does
* Root ports and **hubs**: a hub is configured, its ports powered and polled; every device behind it is
  enumerated with the xHCI route string, root-port number and, for low/full-speed devices behind a
  high-speed hub, the Transaction Translator fields. Removing a hub removes everything behind it.
* HID **boot protocol** keyboard and mouse (known-good path, used whenever the device offers it).
* HID **report protocol**: the report descriptor is parsed. Covers mice with 16-bit axes / report IDs,
  **absolute pointers** (the "USB tablet" that VirtualBox / VMware / QEMU offer), N-key-rollover keyboards
  and consumer keys (**volume up/down, mute** change the system volume).
* Keyboard reports become PS/2 set-1 scan codes in the same ring buffer the PS/2 IRQ uses.
* Devices no class driver claims stay enumerated and show up in `lsusb` as "no driver".

## Tested (QEMU `qemu-xhci`)
Direct mouse + keyboard, **mouse and keyboard behind a hub**, hot-plug and removal of hub and children,
USB tablet (absolute coordinates map exactly to screen corners/center), `lsusb`. Parser: 8 unit tests on real
descriptors (boot mouse, tablet, 16-bit gaming mouse with report ID, boot keyboard, NKRO bitmap keyboard,
consumer volume keys), plus garbage input under ASan/UBSan.
**Not tested on real hardware.**

## Not tested, because QEMU cannot do it
* **High-speed hubs** (QEMU's hub is full-speed): the Transaction Translator path, which real USB 2 hubs
  need for a low/full-speed mouse behind them, is implemented but unverified.
* **SuperSpeed (USB 3) hubs**: implemented, unverified.

## Limits
* HID only: no mass storage, audio, networking dongles. No isochronous endpoints.
* No touchscreens / digitizers; absolute pointers are supported, multi-touch is not.
* **Laptop touchpads are usually I2C-HID, not USB**: this driver cannot see them.
* One xHCI controller. If the controller reports an error the driver turns itself off (status says so).
