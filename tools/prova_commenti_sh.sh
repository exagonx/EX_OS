#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_commenti_sh.sh [32|64] - '#' at the start of a word comments to
# the end of the line (sh 0.021, the user: "sistema i commenti di sh")
#
#     tools/prova_commenti_sh.sh        32 bit (dist/exos.iso)
#     tools/prova_commenti_sh.sh 64     64 bit (dist/exos64.iso)
#
# From the CD, no disk (/tmp in RAM):
#   1. typed: echo uno#due # tre          prints "uno#due";
#   2. typed: echo "#" a#b '#c' \#d # via  prints "# a#b #c #d";
#   3. a script line "echo dentro # fuori" prints "dentro";
#   4. ls /boot # elenco                   no "#" or "elenco" taken as files.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/commenti-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=commenti$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-512M}"
export EXOS_QEMU_EXTRA="$KVM $CPU"
SER=/tmp/exos/serialcommenti$BIT.txt; rm -f "$SER"

A=("keymap us@3"
   "echo VERSIONE; sh -version@2"
   "echo UNO; echo uno#due # tre@2"
   "echo DUE; echo \"#\" a#b '#c' \\#d # via@2"
   "echo 'echo dentro # fuori' > /tmp/c.sh@2" "echo TRE; sh /tmp/c.sh@3"
   "echo QUATTRO; ls /boot # elenco@3"
   "echo FINE-COMMENTI@2")
timeout 600 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== commenti in fondo alla riga in sh ($BIT bit) ==="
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
    if i < 0: return []
    j = s.find("\n" + b + "\n", i + len(a) + 2)
    return [r.strip() for r in s[i + len(a) + 2: j if j > 0 else None].split("\n")]
v = tra("VERSIONE", "UNO")
ok("sh %s" % " ".join(v).strip()) if "0.021" in " ".join(v) \
    else no("sh -version: %r" % v)
r = tra("UNO", "DUE")
ok("echo uno#due # tre -> uno#due") if "uno#due" in r and "uno#due # tre" not in r else no("UNO: %r" % r)
r = tra("DUE", "TRE")
ok('virgolette, apici, \\# e a#b restano: "# a#b #c #d"') if "# a#b #c #d" in r else no("DUE: %r" % r)
r = tra("TRE", "QUATTRO")
ok("nello script: dentro") if "dentro" in r and "dentro # fuori" not in r else no("TRE: %r" % r)
r = tra("QUATTRO", "FINE-COMMENTI")
t = " ".join(r)
ok("ls /boot # elenco: nessun file '#' o 'elenco'") if "help.txt" in t and "elenco" not in t.replace("ls /boot # elenco", "") \
    else no("QUATTRO: %r" % r[-6:])
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
