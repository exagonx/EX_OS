/* =============================================================================
 * drivers/audio/audio_comune.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * LA META' COMUNE DI OGNI DRIVER AUDIO — anello, protocollo, prove, main()
 *
 * Qui c'e' tutto cio' che non dipende dalla scheda: la zona di memoria
 * condivisa, la copia dall'anello al buffer del DMA, il ciclo del server, e
 * le prove di collaudo che `audio -i` chiede appena trovata la scheda.
 * I registri stanno nell'altra meta' — vedi audio_dorso.h.
 *
 * -----------------------------------------------------------------------------
 * ! IL PERCORSO CALDO, per intero, in sei righe
 *
 *   il client scrive i campioni nell'anello e alza `scritto`
 *   la scheda finisce una meta' del proprio buffer e alza l'IRQ
 *   il kernel lo consegna come messaggio IPC
 *   il dorso azzera lo stato della scheda e dice quale meta' si e' liberata
 *   il comune ci copia dentro i byte dell'anello e alza `suonato`
 *   irq_done() riapre la linea
 *
 * Non c'e' altro, e non deve entrarci altro: ogni cosa aggiunta qui la si
 * paga a ogni meta' buffer, decine di volte al secondo, dentro il tempo che
 * separa il suono dal ronzio.
 *
 * -----------------------------------------------------------------------------
 * ! DURANTE UNA PROVA IL DRIVER E' ANCHE IL PROPRIO CLIENT
 *
 * `scritto` e' il campo del client, e nel resto della vita del driver non si
 * tocca. Durante una prova di collaudo pero' il client non esiste: `audio -i`
 * gira sulla macchina appena accesa, dove non c'e' un file .wav da suonare
 * ne' un programma che lo suoni. Allora il driver genera i campioni e li
 * immette nell'anello esattamente come farebbe un gioco — stesse formule,
 * stesso ordine, stesso anello. E' apposta: una prova che seguisse un
 * percorso diverso da quello vero non proverebbe il percorso vero.
 * ============================================================================= */

#include "libc.h"
#include "audio_proto.h"
#include "audio_dorso.h"

/* =============================================================================
 * Stato del servizio
 * ========================================================================== */
static const AudioDorso *D;

static AudioInfo      g_info;
static AudioFormato   g_fmt;

/* ! ONE RING PER PROGRAM, MIXED HERE (D20b, 9 December 2026): the card
 * served one program and the second got -EBUSY - Exilla went mute while the
 * desktop's sound or explayer played. Each program gets its own zone (a
 * name nobody can guess, from the answer: every client reads e.zona) and
 * writes the format it asked; riempi_meta adds them up in the card's
 * format. The first program alone opens the card in ITS format and is
 * copied as before, with no conversion. In the common half, not a mixer
 * process: one hop less in the hot path, and every card gets it. */
typedef struct {
    unsigned int   prog;            /* the program (group leader); 0 = free */
    void          *zona;
    char           nome[16];        /* the zone's, told at every APRI */
    AudioAnello   *anello;
    unsigned char *dati;
    AudioFormato   fmt;             /* what the program writes */
    unsigned int   stato;           /* AUDIO_ST_* of this program */
    unsigned int   via_ms;
    unsigned int   acc;             /* resampling: < the card's rate */
    int            cur[2], nxt[2];  /* the input frames around the output */
    unsigned int   innescato;       /* nxt holds a real frame */
} Cliente;

#define PROG_DRIVER 0xFFFFFFFFu     /* the collaudo's own ring */

static Cliente       *g_cli       = 0;
static unsigned int   g_cli_posti = 0;
static unsigned int   g_zona_n    = 0;  /* zone names: a counter after the random part */
static unsigned int   g_mortivisti = 0; /* uptime of the last check for dead programs */
static int           *g_mix       = 0;  /* one half of the card, as ints */
static unsigned int   g_mix_posti = 0;

/* the collaudo's generator writes here: the PROG_DRIVER ring */
static AudioAnello   *g_anello = 0;
static unsigned char *g_dati   = 0;

static unsigned char *g_dma      = 0;   /* il buffer che legge la scheda */
static unsigned int   g_dma_byte = 0;
static unsigned int   g_meta     = 0;   /* g_dma_byte / 2 */

static unsigned int   g_stato   = AUDIO_ST_CHIUSO;  /* the card's */

/* ! IL CLIENT E' UN PROGRAMMA, NON UN FILO. Un messaggio porta il pid del filo
 * che l'ha mandato, e un lettore vero apre l'anello da un filo e lo avvia da
 * un altro: Firefox chiede APRI dal filo che crea il flusso e VIA da quello
 * che lo riempie, VLC lo stesso. Confrontando i pid dei fili, VIA, FERMA e
 * CHIUDI di quegli altri fili si buttavano senza una parola: la scheda non
 * partiva, l'anello si riempiva e il lettore restava fermo per sempre
 * (3 novembre 2026). */
static unsigned int programma_di(unsigned int pid)
{
    int g = proc_gruppo((int)pid);
    return g > 0 ? (unsigned int)g : pid;
}
static unsigned int   g_irq_n   = 0;    /* interrupt contati da via() */
static unsigned int   g_via_ms  = 0;
static unsigned int   g_volume  = 80;

/* =============================================================================
 * IL SINTETIZZATORE SOFTWARE — perche' il MIDI non e' un privilegio dell'ISA
 *
 * Una Sound Blaster ha l'OPL a bordo: il MIDI lo suona il silicio. Una scheda
 * PCI — ES1371, AC'97, HD Audio — NON HA NESSUN SINTETIZZATORE. Ha una porta
 * MIDI (una UART) a cui si puo' attaccare una tastiera, e basta: se non c'e'
 * niente attaccato, i byte escono e non li sente nessuno.
 *
 * ! ALLORA IL MIDI SU UNA SCHEDA MODERNA O LO FA IL PROCESSORE O NON ESISTE.
 * E' cosi' su qualunque sistema operativo di oggi, ed e' il motivo per cui
 * questa parte sta nella meta' COMUNE e non dentro un driver: le note si
 * traducono in campioni, e i campioni li sa suonare qualunque scheda che
 * faccia PCM — cioe' tutte.
 *
 * Quello che c'e' qui e' minimo e dichiarato: otto voci, un'onda di seno con
 * una terza armonica per non sembrare un fischio, attacco immediato e
 * spegnimento esponenziale. Non e' un campionatore e non legge SoundFont: e'
 * la differenza fra «il MIDI si sente» e «il MIDI non si sente», che e' la
 * sola differenza che conta finche' qualcuno non scrive la tavola d'onde.
 *
 * ! IL SINTETIZZATORE SI PRENDE L'USCITA PCM, e non puo' essere altrimenti:
 * la scheda ha un flusso solo. Se un programma sta gia' suonando, il MIDI
 * viene ignorato invece di interrompere cio' che si sente — mescolarli
 * vorrebbe dire un mixer, che e' un lavoro vero e non una riga.
 * ========================================================================== */
#define VOCI_MAX        8
#define SINT_RATE       22050
#define SINT_CODA_MS    1500    /* dopo l'ultima nota, quanto si resta accesi */

typedef struct {
    unsigned int attiva;
    unsigned int nota;
    unsigned int canale;
    unsigned int fase;          /* 16.16 dentro la tavola del seno */
    unsigned int passo;
    unsigned int ampiezza;      /* 0..65535, scende da sola */
    unsigned int calo;          /* quanto scende a ogni campione */
} Voce;

static Voce         g_voci[VOCI_MAX];
static unsigned int g_sint_attivo = 0;
static unsigned int g_sint_ultimo = 0;      /* uptime dell'ultimo evento */

/* =============================================================================
 * Il silenzio non e' zero — dipende da come sono fatti i campioni
 *
 * A 8 bit i campioni sono SENZA SEGNO: il centro e' 0x80, e riempire di zeri
 * vorrebbe dire tenere il cono dell'altoparlante tutto da una parte. Si sente
 * come uno schiocco all'inizio e uno alla fine di ogni suono. A 16 bit sono
 * con segno e il centro e' davvero 0.
 * ========================================================================== */
static int silenzio(void)
{
    return (g_fmt.bit == 8) ? 0x80 : 0x00;
}

/* =============================================================================
 * riempi_meta — dall'anello del client al buffer della scheda
 *
 * ! DUE memcpy E NON UN CICLO DI BYTE. L'anello gira, quindi i byte che
 * servono possono stare a cavallo della fine: sono al massimo due tratti
 * contigui. Copiarli byte per byte con un AND a ogni passo costava, misurato
 * su una meta' da 16 KB, piu' del tempo che separa due interrupt a 44100 Hz
 * su una macchina lenta — cioe' il ronzio.
 * ========================================================================== */
static void sint_genera(unsigned char *dst, unsigned int byte);
static void sint_tutte_giu(void);

static int silenzio_di(const AudioFormato *f)
{
    return (f->bit == 8) ? 0x80 : 0x00;
}

/* one frame of c's ring as 16-bit samples in the card's channels */
static void leggi_frame(Cliente *c, int out[2])
{
    unsigned int m = c->anello->byte - 1, t = c->anello->suonato & m;
    int s0, s1;

    if (c->fmt.bit == 8) {
        s0 = ((int)c->dati[t] - 128) << 8;
        s1 = c->fmt.canali == 2 ? ((int)c->dati[(t + 1) & m] - 128) << 8 : s0;
    } else {
        s0 = (short)(c->dati[t] | (c->dati[(t + 1) & m] << 8));
        s1 = c->fmt.canali == 2 ?
             (short)(c->dati[(t + 2) & m] | (c->dati[(t + 3) & m] << 8)) : s0;
    }
    c->anello->suonato += (c->fmt.bit / 8) * c->fmt.canali;
    if (g_fmt.canali == 1) out[0] = out[1] = (s0 + s1) / 2;
    else { out[0] = s0; out[1] = s1; }
}

/* adds `frames` card frames of c into g_mix: linear interpolation with an
 * integer accumulator (a driver has no 64-bit division: no libgcc) */
static void mescola(Cliente *c, unsigned int frames)
{
    unsigned int r_in = c->fmt.rate, r_out = g_fmt.rate;
    unsigned int bpf  = (c->fmt.bit / 8) * c->fmt.canali;
    unsigned int inv  = (256u << 16) / r_out, i, k, ch = g_fmt.canali;
    int         *m    = g_mix;

    if (!c->innescato) {
        if (AUDIO_PIENO(c->anello) < bpf) { c->anello->sottoflussi++; return; }
        leggi_frame(c, c->nxt);
        c->cur[0] = c->nxt[0]; c->cur[1] = c->nxt[1];
        c->acc = 0; c->innescato = 1;
    }
    for (i = 0; i < frames; i++) {
        int frac = (int)((c->acc * inv) >> 16);         /* 0..255 */

        for (k = 0; k < ch; k++)
            m[i * ch + k] += c->cur[k] + (((c->nxt[k] - c->cur[k]) * frac) >> 8);
        c->acc += r_in;
        while (c->acc >= r_out) {
            c->acc -= r_out;
            c->cur[0] = c->nxt[0]; c->cur[1] = c->nxt[1];
            if (AUDIO_PIENO(c->anello) < bpf) {
                /* the program fell behind: silence from here, counted */
                c->anello->sottoflussi++;
                c->innescato = 0;
                return;
            }
            leggi_frame(c, c->nxt);
        }
    }
}

static void riempi_meta(unsigned int h)
{
    unsigned char *dst = g_dma + h * g_meta;
    unsigned int   n   = g_meta;
    unsigned int   pronti, primo, testa, i, quanti = 0;
    Cliente       *solo = 0;

    /* ! IL SINTETIZZATORE SCAVALCA L'ANELLO. Quando suona lui non c'e' un
     * client che riempie: le note diventano campioni qui, un pezzo per volta,
     * e l'anello non c'entra. Vedi il blocco del sintetizzatore piu' sopra. */
    if (g_sint_attivo) { sint_genera(dst, n); return; }

    for (i = 0; i < g_cli_posti; i++)
        if (g_cli[i].prog && g_cli[i].stato == AUDIO_ST_SUONA) { quanti++; solo = &g_cli[i]; }

    if (quanti == 0) { memset(dst, silenzio(), n); return; }

    if (quanti > 1 || solo->fmt.rate != g_fmt.rate || solo->fmt.canali != g_fmt.canali ||
        solo->fmt.bit != g_fmt.bit) {
        unsigned int bps = g_fmt.bit / 8, campioni = n / bps;
        unsigned int frames = campioni / g_fmt.canali;

        memset(g_mix, 0, campioni * sizeof(int));
        for (i = 0; i < g_cli_posti; i++)
            if (g_cli[i].prog && g_cli[i].stato == AUDIO_ST_SUONA) mescola(&g_cli[i], frames);
        for (i = 0; i < frames * g_fmt.canali; i++) {
            int v = g_mix[i];

            if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
            if (bps == 1) dst[i] = (unsigned char)((v >> 8) + 128);
            else { dst[2 * i] = (unsigned char)v; dst[2 * i + 1] = (unsigned char)(v >> 8); }
        }
        if (i * bps < n) memset(dst + i * bps, silenzio(), n - i * bps);
        return;
    }

    /* one program in the card's format: copied as it always was */
    pronti = AUDIO_PIENO(solo->anello);
    if (pronti > n) pronti = n;

    if (pronti > 0) {
        testa = solo->anello->suonato & (solo->anello->byte - 1);
        primo = solo->anello->byte - testa;      /* fino alla fine dell'anello */
        if (primo > pronti) primo = pronti;

        memcpy(dst, solo->dati + testa, primo);
        if (pronti > primo) memcpy(dst + primo, solo->dati, pronti - primo);

        /* ! SI ALZA DOPO AVER COPIATO. `suonato` e' il permesso che il driver
         * da' al client di riscrivere quei byte: alzarlo prima vorrebbe dire
         * autorizzarlo a sovrascrivere campioni che stiamo ancora leggendo. */
        solo->anello->suonato += pronti;
    }

    if (pronti < n) {
        memset(dst + pronti, silenzio(), n - pronti);
        /* Sottoflusso: il client non ha tenuto il passo. Si conta e si va
         * avanti — fermare il DMA farebbe uno schiocco e costringerebbe a
         * riavviarlo, che e' peggio di un buco di silenzio. */
        solo->anello->sottoflussi++;
    }
}

/* =============================================================================
 * La scheda: aperta dal primo programma, chiusa dall'ultimo
 * ========================================================================== */
static int carta_apri(const AudioFormato *f)
{
    unsigned int servono;

    if (g_stato == AUDIO_ST_SUONA) D->ferma();
    g_fmt = *f;
    if (D->apri(&g_fmt, &g_dma, &g_dma_byte) < 0) { g_stato = AUDIO_ST_CHIUSO; return -1; }
    g_meta = g_dma_byte / 2;
    servono = g_meta / (g_fmt.bit == 8 ? 1 : 2) + 2;
    if (servono > g_mix_posti) {
        int *nuovo = (int *)malloc(servono * sizeof(int));

        if (!nuovo) { D->chiudi(); g_stato = AUDIO_ST_CHIUSO; return -1; }
        free(g_mix);
        g_mix = nuovo; g_mix_posti = servono;
    }
    memset(g_dma, silenzio(), g_dma_byte);
    g_stato = AUDIO_ST_PRONTO;
    g_irq_n = 0;
    return 0;
}

static void carta_via(void)
{
    if (g_stato == AUDIO_ST_CHIUSO || g_stato == AUDIO_ST_SUONA) return;

    /* ! LE DUE META' SI RIEMPIONO PRIMA DI PARTIRE. Avviare il DMA su un
     * buffer non ancora riempito vuol dire che la prima cosa che esce
     * dall'altoparlante e' cio' che c'era in quella pagina — e non e'
     * silenzio, e' rumore, ed e' forte. */
    riempi_meta(0);
    riempi_meta(1);

    g_irq_n  = 0;
    g_via_ms = uptime_ms();
    g_stato  = AUDIO_ST_SUONA;
    D->via();
}

static void carta_ferma(void)
{
    if (g_stato != AUDIO_ST_SUONA) return;
    D->ferma();
    g_stato = AUDIO_ST_FERMO;
}

static void carta_chiudi(void)
{
    if (g_stato == AUDIO_ST_CHIUSO) return;
    carta_ferma();
    D->chiudi();
    g_stato = AUDIO_ST_CHIUSO;
}

/* =============================================================================
 * I programmi
 * ========================================================================== */
static Cliente *cli_di(unsigned int prog)
{
    unsigned int i;

    for (i = 0; i < g_cli_posti; i++) if (g_cli[i].prog == prog) return &g_cli[i];
    return 0;
}

static unsigned int cli_aperti(const Cliente *tranne)
{
    unsigned int i, n = 0;

    for (i = 0; i < g_cli_posti; i++) if (g_cli[i].prog && &g_cli[i] != tranne) n++;
    return n;
}

static unsigned int cli_suonano(void)
{
    unsigned int i, n = 0;

    for (i = 0; i < g_cli_posti; i++)
        if (g_cli[i].prog && g_cli[i].stato == AUDIO_ST_SUONA) n++;
    return n;
}

/* a free place, the table grows as programs come (no ceiling) */
static Cliente *cli_nuovo(unsigned int prog)
{
    unsigned int i, posti;
    Cliente     *t;

    for (i = 0; i < g_cli_posti; i++)
        if (!g_cli[i].prog) { memset(&g_cli[i], 0, sizeof(Cliente)); g_cli[i].prog = prog; return &g_cli[i]; }
    posti = g_cli_posti ? g_cli_posti * 2 : 4;
    t = (Cliente *)realloc(g_cli, posti * sizeof(Cliente));
    if (!t) return 0;
    memset(t + g_cli_posti, 0, (posti - g_cli_posti) * sizeof(Cliente));
    g_cli = t;
    i = g_cli_posti; g_cli_posti = posti;
    g_cli[i].prog = prog;
    return &g_cli[i];
}

/* the program's zone: "au" + 32 random bits + a counter, created here only */
static int cli_zona(Cliente *c)
{
    ShmZona      z;
    unsigned int caso = 0, giri;

    if (getrandom(&caso, sizeof(caso), 0) != (ssize_t)sizeof(caso)) caso = uptime_ms() * 2654435761u;
    for (giri = 0; giri < 8; giri++) {
        memset(&z, 0, sizeof(z));
        snprintf(z.nome, sizeof(z.nome), "au%08x%05x", caso, (g_zona_n++) & 0xFFFFFu);
        z.byte = AUDIO_ZONA_BYTE;
        /* ! 0666 as the one zone was (kernel 0.367): who may play is the IPC's
         * console filter; the name is the program's only */
        z.flag = SHM_CREA | SHM_ESCL | SHM_MODO(0666);
        if (shm_apri(&z) == 0) break;
    }
    if (giri == 8) return -1;
    c->zona   = (void *)z.virt;
    c->anello = (AudioAnello *)z.virt;
    c->dati   = (unsigned char *)z.virt + AUDIO_DATI_OFF;
    memset(c->anello, 0, sizeof(*c->anello));
    c->anello->magia    = AUDIO_ANELLO_MAGIA;
    c->anello->byte     = AUDIO_ANELLO_BYTE;
    c->anello->dati_off = AUDIO_DATI_OFF;
    strcpy(c->nome, z.nome);
    return 0;
}

static void cli_ferma(Cliente *c)
{
    if (c->stato != AUDIO_ST_SUONA) return;
    c->stato = AUDIO_ST_FERMO;
    c->anello->stato = AUDIO_ST_FERMO;
    if (!cli_suonano()) carta_ferma();
}

static void cli_chiudi(Cliente *c)
{
    cli_ferma(c);
    if (c->zona) { c->anello->stato = AUDIO_ST_CHIUSO; shm_chiudi(c->zona); }
    memset(c, 0, sizeof(*c));
    if (!cli_aperti(0) && !g_sint_attivo) carta_chiudi();
}

static int cli_apri(unsigned int prog, const AudioFormato *f, AudioEsito *out)
{
    Cliente *c;

    memset(out, 0, sizeof(*out));

    /* ! IL SINTETIZZATORE MOLLA L'USCITA A CHI APRE DAVVERO. Senza questa
     * riga un programma che chiede di suonare mentre una nota MIDI sta
     * ancora spegnendosi otteneva l'anello, ci scriveva dentro, e non
     * sentiva niente: riempi_meta continuava a generare le voci invece di
     * copiare i suoi campioni. */
    if (g_sint_attivo) {
        g_sint_attivo = 0;
        sint_tutte_giu();
    }

    c = cli_di(prog);
    if (!c && !(c = cli_nuovo(prog))) { out->esito = -ENOMEM; return -1; }
    if (c->stato == AUDIO_ST_SUONA) cli_ferma(c);

    /* ! THE PROGRAM GETS WHAT IT ASKS, the driver converts: an AC'97 has no
     * 8 bit, and `audio` wrote an 8-bit mono WAV into the 16-bit stereo ring
     * it was given - four times too fast. The card takes the format of the
     * first program (or the nearest it has); who matches it is copied */
    c->fmt.bit    = f->bit == 8 ? 8 : 16;
    c->fmt.canali = f->canali == 1 ? 1 : 2;
    c->fmt.rate   = f->rate < 1000 ? 1000 : f->rate > 192000 ? 192000 : f->rate;
    if (!cli_aperti(c) && carta_apri(&c->fmt) < 0) {
        memset(c, 0, sizeof(*c)); out->esito = -EINVAL; return -1;
    }
    if (prog == PROG_DRIVER) c->fmt = g_fmt;    /* the collaudo writes the card's */

    if (!c->zona && cli_zona(c) < 0) { cli_chiudi(c); out->esito = -ENOMEM; return -1; }

    /* I contatori ripartono: l'anello e' lo stesso, la riproduzione no. */
    c->anello->scritto     = 0;
    c->anello->suonato     = 0;
    c->anello->sottoflussi = 0;
    c->anello->rate        = c->fmt.rate;
    c->anello->canali      = c->fmt.canali;
    c->anello->bit         = c->fmt.bit;
    c->anello->stato       = AUDIO_ST_PRONTO;
    memset(c->dati, silenzio_di(&c->fmt), AUDIO_ANELLO_BYTE);
    c->stato     = AUDIO_ST_PRONTO;
    c->innescato = 0;

    out->esito       = 0;
    out->formato     = c->fmt;
    strcpy(out->zona, c->nome);
    out->zona_byte   = AUDIO_ZONA_BYTE;
    out->anello_byte = AUDIO_ANELLO_BYTE;
    out->dati_off    = AUDIO_DATI_OFF;
    return 0;
}

static void cli_via(Cliente *c)
{
    if (c->stato == AUDIO_ST_CHIUSO || c->stato == AUDIO_ST_SUONA) return;
    c->stato     = AUDIO_ST_SUONA;
    c->via_ms    = uptime_ms();
    c->innescato = 0;
    c->anello->stato = AUDIO_ST_SUONA;
    carta_via();
}

/* a program that died without CHIUDI must not keep the card going: looked
 * for at most once a second, at a message or an interrupt */
static void cli_togli_morti(void)
{
    unsigned int i, ora = uptime_ms();

    if (ora - g_mortivisti < 1000) return;
    g_mortivisti = ora;
    for (i = 0; i < g_cli_posti; i++)
        if (g_cli[i].prog && g_cli[i].prog != PROG_DRIVER && proc_gruppo((int)g_cli[i].prog) < 0)
            cli_chiudi(&g_cli[i]);
}
/* =============================================================================
 * IL GENERATORE — i campioni della prova, senza virgola mobile
 *
 * ! NIENTE sin(). Un driver e' collegato staticamente alla libc: tirarsi
 * dentro la matematica in virgola mobile per un tono di prova significa
 * qualche decina di KB in piu' su un floppy da 1.44 MB, e una FPU che sulle
 * macchine a cui questo sistema punta puo' anche non esserci.
 *
 * Al suo posto una tavola di 64 punti di seno, in numeri interi da -100 a
 * +100, percorsa con un accumulatore di fase in virgola FISSA: la frequenza
 * si ottiene sommando (64 * 65536 * hz / rate) a ogni campione e guardando i
 * 6 bit alti della parte intera. E' la stessa aritmetica di un sintetizzatore
 * vero, e sbaglia l'intonazione di meno di un centesimo di semitono.
 * ========================================================================== */
static const signed char g_seno[64] = {
       0,   10,   20,   29,   38,   47,   56,   63,
      71,   77,   83,   88,   92,   96,   98,  100,
     100,  100,   98,   96,   92,   88,   83,   77,
      71,   63,   56,   47,   38,   29,   20,   10,
       0,  -10,  -20,  -29,  -38,  -47,  -56,  -63,
     -71,  -77,  -83,  -88,  -92,  -96,  -98, -100,
    -100, -100,  -98,  -96,  -92,  -88,  -83,  -77,
     -71,  -63,  -56,  -47,  -38,  -29,  -20,  -10,
};

static unsigned int g_fase;     /* 16.16 dentro la tavola */
static unsigned int g_passo;
static unsigned int g_ampiezza; /* 0..100 */

static void gen_inizia(unsigned int hz, unsigned int ampiezza)
{
    g_fase     = 0;
    g_ampiezza = ampiezza;

    /* passo = 64 * 65536 * hz / rate.
     *
     * ! TUTTO A 32 BIT, E NON PER ELEGANZA. Un driver e' collegato senza
     * libgcc: una divisione a 64 bit diventa una chiamata a __udivdi3 che
     * non esiste, e il collegamento fallisce. Qui non serve: 64*65536 e'
     * 4194304, e per un tono di prova sotto i 1000 Hz il prodotto sta
     * largamente dentro i 32 bit. Sopra si taglia invece di traboccare —
     * un tono di prova a piu' di 1 kHz non l'ha chiesto nessuno. */
    if (hz > 1000) hz = 1000;
    g_passo    = (hz * 4194304u) / g_fmt.rate;
}

/* Immette `byte` campioni nell'anello, o quanti ce ne stanno. Rende quanti
 * ne ha immessi davvero. */
static unsigned int gen_versa(unsigned int byte)
{
    unsigned int libero = AUDIO_LIBERO(g_anello);
    unsigned int passo_campione = (g_fmt.bit / 8) * g_fmt.canali;
    unsigned int fatti = 0;
    unsigned int idx;
    int          v;

    if (byte > libero) byte = libero;
    byte -= byte % passo_campione;          /* mai mezzo campione */

    while (fatti < byte) {
        v = g_seno[(g_fase >> 16) & 63] * (int)g_ampiezza;   /* -10000..10000 */
        g_fase += g_passo;

        idx = (g_anello->scritto + fatti) & (g_anello->byte - 1);

        if (g_fmt.bit == 8) {
            int c = 128 + (v / 100);                          /* 28..228 */
            g_dati[idx] = (unsigned char)c;
            fatti++;
            if (g_fmt.canali == 2) {
                g_dati[(idx + 1) & (g_anello->byte - 1)] = (unsigned char)c;
                fatti++;
            }
        } else {
            int c = v * 3;                                    /* -30000..30000 */
            unsigned int i2 = idx;
            unsigned int k;
            for (k = 0; k < g_fmt.canali; k++) {
                g_dati[i2 & (g_anello->byte - 1)]       = (unsigned char)(c & 0xFF);
                g_dati[(i2 + 1) & (g_anello->byte - 1)] = (unsigned char)((c >> 8) & 0xFF);
                i2 += 2;
                fatti += 2;
            }
        }
    }

    /* ! SI ALZA ALLA FINE, quando i campioni ci sono gia'. E' la meta' di
     * client della regola scritta in audio_proto.h, e vale anche quando il
     * client e' il driver stesso. */
    g_anello->scritto += fatti;
    return fatti;
}

/* =============================================================================
 * IL SINTETIZZATORE SOFTWARE — il corpo
 *
 * La frequenza di una nota MIDI: 440 Hz e' la nota 69, e ogni semitono
 * moltiplica per la radice dodicesima di due. Senza virgola mobile si fa con
 * UNA TABELLA DI DODICI e uno spostamento di bit: la tabella tiene le dodici
 * note dell'ottava piu' alta in millesimi di Hz, e per scendere di un'ottava
 * si divide per due. La precisione che resta e' meglio di un centesimo di
 * semitono, cioe' meglio di quanto un orecchio distingua.
 * ========================================================================== */

/* do..si dell'ottava che contiene la nota 120 (do9), in centesimi di Hz.
 * Da qui in giu' si divide per due a ogni ottava. */
static const unsigned int g_hz_ottava[12] = {
     837202,  886984,  939727,  995606, 1054808, 1117530,
    1183982, 1254385, 1328975, 1408000, 1491724, 1580427
};

static unsigned int nota_hz(unsigned int nota)
{
    unsigned int hz;
    int          giu;

    if (nota > 127) nota = 127;
    hz  = g_hz_ottava[nota % 12] / 100;         /* Hz nell'ottava di do9 */
    giu = 10 - (int)(nota / 12);                /* quante ottave scendere */
    while (giu > 0 && hz > 1) { hz >>= 1; giu--; }
    return hz ? hz : 1;
}

static void sint_nota_su(unsigned int canale, unsigned int nota, unsigned int vel)
{
    unsigned int i, libera = VOCI_MAX, hz;

    /* La stessa nota sullo stesso canale ricomincia invece di sommarsi:
     * un file che manda due «nota su» senza il «nota giu' » in mezzo — e
     * ce ne sono — raddoppierebbe il volume di quella nota sola. */
    for (i = 0; i < VOCI_MAX; i++) {
        if (g_voci[i].attiva && g_voci[i].nota == nota &&
            g_voci[i].canale == canale) { libera = i; break; }
    }
    if (libera == VOCI_MAX)
        for (i = 0; i < VOCI_MAX; i++) if (!g_voci[i].attiva) { libera = i; break; }
    if (libera == VOCI_MAX) {
        /* Tutte occupate: si scaccia la piu' spenta, che e' quella che si
         * sente di meno — l'unica scelta che non fa sparire una nota viva. */
        unsigned int peggio = 0;
        for (i = 1; i < VOCI_MAX; i++)
            if (g_voci[i].ampiezza < g_voci[peggio].ampiezza) peggio = i;
        libera = peggio;
    }

    hz = nota_hz(nota);
    /* ! IL PASSO SI CALCOLA SULLA FREQUENZA CONCESSA, non su SINT_RATE. Una
     * AC'97 non fa 22050 Hz: e' fissa a 48000, e chiedere 22050 ottiene 48000.
     * Un passo calcolato sul numero CHIESTO invece che su quello CONCESSO fa
     * suonare tutto una quinta piu' in basso — cioe' stonato in modo
     * uniforme, che e' il tipo di errore che si sente e non si spiega. */
    if (hz > g_fmt.rate / 3) hz = g_fmt.rate / 3;   /* niente alias */

    g_voci[libera].attiva   = 1;
    g_voci[libera].nota     = nota;
    g_voci[libera].canale   = canale;
    g_voci[libera].fase     = 0;
    g_voci[libera].passo    = (hz * 4194304u) / (g_fmt.rate ? g_fmt.rate : SINT_RATE);
    g_voci[libera].ampiezza = 8000 + vel * 400;              /* 0..~60000 */
    /* Spegnimento in circa un secondo e mezzo: una nota che non finisce mai
     * impasta tutto, una che finisce subito sembra un clic. */
    g_voci[libera].calo     = 20;

    g_sint_ultimo = uptime_ms();
}

static void sint_nota_giu(unsigned int canale, unsigned int nota)
{
    unsigned int i;

    for (i = 0; i < VOCI_MAX; i++) {
        if (g_voci[i].attiva && g_voci[i].nota == nota &&
            g_voci[i].canale == canale) {
            /* ! NON SI SPEGNE DI COLPO. Troncare un'onda a meta' periodo fa
             * un gradino, e un gradino e' uno schiocco: si accelera il calo
             * e la nota si spegne in qualche millisecondo. */
            g_voci[i].calo = 400;
        }
    }
    g_sint_ultimo = uptime_ms();
}

static void sint_tutte_giu(void)
{
    unsigned int i;
    for (i = 0; i < VOCI_MAX; i++) g_voci[i].attiva = 0;
}

/* ! SCRIVE NEL FORMATO CONCESSO, NON IN UNO SUO. Il sintetizzatore chiede
 * 22050 Hz mono a 8 bit perche' gli basta, ma una AC'97 concede 48000 stereo
 * a 16 bit e non tratta. Scrivere byte a 8 bit dentro un buffer che la scheda
 * legge a 16 produce rumore alla velocita' sbagliata — ed e' il genere di
 * guasto che sembra un problema del driver della scheda invece che di chi ha
 * riempito il buffer. */
static void sint_genera(unsigned char *dst, unsigned int byte)
{
    unsigned int i = 0, v;
    unsigned int bpc = (g_fmt.bit / 8) * g_fmt.canali;   /* byte per campione */

    if (bpc == 0) bpc = 1;

    while (i + bpc <= byte) {
        int somma = 0;
        unsigned int c;

        for (v = 0; v < VOCI_MAX; v++) {
            int  onda;
            unsigned int f;

            if (!g_voci[v].attiva) continue;

            f = g_voci[v].fase;
            /* La fondamentale piu' un terzo di terza armonica: costa una
             * seconda lettura di tabella e toglie al suono l'aria di fischio
             * che ha un seno puro. */
            onda  = g_seno[(f >> 16) & 63];
            onda += g_seno[((f * 3) >> 16) & 63] / 3;

            /* ! IL DIVISORE TIENE CONTO DELLA POLIFONIA, e non e' un numero
             * a caso. L'onda arriva a ±133 e l'ampiezza a 255: senza freno una
             * voce sola satura da sola, e le note tenute insieme — cioe' un
             * accordo, cioe' quello che c'e' in qualunque file MIDI — escono
             * come un raschio. Con questo, una voce sta a poco piu' di un
             * terzo del fondo scala e tre ci stanno dentro. Il taglio qui
             * sotto resta lo stesso: e' l'ultima difesa, non la prima. */
            somma += (onda * (int)(g_voci[v].ampiezza >> 8)) / 700;

            g_voci[v].fase += g_voci[v].passo;
            if (g_voci[v].ampiezza > g_voci[v].calo)
                g_voci[v].ampiezza -= g_voci[v].calo;
            else
                { g_voci[v].ampiezza = 0; g_voci[v].attiva = 0; }
        }

        /* ! LA SOMMA SI TAGLIA, NON SI LASCIA TRABOCCARE. Otto voci insieme
         * superano il fondo scala, e un valore che gira da +127 a -128 non
         * suona forte: suona ROTTO, con un raschio che si sente piu' della
         * musica. */
        if (somma >  127) somma =  127;
        if (somma < -127) somma = -127;

        if (g_fmt.bit == 8) {
            for (c = 0; c < g_fmt.canali; c++) dst[i + c] = (unsigned char)(128 + somma);
        } else {
            int s16 = somma * 256;
            for (c = 0; c < g_fmt.canali; c++) {
                dst[i + c * 2]     = (unsigned char)(s16 & 0xFF);
                dst[i + c * 2 + 1] = (unsigned char)((s16 >> 8) & 0xFF);
            }
        }
        i += bpc;
    }

    /* La coda che non fa un campione intero: silenzio, non avanzo. */
    while (i < byte) dst[i++] = (unsigned char)silenzio();
}

/* Accende l'uscita PCM per il sintetizzatore, se non la sta usando nessuno. */
static int sint_accendi(void)
{
    AudioFormato f;

    if (g_sint_attivo) return 0;

    /* ! UN PROGRAMMA CHE STA SUONANDO HA LA PRECEDENZA. La scheda ha un flusso
     * solo: il MIDI che si prende l'uscita interromperebbe cio' che si sente,
     * e chi ha mandato il file MIDI non lo saprebbe. */
    if (cli_aperti(0)) return -1;

    f.rate = SINT_RATE; f.canali = 1; f.bit = 8;
    if (carta_apri(&f) < 0) return -1;

    sint_tutte_giu();
    g_sint_attivo = 1;
    g_sint_ultimo = uptime_ms();
    carta_via();
    return 0;
}

static void sint_spegni_se_finito(void)
{
    unsigned int i;

    if (!g_sint_attivo) return;

    for (i = 0; i < VOCI_MAX; i++) if (g_voci[i].attiva) return;
    if (uptime_ms() - g_sint_ultimo < SINT_CODA_MS) return;

    g_sint_attivo = 0;
    carta_chiudi();
}

/* Il decodificatore MIDI comune: gli stessi messaggi che sb.c gira all'OPL,
 * qui diventano voci. Il running status c'e' perche' i file MIDI lo usano
 * quasi sempre — un file che sottintende lo stato e' la regola, non un caso. */
static unsigned char g_ms_stato = 0;
static unsigned char g_ms_arg[2];
static unsigned int  g_ms_n = 0;

static void sint_midi(const unsigned char *b, unsigned int n)
{
    unsigned int i;

    if (sint_accendi() < 0) return;

    for (i = 0; i < n; i++) {
        unsigned char c = b[i];

        if (c & 0x80) {
            if (c >= 0xF8) continue;            /* tempo reale: si ignora */
            g_ms_stato = c;
            g_ms_n     = 0;
            continue;
        }
        if (g_ms_stato == 0) continue;

        g_ms_arg[g_ms_n++] = c;
        {
            unsigned int quanti = ((g_ms_stato & 0xF0) == 0xC0 ||
                                   (g_ms_stato & 0xF0) == 0xD0) ? 1 : 2;
            if (g_ms_n < quanti) continue;
            g_ms_n = 0;

            switch (g_ms_stato & 0xF0) {
            case 0x90:
                if (g_ms_arg[1] == 0) sint_nota_giu(g_ms_stato & 0x0F, g_ms_arg[0]);
                else sint_nota_su(g_ms_stato & 0x0F, g_ms_arg[0], g_ms_arg[1]);
                break;
            case 0x80:
                sint_nota_giu(g_ms_stato & 0x0F, g_ms_arg[0]);
                break;
            case 0xB0:
                if (g_ms_arg[0] == 123 || g_ms_arg[0] == 120) sint_tutte_giu();
                break;
            default:
                break;
            }
        }
    }
}

/* =============================================================================
 * midi_manda — al silicio se ce n'e', al processore altrimenti
 *
 * ! IL BIVIO STA QUI E NON NEI DRIVER, apposta. Se ogni driver decidesse da
 * se' cosa fare di un byte MIDI, quello di una scheda senza sintetizzatore
 * dovrebbe portarsi dentro una copia del sintetizzatore software — e sarebbero
 * tre copie che divergono. Qui la domanda e' una sola: questa scheda ha un
 * sintetizzatore suo? Se si', i byte sono suoi; se no, diventano campioni.
 * ========================================================================== */
static void midi_manda(const unsigned char *b, unsigned int n)
{
    if (g_info.capacita & (AUDIO_CAP_MIDI_FM | AUDIO_CAP_MIDI_UART))
        D->midi(b, n);
    else
        sint_midi(b, n);
}

/* =============================================================================
 * Il servizio dell'interrupt
 * ========================================================================== */
static void servi_irq(unsigned int irq)
{
    int h = D->irq();

    if (h >= 0) {
        g_irq_n++;
        if (g_stato == AUDIO_ST_SUONA) riempi_meta((unsigned int)h);
    }
    irq_done(irq);
    cli_togli_morti();

    /* Il sintetizzatore si spegne da solo quando le note sono finite e la
     * coda e' passata: qui e' l'unico posto che viene attraversato di
     * sicuro mentre suona. */
    sint_spegni_se_finito();
}

/* =============================================================================
 * LE PROVE DI COLLAUDO
 *
 * Un solo motore per tutte: apri il formato, genera, suona per N ms
 * continuando a servire gli interrupt, ferma, e riferisci cio' che
 * l'hardware ha detto di se'.
 * ========================================================================== */
static void prova_pcm(const AudioProva *p, AudioProvaEsito *e)
{
    AudioFormato f;
    AudioEsito   ap;
    unsigned int fine, inizio, ultimo_av, cambi = 0, av;
    unsigned int chunk;
    IpcMessage   meta;
    unsigned char buf[64];

    if (p->quale == AUDIO_PROVA_PCM16) {
        f.rate = 44100; f.canali = 2; f.bit = 16;
    } else {
        f.rate = 22050; f.canali = 1; f.bit = 8;
    }

    /* the collaudo plays alone: with a program playing it would measure
     * the mixer, not the card */
    if (cli_aperti(0)) {
        e->esito = -EBUSY;
        strcpy(e->nota, "la scheda sta suonando per un programma");
        return;
    }
    if (cli_apri(PROG_DRIVER, &f, &ap) < 0) {
        e->esito = ap.esito;
        strcpy(e->nota, "la scheda non accetta questo formato");
        return;
    }
    g_anello = cli_di(PROG_DRIVER)->anello;
    g_dati   = cli_di(PROG_DRIVER)->dati;

    gen_inizia(440, p->muta ? 0 : 60);

    /* ! L'ANELLO SI RIEMPIE PRIMA DI PARTIRE, tutto. Una prova che parte con
     * l'anello vuoto misura il ritardo del generatore invece della scheda. */
    gen_versa(g_anello->byte);
    cli_via(cli_di(PROG_DRIVER));

    inizio    = uptime_ms();
    ultimo_av = D->avanzamento();
    fine      = inizio + (p->ms ? p->ms : 600);

    /* Il chunk di rialimentazione: un decimo di anello per volta, cioe' il
     * comportamento di un gioco che scrive quando gli avanza tempo. */
    chunk = g_anello->byte / 8;

    while (uptime_ms() < fine) {
        if (ipc_recv_timeout(&meta, buf, sizeof(buf), 5) == 0) {
            if (meta.sender_pid == IPC_SENDER_KERNEL &&
                meta.tipo == IPC_TYPE_IRQ_NOTIFY) {
                unsigned int irq = 0;
                if (meta.len >= sizeof(irq)) memcpy(&irq, buf, sizeof(irq));
                servi_irq(irq);
            }
            /* Le richieste di altri client, durante una prova, si perdono.
             * E' accettabile: la prova dura meno di un secondo e succede
             * una volta sola, all'installazione, quando client non ce ne
             * sono. Rispondere «occupato» costerebbe di piu' di quanto
             * valga. */
        }

        gen_versa(chunk);

        av = D->avanzamento();
        if (av != ultimo_av) { cambi++; ultimo_av = av; }
    }

    e->ms          = uptime_ms() - inizio;
    e->irq         = g_irq_n;
    e->avanzato    = cambi;
    e->sottoflussi = g_anello->sottoflussi;

    cli_ferma(cli_di(PROG_DRIVER));

    /* ! IL GIUDIZIO STA QUI, E NON NEL PROGRAMMA CHE CHIEDE. Chi ha scritto
     * nei registri e' l'unico che sa cosa doveva succedere; `audio` stampa
     * quello che gli si dice. */
    if (e->irq == 0 && e->avanzato == 0) {
        e->esito = -EIO;
        strcpy(e->nota, "la scheda non si e' mossa: ne' interrupt ne' DMA");
    } else if (e->irq == 0) {
        e->esito = -EIO;
        strcpy(e->nota, "il DMA gira ma l'interrupt non arriva: IRQ sbagliato");
    } else if (e->avanzato == 0) {
        e->esito = -EIO;
        strcpy(e->nota, "interrupt presenti ma il contatore DMA e' fermo");
    } else if (e->sottoflussi > 0) {
        e->esito = 0;
        strcpy(e->nota, "suona, ma la macchina fatica a tenere il passo");
    } else {
        e->esito = 0;
        strcpy(e->nota, "suona");
    }
}

/* Una scaletta breve: do, mi, sol, do. Se c'e' una MPU-401 la suona il
 * sintetizzatore esterno; se no la fa l'OPL del dorso. */
static void prova_midi(const AudioProva *p, AudioProvaEsito *e)
{
    static const unsigned char note[4] = { 60, 64, 67, 72 };
    unsigned char m[3];
    unsigned int  i, durata, inizio;

    if (!(g_info.capacita & (AUDIO_CAP_MIDI_FM | AUDIO_CAP_MIDI_UART |
                             AUDIO_CAP_MIDI_ONDA))) {
        e->esito = -ENODEV;
        strcpy(e->nota, "questa scheda non ha un sintetizzatore");
        return;
    }

    /* ! LA SONDA SI FA SOLO SE IL SINTETIZZATORE E' DI SILICIO. Chiedere a
     * quello software se «risponde» sarebbe chiedere al driver se e' se
     * stesso: una domanda che non puo' dire di no, cioe' una prova che non
     * prova niente. Per il software la prova vera e' che dall'altoparlante
     * escano le note, e quella la fa la parte PCM. */
    if ((g_info.capacita & (AUDIO_CAP_MIDI_FM | AUDIO_CAP_MIDI_UART)) &&
        D->midi_vivo() < 0) {
        e->esito = -EIO;
        strcpy(e->nota, "il sintetizzatore non risponde alla sonda");
        return;
    }

    inizio = uptime_ms();
    durata = (p->ms ? p->ms : 800) / 4;

    /* Program change: 0x50 = «lead 1 (square)», che si sente su qualunque
     * sintetizzatore e non si confonde con il silenzio. */
    m[0] = 0xC0; m[1] = 0x50;
    midi_manda(m, 2);

    for (i = 0; i < 4; i++) {
        m[0] = 0x90; m[1] = note[i]; m[2] = p->muta ? 0 : 100;   /* nota su */
        midi_manda(m, 3);

        /* ! MENTRE LA NOTA SUONA SI CONTINUA A SERVIRE GLI INTERRUPT. Con il
         * sintetizzatore software le note SONO campioni: una usleep che non
         * riempie le meta' del buffer lascerebbe suonare la stessa meta' per
         * tutta la nota, e si sentirebbe un ronzio invece della scaletta. */
        {
            unsigned int fino = uptime_ms() + durata;
            IpcMessage    m2;
            unsigned char b2[64];

            while (uptime_ms() < fino) {
                if (ipc_recv_timeout(&m2, b2, sizeof(b2), 5) == 0 &&
                    m2.sender_pid == IPC_SENDER_KERNEL &&
                    m2.tipo == IPC_TYPE_IRQ_NOTIFY && m2.len >= 4) {
                    unsigned int q = 0;
                    memcpy(&q, b2, 4);
                    servi_irq(q);
                }
            }
        }

        m[0] = 0x80; m[1] = note[i]; m[2] = 0;                   /* nota giu' */
        midi_manda(m, 3);
    }

    e->ms    = uptime_ms() - inizio;
    e->esito = 0;
    if (g_info.capacita & AUDIO_CAP_MIDI_UART)
        strcpy(e->nota, "quattro note mandate alla MPU-401");
    else if (g_info.capacita & AUDIO_CAP_MIDI_FM)
        strcpy(e->nota, "quattro note sulla sintesi FM");
    else
        strcpy(e->nota, "quattro note sul sintetizzatore software");
}

static void prova_esegui(const AudioProva *p, AudioProvaEsito *e)
{
    memset(e, 0, sizeof(*e));
    e->quale = p->quale;

    switch (p->quale) {
    case AUDIO_PROVA_PCM8:
    case AUDIO_PROVA_PCM16:
    case AUDIO_PROVA_FLUSSO:
        prova_pcm(p, e);
        break;
    case AUDIO_PROVA_MIDI:
        prova_midi(p, e);
        break;
    default:
        e->esito = -EINVAL;
        strcpy(e->nota, "prova sconosciuta");
        break;
    }
}

/* =============================================================================
 * main — comune a tutti i driver audio
 * ========================================================================== */
static void uso(void)
{
    printf("uso: /dev/%s.drv [-i] [opzioni della scheda]\n", D->nome);
    printf("     -i         sonda e basta: dice cosa ha trovato ed esce\n");
    printf("     -install   audio = /dev/%s.drv in [modules] di /boot/kernel.cfg\n", D->nome);
    printf("     -remove    lo toglie (come `audio -i`, senza il collaudo)\n");
}

int main(int argc, char **argv)
{
    IpcMessage    meta;
    unsigned char payload[IPC_MSG_MAX_DATA];
    int  rc, sonda_e_basta = 0, i;
    Cliente      *chi;

    D = audio_dorso_questo();

    /* voce 24: the sound starts from [modules], the same key `audio -i` writes.
     * -install only where the probe finds the card. */
    if (argc == 2 && (strcmp(argv[1], "-install") == 0 || strcmp(argv[1], "-remove") == 0)) {
        char nome[40], via[48];

        snprintf(nome, sizeof(nome), "%s.drv", D->nome);
        snprintf(via, sizeof(via), "/dev/%s.drv", D->nome);
        if (argv[1][1] == 'i') {
            memset(&g_info, 0, sizeof(g_info));
            g_info.dma8 = g_info.dma16 = AUDIO_DMA_NESSUNO;
            if (D->sonda(&g_info) < 0) {
                printf("%s: nessuna scheda trovata: non lo installo\n", nome);
                return 1;
            }
        }
        return driver_installa_modulo(nome, "audio", via, argv[1][1] == 'r');
    }

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = (i + 1 < argc) ? argv[i + 1] : 0;

        if (strcmp(a, "-i") == 0) { sonda_e_basta = 1; continue; }
        if (strcmp(a, "-h") == 0) { uso(); return 0; }

        if (D->opzione && D->opzione(a, v) == 0) {
            if (v && a[0] == '-' && a[1] != '\0' && a[2] == '\0') i++;
            continue;
        }
        printf("%s: opzione sconosciuta '%s'\n", D->nome, a);
        uso();
        return 1;
    }

    memset(&g_info, 0, sizeof(g_info));
    g_info.dma8  = AUDIO_DMA_NESSUNO;
    g_info.dma16 = AUDIO_DMA_NESSUNO;

    if (D->sonda(&g_info) < 0) {
        printf("%s: nessuna scheda trovata.\n", D->nome);
        return 1;
    }

    /* ! LA TAVOLA D'ONDE SOFTWARE SI DICHIARA QUI, DOPO LA SONDA, e solo se
     * la scheda non ha un sintetizzatore suo. Non e' una bugia gentile: da
     * questo momento un file MIDI su questa scheda SI SENTE, ed e' esattamente
     * cio' che AUDIO_CAP_MIDI_ONDA promette a chi lo legge. Il perche' stia
     * nel processore e non nella scheda e' scritto in cima al blocco del
     * sintetizzatore. */
    /* ! LA CONDIZIONE E' «SA SUONARE CAMPIONI», non «sa suonare a 8 bit». Una
     * AC'97 e una HD Audio dichiarano solo i 16 bit — sull'AC-link gli 8 bit
     * non esistono — e chiedere AUDIO_CAP_PCM8 le escludeva tutte e due: il
     * collaudo rispondeva «la scheda non ha un sintetizzatore» proprio sulle
     * schede che ne hanno bisogno, perche' sono quelle che di suo non ne
     * hanno nessuno. */
    if (!(g_info.capacita & (AUDIO_CAP_MIDI_FM | AUDIO_CAP_MIDI_UART)) &&
        (g_info.capacita & (AUDIO_CAP_PCM8 | AUDIO_CAP_PCM16)))
        g_info.capacita |= AUDIO_CAP_MIDI_ONDA;

    printf("%s: %s (%s)", D->nome, g_info.nome, g_info.bus);
    if (g_info.base) printf(" a 0x%x", g_info.base);
    printf(" IRQ%u", g_info.irq);
    if (g_info.dma8  != AUDIO_DMA_NESSUNO) printf(" DMA%u", g_info.dma8);
    if (g_info.dma16 != AUDIO_DMA_NESSUNO) printf("/%u", g_info.dma16);
    printf("\n");

    if (sonda_e_basta) return 0;

    /* ! L'IRQ SI RIVENDICA DOPO LA SONDA, non prima: su una scheda ISA
     * anteriore alla SB16 il numero lo scopre la sonda stessa, provocando un
     * interrupt e guardando quale linea si alza. Rivendicarlo prima
     * vorrebbe dire saperlo gia'. */
    rc = irq_bind(g_info.irq);
    if (rc < 0) {
        printf("%s: irq_bind(%u) fallita (%d) - esco\n", D->nome, g_info.irq, rc);
        return 1;
    }

    rc = ipc_register(AUDIO_SERVIZIO);
    if (rc < 0) {
        printf("%s: ipc_register('%s') fallita (%d).\n",
               D->nome, AUDIO_SERVIZIO, rc);
        printf("%s: c'e' gia' un driver audio attivo. Uno solo alla volta.\n",
               D->nome);
        return 1;
    }
    /* only root and who sits at a console (kernel 0.359, voce 111 4b) */
    ipc_filtro(IPC_FILTRO_CONSOLE);

    D->volume(g_volume);
    printf("%s: servizio '%s' attivo\n", D->nome, AUDIO_SERVIZIO);

    for (;;) {
        if (ipc_recv(&meta, payload, sizeof(payload)) < 0) continue;

        if (meta.sender_pid == IPC_SENDER_KERNEL &&
            meta.tipo == IPC_TYPE_IRQ_NOTIFY) {
            unsigned int irq = 0;
            if (meta.len >= sizeof(irq)) memcpy(&irq, payload, sizeof(irq));
            servi_irq(irq);
            continue;
        }
        cli_togli_morti();
        chi = cli_di(programma_di(meta.sender_pid));

        switch (meta.tipo) {

        case AUDIO_MSG_INFO:
            ipc_send(meta.sender_pid, AUDIO_MSG_INFO_R, &g_info, sizeof(g_info));
            break;

        case AUDIO_MSG_APRI: {
            AudioFormato f;
            AudioEsito   e;

            memset(&f, 0, sizeof(f));
            if (meta.len >= sizeof(f)) memcpy(&f, payload, sizeof(f));

            /* every program gets its ring: more than one are mixed */
            cli_apri(programma_di(meta.sender_pid), &f, &e);
            ipc_send(meta.sender_pid, AUDIO_MSG_ESITO, &e, sizeof(e));
            break;
        }

        case AUDIO_MSG_VIA:
            if (chi) cli_via(chi);
            break;

        case AUDIO_MSG_FERMA:
            if (chi) cli_ferma(chi);
            break;

        case AUDIO_MSG_CHIUDI:
            if (chi) cli_chiudi(chi);
            break;

        case AUDIO_MSG_VOLUME: {
            AudioVolume v;
            if (meta.len >= sizeof(v)) {
                memcpy(&v, payload, sizeof(v));
                if (v.percento > 100) v.percento = 100;
                g_volume = v.percento;
                D->volume(g_volume);
            }
            break;
        }

        case AUDIO_MSG_MIX_LEGGI:
        case AUDIO_MSG_MIX_METTI: {
            AudioMixVoce v;
            int scrivi = (meta.tipo == AUDIO_MSG_MIX_METTI), tot;

            memset(&v, 0, sizeof(v));
            if (meta.len >= sizeof(v)) memcpy(&v, payload, sizeof(v));
            if (v.sin > 100) v.sin = 100;
            if (v.des > 100) v.des = 100;

            if (D->mix) {
                tot = D->mix(scrivi, &v);
                if (tot < 0) { tot = D->mix(0, &v); v.indice = 0xFFFFFFFFu; }
                v.totale = (tot > 0) ? (unsigned int)tot : 0;
            } else {
                /* Una scheda col solo volume generale: una voce, i due canali
                 * insieme. Chi ne chiede uno piu' alto dell'altro ha il piu'
                 * alto su tutti e due, e lo legge nella risposta. */
                if (scrivi && v.indice == 0) {
                    g_volume = (v.sin > v.des) ? v.sin : v.des;
                    D->volume(g_volume);
                }
                if (v.indice != 0) v.indice = 0xFFFFFFFFu;
                v.totale = 1;
                v.tipo   = AUDIO_MIX_USCITA;
                v.sin = v.des = g_volume;
                strcpy(v.nome, "Volume");
            }
            ipc_send(meta.sender_pid, AUDIO_MSG_MIX_R, &v, sizeof(v));
            break;
        }

        case AUDIO_MSG_MIDI:
            if (meta.len > 0) midi_manda(payload, meta.len);
            break;

        case AUDIO_MSG_STATO: {
            AudioStato s;
            memset(&s, 0, sizeof(s));
            /* the asking program's ring; one without a ring hears the card */
            if (chi) {
                s.stato       = chi->stato;
                s.scritto     = chi->anello->scritto;
                s.suonato     = chi->anello->suonato;
                s.sottoflussi = chi->anello->sottoflussi;
                s.ms = chi->stato == AUDIO_ST_SUONA ? uptime_ms() - chi->via_ms : 0;
            } else {
                s.stato = g_stato;
                s.ms = (g_stato == AUDIO_ST_SUONA) ? (uptime_ms() - g_via_ms) : 0;
            }
            ipc_send(meta.sender_pid, AUDIO_MSG_STATO_R, &s, sizeof(s));
            break;
        }

        case AUDIO_MSG_PROVA: {
            AudioProva      p;
            AudioProvaEsito e;

            memset(&p, 0, sizeof(p));
            if (meta.len >= sizeof(p)) memcpy(&p, payload, sizeof(p));

            prova_esegui(&p, &e);
            ipc_send(meta.sender_pid, AUDIO_MSG_PROVA_R, &e, sizeof(e));

            /* Dopo una prova il driver torna come era: l'anello era suo, non
             * di un client. */
            if (cli_di(PROG_DRIVER)) cli_chiudi(cli_di(PROG_DRIVER));
            if (g_sint_attivo) { g_sint_attivo = 0; sint_tutte_giu(); }
            if (!cli_aperti(0)) carta_chiudi();
            g_anello = 0; g_dati = 0;
            break;
        }

        default:
            break;
        }
    }
}
