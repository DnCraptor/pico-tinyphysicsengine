# tinyphysicsengine for murmulator-os (RP2040)

Port of the tinyphysicsengine demos to
[murmulator-os](https://github.com/DnCraptor/murmulator-os) on RP2040.

This repository contains two native murmulator-os applications:

- `tpe_cubes` — two soft/stiff boxes bouncing inside a room;
- `tpe_car` — a simple car with fixed-point physics, a ramp and a sphere
  obstacle.

Both applications use the original public-domain
[tinyphysicsengine](tinyphysicsengine.h) (TPE) and
[small3dlib](small3dlib.h) headers. The original ESPboy sketches are kept in
`ESPboy_car/` and `ESPboy_cubes/` for reference; the PC/SDL test programs are
kept in `programs/`.

## Requirements

- Raspberry Pi Pico / another RP2040 board running **murmulator-os v0.6.1 or
  newer** (M-API v28); the same MEZ binaries also run under
  **murmulator-os2** on RP2350;
- a matching loadable video driver from the murmulator-os release:
  - VGA: `/MOS/vga.drv`, graphics mode **7** (320×240, 8 bpp, 256 colors);
  - HDMI: `/MOS/hdmi.drv`, graphics mode **2** (320×240, 4 bpp, 16 colors);
  - TV/RGB: `/MOS/rgb.drv`, graphics mode **1** (320×240, 8 bpp; palette
    consists of grayscale levels plus the 16 fixed text colors);

  The built-in M-OS driver only supports text modes. The applications select
  the first available graphics mode automatically (VGA 7 → HDMI 2 → RGB 1);
- a NES/SNES gamepad on the Murmulator gamepad pins, or a PS/2 keyboard;
- for building: Pico SDK 1.5.1, ARM GCC 10.3.1 (the versions used by
  murmulator-os), CMake 3.22+, Ninja and Python 3.

The applications do not use PSRAM and do not require any changes to the
murmulator-os firmware.

## Building

Clone murmulator-os next to this repository (or anywhere else and pass its
path as `MOS_ROOT`):

```sh
git clone https://github.com/DnCraptor/pico-tinyphysicsengine.git
git clone https://github.com/DnCraptor/murmulator-os.git ../murmulator-os

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DMOS_ROOT=../murmulator-os
cmake --build build
```

Make sure `PICO_SDK_PATH` and `PICO_TOOLCHAIN_PATH` point to the Pico SDK
1.5.1 and its ARM GCC toolchain (the Pico setup environment or
`pico-env.cmd` sets these variables).

If this repository is placed inside `murmulator-os/apps/`, `MOS_ROOT` is
detected automatically and can be omitted.

### Internal resolution

By default the engine renders at **160×120**, which gives a 2×2 screen-pixel
grid on the 320×240 output. The internal resolution is a build-time option:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DMOS_ROOT=../murmulator-os \
    -DTPE_MOS_WIDTH=80 -DTPE_MOS_HEIGHT=60
cmake --build build
```

- `160×120` (default) — 2×2 pixels per rendered pixel;
- `80×60` or `64×64` — larger pixels, less CPU work;
- up to `320×240` — native 1:1 output, visibly sharper, but slower on RP2040.

Changing the resolution only affects the internal framebuffer; the output
mode remains 320×240.

The build produces:

```text
build/tpe_cubes.mez   (about 26 KB)
build/tpe_car.mez     (about 28 KB)
```

`tpe_cubes.elf` and `tpe_car.elf` are intermediate relocatable ELF files;
the `.mez` files are what murmulator-os loads.

## Installing and running

Copy both `.mez` files to the `/MOS` directory on the SD card (or to any
directory listed in `PATH`) and start them from the M-OS command line:

```text
tpe_cubes
tpe_car
```

The application selects a graphics mode that fits the free M-OS heap:

1. VGA mode 7 (320×240, 8 bpp, RGB222) — when enough heap is available;
2. VGA mode 6 (320×240, 4 bpp, 16 colors) — VGA fallback for low heap;
3. HDMI mode 2 (320×240, 4 bpp, 16 colors);
4. RGB/TV mode 1 (320×240, 8 bpp, palette indices) — when enough heap is
   available.

The heap check matters: asking the video driver for a buffer that does not
fit can leave the display without a framebuffer. VGA mode 7 needs about
82 KB of free heap, the 4-bit modes need about 44 KB, and RGB mode 1 needs
about 82 KB. If no mode fits, the application prints an error and returns
without switching video mode.

On HDMI the RGB332 colors of the original demos are mapped to the nearest
colors of the fixed 16-color HDMI palette. Stock murmulator-os HDMI has no
8-bit mode; a 256-color HDMI mode would require extending the HDMI
driver/kernel in murmulator-os; this repository only adapts the applications
to the modes M-OS already provides.

### Debug logging

For diagnosing display or memory problems, configure a diagnostic build:

```sh
cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DMOS_ROOT=../murmulator-os -DTPE_MOS_DEBUG_LOG=ON
cmake --build build-debug
```

The debug build writes `/tpe_debug.txt` to the SD card: selected video mode,
buffer size, code address, free heap and frame milestones. Normal builds do
not write anything to the SD card.

### Controls

Gamepad (NES/SNES):

| Button | `tpe_cubes` | `tpe_car` |
|---|---|---|
| D-pad Left/Right/Up/Down | push the first box | steer / accelerate / brake |
| A | jump | — |
| B | — | reset the car |
| Select | toggle TPE debug draw | toggle TPE debug draw |
| Start | exit to M-OS | exit to M-OS |

Keyboard fallback:

| Key | Action |
|---|---|
| `W` `A` `S` `D` (or Up/Down arrows) | movement / steering |
| `Z` or Space | A button (jump) |
| `X` or `R` | B button (reset car) |
| `C` | Select / debug draw |
| `Esc` or `Q` | exit to M-OS |

M-OS reports PS/2 key presses as events rather than a held-key state, so
keyboard input is latched for 180 ms per press. A NES/SNES gamepad is
recommended for normal control.

## Implementation notes

- The engine and demos run at a 30 Hz fixed simulation/render rate.
- The internal framebuffer uses 8-bit RGB332 colors, as in the ESPboy demos;
  its default size is 160×120 (configurable at build time). `mos_platform.c`
  scales it to 320×240 with nearest-neighbour mapping. For 8-bit VGA RGB332
  is converted to the RGB222 format expected by the driver. For 4-bit HDMI
  it is mapped to the fixed 16-color palette and packed as two pixels per
  byte; for 8-bit RGB it is mapped to the TV palette indices (grayscale +
  16 fixed colors).
- Input is read with `nespad_stat()` and `getch_now()`; timing uses
  `time_us_32()` and `vTaskDelay()`.
- `tinyphysicsengine.h` and `small3dlib.h` are unchanged. The only new
  platform code is in `mos/`.
- `mos_platform.c` is the only file that includes the M-OS API headers. This
  keeps the M-OS API preprocessing workarounds out of the engine headers.
- No sound, saves or file access are used.

```text
CMakeLists.txt             native M-OS application build
memmap.ld.in               M-OS application linker script
pico_sdk_import.cmake      Pico SDK import helper
mos/mos_platform.h         small platform interface
mos/mos_platform.c         VGA/output, input, palette and frame pacing
mos/mos_cubes.c            tpe_cubes application
mos/mos_car.c              tpe_car application
tinyphysicsengine.h        TPE (unchanged)
small3dlib.h               small3dlib (unchanged)
ESPboy_car/, ESPboy_cubes/ original ESPboy reference sketches
programs/                  original desktop test programs
```

The port was compile-tested with Pico SDK 1.5.1 / ARM GCC 10.3.1 and converts
cleanly to MEZ with the murmulator-os `elf2mez.py` tool.

Hardware validation performed so far:

- murmulator-os 0.6.1 on RP2040, VGA: `tpe_car` and `tpe_cubes` work;
- murmulator-os2 on RP2350, HDMI: `tpe_car` and `tpe_cubes` work (using the
  4-bit 16-color HDMI mode with palette mapping);
- HDMI output on RP2040 murmulator-os currently has a general signal
  instability that is being investigated separately in murmulator-os; it is
  not specific to these applications.

## Original project

This work is based on
[ESPboy-edu/ESPboy_tinyphysicsengine](https://github.com/ESPboy-edu/ESPboy_tinyphysicsengine)
and [tinyphysicsengine](https://codeberg.org/drummyfish/tinyphysicsengine) by
Miloslav Číž (drummyfish).

TPE is a small, header-only, fixed-point 3D physics engine: soft bodies made
of spheres connected by springs, no floating point, no dynamic allocation and
no dependencies beyond `stdint.h`. small3dlib is a fixed-point software 3D
rasterizer designed to run alongside it. See the comments in the headers and
the original project pages for the full feature list and limitations.

## License

Everything in this repository is released under CC0 1.0 public domain, as the
original tinyphysicsengine/small3dlib demos. The M-OS API headers and
`elf2mez.py` belong to murmulator-os and are not copied into this repository.
