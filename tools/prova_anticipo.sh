#!/bin/bash
# =============================================================================
# tools/prova_anticipo.sh [32|64] - what is typed while a command runs is kept
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# listabug K15. On the console: two lines and a half typed during a sleep must
# run in their order once it ends. On a pty: tools/prove/anticipoprova.c, the
# shell started as forkpty does and as sshd does, a line at once, after 20 ms,
# 200 ms and 2 s. Without a width, both, one beside the other. Under a minute.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
if [ -z "$1" ]; then bash "$0" 32 & a=$!; bash "$0" 64 & b=$!; r=0; wait $a || r=1; wait $b || r=1; exit $r; fi
BIT=$1; X=${EXOS_FUORI:-$HOME/ex_os}/cross_build/nasi5deb; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
mkdir -p "$D/a" "$D/lib" /tmp/exos
CF="-ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI -w -Ilib/include"
if [ "$BIT" = 64 ]; then
    GCC=$X/exos-cross64/bin/x86_64-exos-gcc; CF="-m64 $CF"
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=1024M; ISO=dist/exos64.iso
else
    GCC=$X/exos-cross/bin/i386-exos-gcc; CF="-m32 -march=pentium-mmx $CF"
    export EXOS_QEMU=qemu-system-i386 EXOS_RAM=256M; ISO=dist/exos.iso
fi
gcc $CF -c lib/libc.c -o "$D/lib/libc.o" && ar rcs "$D/lib/libc.a" "$D/lib/libc.o" &&
"$GCC" -O2 -w -static -Ilib/include -L"$D/lib" tools/prove/anticipoprova.c -o "$D/a/an" || exit 1
/usr/sbin/mke2fs -q -t ext4 -d "$D/a" "$D/hd.img" 16M || exit 1
export EXOS_ISTANZA=an$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM=${EXOS_CDROM:-$ISO}
export EXOS_QEMU_EXTRA="-enable-kvm -smp 2 -drive file=$D/hd.img,format=raw,if=ide,index=0"
S=/tmp/exos/serialan$BIT.txt; rm -f "$S"
# ! every line sent takes 2 s of drain: the sleep has to outlast all of them
timeout 150 python3 tools/qemu_drive.py "key:alt-f1@~15" "mount hd0 /disk@~8" "/disk/an@~40" \
    "sleep 9000@0" "echo pri\"\"mariga@0" "echo secon\"\"dariga@~12" > "$D/log" 2>&1
T=$(tr -d '\r' < "$S" 2>/dev/null | sed 's/\x1b\[[0-9;]*[A-Za-z]//g')
echo "$T" | grep -a '^AN' | cut -c1-300 | sed "s/^/$BIT bit: /"
n=$(echo "$T" | grep -ac '^primariga\|^secondariga')
v=$(echo "$T" | grep -a '^primariga\|^secondariga' | tr '\n' ' ')
r=0
[ "$v" = "primariga secondariga " ] && echo "$BIT bit: [OK] console: $v" || { echo "$BIT bit: [NO] console: '$v' ($n)"; r=1; }
echo "$T" | grep -aq '^AN FINE TUTTO' && echo "$BIT bit: [OK] pty" || { echo "$BIT bit: [NO] pty"; r=1; }
exit $r
