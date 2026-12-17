#!/bin/bash
# =============================================================================
# tools/alsa-exos/costruisci.sh - alsa-lib for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/alsa-exos/costruisci.sh [32|64]      both by default
#     SOLO_PLUGIN=1 ... [32|64]                  pcm_exos.c only
#
# See tools/librerie-exos/comune.sh for where everything ends up.
#
# D58 (OpenJDK built as for Linux): the JDK's libjsound speaks ALSA, so
# EX-OS gets alsa-lib, and its "default" device goes to EX-OS's sound
# mixer through a PCM plugin of ours (pcm_exos.c, built here; the "exos"
# device, "default" is plug over it). There is no /dev/snd: the hw plugin
# finds no card, as on a Linux without one. Test: tools/alsa-exos/prova.sh
#
# The archive: alsa-lib-1.2.16.1.tar.bz2 from
# https://www.alsa-project.org/files/pub/lib/ (sha256 f740db7f...36480e,
# the same as Debian's alsa-lib_1.2.16.1.orig.tar.bz2 in its .dsc)
# =============================================================================
NOME=alsa
VER=1.2.16.1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/alsa-lib/alsa-lib-1.2.16.1.tar.bz2
SHA=f740db7f488255944ffd4428416ee3390a96742856916433df468c281436480e

costruisci() {
    lib_per "$1"
    # SOLO_PLUGIN=1: pcm_exos.c only, over the libasound already built
    if [ -n "${SOLO_PLUGIN:-}" ] && [ -f "$DEST/lib/libasound.so.2" ]; then plugin_exos; return; fi
    [ "$(sha256sum "$ARCHIVIO" | cut -d' ' -f1)" = $SHA ] || manca "l'archivio giusto" "sha256 diverso: riscaricalo"
    lib_sorgente
    lib_config_sub
    lib_libtool_exos
    lib_libc_di_oggi        # sys/endian.h, _IOC in sys/ioctl.h, O_ASYNC: 17 December 2026
    mkdir -p "$B/obj"
    # dmix, dsnoop, dshare and shm want SysV shared memory between programs:
    # EX-OS's mixer already mixes, the plugin goes to it instead
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos --with-configdir=/exos/share/alsa --with-plugindir=/exos/lib/alsa-lib \
        CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS -D__unix__" \
        CPPFLAGS="-I$B/libc/include" LDFLAGS="-L$B/libc" \
        --enable-shared --disable-static --disable-python --disable-alisp \
        --disable-old-symbols --without-versioned \
        --with-pcm-plugins="copy linear route mulaw alaw adpcm rate plug multi file null empty extplug ioplug mmap_emul asym iec958 softvol lfloat" \
        ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -f "$DEST"/lib/*.la
    # EX-OS keeps no /etc: the package's own conf.d and the administrator's
    # /boot/asound.conf go first in the list of files alsa.conf loads
    # (datadir: ALSA_CONFIG_DIR moves it, as the tests do)
    sed -i 's|^\t\t\t"/var/lib/alsa/conf.d"$|\t\t\t{ @func concat strings [ { @func datadir } "/conf.d" ] }\n\t\t\t"/boot/asound.conf"\n&|' "$DEST/share/alsa/alsa.conf"
    grep -q '{ @func datadir } "/conf.d"' "$DEST/share/alsa/alsa.conf" || { echo "! alsa.conf: la lista dei file e' cambiata"; exit 1; }
    mkdir -p "$DEST/share/alsa/conf.d" "$DEST/lib/alsa-lib"
    cat > "$DEST/share/alsa/conf.d/50-exos.conf" <<'CONF'
# EX-OS: the default device is the system's sound mixer (tools/alsa-exos)
pcm.exos {
	type exos
	hint.description "EX-OS: il mixer del sistema"
}
pcm.!default {
	type plug
	slave.pcm "exos"
	hint.description "EX-OS: il mixer del sistema (ogni formato)"
}
CONF
    plugin_exos
    lib_fine
}

# the plugin, against this libasound and today's libc
# -DPIC: global.h registers a static module in snd_dlsym_start otherwise
plugin_exos() {
    $CC $CFLAGS -fPIC -DPIC -shared -I"$DEST/include" -I"$B/libc/include" -I"$R/drivers/audio" \
        "$R/tools/alsa-exos/pcm_exos.c" -L"$DEST/lib" -lasound -L"$B/libc" -lpthread $NONSHARED \
        -Wl,-soname,libasound_module_pcm_exos.so \
        -o "$DEST/lib/alsa-lib/libasound_module_pcm_exos.so" 2> "$B/plugin.log" \
        || { cat "$B/plugin.log"; exit 1; }
    grep -i warning "$B/plugin.log" | head -5
}
lib_tutte "$1"
