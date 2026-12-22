#!/bin/bash
# tools/librerie-exos/libm.sh 32|64 — libm.so.4 (openlibm, shared) from the
# sysroot's libm.a, into the sysroots and cross_build/libm-exosBIT (voce 195).
# Until 22 December 2026 only the first ported library made it, on its way: a
# fresh toolchain without any had no libm.so, and quickjs.so did not link.
set -u
: "${TC:=}"
BIT="${1:-}"
. "$(dirname "$0")/../toolchain.sh"
R=$EXOS_RADICE
case "$BIT" in
    32) T=i386-exos;   CROSS=$TC/exos-cross;   ALTRO=$CROSS ;;
    64) T=x86_64-exos; CROSS=$TC/exos-cross64; ALTRO=$CROSS ;;
    *) echo "uso: $0 32|64" >&2; exit 2 ;;
esac
. "$R/tools/librerie-exos/comune.sh"
lib_libm
