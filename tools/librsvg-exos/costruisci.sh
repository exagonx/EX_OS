#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/librsvg-exos/costruisci.sh [64] - librsvg 2.63.4 (Rust) for EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Domande D37, the user's choice 1: the current librsvg, written in Rust (the
# last one in C, 2.40.21, stopped in 2020). GIMP 3 wants it, and gdk-pixbuf
# reads SVG icons through it. 64 bit only until Rust runs at 32 (voce 159).
#
# The sources: download.gnome.org/sources/librsvg/2.63/librsvg-2.63.4.tar.xz
# (sha256 31f07d93...6e8f, GNOME's .sha256sum) in terze-parti/librsvg, and the
# crates it locks in librsvg-2.63.4-crate.tar.xz next to it: GNOME's tarball
# has none. That one is "cargo vendor --locked" in the clone librsvg/ (tag
# 2.63.4, branch exos-2.63.4), made again when missing.
#
# What upstream's meson does with cargo-c (absent here, and it knows no
# custom target) done by hand: cargo builds the crate librsvg-c as a cdylib
# with soname librsvg-2.so.2, rsvg-convert as a program; the headers from
# include/librsvg with the two .h.in filled in; librsvg-2.0.pc.
#
# ! THE CRATES THAT NAME SYSTEMS, WITH EX-OS: target-lexicon and cfg-expr
# (tools/rust-exos/std/crate_exos.py), the same way as libc below.
# ! THE libc CRATE WITH EX-OS: the crates (glib-sys, cairo-sys...) take their
# C types from the crate libc, which knows no "exos". Its locked version is
# copied and given EX-OS by tools/rust-exos/std/exos_libc.py, the same code
# the std's copy goes through, and put in the crates' source in place of the
# vendored one (see below): the sources stay as GNOME ships them.
# =============================================================================
NOME=librsvg
VER=2.63.4
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/librsvg/librsvg-$VER.tar.xz
CRATE=$TP/librsvg/librsvg-$VER-crate.tar.xz
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
RB=$TC/$MACCHINA

# crate_al_posto PATCHED VENDORED LINK: the patched crate under LINK, with the
# package checksum of the vendored one (libc, target-lexicon, cfg-expr)
crate_al_posto() {
    local s
    s=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["package"])' "$2/.cargo-checksum.json") || exit 1
    rm -f "$3"; ln -s "$1" "$3"
    printf '{"files":{},"package":"%s"}\n' "$s" > "$1/.cargo-checksum.json"
}

costruisci() {
    [ "$1" = 64 ] || { echo "librsvg: solo 64 bit finche' Rust non c'e' a 32 (voce 159)"; return 0; }
    lib_per "$1"
    [ -f "$CRATE" ] || {
        [ -d "$R/librsvg/vendor" ] || manca "$CRATE" "cd librsvg && cargo vendor --locked vendor"
        tar --sort=name --mtime=2026-12-06 --owner=0 --group=0 --numeric-owner \
            -C "$R/librsvg" -cJf "$CRATE" vendor
    }
    lib_sorgente
    tar -xf "$CRATE" -C "$SRC"
    export RUSTUP_HOME="$RB/rust-macchina/rustup" CARGO_HOME="$RB/rust-macchina/cargo"
    local CARGO="$CARGO_HOME/bin/cargo"
    [ -x "$CARGO" ] || manca cargo "tools/rust-exos/leggimi.md (rustup nightly in cross_build/<macchina>/rust-macchina)"
    export CARGO_TARGET_DIR="$B/cargo"
    export __CARGO_TESTS_ONLY_SRC_ROOT="$RB/costruzione-std/library"
    export RUSTC="$R/tools/rust-exos/rustc-exos"
    "$R/tools/rust-exos/std/prepara.sh" > "$B/std.log" 2>&1 || { tail "$B/std.log"; exit 1; }

    # the crate libc, its locked version, with EX-OS
    local LV
    LV=$(grep -A1 '^name = "libc"$' "$SRC/Cargo.lock" | sed -n 's/^version = "\(.*\)"/\1/p')
    rm -rf "$B/libc-crate"; cp -r "$SRC/vendor/libc" "$B/libc-crate"
    grep -q "^version = \"$LV\"" "$B/libc-crate/Cargo.toml" || { echo "vendor/libc non e' la $LV del Cargo.lock"; exit 1; }
    python3 - "$R/tools/rust-exos/std" "$B/libc-crate/src" <<'PY' || exit 1
import os, sys
sys.path.insert(0, sys.argv[1])
from exos_libc import aggiungi_libc, cambia
s = sys.argv[2]
aggiungi_libc(s)
# openlibm, as in aggiungi-exos.py: gcc adds -lc, never -lm
cambia(os.path.join(s, "unix", "mod.rs"),
       '    if #[cfg(any(\n        target_os = "l4re",\n        target_os = "espidf",\n',
       '    if #[cfg(target_os = "exos")] {\n        #[link(name = "m")]\n        extern "C" {}\n'
       '    } else if #[cfg(any(\n        target_os = "l4re",\n        target_os = "espidf",\n')
PY

    # the C libraries, found by the -sys crates through pkg-config
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0 -lintl"
    done
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" cairo 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    for g in cairo-png cairo-pdf cairo-ps cairo-svg cairo-ft; do
        lib_pc "$B/pc" $g 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    done
    lib_pc "$B/pc" cairo-gobject 1.18.6 "-I$I/cairo" "-L$L -lcairo-gobject -lcairo"
    lib_pc "$B/pc" pango 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz" "-L$L -lpango-1.0"
    lib_pc "$B/pc" pangoft2 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/freetype2" "-L$L -lpangoft2-1.0 -lpango-1.0"
    lib_pc "$B/pc" pangocairo 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo" "-L$L -lpangocairo-1.0 -lpango-1.0"
    lib_pc "$B/pc" harfbuzz 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz"
    lib_pc "$B/pc" freetype2 26.5.20 "-I$I/freetype2 -I$I" "-L$L -lfreetype"
    lib_pc "$B/pc" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$B/pc" libxml-2.0 2.15.1 "-I$I/libxml2" "-L$L -lxml2"
    lib_pc "$B/pc" gdk-pixbuf-2.0 2.44.8 "-I$I/gdk-pixbuf-2.0" "-L$L -lgdk_pixbuf-2.0"
    lib_libc_di_oggi
    export PKG_CONFIG_ALLOW_CROSS=1 PKG_CONFIG_LIBDIR="$B/pc" PKG_CONFIG_PATH="" PKG_CONFIG_SYSROOT_DIR=""
    # the libc of today first (GLib was built on it), then the sysroot
    export CARGO_TARGET_X86_64_UNKNOWN_EXOS_RUSTFLAGS="-L $B/libc -L $L -C link-arg=-Wl,-rpath-link,$L"

    # ! ONE SOURCE FOR BOTH: -Z build-std resolves the std's own crates (its
    # Cargo.lock: cfg-if 1.0.4...) through the same replaced crates-io, and
    # librsvg's vendor has only its versions. Links to both vendors, with the
    # std's under its own names (a directory source reads each Cargo.toml).
    local V="$B/vendor-tutti" d
    rm -rf "$V"; mkdir -p "$V"
    for d in "$SRC"/vendor/*/; do ln -s "${d%/}" "$V/$(basename "$d")"; done
    for d in "$RB"/costruzione-std/library/vendor/*/; do ln -s "${d%/}" "$V/std-$(basename "$d")"; done
    # ! THE TWO libc WITH EX-OS IN PLACE OF THE VENDORED ONES, not a [patch]:
    # a [patch] on the command line takes the place of the std's own
    # (library/Cargo.toml -> ../libc), and the std compiled a libc without
    # EX-OS. A directory source checks only the package's checksum against
    # the lock when the file list is empty.
    crate_al_posto "$B/libc-crate" "$SRC/vendor/libc" "$V/libc"
    # target-lexicon and cfg-expr: system-deps parses TARGET with them
    # (tools/rust-exos/std/crate_exos.py says why)
    for d in target-lexicon cfg-expr; do
        rm -rf "$B/crate-$d"; cp -r "$SRC/vendor/$d" "$B/crate-$d"
        python3 "$R/tools/rust-exos/std/crate_exos.py" $d "$B/crate-$d" || exit 1
        crate_al_posto "$B/crate-$d" "$SRC/vendor/$d" "$V/$d"
    done
    d=$(ls -d "$RB"/costruzione-std/library/vendor/libc-*/ | head -1); d=${d%/}
    crate_al_posto "$RB/costruzione-std/libc" "$d" "$V/std-$(basename "$d")"
    local ARGS=(-Z build-std=std,panic_unwind --target x86_64-unknown-exos --release
                --config 'source.crates-io.replace-with="vendored-sources"'
                --config "source.vendored-sources.directory=\"$V\"")
    (cd "$SRC" && "$CARGO" +nightly rustc "${ARGS[@]}" -p librsvg-c --lib --features pixbuf \
        --crate-type cdylib -- -C link-arg=-Wl,-soname,librsvg-2.so.2) || exit 1
    (cd "$SRC" && "$CARGO" +nightly build "${ARGS[@]}" -p rsvg_convert) || exit 1
    local O=$CARGO_TARGET_DIR/x86_64-unknown-exos/release
    cp "$O/liblibrsvg_c.so" "$DEST/lib/librsvg-2.so.2.63.4"
    "$CROSS/bin/$STRIP" --strip-unneeded "$DEST/lib/librsvg-2.so.2.63.4"
    cp "$O/rsvg-convert" "$DEST/bin/"; "$CROSS/bin/$STRIP" "$DEST/bin/rsvg-convert"
    lib_condivisa_sua rsvg-2 2 "-lcairo-gobject -lcairo -lgio-2.0 -lglib-2.0 -lgobject-2.0 -lxml2 -lpangocairo-1.0 -lpango-1.0 -lgdk_pixbuf-2.0 -lgcc_s"

    # ! THE SVG LOADER OF GDK-PIXBUF (voce 171, 8 December 2026): without it
    # GTK 3 loads no SVG icon ("Could not load a pixbuf from
    # ...bullet-symbolic.svg") - the library alone was never enough. It is
    # the crate pixbufloader-svg (gdk-pixbuf-loader/src/lib.rs; io-svg.c next
    # to it is dead, meson does not build it), a cdylib that calls
    # librsvg-2.so.2, found by system-deps through librsvg-2.0.pc.
    lib_pc "$B/pc" librsvg-2.0 $VER "-I$SRC/include" "-L$DEST/lib -lrsvg-2"
    (cd "$SRC" && "$CARGO" +nightly build "${ARGS[@]}" -p pixbufloader-svg) || exit 1
    local PL=$DEST/lib/gdk-pixbuf-2.0/2.10.0
    mkdir -p "$PL/loaders"
    cp "$O/libpixbufloader_svg.so" "$PL/loaders/"
    "$CROSS/bin/$STRIP" --strip-unneeded "$PL/loaders/libpixbufloader_svg.so"
    "$CROSS/bin/$T-readelf" -d "$PL/loaders/libpixbufloader_svg.so" | grep -q 'Shared library: \[librsvg-2.so.2\]' \
        || { echo "libpixbufloader_svg.so non usa librsvg-2.so.2"; exit 1; }
    # loaders.cache is written by gdk-pixbuf-query-loaders, a program of
    # EX-OS that cannot run here: the same lines it prints for this module
    # (Debian's cache for 2.63 has them word for word: fill_info in
    # src/lib.rs). gdk-pixbuf reads it, then adds its built-in loaders
    # (builtin_loaders=all): PNG, JPEG, GIF, TIFF need no line.
    cat > "$PL/loaders.cache" <<FINE
# GdkPixbuf Image Loader Modules file
# Written by tools/librsvg-exos/costruisci.sh (EX-OS), as gdk-pixbuf-query-loaders would
# LoaderDir = /exos/lib/gdk-pixbuf-2.0/2.10.0/loaders
#
"/exos/lib/gdk-pixbuf-2.0/2.10.0/loaders/libpixbufloader_svg.so"
"svg" 6 "gdk-pixbuf" "Scalable Vector Graphics" "LGPL"
"image/svg+xml" "image/svg" "image/svg-xml" "image/vnd.adobe.svg+xml" "text/xml-svg" "image/svg+xml-compressed" ""
"svg" "svgz" "svg.gz" ""
" <svg" "*    " 100
" <!DOCTYPE svg" "*             " 100

FINE
    # a newer librsvg with other types or extensions: the lines above go stale
    grep -q 'const MIME_TYPES: \[\*const c_char; 7\]' "$SRC/gdk-pixbuf-loader/src/lib.rs" \
        && grep -q 'const EXTENSIONS: \[\*const c_char; 4\]' "$SRC/gdk-pixbuf-loader/src/lib.rs" \
        || { echo "pixbufloader-svg: fill_info e' cambiata, riscrivere loaders.cache"; exit 1; }

    # the headers, the two .h.in as meson fills them
    local MA=${VER%%.*} MI=${VER#*.}; MI=${MI%%.*}; local MC=${VER##*.}
    mkdir -p "$DEST/include/librsvg-2.0/librsvg"
    cp "$SRC"/include/librsvg/rsvg.h "$SRC"/include/librsvg/rsvg-cairo.h "$SRC"/include/librsvg/rsvg-pixbuf.h \
       "$DEST/include/librsvg-2.0/librsvg/"
    sed -e "s/@LIBRSVG_MAJOR_VERSION@/$MA/; s/@LIBRSVG_MINOR_VERSION@/$MI/; s/@LIBRSVG_MICRO_VERSION@/$MC/" \
        -e "s/@PACKAGE_VERSION@/$VER/" \
        "$SRC/include/librsvg/rsvg-version.h.in" > "$DEST/include/librsvg-2.0/librsvg/rsvg-version.h"
    sed -e "s/@LIBRSVG_HAVE_PIXBUF@/1/" \
        "$SRC/include/librsvg/rsvg-features.h.in" > "$DEST/include/librsvg-2.0/librsvg/rsvg-features.h"
    if grep -q "@[A-Z_]*@" "$DEST"/include/librsvg-2.0/librsvg/*.h; then
        grep -n "@[A-Z_]*@" "$DEST"/include/librsvg-2.0/librsvg/*.h; echo "un segnaposto non riempito"; exit 1
    fi
    mkdir -p "$DEST/lib/pkgconfig"
    cat > "$DEST/lib/pkgconfig/librsvg-2.0.pc" <<FINE
prefix=/exos
includedir=\${prefix}/include
libdir=\${prefix}/lib

Name: librsvg
Description: library that renders svg files
Version: $VER
Requires: glib-2.0 gio-2.0 gdk-pixbuf-2.0 cairo
Libs: -L\${libdir} -lrsvg-2
Cflags: -I\${includedir}/librsvg-2.0
FINE
    lib_fine "$CRATE" "$TP/librsvg/librsvg-$VER.sha256sum"
}

lib_tutte "$@"
