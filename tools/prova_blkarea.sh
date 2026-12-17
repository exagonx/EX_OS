#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/prova_blkarea.sh [32|64] - a disk served by a process, with the
# kernel's area and the old way (kernel 0.393, ramdisk.drv 0.004, voce 181
# step 2)
#
# From the CD, three boots, each with ramdisk.drv serving ram0 (48 MB):
#   1. with the AREA (BLKR3_AREA): mkfs -t ext2, a 16 MB file written and read
#      back in 64 KB pieces by tools/prove/discovel.c (every byte checked),
#      unmounted and mounted again in between so the reads reach the driver;
#      the serial must say the area was made;
#   2. the same with -vecchio (the driver's own 4 KB buffer): the speed to
#      compare, and the old way still right;
#   3. with the area and -v, a 1 MB file: how many sectors the requests
#      really carry (the area is pointless if nobody asks for more than 8);
#      then ramdisk.drv -vita ends the driver under the mount: the kernel
#      drops its pages of the area, no panic.
# =============================================================================
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D="/tmp/exos-prove/blkarea-$BIT"
rm -rf "$D"; mkdir -p "$D"
IMG="$D/hd.img"
SBIN=/usr/sbin
X=${EXOS_FUORI}/cross_build/nasi5deb
P1_SETT=65536

if [ $BIT = 64 ]; then
    ISO=dist/exos64.iso; GCC=$X/exos-cross64/bin/x86_64-exos-gcc
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=512M EXTRA="-cpu qemu64"
else
    ISO=dist/exos.iso; GCC=$X/exos-cross/bin/i386-exos-gcc
    export EXOS_RAM=256M EXTRA=""
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
$GCC -O2 tools/prove/discovel.c -o "$D/discovel" || exit 1

qemu-img create -f raw "$IMG" 40M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=%d, type=83\n' $P1_SETT | $SBIN/sfdisk "$IMG" > /dev/null 2>&1
mkdir -p "$D/albero"
cp "$D/discovel" "$D/albero/discovel"
$SBIN/mke2fs -q -F -t ext2 -b 1024 -d "$D/albero" -E offset=$((2048 * 512)) "$IMG" $((P1_SETT / 2))

export EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
export EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide"
esito=0

giro() {     # name, ramdisk options, MB, extra steps...
    local nome=$1 opz=$2 mb=$3; shift 3
    local passi=("mount hd0p1 /a@5" "/dev/ramdisk.drv 49152 $opz &@3"
                 "mkfs -f -t ext2 ram0@20" "mount ram0 /r@3"
                 "/a/discovel /r/f.bin $mb 65536@~300"
                 "umount /r@3" "mount ram0 /r@3"
                 "/a/discovel -l /r/f.bin 65536@~300" "dmesg BLKR3@3" "$@")
    EXOS_ISTANZA=ba$nome$BIT timeout 1500 python3 tools/qemu_drive.py "${passi[@]}" > "$D/$nome.log" 2>&1
    cp "/tmp/exos/serialba$nome$BIT.txt" "$D/$nome.seriale" 2>/dev/null
}

giro area "" 16
giro vecchio "-vecchio" 16
giro conta "-v -vita 60" 1 "sleep 70@75" "ls /r@5"

echo "=== $BIT bit ==="
for g in area vecchio; do
    echo "  $g:"
    grep -a "^DISCOVEL" "$D/$g.log" | sed 's/^/    /'
    if grep -aq "DISCOVEL ERRORI" "$D/$g.log"; then echo "  [NO] $g: byte riletti diversi"; esito=1
    elif [ "$(grep -ac '^DISCOVEL' "$D/$g.log")" -lt 3 ]; then echo "  [NO] $g: mancano misure"; esito=1
    else echo "  [OK] $g: scritto e riletto, ogni byte giusto"; fi
done
# ram0's driver only: the CD's /tmp is a ramdisk.drv too (tmp0), with its area
area_di() { local pid; pid=$(grep -ao "'ram0' offerto dal PID [0-9]*" "$1" | tail -1 | awk '{print $NF}')
            [ -n "$pid" ] && grep -aq "BLKR3: PID $pid, disco [0-9]*: area di 256 KB" "$1"; }
if area_di "$D/area.log"; then echo "  [OK] l'area di 256 KB e' stata fatta"
else echo "  [NO] nessuna area per ram0 in dmesg"; esito=1; fi
if area_di "$D/vecchio.log"; then echo "  [NO] -vecchio ha usato un'area"; esito=1
else echo "  [OK] -vecchio senza area"; fi
echo "  richieste (settori: quante), con -v:"
grep -ao "ramdisk: \(letti\|scritti\) [0-9]* settori" "$D/conta.log" | awk '{print $2, $3}' | sort | uniq -c | sort -k3 -n | sed 's/^/    /'
if grep -ao "ramdisk: \(letti\|scritti\) [0-9]* settori" "$D/conta.log" | awk '$3 > 8' | grep -q .; then
    echo "  [OK] richieste di piu' di 8 settori"
else echo "  [NO] nessuna richiesta oltre 8 settori"; esito=1; fi
if grep -aq "tempo scaduto, esco" "$D/conta.log" && ! grep -aq "KERNEL PANIC" "$D/conta.seriale"; then
    echo "  [OK] il driver se ne va sotto il montaggio, nessun panico"
else echo "  [NO] la fine del driver (vedi $D/conta.seriale)"; esito=1; fi
if grep -aq "KERNEL PANIC\|terminato per fault" "$D"/*.seriale; then
    echo "  [NO] un panico o un fault"; esito=1; fi
exit $esito
