#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_discoirq.sh [32|64] [cd.iso] - who waits for the disk sleeps, and
# the disk's interrupt wakes them (voce 194, step 1); under two minutes
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Two machines at the same time, the disk on IDE and on AHCI, 2 ms for every
# request (tools/disco-lento.py: an SSD of some years ago): the reads must take
# about that and not a tick each, the data must be right, the interrupts
# must be counted in /proc/interrupts, no timeout in the log. With another CD
# as second argument the same numbers for another kernel.  EXOS_CPU=2: two
# processors (one is where the tick hurt most).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/discoirq-$BIT; CD="${2:-}"
rm -rf "$D"; mkdir -p "$D/albero" /tmp/exos
if [ $BIT = 64 ]; then
    CD="${CD:-$PWD/dist/exos64.iso}"; CPU="-cpu qemu64"; RAM=512M; export EXOS_QEMU=qemu-system-x86_64
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc"
else
    CD="${CD:-$PWD/dist/exos.iso}"; CPU=""; RAM=256M; unset EXOS_QEMU
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
"$GCC" -O2 -static tools/prove/discoattesa.c -o "$D/albero/da" || exit 1
python3 -c "
import struct,sys
with open(sys.argv[1],'wb') as f:
    for i in range(12288): f.write(struct.pack('<I',i)+bytes([i*7&255])*4092)" "$D/albero/dati"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
gira() {    # name, device options
    /usr/sbin/mke2fs -q -t ext2 -b 4096 -L di -d "$D/albero" "$D/$1.img" 64M || return
    rm -f "/tmp/exos/serialdi$1$BIT.txt"
    python3 tools/disco-lento.py "$D/$1.img" "$D/$1.sock" ${EXOS_MS:-2} & lento=$!
    while [ ! -S "$D/$1.sock" ] && kill -0 $lento 2> /dev/null; do sleep 0.1; done
    EXOS_ISTANZA=di$1$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM \
    EXOS_QEMU_EXTRA="$KVM $CPU -smp ${EXOS_CPU:-1} -nic none -drive file=nbd+unix:///?socket=$D/$1.sock,format=raw,if=none,id=d $2" \
    timeout 170 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@1" \
        "/disk/da /disk/dati 400@~25" "/disk/da /disk/nuovo 60 fsync@~25" "/disk/da /disk/dati 300 carico 1 400@~30" "/disk/da /disk/dati 300 carico 2 700@~30" "cat /proc/interrupts@1" \
        "echo DI CODICE@1" "umount /disk@3" > "$D/$1.log" 2>&1
    kill $lento 2> /dev/null
    tr -d '\r' < "/tmp/exos/serialdi$1$BIT.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$D/$1.txt"
}
gira ide "-device ide-hd,drive=d,bus=ide.0" &
gira ahci "-device ahci,id=s -device ide-hd,drive=d,bus=s.0" &
wait
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
for c in ide ahci; do
    f="$D/$c.txt"; echo "== $c"
    grep -a "^ATTESA\|DISCO: \|EX-OS 0\.\|^1[0-5]: \|^[3-9]: " "$f" | cut -c1-110
    l=$(sed -n 's/^ATTESA lettura [0-9]* \([0-9]*\) .*/\1/p' "$f")
    [ -n "$l" ] && [ "$l" -lt $((${EXOS_MS:-2} * 1000 + 2500)) ] && si "$c: $l us a lettura (il disco ne vuole ${EXOS_MS:-2}000)" || no "$c: lettura ${l:-non finita} us"
    grep -aq "^ATTESA fsync" "$f" && si "$c: fsync" || no "$c: fsync"
    [ "$(grep -ac "^ATTESA calcolo" "$f")" = 2 ] && si "$c: letture mentre altri calcolano" || no "$c: carico"
    i=$(sed -n '/DISCO: .*IRQ/s/.*IRQ\([0-9]*\).*/\1/p' "$f" | head -1)
    n=$(sed -n "s/^${i:-x}: \([0-9]*\).*/\1/p" "$f" | tail -1)
    [ "${n:-0}" -ge 200 ] && si "$c: $n interrupt sull'IRQ$i" || no "$c: interrupt ${n:-0} (IRQ${i:-?})"
    grep -aq "DI CODICE" "$f" && ! grep -aq "\[FAULT\]\|PANIC\|timeout\|senza risposta\|DMA fermo\|a vuoto" "$f" \
        && si "$c: nessun guasto nel log" || no "$c: guasti in $f"
done
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
