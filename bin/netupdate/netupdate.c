/* =============================================================================
 * bin/netupdate/netupdate.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * netupdate — il sistema si aggiorna dalla rete.
 *
 *     netupdate -set              scrive /boot/netupdate.cnf, chiedendo
 *     netupdate -check            guarda cosa e' cambiato sul server
 *     netupdate -install:list tes le app il cui nome contiene «tes»
 *     netupdate -install:list -p  lo stesso, una pagina per volta
 *     netupdate -install:nome     l'app, con tutto cio' che le serve
 *     netupdate -remove:nome      l'app, e le librerie che non servono ad altri
 *
 * Dall'altra parte c'e' `make netinst`, che prepara dist/netinst/: una
 * directory da appoggiare su un server FTP o HTTP, con dentro
 *
 *     versione.txt   versione, data, e l'impronta degli altri
 *     app.txt        (0.050) le applicazioni: nome, versione, build, da
 *                    cosa dipendono, dove sta l'elenco dei loro file
 *     app/<id>.txt   (0.050) i file di un'applicazione: percorso, byte,
 *                    sha256, pacchetto
 *     catalogo.txt   l'archivio di prima, per i netupdate prima della
 *     elenco.txt     0.050: dal 20/11/2026 solo [avvio] e [sistema]
 *     file/...       l'albero, coi percorsi che avra' sul disco
 *
 * -----------------------------------------------------------------------------
 * ! L'ARCHIVIO PER APPLICAZIONE (netupdate 0.050, voce 107)
 *
 * Un'applicazione installata con la stessa VERSIONE E BUILD del server non si
 * guarda nemmeno: il suo elenco non si scarica e il suo blocco del registro
 * resta com'e'. La build e' il momento in cui i suoi file sono cambiati
 * l'ultima volta (tools/netinst/archivio_app.py): una ricostruzione con la
 * stessa versione - i porting su ld-exos.so del 19/11, VLC sempre 3.0.24 -
 * arriva lo stesso. Quelle cambiate si confrontano file per file come prima.
 *   -check           aggiorna solo cio' che e' installato
 *   -check -yesall   e installa le dipendenze NUOVE che mancano a chi c'e'
 *   -list[:pezzo]    le applicazioni del server (che contengono il pezzo)
 *   -install:<app>   l'applicazione con le sue dipendenze e la voce di menu
 * I file che non arrivano si ritentano da soli `tentativi` volte
 * (netupdate.cnf, 3 se non lo dice), poi si chiede; quelli rimasti vanno in
 * /boot/netupdate.err e il -check dopo li dice per primi.
 *
 * -----------------------------------------------------------------------------
 * ! SI CONFRONTA FILE PER FILE, NON PACCHETTO PER PACCHETTO
 *
 * E' la ragione per cui elenco.txt porta un'impronta per OGNI file. Se sul
 * server sono cambiati solo `ls` e `fdisk`, qui si devono proporre — e
 * scaricare — soltanto quei due. Un confronto per pacchetto farebbe
 * riscaricare l'intero sistema per due programmi, e su una linea lenta e' la
 * differenza fra un aggiornamento che si fa e uno che si rimanda per sempre.
 *
 * ! E L'IMPRONTA NON E' UN LUSSO. Serve a distinguere uno scaricamento
 * riuscito da uno interrotto a meta': un file troncato ha la data giusta, e
 * senza impronta la volta dopo non verrebbe riscaricato perche' «c'e' gia'».
 * ============================================================================= */
#include "libc.h"
#include "exhttp.h"
#include "inflate.h"
#include "excrypt.h"
#include "chiave_netupdate.h"
/* (0.056) the Start menu as a tree, the same reader and writer as exwin.so */
#include "../../lib/exwin/appmenu.c"
#include <sys/statvfs.h>
int fsync(int fd);   /* lib/libc.c; its prototype is in unistd.h, not libc.h */

/* +0.001 a ogni modifica: `netupdate -version` la stampa. Vedi EX_VERSIONE. */
EX_VERSIONE("netupdate", "0.064");   /* 0.064: a list of any size (it was 2 MB); 0.063: the path percent-encoded - mypaint's "8B_Pencil#1.myb" fetched another file, "100%_Opaque.myb" got 400; 0.062: several menu lines per package (ExOffice: one per component in Ufficio), all put in and all taken away; 0.061: -check looks at the cards - sound and network drivers installed, video instructions; -schede (voce 157); 0.060: the new kernel.cfg key acpi = 1 (voce 149, /dev/acpi.mod); 0.059: the width and height of a resolution from the card's list go to the new Stage 2 too; -kernel-precedente [PUNTO] swaps kernel.bin and kernel.bin.old and rewrites the boot map (the .253 frozen with 0.379); 0.058: <root=1> of the system menu into the user's (ExPackage, voce 152) */

/* =============================================================================
 * DUE ARCHITETTURE, DUE REPOSITORY (10 ottobre 2026)
 *
 * EX-OS avra' una versione a 64 bit accanto a quella a 32, dallo stesso
 * sorgente. I binari non sono intercambiabili: un /bin/sh a 64 bit copiato su
 * una macchina a 32 e' una macchina che non parte piu'. Quindi:
 *
 *   - il repository a 64 bit sta ACCANTO all'altro, con «_64» in coda al nome
 *     (.../netinst e .../netinst_64). L'indirizzo scritto nella configurazione
 *     resta quello che l'utente conosce: la coda la mette questo programma,
 *     che sa per quale macchina e' stato compilato;
 *   - versione.txt dice per chi e' («arch = i386» oppure «arch = x86_64»), e
 *     un repository dell'architettura sbagliata SI RIFIUTA prima di guardare
 *     qualunque altra cosa. Un repository che non lo dice e' di prima di
 *     questa data, cioe' a 32 bit.
 * ============================================================================= */
#if defined(__x86_64__)
#define NU_ARCH "x86_64"
#define NU_CODA "_64"
#else
#define NU_ARCH "i386"
#define NU_CODA ""
#endif

/* 0 se il repository (o l'albero) descritto da questo versione.txt e' per
 * questa macchina; altrimenti lo dice e rende -1. */
static int chiave_da_file(const char *percorso, const char *chiave,
                          char *out, int max);
static int g_zitto;
static int arch_giusta(const char *ver)
{
    char arch[16];

    if (chiave_da_file(ver, "arch", arch, sizeof(arch)) != 0) strcpy(arch, "i386");
    if (strcmp(arch, NU_ARCH) == 0) return 0;
    if (!g_zitto) {
        printf("\n  ! QUESTO REPOSITORY E' PER UN'ALTRA MACCHINA: dice \"%s\", e\n", arch);
        printf("    questo sistema e' %s. I programmi non sono intercambiabili:\n", NU_ARCH);
        printf("    non tocco niente. Controlla l'indirizzo (netupdate -set).\n");
    }
    return -1;
}

/* =============================================================================
 * IL FILE DI CONFIGURAZIONE
 *
 * ! STA IN /boot E NON IN $HOME, e non e' una svista. Aggiornare il sistema e'
 * una cosa della MACCHINA, non di chi ci ha fatto l'accesso: un netupdate.cnf
 * per utente vorrebbe dire che il sistema si aggiorna o no a seconda di chi
 * entra, e che l'aggiornamento automatico al primo accesso dipende da quale
 * primo accesso. In /boot c'e' gia' kernel.cfg, che e' la stessa specie di
 * cosa e si legge nello stesso momento.
 *
 * ! IL FORMATO E' QUELLO DI kernel.cfg — «chiave = valore», '#' commenta —
 * perche' e' quello che c'e'. Un secondo formato vorrebbe dire un secondo
 * lettore, e il secondo sbaglia dove il primo aveva gia' imparato.
 * ============================================================================= */
#define CNF "/boot/netupdate.cnf"

/* Il nome di servizio con cui si prova, PRIMA di chiedere qualunque cosa,
 * se in /boot si puo' scrivere davvero. Vedi boot_si_scrive(). */
#define CNF_PROVA "/boot/netupdate.prova"

#define URL_MAX   256
#define RIGA_MAX  512

/* I trasporti, nell'ordine in cui vengono proposti.
 *
 * ! HTTP E' IL PRIMO PERCHE' E' L'UNICO CHE FUNZIONA OGGI. FTPS e HTTPS
 * vogliono la TLS, e la stretta di TLS in EX-OS ha un limite noto (vedi
 * @DIF-TLS in in_lavorazione.txt): dentro un singolo passo non si respira.
 * Stanno qui perche' un campo del file di configurazione si scrive una volta
 * sola e cambiarlo dopo vuol dire migrare i file gia' scritti; ma chi li
 * sceglie oggi va avvisato, e infatti lo si avvisa. */
static const char *TRASPORTI[] = { "HTTP", "FTP", "HTTPS", "FTPS", 0 };

typedef struct {
    char tipo[8];        /* HTTP, FTP, HTTPS, FTPS                       */
    char url[URL_MAX];   /* la radice: dentro ci sono versione.txt e file/ */
    int  automatico;     /* 1 = controlla al primo accesso                */
    int  tentativi;      /* (0.050) giri da soli per i file non arrivati  */
} Config;

/* -----------------------------------------------------------------------------
 * Legge una riga da chi sta al terminale, senza il ritorno a capo.
 * Rende 0 se non c'e' piu' niente da leggere (Ctrl+D): chi chiama deve
 * distinguerlo da una riga vuota, che invece vuol dire «va bene il valore
 * proposto».
 * --------------------------------------------------------------------------- */
static int leggi_riga(char *buf, int max)
{
    int n;

    if (fgets(buf, max, stdin) == NULL) return 0;
    n = (int)strlen(buf);
    while (n > 0 && (buf[n-1] == '\n' || buf[n-1] == '\r')) buf[--n] = '\0';
    return 1;
}

/* -----------------------------------------------------------------------------
 * config_leggi — riempie `c` dal file, e rende 0 se il file non c'e'.
 *
 * ! UNA CHIAVE CHE NON SI CONOSCE SI IGNORA, non e' un errore: un file
 * scritto da un netupdate piu' nuovo non deve rompere quello vecchio. E' la
 * stessa regola del catalogo degli strumenti, e per la stessa ragione.
 * --------------------------------------------------------------------------- */
static int config_leggi(Config *c)
{
    FILE *f;
    char  riga[RIGA_MAX];

    memset(c, 0, sizeof(*c));
    strcpy(c->tipo, "HTTP");

    f = fopen(CNF, "r");
    if (f == NULL) return 0;

    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *p = riga, *chiave, *valore, *fine;

        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\0' || *p == '\n') continue;

        chiave = p;
        valore = strchr(p, '=');
        if (valore == NULL) continue;
        *valore++ = '\0';

        /* via gli spazi in coda alla chiave e in testa al valore */
        fine = chiave + strlen(chiave);
        while (fine > chiave && (fine[-1] == ' ' || fine[-1] == '\t')) *--fine = '\0';
        while (*valore == ' ' || *valore == '\t') valore++;
        fine = valore + strlen(valore);
        while (fine > valore && (fine[-1] == '\n' || fine[-1] == '\r' ||
                                 fine[-1] == ' '  || fine[-1] == '\t')) *--fine = '\0';

        if (strcasecmp(chiave, "tipo") == 0) {
            strncpy(c->tipo, valore, sizeof(c->tipo) - 1);
            c->tipo[sizeof(c->tipo) - 1] = '\0';
        } else if (strcasecmp(chiave, "url") == 0) {
            strncpy(c->url, valore, sizeof(c->url) - 1);
            c->url[sizeof(c->url) - 1] = '\0';
        } else if (strcasecmp(chiave, "automatico") == 0) {
            c->automatico = (valore[0] == 's' || valore[0] == 'S' ||
                             valore[0] == '1' ||
                             valore[0] == 'y' || valore[0] == 'Y');
        } else if (strcasecmp(chiave, "tentativi") == 0) {
            c->tentativi = atoi(valore);
        }
        /* ogni altra chiave: ignorata apposta, vedi sopra */
    }
    fclose(f);

    /* La coda dell'architettura (vedi «DUE ARCHITETTURE»): a 32 bit e' vuota
     * e qui non succede niente. */
    if (NU_CODA[0]) {
        size_t l = strlen(c->url), k = strlen(NU_CODA);

        while (l > 0 && c->url[l - 1] == '/') c->url[--l] = '\0';
        if ((l < k || strcmp(c->url + l - k, NU_CODA) != 0) && l + k < sizeof(c->url))
            strcat(c->url, NU_CODA);
    }
    return 1;
}

/* -----------------------------------------------------------------------------
 * config_scrivi — scrive il file, coi commenti dentro.
 *
 * ! I COMMENTI SI RISCRIVONO OGNI VOLTA, e si perdono quelli di chi ha
 * modificato il file a mano. E' la stessa scelta che fa `hwconfig` con
 * kernel.cfg, e per la stessa ragione: un file generato che cerca di
 * conservare il testo altrui finisce per conservarlo sbagliato. Chi vuole
 * annotazioni sue le mette accanto, non dentro.
 * --------------------------------------------------------------------------- */
static int config_scrivi(const Config *c)
{
    FILE *f = fopen(CNF, "w");

    if (f == NULL) {
        fprintf(stderr, "netupdate: non riesco a scrivere %s (%s)\n",
                CNF, strerror(errno));
        return -1;
    }

    fprintf(f, "# =============================================================\n");
    fprintf(f, "# netupdate.cnf - da dove il sistema si aggiorna\n");
    fprintf(f, "#\n");
    fprintf(f, "# Lo scrive `netupdate -set`. Si puo' correggere a mano: una\n");
    fprintf(f, "# chiave per riga, \"chiave = valore\", '#' commenta.\n");
    fprintf(f, "#\n");
    fprintf(f, "# tipo        HTTP, FTP, HTTPS o FTPS\n");
    fprintf(f, "# url         la RADICE: li' dentro ci sono versione.txt,\n");
    fprintf(f, "#             catalogo.txt, elenco.txt e la directory file/\n");
    fprintf(f, "# automatico  si -> si controlla da soli al primo accesso;\n");
    fprintf(f, "#             no -> solo quando lo si chiede da riga di comando\n");
    fprintf(f, "# =============================================================\n");
    fprintf(f, "\n");
    fprintf(f, "tipo       = %s\n", c->tipo);
    fprintf(f, "url        = %s\n", c->url);
    fprintf(f, "automatico = %s\n", c->automatico ? "si" : "no");
    if (c->tentativi > 0) fprintf(f, "tentativi  = %d\n", c->tentativi);

    if (fclose(f) != 0) {
        fprintf(stderr, "netupdate: %s non si e' chiuso bene (%s)\n",
                CNF, strerror(errno));
        return -1;
    }
    return 0;
}

/* -----------------------------------------------------------------------------
 * boot_si_scrive — in /boot ci si puo' scrivere?
 *
 * ! SI CHIEDE PRIMA DI CHIEDERE, e non e' pignoleria. Da CD il sistema si
 * avvia benissimo e /boot e' in sola lettura: senza questa prova `-set`
 * faceva le tre domande, aspettava le tre risposte, e SOLO ALLORA diceva che
 * non poteva scrivere niente. E' la regola dei rifiuti di `make usb` — tutti
 * prima di cominciare, mai a lavoro fatto — e vale ancora di piu' qui, dove
 * quel che si butta via e' quel che ha appena battuto qualcuno.
 *
 * ! E LA PROVA E' UNA SCRITTURA VERA, SU UN NOME DI SERVIZIO. access() non
 * servirebbe a niente: senza permessi da controllare rende «si» per qualunque
 * file esista (sta scritto in lib/libc.c), e il solo caso che conta — il
 * montaggio in sola lettura — si scopre soltanto aprendo. Il nome di servizio
 * c'e' perche' provare su netupdate.cnf vorrebbe dire TRONCARE quello buono a
 * chi poi risponde male a una domanda e non arriva mai a riscriverlo.
 * --------------------------------------------------------------------------- */
static int boot_si_scrive(void)
{
    FILE *f = fopen(CNF_PROVA, "w");

    if (f == NULL) return 0;
    fclose(f);
    remove(CNF_PROVA);
    return 1;
}

/* =============================================================================
 * -set
 * ============================================================================= */
static void copia_cnf(char *d, const char *s, size_t max)
{
    strncpy(d, s, max - 1);
    d[max - 1] = '\0';
}

static int comando_set(void)
{
    Config c;
    char   riga[RIGA_MAX];
    int    c_era, i, scelta;

    if (!boot_si_scrive()) {
        fprintf(stderr, "netupdate: non posso scrivere %s (%s).\n",
                CNF, strerror(errno));
        fprintf(stderr, "           Non chiedo niente: le risposte andrebbero\n");
        fprintf(stderr, "           perse. Se questo EX-OS e' partito dal CD,\n");
        fprintf(stderr, "           /boot e' il CD: la configurazione vuole un\n");
        fprintf(stderr, "           sistema installato su disco o su chiavetta.\n");
        return 1;
    }

    c_era = config_leggi(&c);

    printf("Da dove si aggiorna questo sistema\n");
    printf("\n");
    if (c_era)
        printf("  (%s c'e' gia': Invio tiene il valore fra parentesi)\n\n", CNF);

    /* --- il trasporto ------------------------------------------------------ */
    printf("  Come ci si collega?\n");
    for (i = 0; TRASPORTI[i]; i++) {
        printf("    %d) %-5s", i + 1, TRASPORTI[i]);
        if (i == 0) printf("   il piu' semplice da servire");
        if (i == 1) printf("   se il server e' un FTP");
        if (i >= 2) printf("   ! vuole la TLS: vedi l'avviso in fondo");
        printf("\n");
    }
    printf("\n  scelta [1-%d, Invio = %s]: ", i, c.tipo);
    fflush(stdout);

    if (leggi_riga(riga, sizeof(riga)) && riga[0] != '\0') {
        scelta = atoi(riga);
        if (scelta >= 1 && scelta <= i) {
            strncpy(c.tipo, TRASPORTI[scelta - 1], sizeof(c.tipo) - 1);
            c.tipo[sizeof(c.tipo) - 1] = '\0';
        } else {
            printf("  ! \"%s\" non e' fra 1 e %d: tengo %s\n", riga, i, c.tipo);
        }
    }

    /* --- l'indirizzo ------------------------------------------------------- */
    printf("\n  L'indirizzo della RADICE, cioe' la directory che contiene\n");
    printf("  versione.txt, catalogo.txt, elenco.txt e file/.\n");
    printf("  Esempio:  esempio.org/exos\n");
    if (c.url[0]) printf("\n  adesso e': %s\n", c.url);
    printf("\n  indirizzo: ");
    fflush(stdout);

    if (leggi_riga(riga, sizeof(riga)) && riga[0] != '\0') {
        /* ! LO SCHEMA SI TOGLIE, NON SI TIENE. Chi scrive «http://esempio.org»
         * dice due volte la stessa cosa — il trasporto l'ha appena scelto — e
         * le due potrebbero contraddirsi. Si tiene la scelta esplicita, e
         * l'indirizzo si riduce a cio' che e': un host e un percorso. */
        char *p = riga;
        char *s = strstr(p, "://");

        if (s != NULL) p = s + 3;
        strncpy(c.url, p, sizeof(c.url) - 1);
        c.url[sizeof(c.url) - 1] = '\0';

        /* e la barra finale se ne va: i percorsi si compongono con una sola */
        i = (int)strlen(c.url);
        while (i > 0 && c.url[i-1] == '/') c.url[--i] = '\0';
    }

    if (c.url[0] == '\0') {
        printf("\n  Senza indirizzo non c'e' niente da controllare.\n");
        printf("  Non ho scritto niente.\n");
        return 1;
    }

    /* --- automatico o no --------------------------------------------------- */
    printf("\n  Controllare da soli, al primo accesso?\n");
    printf("    si  ogni volta che qualcuno entra, si guarda se c'e' di nuovo\n");
    printf("    no  solo quando si scrive `netupdate -check`\n");
    /* ! IL CAMPO SI SCRIVE, MA OGGI NESSUNO LO LEGGE, e va detto qui invece
     * che scoperto non vedendo mai un controllo partire. Perche' parta da solo
     * serve una riga in /boot/autoexec.sh; il campo c'e' perche' quel giorno
     * la risposta sia gia' scritta, non per fingere che ci sia gia'. */
    printf("    ! oggi il controllo automatico NON parte da solo: la risposta\n");
    printf("      si scrive, e chi la fara' partire e' una riga in\n");
    printf("      /boot/autoexec.sh.\n");
    printf("\n  [si/no, Invio = %s]: ", c.automatico ? "si" : "no");
    fflush(stdout);

    if (leggi_riga(riga, sizeof(riga)) && riga[0] != '\0')
        c.automatico = (riga[0] == 's' || riga[0] == 'S');

    /* --- si scrive, e si rilegge ------------------------------------------- */
    if (config_scrivi(&c) != 0) return 1;

    printf("\n%s scritto:\n", CNF);
    printf("  tipo       %s\n", c.tipo);
    printf("  url        %s\n", c.url);
    printf("  automatico %s\n", c.automatico ? "si" : "no");

    if (strcasecmp(c.tipo, "HTTPS") == 0 || strcasecmp(c.tipo, "FTPS") == 0) {
        printf("\n  ! HAI SCELTO UN TRASPORTO CIFRATO, e oggi non e' pronto.\n");
        printf("    La stretta di TLS in EX-OS ha un limite noto e `-check`\n");
        printf("    puo' fallire. Il campo e' scritto lo stesso - cambiarlo\n");
        printf("    dopo e' una riga - ma per adesso HTTP e' la strada che\n");
        printf("    funziona.\n");
    }

    printf("\n  Adesso:  netupdate -check\n");
    return 0;
}

/* -----------------------------------------------------------------------------
 * -set:<TIPO> <indirizzo> — the same file without the questions (3 November
 * 2026, netupdate 0.041). For expackage, the graphical face of -install and
 * -remove: its "Repository" window writes the configuration through here, so
 * that netupdate.cnf has one writer. `automatico` keeps the value it had.
 * The address is cleaned as -set cleans it: no scheme, no trailing slash.
 * --------------------------------------------------------------------------- */
static int comando_set_diretto(const char *tipo, const char *indirizzo)
{
    Config      c;
    const char *p;
    int         i, ok = 0;

    for (i = 0; TRASPORTI[i]; i++)
        if (strcasecmp(tipo, TRASPORTI[i]) == 0) { ok = 1; tipo = TRASPORTI[i]; }
    if (!ok) {
        printf("netupdate: \"%s\" non e' un trasporto: HTTP, FTP, HTTPS o FTPS.\n", tipo);
        return 2;
    }
    p = strstr(indirizzo, "://");
    if (p != NULL) indirizzo = p + 3;
    if (indirizzo[0] == '\0') {
        printf("netupdate: senza indirizzo non c'e' niente da controllare.\n");
        return 2;
    }
    if (!boot_si_scrive()) {
        printf("netupdate: non posso scrivere %s (%s).\n", CNF, strerror(errno));
        return 1;
    }
    config_leggi(&c);
    copia_cnf(c.tipo, tipo, sizeof(c.tipo));
    copia_cnf(c.url, indirizzo, sizeof(c.url));
    i = (int)strlen(c.url);
    while (i > 0 && c.url[i - 1] == '/') c.url[--i] = '\0';
    if (config_scrivi(&c) != 0) return 1;
    printf("%s scritto: tipo %s, url %s\n", CNF, c.tipo, c.url);
    return 0;
}

/* =============================================================================
 * IL CATALOGO E IL REGISTRO
 *
 * Due cose diverse, e confonderle e' il primo modo di sbagliare.
 *
 *   IL CATALOGO sta sul SERVER e dice COSA ESISTE: nomi, pesi, dipendenze.
 *   Lo prepara `make netinst` a partire da tools/iso/strumenti.txt, che e'
 *   gia' un catalogo e ha gia' le chiavi che servono.
 *
 *   IL REGISTRO sta su QUESTA MACCHINA e dice COSA C'E' INSTALLATO: per ogni
 *   pacchetto la versione, da cosa dipende, e L'ELENCO DEI FILE che gli
 *   appartengono. Senza, `-remove` non sa cosa togliere e `-check` non sa
 *   cosa confrontare.
 *
 * ! UN REGISTRO CHE MENTE E' PEGGIO DI NESSUN REGISTRO, perche' `-remove`
 * cancella quel che ci trova scritto. Da qui tre regole che si vedono nel
 * codice qui sotto:
 *
 *   - si riscrive INTERO a ogni installazione, aggiornamento e rimozione:
 *     una riga aggiunta a mano a un file che nessuno rilegge e' il modo di
 *     farlo divergere in silenzio;
 *   - si scrive PRIMA di sostituire, e si sostituisce solo a scrittura
 *     finita (vedi registro_scrivi_fine): una macchina che si spegne in
 *     mezzo si ritrova senza registro, non con mezzo;
 *   - un'impronta che non si sa NON SI INVENTA: si scrive «-», che vuol dire
 *     «questo file c'e' ma non so se e' quello», e il primo -check lo
 *     riguardera'.
 *
 * ! LE DIPENDENZE STANNO NEL REGISTRO E NON SOLO NEL CATALOGO, ed e' voluto:
 * `-remove` deve funzionare SENZA RETE. Se «chi usa xlib?» si potesse
 * rispondere solo scaricando il catalogo, togliere un'applicazione su una
 * macchina scollegata vorrebbe dire indovinare, e indovinare qui vuol dire
 * portarsi via una libreria che serve a qualcun altro.
 * ============================================================================= */
#define REG      "/boot/netupdate.reg"
#define REG_NEW  "/boot/netupdate.new"

/* ! NO CEILING ON PACKAGES OR ON `vuole` (3 November 2026, netupdate 0.041).
 * They were 32 and 4: the catalogue reached 34 packages with the shared
 * libraries, and blocchi_leggi stopped at the 32nd - apache and exilla were
 * no longer in the catalogue for this program, and apache's fifth `vuole`
 * was dropped. The arrays are now as long as the file: blocchi_leggi
 * allocates them, and the work lists of -install and -remove are sized on
 * the number of packages read. */
#define ID_MAX         24
#define ETICH_MAX      48
#define DICE_MAX       96
#define PERC_MAX      256
#define CODA_MAX      (PERC_MAX * 3)   /* a path percent-encoded (0.063) */
#define ELENCO_MAX     96
#define MENU_MAX      200
#define IMPR_MAX       72       /* 64 esadecimali, il terminatore e un margine */

typedef struct {
    char id[ID_MAX];            /* «cpp», dalle quadre                        */
    char nome[ETICH_MAX];       /* «C++», per gli occhi                       */
    char dice[DICE_MAX];
    char prova[PERC_MAX];       /* un percorso che, se c'e', dice che c'e'    */
    char versione[16];
    char data[32];
    /* (0.050) when the application's files last changed, YYYYMMDDhhmm: see
     * the header. In the register: the build that is installed. */
    char build[16];
    int  grafica;
    /* L'archivio, quando c'e': quattro chiavi che stanno insieme o non
     * servono. `arcsrotolato` e' quanto occupa APERTO, e si legge prima di
     * scaricare: inflate() vuole tutto in memoria, e la decisione si prende
     * con quel numero in mano. */
    char archivio[PERC_MAX];
    long arcbyte;
    char arcimpronta[IMPR_MAX];
    long arcsrotolato;
    char (*vuole)[ID_MAX];      /* n_vuole of them, allocated by blocchi_leggi */
    int  n_vuole;
    int  cap_vuole;
    long mbyte;
    int  sempre;

    /* ! UN PACCHETTO PUO' AVERE L'ELENCO SUO (9 ottobre 2026: Exilla, 300
     * MB). I suoi file non stanno in elenco.txt - li' c'e' cio' che `-check
     * -yesall` porta su ogni macchina - ma in un file a parte, che si scarica
     * solo se il pacchetto c'e' o lo si sta installando: vedi elenchi_aggiungi.
     * `elimpronta` e' la sua sha256, scritta nel catalogo, che e' gia'
     * verificato da versione.txt. */
    char elenco[ELENCO_MAX];
    char elimpronta[IMPR_MAX];
    /* La voce nel menu di avvio della scrivania, scritta come una riga di
     * /exwin/lib/applicazioni.txt: «Internet/Exilla | /percorso | /icona».
     * (0.062) n_menu of them: ExOffice puts one per component in Ufficio.
     * A netupdate before 0.062 keeps the LAST line, so the catalog puts the
     * main program last. */
    char (*menu)[MENU_MAX];
    int  n_menu;
    int  cap_menu;
    /* (0.055) The address types its program opens, if the user has no
     * program of their own for them: "http: https:". See tipi_scegli. */
    char tipi[MENU_MAX];

    long n_file;                /* righe `file` lette: solo nel registro      */
    long n_ignoti;              /* di quelle, quante senza impronta           */
    int  c_e;                   /* la `prova` esiste sul disco (serve a crea) */
} Pacchetto;

#define TMPDIR   "/tmp/netupdate"

/* (0.050) the repository has app.txt; -yesall; the applications left as they
 * are (same build); the dependencies -yesall brings; those missing, said */
static int   g_nuovo, g_yesall;
static char (*g_fermi)[ID_MAX];
static int   g_nfermi;
static char (*g_aggiunti)[ID_MAX];
static int   g_naggiunti;
static char (*g_mancano)[ID_MAX];
static int   g_nmancano;
static int   g_daregistrare;   /* installed, looked at, with another build */
static int   fra(char elenco[][ID_MAX], int n, const char *id);
static void  copia_str(char *dst, const char *src, int max);

static void lista_metti(char (**v)[ID_MAX], int *n, const char *id)
{
    void *nuovo;

    if (fra(*v, *n, id)) return;
    nuovo = realloc(*v, (size_t)(*n + 1) * ID_MAX);
    if (nuovo == NULL) return;
    *v = (char (*)[ID_MAX])nuovo;
    copia_str((*v)[(*n)++], id, ID_MAX);
}

/* Builds are YYYYMMDDhhmm: as numbers, longer is newer. >0 if a is newer. */
static int build_cmp(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);

    if (la != lb) return la > lb ? 1 : -1;
    return strcmp(a, b);
}

/* -----------------------------------------------------------------------------
 * Il lettore del formato a blocchi. UNO SOLO PER I DUE FILE: catalogo e
 * registro hanno le stesse chiavi perche' sono la stessa specie di cosa vista
 * da due parti, e due lettori vorrebbero dire che il secondo sbaglia dove il
 * primo aveva gia' imparato.
 * --------------------------------------------------------------------------- */
static void copia_str(char *dst, const char *src, int max)
{
    int i;

    for (i = 0; i < max - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = '\0';
}

static char *ripulisci(char *s)
{
    int l;

    while (*s == ' ' || *s == '\t') s++;
    l = (int)strlen(s);
    while (l > 0 && (s[l-1] == ' ' || s[l-1] == '\t' ||
                     s[l-1] == '\r' || s[l-1] == '\n')) s[--l] = '\0';
    return s;
}

/* «chiave = valore» -> il valore ripulito, oppure NULL se la riga non e'
 * quella chiave. La chiave si confronta senza distinguere maiuscole. */
static char *valore_se(char *riga, const char *chiave)
{
    char *p = riga;
    int   i = 0;

    while (*p == ' ' || *p == '\t') p++;
    while (chiave[i]) {
        char c = p[i];

        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != chiave[i]) return NULL;
        i++;
    }
    p += i;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return NULL;
    p++;
    return ripulisci(p);
}

/* *pv gets an array of n + 1 packages (the last one zeroed), the old one is
 * freed first: callers start from NULL and may read again into the same
 * pointer. -1 if the file is not there (and *pv is then NULL). */
static void blocchi_libera(Pacchetto *v)
{
    int i;

    if (v == NULL) return;
    for (i = 0; v[i].id[0]; i++) { free(v[i].vuole); free(v[i].menu); }
    free(v);
}

static int blocchi_leggi(const char *percorso, Pacchetto **pv)
{
    FILE      *f;
    char       riga[RIGA_MAX];
    Pacchetto *p = NULL, *v;
    int        n = 0, max = 0;

    blocchi_libera(*pv);
    *pv = NULL;
    f = fopen(percorso, "r");
    if (f == NULL) return -1;
    while (fgets(riga, sizeof(riga), f) != NULL)
        if (ripulisci(riga)[0] == '[') max++;
    v = (Pacchetto *)calloc((size_t)max + 1, sizeof(Pacchetto));
    if (v == NULL) {
        fclose(f);
        printf("  ! non c'e' memoria per %d pacchetti\n", max);
        return -1;
    }
    *pv = v;
    rewind(f);

    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *r = ripulisci(riga), *val;

        if (r[0] == '\0' || r[0] == '#') continue;

        if (r[0] == '[') {
            char *fine = r;

            while (*fine && *fine != ']') fine++;
            if (*fine != ']') continue;
            *fine = '\0';

            if (n >= max) break;        /* the file grew between the two reads */
            p = &v[n++];
            copia_str(p->id, ripulisci(r + 1), ID_MAX);
            copia_str(p->nome, p->id, ETICH_MAX);   /* senza `nome`, l'id */
            continue;
        }

        if (p == NULL) continue;        /* chiavi prima del primo blocco */

        if ((val = valore_se(r, "nome"))     != NULL) { copia_str(p->nome, val, ETICH_MAX); continue; }
        if ((val = valore_se(r, "dice"))     != NULL) { copia_str(p->dice, val, DICE_MAX); continue; }
        if ((val = valore_se(r, "prova"))    != NULL) { copia_str(p->prova, val, PERC_MAX); continue; }
        if ((val = valore_se(r, "versione")) != NULL) { copia_str(p->versione, val, 16); continue; }
        if ((val = valore_se(r, "data"))     != NULL) { copia_str(p->data, val, 32); continue; }
        if ((val = valore_se(r, "build"))    != NULL) { copia_str(p->build, val, 16); continue; }
        if ((val = valore_se(r, "grafica"))  != NULL) { p->grafica = (val[0] == 's' || val[0] == 'S'); continue; }
        if ((val = valore_se(r, "mbyte"))    != NULL) { p->mbyte = atol(val); continue; }
        if ((val = valore_se(r, "archivio")) != NULL) { copia_str(p->archivio, val, PERC_MAX); continue; }
        if ((val = valore_se(r, "arcbyte"))  != NULL) { p->arcbyte = atol(val); continue; }
        if ((val = valore_se(r, "arcimpronta"))  != NULL) { copia_str(p->arcimpronta, val, IMPR_MAX); continue; }
        if ((val = valore_se(r, "arcsrotolato")) != NULL) { p->arcsrotolato = atol(val); continue; }
        if ((val = valore_se(r, "elenco"))     != NULL) { copia_str(p->elenco, val, ELENCO_MAX); continue; }
        if ((val = valore_se(r, "elimpronta")) != NULL) { copia_str(p->elimpronta, val, IMPR_MAX); continue; }
        if ((val = valore_se(r, "menu")) != NULL) {
            if (p->n_menu >= p->cap_menu) {
                int   cap = p->cap_menu ? p->cap_menu * 2 : 2;
                void *nuovo = realloc(p->menu, (size_t)cap * MENU_MAX);

                if (nuovo == NULL) continue;
                p->menu = (char (*)[MENU_MAX])nuovo;
                p->cap_menu = cap;
            }
            copia_str(p->menu[p->n_menu++], val, MENU_MAX);
            continue;
        }
        if ((val = valore_se(r, "tipi"))       != NULL) { copia_str(p->tipi, val, MENU_MAX); continue; }
        if ((val = valore_se(r, "sempre"))   != NULL) {
            p->sempre = (val[0] == 's' || val[0] == 'S' || val[0] == '1');
            continue;
        }
        if ((val = valore_se(r, "vuole")) != NULL) {
            if (p->n_vuole >= p->cap_vuole) {
                int   cap = p->cap_vuole ? p->cap_vuole * 2 : 4;
                void *nuovo = realloc(p->vuole, (size_t)cap * ID_MAX);

                if (nuovo == NULL) continue;
                p->vuole = (char (*)[ID_MAX])nuovo;
                p->cap_vuole = cap;
            }
            copia_str(p->vuole[p->n_vuole++], val, ID_MAX);
            continue;
        }
        if ((val = valore_se(r, "file")) != NULL) {
            p->n_file++;
            if (val[0] == '-' && (val[1] == ' ' || val[1] == '\t')) p->n_ignoti++;
            continue;
        }
        /* Chiave sconosciuta: si ignora. Un file scritto da un netupdate piu'
         * nuovo non deve rompere questo. */
    }
    fclose(f);
    return n;
}

static Pacchetto *cerca(Pacchetto *v, int n, const char *id)
{
    int i;

    for (i = 0; i < n; i++)
        if (strcmp(v[i].id, id) == 0) return &v[i];
    return NULL;
}

/* -----------------------------------------------------------------------------
 * chi_usa — «se tolgo questo, chi resta a piedi?»
 *
 * ! LE LIBRERIE CONDIVISE SI CONTANO, NON SI INDOVINANO. Se xlib serve a xapp
 * e a yapp, togliere xapp non deve portarsela via. La risposta e' questa
 * funzione, e va anche STAMPATA: chi non vede la riga «xlib resta: la usano
 * yapp, zapp» pensa che la rimozione sia fallita.
 * --------------------------------------------------------------------------- */
static int fra(char elenco[][ID_MAX], int n, const char *id);

/* `via`/`nvia` sono i pacchetti che stanno per andarsene: NON contano come
 * utilizzatori. Senza questa esclusione, `-remove` direbbe che una libreria
 * resta viva grazie a un pacchetto che sta cancellando nello stesso comando. */
static int chi_usa_salvo(Pacchetto *v, int n, const char *id,
                         char via[][ID_MAX], int nvia, char *out, int max)
{
    int i, j, quanti = 0;

    out[0] = '\0';
    for (i = 0; i < n; i++) {
        if (strcmp(v[i].id, id) == 0) continue;
        if (nvia > 0 && fra(via, nvia, v[i].id)) continue;
        for (j = 0; j < v[i].n_vuole; j++) {
            if (strcmp(v[i].vuole[j], id) != 0) continue;
            if (out[0] != '\0' && (int)strlen(out) < max - 3) strcat(out, ", ");
            if ((int)strlen(out) + (int)strlen(v[i].id) < max - 1) strcat(out, v[i].id);
            quanti++;
            break;
        }
    }
    if (quanti == 0) copia_str(out, "nessuno", max);
    return quanti;
}

static int chi_usa(Pacchetto *v, int n, const char *id, char *out, int max)
{
    return chi_usa_salvo(v, n, id, NULL, 0, out, max);
}

/* -----------------------------------------------------------------------------
 * Il registro non c'e': lo si dice una volta sola, e si dice come farlo.
 * --------------------------------------------------------------------------- */
static int niente_registro(void)
{
    printf("Non c'e' nessun registro (%s).\n", REG);
    printf("\n");
    printf("  Vuol dire che questo sistema non ha mai parlato con un server:\n");
    printf("  finche' il registro non c'e', `-check` non sa cosa confrontare\n");
    printf("  e `-remove` non sa cosa togliere.\n");
    printf("\n");
    printf("  Lo si scrive da una copia locale dell'albero che `make netinst`\n");
    printf("  pubblica - un CD, una chiavetta, una directory montata:\n");
    printf("      netupdate -registro:crea <albero>\n");
    printf("  oppure lo scrivera' il primo `netupdate -check`.\n");
    return 1;
}

/* -----------------------------------------------------------------------------
 * -registro — la tabella di cio' che c'e'
 * --------------------------------------------------------------------------- */
static int comando_registro(void)
{
    Pacchetto *v = NULL;
    char      usato[256];
    int       n, i;
    long      tot = 0, ign = 0;

    n = blocchi_leggi(REG, &v);
    if (n < 0) return niente_registro();
    if (n == 0) {
        printf("%s c'e' ma non nomina nessun pacchetto.\n", REG);
        printf("  E' un registro vuoto, non un registro assente: se non e'\n");
        printf("  quel che ti aspetti, riscrivilo con `-registro:crea`.\n");
        return 1;
    }

    printf("Installato su questa macchina (%s)\n\n", REG);
    printf("  %-12s %-9s %7s  %-16s %s\n",
           "PACCHETTO", "VERSIONE", "FILE", "LO USANO", "COS'E'");
    for (i = 0; i < n; i++) {
        chi_usa(v, n, v[i].id, usato, sizeof(usato));
        printf("  %-12s %-9s %7ld  %-16s %s\n",
               v[i].id,
               v[i].versione[0] ? v[i].versione : "?",
               v[i].n_file,
               strcmp(usato, "nessuno") == 0 ? "-" : usato,
               v[i].nome);
        tot += v[i].n_file;
        ign += v[i].n_ignoti;
    }

    printf("\n  %ld file in %d pacchetti", tot, n);
    if (ign > 0) printf(", di cui %ld senza impronta", ign);
    printf(".\n");
    if (ign > 0) {
        printf("  \"Senza impronta\" vuol dire: il file c'e' ma non si sa se e'\n");
        printf("  quello dell'elenco. Il primo `-check` lo riguardera'.\n");
    }
    printf("\n  Un pacchetto per intero:  netupdate -registro:%s\n", v[0].id);
    return 0;
}

/* -----------------------------------------------------------------------------
 * -registro:<id> — un pacchetto solo, coi suoi file
 *
 * ! I FILE SI RILEGGONO DAL FILE, NON SI TENGONO IN MEMORIA. Sono millecinque-
 * cento righe con gli strumenti: tenerle tutte vuol dire mezzo megabyte di
 * heap che su EX-OS non si restituisce (free() non rende niente al sistema).
 * Scorrere due volte un file di centoquaranta kilobyte costa molto meno.
 * --------------------------------------------------------------------------- */
static int comando_registro_uno(const char *id)
{
    Pacchetto  *v = NULL;
    char       usato[256];
    FILE      *f;
    char       riga[RIGA_MAX];
    int        n, i, dentro = 0;
    Pacchetto *p;

    n = blocchi_leggi(REG, &v);
    if (n < 0) return niente_registro();

    p = cerca(v, n, id);
    if (p == NULL) {
        printf("netupdate: \"%s\" non risulta installato.\n\n", id);
        printf("  Ci sono:");
        for (i = 0; i < n; i++) printf(" %s", v[i].id);
        printf("\n");
        return 1;
    }

    chi_usa(v, n, p->id, usato, sizeof(usato));

    printf("%s - %s\n", p->id, p->nome);
    if (p->dice[0]) printf("%s\n", p->dice);
    printf("\n");
    printf("  versione   %s\n", p->versione[0] ? p->versione : "?");
    printf("  dall'albero del %s\n", p->data[0] ? p->data : "?");
    printf("  vuole      ");
    if (p->n_vuole == 0) printf("niente\n");
    else {
        for (i = 0; i < p->n_vuole; i++) printf("%s%s", i ? ", " : "", p->vuole[i]);
        printf("\n");
    }
    printf("  lo usano   %s\n", usato);
    printf("  file       %ld", p->n_file);
    if (p->n_ignoti > 0) printf(" (%ld senza impronta)", p->n_ignoti);
    printf("\n\n");

    /* I file, dal registro, senza tenerli in memoria. */
    f = fopen(REG, "r");
    if (f == NULL) return 1;
    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *r = ripulisci(riga), *val;

        if (r[0] == '[') {
            char *fine = r;

            while (*fine && *fine != ']') fine++;
            if (*fine == ']') {
                *fine = '\0';
                dentro = (strcmp(ripulisci(r + 1), id) == 0);
            }
            continue;
        }
        if (!dentro) continue;
        if ((val = valore_se(r, "file")) == NULL) continue;

        /* «<impronta> <percorso>»: l'impronta e' un pezzo solo, il percorso
         * e' tutto il resto — un percorso puo' contenere spazi, un'impronta
         * no, e quindi si divide sul PRIMO spazio e non sull'ultimo. */
        {
            char *sp = val;

            while (*sp && *sp != ' ' && *sp != '\t') sp++;
            if (*sp == '\0') continue;
            *sp++ = '\0';
            while (*sp == ' ' || *sp == '\t') sp++;
            printf("  %-8.8s  /%s\n", val[0] == '-' ? "sconosc" : val, sp);
        }
    }
    fclose(f);
    return 0;
}

/* =============================================================================
 * -registro:crea — il registro da un albero pubblicato che si ha in casa
 *
 * ! PERCHE' ESISTE, VISTO CHE IL REGISTRO LO SCRIVERA' `-check`. Perche' una
 * macchina installata dal CD non ha mai parlato con un server, e il PRIMO
 * `-check` si troverebbe davanti un sistema intero senza sapere che cos'e':
 * o riscarica tutto, o indovina. Con un albero `make netinst` a portata di
 * mano — un CD, una chiavetta, una directory montata — il registro si scrive
 * subito e senza rete, e il primo controllo confronta invece di ricominciare.
 * E' anche esattamente la routine che `-check` chiamera' dopo aver scaricato
 * i tre file: qui la si scrive una volta e la si prova senza server.
 *
 * ! L'IMPRONTA NON SI RICALCOLA, E NON E' PIGRIZIA: sha256() della libc vuole
 * il buffer INTERO in memoria (lib/libc.c, una chiamata sola), e su un sistema
 * con 32 MB di RAM un file da 33 MB come cc1 non ci sta. Quindi l'impronta si
 * PRENDE dall'elenco, e la si scrive solo se il file sul disco ha la
 * dimensione che l'elenco dichiara. Se la dimensione non combacia il file c'e'
 * ma non e' quello: si scrive «-», che vuol dire «non lo so». Un registro che
 * dicesse un'impronta non verificata mentirebbe, e `-check` gli crederebbe.
 *
 * ! The reason above expired with the incremental SHA-256, and the size proved
 * not to be enough: on 30 October 2026 ext4.mod for 0.280 and for 0.291 were
 * both 40920 bytes, the register took the new hash for the old file, -check
 * skipped it and the kernel left the disk read-only. See file_del_pacchetto.
 * ============================================================================= */
static void unisci(char *out, int max, const char *a, const char *b)
{
    int i = 0, j;

    for (j = 0; a[j] && i < max - 2; j++) out[i++] = a[j];
    if (i > 0 && out[i-1] != '/') out[i++] = '/';
    for (j = 0; b[j] && i < max - 1; j++) out[i++] = b[j];
    out[i] = '\0';
}

static int chiave_da_file(const char *percorso, const char *chiave,
                          char *out, int max)
{
    FILE *f = fopen(percorso, "r");
    char  riga[RIGA_MAX];

    out[0] = '\0';
    if (f == NULL) return -1;
    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *r = ripulisci(riga), *val;

        if (r[0] == '#' || r[0] == '\0') continue;
        if ((val = valore_se(r, chiave)) != NULL) {
            copia_str(out, val, max);
            break;
        }
    }
    fclose(f);
    return out[0] ? 0 : -1;
}

/* =============================================================================
 * ! UNA LIBRERIA CONDIVISA NON E' UN FILE COME GLI ALTRI, E IL 15 SETTEMBRE
 * 2026 UNA MACCHINA VERA L'HA DIMOSTRATO.
 *
 * I programmi di EX-OS chiamano la libc attraverso i PONTI, che si risolvono
 * PER NOME all'avvio del programma. Da qui viene un'asimmetria che decide tutto:
 *
 *     binario VECCHIO + libc NUOVA   ->  funziona: i nomi vecchi ci sono ancora
 *     binario NUOVO   + libc VECCHIA ->  NON PARTE NIENTE: manca un nome
 *
 * Quel giorno l'aggiornamento ha installato ottantaquattro binari in ordine
 * alfabetico e poi, arrivato a `lib/libc.so`, ha perso la rete. La macchina si
 * e' ritrovata nel secondo caso: ogni comando rispondeva «la libreria condivisa
 * non ha la funzione blk_espelli», compresi quelli che servivano a rimediare —
 * `ipcfg`, `dhcp`, `scarica`. Senza una shell vecchia sopravvissuta per caso
 * sarebbe stata una macchina da reinstallare.
 *
 * Da qui le due regole di questa versione:
 *   1. le librerie si installano PRIMA di qualunque binario;
 *   2. se una NON arriva, non si tocca piu' niente.
 * ========================================================================== */
/* =============================================================================
 * ! L'IMPRONTA DI UN FILE LOCALE ADESSO SI PUO' CALCOLARE, e fino al 15
 * settembre 2026 non si poteva.
 *
 * Il commento sopra registro_scrivi() spiega perche' l'impronta si PRENDEVA
 * dall'elenco invece di ricalcolarla: sha256() della libc voleva il buffer
 * INTERO in memoria, e su una macchina con 32 MB un file da 33 MB non ci sta.
 * Da quando esiste la SHA-256 incrementale — sha256_avvia/dai/fine, arrivata
 * con la ripresa degli scaricamenti — un file si legge a pezzi da 4 KB e
 * l'impronta si costruisce mentre passa: la memoria non c'entra piu'.
 *
 * Rende 0 e riempie `esa`, oppure -1 se il file non si e' potuto leggere tutto.
 * ========================================================================== */
static int impronta_locale(const char *perc, char esa[65])
{
    static unsigned char pezzo[4096];
    Sha256 sha;
    int    fd, n;

    fd = open(perc, O_RDONLY);
    if (fd < 0) return -1;

    sha256_avvia(&sha);
    while ((n = (int)read(fd, pezzo, sizeof(pezzo))) > 0)
        sha256_dai(&sha, pezzo, (size_t)n);
    close(fd);

    if (n < 0) return -1;
    sha256_fine_esa(&sha, esa);
    return 0;
}

static int e_libreria(const char *p)
{
    unsigned int n = (unsigned int)strlen(p);
    const char  *nome = strrchr(p, '/');

    /* libz.so and libz.so.1 alike: since 3 November 2026 the programs load
     * the versioned name, and it must arrive before them (4 November 2026) */
    nome = nome ? nome + 1 : p;
    return (n > 3 && strcmp(p + n - 3, ".so") == 0) || strstr(nome, ".so.") != NULL;
}

/* Rende 1 se il percorso ASSOLUTO esiste, e ne mette la dimensione in *dim. */
static int esiste(const char *percorso, long *dim)
{
    struct stat st;

    if (stat(percorso, &st) != 0) return 0;
    if (dim) *dim = (long)st.st_size;
    return 1;
}

/* Scorre elenco.txt e scrive nel registro le righe `file` del pacchetto `id`.
 * Rende quante ne ha scritte; conta a parte quelle che sul disco non ci sono
 * e quelle che ci sono con un'altra dimensione.
 *
 * ! UN GIRO DI ELENCO PER PACCHETTO, e non e' uno spreco: l'alternativa e'
 * tenere in memoria millecinquecento righe per raggrupparle, e su EX-OS la
 * memoria non torna indietro. Un file di centoquaranta kilobyte letto otto
 * volte e' meno di un megabyte di letture. */
static const char *registro_impronta(const char *percorso);

static int disco_giusto(const char *percorso, long byte, const char *impronta_server);

static long file_del_pacchetto(FILE *out, const char *elenco, const char *id,
                               long *mancano, long *diversi)
{
    FILE *f = fopen(elenco, "r");
    char  riga[RIGA_MAX];
    long  scritti = 0;

    if (f == NULL) return -1;

    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *p, *sbyte, *impronta, *pac, *t;
        char  assoluto[PERC_MAX];
        long  dim = 0;
        int   uguale;

        if (riga[0] == '#') continue;

        /* percorso<TAB>byte<TAB>sha256<TAB>pacchetto */
        p = riga;
        t = strchr(p, '\t');       if (t == NULL) continue; *t = '\0'; sbyte    = t + 1;
        t = strchr(sbyte, '\t');   if (t == NULL) continue; *t = '\0'; impronta = t + 1;
        t = strchr(impronta, '\t');if (t == NULL) continue; *t = '\0'; pac      = t + 1;
        t = strchr(pac, '\t');     if (t != NULL) *t = '\0';   /* la quinta colonna: pezzi= */
        pac = ripulisci(pac);
        if (strcmp(pac, id) != 0) continue;

        unisci(assoluto, sizeof(assoluto), "/", p);
        if (!esiste(assoluto, &dim)) { (*mancano)++; continue; }

        /* The register's word is taken only when it already says this hash;
         * anything else is read from the disk. */
        {
            const char *mia = registro_impronta(p);
            char        esa[72];

            uguale = dim == atol(sbyte);
            if (uguale && (mia == NULL || strcasecmp(mia, impronta) != 0))
                uguale = disco_giusto(p, dim, impronta);   /* read once (0.050) */
            (void)esa;
        }

        if (!uguale) {
            /* C'e', ma non e' quello dell'elenco. Si registra senza impronta:
             * il file appartiene al pacchetto — va tolto da `-remove` — ma
             * `-check` non deve credere di sapere com'e' fatto. */
            fprintf(out, "file     = - %s\n", p);
            (*diversi)++;
        } else {
            fprintf(out, "file     = %s %s\n", impronta, p);
        }
        scritti++;
    }
    fclose(f);
    return scritti;
}

/* (0.050) the block of `id` from the register as it is: an application with
 * the same build was not looked at, and its files stay as they were. */
static int registro_copia(FILE *out, const char *id)
{
    FILE *f = fopen(REG, "r");
    char  riga[RIGA_MAX], cerco[ID_MAX + 4];
    int   dentro = 0, copiato = 0;

    if (f == NULL) return 0;
    snprintf(cerco, sizeof(cerco), "[%s]", id);
    while (fgets(riga, sizeof(riga), f) != NULL) {
        if (riga[0] == '[') {
            dentro = strncmp(riga, cerco, strlen(cerco)) == 0;
            if (dentro) { fputs("\n", out); copiato = 1; }
        }
        if (dentro && riga[0] != '\n') fputs(riga, out);
    }
    fclose(f);
    return copiato;
}

static int comando_registro_crea(const char *albero)
{
    Pacchetto *v = NULL;
    char      cat[PERC_MAX], ele[PERC_MAX], ver[PERC_MAX];
    char      versione[16], data[32], assoluto[PERC_MAX];
    FILE     *out;
    int       n, i, installati = 0, senza_prova = 0;
    long      tot = 0, tot_mancano = 0, tot_diversi = 0;

    if (!boot_si_scrive()) {
        fprintf(stderr, "netupdate: non posso scrivere %s (%s).\n",
                REG, strerror(errno));
        return 1;
    }

    unisci(ver, sizeof(ver), albero, "versione.txt");
    unisci(cat, sizeof(cat), albero, "catalogo.txt");
    unisci(ele, sizeof(ele), albero, "elenco.txt");
    /* a published tree with app.txt (0.050): that is the catalogue; the one
     * downloaded is already in catalogo.txt (manifesto) */
    if (strcmp(albero, TMPDIR) != 0) {
        char app[PERC_MAX];

        unisci(app, sizeof(app), albero, "app.txt");
        if (access(app, F_OK) == 0) { copia_str(cat, app, PERC_MAX); g_nuovo = 1; }
    }

    if (chiave_da_file(ver, "versione", versione, sizeof(versione)) != 0) {
        fprintf(stderr, "netupdate: %s non c'e' o non dice la versione.\n", ver);
        fprintf(stderr, "           \"%s\" non e' un albero pubblicato: dentro\n", albero);
        fprintf(stderr, "           ci vogliono versione.txt, catalogo.txt,\n");
        fprintf(stderr, "           elenco.txt e file/ - li fa `make netinst`.\n");
        return 1;
    }
    if (chiave_da_file(ver, "data", data, sizeof(data)) != 0)
        copia_str(data, "?", sizeof(data));
    if (arch_giusta(ver) != 0) return 1;

    n = blocchi_leggi(cat, &v);
    if (n <= 0) {
        fprintf(stderr, "netupdate: %s non c'e' o non nomina nessun pacchetto.\n", cat);
        return 1;
    }

    /* Chi c'e' davvero su QUESTA macchina: la chiave `prova` del catalogo, che
     * e' un percorso che se c'e' dice che il pacchetto c'e'. */
    for (i = 0; i < n; i++) {
        if (v[i].prova[0] == '\0') { senza_prova++; continue; }
        unisci(assoluto, sizeof(assoluto), "/", v[i].prova);
        v[i].c_e = esiste(assoluto, NULL);
        if (v[i].c_e) installati++;
    }

    printf("Registro da %s - sistema %s del %s\n\n", albero, versione, data);

    if (installati == 0) {
        printf("  Nessuno dei %d pacchetti del catalogo risulta installato qui:\n", n);
        printf("  nessuna delle loro `prova` esiste sul disco. Non scrivo niente,\n");
        printf("  perche' un registro vuoto direbbe una cosa falsa.\n");
        return 1;
    }

    /* ! SI SCRIVE ACCANTO, E SI SOSTITUISCE ALLA FINE. Scrivere sopra il
     * registro buono vuol dire che una macchina spenta a meta' scrittura si
     * risveglia con un registro TRONCATO — che e' un registro che mente, e
     * `-remove` cancella quel che ci trova scritto. Cosi' invece il caso
     * peggiore e' ritrovarsi senza registro, che si rifa' in un comando. */
    out = fopen(REG_NEW, "w");
    if (out == NULL) {
        fprintf(stderr, "netupdate: non riesco a scrivere %s (%s)\n",
                REG_NEW, strerror(errno));
        return 1;
    }

    fprintf(out, "# =============================================================\n");
    fprintf(out, "# netupdate.reg - cosa c'e' installato su questa macchina\n");
    fprintf(out, "#\n");
    fprintf(out, "# Lo scrive netupdate, e lo riscrive INTERO a ogni\n");
    fprintf(out, "# installazione, aggiornamento e rimozione.\n");
    fprintf(out, "#\n");
    fprintf(out, "# ! NON SI CORREGGE A MANO ALLA LEGGERA: `-remove` cancella\n");
    fprintf(out, "# dal disco i file scritti qui dentro.\n");
    fprintf(out, "#\n");
    fprintf(out, "#   nome     come si chiama, per chi legge\n");
    fprintf(out, "#   versione la versione del sistema da cui e' arrivato\n");
    fprintf(out, "#   data     la data dell'albero pubblicato da cui viene,\n");
    fprintf(out, "#            non quella di questa scrittura: serve a dire\n");
    fprintf(out, "#            CONTRO COSA e' stato confrontato l'ultima volta\n");
    fprintf(out, "#   vuole    un pacchetto che deve restare finche' c'e'\n");
    fprintf(out, "#            questo (piu' righe = piu' pacchetti)\n");
    fprintf(out, "#   file     un file che gli appartiene: \"impronta percorso\".\n");
    fprintf(out, "#            Impronta \"-\" = il file c'e' ma non si sa se e'\n");
    fprintf(out, "#            quello: il prossimo -check lo riguardera'.\n");
    fprintf(out, "# =============================================================\n");

    for (i = 0; i < n; i++) {
        long scritti, mancano = 0, diversi = 0;
        int  k;

        if (!v[i].c_e) continue;

        if (fra(g_fermi, g_nfermi, v[i].id) && registro_copia(out, v[i].id)) {
            printf("  %-12s uguale (versione %s, build %s)\n", v[i].id,
                   v[i].versione, v[i].build);
            continue;
        }

        fprintf(out, "\n[%s]\n", v[i].id);
        fprintf(out, "nome     = %s\n", v[i].nome);
        if (v[i].dice[0]) fprintf(out, "dice     = %s\n", v[i].dice);
        fprintf(out, "versione = %s\n", g_nuovo && v[i].versione[0] ? v[i].versione : versione);
        if (v[i].build[0]) fprintf(out, "build    = %s\n", v[i].build);
        fprintf(out, "data     = %s\n", data);
        if (v[i].prova[0]) fprintf(out, "prova    = %s\n", v[i].prova);
        /* ! `sempre` VA NEL REGISTRO, non solo nel catalogo: e' `-remove` a
         * doverlo sapere, e -remove non tocca la rete. */
        if (v[i].sempre)   fprintf(out, "sempre   = si\n");
        /* E `menu` per la stessa ragione: la voce va tolta insieme ai file. */
        for (k = 0; k < v[i].n_menu; k++)
            fprintf(out, "menu     = %s\n", v[i].menu[k]);
        for (k = 0; k < v[i].n_vuole; k++)
            fprintf(out, "vuole    = %s\n", v[i].vuole[k]);

        scritti = file_del_pacchetto(out, ele, v[i].id, &mancano, &diversi);
        /* Un albero su un supporto (-registro:crea <albero>) ha l'elenco del
         * pacchetto nel suo file, non cucito in fondo a elenco.txt come fa
         * manifesto() con quello scaricato. */
        if (scritti == 0 && mancano == 0 && v[i].elenco[0]) {
            char suo[PERC_MAX];

            unisci(suo, sizeof(suo), albero, v[i].elenco);
            scritti = file_del_pacchetto(out, suo, v[i].id, &mancano, &diversi);
            if (scritti < 0) scritti = 0;
        }
        if (scritti < 0) {
            fclose(out);
            remove(REG_NEW);
            fprintf(stderr, "netupdate: non riesco a leggere %s (%s)\n",
                    ele, strerror(errno));
            fprintf(stderr, "           il registro di prima non l'ho toccato.\n");
            return 1;
        }

        printf("  %-12s %6ld file", v[i].id, scritti);
        if (mancano) printf(", %ld che non c%s", mancano,
                            mancano == 1 ? "'e'" : "i sono");
        if (diversi) printf(", %ld divers%c dall'elenco", diversi,
                            diversi == 1 ? 'o' : 'i');
        if (scritti == 0) printf("   ! il catalogo lo dichiara e l'elenco non gli da' niente");
        printf("\n");

        tot += scritti;
        tot_mancano += mancano;
        tot_diversi += diversi;
    }

    if (fclose(out) != 0) {
        remove(REG_NEW);
        fprintf(stderr, "netupdate: %s non si e' chiuso bene: registro non scritto.\n",
                REG_NEW);
        return 1;
    }

    /* rename() di EX-OS non sostituisce la destinazione (EEXIST): il vecchio
     * si toglie prima. Fra le due righe c'e' l'unico istante in cui il
     * registro non c'e' — ed e' il caso buono, non quello cattivo. */
    remove(REG);
    if (rename(REG_NEW, REG) != 0) {
        fprintf(stderr, "netupdate: scritto %s ma non l'ho potuto rinominare (%s).\n",
                REG_NEW, strerror(errno));
        fprintf(stderr, "           Il registro e' quel file: rinominalo a mano in\n");
        fprintf(stderr, "           %s.\n", REG);
        return 1;
    }

    printf("\n%s scritto: %d pacchetti, %ld file.\n", REG, installati, tot);
    if (senza_prova)
        printf("  ! %d pacchetti del catalogo non hanno una `prova`: saltati.\n",
               senza_prova);
    if (tot_mancano)
        printf("  ! %ld file dell'elenco su questo disco non %s: fuori dal\n"
               "    registro, e `-check` %s proporra'.\n", tot_mancano,
               tot_mancano == 1 ? "c'e'" : "ci sono",
               tot_mancano == 1 ? "lo" : "li");
    if (tot_diversi)
        printf("  ! %ld file %s con un'altra dimensione: registrat%c senza\n"
               "    impronta, perche' non %s quell%c dell'elenco.\n", tot_diversi,
               tot_diversi == 1 ? "c'e' ma" : "ci sono ma",
               tot_diversi == 1 ? 'o' : 'i',
               tot_diversi == 1 ? "e'" : "sono",
               tot_diversi == 1 ? 'o' : 'i');
    printf("\n  Adesso:  netupdate -registro\n");
    return 0;
}


/* =============================================================================
 * -check — AGGIORNARE SENZA RESTARE A PIEDI
 *
 * La sequenza, e l'ordine e' la sostanza:
 *
 *   1. si legge la configurazione e ci si collega;
 *   2. si scaricano i TRE file del manifesto e SI VERIFICANO fra loro:
 *      versione.txt porta l'impronta degli altri due, ed e' li' per questo;
 *   3. si confronta l'elenco del server con il REGISTRO di questa macchina;
 *   4. si mostra cosa cambia e SI CHIEDE;
 *   5. si scarica ogni file ACCANTO al suo posto, e lo si verifica PRIMA di
 *      toccare quello che funziona;
 *   6. si sostituisce;
 *   7. kernel e caricatore per ULTIMI, e con la mappa dei settori rifatta;
 *   8. si riscrive il registro.
 *
 * ! CHI SI SPEGNE A META' DEVE RITROVARSI IL VECCHIO O IL NUOVO, MAI UN MEZZO
 * DEI DUE. Da qui: si scarica tutto prima di sostituire niente; ogni file si
 * verifica prima di prendere il posto dell'altro; il settore di avvio si tocca
 * per ultimo, quando il kernel nuovo e' gia' li' ed e' gia' stato verificato.
 *
 * ! E IL VECCHIO NON SI CANCELLA SUBITO, ed e' una conseguenza di come EX-OS
 * esegue i programmi: il caricatore ELF li paglia SU RICHIESTA e tiene
 * l'eseguibile APERTO (kernel/loader/elf.c). Cancellare il file di un
 * programma che sta girando — la shell, o netupdate stesso — vuol dire
 * togliergli da sotto le pagine che non ha ancora letto. Quindi il vecchio si
 * RINOMINA in «.old» e resta li' fino al riavvio; a toglierlo ci pensa il
 * `-check` successivo, che gira dopo, quando quei programmi non ci sono piu'.
 * ============================================================================= */
#define TMPDIR   "/tmp/netupdate"

/* ! DAL 15 SETTEMBRE 2026 QUESTA E' UNA FINESTRA, NON UN TETTO. Qui c'era
 * scritto che due megabyte tengono qualunque file del sistema — il font piu'
 * grosso fa 760 KB, il kernel 258 — e che gli strumenti no, «e infatti quelli
 * si rifiutano dicendolo». Si rifiutavano davvero: il pacchetto `build` si
 * installava senza libcrypto.a, libstdc++.a, cc1 e cc1plus, che da solo fa
 * 37.550.104 byte. Un gcc senza cc1plus non compila niente.
 *
 * Adesso il corpo non ci sta dentro tutto: exhttp_verso() lo consegna a pezzi e
 * scarica_su_file() lo posa sul disco mentre arriva. Questi due megabyte sono
 * il pezzo piu' grande che si maneggia per volta, e servono ancora interi a chi
 * il corpo lo vuole in mano: elenco.txt, catalogo.txt, un archivio da aprire.
 *
 * ! E L'ARCHIVIO E' L'ECCEZIONE CHE RESTA. gzip_apri e tar_estrai lavorano su
 * un buffer, non su un flusso: un pacchetto piu' grande di questo si scarica
 * file per file, e prova_archivio lo dice. */
#define BUF_MAX  (2u * 1024 * 1024)
/* ! THE LISTS HAVE NO SIZE OF THEIR OWN (0.064). With 2 MB fixed a list one
 * byte longer was the end of every update on that machine, this program's own
 * cure included: seen on a real PC on 23 December 2026. prendi() doubles the
 * buffer and asks again. BUF_MAX stays as the first size, and as the archive
 * that is worth holding in one piece. */
static unsigned char *g_buf;
static unsigned int   g_buf_n;

static int buf_cresci(void)
{
    unsigned int   n = g_buf_n ? g_buf_n * 2u : BUF_MAX;
    unsigned char *b;

    if (n < g_buf_n) return -1;
    free(g_buf);                    /* what is in it is of no use: asked again */
    g_buf = NULL;
    b = (unsigned char *)malloc(n);
    if (b == NULL) { g_buf_n = 0; return -1; }
    g_buf = b; g_buf_n = n;
    return 0;
}

/* One request with the buffer as it is now; no memory is an error like others. */
static int buf_chiedi(const char *url, ExHttpEsito *e)
{
    if (g_buf == NULL && buf_cresci() != 0) {
        memset(e, 0, sizeof *e);
        strcpy(e->errore, "non basta la memoria");
        return 0;
    }
    return exhttp_prendi(url, g_buf, g_buf_n, e);
}

/* ! IL SILENZIO E' UNA MODALITA', NON UN'OPZIONE DI STAMPA. `-auto` gira a
 * OGNI AVVIO, prima che qualcuno abbia chiesto niente: un messaggio a ogni
 * accensione — «la rete non e' pronta», «il server non risponde» — e' rumore
 * che dopo tre giorni si smette di leggere, e il giorno che dice qualcosa di
 * vero nessuno lo vede. Quando g_zitto e' acceso, netupdate parla SOLO se ha
 * una novita' da dire; tutto il resto lo scopre chi lancia `-check` a mano,
 * che e' il momento in cui ha senso raccontarlo. */
static int g_zitto = 0;

/* La scadenza del giro di rete, in colpi di clock(). Zero = nessuna.
 *
 * ! UN CONTROLLO ALL'AVVIO NON PUO' TENERE FERMA UNA MACCHINA. Senza scadenza,
 * un server irraggiungibile costerebbe il timeout del TCP a ogni accensione, e
 * quella e' la ragione per cui la gente spegne gli aggiornamenti automatici.
 * Cinque secondi: se non risponde in cinque secondi, se ne parla al prossimo
 * avvio. exhttp_attesa() chiama `respiro` durante le attese, e uno zero
 * annulla la richiesta. */
static long g_scadenza = 0;

static int respiro(void *dato)
{
    (void)dato;
    if (g_scadenza == 0) return 1;
    return clock() < g_scadenza;
}

/* Il registro caricato per il confronto. Un'arena e un indice invece di
 * millecinquecento malloc: su EX-OS la memoria non torna indietro.
 *
 * ! NO FIXED CEILING (4 November 2026). Up to 0.041 the arena was 192 KB and
 * the index 2048 entries: the laptop's register, 3298 files after codecs and
 * VLC, did not fit ("il registro non ci sta in memoria: confronto parziale")
 * and -check counted 1418 installed files as unknown. Now a first pass over
 * the file counts the lines and the bytes, and both are allocated once, as
 * large as this register needs. */
static char  *g_arena;
static int    g_arena_uso, g_arena_max;
typedef struct { char *percorso; char *impronta; } Voce;
static Voce  *g_voce;
static int    g_nvoci, g_voci_max;
static char **g_pac;                    /* the [id] of the register */
static int    g_npac;

/* Il verdetto su un file dell'elenco. */
enum { UGUALE = 0, CAMBIATO, DA_VERIFICARE, MAI_INSTALLATO, SCONOSCIUTO };

static char *arena_metti(const char *s)
{
    int   n = (int)strlen(s) + 1;
    char *p;

    if (g_arena_uso + n > g_arena_max) return NULL;
    p = &g_arena[g_arena_uso];
    memcpy(p, s, (size_t)n);
    g_arena_uso += n;
    return p;
}

static int registro_carica(void)
{
    FILE *f = fopen(REG, "r");
    char  riga[RIGA_MAX];
    long  righe = 0, byte = 0;

    g_nvoci = 0;
    g_npac = 0;
    g_arena_uso = 0;
    if (f == NULL) return -1;

    /* first pass: every line could be a "file" line; its bytes bound the
     * arena (impronta and percorso together are shorter than the line) */
    while (fgets(riga, sizeof(riga), f) != NULL) {
        righe++;
        byte += (long)strlen(riga) + 2;
    }
    if (righe + 1 > g_voci_max || byte + 1 > g_arena_max) {
        free(g_voce);
        free(g_arena);
        free(g_pac);
        g_voce  = (Voce *)malloc((size_t)(righe + 1) * sizeof(Voce));
        g_arena = (char *)malloc((size_t)byte + 1);
        g_pac   = (char **)malloc((size_t)(righe + 1) * sizeof(char *));
        g_voci_max  = (int)righe + 1;
        g_arena_max = (int)byte + 1;
        if (g_voce == NULL || g_arena == NULL || g_pac == NULL) {
            free(g_voce);  g_voce = NULL;
            free(g_arena); g_arena = NULL;
            free(g_pac);   g_pac = NULL;
            g_voci_max = g_arena_max = 0;
            fclose(f);
            printf("  ! il registro (%ld righe, %ld KB) non ci sta in memoria\n",
                   righe, byte / 1024);
            return -1;
        }
    }
    rewind(f);

    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *r = ripulisci(riga), *val, *sp;

        if (r[0] == '[') {                         /* an installed package */
            char *fine = strchr(r, ']');

            if (fine == NULL || g_npac + g_nvoci >= g_voci_max) continue;
            *fine = '\0';
            if ((g_pac[g_npac] = arena_metti(r + 1)) != NULL) g_npac++;
            continue;
        }
        if ((val = valore_se(r, "file")) == NULL) continue;

        sp = val;
        while (*sp && *sp != ' ' && *sp != '\t') sp++;
        if (*sp == '\0') continue;
        *sp++ = '\0';
        while (*sp == ' ' || *sp == '\t') sp++;

        if (g_nvoci + g_npac >= g_voci_max) break; /* the file grew meanwhile */
        g_voce[g_nvoci].impronta = arena_metti(val);
        g_voce[g_nvoci].percorso = arena_metti(sp);
        if (!g_voce[g_nvoci].impronta || !g_voce[g_nvoci].percorso) {
            printf("  ! il registro e' cambiato mentre lo leggevo: confronto parziale\n");
            break;
        }
        g_nvoci++;
    }
    fclose(f);
    return g_nvoci;
}

/* Is the package `id` installed here? (registro_carica first.) */
static int pacchetto_installato(const char *id)
{
    int i;

    for (i = 0; i < g_npac; i++)
        if (strcmp(g_pac[i], id) == 0) return 1;
    return 0;
}

/* ! A FILE THAT IS NOT HERE, OF A PACKAGE THAT IS, IS PART OF THE UPDATE
 * (4 November 2026). Up to 0.042 a missing file was "never installed" unless
 * essential, and -check -yes left it out: the laptop got xmlwf linked to
 * /lib/libm.so.4 and not libm.so.4 ("cannot open shared object file"), and
 * none of the libz.so.1, libssl.so.4, liblzma.so.5 that came with the
 * packages it has. "Never installed" is for the files of packages this
 * machine does not have. */
static int g_riga_essenziale;            /* set by riga_elenco, below */

static int file_dovuto(const char *pac)
{
    return g_riga_essenziale || pacchetto_installato(pac) || fra(g_aggiunti, g_naggiunti, pac);
}

static const char *registro_impronta(const char *percorso)
{
    int i;

    for (i = 0; i < g_nvoci; i++)
        if (strcmp(g_voce[i].percorso, percorso) == 0) return g_voce[i].impronta;
    return NULL;
}

/* -----------------------------------------------------------------------------
 * La rete, in due righe: un URL e un buffer.
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * LA CACHE DI MEZZO — perche' ogni URL porta in coda "?n=..."
 *
 * ! MISURATO IL 14 SETTEMBRE 2026. Dopo aver ripubblicato boot/stage2.bin, il
 * server continuava a consegnare i byte vecchi: impronta 7aac9961..., mentre
 * elenco.txt dichiarava 15c78a82... Il file la' sopra era giusto; a rispondere
 * era Cloudflare, che sta davanti ad Altervista, con
 *     cf-cache-status: HIT
 *     Age: 16685            (quattro ore e mezza)
 *     Cache-Control: max-age=2592000   (trenta giorni, li mette l'origine)
 * Lo stesso URL con un parametro qualsiasi in coda tornava subito giusto.
 *
 * ! E' LA SPIEGAZIONE DEL "SERVER CHE SI CONTRADDICE": versione.txt, piccolo e
 * riscritto per ultimo, usciva dalla cache prima degli altri, cosi' il
 * catalogo appena pubblicato veniva confrontato con dei file di ieri e
 * l'impronta non tornava. Non era il repository a essere incoerente.
 *
 * Il valore nasce una volta sola per esecuzione: dentro una stessa passata i
 * file si scaricano una volta a testa, quindi non si perde nessuna cache utile,
 * e una passata nuova (dopo una pubblicazione) ne chiede sempre di freschi.
 * --------------------------------------------------------------------------- */
static unsigned g_nonce = 0;

static unsigned nonce(void)
{
    if (g_nonce == 0) {
        g_nonce = (unsigned)time(NULL) ^ ((unsigned)getpid() << 16);
        if (g_nonce == 0) g_nonce = 1;   /* zero vuol dire "non ancora" */
    }
    return g_nonce;
}

static void url_componi(char *out, int max, const Config *c, const char *coda)
{
    int i = 0, j;
    const char *schema = "http://";
    char cod[16];

    for (j = 0; schema[j] && i < max - 1; j++) out[i++] = schema[j];
    for (j = 0; c->url[j] && i < max - 1; j++) out[i++] = c->url[j];
    if (coda[0] != '/' && i < max - 1) out[i++] = '/';
    for (j = 0; coda[j] && i < max - 1; j++) out[i++] = coda[j];

    snprintf(cod, sizeof(cod), "?n=%x", nonce());
    for (j = 0; cod[j] && i < max - 1; j++) out[i++] = cod[j];
    out[i] = '\0';
}

/* Scarica in g_buf. Rende i byte, o -1 dicendo perche'. */
static long prendi(const char *url)
{
    ExHttpEsito e;
    int         ok;

    while ((ok = buf_chiedi(url, &e)) != 0 &&
           e.codice == 200 && e.troncata && !e.errore[0] && e.byte >= g_buf_n)
        if (buf_cresci() != 0) goto poca;
    if (!ok) {
        if (!g_zitto) printf("  ! %s\n", e.errore[0] ? e.errore : "non riuscito");
        return -1;
    }
    if (e.codice != 200) {
        if (!g_zitto) printf("  ! %s: il server risponde %d\n", url, e.codice);
        return -1;
    }
    if (e.troncata) {
        /* il server ha chiuso prima della fine, e lo dice lui: il buffer
         * piccolo e' gia' cresciuto qui sopra */
        if (!g_zitto) {
            printf("  ! %s: %s\n", url, e.errore[0] ? e.errore : "arrivato a meta'");
        }
        return -1;
    }
    return (long)e.byte;
poca:
    if (!g_zitto) printf("  ! %s: non basta la memoria per tenerlo\n", url);
    return -1;
}

/* =============================================================================
 * IL BIT DI ESECUZIONE — chi arriva dalla rete deve poter partire
 *
 * ! UN PROGRAMMA SCARICATO NASCEVA SENZA x, E NON SE NE ACCORGEVA NESSUNO.
 * `scrivi_file` apriva con O_WRONLY|O_CREAT|O_TRUNC e basta: il file usciva
 * 0644. Su un sistema installato da CD o da floppy il problema non c'era,
 * perche' `install` fa chmod(0755) su quel che copia; su uno riempito dalla
 * rete, no.
 *
 * ! E IL SINTOMO ACCUSAVA GLI UTENTI. Da root tutto funzionava — i controlli
 * sui permessi a lui non si applicano — quindi sembrava che fosse un problema
 * di permessi degli UTENTI, e si andava a cercare fra gruppi e sudo. Invece
 * `ls -l /bin/sudo` diceva `-rw-r--r--`: quel file non era eseguibile per
 * nessuno.
 *
 * ! LA REGOLA NON E' NUOVA, E' QUELLA DI install. `install` ha gia' deciso
 * quali directory contengono programmi, e perche' 0755 (vedi
 * e_directory_di_programmi in bin/install/install.c): «chi lo possiede lo
 * cambia, tutti lo leggono e lo eseguono, e' quello che ci si aspetta da /bin
 * su qualunque Unix». Qui si ripete quella regola sui percorsi dell'albero di
 * rete, che hanno un livello in piu'. Inventarne una seconda vorrebbe dire due
 * idee di cosa sia un programma, che prima o poi divergono.
 *
 * ! E CI SONO ANCHE GLI STRUMENTI, che install non vede mai: gcc, cc1, as, ld
 * e i loro amici arrivano SOLO dalla rete, e sono la meta' del motivo per cui
 * questo difetto fa male.
 * ========================================================================== */
/* 1 if rel (no leading slash) is under exos/<name>/bin/ or exos/<name>/sbin/. */
static int dir_di_pacchetto(const char *rel)
{
    const char *p;

    if (strncmp(rel, "exos/", 5) != 0) return 0;
    p = strchr(rel + 5, '/');
    if (p == NULL || p == rel + 5) return 0;
    p++;
    return strncmp(p, "bin/", 4) == 0 || strncmp(p, "sbin/", 5) == 0;
}

static int e_programma(const char *rel)
{
    static const char *dirs[] = {
        "bin/", "dev/", "drivers/", "exwin/bin/",
        "exos/bin/", "exos/libexec/", "exos/i386-exos/bin/",
        NULL
    };
    int i;

    while (*rel == '/') rel++;

    for (i = 0; dirs[i]; i++)
        if (strncmp(rel, dirs[i], strlen(dirs[i])) == 0) return 1;

    /* ! THE PACKAGES WITH A TREE OF THEIR OWN (6/11/2026): exos/apache2/bin,
     * exos/mariadb/bin, exos/valkey/bin, exos/php/bin. They were not in the
     * list above, so everything there arrived 0644: on the laptop
     * `ls -l /exos/apache2/bin` said -rw-r--r-- for httpd, and apache.sh (the
     * check of netupdate 0.044) was the first to notice. exos/<name>/bin/ and
     * exos/<name>/sbin/, one level down, whatever the name. */
    if (dir_di_pacchetto(rel)) return 1;

    /* ! E LE LIBRERIE CONDIVISE, DOVUNQUE SIANO. Una .so si carica, non si
     * esegue, ma il caricatore la apre come un eseguibile e su un sistema
     * dove i permessi mordono senza x non la aprirebbe. exhttp.so sta in
     * /exwin/lib, che non e' una directory di programmi: se si guardasse solo
     * la cartella, netupdate resterebbe senza la libreria con cui parla. */
    {
        unsigned int l = (unsigned int)strlen(rel);

        if (l > 3 && strcmp(rel + l - 3, ".so") == 0) return 1;
    }
    return 0;
}

static int scrivi_file(const char *dove, const unsigned char *dati, long n)
{
    int  fd = open(dove, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    long fatti = 0;

    if (fd < 0) return -1;
    while (fatti < n) {
        int k = (int)write(fd, dati + fatti, (unsigned int)(n - fatti));

        if (k <= 0) break;
        fatti += k;
    }
    close(fd);
    return (fatti == n) ? 0 : -1;
}

/* L'impronta di cio' che si e' appena scaricato. Qui sha256() basta e avanza:
 * il buffer c'e' gia' tutto, per costruzione. */
static int impronta_e(const unsigned char *dati, long n, const char *attesa)
{
    char esa[65];

    sha256_esa(dati, (size_t)n, esa);
    return strcasecmp(esa, attesa) == 0;
}

/* Scarica <coda> dal server, verifica l'impronta se `attesa` non e' NULL, e lo
 * scrive in `dove`. Rende 0 se e' andata. */
static int prendi_verifica_scrivi(const Config *c, const char *coda,
                                  const char *attesa, const char *dove)
{
    char url[URL_MAX + 128];
    long n;

    url_componi(url, sizeof(url), c, coda);
    n = prendi(url);
    if (n < 0) return -1;

    if (attesa != NULL && !impronta_e(g_buf, n, attesa)) {
        if (!g_zitto) {
            printf("  ! %s non ha l'impronta che versione.txt dichiara.\n", coda);
            printf("    Il server si contraddice: non tocco niente.\n");

            /* ! UN FILE VUOTO NON E' UN FILE CORROTTO, ED E' UN'ALTRA
             * DIAGNOSI. Aggiunto il 14 settembre 2026, dopo che un
             * catalogo.txt caricato male e rimasto a ZERO BYTE ha prodotto
             * questo messaggio: corretto, e muto sulla causa. Chi lo leggeva
             * andava a cercare un errore nel pacchetto o in netupdate, mentre
             * bastava ricaricare un file.
             *
             * ! E LA DIFFERENZA SI VEDE IN UN NUMERO CHE ABBIAMO GIA'. Non
             * costa una richiesta in piu' ne' un controllo nuovo: sono i byte
             * che abbiamo appena scaricato, e dirli separa «il server ha
             * qualcos'altro» da «il server non ha niente». */
            if (n == 0) {
                printf("\n");
                printf("    ! E %s SUL SERVER E' VUOTO: zero byte.\n", coda);
                printf("      Non e' un pacchetto sbagliato, e' un file che\n");
                printf("      non e' stato caricato. Ricaricalo e riprova:\n");
                printf("      il resto del server puo' essere a posto.\n");
            } else {
                printf("    (%s sul server e' di %ld byte)\n", coda, n);
            }
        }
        return -1;
    }
    if (scrivi_file(dove, g_buf, n) != 0) {
        if (!g_zitto)
            printf("  ! non riesco a scrivere %s (%s)\n", dove, strerror(errno));
        return -1;
    }
    return 0;
}

/* Le directory di un percorso, create una per una. Un file nuovo puo' stare
 * in una directory che questa macchina non ha mai avuto. */
static void crea_strada(const char *percorso)
{
    char b[PERC_MAX];
    int  i;

    for (i = 0; percorso[i] && i < PERC_MAX - 1; i++) {
        b[i] = percorso[i];
        if (percorso[i] == '/' && i > 0) {
            b[i] = '\0';
            mkdir(b, 0755);        /* EEXIST va benissimo */
            b[i] = '/';
        }
    }
}

/* Spezza una riga di elenco.txt. Rende 0 se non e' una riga buona. */
/* ! LA QUINTA COLONNA, QUANDO C'E', DICE CHE IL FILE E' PUBBLICATO A PEZZI:
 * «pezzi=16777216» vuol dire che sul server non c'e' `firefox` ma firefox.p000,
 * .p001, ... ognuno di quei byte (l'ultimo quel che resta). Byte e impronta
 * della riga restano quelli del file INTERO. Finisce qui, in una globale che
 * vale per l'ultima riga letta: scarica_e_metti la guarda subito dopo. */
static long g_riga_pezzo = 0;

/* "essenziale" in a later column (netupdate 0.031, kernel 0.263): a system
 * component the machine cannot do without - the kernel, its modules, libc,
 * sh... A missing one is not "never installed by choice": it travels with
 * the changed files, -yes included. Older netupdates ignore the column. */
static int g_riga_essenziale = 0;

static int riga_elenco(char *riga, char **perc, long *byte,
                       char **impronta, char **pac)
{
    char *t, *q;

    g_riga_pezzo = 0;
    g_riga_essenziale = 0;
    if (riga[0] == '#' || riga[0] == '\n' || riga[0] == '\0') return 0;
    *perc = riga;
    t = strchr(riga, '\t');      if (!t) return 0; *t = '\0'; *byte = atol(t + 1);
    t = strchr(t + 1, '\t');     if (!t) return 0; *impronta = t + 1;
    t = strchr(t + 1, '\t');     if (!t) return 0; *t = '\0';
    q = strchr(t + 1, '\t');
    if (q != NULL) *q = '\0';
    while (q != NULL) {                    /* the extra columns, any order */
        char *c = q + 1;

        q = strchr(c, '\t');
        if (q != NULL) *q = '\0';
        if (strncmp(c, "pezzi=", 6) == 0) {
            g_riga_pezzo = atol(c + 6);
            if (g_riga_pezzo < 65536) g_riga_pezzo = 0; /* un numero assurdo */
        } else if (strncmp(c, "essenziale", 10) == 0 &&
                   (c[10] == '\0' || c[10] == '\r' || c[10] == '\n')) {
            g_riga_essenziale = 1;
        }
    }
    *pac = ripulisci(t + 1);
    return (*perc)[0] != '\0';
}

/* -----------------------------------------------------------------------------
 * e_configurazione — i file che appartengono a QUESTA macchina
 *
 * ! UN AGGIORNAMENTO CHE SOVRASCRIVE LA CONFIGURAZIONE E' UN AGGIORNAMENTO CHE
 * ROMPE LA MACCHINA. /boot/kernel.cfg dice quali driver caricare, che tastiera
 * ha chi ci scrive, cosa montare all'avvio: e' il risultato di
 * un'installazione e di `hwconfig`, non un file di sistema uguale per tutti.
 * Il server ne pubblica una copia — quella del CD, che serve a chi installa —
 * e senza questa guardia `-check` la copiava sopra, cancellando la tastiera
 * italiana, i montaggi e i driver di quella macchina.
 *
 * ! E NON SI FONDE QUI. `install` sa fonderlo (aggiorna_kernel_cfg in
 * bin/install/install.c, con scritto perche' «lo lascio com'e'» non bastava):
 * quella logica esiste, sta li', e riscriverla qui vorrebbe dire due fusioni
 * che divergono. Quindi netupdate non tocca, e DICE che non tocca — un file
 * saltato in silenzio e' un file che qualcuno credera' aggiornato.
 * --------------------------------------------------------------------------- */
static int e_configurazione(const char *percorso)
{
    static const char *SUE[] = {
        "boot/kernel.cfg",      /* driver, tastiera, montaggi: di questa macchina */
        "boot/telnetd.cfg",     /* chi puo' entrare da telnet, e come             */

        /* ! E autoexec.sh, DAL 14 SETTEMBRE 2026. E' il file in cui si scrive
         * cosa deve partire su QUESTA macchina, e viaggiava nel pacchetto
         * `sistema` come un file qualunque: chi ci aveva aggiunto una riga —
         * `telnetd -s &` per farsi raggiungere, un driver da accendere — se la
         * ritrovava cancellata al primo aggiornamento.
         *
         * ! E SPARIVA SENZA DIRE NIENTE, che e' la parte che fa perdere tempo.
         * L'unica traccia era un `autoexec.sh.old` accanto, e chi non sapeva
         * di doverlo cercare concludeva che il servizio fosse morto da se'.
         * E' successo: la shell remota e' sparita dall'avvio e si e' cercato
         * il guasto in telnetd.
         *
         * Vale la stessa ragione di kernel.cfg: e' la configurazione di questa
         * macchina, non del sistema. Chi vuole quella pubblicata la copia da
         * /cdrom o dall'albero, a mano, sapendo cosa sta sostituendo. */
        "boot/autoexec.sh",     /* cosa parte all'avvio: di questa macchina       */

        /* ! E avvio.sh PER LA STESSA IDENTICA RAGIONE, che qui e' anche piu'
         * forte: quel file non lo scrive una persona, lo RISCRIVE `hwconfig`
         * con il driver della scheda di rete che c'e' in questa macchina. La
         * copia pubblicata e' quella del CD, che nomina i driver del CD:
         * copiarla sopra vuol dire spegnere la rete di chi aggiorna, e
         * scoprirlo al riavvio dopo.
         *
         * ! NON E' UN FILE CHE MANCHERA' A NESSUNO: il sistema di base si
         * installa sempre da floppy o da CD, con `install`, e avvio.sh arriva
         * di li'. netupdate viene DOPO, e aggiunge - non fonda. */
        "boot/avvio.sh",        /* lo riscrive hwconfig, scheda per scheda        */
        0
    };
    int i;

    for (i = 0; SUE[i]; i++)
        if (strcmp(percorso, SUE[i]) == 0) return 1;
    return 0;
}

/* I due file dell'avvio si riconoscono dal PERCORSO e non dal pacchetto, ed e'
 * voluto: chi deve saperlo e' il codice della mappa dei settori, e quello
 * conosce /boot/kernel.bin e /boot/stage2.bin per nome — bootverify() prende
 * proprio quei nomi. Legare la cosa all'etichetta del catalogo vorrebbe dire
 * che rinominare un pacchetto cambia il modo in cui si aggiorna un kernel. */
static int e_avvio(const char *percorso)
{
    return strcmp(percorso, "boot/kernel.bin") == 0 ||
           strcmp(percorso, "boot/stage2.bin") == 0;
}

/* ! IL SISTEMA DI BASE NON E' UN FILE COME GLI ALTRI (@RDBOOT, kernel 0.269).
 * Stage 2 lo carica dai settori scritti in una sua tabella, e un rdboot.lz4
 * nuovo sta su settori nuovi: finche' bootinstall non riscrive la tabella,
 * Stage 2 legge quelli vecchi, la somma non torna e la macchina parte SENZA
 * il sistema di base (parte, ma col disco su / dall'inizio). Il file si
 * sostituisce come tutti gli altri - non serve a bootverify - e poi si
 * riscrive l'avvio. Su un kernel prima del 0.269 bootinstall la tabella non
 * la scrive: ci pensa il giro dopo, o `netupdate -avvio`. */
static int g_rdboot_nuovo;

static int e_rdboot(const char *percorso)
{
    return strcmp(percorso, "boot/rdboot.lz4") == 0;
}

/* ! A MAP THAT FAILED MUST BE TRIED AGAIN (0.049, voce 60). Until 0.048 the
 * message said "rilancia netupdate", and the next run did not rewrite it:
 * rdboot.lz4 matched the server, so nothing to do, or worse it removed
 * rdboot.lz4.old - the sectors the old map still points to. Now the failure
 * leaves this file; -check rewrites the map first while it is there, and
 * fase_avvio removes it when the map is good. */
#define AVVIO_SOSPESO "/boot/netupdate.avvio"

static int avvio_sospeso(void)
{
    int fd = open(AVVIO_SOSPESO, O_RDONLY);

    if (fd < 0) return 0;
    close(fd);
    return 1;
}

static void avvio_sospeso_segna(void)
{
    int fd = open(AVVIO_SOSPESO, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (fd < 0) return;
    write(fd, "mappa da riscrivere\n", 20);
    close(fd);
}

static int menu_e_quello(const char *impronta_server);

static int verdetto(const char *percorso, const char *impronta_server)
{
    const char *mia = registro_impronta(percorso);
    char        assoluto[PERC_MAX];

    /* ! IL MENU CON DENTRO LE VOCI DEI PACCHETTI NON E' «CAMBIATO». Le ha
     * scritte netupdate stesso (chiave `menu`), e senza questa riga ogni
     * -check troverebbe applicazioni.txt diverso da quello del server, lo
     * riscaricherebbe e ci rimetterebbe le voci: per sempre, a ogni giro. Si
     * confronta il file SENZA quelle voci. */
    if (strcmp(percorso, "exwin/lib/applicazioni.cfg") == 0 &&
        menu_e_quello(impronta_server)) return UGUALE;
    /* (0.056) a server that still has the old list: not brought back where
     * the tree already is (it would only be merged and renamed again) */
    if (strcmp(percorso, "exwin/lib/applicazioni.txt") == 0 && esiste(EX_APPMENU_CFG, NULL))
        return UGUALE;

    if (mia == NULL) {
        unisci(assoluto, sizeof(assoluto), "/", percorso);
        return esiste(assoluto, NULL) ? SCONOSCIUTO : MAI_INSTALLATO;
    }
    if (mia[0] == '-' && mia[1] == '\0') return DA_VERIFICARE;
    if (strcasecmp(mia, impronta_server) != 0) return CAMBIATO;

    /* ! AN ESSENTIAL FILE IS CHECKED ON THE DISK, as the libraries are: a wrong
     * ext4.mod leaves the disk read-only, and a register written by an older
     * netupdate may be lying (file_del_pacchetto). They are few and small. The
     * boot files stay out: stage2.bin carries the video mode, so it never
     * matches the server (porta_modo_video). */
    if (g_riga_essenziale && !e_avvio(percorso)) {
        char esa[72];

        unisci(assoluto, sizeof(assoluto), "/", percorso);
        if (impronta_locale(assoluto, esa) != 0 ||
            strcasecmp(esa, impronta_server) != 0) return CAMBIATO;
    }
    return UGUALE;
}

/* (0.050) A file the register does not know, or knows without a hash, that on
 * the disk is ALREADY the server's one - same bytes, same sha256 - is not
 * fetched again. ! THE JUMP TO app.txt NEEDS IT: netupdate 0.049 rewrites the
 * register from the trimmed catalogue (avvio, sistema), the blocks of vlc,
 * php, qt5... go, and the first -check of 0.050 would have downloaded every
 * one of their files again, 700 MB on the .253. The answer is remembered
 * (g_buoni), so the update loop does not read the file a second time. */
typedef struct Buono { struct Buono *dopo; char percorso[1]; } Buono;
static Buono *g_buoni[1024];

static unsigned int buono_h(const char *s)
{
    unsigned int h = 5381;

    while (*s) h = h * 33 + (unsigned char)*s++;
    return h & 1023;
}

static int leggi_tutto(const char *nome, unsigned char *buf, int max);
static int firma_video(const unsigned char *b, int n);
static int firma_logo(const unsigned char *b, int n);

/* ! stage2.bin ON THE DISK NEVER HASHES LIKE THE LIST, AND IT IS STILL THE
 * SERVER'S ONE: bootinstall writes the sectors of rdboot.lz4 in its RDMAPPA
 * table (bootloader/stage2/loader.asm, kernel/boot/bootinst.c), and svga.drv
 * the video mode after 'SVGAMODE' (porta_modo_video). Taken as different,
 * every -check rewrote it, the boot sector with it, and said "riavvia" (the
 * .253, 21 November 2026). The file is the server's if, with the table empty
 * as published, one value of the mode byte gives the server's hash. */
#define RDMAPPA_BYTE (8 + 4 + 2 + 64 * 6)    /* firma, byte, voci, RD_MAX_EXT */

static int stage2_come_server(const char *assoluto, const char *impronta_server)
{
    static unsigned char buf[16384];
    char esa[72];
    int  n = leggi_tutto(assoluto, buf, sizeof(buf)), pos, v, k;

    if (n <= 0 || n >= (int)sizeof(buf)) return 0;
    for (k = 0; k + 8 <= n; k += 512)
        if (memcmp(buf + k, "RDMAPPA", 8) == 0) {
            memset(buf + k + 8, 0, (size_t)((n - k < RDMAPPA_BYTE ? n - k : RDMAPPA_BYTE) - 8));
            break;
        }
    sha256_esa(buf, (size_t)n, esa);
    if (strcasecmp(esa, impronta_server) == 0) return 1;
    if ((pos = firma_video(buf, n)) < 0) return 0;
    {
        /* (0.058) svga.drv 0.007 writes the logo's byte too: 1 or 0 */
        int lg = firma_logo(buf, n), l;

        for (l = 0; l < (lg >= 0 ? 2 : 1); l++) {
            if (lg >= 0) buf[lg] = (unsigned char)(1 - l);
            for (v = 0; v < 256; v++) {
                buf[pos] = (unsigned char)v;
                sha256_esa(buf, (size_t)n, esa);
                if (strcasecmp(esa, impronta_server) == 0) return 1;
            }
        }
    }
    return 0;
}

static int disco_giusto(const char *percorso, long byte, const char *impronta_server)
{
    char         assoluto[PERC_MAX], esa[72];
    long         dim = 0;
    unsigned int h = buono_h(percorso);
    Buono       *b;
    size_t       l;

    for (b = g_buoni[h]; b != NULL; b = b->dopo)
        if (strcmp(b->percorso, percorso) == 0) return 1;
    unisci(assoluto, sizeof(assoluto), "/", percorso);
    if (!esiste(assoluto, &dim) || dim != byte) return 0;
    if (impronta_locale(assoluto, esa) != 0 || strcasecmp(esa, impronta_server) != 0) {
        if (strcmp(percorso, "boot/stage2.bin") != 0 ||
            !stage2_come_server(assoluto, impronta_server)) return 0;
    }
    l = strlen(percorso);
    b = (Buono *)malloc(sizeof(Buono) + l);
    if (b != NULL) {
        memcpy(b->percorso, percorso, l + 1);
        b->dopo = g_buoni[h];
        g_buoni[h] = b;
    }
    return 1;
}

/* Per -install: il file va scaricato? Un file che il registro non conosce ma
 * che sul disco e' GIA' quello giusto - stessi byte, stessa impronta - non si
 * riscarica: e' quel che resta di un'installazione caduta a meta', e per un
 * pacchetto da trecento megabyte rifarlo tutto per l'ultimo file mancato
 * vorrebbe dire non finire mai. */
static int da_prendere(const char *percorso, long byte, const char *impronta_server)
{
    char assoluto[PERC_MAX], esa[65];
    long dim = 0;
    int  v = verdetto(percorso, impronta_server);

    if (v == UGUALE) return 0;
    if (v != SCONOSCIUTO) return 1;
    unisci(assoluto, sizeof(assoluto), "/", percorso);
    if (!esiste(assoluto, &dim) || dim != byte) return 1;
    if (impronta_locale(assoluto, esa) != 0) return 1;
    return strncasecmp(esa, impronta_server, 64) != 0;
}

static int chiedi_si(const char *domanda, int pred)
{
    char riga[RIGA_MAX];

    printf("\n  %s [si/no, Invio = %s]: ", domanda, pred ? "si" : "no");
    fflush(stdout);
    if (!leggi_riga(riga, sizeof(riga)) || riga[0] == '\0') return pred;
    return (riga[0] == 's' || riga[0] == 'S');
}

/* -----------------------------------------------------------------------------
 * sostituisci — il nuovo prende il posto del vecchio, e il vecchio non muore
 *
 * ! IL VECCHIO SI RINOMINA, NON SI CANCELLA, e la ragione e' nel caricatore:
 * i programmi si paginano SU RICHIESTA dal loro file, che resta aperto
 * (kernel/loader/elf.c). Cancellare /bin/sh mentre la shell gira vuol dire
 * togliere le pagine che quella shell non ha ancora letto. Il «.old» resta li'
 * fino al riavvio, e lo toglie il -check successivo.
 *
 * ! E RENAME NON SPOSTA I DATI (dalla 0.161, vedi lib/libc.c): e' il motivo per
 * cui la mappa dei settori verificata un attimo prima vale ancora dopo lo
 * scambio. Con una rename che copiasse, la verifica non varrebbe piu' niente.
 * --------------------------------------------------------------------------- */
/* ! IN /exwin/app I PROGRAMMI SI RICONOSCONO GUARDANDOCI DENTRO (9 ottobre
 * 2026). Li' un'applicazione e' una directory con tutto il suo - Exilla ha
 * accanto a `firefox` i suoi .ini, le icone e due archivi da cinquanta
 * megabyte - e «tutto 0755» sarebbe la regola di /bin applicata a file che
 * programmi non sono. Quattro byte dicono se e' un ELF. */
static int e_programma_app(const char *dest)
{
    unsigned char m[4];
    int fd, n;

    if (strncmp(dest, "/exwin/app/", 11) != 0) return 0;
    fd = open(dest, O_RDONLY);
    if (fd < 0) return 0;
    n = (int)read(fd, m, 4);
    close(fd);
    return n == 4 && m[0] == 0x7F && m[1] == 'E' && m[2] == 'L' && m[3] == 'F';
}

/* set by sostituisci when it has just put a new start menu in place: the
 * user's entries come back from its .old (menu_ricupera) */
static int g_menu_sostituito;

static int sostituisci(const char *dest, const char *temp)
{
    char vecchio[PERC_MAX];
    int  c_era;

    snprintf(vecchio, sizeof(vecchio), "%s.old", dest);
    remove(vecchio);                       /* un .old di un giro precedente */
    c_era = (rename(dest, vecchio) == 0);  /* se dest non c'era, non importa */

    if (rename(temp, dest) != 0) {
        printf("  ! %s: non riesco a rinominare (%s)\n", dest, strerror(errno));
        if (c_era) rename(vecchio, dest);  /* rimettiamo com'era */
        return -1;
    }
    if (c_era && strcmp(dest, EX_APPMENU_CFG) == 0) g_menu_sostituito = 1;

    /* ! IL BIT DI ESECUZIONE SI METTE QUI, ED E' L'UNICO POSTO GIUSTO. Tutti i
     * file che arrivano dalla rete passano da questa riga — quelli presi uno
     * per uno e quelli tirati fuori da un archivio — e qui il percorso e'
     * quello DEFINITIVO. Metterlo dove il file si scrive vorrebbe dire
     * metterlo sul .new, e ci sono due posti che lo scrivono.
     *
     * Vedi e_programma() per quali file, e perche' la regola e' quella di
     * install e non una nuova. */
    if (e_programma(dest[0] == '/' ? dest + 1 : dest) || e_programma_app(dest))
        chmod(dest, 0755);   /* su FAT rende ENOSYS: pazienza, come in install */

    return 0;
}

/* =============================================================================
 * La fase dell'avvio, che e' l'unica che puo' lasciare a piedi una macchina
 *
 * ! L'ORDINE E' OBBLIGATORIO, e non e' prudenza: e' il patto LILO. Su ext2 il
 * kernel non e' contiguo e il settore di avvio ne contiene la MAPPA DEI
 * SETTORI. Quindi: prima si verifica che i file nuovi siano mappabili — mentre
 * i vecchi sono ancora al loro posto e la macchina parte ancora — poi si
 * scambiano i nomi, e SOLO ALLA FINE si riscrive il settore di avvio.
 * ============================================================================= */
/* Legge un file piccolo per intero. Rende i byte letti, -1 se non si apre. */
static int leggi_tutto(const char *nome, unsigned char *buf, int max)
{
    int fd = open(nome, O_RDONLY), n, tot = 0;

    if (fd < 0) return -1;
    while (tot < max && (n = (int)read(fd, buf + tot, (unsigned int)(max - tot))) > 0) tot += n;
    close(fd);
    return tot;
}

/* =============================================================================
 * THE SIGNED ROOT (0.053, debug/bug_NETUPD001)
 *
 * versione.txt holds the sha256 of everything else, so whoever answers for it
 * decides what gets installed and what runs as root. It travels in plain HTTP:
 * anyone on the path, or a forged DNS answer, could hand out a fake one. Now
 * its LAST line is "firma = <128 hex>", ed25519 of every byte before that
 * line (tools/netinst/firma.py, RFC 8032).
 *
 *   key      compiled in (chiave_netupdate.h), or /boot/netupdate.pub (32
 *            raw bytes) for whoever publishes their own repository: it wins,
 *            but only if root owns it and nobody else can write it
 *   serie    never lower than the one already installed (/boot/netupdate.serie)
 *            unless -indietro: no replay of an old, signed, buggy tree
 *   scade    past that date the tree is refused: a machine held on an old
 *            tree by someone who keeps answering with it finds out
 *   -insicuro  an unsigned tree, said out loud, only without
 *            /boot/netupdate.pub: the bridge from the last unsigned repository
 * ============================================================================= */
#define PUB_FILE   "/boot/netupdate.pub"
#define SERIE_FILE "/boot/netupdate.serie"

static int  g_indietro;      /* defined with the -check code below */
static int  g_insicuro = 0;
static long long g_serie = 0;  /* serie of the verified versione.txt, 0 = none;
                                * long long: at 32 bit a long stops at 2^31 */

static int esa_cifra(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static long long serie_vista(void)
{
    char b[32];
    int  n = leggi_tutto(SERIE_FILE, (unsigned char *)b, (int)sizeof(b) - 1);

    if (n <= 0) return 0;
    b[n] = 0;
    return atoll(b);
}

/* After an update that went through: the serie that is installed now. */
static void serie_segna(void)
{
    char b[32];
    int  fd, n;

    if (g_serie <= 0 || (g_serie <= serie_vista() && !g_indietro)) return;
    n  = snprintf(b, sizeof(b), "%lld\n", g_serie);
    fd = open(SERIE_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    if (write(fd, b, (unsigned int)n) == n) fsync(fd);
    close(fd);
}

/* The key versione.txt has to be signed with; NULL (and said why) if the
 * local one is there but cannot be trusted. */
static const unsigned char *chiave_radice(int *locale)
{
    static unsigned char pub[33];
    struct stat st;

    *locale = 0;
    if (stat(PUB_FILE, &st) != 0) return CHIAVE_UFFICIALE;
    *locale = 1;
    if (st.st_uid != 0 || (st.st_mode & 022)) {
        if (!g_zitto)
            printf("  ! %s non e' di root, o altri ci possono scrivere:\n"
                   "    non me ne fido (chown root, chmod 644).\n", PUB_FILE);
        return NULL;
    }
    if (leggi_tutto(PUB_FILE, pub, (int)sizeof(pub)) != 32) {
        if (!g_zitto)
            printf("  ! %s non e' una chiave ed25519 (32 byte).\n", PUB_FILE);
        return NULL;
    }
    return pub;
}

/* 0 if the versione.txt saved in `ver` is signed and current. Before any
 * hash in it is used and before anything else is downloaded. */
static int radice_firmata(const char *ver)
{
    static unsigned char b[16384];
    unsigned char        sig[64];
    const unsigned char *pub;
    int   n, i, j, inizio = -1, locale;
    long long serie, scade, vista;
    char  v[32];

    n = leggi_tutto(ver, b, (int)sizeof(b) - 1);
    if (n <= 0) return -1;
    b[n] = 0;

    /* the line that starts with the key "firma" */
    for (i = 0; i < n; i++) {
        if ((i == 0 || b[i - 1] == '\n') && strncmp((char *)b + i, "firma", 5) == 0) {
            j = i + 5;
            while (b[j] == ' ' || b[j] == '\t') j++;
            if (b[j] == '=') { inizio = i; break; }
        }
    }
    pub = chiave_radice(&locale);
    if (inizio < 0) {
        if (g_insicuro && !locale) {
            if (!g_zitto)
                printf("  ! versione.txt NON E' FIRMATO e -insicuro dice di andare\n"
                       "    avanti lo stesso: chi sta sulla rete decide cosa installo.\n");
            return 0;
        }
        if (!g_zitto) {
            printf("  ! versione.txt non e' firmato: non tocco niente.\n");
            printf("    Chi sta fra te e il server potrebbe dirmi cosa installare ed\n");
            printf("    eseguire come root. Un repository fatto con un mknetinst\n");
            printf("    vecchio va rifatto (tools/netinst/firma.py); solo per\n");
            printf("    quest'ultima volta: netupdate -check -insicuro.\n");
        }
        return -1;
    }
    if (pub == NULL) return -1;

    /* "firma = " then 128 hex digits, then only the end of the file */
    j = inizio + 5;
    while (b[j] == ' ' || b[j] == '\t') j++;
    j++;
    while (b[j] == ' ' || b[j] == '\t') j++;
    for (i = 0; i < 64; i++) {
        int a = esa_cifra(b[j + 2 * i]), z = a < 0 ? -1 : esa_cifra(b[j + 2 * i + 1]);

        if (a < 0 || z < 0) { inizio = -2; break; }
        sig[i] = (unsigned char)(a * 16 + z);
    }
    if (inizio >= 0)
        for (j += 128; j < n; j++)
            if (b[j] != '\r' && b[j] != '\n' && b[j] != ' ') { inizio = -2; break; }

    if (inizio < 0 || ed25519_verifica(sig, b, (unsigned int)inizio, pub) != 0) {
        if (!g_zitto) {
            printf("  ! versione.txt non porta la firma della chiave di questo\n");
            printf("    sistema%s: non tocco niente.\n",
                   locale ? " (" PUB_FILE ")" : "");
            printf("    O e' stato cambiato per strada, o il server e' di qualcun\n");
            printf("    altro. Se il repository e' tuo, metti la sua chiave in\n");
            printf("    %s (tools/netinst/firma.py pub).\n", PUB_FILE);
        }
        return -1;
    }

    if (chiave_da_file(ver, "serie", v, sizeof(v)) != 0 || (serie = atoll(v)) <= 0 ||
        chiave_da_file(ver, "scade", v, sizeof(v)) != 0 || (scade = atoll(v)) <= 0) {
        if (!g_zitto) printf("  ! versione.txt firmato ma senza serie o scadenza: mi fermo.\n");
        return -1;
    }
    vista = serie_vista();
    if (serie < vista && !g_indietro) {
        if (!g_zitto) {
            printf("  ! il server propone un albero firmato PIU' VECCHIO di quello\n");
            printf("    gia' installato (serie %lld, qui %lld): rifiuto. Puo' essere\n", serie, vista);
            printf("    qualcuno che ripropone un aggiornamento vecchio con difetti\n");
            printf("    noti. Se vuoi davvero tornare indietro: -indietro.\n");
        }
        return -1;
    }
    if ((long long)time(NULL) > scade) {
        if (!g_zitto) {
            printf("  ! l'albero del server e' scaduto (firmato per durare fino a\n");
            printf("    %lld, adesso e' %lld): rifiuto. O il server non e' stato\n", scade, (long long)time(NULL));
            printf("    ripubblicato, o qualcuno ti tiene fermo su un albero vecchio.\n");
            printf("    Se l'orologio di questa macchina e' sbagliato: date.\n");
        }
        return -1;
    }
    g_serie = serie;
    return 0;
}

static int firma_video(const unsigned char *b, int n)
{
    int k;

    for (k = 0; k + 9 <= n; k++)
        if (memcmp(b + k, "SVGAMODE", 8) == 0) return k + 8;
    return -1;
}

/* ! THE RESOLUTION FROM THE CARD'S LIST IS TWO WORDS MORE (3 December 2026):
 * mode 4 means "the width and height in svgacust", 13 bytes after the mode
 * byte (svga.drv OFF_CUST 21 - OFF_MODO 8), followed by 'RAMDISCO' after
 * nmodi. Only the mode byte went over: the .253, set to 1280x1024, got
 * "mode 4, 0x0" from the update, booted in text, and nv50.drv's
 * video_cambia from text mode froze it. 1 = the place is there. */
#define CUST_DOPO_MODO 13
static int ha_cust(const unsigned char *b, int n, int pm)
{
    return pm + CUST_DOPO_MODO + 4 + 2 + 8 <= n &&
           memcmp(b + pm + CUST_DOPO_MODO + 6, "RAMDISCO", 8) == 0;
}

/* The boot logo's byte (Stage 2 of kernel 0.378, voce 150) */
static int firma_logo(const unsigned char *b, int n)
{
    int k;

    for (k = 0; k + 9 <= n; k++)
        if (memcmp(b + k, "LOGOMODE", 8) == 0) return k + 8;
    return -1;
}

/* ! LA RISOLUZIONE SCELTA STA DENTRO stage2.bin, E UNO STAGE 2 NUOVO NON LA SA
 * (9 ottobre 2026). `svga.drv` scrive il modo in un byte del file, dopo la
 * firma 'SVGAMODE': sostituendo il file con quello del server quel byte
 * tornava al valore di chi l'ha costruito, e una macchina messa a 1024x768
 * ripartiva a 800x600 dopo l'aggiornamento. Il byte si porta dal vecchio al
 * nuovo PRIMA della verifica: la lunghezza non cambia, il contenuto si'. */
static void porta_modo_video(void)
{
    static unsigned char vecchio[16384], nuovo[16384];
    int nv = leggi_tutto("/boot/stage2.bin", vecchio, sizeof(vecchio));
    int nn = leggi_tutto("/boot/stage2.new", nuovo, sizeof(nuovo));
    int pv, pn, fd, fatti = 0, cust = 0;

    if (nv <= 0 || nn <= 0) return;
    pv = firma_video(vecchio, nv);
    pn = firma_video(nuovo, nn);
    if (pv < 0 || pn < 0) return;
    if (ha_cust(vecchio, nv, pv) && ha_cust(nuovo, nn, pn) &&
        memcmp(vecchio + pv + CUST_DOPO_MODO, nuovo + pn + CUST_DOPO_MODO, 4) != 0) {
        memcpy(nuovo + pn + CUST_DOPO_MODO, vecchio + pv + CUST_DOPO_MODO, 4);
        cust = 1;
    }
    {
        /* ! (0.058) "svga.drv testo" also turned the logo off: it stays off.
         * An older Stage 2 has no such byte, and the new one keeps its 1:
         * the update brings the logo (the user: "con il prossimo netupdate
         * mi aspetto che il sistema di 253 parta con l'interfaccia grafica") */
        int lv = firma_logo(vecchio, nv), ln = firma_logo(nuovo, nn);

        if (lv >= 0 && ln >= 0 && vecchio[lv] != nuovo[ln]) nuovo[ln] = vecchio[lv];
        else if (vecchio[pv] == nuovo[pn] && !cust) return;
    }

    nuovo[pn] = vecchio[pv];
    fd = open("/boot/stage2.new", O_WRONLY);
    if (fd < 0) return;
    while (fatti < nn) {
        int w = (int)write(fd, nuovo + fatti, (unsigned int)(nn - fatti));

        if (w <= 0) break;
        fatti += w;
    }
    close(fd);
    if (fatti == nn) printf("  = la risoluzione scelta passa allo Stage 2 nuovo\n");
}

/* ! A FRAGMENTED kernel.new STOPS THE WHOLE UPDATE, AND THE LAPTOP HIT IT ON 1
 * NOVEMBER 2026: over 12 pieces after 1400 files had been rewritten, so the map
 * stayed old while rdboot.lz4 moved. The file is written again in one write,
 * and each earlier copy stays on the disk as kernel.pN meanwhile: it fills the
 * small gaps, so the next copy can only land in a larger one.
 *
 * ! SIX COPIES WERE NOT ENOUGH ON THE TEST PC (30 November 2026, kernel
 * 0.374): ext4.mod up to 0.010 fills every hole of the file's group before
 * going elsewhere, and six kernels did not fill them. The way out the help
 * gave (-avvio, reboot) started the old kernel with the modules of the new
 * one: ext4.mod refused, disks read-only. Now the copies go on while the
 * volume has room for them (four kernels kept free): no fixed number. */
static int ricopie_c_e_posto(void)
{
    struct statvfs v;
    struct stat    st;

    if (statvfs("/boot", &v) != 0 || stat("/boot/kernel.new", &st) != 0) return 0;
    return (unsigned long long)v.f_bavail * v.f_frsize >
           4ull * (unsigned long long)st.st_size;
}

static void ricopie_via(int n)
{
    char nome[32];
    int  i;

    for (i = 0; i < n; i++) {
        snprintf(nome, sizeof(nome), "/boot/kernel.p%d", i);
        remove(nome);
    }
}

static int ricopia_kernel(int giro)
{
    static unsigned char *buf;
    static int            byte;
    char tieni[32];
    int  fd, n;

    if (buf == NULL) {
        struct stat st;

        if (stat("/boot/kernel.new", &st) != 0) return -1;
        buf = (unsigned char *)malloc((size_t)st.st_size);
        if (buf == NULL) return -1;
        fd = open("/boot/kernel.new", O_RDONLY);
        if (fd < 0) return -1;
        while (byte < (int)st.st_size) {
            n = read(fd, buf + byte, (size_t)st.st_size - (size_t)byte);
            if (n <= 0) break;
            byte += n;
        }
        close(fd);
        if (byte != (int)st.st_size) return -1;
    }
    fd = open("/boot/kernel.cop", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    n = write(fd, buf, (size_t)byte);
    close(fd);
    if (n != byte) { remove("/boot/kernel.cop"); return -1; }
    snprintf(tieni, sizeof(tieni), "/boot/kernel.p%d", giro);
    if (rename("/boot/kernel.new", tieni) != 0) return -1;
    if (rename("/boot/kernel.cop", "/boot/kernel.new") != 0) {
        rename(tieni, "/boot/kernel.new");
        return -1;
    }
    return 0;
}

static int fase_avvio(int kernel, int stage2)
{
    BootInstallInfo info;
    int r, giro = 0;

    printf("\nL'avvio\n");
    if (!kernel && !stage2) printf("  = riscrivo la mappa: settore di avvio, kernel, sistema di base\n");

    if (stage2) porta_modo_video();

    r = bootverify("/", stage2 ? "stage2.new" : NULL,
                        kernel ? "kernel.new" : NULL, &info);
    while (r == -29 && kernel && ricopie_c_e_posto()) {
        printf("  = kernel.new e' frammentato: lo riscrivo (%d)\n", giro + 1);
        if (ricopia_kernel(giro) != 0) break;
        giro++;
        r = bootverify("/", stage2 ? "stage2.new" : NULL, "kernel.new", &info);
    }
    ricopie_via(giro);
    if (r != 0) {
        printf("  ! i file nuovi non sono mappabili (errore %d).\n", r);
        printf("    NON ho toccato niente: la macchina parte ancora con\n");
        printf("    quello di prima. I file scaricati restano come .new.\n");
        if (r == -29)
            printf("    -29 vuol dire frammentato: serve un volume meno pieno.\n");
        return -1;
    }
    printf("  = verifica: %u settori in %u intervall%s, si puo' sostituire\n",
           info.k_cnt, info.k_next, info.k_next == 1 ? "o" : "i");

    if (stage2 && sostituisci("/boot/stage2.bin", "/boot/stage2.new") != 0) return -1;
    if (kernel && sostituisci("/boot/kernel.bin", "/boot/kernel.new") != 0) return -1;

    /* ! SYNC BEFORE THE BOOT SECTOR (0.043, voce 75). The ext4.mod running
     * here may be the one loaded at boot, before this update replaced it in
     * /dev, and up to 0.310 of 2 November it wrote block 0 WHOLE at the
     * journal checkpoint: the superblock with, in front of it, the 1024 bytes
     * of the boot sector as they were when the superblock changed. Since
     * 0.307 the commit comes up to 5 seconds later, so the renames above
     * left a copy with the OLD map in the open transaction, and it went back
     * on the disk after bootinstall: the laptop started the old kernel, twice
     * (2 and 4 November, measured with tools/prove/mappa.c). sync() commits
     * and checkpoints now, and a superblock changed after bootinstall is
     * read again from the disk, new map included. An old kernel without
     * SYS_SYNC says ENOSYS and nothing changes. */
    sync();
    r = bootinstall("/", &info);
    if (r != 0) {
        printf("  ! il settore di avvio NON e' stato riscritto (errore %d).\n", r);
        printf("    E QUESTO E' IL CASO BRUTTO: il kernel nuovo e' al suo\n");
        printf("    posto ma la mappa vecchia punta ai settori di quello\n");
        printf("    vecchio. Per tornare indietro, da un altro supporto:\n");
        printf("      rinomina /boot/kernel.bin.old in /boot/kernel.bin\n");
        printf("    oppure rilancia `install <punto>` che la mappa la rifa'.\n");
        return -1;
    }
    printf("  = settore di avvio riscritto: kernel a LBA %u, %u settori\n",
           info.k_lba, info.k_cnt);
    sync();     /* and the map is committed before anyone reboots */
    if (kernel) printf("  = il kernel di prima resta in /boot/kernel.bin.old\n");
    remove(AVVIO_SOSPESO);
    return 0;
}

/* -----------------------------------------------------------------------------
 * manifesto — la configurazione, la rete, e i tre file che dicono cosa c'e'
 *
 * Riempie ver/cat/ele con i percorsi LOCALI dei tre file scaricati, e
 * versione/data con quel che dice il server. Rende 0 se e' andata.
 *
 * ! LE DUE IMPRONTE DENTRO versione.txt SONO IL SUO MESTIERE. Un elenco
 * arrivato a meta' — o servito da un proxy che si e' inventato qualcosa —
 * porterebbe a confrontare impronte con niente: o si riscarica tutto, o non si
 * riscarica niente, e in tutt'e due i casi senza un errore. Se non tornano, ci
 * si ferma qui, prima di guardare un solo file.
 * --------------------------------------------------------------------------- */
/* -----------------------------------------------------------------------------
 * elenchi_aggiungi — gli elenchi dei pacchetti che ne hanno uno loro
 *
 * ! SI CUCIONO IN FONDO A elenco.txt (la copia scaricata, in /tmp), e da li'
 * in poi nessuno deve sapere che erano file diversi: -check, -install e il
 * registro leggono un elenco solo, com'era prima.
 *
 * ! MA SOLO DI CHI C'E', O DI CHI SI STA INSTALLANDO (g_anche). E' tutto il
 * senso di tenerli a parte: una macchina che Exilla non l'ha mai voluta non
 * ne scarica nemmeno l'elenco, e `-check -yesall` non gliela porta.
 *
 * «C'e'» lo dice la `prova` del catalogo, come per il registro - e in piu' il
 * registro stesso: un'installazione caduta a meta' ha i file piccoli e non
 * ancora la prova, e deve poter essere ripresa da -check.
 * --------------------------------------------------------------------------- */
static char g_anche[ID_MAX] = "";

static int catena_vuole(Pacchetto *v, int n, const char *id,
                        char fuori[][ID_MAX], int max);

static int nel_registro(const char *id)
{
    FILE *f = fopen(REG, "r");
    char  riga[RIGA_MAX], cerco[ID_MAX + 4];
    int   trovato = 0;

    if (f == NULL) return 0;
    snprintf(cerco, sizeof(cerco), "[%s]", id);
    while (!trovato && fgets(riga, sizeof(riga), f) != NULL)
        if (strncmp(riga, cerco, strlen(cerco)) == 0) trovato = 1;
    fclose(f);
    return trovato;
}

static int elenchi_aggiungi(const Config *c, const char *cat, const char *ele)
{
    static Pacchetto *v = NULL;
    char   assoluto[PERC_MAX], suo[PERC_MAX];
    int    n, i;

    char (*catena)[ID_MAX] = NULL;
    int    ncatena = 0;

    n = blocchi_leggi(cat, &v);

    /* ! E ANCHE DI CIO' CHE VUOLE CHI SI STA INSTALLANDO (netupdate 0.047,
     * 9 November 2026). Exilla vuole [font-cjk], che ha l'elenco suo come
     * lei: guardando solo g_anche, -install:exilla installava font-cjk SENZA
     * FILE, perche' il suo elenco non arrivava mai. */
    if (g_anche[0] && n > 0) {
        catena = calloc((size_t)n + 1, ID_MAX);
        if (catena != NULL) ncatena = catena_vuole(v, n, g_anche, catena, n + 1);
    }
    /* (0.050) what is installed, and what its installed applications want
     * that is not here: -yesall brings it, -check says it */
    if (g_nuovo && n > 0) {
        static Pacchetto *r = NULL;
        char (*dip)[ID_MAX] = calloc((size_t)n + 1, ID_MAX);
        int  *qui = calloc((size_t)n + 1, sizeof(int));
        int   nr = blocchi_leggi(REG, &r), j, nd;

        if (nr < 0) nr = 0;
        g_nfermi = g_nmancano = 0;
        for (i = 0; qui && i < n; i++) {
            if (v[i].prova[0]) {
                unisci(assoluto, sizeof(assoluto), "/", v[i].prova);
                qui[i] = esiste(assoluto, NULL);
            }
            if (!qui[i]) qui[i] = cerca(r, nr, v[i].id) != NULL;
        }
        for (i = 0; dip && qui && i < n; i++) {
            if (!qui[i]) continue;
            nd = catena_vuole(v, n, v[i].id, dip, n + 1);
            for (j = 0; j < nd; j++) {
                Pacchetto *d = cerca(v, n, dip[j]);

                if (d == NULL || qui[d - v]) continue;
                if (g_yesall) lista_metti(&g_aggiunti, &g_naggiunti, d->id);
                else          lista_metti(&g_mancano, &g_nmancano, d->id);
            }
        }
        /* the same build as the one installed: nothing of it is looked at.
         * ! THE OTHERS GO IN THE REGISTER EVEN WITH NO FILE CHANGED: a build
         * that only moved (or a register from before 0.050, with none) would
         * otherwise stay "aggiornabile" for ever */
        g_daregistrare = 0;
        for (i = 0; qui && i < n; i++) {
            Pacchetto *q = qui[i] ? cerca(r, nr, v[i].id) : NULL;

            /* ! `sempre` IS NEVER SKIPPED: avvio and sistema hold the essential
             * files, checked on the disk (verdetto). Skipped by build, a stale
             * ext4.mod under a lying register stayed and the disk went
             * read-only (prova_modulo_disco, 21 November 2026). */
            if (q && q->build[0] && v[i].build[0] && build_cmp(q->build, v[i].build) >= 0 &&
                !v[i].sempre &&
                strcmp(v[i].id, g_anche) != 0 && !fra(catena, ncatena, v[i].id))
                lista_metti(&g_fermi, &g_nfermi, v[i].id);
            else if (qui[i] && v[i].build[0])
                g_daregistrare++;
        }
        free(dip);
        free(qui);
    }

    for (i = 0; i < n; i++) {
        FILE *in, *out;
        char  riga[RIGA_MAX];
        int   c_e = 0;

        if (v[i].elenco[0] == '\0') continue;
        if (fra(g_fermi, g_nfermi, v[i].id)) continue;
        if (v[i].prova[0]) {
            unisci(assoluto, sizeof(assoluto), "/", v[i].prova);
            c_e = esiste(assoluto, NULL);
        }
        if (!c_e && strcmp(v[i].id, g_anche) != 0 && !fra(catena, ncatena, v[i].id)
            && !nel_registro(v[i].id) && !fra(g_aggiunti, g_naggiunti, v[i].id)) continue;

        snprintf(suo, sizeof(suo), "%s/elenco-%s.txt", TMPDIR, v[i].id);
        if (prendi_verifica_scrivi(c, v[i].elenco,
                                   v[i].elimpronta[0] ? v[i].elimpronta : NULL,
                                   suo) != 0) {
            if (!g_zitto)
                printf("  ! l'elenco di %s (%s) non e' arrivato.\n", v[i].id, v[i].elenco);
            free(catena);
            return -1;
        }
        in  = fopen(suo, "r");
        out = fopen(ele, "a");
        if (in == NULL || out == NULL) {
            if (in)  fclose(in);
            if (out) fclose(out);
            free(catena);
            return -1;
        }
        fputs("\n", out);
        while (fgets(riga, sizeof(riga), in) != NULL) fputs(riga, out);
        fclose(in);
        fclose(out);
    }
    free(catena);
    return 0;
}

static int g_tentativi = 3;

static int manifesto(Config *c, char *ver, char *cat, char *ele,
                     char *versione, char *data)
{
    char h_cat[72], h_ele[72], h_app[72];

    if (!config_leggi(c)) {
        if (!g_zitto) {
            printf("netupdate: non so da dove aggiornare (%s non c'e').\n\n", CNF);
            printf("  Prima:  netupdate -set\n");
        }
        return 1;
    }
    if (strcasecmp(c->tipo, "HTTP") != 0) {
        if (!g_zitto) {
            printf("netupdate: la configurazione dice %s, e oggi so fare solo HTTP.\n\n",
                   c->tipo);
            printf("  FTP non c'e' ancora; HTTPS e FTPS vogliono la TLS, che ha un\n");
            printf("  limite noto. Si cambia con `netupdate -set`.\n");
        }
        return 1;
    }
    if (!boot_si_scrive()) {
        if (!g_zitto) {
            printf("netupdate: non posso scrivere in /boot (%s).\n\n", strerror(errno));
            printf("  Un sistema che gira da CD non si aggiorna: /boot e' il CD.\n");
        }
        return 1;
    }

    mkdir("/tmp", 0755);
    mkdir(TMPDIR, 0755);
    snprintf(ver, PERC_MAX, "%s/versione.txt", TMPDIR);
    snprintf(cat, PERC_MAX, "%s/catalogo.txt", TMPDIR);
    snprintf(ele, PERC_MAX, "%s/elenco.txt",   TMPDIR);

    if (!g_zitto) printf("Guardo http://%s\n\n", c->url);

    if (prendi_verifica_scrivi(c, "versione.txt", NULL, ver) != 0) {
        if (!g_zitto) {
            printf("\n  Non ho potuto leggere versione.txt. Se l'indirizzo e'\n");
            printf("  giusto e la rete c'e', controlla che il server pubblichi la\n");
            printf("  RADICE dell'albero fatto da `make netinst`.\n");
        }
        return 1;
    }
    if (radice_firmata(ver) != 0) return 1;
    if (chiave_da_file(ver, "versione", versione, 16) != 0) {
        if (!g_zitto) {
            printf("  ! versione.txt non dice nessuna versione: non e' un albero\n");
            printf("    pubblicato da `make netinst`.\n");
        }
        return 1;
    }
    if (chiave_da_file(ver, "data", data, 40) != 0)
        copia_str(data, "?", 40);
    if (arch_giusta(ver) != 0) return 1;
    if (c->tentativi > 0) g_tentativi = c->tentativi;

    /* (0.050) the archive by application: app.txt takes the place of the
     * catalogue (same blocks, a few keys more), and the list is only the
     * files of the applications that have to be looked at */
    if (chiave_da_file(ver, "app", h_app, sizeof(h_app)) == 0) {
        FILE *e;

        g_nuovo = 1;
        if (prendi_verifica_scrivi(c, "app.txt", h_app, cat) != 0) return 1;
        e = fopen(ele, "w");
        if (e == NULL) return 1;
        fputs("# percorso<TAB>byte<TAB>sha256<TAB>pacchetto[<TAB>essenziale]\n", e);
        fclose(e);
        if (elenchi_aggiungi(c, cat, ele) != 0) return 1;
        if (!g_zitto) printf("  server: sistema %s del %s\n", versione, data);
        return 0;
    }

    if (chiave_da_file(ver, "catalogo", h_cat, sizeof(h_cat)) != 0 ||
        chiave_da_file(ver, "elenco",   h_ele, sizeof(h_ele)) != 0) {
        if (!g_zitto) {
            printf("  ! versione.txt non porta le impronte di catalogo.txt e\n");
            printf("    elenco.txt: senza, non posso sapere se quel che scarico\n");
            printf("    e' arrivato intero. Mi fermo.\n");
        }
        return 1;
    }
    if (prendi_verifica_scrivi(c, "catalogo.txt", h_cat, cat) != 0) return 1;
    if (prendi_verifica_scrivi(c, "elenco.txt",   h_ele, ele) != 0) return 1;
    if (elenchi_aggiungi(c, cat, ele) != 0) return 1;

    if (!g_zitto) printf("  server: sistema %s del %s\n", versione, data);
    return 0;
}

/* -----------------------------------------------------------------------------
 * scarica_e_metti — un file solo: dalla rete al suo posto
 *
 * Rende  0 = installato, 1 = saltato (troppo grosso), 2 = messo da parte
 * perche' e' dell'avvio, -1 = non riuscito. Lo usano `-check` e `-install`:
 * scaricare, verificare e sostituire e' la stessa cosa in tutt'e due, e
 * scriverla due volte vorrebbe dire due ordini di operazioni che col tempo
 * divergono — cioe' due modi diversi di rompere una macchina.
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * IL FILE NON PASSA PIU' DALLA MEMORIA — scaricare e verificare mentre arriva
 *
 * ! IL TETTO C'ERA ED E' STATO TOCCATO. Qui c'era scritto: «un file piu' grande
 * del buffer non si scarica, e si dice — il sistema ci sta tutto, gli strumenti
 * no». Il 15 settembre 2026 gli strumenti sono arrivati davvero, e il messaggio
 * onesto ha prodotto un pacchetto `build` installato a meta': saltati
 * libcrypto.a, libstdc++.a, cc1 e cc1plus. cc1plus da solo fa 37.550.104 byte
 * contro un tetto di 2.097.152, e senza cc1plus `g++` non compila niente.
 *
 * ! E ALLARGARE IL BUFFER NON ERA LA RISPOSTA. Trentotto megabyte di memoria
 * ferma su un portatile del 2004 e' peggio del difetto, e il file dopo sara'
 * piu' grande di questo. Adesso il corpo non si accumula: exhttp_verso() lo
 * consegna a pezzi, ogni pezzo va sul disco e dentro l'impronta, e il buffer
 * torna a essere quello che era — una finestra, non un contenitore.
 *
 * ! L'IMPRONTA SI COSTRUISCE SUL FLUSSO, e non e' un dettaglio: e' la sola cosa
 * che distingue «l'ho scaricato» da «l'ho scaricato giusto». Verificarla dopo,
 * rileggendo il file, vorrebbe dire leggerne trentasette megabyte una seconda
 * volta; farlo mentre passa non costa niente. Vedi sha256_avvia/dai/fine.
 *
 * ! E IL FILE SI SCRIVE SEMPRE SUL .new, MAI SUL POSTO. Un errore a meta'
 * scaricamento lascia un .new da buttare, non un /bin/sh monco.
 * =========================================================================== */
typedef struct {
    int          fd;
    Sha256       sha;
    long         byte;      /* TOTALE sul disco: parte da quel che c'era gia' */
    int          guaio;
    long         da;        /* da che byte si e' chiesto di riprendere        */
    ExHttpEsito *e;         /* per guardare il codice al primo pezzo          */
    int          tradito;   /* 1 = si e' chiesto un pezzo e arriva tutto      */
} Posa;

/* =============================================================================
 * THE TURNING BAR (@NETUPD-GIRA, 27 September 2026)
 *
 * | / - \ at the start of the line while the bytes arrive: the only way to
 * tell «slow» from «stuck» during a download that says nothing for minutes.
 *
 * ! IT TURNS WHERE THE BYTES ARRIVE, one step every GIRA_OGNI of them, and
 * not by the clock: a bar moved by time would turn with the network dead —
 * lying exactly when someone is looking at it.
 *
 * ! TWO BYTES PER STEP, «\r» and the character, and never a newline: on a
 * serial line or in a telnet session a percentage rewritten at every packet
 * would bury the log. 38 MB are about 2400 steps.
 * ============================================================================= */
#define GIRA_OGNI  16384L
static int  g_gira_passo = 0;
static long g_gira_ultimo = -1;         /* the last GIRA_OGNI block shown */

static void gira(long byte)
{
    static const char ruota[4] = { '|', '/', '-', '\\' };

    if (g_zitto || byte / GIRA_OGNI == g_gira_ultimo) return;
    g_gira_ultimo = byte / GIRA_OGNI;
    printf("\r%c", ruota[g_gira_passo++ & 3]);
}

/* The bar goes away when the download ends, so the next line starts clean. */
static void gira_fine(void)
{
    if (g_gira_ultimo >= 0 && !g_zitto) printf("\r \r");
    g_gira_ultimo = -1;
}

#define POSA_PEZZO (64u * 1024u)
static unsigned char g_posa[POSA_PEZZO];
static unsigned int  g_posa_n = 0;

/* Mette sul disco quel che e' in attesa. 0 se e' andata. */
static int posa_svuota(Posa *q)
{
    unsigned int fatti = 0;

    while (fatti < g_posa_n) {
        int k = (int)write(q->fd, g_posa + fatti, g_posa_n - fatti);

        if (k <= 0) { q->guaio = 1; g_posa_n = 0; return -1; }
        fatti += (unsigned int)k;
    }
    g_posa_n = 0;
    return 0;
}

static int posa_verso(void *dato, const unsigned char *d, unsigned int n)
{
    Posa *q = (Posa *)dato;
    unsigned int fatti = 0;

    /* =========================================================================
     * ! CHI CHIEDE UN PEZZO DEVE GUARDARE SE GLIENE MANDANO UNO. «Range:» e'
     * una PREGHIERA: il server che la esaudisce risponde 206 e manda da li' in
     * poi, quello che non sa farlo la ignora e risponde 200 con il file INTERO.
     * Accodare un file intero in fondo a mezzo file fa un file della lunghezza
     * sbagliata e del contenuto peggiore — e siccome l'impronta non torna, si
     * butterebbe via tutto senza capire perche'.
     *
     * Il codice c'e' gia' quando arriva il primo pezzo (exhttp lo mette appena
     * lette le intestazioni), quindi la domanda si fa qui e costa un confronto.
     * Rendere 0 ferma lo scaricamento: chi ci ha mandati riparte da zero.
     * ========================================================================= */
    if (q->da > 0 && q->e != NULL && q->e->codice != 206) {
        q->tradito = 1;
        return 0;
    }

    /* ! SI SCRIVE A PEZZI DA 64 KB, NON A OGNI PACCHETTO (9 ottobre 2026). La
     * rete consegna un migliaio di byte per volta, e ogni write() e' un giro
     * intero del filesystem - cercare il file, prendere i blocchi, riscrivere
     * l'inode: con la rete diventata veloce, il disco era rimasto l'imbuto.
     * Il pezzo si riversa quando e' pieno e, sempre, prima di chiudere il
     * file (posa_svuota): q->byte conta anche quel che e' ancora qui, ed e'
     * da li' che si riprende uno scaricamento caduto. */
    while (fatti < n) {
        unsigned int k = n - fatti;

        if (k > POSA_PEZZO - g_posa_n) k = POSA_PEZZO - g_posa_n;
        memcpy(g_posa + g_posa_n, d + fatti, k);
        g_posa_n += k;
        fatti += k;
        if (g_posa_n == POSA_PEZZO && posa_svuota(q) != 0) return 0;
    }
    sha256_dai(&q->sha, d, n);
    q->byte += (long)n;
    gira(q->byte);
    return 1;
}

/* ! L'IMPRONTA DI CIO' CHE C'E' GIA' VA RIFATTA, E STA SUL DISCO. Riprendendo
 * un file a meta' si hanno i byte, non il loro SHA-256 a meta' strada: quello
 * era in memoria del programma che e' morto. Si rileggono, e costa una lettura
 * di disco — trenta megabyte a velocita' di disco sono un paio di secondi,
 * contro un quarto d'ora di rete per riscaricarli.
 *
 * Rende 0 se e' andata, -1 se il file non si e' potuto rileggere tutto (e
 * allora l'unica cosa onesta e' ricominciare da capo). */
static int rimastica(const char *temp, long quanti, Sha256 *sha)
{
    static unsigned char pezzo[4096];
    int  fd = open(temp, O_RDONLY);
    long letti = 0;

    if (fd < 0) return -1;

    while (letti < quanti) {
        long resta = quanti - letti;
        int  n = (int)read(fd, pezzo,
                           (unsigned int)(resta > (long)sizeof(pezzo)
                                          ? (long)sizeof(pezzo) : resta));

        if (n <= 0) { close(fd); return -1; }
        sha256_dai(sha, pezzo, (size_t)n);
        letti += n;
    }
    close(fd);
    return 0;
}

/* Quante volte si riprova prima di rinunciare. Tre: la prima e' quella buona,
 * la seconda copre la caduta singola, la terza la caduta sfortunata. Oltre,
 * non e' piu' una linea lenta — e' una linea rotta, e insistere non aiuta. */
#define RIPRESE_MAX 3

/* Scarica `coda` dentro `temp`, verificando byte e impronta mentre arriva.
 * Rende 0 se il file e' sul disco ed e' quello giusto, -1 altrimenti (e in quel
 * caso il .new e' stato tolto: non deve restare in giro roba non verificata). */
static int scarica_su_file(Config *c, const char *coda, const char *temp,
                           long atteso, const char *impronta)
{
    char        url[URL_MAX + CODA_MAX + 64];
    char        esa[65];
    Posa        q;
    ExHttpEsito e;
    int         ok, giro;
    long        gia = 0;

    url_componi(url, sizeof(url), c, coda);

    /* =========================================================================
     * ! UN .new RIMASTO DA UN GIRO CADUTO NON E' SPAZZATURA: SONO I PRIMI BYTE.
     * Fino al 15 settembre 2026 si apriva sempre con O_TRUNC e si ricominciava
     * da zero, e su un file da trentasette megabyte a quaranta kilobyte al
     * secondo questo vuol dire non finire mai: la connessione cade prima della
     * fine piu' spesso di quanto non cada, e ogni caduta buttava via un quarto
     * d'ora di scaricamento. Adesso si riparte da dove si era arrivati.
     *
     * ! PIU' LUNGO DELL'ATTESO VUOL DIRE CHE NON E' LUI. Un .new piu' grande
     * del file che si aspetta e' roba di un'altra versione, o di un altro
     * guasto: si ricomincia, che e' l'unica cosa sensata da fare con un resto
     * che non si sa di chi sia.
     * ========================================================================= */
    if (!esiste(temp, &gia) || gia < 0) gia = 0;
    if (atteso > 0 && gia >= atteso)    gia = 0;

    for (giro = 0; giro < RIPRESE_MAX; giro++) {
        sha256_avvia(&q.sha);
        q.byte    = 0;
        q.guaio   = 0;
        q.da      = 0;
        q.e       = &e;
        q.tradito = 0;

        if (gia > 0 && rimastica(temp, gia, &q.sha) == 0) {
            q.fd = open(temp, O_WRONLY);
            if (q.fd >= 0 && lseek(q.fd, gia, SEEK_SET) == gia) {
                q.byte = gia;
                q.da   = gia;
                printf("    riprendo da %ld byte\n", gia);
                exhttp_da((unsigned long)gia);
            } else {
                /* Non si e' potuto mettere in coda: si ricomincia pulito. */
                if (q.fd >= 0) close(q.fd);
                gia  = 0;
                q.fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                sha256_avvia(&q.sha);
                q.byte = 0;
            }
        } else {
            gia  = 0;
            q.fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            sha256_avvia(&q.sha);
        }

        if (q.fd < 0) {
            printf("  ! %s: non riesco ad aprirlo (%s)\n", temp, strerror(errno));
            return -1;
        }

        g_posa_n = 0;
        exhttp_verso(posa_verso, &q);
        ok = buf_chiedi(url, &e);
        /* ! SI TOGLIE SUBITO, PRIMA DI QUALUNQUE ALTRA COSA. E' un gancio
         * globale: lasciarlo acceso vuol dire che la richiesta dopo —
         * elenco.txt, una versione, qualunque cosa — finisce dentro questo
         * file. (Il punto di ripartenza invece se lo consuma exhttp_prendi:
         * vale per una chiamata sola, vedi exhttp_da.) */
        exhttp_verso(0, 0);
        gira_fine();
        posa_svuota(&q);
        close(q.fd);

        /* Il server ha ignorato il Range e ha mandato tutto: quel che c'era
         * non serve piu', e si rifa' il giro da zero. */
        if (q.tradito) {
            printf("    il server manda tutto da capo: ricomincio\n");
            remove(temp);
            gia = 0;
            continue;
        }

        if (q.guaio) {
            printf("  ! %s: la scrittura si e' fermata (%s). Disco pieno?\n",
                   temp, strerror(errno));
            remove(temp);
            return -1;
        }
        if (!ok) {
            printf("  ! %s\n", e.errore[0] ? e.errore : "non riuscito");
            /* ! IL PEZZO SCARICATO RESTA: e' esattamente cio' da cui si
             * riprende al giro dopo. */
            gia = q.byte;
            continue;
        }
        if (e.codice != 200 && e.codice != 206) {
            printf("  ! %s: il server risponde %d\n", url, e.codice);
            remove(temp);
            return -1;
        }

        /* ! I BYTE SI CONTANO ANCHE QUANDO L'IMPRONTA BASTEREBBE. Un file della
         * lunghezza giusta con l'impronta sbagliata e uno troncato sono due
         * guasti diversi — il primo dice «il repository mente», il secondo «la
         * rete si e' interrotta» — e mandano a guardare in due posti diversi. */
        if (atteso > 0 && q.byte != atteso) {
            if (e.troncata && q.byte < atteso) {
                /* Interrotto: si riprende, e il .new resta li' per questo. */
                printf("    interrotto a %ld byte su %ld\n", q.byte, atteso);
                gia = q.byte;
                continue;
            }
            printf("  ! %s: %ld byte invece di %ld, NON lo installo\n",
                   temp, q.byte, atteso);
            if (e.errore[0]) printf("    %s\n", e.errore);
            remove(temp);
            return -1;
        }

        sha256_fine_esa(&q.sha, esa);
        if (impronta != NULL && strcmp(esa, impronta) != 0) {
            /* ! QUI IL .new SI BUTTA, e la differenza con il caso di sopra e'
             * tutta qui: un file corto e' un file a cui manca la fine, e la
             * fine si puo' andare a prendere; un file della lunghezza giusta
             * con l'impronta sbagliata e' un file SBAGLIATO DENTRO, e
             * riprenderlo vorrebbe dire costruirci sopra. */
            printf("  ! %s: l'impronta non torna, NON lo installo\n", temp);
            remove(temp);
            return -1;
        }
        return 0;
    }

    /* ! SI RINUNCIA PER OGGI, NON PER SEMPRE. Il .new resta sul disco con
     * quello che si e' riusciti a portare a casa: il prossimo `netupdate`
     * riparte da li' invece che da zero, e su una linea che cade e' cosi' che
     * un file grande arriva — a pezzi, in piu' giri. */
    printf("  ! %s: non e' arrivato intero in %d tentativi. Quel che c'e'\n",
           temp, RIPRESE_MAX);
    printf("    resta li': il prossimo giro riprende da %ld byte.\n", gia);
    return -1;
}

/* -----------------------------------------------------------------------------
 * scarica_a_pezzi — un file che sul server e' <nome>.p000, .p001, ...
 *
 * ! TUTTI NELLO STESSO .new, UNO DOPO L'ALTRO, E L'IMPRONTA E' UNA SOLA: quella
 * del file intero, che cresce pezzo dopo pezzo. Il file sul disco e' subito
 * quello vero, non una directory di pezzi da ricucire - che vorrebbe dire lo
 * spazio due volte, su un file da 190 MB.
 *
 * ! SI RIPRENDE DAL PEZZO, NON DAL BYTE. Un .new rimasto da un giro caduto
 * vale fino all'ultimo confine di pezzo: da li' si riscrive. Il pezzo a meta'
 * si rifa' da capo - sono al piu' sedici megabyte, e in cambio non serve
 * chiedere un intervallo al server.
 *
 * ! L'IMPRONTA DI PRIMA SI TIENE DA PARTE A OGNI PEZZO: se il pezzo cade a
 * meta', i suoi byte sono gia' entrati nel conto, e l'unico modo di toglierli
 * e' ripartire dalla copia fatta prima di cominciarlo.
 * --------------------------------------------------------------------------- */
static int scarica_a_pezzi(Config *c, const char *coda, const char *temp,
                           long atteso, const char *impronta, long pezzo)
{
    char        url[URL_MAX + CODA_MAX + 64], nome[CODA_MAX + 16], esa[65];
    Sha256      sha;
    ExHttpEsito e;
    long        gia = 0, fatto;
    int         k, n_pezzi = (int)((atteso + pezzo - 1) / pezzo), fd;

    if (!esiste(temp, &gia) || gia < 0 || gia > atteso) gia = 0;
    fatto = (gia / pezzo) * pezzo;

    sha256_avvia(&sha);
    if (fatto > 0) {
        if (rimastica(temp, fatto, &sha) != 0) { fatto = 0; sha256_avvia(&sha); }
        else printf("    riprendo dal pezzo %ld di %d\n", fatto / pezzo + 1, n_pezzi);
    }
    if (fatto == 0) {
        fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
            printf("  ! %s: non riesco ad aprirlo (%s)\n", temp, strerror(errno));
            return -1;
        }
        close(fd);
    }

    for (k = (int)(fatto / pezzo); k < n_pezzi; k++) {
        long fine = (long)(k + 1) * pezzo;
        int  giro, arrivato = 0;

        if (fine > atteso) fine = atteso;
        snprintf(nome, sizeof(nome), "%s.p%03d", coda, k);
        url_componi(url, sizeof(url), c, nome);

        for (giro = 0; giro < RIPRESE_MAX && !arrivato; giro++) {
            Posa q;
            int  ok;

            q.sha     = sha;            /* la copia: vedi sopra */
            q.byte    = (long)k * pezzo;
            q.guaio   = 0;
            q.da      = 0;
            q.e       = &e;
            q.tradito = 0;
            q.fd      = open(temp, O_WRONLY);
            if (q.fd < 0 || lseek(q.fd, q.byte, SEEK_SET) != q.byte) {
                if (q.fd >= 0) close(q.fd);
                printf("  ! %s: non riesco a scriverci (%s)\n", temp, strerror(errno));
                return -1;
            }

            g_posa_n = 0;
        exhttp_verso(posa_verso, &q);
            ok = buf_chiedi(url, &e);
            exhttp_verso(0, 0);         /* subito: e' un gancio globale */
            gira_fine();
            posa_svuota(&q);
            close(q.fd);

            if (q.guaio) {
                printf("  ! %s: la scrittura si e' fermata (%s). Disco pieno?\n",
                       temp, strerror(errno));
                return -1;              /* il .new resta: si riprende dal pezzo */
            }
            if (!ok) {
                printf("  ! pezzo %d: %s\n", k + 1, e.errore[0] ? e.errore : "non riuscito");
                continue;
            }
            if (e.codice != 200) {
                printf("  ! %s: il server risponde %d\n", url, e.codice);
                return -1;
            }
            if (q.byte != fine) {
                printf("    pezzo %d: %ld byte invece di %ld, lo rifaccio\n",
                       k + 1, q.byte - (long)k * pezzo, fine - (long)k * pezzo);
                continue;
            }
            sha = q.sha;
            arrivato = 1;
        }
        if (!arrivato) {
            printf("  ! il pezzo %d di %d non e' arrivato in %d tentativi. Quel che\n",
                   k + 1, n_pezzi, RIPRESE_MAX);
            printf("    c'e' resta li': il prossimo giro riprende da questo pezzo.\n");
            return -1;
        }
        printf("    pezzo %d di %d (%ld MB su %ld)\n", k + 1, n_pezzi,
               fine / (1024 * 1024), atteso / (1024 * 1024));
    }

    sha256_fine_esa(&sha, esa);
    if (impronta != NULL && strncmp(esa, impronta, 64) != 0) {
        printf("  ! l'impronta del file ricucito non torna, NON lo installo\n");
        remove(temp);
        return -1;
    }
    return 0;
}

/* ".gz" / ".tgz" <-> "_gz" / "_tgz" in the last component of a path, every
 * time it is followed by a '.' or by the end of the name: verso 1 is the
 * name on the server, 0 the one on the disk.
 *
 * ! AND NOT ONLY AT THE END (netupdate 0.036, 28 October 2026, the user's
 * choice). Until 0.035 only a name ENDING in .gz changed, and the
 * signatures and hashes next to an archive - openssl-4.1.0.tar.gz.asc,
 * zstd-1.5.7.tar.gz.sha256, bzip2-1.0.8.tar.gz.sig - stayed .tar.gz on the
 * server, which is what the user saw in the list of update-repo.sh. Now
 * they are openssl-4.1.0.tar_gz.asc too: no ".gz." anywhere on the server.
 * The same rule as nome_server in exagonx/comune.sh and the renaming in
 * tools/mknetinst.sh. */
static void gz_nome(char *p, int verso)
{
    const char *da1 = verso ? ".gz"  : "_gz";
    const char *da2 = verso ? ".tgz" : "_tgz";
    char       *b   = strrchr(p, '/');
    size_t      n, k;

    /* The follower must still be a '.' when a piece is looked at: towards
     * the server from the left (x.gz.gz -> x_gz_gz), back to the disk from
     * the right (x_gz_gz -> x.gz.gz). */
    b = b ? b + 1 : p;
    n = strlen(b);
    for (k = 0; k < n; k++) {
        char  *q = verso ? b + k : b + n - 1 - k;
        size_t l;

        if      (strncmp(q, da2, 4) == 0) l = 4;
        else if (strncmp(q, da1, 3) == 0) l = 3;
        else continue;
        if (q[l] != '\0' && q[l] != '.') continue;
        *q = verso ? '_' : '.';
    }
}

/* The path on the server of a line of elenco.txt (netupdate 0.035, 26 October
 * 2026): "file/" and the same name, except that .gz and .tgz are published
 * as _gz / _tgz by tools/mknetinst.sh - Altervista sends a .gz with
 * Content-Encoding: gzip and Cloudflare hands it over decompressed, so the
 * hash never matched (the sources under exos/src, ncurses-6.6.tar.gz...).
 * The other way round from nome_sul_disco; the file on the disk keeps its
 * real name. */
/* A name goes into the URL percent-encoded (0.063): '#' cut the request
 * short and another file came back, '%' got a 400. Unreserved and '/' stay. */
static void url_codifica(char *s, size_t n)
{
    static const char esa[] = "0123456789ABCDEF";
    char   tmp[1024];
    size_t i, j = 0;

    for (i = 0; s[i] && j + 4 < sizeof(tmp); i++) {
        unsigned char c = (unsigned char)s[i];

        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '.' || c == '_' || c == '~' || c == '/')
            tmp[j++] = (char)c;
        else {
            tmp[j++] = '%'; tmp[j++] = esa[c >> 4]; tmp[j++] = esa[c & 15];
        }
    }
    tmp[j] = '\0';
    snprintf(s, n, "%s", tmp);
}

static void coda_sul_server(char *coda, size_t n, const char *p)
{
    snprintf(coda, n, "file/%s", p);
    gz_nome(coda, 1);
    url_codifica(coda, n);
}

/* Uno o tanti pezzi: lo decide la riga dell'elenco appena letta. */
static int scarica_come_va(Config *c, const char *coda, const char *temp,
                           long atteso, const char *impronta)
{
    if (g_riga_pezzo > 0 && atteso > g_riga_pezzo)
        return scarica_a_pezzi(c, coda, temp, atteso, impronta, g_riga_pezzo);
    return scarica_su_file(c, coda, temp, atteso, impronta);
}

static int scarica_e_metti(Config *c, const char *p, long byte,
                           const char *impronta, int *kernel, int *stage2)
{
    char dest[PERC_MAX], temp[PERC_MAX], coda[CODA_MAX];

    coda_sul_server(coda, sizeof(coda), p);
    unisci(dest, sizeof(dest), "/", p);

    if (e_avvio(p)) {
        /* I due dell'avvio si mettono da parte col nome che bootverify si
         * aspetta, e si sostituiscono per ULTIMI. */
        snprintf(temp, sizeof(temp), "/boot/%s.new",
                 strcmp(p, "boot/kernel.bin") == 0 ? "kernel" : "stage2");
        if (scarica_su_file(c, coda, temp, byte, impronta) != 0) return -1;

        if (strcmp(p, "boot/kernel.bin") == 0) *kernel = 1;
        else                                   *stage2 = 1;
        printf("  = %s scaricato e verificato (per ultimo)\n", p);
        return 2;
    }

    crea_strada(dest);
    snprintf(temp, sizeof(temp), "%s.new", dest);
    if (scarica_come_va(c, coda, temp, byte, impronta) != 0) return -1;
    if (sostituisci(dest, temp) != 0) return -1;
    if (e_rdboot(p)) g_rdboot_nuovo = 1;
    printf("  + %s (%ld byte)\n", p, byte);
    return 0;
}

/* =============================================================================
 * The files that did not arrive (netupdate 0.038, voce 52): they wait here and
 * get another try at the end, instead of a "not done" and the whole -check to
 * run again. A list, because how many fail is not known in advance.
 *
 * ! THE QUESTION DEFAULTS TO YES ONLY THE FIRST TIME: without a keyboard
 * chiedi_si() returns the default, and a yes would go round for ever.
 * -yes has nobody to ask: one round, by itself.
 * ============================================================================= */
typedef struct Ritenta {
    struct Ritenta *dopo;
    char           *percorso;
    char           *impronta;
    long            byte;
    long            pezzo;
} Ritenta;

static Ritenta *g_ritenta = NULL;

/* The file that scarica_e_metti has just failed on, with the line still in
 * g_riga_pezzo. Out of memory it is only not retried. */
static void ritenta_metti(const char *p, long byte, const char *impronta)
{
    Ritenta *r = malloc(sizeof(*r));

    if (r == NULL) return;
    r->percorso = strdup(p);
    r->impronta = strdup(impronta);
    if (r->percorso == NULL || r->impronta == NULL) return;
    r->byte  = byte;
    r->pezzo = g_riga_pezzo;
    r->dopo  = g_ritenta;
    g_ritenta = r;
}

/* Rende quanti ne sono arrivati, da togliere ai falliti del chiamante. */
static long ritenta(Config *c, int chiedi, long *fatti, long *saltati,
                    int *kernel, int *stage2)
{
    long arrivati = 0;
    int  giro = 0;

    while (g_ritenta != NULL) {
        Ritenta *r, **pp;

        printf("\nNon sono arrivati:\n");
        for (r = g_ritenta; r != NULL; r = r->dopo)
            printf("  ! %s\n", r->percorso);
        /* (0.050) `tentativi` rounds by themselves, then whoever is there is
         * asked; -yes has nobody to ask and stops */
        if (giro < g_tentativi) {
            printf("  ritento da solo (%d di %d)\n", giro + 1, g_tentativi);
        } else if (!chiedi || !chiedi_si("Riprovo ancora?", 0)) {
            break;
        }
        giro++;

        pp = &g_ritenta;
        while ((r = *pp) != NULL) {
            int esito;

            g_riga_pezzo = r->pezzo;
            esito = scarica_e_metti(c, r->percorso, r->byte, r->impronta, kernel, stage2);
            if (esito < 0) { pp = &r->dopo; continue; }
            if (esito == 0)      (*fatti)++;
            else if (esito == 1) (*saltati)++;
            arrivati++;
            *pp = r->dopo;
        }
    }
    return arrivati;
}

/* (0.050) the files that did not arrive, for the next -check: one line each,
 * "percorso TAB byte TAB sha256". Written when some are left, removed when a
 * -check ends with none. */
#define ERR_FILE "/boot/netupdate.err"

static void errori_scrivi(void)
{
    Ritenta *r;
    FILE    *f;

    if (g_ritenta == NULL) { remove(ERR_FILE); return; }
    f = fopen(ERR_FILE, "w");
    if (f == NULL) return;
    for (r = g_ritenta; r != NULL; r = r->dopo)
        fprintf(f, "%s\t%ld\t%s\n", r->percorso, r->byte, r->impronta);
    fclose(f);
    printf("\n  Quelli che mancano sono scritti in %s: il prossimo\n"
           "  netupdate -check li riprende.\n", ERR_FILE);
}

static void errori_dici(void)
{
    FILE *f = fopen(ERR_FILE, "r");
    char  riga[RIGA_MAX];
    int   n = 0;

    if (f == NULL) return;
    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *t = strchr(riga, '\t');

        if (t) *t = '\0';
        if (n++ == 0) printf("L'ultima volta non sono arrivati:\n");
        if (n <= 12) printf("  ! %s\n", riga);
    }
    fclose(f);
    if (n > 12) printf("  ... (%d in tutto)\n", n);
    if (n) printf("  Il confronto qui sotto li ripropone.\n\n");
}

/* =============================================================================
 * LA VOCE NEL MENU DI AVVIO — chiave `menu` del catalogo (9 ottobre 2026)
 *
 * ! UN'APPLICAZIONE INSTALLATA CHE NON SI TROVA NEL MENU NON E' INSTALLATA,
 * per chi usa la scrivania. La riga e' scritta nel catalogo cosi' come va in
 * /exwin/lib/applicazioni.txt - «Internet/Exilla | /percorso | /icona» - e qui
 * si aggiunge in fondo se non c'e' gia' una voce con quel percorso.
 *
 * ! SI RIMETTE DOPO OGNI -check, e non e' zelo: applicazioni.txt e' un file
 * del sistema, e quando il sistema ne pubblica uno nuovo -check lo sostituisce
 * - con le voci del sistema e senza quelle dei pacchetti. menu_allinea ripassa
 * il catalogo e rimette quelle di chi e' installato.
 * =========================================================================== */
#define MENU_CFG  EX_APPMENU_CFG
#define MENU_TXT  EX_APPMENU_TXT

/* Il secondo campo di una riga «nome | percorso | icona», ripulito. */
static int menu_percorso(const char *riga, char *out, int max)
{
    const char *a = strchr(riga, '|'), *b;
    int n;

    if (a == NULL) return 0;
    a++;
    while (*a == ' ' || *a == '\t') a++;
    b = a;
    while (*b && *b != '|' && *b != '\n' && *b != '\r') b++;
    while (b > a && (b[-1] == ' ' || b[-1] == '\t')) b--;
    n = (int)(b - a);
    if (n <= 0 || n >= max) return 0;
    memcpy(out, a, (size_t)n);
    out[n] = '\0';
    return 1;
}

static int menu_su_disco(const char *percorso)
{
    return esiste(percorso, NULL);
}

static int menu_salva(const ExAppMenu *m)
{
    char e[300];

    if (ex_appmenu_save(m, MENU_CFG, e, sizeof(e)) == 0) return 0;
    printf("  ! il menu di avvio non si scrive: %s\n", e);
    return -1;
}

/* =============================================================================
 * menu_carica - THE MENU OF THIS MACHINE, AS A TREE (0.056, voce 140)
 *
 * /exwin/lib/applicazioni.cfg (lib/exwin/appmenu.h). ! THE OLD .txt BECOMES
 * THE .cfg here too, the first time netupdate touches the menu: the user's
 * lines kept, the .txt renamed .old. When both are there - a netupdate older
 * than 0.056 brought the new .cfg from the server and kept writing the .txt -
 * the programs of the .txt missing from the .cfg go into it, then the same.
 * 0 when there is no menu at all, or the .cfg does not read: then nothing is
 * written over it, the reason is said.
 * =========================================================================== */
static ExAppMenu *menu_carica(void)
{
    char       e[300];
    ExAppMenu *m = NULL, *v;
    int        c_txt = esiste(MENU_TXT, NULL), salva = 0;

    if (esiste(MENU_CFG, NULL)) {
        m = ex_appmenu_load(MENU_CFG, e, sizeof(e));
        if (m == NULL) {
            printf("  ! %s non si legge (%s): il menu non si tocca\n", MENU_CFG, e);
            return NULL;
        }
        if (c_txt && (v = ex_appmenu_load_txt(MENU_TXT, NULL, 0)) != NULL) {
            int n = ex_appmenu_merge(m, v, menu_su_disco, EX_MERGE_AUTOSTART);

            if (n > 0) printf("  nel menu di avvio, da applicazioni.txt: %d voci\n", n);
            ex_appmenu_free(v);
            salva = 1;
        }
    } else if (c_txt) {
        m = ex_appmenu_load_txt(MENU_TXT, e, sizeof(e));
        if (m == NULL) return NULL;
        printf("  il menu di avvio diventa %s (voce 140; il vecchio in applicazioni.txt.old)\n", MENU_CFG);
        salva = 1;
    }
    if (m != NULL && salva) {
        if (menu_salva(m) != 0) { ex_appmenu_free(m); return NULL; }
        remove(MENU_TXT ".old");
        rename(MENU_TXT, MENU_TXT ".old");
    }
    return m;
}

/* After every -check: the old .txt becomes the .cfg even on a machine with
 * no package in the menu (nothing else would touch it). */
static void menu_converti(void)
{
    if (esiste(MENU_TXT, NULL)) ex_appmenu_free(menu_carica());
}

static void menu_metti(const char *riga)
{
    char       percorso[PERC_MAX];
    ExAppMenu *m;

    if (!menu_percorso(riga, percorso, sizeof(percorso))) return;
    if ((m = menu_carica()) == NULL) return;          /* non c'e' il menu */
    if (ex_appmenu_find(m, percorso) == NULL) {       /* c'e' gia': il suo posto vince */
        if (ex_appmenu_add_line(m, riga) != NULL && menu_salva(m) == 0)
            printf("  nel menu di avvio: %s\n", riga);
    }
    ex_appmenu_free(m);
}

/* =============================================================================
 * menu_ricupera - THE USER'S ENTRIES SURVIVE A NEW MENU (0.046, 7 November 2026)
 *
 * ! UNTIL 0.045 A NEW PUBLISHED MENU TOOK AWAY WHAT THE USER HAD ADDED. -check
 * replaces applicazioni.txt like any system file and menu_allinea puts back
 * the entries of the packages; the ones written with �Applicazioni...� (a
 * program of one's own, another starting program) stayed only in the .old.
 * It mattered the day the system's menu was reordered into groups (voce 80:
 * Applicazioni, Internet, Strumenti, Multimedia, Giochi), which is exactly
 * when every machine gets the new file.
 *
 * ! THE SYSTEM'S ENTRIES TAKE THEIR NEW PLACE, THE OTHERS STAY. An entry is
 * known by the PROGRAM it starts, not by its name: an old line whose program
 * is in the new menu gives way (that is how �File manager� moves into
 * �Applicazioni/�); a line whose program is not there comes back at the end,
 * if that program is still on the disk - one that is gone would be a dead
 * entry. @avvio (what starts with the desktop) is the user's choice: it
 * comes back when the new menu does not name one.
 * ========================================================================== */
static void menu_ricupera(void)
{
    char       e[300];
    ExAppMenu *m, *v;
    int        n;

    if (!g_menu_sostituito) return;
    g_menu_sostituito = 0;
    v = ex_appmenu_load(MENU_CFG ".old", e, sizeof(e));
    if (v == NULL) {
        printf("  ! il menu di prima (%s.old) non si legge: %s\n", MENU_CFG, e);
        return;
    }
    if ((m = menu_carica()) == NULL) { ex_appmenu_free(v); return; }
    /* (0.056) also what the user chose for the programs that are in both:
     * hidden or not, and what starts by itself */
    n = ex_appmenu_merge(m, v, menu_su_disco, EX_MERGE_AUTOSTART | EX_MERGE_HIDDEN);
    if (menu_salva(m) == 0 && n > 0) printf("  nel menu di avvio, come prima: %d voci\n", n);
    ex_appmenu_free(m);
    ex_appmenu_free(v);
}

/* =============================================================================
 * tipi_scegli / tipi_togli - WHICH PROGRAM OPENS AN ADDRESS (0.055, 30 Nov 2026)
 *
 * The user: when Exilla is installed it opens the web addresses - Exbird's
 * Google login (OAuth2 in the system browser) and the links of a letter;
 * EXBrowser cannot carry Google's login to the end. A package says which
 * types with "tipi = http: https:" in the catalog; its program is the one of
 * its menu entry. Written in /boot/tipi.cfg, the file of Impostazioni >
 * Applicazioni, ONLY FOR A TYPE THE USER HAS NOT CHOSEN, and only by
 * -install: -check does not, so going back to EXBrowser in Impostazioni lasts.
 * -remove takes away the lines that name the program removed - a type that
 * opens a program that is gone opens nothing.
 * ========================================================================== */
#define TIPI_CFG "/boot/tipi.cfg"

/* The type of a line "type | program" (0 for comments), and its program. */
static int tipi_riga(const char *riga, char *tipo, int mt, char *prog, int mp)
{
    const char *b = strchr(riga, '|');
    int         n;

    while (*riga == ' ' || *riga == '\t') riga++;
    if (*riga == '#' || b == NULL) return 0;
    n = (int)(b - riga);
    while (n > 0 && (riga[n - 1] == ' ' || riga[n - 1] == '\t')) n--;
    if (n <= 0 || n >= mt) return 0;
    memcpy(tipo, riga, (size_t)n); tipo[n] = '\0';
    b++;
    while (*b == ' ' || *b == '\t') b++;
    copia_str(prog, b, mp);
    n = (int)strlen(prog);
    while (n > 0 && (prog[n - 1] == '\n' || prog[n - 1] == '\r' || prog[n - 1] == ' ')) prog[--n] = '\0';
    return 1;
}

static char *tipi_leggi_cfg(void)
{
    char *buf = NULL;
    long  dim = 0;
    int   fd, k, n = 0;

    if (!esiste(TIPI_CFG, &dim) || dim < 0) dim = 0;
    buf = (char *)malloc((size_t)dim + 1);
    if (buf == NULL) return NULL;
    fd = open(TIPI_CFG, O_RDONLY);
    if (fd >= 0) {
        while (n < dim && (k = (int)read(fd, buf + n, (unsigned int)(dim - n))) > 0) n += k;
        close(fd);
    }
    buf[n] = '\0';
    return buf;
}

static int tipi_scrivi_cfg(const char *testo)
{
    int fd = open(TIPI_CFG, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int n = (int)strlen(testo), ok;

    if (fd < 0) return -1;
    ok = write(fd, testo, (unsigned int)n) == n;
    close(fd);
    return ok ? 0 : -1;
}

static void tipi_scegli(const Pacchetto *p)
{
    char        prog[PERC_MAX], tipo[64], t[64], suo[PERC_MAX];
    const char *q = p->tipi;
    char       *buf, *nuovo;
    size_t      cap;

    if (!p->tipi[0] || p->n_menu == 0
        || !menu_percorso(p->menu[p->n_menu - 1], prog, sizeof(prog)) || !esiste(prog, NULL)) return;
    if ((buf = tipi_leggi_cfg()) == NULL) return;
    cap = strlen(buf) + strlen(p->tipi) * (strlen(prog) + 8) + 256;
    if ((nuovo = (char *)malloc(cap)) == NULL) { free(buf); return; }
    if (buf[0]) snprintf(nuovo, cap, "%s%s", buf, buf[strlen(buf) - 1] == '\n' ? "" : "\n");
    else snprintf(nuovo, cap, "# /boot/tipi.cfg - the programs chosen in Impostazioni > Applicazioni.\n"
                              "# Rewritten by it; read before /exwin/lib/tipi.txt. \"type | program\".\n");
    while (*q) {
        const char *r;
        int         n = 0, scelto = 0;

        while (*q == ' ' || *q == '\t') q++;
        while (q[n] && q[n] != ' ' && q[n] != '\t') n++;
        if (n == 0) break;
        if (n >= (int)sizeof(tipo)) { q += n; continue; }
        memcpy(tipo, q, (size_t)n); tipo[n] = '\0';
        q += n;
        for (r = nuovo; *r; r = strchr(r, '\n') ? strchr(r, '\n') + 1 : r + strlen(r))
            if (tipi_riga(r, t, sizeof(t), suo, sizeof(suo)) && strcmp(t, tipo) == 0) scelto = 1;
        if (scelto) {
            printf("  gli indirizzi %s restano a chi li apriva (Impostazioni > Applicazioni)\n", tipo);
            continue;
        }
        snprintf(nuovo + strlen(nuovo), cap - strlen(nuovo), "%s | %s\n", tipo, prog);
        printf("  gli indirizzi %s si aprono con %s (si cambia in Impostazioni > Applicazioni)\n", tipo, prog);
    }
    if (strcmp(nuovo, buf) != 0 && tipi_scrivi_cfg(nuovo) != 0)
        printf("  ! %s non si scrive\n", TIPI_CFG);
    free(nuovo);
    free(buf);
}

static void tipi_togli(const char *menu)
{
    char  prog[PERC_MAX], t[64], suo[PERC_MAX];
    char *buf, *w, *r;
    int   tolte = 0;

    if (!menu_percorso(menu, prog, sizeof(prog)) || (buf = tipi_leggi_cfg()) == NULL) return;
    for (r = w = buf; *r; ) {
        char *fine = strchr(r, '\n');
        int   lunga = fine ? (int)(fine - r) + 1 : (int)strlen(r);

        if (tipi_riga(r, t, sizeof(t), suo, sizeof(suo)) && strcmp(suo, prog) == 0) {
            printf("  gli indirizzi %s tornano al programma del sistema\n", t);
            tolte++;
        } else {
            memmove(w, r, (size_t)lunga);
            w += lunga;
        }
        r += lunga;
    }
    *w = '\0';
    if (tolte && tipi_scrivi_cfg(buf) != 0) printf("  ! %s non si scrive\n", TIPI_CFG);
    free(buf);
}

static void menu_togli(const char *riga)
{
    char       percorso[PERC_MAX];
    ExAppMenu *m;
    ExAppNode *x;
    int        n = 0;

    if (!menu_percorso(riga, percorso, sizeof(percorso))) return;
    if ((m = menu_carica()) == NULL) return;
    while ((x = ex_appmenu_find(m, percorso)) != NULL) { ex_appmenu_remove(x); n++; }
    if (n > 0 && menu_salva(m) == 0) printf("  tolta dal menu di avvio: %s\n", riga);
    ex_appmenu_free(m);
}

/* Is a program one of the catalog's packages' menu entries? */
static int menu_di_pacchetto(const char *path, Pacchetto *v, int n)
{
    char voce[PERC_MAX];
    int  i;

    int  k;

    for (i = 0; i < n; i++)
        for (k = 0; k < v[i].n_menu; k++)
            if (menu_percorso(v[i].menu[k], voce, sizeof(voce)) && strcmp(voce, path) == 0)
                return 1;
    return 0;
}

/* Takes away the packages' programs, and the groups left empty by that
 * (netupdate made them for those programs). 1 if g had something and has
 * nothing now. */
static int menu_spoglia(ExAppNode *g, Pacchetto *v, int n)
{
    ExAppNode *c, *dopo;
    int        aveva = g->first != NULL;

    for (c = g->first; c; c = dopo) {
        dopo = c->next;
        if (c->group) { if (menu_spoglia(c, v, n)) ex_appmenu_remove(c); }
        else if (c->path && menu_di_pacchetto(c->path, v, n)) ex_appmenu_remove(c);
    }
    return aveva && g->first == NULL;
}

/* Il menu di questa macchina, tolte le voci dei pacchetti del catalogo, e'
 * quello che il server pubblica? Non scrive niente: lavora sulla copia.
 * ! The copy is written back as ex_appmenu_save writes it: the system's
 * exwin/lib/applicazioni.cfg is made by that writer too, so the same tree is
 * the same bytes. One written by hand in another form only means the file is
 * brought again. */
static int menu_e_quello(const char *impronta_server)
{
    static Pacchetto *v = NULL;
    static int        n = -1;
    char              cat[PERC_MAX];
    ExAppMenu        *m;
    char             *testo;
    unsigned int      l = 0;
    int               ok;

    if (n < 0) {
        snprintf(cat, sizeof(cat), "%s/catalogo.txt", TMPDIR);
        n = blocchi_leggi(cat, &v);
        if (n < 0) n = 0;
    }
    if ((m = ex_appmenu_load(MENU_CFG, NULL, 0)) == NULL) return 0;
    menu_spoglia(&m->menu, v, n);
    menu_spoglia(&m->hidden, v, n);
    testo = ex_appmenu_text(m, &l);
    ex_appmenu_free(m);
    if (testo == NULL) return 0;
    ok = impronta_e((const unsigned char *)testo, (long)l, impronta_server);
    free(testo);
    return ok;
}

/* Le voci di tutti i pacchetti del catalogo che su questa macchina ci sono. */
static void menu_allinea(const char *cat)
{
    static Pacchetto *v = NULL;
    char   assoluto[PERC_MAX];
    int    n = blocchi_leggi(cat, &v), i, k;

    for (i = 0; i < n; i++) {
        if (v[i].n_menu == 0 || v[i].prova[0] == '\0') continue;
        unisci(assoluto, sizeof(assoluto), "/", v[i].prova);
        if (!esiste(assoluto, NULL)) continue;
        for (k = 0; k < v[i].n_menu; k++) menu_metti(v[i].menu[k]);
    }
}

/* Toglie i «.old» del giro precedente. Si fa ADESSO e non allora: dopo un
 * aggiornamento i programmi vecchi possono essere ancora in esecuzione, e il
 * loro file serve; a questo giro sono passati un riavvio e un accesso. */
static long pulisci_vecchi(void)
{
    char b[PERC_MAX];
    long tolti = 0;
    int  i;

    for (i = 0; i < g_nvoci; i++) {
        /* the old map may still point at its sectors */
        if (e_rdboot(g_voce[i].percorso) && avvio_sospeso()) continue;
        unisci(b, sizeof(b), "/", g_voce[i].percorso);
        if ((int)strlen(b) + 4 >= PERC_MAX) continue;
        strcat(b, ".old");
        if (remove(b) == 0) tolti++;
    }
    return tolti;
}

/* =============================================================================
 * -permessi — rimette il bit di esecuzione a quel che e' gia' installato
 *
 * ! SERVE PERCHE' IL DIFETTO E' STATO IN GIRO, e correggerlo non basta:
 * scrivi_file non metteva il bit, quindi ogni programma arrivato dalla rete
 * prima di oggi e' sul disco a 0644 e resta li' finche' non viene riscaricato.
 * Aspettare il prossimo aggiornamento di ogni singolo file vorrebbe dire un
 * sistema mezzo rotto per mesi.
 *
 * ! SI GUARDA IL DISCO, NON IL REGISTRO, ED E' UNA CORREZIONE DEL 15 SETTEMBRE
 * 2026. La prima versione scorreva /boot/netupdate.reg, che dice cosa e'
 * arrivato DA QUI: sembrava la fonte giusta e non lo era. Su una macchina vera
 * il sistema si installa da CD o da floppy con `install`, e netupdate arriva
 * dopo: il registro non esiste finche' non si e' fatto almeno un `-check`, e
 * il comando rispondeva «non so cosa sia stato installato da qui» proprio a
 * chi aveva il problema.
 *
 * ! E ANCHE CON UN REGISTRO SAREBBE STATO IL SOTTOINSIEME SBAGLIATO. Un file a
 * 0644 non e' rotto per via di CHI ce l'ha messo: se e' in una directory di
 * programmi e non e' eseguibile, non parte, e basta. Le directory le sa gia'
 * e_programma(); qui si aprono e si guarda dentro.
 *
 * ! CIO' CHE E' GIA' A POSTO NON SI TOCCA, e il conto lo dice separato: «ne ho
 * corretti tre» e «ne ho riscritti duecento» sono due informazioni diverse, e
 * la prima e' quella che serve per capire quanto era grave.
 *
 * ! E LO PUO' LANCIARE root ANCHE SE netupdate STESSO E' A 0644, che e' il
 * motivo per cui un comando basta a uscire dal cerchio: i controlli sui
 * permessi a root non si applicano, quindi il programma che si ripara da solo
 * riesce a partire.
 * ========================================================================== */

/* Una directory sola. Rende il numero di file corretti, e aggiorna i conti. */
static void permessi_dir(const char *dir, int solo_so,
                         long *visti, long *corretti, long *falliti,
                         long *mostrati)
{
    char           b[PERC_MAX];
    DIR           *d;
    struct dirent *v;

    d = opendir(dir);
    if (d == NULL) return;      /* non c'e': su questa macchina non serviva */

    while ((v = readdir(d)) != NULL) {
        struct stat st;

        if (strcmp(v->d_name, ".") == 0 || strcmp(v->d_name, "..") == 0)
            continue;

        if (solo_so) {
            unsigned int l = (unsigned int)strlen(v->d_name);

            if (l <= 3 || strcmp(v->d_name + l - 3, ".so") != 0) continue;
        }

        unisci(b, sizeof(b), dir, v->d_name);

        /* ! SI GUARDA PRIMA COS'E'. Una sottodirectory con dentro altri file —
         * /exos/bin ne ha — non e' un programma, e un chmod 0755 su di lei
         * sarebbe innocuo ma falserebbe il conto. */
        if (stat(b, &st) != 0) continue;
        if (!S_ISREG(st.st_mode)) continue;

        (*visti)++;

        /* Gia' eseguibile per tutti: non c'e' niente da fare. */
        if ((st.st_mode & 0111) == 0111) continue;

        if (chmod(b, 0755) == 0) {
            (*corretti)++;
            if (*mostrati < 12) { printf("    %s\n", b); (*mostrati)++; }
            else if (*mostrati == 12) { printf("    ...\n"); (*mostrati)++; }
        } else {
            (*falliti)++;
            if (*falliti <= 5) printf("  ! %s: %s\n", b, strerror(errno));
        }
    }
    closedir(d);
}

/* =============================================================================
 * /boot/percorsi.txt — TELLING THE SHELL WHERE THE PROGRAMS WENT
 * (@NETUPDATE-PATH, 27 September 2026)
 *
 * gcc, cpp and fbc land in /exos/bin, which the shell's PATH did not know:
 * installed, they could not be found. The shell reads /boot/percorsi.txt at
 * start; this appends to it the program directories that exist and are not
 * listed yet.
 *
 * ! IT APPENDS, IT NEVER REWRITES: a configuration file on a machine already
 * in use holds what its owner put there (the same rule as hwconfig). A line
 * already present is not added twice.
 * ============================================================================= */
static void percorsi_segna(void)
{
    static const char *const DOVE[] = { "/exos/bin", "/exos/i386-exos/bin",
                                        "/exwin/bin", NULL };
    char  buf[1024];
    int   fd, n = 0, i;
    struct stat st;

    fd = open("/boot/percorsi.txt", O_RDONLY, 0);
    if (fd >= 0) { n = (int)read(fd, buf, sizeof(buf) - 1); close(fd); }
    if (n < 0) n = 0;
    buf[n] = '\0';

    for (i = 0; DOVE[i]; i++) {
        char riga[64];
        int  l;

        if (stat(DOVE[i], &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        l = snprintf(riga, sizeof(riga), "%s\n", DOVE[i]);
        {
            char cerca[66];
            snprintf(cerca, sizeof(cerca), "\n%s\n", DOVE[i]);
            if (strncmp(buf, riga, (size_t)l) == 0 || strstr(buf, cerca)) continue;
        }
        fd = open("/boot/percorsi.txt", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd < 0) return;                     /* read-only: nothing to say */
        if (n > 0 && buf[n - 1] != '\n') (void)write(fd, "\n", 1);
        (void)write(fd, riga, (unsigned int)l);
        close(fd);
        if (!g_zitto)
            printf("  %s aggiunta ai percorsi (vale dalla prossima console)\n", DOVE[i]);
        if (n + l < (int)sizeof(buf) - 1) { memcpy(buf + n, riga, (size_t)l + 1); n += l; }
    }
}

static int comando_permessi(void)
{
    /* ! LO STESSO ELENCO DI e_programma(), con la barra davanti: li' sono
     * percorsi dell'albero del server, qui sono directory di questa macchina.
     * Chi ne aggiunge una la aggiunge in tutt'e due i posti.
     * The package trees (/exos/<name>/bin, sbin) are walked below. */
    static const char *DOVE[] = {
        "/bin", "/dev", "/drivers", "/exwin/bin",
        "/exos/bin", "/exos/libexec", "/exos/i386-exos/bin",
        NULL
    };
    /* Le librerie condivise: non stanno in una directory di programmi, ma
     * senza x il caricatore non le apre. Vedi e_programma(). */
    static const char *LIB[] = {
        "/exwin/lib", "/lib", "/exos/lib",
        NULL
    };
    long visti = 0, corretti = 0, falliti = 0, mostrati = 0;
    int  i;

    printf("Rimetto il bit di esecuzione a quel che serve.\n\n");

    for (i = 0; DOVE[i]; i++)
        permessi_dir(DOVE[i], 0, &visti, &corretti, &falliti, &mostrati);
    /* And /exos/<package>/bin and sbin: see dir_di_pacchetto(). */
    {
        DIR           *d = opendir("/exos");
        struct dirent *v;
        char           b[PERC_MAX];

        while (d != NULL && (v = readdir(d)) != NULL) {
            if (v->d_name[0] == '.') continue;
            /* already in DOVE: walking it twice would count it twice */
            if (strcmp(v->d_name, "i386-exos") == 0) continue;
            snprintf(b, sizeof(b), "/exos/%s/bin", v->d_name);
            permessi_dir(b, 0, &visti, &corretti, &falliti, &mostrati);
            snprintf(b, sizeof(b), "/exos/%s/sbin", v->d_name);
            permessi_dir(b, 0, &visti, &corretti, &falliti, &mostrati);
        }
        if (d != NULL) closedir(d);
    }
    for (i = 0; LIB[i]; i++)
        permessi_dir(LIB[i], 1, &visti, &corretti, &falliti, &mostrati);

    if (visti == 0) {
        printf("netupdate: nessuna directory di programmi trovata.\n");
        printf("           Cercavo /bin, /dev, /exos/bin e le altre: sei\n");
        printf("           sulla radice giusta?\n");
        return 1;
    }

    printf("\n  programmi guardati : %ld\n", visti);
    printf("  gia' a posto       : %ld\n", visti - corretti - falliti);
    printf("  corretti adesso    : %ld\n", corretti);
    if (falliti > 0) {
        printf("  non riusciti       : %ld\n", falliti);
        printf("\n  ! Su FAT il chmod rende ENOSYS e non e' un guasto: quel\n");
        printf("    filesystem i permessi non li ha. Su ext2 invece guarda\n");
        printf("    l'errore qui sopra.\n");
        return 1;
    }
    if (corretti == 0) {
        printf("\nNiente da correggere: erano gia' tutti eseguibili.\n");
        return 0;
    }
    printf("\nFatto. Adesso anche un utente normale puo' eseguirli.\n");
    return 0;
}

/* =============================================================================
 * guarda — il confronto, e nient'altro
 *
 * ! GUARDARE E AGIRE SONO DUE COSE, e tenerle separate non e' eleganza: serve
 * a `-check:guarda` (dimmi cosa cambierebbe e non toccare niente), serve a
 * `-auto` (che gira a ogni avvio e non puo' chiedere niente a nessuno), e
 * servira' a chiunque debba dire COSA FARA' prima di farlo. Una funzione sola
 * che guarda e agisce insieme obbliga ogni chiamante nuovo a copiarne meta'.
 *
 * Riempie `k` coi conti, e i tre percorsi col manifesto scaricato. Rende 0 se
 * ha potuto guardare davvero.
 * ============================================================================= */
typedef struct {
    long uguali, cambiati, verif, nuovi, scon, config;
    long essenziali;        /* missing, marked essenziale: in cambiati too */
    long byte_cambiati, byte_nuovi;
    /* The machine's own files (e_configurazione) are few: their names are
     * kept so the summary can say WHICH ones differ or are missing. */
    char conf_nome[8][40];
    char conf_manca[8];
} Conti;

static int g_indietro = 0;   /* -indietro: the user wants the older system */
/* -yes after -install:<app> or -remove:<app>: no "Procedo?" (netupdate
 * 0.041). expackage runs them with no keyboard; anyone else still gets the
 * question. Only that question: "Riprovo adesso?" keeps its own default. */
static int g_si = 0;

/* "0.307" -> 307. The last dotted number in s; -1 if there is none. */
static long numero_versione(const char *s)
{
    const char *p = NULL;
    long        a, b = 0;

    for (; *s; s++)
        if (*s >= '0' && *s <= '9' && s[1] == '.' && s[2] >= '0' && s[2] <= '9')
            p = s;
    if (p == NULL) return -1;
    while (p[-1] >= '0' && p[-1] <= '9') p--;
    a = atol(p);
    p = strchr(p, '.') + 1;
    while (*p >= '0' && *p <= '9') b = b * 10 + (*p++ - '0');
    return a * 1000 + b;
}

/* The version of the kernel running here, "0.318", into out; -1 if unknown.
 * ! osversion() GIVES THE WHOLE IDENTITY BLOCK (name, copyright, licence,
 * "Versione: 0.318 (i386)"), about 130 bytes, and returns its LENGTH: until
 * 6/11/2026 server_piu_vecchio() passed 64 bytes and tested "!= 0", so the
 * call always failed and voce 53 never stopped a step backwards. */
static int kernel_qui(char *out, size_t n)
{
    char        buf[512];
    const char *p;
    size_t      i = 0;

    if (n == 0) return -1;
    out[0] = 0;
    if (osversion(buf, sizeof(buf)) < 0) return -1;
    buf[sizeof(buf) - 1] = 0;
    p = strstr(buf, "Versione: ");
    if (p == NULL) return -1;
    p += 10;
    while (p[i] && p[i] != ' ' && p[i] != '\n' && i + 1 < n) { out[i] = p[i]; i++; }
    out[i] = 0;
    return i ? 0 : -1;
}

/* 1 if the repository is older than the kernel running here (voce 53). On
 * 31/10 a server still at 0.291 took a machine installed at 0.293 back, and
 * every file looked "changed": nothing said it was going backwards. */
static int server_piu_vecchio(const char *versione)
{
    char buf[64];
    long qui, la;

    if (g_indietro) return 0;
    if (kernel_qui(buf, sizeof(buf)) != 0) return 0;
    qui = numero_versione(buf);
    la  = numero_versione(versione);
    if (qui < 0 || la < 0 || la >= qui) return 0;
    if (!g_zitto) {
        printf("\nnetupdate: il server ha il sistema %s, qui gira %s.\n", versione, buf);
        printf("  Aggiornare vorrebbe dire TORNARE INDIETRO: mi fermo, non tocco niente.\n");
        printf("  Se e' proprio quel che vuoi: aggiungi -indietro al comando.\n");
    }
    return 1;
}

static int guarda(Config *c, char *ver, char *cat, char *ele,
                  char *versione, char *data, Conti *k)
{
    char  riga[RIGA_MAX];
    FILE *f;
    int   mostrati = 0;

    memset(k, 0, sizeof(*k));

    if (manifesto(c, ver, cat, ele, versione, data) != 0) return 1;
    if (server_piu_vecchio(versione)) return 1;

    /* --- il registro di questa macchina ----------------------------------- */
    {
        Pacchetto *v = NULL;
        int       n = blocchi_leggi(REG, &v);

        if (n < 0) {
            /* ! IL REGISTRO NON SI SCRIVE DI NASCOSTO. Quando parla, `-check`
             * lo crea e lo dice; quando tace — cioe' all'avvio — non tocca
             * niente e lascia decidere a chi c'e'. Un file nuovo in /boot
             * comparso durante un'accensione e' esattamente il genere di cosa
             * che nessuno collega piu' a niente. */
            if (g_zitto) return 1;
            printf("\nQui il registro non c'e' ancora: lo scrivo adesso, dal\n");
            printf("manifesto appena scaricato. E' quel che serve per sapere\n");
            printf("cosa confrontare - e da adesso in poi c'e'. Rileggo ogni\n");
            printf("file del disco: puo' volerci qualche minuto.\n\n");
            if (comando_registro_crea(TMPDIR) != 0) return 1;
            printf("\n");
        } else if (n > 0 && !g_zitto) {
            printf("  qui:    sistema %s\n", v[0].versione[0] ? v[0].versione : "?");
        }
    }
    if (registro_carica() < 0) {
        if (!g_zitto)
            printf("netupdate: il registro non si legge. Rifallo con -registro:crea.\n");
        return 1;
    }

    /* --- il confronto, file per file -------------------------------------- */
    f = fopen(ele, "r");
    if (f == NULL) {
        if (!g_zitto) printf("netupdate: %s sparito\n", ele);
        return 1;
    }

    if (!g_zitto) printf("\nDa aggiornare:\n");
    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *p, *impronta, *pac;
        long  byte;
        int   v;

        if (!riga_elenco(riga, &p, &byte, &impronta, &pac)) continue;
        v = verdetto(p, impronta);
        if ((v == SCONOSCIUTO || v == DA_VERIFICARE) && disco_giusto(p, byte, impronta))
            v = UGUALE;

        if (v == UGUALE)         { k->uguali++; continue; }
        /* The machine's own files first: a missing one (boot/telnetd.cfg on a
         * disk installed from the 2.88 MB key) is never fetched by the update
         * loop either, and counting it as "never installed" kept netupdate
         * from ever saying the system was up to date. */
        if (e_configurazione(p)) {
            if (k->config < 8) {
                snprintf(k->conf_nome[k->config], sizeof(k->conf_nome[0]), "%s", p);
                k->conf_manca[k->config] = (v == MAI_INSTALLATO);
            }
            k->config++;
            continue;
        }
        if (v == MAI_INSTALLATO && !file_dovuto(pac)) {
            k->nuovi++; k->byte_nuovi += byte; continue;
        }

        if (v == MAI_INSTALLATO) k->essenziali++;
        if (v == CAMBIATO || v == MAI_INSTALLATO) k->cambiati++;
        if (v == DA_VERIFICARE) k->verif++;
        if (v == SCONOSCIUTO)   k->scon++;
        k->byte_cambiati += byte;

        if (g_zitto) continue;
        if (mostrati < 12) {
            printf("    %s%s (%ld byte)\n", p,
                   v == MAI_INSTALLATO ? (g_riga_essenziale ? " [manca: e' essenziale]"
                                                            : " [manca: e' nuovo nel suo pacchetto]") :
                   v == DA_VERIFICARE ? " [da verificare]" :
                   v == SCONOSCIUTO   ? " [il registro non lo conosce]" : "",
                   byte);
            mostrati++;
        } else if (mostrati == 12) { printf("    ...\n"); mostrati++; }
    }
    fclose(f);
    if (g_zitto) return 0;

    if (mostrati == 0) printf("    niente\n");

    printf("\n  %ld uguali, %ld da aggiornare (%ld KB da scaricare)",
           k->uguali, k->cambiati + k->verif + k->scon,
           (k->byte_cambiati + 1023) / 1024);
    if (k->verif) printf(",\n  di cui %ld da verificare (impronta sconosciuta)", k->verif);
    if (k->scon)  printf(",\n  e %ld che il registro non conosce", k->scon);
    if (k->essenziali)
        printf(",\n  e %ld file dei pacchetti installati che qui MANCANO", k->essenziali);
    printf(".\n");
    if (k->nuovi)
        printf("  E %ld file che qui non ci sono MAI STATI (%ld KB).\n",
               k->nuovi, (k->byte_nuovi + 1023) / 1024);
    if (k->config) {
        printf("  E %ld file di CONFIGURAZIONE che il server ha divers%c e che\n",
               k->config, k->config == 1 ? 'o' : 'i');
        printf("  NON tocco: %s di questa macchina (driver, tastiera,\n",
               k->config == 1 ? "e'" : "sono");
        printf("  montaggi). La fusione con quella nuova la sa fare `install`.\n");
        {
            long i;
            for (i = 0; i < k->config && i < 8; i++)
                printf("    %s%s\n", k->conf_nome[i],
                       k->conf_manca[i] ? " (qui non c'e')" : "");
        }
    }
    return 0;
}

/* =============================================================================
 * -repo:<indirizzo> — un repository si aggiunge scrivendone UNO, di indirizzo
 *
 * ! `-set` FA TRE DOMANDE, E DUE LE SA GIA' IL SERVER. Chi pubblica un
 * repository sa che trasporto serve e qual e' la sua radice vera; chi lo
 * aggiunge quelle cose le puo' solo copiare da un foglietto, e copiandole si
 * sbaglia. Percio' il server pubblica la propria carta d'identita' — repo.txt,
 * accanto a versione.txt — e qui si scarica e si scrive nella configurazione.
 *
 *     netupdate -repo:exagonx.altervista.org/exos/netinst
 *
 * Il file e' fatto delle stesse chiavi del file di configurazione, piu' due
 * che servono solo a chi legge:
 *
 *     nome       come si chiama, per dirlo a chi lo aggiunge
 *     dice       una riga di descrizione
 *     tipo       HTTP, FTP, HTTPS o FTPS
 *     url        la radice VERA, senza schema
 *     automatico si / no  (facoltativa: se manca si tiene quella di prima)
 *
 * ! IL FILE SI PRENDE SEMPRE IN HTTP, ANCHE SE POI DICE HTTPS. E' l'uovo e la
 * gallina: per sapere che trasporto vuole bisogna gia' averlo letto. Un
 * repository che si vuole cifrato pubblichera' repo.txt in chiaro e i pacchetti
 * no — il che va bene, perche' cio' che difende gli aggiornamenti non e' il
 * trasporto ma l'impronta di ogni file scritta in elenco.txt.
 *
 * ! E SE IL FILE DICE UN INDIRIZZO DIVERSO DA QUELLO SCRITTO, SI DICE FORTE.
 * Un repo.txt puo' mandare altrove: e' legittimo — un sito che si e' spostato
 * — ed e' anche il modo in cui si dirotta qualcuno su un server che non e'
 * quello che credeva. Non si rifiuta, perche' rifiutare vorrebbe dire non
 * potersi spostare mai piu'; si SCRIVE A SCHERMO, perche' chi guarda decida.
 * ========================================================================== */
static int comando_repo(const char *indirizzo)
{
    Config      c, vecchia;
    char        url[URL_MAX + 32];
    char        riga[RIGA_MAX];
    char        nome[64], dice[128], detto[URL_MAX];
    const char *p;
    long        n;
    int         i, avuta_vecchia;

    if (indirizzo == NULL || indirizzo[0] == '\0') {
        printf("uso: netupdate -repo:<indirizzo>\n\n");
        printf("  esempio:  netupdate -repo:esempio.org/exos\n\n");
        printf("  Cerca <indirizzo>/repo.txt e ne prende trasporto e radice.\n");
        return 1;
    }

    /* Quel che c'era prima serve a due cose: tenere `automatico` se il file
     * non lo dice, e poter dire a chi guarda che cosa si sta sostituendo. */
    avuta_vecchia = config_leggi(&vecchia);

    memset(&c, 0, sizeof(c));
    strcpy(c.tipo, "HTTP");
    c.automatico = avuta_vecchia ? vecchia.automatico : 0;

    /* Lo schema si toglie come in -set: qui si sa gia' che si parla HTTP. */
    p = strstr(indirizzo, "://");
    p = (p != NULL) ? p + 3 : indirizzo;
    strncpy(c.url, p, sizeof(c.url) - 1);
    c.url[sizeof(c.url) - 1] = '\0';
    i = (int)strlen(c.url);
    while (i > 0 && c.url[i-1] == '/') c.url[--i] = '\0';

    if (c.url[0] == '\0') {
        printf("netupdate: l'indirizzo e' vuoto.\n");
        return 1;
    }

    url_componi(url, sizeof(url), &c, "repo.txt");
    printf("Chiedo a %s\n\n", url);

    n = prendi(url);
    if (n < 0) {
        printf("\n  Li' non c'e' un repo.txt. O l'indirizzo e' un altro, o\n");
        printf("  quel repository non si presenta: allora si scrive a mano,\n");
        printf("  con `netupdate -set`.\n");
        return 1;
    }

    /* --- si legge, chiave per chiave ------------------------------------- */
    nome[0] = dice[0] = detto[0] = '\0';
    {
        long off = 0;

        while (off < n) {
            long fine = off;
            char *chiave, *valore, *coda;

            while (fine < n && g_buf[fine] != '\n') fine++;
            {
                long len = fine - off;

                if (len > (long)sizeof(riga) - 1) len = (long)sizeof(riga) - 1;
                memcpy(riga, g_buf + off, (size_t)len);
                riga[len] = '\0';
            }
            off = fine + 1;

            chiave = riga;
            while (*chiave == ' ' || *chiave == '\t') chiave++;
            if (*chiave == '#' || *chiave == '\0' || *chiave == '\r') continue;

            valore = strchr(chiave, '=');
            if (valore == NULL) continue;
            *valore++ = '\0';

            coda = chiave + strlen(chiave);
            while (coda > chiave && (coda[-1] == ' ' || coda[-1] == '\t')) *--coda = '\0';
            while (*valore == ' ' || *valore == '\t') valore++;
            coda = valore + strlen(valore);
            while (coda > valore && (coda[-1] == '\r' || coda[-1] == ' ' ||
                                     coda[-1] == '\t')) *--coda = '\0';

            if (strcasecmp(chiave, "nome") == 0) {
                strncpy(nome, valore, sizeof(nome) - 1);
                nome[sizeof(nome) - 1] = '\0';
            } else if (strcasecmp(chiave, "dice") == 0) {
                strncpy(dice, valore, sizeof(dice) - 1);
                dice[sizeof(dice) - 1] = '\0';
            } else if (strcasecmp(chiave, "tipo") == 0) {
                strncpy(c.tipo, valore, sizeof(c.tipo) - 1);
                c.tipo[sizeof(c.tipo) - 1] = '\0';
            } else if (strcasecmp(chiave, "url") == 0) {
                strncpy(detto, valore, sizeof(detto) - 1);
                detto[sizeof(detto) - 1] = '\0';
            } else if (strcasecmp(chiave, "automatico") == 0) {
                c.automatico = (valore[0] == 's' || valore[0] == 'S' ||
                                valore[0] == '1' ||
                                valore[0] == 'y' || valore[0] == 'Y');
            }
            /* ogni altra chiave si ignora: un repo.txt scritto per un
             * netupdate piu' nuovo non deve rompere questo. */
        }
    }

    /* Il trasporto dev'essere uno di quelli che sappiamo nominare. */
    for (i = 0; TRASPORTI[i]; i++)
        if (strcasecmp(c.tipo, TRASPORTI[i]) == 0) break;
    if (TRASPORTI[i] == NULL) {
        printf("  ! repo.txt chiede il trasporto \"%s\", che non conosco.\n", c.tipo);
        printf("    Non scrivo niente.\n");
        return 1;
    }

    /* --- l'indirizzo che il file dichiara -------------------------------- */
    if (detto[0] != '\0') {
        i = (int)strlen(detto);
        while (i > 0 && detto[i-1] == '/') detto[--i] = '\0';

        if (strcmp(detto, c.url) != 0) {
            printf("  ! ATTENZIONE: quel repo.txt manda ALTROVE.\n");
            printf("    hai scritto: %s\n", c.url);
            printf("    lui dice:    %s\n", detto);
            printf("    Puo' essere un sito che si e' spostato, e puo' essere\n");
            printf("    qualcuno che ti porta su un server suo. Scrivo il suo,\n");
            printf("    perche' e' il posto dove stanno davvero i file: se non\n");
            printf("    ti torna, `netupdate -set` lo cambia in dieci secondi.\n\n");
        }
        strncpy(c.url, detto, sizeof(c.url) - 1);
        c.url[sizeof(c.url) - 1] = '\0';
    }

    /* --- si dice cosa si e' trovato, e cosa si sostituisce --------------- */
    if (nome[0]) printf("  %s\n", nome);
    if (dice[0]) printf("  %s\n", dice);
    if (nome[0] || dice[0]) printf("\n");

    if (avuta_vecchia && vecchia.url[0] && strcmp(vecchia.url, c.url) != 0) {
        printf("  ! NE PRENDE IL POSTO: qui c'era gia' %s (%s).\n",
               vecchia.url, vecchia.tipo);
        printf("    La configurazione ne tiene UNO solo.\n\n");
    }

    if (config_scrivi(&c) != 0) return 1;

    printf("%s scritto:\n", CNF);
    printf("  tipo       %s\n", c.tipo);
    printf("  url        %s\n", c.url);
    printf("  automatico %s\n", c.automatico ? "si" : "no");
    printf("\n  Adesso:  netupdate -check\n");
    return 0;
}

/* `senza_chiedere`: 0 = le due domande; 1 = -yes, aggiorna i file cambiati e
 * non aggiunge niente; 2 = -yesall, aggiunge anche quelli mai installati.
 * Serve a chi guida la macchina da lontano o da uno script, dove alla
 * domanda non risponde nessuno. */
/* =============================================================================
 * LE VERIFICHE (netupdate 0.044, 5 November 2026)
 *
 * ! WHAT ARRIVES IS NOT ALWAYS ENOUGH. A new kernel wants a reboot; Valkey
 * 9.1.3 wants a kernel with non-blocking pipes; the PATH of kernel.cfg is
 * this machine's and netupdate never rewrites it. The user's rule (30
 * October 2026): every novelty reaches the installed machines through
 * netupdate, which downloads an sh that checks that the environment is
 * fit, or says what to do when it cannot do it itself.
 *
 * ON THE SERVER (tools/mknetinst.sh, from tools/netinst/verifiche/):
 *     verifiche.txt        one line per script: <package> TAB <file> TAB
 *                          <sha256>; "sistema" is every machine's
 *     verifiche/<file>     the scripts
 *     versione.txt         verifiche = <sha256 of verifiche.txt>
 * ! THE SAME CHAIN OF TRUST AS THE FILES: versione.txt names verifiche.txt
 * by its fingerprint, verifiche.txt names each script by its own. A script
 * that is not the one listed is not run.
 *
 * WHICH ONES RUN: after -check (also when nothing changed), "sistema" and
 * every package installed here; after -install:X, X and what came with it;
 * `-verifica` alone runs them without updating, `-verifica:X` only X's.
 * `-noverifica` anywhere on the line skips them.
 *
 * HOW: /bin/sh <script> (sh 0.010: variables, if, test), with the console
 * of netupdate, and in the environment
 *     NETUPDATE_PACCHETTO  the package the script is for
 *     NETUPDATE_SISTEMA    the system version on the server (0.318...)
 *     NETUPDATE_KERNEL     the kernel running now (kernel_qui(), "0.318")
 *     NETUPDATE_RIAVVIO    always 0 since 0.048: a run that changed the
 *                          kernel leaves the checks to -verifica after the
 *                          reboot (see verifiche_esegui)
 *     NETUPDATE_ARCH       i386 or x86_64
 *     NETUPDATE_SERVER     the address it updates from
 *     NETUPDATE_SCHEDE     1 (0.061): this netupdate looks at the cards
 * The exit status:  0 all is well,  1 something to do BY HAND (the script
 * said what),  2 it fixed something itself,  other: the check went wrong.
 * ! A CHECK NEVER ASKS: it runs under -yes, from telnet, at night. It says,
 * and the summary repeats it. Every run goes in /boot/netupdate.ver.
 * ============================================================================= */
#define VERIFICHE_LOG  "/boot/netupdate.ver"
static int g_noverifica = 0;

static int verifica_scelta(const char *pac, const char *solo[], int nsolo)
{
    int i;

    if (nsolo == 0)
        return strcmp(pac, "sistema") == 0 || pacchetto_installato(pac);
    for (i = 0; i < nsolo; i++) if (strcmp(pac, solo[i]) == 0) return 1;
    return 0;
}

/* 0 = ran (or nothing to run), 1 = something to do by hand, -1 = the server
 * or a script could not be trusted or started */
static int verifiche_esegui(const Config *c, const char *ver,
                            const char *solo[], int nsolo, int riavvio)
{
    char   h_ver[72], lista[PERC_MAX], riga[RIGA_MAX], kernel[64] = "?";
    char   sistema[16] = "?", arch[16] = "?";
    char   esiti[2048];
    FILE  *f, *log;
    int    fatte = 0, a_mano = 0, guaste = 0;

    if (g_noverifica) return 0;
    if (chiave_da_file(ver, "verifiche", h_ver, sizeof(h_ver)) != 0) return 0;  /* an older server */
    /* (0.048) ! NOT UNDER THE OLD KERNEL. The new sh and test ask it for what
     * it may not have (SYS_STAT 268 from 0.339): on the .253 bench, 0.328 ->
     * 0.340 on 15/11/2026, every [ -d ] and [ -f ] came out false and four
     * checks lied ("crealo a mano" for directories that were there). */
    if (riavvio) {
        printf("\nVerifiche: rimandate a dopo il riavvio. Gira ancora il kernel di prima,\n"
               "  e coi programmi nuovi direbbero il falso. Dopo il riavvio:\n"
               "      netupdate -verifica\n");
        return 0;
    }

    snprintf(lista, sizeof(lista), "%s/verifiche.txt", TMPDIR);
    if (prendi_verifica_scrivi(c, "verifiche.txt", h_ver, lista) != 0) {
        printf("\n! Le verifiche non sono arrivate intere: non ne eseguo nessuna.\n");
        return -1;
    }
    chiave_da_file(ver, "versione", sistema, sizeof(sistema));
    chiave_da_file(ver, "arch", arch, sizeof(arch));
    /* ! kernel_qui(), NOT uname(): at 32 bits uname lives only in libc.a, and
     * netupdate links the shared libc (undefined reference on 6/11/2026). It
     * is also the real kernel version, not the OSVER variable. */
    if (kernel_qui(kernel, sizeof(kernel)) != 0) copia_str(kernel, "?", sizeof(kernel));

    f = fopen(lista, "r");
    if (f == NULL) return -1;
    mkdir(TMPDIR "/verifiche", 0755);
    esiti[0] = 0;
    log = fopen(VERIFICHE_LOG, "a");

    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *pac = riga, *nome, *impronta, *e;
        char  coda[PERC_MAX], dove[PERC_MAX], *av[3];
        int   pid, stato = 0, x;

        if (riga[0] == '#' || riga[0] == '\n') continue;
        nome = strchr(pac, '\t');
        if (!nome) continue;
        *nome++ = 0;
        impronta = strchr(nome, '\t');
        if (!impronta) continue;
        *impronta++ = 0;
        for (e = impronta; *e && *e != '\n' && *e != '\r'; e++) ;
        *e = 0;
        /* ! A NAME WITH A SLASH IS NOT A SCRIPT OF verifiche/: it would put
         * a file anywhere above TMPDIR */
        if (strchr(nome, '/') || nome[0] == '.' || !verifica_scelta(pac, solo, nsolo)) continue;

        snprintf(coda, sizeof(coda), "verifiche/%s", nome);
        snprintf(dove, sizeof(dove), "%s/verifiche/%s", TMPDIR, nome);
        if (fatte == 0 && guaste == 0) printf("\nVerifiche\n");
        if (prendi_verifica_scrivi(c, coda, impronta, dove) != 0) {
            printf("  ! %s (%s): non arrivata intera, non la eseguo\n", nome, pac);
            guaste++;
            continue;
        }
        printf("  -- %s (%s)\n", nome, pac);
        av[0] = (char *)"/bin/sh";
        av[1] = dove;
        av[2] = 0;
        {
            /* ! A CLEAN ENVIRONMENT, NOT THE CALLER'S (0.053): these run as
             * root, and a PATH or LD_* left by whoever launched netupdate
             * would choose what they execute. The shell adds the
             * directories of /boot/percorsi.txt by itself. */
            static char e[11][PERC_MAX];
            char *envp[12];
            const char *t = getenv("TERM"), *l = getenv("LANG");
            int k = 0;

            snprintf(e[k], PERC_MAX, "PATH=/bin");                     envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "HOME=/root");                    envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "NETUPDATE_PACCHETTO=%s", pac);   envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "NETUPDATE_SISTEMA=%s", sistema); envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "NETUPDATE_KERNEL=%s", kernel);   envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "NETUPDATE_RIAVVIO=%s", riavvio ? "1" : "0"); envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "NETUPDATE_ARCH=%s", arch);       envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "NETUPDATE_SERVER=%s", c->url);   envp[k] = e[k]; k++;
            snprintf(e[k], PERC_MAX, "NETUPDATE_SCHEDE=1");            envp[k] = e[k]; k++;
            if (t) { snprintf(e[k], PERC_MAX, "TERM=%s", t); envp[k] = e[k]; k++; }
            if (l) { snprintf(e[k], PERC_MAX, "LANG=%s", l); envp[k] = e[k]; k++; }
            envp[k] = 0;
            pid = spawn_ex(av[0], av, envp, NULL, 0);
        }
        if (pid < 0) { printf("  ! /bin/sh non parte\n"); guaste++; continue; }
        waitpid(pid, &stato, 0);
        x = WIFEXITED(stato) ? WEXITSTATUS(stato) : -1;
        fatte++;
        {
            char r[160];
            const char *d = x == 0 ? "a posto" : x == 1 ? "C'E' DA FARE A MANO (vedi sopra)"
                          : x == 2 ? "ha sistemato da sola" : "non e' andata";

            if (x == 1) a_mano++;
            else if (x != 0 && x != 2) guaste++;
            if (x < 0 || x > 2) snprintf(r, sizeof(r), "  %-12s %s (uscita %d)\n", pac, d, x);
            else                snprintf(r, sizeof(r), "  %-12s %s\n", pac, d);
            if (strlen(esiti) + strlen(r) < sizeof(esiti)) strcat(esiti, r);
            if (log) fprintf(log, "%ld\t%s\t%s\t%s\t%d\n", (long)time(NULL), sistema, pac, nome, x);
        }
    }
    fclose(f);
    if (log) fclose(log);
    if (fatte > 0) {
        printf("\nEsito delle verifiche:\n%s", esiti);
        if (a_mano) printf("\n! %d verific%s chied%s qualcosa a te: leggi sopra cosa.\n",
                           a_mano, a_mano == 1 ? "a" : "he", a_mano == 1 ? "e" : "ono");
    }
    return guaste ? -1 : (a_mano ? 1 : 0);
}

/* =============================================================================
 * schede_guarda - THE MACHINE'S CARDS AND THEIR DRIVERS (0.061, voce 157)
 *
 * The user, 3/12/2026: "sui pc virtualbox dove sono stati sviluppati i driver
 * audio e video bisogna fare in modo che il driver venga installato con gli
 * aggiornamenti o dare le istruzioni quando viene rilevato che l'hardware non
 * e' tutto supportato". The .102 had a sound card ac97.drv knew for months,
 * and nobody had ever run `audio -i`: -check brought new files and never
 * looked at the hardware. The user's choice (D27, 4/12/2026):
 *
 *   SOUND    no audio in [modules] of kernel.cfg and a card a driver knows:
 *            the driver is fetched if missing and `audio -i -muto` tests it
 *            and writes the key (tried once per card: a card that failed its
 *            test is not tested at every -check)
 *   NETWORK  a card whose driver is missing from /dev (written after the
 *            install: hwconfig copies every network driver it knows): fetched;
 *            then netdetect -c finds it, or `<driver> -install` writes it in
 *            avvio.sh when there is no network block at all. ! NEVER A SECOND
 *            CARD'S DRIVER BESIDE A WORKING ONE: every card registers "rete0"
 *            today (voce 101), the second could win the race at boot, and the
 *            machine that just updated itself would lose the network that
 *            updates it. That one gets instructions.
 *   VIDEO    only instructions: a mode change wants a reboot, and a black
 *            screen is worse than VESA. The driver file is fetched so that the
 *            instruction can be followed (it starts nothing by itself).
 *   UNKNOWN  a card no driver knows is written down with its numbers.
 *
 * What was said is kept in /boot/netupdate.schede, so that -check says it
 * once; `netupdate -schede` says everything again, without the network.
 * ============================================================================= */
#include "rete.h"
#include "audio.h"
#include "schede_video.h"
#include "pci_proto.h"

#define SCHEDE_FILE "/boot/netupdate.schede"
#define SCHEDE_AGISCI  0      /* -check: fetch and install */
#define SCHEDE_GUARDA  1      /* -check:guarda: what -check would do */
#define SCHEDE_ELENCO  2      /* -schede: everything, nothing done */

typedef struct { unsigned short v, d; unsigned char cl, sc; } SchedaPci;

static char *g_schede_stato;        /* SCHEDE_FILE as read, NULL = empty */
static int   g_schede_dette;        /* lines printed under the heading */
static long  g_schede_scaricati;

/* every PCI function, from the PCI service (no cap: the array grows) */
static int schede_pci(SchedaPci **out)
{
    int        pid = ipc_lookup(PCI_SERVIZIO), n = 0, max = 0;
    unsigned   ord;
    SchedaPci *v = NULL;

    *out = NULL;
    if (pid <= 0) return -1;
    for (ord = 0; ; ord++) {
        PciRichiesta   r;
        PciDispositivo d;
        IpcMessage     meta;
        unsigned char  buf[IPC_MSG_MAX_DATA];
        int            t, preso = 0;

        memset(&r, 0, sizeof(r));
        r.ordinale = ord;
        r.classe = r.sottoclasse = r.venditore = r.dispositivo = PCI_QUALUNQUE;
        if (ipc_send((unsigned int)pid, PCI_MSG_CERCA, &r, sizeof(r)) < 0) break;
        for (t = 0; t < 8; t++) {
            if (ipc_recv_timeout(&meta, buf, sizeof(buf), 2000) < 0) { t = 8; break; }
            if ((int)meta.sender_pid != pid) continue;
            if (meta.tipo == PCI_MSG_DISPOSITIVO && meta.len >= sizeof(d)) {
                memcpy(&d, buf, sizeof(d));
                preso = 1;
            }
            break;
        }
        if (!preso) break;
        if (n == max) {
            SchedaPci *nv = realloc(v, (size_t)(max ? max * 2 : 16) * sizeof(*v));

            if (!nv) break;
            v = nv;
            max = max ? max * 2 : 16;
        }
        v[n].v = d.venditore; v[n].d = d.dispositivo;
        v[n].cl = d.classe;   v[n].sc = d.sottoclasse;
        n++;
    }
    *out = v;
    return n;
}

static void schede_stato_leggi(void)
{
    FILE *f = fopen(SCHEDE_FILE, "r");
    long  n;

    g_schede_stato = NULL;
    if (!f) return;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0 && (g_schede_stato = malloc((size_t)n + 2)) != NULL) {
        g_schede_stato[0] = '\n';
        n = (long)fread(g_schede_stato + 1, 1, (size_t)n, f);
        g_schede_stato[n + 1] = '\0';
    }
    fclose(f);
}

/* 1 if the line "chiave" is in the file */
static int schede_detto(const char *chiave)
{
    char cerca[160];

    if (!g_schede_stato) return 0;
    snprintf(cerca, sizeof(cerca), "\n%s\n", chiave);
    return strstr(g_schede_stato, cerca) != NULL;
}

static void schede_segna(const char *chiave)
{
    FILE *f;

    if (schede_detto(chiave)) return;
    f = fopen(SCHEDE_FILE, "a");
    if (f) { fprintf(f, "%s\n", chiave); fclose(f); }
}

/* a message about a card: printed when new (or always with -schede) and
 * remembered after -check */
static void schede_dici(int modo, const char *chiave, const char *fmt, ...)
{
    __builtin_va_list ap;

    /* an empty key: a line of the moment, never remembered */
    if (modo != SCHEDE_ELENCO && chiave[0] && schede_detto(chiave)) return;
    if (g_schede_dette++ == 0) printf("\nLe schede di questa macchina\n");
    printf("  ");
    __builtin_va_start(ap, fmt);
    vprintf(fmt, ap);
    __builtin_va_end(ap);
    if (modo == SCHEDE_AGISCI && chiave[0]) schede_segna(chiave);
}

static const char *schede_base(const char *p)
{
    const char *b = strrchr(p, '/');
    return b ? b + 1 : p;
}

/* 1 if avvio.sh starts a line with the driver (bare or with /dev/) */
static int schede_in_avvio(const char *driver)
{
    return avvio_ha_riga(driver) || avvio_ha_riga(schede_base(driver));
}

/* the server's line for rel ("dev/x.drv") in the list ele */
static int schede_sul_server(const char *ele, const char *rel, long *byte, char *impronta)
{
    FILE *f;
    char  riga[RIGA_MAX];
    int   trovato = 0;

    if (!ele || !(f = fopen(ele, "r"))) return 0;
    while (!trovato && fgets(riga, sizeof(riga), f) != NULL) {
        char *p, *imp, *pac;
        long  b;

        if (!riga_elenco(riga, &p, &b, &imp, &pac) || strcmp(p, rel) != 0) continue;
        *byte = b;
        copia_str(impronta, imp, 65);
        trovato = 1;
    }
    fclose(f);
    return trovato;
}

/* The driver on the disk: 1 there (or fetched now), 0 missing; with modo
 * GUARDA, 2 = it would be fetched. */
static int schede_driver_qui(Config *c, const char *ele, const char *driver, int modo)
{
    char impronta[72];
    long byte;
    int  k = 0, s = 0;

    if (esiste(driver, NULL)) return 1;
    if (!schede_sul_server(ele, driver + 1, &byte, impronta)) return 0;
    if (modo != SCHEDE_AGISCI || !c) return modo == SCHEDE_GUARDA ? 2 : 0;
    if (scarica_e_metti(c, driver + 1, byte, impronta, &k, &s) != 0) return 0;
    g_schede_scaricati++;
    return 1;
}

static int schede_esegui(const char *a0, const char *a1, const char *a2)
{
    char *av[4];
    int   pid, stato = -1;

    av[0] = (char *)a0; av[1] = (char *)a1; av[2] = (char *)a2; av[3] = NULL;
    pid = spawn(a0, av);
    if (pid < 0) return -1;
    if (waitpid(pid, &stato, 0) < 0) return -1;
    return WEXITSTATUS(stato);
}

/* the value of chiave in [sez] of kernel.cfg, "" when missing */
static void schede_cfg(const char *sez, const char *chiave, char *out, int max)
{
    FILE *f = fopen("/boot/kernel.cfg", "r");
    char  riga[RIGA_MAX];
    int   dentro = 0;

    out[0] = '\0';
    if (!f) return;
    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *r = ripulisci(riga), *val;

        if (r[0] == '[') {
            char *e = strchr(r, ']');

            if (e) *e = '\0';
            dentro = strcmp(r + 1, sez) == 0;
            continue;
        }
        if (dentro && r[0] != '#' && (val = valore_se(r, chiave)) != NULL) {
            copia_str(out, val, max);
            break;
        }
    }
    fclose(f);
}

static void schede_rete(Config *c, const char *ele, const SchedaPci *s, int modo)
{
    const ReteScheda *t = rete_riconosci(s->v, s->d);
    char  ch[96];
    const char *nome;
    int   i, n, q;

    if (!t) {
        snprintf(ch, sizeof(ch), "%04x:%04x rete sconosciuta", s->v, s->d);
        schede_dici(modo, ch, "rete %04x:%04x: nessun driver la conosce (netdetect -t: la tabella)\n", s->v, s->d);
        return;
    }
    if (!t->driver) {
        snprintf(ch, sizeof(ch), "%04x:%04x rete da-scrivere", s->v, s->d);
        schede_dici(modo, ch, "rete %04x:%04x %s: il driver e' ancora da scrivere\n", s->v, s->d, t->modello);
        return;
    }
    nome = schede_base(t->driver);
    if (schede_in_avvio(t->driver)) {
        if (modo == SCHEDE_ELENCO) schede_dici(modo, "", "rete %s: %s, acceso da /boot/avvio.sh\n", t->modello, nome);
        return;
    }
    q = schede_driver_qui(c, ele, t->driver, modo);
    if (q == 0) {
        snprintf(ch, sizeof(ch), "%04x:%04x rete manca %s", s->v, s->d, nome);
        schede_dici(modo, ele ? ch : "", ele ? "rete %s: manca %s, e il server non ce l'ha\n"
                                         : "rete %s: manca %s su questo disco (netupdate -check lo prende)\n",
                    t->modello, nome);
        return;
    }
    if (avvio_ha_riga("netdetect")) {
        snprintf(ch, sizeof(ch), "%04x:%04x rete netdetect %s", s->v, s->d, nome);
        schede_dici(modo, ch, "rete %s: %s %s; netdetect -c in /boot/avvio.sh lo trova all'avvio\n",
                    t->modello, nome, q == 2 ? "si scarica" : "c'e'");
        return;
    }
    /* another card's driver already in avvio.sh: instructions only */
    n = rete_schede_note();
    for (i = 0; i < n; i++) {
        const ReteScheda *a = rete_scheda(i);

        if (!a || !a->driver || strcmp(schede_base(a->driver), nome) == 0) continue;
        if (schede_in_avvio(a->driver)) {
            snprintf(ch, sizeof(ch), "%04x:%04x rete seconda %s", s->v, s->d, nome);
            schede_dici(modo, ch,
                "rete %s: %s %s, ma la rete va gia' con %s e oggi si usa una\n"
                "    scheda per volta (voce 101). Per passare a questa:\n"
                "    %s -remove, poi %s -install, e riavvia\n",
                t->modello, nome, q == 2 ? "si scarica" : "c'e'", schede_base(a->driver),
                schede_base(a->driver), nome);
            return;
        }
    }
    snprintf(ch, sizeof(ch), "%04x:%04x rete installa %s", s->v, s->d, nome);
    if (modo != SCHEDE_AGISCI) {
        schede_dici(modo, ch, "rete %s: %s -install la scriverebbe in /boot/avvio.sh\n", t->modello, nome);
        return;
    }
    schede_dici(modo, ch, "rete %s: %s -install\n", t->modello, nome);
    if (schede_esegui(t->driver, "-install", NULL) != 0)
        printf("    ! %s -install non e' riuscito: vedi sopra\n", nome);
}

static void schede_audio(Config *c, const char *ele, const SchedaPci *s, int modo)
{
    const AudioScheda *t = audio_riconosci(s->v, s->d);
    char  ch[96], v[128];
    const char *nome;
    int   q, r;

    if (!t) t = audio_per_classe(s->cl, s->sc);
    if (!t) return;                               /* not AC'97 nor HD Audio */
    if (!t->driver) {
        snprintf(ch, sizeof(ch), "%04x:%04x audio da-scrivere", s->v, s->d);
        schede_dici(modo, ch, "audio %04x:%04x %s: il driver e' ancora da scrivere\n", s->v, s->d, t->modello);
        return;
    }
    nome = schede_base(t->driver);
    schede_cfg("modules", "audio", v, sizeof(v));
    if (v[0]) {
        if (modo == SCHEDE_ELENCO) schede_dici(modo, "", "audio %s: in kernel.cfg (audio = %s)\n", t->modello, v);
        return;
    }
    snprintf(ch, sizeof(ch), "%04x:%04x audio provato %s", s->v, s->d, nome);
    if (schede_detto(ch)) {
        if (modo == SCHEDE_ELENCO)
            schede_dici(modo, "", "audio %s: `audio -i` l'ha gia' provata e non e' andata;\n"
                        "    riprova a mano con  audio -i\n", t->modello);
        return;
    }
    q = schede_driver_qui(c, ele, t->driver, modo);
    if (q == 0) {
        snprintf(ch, sizeof(ch), "%04x:%04x audio manca %s", s->v, s->d, nome);
        schede_dici(modo, ele ? ch : "", ele ? "audio %s: manca %s, e il server non ce l'ha\n"
                                         : "audio %s: manca %s su questo disco (netupdate -check lo prende\n"
                                           "    e la prova)\n", t->modello, nome);
        return;
    }
    if (modo != SCHEDE_AGISCI) {
        schede_dici(modo, "", "audio %s: %s; `audio -i -muto` la proverebbe e la scriverebbe\n"
                    "    in kernel.cfg\n", t->modello, q == 2 ? "si scaricherebbe " : nome);
        return;
    }
    schede_dici(modo, "", "audio %s: la provo con audio -i -muto\n", t->modello);
    r = schede_esegui("/bin/audio", "-i", "-muto");
    schede_cfg("modules", "audio", v, sizeof(v));
    if (r == 0 && v[0]) {
        printf("    il suono e' installato (audio = %s): parte dal prossimo avvio;\n"
               "    `audio -i` lo rifa', `%s -remove` lo toglie\n", v, nome);
    } else {
        schede_segna(ch);                         /* not again at every -check */
        printf("    ! la prova non e' andata (uscita %d): resta muta. Riprova a mano\n"
               "      con  audio -i  e guarda cosa dice\n", r);
    }
}

static void schede_video(Config *c, const char *ele, const SchedaPci *s, int modo)
{
    const VideoNota *t;
    char ch[96];
    int  k, visto = 0;

    for (k = 0; (t = video_riconosci(s->v, s->d, k)) != NULL; k++) {
        const char *nome;
        int         q;

        visto = 1;
        if (!t->driver) {
            snprintf(ch, sizeof(ch), "%04x:%04x video da-scrivere", s->v, s->d);
            schede_dici(modo, ch, "video %s: %s\n", t->modello, t->uso);
            return;
        }
        nome = schede_base(t->driver);
        if (schede_in_avvio(t->driver)) {
            if (modo == SCHEDE_ELENCO) schede_dici(modo, "", "video %s: %s, acceso da /boot/avvio.sh\n", t->modello, nome);
            return;
        }
        q = schede_driver_qui(c, ele, t->driver, modo);
        if (q == 0) continue;
        if (q == 1 && schede_esegui(t->driver, "-i", NULL) != 0) continue;
        snprintf(ch, sizeof(ch), "%04x:%04x video %s", s->v, s->d, nome);
        schede_dici(modo, ch, "video %s: c'e' un driver suo, %s, ma non e' acceso\n"
                    "    (lo schermo va con la VESA di svga.drv). Per accenderlo:\n"
                    "    %s\n", t->modello, nome, t->uso);
        return;
    }
    if (visto) return;     /* rows, none of them for this chip */
    snprintf(ch, sizeof(ch), "%04x:%04x video vesa", s->v, s->d);
    schede_dici(modo, ch, "video %04x:%04x: nessun driver dedicato, resta la VESA di svga.drv\n", s->v, s->d);
}

/* Rende quanti file ha scaricato. */
static long schede_guarda(Config *c, const char *ele, int modo)
{
    SchedaPci *v;
    int        n, i;

    g_schede_dette = 0;
    g_schede_scaricati = 0;
    if (getuid() != 0 && modo == SCHEDE_AGISCI) return 0;
    n = schede_pci(&v);
    if (n < 0) {
        printf("\n(Le schede non le guardo: il servizio PCI non c'e'. /dev/pci.drv &)\n");
        return 0;
    }
    schede_stato_leggi();
    for (i = 0; i < n; i++) {
        if (v[i].cl == 0x02)                                     schede_rete(c, ele, &v[i], modo);
        else if (v[i].cl == 0x04 && (v[i].sc == 1 || v[i].sc == 3)) schede_audio(c, ele, &v[i], modo);
        else if (v[i].cl == 0x03)                                schede_video(c, ele, &v[i], modo);
    }
    if (modo == SCHEDE_ELENCO && g_schede_dette == 0)
        printf("Nessuna scheda di rete, audio o video sul bus PCI.\n");
    free(v);
    free(g_schede_stato);
    g_schede_stato = NULL;
    return g_schede_scaricati;
}

static int comando_check(int senza_chiedere)
{
    Config c;
    Conti  k;
    char   ver[PERC_MAX], cat[PERC_MAX], ele[PERC_MAX];
    char   versione[16], data[40];
    char   riga[RIGA_MAX];
    FILE  *f;
    long   fatti = 0, falliti = 0, saltati = 0;
    int    giro;
    int    kernel_nuovo = 0, stage2_nuovo = 0, avvio_guasto = 0;
    int    fai_cambiati, fai_nuovi;

    if (avvio_sospeso()) {
        printf("L'ultimo aggiornamento non ha riscritto l'avvio: ci riprovo.\n");
        if (fase_avvio(0, 0) != 0)
            printf("\n! L'AVVIO E' ANCORA DA RISCRIVERE: NON RIAVVIARE. Riprova con\n"
                   "  netupdate -avvio; se fallisce ancora, `install` da un altro supporto.\n\n");
    }

    errori_dici();
    g_yesall = (senza_chiedere == 2);
    if (guarda(&c, ver, cat, ele, versione, data, &k) != 0) return 1;

    if (g_nuovo) {
        int i;

        if (g_nfermi)
            printf("  %d applicazion%s con la stessa versione e build del server:\n"
                   "  non le guardo.\n", g_nfermi, g_nfermi == 1 ? "e" : "i");
        for (i = 0; i < g_naggiunti; i++)
            printf("  -yesall: installo %s, che serve a chi c'e' gia'\n", g_aggiunti[i]);
        if (g_nmancano) {
            printf("\n  ! Alle applicazioni installate servono anche:");
            for (i = 0; i < g_nmancano; i++) printf(" %s", g_mancano[i]);
            printf("\n    netupdate -check -yesall le installa (o -install:<nome>).\n");
        }
    }

    if (k.cambiati + k.verif + k.scon + k.nuovi == 0) {
        printf("\nNiente da fare");
        if (k.config) printf(" (a parte la configurazione, che e' tua)");
        printf(".\n");
        remove(ERR_FILE);
        if (g_nuovo && g_daregistrare) {
            printf("\nScrivo nel registro le build nuove di %d applicazion%s.\n\n",
                   g_daregistrare, g_daregistrare == 1 ? "e" : "i");
            comando_registro_crea(TMPDIR);
        }
        /* (0.057) the menu even with nothing to download: the old .txt
         * becomes the .cfg, the packages' entries are put back (the .253 on
         * 1/12/2026: Exbird missing from a .cfg brought by 0.055) */
        menu_converti();
        menu_allinea(cat);
        serie_segna();
        if (schede_guarda(&c, ele, SCHEDE_AGISCI) > 0) comando_registro_crea(TMPDIR);
        verifiche_esegui(&c, ver, NULL, 0, 0);
        return 0;
    }

    /* ! «MANCA» E «E' DIVERSO» NON SONO LA STESSA COSA, e si chiedono a parte.
     * Un file che non c'e' puo' essere un componente che chi ha installato NON
     * HA VOLUTO — install chiede quali directory copiare — e riportarlo dentro
     * con la scusa dell'aggiornamento vuol dire riempire una macchina di roba
     * a cui il suo padrone aveva gia' detto di no. */
    if (senza_chiedere) {
        fai_cambiati = (k.cambiati + k.verif + k.scon > 0);
        fai_nuovi    = (senza_chiedere == 2 && k.nuovi > 0);
        printf("\n  %s: aggiorno i file cambiati%s, senza chiedere.\n",
               senza_chiedere == 2 ? "-yesall" : "-yes",
               senza_chiedere == 2 ? (g_nuovo ? " e installo le dipendenze nuove"
                                              : " e installo quelli che mancano")
                                   : "; quelli mai installati restano fuori");
    } else {
    fai_cambiati = (k.cambiati + k.verif + k.scon > 0)
        ? chiedi_si("Aggiorno i file cambiati?", 1) : 0;
    fai_nuovi = 0;
    if (k.nuovi > 0) {
        printf("\n  I %ld file mai installati possono essere componenti che\n", k.nuovi);
        printf("  chi ha installato non ha voluto (doc, applicazioni grafiche,\n");
        printf("  font). Aggiornare non vuol dire aggiungerli.\n");
        fai_nuovi = chiedi_si("Installo anche quelli?", 0);
    }
    }
    if (!fai_cambiati && !fai_nuovi) {
        printf("\nNon ho toccato niente.\n");
        if (schede_guarda(&c, ele, SCHEDE_AGISCI) > 0) comando_registro_crea(TMPDIR);
        verifiche_esegui(&c, ver, NULL, 0, 0);
        return 0;
    }

    /* --- 4. i .old del giro precedente ------------------------------------ */
    {
        long tolti = pulisci_vecchi();

        if (tolti > 0) printf("\n  tolti %ld file .old del giro precedente\n", tolti);
    }

    /* =====================================================================
     * --- 5. si scarica, si verifica, si sostituisce -----------------------
     *
     * ! DUE PASSATE, E L'ORDINE E' LA PARTE IMPORTANTE. Prima le librerie
     * condivise, poi tutto il resto: il perche' sta per esteso sopra
     * e_libreria(). In due parole, una macchina con la libc NUOVA e i binari
     * VECCHI funziona; una con i binari nuovi e la libc vecchia non accende
     * nemmeno un comando.
     * ===================================================================== */
    printf("\nScarico\n");

    for (giro = 0; giro < 2; giro++) {
        long falliti_prima = falliti;

        f = fopen(ele, "r");
        if (f == NULL) { printf("netupdate: %s sparito\n", ele); return 1; }

        while (fgets(riga, sizeof(riga), f) != NULL) {
            char *p, *impronta, *pac;
            long  byte;
            int   v;

            if (!riga_elenco(riga, &p, &byte, &impronta, &pac)) continue;

            /* Giro 0: solo le librerie. Giro 1: tutto il resto. */
            if (giro == 0 && !e_libreria(p)) continue;
            if (giro == 1 &&  e_libreria(p)) continue;

            /* =================================================================
             * ! PER LE LIBRERIE NON CI SI FIDA DEL REGISTRO: SI GUARDA IL FILE.
             *
             * `verdetto()` risponde leggendo /boot/netupdate.reg, cioe' quel che
             * questa macchina CREDE di avere. Se quel registro e' vecchio,
             * incompleto, o e' stato scritto quando un aggiornamento si e'
             * interrotto, una libreria sbagliata risulta «uguale» e non viene
             * toccata — e i programmi nuovi che la chiamano non partono.
             *
             * ! E' SUCCESSO DUE VOLTE IN UN GIORNO, sulla stessa macchina: prima
             * con lib/libc.so, poi con exwin/lib/exhttp.so. La seconda ha
             * ucciso proprio netupdate, che quella libreria la usa: «exhttp: la
             * libreria condivisa non esporta un nome che serve a questo
             * programma», e da li' la macchina non poteva piu' aggiornarsi da
             * sola.
             *
             * Qui l'impronta si RICALCOLA sui byte che stanno sul disco. Costa
             * la lettura di qualche centinaio di kilobyte — le librerie sono
             * poche e piccole — e in cambio toglie di mezzo l'unico caso in cui
             * un aggiornamento puo' lasciare una macchina che non si aggiorna
             * piu'. Sui file normali il registro va benissimo: quelli, se
             * restano indietro, non impediscono di riprovare.
             * ================================================================= */
            if (giro == 0) {
                char esa[72], assoluto[PERC_MAX];

                unisci(assoluto, sizeof(assoluto), "/", p);

                /* a library of a package this machine does not have stays out,
                 * like the package (until 0.042 the ld scripts libFLAC.so,
                 * libavcodec.so... arrived alone, without their .so.N) */
                if (!esiste(assoluto, NULL) && !file_dovuto(pac) && !fai_nuovi)
                    continue;

                if (impronta_locale(assoluto, esa) == 0 &&
                    strcasecmp(esa, impronta) == 0)
                    continue;                 /* quella sul disco e' gia' giusta */

                printf("  = %s: la controllo sui byte, non sul registro\n", p);

                switch (scarica_e_metti(&c, p, byte, impronta,
                                        &kernel_nuovo, &stage2_nuovo)) {
                case 0:  fatti++;   break;
                case 1:  saltati++; break;
                case 2:             break;
                default: falliti++; ritenta_metti(p, byte, impronta); break;
                }
                continue;
            }

            v = verdetto(p, impronta);
            if ((v == SCONOSCIUTO || v == DA_VERIFICARE) && disco_giusto(p, byte, impronta))
                v = UGUALE;

            if (v == UGUALE) continue;
            if (e_configurazione(p)) continue;      /* e' di questa macchina */
            if (v == MAI_INSTALLATO && !file_dovuto(pac) && !fai_nuovi) continue;
            if ((v != MAI_INSTALLATO || file_dovuto(pac)) && !fai_cambiati) continue;

            switch (scarica_e_metti(&c, p, byte, impronta,
                                    &kernel_nuovo, &stage2_nuovo)) {
            case 0:  fatti++;   break;
            case 1:  saltati++; break;
            case 2:             break;    /* messo da parte: e' dell'avvio */
            default: falliti++; ritenta_metti(p, byte, impronta); break;
            }
        }
        fclose(f);

        /* =================================================================
         * ! SE UNA LIBRERIA NON E' ARRIVATA, QUI CI SI FERMA — e questa
         * riga e' tutta la correzione del 15 settembre 2026.
         *
         * Andare avanti vorrebbe dire installare binari costruiti contro una
         * libreria che su questo disco non c'e': ognuno di loro, al primo
         * avvio, direbbe «la libreria condivisa non ha la funzione ...» e la
         * macchina non avrebbe piu' un comando per rimediare. Fermarsi adesso
         * invece la lascia esattamente com'era: vecchia e viva.
         * ================================================================= */
        if (giro == 0 && falliti > falliti_prima)
            falliti -= ritenta(&c, !senza_chiedere, &fatti, &saltati,
                               &kernel_nuovo, &stage2_nuovo);
        if (giro == 0 && falliti > falliti_prima) {
            printf("\n! UNA LIBRERIA DI SISTEMA NON E' ARRIVATA, e mi fermo qui.\n\n");
            printf("  Non ho toccato nessun programma: la macchina resta com'era,\n");
            printf("  con la libreria di prima e i programmi di prima, e funziona.\n");
            printf("  Installarli senza la libreria nuova vorrebbe dire una\n");
            printf("  macchina in cui non parte piu' nessun comando.\n\n");
            printf("  Riprova quando la rete e' a posto: `netupdate -check`.\n");
            return 1;
        }
    }

    falliti -= ritenta(&c, !senza_chiedere, &fatti, &saltati,
                       &kernel_nuovo, &stage2_nuovo);
    errori_scrivi();

    /* --- 6. l'avvio, per ultimo ------------------------------------------- */
    if (kernel_nuovo || stage2_nuovo) {
        if (fase_avvio(kernel_nuovo, stage2_nuovo) == 0) fatti += kernel_nuovo + stage2_nuovo;
        else {
            falliti += kernel_nuovo + stage2_nuovo;
            kernel_nuovo = stage2_nuovo = 0;
            avvio_guasto = 1;
        }
    } else if (g_rdboot_nuovo) {
        /* rdboot.lz4 e' gia' contato tra i fatti: qui solo la mappa. */
        if (fase_avvio(0, 0) != 0) { falliti++; avvio_guasto = 1; }
    }
    if (avvio_guasto) avvio_sospeso_segna();

    /* --- 6b. the machine's cards (0.061, voce 157): their drivers come
     * after the files, so that a driver fetched here is the new one --- */
    fatti += schede_guarda(&c, ele, SCHEDE_AGISCI);

    /* --- 7. il registro dice la verita' di adesso ------------------------- */
    printf("\n%ld file aggiornati", fatti);
    if (falliti) printf(", %ld non riusciti", falliti);
    if (saltati) printf(", %ld saltati perche' troppo grossi", saltati);
    printf(".\n");

    if (fatti > 0 || (g_nuovo && g_daregistrare)) {
        printf("\nRiscrivo il registro, che adesso deve dire un'altra cosa.\n\n");
        comando_registro_crea(TMPDIR);
    }
    menu_converti();
    menu_ricupera();
    menu_allinea(cat);

    /* (0.044) the checks after the files, before the last word: what they
     * say about a reboot belongs with "IL KERNEL E' CAMBIATO" below */
    if (fatti > 0) registro_carica();
    if (falliti == 0 && !avvio_guasto) serie_segna();
    verifiche_esegui(&c, ver, NULL, 0, kernel_nuovo || stage2_nuovo);

    /* ! THIS LINE SAID "IL KERNEL E' CAMBIATO" EVEN WHEN THE MAP HAD FAILED, and
     * after that a reboot may not start at all. */
    if (avvio_guasto)
        printf("\n! L'AVVIO NON E' STATO AGGIORNATO: NON RIAVVIARE ancora. Il sistema di\n"
               "  base puo' essere cambiato sotto la mappa vecchia: netupdate -avvio\n"
               "  (o il prossimo netupdate -check) la riscrive.\n");
    else if (kernel_nuovo || stage2_nuovo)
        printf("\n! IL KERNEL E' CAMBIATO: riavvia. Quello di prima e' in\n"
               "  /boot/kernel.bin.old, e il settore di avvio punta al nuovo.\n");
    else if (g_rdboot_nuovo)
        printf("\n! IL SISTEMA DI BASE E' CAMBIATO: vale dal prossimo riavvio.\n");
    else if (fatti > 0)
        printf("\n! I programmi gia' in esecuzione stanno ancora usando i file\n"
               "  di prima, che sono li' col nome .old. Riavvia quando puoi:\n"
               "  il prossimo -check li togliera'.\n");
    return 0;
}



/* -verifica, -verifica:<pacchetto> (0.044): the checks alone, nothing
 * updated. See verifiche_esegui. */
static int comando_verifica(const char *solo)
{
    Config c;
    char   ver[PERC_MAX], cat[PERC_MAX], ele[PERC_MAX];
    char   versione[16], data[40], h[72];
    const char *quali[1];
    int    r;

    if (manifesto(&c, ver, cat, ele, versione, data) != 0) return 1;
    if (registro_carica() < 0) printf("  (nessun registro: solo la verifica di sistema)\n");
    if (chiave_da_file(ver, "verifiche", h, sizeof(h)) != 0) {
        printf("\nIl server non pubblica verifiche (versione.txt non dice\n"
               "\"verifiche\"): e' fatto da un mknetinst piu' vecchio.\n");
        return 0;
    }
    quali[0] = solo;
    r = verifiche_esegui(&c, ver, quali, solo ? 1 : 0, 0);
    if (r == 0) printf("\nTutto a posto.\n");
    return r == 0 ? 0 : 1;
}

/* -----------------------------------------------------------------------------
 * -check:guarda — dimmi cosa cambierebbe, e non toccare niente
 *
 * ! ESISTE PERCHE' «GUARDARE» E' UNA DOMANDA LEGITTIMA. Chi amministra una
 * macchina vuole poter sapere cosa arriverebbe prima di decidere quando farlo
 * arrivare — magari non adesso, magari non da questa console. Con il solo
 * `-check` l'unico modo di saperlo e' arrivare alla domanda e rispondere no,
 * che funziona ma obbliga a fidarsi di aver risposto giusto.
 * --------------------------------------------------------------------------- */
static int comando_check_guarda(void)
{
    Config c;
    Conti  k;
    char   ver[PERC_MAX], cat[PERC_MAX], ele[PERC_MAX];
    char   versione[16], data[40];

    if (guarda(&c, ver, cat, ele, versione, data, &k) != 0) return 1;
    schede_guarda(&c, ele, SCHEDE_GUARDA);

    printf("\n");
    if (k.cambiati + k.verif + k.scon + k.nuovi == 0)
        printf("Niente da fare, e non ho toccato niente comunque.\n");
    else
        printf("Non ho toccato niente: per farlo, `netupdate -check`.\n");
    return 0;
}

/* =============================================================================
 * -auto — l'occhiata all'avvio, quella che nessuno ha chiesto
 *
 * La esegue /boot/avvio.sh a ogni accensione, subito dopo la rete. Fa qualcosa
 * SOLO se il file di configurazione dice `automatico = si`.
 *
 * ! TRE REGOLE, E SONO TUTTE E TRE «NON DISTURBARE».
 *
 *   TACE SE NON HA NOVITA'. Un programma che a ogni accensione dice «tutto a
 *   posto» insegna a non leggere quella riga, e il giorno che ne scrive
 *   un'altra non la vede nessuno.
 *
 *   TACE SE NON PUO' GUARDARE. Nessuna configurazione, rete spenta, server
 *   irraggiungibile, /boot in sola lettura: sono tutte condizioni NORMALI a
 *   un avvio, e nessuna e' un guaio da annunciare. Chi vuole la diagnosi
 *   lancia `-check` a mano, ed e' li' che netupdate racconta tutto.
 *
 *   NON TIENE FERMA LA MACCHINA. Cinque secondi di scadenza sul giro di rete:
 *   un server che non risponde non deve costare il timeout del TCP a ogni
 *   accensione. E' esattamente il motivo per cui la gente spegne gli
 *   aggiornamenti automatici.
 *
 * ! E NON INSTALLA NIENTE DA SOLO. Dice che c'e' qualcosa e come guardarlo.
 * Scaricare e sostituire file su una macchina il cui padrone non ha chiesto
 * niente — e magari non e' nemmeno davanti — e' una decisione che questo
 * programma non ha titolo di prendere.
 * ============================================================================= */
static int comando_auto(void)
{
    Config c;
    Conti  k;
    char   ver[PERC_MAX], cat[PERC_MAX], ele[PERC_MAX];
    char   versione[16], data[40];
    long   da_fare;

    if (!config_leggi(&c) || !c.automatico) return 0;   /* zitto, e basta */

    g_zitto   = 1;
    g_scadenza = clock() + 5 * CLOCKS_PER_SEC;
    exhttp_attesa(respiro, NULL);

    if (guarda(&c, ver, cat, ele, versione, data, &k) != 0) return 0;

    da_fare = k.cambiati + k.verif + k.scon;
    if (da_fare == 0 && k.nuovi == 0) return 0;

    /* L'unica riga che questo comando ha il diritto di stampare. */
    printf("netupdate: sul server c'e' qualcosa di nuovo");
    if (da_fare) printf(" (%ld file da aggiornare", da_fare);
    if (da_fare && k.nuovi) printf(", %ld mai installati)", k.nuovi);
    else if (da_fare)       printf(")");
    else                    printf(" (%ld file mai installati)", k.nuovi);
    printf(". Guarda con `netupdate -check`.\n");
    return 0;
}


/* =============================================================================
 * gzip E tar — DUE LETTORI PICCOLI SOPRA UNA COSA CHE GIA' FUNZIONA
 *
 * Un'applicazione e' una directory, e scaricarne i file uno per uno vuol dire
 * un giro di rete per ognuno. Con un archivio se ne fa uno solo.
 *
 * ! E IL PEZZO DIFFICILE C'ERA GIA'. lib/eximg/inflate.c fa DEFLATE (RFC 1951)
 * ed e' in uso da mesi: lo usano PNG, GIF e i font. gzip e' un'intestazione di
 * dieci byte, un flusso DEFLATE e otto byte in coda (CRC32 e ISIZE); tar e'
 * un'intestazione di 512 byte per file, scritta in ottale ASCII. Quindi qui
 * non si e' portato dentro zlib: si sono scritti due lettori piccoli sopra una
 * cosa che gia' funzionava, e nessun sorgente esterno e' entrato nel sistema.
 *
 * ! STANNO IN QUESTO PROGRAMMA E NON IN UNA LIBRERIA, per adesso: l'unico che
 * li usa e' netupdate. Il giorno che serviranno a un secondo — un comando
 * `tar` per aprire i sorgenti di qualcun altro e' il candidato ovvio — si
 * spostano, e quello e' il momento giusto per farlo: una libreria con un solo
 * utente e' una libreria di cui non si conosce ancora la forma.
 *
 * ! LA MEMORIA E' IL LIMITE, ED E' DICHIARATA PRIMA. inflate() vuole il buffer
 * d'uscita INTERO dal chiamante e non fa streaming (lib/eximg/inflate.h, ed e'
 * voluto: su EX-OS free() non restituisce niente al sistema). Quindi un
 * archivio si apre TUTTO IN MEMORIA, e il catalogo dice quanto occupa aperto
 * — `arcsrotolato` — proprio perche' si possa decidere PRIMA di scaricarlo.
 * ============================================================================= */
/* CRC32 di gzip (polinomio 0xEDB88320), a bit e senza tabella: la tabella
 * sarebbe un kilobyte per far risparmiare qualche decimo di secondo su un
 * archivio che si scarica in molto di piu'. */
static unsigned long crc32_gz(const unsigned char *d, long n)
{
    unsigned long c = 0xFFFFFFFFul;
    long i;
    int  k;

    for (i = 0; i < n; i++) {
        c ^= d[i];
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320ul & (unsigned long)(-(long)(c & 1)));
    }
    return c ^ 0xFFFFFFFFul;
}

static unsigned long quattro_byte(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* Apre un gzip. Alloca il buffer d'uscita e lo mette in *fuori: chi chiama non
 * lo libera, perche' questo programma finisce subito dopo — e su EX-OS free()
 * non restituirebbe comunque niente al sistema.
 *
 * Rende 0, oppure -1 dicendo perche'. */
static int gzip_apri(const unsigned char *d, long n,
                     unsigned char **fuori, long *quanti)
{
    long          i = 10;
    unsigned long isize, crc_letto, crc_fatto;
    unsigned int  prodotti = 0;
    unsigned char flg;

    if (n < 20 || d[0] != 0x1f || d[1] != 0x8b) {
        printf("  ! non e' un gzip (i primi due byte non tornano)\n");
        return -1;
    }
    if (d[2] != 8) {
        printf("  ! gzip con metodo %d: so leggere solo DEFLATE\n", d[2]);
        return -1;
    }
    flg = d[3];

    if (flg & 0x04) {                       /* FEXTRA */
        if (i + 2 > n) return -1;
        i += 2 + (long)d[i] + ((long)d[i+1] << 8);
    }
    if (flg & 0x08) while (i < n && d[i++] != 0) { }    /* FNAME    */
    if (flg & 0x10) while (i < n && d[i++] != 0) { }    /* FCOMMENT */
    if (flg & 0x02) i += 2;                             /* FHCRC    */
    if (i >= n - 8) {
        printf("  ! gzip troncato: l'intestazione si mangia tutto\n");
        return -1;
    }

    /* ! LA MISURA STA IN CODA, ED E' L'UNICA CHE C'E'. Gli ultimi quattro byte
     * sono ISIZE, la dimensione da aperto: senza, non si saprebbe quanto
     * allocare, e inflate() non sa dirlo prima di provarci. */
    isize     = quattro_byte(d + n - 4);
    crc_letto = quattro_byte(d + n - 8);

    if (isize == 0 || isize > 64ul * 1024 * 1024) {
        printf("  ! l'archivio dice di occupare %lu byte aperto: non ci credo\n",
               isize);
        return -1;
    }

    *fuori = (unsigned char *)malloc((size_t)isize);
    if (*fuori == NULL) {
        printf("  ! non c'e' memoria per aprirlo (%lu byte)\n", isize);
        return -1;
    }

    if (inflate(d + i, (unsigned int)(n - i - 8), *fuori,
                (unsigned int)isize, &prodotti) != 0) {
        printf("  ! l'archivio non si apre: DEFLATE si e' fermato\n");
        return -1;
    }
    if ((unsigned long)prodotti != isize) {
        printf("  ! aperto ne da' %u e ne dichiara %lu: non e' intero\n",
               prodotti, isize);
        return -1;
    }

    crc_fatto = crc32_gz(*fuori, (long)isize);
    if (crc_fatto != crc_letto) {
        printf("  ! il CRC32 non torna: l'archivio e' rovinato\n");
        return -1;
    }

    *quanti = (long)isize;
    return 0;
}

/* -----------------------------------------------------------------------------
 * tar: intestazioni da 512 byte in ottale ASCII
 * --------------------------------------------------------------------------- */
#define TAR_BLOCCO 512

static long ottale(const unsigned char *p, int max)
{
    long v = 0;
    int  i;

    for (i = 0; i < max && (p[i] == ' ' || p[i] == '0'); i++) { }
    for (; i < max && p[i] >= '0' && p[i] <= '7'; i++) v = v * 8 + (p[i] - '0');
    return v;
}

/* La somma di controllo dell'intestazione: tutti i 512 byte, con il campo
 * della somma contato come otto spazi. E' l'unica verifica che il formato
 * offra, e costa otto righe: si fa. */
static int tar_somma_torna(const unsigned char *h)
{
    long somma = 0, dichiarata = ottale(h + 148, 8);
    int  i;

    for (i = 0; i < TAR_BLOCCO; i++)
        somma += (i >= 148 && i < 156) ? ' ' : h[i];
    return somma == dichiarata;
}

/* Scorre l'archivio aperto e mette ogni file al suo posto. Rende quanti ne ha
 * messi; conta a parte quelli che non ce l'hanno fatta. */
static long tar_estrai(unsigned char *d, long n, long *falliti)
{
    char dest[PERC_MAX], temp[PERC_MAX];
    long i = 0, messi = 0;

    while (i + TAR_BLOCCO <= n) {
        const unsigned char *h = d + i;
        long  dim;
        int   tipo;
        char  nome[256];

        if (h[0] == 0) break;               /* i blocchi di zeri: e' finita */

        if (!tar_somma_torna(h)) {
            printf("  ! l'intestazione a %ld non ha la somma giusta: mi fermo\n", i);
            (*falliti)++;
            return messi;
        }

        /* ustar: il nome puo' essere spezzato in `prefix` e `name`. */
        nome[0] = '\0';
        if (h[345] != 0) {
            copia_str(nome, (const char *)h + 345, 156 > (int)sizeof(nome) ?
                      (int)sizeof(nome) : 156);
            if (nome[0]) strcat(nome, "/");
        }
        {
            char corto[101];

            copia_str(corto, (const char *)h + 0, 101);
            if ((int)strlen(nome) + (int)strlen(corto) < (int)sizeof(nome))
                strcat(nome, corto);
        }

        dim  = ottale(h + 124, 12);
        tipo = h[156];
        i   += TAR_BLOCCO;

        if (tipo == '5') {                  /* una directory */
            unisci(dest, sizeof(dest), "/", nome);
            mkdir(dest, 0755);
            continue;
        }
        if (tipo != '0' && tipo != '\0') {
            /* Collegamenti, dispositivi, roba di GNU: l'albero pubblicato non
             * ne contiene, e installare cio' che non si e' capito e' peggio
             * che saltarlo dicendolo. */
            printf("  - %s: tipo '%c', saltato\n", nome, tipo ? tipo : '?');
            i += (dim + TAR_BLOCCO - 1) / TAR_BLOCCO * TAR_BLOCCO;
            continue;
        }
        if (i + dim > n) {
            printf("  ! %s: l'archivio finisce prima del file\n", nome);
            (*falliti)++;
            return messi;
        }

        unisci(dest, sizeof(dest), "/", nome);
        crea_strada(dest);
        snprintf(temp, sizeof(temp), "%s.new", dest);

        if (scrivi_file(temp, d + i, dim) != 0) {
            printf("  ! %s: non riesco a scriverlo (%s)\n", temp, strerror(errno));
            (*falliti)++;
        } else if (sostituisci(dest, temp) != 0) {
            (*falliti)++;
        } else {
            printf("  + %s (%ld byte)\n", nome, dim);
            messi++;
        }

        i += (dim + TAR_BLOCCO - 1) / TAR_BLOCCO * TAR_BLOCCO;
    }
    return messi;
}

/* =============================================================================
 * -install e -remove — UNA APPLICAZIONE PER VOLTA, CON CIO' CHE LE SERVE
 *
 * ! LE DIPENDENZE SI CHIUDONO IN CATENA, NON A UN PASSO. Se fbsrc vuole build
 * e build vuole base, chiedere fbsrc vuol dire prendere tutt'e tre: fermarsi
 * al primo livello installerebbe qualcosa che non parte, e la scoperta
 * arriverebbe alla prima esecuzione invece che adesso.
 *
 * ! E ALLA RIMOZIONE SI GUARDA DALL'ALTRA PARTE: non «da cosa dipende questo»
 * ma «chi dipende da questo». Sono due domande diverse sullo stesso grafo, e
 * confonderle vuol dire o portarsi via una libreria che serve a qualcun altro,
 * o lasciare in giro roba che non serve piu' a nessuno.
 *
 * ! -remove NON TOCCA LA RETE. Tutto quel che gli serve — chi possiede cosa,
 * chi dipende da chi — sta nel registro, ed e' la ragione per cui il registro
 * si porta dentro le `vuole` invece di andarsele a rileggere dal catalogo.
 * Una macchina scollegata deve poter disinstallare.
 * ============================================================================= */

/* Mette in `fuori` l'id e tutto cio' che vuole, in catena. Rende quanti.
 * L'ordine e' quello in cui vanno installati: le dipendenze prima. */
static int catena_vuole(Pacchetto *v, int n, const char *id,
                        char fuori[][ID_MAX], int max)
{
    int quanti = 0, i, k, giro;

    copia_str(fuori[quanti++], id, ID_MAX);

    /* Si passa e ripassa finche' non si aggiunge piu' niente: la catena e'
     * corta (una manciata di pacchetti) e cosi' non serve la ricorsione, che
     * su un catalogo scritto male sarebbe infinita. Un ciclo fra due `vuole`
     * qui non e' un guaio: si fermano tutt'e due dentro l'elenco. */
    for (giro = 0; giro <= n; giro++) {
        int aggiunti = 0;

        for (i = 0; i < quanti; i++) {
            Pacchetto *p = cerca(v, n, fuori[i]);

            if (p == NULL) continue;
            for (k = 0; k < p->n_vuole; k++) {
                int j, c_e = 0;

                for (j = 0; j < quanti; j++)
                    if (strcmp(fuori[j], p->vuole[k]) == 0) { c_e = 1; break; }
                if (c_e) continue;
                if (quanti >= max) return quanti;
                copia_str(fuori[quanti++], p->vuole[k], ID_MAX);
                aggiunti++;
            }
        }
        if (!aggiunti) break;
    }

    /* Le dipendenze prima: si rovescia, perche' sono state aggiunte dopo. */
    for (i = 0; i < quanti / 2; i++) {
        char t[ID_MAX];

        copia_str(t, fuori[i], ID_MAX);
        copia_str(fuori[i], fuori[quanti - 1 - i], ID_MAX);
        copia_str(fuori[quanti - 1 - i], t, ID_MAX);
    }
    return quanti;
}

static int fra(char elenco[][ID_MAX], int n, const char *id)
{
    int i;

    for (i = 0; i < n; i++)
        if (strcmp(elenco[i], id) == 0) return 1;
    return 0;
}

/* -----------------------------------------------------------------------------
 * -install:list — cosa c'e' sul server, e cosa c'e' gia' qui
 * --------------------------------------------------------------------------- */
/* ! -p, UNA PAGINA PER VOLTA (3 November 2026, netupdate 0.041). The list
 * has grown past one screen and ran off the top. The same pause as `ls -p`:
 * a line read, not a key (see bin/ls/ls.c), the pause BEFORE a line so that
 * the last page does not ask to continue with nothing, the height of the
 * terminal from the pty (80x25 outside one). */
static int g_pag_si, g_pag_righe, g_pag_alt = 25, g_pag_basta;

static void pagina_inizia(int si)
{
    int m = pty_ctl(0, PTY_CTL_LEGGI_MISURA, 0);

    g_pag_si = si;
    g_pag_righe = 0;
    g_pag_basta = 0;
    if (m > 0 && (m >> 16) >= 4) g_pag_alt = (int)((unsigned)m >> 16);
}

/* Before printing a line: 0 = print it, 1 = the user said q. */
static int pagina_riga(void)
{
    char r[16];
    int  n;

    if (!g_pag_si || g_pag_basta) return g_pag_basta;
    if (g_pag_righe < g_pag_alt - 2) { g_pag_righe++; return 0; }
    printf("-- Invio per continuare, q per smettere --");
    fflush(stdout);
    n = (int)read(0, r, sizeof(r) - 1);
    if (n < 0) n = 0;
    r[n] = '\0';
    if (r[0] == 'q' || r[0] == 'Q') { g_pag_basta = 1; return 1; }
    g_pag_righe = 1;
    return 0;
}

/* -tab: one line per package, fields separated by a TAB, for expackage:
 *
 *     PKG <id> <0|1 installed> <MB> <0|1 sempre> <vuole,vuole|-> <nome> <dice|->
 *
 * Only the lines that begin with "PKG\t" are the list: what manifesto()
 * prints before them (the server, the version) is ignored by whoever reads.
 * The last line is "FINE\t<n>" so that a list cut short is not taken for a
 * short list. */
/* (0.050) installed, and the server has a newer build of it */
static int aggiornabile(const Pacchetto *server, const Pacchetto *qui)
{
    if (qui == NULL || !server->build[0]) return 0;
    return !qui->build[0] || build_cmp(server->build, qui->build) > 0;
}

/* ! THE NEW COLUMNS GO AT THE END (0.050): ExPackage before 0.050 reads the
 * first eight and ignores the rest. */
static void riga_tab(const Pacchetto *p, const Pacchetto *qui)
{
    int k;

    printf("PKG\t%s\t%d\t%ld\t%d\t", p->id, qui != NULL, p->mbyte, p->sempre);
    if (p->n_vuole == 0) printf("-");
    for (k = 0; k < p->n_vuole; k++) printf("%s%s", k ? "," : "", p->vuole[k]);
    printf("\t%s\t%s\t%s\t%s\t%d\t%s\t%d\n", p->nome, p->dice[0] ? p->dice : "-",
           p->versione[0] ? p->versione : "-", p->build[0] ? p->build : "-",
           aggiornabile(p, qui), qui && qui->versione[0] ? qui->versione : "-", p->grafica);
}

static int comando_install_list(const char *pezzo, int pagine, int tab)
{
    Config    c;
    Pacchetto *v = NULL, *r = NULL;
    char      ver[PERC_MAX], cat[PERC_MAX], ele[PERC_MAX];
    char      versione[16], data[40];
    int       n, nr, i, mostrati = 0;

    if (manifesto(&c, ver, cat, ele, versione, data) != 0) return 1;

    n = blocchi_leggi(cat, &v);
    if (n <= 0) {
        printf("  ! il catalogo non nomina nessun pacchetto.\n");
        return 1;
    }
    nr = blocchi_leggi(REG, &r);
    if (nr < 0) nr = 0;

    if (tab) {
        for (i = 0; i < n; i++) riga_tab(&v[i], cerca(r, nr, v[i].id));
        printf("FINE\t%d\n", n);
        return 0;
    }

    pagina_inizia(pagine);
    pagina_riga();
    printf("\n");
    pagina_riga();
    printf("  %-12s %-12s %5s  %s\n", "PACCHETTO", "STATO", "MB", "COS'E'");
    for (i = 0; i < n; i++) {
        Pacchetto *q = cerca(r, nr, v[i].id);

        if (pezzo != NULL && pezzo[0] != '\0' &&
            strstr(v[i].id, pezzo) == NULL && strstr(v[i].nome, pezzo) == NULL)
            continue;
        mostrati++;
        if (pagina_riga()) continue;
        printf("  %-12s %-12s %5ld  %s%s%s\n", v[i].id,
               aggiornabile(&v[i], q) ? "aggiornabile" : q ? "installato" : "no",
               v[i].mbyte, v[i].nome, v[i].versione[0] ? " " : "", v[i].versione);
        if (v[i].dice[0] && !pagina_riga())
            printf("  %-12s %-11s %5s  %s\n", "", "", "", v[i].dice);
    }

    if (mostrati == 0) {
        printf("  (nessuno: \"%s\" non compare in nessun nome)\n",
               pezzo ? pezzo : "");
        return 1;
    }
    if (g_pag_basta) return 0;
    printf("\n  %d pacchett%s. Per installarne uno:  netupdate -install:<nome>\n",
           mostrati, mostrati == 1 ? "o" : "i");
    printf("  E i sorgenti del sistema:            netupdate -install:sourcecode\n");
    if (!pagine) printf("  Una pagina per volta:                netupdate -list -p\n");
    return 0;
}

/* -----------------------------------------------------------------------------
 * Un pacchetto in un giro solo, quando si puo'.
 *
 * Rende 1 se il pacchetto e' stato messo a posto dall'archivio, 0 se
 * l'archivio non c'e' o non ci sta (e allora si va file per file), -1 se
 * l'archivio c'era e non ha funzionato — e anche in quel caso si ripiega,
 * perche' un pacchetto a meta' e' peggio di un giro di rete in piu'.
 *
 * ! L'IMPRONTA SI CONTROLLA PRIMA DI APRIRLO, non dopo. Aprire un archivio
 * vuol dire allocare quanto dice lui e fidarsi delle sue intestazioni: se i
 * byte non sono quelli che il catalogo dichiara, non c'e' motivo di guardarci
 * dentro. E l'impronta dell'archivio vale per TUTTI i file che contiene: e' il
 * modo in cui il giro solo mantiene la stessa promessa del file per file.
 * --------------------------------------------------------------------------- */
static int prova_archivio(Config *c, Pacchetto *q, long *fatti, long *falliti)
{
    unsigned char *aperto = NULL;
    char           url[URL_MAX + CODA_MAX + 64];
    long           n, quanti = 0, messi, f_qui = 0;

    if (q == NULL || q->archivio[0] == '\0' || q->arcbyte <= 0) return 0;

    if (q->arcbyte > (long)BUF_MAX) {
        printf("  - %s: l'archivio e' %ld byte, piu' del tetto: vado file per file\n",
               q->id, q->arcbyte);
        return 0;
    }

    printf("  = %s: un archivio da %ld KB (%ld KB aperto), un giro solo\n",
           q->id, (q->arcbyte + 1023) / 1024, (q->arcsrotolato + 1023) / 1024);

    url_componi(url, sizeof(url), c, q->archivio);
    n = prendi(url);
    if (n < 0) return -1;

    if (q->arcimpronta[0] && !impronta_e(g_buf, n, q->arcimpronta)) {
        printf("  ! l'archivio non ha l'impronta che il catalogo dichiara.\n");
        return -1;
    }

    if (gzip_apri(g_buf, n, &aperto, &quanti) != 0) return -1;

    messi = tar_estrai(aperto, quanti, &f_qui);
    *fatti   += messi;
    *falliti += f_qui;

    if (f_qui > 0) {
        printf("  ! %ld file dell'archivio non sono andati a posto.\n", f_qui);
        return -1;
    }
    return 1;
}

/* =============================================================================
 * -install:sourcecode — I SORGENTI DEL SISTEMA (21 ottobre 2026)
 *
 * Stanno in un terzo repository accanto ai due dei binari: .../netinst,
 * .../netinst_64 e .../netinst_src. Lo fa `make netinst-src`
 * (tools/mknetinstsrc.sh): un archivio solo, git archive di cio' che va su
 * GitHub, per tutt'e due le architetture. Qui si scarica, si controlla e si
 * apre in /src/exos-<versione>.
 *
 * ! NON E' UN PACCHETTO DEL CATALOGO, ED E' VOLUTO. Il catalogo e' di un
 * repository di binari, e un repository e' di UNA macchina: i sorgenti sono
 * gli stessi per le due, e metterli in tutt'e due vorrebbe dire pubblicarli
 * due volte. E non entrano nel registro: -check non li deve aggiornare (chi
 * li ha scaricati ci lavora sopra), e una versione nuova va in una cartella
 * nuova accanto alla vecchia, che resta finche' non la toglie chi l'ha voluta.
 *
 * ! SI APRE IN UNA CARTELLA D'APPOGGIO E POI SI SPOSTA. Un'estrazione caduta
 * a meta' (disco pieno, memoria) lasciata in /src/exos-<versione> sembrerebbe
 * un'installazione riuscita - e al giro dopo «ci sono gia'». Cosi' quel nome
 * c'e' solo quando dentro c'e' tutto.
 *
 * ! L'APRE /bin/tar, NON QUESTO PROGRAMMA. lib/extar sa gia' fare tutto
 * (pax, nomi lunghi, il bit di esecuzione), e compilarlo qui dentro vorrebbe
 * dire anche deflate.c, su un programma che sta sul dischetto della rete.
 * Come extar, tar apre l'archivio in memoria: compresso piu' aperto, oggi una
 * cinquantina di MB, e si dice prima.
 * ============================================================================= */
#define SRC_CODA  "_src"
#define SRC_DIR   "/src"
#define SRC_TAR   "/bin/tar"

/* ! SUL SERVER GLI ARCHIVI SI CHIAMANO .tar_gz (21 ottobre 2026). Un .gz
 * Altervista lo serve con Content-Encoding: gzip, e Cloudflare a chi non
 * chiede gzip - noi - lo manda DECOMPRESSO: l'impronta non torna mai.
 * tools/mknetinstsrc.sh e mknetinst.sh pubblicano «_gz» al posto di «.gz»;
 * qui, sul disco, il nome torna quello vero. tar lo apre dal contenuto, ma
 * chi guarda in /src deve vedere un .tar.gz. */
static void nome_sul_disco(char *p)
{
    gz_nome(p, 0);
}

static int comando_sorgenti(void)
{
    Config c;
    char   ver[PERC_MAX], ele[PERC_MAX], riga[RIGA_MAX];
    char   versione[16], data[40], arch[16], h_ele[72], commit[48], modifiche[8];
    char   cartella[PERC_MAX / 2], aperto_s[24], perc[PERC_MAX / 2], impronta[IMPR_MAX];
    char   dest[PERC_MAX], archivio[PERC_MAX], temp[PERC_MAX + 8], coda[CODA_MAX];
    char   appoggio[PERC_MAX], dentro[PERC_MAX], pidtxt[16];
    char  *av[6];
    long   byte = 0, aperto = 0, pezzo = 0;
    int    trovata = 0, pid, stato = 0;
    size_t l, k;
    FILE  *f;

    if (!config_leggi(&c)) {
        printf("netupdate: non so da dove aggiornare (%s non c'e').\n\n", CNF);
        printf("  Prima:  netupdate -set\n");
        return 1;
    }
    if (strcasecmp(c.tipo, "HTTP") != 0) {
        printf("netupdate: la configurazione dice %s, e oggi so fare solo HTTP.\n", c.tipo);
        return 1;
    }

    /* L'indirizzo dei sorgenti: quello di sempre, senza la coda della
     * macchina (config_leggi l'ha appena messa) e con «_src». */
    l = strlen(c.url);
    while (l > 0 && c.url[l - 1] == '/') c.url[--l] = '\0';
    k = strlen(NU_CODA);
    if (k > 0 && l >= k && strcmp(c.url + l - k, NU_CODA) == 0) c.url[l -= k] = '\0';
    if (l + strlen(SRC_CODA) >= sizeof(c.url)) {
        printf("netupdate: l'indirizzo e' troppo lungo.\n");
        return 1;
    }
    strcat(c.url, SRC_CODA);

    mkdir("/tmp", 0755);
    mkdir(TMPDIR, 0755);
    snprintf(ver, sizeof(ver), "%s/src-versione.txt", TMPDIR);
    snprintf(ele, sizeof(ele), "%s/src-elenco.txt",   TMPDIR);

    printf("Guardo http://%s\n\n", c.url);
    if (prendi_verifica_scrivi(&c, "versione.txt", NULL, ver) != 0) {
        printf("\n  Non ho potuto leggere versione.txt: il server forse non\n");
        printf("  pubblica i sorgenti (make netinst-src).\n");
        return 1;
    }
    if (radice_firmata(ver) != 0) return 1;
    if (chiave_da_file(ver, "versione", versione, sizeof(versione)) != 0 ||
        chiave_da_file(ver, "arch", arch, sizeof(arch)) != 0 ||
        strcmp(arch, "sorgenti") != 0) {
        printf("  ! http://%s non e' un repository di sorgenti\n", c.url);
        printf("    (versione.txt non dice \"arch = sorgenti\").\n");
        return 1;
    }
    if (chiave_da_file(ver, "elenco", h_ele, sizeof(h_ele)) != 0) {
        printf("  ! versione.txt non porta l'impronta di elenco.txt: mi fermo.\n");
        return 1;
    }
    if (prendi_verifica_scrivi(&c, "elenco.txt", h_ele, ele) != 0) return 1;

    if (chiave_da_file(ver, "data", data, sizeof(data)) != 0) copia_str(data, "?", sizeof(data));
    if (chiave_da_file(ver, "commit", commit, sizeof(commit)) != 0) copia_str(commit, "?", sizeof(commit));
    if (chiave_da_file(ver, "modifiche", modifiche, sizeof(modifiche)) != 0) modifiche[0] = '\0';
    if (chiave_da_file(ver, "aperto", aperto_s, sizeof(aperto_s)) == 0) aperto = atol(aperto_s);
    if (chiave_da_file(ver, "cartella", cartella, sizeof(cartella)) != 0)
        snprintf(cartella, sizeof(cartella), "src/exos-%s", versione);

    f = fopen(ele, "r");
    if (f == NULL) { printf("netupdate: %s sparito\n", ele); return 1; }
    while (!trovata && fgets(riga, sizeof(riga), f) != NULL) {
        char *fp, *imp, *pac;
        long  fb;

        if (!riga_elenco(riga, &fp, &fb, &imp, &pac)) continue;
        if (strcmp(pac, "sourcecode") != 0) continue;
        copia_str(perc, fp, sizeof(perc));
        copia_str(impronta, ripulisci(imp), sizeof(impronta));
        byte    = fb;
        pezzo   = g_riga_pezzo;
        trovata = 1;
    }
    fclose(f);

    /* ! I DUE PERCORSI DAL SERVER STANNO SOTTO /src, O NIENTE: sono nomi
     * scritti da altri, e uno con «..» scriverebbe dove vuole. */
    if (!trovata || byte <= 0 || strncmp(perc, "src/", 4) != 0 ||
        strncmp(cartella, "src/", 4) != 0 || strstr(perc, "..") || strstr(cartella, "..") ||
        strchr(cartella + 4, '/') != NULL) {
        printf("  ! elenco.txt non nomina un archivio di sorgenti sotto src/.\n");
        return 1;
    }

    unisci(dest, sizeof(dest), "/", cartella);
    unisci(archivio, sizeof(archivio), "/", perc);
    nome_sul_disco(archivio);       /* il server dice .tar_gz, qui .tar.gz */

    printf("  sorgenti di EX-OS %s del %s\n", versione, data);
    printf("  commit %s%s\n", commit,
           strcmp(modifiche, "si") == 0 ? " (piu' modifiche non ancora commesse)" : "");

    if (esiste(dest, NULL)) {
        printf("\nCi sono gia': %s.\n", dest);
        printf("Per riscaricarli, prima toglila:  rm -r %s\n", dest);
        return 0;
    }
    if (access(SRC_TAR, X_OK) != 0) {
        printf("\n  ! per aprirli serve %s, e qui non c'e'. Lo porta\n", SRC_TAR);
        printf("    netupdate -check -yesall (e' del sistema di base).\n");
        return 1;
    }

    printf("\n  %ld KB da scaricare, %ld MB aperti, in %s/\n",
           (byte + 1023) / 1024, (aperto + 1048575) / 1048576, dest);
    printf("  Per aprirlo, tar lo tiene in memoria: circa %ld MB.\n",
           (byte + aperto + 1048575) / 1048576);
    if (!g_si && !chiedi_si("Procedo?", 1)) {
        printf("\nNon ho toccato niente.\n");
        return 0;
    }

    /* --- lo scaricamento: come ogni altro file, con la ripresa ------------- */
    mkdir(SRC_DIR, 0755);
    crea_strada(archivio);
    snprintf(temp, sizeof(temp), "%s.new", archivio);
    snprintf(coda, sizeof(coda), "file/%s", perc);
    url_codifica(coda, sizeof(coda));
    printf("\nScarico\n");
    g_riga_pezzo = pezzo;
    if (scarica_come_va(&c, coda, temp, byte, impronta) != 0) return 1;
    remove(archivio);
    if (rename(temp, archivio) != 0) {
        printf("  ! %s: non riesco a rinominarlo (%s)\n", temp, strerror(errno));
        return 1;
    }
    printf("  + %s (%ld byte, impronta giusta)\n", archivio, byte);

    /* --- l'apertura, in disparte ------------------------------------------- */
    snprintf(pidtxt, sizeof(pidtxt), "%d", getpid());
    snprintf(appoggio, sizeof(appoggio), "%s/.apro-%s", SRC_DIR, pidtxt);
    if (mkdir(appoggio, 0755) != 0) {
        printf("  ! non riesco a creare %s (%s)\n", appoggio, strerror(errno));
        return 1;
    }
    printf("\nApro %s\n", archivio);
    av[0] = (char *)SRC_TAR;
    av[1] = (char *)"xf";
    av[2] = archivio;
    av[3] = (char *)"-C";
    av[4] = appoggio;
    av[5] = 0;
    pid = spawn(av[0], av);
    if (pid < 0) {
        printf("  ! %s non parte\n", SRC_TAR);
        return 1;
    }
    waitpid(pid, &stato, 0);

    snprintf(dentro, sizeof(dentro), "%s/%s", appoggio, cartella + 4);
    if (WEXITSTATUS(stato) != 0 || !esiste(dentro, NULL)) {
        printf("\n  ! tar non ha aperto tutto (uscita %d). Quel che e' uscito\n",
               WEXITSTATUS(stato));
        printf("    e' in %s; l'archivio resta in %s.\n", appoggio, archivio);
        printf("    Spazio sul disco o memoria? Per riprovare:\n");
        printf("        rm -r %s\n        netupdate -install:sourcecode\n", appoggio);
        return 1;
    }
    if (rename(dentro, dest) != 0) {
        printf("\n  ! aperti, ma non riesco a spostarli in %s (%s).\n", dest, strerror(errno));
        printf("    Sono in %s.\n", dentro);
        return 1;
    }
    rmdir(appoggio);
    remove(archivio);       /* aperto e spostato: non serve piu' */

    printf("\nI sorgenti di EX-OS %s sono in %s/\n", versione, dest);
    return 0;
}

/* -----------------------------------------------------------------------------
 * -install:<pacchetto> — l'app e tutto cio' che le serve
 * --------------------------------------------------------------------------- */
static int comando_install(const char *id)
{
    Config     c;
    Pacchetto *v = NULL, *r = NULL;
    Pacchetto *p;
    char       ver[PERC_MAX], cat[PERC_MAX], ele[PERC_MAX];
    char       versione[16], data[40], riga[RIGA_MAX];
    char     (*scelti)[ID_MAX], (*da_fare)[ID_MAX];
    FILE      *f;
    int        n, nr, i, nscelti, nda = 0, gia = 0;
    long       n_file = 0, byte = 0, troppo_grossi = 0;
    long       fatti = 0, falliti = 0, saltati = 0, gia_buoni = 0;
    int        kernel_nuovo = 0, stage2_nuovo = 0;

    /* Se ha un elenco suo, manifesto() lo prende perche' glielo si dice qui. */
    copia_str(g_anche, id, ID_MAX);
    if (manifesto(&c, ver, cat, ele, versione, data) != 0) return 1;

    n = blocchi_leggi(cat, &v);
    if (n <= 0) { printf("  ! il catalogo non nomina nessun pacchetto.\n"); return 1; }

    p = cerca(v, n, id);
    if (p == NULL) {
        printf("\nnetupdate: \"%s\" non c'e' nel catalogo di questo server.\n\n", id);
        printf("  Per vedere cosa c'e':  netupdate -install:list\n");
        return 1;
    }

    nr = blocchi_leggi(REG, &r);
    if (nr < 0) {
        printf("\n  Il registro non c'e': lo scrivo adesso, o non saprei cosa\n");
        printf("  hai gia'.\n\n");
        if (comando_registro_crea(TMPDIR) != 0) return 1;
        nr = blocchi_leggi(REG, &r);
        if (nr < 0) return 1;
    }

    /* --- la catena, e chi di quella catena c'e' gia' ---------------------- */
    /* a chain holds each package once, plus `vuole` naming nothing */
    {
        int quanti = 1;

        for (i = 0; i < n; i++) quanti += 1 + v[i].n_vuole;
        scelti  = calloc((size_t)quanti, ID_MAX);
        da_fare = calloc((size_t)quanti, ID_MAX);
        if (scelti == NULL || da_fare == NULL) { printf("netupdate: memoria finita\n"); return 1; }
        nscelti = catena_vuole(v, n, id, scelti, quanti);
    }
    for (i = 0; i < nscelti; i++) {
        if (cerca(r, nr, scelti[i]) != NULL) { gia++; continue; }
        copia_str(da_fare[nda++], scelti[i], ID_MAX);
    }

    printf("\n%s - %s\n", p->id, p->nome);
    if (p->dice[0]) printf("%s\n", p->dice);

    if (nscelti > 1) {
        printf("\n  Vuole, in catena:");
        for (i = 0; i < nscelti; i++)
            if (strcmp(scelti[i], id) != 0) printf(" %s", scelti[i]);
        printf("\n");
    }
    if (gia > 0) {
        printf("  Gia' qui:");
        for (i = 0; i < nscelti; i++)
            if (cerca(r, nr, scelti[i]) != NULL) printf(" %s", scelti[i]);
        printf("\n");
    }

    if (nda == 0) {
        printf("\nC'e' gia' tutto: %s e cio' che vuole sono installati.\n", id);
        printf("Per vedere se sono AGGIORNATI:  netupdate -check\n");
        tipi_scegli(p);        /* asked again: its addresses, if nobody has them */
        return 0;
    }

    /* --- quanto pesa, prima di cominciare --------------------------------- */
    if (registro_carica() < 0) return 1;

    f = fopen(ele, "r");
    if (f == NULL) { printf("netupdate: %s sparito\n", ele); return 1; }
    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *fp, *impronta, *pac;
        long  fb;

        if (!riga_elenco(riga, &fp, &fb, &impronta, &pac)) continue;
        if (!fra(da_fare, nda, pac)) continue;
        if (!da_prendere(fp, fb, impronta)) continue;
        n_file++;
        byte += fb;
        /* ! NON E' PIU' UN TETTO, E' UN AVVISO DI TEMPO. Da quando il corpo
         * passa dal disco invece che dalla memoria (vedi scarica_su_file) un
         * file grosso si scarica come tutti gli altri; resta che cc1plus, 37
         * MB su una linea di casa, sono minuti — e chi lancia il comando deve
         * saperlo prima, non a meta'. */
        if (fb > (long)BUF_MAX) troppo_grossi++;
    }
    fclose(f);

    printf("\n  Da installare:");
    for (i = 0; i < nda; i++) printf(" %s", da_fare[i]);
    printf("\n  %ld file, %ld KB sul disco.\n", n_file, (byte + 1023) / 1024);

    /* Quali arrivano in un giro solo, e quali no: si dice PRIMA, perche' su
     * una linea lenta e' la differenza fra un minuto e mezz'ora. */
    for (i = 0; i < nda; i++) {
        Pacchetto *q = cerca(v, n, da_fare[i]);

        if (q != NULL && q->archivio[0] && q->arcbyte > 0 &&
            q->arcbyte <= (long)BUF_MAX)
            printf("  %s: archivio da %ld KB, un giro di rete solo.\n",
                   q->id, (q->arcbyte + 1023) / 1024);
    }

    if (n_file == 0) {
        printf("\n  Il catalogo li dichiara e l'elenco non gli da' nessun file:\n");
        printf("  non c'e' niente da scaricare. Il server e' incoerente.\n");
        return 1;
    }
    /* ! QUANTO CI VUOLE SI DICE PRIMA, NON A META' STRADA. Qui, fino al 15
     * settembre 2026, c'era scritto che quei file NON si potevano scaricare e
     * che la strada era il CD: era vero, e produceva un pacchetto `build`
     * installato a meta' — saltati libcrypto.a, libstdc++.a, cc1 e cc1plus —
     * cioe' un `gcc` che non compila niente. Adesso arrivano; restano lunghi. */
    if (troppo_grossi > 0) {
        printf("\n  ! %ld di quei file passano i %u byte: arrivano, ma uno per\n",
               troppo_grossi, BUF_MAX);
        printf("    volta e senza archivio. Su una linea di casa sono minuti,\n");
        printf("    non secondi. Se e' scomodo, `toolinst` li prende dal CD.\n");
    }

    if (!g_si && !chiedi_si("Procedo?", 1)) {
        printf("\nNon ho toccato niente.\n");
        return 0;
    }

    /* --- si scarica: un pacchetto per volta, in un giro se si puo' --------- */
    printf("\nScarico\n");
    for (i = 0; i < nda; i++) {
        Pacchetto *q = cerca(v, n, da_fare[i]);

        if (prova_archivio(&c, q, &fatti, &falliti) == 1) continue;

        /* ! IL RIPIEGO NON E' UN'ECCEZIONE, E' L'ALTRA META' DEL PIANO. Il
         * sistema di base non ha archivio per costruzione — `-check` deve
         * poter prendere i due file cambiati e non i centosettanta — e gli
         * alberi grossi non ce l'hanno perche' in memoria non ci starebbero.
         * Le due strade convivono, e questo ciclo e' quella lunga. */
        f = fopen(ele, "r");
        if (f == NULL) { printf("netupdate: %s sparito\n", ele); return 1; }
        while (fgets(riga, sizeof(riga), f) != NULL) {
            char *fp, *impronta, *pac;
            long  fb;

            if (!riga_elenco(riga, &fp, &fb, &impronta, &pac)) continue;
            if (strcmp(pac, da_fare[i]) != 0) continue;
            if (!da_prendere(fp, fb, impronta)) { gia_buoni++; continue; }

            switch (scarica_e_metti(&c, fp, fb, impronta, &kernel_nuovo, &stage2_nuovo)) {
            case 0:  fatti++;   break;
            case 1:  saltati++; break;
            case 2:             break;
            default: falliti++; ritenta_metti(fp, fb, impronta); break;
            }
        }
        fclose(f);
    }

    falliti -= ritenta(&c, 1, &fatti, &saltati, &kernel_nuovo, &stage2_nuovo);

    if (kernel_nuovo || stage2_nuovo || g_rdboot_nuovo) fase_avvio(kernel_nuovo, stage2_nuovo);

    printf("\n%ld file installati", fatti);
    if (falliti) printf(", %ld non riusciti", falliti);
    if (saltati) printf(", %ld saltati perche' troppo grossi", saltati);
    printf(".\n");

    if (fatti > 0 || gia_buoni > 0) {
        printf("\nRiscrivo il registro.\n\n");
        comando_registro_crea(TMPDIR);
    }
    menu_converti();
    menu_ricupera();
    menu_allinea(cat);
    if (!falliti) {                     /* (0.055) addresses to the new program */
        int k;

        tipi_scegli(p);
        for (k = 0; k < nda; k++) {
            Pacchetto *d = strcmp(da_fare[k], id) != 0 ? cerca(v, n, da_fare[k]) : NULL;

            if (d != NULL) tipi_scegli(d);
        }
    }
    if (!falliti) {                     /* (0.044) the checks of what arrived */
        const char *quali[64];
        int         nq = 0, k;

        quali[nq++] = id;
        for (k = 0; k < nda && nq < 64; k++)
            if (strcmp(da_fare[k], id) != 0) quali[nq++] = da_fare[k];
        verifiche_esegui(&c, ver, quali, nq, kernel_nuovo || stage2_nuovo);
    }
    if (falliti)
        printf("\n! NON E' FINITO. Ridai lo stesso comando: quel che e' arrivato\n"
               "  resta, e si riprende da li'.\n");
    return (falliti || saltati) ? 1 : 0;
}

/* -----------------------------------------------------------------------------
 * Il registro senza certi pacchetti: si copia saltandoli, e si sostituisce
 * alla fine. Stesso patto di -registro:crea — il caso peggiore e' restare
 * senza registro, non con mezzo registro che sembra intero.
 * --------------------------------------------------------------------------- */
static int registro_togli(char via[][ID_MAX], int nvia)
{
    FILE *in, *out;
    char  riga[RIGA_MAX], copia[RIGA_MAX];
    int   salta = 0;

    in = fopen(REG, "r");
    if (in == NULL) return -1;
    out = fopen(REG_NEW, "w");
    if (out == NULL) { fclose(in); return -1; }

    while (fgets(riga, sizeof(riga), in) != NULL) {
        copia_str(copia, riga, sizeof(copia));
        {
            char *r = ripulisci(copia);

            if (r[0] == '[') {
                char *fine = r;

                while (*fine && *fine != ']') fine++;
                if (*fine == ']') {
                    *fine = '\0';
                    salta = fra(via, nvia, ripulisci(r + 1));
                }
            }
        }
        if (!salta) fputs(riga, out);
    }
    fclose(in);
    if (fclose(out) != 0) { remove(REG_NEW); return -1; }

    remove(REG);
    if (rename(REG_NEW, REG) != 0) return -1;
    return 0;
}

/* Cancella dal disco i file dei pacchetti indicati, leggendoli dal registro.
 * Toglie anche i «.old»: un vecchio che sopravvive al suo pacchetto e' spazio
 * occupato da qualcosa che nessuno sa piu' cosa sia. */
static long cancella_file(char via[][ID_MAX], int nvia, long *non_tolti)
{
    FILE *f = fopen(REG, "r");
    char  riga[RIGA_MAX], b[PERC_MAX];
    long  tolti = 0;
    int   dentro = 0;

    if (f == NULL) return -1;

    while (fgets(riga, sizeof(riga), f) != NULL) {
        char *r = ripulisci(riga), *val, *sp;

        if (r[0] == '[') {
            char *fine = r;

            while (*fine && *fine != ']') fine++;
            if (*fine == ']') {
                *fine = '\0';
                dentro = fra(via, nvia, ripulisci(r + 1));
            }
            continue;
        }
        if (!dentro) continue;
        if ((val = valore_se(r, "file")) == NULL) continue;

        sp = val;
        while (*sp && *sp != ' ' && *sp != '\t') sp++;
        if (*sp == '\0') continue;
        *sp++ = '\0';
        while (*sp == ' ' || *sp == '\t') sp++;

        unisci(b, sizeof(b), "/", sp);
        if (remove(b) == 0) tolti++;
        else                (*non_tolti)++;

        if ((int)strlen(b) + 4 < PERC_MAX) { strcat(b, ".old"); remove(b); }
    }
    fclose(f);
    return tolti;
}

/* -----------------------------------------------------------------------------
 * -remove:<pacchetto> — l'app, e le librerie che non servono a nessun altro
 *
 * ! SI GUARDA CHI DIPENDE DA QUESTO, non da cosa dipende questo. E cio' che
 * resta si NOMINA: chi non vede la riga «xlib resta: la usano yapp, zapp»
 * pensa che la rimozione sia fallita, e la rifa'.
 * --------------------------------------------------------------------------- */
static int comando_remove(const char *id)
{
    Pacchetto *r = NULL;
    Pacchetto *p;
    char     (*via)[ID_MAX], usato[256];
    int        nr, nvia = 0, i, k, giro;
    long       n_file = 0, tolti, non_tolti = 0;

    nr = blocchi_leggi(REG, &r);
    if (nr < 0) return niente_registro();
    via = calloc((size_t)nr + 1, ID_MAX);
    if (via == NULL) { printf("netupdate: memoria finita\n"); return 1; }

    p = cerca(r, nr, id);
    if (p == NULL) {
        printf("netupdate: \"%s\" non risulta installato.\n\n", id);
        printf("  Ci sono:");
        for (i = 0; i < nr; i++) printf(" %s", r[i].id);
        printf("\n");
        return 1;
    }
    if (p->sempre) {
        printf("netupdate: \"%s\" non si toglie: %s\n\n", id, p->nome);
        printf("  E' segnato \"sempre\" nel catalogo, e vuol dire che senza di\n");
        printf("  lui questa macchina non e' piu' una macchina.\n");
        return 1;
    }

    chi_usa(r, nr, id, usato, sizeof(usato));
    if (strcmp(usato, "nessuno") != 0) {
        printf("netupdate: \"%s\" non si puo' togliere: lo usano %s.\n\n", id, usato);
        printf("  Togli prima quelli, o resterebbero a meta'.\n");
        return 1;
    }

    copia_str(via[nvia++], id, ID_MAX);

    /* Gli orfani: le sue `vuole` che, tolto lui, non le usa piu' nessuno. Si
     * ripassa finche' non se ne aggiungono altri — togliere una libreria puo'
     * rendere orfana quella sotto. */
    for (giro = 0; giro <= nr; giro++) {
        int aggiunti = 0;

        for (i = 0; i < nvia; i++) {
            Pacchetto *q = cerca(r, nr, via[i]);

            if (q == NULL) continue;
            for (k = 0; k < q->n_vuole; k++) {
                Pacchetto *dip = cerca(r, nr, q->vuole[k]);

                if (dip == NULL || dip->sempre) continue;
                if (fra(via, nvia, dip->id)) continue;
                if (chi_usa_salvo(r, nr, dip->id, via, nvia, usato, sizeof(usato)))
                    continue;                      /* serve ancora a qualcuno */
                if (nvia > nr) break;
                copia_str(via[nvia++], dip->id, ID_MAX);
                aggiunti++;
            }
        }
        if (!aggiunti) break;
    }

    printf("Tolgo %s - %s\n", p->id, p->nome);
    for (i = 0; i < nvia; i++) {
        Pacchetto *q = cerca(r, nr, via[i]);

        if (q == NULL) continue;
        n_file += q->n_file;
        if (i > 0) printf("  porta via anche %s (%s): non lo usa piu' nessuno\n",
                          q->id, q->nome);
    }

    /* E quel che RESTA, con chi lo tiene in vita. DIRLO E' PARTE DEL LAVORO:
     * chi non vede la riga «base resta: la usano cpp, fb» pensa che la
     * rimozione sia fallita, e la rifa'.
     *
     * ! SI GUARDANO LE `vuole` DI TUTTA LA CATENA CHE SE NE VA, non solo del
     * pacchetto chiesto. La prima versione guardava solo quelle di fbsrc, e
     * quindi non diceva NIENTE di base — che e' voluta da build, cioe' dal
     * pacchetto che se ne andava insieme. Proprio la riga che serviva. */
    {
        int *detti = calloc((size_t)nr + 1, sizeof(int)), ndetti = 0, w;

        if (detti == NULL) { printf("netupdate: memoria finita\n"); return 1; }

        for (i = 0; i < nvia; i++) {
            Pacchetto *q = cerca(r, nr, via[i]);

            for (k = 0; q != NULL && k < q->n_vuole; k++) {
                Pacchetto *dip = cerca(r, nr, q->vuole[k]);
                int        gia_detto = 0;

                if (dip == NULL || fra(via, nvia, dip->id)) continue;
                for (w = 0; w < ndetti; w++)
                    if (detti[w] == (int)(dip - r)) gia_detto = 1;
                if (gia_detto) continue;
                if (ndetti <= nr) detti[ndetti++] = (int)(dip - r);

                chi_usa_salvo(r, nr, dip->id, via, nvia, usato, sizeof(usato));
                printf("  %s RESTA: %s\n", dip->id,
                       dip->sempre ? "e' del sistema" : usato);
            }
        }
    }

    printf("\n  %ld file da cancellare.\n", n_file);
    if (!g_si && !chiedi_si("Procedo?", 0)) {
        printf("\nNon ho toccato niente.\n");
        return 0;
    }

    /* ! PRIMA I FILE, POI IL REGISTRO. Al contrario, una macchina che si
     * spegne in mezzo si ritroverebbe i file sul disco e nessuno che sa piu'
     * a chi appartengono: roba che non si puo' piu' togliere. Cosi' invece il
     * caso peggiore e' un registro che promette file che non ci sono, e
     * `-check` lo dice al primo giro. */
    tolti = cancella_file(via, nvia, &non_tolti);
    if (tolti < 0) { printf("netupdate: il registro non si legge.\n"); return 1; }
    for (i = 0; i < nvia; i++) {
        Pacchetto *q = cerca(r, nr, via[i]);

        for (k = 0; q != NULL && k < q->n_menu; k++) { menu_togli(q->menu[k]); tipi_togli(q->menu[k]); }
    }

    if (registro_togli(via, nvia) != 0) {
        printf("\n! %ld file cancellati, MA IL REGISTRO NON E' STATO RISCRITTO.\n",
               tolti);
        printf("  Dice ancora che ci sono. Rifallo con:\n");
        printf("      netupdate -registro:crea <albero>\n");
        return 1;
    }

    printf("\n%ld file cancellati", tolti);
    if (non_tolti) printf(", %ld non c'erano piu'", non_tolti);
    printf(". Il registro non li nomina piu'.\n");
    return 0;
}

/* =============================================================================
 * L'uso
 * ============================================================================= */
/* =============================================================================
 * -kernel-precedente [PUNTO] (0.059, 3 December 2026: the .253 froze at boot
 * with kernel 0.379 and nothing could put the 0.376 of kernel.bin.old back -
 * the boot sector maps the sectors of kernel.bin, a rename alone changes
 * nothing). kernel.bin and kernel.bin.old swap places and the map is
 * written again: from a USB stick or a CD, with the frozen disk mounted on
 * PUNTO (/disk), or on a running system with no argument. Run again, it
 * puts the newer kernel back.
 * ============================================================================= */
static int comando_kernel_precedente(const char *punto)
{
    char            k[PERC_MAX], o[PERC_MAX], t[PERC_MAX];
    const char     *base = (punto && strcmp(punto, "/") != 0) ? punto : "";
    BootInstallInfo info;
    int             r;

    if (!punto) punto = "/";
    snprintf(k, sizeof(k), "%s/boot/kernel.bin", base);
    snprintf(o, sizeof(o), "%s/boot/kernel.bin.old", base);
    snprintf(t, sizeof(t), "%s/boot/kernel.bin.scambio", base);
    if (access(k, F_OK) != 0 || access(o, F_OK) != 0) {
        printf("netupdate: servono %s e %s.\n", k, o);
        printf("  Il disco e' montato? Per esempio:  mount hd0p1 /disk\n"
               "  e poi:  netupdate -kernel-precedente /disk\n");
        return 1;
    }
    unlink(t);
    if (rename(k, t) != 0) { printf("  ! non riesco a rinominare %s\n", k); return 1; }
    if (rename(o, k) != 0) {
        printf("  ! non riesco a rinominare %s: rimetto tutto com'era\n", o);
        rename(t, k);
        return 1;
    }
    if (rename(t, o) != 0) printf("  ! %s resta col nome %s\n", o, t);
    /* the renames committed before the map is read (see fase_avvio) */
    sync();
    r = bootinstall(punto, &info);
    if (r != 0) {
        printf("  ! il settore di avvio NON e' stato riscritto (errore %d): rimetto\n"
               "    i nomi com'erano, la macchina parte come prima.\n", r);
        rename(k, t); rename(o, k); rename(t, o);
        sync();
        return 1;
    }
    sync();
    printf("Fatto: %s e' il kernel di prima, quello tolto e' in %s.\n", k, o);
    printf("  settore di avvio riscritto: kernel a LBA %u, %u settori.\n", info.k_lba, info.k_cnt);
    printf("  Riavvia. Per rimettere l'altro: di nuovo netupdate -kernel-precedente%s%s\n",
           base[0] ? " " : "", base);
    return 0;
}

static void uso(void)
{
    printf("uso: netupdate -set                     da dove ci si aggiorna\n");
    printf("     netupdate -repo:<indirizzo>        lo stesso, chiedendolo\n");
    printf("                                        al server: <indirizzo>/repo.txt\n");
    printf("     netupdate -check                   cosa e' cambiato sul server\n");
    printf("     netupdate -check -yes              aggiorna i file cambiati senza\n");
    printf("                                        chiedere; non aggiunge niente\n");
    printf("     netupdate -check -yesall           lo stesso, e installa anche le\n");
    printf("                                        dipendenze nuove di chi c'e'\n");
    printf("     netupdate -check:guarda            lo stesso, senza toccare niente\n");
    printf("     netupdate -schede                  le schede di rete, audio e video\n");
    printf("                                        e i loro driver (-check installa\n");
    printf("                                        audio e rete, del video dice come)\n");
    printf("     netupdate -auto                    l'occhiata dell'avvio: zitta,\n");
    printf("                                        e solo se automatico = si\n");
    printf("     netupdate -avvio                   riscrive solo l'avvio (settore,\n");
    printf("                                        kernel, sistema di base), senza\n");
    printf("                                        rete: dopo un aggiornamento dal\n");
    printf("                                        kernel 0.268 o prima, al riavvio\n");
    printf("     netupdate -kernel-precedente [PUNTO]  scambia kernel.bin e\n");
    printf("                                        kernel.bin.old e riscrive l'avvio\n");
    printf("                                        (PUNTO: un disco montato, /disk)\n");
    printf("     netupdate -permessi                rimette il bit di esecuzione\n");
    printf("                                        a quel che e' gia' installato\n");
    printf("     netupdate -registro                cosa c'e' installato qui\n");
    printf("     netupdate -registro:<pacchetto>    uno solo, coi suoi file\n");
    printf("     netupdate -registro:crea <albero>  il registro da una copia locale\n");
    printf("     netupdate -list                    le app del server, con lo stato\n");
    printf("     netupdate -list:<pezzo>            quelle il cui nome lo contiene\n");
    printf("     netupdate -list -p                 una pagina per volta\n");
    printf("     netupdate -list -tab               una riga per app, per i programmi\n");
    printf("                                        (-install:list resta uguale)\n");
    printf("     netupdate -install:<app>           l'app, cio' che le serve e la\n");
    printf("                                        sua voce nel menu\n");
    printf("     netupdate -remove:<app>            l'app e le librerie di nessun altro\n");
    printf("     netupdate -install:<app> -yes      senza chiedere (anche -remove)\n");
    printf("     netupdate -set:<TIPO> <indirizzo>  -set senza domande\n");
    printf("     netupdate -verifica                le verifiche del server, senza\n");
    printf("                                        aggiornare (-verifica:<app>)\n");
    printf("     ... -noverifica                    con -check e -install: senza\n");
    printf("     ... -insicuro                      accetta un versione.txt non firmato\n");
    printf("     netupdate -install:sourcecode      i sorgenti del sistema, in\n");
    printf("                                        %s/exos-<versione>/\n", SRC_DIR);
    printf("\n");
    printf("Due file, e sono cose diverse:\n");
    printf("  %s  da dove ci si aggiorna, lo scrive -set\n", CNF);
    printf("  %s  cosa c'e' installato, lo scrive netupdate\n", REG);
}

/* =============================================================================
 * Gli strumenti scaricati devono anche TROVARSI (10 ottobre 2026)
 *
 * ! -check -yesall METTEVA gcc IN /exos E BASTA. I file arrivavano tutti, gcc
 * chiamato col percorso intero compilava, e `gcc` da solo dava «comando non
 * trovato»: il PATH di /boot/kernel.cfg, che e' di questa macchina e che per
 * questo netupdate non sovrascrive mai, non conteneva /exos/bin. Segnalato
 * dall'utente sul PC di prova, il cui kernel.cfg nasce da un dischetto con
 * PATH = /bin:/dev.
 *
 * Non si riscrive qui: lo sa gia' fare `toolinst`, con la copia di sicurezza
 * e la regola su dove mettere la voce (prima di quelle del CD). Lo si chiama
 * con -c, «solo la configurazione», quando gli strumenti ci sono e il PATH
 * non li nomina. Se va gia' bene non si tocca niente e non si dice niente.
 * ========================================================================== */
/* =============================================================================
 * cfg_chiavi_nuove - THE NEW OPTIONS OF kernel.cfg (0.058, voce 150)
 *
 * The user, 3 December 2026: "netupdate inserisce le nuove opzioni non
 * presenti nelle vecchie versioni impostandole con valori di default, quelle
 * presenti non le tocca". kernel.cfg is this machine's and is never
 * replaced; a key a newer kernel knows and the file lacks is written at the
 * end of its section, with its line of explanation, and the value of
 * serie. A key already there - even "logo = 0" - is not touched, and so
 * is a commented one ("# logo = 0": somebody wrote it on purpose).
 *
 * ! THE KERNEL READS ONLY 8191 BYTES of the file (see its head): a line
 * that would push the end past them is not written, and it is said.
 * =========================================================================== */
static const struct { const char *sez, *chiave, *valore, *spiega; } g_cfg_nuove[] = {
    { "kernel", "logo", "1",
      "# 1 = all'avvio il logo con la barra e l'accesso grafico (predefinito);\n"
      "# 0 = i messaggi dell'avvio e l'accesso in testo, come prima\n" },
    { "kernel", "acpi", "1",                                        /* 0.060, voce 149 */
      "# 1 = /dev/acpi.mod (ACPICA): lo spegnimento esegue _PTS e _S5 come vuole il\n"
      "# BIOS (predefinito); 0 = niente modulo, lo spegnimento come prima\n" },
};

static void cfg_chiavi_nuove(void)
{
    static char testo[8192], nuovo[8192 + 512];
    unsigned int k;
    int  fd, n, cambiate = 0;

    fd = open("/boot/kernel.cfg", O_RDONLY);
    if (fd < 0) return;
    n = (int)read(fd, testo, sizeof(testo) - 1);
    close(fd);
    if (n <= 0) return;
    testo[n] = 0;

    for (k = 0; k < sizeof(g_cfg_nuove) / sizeof(g_cfg_nuove[0]); k++) {
        char  sez[40] = "", *p, *dopo = 0;
        int   c_e = 0, in_sez = 0, l;
        size_t lc = strlen(g_cfg_nuove[k].chiave);

        for (p = testo; *p; ) {
            char *e = strchr(p, '\n'), *r = p;

            while (*r == ' ' || *r == '\t') r++;
            if (*r == '[') {
                l = 0;
                for (r++; *r && *r != ']' && *r != '\n' && l < (int)sizeof(sez) - 1; r++) sez[l++] = *r;
                sez[l] = 0;
                in_sez = strcmp(sez, g_cfg_nuove[k].sez) == 0;
                if (in_sez) dopo = e ? e + 1 : p + strlen(p);
            } else {
                char *q = r;

                /* ! AFTER THE LAST SETTING OF THE SECTION, not before the next
                 * header: the comments above a header are the next section's */
                if (in_sez && *r != '#' && *r != '\n' && *r != '\r' && *r)
                    dopo = e ? e + 1 : p + strlen(p);

                if (*q == '#') { q++; while (*q == ' ' || *q == '\t') q++; }
                if (strncmp(q, g_cfg_nuove[k].chiave, lc) == 0 &&
                    (q[lc] == ' ' || q[lc] == '\t' || q[lc] == '=')) c_e = 1;
            }
            p = e ? e + 1 : p + strlen(p);
        }
        if (c_e || !dopo) continue;     /* there, or no such section */
        {
            const char *dove = dopo;
            size_t      prima = (size_t)(dove - testo);
            int         m;

            m = snprintf(nuovo, sizeof(nuovo), "%.*s%s\n%s%-11s = %s\n%s",
                         (int)prima, testo,
                         prima && testo[prima - 1] != '\n' ? "\n" : "",
                         g_cfg_nuove[k].spiega, g_cfg_nuove[k].chiave, g_cfg_nuove[k].valore,
                         dove);
            if (m < 0 || m > 8191) {
                printf("  ! kernel.cfg: l'opzione nuova %s non ci sta (il kernel legge 8191 byte);\n"
                       "    vale il suo valore di serie, %s\n", g_cfg_nuove[k].chiave, g_cfg_nuove[k].valore);
                continue;
            }
            memcpy(testo, nuovo, (size_t)m + 1);
            printf("  kernel.cfg: opzione nuova %s = %s\n", g_cfg_nuove[k].chiave, g_cfg_nuove[k].valore);
            cambiate++;
        }
    }
    if (!cambiate) return;
    fd = open("/boot/kernel.cfg.nuovo", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { printf("  ! /boot/kernel.cfg non si scrive (%s)\n", strerror(errno)); return; }
    n = (int)strlen(testo);
    if (write(fd, testo, (size_t)n) != n) {
        close(fd); remove("/boot/kernel.cfg.nuovo");
        printf("  ! /boot/kernel.cfg non si scrive\n");
        return;
    }
    close(fd);
    remove("/boot/kernel.cfg.bak");
    rename("/boot/kernel.cfg", "/boot/kernel.cfg.bak");
    if (rename("/boot/kernel.cfg.nuovo", "/boot/kernel.cfg") != 0) {
        rename("/boot/kernel.cfg.bak", "/boot/kernel.cfg");
        printf("  ! /boot/kernel.cfg non si sostituisce\n");
        return;
    }
    printf("  (quello di prima in /boot/kernel.cfg.bak; vale dal prossimo riavvio)\n");
}

static void strumenti_nel_path(void)
{
    static char testo[8192];
    char *p;
    int   fd, n, stato = 0, pid;
    char *av[3];

    if (access("/exos/bin/gcc", F_OK) != 0) return;         /* niente strumenti */

    fd = open("/boot/kernel.cfg", O_RDONLY);
    if (fd < 0) return;
    n = (int)read(fd, testo, sizeof(testo) - 1);
    close(fd);
    if (n <= 0) return;
    testo[n] = 0;

    /* Una riga PATH (non commentata) che nomina /exos/bin come voce sua, non
     * come coda di /cdrom/exos/bin: allora e' a posto. */
    for (p = testo; p && *p; ) {
        char *fine = strchr(p, '\n'), *r = p, *q;

        if (fine) *fine = 0;
        while (*r == ' ' || *r == '\t') r++;
        if ((r[0] == 'P' || r[0] == 'p') && (r[1] == 'A' || r[1] == 'a') &&
            (r[2] == 'T' || r[2] == 't') && (r[3] == 'H' || r[3] == 'h')) {
            for (q = strstr(r, "/exos/bin"); q; q = strstr(q + 1, "/exos/bin"))
                if (q[-1] == ':' || q[-1] == ' ' || q[-1] == '=' || q[-1] == '\t') return;
        }
        p = fine ? fine + 1 : 0;
    }

    if (access("/bin/toolinst", F_OK) != 0) {
        printf("\n! Gli strumenti sono in /exos ma il PATH non li nomina, e\n"
               "  /bin/toolinst non c'e'. In [env] di /boot/kernel.cfg serve:\n"
               "      PATH = /bin:/dev:/exos/bin\n");
        return;
    }
    printf("\nGli strumenti (gcc, make...) sono in /exos ma il PATH non li\n"
           "nomina: lo scrivo in /boot/kernel.cfg.\n");
    av[0] = (char *)"/bin/toolinst";
    av[1] = (char *)"-c";
    av[2] = 0;
    pid = spawn(av[0], av);
    if (pid < 0) { printf("  ! /bin/toolinst non parte\n"); return; }
    waitpid(pid, &stato, 0);
    printf("! Vale dal prossimo riavvio. La configurazione di prima e' in\n"
           "  /boot/kernel.cfg.bak.\n");
}

int main(int argc, char **argv)
{
    int i, j;

    /* Anywhere on the line, so that it goes with -check, -yes and -yesall. */
    for (i = j = 1; i < argc; i++) {
        if (strcmp(argv[i], "-indietro") == 0) g_indietro = 1;
        else if (strcmp(argv[i], "-noverifica") == 0) g_noverifica = 1;
        else if (strcmp(argv[i], "-insicuro") == 0) g_insicuro = 1;
        else if (i > 1 && strcmp(argv[i], "-yes") == 0 &&
                 (strncmp(argv[1], "-install:", 9) == 0 || strncmp(argv[1], "-remove:", 8) == 0))
            g_si = 1;
        else argv[j++] = argv[i];
    }
    argc = j;

    if (argc < 2) { uso(); return 1; }

    if (strcmp(argv[1], "-set") == 0)  return comando_set();
    if (strncmp(argv[1], "-set:", 5) == 0) {
        if (argc < 3) { printf("uso: netupdate -set:<HTTP|FTP|HTTPS|FTPS> <indirizzo>\n"); return 2; }
        return comando_set_diretto(argv[1] + 5, argv[2]);
    }

    if (strcmp(argv[1], "-registro") == 0) return comando_registro();
    if (strcmp(argv[1], "-kernel-precedente") == 0)
        return comando_kernel_precedente(argc >= 3 ? argv[2] : "/");

    if (strncmp(argv[1], "-registro:", 10) == 0) {
        const char *coda = argv[1] + 10;

        /* ! «crea» E' UNA PAROLA RISERVATA DOPO I DUE PUNTI, come «list» lo e'
         * per -install. Un pacchetto che si chiamasse cosi' non si potrebbe
         * guardare: e' il prezzo, ed e' scritto qui perche' chi un giorno
         * pubblichera' un pacchetto «crea» sappia dove sbatte. */
        if (strcmp(coda, "crea") == 0) {
            if (argc < 3) {
                printf("uso: netupdate -registro:crea <albero>\n\n");
                printf("  <albero> e' una copia locale di cio' che sta sul\n");
                printf("  server: dentro ci stanno versione.txt, catalogo.txt,\n");
                printf("  elenco.txt e file/: e' quel che fa `make netinst`.\n");
                return 1;
            }
            return comando_registro_crea(argv[2]);
        }
        if (coda[0] == '\0') return comando_registro();
        return comando_registro_uno(coda);
    }

    if (strncmp(argv[1], "-repo:", 6) == 0) return comando_repo(argv[1] + 6);
    if (strcmp(argv[1], "-repo") == 0)      return comando_repo(NULL);

    if (strcmp(argv[1], "-check") == 0) {
        int r;

        if (argc > 2 && strcmp(argv[2], "-yes") == 0)         r = comando_check(1);
        else if (argc > 2 && strcmp(argv[2], "-yesall") == 0) r = comando_check(2);
        else if (argc > 2) { uso(); return 2; }
        else r = comando_check(0);
        strumenti_nel_path();
        cfg_chiavi_nuove();
        return r;
    }
    if (strcmp(argv[1], "-yes") == 0 || strcmp(argv[1], "-yesall") == 0) {
        int r = comando_check(argv[1][4] == 'a' ? 2 : 1);

        strumenti_nel_path();
        cfg_chiavi_nuove();
        return r;
    }

    /* ! «guarda» E' UNA PAROLA RISERVATA DOPO I DUE PUNTI, come «crea» per
     * -registro e «list» per -install. */
    if (strcmp(argv[1], "-check:guarda") == 0) return comando_check_guarda();
    /* (0.061, voce 157) the cards and their drivers, everything, no network */
    if (strcmp(argv[1], "-schede") == 0) { schede_guarda(NULL, NULL, SCHEDE_ELENCO); return 0; }

    if (strcmp(argv[1], "-auto") == 0) return comando_auto();

    if (strcmp(argv[1], "-verifica") == 0) return comando_verifica(NULL);
    if (strncmp(argv[1], "-verifica:", 10) == 0 && argv[1][10])
        return comando_verifica(argv[1] + 10);

    /* ! IL GIRO DOPO, SENZA RETE. L'aggiornamento al 0.269 lo fa netupdate
     * mentre gira il kernel di prima, il cui bootinstall non conosce
     * /boot/rdboot.lz4: la mappa la scrive questo, dal kernel nuovo. Rifa'
     * con i file che ci sono: bootverify, poi bootinstall. */
    if (strcmp(argv[1], "-avvio") == 0) return fase_avvio(0, 0) == 0 ? 0 : 1;

    if (strcmp(argv[1], "-permessi") == 0)
        {
            int rc = comando_permessi();
            percorsi_segna();
            return rc;
        }

    /* (0.050) -list, -list:<pezzo>: the applications of the server, as
     * -install:list (which stays) */
    if (strcmp(argv[1], "-list") == 0 || strncmp(argv[1], "-list:", 6) == 0) {
        const char *pezzo = argv[1][5] == ':' ? argv[1] + 6 : "";
        int         pagine = 0, tab = 0;

        for (i = 2; i < argc; i++) {
            if (strcmp(argv[i], "-p") == 0)        pagine = 1;
            else if (strcmp(argv[i], "-tab") == 0) tab = 1;
        }
        return comando_install_list(pezzo, pagine, tab);
    }

    if (strncmp(argv[1], "-install:", 9) == 0) {
        const char *coda = argv[1] + 9;

        /* ! «list» E' UNA PAROLA RISERVATA DOPO I DUE PUNTI, come «crea» per
         * -registro. Sta scritto qui perche' chi un giorno pubblichera' un
         * pacchetto che si chiama «list» sappia dove sbatte. E dal 21
         * ottobre 2026 anche «sourcecode»: i sorgenti, da .../netinst_src. */
        if (strcmp(coda, "list") == 0) {
            const char *pezzo = "";
            int         pagine = 0, tab = 0;

            for (i = 2; i < argc; i++) {
                if (strcmp(argv[i], "-p") == 0)        pagine = 1;
                else if (strcmp(argv[i], "-tab") == 0) tab = 1;
                else pezzo = argv[i];
            }
            return comando_install_list(pezzo, pagine, tab);
        }
        if (coda[0] == '\0') { uso(); return 1; }
        if (strcmp(coda, "sourcecode") == 0) return comando_sorgenti();
        {
            int rc = comando_install(coda);
            /* ! AND THE PATH OF kernel.cfg TOO (netupdate 0.035, 26 October
             * 2026). percorsi.txt is the shell's: it finds gcc by name, but
             * collect2 looks for `ld` in the environment's PATH, which comes
             * from kernel.cfg - "collect2: fatal error: cannot find 'ld'"
             * after -install:base, while -check already fixed it. */
            if (rc == 0) { percorsi_segna(); strumenti_nel_path(); }
            return rc;
        }
    }

    if (strncmp(argv[1], "-remove:", 8) == 0) {
        const char *coda = argv[1] + 8;

        if (coda[0] == '\0') { uso(); return 1; }
        if (strcmp(coda, "sourcecode") == 0) {
            /* Non sono nel registro (vedi comando_sorgenti): si tolgono a mano. */
            printf("netupdate: i sorgenti non sono nel registro. Stanno in\n");
            printf("           %s/exos-<versione>/ e si tolgono con rm -r.\n", SRC_DIR);
            return 1;
        }
        return comando_remove(coda);
    }

    if (strncmp(argv[1], "-install", 8) == 0 ||
        strncmp(argv[1], "-remove", 7) == 0) {
        /* ! DICHIARATO, NON DIMENTICATO. Queste due non ci sono ancora, e
         * dirlo cosi' costa una riga: un comando che accetta un'opzione e non
         * fa niente e' peggio di uno che la rifiuta, perche' chi lo usa crede
         * di aver installato. Il lavoro e' in in_lavorazione.txt, @NET-APP. */
        printf("netupdate: \"%s\" vuole i due punti e un nome.\n\n", argv[1]);
        printf("           netupdate -install:list [pezzo di nome]\n");
        printf("           netupdate -install:<pacchetto>\n");
        printf("           netupdate -remove:<pacchetto>\n");
        return 2;
    }

    if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        uso();
        return 0;
    }

    printf("netupdate: non conosco \"%s\"\n\n", argv[1]);
    uso();
    return 1;
}
