#!/bin/bash
# =============================================================================
# tools/prova_avvii_smp.sh [32|64] [cd.iso] [boots] [processors] - boots over
# and over with many processors (kernel 0.406)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The extra processors enter their idle loop while the kernel is still
# starting: a mistake there kills some boots and not others, and one boot with
# two processors sees nothing (23 December 2026: 6 out of 8 dead with four, all
# alive with two). 10 boots by default, with 4 processors and with 8.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then CD="${2:-$PWD/dist/exos64.iso}"; Q="qemu-system-x86_64 -m 256M"; else CD="${2:-$PWD/dist/exos.iso}"; Q="qemu-system-i386 -m 64M"; fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
VOLTE=${3:-10}; D=/tmp/exos-prove/avviismp-$BIT; rm -rf "$D"; mkdir -p "$D"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
# the prompt or the desktop: with many processors the prompt may come out with
# another program's line in the middle of it
VIVO="ex-os.*>\|pm: scrivania attiva"
male=0
for n in ${4:-4 8}; do
    bene=0
    for i in $(seq "$VOLTE"); do
        s="$D/$n-$i.txt"; : > "$s"
        $Q $KVM -smp "$n" -boot d -nic none -display none -serial "file:$s" -no-reboot -cdrom "$CD" > /dev/null 2>&1 & p=$!
        for _ in $(seq 80); do      # the shell or a panic, 40 s at most
            grep -aq "$VIVO\|PANIC\|PAGE FAULT" "$s" && break
            sleep 0.5
        done
        sleep 1; kill $p 2> /dev/null; wait $p 2> /dev/null
        if grep -aq "$VIVO" "$s" && ! grep -aq "PANIC\|PAGE FAULT\|\[FAULT\]" "$s"; then bene=$((bene+1)); rm -f "$s"
        else echo "  [NO] $n processori, avvio $i: $s"; male=1; fi
    done
    echo "  $n processori: $bene avvii su $VOLTE"
done
[ $male = 0 ] && echo "=== A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $male
