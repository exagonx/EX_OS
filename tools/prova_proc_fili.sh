#!/bin/bash
# =============================================================================
# tools/prova_proc_fili.sh [32|64] - where a thread stands: the files
# syscall and wchan of /proc/PID/task/TID (kernel 0.377, voce 144 D17)
#
# From the CD, at the prompt:
#   1. ls /proc/$$/task/$$ lists stat, status, syscall, wchan;
#   2. cat /proc/$$/task/$$/syscall: cat is a builtin, the shell reads its
#      own file while it runs: "running";
#   3. the syscall of PIDs 2..10 (drivers, asleep in ring 3): at least one
#      with the number, 5 arguments, sp and pc in hex, pc not 0 (one cat each:
#      the shell's cat prints only its first file; no $! for a PID); PID 1 wchan: an address;
#   4. /proc/$$/task/99999/syscall does not exist; no [FAULT].
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/proc-fili-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=procfili$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM"
SER=/tmp/exos/serialprocfili$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "keymap us@3" \
    'echo FILI-LS; ls /proc/$$/task/$$@2' \
    'echo FILI-SC; cat /proc/$$/task/$$/syscall@2' \
    'echo FILI-IN@1' \
    'cat /proc/2/task/2/syscall@1' \
    'cat /proc/3/task/3/syscall@1' \
    'cat /proc/4/task/4/syscall@1' \
    'cat /proc/5/task/5/syscall@1' \
    'cat /proc/6/task/6/syscall@1' \
    'cat /proc/7/task/7/syscall@1' \
    'cat /proc/8/task/8/syscall@1' \
    'cat /proc/9/task/9/syscall@1' \
    'cat /proc/10/task/10/syscall@1' \
    'echo FILI-WC; cat /proc/1/task/1/wchan@2' \
    'cat /proc/$$/task/99999/syscall@2' "echo FINE-FILI@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== /proc/PID/task/TID/syscall e wchan ($BIT bit) ==="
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
    i = q.rfind(segno + "\n")
    return q[i + len(segno) + 1:i + 600] if i >= 0 else ""
ls = dopo("FILI-LS")
ok("ls: syscall e wchan ci sono") if "syscall" in ls and "wchan" in ls else no("ls: %r" % ls[:200])
ok("syscall della shell che legge: running") if re.search(r"^running$", dopo("FILI-SC"), re.M) \
    else no("syscall della shell: %r" % dopo("FILI-SC")[:120])
t = q[q.rfind("\nFILI-IN\n"):]
t = t[:max(t.find("FILI-WC"), 0)]
v = [m for m in re.finditer(r"^(\d+) ((?:0x[0-9a-f]+ ){5})0x([0-9a-f]+) 0x([0-9a-f]+)$", t, re.M)
     if int(m.group(4), 16) != 0]
print("  syscall dei driver: %s" % ([m.group(0) for m in v][:4] or repr(t[:200])))
ok("syscall: %d fili fermi in una chiamata (es. %s, pc 0x%s)" % (len(v), v[0].group(1), v[0].group(4))) \
    if v else no("syscall dei driver")
ok("una riga col frame finto (sp 0x200, pc 0) non c'e' piu'") if not re.search(r"^-1 0x200 0x0$", t, re.M) \
    else no("ancora -1 0x200 0x0")
m = re.search(r"^0x[0-9a-f]+$", dopo("FILI-WC"), re.M)
ok("wchan: %s" % m.group(0)) if m else no("wchan: %r" % dopo("FILI-WC")[:80])
ok("un filo che non c'e': nessun file") if re.search(r"task/99999/syscall.*\n\s*.*(non trovato|non c'e'|No such)", q) \
    else no("task/99999")
ok("nessun [FAULT]") if "[FAULT]" not in s and "[FAULT]" not in q else no("[FAULT]")
sys.exit(esito)
PY
E=$?
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
