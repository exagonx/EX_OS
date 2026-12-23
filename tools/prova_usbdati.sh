#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_usbdati.sh 32|64 [controller...] - what a stick reads and writes
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Voce 196. A FAT32 stick on ehci, ohci, uhci and xhci, a machine each, two at
# a time: 4 MB read (the sum is the host's), 4 MB written, 200 writes of any
# length anywhere (tools/prove/velusb.c); then the host reads the stick: the
# same sums, and fsck.fat finds nothing. The speeds are printed, not judged.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
case "${1:-}" in 32|64) B=$1; shift ;; *) echo "uso: $0 32|64 [ehci ohci uhci xhci]" >&2; exit 2 ;; esac
M=$(hostname | tr 'A-Z' 'a-z'); export PATH=$PATH:/usr/sbin:/sbin
D=/tmp/exos-prove/usbdati-$B; rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ "$B" = 64 ]; then
    CD="$PWD/dist/exos64.iso"; export EXOS_QEMU=qemu-system-x86_64; G=$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc
else
    CD="$PWD/dist/exos.iso"; unset EXOS_QEMU; G=$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
"$G" -O2 tools/prove/velusb.c -o "$D/velusb" || exit 1
head -c 4194304 /dev/urandom > "$D/g.bin"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export D CD KVM B
una() {
    local c=$1 k="$D/$1.img" v s
    case $c in ehci) v=usb-ehci ;; ohci) v=pci-ohci ;; uhci) v=piix3-usb-uhci ;; xhci) v=qemu-xhci ;; esac
    truncate -s 0 "$k"; truncate -s 66M "$k"
    printf 'label: dos\nstart=2048, size=131072, type=0c\n' | sfdisk -q "$k" > /dev/null 2>&1
    mkfs.fat -F 32 -s 1 --offset 2048 "$k" 65536 > /dev/null 2>&1
    mcopy -i "$k@@1M" "$D/g.bin" ::/g.bin; mcopy -i "$k@@1M" "$D/velusb" ::/velusb
    s=/tmp/exos/serialud$B$c.txt; : > "$s"
    # uhci.drv and xhci.drv are not started by the boot
    EXOS_ISTANZA=ud$B$c EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M \
    EXOS_QEMU_EXTRA="$KVM -nic none -device $v,id=e -drive if=none,id=s,file=$k,format=raw -device usb-storage,bus=e.0,drive=s" \
    timeout 170 python3 tools/qemu_drive.py "key:alt-f1@12" "$(case $c in uhci|xhci) echo "/dev/$c.drv &" ;; *) echo "echo $c" ;; esac)@8" \
        "cp /USB/USB0/velusb /tmp/velusb@~30" "chmod 755 /tmp/velusb@~5" "/tmp/velusb /USB/USB0/g.bin@~60" "/tmp/velusb -w /USB/USB0/n.bin 4096@~60" \
        "/tmp/velusb /USB/USB0/n.bin@~60" "/tmp/velusb -c /USB/USB0/c.bin 200@~60" "usb -unplug usb0@~20" > "$D/$c.log" 2>&1
    tr -d '\r' < "$s" | sed 's/\x1b\[[0-9;]*m//g' > "$D/$c.txt"
}
export -f una
printf '%s\n' "${@:-ehci
ohci
uhci
xhci}" | xargs -P2 -I{} bash -c 'una {}'
python3 -I - "$D" "$B" $(cd "$D" && ls *.img | sed 's/\.img//') <<'P'
import re, subprocess, sys
d, b, cc = sys.argv[1], sys.argv[2], sys.argv[3:]
def somma(x):
    v = 0
    for c in x: v = (v * 31 + c) & 0xffffffff
    return '%08x' % v
def ospite(img, f):
    return subprocess.run(['mcopy', '-n', '-i', img + '@@1M', '::/' + f, '-'], capture_output=True).stdout
g = somma(open(d + '/g.bin', 'rb').read()); male = 0
for c in cc:
    t = open('%s/%s.txt' % (d, c), errors='replace').read(); img = '%s/%s.img' % (d, c)
    l = re.findall(r'^VELUSB (letti|scritti) (\d+) KB, (\d+) KB/s, somma (\w+)', t, re.M)
    k = re.search(r'^VELUSB caos (\w+), (\d+) byte, somma (\w+)', t, re.M)
    p = d + '/fsck.raw'
    with open(img, 'rb') as a, open(p, 'wb') as z: a.seek(1048576); z.write(a.read(67108864))
    fs = subprocess.run(['fsck.fat', '-n', p], capture_output=True).returncode
    prove = (('legge 4 MB', len(l) > 0 and l[0][3] == g), ('scrive 4 MB', len(l) > 2 and l[1][3] == l[2][3] == somma(ospite(img, 'n.bin'))),
             ('200 scritture qualunque', bool(k) and k[1] == 'GIUSTO' and k[3] == somma(ospite(img, 'c.bin'))),
             ('fsck pulito', fs == 0), ('niente PANIC', 'PANIC' not in t))
    vel = ', '.join('%s %s KB/s' % (x[0], x[2]) for x in l[:2])
    for n, v in prove:
        if not v: male += 1
    print('  [%s] %s: %s (%s)' % ('OK' if all(v for _, v in prove) else 'NO', c, ', '.join(n if v else 'NO ' + n for n, v in prove), vel))
print('=== %s (%s bit) ===' % ('TUTTO A POSTO' if not male else '%d no' % male, b)); sys.exit(male != 0)
P
