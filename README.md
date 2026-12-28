<p align="center"><img src="assets/icon.png" width="256" alt="Ecstasy"></p>

# Ecstasy-NX

A static recompilation of **[GTA Tropical Edition (PS2 port)](https://libertycity.net/files/gta-vice-city/207326-gta-tropical-edition-ps2-port.html)**
for the Nintendo Switch. The mod is a total conversion of GTA: Vice City by the Kishinev Group, brought to the PlayStation 2 by er1ch.
Here its PS2 program is translated to C++ and compiled for the Switch, and it starts as native homebrew (`.nro`).

This project is made and tested for this one mod. It is not a general tool for PS2 games.

**This repository contains no game files, and never will.** No disc image, none of the game's assets, no translated game code, no finished `.nro`.
You bring your own disc image of the mod, and the `.nro` is built on your own machine; everything made from the disc stays in folders git
ignores. `ecstasy guard` and the CI check that.

## How it works

1. The mod's own PS2 machine code is translated, instruction by instruction, to C++ (static recompilation). No game logic is
   rewritten by hand. One number in it is corrected: the mod cannot load its own saves, on a PS2 either.
2. The result runs headless on your PC to find code and vector unit programs the static pass cannot see.
3. devkitA64 compiles the same C++ for the Switch. Drawing goes through deko3d, and the emulation, vector unit and drawing threads
   each get a core of their own.

The recompiler and the console runtime come from [ps22switch](https://github.com/DevCrashDay/ps22switch), fetched at a pinned commit
with the changes in [`patches/`](patches). It also stands in for the rest of the console: the sound processor, the graphics chip, the disc.
Everything around it is one Rust program, [`tool/`](tool).

## Progress (2026-12-28)

It is playable in the Eden emulator, with sound, from a cold start through the first mission and into the city. It has not been tried on a console.

**Working, seen in Eden**

- Gameplay at full speed on an i7-7700 in every place measured (mostly 59 to 60 of 60 frames a second, single seconds at 56): the first mission, a
  view along a whole street, the city by day. Also with 3x upscaling and anti-aliasing. The first eight seconds of the intro film run at 48 to 50.
- Never faster than 100 % either; where a machine is too slow, "Hold full speed" draws fewer pictures instead of slowing the game down
- Launcher, menu in the game (L3 + R3), speed display, quick save and quick load
- The game's settings are kept in a file and survive a quick load; the memory card can be saved more than once
- Wide screen fills a 16:9 screen
- Anti-aliasing and upscaling (2x, 3x), each switched on and off while the game runs

**Left to do**

- The first seconds of the intro film
- Try the game's own saves in Eden. Loading them works in the PC test build since today, from the menu and at the start; an `.nro` with it
  was not built yet
- Load mods; the launcher only lists them so far
- Play the missions to their end (all were started and run for a while by a script, without a fault)
- Try it on a console

How it got here, with all measurements: [JOURNEY.MD](JOURNEY.MD).

## Launcher, menu, settings

A launcher comes up before the game. In the game, pressing both sticks (L3 + R3) opens the same pages:

- **Picture:** anti-aliasing (on or off), upscaling (off, 2x, 3x), a crisp or soft filter, the picture's shape, a speed display
- **Game:** wide screen, brightness, trails, subtitles, radar and HUD, as in the game's own menu. With wide screen on, the game draws
  for a 16:9 screen and the picture fills all of it; with it off, it stays 4:3.
- **Speed and sound:** "Hold full speed" draws fewer pictures where a place is too much for the machine, instead of slow motion. The game never
  runs faster than on a PS2 either way. Volume, and whether the launcher comes up at all (hold L at the start to see it again).
- **Menu**, in the game only: quick save and quick load

Everything is kept in `settings.ini` next to the program, also what is changed in the game's own menu. The page "Mods" lists the folders in
`mods`; loading them is not built yet.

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

The launcher and the menu use the typeface Aileron by Sora Sagano (CC0).
