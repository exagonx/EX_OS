#!/bin/bash
# tools/x86emu-prendi.sh VERSION [SHA256] - takes x86emu from an xorg-server
# release into drivers/x86emu (voce 184 step D). The archive is checked
# against its signature (gpg, the key fetched from keys.openpgp.org into a
# temporary keyring) and, when given, against SHA256; then the files listed
# in drivers/x86emu/LEGGIMI are copied over the old ones. LEGGIMI's version
# and sum are left for you to write.
#     bash tools/x86emu-prendi.sh 26.1.0
set -e
cd "$(dirname "$0")/.."
V="${1:?uso: x86emu-prendi.sh VERSIONE [SHA256]}"
D="${EXOS_FUORI:-$HOME/ex_os}/sorgenti-terzi/x86emu"
A="xorg-server-$V.tar.xz"
U="https://www.x.org/releases/individual/xserver"
mkdir -p "$D"
[ -f "$D/$A" ] || curl -sSfL -o "$D/$A" "$U/$A"
curl -sSfL -o "$D/$A.sig" "$U/$A.sig"
if [ -n "${2:-}" ]; then
    echo "$2  $D/$A" | sha256sum -c -
fi
G=$(mktemp -d); trap 'rm -rf "$G"' EXIT
K=$(GNUPGHOME=$G gpg --verify "$D/$A.sig" "$D/$A" 2>&1 | grep -o '[0-9A-F]\{40\}' | head -1)
GNUPGHOME=$G gpg -q --keyserver hkps://keys.openpgp.org --recv-keys "$K"
GNUPGHOME=$G gpg --verify "$D/$A.sig" "$D/$A"
sha256sum "$D/$A"
tar xJf "$D/$A" -C "$D" "xorg-server-$V/hw/xfree86/x86emu"
X="$D/xorg-server-$V/hw/xfree86/x86emu"
cp "$X"/{debug,decode,fpu,ops2,ops,prim_ops,sys}.c "$X/x86emu.h" drivers/x86emu/
cp "$X"/x86emu/*.h drivers/x86emu/x86emu/
echo "x86emu di xorg-server $V in drivers/x86emu: aggiorna LEGGIMI (versione e sha256)"
