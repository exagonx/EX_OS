#!/bin/sh
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/mkuefi.sh - EX-OS from a UEFI firmware, 64 bit only (voce 192)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/mkuefi.sh cd     build-64/avvio/uefi-cd.img, the EFI boot image
#                            of dist/exos64.iso (tools/mkiso.py --uefi)
#     tools/mkuefi.sh usb    dist/usb64uefi.img, to write on a USB stick:
#                            dd if=dist/usb64uefi.img of=/dev/sdX bs=4M
#
# Both hold the same things in a FAT volume (22 December 2026, the user: "a me
# interessa un immagine UEFI che parte per i cdrom e usb a 64bit"):
#     \EFI\BOOT\BOOTX64.EFI   bootloader/uefi
#     \EXOS\KERNEL.BIN        the 64-bit kernel
#     \EXOS\RDBOOT.IMG        the base system, /rdboot, not compressed: here
#                             there is no floppy to fit in
# and the stick also \EXOS\RADICE.IMG, the root: the tree of the CD in a FAT16
# volume, that the loader reads into RAM with the firmware. ! The kernel
# cannot read the stick itself (the USB drivers are programs, and they are on
# the root): from the CD the root is the CD.
# =============================================================================
set -e
cd "$(dirname "$0")/.."

B=${EXOS_FUORI}/build-64
A=$B/avvio
KERNEL=$B/kernel-intero.bin
BASE=$B/rdboot.img
ALBERO=$B/iso-exos
O=$B/uefi
for f in "$KERNEL" "$BASE"; do [ -f "$f" ] || { echo "mkuefi: manca $f (make iso64)" >&2; exit 1; }; done
mkdir -p "$A" "$O" dist

# --- BOOTX64.EFI ----------------------------------------------------------------
# With the host's gcc, as the 64-bit kernel; tools/elf2efi.py makes the PE.
nasm -f elf64 bootloader/uefi/salto.asm -o "$O/salto.o"
gcc -m64 -std=c11 -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables -mno-red-zone \
    -mgeneral-regs-only -fPIE -fvisibility=hidden -fshort-wchar -fcf-protection=none \
    -fno-tree-loop-distribute-patterns -O2 -Wall -Wextra -c bootloader/uefi/bootx64.c -o "$O/bootx64.o"
ld -m elf_x86_64 -static -q -z max-page-size=4096 --no-warn-rwx-segments -T bootloader/uefi/uefi.ld \
    "$O/bootx64.o" "$O/salto.o" -o "$O/bootx64.elf"
python3 tools/elf2efi.py "$O/bootx64.elf" "$O/BOOTX64.EFI"

kb() { echo $(( ($(stat -c%s "$1") + 1023) / 1024 )); }
# esp FILE OFFSET-ARG: the three (or four) files into a formatted volume
esp() {
    mmd -i "$1" ::/EFI ::/EFI/BOOT ::/EXOS
    mcopy -i "$1" "$O/BOOTX64.EFI" ::/EFI/BOOT/BOOTX64.EFI
    mcopy -i "$1" "$KERNEL" ::/EXOS/KERNEL.BIN
    mcopy -i "$1" "$BASE" ::/EXOS/RDBOOT.IMG
}

case "${1:-}" in
cd)
    # FAT16 by its number of clusters: 8 MB, 2 sectors each
    IMG=$A/uefi-cd.img
    M=$(( ($(kb "$KERNEL") + $(kb "$BASE")) / 1024 + 4 )); [ $M -ge 8 ] || M=8
    rm -f "$IMG"; truncate -s ${M}M "$IMG"
    mformat -i "$IMG" -v EXOSUEFI -T $((M * 2048)) -h 64 -s 32 -c 2 ::
    esp "$IMG"
    echo "mkuefi: $IMG ($M MB)"
    ;;
usb)
    [ -f "$ALBERO/bin/sh" ] || { echo "mkuefi: manca $ALBERO (make iso64)" >&2; exit 1; }
    T=$(mktemp -d /tmp/exos-uefi.XXXXXX)
    trap 'rm -rf "$T"' EXIT
    # the root: the CD's tree, and 32 MB free for who works on it (it is RAM:
    # it goes when the machine is switched off)
    N=$(du -sm --apparent-size "$ALBERO" | cut -f1)
    M=$(( N + N / 8 + 32 ))
    # ext2, not FAT: owners, permissions and names longer than 8.3
    cp -r "$ALBERO" "$T/r"; chmod -R u+w "$T/r"; mkdir -p "$T/r/root" "$T/r/tmp" "$T/r/USB"
    # what runs: ELF files and scripts
    find "$T/r" -type f -print0 | xargs -0 python3 -c '
import sys, os
for f in sys.argv[1:]:
    with open(f, "rb") as h: t = h.read(4)
    os.chmod(f, 0o755 if t == b"\x7fELF" or t[:2] == b"#!" else 0o644)'
    fakeroot sh -c "
        chown -R 0:0 '$T/r'
        find '$T/r' -type d -exec chmod 755 {} +
        chmod 700 '$T/r/root'; chmod 1777 '$T/r/tmp'
        /usr/sbin/mke2fs -q -F -t ext2 -b 4096 -I 128 -m 0 -L EXOS64 -d '$T/r' '$T/RADICE.IMG' ${M}M"
    rm -rf "$T/r"
    P=$(( M + $(kb "$KERNEL") / 1024 + $(kb "$BASE") / 1024 + 8 ))
    # the EFI partition: FAT32, as the specification wants on a fixed disk
    truncate -s ${P}M "$T/esp.img"
    mformat -i "$T/esp.img" -F -v EXOSUEFI -T $((P * 2048)) -h 64 -s 32 -c 1 -H 2048 ::
    esp "$T/esp.img"
    mcopy -i "$T/esp.img" "$T/RADICE.IMG" ::/EXOS/RADICE.IMG
    python3 tools/mkgpt.py dist/usb64uefi.img "$T/esp.img"
    echo "mkuefi: dist/usb64uefi.img ($(stat -c%s dist/usb64uefi.img) byte, radice $M MB)"
    ;;
*)  echo "uso: $0 cd|usb" >&2; exit 2 ;;
esac
