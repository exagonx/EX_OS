#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/librerie-exos/prova-gimp.sh - the libraries under GIMP, inside QEMU
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/librerie-exos/prova-gimp.sh [32|64]      64 by default
#
# Run after the costruisci.sh of exiv2, gexiv2, json-c, libmypaint,
# libarchive, glib-networking, curl, libfyaml, libxmlb, appstream, lcms2,
# babl and GEGL. On an ext2 disk, with every .so they need: the programs
# exiv2, curl, appstreamcli, xb-tool, and prova-gimp (prova-gimp.c, built
# here) with GEGL's and babl's modules and the GIO module of TLS. In QEMU,
# from the CD, at the shell; each program writes into /disk/esito, read back
# with debugfs. What is [OK]:
#   - exiv2 writes Exif.Image.Copyright into a JPEG and reads it again;
#   - curl -V tells HTTP2, brotli, zstd and OpenSSL; curl copies a file:// ;
#   - appstreamcli validates its own metainfo; xb-tool compiles it into a
#     blob and finds its id with a query (libxmlb);
#   - the seven checks of prova-gimp.c (json-c, libarchive, gexiv2,
#     libmypaint, babl, GEGL with its modules, GIO's TLS over OpenSSL);
#   - no [FAULT] or PANIC on the serial line.
#
# ! THE LIBC OF TODAY, as in tools/glade-exos/prova.sh: the programs get
# "/disk/ldexos.so" in PT_INTERP (same length, rewritten in place),
# prova-gimp is linked with it. GPROVA_LIBC=dir takes another libc.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"
        export EXOS_QEMU=qemu-system-x86_64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross;   CD="$PWD/dist/exos.iso";   CPU="-cpu pentium3" ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
L="$CROSS/$T/lib"; I="$CROSS/$T/include"
LC="${GPROVA_LIBC:-$TC/costruzione-gegl/exos$BIT/libc}"
[ -f "$LC/ld-exos.so" ] || { echo "manca $LC/ld-exos.so (la libc di oggi di una costruzione meson)" >&2; exit 1; }
for n in exiv2 curl appstream libxmlb gegl babl glib-networking; do
    [ -d "$TC/$n-exos$BIT/exos" ] || { echo "manca $TC/$n-exos$BIT: prima tools/$n-exos/costruisci.sh $BIT" >&2; exit 1; }
done
FOTO=FreeBASIC-1.10.1-source-bootstrap/examples/fblogo.jpg
[ -f "$FOTO" ] || { echo "manca $FOTO" >&2; exit 1; }
D="$TC/$MACCHINA/prova-gimp-$BIT"
S="$D/disco"
rm -rf "${D:?}"; mkdir -p "$S/bin" "$S/lib" "$S/casa" "$S/tmp" "$S/dati" "$S/gegl" "$S/babl" "$S/gio"

# --- programs, modules, data ------------------------------------------------------
cp "$TC/exiv2-exos$BIT/exos/bin/exiv2" "$TC/curl-exos$BIT/exos/bin/curl" \
   "$TC/appstream-exos$BIT/exos/bin/appstreamcli" "$TC/libxmlb-exos$BIT/exos/bin/xb-tool" "$S/bin/"
cp "$TC"/gegl-exos$BIT/exos/lib/gegl-0.4/*.so "$TC"/gegl-exos$BIT/exos/lib/gegl-0.4/*.json "$S/gegl/"
cp "$TC"/babl-exos$BIT/exos/lib/babl-0.1/*.so "$S/babl/"
cp "$TC"/glib-networking-exos$BIT/exos/lib/gio/modules/*.so "$S/gio/"
cp "$TC/appstream-exos$BIT/exos/share/metainfo/org.freedesktop.appstream.cli.metainfo.xml" "$S/dati/metainfo.xml"
cp "$FOTO" "$S/dati/foto.jpg"
echo "copiato da curl in EX-OS" > "$S/dati/ciao.txt"
"$CROSS/bin/$T-gcc" -O2 -o "$S/bin/prova-gimp" tools/librerie-exos/prova-gimp.c \
    -I"$I" -I"$I/glib-2.0" -I"$I/gexiv2" -I"$I/babl-0.1" -I"$I/gegl-0.4" -I"$I/json-c" \
    -L"$LC" -L"$L" -Wl,-rpath-link,"$L" -Wl,--dynamic-linker=/disk/lib/ld-exos.so \
    -ljson-c -larchive -lgexiv2 -lmypaint -lgegl-0.4 -lbabl-0.1 -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lm \
    > "$D/compila.log" 2>&1 || { cat "$D/compila.log"; echo "  [NO] prova-gimp.c non si compila"; exit 1; }
for p in exiv2 curl appstreamcli xb-tool; do
    python3 - "$S/bin/$p" <<'PY' || exit 1
# PT_INTERP /lib/ld-exos.so -> /disk/ldexos.so, in place
import struct, sys
p = sys.argv[1]; b = bytearray(open(p, "rb").read())
vecchio, nuovo = b"/lib/ld-exos.so\0", b"/disk/ldexos.so\0"
cl = b[4]
if cl == 2:
    phoff, = struct.unpack_from("<Q", b, 32); phentsize, phnum = struct.unpack_from("<HH", b, 54)
else:
    phoff, = struct.unpack_from("<I", b, 28); phentsize, phnum = struct.unpack_from("<HH", b, 42)
for i in range(phnum):
    o = phoff + i * phentsize
    if struct.unpack_from("<I", b, o)[0] != 3:
        continue
    off = struct.unpack_from("<Q" if cl == 2 else "<I", b, o + (8 if cl == 2 else 4))[0]
    if b[off:off + len(vecchio)] != vecchio:
        sys.exit("  [NO] l'interprete di %s non e' /lib/ld-exos.so" % p)
    b[off:off + len(nuovo)] = nuovo
    open(p, "wb").write(b); sys.exit(0)
sys.exit("  [NO] %s senza PT_INTERP" % p)
PY
done
cp "$LC/ld-exos.so" "$S/ldexos.so"
cp "$LC/ld-exos.so" "$S/lib/"
python3 - "$CROSS/bin/$T-readelf" "$S/lib" "$L" "$S"/bin/* "$S"/gegl/*.so "$S"/babl/*.so "$S"/gio/*.so <<'PY'
# every DT_NEEDED, from the sysroot to /disk/lib
import os, re, shutil, subprocess, sys
readelf, dest, sysroot = sys.argv[1:4]
da_fare = sys.argv[4:]
visti, mancano = set(), set()
while da_fare:
    f = da_fare.pop()
    d = subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in ("libc.so", "ld-exos.so"):
            continue
        visti.add(n)
        p = os.path.join(sysroot, n)
        if os.path.exists(p):
            shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p)
        else:
            mancano.add(n)
print("  librerie: %d" % len(visti))
if mancano:
    print("  [NO] non trovate: %s" % " ".join(sorted(mancano))); sys.exit(1)
PY
[ $? = 0 ] || exit 1

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 32 ))
IMG="$D/hd.img"; PART="$D/part.img"
/sbin/mke2fs -q -t ext2 -b 4096 -L gimp -d "$S" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=gimp-$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serial$EXOS_ISTANZA.txt; rm -f "$SER"
E=/disk/esito
{
    echo "mount hd0p1 /disk@5"
    echo "echo attendo la fine dei lavori di avvio@25"
    echo "export HOME=/disk/casa@1"
    echo "export TMPDIR=/disk/tmp@1"
    echo "export LD_LIBRARY_PATH=/disk/lib@1"
    echo "export GEGL_PATH=/disk/gegl@1"
    echo "export BABL_PATH=/disk/babl@1"
    echo "export GIO_MODULE_DIR=/disk/gio@1"
    echo "export LANG=C.UTF-8@1"
    echo "mkdir $E@1"
    echo "cp /disk/dati/foto.jpg /disk/tmp/foto.jpg@2"
    echo "/disk/bin/exiv2 -M'set Exif.Image.Copyright ProvaEXOS' /disk/tmp/foto.jpg@5"
    echo "/disk/bin/exiv2 -K Exif.Image.Copyright -Pv /disk/tmp/foto.jpg > $E/exiv2.txt@5"
    echo "/disk/bin/curl -V > $E/curlv.txt@4"
    echo "/disk/bin/curl -s -o $E/curl.txt file:///disk/dati/ciao.txt@4"
    echo "/disk/bin/appstreamcli --version > $E/asver.txt@4"
    echo "/disk/bin/appstreamcli validate --no-net /disk/dati/metainfo.xml > $E/asval.txt@8"
    echo "echo codice \$? >> $E/asval.txt@1"
    echo "/disk/bin/xb-tool compile /disk/tmp/a.xmlb /disk/dati/metainfo.xml@5"
    echo "/disk/bin/xb-tool query /disk/tmp/a.xmlb component/id > $E/xb.txt@4"
    echo "/disk/bin/prova-gimp /disk/dati/foto.jpg /disk/tmp > $E/gimp.txt@${PAUSA_GIMP:-40}"
    echo "echo FINE-PROVA > $E/fine.txt@2"
    echo "sync@3"
} > "$D/passi.txt"
mapfile -t A < "$D/passi.txt"
timeout "${ATTESA:-600}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

dd if="$IMG" of="$PART" bs=1M skip=1 status=none
leggi() { /sbin/debugfs -R "cat /esito/$1" "$PART" 2>/dev/null; }
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
[ "$(leggi fine.txt)" = FINE-PROVA ] && si "la prova e' arrivata in fondo" || no "la prova non e' arrivata in fondo"
v=$(leggi exiv2.txt | tr -d '\n')
[ "$v" = ProvaEXOS ] && si "exiv2 scrive e rilegge Exif.Image.Copyright" || no "exiv2: «$v»"
c=$(leggi curlv.txt)
m=""; for f in HTTP2 brotli zstd OpenSSL; do echo "$c" | grep -q "$f" || m="$m $f"; done
[ -n "$c" ] && [ -z "$m" ] && si "curl -V: $(echo "$c" | head -1 | cut -c1-70)" || no "curl -V: manca$m «$(echo "$c" | head -1)»"
[ "$(leggi curl.txt)" = "copiato da curl in EX-OS" ] && si "curl copia un file://" || no "curl file:// non ha copiato"
v=$(leggi asver.txt | tr '\n' ' ')
echo "$v" | grep -q "1.2.3" && si "appstreamcli --version: $v" || no "appstreamcli --version: «$v»"
v=$(leggi asval.txt)
echo "$v" | grep -q "codice 0" && si "appstreamcli valida il suo metainfo" || no "appstreamcli validate: «$(echo "$v" | tr '\n' ' ' | cut -c1-200)»"
v=$(leggi xb.txt | tr -d '\n')
[ "$v" = "RESULT: <id>org.freedesktop.appstream.cli</id>" ] && si "xb-tool: compile e query (libxmlb)" || no "xb-tool query: «$v»"
g=$(leggi gimp.txt)
while read -r esito nome resto; do
    case $esito in
        OK) si "$nome: $resto" ;;
        NO) no "$nome: $resto" ;;
    esac
done <<< "$g"
c=$(echo "$g" | grep -m1 "^CADUTA"); [ -n "$c" ] && no "prova-gimp: $c"
[ "$(echo "$g" | grep -c '^\(OK\|NO\) ')" = 7 ] || no "prova-gimp: $(echo "$g" | grep -c '^\(OK\|NO\) ') controlli su 7 ($D/seriale.txt)"
f=$(grep -a -m1 "FAULT\|PANIC" "$D/seriale.txt")
[ -z "$f" ] && si "nessun FAULT o PANIC" || no "seriale: $f"
rm -f "$PART"
echo "esito: $ok OK, $no NO (seriale: $D/seriale.txt)"
[ $no = 0 ]
