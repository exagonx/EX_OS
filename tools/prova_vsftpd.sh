#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_vsftpd.sh [32|64] [dir] — the FTP server on an installed EX-OS
# (voce 189)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#   1. a disk installed from the CD by tools/mkhd.sh (root / root, mario /
#      mario), kept in [dir] for the next run (hd-pulito.img; delete it to
#      start again); at 64 bit mkhd.sh is run on dist/exos64.iso
#   2. the [vsftpd] group (cross_build/vsftpd-exos<bit>/exos, made by
#      tools/vsftpd-exos/costruisci.sh) written into /exos from Linux with
#      debugfs, as `netupdate -install:vsftpd` would, with the libraries it
#      names that the system lacks (libssl, libcrypto) in /exos/lib
#   3. EX-OS with an e1000 on QEMU's user network, hostfwd
#      127.0.0.1:2121 (64: 2122) -> 21 and ten passive ports one to one:
#      as root `vsftpd-svc -install`, the passive range cut to those ten,
#      a file in mario's home; from Linux tools/prove/ftpprova.py (plain FTP
#      and FTPS); inside EX-OS the system's own ftp client against
#      127.0.0.1, the log, `vsftpd-svc -ferma`, reboot
#   4. after the reboot: the server is up before the login (the block in
#      /boot/avvio.sh), `vsftpd-svc -stato`, poweroff
#
# Wants: dist/exos.iso or dist/exos64.iso, debugfs, fakeroot, python3.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT="${1:-32}"
D="${2:-/tmp/exos-prove/vsftpd-$BIT}"
mkdir -p "$D"
IMG="$D/hd.img"
OFF="$IMG?offset=1048576"
SBIN=/usr/sbin
N=${EXOS_FUORI}/cross_build/vsftpd-exos$BIT/exos
# ports of its own for each bit: 32 and 64 can run together
if [ "$BIT" = 64 ]; then PORTA=2122; P0=40010; else PORTA=2121; P0=40000; fi
P1=$((P0 + 9))
case $BIT in
    32) ISO=dist/exos.iso;   READELF=readelf; export EXOS_RAM=512M ;;
    64) ISO=dist/exos64.iso; READELF=readelf; export EXOS_RAM=1024M EXOS_QEMU=qemu-system-x86_64 ;;
    *)  echo "uso: $0 [32|64] [dir]" >&2; exit 2 ;;
esac
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
[ -x "$N/bin/vsftpd" ] || { echo "manca $N: tools/vsftpd-exos/costruisci.sh $BIT" >&2; exit 1; }
export EXOS_ISTANZA=ftp$BIT

# --- 1. the installed disk ---------------------------------------------------
if [ ! -f "$D/hd-pulito.img" ]; then
    echo "=== 1. disco installato da $ISO, qualche minuto ==="
    # the disk from EXOS_HD; the CD and the log changed here (mkhd.sh knows
    # only dist/exos.iso)
    sed -e "s|/tmp/exos-mkhd.log|$D/mkhd.log|g" -e "s|dist/exos.iso|$ISO|g" tools/mkhd.sh > "$D/mkhd.sh"
    grep -q "$ISO" "$D/mkhd.sh" || { echo "mkhd.sh e' cambiato: non riesco a dargli $ISO"; exit 1; }
    EXOS_HD="$IMG" EXOS_SUPPORTO=cd bash "$D/mkhd.sh" 1024 > "$D/1-disco.log" 2>&1 || {
        echo "NON RIUSCITO: il disco non si e' installato (vedi $D/1-disco.log)"; exit 1; }
    cp "$IMG" "$D/hd-pulito.img"
else
    echo "=== 1. disco gia' pronto: torno alla copia appena installata ==="
    cp "$D/hd-pulito.img" "$IMG"
fi

# --- 2. the group in /exos ---------------------------------------------------
T="$D/albero"
rm -rf "$T"; mkdir -p "$T/lib"
cp -rp "$N/bin" "$N/vsftpd" "$T/"
nomi=$(for f in "$T"/bin/*; do $READELF -d "$f" 2>/dev/null; done | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort -u)
for l in $nomi; do
    [ "$l" = ld-exos.so ] && continue
    $SBIN/debugfs -R "stat /exos/lib/$l" "$OFF" 2>/dev/null | grep -q "Size: [1-9]" && continue
    $SBIN/debugfs -R "stat /lib/$l" "$OFF" 2>/dev/null | grep -q "Size: [1-9]" && continue
    f=$(ls ${EXOS_FUORI}/cross_build/*-exos$BIT/exos/lib/"$l" 2>/dev/null | head -1)
    [ -n "$f" ] || { echo "manca $l (a $BIT bit)"; exit 1; }
    cp -L "$f" "$T/lib/"
done
rmdir "$T/lib" 2>/dev/null
{
    echo "mkdir /exos"
    (cd "$T" && find . -mindepth 1 -type d | sed 's|^\./||' | sort) | while read -r d; do echo "mkdir /exos/$d"; done
    (cd "$T" && find . -type f | sed 's|^\./||' | sort) | while read -r f; do
        echo "cd /exos/$(dirname "$f")"
        echo "write $T/$f $(basename "$f")"
        case $f in bin/*) echo "sif /exos/$f mode 0100755" ;; esac
    done
} > "$D/debugfs.cmd"
fakeroot sh -c "chown -R 0:0 '$T'; $SBIN/debugfs -w -f '$D/debugfs.cmd' '$OFF'" > "$D/debugfs.log" 2>&1
$SBIN/debugfs -R "stat /exos/bin/vsftpd" "$OFF" 2>/dev/null | grep -q "Size: [1-9]" || {
    echo "NON RIUSCITO: vsftpd non e' sul disco (vedi $D/debugfs.log)"; exit 1; }

FWD="hostfwd=tcp:127.0.0.1:$PORTA-:21"
for p in $(seq $P0 $P1); do FWD="$FWD,hostfwd=tcp:127.0.0.1:$p-:$p"; done
export EXOS_NO_FLOPPY=1
export EXOS_MARCA="utente:"
export EXOS_QEMU_EXTRA="-drive file=$IMG,format=raw,if=ide -nic user,model=e1000,$FWD"
SVC=/exos/bin/vsftpd-svc

# --- 3. -install, from Linux, from inside, reboot ----------------------------
echo "=== 3. vsftpd-svc -install, prove dall'host e da dentro, reboot ==="
# ! NOT BEFORE THE SECOND "pronto": -install starts the server with the whole
# passive range, and only ten of its ports are forwarded; the narrow range
# counts from -ferma and -avvia on
SER="/tmp/exos/serial$EXOS_ISTANZA.txt"; rm -f "$SER"
( for i in $(seq 900); do
      [ "$(grep -ac 'vsftpd-svc: vsftpd pronto' "$SER" 2>/dev/null)" -ge 2 ] 2>/dev/null && break
      sleep 1
  done
  exec python3 tools/prove/ftpprova.py $PORTA mario mario 60 ) > "$D/host.txt" 2>&1 &
HOSTJOB=$!
timeout 1800 python3 tools/qemu_drive.py \
    "root@2" "root@5" "keymap us@3" \
    "$SVC -install@~120" \
    "echo pasv_min_port=$P0 >> /etc/vsftpd.conf@3" \
    "echo pasv_max_port=$P1 >> /etc/vsftpd.conf@3" \
    "echo scritto da EX-OS > /home/mario/da_exos.txt@3" \
    "chown mario /home/mario/da_exos.txt@3" \
    "$SVC -ferma@~20" "$SVC -avvia@~30" \
    "$SVC -stato@~240" \
    "ls -l /home/mario@5" \
    "/bin/ftp 127.0.0.1 -u mario -w mario ls@~30" \
    "/bin/ftp 127.0.0.1 -u mario -w sbagliata ls@~30" \
    "cat /var/log/vsftpd.log@5" \
    "sleep 20@~40" \
    "$SVC -ferma@~20" \
    "reboot@60" > "$D/3-install.log" 2>&1
cp "/tmp/exos/serial$EXOS_ISTANZA.txt" "$D/3-seriale.txt" 2>/dev/null
wait $HOSTJOB

# --- 4. the machine again ----------------------------------------------------
echo "=== 4. riavvio: il server prima del login ==="
timeout 900 python3 tools/qemu_drive.py \
    "root@2" "root@5" "keymap us@3" \
    "$SVC -stato@~30" \
    "poweroff@60" > "$D/4-riavvio.log" 2>&1
cp "/tmp/exos/serial$EXOS_ISTANZA.txt" "$D/4-seriale.txt" 2>/dev/null

# --- the verdict -------------------------------------------------------------
$SBIN/debugfs -R "cat /boot/avvio.sh" "$OFF" > "$D/avvio.sh" 2>/dev/null
$SBIN/debugfs -R "cat /etc/vsftpd.conf" "$OFF" > "$D/vsftpd.conf" 2>/dev/null
$SBIN/debugfs -R "cat /home/mario/dal_host.txt" "$OFF" 2>/dev/null | head -c 64 > "$D/dal_host.txt"
esito=0
controlla() {   # $1 what, $2 command that must succeed
    if eval "$2" > /dev/null 2>&1; then echo "  [OK] $1"; else echo "  [NO] $1"; esito=1; fi
}
S3="$D/3-seriale.txt"; S4="$D/4-seriale.txt"
controlla "-install: il certificato TLS"           "grep -aq 'certificato TLS in /etc/vsftpd/vsftpd.pem' '$S3'"
controlla "-install: il server pronto"             "grep -aq 'vsftpd pronto sulla porta 21' '$S3'"
controlla "/boot/utenti: ftp"                      "$SBIN/debugfs -R 'cat /boot/utenti' '$OFF' 2>/dev/null | grep -q '^ftp:'"
controlla "il blocco in /boot/avvio.sh"            "grep -q 'vsftpd-svc -avvia' '$D/avvio.sh'"
controlla "/etc/vsftpd.conf con FTPS"              "grep -q '^ssl_enable=YES' '$D/vsftpd.conf'"
grep -a "^FT " "$D/host.txt" | sed 's/^FT /  dall host: /'
controlla "dall'host: tutte le prove"              "grep -q '^FT FINE 0' '$D/host.txt'"
controlla "il file caricato dall'host e' sul disco" "grep -q 'dal host' '$D/dal_host.txt'"
controlla "il client ftp di EX-OS: l'elenco"       "grep -aq 'da_exos.txt' '$S3' && grep -aq '226' '$S3'"
controlla "il client ftp di EX-OS: password sbagliata" "grep -aq '530' '$S3'"
controlla "-ferma"                                 "grep -aq 'vsftpd fermato' '$S3'"
p=$(grep -an "vsftpd pronto sulla porta" "$S4" | head -1 | cut -d: -f1)
l=$(grep -an "EX-OS - accesso" "$S4" | head -1 | cut -d: -f1)
controlla "al riavvio, pronto prima del login"     "[ -n '$p' ] && [ -n '$l' ] && [ '$p' -lt '$l' ]"
controlla "-stato dopo il riavvio"                 "grep -aq 'vsftpd gira (pid [0-9]*), risponde' '$S4'"
if grep -aq "KERNEL PANIC\|terminato per fault\|FAULT" "$S3" "$S4"; then
    grep -a "KERNEL PANIC\|terminato per fault\|FAULT" "$S3" "$S4" | head -3 | sed 's/^/  /'; esito=1
fi
[ $esito = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "  i registri: $D (3-seriale.txt, 4-seriale.txt, host.txt)"
exit $esito
