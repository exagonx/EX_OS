#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_ambiente.sh [32|64] - /boot/ambiente.cfg and ~/.ambiente reach
# every session (voce 170: login 0.010, accesso 0.005, exos_ambiente.h)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     bash tools/prova_ambiente.sh 32
#     bash tools/prova_ambiente.sh 64
#
# On a copy of an installed disk with mario/mario (AMBIENTE_DISCO, by default
# the one of tools/prova_cursore_accesso.sh), with the login and accesso
# just built and a /boot/ambiente.cfg that tries every rule:
#   1. the graphical login: mario enters, Avvio > Strumenti > Terminale (a
#      program started by pm), `env` into ~/env-scrivania.txt:
#      the system's variables, ~/.ambiente's on top, $PATH expanded, quotes
#      taken away, '...' literal, $(...) not run;
#   2. the text login (Esc on the logo), with ~/.ambiente made a LINK to a
#      root file: the system's variables, nothing from the link (login reads
#      the user's file as root: a link would hand root's files to the user).
# The files are read back from the disk image with debugfs.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; B=$EXOS_FUORI/build-64
else
    Q=qemu-system-i386;   EXTRA="";            B=$EXOS_FUORI/build
fi
DISCO="${AMBIENTE_DISCO:-$EXOS_FUORI/prove/cursore-prima-$BIT/hd.img}"
[ -f "$DISCO" ] || { echo "manca $DISCO (un disco installato con l'utente mario)" >&2; exit 1; }
for f in "$B/bin/login" "$B/exwin/bin/accesso"; do
    [ -f "$f" ] || { echo "manca $f: prima make login accesso (32) / tools/costruisci-utente64.sh (64)" >&2; exit 1; }
done
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"
D=/tmp/exos-prove/ambiente-$BIT
rm -rf "$D"; mkdir -p "$D"
IMG="$D/hd.img"
cp --sparse=always "$DISCO" "$IMG" || exit 1
P="$IMG?offset=1048576"     # the first partition at sector 2048 (tools/mkhd.sh)

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }

# metti HOST_FILE DISK_PATH MODE [UID]
metti() {
    /sbin/debugfs -w -R "rm $2" "$P" > /dev/null 2>&1
    { printf 'write %s %s\nsif %s mode %s\n' "$1" "$2" "$2" "$3"
      [ -n "${4:-}" ] && printf 'sif %s uid %s\nsif %s gid %s\n' "$2" "$4" "$2" "$4"; } |
        /sbin/debugfs -w -f - "$P" >> "$D/metti.log" 2>&1
    /sbin/debugfs -R "stat $2" "$P" 2>/dev/null | grep -q "Size: $(stat -c %s "$1")" ||
        { echo "$2 non scritto sul disco ($D/metti.log)" >&2; exit 1; }
}
metti "$B/bin/login" /bin/login 0100755
# ! THE KERNEL STARTS /rdboot/bin/login, the copy inside /boot/rdboot.lz4
# (@RDBOOT), not /bin/login: the first run passed on the desktop (accesso is
# on the disk) and failed at the console. The disk's own rdboot is opened,
# given the new login (static: no library of the newer system) and closed;
# a whole new rdboot would bring a libc newer than the disk's kernel.
/sbin/debugfs -R "dump /boot/rdboot.lz4 $D/rdboot-vecchio.lz4" "$P" > /dev/null 2>&1
python3 tools/lz4exos.py -d "$D/rdboot-vecchio.lz4" "$D/rdboot.img" > "$D/rdboot.log" 2>&1 ||
    { echo "rdboot del disco non si apre ($D/rdboot.log)" >&2; exit 1; }
/sbin/debugfs -w -R "rm /rdboot/bin/login" "$D/rdboot.img" > /dev/null 2>&1
# ! ROOM FOR IT: the new login is 13 KB bigger (static, today's libc) and the
# rdboot must not outgrow its blocks (below). fdprova (the floppy's test
# program), stack and hwinfo (diagnostics) and testo leave THIS COPY's rdboot;
# their blocks are zeroed further down. (hwinfo since 9 December: the libc
# of D29 made login 1.8 KB too big for the 64-bit disk's blocks.)
for x in fdprova stack hwinfo testo; do /sbin/debugfs -w -R "rm /rdboot/bin/$x" "$D/rdboot.img" > /dev/null 2>&1; done
printf 'write %s /rdboot/bin/login\nsif /rdboot/bin/login mode 0100755\n' "$B/bin/login" |
    /sbin/debugfs -w -f - "$D/rdboot.img" >> "$D/rdboot.log" 2>&1
/sbin/debugfs -R "stat /rdboot/bin/login" "$D/rdboot.img" 2>/dev/null | grep -q "Size: $(stat -c %s "$B/bin/login")" ||
    { echo "login non entra nel rdboot ($D/rdboot.log)" >&2; exit 1; }
# the free blocks zeroed (the removed programs' bytes would still be there)
python3 - "$D/rdboot.img" "$(/sbin/dumpe2fs "$D/rdboot.img" 2>/dev/null)" <<'PY' || exit 1
import re, sys
img, info = sys.argv[1], sys.argv[2]
bs = int(re.search(r"^Block size:\s*(\d+)", info, re.M).group(1))
with open(img, "r+b") as f:
    for riga in re.findall(r"^\s*Free blocks: (.*)$", info, re.M):
        for pezzo in filter(None, (x.strip() for x in riga.split(","))):
            a, _, b = pezzo.partition("-")
            a = int(a); b = int(b or a)
            f.seek(a * bs); f.write(bytes((b - a + 1) * bs))
PY
python3 tools/lz4exos.py "$D/rdboot.img" "$D/rdboot.lz4" >> "$D/rdboot.log" 2>&1 || { echo "rdboot non si richiude" >&2; exit 1; }
# ! IN THE SAME BLOCKS: Stage 2 reads rdboot.lz4 through the sector map
# bootinstall wrote (RDMAPPA), so a rewritten file would not boot. The new
# one goes over the old one's own blocks; the header says its length, the
# tail of the old file stays unread.
# ! LOGICAL BLOCK BY LOGICAL BLOCK (bmap): `debugfs blocks` lists the ext2
# indirect blocks too, and the first try wrote over the 13th - an index
BS=$(/sbin/debugfs -R stats "$P" 2>/dev/null | sed -n 's/^Block size: *//p')
VS=$(stat -c %s "$D/rdboot-vecchio.lz4")
NB=$(( (VS + BS - 1) / BS ))
seq 0 $((NB - 1)) | sed 's|^|bmap /boot/rdboot.lz4 |' | /sbin/debugfs -f - "$P" 2>/dev/null |
    grep -v '^debugfs' > "$D/rdboot-blocchi.txt"
[ "$(wc -l < "$D/rdboot-blocchi.txt")" = "$NB" ] || { echo "bmap: $(wc -l < "$D/rdboot-blocchi.txt") blocchi su $NB" >&2; exit 1; }
[ "$(stat -c %s "$D/rdboot.lz4")" -le $((NB * BS)) ] ||
    { echo "il rdboot nuovo e' piu' grande del vecchio: non sta nei suoi blocchi" >&2; exit 1; }
python3 - "$IMG" "$D/rdboot.lz4" "$(cat "$D/rdboot-blocchi.txt")" "$BS" <<'PY' || exit 1
import sys
img, nuovo, blocchi, bs = sys.argv[1], open(sys.argv[2], 'rb').read(), [int(b) for b in sys.argv[3].split()], int(sys.argv[4])
if len(blocchi) * bs < len(nuovo):
    sys.exit("pochi blocchi")
with open(img, 'r+b') as f:
    for i in range(0, len(nuovo), bs):
        f.seek(1048576 + blocchi[i // bs] * bs)
        f.write(nuovo[i:i + bs])
PY
/sbin/debugfs -R "dump /boot/rdboot.lz4 $D/rdboot-scritto.lz4" "$P" > /dev/null 2>&1
cmp -n "$(stat -c %s "$D/rdboot.lz4")" "$D/rdboot.lz4" "$D/rdboot-scritto.lz4" ||
    { echo "rdboot.lz4 non scritto nei suoi blocchi" >&2; exit 1; }
echo "  login nuovo nel rdboot del disco (stessi blocchi)"
metti "$B/exwin/bin/accesso" /exwin/bin/accesso 0100755
# ! accesso is on /lib/ld-exos.so, and the build's accesso wants the build's
# libc: since D44 (9 December) it calls __exos_waitpid_u, and on the older
# installed disk "accesso: __exos_waitpid_u: undefined symbol" left only the
# text login (found 14 December). The libc keeps the old names: the disk's
# other programs run on it as before.
metti "$B/lib/ld-exos.so" /lib/ld-exos.so 0100755
cat > "$D/ambiente.cfg" <<'FINE'
# voce 170, tools/prova_ambiente.sh
PROVA_SISTEMA=uno
PROVA_VINCE=sistema
export PROVA_EXPORT="con le virgolette"
PROVA_PATH=$PATH:/prova
PROVA_GRAFFE=${PROVA_SISTEMA}due
PROVA_LETTERALE='$PATH'
PROVA_COMANDO=$(echo eseguito)
  # an indented comment
non e' una riga
9NOME=no
FINE
metti "$D/ambiente.cfg" /boot/ambiente.cfg 0100644
printf 'PROVA_VINCE=utente\r\nPROVA_UTENTE=mario\r\n' > "$D/ambiente-mario"
metti "$D/ambiente-mario" /home/mario/.ambiente 0100644 1000
printf 'PROVA_SEGRETO=si\n' > "$D/segreto"
metti "$D/segreto" /boot/segreto.cfg 0100600 0

# --- 1. the graphical login --------------------------------------------------
clic() { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
IST=amb$BIT
SER=/tmp/exos/serial$IST.txt; rm -f "$SER"
A=("aspetta:la finestra dell'accesso@120" "mario@n1" "key:tab@1" "mario@n1" "key:ret@20"
   "punta:Avvio@1" "$(clic 3)" "punta:Strumenti@1" "$(clic 3)" "punta:Terminale@1" "$(clic 8)"
   "keymap us@3"
   "env > /home/mario/env-scrivania.txt@3"
   "sync@4")
EXOS_LOGO=1 EXOS_QEMU=$Q EXOS_ISTANZA=$IST EXOS_NO_FLOPPY=1 EXOS_RAM=1024M EXOS_MARCA="LOGO: acceso" \
EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 600 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu1.log" 2>&1
/sbin/debugfs -R "cat /home/mario/env-scrivania.txt" "$P" 2>/dev/null | tr -d '\r' > "$D/env-scrivania.txt"

# --- 2. the text login, ~/.ambiente a link to a root file ---------------------
/sbin/debugfs -w -R "rm /home/mario/.ambiente" "$P" > /dev/null 2>&1
/sbin/debugfs -w -R "symlink /home/mario/.ambiente /boot/segreto.cfg" "$P" > /dev/null 2>&1
/sbin/debugfs -w -f - "$P" > /dev/null 2>&1 <<'FINE'
sif /home/mario/.ambiente uid 1000
sif /home/mario/.ambiente gid 1000
FINE
/sbin/debugfs -R "stat /home/mario/.ambiente" "$P" 2>/dev/null | grep -q "Type: symlink" ||
    { echo "~/.ambiente non e' diventato un collegamento" >&2; exit 1; }
IST=amc$BIT
B2=("mario@2" "mario@6" "keymap us@3"
    "env > /home/mario/env-console.txt@3" "sync@4")
EXOS_QEMU=$Q EXOS_ISTANZA=$IST EXOS_NO_FLOPPY=1 EXOS_RAM=1024M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 600 python3 tools/qemu_drive.py "${B2[@]}" > "$D/qemu2.log" 2>&1
/sbin/debugfs -R "cat /home/mario/env-console.txt" "$P" 2>/dev/null | tr -d '\r' > "$D/env-console.txt"

echo "=== Il file d'ambiente ($BIT bit) ==="
S=$D/env-scrivania.txt; C=$D/env-console.txt
c() { grep -qx "$2" "$1"; }
if [ -s "$S" ]; then
    c "$S" "PROVA_SISTEMA=uno" && si "scrivania: la variabile di /boot/ambiente.cfg arriva al Terminale del menu" \
        || no "scrivania: PROVA_SISTEMA manca ($S)"
    c "$S" "PROVA_VINCE=utente" && c "$S" "PROVA_UTENTE=mario" && si "scrivania: ~/.ambiente letto dopo, vince lui (anche con CR LF)" \
        || no "scrivania: ~/.ambiente non letto o non vince ($(grep PROVA_VINCE "$S"))"
    c "$S" "PROVA_EXPORT=con le virgolette" && si "export e le virgolette tolte" || no "export/virgolette ($(grep PROVA_EXPORT "$S"))"
    p=$(sed -n 's/^PROVA_PATH=//p' "$S")
    case "$p" in /*:/prova) si "\$PATH espanso: $p" ;; *) no "\$PATH non espanso: '$p'" ;; esac
    c "$S" "PROVA_GRAFFE=unodue" && si "\${NOME} espanso" || no "\${NOME} ($(grep PROVA_GRAFFE "$S"))"
    c "$S" 'PROVA_LETTERALE=$PATH' && si "'...' resta letterale" || no "'...' ($(grep PROVA_LETTERALE "$S"))"
    c "$S" 'PROVA_COMANDO=$(echo eseguito)' && si "\$(...) non si esegue: resta testo" \
        || no "\$(...): $(grep PROVA_COMANDO "$S")"
    grep -q "^9NOME\|^non e'" "$S" && no "una riga sbagliata e' entrata" || si "le righe sbagliate restano fuori"
else
    no "scrivania: nessun $S (accesso, menu o terminale: vedi $D/qemu1.log)"
fi
if [ -s "$C" ]; then
    c "$C" "PROVA_SISTEMA=uno" && si "console: la variabile di /boot/ambiente.cfg dopo login" || no "console: PROVA_SISTEMA manca ($C)"
    grep -q "PROVA_SEGRETO" "$C" && no "console: ~/.ambiente collegato a un file di root e' stato letto!" \
        || si "console: ~/.ambiente che e' un collegamento non si legge (il file di root resta suo)"
    c "$C" "PROVA_VINCE=sistema" && si "console: senza il file dell'utente vale quello del sistema" || no "console: PROVA_VINCE ($(grep PROVA_VINCE "$C"))"
else
    no "console: nessun $C (vedi $D/qemu2.log)"
fi
grep -a "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serialamb$BIT.txt /tmp/exos/serialamc$BIT.txt > /dev/null 2>&1 \
    && no "un [FAULT] sulla seriale" || si "nessun [FAULT]"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
