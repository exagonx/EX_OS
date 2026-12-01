#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/thunderbird-exos/prova-account.sh - Exbird's "set up your existing
# email address" with a profile that has no account, in QEMU with the real
# network (slirp), the way a user starts on a new machine
#
#     tools/thunderbird-exos/prova-account.sh [64|32]
#     INDIRIZZO=nome@dominio tools/thunderbird-exos/prova-account.sh
#     TB_AMBIENTE="MOZ_LOG=nsHttp:3" ...   more variables (MOZ_LOG_FILE is set:
#                                          moz.log next to tb.log)
#     PAROLA=xyz INDIRIZZO=a@libero.it ... a made-up password: the IMAP check
#                                          by password (verifyLogon)
#     CON_EXILLA=1 ...                     Exilla on the disk and https: given
#                                          to it in /boot/tipi.cfg: the OAuth2
#                                          login must open in Exilla
#
# ! ON THE .253 THE WHEEL SPUN FOREVER after name and address (the user,
# 30/11/2026). The account wizard looks for the settings in order: the
# files in the program, autoconfig.<domain>, Mozilla's ISPDB over HTTPS,
# the domain's MX records (DNS.worker.mjs: ctypes on libresolv) and then
# guesses by connecting to imap./smtp. names. This test writes the wizard's
# own log (mail.setup.loglevel All, console on stdout) to tb.log and takes
# photos: before, 30 s and 120 s after Continue.
# The address is made up: nobody's mailbox, only the domain counts.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
R="$PWD"
BIT="${1:-64}"
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
INDIRIZZO="${INDIRIZZO:-prova.exos.finta@gmail.com}"
if [ "$BIT" = 64 ]; then
    SUFF=64; CD="${CD:-$R/dist/exos64.iso}"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    SUFF="";  CD="${CD:-$R/dist/exos.iso}";   CPU=""; unset EXOS_QEMU
fi
P="${EXOS_FUORI}/cross_build/thunderbird-obj/tb$SUFF/dist/thunderbird"
D="${EXOS_FUORI}/cross_build/$MACCHINA/prova-account$BIT"
S="$D/disco"; IMG="$D/hd.img"; PART="$D/part.img"
[ -x "$P/thunderbird" ] || { echo "manca $P/thunderbird: prima tools/thunderbird-exos/costruisci.sh package" >&2; exit 1; }
rm -rf "${D:?}"; mkdir -p "$S/font" "$S/p" "$S/casa" "$S/tmp" "$D/foto" /tmp/exos
cp -a "$P" "$S/thunderbird"; cp exwin/font/*.ttf "$S/font/"
PRIMA=""
if [ -n "${CON_EXILLA:-}" ]; then
    X="${EXOS_FUORI}/cross_build/exilla-obj/gecko$SUFF/dist/firefox"
    [ -x "$X/firefox" ] || { echo "manca $X/firefox: prima tools/exilla/gecko-costruisci.sh package" >&2; exit 1; }
    cp -a "$X" "$S/exilla"
    PRIMA='echo "http: | /disk/exilla/firefox" > /boot/tipi.cfg\necho "https: | /disk/exilla/firefox" >> /boot/tipi.cfg\ncat /boot/tipi.cfg\n'
    EXOS_RAM="${EXOS_RAM:-3072M}"
fi

# no account: the wizard opens by itself at the first start
cat > "$S/p/user.js" <<'EOF'
user_pref("browser.dom.window.dump.enabled", true);
user_pref("devtools.console.stdout.chrome", true);
user_pref("mail.setup.loglevel", "All");
user_pref("mailnews.oauth.loglevel", "All");
user_pref("mail.shell.checkDefaultClient", false);
user_pref("mail.rights.version", 1);
user_pref("mailnews.start_page.enabled", false);
user_pref("datareporting.policy.dataSubmissionPolicyBypassNotification", true);
user_pref("toolkit.telemetry.reportingpolicy.firstRun", false);
user_pref("app.update.disabledForTesting", true);
EOF
# the address has an @: typed from a script (qemu_drive cuts at the first @)
printf "$PRIMA"'echo AVVIO-TB\n/disk/thunderbird/thunderbird -no-remote -profile /disk/p > /disk/casa/tb.log 2>&1 &\n' > "$S/avvia.sh"

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 256 ))
fakeroot /sbin/mke2fs -q -t ext2 -b 4096 -L tb -d "$S" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"

# the keys of the address: letters, digits, dot, @ (shift-2 on the US map)
tasti() {
    python3 - "$1" <<'PY'
import sys
k = []
for c in sys.argv[1]:
    if c.isalpha(): k.append(c.lower() if c.islower() else "shift-" + c.lower())
    elif c.isdigit(): k.append(c)
    elif c == ".": k.append("dot")
    elif c == "-": k.append("minus")
    elif c == "_": k.append("shift-minus")
    elif c == "@": k.append("shift-2")
print("key:" + ",".join(k))
PY
}
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=tbacc$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-2048M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -smp 2 -drive file=$IMG,format=raw,if=ide -netdev user,id=n1 -device e1000,netdev=n1"
SER=/tmp/exos/serialtbacc$BIT.txt; rm -f "$SER"
F="$D/foto"
A=("netdetect -c@12" "dhcp@8" "mount hd0p1 /disk@5" "echo attendo la fine dei lavori di avvio@25")
for v in HOME=/disk/casa TMPDIR=/disk/tmp LANG=it_IT.UTF-8 EXILLA_FONTS=/disk/font MOZ_LOG_FILE=/disk/casa/moz.log $TB_AMBIENTE; do A+=("export $v@1"); done
# the wizard has the focus on "Your full name": name, Tab, address, Enter
A+=("exwin@14" "key:alt-f1@2" "sh /disk/avvia.sh@1" "key:alt-f5@${ATTESA:-180}" "foto:$F/procedura.ppm@1"
    "key:shift-p,r,o,v,a,spc,shift-e,x,o,s@2" "key:tab@1" "$(tasti "$INDIRIZZO")@2")
# PAROLA=... types a (made-up) password too: an account with IMAP by password
[ -n "${PAROLA:-}" ] && A+=("key:tab@1" "$(tasti "$PAROLA")@2")
A+=("foto:$F/scritto.ppm@1"
    "key:ret@30" "foto:$F/dopo30.ppm@90" "foto:$F/dopo120.ppm@1"
    # the settings page: Enter is Continue - then the OAuth2 login (a
    # browser window for Google, or the system browser)
    "key:ret@45" "foto:$F/oauth.ppm@1"
    "key:alt-f1@2" "dmesg | grep -a 'FAULT\|SEGV'@4" "echo FINE-TB@2")
timeout "${TEMPO:-900}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "${f%.ppm}.png" > /dev/null 2>&1 && rm -f "$f"; done
dd if="$IMG" of="$PART" bs=1M skip=1 status=none
/sbin/debugfs -R "dump /casa/tb.log $D/tb.log" "$PART" > /dev/null 2>&1
/sbin/debugfs -R "dump /p/prefs.js $D/prefs.js" "$PART" > /dev/null 2>&1
/sbin/debugfs -R "ls -l /casa" "$PART" 2>/dev/null | grep -o "imap.log[^ ]*" | while read f; do /sbin/debugfs -R "dump /casa/$f $D/$f" "$PART" > /dev/null 2>&1; done
/sbin/debugfs -R "ls -l /casa" "$PART" 2>/dev/null | grep -o "moz.log[^ ]*" | while read f; do /sbin/debugfs -R "dump /casa/$f $D/$f" "$PART" > /dev/null 2>&1; done
rm -f "$PART"
echo "registro della procedura: $D/tb.log; foto: $F"
grep -a -i 'oauth\|launch\|handler\|mail.setup\|FetchConfig\|libresolv\|DNS\|autoconfig\|guess\|error' "$D/tb.log" 2>/dev/null | cut -c1-220 | head -60
grep -aq "mail.account.account1" "$D/prefs.js" 2>/dev/null && echo "  account creato nel profilo" || echo "  nessun account nel profilo"
