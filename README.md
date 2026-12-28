# Ecstasy-NX

A static recompilation of **[GTA Tropical Edition (PS2 port)](https://libertycity.net/files/gta-vice-city/207326-gta-tropical-edition-ps2-port.html)**
for the Nintendo Switch. The mod is a total conversion of GTA: Vice City by the Kishinev Group, brought to the PlayStation 2 by er1ch.
Here its PS2 program is translated to C++ and compiled for the Switch, and it starts as native homebrew (`.nro`).

This project is made and tested for this one mod. It is not a general tool for PS2 games.

**This repository contains no game files, and never will.** No disc image, no assets, no translated game code, no finished `.nro`.
You bring your own disc image of the mod, and the `.nro` is built on your own machine; everything made from the disc stays in folders git
ignores. `ecstasy guard` and the CI check that.

## How it works

1. The mod's own PS2 machine code is translated, instruction by instruction, to C++ (static recompilation). No game logic is
   rewritten by hand.
2. The result runs headless on your PC to find code and vector unit programs the static pass cannot see.
3. devkitA64 compiles the same C++ for the Switch. Drawing goes through deko3d, and the emulation, vector unit and drawing threads
   each get a core of their own.

The recompiler and the console runtime come from [ps22switch](https://github.com/DevCrashDay/ps22switch), fetched at a pinned commit
with the changes in [`patches/`](patches). It also stands in for the rest of the console: the sound processor, the graphics chip, the disc.
Everything around it is one Rust program, [`tool/`](tool).

**State:** in the Eden emulator on a PC with an i7-7700, gameplay runs at 55 to 60 of 60 frames a second nearly everywhere, with sound; the first
seconds of the intro film and a few views in the city are slower. It has not been tried on a console yet. Progress and open problems:
[JOURNEY.MD](JOURNEY.MD).

## What you need

- Windows, Linux or macOS, and about 10 GB of free space
- [Rust](https://rustup.rs), git, CMake 3.20 or newer, ninja, curl
- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with `switch-dev` and `switch-sdl2`; set `DEVKITPRO` to its folder
- Linux and macOS: clang 17 or newer and the SDL2 development package (Windows gets both downloaded, with their checksums verified)
- your own disc image of [the mod](https://libertycity.net/files/gta-vice-city/207326-gta-tropical-edition-ps2-port.html)

On Windows without Visual Studio, use Rust's GNU toolchain: `rustup toolchain install stable-x86_64-pc-windows-gnu`, then
`cargo +stable-x86_64-pc-windows-gnu` in place of `cargo` below.

## Build

```
cargo build --release
./target/release/ecstasy doctor
./target/release/ecstasy build path/to/the-mod.iso --copy-disc
```

Copy `out/switch` to the root of the SD card. On a console, start `ecstasy.nro` with title takeover (hold R while starting a game).
In the Eden emulator, copy it to the emulated SD card (`sdmc/switch/ecstasy/`) and open `ecstasy.nro`.

`ecstasy` without arguments lists the single steps.

## License

GPL-3.0-or-later, like ps22switch. The license covers the code in this repository only, not the mod or the game it is based on. This
project is not affiliated with the authors of the mod, with any game publisher or with any console maker.
