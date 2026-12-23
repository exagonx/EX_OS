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
# ! DIRECTORY DESCRIPTORS (1 December 2026, voce 144): openat, fdopendir &
# c. in the shared libc; Python and LibreOffice built after need them.
grep "fdopendir" /lib/ld-exos.so > /dev/null
if [ $? != 0 ]; then
    echo "  ! /lib/ld-exos.so e' piu' vecchia dei descrittori di cartella"
    echo "    (openat, fdopendir): Python e LibreOffice non partono."
    echo "    netupdate -check -yes."
    exit 1
fi
# ! dprintf AND getlocalename_l (2 December 2026): libuuid (Python's uuid)
# and libintl (LibreOffice's translations) call them.
grep "getlocalename_l" /lib/ld-exos.so > /dev/null
if [ $? != 0 ]; then
    echo "  ! /lib/ld-exos.so non ha dprintf e getlocalename_l: libuuid e"
    echo "    libintl (Python, LibreOffice) non partono. netupdate -check -yes."
    exit 1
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
# ! THE START MENU AS A TREE (voce 140, pm 0.034, netupdate 0.056, 1
# December 2026): /exwin/lib/applicazioni.cfg, groups inside groups,
# <autostart>, hidden programs. pm and netupdate turn the old
# applicazioni.txt into it the first time (the user's lines kept, the old
# file in applicazioni.txt.old); an older pm does not read it at all.
if [ -f /exwin/bin/pm ]; then
    if [ -f /bin/grep ]; then
        VECCHIO=0
        /exwin/bin/pm -version | grep "0\.0[0-2][0-9]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        /exwin/bin/pm -version | grep "0\.03[0-3]" > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  ! /exwin/bin/pm e' di prima della 0.034: non legge il menu ad albero"
            echo "    (applicazioni.cfg). netupdate -check -yes, poi esci da exwin e rientra."
            exit 1
        fi
    fi
    if [ ! -f /exwin/lib/applicazioni.cfg ]; then
        if [ -f /exwin/lib/applicazioni.txt ]; then
            echo "  - Il menu Avvio e' ancora il vecchio applicazioni.txt: diventa"
            echo "    applicazioni.cfg al prossimo avvio di exwin o al prossimo netupdate."
        fi
    fi
fi
# STARTED BY UEFI (voce 192, 22 December 2026): the keyboard is on an xHCI
# controller, and xhci.drv -uefi in avvio.sh is what brings it to life.
if [ -f /proc/uefi ]; then
    if [ ! -f /dev/xhci.drv ]; then
        echo "  ! Manca /dev/xhci.drv: avviando da UEFI tastiera e mouse USB non vanno."
        echo "    netupdate -check -yes."
    elif [ -f /bin/grep ] && ! grep -q "^xhci.drv" /boot/avvio.sh; then
        echo "  - /boot/avvio.sh non avvia xhci.drv: xhci.drv -install."
    fi
fi
# EXLANDER AND EXSNAKE (voce 191, 22 December 2026): the two games that move.
# They ask libexwin.so for the keys held down (0.395 brought it).
if [ -f /exwin/bin/exklondike ]; then
    # ! no "for": the shell of EX-OS has none, and said "comando non trovato"
    if [ ! -f /exwin/bin/exlander ]; then
        echo "  - Manca /exwin/bin/exlander (gioco nuovo): netupdate -check -yes."
    elif [ ! -f /exwin/lib/libexwin.so ]; then
        echo "  ! exlander non parte senza /exwin/lib/libexwin.so: netupdate -check -yes."
    fi
    if [ ! -f /exwin/bin/exsnake ]; then
        echo "  - Manca /exwin/bin/exsnake (gioco nuovo): netupdate -check -yes."
    elif [ ! -f /exwin/lib/libexwin.so ]; then
        echo "  ! exsnake non parte senza /exwin/lib/libexwin.so: netupdate -check -yes."
    fi
fi
# ! EXCELL AND THE CELEBRATIONS (voce 147, 2 December 2026): FreeCell
# joins the card games, and a won game ends with roses (EXKlondike), a
# whirl (EXSpider), a blast (EXCell). exklondike and exspider 0.001 just
# show the dialog.
if [ -f /exwin/bin/exklondike ]; then
    if [ ! -f /exwin/bin/excell ]; then
        echo "  - Manca /exwin/bin/excell (FreeCell): netupdate -check -yes."
    fi
    if [ -f /bin/grep ]; then
        /exwin/bin/exklondike -version | grep "0\.001" > /dev/null
        if [ $? = 0 ]; then
            echo "  - EXKlondike 0.001: la partita vinta finisce senza festa. netupdate -check -yes."
        fi
        if [ -f /exwin/bin/exspider ]; then
            /exwin/bin/exspider -version | grep "0\.001" > /dev/null
            if [ $? = 0 ]; then
                echo "  - EXSpider 0.001: la partita vinta finisce senza festa. netupdate -check -yes."
            fi
        fi
    fi
fi
# ! EXPACKAGE (3 November 2026, voce 49): the program and its line in the
# start menu. A menu kept from before has no ExPackage line.
if [ -f /exwin/bin/pm ]; then
    if [ ! -f /exwin/bin/expackage ]; then
        echo "  ! Manca /exwin/bin/expackage (i pacchetti dalla scrivania)."
        echo "    netupdate -check -yes."
        exit 1
    fi
    if [ -f /exwin/lib/applicazioni.cfg ]; then
        if [ -f /bin/grep ]; then
            grep "<programpath=/exwin/bin/expackage>" /exwin/lib/applicazioni.cfg > /dev/null
            if [ $? != 0 ]; then
                echo "  - Nel menu di avvio manca ExPackage: Impostazioni > Sistema >"
                echo "    Applicazioni del menu..., Nuovo programma, /exwin/bin/expackage."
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
# ! SUBMENUS BY MOUSE (voce 190, wserver 0.036, 22 December 2026): an older
# server closed the menu under a submenu at the press, and nothing was chosen
# in ExOffice, GIMP, FileZilla, Exilla.
if [ -f /exwin/bin/wserver ]; then
    if [ -f /bin/grep ]; then
        SOTTOMENU=si
        /exwin/bin/wserver -version | grep "0\.0[012][0-9]" > /dev/null
        if [ $? = 0 ]; then SOTTOMENU=no; fi
        /exwin/bin/wserver -version | grep "0\.03[0-5]" > /dev/null
        if [ $? = 0 ]; then SOTTOMENU=no; fi
        if [ $SOTTOMENU = no ]; then
            echo "  ! /exwin/bin/wserver e' di prima della 0.036: col mouse le voci dei"
            echo "    sottomenu non fanno niente (File > Nuovo). netupdate -check -yes e riavvia."
        fi
    fi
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
# ! THE GRID (voce 141, exwin.so 0.034, 1 December 2026): the "grid" control,
# rows and columns like a spreadsheet. A program made with it does not start
# with an older exwin.so (ex_grid_* missing).
if [ -f /exwin/lib/exwin.so ]; then
    if [ -f /bin/grep ]; then
        grep "ex_grid_set_row_tag" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.034: manca la griglia (i programmi"
            echo "    che la usano non partono). netupdate -check -yes"
        fi
    fi
fi
# ! THE TREE (voce 140, exwin.so 0.035, 1 December 2026): the "tree" control.
# A program made with it does not start with an older exwin.so.
if [ -f /exwin/lib/exwin.so ]; then
    if [ -f /bin/grep ]; then
        grep "ex_tree_add" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.035: manca l'albero (i programmi"
            echo "    che lo usano non partono). netupdate -check -yes"
        fi
    fi
fi
# ! RUBBER BAND, LIT FOLDER, TOOL BAR (voci 129, 127, 128; exwin.so 0.038,
# filemgr 0.019, 3 December 2026): filemgr 0.019 calls
# ex_list_set_rubber_column and ex_list_set_drop_target, which an older
# exwin.so does not have; the bar's pictures are cancella.ico and
# nuova_cartella.ico (without them, letters).
if [ -f /exwin/lib/exwin.so ]; then
    if [ -f /bin/grep ]; then
        grep "ex_list_set_drop_target" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.038: il file manager 0.019 non"
            echo "    parte (selezione col rettangolo). netupdate -check -yes"
        fi
        if [ -f /exwin/bin/filemgr ]; then
            /exwin/bin/filemgr -version | grep "0\.01[0-8]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - Il file manager e' di prima della 0.019: niente selezione col rettangolo"
                echo "    ne' barra di strumenti. netupdate -check -yes"
            fi
        fi
    fi
    if [ ! -f /exwin/icon/strumenti/nuova_cartella.ico ]; then
        echo "  - Manca /exwin/icon/strumenti/nuova_cartella.ico: la barra del file manager"
        echo "    mostra lettere invece delle icone. netupdate -check -yes"
    fi
fi
# ! THE ROOM ON THE DISKS (voce 156, filemgr 0.020, 3 December 2026): the
# status line says free and total space of the folders chosen in Opzioni >
# Spazio dei dischi (/ by default); it needs SYS_STATFS (kernel 0.372), the
# size of a CD kernel 0.379.
if [ -f /bin/grep ]; then
    if [ -f /exwin/bin/filemgr ]; then
        /exwin/bin/filemgr -version | grep "0\.01[0-9]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - Il file manager e' di prima della 0.020: la barra in basso non dice lo"
            echo "    spazio dei dischi. netupdate -check -yes"
        fi
    fi
    if [ -f /bin/uname ]; then
        uname -a | grep "exos 0\.3[0-6][0-9] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        else
            VECCHIO=0
        fi
        uname -a | grep "exos 0\.37[0-8] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  - Gira un kernel di prima della 0.379: il file manager non sa la misura"
            echo "    di un CD (spazio sconosciuto). Riavvia per il kernel nuovo."
        fi
    fi
fi
# ! A CARD DRIVER'S MODE FROM TEXT (kernel 0.380, netupdate 0.059, 3 December
# 2026): at 64 bit nv50.drv/nv40.drv switching the mode on a machine booted
# in text froze it (the .253), and netupdate up to 0.058 lost a resolution
# from the card's list when it brought a new Stage 2 ("bootloader 0x0").
if [ -f /bin/grep ]; then
    if [ -f /bin/uname ]; then
        uname -a | grep "x86_64" > /dev/null
        if [ $? = 0 ]; then
            uname -a | grep "exos 0\.3[0-7][0-9] " > /dev/null
            if [ $? = 0 ]; then
                if [ -f /dev/nv50.drv ]; then
                    echo "  - Kernel di prima della 0.380 con nv50.drv: se la macchina parte in"
                    echo "    testo, il cambio di modo la blocca. Riavvia per il kernel nuovo."
                fi
                if [ -f /dev/nv40.drv ]; then
                    echo "  - Kernel di prima della 0.380 con nv40.drv: se la macchina parte in"
                    echo "    testo, il cambio di modo la blocca. Riavvia per il kernel nuovo."
                fi
            fi
        fi
    fi
    if [ -f /dev/svga.drv ]; then
        /dev/svga.drv | grep "bootloader   0x0" > /dev/null
        if [ $? = 0 ]; then
            echo "  - Lo Stage 2 ha perso la risoluzione (bootloader 0x0, netupdate fino"
            echo "    alla 0.058): /dev/svga.drv LARGHEZZAxALTEZZA come in kernel.cfg, e riavvia."
        fi
    fi
fi
# ! PROGRAMS OF THE MENU THAT RUN AS ROOT (voce 152, 3 December 2026): pm
# 0.036 reads <root=1> (ExAppNode.root of exwin.so 0.040, at the end of the
# structure: a pm 0.036 on an older exwin.so reads past it) and asks the
# password before starting ExPackage.
if [ -f /exwin/lib/exwin.so ]; then
    if [ -f /bin/grep ]; then
        grep "vuole 1 o 0" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.040: il menu non sa dei"
            echo "    programmi che partono da root (ExPackage). netupdate -check -yes"
        fi
        if [ -f /exwin/bin/pm ]; then
            /exwin/bin/pm -version | grep "0\.03[0-5]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - La scrivania (pm) e' di prima della 0.036: ExPackage parte senza root e"
                echo "    non salva la sua configurazione. netupdate -check -yes"
            fi
        fi
        # exwin.so 0.041: one lit row in a menu; EX_POINTER_NONE
        # the version string of ex_version(). ! No comment at the end of a
        # command line: EX-OS sh passed "#" and "ex_version()" to grep as
        # files, grep failed and the check said "before 0.041" on the .253
        # with exwin.so 0.042 (4 December 2026)
        grep "0\.04[1-9]" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.041: nel menu Avvio possono"
            echo "    restare accese due righe. netupdate -check -yes"
        fi
        # wserver 0.026 and salvaschermo 0.002: no pointer over the screensaver
        if [ -f /exwin/bin/wserver ]; then
            /exwin/bin/wserver -version | grep "0\.02[0-5]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - wserver e' di prima della 0.026: il puntatore resta sopra lo"
                echo "    screensaver. netupdate -check -yes"
            fi
        fi
        # wserver 0.027 and vmsvga.drv (voce 155): with a VMSVGA card the
        # desktop must announce what it draws, or the screen stands still
        if [ -f /dev/vmsvga.drv ] && [ -f /exwin/bin/wserver ]; then
            /exwin/bin/wserver -version | grep "0\.02[0-6]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - c'e' vmsvga.drv ma wserver e' di prima della 0.027: la scrivania"
                echo "    sulla VMSVGA non si aggiorna. netupdate -check -yes"
            fi
        fi
        if [ -f /exwin/bin/salvaschermo ]; then
            /exwin/bin/salvaschermo -version | grep "0\.001" > /dev/null
            if [ $? = 0 ]; then
                echo "  - salvaschermo e' la 0.001: non nasconde il puntatore. netupdate -check -yes"
            fi
        fi
        # pm 0.037: the row of the Start menu under the pointer lights up
        if [ -f /exwin/bin/pm ]; then
            /exwin/bin/pm -version | grep "0\.036" > /dev/null
            if [ $? = 0 ]; then
                echo "  - La scrivania (pm) e' la 0.036: nel menu Avvio la riga sotto il"
                echo "    puntatore non si accende. netupdate -check -yes"
            fi
        fi
        if [ -f /exwin/lib/applicazioni.cfg ]; then
            grep "<root=1>" /exwin/lib/applicazioni.cfg > /dev/null
            if [ $? != 0 ]; then
                echo "  - Nel menu Avvio ExPackage non ha <root=1>: parte senza i permessi per"
                echo "    salvare. netupdate -check -yes lo rimette"
            fi
        fi
    fi
fi
# ! THE POINTER'S SIZE, LABELS IN THEIR BOX, THE BOOT LOG (3 December 2026):
# pm 0.035 calls ex_pointer_size (exwin.so 0.039) and an older exwin.so
# stops it at start; wserver 0.024 draws the 48 px pointer; dmesg 0.004 has
# -salva and -install (the boot log in /boot/avvio.log); hwconfig 0.010
# keeps that line when it rewrites avvio.sh; the file manager's bar draws
# indietro.ico and shell.ico.
if [ -f /exwin/lib/exwin.so ]; then
    if [ -f /bin/grep ]; then
        grep "ex_pointer_size" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.039: la scrivania (pm 0.035) non"
            echo "    parte. netupdate -check -yes"
        fi
        if [ -f /exwin/bin/wserver ]; then
            /exwin/bin/wserver -version | grep "0\.02[0-3]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - wserver e' di prima della 0.024: il puntatore resta da 32 pixel anche"
                echo "    se in Impostazioni e' scelto Grande. netupdate -check -yes"
            fi
        fi
    fi
    if [ ! -f /exwin/icon/strumenti/shell.ico ]; then
        echo "  - Manca /exwin/icon/strumenti/shell.ico: la barra del file manager mostra"
        echo "    lettere invece delle icone. netupdate -check -yes"
    fi
fi
# sh 0.019 (3 December 2026): cat prints every file it is given; 0.020: from
# the CD with the boot logo, the desktop after avvio.sh (voce 150)
if [ -f /bin/sh ]; then
    if [ -f /bin/grep ]; then
        /bin/sh -version | grep "0\.01[0-8]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - La shell e' di prima della 0.019: cat stampa solo il primo file."
            echo "    netupdate -check -yes"
        fi
        # 0.021: '#' at a word start comments to the end of the line
        /bin/sh -version | grep -e "0\.0[01][0-9]" -e "0\.020" > /dev/null
        if [ $? = 0 ]; then
            echo "  - La shell e' di prima della 0.021: un # in fondo a una riga non e'"
            echo "    un commento, arriva al comando come argomento. netupdate -check -yes"
        fi
    fi
fi
if [ -f /bin/dmesg ]; then
    if [ -f /bin/grep ]; then
        /bin/dmesg -version | grep "0\.00[0-3]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - dmesg e' di prima della 0.004: manca dmesg -salva (il registro"
            echo "    dell'avvio in /boot/avvio.log). netupdate -check -yes"
        fi
    fi
fi
if [ -f /bin/hwconfig ]; then
    if [ -f /bin/grep ]; then
        /bin/hwconfig -version | grep "0\.00[0-9]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - hwconfig e' di prima della 0.010: riscrivendo /boot/avvio.sh non mette"
            echo "    il registro dell'avvio (dmesg -salva). netupdate -check -yes"
        fi
        # voce 184 D: hwconfig 0.013 starts svga.drv -servizio where no
        # card driver is started
        /bin/hwconfig -version | grep "0\.01[0-2]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - hwconfig e' di prima della 0.013: riscrivendo /boot/avvio.sh non"
            echo "    accende svga.drv -servizio (i modi senza riavvio). netupdate -check -yes"
        fi
    fi
fi
# ! ESEGUI IN THE FILE MANAGER (voce 146, filemgr 0.018, term 0.003,
# exwin.so 0.037, 2 December 2026): the right button runs a program or a
# script, alone or in a Terminale that stays open. term 0.003 needs
# ex_terminal_create, and term 0.002 does not pass the arguments.
if [ -f /exwin/lib/exwin.so ]; then
    if [ -f /bin/grep ]; then
        grep "ex_terminal_create" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.037: il Terminale non parte"
            echo "    con argomenti (Esegui nella shell del file manager). netupdate -check -yes"
        fi
        if [ -f /exwin/bin/filemgr ]; then
            /exwin/bin/filemgr -version | grep "0\.01[0-7]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - Il file manager e' di prima della 0.018: niente Esegui nel tasto destro."
                echo "    netupdate -check -yes"
            fi
        fi
    fi
fi
# ! RESIZING BY THE SIDES (voce 142, wserver 0.023, 1 December 2026): a window
# is taken by any side or corner, in a band 4 px outside its frame, with the
# crystal arrow of that side. An older wserver resizes only from the
# bottom-right grip.
if [ -f /exwin/bin/wserver ]; then
    if [ -f /bin/grep ]; then
        /exwin/bin/wserver -version | grep "0\.02[012]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - /exwin/bin/wserver e' di prima della 0.023: le finestre si ridimensionano"
            echo "    solo dall'angolo in basso a destra. netupdate -check -yes, poi esci da exwin e rientra."
        fi
    fi
fi
# exdb.so (voce 141 step 3): a grid's rows from MariaDB or a CSV file. A
# mariadb:// source also wants libmariadb.so.3 of [mariadb-connector].
if [ ! -f /exwin/lib/exdb.so ]; then
    echo "  - manca /exwin/lib/exdb.so: le griglie non si collegano a MariaDB o ai file CSV."
    echo "    netupdate -check -yes"
elif [ ! -f /exos/lib/libmariadb.so.3 ]; then
    echo "  (per le griglie su MariaDB serve anche libmariadb.so.3: netupdate -install:mariadb-connector)"
fi
# exide 0.031: the Grid tool. An older exide does not have it and drops the
# grid's columns when it saves a project made with it.
if [ -f /exwin/bin/exide ]; then
    if [ -f /bin/grep ]; then
        grep "ex_grid_on_change" /exwin/bin/exide > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/bin/exide e' di prima della 0.031: niente strumento Griglia, e un"
            echo "    progetto con una griglia salvato da li' perde le colonne. netupdate -check -yes"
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
# ! EXEC GIVES BACK THE HARDWARE (kernel 0.375, 1 December 2026): a driver
# that exec'd a plain program left it its ports and its claims; a port
# window refused for room stayed claimed; at most 8 windows. Only the running
# kernel does it: after the update, a reboot.
if [ -f /bin/uname ]; then
    if [ -f /bin/grep ]; then
        uname -a | grep "exos 0\.3[0-6][0-9] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        else
            VECCHIO=0
        fi
        uname -a | grep "exos 0\.37[0-4] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  - Gira un kernel di prima della 0.375: un driver che fa exec lascia le"
            echo "    sue porte al programma nuovo. Riavvia per il kernel nuovo."
        fi
    fi
fi
# ! AN EMPTY CD DRIVE NO LONGER STOPS THE BOOT (kernel 0.376, 2 December
# 2026): the IDE waits counted the timer, which stands still with the
# interrupts off, and a CD of [mount] had no deadline (mount_attesa in
# kernel.cfg, 15 s). Only the running kernel does it: after the update, a
# reboot.
if [ -f /bin/uname ]; then
    if [ -f /bin/grep ]; then
        uname -a | grep "exos 0\.3[0-6][0-9] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        else
            VECCHIO=0
        fi
        uname -a | grep "exos 0\.37[0-5] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  - Gira un kernel di prima della 0.376: con il lettore CD vuoto l'avvio"
            echo "    puo' fermarsi sul montaggio di /cdrom. Riavvia per il kernel nuovo."
        fi
    fi
fi
# ! WHERE A THREAD STANDS (kernel 0.377, 3 December 2026, voce 144):
# /proc/PID/task/TID/syscall and wchan, read by whoever looks for a program
# that stands still. Only the running kernel has them: after the update, a
# reboot.
if [ -f /bin/uname ]; then
    if [ -f /bin/grep ]; then
        uname -a | grep "exos 0\.3[0-6][0-9] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        else
            VECCHIO=0
        fi
        uname -a | grep "exos 0\.37[0-6] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  - Gira un kernel di prima della 0.377: mancano /proc/PID/task/TID/syscall"
            echo "    e wchan (dove sta fermo un filo), e la priorita' (nice, renice)."
            echo "    Riavvia per il kernel nuovo."
        fi
    fi
fi
# ! THE BOOT LOGO AND THE GRAPHICAL LOGIN (kernel 0.378, voce 150, 3
# December 2026): the kernel draws /boot/logo.exl with its bar, login 0.009
# starts /exwin/bin/accesso after avvio.sh, wserver 0.025 keeps the screen
# in graphics between login and session (-resta), Stage 2 (/boot/stage2.bin)
# sets 800x600 for the logo, netupdate 0.058 writes logo = 1 into kernel.cfg.
if [ -f /bin/uname ]; then
    if [ -f /bin/grep ]; then
        uname -a | grep "exos 0\.3[0-6][0-9] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        else
            VECCHIO=0
        fi
        uname -a | grep "exos 0\.37[0-7] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 1 ]; then
            echo "  - Gira un kernel di prima della 0.378: niente logo all'avvio e niente"
            echo "    accesso grafico. Riavvia per il kernel nuovo."
        fi
    fi
fi
if [ ! -f /boot/logo.exl ]; then
    echo "  - Manca /boot/logo.exl: all'avvio la barra senza il logo. netupdate -check -yes"
fi
if [ -f /bin/grep ]; then
    if [ -f /bin/login ]; then
        /bin/login -version | grep "0\.00[0-8]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - login e' di prima della 0.009: dopo il logo l'accesso resta in testo."
            echo "    netupdate -check -yes"
        fi
    fi
    if [ ! -f /exwin/bin/accesso ]; then
        if [ -f /exwin/bin/wserver ]; then
            echo "  - Manca /exwin/bin/accesso: l'accesso resta in testo. netupdate -check -yes"
        fi
    fi
    if [ -f /exwin/bin/wserver ]; then
        /exwin/bin/wserver -version | grep "0\.02[0-4]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - wserver e' di prima della 0.025: l'accesso grafico non parte."
            echo "    netupdate -check -yes"
        fi
    fi
    if [ -f /boot/stage2.bin ]; then
        grep "LOGOMODE" /boot/stage2.bin > /dev/null
        if [ $? != 0 ]; then
            echo "  - /boot/stage2.bin e' di prima del logo: senza una risoluzione scelta"
            echo "    lo schermo resta in testo e il logo non si vede. netupdate -check -yes"
        fi
    fi
    if [ -f /boot/kernel.cfg ]; then
        grep "logo" /boot/kernel.cfg > /dev/null
        if [ $? != 0 ]; then
            echo "  - In /boot/kernel.cfg manca logo = 1 (vale lo stesso, e' il predefinito):"
            echo "    netupdate -check la scrive."
        fi
    fi
    if [ -f /dev/kbd.drv ]; then
        /dev/kbd.drv -version | grep "0\.01[0-2]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - kbd.drv e' di prima della 0.013: Esc non toglie il logo dell'avvio."
            echo "    netupdate -check -yes"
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
# ! THE LOGIN WINDOW WITHOUT FLASHES (accesso 0.003, exwin.so 0.042, 4
# December 2026): accesso 0.002 drew no card and no controls (ex_redraw does
# not draw buttons and text boxes): ex_draw_children of exwin.so 0.042.
if [ -f /exwin/bin/accesso ]; then
    if [ -f /bin/grep ]; then
        /exwin/bin/accesso -version | grep "0\.002" > /dev/null
        if [ $? = 0 ]; then
            echo "  ! /exwin/bin/accesso 0.002: la finestra dell'accesso esce senza caselle"
            echo "    ne' pulsanti. netupdate -check -yes"
            exit 1
        fi
    fi
fi
# ! ACPICA (voce 149, kernel 0.381, 4 December 2026): /dev/acpi.mod, power
# off through _PTS and _S5; netupdate 0.060 writes acpi = 1 into kernel.cfg.
# Without the module the kernel powers off the old way: said, not an error.
if [ ! -f /dev/acpi.mod ]; then
    if [ -f /bin/grep ]; then
        VECCHIO=0
        uname -a | grep "exos 0\.3[0-7][0-9] " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        uname -a | grep "exos 0\.380 " > /dev/null
        if [ $? = 0 ]; then
            VECCHIO=1
        fi
        if [ $VECCHIO = 0 ]; then
            echo "  - Manca /dev/acpi.mod: lo spegnimento non esegue _PTS del BIOS (va alla"
            echo "    vecchia maniera). netupdate -check -yes"
        fi
    fi
fi
# ! KERNEL 0.382 (4 December 2026): unix sockets with a name, /dev/zero,
# /dev/random and /dev/urandom (LibreOffice opens the last by name), Stage 2
# loading the kernel above 1 MB; automount 0.006 leaves alone a device
# someone else mounted (/tmp in RAM on the live CD gave five red lines).
if [ -f /bin/grep ]; then
    if [ -f /bin/automount ]; then
        /bin/automount -version | grep "0\.00[0-5]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - automount e' di prima della 0.006: prova a montare in /USB anche un"
            echo "    disco gia' montato da altri (righe rosse all'avvio). netupdate -check -yes"
        fi
    fi
    if [ ! -f /lib/ld-exos.so ]; then
        echo "  ! Manca /lib/ld-exos.so: i programmi non partono. netupdate -check -yes"
    fi
    # SYMBOLIC AND HARD LINKS (kernel 0.382, ext4.mod 0.012): rm before
    # 0.002 follows a link to a folder and empties its target
    if [ -f /bin/rm ]; then
        /bin/rm -version | grep "0\.001" > /dev/null
        if [ $? = 0 ]; then
            echo "  ! rm e' di prima della 0.002: con i collegamenti simbolici, rm -r entra in"
            echo "    un link a una cartella e la svuota. netupdate -check -yes, PRIMA di usare ln"
        fi
    fi
    if [ ! -f /bin/ln ]; then
        echo "  - Manca /bin/ln (collegamenti, kernel 0.382). netupdate -check -yes"
    fi
fi
# ! EXOFFICE (voce 144, netupdate 0.062, 5 December 2026): seven entries in
# the Ufficio group. A netupdate before 0.062 kept only the last menu line
# of a package: ExOffice alone, without Writer, Calc and the others.
if [ -f /exwin/app/exoffice/writer ]; then
    if [ -f /bin/grep ]; then
        grep "exwin/app/exoffice/writer" /exwin/lib/applicazioni.cfg > /dev/null
        if [ $? != 0 ]; then
            echo "  - ExOffice e' installato ma nel menu Ufficio mancano Writer, Calc..."
            echo "    (netupdate prima della 0.062): netupdate -check -yes, poi"
            echo "    netupdate -install:exoffice -yes"
        fi
    fi
fi
# ! THE CARET AND THE FOCUS (wserver 0.028, exwin.so 0.043, kernel 0.384,
# 5 December 2026). wserver before 0.028 never tells a window it has the
# keyboard: in ExOffice no text cursor, Calc stuck on its hint under "=s",
# File > Nuovo not opening the other program. exwin.so before 0.043: a
# 1-pixel caret glued to the focus ring, unseen in an empty box (the login
# window), never blinking.
if [ -f /bin/grep ]; then
    if [ -f /exwin/bin/wserver ]; then
        /exwin/bin/wserver -version | grep "0\.02[0-7]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - wserver e' di prima della 0.028: in ExOffice non si vede il cursore,"
            echo "    Calc si ferma sui suggerimenti e File > Nuovo non apre l'altro"
            echo "    programma. netupdate -check -yes, poi riavvia la scrivania"
        fi
    fi
    if [ -f /exwin/lib/exwin.so ]; then
        grep "0\.04[3-9]" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.043: il cursore delle caselle"
            echo "    di testo non lampeggia e in una casella vuota non si vede."
            echo "    netupdate -check -yes"
        fi
    fi
    # LibreOffice's single-instance socket left by a power-off under a
    # kernel before 0.384 is a plain file: ExOffice then ends at every
    # start. Taken away while no soffice runs (0.384 writes a socket).
    if [ -f /exwin/app/exoffice/writer ]; then
        ls /tmp | grep "OSL_PIPE_" > /dev/null
        if [ $? = 0 ]; then
            ps | grep "soffice" > /dev/null
            if [ $? != 0 ]; then
                rm /tmp/OSL_PIPE_*
                echo "  - Tolto da /tmp il socket rimasto di ExOffice (kernel di prima della"
                echo "    0.384, dopo uno spegnimento): senza, ExOffice non ripartiva."
            fi
        fi
    fi
fi
# ! THE CARDS (voce 157, netupdate 0.061, 4 December 2026): -check fetches
# and installs the sound and network drivers a card wants, and says how to
# turn on a dedicated video driver. The netupdate running this check may be
# the old one (it updates itself among the files, and the old process goes
# on): then the cards were not looked at. 0.061 says NETUPDATE_SCHEDE=1.
# ! LINE NUMBERS IN EXIDE (voce 176, 14 December 2026): exide 0.032 calls
# ex_textarea_set_line_numbers of exwin.so 0.046 and does not start without it.
if [ -f /bin/grep ] && [ -f /exwin/lib/exwin.so ] && [ -f /exwin/bin/exide ]; then
    grep "ex_textarea_set_line_numbers" /exwin/bin/exide > /dev/null
    if [ $? = 0 ]; then
        grep "ex_textarea_set_line_numbers" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.046: exide 0.032 non parte."
            echo "    netupdate -check -yes"
        fi
    fi
fi
# ! THE CODE EDITORS (voce 185, 17 December 2026): exeditor 0.011 and exide
# 0.033 use /exwin/lib/excodice.so (colours by language, the names on the
# left, the box of names and the parameters while typing), which needs the
# key hook of exwin.so 0.048. Without the library they do not start; with an
# older exwin.so neither does the library.
if [ -f /bin/grep ] && [ -f /exwin/lib/exwin.so ]; then
    if [ -f /exwin/bin/exeditor ]; then
        grep "excodice.so" /exwin/bin/exeditor > /dev/null
        if [ $? = 0 ]; then
            if [ ! -f /exwin/lib/excodice.so ]; then
                echo "  - manca /exwin/lib/excodice.so: /exwin/bin/exeditor non parte. netupdate -check -yes"
            fi
        fi
    fi
    if [ -f /exwin/bin/exide ]; then
        grep "excodice.so" /exwin/bin/exide > /dev/null
        if [ $? = 0 ]; then
            if [ ! -f /exwin/lib/excodice.so ]; then
                echo "  - manca /exwin/lib/excodice.so: /exwin/bin/exide non parte. netupdate -check -yes"
            fi
        fi
    fi
    if [ -f /exwin/lib/excodice.so ]; then
        grep "ex_textarea_set_key_hook" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.048: exeditor ed exide non"
            echo "    partono (excodice.so vuole il gancio dei tasti). netupdate -check -yes"
        fi
        # 0.003: before it a .cpp with <iostream> ate the whole RAM
        grep "/exos/include/c++" /exwin/lib/excodice.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/excodice.so e' di prima della 0.003: un file .cpp con"
            echo "    #include <iostream> esaurisce la RAM. netupdate -check -yes"
        fi
    fi
fi
# ! EXIRC (voce 166, 9 December 2026): the IRC client in Avvio > Internet,
# irc:// and ircs:// in tipi.txt. Its taskbar entry blinks on a highlight
# with wserver 0.031, exwin.so 0.045 (ex_window_attention: exirc does not
# start without it) and pm 0.039.
if [ -f /bin/grep ] && [ -f /exwin/lib/exwin.so ]; then
    if [ ! -f /exwin/bin/exirc ]; then
        echo "  - Manca /exwin/bin/exirc (il client IRC, Avvio > Internet)."
        echo "    netupdate -check -yes"
    else
        grep "ex_window_attention" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.045: exirc non parte."
            echo "    netupdate -check -yes"
        fi
        grep "exwin/bin/exirc" /exwin/lib/applicazioni.cfg > /dev/null
        if [ $? != 0 ]; then
            echo "  - exirc c'e' ma non e' nel menu Internet: il menu e' tuo"
            echo "    (Impostazioni > Sistema > Applicazioni del menu): aggiungi"
            echo "    /exwin/bin/exirc con l'icona /exwin/icon/baseapp/exirc_64.ico"
        fi
        if [ -f /exwin/bin/wserver ]; then
            /exwin/bin/wserver -version | grep "0\.0[0-2][0-9]\|0\.030" > /dev/null
            if [ $? = 0 ]; then
                echo "  - wserver e' di prima della 0.031: la voce di exirc non lampeggia"
                echo "    nella barra quando ti nominano. netupdate -check -yes, poi esci"
                echo "    e rientra nella sessione grafica"
            fi
        fi
        if [ -f /exwin/bin/pm ]; then
            /exwin/bin/pm -version | grep "0\.0[0-2][0-9]\|0\.03[0-8]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - pm e' di prima della 0.039: la barra non fa lampeggiare chi chiede"
                echo "    attenzione (exirc). netupdate -check -yes, poi esci e rientra"
            fi
        fi
    fi
fi
# ! GESTIONE RISORSE (voce 143, 6 December 2026): /exwin/bin/risorse in
# Avvio > Strumenti, the clock's right button (orologio 0.004). Its numbers
# come from kernel 0.385 (the memory of a process), ip.drv 0.030 (the bytes
# of the card), the video drivers' engine time: older ones show 0 there.
if [ -f /bin/grep ]; then
    if [ -f /exwin/lib/exwin.so ] && [ ! -f /exwin/bin/risorse ]; then
        echo "  - Manca /exwin/bin/risorse (Gestione risorse, Avvio > Strumenti)."
        echo "    netupdate -check -yes"
    fi
    if [ -f /exwin/bin/risorse ]; then
        grep "exwin/bin/risorse" /exwin/lib/applicazioni.cfg > /dev/null
        if [ $? != 0 ]; then
            echo "  - Gestione risorse c'e' ma non e' nel menu Strumenti: il menu e' tuo"
            echo "    (Impostazioni > Sistema > Applicazioni del menu): aggiungi"
            echo "    /exwin/bin/risorse con l'icona /exwin/icon/baseapp/risorse_64.ico"
        fi
        if [ -f /exwin/bin/orologio ]; then
            /exwin/bin/orologio -version | grep "0\.00[0-3]" > /dev/null
            if [ $? = 0 ]; then
                echo "  - orologio e' di prima della 0.004: il tasto destro sull'ora non apre"
                echo "    Data e ora ne' Gestione risorse. netupdate -check -yes"
            fi
        fi
    fi
    if [ -f /dev/ip.drv ]; then
        /dev/ip.drv -version | grep "0\.0[0-2][0-9]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - ip.drv e' di prima della 0.030: Gestione risorse non vede i byte della"
            echo "    rete. netupdate -check -yes, poi riavvia"
        fi
    fi
fi
# ! THE LOGIN SCREEN'S SERVICES BOX (voce 163, accesso 0.004, 7 December
# 2026) and the Sviluppo group of the Start menu (EX-IDE moved there from
# Strumenti: netupdate's menu merge moves a program to its new place).
if [ -f /bin/grep ] && [ -f /exwin/bin/accesso ]; then
    /exwin/bin/accesso -version | grep "0\.00[0-3]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - accesso e' di prima della 0.004: la finestra dell'accesso non mostra"
        echo "    i servizi in ascolto. netupdate -check -yes"
    fi
fi
# wserver 0.030 (voce 168, 8 December 2026): GTK windows with their own
# title bar are dragged and resized by the server (WIN_MSG_MUOVI) and stay
# in the taskbar; an older one leaves them stuck where they opened.
if [ -f /bin/grep ] && [ -f /exwin/bin/wserver ]; then
    /exwin/bin/wserver -version | grep "0\.0[0-2][0-9]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - wserver e' di prima della 0.030: le finestre GTK con la barra"
        echo "    propria non si trascinano e mancano dalla barra delle applicazioni."
        echo "    netupdate -check -yes, poi esci e rientra nella sessione grafica"
    fi
fi
if [ -f /bin/grep ] && [ -f /exwin/bin/exide ] && [ -f /exwin/lib/applicazioni.cfg ]; then
    grep "submenu=Sviluppo" /exwin/lib/applicazioni.cfg > /dev/null
    if [ $? != 0 ]; then
        echo "  - Nel menu Avvio manca il gruppo Sviluppo (EX-IDE, Glade, i demo di"
        echo "    GTK): netupdate -check -yes rimette il menu di serie e tiene le tue voci"
    fi
fi
# ! THE TELNET CLIENT (voce 167, telnet 0.002, 7 December 2026): termios and
# sockets (any terminal), TLS, the BBSes. Ctrl+] - its menu - needs kbd.drv
# 0.014 on the console: before, Ctrl+] typed a bare ']'.
if [ -f /bin/grep ] && [ -f /bin/telnet ]; then
    /bin/telnet -version | grep "telnet 0\.001" > /dev/null
    if [ $? = 0 ]; then
        echo "  - telnet e' la 0.001: solo console, niente TLS ne' BBS. netupdate -check -yes"
    fi
    if [ -f /dev/kbd.drv ]; then
        /dev/kbd.drv -version | grep "0\.01[0-3]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - kbd.drv e' di prima della 0.014: sulla console Ctrl+] (il menu di"
            echo "    telnet) scrive ']'. netupdate -check -yes, poi riavvia"
        fi
    fi
fi
# ! FREEBASIC'S CONSOLE (voce 173, 14 December 2026): INKEY, GETKEY and
# MULTIKEY at the console need kbd.drv 0.015 (Linux's K_MEDIUMRAW and
# KDGKBENT); LOCATE, COLOR and CLS in ExWin's terminal need exwin.so 0.046,
# which speaks xterm (an older one swallows every escape sequence).
if [ -f /bin/grep ]; then
    if [ -f /dev/kbd.drv ]; then
        /dev/kbd.drv -version | grep "0\.01[0-4]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - kbd.drv e' di prima della 0.015: i programmi FreeBASIC alla console"
            echo "    non leggono MULTIKEY. netupdate -check -yes, poi riavvia"
        fi
    fi
    if [ -f /exwin/lib/exwin.so ]; then
        grep "xterm-256color" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.046: il Terminale non ha"
            echo "    colori ne' posizioni (LOCATE, COLOR, ncurses). netupdate -check -yes"
        fi
    fi
fi
# ! exwin.h WITHOUT appmenu.h (voce 174, 14 December 2026): exwin.h includes
# it, the tools never carried it, and every ExWin program compiled inside
# EX-OS (ExIDE's projects) stopped on "appmenu.h: no such file". The tools'
# package carries it since; netupdate brings it as a new file.
if [ -f /exos/include/exwin.h ] && [ ! -f /exos/include/appmenu.h ]; then
    echo "  - /exos/include/appmenu.h manca: i programmi ExWin compilati qui"
    echo "    (ExIDE) si fermano su exwin.h. netupdate -check -yes lo porta"
fi
# ! THE SHUTDOWN ASKS FIRST (voce 169, 8 December 2026): shutdown 0.002 waits
# 3 s at a terminal (Esc cancels), reboot/halt/poweroff are its copies.
# netupdate 0.063 asks for names with # and % percent-encoded (mypaint's
# brushes came back wrong or with 400).
if [ -f /bin/grep ] && [ -f /bin/shutdown ]; then
    /bin/shutdown -version | grep "shutdown 0\.001" > /dev/null
    if [ $? = 0 ]; then
        echo "  - shutdown e' la 0.001: spegne senza i 3 secondi per annullare. netupdate -check -yes"
    fi
fi
if [ -f /bin/grep ] && [ -f /bin/netupdate ]; then
    # EX-OS grep has no \|, and these scripts use no ||: two plain checks
    VECCHIO=""
    /bin/netupdate -version | grep "netupdate 0\.0[0-5][0-9]" > /dev/null
    if [ $? = 0 ]; then VECCHIO=1; fi
    /bin/netupdate -version | grep "netupdate 0\.06[0-2]" > /dev/null
    if [ $? = 0 ]; then VECCHIO=1; fi
    if [ -n "$VECCHIO" ]; then
        echo "  - netupdate e' di prima della 0.063: i file con # o % nel nome (i pennelli"
        echo "    di mypaint) arrivano sbagliati. netupdate -check -yes, poi di nuovo"
    fi
fi
# ! GLIB'S SECOND LIST OF DATA FOLDERS (7 December 2026): xdgmime looked in
# /usr/share by default, every PNG was application/octet-stream and Glade
# and gtk3-demo aborted from the menu. The type of a PNG that GTK 3 or
# Glade brings says whether the GLib on the disk is the new one.
PNGPROVA=""
if [ -f /exos/share/icons/hicolor/256x256/apps/gtk3-demo.png ]; then
    PNGPROVA=/exos/share/icons/hicolor/256x256/apps/gtk3-demo.png
fi
if [ -f /exos/share/glade/pixmaps/plus.png ]; then
    PNGPROVA=/exos/share/glade/pixmaps/plus.png
fi
if [ -f /bin/grep ] && [ -f /exos/bin/gio ] && [ -n "$PNGPROVA" ] && [ -f /exos/share/mime/mime.cache ]; then
    /exos/bin/gio info -a standard::content-type $PNGPROVA | grep "image/png" > /dev/null
    if [ $? != 0 ]; then
        echo "  - GLib non riconosce i PNG (gio info dice un altro tipo): Glade e GTK3"
        echo "    demo si chiudono subito. netupdate -check -yes porta la GLib nuova."
    fi
fi
# voce 170 (9 December 2026): login 0.010 and accesso 0.005 read
# /boot/ambiente.cfg and ~/.ambiente at every session.
if [ -f /bin/grep ] && [ -f /bin/login ]; then
    /bin/login -version | grep "login 0\.00[0-9]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - login e' di prima della 0.010: /boot/ambiente.cfg e ~/.ambiente non"
        echo "    si leggono all'accesso. netupdate -check -yes"
    fi
fi
# voce 171 (9 December 2026): GTK draws its own buttons with the Adwaita
# icons; without them the arrows and the X of a field are an empty square.
if [ -f /exos/lib/libgtk-3.so.0 ] || [ -f /exos/lib/libgtk-4.so.1 ]; then
    if [ ! -f /exos/share/icons/Adwaita/index.theme ] || [ ! -f /exos/share/icons/hicolor/index.theme ]; then
        echo "  - GTK c'e' ma mancano i temi di icone (Adwaita, hicolor): i bottoni di"
        echo "    Glade e dei programmi GTK restano senza icone. netupdate -check -yesall"
    fi
fi
# ! EVERY NETWORK CARD (voce 101, 9 December 2026): the card drivers drive
# all the cards of their model, ip.drv 0.031 uses them all (one interface
# each), dhcp 0.005 asks an address on each, ipcfg 0.009 lists them.
if [ -f /bin/grep ] && [ -f /dev/ip.drv ]; then
    /dev/ip.drv -version | grep "0\.0[0-2][0-9]\|0\.030" > /dev/null
    if [ $? = 0 ]; then
        echo "  - ip.drv e' di prima della 0.031: usa una scheda di rete sola anche"
        echo "    se ce ne sono altre. netupdate -check -yes, poi riavvia"
    fi
fi
# ! SEVERAL PROGRAMS PLAY TOGETHER (D20b, 9 December 2026): the audio
# drivers mix them (ac97 0.006, hdaudio 0.009, sb 0.005, es1371 0.005);
# before, the second one got "occupato" - Exilla mute under a desktop sound.
if [ -f /bin/grep ] && [ -f /dev/ac97.drv ]; then
    /dev/ac97.drv -version | grep "0\.00[0-5]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - ac97.drv e' di prima della 0.006: suona un programma alla volta. netupdate -check -yes"
    fi
fi
if [ -f /bin/grep ] && [ -f /dev/hdaudio.drv ]; then
    /dev/hdaudio.drv -version | grep "0\.00[0-8]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - hdaudio.drv e' di prima della 0.009: suona un programma alla volta. netupdate -check -yes"
    fi
fi
if [ -f /bin/grep ] && [ -f /dev/sb.drv ]; then
    /dev/sb.drv -version | grep "0\.00[0-4]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - sb.drv e' di prima della 0.005: un programma alla volta, e con il kernel"
        echo "    di prima della 0.388 il buffer finisce sopra i 16 MB. netupdate -check -yes"
    fi
fi
if [ -f /bin/grep ] && [ -f /dev/es1371.drv ]; then
    /dev/es1371.drv -version | grep "0\.00[0-4]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - es1371.drv e' di prima della 0.005: suona un programma alla volta. netupdate -check -yes"
    fi
fi
# ! KERNEL 0.393 (17 December 2026): the monotonic clock to the nanosecond
# (voce 182: on 10 ms steps GTK 4 kept a processor busy with an idle window)
# and the TCB's words for errno, pthread_self and the DTV (voce 180 J);
# mlock as Linux and the disks' areas (voce 181).
if [ -f /bin/grep ] && [ -f /bin/uname ]; then
    uname -r | grep "^0\.[0-2][0-9][0-9]\|^0\.3[0-8][0-9]\|^0\.39[0-2]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - il kernel e' di prima della 0.393: l'orologio monotono va a scatti di"
        echo "    10 ms e i programmi GTK 4 tengono occupato il processore; mlock non"
        echo "    blocca niente. netupdate -check -yes, poi riavvia"
    fi
fi
if [ -f /bin/grep ] && [ -f /dev/ramdisk.drv ]; then
    /dev/ramdisk.drv -version | grep "0\.00[0-3]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - ramdisk.drv e' di prima della 0.004: il disco in RAM (/tmp del CD)"
        echo "    passa 4 KB per volta. netupdate -check -yes"
    fi
fi
# ! /boot/hosts (D63, 17 December 2026): the libc and lib/dns.c read it before
# the DNS; a program built before does not know it (the file's name is in it)
if [ -f /bin/grep ] && [ -f /bin/host ]; then
    grep "/boot/hosts" /bin/host > /dev/null
    if [ $? != 0 ]; then
        echo "  - host, ping e netupdate sono di prima di /boot/hosts: i nomi scritti"
        echo "    li' non valgono. netupdate -check -yes"
    fi
fi
# ! THE SCREEN'S MODE WITHOUT A REBOOT (voce 184, 16 December 2026): kernel
# 0.392, wserver 0.032, exwin.so 0.047, pm 0.040, and the card's driver
# offering its modes (bga.drv 0.002 -servizio, nv50.drv 0.016 -2dservizio);
# wserver 0.033 finds the 2D engine when it comes and goes (step C).
if [ -f /bin/grep ] && [ -f /exwin/bin/wserver ]; then
    /exwin/bin/wserver -version | grep "0\.0[0-2][0-9]\|0\.03[01]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - wserver e' di prima della 0.032: la risoluzione si cambia solo"
        echo "    riavviando. netupdate -check -yes, poi esci e rientra nella sessione grafica"
    else
        /exwin/bin/wserver -version | grep "0\.032" > /dev/null
        if [ $? = 0 ]; then
            echo "  - wserver e' la 0.032: un driver 2D avviato o fermato dopo la scrivania"
            echo "    non viene seguito. netupdate -check -yes, poi esci e rientra"
        fi
    fi
    if [ -f /exwin/lib/exwin.so ]; then
        grep "ex_screen_set_mode" /exwin/lib/exwin.so > /dev/null
        if [ $? != 0 ]; then
            echo "  - /exwin/lib/exwin.so e' di prima della 0.047: il pannello Video nuovo"
            echo "    non parte. netupdate -check -yes"
        fi
    fi
    if [ -f /exwin/bin/pm ]; then
        /exwin/bin/pm -version | grep -E "0\.0([0-3][0-9]|40)" > /dev/null
        if [ $? = 0 ]; then
            echo "  - pm e' di prima della 0.041: un programma nuovo compare nel menu solo"
            echo "    dopo Esci e un nuovo accesso. netupdate -check -yes, poi esci e rientra"
        fi
        /exwin/bin/pm -version | grep "0\.0[0-3][0-9]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - pm e' di prima della 0.040: il pannello Video cambia il modo solo"
            echo "    al riavvio. netupdate -check -yes, poi esci e rientra"
        fi
    fi
    if [ -f /boot/avvio.sh ]; then
        grep "bga.drv -avvio" /boot/avvio.sh > /dev/null
        if [ $? = 0 ]; then
            grep "bga.drv -servizio" /boot/avvio.sh > /dev/null
            if [ $? != 0 ]; then
                echo "  - /boot/avvio.sh accende bga.drv senza -servizio: la risoluzione"
                echo "    non si cambia dalla scrivania. Ridai bga.drv -install LxA (il"
                echo "    modo di adesso) e riavvia"
            fi
            # voce 184 step A: bga.drv 0.003 -ferma
            if [ -f /dev/bga.drv ]; then
                /dev/bga.drv -version | grep "0\.00[0-2]" > /dev/null
                if [ $? = 0 ]; then
                    echo "  - bga.drv e' di prima della 0.003: non si ferma senza riavviare"
                    echo "    (bga.drv -ferma). netupdate -check -yes"
                fi
            fi
        fi
    fi
    if [ -f /dev/nv50.drv ]; then
        /dev/nv50.drv -version | grep "0\.00[0-9]\|0\.01[0-5]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - nv50.drv e' di prima della 0.016: la risoluzione si cambia solo"
            echo "    riavviando. netupdate -check -yes"
        else
            # voce 184 step A: nv50.drv 0.017 -ferma, the boot mode (0x0)
            /dev/nv50.drv -version | grep "0\.016" > /dev/null
            if [ $? = 0 ]; then
                echo "  - nv50.drv e' la 0.016: non si ferma senza riavviare (nv50.drv"
                echo "    -ferma) e non torna al modo dell'avvio. netupdate -check -yes"
            fi
        fi
    fi
    # voce 184 step D: svga.drv 0.008 -servizio (the BIOS in x86emu)
    if [ -f /dev/svga.drv ]; then
        /dev/svga.drv -version | grep "0\.00[0-7]" > /dev/null
        if [ $? = 0 ]; then
            echo "  - svga.drv e' di prima della 0.008: senza driver della scheda il"
            echo "    modo si cambia solo riavviando. netupdate -check -yes"
        fi
    fi
fi
# voce 193: NX at 64 bit (kernel 0.400). A CPU of the last fifteen years has it:
# if the log says no, it is off in the BIOS
if [ -f /bin/dmesg ]; then
    /bin/dmesg | grep "la CPU non ha NX" > /dev/null
    if [ $? = 0 ]; then
        echo "  - NX e' spento: il codice messo nei dati puo' essere eseguito. Se la"
        echo "    CPU e' recente accendilo nel BIOS (Execute Disable, XD o NX)."
    fi
fi
# listabug K8: the fine timer that could not start (0.409)
if [ -f /bin/dmesg ]; then
    /bin/dmesg | grep "le attese finiscono al battito" > /dev/null
    if [ $? = 0 ]; then
        echo "  - Le attese dei programmi finiscono ogni 10 ms e non al microsecondo:"
        echo "    questa macchina non ha un timer adatto (dmesg, riga TEMPO). Va lo"
        echo "    stesso, come prima della 0.409: niente da fare."
    fi
fi
# listabug K15: what is typed early is kept (kbd.drv 0.018); sshd 0.005
if [ -f /dev/kbd.drv ]; then
    /dev/kbd.drv -version | grep "0\.01[0-7]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - kbd.drv e' di prima della 0.018: un comando scritto mentre un altro"
        echo "    gira va perso. netupdate -check -yes"
    fi
fi
if [ -f /bin/sshd ]; then
    /bin/sshd -version | grep "0\.00[1-4]" > /dev/null
    if [ $? = 0 ]; then
        echo "  - sshd e' di prima della 0.005: con ssh l'uscita dei comandi aspetta un"
        echo "    tasto. netupdate -check -yes"
    fi
fi
# voce 194: the disk's interrupt line closed because of another card (0.406)
if [ -f /bin/dmesg ]; then
    /bin/dmesg | grep "suona a vuoto" > /dev/null
    if [ $? = 0 ]; then
        echo "  - Una scheda senza driver tiene occupato l'interrupt del disco: il"
        echo "    disco va lo stesso, un po' piu' piano. Guarda con hwinfo quali"
        echo "    schede non hanno il driver e installalo."
    fi
fi
if [ "$NETUPDATE_SCHEDE" != 1 ]; then
    echo "  - Questo giro di netupdate non ha guardato le schede (driver audio e"
    echo "    rete, istruzioni per il video): ridai netupdate -check -yes"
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
