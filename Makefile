# CF4 engine. Targets:
#   make headless   - test build: virtual clock, scripted input, PNG frames (Linux / WSL)
#   make clean
CC ?= gcc
CFLAGS ?= -std=c99 -D_DEFAULT_SOURCE -O2 -g -Wall -Wextra -Wno-unused-parameter
CORE = src/common.c src/rsc.c src/aseq.c src/png.c src/mps.c src/obj.c src/trinket.c src/anim.c \
       src/sound.c src/font.c src/text.c src/action.c src/ports.c src/player.c src/smacker.c src/movie.c src/multi.c src/character.c src/laptrap.c src/cmds.c src/cursor.c src/puzzle.c src/backpack.c src/map.c src/pento.c src/trigger.c src/dialog.c src/main.c

headless: build/cf4-headless

build/cf4-headless: $(CORE) src/plat_headless.c src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -rdynamic -o $@ $(CORE) src/plat_headless.c -lm

# ---------------- PlayStation 2 (ps2dev: source /etc/profile.d/ps2dev.sh) ----------------
# storage: USB and MX4SIO through BDM (mass0:..), MMCE (mmce0:/mmce1:), internal HDD (APA + PFS, pfs0:)
PS2_IRX = iomanX fileXio sio2man padman libsd audsrv usbd bdm bdmfs_fatfs usbmass_bd mx4sio_bd mmceman \
          poweroff ps2dev9 ps2atad ps2hdd ps2fs ps2kbd
PS2_IRX_C = $(foreach m,$(PS2_IRX),build/ps2/irx_$(m).c)
EE_CC = mips64r5900el-ps2-elf-gcc
EE_CFLAGS = -std=gnu99 -D_EE -G0 -O2 -Wall -Wno-unused-parameter -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include -I$(GSKIT)/include
EE_LDFLAGS = -T$(PS2SDK)/ee/startup/linkfile -L$(PS2SDK)/ee/lib -L$(GSKIT)/lib -Wl,-zmax-page-size=128
EE_LIBS = -lgskit -ldmakit -laudsrv -lpadx -lkbd -lmouse -lpatches -lcdvd -lfileXio -lm

# (the Windows drive is case-insensitive, so the debug build must not be called cf4.elf)
ps2: build/ps2/cf4-debug.elf

build/ps2/irx_%.c: $(PS2SDK)/iop/irx/%.irx
	@mkdir -p build/ps2
	bin2c $< $@ $*_irx

build/ps2/cf4-debug.elf: $(CORE) src/plat_ps2.c src/*.h $(PS2_IRX_C)
	@mkdir -p build/ps2
	$(EE_CC) $(EE_CFLAGS) -g -o $@ $(CORE) src/plat_ps2.c $(PS2_IRX_C) $(EE_LDFLAGS) $(EE_LIBS)
	mips64r5900el-ps2-elf-strip -o build/ps2/CF4.ELF $@

clean:
	rm -rf build
