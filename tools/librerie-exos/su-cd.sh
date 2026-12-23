#!/bin/sh
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/librerie-exos/su-cd.sh — the third-party libraries on the tools CD
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/librerie-exos/su-cd.sh <cd tree> 32|64
#
# Called by `make iso` (build/iso, 32 bit) and tools/mktools64.sh
# (build-64/iso). For every library tools/<name>-exos/costruisci.sh built
# (cross_build/<name>-exos<bit>/exos, see tools/librerie-exos/comune.sh):
#
#     exos/lib/*.a, exos/include/...   (and exos/i386-exos/include on the
#                                       32-bit CD: the 32-bit gcc looks there)
#     exos/bin/...                     the programs, stripped
#     exos/src/<name>/                 the upstream archive, its signature,
#                                      the EX-OS build script
#     prova-librerie.cpp               the example (tools/prove/libreprova.cpp)
#
# One group per library in tools/iso/strumenti.txt: [zlib] [bzip2] [xz]
# [lz4] [zstd] [pcre2] [fmt], [libpng] [freetype] [graphite] [harfbuzz] (for Qt 5; graphite since 1/12/2026, HarfBuzz needs it), [ogg] [vorbis] [opus] [flac] [libvpx] [dav1d] [ffmpeg] [vlc], [mariadb-connector] (Connector/C and C++, the
# FreeBASIC header, the Rust crate), [mariadb] (tools/mariadb-exos: also exos/mariadb,
# the server and its share), [expat], [apr] (APR and APR-util), [apache]
# (tools/httpd-exos: exos/apache2, httpd and its tree, mod_php inside), [php]
# (tools/php-exos: exos/php, the CLI, php.ini, libphp.a), [valkey]
# (tools/valkey-exos: exos/valkey, the server, valkey-cli, the config), [qt5], [nano]
# (tools/nano-exos: exos/bin/nano, exos/nano with nanorc and the syntax), [mesa] (tools/mesa-exos:
# libEGL, libGLESv2 and provaegl), and [ssl] for OpenSSL (tools/openssl-exos:
# the Makefile and mktools64.sh also build provassl and provatls with it). A library not built is said on stderr, and the
# CD is made without it. [qt5] (tools/qt5-exos) is its own tree, exos/qt5:
# the libraries, the plugins, the headers and the fonts; what is only for
# building Qt itself (cmake, pkgconfig, .prl, .la, the support archives) stays
# out. ncurses has its own (tools/ncurses-exos/su-cd.sh):
# its terminfo and its links need more care.
# =============================================================================
CD="$1"
BIT="$2"
cd "$(dirname "$0")/../.." || exit 1
. tools/mancanti.sh
case "$BIT" in
    64) STRIP=${EXOS_FUORI}/cross_build/nasi5deb/exos-cross64/bin/x86_64-exos-strip ;;
    32) STRIP=${EXOS_FUORI}/cross_build/nasi5deb/exos-cross/bin/i386-exos-strip ;;
    *) echo "uso: $0 <albero> 32|64" >&2; exit 2 ;;
esac
[ -n "$CD" ] || exit 2
[ -x "$STRIP" ] || STRIP=strip
E="$CD/exos"
fatte=""
# ! mariadb (the server) has no lib/: its client library is
# mariadb-connector-c's (see tools/mariadb-exos/costruisci.sh)
# ! libpng, freetype AND harfbuzz (20 November 2026): Qt 5 links them since
# voce 85, but they never reached the CD, and a VLC installed by netupdate
# said "libQt5Widgets.so.5 ... not found", then libzstd, then libpng16. The
# VLC tests copied them by hand, so nobody saw it.
# ! ICU, NSS, NSPR, FONTCONFIG, SQLITE, LIBINTL, PYTHON AND PYTHON'S OWN
# (libffi, gdbm, mpdecimal, readline, libuuid) - 5 December 2026, ExOffice:
# built for months, linked by LibreOffice, and on no machine. The tests copied
# them from the sysroot by hand (tools/libreoffice-exos/prova.sh), the same
# trap as Qt's libpng above. libharfbuzz-icu went to [base] meanwhile.
for NOME in zlib bzip2 xz lz4 zstd pcre2 fmt libpng freetype graphite harfbuzz openssl mariadb-connector-c mariadb-connector-cpp mariadb \
        expat apr apr-util httpd php valkey nano vsftpd ogg vorbis opus flac libvpx dav1d ffmpeg vlc mesa \
        icu nspr nss sqlite fontconfig libintl libffi gdbm mpdecimal readline libuuid python \
        shared-mime-info glib pixman fribidi libjpeg-turbo libxml2 libepoxy libtiff libwebp libde265 libheif highway libjxl libdeflate imath openexr cfitsio libmng libwmf qoi ghostscript graphene cairo pango gdk-pixbuf atk hicolor-icon-theme adwaita-icon-theme gtk3 \
        brotli nghttp2 lcms2 json-c json-glib babl gegl exiv2 gexiv2 libmypaint mypaint-brushes libarchive curl glib-networking libfyaml libxmlb appstream gobject-introspection openjpeg poppler librsvg gtk4 glade gimp \
        gmp nettle libtasn1 libunistring libidn2 libidn gnutls argon2 wxwidgets libfilezilla fzssh filezilla tzdata; do
    # librsvg is Rust: 64 bit only until Rust builds for 32 (voce 159), and
    # GIMP wants it (domande D37)
    [ "$NOME$BIT" = librsvg32 ] && continue
    [ "$NOME$BIT" = gimp32 ] && continue
    N=${EXOS_FUORI}/cross_build/$NOME-exos$BIT/exos
    if [ ! -d "$N/src/$NOME" ]; then
        manca "$NOME a $BIT bit" "tools/$NOME-exos/costruisci.sh $BIT"
        continue
    fi
    mkdir -p "$E/lib" "$E/include" "$E/src"
    if [ -d "$N/lib" ]; then
        # cp -rp: a library's own subdirectories too (lib/rust/mariadb);
        # --remove-destination: an old link is replaced, not written through
        cp -rp --remove-destination "$N/lib/." "$E/lib/"
    fi
    if [ -d "$N/include" ]; then
        cp -rp --remove-destination "$N/include/." "$E/include/"
        # the 32-bit gcc's own include directory; FreeBASIC's .bi stay out
        if [ -d "$E/i386-exos/include" ]; then
            for x in "$N"/include/*; do
                # an empty include/ (glib-networking: GIO modules only)
                [ -e "$x" ] || continue
                [ "$(basename "$x")" = freebasic ] || cp -rp --remove-destination "$x" "$E/i386-exos/include/"
            done
        fi
    fi
    if [ -d "$N/bin" ]; then
        mkdir -p "$E/bin"
        for b in "$N"/bin/*; do
            # ! GIMP's version aliases (gimp-3, gimp-console-3...) are links, and
            # a link becomes a whole copy here and in netinst: 9 MB each for
            # names nobody calls on EX-OS. gimp and gimp-console stay
            [ "$NOME" = gimp ] && [ -L "$b" ] && case "$(basename "$b")" in *-3|gimp-test-clipboard*) continue ;; esac
            # apr-1-config and apu-1-config are scripts: as they are
            "$STRIP" -o "$E/bin/$(basename "$b")" "$b" 2> /dev/null || cp -p "$b" "$E/bin/"
            chmod 755 "$E/bin/$(basename "$b")"
        done
    fi
    # a program with its own tree: exos/mariadb, exos/apache2, exos/php,
    # exos/valkey, exos/nano, exos/vsftpd
    for d in mariadb apache2 php valkey nano vsftpd; do
        if [ -d "$N/$d" ]; then
            rm -rf "$E/$d"
            cp -rp "$N/$d" "$E/"
            # ! AN EMPTY DIRECTORY GETS A FILE (5 November 2026): the network
            # repository carries files, not directories, so apache2/logs - empty
            # until httpd runs - never reached a machine installed with
            # netupdate, and httpd stopped at once: "AH02291: Cannot access
            # directory '/exos/apache2/logs/'" (seen on the CQ60). `.tieni` is
            # an ordinary file every netupdate already knows how to bring.
            find "$E/$d" -type d -empty -exec sh -c 'echo "EX-OS: this directory must exist (netupdate brings files only)" > "$1/.tieni"' _ {} \;
        fi
    done
    # ICU's data (one file, the reduced set of tools/icu-exos): exos/share/icu,
    # found through ICU_DATA (ExOffice's launcher sets it)
    if [ -d "$N/share/icu" ]; then
        mkdir -p "$E/share"; rm -rf "$E/share/icu"; cp -rp "$N/share/icu" "$E/share/"
    fi
    # GLib's and GTK's data: the GSettings schemas, the themes, the icons
    # GTK draws with, the translations (exos/share, XDG_DATA_DIRS); the
    # .gir, Glade's catalogs, MyPaint's brushes, poppler-data (Chinese,
    # Japanese, Korean PDFs), AppStream's data, libwmf's fonts (a WMF is
    # drawn with them: without, "failed to load *any* font" and no picture),
    # Ghostscript's PostScript utilities (ps2epsi and co. run them), FileZilla's
    # resources (its icons and the default site manager, voce 178), tzdata's
    # time zones (TZ=Europe/Rome)
    for d in glib-2.0 gtk-3.0 gtk-4.0 icons themes locale mime gir-1.0 glade mypaint-data poppler appstream gimp libwmf ghostscript filezilla zoneinfo; do
        if [ -d "$N/share/$d" ]; then
            mkdir -p "$E/share"; cp -rp --remove-destination "$N/share/$d" "$E/share/"
        fi
    done
    # GIMP's own: its configuration (/exos/etc/gimp, sysconfdir) and the
    # debug tool it starts after a crash (/exos/libexec)
    for d in etc/gimp libexec; do
        if [ "$NOME" = gimp ] && [ -d "$N/$d" ]; then
            mkdir -p "$E/$(dirname "$d")"; cp -rp --remove-destination "$N/$d" "$E/$(dirname "$d")/"
        fi
    done
    # the Start menu's icons of the Sviluppo group (made by tools/png2ico.py
    # from each program's own icon; the catalog's menu lines name them)
    case $NOME in
        glade) I=tools/glade-exos/icone/glade;     S=glade ;;
        gimp)  I=tools/gimp-exos/icone/gimp;       S=gimp ;;
        filezilla) I=tools/filezilla-exos/icone/filezilla; S=filezilla ;;
        gtk3)  I=tools/gtk3-exos/icone/gtk3-demo;  S=gtk-3.0 ;;
        gtk4)  I=tools/gtk4-exos/icone/gtk4-demo;  S=gtk-4.0 ;;
        *)     I= ;;
    esac
    [ -n "$I" ] && mkdir -p "$E/share/$S" && cp "${I}_64.ico" "${I}_128.ico" "$E/share/$S/"
    rm -rf "$E/src/$NOME"
    cp -rp "$N/src/$NOME" "$E/src/"
    fatte="$fatte $NOME"
done
# fontconfig's configuration: exos/fontconfig, where the library looks
# (tools/fontconfig-exos/costruisci.sh, since 15 December 2026).
# ! cp -L: conf.d is made of links, and the repository carries files
# ! WITHOUT gschemas.compiled g_settings_new() ABORTS: GTK's file chooser and
# colour chooser read their settings at once. The compiled file (GVDB, the
# same on every architecture) is made here with the host's
# glib-compile-schemas, as a distribution's package does at install.
if [ -d "$E/share/glib-2.0/schemas" ]; then
    if command -v glib-compile-schemas > /dev/null 2>&1; then
        glib-compile-schemas "$E/share/glib-2.0/schemas" || exit 1
    else
        manca "glib-compile-schemas sull'host (gli schemi di GSettings)" "sudo apt install libglib2.0-bin"
    fi
fi
FCI=${EXOS_FUORI}/cross_build/costruzione-fontconfig/exos$BIT/inst/exos/fontconfig
if [ -f "$FCI/fonts.conf" ]; then
    rm -rf "$E/fontconfig"; mkdir -p "$E/fontconfig"
    cp -rL "$FCI/fonts.conf" "$FCI/conf.d" "$E/fontconfig/"
else
    manca "la configurazione di fontconfig a $BIT bit ($FCI)" "tools/fontconfig-exos/costruisci.sh $BIT"
fi
# Qt 5: /exos/qt5 (its prefix), the sources in exos/src/qt5
Q=${EXOS_FUORI}/cross_build/qt5-exos$BIT/exos
if [ -f "$Q/qt5/lib/libQt5Core.so.5" ] && [ -d "$Q/src/qt5" ]; then
    rm -rf "$E/qt5" "$E/src/qt5"
    mkdir -p "$E/src"
    cp -rp "$Q/qt5" "$E/"
    rm -rf "$E/qt5/lib/cmake" "$E/qt5/lib/pkgconfig" "$E/qt5/lib/metatypes" "$E/qt5/mkspecs"
    rm -f "$E"/qt5/lib/*.prl "$E"/qt5/lib/*.la "$E"/qt5/lib/*.a
    cp -rp "$Q/src/qt5" "$E/src/"
    fatte="$fatte qt5"
else
    manca "qt5 a $BIT bit" "tools/qt5-exos/costruisci.sh $BIT"
fi
# VLC from the desktop (voce 79): the launcher the menu entry starts, and the
# icons (tools/vlc-exos/icone, from VLC's own share/icons/256x256/vlc.png).
# Group [vlc] of the catalogue: solo = bin/vlcapri, solo = share/vlc.
if [ -x ${EXOS_FUORI}/cross_build/vlc-exos$BIT/exos/bin/vlc ]; then
    if [ "$BIT" = 64 ]; then L=${EXOS_FUORI}/build-64/exwin/bin/vlcapri; else L=${EXOS_FUORI}/build/vlcapri/vlcapri; fi
    if [ -f "$L" ]; then
        "$STRIP" -o "$E/bin/vlcapri" "$L" 2> /dev/null || cp -p "$L" "$E/bin/vlcapri"
        chmod 755 "$E/bin/vlcapri"
    else
        echo "     vlcapri assente ($L): VLC senza voce di menu che funzioni" >&2
    fi
    mkdir -p "$E/share/vlc"
    cp tools/vlc-exos/icone/vlc_64.ico tools/vlc-exos/icone/vlc_128.ico "$E/share/vlc/"
fi
# ExPdfViewer (voce 188): the PDF reader of ExWin, whose pages Poppler's
# pdftoppm draws. Group [poppler]: solo = bin/expdfviewer, share/expdfviewer.
if [ -x ${EXOS_FUORI}/cross_build/poppler-exos$BIT/exos/bin/pdftoppm ]; then
    if [ "$BIT" = 64 ]; then L=${EXOS_FUORI}/build-64/exwin/bin/expdfviewer; else L=${EXOS_FUORI}/build/expdfviewer/expdfviewer; fi
    if [ -f "$L" ]; then
        "$STRIP" -o "$E/bin/expdfviewer" "$L" 2> /dev/null || cp -p "$L" "$E/bin/expdfviewer"
        chmod 755 "$E/bin/expdfviewer"
    else
        echo "     expdfviewer assente ($L): Poppler senza lettore di PDF" >&2
    fi
    mkdir -p "$E/share/expdfviewer"
    cp tools/expdfviewer/expdfviewer_64.ico tools/expdfviewer/expdfviewer_128.ico "$E/share/expdfviewer/"
fi
[ -n "$fatte" ] && cp tools/prove/libreprova.cpp "$CD/prova-librerie.cpp"
[ -n "$fatte" ] && echo "     librerie:$fatte (con i sorgenti)"
exit 0
