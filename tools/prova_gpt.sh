#!/bin/bash
# =============================================================================
# tools/prova_gpt.sh - GPT disks (voce 179 F), in QEMU from the CD
#
#     tools/prova_gpt.sh 32|64 [dir]
#     EXOS_ISO=other.iso  the CD; EXOS_DISK=  /bin/disk
#
#   hd0  a good table: FAT32 (EFI system) and ext4, both read and written
#   hd1  the primary header broken: the backup at the end is used
#   hd3  3 TiB, sparse: a partition that begins past 2 TiB
#   usb  the same table on a stick: automount mounts both partitions
# bootinstall() on hd0 and on the stick: refused, sector 0 of hd0 untouched.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64 [cartella]" >&2; exit 2 ;; esac
D="${2:-/tmp/exos-prove/gpt-$BIT}"; case "$D" in /*) ;; *) echo "la cartella: un percorso assoluto" >&2; exit 2 ;; esac
F=$(sh tools/fuori.sh); S=/usr/sbin; X=$F/cross_build/nasi5deb
if [ $BIT = 64 ]; then
    ISO=${EXOS_ISO:-dist/exos64.iso}; B=$F/build-64; GCC=$X/exos-cross64/bin/x86_64-exos-gcc
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=512M
else
    ISO=${EXOS_ISO:-dist/exos.iso}; B=$F/build; GCC=$X/exos-cross/bin/i386-exos-gcc
    export EXOS_RAM=256M
fi
DISK=${EXOS_DISK:-$B/bin/disk}
for f in "$ISO" "$DISK"; do [ -f "$f" ] || { echo "manca '$f'" >&2; exit 1; }; done
mkdir -p "$D/r" "$D/l"; rm -f "$D"/*.img
$GCC -O2 tools/prove/gptprova.c -o "$D/gptprova" || exit 1

echo "ciao dalla GPT fat" > "$D/fat.txt"; echo "ciao dalla GPT ext4" > "$D/r/ext.txt"
echo "ciao oltre i 2 TiB" > "$D/l/lontano.txt"
truncate -s 40M "$D/p1.img" "$D/p2.img"; truncate -s 16M "$D/p3.img"
$S/mkfs.fat -F 32 -s 1 -n GPTFAT "$D/p1.img" > /dev/null
mcopy -i "$D/p1.img" "$D/fat.txt" ::/fat.txt
mcopy -i "$D/p1.img" "$DISK" ::/disk; mcopy -i "$D/p1.img" "$D/gptprova" ::/gptprova
$S/mke2fs -q -t ext4 -d "$D/r" "$D/p2.img"; $S/mke2fs -q -t ext2 -d "$D/l" "$D/p3.img"
truncate -s 100M "$D/sana.img"
printf 'label: gpt\nstart=2048,size=81920,type=U\nstart=83968,size=81920,type=L\n' | $S/sfdisk -q "$D/sana.img"
dd if="$D/p1.img" of="$D/sana.img" bs=1M seek=1 conv=notrunc status=none
dd if="$D/p2.img" of="$D/sana.img" bs=1M seek=41 conv=notrunc status=none
cp --sparse=always "$D/sana.img" "$D/rotta.img"; cp --sparse=always "$D/sana.img" "$D/usb.img"
printf 'XXXX' | dd of="$D/rotta.img" bs=1 seek=552 conv=notrunc status=none
truncate -s 3T "$D/lontano.img"
printf 'label: gpt\nstart=2048,size=2048,type=L\nstart=5000000512,size=32768,type=L\n' | $S/sfdisk -q "$D/lontano.img"
dd if="$D/p3.img" of="$D/lontano.img" bs=512 seek=5000000512 conv=notrunc status=none
prima=$(head -c 17408 "$D/sana.img" | sha256sum)

export EXOS_ISTANZA=gpt$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
export EXOS_QEMU_EXTRA="-enable-kvm -nic none \
-drive file=$D/sana.img,format=raw,if=ide,index=0 -drive file=$D/rotta.img,format=raw,if=ide,index=1 \
-drive file=$D/lontano.img,format=raw,if=ide,index=3 -device usb-ehci,id=e \
-drive if=none,id=s,file=$D/usb.img,format=raw -device usb-storage,bus=e.0,drive=s"
timeout 170 python3 tools/qemu_drive.py "mount hd0p1 /disk@~8" "cat /disk/fat.txt@~5" \
    "mount hd0p2 /a@~8" "cat /a/ext.txt@~5" "cp /a/ext.txt /a/copia.txt@~5" "sync@~5" \
    "mount hd3p2 /b@~8" "cat /b/lontano.txt@~5" "/disk/disk@~10" "mount@~5" \
    "cat /USB/USB0/fat.txt@~6" "/disk/gptprova /disk /a /USB/USB0@~8" \
    "umount /a@~6" "umount /disk@~6" "dmesg@~8" > "$D/drive.log" 2>&1
tr -d '\r' < /tmp/exos/serialgpt$BIT.txt | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' > "$D/seriale.txt"

esito=0
si() { if [ "$2" = 0 ]; then echo "  [OK] $1"; else echo "  [NO] $1"; esito=1; fi; }
c() { grep -aqE -e "$2" "$D/seriale.txt"; si "$1" $?; }
echo "=== $BIT bit ==="
c "la FAT della GPT si legge"             "^ciao dalla GPT fat"
c "l'ext4 della GPT si legge"             "^ciao dalla GPT ext4"
c "una partizione oltre i 2 TiB"          "^ciao oltre i 2 TiB"
c "disk: lo schema e' GPT"                "Schema +: GPT$"
c "disk: tipi EFI e Linux"                "^ +1 +EFI \(FAT\)"
c "disk: la copia al posto della rotta"   "GPT principale e' rovinata"
c "hd1p2 viene dalla copia"               "hd1p2 +partizione +83968 +81920"
n=$(grep -ac "^ciao dalla GPT fat" "$D/seriale.txt"); [ "$n" -ge 2 ]; si "la chiavetta GPT montata da automount" $?
c "bootinstall rifiuta un disco GPT"      "^GPTPROVA /disk -95"
c "bootinstall rifiuta una chiavetta"     "^GPTPROVA /USB/USB0 -22"
[ "$prima" = "$(head -c 17408 "$D/sana.img" | sha256sum)" ]; si "la tabella di hd0 e' rimasta com'era" $?
$S/sfdisk --verify "$D/sana.img" > /dev/null 2>&1; si "sfdisk: tabella valida" $?
dd if="$D/sana.img" of="$D/p2.img" bs=1M skip=41 count=40 status=none
[ "$($S/debugfs -R 'cat copia.txt' "$D/p2.img" 2>/dev/null)" = "ciao dalla GPT ext4" ]; si "il file scritto c'e'" $?
$S/e2fsck -fn "$D/p2.img" > "$D/e2fsck.txt" 2>&1; si "e2fsck: volume pulito" $?
! grep -aqE 'PANIC|FAULT' "$D/seriale.txt"; si "nessun guasto del kernel" $?
[ $esito = 0 ] || echo "  (vedi $D/seriale.txt)"
exit $esito
