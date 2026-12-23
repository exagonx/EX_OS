#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/ambiente.sh — what the build needs, what is missing, and how to get it
#
#     tools/ambiente.sh                  every part, in the order it is built
#     tools/ambiente.sh -per BERSAGLIO   only the parts BERSAGLIO uses (the
#                                        Makefile calls it at the start of
#                                        the big targets)
#     tools/ambiente.sh -risolvi BERSAGLIO...   says what is missing, asks
#                                        ONCE, then installs and builds it
#
# BERSAGLIO: all iso iso-exos iso64 utente64 kernel64 tools64 netinst
#            netinst64 usb usb64 usb64uefi (the Makefile targets), prove (the
#            tools/prova_*.sh scripts in QEMU), toolchain (rebuilding the
#            compilers from the sources, tools/ricostruisci-bersaglio.sh)
#
# ! ONE LIST, IN ONE PLACE (25 October 2026, the user: «make sure the Makefile
# warns about every missing part, suggesting which command or script to run
# to fix it»). Every part has: what it is, how to tell it is there, which
# targets use it, whether they CANNOT do without it (obbl) or build a smaller
# result without it (fac), and the command that makes it. A missing obbl part
# stops the target before it starts (exit 1); a missing fac part is a warning
# and the target goes on, as the Makefile always did — but now it says what
# is left out and how to get it, instead of skipping in silence.
#
# ! THE COMMAND IS THE ONE TO RUN, not a hint: copy it and it works from the
# project root. Where no script exists yet (the base i386-exos compiler is
# configured by hand), the remedy names the file with the steps.
#
# ! -risolvi, THE FIRST make OF A FRESH CLONE (voce 195, 22 December 2026, the
# user: «serve un make che alla prima esecuzione dopo un clone spiega cosa
# manca e chiede di procedere autonomamente risolvendo ogni mancanza»). The
# Makefile calls it before anything else. One question at the start: all, the
# indispensable, one by one, nothing. Then the machine's packages with its own
# manager (apt, dnf, pacman, zypper; the command is shown before sudo asks),
# the compilers, the rest, in the order of this file, and each part is tested
# again after its remedy. A log per part in $EXOS_FUORI/registri/ambiente; a
# build stopped half way goes on from there. AMBIENTE_SI=1 answers "all" in
# advance, AMBIENTE_NO=1 does not ask; without a terminal nothing is touched
# and make says what is missing, as before.
#
# ! A NEW PART GOES HERE, not in the recipe that uses it: one `voce` line.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1

# Where the toolchains live: cross_build/ if it is there, else the old place
# in the home (the same choice as `dentro` in the Makefile).
# (with neither, a fresh clone: cross_build/ is where it will be made)
dentro() { if [ ! -d "${EXOS_FUORI}/cross_build/$1" ] && [ -d "$HOME/$1" ]; then echo "$HOME/$1"; else echo "${EXOS_FUORI}/cross_build/$1"; fi; }
C32=$(dentro exos-cross)
C64=${EXOS_FUORI}/cross_build/exos-cross64
N32=$(dentro exos-native)
N64=${EXOS_FUORI}/cross_build/exos-native64

PER=""; RISOLVI=""
case "${1:-}" in
    "") ;;
    -per) PER="${2:-}"; [ -n "$PER" ] || { echo "uso: $0 [-per BERSAGLIO]" >&2; exit 2; } ;;
    -risolvi) shift; PER="$*"; [ -n "$PER" ] || { echo "uso: $0 -risolvi BERSAGLIO..." >&2; exit 2; }
        [ "${AMBIENTE_NO:-}" = 1 ] && exit 0
        RISOLVI=1; CHIESTI="$PER"; exec 3>&1 1>&2 ;;     # 3: the answer, for the Makefile
    -h|--help|-aiuto) sed -n '5,15p' "$0" | sed 's/^# \?//'; exit 0 ;;
    *) echo "uso: $0 [-per BERSAGLIO]" >&2; exit 2 ;;
esac

# --- the tests -----------------------------------------------------------------
c()      { command -v "$1" > /dev/null 2>&1; }
gcc_m()  { echo 'int x;' | gcc "$1" -x c -c -o /dev/null - > /dev/null 2>&1; }
libgcc() { ls "$1"/lib/gcc/"$2"/*/libgcc.a > /dev/null 2>&1; }

MANCA_OBBL=0; MANCA_FAC=0; GRUPPO=""

# voce GRUPPO TIPO "BERSAGLI" "WHAT" "TEST" "REMEDY" ["COMMAND" ["COST"]]
# COMMAND is what -risolvi runs when it is not REMEDY as written; "-" is «by
# hand only». COST is said before asking: megabytes, disk, time.
R_TIPO=(); R_COSA=(); R_PROVA=(); R_RIMEDIO=(); R_COMANDO=(); R_COSTO=(); R_GRUPPO=()
per_uno() {     # is this part for one of the targets asked?
    local b
    for b in $PER; do case " $1 " in *" $b "*) return 0 ;; esac; done
    return 1
}
voce() {
    local gruppo="$1" tipo="$2" bers="$3" cosa="$4" prova="$5" rimedio="$6"
    if [ -n "$RISOLVI" ]; then
        per_uno "$bers" || return
        eval "$prova" && return
        local com="${7:-}"
        if [ -z "$com" ]; then
            com="${rimedio%%   (*}"
            case "$com" in tools/*) com="bash $com" ;; esac
        fi
        R_TIPO+=("$tipo"); R_COSA+=("$cosa"); R_PROVA+=("$prova"); R_RIMEDIO+=("$rimedio")
        R_COMANDO+=("$com"); R_COSTO+=("${8:-}"); R_GRUPPO+=("$gruppo")
        return
    fi
    if [ -n "$PER" ]; then
        case " $bers " in *" $PER "*) ;; *) return ;; esac
        eval "$prova" && return
        if [ "$tipo" = obbl ]; then
            MANCA_OBBL=$((MANCA_OBBL + 1))
            echo "! MANCA (serve a 'make $PER'): $cosa"
        else
            MANCA_FAC=$((MANCA_FAC + 1))
            echo "! manca (senza, 'make $PER' fa di meno): $cosa"
        fi
        echo "    rimedio: $rimedio"
        return
    fi
    [ "$gruppo" != "$GRUPPO" ] && { GRUPPO="$gruppo"; echo; echo "== $gruppo"; }
    if eval "$prova"; then
        printf '  ok     %s\n' "$cosa"
    else
        [ "$tipo" = obbl ] && MANCA_OBBL=$((MANCA_OBBL + 1)) || MANCA_FAC=$((MANCA_FAC + 1))
        printf '  MANCA  %s   [%s: %s]\n' "$cosa" "$tipo" "$bers"
        printf '         rimedio: %s\n' "$rimedio"
    fi
}

# ! BUILDING A COMPILER NEEDS MORE OF THE HOST: when -risolvi will have to
# make one, flex, bison, g++ and GMP go into the same single apt command; and
# a 64-bit CD wants the 32-bit side first (its boot sectors), so `all` too.
if [ -n "$RISOLVI" ]; then
    case " $PER " in *" usb64uefi "*) PER="$PER iso64" ;; esac      # made of the CD
    [ -f "${EXOS_FUORI}/build/boot/mbr_bin.c" ] ||
        case " $PER " in *" iso64 "*|*" kernel64 "*|*" usb64 "*|*" usb64uefi "*|*" netinst64 "*) PER="$PER all" ;; esac
    { [ -x "$C32/bin/i386-exos-gcc" ] && [ -x "$C64/bin/x86_64-exos-gcc" ]; } || PER="$PER compilatori"
fi

# --- 1. the host -----------------------------------------------------------------
H="strumenti della macchina (Linux)"
voce "$H" obbl "all iso iso-exos usb netinst prove" "gcc che compila a 32 bit (-m32)" \
    "gcc_m -m32" "sudo apt install gcc gcc-multilib"
voce "$H" obbl "utente64 kernel64 iso64 usb64 usb64uefi netinst64 tools64" "gcc che compila a 64 bit (-m64)" \
    "gcc_m -m64" "sudo apt install gcc"
voce "$H" obbl "all iso iso-exos iso64 kernel64 usb usb64 usb64uefi netinst netinst64" "nasm" \
    "c nasm" "sudo apt install nasm"
voce "$H" obbl "all iso iso-exos iso64 utente64 kernel64 tools64 usb usb64 usb64uefi netinst netinst64 prove toolchain" "python3" \
    "c python3" "sudo apt install python3"
voce "$H" obbl "all iso iso-exos iso64 usb usb64 usb64uefi netinst netinst64" "Pillow per python3 (disegna il logo dell'avvio)" \
    "python3 -c 'import PIL.Image, PIL.ImageDraw, PIL.ImageFont'" "sudo apt install python3-pil"
voce "$H" fac "netinst netinst64" "cryptography per python3 (firma l'albero degli aggiornamenti)" \
    "python3 -c 'from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey'" "sudo apt install python3-cryptography"
voce "$H" obbl "all iso iso-exos iso64 utente64 kernel64 usb usb64 usb64uefi netinst netinst64" "binutils (ld, objcopy)" \
    "c ld && c objcopy" "sudo apt install binutils"
voce "$H" obbl "all iso iso-exos iso64 usb usb64 usb64uefi netinst netinst64" "mtools (mcopy, mformat: dischetti e chiavette)" \
    "c mcopy && c mformat" "sudo apt install mtools"
voce "$H" obbl "all iso iso-exos iso64 usb64 usb64uefi netinst netinst64" "fakeroot ed e2fsprogs (mke2fs: le radici dei dischi)" \
    "c fakeroot && PATH=\$PATH:/sbin:/usr/sbin c mke2fs" "sudo apt install fakeroot e2fsprogs"
voce "$H" obbl "all iso iso-exos iso64 utente64 netinst netinst64 compilatori toolchain" "git e curl (scaricano i sorgenti di terzi)" \
    "c git && c curl" "sudo apt install git curl"
voce "$H" obbl "compilatori toolchain" "g++, make, perl, xz, bzip2, file, patch (per costruire GCC e binutils)" \
    "c g++ && c make && c perl && c xz && c bzip2 && c file && c patch" \
    "sudo apt install g++ make perl xz-utils bzip2 file patch"
voce "$H" fac "prove" "qemu a 32 bit (le prove)" \
    "c qemu-system-i386" "sudo apt install qemu-system-x86"
voce "$H" fac "prove" "qemu a 64 bit (le prove)" \
    "c qemu-system-x86_64" "sudo apt install qemu-system-x86"
voce "$H" obbl "compilatori toolchain" "flex, bison, gperf, makeinfo, m4 (per costruire GCC e binutils)" \
    "c flex && c bison && c gperf && c makeinfo && c m4" \
    "sudo apt install flex bison gperf texinfo m4"
voce "$H" obbl "compilatori toolchain" "GMP, MPFR e MPC della macchina (per costruire GCC)" \
    "[ -f /usr/include/gmp.h ] || ls /usr/include/*/gmp.h > /dev/null 2>&1" \
    "sudo apt install libgmp-dev libmpfr-dev libmpc-dev"
voce "$H" fac "toolchain" "cmake (libgit2, MariaDB)" \
    "c cmake" "sudo apt install cmake"

# ! THE LIBRARY PORTS ARE NOT -risolvi's YET: they want the toolchain with the
# threads (cross_build/nasi5deb) and their archives in cross_build/terze-parti,
# which no script fetches. Where both are there it does run them.
if [ -d "${EXOS_FUORI}/cross_build/nasi5deb" ] && [ -d "${EXOS_FUORI}/cross_build/terze-parti" ]; then PORTI=""; else PORTI="-"; fi

# --- 2. third-party sources (in the project and in cross_build) -------------------
S="sorgenti di terzi (gli script li scaricano dai siti ufficiali)"
voce "$S" obbl "toolchain" "albero di GCC (gcc/)" \
    "[ -f gcc/gcc/config.gcc ]" \
    "tools/gcc-exos/sorgenti.sh gcc"
voce "$S" obbl "toolchain" "bersaglio exos dentro l'albero di GCC" \
    "grep -q 'i\[34567\]86-\*-exos\*' gcc/gcc/config.gcc 2>/dev/null" \
    "python3 tools/gcc-exos/applica.py gcc"
voce "$S" obbl "toolchain" "sorgenti di binutils 2.44 ($N32/binutils-2.44)" \
    "[ -f $N32/binutils-2.44/configure ]" \
    "tools/gcc-exos/sorgenti.sh binutils"
voce "$S" fac "toolchain" "sorgenti di GMP, MPFR, MPC ($N32)" \
    "ls -d $N32/gmp-* $N32/mpfr-* $N32/mpc-* > /dev/null 2>&1" \
    "tools/gcc-exos/sorgenti.sh gmp mpfr mpc"
voce "$S" fac "toolchain" "sorgenti di openlibm ($N32/openlibm-*)" \
    "ls -d $N32/openlibm-*/ > /dev/null 2>&1" \
    "tools/gcc-exos/sorgenti.sh openlibm"
voce "$S" obbl "all iso iso-exos iso64 utente64 netinst netinst64" "albero di QuickJS (quickjs/)" \
    "[ -f quickjs/quickjs.c ]" \
    "make quickjs-prendi   (scarica quickjs-ng dal repository ufficiale, chiedendo conferma)" \
    "QUICKJS_SI=1 bash tools/quickjs-exos/prendi.sh quickjs" "5 MB"
voce "$S" obbl "all iso iso-exos iso64 utente64 netinst netinst64" "QuickJS adattato a EX-OS" \
    "grep -q __EXOS__ quickjs/cutils.h 2>/dev/null" \
    "make quickjs-prendi   (oppure: python3 tools/quickjs-exos/applica.py quickjs)" \
    "QUICKJS_SI=1 bash tools/quickjs-exos/prendi.sh quickjs"
voce "$S" obbl "all iso iso-exos iso64 utente64 netinst netinst64" "intestazioni di MariaDB (exdb.so, le tabelle di ExWin)" \
    "[ -f ${EXOS_FUORI}/cross_build/mariadb-connector-c-exos32/exos/include/mysql/mysql.h ] || [ -f ${EXOS_FUORI}/cross_build/intestazioni/mysql/mysql.h ]" \
    "tools/mariadb-connector-c-exos/intestazioni.sh" "bash tools/mariadb-connector-c-exos/intestazioni.sh" "1,5 MB"
# the git clones at the root (tools/cloni.txt): from a bare clone of EX-OS
# they are fetched again, after MEGA their links, modes and .git come back
voce "$S" fac "iso iso64 tools64" "cloni git dei sorgenti di terzi (mesa, php-src, httpd... in tools/cloni.txt)" \
    "bash tools/ripara-cloni.sh -n > /dev/null 2>&1" \
    "bash tools/ripara-cloni.sh   (make iso e make iso64 lo chiedono da soli)" \
    "-" "molti GB (mesa, LibreOffice, OpenJDK...), servono solo a chi modifica quei programmi"
voce "$S" fac "iso iso64 toolchain" "clone di OpenSSL (openssl/)" \
    "[ -f openssl/Configure ]" "bash tools/ripara-cloni.sh openssl   (make iso e make iso64 lo chiedono; poi lo costruiscono se mancano le librerie)" "${PORTI:-bash tools/ripara-cloni.sh openssl}"
voce "$S" fac "iso toolchain" "albero di FreeBASIC 1.10.1" \
    "[ -d freebasic/FreeBASIC-1.10.1-source-bootstrap/src/compiler ] || [ -d FreeBASIC-1.10.1-source-bootstrap/src/compiler ]" \
    "bash tools/freebasic-exos/prendi.sh   (make iso lo chiede da solo: scarica il pacchetto ufficiale e ne controlla lo SHA-256)" \
    "FREEBASIC_SI=1 bash tools/freebasic-exos/prendi.sh"

# --- 3. the 32-bit toolchain and what is built with it ----------------------------
T="toolchain i386-exos (32 bit)"
voce "$T" obbl "all iso iso-exos netinst" "compilatore incrociato i386-exos ($C32)" \
    "[ -x $C32/bin/i386-exos-gcc ]" \
    "TC32=$C32 tools/gcc-exos/cross32.sh" "RIPRENDI=1 TC32=$C32 sh tools/gcc-exos/cross32.sh" "250 MB da scaricare, 3 GB di disco, un'ora circa"
voce "$T" obbl "all iso iso-exos netinst" "libgcc di i386-exos" \
    "libgcc $C32 i386-exos" "tools/ricostruisci-bersaglio.sh libgcc" "RIPRENDI=1 TC32=$C32 sh tools/gcc-exos/cross32.sh"
voce "$T" obbl "all iso iso-exos netinst" "openlibm per i386-exos (libm.a)" \
    "[ -f $C32/i386-exos/lib/libm.a ]" "tools/ricostruisci-bersaglio.sh libm" "RIPRENDI=1 TC32=$C32 sh tools/gcc-exos/cross32.sh"
voce "$T" obbl "all iso iso-exos netinst" "openlibm condivisa per i386-exos (libm.so.4)" \
    "[ -f $C32/i386-exos/lib/libm.so.4 ]" "tools/librerie-exos/libm.sh 32"
voce "$T" fac "iso" "libstdc++ per i386-exos" \
    "[ -f $C32/i386-exos/lib/libstdc++.a ]" "tools/ricostruisci-bersaglio.sh libgcc"
voce "$T" fac "iso" "GMP, MPFR, MPC per i386-exos (nel sysroot)" \
    "[ -f $C32/i386-exos/lib/libmpc.a ]" "tools/ricostruisci-bersaglio.sh gcclibs"
voce "$T" fac "iso" "binutils nativi per EX-OS ($N32/build-nativi)" \
    "[ -x $N32/build-nativi/gas/as-new ]" "tools/ricostruisci-bersaglio.sh binutils"
voce "$T" fac "iso" "GCC nativo per EX-OS (cc1, canadian cross)" \
    "[ -x $(dentro gcc-build-cpp)/gcc/cc1 ] || [ -x $(dentro gcc-build-rel)/gcc/cc1 ]" \
    "tools/ricostruisci-bersaglio.sh cc1"
voce "$T" fac "iso" "OpenSSL per i386-exos" \
    "[ -f $(dentro openssl-build-exos)/libcrypto.a ]" "tools/openssl-exos/costruisci.sh 32"
voce "$T" fac "iso" "GNU make per EX-OS" \
    "[ -x $N32/build-make/make ]" "tools/make-exos/prepara-make.sh"
voce "$T" fac "iso" "NASM per EX-OS" \
    "[ -x $N32/build-nasm/nasm ]" "tools/nasm-exos/prepara-nasm.sh"
voce "$T" fac "iso" "FreeBASIC per EX-OS (fbc)" \
    "[ -x $(dentro fb-build-110)/fbc ]" "tools/freebasic-exos/prepara-fb110.sh 32"
voce "$T" fac "iso" "ncurses per i386-exos (libncurses.a, terminfo, tic)" \
    "[ -f ${EXOS_FUORI}/cross_build/ncurses-exos32/exos/lib/libncurses.a ]" "tools/ncurses-exos/costruisci.sh 32" "$PORTI"
for l in zlib:libz bzip2:libbz2 xz:liblzma lz4:liblz4 zstd:libzstd pcre2:libpcre2-8 fmt:libfmt ogg:libogg vorbis:libvorbis opus:libopus flac:libFLAC libvpx:libvpx dav1d:libdav1d ffmpeg:libavcodec; do
    voce "$T" fac "iso" "${l%%:*} per i386-exos" \
        "[ -f ${EXOS_FUORI}/cross_build/${l%%:*}-exos32/exos/lib/${l#*:}.a ]" "tools/${l%%:*}-exos/costruisci.sh 32" "$PORTI"
done
voce "$T" fac "iso" "VLC per i386-exos (bin/vlc)" \
    "[ -x ${EXOS_FUORI}/cross_build/vlc-exos32/exos/bin/vlc ]" "tools/vlc-exos/costruisci.sh 32" "$PORTI"

# --- 4. the 64-bit toolchain ------------------------------------------------------
Q="toolchain x86_64-exos (64 bit)"
voce "$Q" obbl "tools64" "compilatore incrociato x86_64-exos ($C64)" \
    "[ -x $C64/bin/x86_64-exos-gcc ]" "tools/gcc-exos/cross64.sh   (piu' di un'ora)" \
    "RIPRENDI=1 sh tools/gcc-exos/cross64.sh binutils sysroot gcc libm cxx specs" "6 GB di disco, 40 minuti circa"
voce "$Q" fac "utente64 iso64 netinst64" "libgcc e libm di x86_64-exos (per quickjs.so)" \
    "libgcc $C64 x86_64-exos && [ -f $C64/x86_64-exos/lib/libm.a ]" "tools/gcc-exos/cross64.sh" \
    "RIPRENDI=1 sh tools/gcc-exos/cross64.sh binutils sysroot gcc libm cxx specs" "6 GB di disco, 40 minuti circa"
voce "$Q" fac "utente64 iso64 netinst64 tools64" "openlibm condivisa per x86_64-exos (libm.so.4)" \
    "[ -f $C64/x86_64-exos/lib/libm.so.4 ]" "tools/librerie-exos/libm.sh 64"
voce "$Q" fac "tools64" "GCC, binutils, make e nasm nativi a 64 bit ($N64)" \
    "[ -d $N64/build-gcc ] && [ -x $N64/build-make/make ]" "tools/gcc-exos/cross64.sh" \
    "RIPRENDI=1 sh tools/gcc-exos/cross64.sh"
voce "$Q" fac "tools64" "OpenSSL per x86_64-exos" \
    "[ -f ${EXOS_FUORI}/cross_build/openssl-build-exos64/libssl.a ]" "tools/openssl-exos/costruisci.sh 64"
voce "$Q" fac "tools64" "libgit2 per x86_64-exos" \
    "[ -f ${EXOS_FUORI}/cross_build/libgit2-exos64/lib/libgit2.a ]" "tools/libgit2-exos/costruisci.sh" "$PORTI"
voce "$Q" fac "tools64" "ncurses per x86_64-exos (libncurses.a, terminfo, tic)" \
    "[ -f ${EXOS_FUORI}/cross_build/ncurses-exos64/exos/lib/libncurses.a ]" "tools/ncurses-exos/costruisci.sh 64" "$PORTI"
for l in zlib:libz bzip2:libbz2 xz:liblzma lz4:liblz4 zstd:libzstd pcre2:libpcre2-8 fmt:libfmt ogg:libogg vorbis:libvorbis opus:libopus flac:libFLAC libvpx:libvpx dav1d:libdav1d ffmpeg:libavcodec; do
    voce "$Q" fac "tools64" "${l%%:*} per x86_64-exos" \
        "[ -f ${EXOS_FUORI}/cross_build/${l%%:*}-exos64/exos/lib/${l#*:}.a ]" "tools/${l%%:*}-exos/costruisci.sh 64" "$PORTI"
done
voce "$Q" fac "tools64" "VLC per x86_64-exos (bin/vlc)" \
    "[ -x ${EXOS_FUORI}/cross_build/vlc-exos64/exos/bin/vlc ]" "tools/vlc-exos/costruisci.sh 64" "$PORTI"
voce "$Q" fac "tools64" "FreeBASIC per EX-OS a 64 bit" \
    "[ -x ${EXOS_FUORI}/cross_build/fb64/fb-build-exos64/fbc ]" "tools/freebasic-exos/prepara-fb64.sh"

# --- 4b. files git deleted that came back -------------------------------------------
# ! MEGA PUT BACK 33 FILES THE VOCE 105 HAD DELETED (22/11/2026): the lib/*_stub.c
# and *_esporta.c went into libexos.a next to the real ones, every symbol twice,
# and netupdate at 64 bit no longer linked (so netinst64 had none). Only the
# untracked files of the code folders are asked about: git log on all the
# history is 7 seconds, too much at every make.
risorti() {
    local f c t=0
    command -v git > /dev/null 2>&1 && [ -d .git ] || return 0
    for f in $(git ls-files --others --exclude-standard -- lib kernel bin exwin drivers 2>/dev/null); do
        c=$(git log --format=%h --diff-filter=D -1 -- "$f" 2>/dev/null)
        [ -n "$c" ] && { echo "    $f (cancellato da git in $c)" >&2; t=1; }
    done
    return $t
}
R4="file cancellati da git e ricomparsi"
voce "$R4" obbl "all iso iso-exos iso64 utente64 kernel64 netinst netinst64" "nessun file che git ha cancellato e' tornato nel codice (MEGA)" \
    "risorti" \
    "spostarli fuori dal progetto (mkdir -p ~/ex_os/risorti; mv <file> ~/ex_os/risorti/): git li ha tolti, MEGA li ha rimessi"

# --- 5. what one target needs from another -----------------------------------------
B="pezzi fatti da altri bersagli"
voce "$B" obbl "iso64 kernel64" "settori d'avvio fatti dal 32 bit (${EXOS_FUORI}/build/boot/mbr_bin.c, boothd_bin.c)" \
    "[ -f ${EXOS_FUORI}/build/boot/mbr_bin.c ] && [ -f ${EXOS_FUORI}/build/boot/boothd_bin.c ]" "make" \
    "make all" "il sistema a 32 bit, pochi minuti"
voce "$B" fac "iso64" "albero del CD a 32 bit (${EXOS_FUORI}/build/iso-exos: kernel.cfg, manuali, caratteri)" \
    "[ -d ${EXOS_FUORI}/build/iso-exos ]" "make iso-exos" "" "pochi minuti"

# --- -risolvi: the question, then the work --------------------------------------
# Debian's names -> the ones of the machine's package manager
gestore() {
    local g; for g in apt-get dnf pacman zypper; do c $g && { echo $g; return; }; done
}
pacchetti() {
    local p r=""
    for p in $2; do
        case "$1:$p" in
            apt-get:*) ;;
            dnf:gcc-multilib) p="glibc-devel.i686 libgcc.i686" ;;
            dnf:g++|zypper:g++) p=gcc-c++ ;;
            dnf:xz-utils|pacman:xz-utils|zypper:xz-utils) p=xz ;;
            dnf:libgmp-dev|zypper:libgmp-dev) p=gmp-devel ;;
            dnf:libmpfr-dev|zypper:libmpfr-dev) p=mpfr-devel ;;
            dnf:libmpc-dev) p=libmpc-devel ;;
            zypper:libmpc-dev) p=mpc-devel ;;
            pacman:gcc-multilib) p="lib32-glibc lib32-gcc-libs" ;;      # [multilib] in pacman.conf
            pacman:g++) p=gcc ;;
            pacman:python3) p=python ;;
            dnf:python3-pil) p=python3-pillow ;;
            pacman:python3-pil) p=python-pillow ;;
            pacman:python3-cryptography) p=python-cryptography ;;
            zypper:python3-pil) p=python3-Pillow ;;
            pacman:libgmp-dev) p=gmp ;;
            pacman:libmpfr-dev) p=mpfr ;;
            pacman:libmpc-dev) p=libmpc ;;
            zypper:gcc-multilib) p="gcc-32bit glibc-devel-32bit" ;;
            zypper:qemu-system-x86) p=qemu-x86 ;;
        esac
        r="$r $p"
    done
    echo $r | tr ' ' '\n' | sort -u | tr '\n' ' '
}
if [ -n "$RISOLVI" ]; then
    n=${#R_COSA[@]}
    [ "$n" -gt 0 ] || exit 0
    PKG=""; RESTO=(); AMANO=(); obbl=0
    for ((i = 0; i < n; i++)); do
        [ "${R_TIPO[i]}" = obbl ] && obbl=$((obbl + 1))
        case "${R_COMANDO[i]}" in
            "sudo apt install "*) ;;
            -|"") AMANO+=("$i") ;;
            *) RESTO+=("$i") ;;
        esac
    done
    # nothing indispensable is missing: this machine has been set up, whoever
    # did it knows what was left out. One line by the usual check, no question
    if [ $obbl -eq 0 ] && [ "${AMBIENTE_SI:-}" != 1 ] && [ -d "${EXOS_FUORI}/build/boot" ]; then exit 0; fi
    if [ "${AMBIENTE_SI:-}" != 1 ] && ! { : < /dev/tty; } 2>/dev/null; then
        echo "! mancano $obbl parti indispensabili e non c'e' un terminale per chiedere:"
        echo "  AMBIENTE_SI=1 make $CHIESTI   le installa e le costruisce tutte da solo."
        exit 0
    fi
    G=$(gestore)
    echo; echo "=== EX-OS: per 'make $CHIESTI' a questa macchina mancano delle parti"; g=""
    for ((i = 0; i < n; i++)); do
        [ "${R_GRUPPO[i]}" = "$g" ] || { g="${R_GRUPPO[i]}"; echo; echo "  $g"; }
        [ "${R_TIPO[i]}" = obbl ] && s="serve " || s="in piu'"
        [ "${R_COMANDO[i]}" = - ] && s="a mano"
        echo "    [$s] ${R_COSA[i]}${R_COSTO[i]:+   - ${R_COSTO[i]}}"
    done
    echo
    echo "  serve: senza non si costruisce.  in piu': il risultato e' piu' piccolo."
    [ ${#AMANO[@]} -gt 0 ] && echo "  a mano: questo comando non lo sa ancora fare (make ambiente-stato dice come)."
    echo "  Tutto finisce in $EXOS_FUORI (liberi: $(df -h "$EXOS_FUORI" 2>/dev/null | awk 'NR == 2 {print $4}')), i sorgenti in questa cartella."
    echo "  La password di sudo serve solo ai pacchetti della macchina, e il comando lo vedi prima."
    echo
    r=t
    if [ "${AMBIENTE_SI:-}" != 1 ]; then
        printf "  Ci penso io?  [t] tutto  [i] solo cio' che serve  [u] uno per uno  [N] niente: "
        read -r r < /dev/tty || r=n
    fi
    case "$r" in t|T|s|S|si|SI|y|Y) r=t ;; i|I) r=i ;; u|U) r=u ;; *) echo "  Niente: 'make ambiente-stato' ha l'elenco con i comandi."; echo niente >&3; exit 0 ;; esac
    voglio() {
        [ $r = t ] && return 0
        [ $r = i ] && { [ "${R_TIPO[$1]}" = obbl ]; return; }
        local x; printf "  %s?  [s/N] " "${R_COSA[$1]}"; read -r x < /dev/tty
        case "$x" in s|S|si|SI|y|Y) return 0 ;; *) return 1 ;; esac
    }
    FARE=()
    for ((i = 0; i < n; i++)); do
        [ "${R_COMANDO[i]}" = - ] && continue
        voglio $i || continue
        case "${R_COMANDO[i]}" in
            "sudo apt install "*) PKG="$PKG ${R_COMANDO[i]#sudo apt install }" ;;
            *) FARE+=("$i") ;;
        esac
    done
    REG=$EXOS_FUORI/registri/ambiente; mkdir -p "$REG"
    FATTI=(); FALLITI=()
    # --- the machine's packages, one command ---
    if [ -n "$PKG" ]; then
        [ -n "$G" ] || { echo "! nessun gestore di pacchetti che conosco (apt, dnf, pacman, zypper): servono$PKG" >&2; exit 1; }
        P=$(pacchetti "$G" "$PKG")
        SU=""; [ "$(id -u)" = 0 ] || { SU=sudo; c sudo || { echo "! serve root e sudo non c'e'. Come root: $G install $P" >&2; exit 1; }; }
        case $G in
            apt-get) prima="$SU apt-get update"; com="$SU apt-get install -y --no-install-recommends $P" ;;
            dnf)     prima=""; com="$SU dnf install -y $P" ;;
            pacman)  prima=""; com="$SU pacman -S --needed --noconfirm $P" ;;
            zypper)  prima=""; com="$SU zypper --non-interactive install $P" ;;
        esac
        echo; echo "=== pacchetti della macchina:"; [ -n "$prima" ] && echo "    $prima"; echo "    $com"; echo "    registro: $REG/pacchetti.log"
        IN=/dev/null; { : < /dev/tty; } 2>/dev/null && IN=/dev/tty
        [ -z "$prima" ] || $prima < $IN > "$REG/pacchetti.log" 2>&1 || echo "  ! l'elenco dei pacchetti non si aggiorna, provo lo stesso"
        $com < $IN >> "$REG/pacchetti.log" 2>&1 ||
            { tail -15 "$REG/pacchetti.log"; echo "! i pacchetti non si installano: tutto il registro in $REG/pacchetti.log"; exit 1; }
        hash -r; FATTI+=("pacchetti: $P")
    fi
    # --- everything else, in this file's order ---
    k=0
    for i in ${FARE[@]+"${FARE[@]}"}; do
        k=$((k + 1))
        eval "${R_PROVA[i]}" 2>/dev/null && continue        # an earlier remedy made it too
        L=$REG/$(printf %02d $i)-$(echo "${R_COSA[i]}" | tr -cs 'A-Za-z0-9_' '-' | cut -c1-40).log
        echo; echo "=== $(date +%H:%M) [$k di ${#FARE[@]}] ${R_COSA[i]}${R_COSTO[i]:+   (${R_COSTO[i]})}"
        echo "    ${R_COMANDO[i]}"; echo "    registro: $L"
        t0=$(date +%s)
        # ! WITHOUT make's VARIABLES: this runs inside a make being read, and
        # GCC's own make would take the outer one's -j and jobserver
        env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL -u MAKEOVERRIDES -u AMBIENTE_VISTO -u ARCH AMBIENTE_SI=1 \
            bash -c "${R_COMANDO[i]}" < /dev/null > "$L" 2>&1; e=$?
        t1=$(($(date +%s) - t0))
        if eval "${R_PROVA[i]}" 2>/dev/null; then
            echo "    fatto in $((t1 / 60)) min $((t1 % 60)) s"; FATTI+=("${R_COSA[i]}")
        else
            echo "    ! NON RIUSCITO (codice $e):"; tail -8 "$L" | sed 's/^/      /'; FALLITI+=("${R_COSA[i]}  ($L)")
            [ "${R_TIPO[i]}" = obbl ] && break
        fi
    done
    echo; echo "=== fatte ${#FATTI[@]}, non riuscite ${#FALLITI[@]}"
    for i in ${FALLITI[@]+"${FALLITI[@]}"}; do echo "    ! $i"; done
    [ ${#FALLITI[@]} -eq 0 ] || echo "    Rilanciare lo stesso make riprende da qui."
    echo; echo fatto >&3
    exit 0          # the usual check comes next and has the last word
fi

# --- the verdict -------------------------------------------------------------------
if [ -n "$PER" ]; then
    [ $MANCA_OBBL -gt 0 ] && { echo "! 'make $PER' non puo' partire: prima i rimedi qui sopra."; exit 1; }
    exit 0
fi
echo
if [ $MANCA_OBBL -eq 0 ] && [ $MANCA_FAC -eq 0 ]; then
    echo "Tutto presente."
else
    echo "Mancano $MANCA_OBBL parti indispensabili e $MANCA_FAC facoltative."
    echo "(obbl: il bersaglio non parte senza; fac: il bersaglio si fa, piu' piccolo)"
fi
exit 0
