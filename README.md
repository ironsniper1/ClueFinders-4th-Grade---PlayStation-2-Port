Big thanks to FithFox on the PS2 Scene Discord server for testing this for me!

# CF4PS2: ClueFinders 4th Grade Adventures on the PlayStation 2

A from-scratch C99 reimplementation of the engine behind **The ClueFinders 4th Grade Adventures: Puzzle of the
Pyramid** (The Learning Company, 1998), built to run the original game's own data on a PlayStation 2.

The original game is a Windows 95 program (`4THADV32.EXE`) that interprets compiled scripts (`.MPS`), draws art from
NE resource archives (`.RSC`) and plays Smacker movies. This project reimplements that engine, behaviour for
behaviour, from a decompilation of the original executable. Function names and addresses from the decompilation are
cited throughout the source. The scripts, art, sound and movies are loaded unchanged from the player's own copy of the
game disc.

> **No game data is included.** This repository contains only source code, build files, test inputs and tools. To
> play, you need your own copy of the original game disc.

---

## Contents

- [Status](#status)
- [Repository layout](#repository-layout)
- [How the engine works](#how-the-engine-works)
- [Requirements](#requirements)
- [Building](#building)
- [Making a playable PS2 folder](#making-a-playable-ps2-folder)
- [Running on a PS2 or in PCSX2](#running-on-a-ps2-or-in-pcsx2)
- [Controls](#controls)
- [Saving](#saving)
- [The headless test build](#the-headless-test-build)
- [Tests](#tests)
- [Helper scripts](#helper-scripts)
- [Deliberate differences from the original](#deliberate-differences-from-the-original)
- [Known limitations](#known-limitations)
- [Contributing](#contributing)
- [Legal](#legal)

---

## Status

The whole game can be played from start to finish. It boots, plays the intro movies, signs players in, and runs
the scenes, hubs, worksheets and puzzles, practice mode, LapTrap's menus, and the ending.

| Area | State |
|---|---|
| Boot, intro movies (Smacker video and audio), skipping with Space | done |
| Sign-in screen, on-screen keyboard, new player, delete player, Exit dialog | done |
| Scenes, characters with lip-synced speech, fidgets, hubs, doors, travel | done |
| LapTrap: menu, maps, Club pages, Progress and Levels, Settings, practice mode's *Choose an Activity* | done |
| Worksheets (drag-and-drop): CWS1–4, OWS1–4, PWS1–2 | done |
| Puzzles: catapult (OMA), map walker (OWS3), Secret Chamber Challenge pentominoes (CMA) | done |
| Backpack, items, glyphs | done |
| Ending, congratulations dialog, Play Again / Quit | done |
| Saving to `4THADV.DAT` | done |
| PS2 storage: USB, MX4SIO, MMCE, internal HDD, `host:` | done |
| Quit returns to the PS2 browser | done |
| Windows platform layer | not started |

The game has been played on a real PS2 and in PCSX2. Bugs reported from hardware play are reproduced and fixed with
the headless build (see [Tests](#tests)).

---

## Repository layout

```
CF4PS2/
├── Makefile              build targets: headless (tests), ps2 (CF4.ELF), clean
├── src/                  the engine (C99, ~10,800 lines)
├── tests/                headless input scripts (*.txt) and small test programs (*.c, *.sh)
├── scripts/              helper scripts: run a test, regression check, PS2 build, CMA drawing check
├── tools/                PS2 toolchain environment, PS2 folder packer, ASEQ render test
├── dist/README.txt       the README placed in the PS2 folder for players
└── docs/ENGINE_NOTES.md  detailed development notes: every subsystem and the original behaviour it follows
```

### Source files (`src/`)

| File | What it implements |
|---|---|
| `platform.h` | The only interface to the system: clock, input events, 8-bit frame and palette, audio callback, files |
| `plat_ps2.c` | PS2 platform: gsKit display, audsrv sound, pad, USB keyboard, IOP modules, storage search, on-screen keyboard |
| `plat_headless.c` | Test platform: virtual clock, scripted input, frames saved as PNG |
| `main.c` | Entry point and main loop |
| `common.c/.h` | Shared helpers and logging |
| `rsc.c/.h` | NE `.RSC` resource archives (every archive in `RSC\` is registered; `CacheDLL` ones are searched first) |
| `aseq.c/.h` | ASEQ animations (sequences, steps, RLE cels drawn in 8 directions) and RRGB palettes |
| `png.c/.h` | PNG writer for test screenshots |
| `mps.c/.h` | Compiled `.MPS` script loader, symbol table, expression evaluator and interpreter |
| `obj.c/.h` | Script objects: set / get / play dispatch through the class chain, events, factories, commands |
| `cmds.c` | Bare commands: `CacheDLL`, `Scene`, `RandomNumber`, `PlaySound`, `StartTransition`, `DisplayScreen`, ... |
| `trinket.c/.h` | On-screen objects (OMTrinket) and the game window: z-order, drawing, mouse routing |
| `multi.c/.h` | OMMultiTrinket (multi-part objects) and RHotSpot |
| `anim.c/.h` | OMAnimation, RAnimation, RPButton |
| `text.c`, `font.c/.h` | RText, RSelList and NFNT bitmap fonts |
| `action.c/.h` | RQueue, RCompositeAction, RRandomAction and the queued actions |
| `character.c` | RCharacter: poses, animations, speech with lip-sync from `AUDIO.MAP`, fidgets |
| `player.c` | RWorldPort: players, the 0xBE8-byte player record, properties, `4THADV.DAT` |
| `ports.c` | RScenePort (scene events, music), RKbdInp |
| `sound.c/.h` | Software mixer for WAVE resources (mono, 22050 Hz) |
| `smacker.c/.h`, `movie.c` | Smacker decoder (video and DPCM audio) and RSmackerMovie |
| `cursor.c` | The game's own animated cursors (ASEQ 25–38 with the original hotspots) |
| `dialog.c` | RDialog modal boxes |
| `laptrap.c` | LapTrap: menu, maps, Club, Progress and Levels, practice mode's activity chooser |
| `backpack.c` | RBackPack |
| `puzzle.c/.h` | RPuzzle, draggable answers and all container types used by the worksheets |
| `map.c` | RMap and MapAction (OWS3) |
| `pento.c` | RPentominoGame (CMA): board, 12 pieces with their 8 views, flipper and rotater |
| `trigger.c` | RTrigger (the catapult lever) and RAnimationTrigger (timers) |

---

## How the engine works

1. **Startup.** The platform layer finds the game data (`RSC\` and `scripts\`), registers every `.RSC` archive and
   starts `STARTUP.MPS`.
2. **Scripts.** Each scene is a compiled `.MPS` file. The interpreter (`mps.c`) runs it, creating script objects
   (trinkets, animations, characters, puzzles, queues of actions) through the same class names and properties
   the original used.
3. **Objects.** Objects live in a z-ordered window (`trinket.c`). Every frame, animations step, queued actions run,
   and mouse and key events are routed to the object under the cursor.
4. **Drawing.** The 640×480 8-bit frame is composited from RLE cels using the active palette. On the PS2 the frame is
   DMAed to the GS as one 8-bit texture with its palette and scaled to the TV mode (NTSC 640×448, PAL 640×512).
5. **Sound.** WAVE resources and movie audio are mixed in software (`sound.c`) and streamed to `audsrv` on the PS2.
6. **Saving.** Players are kept in the original 0xBE8-byte record format and written to `4THADV.DAT`.

Where the original's behaviour is surprising, the port copies it, because the scripts depend on it. For example,
dropping a container leaves its answers marked as used (the original keeps a stale pointer), and the worksheets rely
on that to keep solved rows on screen. `docs/ENGINE_NOTES.md` records each of these cases.

---

## Requirements

The build runs on Linux, or WSL on Windows (Ubuntu is what has been used).

| For | You need |
|---|---|
| Headless test build | `gcc`, `make` |
| PS2 build | [ps2dev](https://github.com/ps2dev/ps2dev) v2.0.0 (`mips64r5900el-ps2-elf-gcc`, ps2sdk, gsKit), `bin2c` from ps2sdk |
| Packing the PS2 folder | Windows PowerShell (for `tools/Make-Ps2Folder.ps1`), or copy the files by hand |
| CMA drawing check | `python3` (standard library only) |
| Game data | The original **ClueFinders 4th Grade Adventures** CD (its `RSC\` and `scripts\` folders) |

### Installing the PS2 toolchain

Install ps2dev into `/usr/local/ps2dev` (follow the ps2dev instructions, or unpack a release build there). Then make
its environment load in every shell:

```bash
sudo cp tools/ps2dev-env.sh /etc/profile.d/ps2dev.sh
source /etc/profile.d/ps2dev.sh
bash tests/toolchain_check.sh      # builds a hello-world ELF to confirm the toolchain works
```

`tools/ps2dev-env.sh` sets `PS2DEV`, `PS2SDK`, `GSKIT` and `PATH`. Edit it if ps2dev is installed somewhere else.

---

## Building

```bash
make headless        # build/cf4-headless   (test build)
make ps2             # build/ps2/CF4.ELF    (stripped, for the console)
                     # build/ps2/cf4-debug.elf (with symbols)
make clean
```

Or use `scripts/build-ps2.sh`, which loads the toolchain environment, builds, prints the ELF's MD5 and copies it into
any folders you give it:

```bash
bash scripts/build-ps2.sh /mnt/e/CF4PS2
```

All the IOP modules the game needs are embedded in the ELF as C arrays (generated with `bin2c` into `build/ps2/`):

| Purpose | Modules |
|---|---|
| Files | `iomanX`, `fileXio` (all file access goes through fileXio) |
| Controllers | `sio2man`, `padman` (ps2sdk versions, used with `libpadx`), `ps2kbd` |
| Sound | `libsd`, `audsrv` |
| USB and SD storage | `bdm`, `bdmfs_fatfs`, `usbd`, `usbmass_bd`, `mx4sio_bd`, `mmceman` |
| Internal HDD | `poweroff`, `ps2dev9`, `ps2atad`, `ps2hdd`, `ps2fs` |

The IOP is always reset at startup. The MMCE, HDD and MX4SIO drivers load only when the game was started from that
device, or one at a time (MX4SIO last) when the data isn't found elsewhere. None of them load when running from
`host:`.

---

## Making a playable PS2 folder

The game runs from a folder named `CF4PS2` that holds `CF4.ELF` and the disc's `RSC\` and `scripts\` folders
(about 345 MB).

**With PowerShell (Windows):**

```powershell
.\tools\Make-Ps2Folder.ps1 -Disc D:\ -Destination E:\CF4PS2
```

`-Disc` is the root of the game CD, or a copy of it. `-Destination` is where to put the folder, for example the root
of a USB stick. The script also copies `dist/README.txt` into the folder.

**By hand:** create a folder named `CF4PS2` and copy into it `build/ps2/CF4.ELF`, the CD's `RSC` folder, the CD's
`scripts` folder and `dist/README.txt`.

---

## Running on a PS2 or in PCSX2

Put the `CF4PS2` folder at the top level of one of these:

| Device | Path the game starts from |
|---|---|
| USB stick (FAT32 or exFAT) | `mass:/CF4PS2/CF4.ELF` |
| MX4SIO SD card | `mass:/CF4PS2/CF4.ELF` (some launchers call it `mx4sio:`) |
| MMCE SD card (SD2PSX and similar) | `mmce0:/CF4PS2/CF4.ELF` or `mmce1:/CF4PS2/CF4.ELF` |
| Internal HDD (APA / PFS) | `hdd0:__common:pfs:/CF4PS2/CF4.ELF` |

Start `CF4.ELF` from a homebrew launcher such as wLaunchELF or OPL's ELF loader, on a PS2 that can run homebrew (for
example with FreeMcBoot).

The game reads its data from the folder the ELF was started from. If it can't, it looks for a `CF4PS2` folder on
`mass0:`–`mass4:`, `mmce0:`, `mmce1:` and `pfs0:` (`hdd0:__common`). While it starts up, the game shows a boot
log on screen (modules loaded, devices tried, where the data was found), which helps when diagnosing a start-up
problem on hardware.

**PCSX2:** point the emulator's host filesystem at the `CF4PS2` folder and boot `CF4.ELF`. The data is then read
through `host:`.

Choosing **Quit Game** saves the players and returns to the PS2 browser.

---

## Controls

| PS2 | Original (PC) |
|---|---|
| Left stick or D-pad | Move the cursor |
| Cross | Mouse button (hold to drag) |
| Start | Enter |
| Triangle | Esc |
| Square | Space (skips movies) |
| Select | Opens or closes the on-screen keyboard |

- **Entering a name:** on the sign-in screen, the on-screen keyboard opens when you click the empty name box or *New
  Player Sign-In*. Pick a key with the D-pad or stick, type with Cross, delete with Square, and close it with Start
  or OK. Then click *Start Game*.
- Clicking a name in the list only highlights it. Double-click it to start, as in the original.
- A USB keyboard also works.
- The cursor is the game's own. It's hidden while a movie plays, and slows down for fine positioning when only the
  stick is used.

---

## Saving

Players are saved to `4THADV.DAT` in the game folder at every scene change and when you quit, as in the original. The
memory card isn't used, so the storage device must be writable. The file keeps the original's 0xBE8-byte player
record layout.

---

## The headless test build

`build/cf4-headless` runs the same engine with no window and no sound device. It uses a virtual clock and takes timed
input from a text file, so every run of a given build gives byte-identical frames. This is how every bug is
reproduced, fixed and checked.

```bash
make headless
mkdir -p out/try && cd out/try
../../build/cf4-headless --data /path/to/disc --out . --input ../../tests/signin_new.txt --until 11000
```

### Command-line options

| Option | Meaning |
|---|---|
| `--data <dir>` | Game disc root, the folder holding `RSC/` and `scripts/` (required) |
| `--out <dir>` | Where screenshots and `engine.log` go |
| `--input <file>` | Timed input script (see below) |
| `--until <ms>` | Stop when the virtual clock reaches this time |
| `--script <NAME.MPS>` | Start a scene directly instead of `STARTUP.MPS`. A test player is made if there is no save file |
| `--every <ms>` | Also save a frame every `<ms>` |
| `--log <n>` | Log level: 1 = normal, 2 = trace (for example every pentomino placement) |
| `--jitter` | Vary the frame timing, as real hardware does |
| `--watchdog <s>` | Print a backtrace and exit if a run hangs for this many seconds |

### Input script format

One event per line, with its time in milliseconds of virtual time. Lines starting with `#` are comments.

```
# skip the intro, click the name box, take a screenshot
500   key space
9000  move 220 262
9100  down 220 262
9200  up 220 262
9300  click 300 270
12000 shot board.png
12100 quit
```

| Command | Meaning |
|---|---|
| `key <name>` | Press a key: a character, or `space`, `return`, `enter`, `esc`, `backspace`, `delete`, `ctrl-r` |
| `move x y` | Move the mouse |
| `down x y` / `up x y` | Press or release the button at x, y (a drag is `down`, `move`..., `up`) |
| `click x y` | Press and release |
| `shot <file.png>` | Save the current frame |
| `quit` | End the run |

### Test environment variables

| Variable | Effect |
|---|---|
| `CF4_TEST_SET="prop=val;..."` | Set RWorldPort properties for the test player, for example `inGame=0` (practice mode), `PLOC2VisitedCount=12`, `hubRoundsCompleted=1` |
| `CF4_TEST_LEVEL=1..3` | Set every activity's difficulty level for the test player |
| `CF4_TEST_ITEM=1` | Queue an item in every worksheet, for backpack tests |
| `CMAPracticeModeSolutionNumber=n` (via `CF4_TEST_SET`) | Choose Secret Chamber Challenge layout *n*+1 (0–27) in practice mode |

---

## Tests

`tests/` holds about 60 input scripts. Most begin with a comment saying what they do and how to run them. A few
examples:

| Test | Run with | What it checks |
|---|---|---|
| `signin_new.txt` | | Skip the intro, type a new player, start the game |
| `movies.txt` | | The intro movies and skipping them |
| `cba1_intro.txt` | `--jitter` | Opening scene: walk-in, dialogue with lip-sync |
| `laptrap.txt` | | LapTrap menu, Cairo map, travel to the hub |
| `lt_club.txt` | | Club pages, Progress and Levels, the level-change dialog |
| `practice.txt` | save with player *Bob* | Practice mode's *Choose an Activity* |
| `signin_dialogs.txt` | save with *Bob* and *Sam* | Exit Game, Delete Player, the click blocker |
| `ohub_door.txt` | `--script OHUB.MPS`, `CF4_TEST_SET=hubRoundsCompleted=1;OCutawayMoviePlayed=1` | Walking through a hub door (the screen comes back from black) |
| `oma_solve.txt` | `--script OMA.MPS` | The catapult puzzle, all four crocodiles, on to the next scene |
| `ows1_solve.txt` | `--script OWS1.MPS`, `CF4_TEST_SET=inGame=0` | Columns R Us: a built column stays under its cap |
| `ows2_solve.txt` | `--script OWS2.MPS`, `CF4_TEST_SET=inGame=0` | Artiste Mouse: a solved sentence stays on screen |
| `cws3_sled.txt` | `--script CWS3.MPS` | The sled reappears after an interrupted queue |
| `cma_look.txt` | `--script CMA.MPS`, `CF4_TEST_SET=inGame=0;CMAPracticeModeSolutionNumber=n` | Secret Chamber Challenge board drawing |
| `ending.txt` | `--script PLOC2.MPS`, `CF4_TEST_SET=PLOC2VisitedCount=12` | The ending and the congratulations dialog |

Test programs:

| Program | Purpose |
|---|---|
| `tests/smktest.c` | Decodes a Smacker movie to PNG frames and a WAV. Checked against ffmpeg: frames match pixel for pixel and all 4,769,767 audio samples of `MVOP1.SMK` match |
| `tests/soundtest.c` | Mixer regression: a 10-second sound plays straight through |
| `tools/rendertest.c` | Draws cel 0 of every sequence in an ASEQ resource to a PNG |
| `tests/ws_smoke.sh` | Starts each given worksheet and lists any problems in the log |
| `tests/toolchain_check.sh` | Checks the cross compilers |
| `tests/ps2_explore*.sh` | Notes on probing the ps2sdk / gsKit APIs while writing `plat_ps2.c` |

---

## Helper scripts

All of them need `CF4_DATA` set to the game disc root.

```bash
export CF4_DATA=/mnt/d                       # e.g. the CD in drive D: under WSL

bash scripts/run-test.sh signin_new.txt 11000
CF4_TEST_SET="inGame=0" bash scripts/run-test.sh ows2_solve.txt 50000 --script OWS2.MPS
```

| Script | What it does |
|---|---|
| `scripts/run-test.sh <input> <until> [args]` | Runs one test into `out/<test>/` (screenshots, `engine.log`, `err.txt`). `CF4_SAVE=<file>` starts from a given save, `CF4_LOG=2` turns on tracing |
| `scripts/regress.sh baseline` / `check` | Runs 7 regression tests (34 screenshots) and compares their MD5s with a saved baseline. Make the baseline before a change and check after it: `IDENTICAL` means nothing changed on screen. `practice` and `dialogs` need `CF4_SAVE` |
| `scripts/build-ps2.sh [folders]` | Builds `CF4.ELF` and copies it into the given folders |
| `scripts/cma-check-all.sh` | Opens all 28 Secret Chamber Challenge layouts and checks, cell by cell, that every piece is drawn the way its collision mask reads (196 pieces, all 8 views) |
| `scripts/pentopix.py` | The per-screenshot check used by `cma-check-all.sh` |

### Fixing a bug: the usual workflow

1. Reproduce the report with an input script in `tests/`, starting the scene directly with `--script` and setting
   the needed state with `CF4_TEST_SET`.
2. Compare the behaviour with the original's code in the decompilation.
3. Fix it, then rerun the test and look at the screenshots.
4. Run `scripts/regress.sh check` to confirm nothing else changed.
5. Build the ELF with `scripts/build-ps2.sh` and test on hardware.

---

## Deliberate differences from the original

The goal is to match the original exactly. These are the exceptions:

- **CWS3 sled:** in the original, picking up a word while the new sled slides in skips the step that shows the sled,
  so it stays hidden for that puzzle. Here a halted queue still applies that step (`queue_skipped_fixups` in
  `src/action.c`).
- **Controller input:** pad and stick control of the cursor, the on-screen keyboard and stick slowdown are new, since
  the original only used a mouse and keyboard.
- **Saving location:** `4THADV.DAT` goes in the game folder on the USB / SD / HDD rather than on the memory card.

---

## Known limitations

- There's no Windows or Linux desktop build yet. The platform interface (`src/platform.h`) is small, so adding one
  is mostly a matter of writing a window, input and audio layer.
- Loading time on hardware depends on the storage device. USB 1.1 on the PS2 is slow, and the screen stays black
  with the hourglass cursor until the next scene has loaded, as in the original.
- Smacker decoding is the main remaining CPU cost during movies.

---

## Contributing

Bug reports are most useful with the scene or activity name, what you did, what you expected and a photo or
screenshot. When fixing something, add an input script to `tests/` that shows it, and make sure
`scripts/regress.sh check` still prints `IDENTICAL` (or explain which screenshots changed and why).

`docs/ENGINE_NOTES.md` has much more detail on each subsystem and on the original behaviours the scripts depend on.

---

## Legal

*The ClueFinders* and *The ClueFinders 4th Grade Adventures* are trademarks of their respective owners. This is an
unofficial fan project, not affiliated with or endorsed by them. It contains no code, art, sound, music, text or
other data from the original game. All of that is read at run time from a disc the user supplies. Please use your own
legally obtained copy of the game.

No license has been chosen for this code yet. Until one is added, all rights are reserved by the author.
