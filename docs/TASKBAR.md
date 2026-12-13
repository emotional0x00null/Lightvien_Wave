# Taskbar and system tray

Code: `taskbar.h` (UI), `kernel/power.h` (battery model), volume in `kernel/sound.h`.
One layout function (`TbCompute`) feeds drawing, hover, left click and right click.

```
[Start] | Files Terminal Browser Settings | window buttons ...... [^] [net] [vol] [battery %] [EN] [clock/date] |
```

## Features
* **Pinned apps** (Files, Terminal, Browser, Settings).
* **Window buttons** adapt their width to the number of windows; coloured badge, running / active /
  minimized indicator, tooltip with the full title when the title is truncated.
* **Right click**: on a window button = Bring to front / Minimize / Restore, Maximize, Close;
  on the bar = Show desktop, Task Manager, System Information, Settings, "Clock: show seconds".
* **Show desktop** strip at the far right (click again to restore the same windows).
* **Tray flyouts** (click the icon):
  * `^` hidden icons and status: keyboard layout (click = switch), USB status, running programs,
    memory, power.
  * Network: Ethernet link/IP, Wi-Fi line.
  * Volume: slider (drag) + mute; writes the AC'97 master/headphone mixer when AC'97 is present.
  * Battery: percent, charging, AC adapter, estimate.
  * Clock: month calendar with `<` `>` navigation, today highlighted.
* Text follows the system language (Turkish / English).

## Honest limits
* **Battery level.** LightOS detects a battery for real (ACPI tables: FADT PM profile and a
  `PNP0C0A` device in the DSDT/SSDTs). The *charge percentage and charging state* are returned by
  ACPI control methods (`_BST`/`_BIF`), which are AML code. Without an AML interpreter those cannot
  be read, so on a real laptop the tray shows `--%` rather than a made-up number. On a desktop or VM it shows `AC`.
  Everything downstream (icon, colours, bolt, flyout, tooltip) is implemented and works from
  `g_power`; test it with the Terminal: `battery 73 charging`, `battery 20`, `battery off`.
  An AML-based reader (e.g. a port of uACPI) only has to fill `g_power`.
* **Wi-Fi.** There is no Wi-Fi driver, and only two Ethernet drivers (RTL8139, a few old Intel e1000
  parts). `kernel/pci_net.h` enumerates the PCI bus and names every network adapter, so the network
  panel and the Terminal commands `lspci` and `net` show what is physically there and whether
  LightOS can drive it. A USB Wi-Fi/Ethernet dongle is invisible until the xHCI driver works.
  Real Wi-Fi needs a per-chip PCIe driver + vendor firmware blob + an 802.11/WPA2 stack.
* **Volume** has no effect on the PC speaker except mute.
