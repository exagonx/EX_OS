#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_nx.sh [32|64] - SMEP, UMIP and NX (voce 193, kernel 0.400);
# at 64 bit also the kernel's own W^X, read in the live page tables (0.402)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/nxprova.c inside EX-OS (dist/exos.iso or exos64.iso) on two
# machines at the same time: this computer's CPU, and one without NX, SMEP
# and UMIP, where the system must start all the same and say so in the log.
# Needs KVM: without it QEMU's own CPU is used for both.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/nx-$BIT
rm -rf "$D"; mkdir -p "$D/albero" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; export EXOS_QEMU=qemu-system-x86_64; RAM=1024M; VECCHIA="qemu64,-nx"
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc"
else
    CD="$PWD/dist/exos.iso"; unset EXOS_QEMU; RAM=256M; VECCHIA="pentium3"
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
"$GCC" -O1 tools/prove/nxprova.c -o "$D/albero/nxprova" || exit 1
QUESTA=max; KVM=""; [ -w /dev/kvm ] && { KVM="-enable-kvm"; QUESTA="host,+umip"; }
gira() {    # name cpu
    /usr/sbin/mke2fs -q -t ext2 -b 1024 -L nx -d "$D/albero" "$D/$1.img" 4M || return
    export EXOS_ISTANZA=nx$1$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
    export EXOS_QEMU_EXTRA="$KVM -cpu $2 -smp 2 -drive file=$D/$1.img,format=raw,if=ide -nic none"
    rm -f "/tmp/exos/serialnx$1$BIT.txt"
    timeout 200 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "/disk/nxprova@~20" \
        "cat /proc/cpuinfo@3" "mona:$D/$1.tlb=info tlb@6" "echo NX CODICE@1" "umount /disk@3" > "$D/$1.log" 2>&1
    tr -d '\r' < "/tmp/exos/serialnx$1$BIT.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$D/$1.txt"
}
gira questa "$QUESTA" & gira vecchia "$VECCHIA" & wait
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
f="$D/questa.txt"
grep -a "^NX \|^UM \|protezioni accese\|NX acceso" "$f" | cut -c1-120
grep -aq "^NX FINE 0" "$f" && si "tutte le prove, con questa CPU" || no "nxprova ($f)"
if grep -a "^flags" "$f" | grep -qw umip; then
    # KVM lends UMIP to a CPU without it, but cannot catch smsw
    q=5; grep -qw umip /proc/cpuinfo || q=4
    [ "$(grep -ac '^UM .*SIGSEGV' "$f")" -ge $q ] && si "UMIP: almeno $q istruzioni su 5 danno SIGSEGV" || no "UMIP"
else echo "  [--] questa CPU non ha UMIP"; fi
if [ $BIT = 64 ]; then
    grep -aq "PAGING: NX acceso" "$f" && si "NX acceso" || no "NX spento"
    grep -aq "la CPU non ha NX" "$D/vecchia.txt" && si "senza NX il log lo dice" || no "senza NX: niente nel log"
fi
if [ $BIT = 64 ]; then
    # the live page tables: X = no execute, W = writable, U = the program's
    wx=$(tr -d '\r' < "$D/questa.tlb" | awk 'NF==3 && $3 !~ /U/ {n++; if ($3 ~ /W/ && $3 !~ /X/) {w++; print $1 > "/dev/stderr"}} END {print n+0, w+0}' 2> "$D/wx.txt")
    [ "${wx% *}" -gt 1000 ] && [ "${wx#* }" = 0 ] && si "kernel: ${wx% *} pagine, nessuna scrivibile ed eseguibile" ||
        no "kernel: pagine viste e scrivibili-eseguibili: $wx ($D/wx.txt)"
fi
grep -aq "NX CODICE" "$D/vecchia.txt" && si "la CPU senza protezioni parte e lavora" || no "la CPU vecchia non e' arrivata in fondo"
grep -aq "PANIC" "$D"/*.txt && no "PANIC in $D"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
