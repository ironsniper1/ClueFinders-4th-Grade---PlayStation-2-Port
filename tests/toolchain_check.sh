#!/bin/bash
# Builds a tiny program with both cross compilers to confirm the toolchains work.
set -e
. /etc/profile.d/ps2dev.sh
echo "PS2SDK=$PS2SDK"
ls "$PS2SDK/ee/lib" | grep -E 'libaudsrv|libpad|libpatches|libcdvd|libdebug' | tr '\n' ' '; echo
ls "$GSKIT/lib" | tr '\n' ' '; echo
cd "$(dirname "$0")/.."
mkdir -p build/check
cat > build/check/hello.c <<'EOF'
#include <stdio.h>
int main(void) { printf("hello from CF4 toolchain check\n"); return 0; }
EOF
mips64r5900el-ps2-elf-gcc -D_EE -I"$PS2SDK/ee/include" -I"$PS2SDK/common/include" -T"$PS2SDK/ee/startup/linkfile" \
  -L"$PS2SDK/ee/lib" -o build/check/hello.elf build/check/hello.c -Wl,--start-group -lpatches -lc -lkernel -Wl,--end-group 2>&1 | tail -5 || true
if [ ! -f build/check/hello.elf ]; then
  # newer ps2sdk: the compiler driver knows the specs; try the plain form
  mips64r5900el-ps2-elf-gcc -o build/check/hello.elf build/check/hello.c 2>&1 | tail -5
fi
file build/check/hello.elf
x86_64-w64-mingw32-gcc -o build/check/hello.exe build/check/hello.c
file build/check/hello.exe
