#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_sqlite_due.sh [32|64] [N] - two processes on one SQLite WAL
# database (D20a, kernel 0.388): tools/prove/sqlitedue.c built with the
# SQLite of Firefox's tree and the libc of the nasi5deb toolchain (reinstall
# it after a libc change), on an ext2 test disk; then from outside the
# database is read back with the host's sqlite3 (if there is one) and
# e2fsck -fn must find the disk clean.
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
N="${2:-200}"
D=/tmp/exos-prove/sqlitedue-$BIT
rm -rf "$D"; mkdir -p "$D/albero" /tmp/exos
X=$EXOS_FUORI/cross_build/nasi5deb
SQ=firefox-main/third_party/sqlite3/src
if [ $BIT = 64 ]; then
    GCC=$X/exos-cross64/bin/x86_64-exos-gcc; CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    GCC=$X/exos-cross/bin/i386-exos-gcc; CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
"$GCC" -O1 -w -I$SQ -DSQLITE_THREADSAFE=1 -DSQLITE_DEFAULT_PAGE_SIZE=32768 \
    -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED -DSQLITE_TEMP_STORE=2 -DHAVE_USLEEP=1 \
    tools/prove/sqlitedue.c $SQ/sqlite3.c -lpthread -o "$D/albero/sqlitedue" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L sd -d "$D/albero" "$IMG" 64M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=sd$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none"
SER=/tmp/exos/serialsd$BIT.txt; rm -f "$SER"
timeout 900 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@2" \
    "/disk/sqlitedue /disk $N@~600" "echo SD CODICE \$?@2" "sync@2" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^SD \|EX-OS 0\.\|FAULT\|PANIC" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^SD FINE TUTTO" "$D/seriale.txt" && grep -aq "^SD CODICE 0" "$D/seriale.txt" \
    && si "dentro EX-OS: tutti i controlli" || no "dentro EX-OS: $(grep -a '^SD MALE' "$D/seriale.txt" | head -3 | tr '\n' ' ')"
/sbin/debugfs -R "dump /due.sqlite $D/due.sqlite" "$IMG" > /dev/null 2>&1
if command -v sqlite3 > /dev/null && [ -f "$D/due.sqlite" ]; then
    r=$(sqlite3 "$D/due.sqlite" "PRAGMA integrity_check; SELECT count(*) FROM t;" 2>&1 | tr '\n' ' ')
    [ "$r" = "ok $((2*N)) " ] && si "dal disco, sqlite3 dell'host: $r" || no "dal disco: $r"
fi
e=$(/sbin/e2fsck -fn "$IMG" 2>&1); [ $? = 0 ] && si "e2fsck -fn: pulito" || no "e2fsck: $(echo "$e" | tail -3 | tr '\n' ' ')"
grep -aq "FAULT\|PANIC" "$D/seriale.txt" && no "FAULT o PANIC in $D/seriale.txt"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
