#!/bin/bash
. /etc/profile.d/ps2dev.sh
S=$PS2SDK/samples/rpc
grep -nE 'SifLoadModule|SifExecModule|rom0|irx|padInit|padPortOpen|waitPadReady|padSetMainMode|padInfoMode|padGetReqState|SifIopReset|#if|#else|#endif|ifdef' $S/pad/pad.c | head -50
echo ---- padx
grep -nE 'SifLoadModule|SifExecModule|rom0|irx|#if|#else|#endif|ifdef' $S/padx/padx.c | head -20
ls $S/pad $S/padx
cat $S/pad/Makefile $S/padx/Makefile 2>/dev/null | grep -vE '^#'
