#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/poppler-exos/prova.sh [32|64] - OpenJPEG and Poppler in EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Through tools/exos-esegui (the programs run in EX-OS, the files come back):
#   1. opj_compress makes a JPEG 2000 of a green 64x64 picture, opj_decompress
#      gives it back byte for byte (lossless);
#   2. pdfinfo and pdftotext on a PDF written here (text in Helvetica, a red
#      rectangle);
#   3. prova.c with poppler-glib: version, size, text, the rendered page
#      checked pixel by pixel (the red, the text drawn with fontconfig's
#      face), and a second PDF holding the JPEG 2000 of step 1.
# Fonts: the CD's /exwin/font through a fonts.conf sent with the job. The
# libc: the one Poppler was built with (LIB_TIENI=1 keeps it).
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
R="$PWD"
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
S=$CROSS/$T
LC=$TC/costruzione-poppler/exos$BIT/libc
P=$TC/poppler-exos$BIT/exos
O=$TC/openjpeg-exos$BIT/exos
D=$TC/costruzione-prova-poppler/exos$BIT
E="python3 $R/tools/exos-esegui/exos-esegui.py"
export EXOS_ESEGUI_BIT=$BIT EXOS_ESEGUI_LIBC="$LC"
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
echo "=== OpenJPEG e Poppler in EX-OS ($BIT bit) ==="
for f in "$LC/ld-exos.so" "$P/bin/pdfinfo" "$O/bin/opj_compress" "$S/lib/libpoppler-glib.so.8"; do
    [ -e "$f" ] || { echo "  [NO] manca $f (tools/openjpeg-exos e LIB_TIENI=1 tools/poppler-exos/costruisci.sh $BIT)"; exit 1; }
done
rm -rf "$D"; mkdir -p "$D"
cat > "$D/fonts.conf" <<'FC'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
  <dir>/exwin/font</dir>
  <cachedir>/disk/tmp/fc</cachedir>
</fontconfig>
FC
# the green picture and the text PDF, written here
python3 - "$D" <<'PY'
import sys, os
d = sys.argv[1]
open(os.path.join(d, "verde.ppm"), "wb").write(b"P6\n64 64\n255\n" + bytes([0, 200, 0]) * 64 * 64)

def pdf(nome, contenuto, risorse, extra=b""):
    ogg = [b"<< /Type /Catalog /Pages 2 0 R >>",
           b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
           b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Resources " + risorse + b" /Contents 4 0 R >>",
           b"<< /Length %d >>\nstream\n" % len(contenuto) + contenuto + b"\nendstream"]
    if extra:
        ogg.append(extra)
    out = b"%PDF-1.5\n"
    pos = []
    for i, o in enumerate(ogg):
        pos.append(len(out))
        out += b"%d 0 obj\n" % (i + 1) + o + b"\nendobj\n"
    x = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(ogg) + 1)
    out += b"".join(b"%010d 00000 n \n" % p for p in pos)
    out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(ogg) + 1, x)
    open(os.path.join(d, nome), "wb").write(out)

pdf("testo.pdf", b"BT /F1 24 Tf 20 60 Td (EX-OS PDF) Tj ET 1 0 0 rg 150 10 40 30 re f",
    b"<< /Font << /F1 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> >> >>")
open(os.path.join(d, "pdf.py"), "w").write("")
PY
# 1. JPEG 2000 made and read back in EX-OS
( cd "$D" && $E "$O/bin/opj_compress" -i verde.ppm -o verde.jp2 > opj.log 2>&1 && \
  $E "$O/bin/opj_decompress" -i verde.jp2 -o ritorno.ppm >> opj.log 2>&1 )
# the pixels only: opj_decompress writes "# OpenJPEG-2.5.4" in the header
[ -s "$D/verde.jp2" ] && cmp -s <(tail -c 12288 "$D/verde.ppm") <(tail -c 12288 "$D/ritorno.ppm") \
    && si "opj_compress e opj_decompress: JPEG 2000 di $(stat -c %s "$D/verde.jp2") byte, pixel uguali byte per byte" \
    || no "OpenJPEG (vedi $D/opj.log)"
# the PDF holding it
python3 - "$D" <<'PY'
import sys, os
d = sys.argv[1]
jp2 = open(os.path.join(d, "verde.jp2"), "rb").read() if os.path.exists(os.path.join(d, "verde.jp2")) else b""
c = b"q 100 0 0 100 50 0 cm /Im1 Do Q"
ogg = [b"<< /Type /Catalog /Pages 2 0 R >>",
       b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
       b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Resources << /XObject << /Im1 5 0 R >> >> /Contents 4 0 R >>",
       b"<< /Length %d >>\nstream\n" % len(c) + c + b"\nendstream",
       b"<< /Type /XObject /Subtype /Image /Width 64 /Height 64 /Filter /JPXDecode /Length %d >>\nstream\n" % len(jp2) + jp2 + b"\nendstream"]
out = b"%PDF-1.5\n"; pos = []
for i, o in enumerate(ogg):
    pos.append(len(out)); out += b"%d 0 obj\n" % (i + 1) + o + b"\nendobj\n"
x = len(out)
out += b"xref\n0 6\n0000000000 65535 f \n" + b"".join(b"%010d 00000 n \n" % p for p in pos)
out += b"trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % x
open(os.path.join(d, "jpx.pdf"), "wb").write(out)
PY
# 2. the utilities
( cd "$D" && $E "$P/bin/pdfinfo" testo.pdf > pdfinfo.txt 2>&1 )
grep -q "^Pages: *1$" "$D/pdfinfo.txt" && grep -q "^Page size: *200 x 100 pts" "$D/pdfinfo.txt" \
    && si "pdfinfo: 1 pagina, 200 x 100 pts" || no "pdfinfo: $(head -3 "$D/pdfinfo.txt" | tr '\n' ' ')"
( cd "$D" && $E "$P/bin/pdftotext" testo.pdf testo.txt > pdftotext.log 2>&1 )
grep -q "EX-OS PDF" "$D/testo.txt" 2>/dev/null && si "pdftotext: «EX-OS PDF»" || no "pdftotext (vedi $D/pdftotext.log)"
# 3. poppler-glib
"$CROSS/bin/$T-gcc" -O2 -isystem "$LC/include" -I"$S/include/poppler/glib" -I"$S/include/poppler" \
    -I"$S/include/glib-2.0" -I"$S/include/cairo" -I"$S/include/freetype2" \
    -o "$D/prova" tools/poppler-exos/prova.c -L"$LC" -L"$S/lib" -Wl,-rpath-link,"$S/lib" \
    -lpoppler-glib -lcairo -lgobject-2.0 -lglib-2.0 > "$D/gcc.log" 2>&1 || { no "compilazione di prova.c"; head -20 "$D/gcc.log"; }
if [ -x "$D/prova" ]; then
    ( cd "$D" && $E ./prova fonts.conf testo.pdf jpx.pdf > uscita.txt 2> errori.txt )
    while read -r e resto; do
        case $e in OK) si "$resto" ;; NO) no "$resto" ;; esac
    done < "$D/uscita.txt"
    grep -q "^FINE 0" "$D/uscita.txt" || { no "prova.c non e' arrivata in fondo"; head -5 "$D/errori.txt"; }
fi
echo "=== $ok riusciti, $no no (pagine disegnate: $D/testo.png, $D/jpx.png) ==="
[ $no = 0 ]
