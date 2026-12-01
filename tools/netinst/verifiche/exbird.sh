# pacchetto = exbird
# =============================================================================
# tools/netinst/verifiche/exbird.sh -- Exbird, the mail (Thunderbird for EX-OS,
# voce 137)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# A package of its own, never in the base system: -install:exbird puts the
# program, the launcher and the icons in /exwin/app/exbird and the line
# Internet/Exbird in the start menu. Checks that the pieces are all there
# (a cut download leaves libxul.so without its tail and nothing starts).
# (the EX-OS sh has if, not for: one block per file)
# =============================================================================
!silenced
if [ ! -f /exwin/app/exbird/thunderbird ]; then
    echo "  ! Manca /exwin/app/exbird/thunderbird: netupdate -install:exbird"
    exit 1
fi
if [ ! -f /exwin/app/exbird/libxul.so ]; then
    echo "  ! Manca /exwin/app/exbird/libxul.so: netupdate -check -yes"
    exit 1
fi
if [ ! -f /exwin/app/exbird/exbird ]; then
    echo "  ! Manca il lanciatore /exwin/app/exbird/exbird: netupdate -check -yes"
    exit 1
fi
MENU=/exwin/lib/applicazioni.cfg
if [ ! -f $MENU ]; then
    MENU=/exwin/lib/applicazioni.txt
fi
grep "Exbird" $MENU > /dev/null
if [ $? != 0 ]; then
    echo "  ! Exbird non e' nel menu Avvio > Internet: netupdate -install:exbird"
    exit 1
fi
# ! THE LAUNCHER WANTS exwin.so 0.033 (ex_spawn_big, 30 November 2026): with
# an older one it does not start at all (missing symbol).
if [ -f /exwin/lib/exwin.so ]; then
    grep "ex_spawn_big" /exwin/lib/exwin.so > /dev/null
    if [ $? != 0 ]; then
        echo "  ! /exwin/lib/exwin.so e' di prima della 0.033: Exbird non parte. netupdate -check -yes"
        exit 1
    fi
fi
# ! THE ACCOUNT WIZARD WANTS /lib/libresolv.so.2 (30 November 2026): it asks
# the MX records of the mail domain through it; without, "Looking up
# configuration" spins forever.
if [ ! -f /lib/libresolv.so.2 ]; then
    echo "  ! Manca /lib/libresolv.so.2: la creazione dell'account resta su Looking up"
    echo "    configuration con la ruota che gira. netupdate -check -yes"
    exit 1
fi
# ! THE GOOGLE LOGIN (OAuth2) OPENS IN THE PROGRAM OF https: (30 November
# 2026): EXBrowser does not carry it to the end. netupdate 0.055 gives
# http: and https: to Exilla at -install:exilla, if the user had not chosen.
if [ -f /exwin/app/exilla/exilla ]; then
    grep "https:" /boot/tipi.cfg > /dev/null 2>&1
    if [ $? != 0 ]; then
        echo "  ! Gli indirizzi web si aprono con EXBrowser: l'accesso a Gmail resta su"
        echo "    Waiting for authorization. netupdate -check -yes, poi netupdate -install:exilla"
        echo "    (oppure Impostazioni > Applicazioni, https: con Exilla)"
    fi
fi
exit 0
