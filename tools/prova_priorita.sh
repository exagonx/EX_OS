#!/bin/bash
# =============================================================================
# tools/prova_priorita.sh [32|64] - the priority of a process (kernel 0.377,
# voce 143 D8: SYS_PRIORITA, getpriority/setpriority/nice, /bin/nice and
# /bin/renice)
#
# From the CD, as root, at the prompt:
#   1. nice says 0;
#   2. nice -n 15 nice says 19 (idle class), nice -n -5 nice says -10;
#   3. renice -n 5 -p $$ says 10; then nice (a child of the shell) says 10,
#      and field 19 of /proc/$$/stat is 10; renice -n 0 $$ brings it back;
#   4. renice of a PID that is not there: "nessun processo"; of init: refused;
#   5. exec after exec (kernel 0.377: paging_switch skipped CR3 when the
#      new directory reused the frame of the previous exec's): nice -n 0 id
#      three times and an exec of /bin/sh, each one runs;
#   6. no [FAULT].
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/priorita-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=priorita$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM"
SER=/tmp/exos/serialpriorita$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "keymap us@3" \
    'echo P1; nice@2' \
    'echo P2; nice -n 15 nice@2' \
    'echo P3; nice -n -5 nice@2' \
    'echo P4; renice -n 5 -p $$@2' \
    'echo P5; nice@2' \
    'echo P6; cat /proc/$$/stat@2' \
    'echo P7; renice -n 0 $$@2' \
    'echo P8; renice -n 3 99999@2' \
    'echo P9; renice -n 3 1@2' \
    'echo E1; nice -n 0 id@2' 'echo E2; nice -n 0 id@2' \
    "echo E3; nice -n 0 /bin/sh -c 'echo statico'@3" 'echo E4; nice -n 0 id@2' \
    "echo FINE-PRIO@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== priorita' dei processi ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import re, sys
D = sys.argv[1]
q = open(D + "/qemu.log", "rb").read().decode("latin-1").replace("\r", "")
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def dopo(segno):
    i = q.rfind("\n" + segno + "\n")
    if i < 0:
        return ""
    t = q[i + len(segno) + 2:]
    j = t.find("> echo ")
    return t[:j if j >= 0 else 400]
def numero(segno):
    m = re.search(r"^(-?\d+)\s*$", dopo(segno), re.M)
    return int(m.group(1)) if m else None
for segno, atteso, cosa in (("P1", 0, "nice: 0 all'inizio"), ("P2", 19, "nice -n 15: classe inattiva (19)"),
                            ("P3", -10, "nice -n -5 da root: classe alta (-10)"),
                            ("P5", 10, "dopo renice della shell il figlio eredita 10")):
    v = numero(segno)
    ok(cosa) if v == atteso else no("%s: %r" % (cosa, dopo(segno)[:120]))
ok("renice -n 5: priorita' 10") if re.search(r"\d+: priorita' 10", dopo("P4")) else no("renice: %r" % dopo("P4")[:120])
m = re.search(r"^\d+ \(.*?\) .*$", dopo("P6"), re.M)
c = m.group(0).split(") ", 1)[1].split() if m else []
ok("/proc/PID/stat: nice 10 nel campo 19") if len(c) > 16 and c[16] == "10" \
    else no("/proc/PID/stat: %r" % (m.group(0)[:160] if m else dopo("P6")[:120]))
ok("renice -n 0 da root: di nuovo 0") if re.search(r"\d+: priorita' 0", dopo("P7")) else no("P7: %r" % dopo("P7")[:120])
ok("un PID che non c'e'") if "nessun processo" in dopo("P8") else no("P8: %r" % dopo("P8")[:120])
ok("init non si tocca") if "99999" not in dopo("P9") and "renice: 1:" in dopo("P9") else no("P9: %r" % dopo("P9")[:120])
e = [k for k in ("E1", "E2", "E4") if "uid=0" in dopo(k)]
ok("exec dopo exec: id tre volte") if len(e) == 3 else no("exec dopo exec: solo %r" % e)
ok("exec di /bin/sh dopo altri exec") if "statico" in dopo("E3").replace("echo statico", "") \
    else no("exec di sh: %r" % dopo("E3")[:160])
ok("nessun [FAULT]") if "[FAULT]" not in s and "[FAULT]" not in q else no("[FAULT]")
sys.exit(esito)
PY
E=$?
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
