/* =============================================================================
 * bin/automount/automount.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * SI INFILA UNA CHIAVETTA E I FILE CI SONO
 *
 *     automount &        resta a guardare: monta quel che compare
 *     automount -1       una passata sola, e se ne va
 *     automount -v       dice anche quel che non fa
 *
 * Dove finiscono le cose:
 *
 *     /USB/USB0          la prima chiavetta (o disco) infilata
 *     /USB/USB1          la seconda, e cosi' via
 *     /USB/USB0p2        una seconda partizione della prima, se ne ha
 *
 * (16 October 2026, the user: a stick showed up as /USB/HDD0p1 - most sticks
 * carry a partition table - and should be USB0, USB1, USB2... one number per
 * stick inserted. Until then: DRIVE<n> without a table, HDD<n>p<m> with one.)
 *
 * -----------------------------------------------------------------------------
 * ! NON SORVEGLIA L'USB: SORVEGLIA I DISPOSITIVI A BLOCCHI
 *
 * Chiedere al driver USB «e' arrivato qualcosa?» avrebbe voluto dire un
 * sorvegliante per ogni controller — quattro, fra UHCI, OHCI, EHCI e xHCI — e
 * uno nuovo per ogni bus che verra'. Invece l'elenco dei dispositivi a blocchi
 * ce l'ha gia' il kernel e si legge con blkinfo(): un secondo di sonno, un
 * confronto con l'elenco di prima, e chi e' comparso si monta.
 *
 * Cosi' vale per una chiavetta come per un disco di rete o per un'immagine
 * montata da un processo, senza sapere niente di nessuno dei due. E' la stessa
 * ragione per cui la cucitura sta in kernel/block/blkr3.c e non dentro un
 * driver USB.
 *
 * -----------------------------------------------------------------------------
 * ! ZERO PARTIZIONI NON E' UN ERRORE, ED E' IL CASO PIU' COMUNE
 *
 * Quasi tutte le chiavette sono un filesystem che comincia al settore 0 — i
 * lettori di dischetti USB lo sono sempre. La regola quindi non e' «se ha una
 * partizione sola», e':
 *
 *     nessuna tabella  ->  il volume e' tutto il dispositivo  ->  USB<n>
 *     una tabella      ->  la prima partizione montata        ->  USB<n>
 *                          le altre, se ce ne sono            ->  USB<n>p<m>
 *
 * ! E IL NUMERO SEGUE IL DISPOSITIVO, NON LA PARTIZIONE: numerate per
 * partizione, quelle di due chiavette si mescolerebbero nella stessa
 * numerazione e non si saprebbe piu' di chi e' quale. Il numero e' il primo
 * libero: tolta USB0, la prossima chiavetta la riprende.
 *
 * -----------------------------------------------------------------------------
 * ! CIO' CHE NON SI SA LEGGERE SI SALTA IN SILENZIO
 *
 * Un disco esterno di Windows ha quasi sempre una partizione NTFS, che EX-OS
 * non legge. Un errore rosso a ogni inserimento insegna solo a non guardare i
 * messaggi: si dice a bassa voce (-v) e si va avanti con le altre.
 *
 * -----------------------------------------------------------------------------
 * ! QUEL CHE NON FA, DETTO SUBITO
 *
 * Smonta quel che SPARISCE dall'elenco, cioe' quando il driver che lo serviva
 * se ne va. Una chiavetta sfilata di brutto NON sparisce: i driver USB di oggi
 * non guardano le porte mentre servono un disco, quindi il dispositivo resta
 * li' e ogni accesso rende errore finche' non si smonta a mano. Chiudere anche
 * quel caso vuol dire far sorvegliare le porte ai driver dei controller, ed e'
 * lavoro loro, non di questo file.
 * ============================================================================= */

#include "libc.h"
#include "extaskbar.h"

/* +0.001 a ogni modifica: `automount -version` la stampa. Vedi
 * EX_VERSIONE in libc.h. */
EX_VERSIONE("automount", "0.006");

#define TIPO_PART     3
#define TIPO_RING3    5

#define RADICE        "/USB"
#define MAX_SEGUITI   8      /* dispositivi serviti seguiti insieme */
#define MAX_MONTAGGI  4      /* punti per dispositivo: quattro primarie */
#define PERIODO_MS    1000
#define TENTATIVI_MAX 5      /* riletture della tabella prima di arrendersi */

typedef struct {
    char nome[BLKINFO_NOME_MAX];              /* "usb0" */
    int  usato;
    int  visto;                               /* c'e' ancora in questo giro */
    int  numero;                              /* il suo posto: USB<n> */
    int  n_punti;
    int  tentativi;                           /* riletture gia' fatte */
    int  altrui;                              /* already mounted by someone else */
    char punto[MAX_MONTAGGI][32];
} Seguito;

static Seguito g_seg[MAX_SEGUITI];
static int     g_verboso = 0;
static int     g_radice_ok = 0;

static void aiuto(void)
{
    printf("automount - monta da solo le chiavette e i dischi USB\n\n");
    printf("  automount &     resta a guardare (un giro al secondo)\n");
    printf("  automount -1    una passata sola\n");
    printf("  automount -v    dice anche quel che salta e perche'\n\n");
    printf("  %s/USB0     la prima chiavetta, %s/USB1 la seconda...\n", RADICE, RADICE);
    printf("  %s/USB0p2   una seconda partizione della prima, se ne ha\n", RADICE);
    printf("\nVa lanciato da root, come `mount`. Il posto giusto e'\n");
    printf("/boot/avvio.sh, dopo i driver: e' li' che sta la rete, e per la\n");
    printf("stessa ragione - la catena vuole un ordine.\n");
}

/* La directory su cui si monta dev'esserci. Su un sistema installato la si
 * crea; da CD la radice e' di sola lettura e /USB dev'essere gia' nell'immagine
 * (ci pensa il Makefile). Rende 1 se c'e'. */
static int radice_pronta(void)
{
    struct stat st;

    if (stat(RADICE, &st) == 0) return 1;

    if (mkdir(RADICE, 0755) == 0) {
        printf("automount: creata %s\n", RADICE);
        return 1;
    }

    printf("automount: %s non c'e' e non riesco a crearla.\n", RADICE);
    printf("           Se la radice e' un CD e' normale: quella directory va\n");
    printf("           messa nell'immagine, non creata a macchina accesa.\n");
    return 0;
}

/* Il primo numero libero: due chiavette insieme fanno USB0 e USB1. */
static int numero_libero(void)
{
    int n, i;

    for (n = 0; n < MAX_SEGUITI; n++) {
        int preso = 0;
        for (i = 0; i < MAX_SEGUITI; i++)
            if (g_seg[i].usato && !g_seg[i].altrui && g_seg[i].numero == n) preso = 1;
        if (!preso) return n;
    }
    return 0;
}

static Seguito *trova(const char *nome)
{
    int i;
    for (i = 0; i < MAX_SEGUITI; i++)
        if (g_seg[i].usato && strcmp(g_seg[i].nome, nome) == 0) return &g_seg[i];
    return NULL;
}

/* Where a partition goes: the first one mounted of a stick is USB<n> like a
 * stick without a table, any other USB<n>p<its number>. */
static void punto_partizione(char *punto, int max, const Seguito *s, const char *num)
{
    if (s->n_punti == 0) snprintf(punto, (size_t)max, "%s/USB%d", RADICE, s->numero);
    else                 snprintf(punto, (size_t)max, "%s/USB%dp%s", RADICE, s->numero, num);
}

/* Monta `dev` su `punto` e se ci riesce lo annota. */
static void monta(Seguito *s, const char *dev, const char *punto)
{
    int r;

    if (s->n_punti >= MAX_MONTAGGI) return;

    r = mount(dev, punto, 0);
    if (r == 0) {
        strncpy(s->punto[s->n_punti], punto, sizeof(s->punto[0]) - 1);
        s->punto[s->n_punti][sizeof(s->punto[0]) - 1] = '\0';
        s->n_punti++;
        printf("automount: %s -> %s\n", dev, punto);
        return;
    }

    /* ! IL NUMERO SI DICE SEMPRE, e la prima volta non c'era: «non si monta»
     * copre sei cause diverse — il punto che esiste gia', la directory che lo
     * contiene che manca, il dispositivo occupato, il volume non riconosciuto
     * — e su una macchina lontana costa un giro di domande per ognuna. Il
     * numero le distingue in un colpo.
     *
     * ! MA UN FILESYSTEM CHE NON SAPPIAMO LEGGERE RESTA UNA COSA A PARTE: NTFS
     * ed ext4 su un disco esterno di Windows sono la norma, e un allarme a
     * ogni inserimento insegna solo a non guardare i messaggi. Quello si dice
     * a bassa voce. */
    if (r == -EINVAL) {
        if (g_verboso)
            printf("automount: %s: filesystem che non so leggere, salto\n", dev);
        return;
    }

    /* ! ALREADY MOUNTED BY SOMEONE ELSE IS NOT OURS (4 December 2026): on the
     * live CD ramdisk.drv -tmp serves tmp0 and mounts it on /tmp itself; it
     * looks like a key to us, and the log got five red "gia' montato" lines
     * at every boot. Left alone, quietly, and never tried again. */
    if (r == -EBUSY) {
        s->altrui = 1;
        if (g_verboso)
            printf("automount: %s e' gia' montato da qualcun altro, lo lascio stare\n", dev);
        return;
    }

    printf("automount: %s su %s non si monta: %s (errore %d)\n", dev, punto,
           (r == -ENOENT)     ? "manca la directory che lo contiene"
         : (r == -EEXIST)     ? "quel nome esiste gia'"
         : (r == -EBUSY)      ? "il dispositivo e' gia' montato"
         : (r == -ENOMEDIUM)  ? "il supporto non c'e'"
         : (r == -EIO)        ? "errore di lettura"
         : (r == -EMFILE)     ? "troppi montaggi aperti (kernel fino alla 0.342)"
         : (r == -ENOMEM)     ? "il kernel non ha memoria per un altro montaggio"
         : "motivo non previsto", r);
}

/* L'elenco dei dispositivi a blocchi, tutto in una volta. Rende quanti. */
static int elenco(BlkInfo *b, int max)
{
    unsigned int start = 0;
    int quanti = 0, n;

    for (;;) {
        if (quanti >= max) break;
        n = blkinfo(b + quanti, 8, start);
        if (n <= 0) break;
        quanti += n;
        start  += (unsigned int)n;
        if (n < 8) break;
    }
    return quanti;
}

/* Un dispositivo servito da un driver e' comparso. */
static void arrivato(const char *nome)
{
    Seguito *s = NULL;
    BlkInfo  dopo[16];
    char     punto[32];
    int      i, n, quanti;

    for (i = 0; i < MAX_SEGUITI; i++) if (!g_seg[i].usato) { s = &g_seg[i]; break; }
    if (s == NULL) {
        printf("automount: troppi dispositivi insieme, %s lo salto\n", nome);
        return;
    }

    /* ! IL NUMERO SI SCEGLIE PRIMA DI OCCUPARE LO SLOT. Segnandolo usato e
     * poi cercando il primo libero, questo stesso slot risultava gia' preso
     * con il numero 0 — che memset() aveva appena azzerato — e la PRIMA
     * chiavetta finiva in DRIVE1. Un difetto che si vede solo guardando il
     * nome del punto di montaggio, perche' funziona tutto lo stesso. */
    n = numero_libero();

    memset(s, 0, sizeof(*s));
    s->usato  = 1;
    s->visto  = 1;
    s->numero = n;
    strncpy(s->nome, nome, sizeof(s->nome) - 1);

    /* ! LA SCANSIONE VA CHIESTA DA QUI, e non la puo' fare il driver: lui
     * leggerebbe il proprio disco e si aspetterebbe da solo. Vedi blkr3.h. */
    n = blk_scansiona(nome);

    if (n < 0) {
        /* ! LO SLOT SI TIENE ANCHE QUANDO LA LETTURA FALLISCE. Liberandolo,
         * il giro dopo il dispositivo risultava di nuovo NUOVO: «e' comparso
         * usb0», «non riesco a leggerne la tabella», una volta al secondo,
         * per sempre. Un sorvegliante parla quando cambia qualcosa, e un
         * errore che si ripete identico non e' un cambiamento.
         *
         * Si riprova lo stesso, in silenzio: una chiavetta appena infilata
         * puo' non essere pronta al primo giro. Vedi riprova(). */
        s->tentativi = 1;
        return;
    }

    if (n == 0) {
        /* Nessuna tabella: il volume e' tutto il dispositivo. */
        snprintf(punto, sizeof(punto), "%s/USB%d", RADICE, s->numero);
        monta(s, nome, punto);
    } else {
        /* ! L'ELENCO SI RILEGGE, e questa e' costata una prova. Le partizioni
         * NON esistevano quando abbiamo guardato: le ha appena create
         * blk_scansiona(), un attimo fa. Cercarle nella copia di prima vuol
         * dire non trovarne nessuna e dire «niente da montare» su un disco
         * partizionato benissimo. */
        quanti = elenco(dopo, 16);

        for (i = 0; i < quanti; i++) {
            const char *p = dopo[i].nome;
            unsigned int l = (unsigned int)strlen(nome);

            if (dopo[i].tipo != TIPO_PART) continue;
            if (strncmp(p, nome, l) != 0 || p[l] != 'p') continue;

            punto_partizione(punto, sizeof(punto), s, p + l + 1);
            monta(s, p, punto);
        }
    }

    /* ! IL «NIENTE DA MONTARE» SI DICE UNA VOLTA SOLA, ALLA FINE. Dirlo al
     * primo giro e poi riprovare vorrebbe dire annunciare una resa e poi
     * continuare a lavorare: lo dice riprova(), quando i tentativi sono
     * finiti davvero. */
    if (s->n_punti == 0 && !s->altrui) s->tentativi = 1;
}

/* La seconda occasione, e le tre dopo. Stessa strada di arrivato(), ma senza
 * annunci: chi legge il log ha gia' visto «e' comparso», e quello che gli
 * interessa e' se alla fine e' stato montato oppure no.
 *
 * ! E SI SMETTE DI PROVARE. Cinque giri sono cinque secondi: se dopo cinque
 * secondi la tabella non si legge, non e' un dispositivo lento, e' un
 * dispositivo che non risponde. Continuare vorrebbe dire una syscall al
 * secondo per sempre su un supporto rotto. */
static void riprova(Seguito *s)
{
    BlkInfo dopo[16];
    char    punto[32];
    int     i, n, quanti;

    s->tentativi++;
    n = blk_scansiona(s->nome);

    if (n < 0) {
        if (s->tentativi >= TENTATIVI_MAX)
            printf("automount: %s: la tabella non si legge (%d), lascio "
                   "perdere\n", s->nome, n);
        return;
    }

    if (n == 0) {
        snprintf(punto, sizeof(punto), "%s/USB%d", RADICE, s->numero);
        monta(s, s->nome, punto);
    } else {
        quanti = elenco(dopo, 16);

        for (i = 0; i < quanti; i++) {
            const char  *p = dopo[i].nome;
            unsigned int l = (unsigned int)strlen(s->nome);

            if (dopo[i].tipo != TIPO_PART) continue;
            if (strncmp(p, s->nome, l) != 0 || p[l] != 'p') continue;

            punto_partizione(punto, sizeof(punto), s, p + l + 1);
            monta(s, p, punto);
        }
    }

    if (s->n_punti == 0 && s->tentativi >= TENTATIVI_MAX)
        printf("automount: %s: niente da montare\n", s->nome);
}

/* Rende 1 se su `punto` c'e' ancora qualcosa montato. */
static int ancora_montato(const char *punto)
{
    MountInfo    m[4];
    unsigned int start = 0;
    int          n, i;

    while ((n = mountinfo(m, 4, start)) > 0) {
        for (i = 0; i < n; i++)
            if (strcmp(m[i].punto, punto) == 0) return 1;
        start += (unsigned int)n;
        if (n < 4) break;
    }
    return 0;
}

/* Un dispositivo e' sparito: il driver che lo serviva se n'e' andato, oppure
 * qualcuno lo ha tolto di mezzo con `eject`.
 *
 * ! E I DUE CASI NON SI RACCONTANO ALLO STESSO MODO. Da quando c'e' `eject`, il
 * caso normale e' che i punti siano GIA' smontati: e' proprio quello che eject
 * fa prima di ritirare il dispositivo. Provare a smontarli lo stesso e
 * annunciare «non si smonta (qualcuno ci sta dentro?)» accusa l'utente di una
 * cosa che non ha fatto, e manda a cercare un file aperto che non c'e'. */
static void sparito(Seguito *s)
{
    int i;

    for (i = 0; i < s->n_punti; i++) {
        if (!ancora_montato(s->punto[i])) {
            if (g_verboso) printf("automount: %s era gia' smontato\n", s->punto[i]);
            continue;
        }
        if (umount(s->punto[i]) == 0) printf("automount: smontato %s\n", s->punto[i]);
        else printf("automount: %s non si smonta (qualcuno ci sta dentro?)\n",
                    s->punto[i]);
    }

    printf("automount: %s non c'e' piu'\n", s->nome);
    s->usato = 0;
}

/* Un giro: rilegge l'elenco e agisce sulle differenze. */
static void giro(void)
{
    BlkInfo b[16];
    int     quanti, i;

    /* L'elenco intero, in una volta: confrontarlo a pezzi vorrebbe dire
     * decidere «e' sparito» su meta' della verita'. */
    quanti = elenco(b, 16);

    for (i = 0; i < MAX_SEGUITI; i++) g_seg[i].visto = 0;

    for (i = 0; i < quanti; i++) {
        Seguito *s;

        if (b[i].tipo != TIPO_RING3) continue;

        s = trova(b[i].nome);
        if (s != NULL) {
            /* ! UN DISPOSITIVO GUASTO VALE COME SPARITO. Il driver che lo
             * serviva e' morto mentre era montato: il kernel tiene lo slot
             * occupato apposta (o il prossimo dispositivo lo riuserebbe sotto
             * un montaggio aperto), quindi dall'elenco non se ne va. Ma li'
             * dentro non si legge piu' niente, e lasciarlo montato vuol dire
             * un /USB/USB0 che risponde «errore di I/O» per sempre. */
            if (!b[i].guasto) s->visto = 1;
            else if (g_verboso) printf("automount: %s e' guasto\n", b[i].nome);
            continue;
        }

        /* Comparso guasto: non lo si monta nemmeno. */
        if (b[i].guasto) continue;

        printf("automount: e' comparso %s (%u settori)\n",
               b[i].nome, b[i].settori_lo);
        arrivato(b[i].nome);
    }

    for (i = 0; i < MAX_SEGUITI; i++)
        if (g_seg[i].usato && !g_seg[i].visto) sparito(&g_seg[i]);

    /* Chi c'e' ancora ma non e' montato: un altro tentativo, in silenzio. */
    for (i = 0; i < MAX_SEGUITI; i++)
        if (g_seg[i].usato && g_seg[i].visto &&
            g_seg[i].n_punti == 0 && g_seg[i].tentativi > 0 && !g_seg[i].altrui &&
            g_seg[i].tentativi < TENTATIVI_MAX)
            riprova(&g_seg[i]);
}

/* (@EXTASKBAR, 16 October 2026) the USB item of the status bar: what is
 * mounted right now - "USB0 Connected", "USBx2 mounted", "USB none" */
static void voce_barra(void)
{
    char t[EXTB_VOCE_TESTO];
    int  i, n = 0, primo = -1;

    for (i = 0; i < MAX_SEGUITI; i++)
        if (g_seg[i].usato && g_seg[i].visto && g_seg[i].n_punti > 0) {
            if (primo < 0) primo = g_seg[i].numero;
            n++;
        }
    if (n == 0)      strcpy(t, "USB none");
    else if (n == 1) snprintf(t, sizeof(t), "USB%d Connected", primo);
    else             snprintf(t, sizeof(t), "USBx%d mounted", n);   /* 15 columns: one left for the separator */
    extaskbar_voce("USB", 15, t, 0);
}

int main(int argc, char **argv)
{
    int una_sola = 0, i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) { g_verboso = 1; continue; }
        if (strcmp(argv[i], "-1") == 0) { una_sola = 1; continue; }
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            aiuto();
            return 0;
        }
        printf("automount: non conosco '%s'. Prova -h.\n", argv[i]);
        return 1;
    }

    memset(g_seg, 0, sizeof(g_seg));

    g_radice_ok = radice_pronta();
    if (!g_radice_ok) return 1;

    if (una_sola) { giro(); return 0; }

    printf("automount: guardo i dispositivi. Le chiavette finiscono in %s.\n",
           RADICE);

    for (;;) {
        giro();
        voce_barra();
        usleep(PERIODO_MS * 1000);
    }
}
