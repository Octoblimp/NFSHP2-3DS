# The Old 3DS edition

One source folder makes two programs. `NFSHP2-3DS` is the New 3DS's, as
before. `NFSHP2-O3DS` is the Old 3DS's (Old 3DS, 3DS XL and 2DS), a CIA
only: a `.3dsx` gets 64 MB on an Old 3DS under the Homebrew Launcher, and a
race does not load in that.

## Building

`tools/build_cia.ps1` builds both. `-Model n3ds` or `-Model o3ds` builds
one. The Makefile's `MODEL` is the same choice.

| | New 3DS | Old 3DS |
|---|---|---|
| Files | `NFSHP2-3DS.cia`, `.3dsx` | `NFSHP2-O3DS.cia` |
| Objects | `build/` | `build-o3ds/` |
| Header | `meta/app.rsf` | `meta/app-o3ds.rsf` |
| `NFS_O3DS` | 0 | 1 |
| Unique ID | `app.rsf`'s | `0xEC54F` |

The IDs differ, so both can be installed. They share `sdmc:/NFSHP2`, the
game's data and the saves.

`NFS_O3DS` comes from `source/edition.h`. A separate source folder would
mean every fix made twice, and two games that drift apart; a wireless race
needs them to be the same game.

## What differs

| Place | Old 3DS |
|---|---|
| `app-o3ds.rsf` | `SystemMode` 80MB; see "Memory" |
| `heapcfg.c` | the malloc heap asks for 50 MB, the linear heap has the rest (~27 MB) |
| `trackview.c`, `texpack.c` | textures with a side of 128 or more start a level down, at half size, in 16-bit formats |
| `trackview.c`, `texpack.c` | a track whose own textures pass `WORLD_TEX_KB` (5632 KB) has its large ones at quarter size |
| `uirender.c`, `main.c` | the menus' pictures are freed as a race loads (7 to 8 MB of linear) |
| `trackview.c` | the mirror is drawn every other frame; no depth of field |
| `eenvmap.c` | one face of the reflections every other frame |
| `scenerycull.c` | scenery is chosen as if 0.3 of its size on screen, 0.6 in the cars' reflections |
| `carrender.c` | cars are chosen as if 0.6 of their size on screen; those within 12 m are not |
| `joyhid.c` | default keys without ZL and ZR |
| `main.c` | no request for the New 3DS's clock, and no check for a New 3DS |

All of it is drawing, memory and keys. The game's own simulation has no
`NFS_O3DS` in it, and must not get one: see "Wireless".

The default keys: a racer's shift down and up (Zone Freeze and Zone
Preview) are D-pad Down and Up, and changing the HUD has no key. The cop's
nitro is D-pad Down, and his gears have no key. Options, Controller changes
them, as on a New 3DS.

On a New 3DS the Old 3DS edition runs as on an Old 3DS: its header asks for
80 MB, 268 MHz and no L2 cache. So a New 3DS can stand in for an Old 3DS
in a speed test. The New 3DS edition on an Old 3DS says which CIA to
install, and stops.

## Memory

80 MB, not the 96 MB an Old 3DS can give. In the 96 MB mode SYSTEM has
12 MB, and the console starts the HOME Menu again before the game: it asks
for a 13 MB heap, gets none, and writes to address 0. Two consoles' dumps
(2026-12-25, an Old 3DS and an Old 3DS XL) are both that: process `menu`,
pc `0x0012C718`, the size `0x00D00000`. The game never ran, so it left no
log. 80 MB leaves SYSTEM 28 MB. Azahar runs no HOME Menu and cannot show
this either way.

The New 3DS CIA's `SystemMode` (what an Old 3DS reads of it) is 64MB for
the same reason, so that it can show which CIA to install.

## Core 1

GSP runs on core 1, and each list handed to the GPU is a request to it. The
edition used to keep 80% of that core for itself (`APT_SetAppCpuTimeLimit`),
as the New 3DS's does. In the first log from an Old 3DS XL the hand-over
(`sends: ... queue`) took 13 ms of a frame, and 19 to 22 at the worst; New
3DS logs have 0.1. So `CORE1_PERCENT` (`edition.h`) is 5 here, and the log's writer is on
core 0. The next log from the same console (2026-12-26) has the hand-over
at 0.23 ms, and its races at a median of 14.9 FPS from 11.9.

A movie with no sound, which is the menus' panel, decodes on a worker. It
was on core 1, at 80% and then at 30%: a frame took 95 ms to decode and 37
to convert there, about 7 pictures a second, where a New 3DS takes 9 and
3.5 ms. It is on core 0 now, under the game's thread and the log's, in the
time the menus leave of each frame. At full speed that is about 40 ms a
frame, so the panel still cannot reach its 30 a second. Frames cannot be
skipped: outside the boot movies most are differences from the one before.
The console's YUV converter (`y2r:u`, which `app-o3ds.rsf` asks for) turns
the decoder's planes into the texture's tiles here, for every movie, while
the worker sleeps (`avimovie.c`, `y2r_convert`). It cannot turn the planes'
bottom-up rows over, so the picture is upside down in its texture and
`uirender_flip_override` has it drawn the right way up. Its colours are
within one level of 255 of ToImage32's, and greys are exact. If it cannot be
opened, or a conversion fails, the CPU does the work as before. In Azahar at
30% clock a panel's picture took 36 ms to convert and takes 4, and 27 s of
the main menu showed 221 pictures, about 8 a second. With the decoder's
faster blocks (`mv3-video.md`, "The port's own way through a block") a
picture decodes in 84 ms there instead of 116, and the same 27 s show 297,
about 11 a second. Decoding is still what holds it back. Azahar does not time the converter as the console does.

`movie cost:` in the log has the figures, `movie colours:` how many pictures
the converter made, and `menu frame:` the menus' FPS,
a line every 5 s.

## The flash on pause and before a race

Every other frame of the pause and of the opening shots was drawn darker in
places. citro2d leaves its own colour stages (TexEnv 1 to 4) set, and the
scene's draws set only stages 0 and 5. The reflection's fold and the mirror
reset the rest, and a New 3DS always draws one of them. This edition draws
the reflection on even frames and the mirror on odd ones, so with no mirror
up every odd frame had the HUD's stages. `georender_frame_begin` resets
them as a frame starts, in both editions. In Azahar, paused, the scene was
two pictures by turns before and is one now. The opening shots and a race
with the mirror up are steady too.

`GPULog 1` does no timing frames here: each stopped a race for about half a
second. The New 3DS's edition has them still.

## Speed

A race's frame used to start on a vertical blank, so one that took 57 ms
showed for 66.7: the Old 3DS XL's median was 14.9 FPS. It starts now as
soon as two blanks have passed since the last frame's start
(`realtime.md`), in both editions.

Azahar with its CPU clock at 30% runs v1.0.7's Old 3DS edition at about the
speed of the real console, 15 to 16.7 FPS on the first track, standing at
the start with four cars. There the same place runs at 20 to 23 now, with a
slow frame of some 230 ms now and then, as v1.0.7 has. The New 3DS edition
at 45%, where a frame just misses two blanks, goes from 20.0 to 30. At its
full clock both hold 30, and drawing takes about 13 ms of a frame, from
about 15. None of this is measured on a
console yet.

The code cuts of the same pass are in `draw-cuts.md`, under "The PS2's own
clock reads and other small cuts".

Scenery at 0.3 of its size in place of 0.6 takes a frame from 45.6 to
43.8 ms on track 11's start and from 37 to 33.6 on track 31's, in the same
slowed Azahar. Small and far pieces go sooner: bushes, a cactus, trees on
the hills. The reflections stay at 0.6, or the car's paint loses its trees.
Rear View Mirror (Options, Display Options, and the pause menu's display
page) switched off saves another 6 ms or so. It is retail's own setting, on
by default, and a wireless race leaves each console its own.

## Crash sounds

Retail plays a crash when its collision is 0.1 s old by the world's clock.
Under 20 FPS that clock is slower than the wall's, so the crash came late.
Here it plays on the frame nearest 0.1 s on the wall (`collisionsound.c`),
never later than retail. The collision is the same in both editions.

## Wireless

Old and New 3DS consoles race each other. Both editions have the same
network ID, passphrase and protocol versions, and the race is lockstep
(`netstep.md`): each console runs the same simulation on the same input.

- **Speed.** The host builds a frame once every console's pad is in, and
  the frame's step is the time that took. So a mixed race runs at the
  slowest console's frame rate, at the right game speed, until that is
  under 16.7 frames a second. There the step is at its 0.06 s cap and the
  race goes into slow motion, on every console.
- **Loading.** From the lobby's Start on, a silent console used to be lost
  after 30 s. That is 90 s now in both editions (`NETRACE_PATIENCE_MS`),
  the race's own hold for a lost console.
- **Keys.** A console sends the PS2 buttons its keys make, so each may have
  its own.

`tools/run_azahar_lobby.ps1 -Old3DS "1" -OldClock 30` races the editions
against each other and compares their worlds. `-OldClock` slows the Old
3DS copies' CPU, so they fall behind as a real one would.

- **Version.** Both consoles need the same `WL_VERSION`, 3 since this
  edition. v1.0.6 and older are 2 and do not meet it.

Mixed races in Azahar, 2026-12-25, the final build, Hot Pursuit with cops,
two consoles and two CPU racers, the Old 3DS copy at 30% clock. The world
checksum is logged every 150 lockstep frames:

| Host | Joiner | Result |
|---|---|---|
| New 3DS | Old 3DS | joined, loaded, drove 45 s; every checksum equal, to frame 600 |
| Old 3DS | New 3DS | joined, loaded, drove 45 s; every checksum equal, to frame 600 |

These races do not reach a finish line. On 2026-12-26 a tester raced a real
Old 3DS XL and a New 2DS XL, each as host and as joiner, with no fault.
