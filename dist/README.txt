ClueFinders 4th Grade Adventures - PlayStation 2 port
=====================================================

This folder is the whole game: CF4.ELF plus the disc's RSC and scripts folders.
Copy the folder, keeping its name CF4PS2, to the top level of any of these:

  USB stick (FAT32 or exFAT)   ->  mass:/CF4PS2/CF4.ELF
  MX4SIO SD card               ->  mass:/CF4PS2/CF4.ELF  (some launchers call it mx4sio:)
  MMCE SD card (SD2PSX etc.)   ->  mmce0:/CF4PS2/CF4.ELF or mmce1:/CF4PS2/CF4.ELF
  Internal HDD (APA / PFS)     ->  hdd0:__common:pfs:/CF4PS2/CF4.ELF

Start CF4.ELF from a homebrew launcher (wLaunchELF, OPL's ELF loader, ...).
The game reads its data from the folder it was started from. If it can't use that
folder, it looks for a CF4PS2 folder on every device above.

Saving: players are saved to 4THADV.DAT in the same folder, at every scene change
and when you quit (as the original did). The memory card is not used.
Keep the device writable.

Controls: left stick or D-pad = cursor, Cross = click, Start = Enter,
Triangle = Esc, Square = Space (skips movies). A USB keyboard works too.
