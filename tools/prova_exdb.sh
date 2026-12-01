#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_exdb.sh - exdb.so, the grid's sources (voce 141, step 3)
#
#     tools/prova_exdb.sh [32|64]
#
# MariaDB 11.8 on an ext2 disk next to the CD, as tools/prova_mariadb.sh
# (bootstrap, then mariadbd on 127.0.0.1:3306); libmariadb.so.3 in /a/lib,
# where exdb.so finds it with LD_LIBRARY_PATH. Then the desktop and
# finestreprova -d: a profile readable by others refused, chmod 600 and
# connected, a table made with ex_db_exec, bound to a grid (types, values,
# NULL), a change + a new row + a deleted row saved, someone else's change
# meanwhile refused with nothing written, a SELECT without key read only, a
# CSV file read, written, and not overwritten when changed by another.
# Judgments are the program's "EXDB ok|NO" lines. Photo in the directory.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/exdb-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
IMG="$D/hd.img"
SBIN=/usr/sbin
if [ $BIT = 64 ]; then
    ISO=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64; EXTRA="-cpu qemu64"
else
    ISO=dist/exos.iso; unset EXOS_QEMU; EXTRA=""
fi
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_RAM=1024M
E=${EXOS_FUORI}/cross_build/mariadb-exos$BIT/exos
M=$E/mariadb
C=${EXOS_FUORI}/cross_build/mariadb-connector-c-exos$BIT/exos/lib/libmariadb.so.3
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
[ -x "$M/bin/mariadbd" ] || { echo "manca $M: tools/mariadb-exos/costruisci.sh" >&2; exit 1; }
[ -f "$C" ] || { echo "manca $C: tools/mariadb-connector-c-exos/costruisci.sh $BIT" >&2; exit 1; }
T="$D/albero"
mkdir -p "$T/bin" "$T/share" "$T/dati" "$T/tmp" "$T/lib" "$T/casa"
cp "$M/bin/mariadbd" "$E/bin/mariadb-admin" "$T/bin/"
cp -r "$M/share/charsets" "$M/share/english" "$T/share/"
cp "$M/share/bootstrap.sql" "$T/bootstrap.sql"
cp -L "$C" "$T/lib/"
# what the programs and libmariadb need, following DT_NEEDED
nomi=$(for f in "$T"/bin/* "$T"/lib/*; do readelf -d "$f" 2>/dev/null; done | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
while [ -n "$nomi" ]; do
    nuovi=""
    for l in $nomi; do
        [ "$l" = ld-exos.so ] && continue
        [ -f "$T/lib/$l" ] && continue
        f=$(ls ${EXOS_FUORI}/cross_build/*-exos$BIT/exos/lib/"$l" 2>/dev/null | head -1)
        [ -n "$f" ] || { echo "  manca $l (a $BIT bit)"; exit 1; }
        cp -L "$f" "$T/lib/"
        nuovi="$nuovi $(readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
    done
    nomi=$nuovi
done
: > "$T/vuoto"
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days 30 \
    -subj /CN=exos-prova -keyout "$T/key.pem" -out "$T/cert.pem" > /dev/null 2>&1 || exit 1
OPZ="--no-defaults --basedir=/a --datadir=/a/dati --lc-messages-dir=/a/share --character-sets-dir=/a/share/charsets --tmpdir=/a/tmp --user=root --innodb-buffer-pool-size=32M --innodb-buffer-pool-size-max=64M"
fakeroot sh -c "chown -R 0:0 '$T'; chmod 755 '$T'/bin/*;
    $SBIN/mke2fs -q -F -t ext2 -b 1024 -m 0 -L exdb -d '$T' '$D/p1.img' 393216" \
    > "$D/mke2fs.log" 2>&1 || { cat "$D/mke2fs.log"; exit 1; }
qemu-img create -f raw "$IMG" 400M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=786432, type=83\n' | $SBIN/sfdisk "$IMG" > /dev/null 2>&1
dd if="$D/p1.img" of="$IMG" bs=512 seek=2048 conv=notrunc status=none
export EXOS_QEMU_EXTRA="$KVM $EXTRA -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialexdb$BIT.txt; rm -f "$SER"
EXOS_ISTANZA=exdb$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" \
    timeout 2400 python3 tools/qemu_drive.py \
    "mount hd0p1 /a@5" "cd /a@2" "export LD_LIBRARY_PATH=/a/lib@2" \
    "/a/bin/mariadbd $OPZ --bootstrap --log-warnings=0 < /a/bootstrap.sql@~900" \
    "echo BOOTSTRAP-FINITO@2" \
    "/a/bin/mariadbd $OPZ --bind-address=127.0.0.1 --port=3306 --skip-name-resolve --ssl-cert=/a/cert.pem --ssl-key=/a/key.pem &@60" \
    "exwin@15" "key:alt-f1@2" \
    "export LD_LIBRARY_PATH=/a/lib@1" "export HOME=/a/casa@1" \
    "/exwin/bin/finestreprova -d 150 127.0.0.1 &@1" "key:alt-f5@60" "foto:$D/griglie.ppm@2" \
    "key:alt-f1@100" \
    "/a/bin/mariadb-admin --no-defaults -h 127.0.0.1 -u root shutdown@~120" \
    "cd /@2" "umount /a@10" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
echo "=== exdb ($BIT bit) ==="
grep -a "\[PID [0-9]*\] EXDB" "$D/seriale.txt" | sed 's/^.*\] EXDB //' | awk '!v[$0]++' | sed 's/^/  /'
python3 -c "
from PIL import Image
Image.open('$D/griglie.ppm').save('$D/griglie.png')" 2>/dev/null && echo "  (foto: $D/griglie.png)"
if grep -aq "\] EXDB fine 0 NO" "$D/seriale.txt" && ! grep -aq "\] EXDB NO" "$D/seriale.txt"; then
    echo "=== TUTTO A POSTO ==="; exit 0
fi
grep -aq "\] EXDB fine" "$D/seriale.txt" || echo "  (il programma non e' arrivato in fondo: $D/qemu.log)"
echo "=== QUALCOSA NON VA ($D) ==="
exit 1
