#!/bin/bash
# =============================================================================
# tools/prova_acpi.sh [32|64] - /dev/acpi.mod, ACPICA in the kernel (voce 149,
# kernel 0.381)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# From the CD in QEMU, 2 processors:
#   1. the module loads ("acpi.mod 0.001: ACPICA") and the task "acpi" builds
#      the namespace ("namespace pronto", the _S5 values) - dmesg;
#   2. no ACPICA error line in dmesg;
#   3. shutdown: "spengo con acpi.mod", the machine is off, and the old way
#      never came ("non riuscito" not there, the next echo never comes);
#   4. with tools/prove/acpi-pts.asl as an SSDT: _PTS in the namespace, and
#      at power off it wrote "PTS5J" on the debug port (Sleep, Stall, a
#      SystemMemory read, Arg0 = 5).
#   (acpi = 0 in kernel.cfg keeps the old way only; it also follows when S5
#   through the module leaves the machine on)
# QEMU's emulator ports would power it off as well, which is why 3. looks for
# the module's line and for the old way's absence, not just for the end.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64; CPU="-cpu qemu64"
else
    CD=dist/exos.iso; unset EXOS_QEMU; CPU=""
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/acpi-$BIT${EXOS_ACPI_MACCHINA:+-$EXOS_ACPI_MACCHINA}
rm -rf "$D"; mkdir -p "$D" /tmp/exos
ACC="-accel tcg,thread=multi"; [ -w /dev/kvm ] && ACC="-enable-kvm"
export EXOS_ISTANZA=acpi$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM=512M
# EXOS_ACPI_MACCHINA=q35: the other DSDT of QEMU
export EXOS_QEMU_EXTRA="$CPU -smp 2 $ACC${EXOS_ACPI_MACCHINA:+ -M $EXOS_ACPI_MACCHINA}"
# THE _PTS (QEMU's DSDTs have none): tools/prove/acpi-pts.asl as an SSDT,
# writing to the debug port; iasl from $IASL, the PATH or the one built in
# cross_build (without it this part is skipped and said)
IASL="${IASL:-$(command -v iasl || true)}"
[ -n "$IASL" ] || IASL=$(ls ${EXOS_FUORI:-$HOME/ex_os}/cross_build/terze-parti/acpica*/acpica*/generate/unix/bin/iasl 2>/dev/null | head -1)
PTS=""
if [ -n "$IASL" ] && "$IASL" -p "$D/pts" tools/prove/acpi-pts.asl > "$D/iasl.txt" 2>&1 && [ -f "$D/pts.aml" ]; then
    PTS=" -acpitable file=$D/pts.aml -chardev file,id=dbg,path=$D/debugcon.txt -device isa-debugcon,iobase=0x402,chardev=dbg"
    export EXOS_QEMU_EXTRA="$EXOS_QEMU_EXTRA$PTS"
fi
SER=/tmp/exos/serialacpi$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "keymap us@3" \
    'echo ACPI-DMESG; dmesg | grep -i acpi@4' "echo ACPI-FINE@2" \
    "shutdown@40" "echo ANCORA-ACCESA@3" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
[ -n "$PTS" ] || echo "  (niente iasl: la prova di _PTS salta)"

echo "=== acpi.mod, ACPICA ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import re, sys
D = sys.argv[1]
q = open(D + "/qemu.log", "rb").read().decode("latin-1").replace("\r", "")
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
t = q + "\n" + s
esito = 0
def ok(x): print("  [OK]  " + x)
def no(x):
    global esito
    print("  [NO]  " + x); esito = 1
m = re.search(r"acpi\.mod [0-9.]+: ACPICA \d+", t)
ok("modulo caricato: " + m.group(0)) if m else no("acpi.mod non caricato (vedi %s)" % D)
m = re.search(r"namespace pronto: [^\n]*", t)
ok(m.group(0)) if m else no("namespace non pronto")
m = re.search(r"acpi\.mod [0-9.]+ pronto[^\n]*", t)
ok(m.group(0)) if m else no("il compito acpi non ha detto pronto")
e = [l for l in t.split("\n") if re.search(r"ACPI: .*(Error|Exception|AE_[A-Z_]+|non e' partito)", l)]
ok("nessun errore di ACPICA") if not e else no("errori: %s" % e[:4])
ok("spegnimento da acpi.mod") if "spengo con acpi.mod" in s else no("la riga dello spegnimento con acpi.mod manca")
ok("la vecchia strada non e' servita") if "non riuscito" not in s else no("S5 non riuscito: %s" %
    [l for l in s.split("\n") if "non riuscito" in l or "S5 scritto" in l])
ok("macchina spenta") if not re.search(r"^ANCORA-ACCESA", s + q, re.M) and "Spegnimento hardware" in s \
    else no("la macchina non si e' spenta")
ok("nessun [FAULT]") if "[FAULT]" not in t else no("[FAULT]")
import os
if os.path.exists(D + "/pts.aml"):
    m = re.search(r"_PTS (presente|assente)", t)
    ok("la SSDT di prova da' _PTS al namespace") if m and m.group(1) == "presente" else no("_PTS non nel namespace")
    dc = open(D + "/debugcon.txt", "rb").read().decode("latin-1") if os.path.exists(D + "/debugcon.txt") else ""
    ok("_PTS(5) eseguito: Sleep, Stall, memoria e porta (PTS5J)") if "PTS5J" in dc \
        else no("_PTS non ha scritto PTS5J sulla porta 0x402: %r" % dc[-80:])
sys.exit(esito)
PY
