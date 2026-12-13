# Music and downloads

## Play an MP3 from LightOS

1. Build the image with `./build.sh` in WSL/Linux.
2. Start the Music Player and choose **Browse...**.
3. Select an `.mp3` from the LightOS file list and press **Open**.
4. Press **Play**. Playback uses the AC'97 audio device; PC Speaker is only
   used by the built-in melodies.

The decoder is minimp3 (CC0/public-domain dedication; attribution and license
notice are kept in `apps/minimp3.h`). MP3 data must fit the current 256 KiB
CandleFS per-file limit.

## Download a file

LightSurf's **Save** button performs a basic HTTP/1.0 GET and writes a
successful response to `A:\Downloads`. In QEMU, attach a supported network
adapter, for example:

```sh
qemu-system-x86_64 \
  -drive file=lightos.img,format=raw,if=ide -boot c -m 128M -vga std \
  -device e1000,netdev=n0 -netdev user,id=n0
```

This is an early download path, not a general internet browser: HTTPS/TLS,
chunked transfer encoding, and full CSS/JavaScript rendering are not implemented.
The CandleFS image is currently only 12 MiB and files are limited to 256 KiB,
so this cannot download ordinary MP4 videos or a Chromium package. PNG/MP4
files can be opened from the local LightOS filesystem when they are already
present and within the filesystem's limits.

## Current display and hardware reporting

System Information reads CPU identity/features with CPUID, RAM from the boot
memory map, framebuffer dimensions from the active display mode, and disk
presence from the ATA driver. Memory use is explicitly marked unavailable
because the current allocator does not track it.

Text rendering still uses the existing 8x8 bitmap glyph set. Edge blending
softens it slightly, but a scalable-font rasterizer and a bundled modern font
are still required for genuinely smooth typography.

## Chromium prerequisite

LightOS's ELF support is not a Linux syscall environment: it cannot run a
Linux Chromium package. A Chromium port also needs a POSIX/Linux process and
syscall layer, much larger storage/files, TLS, substantially more networking,
and browser-grade graphics, input, fonts, and memory management. Downloading a
Chromium archive alone would not make it executable.
