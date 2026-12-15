#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_zone_carico.sh [32|64] [cpu] [giri] - libc.so's pages while
# other processes exit (the .253, 15 December 2026)
#
# grep and pm died on the .253 on a page of libc.so never touched before,
# each while another process was exiting. tools/prove/zonecarico.c starts
# greps that outlive their parent and sh -c pipelines, PARALLEL at a time.
# PASS: "zonecarico: ... 0 male ... 0 male", no FAULT, no "ZONE:" error.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT="${1:-64}"; CPU="${2:-4}"; GIRI="${3:-60}"
D=/tmp/exos-prove/zonecarico-$BIT
rm -rf "$D"; mkdir -p "$D/albero"
SBIN=/usr/sbin
X=${EXOS_FUORI}/cross_build/nasi5deb
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"

if [ "$BIT" = 64 ]; then
    ISO=${ZONE_ISO:-dist/exos64.iso}; GCC=$X/exos-cross64/bin/x86_64-exos-gcc
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=1024M; BASE="-cpu qemu64 $KVM"
else
    ISO=${ZONE_ISO:-dist/exos.iso}; GCC=$X/exos-cross/bin/i386-exos-gcc
    export EXOS_RAM=1024M; BASE="$KVM"
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
$GCC -O2 tools/prove/zonecarico.c -o "$D/albero/zonecarico" || exit 1
chmod 755 "$D/albero/zonecarico"
# 4 MB of lines, a zebra every 1000
python3 -c '
import sys
with open(sys.argv[1], "w") as f:
    for i in range(80000):
        f.write(("zebra " if i % 1000 == 0 else "riga ") + "%07d del file grande per grep\n" % i)
' "$D/albero/grande.txt"

IMG="$D/hd.img"
qemu-img create -f raw "$IMG" 40M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=79872, type=83\n' | $SBIN/sfdisk "$IMG" > /dev/null 2>&1
fakeroot $SBIN/mke2fs -q -F -t ext2 -b 1024 -m 0 -d "$D/albero" "$D/p1.img" 39936 || exit 1
dd if="$D/p1.img" of="$IMG" bs=512 seek=2048 conv=notrunc status=none

echo "=== $BIT bit, $CPU processori ${KVM:+(KVM)}, $GIRI giri, $ISO ==="
EXOS_ISTANZA=zc$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" \
    EXOS_QEMU_EXTRA="$BASE -smp $CPU -drive file=$IMG,format=raw,if=ide" \
    timeout 3000 python3 tools/qemu_drive.py \
    "mount hd0p1 /a@5" "/a/zonecarico /a/grande.txt $GIRI 8@~2400" "dmesg@15" "echo FINE-ZC@1" > "$D/q.log" 2>&1
S=/tmp/exos/serialzc$BIT.txt
esito=0
r=$(grep -a 'zonecarico:' "$D/q.log" | grep -av uso | tail -1)
case "$r" in
    *"bene 0 male"*"bene 0 male"*) echo "  [OK]  $r" ;;
    *) echo "  [NO]  ${r:-nessun esito} (vedi $D/q.log)"; esito=1 ;;
esac
if grep -aq 'FAULT\|PANIC\|ZONE: PID' "$D/q.log" "$S" 2>/dev/null; then
    echo "  [NO]  FAULT, PANIC o ZONE nel log:"; grep -ah 'FAULT\|PF:   zon\|PF:   nessuna\|ZONE: PID' "$D/q.log" "$S" 2>/dev/null | sort -u | head -20 | sed 's/^/        /'; esito=1
else echo "  [OK]  nessun FAULT"; fi
[ $esito = 0 ] && echo "=== $BIT: A POSTO ===" || echo "=== $BIT: NON A POSTO ==="
exit $esito
