/* =============================================================================
 * drivers/kbd/kbd.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Driver tastiera PS/2 di EX-OS (/dev/kbd.drv) — PROCESSO RING3.
 *
 * Primo driver della migrazione a userspace. Fino a luglio 2026 questo
 * file era un modulo ELF ET_DYN mappato nello spazio del KERNEL da
 * drvmgr.c/dynlink.c: usava port_inb/port_outb diretti e chiamava
 * simboli del kernel (klog, irq_register_handler, sched_unblock) per
 * linkage diretto. Girava quindi in ring0 a tutti gli effetti: un suo
 * bug poteva corrompere il kernel.
 *
 * Ora è un normale eseguibile ET_EXEC statico, identico nello schema a
 * /bin/ls (start.S + libc, vedi Makefile), caricato al PASSO 14b di
 * kernel_main come processo ring3 con la propria page directory. Non
 * esegue nessuna istruzione privilegiata: tutto l'hardware passa dal
 * kernel, che fa da mediatore e da guardia.
 *
 *   port_inb/port_outb   ->  ioport_in/ioport_out  (SYS_IOPORT_IN/OUT),
 *                            consentite solo dentro il range dichiarato
 *                            una volta con ioport_bind()
 *   irq_register_handler ->  irq_bind(1) (SYS_IRQ_BIND): da quel momento
 *                            ogni IRQ1 arriva come messaggio IPC nella
 *                            mailbox di questo processo
 *   sched_unblock(pid)   ->  ipc_send() al client in attesa
 *   klog()               ->  printf() su stdout (fd 1 = TTY del kernel)
 *
 * Conseguenza di progetto importante: NON esiste più un "handler IRQ1"
 * che gira in contesto interrupt. C'è un solo flusso di esecuzione — il
 * loop di servizio in main() — che alterna il consumo degli scancode e
 * la risposta ai client. Tutte le race del vecchio modello (buffer
 * condiviso fra handler e contesto processo, lost wakeup, necessità di
 * `volatile`) semplicemente non esistono più: nessuna variabile di
 * questo file è toccata da due contesti diversi.
 *
 * Line discipline: resta qui, non nel kernel. Il driver accumula la riga
 * in g_line, gestisce Backspace, fa l'eco a video con write(1, ...) e
 * consegna la riga al client solo su Invio. È la stessa semantica
 * "cooked" che il TTY in-kernel implementava da solo, spostata di lato
 * senza cambiarla — vedi drivers/tty/tty.c per il perché l'eco e il
 * Backspace vanno gestiti PRIMA della consegna e non dopo.
 * ============================================================================= */

#include "libc.h"
#include "kbd_proto.h"

/* =============================================================================
 * Porte KBC (Keyboard Controller 8042)
 *
 * Range rivendicato con ioport_bind(): 0x60..0x64. Il kernel rifiuta con
 * -EPERM qualunque ioport_in/out fuori da qui, quindi un bug in questo
 * file non può toccare il PIC, il PIT o il floppy.
 * ============================================================================= */
#define KBC_DATA    0x60    /* Data port (R/W) */
#define KBC_STATUS  0x64    /* Status register (R) */
#define KBC_CMD     0x64    /* Command register (W) */
#define KBC_PORT_BASE   KBC_DATA
#define KBC_PORT_COUNT  5   /* 0x60,0x61,0x62,0x63,0x64 */

/* Bit Status Register */
#define KBC_OBF     0x01    /* Output Buffer Full — dato disponibile in 0x60 */
#define KBC_IBF     0x02    /* Input Buffer Full — controller occupato */
#define KBC_AUX     0x20    /* Il byte in 0x60 viene dalla seconda porta (mouse) */

/* Comandi KBC */
#define KBC_CMD_SELF_TEST   0xAA    /* Self test */
#define KBC_CMD_KBD_ENABLE  0xAE    /* Abilita interfaccia tastiera */
#define KBC_CMD_READ_CFG    0x20    /* Leggi il configuration byte */
#define KBC_CMD_WRITE_CFG   0x60    /* Scrivi il configuration byte */
#define KBC_CMD_SET_LEDS    0xED    /* Imposta LED (inviato alla tastiera via 0x60) */
#define KBC_CMD_ENABLE_SCAN 0xF4    /* Abilita scansione */

/* Bit del configuration byte dell'8042 */
#define KBC_CFG_KBD_INT     0x01    /* 1 = il KBC alza IRQ1 quando arriva un byte */
#define KBC_CFG_KBD_CLOCK   0x10    /* 1 = clock della tastiera DISABILITATO */
#define KBC_CFG_TRANSLATE   0x40    /* 1 = traduci gli scancode in set 1 */

/* Configurazione di ripiego se la lettura del byte corrente fallisce:
 * IRQ1 attivo, system flag, traduzione in set 1. Il resto a zero. */
#define KBC_CFG_FALLBACK    0x45

/* --- La seconda porta PS/2: il mouse. Vedi kbd_proto.h per il perche' sta
 * dentro questo driver e non in uno suo. --------------------------------- */
#define KBC_CMD_AUX_ENABLE  0xA8    /* abilita la seconda porta */
/* ! E LA SI SPEGNE QUANDO IL MOUSE NON C'E'. Le due porte condividono un solo
 * buffer di uscita: un byte arrivato da una porta che nessuno ascolta lo tiene
 * pieno, e finche' e' pieno il controller non consegna piu' niente dalla
 * tastiera. Vedi il blocco in main(). */
#define KBC_CMD_AUX_DISABLE 0xA7    /* disabilita la seconda porta */
#define KBC_CMD_AUX_SCRIVI  0xD4    /* il byte dopo va AL MOUSE, non al KBC */
#define KBC_CFG_AUX_INT     0x02    /* 1 = il KBC alza IRQ12 per la seconda porta */
#define KBC_CFG_AUX_CLOCK   0x20    /* 1 = clock della seconda porta DISABILITATO */

#define MOUSE_IRQ           12
#define MOUSE_CMD_RESET     0xFF
#define MOUSE_CMD_DEFAULTS  0xF6
#define MOUSE_CMD_REPORT_ON 0xF4
#define MOUSE_ACK           0xFA

/* IRQ della tastiera PS/2 */
#define KBD_IRQ     1

/* Le costanti di attesa stanno più sotto, insieme a kbc_wait_read_ms().
 * Qui c'era KBC_POLL_MAX=2000, un limite a CONTEGGIO DI ITERAZIONI, con
 * la motivazione "il KBC risponde in decine di microsecondi": vera per un
 * registro, falsa per il self-test 0xAA. Vedi il commento là. */

/* =============================================================================
 * Disposizione della tastiera
 *
 * Le tabelle stanno in keymaps.h, una per disposizione. Qui si tiene solo
 * QUALE e' attiva: il resto del driver indicizza sempre allo stesso modo,
 * perche' l'indice e' il tasto fisico e quello non cambia.
 *
 * ! SI PARTE DA `us` E NON DA NIENTE. Se la voce in kernel.cfg manca o
 * nomina una disposizione sconosciuta, la tastiera deve comunque scrivere:
 * una tastiera muta perche' la configurazione ha un refuso e' un sistema
 * che non si puo' nemmeno usare per correggere quel refuso.
 * ============================================================================= */
#include "keymaps.h"

/* +0.001 a ogni modifica: `kbd.drv -version` la stampa. Vedi
 * EX_VERSIONE in libc.h. */
EX_VERSIONE("kbd.drv", "0.018");   /* 0.018: what is typed early is kept (listabug K15); 0.017: naps that last what they say (voce 179 J); 0.016: a board without the 8042 (voce 192) */
/* 0.015: the Linux console's K_MEDIUMRAW and K_RAW, KDGKBENT, KDGETLED, one mouse sum and wait per reader (voce 173, FreeBASIC's MULTIKEY and gpm) */
/* 0.014: Ctrl+] [ \ 6 - Spazio in termios byte mode, by the key's place (voce 167, telnet) */

static const Keymap *g_map = &g_keymaps[0];   /* us */


static int keymap_scegli(const char *nome)
{
    int i;

    if (nome == NULL || nome[0] == '\0') return -1;

    for (i = 0; i < KEYMAP_N; i++) {
        const char *a = g_keymaps[i].nome, *b = nome;

        while (*a && *b) {
            char x = *a, y = *b;

            if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
            if (x != y) break;
            a++; b++;
        }
        if (*a == '\0' && (*b == '\0' || *b == '\n' || *b == ' ')) {
            g_map = &g_keymaps[i];
            return i;
        }
    }
    return -1;
}

/* =============================================================================
 * Stato del driver
 *
 * Niente `volatile` e niente sezioni critiche: a differenza del vecchio
 * driver (e del TTY in-kernel) qui non esiste un handler di interrupt.
 * Ogni riga di questo file gira nell'unico thread di main().
 * ============================================================================= */

/* Modificatori. ! Shift and Ctrl are BITS, one per side (kbd.drv 0.007): 1 the
 * left key, 2 the right one. Releasing one Shift while the other is still
 * held used to switch Shift off; and the right Ctrl (e0 1d) was never seen at
 * all, it fell into the extended keys and was thrown away. Everything that
 * only asks "is it held?" still reads them as true or false. */
static unsigned char g_shift = 0;
static unsigned char g_ctrl  = 0;
static unsigned char g_alt   = 0;
static unsigned char g_altgr = 0;   /* Alt di DESTRA: e0 38 */
static unsigned char g_super = 0;   /* Windows keys, 1 left (e0 5b), 2 right (e0 5c) */
static unsigned char g_num   = 0;   /* Num Lock: the keypad types digits */
static unsigned char g_e1    = 0;   /* bytes of the Pause sequence still to skip */

/* Dallo scancode al carattere, secondo la disposizione attiva.
 *
 * ! UN PUNTO SOLO PER LE DUE MODALITA'. Cooked e raw traducono lo stesso
 * tasto e devono ottenere lo stesso carattere: due copie di questa
 * funzione darebbero un editor a schermo intero che scrive le graffe e una
 * shell che non le scrive, o il contrario — e nessuno dei due sintomi
 * suggerirebbe la causa.
 *
 * ! L'ORDINE DELLE TABELLE NON E' ARBITRARIO: si prova la piu' specifica
 * per prima, AltGr+Shift, poi AltGr, poi Shift, poi il tasto nudo. Una
 * casella vuota nella tabella specifica NON e' un tasto muto: e' «qui non
 * c'e' niente di speciale», e si ricade su quella sotto. Senza, AltGr+A
 * smetterebbe di scrivere una A. */
static unsigned traduci(unsigned char sc)
{
    unsigned a = 0;

    if (sc >= KEYMAP_N_TASTI) return 0;

    if (g_altgr && g_shift) a = g_map->altgr_sh[sc];
    if (!a && g_altgr)      a = g_map->altgr[sc];
    if (!a && g_shift)      a = g_map->shift[sc];
    if (!a && !g_altgr)     a = g_map->normale[sc];

    /* Il tasto in piu' delle tastiere a 102 tasti, che nelle tabelle non
     * c'e' perche' sta fuori dalle righe: vedi keymaps.h. */
    if (!a && sc == KEYMAP_TASTO_102)
        a = keymap_102(g_map, g_shift, g_altgr);

    return a;
}

static unsigned char g_caps  = 0;
static unsigned char g_e0    = 0;   /* prefisso tasto esteso 0xE0 */
static unsigned char g_leds  = 0;   /* bit0=Scroll, bit1=Num, bit2=Caps */

/* =============================================================================
 * Stato di input, UNO PER CONSOLE
 *
 * Con le console virtuali il driver non serve più "la console": ne
 * serve quattro, di cui una sola in primo piano. Tutto ciò che riguarda
 * il testo digitato — la riga in costruzione, il type-ahead, chi sta
 * aspettando, la modalità — appartiene a una console precisa, e tenerlo
 * in variabili globali significherebbe che la shell della console 2
 * riceve i tasti battuti sulla console 1.
 *
 * Restano globali soltanto i modificatori (Shift, Ctrl, Alt, CapsLock):
 * quelli sono stato FISICO della tastiera, non input accumulato, e la
 * tastiera è una sola.
 * ============================================================================= */
#define KBD_RING_SIZE   512     /* type-ahead per console, in byte */
/* ! 64 AND NOT 32 FROM kbd.drv 0.007: the ring holds releases and modifiers
 * too now, twice the events for the same typing. */
#define KBD_KEYRING_SIZE 64     /* eventi tasto in coda, per console */

typedef struct {
    /* Riga in costruzione (line discipline "cooked") */
    /* ! THE LINE GROWS UP TO KBD_RIGA_MAX (kbd.drv, 21 November 2026): it
     * starts in line_base and is malloc'd larger when full (riga_posto);
     * vis goes with it. It was KBD_LINE_MAX, one message. */
    char          line_base[KBD_LINE_MAX];
    unsigned char vis_base[KBD_LINE_MAX];
    char         *line;
    unsigned char *vis;
    unsigned      line_posti;
    unsigned line_len;

    /* Per ogni carattere del buffer: l'abbiamo disegnato o no?
     *
     * ! NON SI PUO' RICAVARE DAL CARATTERE. Le frecce entrano nella riga
     * come sequenza ANSI "ESC [ A": due dei tre byte sono stampabili, e
     * nessuno dei tre e' stato ecoato. Chiederlo al carattere darebbe due
     * colonne da cancellare che non esistono — di nuovo il prompt. */

    /* =====================================================================
     * QUANTE COLONNE DI SCHERMO ABBIAMO DAVVERO DISEGNATO PER QUESTA RIGA
     *
     * ! NON E' line_len, E CONFONDERLE MANGIA IL PROMPT.
     *
     * Un carattere di controllo — ESC, Ctrl+lettera — entra nel buffer di
     * riga ma NON viene ecoato (lo si spiega piu' sotto). Il Backspace
     * lavorava su line_len ed emetteva "\b \b" per ognuno: due ESC
     * battuti per sbaglio, due Backspace, e i due caratteri cancellati
     * erano gli ultimi del PROMPT, che non appartiene a noi.
     *
     * E' successo davvero, ed e' visibile nel registro seriale: al prompt
     * di textline restava "^H ^H^H ^H" e l'asterisco spariva.
     *
     * Con questo contatore il Backspace cancella una colonna solo se
     * quella colonna l'abbiamo scritta noi. Il prompt e' fuori portata
     * per costruzione, non per un controllo in piu'.
     * ===================================================================== */
    unsigned line_col;

    /* Ring delle righe già completate ma non ancora richieste da nessuno
     * (type-ahead: l'utente digita mentre il client sta ancora eseguendo
     * il comando precedente). Contiene i byte delle righe, '\n' incluso;
     * rlines conta quanti '\n' ci sono, cioè quante righe complete sono
     * disponibili. */
    char     ring_base[KBD_RING_SIZE];
    char    *ring;              /* ring_base, or larger for a long line */
    unsigned rposti;
    unsigned rhead, rtail, rcount, rlines;

    /* Client in attesa di una RIGA (0 = nessuno) */
    unsigned reader_pid;
    unsigned reader_max;
    unsigned reader_subito;     /* KBD_T_SUBITO: answer even with nothing */

    /* =====================================================================
     * THE TERMIOS OF THIS CONSOLE (kernel 0.279), as far as it concerns the
     * line discipline: KBD_T_* bits and VMIN. 0 is the old behaviour, a line
     * with echo. With KBD_T_BYTE every key goes to the ring as soon as it is
     * typed — the line buffer stays empty, Backspace is a byte like any
     * other — and a reader is served when VMIN bytes are there. The kernel
     * sends it with every read and at every tcsetattr (KBD_MSG_SETTERM).
     * ===================================================================== */
    unsigned term;
    unsigned tmin;

    /* =====================================================================
     * Modalità raw — vedi il commento esteso in kbd_proto.h
     *
     * Le due modalità condividono la traduzione degli scancode fino ai
     * modificatori, poi divergono del tutto: in cooked il risultato è un
     * carattere che entra in line (con eco e Backspace), in raw è un
     * evento che entra in keys così com'è.
     *
     * Il ring degli eventi è piccolo di proposito. Il type-ahead di una
     * console a righe ha senso — si digita il comando successivo mentre
     * il precedente lavora — mentre trentadue tasti accumulati davanti a
     * un editor che non li ha ancora letti sono già una raffica che
     * l'utente non ha voluto: meglio perderne la coda che ripeterla a
     * schermo dopo secondi. Serve solo a coprire la finestra fra un
     * READKEY e il successivo.
     * ===================================================================== */
    unsigned char raw;
    KbdTasto keys[KBD_KEYRING_SIZE];    /* the long event: see kbd_proto.h */
    unsigned khead, ktail, kcount;

    /* Client in attesa di un TASTO. Distinto da reader_pid: sono due
     * protocolli diversi e tenerli separati evita di consegnare una riga
     * a chi aveva chiesto un tasto. */
    unsigned keyreader_pid;
    unsigned keyreader_v2;      /* it asked for KbdTasto (KBD_TASTI_V2) */
} ConsoleIn;

static ConsoleIn g_c[KBD_N_CONSOLE];

/* Console in primo piano. È la sola che riceve i tasti: le altre hanno
 * i propri lettori in attesa, fermi finché non tornano davanti. */
static unsigned g_attiva = 0;

/* =============================================================================
 * Eco a video — sulla console di chi sta digitando, non su quella del
 * driver.
 *
 * Prima era una write(1, ...), che finiva sullo stdout del processo kbd
 * — cioè sulla console 0. Con una console sola coincidevano; con
 * quattro, l'eco dei tasti battuti sulla console 2 sarebbe comparso
 * sulla 0, e la 2 sarebbe rimasta muta mentre l'utente digitava.
 *
 * console_write() e' la syscall che esiste apposta per questo caso:
 * scrivere su una console che non e' la propria. Vedi SYS_CONSOLE_WRITE
 * in kernel/include/syscall.h.
 * ============================================================================= */
static void echo(const char *s, unsigned n)
{
    console_write(g_attiva, s, n);
}

/* =============================================================================
 * CTRL+ALT+CANC ON A TEXT CONSOLE (@TASTI-SISTEMA, 26 September 2026)
 *
 * On every PC since 1981 it means «restart». Here: the first press says what
 * the second will do; a second press within CAC_FINESTRA ms restarts.
 *
 * ! IT IS THE DRIVER THAT DOES IT, NOT A SERVICE, and that is the point of
 * the key: it must work when what is in front no longer answers. A service
 * that is stuck would make the key useless in the one case it exists for.
 *
 * ! WHEN THE GRAPHICS IS ON SCREEN THE KEY GOES TO THE WINDOW SERVER, which
 * asks in a window (restart, leave the session, shut down) and restarts by
 * itself at the second press. Returns 1 when the key was used here.
 * ============================================================================= */
#define CAC_FINESTRA 5000u
static unsigned g_cac_ultimo = 0;

static void echo(const char *s, unsigned n);

static int ctrl_alt_canc(void)
{
    static const char avviso[] =
        "\r\n[Ctrl+Alt+Canc: premilo di nuovo entro 5 secondi e il sistema "
        "si riavvia]\r\n";
    int      graf = console_grafica(0);
    unsigned ora  = uptime_ms();

    if (graf >= 0 && (unsigned)graf == g_attiva) return 0;

    if (g_cac_ultimo && ora - g_cac_ultimo < CAC_FINESTRA) {
        log_seriale("kbd: Ctrl+Alt+Canc due volte: riavvio");
        echo("\r\n[riavvio]\r\n", 13);
        reboot(EXOS_RB_RESTART);
        return 1;                       /* refused: nothing else to do */
    }
    g_cac_ultimo = ora;
    echo(avviso, sizeof(avviso) - 1);
    return 1;
}

static void echo_char(char c)
{
    echo(&c, 1);
}

/* =============================================================================
 * CTRL+C ON A TEXT CONSOLE (@TASTI-SISTEMA, 28 September 2026)
 *
 * In cooked mode Ctrl+C is not a byte for the program: it ASKS whether to stop
 * the program that runs in the foreground of this console, and stops it only
 * on «s». Asked, not done: it was the request («una domanda, con si' e no»),
 * and a Ctrl+C typed by mistake in the middle of an installation must not
 * cost the installation.
 *
 * ! WHO IS «THE PROGRAM» THE SHELL SAYS, NOT THE DRIVER. The shell declares
 * it with pty_ctl(PTY_CTL_FG) — the child it waits for, 0 at its prompt — and
 * the kernel keeps it per console (SYS_CONSOLE_CTRLC). The console foreground
 * (SYS_CONSOLE_SETFG) would not do: at the prompt it is the shell itself, and
 * the question would offer to stop the shell.
 *
 * ! AT THE PROMPT Ctrl+C EMPTIES THE LINE, as in a window terminal (the pty),
 * and hands the shell an empty line, so the prompt comes back on a new row.
 *
 * ! IN RAW MODE IT STAYS A KEY: a full-screen program (gfedit) asked for every
 * key, Ctrl+C included, and the raw branch returns before arriving here.
 * ============================================================================= */
static void ring_put_line(ConsoleIn *c, const char *s, unsigned len);

static unsigned g_cc_pid = 0;           /* waiting for s/n about this pid */
static unsigned g_cc_console = 0;

/* The name of a process, from procinfo, without its directory; "?" if it
 * is not found. */
static void nome_processo(unsigned pid, char *out, unsigned max)
{
    static ProcInfo v[PROCINFO_MAX_BATCH];
    unsigned da = 0, i;
    int n;

    snprintf(out, max, "?");
    while ((n = procinfo(v, PROCINFO_MAX_BATCH, da)) > 0) {
        for (i = 0; i < (unsigned)n; i++)
            if (v[i].pid == pid) {
                /* The name without its directory: «textline», not
                 * «/bin/textline» — the question names a program. */
                const char *b = strrchr(v[i].name, '/');
                snprintf(out, max, "%s", b ? b + 1 : v[i].name);
                return;
            }
        da += (unsigned)n;
    }
}

static void ctrl_c(ConsoleIn *c)
{
    char t[120], nome[PROCINFO_NAME_MAX];
    int  pid = console_ctrlc(g_attiva);
    int  n;

    if (pid <= 0) {
        echo("^C\r\n", 4);
        c->line_len = 0;
        c->line_col = 0;
        ring_put_line(c, "", 0);
        return;
    }
    nome_processo((unsigned)pid, nome, sizeof(nome));
    n = snprintf(t, sizeof(t), "^C\r\n[Ctrl+C] Fermo \"%s\" (PID %d)? s/n ", nome, pid);
    echo(t, (unsigned)n);
    g_cc_pid = (unsigned)pid;
    g_cc_console = g_attiva;
}

/* The answer: any key. Returns 1 when the key was the answer. */
static int ctrl_c_risposta(char ascii)
{
    unsigned pid = g_cc_pid;

    if (!pid) return 0;
    g_cc_pid = 0;
    if (g_cc_console != g_attiva) return 0;     /* the console changed: forgotten */
    if (ascii == 's' || ascii == 'S' || ascii == 'y' || ascii == 'Y') {
        echo("s\r\n", 3);
        if (interrompi((int)pid) < 0) echo("[non si ferma: non e' piu' in esecuzione?]\r\n", 44);
        else log_seriale("kbd: Ctrl+C, programma fermato");
    } else {
        echo("n\r\n", 3);
    }
    return 1;
}

/* =============================================================================
 * eco_visibile — questo carattere occupa esattamente una colonna?
 *
 * E' l'unico posto in cui si decide che cosa finisce sullo schermo, ed e'
 * la stessa domanda che il Backspace deve rifare al contrario. Tenerla in
 * una funzione sola e' la ragione per cui le due risposte non possono
 * divergere: quando divergono, si cancella il prompt.
 *
 * ! I CARATTERI DI CONTROLLO NON SI ECOANO MA SI ACCUMULANO. ESC,
 * Ctrl+lettera e simili entrano nel buffer di riga — /bin/textline usa
 * ESC per annullare la riga in inserimento e deve riceverlo — ma la VGA
 * li renderebbe come glifi casuali della code page 437.
 *
 * ! IL TAB NON SI ECOA PIU'. Prima si', "perche' a video ha un effetto
 * sensato": vero finche' non si preme Backspace. Un tab avanza fino alla
 * prossima tabulazione, cioe' di un numero di colonne che dipende da dove
 * comincia il prompt — e questo driver la colonna assoluta non la sa.
 * Disegnare qualcosa che non si sa disfare e' precisamente il difetto che
 * questa funzione esiste per chiudere.
 * ============================================================================= */
static int eco_visibile(char c)
{
    unsigned char u = (unsigned char)c;

    /* ! ANCHE SOPRA 127, da quando ci sono le disposizioni non inglesi.
     * La `à` e' il byte 0x85 e la VGA le disegna un glifo vero, largo una
     * colonna come tutti gli altri: escluderla la renderebbe un carattere
     * invisibile dentro il comando — cioe' esattamente il difetto che
     * questa funzione esiste per chiudere. 0x7F (DEL) resta fuori: quello
     * un glifo sensato non ce l'ha. */
    return (u >= 32 && u != 127);
}

/* =============================================================================
 * Growing buffers (kbd.drv, 21 November 2026)
 *
 * The line being typed and the ring of finished lines start small, inside
 * ConsoleIn, and are malloc'd larger only when a long line needs it: the
 * line up to KBD_RIGA_MAX (a spawn, as the kernel's pty and the MAX_CMDLINE
 * of sh), the ring as large as the lines waiting in it. No memory: the key
 * is refused, as when the line was full.
 * ============================================================================= */
static void console_buffer_inizia(void)
{
    unsigned i;

    for (i = 0; i < KBD_N_CONSOLE; i++) {
        g_c[i].line       = g_c[i].line_base;
        g_c[i].vis        = g_c[i].vis_base;
        g_c[i].line_posti = KBD_LINE_MAX;
        g_c[i].ring       = g_c[i].ring_base;
        g_c[i].rposti     = KBD_RING_SIZE;
    }
}

/* room for `serve` bytes in the line */
static int riga_posto(ConsoleIn *c, unsigned serve)
{
    unsigned       posti = c->line_posti;
    char          *l;
    unsigned char *v;

    if (serve <= posti) return 1;
    if (serve > KBD_RIGA_MAX) return 0;
    while (posti < serve) posti *= 2u;
    if (posti > KBD_RIGA_MAX) posti = KBD_RIGA_MAX;
    l = (char *)malloc(posti);
    v = (unsigned char *)malloc(posti);
    if (l == NULL || v == NULL) { free(l); free(v); return 0; }
    memcpy(l, c->line, c->line_len);
    memcpy(v, c->vis, c->line_len);
    if (c->line != c->line_base) { free(c->line); free(c->vis); }
    c->line       = l;
    c->vis        = v;
    c->line_posti = posti;
    return 1;
}

static int ring_cresci(ConsoleIn *c, unsigned serve)
{
    unsigned posti = c->rposti, i;
    char    *nuovo;

    while (posti < serve) posti *= 2u;
    nuovo = (char *)malloc(posti);
    if (nuovo == NULL) return 0;
    for (i = 0; i < c->rcount; i++) nuovo[i] = c->ring[(c->rhead + i) % c->rposti];
    if (c->ring != c->ring_base) free(c->ring);
    c->ring   = nuovo;
    c->rposti = posti;
    c->rhead  = 0;
    c->rtail  = c->rcount % posti;
    return 1;
}

/* =============================================================================
 * Ring buffer delle righe complete
 * ============================================================================= */
static void ring_put_line(ConsoleIn *c, const char *s, unsigned len)
{
    unsigned i;

    /* O entra tutta la riga (terminatore compreso) o non entra affatto:
     * una riga troncata a metà resterebbe senza '\n' e g_rlines
     * mentirebbe a ring_take_line, che consumerebbe anche la riga
     * successiva credendola la stessa. Meglio perdere la riga in
     * overflow che disallineare il buffer. */
    if (len + 1 > c->rposti - c->rcount && !ring_cresci(c, c->rcount + len + 1)) return;

    for (i = 0; i < len; i++) {
        c->ring[c->rtail] = s[i];
        c->rtail = (c->rtail + 1) % c->rposti;
        c->rcount++;
    }
    c->ring[c->rtail] = '\n';
    c->rtail = (c->rtail + 1) % c->rposti;
    c->rcount++;
    c->rlines++;
}

/* Estrae la prossima riga completa, al piu' 'max' byte. Ritorna il numero
 * di byte copiati.
 * ! WHAT DOES NOT FIT WAITS FOR THE NEXT READ (kbd.drv, 21 November 2026),
 * as on every Unix: a line longer than one message (KBD_LINE_MAX) comes in
 * pieces, and the line ends with its '\n'. The bytes past `max` were
 * thrown away. */
static unsigned ring_take_line(ConsoleIn *c, char *out, unsigned max)
{
    unsigned n = 0;

    if (c->rlines == 0) return 0;

    while (c->rcount > 0 && n < max) {
        char ch = c->ring[c->rhead];
        c->rhead = (c->rhead + 1) % c->rposti;
        c->rcount--;
        out[n++] = ch;
        if (ch == '\n') { c->rlines--; break; }
    }
    return n;
}

/* Bytes for a reader in KBD_T_BYTE mode: no line, no terminator. What does
 * not fit is lost, as in ring_put_line: a key typed into a full ring. */
static void ring_put_bytes(ConsoleIn *c, const char *s, unsigned len)
{
    unsigned i;

    for (i = 0; i < len && c->rcount < c->rposti; i++) {
        c->ring[c->rtail] = s[i];
        c->rtail = (c->rtail + 1) % c->rposti;
        c->rcount++;
    }
}

static unsigned ring_take_bytes(ConsoleIn *c, char *out, unsigned max)
{
    unsigned n = 0;

    while (c->rcount > 0 && n < max) {
        out[n++] = c->ring[c->rhead];
        c->rhead = (c->rhead + 1) % c->rposti;
        c->rcount--;
    }
    return n;
}

/* Tell the kernel how many bytes a read on console n would find now, for
 * poll() (kernel 0.279): in line mode, a whole line or nothing. */
static void segnala_pronto(unsigned n)
{
    ConsoleIn *c = &g_c[n];
    unsigned   quanti;

    if (c->term & KBD_T_BYTE) quanti = c->rcount;
    else                      quanti = c->rlines ? c->rcount : 0;
    console_pronto(n, quanti);
}

/* The modes change (tcsetattr, or a read that brings different ones).
 * ! TO BYTES, THE HALF LINE IS HANDED OVER: it was typed, and a program that
 * switches mode between two keys must not lose it. BACK TO LINES, the bytes
 * nobody read are dropped: they were keys for the program that just left
 * raw mode, not the start of a command. */
static void imposta_term(unsigned n, unsigned modi, unsigned min)
{
    ConsoleIn *c = &g_c[n];
    unsigned   era = c->term;

    modi &= ~KBD_T_SUBITO;
    if (!(era & KBD_T_BYTE) && (modi & KBD_T_BYTE)) {
        ring_put_bytes(c, c->line, c->line_len);
        c->line_len = 0;
        c->line_col = 0;
    } else if ((era & KBD_T_BYTE) && !(modi & KBD_T_BYTE)) {
        c->rhead = c->rtail = c->rcount = c->rlines = 0;
    }
    /* the keys typed in one mode are not the other's (Linux flushes too) */
    if ((era ^ modi) & (KBD_T_MEDIUMRAW | KBD_T_RAW)) {
        c->rhead = c->rtail = c->rcount = c->rlines = 0;
        c->line_len = c->line_col = 0;
    }
    c->term = modi;
    c->tmin = min;
}

/* =============================================================================
 * try_serve_reader — consegna una riga al client in attesa su una
 * console, se ce n'è una pronta. Chiamata sia quando arriva una
 * richiesta (potrebbe esserci già type-ahead in coda) sia quando una
 * riga si completa (il client potrebbe essere già in attesa da prima).
 * ============================================================================= */
static void servi_lettore(unsigned n)
{
    ConsoleIn *c = &g_c[n];
    char       out[KBD_LINE_MAX];
    unsigned   max = c->reader_max;
    unsigned   len;

    if (c->reader_pid == 0) return;
    if (max > sizeof(out)) max = sizeof(out);

    if (c->term & KBD_T_BYTE) {
        unsigned serve = c->tmin ? c->tmin : 1;
        if (serve > max) serve = max;
        if (c->rcount < serve && !c->reader_subito) return;
        len = ring_take_bytes(c, out, max);
    } else {
        if (c->rlines == 0 && !c->reader_subito) return;
        len = ring_take_line(c, out, max);
    }

    if (ipc_send(c->reader_pid, KBD_MSG_LINE, out, len) < 0) {
        /* Client sparito fra la richiesta e la risposta (terminato, o
         * ucciso da un fault): la riga è persa, ma il driver resta vivo
         * e pronto per il prossimo. */
        printf("kbd: consegna a PID %u fallita, client sparito\n", c->reader_pid);
    }
    c->reader_pid = 0;
}

/* ! AFTER EVERY CHANCE TO SERVE, THE KERNEL HEARS WHAT IS LEFT, reader or
 * not: a program in poll() has no read pending, and it is exactly the one
 * that must learn that a key arrived. */
static void try_serve_reader(unsigned n)
{
    servi_lettore(n);
    segnala_pronto(n);
}

/* =============================================================================
 * Ring degli eventi tasto (modalità raw)
 * ============================================================================= */
static void key_put_ev(ConsoleIn *c, const KbdTasto *t)
{
    if (c->kcount >= KBD_KEYRING_SIZE) return;   /* raffica: si perde la coda */

    c->keys[c->ktail] = *t;
    c->ktail = (c->ktail + 1) % KBD_KEYRING_SIZE;
    c->kcount++;
}

/* CP437 bytes 0x80..0xFF as Unicode: the old code and the console take the
 * byte the VGA draws, the keymaps and the long event the character
 * (keymaps.h). */
static const unsigned short g_437[128] = {
    0x00C7,0x00FC,0x00E9,0x00E2,0x00E4,0x00E0,0x00E5,0x00E7,
    0x00EA,0x00EB,0x00E8,0x00EF,0x00EE,0x00EC,0x00C4,0x00C5,
    0x00C9,0x00E6,0x00C6,0x00F4,0x00F6,0x00F2,0x00FB,0x00F9,
    0x00FF,0x00D6,0x00DC,0x00A2,0x00A3,0x00A5,0x20A7,0x0192,
    0x00E1,0x00ED,0x00F3,0x00FA,0x00F1,0x00D1,0x00AA,0x00BA,
    0x00BF,0x2310,0x00AC,0x00BD,0x00BC,0x00A1,0x00AB,0x00BB,
    0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,
    0x2555,0x2563,0x2551,0x2557,0x255D,0x255C,0x255B,0x2510,
    0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0x255E,0x255F,
    0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0x2567,
    0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256B,
    0x256A,0x2518,0x250C,0x2588,0x2584,0x258C,0x2590,0x2580,
    0x03B1,0x00DF,0x0393,0x03C0,0x03A3,0x03C3,0x00B5,0x03C4,
    0x03A6,0x0398,0x03A9,0x03B4,0x221E,0x03C6,0x03B5,0x2229,
    0x2261,0x00B1,0x2265,0x2264,0x2320,0x2321,0x00F7,0x2248,
    0x00B0,0x2219,0x00B7,0x221A,0x207F,0x00B2,0x25A0,0x00A0
};

static unsigned kbd_unicode(unsigned codice)
{
    unsigned b = codice & KBD_KEY_MASK;

    if (b < 0x20 || b == 0x7F || b >= 0x100) return 0;
    return (b < 0x80) ? b : g_437[b - 0x80];
}

/* The CP437 byte of a keymap character, 0 = CP437 has none the console can
 * take. ! THE § IS NOT 0x15: that is Ctrl+U for the console (keymaps.h). */
static char kbd_cp437(unsigned u)
{
    unsigned i;

    if (u < 0x80) return (char)u;
    for (i = 0; i < 128; i++)
        if (g_437[i] == u) return (char)(0x80 + i);
    return 0;
}

/* All the modifiers, for the long event. */
static unsigned kbd_stato(void)
{
    unsigned m = 0;

    if (g_shift) m |= KBD_MOD_SHIFT;
    if (g_ctrl)  m |= KBD_MOD_CTRL;
    if (g_alt)   m |= KBD_MOD_ALT;
    if (g_altgr) m |= KBD_MOD_ALTGR;
    if (g_super) m |= KBD_MOD_SUPER;
    if (g_caps)  m |= KBD_MOD_CAPS;
    if (g_num)   m |= KBD_MOD_NUM;
    return m;
}

/* =============================================================================
 * WHAT EACH PHYSICAL KEY GAVE WHEN IT WENT DOWN (kbd.drv 0.007)
 *
 * ! A RELEASE SAYS THE SAME KEY AS ITS PRESS, not what the key would type
 * now: press 'a', press Shift, release 'a' - the release is of 'a', not of
 * 'A'. And a key that is already down and is pressed again is the typematic
 * repeat. Indexed by fisico (scancode + KBD_FISICO_E0): 512 entries.
 *
 * ! A RELEASE WHOSE PRESS NOBODY RECEIVED IS NOT SENT: the Alt+Fn that
 * switched console, the Ctrl+Alt+Canc taken by the driver, a key held while
 * the program started. The program would see a key going up that never went
 * down.
 * ============================================================================= */
static struct { unsigned codice, unicode; unsigned char giu; } g_fis[2 * KBD_FISICO_E0];

static unsigned fisico_di(unsigned char sc, unsigned char esteso)
{
    return (unsigned)(sc & 0x7F) | (esteso ? KBD_FISICO_E0 : 0u);
}

/* A press in raw mode: the old code (0 = types nothing), the character
 * (Unicode, 0 = none) and the key. */
static void tasto_giu_u(ConsoleIn *c, unsigned codice, unsigned unicode,
                        unsigned fisico)
{
    KbdTasto t;

    t.codice  = codice;
    t.unicode = unicode;
    t.fisico  = fisico;
    t.stato   = kbd_stato();
    if (g_fis[fisico].giu) t.stato |= KBD_EV_RIPETUTO;
    g_fis[fisico].giu     = 1;
    g_fis[fisico].codice  = t.codice;
    g_fis[fisico].unicode = t.unicode;
    key_put_ev(c, &t);
}

/* The same, with the character of the old code. */
static void tasto_giu(ConsoleIn *c, unsigned codice, unsigned fisico)
{
    tasto_giu_u(c, codice, kbd_unicode(codice), fisico);
}

static void tasto_su(unsigned fisico)
{
    KbdTasto t;

    if (!g_fis[fisico].giu) return;
    g_fis[fisico].giu = 0;
    if (!g_c[g_attiva].raw) return;

    t.codice  = g_fis[fisico].codice;
    t.unicode = g_fis[fisico].unicode;
    t.fisico  = fisico;
    t.stato   = kbd_stato() | KBD_EV_RILASCIO;
    key_put_ev(&g_c[g_attiva], &t);
}

/* A modifier or a lock went down: an event for the long readers only. */
static void tasto_mod(unsigned char sc, unsigned char esteso)
{
    if (g_c[g_attiva].raw) tasto_giu(&g_c[g_attiva], 0, fisico_di(sc, esteso));
}

/* =============================================================================
 * try_serve_keyreader — gemello di try_serve_reader per la modalità raw.
 *
 * Il fallimento della consegna qui vale più che nel caso a righe: se il
 * programma a schermo intero è morto senza rimettere la console in
 * cooked, questo è il momento in cui ce ne accorgiamo, ed è l'ultimo
 * utile per non lasciare quella console muta. Vedi kbd_proto.h.
 * ============================================================================= */
static void kbd_set_mode(unsigned n, unsigned mode);

static void try_serve_keyreader(unsigned n)
{
    ConsoleIn *c = &g_c[n];
    KbdTasto   t;
    int        r;

    if (c->keyreader_pid == 0) return;

    /* ! THE OLD READER ONLY GETS PRESSES THAT MEAN A KEY, as before: the
     * releases, the modifier-only events and KBD_K_UNICODE (a character it
     * has no byte for) are skipped for it. */
    for (;;) {
        char prima;

        if (ring_take_bytes(c, &prima, 1) == 1) {       /* typed before raw mode */
            if (prima == '\n' && c->rlines > 0) c->rlines--;
            memset(&t, 0, sizeof(t));
            t.codice  = (unsigned char)prima;
            t.unicode = kbd_unicode(t.codice);
            break;
        }
        if (c->kcount == 0) return;
        t = c->keys[c->khead];
        c->khead = (c->khead + 1) % KBD_KEYRING_SIZE;
        c->kcount--;
        if (c->keyreader_v2) break;
        if (t.codice != 0 && (t.codice & KBD_KEY_MASK) != KBD_K_UNICODE &&
            !(t.stato & KBD_EV_RILASCIO)) break;
    }

    if (c->keyreader_v2)
        r = ipc_send(c->keyreader_pid, KBD_MSG_KEY, &t, sizeof(t));
    else
        r = ipc_send(c->keyreader_pid, KBD_MSG_KEY, &t.codice, sizeof(t.codice));
    if (r < 0) {
        printf("kbd: consegna tasto a PID %u fallita, console %u torna cooked\n",
               c->keyreader_pid, n);
        c->keyreader_pid = 0;
        kbd_set_mode(n, KBD_MODE_COOKED);
        return;
    }
    c->keyreader_pid = 0;
}

/* =============================================================================
 * kbd_set_mode — passa fra riga e tasto singolo, su una console.
 *
 * ! WHAT WAS TYPED WHILE A COMMAND RAN STAYS (0.018, listabug K15), as on
 * Linux. It was thrown away at every change, and the shell changes at every
 * prompt: the next command, typed early, was on the screen and nowhere else.
 * The whole lines and the half one go out as keys, before any new key
 * (try_serve_keyreader). The key EVENTS of a raw program still die with it.
 * ============================================================================= */
static void kbd_set_mode(unsigned n, unsigned mode)
{
    ConsoleIn    *c     = &g_c[n];
    unsigned char nuovo = (mode == KBD_MODE_RAW) ? 1 : 0;

    if (nuovo == c->raw) return;

    c->raw      = nuovo;
    if (nuovo && c->line_len > 0 &&
        (c->line_len <= c->rposti - c->rcount || ring_cresci(c, c->rcount + c->line_len)))
        ring_put_bytes(c, c->line, c->line_len);
    c->line_len = 0;
    c->line_col = 0;
    c->khead = c->ktail = c->kcount = 0;
    g_e0        = 0;

    /* I modificatori NON si azzerano: sono stato fisico della tastiera,
     * non input accumulato. Se l'utente tiene premuto Shift mentre il
     * programma cambia modalità, Shift è ancora premuto. */
}

/* =============================================================================
 * kbd_commuta — Alt+Fn: porta in primo piano un'altra console
 *
 * Due cose insieme, e devono restare insieme: si dice al kernel di
 * mostrare l'altro schermo, e si sposta il proprio 'g_attiva' perché i
 * tasti successivi vadano a chi ora è davanti. Se le due divergessero,
 * si vedrebbe una console e si scriverebbe su un'altra.
 *
 * Il tasto NON viene consegnato a nessuno: è un comando all'interfaccia,
 * non input per il programma in esecuzione. Vedi KBD_ALT_FN_COMMUTA in
 * kbd_proto.h.
 *
 * Chi stava aspettando sulla console che entra viene servito subito, se
 * ha del type-ahead in coda: potrebbe aver chiesto una riga molto prima
 * ed essere rimasto fermo tutto il tempo in cui era nascosto.
 * ============================================================================= */
static void kbd_commuta(unsigned n)
{
    if (n >= KBD_N_CONSOLE || n == g_attiva) return;

    /* =====================================================================
     * ! LA CONSOLE DELLA GRAFICA ESISTE SOLO MENTRE LA GRAFICA C'E'.
     *
     * L'ultima console e' del server a finestre. Finche' quello non gira, li'
     * c'e' uno schermo nero con sopra una shell che nessuno guarda: portarcisi
     * con Alt+Fn vuol dire sparire dentro il nulla, e da li' chi non sa di
     * Alt+F1 non torna piu' indietro. Un tasto che non porta da nessuna parte
     * e' meglio che non faccia niente.
     *
     * ! SI CHIEDE AL KERNEL, e la risposta e' -1 quando nessuno ha preso una
     * console per la grafica. Solo allora l'ultima si chiude, perche' solo
     * allora e' vuota. Le prime restano raggiungibili sempre: da dentro la
     * grafica si esce con Alt+F1..F4 come da qualunque altra parte.
     *
     * ! E SE LA GRAFICA GIRA ALTROVE — `exwin -c 2` — l'ultima console torna a
     * essere una console di testo come le altre, e non si blocca: la risposta
     * del kernel e' 2, cioe' «una grafica c'e'», e il divieto cade. Il tasto
     * si chiude solo nel caso in cui porterebbe davvero nel vuoto.
     * ===================================================================== */
    {
        int graf = console_grafica(0);

        if (graf < 0 && n == KBD_N_CONSOLE - 1) return;
    }

    if (console_switch(n) < 0) return;

    g_attiva = n;

    /* I modificatori restano premuti fisicamente (l'utente sta ancora
     * tenendo giù Alt), ma un prefisso di tasto esteso a metà appartiene
     * alla sequenza appena consumata e non va portato di là. */
    g_e0 = 0;

    try_serve_reader(g_attiva);
    try_serve_keyreader(g_attiva);
}

/* =============================================================================
 * attiva_segui — la console davanti la sa il KERNEL, e qui se ne prende atto
 *
 * ! g_attiva E' UNA COPIA, E LE COPIE DIVERGONO. Fino a oggi si muoveva solo
 * dentro kbd_commuta(), cioe' quando la commutazione la chiedeva Alt+Fn — e
 * andava bene finche' NESSUN ALTRO chiamava console_switch(). Ma `exwin` lo
 * chiama: accende la grafica sull'ultima console e ci porta lo schermo da se',
 * perche' chi digita `exwin` la grafica la vuole adesso e non vuole leggere
 * come arrivarci. Da quel momento il kernel mostrava la scrivania mentre
 * questo driver continuava a consegnare i tasti alla shell di prima.
 *
 * Il sintomo non somigliava a una console sbagliata: la grafica si vedeva, il
 * mouse si muoveva — quello passa da un'altra strada — e la tastiera sembrava
 * semplicemente morta. Cio' che si era battuto ricompariva tutto insieme
 * tornando indietro con Alt+F1, che e' l'unico momento in cui la cosa si
 * spiegava. E vale anche al contrario: uscendo dalla scrivania e' `exwin` a
 * riportare lo schermo alla console di partenza, e senza questa funzione i
 * tasti restavano su quella della grafica, che non c'e' piu'.
 *
 * ! SI CHIEDE, NON SI ASPETTA DI ESSERE AVVISATI. Un messaggio «ho commutato»
 * da mandare a questo driver metterebbe la correttezza in mano a chi chiama:
 * il prossimo programma che commuta senza saperlo rifarebbe lo stesso guasto.
 * Una domanda al kernel non si puo' dimenticare. Costa una syscall per
 * messaggio ricevuto — cioe' per tasto premuto — e quella syscall copia
 * quattro parole.
 *
 * ! E CHI ENTRA VIENE SERVITO SUBITO, come in kbd_commuta: sulla console che
 * arriva puo' esserci un lettore fermo da prima, con del type-ahead gia' in
 * coda, e farlo aspettare il tasto successivo vorrebbe dire una riga che
 * compare solo quando se ne scrive un'altra.
 * ========================================================================== */
static void attiva_segui(void)
{
    ConsoleInfo ci;

    if (console_info(&ci) != 0) return;
    if (ci.visibile >= KBD_N_CONSOLE || ci.visibile == g_attiva) return;

    g_attiva = ci.visibile;

    /* Un prefisso di tasto esteso a meta' appartiene alla console che si
     * lascia, non a quella che arriva: stesso motivo di kbd_commuta(). */
    g_e0 = 0;

    try_serve_reader(g_attiva);
    try_serve_keyreader(g_attiva);
}

/* =============================================================================
 * Traduzione degli scancode in eventi tasto (solo modalità raw)
 *
 * Ritorna il codice base (>0) o 0 se lo scancode non produce un evento.
 * I modificatori li aggiunge il chiamante: qui si guarda solo il tasto.
 * ============================================================================= */

/* Tasti di navigazione, sia nella versione estesa (0xE0 + codice, i
 * tasti dedicati) sia in quella del tastierino numerico (stesso codice
 * senza prefisso, quando NumLock è spento). Il tastierino manda gli
 * stessi scancode perché è da lì che quei tasti vengono storicamente:
 * il blocco dedicato è un'aggiunta dell'AT esteso.
 *
 * Fuori da questa tabella restano di proposito 0x4A e 0x4E — sul
 * tastierino sono '-' e '+', e sc_normal li mappa già come tali. */
static unsigned kbd_nav_key(unsigned char sc)
{
    switch (sc) {
        case 0x47: return KBD_K_HOME;
        case 0x48: return KBD_K_UP;
        case 0x49: return KBD_K_PGUP;
        case 0x4B: return KBD_K_LEFT;
        case 0x4D: return KBD_K_RIGHT;
        case 0x4F: return KBD_K_END;
        case 0x50: return KBD_K_DOWN;
        case 0x51: return KBD_K_PGDN;
        case 0x5B: return KBD_K_WIN;    /* Windows sinistro */
        case 0x5C: return KBD_K_WIN;    /* Windows destro */
        case 0x52: return KBD_K_INS;
        case 0x53: return KBD_K_DEL;
        default:   return 0;
    }
}

static unsigned kbd_func_key(unsigned char sc)
{
    if (sc >= 0x3B && sc <= 0x44) return KBD_K_F((unsigned)(sc - 0x3B) + 1u);
    if (sc == 0x57)               return KBD_K_F(11);
    if (sc == 0x58)               return KBD_K_F(12);
    return 0;
}

/* Num Lock on, and no Shift: the keypad keys are the digits printed on them
 * (kbd.drv 0.007; before, the keypad was always the arrows, as with Num Lock
 * off, and its LED stayed dark). 0 = not a keypad digit, or Num Lock off. */
static char kbd_tastierino(unsigned char sc)
{
    if (!g_num || g_shift) return 0;
    switch (sc) {
        case 0x47: return '7';
        case 0x48: return '8';
        case 0x49: return '9';
        case 0x4B: return '4';
        case 0x4C: return '5';
        case 0x4D: return '6';
        case 0x4F: return '1';
        case 0x50: return '2';
        case 0x51: return '3';
        case 0x52: return '0';
        case 0x53: return '.';
        default:   return 0;
    }
}

/* Modificatori correnti in forma di maschera, da comporre con il codice base. */
static unsigned kbd_mods(void)
{
    unsigned m = 0;
    if (g_shift) m |= KBD_MOD_SHIFT;
    if (g_ctrl)  m |= KBD_MOD_CTRL;
    if (g_alt)   m |= KBD_MOD_ALT;
    return m;
}

/* =============================================================================
 * kbd_raw_scancode — percorso raw, chiamato al posto della line discipline.
 *
 * Il prefisso 0xE0 e i rilasci sono già stati consumati dal chiamante:
 * qui arriva una pressione, con g_e0 che dice se era estesa.
 * ============================================================================= */
static void kbd_raw_scancode(unsigned char sc, unsigned char esteso)
{
    ConsoleIn *c = &g_c[g_attiva];
    unsigned   base, u, fis = fisico_di(sc, esteso);
    char       ascii;

    /* Tasti estesi: solo navigazione. Il tastierino in versione estesa
     * manda anche 0x35 ('/') e 0x1C (Invio), che sono caratteri normali
     * e cadono giù nel percorso ASCII. ! A key that types nothing is
     * still a key for the long readers (kbd.drv 0.007): code 0. */
    if (esteso) {
        base = kbd_nav_key(sc);
        if (base == 0) {
            /* ! NOT IN kbd_nav_key: that one also serves the plain codes,
             * and a plain 0x37 is the keypad's asterisk. */
            if (sc == 0x37) base = KBD_K_STAMP;
            else if (sc == 0x35) base = '/';
            else if (sc == 0x1C) base = '\n';
        }
        tasto_giu(c, base ? (base | kbd_mods()) : 0u, fis);
        return;
    }

    /* Alt+Stamp: with Alt held the key sends 54 (SysRq) instead of E0 37 */
    if (sc == 0x54) { tasto_giu(c, KBD_K_STAMP | kbd_mods(), fis); return; }

    base = kbd_func_key(sc);
    if (base != 0) { tasto_giu(c, base | kbd_mods(), fis); return; }

    /* Num Lock on: the keypad types its digits (kbd.drv 0.007) */
    ascii = kbd_tastierino(sc);
    if (ascii) { tasto_giu(c, (unsigned)(unsigned char)ascii | kbd_mods(), fis); return; }

    /* Navigazione dal tastierino (NumLock spento): sc_normal ha 0 per
     * questi codici, quindi non si sta rubando nessun carattere. */
    base = kbd_nav_key(sc);
    if (base != 0) { tasto_giu(c, base | kbd_mods(), fis); return; }

    if (sc >= 128) return;

    /* F1..F12 in termios byte mode, as the Linux console sends them */
    if ((c->term & KBD_T_BYTE) && kbd_func_key(sc)) {
        static const char *const fn[12] = {
            "\x1B[[A", "\x1B[[B", "\x1B[[C", "\x1B[[D", "\x1B[[E",
            "\x1B[17~", "\x1B[18~", "\x1B[19~", "\x1B[20~", "\x1B[21~",
            "\x1B[23~", "\x1B[24~"
        };
        const char *t = fn[kbd_func_key(sc) - KBD_K_F1];
        ring_put_bytes(c, t, strlen(t));
        return;
    }

    u = traduci(sc);
    if (g_caps && u >= 'a' && u <= 'z')      u -= 32;
    else if (g_caps && u >= 'A' && u <= 'Z') u += 32;
    ascii = kbd_cp437(u);

    /* Nessuna trasformazione Ctrl: il modificatore viaggia a parte.
     * ! A character CP437 has not (the euro) is KBD_K_UNICODE, with the
     * character in the long event; old readers skip it. */
    if (ascii)  tasto_giu_u(c, (unsigned)(unsigned char)ascii | kbd_mods(), u, fis);
    else if (u) tasto_giu_u(c, KBD_K_UNICODE | kbd_mods(), u, fis);
    else        tasto_giu(c, 0u, fis);
}

/* =============================================================================
 * ATTESE SUL KBC: PRIMA IL GIRO VELOCE, POI IL TEMPO REALE
 *
 * BUG REALE-HARDWARE (2026-07-31). Queste due funzioni contavano
 * ITERAZIONI, non tempo. Sul Pentium II il risultato e' stato:
 *
 *     kbd: self-test KBC fallito (0xffffffff), continuo
 *     kbd: lettura del configuration byte fallita, uso il ripiego 0x45
 *     kbd: ACK enable-scan non ricevuto (0x30)
 *
 * cioe' tre timeout in fila (0xffffffff e' -1 stampato con %x), e il terzo
 * ha letto un byte sfasato perche' la risposta precedente e' arrivata dopo
 * che avevamo smesso di aspettarla.
 *
 * L'errore stava nella stima scritta nel commento originale: "il KBC
 * risponde in decine di microsecondi". E' vero per la lettura di un
 * registro, ed e' FALSO per il self-test 0xAA — l'8042 e' un
 * microcontrollore che a quel comando esegue la propria routine di
 * diagnostica interna e ci mette MILLISECONDI, non microsecondi. QEMU
 * risponde invece all'istante, quindi 2000 iterazioni bastavano sempre.
 *
 * E' esattamente la stessa famiglia di difetti gia' corretta a giugno nel
 * driver FDC (i loop di NOP a conteggio fisso tarati implicitamente sulla
 * CPU virtuale): un'attesa che dipende dalla velocita' della CPU invece
 * che dall'orologio. Qui era mascherata dal fatto di contare syscall
 * invece di NOP, ma la sostanza e' identica.
 *
 * Struttura in due fasi, perche' i due regimi sono davvero diversi:
 *   - giro veloce a vuoto: copre il caso normale (registro di stato, ACK
 *     di un comando) senza pagare una sola syscall di sleep;
 *   - poi attesa in tempo reale con usleep(1000), che passa da SYS_SLEEP
 *     ed e' quindi ancorata al PIT: indipendente dal clock della CPU.
 *
 * Il chiamante dichiara quanto e' disposto ad aspettare, perche' un ACK e
 * un self-test non sono la stessa cosa.
 * ============================================================================= */

/* Giro veloce prima di iniziare a dormire. */
#define KBC_POLL_FAST   2000

/* =============================================================================
 * ATTESE A SCADENZA REALE (kernel 0.120)
 *
 * Queste attese hanno gia' sbagliato due volte, e vale la pena avere
 * entrambe le storie sotto gli occhi perche' l'errore e' lo stesso visto
 * da due lati:
 *
 *   0.117 e prima — si contavano ITERAZIONI (KBC_POLL_MAX = 2000), sulla
 *     premessa "il KBC risponde in decine di microsecondi". Vera per la
 *     lettura di un registro, falsa per il self-test 0xAA: l'8042 esegue
 *     una diagnostica interna che dura millisecondi. Sul Pentium II tre
 *     timeout in fila; in QEMU mai, perche' li' risponde all'istante.
 *
 *   0.118 — ciclo di usleep(1000) credendo di aspettare un millisecondo
 *     per iterazione. Ma usleep arrotonda a ms, sched_sleep arrotonda a
 *     tick, e un tick a 100Hz vale 10 ms: ogni iterazione ne costava
 *     DIECI. kbd_hw_init() poteva durare oltre 40 secondi, con il prompt
 *     gia' a video e la tastiera muta — indistinguibile da un blocco.
 *
 * Il difetto comune e' non aver mai avuto un orologio: si approssimava il
 * tempo con il conteggio (legato alla CPU) o con il sonno (legato al
 * tick). Ora c'e' SYS_UPTIME, quindi si fa la cosa diretta — si legge
 * l'ora, si cicla finche' non e' passato il tempo dichiarato, e si cede
 * la CPU nel frattempo invece di bruciarla.
 *
 * La differenza pratica rispetto alla 0.118: la scadenza e' rispettata
 * davvero, e il ritorno e' immediato appena il KBC risponde — non al
 * prossimo multiplo di 10 ms.
 *
 * L'aritmetica e' su DIFFERENZE senza segno: uptime_ms() torna a zero
 * dopo ~24,8 giorni e `ora - inizio` attraversa il wrap correttamente.
 * ============================================================================= */

/* Scadenze reali, in millisecondi. */
#define KBC_TMO_IBF      100    /* input buffer che si libera: e' veloce */
#define KBC_TMO_ACK      500    /* ACK di un comando (0xFA) */
#define KBC_TMO_CFG      200    /* lettura di un registro interno */
#define KBC_TMO_SELFTEST 1000   /* 0xAA: diagnostica interna dell'8042 */

/* ! NO 8042 AT ALL (0.016, voce 192). A UEFI board may not have one, and the
 * empty port reads 0xFF: always "a byte is ready", always from the mouse. Every
 * wait below would chew that garbage forever. The driver stays all the same: its
 * service is where the keys of a USB keyboard arrive.
 * A hundred readings, 10 ms: a live controller cannot say 0xFF that long
 * (parity AND timeout errors, both buffers full). */
static int g_kbc_manca = 0;

static int kbc_stato(void)
{
    return g_kbc_manca ? 0 : ioport_in(KBC_STATUS);
}

static void kbc_cerca(void)
{
    int i;

    for (i = 0; i < 100; i++) {
        if (ioport_in(KBC_STATUS) != 0xFF) return;
        if (i % 10 == 9) usleep(10000);   /* the 10 ms tick used to give it this time (0.409) */
    }
    g_kbc_manca = 1;
}

/* =============================================================================
 * Attesa che il KBC accetti un comando (Input Buffer vuoto)
 * ============================================================================= */
static void kbc_wait_write(void)
{
    unsigned inizio = uptime_ms();
    int      veloce = KBC_POLL_FAST;

    for (;;) {
        int st = kbc_stato();
        if (st < 0 || !(st & KBC_IBF)) return;

        /* Prima un giro stretto: nel caso normale l'input buffer si
         * libera in microsecondi e non vale la pena passare dallo
         * scheduler. Solo dopo si comincia a guardare l'orologio. */
        if (veloce > 0) { veloce--; continue; }

        if (uptime_ms() - inizio >= KBC_TMO_IBF) return;
        sched_yield();
    }
}

/* Attende un byte in uscita dal KBC entro timeout_ms.
 * Ritorna il byte, o -1 se non arriva nulla entro la scadenza. */
static int kbc_wait_read_ms(unsigned timeout_ms)
{
    unsigned inizio = uptime_ms();
    int      veloce = KBC_POLL_FAST;

    for (;;) {
        int st = kbc_stato();
        if (st < 0) return -1;
        if (st & KBC_OBF) return ioport_in(KBC_DATA);

        if (veloce > 0) { veloce--; continue; }

        if (uptime_ms() - inizio >= timeout_ms) return -1;

        /* sched_yield e non usleep: cedere la CPU non impone una durata
         * minima, quindi si torna a controllare il KBC appena lo
         * scheduler ci rida' il turno. Con usleep si aspetterebbe
         * comunque un tick intero anche se il byte e' gia' arrivato. */
        sched_yield();
    }
}

/* =============================================================================
 * LED tastiera
 * ============================================================================= */
/* ! ONE BYTE TO THE KEYBOARD, AND ITS ANSWER WAITED FOR (0.009, 2 November
 * 2026). After 0xED a real keyboard STOPS SCANNING until the byte of the LEDs
 * arrives. This function wrote the two bytes one after the other without waiting
 * for the ACK of the first: a second byte lost in between leaves a keyboard that
 * no longer sends a key, with the driver alive and the mouse working on its
 * own port. QEMU always takes both, and it could not be seen there.
 *
 * Mouse bytes met while waiting go to the mouse; a key is dropped, the keyboard
 * was about to stop anyway. Returns 0xFA, 0xFE, or -1 after KBC_TMO_ACK ms. */
static void mouse_byte(unsigned char b);

static int kbd_manda(unsigned char byte)
{
    unsigned inizio;

    if (g_kbc_manca) return -1;
    kbc_wait_write();
    ioport_out(KBC_DATA, byte);
    inizio = uptime_ms();
    for (;;) {
        int st = kbc_stato();

        if (st >= 0 && (st & KBC_OBF)) {
            int d = ioport_in(KBC_DATA);

            if (d < 0) return -1;
            if (st & KBC_AUX) { mouse_byte((unsigned char)d); continue; }
            if (d == 0xFA || d == 0xFE) return d;
            continue;
        }
        if (uptime_ms() - inizio >= KBC_TMO_ACK) return -1;
    }
}

/* 0xFE asks to send again: three tries. */
static int kbd_comando(unsigned char byte)
{
    int i;

    /* Silence is not asked again: on a machine with no keyboard each try costs
     * KBC_TMO_ACK of boot. */
    for (i = 0; i < 3; i++) {
        int r = kbd_manda(byte);

        if (r == 0xFA) return 0;
        if (r < 0) return -1;
    }
    return -1;
}

static void kbd_set_leds(unsigned char leds)
{
    g_leds = leds;
    if (kbd_comando(KBC_CMD_SET_LEDS) != 0 || kbd_comando(leds & 0x07) != 0) {
        /* whatever it was waiting for, F4 is a command and ends the wait */
        kbd_comando(0xF4);
    }
}

/* =============================================================================
 * kbd_process_scancode — traduzione + line discipline
 *
 * Stessa semantica del vecchio handler IRQ1, ma senza contesto
 * interrupt: qui possiamo tranquillamente fare syscall (l'eco è una
 * write) perché siamo in un normale flusso di processo.
 * ============================================================================= */
/* =============================================================================
 * THE LINUX CONSOLE'S KEYBOARD (kbd.drv 0.015, voce 173)
 *
 * Linux numbers a key as its set-1 scancode, and the E0 keys from 96 up.
 * ============================================================================= */
static unsigned char linux_e0(unsigned char sc)
{
    switch (sc) {
    case 0x1C: return 96;  case 0x1D: return 97;  case 0x35: return 98;
    case 0x37: return 99;  case 0x38: return 100; case 0x46: return 119;
    case 0x47: return 102; case 0x48: return 103; case 0x49: return 104;
    case 0x4B: return 105; case 0x4D: return 106; case 0x4F: return 107;
    case 0x50: return 108; case 0x51: return 109; case 0x52: return 110;
    case 0x53: return 111; case 0x5B: return 125; case 0x5C: return 126;
    case 0x5D: return 127;
    default:   return 0;       /* the media keys: Linux's are above 127 */
    }
}

/* K_MEDIUMRAW and K_RAW: the byte(s) for the program, nothing else. The
 * modifiers are followed all the same, so the way back to K_XLATE finds
 * them as the hands are. */
static void kbd_grezzo(ConsoleIn *c, unsigned char sc)
{
    static unsigned char e0, e1;
    unsigned char        key, su, k;

    if (c->term & KBD_T_RAW) {
        char b = (char)sc;

        ring_put_bytes(c, &b, 1);
    }
    if (sc == 0xE0) { e0 = 1; return; }
    if (sc == 0xE1) {                   /* Pause: E1 1D 45 E1 9D C5 */
        if (e1 == 0) {
            char p[2] = { (char)119, (char)(119 | 0x80) };

            e1 = 5;
            if (c->term & KBD_T_MEDIUMRAW) ring_put_bytes(c, p, 2);
        } else e1--;
        return;
    }
    if (e1) { e1--; return; }

    su  = (unsigned char)(sc & 0x80);
    key = (unsigned char)(sc & 0x7F);
    if (e0 && (key == 0x2A || key == 0x36)) { e0 = 0; return; }   /* the AT's fake Shift */
    k = e0 ? linux_e0(key) : key;

    if (key == 0x2A) g_shift = su ? (unsigned char)(g_shift & ~1u) : (unsigned char)(g_shift | 1u);
    if (key == 0x36) g_shift = su ? (unsigned char)(g_shift & ~2u) : (unsigned char)(g_shift | 2u);
    if (key == 0x1D) {
        unsigned char lato = e0 ? 2u : 1u;

        g_ctrl = su ? (unsigned char)(g_ctrl & ~lato) : (unsigned char)(g_ctrl | lato);
    }
    if (key == 0x38) { if (e0) g_altgr = su ? 0 : 1; else g_alt = su ? 0 : 1; }
    e0 = 0;

    if ((c->term & KBD_T_MEDIUMRAW) && k) {
        char b = (char)(k | su);

        ring_put_bytes(c, &b, 1);
    }
}

/* KDGKBENT: Linux's K(type, value) for a modifier table and a keycode, from
 * the active map; the printable value is the byte K_XLATE gives. */
#define K_(t, v)     ((unsigned)(((t) << 8) | ((v) & 0xFFu)))
#define KT_LATIN_    0
#define KT_FN_       1
#define KT_SPEC_     2
#define KT_PAD_      3
#define KT_CONS_     5
#define KT_CUR_      6
#define KT_SHIFT_    7
#define KT_META_     8
#define KT_LETTER_   11
#define K_HOLE_      K_(KT_SPEC_, 0)
#define K_NOSUCHMAP_ K_(KT_SPEC_, 127)

static unsigned kbd_voce_linux(unsigned tab, unsigned k)
{
    unsigned shift = tab & 1u, altgr = tab & 2u, ctrl = tab & 4u, alt = tab & 8u;
    unsigned u = 0, sc;
    char     b;

    if (tab >= 16u) return K_NOSUCHMAP_;
    if (k == 0 || k >= KEYMAP_N_TASTI) return K_HOLE_;

    switch (k) {                        /* the keys with a meaning, not a letter */
    case 42: case 54:  return K_(KT_SHIFT_, 0);
    case 100:          return K_(KT_SHIFT_, 1);         /* AltGr */
    case 29: case 97:  return K_(KT_SHIFT_, 2);
    case 56:           return K_(KT_SHIFT_, 3);
    case 58:           return K_(KT_SPEC_, 7);           /* Caps Lock */
    case 69:           return K_(KT_SPEC_, 8);           /* Num Lock */
    case 70:           return K_(KT_SPEC_, 9);           /* Scroll Lock */
    case 28:           return K_(KT_SPEC_, 1);           /* Enter */
    case 1:            return K_(KT_LATIN_, 27);
    case 14:           return K_(KT_LATIN_, 127);
    case 15:           return K_(KT_LATIN_, 9);
    case 103:          return K_(KT_CUR_, 3);
    case 108:          return K_(KT_CUR_, 0);
    case 105:          return K_(KT_CUR_, 1);
    case 106:          return K_(KT_CUR_, 2);
    case 102:          return K_(KT_FN_, 20);            /* Home = Find */
    case 110:          return K_(KT_FN_, 21);
    case 111:          return K_(KT_FN_, 22);            /* Delete = Remove */
    case 107:          return K_(KT_FN_, 23);            /* End = Select */
    case 104:          return K_(KT_FN_, 24);
    case 109:          return K_(KT_FN_, 25);
    case 82: return K_(KT_PAD_, 0);  case 79: return K_(KT_PAD_, 1);
    case 80: return K_(KT_PAD_, 2);  case 81: return K_(KT_PAD_, 3);
    case 75: return K_(KT_PAD_, 4);  case 76: return K_(KT_PAD_, 5);
    case 77: return K_(KT_PAD_, 6);  case 71: return K_(KT_PAD_, 7);
    case 72: return K_(KT_PAD_, 8);  case 73: return K_(KT_PAD_, 9);
    case 78: return K_(KT_PAD_, 10); case 74: return K_(KT_PAD_, 11);
    case 55: return K_(KT_PAD_, 12); case 98: return K_(KT_PAD_, 13);
    case 96: return K_(KT_PAD_, 14); case 83: return K_(KT_PAD_, 16);
    default: break;
    }
    if ((k >= 59 && k <= 68) || k == 87 || k == 88) {   /* F1-F12 */
        unsigned n = k <= 68 ? k - 59 : k - 87 + 10;

        if (alt && n < KBD_N_CONSOLE) return K_(KT_CONS_, n);
        return K_(KT_FN_, n);
    }
    if (k >= 96) return K_HOLE_;        /* the other E0 keys */

    sc = k;
    if (altgr && shift) u = g_map->altgr_sh[sc];
    if (!u && altgr)    u = g_map->altgr[sc];
    if (!u && shift)    u = g_map->shift[sc];
    if (!u && !altgr)   u = g_map->normale[sc];
    if (!u && sc == KEYMAP_TASTO_102) u = keymap_102(g_map, shift != 0, altgr != 0);
    if (!u) return K_HOLE_;
    b = kbd_cp437(u);
    if (!b) return K_HOLE_;             /* not a console byte (the euro) */

    if (g_map->normale[sc] >= 'a' && g_map->normale[sc] <= 'z') {      /* a letter */
        if (ctrl) return alt ? K_(KT_META_, b & 0x1F) : K_(KT_LATIN_, b & 0x1F);
        return alt ? K_(KT_META_, b) : K_(KT_LETTER_, b);
    }
    if (ctrl) return K_HOLE_;
    return alt ? K_(KT_META_, b) : K_(KT_LATIN_, (unsigned char)b);
}

static void kbd_process_scancode(unsigned char sc)
{
    ConsoleIn *c = &g_c[g_attiva];
    char       ascii;

    /* Somebody is using the machine: /dev/dpms.drv keeps the screen on, or
     * switches it back on (kernel 0.312, voce 78 b). Every byte, the USB
     * keyboard's too: they all come through here. */
    attivita_tocca();

    /* the Linux console's raw modes (0.015): see kbd_grezzo */
    if (c->term & (KBD_T_MEDIUMRAW | KBD_T_RAW)) { kbd_grezzo(c, sc); return; }

    /* Prefisso tasto esteso */
    if (sc == 0xE0) {
        g_e0 = 1;
        return;
    }

    /* ! PAUSE IS E1 1D 45 E1 9D C5, and it was read as a Ctrl press (1d)
     * and a stray 45: with Num Lock on 0x45 (kbd.drv 0.007) it would switch
     * Num Lock too. The two bytes after each E1 are skipped. */
    if (sc == 0xE1) { g_e1 = 2; return; }
    if (g_e1) { g_e1--; return; }

    /* Key release (bit 7) */
    if (sc & 0x80) {
        unsigned char key = (unsigned char)(sc & 0x7F);
        unsigned char era_e0 = g_e0;

        g_e0 = 0;
        /* =================================================================
         * ! LO SHIFT FINTO DELL'AT: E0 AA NON E' UN RILASCIO DELLO SHIFT
         *
         * Con lo Shift premuto, una tastiera AT manda da se' un rilascio
         * finto dello Shift PRIMA di un tasto esteso (E0 AA) e una
         * pressione finta DOPO (E0 2A): serviva ai programmi DOS che
         * leggevano il tastierino numerico, dove lo Shift cambiava il
         * significato del tasto. Il tasto vero non e' stato toccato.
         *
         * Qui il rilascio non guardava il prefisso, quindi E0 AA spegneva
         * g_shift proprio mentre la freccia stava arrivando: kbd_mods()
         * componeva l'evento senza KBD_MOD_SHIFT e gfedit riceveva una
         * freccia nuda, cioe' «abbandona la selezione». Il sintomo era
         * «l'editor non seleziona con Shift», e l'editor era a posto.
         *
         * ! E IL DANNO DURAVA OLTRE IL TASTO: la pressione finta E0 2A del
         * rilascio cadeva nel ramo dei tasti estesi senza riaccendere
         * niente, quindi dopo una freccia lo Shift restava spento anche
         * per le lettere, finche' non lo si ripremeva.
         *
         * 0x2A e 0x36 preceduti da E0 non sono MAI un tasto vero: si
         * buttano, in tutt'e due i versi. La pressione finta e' presa piu'
         * sotto, accanto ad AltGr.
         * ================================================================= */
        if (era_e0 && (key == 0x2A || key == 0x36)) return;

        if (key == 0x2A) g_shift = (unsigned char)(g_shift & ~1u);
        if (key == 0x36) g_shift = (unsigned char)(g_shift & ~2u);
        if (key == 0x1D) g_ctrl  = (unsigned char)(g_ctrl & (era_e0 ? ~2u : ~1u));
        /* ! E0 38 E' AltGr, 38 DA SOLO E' Alt SINISTRO, e vanno tenuti
         * separati: Alt sinistro commuta le console, AltGr scrive le
         * graffe. Confonderli darebbe una tastiera su cui AltGr+Shift+e`
         * cambia schermo invece di aprire un blocco. */
        if (key == 0x38) { if (era_e0) g_altgr = 0; else g_alt = 0; }
        if (era_e0 && key == 0x5B) g_super = (unsigned char)(g_super & ~1u);
        if (era_e0 && key == 0x5C) g_super = (unsigned char)(g_super & ~2u);
        tasto_su(fisico_di(key, era_e0));
        return;
    }

    /* =====================================================================
     * ! AltGr VA RICONOSCIUTO QUI, PRIMA DEI TASTI ESTESI
     *
     * AltGr e' `e0 38`, cioe' arriva con il prefisso dei tasti estesi. Il
     * blocco piu' sotto tratta quel prefisso come «tasto di movimento» e
     * lo consegna come sequenza ANSI o lo scarta: 0x38 finiva nel suo
     * `default: return` e il modificatore non veniva mai visto.
     *
     * Il sintomo era che su una tastiera italiana le parentesi quadre e
     * le graffe non si scrivevano — cioe' che AltGr non esisteva — mentre
     * il codice che lo gestiva c'era ed era giusto: stava solo dopo.
     * ===================================================================== */
    if (g_e0 && sc == 0x38) { g_altgr = 1; g_e0 = 0; tasto_mod(sc, 1); return; }

    /* The right Ctrl (kbd.drv 0.007): before, it fell into the extended keys
     * below and was thrown away, so Ctrl+C with the right hand did nothing. */
    if (g_e0 && sc == 0x1D) { g_ctrl |= 2u; g_e0 = 0; tasto_mod(sc, 1); return; }

    /* The Windows keys are a modifier for the long event (Super) and still
     * a key (KBD_K_WIN) for everybody: no return. */
    if (g_e0 && sc == 0x5B) g_super |= 1u;
    if (g_e0 && sc == 0x5C) g_super |= 2u;

    /* L'altra meta' dello shift finto: la pressione che la tastiera manda
     * al rilascio del tasto esteso. Si butta senza toccare g_shift — lo
     * Shift vero, se e' premuto, non e' mai stato spento. Vedi il commento
     * lungo nel ramo dei rilasci, qui sopra. */
    if (g_e0 && (sc == 0x2A || sc == 0x36)) { g_e0 = 0; return; }

    /* =====================================================================
     * Alt+F1..F4 — COMMUTAZIONE DI CONSOLE
     *
     * Prima di ogni altra cosa, e senza consegnare il tasto a nessuno.
     * Deve valere in cooked come in raw, e deve valere anche mentre un
     * programma a schermo intero ha la console: se lo lasciassimo
     * passare, basterebbe un editor che usa Alt+F per il menu File per
     * rendere impossibile cambiare schermo — cioe' proprio nel caso in
     * cui serve di piu'.
     * ===================================================================== */
    /* (0.013, voce 150) Esc while the boot logo is on the screen: the
     * messages behind it, as kernel.txt promises, and the text login and
     * shell instead of the graphical ones (login and sh look whether the
     * logo is still up). ! THAT Esc IS EATEN, and so is any other in the
     * next 2 s: a person who pressed it twice must not find an Esc in front
     * of the first command (the tests press it until the logo goes). */
    if (sc == 0x01 && !g_e0) {
        static unsigned tolto_ms;
        static int      tolto;
        int st = avvio_logo(LOGO_STATO, 0);

        if (st > 0 && (st & LOGO_SCHERMO)) {
            avvio_logo(LOGO_FINE, 0);
            tolto = 1;
            tolto_ms = uptime_ms();
            return;
        }
        if (tolto && uptime_ms() - tolto_ms < 2000) return;
    }

    if (KBD_ALT_FN_COMMUTA && g_alt && !g_e0) {
        unsigned n = kbd_func_key(sc);
        if (n >= KBD_K_F1 && n < KBD_K_F1 + KBD_N_CONSOLE) {
            kbd_commuta(n - KBD_K_F1);
            return;
        }
    }

    /* Ctrl+Alt+Canc: both Canc keys, the keypad one (0x53) and the
     * extended one (e0 53). See ctrl_alt_canc(). */
    if (g_ctrl && g_alt && sc == 0x53 && ctrl_alt_canc()) { g_e0 = 0; return; }

    /* Tasti estesi: consegnati come sequenze ANSI, esattamente come
     * faceva il TTY in-kernel. Non passano dal buffer di riga: un
     * cursore non è testo editabile. */
    if (g_e0) {
        char seq[3];
        g_e0 = 0;

        if (c->raw) { kbd_raw_scancode(sc, 1); return; }

        /* termios without ICANON: also the keys a line has no use for, as
         * the Linux console sends them (the "vga" terminfo entry says so) */
        if (c->term & KBD_T_BYTE) {
            const char *t = 0;
            switch (sc) {
                case 0x52: t = "\x1B[2~"; break;    /* Insert */
                case 0x53: t = "\x1B[3~"; break;    /* Delete */
                case 0x49: t = "\x1B[5~"; break;    /* Page Up */
                case 0x51: t = "\x1B[6~"; break;    /* Page Down */
            }
            if (t) { ring_put_bytes(c, t, 4); return; }
        }

        seq[0] = '\x1B';
        seq[1] = '[';
        switch (sc) {
            case 0x48: seq[2] = 'A'; break;   /* Up */
            case 0x50: seq[2] = 'B'; break;   /* Down */
            case 0x4D: seq[2] = 'C'; break;   /* Right */
            case 0x4B: seq[2] = 'D'; break;   /* Left */
            case 0x47: seq[2] = 'H'; break;   /* Home */
            case 0x4F: seq[2] = 'F'; break;   /* End */
            default:   return;                /* tasto esteso non mappato */
        }
        if (c->term & KBD_T_BYTE) {          /* termios: straight to the reader */
            ring_put_bytes(c, seq, 3);
            return;
        }
        if (riga_posto(c, c->line_len + 4)) {
            c->vis[c->line_len]  = 0;
            c->line[c->line_len++] = seq[0];
            c->vis[c->line_len]  = 0;
            c->line[c->line_len++] = seq[1];
            c->vis[c->line_len]  = 0;
            c->line[c->line_len++] = seq[2];
        }
        return;
    }

    /* Modificatori */
    if (sc == 0x2A)               { g_shift |= 1u; tasto_mod(sc, 0); return; }
    if (sc == 0x36)               { g_shift |= 2u; tasto_mod(sc, 0); return; }
    if (sc == 0x1D)               { g_ctrl  |= 1u; tasto_mod(sc, 0); return; }
    /* 0x38 senza prefisso e' l'Alt SINISTRO: commuta le console. Quello
     * di destra e' stato preso qui sopra. */
    if (sc == 0x38)               { g_alt   = 1; tasto_mod(sc, 0); return; }
    if (sc == 0x3A) {
        /* ! THE TYPEMATIC REPEAT OF A HELD LOCK KEY DOES NOT SWITCH IT
         * again: holding Caps Lock used to make it blink on and off. */
        if (!g_fis[sc].giu) {
            g_caps = (unsigned char)(g_caps ^ 1);
            g_leds = (unsigned char)((g_leds & ~0x04) | (g_caps ? 0x04 : 0));
            kbd_set_leds(g_leds);
        }
        tasto_mod(sc, 0);
        g_fis[sc].giu = 1;      /* also in cooked: the repeat test above */
        return;
    }
    /* Num Lock (kbd.drv 0.007): see kbd_tastierino() */
    if (sc == 0x45) {
        if (!g_fis[sc].giu) {
            g_num  = (unsigned char)(g_num ^ 1);
            g_leds = (unsigned char)((g_leds & ~0x02) | (g_num ? 0x02 : 0));
            kbd_set_leds(g_leds);
        }
        tasto_mod(sc, 0);
        g_fis[sc].giu = 1;      /* also in cooked: the repeat test above */
        return;
    }

    /* Da qui in giù i due modelli divergono: la modalità raw non ha una
     * riga in costruzione, quindi non ha né eco né Backspace da gestire. */
    if (c->raw) { kbd_raw_scancode(sc, 0); return; }

    if (sc >= 128) return;

    /* F1..F12 in termios byte mode, as the Linux console sends them */
    if ((c->term & KBD_T_BYTE) && kbd_func_key(sc)) {
        static const char *const fn[12] = {
            "\x1B[[A", "\x1B[[B", "\x1B[[C", "\x1B[[D", "\x1B[[E",
            "\x1B[17~", "\x1B[18~", "\x1B[19~", "\x1B[20~", "\x1B[21~",
            "\x1B[23~", "\x1B[24~"
        };
        const char *t = fn[kbd_func_key(sc) - KBD_K_F1];
        ring_put_bytes(c, t, strlen(t));
        return;
    }

    /* ! Ctrl WITH [ \ ] 6 - AND THE SPACE BAR, BY THE KEY'S PLACE, as the
     * Linux console does whatever the layout (kbd.drv 0.014): only the
     * letters became control codes, so Ctrl+] - telnet's way out - typed a
     * bare ']' and the session could not be left. On an Italian keyboard
     * Ctrl+] is the "+" key, where ']' sits on the US one. */
    if ((c->term & KBD_T_BYTE) && g_ctrl && !g_alt && !g_altgr) {
        char k = 0;
        int  ok = 1;

        switch (sc) {
            case 0x1A: k = 0x1B; break;          /* Ctrl+[  ESC */
            case 0x2B: k = 0x1C; break;          /* Ctrl+\  FS  */
            case 0x1B: k = 0x1D; break;          /* Ctrl+]  GS  */
            case 0x07: k = 0x1E; break;          /* Ctrl+6  RS  */
            case 0x0C: k = 0x1F; break;          /* Ctrl+-  US  */
            case 0x39: case 0x03: k = 0; break;  /* Ctrl+Spazio, Ctrl+2: NUL */
            default:   ok = 0; break;
        }
        if (ok) {
            ring_put_bytes(c, &k, 1);
            return;
        }
    }

    ascii = kbd_tastierino(sc);
    if (!ascii) ascii = kbd_cp437(traduci(sc));     /* the euro: nothing */

    /* CapsLock inverte il caso delle sole lettere */
    if (g_caps && ascii >= 'a' && ascii <= 'z') ascii = (char)(ascii - 32);
    else if (g_caps && ascii >= 'A' && ascii <= 'Z') ascii = (char)(ascii + 32);

    /* Ctrl+lettera → codice di controllo */
    if (g_ctrl && ascii >= 'a' && ascii <= 'z') ascii = (char)(ascii - 'a' + 1);
    else if (g_ctrl && ascii >= 'A' && ascii <= 'Z') ascii = (char)(ascii - 'A' + 1);

    if (ascii == 0) return;

    /* =====================================================================
     * TERMIOS WITHOUT ICANON (kernel 0.279): the key is a byte for the
     * program, now. No line, no Backspace editing; Ctrl+C still asks unless
     * ISIG is off; Enter is LF, or CR without ICRNL; the echo only with ECHO.
     * ===================================================================== */
    if (c->term & KBD_T_BYTE) {
        if (!(c->term & KBD_T_NOSIG)) {
            if (ctrl_c_risposta(ascii)) return;
            if (ascii == 3) { ctrl_c(c); return; }
        }
        if (ascii == '\n' || ascii == '\r')
            ascii = (c->term & KBD_T_NOCRNL) ? '\r' : '\n';
        ring_put_bytes(c, &ascii, 1);
        if (!(c->term & KBD_T_NOECO)) {
            if (ascii == '\n' || ascii == '\r') echo_char('\n');
            else if (eco_visibile(ascii))       echo_char(ascii);
        }
        return;
    }

    /* Ctrl+C: see ctrl_c(). First the answer to a question already asked. */
    if (ctrl_c_risposta(ascii)) return;
    if (ascii == 3) { ctrl_c(c); return; }

    /* Backspace: agisce sul buffer di riga, che è ancora tutto qui — è
     * proprio per questo che la riga non viene consegnata carattere per
     * carattere (vedi il commento sulla line discipline in tty.c). */
    if (ascii == '\b') {
        /* Si toglie UN carattere dal fondo del buffer, e si cancella una
         * colonna solo se quel carattere era stato ecoato. */
        if (c->line_len > 0) {
            if (c->vis[--c->line_len]) {
                c->line_col--;
                if (!(c->term & KBD_T_NOECO)) echo("\b \b", 3);
            }
        }

        /* =================================================================
         * ARRIVATI AL LIMITE, LA RIGA SI AZZERA DEL TUTTO.
         *
         * Se non resta piu' niente di visibile, quello che eventualmente
         * sopravvive nel buffer sono caratteri di controllo: invisibili,
         * non cancellabili a vista, e pronti a finire dentro il comando
         * che si sta per battere. Chi cancella fino in fondo si aspetta
         * una riga vuota, e deve trovarla vuota davvero.
         * ================================================================= */
        if (c->line_col == 0) c->line_len = 0;
        return;
    }

    if (ascii == '\n' || ascii == '\r') {
        echo_char('\n');           /* the newline even without ECHO (ECHONL) */
        ring_put_line(c, c->line, c->line_len);
        c->line_len = 0;
        c->line_col = 0;
        return;
    }

    /* ! SI DECIDE PRIMA SE IL CARATTERE ENTRA, POI LO SI ECOA.
     * L'ordine inverso — ecoare e poi accorgersi che la riga e' piena —
     * lascia sullo schermo caratteri che nel buffer non ci sono: si
     * esegue meno di quello che si legge, e il Backspace non ritrova piu'
     * il conto. A riga piena il carattere si rifiuta e basta. */
    if (!riga_posto(c, c->line_len + 2)) return;   /* one place for the '\n' */

    c->vis[c->line_len]    = (unsigned char)eco_visibile(ascii);
    c->line[c->line_len++] = ascii;

    if (c->vis[c->line_len - 1]) {
        c->line_col++;
        /* termios without ECHO (a password): the key counts, it is not shown */
        if (!(c->term & KBD_T_NOECO)) echo_char(ascii);
    }
}

/* =============================================================================
 * kbd_drain — svuota l'output buffer del KBC
 *
 * Chiamata a ogni notifica IRQ. È un LOOP, non una singola lettura: fra
 * l'istante in cui il kernel consegna la notifica IPC e quello in cui
 * questo processo viene schedulato passa tempo indefinito, e nel
 * frattempo possono essersi accumulati altri scancode. Il modello IPC
 * garantisce "c'è lavoro da fare", non "c'è esattamente un byte" — se
 * leggessimo un solo byte per notifica, e una notifica venisse scartata
 * perché la mailbox era piena (vedi ipc_notify_irq in kernel/ipc/ipc.c),
 * quel byte resterebbe in 0x60 per sempre: con OBF alto il KBC non
 * genera più fronti su IRQ1 e la tastiera si bloccherebbe del tutto.
 * ============================================================================= */
static void kbd_drain(void)
{
    int guard;

    for (guard = 0; guard < KBD_RING_SIZE; guard++) {
        int st = kbc_stato();
        if (st < 0 || !(st & KBC_OBF)) break;

        int data = ioport_in(KBC_DATA);
        if (data < 0) break;

        /* Byte della seconda porta PS/2: e' il mouse. Fino ad agosto 2026
         * si leggeva e si buttava — andava comunque letto, o avrebbe tenuto
         * alto OBF bloccando la tastiera. Adesso si monta in pacchetti. */
        if (st & KBC_AUX) { mouse_byte((unsigned char)data); continue; }

        kbd_process_scancode((unsigned char)data);
    }
}

/* =============================================================================
 * kbd_hw_init — inizializzazione del controller
 * ============================================================================= */
/* =============================================================================
 * IL MOUSE PS/2 — montaggio dei pacchetti e stato accumulato
 *
 * Il protocollo visto dai client sta in kbd_proto.h. Qui c'e' il pezzo che
 * parla al dispositivo.
 * ========================================================================== */
static int          g_mouse_c_e   = 0;   /* ha risposto al reset? */
static unsigned char g_mp[4];            /* pacchetto in costruzione */
static unsigned int g_mp_n        = 0;   /* quanti byte ne ho */
/* 3 byte, o 4 se il mouse ha accettato il modo IntelliMouse (la rotella):
 * vedi mouse_rotella_accendi. */
static unsigned int g_mp_lung     = 3;
static unsigned int g_m_bottoni   = 0;
/* (0.015) the sums and the waits are per reader: mouse_lettori.h */
#include "mouse_lettori.h"

static void mouse_byte(unsigned char b)
{
    /* ! IL PRIMO BYTE SI RICONOSCE DAL BIT 3, CHE VALE SEMPRE 1. E' l'unico
     * modo di ritrovare il passo dopo un byte perso: senza questo controllo
     * un solo byte mancante sfaserebbe TUTTI i pacchetti successivi, e il
     * puntatore andrebbe a caso per sempre invece che per un istante. */
    if (g_mp_n == 0 && !(b & 0x08)) { ml_perso(); return; }

    g_mp[g_mp_n++] = b;
    if (g_mp_n < g_mp_lung) return;
    g_mp_n = 0;

    /* Traboccamento: il movimento non ci sta in un byte con segno. Il valore
     * non e' recuperabile, quindi si scarta il pacchetto e lo si dice. */
    if (g_mp[0] & 0xC0) { ml_perso(); return; }

    {
        int dx = (int)g_mp[1];
        int dy = (int)g_mp[2];

        /* Il segno sta nel primo byte, non nel byte del movimento: sono
         * numeri a 9 bit spezzati in due posti. */
        if (g_mp[0] & 0x10) dx -= 256;
        if (g_mp[0] & 0x20) dy -= 256;

        /* La Y del PS/2 e' positiva verso l'ALTO. Si gira qui, una volta
         * sola, invece che in ogni client — vedi kbd_proto.h.
         * Il quarto byte e' la rotella, con segno: positivo quando gira
         * verso chi la usa (la pagina scende). */
        g_m_bottoni = (unsigned int)(g_mp[0] & 0x07);
        ml_muovi(dx, -dy, g_mp_lung == 4 ? (int)(signed char)g_mp[3] : 0);
        attivita_tocca();           /* see kbd_process_scancode */
    }
}

/* Manda un byte AL MOUSE (non al controller) e aspetta l'ACK. */
/* =============================================================================
 * mouse_leggi_ms — una risposta che viene DAVVERO dalla seconda porta
 *
 * ! LE DUE PORTE HANNO UN BUFFER DI USCITA SOLO, e il bit KBC_AUX del registro
 * di stato e' l'unica cosa che dice da quale delle due viene il byte che si
 * sta per leggere. Ignorarlo — com'e' stato fino al 2 settembre 2026 — vuol
 * dire che una risposta della TASTIERA ancora in volo viene raccolta al posto
 * di quella del mouse.
 *
 * Non e' un caso di scuola: kbd_set_leds() manda 0xED piu' il valore e non
 * legge i due ACK che la tastiera risponde. In emulazione arrivano subito e la
 * drenata all'inizio di mouse_hw_init() li prende tutti; su una macchina vera
 * la tastiera ci mette il suo tempo, la drenata passa a vuoto perche' il byte
 * non e' ancora arrivato, e quell'ACK spunta un istante dopo — proprio mentre
 * si aspetta la risposta al reset del mouse. Siccome un ACK vale 0xFA per
 * tutti e due, il reset «riesce», e poi il controllo dell'autodiagnosi trova
 * il SECONDO ACK della tastiera invece di 0xAA e conclude che il mouse non
 * c'e'. Su una macchina che il mouse ce l'ha.
 *
 * I byte della tastiera raccolti qui non si buttano: vanno al decodificatore,
 * che e' il loro posto. Un tasto premuto mentre si accende il mouse non deve
 * sparire.
 * ============================================================================= */
static void kbd_process_scancode(unsigned char sc);  /* il decodificatore */

static int mouse_leggi_ms(unsigned timeout_ms)
{
    unsigned inizio = uptime_ms();

    for (;;) {
        int st = kbc_stato();
        if (st < 0) return -1;

        if (st & KBC_OBF) {
            int dato = ioport_in(KBC_DATA);
            if (dato < 0) return -1;

            if (st & KBC_AUX) return dato;      /* questa e' del mouse */

            /* Della tastiera: si consegna a chi di dovere e si continua ad
             * aspettare quella che serve qui. */
            kbd_process_scancode((unsigned char)dato);
            continue;
        }

        if (uptime_ms() - inizio >= timeout_ms) return -1;
        sched_yield();
    }
}

static int mouse_comando(unsigned char cmd)
{
    kbc_wait_write();
    ioport_out(KBC_CMD, KBC_CMD_AUX_SCRIVI);
    kbc_wait_write();
    ioport_out(KBC_DATA, cmd);
    return mouse_leggi_ms(KBC_TMO_ACK);
}

/* =============================================================================
 * mouse_hw_init — accende la seconda porta e il dispositivo che ci sta dietro
 *
 * ! SI FA DOPO la configurazione della tastiera e PRIMA di irq_bind(12): il
 * bit di interrupt della seconda porta sta nello stesso configuration byte
 * della tastiera, e scriverlo due volte vorrebbe dire un read-modify-write in
 * piu' su un registro che il KBC serve lentamente.
 *
 * Rende 1 se un mouse ha risposto, 0 se non c'e'. Un mouse assente NON e' un
 * errore: moltissime macchine non ne hanno uno, e il driver deve partire
 * lo stesso — la tastiera non c'entra niente.
 * ========================================================================== */
/* ! PERCHE' IL MOUSE NON C'E'. Fino al 15 settembre 2026 questa funzione
 * rendeva 0 e basta, e il sistema diceva «la sorgente c'e' ma non risponde
 * nessun mouse»: una frase che vale per sei guasti diversi e non ne distingue
 * nessuno. Sul touchpad dell'Acer Aspire 3000 e' costata un giro a vuoto.
 *
 * ! E' LA STESSA LEZIONE DELLA SiS 900, che e' di ieri: finche' si guardava a
 * schermo un numero alla volta si girava in tondo; da quando il driver ha
 * cominciato a dire A CHE PUNTO si era fermato e CON QUALE BYTE IN MANO, ogni
 * viaggio ha chiuso un difetto. Qui il viaggio e' un riavvio in un'altra
 * stanza, quindi la frase deve bastare da sola. */
static char g_mouse_perche[160] = "non ancora provato";

/* =============================================================================
 * LA ROTELLA — il modo IntelliMouse (28 settembre 2026)
 *
 * Un mouse PS/2 parte in modo compatibile, pacchetti da tre byte e niente
 * rotella. Il modo IntelliMouse si chiede con una combinazione convenuta:
 * tre «frequenze di campionamento» di fila, 200, 100 e 80. Un mouse che la
 * conosce da li' in poi risponde con ID 3 e manda QUATTRO byte, il quarto e'
 * la rotella; uno che non la conosce ha solo cambiato frequenza e continua
 * a rispondere ID 0.
 *
 * ! SI DECIDE DALL'ID, NON DAGLI ACK. Anche un mouse senza rotella accetta le
 * tre frequenze: e' leggere l'ID dopo che dice come saranno i pacchetti, e
 * credere a quattro byte quando ne arrivano tre sfaserebbe tutto.
 * ! LA FREQUENZA RESTA 80 al secondo: per un puntatore e' abbastanza, e il
 * driver somma comunque i movimenti fra una lettura e l'altra.
 * ========================================================================== */
#define MOUSE_CMD_FREQ      0xF3
#define MOUSE_CMD_ID        0xF2

static void mouse_rotella_accendi(void)
{
    static const unsigned char freq[3] = { 200, 100, 80 };
    int i, r;

    g_mp_lung = 3;
    for (i = 0; i < 3; i++) {
        if (mouse_comando(MOUSE_CMD_FREQ) != MOUSE_ACK) return;
        if (mouse_comando(freq[i]) != MOUSE_ACK) return;
    }
    if (mouse_comando(MOUSE_CMD_ID) != MOUSE_ACK) return;
    r = mouse_leggi_ms(KBC_TMO_ACK);
    if (r == 3) g_mp_lung = 4;
}

static int mouse_hw_init(void)
{
    int r, drain, giro;

    /* ! PRIMA SI SVUOTA IL BUFFER, e non e' prudenza generica: kbd_set_leds()
     * manda 0xED piu' il valore e NON legge i due ACK che la tastiera
     * risponde. Restano li'. Il primo comando al mouse li leggerebbe al posto
     * delle proprie risposte — e siccome un ACK vale 0xFA come quello del
     * mouse, il reset «riuscirebbe» e poi il controllo del self-test
     * troverebbe il secondo 0xFA invece di 0xAA. Sintomo: «nessun mouse ha
     * risposto» su una macchina che il mouse ce l'ha. */
    /* ! SI ASPETTA PRIMA DI DRENARE, e non e' scaramanzia. I due ACK di
     * kbd_set_leds() sono ancora IN VOLO quando si arriva qui: su hardware
     * vero la tastiera risponde in millisecondi, non in nanosecondi. Una
     * drenata immediata trova il buffer vuoto e li lascia arrivare dopo, in
     * mezzo alla conversazione col mouse. Venti millisecondi e due passate
     * costano niente e chiudono la finestra. */
    usleep(20000);
    for (drain = 0; drain < 32; drain++) {
        int st = kbc_stato();
        if (st < 0 || !(st & KBC_OBF)) {
            if (drain == 0) { usleep(10000); continue; }   /* una seconda passata */
            break;
        }
        ioport_in(KBC_DATA);
    }

    kbc_wait_write();
    ioport_out(KBC_CMD, KBC_CMD_AUX_ENABLE);

    /* ! TRE TENTATIVI, E NON UNO, ED E' IL SOSPETTO SCRITTO GIA' IN main():
     * «un touchpad che risponde tardi». Il commento c'era e il codice non gli
     * dava una seconda occasione: un solo 0xFF senza risposta e la porta si
     * spegneva per sempre, fino al riavvio dopo.
     *
     * Un touchpad Synaptics in modo PS/2 sta dietro a un microcontrollore che
     * al primo avvio ha ancora da finire le sue cose: il primo 0xFF puo' non
     * ricevere nemmeno l'ACK. Una tastiera vera, invece, risponde sempre al
     * primo colpo — quindi questi tre giri costano qualcosa SOLO sulle
     * macchine che il mouse non ce l'hanno davvero, e li' costano trecento
     * millisecondi all'avvio, una volta.
     *
     * ! E FRA UN GIRO E L'ALTRO SI ASPETTA DAVVERO. Ritentare subito ripete la
     * stessa domanda allo stesso dispositivo occupato: sarebbe un tentativo
     * che non aggiunge niente. */
    for (giro = 0; giro < 3; giro++) {
        if (giro > 0) {
            usleep(100000);
            /* Quel che e' arrivato tardi dal giro prima non deve confondere
               questo: si rilegge e si butta. */
            for (drain = 0; drain < 16; drain++) {
                int st = kbc_stato();
                if (st < 0 || !(st & KBC_OBF)) break;
                ioport_in(KBC_DATA);
            }
        }

        /* Reset. Risponde ACK, poi 0xAA (self-test superato), poi 0x00 (id del
         * dispositivo). I due byte dopo l'ACK si consumano qui: lasciarli nel
         * buffer li farebbe arrivare al montatore di pacchetti come se fossero
         * movimento. */
        r = mouse_comando(MOUSE_CMD_RESET);
        if (r != MOUSE_ACK) {
            snprintf(g_mouse_perche, sizeof(g_mouse_perche),
                     "giro %d: nessun ACK al reset 0xFF (ho letto 0x%x). "
                     "La seconda porta non risponde affatto.", giro + 1, r);
            continue;
        }

        r = mouse_leggi_ms(KBC_TMO_SELFTEST);
        if (r != 0xAA) {
            snprintf(g_mouse_perche, sizeof(g_mouse_perche),
                     "giro %d: l'ACK e' arrivato ma l'autodiagnosi no "
                     "(voluto 0xAA, letto 0x%x). Qualcosa c'e' e non e' pronto.",
                     giro + 1, r);
            continue;
        }

        (void)mouse_leggi_ms(KBC_TMO_ACK);    /* id del dispositivo */

        r = mouse_comando(MOUSE_CMD_DEFAULTS);
        if (r != MOUSE_ACK) {
            snprintf(g_mouse_perche, sizeof(g_mouse_perche),
                     "giro %d: reset superato ma 0xF6 rifiutato (0x%x).",
                     giro + 1, r);
            continue;
        }

        /* Prima di accendere i pacchetti: dopo, le risposte ai comandi si
         * mescolerebbero al movimento. */
        mouse_rotella_accendi();

        r = mouse_comando(MOUSE_CMD_REPORT_ON);
        if (r != MOUSE_ACK) {
            snprintf(g_mouse_perche, sizeof(g_mouse_perche),
                     "giro %d: reset superato ma 0xF4 rifiutato (0x%x): "
                     "non comincera' mai a mandare pacchetti.", giro + 1, r);
            continue;
        }

        snprintf(g_mouse_perche, sizeof(g_mouse_perche),
                 "ha risposto al giro %d%s", giro + 1,
                 g_mp_lung == 4 ? ", con la rotella" : "");
        return 1;
    }

    return 0;
}

/* The device's half of every answer (mouse_lettori.h does the sums). */
static void ml_base(MouseStato *s)
{
    s->bottoni  = g_m_bottoni;
    s->presente = (unsigned int)g_mouse_c_e;
    s->modificatori = (g_shift ? KBD_MOD_SHIFT : 0u) | (g_ctrl ? KBD_MOD_CTRL : 0u) |
                      (g_alt ? KBD_MOD_ALT : 0u);
}

static void kbd_hw_init(void)
{
    int drain;
    int result;

    /* Svuota qualunque byte residuo lasciato dal BIOS */
    for (drain = 0; drain < 32; drain++) {
        int st = kbc_stato();
        if (st < 0 || !(st & KBC_OBF)) break;
        ioport_in(KBC_DATA);
    }

    /* Self-test del controller */
    kbc_wait_write();
    ioport_out(KBC_CMD, KBC_CMD_SELF_TEST);
    result = kbc_wait_read_ms(KBC_TMO_SELFTEST);
    if (result != 0x55) {
        printf("kbd: self-test KBC fallito (0x%x), continuo\n", result);
    }

    /* Abilita l'interfaccia tastiera */
    kbc_wait_write();
    ioport_out(KBC_CMD, KBC_CMD_KBD_ENABLE);

    /* =====================================================================
     * RIPROGRAMMA IL CONFIGURATION BYTE — LA TASTIERA MORTA SU HARDWARE
     * REALE (2026-07-31)
     *
     * Sintomo: sul Pentium II il sistema si avviava fino in fondo — banner
     * del kernel, banner della shell, prompt — e poi NESSUN tasto produceva
     * alcun effetto. In QEMU la stessa immagine funzionava perfettamente.
     *
     * Causa: il self-test 0xAA qui sopra. Su un 8042 vero quel comando
     * REINIZIALIZZA il configuration byte del controller, e la
     * configurazione predefinita ha il bit 0 (KBD interrupt enable) a
     * ZERO. Da quel momento il controller riceve gli scancode ma non alza
     * mai IRQ1: nessuna notifica arriva al driver, che resta in ipc_recv()
     * per sempre. La tastiera non e' rotta e il buffer non e' pieno —
     * semplicemente nessuno viene piu' avvisato.
     *
     * Il driver non toccava affatto il configuration byte: si affidava
     * implicitamente al fatto che il BIOS avesse lasciato IRQ1 attivo. E'
     * vero prima del self-test, non dopo.
     *
     * Perche' in emulazione non si vedeva: l'8042 di QEMU gestisce 0xAA
     * restituendo 0x55 e aggiornando i flag di stato, ma NON tocca il
     * proprio registro di modo. Il bit di interrupt resta come il BIOS
     * l'aveva lasciato, e tutto sembra funzionare.
     *
     * Read-modify-write invece di scrivere un valore fisso: il byte
     * contiene anche impostazioni della seconda porta PS/2 e il system
     * flag, che non ci riguardano e non vanno calpestati.
     * ===================================================================== */
    {
        /* ! SI SCRIVE E POI SI RILEGGE, FINCHE' NON TORNA — e fino al
         * 2 settembre 2026 si scriveva e basta.
         *
         * Il difetto e' rimasto invisibile per un mese perche' in emulazione
         * la scrittura riesce sempre. Su un Pentium II vero no: il
         * configuration byte letto DOPO la scrittura aveva ancora l'IRQ1
         * spento, e il sintomo era una tastiera completamente muta con il
         * driver che diceva di essere partito bene. Una scrittura su un chip
         * che ha appena subito un'autodiagnosi non e' un fatto: e' una
         * richiesta, e va verificata.
         *
         * ! E SE NON TORNA DOPO TRE TENTATIVI, LO SI DICE. Un driver che
         * fallisce in silenzio su una macchina senza tastiera e' un driver
         * che non si puo' interrogare: il messaggio e' l'unico canale
         * rimasto, ed e' scritto perche' si capisca senza avere il sorgente
         * davanti. */
        int cfg = -1, letto = -1, tentativo;

        for (tentativo = 0; tentativo < 3; tentativo++) {
            kbc_wait_write();
            ioport_out(KBC_CMD, KBC_CMD_READ_CFG);
            cfg = kbc_wait_read_ms(KBC_TMO_CFG);

            if (cfg < 0) {
                printf("kbd: lettura del configuration byte fallita, "
                       "uso il ripiego 0x%x\n", KBC_CFG_FALLBACK);
                cfg = KBC_CFG_FALLBACK;
            }

            cfg |=  KBC_CFG_KBD_INT;      /* IRQ1: senza questo, tastiera muta */
            cfg &= ~KBC_CFG_KBD_CLOCK;    /* il bit ALTO significa "disabilitato" */
            cfg |=  KBC_CFG_TRANSLATE;    /* le tabelle qui sopra sono set 1 */
            /* La seconda porta, cioe' il mouse. Stesso registro: si scrive una
             * volta sola per tutti e due, che e' il motivo per cui il mouse si
             * accende qui e non in mouse_hw_init(). */
            cfg |=  KBC_CFG_AUX_INT;      /* IRQ12 */
            cfg &= ~KBC_CFG_AUX_CLOCK;    /* anche qui il bit ALTO disabilita */

            kbc_wait_write();
            ioport_out(KBC_CMD, KBC_CMD_WRITE_CFG);
            kbc_wait_write();
            ioport_out(KBC_DATA, (unsigned char)cfg);

            /* La verifica. I tre bit che contano per la tastiera: interrupt,
             * clock acceso, traduzione al set 1. Gli altri li lasciamo
             * decidere al controller. */
            kbc_wait_write();
            ioport_out(KBC_CMD, KBC_CMD_READ_CFG);
            letto = kbc_wait_read_ms(KBC_TMO_CFG);

            if (letto >= 0 &&
                (letto & KBC_CFG_KBD_INT) &&
                !(letto & KBC_CFG_KBD_CLOCK) &&
                (letto & KBC_CFG_TRANSLATE)) break;

            printf("kbd: configuration byte non accettato (voluto 0x%x, "
                   "riletto 0x%x), ritento\n", cfg, letto);
        }

        if (letto < 0 ||
            !(letto & KBC_CFG_KBD_INT) ||
            (letto & KBC_CFG_KBD_CLOCK) ||
            !(letto & KBC_CFG_TRANSLATE)) {
            printf("kbd: ! IL CONTROLLER NON TIENE LA CONFIGURAZIONE "
                   "(0x%x).\n", letto);
            if (letto >= 0 && !(letto & KBC_CFG_KBD_INT))
                printf("     IRQ1 spento: nessun tasto verra' annunciato.\n");
            if (letto >= 0 && !(letto & KBC_CFG_TRANSLATE))
                printf("     Traduzione al set 1 spenta: usciranno lettere\n"
                       "     sbagliate e Invio non funzionera'.\n");
        } else {
            printf("kbd: configuration byte 0x%x (IRQ1, clock, traduzione)\n",
                   letto);
        }

        /* ! I DUE BIT DELLA SECONDA PORTA SI SCRIVEVANO E NON SI GUARDAVANO
         * PIU'. La verifica qui sopra controlla i tre bit della tastiera, che
         * sono quelli per cui era stata scritta; AUX_INT e AUX_CLOCK uscivano
         * dal ciclo senza che nessuno sapesse se il controller li avesse presi.
         * Un mouse che non risponde perche' la sua porta non e' mai stata
         * accesa e uno che non c'e' danno lo stesso identico silenzio. */
        if (letto >= 0 &&
            (!(letto & KBC_CFG_AUX_INT) || (letto & KBC_CFG_AUX_CLOCK))) {
            printf("kbd: ! la SECONDA porta non ha preso la configurazione "
                   "(0x%x):\n", letto);
            if (!(letto & KBC_CFG_AUX_INT))
                printf("     IRQ12 spento: nessun movimento verra' annunciato.\n");
            if (letto & KBC_CFG_AUX_CLOCK)
                printf("     clock spento: il mouse non puo' nemmeno "
                       "rispondere.\n");
        }
    }

    /* Abilita la scansione (comando alla tastiera, non al controller) */
    kbc_wait_write();
    ioport_out(KBC_DATA, KBC_CMD_ENABLE_SCAN);
    result = kbc_wait_read_ms(KBC_TMO_ACK);
    if (result != 0xFA) {
        printf("kbd: ACK enable-scan non ricevuto (0x%x)\n", result);
    }

    kbd_set_leds(0x00);
}

/* =============================================================================
 * main — loop di servizio
 *
 * Un solo punto di attesa per tutto il driver: ipc_recv(). Ci arrivano
 * due cose diverse, distinguibili dal mittente:
 *   - sender_pid == IPC_SENDER_KERNEL (0) e type == IPC_TYPE_IRQ_NOTIFY
 *     → notifica hardware: c'è (probabilmente) roba da leggere in 0x60
 *   - qualunque altro mittente → richiesta di un client
 *
 * argc/argv sono ignorati: kernel_main carica i driver con elf_load
 * diretto, non via sys_spawn, quindi lo stack iniziale non contiene un
 * vero vettore di argomenti.
 * ============================================================================= */
int main(int argc, char **argv)
{
    IpcMessage    meta;
    unsigned char payload[64];
    int           rc, i;
    char          scelta[KBD_MAP_NOME_MAX];

    console_buffer_inizia();

    /* =====================================================================
     * La disposizione: prima kernel.cfg, poi la riga di comando.
     *
     *     [kernel]
     *     keymap = it
     *
     * ! SI LEGGE LA CONFIGURAZIONE PRIMA DI REGISTRARSI, cioe' prima che
     * qualcuno possa digitare. Farlo dopo darebbe una finestra — corta,
     * ma reale — in cui i primi tasti battuti vengono tradotti con la
     * disposizione sbagliata, e sono proprio i tasti dell'autoexec.
     *
     * ! UN NOME SCONOSCIUTO NON E' FATALE. Si dice e si tiene `us`: una
     * tastiera muta perche' la configurazione ha un refuso e' un sistema
     * che non si puo' usare nemmeno per correggere quel refuso.
     * ===================================================================== */
    scelta[0] = '\0';
    if (getconf("keymap", scelta, sizeof(scelta)) < 0) scelta[0] = '\0';

    /* voce 24: nothing to install, says who starts it */
    if (argc == 2 && (strcmp(argv[1], "-install") == 0 || strcmp(argv[1], "-remove") == 0))
        return driver_chi_accende("kbd.drv", "lo carica il kernel da [modules] di /boot/kernel.cfg (kbd = /dev/kbd.drv, scritto da hwconfig)");

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-k") == 0 && i + 1 < argc) {
            strncpy(scelta, argv[++i], sizeof(scelta) - 1);
            scelta[sizeof(scelta) - 1] = '\0';
        } else if (strcmp(argv[i], "-i") == 0) {
            /* La convenzione comune a tutti i driver: sonda, dice cosa ha
             * trovato ed esce con 0 se si applica a questa macchina.
             *
             * ! QUI LA RISPOSTA E' SEMPRE SI', E VA DETTO PERCHE'. Non
             * c'e' niente da sondare: il controllore 8042 e' parte del
             * chipset di ogni PC x86, non sta su un bus che si possa
             * interrogare, e non esiste un registro che risponda «non ci
             * sono». Fingere una sonda che puo' fallire darebbe una
             * macchina senza tastiera ogni volta che la finta sbaglia —
             * e su quella macchina non si potrebbe nemmeno correggere
             * l'errore. Un `si'` onesto e dichiarato vale di piu'. */
            if (scelta[0] != '\0') keymap_scegli(scelta);
            printf("kbd: tastiera PS/2 (controllore 8042), disposizione '%s'\n",
                   g_map->nome);
            printf("     Presente su ogni PC x86: questo driver serve sempre.\n");
            return 0;
        }
    }

    if (scelta[0] != '\0' && keymap_scegli(scelta) < 0)
        printf("kbd: disposizione '%s' sconosciuta, uso '%s'. "
               "`keymap` le elenca.\n", scelta, g_map->nome);

    rc = ipc_register(KBD_SERVICE_NAME);
    if (rc < 0) {
        printf("kbd: ipc_register('%s') fallita (%d) - esco\n",
               KBD_SERVICE_NAME, rc);
        return 1;
    }
    /* only root and who sits at a console (kernel 0.359, voce 111 4b) */
    ipc_filtro(IPC_FILTRO_CONSOLE);

    rc = ioport_bind(KBC_PORT_BASE, KBC_PORT_COUNT);
    if (rc < 0) {
        printf("kbd: ioport_bind(0x%x,%u) fallita (%d) - esco\n",
               KBC_PORT_BASE, KBC_PORT_COUNT, rc);
        return 1;
    }

    kbc_cerca();
    if (g_kbc_manca) {
        snprintf(g_mouse_perche, sizeof(g_mouse_perche), "nessun controllore 8042");
        printf("kbd: nessun controllore PS/2 su questa macchina: tastiera e mouse solo USB\n");
        goto pronto;
    }
    kbd_hw_init();

    /* =====================================================================
     * ! PRIMA LA TASTIERA, POI IL MOUSE — e fino al 2 settembre 2026 era il
     * contrario.
     *
     * irq_bind() smaschera l'IRQ nel PIC: da qui in poi gli IRQ1 arrivano. Va
     * fatto DOPO kbd_hw_init(), che genera traffico sul KBC (ACK del
     * self-test, ACK di enable-scan) che non vogliamo scambiare per input
     * dell'utente. Ma va fatto PRIMA di toccare il mouse, e questo e' il
     * punto: l'inizializzazione della seconda porta parla con un dispositivo
     * che su moltissime macchine NON C'E', e ogni suo passo costa un timeout.
     * Con l'ordine di prima, tutto quel tempo passava con la tastiera ancora
     * non rivendicata — e se qualcosa fosse andato storto li' dentro, la
     * tastiera non sarebbe mai stata rivendicata affatto.
     *
     * La regola generale: cio' che serve SEMPRE non aspetta cio' che serve
     * a volte.
     * ===================================================================== */
    rc = irq_bind(KBD_IRQ);
    if (rc < 0) {
        printf("kbd: irq_bind(%u) fallita (%d) - esco\n", KBD_IRQ, rc);
        return 1;
    }

    /* Un tasto premuto fra kbd_hw_init() e irq_bind() lascia OBF alto
     * senza aver prodotto un fronte utile: senza questa drenata iniziale
     * il KBC resterebbe zittito per sempre. */
    kbd_drain();

    /* Il mouse PS/2, sulla seconda porta dello stesso controller. Assente
     * non e' un errore: moltissime macchine non ne hanno uno, e la tastiera
     * non c'entra niente. */
    g_mouse_c_e = mouse_hw_init();
    if (g_mouse_c_e) {
        rc = irq_bind(MOUSE_IRQ);
        if (rc < 0) {
            printf("kbd: irq_bind(%u) per il mouse fallita (%d) - "
                   "vado avanti senza\n", MOUSE_IRQ, rc);
            snprintf(g_mouse_perche, sizeof(g_mouse_perche),
                     "il mouse ha risposto, ma IRQ12 e' gia' di qualcun "
                     "altro (%d)", rc);
            g_mouse_c_e = 0;
        }
    }

    /* ! LA RAGIONE SI STAMPA SEMPRE, ANCHE QUANDO VA BENE. Una riga che compare
     * solo in caso di guasto insegna a non leggere quel che scorre all'avvio;
     * una che c'e' sempre si nota quando cambia. E su una macchina senza mouse
     * questa riga e' l'unica differenza fra «non ce n'e' uno» e «ce n'e' uno e
     * non l'ho svegliato». */
    printf("kbd: mouse PS/2: %s\n", g_mouse_perche);

    /* =====================================================================
     * ! SE IL MOUSE NON C'E', LA SUA PORTA SI SPEGNE — e non e' pulizia.
     *
     * Le due porte del controller condividono UN SOLO buffer di uscita. Con
     * la seconda porta accesa e il suo interrupt abilitato — che e' come
     * kbd_hw_init() lascia il byte di configurazione, 0x43 — un byte
     * proveniente da li' riempie quel buffer; e finche' OBF resta alto il
     * controller NON consegna piu' niente dalla tastiera.
     *
     * Se il mouse c'e', quel byte lo raccoglie il gestore di IRQ12. Se non
     * c'e', nessuno ha rivendicato IRQ12: il byte resta li' per sempre e la
     * TASTIERA muore, con il driver vivo, il byte di configurazione
     * verificato e nessun errore da nessuna parte. Un guasto che non
     * assomiglia alla sua causa — e una porta lasciata accesa «tanto non c'e'
     * niente attaccato» e' esattamente il genere di cosa che su hardware vero
     * qualcosa attaccato ce l'ha: rumore, un residuo del BIOS, un touchpad
     * che risponde tardi.
     * ===================================================================== */
    if (!g_mouse_c_e) {
        int cfg;

        kbc_wait_write();
        ioport_out(KBC_CMD, KBC_CMD_AUX_DISABLE);

        kbc_wait_write();
        ioport_out(KBC_CMD, KBC_CMD_READ_CFG);
        cfg = kbc_wait_read_ms(KBC_TMO_CFG);

        if (cfg >= 0) {
            cfg &= ~KBC_CFG_AUX_INT;      /* niente IRQ12 */
            cfg |=  KBC_CFG_AUX_CLOCK;    /* il bit ALTO disabilita la porta */

            kbc_wait_write();
            ioport_out(KBC_CMD, KBC_CMD_WRITE_CFG);
            kbc_wait_write();
            ioport_out(KBC_DATA, (unsigned char)cfg);

            printf("kbd: nessun mouse PS/2, seconda porta spenta "
                   "(config 0x%x)\n", cfg);
        } else {
            printf("kbd: nessun mouse PS/2, seconda porta spenta\n");
        }

        /* E si svuota di nuovo: la sequenza qui sopra puo' aver lasciato
         * un byte, e un byte fermo nel buffer zittisce la tastiera. */
        kbd_drain();
    }

pronto:
    /* Messaggio di avvio solo se il boot è verboso: con verboseboot=0
     * questa riga sarebbe l'unica a sfuggire al silenzio, perché non
     * passa da klog() del kernel ma è una write() di un processo ring3 —
     * il filtro di livello del kernel non la vede nemmeno. I messaggi di
     * errore qui sopra restano invece sempre stampati. */
    if (verboseboot()) {
        printf("kbd: servizio '%s' pronto (IRQ%u, porte 0x%x-0x%x, PID %d)\n",
               KBD_SERVICE_NAME, KBD_IRQ, KBC_PORT_BASE,
               KBC_PORT_BASE + KBC_PORT_COUNT - 1, getpid());
    }

    for (;;) {
        /* =====================================================================
         * ! SI ASPETTA CON UNA SCADENZA, E ALLO SCADERE SI SVUOTA IL KBC.
         *
         * Le due porte del controller condividono UN SOLO buffer di uscita: un
         * byte fermo li' dentro tiene alto OBF, e finche' OBF e' alto il
         * controller NON consegna piu' NIENTE — nemmeno dalla tastiera. Quel
         * byte lo toglie kbd_drain(), che pero' fino al 15 settembre 2026 si
         * chiamava SOLO all'arrivo di un interrupt: se l'interrupt che doveva
         * annunciarlo non arriva, non arriva nemmeno chi lo toglierebbe, e la
         * tastiera resta muta per sempre.
         *
         * ! NON E' UN CASO DI SCUOLA: E' SUCCESSO SU UN ACER ASPIRE 3000. Da
         * quando kbd 0.002 riprova il reset del touchpad tre volte, quel
         * touchpad RISPONDE — al secondo giro — mentre prima veniva dichiarato
         * assente e la sua porta si spegneva. Rispondendo, la porta resta
         * accesa e lui comincia a mandare pacchetti: se l'IRQ12 non arriva al
         * driver, il primo pacchetto zittisce la tastiera. Il sintomo e'
         * proprio quello visto: compare l'invito, compare la riga «mouse PS/2:
         * ha risposto al giro 2», e da li' in poi non risponde piu' niente.
         *
         * ! CINQUANTA MILLISECONDI SONO LA SCELTA, e vale la pena dire perche'.
         * Sono abbastanza radi da non pesare — venti risvegli al secondo su un
         * processo che per il resto dorme — e abbastanza fitti da non farsi
         * notare: un tasto che arrivasse solo per questa strada si vedrebbe
         * nel caso peggiore dopo cinquanta millesimi di secondo.
         *
         * ! E NON SOSTITUISCE GLI INTERRUPT: LI COPRE. Quando l'IRQ arriva —
         * cioe' quasi sempre — questo giro non trova niente da fare e costa una
         * lettura di porta.
         * ===================================================================== */
        if (ipc_recv_timeout(&meta, payload, sizeof(payload), 50) < 0) {
            kbd_drain();
            attiva_segui();
            try_serve_reader(g_attiva);
            try_serve_keyreader(g_attiva);
            ml_servi();
            continue;
        }

        /* ! PRIMA DI GUARDARE IL MESSAGGIO, SI GUARDA CHI E' DAVANTI. Qualunque
         * cosa questo ciclo faccia dopo — tradurre uno scancode, consegnare una
         * riga, accettare una READKEY — la fa su g_attiva, e g_attiva puo'
         * essere rimasta indietro perche' a commutare e' stato qualcun altro.
         * Vedi attiva_segui(). Sta qui e non dentro i singoli rami perche' un
         * ramo aggiunto domani se ne dimenticherebbe. */
        attiva_segui();

        if (meta.sender_pid == IPC_SENDER_KERNEL &&
            meta.tipo == IPC_TYPE_IRQ_NOTIFY) {
            kbd_drain();

            /* ! RIAPRIRE LA LINEA, E FARLO DOPO AVER SVUOTATO IL KBC.
             *
             * Da agosto 2026 il kernel MASCHERA l'IRQ prima di consegnare
             * la notifica (vedi kernel/arch/x86/isr.c): senza questa
             * chiamata la tastiera funzionerebbe per un tasto solo e poi
             * resterebbe muta per sempre.
             *
             * L'ordine conta. Se si riaprisse prima di kbd_drain(), il
             * byte sarebbe ancora nel buffer di uscita del KBC e su una
             * macchina dove OBF tiene alta la linea l'interrupt
             * ripartirebbe subito — cioe' esattamente la tempesta che il
             * mascheramento serve a evitare. Prima si svuota, poi si
             * riapre. */
            /* ! SI RIAPRE L'IRQ CHE E' ARRIVATO, non sempre l'1. Da quando
             * c'e' anche il mouse ne arrivano due, e riaprire sempre il
             * primo lascerebbe l'IRQ12 mascherato per sempre dopo il primo
             * movimento: il mouse funzionerebbe per un pacchetto e poi
             * basta. Il numero e' nel payload della notifica. */
            {
                unsigned int quale = KBD_IRQ;
                if (meta.len >= sizeof(unsigned int))
                    memcpy(&quale, payload, sizeof(unsigned int));
                irq_done(quale);
            }

            /* Solo la console in primo piano riceve input, quindi solo
             * lei puo' avere qualcosa di nuovo da consegnare. */
            try_serve_reader(g_attiva);
            try_serve_keyreader(g_attiva);
            ml_servi();
            continue;
        }

        if (meta.tipo == KBD_MSG_SCANCODE) {
            /* Byte di un'altra sorgente — oggi la tastiera USB — trattati
             * esattamente come se venissero dall'8042. Vedi kbd_proto.h. */
            unsigned int i;

            for (i = 0; i < meta.len && i < sizeof(payload); i++)
                kbd_process_scancode(payload[i]);

            try_serve_reader(g_attiva);
            try_serve_keyreader(g_attiva);
            continue;
        }

        if (meta.tipo == MOUSE_MSG_LEGGI) {
            unsigned int attendi = 0;

            if (meta.len >= sizeof(unsigned int))
                memcpy(&attendi, payload, sizeof(unsigned int));

            /* Con attendi=0 si risponde sempre, anche se non e' successo
             * niente: e' il modo di chiedere «dove sono i bottoni adesso»
             * senza restare appesi.
             * ! (0.015) OGNI PROGRAMMA HA IL SUO ATTENDENTE E LA SUA SOMMA:
             * prima uno solo, e l'ultimo vinceva - gpm alla console e il
             * server a finestre si sarebbero rubati il puntatore. */
            ml_leggi(meta.sender_pid, attendi, g_mouse_c_e);
            continue;
        }

        if (meta.tipo == KBD_MSG_SETMODE) {
            KbdSetMode m;

            m.modo    = KBD_MODE_COOKED;
            m.console = 0;

            if (meta.len >= sizeof(unsigned)) {
                memcpy(&m.modo, payload, sizeof(unsigned));
                if (meta.len >= sizeof(KbdSetMode)) {
                    memcpy(&m.console, payload + sizeof(unsigned), sizeof(unsigned));
                }
                if (m.console >= KBD_N_CONSOLE) m.console = 0;
                kbd_set_mode(m.console, m.modo);

                /* Chi torna in cooked lascia dietro di sé un'eventuale
                 * READKEY mai soddisfatta: la si dimentica qui,
                 * altrimenti il primo tasto della sessione successiva
                 * finirebbe a un destinatario che non lo aspetta più. */
                if (!g_c[m.console].raw) g_c[m.console].keyreader_pid = 0;
            }
            continue;
        }

        /* =================================================================
         * Disposizione della tastiera
         *
         * ! SI RISPONDE SEMPRE, anche a una richiesta sbagliata. Chi
         * chiede resta fermo in ipc_recv finche' non gli si risponde, e
         * un `keymap xx` con un refuso non deve piantare il programma che
         * doveva segnalare il refuso.
         * ================================================================= */
        if (meta.tipo == KBD_MSG_SETMAP || meta.tipo == KBD_MSG_GETMAP) {
            KbdMapInfo info;
            int        i, off = 0;

            memset(&info, 0, sizeof(info));
            info.esito = 0;

            if (meta.tipo == KBD_MSG_SETMAP) {
                KbdSetMap s;

                memset(&s, 0, sizeof(s));
                if (meta.len >= sizeof(s)) memcpy(&s, payload, sizeof(s));
                s.nome[KBD_MAP_NOME_MAX - 1] = '\0';

                if (keymap_scegli(s.nome) < 0) info.esito = -EINVAL;
                else printf("kbd: disposizione '%s' (%s)\n",
                            g_map->nome, g_map->descrizione);
            }

            strncpy(info.attiva, g_map->nome, sizeof(info.attiva) - 1);
            strncpy(info.descrizione, g_map->descrizione,
                    sizeof(info.descrizione) - 1);
            info.n = (unsigned int)KEYMAP_N;

            for (i = 0; i < KEYMAP_N; i++) {
                const char *s = g_keymaps[i].nome;

                if (off > 0 && off < (int)sizeof(info.elenco) - 1)
                    info.elenco[off++] = ' ';
                while (*s && off < (int)sizeof(info.elenco) - 1)
                    info.elenco[off++] = *s++;
            }
            info.elenco[off] = '\0';

            ipc_send(meta.sender_pid, KBD_MSG_MAPINFO, &info, sizeof(info));
            continue;
        }

        if (meta.tipo == KBD_MSG_READKEY) {
            unsigned n = 0, v = 0;

            if (meta.len >= sizeof(unsigned)) memcpy(&n, payload, sizeof(unsigned));
            if (meta.len >= sizeof(KbdLeggiTasto))
                memcpy(&v, payload + sizeof(unsigned), sizeof(unsigned));
            if (n >= KBD_N_CONSOLE) n = 0;

            if (!g_c[n].raw) {
                /* In cooked non ci sono eventi da consegnare. Non si
                 * risponde: il client resterebbe comunque bloccato in
                 * ipc_recv, ma inventargli un tasto sarebbe peggio. */
                printf("kbd: READKEY da PID %u su console %u in cooked, ignorata\n",
                       meta.sender_pid, n);
                continue;
            }

            g_c[n].keyreader_pid = meta.sender_pid;
            g_c[n].keyreader_v2  = (v >= KBD_TASTI_V2);

            /* Servito solo se e' la console in primo piano. Sulle altre
             * la richiesta resta pendente e verra' onorata alla
             * commutazione: e' cosi' che un editor su una console
             * nascosta se ne sta fermo invece di rubare i tasti a chi
             * sta davvero digitando. */
            if (n == g_attiva) try_serve_keyreader(n);
            continue;
        }

        if (meta.tipo == KBD_MSG_VOCE) {          /* KDGKBENT, KDGETLED (0.015) */
            KbdVoce v;

            if (meta.len < sizeof(v)) continue;
            memcpy(&v, payload, sizeof(v));
            v.valore = kbd_voce_linux(v.tabella, v.indice);
            v.led    = g_leds & 7u;
            ipc_send(meta.sender_pid, KBD_MSG_VOCE_R, &v, sizeof(v));
            continue;
        }

        if (meta.tipo == KBD_MSG_SETTERM) {
            KbdSetTerm t;
            if (meta.len < sizeof(t)) continue;
            memcpy(&t, payload, sizeof(t));
            if (t.console >= KBD_N_CONSOLE) continue;
            imposta_term(t.console, t.modi, t.min);
            try_serve_reader(t.console);
            continue;
        }

        if (meta.tipo == KBD_MSG_READLINE) {
            KbdReadLineT r;

            r.max     = KBD_LINE_MAX;
            r.console = 0;
            r.modi    = 0;
            r.min     = 1;

            if (meta.len >= sizeof(unsigned)) {
                memcpy(&r.max, payload, sizeof(unsigned));
                if (meta.len >= sizeof(KbdReadLine)) {
                    memcpy(&r.console, payload + sizeof(unsigned), sizeof(unsigned));
                }
                if (meta.len >= sizeof(KbdReadLineT)) {
                    memcpy(&r.modi, payload + 2 * sizeof(unsigned), sizeof(unsigned));
                    memcpy(&r.min,  payload + 3 * sizeof(unsigned), sizeof(unsigned));
                }
            }
            if (r.max == 0 || r.max > KBD_LINE_MAX) r.max = KBD_LINE_MAX;
            if (r.console >= KBD_N_CONSOLE) r.console = 0;

            /* Una richiesta di riga mentre quella console e' in raw
             * significa che il programma a schermo intero non c'e' piu' —
             * e' la shell che ha ripreso il prompt. Vedi kbd_proto.h: e'
             * la seconda delle due reti di sicurezza contro una console
             * lasciata muta. */
            if (g_c[r.console].raw) {
                printf("kbd: READLINE su console %u in raw, ripristino cooked\n",
                       r.console);
                kbd_set_mode(r.console, KBD_MODE_COOKED);
                g_c[r.console].keyreader_pid = 0;
            }

            /* Un solo lettore per console. Se ne arriva un secondo, il
             * nuovo sostituisce il vecchio — che resterebbe comunque
             * bloccato in ipc_recv. Segnalato perche' e' una situazione
             * che non dovrebbe capitare: su ogni console c'e' una shell
             * sola, e legge in modo sincrono. */
            if (g_c[r.console].reader_pid != 0 &&
                g_c[r.console].reader_pid != meta.sender_pid) {
                printf("kbd: su console %u la richiesta di PID %u sostituisce "
                       "quella di PID %u\n",
                       r.console, meta.sender_pid, g_c[r.console].reader_pid);
            }
            /* The modes come with the request: a kbd.drv started after the
             * program set them still learns them here. */
            if ((g_c[r.console].term ^ r.modi) & ~KBD_T_SUBITO || g_c[r.console].tmin != r.min)
                imposta_term(r.console, r.modi, r.min);

            /* ! «ANSWER NOW» FROM A CONSOLE THAT IS NOT IN FRONT IS ANSWERED
             * NOW, EMPTY: it is not served until it comes to the front, and a
             * VMIN=0 read must not wait for that. */
            if ((r.modi & KBD_T_SUBITO) && r.console != g_attiva) {
                ipc_send(meta.sender_pid, KBD_MSG_LINE, "", 0);
                continue;
            }

            g_c[r.console].reader_pid    = meta.sender_pid;
            g_c[r.console].reader_max    = r.max;
            g_c[r.console].reader_subito = (r.modi & KBD_T_SUBITO) != 0;

            /* Potrebbe esserci già type-ahead pronto: non aspettare un
             * altro tasto per consegnarlo. Ma solo se e' la console in
             * primo piano — sulle altre la richiesta resta in attesa. */
            if (r.console == g_attiva) try_serve_reader(r.console);
            continue;
        }

        printf("kbd: messaggio ignoto type=%u da PID %u\n",
               meta.tipo, meta.sender_pid);
    }

    /* non raggiunto */
}
