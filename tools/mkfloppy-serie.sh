#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/mkfloppy-serie.sh - the 32-bit boot disk as a set of 1,44 MB floppies
# (D46, 10 December 2026)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/mkfloppy-serie.sh [PREFIX]      dist/floppy-1.img, floppy-2.img...
#
# The user: the boot disk "deve diventare da 2.88MB se parte da USB, CDROM,
# HDD mentre viene ridistribuito in 3 Floppy da 1.44". dist/floppy.img is the
# 2,88 one (tools/mkfloppy.sh FLOPPY_KB=2880); real drives read 1,44 disks,
# and kernel + base system no longer fit one.
#
#   disk 1      boot sector, LOADER.BIN, KERNEL.BIN, the first piece of
#               RDBOOT.LZ4
#   disks 2..   the next pieces, each called RDBOOT.LZ4
#   last disk   the last piece, /boot/KERNEL.CFG, KERNEL.TXT, LOGO.EXL, /USB:
#               the kernel reads them from the disk that is in the drive
#   every disk  an empty SERIE.kn (disk k of n) with one date and time for
#               the whole build: Stage 2 (bootloader/stage2/loader.asm,
#               serie_cambia) asks for the next disk and refuses another
#               build's
#
# As many disks as the files need (the pieces are as big as each disk
# allows); the kernel compressed would save one (domande D46's 1).
# =============================================================================
set -e
cd "$(dirname "$0")/.."
PRE="${1:-dist/floppy}"
B=${EXOS_FUORI}/build
STAGE1="${SERIE_STAGE1:-$B/stage1.bin}"
STAGE2="${SERIE_STAGE2:-$B/stage2.bin}"
KERNEL="$B/kernel.bin"
RDBOOT="$B/rdboot.lz4"
LOGO="${SERIE_LOGO:-$B/logo.exl}"
for f in "$STAGE1" "$STAGE2" "$KERNEL" "$RDBOOT" boot/kernel.cfg; do
    [ -f "$f" ] || { echo "[ERRORE] manca $f: prima make" >&2; exit 1; }
done
T=$(mktemp -d "${TMPDIR:-/tmp}/mkfloppy-serie.XXXXXX")
trap 'rm -rf "$T"' EXIT

# kernel.cfg with the paths of /rdboot, as tools/mkfloppy.sh writes it
sed -e 's|^\([A-Za-z_]* *= *\)/bin/|\1/rdboot/bin/|' \
    -e 's|^\([A-Za-z_]* *= *\)/dev/|\1/rdboot/dev/|' \
    -e 's|^\(PATH *= *\)|\1/rdboot/bin:/rdboot/dev:|' boot/kernel.cfg > "$T/kernel.cfg"
grep -q '^shell *= */rdboot/bin/sh' "$T/kernel.cfg" || { echo "[ERRORE] kernel.cfg: la shell non punta a /rdboot/bin/sh" >&2; exit 1; }
: > "$T/serie"
touch -d "@$(date +%s)" "$T/serie"      # one stamp for the whole set

libero() { mdir -i "$1" :: 2>/dev/null | grep -i 'bytes free' | tr -dc '0-9'; }
spazio() { echo $(( ($(stat -c%s "$1") + 511) / 512 * 512 )); }   # clusters of 512

nuovo() {   # a formatted 1,44 disk with the boot sector
    dd if=/dev/zero of="$1" bs=512 count=2880 status=none
    mformat -f 1440 -v "EXOS-$2" -i "$1" ::
    dd if="$STAGE1" of="$1" bs=512 count=1 conv=notrunc status=none
}

ULTIMI=$(spazio "$T/kernel.cfg")
[ -f boot/kernel.txt ] && ULTIMI=$((ULTIMI + $(spazio boot/kernel.txt)))
[ -f "$LOGO" ] && ULTIMI=$((ULTIMI + $(spazio "$LOGO")))
ULTIMI=$((ULTIMI + 1024))               # /boot and /USB: a cluster each

TOT=$(stat -c%s "$RDBOOT")
resto=$TOT; da=0; k=1
rm -f "$PRE"-[0-9].img
while :; do
    img="$PRE-$k.img"
    nuovo "$img" "$k"
    if [ $k = 1 ]; then
        mcopy -i "$img" "$STAGE2" ::/LOADER.BIN
        mcopy -i "$img" "$KERNEL" ::/KERNEL.BIN
    fi
    c=$(( $(libero "$img") / 512 * 512 ))
    if [ $((resto + ULTIMI)) -le "$c" ]; then pezzo=$resto; ultimo=1
    else   # not the last: as much as fits, but some always left for the next
        pezzo=$(( (c - 512) / 512 * 512 )); ultimo=0
        [ "$pezzo" -lt "$resto" ] || pezzo=$(( (resto - 1) / 512 * 512 ))
    fi
    [ "$pezzo" -gt 0 ] || { echo "[ERRORE] il dischetto $k non ha posto per RDBOOT.LZ4" >&2; exit 1; }
    dd if="$RDBOOT" of="$T/pezzo" bs=512 skip=$((da / 512)) count=$(( (pezzo + 511) / 512 )) status=none
    truncate -s "$pezzo" "$T/pezzo"
    mcopy -i "$img" "$T/pezzo" ::/RDBOOT.LZ4
    da=$((da + pezzo)); resto=$((resto - pezzo))
    if [ $ultimo = 1 ]; then
        mmd -i "$img" ::/boot ::/USB
        mcopy -i "$img" "$T/kernel.cfg" ::/boot/KERNEL.CFG
        [ -f boot/kernel.txt ] && mcopy -i "$img" boot/kernel.txt ::/boot/KERNEL.TXT
        [ -f "$LOGO" ] && mcopy -i "$img" "$LOGO" ::/boot/LOGO.EXL
        break
    fi
    k=$((k + 1))
    [ $k -le 9 ] || { echo "[ERRORE] piu' di 9 dischetti: SERIE.kn ha una cifra" >&2; exit 1; }
done
N=$k
for k in $(seq 1 $N); do mcopy -m -i "$PRE-$k.img" "$T/serie" "::/SERIE.$k$N"; done

# the check: the pieces glued back are RDBOOT.LZ4, byte for byte
for k in $(seq 1 $N); do mcopy -n -i "$PRE-$k.img" ::/RDBOOT.LZ4 "$T/r$k"; done
for k in $(seq 1 $N); do cat "$T/r$k"; done | cmp -s - "$RDBOOT" ||
    { echo "[ERRORE] i pezzi di RDBOOT.LZ4 non ridanno il file" >&2; exit 1; }
for k in $(seq 1 $N); do
    echo "     dischetto $k di $N: $PRE-$k.img, RDBOOT.LZ4 $(stat -c%s "$T/r$k") byte, liberi $(libero "$PRE-$k.img") byte"
done
echo "[OK] $N dischetti da 1,44 MB (RDBOOT.LZ4 $TOT byte in $N pezzi)"
