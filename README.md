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

- Raspberry Pi Pico / another RP2040 board running **murmulator-os v0.5.2 or
  newer** (M-API v27);
- VGA output with the `/MOS/vga.drv` driver from the murmulator-os release
  (the built-in driver only supports text mode; the apps need graphics mode
  **7 = 320×240, 8 bpp**);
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

The application switches VGA to mode 7, draws into the 320×240×8 framebuffer
and restores the previous text mode on exit. If mode 7 is unavailable, it
prints an error and returns to the command prompt.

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
- The internal framebuffer is 64×64 with 8-bit RGB332 colors, exactly like
  the ESPboy demos. `mos_platform.c` upscales it to 320×240 using
  nearest-neighbour scaling (5× horizontally, 3.75× vertically) and converts
  RGB332 to the RGB222 format expected by the 8-bit VGA driver.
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
cleanly to MEZ with the murmulator-os `elf2mez.py` tool. Hardware testing on
an RP2040 board still needs to be done.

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
