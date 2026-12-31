# tinyphysicsengine for murmulator-os / murmulator-os2 (RP2040 / RP2350)

Port of the tinyphysicsengine demos to
[murmulator-os](https://github.com/DnCraptor/murmulator-os) on RP2040 and
[murmulator-os2](https://github.com/DnCraptor/murmulator-os2) on RP2350.

This repository contains two native applications:

- `tpe_cubes` — two soft/stiff boxes bouncing inside a room;
- `tpe_car` — a simple car with fixed-point physics, a ramp and a sphere
  obstacle.

Both applications use the original public-domain
[tinyphysicsengine](tinyphysicsengine.h) (TPE) and
[small3dlib](small3dlib.h) headers. The original ESPboy sketches are kept in
`ESPboy_car/` and `ESPboy_cubes/` for reference; the PC/SDL test programs are
kept in `programs/`.

## Platforms

The target platform is selected at configure time with
`TPE_MOS_PLATFORM=pico` or `TPE_MOS_PLATFORM=pico2`.

| `TPE_MOS_PLATFORM` | Board | Core | OS | Pico SDK | Default internal grid |
|---|---|---|---|---|---|
| `pico` (default) | Raspberry Pi Pico / RP2040 | Cortex-M0+ (ARMv6-M) | murmulator-os | 1.5.1, ARM GCC 10.3.1 | 160×120 (2×2 output pixels per rendered pixel) |
| `pico2` | Raspberry Pi Pico 2 / RP2350 | Cortex-M33 (ARMv8-M, hardware integer divider) | murmulator-os2 | 2.2.0, ARM GCC 14.2 | **320×240 native (1×1)** |

Both variants are native MEZ applications and need no PSRAM. The `pico2`
build is compiled as Cortex-M33 code with the hardware divider instructions
(`sdiv`/`udiv`); TPE and small3dlib stay unchanged fixed-point code.

Requirements:

- a matching loadable video driver from the OS release:
  - VGA: `vga.drv`, graphics mode **7** (320×240, 8 bpp, 256 colors);
  - HDMI: `hdmi.drv`, graphics mode **2** (320×240, 4 bpp, 16 fixed colors);
  - TV/RGB: `rgb.drv`, graphics mode **1** (320×240, 8 bpp, palette indices);
  - the built-in driver only supports text modes;
- a NES/SNES gamepad on the Murmulator gamepad pins, or a PS/2 keyboard;
- CMake 3.22+, Ninja and Python 3, plus the Pico SDK/toolchain for the chosen
  platform.

## Building

### RP2040 / murmulator-os (`pico`)

Use Pico SDK 1.5.1 and ARM GCC 10.3.1 (the versions used by murmulator-os).
Clone `murmulator-os` next to this repository, or pass its path as
`MOS_ROOT`:

```sh
cmake -S . -B build-pico -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DTPE_MOS_PLATFORM=pico -DMOS_ROOT=../murmulator-os
cmake --build build-pico
```

Outputs:

```text
build-pico/tpe_cubes.mez   (about 26 KB)
build-pico/tpe_car.mez     (about 29 KB)
```

Copy them to `/MOS` on the SD card and run `tpe_cubes` or `tpe_car`.

### RP2350 / murmulator-os2 (`pico2`)

Use Pico SDK 2.2.0 and ARM GCC 14.2 (`14_2_Rel1`). Clone `murmulator-os2`
next to this repository, or pass its path as `MOS_ROOT`:

```sh
cmake -S . -B build-pico2 -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DTPE_MOS_PLATFORM=pico2 -DMOS_ROOT=../murmulator-os2
cmake --build build-pico2
```

Outputs:

```text
build-pico2/tpe_cubes.mez  (about 33 KB; ~80 KB BSS at 320×240)
build-pico2/tpe_car.mez    (about 36 KB; ~80 KB BSS at 320×240)
```

Copy them to `/MOS2` on the SD card and run `tpe_cubes` or `tpe_car`.

The `pico2` build requests M-OS2 native API v30, so it works with both the
2.5.x (v30) and 2.6.x (v31) firmware; only API functions present since v27/v30
are used.

Make sure `PICO_SDK_PATH` and `PICO_TOOLCHAIN_PATH` point to the SDK and
toolchain for the chosen platform (the Pico setup environment or
`pico-env.cmd` sets these variables). If this repository is placed inside
`<murmulator-os>/apps/` or `<murmulator-os2>/apps/`, `MOS_ROOT` and the
platform are detected automatically and can be omitted. Use separate build
directories for `pico` and `pico2`.

### Internal resolution

The default depends on the platform:

- `pico` — 160×120, giving a 2×2 screen-pixel grid on the 320×240 output;
- `pico2` — 320×240 native 1×1, using the Cortex-M33 speed.

Both can be overridden:

```sh
cmake -S . -B build-pico2 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DTPE_MOS_PLATFORM=pico2 -DMOS_ROOT=../murmulator-os2 \
    -DTPE_MOS_WIDTH=160 -DTPE_MOS_HEIGHT=120
cmake --build build-pico2
```

Changing the resolution only affects the internal framebuffer; the output
mode remains 320×240.

## Installing and running

The application selects a graphics mode that fits the free OS heap:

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
colors of the fixed 16-color HDMI palette. Stock murmulator-os/murmulator-os2
HDMI has no 8-bit mode; a 256-color HDMI mode would require extending the HDMI
driver/kernel in the OS; this repository only adapts the applications to the
modes the OS already provides.

### Debug logging

For diagnosing display or memory problems, configure a diagnostic build:

```sh
cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DTPE_MOS_PLATFORM=pico2 -DMOS_ROOT=../murmulator-os2 \
    -DTPE_MOS_DEBUG_LOG=ON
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
| Start | exit to OS | exit to OS |

Keyboard fallback:

| Key | Action |
|---|---|
| `W` `A` `S` `D` (or Up/Down arrows) | movement / steering |
| `Z` or Space | A button (jump) |
| `X` or `R` | B button (reset car) |
| `C` | Select / debug draw |
| `Esc` or `Q` | exit to OS |

The OS reports PS/2 key presses as events rather than a held-key state, so
keyboard input is latched for 180 ms per press. A NES/SNES gamepad is
recommended for normal control.

## Implementation notes

- The engine and demos run at a 30 Hz fixed simulation/render rate.
- The internal framebuffer uses 8-bit RGB332 colors, as in the ESPboy demos;
  its default size is 160×120 on `pico` and 320×240 on `pico2` (configurable
  at build time). `mos_platform.c` scales it to 320×240 with nearest-neighbour
  mapping. For 8-bit VGA RGB332 is converted to the RGB222 format expected by
  the driver. For 4-bit HDMI it is mapped to the fixed 16-color palette and
  packed as two pixels per byte; for 8-bit RGB it is mapped to the TV palette
  indices (grayscale + 16 fixed colors).
- Input is read with `nespad_stat()` and `getch_now()`; timing uses
  `time_us_32()` and `vTaskDelay()`.
- `tinyphysicsengine.h` and `small3dlib.h` are unchanged. The only new
  platform code is in `mos/`.
- On `pico` (murmulator-os), API helper headers are included from
  `mos/mos_platform.c`. On `pico2` (murmulator-os2), the build compiles the
  OS's `m-os-api-math.c` plus the small `mos/mos_api_runtime.c` runtime, and
  uses the Cortex-M33 hardware integer divider directly.
- The M-OS API headers are confined to the API-facing `.c` files so their
  preprocessing workarounds do not leak into the engine headers.
- Sound and saves are not used; only debug builds write a log file.

```text
CMakeLists.txt             native M-OS/M-OS2 application build + platform selector
memmap.ld.in               M-OS application linker script
pico_sdk_import.cmake      Pico SDK import helper (SDK 1.5.1 and 2.2.0)
mos/mos_platform.h         small platform interface
mos/mos_platform.c         VGA/output, input, palette and frame pacing
mos/mos_api_runtime.c      minimal M-OS2 native runtime (pico2 only)
mos/mos_cubes.c            tpe_cubes application
mos/mos_car.c              tpe_car application
tinyphysicsengine.h        TPE (unchanged)
small3dlib.h               small3dlib (unchanged)
ESPboy_car/, ESPboy_cubes/ original ESPboy reference sketches
programs/                  original desktop test programs
```

The `pico` variant was built with Pico SDK 1.5.1 / ARM GCC 10.3.1 and the
`pico2` variant with Pico SDK 2.2.0 / ARM GCC 14.2.1; both convert cleanly to
MEZ with the corresponding `elf2mez.py` tool. The `pico2` ELF has CPU
architecture tag 17 (ARMv8-M mainline) and uses `sdiv`/`udiv` instructions.

Hardware validation performed so far:

- murmulator-os 0.6.1 on RP2040, VGA: `tpe_car` and `tpe_cubes` work;
- murmulator-os2 on RP2350, HDMI: both the earlier ARMv6-M MEZ build and the
  Cortex-M33 `pico2` build (native 320×240 grid, hardware `sdiv`/`udiv`)
  work;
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

The tinyphysicsengine/small3dlib demos and the platform code in `mos/` are
released under CC0 1.0 public domain. The M-OS/M-OS2 API headers,
`m-os-api-math.c`, `elf2mez.py` and other OS files belong to their respective
repositories and are not copied into this repository (the build compiles the
API helper files from the selected `MOS_ROOT`).
