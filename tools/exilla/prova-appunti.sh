#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/exilla/prova-appunti.sh - copy and paste into and out of Exilla
# (voce 135)
#
#     tools/exilla/prova-appunti.sh                 64 bit (dist/exos64.iso)
#     EXOS_ARCH=i386 tools/exilla/prova-appunti.sh  32 bit
#
# The user, 30/11/2026: "non si puo copiare un testo da exilla e incollarlo
# in un'altra app". tools/prove/appuntiprova puts INCOLLATO-DA-EXOS in the
# desktop's clipboard (wserver 0.021); Exilla opens a page with a text box
# that has the focus and dump()s what it holds on every change; ctrl-v,
# "-EX" typed, ctrl-a ctrl-c; appuntiprova must read INCOLLATO-DA-EXOS-EX
# back. Paste and copy, both ways, with the PC keys (Ctrl+A selects all).
# Results in cross_build/<macchina>/costruzione-prova[64]/appunti/.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
R="$PWD"
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
if [ "${EXOS_ARCH:-x86_64}" = x86_64 ]; then
    SUFF=64; CD="${CD:-$R/dist/exos64.iso}"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    XGCC="$EXOS_FUORI/cross_build/$MACCHINA/exos-cross64/bin/x86_64-exos-gcc"
    XCF="-m64 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -DEXOS_LIBC_PORTATI"
else
    SUFF="";  CD="${CD:-$R/dist/exos.iso}";   CPU=""; unset EXOS_QEMU
    XGCC="$EXOS_FUORI/cross_build/$MACCHINA/exos-cross/bin/i386-exos-gcc"
    XCF="-m32 -march=pentium-mmx -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 -DEXOS_LIBC_PORTATI"
fi
P="${EXILLA_DIST:-${EXOS_FUORI}/cross_build/exilla-obj/gecko$SUFF/dist/firefox}"
D="${EXOS_FUORI}/cross_build/$MACCHINA/costruzione-prova$SUFF"; OUT="$D/appunti"
G="$OUT/disco"; IMG="$OUT/hd.img"; PART="$OUT/part.img"
[ -x "$P/firefox" ] || { echo "manca $P/firefox: prima tools/exilla/gecko-costruisci.sh package" >&2; exit 1; }
rm -rf "$OUT"; mkdir -p "$G/font" "$G/p" "$G/c" "$OUT/lib" /tmp/exos
cp -a "$P" "$G/firefox"; cp exwin/font/*.ttf "$G/font/"
gcc $XCF -w -Ilib/include -c lib/libc.c -o "$OUT/lib/libc.o" && ar rcs "$OUT/lib/libc.a" "$OUT/lib/libc.o" &&
    "$XGCC" -O2 -static -Ilib/include -Idrivers/wserver -L"$OUT/lib" tools/prove/appuntiprova.c \
        -o "$G/appuntiprova" || exit 1
{
    echo 'pref("datareporting.policy.firstRunURL", "");'
    echo 'pref("browser.dom.window.dump.enabled", true);'
    echo 'pref("browser.shell.checkDefaultBrowser", false);'
    echo 'pref("browser.startup.homepage_override.mstone", "ignore");'
} > "$G/firefox/defaults/pref/appunti.js"
cat > "$G/appunti.html" <<'EOF'
<!DOCTYPE html><html><head><meta charset="utf-8"><title>Appunti</title></head>
<body style="background:#f0e0a0"><h1>APPUNTI</h1>
<input id="t" size="40" autofocus>
<script>
var t = document.getElementById("t");
t.addEventListener("input", function () { dump("CASELLA [" + t.value + "]\n"); });
window.addEventListener("load", function () { t.focus(); dump("CASELLA PRONTA\n"); });
</script></body></html>
EOF
MB=$(( $(du -sm "$G" | cut -f1) * 13 / 10 + 256 ))
fakeroot /sbin/mke2fs -q -t ext2 -b 4096 -L appunti -d "$G" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"; rm -rf "$G"; sync "$IMG"

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=appex$SUFF EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-2048M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -smp 2 -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialappex$SUFF.txt; rm -f "$SER"
A=("mount hd0p1 /disk@5" "echo attendo la fine dei lavori di avvio@30")
for v in HOME=/disk/c LANG=it_IT.UTF-8 EXILLA_FONTS=/disk/font; do A+=("export $v@1"); done
A+=("exwin@14" "key:alt-f1@2" "/disk/appuntiprova scrivi INCOLLATO-DA-EXOS@3"
    "/disk/firefox/firefox -no-remote -profile /disk/p file:///disk/appunti.html &@${ATTESA:-300}"
    "key:alt-f5@3" "key:ctrl-v@3" "key:minus,shift-e,shift-x@2" "foto:$OUT/casella.ppm@1"
    "key:ctrl-a@1" "key:ctrl-c@3"
    "key:alt-f1@2" "/disk/appuntiprova mostra@3" "echo FINE-APPUNTI@2")
timeout 1500 python3 tools/qemu_drive.py "${A[@]}" > "$OUT/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$OUT/seriale.txt"
python3 tools/ppm2png.py "$OUT/casella.ppm" "$OUT/casella.png" > /dev/null 2>&1 && rm -f "$OUT/casella.ppm"
rm -f "$IMG"

echo "=== copia e incolla con Exilla ($([ -n "$SUFF" ] && echo 64 || echo 32) bit) ==="
grep -a "^CASELLA\|^APPU" "$OUT/seriale.txt" | sed 's/^/        /'
E=0
grep -aq "^CASELLA PRONTA" "$OUT/seriale.txt" && echo "  [OK]  la pagina e' pronta" || { echo "  [NO]  la pagina non si e' caricata"; E=1; }
grep -aq "^CASELLA \[INCOLLATO-DA-EXOS" "$OUT/seriale.txt" && echo "  [OK]  incollato dal sistema in Exilla" || { echo "  [NO]  Ctrl+V in Exilla non ha portato il testo del sistema"; E=1; }
grep -aq "^APPU TESTO INCOLLATO-DA-EXOS-EX$" "$OUT/seriale.txt" && echo "  [OK]  copiato da Exilla al sistema" || { echo "  [NO]  Ctrl+A Ctrl+C in Exilla non e' arrivato agli appunti del sistema"; E=1; }
grep -aq "\[FAULT\]" "$OUT/seriale.txt" && { echo "  [NO]  un [FAULT] sulla seriale"; E=1; }
echo "  foto: $OUT/casella.png"
[ $E = 0 ] && echo "=== TUTTO A POSTO ===" || echo "=== QUALCOSA NON VA ==="
exit $E
