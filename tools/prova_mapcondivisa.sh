#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_mapcondivisa.sh [32|64] - MAP_SHARED for writing (D20a)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/mapcondivisa.c inside EX-OS (dist/exos.iso or exos64.iso:
# kernel 0.388) on an ext2 test disk, then from outside: debugfs reads
# mc.dat back (the writes of both processes, the size not grown) and
# e2fsck -fn must find the disk clean.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/mapcondivisa-$BIT
rm -rf "$D"; mkdir -p "$D/albero" "$D/lib" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc"
    CF="-m64 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc"
    CF="-m32 -march=pentium-mmx -mtune=pentium-mmx -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
gcc $CF -w -Ilib/include -c lib/libc.c -o "$D/lib/libc.o" && ar rcs "$D/lib/libc.a" "$D/lib/libc.o" || exit 1
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/mapcondivisa.c -o "$D/albero/mapcondivisa" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L mc -d "$D/albero" "$IMG" 8M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=mc$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none"
SER=/tmp/exos/serialmc$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@2" \
    "/disk/mapcondivisa /disk/mc.dat@~20" "echo MC CODICE \$?@2" "sync@2" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^MC \|EX-OS 0\.\|FAULT\|PANIC" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^MC FINE TUTTO" "$D/seriale.txt" && grep -aq "^MC CODICE 0" "$D/seriale.txt" \
    && si "dentro EX-OS: tutti i controlli" || no "dentro EX-OS: $(grep -a '^MC MALE' "$D/seriale.txt" | head -3 | tr '\n' ' ')"
/sbin/debugfs -R "dump /mc.dat $D/mc.dat" "$IMG" > /dev/null 2>&1
if [ -f "$D/mc.dat" ]; then
    python3 - "$D/mc.dat" > "$D/disco.txt" <<'PY'
import sys
d = open(sys.argv[1], "rb").read()
def c(cond, t): print(("  [OK] " if cond else "  [NO] ") + t)
c(len(d) == 8292, "dal disco: dimensione %d (8292: la scrittura oltre la fine non l'ha allungato)" % len(d))
c(d[100:110] == b"ciao-padre", "dal disco: 100 = %r" % d[100:110])
c(d[5000:5011] == b"ciao-figlio", "dal disco: 5000 = %r (scritto dal figlio nella sua mappa)" % d[5000:5011])
c(d[200:217] == b"scritto-con-write", "dal disco: 200 = %r" % d[200:217])
c(d[300:311] == b"dalla-mappa", "dal disco: 300 = %r" % d[300:311])
c(d[27:28] == b"b" and d[8191:8192] == bytes([97 + 8191 % 26]), "dal disco: il resto com'era")
PY
    cat "$D/disco.txt"
    ok=$((ok + $(grep -c '\[OK\]' "$D/disco.txt"))); no=$((no + $(grep -c '\[NO\]' "$D/disco.txt")))
else
    no "debugfs non trova /mc.dat"
fi
e=$(/sbin/e2fsck -fn "$IMG" 2>&1); [ $? = 0 ] && si "e2fsck -fn: pulito" || no "e2fsck: $(echo "$e" | tail -3 | tr '\n' ' ')"
grep -aq "FAULT\|PANIC" "$D/seriale.txt" && no "FAULT o PANIC in $D/seriale.txt"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
