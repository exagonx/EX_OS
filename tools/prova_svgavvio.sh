#!/bin/bash
# =============================================================================
# tools/prova_svgavvio.sh [32|64] - svga.drv's service at boot, where no card
# driver is started (voce 184 step D; the user: "si', dove manca un driver")
#
#     bash tools/prova_svgavvio.sh 32      (dist/exos.iso)
#     bash tools/prova_svgavvio.sh 64      (dist/exos64.iso)
#
# From the CD in QEMU with -vga std, an empty ext2 disk:
#   1. hwconfig /disk with svga.drv in /disk/dev writes the svga.drv block;
#      with bga.drv's block there first, svga -install says it is not needed;
#   2. svga.drv -servizio steps aside when bga's service runs, and when a
#      driver already moved the screen (bga.drv -modo);
#   3. after debugfs: the block in the disk's avvio.sh; no [FAULT].
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/svgavvio-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
IMG="$D/hd.img"; OFF="$IMG?offset=1048576"
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
DEBUGFS=$(command -v debugfs || echo /usr/sbin/debugfs)
MKE2FS=$(command -v mke2fs || echo /usr/sbin/mke2fs)
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83\n' | "$SFDISK" "$IMG" > /dev/null 2>&1
"$MKE2FS" -q -t ext2 -E offset=1048576 "$IMG" 31744 > /dev/null 2>&1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=svgavvio$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -vga std -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialsvgavvio$BIT.txt; rm -f "$SER"

A=("keymap us@3" "mount hd0p1 /disk@6"
   "mkdir /disk/dev@1" "mkdir /disk/boot@1" "cp /dev/svga.drv /disk/dev/svga.drv@3"
   "hwconfig /disk@15" "si@15"
   "echo BLOCCO; grep -a svga /disk/boot/avvio.sh; echo FINE-BLOCCO@3"
   "bga.drv -servizio &@3"
   "echo CONBGA; svga.drv -servizio; echo FINE-CONBGA@8"
   "echo FERMOBGA; bga.drv -ferma; echo FINE-FERMOBGA@6"
   "bga.drv -modo 1024x768@4"
   "echo SPOSTATO; svga.drv -servizio; echo FINE-SPOSTATO@8"
   "sync@3" "umount /disk@3")
timeout 600 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
"$DEBUGFS" -R "cat boot/avvio.sh" "$OFF" > "$D/avvio.sh" 2>/dev/null

echo "=== svga.drv all'avvio, dove manca un driver ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import sys
D = sys.argv[1]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
a = open(D + "/avvio.sh", "rb").read().decode("latin-1")
esito = 0
def ok(x): print("  [OK]  " + x)
def no(x):
    global esito
    print("  [NO]  " + x); esito = 1
def tra(x, y):
    i = s.find(x + "\n")
    j = s.find(y, i + 1) if i >= 0 else -1
    return s[i:j] if j > i else ""
if "# -install svga.drv" in a and "svga.drv -servizio &" in a: ok("hwconfig scrive il blocco di svga.drv in avvio.sh")
else: no("avvio.sh del disco senza il blocco di svga: %r" % a[-600:])
if "svga.drv -servizio &" in tra("BLOCCO", "FINE-BLOCCO"): ok("dentro EX-OS grep lo trova")
else: no("grep dentro EX-OS non trova il blocco")
if "c'e' gia' un driver della scheda" in tra("CONBGA", "FINE-CONBGA"): ok("con il servizio di bga, svga si fa da parte")
else: no("con bga acceso svga non si fa da parte: %r" % tra("CONBGA", "FINE-CONBGA"))
if "ha gia' il suo modo" in tra("SPOSTATO", "FINE-SPOSTATO"): ok("con lo schermo spostato da un driver, svga si fa da parte")
else: no("con lo schermo spostato svga non si fa da parte: %r" % tra("SPOSTATO", "FINE-SPOSTATO"))
if "[FAULT]" in s or "PANIC" in s.upper(): no("un [FAULT] o un panic")
else: ok("nessun [FAULT]")
sys.exit(esito)
PY
E=$?
echo "  registri: $D"
exit $E
