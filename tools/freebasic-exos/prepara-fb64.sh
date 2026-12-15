#!/bin/sh
# =============================================================================
# tools/freebasic-exos/prepara-fb64.sh - FreeBASIC for 64-bit EX-OS (@FB-64)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/freebasic-exos/prepara-fb64.sh [libfb|fbc|tutto]   (default: tutto)
#
# ! SINCE VOCE 173 (14 December 2026) THIS IS prepara-fb110.sh 64. This one
# built the runtime from the August layer src/rtlib/exos, which applica.py no
# longer puts in the tree: the runtime is now Linux's own (unix/, linux/), at
# 32 and 64 bit from one script. Kept so that old notes and habits still work.
# "prova" is gone: tools/prova_freebasic.sh 64 tests inside EX-OS.
# =============================================================================
cd "$(dirname "$0")" || exit 1
COSA=${1:-tutto}
[ "$COSA" = prova ] && { echo "prova: usa tools/prova_freebasic.sh 64" >&2; exit 2; }
exec sh ./prepara-fb110.sh 64 "$COSA"
