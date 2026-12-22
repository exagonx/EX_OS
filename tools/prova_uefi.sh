#!/bin/bash
# =============================================================================
# tools/prova_uefi.sh [cartella] - the 64-bit images start from UEFI (voce 192)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Three QEMU machines at the same time: dist/usb64uefi.img as a USB stick
# on xHCI with no PS/2 controller at all (the keyboard is a USB one),
# dist/exos64.iso as a CD from UEFI, and the same CD from the BIOS. Each must
# reach the shell, answer to the keyboard and see the root's files. OVMF is
# the package `ovmf`. The machine is not waited for by the clock but by what
# it writes on the serial port, at most ATTESA seconds (120).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
D="${1:-/tmp/exos-prove/uefi}"
ATTESA="${ATTESA:-120}"
mkdir -p "$D"
CODE=""
for f in /usr/share/OVMF/OVMF_CODE_4M.fd /usr/share/OVMF/OVMF_CODE.fd /usr/share/edk2/x64/OVMF_CODE.4m.fd; do
    [ -z "$CODE" ] && [ -f "$f" ] && CODE="$f"
done
[ -n "$CODE" ] || { echo "manca OVMF, il firmware UEFI di QEMU: sudo apt install ovmf" >&2; exit 1; }
VARS="$(echo "$CODE" | sed 's/CODE/VARS/')"
KVM=""; CPU=max
[ -w /dev/kvm ] && { KVM="-enable-kvm"; CPU=host; }
esito=0

prova() {   # name uefi|bios qemu's arguments...
    local n="$1" fw="$2"; shift 2
    local pf=()
    if [ "$fw" = uefi ]; then
        cp -f "$VARS" "$D/$n.vars.fd"
        pf=(-drive "if=pflash,format=raw,readonly=on,file=$CODE" -drive "if=pflash,format=raw,file=$D/$n.vars.fd")
    fi
    : > "$D/$n.txt"
    qemu-system-x86_64 $KVM -cpu $CPU -m 1024M -smp 2 -display none -nic none -no-reboot \
        -serial "file:$D/$n.txt" -monitor "unix:$D/$n.mon,server,nowait" "${pf[@]}" "$@" 2> "$D/$n.err" &
    local q=$!
    python3 -I - "$D/$n" "$ATTESA" <<'P'
import re, socket, sys, time
base, attesa = sys.argv[1], float(sys.argv[2])
t0 = time.time()
K = {' ': 'spc', '-': 'minus', '/': 'slash', '.': 'dot', '\n': 'ret'}

def testo():
    return re.sub(r'\x1b\[[0-9;]*m', '', open(base + '.txt', errors='replace').read())

def aspetta(cosa, dal=0, fino=None):
    while time.time() - t0 < attesa and (fino is None or time.time() < fino):
        i = testo().find(cosa, dal)
        if i >= 0:
            return i
        time.sleep(.5)
    return -1

time.sleep(1)
m = socket.socket(socket.AF_UNIX)
m.connect(base + '.mon')

def scrivi(s):
    for c in s:
        m.send(('sendkey %s\n' % K.get(c, c)).encode())
        time.sleep(.1)

ok = aspetta('/> ') >= 0
if ok:
    print('  shell dopo %d s' % (time.time() - t0))
    time.sleep(3)
    m.send(b'sendkey alt-f1\n')
    # the drivers of the USB keyboard come up after the prompt: ask again
    for giro in range(6):
        da = len(testo())
        scrivi('ls /boot\n')
        if aspetta('kernel.cfg', da, time.time() + 6) >= 0:
            print('  TASTIERA e FILE')
            break
m.send(b'quit\n')
P
    wait $q
    tr -d '\r' < "$D/$n.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$D/$n.pulito"
}

guarda() {  # name what
    if grep -q "TASTIERA e FILE" "$D/$1.esito" && ! grep -aq "PANIC" "$D/$1.pulito"; then
        echo "  [OK] $2 ($(grep -o 'dopo .*' "$D/$1.esito"))"
    else
        echo "  [NO] $2: vedi $D/$1.pulito"; tail -n 5 "$D/$1.pulito" | cut -c1-140; esito=1
    fi
}

[ -f dist/usb64uefi.img ] && {
    prova chiave uefi -M q35,i8042=off -device qemu-xhci,id=x -device usb-kbd,bus=x.0 \
        -drive if=none,id=c,format=raw,readonly=on,file=dist/usb64uefi.img \
        -device usb-storage,bus=x.0,drive=c > "$D/chiave.esito" &
} || echo "  [--] manca dist/usb64uefi.img (make usb64uefi)"
[ -f dist/exos64.iso ] || { echo "manca dist/exos64.iso (make iso64)" >&2; exit 1; }
prova cd uefi -M q35 -cdrom dist/exos64.iso > "$D/cd.esito" &
prova bios bios -M pc -boot d -cdrom dist/exos64.iso > "$D/bios.esito" &
wait
[ -f dist/usb64uefi.img ] && guarda chiave "usb64uefi.img da UEFI, tastiera USB, senza PS/2"
guarda cd "exos64.iso da UEFI"
guarda bios "exos64.iso dal BIOS"
exit $esito
