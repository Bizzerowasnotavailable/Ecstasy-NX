# Ecstasy

Build tools that turn a PlayStation 2 disc image **you own** into a native Nintendo Switch homebrew (`.nro`), on your own machine.
Made for the "GTA 6 PS2" mod of Vice City.

**This repository contains no game files, and never will.** No disc image, no assets, no translated game code, no finished `.nro`.
You bring your own disc image; everything made from it stays in folders git ignores. `ecstasy guard` and the CI check that.

## How it works

1. The game's own PS2 machine code is translated, instruction by instruction, to C++ (static recompilation). No game logic is
   rewritten by hand.
2. The result runs headless on your PC to find code and vector unit programs the static pass cannot see.
3. devkitA64 compiles the same C++ for the Switch. Drawing goes through deko3d, and the emulation, vector unit and drawing threads
   each get a core of their own.

The recompiler and the console runtime come from [ps22switch](https://github.com/DevCrashDay/ps22switch), fetched at a pinned commit
with the changes in [`patches/`](patches). Everything around it is one Rust program, [`tool/`](tool).

Progress and open problems: [JOURNEY.MD](JOURNEY.MD).

## What you need

- Windows, Linux or macOS, and about 10 GB of free space
- [Rust](https://rustup.rs), git, CMake 3.20 or newer, ninja, curl
- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with `switch-dev` and `switch-sdl2`; set `DEVKITPRO` to its folder
- Linux and macOS: clang 17 or newer and the SDL2 development package (Windows gets both downloaded, with their checksums verified)
- your own disc image

On Windows without Visual Studio, use Rust's GNU toolchain: `rustup toolchain install stable-x86_64-pc-windows-gnu`, then
`cargo +stable-x86_64-pc-windows-gnu` in place of `cargo` below.

## Build

```
cargo build --release
./target/release/ecstasy doctor
./target/release/ecstasy build path/to/your-disc.iso --copy-disc
```

Copy `out/switch` to the root of the SD card. On a console, start `ecstasy.nro` with title takeover (hold R while starting a game).
In the Eden emulator, copy it to the emulated SD card (`sdmc/switch/ecstasy/`) and open `ecstasy.nro`.

`ecstasy` without arguments lists the single steps.

## License

GPL-3.0-or-later, like ps22switch. This project is not affiliated with any game publisher or console maker. The license covers these
tools only, not the game you use them with.
