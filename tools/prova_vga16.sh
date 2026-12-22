#!/bin/bash
# tools/prova_vga16.sh 32|64 [dir] - the console in 640x480, 16 colours, by
# registers (voce 184 step E): asked with svga = vga, and as the way out when
# the card lacks the resolution. EXOS_ISO: another CD. About half a minute.
set -e
P=$(cd "$(dirname "$0")/.." && pwd)
case "$1" in 32) I=$P/dist/exos.iso ;; 64) I=$P/dist/exos64.iso ;;
    *) echo "uso: $0 32|64 [cartella]"; exit 2 ;; esac
D=${2:-/tmp/exos/vga16-$1}; mkdir -p "$D"
echo "=== vga a 16 colori, $1 bit ==="
exec python3 -I "$P/tools/prove/vga16.py" "${EXOS_ISO:-$I}" "$1" "$D" "$P/kernel/arch/x86/font8x16.c"
