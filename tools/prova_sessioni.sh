#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_sessioni.sh 32|64 - process groups and sessions (listabug L11)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/sessioniprova.c inside EX-OS: groups, kill(-group), setsid, the
# controlling terminal, Ctrl+C on a pty through EX-OS's own shell. Then the
# text console: a program in the foreground reads the keyboard through a
# script, one started with '&' does not. About a minute.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64" >&2; exit 2 ;; esac
D=/tmp/exos-prove/sessioni-$BIT; X=$EXOS_FUORI/cross_build/$(hostname | tr 'A-Z' 'a-z')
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
$GCC -O1 -w -static -Ilib/include -L"$D/lib" tools/prove/sessioniprova.c -o "$D/a/sp" || exit 1
printf '#!/bin/sh\n/disk/sp legge /disk/letto\n' > "$D/a/legge.sh"
/usr/sbin/mke2fs -q -t ext2 -b 1024 -d "$D/a" "$D/hd.img" 16M || exit 1
export EXOS_ISTANZA=ses$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
export EXOS_QEMU_EXTRA="-enable-kvm -nic none -smp 2 -drive file=$D/hd.img,format=raw,if=ide"
SER=/tmp/exos/serialses$BIT.txt; rm -f "$SER"
timeout 150 python3 tools/qemu_drive.py "key:alt-f1@~15" "mount hd0 /disk@~6" "/disk/sp sh@~60" "echo CODICE \$?@~2" \
    "sh /disk/legge.sh@1" "dalla tastiera@1" "cat /disk/letto@~3" "/disk/sp legge /disk/fondo &@2" "echo PROMPT VIVO@~2" "cat /disk/fondo@~3" \
    "umount /disk@~5" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' > "$D/seriale.txt"
esito=0
si() { if [ "$2" = 0 ]; then echo "  [OK] $1"; else echo "  [NO] $1"; esito=1; fi; }
echo "=== $BIT bit, $(grep -ao 'EX-OS 0\.[0-9]*' "$D/seriale.txt" | head -1), $(grep -ac '^SP OK' "$D/seriale.txt") controlli dentro ==="
grep -a '^SP NO' "$D/seriale.txt"
grep -aq '^SP FINE 0' "$D/seriale.txt" && grep -aq '^CODICE 0' "$D/seriale.txt"; si "gruppi, sessioni, terminale, sh sul pty" $?
grep -aq '^LETTO dalla tastiera' "$D/seriale.txt"; si "console: il programma di uno script legge la tastiera" $?
grep -aq '^PROMPT VIVO' "$D/seriale.txt" && grep -aq '^PRONTO' "$D/seriale.txt"; si "console: uno in fondo non la ruba alla shell" $?
! grep -aqE 'PANIC|FAULT' "$D/seriale.txt"; si "nessun panic" $?
[ $esito = 0 ] || echo "  (vedi $D/seriale.txt)"
exit $esito
