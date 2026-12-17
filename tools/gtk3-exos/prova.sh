#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/gtk3-exos/prova.sh - a GTK 3 program in ExWin, inside QEMU (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gtk3-exos/prova.sh [32|64]      64 by default
#
# Run after tools/gtk3-exos/costruisci.sh. tools/gtk3-exos/ciaogtk.c is built
# against the sysroot's GTK, and goes on an ext2 disk with every .so it needs,
# the DejaVu fonts and a fonts.conf for them. In QEMU, from the CD: ExWin
# starts, then ciaogtk. The pointer clicks where its widgets are (GtkFixed,
# the window at 100,100), the keyboard types. What is [OK]:
#   - GTK-PRONTO: GDK's ExWin backend made a window and GTK painted it;
#   - the screenshot after it differs from the empty desktop (surface ->
#     zone -> WIN_MSG_AGGIORNA);
#   - GTK-TESTO ciao: a click on the line edit, the keys, Enter;
#   - GTK-CLIC: the button;
#   - F9 (voce 168): gtk_window_maximize through wserver's WIN_MSG_MASSIMIZZA,
#     GTK-MASSIMA 1 at the work area's size, F9 again: GTK-MASSIMA 0 at the
#     size it had;
#   - the clipboard: appuntiprova puts "dafuori", Ctrl+A Ctrl+V in the line
#     edit takes it, then "x" and Ctrl+A Ctrl+C give "dafuorix" back to the
#     server, and appuntiprova shows it;
#   - GTK-MENU and a screenshot with the menu open (a WIN_ST_COMPARSA
#     window), then GTK-ESCI from its item;
#   - no [FAULT] or PANIC.
#
# ! THE LIBC OF TODAY GOES ON THE DISK: GLib calls what came into the libc
# for it (memmem, getresuid, eventfd...). The shared libc of EX-OS IS the
# interpreter, /lib/ld-exos.so: until the new one is in the system, ciaogtk
# is linked with /disk/lib/ld-exos.so as its interpreter, the one the GTK
# build made (lib_libc_di_oggi). GPROVA_LIBC=dir takes another one.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"
        export EXOS_QEMU=qemu-system-x86_64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross;   CD="$PWD/dist/exos.iso";   CPU="-cpu pentium3" ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
I="$CROSS/$T/include"; L="$CROSS/$T/lib"
LC="${GPROVA_LIBC:-$TC/costruzione-gtk3/exos$BIT/libc}"
[ -f "$L/libgtk-3.so.0" ] || { echo "manca $L/libgtk-3.so.0: prima tools/gtk3-exos/costruisci.sh $BIT" >&2; exit 1; }
[ -f "$LC/ld-exos.so" ] || { echo "manca $LC/ld-exos.so (la libc di oggi della costruzione di GTK)" >&2; exit 1; }
FONTI="$TC/qt5-exos$BIT/exos/qt5/lib/fonts"
[ -d "$FONTI" ] || { echo "mancano i caratteri DejaVu in $FONTI (tools/qt5-exos)" >&2; exit 1; }
D="$TC/$MACCHINA/prova-gtk$BIT"
S="$D/disco"
rm -rf "${D:?}"; mkdir -p "$S/casa" "$S/tmp/fc" "$S/lib" "$S/fonts" "$D/foto"

# --- the program --------------------------------------------------------------
"$CROSS/bin/$T-gcc" -O2 -D__unix__ -DEXOS_SOLO_POSIX -isystem "$LC/include" \
    -I"$I/gtk-3.0" -I"$I/glib-2.0" -I"$I/pango-1.0" -I"$I/harfbuzz" -I"$I/cairo" \
    -I"$I/freetype2" -I"$I/fribidi" -I"$I/gdk-pixbuf-2.0" -I"$I/atk-1.0" \
    tools/gtk3-exos/ciaogtk.c -o "$S/ciaogtk" -L"$LC" \
    -lgtk-3 -lgdk-3 -lpangocairo-1.0 -lpango-1.0 -lcairo -lgdk_pixbuf-2.0 \
    -lgobject-2.0 -lglib-2.0 -Wl,-rpath-link,"$L" -Wl,--dynamic-linker=/disk/lib/ld-exos.so \
    || { echo "  [NO] ciaogtk non si compila"; exit 1; }
# the desktop's clipboard from another process (wserver keeps it)
"$CROSS/bin/$T-gcc" -O2 -isystem "$LC/include" -Idrivers/wserver tools/prove/appuntiprova.c \
    -o "$S/appuntiprova" -L"$LC" -Wl,--dynamic-linker=/disk/lib/ld-exos.so \
    || { echo "  [NO] appuntiprova non si compila"; exit 1; }

# --- the icon themes and the SVG loader (voce 171) -----------------------------
# hicolor and Adwaita in /disk/share/icons (XDG_DATA_DIRS); at 64 bit
# librsvg's gdk-pixbuf loader with a loaders.cache naming /disk
for t in hicolor-icon-theme adwaita-icon-theme; do
    [ -d "$TC/$t-exos$BIT/exos/share/icons" ] || { echo "manca $t a $BIT bit: tools/$t-exos/costruisci.sh $BIT" >&2; exit 1; }
    mkdir -p "$S/share"; cp -r "$TC/$t-exos$BIT/exos/share/icons" "$S/share/"
done
# ! AND THE MIME DATABASE: gdk-pixbuf tells PNG from SVG through GIO's
# sniffing (GDK_PIXBUF_USE_GIO_MIME), and XDG_DATA_DIRS=/disk/share hides
# /exos/share/mime - without it even a PNG is "Unrecognized image file format"
M=$TC/shared-mime-info-exos$BIT/exos/share/mime
[ -f "$M/mime.cache" ] || { echo "manca $M/mime.cache: tools/shared-mime-info-exos/costruisci.sh $BIT" >&2; exit 1; }
cp -r "$M" "$S/share/"
PIXL=""
PL=$TC/librsvg-exos$BIT/exos/lib/gdk-pixbuf-2.0/2.10.0
if [ -f "$PL/loaders/libpixbufloader_svg.so" ]; then
    mkdir -p "$S/pixbuf"
    cp "$PL/loaders/libpixbufloader_svg.so" "$S/pixbuf/"
    sed 's|/exos/lib/gdk-pixbuf-2.0/2.10.0/loaders/|/disk/pixbuf/|' "$PL/loaders.cache" > "$S/pixbuf/loaders.cache"
    PIXL="$S/pixbuf/libpixbufloader_svg.so"
elif [ "$BIT" = 64 ]; then
    echo "manca il caricatore SVG a 64 bit: tools/librsvg-exos/costruisci.sh 64" >&2; exit 1
fi

# --- what it needs ------------------------------------------------------------
python3 - "$CROSS/bin/$T-readelf" "$S" "$L" "$S/lib" $PIXL <<'PY'
# every DT_NEEDED from the program down, from the sysroot to /disk/lib
import os, re, shutil, subprocess, sys
readelf, disco, sysroot, dest = sys.argv[1:5]
da_fare = [disco + "/ciaogtk"] + sys.argv[5:]
visti, mancano = set(), set()
while da_fare:
    f = da_fare.pop()
    d = subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in ("libc.so", "ld-exos.so"):
            continue
        visti.add(n)
        p = os.path.join(sysroot, n)
        if os.path.exists(p):
            shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p)
        else:
            mancano.add(n)
print("  librerie: %s" % " ".join(sorted(visti)))
if mancano:
    print("  [NO] non trovate: %s" % " ".join(sorted(mancano))); sys.exit(1)
PY
[ $? = 0 ] || exit 1
cp "$LC/ld-exos.so" "$S/lib/"
cp "$FONTI"/*.ttf "$S/fonts/" 2>/dev/null
cat > "$S/fonts.conf" <<'FINE'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
  <dir>/disk/fonts</dir>
  <cachedir>/disk/tmp/fc</cachedir>
  <alias><family>sans-serif</family><prefer><family>DejaVu Sans</family></prefer></alias>
  <alias><family>monospace</family><prefer><family>DejaVu Sans Mono</family></prefer></alias>
</fontconfig>
FINE

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 32 ))
IMG="$D/hd.img"; PART="$D/part.img"
/sbin/mke2fs -q -t ext2 -b 4096 -L gtk -d "$S" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=gtk$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-2048M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialgtk$BIT.txt; rm -f "$SER"
F=/tmp/exos/foto-gtk$BIT; rm -rf "$F"; mkdir -p "$F"
{
    echo "mount hd0p1 /disk@5"
    echo "echo attendo la fine dei lavori di avvio@25"
    echo "export HOME=/disk/casa@1"
    echo "export TMPDIR=/disk/tmp@1"
    echo "export XDG_CACHE_HOME=/disk/tmp@1"
    echo "export LD_LIBRARY_PATH=/disk/lib@1"
    echo "export FONTCONFIG_FILE=/disk/fonts.conf@1"
    echo "export LANG=C.UTF-8@1"
    echo "export XDG_DATA_DIRS=/disk/share@1"
    [ -n "$PIXL" ] && echo "export GDK_PIXBUF_MODULE_FILE=/disk/pixbuf/loaders.cache@1"
    echo "export GDK_EXWIN_DEBUG=${GDK_EXWIN_DEBUG:-0}@1"   # 1: the events, on the serial line
    for v in ${GTK_AMBIENTE:-}; do echo "export $v@1"; done
    # (voce 184) the desktop at 1024x768 through bga's service: later
    # bga.drv -ferma takes it back to 800x600 with the window open
    if [ "${SCHERMO:-1}" = 1 ]; then
        echo "bga.drv -modo 1024x768@4"
        echo "bga.drv -servizio &@3"
    fi
    echo "exwin@14"
    echo "key:alt-f5@4"
    echo "foto:$F/fondo.ppm@2"
    echo "key:alt-f1@2"
    echo "/disk/appuntiprova scrivi dafuori@2"
    echo "echo MISURA-GTK; /disk/ciaogtk &@1"
    [ "${MISURA:-0}" != 1 ] || echo "prendi:PG=MISURA-GTK[\\s\\S]*?\\[\\d+\\] (\\d+)@5"
    echo "key:alt-f5@${PAUSA_AVVIO:-40}"
    echo "foto:$F/finestra.ppm@2"
    # (voce 182) MISURA=1: the processor time of the program and of wserver
    # from /proc (utime, stime in ticks of 10 ms): still for 10 s, then 40
    # pointer moves over the window
    if [ "${MISURA:-0}" = 1 ]; then
        echo "key:alt-f1@2"
        echo "ps@2"
        echo "prendi:PW=[\\r\\n](\\d+) +\\d+ +\\S+ +\\S+ +\\d+ +\\S+ +\\S*wserver@3"
        echo "key:alt-f5@2"
        echo "key:alt-f1@1"
        echo "echo MIS-A; cat /proc/{PG}/stat; cat /proc/{PW}/stat; echo FINE-MIS@1"
        echo "key:alt-f5@10"
        echo "key:alt-f1@1"
        echo "echo MIS-B; cat /proc/{PG}/stat; cat /proc/{PW}/stat; echo FINE-MIS@1"
        echo "key:alt-f5@2"
        echo "vai:150,150@1"
        for i in $(seq 1 20); do echo "mon:mouse_move 10 2@0"; echo "mon:mouse_move -10 -2@0"; done
        echo "key:alt-f1@2"
        echo "echo MIS-C; cat /proc/{PG}/stat; cat /proc/{PW}/stat; echo FINE-MIS@1"
        echo "key:alt-f5@2"
    fi
    # the line edit (10,40 200x30 in the window at 100,100): a click, the keys
    echo "vai:210,155@1"
    echo "mon:mouse_button 1;mouse_button 0@2"
    echo "key:c,i,a,o,ret@3"
    # the clipboard: paste what another process put there, then copy back
    echo "key:ctrl-a@1"
    echo "key:ctrl-v@3"
    echo "key:x,ret@3"
    echo "key:ctrl-a@1"
    echo "key:ctrl-c@3"
    # the button (10,100 150x40)
    echo "vai:185,220@1"
    echo "mon:mouse_button 1;mouse_button 0@3"
    # (voce 168) F9: gtk_window_maximize, done by the server; F9 again puts
    # it back where it was - the menu clicks below find it there
    echo "key:f9@5"
    echo "foto:$F/massima.ppm@2"
    echo "key:f9@5"
    # (voce 184) the screen changes mode under the window: WIN_EV_SCHERMO,
    # GDK's monitor at the new size (GTK-SCHERMO 800x600)
    if [ "${SCHERMO:-1}" = 1 ]; then
        echo "key:alt-f1@2"
        echo "bga.drv -ferma@12"
        echo "key:alt-f5@4"
        echo "foto:$F/schermo.ppm@2"
    fi
    # the menu "File" at the top left of the window, then its item
    echo "vai:300,112@1"
    for i in $(seq 1 18); do echo "mon:mouse_move -10 0@0"; done
    echo "mon:mouse_move -5 0@1"
    echo "mon:mouse_button 1;mouse_button 0@3"
    echo "foto:$F/menu.ppm@2"
    echo "mon:mouse_move 10 10@0"
    echo "mon:mouse_move 5 16@1"
    echo "mon:mouse_button 1;mouse_button 0@4"
    echo "foto:$F/dopo.ppm@2"
    echo "key:alt-f1@2"
    echo "/disk/appuntiprova mostra@3"
    echo "echo FINE-GTK@2"
} > "$D/passi.txt"
mapfile -t A < "$D/passi.txt"
timeout "${ATTESA:-900}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
diversi() {     # part of the screen that differs: per cent, or per $3 (1000)
    python3 - "$1" "$2" "${3:-100}" <<'PY'
import sys
def pixel(n):
    return open(n, 'rb').read().split(maxsplit=4)[4]
try:
    a, b = pixel(sys.argv[1]), pixel(sys.argv[2])
except (OSError, IndexError):
    print(0); sys.exit()
n = min(len(a), len(b)) // 3
print(sum(1 for i in range(0, n, 5) if a[3 * i:3 * i + 3] != b[3 * i:3 * i + 3]) * 5 * int(sys.argv[3]) // max(n, 1))
PY
}
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1; done
grep -aq "GTK-PRONTO" "$D/seriale.txt" && si "GTK parte, GDK fa la finestra in ExWin: $(grep -a -m1 GTK-PRONTO "$D/seriale.txt")" \
    || no "GTK-PRONTO non c'e' ($D/seriale.txt)"
c=$(diversi "$F/fondo.ppm" "$F/finestra.ppm")
[ "${c:-0}" -ge 3 ] && si "la finestra e' disegnata: $c% dello schermo cambiato ($D/foto/finestra.png)" \
    || no "la finestra non si vede: ${c:-0}% cambiato ($D/foto/finestra.png)"
grep -aq "GTK-TESTO ciao" "$D/seriale.txt" && si "la tastiera scrive nella riga (GTK-TESTO ciao)" || no "GTK-TESTO ciao non c'e'"
grep -aq "GTK-CLIC" "$D/seriale.txt" && si "il clic sul bottone (GTK-CLIC)" || no "GTK-CLIC non c'e'"
# (voce 168) maximized by the server to the work area, then the size before
python3 - "$D/seriale.txt" <<'PY' && si "F9: massimizzata dal server e rimessa com'era ($(grep -a GTK-MASSIMA "$D/seriale.txt" | tr '\n' ' '))" \
    || no "F9: massimizza/ripristina non va ($(grep -a 'GTK-PRONTO\|GTK-MASSIMA' "$D/seriale.txt" | tr '\n' ' '))"
import re, sys
s = open(sys.argv[1], "rb").read().decode("latin-1")
p = re.search(r"GTK-PRONTO (\d+)x(\d+)", s)
m = re.findall(r"GTK-MASSIMA (\d) (\d+)x(\d+)", s)
grande = [x for x in m if x[0] == "1" and int(x[1]) >= 700 and int(x[2]) >= 450]
dopo = [x for x in m[m.index(grande[0]) + 1:] if x[0] == "0"] if grande else []
sys.exit(0 if p and grande and dopo and (dopo[-1][1], dopo[-1][2]) == (p.group(1), p.group(2)) else 1)
PY
# a one-item menu is about 100x25: half of one per cent of 800x600, so per mille
c=$(diversi "$F/finestra.ppm" "$F/menu.ppm" 1000)
grep -aq "GTK-MENU" "$D/seriale.txt" && [ "${c:-0}" -ge 2 ] && si "il menu si apre ($c per mille cambiato, $D/foto/menu.png)" \
    || no "il menu non si apre (GTK-MENU $(grep -ac GTK-MENU "$D/seriale.txt"), ${c:-0} per mille cambiato)"
grep -aq "GTK-TESTO dafuorix" "$D/seriale.txt" && si "incolla da un altro processo (GTK-TESTO dafuorix)" \
    || no "l'incolla non porta il testo di appuntiprova ($(grep -a GTK-TESTO "$D/seriale.txt" | tail -1))"
grep -aq "APPU TESTO dafuorix" "$D/seriale.txt" && si "copia verso il server (APPU TESTO dafuorix)" \
    || no "la copia non arriva agli appunti del server ($(grep -a "APPU" "$D/seriale.txt" | tail -1))"
grep -aq "GTK-ESCI" "$D/seriale.txt" && si "la voce Esci del menu chiude il programma (GTK-ESCI)" || no "GTK-ESCI non c'e'"
# the icon themes (voce 171): a PNG of Adwaita always, a -symbolic SVG only
# with librsvg's loader (64 bit; at 32 GTK 3 has no SVG until Rust, voce 159)
grep -aq "GTK-ICONA folder 16x16" "$D/seriale.txt" && si "un'icona di Adwaita (GTK-ICONA folder 16x16)" \
    || no "nessuna icona di Adwaita ($(grep -a "GTK-ICONA folder" "$D/seriale.txt" | head -1))"
if [ -n "$PIXL" ]; then
    grep -aq "GTK-ICONA edit-find-symbolic 16x16" "$D/seriale.txt" && si "un'icona SVG con il caricatore di librsvg (GTK-ICONA edit-find-symbolic 16x16)" \
        || no "l'icona SVG non si carica ($(grep -a "GTK-ICONA edit-find" "$D/seriale.txt" | head -1))"
fi
grep -aq "Could not find the icon\|was not found either" "$D/seriale.txt" "$D/qemu.log" 2>/dev/null \
    && no "GTK non trova un'icona: $(grep -ah "Could not find the icon\|was not found either" "$D/seriale.txt" "$D/qemu.log" | head -1)" \
    || si "nessun \"Could not find the icon\""
if [ "${SCHERMO:-1}" = 1 ]; then
    grep -aq "GTK-SCHERMO 800x600" "$D/seriale.txt" && si "lo schermo cambia sotto la finestra: GDK lo sa (GTK-SCHERMO 800x600)" \
        || no "GDK non sa del cambio di schermo ($(grep -a 'GTK-SCHERMO\|bga:' "$D/seriale.txt" | tr '\n' ' '))"
fi
if [ "${MISURA:-0}" = 1 ]; then
    python3 - "$D/seriale.txt" <<'PY'
import re, sys
s = open(sys.argv[1], "rb").read().decode("latin-1")
def tempi(nome):
    i = s.find(nome + "\n")
    j = s.find("FINE-MIS", i)
    t = []
    for r in s[i:j].splitlines():
        c = r.split(") ")
        if len(c) == 2:
            f = c[1].split()
            t.append((r.split(" (")[1].split(")")[0], int(f[11]), int(f[12])))
    return t
a, b, c = tempi("MIS-A"), tempi("MIS-B"), tempi("MIS-C")
if len(a) == len(b) == len(c) == 2:
    for k in range(2):
        print("  MISURA %-10s fermo 10 s: %3d ms utente %3d ms kernel; 40 movimenti: %4d ms utente %4d ms kernel"
              % (a[k][0], (b[k][1] - a[k][1]) * 10, (b[k][2] - a[k][2]) * 10,
                 (c[k][1] - b[k][1]) * 10, (c[k][2] - b[k][2]) * 10))
else:
    print("  MISURA: /proc non letto (%d %d %d)" % (len(a), len(b), len(c)))
PY
fi
grep -aq "\[FAULT\]\|PANIC" "$SER" && no "[FAULT] o PANIC sulla seriale" || si "nessun FAULT"
# a g_return_if_fail that fails says CRITICAL and returns: the step after
# it silently does nothing (the copy of GTK 4, 6/12/2026)
c=$(grep -a "CRITICAL" "$SER" "$D/qemu.log" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' | head -1)
[ -z "$c" ] && si "nessun CRITICAL di GLib" || no "CRITICAL di GLib: ${c#*:}"
grep -a -i "gtk\|gdk\|glib\|ciaogtk\|pango\|fontconfig" "$D/seriale.txt" | grep -av "^/disk\|export" | head -25
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
