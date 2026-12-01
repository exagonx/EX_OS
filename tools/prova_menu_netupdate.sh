#!/bin/bash
# =============================================================================
# tools/prova_menu_netupdate.sh - a new published menu keeps the user's entries
# (voce 80, netupdate 0.046, menu_ricupera; voce 140, netupdate 0.056: the
# menu is the tree /exwin/lib/applicazioni.cfg), in QEMU
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_menu_netupdate.sh                  64 bit
#     EXOS_ARCH=i386 tools/prova_menu_netupdate.sh   32 bit
#
#   A  a disk installed from the CD; netupdate -check -yes from the
#      repository as it is (dist/netinst<_64>): the register is written;
#   -  on the disk, the published .cfg with what the user added in the
#      manager: "Prova finestre" hidden with <autostart=5> (a program that is
#      on the disk), "Sparito2" (one that is not); and NEXT TO IT the old
#      applicazioni.txt an older netupdate kept writing: "Mio orologio",
#      "Sparito", "@avvio /exwin/bin/orologio";
#   B  netupdate -check -yes from a copy of the repository whose published
#      menu is newer (one line more, so another hash: what the server
#      publishes the day the menu changes).
# Then the menu on the disk must have:
#   1. the published groups (Applicazioni with File manager);
#   2. "Mio orologio" with <autostart> (from the .txt), said by netupdate;
#   3. "Prova finestre" hidden with <autostart=5> (from the .cfg replaced);
#   4. neither "Sparito" nor "Sparito2" (their programs are not on the disk);
#   5. applicazioni.txt gone, applicazioni.txt.old there;
#   6. the check of the system (verifiche/sistema.sh): "sistema  a posto".
# Served at 10.0.2.100 by tools/prova_netupdate_http.py, as in
# tools/prova_verifiche.sh: A at /netinst, B at /nuovo/netinst.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$PWD
ARCH="${EXOS_ARCH:-x86_64}"
D="${1:-/tmp/exos-prove/menu-netupdate-$ARCH}"
rm -rf "$D"; mkdir -p "$D"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; REPO=dist/netinst_64
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA="";            REPO=dist/netinst
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
cmp -s "$REPO/file/exwin/lib/applicazioni.cfg" exwin/lib/applicazioni.cfg ||
    { echo "$REPO non ha il menu nuovo: make netinst / make ARCH=x86_64 netinst64" >&2; exit 1; }
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }

echo "=== disco installato dal CD ($ARCH) ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM \
    EXOS_QEMU=$Q EXOS_ISTANZA=mn$ARCH EXOS_SUPPORTO=cd EXOS_HD="$IMG" bash "$D/mkhd.sh" 512 > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita (vedi $D/install.log)"
    echo "=== $ok riusciti, $no no ==="; exit 1; }

# --- the two servers ------------------------------------------------------------
NOME=$(basename "$REPO")
mkdir -p "$D/srv/nuovo"
# ! LINKS, AND SYMBOLIC: /tmp is another filesystem, hard links fail there,
# and a failed cp -al leaves half a directory that cp -a then fills one
# level down (as tools/prova_verifiche.sh: rm, then cp -as)
for dove in "$D/srv/$NOME" "$D/srv/nuovo/$NOME"; do
    rm -rf "$dove"; cp -as "$RADICE/$REPO" "$dove" || exit 1
done
# B: the published menu one line longer, its line in elenco.txt and the hash
# of elenco.txt in versione.txt rewritten (new files, not the hard links)
python3 -I - "$D/srv/nuovo/$NOME" <<'PY' || exit 1
import hashlib, os, sys
r = sys.argv[1]
def nuovo(p, dati):
    os.remove(p); open(p, "wb").write(dati)
m = os.path.join(r, "file/exwin/lib/applicazioni.cfg")
dati = open(m, "rb").read() + b"# (giro B della prova: il menu pubblicato e' cambiato)\n"
nuovo(m, dati)
sha = hashlib.sha256(dati).hexdigest()
e = os.path.join(r, "elenco.txt"); righe = []
for l in open(e, "rb").read().split(b"\n"):
    c = l.split(b"\t")
    if c[0] == b"exwin/lib/applicazioni.cfg":
        c[1] = str(len(dati)).encode(); c[2] = sha.encode(); l = b"\t".join(c)
    righe.append(l)
el = b"\n".join(righe); nuovo(e, el)
# netupdate 0.050 on reads app/sistema.txt, pinned by app.txt: the same
# line there, its elimpronta and a later build, as a real publish writes
a = os.path.join(r, "app/sistema.txt"); righe = []
for l in open(a, "rb").read().split(b"\n"):
    c = l.split(b"\t")
    if c[0] == b"exwin/lib/applicazioni.cfg":
        c[1] = str(len(dati)).encode(); c[2] = sha.encode(); l = b"\t".join(c)
    righe.append(l)
al = b"\n".join(righe); nuovo(a, al)
ap = os.path.join(r, "app.txt"); out = []; blocco = b""
for l in open(ap, "rb").read().split(b"\n"):
    if l.startswith(b"["): blocco = l
    if blocco == b"[sistema]" and l.startswith(b"elimpronta"):
        l = b"elimpronta = " + hashlib.sha256(al).hexdigest().encode()
    if blocco == b"[sistema]" and l.startswith(b"build"):
        l = b"build      = " + str(int(l.split(b"=")[1]) + 1).encode()
    out.append(l)
apl = b"\n".join(out); nuovo(ap, apl)
v = os.path.join(r, "versione.txt"); out = []
for l in open(v, "rb").read().split(b"\n"):
    if l.startswith(b"elenco "): l = b"elenco    = " + hashlib.sha256(el).hexdigest().encode()
    if l.startswith(b"app "):    l = b"app       = " + hashlib.sha256(apl).hexdigest().encode()
    out.append(l)
nuovo(v, b"\n".join(out))
PY
# ! SIGNED AGAIN, as a real publish (netupdate refuses a versione.txt whose
# signature is not the system's key: tools/prova_verifiche.sh does the same)
python3 "$RADICE/tools/netinst/firma.py" firma "$D/srv/nuovo/$NOME/versione.txt" || exit 1
# the user's .cfg (the published one and two entries made in the manager),
# and the old .txt next to it
python3 -I - "$RADICE/exwin/lib/applicazioni.cfg" "$D/srv/utente.cfg" <<'PY' || exit 1
import sys
t = open(sys.argv[1]).read()
assert t.count("<hiddenprogram>\n</hiddenprogram>\n") == 1
t = t.replace("<hiddenprogram>\n</hiddenprogram>\n", "<hiddenprogram>\n"
    "  <program><programname=Prova finestre><programpath=/exwin/bin/finestreprova><autostart=5></program>\n"
    "  <program><programname=Sparito2><programpath=/exwin/bin/nonesiste2></program>\n</hiddenprogram>\n")
open(sys.argv[2], "w").write(t)
PY
{
    echo "Mio orologio | /exwin/bin/orologio"
    echo "Sparito | /exwin/bin/nonesiste"
    echo "@avvio /exwin/bin/orologio"
} > "$D/srv/vecchio.txt"
printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"
chmod +x "$D/http.sh"

EXOS_QEMU=$Q EXOS_ISTANZA=mn$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=512M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
    timeout 3600 python3 tools/qemu_drive.py "root@2" "root@6" "keymap us@3" \
    "echo tipo = HTTP > /boot/netupdate.cnf@2" "echo url = 10.0.2.100/netinst >> /boot/netupdate.cnf@2" \
    "netupdate -check -yes -noverifica@~1500" \
    "scarica http://10.0.2.100/utente.cfg /exwin/lib/applicazioni.cfg@~30" \
    "scarica http://10.0.2.100/vecchio.txt /exwin/lib/applicazioni.txt@~30" \
    "echo tipo = HTTP > /boot/netupdate.cnf@2" "echo url = 10.0.2.100/nuovo/netinst >> /boot/netupdate.cnf@2" \
    "netupdate -check -yes@~600" \
    "cat /exwin/lib/applicazioni.cfg@5" "ls /exwin/lib@3" \
    "echo FINE-MENU@2" "sync@5" > "$D/giro.log" 2>&1
tr -d '\r' < "$D/giro.log" | sed 's/\x1b\[[0-9;]*m//g' | sed -n '/^=== seriale dal prompt/,$p' > "$D/giro.txt"
T="$D/giro.txt"

sed -n '/url = 10.0.2.100\/nuovo/,/> cat \/exwin/p' "$T" > "$D/b.txt"
sed -n '/> cat \/exwin\/lib\/applicazioni.cfg/,/> echo FINE-MENU/p' "$T" > "$D/menu.txt"
grep -a "applicazioni\|come prima" "$D/b.txt" | sed 's/^/      /' | head -8
python3 -I - "$D/menu.txt" <<'PY' > "$D/giudizi.txt"
import re, sys
t = open(sys.argv[1], errors="replace").read().replace("\r", "")
# the tag on a line of its own: the header comment of the .cfg names it too
menu, nasc = (re.split(r"(?m)^[ \t]*<hiddenprogram>[ \t]*$", t, maxsplit=1) + [""])[:2]
def prog(testo, nome):
    m = re.search(r"<program>(?:(?!</program>).)*<programname=" + re.escape(nome) + r">(?:(?!</program>).)*</program>", testo, re.S)
    return m.group(0) if m else ""
a = menu.find("<submenu=Applicazioni>")
print("1", int(a >= 0 and menu.find("<programpath=/exwin/bin/filemgr>", a) > a))
print("2", int("<autostart>" in prog(t, "Mio orologio")))
print("3", int("<autostart=5>" in prog(nasc, "Prova finestre")))
print("4", int("Sparito" not in t))
print("5", int(re.search(r"applicazioni\.txt\.old", t) is not None and not re.search(r"applicazioni\.txt(?!\.old)", t)))
PY
v() { grep -q "^$1 1" "$D/giudizi.txt"; }
v 1 && si "1. i gruppi del menu pubblicato (Applicazioni con File manager)" || no "1. il menu nuovo non c'e' ($D/menu.txt)"
v 2 && grep -aq "da applicazioni.txt" "$D/b.txt" && si "2. Mio orologio dal vecchio .txt, con <autostart>, e netupdate lo dice" \
    || no "2. Mio orologio manca o senza <autostart> ($D/menu.txt, $D/b.txt)"
v 3 && si "3. Prova finestre nascosto con <autostart=5>, dal .cfg sostituito" || no "3. la scelta dell'utente nel .cfg e' persa ($D/menu.txt)"
v 4 && si "4. le voci di programmi che non ci sono non tornano" || no "4. e' tornata una voce morta ($D/menu.txt)"
v 5 && si "5. applicazioni.txt diventato applicazioni.txt.old" || no "5. applicazioni.txt ancora li' ($D/menu.txt)"
grep -aq "^  sistema *a posto" "$D/b.txt" \
    && si "6. la verifica del sistema: a posto" || no "6. la verifica del sistema non dice a posto ($D/b.txt)"
grep -a "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serialmn$ARCH.txt > /dev/null 2>&1 && no "un [FAULT] sulla seriale"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
