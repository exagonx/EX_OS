/* =============================================================================
 * lib/dns.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Risoluzione dei nomi via DNS. Il contratto sta in lib/include/dns.h,
 * insieme al perché questo è un modulo e non un servizio.
 *
 * -----------------------------------------------------------------------------
 * ! LA COMPRESSIONE DEI NOMI E' IL PUNTO PERICOLOSO DI QUESTO FILE
 *
 * In una risposta DNS i nomi non sono scritti per esteso ogni volta: un
 * nome può finire con un PUNTATORE a un punto precedente del messaggio
 * (due byte con i bit alti a 1). Serve a non ripetere "www.esempio.it" in
 * ogni record.
 *
 * Il pericolo è che quel puntatore lo scrive il server, e niente gli
 * impedisce di farlo puntare a sé stesso o in avanti. Un lettore ingenuo
 * che segue i puntatori entra in un ciclo infinito, e siccome questo
 * codice gira dentro il programma di chi ha chiesto, il ciclo se lo prende
 * lui. Qui i puntatori si seguono solo per LEGGERE un nome, con un tetto
 * al numero di salti; per SALTARE un nome non si seguono affatto, perché
 * un puntatore chiude sempre il nome e la lunghezza è nota.
 *
 * -----------------------------------------------------------------------------
 * ! SI PRENOTA LA RICEZIONE PRIMA DI MANDARE
 *
 * Lo stack non tiene in coda i datagrammi per cui nessuno sta aspettando:
 * li conta e li butta (vedi drivers/net/ip_proto.h). Chiedere il
 * datagramma dopo aver mandato la domanda lascia una finestra in cui la
 * risposta arriva e sparisce — su una rete veloce è la norma, non
 * l'eccezione. È lo stesso errore che ha fatto costare tre secondi in più
 * al primo client DHCP, trovato contando i datagrammi inviati.
 * ============================================================================= */

#include "libc.h"
#include "dns.h"
#include "ip_proto.h"

#define PORTA_DNS      53
#define TENTATIVI      3
#define ATTESA_MS      2000
#define MSG_MAX        512      /* un messaggio DNS su UDP si ferma qui */

#define TIPO_A         1
#define TIPO_CNAME     5
#define CLASSE_IN      1

#define SALTI_MAX      8        /* tetto ai puntatori di compressione */

/* Codici di risposta (i quattro bit bassi del secondo byte di flag) */
#define RCODE_OK       0
#define RCODE_NXDOMAIN 3

int ip_da_stringa(const char *s, unsigned char *out)
{
    int i, v, cifre;

    if (s == NULL || out == NULL) return 0;

    for (i = 0; i < 4; i++) {
        v = 0; cifre = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s - '0');
            s++;
            /* Si esce subito su un numero troppo grande invece di lasciarlo
             * traboccare: "99999999999.1.1.1" non deve diventare un
             * indirizzo per caso. */
            if (++cifre > 3 || v > 255) return 0;
        }
        if (cifre == 0) return 0;
        out[i] = (unsigned char)v;
        if (i < 3) { if (*s != '.') return 0; s++; }
    }
    return (*s == '\0');
}

/* =============================================================================
 * Composizione della domanda
 * ============================================================================= */

/* Scrive il nome in forma DNS: ogni etichetta preceduta dalla propria
 * lunghezza, e uno zero alla fine. "a.bc" -> 1 'a' 2 'b' 'c' 0
 *
 * Ritorna i byte scritti, 0 se il nome non è utilizzabile. */
static unsigned int scrivi_nome(unsigned char *p, unsigned int spazio,
                                const char *nome)
{
    unsigned int o = 0, inizio;
    const char  *s = nome;

    if (*s == '\0' || *s == '.') return 0;

    while (*s) {
        unsigned int len = 0;

        inizio = o;
        if (o + 1 >= spazio) return 0;
        o++;                                /* posto per la lunghezza */

        while (*s && *s != '.') {
            if (o >= spazio) return 0;
            /* ! Un'etichetta oltre 63 byte non è rappresentabile: i due
             * bit alti del byte di lunghezza sono riservati alla
             * compressione, e scriverci 64 produrrebbe un puntatore. */
            if (len >= 63) return 0;
            p[o++] = (unsigned char)*s++;
            len++;
        }

        if (len == 0) return 0;             /* due punti di fila, o punto finale */
        p[inizio] = (unsigned char)len;

        if (*s == '.') s++;
    }

    if (o >= spazio) return 0;
    p[o++] = 0;
    return o;
}

/* =============================================================================
 * Lettura della risposta
 * ============================================================================= */

/* Salta un nome a partire da `o`. Ritorna l'offset successivo, 0 in caso
 * di messaggio malformato.
 *
 * ! NON SEGUE I PUNTATORI, e non deve: un puntatore chiude sempre il nome,
 * quindi per SALTARE basta contare i suoi due byte. Seguirlo qui vorrebbe
 * dire poter girare in tondo su un messaggio ostile senza alcun guadagno. */
static unsigned int salta_nome(const unsigned char *m, unsigned int len,
                               unsigned int o)
{
    while (o < len) {
        unsigned char b = m[o];

        if ((b & 0xC0) == 0xC0) {           /* puntatore: due byte, poi basta */
            return (o + 2 <= len) ? o + 2 : 0;
        }
        if ((b & 0xC0) != 0) return 0;      /* forma di etichetta riservata */
        if (b == 0) return o + 1;           /* fine del nome */
        o += 1 + b;
    }
    return 0;
}

/* (debug/bug_DNS001) A name as it is, pointers followed, into out in the
 * same form as scrivi_nome writes: the length written, 0 if malformed. At
 * most SALTI_MAX pointers, and only backwards: a hostile message does not
 * make us go round in circles. */
static unsigned int nome_espandi(const unsigned char *m, unsigned int len,
                                 unsigned int o, unsigned char *out, unsigned int cap)
{
    unsigned int n = 0, salti = 0;

    while (o < len) {
        unsigned char b = m[o];

        if ((b & 0xC0) == 0xC0) {
            unsigned int dove;

            if (o + 2 > len || ++salti > SALTI_MAX) return 0;
            dove = ((unsigned int)(b & 0x3F) << 8) | m[o + 1];
            if (dove >= o) return 0;
            o = dove;
            continue;
        }
        if ((b & 0xC0) != 0) return 0;
        if (n + 1u + b > cap || o + 1u + b > len) return 0;
        memcpy(out + n, m + o, 1u + b);
        n += 1u + b;
        if (b == 0) return n;
        o += 1u + b;
    }
    return 0;
}

/* Two names in the form above, letters in either case */
static int nome_uguale(const unsigned char *a, unsigned int an,
                       const unsigned char *b, unsigned int bn)
{
    unsigned int i;

    if (an != bn || an == 0) return 0;
    for (i = 0; i < an; i++) {
        unsigned char x = a[i], y = b[i];

        if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}

/* =============================================================================
 * Dialogo con lo stack
 * ============================================================================= */
/* ! I MESSAGGI DEGLI ALTRI NON SI TOCCANO. La mailbox e' una sola per
 * processo: dentro un'applicazione grafica, cio' che non viene dallo stack
 * sono gli eventi del server a finestre. Buttarli vuol dire un clic
 * dell'utente mangiato mentre si risolve un nome — e un browser risolve un
 * nome per ogni indirizzo che apre.
 *
 * ! LA SCELTA E' DI ipc_scegli, E IL PERCHE' STA IN libc.h. Qui si dice solo
 * che cosa e' nostro: cio' che non lo e' resta sullo scaffale in ordine
 * d'arrivo, e non passa mai per le mani di questa funzione. Fino al 3 settembre
 * 2026 si metteva da parte in un vettore locale e si rimetteva alla fine, e
 * quando lo scaffale era gia' occupato i messaggi in piu' sparivano in
 * silenzio.
 *
 * ! CIO' CHE VIENE DALLO STACK MA NON E' IL TIPO ATTESO SI BUTTA LO STESSO:
 * e' una risposta vecchia a una nostra domanda, e tenerla vorrebbe dire
 * ritrovarsela davanti alla prossima. */
typedef struct {
    int          pid;
    unsigned int tipo;
} DnsVoglio;

static int filtro_dns(const IpcMessage *m, void *dato)
{
    const DnsVoglio *v = (const DnsVoglio *)dato;

    if ((int)m->sender_pid != v->pid) return IPC_ALTRUI;
    return m->tipo == v->tipo ? IPC_MIO : IPC_BUTTA;
}

/* Anything from the stack is ours to look at; anything else is left on the
 * shelf. ! THE ANSWER LOOP USED ipc_recv_timeout AND DROPPED what came from
 * other processes: in a graphical program that is a click eaten for every
 * name resolved (seen 23 Sept 2026 while chasing a DNS failure in EXBrowser). */
static int filtro_stack(const IpcMessage *m, void *dato)
{
    return (int)m->sender_pid == *(const int *)dato ? IPC_MIO : IPC_ALTRUI;
}

static int attendi_da(int pid_ip, unsigned int tipo, unsigned char *buf,
                      unsigned int *len, unsigned int ms)
{
    DnsVoglio  v;
    IpcMessage meta;

    v.pid  = pid_ip;
    v.tipo = tipo;

    if (ipc_scegli(filtro_dns, &v, &meta, buf, IPC_MSG_MAX_DATA, ms) < 0)
        return -1;

    if (len) *len = meta.len;
    return 0;
}

/* ms = 0: the usual TENTATIVI attempts of ATTESA_MS each. Otherwise the whole
 * search ends within ms: `date -auto` at boot has 5 seconds, not 15. */
/* dns_una's answers besides 0 and -errno (voce 180 L 4.2) */
#define DNS_ALIAS      1        /* a CNAME without its address: ask its target */
#define DNS_TRONCATA   2        /* TC=1 and no address in the part that came */
#define DNS_ALIAS_MAX  8

static int dns_una(const char *nome, unsigned char *ip, unsigned char *da,
                   unsigned int ms, char *alias)
{
    unsigned char  buf[IPC_MSG_MAX_DATA];
    unsigned char  msg[sizeof(IpUdpInvia) + MSG_MAX];
    unsigned char *dom = msg + sizeof(IpUdpInvia);
    IpUdpInvia     inv;
    IpUdpApri      apri;
    IpStato        st;
    unsigned int   len, n = 0, id, porta, cn;
    unsigned char  corrente[256];      /* the name whose A we take (DNS001) */
    unsigned int   fine_tutto = uptime_ms() + ms;
    int            pid_ip, tentativo, rc;

    if (nome == NULL || ip == NULL) return -EINVAL;

    /* Un indirizzo in cifre è già una risposta. */
    if (ip_da_stringa(nome, ip)) {
        if (da) memset(da, 0, 4);
        return 0;
    }

    pid_ip = ipc_lookup(IP_SERVIZIO);
    if (pid_ip <= 0) return -ENODEV;

    if (ipc_send(pid_ip, IP_MSG_STATO, NULL, 0) < 0) return -ENODEV;
    if (attendi_da(pid_ip, IP_MSG_STATO_R, buf, &len, ATTESA_MS) != 0 ||
        len < IP_STATO_MIN) return -ENODEV;
    IP_STATO_COPIA(&st, buf, len);

    if ((st.cfg.dns[0] | st.cfg.dns[1] | st.cfg.dns[2] | st.cfg.dns[3]) == 0)
        return -ENETDOWN;

    /* Porta effimera: la sceglie lo stack, che risponde col numero. */
    apri.porta = 0;
    if (ipc_send(pid_ip, IP_MSG_UDP_APRI, &apri, sizeof(apri)) < 0) return -EIO;
    if (attendi_da(pid_ip, IP_MSG_ESITO, buf, &len, ATTESA_MS) != 0 ||
        len < sizeof(IpEsito)) return -EIO;
    { IpEsito e; memcpy(&e, buf, sizeof(e)); rc = e.codice; }
    if (rc <= 0) return -EIO;
    porta = (unsigned int)rc;
    apri.porta = porta;

    /* ! AN IDENTIFIER NOBODY CAN GUESS (debug/bug_DNS001). Until November
     * 2026 it was the clock mixed with the pid: a few hundred values, and
     * whoever answered first with the right one sent netupdate, scarica and
     * the browser where he liked. Now 16 random bits, with the random port
     * of ip.drv 0.029 next to them (RFC 5452). At boot the entropy may come
     * late: then the old one, said on stderr - the checks below of who
     * answers and to what still hold. */
    {
        unsigned char rnd[2];
        int t;

        for (t = 0; t < 5 && getentropy(rnd, 2) != 0; t++) usleep(20000);
        if (t < 5) id = (unsigned int)rnd[0] << 8 | rnd[1];
        else {
            id = (uptime_ms() ^ ((unsigned int)getpid() << 7)) & 0xFFFF;
            fprintf(stderr, "dns: ! niente entropia: identificativo debole\n");
        }
    }

    rc = -ETIMEDOUT;

    for (tentativo = 0; tentativo < TENTATIVI; tentativo++) {
        unsigned int o, attesa = ATTESA_MS;

        if (ms) {
            int resta = (int)(fine_tutto - uptime_ms());
            if (resta <= 0) break;
            if ((unsigned int)resta < attesa) attesa = (unsigned int)resta;
        }

        /* --- composizione --- */
        dom[0] = (unsigned char)(id >> 8); dom[1] = (unsigned char)id;
        dom[2] = 0x01; dom[3] = 0x00;      /* domanda, ricorsione desiderata */
        dom[4] = 0; dom[5] = 1;            /* una domanda */
        dom[6] = 0; dom[7] = 0;
        dom[8] = 0; dom[9] = 0;
        dom[10] = 0; dom[11] = 0;

        n = scrivi_nome(dom + 12, MSG_MAX - 12 - 4, nome);
        if (n == 0) { rc = -EINVAL; break; }
        o = 12 + n;
        dom[o++] = 0; dom[o++] = TIPO_A;
        dom[o++] = 0; dom[o++] = CLASSE_IN;

        /* --- prenotazione PRIMA dell'invio: vedi il commento di testa --- */
        if (ipc_send(pid_ip, IP_MSG_UDP_RICEVI, &apri, sizeof(apri)) < 0) {
            rc = -EIO; break;
        }

        memcpy(inv.ip, st.cfg.dns, 4);
        inv.porta        = PORTA_DNS;
        inv.porta_locale = porta;
        memcpy(msg, &inv, sizeof(inv));

        if (ipc_send(pid_ip, IP_MSG_UDP_INVIA, msg, sizeof(inv) + o) < 0) {
            rc = -EIO; break;
        }

        /* --- attesa: esito e dato possono arrivare in qualunque ordine --- */
        {
            unsigned int scadenza = uptime_ms() + attesa;
            IpcMessage   meta;

            while ((int)(uptime_ms() - scadenza) < 0) {
                IpUdpDati            d;
                const unsigned char *r;
                unsigned int         p, ancount, k;
                int                  resta = (int)(scadenza - uptime_ms());

                /* ! 0 would mean "wait for ever" to ipc_scegli. */
                if (resta <= 0) break;
                if (ipc_scegli(filtro_stack, &pid_ip, &meta, buf, sizeof(buf),
                               (unsigned int)resta) < 0)
                    break;

                if (meta.tipo == IP_MSG_ESITO) {
                    IpEsito e;
                    if (meta.len >= sizeof(e)) {
                        memcpy(&e, buf, sizeof(e));
                        if (e.codice != 0) { rc = -EIO; goto fine; }
                    }
                    continue;
                }
                if (meta.tipo != IP_MSG_UDP_DATI) continue;
                if (meta.len < sizeof(d)) continue;

                memcpy(&d, buf, sizeof(d));
                if (d.len < 12 || sizeof(d) + d.len > meta.len) continue;
                r = buf + sizeof(d);

                /* Non è la nostra risposta: si riprenota e si aspetta. */
                if (((unsigned int)r[0] << 8 | r[1]) != id) goto riprenota;
                if ((r[2] & 0x80) == 0) goto riprenota;      /* non è una risposta */
                /* (DNS001) from the server asked, from port 53, and to our
                 * question: anybody else is waited out, not believed */
                if (memcmp(d.ip, inv.ip, 4) != 0 || d.porta != PORTA_DNS) goto riprenota;
                if (((unsigned int)r[4] << 8 | r[5]) != 1) goto riprenota;
                {
                    unsigned char q[256];
                    unsigned int  qn = nome_espandi(r, d.len, 12, q, sizeof(q));

                    if (!nome_uguale(q, qn, dom + 12, n)) goto riprenota;
                }

                {
                    unsigned int rcode = r[3] & 0x0F;

                    if (rcode == RCODE_NXDOMAIN) { rc = -ENOENT; goto fine; }
                    if (rcode != RCODE_OK)       { rc = -EIO;    goto fine; }
                }

                /* La domanda ripetuta: una sola, la nostra, di tipo A. */
                p = salta_nome(r, d.len, 12);
                if (p == 0 || p + 4 > d.len) goto riprenota;
                if (((unsigned int)r[p] << 8 | r[p + 1]) != TIPO_A ||
                    ((unsigned int)r[p + 2] << 8 | r[p + 3]) != CLASSE_IN) goto riprenota;
                p += 4;

                ancount = (unsigned int)r[6] << 8 | r[7];
                /* ! TC FIRST: a truncated answer often carries no record at
                 * all - it was "no such name" (found by prova_dns.sh) */
                if (ancount == 0 && (r[2] & 0x02)) {
                    if (da) memcpy(da, d.ip, 4);
                    rc = DNS_TRONCATA;
                    goto fine;
                }
                if (ancount == 0) { rc = -ENOENT; goto fine; }

                /* (DNS001) an address counts only if it belongs to the name
                 * asked, or to the alias it points to: until November 2026
                 * the first A of any name was taken */
                memcpy(corrente, dom + 12, n);
                cn = n;
                for (k = 0; k < ancount; k++) {
                    unsigned int tipo, classe, rdlen, q0 = p;
                    unsigned char proprio[256];
                    unsigned int  pn;

                    p = salta_nome(r, d.len, p);
                    if (p == 0 || p + 10 > d.len) { rc = -EIO; goto fine; }
                    pn = nome_espandi(r, d.len, q0, proprio, sizeof(proprio));

                    tipo   = (unsigned int)r[p]     << 8 | r[p + 1];
                    classe = (unsigned int)r[p + 2] << 8 | r[p + 3];
                    rdlen  = (unsigned int)r[p + 8] << 8 | r[p + 9];
                    p += 10;

                    if (p + rdlen > d.len) { rc = -EIO; goto fine; }

                    /* A CNAME moves the name whose A we take; the server
                     * almost always puts the final A in the same answer.
                     * When it does not, the alias is asked next (DNS_ALIAS,
                     * voce 180 L 4.2: until then "no such name"). */
                    if (tipo == TIPO_CNAME && classe == CLASSE_IN &&
                        nome_uguale(proprio, pn, corrente, cn)) {
                        unsigned int nn = nome_espandi(r, d.len, p, corrente, sizeof(corrente));

                        if (nn == 0) { rc = -EIO; goto fine; }
                        cn = nn;
                    }
                    if (tipo == TIPO_A && classe == CLASSE_IN && rdlen == 4 &&
                        nome_uguale(proprio, pn, corrente, cn)) {
                        memcpy(ip, r + p, 4);
                        if (da) memcpy(da, d.ip, 4);
                        rc = 0;
                        goto fine;
                    }
                    p += rdlen;
                }

                /* (voce 180 L 4.2) no address for the name: its alias is
                 * asked next (RFC 1034 5.3.3), a truncated answer goes to
                 * the libc's resolver, which asks again over TCP */
                if (r[2] & 0x02) {
                    if (da) memcpy(da, d.ip, 4);    /* the server, asked again by TCP */
                    rc = DNS_TRONCATA;
                    goto fine;
                }
                if (cn != n || memcmp(corrente, dom + 12, n) != 0) {
                    unsigned int a = 0, l = 0;

                    while (a < cn && corrente[a] != 0 && l + corrente[a] + 1 < 256) {
                        if (l) alias[l++] = '.';
                        memcpy(alias + l, corrente + a + 1, corrente[a]);
                        l += corrente[a];
                        a += (unsigned int)corrente[a] + 1;
                    }
                    alias[l] = 0;
                    rc = l ? DNS_ALIAS : -ENOENT;
                    goto fine;
                }
                rc = -ENOENT;       /* risposta senza nessun indirizzo */
                goto fine;

riprenota:
                /* La prenotazione si consuma anche su un datagramma che non
                 * ci interessa: va rifatta, o il prossimo verrebbe buttato. */
                if (ipc_send(pid_ip, IP_MSG_UDP_RICEVI, &apri, sizeof(apri)) < 0) {
                    rc = -EIO;
                    goto fine;
                }
            }
        }
    }

fine:
    ipc_send(pid_ip, IP_MSG_UDP_CHIUDI, &apri, sizeof(apri));
    /* La conferma della chiusura non interessa, ma va CONSUMATA: lasciarla
     * in mailbox significherebbe che la prossima ipc_recv del chiamante
     * trova un IP_MSG_ESITO che non aspettava. */
    attendi_da(pid_ip, IP_MSG_ESITO, buf, &len, 500);

    return rc;
}

int dns_risolvi_entro(const char *nome, unsigned char *ip, unsigned char *da,
                      unsigned int ms)
{
    char         alias[256], cerco[256];
    unsigned int fine = uptime_ms() + ms;
    int          giro, rc = -ENOENT;

    if (nome == NULL || ip == NULL) return -EINVAL;
    if (strlen(nome) >= sizeof(cerco)) return -EINVAL;
    if (hosts_cerca(nome, ip, NULL, 0)) {          /* /boot/hosts first (D63) */
        if (da != NULL) da[0] = da[1] = da[2] = da[3] = 0;   /* no server asked */
        return 0;
    }
    strcpy(cerco, nome);
    for (giro = 0; giro <= DNS_ALIAS_MAX; giro++) {
        unsigned int resta = 0;

        if (ms) {
            int r = (int)(fine - uptime_ms());
            if (r <= 0) return -ETIMEDOUT;
            resta = (unsigned int)r;
        }
        rc = dns_una(cerco, ip, da, resta, alias);
        if (rc == DNS_ALIAS) { strcpy(cerco, alias); continue; }
        if (rc == DNS_TRONCATA) {
            /* the libc's resolver: UDP again, then the whole answer by TCP */
            struct hostent *h = gethostbyname(cerco);

            if (h == NULL || h->h_length != 4 || h->h_addr_list[0] == NULL) return -ENOENT;
            memcpy(ip, h->h_addr_list[0], 4);
            return 0;
        }
        return rc;
    }
    return -ENOENT;                 /* more than 8 aliases: a loop */
}

int dns_risolvi_da(const char *nome, unsigned char *ip, unsigned char *da)
{
    return dns_risolvi_entro(nome, ip, da, 0);
}

int dns_risolvi(const char *nome, unsigned char *ip)
{
    return dns_risolvi_entro(nome, ip, NULL, 0);
}
