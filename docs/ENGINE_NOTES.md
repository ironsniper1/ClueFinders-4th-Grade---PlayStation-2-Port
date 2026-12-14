# Engine notes

Detailed development notes kept while the engine was written (moved here from the engine's original README; paths updated to this repository's layout).


A from-scratch C99 engine that runs the original game data from the disc: the compiled `.mps` scripts, the
`.RSC` archives (art, sound, fonts, palettes) and, later, the Smacker movies. Nothing from `4THADV32.EXE` is
reused: the engine's behaviour is re-implemented from the decompilation (function names and addresses are cited
in the source). The goal is a PlayStation 2 build. Desktop builds come first for development.

## Layout

| file | what |
|---|---|
| `src/platform.h` | the only interface to the system: clock, input events, 8-bit frame + palette, audio callback, files |
| `src/plat_headless.c` | test platform: virtual clock, scripted input, frames saved as PNG |
| `src/rsc.c` | NE `.RSC` archives: every archive in `RSC\` is registered; `CacheDLL` ones are searched first |
| `src/aseq.c` | ASEQ animations (sequences, steps, RLE cels with the 8 draw directions), RRGB palettes |
| `src/mps.c` | compiled `.mps` loader, symbol table, expression evaluator, interpreter (`mps_Interpret`) |
| `src/obj.c` | script objects: set/get/play dispatch through the class chain, events, factories, commands |
| `src/trinket.c` | on-screen objects (OMTrinket) and the game window: z-order, drawing, mouse routing |
| `src/anim.c` | OMAnimation / RAnimation / RPButton (`anim_Step`, `ApplyFrame`) |
| `src/text.c` + `src/font.c` | RText, RSelList, NFNT bitmap fonts |
| `src/action.c` | RQueue / RCompositeAction / RRandomAction and the queued actions |
| `src/player.c` | RWorldPort: players, the 0xBE8-byte player record, properties, `4THADV.DAT` |
| `src/ports.c` | RScenePort (scene events, music), RKbdInp, RSmackerMovie (placeholder) |
| `src/sound.c` | software mixer for WAVE resources (mono 22050 Hz) |
| `src/cmds.c` | bare commands: CacheDLL, Scene, RandomNumber, PlaySound, StartTransition, ... |
| `src/smacker.c` | Smacker decoder (video trees, mono/full/skip/fill blocks, palette deltas, DPCM audio) |
| `src/movie.c` | RSmackerMovie: frame timing, palette to the window, audio stream, signals, `finished`; MovieAction |
| `src/multi.c` | OMMultiTrinket (parts with dz/id, union bounds, part hit test) and RHotSpot |
| `src/backpack.c` | RBackPack (open backpack, item slots, drag in/out, close) |
| `src/trigger.c` | RTrigger (pull lever) and RAnimationTrigger (timer events) |
| `src/dialog.c` | RDialog (modal boxes: picture, graphics, buttons, click blocker) |
| `src/character.c` | RCharacter (settle pose, playAnim, speech via AUDIO.MAP lip-sync sequences, fidgets), CharacterAnimAction, CharacterSpeechAction |

Smacker check: `tests/smktest.c` decodes a movie to PNG frames and a WAV. Against ffmpeg, frames 1, 700 and 1733 of
`MVOP1.SMK` match pixel for pixel and all 4,769,767 audio samples match.

## Building and running (WSL / Linux)

```
make headless
cd out
../build/cf4-headless --data $CF4_DATA --out . --input ../tests/signin_new.txt --until 11000
```
`--data` is the disc root (it holds `RSC\` and `scripts\`). The input script (`tests\*.txt`) gives timed mouse
and key events and `shot` lines that save PNG frames. `--every <ms>` saves a frame periodically.

## Toolchains (installed in WSL Ubuntu)

| target | compiler | where |
|---|---|---|
| headless test | `gcc` | Ubuntu |
| Windows | `x86_64-w64-mingw32-gcc` 13 | apt package `gcc-mingw-w64-x86-64` |
| PS2 | `mips64r5900el-ps2-elf-gcc` 15.2, ps2sdk, gsKit | ps2dev v2.0.0 in `/usr/local/ps2dev`; environment from `/etc/profile.d/ps2dev.sh` (copy of `tools/ps2dev-env.sh`) |

`tests/toolchain_check.sh` builds a hello-world with both cross compilers.

## PlayStation 2 build

```
source /etc/profile.d/ps2dev.sh; make ps2
```
Produces `build/ps2/CF4.ELF` (stripped) and `build/ps2/cf4-debug.elf`. Every IOP module it needs is embedded
in the ELF: iomanX + fileXio (all file access goes through fileXio), ps2sdk's sio2man + padman (with libpadx),
libsd + audsrv, BDM (bdm, bdmfs_fatfs, usbd, usbmass_bd, mx4sio_bd), mmceman, the HDD stack (poweroff, ps2dev9,
ps2atad, ps2hdd, ps2fs) and ps2kbd. The IOP is always reset first. MMCE, HDD and MX4SIO drivers are loaded
only for a start from that device, or one at a time (MX4SIO last) when the data is not found: mx4sio_bd's
start never returns in PCSX2, and under `host:` none of them are loaded.

**Running it:** `tools\Make-Ps2Folder.ps1 -Disc D:\ -Destination E:\CF4PS2` copies `CF4.ELF` with the disc's `RSC\` and
`scripts\` (345 MB). Put the `CF4PS2` folder at the top of a USB stick, an MX4SIO or
MMCE SD card, or the HDD's `__common` partition and start `CF4.ELF` with a homebrew launcher (wLaunchELF, or
OPL's ELF loader) on a PS2 that runs homebrew (for example FreeMcBoot). The data is read from the ELF's folder
(`mass:`, `mmce0:`, `hdd0:<partition>:pfs:` is mounted as `pfs0:`, `cdrom0:`, `host:`); if that fails, `CF4PS2`
is searched for on mass0:–mass4:, mmce0:, mmce1: and pfs0: (`hdd0:__common`). The player save file `4THADV.DAT`
is written in that folder, at every scene transition and on Quit (the memory card is not used). In PCSX2 the
folder works through `host:`.

**Controls:** left stick or D-pad moves the cursor, Cross is the mouse button, Start = Enter, Triangle = Esc,
Square = Space. On the sign-in screen the on-screen keyboard opens when you click the name box (an empty line) or
New Player Sign-In: D-pad or stick picks a key, Cross types, Square deletes, Start or OK closes it; then click
Start Game. Select also opens and closes it. Clicking a name only highlights it (double-click starts, as in the
original). The cursor is the game's own (ASEQ 25–38 with the original hotspots, `src/cursor.c`) and is hidden
while a movie plays; background music waits until a movie has finished.
A USB keyboard also works. The pad uses ps2sdk's `sio2man.irx` / `padman.irx` with `libpadx` (MX4SIO and MMCE
need that sio2man; until 2026-12-05 the BIOS's `rom0:SIO2MAN` / `rom0:PADMAN` with `libpad` were used).

**Display:** the 640×480 frame is drawn as one 8-bit texture with its palette, scaled to the TV mode
(NTSC 640×448, PAL 640×512).

## Status

**PS2 (PCSX2, 2026-11-29):** boots from `host:`, plays the intro movies with sound, reaches the sign-in screen;
the pad moves the cursor, the on-screen keyboard enters a name and Start Game enters the first scene. Music plays
correctly (after fixing a mixer position overflow that looped sounds after ~3 s; `tests/soundtest.c` guards it).
Not yet tried on a console.

Runs `STARTUP.MPS` → `SIGNIN.MPS` → `CBA1.MPS`. The sign-in screen matches the original (text, fonts, list, buttons,
enabled states); typing a name and pressing Start creates a player and enters the opening scene with the puzzle
data shown.

The intro movies (logo, opening, title) play with sound and can be skipped with Space as in the original.

The opening scene (CBA1) plays as in the game: the second opening movie, the team walking in, the dealer's and
Joni's dialogue with lip sync and blinks; clicking a jeep plays LapTrap's line and the driving movie, and the game
moves on to the Cairo hub (CHUB). Tests: `tests/cba1_intro.txt`, `tests/cba1_click.txt` (run with `--jitter`).

LapTrap (`src/laptrap.c`): the menu with Quit Game, Sign In, Return to Game, Settings (music on/off), Credits and
the Cairo / Oasis maps (choosing a place travels there); a click outside the robot closes it. The ClueFinders Club
(six team pages) and Progress and Levels (title with the player's name; per activity four level buttons coloured by
`levelColor` and an auto-leveling box; changing the level of the activity you are in asks first with the
original Yes / No dialog) work too. In practice mode LapTrap opens on Choose an Activity (laptrap_ShowIcon: a GO
button per activity, Sign In, Choose Levels, and the menu button; GO on the activity you are in just closes it), also
reached from the menu and from Choose Levels. Tests: `tests/laptrap.txt`, `tests/laptrap_return.txt`,
`tests/practice.txt` (needs a save with Bob), `tests/lt_club.txt` (Club, a team page, Progress, level changes and the dialog). Players are saved to `4THADV.DAT` at every scene transition, as in the original.

Worksheet puzzles (`src/puzzle.c`): RPuzzle, the draggable answers RGraphicTextAnswer / RGraphicAnswer, and the
containers RHorizontalValueContainer and RAttributeContainer. CWS1 (the coffee-cup tray) plays through: cups drag
onto the tray, slide into a row, go home when dropped elsewhere, and the right total fires `puzzleSolved`. CWS4,
OWS4, PWS1 and PWS2 set up correctly (dragging not yet tested there). Start a worksheet directly with
`--script CWS1.MPS` (a test player is made when there is no save file); `tests/ws_smoke.sh CWS1 CWS4 ...`
screenshots each one. `--watchdog <s>` prints a backtrace if a headless run hangs.

Backpack (`src/backpack.c`, RBackPack): clicking the closed backpack opens it with the items from the player record
in a 4 × 3 grid; items found in a scene (glyphs, gems) are dragged onto it and stored; the buckle closes it; items
can be dragged back out (`objectDropped`, used by the hubs). Script-made RAnimations are movable by default, as in
the original. Test: `CF4_TEST_ITEM=1` queues an item in every worksheet for the `--script` test player
(`tests/bp3.txt` solves CWS1, opens the backpack and drops the glyph in).

Interrupting a character (`play sQueue halt`, e.g. clicking a jeep in CBA1) now stops the voice as well as the
lip sync (`snd_stop_ctx`).

More worksheets: RFabricContainer (CWS2 cloth cutting), RStackingContainer (OWS1), RHorizontalContainer (OWS2
sentence building: blocks insert where they are dropped, solved when the attribute string matches), and
RDoubleGraphicTextAnswer play through headless. PlayAnimAction plays a named animation and waits for it.
RMap + MapAction (`src/map.c`, OWS3): terrain grid, direction arrows per cell, traps / off-map sounds, 'finished';
OWS3 dataset 38 walks to the cheese. Tests: `tests/ows2.txt`, `tests/ows3.txt`.
Dropping a container leaves its answers `isUsed` 1, as in the original (~RContainer 00422b5d keeps the stale
+0xf8 pointer): OWS2's pClean and OWS1's pCleanupColumn drop the container, then delete only the unused
answers, so the solved sentences / columns stay on screen (`Answer.in_dropped_container`). Tests:
`tests/ows2_solve.txt` (practice, `CF4_TEST_SET=inGame=0`), `tests/ows2_solve_game.txt`, `tests/practice_ows2.txt`,
`tests/ows1_solve.txt` (OWS1 practice: the built column stays under its cap).

Actions bind their object when they are created, as the original factories do, so OWS3's
`PropertyAction "mouse.i" ...` in a loop hides mice 2–4. RAnimation `frameNotification` fires `frameNotify` for
each cel, and a container carries its held answers when it moves (RContainer::OffsetBy): in CWS3 the
words ride off on the sled (`tests/cws3b.txt`). One deliberate change from the original: if a word is picked up
while the new sled slides in, the interrupted queue skipped `PropertyAction "sled" "visible" kTrue` and the sled
stayed hidden for that puzzle; a halted queue now still applies that step (`queue_skipped_fixups` in
`src/action.c`, test `tests/cws3_sled.txt` with `--script CWS3.MPS`).

RPentominoGame (`src/pento.c`, CMA): the board's solution boxes, twelve pieces with the original 5 × 5 masks for
their 8 views (view → draw direction table), home boxes, snapping to the nearest cell, flipper / rotater buttons
(level 2 and 3), 'solved'. `tests/cma.txt` solves solution 8; `CF4_TEST_LEVEL=1..3` sets every activity's level
for the test player (`tests/cma_fr.txt` flips and rotates a piece at level 3). `play anim forever` is supported.
Draw directions (cel_draw / cel_hit): bits 1 and 2 mirror x / y, and bit 4 turns the cel 90 degrees clockwise
before the mirrors. Only that reading makes the original view table (004c4380: 0 4 3 7 1 5 2 6) draw every
piece the way its mask reads; as a plain swap of x and y, views 1, 3, 5 and 7 came out mirrored. Test:
`tests/cma_look.txt` with `CF4_TEST_SET=inGame=0;CMAPracticeModeSolutionNumber=n` (n = 0..27; solution n+1).

LapTrap's map buttons follow MapButton: the current place is highlighted, places not visited yet
(`visitedCount` 0) show their frame 3 and only play LapTrap's line 0x7731 when clicked.

MoveXAction / MoveYAction (conveyor belts, water): the trinket moves on each frame of the driving animation, then
snaps to the end position. CWS4 (the package / push-pin game) plays through: `tests/cws4_1.txt` drops the pin on
Louisiana, the package rides out and the next one rides in. Script-added parts of an OMMultiTrinket
(`addTrinket`) stay owned by their variables, as in the original, so dropping the multi-trinket no longer
destroys them (CWS4's package, CBA2's characters on the boat).

RTrigger / RAnimationTrigger (`src/trigger.c`, OMA): the catapult lever follows the mouse (frame =
(x − pressX) / framePixelDelta + pressFrame, sfxID once per pull) and fires 'fired' or 'clicked' on release; the
timer fires 'newFrame' framesPerSecond times a second between start and stop. OMA plays through:
`tests/oma_solve.txt` (run with `--script OMA.MPS`) knocks down all four crocodiles, walks out and reaches PBA.
A playing RSmackerMovie is drawn over every trinket, as the original blits it straight to the screen (OMA's
walk-out movie was under the scene).

RDialog (`src/dialog.c`): the modal boxes of the sign-in screen (Exit Game, Delete Player with Ctrl-R, list
full) and the congratulations box after the epilogue (Play Again / Quit). A full-screen part swallows clicks
outside the box and no keys reach the scene while it is open (the window's key link is cleared, as in the
original). Players are also written to `4THADV.DAT` when the program ends (WinMain's worldport_SaveAndClose).
Tests: `tests/signin_dialogs.txt`, `tests/ending.txt` (`CF4_TEST_SET="prop=value;..."` sets RWorldPort
properties for the `--script` test player; headless input accepts `key ctrl-r`).

Scene changes (`src/cmds.c`, EffectsWindow): the original has no fade or wipe between scenes (its wipe and slide
code is never called). StartTransition / GoToBlack paint the screen black and nothing more is shown, with the
hourglass cursor, until the new script's EndTransition (or DisplayScreen, which OHUB uses after GoToBlack when
the gang walks through a door: `tests/ohub_door.txt`) shows the finished scene at once; clicks and keys made
while black are dropped (app_FlushInputMessages). Headless the black lasts a frame; on real hardware, as long as
the scene takes to load.

Speed: drawing sprite cels was 94% of the engine's CPU time (a divide, a modulo and four clip tests per pixel);
`cel_draw` now copies whole row segments with memset / memcpy and stops at the bottom of the clip, 16x faster
with byte-identical output. The cursor is drawn into the frame over a saved 64x64 patch (put back after
presenting) instead of onto a full copy of the frame, and on the PS2 the frame is DMAed to the GS straight from
`g_win.fb` (128-byte aligned) unless the on-screen keyboard or the fallback arrow has to be drawn over it. That
leaves one full-frame copy (background to frame) per frame. Smacker decoding (`big_get`, bit-serial Huffman) is the
next cost, in movies only. Profile with gprof (`-pg`); check output against saved screenshots of the tests.

Not done yet: the Windows platform layer.
