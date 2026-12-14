#!/bin/bash
. /etc/profile.d/ps2dev.sh
sed -n '100,200p' $GSKIT/include/gsTexture.h
grep -nE 'define GS_MODE_(NTSC|PAL|DTV_480P)\b|define GS_(PERSISTENT|ONESHOT|SETTING_ON|SETTING_OFF|NONINTERLACED|INTERLACED|FIELD|FRAME)\b|define GS_CLUT_STORAGE_CSM1|define GS_PSM_CT32|define GS_FILTER_NEAREST|define GS_SETREG_RGBAQ' $GSKIT/include/*.h | head -20
grep -nE 'Mode;|Interlace;|Field;|PSM;|PSMZ;|ZBuffering;|DoubleBuffering;|PrimAlphaEnable;|Width;|Height;' $GSKIT/include/gsInit.h | sed -n '1,30p'
grep -n 'gsKit_texture_size\|gsKit_setup_tbw\|gsKit_set_display_offset\|gsKit_set_primalpha\|gsKit_set_clamp\|gsKit_TexManager_bind' $GSKIT/include/*.h
ls $PS2SDK/ee/include | grep -iE 'kbd|mouse|filexio|sbv|loadfile|iopcontrol|sifrpc|ps2sdkapi|usbhdfsd|libmouse|libkbd'
grep -n 'sbv_patch' $PS2SDK/ee/include/sbv_patches.h | head -5
grep -nE 'irx_start|extern unsigned char' $PS2SDK/ee/include/*irx*.h 2>/dev/null | head
ls $PS2SDK/ee/lib | grep -iE 'sbv|patches|filexio|mouse|kbd|gskit|dmakit|audsrv|pad'
