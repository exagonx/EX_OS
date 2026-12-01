#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_hw_proprieta.sh - one card, one driver, when things go wrong
# (kernel 0.374, hw_rivendica / ioport_bind / mmio_map; the user, 30/11/2026:
# "is the new ownership robust with drivers that die suddenly, SMP, and a
# service restart?")
#
#     tools/prova_hw_proprieta.sh [dir]                     32 bit
#     EXOS_ARCH=x86_64 tools/prova_hw_proprieta.sh [dir]    64 bit
#
# In QEMU with 4 processors, tools/prove/hwprova.c built as hwprova.drv (a
# driver) and hwprova (a plain program):
#   1. a driver binds ports and execs a plain program: the program must not
#      read them, and another driver must get them
#   2. a driver binds 64 windows: no fixed number (8 until kernel 0.375,
#      and the refused 9th stayed claimed by nobody's use)
#   3. a driver dies of a fault holding ports: a new one gets them at once
#      (the restart of a service)
#   4. rounds of 4 drivers binding the same ports in the same microsecond
#      on 4 processors: exactly one wins each round
# Ports 0x110-0x117, 0x300-0x307, 0x400-0x477, 0x600-0x7ff: nothing in
# QEMU's PC lives there.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
ARCH="${EXOS_ARCH:-i386}"
D="${1:-/tmp/exos-prove/hw-$ARCH}"
SBIN=/usr/sbin; [ -x /sbin/mke2fs ] && SBIN=/sbin
X=${EXOS_FUORI}/cross_build
rm -rf "$D"; mkdir -p "$D/albero"
if [ "$ARCH" = x86_64 ]; then
    ISO=${EXOS_ISO:-dist/exos64.iso}; GCC=$X/exos-cross64/bin/x86_64-exos-gcc
    export EXOS_QEMU=qemu-system-x86_64 EXTRA="-cpu qemu64"
else
    ISO=${EXOS_ISO:-dist/exos.iso}; GCC=$X/exos-cross/bin/i386-exos-gcc
    export EXTRA=""
fi
$GCC -O2 -Ilib/include tools/prove/hwprova.c -o "$D/albero/hwprova" || exit 1
cp "$D/albero/hwprova" "$D/albero/hwprova.drv"
IMG="$D/disco.img"; S=32768
qemu-img create -f raw "$IMG" 20M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=%d, type=83\n' $S | $SBIN/sfdisk "$IMG" > /dev/null 2>&1
dd if=/dev/zero of="$D/p.img" bs=512 count=$S status=none
$SBIN/mke2fs -q -F -t ext2 -b 1024 -d "$D/albero" "$D/p.img" || exit 1
dd if="$D/p.img" of="$IMG" bs=512 seek=2048 conv=notrunc status=none
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=hw$ARCH EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$EXTRA $KVM -smp 4 -drive file=$IMG,format=raw,if=ide"
timeout 400 python3 tools/qemu_drive.py "mount -r hd0p1 /a@6" \
    "/a/hwprova.drv exec 110 &@4" "/a/hwprova.drv prendi 110 8 0@3" \
    "/a/hwprova.drv nove 600 5@8" \
    "/a/hwprova.drv crolla 300@3" "/a/hwprova.drv prendi 300 8 0@3" \
    "/a/hwprova gara 15 4 400@~80" "echo HW-FINE@2" > "$D/a.log" 2>&1
tr -d '\r' < "$D/a.log" | sed 's/\x1b\[[0-9;]*m//g' > "$D/pulito.log"
grep -a '^HW' "$D/pulito.log" | grep -v 'gara giro' | cut -c1-100
grep -a 'rifiutato, la scheda' "$D/pulito.log" | cut -c1-140 | head -5

esito=0
giudica() {     # $1 = what must be in the log, $2 = what it means
    if grep -aqE "$1" "$D/pulito.log"; then echo "  [OK]  $2"
    else echo "  [NO]  $2"; esito=1; fi
}
giudica 'non-driver legge 0x110: NEGATO'  "dopo exec un programma qualunque non legge le porte del driver"
giudica 'prendi 0x110: PRESO'             "dopo exec le porte tornano libere per un altro driver"
giudica 'nove: 64 finestre prese, nessuna' "64 finestre di porte a un driver, nessun tetto fisso"
giudica 'prendi 0x300: PRESO'             "un driver morto di un fault lascia le porte al successivo"
giudica 'gara FINE: 0 giri'               "4 driver insieme su 4 processori: uno solo vince, ogni giro"
[ $esito = 0 ] && echo "=== TUTTO A POSTO ($ARCH) ===" || echo "=== QUALCOSA NON VA ($ARCH): $D/pulito.log ==="
exit $esito
