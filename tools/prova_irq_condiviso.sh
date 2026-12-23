#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_irq_condiviso.sh [32|64] [cd.iso] - the disk and the network card
# on the same interrupt line (voce 194, step 1)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# AHCI in PCI slot 4 and an e1000 in slot 8: same INTA, same line. The disk's
# interrupt is served in the kernel, the card's by a ring 3 driver that keeps
# the line masked meanwhile: 16 MB downloaded onto that disk, both at work, the
# sum must be right and neither may stop. One and two processors.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/irqcond-$BIT; CD="${2:-}"; PORTA=$((8630 + BIT))
rm -rf "$D"; mkdir -p "$D/web" /tmp/exos
if [ $BIT = 64 ]; then CD="${CD:-$PWD/dist/exos64.iso}"; CPU="-cpu qemu64"; RAM=512M; export EXOS_QEMU=qemu-system-x86_64
else CD="${CD:-$PWD/dist/exos.iso}"; CPU=""; RAM=256M; unset EXOS_QEMU; fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
head -c 16M /dev/urandom > "$D/web/dati.bin"; giusto=$(sha256sum "$D/web/dati.bin" | cut -d' ' -f1)
python3 -I -m http.server $PORTA --bind 127.0.0.1 --directory "$D/web" > "$D/http.log" 2>&1 & web=$!
trap 'kill $web 2> /dev/null' EXIT
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
for n in 1 2; do
    truncate -s 0 "$D/$n.img"; /usr/sbin/mke2fs -q -t ext2 -b 4096 "$D/$n.img" 64M || exit 1
    rm -f "/tmp/exos/serialic$n$BIT.txt"
    EXOS_ISTANZA=ic$n$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM \
    EXOS_QEMU_EXTRA="$KVM $CPU -smp $n -device ahci,id=s,addr=4 -drive file=$D/$n.img,format=raw,if=none,id=d -device ide-hd,drive=d,bus=s.0 -netdev user,id=r -device e1000,netdev=r,addr=8" \
    timeout 280 python3 tools/qemu_drive.py "key:alt-f1@25" "mount hd0 /disk@4" \
        "scarica http://10.0.2.2:$PORTA/dati.bin /disk/dati.bin@~120" "sync@4" \
        "sha256sum /disk/dati.bin@~30" "cat /proc/interrupts@1" "dmesg@3" "echo IC CODICE@1" \
        "umount /disk@3" > "$D/$n.log" 2>&1
    f="$D/$n.txt"; tr -d '\r' < "/tmp/exos/serialic$n$BIT.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$f"
    echo "== $n processori"; grep -a "DISCO: \|00:08\.0 .*IRQ\|scarica: \|^[3-9]: \|^1[0-5]: " "$f" | sort -u | cut -c1-120
    grep -aq "$giusto" "$f" && si "16 MB giusti" || no "sha256 ($f)"
    i=$(sed -n '/DISCO: AHCI.*IRQ/s/.*IRQ\([0-9]*\).*/\1/p' "$f" | head -1)
    grep -aq "00:08\.0 .*IRQ ${i:-x}\$" "$f" && si "la stessa linea, IRQ$i" || no "linee diverse: la prova non prova niente"
    grep -aq "IC CODICE" "$f" && ! grep -aq "\[FAULT\]\|PANIC\|senza risposta\|a vuoto" "$f" && si "nessun guasto" || no "guasti in $f"
    e2fsck -fn "$D/$n.img" > "$D/$n.fsck" 2>&1 && si "e2fsck pulito" || no "e2fsck ($D/$n.fsck)"
done
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
