#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_utmp.sh [32|64] - who is logged in, from the live system (D47)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# An installed ext4 disk made from the build tree (as prova_login_riavvio.sh:
# the new kernel, login), the first login makes the user prova; then
# tools/prove/utmpprova.c (getutxent: BOOT_TIME, the console session on
# tty1 by kernel 0.388's tty_nr, getutxline, pututxline EPERM), built
# against today's libc.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/utmp-$BIT
rm -rf "$D"; mkdir -p "$D/lib"
IMG="$D/hd.img"
SBIN=/usr/sbin
P1_SETT=524288
if [ $BIT = 64 ]; then
    ISO=dist/exos64.iso; GCC=$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc
    KERNEL=${EXOS_FUORI}/build-64/kernel-intero.bin; STAGE2=${EXOS_FUORI}/build-64/avvio/stage2-cd.bin
    RD=${EXOS_FUORI}/build-64/rdboot.img; RDZ=${EXOS_FUORI}/build-64/rdboot.lz4
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=512M; EXTRA="-cpu qemu64"
    CF="-m64 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
else
    ISO=dist/exos.iso; GCC=$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc
    KERNEL=${EXOS_FUORI}/build/kernel.bin; STAGE2=${EXOS_FUORI}/build/stage2.bin; RD=${EXOS_FUORI}/build/rdboot.img; RDZ=${EXOS_FUORI}/build/rdboot.lz4
    unset EXOS_QEMU; export EXOS_RAM=128M; EXTRA=""
    CF="-m32 -march=pentium-mmx -mtune=pentium-mmx -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
fi
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"
for f in "$ISO" "$KERNEL" "$STAGE2" "$RD" "$RDZ" "$GCC"; do [ -f "$f" ] || { echo "manca $f" >&2; exit 1; }; done

T="$D/albero"
mkdir -p "$T/boot" "$T/da"
gcc $CF -w -Ilib/include -c lib/libc.c -o "$D/lib/libc.o" && ar rcs "$D/lib/libc.a" "$D/lib/libc.o" || exit 1
$GCC -O2 -static -Ilib/include -L"$D/lib" tools/prove/utmpprova.c -o "$T/utmpprova" || exit 1
$GCC -O2 tools/prove/avvioprova.c -o "$T/avvioprova" || exit 1
cp "$STAGE2" "$T/da/stage2.bin"
cp "$KERNEL" "$T/da/kernel.bin"
cp "$RDZ"    "$T/da/rdboot.lz4"
cp boot/kernel.cfg "$T/boot/kernel.cfg"
[ -f boot/avvio.sh ] && cp boot/avvio.sh "$T/boot/avvio.sh"
for d in bin lib dev; do $SBIN/debugfs -R "rdump /rdboot/$d $T" "$RD" > /dev/null 2>&1; done

P="$D/p1.img"
fakeroot sh -c "chown -R 0:0 '$T'; chmod 755 '$T'/bin/* '$T'/avvioprova '$T'/utmpprova;
    $SBIN/mke2fs -q -F -t ext4 -b 1024 -m 0 -L sistema -d '$T' '$P' $((P1_SETT / 2))" \
    > "$D/mke2fs.log" 2>&1 || { cat "$D/mke2fs.log"; exit 1; }
qemu-img create -f raw "$IMG" 260M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=%d, type=83, bootable\n' $P1_SETT \
    | $SBIN/sfdisk "$IMG" > /dev/null 2>&1
dd if="$P" of="$IMG" bs=512 seek=2048 conv=notrunc status=none

EXOS_ISTANZA=ut0$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" \
    EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 600 python3 tools/qemu_drive.py "mount hd0p1 /a@5" \
    "cp /a/da/stage2.bin /a/boot/stage2.bin@3" "cp /a/da/kernel.bin /a/boot/kernel.bin@4" \
    "cp /a/da/rdboot.lz4 /a/boot/rdboot.lz4@4" "/a/avvioprova /a@10" \
    "umount /a@3" > "$D/qemu0.log" 2>&1
grep -aq "^AVVIO installa 0" "$D/qemu0.log" || { echo "  [NO] l'installazione dell'avvio ($D/qemu0.log)"; exit 1; }

EXOS_MARCA="nome utente:" EXOS_ISTANZA=ut$BIT EXOS_NO_FLOPPY=1 \
    EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 300 python3 tools/qemu_drive.py \
    "prova@2" "sale12345@2" "sale12345@4" "prova@2" "sale12345@8" \
    "/utmpprova@6" "echo UT CODICE \$?@2" > "$D/qemu.log" 2>&1
tr -d '\000\r' < "/tmp/exos/serialut$BIT.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^UT " "$D/seriale.txt" "$D/qemu.log" | cut -d: -f2- | sort -u | cut -c1-120
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
cat "$D/seriale.txt" "$D/qemu.log" > "$D/tutto.txt"
grep -aq "^UT FINE TUTTO" "$D/tutto.txt" && grep -aq "^UT CODICE 0" "$D/tutto.txt" \
    && si "getutxent: $(grep -ac '^UT BENE' "$D/tutto.txt") controlli" || no "getutxent: $(grep -a '^UT MALE' "$D/tutto.txt" | head -3 | tr '\n' ' ')"
grep -aq "^UT VOCE 7 [0-9]* tty1 prova " "$D/tutto.txt" && si "la sessione di prova su tty1" || no "nessuna sessione 'prova' su tty1"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
