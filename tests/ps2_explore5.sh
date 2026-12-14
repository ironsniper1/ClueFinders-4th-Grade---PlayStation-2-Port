#!/bin/bash
. /etc/profile.d/ps2dev.sh
sed -n '1,60p' $PS2SDK/ee/include/libpad.h
grep -nE 'PAD_STATE_|PAD_MMODE|padInfoMode|PAD_TYPE' $PS2SDK/ee/include/libpad.h | head -30
ls $PS2SDK/samples | head -40; ls $PS2SDK/samples/* -d | grep -i pad
find $PS2SDK -iname '*pad*' | head -20
