/* =============================================================================
 * drivers/wserver/win_proto.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Il protocollo fra il server a finestre e i suoi client
 *
 * ! IL SERVER NON DISEGNA IL CONTENUTO DELLE FINESTRE, LO COMPONE. Ogni
 * finestra e' una zona di memoria condivisa che il CLIENT riempie di pixel; il
 * server ci mette intorno bordo e barra del titolo, le impila nell'ordine
 * giusto e le copia nel framebuffer. E' la decisione da cui discende tutto il
 * resto, e le ragioni sono tre:
 *
 *   1. un client che sbaglia a disegnare rovina la PROPRIA finestra, non lo
 *      schermo. Se il disegno stesse nel server, un errore di un'applicazione
 *      sarebbe un errore del server — cioe' di tutte le applicazioni
 *      (direttiva 3 di DIREZIONE.md: «se questo muore, cosa resta rotto?»);
 *   2. i formati di immagine — BMP oggi, JPG, PNG, ICO domani — restano FUORI
 *      dal server. Un decodificatore JPG e' migliaia di righe di codice che
 *      legge dati che arrivano da fuori: e' il posto in cui un difetto diventa
 *      un problema di sicurezza. Nel client e' un guaio di quel client;
 *   3. una finestra da 640x480x32 sono 1,2 MB. Passarli via IPC vorrebbe dire
 *      ~800 messaggi a fotogramma: non e' lentezza, e' la struttura sbagliata.
 *      Per questo la memoria condivisa e' arrivata PRIMA del server.
 *
 * ! I PIXEL SONO SEMPRE ARGB A 32 BIT, ANCHE SE LO SCHERMO NON LO E'. Il
 * client disegna in un formato solo e non guarda mai la profondita' vera; e'
 * il server a convertire quando compone, ed e' l'unico posto che sa se lo
 * schermo e' a 16, 24 o 32 bit. Un toolkit che dovesse conoscere il formato
 * dello schermo avrebbe sei strade da provare invece di una.
 *
 * ! IL CLIENT DICE QUANDO HA FINITO, e non si compone a caso. Senza un
 * «adesso guarda», il server copierebbe finestre disegnate a meta' — che si
 * vede come sfarfallio e non somiglia per niente a un errore di sincronismo.
 * ============================================================================= */

#ifndef WIN_PROTO_H
#define WIN_PROTO_H

/* Il nome con cui si trova il server. Come per 'mouse' e 'kbd': si cerca per
 * nome, non per PID, cosi' un server che riparte si ritrova da solo. */
#define WIN_SERVIZIO        "wserver"

/* =============================================================================
 * ! IL NOME DEL SERVIZIO E' PER UTENTE, dal 17 agosto 2026.
 *
 * root registra `wserver`; chiunque altro `<uid>:wserver`. Non e' una
 * complicazione: e' la regola del kernel — un processo non root puo'
 * registrare solo nomi che cominciano col proprio uid — e senza di essa un
 * utente potrebbe prendersi il nome `wserver` e ricevere le finestre di tutti
 * gli altri.
 *
 * ! ED E' COSI' CHE LA GRAFICA DIVENTA MULTIUTENTE. Ogni utente ha il suo
 * server, sulla sua console, e non vede quello degli altri: non perche' glielo
 * si impedisca con un controllo in piu', ma perche' non ne conosce il nome.
 *
 * La stessa funzione la usano il server per registrarsi e il toolkit per
 * cercarlo: se divergessero, il client cercherebbe un nome che nessuno ha.
 * ============================================================================= */
static inline void win_nome_servizio(char *out, unsigned int max)
{
    unsigned int uid = (unsigned int)getuid();
    unsigned int i = 0, l = 0, k;
    char rov[12];

    if (uid != 0) {
        unsigned int v = uid;

        if (v == 0) rov[l++] = '0';
        while (v > 0) { rov[l++] = (char)('0' + (v % 10u)); v /= 10u; }
        for (k = 0; k < l && i + 1 < max; k++) out[i++] = rov[l - 1 - k];
        if (i + 1 < max) out[i++] = ':';
    }

    for (k = 0; WIN_SERVIZIO[k] && i + 1 < max; k++) out[i++] = WIN_SERVIZIO[k];
    out[i] = '\0';
}

/* Il nome della zona condivisa di una finestra: "win" piu' il numero. Lo
 * costruiscono tutt'e due i lati con win_nome_zona(). */
#define WIN_ZONA_PREFISSO   "win"

/* --- Messaggi dal CLIENT al SERVER --------------------------------------- */
#define WIN_MSG_CREA        0x5701  /* WinCrea    -> risponde WIN_MSG_CREATA */
#define WIN_MSG_AGGIORNA    0x5702  /* WinRegione: «ho finito di disegnare»,
                                     * e la misura che ci ha messo dentro e'
                                     * anche la RICEVUTA di WIN_MSG_MISURATA */
#define WIN_MSG_SPOSTA      0x5703  /* WinRegione: cambia POSIZIONE          */
#define WIN_MSG_TITOLO      0x5704  /* WinTitolo                             */
#define WIN_MSG_DISTRUGGI   0x5705  /* WinRegione (solo il campo id)         */
#define WIN_MSG_PRIMO       0x5706  /* WinRegione: portami davanti           */
/* ! LA MISURA HA UN MESSAGGIO SUO, E NON E' UN DOPPIONE DI WIN_MSG_SPOSTA.
 * Fino a quando le due cose viaggiavano insieme, chiedere una misura nuova
 * voleva dire anche mandare una posizione — e il client la posizione VERA non
 * la sa: se l'utente ha trascinato la finestra per la barra del titolo, quel
 * movimento lo conosce solo il server. Il risultato sarebbe stato una finestra
 * che, ridimensionandosi, TORNA DA SOLA dove stava quando e' nata. Difetto
 * trovato rileggendo, non provando: la prova aveva la finestra ferma.
 *
 * Usa i soli campi id, larghezza e altezza; x e y si ignorano. */
#define WIN_MSG_MISURA      0x5707  /* WinRegione: cambia MISURA             */

/* ! SPEGNI TUTTO. Non chiude UNA finestra: chiude la scrivania.
 *
 * Il server manda WIN_EV_CHIUDI a ogni finestra di primo livello — cioe' la
 * stessa cosa che arriva premendo la crocetta — poi aspetta che i client
 * escano da soli, rimette il modo testo e muore. Le applicazioni non vengono
 * uccise: gli si CHIEDE di chiudere, con lo stesso messaggio che sanno gia'
 * gestire, cosi' chi ha da salvare qualcosa lo salva.
 *
 * ! E NON C'E' UNA RISPOSTA, perche' non ci sarebbe nessuno a leggerla: quando
 * questo messaggio ha effetto, il server non c'e' piu'. */
#define WIN_MSG_SPEGNI      0x5708  /* nessun corpo                          */

/* =============================================================================
 * THE LIST OF OPEN WINDOWS, FOR THE TASKBAR — 26 September 2026 (@FIN-ICONA)
 *
 * ! THE LIST BELONGS TO THE SERVER, AND THE TASKBAR ASKS FOR IT. The server is
 * the only one that knows when a window really goes away — a program that
 * dies while minimized included. A second copy kept by the taskbar would one
 * day show an entry that reopens nothing.
 *
 * WIN_MSG_ELENCO means «keep me informed»: the server answers at once with
 * WIN_MSG_ELENCATA and sends it again, unasked, every time the list changes
 * (a window is born or dies, is minimized or restored, changes title or
 * takes the focus). Any number of subscribers (wserver 0.013; up to 0.012
 * only the last one that asked, which took the list away from the taskbar).
 * The server never waits on a subscriber's full mailbox: the list goes on
 * from where it stopped at the next loop, or starts again with ELENCATA if
 * it changed meanwhile. No polling, and no synchronous wait in the toolkit,
 * which would drop the events that arrive meanwhile.
 *
 * WIN_MSG_ATTIVA: restore it if minimized, bring it to the front, give it
 * the focus. WIN_MSG_RIDUCI: minimize it, the same as the title-bar button.
 * Both take any window of this server: the server is per user, so «any»
 * means «any of mine».
 * ============================================================================= */
#define WIN_MSG_ELENCO      0x5709  /* nessun corpo                          */
#define WIN_MSG_ATTIVA      0x570A  /* WinRegione (solo il campo id)         */
#define WIN_MSG_RIDUCI      0x570B  /* WinRegione (solo il campo id)         */

/* =============================================================================
 * «CLOSE EVERY PROGRAM BUT ME», AND STAY ON (@GRAFICA-MODALE, 26 Sept 2026)
 *
 * The same close as the X button, sent to every window of every OTHER
 * process — and, unlike WIN_MSG_SPEGNI, the server does not die. It is what
 * the desktop needs to shut down or restart WITH THE GRAPHICS STILL ON: ask
 * the programs to leave, watch them go (the list of WIN_MSG_ELENCATA says
 * who is left), and only then reboot, showing where it has got to. The
 * server is the last thing that stops — with WIN_MSG_SPEGNI it went first,
 * and the reboot scrolled its text over a screen that had just gone back to
 * text mode.
 *
 * ! MINIMIZED WINDOWS ARE RESTORED FIRST: a program that answers the close
 * with «save the changes?» asks from its own window, and a question asked
 * from a window nobody can see is a shutdown that never ends.
 * ============================================================================= */
#define WIN_MSG_CHIUDI_ALTRE 0x570C /* nessun corpo                          */

/* =============================================================================
 * "CHIUDI" OF GESTIONE RISORSE (wserver 0.029, voce 143 D7, the user: "Chiudi
 * avvia la procedura di chiusura del programma, Termina fa il kill")
 *
 * WinRegione: id = one window, or id = 0 and x = a pid: every top-level
 * window of that process. The same close as the X button (WIN_EV_CHIUDI), a
 * minimized window restored first as for WIN_MSG_CHIUDI_ALTRE, so "save the
 * changes?" is asked where it can be seen. No answer: the window list says
 * when they are gone. The server is per user: only the user's own windows.
 * ============================================================================= */
#define WIN_MSG_CHIUDI      0x5719  /* WinRegione: id, or id 0 and x = pid    */

/* =============================================================================
 * THE KEYS HELD DOWN (wserver 0.035, D54, 22 December 2026): FreeBASIC's
 * MULTIKEY in the Terminale, through libexwin.so (lib/libexwin). No data;
 * the answer WIN_MSG_TASTI_STATO is a WinTastiGiu. fuoco = 1 when the window
 * with the keyboard belongs to the asker or to one of its ancestors (the
 * terminal it runs in): only then giu holds the keys, one bit per physical
 * key - bit n = PC set 1 code n, bit 256 + n = code n after 0xE0, as
 * KbdTasto.fisico. Any other program gets fuoco 0 and no keys.
 * ============================================================================= */
#define WIN_MSG_TASTI_GIU   0x571E
#define WIN_MSG_TASTI_STATO 0x578C
typedef struct {
    unsigned int  fuoco;
    unsigned char giu[64];
} WinTastiGiu;

/* =============================================================================
 * THE SERVER MOVES OR RESIZES A WINDOW ON REQUEST (wserver 0.030, voce 168)
 *
 * WinRegione: id, x = 0 to move, or the sides to drag (WIN_LATO_*). Sent
 * while the left button is down in a window that draws its own title bar
 * (GTK's headerbar, a frame WIN_TELAIO_NUDO): from there the server takes
 * over as if the press had been on its own title bar or edge - X11's
 * _NET_WM_MOVERESIZE. The window gets a WIN_EV_MOUSE_SU at once (its press
 * is over) and WIN_MSG_POSTA / WIN_EV_MISURA at the end. Ignored when the
 * button is already up, or another drag is going on.
 * ============================================================================= */
#define WIN_MSG_MUOVI       0x571A  /* WinRegione: id, x = 0 or WIN_LATO_*  */
#define WIN_LATO_SINISTRA   1
#define WIN_LATO_DESTRA     2
#define WIN_LATO_ALTO       4
#define WIN_LATO_BASSO      8

/* =============================================================================
 * (wserver 0.031, voce 166) A WINDOW ASKS FOR ATTENTION: its taskbar entry
 * blinks until the window gets the keyboard - a highlight in a chat behind
 * other windows, as _NET_WM_STATE_DEMANDS_ATTENTION on X11.
 *
 * WinRegione: id, x = 1 asks, 0 takes it back. Asked while the window
 * already has the keyboard it is ignored: the person is looking at it.
 * The window list carries it as WIN_VOCE_ATTENZIONE.
 * ============================================================================= */
#define WIN_MSG_ATTENZIONE  0x571B  /* WinRegione: id, x = 1 / 0 */

/* =============================================================================
 * (wserver 0.031, voce 168) MAXIMIZE OR RESTORE, ASKED BY THE WINDOW: the
 * same as the frame's own button - the server keeps the place and size
 * before, and a later restore goes back there. For the windows that draw
 * their own title bar (GTK's headerbar, WIN_TELAIO_NUDO: the server's frame
 * is gone, so is its button). The work area is the screen less the
 * taskbar, less the frame the window still has. The answer is the usual
 * WIN_MSG_MISURATA and WIN_MSG_POSTA.
 *
 * WinRegione: id, x = 1 maximize, 0 restore. Ignored for a window that
 * cannot be resized (created without WIN_ST_RIDIM), modal or a pop-up.
 * ============================================================================= */
#define WIN_MSG_MASSIMIZZA  0x571C  /* WinRegione: id, x = 1 / 0 */
/* =============================================================================
 * WIN_MSG_SCHERMO_MODO (wserver 0.032, voce 184): THE SCREEN'S MODE, WHILE
 * THE DESKTOP RUNS. WinRegione: larghezza, altezza, x = bits (0 = the card's
 * choice), y = refresh in Hz (0 = the card's). The server asks the card's
 * "video" service (drivers/accel/video_proto.h), takes the new screen, lays
 * the background, the taskbar, maximized and full-screen windows again and
 * pulls every other window back on the screen; then WIN_EV_SCHERMO goes to
 * every top-level window, and WIN_MSG_SCHERMATO answers the asker.
 * w = h = 0 (wserver 0.034, voce 184 step A): the boot mode - what
 * `<driver>.drv -ferma` asks before stopping the driver.
 * ! THE SERVER'S MAILBOX TAKES ONLY ITS OWNER AND ROOT (ipc_filtro), so a
 * user from telnet cannot change the screen of the one sitting at it.
 * ============================================================================= */
#define WIN_MSG_SCHERMO_MODO 0x571D /* WinRegione -> WIN_MSG_SCHERMATO */

/* =============================================================================
 * THE POINTER PASSING OVER A WINDOW (wserver 0.008, 29 September 2026,
 * @EXWIN-PASSAGGIO, Exilla stage 3)
 *
 * WinRegione: id, and x = 1 to receive, 0 to stop. From then on, with no
 * button pressed, every movement over the window's client area arrives as
 * WIN_EV_MOUSE_MOSSO with bottoni = 0, and leaving it as WIN_EV_USCITO.
 *
 * ! ONLY TO WHO ASKS, as X does with its event mask (PointerMotionMask).
 * Movement comes a hundred times a second; a program that does not look at
 * it would still wake up for each one — and a toolkit that redraws after
 * every message it hands on would redraw a hundred times a second for
 * nothing. A window that does not ask gets exactly what it got before.
 * ============================================================================= */
#define WIN_MSG_PASSAGGIO   0x570D  /* WinRegione: id, x = 1 acceso / 0 spento */

/* =============================================================================
 * THE LIST ONCE, FOR WHOEVER ASKS — 17 October 2026 (@ATTESA-CARICAMENTO)
 *
 * WIN_MSG_ELENCO_UNA: the server answers WIN_MSG_ELENCATA once, to the
 * sender only, and does not make it the subscriber: the taskbar keeps its
 * WIN_MSG_ELENCO. /exwin/bin/attesa asks this twice a second to see when the
 * program it started has opened its first window.
 * ============================================================================= */
#define WIN_MSG_ELENCO_UNA  0x570E  /* nessun corpo                          */

/* =============================================================================
 * PRESSES AND RELEASES (wserver 0.014, 30 October 2026, voce 42 point 2)
 *
 * WinRegione: id, and x = 1 to receive, 0 to stop. From then on the keys
 * reach that window as WIN_EV_PREMUTO and WIN_EV_RILASCIATO instead of
 * WIN_EV_TASTO, with every field filled:
 *
 *   tasto    the same code WIN_EV_TASTO carries (KBD_K_* or the character,
 *            | KBD_MOD_SHIFT/CTRL/ALT): 0 for a key that types nothing,
 *            a modifier on its own (Shift, Ctrl, Caps Lock...)
 *   x        the character as a Unicode code point, 0 if none (arrows,
 *            Enter, Tab, Esc, Backspace, modifiers)
 *   y        the physical key: scancode set 1, + KBD_FISICO_E0 (0x100) if
 *            extended; the same on every keymap
 *   bottoni  all the modifiers, KBD_MOD_* of kbd_proto.h (AltGr, Super,
 *            Caps Lock and Num Lock too), and KBD_EV_RIPETUTO on the
 *            repeat of a key held down
 *
 * ! ONLY TO WHO ASKS, as with WIN_MSG_PASSAGGIO: a program that knows only
 * WIN_EV_TASTO would take a release for a second press. A window that does
 * not ask gets exactly what it got before; and with a kbd.drv older than
 * 0.007 even one that asked gets WIN_EV_TASTO, as before, and no releases.
 * The keys the server keeps (Ctrl+Alt+Canc, the Windows key, Ctrl+Esc,
 * Alt+F10) do not arrive, and neither do their releases.
 * ============================================================================= */
#define WIN_MSG_TASTI       0x570F  /* WinRegione: id, x = 1 acceso / 0 spento */
/* =============================================================================
 * The picture of the screen, for /bin/cattura (wserver 0.015, 30 October 2026).
 *
 * In two steps: WinFoto with passo 0 answers the size of the screen, the
 * client creates the zone win_nome_foto() of w*h*4 bytes, and WinFoto with
 * passo 1 fills it with one unsigned int per pixel, 0xFFRRGGBB, from the
 * top left corner, w pixels per row, whatever the depth of the screen. The
 * answer to step 1 gives the size of the picture really taken, which with
 * WIN_FOTO_FUOCO is smaller than the zone.
 *
 * ! THE PNG IS MADE BY THE CLIENT. Compressing 1366x768 takes seconds on the
 * Acer: done here it would stop the mouse and every window for that time.
 *
 * ! THE ZONE'S NAME IS NOT IN THE MESSAGE. The server builds it from the pid
 * that sent the request: with a name chosen by the client, "win5" would have
 * the server write over somebody else's window.
 * ============================================================================= */
/* =============================================================================
 * A CHILD WINDOW (wserver 0.016, 21 November 2026, voce 105 step 5)
 *
 * A rectangle of pixels of its own INSIDE another window, at x, y of the
 * parent's client area: what X calls a subwindow and Windows a child HWND.
 * It is for a program that draws part of its window from somewhere else -
 * VLC's video thread inside the Qt interface - without the two painting the
 * same zone. The answer is WIN_MSG_CREATA, as for WIN_MSG_CREA, with x, y
 * relative to the parent; the zone, WIN_MSG_AGGIORNA, WIN_MSG_MISURA and
 * WIN_MSG_DISTRUGGI work as for any window, WIN_MSG_SPOSTA takes x, y in
 * the parent too. A child of a child is allowed.
 *
 *   - it has no frame, no title, no place in the taskbar list, no focus;
 *   - it is drawn right over its parent, cut to the parent's client area,
 *     and follows it: moved, minimized, covered or closed with it;
 *   - ! IT TAKES NO INPUT: a click or a key on it goes to the top-level
 *     window under it, as it would without the child. The toolkit of the
 *     parent decides what the click means (for VLC: Qt's video widget).
 *   - only the parent's owner (the same process group) can make one.
 *
 * WIN_MSG_ATTIVA, WIN_MSG_RIDUCI and WIN_MSG_PRIMO on a child act on its
 * top-level window.
 *
 * ! HIDDEN, NOT CLOSED: WIN_MSG_MOSTRA (WinRegione: id, x = 1 shown / 0
 * hidden) hides a child and shows it again with the SAME id. Its id is
 * handed to somebody else - Qt gives VLC the id of its video widget - and Qt
 * hides and shows a widget while it lays the window out: closed and made
 * again, the child had a new id and VLC's was nobody's.
 * ============================================================================= */
#define WIN_MSG_CREA_FIGLIA 0x5711  /* WinCreaFiglia -> risponde WIN_MSG_CREATA */
#define WIN_MSG_MOSTRA      0x5712  /* WinRegione: id, x = 1 shown / 0 hidden (children) */

typedef struct {
    unsigned int padre;         /* the id of the parent window */
    unsigned int x, y;          /* inside the parent's client area */
    unsigned int larghezza, altezza;
} WinCreaFiglia;

#define WIN_MSG_FOTO        0x5710  /* WinFoto -> risponde WIN_MSG_FOTATA */

/* =============================================================================
 * THE FRAME OF A WINDOW, CHANGED WHILE IT LIVES (wserver 0.020, voce 121,
 * 25 November 2026). WinRegione: id, x = WIN_TELAIO_*.
 *
 *   WIN_TELAIO_NORMALE  the frame it was created with, and back where and as
 *                       big as it was before WIN_TELAIO_SCHERMO;
 *   WIN_TELAIO_SCHERMO  full screen: no frame, at 0,0, as big as the screen,
 *                       ABOVE THE TASKBAR while it has the focus (a video, a
 *                       game, a presentation, F11 in a browser);
 *   WIN_TELAIO_NUDO     no frame, where it is and as big as it is (a splash
 *                       screen, a window that draws its own frame).
 *
 * The client hears what changed with the usual WIN_MSG_MISURATA and
 * WIN_MSG_POSTA. Leaving full screen is the program's call (Esc, F11): the
 * server never takes it away, and Alt+Tab only gives the focus to another
 * window, which then covers the full-screen one - the taskbar too, as soon as
 * the full-screen one lost the focus. Pop-ups, menus and the screen saver
 * opened AFTER the window went full screen stay above it.
 * ============================================================================= */
#define WIN_MSG_TELAIO      0x5713  /* WinRegione: id, x = WIN_TELAIO_* */
#define WIN_TELAIO_NORMALE  0
#define WIN_TELAIO_SCHERMO  1
#define WIN_TELAIO_NUDO     2
#define WIN_FOTO_FUOCO      0x0001u /* only the window with the focus */

typedef struct {
    unsigned int passo;     /* 0 = how big, 1 = take it */
    unsigned int flag;      /* WIN_FOTO_* */
} WinFoto;

typedef struct {
    int          esito;     /* 0, or -1: no focused window, zone not usable */
    unsigned int w, h;
    unsigned int nascosta;  /* 1: the text console is on screen, so this is
                             * the desktop as it was when it was left */
} WinFotata;

/* "foto" and the pid, for both sides */
static inline void win_nome_foto(char *out, unsigned int max, unsigned int pid)
{
    static const char pre[] = "foto";
    char rov[12];
    unsigned int i = 0, l = 0, k;

    for (k = 0; pre[k] && i + 1 < max; k++) out[i++] = pre[k];
    do { rov[l++] = (char)('0' + (pid % 10u)); pid /= 10u; } while (pid > 0);
    for (k = 0; k < l && i + 1 < max; k++) out[i++] = rov[l - 1 - k];
    out[i] = '\0';
}

/* =============================================================================
 * THE CLIPBOARD OF THE DESKTOP (wserver 0.021, 30 November 2026).
 *
 * The server keeps it: UTF-8 text, '\n' at line ends, any length (malloc'd,
 * no fixed ceiling), and it outlives the program that copied. Every client
 * speaks to the same one: exwin.so (ex_clipboard_*, ex_textarea_*), the
 * Gecko widget (Exilla, Thunderbird), anything else that knows this header.
 * It replaces the 4 KB zone "exappunti" of exwin.so, which Gecko never saw.
 *
 *   WIN_MSG_APPUNTI_METTI  WinAppunti + text. n bytes; if they fit after the
 *                          header they travel in the message (flag 0),
 *                          otherwise the client creates the zone
 *                          win_nome_appunti(pid) of at least n bytes and sets
 *                          WIN_APPUNTI_ZONA. n = 0 empties the clipboard.
 *   WIN_MSG_APPUNTI_CHIEDI WinAppunti, passo 0: the answer brings n, giro and,
 *                          when they fit, the bytes. Passo 1: the client made
 *                          the zone (z.byte at least n) and the server copies
 *                          into it.
 *
 * Both answer WIN_MSG_APPUNTI_DATI: WinAppunti, then the bytes if
 * WIN_APPUNTI_DENTRO. esito -2 on passo 1 means the text grew in between:
 * n is the new size, make the zone again.
 *
 * ! giro COUNTS THE CHANGES: a client that keeps richer data of its own (the
 * HTML of a copied page) gives it only while giro is still the one it set.
 * ! THE ZONE'S NAME IS BUILT BY THE SERVER, from the process of the thread
 * that sent the request (getpid() on the client side): never from a name the
 * client chose.
 * ============================================================================= */
#define WIN_MSG_APPUNTI_METTI  0x5714
#define WIN_MSG_APPUNTI_CHIEDI 0x5715
#define WIN_MSG_APPUNTI_DATI   0x5789

/* =============================================================================
 * THE POINTER'S SHAPE (wserver 0.022, voce 139, 30 November 2026).
 * WinRegione: id, x = WIN_PUNT_*.
 *
 * The shape is the window's, as in X and Windows: the toolkit changes it as
 * the mouse moves over its contents (a text box: WIN_PUNT_TESTO, a link:
 * WIN_PUNT_MANO) and the server shows it while the pointer is over that
 * window's client area; the frame, the title bar and the desktop have the
 * arrow, the resize grip its diagonal arrows. A child window's shape goes
 * to its top-level window.
 * id = 0 is the whole screen, "the system is busy", for as long as the
 * sender lives or until it sends WIN_PUNT_FRECCIA again: /exwin/bin/attesa
 * while a big program loads. The numbers are the ones of
 * drivers/wserver/cursori/ex_cursor.h (ex_cursor_shape_t); an unknown one
 * is the arrow.
 * ============================================================================= */
#define WIN_MSG_PUNTATORE   0x5716
#define WIN_PUNT_FRECCIA    0   /* the arrow */
#define WIN_PUNT_TESTO      1   /* the text beam */
#define WIN_PUNT_OCCUPATO   2   /* arrow and small hourglass: busy, clicks still go */
#define WIN_PUNT_ATTESA     3   /* the turning hourglass: wait */
#define WIN_PUNT_MANO       4   /* the hand: a link */
#define WIN_PUNT_OE         5   /* resize left-right */
#define WIN_PUNT_NS         6   /* resize up-down */
#define WIN_PUNT_NOSE       7   /* resize along \ */
#define WIN_PUNT_NESO       8   /* resize along / */
/* (wserver 0.026) no pointer at all over this window: the screensaver. Not
 * a shape of ex_cursor.h: the number stays out of their way. */
#define WIN_PUNT_NESSUNO    255

/* THE ZONES OF A WINDOW (the user's README: "every window registers
 * rectangles with their shape at the WM, so the hit test is done in the WM
 * without an IPC round trip at every mouse move"). WIN_MSG_PUNTATORE_ZONE:
 * a WinPuntZone header and n WinPuntZona after it, in client coordinates;
 * the last zone containing the pointer wins, outside them the window's
 * shape. A new list replaces the old one, n = 0 clears it. exwin.so sends
 * the text controls (areas, boxes, the Terminal) when they change. */
#define WIN_MSG_PUNTATORE_ZONE 0x5717
/* =============================================================================
 * WHO HAS THE FOCUS (wserver 0.028, 5 December 2026, the user: "ExOffice
 * funziona ma non si vede il cursore")
 *
 * WinRegione: id, and x = 1 to be told, 0 to stop. From then on the window
 * gets WIN_EV_FUOCO with tasto = 1 when it becomes the one the keys go to
 * (the modal rule applied) and tasto = 0 when it stops; and at once when it
 * asks, 1 or 0, whichever it is then.
 *
 * ! A TOOLKIT THAT DRAWS ITS OWN CARET NEEDS THIS. Qt's windows were
 * activated only when made: after a dialog closed, or a click on another
 * window and back, nobody said "you have it again" - the keys still arrived
 * (they name the window), but LibreOffice draws the text cursor only in a
 * frame that got the focus, and the cursor never showed. Only to who asks:
 * an older toolkit never sees the new event.
 * ============================================================================= */
#define WIN_MSG_FUOCO       0x5718  /* WinRegione: id, x = 1 acceso / 0 spento */

/* (wserver 0.024, voce 139 D14) THE SIZE OF THE POINTER, for the whole
 * screen: a WinRegione with x = 32 or 48 pixels, 0 = automatic (48 on a
 * screen wider than 1600, else 32). The user's choice lives in pm.cfg; pm
 * sends it when it starts and when Impostazioni changes it. */
#define WIN_MSG_PUNTATORE_MISURA 0x578A
typedef struct {
    unsigned int id;
    unsigned int n;
} WinPuntZone;
typedef struct {
    int          x, y;
    unsigned int w, h;
    unsigned int forma;         /* WIN_PUNT_* */
} WinPuntZona;
#define WIN_PUNT_ZONE_MAX ((IPC_MSG_MAX_DATA - sizeof(WinPuntZone)) / sizeof(WinPuntZona))

#define WIN_APPUNTI_ZONA    0x0001u /* METTI: the text is in the zone */
#define WIN_APPUNTI_DENTRO  0x0002u /* DATI: the text follows the header */

typedef struct {
    int          esito;     /* answers: 0, -1 no memory / bad zone, -2 grew */
    unsigned int passo;     /* CHIEDI: 0 = how big, 1 = into the zone */
    unsigned int flag;      /* WIN_APPUNTI_* */
    unsigned int n;         /* bytes of text */
    unsigned int giro;      /* changes so far */
} WinAppunti;

/* "appu" and the pid, for both sides */
static inline void win_nome_appunti(char *out, unsigned int max, unsigned int pid)
{
    static const char pre[] = "appu";
    char rov[12];
    unsigned int i = 0, l = 0, k;

    for (k = 0; pre[k] && i + 1 < max; k++) out[i++] = pre[k];
    do { rov[l++] = (char)('0' + (pid % 10u)); pid /= 10u; } while (pid > 0);
    for (k = 0; k < l && i + 1 < max; k++) out[i++] = rov[l - 1 - k];
    out[i] = '\0';
}

/* --- Messaggi dal SERVER al CLIENT --------------------------------------- */
#define WIN_MSG_CREATA      0x5781  /* WinCreata */
#define WIN_MSG_EVENTO      0x5782  /* WinEvento */
#define WIN_MSG_MISURATA    0x5783  /* WinCreata: «la tua zona e' un'altra» */
/* ! DOVE STA LA SUA FINESTRA IL CLIENT NON PUO' SAPERLO DA SOLO, e con
 * WIN_XY_AUTO nemmeno alla nascita: la sceglie il server. E se l'utente la
 * trascina per la barra del titolo, quel movimento lo conosce solo il server —
 * il client resterebbe convinto di stare dove e' nato per sempre.
 *
 * Non e' un evento per l'applicazione: e' il toolkit che si aggiorna, cosi'
 * chi chiede «dove sono» ha una risposta vera invece di un ricordo. */
#define WIN_MSG_POSTA       0x5784  /* WinRegione: x e y, adesso sono queste */
#define WIN_MSG_ELENCATA    0x5785  /* WinElenco: le finestre aperte         */
/* Ctrl+Alt+Canc was pressed (@TASTI-SISTEMA): sent to the first subscriber of
 * the list of windows still alive (the taskbar), which asks what to do. A second press
 * within five seconds restarts from the server itself. No body. */
#define WIN_MSG_SISTEMA     0x5786
/* ! THE LIST GOES IN PIECES (wserver 0.013, 29 October 2026). The server has
 * no fixed number of windows any more, but an IPC message carries at most
 * IPC_MSG_MAX_DATA bytes: WIN_MSG_ELENCATA brings the first WIN_ELENCO_MAX
 * entries and STARTS a new list, each WIN_MSG_ELENCO_SEGUE (same WinElenco)
 * brings the next ones and is appended. The last piece is the one with fewer
 * than WIN_ELENCO_MAX entries (an empty one when the list is a multiple of
 * it): that is how the toolkit knows the list is whole. A toolkit older than
 * this reads the
 * first piece as it always did and ignores the rest: it sees the first
 * sixteen windows, as before. */
#define WIN_MSG_ELENCO_SEGUE 0x5787
#define WIN_MSG_FOTATA      0x5788  /* WinFotata */
/* the answer to WIN_MSG_SCHERMO_MODO: WinSchermo (0.032) */
#define WIN_MSG_SCHERMATO   0x578B

/* --- Gli eventi, che il toolkit gira alla procedura di finestra ---------- */
#define WIN_EV_MOUSE_GIU    1
#define WIN_EV_MOUSE_SU     2
#define WIN_EV_MOUSE_MOSSO  3
#define WIN_EV_TASTO        4
#define WIN_EV_CHIUDI       5
#define WIN_EV_DISEGNA      6   /* «ridisegnati»: sei stato scoperto */
#define WIN_EV_MISURA       7   /* sei stata ridimensionata */
/* La rotella del mouse (28 settembre 2026): arriva alla finestra SOTTO IL
 * PUNTATORE, non a quella col fuoco — si scorre quel che si guarda. Gli
 * scatti stanno in `tasto`, come int con segno: positivi verso chi usa il
 * mouse, cioe' «la pagina scende». x e y dicono dove sta il puntatore, per
 * chi ha piu' cose da scorrere nella stessa finestra. WinEvento non cambia. */
#define WIN_EV_ROTELLA      8
/* Il tasto DESTRO premuto sull'area di una finestra (29 settembre 2026,
 * @MOUSE-DESTRO): un tipo suo, e non WIN_EV_MOUSE_GIU coi bottoni, perche' un
 * toolkit vecchio lo prenderebbe per un clic sinistro — e premerebbe il
 * pulsante sotto il puntatore. Chi non lo conosce lo ignora. */
#define WIN_EV_DESTRO       9
/* The pointer has left the client area of a window that asked for
 * WIN_MSG_PASSAGGIO (or the window went under another one): whatever was
 * highlighted because the pointer was over it can go back. No coordinates. */
#define WIN_EV_USCITO       10
/* A key went down / up, for a window that asked with WIN_MSG_TASTI: the
 * fields are described there. */
#define WIN_EV_PREMUTO      11
#define WIN_EV_RILASCIATO   12
/* The focus came (tasto = 1) or went (tasto = 0), for a window that asked
 * with WIN_MSG_FUOCO. No coordinates. */
#define WIN_EV_FUOCO        13
/* (wserver 0.032, voce 184) the screen changed size: x, y = its width and
 * height now; to every top-level window, after the server laid them again.
 * A toolkit before exwin.so 0.046 takes it for a paint: harmless. */
#define WIN_EV_SCHERMO      14

/* Stili di una finestra di primo livello */
#define WIN_ST_TITOLO       0x0001  /* ha la barra del titolo */
#define WIN_ST_BORDO        0x0002
#define WIN_ST_CHIUDI       0x0004  /* ha il pulsante di chiusura */
#define WIN_ST_VISIBILE     0x0008
#define WIN_ST_SFONDO       0x0010  /* e' lo SFONDO: sta sotto a tutte e non
                                     * si sposta. Serve all'immagine di
                                     * scrivania, ed e' il motivo per cui uno
                                     * sfondo non e' un caso a parte */
/* ! SOPRA A TUTTE, E NON SI SPOSTA: e' lo stesso meccanismo dello sfondo
 * girato dall'altra parte. Serve alla barra delle applicazioni, che dev'essere
 * raggiungibile anche quando una finestra e' aperta a schermo intero — se una
 * finestra qualunque potesse coprirla, l'unico modo di tornare al menu sarebbe
 * spostare quella finestra, e con una a schermo intero non si potrebbe. */
#define WIN_ST_SOPRA        0x0020

/* ! MODALE VUOL DIRE «FINCHE' CI SONO IO, LE ALTRE DEL MIO PADRONE NON
 * RISPONDONO». Non basta stare sopra: una finestra che copre e basta lascia
 * cliccare quello che si vede intorno, e un dialogo «vuoi perdere le
 * modifiche?» a cui si puo' rispondere continuando a scrivere nel testo non
 * sta chiedendo niente.
 *
 * ! ED E' MODALE PER L'APPLICAZIONE, NON PER LO SCHERMO, che e' la decisione
 * che conta: blocca solo le finestre dello STESSO processo. Un modale di
 * sistema bloccherebbe tutto — e il giorno che il client muore con il dialogo
 * aperto, lo schermo resta bloccato e non c'e' modo di rimediare se non
 * ammazzando il server. Cosi' invece muore il client, le sue finestre se ne
 * vanno con lui, e tutto il resto non se n'e' nemmeno accorto.
 *
 * Il server non «disabilita» niente: butta i clic destinati alle finestre
 * bloccate e porta davanti la modale, cosi' chi ha cliccato vede DOVE deve
 * rispondere invece di trovarsi un'applicazione sorda. */
#define WIN_ST_MODALE       0x0040

/* =============================================================================
 * ! SI RIDIMENSIONA SOLO CHI L'HA CHIESTO, e non e' prudenza eccessiva: e' la
 * sola scelta onesta. Cambiare misura a una finestra vuol dire darle una zona
 * di pixel NUOVA e piu' grande, con dentro quella vecchia in un angolo. Chi
 * non sa rispondere a WIN_MSG_MISURATA si ritrova meta' finestra col colore di
 * partenza e i propri controlli fermi dov'erano — cioe' una finestra rotta,
 * fatta rompere dal server.
 *
 * Quindi la presa nell'angolo compare solo se questo bit c'e', e un'applicazione
 * che non sa rifare la propria disposizione semplicemente non lo mette. E'
 * l'opposto di quello che farebbe un sistema che ridimensiona tutto e lascia a
 * ognuno il compito di accorgersene.
 * ============================================================================= */
#define WIN_ST_RIDIM        0x0080

/* A POP-UP (30 September 2026): a right-button menu, a drop-down. A mouse
 * button pressed anywhere outside it sends it WIN_EV_CHIUDI, as menus do on
 * every system: the user closes one by clicking elsewhere. Not when the press
 * lands in another pop-up of the same program (0.036): a menu and its submenu. */
#define WIN_ST_COMPARSA     0x0100

/* NEVER THE KEYS (wserver 0.028, 5 December 2026): a tooltip, a hint, a list
 * the toolkit drives from its own window. Born or clicked, it comes to the
 * top but the focus stays where it was. Calc's hint under "=s" took the
 * focus when it appeared, every key went to the hint, and the cell stopped
 * at "=s" with the suggestions there and no way to take one. An older server
 * ignores the bit. */
#define WIN_ST_NO_FUOCO     0x0200

/* The title field of WinCrea and WinTitolo. ! IT IS THE LEAST, NOT THE MOST
 * (wserver 0.013): both structures end with the title, and a message longer
 * than the structure carries a longer title (up to IPC_MSG_MAX_DATA), which
 * the server keeps whole. The list of the taskbar (WinVoce) still carries
 * the first WIN_TITOLO_LEN - 1 bytes: a taskbar button shows less anyway. */
#define WIN_TITOLO_LEN      48

/* -----------------------------------------------------------------------------
 * Le strutture che viaggiano nell'IPC
 *
 * ! SONO TUTTE DI SOLI unsigned int E char, e non e' pigrizia: attraversano il
 * confine fra due processi compilati separatamente — uno dei quali puo' essere
 * scritto in FreeBASIC. Un campo di larghezza diversa fra i due lati fa
 * leggere la larghezza di una finestra dal campo dell'altezza, cioe' da'
 * numeri plausibili e sbagliati.
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * ! «METTILA TU» E' UNA POSIZIONE COME UN'ALTRA, ED E' CIO' CHE PERMETTE DI
 * APRIRE DUE VOLTE LO STESSO PROGRAMMA.
 *
 * Un'applicazione che nasce sempre nello stesso punto va benissimo finche' e'
 * una sola: la seconda copia si sovrappone alla prima ESATTAMENTE, e chi
 * guarda crede che non si sia aperta. E' un difetto che non da' nessun
 * messaggio d'errore — il modo peggiore in cui una cosa puo' non funzionare.
 *
 * ! E LA SCELTA LA FA IL SERVER, NON L'APPLICAZIONE, perche' e' l'unico che sa
 * quante finestre ci sono gia' e quanto e' grande lo schermo. Un programma che
 * si scostasse da solo — poniamo in base al proprio PID — sceglierebbe alla
 * cieca, e due programmi DIVERSI ricadrebbero nello stesso punto lo stesso.
 * ============================================================================= */
#define WIN_XY_AUTO     0xFFFFFFFFu

typedef struct {
    unsigned int x, y;          /* WIN_XY_AUTO = «scegli tu» */
    unsigned int larghezza, altezza;
    unsigned int stile;
    char         titolo[WIN_TITOLO_LEN];
} WinCrea;

/* ! LA STESSA STRUTTURA DICE «ECCO LA TUA FINESTRA» E «ECCO LA TUA FINESTRA
 * NUOVA», cioe' WIN_MSG_CREATA e WIN_MSG_MISURATA. Sono la stessa notizia detta
 * due volte nella vita di una finestra, e due strutture diverse vorrebbero dire
 * due pezzi di codice che mappano una zona condivisa — che divergono. */
typedef struct {
    unsigned int id;            /* 0 = rifiutata */
    unsigned int byte;          /* quanto e' grande la zona condivisa */
    unsigned int passo;         /* byte per riga DENTRO la zona */
    unsigned int larghezza;     /* quella concessa, che puo' non essere quella
                                 * chiesta: vedi il commento nel server */
    unsigned int altezza;
    /* ! DOVE IL SERVER L'HA MESSA. Con WIN_XY_AUTO il client non lo sa e non
     * ha modo di scoprirlo: la posizione l'ha scelta il server. */
    unsigned int x, y;
    /* ! IL NUMERO DI GIRO ENTRA NEL NOME DELLA ZONA, ED E' CIO' CHE RENDE IL
     * CAMBIO POSSIBILE. Una zona condivisa non si allarga: si crea quella nuova
     * e si lascia morire la vecchia quando l'ultimo la chiude. Ma finche' il
     * client tiene aperta «win7», «win7» esiste ancora e ricrearla darebbe la
     * VECCHIA. Con il giro dentro il nome le due zone convivono per il tempo di
     * una consegna, e nessuno resta senza pixel in mezzo. */
    unsigned int giro;
} WinCreata;

typedef struct {
    unsigned int id;
    unsigned int x, y;
    unsigned int larghezza, altezza;
} WinRegione;

typedef struct {
    unsigned int id;
    char         titolo[WIN_TITOLO_LEN];
} WinTitolo;

/* WIN_MSG_SCHERMATO: esito 0 or -errno (-ENOENT: the card has no "video"
 * service, the mode goes through kernel.cfg and a reboot; -EINVAL: a mode
 * the card does not have; -EBUSY: a kernel before 0.392); the mode now. */
typedef struct {
    int          esito;
    unsigned int larghezza, altezza, bit;
} WinSchermo;

/* ! L'EVENTO PORTA L'ORA IN CUI E' NATO, e non e' un di piu' per le
 * statistiche: senza, il DOPPIO CLIC non si puo' riconoscere onestamente.
 *
 * Il toolkit potrebbe guardare l'orologio da se', quando l'evento gli arriva.
 * Ma fra il primo clic e il secondo il client ha LAVORATO — al primo clic un
 * file manager legge una directory, e da un CD sono anche tre decimi di
 * secondo — e quel lavoro si somma all'intervallo. Due clic svelti diventano
 * cosi' due clic lenti, e il doppio clic non funziona MAI sulla lista dove
 * serve, funzionando benissimo su una finestra vuota che non fa niente. E'
 * successo davvero, il 18 agosto 2026, e dai pixel si vedeva solo «non fa
 * niente».
 *
 * L'ora la scrive chi l'evento lo genera, che e' l'unico a saperla. Restano
 * al toolkit la soglia e l'interpretazione: quanto vicini debbano essere due
 * clic per contare come uno e' una convenzione dell'interfaccia, non un fatto
 * dell'hardware. */
typedef struct {
    unsigned int id;
    unsigned int tipo;          /* WIN_EV_* */
    unsigned int x, y;          /* dentro l'area del client, non sullo schermo */
    unsigned int bottoni;       /* per il mouse */
    unsigned int tasto;         /* scancode, per WIN_EV_TASTO; per la PRESSIONE
                                 * del mouse (GIU, DESTRO) i modificatori della
                                 * tastiera, KBD_MOD_* (29 settembre 2026) */
    unsigned int tempo;         /* millisecondi dall'avvio, presi dal SERVER */
} WinEvento;

/* One entry of WIN_MSG_ELENCATA. Only windows a person switches to are
 * listed: with a title bar, and not the desktop, the taskbar or a modal
 * dialog (that one belongs to its owner's window). Entries come in creation
 * order, not stacking order, so the taskbar does not reshuffle at every
 * click. */
#define WIN_VOCE_RIDOTTA    0x0001  /* minimized */
#define WIN_VOCE_FUOCO      0x0002  /* has the keyboard focus */
#define WIN_VOCE_ATTENZIONE 0x0004  /* asks for attention (WIN_MSG_ATTENZIONE) */
#define WIN_ELENCO_MAX      16      /* entries per piece: see WIN_MSG_ELENCO_SEGUE */

typedef struct {
    unsigned int id;
    unsigned int pid;           /* the owner: the taskbar finds its icon */
    unsigned int stato;         /* WIN_VOCE_* */
    char         titolo[WIN_TITOLO_LEN];
} WinVoce;

typedef struct {
    unsigned int n;
    WinVoce      v[WIN_ELENCO_MAX];
} WinElenco;

/* Il nome della zona condivisa di una finestra: «win», il numero della
 * finestra, un punto e il giro — «win7.0», poi «win7.1» dopo il primo
 * ridimensionamento. Lo compongono tutt'e due i lati con questa, cosi' non ci
 * sono due modi di scriverlo.
 *
 * ! IL GIRO NON E' UN ORNAMENTO: due zone con lo stesso nome sono la STESSA
 * zona, e chiederne una nuova mentre il client tiene ancora aperta la vecchia
 * renderebbe la vecchia — con la misura di prima e nessun errore. */
static void win_nome_zona(char *out, unsigned int id, unsigned int giro)
{
    unsigned int i = 0, cifre, j, n;
    char rov[12];

    out[i++] = 'w'; out[i++] = 'i'; out[i++] = 'n';

    n = id; cifre = 0;
    if (n == 0) rov[cifre++] = '0';
    while (n > 0) { rov[cifre++] = (char)('0' + (n % 10)); n /= 10; }
    for (j = 0; j < cifre; j++) out[i++] = rov[cifre - 1 - j];

    out[i++] = '.';

    n = giro; cifre = 0;
    if (n == 0) rov[cifre++] = '0';
    while (n > 0) { rov[cifre++] = (char)('0' + (n % 10)); n /= 10; }
    for (j = 0; j < cifre; j++) out[i++] = rov[cifre - 1 - j];

    out[i] = '\0';
}

#endif /* WIN_PROTO_H */
