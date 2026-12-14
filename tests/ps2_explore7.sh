#!/bin/bash
. /etc/profile.d/ps2dev.sh
grep -nE 'int PS2Mouse|typedef|PS2MOUSE_|x;|y;|wheel|buttons|struct' $PS2SDK/ee/include/libmouse.h $PS2SDK/ee/include/ps2mouse.h | head -50
