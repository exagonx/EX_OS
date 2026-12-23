#!/bin/sh
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/mkiso64.sh — il CD avviabile di EX-OS a 64 bit (@EXOS-64)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/mkiso64.sh            dist/exos64.iso        il kernel INTERO
#     tools/mkiso64.sh prove      dist/exos64-prove.iso  il kernel di prova
#
# ! LA VERSIONE A 64 BIT NON HA DISCHETTI (l'utente, 10 ottobre 2026: «crea
# solo iso e usbkey, sui nuovi pc il floppy non esiste piu'»). I suoi supporti
# sono il CD e la chiavetta. Questo fa il CD; la chiavetta arriva quando a
# 64 bit ci sara' `install` (vedi @EXOS-64 in in_lavorazione.txt).
#
# ! DENTRO IL CD C'E' ANCORA UN'IMMAGINE DI 1,44 MB, E NON E' UN DISCHETTO: e'
# l'immagine di avvio El Torito, la stessa strada del CD a 32 bit. Il BIOS la
# presenta al caricatore come unita' A:, Stage 1 e Stage 2 (gli stessi del
# 32 bit, byte per byte) ci leggono LOADER.BIN e KERNEL.BIN, e li' finisce:
# il kernel non trova nessun lettore di dischetti e monta il CD come radice.
# Nessuno la vede e nessuno la scrive su un supporto: sta in build-64/avvio/.
# =============================================================================
set -e
cd "$(dirname "$0")/.."

QUALE="${1:-intero}"
case "$QUALE" in
    intero) KERNEL=${EXOS_FUORI}/build-64/kernel-intero.bin; ISO=dist/exos64.iso;       ETICHETTA="EXOS64" ;;
    prove)  KERNEL=${EXOS_FUORI}/build-64/kernel.bin;        ISO=dist/exos64-prove.iso; ETICHETTA="EXOS64 PROVE" ;;
    *) echo "uso: $0 [intero|prove]" >&2; exit 2 ;;
esac
# Stage 2 del CD: quello assemblato apposta da `make iso64` (senza volume in
# RAM), non quello di build/, che dipende da cio' che si e' costruito per ultimo.
# ! Both for the 2,88 MB image (7 December 2026): no fallback to build/, whose
# loaders are for 1,44 MB.
STAGE1=${EXOS_FUORI}/build-64/avvio/stage1-cd.bin
STAGE2=${EXOS_FUORI}/build-64/avvio/stage2-cd.bin
for f in "$STAGE1" "$STAGE2" "$KERNEL"; do
    [ -f "$f" ] || { echo "mkiso64: manca $f" >&2; exit 1; }
done

# --- l'immagine di avvio (interna) ---------------------------------------------
mkdir -p ${EXOS_FUORI}/build-64/avvio dist
AVVIO=${EXOS_FUORI}/build-64/avvio/avvio-$QUALE.img
# ! 2,88 MB (7 December 2026): 1,44 no longer held loader, kernel and
# RDBOOT.LZ4. The geometry of tools/mkchiave.sh and boot.asm DISCHETTO=288:
# 36 sectors, clusters of two, 15 root sectors, FAT of 9.
dd if=/dev/zero of="$AVVIO" bs=512 count=5760 status=none
mformat -i "$AVVIO" -v "EXOS64  " -T 5760 -h 2 -s 36 -c 2 -r 15 -L 9 -m 0xf0 ::
dd if="$STAGE1" of="$AVVIO" bs=512 count=1 conv=notrunc status=none
mcopy -i "$AVVIO" "$STAGE2" ::/LOADER.BIN
mcopy -i "$AVVIO" "$KERNEL" ::/KERNEL.BIN
# Il sistema di base (@RDBOOT): Stage 2 lo porta in RAM anche dal CD, e il
# kernel lo monta su /rdboot. Solo sul CD intero.
if [ "$QUALE" = "intero" ] && [ -f ${EXOS_FUORI}/build-64/rdboot.lz4 ]; then
    mcopy -i "$AVVIO" ${EXOS_FUORI}/build-64/rdboot.lz4 ::/RDBOOT.LZ4
fi

# --- il contenuto del CD: la radice che il kernel monta -------------------------
# ! PER IL SISTEMA L'ALBERO E' build-64/iso-exos, lo stesso nome di quello a
# 32 bit (build/iso-exos): e' da li' che tools/mknetinst.sh prende cio' che
# pubblica, e cosi' `make netinst64` non ha un elenco suo da tenere uguale.
if [ "$QUALE" = "intero" ]; then RADICE=${EXOS_FUORI}/build-64/iso-exos; else RADICE=${EXOS_FUORI}/build-64/iso-prove; fi
rm -rf "$RADICE"
mkdir -p "$RADICE/doc"
printf 'EX-OS a 64 bit - %s\r\nNon e'"'"' ancora un sistema: vedi @EXOS-64 in in_lavorazione.txt\r\n' \
    "$ETICHETTA" > "$RADICE/doc/leggimi.txt"
if [ "$QUALE" = "intero" ]; then
    # come sul CD a 32 bit: il kernel e il caricatore anche come file, perche'
    # `install` e `netupdate` li copiano da qui, non dall'immagine di avvio
    cp "$KERNEL" "$RADICE/KERNEL.BIN"
    cp "$STAGE2" "$RADICE/LOADER.BIN"
    # ! I DATI SONO GLI STESSI DEL CD A 32 BIT, e si prendono da li'
    # (build/iso-exos, fatto da `make iso-exos`): kernel.cfg, gli script di
    # avvio, i manuali, i caratteri, le icone, i certificati. Si copia tutto
    # cio' che NON e' un programma - un programma si riconosce dai primi
    # quattro byte, 0x7F 'E' 'L' 'F' - cosi' non c'e' un secondo elenco da
    # tenere uguale: un file di dati nuovo sul CD a 32 bit arriva qui da solo.
    # I programmi a 32 bit restano fuori: qui girerebbero solo per dire che
    # non sono di questa macchina.
    if [ -d ${EXOS_FUORI}/build/iso-exos ]; then
        (cd ${EXOS_FUORI}/build/iso-exos && find . -type f ! -name KERNEL.BIN ! -name LOADER.BIN) | while read -r f; do
            if [ "$(head -c 4 "${EXOS_FUORI}/build/iso-exos/$f" | od -An -tx1 | tr -d ' \n')" != "7f454c46" ]; then
                mkdir -p "$RADICE/$(dirname "$f")"
                cp "${EXOS_FUORI}/build/iso-exos/$f" "$RADICE/$f"
            fi
        done
        # ! E LE DIRECTORY VUOTE: il ciclo qui sopra copia file, e /USB e'
        # vuota per forza (automount ci monta le chiavette, e da CD non la
        # puo' creare). Senza questa riga a 64 bit automount usciva subito.
        (cd ${EXOS_FUORI}/build/iso-exos && find . -mindepth 1 -type d -empty) | while read -r d; do
            mkdir -p "$RADICE/$d"
        done
    else
        echo "mkiso64: manca ${EXOS_FUORI}/build/iso-exos (make iso-exos): il CD avra' solo i programmi" >&2
    fi
    mkdir -p "$RADICE/bin" "$RADICE/dev" "$RADICE/drivers"
    if [ -f ${EXOS_FUORI}/build-64/rdboot.lz4 ]; then
        mkdir -p "$RADICE/boot"
        cp ${EXOS_FUORI}/build-64/rdboot.lz4 "$RADICE/boot/rdboot.lz4"
        # il minimale a 64 bit e' il sistema di base a 64 bit
        { printf 'kernel.bin\nloader.bin\nrdboot.lz4\nboot/kernel.cfg\nboot/kernel.txt\nboot/logo.exl\n'
          cat ${EXOS_FUORI}/build-64/rdboot.lista; } | sort -u > "$RADICE/boot/minimale.txt"
    fi
    # i comandi a 64 bit (tools/costruisci-utente64.sh), shell compresa
    if [ -d ${EXOS_FUORI}/build-64/bin ] && [ -f ${EXOS_FUORI}/build-64/bin/sh ]; then
        cp ${EXOS_FUORI}/build-64/bin/* "$RADICE/bin/"
        # one program for mount and umount, by argv[0] (as the 32-bit CD,
        # Makefile iso-exos): without this copy the 64-bit system had no
        # umount, and a volume was never unmounted cleanly
        [ -f ${EXOS_FUORI}/build-64/bin/mount ] && cp ${EXOS_FUORI}/build-64/bin/mount "$RADICE/bin/umount"
    fi
    # la scrivania: i programmi di ExWin e il server grafico (che si costruisce
    # come un driver ma sta con loro, come sul CD a 32 bit)
    if [ -d ${EXOS_FUORI}/build-64/exwin/bin ]; then
        mkdir -p "$RADICE/exwin/bin"
        cp ${EXOS_FUORI}/build-64/exwin/bin/* "$RADICE/exwin/bin/" 2>/dev/null || true
        # ! THE LAUNCHERS OF THE PACKAGES ARE NOT THE SYSTEM'S (voce 79):
        # costruisci-utente64.sh builds every exwin/bin/*, but exilla belongs
        # to the exilla package (/exwin/app/exilla), vlcapri to vlc and
        # expdfviewer to poppler (/exos/bin, voce 188). On the 32-bit CD the
        # Makefile builds them aside.
        rm -f "$RADICE/exwin/bin/exilla" "$RADICE/exwin/bin/exbird" "$RADICE/exwin/bin/vlcapri" "$RADICE/exwin/bin/expdfviewer"
        [ -f ${EXOS_FUORI}/build-64/drivers/wserver.drv ] && cp ${EXOS_FUORI}/build-64/drivers/wserver.drv "$RADICE/exwin/bin/wserver"
    fi
    # /lib/ld-exos.so (voce 105): the shared libc and the interpreter that
    # the kernel (0.350) starts for every program linked without -static
    bash tools/costruisci-ld.sh 64 ${EXOS_FUORI}/build-64/ld > /dev/null || exit 1
    mkdir -p "$RADICE/lib"
    cp ${EXOS_FUORI}/build-64/ld/ld-exos.so "$RADICE/lib/"
    # /lib/libresolv.so.2: names the libc, where res_query is (Thunderbird, Qt)
    cp ${EXOS_FUORI}/build-64/ld/libresolv.so.2 "$RADICE/lib/"
    # /lib/libgpm.so.2: gpm's client side (voce 173, FreeBASIC's GETMOUSE)
    cp ${EXOS_FUORI}/build-64/ld/libgpm.so.2 "$RADICE/lib/"
    # libm.so.4 (openlibm, 3 November 2026): programs linked to shared
    # objects and the libraries they load take their math from it
    # (lib/libc_dl.c). Only the file DT_NEEDED names: no symbolic links here.
    if [ -f ${EXOS_FUORI}/cross_build/libm-exos64/exos/lib/libm.so.4 ]; then
        mkdir -p "$RADICE/lib"
        cp ${EXOS_FUORI}/cross_build/libm-exos64/exos/lib/libm.so.4 "$RADICE/lib/"
    fi
    # libstdc++.so.6 and libgcc_s.so.1 (4 November 2026, voce 85): the C++
    # runtime of programs and libraries that are not -static (Qt), from
    # tools/librerie-exos/cxx-condivise.sh. In /lib like libm: a C++ program
    # rebuilt with the threaded toolchain asks for them at start.
    for f in libstdc++.so.6 libgcc_s.so.1; do
        if [ -f ${EXOS_FUORI}/cross_build/cxx-exos64/exos/lib/$f ]; then
            mkdir -p "$RADICE/lib"
            cp ${EXOS_FUORI}/cross_build/cxx-exos64/exos/lib/$f "$RADICE/lib/"
        else
            echo "  ! CD senza $f: serve solo ai pacchetti in C++ (tools/exilla/gcc-fili.sh, poi tools/librerie-exos/cxx-condivise.sh 64)"
        fi
    done
    # the shared objects (exjs.so, quickjs.so): ELF libraries for dlopen
    if ls ${EXOS_FUORI}/build-64/exwin/lib/*.so > /dev/null 2>&1; then
        mkdir -p "$RADICE/exwin/lib"
        cp ${EXOS_FUORI}/build-64/exwin/lib/*.so "$RADICE/exwin/lib/"
    fi
    # i driver: in /dev (da dove kernel.cfg e i comandi li caricano) e in
    # /drivers (da dove `install` li copia), come sul CD a 32 bit
    if [ -d ${EXOS_FUORI}/build-64/drivers ]; then
        cp ${EXOS_FUORI}/build-64/drivers/*.drv "$RADICE/dev/" 2>/dev/null || true
        cp ${EXOS_FUORI}/build-64/drivers/*.drv "$RADICE/drivers/" 2>/dev/null || true
    fi
    # il modulo che scrive ext2/3/4 (kernel 0.263): in /dev, dove il kernel
    # lo cerca all'avvio e da dove `install` lo copia insieme al kernel
    [ -f ${EXOS_FUORI}/build-64/moduli/ext4.mod ] && cp ${EXOS_FUORI}/build-64/moduli/ext4.mod "$RADICE/dev/"
    # ACPICA (voce 149): power off through _PTS and _S5
    [ -f ${EXOS_FUORI}/build-64/moduli/acpi.mod ] && cp ${EXOS_FUORI}/build-64/moduli/acpi.mod "$RADICE/dev/"
    # il primo programma a 64 bit resta, col suo nome: e' una prova che non
    # dipende dalla libc. Se la shell non c'e' ancora, fa lui da /bin/sh.
    if [ -f ${EXOS_FUORI}/build-64/prove/primo ]; then
        cp ${EXOS_FUORI}/build-64/prove/primo "$RADICE/bin/primo64"
        [ -f "$RADICE/bin/sh" ] || cp ${EXOS_FUORI}/build-64/prove/primo "$RADICE/bin/sh"
    fi
    # (Fino al 10 ottobre 2026 qui si lasciava build-64/NON-ANCORA-UN-SISTEMA.txt,
    # che fermava exagonx/repo-update.sh -64 prima di pubblicare. Tolto quando
    # il sistema a 64 bit si e' avviato sul PC vero e l'utente ha chiesto il
    # repository: senza, netupdate non ha da dove prendere il resto.)
    rm -f ${EXOS_FUORI}/build-64/NON-ANCORA-UN-SISTEMA.txt
fi

# UEFI (voce 192): the same CD starts there too, from a second image the BIOS
# never looks at. With the kernel and rdboot of just now: a module wants the
# kernel it was built with.
bash tools/mkuefi.sh cd
python3 tools/mkiso.py "$ISO" --da "$RADICE" --avvio "$AVVIO" --uefi "${EXOS_FUORI}/build-64/avvio/uefi-cd.img" --etichetta "$ETICHETTA" > /dev/null
echo "mkiso64: $ISO ($(stat -c%s "$ISO") byte)"
