#!/bin/bash
. /etc/profile.d/ps2dev.sh
grep -nE 'int PS2Kbd|PS2KBD_(READMODE|ESCAPE|RAWKEY|KEYMAP)|define PS2KBD_' $PS2SDK/ee/include/libkbd.h $PS2SDK/ee/include/ps2kbd.h | head -40
grep -nE 'D_CTRL_|DMA_CHANNEL_GIF|dmaKit_init|dmaKit_chan_init' $GSKIT/include/dmaKit.h $GSKIT/include/dmaInit.h $GSKIT/include/dmaCore.h 2>/dev/null | head -20
grep -nE 'GSKIT_ALLOC_USERBUFFER|GS_PSMZ_16S|GS_PSM_CT24|GS_FIELD_NORMAL' $GSKIT/include/*.h | head
grep -n 'int sceCdInit\|SCECdINIT' $PS2SDK/ee/include/libcdvd*.h | head -3
grep -nE 'clock\(|CLOCKS_PER_SEC' $PS2DEV/ee/mips64r5900el-ps2-elf/include/time.h $PS2DEV/ee/mips64r5900el-ps2-elf/include/machine/time.h 2>/dev/null | head
bin2c 2>&1 | head -3
