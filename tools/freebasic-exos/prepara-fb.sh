#!/bin/sh
# =============================================================================
# tools/freebasic-exos/prepara-fb.sh - FreeBASIC for 32-bit EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/freebasic-exos/prepara-fb.sh [libfb|fbc|tutto]   (default: tutto)
#
# ! SINCE VOCE 173 (15 December 2026) THIS IS prepara-fb110.sh 32. This one
# assembled the 1.07.3 bootstrap into cross_build/fb-build-exos, a version
# the Makefile no longer takes (FB_VERSIONE 1.10.1, fb-build-110), with the
# August runtime layer src/rtlib/exos that applica.py no longer puts in the
# tree. The old script lives on in git history. Kept so that old notes and
# habits still land on the right build.
# =============================================================================
cd "$(dirname "$0")" || exit 1
COSA=${1:-tutto}
case "$COSA" in
    libfb|fbc|tutto) ;;
    *) echo "prepara-fb.sh: albero e uscita non si scelgono piu': usa prepara-fb110.sh 32 [libfb|fbc|tutto]" >&2; exit 2 ;;
esac
exec sh ./prepara-fb110.sh 32 "$COSA"
