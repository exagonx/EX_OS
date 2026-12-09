#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_mixer.sh [32|64] [ac97|hda|sb16] - two programs play at once
# (D20b, 9 December 2026)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The driver of the build tree (not the CD's) from a test disk, and `audio`
# playing two WAVs that overlap: a.wav 440 Hz, 22050 Hz mono 8 bit, 12 s;
# b.wav 1000 Hz, 44100 Hz stereo 16 bit, 2.5 s, started 1.5 s later. QEMU's
# wav audiodev writes what the card played; Goertzel on 100 ms windows: the
# 440 alone, then both together for at least 1.5 s (b converted to the card's
# format, which a.wav chose), then the 440 alone again; never the 1000 alone
# (before the mixer b.wav got "occupata"). Second round, three at once:
# a.wav, tools/prove/mixmorto (1700 Hz, 11025 Hz stereo 8 bit, dies after
# 6 s without AUDIO_MSG_CHIUDI) and b.wav; when a.wav is over `audio` must
# say "chiuso" - the dead program dropped, the card stopped.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
SCHEDA=${2:-ac97}
D=/tmp/exos-prove/mixer-$BIT-$SCHEDA
rm -rf "$D"; mkdir -p "$D/albero" /tmp/exos
case $SCHEDA in
    ac97) DEV="-device AC97,audiodev=snd0"; DRV=ac97.drv ;;
    hda)  DEV="-device intel-hda -device hda-output,audiodev=snd0"; DRV=hdaudio.drv ;;
    sb16) DEV="-device sb16,audiodev=snd0"; DRV=sb.drv; SONDA=14 ;;   # the ISA probe is slow
    *)    echo "schede: ac97, hda, sb16" >&2; exit 2 ;;
esac
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    SORG="$EXOS_FUORI/build-64/drivers/$DRV"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    SORG="$EXOS_FUORI/build/drivers-cd/$DRV"
fi
[ -f "$CD" ] && [ -f "$SORG" ] || { echo "manca $CD o $SORG" >&2; exit 1; }
cp "$SORG" "$D/albero/$DRV"
python3 - "$D/albero" <<'PY'
import math, struct, sys, wave
d = sys.argv[1]
def scrivi(nome, hz, rate, canali, bit, secondi):
    w = wave.open(d + "/" + nome, "wb")
    w.setnchannels(canali); w.setsampwidth(bit // 8); w.setframerate(rate)
    b = bytearray()
    for i in range(int(rate * secondi)):
        v = math.sin(2 * math.pi * hz * i / rate) * 0.45
        for _ in range(canali):
            b += bytes([int(128 + v * 127)]) if bit == 8 else struct.pack("<h", int(v * 32767))
    w.writeframes(bytes(b)); w.close()
scrivi("a.wav", 440, 22050, 1, 8, 12.0)
scrivi("b.wav", 1000, 44100, 2, 16, 2.5)
PY
if [ $BIT = 64 ]; then
    GCC="$EXOS_FUORI/cross_build/$(hostname | tr 'A-Z' 'a-z')/exos-cross64/bin/x86_64-exos-gcc"
    CF="-m64 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -ffunction-sections -fdata-sections"
else
    GCC="$EXOS_FUORI/cross_build/$(hostname | tr 'A-Z' 'a-z')/exos-cross/bin/i386-exos-gcc"
    CF="-m32 -march=pentium-mmx -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 -ffunction-sections -fdata-sections"
fi
mkdir -p "$D/lib"
gcc $CF -w -Ilib/include -c lib/libc.c -o "$D/lib/libc.o" && ar rcs "$D/lib/libc.a" "$D/lib/libc.o" || exit 1
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/mixmorto.c -o "$D/albero/mixmorto" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L mix -d "$D/albero" "$IMG" 8M || exit 1
WAV=$D/uscita.wav
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=mix$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none -audiodev wav,id=snd0,path=$WAV $DEV"
SER=/tmp/exos/serialmix$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "/dev/pci.drv &@4" \
    "/disk/$DRV &@${SONDA:-6}" "audio /disk/a.wav &@1.5" "audio /disk/b.wav@12" \
    "audio /disk/a.wav &@1.5" "/disk/mixmorto 6 &@1" "audio /disk/b.wav@12" "audio@2" \
    > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "$DRV\|^audio\|mixmorto\|stato  \|occupat\|FAULT\|PANIC" "$D/seriale.txt" | head -20
STATO=$(grep -a "^  stato  " "$D/seriale.txt" | tail -1)
STATO="$STATO" python3 - "$WAV" <<'PY'
import math, struct, sys, wave
# QEMU is stopped before it writes the sizes: the header read by hand
dati = open(sys.argv[1], "rb").read()
if dati[:4] != b"RIFF" or len(dati) < 44: sys.exit("  [NO] l'uscita di QEMU non e' un WAV")
ch, r = struct.unpack("<HI", dati[22:28]); sw = struct.unpack("<H", dati[34:36])[0] // 8
raw = dati[44:]; raw = raw[:len(raw) - len(raw) % (ch * sw)]
if sw == 2:
    s = struct.unpack("<%dh" % (len(raw) // 2), raw)
else:
    s = [(x - 128) * 256 for x in raw]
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
    m = sum(b for b, hz in ((1, 440), (2, 1000), (4, 1700)) if potenza(x, hz) > 1e5)
    riga += ".a?bxc?X"[m] if m in (0, 1, 3, 5, 7) else str(m)
print("finestre da 100 ms (a = 440 Hz, b = a+1000, c = a+1700, X = a+1000+1700):")
for i in range(0, len(riga), 100): print("  " + riga[i:i + 100])
import re, os
ok = 0; no = 0
def esito(c, t):
    global ok, no
    print(("  [OK] " if c else "  [NO] ") + t)
    if c: ok += 1
    else: no += 1
p = re.sub(r"\.+$", "", re.sub(r"^\.+", "", riga))
# QEMU writes only while the card runs: the rounds come one after the other
esito(len(p) > 150 and not re.search(r"[246.]", p), "a.wav mai zittito mentre suonano gli altri")
g = re.search(r"a{10,}(b+)a{10,}", riga)
esito(g is not None and 15 <= len(g.group(1)) <= 30,
      "primo giro: a.wav e b.wav insieme per %.1f s (b.wav dura 2.5 s)" % (len(g.group(1)) / 10 if g else 0))
t = re.findall(r"X+", riga)
esito(t and max(len(x) for x in t) >= 5, "secondo giro: tre programmi insieme per %.1f s" % (max(len(x) for x in t) / 10 if t else 0))
st = os.environ.get("STATO", "")
esito("chiuso" in st, "dopo la fine, con mixmorto morto senza chiudere: «%s»" % st.strip())
print("=== %d riusciti, %d no ===" % (ok, no))
sys.exit(1 if no else 0)
PY
rc=$?
grep -aq "FAULT\|PANIC" "$D/seriale.txt" && { echo "  [NO] FAULT o PANIC: $D/seriale.txt"; rc=1; }
[ $rc = 0 ] && echo "=== TUTTO A POSTO ($BIT bit, $SCHEDA) ===" || echo "=== QUALCOSA NON VA ($BIT bit, $SCHEDA): $D ==="
exit $rc
