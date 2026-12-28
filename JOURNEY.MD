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

- [ ] Loading the game's own saves, the settings put back after it, and the ten new vector programs were only seen in the PC build. No `.nro` was
  built from them yet; it needs a new profile first (`ecstasy nro --record`, play, `ecstasy profile`, `ecstasy nro`).
- [ ] Mods are listed in the launcher and the choice is remembered, but nothing loads them.
- [ ] The person who reported 15 frames a second has not tried the current `.nro` yet. In the separate copy of Eden it gets from a cold start
  through the first mission and into the city with buttons pressed by a script.
- [ ] The first eight seconds of the intro film run at 48 to 50 of 60 frames a second in Eden on an i7-7700. The thread that runs the game is the
  limit, and its time is spread thin: the film's translated code 32 %, the stand-in for the film chip 18 %, DMA 8 %, sound processor 8 %.
- [ ] Sound was measured, not listened to. It is silent for about 40 s between the skipped film and the first cutscene, mostly loading
  screens; not compared with the PC build.
- [ ] `PS2_IOP_RPC_USEC=50` is an estimate. It changes neither picture nor sound of the film; gameplay was not compared with and without it.
- [ ] Missions 1 to 30 were each started by a script and run for 50 s with random buttons, not played to their end by a person. Vector
  programs for some mixes of fog and clipping were never met; if a place needs one, it runs in the interpreter, slowly.
- [ ] Nothing was started on a console. The CI builds and tests the tool on Windows, Linux and macOS, but a whole build of the game was only made
  on Windows.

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

### 2026-12-28: full speed in gameplay

Three threads share the work: one runs the game, one the vector unit, one draws. In gameplay the first was too slow for 60 frames a second, and
once it was faster, the third. All speeds are from the separate copy of Eden on the i7-7700, two runs each in turns, profiler off, with the
graphics settings of the Eden that is used for playing.

| Scene | Yesterday, plain | Yesterday, guided | Now, guided |
|---|---|---|---|
| Intro film | 40.7, 43.4 | 45.9, 45.8 | 56.0, 52.8 |
| 3D opening | 59.8, 59.7 | 59.8, 59.8 | 59.7, 59.6 |
| Gameplay, no buttons | 35.2, 34.9 | 37.0, 37.0 | 58.7, 59.0 |
| Gameplay, buttons the recording did not have | 38.1, 38.1 | 40.4, 40.4 | 58.8, 58.6 |
| City by day, buttons | 54.3, 54.0 | 56.2, 56.0 | 59.5, 59.3 |

**The thread that runs the game** (`patches/0007`, `0008`, `0010`)

- **Memory:** every load and store of the translated code asked whether its address is ordinary memory. In Eden every question ends a translated
  block: 25 cycles of the PC's processor for a load with it, 5 to 6 without (a small test program). The translation now asks once per register
  and keeps the pointer until the register changes. If the answer is no, the interpreter goes on from that instruction, so the result is the
  same. `ecstasy explore` collects the places where that happens (455, hardware registers and uncached memory); those keep the question.
- **Float arithmetic:** the same rules without a branch per rule. Compared with the rules as written down: 3.5 million combinations of extreme
  values and 2.4 billion random rounds of 8 operations, no difference in results or flags.
- **VU0 programs:** one branch per instruction, and the processor turns tiny numbers into zero itself, which it was already set to do. The two
  collision programs had taken 20 % of this thread.
- **Waiting:** loops that wait for an answer of the sound processor by calling a small function are skipped up to the next event, like those
  without a call (4 % of the thread). The film's threads that only hand over to each other are recognised without following them again each
  time: 52 to 56 frames a second.
- Display lists, DMA and memory copies got shorter ways for the usual case.

**The thread that draws** (`patches/0009`)

- The game moves about 270 textures through the last 1.3 MB of graphics memory for every picture. One picture of gameplay needed 459 commands to
  the graphics chip for uploads, 239 for palettes and 106 for decoding textures. Now it is 38, 32 and 5 (counted on the PC, the same 100
  pictures). The thread went from 21 to 9.5 ms a frame in the slowest scene.
- **Uploads and palettes** were kept apart whenever they shared a page of 8 KB, and a small texture's palette lies in the texture's own page. Now
  the blocks of 256 bytes count.
- **Decoded textures** were known by their place in graphics memory, and the game puts a texture somewhere else every time. Now they are known
  by their contents.
- **A fault of ps22switch** came to light with that: a palette was still taken from an older copy after its memory had been overwritten, if other
  palettes had been loaded in between. In this game the page rule had hidden it.
- **Triangles:** two of three draw nothing. Whole-number arithmetic sorts them out before anything is written.
- The thread still waits for the graphics chip, because one package at a time is on its way. That fell from 4 to 1 ms a package and limits
  nothing any more, so ps22switch's deko3d renderer itself was left alone.

**Is it still the same game?** The whole machine state, graphics memory included, was saved after the same frames by yesterday's plain build and by
the new one.

- In Eden 0 bytes differ in gameplay with buttons (600 frames), the opening and cutscene (1,900) and the city by day (600). In the film (500)
  7 bytes differ: the places of the sound processor's threads in their queue, all lower by one. They are only compared with each other.
- On the PC 0 bytes differ in gameplay (600), opening (500) and film (750).
- Such a comparison needs Eden's accurate setting for the graphics chip. With the fast one, two runs of the same `.nro` already differ.

**Cold start in Eden** with the packaged files and buttons pressed by a script, 5 minutes: film, cutscene, the first mission passed, "Busted!", the
second character by day, on foot and in a stolen police car. The film's first seconds ran at 38 to 50 frames a second. From the first mission on,
92 % of the seconds were at 55 or more; the last half minute, a view along a whole street, at 45 to 60. Sound in the film and from the first
cutscene to the end; the 40 s between them, mostly loading screens, are silent. The pictures were looked at, nothing is missing.

**On the PC** `ecstasy explore` now gets from a cold start into the first mission by itself, and one of its two routes passes it. Two runs of 14,400
frames with random buttons after that met no missing code, no new vector program and no new place that reaches a device.

### 2026-12-28: launcher, menu, settings, wide screen, 2x and 3x

The `.nro` starts with a launcher now, and both sticks (L3 + R3) open the same pages in the game. That code is the port's own and lives in
`port/`; ps22switch only got the hooks for it (`patches/0014`). It was used in Eden with the Switch's buttons.

**Settings.** The game keeps its options only inside a save game, so they were gone whenever it was closed without saving. The place of each
option was found by switching it in the pause menu and comparing the PS2's memory before and after; the limits are those of the menu's code.
They go to `settings.ini` as soon as the player changes one, and back into the game wherever it sets them itself: at its start, at a new game,
after loading a save game (that last one is only read in the code, never run).

**Wide screen.** The game has the option: it draws for a 16:9 television and squeezes that into its 4:3 picture, for the television to stretch.
The picture now follows it, 16:9 with the option on and 4:3 with it off. Compared on two pictures of one place: the game's wide mode shows the same
width of the scene and cuts it at the top and the bottom; radar and HUD are stretched. That is what the game draws, so it was left like that.

**Anti-aliasing and upscaling** (`patches/0013`) are two separate switches. Upscaling draws the game at 2x or 3x the PS2's resolution. At first
it did nothing: the game leaves its drawing limits open at 2048 x 2048, and a check of the size refused that. Anti-aliasing smooths the edges of
the finished picture, at every resolution.

**100 % speed, neither less nor more.** The game counts the refreshes of the screen and moves everything by the time that passed.

- After a hitch the limiter made up for four refreshes, so the game ran up to 4 % too fast for a second. Now it is one, and the sound may steer
  the clock by half a percent instead of one.
- "Hold full speed" (on unless switched off): when the machine is late, the game's thread is held for a refresh or two. The game then makes
  fewer pictures and moves further in each, as on the PS2 in a heavy scene. Forced on the PC to 20 pictures a second over 1,200 refreshes: 414
  pictures instead of 620, and the clock in the game had moved by 20 minutes instead of 19.

**Speed** (`patches/0011`, `0012`)

- **Vector programs:** nearly nobody reads the flags of the vector units, but every instruction kept them. A program now has a second, quick form
  where the translator works out which flags count; the full form runs when it matters.
- **Float arithmetic:** operations in a row are checked together instead of one by one.
- **Disc:** the thread that runs the game stood still for the file system at every read. Another one fetches the data now, in the time the PS2's
  drive would need anyway.

**Faults that only showed in Eden with real buttons**

- **Saving worked once.** The Switch does not rename a file over an existing one, so `settings.ini` and the memory card were written the first
  time and never again. The same goes for a console. An interrupted write is put right at the next start.
- **No sound after the launcher.** Eden goes on treating memory that was a screen buffer as the graphics chip's; a thread's stack in it failed.
  The launcher keeps its 11 MB now.
- **Lost button presses in the launcher:** drawing its background took half a second. Now 7 ms.
- **A and B were swapped in the menu**, because the game's Cross is the lower button.
- **Switching anti-aliasing on froze the picture for 8 s.** Eden logs a warning for every place of a shader that reads the picture, and this one
  had 116. Written with loops it has a few. On one still picture 2.6 % of the dots change, all at edges; switched off, the old picture is back.
- **The launcher's upscaling did not count at the start.** ps22switch's own `keys.ini` remembers the size of the last run, and that won.
- **A quick load took the settings back** to those of the quick save, and they went into `settings.ini` as if the player had chosen them.
- **A quick load took 3.1 s**, because the file was read in small pieces. Now 0.13 s.

**Is it still the same game?** The machine state after the same frames on the PC, this build against the last one: 0 of 46 million bytes differ in
the street scene (300), the city by day (500, with buttons) and the film (500). In the first mission (500, with buttons) 2 bytes differ, the
sticky overflow and invalid bits of the float unit's status, which no instruction of the game reads. At 1x the pictures of three scenes are the old ones, dot
for dot. In the first mission thin lines in the sky are new; the exact way of drawing (on the processor's rules, slow) shows them too.

**Speed**, guided by a new profile from six scenes, on a quiet PC. "Before" is the build of the entry above. Refreshes a second, 60 is full speed;
the time to spare is what the thread that runs the game has left of the 16.7 ms of a refresh.

| Scene in Eden | Before | Now |
|---|---|---|
| First mission, on foot, buttons pressed | 52 to 61 | 56 to 60, 3.8 ms to spare |
| Along a whole street, buttons pressed | 58 to 60 | 59 to 60, 7.6 ms to spare |
| City by day, buttons pressed | 57 to 61 | 57 to 60, 7.5 ms to spare |
| Intro film, first 8 s | 43 to 48 | 48 to 50 |
| Intro film after that | 54 to 61 | 54 to 61 |

With 3x and anti-aliasing together the first mission holds 60 too, with no picture dropped in 23 s and 2.9 ms to spare.

**The Eden used for testing was slower than the one people play with**, so earlier numbers here are too low. It is the command-line version. Its main
loop takes a whole core (`SDL_MAIN_CALLBACK_RATE=60` stops that), and each of the shader warnings above costs it 6 ms, 0.4 ms in the windowed
version. That made single seconds of 30 to 45 frames which looked like the game's fault.

**Cold start in Eden** through the launcher with the Switch's buttons: 2x chosen there, film with sound, loading screens, first cutscene.

### 2026-12-28: saves that load, and places nobody had been to

**The game's own saves.** Saving worked, loading never did: the menu went back to its list without a word. The game checks a save before it loads
it and reads at most 8 blocks for that; this mod's saves have 9, so it takes the length of the ninth for the checksum. Run entirely in the
interpreter it refuses the same file, so a PS2 does too: a fault of the mod.

- `ecstasy translate` now changes that one number (8 to 16, at 00406D3C) in the program it takes from the disc. The disc image stays as it is.
  This is the only place where the game's own code is changed.
- Seen on the PC, in the translated build: saved, loaded from the pause menu, saved again into the second slot, and after a cold start the game
  loaded the newer of the two by itself, as Vice City does.
- **A mistake of the last entry:** the two hooks that put `settings.ini` back after a load sat in the code that writes a save. They were only
  read in the code, never run. Now they are in the code that loads: a save with other settings was loaded, and the player's three came back.

**Places nobody had been to.** 68 scenes ran on the PC for 50 s each with random buttons: missions 1 to 30, seven kinds of weather by day and by
night, 15 vehicles, 9 interiors; and six runs of 250 s from a cold start or a saved state. None stopped, and a picture of each looked right.

- No code was missing. 13 instructions, 11 of them in saving and loading, reached a device where the translation expected memory; they are
  known now.
- Two vector programs were missing. One is a jump target that only another jump target leads to. `vurecomp` follows them all the way now, 114
  programs instead of 104 (`patches/0011`), and the other one did not come up again either.
- Twelve of the scenes again with the new build: all 60 pictures are the same, byte for byte.

**Two odd pictures that are the mod's own.** The interpreter makes the same ones, and the reason is in the game's code and files:

- For a second between two islands, palm trees in wrong colours, also as leftovers in the letterbox bars. The mod's `SPLASH1.TXD` says it has
  smaller copies of its picture, which it has not, so the game looks for the palette three blocks behind it.
- The first word of "Kill convoy guards!" is black. The game draws a text's shadow first, and a colour code in the middle of the text leaves the
  shadow's black for the beginning of the text itself.

### 2026-12-28: mods

The launcher listed mods but could not load them. Now a mod is a folder with a `mod.ini` and any of three things: `files/` (whole files in place
of the disc's), `data.lua` (changes files and texts before the game starts) and `main.lua` (runs with the game). **The PC came first; the Switch is at the end of
this entry.**

**The game runs the commands itself.** Lua does not imitate the game. Each time the game runs its scripts, the host puts a script thread of its own
at the head of the list. Whenever that thread is about to take a command, Lua goes on until it wants one, and that command is written where the
thread reads. The answer comes from the thread's own values. At the end of the turn the thread is taken out again, so no save game holds it. Three
places in the game's code are enough for this (`config/probes.txt`). 805 commands are known; their numbers, names and
kinds of values come from the modding community's list.

**Changed files** take the place of the disc's when it is opened; the image stays as it is. One archive holds all models, and there two things
went wrong:

- A file behind the end of the image is out of reach, because the game keeps places in 20 bits. The disc has six copies of this archive to
  spare the PS2's drive, so changed files go into the first ones.
- With all copies pointed at the first archive, a new game stayed black. Three short runs told the reason: the game checks that a copy is as
  large as the archive and somewhere else, and stops otherwise. A copy that is nowhere passes, and the game leaves it out by itself.

Seen: a Cheetah with the model and textures of the Infernus, under the name "Not a Cheetah".

**For people and their AI agents**, the tool got `ecstasy mod`: `check` reads the scripts without the game (syntax, names nobody defines, commands the
game does not have, wrong number of values), `test` plays a new game with the mod in 40 s and leaves its messages, errors and pictures. The mods
have a repository of their own, and the launcher a page that downloads them, each file checked against the SHA-256 of a list.

**Learned while trying it:**

- L1 + R1 looked like a good start for a mod's buttons, until the first mission passed itself: the game's scripts use L1. They never ask for L2, R2,
  up or down, so the examples use L2 + R2.
- Words before the first colour of a text were black in mods too (see above). The host puts `~w~` in front now.
- Tests began in the middle of the first mission's shooting. The tool now passes it and puts the player into a street by day.

**A car's name could stop the game.** With the example `speedometer` everything stood still as soon as the player sat in a car. The game was
counting lines (0x2CE3C0): a word wider than the line begins a new line, where it is still too wide, and so on for ever. The width is
whatever was used last. The game's own texts set it; a text drawn by a script leaves it at 182, and "Infernus" in the large letters is wider.
`draw_text` sets 640 now, and the same drive goes on, with 45 to 152 km/h on the screen.

**On the Switch, in Eden.** The first `.nro` with mods ran at once: the bodyguard comes, the car stands there and can be entered, speed and place are
drawn, at 97 to 101 %. Downloading took three tries:

- With curl and the console's own encryption, every connection ended with "SSL connect error". Eden's source shows why: its ssl service hands the
  socket on in `SetSocketDescriptor`, keeps nothing, and refuses the next call because it has no socket (db6678994b). No program can connect
  that way. So the port brings its own encryption now, mbedTLS, and twelve authorities out of Mozilla's list (`port/roots.pem`). The console's list
  is as old as its system, so this is the better way there too.
- Then everything timed out at once. Eden reads the 20 seconds of `SO_RCVTIMEO` as 20 milliseconds. The port waits with `poll` instead.
- The third time it loaded the list and three mods. All six files are the same as in the repository, byte for byte, and the game started with them.

**30 pictures, 60 refreshes.** The speed display says 30 fps where Eden says 60. Both are right: Eden counts what is shown, and the game makes a new
picture for every second refresh. That is a limit of its own. The main loop (0x272200) waits until a counter of refreshes (0x4B0B04) reaches 2.

- The mod `sixty-fps` adds one to that counter for every picture. On the PC the clock and the drive are the same after 1,000 refreshes, with twice
  the pictures. In Eden, at 99 to 101 % speed: 59 to 60 fps in a light scene, 35 to 37 in a demanding one. More is not in this computer.
- A faster PS2 processor (`PS2_EE_SPEED`, 200 or 300 %) makes the 30 pictures come evenly, where 1 to 3 refreshes lie between them now. It did not
  become the default: at 300 % the intro film falls from 60 to between 36 and 50.
