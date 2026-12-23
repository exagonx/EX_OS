#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_listabug.sh 32|64 - the grave ones of listabug.txt (kernel 0.407)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     EXOS_ISO=other.iso   another CD
#
#   K1  sigreturn to an address that is not the program's (ripprova.c)
#   K2  ext2 and ext4 with directories of an impossible size: they are refused
#       with a line in the log, the others still read and write, in no time
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64" >&2; exit 2 ;; esac
D=/tmp/exos-prove/listabug-$BIT; S=/usr/sbin; X=$EXOS_FUORI/cross_build/nasi5deb
rm -rf "$D"; mkdir -p "$D/a/grande" "$D/a/storta" "$D/a/sana" /tmp/exos
if [ $BIT = 64 ]; then
    ISO=${EXOS_ISO:-$PWD/dist/exos64.iso}; GCC=$X/exos-cross64/bin/x86_64-exos-gcc
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=1024M
else
    ISO=${EXOS_ISO:-$PWD/dist/exos.iso}; GCC=$X/exos-cross/bin/i386-exos-gcc; export EXOS_RAM=256M
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
$GCC -O1 tools/prove/ripprova.c -o "$D/a/ripprova" || exit 1
echo "ciao dalla sana" > "$D/a/sana/f.txt"; echo x > "$D/a/grande/x"; echo x > "$D/a/storta/x"
for t in ext2 ext4; do
    $S/mke2fs -q -t $t -b 1024 -O ^metadata_csum -d "$D/a" "$D/$t.img" 8M || exit 1
    printf 'sif /grande size 0xFFFFFFFF\nsif /storta size 0x1001\n' | $S/debugfs -w -f - "$D/$t.img" > "$D/debugfs-$t.txt" 2>&1
    $S/debugfs -R 'stat /grande' "$D/$t.img" 2>/dev/null | grep -q 'Size: 4294967295' || { echo "$t: directory non rovinata" >&2; exit 1; }
done
export EXOS_ISTANZA=lb$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
export EXOS_QEMU_EXTRA="-enable-kvm -nic none -smp 2 -drive file=$D/ext2.img,format=raw,if=ide,index=0 -drive file=$D/ext4.img,format=raw,if=ide,index=1"
SER=/tmp/exos/seriallb$BIT.txt; rm -f "$SER"
timeout 200 python3 tools/qemu_drive.py "key:alt-f1@~15" "mount hd0 /disk@~8" "mount hd1 /a@~8" \
    "ls /disk/grande@~8" "ls /disk/grande/manca@~8" "ls /disk/storta@~8" "ls /a/grande@~8" "ls /a/storta@~8" \
    "echo nuovo > /disk/grande/n@~8" "echo nuovo > /a/grande/n@~8" "rmdir /a/grande@~8" \
    "ls /disk@~5" "cat /disk/sana/f.txt@~5" "cat /a/sana/f.txt@~5" "echo scritto > /disk/sana/g.txt@~5" \
    "echo scritto > /a/sana/g.txt@~5" "cat /disk/sana/g.txt /a/sana/g.txt@~5" \
    "/disk/ripprova@~30" "echo RIP CODICE \$?@~3" "umount /a@~8" "umount /disk@~8" "dmesg@~8" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' > "$D/seriale.txt"
esito=0
si() { if [ "$2" = 0 ]; then echo "  [OK] $1"; else echo "  [NO] $1"; esito=1; fi; }
c() { [ "$(grep -acE -e "$2" "$D/seriale.txt")" -ge "${3:-1}" ]; si "$1" $?; }
echo "=== $BIT bit, $(grep -ao 'EX-OS 0\.[0-9]*' "$D/seriale.txt" | head -1) ==="
c "K2: la directory da 4 GB rifiutata, e lo dice"  "says 4294967295 bytes: damaged" 2
c "K2: quella non multipla del blocco"             "says 4097 bytes: damaged" 2
c "K2: le altre si leggono, ext2 e ext4"           "^ciao dalla sana" 2
c "K2: e si scrivono"                              "^scritto$" 2
c "K1: RIP e pila fuori dal programma: muore lui"  "^RIP FINE TUTTO"
c "K1: il programma esce con 0"                    "^RIP CODICE 0"
! grep -aqE 'PANIC|FAULT.*kernel' "$D/seriale.txt"; si "nessun panic" $?
for t in ext2 ext4; do
    [ "$($S/debugfs -R 'cat /sana/g.txt' "$D/$t.img" 2>/dev/null)" = scritto ]; si "$t: il file scritto c'e'" $?
done
[ $esito = 0 ] || echo "  (vedi $D/seriale.txt)"
exit $esito
