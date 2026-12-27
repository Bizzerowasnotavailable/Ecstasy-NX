# Journey

Progress log of the static recompilation of GTA Tropical Edition (PS2 port), a mod of Vice City, for the Switch. Newest entries at the bottom. A result is only written here once it was seen.

## Rules of the project

- **No game files in the repository, ever.** That covers the disc image, anything extracted from it, and anything made from it:
  the translated C++, recorded vector programs, memory dumps, screenshots and finished `.nro` files.
- **The game's own logic runs.** Its machine code is translated instruction by instruction on the user's machine.
  Nothing about the game is rewritten from guesses.
- **Build tools run on Windows, Linux and macOS.** They are written in Rust. No PowerShell, no WSL.
- The renderer is deko3d.

## How it fits together

| Part | Where it comes from |
|---|---|
| EE (main processor) code | Translated from the user's disc to C++ by ps22switch's `eerecomp`, compiled by devkitA64 |
| VU0/VU1 programs | Recorded by a headless run on the PC, translated by `vurecomp` |
| IOP, SPU2, GS, disc, memory card | ps22switch's runtime |
| Drawing | ps22switch's deko3d backend |
| Orchestration | `tool/` in this repository (Rust) |

## Log

### 2026-12-27: feasibility

- The disc boots a single R5900 executable. It has no code windows it rewrites and no relocatable modules.
- `eerecomp` translated 820,049 instructions in 4,404 functions to 204 C++ units, with no rejected entry points.
- ps22switch's Switch build required the Vulkan driver NVK even when drawing with deko3d. It was only a link leftover:
  `patches/0001` removes it.
- devkitPro's CMake files refuse to load outside msys2 on Windows. `cmake/switch-toolchain.cmake` gets past that check, so an
  ordinary CMake works.
- The first headless run stopped before its first frame: the start-up code walks a table of 75 constructors that `eerecomp` does not
  recognise (the compiler passes the table's bounds as arguments). `tool/src/seeds.rs` finds such tables statically.
- **First working run (PC, headless):** 3,600 frames on two input routes, no missing code. Seen in the captured frames: the intro film,
  the loading screens, the opening sequence and the first cutscene with subtitles. 15 vector programs recorded.
- Emulators of the yuzu family start an `.nro` without the homebrew environment, and the host then looked for its files in a fixed
  folder of another project. `patches/0002` uses `sdmc:/switch/ecstasy/`.
- The Switch has no compiler to translate missed code while the game runs. `PS2_EE_INTERP=1` in `config/launch.txt` lets the interpreter
  run such code, which is slow but does not stop the game.

## Open

- [ ] The person who reported 15 frames a second has not tried the current `.nro` yet. In the separate copy of Eden it gets from a cold start
  to gameplay with buttons pressed by a script.
- [ ] Gameplay runs at 31 to 46 of 60 frames a second in Eden on an i7-7700.
- [ ] Sound was measured, not listened to. It is silent for about 30 s of the loading screens; not compared with the PC build.
- [ ] `PS2_IOP_RPC_USEC=50` is an estimate. It changes neither picture nor sound of the film; gameplay was not compared with and without it.
- [ ] The first word of the mission text "Kill convoy guards!" is drawn almost black, on the PC build too. Unknown whether that is a fault.
- [ ] Gameplay was reached on the PC with a hand-made button route from a saved state. `ecstasy explore` now presses a button every second
  to get there by itself, but has not been run that way. Code and vector programs of later missions are not recorded.
- [ ] `ecstasy nro --record` has not been run: the recording `.nro` came from a script with the same options.
- [ ] During one transition the letterbox bars show leftovers of the loading screen. Unknown whether the original does that too.
- [ ] Nothing was started on a console. Linux and macOS are untested, and the CI has never run.

### 2026-12-27: the Switch build that seemed to hang

- The first `.nro` build was stopped by hand after about ten minutes. It was not stuck: 224 of 225 game files were done, and one
  compiler was still working on `vu1_000.cpp`, 4.7 MB with all 66 recorded vector programs. One file can only use one core.
- `vurecomp` limits the recordings in a file, but not the jump targets each recording brings along. `patches/0003` starts a new file
  every two programs, and leaves out debug information for them (a third of the compile time, same code size).
- Measured: the single file did not finish in 100 s at any optimisation level. The split files take 87 s together on 7 cores.
- `ecstasy` now shows how far a build is.
- **First `.nro` built** (38 MB): the last 33 vector files, link and packaging took 103 s. Not started anywhere yet; next is a test in Eden.

### 2026-12-27: the first test in Eden stopped at the second frame

- Eden showed nothing and had to be closed. It was not memory: all of the renderer's blocks were allocated and the first frame was
  presented. The log ended while waiting for the second frame's drawing. The same `.nro` did the same in a separate copy of Eden.
- **Cause 1, the wait:** the program that enlarges the picture to the screen reads video memory in 209 places (37,440 words of code).
  Eden needs about 0.15 to 0.3 s for each place, so it was still translating after a minute. `PS2_LOOK=0` in `config/launch.txt` selects
  the small one, which has 12. ps22switch measured 18 ms against 1.5 ms a frame for the two on a console, so it stays the default there too.
- **Cause 2, missing programs:** Eden's shader translator does not know the instruction IMAD. `uam` only uses it to divide integers by a
  number known at run time, which seven programs did (texture uploads, copies, snapshot, drawing from a frame buffer).
  `patches/0004` divides through floating point with two corrections instead. Checked on the PC against real division: 115 million
  pairs, also with an inexact reciprocal, no difference.
- Without those divisions devkitPro's own `uam` writes the same bytes as the patched one ps22switch asked for: 41 programs compared equal
  to the shipped table, only the seven changed. The generator now refuses a program that contains the instruction.
- **Seen in Eden with the new `.nro`:** intro film, loading screens, the opening titles and two cutscenes with subtitles, no hang.
  The loading-screen leftovers in the letterbox bars appear here as well.
- **Link-time optimisation tried and not used** (`PS2_SWITCH_LTO=ON`). One run each in Eden from the same saved state, nothing else running:
  45.4 against 44.6, 37.0 against 37.2 and 30.6 against 31.1 frames a second over the same frames (without and with it). The pictures of
  the optimised build also lacked buildings, doors and people at about the same moments. Not examined whether that was a fault or only
  an earlier moment of the scene.
- Leads for speed from those runs: the emulation thread waits about 7 ms a frame for the sound although the game is already slower than
  real time, and in the second cutscene about 420 VU1 programs a second run in the interpreter, next to the VU0 program at 03A0.

### 2026-12-27: speed

A test in Eden reported about 15 frames a second and gave up in the cutscenes. "Frames" are the PS2's picture periods: 60 is full speed.
All speeds are from the separate copy of Eden on an i7-7700, one run each, with the sampling profiler on.

| Scene | Before | After |
|---|---|---|
| Intro film | 13 to 16 | 33 to 40 |
| 3D opening | 37 to 41 | 59.9 |
| Gameplay, first mission | not measured | 25 to 28, then 23 to 33 with the last change below |

- Film and opening were measured before that last change and not again after it. For gameplay the two ranges are the last seconds of one
  run each. The later run also had slower stretches (20 to 30, one second at 14), so how much the last change gave is not certain.

**What was slow, and what changed**

- **Film, sound driver:** the game asks the driver in a loop where the sound is. Answered at once, it asked 666 times a frame.
  `PS2_IOP_RPC_USEC=50` makes each call cost the sound processor time. The 50 microseconds are an estimate, not measured on a PS2.
- **Film, thread switching:** the game's threads hand over to each other without doing anything until the next event. Whole rounds of that
  are skipped now, and the runtime finds its threads in a flat list.
- **Film, memory allocation:** threads waited for each other's lock, 13 % of the samples. Small blocks now come from a store per thread.
- **Media instructions:** they were compiled as loops over single bytes. They use NEON now. Compared with the plain loops in Eden: 0 of 73
  instructions differ, 40,000 rounds each.
- **3D opening, frame limiter:** it slept 29 % of the time although the game was late, because long and short frames alternate and it
  forgot the lateness after each one. It now carries up to four frames of it over.
- **3D opening, VU0 program 03A0:** `vurecomp` refused this collision test, called about 3,000 times a frame, so the interpreter took 30 %
  of the time. Each subroutine call in a VU0 program now gets its own copy of the subroutine, which makes it translatable. Checked against
  the interpreter on the PC from the opening into gameplay: 2,839,556 calls, no mismatch.
- **Gameplay, waiting for the GIF:** the game's DMA interrupt handler reads `GIF_STAT` about 12,000 times a frame until the last transfer
  is over. The runtime knows when that is and skips the turns up to there.

**Is it still the same game?** The whole machine state was saved after the same number of frames on the PC and compared.

- Against a build from before the flat thread list, the VU0 and the `GIF_STAT` change: 0 bytes differ in the film (60 frames), the 3D
  opening (200) and gameplay (300, with a button held). The first version of the `GIF_STAT` skip failed this with 4.4 million bytes: it
  overslept when the transfer ended between a read and the end of that turn.
- Skipping the threads' idle rounds, on against off, in the film (60 frames): the same clock and memory. Seven positions in the queue of
  ready threads are all 29 higher. They are only compared with each other, so the order is the same. Why 29 was not looked into.
- Both ran without `PS2_IOP_RPC_USEC`, which is meant to change the timing.

**Gameplay reached (PC, headless):** cutscenes skipped with Cross, then the first mission with HUD and radar, the pause map and "Wasted".
Recorded so far are 21 VU1 and 3 VU0 programs, and none is refused. In the gameplay run in Eden no VU1 program needed the interpreter.

**Where gameplay spends its time now:** mostly in the translated game code itself, spread over many functions, then the two VU0 programs
(13 %). No single wait stands out any more, so the next step is a profile-guided build.

### 2026-12-27: sound, and a build guided by a profile

A power cut interrupted the work. Nothing was damaged; the recording `.nro` had just been built and was run afterwards.

**Sound stopped for good after half a second**

- Seen in Eden: SDL took 21 blocks of sound (0.45 s) and then none. The volume meter Windows keeps for Eden showed the same.
- SDL 2.28.5's driver for the Switch waits until its new buffer's state is exactly "playing". libnx marks a buffer that has already run out
  "done" without that step, so one delay of about two buffers makes SDL wait forever. This is read from the machine code of both. The
  thread was not caught in that loop.
- `host/switch_audio.cpp` plays through `audout` instead and never waits for a state. Seen: sound from the fifth second to the end of a 52 s
  run of the film, and through a 235 s run from a cold start except for the loading screens.
- It is the right sound: the peaks in what Eden's device got are the ones the sound chip puts out on the PC (the key clicks of the film),
  stretched because the film runs slower than real time.
- `PS2_IOP_RPC_USEC=50` on against off on the PC, 33.4 s of the film: no sound sample differs, and neither do 33 pictures.

**Profile-guided build**

- Recorded in Eden from three saved states (film, 3D opening, gameplay with buttons), stored with `ecstasy profile`, used by `ecstasy nro`.
  The build takes 14 minutes. The translated game code fits the profile everywhere.
- Speed over the same frames, two runs each in turns, profiler off:

| Scene | Plain | Guided |
|---|---|---|
| Intro film | 41.7, 42.4 | 44.9, 44.7 |
| 3D opening | full speed | full speed |
| Gameplay, no buttons | 34.0, 34.4 | 36.0, 35.9 |
| Gameplay, buttons the recording did not have | 36.9, 37.6 | 40.8, 39.6 |

- The earlier table was measured with the sampling profiler on, so the two cannot be compared.
- **Same game:** both builds saved the whole machine state in Eden after the same frames, film (500), opening and cutscene (1,900) and gameplay
  with buttons (600): 0 bytes differ. The pictures of the guided build show buildings, people and subtitles, unlike the link-time optimised one.
- The profile is made from the game and stays in `work`. A fresh checkout builds the plain `.nro` until its owner records one.

**Cold start in Eden** with the packaged files and Cross pressed once a second: film, loading screens, cutscene, then over two minutes of the
first mission with HUD, radar and sound, at 31 to 46 frames a second. No missing code.

The changes to ps22switch are now `patches/0005` (speed, profile) and `patches/0006` (sound). All six on a clean copy give the tree this was
built from.
