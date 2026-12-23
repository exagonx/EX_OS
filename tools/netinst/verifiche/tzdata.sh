# pacchetto = tzdata
# =============================================================================
# tools/netinst/verifiche/tzdata.sh -- the time zones of the world (0.409)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# lib/libc_tempo.c looks for TZ=Europe/Rome in $TZDIR, /exos/share/zoneinfo
# and /usr/share/zoneinfo. Without the file the program runs in UTC and says
# nothing, as on Linux. An older kernel comes with a libc that ignores TZ.
# =============================================================================
!silenced
if [ ! -f /exos/share/zoneinfo/Europe/Rome ]; then
    echo "  ! tzdata: manca /exos/share/zoneinfo/Europe/Rome: netupdate -install:tzdata"
    exit 1
fi
if [ ! -f /exos/share/zoneinfo/America/New_York ]; then
    echo "  ! tzdata: manca /exos/share/zoneinfo/America/New_York: netupdate -install:tzdata"
    exit 1
fi
exit 0
