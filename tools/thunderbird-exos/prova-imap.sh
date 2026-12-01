#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/thunderbird-exos/prova-imap.sh - Exbird reaches imap.gmail.com:993
# (TLS, greeting, CAPABILITY) with a made-up account, in QEMU with the real
# network
#
#     tools/thunderbird-exos/prova-imap.sh [64|32]
#
# ! ON THE .253 (30/11/2026) the Google login worked (token received) and
# then "Unable to log in at server": the IMAP step. The IMAP log of Gecko
# writes the XOAUTH2 token, so it is not taken on a real account: here the
# account is made up (nobody's mailbox) and password-based, the log is
# MOZ_LOG=IMAP:5 and shows what the server says.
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
D="${EXOS_FUORI}/cross_build/$MACCHINA/prova-imap$BIT"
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
user_pref("mail.shell.checkDefaultClient", false);
user_pref("mail.rights.version", 1);
user_pref("mailnews.start_page.enabled", false);
user_pref("datareporting.policy.dataSubmissionPolicyBypassNotification", true);
user_pref("toolkit.telemetry.reportingpolicy.firstRun", false);
user_pref("app.update.disabledForTesting", true);
user_pref("mail.accountmanager.accounts", "account1,account2");
user_pref("mail.accountmanager.defaultaccount", "account1");
user_pref("mail.accountmanager.localfoldersserver", "server2");
user_pref("mail.account.account1.identities", "id1");
user_pref("mail.account.account1.server", "server1");
user_pref("mail.account.account2.server", "server2");
user_pref("mail.identity.id1.fullName", "Prova");
user_pref("mail.identity.id1.useremail", "prova.exos.finta@gmail.com");
user_pref("mail.server.server1.type", "imap");
user_pref("mail.server.server1.hostname", "imap.gmail.com");
user_pref("mail.server.server1.port", 993);
user_pref("mail.server.server1.socketType", 3);
user_pref("mail.server.server1.authMethod", 3);
user_pref("mail.server.server1.userName", "prova.exos.finta@gmail.com");
user_pref("mail.server.server1.name", "prova");
user_pref("mail.server.server1.login_at_startup", true);
user_pref("mail.server.server1.directory-rel", "[ProfD]ImapMail/imap.gmail.com");
user_pref("mail.server.server2.type", "none");
user_pref("mail.server.server2.hostname", "Local Folders");
user_pref("mail.server.server2.userName", "nobody");
user_pref("mail.server.server2.name", "Cartelle locali");
user_pref("mail.server.server2.directory-rel", "[ProfD]Mail/Local Folders");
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
export EXOS_ISTANZA=tbimap$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-2048M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -smp 2 -drive file=$IMG,format=raw,if=ide -netdev user,id=n1 -device e1000,netdev=n1"
SER=/tmp/exos/serialtbimap$BIT.txt; rm -f "$SER"
F="$D/foto"
A=("netdetect -c@12" "dhcp@8" "mount hd0p1 /disk@5" "echo attendo la fine dei lavori di avvio@25")
for v in HOME=/disk/casa TMPDIR=/disk/tmp LANG=it_IT.UTF-8 EXILLA_FONTS=/disk/font MOZ_LOG_FILE=/disk/casa/moz.log MOZ_LOG=IMAP:5,nsSocketTransport:3 $TB_AMBIENTE; do A+=("export $v@1"); done
A+=("exwin@14" "key:alt-f1@2" "sh /disk/avvia.sh@1" "key:alt-f5@${ATTESA:-180}" "foto:$F/avvio.ppm@60"
    "foto:$F/dopo60.ppm@1" "key:alt-f1@2" "echo FINE-TB@2")
timeout "${TEMPO:-900}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "${f%.ppm}.png" > /dev/null 2>&1 && rm -f "$f"; done
dd if="$IMG" of="$PART" bs=1M skip=1 status=none
/sbin/debugfs -R "dump /casa/tb.log $D/tb.log" "$PART" > /dev/null 2>&1
/sbin/debugfs -R "dump /p/prefs.js $D/prefs.js" "$PART" > /dev/null 2>&1
/sbin/debugfs -R "ls -l /casa" "$PART" 2>/dev/null | grep -o "moz.log[^ ]*" | while read f; do /sbin/debugfs -R "dump /casa/$f $D/$f" "$PART" > /dev/null 2>&1; done
rm -f "$PART"
echo "registro della procedura: $D/tb.log; foto: $F"
for f in "$D"/moz.log*; do [ -f "$f" ] && grep -a -i 'IMAP\|ssl\|socket\|error\|fail' "$f" | cut -c1-200 | head -60; done
