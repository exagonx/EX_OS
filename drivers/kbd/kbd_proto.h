/* =============================================================================
 * drivers/kbd/kbd_proto.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Protocollo IPC del servizio tastiera.
 *
 * Questo header è l'UNICO punto di contatto fra le due sponde della
 * migrazione a ring3 ed è incluso da entrambe:
 *   - drivers/kbd/kbd.c   — il driver, processo ring3 (/dev/kbd.drv)
 *   - drivers/tty/tty.c   — il TTY, compilato dentro il kernel, che fa da
 *                            client per conto del processo che chiama read(0)
 *
 * Deve quindi restare privo di dipendenze: niente header del kernel,
 * niente libc, solo #define. Se un giorno anche il TTY diventerà un
 * processo ring3, questo file non cambia.
 *
 * Modello di interazione (una richiesta, una risposta):
 *
 *   client                              kbd (/dev/kbd.drv)
 *     |  KBD_MSG_READLINE (uint32 max)   |
 *     |--------------------------------->|  registra il richiedente
 *     |                                  |  ... attende gli IRQ1 ...
 *     |         KBD_MSG_LINE (riga)      |
 *     |<---------------------------------|  riga completa, '\n' incluso
 *
 * Il driver serve un solo lettore alla volta: la console è una sola.
 * Una richiesta che arriva mentre un'altra è pendente sostituisce la
 * precedente (l'ultimo che chiede vince) — vedi kbd.c.
 *
 * -----------------------------------------------------------------------------
 * MODALITÀ RAW (agosto 2026)
 *
 * Il protocollo qui sopra consegna TESTO, una riga alla volta, e non
 * poteva reggere un programma a schermo intero: un editor deve sapere
 * che è stato premuto Freccia-Su nell'istante in cui accade, non dopo
 * che l'utente ha premuto Invio. /bin/textline lo dice apertamente nel
 * proprio commento di testa — è nato lineare per questa mancanza.
 *
 * La modalità raw affianca il modello a righe senza sostituirlo:
 *
 *   client                              kbd (/dev/kbd.drv)
 *     |  KBD_MSG_SETMODE (1 = raw)       |
 *     |--------------------------------->|  svuota riga e type-ahead
 *     |  KBD_MSG_READKEY                 |
 *     |--------------------------------->|
 *     |         KBD_MSG_KEY (uint32)     |
 *     |<---------------------------------|  un tasto, appena premuto
 *     |            ...                   |
 *     |  KBD_MSG_SETMODE (0 = cooked)    |
 *     |--------------------------------->|  si torna alle righe
 *
 * In raw il driver NON fa eco a video (lo schermo appartiene al
 * programma) e NON interpreta Backspace: consegna gli eventi e basta.
 *
 * RIENTRO AUTOMATICO IN COOKED, che non è un dettaglio: se il programma
 * a schermo intero muore per un fault senza rimettere la modalità a
 * posto, la console resterebbe muta per sempre e l'unica via d'uscita
 * sarebbe il reset. Il driver quindi torna da solo in cooked in due
 * casi — quando la consegna di un tasto fallisce perché il client è
 * sparito, e quando arriva una KBD_MSG_READLINE mentre è in raw (la
 * manda solo il TTY, cioè è la shell che ha ripreso il controllo).
 * ============================================================================= */

#ifndef KBD_PROTO_H
#define KBD_PROTO_H

/* Nome con cui il driver si registra (ipc_register) e con cui i client
 * lo cercano (ipc_lookup). Max IPC_NAME_LEN-1 = 15 caratteri. */
#define KBD_SERVICE_NAME    "kbd"

/* client -> kbd: "dammi una riga".
 * Payload: KbdReadLine. Un payload più corto di 4 byte equivale a
 * KBD_LINE_MAX sulla console 0. */
#define KBD_MSG_READLINE    1u

/* Payload di KBD_MSG_READLINE.
 *
 * Il campo 'console' è arrivato con le console virtuali: il driver
 * tiene un lettore in attesa PER CONSOLE e serve solo quello della
 * console in primo piano, così le shell delle altre restano ferme al
 * proprio prompt invece di rubarsi i tasti a vicenda.
 *
 * Chi manda meno di 8 byte finisce sulla console 0 — è la sola
 * interpretazione possibile per un client che non sa che esistano, e
 * mantiene compatibile un eventuale chiamante vecchio. */
typedef struct {
    unsigned int max;       /* byte massimi accettati nella risposta */
    unsigned int console;   /* console del processo che sta leggendo */
} KbdReadLine;

/* ! FROM KERNEL 0.279 (termios) THE REQUEST CAN BE LONGER: KbdReadLineT, the
 * same two fields and then the modes of the console, so the kernel's termios
 * reaches the line discipline that lives here. A request of 8 bytes is the
 * old one: a line, with echo — as before. */
typedef struct {
    unsigned int max;
    unsigned int console;
    unsigned int modi;      /* KBD_T_* below */
    unsigned int min;       /* VMIN: bytes to wait for, in KBD_T_BYTE mode */
} KbdReadLineT;

#define KBD_T_BYTE    0x01u /* no ICANON: keys as bytes, no line, no Backspace */
#define KBD_T_SUBITO  0x02u /* answer now, even with nothing (VMIN=0)         */
#define KBD_T_NOECO   0x04u /* no ECHO                                         */
#define KBD_T_NOSIG   0x08u /* no ISIG: Ctrl+C is the byte 3, no question      */
#define KBD_T_NOCRNL  0x10u /* no ICRNL: Enter gives CR, not LF                */
/* ! THE LINUX CONSOLE'S KEYBOARD MODES (kbd.drv 0.015, voce 173: FreeBASIC's
 * MULTIKEY), set by ioctl KDSKBMODE on the console; with neither the keys
 * are translated (K_XLATE, K_UNICODE). On the console in front:
 *   MEDIUMRAW  Linux keycodes, one byte per press and per release (bit 7),
 *              the E0 keys as Linux numbers them (96-127), Pause as 119
 *   RAW        the scancodes as the keyboard sends them, E0 and E1 too
 * No translation, no Alt+Fn (the program switches with VT_ACTIVATE, as on
 * Linux), the modifiers still followed for the way back. */
#define KBD_T_MEDIUMRAW 0x20u
#define KBD_T_RAW       0x40u

/* kernel -> kbd: the modes of a console changed (tcsetattr). Payload:
 * KbdSetTerm. The keys typed from now on follow them at once, before the
 * program's next read arrives. */
#define KBD_MSG_SETTERM     11u

/* kernel -> kbd: KDGKBENT and KDGETLED (voce 173). Payload KbdVoce with
 * tabella (Linux's modifier table: 1 Shift, 2 AltGr, 4 Ctrl, 8 Alt) and
 * indice (a Linux keycode); the answer KBD_MSG_VOCE_R carries the same
 * struct with valore (Linux's K(type, value) for the active map, the byte
 * a key gives as K_XLATE does) and led (1 Scroll, 2 Num, 4 Caps: Linux's
 * LED_* bits). */
#define KBD_MSG_VOCE        12u
#define KBD_MSG_VOCE_R      13u

typedef struct {
    unsigned int tabella;
    unsigned int indice;
    unsigned int valore;
    unsigned int led;
} KbdVoce;

typedef struct {
    unsigned int console;
    unsigned int modi;      /* KBD_T_* (KBD_T_SUBITO means nothing here) */
    unsigned int min;
} KbdSetTerm;

/* kbd -> client: riga completa, terminatore '\n' incluso.
 * Payload: i byte della riga. len = lunghezza effettiva (può essere 1,
 * cioè il solo '\n', se l'utente ha premuto Invio su riga vuota). */
#define KBD_MSG_LINE        2u

/* Lunghezza massima di una riga consegnata in un singolo messaggio.
 * Deve restare <= IPC_MSG_MAX_DATA (512, vedi kernel/include/ipc.h e
 * lib/include/libc.h): oltre quel limite il kernel troncherebbe il
 * payload senza che nessuna delle due sponde se ne accorga. */
/* 512 = il massimo che un singolo messaggio IPC puo' portare. Era 256, e
 * con i nomi 8.3 nessuna riga ci arrivava; da quando un nome ext2 puo'
 * essere di 255 byte, `cp <lungo> <dest>` supera i 256 e la riga arrivava
 * TAGLIATA — con l'eco a schermo completo, quindi senza che niente lo
 * facesse sospettare: il comando spariva a meta' e l'utente vedeva un
 * errore che parlava d'altro. */
#define KBD_LINE_MAX        512

/* ! A LINE IS LONGER THAN A MESSAGE (kbd.drv, 21 November 2026): KBD_LINE_MAX
 * is what one KBD_MSG_LINE carries, and a longer line comes in pieces, one
 * per KBD_MSG_READLINE, the last with its '\n'. The line typed at the
 * console grows up to KBD_RIGA_MAX, the same as PTY_RIGA_MAX in the kernel
 * and MAX_CMDLINE in sh: a line that can be spawned. */
#define KBD_RIGA_MAX        32768

/* Quante console virtuali esistono. DEVE restare uguale a VGA_N_CONSOLE
 * in kernel/include/vga.h: il driver tiene uno stato di input per
 * ciascuna, e se le due costanti divergessero le console in eccesso
 * finirebbero tutte sull'indice 0 — cioè si ruberebbero i tasti a
 * vicenda. Non si può includere vga.h da qui: questo header deve
 * restare privo di dipendenze (vedi la nota in testa al file). */
/* ! DEVE COMBACIARE CON VGA_N_CONSOLE (kernel/include/vga.h). Cinque da
 * quando la grafica ha la sua console: Alt+F1..F4 restano di chi scrive in
 * testo, Alt+F5 e' del server a finestre. */
#define KBD_N_CONSOLE       5

/* Alt+F1..F12 commutano fra le console. Il driver li intercetta PRIMA
 * di qualunque altra elaborazione e non li consegna a nessuno: sono un
 * comando all'interfaccia, non input per il programma in esecuzione —
 * altrimenti basterebbe un editor che usa Alt+F per il menu File per
 * rendere impossibile cambiare schermo. */
#define KBD_ALT_FN_COMMUTA  1

/* =============================================================================
 * Messaggi della modalità raw
 * ============================================================================= */

/* client -> kbd: sceglie la modalità della PROPRIA console.
 * Payload: KbdSetMode. Un payload più corto di 4 byte viene ignorato
 * (la modalità non cambia); uno di soli 4 byte vale per la console 0.
 *
 * La modalità è per console e non globale: mentre un editor a schermo
 * intero tiene la console 2 in raw, la shell della console 1 deve
 * continuare a ricevere righe intere con l'eco e il Backspace.
 *
 * Il cambio di modalità BUTTA VIA la riga in costruzione e il type-ahead
 * accumulato di quella console: sono testo raccolto con regole che non
 * valgono più. */
#define KBD_MSG_SETMODE     3u

typedef struct {
    unsigned int modo;      /* KBD_MODE_COOKED o KBD_MODE_RAW */
    unsigned int console;
} KbdSetMode;

/* client -> kbd: "dammi il prossimo tasto".
 * Payload: uint32_t con la console del richiedente (assente = 0).
 * Valida solo in raw: in cooked il driver risponde con un rifiuto
 * silenzioso (nessun messaggio) perché non ha eventi da consegnare. */
#define KBD_MSG_READKEY     4u

/* kbd -> client: un evento tasto. Payload: uint32_t, codificato come
 * descritto sotto. Emesso solo su richiesta (una READKEY, un KEY). */
#define KBD_MSG_KEY         5u

#define KBD_MODE_COOKED     0u
#define KBD_MODE_RAW        1u

/* =============================================================================
 * DISPOSIZIONE DELLA TASTIERA
 *
 * client -> kbd: KBD_MSG_SETMAP con il nome ("it", "fr", ...) come stringa
 * dentro KbdSetMap. Risposta: KBD_MSG_MAPINFO con quella attiva.
 *
 * client -> kbd: KBD_MSG_GETMAP senza payload, per sapere e basta.
 * Risposta: KBD_MSG_MAPINFO, dove `n` e' quante ce ne sono e `elenco`
 * le contiene tutte separate da uno spazio.
 *
 * ! SI CAMBIA A CALDO, e non e' un vezzo. La disposizione si sceglie in
 * kernel.cfg, ma chi si accorge di averla sbagliata se ne accorge
 * DIGITANDO — e a quel punto deve poterla correggere senza riavviare, con
 * una tastiera che nel frattempo scrive i caratteri sbagliati. `keymap it`
 * si compone di caratteri che stanno nello stesso posto su tutte le
 * disposizioni latine, apposta.
 * ============================================================================= */
#define KBD_MSG_SETMAP      6u
#define KBD_MSG_GETMAP      7u
#define KBD_MSG_MAPINFO     8u

#define KBD_MAP_NOME_MAX    8
#define KBD_MAP_ELENCO_MAX  128

typedef struct {
    char nome[KBD_MAP_NOME_MAX];
} KbdSetMap;

typedef struct {
    int  esito;                             /* 0 = fatto, <0 = -errno */
    char attiva[KBD_MAP_NOME_MAX];
    char descrizione[40];
    unsigned int n;                         /* quante ne conosce */
    char elenco[KBD_MAP_ELENCO_MAX];        /* "us it fr de es uk" */
} KbdMapInfo;

/* =============================================================================
 * Codifica di un evento tasto (uint32_t)
 *
 *   bit  0..15   codice base: un carattere ASCII (1..127) oppure uno dei
 *                KBD_K_* qui sotto, tutti >= 0x100 per non poterlo mai
 *                confondere con un carattere
 *   bit 16..18   modificatori premuti NELL'ISTANTE del tasto
 *
 * Il Ctrl NON viene applicato al carattere come faceva la modalità
 * cooked (che trasforma Ctrl+A in 0x01): là era l'unico modo di far
 * passare la combinazione dentro un flusso di testo, qui i modificatori
 * hanno un posto loro. Ctrl+A arriva quindi come 'a' | KBD_MOD_CTRL, e
 * il programma può distinguerlo da un Ctrl+Q qualsiasi senza tabelle.
 * ============================================================================= */
#define KBD_KEY_MASK        0x0000FFFFu
#define KBD_MOD_SHIFT       0x00010000u
#define KBD_MOD_CTRL        0x00020000u
#define KBD_MOD_ALT         0x00040000u

#define KBD_K_UP            0x0100u
#define KBD_K_DOWN          0x0101u
#define KBD_K_LEFT          0x0102u
#define KBD_K_RIGHT         0x0103u
#define KBD_K_HOME          0x0104u
#define KBD_K_END           0x0105u
#define KBD_K_PGUP          0x0106u
#define KBD_K_PGDN          0x0107u
#define KBD_K_INS           0x0108u
#define KBD_K_DEL           0x0109u
#define KBD_K_WIN           0x010Au     /* il tasto Windows, sinistro o destro (9 ottobre 2026) */
/* A character with no CP437 byte (the euro, kbd.drv 0.007 with the Unicode
 * keymaps): which one is only in the long event, KbdTasto.unicode. Only
 * long readers get it; an old reader never does, like a code 0. */
#define KBD_K_UNICODE       0x010Bu
/* Stamp / Print Screen (E0 37), and Alt+Stamp, which the keyboard itself
 * sends as the single scancode 54 (SysRq). */
#define KBD_K_STAMP         0x010Cu

/* F1..F12 consecutivi: KBD_K_F(1) .. KBD_K_F(12) */
#define KBD_K_F1            0x0110u
#define KBD_K_F(n)          (KBD_K_F1 + (unsigned)(n) - 1u)
#define KBD_K_F12           KBD_K_F(12)

/* =============================================================================
 * THE LONG KEY EVENT (kbd.drv 0.007, 30 October 2026, voce 42 point 2)
 *
 * The uint32 above says which key was PRESSED, and nothing else: no release,
 * no repeat, no AltGr or Windows key as modifiers, no Caps Lock or Num Lock
 * state, and accented letters as CP437 bytes. A game wants to know how long
 * a key is held, GTK and SDL want the physical key and the Unicode character
 * apart. So a raw reader can ask for more:
 *
 *   client -> kbd: KBD_MSG_READKEY with a KbdLeggiTasto (8 bytes) and
 *                  versione >= KBD_TASTI_V2
 *   kbd -> client: KBD_MSG_KEY with a KbdTasto (16 bytes)
 *
 * ! THE OLD REQUEST GETS THE OLD ANSWER. A READKEY of 4 bytes (or with
 * versione 0) is answered with the uint32, presses only, exactly as before:
 * releases and modifier-only events are skipped for that reader. And the
 * first word of a KbdTasto IS the old uint32, so a client that reads only 4
 * bytes of the long answer still reads the right key. Who receives it tells
 * the two apart by the length of the message.
 * ============================================================================= */
#define KBD_TASTI_V2        2u

typedef struct {
    unsigned int console;
    unsigned int versione;      /* KBD_TASTI_V2 for the long event */
} KbdLeggiTasto;

typedef struct {
    /* The old event: base code | KBD_MOD_SHIFT/CTRL/ALT. 0 when the key
     * types nothing and has no KBD_K_* (a modifier, Caps Lock...);
     * KBD_K_UNICODE when it types a character CP437 does not have (the
     * euro). For a release, what the press gave. */
    unsigned int codice;
    /* The character the key types, as a Unicode code point (the keymaps
     * are Unicode, keymaps.h): 0 for keys that type nothing printable
     * (Enter, Tab, Esc, Backspace, arrows, modifiers). */
    unsigned int unicode;
    /* The physical key: scancode set 1 without the release bit, plus
     * KBD_FISICO_E0 when it came after the 0xE0 prefix. It does not depend
     * on the keymap: the same key is the same number on every layout. */
    unsigned int fisico;
    /* KBD_MOD_* (all of them, the ones below too) at the moment of the
     * event, and KBD_EV_* */
    unsigned int stato;
} KbdTasto;

#define KBD_FISICO_E0       0x0100u

/* Modifiers only the long event carries (in KbdTasto.stato, never in the
 * old uint32: an old program comparing the whole word keeps working). */
#define KBD_MOD_ALTGR       0x00080000u     /* right Alt */
#define KBD_MOD_SUPER       0x00100000u     /* a Windows key held */
#define KBD_MOD_CAPS        0x00200000u     /* Caps Lock is on */
#define KBD_MOD_NUM         0x00400000u     /* Num Lock is on */
#define KBD_MOD_TUTTI       0x007F0000u

#define KBD_EV_RILASCIO     0x01000000u     /* the key went up */
#define KBD_EV_RIPETUTO     0x02000000u     /* a press while it was already
                                             * down: the typematic repeat */

/* =============================================================================
 * IL MOUSE PS/2, E PERCHE' STA QUI DENTRO
 *
 * ! NON E' UN SECONDO DRIVER, E NON PUO' ESSERLO. Il mouse PS/2 non ha porte
 * sue: e' la SECONDA PORTA dello stesso 8042 della tastiera, e i suoi byte
 * escono dallo stesso registro 0x60. Chi legge 0x60 consuma il byte per
 * tutti — quindi due processi che leggono quella porta si rubano i byte a
 * vicenda, e il guasto sarebbe una tastiera che ogni tanto perde un tasto
 * quando si muove il mouse. Un controller, un driver.
 *
 * (La stessa cosa NON vale per un mouse seriale o USB: quelli sono hardware
 * separato e avranno driver separati. E' allora che servira' un servizio che
 * unifichi le sorgenti — non adesso.)
 *
 * Modello: SI CHIEDE, non si riceve. Come per la tastiera.
 *
 *   client                              kbd (/dev/kbd.drv)
 *     |  MOUSE_MSG_LEGGI (attendi)       |
 *     |--------------------------------->|
 *     |         MOUSE_MSG_STATO          |
 *     |<---------------------------------|  spostamento ACCUMULATO e bottoni
 *
 * ! LO SPOSTAMENTO SI ACCUMULA E SI AZZERA LEGGENDO, e non e' una comodita':
 * la mailbox IPC e' profonda QUATTRO messaggi. Un mouse che manda un evento
 * per movimento la riempirebbe in un decimo di secondo, e da li' in poi gli
 * eventi si perderebbero — cioe' il puntatore si fermerebbe mentre il mouse
 * si muove. Sommando, un client lento riceve MENO messaggi ma lo spostamento
 * GIUSTO, che per un puntatore e' esattamente la cosa che conta.
 *
 * ! LA Y E' POSITIVA VERSO IL BASSO, come lo schermo. Il PS/2 la manda al
 * contrario — positiva verso l'alto, come un piano cartesiano — e il driver
 * la gira UNA volta qui, invece che in ogni client. Un client che se lo
 * dimenticasse avrebbe un puntatore che va su quando il mouse va giu', e non
 * lo scoprirebbe leggendo il proprio codice.
 * ============================================================================= */

/* client -> kbd: "dammi lo stato del mouse". Payload: MouseLeggi, oppure
 * vuoto (equivale ad attendi = 0). */
#define MOUSE_MSG_LEGGI     8u

typedef struct {
    /* 0 = rispondi subito con quello che c'e' (anche niente).
     * 1 = rispondi solo quando qualcosa e' cambiato. */
    unsigned int attendi;
} MouseLeggi;

/* kbd -> client: lo stato. */
#define MOUSE_MSG_STATO     9u

/* Bottoni, come li manda il PS/2 nel primo byte del pacchetto. */
#define MOUSE_BTN_SIN       0x01u
#define MOUSE_BTN_DES       0x02u
#define MOUSE_BTN_CEN       0x04u

typedef struct {
    int          dx;        /* accumulato dall'ultima lettura */
    int          dy;        /* POSITIVO VERSO IL BASSO, vedi sopra */
    unsigned int bottoni;   /* MOUSE_BTN_*, stato ATTUALE (non un cambiamento) */
    unsigned int presente;  /* 0 = nessun mouse PS/2 risponde */
    /* ! I PACCHETTI PERSI SI CONTANO E SI DICONO. Un pacchetto fuori
     * sincronia si scarta — non c'e' altro da fare — ma tacerlo vorrebbe dire
     * un puntatore che ogni tanto salta senza che niente lo spieghi. */
    unsigned int persi;
    /* ! LA ROTELLA, IN FONDO E NON IN MEZZO (28 settembre 2026): scatti
     * accumulati, POSITIVI VERSO CHI USA IL MOUSE — cioe' «la pagina va giu'»,
     * come dy. In fondo, perche' chi riceve controlla `len >= sizeof`: un
     * client vecchio legge i primi cinque campi e ignora questo, e un client
     * nuovo davanti a un driver vecchio (messaggio piu' corto) lo considera
     * zero. Un driver senza rotella (seriale, USB in modo boot) manda 0. */
    int          dz;
    /* ! E I MODIFICATORI DELLA TASTIERA (29 settembre 2026, @LISTA-MULTI):
     * KBD_MOD_SHIFT, _CTRL, _ALT, com'erano quando il mouse e' cambiato. Il
     * PS/2 li sa perche' tastiera e mouse sono lo stesso driver; Ctrl+clic e
     * Shift+clic scelgono piu' righe di una lista. In fondo, per la stessa
     * ragione di dz. Un driver senza tastiera manda 0. */
    unsigned int modificatori;
} MouseStato;

/* Quanto e' lungo un MouseStato senza la rotella: i driver di prima del 28
 * settembre 2026 mandano questo. */
#define MOUSE_STATO_VECCHIO  (5u * 4u)

/* =============================================================================
 * DOVE SI TROVA IL MOUSE — un posto solo per la regola
 *
 * Ci sono due sorgenti possibili, e parlano lo stesso protocollo:
 *
 *   servizio "mouse"   un driver dedicato: mouseser.drv (seriale), e domani
 *                      quello USB. E' hardware separato, quindi ha un
 *                      processo suo e un nome suo.
 *   servizio "kbd"     il mouse PS/2, che sta dentro il driver della tastiera
 *                      perche' condivide con lei il controller 8042.
 *
 * ! SI CERCA PRIMA QUELLO DEDICATO. Se c'e' un driver che fa SOLO il mouse
 * vuol dire che qualcuno l'ha avviato apposta, e quella e' la scelta piu'
 * recente di chi usa la macchina. Il PS/2 c'e' sempre, quindi vincerebbe
 * sempre se lo si guardasse per primo.
 *
 * La regola sta qui e non nei client perche' i client saranno piu' di uno —
 * /bin/mouse oggi, il server a finestre domani — e una regola scritta due
 * volte e' una regola che diverge.
 * ============================================================================= */
#define MOUSE_SERVICE_NAME  "mouse"

/* =============================================================================
 * SCANCODE DA UN'ALTRA SORGENTE — la tastiera USB
 *
 * client -> kbd: uno o piu' byte di scancode SET 1, esattamente come li
 * manderebbe l'8042, prefisso 0xE0 compreso. Payload: i byte, len = quanti.
 *
 * ! E' COSI' CHE LA TASTIERA USB ENTRA NEL SISTEMA, e la scelta e' il punto
 * piu' importante di tutto il lavoro sull'USB. Un driver USB che registrasse
 * il servizio "kbd" per conto suo dovrebbe rifare le mappe di tastiera,
 * l'editing di riga, il modo raw, l'eco e la commutazione con Alt+Fn: e'
 * meta' di kbd.c, cioe' la meta' sottile. Traducendo invece in scancode, TUTTO
 * quello continua a funzionare senza sapere che esiste l'USB.
 *
 * E' anche quello che fa il firmware di una scheda madre quando emula il
 * legacy — solo che qui si vede, invece di succedere di nascosto in SMM.
 *
 * ! CHIUNQUE PUO' INIETTARE TASTI, e va detto. Non c'e' modo per un servizio
 * ring 3 di sapere se chi gli scrive e' un driver: il varco `*.drv` lo
 * conosce il kernel, non l'IPC. Su un sistema senza proprietari dei file
 * questo e' coerente con tutto il resto — ma e' un fatto, non una svista.
 * ============================================================================= */
#define KBD_MSG_SCANCODE    10u

#endif /* KBD_PROTO_H */
