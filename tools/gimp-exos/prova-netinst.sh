#!/bin/bash
# =============================================================================
# tools/gimp-exos/prova-netinst.sh - GIMP installed as a user installs it:
# from the network repository, on a disk installed from the CD (64 bit)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gimp-exos/prova-netinst.sh [dir]
#
# dist/netinst_64 (make netinst64) is served by tools/prova_netupdate_http.py
# through QEMU's guestfwd. On a 3 GB disk made by tools/mkhd.sh from
# dist/exos64.iso: netupdate -install:gimp -yes (GIMP and the libraries it
# wants, in a chain), the menu line Grafica/GIMP in applicazioni.cfg,
# gimp-console-3.2 --version, a Script-Fu batch that writes a PNG (read back
# with debugfs), then the desktop and GIMP from /exos/bin/gimp as the menu
# starts it, its window, Esc for the Welcome dialog, Ctrl+Q. Nothing of the
# disk test (tools/gimp-exos/prova.sh) helps it: no LD_LIBRARY_PATH, no
# GI_TYPELIB_PATH, no BABL_PATH - what the package brings must be enough.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
RADICE=$PWD
D="${1:-/tmp/exos-prove/gimp-netinst}"
rm -rf "$D"; mkdir -p "$D/foto"
ISO=dist/exos64.iso; REPO=dist/netinst_64
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
grep -q '^\[gimp\]' "$REPO/app.txt" 2>/dev/null || { echo "$REPO non ha [gimp]: make tools64 netinst64" >&2; exit 1; }
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"

echo "=== 1. disco installato dal CD ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM \
    EXOS_QEMU=qemu-system-x86_64 EXOS_ISTANZA=gn EXOS_SUPPORTO=cd EXOS_HD="$IMG" \
    bash "$D/mkhd.sh" "${GN_MB:-3072}" > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita ($D/install.log)"; echo "=== $ok riusciti, $no no ==="; exit 1; }

mkdir -p "$D/srv"; cp -as "$RADICE/$REPO" "$D/srv/netinst_64" || exit 1
printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"; chmod +x "$D/http.sh"
cat > "$D/rosso.scm" <<'FINE'
(let* ((img (car (gimp-image-new 64 48 RGB)))
       (lay (car (gimp-layer-new img "fondo" 64 48 RGB-IMAGE 100 LAYER-MODE-NORMAL))))
  (gimp-image-insert-layer img lay 0 0)
  (gimp-context-set-foreground '(30 200 30))
  (gimp-drawable-fill lay FILL-FOREGROUND)
  (file-png-export #:image img #:file "/tmp/verde.png")
  (gimp-quit 0))
FINE

# voce 186 (the user, 17 December 2026: GIMP opens no JPEG and other
# formats): the same 40x30 picture in many formats, made by PIL and written
# into the installed disk's /boot with debugfs; GIMP from the package loads
# each and writes it back as /boot/da-EXT.png
FORMATI="jpg tif gif bmp webp ico tga pcx ppm jp2 png"
P=$(mktemp -d)
python3 - "$P" $FORMATI <<'PY2'
import sys
from PIL import Image
im = Image.new("RGB", (40, 30), (30, 160, 60))
for e in sys.argv[2:]:
    if e == "ico":
        im.save("%s/campione.ico" % sys.argv[1], sizes=[(40, 30)])
    else:
        im.save("%s/campione.%s" % (sys.argv[1], e))
PY2
# JPEG XL: written by the host's cjxl from the PNG, when
# tools/libjxl-exos/cjxl-host.sh has made it
CJXL="${EXOS_FUORI:-$HOME/ex_os}/cross_build/libjxl-host/bin/cjxl"
if [ -x "$CJXL" ] && "$CJXL" "$P/campione.png" "$P/campione.jxl" -d 0 > /dev/null 2>&1; then
    FORMATI="$FORMATI jxl"
else
    echo "  (niente .jxl: prima tools/libjxl-exos/cjxl-host.sh)"
fi
# OpenEXR: written here (tools/prove/exr_campione.py, checked with
# OpenEXR's own exrcheck), in linear light as EXR keeps it
python3 tools/prove/exr_campione.py "$P/campione.exr" && FORMATI="$FORMATI exr"
# FITS: tools/prove/fits_campione.py (checked with CFITSIO's fitsverify)
python3 tools/prove/fits_campione.py "$P/campione.fits" && FORMATI="$FORMATI fits"
# QOI: tools/prove/qoi_campione.py (read back by qoi.h itself)
python3 tools/prove/qoi_campione.py "$P/campione.qoi" && FORMATI="$FORMATI qoi"
# WMF: tools/prove/wmf_campione.py (drawn green by libwmf's wmf2gd); its
# size follows the resolution GIMP loads it at, so only the colour counts
python3 tools/prove/wmf_campione.py "$P/campione.wmf" && COLORE="wmf"
# EPS: tools/prove/eps_campione.py (Ghostscript on the host draws it green);
# GIMP renders it at its own resolution, so the colour only, as WMF
python3 tools/prove/eps_campione.py "$P/campione.eps" && COLORE="$COLORE eps"
# HEIC (HEVC) and AVIF (AV1): nothing on the host writes them, so libheif's
# own test pictures, 64x64 once their clean aperture is applied (libheif's
# tests/*.cc: clap_cropped.avif and .heic)
VARI="heic avif"
A=$(ls "${EXOS_FUORI:-$HOME/ex_os}"/cross_build/terze-parti/libheif/libheif-*.tar.gz 2>/dev/null | tail -1)
for e in $VARI; do
    tar xzf "$A" -O --wildcards "*/tests/data/clap_cropped.$e" > "$P/campione.$e" 2>/dev/null || rm -f "$P/campione.$e"
done
dd if="$IMG" of="$P/p1.img" bs=512 skip=2048 status=none
{ echo "mkdir /boot/formati"; echo "cd /boot/formati"; for e in $FORMATI $VARI $COLORE; do echo "write $P/campione.$e campione.$e"; done; } \
    | /sbin/debugfs -w -f - "$P/p1.img" > /dev/null 2>&1
dd if="$P/p1.img" of="$IMG" bs=512 seek=2048 conv=notrunc status=none
rm -rf "$P"
for e in $FORMATI $VARI $COLORE; do
    printf '(catch (gimp-message "FORMATO-NO %s") (let* ((img (car (gimp-file-load RUN-NONINTERACTIVE "/boot/formati/campione.%s")))) (file-png-export #:image img #:file "/boot/da-%s.png") (gimp-message "FORMATO-SI %s")))\n' "$e" "$e" "$e" "$e"
done > "$D/formati.scm"
# MNG: GIMP writes it and does not read it - the PNG exported as MNG
echo '(catch (gimp-message "FORMATO-NO mng") (let* ((img (car (gimp-file-load RUN-NONINTERACTIVE "/boot/formati/campione.png")))) (gimp-file-save RUN-NONINTERACTIVE img "/boot/a.mng") (gimp-message "FORMATO-SI mng")))' >> "$D/formati.scm"
echo "(gimp-quit 0)" >> "$D/formati.scm"

echo "=== 2. netupdate -install:gimp, poi GIMP ==="
F=/tmp/exos/foto-gn; rm -rf "$F"; mkdir -p "$F"
{
    echo "root@2"; echo "root@6"; echo "keymap us@3"
    echo "echo tipo = HTTP > /boot/netupdate.cnf@2"
    echo "echo url = 10.0.2.100/netinst >> /boot/netupdate.cnf@2"
    echo "netupdate -install:gimp -yes@~${GN_PAUSA_RETE:-3000}"
    echo "netupdate -list:gimp@~120"
    echo "grep GIMP /exwin/lib/applicazioni.cfg@3"
    echo "/exos/bin/gimp-console-3.2 --version@~120"
    # the script goes in through the serial line, one line at a time
    while IFS= read -r r; do printf 'echo "%s" >> /tmp/verde.scm@1\n' "${r//\"/\\\"}"; done < "$D/rosso.scm"
    echo "/exos/bin/gimp-console-3.2 -i --quit -b - < /tmp/verde.scm@~${GN_PAUSA_BATCH:-900}"
    echo "cp /tmp/verde.png /boot/verde.png@3"
    while IFS= read -r r; do printf 'echo "%s" >> /tmp/formati.scm@1\n' "${r//\"/\\\"}"; done < "$D/formati.scm"
    echo "/exos/bin/gimp-console-3.2 -i --quit -b - < /tmp/formati.scm@~${GN_PAUSA_BATCH:-900}"
    echo "echo BATCH-FINITO@1"
    echo "sync@5"
    echo "exwin@14"
    echo "key:alt-f5@4"
    echo "foto:$F/fondo.ppm@2"
    echo "key:alt-f1@2"
    echo "/exos/bin/gimp &@1"
    echo "key:alt-f5@${GN_PAUSA_AVVIO:-240}"
    echo "foto:$F/finestra.ppm@2"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "key:alt-f5@3"
    echo "key:esc@5"
    echo "key:ctrl-q@20"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "echo FINE-GN@2"
} > "$D/comandi.txt"
mapfile -t C < "$D/comandi.txt"
EXOS_QEMU=qemu-system-x86_64 EXOS_ISTANZA=gn EXOS_NO_FLOPPY=1 EXOS_RAM=2048M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="-cpu qemu64 -smp 2 $KVM -drive file=$IMG,format=raw,if=ide -nic user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
    timeout 9000 python3 tools/qemu_drive.py "${C[@]}" > "$D/qemu.log" 2>&1
S="$D/seriale.txt"
tr -d '\r' < /tmp/exos/serialgn.txt | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$S" 2>/dev/null
for p in fondo finestra; do [ -f "$F/$p.ppm" ] && python3 -c "from PIL import Image; Image.open('$F/$p.ppm').save('$D/foto/$p.png')" 2>/dev/null; done

echo "=== 3. i controlli ==="
sed -n '/> netupdate -install:gimp/,/> netupdate -list:gimp/p' "$S" > "$D/install.txt"
grep -aiq "errore\|non riesco\|fallit" "$D/install.txt" \
    && no "netupdate -install:gimp: $(grep -ai 'errore\|non riesco\|fallit' "$D/install.txt" | head -2 | tr '\n' ' ')" \
    || si "netupdate -install:gimp senza errori ($(grep -a 'Da installare:' "$D/install.txt" | wc -w | awk '{print $1-2}') pacchetti)"
grep -aq "^  gimp *installato" "$S" && si "netupdate -list:gimp: installato" || no "gimp non risulta installato ($S)"
grep -aq "GIMP *|.*/exos/bin/gimp" "$S" && si "applicazioni.cfg: la riga di GIMP" || no "nessuna riga GIMP in applicazioni.cfg"
grep -aq "GNU Image Manipulation Program version 3.2.8" "$S" && si "gimp-console-3.2 --version" || no "gimp-console-3.2 --version ($S)"
P=$(mktemp -d)
dd if="$IMG" of="$P/p1.img" bs=512 skip=2048 status=none 2>/dev/null
/sbin/debugfs -R "dump /boot/verde.png $P/verde.png" "$P/p1.img" > /dev/null 2>&1
if [ -s "$P/verde.png" ]; then
    r=$(python3 -c "from PIL import Image; i=Image.open('$P/verde.png').convert('RGB'); print(i.size, i.getpixel((0,0)))" 2>&1)
    [ "$r" = "(64, 48) (30, 200, 30)" ] && si "Script-Fu: verde.png 64x48 (30, 200, 30)" || no "verde.png: $r"
else
    no "Script-Fu: nessun verde.png"
fi
for e in $FORMATI; do      # each format: the PNG it became, 40x30 and green
    /sbin/debugfs -R "dump /boot/da-$e.png $P/da-$e.png" "$P/p1.img" > /dev/null 2>&1
    r=$(python3 -c "
from PIL import Image
try:
    i = Image.open('$P/da-$e.png').convert('RGB'); p = i.getpixel((20, 15))
    print(('BUONO ' if i.size == (40, 30) and abs(p[0]-30) < 12 and abs(p[1]-160) < 12 and abs(p[2]-60) < 12 else '') + str(i.size) + ' ' + str(p))
except Exception:
    print('nessun PNG')" 2>&1)
    case "$r" in
        BUONO*) si "GIMP apre .$e (${r#BUONO })" ;;
        *) no "GIMP non apre .$e: $r; $(grep -a -m1 "FORMATO-NO $e\|campione.$e" "$S" | cut -c1-150)" ;;
    esac
done
for e in $COLORE; do      # WMF, EPS: green, whatever the size
    /sbin/debugfs -R "dump /boot/da-$e.png $P/da-$e.png" "$P/p1.img" > /dev/null 2>&1
    r=$(python3 -c "
from PIL import Image
try:
    i = Image.open('$P/da-$e.png').convert('RGB'); p = i.getpixel((i.size[0] // 2, i.size[1] // 2))
    print(('BUONO ' if abs(p[0]-30) < 12 and abs(p[1]-160) < 12 and abs(p[2]-60) < 12 else '') + str(i.size) + ' ' + str(p))
except Exception:
    print('nessun PNG')" 2>&1)
    case "$r" in
        BUONO*) si "GIMP apre .$e (${r#BUONO })" ;;
        *) no "GIMP non apre .$e: $r; $(grep -a -m1 "FORMATO-NO $e\|campione.$e" "$S" | cut -c1-150)" ;;
    esac
done
/sbin/debugfs -R "dump /boot/a.mng $P/a.mng" "$P/p1.img" > /dev/null 2>&1
[ "$(head -c 8 "$P/a.mng" 2>/dev/null | od -An -tx1 | tr -d ' ')" = "8a4d4e470d0a1a0a" ] && si "GIMP scrive .mng" \
    || no "GIMP non scrive .mng; $(grep -a -m1 "FORMATO-NO mng" "$S" | cut -c1-150)"
for e in $VARI; do        # HEIC, AVIF: a 64x64 PNG
    /sbin/debugfs -R "dump /boot/da-$e.png $P/da-$e.png" "$P/p1.img" > /dev/null 2>&1
    r=$(python3 -c "
from PIL import Image
try:
    print(Image.open('$P/da-$e.png').size)
except Exception:
    print('nessun PNG')" 2>&1)
    [ "$r" = "(64, 64)" ] && si "GIMP apre .$e (64x64)" \
        || no "GIMP non apre .$e: $r; $(grep -a -m1 "FORMATO-NO $e\|campione.$e" "$S" | cut -c1-150)"
done
rm -rf "$P"
if [ -f "$D/foto/finestra.png" ] && [ -f "$D/foto/fondo.png" ]; then
    c=$(python3 -c "
from PIL import Image, ImageChops
a=Image.open('$D/foto/fondo.png').convert('RGB'); b=Image.open('$D/foto/finestra.png').convert('RGB')
bb=ImageChops.difference(a,b).convert('L').point(lambda v:255 if v>16 else 0)
print(int(100*sum(1 for v in bb.getdata() if v)/(a.size[0]*a.size[1])))")
    [ "${c:-0}" -ge 20 ] && si "la finestra di GIMP: $c% dello schermo cambiato" || no "la finestra di GIMP non si vede: $c% ($D/foto/finestra.png)"
else
    no "mancano le foto"
fi
sed -n '/> ps$/,/> /p' "$S" | head -60 | grep -aq "/exos/bin/gimp" && si "GIMP in ps" || no "GIMP non c'e' in ps"
grep -aq "terminato: /exos/bin/gimp (codice 0)\|terminato.*gimp.*codice 0" "$S" && si "Ctrl+Q: GIMP esce con codice 0" \
    || no "GIMP non esce con codice 0 ($(grep -a 'terminato.*gimp' "$S" | head -1))"
m=$(grep -a -m1 "GEGL operation missing\|unexpected EOF\|No batch interpreters\|Typelib file .* not found\|not present in theme\|Unrecognized image" "$S")
[ -z "$m" ] && si "niente plug-in caduti, typelib, icone e immagini trovati" || no "$m"
grep -aq "Fontconfig error" "$S" && no "fontconfig non trova la sua configurazione ($S)" || si "fontconfig trova /exos/fontconfig"
grep -aq "FAULT\|KERNEL PANIC" "$S" && no "FAULT o PANIC ($S)" || si "nessun FAULT"
grep -aq "CRITICAL" "$S" && no "CRITICAL: $(grep -a -m1 CRITICAL "$S")" || si "nessun CRITICAL di GLib"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
