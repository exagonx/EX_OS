#!/bin/bash
# =============================================================================
# tools/appstream-exos/costruisci.sh - AppStream for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/appstream-exos/costruisci.sh [32|64]     both by default
#
# The metadata of software components (metainfo.xml): GIMP 3 reads its
# extensions' with it. libappstream.so.5 (the soname of upstream),
# include/appstream, appstreamcli, the ITS rules for gettext. Built shared by
# meson itself (its own exports, lib_condivisa_sua).
#
# Over GLib, libxml2, libfyaml, libxmlb, curl and zstd (tools/*-exos). Left
# out: systemd (none on EX-OS), stemming (Snowball's libstemmer is not on
# EX-OS: searches match whole words), the compose library, Qt, the display
# size detection of Wayland, introspection (D35), the manuals.
#
# exos-1.2.3.patch: the physical memory (the <requires><memory> of a
# component) from sysconf(_SC_PHYS_PAGES), as on Solaris - as-system-info.c
# stopped with #error on an OS it does not know; the product in 64 bits.
#
# The archive: appstream-1.2.3.tar.gz, the archive of the tag v1.2.3 from
# https://github.com/ximion/appstream (no source asset in the release):
# sha256 12f01e12...f6ab, tag object 2be540eb...af04.
# =============================================================================
NOME=appstream
VER=1.2.3
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/appstream/appstream-$VER.tar.gz
PATCH=$R/tools/appstream-exos/exos-$VER.patch

# ! A CROSS BUILD WANTS appstreamcli OF THE SAME VERSION ON THE HOST
# (data/meson.build: it writes its own metainfo with the release notes of
# NEWS; Debian 13 has 1.0.5). Built once into cross_build/strumenti from the
# same archives as the target's, the three libraries Debian lacks
# (libfyaml, libxmlb, curl without TLS: only news-to-metainfo runs) static
# inside; GLib, libxml2, xz, zstd and zlib of the host.
ospite_appstream() {
    local d=$TC/strumenti/appstream-$VER-ospite b
    export PATH="$d/inst/bin:$PATH"
    [ -x "$d/inst/bin/appstreamcli" ] && return
    for b in libglib2.0-dev:glib-2.0 libxml2-dev:libxml-2.0 liblzma-dev:liblzma libzstd-dev:libzstd zlib1g-dev:zlib; do
        pkg-config --exists "${b#*:}" || manca "${b#*:} dell'host" "apt install ${b%%:*}"
    done
    rm -rf "$d"; mkdir -p "$d/src" "$d/inst"
    tar xzf "$TP/libfyaml/libfyaml-0.9.6.tar.gz" -C "$d/src" && tar xJf "$TP/libxmlb/libxmlb-0.3.30.tar.xz" -C "$d/src" &&
        tar xJf "$TP/curl/curl-8.23.0.tar.xz" -C "$d/src" && tar xzf "$ARCHIVIO" -C "$d/src" ||
        { echo "appstream ospite: mancano gli archivi (costruire prima libfyaml, libxmlb e curl)"; exit 1; }
    (
        set -e
        export PKG_CONFIG_PATH="$d/inst/lib/pkgconfig"
        cmake -S "$d/src/libfyaml-0.9.6" -B "$d/fyaml" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$d/inst" \
            -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
            -DENABLE_PORTABLE_TARGET=ON -DBUILD_TESTING=OFF -DENABLE_NETWORK=OFF -DENABLE_LIBCLANG=OFF
        make -C "$d/fyaml" -j4 install
        cmake -S "$d/src/curl-8.23.0" -B "$d/curl" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$d/inst" \
            -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF \
            -DBUILD_TESTING=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF \
            -DCURL_ENABLE_SSL=OFF -DUSE_NGHTTP2=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DCURL_USE_LIBPSL=OFF \
            -DUSE_LIBIDN2=OFF -DCURL_USE_LIBSSH2=OFF -DCURL_DISABLE_LDAP=ON
        make -C "$d/curl" -j4 install
        meson setup "$d/xmlb" "$d/src/libxmlb-0.3.30" --prefix="$d/inst" --libdir=lib -Ddefault_library=static \
            -Dgtkdoc=false -Dintrospection=false -Dtests=false -Dcli=false -Dlzma=enabled -Dzstd=enabled
        ninja -C "$d/xmlb" install
        meson setup "$d/as" "$d/src/appstream-$VER" --prefix="$d/inst" --libdir=lib -Ddefault_library=static \
            -Dstemming=false -Dsystemd=false -Dgir=false -Dcompose=false -Dbash-completion=false \
            -Dzstd-support=true -Dblake3-support=false -Ddisplay-detection=none -Ddocs=false \
            -Dapidocs=false -Dinstall-docs=false -Dman=false
        # appstreamcli only: the tests (no option leaves them out) miss
        # libfyaml's include path
        ninja -C "$d/as" tools/appstreamcli
        install -D "$d/as/tools/appstreamcli" "$d/inst/bin/appstreamcli"
        # data/meson.build asks for it as a native dependency too
        install -D -m 644 "$d/as/meson-private/appstream.pc" "$d/inst/lib/pkgconfig/appstream.pc"
    ) > "$d/costruisci.log" 2>&1 || { tail -25 "$d/costruisci.log"; echo "appstreamcli per l'host non si costruisce"; exit 1; }
    "$d/inst/bin/appstreamcli" --version | grep -q "$VER" || { echo "appstreamcli dell'host: versione sbagliata"; exit 1; }
}

costruisci() {
    command -v gperf > /dev/null || manca "gperf" "apt install gperf (sulla macchina di costruzione)"
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_itstool    # the translated metainfo (data/meson.build)
    ospite_appstream
    lib_per "$1"
    lib_sorgente
    patch -d "$SRC" -p1 --quiet < "$PATCH" || { echo "la patch $PATCH non si applica"; exit 1; }
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0 -lintl"
    done
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" libcurl 8.23.0 "-I$I" "-L$L -lcurl"
    lib_pc "$B/pc" libxml-2.0 2.15.4 "-I$I/libxml2" "-L$L -lxml2"
    lib_pc "$B/pc" libfyaml 0.9.6 "-I$I" "-L$L -lfyaml"
    lib_pc "$B/pc" xmlb 0.3.30 "-I$I/libxmlb-2 -I$I/glib-2.0" "-L$L -lxmlb -lgio-2.0 -lgobject-2.0 -lglib-2.0"  # Requires: gio-2.0, as upstream: libappstream takes gio from it
    lib_pc "$B/pc" libzstd 1.5.7 "-I$I" "-L$L -lzstd"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dbuild.pkg_config_path="$TC/strumenti/appstream-$VER-ospite/inst/lib/pkgconfig" \
        -Dstemming=false -Dsystemd=false -Dvapi=false -Dqt=false -Dcompose=false \
        -Dbash-completion=false -Dapt-support=false -Dgir=false -Dtools=true \
        -Dzstd-support=true -Dblake3-support=false -Ddisplay-detection=none -Ddocs=false \
        -Dapidocs=false -Dinstall-docs=false -Dman=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/pkgconfig"
    lib_condivisa_sua appstream 5 "-lxmlb -lfyaml -lxml2 -lcurl -lzstd -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lm"
    lib_fine "$PATCH"
}
lib_tutte "$1"
