# Need for Speed: Hot Pursuit 2 for the 3DS

An unofficial homebrew port of the PS2 version of **Need for Speed: Hot
Pursuit 2** to the Nintendo 3DS. It is the PS2 game itself, not a
remake: its code was reverse-engineered from the retail disc and
reimplemented in C, function by function, and checked against the disc's
own code. It plays from your own disc's files, which you copy to the SD
card. No game data comes with it.

What you get is the PS2 game: Hot Pursuit and World Racing, Quick Race,
You're The Cop, the challenges and the career, the cops and the
helicopter, the replays, the EA TRAX jukebox, every car and track, the
saves, and the PS2's cheat codes. The top screen shows the race and the
bottom screen the map and the standings. On top of that, Local Wireless
races up to eight consoles against each other.

## What you need

- A 3DS with custom firmware (Luma3DS) and FBI. A **New 3DS, New 3DS XL or
  New 2DS XL** plays the game in full, with `NFSHP2-3DS.cia`. An **Old 3DS,
  3DS XL or 2DS** has its own edition, `NFSHP2-O3DS.cia`: less detail, and
  slower, since the console has half the memory and a third of the speed.
- **Your own PS2 disc** of Need for Speed: Hot Pursuit 2, any release:
  USA SLUS-20362, Europe SLES-50731 (v1.00 or v2.00), Asia SLPM-65181 or
  Korea SLPM-67527 (see [docs/releases.md](docs/releases.md)). The
  European discs play as PAL, with a language choice at every start; the
  others play as NTSC, in English.
- About **2.9 GB** free on the SD card.
- A Windows PC for **NFSHP2-3DS Packer**, with about 3.5 GB free while it
  runs. Or any computer with **Python 3.8 or newer** (nothing else to
  install), for the same tools as scripts, with about 7 GB free.

## Installing

The easy way is **NFSHP2-3DS Packer**, on this repository's Releases page
(nothing to install). Choose your disc and your SD card, and press **Make
SD card files**. The disc can be a disc image (`.iso`) of it, the disc
itself in a drive, or a folder with the disc's `ZDIR.BIN` and
`ZZDATA.BIN`. It does steps 1 to 4 below in a few minutes, then you
install the CIA (step 5). It keeps `NFSHP2/SAVES`, and with "Delete old
game files" ticked it also does what `--prune` does below.

The Packer is `tools/hp2_packer_gui.pyw` in this repository, and the same
runs from a command line, on any system with Python:

```
python tools/hp2_packer.py --disc NFSHP2.iso --card E:\
```

`nfshp2-packer.exe` on the Releases page is the same command without
Python. `python tools/build_packer.py` builds both programs (with
PyInstaller) into `PC Apps/NFSHP2-3DS Packer/`, with their source.

### With Python, step by step

1. In this repository's top folder, make a `PS2 Files/Full Game/` folder
   and copy `ZDIR.BIN` and `ZZDATA.BIN` from the root of your disc into
   it. Run the commands below from the top folder too.
2. Extract the disc's files into `extracted-retail/` (3.3 GB, a minute or
   two):

   ```
   python tools/zdir_extract.py --retail --decompress
   ```

3. Turn the sound banks into the 3DS's format:

   ```
   python tools/audio_pack.py extracted-retail/SOUND extracted-retail/SOUND
   ```

4. Copy the files the game reads to the SD card, here with the card in
   your computer as `E:`:

   ```
   python tools/make_card.py E:\
   ```

   That makes `E:\NFSHP2` (2.9 GB), so that
   `sdmc:/NFSHP2/GLOBAL/GLOBALB.BUN` exists. Give it a folder instead
   and it makes the `NFSHP2` folder there, for you to copy to the card's
   root. Don't copy `extracted-retail/` over as it is: it holds the
   tracks a second time, packed, and the game would load those.
5. Install `NFSHP2-3DS.cia` on a New 3DS, or `NFSHP2-O3DS.cia` on an Old
   3DS or 2DS, from this repository's Releases page or built as below, with
   FBI and start it from the HOME Menu. On a New 3DS the `.3dsx` runs from
   the Homebrew Launcher as well, but the CIA is what has been tested on
   hardware.

Saves go to `sdmc:/NFSHP2/SAVES`, made the first time the game saves. A
screen that changes your save asks whether to save when you leave it.

If the game stops at boot saying a file is missing or isn't the disc's, or
a step above says `extracted-retail` came from an older `zdir_extract.py`,
the files were extracted wrongly. Older copies of the tools could put
another disc's files under the wrong names. Get the current tools, delete
`extracted-retail/`, and do steps 2 to 4 again. Run step 4 as
`python tools/make_card.py E:\ --prune` so it also deletes the old files
on the card. It keeps `NFSHP2/SAVES`.

### The CIA stays on a black screen, but the .3dsx works

If your New 3DS was region-changed (a Japanese console changed to USA, for
example), system settings left over from the old region can stop the CIA from
starting. The CIA uses the New 3DS's 178 MB memory mode, so the console has to
restart into that mode first, and that restart is what fails. The `.3dsx`
doesn't need it.

To fix it, make a NAND backup, then follow "Fixing locale-related issues" in
the [region changing guide](https://3ds.hacks.guide/region-changing). Your
installed games and saves stay, but the system settings and Miis are reset.
This fixed the same problem with NFSU2-3DS on a region-changed New 3DS.

## Controls

### In a race

| Key | Racer | You're The Cop |
| --- | --- | --- |
| Circle Pad, D-pad Left / Right | steer | steer |
| A | gas | gas |
| B | brake and reverse | brake and reverse |
| X | horn | change the target |
| Y | change the camera | change the camera |
| L | look back | call a roadblock |
| R | handbrake | call the helicopter |
| ZL | shift down | nitro |
| ZR | shift up | shift up |
| D-pad Down | | shift down |
| D-pad Up | change the HUD | change the HUD |
| C-Stick up / down | gas / brake | gas / brake |
| START | pause | pause |

With the automatic gearbox, shift down is Zone Freeze and shift up Zone
Preview; Y held with either does the same with the manual gearbox, as on
the PS2. An Old 3DS has no ZL, ZR or C-Stick: there D-pad Down and Up shift
a racer down and up, and D-pad Down is the cop's nitro. The keys in the
table can be changed in Options, Controller,
for the racer and the cop separately; steering, the C-Stick and START
stay where they are.

### In the menus

The D-pad or the Circle Pad moves, A selects, B goes back and Y shows the
help. In the pause menu and on the screens at a race's end, X goes back
instead of B, as the PS2's Triangle does there.

## Local Wireless

Local Wireless on the main menu races two to eight consoles, New and Old
3DS together. A race runs at the frame rate of the slowest of them. Each
needs the disc's files on its own SD card and the same version of the
game: 1.0.8 and older don't see newer ones. One console hosts and
picks the race; the others join it. The host can fill the grid with CPU
racers. All eight players drive the car they picked, each with their own
view, map and dash.

The host measures the connection as the race starts. On a slow one, such as
an emulator's room over the internet, every player's buttons take a little
longer to act (up to about a quarter of a second), the same for all. On a
connection slower than that, the race slows down for everyone.

## Cheat codes

The PS2 game's cheat codes are entered on the main menu: press the eight
keys in order and the menu says "Unlocked" and what. On the main menu L,
ZL, R and ZR are the PS2's L1, L2, R1 and R2, X is Square and B is
Triangle.

A car, track or bonus-event code stays on until you switch the game off.
A picture code (Motion Blur, Black & White, Heavy Fog, R/C Car, Video
Mode, Chrome Cars) lasts the next race, and only one at a time works.
Nothing is saved.

### Picture and bonus codes

| Unlocks | 3DS keys |
| --- | --- |
| Motion Blur | ZL, L, R, X, R, R, R, L |
| Black & White | R, L, D-pad Left, B, D-pad Left, D-pad Left, D-pad Left, L |
| Heavy Fog | B, X, D-pad Right, ZR, D-pad Right, D-pad Right, D-pad Right, X |
| R/C Car | D-pad Right, B, L, R, L, L, L, B |
| Video Mode | L, R, D-pad Right, X, D-pad Right, D-pad Right, D-pad Right, R |
| Championship Bonus Event | L, X, ZR, ZR, ZR, R, L, X |
| Ultimate Racer Bonus Event | D-pad Right, X, D-pad Left, D-pad Left, D-pad Left, ZR, D-pad Right, X |
| Chrome Cars | ZL, ZR, D-pad Left, X, D-pad Left, D-pad Left, D-pad Left, ZR |

### Cars

| Unlocks | 3DS keys |
| --- | --- |
| McLaren F1 | B, L, B, L, R, D-pad Left, R, D-pad Left |
| McLaren F1: NFS | D-pad Left, B, B, B, ZL, X, X, B |
| McLaren F1 LM | X, L, X, L, B, D-pad Right, B, D-pad Right |
| McLaren F1 LM: NFS | R, X, X, X, ZR, D-pad Left, D-pad Left, X |
| Mercedes CLK-GTR | ZR, R, ZR, R, D-pad Left, B, D-pad Left, B |
| Mercedes CLK-GTR: NFS | B, D-pad Left, D-pad Left, D-pad Left, L, ZL, ZL, D-pad Left |
| Chevrolet Corvette Z06 | D-pad Left, ZR, D-pad Left, ZR, L, R, L, R |
| Chevrolet Corvette: NFS | X, D-pad Right, D-pad Right, D-pad Right, ZR, R, R, D-pad Right |
| Dodge Viper GTS: NFS | L, ZL, ZL, ZL, D-pad Right, B, B, ZL |
| Ferrari F50 | L, B, L, B, D-pad Right, ZL, D-pad Right, ZL |
| Ferrari F50: NFS | B, L, L, L, D-pad Left, D-pad Right, D-pad Right, L |
| Lamborghini Diablo 6.0 VT | D-pad Right, ZR, D-pad Right, ZR, R, L, R, L |
| Lamborghini Diablo: NFS | X, ZR, ZR, ZR, B, R, R, ZR |
| Lamborghini Murcielago | R, ZL, R, ZL, L, D-pad Right, L, D-pad Right |
| Lamborghini Murcielago: NFS | L, ZR, ZR, ZR, D-pad Left, X, X, ZR |
| Porsche 911 Turbo: NFS | D-pad Right, D-pad Left, D-pad Left, D-pad Left, B, R, R, D-pad Left |
| Porsche Carrera GT | D-pad Left, D-pad Right, D-pad Left, D-pad Right, R, ZR, R, ZR |
| Porsche Carrera GT: NFS | ZR, B, B, B, R, X, X, B |
| Aston Martin V12 Vanquish | ZR, D-pad Right, ZR, D-pad Right, B, D-pad Left, B, D-pad Left |
| V12 Vanquish: NFS | X, D-pad Left, D-pad Left, D-pad Left, R, ZR, ZR, D-pad Left |
| BMW Z8 | X, D-pad Right, X, D-pad Right, ZR, B, ZR, B |
| Ferrari 360 Challenge | D-pad Left, X, X, X, R, ZL, ZL, X |
| Ferrari 360 Spider | ZR, X, ZR, X, B, ZL, B, ZL |
| Ferrari 550 Barchetta | L, X, L, X, D-pad Right, R, D-pad Right, R |
| Ferrari 550 Barchetta: NFS | X, R, R, R, ZR, D-pad Left, D-pad Left, R |
| Mustang Cobra R: NFS | R, D-pad Right, D-pad Right, D-pad Right, D-pad Left, ZR, ZR, D-pad Right |
| HSV Coupe GTS | L, ZL, L, ZL, R, B, R, B |
| HSV Coupe GTS: NFS | D-pad Right, ZL, ZL, ZL, L, D-pad Left, D-pad Left, ZL |
| Jaguar XKR: NFS | L, D-pad Right, D-pad Right, D-pad Right, ZL, R, R, D-pad Right |
| Ford TS50 | D-pad Right, D-pad Left, D-pad Right, D-pad Left, ZR, X, ZR, X |
| Ford TS50: NFS | D-pad Right, L, L, L, R, D-pad Left, D-pad Left, L |
| Lotus Elise | B, ZR, B, ZR, D-pad Left, X, D-pad Left, X |
| Lotus Elise: NFS | X, L, L, L, ZR, ZL, ZL, L |
| Mercedes CL55 AMG | L, D-pad Right, L, D-pad Right, ZL, X, ZL, X |
| Mercedes CL55 AMG: NFS | B, ZR, ZR, ZR, R, L, L, ZR |
| Opel Speedster: NFS | ZL, ZR, ZR, ZR, X, D-pad Left, D-pad Left, ZL |
| Vauxhall VX220: NFS | L, R, R, R, D-pad Left, D-pad Right, D-pad Right, L |
| Pursuit Corvette Z06 in all Challenge Modes | ZL, ZR, ZR, ZL, B, D-pad Right, B, D-pad Right |
| Pursuit Murcielago in all Challenge Modes | R, L, L, R, D-pad Right, ZR, D-pad Right, ZR |
| Pursuit Mustang Cobra R in all Challenge Modes | D-pad Left, X, D-pad Left, X, ZR, R, ZR, R |
| Pursuit M5 in all Challenge Modes | X, B, B, X, D-pad Left, R, D-pad Left, R |
| Pursuit Crown Victoria in all Challenge Modes | D-pad Right, D-pad Left, D-pad Left, D-pad Right, X, B, X, B |

### Cop cars in You're The Cop

| Unlocks | 3DS keys |
| --- | --- |
| Pursuit Corvette Z06 in You're The Cop Mode | ZR, L, L, ZR, R, D-pad Right, D-pad Right, R |
| Pursuit Murcielago in You're The Cop Mode | D-pad Right, ZL, ZL, D-pad Right, X, D-pad Left, D-pad Left, X |
| Pursuit Mustang Cobra R in You're The Cop Mode | D-pad Left, B, B, D-pad Left, R, ZR, ZR, R |
| Pursuit M5 in You're The Cop Mode | B, X, X, B, L, R, R, L |

### Tracks

| Unlocks | 3DS keys |
| --- | --- |
| Coastal Parklands II | ZR, ZR, D-pad Left, D-pad Left, D-pad Left, ZR, R, L |
| National Forest | X, X, ZL, ZL, R, R, D-pad Left, D-pad Left |
| National Forest II | D-pad Left, D-pad Left, L, L, L, D-pad Left, D-pad Right, X |
| Scenic Drive II | ZL, ZL, L, L, L, ZL, B, X |
| Desert Heat II | R, R, ZR, ZR, ZR, R, L, D-pad Left |
| Outback | B, B, D-pad Right, D-pad Right, L, L, R, R |
| Outback II | L, L, B, B, B, L, X, D-pad Right |
| Rocky Canyons | R, R, D-pad Left, D-pad Left, X, X, D-pad Right, D-pad Right |
| Rocky Canyons II | X, X, B, B, B, X, L, D-pad Left |
| Ancient Ruins II | D-pad Right, D-pad Right, D-pad Left, D-pad Left, D-pad Left, D-pad Right, L, X |
| Calypso Coast | ZR, ZR, R, R, L, L, B, B |
| Calypso Coast II | B, B, D-pad Right, D-pad Right, D-pad Right, B, X, L |
| Mediterranean Paradise II | X, X, D-pad Right, D-pad Right, D-pad Right, X, D-pad Left, ZL |
| Fall Winds II | ZR, ZR, X, X, X, ZR, D-pad Left, R |
| Alpine Trail | X, X, B, B, D-pad Left, D-pad Left, ZL, ZL |
| Alpine Trail II | D-pad Left, D-pad Left, ZR, ZR, ZR, D-pad Left, R, X |
| Autumn Crossing | D-pad Right, D-pad Right, B, B, R, R, D-pad Left, D-pad Left |
| Autumn Crossing II | R, R, D-pad Right, D-pad Right, D-pad Right, R, ZR, B |
| Island Outskirts II | ZL, ZL, R, R, R, ZL, D-pad Left, ZR |
| Palm City Island | D-pad Left, D-pad Left, R, R, D-pad Right, D-pad Right, X, X |
| Palm City Island II | D-pad Right, D-pad Right, ZR, ZR, ZR, D-pad Right, R, D-pad Left |
| Tropical Circuit | ZR, ZR, B, B, D-pad Right, D-pad Right, R, R |
| Tropical Circuit II | L, L, D-pad Right, D-pad Right, D-pad Right, L, X, ZR |

The PS2 game's Pet Helicopter code has no keys on the disc, so nothing
can enter it. `docs/formats/easter-eggs.md` has every code with its PS2
buttons too.

## The config file

`sdmc:/nfshp2_config.txt` is optional. Each line is a name and a number,
and a line the game doesn't know does nothing. The ones a player might
want:

| Line | What it does |
| --- | --- |
| `DebugLog 1` | writes `sdmc:/nfshp2_debug.txt`, for a bug report |
| `PauseLog 1` | keeps the last 3 seconds of a race and writes `sdmc:/nfshp2_pause_N.bin` when you pause, for a graphics bug |
| `FallLog 1` | with `DebugLog 1`, logs your car's collisions every frame, for a car that falls through the road |
| `DemoReplays 1` | lets attract mode start the disc's demo replays (on the 3DS they leave the PS2's path after one frame and end, so they are off by default) |
| `DemoReplayDrift 1` | with `DemoReplays 1` and `DebugLog 1`, a demo replay plays on past that point, and the log counts the frames that left the path |
| `DemoReplayFile N` | with `DemoReplays 1`, attract mode plays the disc's replay file N (1 to 6) each time, where the game would pick one by chance |
| `EggCodes N` | turns cheat codes on at boot by N's bits, as entering them does: 1 Motion Blur, 2 Black & White, 4 Heavy Fog, 8 R/C Car, 16 Video Mode, 256 Chrome Cars |

## Known issues

- The frame rate drops below 30 in the heaviest places: the fire on
  Coastal Parklands, the end of Desert Heat, and by some roadblocks.
- On an Old 3DS a race ran at about 15 FPS in 1.0.7, lower in the heaviest
  places. 1.0.8 takes less time over each frame (measured in an emulator),
  and turning off Rear View Mirror (Options, Display Options) helps more.
  Below about 17 FPS the race itself runs a little slow, too.
  The intro movie plays at about 15 pictures a second, and a menu takes
  about a second to open.
- On Coastal Parklands, the low stone wall before the tunnel can look
  blocky and flicker when seen side-on.
- Attract mode doesn't play the disc's demo replays: on the 3DS they
  leave the PS2's path after one frame, so it plays its AI race demo
  instead. `DemoReplays 1` in the config file turns them back on.
- In Local Wireless, the consoles used to fall out of step now and then
  just after a player finished. It has not happened in testing since a
  likely cause was closed, but it was never caught in the act, so it may
  not be gone.

## Building from source

Requires devkitPro's 3DS tools (`DEVKITPRO` and `DEVKITARM` set up). In
PowerShell:

```powershell
& .\tools\build_cia.ps1
```

It works around the space in the path and produces, in `3DS Files/`,
`NFSHP2-3DS.3dsx` and `.cia` for the New 3DS and `NFSHP2-O3DS.cia` for the
Old 3DS. `-Model n3ds` or `-Model o3ds` builds one of them. Both come from
the same source (see [docs/formats/old3ds-mode.md](docs/formats/old3ds-mode.md)).

- `3DS Files/` -- the devkitARM project.
- `tools/hp2_packer*.py*` and `tools/build_packer.py` -- NFSHP2-3DS
  Packer, its command line, and the script that builds them.
- `tools/` -- the Python reverse-engineering and data tools, and the
  vendored `makerom` and `bannertool`. The `*_check.py` scripts run the
  disc's own code in a MIPS emulator (`tools/mipsemu.py`) beside the
  port's, and their `--mutate` passes break the port on purpose to show
  that the check notices.
- `docs/formats/` -- write-ups of every file format and system.
- `HANDOFF.md` -- the session-by-session engineering log.
- `TASKS.md` -- the numbered task list.
- `PS2 Files/` -- your own disc's files, never in the repository.

## About

A fan project, not made, endorsed or supported by Electronic Arts.
Need for Speed Hot Pursuit 2 and Need for Speed are Electronic Arts' trademarks. The
repository holds no game data: the port runs only with files from a disc
you own. The one exception is the CIA's HOME Menu icon, banner and
siren: `tools/make_banner.py` makes them from the disc's files, and they
are kept in `3DS Files/meta/hp2` so the CIA builds without the disc.

## License

The port's own code is under the GNU General Public License, version 3
(`LICENSE`). It covers the code alone: the game, its data and its art
stay Electronic Arts'. The vendored `makerom` and `bannertool` keep their
own licenses.

## AI Disclosure

Claude Opus 5.5 was used to help make this project possible. Specifically, it decompiled the game in full and ported it to the 3DS, and helped me debug in Azahar, then I tested by myself on real hardware (on a New Nintendo 3DS XL).
