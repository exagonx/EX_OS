#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_chown.sh [32|64] - chown utente:gruppo (chmod 0.002)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# On the .253 "chown graziano:graziano" answered "utente sconosciuto". An
# installed ext4 disk made from the build tree (as prova_utmp.sh) whose
# kernel.cfg has no login line: the console is root's shell on the disk.
# /boot/utenti holds mario 1000:1000 and staff 1001:1001, /f holds six
# files; the new chown (the build's, copied as /chown: it looks at argv[0])
# runs
#     mario a  |  mario:staff b  |  mario: c  |  :staff d  |  1002:1003 e
#     nessuno f (refused)  |  mario:nessuno f (refused)
# then debugfs reads every owner from the image; e2fsck clean.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/chown-$BIT
rm -rf "$D"; mkdir -p "$D"
IMG="$D/hd.img"; P1_SETT=524288; SBIN=/usr/sbin
if [ $BIT = 64 ]; then
    ISO=dist/exos64.iso; GCC=$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc
    KERNEL=$EXOS_FUORI/build-64/kernel-intero.bin; STAGE2=$EXOS_FUORI/build-64/avvio/stage2-cd.bin
    RD=$EXOS_FUORI/build-64/rdboot.img; RDZ=$EXOS_FUORI/build-64/rdboot.lz4; BIN=$EXOS_FUORI/build-64/bin/chmod
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=512M; EXTRA="-cpu qemu64"
else
    ISO=dist/exos.iso; GCC=$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc
    KERNEL=$EXOS_FUORI/build/kernel.bin; STAGE2=$EXOS_FUORI/build/stage2.bin
    RD=$EXOS_FUORI/build/rdboot.img; RDZ=$EXOS_FUORI/build/rdboot.lz4; BIN=$EXOS_FUORI/build/bin/chmod
    unset EXOS_QEMU; export EXOS_RAM=128M; EXTRA=""
fi
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"
for f in "$ISO" "$KERNEL" "$STAGE2" "$RD" "$RDZ" "$GCC" "$BIN"; do [ -f "$f" ] || { echo "manca $f" >&2; exit 1; }; done

T="$D/albero"
mkdir -p "$T/boot" "$T/da" "$T/f"
$GCC -O2 tools/prove/avvioprova.c -o "$T/avvioprova" || exit 1
cp "$STAGE2" "$T/da/stage2.bin"; cp "$KERNEL" "$T/da/kernel.bin"; cp "$RDZ" "$T/da/rdboot.lz4"
grep -v "^login *=" boot/kernel.cfg > "$T/boot/kernel.cfg"
printf 'root:0:0\nmario:1000:1000\nstaff:1001:1001\n' > "$T/boot/utenti"
for n in a b c d e f; do echo "$n" > "$T/f/$n"; done
cp "$BIN" "$T/chown"
for d in bin lib dev; do $SBIN/debugfs -R "rdump /rdboot/$d $T" "$RD" > /dev/null 2>&1; done
cp "$BIN" "$T/chown"
P="$D/p1.img"
fakeroot sh -c "chown -R 0:0 '$T'; chmod 755 '$T'/bin/* '$T'/avvioprova '$T'/chown;
    $SBIN/mke2fs -q -F -t ext4 -b 1024 -m 0 -L sistema -d '$T' '$P' $((P1_SETT / 2))" \
    > "$D/mke2fs.log" 2>&1 || { cat "$D/mke2fs.log"; exit 1; }
qemu-img create -f raw "$IMG" 260M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=%d, type=83, bootable\n' $P1_SETT \
    | $SBIN/sfdisk "$IMG" > /dev/null 2>&1
dd if="$P" of="$IMG" bs=512 seek=2048 conv=notrunc status=none

EXOS_ISTANZA=chz$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" \
    EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 600 python3 tools/qemu_drive.py "mount hd0p1 /a@5" \
    "cp /a/da/stage2.bin /a/boot/stage2.bin@3" "cp /a/da/kernel.bin /a/boot/kernel.bin@4" \
    "cp /a/da/rdboot.lz4 /a/boot/rdboot.lz4@4" "/a/avvioprova /a@10" \
    "umount /a@3" > "$D/qemu0.log" 2>&1
grep -aq "^AVVIO installa 0" "$D/qemu0.log" || { echo "  [NO] l'installazione dell'avvio ($D/qemu0.log)"; exit 1; }

EXOS_ISTANZA=chown$BIT EXOS_NO_FLOPPY=1 \
    EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 300 python3 tools/qemu_drive.py "cat /boot/utenti@3" \
    "/chown mario /f/a; echo CH a \$?@2" \
    "/chown mario:staff /f/b; echo CH b \$?@2" \
    "/chown mario: /f/c; echo CH c \$?@2" \
    "/chown :staff /f/d; echo CH d \$?@2" \
    "/chown 1002:1003 /f/e; echo CH e \$?@2" \
    "/chown nessuno /f/f; echo CH f1 \$?@2" \
    "/chown mario:nessuno /f/f; echo CH f2 \$?@2" "sync@3" > "$D/qemu.log" 2>&1
tr -d '\000\r' < "/tmp/exos/serialchown$BIT.txt" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
cat "$D/seriale.txt" "$D/qemu.log" > "$D/tutto.txt"
dd if="$IMG" of="$P" bs=512 skip=2048 count=$P1_SETT status=none

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
proprio() { /usr/sbin/debugfs -R "stat /f/$1" "$P" 2>/dev/null | sed -n 's/.*User: *\([0-9]*\) *Group: *\([0-9]*\).*/\1:\2/p'; }
echo "=== chown ($BIT bit) ==="
for c in "a 1000:0 mario" "b 1000:1001 mario:staff" "c 1000:1000 mario:" "d 0:1001 :staff" "e 1002:1003 1002:1003"; do
    set -- $c
    p=$(proprio "$1")
    [ "$p" = "$2" ] && grep -aq "^CH $1 0" "$D/tutto.txt" && si "chown $3 -> $p" || no "chown $3: $p (atteso $2)"
done
p=$(proprio f)
grep -aq "utente sconosciuto: nessuno" "$D/tutto.txt" && grep -aq "^CH f1 1" "$D/tutto.txt" \
    && si "utente sconosciuto rifiutato" || no "utente sconosciuto"
grep -aq "gruppo sconosciuto: nessuno" "$D/tutto.txt" && grep -aq "^CH f2 1" "$D/tutto.txt" && [ "$p" = "0:0" ] \
    && si "gruppo sconosciuto rifiutato, il file resta 0:0" || no "gruppo sconosciuto ($p)"
/usr/sbin/e2fsck -fn "$P" > "$D/e2fsck.txt" 2>&1 && si "e2fsck pulito" || no "e2fsck ($D/e2fsck.txt)"
grep -aq "FAULT" "$D/tutto.txt" && no "un [FAULT]" || si "nessun [FAULT]"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
