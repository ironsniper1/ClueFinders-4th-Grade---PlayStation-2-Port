#!/bin/bash
. /etc/profile.d/ps2dev.sh
echo "== samples"; ls $PS2SDK/samples 2>/dev/null | head -50
echo "== gsKit examples"; ls $GSKIT/examples 2>/dev/null; find $PS2DEV -maxdepth 3 -iname '*example*' | head
echo "== irx"; ls $PS2SDK/iop/irx | tr '\n' ' '; echo
echo "== Makefile.eeglobal"; ls $PS2SDK/samples/Makefile* 2>/dev/null
echo "== gsKit headers"; ls $GSKIT/include
echo "== audsrv.h"; grep -nE '^(int|void|unsigned|short).*audsrv_(init|set_format|play_audio|wait_audio|set_volume|available|queued|on_fillbuf)' $PS2SDK/ee/include/audsrv.h
echo "== pad"; grep -nE 'int (padInit|padPortOpen|padRead|padGetState|padSetMainMode)' $PS2SDK/ee/include/libpad.h
grep -nE 'PAD_(LEFT|RIGHT|UP|DOWN|CROSS|CIRCLE|START|SELECT|SQUARE|TRIANGLE)\b' $PS2SDK/common/include/libpad.h $PS2SDK/ee/include/libpad.h 2>/dev/null | head -12
grep -n 'struct padButtonStatus' -A 20 $PS2SDK/ee/include/libpad.h | head -25
echo "== gsKit tex/clut"; grep -nE 'gsKit_texture_upload|gsKit_prim_sprite_texture\b|gsKit_init_global|gsKit_init_screen|gsKit_sync_flip|gsKit_queue_exec|gsKit_vram_alloc|GS_PSM_T8|gsKit_mode_switch|gsKit_clear|gsKit_TexManager' $GSKIT/include/*.h | head -30
grep -n 'typedef struct gsTexture' -A 25 $GSKIT/include/gsInit.h | head -30
