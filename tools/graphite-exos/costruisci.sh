#!/bin/bash
# =============================================================================
# tools/graphite-exos/costruisci.sh - Graphite2 for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/graphite-exos/costruisci.sh [32|64]     both by default
#
# SIL's smart-font engine: the rules some fonts carry for scripts OpenType
# shaping does not cover well (Myanmar, Nastaliq...). libgraphite2.so.3
# (-lgraphite2), headers in include/graphite2. HarfBuzz uses it when built
# with -Dgraphite2=enabled, and LibreOffice takes the system HarfBuzz only
# so (voce 144).
#
# The minimal archive (the one LibreOffice verifies) has only src/ and
# include/: it is compiled here from upstream's own list, src/files.mk, with
# the flags of upstream's CMake for the shared library (GRAPHITE2_EXPORTING,
# -fno-rtti -fno-exceptions -fvisibility=hidden, tracing compiled out), then
# lib_condivisa with the soname of upstream. Not upstream's -msse2 at 32 bit:
# the base CPU is a Pentium MMX.

# ! THE ARCHIVE HAS NO SIGNATURE UPSTREAM (1 December 2026): the GitHub
# release carries only a .sha256sum. graphite2-minimal-1.3.15.tgz is checked
# against GRAPHITE_SHA256SUM in download.lst of the LibreOffice archive,
# which is GPG-signed by The Document Foundation (terze-parti/libreoffice/
# KEYS, the key the user accepted): 10cfc69a6f85...7242409, equal. The
# clone is graphite/ at the project root, branch exos-1.3.15.
# =============================================================================
NOME=graphite
VER=1.3.15
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/graphite/graphite2-minimal-$VER.tgz

costruisci() {
    lib_per "$1"
    lib_sorgente
    mkdir -p "$B/obj"
    cat > "$B/obj/Makefile" <<FINE2
_NS = GR
GR_MACHINE = direct
GR_BASE = $SRC
include \$(GR_BASE)/src/files.mk
OGGETTI = \$(patsubst $SRC/src/%.cpp,%.o,\$(GR_SOURCES))
libgraphite2.a: \$(OGGETTI)
\t$AR rcs \$@ \$^
%.o: $SRC/src/%.cpp
\t$CXX -O2 $MARCH -fPIC -std=c++11 -fno-rtti -fno-exceptions -fvisibility=hidden -fvisibility-inlines-hidden \\
\t    -DGRAPHITE2_EXPORTING -DGRAPHITE2_NTRACING -I$SRC/include -I$SRC/src -c \$< -o \$@
FINE2
    # the recipes want a real tab: \t in the text above is two characters
    sed -i 's/^\\t/\t/' "$B/obj/Makefile"
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { tail -15 "$B/costruisci.log"; exit 1; }
    cp "$B/obj/libgraphite2.a" "$DEST/lib/"
    cp -r "$SRC/include/graphite2" "$DEST/include/"
    lib_condivisa graphite2 3 "-lm"
    # pkg-config for HarfBuzz's Meson and LibreOffice's configure
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: Graphite2\nDescription: Font rendering engine for Complex Scripts (EX-OS)\nVersion: %s\nLibs: -L${libdir} -lgraphite2\nCflags: -I${includedir}\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/graphite2.pc"
    lib_fine
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/graphite2.pc" > "$S/lib/pkgconfig/graphite2.pc"
    done
}
lib_tutte "$1"
