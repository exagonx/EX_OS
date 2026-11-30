#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_ritardo_rete.sh [32|64] [scheda] - how late a datagram arrives
# (voce 133)
#
#     tools/prova_ritardo_rete.sh            32 bit, ne2k_pci
#     tools/prova_ritardo_rete.sh 64 e1000   64 bit, another card of QEMU
#
# Measured on 26/11 with risolvi -fasi: in QEMU (ne2k) the first answers in
# 10-30 ms, then every recvfrom waits 500 ms; on the .253 (nforce) 60-100 ms
# against 1 ms of Linux. A DNS of ours on the host answers at once (in a
# namespace of its own, unshare -rn, for port 53 - see prova_dns.sh). EX-OS
# asks one name eight times in a row, one process each, and reads the
# card driver's counters (nettest -c) before and after: interrupts
# delivered against heartbeats (wake-ups by timeout) say whether the frames
# come in by interrupt or only when the driver looks by itself.
# DOPPIO=1 starts a second driver on purpose (netdetect -c): since 30/11
# it must leave the card alone and the numbers must not change.
# Results in /tmp/exos-prove/ritardo-<bit>-<card>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
R="$PWD"
BIT=32; [ "${1:-}" = 64 ] && BIT=64
SCHEDA="${2:-ne2k_pci}"
if [ $BIT = 64 ]; then
    CD="$R/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    GCC="$EXOS_FUORI/cross_build/$(hostname | tr 'A-Z' 'a-z')/exos-cross64/bin/x86_64-exos-gcc"
else
    CD="$R/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    GCC="$EXOS_FUORI/cross_build/$(hostname | tr 'A-Z' 'a-z')/exos-cross/bin/i386-exos-gcc"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
[ -x "$GCC" ] || { echo "manca $GCC" >&2; exit 1; }
D=/tmp/exos-prove/ritardo-$BIT-$SCHEDA
rm -rf "$D"; mkdir -p "$D/disco" /tmp/exos
"$GCC" -O2 tools/prove/risolvi.c -o "$D/disco/risolvi" -lpthread || exit 1
IMG=$D/hd.img
/sbin/mke2fs -q -t ext2 -L ritardo -d "$D/disco" "$D/part.img" 16M || exit 1
qemu-img create -f raw "$IMG" 18M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$D/part.img" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$D/part.img"

cat > "$D/dns.py" <<'PY'
import socket, sys, time
log = open(sys.argv[1], "w", buffering=1)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", 53))
while True:
    q, da = s.recvfrom(1500)
    p = 12
    while q[p]: p += q[p] + 1
    r = bytearray(q[:p + 5]); r[2] = 0x81; r[3] = 0x80
    r[6:8] = b"\0\1"; r[8:12] = b"\0\0\0\0"
    r += b"\xc0\x0c\0\1\0\1\0\0\0\x3c\0\4" + bytes([10, 9, 8, 7])
    s.sendto(bytes(r), da)
    log.write("DNS %.3f\n" % time.time())
PY

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
P=/disk/risolvi
DOPPIO="${DOPPIO:-}"
# MAPPA=1 (kernel 0.374, one card one driver): mappa.drv reads the windows of
# every PCI card while the network driver runs; the kernel must refuse the
# card in use (a "rifiutato" line in dmesg) and the network must go on.
MAPPA="${MAPPA:-}"
PIU=()
[ -n "$DOPPIO" ] && PIU+=("netdetect -c@12")
[ -n "$MAPPA" ] && PIU+=("/dev/mappa.drv 00:03.0@15" "dmesg | grep rifiutato@3")
# written into dentro.sh below: each step quoted for that shell
PIU_Q=""; for x in "${PIU[@]}"; do PIU_Q="$PIU_Q $(printf %q "$x")"; done
cat > "$D/dentro.sh" <<EOF
ip link set lo up
python3 -I "$D/dns.py" "$D/dns.log" &
sleep 1
export EXOS_ISTANZA=rit$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -netdev user,id=n1,net=10.0.0.0/24,host=10.0.0.2,dhcpstart=10.0.0.15 -device $SCHEDA,netdev=n1 -object filter-dump,id=f1,netdev=n1,file=$D/rete.pcap"
rm -f /tmp/exos/serialrit$BIT.txt
# ! NO netdetect/dhcp HERE: the boot already did both, and a second driver
# touched the card before finding 'rete0' taken (30/11: e1000 went deaf)
timeout 600 python3 tools/qemu_drive.py "ipcfg@14"$PIU_Q "ipcfg -d 10.0.0.2@3" \
    "mount hd0p1 /disk@5" "echo CONTATORI-PRIMA@1" "nettest -c@3" \
    "$P -fasi 10.0.0.2 a1.prova.lan@4" "$P -fasi 10.0.0.2 a2.prova.lan@4" \
    "$P -fasi 10.0.0.2 a3.prova.lan@4" "$P -fasi 10.0.0.2 a4.prova.lan@4" \
    "$P -fasi 10.0.0.2 a5.prova.lan@4" "$P -fasi 10.0.0.2 a6.prova.lan@4" \
    "$P -fasi 10.0.0.2 a7.prova.lan@4" "$P -fasi 10.0.0.2 a8.prova.lan@4" \
    "echo CONTATORI-DOPO@1" "nettest -c@3" "ls /dev@2" "/dev/e1000.drv -version@2" "/dev/ne2k.drv -version@2" "echo FINE-RITARDO@2" > "$D/qemu.log" 2>&1
kill %1 2>/dev/null
EOF
unshare -rn bash "$D/dentro.sh"
tr -d '\r' < "/tmp/exos/serialrit$BIT.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== ritardo dei datagrammi ($BIT bit, $SCHEDA) ==="
grep -a "^FASI " "$D/seriale.txt" | sed 's/^/        /'
python3 -I - "$D/seriale.txt" <<'PY'
import sys
s = open(sys.argv[1], "rb").read().decode("latin-1").split("\n")
cont, cur = {}, None
for l in s:
    if l.startswith("CONTATORI-"): cur = l.strip(); cont[cur] = {}
    elif cur and l[:14].strip() in ("notifiche IRQ", "battiti", "ricevuti", "inviati"):
        cont[cur][l[:14].strip()] = int(l.split()[-1])
a, b = cont.get("CONTATORI-PRIMA", {}), cont.get("CONTATORI-DOPO", {})
for k in ("inviati", "ricevuti", "notifiche IRQ", "battiti"):
    if k in a and k in b: print("  %-14s %6d -> %6d  (+%d)" % (k, a[k], b[k], b[k] - a[k]))
r = [int(l.split()[7]) for l in s if l.startswith("FASI ") and len(l.split()) > 7 and l.split()[7].isdigit()]
if r:
    print("  recvfrom: %s ms (mediana %d)" % (" ".join(map(str, r)), sorted(r)[len(r) // 2]))
PY
echo "  in $D (seriale.txt, dns.log, rete.pcap: i frame della scheda come li vede QEMU)"
