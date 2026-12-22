#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/filezilla-exos/prova.sh [32|64] - FileZilla 3.72.1 inside EX-OS (voce 189)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Run after tools/filezilla-exos/costruisci.sh. FileZilla's tree and every
# library its ELF files need go on an ext2 disk with the DejaVu fonts; the
# CD's libc. On the host tools/prove/ftpservitore.py serves a folder on a
# free port (the guest sees the host as 10.0.2.2). What is [OK]:
#   - filezilla --version prints 3.72.1;
#   - FileZilla's window in ExWin, started with -c 0/prova, the site of
#     sitemanager.xml (a URL with user@host would do, but qemu_drive.py cuts
#     its lines at the first @): the screen differs from the empty desktop;
#   - after Enter on "Insecure FTP connection" (plain FTP, the site says so),
#     the server saw the login, a listing (MLSD or LIST) answered 226;
#   - FileZilla still runs (ps), then Ctrl+Q ends it with code 0;
#   - no [FAULT], PANIC or CRITICAL of GLib.
# PAUSA_AVVIO=s: the wait for the window and the connection.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
if [ "$BIT" = 64 ]; then
    T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; CD="$PWD/dist/exos64.iso"
    export EXOS_QEMU=qemu-system-x86_64; CPU="-cpu qemu64"
else
    T=i386-exos; CROSS=$TC/$MACCHINA/exos-cross; CD="$PWD/dist/exos.iso"
    unset EXOS_QEMU; CPU=""
fi
L="$CROSS/$T/lib"
FZ="$TC/filezilla-exos$BIT/exos"
[ -x "$FZ/bin/filezilla" ] || { echo "manca $FZ/bin/filezilla: prima tools/filezilla-exos/costruisci.sh $BIT" >&2; exit 1; }
FONTI="$TC/qt5-exos$BIT/exos/qt5/lib/fonts"
[ -d "$FONTI" ] || { echo "mancano i caratteri DejaVu in $FONTI (tools/qt5-exos)" >&2; exit 1; }
D="$TC/$MACCHINA/prova-filezilla-$BIT"
S="$D/disco"
rm -rf "${D:?}"; mkdir -p "$S/casa/.config/filezilla" "$S/tmp/fc" "$S/lib" "$S/fonts" "$D/foto" "$D/ftp/cartella"

# --- FileZilla and the libraries -----------------------------------------------
mkdir -p "$S/fz"
cp -a "$FZ/bin" "$FZ/share" "$S/fz/"
"$CROSS/bin/$T-strip" "$S/fz/bin/filezilla"
python3 - "$CROSS/bin/$T-readelf" "$S/lib" "$S" -- "$L" <<'PY'
# every DT_NEEDED of every ELF on the disk, from the folders given to /disk/lib
import os, re, shutil, subprocess, sys
a = sys.argv[1:]; sep = a.index("--")
readelf, dest, radice = a[0], a[1], a[2]
cartelle = a[sep + 1:]
def elf(p):
    try:
        with open(p, "rb") as f: return f.read(4) == b"\x7fELF"
    except OSError: return False
da_fare = [os.path.join(r, n) for r, _, ns in os.walk(radice) for n in ns
           if not os.path.islink(os.path.join(r, n)) and elf(os.path.join(r, n))]
visti, mancano, copiate = set(), set(), 0
while da_fare:
    f = da_fare.pop()
    d = subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in ("libc.so", "ld-exos.so"):
            continue
        visti.add(n)
        p = next((os.path.join(c, n) for c in cartelle if os.path.exists(os.path.join(c, n))), "")
        if p:
            shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p); copiate += 1
        else:
            mancano.add(n)
print("  librerie copiate: %d" % copiate)
if mancano:
    print("  [NO] non trovate: %s" % " ".join(sorted(mancano))); sys.exit(1)
PY
[ $? = 0 ] || exit 1
cp "$FONTI"/*.ttf "$S/fonts/" 2>/dev/null
# GSettings: GTK's schemas, compiled (g_settings_new aborts without them)
mkdir -p "$S/share/glib-2.0/schemas"
cp "$TC/gtk3-exos$BIT/exos/share/glib-2.0/schemas"/*.xml "$S/share/glib-2.0/schemas/" 2>/dev/null
glib-compile-schemas "$S/share/glib-2.0/schemas" || { echo "  [NO] glib-compile-schemas"; exit 1; }
M="$TC/shared-mime-info-exos$BIT/exos/share/mime"
[ -f "$M/mime.cache" ] && { mkdir -p "$S/share/mime"; cp "$M"/* "$S/share/mime/" 2>/dev/null; }
mkdir -p "$S/share/icons"
for t in hicolor-icon-theme adwaita-icon-theme; do
    [ -d "$TC/$t-exos$BIT/exos/share/icons" ] && cp -a "$TC/$t-exos$BIT/exos/share/icons/." "$S/share/icons/"
done
# Adwaita's icons are SVG: librsvg's loader where it is built (64 bit)
PL=$TC/librsvg-exos$BIT/exos/lib/gdk-pixbuf-2.0/2.10.0
PIXBUF=""
if [ -f "$PL/loaders/libpixbufloader_svg.so" ]; then
    mkdir -p "$S/pixbuf"; cp "$PL/loaders/libpixbufloader_svg.so" "$S/pixbuf/"
    sed 's|/exos/lib/gdk-pixbuf-2.0/2.10.0/loaders/|/disk/pixbuf/|' "$PL/loaders.cache" > "$S/pixbuf/loaders.cache"
    PIXBUF=/disk/pixbuf/loaders.cache
    python3 - "$CROSS/bin/$T-readelf" "$S/lib" "$S/pixbuf" -- "$TC/librsvg-exos$BIT/exos/lib" "$L" <<'PY'
import os, re, shutil, subprocess, sys
a = sys.argv[1:]; sep = a.index("--")
readelf, dest, radice = a[0], a[1], a[2]
cartelle = a[sep + 1:]
da_fare = [os.path.join(radice, "libpixbufloader_svg.so")]
visti = set(os.listdir(dest))
while da_fare:
    d = subprocess.run([readelf, "-d", da_fare.pop()], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in ("libc.so", "ld-exos.so"): continue
        visti.add(n)
        p = next((os.path.join(c, n) for c in cartelle if os.path.exists(os.path.join(c, n))), "")
        if p: shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p)
PY
fi
cat > "$S/fonts.conf" <<'FINE'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
  <dir>/disk/fonts</dir>
  <cachedir>/disk/tmp/fc</cachedir>
  <alias><family>sans-serif</family><prefer><family>DejaVu Sans</family></prefer></alias>
  <alias><family>monospace</family><prefer><family>DejaVu Sans Mono</family></prefer></alias>
</fontconfig>
FINE
# no welcome dialog: it is the first start of this version
cat > "$S/casa/.config/filezilla/filezilla.xml" <<'FINE'
<?xml version="1.0" encoding="UTF-8"?>
<FileZilla3 version="3.72.1" platform="*nix">
	<Settings>
		<Setting name="Greeting version">3.72.1</Setting>
	</Settings>
</FileZilla3>
FINE

# --- the FTP server on the host ------------------------------------------------
echo "ciao da Linux" > "$D/ftp/leggimi.txt"
echo "dentro" > "$D/ftp/cartella/sotto.txt"
PORTA=$(python3 -c 'import socket; s=socket.socket(); s.bind(("",0)); print(s.getsockname()[1])')
cat > "$S/casa/.config/filezilla/sitemanager.xml" <<FINE
<?xml version="1.0" encoding="UTF-8"?>
<FileZilla3 version="3.72.1" platform="*nix">
	<Servers>
		<Server>
			<Host>10.0.2.2</Host>
			<Port>$PORTA</Port>
			<Protocol>6</Protocol>
			<Type>0</Type>
			<User>prova</User>
			<Pass encoding="base64">cHJvdmE=</Pass>
			<Logontype>1</Logontype>
			<PasvMode>MODE_PASSIVE</PasvMode>
			<EncodingType>Auto</EncodingType>
			<BypassProxy>0</BypassProxy>
			<Name>prova</Name>
		</Server>
	</Servers>
</FileZilla3>
FINE
python3 tools/prove/ftpservitore.py "$PORTA" "$D/ftp" "$D/ftp.log" &
SRV=$!
trap 'kill $SRV 2>/dev/null' EXIT

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 64 ))
IMG="$D/hd.img"; PART="$D/part.img"
/sbin/mke2fs -q -t ext2 -b 4096 -L fz -d "$S" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=1024M; [ "$BIT" = 64 ] && RAM=2048M
export EXOS_ISTANZA=fz-$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-$RAM}"
export EXOS_QEMU_EXTRA="$KVM $CPU -smp 2 -drive file=$IMG,format=raw,if=ide -nic user,model=e1000"
SER=/tmp/exos/serial$EXOS_ISTANZA.txt; rm -f "$SER"
F=/tmp/exos/foto-fz-$BIT; rm -rf "$F"; mkdir -p "$F"
{
    echo "mount hd0p1 /disk@5"
    echo "echo attendo la fine dei lavori di avvio@25"
    echo "export HOME=/disk/casa@1"
    echo "export TMPDIR=/disk/tmp@1"
    echo "export XDG_CACHE_HOME=/disk/tmp@1"
    echo "export LD_LIBRARY_PATH=/disk/lib@1"
    echo "export FONTCONFIG_FILE=/disk/fonts.conf@1"
    echo "export LANG=C.UTF-8@1"
    echo "export XDG_DATA_DIRS=/disk/share:/disk/fz/share@1"
    echo "export FZ_DATADIR=/disk/fz/share/filezilla@1"
    [ -n "$PIXBUF" ] && echo "export GDK_PIXBUF_MODULE_FILE=$PIXBUF@1"
    echo "ifconfig@3"
    echo "exwin@14"
    echo "key:alt-f5@4"
    echo "foto:$F/fondo.ppm@2"
    echo "key:alt-f1@2"
    echo "/disk/fz/bin/filezilla --version@~60"
    echo "echo VERSIONE-FINITA@1"
    echo "/disk/fz/bin/filezilla -c 0/prova &@1"
    echo "key:alt-f5@${PAUSA_AVVIO:-60}"
    # plain FTP: FileZilla asks first ("Insecure FTP connection"), OK has
    # the focus, as a person would answer
    echo "key:ret@30"
    echo "foto:$F/finestra.ppm@2"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "key:alt-f5@3"
    echo "key:ctrl-q@15"
    echo "foto:$F/dopo.ppm@2"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "echo FINE-FZ@2"
} > "$D/passi.txt"
mapfile -t A < "$D/passi.txt"
timeout "${ATTESA:-1200}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
diversi() {     # part of the screen that differs, per cent
    python3 - "$1" "$2" <<'PY'
import sys
def pixel(n):
    return open(n, 'rb').read().split(maxsplit=4)[4]
try:
    a, b = pixel(sys.argv[1]), pixel(sys.argv[2])
except (OSError, IndexError):
    print(0); sys.exit()
n = min(len(a), len(b)) // 3
print(sum(1 for i in range(0, n, 5) if a[3 * i:3 * i + 3] != b[3 * i:3 * i + 3]) * 5 * 100 // max(n, 1))
PY
}
grep -aq "FileZilla 3.72.1" "$D/seriale.txt" "$D/qemu.log" && si "filezilla --version: 3.72.1" \
    || no "filezilla --version non dice 3.72.1 ($(grep -a -A3 "filezilla --version" "$D/seriale.txt" | tail -3 | tr '\n' ' ' | cut -c1-200))"
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1; done
c=$(diversi "$F/fondo.ppm" "$F/finestra.ppm")
[ "${c:-0}" -ge 20 ] && si "la finestra di FileZilla: $c% dello schermo cambiato ($D/foto/finestra.png)" \
    || no "la finestra di FileZilla non si vede: ${c:-0}% cambiato ($D/foto/finestra.png)"
grep -aq "^C USER prova" "$D/ftp.log" && grep -aq "^R 230" "$D/ftp.log" && si "login sul server FTP dell'host" \
    || no "nessun login sul server ($D/ftp.log: $(head -c 300 "$D/ftp.log" | tr '\n' ' '))"
grep -aq "^C MLSD\|^C LIST" "$D/ftp.log" && grep -aq "^R 226 fatto (2)" "$D/ftp.log" && si "elenco della cartella del server (2 voci)" \
    || no "nessun elenco ($D/ftp.log)"
grep -aEq "^[0-9]+ +[0-9]+ .* /disk/fz/bin/filezilla" "$D/seriale.txt" \
    && si "FileZilla gira ancora dopo $((${PAUSA_AVVIO:-60} + 30)) s (ps)" || no "FileZilla non c'e' in ps"
grep -aq "terminato: /disk/fz/bin/filezilla.*(codice 0)" "$D/seriale.txt" && si "Ctrl+Q: FileZilla esce con codice 0" \
    || no "FileZilla non esce con codice 0 ($(grep -a "terminato: /disk/fz" "$D/seriale.txt" | tail -1))"
grep -aq "\[FAULT\]\|PANIC" "$SER" && no "[FAULT] o PANIC sulla seriale" || si "nessun FAULT"
c=$(grep -a "CRITICAL" "$SER" "$D/qemu.log" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' | head -1)
[ -z "$c" ] && si "nessun CRITICAL di GLib" || no "CRITICAL di GLib: ${c#*:}"
grep -a -i "filezilla\|gtk\|glib\|wx\|warning" "$D/seriale.txt" | grep -av "^/disk\|export" | head -20
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
