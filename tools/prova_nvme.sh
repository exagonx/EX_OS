#!/bin/bash
# =============================================================================
# tools/prova_nvme.sh 32|64 [cartella] - NVMe disks (kernel/block/nvme.c)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     EXOS_ISO=other.iso  the CD
#
# From the CD in QEMU, an empty ext2 on each of two NVMe disks, one with
# blocks of 512 bytes and one of 4096 (parts of a block: read, changed,
# written back). A file of 9 MB with a known sum goes from the first to the
# second and back; then the host looks: e2fsck, the sums, and that EX-OS
# asked the disks to shut down. The interrupts are counted. The disk of 4096
# has a GPT, whose numbers are blocks of 4096 too. At the same time another
# machine installs EX-OS on an NVMe disk (tools/mkhd.sh) and starts from it,
# with the BIOS; at 64 bit a third one starts the CD from UEFI.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64 [cartella]" >&2; exit 2 ;; esac
D="${2:-/tmp/exos-prove/nvme$BIT}"; mkdir -p "$D"
if [ "$BIT" = 64 ]; then ISO=${EXOS_ISO:-dist/exos64.iso}; Q=qemu-system-x86_64
else                     ISO=${EXOS_ISO:-dist/exos.iso};   Q=qemu-system-i386; fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
S=/usr/sbin; N=nv$BIT; SER=/tmp/exos/serial$N.txt; mkdir -p /tmp/exos; rm -f "$SER"
head -c 9000001 /dev/urandom > "$D/dato"
for k in a b; do
    rm -f "$D/$k.img"; truncate -s 65M "$D/$k.img"
    # in the units of the disk's own blocks, as its owner would write them
    u=512; [ $k = b ] && u=4096
    python3 -I - "$D/$k.img" $u <<'P'
import struct, sys, uuid, zlib
u = int(sys.argv[2]); n = 65 * 1048576 // u; da = 1048576 // u; a = n - 1048576 // u
def mbr(tipo, da, quanti):
    return bytes(446) + struct.pack('<B3sB3sII', 0, b'\xfe\xff\xff', tipo, b'\xfe\xff\xff', da, quanti) + bytes(48) + b'\x55\xaa'
with open(sys.argv[1], 'r+b') as f:
    if u == 512:
        f.write(mbr(0x83, da, 63 * 1048576 // u)); sys.exit()
    f.write(mbr(0xEE, 1, n - 1))
    voci = (uuid.UUID('0FC63DAF-8483-4772-8E79-3D69D8477DE4').bytes_le + uuid.uuid4().bytes_le +
            struct.pack('<QQQ', da, a - 1, 0) + 'dati'.encode('utf-16le').ljust(72, b'\0')).ljust(128 * 128, b'\0')
    disco, b = uuid.uuid4().bytes_le, len(voci) // u
    for qui, altro, tab in ((1, n - 1, 2), (n - 1, 1, n - 1 - b)):
        h = lambda c: struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, c, 0, qui, altro, 2 + b, n - 2 - b, disco, tab, 128, 128, zlib.crc32(voci))
        f.seek(tab * u); f.write(voci)
        f.seek(qui * u); f.write(h(zlib.crc32(h(0))))
P
    rm -f "$D/$k.fs"; truncate -s 63M "$D/$k.fs"
    $S/mke2fs -q -t ext2 "$D/$k.fs" || exit 1
done
$S/debugfs -w -R "write $D/dato dato" "$D/a.fs" > /dev/null 2>&1
for k in a b; do dd if="$D/$k.fs" of="$D/$k.img" bs=1M seek=1 conv=notrunc status=none; done
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"

parte() {   # serial, what to wait for (60 s), qemu's arguments
    local ser="$1" cosa="$2" q i r=1; shift 2
    rm -f "$ser"
    $Q $KVM -display none -nic none -no-reboot -serial "file:$ser" "$@" 2> "$ser.err" &
    q=$!
    for i in $(seq 120); do grep -aq "$cosa" "$ser" 2>/dev/null && { r=0; break; }; sleep .5; done
    kill $q; wait $q 2>/dev/null
    grep -aqE '\[FAULT\]|PANIC' "$ser" && r=1
    return $r
}

uefi() {    # the firmware has used the disk and left its controller on
    local c=/usr/share/OVMF/OVMF_CODE_4M.fd
    [ $BIT = 64 ] && [ -f $c ] || return
    cp -f "${c/CODE/VARS}" "$D/vars.fd"; truncate -s 64M "$D/u.img"
    parte "$D/uefi.txt" "hd[0-3] e' NVMe" -M q35 -m 1024 -cdrom "$ISO" -drive if=pflash,format=raw,readonly=on,file=$c \
        -drive "if=pflash,format=raw,file=$D/vars.fd" -drive "file=$D/u.img,format=raw,if=none,id=u" \
        -device nvme,serial=UEFI,drive=u && echo "  [OK] visto anche da UEFI" || echo "  [NO] da UEFI non si vede, vedi $D/uefi.txt"
}

avvio() {   # installed on an NVMe disk, and started from it
    local h="$D/hd.img" x="-device nvme,serial=TRE,drive=h,bootindex=0"
    sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g; \
s|^EXOS_QEMU_EXTRA=.*|EXOS_QEMU_EXTRA=\"$KVM -drive file=\$IMG,format=raw,if=none,id=h -device nvme,serial=TRE,drive=h\" \\\\|" tools/mkhd.sh > "$D/mkhd.sh"
    EXOS_QEMU=$Q EXOS_ISTANZA=${N}i EXOS_SUPPORTO=cd EXOS_HD="$h" EXOS_RAM=512M \
        bash "$D/mkhd.sh" 256 > "$D/installa.log" 2>&1 || { echo "  [NO] installazione su NVMe, vedi $D/installa.log"; return; }
    echo "  [OK] installato su un disco NVMe"
    parte "$h.txt" 'accesso: la finestra' -m 512 -drive file=$h,format=raw,if=none,id=h $x \
        && grep -aq "hd0p1" "$h.txt" && echo "  [OK] parte dal disco NVMe" || echo "  [NO] non parte dal disco NVMe, vedi $h.txt"
}
avvio > "$D/avvio.esito" &
uefi > "$D/uefi.esito" &
export EXOS_QEMU=$Q EXOS_ISTANZA=$N EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM -smp 2 -drive file=$D/a.img,format=raw,if=none,id=a -device nvme,serial=UNO,drive=a \
-drive file=$D/b.img,format=raw,if=none,id=b -device nvme,serial=DUE,drive=b,logical_block_size=4096,physical_block_size=4096 \
-trace pci_nvme_mmio_shutdown_set,file=$D/traccia"
timeout 300 python3 tools/qemu_drive.py "disk@2" "mount hd0p1 /a@3" "mount hd1p1 /b@3" \
    "cp /a/dato /b/dato@2" "sync@1" "cp /b/dato /a/ritorno@2" "sha256sum /a/ritorno@2" \
    "cat /proc/interrupts@1" "dmesg@2" "umount /a@2" "umount /b@2" "shutdown@8" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
esito=0
si() { echo "  [OK] $1"; }
no() { echo "  [NO] $1"; esito=1; }
echo "=== dischi NVMe ($BIT bit) ==="
V=$(sha256sum < "$D/dato" | cut -c1-64)
grep -q "hd0 e' NVMe" "$D/seriale.txt" && grep -q "hd1 e' NVMe" "$D/seriale.txt" && si "i due dischi sono hd0 e hd1" || no "i dischi non si vedono"
grep -q "$V" "$D/seriale.txt" && si "la somma dentro EX-OS e' quella" || no "la somma dentro EX-OS non e' quella"
for k in a b; do
    dd if="$D/$k.img" of="$D/$k.fs" bs=1M skip=1 count=63 status=none
    $S/e2fsck -fn "$D/$k.fs" > "$D/$k.fsck" 2>&1 && si "$k: e2fsck pulito" || no "$k: e2fsck, vedi $D/$k.fsck"
    f=ritorno; [ $k = b ] && f=dato
    $S/debugfs -R "cat $f" "$D/$k.fs" 2>/dev/null | sha256sum | grep -q "$V" && si "$k: il file riletto da fuori e' uguale" || no "$k: il file e' diverso"
done
R=$(grep -c 'shutdown' "$D/traccia" 2>/dev/null); [ "${R:-0}" -ge 2 ] && si "spenti come vuole la specifica" || no "spegnimento non chiesto ai dischi ($R)"
for q in $(grep -ao 'NVMe con interrupt, IRQ[0-9]*' "$D/seriale.txt" | grep -o '[0-9]*$' | sort -u); do
    I=$(grep -aE "^ *$q: [0-9]" "$D/seriale.txt" | tail -1 | awk '{print $2}')
    [ "${I:-0}" -gt 100 ] && si "IRQ$q: $I interrupt" || no "IRQ$q non suona (${I:-0})"
done
grep -aq 'NVMe con interrupt' "$D/seriale.txt" || no "dischi senza interrupt"
grep -aqE '\[FAULT\]|PANIC|NVMe: comando' "$D/seriale.txt" && no "guasti nel registro" || si "nessun guasto"
wait; cat "$D/avvio.esito" "$D/uefi.esito"; grep -q "NO" "$D/avvio.esito" "$D/uefi.esito" && esito=1
exit $esito
