#!/bin/bash
# =============================================================================
# tools/alsa-exos/prova.sh - ALSA through EX-OS's mixer, heard in QEMU (D58)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/alsa-exos/prova.sh [64|32] [ac97|hda|sb16]
#     TRACCIA=N  the plugin's first N calls on the serial (EXOS_ALSA_TRACCIA)
#     SOLA=N     alsaprova plays tone N only (the checks of the others fail)
#
# Wants tools/alsa-exos/costruisci.sh BIT first. alsaprova (alsaprova.c)
# plays three tones through libasound - "default" S16 stereo 44100 blocking,
# "exos" U8 mono 22050, "default" FLOAT mono 48000 with poll() - on a disk
# with libasound, the plugin and alsa.conf under /disk (ALSA_CONFIG_DIR,
# ALSA_PLUGIN_DIR); QEMU writes the card's output to a WAV and Goertzel on
# 100 ms windows says which tone sounded when and for how long: a wrong
# rate is a wrong pitch, a lost write a hole.
# =============================================================================
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
cd "$(dirname "$0")/../.." || exit 1
BIT=64; [ "${1:-}" = 32 ] && BIT=32
SCHEDA=${2:-ac97}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="$EXOS_FUORI/cross_build"
case $SCHEDA in
    ac97) DEV="-device AC97,audiodev=snd0"; DRV=ac97.drv ;;
    hda)  DEV="-device intel-hda -device hda-output,audiodev=snd0"; DRV=hdaudio.drv ;;
    sb16) DEV="-device sb16,audiodev=snd0"; DRV=sb.drv; SONDA=14 ;;
    *)    echo "schede: ac97, hda, sb16" >&2; exit 2 ;;
esac
if [ $BIT = 64 ]; then
    T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"
    export EXOS_QEMU=qemu-system-x86_64; SORG="$EXOS_FUORI/build-64/drivers/$DRV"
else
    T=i386-exos; CROSS=$TC/$MACCHINA/exos-cross; CD="$PWD/dist/exos.iso"; CPU=""
    unset EXOS_QEMU; SORG="$EXOS_FUORI/build/drivers-cd/$DRV"
fi
A="$TC/alsa-exos$BIT/exos"
LC="$TC/costruzione-alsa/exos$BIT/libc"
for f in "$CD" "$SORG" "$A/lib/libasound.so.2" "$A/lib/alsa-lib/libasound_module_pcm_exos.so" "$LC/ld-exos.so"; do
    [ -e "$f" ] || { echo "manca $f (tools/alsa-exos/costruisci.sh $BIT?)" >&2; exit 1; }
done
D=/tmp/exos-prove/alsa-$BIT-$SCHEDA
S=$D/albero
rm -rf "$D"; mkdir -p "$S/lib" "$S/alsa-lib" /tmp/exos
cp "$SORG" "$S/$DRV"
cp "$LC/ld-exos.so" "$S/lib/"
cp "$(realpath "$A/lib/libasound.so.2")" "$S/lib/libasound.so.2"
cp "$A/lib/alsa-lib/libasound_module_pcm_exos.so" "$S/alsa-lib/"
cp -r "$A/share/alsa" "$S/alsa"
"$CROSS/bin/$T-gcc" -O2 -o "$S/alsaprova" tools/alsa-exos/alsaprova.c \
    -I"$A/include" -I"$LC/include" -L"$LC" -L"$A/lib" -Wl,-rpath-link,"$A/lib" \
    -Wl,--dynamic-linker=/disk/lib/ld-exos.so -lasound -lm > "$D/compila.log" 2>&1 \
    || { cat "$D/compila.log"; echo "  [NO] alsaprova.c non si compila"; exit 1; }
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L alsa -d "$S" "$IMG" 16M || exit 1
WAV=$D/uscita.wav
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=alsa$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none -audiodev wav,id=snd0,path=$WAV $DEV"
SER=/tmp/exos/serialalsa$BIT.txt; rm -f "$SER"
timeout 400 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "/dev/pci.drv &@4" \
    "/disk/$DRV &@${SONDA:-6}" "export LD_LIBRARY_PATH=/disk/lib@1" "export ALSA_CONFIG_DIR=/disk/alsa@1" \
    "export ALSA_PLUGIN_DIR=/disk/alsa-lib@1" "export EXOS_ALSA_TRACCIA=${TRACCIA:-0}@1" \
    "/disk/alsaprova ${SOLA:-}@25" "audio@2" \
    > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^AL \|ALSA lib\|FAULT\|PANIC\|undefined symbol" "$D/seriale.txt"
python3 - "$WAV" "$D/seriale.txt" <<'PY'
import math, re, struct, sys
dati = open(sys.argv[1], "rb").read()
ser = open(sys.argv[2], encoding="latin-1").read()
ok = no = 0
def esito(c, t):
    global ok, no
    print(("  [OK] " if c else "  [NO] ") + t)
    if c: ok += 1
    else: no += 1
esito(re.search(r"^AL FINE 0 MALE", ser, re.M) is not None, "alsaprova: ogni controllo dentro EX-OS (AL FINE 0 MALE)")
if dati[:4] != b"RIFF" or len(dati) < 44:
    esito(False, "l'uscita di QEMU e' un WAV"); print("=== %d riusciti, %d no ===" % (ok, no)); sys.exit(1)
ch, r = struct.unpack("<HI", dati[22:28]); sw = struct.unpack("<H", dati[34:36])[0] // 8
raw = dati[44:]; raw = raw[:len(raw) - len(raw) % (ch * sw)]
s = struct.unpack("<%dh" % (len(raw) // 2), raw) if sw == 2 else [(x - 128) * 256 for x in raw]
mono = [sum(s[i:i + ch]) / ch for i in range(0, len(s), ch)]
def potenza(x, hz):
    k = 2 * math.cos(2 * math.pi * hz / r); a = b = 0.0
    for v in x:
        a, b = v + k * a - b, a
    return (a * a + b * b - k * a * b) / (len(x) ** 2)
n = r // 10
riga = ""
for i in range(0, len(mono) - n, n):
    x = mono[i:i + n]
    c = [hz for hz in (440, 1000, 1700) if potenza(x, hz) > 1e5]
    riga += {(): ".", (440,): "a", (1000,): "b", (1700,): "c"}.get(tuple(c), "+")
print("finestre da 100 ms (b = 1000 Hz, a = 440 Hz, c = 1700 Hz, + = piu' toni):")
for i in range(0, len(riga), 100): print("  " + riga[i:i + 100])
def tratto(l):
    m = re.findall(l + "+", riga)
    return max((len(t) for t in m), default=0)
esito(22 <= tratto("b") <= 28, "default S16 stereo 44100: 1000 Hz per %.1f s (2.5)" % (tratto("b") / 10))
esito(17 <= tratto("a") <= 23, "exos U8 mono 22050: 440 Hz per %.1f s (2.0)" % (tratto("a") / 10))
esito(17 <= tratto("c") <= 23, "default FLOAT mono 48000 con poll: 1700 Hz per %.1f s (2.0)" % (tratto("c") / 10))
# a 100 ms window across a change may hold the end of one tone and the start
# of the next (hda: the gap is shorter): one "+" per change, never inside
esito(re.search(r"b{20,}[.+]*a{15,}[.+]*c{15,}", riga) is not None and riga.count("+") <= 2,
      "nell'ordine, uno alla volta")
esito("chiuso" in (re.findall(r"^  stato  .*", ser, re.M) or [""])[-1], "il driver chiuso alla fine (anelli lasciati)")
print("=== %d riusciti, %d no ===" % (ok, no))
sys.exit(1 if no else 0)
PY
rc=$?
grep -aq "FAULT\|PANIC" "$D/seriale.txt" && { echo "  [NO] FAULT o PANIC: $D/seriale.txt"; rc=1; }
[ $rc = 0 ] && echo "=== TUTTO A POSTO ($BIT bit, $SCHEDA) ===" || echo "=== QUALCOSA NON VA ($BIT bit, $SCHEDA): $D ==="
exit $rc
