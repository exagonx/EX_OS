#!/bin/sh
# =============================================================================
# tools/freebasic-exos/prepara-fb110.sh - FreeBASIC 1.10.1 for EX-OS, cross
# EX-OS - Extensible Operating System
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
# =============================================================================
#     tools/freebasic-exos/prepara-fb110.sh 32|64 [libfb|fbc|tutto]
#
# The runtime and the compiler, both widths, from one tree:
#   $EXOS_FUORI/cross_build/fb64/albero   FreeBASIC 1.10.1 with applica.py and
#                                         bersaglio-exos-110.py applied; its
#                                         bin/fbc is the host's, and knows exos
#   32 -> cross_build/fb-build-110        (what the Makefile puts on the CD)
#   64 -> cross_build/fb64/fb-build-exos64 (what mktools64.sh puts there)
#
#   libfb    libfb.a and libfbmt.a (-DENABLE_MT) from src/rtlib, unix/, linux/
#            and x86/ as FreeBASIC's makefile does for Linux (voce 173: the
#            August layer exos/ had 4 of the 38 platform functions); fbrt0.o,
#            fbextra.x
#   fbc      the compiler's 145 sources -> C (-gen gcc) by the host fbc ->
#            the target's gcc, linked with that libfb
#
# ! THE OLD fb-build-110 WAS BUILT INSIDE EX-OS (the fixed point of
# PORTING-1.10.1). It is kept once as fb-build-110.prima-173; this build is
# the same sources through the same code generator, without the hours in
# QEMU. The fixed point can still be closed inside EX-OS from this fbc.
#
# ! thread_call.c IS IN (it was out in August): ThreadCall wants libffi, and
# libffi is in both sysroots (GLib's); fbc adds -lffi itself when a program
# uses ThreadCall (rtl-system.bas).
# =============================================================================
set -e
RADICE=$(cd "$(dirname "$0")/../.." && pwd)
[ -n "${EXOS_FUORI:-}" ] || EXOS_FUORI=$(sh "$RADICE/tools/fuori.sh")
BIT="${1:-}"
FASE="${2:-tutto}"
ALBERO="${EXOS_FUORI}/cross_build/fb64/albero"

case "$BIT" in
    32) PREFISSO="${EXOS_FUORI}/cross_build/exos-cross";   T=i386-exos
        USCITA="${EXOS_FUORI}/cross_build/fb-build-110";    ARCH=486 ;;
    64) PREFISSO="${EXOS_FUORI}/cross_build/exos-cross64"; T=x86_64-exos
        USCITA="${EXOS_FUORI}/cross_build/fb64/fb-build-exos64"; ARCH=x86_64 ;;
    *)  echo "uso: prepara-fb110.sh 32|64 [libfb|fbc|tutto]" >&2; exit 2 ;;
esac
export PATH="$PREFISSO/bin:$PATH"
CC=$T-gcc

[ -f "$ALBERO/src/rtlib/fb_config.h" ] || { echo "prepara-fb110: manca $ALBERO" >&2; exit 1; }
grep -q 'HOST_EXOS' "$ALBERO/src/rtlib/fb_config.h" || { echo "prepara-fb110: $ALBERO senza applica.py" >&2; exit 1; }
[ ! -d "$ALBERO/src/rtlib/exos" ] || { echo "prepara-fb110: $ALBERO ha ancora lo strato exos di agosto (applica.py)" >&2; exit 1; }
grep -q 'FB_COMPTARGET_EXOS' "$ALBERO/src/compiler/fbc.bas" || { echo "prepara-fb110: $ALBERO senza bersaglio-exos-110.py" >&2; exit 1; }
command -v $CC > /dev/null || { echo "prepara-fb110: manca $CC" >&2; exit 1; }
[ -x "$ALBERO/bin/fbc" ] || { echo "prepara-fb110: manca l'fbc dell'host in $ALBERO/bin" >&2; exit 1; }

# what FreeBASIC's makefile gives its rtlib (ALLCFLAGS), less X11: EX-OS has
# none (the graphics library is a later step)
RTCFLAGS="-O2 -Wall -Wextra -Wno-unused-parameter -Werror-implicit-function-declaration -DDISABLE_X11"

# one variant: $1 = directory of objects, $2 = extra flags
variante() {
    local OGG="$1" EXTRA="$2" d f nome n=0
    rm -rf "$OGG"; mkdir -p "$OGG"
    cd "$ALBERO/src/rtlib"
    # the makefile's VPATH order: rtlib, linux (TARGET_OS), x86 (TARGET_ARCH,
    # 32 bit only), unix; the first file of a name wins
    for d in . linux $( [ "$BIT" = 32 ] && echo x86 ) unix; do
        for f in $d/*.c; do
            [ -f "$f" ] || continue
            nome=$(basename "${f%.c}")
            [ -f "$OGG/$nome.o" ] && continue
            $CC $RTCFLAGS $EXTRA -c -I. "$f" -o "$OGG/$nome.o" 2> "$OGG/$nome.err" \
                || { cat "$OGG/$nome.err" >&2; echo "  ! $f" >&2; exit 1; }
            [ -s "$OGG/$nome.err" ] || rm -f "$OGG/$nome.err"
            n=$((n + 1))
        done
        for f in $d/*.s; do
            [ -f "$f" ] || continue
            nome=$(basename "${f%.s}")
            [ -f "$OGG/$nome.o" ] && continue
            # ! x86/cpudetect.s has no .note.GNU-stack: without the flag every
            # FB program got an executable stack and ld's "deprecated" warning
            $CC -x assembler-with-cpp -Wa,--noexecstack $EXTRA -c -I. "$f" -o "$OGG/$nome.o"
            n=$((n + 1))
        done
    done
    echo "  $n file ($EXTRA)"
}

libfb() {
    echo "=== libfb.a e libfbmt.a per $T ==="
    mkdir -p "$USCITA"
    variante "$USCITA/obj" ""
    rm -f "$USCITA/libfb.a"; $T-ar rcs "$USCITA/libfb.a" "$USCITA"/obj/*.o
    variante "$USCITA/obj-mt" "-DENABLE_MT"
    rm -f "$USCITA/libfbmt.a"; $T-ar rcs "$USCITA/libfbmt.a" "$USCITA"/obj-mt/*.o
    cd "$ALBERO/src/rtlib"
    $CC -O2 -c -I. static/fbrt0.c -o "$USCITA/fbrt0.o"
    cp "$ALBERO/lib/fbextra.x" "$USCITA/fbextra.x"
    echo "  avvisi: $(cat "$USCITA"/obj/*.err "$USCITA"/obj-mt/*.err 2>/dev/null | grep -c warning)"
    echo "  [OK] $USCITA/libfb.a ($(wc -c < "$USCITA/libfb.a") byte), libfbmt.a ($(wc -c < "$USCITA/libfbmt.a") byte)"
}

# what fbc passes to gcc for its own C (src/compiler/fbc.bas, gcc backend)
FBGCC="-O2 -w -fno-strict-aliasing -frounding-math -fno-math-errno -fwrapv -fno-exceptions"

compilatore() {
    local C="$USCITA/fbc-c" f n=0
    rm -rf "$C"; mkdir -p "$C"
    echo "=== fbc nativo: i sorgenti -> C -> $CC ==="
    cp "$ALBERO"/src/compiler/*.bas "$ALBERO"/src/compiler/*.bi "$C/"
    (cd "$C" && "$ALBERO/bin/fbc" -i "$ALBERO/inc" -target exos -arch $ARCH -gen gcc \
        -e -r -m fbc *.bas)
    for f in "$C"/*.c; do
        $CC $FBGCC -c "$f" -o "${f%.c}.o"
        n=$((n + 1))
    done
    # the same libraries fbc gives its own programs (bersaglio-exos-110.py)
    $CC -static -o "$USCITA/fbc" "$C"/*.o "$USCITA/fbrt0.o" "$USCITA/libfb.a" \
        -lncurses -lm -ldl -lpthread
    $T-strip "$USCITA/fbc"
    echo "  $n moduli"
    echo "  [OK] $USCITA/fbc ($(wc -c < "$USCITA/fbc") byte)"
}

if [ "$BIT" = 32 ] && [ -x "$USCITA/fbc" ] && [ ! -d "$USCITA.prima-173" ]; then
    cp -a "$USCITA" "$USCITA.prima-173"
    echo "  (la costruzione di prima: $USCITA.prima-173)"
fi
mkdir -p "$USCITA"
case "$FASE" in
    libfb) libfb ;;
    fbc)   compilatore ;;
    tutto) libfb; compilatore ;;
    *) echo "uso: prepara-fb110.sh 32|64 [libfb|fbc|tutto]" >&2; exit 2 ;;
esac
