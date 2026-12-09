/* =============================================================================
 * bin/login/login.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Chiede chi sei, e se la risposta torna avvia la shell.
 *
 * -----------------------------------------------------------------------------
 * ! E' UN CICLO, ED E' TUTTO IL PUNTO
 *
 * Fino ad agosto 2026 il kernel lanciava /bin/sh direttamente su ogni
 * console. `exit` faceva quello che deve fare — terminava la shell — e la
 * console restava morta: nessuno la riapriva, perche' nessuno stava
 * guardando. Su una macchina con quattro console bastavano quattro `exit`
 * per non avere piu' modo di dare un comando.
 *
 * Qui la shell e' un FIGLIO dentro un ciclo. Quando esce, il ciclo
 * ricomincia dalla richiesta di accesso. Non c'e' nessun caso speciale per
 * `exit`, nessun messaggio da intercettare, nessuna scorciatoia: uscire
 * dalla shell E' tornare al login, per come sono fatte le cose.
 *
 * ! QUESTO PROGRAMMA NON DEVE USCIRE MAI. Se uscisse, la console tornerebbe
 * morta esattamente come prima — e stavolta senza nemmeno la shell. Ogni
 * errore qui dentro si riferisce e si ricomincia; nessuno rende da main().
 *
 * ! EXCEPT ON A PTY (0.004, 16 October 2026): a remote session (telnetd runs
 * login on a pseudo-terminal) ENDS when its shell does - `exit` over telnet
 * must disconnect, and it used to bring back the login prompt. telnetd closes
 * the connection when login exits. Three wrong logins end it too, as SSH
 * does. On a console nothing changes.
 *
 * -----------------------------------------------------------------------------
 * IL FILE DEGLI UTENTI
 *
 *     /boot/utenti   nome:uid:gid            0644, lo legge chiunque
 *     /boot/ombra    nome:sale:impronta      0600, solo root
 *
 * ! DUE FILE E NON UNO, ed e' il motivo per cui Unix ha /etc/passwd e
 * /etc/shadow separati. Con tutto in un file solo bisogna scegliere fra due
 * mali: leggibile da tutti — e allora chiunque si porta via le impronte e
 * prova candidati con comodo — oppure leggibile solo da root, e allora
 * NESSUNO PUO' PIU' TRADURRE UN uid IN UN NOME. Si e' visto subito: `id`
 * rispondeva «uid=1000(uid1000)» a un utente che si chiamava mario.
 *
 * I nomi sono pubblici perche' servono a chiunque; le impronte sono di root
 * perche' non servono a nessun altro.
 *
 * ! L'uid E' NEL FILE, dal 17 agosto 2026. Prima non c'era e non serviva:
 * login autenticava e basta, e la shell girava comunque da root. Adesso la
 * shell NASCE dell'utente — spawn_utente() — e per lanciarla bisogna sapere
 * chi e'.
 *
 * ! root E' uid 0 PER DEFINIZIONE, e non e' una convenzione di questo file: e'
 * il numero che vfs_permesso() lascia passare dappertutto. Un utente normale
 * comincia da 1000, come su ogni Unix, cosi' i numeri bassi restano liberi per
 * i conti di servizio che un giorno serviranno.
 *
 * `impronta` e' lo SHA-256 di "sale:password" in esadecimale. Il sale rende
 * diverse due impronte di password uguali e impedisce le tabelle
 * precalcolate. La password non tocca mai il disco.
 *
 * ! SHA-256 NON E' UNA FUNZIONE DI DERIVAZIONE DI CHIAVI, ed e' bene che
 * stia scritto anche qui: e' veloce per costruzione, quindi chi si porta via
 * questo file puo' provare molti candidati al secondo. Il sale non lo
 * rallenta. Un vero irrobustimento (molte iterazioni, o memoria dura) e' il
 * passo successivo, e cambiera' il formato di questo file.
 *
 * ! E IL FILE NON E' PROTETTO. EX-OS non ha ancora i permessi sui file:
 * chiunque puo' leggerlo, e chiunque puo' riscriverlo. L'autenticazione qui
 * serve a separare gli utenti e a non lasciare una macchina aperta a chi ci
 * si siede davanti, non a resistere a chi ha gia' un programma in esecuzione
 * sul sistema. Dirlo e' meglio che lasciarlo credere.
 * ============================================================================= */

#include "libc.h"
#include "kbd_proto.h"
#include "exuser.h"
#include "exos_ambiente.h"

/* +0.001 a ogni modifica: `login -version` la stampa. Vedi EX_VERSIONE in libc.h. */
EX_VERSIONE("login", "0.010");   /* 0.010: /boot/ambiente.cfg and ~/.ambiente (voce 170); 0.009: the graphical login after avvio.sh when kernel.cfg says logo = 1 (voce 150) */

#define UTENTI     "/boot/utenti"    /* nome:uid:gid — pubblico */
#define OMBRA      "/boot/ombra"     /* nome:sale:impronta — di root */
#define NOME_MAX   EXUSER_NOME_MAX
#define PASS_MAX   EXUSER_PASS_MAX

/* La shell da lanciare a chi entra: la si puo' cambiare da riga di comando. */
static char g_shell[128] = "/bin/sh";

/* =============================================================================
 * SIAMO L'ACCENSIONE DELLA MACCHINA, O UNA SESSIONE ARRIVATA DAL CAVO?
 *
 * ! LA DIFFERENZA E' TUTTA QUI DENTRO, E FINO AL 15 SETTEMBRE 2026 QUESTO
 * PROGRAMMA NON SE LA PONEVA. Lo stesso login lo lancia il kernel su ogni
 * console e lo lancia `telnetd` su uno pseudo-terminale, e le due cose si
 * somigliano solo a guardarle da lontano: la prima e' l'avvio del SISTEMA —
 * accende i driver, prende la tastiera, poi chiede chi sei — la seconda e' un
 * ospite che bussa a una macchina gia' accesa.
 *
 * ! IL CONTROLLO C'ERA E NON BASTAVA. avvio_di_sistema() si fermava alla
 * console 0 (`ci.mia != 0`), ma un processo nato dentro un pty la console la
 * EREDITA da chi l'ha avviato: per telnetd lanciato all'accensione quella
 * console e' proprio la zero, e il controllo diceva di si'. Il risultato era
 * che ogni accesso da telnet rieseguiva /boot/avvio.sh — pci.drv, netdetect,
 * dhcp, un SECONDO telnetd sulla porta gia' occupata, i driver USB — e login
 * stava ad aspettare che finisse. Il sintomo, dall'altra parte del cavo: due
 * righe di messaggi dei driver e poi il silenzio, con la sessione che non
 * arrivava mai a chiedere il nome.
 *
 * ! E LA TASTIERA FISICA NON E' DI CHI ARRIVA DALLA RETE. exuser_prendi_console()
 * dichiara il chiamante in primo piano sulla console del processo, e su un pty
 * quella console e' ancora quella di chi sta seduto davanti alla macchina:
 * un login remoto le rubava i tasti, e la shell locale restava a leggere zero
 * byte — un prompt che non risponde piu', senza un messaggio.
 *
 * Su un pty non c'e' ne' l'una ne' l'altra cosa da fare: l'eco e la misura le
 * fa la disciplina di linea, e il sistema e' acceso da un pezzo.
 * ========================================================================== */
static int su_un_pty(void)
{
    return pty_ctl(0, PTY_CTL_LEGGI_MISURA, 0) >= 0;
}

/* La console fisica si prende solo se e' la propria. Vedi qui sopra. */
static void console_mia(void)
{
    if (!su_un_pty()) exuser_prendi_console();
}

/* ! LA CONSOLE SI RIVENDICA, NON SI EREDITA. Il driver di tastiera
 * consegna i tasti al processo dichiarato in primo piano su quella
 * console, e chi non si dichiara non riceve niente: il prompt compariva e
 * restava li' per sempre, senza un errore, perche' nessuno stava
 * ascoltando. La shell lo fa da sempre (sh_setfg in bin/sh/shell.c);
 * login, che il kernel lancia al suo posto, deve farlo per se'.
 *
 * Va rifatto anche DOPO ogni figlio: mentre gira la shell il primo piano
 * e' suo, e quando finisce va ripreso o la richiesta di accesso
 * successiva resterebbe muta. */
/* ! TUTTO CIO' CHE RIGUARDA L'ARCHIVIO DEGLI UTENTI E' PASSATO IN
 * lib/exuser IL 19 AGOSTO 2026, quando gli utenti sono diventati tre: questo
 * login, `install` che crea il primo conto sul disco che sta preparando, e
 * `su` che verifica per alzarsi a root. Il codice e' stato SPOSTATO, non
 * riscritto — riscrivere un archivio di password vuol dire rifare gli stessi
 * errori con numeri diversi.
 *
 * Qui restano soltanto le cose che sono di login e di nessun altro: la lista
 * di chi e' ammesso, l'avvio della shell, e il ciclo. */
/* =============================================================================
 * crea_utente — la stessa domanda, in due situazioni diverse
 *
 * ! `primo` DICE SE E' IL PRIMO CONTO DELLA MACCHINA, e non e' un dettaglio di
 * cortesia: la stessa funzione la usa l'avvio di un sistema nuovo, dove non
 * c'e' NESSUNO e senza un conto non si va avanti, e `login -a`, dove i conti
 * ci sono e se ne aggiunge uno.
 *
 * ! FINO AL 24 AGOSTO 2026 IL CARTELLO ERA UNO SOLO, e `login -a` su una
 * macchina piena di utenti annunciava «Sistema nuovo: non c'e' ancora nessun
 * utente». Il comportamento era giusto — l'uid lo sceglie exuser_prossimo_uid()
 * — ma il messaggio diceva il falso, e un messaggio falso e' peggio di un
 * messaggio assente: chi lo legge si chiede cosa e' successo all'archivio.
 * ============================================================================= */
static void crea_utente(int primo)
{
    char nome[NOME_MAX], p1[PASS_MAX], p2[PASS_MAX];

    if (primo) {
        printf("\n  Sistema nuovo: non c'e' ancora nessun utente.\n");
        printf("  Creane uno adesso: da qui in poi servira' per entrare.\n\n");
    } else {
        printf("\n  Nuovo utente.\n");
        printf("  Il nome dev'essere libero; il numero lo sceglie il sistema,\n");
        printf("  il primo dopo quelli gia' usati.\n\n");
    }

    for (;;) {
        printf("  nome utente: ");
        if (exuser_leggi_riga(nome, sizeof(nome)) <= 0) continue;
        if (!exuser_nome_valido(nome)) {
            printf("  Solo lettere, cifre e '_', al massimo %d caratteri.\n",
                   NOME_MAX - 1);
            continue;
        }

        printf("  password: ");
        if (exuser_leggi_password(p1, sizeof(p1)) < 0) {
            printf("\n  La tastiera non risponde in modalita' raw: non posso\n");
            printf("  chiedere una password senza mostrarla a schermo.\n");
            printf("  Serve /dev/kbd.drv: vedi [modules] in kernel.cfg.\n");
            sleep(3);
            continue;
        }
        if (p1[0] == '\0') {
            printf("  Una password vuota lascia la macchina aperta. Riprova.\n");
            continue;
        }

        printf("  ripetila:  ");
        if (exuser_leggi_password(p2, sizeof(p2)) < 0) continue;
        if (strcmp(p1, p2) != 0) {
            printf("  Le due non coincidono. Riprova.\n");
            continue;
        }

        /* ! IL PRIMO UTENTE E' root, uid 0, E GLI ALTRI PARTONO DA 1000. Non
         * e' una convenzione di comodo: 0 e' il numero che vfs_permesso()
         * lascia passare dappertutto, e chi crea il primo conto su una
         * macchina appena installata deve poterci fare tutto. I numeri fra 1 e
         * 999 restano liberi per i conti di servizio. */
        {
            unsigned int u = exuser_c_e_qualcuno(0) ? exuser_prossimo_uid(0) : 0u;
            int          r = exuser_aggiungi(0, nome, p1, u, u);

            if (r == 0) {
                printf("\n  Utente '%s' creato", nome);
                if (u == 0) printf(" (root)");
                else        printf(" (uid %u)", u);
                printf(".\n\n");
                return;
            }

            /* ! «C'E' GIA'» NON E' «NON SONO RIUSCITO A SCRIVERLO», e dirlo
             * con lo stesso messaggio manda a cercare un guasto nel disco. E
             * non si sovrascrive: cambiare la password di qualcuno non e' una
             * cosa che si fa per sbaglio digitando un nome. */
            if (r == -2) {
                printf("  '%s' esiste gia'. Scegli un altro nome.\n", nome);
                continue;
            }
        }
        printf("  Non sono riuscito a scriverlo. Riprovo.\n");
        sleep(2);
    }
}


/* ─────────────────────────────────────────────────────────────────────────────
 * main
 * ───────────────────────────────────────────────────────────────────────────── */

static char g_casa[128];

static void avvia_shell(const char *utente, unsigned int uid, unsigned int gid)
{
    char *argv[2];
    int   pid, stato;

    argv[0] = g_shell;
    argv[1] = NULL;

    /* L'utente entra nell'ambiente della shell: da li' lo legge `whoami`,
     * e ci si appoggera' il giorno che i file avranno un proprietario. */
    setenv("USER", utente, 1);

    /* ! QUESTA VARIABILE DICE ALLA SHELL DI NON RIFARE L'AVVIO DEL SISTEMA.
     * /boot/avvio.sh l'ha gia' eseguito `login`, da root e una volta sola; la
     * shell lo esegue da se' SOLO dove `login` non c'e' — cioe' avviando da CD
     * o da floppy, dove la radice non e' ext2 e il kernel lancia direttamente
     * la shell. Senza questo segno i driver di rete si riaccenderebbero a ogni
     * accesso, che e' esattamente il difetto da cui si viene. */
    setenv("EXOS_LOGIN", "1", 1);

    /* =====================================================================
     * ! LA CASA SI CREA DA root E POI SI CONSEGNA, ed e' l'unico ordine che
     * funziona. /home appartiene a root con 0755: un utente normale non ci
     * puo' creare dentro, quindi non puo' farsi la propria directory. E se la
     * crea root senza consegnarla, il padrone ha una casa in cui non puo'
     * scrivere.
     *
     * Creare-e-consegnare e' esattamente quello che fa `adduser` su ogni Unix,
     * e qui si puo' fare perche' login e' root — e lo resta: vedi il blocco
     * qui sotto, dove a scendere e' la shell.
     *
     * ! SE ESISTE GIA' NON E' UN ERRORE — e' il caso normale dal secondo
     * accesso in poi — e nemmeno se il filesystem non ha i proprietari:
     * chown rende ENOSYS su FAT, e li' non c'e' niente da consegnare.
     * ===================================================================== */
    {
        char casa[128];

        /* ! /home E' IL CONTENITORE, LA CASA E' /home/<utente>. E root fa
         * eccezione con /root, come su ogni Unix: la sua casa deve stare fuori
         * da /home perche' /home puo' essere un volume a parte, montato dopo —
         * e l'amministratore deve poter entrare anche quando non c'e'. Le crea
         * tutt'e due `install`. */
        if (uid == 0) snprintf(casa, sizeof(casa), "/root");
        else          snprintf(casa, sizeof(casa), "/home/%s", utente);

        /* ! 0700 (voce 111, the user 22/11): a home is closed to the other
         * users, as on Linux; with 0755 anybody listed it and read every
         * 0644 file inside. An existing home keeps the mode it has: its
         * owner may have opened it on purpose (netupdate's check says so). */
        if (mkdir(casa, 0700) == 0) {
            chmod(casa, 0700);
            if (uid != 0 && chown(casa, uid, gid) != 0 && errno != ENOSYS)
                printf("login: %s creata ma non consegnata (%s)\n",
                       casa, strerror(errno));
        }
        strncpy(g_casa, casa, sizeof(g_casa) - 1);
        g_casa[sizeof(g_casa) - 1] = '\0';
    }

    /* ! LA DIRECTORY LA SI PRENDE DA root E IL FIGLIO LA EREDITA. Farlo
     * attraversare all'utente non si puo' piu' — non siamo lui, e non dobbiamo
     * diventarlo — quindi il permesso si CONTROLLA invece di provarlo: una
     * casa che l'utente non puo' attraversare e' una casa da riparare, e dirlo
     * qui e' meglio di una shell che parte in una directory in cui non puo'
     * leggere. La crea `login` stesso qui sopra con 0700 e la consegna, quindi
     * il caso normale passa; ci si arriva se qualcuno le ha cambiato modo o
     * padrone. */
    if (g_casa[0]) {
        StatPerm sp;

        /* ! ATTRAVERSARE E' IL BIT x, NON r, e i tre insiemi vanno guardati
         * tutti: padrone, gruppo, tutti gli altri. Guardarne uno solo vuol
         * dire un avviso che compare su una casa perfettamente buona, e un
         * avviso che grida al lupo si impara a saltarlo. `modo == 0` e' il VFS
         * che dice «qui i permessi non esistono» — FAT, ISO 9660 — e li' non
         * c'e' niente da controllare. */
        if (statperm(g_casa, &sp) == 0 && sp.modo != 0 && uid != 0 &&
            !((sp.uid == uid       && (sp.modo & 0100)) ||
              (sp.gid == (unsigned short)gid && (sp.modo & 0010)) ||
                                      (sp.modo & 0001))) {
            printf("login: %s non e' attraversabile da %s: la shell parte\n",
                   g_casa, utente);
            printf("       da /. Si ripara con:  chown %s %s\n", utente, g_casa);
        } else if (chdir(g_casa) != 0) {
            printf("login: non riesco a entrare in %s (%s)\n",
                   g_casa, strerror(errno));
        }
        setenv("HOME", g_casa, 1);
    }

    /* =====================================================================
     * ! SCENDE LA SHELL, NON login — ED E' LA CORREZIONE DEL 24 AGOSTO 2026
     *
     * EX-OS non ha il bit setuid sui file, quindi un programma non puo'
     * alzarsi di privilegio: l'unica direzione possibile e' giu'. init resta
     * root, avvia login che resta root, login autentica e la shell nasce
     * dell'utente.
     *
     * ! PRIMA SCENDEVA login CON setuid() E POI LANCIAVA. Funzionava per un
     * accesso solo, e il difetto stava nella parola «ciclo»: dopo `exit`
     * questo processo era ormai l'utente, e /boot/ombra e' 0600 di root.
     * L'accesso successivo trovava sempre «Accesso non riuscito» — QUALUNQUE
     * password — e quella console non serviva piu' a nessuno. Con root non si
     * vedeva, perche' per uid 0 il setuid non si faceva nemmeno: e' il motivo
     * per cui il difetto e' sopravvissuto alle prove.
     *
     * ! E DA GIU' NON SI TORNA SU: non c'e' modo di rimediare dopo, per
     * costruzione. L'unica correzione possibile e' non scendere affatto —
     * spawn_utente() chiede al kernel un figlio di un altro utente, e la puo'
     * chiamare solo chi e' gia' root. Vedi lib/include/spawn_abi.h.
     * ===================================================================== */

    /* ! root CHE LANCIA root NON AVREBBE NIENTE DA CHIEDERE, e gli si passa
     * comunque l'identita': una strada sola vale piu' di un caso in meno da
     * eseguire, ed e' proprio il caso particolare — «se uid != 0» — che aveva
     * tenuto nascosto il difetto di prima. */
    /* ! THE BASE SYSTEM'S COPY FIRST (@RDBOOT step 5, 23 October 2026):
     * /rdboot/bin/sh rather than /bin/sh, as the kernel does with login. A
     * shell from the disk keeps the system disk busy; `system -unload`
     * would close it, and with it the session that asked for the unload. */
    {
        static char base[160];
        struct stat st;

        if (g_shell[0] == '/' && strncmp(g_shell, "/rdboot/", 8) != 0) {
            snprintf(base, sizeof(base), "/rdboot%s", g_shell);
            if (stat(base, &st) == 0) argv[0] = base;
        }
    }
    /* ! WHO SITS HERE, FOR THE KERNEL (0.007, kernel 0.359, voce 111 step 4b):
     * keyboard, mouse, audio and screen take messages only from root and
     * from the users logged in at a console of the machine. Not on a pty: a
     * session from the network does not sit at the machine. Emptied when
     * the shell is gone, below. */
    if (!su_un_pty()) console_utente(1, (unsigned int)uid);
    /* (0.008, kernel 0.367, debug/bug_PTY001) the terminal of a session from
     * the network becomes the user's, 0620, as on Linux: /dev/pts/N is no
     * longer open to anyone, and the user may reopen their own. */
    if (su_un_pty()) { fchown(0, (unsigned int)uid, (unsigned int)gid); fchmod(0, 0620); }
    /* (0.010, voce 170) the machine's variables, then the user's */
    ambiente_sessione(g_casa, (long)uid);
    pid = spawn_utente(argv[0], argv, environ, uid, gid);
    if (pid < 0) {
        if (!su_un_pty()) console_utente(2, 0);
        printf("login: %s non si avvia come %s (%s)\n",
               g_shell, utente, strerror(errno));
        if (errno == EPERM) {
            printf("       login non e' root: l'accesso NON viene aperto.\n");
            printf("       Meglio nessun accesso che uno con i privilegi\n");
            printf("       sbagliati.\n");
        }
        sleep(3);
        return;
    }
    waitpid(pid, &stato, 0);
    if (!su_un_pty()) console_utente(2, 0);
    console_mia();               /* la shell l'aveva presa: se la riprende login */
}

/* -----------------------------------------------------------------------------
 * Chi puo' entrare — le liste che arrivano da chi ci ha lanciati
 *
 * ! LE FA RISPETTARE login E NON telnetd, perche' e' qui che si sa chi ha
 * bussato: quando il servitore decide che programma lanciare, un nome utente
 * non e' ancora stato battuto. E vale per QUALUNQUE chiamante — un domani un
 * server ssh passera' le stesse due liste alla stessa funzione.
 *
 * ! IL CONFRONTO E' SUL NOME INTERO, non su un pezzo: «mario» dentro
 * «mariolino» e' vero come sottostringa e falso come utente, e un controllo
 * d'accesso che si sbaglia in quel verso fa entrare chi non deve.
 *
 * ! E IL DINIEGO VINCE SUL PERMESSO. Chi scrive due liste che si contraddicono
 * si aspetta la lettura prudente, ed e' anche l'unica che permette «tutti
 * tranne root» senza elencare tutti gli altri.
 * --------------------------------------------------------------------------- */
static const char *g_concessi = 0;
static const char *g_negati    = 0;

static int in_lista(const char *lista, const char *nome)
{
    const char *p = lista;
    unsigned int n = (unsigned int)strlen(nome);

    if (lista == 0 || lista[0] == '\0') return 0;

    while (*p) {
        const char *inizio;
        unsigned int len;

        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (*p == '\0') break;

        inizio = p;
        while (*p && *p != ',') p++;

        len = (unsigned int)(p - inizio);
        while (len > 0 && (inizio[len-1] == ' ' || inizio[len-1] == '\t')) len--;

        if (len == n && strncmp(inizio, nome, n) == 0) return 1;
    }
    return 0;
}

/* Rende 1 se `nome` puo' entrare. Senza liste, chiunque abbia la password. */
static int utente_ammesso(const char *nome)
{
    if (g_negati && in_lista(g_negati, nome)) return 0;
    if (g_concessi && g_concessi[0]) return in_lista(g_concessi, nome);
    return 1;
}

/* =============================================================================
 * L'AVVIO DI SISTEMA — /boot/avvio.sh, prima che qualcuno entri
 *
 * ! LA RETE VUOLE UNA SUCCESSIONE, E [modules] NON LA GARANTISCE. Il kernel
 * avvia le voci di [modules] tutte insieme e non aspetta: ognuna deve aspettare
 * il proprio fornitore, e su una macchina lenta — o con una scheda che ci mette
 * — le attese scadono e la rete resta spenta fino al riavvio dopo. In uno
 * script l'ordine e' quello delle righe, e `netdetect -c` non torna finche' il
 * driver non ha registrato il servizio.
 *
 * ! MA L'AUTOEXEC DELLA SHELL NON VA BENE, e non e' un dettaglio: lo esegue la
 * shell della PRIMA CONSOLE, cioe' DOPO l'accesso e con l'identita' di chi
 * entra — un utente normale un driver non lo carica, e chi rientra dopo un
 * `exit` lo rieseguirebbe da capo.
 *
 * ! QUI INVECE SIAMO NEL POSTO GIUSTO: `login` gira PRIMA di chiunque, e gira
 * da root. Lo script parte una volta sola, sulla console 0, e si ASPETTA che
 * finisca: chi si trova davanti il prompt d'accesso ha gia' la rete accesa.
 *
 * ! E SI ASPETTA DAVVERO. Lanciarlo e tirare dritto vorrebbe dire il prompt
 * d'accesso mescolato ai messaggi dei driver — e, peggio, un utente che entra
 * mentre il sistema si sta ancora accendendo.
 *
 * ! AND WAITING FOR THE SCRIPT IS ONLY HALF OF IT: the lines it starts with "&"
 * outlive it and keep the console. That is what aspetta_che_taccia() is for,
 * right below - the promise above was true for the script and false for its
 * children, which is the case that reached the person in front of the machine.
 * ============================================================================= */
#define AVVIO_SCRIPT  "/boot/avvio.sh"

/* =============================================================================
 * WAITING FOR THE SYSTEM TO STOP TALKING
 *
 * ! waitpid() ON THE SCRIPT IS NOT THE SAME AS "THE BOOT IS OVER", and the
 * comment above used to promise it was. Half of /boot/avvio.sh is lines ending
 * in "&" - pci.drv, telnetd, e1000.drv, ip.drv, ehci.drv, ohci.drv, automount,
 * sis.drv - and the last two are started one line before the script's final
 * echo. Those children belong to the script's SHELL, not to the script: when
 * waitpid() returns they are alive, they still have the console, and they have
 * not said their piece yet. The access page was printed straight into that
 * stream, so a driver announcing itself landed on top of it - and the person in
 * front of the machine saw a prompt that looked stuck until they pressed Enter
 * and the loop drew the page again. Reported on 22 September 2026.
 *
 * ! SO WE WAIT FOR QUIET INSTEAD OF WAITING FOR THE SCRIPT. There is no way to
 * ask this system "has the console gone quiet": the console has no timestamp
 * and those children are grandchildren, so they cannot be waited for - and
 * waiting for them to EXIT would be wrong anyway, since telnetd and the drivers
 * are services that never exit. What is left is a measured grace period, and it
 * is honest as long as it is measured: on the disk installed from the CD the
 * last straggler (automount) speaks well within half a second of "Sistema
 * pronto.". ATTESA_MS is three times that, so that a machine slower than this
 * one still fits inside it.
 *
 * ! AND IT IS THE KEYBOARD THAT ENDS THE WAIT, not only the clock. Someone who
 * is already typing has decided the page can wait: poll() on the keyboard
 * returns at once, the keystroke stays in the buffer for exuser_leggi_riga(),
 * and nobody is made to stare at a boot log for a second and a half for
 * nothing.
 *
 * ! WHAT THIS DOES NOT DO IS CLEAR THE SCREEN, on purpose. It would give a
 * cleaner page, and it would also wipe the only copy of the boot messages a
 * person has - this console has no scrollback, and the lines that matter most
 * are exactly the ones that report a failure ("exec: comando non trovato:
 * /dev/e1000.drv" on a disk installed from floppy). The page belongs at the
 * bottom of the log, whole; it does not belong on top of it.
 * ============================================================================= */
#define ATTESA_MS   1500        /* measured: the last straggler is well inside */
#define PASSO_MS     250        /* how often we look up from the wait */

static void aspetta_che_taccia(void)
{
    struct pollfd pf;
    unsigned int  fine = uptime_ms() + ATTESA_MS;

    pf.fd = 0;                  /* the keyboard of this console */
    pf.events = POLLIN;
    pf.revents = 0;

    /* ! THE DIFFERENCE IS COMPUTED, NOT THE TWO SIDES COMPARED: uptime_ms()
     * wraps around, and `uptime_ms() < fine` would stop waiting at the wrap
     * instead of waiting. The subtraction is right on both sides of it. */
    while ((int)(fine - uptime_ms()) > 0) {
        if (poll(&pf, 1, PASSO_MS) > 0) return;     /* already typing: it is
                                                       theirs, not ours */
    }
}

static void avvio_di_sistema(void)
{
    ConsoleInfo ci;
    char       *argv[4];
    int         pid, stato = 0;

    /* ! UNA SESSIONE REMOTA NON ACCENDE NIENTE: il sistema e' gia' acceso, e
     * rifare lo script qui dentro vuol dire riaccendere driver che ci sono
     * gia' e restare ad aspettarli. Vedi su_un_pty(). */
    if (su_un_pty()) return;

    /* Solo la console 0: le altre tre danno una shell pulita, ed e' la via
     * d'uscita se una riga dello script si blocca. */
    if (console_info(&ci) != 0 || ci.mia != 0) return;
    if (access(AVVIO_SCRIPT, F_OK) != 0) return;

    argv[0] = (char *)"sh";
    argv[1] = (char *)"-f";
    argv[2] = (char *)AVVIO_SCRIPT;
    argv[3] = 0;

    pid = spawn(g_shell, argv);
    if (pid < 0) {
        printf("login: %s non parte (%s)\n", AVVIO_SCRIPT, strerror(errno));
        return;
    }
    waitpid(pid, &stato, 0);
    console_mia();               /* la shell dello script l'aveva presa */

    aspetta_che_taccia();
}

/* =============================================================================
 * THE GRAPHICAL LOGIN (0.009, voce 150)
 *
 * The user: with logo = 1 "in automatico il login avverra' in ambito grafico
 * exwin con una finestra dove chiede username e password". After avvio.sh,
 * on console 0 only, with logo = 1 and the screen in graphics: /exwin/bin/
 * accesso, which loops by itself (login screen, session, login screen...).
 * It comes back only when the person chose "Riga di comando" (1) or when
 * it cannot start (2): then the logo goes and the text login below goes on.
 * On a machine with nobody yet (the first user is made here, in text) and
 * from the network: never.
 * ============================================================================= */
#define ACCESSO_GRAFICO "/exwin/bin/accesso"

static void accesso_grafico(void)
{
    ConsoleInfo ci;
    char       *argv[2];
    int         st, pid, stato = 0;

    if (su_un_pty()) return;
    if (console_info(&ci) != 0 || ci.mia != 0) return;
    st = avvio_logo(LOGO_STATO, 0);
    if (st < 0 || !(st & LOGO_VOLUTO)) return;         /* logo = 0: text */
    if (!(st & LOGO_SCHERMO)) return;      /* Esc during the boot: text */
    if (!(st & LOGO_GRAFICA) || access(ACCESSO_GRAFICO, X_OK) != 0 ||
        !exuser_c_e_qualcuno(0)) {
        avvio_logo(LOGO_FINE, 0);
        return;
    }
    avvio_logo(LOGO_AVANZA, 960);
    printf("\n  EX-OS: l'accesso e' grafico (Alt+F5); Alt+F2..F4 danno l'accesso\n"
           "  in testo. Questa console torna all'accesso in testo quando si\n"
           "  sceglie \"Riga di comando\".\n");
    argv[0] = (char *)ACCESSO_GRAFICO;
    argv[1] = 0;
    pid = spawn(argv[0], argv);
    if (pid >= 0) waitpid(pid, &stato, 0);
    avvio_logo(LOGO_FINE, 0);
    console_mia();
    console_switch(0);
}

int main(int argc, char **argv)
{
    char nome[NOME_MAX], pass[PASS_MAX];

    unsigned int uid = 0, gid = 0;
    int  i;

    for (i = 1; i < argc; i++) {
        /* =================================================================
         * ! «login -a» AGGIUNGE UN UTENTE E BASTA, e sta qui invece che in un
         * /bin/adduser a parte per una ragione sola: tutto cio' che serve —
         * leggere una password senza mostrarla, il sale, SHA-256, il formato
         * del file — e' gia' in questo binario. Un programma separato ne
         * sarebbe una seconda copia, e due copie della stessa cosa divergono
         * al primo cambiamento di formato.
         *
         * ! LO PUO' FARE SOLO root, e il controllo e' qui e non nel file:
         * /boot/utenti non e' protetto da permessi finche' non lo si crea con
         * i permessi giusti, e chiedere il privilegio a chi chiama e' il
         * controllo che non si puo' aggirare rinominando un file.
         * ================================================================= */
        if (strcmp(argv[i], "-a") == 0) {
            if (getuid() != 0) {
                printf("login -a: solo root puo' aggiungere un utente.\n");
                return 1;
            }
            console_mia();
            crea_utente(0);          /* non e' il primo: i conti ci sono */
            return 0;
        }
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            g_concessi = argv[++i];             /* solo questi */
            continue;
        }
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            g_negati = argv[++i];               /* questi mai */
            continue;
        }
        if (argv[i][0] != '-') {
            strncpy(g_shell, argv[i], sizeof(g_shell) - 1);
            g_shell[sizeof(g_shell) - 1] = '\0';
        }
    }

    console_mia();

    /* ! PRIMA DEL CICLO, NON DENTRO: lo script di avvio e' del SISTEMA, non
     * della sessione. Dentro il ciclo ripartirebbe a ogni `exit`. */
    avvio_di_sistema();
    accesso_grafico();

    for (;;) {
        static int sbagliati;

        if (!exuser_c_e_qualcuno(0)) {
            crea_utente(1);           /* macchina nuova: non c'e' nessuno */
            continue;                 /* ora c'e': si passa dal login vero */
        }

        printf("\n");
        printf("  EX-OS - accesso\n\n");
        printf("  utente: ");
        if (exuser_leggi_riga(nome, sizeof(nome)) <= 0) continue;

        printf("  password: ");
        if (exuser_leggi_password(pass, sizeof(pass)) < 0) {
            printf("\n  Tastiera non disponibile in raw: non posso chiedere\n");
            printf("  una password senza mostrarla. Serve /dev/kbd.drv.\n");
            sleep(3);
            continue;
        }

        if (exuser_verifica(0, nome, pass, &uid, &gid)) {
            {
                /* ! IL CONTROLLO VIENE DOPO LA PASSWORD, ED E' VOLUTO. Fatto
                 * prima direbbe a chi prova quali nomi sono ammessi senza che
                 * ne conosca nemmeno uno: si vedrebbe subito la differenza fra
                 * «non sei nella lista» e «password sbagliata». Cosi' invece
                 * chi non e' ammesso paga lo stesso prezzo di chi sbaglia la
                 * password, e non impara niente. */
                if (!utente_ammesso(nome)) {
                    printf("\n  Accesso negato.\n");
                    sleep(2);
                    continue;
                }
                printf("\n");
                avvia_shell(nome, uid, gid);
                /* A remote session is over with its shell: login exits and
                 * telnetd closes the connection (see the head of the file). */
                if (su_un_pty()) return 0;
                /* La shell e' finita: si ricomincia. E' `exit` che torna
                 * al login, senza che nessuno lo tratti come un caso a
                 * parte. Vedi il commento in testa al file. */
                continue;
            }
        }

        /* ! UN SOLO MESSAGGIO PER I DUE CASI. Dire "utente inesistente"
         * separatamente da "password sbagliata" regala a chi prova
         * l'elenco dei nomi validi: si scoprono i conti esistenti senza
         * indovinare una sola password.
         *
         * E la pausa non e' cortesia: senza, si possono provare migliaia
         * di password al minuto battendole da uno script. */
        printf("\n  Accesso non riuscito.\n");
        sleep(2);
        if (su_un_pty() && ++sbagliati >= 3) {
            printf("  Troppi tentativi: chiudo la connessione.\n");
            return 1;
        }
    }

    /* Non raggiunto: vedi "questo programma non deve uscire mai". */
}
