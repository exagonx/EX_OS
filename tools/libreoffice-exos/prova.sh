#!/bin/bash
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/libreoffice-exos/prova.sh - LibreOffice inside EX-OS, in QEMU, from the
# console (voce 144, 2 December 2026)
#
#   1. soffice.bin --version: the program, its libraries and the loader;
#   2. soffice.bin --headless --convert-to pdf of a text file: the office core
#      (UNO, configuration, Writer, the PDF export) without a window;
#   3. no [FAULT] on the serial line.
#
#     tools/libreoffice-exos/prova.sh [64|32] [finestra]      64 by default
#
# finestra (5 December 2026, ExOffice): Writer in a window on the ExWin
# desktop through the qt5 VCL plugin and Qt's exwin platform plugin; a few
# letters typed, photos in /tmp/exos-prove/libreoffice-<bit>/foto.
#
# Wants: the build in $EXOS_FUORI/cross_build/libreoffice-obj<bit>/instdir,
# Qt 5 in cross_build/qt5-exos<bit>, Python in cross_build/python-exos<bit>,
# and dist/exos64.iso (or exos.iso) with the libc LibreOffice was built
# against. Everything else comes from the sysroot, by DT_NEEDED.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=64; [ "${1:-}" = 32 ] && BIT=32
MODO=testo; [ "${2:-${1:-}}" = finestra ] && MODO=finestra
TC=$EXOS_FUORI/cross_build
D=/tmp/exos-prove/libreoffice-$BIT; S=$D/disco
rm -rf "$D"; mkdir -p "$S/lib" "$S/casa" "$S/tmp" "$S/out" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    T=x86_64-exos; CROSS=$TC/$M/exos-cross64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    T=i386-exos; CROSS=$TC/$M/exos-cross
fi
I=$TC/libreoffice-obj$BIT/instdir
Q=$TC/qt5-exos$BIT/exos/qt5
P=$TC/python-exos$BIT/exos
for f in "$CD" "$I/program/soffice.bin" "$Q/lib/libQt5Core.so.5"; do
    [ -e "$f" ] || { echo "manca $f" >&2; exit 1; }
done

cp -a "$I" "$S/lo"
# ! FONTCONFIG'S OWN FILES (4 December 2026): the package puts them in
# /exwin/lib/fontconfig, the live CD has none - "Fontconfig error: Cannot load
# default config file" and soffice left without a PDF. The fonts are the
# CD's, /exwin/font, which fonts.conf names.
FC=$TC/costruzione-fontconfig/exos$BIT/inst/exwin/lib/fontconfig
[ -f "$FC/fonts.conf" ] || { echo "manca $FC/fonts.conf (tools/fontconfig-exos)" >&2; exit 1; }
cp -aL "$FC" "$S/fontconfig"     # conf.d is links: EX-OS follows none
# ICU's data: without them no collator ("CollatorWrapper: loadDefaultCollator
# failed") and Writer's window ended in "Unspecified Application Error" (5
# December 2026); on a system /exos/share/icu, named by ICU_DATA
ICUD=$TC/icu-exos$BIT/exos/share/icu
[ -f "$ICUD/icudt79l.dat" ] || { echo "manca $ICUD/icudt79l.dat (tools/icu-exos)" >&2; exit 1; }
cp -a "$ICUD" "$S/icu"
cp -a "$Q" "$S/qt5"
rm -rf "$S/qt5/include" "$S/qt5/mkspecs" "$S/qt5/bin" "$S/qt5/doc" "$S/qt5/lib/cmake" "$S/qt5/lib/pkgconfig"
printf 'Prova di LibreOffice su EX-OS.\nSeconda riga, con una parola accentata: citta.\n' > "$S/casa/prova.txt"

python3 - "$CROSS/bin/$T-readelf" "$S" "$CROSS/$T/lib" "$P/lib" <<'PY'
# every DT_NEEDED from soffice.bin, LibreOffice's libraries and Qt's plugins
# down; found in LibreOffice's program/, in Qt, else copied from the sysroot
# or Python's lib to /disk/lib. The ISO's own (libc, libm, ld) stay out.
import glob, os, re, shutil, subprocess, sys
readelf, disco, sysroot, pylib = sys.argv[1:5]
dentro = [disco + "/lo/program", disco + "/qt5/lib"]
sistema = {"ld-exos.so", "libc.so", "libm.so.4", "libresolv.so.2"}
da_fare = ([disco + "/lo/program/soffice.bin"] + glob.glob(disco + "/lo/program/*.so")
           + glob.glob(disco + "/qt5/plugins/*/*.so"))
visti, mancano = set(), set()
# ! NSS LOADS ITS MODULES WITH dlopen, no DT_NEEDED names them: without
# them NSS_NoDB_Init fails (PR_LOAD_LIBRARY_ERROR) and the PDF export with
# it - "Error Area:Io Class:Write Code:16" (4 December 2026)
for n in ("libsoftokn3.so", "libfreeblpriv3.so", "libfreebl3.so", "libnssckbi.so"):
    p = os.path.join(sysroot, n)
    if os.path.exists(p):
        shutil.copy(os.path.realpath(p), os.path.join(disco, "lib", n)); da_fare.append(p)
    else:
        mancano.add(n)
while da_fare:
    f = da_fare.pop()
    d = subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in sistema: continue
        visti.add(n)
        trovata = [os.path.join(x, n) for x in dentro if os.path.exists(os.path.join(x, n))]
        if trovata:
            da_fare.append(trovata[0]); continue
        for src in (sysroot, pylib):
            p = os.path.join(src, n)
            if os.path.exists(p):
                shutil.copy(os.path.realpath(p), os.path.join(disco, "lib", n)); da_fare.append(p)
                break
        else:
            mancano.add(n)
print("  librerie dal sysroot: %s" % " ".join(sorted(os.listdir(disco + "/lib"))))
if mancano:
    print("  [NO] non trovate: %s" % " ".join(sorted(mancano))); sys.exit(1)
PY
[ $? = 0 ] || exit 1

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 64 ))
IMG="$D/hd.img"
/sbin/mke2fs -q -t ext2 -b 4096 -L lo -d "$S" "$IMG" "${MB}M" || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=lo$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-3072M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/seriallo$BIT.txt; rm -f "$SER"
LO=/disk/lo/program/soffice.bin
if [ $MODO = finestra ]; then
    F=$D/foto; mkdir -p "$F"
    {
        echo "mount hd0 /disk@5"
        echo "export HOME=/disk/casa@1"; echo "export TMPDIR=/disk/tmp@1"; echo "export LANG=C.UTF-8@1"
        echo "export LD_LIBRARY_PATH=/disk/lib:/disk/lo/program:/disk/qt5/lib@1"
        echo "export QT_PLUGIN_PATH=/disk/qt5/plugins@1"; echo "export FONTCONFIG_PATH=/disk/fontconfig@1"; echo "export ICU_DATA=/disk/icu@1"
        echo "export QT_QPA_FONTDIR=/disk/qt5/lib/fonts@1"
        for v in ${LO_AMBIENTE:-}; do echo "export $v@1"; done
        # the profile first, without a window: the first start exits 81
        echo "$LO --headless --norestore --terminate_after_init@~900"; echo "echo LO-PROFILO \$?@2"
        echo "export SAL_USE_VCLPLUGIN=qt5@1"
        echo "exwin@14"
        echo "key:alt-f5@4"; echo "foto:$F/fondo.ppm@2"; echo "key:alt-f1@2"
        # no redirection: its messages on the console, and so on the serial line
        echo "${LO_PREFISSO:-}$LO --writer --norestore &@1"   # LO_PREFISSO="traccia " for the syscalls
        echo "key:alt-f5@${PAUSA_AVVIO:-120}"
        echo "foto:$F/writer.ppm@2"
        # the first start's welcome dialog is modal: Esc closes it
        echo "key:esc@5"
        echo "foto:$F/documento.ppm@2"
        echo "key:c,i,a,o,spc,e,x,o,f,f,i,c,e@4"
        echo "foto:$F/scritto.ppm@2"
        echo "key:alt-f1@2"; echo "ps@3"; echo "echo FINE-LO@2"
    } > "$D/passi.txt"
    mapfile -t A < "$D/passi.txt"
    timeout 3600 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
    tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
    for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "${f%.ppm}.png" > /dev/null 2>&1; done
    diversi() {
        python3 - "$@" <<'PY'
import sys
def pixel(n):
    return open(n, 'rb').read().split(maxsplit=4)[4]
try:
    a, b = pixel(sys.argv[1]), pixel(sys.argv[2])
except (OSError, IndexError):
    print(0); sys.exit()
n = min(len(a), len(b)) // 3
cambiati = sum(1 for i in range(0, n, 5) if a[3 * i:3 * i + 3] != b[3 * i:3 * i + 3]) * 5
print(cambiati if len(sys.argv) > 3 else cambiati * 100 // max(n, 1))
PY
    }
    esito=0
    c=$(diversi "$F/fondo.ppm" "$F/writer.ppm")
    [ "${c:-0}" -ge 20 ] && echo "  [OK]  la finestra di Writer: $c% dello schermo ($F/writer.png)" \
        || { echo "  [NO]  Writer non si vede: ${c:-0}% cambiato ($F/writer.png)"; esito=1; }
    c=$(diversi "$F/writer.ppm" "$F/documento.ppm")
    [ "${c:-0}" -ge 5 ] && echo "  [OK]  Esc chiude il benvenuto: $c% cambiato ($F/documento.png)" \
        || { echo "  [NO]  il benvenuto resta: ${c:-0}% cambiato ($F/documento.png)"; esito=1; }
    # a line of text is under 1% of the screen: the pixels, not the percentage
    c=$(diversi "$F/documento.ppm" "$F/scritto.ppm" punti)
    [ "${c:-0}" -ge 200 ] && echo "  [OK]  la tastiera scrive nel documento ($c punti cambiati)" \
        || { echo "  [NO]  le lettere non si vedono ($F/scritto.png)"; esito=1; }
    grep -aq "\[FAULT\]" "$D/seriale.txt" && { echo "  [NO]  un [FAULT] sulla seriale"; esito=1; }
    grep -a "soffice\|FAULT\|PANIC" "$D/seriale.txt" | grep -v "^\[INFO\]" | head -20
    [ $esito = 0 ] && echo "=== TUTTO A POSTO ($BIT bit, finestra) ===" || echo "=== QUALCOSA NON VA ($BIT bit, finestra): $D ==="
    exit $esito
fi
# ! TWICE: the first start makes the profile and exits with 81
# (EXITHELPER_NORMAL_RESTART, include/desktop/exithelper.h) - the soffice
# script or oosplash start it again; here the test does
timeout 3600 python3 tools/qemu_drive.py "mount hd0 /disk@5" \
    "export HOME=/disk/casa@1" "export TMPDIR=/disk/tmp@1" "export LANG=C.UTF-8@1" \
    "export LD_LIBRARY_PATH=/disk/lib:/disk/lo/program:/disk/qt5/lib@1" \
    "export QT_PLUGIN_PATH=/disk/qt5/plugins@1" "export FONTCONFIG_PATH=/disk/fontconfig@1" "export ICU_DATA=/disk/icu@1" "export SAL_USE_VCLPLUGIN=svp@1" \
    "$LO --version@~600" "echo LO-VERSIONE-FATTA@2" \
    "$LO --headless --norestore --convert-to pdf --outdir /disk/out /disk/casa/prova.txt@~1800" "echo LO-CODICE \$?@2" \
    "export SAL_LOG=+WARN@1" "$LO --headless --norestore --convert-to pdf --outdir /disk/out /disk/casa/prova.txt@~1800" "echo LO-CODICE \$?@2" \
    "export SAL_LOG=+WARN+INFO.sfx.doc+INFO.sfx.medium+INFO.filter.pdf+INFO.unotools.ucbhelper@1" \
    "traccia $LO --headless --norestore --convert-to pdf --outdir /disk/out /disk/casa/prova.txt@~1800" "echo LO-CODICE \$?@2" \
    "ls -l /disk/out@3" "echo FINE-LO@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

esito=0
ok() { echo "  [OK]  $1"; }
no() { echo "  [NO]  $1"; esito=1; }
v=$(grep -a -E "^LibreOffice(Dev)? [0-9]" "$D/seriale.txt" | head -1)
[ -n "$v" ] && ok "--version: $v" || no "--version non risponde (vedi $D/seriale.txt)"
# the file in /disk/out on the image, not the name in the log (an error
# message names prova.pdf too: that was a false OK on 4 December 2026)
pdf=$(/sbin/debugfs -R "cat /out/prova.pdf" "$IMG" 2>/dev/null | head -c 5)
[ "$pdf" = "%PDF-" ] && ok "prova.txt convertito in PDF" || no "niente PDF"
grep -aq "\[FAULT\]" "$D/seriale.txt" && no "un [FAULT] sulla seriale" || ok "nessun [FAULT]"
grep -a "error\|Error\|not found\|non trovat\|FAULT" "$D/seriale.txt" | head -20
echo
[ $esito = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="
exit $esito
