#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_risorse.sh [32|64] - Gestione risorse (voce 143: risorse 0.001,
# kernel 0.385 rss, ip.drv 0.030, wserver 0.029 WIN_MSG_CHIUDI, orologio
# 0.004, date 0.006, exwin.so 0.044)
#
#     bash tools/prova_risorse.sh 32      (dist/exos.iso)
#     bash tools/prova_risorse.sh 64      (dist/exos64.iso)
#
# From the CD (800x600) with an ext2 disk for HOME; on the console first
# a copy of sh named aaprova running its built-in sleep (milliseconds: 15
# minutes; by name the first
# row; a process without windows), then ExWin:
#   1. Avvio > Strumenti > Gestione risorse: the window, "wserver" in the
#      list of Processi; the "Nome" heading sorts by name: aaprova on top;
#   2. /proc/self/stat and status (cat is the shell's: the shell's own):
#      rss and VmRSS not 0 (kernel 0.385);
#   3. right button on aaprova > Priorita' bassa: "bassa" in its row, read
#      back from /proc/PID/stat;
#   4. "Memoria" heading: the list sorts (its heading gets the arrow);
#   5. right button on aaprova > Termina: it is gone from ps;
#   6. Avvio > Strumenti > Prova font; right button on fontprova > Chiudi:
#      its window gets the X button and it ends (ps);
#   7. Prestazioni: CPU, Memoria (RAM), Disco, GPU on the screen, "MB di"
#      in the RAM caption, the green of the CPU graph in the photo;
#   8. Utenti: "utente" (root without login on the CD, as getlogin says);
#   9. right button on the clock > Data e ora...: the panel with "Server
#      dell'ora"; Gestione risorse from the clock opens on Prestazioni;
#  10. risorse.cfg after Visualizza > Ogni 2 secondi; no [FAULT].
# Photographs in /tmp/exos-prove/risorse-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/risorse-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=risorse$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
IMG=$D/hd.img
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialrisorse$BIT.txt; rm -f "$SER"
F=/tmp/exos/risorse$BIT
rm -f "$F"-*.ppm

clic()   { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
destro() { echo "mon:mouse_button 2;mouse_button 0@${1:-3}"; }
# the Start menu down to a program of Strumenti
STRUMENTI=("punta:Avvio@1" "$(clic 3)" "punta:Strumenti|0,0,0,0,280,230,600@1" "$(clic 3)")
A=("keymap us@3" "mkfs -t ext2 -L prova hd0p1@4" "si@40" "mount hd0p1 /disk@6"
   "mkdir /disk/casa@2" "export HOME=/disk/casa@1"
   "cp /bin/sh /disk/aaprova@2" "/disk/aaprova -c \"sleep 900000\" &@2"
   "cat /proc/self/stat@2" "grep VmRSS /proc/self/status@2"
   "exwin@14" "key:alt-f5@3"
   # 1. from the menu
   "${STRUMENTI[@]}" "punta:Gestione risorse@1" "$(clic 6)"
   "foto:$F-1.ppm@1" "punta:wserver@1"
   "punta:Nome|0,0,0,0,40,400,120@1" "$(clic 3)" "punta:Nome ^@1" "punta:aaprova@1"
   # 3. priority
   "punta:aaprova@1" "$(destro 2)" "foto:$F-3.ppm@1" "punta:Priorita' bassa@1" "$(clic 3)"
   "punta:priorita' bassa@1" "punta:bassa|0,0,0,460,90,570,140@1"
   # 4. sort by memory, then by name again
   "punta:Memoria@1" "$(clic 3)" "punta:Memoria v@1" "foto:$F-2.ppm@1"
   "punta:Nome|0,0,0,0,40,400,120@1" "$(clic 3)"
   # 5. terminate
   "punta:aaprova@1" "$(destro 2)" "punta:Termina@1" "$(clic 3)" "punta:chiuso subito@1"
   # 6. close a program with a window
   "${STRUMENTI[@]}" "punta:Prova font@1" "$(clic 6)"
   "punta:Gestione risorse|0,0,0,80,570,620,600@1" "$(clic 3)"
   "punta:fontprova@1" "$(destro 2)" "punta:Chiudi@1" "$(clic 4)" "punta:di chiudere le sue finestre@1"
   "foto:$F-4.ppm@1"
   # 7. the graphs, after a few samples
   "punta:Prestazioni@1" "$(clic 6)" "foto:$F-5.ppm@1"
   "punta:Memoria (RAM)@1" "punta:MB di@1" "punta:Disco@1" "punta:GPU@1"
   # 8. users
   "punta:Utenti@1" "$(clic 3)" "punta:utente|0,0,0,0,90,300,200@1" "foto:$F-6.ppm@1"
   # 10. the refresh choice
   "punta:Visualizza@1" "$(clic 2)" "punta:Ogni 2 secondi@1" "$(clic 3)"
   # 9. the clock's menu: the year, at the right end of the bar
   "punta:2026|0,0,0,600,570,800,600@1" "$(destro 2)" "foto:$F-7.ppm@1"
   "punta:Data e ora...@1" "$(clic 4)" "punta:Server dell'ora@1" "foto:$F-8.ppm@1"
   "punta:2026|0,0,0,600,570,800,600@1" "$(destro 2)" "punta:Gestione risorse|0,0,0,500,300,800,570@1" "$(clic 6)"
   "foto:$F-9.ppm@1" "punta:Memoria virtuale@1"
   "key:alt-f1@2" "ps@2" "cat /disk/casa/.exwin/config/risorse.cfg@2" "echo FINE-RISORSE@2")
timeout 1500 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== Gestione risorse ($BIT bit) ==="
python3 -I - "$D" "$F" <<'PY'
import re, sys
D, F = sys.argv[1:3]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
q = open(D + "/qemu.log", "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def trovato(n, k=1):
    return len([l for l in q.split("\n") if l.startswith("PUNTA: %r" % n) and " in (" in l]) >= k
def conta(p, f, zona):
    try:
        b = open(p, "rb").read()
    except OSError:
        return -1
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", b)
    w, h = int(m.group(1)), int(m.group(2))
    d = b[m.end():]
    x0, y0, x1, y1 = zona
    return sum(1 for y in range(y0, min(h, y1)) for x in range(x0, min(w, x1))
               if f(*d[(y * w + x) * 3:(y * w + x) * 3 + 3]))
ok("dal menu Strumenti: la finestra, wserver fra i processi") if trovato("wserver") else no("la lista dei processi")
ok("un clic su Nome ordina per nome: aaprova in cima") if trovato("Nome ^") and trovato("aaprova") else no("ordine per nome")
st = re.search(r"cat /proc/self/stat\s*\n(\d+ \([^)]*\) [^\n]*)\n", s)
vm = re.search(r"VmRSS:\s*(\d+) kB", s)
if st and vm:
    rss = int(st.group(1).split(") ")[1].split()[21])
    ok("/proc/self: rss %d pagine, VmRSS %s kB" % (rss, vm.group(1))) if rss > 0 and int(vm.group(1)) > 0 \
        else no("rss a zero: %r %r" % (st.group(1), vm.group(0)))
else:
    no("le righe di /proc/self/stat e status non ci sono")
ok("Priorita' bassa: 'bassa' nella riga di aaprova, riletta da /proc") if trovato("priorita' bassa") and trovato("bassa") \
    else no("Priorita' bassa")
ok("un clic su Memoria ordina (Memoria v)") if trovato("Memoria v") else no("ordinamento")
ok("Termina: aaprova chiuso subito") if trovato("chiuso subito") else no("Termina")
ok("Chiudi: chiesto a fontprova di chiudere le sue finestre") if trovato("di chiudere le sue finestre") \
    else no("Chiudi")
i = s.rfind("\nps\n")
coda = s[i:s.find("cat /disk/casa", i)] if i >= 0 else "aaprova (ps non trovato)"
# a process ended and not yet collected by its shell stays in ps as zombie
# and the shell's notice "[12] terminato: ..." says the kill arrived
coda = "\n".join(l for l in coda.split("\n") if "zombie" not in l and "terminato:" not in l)
ok("dopo Termina e Chiudi, ne' aaprova ne' fontprova in ps") if "aaprova" not in coda and "fontprova" not in coda \
    else no("ps mostra ancora aaprova o fontprova")
ok("Prestazioni: CPU, RAM con 'MB di', Disco, GPU") if all(trovato(t) for t in ("Memoria (RAM)", "MB di", "Disco", "GPU")) \
    else no("le didascalie delle prestazioni")
verde = conta(F + "-5.ppm", lambda r, g, b: g > 150 and r < 110 and b < 140 and g > r + 60, (0, 60, 800, 560))
ok("il grafico della CPU si vede (%d pixel verdi)" % verde) if verde > 40 else no("grafico CPU: %d pixel verdi" % verde)
ok("Utenti: utente") if trovato("utente") else no("Utenti")
ok("orologio: il pannello Data e ora") if trovato("Server dell'ora") else no("il pannello Data e ora")
ok("orologio: Gestione risorse si apre su Prestazioni") if trovato("Memoria virtuale") else no("risorse -prestazioni")
ok("risorse.cfg: aggiorna=2000") if "aggiorna=2000" in s + q else no("risorse.cfg senza aggiorna=2000")
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
E=$?
for p in "$F"-*.ppm; do
    [ -f "$p" ] && python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1
done
echo "  fotografie: $D"
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
