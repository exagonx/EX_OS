#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/gobject-introspection-exos/costruisci.sh [32|64] - GObject
# Introspection 1.86.0 for EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# GIMP 3.2.8 wants it always (meson.build: dependency
# 'gobject-introspection-1.0'), not only for its Python and JavaScript
# plug-ins. The sources: download.gnome.org/sources/gobject-introspection/
# 1.86/gobject-introspection-1.86.0.tar.xz, sha256 920d1a3f...9ae equal to
# GNOME's .sha256sum, in terze-parti/gobject-introspection.
#
# ! THE CROSS BUILD, AS GI FORESEES IT (domande D35): g-ir-scanner is a
# Python program of the build machine, built for Linux from the same
# archive into cross_build/strumenti/gi-host (made here when missing, needs
# python3-dev); -Dgi_cross_use_prebuilt_gi uses it. To read the types of a
# library it compiles a "dumper" for EX-OS and RUNS it: that goes through
# tools/exos-esegui (a QEMU with EX-OS kept on), given to GI as
# gi_cross_binary_wrapper, and its "-ldd" mode is gi_cross_ldd_wrapper. The
# dumper is compiled with $CC: the EX-OS gcc is exported for the build.
# exos-1.86.0.patch: with the prebuilt scanner, giscanner/ (the Python
# module, for the target) and its Python.h check are left out.
#
# Out: libgirepository-1.0.so.1, the .gir of the libraries GI describes
# itself (cairo, fontconfig, freetype2, libxml2, GIRepository-2.0...) and
# their .typelib, gobject-introspection-1.0.pc whose g_ir_scanner is
# tools/exos-esegui/g-ir-scanner-exos (what a port's meson looks up through
# pkg-config). GLib, GObject, Gio and GModule are GLib's own since 2.80:
# tools/glib-exos/costruisci.sh makes them when it finds this .pc in the
# sysroot (so: GLib, this, GLib again).
# =============================================================================
NOME=gobject-introspection
VER=1.86.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gobject-introspection/gobject-introspection-$VER.tar.xz
PATCH=$R/tools/gobject-introspection-exos/exos-$VER.patch
GIH=$TC/strumenti/gi-host

gi_host() {
    [ -x "$GIH/bin/g-ir-scanner" ] && return 0
    [ -f /usr/include/python3*/Python.h ] 2>/dev/null || ls /usr/include/python3*/Python.h > /dev/null 2>&1 \
        || manca "Python.h dell'host" "sudo apt install python3-dev"
    local H=$TC/costruzione-gi-host
    rm -rf "$H" "$GIH"; mkdir -p "$H"
    tar -xf "$ARCHIVIO" -C "$H"
    meson setup "$H/obj" "$H/gobject-introspection-$VER" --prefix="$GIH" -Dbuild_introspection_data=false \
        -Dtests=false -Dcairo=disabled -Ddoctool=disabled -Dgtk_doc=false > "$H/setup.log" 2>&1 \
        || { tail -20 "$H/setup.log"; exit 1; }
    ninja -C "$H/obj" install > "$H/ninja.log" 2>&1 || { tail -20 "$H/ninja.log"; exit 1; }
}

# pc_vero NAME VERSION "LIBS" [subdir of include]: a .pc with prefix, libdir
# and includedir (GI's meson reads those variables of glib's .pc)
pc_vero() {
    mkdir -p "$B/pc"
    cat > "$B/pc/$1.pc" <<FINE
prefix=$CROSS/$T
libdir=\${prefix}/lib
includedir=\${prefix}/include
datadir=\${prefix}/share

Name: $1
Description: $1 (EX-OS sysroot)
Version: $2
Libs: -L\${libdir} $3
Cflags: -I\${includedir}/glib-2.0 -I\${libdir}/glib-2.0/include -I\${includedir}${4:+ -I\${includedir}/$4}
FINE
}

costruisci() {
    gi_host
    lib_per "$1"
    lib_sorgente
    patch -d "$SRC" -p1 --quiet < "$PATCH" || { echo "la patch $PATCH non si applica"; exit 1; }
    pc_vero glib-2.0 2.90.2 "-lglib-2.0 -lintl"
    pc_vero gobject-2.0 2.90.2 "-lgobject-2.0 -lglib-2.0 -lintl"
    pc_vero gmodule-2.0 2.90.2 "-lgmodule-2.0 -lglib-2.0 -lintl"
    pc_vero gmodule-no-export-2.0 2.90.2 "-lgmodule-2.0 -lglib-2.0 -lintl"
    pc_vero gio-2.0 2.90.2 "-lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    pc_vero gio-unix-2.0 2.90.2 "-lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl" gio-unix-2.0
    pc_vero libffi 3.8.2 "-lffi"
    for g in gmodule-2.0 gmodule-no-export-2.0; do echo "gmodule_supported=true" >> "$B/pc/$g.pc"; done
    echo "glib_genmarshal=glib-genmarshal" >> "$B/pc/glib-2.0.pc"
    echo "glib_mkenums=glib-mkenums" >> "$B/pc/glib-2.0.pc"
    # ! gir/meson.build reads glibconfig.h from <libdir>/glib-2.0/include,
    # where GLib puts it on Linux; ours is in include/glib-2.0: a link there
    mkdir -p "$CROSS/$T/lib/glib-2.0/include"
    ln -sfn ../../../include/glib-2.0/glibconfig.h "$CROSS/$T/lib/glib-2.0/include/glibconfig.h"
    lib_meson_cross_oggi "$B/pc"

    local E; E=$(readlink -f "$R/tools/exos-esegui")
    export EXOS_ESEGUI_BIT=$BIT EXOS_ESEGUI_LIBC="$B/libc"
    export PATH="$GIH/bin:$PATH"
    export PYTHONPATH="$GIH/lib/x86_64-linux-gnu/gobject-introspection${PYTHONPATH:+:$PYTHONPATH}"
    # ! the scanner's own pkg-config (--pkg=glib-2.0): the sysroot's, never
    # the host's /usr/include/glib-2.0 (the 32-bit dumper did not compile)
    export PKG_CONFIG_LIBDIR="$B/pc" PKG_CONFIG_PATH=""
    # g-ir-scanner compiles and links the dumper with these; today's libc
    # in CC itself: the sysroot's -L of pkg-config's Libs comes before
    # LDFLAGS, and the CD's libc.so lacks what the new libglib calls
    export CC="$B/pic/$CC $MARCH -isystem $B/libc/include -L$B/libc" LDFLAGS="-L$B/libc -L$CROSS/$T/lib -Wl,-rpath-link,$CROSS/$T/lib $NONSHARED"

    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dgi_cross_use_prebuilt_gi=true -Dgi_cross_binary_wrapper="$E/esegui" \
        -Dgi_cross_ldd_wrapper="$E/ldd" -Dbuild_introspection_data=true \
        -Dcairo=disabled -Ddoctool=disabled -Dgtk_doc=false -Dtests=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A12 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # the Python scanners stay home: their giscanner module is not built for
    # EX-OS (prebuilt cross build), they would only say "No module named"
    rm -f "$DEST/bin/g-ir-scanner" "$DEST/bin/g-ir-annotation-tool"
    lib_condivisa_sua girepository-1.0 1 "-lgio-2.0 -lgobject-2.0 -lgmodule-2.0 -lglib-2.0 -lffi -lintl"
    local pc="$DEST/lib/pkgconfig/gobject-introspection-1.0.pc" S
    [ -f "$pc" ] || { echo "manca $pc"; exit 1; }
    ls "$DEST"/share/gir-1.0/*.gir "$DEST"/lib/girepository-1.0/*.typelib > /dev/null || { echo "niente .gir o .typelib"; exit 1; }
    echo "    gir: $(cd "$DEST/share/gir-1.0" && ls | tr '\n' ' ')"
    # ! INTO THE SYSROOT (lib_fine copies only .so, .a and headers): the .gir
    # a port's scanner includes, the .typelib, and the .pc - prefix the
    # sysroot, the scanner g-ir-scanner-exos (the host's one with the two
    # wrappers), the compiler g-ir-compiler-exos (the host's: a typelib is
    # the same everywhere; both include the sysroot's .gir, not the host's)
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/share/gir-1.0" "$S/lib/girepository-1.0" "$S/lib/pkgconfig"
        cp -p "$DEST"/share/gir-1.0/* "$S/share/gir-1.0/"
        cp -p "$DEST"/lib/girepository-1.0/*.typelib "$S/lib/girepository-1.0/"
        sed -e "s|^prefix=.*|prefix=$S|" \
            -e "s|^g_ir_scanner=.*|g_ir_scanner=$E/g-ir-scanner-exos|" \
            -e "s|^g_ir_compiler=.*|g_ir_compiler=$E/g-ir-compiler-exos|" \
            -e "s|^g_ir_generate=.*|g_ir_generate=$GIH/bin/g-ir-generate|" "$pc" > "$S/lib/pkgconfig/gobject-introspection-1.0.pc"
        sed -e "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/gobject-introspection-no-export-1.0.pc" \
            > "$S/lib/pkgconfig/gobject-introspection-no-export-1.0.pc" 2>/dev/null || true
    done
    lib_fine "$PATCH" "$TP/gobject-introspection/gobject-introspection-$VER.sha256sum"
}

lib_tutte "$@"
