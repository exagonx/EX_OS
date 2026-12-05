#!/bin/bash
# =============================================================================
# tools/libreoffice-exos/prova-socket.sh - ExOffice starts again after a
# power-off (kernel 0.384, ext4.mod 0.013)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libreoffice-exos/prova-socket.sh [dir]                 64 bit
#     EXOS_ARCH=i386 tools/libreoffice-exos/prova-socket.sh [dir]  32 bit
#
# LibreOffice leaves its single-instance socket in /tmp (OSL_PIPE_*) and
# removes an orphan one only when stat() says S_IFSOCK. Kernel 0.383 wrote
# a bound socket's name as a plain file: after a power-off with ExOffice
# open, bind() said EADDRINUSE and soffice ended with 1 at every start.
#
# Starts from the disk tools/libreoffice-exos/prova-cursore.sh leaves after
# a run without CURSORE_DISCO (updated by netupdate, ExOffice installed and
# run once under the old kernel: its plain file is in /tmp):
#   boot 1, kernel 0.384: the plain file goes with the same commands as
#          netupdate's check (ls | grep, ps | grep soffice, rm), Writer
#          opens, then the machine is switched off as it is;
#   on the host: the name left in /tmp is a socket (debugfs "Type: socket");
#   boot 2: Writer opens again.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
ARCH="${EXOS_ARCH:-x86_64}"
[ -n "${EXOS_FUORI:-}" ] || EXOS_FUORI="$HOME/ex_os"
if [ "$ARCH" = x86_64 ]; then
    Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; BIT=64
else
    Q=qemu-system-i386;   EXTRA="";            BIT=32
fi
DISCO="${SOCKET_DISCO:-$EXOS_FUORI/prove/cursore-nuovo-$BIT/hd.img}"
D="${1:-/tmp/exos-prove/socket-$ARCH}"
[ -f "$DISCO" ] || { echo "manca $DISCO: prima tools/libreoffice-exos/prova-cursore.sh senza CURSORE_DISCO" >&2; exit 1; }
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"
rm -rf "$D"; mkdir -p "$D/foto"
IMG="$D/hd.img"
cp --sparse=always "$DISCO" "$IMG" || exit 1
P="$IMG?offset=1048576"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
diversi() {
    python3 - "$@" <<'PY'
import sys
def leggi(n):
    d = open(n, 'rb').read().split(maxsplit=4)
    return int(d[1]), int(d[2]), d[4]
try:
    w, h, a = leggi(sys.argv[1]); _, _, b = leggi(sys.argv[2])
except (OSError, IndexError, ValueError):
    print(0); sys.exit()
print(sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3]))
PY
}
tipi() {
    for t in $(/sbin/debugfs -R "ls /tmp" "$P" 2>/dev/null | tr ' ' '\n' | grep '^OSL_PIPE_'); do
        /sbin/debugfs -R "stat /tmp/$t" "$P" 2>/dev/null | grep -o "Type: [a-z]*"
    done
}
echo "  prima: $(tipi | tr '\n' ' ')"

giro() {
    local n=$1; shift
    local F=/tmp/exos/foto-so$n$ARCH
    rm -rf "$F"; mkdir -p "$F"
    EXOS_QEMU=$Q EXOS_ISTANZA=so$n$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=3072M EXOS_MARCA="utente:" \
    EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
        timeout 1200 python3 tools/qemu_drive.py "root@2" "root@6" "keymap us@3" "uname -a@2" \
        "$@" \
        "exwin@14" "key:alt-f5@4" "foto:$F/prima.ppm@2" "key:alt-f1@2" \
        "/exwin/app/exoffice/writer &@1" "key:alt-f5@${PAUSA_AVVIO:-240}" "foto:$F/writer.ppm@2" \
        "key:alt-f1@2" "echo FINE-SO@2" > "$D/giro$n.log" 2>&1
    for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$n-$(basename "${f%.ppm}").png" > /dev/null 2>&1; done
    tr -d '\r' < "$D/giro$n.log" | sed 's/\x1b\[[0-9;]*m//g' > "$D/giro$n.txt"
    grep -a "EX-OS exos" "$D/giro$n.txt" | head -1 | sed 's/^/  /'
    c=$(diversi "$F/prima.ppm" "$F/writer.ppm")
    [ "${c:-0}" -ge 40000 ] && si "giro $n: Writer si apre ($c punti, $D/foto/$n-writer.png)" \
        || no "giro $n: Writer non si apre ($c punti, $D/foto/$n-writer.png)"
    grep -a "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serialso$n$ARCH.txt > /dev/null 2>&1 && no "giro $n: un [FAULT] sulla seriale"
}

# boot 1: the commands of netupdate's check (tools/netinst/verifiche/sistema.sh)
giro 1 "ls /tmp | grep OSL_PIPE_@2" "ps | grep soffice@2" "rm /tmp/OSL_PIPE_*@2" "ls /tmp | grep OSL_PIPE_@2"
grep -aq "uname -a" "$D/giro1.txt" && grep -a "0\.38[4-9]\|0\.39" "$D/giro1.txt" > /dev/null \
    || no "giro 1: non gira il kernel 0.384 (vedi $D/giro1.txt)"
dopo=$(tipi)
echo "  dopo lo spegnimento: $(echo $dopo | tr '\n' ' ')"
echo "$dopo" | grep -q "Type: socket" && ! echo "$dopo" | grep -q "Type: regular" \
    && si "il nome rimasto in /tmp e' un socket" || no "in /tmp non c'e' un socket: '$dopo'"
giro 2
echo "=== $ok riusciti, $no no ($ARCH) ==="
[ $no = 0 ]
