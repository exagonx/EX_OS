#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_smap.sh [32|64] [cd.iso] - SMAP (voce 193 point 4)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The system on an EMULATED processor with every protection (-cpu max), two of
# them: the kernel that touches a program's memory outside utente.c stops
# there. No KVM on purpose, many computers have no SMAP to lend. The programs
# below go through signals, threads, fork, sockets, files, maps: a call shut
# by mistake (g_chiuse, kernel/syscall/syscall.c) comes out as a PANIC.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/smap-$BIT
rm -rf "$D"; mkdir -p "$D/albero" /tmp/exos
if [ $BIT = 64 ]; then
    CD="${2:-$PWD/dist/exos64.iso}"; export EXOS_QEMU=qemu-system-x86_64; RAM=1024M
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc"
else
    CD="${2:-$PWD/dist/exos.iso}"; unset EXOS_QEMU; RAM=256M
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
PROVE="smapprova uidprova sigioprova statprova dirfdprova chrootprova sigilliprova buchiprova"
c=()
for p in $PROVE; do
    [ -f "tools/prove/$p.c" ] || { echo "  [--] manca tools/prove/$p.c"; continue; }
    "$GCC" -static -O1 -w "tools/prove/$p.c" -o "$D/albero/$p" -lpthread 2> "$D/$p.gcc" || { echo "  [--] $p non si compila ($D/$p.gcc)"; continue; }
    c+=("/disk/$p@~60" "echo ESCE-$p@1")
done
/usr/sbin/mke2fs -q -t ext2 -b 4096 -L smap -d "$D/albero" "$D/hd.img" 48M || exit 1
export EXOS_ISTANZA=smap$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="-cpu max -smp 2 -drive file=$D/hd.img,format=raw,if=ide -nic none"
rm -f "/tmp/exos/serialsmap$BIT.txt"
timeout 900 python3 tools/qemu_drive.py "key:alt-f1@30" "mount hd0 /disk@6" "/disk/smapprova ac@~30" "${c[@]}" \
    "ls -l /disk@3" "ps@3" "cat /proc/cpuinfo@3" "umount /disk@4" "echo SMAP CODICE@2" > "$D/drive.log" 2>&1
f="$D/uscita.txt"
tr -d '\r' < "/tmp/exos/serialsmap$BIT.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$f"
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "protezioni accese:.* SMAP" "$f" && si "SMAP acceso" || no "SMAP non acceso ($f)"
[ "$(grep -ac '^SMAPPROVA: FINE' "$f")" -ge 2 ] && si "AC acceso dal programma: chiuso all'ingresso" || no "smapprova"
grep -aq "SMAP CODICE" "$f" && si "arrivato in fondo" || no "non e' arrivato in fondo"
grep -a "PANIC\|Messaggio:" "$f" | head -3; grep -aq "PANIC" "$f" && no "PANIC" || si "nessun PANIC"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
