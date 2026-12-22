#!/bin/bash
# =============================================================================
# tools/filezilla-exos/costruisci.sh - FileZilla (FTP, FTPS and SFTP client)
# for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/filezilla-exos/costruisci.sh [32|64]      both by default
#
# /exos/bin/filezilla with its resources and translations in
# /exos/share/filezilla and /exos/share/locale (voce 178), on wxWidgets 3.2
# (GTK 3, ExWin), libfilezilla, fzssh, GnuTLS, Nettle and SQLite.
#
# Before it, in this order (each at 32 and 64 bit):
#     tools/{gmp,nettle,libtasn1,libunistring,libidn2,gnutls}-exos/costruisci.sh
#     tools/{argon2,libfilezilla,fzssh,wxwidgets}-exos/costruisci.sh
#
# The archive: filezilla_3.72.1.orig.tar.xz from Debian's pool (the
# project's download page is behind an anti-bot script), sha256 equal to
# the one in filezilla_3.72.1-1.dsc, signed by Anibal Monsalve Salazar
# (C6045C813887B77C2DFF97A57C56ACFE947897D8).
#
# ! NO UPDATE CHECK: it would offer FileZilla's Linux builds, which do not
# run on EX-OS; updates come through netupdate. No D-Bus (GNOME's session
# manager), no Storj.
# ! pugixml: the copy FileZilla carries (EX-OS has no system one).
# =============================================================================
NOME=filezilla
VER=3.72.1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/filezilla/filezilla_$VER.orig.tar.xz

costruisci() {
    local I L P W WXC l
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_per "$1"
    W=$TC/wxwidgets-exos$BIT/exos
    WXC=$W/lib/wx/config/$T-gtk3-unicode-3.2     # wx names it after the host
    [ -f "$WXC" ] || manca "wxWidgets a $BIT bit" "tools/wxwidgets-exos/costruisci.sh $BIT"
    for l in filezilla fzssh-client gnutls sqlite3; do
        ls "$CROSS/$T/lib/lib$l.so".[0-9]* > /dev/null 2>&1 || manca "lib$l a $BIT bit" "vedi l'ordine in testa a questo file"
    done
    lib_sorgente
    lib_config_sub
    # ! the shell extension's sub-configure (Windows only, here just
    # --disable-shellext) ran without --host: it inherited the EX-OS gcc and
    # died on "cannot run C compiled programs". Any cross build hits it.
    sed -i 's|"$ac_abs_confdir/src/fzshellext/configure" --disable-shellext |"$ac_abs_confdir/src/fzshellext/configure" --disable-shellext --host="$host_alias" --build="$build_alias" |' "$SRC/configure"
    grep -q 'disable-shellext --host=' "$SRC/configure" || { echo "filezilla: la riga di fzshellext non entra"; exit 1; }
    I=$CROSS/$T/include L=$CROSS/$T/lib P=$B/pc
    lib_pc "$P" libfilezilla 0.59.0 "-I$I" "-L$L -lfilezilla"
    lib_pc "$P" libfzssh-client 1.5.2 "-I$I" "-L$L -lfzssh-client -lfzssh -lfzssh-crypt"
    lib_pc "$P" gnutls 3.8.14 "-I$I" "-L$L -lgnutls"
    lib_pc "$P" nettle 4.0 "-I$I" "-L$L -lnettle"
    lib_pc "$P" hogweed 4.0 "-I$I" "-L$L -lhogweed"
    lib_pc "$P" sqlite3 3.54.1 "-I$I" "-L$L -lsqlite3"
    lib_pc "$P" gtk+-3.0 3.24.52 "-I$I/gtk-3.0 -I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo -I$I/freetype2 -I$I/fribidi -I$I/gdk-pixbuf-2.0 -I$I/atk-1.0 -I$I/glib-2.0" \
        "-L$L -lgtk-3 -lgdk-3 -lpango-1.0 -lgobject-2.0 -lglib-2.0"
    mkdir -p "$B/obj"
    # xdg-open is looked for on the build machine only to know it exists
    ( cd "$B/obj" && PKG_CONFIG_LIBDIR=$P PKG_CONFIG_PATH= "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC=$CC CXX=$CXX AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" CXXFLAGS="$CFLAGS" CPPFLAGS="-I$I" LDFLAGS="-L$L -shared-libgcc" \
        --with-wx-config="$WXC" --with-wx-prefix="$W" \
        --with-pugixml=builtin --without-dbus --disable-storj \
        --disable-manualupdatecheck --disable-autoupdatecheck --enable-locales \
        ac_cv_path_xdgopen=/exos/bin/xdg-open ) > "$B/configura.log" 2>&1 \
        || { tail -30 "$B/configura.log"; exit 1; }
    # ! locales/: make finds the shipped filezilla.pot in the sources (VPATH),
    # the rule then reads "filezilla.pot" in the build folder: msgmerge
    # "error while opening filezilla.pot" for every language
    cp -p "$SRC/locales/filezilla.pot" "$B/obj/locales/"
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -a -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share/man" "$DEST/share/appdata" "$DEST/share/metainfo"
    # its private static libraries are already inside bin/filezilla: 80 MB at
    # 32 bit and 127 at 64 of nothing on the CD
    rm -f "$DEST"/lib/libfzclient-*private.a "$DEST"/lib/libfzclient-*private.la
    rmdir "$DEST/lib" 2> /dev/null
    lib_fine
}
lib_tutte "$1"
