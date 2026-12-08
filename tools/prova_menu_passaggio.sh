#!/bin/bash
# =============================================================================
# tools/prova_menu_passaggio.sh - the row of the Start menu under the pointer
# lights up as with the arrows (pm 0.037; the user, 3 December 2026: "il
# mouse dovrebbe mostrare la voce selezionata quando si sposta su ogni riga
# della tendina aperta, come avviene usando i tasti freccia")
#
#   1  Ctrl+Esc: the menu with its first row chosen - the colour of a chosen
#      row is read from that photo;
#   2  the pointer on Internet, then on Giochi: that row has the colour, the
#      first one no longer;
#   3  Strumenti opened by a click, the pointer on Terminale in the side
#      list: Terminale lit; then the down arrow: Prova font lit (the arrows go on
#      from where the pointer is).
#
#     bash tools/prova_menu_passaggio.sh [32|64] [dir]
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$(pwd)
ARCH="${EXOS_ARCH:-i386}"
[ "${1:-}" = 64 ] && { ARCH=x86_64; shift; }
[ "${1:-}" = 32 ] && shift
D="${1:-/tmp/exos-prove/passaggio-$ARCH}"
rm -rf "$D"; mkdir -p "$D"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA=""
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
T=/tmp/exos/passaggio-$ARCH
rm -rf "$T"; mkdir -p "$T"
clic() { echo "mon:mouse_button 1; mouse_button 0@${1:-3}"; }

A=("exwin@25"
   "key:ctrl-esc@2" "foto:$T/1-tasti.ppm@1"
   "punta:Internet@2" "foto:$T/2-internet.ppm@1"
   "punta:Giochi@2" "foto:$T/3-giochi.ppm@1"
   "punta:Strumenti@1" "$(clic 3)" "punta:Terminale@2" "foto:$T/4-terminale.ppm@1"
   "key:down@2" "foto:$T/5-freccia.ppm@1")
EXOS_QEMU=$Q EXOS_ISTANZA=mp$ARCH EXOS_NO_FLOPPY=1 EXOS_CDROM=$ISO EXOS_RAM=512M \
EXOS_QEMU_EXTRA="$KVM $EXTRA -nic none" \
    timeout 400 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1

echo "=== la riga sotto il puntatore ($ARCH) ==="
python3 -I - "$T" "$RADICE/tools" <<'PY'
import re, sys
d, attrezzi = sys.argv[1], sys.argv[2]
sys.path.insert(0, attrezzi)
import trova_testo
def apri(n):
    b = open("%s/%s.ppm" % (d, n), "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
    return int(m.group(1)), int(m.group(2)), b[m.end():]
def dove(foto, testo):
    w, h, p = foto
    t = trova_testo.trova(w, h, p, testo, tutti=True)
    return t[0] if t else None
# ! WHERE A ROW IS, FROM A PHOTO WHERE IT IS NOT LIT: white on blue with the
# pointer over it is not read; the menu does not move between photos
POSTI = {}
def colori(foto, testo):
    # the colours of the row's band right of the text
    w, h, p = foto
    xy = POSTI.get(testo) or dove(foto, testo)
    if xy is None:
        return None
    x, y = xy
    c = {}
    for yy in range(y + 2, y + 14):
        for xx in range(x + len(testo) * 8 + 4, min(w, x + len(testo) * 8 + 40)):
            o = (yy * w + xx) * 3
            k = bytes(p[o:o + 3])
            c[k] = c.get(k, 0) + 1
    return max(c, key=c.get)
esito = 0; ok = 0
def si(v, cosa):
    global esito, ok
    print("  [%s] %s" % ("OK" if v else "NO", cosa))
    if v: ok += 1
    else: esito = 1
try:
    f1 = apri("1-tasti")
    for t in ("Internet", "Giochi"):
        POSTI[t] = dove(f1, t)
    POSTI["Applicazioni"] = dove(apri("2-internet"), "Applicazioni")
    POSTI["Terminale"] = dove(apri("5-freccia"), "Terminale")
    POSTI["Prova font"] = dove(apri("4-terminale"), "Prova font")
    # the pointer sits on Terminale in both photos: one row (24) above Prova font
    if POSTI["Terminale"] is None and POSTI["Prova font"]:
        POSTI["Terminale"] = (POSTI["Prova font"][0], POSTI["Prova font"][1] - 24)
    # ! AND OFTEN OVER BOTH WORDS (3 December 2026: neither was read, two
    # [NO] for a menu that did the right thing): ExEditor, the row above,
    # is never under the pointer - Terminale is one row below it, Prova font two
    ed = dove(apri("4-terminale"), "ExEditor") or dove(apri("5-freccia"), "ExEditor")
    if ed:
        if POSTI["Terminale"] is None:
            POSTI["Terminale"] = (ed[0], ed[1] + 24)
        if POSTI["Prova font"] is None:
            POSTI["Prova font"] = (ed[0], ed[1] + 48)
    print("  posti: %s" % POSTI)
    acceso = colori(f1, "Applicazioni")
    spento = colori(f1, "Internet")
    print("  riga scelta %s, riga normale %s" % (acceso and acceso.hex(), spento and spento.hex()))
    si(acceso is not None and spento is not None and acceso != spento, "Ctrl+Esc: la prima riga e' accesa")
    f2 = apri("2-internet")
    si(colori(f2, "Internet") == acceso, "il puntatore su Internet la accende")
    si(colori(f2, "Applicazioni") != acceso, "... e la prima riga si spegne")
    f3 = apri("3-giochi")
    si(colori(f3, "Giochi") == acceso, "il puntatore su Giochi la accende")
    si(colori(f3, "Internet") != acceso, "... e Internet si spegne")
    f4 = apri("4-terminale")
    si(colori(f4, "Terminale") == acceso, "nell'elenco di Strumenti il puntatore accende Terminale")
    f5 = apri("5-freccia")
    si(colori(f5, "Prova font") == acceso and colori(f5, "Terminale") != acceso,
       "la freccia giu' riparte da li': Prova font")
except Exception as e:
    print("  [NO] %s" % e); esito = 1
sys.exit(esito)
PY
r=$?
grep -a "\[FAULT\]" /tmp/exos/serialmp$ARCH.txt > /dev/null 2>&1 && { echo "  [NO] un [FAULT] sulla seriale"; r=1; }
for p in "$T"/*.ppm; do
    [ -f "$p" ] || continue
    python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1 && rm -f "$p"
done
echo "  fotografie: $D"
[ $r = 0 ] && echo "=== TUTTO A POSTO ($ARCH) ===" || echo "=== QUALCOSA NON VA ($ARCH) ==="
exit $r
