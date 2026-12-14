#!/bin/bash
. /etc/profile.d/ps2dev.sh
grep -n 'struct gsTexture' -A 30 $GSKIT/include/gsInit.h | sed -n '1,32p'
echo "== audsrv"; grep -nE 'audsrv_|struct audsrv_fmt' $PS2SDK/ee/include/audsrv.h | head -40
echo "== Makefile.eeglobal"; cat $PS2SDK/samples/Makefile.eeglobal
echo "== Makefile.pref"; cat $PS2SDK/samples/Makefile.pref
echo "== sif loadmodule"; grep -nE 'SifExecModuleBuffer|SifLoadModule\(|SifInitRpc|sbv_patch_enable_lmb|SifIopReset|SifIopSync' $PS2SDK/ee/include/*.h | head
echo "== irx embed"; ls $PS2SDK/ee/lib | grep -i irx | head; ls $PS2SDK/bin
echo "== gsKit examples src"; find / -path /proc -prune -o -name '*.c' -path '*gsKit*' -print 2>/dev/null | head
echo "== texture_upload / clut"; sed -n '100,200p' $GSKIT/include/gsTexture.h
echo "== mode consts"; grep -nE 'GS_MODE_(NTSC|PAL|DTV_480P|VGA_640_60)\b|GS_PERSISTENT|GS_ONESHOT|GS_SETTING_(ON|OFF)|GS_NONINTERLACED|GS_INTERLACED|GS_FIELD|GS_FRAME|GS_CMODE' $GSKIT/include/gsInit.h | head -20
echo "== ps2kbd/mouse ee"; ls $PS2SDK/ee/include | grep -iE 'kbd|mouse|ps2_filesystem|fileXio|ps2sdkapi|sbv|loadfile|iopcontrol|sifrpc'
