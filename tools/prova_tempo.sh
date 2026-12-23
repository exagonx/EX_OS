#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_tempo.sh 32|64 - the fine timer (voce 179 J, listabug K8)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/tempoprova.c inside EX-OS on three machines: one processor, four,
# and one with no APIC, where every wait must fall back on the 10 ms beat.
# The three at once: the medians are judged, not the worst. About 40 seconds.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64" >&2; exit 2 ;; esac
D=/tmp/exos-prove/tempo-$BIT; X=$EXOS_FUORI/cross_build/$(hostname | tr 'A-Z' 'a-z')
rm -rf "$D"; mkdir -p "$D/a" "$D/lib" /tmp/exos
if [ $BIT = 64 ]; then
    ISO=${EXOS_ISO:-$PWD/dist/exos64.iso}; GCC=$X/exos-cross64/bin/x86_64-exos-gcc; M="-m64"
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=1024M
else
    ISO=${EXOS_ISO:-$PWD/dist/exos.iso}; GCC=$X/exos-cross/bin/i386-exos-gcc; M="-m32 -march=pentium-mmx"; export EXOS_RAM=256M
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
gcc $M -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 \
    -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI -w -Ilib/include -c lib/libc.c -o "$D/lib/libc.o" &&
ar rcs "$D/lib/libc.a" "$D/lib/libc.o" &&
$GCC -O1 -w -static -Ilib/include -L"$D/lib" tools/prove/tempoprova.c -o "$D/a/tp" || exit 1
/usr/sbin/mke2fs -q -t ext2 -b 1024 -d "$D/a" "$D/hd.img" 16M || exit 1
esito=0
si() { if [ "$2" = 0 ]; then echo "  [OK] $1"; else echo "  [NO] $1"; esito=1; fi; }
export EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
giro() {    # name, qemu options, argument of tempoprova, what dmesg must say
    export EXOS_ISTANZA=tmp$BIT$1 EXOS_QEMU_EXTRA="-enable-kvm -nic none $2 -drive file=$D/hd.img,format=raw,if=ide,snapshot=on"
    SER=/tmp/exos/serial$EXOS_ISTANZA.txt; rm -f "$SER"
    timeout 120 python3 tools/qemu_drive.py "key:alt-f1@~15" "mount hd0 /disk@~6" "/disk/tp $3@~60" "echo CODICE \$?@~2" \
        "cat /proc/interrupts@~2" "umount /disk@~5" > "$D/qemu-$1.log" 2>&1
    tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' > "$D/$1.txt"
    echo "=== $BIT bit, $1: $(grep -ac '^TP OK' "$D/$1.txt") controlli dentro ==="
    grep -a '^TP .*chiesti\|^TP NO\|TEMPO:\|^fine:' "$D/$1.txt"
    grep -aq '^TP FINE 0' "$D/$1.txt" && grep -aq '^CODICE 0' "$D/$1.txt"; si "$1: ogni attesa mai in anticipo, e in orario" $?
    grep -aq "TEMPO: .*$4" "$D/$1.txt"; si "$1: il kernel dice «$4»" $?
    ! grep -aqE 'PANIC|FAULT' "$D/$1.txt"; si "$1: nessun panic" $?
}
( giro uno     "-smp 1"                "" "al microsecondo"; exit $esito ) > "$D/uno.esito" & a=$!
( giro quattro "-smp 4"                "" "al microsecondo"; exit $esito ) > "$D/quattro.esito" & b=$!
( giro battito "-smp 1 -cpu host,-apic" battito "niente APIC"; exit $esito ) > "$D/battito.esito" & c=$!
for p in $a $b $c; do wait $p || esito=1; done
cat "$D/uno.esito" "$D/quattro.esito" "$D/battito.esito"
[ $esito = 0 ] || echo "  (vedi $D)"
exit $esito
