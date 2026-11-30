# pacchetto = sistema
# =============================================================================
# tools/netinst/verifiche/sistema.sh -- every machine, after every netupdate
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Run by netupdate 0.044 with /bin/sh (see LE VERIFICHE in netupdate.c):
# 0 all is well, 1 something to do by hand (said here), 2 fixed it itself.
# ! THE KERNEL THAT RUNS MUST BE THE ONE INSTALLED. After an update that
# changed it the machine wants a reboot, and netupdate says so; this is for
# the reboot that was forgotten, or that came back on the old kernel because
# the boot sector still pointed there (voce 75, 4 November 2026).
# =============================================================================
!silenced
# ! THE SHARED LIBC (voce 105, kernel 0.350): the kernel starts
# /lib/ld-exos.so for every program linked without -static (PT_INTERP), and
# a program with shared objects of its own already has PT_INTERP: without
# the file, kernel 0.350 says "interprete non trovato" and none of them
# starts. It comes with the same update as the kernel.
if [ ! -f /lib/ld-exos.so ]; then
    echo "  ! Manca /lib/ld-exos.so (la libc condivisa): con il kernel 0.350"
    echo "    i programmi collegati alle librerie condivise non partono."
    echo "    netupdate -check -yes, poi riavvia."
    exit 1
fi
# ! EVERY PROGRAM ON ld-exos.so (voce 105, kernel 0.351): /lib/libc.so, its
# bridges and the library stubs are gone, and the kernel says ENOSYS to
# SYS_LIB_APRI. What netupdate brings is rebuilt; a program of the user
# built before against libc.so is not, and does not start. Said, not removed.
if [ -f /lib/libc.so ]; then
    echo "  - /lib/libc.so non serve piu' dal kernel 0.351: i programmi del sistema"
    echo "    usano /lib/ld-exos.so. Un programma tuo costruito su libc.so va"
    echo "    ricostruito (exide lo fa con la riga nuova); dopo, rm /lib/libc.so."
fi
# ! THE IMAGE AND FONT LIBRARIES (6 November 2026): until then the 64-bit
# system had no /exwin/lib/eximg.so and exfont.so, and a JPG or PNG
# wallpaper, the images in Immagini and the TrueType fonts were not read.
# netupdate brings them; if they are still missing after it, it says so.
# (the EX-OS sh has if, not for: one block per library)
if [ -f /exwin/bin/pm ]; then
    if [ ! -f /exwin/lib/eximg.so ]; then
        echo "  ! Manca /exwin/lib/eximg.so: la scrivania non legge JPG e PNG."
        echo "    netupdate -check -yes, poi esci da exwin e rientra."
        exit 1
    fi
    if [ ! -f /exwin/lib/exfont.so ]; then
        echo "  ! Manca /exwin/lib/exfont.so: niente font TrueType."
        echo "    netupdate -check -yes, poi esci da exwin e rientra."
        exit 1
    fi
fi
# ! THE START MENU IN GROUPS (voce 80, 7 November 2026, netupdate 0.046):
# Applicazioni, Internet, Strumenti, Multimedia, Giochi. The old menu had
# the everyday programs at the top, outside the groups ("File manager |"
# at the start of a line); netupdate replaces the file and keeps what the
# user added (menu_ricupera), so that line cannot come back after it.
if [ -f /exwin/lib/applicazioni.txt ]; then
    if [ -f /bin/grep ]; then
        grep "^File manager  *|" /exwin/lib/applicazioni.txt > /dev/null
        if [ $? = 0 ]; then
            echo "  ! Il menu di avvio e' ancora quello senza il gruppo Applicazioni."
            echo "    netupdate -check -yes, poi riapri il menu (le tue voci restano)."
            exit 1
        fi
    fi
fi
# ! EXPACKAGE (3 November 2026, voce 49): the program and its line in the
# start menu. A menu kept from before has no Strumenti/ExPackage line.
if [ -f /exwin/bin/pm ]; then
    if [ ! -f /exwin/bin/expackage ]; then
        echo "  ! Manca /exwin/bin/expackage (i pacchetti dalla scrivania)."
        echo "    netupdate -check -yes."
        exit 1
    fi
    if [ -f /exwin/lib/applicazioni.txt ]; then
        if [ -f /bin/grep ]; then
            grep "/exwin/bin/expackage" /exwin/lib/applicazioni.txt > /dev/null
            if [ $? != 0 ]; then
                echo "  - Nel menu di avvio manca ExPackage. Aggiungi a /exwin/lib/applicazioni.txt:"
                echo "    Strumenti/ExPackage    | /exwin/bin/expackage | /exwin/icon/baseapp/archivi_64.ico"
            fi
        fi
    fi
fi
# ! EVERY PROCESSOR AT WORK (voce 92, kernel 0.319, 7 November 2026): smp
# = 2 is the default and the cpu command places processes on processors.
# A machine updated without it has the kernel but not the command; a
# kernel.cfg with smp = 1 or 0 keeps the extra cores parked, which is right
# only on a board that hangs with them: said, not judged.
if [ -f /bin/hwinfo ]; then
    if [ ! -f /bin/cpu ]; then
        echo "  ! Manca /bin/cpu (i processi sui processori, kernel 0.319)."
        echo "    netupdate -check -yes."
        exit 1
    fi
fi
if [ -f /boot/kernel.cfg ]; then
    if [ -f /bin/grep ]; then
        grep "^ *smp *= *[01]" /boot/kernel.cfg > /dev/null
        if [ $? = 0 ]; then
            echo "  - /boot/kernel.cfg tiene fermi i core in piu' (smp = 0 o 1). Se la"
            echo "    scheda non si blocca, togli la riga: dal kernel 0.319 lavorano tutti."
        fi
    fi
fi
# ! THE TIME ZONE (kernel 0.340, 15 November 2026): time() is real UTC, the
# kernel turns the CMOS local time into it with /boot/fuso.cfg. Without the
# file it assumes Italy (UTC+1, European summer time): said, so that a
# machine elsewhere, or with the CMOS in UTC, knows what to set.
if [ ! -f /boot/fuso.cfg ]; then
    echo "  - Nessun /boot/fuso.cfg: il kernel 0.340 suppone UTC+1 con l'ora legale"
    echo "    europea. Altrove: date -fuso:+2,ue (per esempio); orologio in UTC: date -fuso:0,no."
fi
# ! THE ARCHIVE BY APPLICATION (voce 107, netupdate 0.050, 20 November 2026):
# the netupdate before 0.050 reads only [avvio] and [sistema] of the old
# archive, and brings the new netupdate with them. The applications move to
# app.txt at the next -check, which writes their build in the register: a
# register without any is a machine one -check behind. And the files that
# did not arrive stay in /boot/netupdate.err until a -check brings them.
if [ -f /boot/netupdate.reg ]; then
    if [ -f /bin/grep ]; then
        grep "^build " /boot/netupdate.reg > /dev/null
        if [ $? != 0 ]; then
            echo "  - Le applicazioni non sono ancora nell'archivio nuovo (netupdate 0.050):"
            echo "    netupdate -check -yes, ancora una volta."
        fi
    fi
fi
if [ -f /boot/netupdate.err ]; then
    echo "  ! Dall'ultimo netupdate mancano dei file (elencati in /boot/netupdate.err)."
    echo "    netupdate -check -yes li riprende."
    exit 1
fi
# ! THE DESKTOP'S CLIPBOARD (voce 135, wserver 0.021, exwin.so 0.030, 30
# November 2026): the server keeps it for every program, Exilla and
# Thunderbird included. An older wserver does not know WIN_MSG_APPUNTI_*:
# copy and paste do nothing anywhere, not even inside one editor.
if [ -f /exwin/bin/wserver ]; then
    if [ -f /bin/grep ]; then
        VECCHIO=0
        /exwin/bin/wserver -version | grep "0\.0[01][0-9]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        /exwin/bin/wserver -version | grep "0\.020" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  ! /exwin/bin/wserver e' di prima della 0.021: copia e incolla fra i"
            echo "    programmi non funzionano. netupdate -check -yes, poi esci da exwin e rientra."
            exit 1
        fi
    fi
fi
# ! THE CRYSTAL POINTERS (voce 139, wserver 0.022, exwin.so 0.032, 30
# November 2026): the shapes (text beam over text, hourglass while a big
# program loads). An older wserver keeps the small white arrow; the new
# exwin.so with it works, without the shapes.
if [ -f /exwin/bin/wserver ]; then
    if [ -f /bin/grep ]; then
        /exwin/bin/wserver -version | grep "0\.02[01]" > /dev/null
        if [ $? = 0 ]; then
            echo "  ! /exwin/bin/wserver e' di prima della 0.022: il puntatore resta la freccia"
            echo "    bianca, senza le forme di cristallo. netupdate -check -yes, poi esci da exwin e rientra."
            exit 1
        fi
    fi
fi
# ! THE KERNEL IN ONE PIECE (voce 134, ext4.mod 0.011, 30 November 2026):
# up to 0.010 a write on a fragmented group took its holes even when another
# group had room in a row, and /boot/kernel.new came out in more than 12
# pieces (the most the boot sector follows). The module is the one loaded
# at boot: after the update's reboot the next kernel is written whole.
if [ -f /bin/dmesg ]; then
    if [ -f /bin/grep ]; then
        VECCHIO=0
        dmesg | grep "ext4.mod 0\.00[0-9]:" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        dmesg | grep "ext4.mod 0\.010:" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  - Gira ancora ext4.mod di prima della 0.011: dopo il riavvio un kernel"
            echo "    nuovo si scrive in un pezzo solo (prima poteva superare i 12 intervalli)."
        fi
    fi
fi
# ! ONE CARD, ONE DRIVER (kernel 0.374, voce 133, 30 November 2026): the
# kernel refuses the ports and windows of a card to a second program; the
# video drivers share theirs on purpose. Only the running kernel does it.
if [ -f /bin/uname ]; then
    if [ -f /bin/grep ]; then
        uname -a | grep "exos 0\.3[0-6][0-9] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        else
            VECCHIO=0
        fi
        uname -a | grep "exos 0\.37[0-3] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  - Gira un kernel di prima della 0.374: dopo il riavvio una scheda e'"
            echo "    di un driver solo (un secondo programma riceve EBUSY, vedi dmesg)."
        fi
    fi
fi
# ! A SECOND NETWORK DRIVER LEAVES THE CARD ALONE (voce 133, 30 November
# 2026): before, netdetect -c with the network up reset the card under the
# running driver and the network received nothing until a reboot. One check
# per driver (this shell has no for); -version is answered before main.
VECCHIO=0
if [ -f /bin/grep ]; then
    if [ -f /dev/e1000.drv ]; then
        /dev/e1000.drv -version | grep "e1000.drv 0\.00[0-6]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
    fi
    if [ -f /dev/ne2k.drv ]; then
        /dev/ne2k.drv -version | grep "ne2k.drv 0\.00[0-5]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
    fi
    if [ -f /dev/pcnet.drv ]; then
        /dev/pcnet.drv -version | grep "pcnet.drv 0\.00[0-5]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
    fi
    if [ -f /dev/rtl8169.drv ]; then
        /dev/rtl8169.drv -version | grep "rtl8169.drv 0\.00[0-5]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
    fi
    if [ -f /dev/nforce.drv ]; then
        /dev/nforce.drv -version | grep "nforce.drv 0\.00[0-9]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        /dev/nforce.drv -version | grep "nforce.drv 0\.01[0-6]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
    fi
    if [ -f /dev/sis900.drv ]; then
        /dev/sis900.drv -version | grep "sis900.drv 0\.0[01][0-9]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        /dev/sis900.drv -version | grep "sis900.drv 0\.02[01]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
    fi
    if [ $VECCHIO = 1 ]; then
        echo "  - Un driver di rete e' di prima del 30/11/2026: un secondo avvio (netdetect -c)"
        echo "    azzerava la scheda gia' in uso. netupdate -check -yes, poi riavvia."
    fi
fi
# ! USERS REALLY APART (voce 111, kernel 0.355, ext4.mod 0.007, 22 November
# 2026): /root 0700, /tmp 1777 (sticky: only the owner takes a name away),
# the homes 0700. install up to 0.012 left /root 0755, and ext4.mod up to
# 0.006 dropped the sticky bit from chmod, so /tmp came out 0777. /root and
# /tmp belong to the system and are put right here; a home is its owner's
# choice and is only said. The sticky bit holds only with ext4.mod 0.007
# running, that is after the reboot of this update.
RIPARATO=0
# (on FAT there are no modes: ls writes ? and there is nothing to set)
PROPRIETARI=1
if [ -f /bin/grep ]; then
    ls -l / | grep "^d[-r][-w][-x].* boot$" > /dev/null
    if [ $? != 0 ]; then
        PROPRIETARI=0
    fi
fi
if [ $PROPRIETARI = 1 ]; then
    ls -l / | grep "^drwx------ .* root$" > /dev/null
    if [ $? != 0 ]; then
        chmod 700 /root
        ls -l / | grep "^drwx------ .* root$" > /dev/null
        if [ $? = 0 ]; then
            echo "  + /root ora e' 0700: gli altri utenti non lo leggono piu'."
            RIPARATO=1
        fi
    fi
    ls -l / | grep "^drwxrwxrwt .* tmp$" > /dev/null
    if [ $? != 0 ]; then
        chmod 1777 /tmp
        ls -l / | grep "^drwxrwxrwt .* tmp$" > /dev/null
        if [ $? = 0 ]; then
            echo "  + /tmp ora e' 1777: ognuno cancella solo i suoi file."
            RIPARATO=1
        else
            echo "  - /tmp non tiene ancora il bit sticky: dopo il riavvio (ext4.mod 0.007)"
            echo "    netupdate -verifica lo rimette."
        fi
    fi
    ls -l /home | grep "^d......r" > /dev/null
    if [ $? = 0 ]; then
        echo "  - Case che gli altri utenti possono leggere (dal kernel 0.355 basta il modo):"
        ls -l /home | grep "^d......r"
        echo "    se non le condividi apposta: chmod 700 /home/<nome>"
    fi
fi
if [ "$NETUPDATE_RIAVVIO" = 1 ]; then
    if [ $RIPARATO = 1 ]; then
        exit 2
    fi
    exit 0
fi
if [ "$NETUPDATE_KERNEL" != "$NETUPDATE_SISTEMA" ]; then
    echo "  ! Gira il kernel $NETUPDATE_KERNEL, ma il sistema installato e' il $NETUPDATE_SISTEMA."
    echo "    Riavvia. Se dopo il riavvio gira ancora il $NETUPDATE_KERNEL, il settore"
    echo "    di avvio punta al kernel vecchio: netupdate -avvio, poi riavvia."
    exit 1
fi
if [ $RIPARATO = 1 ]; then
    exit 2
fi
exit 0
