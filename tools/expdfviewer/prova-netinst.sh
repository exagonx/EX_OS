#!/bin/bash
# =============================================================================
# tools/expdfviewer/prova-netinst.sh - ExPdfViewer installed as a user
# installs it: the poppler package from the network repository, on a disk
# installed from the CD (64 bit; voce 188)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/expdfviewer/prova-netinst.sh [dir]
#
# dist/netinst_64 (make tools64 netinst64) served by
# tools/prova_netupdate_http.py through QEMU's guestfwd. A two-page PDF made
# on the host (page 1 red, page 2 blue, the second landscape) goes into the
# disk's /boot with debugfs. netupdate -install:poppler -yes, the menu line
# Ufficio/ExPdfViewer in applicazioni.cfg, pdfinfo and pdftoppm at the
# console, then the desktop: /exos/bin/expdfviewer /boot/due.pdf, the screen
# must turn red where the page is; End goes to the last page, blue; Ctrl+Q
# ends it with code 0 and its PNGs leave /tmp.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
RADICE=$PWD
D="${1:-/tmp/exos-prove/expdf-netinst}"
rm -rf "$D"; mkdir -p "$D/foto"
ISO=dist/exos64.iso; REPO=dist/netinst_64
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
grep -q '^\[poppler\]' "$REPO/app.txt" 2>/dev/null || { echo "$REPO non ha [poppler]: make tools64 netinst64" >&2; exit 1; }
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"

echo "=== 1. disco installato dal CD ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM \
    EXOS_QEMU=qemu-system-x86_64 EXOS_ISTANZA=pd EXOS_SUPPORTO=cd EXOS_HD="$IMG" \
    bash "$D/mkhd.sh" "${PD_MB:-2048}" > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita ($D/install.log)"; echo "=== $ok riusciti, $no no ==="; exit 1; }

mkdir -p "$D/srv"; cp -as "$RADICE/$REPO" "$D/srv/netinst_64" || exit 1
printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"; chmod +x "$D/http.sh"

# the PDF: two pages of one colour each, made by PIL
P=$(mktemp -d)
python3 - "$P/due.pdf" <<'PY'
import sys
from PIL import Image
a = Image.new("RGB", (595, 842), (200, 40, 40))
b = Image.new("RGB", (842, 595), (40, 80, 200))
a.save(sys.argv[1], save_all=True, append_images=[b], resolution=72)
PY
dd if="$IMG" of="$P/p1.img" bs=512 skip=2048 status=none
printf 'cd /boot\nwrite %s due.pdf\n' "$P/due.pdf" | /sbin/debugfs -w -f - "$P/p1.img" > /dev/null 2>&1
dd if="$P/p1.img" of="$IMG" bs=512 seek=2048 conv=notrunc status=none
rm -rf "$P"

echo "=== 2. netupdate -install:poppler, poi ExPdfViewer ==="
F=/tmp/exos/foto-pd; rm -rf "$F"; mkdir -p "$F"
{
    echo "root@2"; echo "root@6"; echo "keymap us@3"
    echo "echo tipo = HTTP > /boot/netupdate.cnf@2"
    echo "echo url = 10.0.2.100/netinst >> /boot/netupdate.cnf@2"
    echo "netupdate -install:poppler -yes@~${PD_PAUSA_RETE:-1500}"
    echo "netupdate -list:poppler@~120"
    echo "grep ExPdfViewer /exwin/lib/applicazioni.cfg@3"
    echo "grep pdf /exwin/lib/tipi.txt@3"
    echo "/exos/bin/pdfinfo /boot/due.pdf@~60"
    echo "/exos/bin/pdftoppm -png -singlefile -f 1 -l 1 -scale-to-x 60 -scale-to-y -1 /boot/due.pdf /boot/pagina@~60"
    echo "ls -l /boot/pagina.png@3"
    echo "sync@5"
    echo "exwin@14"
    echo "key:alt-f5@4"
    echo "foto:$F/fondo.ppm@2"
    echo "key:alt-f1@2"
    echo "/exos/bin/expdfviewer /boot/due.pdf &@1"
    echo "key:alt-f5@${PD_PAUSA_AVVIO:-40}"
    echo "foto:$F/prima.ppm@2"
    echo "key:end@20"
    echo "foto:$F/ultima.ppm@2"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "ls /tmp@3"
    echo "key:alt-f5@3"
    echo "key:ctrl-q@10"
    echo "key:alt-f1@2"
    echo "ls /tmp@3"
    echo "echo FINE-PD@2"
} > "$D/comandi.txt"
mapfile -t C < "$D/comandi.txt"
EXOS_QEMU=qemu-system-x86_64 EXOS_ISTANZA=pd EXOS_NO_FLOPPY=1 EXOS_RAM=1024M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="-cpu qemu64 -smp 2 $KVM -drive file=$IMG,format=raw,if=ide -nic user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
    timeout 5000 python3 tools/qemu_drive.py "${C[@]}" > "$D/qemu.log" 2>&1
S="$D/seriale.txt"
tr -d '\r' < /tmp/exos/serialpd.txt | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$S" 2>/dev/null
for p in fondo prima ultima; do [ -f "$F/$p.ppm" ] && python3 -c "from PIL import Image; Image.open('$F/$p.ppm').save('$D/foto/$p.png')" 2>/dev/null; done

echo "=== 3. i controlli ==="
sed -n '/> netupdate -install:poppler/,/> netupdate -list:poppler/p' "$S" > "$D/install.txt"
grep -aiq "errore\|non riesco\|fallit" "$D/install.txt" \
    && no "netupdate -install:poppler: $(grep -ai 'errore\|non riesco\|fallit' "$D/install.txt" | head -2 | tr '\n' ' ')" \
    || si "netupdate -install:poppler senza errori"
grep -aq "^  poppler *installato" "$S" && si "netupdate -list:poppler: installato" || no "poppler non risulta installato ($S)"
grep -aq "ExPdfViewer *|.*/exos/bin/expdfviewer" "$S" && si "applicazioni.cfg: la riga di ExPdfViewer" || no "nessuna riga ExPdfViewer in applicazioni.cfg"
grep -aq "^pdf .*| */exos/bin/expdfviewer" "$S" && si "tipi.txt: i .pdf si aprono con ExPdfViewer" || no "tipi.txt senza pdf"
grep -aq "^Pages: *2" "$S" && si "pdfinfo: 2 pagine" || no "pdfinfo non legge il PDF ($S)"
grep -aq "pagina.png" "$S" && ! grep -aq "pagina.png.*[Nn]on " "$S" && si "pdftoppm disegna la pagina" || no "pdftoppm non ha scritto pagina.png"
colore() {      # percent of the screen within 25 of the colour
    python3 -c "
from PIL import Image
i = Image.open('$1').convert('RGB'); r, g, b = $2
n = sum(1 for p in i.getdata() if abs(p[0]-r) < 25 and abs(p[1]-g) < 25 and abs(p[2]-b) < 25)
print(int(100 * n / (i.size[0] * i.size[1])))" 2>/dev/null || echo 0
}
if [ -f "$D/foto/prima.png" ] && [ -f "$D/foto/ultima.png" ]; then
    c=$(colore "$D/foto/prima.png" "(200, 40, 40)")
    [ "${c:-0}" -ge 15 ] && si "la prima pagina si vede: $c% dello schermo rosso" || no "la prima pagina non si vede: $c% rosso ($D/foto/prima.png)"
    c=$(colore "$D/foto/ultima.png" "(40, 80, 200)")
    [ "${c:-0}" -ge 15 ] && si "Fine porta all'ultima pagina: $c% blu" || no "l'ultima pagina non si vede: $c% blu ($D/foto/ultima.png)"
else
    no "mancano le foto"
fi
sed -n '/> ps$/,/> /p' "$S" | head -60 | grep -aq "expdfviewer" && si "ExPdfViewer in ps" || no "ExPdfViewer non c'e' in ps"
grep -aq "terminato.*expdfviewer.*codice 0" "$S" && si "Ctrl+Q: ExPdfViewer esce con codice 0" \
    || no "ExPdfViewer non esce con codice 0 ($(grep -a 'terminato.*expdfviewer' "$S" | head -1))"
# the PNGs of the pages were in /tmp while it ran, and are not after
n1=$(awk '/> ls \/tmp/{c++} c==1' "$S" | grep -ac "expdf-")
n2=$(awk '/> ls \/tmp/{c++} c==2' "$S" | grep -ac "expdf-")
[ "${n1:-0}" -ge 1 ] && [ "${n2:-0}" = 0 ] && si "le pagine in /tmp ($n1), tolte all'uscita" || no "/tmp: $n1 pagine durante, $n2 dopo"
grep -aq "FAULT\|KERNEL PANIC" "$S" && no "FAULT o PANIC ($S)" || si "nessun FAULT"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
