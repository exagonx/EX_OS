#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/prova_avvii.sh [32|64] [N] - N boots from the CD, looking for whoever
# writes over the kernel's code (kernel 0.393, kernel/arch/x86/testo.c)
#
# Voce 177 (64 bit) and the #UD of 17 December (32 bit): a boot stopping once
# in many on an exception its instruction cannot raise. Each boot here goes
# to the shell with two processors and a disk attached, reads a few files,
# waits 5 s (the timer goes over the whole code twice) and stops. Counted:
# boots that reached the shell, panics, and "TESTO: ... cambiato" lines; for
# each failed boot its serial is kept in /tmp/exos-prove/avvii-BIT/.
# =============================================================================
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
N=${2:-20}
D="/tmp/exos-prove/avvii-$BIT"
rm -rf "$D"; mkdir -p "$D"
IMG="$D/hd.img"

if [ $BIT = 64 ]; then
    ISO=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=512M; EXTRA="-cpu qemu64"
else
    ISO=dist/exos.iso; export EXOS_RAM=256M; EXTRA=""
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
qemu-img create -f raw "$IMG" 32M > /dev/null
/usr/sbin/mke2fs -q -F -t ext2 -b 1024 "$IMG" > /dev/null 2>&1
export EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" EXOS_ISTANZA=av$BIT
export EXOS_QEMU_EXTRA="$EXTRA -smp 2 -drive file=$IMG,format=raw,if=ide"

shell=0; panici=0; cambiati=0; foto=0
for k in $(seq 1 "$N"); do
    timeout 300 python3 tools/qemu_drive.py "mount hd0 /a@3" "ls /bin@2" \
        "cp /bin/ls /a/ls@3" "sleep 5@7" "umount /a@3" > "$D/qemu.log" 2>&1
    S="/tmp/exos/serialav$BIT.txt"
    cat "$D/qemu.log" >> "$S"
    ok=1
    grep -aq "TESTO: codice del kernel fotografato" "$S" && foto=$((foto + 1))
    if grep -aq "TIMEOUT: la shell" "$S"; then ok=0; else shell=$((shell + 1)); fi
    grep -aq "KERNEL PANIC\|PAGE FAULT (KERNEL)" "$S" && { panici=$((panici + 1)); ok=0; }
    grep -aq "TESTO: il codice del kernel e' cambiato\|TESTO cambiato" "$S" && { cambiati=$((cambiati + 1)); ok=0; }
    if [ $ok = 0 ]; then
        cp "$S" "$D/avvio-$k.txt"
        echo "  avvio $k: guasto ($D/avvio-$k.txt)"
        grep -a "TESTO\|EIP\|Vettore\|Nome  \|Indirizzo" "$S" | head -12 | sed 's/^/    /'
    fi
done
echo "=== $BIT bit: $N avvii, $shell alla shell, $foto con la fotografia del codice, $panici panici, $cambiati col codice cambiato ==="
[ $shell = "$N" ] && [ $foto = "$N" ] && [ $panici = 0 ] && [ $cambiati = 0 ]
