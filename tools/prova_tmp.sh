#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_tmp.sh [32|64] - /tmp in RAM on the live CD (voce 43,
# ramdisk.drv 0.003 -tmp, `tmp = 64` in [boot] of the CD's kernel.cfg) and the
# boot log on disk (dmesg 0.004 -salva, -install)
#
#     tools/prova_tmp.sh        32 bit (dist/exos.iso)
#     tools/prova_tmp.sh 64     64 bit (dist/exos64.iso)
#
# From the CD, no disk:
#   1. the serial says "/tmp in RAM pronta", mount lists tmp0 on /tmp;
#   2. a file written in /tmp reads back; the CD's /boot/rdboot.lz4 (megabytes; on the live CD the CD is /)
#      copied there keeps its size;
#   3. dmesg -salva /tmp/avvio.log twice: avvio.log has the boot's first line,
#      avvio.log.1 is the run before;
#   4. dmesg -install on the CD's read-only /boot says it cannot write.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/tmp-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=tmp$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU"
SER=/tmp/exos/serialtmp$BIT.txt; rm -f "$SER"

A=("keymap us@3"
   "echo MONTATI; mount@3"
   "echo ciao-dalla-ram > /tmp/prova.txt@2" "echo LETTO; cat /tmp/prova.txt@2"
   "cp /boot/rdboot.lz4 /tmp/grosso@8" "echo GROSSO; ls /tmp; ls /boot@3"
   "dmesg -salva /tmp/avvio.log@4" "echo uno > /tmp/segno@1" "dmesg -salva /tmp/avvio.log@4"
   "echo SALVATI; ls /tmp@2" "echo TESTA; grep BootInfo /tmp/avvio.log@2"
   "echo INSTALLA; dmesg -install@3"
   "echo FINE-TMP@2")
timeout 900 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== /tmp in RAM e registro dell'avvio ($BIT bit) ==="
python3 -I - "$D/seriale.txt" <<'PY'
import sys
s = open(sys.argv[1], "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def tra(a, b):
    i = s.rfind("\n" + a + "\n")
    if i < 0: return ""
    j = s.find(b, i + len(a) + 2)
    return s[i + len(a) + 2: j if j > 0 else None]
ok("all'avvio: /tmp in RAM pronta") if "/tmp in RAM pronta" in s else no("manca '/tmp in RAM pronta'")
m = tra("MONTATI", "ciao-dalla-ram")
ok("tmp0 montato su /tmp") if "tmp0" in m and "/tmp" in m else no("mount: %r" % m[-300:])
ok("un file in /tmp si rilegge") if "ciao-dalla-ram" in tra("LETTO", "cp /boot") else no("cat /tmp/prova.txt")
import re
g = tra("GROSSO", "dmesg")
r = re.findall(r"(\d+)\s+rdboot\.lz4", g)
gr = re.findall(r"(\d+)\s+grosso", g)
ok("rdboot.lz4 copiato intero in /tmp (%s byte)" % (gr[0] if gr else "?")) if r and gr and r[0] == gr[0] and int(gr[0]) > 500000 \
    else no("copia grossa: %r %r" % (gr, r))
sv = tra("SALVATI", "TESTA")
ok("avvio.log e avvio.log.1") if "avvio.log.1" in sv and "avvio.log" in sv.replace("avvio.log.1", "") \
    else no("dmesg -salva: %r" % sv)
t = tra("TESTA", "INSTALLA")
ok("avvio.log ha l'avvio del kernel (BootInfo)") if "BootInfo verificata" in t \
    else no("avvio.log senza l'avvio: %r" % t)
ins = tra("INSTALLA", "FINE-TMP")
ok("dmesg -install sul CD: dice che non puo' scrivere") if "non riesco a scrivere" in ins \
    else no("dmesg -install: %r" % ins)
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
E=$?
echo "  seriale: $D/seriale.txt"
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
