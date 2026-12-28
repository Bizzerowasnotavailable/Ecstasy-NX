<p align="center"><img src="assets/icon.png" width="220" alt="Ecstasy"></p>

<h1 align="center">Ecstasy-NX</h1>

<p align="center">
  <a href="https://libertycity.net/files/gta-vice-city/207326-gta-tropical-edition-ps2-port.html"><b>GTA Tropical Edition (PS2 port)</b></a>
  as native Nintendo Switch homebrew, by static recompilation
</p>

<p align="center">
  <a href="https://github.com/Bizzerowasnotavailable/Ecstasy-NX/actions/workflows/ci.yml"><img src="https://github.com/Bizzerowasnotavailable/Ecstasy-NX/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
</p>

<p align="center">
  <a href="#progress-and-roadmap">Progress and roadmap</a> · <a href="#mods">Mods</a> · <a href="#build">Build</a> · <a href="JOURNEY.MD">Journey</a>
</p>

The mod is a total conversion of GTA: Vice City by the Kishinev Group, brought to the PlayStation 2 by er1ch. Here its PS2 program is translated
to C++ and compiled for the Switch. This is a recompilation of that one mod, not a general tool for PS2 games.

> **No game files here, and there never will be.** No disc image, no assets, no translated game code, no finished `.nro`. You bring your own
> disc image of the mod, and everything is built on your own machine. `ecstasy guard` and the CI check that.

## Progress and roadmap

Playable in the Eden emulator, with sound, from a cold start through the first mission and into the city. A box is ticked once the result was
seen, not when the code is written.

**1. The game runs** ✅

- [x] The PS2 program translated to C++, compiled for the Switch
- [x] Picture (deko3d), sound, controller, disc, memory card
- [x] From a cold start through the first mission into the city, in Eden
- [x] Missions 1 to 30, 15 vehicles, 9 interiors and all weather run for a while without a fault (by a script, on the PC)

**2. Fast and comfortable** 🔧 nearly done

- [x] Full speed in gameplay on an i7-7700, also with 3x upscaling and anti-aliasing; never faster than 100 %
- [x] A launcher before the game, a menu in it (L3 + R3) with quick save and quick load
- [x] Real wide screen, upscaling (2x, 3x), anti-aliasing, each switched while the game runs
- [x] Settings are kept, also what is changed in the game's own menu
- [x] The mod's own saves can be loaded (on the PC)
- [ ] The same in Eden: built in, not tried yet
- [ ] The first 8 seconds of the intro film at full speed (48 to 50 of 60 now)

**3. Mods** 🔧 in work

- [x] Lua scripts that run the game's own commands, at full speed in Eden
- [x] Changed data: handling, texts, whole files, single models in the archives (on the PC)
- [x] `ecstasy mod check` and `ecstasy mod test`
- [x] Downloading them from GitHub in the launcher, tried in Eden
- [x] 60 fps instead of the game's own 30, as a mod: 35 to 60 in Eden, depending on the scene
- [ ] A mod made from start to end by an AI agent that has only the guide

**4. Proven**

- [ ] On a real console: speed, memory, controllers, sound
- [ ] The story played to its end

## Mods

Mods live in a repository of their own: **[Ecstasy-NX-Mods](https://github.com/Bizzerowasnotavailable/Ecstasy-NX-Mods)**. It has examples and
a guide that an AI agent can follow from an idea to a pull request.

- **Scripts in Lua.** 805 commands of the game's own script language are there as functions, and the game itself runs them:
  `game.create_car(141, x, y, z)`.
- **Changed game data.** Handling, texts, whole files, single models in the archives. A mod says what to change, and the change happens in the
  player's own copy when the game starts.
- **Getting them.** The launcher's page "Get mods" downloads from the repository and checks every file. Your own go into `mods/<name>/` next to
  the program; the page "Mods" switches them on.

Mods are made and tested on a PC:

```
ecstasy mod check mods/my-mod     what is wrong with it, without the game
ecstasy mod test mods/my-mod      plays the game with it, without a window: messages, errors, pictures
ecstasy mod disc DATA/HANDLING.CFG    prints a file of your disc
ecstasy mod commands              all commands with their values
```

## Build

You need about 10 GB of free space and

- Windows, Linux or macOS with [Rust](https://rustup.rs), git, CMake 3.20 or newer, ninja and curl
- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with `switch-dev`, `switch-sdl2` and `switch-mbedtls`; set `DEVKITPRO` to its folder
- Linux and macOS: clang 17 or newer and the SDL2 development package. Windows gets both downloaded, with their checksums verified.
- your own disc image of [the mod](https://libertycity.net/files/gta-vice-city/207326-gta-tropical-edition-ps2-port.html)

```
cargo build --release
./target/release/ecstasy doctor
./target/release/ecstasy build path/to/the-mod.iso --copy-disc
```

Then copy `out/switch` to the root of the SD card.

- **Console:** start `ecstasy.nro` with title takeover (hold R while starting a game).
- **Eden:** copy it to the emulated SD card (`sdmc/switch/ecstasy/`) and open `ecstasy.nro`.

On Windows without Visual Studio, use Rust's GNU toolchain: `rustup toolchain install stable-x86_64-pc-windows-gnu`, then
`cargo +stable-x86_64-pc-windows-gnu` in place of `cargo`. `ecstasy` without arguments lists the single steps.

## How it works

1. The mod's own PS2 machine code is translated to C++, instruction by instruction. No game logic is rewritten by hand. One number in it is
   corrected: the mod cannot load its own saves, on a PS2 either.
2. The result runs headless on your PC to find code and vector unit programs that the static pass cannot see.
3. devkitA64 compiles the same C++ for the Switch. Drawing goes through deko3d; the emulation, vector unit and drawing threads get a core each.

The recompiler and the console runtime come from [ps22switch](https://github.com/DevCrashDay/ps22switch), fetched at a pinned commit with the
changes in [`patches/`](patches). It also stands in for the rest of the console: sound processor, graphics chip, disc.

| Folder | What is in it |
|---|---|
| [`tool/`](tool) | The program `ecstasy`, in Rust: builds everything, checks and tests mods |
| [`port/`](port) | Launcher, menu, settings, mods |
| [`patches/`](patches) | The changes to ps22switch |
| [`config/`](config) | The places in the game that the port listens to |

How it got here, with all measurements and mistakes: [JOURNEY.MD](JOURNEY.MD).

## License

GPL-3.0-or-later, like ps22switch. It covers the code in this repository only, not the mod or the game it is based on. This project is not
affiliated with the authors of the mod, with any game publisher or with any console maker.

The launcher and the menu use the typeface Aileron by Sora Sagano (CC0). Mods run on [Lua](https://www.lua.org) (MIT), fetched when building.
