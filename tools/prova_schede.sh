#!/bin/bash
# =============================================================================
# tools/prova_schede.sh - netupdate 0.061 looks at the cards (voce 157)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_schede.sh                    64 bit (dist/netinst_64)
#     EXOS_ARCH=i386 tools/prova_schede.sh     32 bit (dist/netinst)
#
# A disk installed from the CD in a QEMU WITHOUT a sound card (so hwconfig
# leaves ac97.drv on the CD), then booted WITH an AC'97 (8086:2415, the
# .102's) and the standard VGA (1234:1111), the repository served at
# 10.0.2.100 as in prova_verifiche.sh:
#   1. netupdate -schede: ac97.drv missing from the disk, the e1000 on;
#   2. netupdate -check -yes: ac97.drv fetched, `audio -i -muto` run,
#      audio = /dev/ac97.drv in kernel.cfg; the video says bga.drv and how;
#   3. a second -check -yes says nothing about the cards (said once);
#   4. netupdate -schede says everything again: audio in kernel.cfg, video.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$PWD
ARCH="${EXOS_ARCH:-x86_64}"
D="/tmp/exos-prove/schede-$ARCH"
rm -rf "$D"; mkdir -p "$D"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; REPO=dist/netinst_64
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA="";            REPO=dist/netinst
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
grep -q '^dev/ac97.drv' "$REPO/elenco.txt" || { echo "$REPO senza dev/ac97.drv" >&2; exit 1; }

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }

echo "=== 1. disco installato dal CD, senza scheda audio ($ARCH) ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM \
    EXOS_QEMU=$Q EXOS_ISTANZA=sc$ARCH EXOS_SUPPORTO=cd EXOS_HD="$IMG" bash "$D/mkhd.sh" 256 > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita (vedi $D/install.log)"
    echo "=== $ok riusciti, $no no ==="; exit 1; }

NOME=$(basename "$REPO")
mkdir -p "$D/srv"
cp -al "$RADICE/$REPO" "$D/srv/$NOME" 2>/dev/null || { rm -rf "$D/srv/$NOME"; cp -as "$RADICE/$REPO" "$D/srv/$NOME"; }
printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"
chmod +x "$D/http.sh"

echo "=== 2. con l'AC'97 e la VGA standard ==="
EXOS_QEMU=$Q EXOS_ISTANZA=sch$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=512M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="$EXTRA -vga std -audiodev none,id=muto -device AC97,audiodev=muto -drive file=$IMG,format=raw,if=ide -nic user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
    timeout 2400 python3 tools/qemu_drive.py "root@2" "root@6" "keymap us@3" \
    "echo tipo = HTTP > /boot/netupdate.cnf@2" "echo url = 10.0.2.100/netinst >> /boot/netupdate.cnf@2" \
    "ls /dev/ac97.drv /dev/bga.drv@3" \
    "echo SCHEDE-PRIMA@1" "netupdate -schede@~60" \
    "echo CHECK-1@1" "netupdate -check -yes@~900" \
    "echo CFG@1" "grep audio /boot/kernel.cfg@3" "cat /boot/netupdate.schede@3" \
    "echo CHECK-2@1" "netupdate -check -yes@~600" \
    "echo SCHEDE-DOPO@1" "netupdate -schede@~60" "echo FINE-PROVA@1" "sync@5" > "$D/q.log" 2>&1
tr -d '\r' < "$D/q.log" | sed 's/\x1b\[[0-9;]*m//g' | sed -n '/^=== seriale dal prompt/,$p' > "$D/s.txt"
tratto() { sed -n "/^$1\$/,/^$2\$/p" "$D/s.txt"; }

P=$(tratto SCHEDE-PRIMA CHECK-1)
echo "$P" | grep -aq "audio .*manca ac97.drv su questo disco" && si "-schede: ac97.drv manca sul disco" || no "-schede prima: $(echo "$P" | grep -a audio | head -2)"
echo "$P" | grep -aq "rete .*e1000.drv, acceso da /boot/avvio.sh" && si "-schede: la e1000 accesa" || no "-schede: la rete non e' detta accesa"
C1=$(tratto CHECK-1 CFG)
echo "$C1" | grep -aq "+ dev/ac97.drv" && si "-check: ac97.drv scaricato" || no "-check: ac97.drv non scaricato"
echo "$C1" | grep -aq "la provo con audio -i -muto" && si "-check: audio -i -muto" || no "-check: audio -i non lanciato"
echo "$C1" | grep -aq "il suono e' installato (audio = /dev/ac97.drv)" && si "-check: il suono e' installato" \
    || no "-check: suono non installato: $(echo "$C1" | grep -a -A3 "audio -i" | head -6)"
echo "$C1" | grep -aq "video QEMU/Bochs VGA: c'e' un driver suo, bga.drv" && si "-check: il video dice bga.drv" \
    || no "-check: niente istruzioni per il video: $(echo "$C1" | grep -a video)"
echo "$C1" | grep -aq "bga.drv -install 1280x800" && si "-check: e come accenderlo" || no "-check: manca come accenderlo"
tratto CFG CHECK-2 | grep -aq "^audio *= /dev/ac97.drv" && si "kernel.cfg: audio = /dev/ac97.drv" || no "kernel.cfg senza audio"
tratto CFG CHECK-2 | grep -aq "^1234:1111 video bga.drv" && si "/boot/netupdate.schede ricorda il video" || no "/boot/netupdate.schede senza il video"
C2=$(tratto CHECK-2 SCHEDE-DOPO)
echo "$C2" | grep -aq "Le schede di questa macchina" && no "il secondo -check ripete le schede: $(echo "$C2" | grep -a -A3 "Le schede")" \
    || si "il secondo -check non ripete niente"
P2=$(tratto SCHEDE-DOPO FINE-PROVA)
echo "$P2" | grep -aq "audio .*in kernel.cfg (audio = /dev/ac97.drv)" && si "-schede dopo: audio in kernel.cfg" || no "-schede dopo: $(echo "$P2" | grep -a audio)"
echo "$P2" | grep -aq "video QEMU/Bochs VGA: c'e' un driver suo" && si "-schede dopo: ripete il video" || no "-schede dopo: niente video"
grep -aq "\[FAULT\]\|PANIC" "$D/s.txt" && no "un [FAULT] o un PANIC" || si "nessun [FAULT]"
echo "=== $ok riusciti, $no no ($ARCH) ==="
[ $no -eq 0 ]
