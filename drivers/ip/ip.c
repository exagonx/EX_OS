/* =============================================================================
 * drivers/ip/ip.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Stack IPv4 di EX-OS (/dev/ip.drv) — PROCESSO RING3 AUTONOMO.
 *
 *   /dev/ip.drv                                  indirizzi predefiniti
 *   /dev/ip.drv -a 192.168.1.10 -m 255.255.255.0 -g 192.168.1.1
 *   /dev/ip.drv -s                               stampa lo stato ed esce
 *
 * Fa ARP, IPv4 e ICMP. Non tocca nessuna porta: parla col driver di
 * scheda via IPC, esattamente come un qualunque altro programma.
 *
 *   ping ──IPC──> ip.drv ──IPC──> ne2k.drv ──porte──> scheda
 *
 * Cosa NON fa (frammentazione, routing, DHCP) sta scritto in
 * drivers/net/ip_proto.h, insieme al perché.
 *
 * -----------------------------------------------------------------------------
 * ! IL CICLO NON PUO' MAI BLOCCARSI SU UNA SINGOLA ATTESA
 *
 * La tentazione, scrivendo `ping`, è: manda la richiesta, aspetta la
 * risposta. Qui non si può, e non per eleganza.
 *
 * Questo processo ha UNA mailbox da cui arrivano tre cose diverse: i
 * frame dal driver, le richieste dei client, e le conferme di invio.
 * Fermarsi ad aspettare "la risposta ICMP" significa che una richiesta di
 * un client, o una richiesta ARP di qualcun altro a cui dovremmo
 * rispondere, resta in coda finché non scade il ping — e con la mailbox
 * profonda 4 basta poco perché il driver si blocchi dentro `ipc_send`
 * verso di noi.
 *
 * Quindi: un ciclo solo, che riceve con una scadenza breve, smista per
 * tipo, e tiene lo stato dell'operazione in corso in una struttura
 * (g_att). Le scadenze si controllano a ogni giro, non aspettando.
 *
 * -----------------------------------------------------------------------------
 * ! SI TIENE SEMPRE UNA NET_MSG_RICEVI IN VOLO
 *
 * Il driver non spinge frame di sua iniziativa (vedi net_proto.h): risponde
 * a chi ha chiesto. Se dopo aver ricevuto un frame non se ne chiede subito
 * un altro, i frame si accumulano nella coda del driver e da lì non escono
 * più — la rete sembra funzionare per un pacchetto e poi fermarsi.
 * Riarmare la richiesta è quindi la prima cosa che si fa dopo aver
 * ricevuto un frame, prima ancora di guardarne il contenuto.
 * ============================================================================= */

#include "libc.h"
#include "net_proto.h"
#include "ip_proto.h"

/* =============================================================================
 * ! ONLY ROOT CONFIGURES THE NETWORK (ip.drv, kernel 0.356, voce 111)
 *
 * IP_MSG_CONFIG (address, mask, gateway, DNS) and IP_MSG_LINK (which card)
 * were taken from any process: an ordinary user moved the whole machine to
 * another address or another card. Their senders are dhcp, ipcfg and wifid,
 * all root, as on Linux (ip addr needs CAP_NET_ADMIN). The uid is the one the
 * kernel stamped at ipc_send (ipc_recv_chi); a refused request gets
 * IP_MSG_ESITO -EPERM and the wait goes on for its remaining time. Sockets
 * stay open to everybody, each connection to its owner (tcp_da_id).
 * ============================================================================= */
#define IP_SOLO_ROOT(t) ((t) == IP_MSG_CONFIG || (t) == IP_MSG_LINK)

/* ! PORTS BELOW 1024 ARE ROOT'S (0.028, kernel 0.359, voce 111 step 4b), as
 * on Linux: a user who takes 23, 25 or 80 before the server poses as it,
 * and reads the passwords typed into it. Opening a UDP port and listening on
 * a TCP one ask for the port; the rest works on what is already open (a UDP
 * send checks that the port is the sender's, an accepted connection is of
 * who accepted it). The servers that use them start as root: telnetd and
 * dhcp from avvio.sh, sshd, httpd (it binds 80 as root, then its threads run
 * as uid 100: tools/httpd-exos/conf). mariadb, valkey, php-fpm stay above.
 * -EACCES, the errno of Linux's bind. */
static int ip_porta_riservata(unsigned int tipo, const void *buf, unsigned int len)
{
    unsigned int porta;

    if (tipo != IP_MSG_UDP_APRI && tipo != IP_MSG_TCP_ASCOLTA) return 0;
    if (len < sizeof(porta)) return 0;
    memcpy(&porta, buf, sizeof(porta));     /* IpUdpApri and IpTcpAscolta: porta first */
    return porta != 0 && porta < 1024;
}

static int ip_ricevi(IpcMessage *meta, void *buf, unsigned int len, unsigned int ms)
{
    unsigned int inizio = uptime_ms();

    for (;;) {
        IpcChi       c;
        unsigned int resto = ms;
        int          r;

        if (ms != 0) {
            unsigned int passati = uptime_ms() - inizio;

            if (passati >= ms) return -ETIMEDOUT;
            resto = ms - passati;
        }
        r = ipc_recv_chi(&c, buf, len, resto);
        if (r < 0) return r;
        if (meta) {
            meta->sender_pid = c.sender_pid;
            meta->tipo       = c.tipo;
            meta->len        = c.len;
        }
        if (c.uid == 0 || (!IP_SOLO_ROOT(c.tipo) &&
                           !ip_porta_riservata(c.tipo, buf, c.len < len ? c.len : len)))
            return r;
        {
            int no = IP_SOLO_ROOT(c.tipo) ? -EPERM : -EACCES;  /* IpEsito: one int */

            ipc_send(c.sender_pid, IP_MSG_ESITO, &no, sizeof(no));
        }
    }
}
#define ipc_recv_timeout(m, b, l, t) ip_ricevi((m), (b), (l), (t))

/* +0.001 a ogni modifica: `ip.drv -version` la stampa. Vedi
 * EX_VERSIONE in libc.h. */
EX_VERSIONE("ip.drv", "0.032");   /* 0.032: a socket sent with SCM_RIGHTS (voce 189) */

/* =============================================================================
 * Costanti di protocollo
 * ============================================================================= */
#define ETH_INTEST      14
#define ETH_TIPO_ARP    0x0806
#define ETH_TIPO_IP     0x0800

#define ARP_ETHERNET    1
#define ARP_RICHIESTA   1
#define ARP_RISPOSTA    2

#define IP_INTEST       20      /* senza opzioni: le nostre non ne hanno */
#define IP_VERSIONE_IHL 0x45
#define IP_TTL_USCITA   64  /* era IP_TTL: ora e' il nome dell'opzione dei socket in libc.h */
#define IP_PROTO_ICMP   1
#define IP_PROTO_UDP    17
#define IP_PROTO_TCP    6

#define ICMP_ECHO_RISP  0
#define ICMP_ECHO_RICH  8

/* Quanto vive una voce ARP. Sessanta secondi è il valore che usano un po'
 * tutti: abbastanza lungo da non riempire la rete di richieste, abbastanza
 * corto da accorgersi che una macchina ha cambiato scheda. */
#define ARP_VITA_MS     60000

/* Ogni quanto si torna a guardare le scadenze anche senza messaggi. Non è
 * un'attesa attiva: è il tempo massimo che passa fra il momento in cui una
 * scadenza matura e quello in cui ce ne accorgiamo. */
#define GIRO_MS         50
#define RIARMO_MS       1000    /* a request with no frame for this long goes again */

/* =============================================================================
 * Stato
 * ============================================================================= */
static IpStato      g_st;
static unsigned int g_id_ip = 1;        /* campo identificazione dei datagrammi */
static unsigned int g_id_icmp;          /* identificatore delle nostre echo */

/* --- Tabella ARP ---------------------------------------------------------- */
typedef struct {
    unsigned char ip[4];
    unsigned char mac[6];
    unsigned int  scadenza;     /* uptime_ms() oltre il quale non vale più */
    int           usata;
} VoceArp;

/* =============================================================================
 * THE INTERFACES (0.031, 9 December 2026, voce 101)
 *
 * One per card service (rete0, rete1...), each with its address, mask,
 * gateway, MAC and ARP table; the array grows, no ceiling. Interface 0 is
 * the one of -l (rete0 unless told), the one IP_MSG_CONFIG and IP_MSG_LINK
 * speak of, as when there was only one.
 *
 * ! ONE OF THEM IS "CURRENT" (g_ifi), and the code written for one card
 * keeps its names: g_cfg, g_mac, g_pid_rete, g_arp are the current one's. A
 * frame that arrives makes its card current; what goes out picks it by
 * the destination (if_per: the interface whose network holds it, else the
 * first with a gateway - one default gateway) before the first byte of the
 * frame is written. A UDP port bound to a card (IP_MSG_UDP_APRI_IF: DHCP)
 * forces it.
 * ============================================================================= */
typedef struct {
    char          nome[IPC_NAME_LEN];
    int           pid;                  /* the card's driver, 0 = none */
    unsigned char mac[6];
    IpConfig      cfg;
    VoceArp       arp[IP_ARP_VOCI];
    int           ricevi_armato;
    unsigned int  ricevi_quando;        /* uptime_ms of the last NET_MSG_RICEVI */
    int           era_attiva;           /* its driver was alive at the last look */
} Interfaccia;

static Interfaccia  *g_ifs = NULL;
static unsigned int  g_ifs_n = 0, g_ifs_posti = 0;
static unsigned int  g_ifi = 0;         /* the current one */
static unsigned int  g_rete_gen = 1;    /* see IP_ASPETTA_RETE */
static void          rete_cambiata(void);
static unsigned int  g_if_forza = 0;    /* index + 1: a bound UDP port's */

#define g_cfg            (g_ifs[g_ifi].cfg)
#define g_mac            (g_ifs[g_ifi].mac)
#define g_pid_rete       (g_ifs[g_ifi].pid)
#define g_arp            (g_ifs[g_ifi].arp)
#define g_ricevi_armato  (g_ifs[g_ifi].ricevi_armato)
#define g_ricevi_quando  (g_ifs[g_ifi].ricevi_quando)

/* a new interface for the card service `nome`; its index, or -1 */
static int if_nuova(const char *nome)
{
    Interfaccia *v;

    if (g_ifs_n == g_ifs_posti) {
        unsigned int n = g_ifs_posti ? g_ifs_posti * 2u : 4u;

        v = (Interfaccia *)realloc(g_ifs, n * sizeof(Interfaccia));
        if (v == NULL) return -1;
        g_ifs = v;
        g_ifs_posti = n;
    }
    v = &g_ifs[g_ifs_n];
    memset(v, 0, sizeof(*v));
    strncpy(v->nome, nome, sizeof(v->nome) - 1);
    /* no address and no gateway until someone gives them (see main) */
    v->cfg.maschera[0] = 255; v->cfg.maschera[1] = 255;
    v->cfg.maschera[2] = 255; v->cfg.maschera[3] = 0;
    return (int)g_ifs_n++;
}

static int if_da_pid(int pid)
{
    unsigned int i;

    if (pid <= 0) return -1;
    for (i = 0; i < g_ifs_n; i++) if (g_ifs[i].pid == pid) return (int)i;
    return -1;
}

static int if_da_nome(const char *nome)
{
    unsigned int i;

    for (i = 0; i < g_ifs_n; i++)
        if (strncmp(g_ifs[i].nome, nome, IPC_NAME_LEN) == 0) return (int)i;
    return -1;
}

/* --- Porte UDP aperte ------------------------------------------------------ */
/* Vedi ip_proto.h: non sono prese, sono porte. Quattro bastano a un client
 * DHCP e a un risolutore DNS, che e' cio' che serve adesso. */
/* (0.023) no fixed number of ports any more: the table doubles as programs
 * open them (16 up to 0.022, 4 up to 0.004). */
#define UDP_CARICO_MAX 1472     /* 1500 di MTU - 20 di IP - 8 di UDP */

/* =============================================================================
 * ! MORE THAN ONE OWNER (0.021, 5 November 2026: fork, kernel 0.313, voce 33)
 *
 * Until 0.020 a connection, a UDP port and an epoll set had ONE owner, the
 * process group that opened it, and every request from anyone else was
 * refused. After fork() parent and child hold the same sockets: a prefork
 * server listens in the parent and accepts in the children, a daemon opens
 * its port and leaves it to the child it forks. So `proprietario` stays the
 * first owner (the usual case: one, and no memory taken) and `altri` holds
 * the others, as many as there are (an array that doubles). The parent adds
 * them (IP_MSG_EREDITA, see ip_proto.h).
 *
 * ! IT IS ALIVE WHILE ONE OF ITS OWNERS IS (padroni_vivi): the first owner
 * dead, a living one of the others takes its place. Only when all are gone
 * is it an orphan (tcp_fin_orfane, tcp_riprendi_orfane...).
 * ! A CONNECTION THAT NOBODY HAS ACCEPTED YET belongs to its listener's
 * owners (conn_viva): the parent that listened may be dead while a child
 * accepts.
 * ============================================================================= */
typedef struct { unsigned int *v; unsigned int n, posti; } Altri;

/* ! ONE CONNECTION, MANY epoll SETS (0.023, voce 33 g). Up to 0.022 a
 * connection held one membership (Conn.ins): a second epoll_ctl(ADD) from
 * another set answered EEXIST. After fork two processes each put the same
 * socket in their own set (nginx workers, a parent watching what its
 * children serve), and on Linux that works. Now a membership is one Membro:
 * the first lives inside the connection (the usual case costs nothing more),
 * the others in an array that doubles. A set's ready list links memberships
 * by (connection number, membership index): the array may move when it
 * grows, the numbers do not. */
typedef struct {
    unsigned int ins;            /* the set (g_ins index + 1), 0 = free */
    unsigned int ev, dati[2];
    unsigned int armata;         /* will report (ONESHOT turns it off) */
    unsigned int forza;          /* libc holds unread bytes: ready once */
    unsigned int lista;          /* in the set's ready list */
    unsigned int dopo, dopo_j;   /* the next one there */
} Membro;

static int          pid_vivo(unsigned int pid);
static unsigned int gruppo_di(unsigned int pid);

static int padrone_di(unsigned int primo, const Altri *a, unsigned int g)
{
    unsigned int i;

    if (g == 0) return 0;
    if (primo == g) return 1;
    for (i = 0; i < a->n; i++) if (a->v[i] == g) return 1;
    return 0;
}

/* 0, or -ENOMEM */
static int altri_metti(Altri *a, unsigned int g)
{
    if (a->n == a->posti) {
        unsigned int  posti = a->posti ? a->posti * 2u : 4u;
        unsigned int *v = (unsigned int *)realloc(a->v, posti * sizeof(unsigned int));

        if (v == NULL) return -ENOMEM;
        a->v = v;
        a->posti = posti;
    }
    a->v[a->n++] = g;
    return 0;
}

static void altri_libera(Altri *a)
{
    free(a->v);
    a->v = NULL;
    a->n = a->posti = 0;
}

/* One more owner, if it is not one already. 0 or -ENOMEM. */
static int padrone_aggiungi(unsigned int primo, Altri *a, unsigned int g)
{
    if (padrone_di(primo, a, g)) return 0;
    return altri_metti(a, g);
}

/* `g` is no longer an owner; the first one leaving gives its place to
 * another (call it only while there are others: a->n > 0). */
static void padrone_lascia(unsigned int *primo, Altri *a, unsigned int g)
{
    unsigned int i;

    if (*primo == g) {
        if (a->n > 0) *primo = a->v[--a->n];
        return;
    }
    for (i = 0; i < a->n; i++)
        if (a->v[i] == g) { a->v[i] = a->v[--a->n]; return; }
}

/* An owner still alive (it becomes the first), or 0: all are gone. The dead
 * ones met on the way are forgotten. */
static unsigned int padroni_vivi(unsigned int *primo, Altri *a)
{
    if (pid_vivo(*primo)) return *primo;
    while (a->n > 0) {
        unsigned int g = a->v[--a->n];

        if (pid_vivo(g)) { *primo = g; return g; }
    }
    return 0;
}

/* ! MORE THAN ONE READER PER PORT (0.023, voce 33 h). Up to 0.022 a port
 * remembered one thread waiting for a datagram (lettore): with two threads in
 * recvfrom on one socket, or a parent and its forked children, the second
 * replaced the first, which then waited forever. Now they queue: each
 * datagram goes to the first one (one datagram, one reader, as on Linux), and
 * one that is gone is skipped. The queue keeps the first reader inline and the
 * others in an array that doubles. */
/* ! A DATAGRAM NOBODY WAITS FOR YET IS KEPT (0.032). It used to go straight
 * to the bin: the client that sends before the server is back in recvfrom
 * lost its datagram, on loopback too, where nothing gets lost. Now it queues,
 * at most UDP_CODA_MAX bytes a port (Linux's rmem_default, the bookkeeping
 * counted): beyond that it is dropped and counted, as on Linux. */
#define UDP_CODA_MAX 212992u
typedef struct UdpAttesa {
    struct UdpAttesa *dopo;
    unsigned int      n;            /* bytes of msg */
    unsigned char     msg[];        /* IpUdpDati and the payload */
} UdpAttesa;

typedef struct {
    unsigned int porta;
    UdpAttesa   *coda, *coda_fine;  /* arrived, nobody read them yet */
    unsigned int coda_byte;
    unsigned int proprietario;   /* chi l'ha aperta */
    Altri        altri;          /* the other owners (fork, 0.021) */
    Altri        lettori;        /* who waits for a datagram, first first */
    int          usata;
    int          iface;          /* -1 any card, else the one it is bound to
                                    (IP_MSG_UDP_APRI_IF, voce 101) */
} UdpPorta;

static UdpPorta    *g_udp = NULL;
static unsigned int g_udp_n = 0;     /* slots that exist (used or free) */

/* Prossima porta effimera da assegnare a chi chiede la porta 0. L'intervallo
 * 49152-65535 e' quello che IANA riserva proprio a questo. */
static unsigned int g_porta_effimera = 49152;

/* --- Operazione in corso -------------------------------------------------- */
/* Una sola per volta: vedi ip_proto.h.
 *
 * Gli stati sono tre e non due perche' «sto aspettando che qualcuno mi dica
 * il MAC» e «sto aspettando la risposta al ping» falliscono per motivi
 * diversi e vanno detti in modo diverso a chi ha chiesto.
 *
 * ! L'ATTESA DELL'ARP SERVE A DUE OPERAZIONI, NON A UNA. Un ping e un
 * datagramma UDP verso un indirizzo che non conosciamo ancora hanno lo
 * stesso identico problema — manca il MAC del prossimo salto — e la stessa
 * identica soluzione. Tenere due macchine a stati separate significherebbe
 * scrivere due volte le ritrasmissioni e le scadenze, e sbagliarne una.
 * Percio' `operazione` dice COSA fare quando l'ARP arriva. */
#define ATT_NULLA   0
#define ATT_ARP     1
#define ATT_ECHO    2

#define OP_ECHO     0
#define OP_UDP      1

static struct {
    int           stato;
    int           operazione;
    unsigned int  client_pid;
    unsigned char ip[4];         /* destinazione finale */
    unsigned char hop[4];        /* prossimo salto: destinazione o gateway */
    unsigned int  seq;
    unsigned int  payload;
    unsigned int  scadenza;      /* uptime_ms() oltre cui si rinuncia */
    unsigned int  inizio;        /* per il tempo di andata e ritorno */
    unsigned int  arp_prossimo;  /* quando ritentare la richiesta ARP */

    /* Il datagramma UDP tenuto da parte mentre si risolve l'ARP. */
    unsigned int  udp_porta_dest;
    unsigned int  udp_porta_loc;
    unsigned int  udp_len;
    unsigned char udp_dati[UDP_CARICO_MAX];
} g_att;

/* Ogni quanto si ripete la richiesta ARP finché nessuno risponde. Una sola
 * richiesta persa non deve costare tutto il tempo di attesa del ping. */
#define ARP_RITENTA_MS 400

/* =============================================================================
 * Utilità
 * ============================================================================= */
static int ip_uguali(const unsigned char *a, const unsigned char *b)
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

static int ip_nullo(const unsigned char *a)
{
    return (a[0] | a[1] | a[2] | a[3]) == 0;
}

/* Vero per 255.255.255.255 e per il broadcast della NOSTRA sottorete
 * (bit di host tutti a uno).
 *
 * ! SERVE IN DUE PUNTI E PER DUE MOTIVI DIVERSI: in uscita per non fare
 * ARP (a «tutti» non si chiede il MAC, lo si sa), in entrata per accettare
 * pacchetti che non sono indirizzati a noi in particolare. Senza il
 * secondo, un client DHCP non riceverebbe mai la risposta: il server la
 * manda in broadcast proprio perche' noi un indirizzo non ce l'abbiamo
 * ancora. */
static int e_broadcast(const unsigned char *ip)
{
    int i;

    if (ip[0] == 255 && ip[1] == 255 && ip[2] == 255 && ip[3] == 255) return 1;

    /* Senza maschera configurata non esiste un broadcast di sottorete. */
    if ((g_cfg.maschera[0] | g_cfg.maschera[1] |
         g_cfg.maschera[2] | g_cfg.maschera[3]) == 0) return 0;

    for (i = 0; i < 4; i++) {
        unsigned char host = (unsigned char)(ip[i] | g_cfg.maschera[i]);
        if (host != 0xFF) return 0;
        if ((ip[i] & g_cfg.maschera[i]) !=
            (g_cfg.ip[i] & g_cfg.maschera[i])) return 0;
    }
    return 1;
}

/* =============================================================================
 * Loopback (0.013, 25 October 2026: MariaDB, and any server its own
 * clients reach on 127.0.0.1)
 *
 * A frame for this machine - 127.x.x.x, or our own address - does not go to
 * the card (which would send it on the wire, or drop it): it waits in
 * g_loop, and servi() feeds it back to tratta_frame() as if it had arrived,
 * after the message that produced it. A queue and not a direct call: the
 * answer to a SYN is sent from inside tratta_tcp, and calling tratta_frame
 * from manda_frame would nest one connection's handling inside the other's.
 *
 * To 127.x.x.x the source address is the destination itself, so both ends
 * see the same address (the connection table matches on it), and no ARP is
 * asked: the MAC is ours. 127.x.x.x from the card is dropped, as every
 * system does: only the queue may bring it.
 * ============================================================================= */
#define LOOP_FRAME 32
static unsigned char g_loop[LOOP_FRAME][NET_FRAME_MAX];
static unsigned int  g_loop_len[LOOP_FRAME];
static unsigned int  g_loop_testa, g_loop_n;
static int           g_da_loop;          /* tratta_frame on a queued frame */

static int e_loopback(const unsigned char *ip)
{
    return ip[0] == 127;
}

/* 127.x.x.x, or the address this machine has */
static int e_nostro(const unsigned char *ip)
{
    unsigned int i;

    if (e_loopback(ip)) return 1;
    for (i = 0; i < g_ifs_n; i++)     /* any card's (voce 101) */
        if (!ip_nullo(g_ifs[i].cfg.ip) && ip_uguali(ip, g_ifs[i].cfg.ip)) return 1;
    return 0;
}

/* the default interface: the first with a gateway, else the first with an
 * address, else 0 (IP_MSG_STATO tells this one) */
static unsigned int if_predefinita(void)
{
    unsigned int i;

    for (i = 0; i < g_ifs_n; i++)
        if (!ip_nullo(g_ifs[i].cfg.ip) && !ip_nullo(g_ifs[i].cfg.gateway)) return i;
    for (i = 0; i < g_ifs_n; i++)
        if (!ip_nullo(g_ifs[i].cfg.ip)) return i;
    return 0;
}

/* makes current the interface what goes to dest leaves by */
static void if_per(const unsigned char *dest)
{
    unsigned int i;
    int          k;

    if (g_if_forza) { g_ifi = g_if_forza - 1; return; }
    if (e_loopback(dest)) return;
    for (i = 0; i < g_ifs_n; i++) {
        const IpConfig *c = &g_ifs[i].cfg;

        if (ip_nullo(c->ip)) continue;
        for (k = 0; k < 4; k++)
            if ((dest[k] & c->maschera[k]) != (c->ip[k] & c->maschera[k])) break;
        if (k == 4) { g_ifi = i; return; }
    }
    g_ifi = if_predefinita();
}

/* the source address of what goes to dest (and its interface made current) */
static const unsigned char *sorgente_per(const unsigned char *dest)
{
    if (e_loopback(dest)) return dest;
    if_per(dest);
    return g_cfg.ip;
}

static void metti16(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)((v >> 8) & 0xFF);
    p[1] = (unsigned char)(v & 0xFF);
}

static unsigned int prendi16(const unsigned char *p)
{
    return ((unsigned int)p[0] << 8) | p[1];
}

static void metti32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)((v >> 24) & 0xFF);
    p[1] = (unsigned char)((v >> 16) & 0xFF);
    p[2] = (unsigned char)((v >> 8)  & 0xFF);
    p[3] = (unsigned char)(v & 0xFF);
}

static unsigned int prendi32(const unsigned char *p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
           ((unsigned int)p[2] << 8)  | p[3];
}

/* Somma di controllo di Internet: somma a 16 bit in complemento a uno,
 * ripiegata e poi complementata.
 *
 * ! IL RIPIEGAMENTO SI FA IN UN CICLO, NON UNA VOLTA SOLA. Sommando
 * abbastanza parole il riporto può a sua volta produrre un riporto: una
 * singola riga `s = (s & 0xFFFF) + (s >> 16)` è giusta quasi sempre, e
 * quel "quasi" è un pacchetto ogni tanto rifiutato dall'altra parte senza
 * che si capisca perché. */
static unsigned int somma_controllo(const unsigned char *dati, unsigned int len)
{
    unsigned int s = 0, i;

    for (i = 0; i + 1 < len; i += 2)
        s += ((unsigned int)dati[i] << 8) | dati[i + 1];
    if (i < len) s += (unsigned int)dati[i] << 8;   /* byte dispari finale */

    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return (~s) & 0xFFFF;
}

/* =============================================================================
 * Tabella ARP
 * ============================================================================= */
static VoceArp *arp_cerca(const unsigned char *ip)
{
    unsigned int ora = uptime_ms();
    int i;

    for (i = 0; i < IP_ARP_VOCI; i++) {
        if (!g_arp[i].usata) continue;
        if (!ip_uguali(g_arp[i].ip, ip)) continue;
        /* Una voce scaduta vale come assente: si preferisce una richiesta
         * ARP in più a un pacchetto mandato a una scheda che non c'è più. */
        if ((int)(ora - g_arp[i].scadenza) >= 0) { g_arp[i].usata = 0; return NULL; }
        return &g_arp[i];
    }
    return NULL;
}

static void arp_registra(const unsigned char *ip, const unsigned char *mac)
{
    unsigned int ora = uptime_ms();
    int i, libero = -1, piu_vecchia = 0;

    for (i = 0; i < IP_ARP_VOCI; i++) {
        if (!g_arp[i].usata) { if (libero < 0) libero = i; continue; }
        if (ip_uguali(g_arp[i].ip, ip)) { libero = i; break; }
        if ((int)(g_arp[i].scadenza - g_arp[piu_vecchia].scadenza) < 0)
            piu_vecchia = i;
    }

    if (libero < 0) libero = piu_vecchia;   /* si butta quella che scade prima */

    memcpy(g_arp[libero].ip, ip, 4);
    memcpy(g_arp[libero].mac, mac, 6);
    g_arp[libero].scadenza = ora + ARP_VITA_MS;
    g_arp[libero].usata    = 1;
}

/* =============================================================================
 * Invio di un frame al driver
 *
 * Non si aspetta la conferma: arriverà nel ciclo principale come un
 * NET_MSG_ESITO qualunque. Fermarsi qui a leggerla vorrebbe dire scartare
 * o rimandare tutto quello che nel frattempo è arrivato — vedi il commento
 * di testa.
 * ============================================================================= */
static void tratta_frame(const unsigned char *f, unsigned int len);

static void manda_frame(const unsigned char *f, unsigned int len)
{
    /* for this machine: into the loopback queue (see g_loop). Full: dropped
     * and counted, TCP sends it again */
    if (len >= 14 + 20 && f[12] == 0x08 && f[13] == 0x00 && e_nostro(f + 30)) {
        unsigned int k;

        if (g_loop_n == LOOP_FRAME) { g_st.scartati++; return; }
        k = (g_loop_testa + g_loop_n) % LOOP_FRAME;
        memcpy(g_loop[k], f, len);
        g_loop_len[k] = len;
        g_loop_n++;
        return;
    }
    if (g_pid_rete <= 0 || ipc_send(g_pid_rete, NET_MSG_INVIA, f, len) < 0) {
        g_st.scartati++;
        return;
    }
    g_st.eth_byte_inviati += len;
    g_st.eth_frame_inviati++;
}

/* the queued frames, in order; what they produce is queued again and
 * handled in the same call (a bound, so a pair of programs bouncing packets
 * cannot keep the loop from the card and the clocks) */
static void loop_svuota(void)
{
    unsigned char f[NET_FRAME_MAX];
    unsigned int  giri = 0, len;

    while (g_loop_n > 0 && giri++ < 4 * LOOP_FRAME) {
        len = g_loop_len[g_loop_testa];
        memcpy(f, g_loop[g_loop_testa], len);
        g_loop_testa = (g_loop_testa + 1) % LOOP_FRAME;
        g_loop_n--;
        g_da_loop = 1;
        tratta_frame(f, len);
        g_da_loop = 0;
    }
}

/* ! WITHOUT WAITING, AND AGAIN AFTER A SECOND OF SILENCE (0.015, the MariaDB
 * stress test, 26 October 2026). A plain ipc_send slept here up to 10 s when
 * the driver's mailbox was full, and the whole stack with it. And a request
 * "in flight" can be lost on the other side: up to e1000 0.002 a frame that
 * did not fit in our mailbox was dropped together with the request, and
 * with g_ricevi_armato still 1 nobody asked again: the card was deaf for
 * good. A NET_MSG_RICEVI more is harmless to the driver (it only records who
 * reads), so one with no frame for RIARMO_MS is sent again. */
static void riarma_ricezione(void)
{
    unsigned int ora;

    if (g_pid_rete <= 0) return;
    ora = uptime_ms();
    if (g_ricevi_armato && ora - g_ricevi_quando < RIARMO_MS) return;
    if (ipc_send(g_pid_rete, NET_MSG_RICEVI | IPC_SENZA_ATTESA, NULL, 0) == 0) {
        g_ricevi_armato = 1;
        g_ricevi_quando = ora;
    }
}

/* =============================================================================
 * ARP
 * ============================================================================= */
static void arp_chiedi(const unsigned char *ip)
{
    unsigned char f[42];
    int i;

    for (i = 0; i < 6; i++) f[i] = 0xFF;
    memcpy(f + 6, g_mac, 6);
    metti16(f + 12, ETH_TIPO_ARP);

    metti16(f + 14, ARP_ETHERNET);
    metti16(f + 16, ETH_TIPO_IP);
    f[18] = 6; f[19] = 4;
    metti16(f + 20, ARP_RICHIESTA);
    memcpy(f + 22, g_mac, 6);
    memcpy(f + 28, g_cfg.ip, 4);
    memset(f + 32, 0, 6);
    memcpy(f + 38, ip, 4);

    manda_frame(f, sizeof(f));
    g_st.arp_richieste_inviate++;
}

static void arp_rispondi(const unsigned char *a_mac, const unsigned char *a_ip)
{
    unsigned char f[42];
    int i;

    memcpy(f, a_mac, 6);
    memcpy(f + 6, g_mac, 6);
    metti16(f + 12, ETH_TIPO_ARP);

    metti16(f + 14, ARP_ETHERNET);
    metti16(f + 16, ETH_TIPO_IP);
    f[18] = 6; f[19] = 4;
    metti16(f + 20, ARP_RISPOSTA);
    memcpy(f + 22, g_mac, 6);
    memcpy(f + 28, g_cfg.ip, 4);
    memcpy(f + 32, a_mac, 6);
    memcpy(f + 38, a_ip, 4);
    (void)i;

    manda_frame(f, sizeof(f));
    g_st.arp_risposte_date++;
}

static void tratta_arp(const unsigned char *f, unsigned int len)
{
    unsigned int op;

    if (len < 42) { g_st.scartati++; return; }
    if (prendi16(f + 14) != ARP_ETHERNET || prendi16(f + 16) != ETH_TIPO_IP)
        { g_st.scartati++; return; }
    if (f[18] != 6 || f[19] != 4) { g_st.scartati++; return; }

    op = prendi16(f + 20);

    /* ! SI IMPARA ANCHE DALLE RICHIESTE, NON SOLO DALLE RISPOSTE. Chi ci
     * chiede chi siamo ci sta dicendo il proprio indirizzo, e quasi
     * sempre subito dopo gli dovremo mandare qualcosa. Registrarlo qui
     * risparmia una richiesta ARP nostra un istante più tardi. */
    if (!ip_nullo(f + 28)) arp_registra(f + 28, f + 22);

    if (op == ARP_RICHIESTA && ip_uguali(f + 38, g_cfg.ip))
        arp_rispondi(f + 22, f + 28);

    /* Se stavamo aspettando proprio questo indirizzo, l'attesa è finita.
     * Lo si controlla dopo aver registrato, così il passo successivo trova
     * la voce già in tabella. */
    if (g_att.stato == ATT_ARP && ip_uguali(f + 28, g_att.hop))
        g_att.stato = ATT_ECHO;   /* il ciclo principale manderà l'echo */
}

/* =============================================================================
 * ICMP / IPv4
 * ============================================================================= */

/* Compone un datagramma IPv4 completo di intestazione Ethernet.
 * Ritorna la lunghezza del frame, 0 se non ci sta. */
static unsigned int componi_ip(unsigned char *f, const unsigned char *mac_dest,
                               const unsigned char *ip_dest,
                               unsigned int protocollo,
                               const unsigned char *carico, unsigned int n)
{
    unsigned int tot = IP_INTEST + n;

    if (ETH_INTEST + tot > NET_FRAME_MAX) return 0;

    if_per(ip_dest);                  /* its card's MAC, before any byte */
    memcpy(f, mac_dest, 6);
    memcpy(f + 6, g_mac, 6);
    metti16(f + 12, ETH_TIPO_IP);

    f[14] = IP_VERSIONE_IHL;
    f[15] = 0;                        /* nessuna priorità */
    metti16(f + 16, tot);
    metti16(f + 18, g_id_ip++);
    metti16(f + 20, 0);               /* nessun flag, nessun frammento */
    f[22] = IP_TTL_USCITA;
    f[23] = (unsigned char)protocollo;
    metti16(f + 24, 0);               /* somma di controllo: dopo */
    memcpy(f + 26, sorgente_per(ip_dest), 4);
    memcpy(f + 30, ip_dest, 4);

    /* La somma dell'intestazione IP copre SOLO l'intestazione, e va
     * calcolata con il campo stesso a zero — che è il motivo per cui si
     * scrive dopo aver riempito tutto il resto. */
    metti16(f + 24, somma_controllo(f + 14, IP_INTEST));

    memcpy(f + 14 + IP_INTEST, carico, n);
    return ETH_INTEST + tot;
}

static void manda_echo(void)
{
    unsigned char f[NET_FRAME_MAX];
    unsigned char icmp[8 + 1024];
    VoceArp      *v;
    unsigned int  n, len, i;

    if_per(g_att.ip);
    v = arp_cerca(g_att.hop);

    if (v == NULL) { g_att.stato = ATT_ARP; return; }

    n = g_att.payload;
    if (n > 1024) n = 1024;

    icmp[0] = ICMP_ECHO_RICH;
    icmp[1] = 0;
    metti16(icmp + 2, 0);             /* somma: dopo */
    metti16(icmp + 4, g_id_icmp);
    metti16(icmp + 6, g_att.seq);

    /* Riempimento riconoscibile: se una risposta torna con i byte
     * cambiati, il confronto lo dice. Zeri non direbbero niente. */
    for (i = 0; i < n; i++) icmp[8 + i] = (unsigned char)('a' + (i % 26));

    /* ! LA SOMMA ICMP COPRE INTESTAZIONE **E** DATI, a differenza di
     * quella IP che copre la sola intestazione. Confonderle è l'errore
     * più comune: il pacchetto parte, sembra giusto, e l'altra parte lo
     * butta senza dire niente. */
    metti16(icmp + 2, somma_controllo(icmp, 8 + n));

    len = componi_ip(f, v->mac, g_att.ip, IP_PROTO_ICMP, icmp, 8 + n);
    if (len == 0) return;

    manda_frame(f, len);
    g_st.ip_inviati++;
    g_att.inizio = uptime_ms();
}

/* Risponde a un ping che arriva da fuori. Si riusa il pacchetto ricevuto:
 * la risposta è identica alla richiesta salvo il tipo, che è quello che
 * dice la specifica — e riscriverla da zero vorrebbe dire copiare il
 * carico due volte per ottenere lo stesso frame. */
static void rispondi_echo(const unsigned char *f, unsigned int len,
                          unsigned int ihl, unsigned int len_icmp)
{
    unsigned char risp[NET_FRAME_MAX];
    unsigned char icmp[NET_FRAME_MAX];
    const unsigned char *sorgente = f + 14 + 12;
    VoceArp      *v;
    unsigned int  n;

    if (len_icmp > sizeof(icmp)) return;
    (void)len;

    memcpy(icmp, f + 14 + ihl, len_icmp);
    icmp[0] = ICMP_ECHO_RISP;
    icmp[1] = 0;
    metti16(icmp + 2, 0);
    metti16(icmp + 2, somma_controllo(icmp, len_icmp));

    /* Chi ci ha pinga to è quasi sempre già in tabella: il suo frame è
     * arrivato, quindi il MAC lo conosciamo. Se non c'è (voce scaduta
     * fra l'arrivo e adesso) si rinuncia invece di mandare in broadcast:
     * una risposta ICMP non vale una tempesta. */
    /* ! SE NON E' IN TABELLA, IL SUO MAC STA NEL FRAME APPENA ARRIVATO
     * (8 ottobre 2026). Rinunciare voleva dire non rispondere MAI al ping di
     * una macchina con cui non si era ancora parlato per primi: sul PC di
     * prova il telnet andava e il ping no. Non e' un broadcast: si risponde
     * a chi ha scritto, all'indirizzo da cui ha scritto. */
    v = arp_cerca(sorgente);

    n = componi_ip(risp, v ? v->mac : f + 6, sorgente, IP_PROTO_ICMP, icmp, len_icmp);
    if (n == 0) return;

    manda_frame(risp, n);
    /* ! ANCHE QUESTO E' UN DATAGRAMMA CHE ESCE. Il contatore stava solo
     * in manda_echo(), e una macchina che aveva risposto a tre ping
     * dichiarava «IP inviati 0» mentre ne aveva spediti tre. Un contatore
     * che non conta tutto e' peggio di un contatore assente: non lascia il
     * dubbio, da' una risposta sbagliata. */
    g_st.ip_inviati++;
    g_st.echo_serviti++;
}

/* =============================================================================
 * UDP
 * ============================================================================= */
static int udp_cerca(unsigned int porta)
{
    int i;

    for (i = 0; i < (int)g_udp_n; i++)
        if (g_udp[i].usata && g_udp[i].porta == porta) return i;
    return -1;
}

/* (voce 101) a port may be open once per card: the one of group g */
static int udp_cerca_di(unsigned int porta, unsigned int g)
{
    int i;

    for (i = 0; i < (int)g_udp_n; i++)
        if (g_udp[i].usata && g_udp[i].porta == porta &&
            padrone_di(g_udp[i].proprietario, &g_udp[i].altri, g)) return i;
    return udp_cerca(porta);
}

/* what arrived on the current card: the port bound to it, else the free one */
static int udp_cerca_rx(unsigned int porta)
{
    int i, libera = -1;

    for (i = 0; i < (int)g_udp_n; i++) {
        if (!g_udp[i].usata || g_udp[i].porta != porta) continue;
        if (g_udp[i].iface == (int)g_ifi) return i;
        if (g_udp[i].iface < 0 && libera < 0) libera = i;
    }
    return libera;
}

/* a port that would clash with `porta` bound to iface (-1 any) */
static int udp_cerca_scontro(unsigned int porta, int iface)
{
    int i;

    for (i = 0; i < (int)g_udp_n; i++)
        if (g_udp[i].usata && g_udp[i].porta == porta &&
            (iface < 0 || g_udp[i].iface < 0 || g_udp[i].iface == iface)) return i;
    return -1;
}

/* the first reader of port i, taken off the queue (0 = none) */
static unsigned int udp_lettore_prendi(int i)
{
    Altri       *l = &g_udp[i].lettori;
    unsigned int p;

    if (l->n == 0) return 0;
    p = l->v[0];
    memmove(l->v, l->v + 1, (l->n - 1u) * sizeof(unsigned int));
    l->n--;
    return p;
}

static void udp_coda_vuota(int i)
{
    UdpAttesa *a;

    while ((a = g_udp[i].coda) != NULL) { g_udp[i].coda = a->dopo; free(a); }
    g_udp[i].coda_fine = NULL;
    g_udp[i].coda_byte = 0;
}

static void udp_coda_metti(int i, const unsigned char *msg, unsigned int n)
{
    UdpAttesa *a;

    if (g_udp[i].coda_byte + sizeof(*a) + n > UDP_CODA_MAX ||
        (a = (UdpAttesa *)malloc(sizeof(*a) + n)) == NULL) {
        g_st.scartati++;
        return;
    }
    a->dopo = NULL;
    a->n    = n;
    memcpy(a->msg, msg, n);
    if (g_udp[i].coda_fine) g_udp[i].coda_fine->dopo = a;
    else                    g_udp[i].coda = a;
    g_udp[i].coda_fine  = a;
    g_udp[i].coda_byte += sizeof(*a) + n;
}

/* the oldest kept datagram to `client`: 1 sent, 0 there is none, -1 gone */
static int udp_coda_dai(int i, unsigned int client)
{
    UdpAttesa *a = g_udp[i].coda;

    if (a == NULL) return 0;
    if (ipc_send(client, IP_MSG_UDP_DATI, a->msg, a->n) < 0) return -1;
    g_udp[i].coda = a->dopo;
    if (a->dopo == NULL) g_udp[i].coda_fine = NULL;
    g_udp[i].coda_byte -= sizeof(*a) + a->n;
    free(a);
    return 1;
}

/* the readers of group g leave the queue of port i (its close) */
static void udp_lettori_togli_gruppo(int i, unsigned int g)
{
    Altri       *l = &g_udp[i].lettori;
    unsigned int a, b = 0;

    for (a = 0; a < l->n; a++)
        if (gruppo_di(l->v[a]) != g) l->v[b++] = l->v[a];
    l->n = b;
}

/* =============================================================================
 * Somma di controllo UDP
 *
 * ! NON COPRE SOLO IL DATAGRAMMA: davanti c'e' una PSEUDO-INTESTAZIONE
 * fatta di indirizzo sorgente, destinazione, un byte a zero, il numero di
 * protocollo e la lunghezza UDP. Quei dodici byte non viaggiano sul cavo:
 * esistono solo per essere sommati, e servono a far accorgere al
 * destinatario che un pacchetto e' arrivato all'host sbagliato.
 *
 * Si compone tutto in un buffer e si somma in una volta sola, invece di
 * sommare a pezzi: somma_controllo() lavora su un blocco contiguo, e
 * cucire due somme parziali vuol dire gestire a mano il byte dispari di
 * mezzo — che e' il punto preciso in cui queste implementazioni sbagliano.
 * ============================================================================= */
/* ! IL PROTOCOLLO E' UN PARAMETRO, e prima era scritto dentro. UDP e TCP
 * usano la STESSA pseudo-intestazione salvo quel byte: duplicare la
 * funzione avrebbe significato due posti dove sbagliare la stessa cosa,
 * e la somma di controllo e' precisamente il punto in cui un errore non
 * si vede — il pacchetto parte, sembra giusto, e l'altro lo butta. */
static unsigned char g_somma_buf[12 + 4 + NET_FRAME_MAX];

static unsigned int pseudo_somma(const unsigned char *src, const unsigned char *dst,
                                 unsigned int protocollo,
                                 const unsigned char *seg, unsigned int len)
{
    if (len > sizeof(g_somma_buf) - 12u) return 0xFFFF;

    memcpy(g_somma_buf, src, 4);
    memcpy(g_somma_buf + 4, dst, 4);
    g_somma_buf[8] = 0;
    g_somma_buf[9] = (unsigned char)protocollo;
    metti16(g_somma_buf + 10, len);
    memcpy(g_somma_buf + 12, seg, len);

    return somma_controllo(g_somma_buf, 12 + len);
}

static unsigned int udp_prepara_somma(const unsigned char *src,
                                      const unsigned char *dst,
                                      const unsigned char *udp,
                                      unsigned int len_udp)
{
    return pseudo_somma(src, dst, IP_PROTO_UDP, udp, len_udp);
}

/* Da scrivere nel campo di un datagramma in partenza (che deve avere il
 * campo stesso a zero mentre si calcola).
 *
 * ! IL RISULTATO 0 SI SCRIVE COME 0xFFFF. In UDP il valore zero nel campo
 * significa «somma non calcolata»: una somma che venisse davvero zero
 * spegnerebbe il controllo invece di superarlo. I due valori sono
 * equivalenti in complemento a uno, e la specifica dice di usare l'altro. */
static unsigned int somma_udp(const unsigned char *src, const unsigned char *dst,
                              const unsigned char *udp, unsigned int len_udp)
{
    unsigned int s = udp_prepara_somma(src, dst, udp, len_udp);

    return (s == 0) ? 0xFFFF : s;
}

/* Verifica di un datagramma arrivato: si risomma tutto CON il campo com'e'
 * arrivato, e deve venire zero. */
static int somma_udp_valida(const unsigned char *src, const unsigned char *dst,
                            const unsigned char *udp, unsigned int len_udp)
{
    return udp_prepara_somma(src, dst, udp, len_udp) == 0;
}

/* Invia un datagramma. Il MAC del prossimo salto deve essere gia' noto:
 * chi chiama ha gia' risolto (o e' broadcast). */
static int udp_manda(const unsigned char *mac_dest, const unsigned char *ip_dest,
                     unsigned int porta_loc, unsigned int porta_dest,
                     const unsigned char *dati, unsigned int n)
{
    static unsigned char udp[8 + UDP_CARICO_MAX];
    unsigned char        f[NET_FRAME_MAX];
    unsigned int         len;

    if (n > UDP_CARICO_MAX) return -EMSGSIZE;

    metti16(udp,     porta_loc);
    metti16(udp + 2, porta_dest);
    metti16(udp + 4, 8 + n);
    metti16(udp + 6, 0);
    if (n) memcpy(udp + 8, dati, n);

    metti16(udp + 6, somma_udp(sorgente_per(ip_dest), ip_dest, udp, 8 + n));

    len = componi_ip(f, mac_dest, ip_dest, IP_PROTO_UDP, udp, 8 + n);
    if (len == 0) return -EMSGSIZE;

    manda_frame(f, len);
    g_st.ip_inviati++;
    g_st.udp_inviati++;
    return 0;
}

static void tratta_udp(const unsigned char *f, unsigned int ihl, unsigned int tot)
{
    const unsigned char *ip  = f + 14;
    const unsigned char *udp = f + 14 + ihl;
    unsigned int len_udp = tot - ihl;
    unsigned int porta_dest, porta_sorg, n;
    int          i;

    if (len_udp < 8) { g_st.scartati++; return; }

    porta_sorg = prendi16(udp);
    porta_dest = prendi16(udp + 2);

    /* La lunghezza dichiarata dentro UDP deve stare dentro quella
     * dichiarata da IP: se e' piu' grande, seguirla vorrebbe dire leggere
     * byte che non fanno parte del pacchetto. */
    n = prendi16(udp + 4);
    if (n < 8 || n > len_udp) { g_st.scartati++; return; }
    n -= 8;

    /* ! SOMMA A ZERO = «NON CALCOLATA», E VA ACCETTATA. In UDP su IPv4
     * il controllo e' facoltativo e c'e' chi non lo usa: rifiutare quei
     * datagrammi farebbe sparire traffico legittimo senza dire niente. */
    if (prendi16(udp + 6) != 0 &&
        !somma_udp_valida(ip + 12, ip + 16, udp, n + 8)) {
        g_st.checksum_errati++;
        return;
    }

    i = udp_cerca_rx(porta_dest);
    if (i < 0) { g_st.udp_senza_porta++; return; }

    g_st.udp_ricevuti++;

    {
        static unsigned char msg[sizeof(IpUdpDati) + UDP_CARICO_MAX];
        IpUdpDati            d;

        if (n > UDP_CARICO_MAX) return;

        memcpy(d.ip, ip + 12, 4);
        d.porta        = porta_sorg;
        d.porta_locale = porta_dest;
        d.len          = n;

        memcpy(msg, &d, sizeof(d));
        if (n) memcpy(msg + sizeof(d), udp + 8, n);

        /* the first reader that is still there takes it */
        {
            unsigned int chi;

            while ((chi = udp_lettore_prendi(i)) != 0)
                if (ipc_send(chi, IP_MSG_UDP_DATI, msg, sizeof(d) + n) >= 0) return;
            udp_coda_metti(i, msg, sizeof(d) + n);
        }
    }
}

/* Dichiarate qui perche' il TCP sta PRIMA di loro nel file: spostarlo
 * dopo vorrebbe dire metterlo dopo tratta_ip(), che lo chiama. */
static void rispondi_esito(unsigned int client, int codice);
static int  prossimo_salto(const unsigned char *dest, unsigned char *hop);

/* =============================================================================
 * TCP — connessioni in uscita
 *
 * Cosa NON fa (riordino, congestione, SACK, RTO misurato) sta scritto in
 * drivers/net/ip_proto.h, insieme al perche'. Qui c'e' la macchina.
 *
 * -----------------------------------------------------------------------------
 * ! I NUMERI DI SEQUENZA SI CONFRONTANO CON LA SOTTRAZIONE, MAI CON `<`
 *
 * Sono a 32 bit e si avvolgono. `a < b` su due numeri a cavallo
 * dell'avvolgimento da' la risposta rovesciata, e succede una volta ogni
 * 4 GB trasmessi — cioe' raramente, e sempre quando la connessione e'
 * carica. La forma giusta e' `(int32_t)(a - b) < 0`, che resta corretta
 * perche' la differenza e' piccola anche quando i due valori sono
 * lontanissimi.
 * ============================================================================= */

#define TCP_FIN   0x01
#define TCP_SYN   0x02
#define TCP_RST   0x04
#define TCP_PSH   0x08
#define TCP_ACK   0x10

/* Buffer per connessione. 4 KB per verso: due connessioni FTP ne usano 16 KB
 * in tutto, che su un processo ring3 e' poco. Tutte e 24 insieme fanno 192 KB.
 *
 * ! ALZARLO NON SERVE, ED E' MISURATO — due volte, e la seconda ha corretto
 * la prima. L'8 settembre 2026 (@DIF-TCPBUF), scaricando un file da 759 KB da
 * un server locale con `scarica -i`, che da oggi stampa da solo quanto ci ha
 * messo:
 *
 *     coda del driver   finestra   tempo    persi in coda   fuori sequenza
 *          8 posti        4 KB      0,6 s         0                0
 *          8 posti       16 KB     18,3 s        12              120
 *         64 posti        4 KB      0,5 s         0                0
 *         64 posti       16 KB      0,6 s         0                0
 *
 * ! LA FINESTRA NON C'ENTRAVA: ERA LA CODA DEL DRIVER. Con 8 posti la finestra
 * larga faceva perdere 12 frame nel driver (CODA_N in drivers/e1000/e1000.c) e
 * ognuno ne faceva scartare una decina dietro di se' — vedi tcp_fuori_seq —
 * per un totale di 132 pacchetti da rifare, a colpi di RTO. Con 64 posti quel
 * costo sparisce del tutto.
 *
 * ! E ALLORA PERCHE' 4096 RESTA? Perche' con la coda a posto la finestra piu'
 * larga NON FA GUADAGNARE NIENTE: 0,5 s contro 0,6, cioe' la stessa cosa a
 * meno della risoluzione dell'orologio. E costa: 24 connessioni per due versi
 * fanno 192 KB a 4 KB di finestra e 768 KB a 16. Si paga tre quarti di
 * megabyte per non guadagnare niente di misurabile.
 *
 * ! E LA FINESTRA DA 4 KB NON SI CHIUDE MAI: zero riaperture e zero finestre a
 * zero in tutto lo scaricamento. Chi un giorno vorra' alzarla — perche' avra'
 * una rete vera, con un ritardo vero — trovi qui il metodo: si misura col
 * tempo che stampa `scarica`, e si guardano `ipcfg` (fuori sequenza, buffer
 * pieno) e `nettest -c` (persi in coda, persi dalla scheda) PRIMA di
 * concludere.
 * ============================================================================= */
#define TCP_BUF        4096

/* =============================================================================
 * ! LA FINESTRA DI RICEZIONE E' DIVENTATA GRANDE (9 ottobre 2026), e la misura
 * qui sopra resta vera: era fatta contro un server LOCALE, a ritardo zero, e
 * li' la finestra non conta. Su Internet conta, ed e' aritmetica: l'altro puo'
 * avere in volo al massimo una finestra per ogni andata e ritorno. Verso il
 * repository (47 ms misurati) 4096 byte fanno 85 KB al secondo, qualunque sia
 * la linea: l'utente, scaricando Exilla, «il download e' piuttosto lento».
 * Con 64 KB il tetto sale a piu' di un megabyte al secondo.
 *
 * ! IL BUFFER GRANDE NON STA NELLA TABELLA: si prende alla prima volta che una
 * connessione ne ha bisogno e resta suo. Ventiquattro connessioni per 64 KB
 * sarebbero un mega e mezzo fermo anche su una macchina che ne apre una; cosi'
 * si paga per quelle che si usano davvero. Se la memoria non c'e', la
 * connessione lavora coi 4 KB di riserva che ha dentro, come prima.
 *
 * ! `-w <KB>` sceglie la misura (da 4 a 63): per una macchina piccola, o per
 * una scheda che perde i pacchetti quando arrivano a raffiche.
 *
 * ! E CON LA FINESTRA LARGA SI TENGONO I PEZZI FUORI ORDINE. Prima si
 * scartavano: con tre segmenti in volo costava poco, con quarantacinque un
 * pacchetto perso farebbe rimandare tutti quelli dietro. Stanno gia' al loro
 * posto nel buffer - oltre i byte buoni, alla distanza giusta - e una piccola
 * lista dice quali tratti sono arrivati (TCP_FS). Quando arriva il pezzo che
 * mancava, i tratti contigui diventano buoni senza copiare niente.
 * ============================================================================= */
#define TCP_RX_MAX     64512u  /* 63 KB: sotto i 65535 che il campo sa dire */

/* =============================================================================
 * ! THE SEND QUEUE GROWS TOO (0.024, 8 November 2026, voce 1a of @CODA-20-10).
 * Up to 0.023 a connection could have at most TCP_BUF (4 KB) in flight on the
 * way OUT, whatever the line: 85 KB/s towards a server 47 ms away. That is the
 * asymmetry netspeed shows. Now a connection starts with the 4 KB it has
 * inside (tx_riserva) and takes a large queue (g_tx_dim, 63 KB by default,
 * `-W <KB>`) only the first time the small one is full - an HTTP request or
 * a short answer never costs more than before. At most g_tx_grandi_max large
 * queues at once (a sixteenth of the RAM, as for receiving); past that the
 * connection keeps working with its 4 KB.
 *
 * ! AND A LARGE QUEUE NEEDS CONGESTION CONTROL. With 4 KB in flight a burst
 * was three segments; with 63 KB it would be forty-five, at once, into a
 * router that may hold fewer. So 0.024 has the minimum of RFC 5681: slow
 * start from ten segments (RFC 6928), congestion avoidance (one segment per
 * round trip), fast retransmit on the third duplicate ACK with fast recovery,
 * and on a timeout one segment and slow start again. On a LAN with the
 * window open nothing changes: cwnd grows past the window in a few ACKs.
 *
 * ! THE BYTES START AT tx_off, as rx_off does for receiving: an ACK only
 * moves the offset. With a memmove per ACK (up to 0.023) a 63 KB queue would
 * copy itself forty-five times per window.
 * ============================================================================= */
#define TCP_TX_MAX     64512u
static unsigned int g_tx_dim = TCP_TX_MAX;
static unsigned int g_tx_grandi_max = 256;
static unsigned int g_tx_grandi = 0;
#define TCP_CWND_INIZIO (10u * TCP_MSS)
#define TCP_FS         8       /* tratti fuori ordine tenuti da parte */
static unsigned int g_rx_dim = TCP_RX_MAX;
#define TCP_MSS        1400    /* sotto i 1460 tipici: lascia margine, e
                                  non frammentiamo comunque */
#define TCP_RTO_MS     600     /* primo intervallo di ritrasmissione */
#define TCP_TENTATIVI  6       /* poi si dichiara persa la connessione */
#define TCP_APERTURA_MS 5000   /* attesa predefinita per il collegamento */
/* ! FIN_WAIT_2 HA UNA SCADENZA (28 settembre 2026): il nostro FIN confermato,
 * si aspetta quello dell'altro — ma un server che non lo manda teneva lo slot
 * per sempre. Linux aspetta 60 s (tcp_fin_timeout); qui gli slot sono 24. */
#define TCP_FIN2_MS    30000

/* Stati interni. Sono piu' di quelli che vede un client (IP_TCP_*) perche'
 * la chiusura ordinata di TCP ha piu' passi di quanti ne interessino a
 * chi usa la connessione. IP_TCPS_* in ip_proto.h repeats these numbers
 * for `ipcfg -tcp`: a new state goes there too. */
#define S_LIBERA     0
#define S_SYN_INVIA  1   /* SYN mandato, aspetto SYN+ACK */
#define S_APERTA     2
#define S_FIN_MIO    3   /* ho mandato FIN, aspetto che lo confermi */
#define S_FIN_SUO    4   /* lui ha mandato FIN, io posso ancora scrivere */
#define S_ULTIMO_ACK 5   /* entrambi i FIN mandati, aspetto l'ultimo ACK */
#define S_MORTA      6   /* finita o azzerata: resta finche' il client legge */

/* ! L'ASCOLTATORE OCCUPA UNO SLOT MA NON E' UNA CONNESSIONE: non ha un altro
 * capo, non ha numeri di sequenza, non si legge e non si scrive. Tenerlo nella
 * stessa tabella evita una seconda tabella con le sue regole di vita — e la
 * ricerca in tratta_tcp lo salta da sola, perche' non ha porta remota. */
#define S_ASCOLTA    7   /* aspetta SYN su porta_loc */
#define S_SYN_RICEV  8   /* SYN ricevuto, SYN+ACK mandato, aspetto l'ACK */

typedef struct {
    int           stato;
    unsigned char ip[4];
    unsigned char mac[6];        /* prossimo salto, risolto all'apertura */
    unsigned int  porta_loc, porta_rem;

    unsigned int  snd_una;       /* piu' vecchio non confermato */
    unsigned int  snd_nxt;       /* prossimo da mandare */
    unsigned int  rcv_nxt;       /* prossimo atteso */
    unsigned int  fin_seq;       /* numero di sequenza del nostro FIN */
    unsigned char fin_fuori;     /* our FIN is on the wire (0.018) */
    unsigned int  finestra;      /* quella annunciata dall'altro */
    unsigned int  fin_nostra;    /* l'ultima che abbiamo annunciato NOI */

    unsigned char *tx;           /* the large queue (0.024), or NULL: tx_riserva */
    unsigned int  tx_dim;        /* its size; 0 while tx is NULL */
    unsigned int  tx_off;        /* where the unconfirmed bytes start */
    unsigned int  tx_len;        /* byte in coda, confermati compresi */
    unsigned char tx_riserva[TCP_BUF];
    /* congestion control (0.024, RFC 5681): cwnd 0 = not started yet */
    unsigned int  cwnd, ssthresh;
    unsigned int  ack_doppi;     /* duplicate ACKs in a row */
    unsigned int  recupero;      /* in fast recovery until recupero_fino is acked */
    unsigned int  recupero_fino; /* "recover" of RFC 6582: snd_max at the last loss */
    unsigned int  snd_max;       /* the highest sequence ever sent (0.024) */
    unsigned int  in_arrivo;     /* the client's write goes on in the next
                                    message: hold back a short last segment */
    unsigned char *rx;           /* vedi rx_cap(): grande, o la riserva */
    unsigned int  rx_dim;
    unsigned char rx_riserva[TCP_BUF];
    unsigned int  rx_len;
    /* I tratti arrivati fuori ordine, in numeri di sequenza [da, a). */
    struct { unsigned int da, a; } fs[TCP_FS];
    unsigned int  fs_n;
    /* Un FIN arrivato su uno di quei tratti: vale quando ci si arriva. */
    unsigned int  fin_att;
    int           fin_c;
    /* ! DOVE COMINCIANO I BYTE BUONI DENTRO rx. Fino all'8 settembre 2026 non
     * c'era: i dati stavano SEMPRE all'inizio, e ogni lettura ricopiava a mano
     * — un byte per volta — tutto quello che restava, cioe' un costo per
     * lettura proporzionale a quanto c'era nel buffer.
     *
     * ! NON E' LA CAUSA DELLA LENTEZZA CHE SI CERCAVA, e va detto perche' era
     * il primo sospetto: togliendo quel ciclo, il tempo di uno scaricamento
     * da 759 KB non e' cambiato di un secondo — ne' a 4 KB (8 s prima, 8 s
     * dopo) ne' a 16 KB (26 s prima, 25 s dopo). La causa e' un'altra e sta
     * scritta sopra TCP_BUF.
     *
     * Resta perche' e' meno lavoro a parita' di tutto, e perche' il giorno che
     * la finestra si potra' alzare quel ciclo tornerebbe a farsi sentire. */
    unsigned int  rx_off;

    unsigned int  rto_scade;
    unsigned int  rto_ms;
    unsigned int  tentativi;

    unsigned int  proprietario;  /* chi l'ha aperta */
    Altri         altri;         /* the other owners (fork, 0.021) */
    /* A listener: the accept() calls waiting after the first one (that is
     * attesa_pid), in order. Until 0.020 a second one took the first one's
     * place and the first never got an answer (0.021). */
    struct AttesaAcc *acc;
    unsigned int  acc_n, acc_posti;

    /* ! LA CONNESSIONE NATA DA UN SYN RICORDA CHI ASCOLTAVA, e non il
     * contrario: una coda dentro l'ascoltatore vorrebbe dire un vettore con
     * una lunghezza da scegliere, e la scelta sbagliata sarebbe silenziosa —
     * le connessioni in eccesso sparirebbero senza che nessuno lo dica. Cosi'
     * invece il limite e' uno solo, quello della tabella, ed e' lo stesso che
     * si vede rifiutando una connessione in uscita. */
    unsigned int  ascoltatore;   /* id dell'ascoltatore che l'ha generata */
    unsigned int  accettata;     /* 1 dopo che un ACCETTA l'ha consegnata */
    unsigned int  attesa_pid;    /* chi aspetta una risposta */
    unsigned int  attesa_tipo;   /* IP_MSG_TCP_APRI o IP_MSG_TCP_RICEVI */
    unsigned int  attesa_scade;

    /* ! IL CLIENTE HA CHIUSO: quel che arriva ancora non lo leggera' nessuno
     * (28 settembre 2026). Senza questo segno uno slot S_MORTA con dei byte
     * non letti — l'avviso di chiusura del TLS, la coda di una pagina
     * interrotta — non tornava mai libero, e dopo una pagina di Wikipedia (55
     * richieste, piu' server) la tabella era piena: -ENFILE alla richiesta
     * dopo, «non riesco a connettermi (-23)». */
    unsigned int  chiusa_cliente;
    unsigned int  fin2_scade;    /* FIN_WAIT_2: quando smettere di aspettare */

    /* --- 0.016: kept across reuse of the slot --- */
    unsigned int  numero;        /* slot + 1: the id the programs see */
    /* the hash chain of tratta_tcp (see tcp_cerca) */
    unsigned int  in_hash, h_dopo;
    /* epoll: the sets this connection is in (IP_MSG_INS_*, 0.023): m0,
     * then mx[0..mx_n-1] */
    Membro        m0;
    Membro       *mx;
    unsigned int  mx_n;
    /* poll: the IP_MSG_TCP_ASPETTA waiting on it (g_ins index + 1) */
    unsigned int  att;
} Conn;

/* =============================================================================
 * ! THE TABLE GROWS AS IT IS USED (0.016, 26 October 2026). Until 0.015 it was
 * a static array of 24 slots, 8 KB each. For a thousand clients and more of
 * the MariaDB stress test that would be 32 MB sitting in every ip.drv, also on
 * the machines that open three connections. Now g_tcp holds pointers: the
 * slots 0..g_tcp_n-1 are allocated (in order, the first time the table gets
 * that far) and are reused; the others do not exist yet.
 *
 * ! A SEGMENT FINDS ITS CONNECTION BY HASH (tcp_cerca): looking through four
 * thousand slots for every segment would cost more than the segment.
 *
 * ! A LARGE RECEIVE BUFFER IS FREED WHEN THE SLOT IS (tcp_slot_azzera).
 * Until 0.015 a connection slot kept the 63 KB buffer it had taken - and
 * the memset of the next connection in that slot threw the pointer away:
 * every reuse of a slot that had received a lot lost 63 KB for good. At
 * most RX_GRANDI_MAX are taken at once (a sixteenth of the RAM since 0.017); the others use the 4 KB
 * that every slot has inside.
 * ============================================================================= */
/* ! NO CEILING IN THE CODE (0.017, 27 October 2026, the user's choice: only
 * the limits of a configuration that can be changed). The array of
 * pointers grows too (realloc), up to g_tcp_max: `tcpmax` in kernel.cfg, or
 * from the RAM - one connection per 32 KB, so a quarter of the RAM if every
 * one held its large buffer (65536 on 2 GB). See tcp_limiti. */
static Conn       **g_tcp = NULL;
static unsigned int g_tcp_n = 0, g_tcp_posti = 0;
static unsigned int g_tcp_max = IP_TCP_CONNESSIONI;
/* 8192 chains: at the 32 thousand clients the user asked for, four per chain */
#define TCP_HASH       8192
static unsigned int g_tcp_hash[TCP_HASH];      /* first slot + 1 of a chain */
/* how many large (63 KB) receive buffers at once: a sixteenth of the RAM
 * (0.017; 256 = 16 MB until 0.016), never fewer than 256 - see tcp_limiti */
static unsigned int g_rx_grandi_max = 256;
#define RX_GRANDI_MAX  g_rx_grandi_max
static unsigned int g_rx_grandi = 0;

#include "tcp_rx.inc"

/* The send queue of c (0.024): the large one if it has it, else the 4 KB
 * inside. The unconfirmed bytes are tx_dati(c)[0 .. tx_len). */
static unsigned char *tx_base(Conn *c)
{
    return c->tx != NULL ? c->tx : c->tx_riserva;
}

static unsigned int tx_cap(const Conn *c)
{
    return c->tx != NULL ? c->tx_dim : TCP_BUF;
}

static unsigned char *tx_dati(Conn *c)
{
    return tx_base(c) + c->tx_off;
}

/* Room for `voluti` more bytes at the end of the queue: first the bytes go
 * back to the start (only when the end is reached, so once per queue-full,
 * not once per ACK), then, if 4 KB are not enough, the large queue. Returns
 * how many bytes fit. */
static unsigned int tx_fai_posto(Conn *c, unsigned int voluti)
{
    unsigned int cap = tx_cap(c);

    if (c->tx == NULL && c->tx_len + voluti > TCP_BUF && g_tx_dim > TCP_BUF &&
        g_tx_grandi < g_tx_grandi_max) {
        unsigned char *g = (unsigned char *)malloc(g_tx_dim);

        if (g != NULL) {
            if (c->tx_len > 0) memcpy(g, c->tx_riserva + c->tx_off, c->tx_len);
            c->tx     = g;
            c->tx_dim = g_tx_dim;
            c->tx_off = 0;
            g_tx_grandi++;
            cap = g_tx_dim;
        }
    }
    if (c->tx_off > 0 && c->tx_off + c->tx_len + voluti > cap) {
        memmove(tx_base(c), tx_base(c) + c->tx_off, c->tx_len);
        c->tx_off = 0;
    }
    return cap - c->tx_off - c->tx_len < voluti ? cap - c->tx_off - c->tx_len : voluti;
}

/* Bytes in flight now: sent and not yet confirmed. */
static unsigned int tcp_in_volo(const Conn *c)
{
    return c->snd_nxt - c->snd_una;
}

/* cwnd and ssthresh the first time they are needed (RFC 6928: ten segments). */
static void tcp_cwnd_parti(Conn *c)
{
    if (c->cwnd == 0) {
        c->cwnd          = TCP_CWND_INIZIO;
        c->ssthresh      = 0xFFFFFFFFu;
        c->snd_max       = c->snd_nxt;
        c->recupero_fino = c->snd_una - 1u;
    }
}

/* Half of what is in flight, never under two segments (RFC 5681, eq. 4). */
static unsigned int tcp_meta_volo(const Conn *c)
{
    unsigned int m = tcp_in_volo(c) / 2u;

    return m < 2u * TCP_MSS ? 2u * TCP_MSS : m;
}

static unsigned int tcp_chiave(const unsigned char ip[4], unsigned int porta_loc,
                               unsigned int porta_rem)
{
    unsigned int h = porta_loc * 31u + porta_rem * 2654435761u;

    h ^= ((unsigned int)ip[0] << 24 | (unsigned int)ip[1] << 16 |
          (unsigned int)ip[2] << 8 | ip[3]) * 40503u;
    return (h ^ (h >> 13)) & (TCP_HASH - 1u);
}

/* The connection now has both ports and the address: findable. */
static void tcp_hash_metti(Conn *c)
{
    unsigned int k = tcp_chiave(c->ip, c->porta_loc, c->porta_rem);

    if (c->in_hash) return;
    c->h_dopo     = g_tcp_hash[k];
    g_tcp_hash[k] = c->numero;
    c->in_hash    = 1;
}

static void tcp_hash_togli(Conn *c)
{
    unsigned int  k = tcp_chiave(c->ip, c->porta_loc, c->porta_rem);
    unsigned int *q = &g_tcp_hash[k];

    if (!c->in_hash) return;
    while (*q != 0) {
        Conn *x = g_tcp[*q - 1u];

        if (x == c) { *q = c->h_dopo; break; }
        q = &x->h_dopo;
    }
    c->in_hash = 0;
    c->h_dopo  = 0;
}

/* The live connection a segment belongs to, or NULL. */
static Conn *tcp_cerca(const unsigned char ip[4], unsigned int porta_loc,
                       unsigned int porta_rem)
{
    unsigned int n = g_tcp_hash[tcp_chiave(ip, porta_loc, porta_rem)];

    while (n != 0) {
        Conn *k = g_tcp[n - 1u];

        if (k->stato != S_LIBERA && k->stato != S_MORTA &&
            k->porta_loc == porta_loc && k->porta_rem == porta_rem &&
            ip_uguali(k->ip, ip)) return k;
        n = k->h_dopo;
    }
    return NULL;
}

static void ins_stacca(Conn *c);
static void tcp_evento(Conn *c);
static void tcp_manda_fin(Conn *c);

static Conn *tcp_num(unsigned int numero)
{
    return (numero != 0 && numero <= g_tcp_n) ? g_tcp[numero - 1u] : NULL;
}
static int  da_accettare(const Conn *c);

/* The listener of a connection that came from a SYN, if it is still there. */
static Conn *tcp_suo_ascoltatore(const Conn *c)
{
    Conn *a = tcp_num(c->ascoltatore);

    if (a == NULL || a == c || a->stato != S_ASCOLTA || a->porta_loc != c->porta_loc)
        return NULL;
    return a;
}

/* An owner of c still alive, or 0 (see «MORE THAN ONE OWNER») */
static unsigned int conn_viva(Conn *c)
{
    if (c->ascoltatore != 0 && !c->accettata) {
        Conn *a = tcp_suo_ascoltatore(c);

        if (a != NULL) return padroni_vivi(&a->proprietario, &a->altri);
    }
    return padroni_vivi(&c->proprietario, &c->altri);
}

/* --- accept() waiting on a listener (0.021) ------------------------------- */
struct AttesaAcc { unsigned int pid, scade; };

/* The next one in the queue becomes the one waiting (attesa_pid). */
static void acc_avanza(Conn *asc)
{
    if (asc->attesa_pid != 0 || asc->acc_n == 0) return;
    asc->attesa_pid   = asc->acc[0].pid;
    asc->attesa_scade = asc->acc[0].scade;
    asc->attesa_tipo  = IP_MSG_TCP_ACCETTA;
    memmove(asc->acc, asc->acc + 1, (asc->acc_n - 1u) * sizeof(struct AttesaAcc));
    asc->acc_n--;
}

/* 0, or -ENOMEM */
static int acc_accoda(Conn *asc, unsigned int pid, unsigned int scade)
{
    unsigned int i;

    for (i = 0; i < asc->acc_n; i++)
        if (asc->acc[i].pid == pid) { asc->acc[i].scade = scade; return 0; }
    if (asc->acc_n == asc->acc_posti) {
        unsigned int      posti = asc->acc_posti ? asc->acc_posti * 2u : 8u;
        struct AttesaAcc *v = (struct AttesaAcc *)realloc(asc->acc, posti * sizeof(*v));

        if (v == NULL) return -ENOMEM;
        asc->acc = v;
        asc->acc_posti = posti;
    }
    asc->acc[asc->acc_n].pid   = pid;
    asc->acc[asc->acc_n].scade = scade;
    asc->acc_n++;
    return 0;
}

/* Every one in the queue gets `codice` (a listener closed: -ECONNABORTED). */
static void acc_annulla(Conn *asc, int codice)
{
    unsigned int i;
    IpEsito      e;

    e.codice = codice;
    for (i = 0; i < asc->acc_n; i++)
        ipc_send(asc->acc[i].pid, IP_MSG_ESITO, &e, sizeof(e));
    asc->acc_n = 0;
}

/* The ones in the queue whose time is over get -ETIMEDOUT. */
static void acc_scadenze(Conn *asc, unsigned int ora)
{
    unsigned int i, j = 0;
    IpEsito      e;

    e.codice = -ETIMEDOUT;
    for (i = 0; i < asc->acc_n; i++) {
        if (asc->acc[i].scade != 0 && (int)(ora - asc->acc[i].scade) >= 0)
            ipc_send(asc->acc[i].pid, IP_MSG_ESITO, &e, sizeof(e));
        else
            asc->acc[j++] = asc->acc[i];
    }
    asc->acc_n = j;
}

/* Accepted: from now on the connection is only its acceptor's. */
static void tcp_dai_a(Conn *c, unsigned int chi)
{
    c->accettata    = 1;
    c->proprietario = gruppo_di(chi);
    c->altri.n      = 0;
}

static unsigned int tcp_id(const Conn *c);

/* c can be accepted: the first accept() waiting on asc gets it. One that is
 * gone (ipc_send fails) leaves it to the next. 1 if it was given. */
static int acc_consegna(Conn *asc, Conn *c)
{
    while (asc->attesa_pid != 0 && asc->attesa_tipo == IP_MSG_TCP_ACCETTA) {
        IpEsito      e;
        unsigned int chi = asc->attesa_pid;

        asc->attesa_pid = 0;
        e.codice = (int)tcp_id(c);
        if (ipc_send(chi, IP_MSG_ESITO, &e, sizeof(e)) >= 0) {
            tcp_dai_a(c, chi);
            acc_avanza(asc);
            return 1;
        }
        acc_avanza(asc);
    }
    return 0;
}

/* The slot goes back to S_LIBERA with nothing left of the connection: out of
 * the hash, out of any set or poll, its large buffer freed. */
static void tcp_slot_azzera(Conn *c)
{
    unsigned int numero = c->numero;

    tcp_hash_togli(c);
    ins_stacca(c);
    if (c->rx != NULL && c->rx != c->rx_riserva) {
        free(c->rx);
        if (g_rx_grandi > 0) g_rx_grandi--;
    }
    if (c->tx != NULL) {
        free(c->tx);
        if (g_tx_grandi > 0) g_tx_grandi--;
    }
    acc_annulla(c, -ECONNABORTED);
    free(c->acc);
    free(c->mx);
    altri_libera(&c->altri);
    memset(c, 0, sizeof(*c));
    c->numero = numero;
}

/* A free slot: one already allocated, or a new one at the end. */
static Conn *tcp_slot_nuovo(void)
{
    unsigned int i;
    Conn        *c;

    for (i = 0; i < g_tcp_n; i++)
        if (g_tcp[i]->stato == S_LIBERA) return g_tcp[i];
    if (g_tcp_n >= g_tcp_max) return NULL;
    if (g_tcp_n == g_tcp_posti) {
        unsigned int posti = g_tcp_posti ? g_tcp_posti * 2u : 64u;
        Conn       **n;

        if (posti > g_tcp_max) posti = g_tcp_max;
        n = (Conn **)realloc(g_tcp, posti * sizeof(Conn *));
        if (n == NULL) return NULL;
        g_tcp = n;
        g_tcp_posti = posti;
    }
    c = (Conn *)malloc(sizeof(Conn));
    if (c == NULL) return NULL;
    memset(c, 0, sizeof(*c));
    c->numero = g_tcp_n + 1u;
    g_tcp[g_tcp_n++] = c;
    return c;
}
static unsigned int g_tcp_porta = 0;       /* RFC 6056 alg. 3: a counter (0.029) */

/* Vero se a precede b nello spazio circolare dei numeri di sequenza. */
static int seq_prima(unsigned int a, unsigned int b)
{
    return (int)(a - b) < 0;
}

/* =============================================================================
 * ! NUMBERS NOBODY CAN GUESS (0.029, debug/bug_IP001)
 *
 * Until 0.028 a server ISN was 1000 + (uptime_ms & 0xFFFF): whoever made one
 * connection knew the next SYN+ACK to a few ms, and could open a connection
 * in the name of another address (Mitnick) - MariaDB grants per host,
 * Apache's Allow/Deny. The client ISN and the ephemeral ports were in order.
 * Now RFC 6528 and RFC 6056 (alg. 3): a clock plus SipHash of the four-tuple
 * with a secret from getentropy, which at boot may not be there yet - then
 * it is asked again at every connection and the log says so once.
 * --------------------------------------------------------------------------- */
static unsigned long long g_isn_k0, g_isn_k1;
static int      g_isn_pronto = 0, g_isn_detto = 0;

#define ROTL64(x, b) (unsigned long long)(((x) << (b)) | ((x) >> (64 - (b))))
#define SIPROUND do { \
        v0 += v1; v1 = ROTL64(v1, 13); v1 ^= v0; v0 = ROTL64(v0, 32); \
        v2 += v3; v3 = ROTL64(v3, 16); v3 ^= v2; \
        v0 += v3; v3 = ROTL64(v3, 21); v3 ^= v0; \
        v2 += v1; v1 = ROTL64(v1, 17); v1 ^= v2; v2 = ROTL64(v2, 32); \
    } while (0)

/* SipHash-2-4 of 16 bytes: two addresses and two ports, plus a domain byte */
static unsigned int sip_quaterna(const unsigned char a[4], unsigned int pa,
                                 const unsigned char b[4], unsigned int pb,
                                 unsigned int dominio)
{
    unsigned long long v0 = 0x736f6d6570736575ull ^ g_isn_k0, v1 = 0x646f72616e646f6dull ^ g_isn_k1;
    unsigned long long v2 = 0x6c7967656e657261ull ^ g_isn_k0, v3 = 0x7465646279746573ull ^ g_isn_k1;
    unsigned long long m[2];
    int      i;

    m[0] = (unsigned long long)a[0] | (unsigned long long)a[1] << 8 | (unsigned long long)a[2] << 16 | (unsigned long long)a[3] << 24 |
           (unsigned long long)(pa & 0xFFFFu) << 32 | (unsigned long long)(pb & 0xFFFFu) << 48;
    m[1] = (unsigned long long)b[0] | (unsigned long long)b[1] << 8 | (unsigned long long)b[2] << 16 | (unsigned long long)b[3] << 24 |
           (unsigned long long)(dominio & 0xFFu) << 32;
    for (i = 0; i < 2; i++) { v3 ^= m[i]; SIPROUND; SIPROUND; v0 ^= m[i]; }
    v3 ^= 16ull << 56; SIPROUND; SIPROUND; v0 ^= 16ull << 56;
    v2 ^= 0xFF; SIPROUND; SIPROUND; SIPROUND; SIPROUND;
    v0 ^= v1 ^ v2 ^ v3;
    return (unsigned int)(v0 ^ (v0 >> 32));
}

static void isn_segreto(void)
{
    unsigned char k[16];
    int i;

    if (g_isn_pronto) return;
    if (getentropy(k, sizeof(k)) == 0) {
        g_isn_k0 = g_isn_k1 = 0;
        for (i = 0; i < 8; i++) {
            g_isn_k0 |= (unsigned long long)k[i] << (8 * i);
            g_isn_k1 |= (unsigned long long)k[8 + i] << (8 * i);
        }
        memset(k, 0, sizeof(k));
        g_isn_pronto = 1;
        if (g_isn_detto) printf("ip.drv: ora c'e' entropia, numeri di sequenza imprevedibili\n");
        return;
    }
    /* none yet: the clock, mixed, so at least they differ; said once */
    g_isn_k0 ^= (unsigned long long)uptime_ms() * 0x9E3779B97F4A7C15ull;
    g_isn_k1 += 0xD1B54A32D192ED03ull;
    if (!g_isn_detto) {
        printf("ip.drv: ! niente entropia ancora: numeri di sequenza TCP deboli finche' non arriva\n");
        g_isn_detto = 1;
    }
}

/* RFC 6528: a 4-microsecond clock plus F(four-tuple, secret) */
static unsigned int isn_nuovo(const unsigned char loc[4], unsigned int pl,
                              const unsigned char rem[4], unsigned int pr)
{
    isn_segreto();
    return uptime_ms() * 250u + sip_quaterna(loc, pl, rem, pr, 1);
}

/* ! THE ANSWER TO A SEGMENT THAT DOES NOT FIT (RFC 5961 7): at most 10 a
 * second for the whole server, or an attacker makes us flood for him */
static void tcp_manda(Conn *c, unsigned int flag, const unsigned char *dati, unsigned int n);
static void tcp_challenge_ack(Conn *c)
{
    static unsigned int da_ms, quanti;
    unsigned int ora = uptime_ms();

    if (ora - da_ms >= 1000u) { da_ms = ora; quanti = 0; }
    if (++quanti > 10u) return;
    g_st.tcp_challenge++;
    tcp_manda(c, TCP_ACK, NULL, 0);
}

/* The receive window: what we announced, or what is free now if more. */
static unsigned int tcp_fin_ricevo(Conn *c)
{
    unsigned int w = c->fin_nostra, libero = rx_cap(c) - c->rx_len;

    if (libero > w) w = libero;
    return w > 65535u ? 65535u : w;
}

/* RFC 793 3.9 "first check sequence number": does the segment touch the
 * receive window? A zero window takes only seq == rcv_nxt (its ACK). */
static int tcp_seq_buono(Conn *c, unsigned int seq, unsigned int n)
{
    unsigned int w = tcp_fin_ricevo(c);

    if (seq == c->rcv_nxt) return 1;
    if (w == 0) return 0;
    if (seq - c->rcv_nxt < w) return 1;
    return n > 0 && seq + n - 1u - c->rcv_nxt < w;
}

/* =============================================================================
 * ! UNA CONNESSIONE DI UN PROCESSO MORTO SI RIPRENDE, e non e' un di piu': e'
 * l'unico posto in cui si PUO' fare.
 *
 * Un programma che chiude bene chiude anche le sue connessioni. Ma un
 * programma ucciso, o caduto, o chiuso dalla crocetta della finestra non
 * chiude niente — e il suo slot restava occupato per sempre. Con otto slot in
 * tutto bastava aprire e chiudere il browser qualche volta per non poter piu'
 * aprire NIENTE: `-ENFILE`, che e' il limite di SISTEMA, su una macchina dove
 * di connessioni non ce n'era piu' nessuna viva.
 *
 * ! E IL PROGRAMMA NON PUO' RIPARARE DA SE': se e' morto non gira piu' nessun
 * suo codice. Il posto giusto e' qui, in chi tiene la tabella.
 *
 * Si guarda solo quando serve — la tabella e' piena — perche' scorrere
 * l'elenco dei processi costa, e nel caso normale non serve mai.
 * ========================================================================== */
static int pid_vivo(unsigned int pid)
{
    ProcInfo     v[PROCINFO_MAX_BATCH];
    unsigned int da = 0;
    int          n, i;

    if (pid == 0) return 0;
    /* a socket on its way inside a message (0.032): alive while the kernel
     * still has its ticket */
    if (pid & IP_BIGLIETTO) return biglietto_stato(pid & ~IP_BIGLIETTO) >= 0;

    while ((n = procinfo(v, PROCINFO_MAX_BATCH, da)) > 0) {
        for (i = 0; i < n; i++)
            if (v[i].pid == pid) {
                /* ! UNO ZOMBIE NON E' VIVO: ha finito e aspetta solo che il
                 * padre ne raccolga l'esito. Contarlo fra i vivi vorrebbe
                 * dire non riprendersi mai lo slot di chi e' finito male. */
                return v[i].state != 4;
            }
        da += (unsigned int)n;
    }
    return 0;
}

/* =============================================================================
 * A SLOT ITS OWNER HAS CLOSED IS TAKEN BACK WHEN THE TABLE IS FULL
 * (10 October 2026)
 *
 * After the client closes, a connection stays in the table until the other
 * side finishes too, for up to TCP_FIN2_MS (30 s). That is polite and it is
 * right - unless every slot is in that state. `netupdate` fetching a whole
 * system opens one connection per file: with a peer that is slow to send its
 * FIN the 24 slots filled in a few seconds, and the next 140 files failed
 * with -ENFILE ("non riesco a connettermi (-23)") while not one connection
 * was really in use. Seen installing the 64-bit system from a local
 * repository in QEMU.
 *
 * Nobody will ever read from those connections again: the owner said so by
 * closing. So when a new connection finds the table full, the one that has
 * been waiting longest is dropped. Only then - with free slots the wait goes
 * on as before. Returns 1 if it freed a slot.
 * ========================================================================== */
static int tcp_reclaim_closed(void)
{
    int i, oldest = -1;

    for (i = 0; i < (int)g_tcp_n; i++) {
        Conn *c = g_tcp[i];

        if (c->stato == S_LIBERA || !c->chiusa_cliente) continue;
        if (oldest < 0 || (int)(c->fin2_scade - g_tcp[oldest]->fin2_scade) < 0)
            oldest = i;
    }
    if (oldest < 0) return 0;

    tcp_slot_azzera(g_tcp[oldest]);
    return 1;
}

/* Libera gli slot dei processi che non ci sono piu'. Rende quanti ne ha
 * ripresi. */
static int tcp_riprendi_orfane(void)
{
    int          i, presi = 0;
    unsigned int vivo = 0;      /* the last owner found alive: a server owns
                                   most of the table, and pid_vivo costs */
    unsigned int chi;

    for (i = 0; i < (int)g_tcp_n; i++) {
        Conn *c = g_tcp[i];

        if (c->stato == S_LIBERA) continue;
        if (c->proprietario == vivo) continue;
        if ((chi = conn_viva(c)) != 0) { vivo = chi; continue; }

        /* ! NON SI MANDA UN FIN, e va detto perche' sembra scortese: il FIN
         * vorrebbe aspettare l'ACK, cioe' tenere lo slot ancora un po' —
         * proprio quel che qui manca. L'altra parte se ne accorgera' da sola
         * col suo timeout, ed e' cio' che succede a ogni cavo staccato. */
        /* Since 0.020 tcp_fin_orfane has normally said goodbye already, and a
         * segment for the freed slot gets an RST (tcp_rst_ignoto): this is
         * the path for a table in need of room. */
        tcp_slot_azzera(c);
        presi++;
    }
    return presi;
}

/* =============================================================================
 * ! LE CONNESSIONI SONO DEL PROGRAMMA, NON DEL FILO (0.005, 29 settembre 2026).
 *
 * Un messaggio porta il pid di chi l'ha mandato, e per un programma con piu'
 * fili quel pid e' del FILO. Con i socket BSD un filo apre e un altro legge —
 * e' il modo normale di lavorare di un navigatore — e il controllo sul pid lo
 * rifiutava. Il proprietario e' quindi il GRUPPO (SYS_PROC_GRUPPO: il pid del
 * capogruppo), e le risposte continuano ad andare al pid del filo che ha
 * chiesto, perche' la cassetta IPC e' sua.
 *
 * ! pid_vivo(proprietario) CONTINUA A VALERE: il capogruppo vive finche' vive
 * il programma (quando esce porta via tutti i fili).
 * ============================================================================= */
static unsigned int gruppo_di(unsigned int pid)
{
    int g = proc_gruppo((int)pid);

    return g > 0 ? (unsigned int)g : pid;
}

static Conn *tcp_da_id(unsigned int id, unsigned int cliente)
{
    Conn *c;

    if (id == 0 || id > g_tcp_n) return NULL;
    c = g_tcp[id - 1];
    if (c->stato == S_LIBERA) return NULL;
    /* ! Solo chi l'ha aperta puo' usarla: un identificativo e' un numero
     * piccolo e indovinabile, e senza questo controllo un processo
     * qualunque potrebbe leggere i dati di un altro. */
    if (!padrone_di(c->proprietario, &c->altri, gruppo_di(cliente))) return NULL;
    return c;
}

static unsigned int tcp_id(const Conn *c)
{
    return c->numero;
}

/* Traduce lo stato interno in quello che il client puo' capire. */
static unsigned int tcp_stato_pubblico(const Conn *c)
{
    switch (c->stato) {
    case S_SYN_INVIA:
    case S_SYN_RICEV:  return IP_TCP_IN_APERTURA;
    case S_ASCOLTA:    return IP_TCP_IN_APERTURA;   /* aspetta qualcuno */
    case S_APERTA:     return IP_TCP_APERTA;
    case S_FIN_MIO:
    case S_FIN_SUO:
    case S_ULTIMO_ACK: return IP_TCP_IN_CHIUSURA;
    case S_MORTA:      return (c->rx_len > 0) ? IP_TCP_IN_CHIUSURA : IP_TCP_CHIUSA;
    default:           return IP_TCP_CHIUSA;
    }
}

/* =============================================================================
 * Composizione e invio di un segmento
 * ============================================================================= */
static void tcp_manda(Conn *c, unsigned int flag,
                      const unsigned char *dati, unsigned int n)
{
    unsigned char seg[20 + TCP_MSS];
    unsigned char f[NET_FRAME_MAX];
    unsigned int  len, tot;

    if (n > TCP_MSS) n = TCP_MSS;

    metti16(seg,     c->porta_loc);
    metti16(seg + 2, c->porta_rem);
    metti32(seg + 4, c->snd_nxt);
    metti32(seg + 8, (flag & TCP_ACK) ? c->rcv_nxt : 0u);
    seg[12] = 5 << 4;                       /* 20 byte di intestazione */
    seg[13] = (unsigned char)flag;
    /* La finestra che annunciamo e' lo spazio libero nel buffer di
     * ricezione: dichiararne di piu' vorrebbe dire invitare l'altro a
     * mandare dati che poi butteremmo. */
    c->fin_nostra = rx_cap(c) - c->rx_len;
    metti16(seg + 14, c->fin_nostra);
    /* Finestra zero: da qui il mittente smette, e riparte solo col proprio
     * timer. E' il costo vero di un buffer piccolo, ed e' quello che finora
     * nessuno aveva contato. */
    if (c->fin_nostra == 0) g_st.tcp_fin_zero++;
    metti16(seg + 16, 0);                   /* somma: dopo */
    metti16(seg + 18, 0);                   /* puntatore urgente */

    if (n) memcpy(seg + 20, dati, n);
    tot = 20u + n;

    metti16(seg + 16, pseudo_somma(sorgente_per(c->ip), c->ip, IP_PROTO_TCP, seg, tot));

    len = componi_ip(f, c->mac, c->ip, IP_PROTO_TCP, seg, tot);
    if (len == 0) return;

    manda_frame(f, len);
    g_st.ip_inviati++;
}

/* ! AN RST NEEDS NO CONNECTION (0.020, 1 November 2026). Answers a segment for
 * a connection we do not have, with the addresses of the frame that arrived,
 * as RFC 793 asks: the sequence number is the ACK it carried, or, if it carried
 * none, zero with an ACK of what it occupied. Until 0.019 such a segment was
 * dropped in silence: after a restart the peer kept a connection that existed
 * only on its side, retransmitted for minutes and never heard the end. Never
 * in answer to an RST (two machines would go on for ever), never to anything
 * sent to a broadcast. */
static void tcp_rst_ignoto(const unsigned char *f, unsigned int porta_loc,
                           unsigned int porta_rem, unsigned int flag,
                           unsigned int seq, unsigned int ack, unsigned int n)
{
    const unsigned char *ip = f + 14;
    unsigned char seg[20];
    unsigned char r[NET_FRAME_MAX];
    unsigned int  len;

    if ((flag & TCP_RST) || e_broadcast(ip + 16)) return;

    if (flag & TCP_ACK) {
        metti32(seg + 4, ack);
        metti32(seg + 8, 0);
        seg[13] = TCP_RST;
    } else {
        metti32(seg + 4, 0);
        metti32(seg + 8, seq + n + ((flag & TCP_SYN) ? 1u : 0u) +
                         ((flag & TCP_FIN) ? 1u : 0u));
        seg[13] = TCP_RST | TCP_ACK;
    }
    metti16(seg,     porta_loc);
    metti16(seg + 2, porta_rem);
    seg[12] = 5 << 4;
    metti16(seg + 14, 0);
    metti16(seg + 16, 0);
    metti16(seg + 18, 0);
    metti16(seg + 16, pseudo_somma(sorgente_per(ip + 12), ip + 12, IP_PROTO_TCP,
                                   seg, 20));

    len = componi_ip(r, f + 6, ip + 12, IP_PROTO_TCP, seg, 20);
    if (len == 0) return;
    manda_frame(r, len);
    g_st.ip_inviati++;
}

/* Manda quello che c'e' in coda e non e' ancora partito. */
/* ! OUR FIN GOES AFTER THE QUEUE (0.018, 28 October 2026). In S_FIN_MIO and
 * S_ULTIMO_ACK the FIN is wanted at fin_seq, the byte after the last queued
 * one: the data that had not left yet go first, then the FIN. Until 0.017
 * the FIN left at once with that number while the data stayed behind (a
 * close() with a full window lost them), and a retransmission resent the
 * FIN alone, never the data before it. */
static void tcp_spingi(Conn *c)
{
    unsigned int inviati = c->snd_nxt - c->snd_una;
    unsigned int restanti;
    int          chiude = (c->stato == S_FIN_MIO || c->stato == S_ULTIMO_ACK);

    if (c->stato != S_APERTA && c->stato != S_FIN_SUO && !chiude) return;
    if (c->fin_fuori) return;
    if (c->tx_len <= inviati) {
        if (chiude && c->snd_nxt == c->fin_seq) goto fin;
        return;
    }

    restanti = c->tx_len - inviati;

    /* ! NON SI SUPERA LA FINESTRA DELL'ALTRO. Mandare oltre significa
     * mandare dati che il destinatario dichiara di non poter accettare:
     * li butta, noi li ritrasmettiamo, e la connessione si trascina.
     * ! NOR THE CONGESTION WINDOW (0.024): what the network between can
     * take, learnt from the ACKs - see TCP_TX_MAX. */
    tcp_cwnd_parti(c);
    {
        unsigned int lim = c->finestra < c->cwnd ? c->finestra : c->cwnd;

        if (restanti > lim - inviati) {
            if (lim <= inviati) return;
            restanti = lim - inviati;
        }
    }

    while (restanti > 0) {
        unsigned int q = (restanti > TCP_MSS) ? TCP_MSS : restanti;

        /* ! A SHORT SEGMENT WAITS WHEN THE REST OF ITS WRITE IS ON ITS WAY
         * (0.024). A write() reaches us 1520 bytes per IPC message: sent as
         * it came, every message was a full segment and a 120-byte one, two
         * frames for one (tools/prova-invio, the trace). The libc says in
         * d.len how much of the write is left; while more is coming, the
         * tail waits for it. Not Nagle: a write that ends goes at once. */
        if (q < TCP_MSS && c->in_arrivo && !chiude) break;
        tcp_manda(c, TCP_ACK | TCP_PSH, tx_dati(c) + inviati, q);
        c->snd_nxt += q;
        inviati    += q;
        restanti   -= q;
    }
    if (seq_prima(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
    if (!(chiude && c->snd_nxt == c->fin_seq)) goto orologio;

fin:
    tcp_manda(c, TCP_ACK | TCP_FIN, NULL, 0);
    c->snd_nxt   = c->fin_seq + 1u;
    c->fin_fuori = 1;
    if (seq_prima(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;

orologio:
    if (c->rto_scade == 0) {
        c->rto_ms    = TCP_RTO_MS;
        c->rto_scade = uptime_ms() + c->rto_ms;
        c->tentativi = 0;
    }
}

/* Toglie dalla coda i byte che l'altro ha confermato. */
static void tcp_conferma(Conn *c, unsigned int ack)
{
    unsigned int quanti;

    if (!seq_prima(c->snd_una, ack)) return;    /* niente di nuovo */

    quanti = ack - c->snd_una;
    if (quanti > c->tx_len) quanti = c->tx_len;

    /* 0.024: the offset moves, the bytes stay where they are */
    c->tx_off += quanti;
    c->tx_len -= quanti;
    if (c->tx_len == 0) c->tx_off = 0;

    /* ! THE CONGESTION WINDOW GROWS WITH WHAT IS CONFIRMED (RFC 5681): by
     * up to one segment per ACK in slow start, by one segment per round trip
     * after ssthresh. Out of fast recovery it goes back to ssthresh. */
    tcp_cwnd_parti(c);
    c->ack_doppi = 0;
    if (c->recupero) {
        if (!seq_prima(ack, c->recupero_fino)) {
            c->recupero = 0;
            c->cwnd     = c->ssthresh;
        } else {
            /* NewReno partial ACK (RFC 6582): the next hole goes at once */
            c->snd_una = ack;
            if (c->tx_len > 0) {
                unsigned int salva = c->snd_nxt;

                c->snd_nxt = c->snd_una;
                tcp_manda(c, TCP_ACK | TCP_PSH, tx_dati(c),
                          c->tx_len < TCP_MSS ? c->tx_len : TCP_MSS);
                c->snd_nxt = salva;
                g_st.tcp_rit_veloci++;
            }
        }
    } else if (c->cwnd < c->ssthresh) {
        c->cwnd += quanti < TCP_MSS ? quanti : TCP_MSS;
    } else {
        unsigned int piu = TCP_MSS * TCP_MSS / c->cwnd;

        c->cwnd += piu > 0 ? piu : 1u;
    }
    /* never more than the queue can hold: cwnd past it means nothing */
    if (c->cwnd > TCP_TX_MAX + TCP_MSS) c->cwnd = TCP_TX_MAX + TCP_MSS;
    c->snd_una = ack;
    /* ! AN ACK PAST snd_nxt IS RIGHT AFTER A GO-BACK-N (0.024). The timer
     * sent everything again from snd_una, but the receiver had kept the
     * segments after the hole: the first one sent again fills it, and the
     * ACK jumps over what we were about to repeat. Up to 0.023 snd_nxt
     * stayed behind snd_una, tcp_spingi saw a huge "in flight" and sent
     * nothing until the next timer - with 4 KB in flight it was seldom
     * seen, with 63 KB every loss cost a timeout. */
    if (seq_prima(c->snd_nxt, c->snd_una)) c->snd_nxt = c->snd_una;

    /* Tutto confermato: niente piu' da ritrasmettere. */
    if (c->snd_una == c->snd_nxt) {
        c->rto_scade = 0;
        c->tentativi = 0;
    } else {
        c->rto_ms    = TCP_RTO_MS;
        c->rto_scade = uptime_ms() + c->rto_ms;
        c->tentativi = 0;
    }
}

static void tcp_chiudi_dura(Conn *c, int codice)
{
    if (c->attesa_pid != 0) {
        IpEsito e;

        e.codice = codice;
        ipc_send(c->attesa_pid, IP_MSG_ESITO, &e, sizeof(e));
        c->attesa_pid = 0;
    }
    c->stato     = S_MORTA;
    c->rto_scade = 0;
    tcp_evento(c);
}

/* Consegna al client che sta aspettando, se c'e' qualcosa da consegnare. */
static void tcp_consegna(Conn *c)
{
    static unsigned char msg[sizeof(IpTcpDati) + TCP_BUF];
    IpTcpDati            d;
    unsigned int         n;

    if (c->attesa_pid == 0 || c->attesa_tipo != IP_MSG_TCP_RICEVI) return;

    /* ! ANCHE A ZERO BYTE SI RISPONDE, se la connessione e' finita.
     * Altrimenti un client fermo su IP_MSG_TCP_RICEVI aspetterebbe dati
     * che non arriveranno mai da una connessione gia' chiusa — e la fine
     * dei dati e' proprio l'informazione che gli serve. */
    if (c->rx_len == 0 && c->stato != S_MORTA && c->stato != S_FIN_SUO &&
        c->stato != S_ULTIMO_ACK) return;

    /* ! IN UN MESSAGGIO IPC NON CI STA PIU' DI IPC_MSG_MAX_DATA, e per mesi
     * qui si e' consegnato fino a TCP_BUF — quattro volte tanto. Il difetto non
     * si vedeva perche' nessuno aveva mai ricevuto tanti byte in una volta:
     * telnet manda righe, ftp manda comandi, il rimbalzo di tcpserv manda
     * quello che gli arriva. L'ha tirato fuori il primo KEXINIT di OpenSSH, che
     * di byte ne ha 1570.
     *
     * ! E IL SINTOMO ERA PERFIDO: `len` diceva la verita' — 1559 byte — ma nel
     * messaggio ce n'erano meno, e chi leggeva copiava la CODA DAL PROPRIO
     * BUFFER, cioe' spazzatura. L'inizio dei dati era giusto, la lunghezza era
     * giusta, e sbagliava solo il fondo: da fuori sembrava che il client
     * mandasse dati diversi da quelli sul cavo. Su SSH questo voleva dire una
     * firma dello scambio che non tornava, e il sospetto cadeva sulla
     * crittografia.
     *
     * ! QUELLO CHE AVANZA RESTA NEL BUFFER, non si butta: chi legge riprenota e
     * lo prende al giro dopo. Buttarlo sarebbe stato piu' semplice e avrebbe
     * significato perdere silenziosamente meta' di ogni messaggio lungo. */
    n = c->rx_len;
    if (n > IP_TCP_DATI_MAX) n = IP_TCP_DATI_MAX;

    d.id  = tcp_id(c);
    d.len = n;
    memcpy(msg, &d, sizeof(d));
    if (n) memcpy(msg + sizeof(d), c->rx + c->rx_off, n);

    ipc_send(c->attesa_pid, IP_MSG_TCP_DATI, msg, sizeof(d) + n);
    c->attesa_pid = 0;
    g_st.tcp_byte_letti += n;

    /* ! CIO' CHE NON E' ENTRATO NON SI SPOSTA: si sposta l'INDICE. A rimettere
     * i byte in testa ci pensa chi accoda, e solo quando in coda non ci sta
     * piu' un segmento — una memmove ogni tanto invece di una ricopiatura a
     * ogni lettura. */
    c->rx_off += n;
    c->rx_len -= n;
    /* (con dei tratti fuori ordine in attesa l'indice non si azzera: stanno
     * a una distanza che si conta da qui) */
    if (c->rx_len == 0 && c->fs_n == 0) c->rx_off = 0;

    /* =====================================================================
     * ! CHI SI LIBERA DEVE DIRLO, O L'ALTRO NON RIPARTE.
     *
     * La finestra che annunciamo e' lo spazio libero in questo buffer, e la
     * si annuncia solo DENTRO un ACK — cioe' solo quando arriva un segmento.
     * Finche' chi legge tiene una prenotazione, il buffer si svuota a ogni
     * pacchetto e la finestra resta larga: il caso non si presenta. Ma chi
     * legge CHIEDENDO QUANTI BYTE CI SONO — e lo fa da quando la finestra deve
     * restare viva mentre si scarica — legge a scatti, e fra uno scatto e
     * l'altro un mittente veloce riempie quattro kilobyte in un istante.
     *
     * A quel punto abbiamo annunciato una finestra piccola o nulla, l'altro
     * ha SMESSO di mandare, e quando noi svuotiamo non arriva piu' NESSUN
     * segmento a darci l'occasione di dire che c'e' posto. Si riparte solo
     * quando l'altro prova per conto suo, e la ritrasmissione raddoppia
     * l'attesa ogni volta: uno, due, quattro secondi.
     *
     * ! IL SINTOMO ERA UNA PAGINA https CHE NON FINIVA DI ARRIVARE, e per un
     * giorno intero e' sembrato un difetto della cassetta postale: chi legge
     * chiedeva «quanti byte ci sono?» e la risposta era zero per sempre —
     * mentre il server, dall'altra parte, aspettava noi.
     *
     * Un ACK vuoto e' due decine di byte e porta la finestra nuova.
     * ================================================================== */
    if ((c->stato == S_APERTA || c->stato == S_FIN_MIO) &&
        c->fin_nostra < rx_cap(c) / 2 && rx_cap(c) - c->rx_len >= rx_cap(c) / 2) {
        g_st.tcp_riaperture++;
        tcp_manda(c, TCP_ACK, NULL, 0);
    }
}

/* =============================================================================
 * Arrivo di un segmento
 * ============================================================================= */
static void tratta_tcp(const unsigned char *f, unsigned int ihl, unsigned int tot)
{
    const unsigned char *ip  = f + 14;
    const unsigned char *seg = f + 14 + ihl;
    unsigned int len_seg = tot - ihl;
    unsigned int porta_loc, porta_rem, off, flag, n, i;
    unsigned int seq, ack, finestra, fin_prima;
    Conn        *c = NULL;

    if (len_seg < 20) { g_st.scartati++; return; }

    if (pseudo_somma(ip + 12, ip + 16, IP_PROTO_TCP, seg, len_seg) != 0) {
        g_st.checksum_errati++;
        return;
    }

    porta_rem = prendi16(seg);
    porta_loc = prendi16(seg + 2);
    seq       = prendi32(seg + 4);
    ack       = prendi32(seg + 8);
    off       = (unsigned int)(seg[12] >> 4) * 4u;
    flag      = seg[13];
    finestra  = prendi16(seg + 14);

    /* ! L'INTESTAZIONE PUO' ESSERE PIU' LUNGA DI 20 BYTE: le opzioni
     * (MSS, timestamp, SACK permitted) stanno li'. Non ne leggiamo
     * nessuna, ma bisogna SALTARLE, o i primi byte di dati sarebbero le
     * opzioni interpretate come contenuto. */
    if (off < 20u || off > len_seg) { g_st.scartati++; return; }
    n = len_seg - off;

    c = tcp_cerca(ip + 12, porta_loc, porta_rem);

    /* --- nessuna connessione combacia: e' qualcuno che bussa? --- */
    if (c == NULL && (flag & TCP_SYN) && !(flag & TCP_ACK)) {
        Conn *asc = NULL, *nuova = NULL;

        for (i = 0; i < g_tcp_n; i++)
            if (g_tcp[i]->stato == S_ASCOLTA && g_tcp[i]->porta_loc == porta_loc) {
                asc = g_tcp[i];
                break;
            }

        /* ! A LISTENER WHOSE PROGRAM IS DEAD ANSWERS NOBODY (25 October
         * 2026). telnetd killed on the CQ60 left its port 23 here: every SYN
         * got a connection that no one would ever accept, the client saw the
         * port open and not one byte, and the new telnetd could not listen.
         * A SYN is rare enough to ask who is alive. */
        if (asc != NULL && !padroni_vivi(&asc->proprietario, &asc->altri)) {
            tcp_riprendi_orfane();
            asc = NULL;
        }

        /* ! NOBODY LISTENS: AN RST, "connection refused" (0.022, 5 November
         * 2026). Until 0.021 the SYN was dropped in silence and the client
         * retried until its own timeout: on the CQ60 `scarica` to a closed
         * port of 127.0.0.1 waited and said -110 (ETIMEDOUT), and Apache's
         * `ab` with no httpd stayed blocked. RFC 793: a SYN for a port in the
         * CLOSED state gets RST|ACK, as on every other system. */
        if (asc == NULL) {
            g_st.scartati++;
            tcp_rst_ignoto(f, porta_loc, porta_rem, flag, seq, ack, n);
            return;
        }

        nuova = tcp_slot_nuovo();

        /* Full: first the slots of dead programs and those their owner has
         * already closed, as tcp_apri does (0.015, 26 October 2026). Without
         * this a table filled by connections closed on our side and still
         * waiting for the peer's FIN let no SYN in for up to TCP_FIN2_MS
         * each: in the MariaDB stress test, after the clients that timed out
         * had reconnected a few times, no new client got in at all. */
        if (nuova == NULL && (tcp_riprendi_orfane() > 0 || tcp_reclaim_closed() > 0))
            nuova = tcp_slot_nuovo();

        /* ! SENZA POSTO SI LASCIA CADERE IL SYN, e non si risponde niente: chi
         * bussa lo ritrasmette da se' — e' TCP che lo fa — e se nel frattempo
         * si e' liberato uno slot entra al secondo tentativo. Rispondere RST
         * vorrebbe dire dirgli «non c'e' nessuno», che e' falso. */
        if (nuova == NULL) { g_st.scartati++; return; }

        tcp_slot_azzera(nuova);
        memcpy(nuova->ip, ip + 12, 4);
        memcpy(nuova->mac, f + 6, 6);   /* il MAC del mittente, gia' in mano */
        nuova->porta_loc    = porta_loc;
        nuova->porta_rem    = porta_rem;
        nuova->proprietario = asc->proprietario;
        nuova->ascoltatore  = tcp_id(asc);
        nuova->rcv_nxt      = seq + 1u;
        nuova->fs_n         = 0;
        nuova->fin_c = 0;
        nuova->snd_una      = isn_nuovo(ip + 16, porta_loc, ip + 12, porta_rem);   /* 0.029 */
        nuova->snd_nxt      = nuova->snd_una;
        nuova->finestra     = finestra;
        nuova->stato        = S_SYN_RICEV;
        tcp_hash_metti(nuova);

        /* ! IL MAC SI PRENDE DAL FRAME ARRIVATO, E NON SI FA UN ARP. Chi ci ha
         * appena parlato ha per forza un MAC valido — e' il mittente del
         * pacchetto che stiamo leggendo. Chiedere un ARP qui vorrebbe dire
         * un'attesa dentro la stretta di mano, che e' proprio cio' che
         * tcp_apri evita rifiutando con -EAGAIN. */
        tcp_manda(nuova, TCP_SYN | TCP_ACK, NULL, 0);
        nuova->snd_nxt = nuova->snd_una + 1u;   /* il SYN conta uno */
        return;
    }

    /* A segment for a connection that does not exist: see tcp_rst_ignoto. */
    if (c == NULL) {
        g_st.scartati++;
        tcp_rst_ignoto(f, porta_loc, porta_rem, flag, seq, ack, n);
        return;
    }

    /* an RST to our SYN: nobody listens there, connect() says ECONNREFUSED.
     * ! (0.029, RFC 5961 3.2) ONLY AN RST THAT KNOWS THE NUMBERS: until 0.028
     * the four-tuple was enough, and one RST per ephemeral port closed every
     * telnet, ssh and MariaDB session from outside the path. To our SYN it
     * must ack our SYN; afterwards its seq must be exactly rcv_nxt; inside
     * the window but not exact gets a challenge ACK, so an honest peer sends
     * it again with the right number; outside, nothing. */
    if (flag & TCP_RST) {
        if (c->stato == S_SYN_INVIA) {
            if ((flag & TCP_ACK) && ack == c->snd_nxt) tcp_chiudi_dura(c, -ECONNREFUSED);
            else g_st.tcp_rst_ignorati++;
            return;
        }
        if (seq == c->rcv_nxt) {
            tcp_chiudi_dura(c, -ECONNRESET);
            return;
        }
        g_st.tcp_rst_ignorati++;
        if (c->stato != S_SYN_RICEV && tcp_seq_buono(c, seq, 0)) tcp_challenge_ack(c);
        return;
    }

    fin_prima   = c->finestra;
    c->finestra = finestra;

    /* --- apertura passiva: aspettavamo l'ACK del nostro SYN+ACK --- */
    if (c->stato == S_SYN_RICEV) {
        /* ! UN SYN RIPETUTO VUOL DIRE CHE IL NOSTRO SYN+ACK E' ANDATO PERSO, e
         * va rimandato: e' l'unica ritrasmissione che questo lato fa, e senza
         * di lei una connessione persa in apertura non si riprende piu' — il
         * cliente ritrasmette, noi restiamo zitti, e lui rinuncia. */
        if ((flag & TCP_SYN) && !(flag & TCP_ACK)) {
            unsigned int salva = c->snd_nxt;

            c->snd_nxt = c->snd_una;
            tcp_manda(c, TCP_SYN | TCP_ACK, NULL, 0);
            c->snd_nxt = salva;
            return;
        }

        if (!(flag & TCP_ACK)) return;
        if (ack != c->snd_nxt) return;

        c->snd_una = ack;
        c->stato   = S_APERTA;
        c->rto_scade = 0;

        /* ! CHI ASPETTAVA IN ACCETTA VA SVEGLIATO SUBITO. L'attesa e' registrata
         * sull'ASCOLTATORE, non su questa connessione: quando il cliente ha
         * chiesto accetta, questa non esisteva ancora. */
        /* (0.021) the first of those waiting, and the connection is its
         * own: see acc_consegna */
        {
            Conn *asc = tcp_suo_ascoltatore(c);

            if (asc != NULL) acc_consegna(asc, c);
        }

        /* Se il segmento portava gia' dei dati (succede: un cliente che
         * scrive subito), non si buttano. */
        if (n > 0 && seq == c->rcv_nxt) {
            unsigned int cap = rx_cap(c);
            unsigned int q = (n < cap - c->rx_len) ? n : cap - c->rx_len;

            /* Lo spazio libero c'e' (q e' gia' capato al totale), ma puo'
             * essere in testa invece che in coda: allora si compatta UNA
             * volta, con memmove, invece di ricopiare a ogni lettura. */
            if (c->rx_off > 0 && c->rx_off + c->rx_len + q > cap) rx_compatta(c);
            memcpy(c->rx + c->rx_off + c->rx_len, seg + off, q);
            c->rx_len  += q;
            c->rcv_nxt += q;
            tcp_manda(c, TCP_ACK, NULL, 0);
            tcp_consegna(c);
        }
        /* a poll or an epoll on the listener: one more to accept */
        {
            Conn *asc = tcp_num(c->ascoltatore);

            if (asc != NULL && asc->stato == S_ASCOLTA) tcp_evento(asc);
        }
        tcp_evento(c);
        return;
    }

    /* --- apertura: aspettavamo SYN+ACK --- */
    if (c->stato == S_SYN_INVIA) {
        if (!(flag & TCP_SYN) || !(flag & TCP_ACK)) return;
        if (ack != c->snd_nxt) return;      /* non conferma il nostro SYN */

        c->rcv_nxt = seq + 1u;
        c->fs_n    = 0;
        c->fin_c = 0;
        c->snd_una = ack;
        c->stato   = S_APERTA;
        c->rto_scade = 0;

        tcp_manda(c, TCP_ACK, NULL, 0);     /* terzo passo della stretta */

        if (c->attesa_pid != 0 && c->attesa_tipo == IP_MSG_TCP_APRI) {
            IpEsito e;

            e.codice = (int)tcp_id(c);
            ipc_send(c->attesa_pid, IP_MSG_ESITO, &e, sizeof(e));
            c->attesa_pid = 0;
        }
        tcp_evento(c);
        return;
    }

    /* ! (0.029, RFC 5961 4) A SYN ON AN OPEN CONNECTION opens and closes
     * nothing: a challenge ACK. A peer that really restarted answers it with
     * an RST of the right number, which closes this one. */
    if (flag & TCP_SYN) {
        c->finestra = fin_prima;
        g_st.tcp_fuori_fin++;
        tcp_challenge_ack(c);
        return;
    }

    /* ! (0.029, RFC 793 3.9 and RFC 5961 5.2) THE SEGMENT MUST FIT. Its seq
     * in the receive window, its ack between SND.UNA - 64 KB and the highest
     * byte ever sent. Until 0.028 any seq was taken and an ack past snd_nxt
     * threw away queued data never sent - the program thought it delivered
     * - and moved snd_nxt: the connection stalled. Outside: an ACK, which
     * also stops a peer retransmitting a FIN we already have, and nothing
     * else; the window it carried does not count either. */
    if (!tcp_seq_buono(c, seq, n + ((flag & TCP_FIN) ? 1u : 0u))) {
        c->finestra = fin_prima;
        g_st.tcp_fuori_fin++;
        tcp_manda(c, TCP_ACK, NULL, 0);
        return;
    }
    if (flag & TCP_ACK) {
        unsigned int alto = c->snd_nxt;

        if (c->cwnd != 0 && seq_prima(alto, c->snd_max)) alto = c->snd_max;
        if (seq_prima(alto, ack) || seq_prima(ack, c->snd_una - 65535u)) {
            c->finestra = fin_prima;
            g_st.tcp_fuori_fin++;
            tcp_challenge_ack(c);
            return;
        }
    }

    /* ! THE THIRD DUPLICATE ACK (RFC 5681, 0.024): the same ACK, no data, no
     * SYN or FIN, the same window, while something is in flight, means a
     * segment went missing and the ones after it arrive. The missing one
     * goes now, without waiting for the timer, and the window halves. */
    if ((flag & TCP_ACK) && ack == c->snd_una && n == 0 &&
        !(flag & (TCP_SYN | TCP_FIN)) && finestra == fin_prima &&
        c->snd_nxt != c->snd_una && c->tx_len > 0 &&
        (c->stato == S_APERTA || c->stato == S_FIN_SUO ||
         c->stato == S_FIN_MIO || c->stato == S_ULTIMO_ACK)) {
        tcp_cwnd_parti(c);
        /* ! ONLY PAST "recover" (RFC 6582, 4.1): after a timeout the
         * segments sent again arrive twice, every one gives a duplicate ACK,
         * and without this check each three of them would be taken for a
         * new loss - 895 retransmissions for 35 lost frames in the first
         * run of tools/prova-invio. */
        if (++c->ack_doppi == 3u && !c->recupero &&
            seq_prima(c->recupero_fino, ack)) {
            unsigned int salva = c->snd_nxt;

            c->ssthresh      = tcp_meta_volo(c);
            c->cwnd          = c->ssthresh + 3u * TCP_MSS;
            c->recupero      = 1;
            c->recupero_fino = c->snd_max;
            c->snd_nxt       = c->snd_una;
            tcp_manda(c, TCP_ACK | TCP_PSH, tx_dati(c),
                      c->tx_len < TCP_MSS ? c->tx_len : TCP_MSS);
            c->snd_nxt       = salva;
            c->rto_scade     = uptime_ms() + c->rto_ms;
            g_st.tcp_rit_veloci++;
        } else if (c->ack_doppi > 3u && c->recupero) {
            c->cwnd += TCP_MSS;          /* one more has left the network */
        }
    }
    if (flag & TCP_ACK) tcp_conferma(c, ack);

    /* --- dati --- */
    if (n > 0) {
        /* ! FUORI SEQUENZA SI TIENE DA PARTE E SI RICONFERMA (vedi
         * tcp_rx.inc). Il duplicato di ACK dice all'altro dove siamo rimasti
         * - tre di fila gli fanno rimandare subito il pezzo che manca - e
         * quando quello arriva, questi sono gia' qui.
         *
         * ! E SI CONTA ANCORA: il contatore dice quante volte la strada ha
         * consegnato in disordine, che e' il segno di una perdita. */
        switch (rx_dati(c, seq, seg + off, n)) {
        case RX_TENUTO:
            g_st.tcp_fuori_seq++;
            if (flag & TCP_FIN) { c->fin_att = seq + n; c->fin_c = 1; }
            break;
        case RX_PIENO:
            /* Non si conferma quello che non si puo' tenere, o l'altro lo
             * considererebbe consegnato: l'ACK riporta rcv_nxt di prima. */
            g_st.tcp_pieno++;
            break;
        default: break;
        }
        tcp_manda(c, TCP_ACK, NULL, 0);
    }

    /* --- FIN --- */
    if (((flag & TCP_FIN) && seq + n == c->rcv_nxt) ||
        (c->fin_c && c->fin_att == c->rcv_nxt)) {
        c->fin_c = 0;
        c->rcv_nxt++;
        tcp_manda(c, TCP_ACK, NULL, 0);

        if (c->stato == S_APERTA)      c->stato = S_FIN_SUO;
        else if (c->stato == S_FIN_MIO) {
            /* Chiusi entrambi i versi. Niente TIME_WAIT: aspettare due
             * minuti per un segmento in ritardo terrebbe occupata una
             * delle quattro connessioni per tutto quel tempo, e su questo
             * sistema quel prezzo e' piu' alto del rischio.
             *
             * ! MA SOLO SE IL NOSTRO FIN E' CONFERMATO (0.019, 28 ottobre
             * 2026). Il suo FIN puo' arrivare prima che l'altro abbia
             * confermato il nostro - o prima che il nostro sia partito,
             * con dati ancora in coda dietro la sua finestra: e' CLOSING.
             * Fino alla 0.018 si passava a MORTA e si smetteva di
             * ritrasmettere: la coda e il FIN andavano persi. Ora resta da
             * aspettare solo la conferma, come in S_ULTIMO_ACK. */
            if (!seq_prima(c->snd_una, c->fin_seq + 1u)) {
                c->stato = S_MORTA;
                c->rto_scade = 0;
            } else {
                c->stato = S_ULTIMO_ACK;
            }
        }
    }

    /* Il nostro FIN e' stato confermato? */
    if ((c->stato == S_FIN_MIO || c->stato == S_ULTIMO_ACK) &&
        !seq_prima(c->snd_una, c->fin_seq + 1u)) {
        c->stato = (c->stato == S_ULTIMO_ACK) ? S_MORTA : c->stato;
        c->rto_scade = 0;
        /* FIN_WAIT_2: si aspetta il suo FIN, ma non per sempre. */
        if (c->stato == S_FIN_MIO && c->fin2_scade == 0)
            c->fin2_scade = uptime_ms() + TCP_FIN2_MS;
    }

    tcp_spingi(c);
    tcp_consegna(c);
    tcp_evento(c);
}

/* =============================================================================
 * WAITING WITHOUT ASKING: poll and epoll in the stack (0.016, 26 October 2026)
 *
 * See IP_MSG_TCP_ASPETTA and IP_MSG_INS_* in ip_proto.h. Both live in g_ins:
 *   - an epoll set (INS_EPOLL) stays until IP_MSG_INS_CHIUDI; its
 *     connections point at it (Conn.ins) and, when ready, queue in its ready
 *     list (testa/coda through Membro.dopo, 0.023);
 *   - a poll (INS_POLL) is one IP_MSG_TCP_ASPETTA: it lists its connections,
 *     each of them points at it (Conn.att), and it ends with its answer.
 * tcp_evento(c) is called wherever a connection may have become ready (a
 * segment, a state change, an accept waiting): it is the only way in, so a
 * new place that changes a connection calls it too.
 *
 * ! ONE poll PER CONNECTION IS WOKEN DIRECTLY. Two threads polling the same
 * socket at once is rare; the second one is "orfana" and is looked at by
 * tcp_scadenze every round (10 ms), as all of them were before.
 * ============================================================================= */
#define INS_EPOLL  1
#define INS_POLL   2

typedef struct {
    unsigned int tipo;           /* 0 = free */
    unsigned int proprietario;   /* process group */
    Altri        altri;          /* epoll: the other owners (fork, 0.021) */
    unsigned int attesa_pid;     /* the thread waiting for the answer */
    unsigned int attesa_max;
    unsigned int attesa_scade;   /* uptime_ms, 0 = no timeout */
    unsigned int testa, coda;    /* epoll: ready list (Conn.numero) */
    unsigned int testa_j, coda_j;    /* ... and the membership (0.023) */
    unsigned int sveglia;        /* epoll: IP_MSG_INS_SVEGLIA with nobody waiting */
    unsigned int orfana;         /* poll: some connection points elsewhere */
    unsigned int rete;           /* poll: waits for IP_ASPETTA_RETE too */
    unsigned int n;              /* poll: its connections */
    IpTcpVoce    voce[IP_ASPETTA_MAX];
} Insieme;

/* ! THEY GROW TOO (0.017): until 0.016 a static table of 256 (140 KB in
 * every ip.drv); now pointers, one Insieme allocated the first time the
 * table gets that far, up to as many as connections (g_tcp_max). */
static Insieme    **g_insp = NULL;
static unsigned int g_ins_n = 0, g_ins_posti = 0;
#define g_ins(k)   (*g_insp[k])

/* Connections of a listener that wait for accept(). */
static unsigned int tcp_in_attesa(const Conn *asc)
{
    unsigned int i, n = 0, id = tcp_id(asc);

    for (i = 0; i < g_tcp_n; i++)
        if (g_tcp[i]->ascoltatore == id && !g_tcp[i]->accettata &&
            da_accettare(g_tcp[i])) n++;
    return n;
}

/* What a program could do with c now, in IP_EV_* (as poll/epoll mean it). */
static unsigned int tcp_pronto(const Conn *c)
{
    unsigned int ev = 0;

    switch (c->stato) {
    case S_ASCOLTA:
        return tcp_in_attesa(c) ? IP_EV_IN : 0u;
    case S_APERTA:
        if (c->tx_len < tx_cap(c)) ev |= IP_EV_OUT;
        break;
    case S_FIN_SUO:
        ev |= IP_EV_IN | IP_EV_RDHUP;       /* reading gives the end */
        if (c->tx_len < tx_cap(c)) ev |= IP_EV_OUT;
        break;
    case S_ULTIMO_ACK:
    case S_MORTA:
        ev |= IP_EV_IN | IP_EV_RDHUP | IP_EV_HUP;
        break;
    default:                                /* opening, or our FIN sent */
        break;
    }
    if (c->rx_len > 0) ev |= IP_EV_IN;
    return ev;
}

/* --- epoll ------------------------------------------------------------------ */
static Membro *membro(Conn *c, unsigned int j)
{
    return j == 0 ? &c->m0 : &c->mx[j - 1u];
}

/* the membership of c in set k1 (index + 1), or -1 */
static int membro_di(Conn *c, unsigned int k1)
{
    unsigned int j;

    for (j = 0; j <= c->mx_n; j++)
        if (membro(c, j)->ins == k1) return (int)j;
    return -1;
}

/* is c in any epoll set? */
static int ha_membri(Conn *c)
{
    unsigned int j;

    for (j = 0; j <= c->mx_n; j++)
        if (membro(c, j)->ins != 0) return 1;
    return 0;
}

/* a free membership of c, growing the array; -1 without memory */
static int membro_nuovo(Conn *c)
{
    unsigned int j, n;
    Membro      *v;

    for (j = 0; j <= c->mx_n; j++)
        if (membro(c, j)->ins == 0) return (int)j;
    n = c->mx_n ? c->mx_n * 2u : 2u;
    v = (Membro *)realloc(c->mx, n * sizeof(Membro));
    if (v == NULL) return -1;
    memset(v + c->mx_n, 0, (n - c->mx_n) * sizeof(Membro));
    c->mx = v;
    j = c->mx_n + 1u;
    c->mx_n = n;
    return (int)j;
}

static unsigned int ins_pronto(const Conn *c, const Membro *m)
{
    unsigned int ev = tcp_pronto(c) | (m->forza ? IP_EV_IN : 0u);

    return ev & (m->ev | IP_EV_ERR | IP_EV_HUP);
}

static void ins_lista_metti(Insieme *s, Conn *c, unsigned int j)
{
    Membro *m = membro(c, j);

    if (m->lista) return;
    m->lista  = 1;
    m->dopo   = 0;
    m->dopo_j = 0;
    if (s->coda) {
        Membro *t = membro(tcp_num(s->coda), s->coda_j);

        t->dopo   = c->numero;
        t->dopo_j = j;
    } else {
        s->testa   = c->numero;
        s->testa_j = j;
    }
    s->coda   = c->numero;
    s->coda_j = j;
}

static void ins_lista_togli(Insieme *s, Conn *c, unsigned int j)
{
    Membro       *m = membro(c, j);
    unsigned int *qn = &s->testa, *qj = &s->testa_j, prima = 0, prima_j = 0;

    if (!m->lista) return;
    while (*qn != 0 && !(*qn == c->numero && *qj == j)) {
        Membro *x = membro(tcp_num(*qn), *qj);

        prima   = *qn;
        prima_j = *qj;
        qn = &x->dopo;
        qj = &x->dopo_j;
    }
    if (*qn == c->numero && *qj == j) {
        *qn = m->dopo;
        *qj = m->dopo_j;
        if (s->coda == c->numero && s->coda_j == j) {
            s->coda   = prima;
            s->coda_j = prima_j;
        }
    }
    m->lista  = 0;
    m->dopo   = 0;
    m->dopo_j = 0;
}

/* membership j of c leaves its set */
static void membro_stacca(Conn *c, unsigned int j)
{
    Membro *m = membro(c, j);

    if (m->ins == 0) return;
    ins_lista_togli(&g_ins(m->ins - 1u), c, j);
    memset(m, 0, sizeof(*m));
}

/* The answer to whoever waits on set k: the ready connections, at most
 * attesa_max. Without any, only if `anche_vuota` (timeout, wake-up). */
static void ins_consegna(unsigned int k, int anche_vuota)
{
    static IpInsEventi r;
    Insieme     *s = &g_ins(k);
    unsigned int giri, quanti = 0, x, xj;

    if (s->attesa_pid == 0) return;
    for (x = s->testa, xj = s->testa_j; x != 0; ) {
        Membro *m = membro(tcp_num(x), xj);

        quanti++;
        x  = m->dopo;
        xj = m->dopo_j;
    }

    r.n = 0;
    for (giri = 0; giri < quanti && s->testa != 0 && r.n < s->attesa_max; giri++) {
        Conn        *c = tcp_num(s->testa);
        unsigned int j = s->testa_j, ev;
        Membro      *m = membro(c, j);

        ins_lista_togli(s, c, j);
        ev = ins_pronto(c, m);
        if (!m->armata || ev == 0) continue;           /* not any more */
        r.ev[r.n].eventi  = ev;
        r.ev[r.n].dati[0] = m->dati[0];
        r.ev[r.n].dati[1] = m->dati[1];
        r.n++;
        m->forza = 0;
        if (m->ev & IP_EV_ONESHOT) m->armata = 0;
        else if (!(m->ev & IP_EV_ET)) ins_lista_metti(s, c, j);    /* level */
    }
    if (r.n == 0 && !anche_vuota) return;
    ipc_send(s->attesa_pid, IP_MSG_INS_EVENTI, &r,
             (unsigned int)(sizeof(r.n) + r.n * sizeof(IpInsEvento)));
    s->attesa_pid = 0;
}

/* --- poll ------------------------------------------------------------------- */
/* Answers poll k if one of its connections is ready (or always, with
 * `anche_vuota`), and ends it. */
static void aspetta_rispondi(unsigned int k, int anche_vuota)
{
    static IpTcpAspetta r;
    Insieme     *s = &g_ins(k);
    unsigned int i;

    r.timeout_ms = 0;
    r.n = 0;
    for (i = 0; i < s->n; i++) {
        Conn        *c = tcp_num(s->voce[i].id);
        unsigned int ev;

        if (s->voce[i].id == IP_ASPETTA_RETE)
            ev = s->voce[i].eventi != g_rete_gen ? IP_EV_IN : 0u;
        else if (c == NULL || c->stato == S_LIBERA ||
            !padrone_di(c->proprietario, &c->altri, s->proprietario))
            ev = IP_EV_ERR | IP_EV_HUP;     /* closed meanwhile */
        else
            ev = tcp_pronto(c) & (s->voce[i].eventi | IP_EV_ERR | IP_EV_HUP);
        if (ev == 0) continue;
        r.voce[r.n].id     = s->voce[i].id;
        r.voce[r.n].eventi = ev;
        r.n++;
    }
    if (r.n == 0 && !anche_vuota) return;
    ipc_send(s->attesa_pid, IP_MSG_TCP_PRONTE, &r,
             (unsigned int)(2u * sizeof(unsigned int) + r.n * sizeof(IpTcpVoce)));
    for (i = 0; i < s->n; i++) {
        Conn *c = tcp_num(s->voce[i].id);

        if (c != NULL && c->att == k + 1u) c->att = 0;
    }
    memset(s, 0, sizeof(*s));
}

/* Something may have changed for c: whoever waits for it hears it now. */
static void tcp_evento(Conn *c)
{
    unsigned int j;

    for (j = 0; j <= c->mx_n; j++) {
        Membro      *m = membro(c, j);
        unsigned int k1 = m->ins;
        Insieme     *s;

        if (k1 == 0) continue;
        s = &g_ins(k1 - 1u);
        if (m->armata && ins_pronto(c, m)) ins_lista_metti(s, c, j);
        if (s->attesa_pid != 0 && s->testa != 0) ins_consegna(k1 - 1u, 0);
    }
    if (c->att != 0) aspetta_rispondi(c->att - 1u, 0);
}

/* c leaves its epoll set and its poll: closed by its program, or its slot
 * goes back. A poll waiting on it hears it now (the end, or nothing). */
static void ins_stacca(Conn *c)
{
    unsigned int j;

    for (j = 0; j <= c->mx_n; j++) membro_stacca(c, j);
    if (c->att != 0) aspetta_rispondi(c->att - 1u, 1);
}

/* (0.021) a process group lets go of a shared connection: it leaves the
 * sets of that group, not the others' */
static void ins_stacca_gruppo(Conn *c, unsigned int g)
{
    unsigned int j;

    for (j = 0; j <= c->mx_n; j++) {
        Membro *m = membro(c, j);

        if (m->ins != 0 && g_ins(m->ins - 1u).proprietario == g) membro_stacca(c, j);
    }
}

static int ins_libero(void)
{
    unsigned int k;

    for (k = 0; k < g_ins_n; k++)
        if (g_ins(k).tipo == 0) return (int)k;
    /* none free: one more, while there is room */
    if (g_ins_n >= g_tcp_max) return -1;
    if (g_ins_n == g_ins_posti) {
        unsigned int posti = g_ins_posti ? g_ins_posti * 2u : 16u;
        Insieme    **n = (Insieme **)realloc(g_insp, posti * sizeof(Insieme *));

        if (n == NULL) return -1;
        g_insp = n;
        g_ins_posti = posti;
    }
    g_insp[g_ins_n] = (Insieme *)malloc(sizeof(Insieme));
    if (g_insp[g_ins_n] == NULL) return -1;
    memset(g_insp[g_ins_n], 0, sizeof(Insieme));
    return (int)g_ins_n++;
}

/* A free place in g_ins; when full, those of programs that are gone go
 * back first (a program killed in epoll_wait never closes its set). */
static int ins_nuovo(void)
{
    int          k = ins_libero();
    unsigned int i, j;

    if (k >= 0) return k;
    for (i = 0; i < g_ins_n; i++) {
        Insieme *s = &g_ins(i);

        if (s->tipo == 0 || padroni_vivi(&s->proprietario, &s->altri)) continue;
        for (j = 0; j < g_tcp_n; j++) {
            int q = membro_di(g_tcp[j], i + 1u);

            if (q >= 0) membro_stacca(g_tcp[j], (unsigned int)q);
            if (g_tcp[j]->att == i + 1u) g_tcp[j]->att = 0;
        }
        altri_libera(&s->altri);
        memset(s, 0, sizeof(*s));
    }
    return ins_libero();
}

static Insieme *ins_da_id(unsigned int id, unsigned int cliente, int *k)
{
    Insieme *s;

    if (id == 0 || id > g_ins_n) return NULL;
    s = &g_ins(id - 1u);
    if (s->tipo != INS_EPOLL || !padrone_di(s->proprietario, &s->altri, gruppo_di(cliente)))
        return NULL;
    *k = (int)id - 1;
    return s;
}

static unsigned int scadenza_da(unsigned int ms)
{
    unsigned int t;

    if (ms == 0) return 0;
    t = uptime_ms() + ms;
    return t ? t : 1u;
}

/* IP_MSG_TCP_ASPETTA */
static void tcp_aspetta(unsigned int cliente, const unsigned char *payload,
                        unsigned int len)
{
    IpTcpAspetta a;
    Insieme     *s;
    unsigned int i;
    int          k;

    memset(&a, 0, sizeof(a));
    memcpy(&a, payload, len < sizeof(a) ? len : sizeof(a));
    if (len < 2u * sizeof(unsigned int) || a.n > IP_ASPETTA_MAX ||
        len < 2u * sizeof(unsigned int) + a.n * sizeof(IpTcpVoce)) {
        rispondi_esito(cliente, -EINVAL);
        return;
    }
    k = ins_nuovo();
    if (k < 0) { rispondi_esito(cliente, -EAGAIN); return; }
    s = &g_ins(k);
    memset(s, 0, sizeof(*s));
    s->tipo         = INS_POLL;
    s->proprietario = gruppo_di(cliente);
    s->attesa_pid   = cliente;
    s->n            = a.n;
    memcpy(s->voce, a.voce, a.n * sizeof(IpTcpVoce));

    /* ready already, or asked to answer now (aspetta_rispondi checks the
     * owner of each connection: a foreign or closed one answers ERR|HUP) */
    for (i = 0; i < a.n; i++) {
        Conn *c = tcp_num(a.voce[i].id);

        if (a.voce[i].id == IP_ASPETTA_RETE) {
            if (a.voce[i].eventi != g_rete_gen) break;
            continue;
        }
        if (c == NULL || c->stato == S_LIBERA ||
            !padrone_di(c->proprietario, &c->altri, s->proprietario) ||
            (tcp_pronto(c) & (a.voce[i].eventi | IP_EV_ERR | IP_EV_HUP)))
            break;
    }
    if (i < a.n || a.timeout_ms == IP_ASPETTA_SUBITO) {
        aspetta_rispondi((unsigned int)k, 1);
        return;
    }
    s->attesa_scade = scadenza_da(a.timeout_ms);
    for (i = 0; i < a.n; i++) {
        Conn *c;

        if (a.voce[i].id == IP_ASPETTA_RETE) { s->rete = 1; continue; }
        c = tcp_num(a.voce[i].id);
        if (c->att == 0) c->att = (unsigned int)k + 1u;
        else             s->orfana = 1;
    }
}

/* The interfaces changed: the generation moves and the polls waiting for
 * it hear it now. */
static void rete_cambiata(void)
{
    unsigned int k;

    if (++g_rete_gen == 0) g_rete_gen = 1;
    for (k = 0; k < g_ins_n; k++)
        if (g_insp[k] != NULL && g_ins(k).tipo == INS_POLL && g_ins(k).rete &&
            g_ins(k).attesa_pid != 0)
            aspetta_rispondi(k, 0);
}

/* IP_MSG_RITIRA (voce 37): see ip_proto.h. One thread waits in one place. */
static void ritira(unsigned int cliente)
{
    unsigned int k, i;
    IpEsito      e;

    for (k = 0; k < g_ins_n; k++) {
        if (g_insp[k] == NULL || g_ins(k).attesa_pid != cliente) continue;
        if (g_ins(k).tipo == INS_POLL)  { aspetta_rispondi(k, 1); return; }
        if (g_ins(k).tipo == INS_EPOLL) { ins_consegna(k, 1); return; }
    }

    /* ! (0.027, voce 105) AND accept() AND connect(): until 0.026 a thread
     * in accept could not be cancelled and a signal did not cut it. -EINTR,
     * as their timeout does with -ETIMEDOUT; a connect that is cut gives up
     * the half-open connection (nobody has its id). */
    e.codice = -EINTR;
    for (k = 0; k < g_tcp_n; k++) {
        Conn *c = g_tcp[k];

        if (c == NULL) continue;
        if (c->attesa_pid == cliente &&
            (c->attesa_tipo == IP_MSG_TCP_APRI || c->attesa_tipo == IP_MSG_TCP_ACCETTA)) {
            ipc_send(cliente, IP_MSG_ESITO, &e, sizeof(e));
            c->attesa_pid = 0;
            if (c->stato == S_ASCOLTA) acc_avanza(c);
            if (c->stato == S_SYN_INVIA) { c->stato = S_MORTA; c->rto_scade = 0; }
            tcp_evento(c);
            return;
        }
        if (c->stato != S_ASCOLTA) continue;
        for (i = 0; i < c->acc_n; i++)
            if (c->acc[i].pid == cliente) {     /* queued behind another accept */
                ipc_send(cliente, IP_MSG_ESITO, &e, sizeof(e));
                memmove(c->acc + i, c->acc + i + 1, (c->acc_n - i - 1u) * sizeof(struct AttesaAcc));
                c->acc_n--;
                return;
            }
    }
}

/* IP_MSG_INS_CREA */
static void ins_crea(unsigned int cliente)
{
    int k = ins_nuovo();

    if (k < 0) { rispondi_esito(cliente, -EMFILE); return; }
    memset(&g_ins(k), 0, sizeof(Insieme));
    g_ins(k).tipo         = INS_EPOLL;
    g_ins(k).proprietario = gruppo_di(cliente);
    rispondi_esito(cliente, k + 1);
}

/* IP_MSG_INS_CTL */
static void ins_ctl(unsigned int cliente, const IpInsCtl *q)
{
    unsigned int op = q->op & 0xFFu;
    Insieme     *s;
    Conn        *c;
    Membro      *m;
    int          k, j;

    s = ins_da_id(q->ins, cliente, &k);
    if (s == NULL) { rispondi_esito(cliente, -EBADF); return; }
    c = tcp_da_id(q->id, cliente);
    if (c == NULL) { rispondi_esito(cliente, -EBADF); return; }
    j = membro_di(c, (unsigned int)k + 1u);

    if (op == IP_INS_DEL) {
        if (j < 0) { rispondi_esito(cliente, -ENOENT); return; }
        membro_stacca(c, (unsigned int)j);
        rispondi_esito(cliente, 0);
        return;
    }
    /* EEXIST only for the SAME set: other sets may hold it too (0.023) */
    if (op == IP_INS_ADD && j >= 0) { rispondi_esito(cliente, -EEXIST); return; }
    if (op == IP_INS_MOD && j < 0)  { rispondi_esito(cliente, -ENOENT); return; }
    if (op != IP_INS_ADD && op != IP_INS_MOD) { rispondi_esito(cliente, -EINVAL); return; }
    if (j < 0) {
        j = membro_nuovo(c);
        if (j < 0) { rispondi_esito(cliente, -ENOMEM); return; }
    }

    m = membro(c, (unsigned int)j);
    m->ins     = (unsigned int)k + 1u;
    m->ev      = q->eventi;
    m->dati[0] = q->dati[0];
    m->dati[1] = q->dati[1];
    m->armata  = 1;
    m->forza   = (q->op & IP_INS_FORZA) ? 1u : 0u;
    if (!ins_pronto(c, m)) ins_lista_togli(s, c, (unsigned int)j);
    rispondi_esito(cliente, 0);
    tcp_evento(c);          /* ready now: whoever waits hears it */
}

/* IP_MSG_INS_ATTENDI */
static void ins_attendi(unsigned int cliente, const IpInsAttendi *q)
{
    Insieme *s;
    int      k;

    s = ins_da_id(q->ins, cliente, &k);
    if (s == NULL) { rispondi_esito(cliente, -EBADF); return; }
    if (s->attesa_pid != 0) { rispondi_esito(cliente, -EBUSY); return; }
    s->attesa_pid   = cliente;
    s->attesa_max   = q->max == 0 ? 1u :
                      q->max > IP_INS_EVENTI_MAX ? IP_INS_EVENTI_MAX : q->max;
    s->attesa_scade = q->timeout_ms == IP_ASPETTA_SUBITO ? 0 : scadenza_da(q->timeout_ms);
    if (s->sveglia || q->timeout_ms == IP_ASPETTA_SUBITO) {
        s->sveglia = 0;
        ins_consegna((unsigned int)k, 1);
        return;
    }
    ins_consegna((unsigned int)k, 0);
}

/* IP_MSG_INS_SVEGLIA, IP_MSG_INS_CHIUDI */
static void ins_sveglia_chiudi(unsigned int cliente, const IpInsRif *q, int chiudi)
{
    Insieme     *s;
    unsigned int j;
    int          k;

    s = ins_da_id(q->ins, cliente, &k);
    if (s == NULL) { rispondi_esito(cliente, -EBADF); return; }
    /* (0.021) shared after fork: one owner closing only lets go of it */
    if (chiudi && s->altri.n > 0) {
        unsigned int g = gruppo_di(cliente);

        padrone_lascia(&s->proprietario, &s->altri, g);
        if (padroni_vivi(&s->proprietario, &s->altri)) {
            if (s->attesa_pid != 0 && gruppo_di(s->attesa_pid) == g)
                ins_consegna((unsigned int)k, 1);
            rispondi_esito(cliente, 0);
            return;
        }
    }
    if (s->attesa_pid != 0) ins_consegna((unsigned int)k, 1);
    else if (!chiudi)       s->sveglia = 1;
    if (chiudi) {
        altri_libera(&s->altri);
        for (j = 0; j < g_tcp_n; j++) {
            int q2 = membro_di(g_tcp[j], (unsigned int)k + 1u);

            /* the whole set goes: no list to keep in order */
            if (q2 >= 0) memset(membro(g_tcp[j], (unsigned int)q2), 0, sizeof(Membro));
        }
        memset(s, 0, sizeof(*s));
    }
    rispondi_esito(cliente, 0);
}

/* ! A PROGRAM THAT DIES CLOSES ITS CONNECTIONS (0.020, 1 November 2026). Killed
 * by a signal, by a fault or by the shutdown, it never sent IP_MSG_TCP_CHIUDI,
 * and the peer stayed connected to nobody: a telnet client went on showing the
 * prompt of a machine that had rebooted, until someone killed it. The FIN is
 * the one a close would have sent: what is still queued leaves first, and a
 * program that closed and exited is left alone, its FIN is already on the way.
 *
 * pid_vivo walks the process list, so at most TCP_ORFANE_GIRO distinct owners
 * per round, resuming from the slot where the last round stopped. */
#define TCP_ORFANE_MS   500u
#define TCP_ORFANE_GIRO 32

static void tcp_fin_orfane(unsigned int ora)
{
    static unsigned int ultimo = 0, da = 0;
    unsigned int vivo = 0, i, chi;
    int          budget = TCP_ORFANE_GIRO;

    if (ora - ultimo < TCP_ORFANE_MS || g_tcp_n == 0) return;
    ultimo = ora;

    for (i = 0; i < g_tcp_n && budget > 0; i++) {
        Conn *c = g_tcp[(da + i) % g_tcp_n];

        if ((c->stato != S_APERTA && c->stato != S_FIN_SUO) ||
            c->chiusa_cliente || c->proprietario == vivo)
            continue;
        budget--;
        if ((chi = conn_viva(c)) != 0) { vivo = chi; continue; }
        c->chiusa_cliente = 1;      /* nobody left to close it */
        tcp_manda_fin(c);
    }
    da = (da + i) % g_tcp_n;
}

/* Timeouts of the waits, and the polls that lost a connection to another
 * poll: every round of tcp_scadenze. */
static void ins_scadenze(unsigned int ora)
{
    unsigned int k;

    for (k = 0; k < g_ins_n; k++) {
        Insieme *s = &g_ins(k);

        if (s->tipo == 0 || s->attesa_pid == 0) continue;
        if (s->attesa_scade != 0 && (int)(ora - s->attesa_scade) >= 0) {
            if (s->tipo == INS_POLL) aspetta_rispondi(k, 1);
            else                     ins_consegna(k, 1);
            continue;
        }
        if (s->tipo == INS_POLL && s->orfana) aspetta_rispondi(k, 0);
    }
}

/* =============================================================================
 * Scadenze: ritrasmissione e attese dei client
 * ============================================================================= */
static void tcp_scadenze(void)
{
    static unsigned int ultimo = 0;
    unsigned int ora = uptime_ms();
    unsigned int i;

    /* ! ONCE PER TICK, not once per message (0.016): with four thousand slots
     * looking at all of them for every request would cost more than the
     * request. */
    if (ora - ultimo < 10u) return;
    ultimo = ora;
    ins_scadenze(ora);
    tcp_fin_orfane(ora);

    for (i = 0; i < g_tcp_n; i++) {
        Conn *c = g_tcp[i];

        if (c->stato == S_LIBERA) continue;

        /* Dead and already closed by its program: nobody will ever read it
         * again, so the slot goes back now (0.015). Until today it stayed
         * taken until a connect happened to need it: under the MariaDB
         * stress test, with 8 clients, a third of the table was such slots
         * (one per `mariadb -e` of the monitoring and per reconnection),
         * and a SYN found it full. Same for one reset before any program
         * accepted it: it has no owner who could close it. One shut down
         * (shutdown, IP_MSG_TCP_SPEGNI) but still in its epoll set waits for
         * close(): freed now, its program would never hear the end. */
        if (c->stato == S_MORTA && c->attesa_pid == 0 && !ha_membri(c) &&
            (c->chiusa_cliente || (c->ascoltatore != 0 && !c->accettata))) {
            tcp_slot_azzera(c);
            continue;
        }

        /* FIN_WAIT_2 scaduto: l'altro non chiudera' mai, lo si da' per fatto. */
        if (c->stato == S_FIN_MIO && c->fin2_scade != 0 &&
            (int)(ora - c->fin2_scade) >= 0) {
            c->stato      = S_MORTA;
            c->fin2_scade = 0;
            c->rto_scade  = 0;
            tcp_evento(c);
            continue;
        }

        /* the accept() queued on a listener (0.021) */
        if (c->stato == S_ASCOLTA && c->acc_n != 0) acc_scadenze(c, ora);

        /* Attesa del client scaduta (apertura che non si completa). */
        if (c->attesa_pid != 0 && c->attesa_scade != 0 &&
            (int)(ora - c->attesa_scade) >= 0) {
            IpEsito e;

            e.codice = -ETIMEDOUT;
            ipc_send(c->attesa_pid, IP_MSG_ESITO, &e, sizeof(e));
            c->attesa_pid = 0;
            if (c->stato == S_ASCOLTA) acc_avanza(c);
            if (c->stato == S_SYN_INVIA) { c->stato = S_MORTA; c->rto_scade = 0; }
            tcp_evento(c);
            continue;
        }

        if (c->rto_scade == 0 || (int)(ora - c->rto_scade) < 0) continue;

        if (++c->tentativi > TCP_TENTATIVI) {
            tcp_chiudi_dura(c, -ETIMEDOUT);
            continue;
        }

        /* ! L'INTERVALLO RADDOPPIA. Ritrasmettere sempre allo stesso
         * ritmo su una rete che non risponde significa aggiungere
         * traffico a una rete gia' in difficolta'. */
        c->rto_ms   *= 2u;
        g_st.tcp_scadenze++;
        c->rto_scade = ora + c->rto_ms;

        if (c->stato == S_SYN_INVIA) {
            c->snd_nxt = c->snd_una;
            tcp_manda(c, TCP_SYN, NULL, 0);
            c->snd_nxt = c->snd_una + 1u;
        } else {
            /* Si riparte dal primo non confermato: e' la ritrasmissione
             * "go-back-N", l'unica possibile senza SACK. Closing, the FIN
             * follows the data again (tcp_spingi). */
            /* ! A TIMEOUT SAYS THE NETWORK IS FULL (RFC 5681, 0.024): half
             * of what was in flight becomes ssthresh, and one segment goes
             * before slow start again. */
            tcp_cwnd_parti(c);
            c->ssthresh  = tcp_meta_volo(c);
            c->cwnd      = TCP_MSS;
            c->ack_doppi = 0;
            c->recupero  = 0;
            c->recupero_fino = c->snd_max;
            c->in_arrivo = 0;
            c->snd_nxt   = c->snd_una;
            c->fin_fuori = 0;
            tcp_spingi(c);
        }
    }
}

/* =============================================================================
 * Richieste dei client
 * ============================================================================= */
static void tcp_apri(unsigned int cliente, const IpTcpApri *a)
{
    unsigned char hop[4];
    VoceArp      *v;
    Conn         *c = NULL;
    unsigned int  i;

    /* Una connessione MORTA si riusa solo se il suo cliente ha gia'
     * letto tutto: buttare via dati non ancora consegnati sarebbe
     * perderli in silenzio. (0.016: first a free or new slot.) */
    c = tcp_slot_nuovo();
    for (i = 0; c == NULL && i < g_tcp_n; i++) {
        Conn *k = g_tcp[i];

        if (k->stato == S_MORTA && (k->rx_len == 0 || k->chiusa_cliente) &&
            k->attesa_pid == 0 && k->att == 0 && !ha_membri(k))
            c = k;
    }
    /* ! PIENA? PRIMA DI DIRE DI NO SI GUARDA CHI E' MORTO. Dire -ENFILE
     * mentre la tabella e' piena di slot di processi che non esistono piu' e'
     * il modo in cui «riapri il browser e non naviga piu'» diventa permanente. */
    if (c == NULL && tcp_riprendi_orfane() > 0) c = tcp_slot_nuovo();
    /* Still full: take back a slot its owner has already closed (see
     * tcp_reclaim_closed). */
    if (c == NULL && tcp_reclaim_closed() > 0) c = tcp_slot_nuovo();
    if (c == NULL) { rispondi_esito(cliente, -ENFILE); return; }

    /* this machine: no route, no ARP, our own MAC (see g_loop) */
    if (e_nostro(a->ip)) {
        static VoceArp noi;

        memcpy(noi.mac, g_mac, 6);
        v = &noi;
        goto ha_mac;
    }
    if (prossimo_salto(a->ip, hop) != 0) {
        rispondi_esito(cliente, -ENETUNREACH);
        return;
    }

    /* ! SERVE IL MAC SUBITO. La macchina a stati di TCP ha gia' i suoi
     * tempi; infilarci dentro anche l'attesa di un ARP vorrebbe dire due
     * scadenze annidate sulla stessa connessione. Se il MAC non c'e' si
     * chiede e si rifiuta con -EAGAIN: il client riprova fra un istante e
     * a quel punto la tabella ARP e' piena. Un client FTP lo fa senza
     * accorgersene; scriverlo qui costerebbe molto di piu'. */
    v = arp_cerca(hop);
    if (v == NULL) {
        arp_chiedi(hop);
        rispondi_esito(cliente, -EAGAIN);
        return;
    }

ha_mac:
    tcp_slot_azzera(c);
    memcpy(c->ip, a->ip, 4);
    memcpy(c->mac, v->mac, 6);
    c->porta_rem = a->porta;

    /* Porta locale effimera, saltando quelle gia' in uso.
     * (0.029) RFC 6056 alg. 3: from an offset of F(destination, secret) on,
     * not in order for everybody - guessing it was half of a blind RST. */
    isn_segreto();
    for (i = 0; i < 1024u; i++) {
        static const unsigned char zero[4] = { 0, 0, 0, 0 };
        unsigned int p = 49152u + ((sip_quaterna(zero, 0, c->ip, c->porta_rem, 2) +
                                    g_tcp_porta++) & 16383u);
        unsigned int j, libera = 1;

        for (j = 0; j < g_tcp_n; j++)
            if (g_tcp[j]->stato != S_LIBERA && g_tcp[j] != c &&
                g_tcp[j]->porta_loc == p) { libera = 0; break; }
        if (libera) { c->porta_loc = p; break; }
    }
    if (c->porta_loc == 0) { c->stato = S_LIBERA; rispondi_esito(cliente, -ENFILE); return; }

    /* ! IL NUMERO DI SEQUENZA INIZIALE NON DEV'ESSERE PREVEDIBILE (0.029,
     * RFC 6528): see isn_nuovo. The local address is left out, it is not
     * chosen yet here: the four-tuple without it is unique enough. */
    {
        static const unsigned char zero[4] = { 0, 0, 0, 0 };

        c->snd_una = isn_nuovo(zero, c->porta_loc, c->ip, c->porta_rem);
    }
    c->snd_nxt  = c->snd_una;
    c->finestra = 1024;          /* provvisoria: la vera arriva col SYN+ACK */
    c->proprietario = gruppo_di(cliente);

    c->stato    = S_SYN_INVIA;
    tcp_hash_metti(c);
    tcp_manda(c, TCP_SYN, NULL, 0);
    c->snd_nxt  = c->snd_una + 1u;

    c->rto_ms    = TCP_RTO_MS;
    c->rto_scade = uptime_ms() + c->rto_ms;
    c->tentativi = 0;

    /* Non si risponde adesso: la risposta e' l'esito della stretta di
     * mano, e arriva quando arriva. */
    c->attesa_pid   = cliente;
    c->attesa_tipo  = IP_MSG_TCP_APRI;
    c->attesa_scade = uptime_ms() +
                      (a->timeout_ms ? a->timeout_ms : TCP_APERTURA_MS);
}

/* -----------------------------------------------------------------------------
 * ASCOLTA — mettersi in attesa su una porta
 *
 * ! UN ASCOLTATORE NON E' UNA CONNESSIONE, e chi lo riceve non deve poterlo
 * usare come tale: non ha un altro capo da cui leggere. Ha lo stesso tipo di
 * identificativo perche' la tabella e' una sola, e tcp_invia/tcp_ricevi lo
 * rifiutano guardando lo stato.
 * --------------------------------------------------------------------------- */
static void tcp_ascolta(unsigned int cliente, const IpTcpAscolta *a)
{
    Conn        *c = NULL;
    unsigned int i;

    if (a->porta == 0 || a->porta > 65535u) {
        rispondi_esito(cliente, -EINVAL);
        return;
    }

    /* ! DUE ASCOLTATORI SULLA STESSA PORTA NON POSSONO ESISTERE, e il secondo
     * deve saperlo: senza questo controllo il SYN andrebbe al primo che si
     * trova scorrendo la tabella, cioe' a caso. */
    /* ! BUT A DEAD OWNER DOES NOT HOLD THE PORT: a telnetd killed and run
     * again found its own old listener and went away with EADDRINUSE. */
    for (i = 0; i < g_tcp_n; i++)
        if (g_tcp[i]->stato == S_ASCOLTA && g_tcp[i]->porta_loc == a->porta) {
            if (!conn_viva(g_tcp[i]) && tcp_riprendi_orfane() > 0 &&
                g_tcp[i]->stato == S_LIBERA)
                continue;
            rispondi_esito(cliente, -EADDRINUSE);
            return;
        }

    c = tcp_slot_nuovo();
    if (c == NULL && tcp_riprendi_orfane() > 0) c = tcp_slot_nuovo();

    if (c == NULL) { rispondi_esito(cliente, -ENFILE); return; }

    tcp_slot_azzera(c);
    c->stato        = S_ASCOLTA;
    c->porta_loc    = a->porta;
    c->proprietario = gruppo_di(cliente);

    rispondi_esito(cliente, (int)tcp_id(c));
}

/* -----------------------------------------------------------------------------
 * ACCETTA — prendere la prossima connessione gia' aperta
 *
 * ! SI CONSEGNANO SOLO CONNESSIONI GIA' APERTE, mai quelle a meta' stretta di
 * mano. Chi riceve un id si aspetta di poterci scrivere subito; consegnare una
 * S_SYN_RICEV vorrebbe dire un id valido su cui la prima write finisce nel
 * vuoto — e il difetto si vedrebbe dall'altra parte, non qui.
 * --------------------------------------------------------------------------- */
/* ! ALSO ONE THE OTHER SIDE HAS ALREADY CLOSED (0.015, 26 October 2026): a
 * client that gave up before the program got to accept() sends its FIN, and
 * the connection, S_FIN_SUO and never handed out, stayed in the table for
 * good - nobody owned it to close it. In the MariaDB stress test those were
 * 15 of the 24 slots after a few minutes at 12 clients. Handed out like on
 * Linux, the program reads the end and closes. */
static int da_accettare(const Conn *c)
{
    return c->stato == S_APERTA || c->stato == S_FIN_SUO;
}

static void tcp_accetta(unsigned int cliente, const IpTcpAccetta *a)
{
    Conn        *asc = tcp_da_id(a->id, cliente);
    unsigned int i;

    if (asc == NULL || asc->stato != S_ASCOLTA) {
        rispondi_esito(cliente, -EINVAL);
        return;
    }

    for (i = 0; i < g_tcp_n; i++) {
        Conn *c = g_tcp[i];

        if (c->accettata)                  continue;
        if (c->ascoltatore != a->id)       continue;
        if (!da_accettare(c))              continue;

        tcp_dai_a(c, cliente);
        rispondi_esito(cliente, (int)tcp_id(c));
        return;
    }

    /* Niente di pronto: o si dice subito, o si aspetta fino alla scadenza. */
    if (a->timeout_ms == 0) { rispondi_esito(cliente, -EAGAIN); return; }

    /* ! L'ATTESA STA SULL'ASCOLTATORE, non su una connessione: quella che
     * arrivera' non esiste ancora, e quando nascera' sara' lei a cercare qui
     * chi la stava aspettando. */
    /* ! (0.021) SOMEONE ELSE IS WAITING ALREADY - the children of a prefork
     * server all sit in accept() on the parent's listener: this one waits
     * after it, in order (acc_consegna). */
    if (asc->attesa_pid != 0 && asc->attesa_pid != cliente &&
        asc->attesa_tipo == IP_MSG_TCP_ACCETTA) {
        int r = acc_accoda(asc, cliente, uptime_ms() + a->timeout_ms);

        if (r < 0) rispondi_esito(cliente, r);
        return;
    }
    asc->attesa_pid   = cliente;
    asc->attesa_tipo  = IP_MSG_TCP_ACCETTA;
    asc->attesa_scade = uptime_ms() + a->timeout_ms;
}

static void tcp_invia(unsigned int cliente, const unsigned char *payload,
                      unsigned int len_msg)
{
    IpTcpDati    d;
    Conn        *c;
    unsigned int n, spazio;

    if (len_msg < sizeof(d)) { rispondi_esito(cliente, -EINVAL); return; }
    memcpy(&d, payload, sizeof(d));

    c = tcp_da_id(d.id, cliente);
    if (c == NULL) { rispondi_esito(cliente, -EBADF); return; }
    if (c->stato != S_APERTA && c->stato != S_FIN_SUO) {
        rispondi_esito(cliente, -ENOTCONN);
        return;
    }

    n = len_msg - sizeof(d);
    if (n > d.len) n = d.len;

    /* ! SI ACCETTA QUELLO CHE CI STA E SI DICE QUANTO. Rifiutare tutto
     * quando il buffer e' quasi pieno obbligherebbe il client a
     * ritentare l'intero blocco; accettarlo tutto vorrebbe dire scrivere
     * oltre il buffer. Il numero restituito e' quanti byte sono davvero
     * entrati, ed e' compito di chi scrive guardarlo. */
    spazio = tx_fai_posto(c, n);
    /* d.len past the bytes in this message: the write goes on (0.024; an
     * older libc gives exactly the bytes, and nothing waits) */
    c->in_arrivo = (d.len > n && spazio >= n) ? 1u : 0u;
    if (n > spazio) n = spazio;

    if (n > 0) {
        memcpy(tx_dati(c) + c->tx_len, payload + sizeof(d), n);
        c->tx_len += n;
        tcp_spingi(c);
    } else {
        c->in_arrivo = 0;
        tcp_spingi(c);
    }

    rispondi_esito(cliente, (int)n);
}

static void tcp_ricevi(unsigned int cliente, const IpTcpRif *r)
{
    Conn *c = tcp_da_id(r->id, cliente);

    if (c == NULL) { rispondi_esito(cliente, -EBADF); return; }

    c->attesa_pid   = cliente;
    c->attesa_tipo  = IP_MSG_TCP_RICEVI;
    c->attesa_scade = 0;            /* nessuna scadenza: si aspettano i dati */
    tcp_consegna(c);
}

/* Our FIN, after the data queued: the number that follows the last queued
 * byte; tcp_spingi sends what is left and then the FIN. */
static void tcp_manda_fin(Conn *c)
{
    c->in_arrivo = 0;
    c->fin_seq   = c->snd_una + c->tx_len;
    c->fin_fuori = 0;
    c->stato     = (c->stato == S_FIN_SUO) ? S_ULTIMO_ACK : S_FIN_MIO;
    c->rto_scade = 0;
    tcp_spingi(c);
    c->rto_ms    = TCP_RTO_MS;
    c->rto_scade = uptime_ms() + c->rto_ms;
    c->tentativi = 0;
}

/* shutdown(SHUT_WR) (IP_MSG_TCP_MEZZA, 0.018): our FIN goes, the connection
 * keeps receiving. A server that closes this way (Apache's lingering close:
 * shutdown, then read until the client closes, at most 2 s) waited the 2 s
 * every time until 0.017: no FIN left before close(), so the client waited
 * for the end of the answer as long as the server waited for the client. */
static void tcp_mezza(unsigned int cliente, const IpTcpRif *r)
{
    Conn *c = tcp_da_id(r->id, cliente);

    if (c == NULL) { rispondi_esito(cliente, -EBADF); return; }
    if (c->stato == S_APERTA || c->stato == S_FIN_SUO) {
        tcp_manda_fin(c);
        tcp_evento(c);
    } else if (c->stato != S_FIN_MIO && c->stato != S_ULTIMO_ACK &&
               c->stato != S_MORTA) {
        rispondi_esito(cliente, -ENOTCONN);
        return;
    }
    rispondi_esito(cliente, 0);
}

/* close(), or shutdown(SHUT_RDWR) with `spegni` (IP_MSG_TCP_SPEGNI) */
static void tcp_chiudi(unsigned int cliente, const IpTcpRif *r, int spegni)
{
    Conn *c = tcp_da_id(r->id, cliente);

    if (c == NULL) { rispondi_esito(cliente, -EBADF); return; }

    /* ! ONE OWNER OF SEVERAL LETS GO, AND THAT IS ALL (0.021, fork): the child
     * of a prefork server closes the listener it inherited, the parent closes
     * a connection its child serves. What that owner was waiting for ends,
     * its epoll set lets the connection go; the others keep using it. Only
     * the last owner still alive closes it for real (below). shutdown() is
     * for the connection, whoever asks: it goes on as before. */
    if (!spegni && c->altri.n > 0) {
        unsigned int g = gruppo_di(cliente);

        padrone_lascia(&c->proprietario, &c->altri, g);
        if (padroni_vivi(&c->proprietario, &c->altri)) {
            if (c->attesa_pid != 0 && gruppo_di(c->attesa_pid) == g) {
                if (c->attesa_tipo == IP_MSG_TCP_RICEVI) {
                    IpTcpDati fine;

                    fine.id  = tcp_id(c);
                    fine.len = 0;
                    ipc_send(c->attesa_pid, IP_MSG_TCP_DATI, &fine, sizeof(fine));
                } else {
                    rispondi_esito(c->attesa_pid, -ECONNABORTED);
                }
                c->attesa_pid = 0;
                if (c->stato == S_ASCOLTA) acc_avanza(c);
            }
            ins_stacca_gruppo(c, g);
            rispondi_esito(cliente, 0);
            return;
        }
        c->proprietario = g;        /* the others are gone: a real close */
    }

    /* ! CLOSED ALREADY BY shutdown(): the close() that follows only takes it
     * out of its epoll set. Closing it again sent a second FIN and made a
     * connection in S_FIN_MIO dead, cutting the orderly end short. */
    if (c->chiusa_cliente && c->stato != S_ASCOLTA) {
        if (!spegni) ins_stacca(c);
        rispondi_esito(cliente, 0);
        return;
    }

    /* ! CHIUDERE UN ASCOLTATORE LO LIBERA E BASTA: non c'e' nessuno a cui
     * mandare un FIN, e lasciarlo S_MORTA come una connessione vera terrebbe
     * occupata la porta finche' qualcuno non legge dati che non esistono. Le
     * connessioni che ha generato restano vive: sono gia' loro, non sue. */
    if (c->stato == S_ASCOLTA) {
        if (c->attesa_pid != 0) {
            IpEsito e;

            e.codice = -ECONNABORTED;
            ipc_send(c->attesa_pid, IP_MSG_ESITO, &e, sizeof(e));
            c->attesa_pid = 0;
        }
        tcp_slot_azzera(c);         /* and the queued accept() (acc_annulla) */
        rispondi_esito(cliente, 0);
        return;
    }

    /* ! CHI ASPETTAVA DATI SU QUESTA CONNESSIONE RICEVE LA FINE (0.005): con i
     * socket BSD un filo chiude mentre un altro e' fermo in recv, e senza
     * questa risposta resterebbe fermo per sempre — la connessione non gli
     * consegnera' piu' niente. Zero byte e' la fine dei dati, come per una
     * connessione chiusa dall'altra parte. */
    if (c->attesa_pid != 0 && c->attesa_tipo == IP_MSG_TCP_RICEVI) {
        IpTcpDati fine;

        fine.id  = tcp_id(c);
        fine.len = 0;
        ipc_send(c->attesa_pid, IP_MSG_TCP_DATI, &fine, sizeof(fine));
        c->attesa_pid = 0;
    }

    /* Quel che e' arrivato e non e' stato letto non lo leggera' piu' nessuno. */
    c->chiusa_cliente = 1;
    /* a closed socket leaves its epoll set, as on Linux; a shut down one
     * stays, ready once for reading the end (below) */
    if (!spegni) ins_stacca(c);
    else if (c->att != 0) aspetta_rispondi(c->att - 1u, 1);
    c->rx_len = 0;
    c->rx_off = 0;
    c->fs_n   = 0;
    c->fin_c = 0;

    if (c->stato == S_APERTA || c->stato == S_FIN_SUO) {
        tcp_manda_fin(c);
    } else if (c->stato != S_FIN_MIO && c->stato != S_ULTIMO_ACK) {
        /* ! a connection shut down for writing (S_FIN_MIO, S_ULTIMO_ACK)
         * keeps its FIN going: close() after shutdown(SHUT_WR) must not cut
         * the orderly end short */
        c->stato = S_MORTA;
    }

    if (spegni && ha_membri(c)) {
        unsigned int j;

        for (j = 0; j <= c->mx_n; j++)
            if (membro(c, j)->ins != 0) membro(c, j)->forza = 1;
        tcp_evento(c);
    }
    rispondi_esito(cliente, 0);
}

static void tcp_info(unsigned int cliente, const IpTcpRif *r)
{
    Conn      *c = tcp_da_id(r->id, cliente);
    IpTcpInfo  info;

    memset(&info, 0, sizeof(info));
    if (c == NULL) { info.stato = IP_TCP_CHIUSA; }
    else if (c->stato == S_ASCOLTA) {
        /* A listener: in_coda_rx is how many connections wait for accept(),
         * without taking one (0.015). poll() asks this; until today it said
         * a listener was always ready, and a server with a non-blocking
         * listener (mariadbd) went round poll/accept/EAGAIN without pause,
         * filling this mailbox. */
        info.id        = tcp_id(c);
        info.stato     = IP_TCP_IN_APERTURA;
        info.porta_loc = c->porta_loc;
        info.conta_in_attesa = 1;
        info.in_coda_rx = tcp_in_attesa(c);
    } else {
        info.id         = tcp_id(c);
        info.stato      = tcp_stato_pubblico(c);
        info.in_coda_rx = c->rx_len;
        info.in_coda_tx = c->tx_len;
        memcpy(info.ip, c->ip, 4);
        info.porta      = c->porta_rem;
        info.porta_loc  = c->porta_loc;
    }
    ipc_send(cliente, IP_MSG_TCP_INFO, &info, sizeof(info));
}

/* IP_MSG_TCP_TABELLA: see ip_proto.h */
static void tcp_tabella(unsigned int cliente, const IpTcpChiediTabella *q)
{
    static IpTcpTabella t;
    unsigned int i;

    memset(&t, 0, sizeof(t));
    t.totale = g_tcp_max;
    for (i = 0; i < g_tcp_n; i++)
        if (g_tcp[i]->stato != S_LIBERA) t.occupati++;
    for (i = q->da; i < g_tcp_n; i++) {
        const Conn *c = g_tcp[i];
        IpTcpRiga  *r;

        if (c->stato == S_LIBERA) continue;
        if (t.n == IP_TCP_RIGHE_MAX) { t.prossimo = i; break; }
        r = &t.riga[t.n++];
        r->id           = i + 1u;
        r->stato        = (unsigned int)c->stato;
        r->porta_loc    = c->porta_loc;
        r->porta_rem    = c->porta_rem;
        memcpy(r->ip, c->ip, 4);
        r->proprietario = c->proprietario;
        r->rx           = c->rx_len;
        r->tx           = c->tx_len;
        r->segni        = (c->chiusa_cliente ? 1u : 0u) | (c->accettata ? 2u : 0u);
    }
    ipc_send(cliente, IP_MSG_TCP_TABELLA_R, &t,
             (unsigned int)(sizeof(t) - sizeof(t.riga) + t.n * sizeof(IpTcpRiga)));
}

static void tratta_ip(const unsigned char *f, unsigned int len)
{
    unsigned int ihl, tot, frag, len_icmp;
    const unsigned char *ip = f + 14;

    if (len < ETH_INTEST + IP_INTEST) { g_st.scartati++; return; }
    if ((ip[0] >> 4) != 4) { g_st.scartati++; return; }

    ihl = (unsigned int)(ip[0] & 0x0F) * 4;
    if (ihl < IP_INTEST || len < ETH_INTEST + ihl) { g_st.scartati++; return; }

    if (somma_controllo(ip, ihl) != 0) { g_st.checksum_errati++; return; }

    tot = prendi16(ip + 2);
    if (tot < ihl || len < ETH_INTEST + tot) { g_st.scartati++; return; }

    /* ! FRAMMENTI SCARTATI E CONTATI. Il campo tiene i flag nei tre bit
     * alti: un pacchetto con "altri frammenti in arrivo" (0x2000) o con un
     * offset diverso da zero è un pezzo, non un datagramma. Contarli a
     * parte serve a distinguere «la rete non funziona» da «arrivano
     * pacchetti troppo grandi per la nostra MTU». */
    frag = prendi16(ip + 6);
    if ((frag & 0x2000) || (frag & 0x1FFF)) { g_st.frammenti++; return; }

    /* Per noi, oppure a tutti. Il secondo caso non e' una concessione: un
     * client DHCP non ha ancora un indirizzo, e la risposta del server
     * arriva percio' in broadcast. */
    if (!ip_uguali(ip + 16, g_cfg.ip) && !e_broadcast(ip + 16) &&
        !(g_da_loop && e_loopback(ip + 16))) {
        g_st.scartati++;
        return;
    }
    /* 127.x.x.x only from the loopback queue, never from the wire */
    if (!g_da_loop && (e_loopback(ip + 12) || e_loopback(ip + 16))) {
        g_st.scartati++;
        return;
    }

    g_st.ip_ricevuti++;

    if (ip[9] == IP_PROTO_UDP) { tratta_udp(f, ihl, tot); return; }
    if (ip[9] == IP_PROTO_TCP) { tratta_tcp(f, ihl, tot); return; }
    if (ip[9] != IP_PROTO_ICMP) return;   /* nient'altro, per ora */

    len_icmp = tot - ihl;
    if (len_icmp < 8) { g_st.scartati++; return; }
    if (somma_controllo(f + 14 + ihl, len_icmp) != 0) {
        g_st.checksum_errati++;
        return;
    }

    {
        const unsigned char *icmp = f + 14 + ihl;

        if (icmp[0] == ICMP_ECHO_RICH) {
            rispondi_echo(f, len, ihl, len_icmp);
            return;
        }

        if (icmp[0] == ICMP_ECHO_RISP &&
            g_att.stato == ATT_ECHO &&
            prendi16(icmp + 4) == g_id_icmp &&
            prendi16(icmp + 6) == g_att.seq) {

            IpEchoRisposta r;

            r.codice = 0;
            r.seq    = g_att.seq;
            r.rtt_ms = uptime_ms() - g_att.inizio;
            r.ttl    = ip[8];
            memcpy(r.da, ip + 12, 4);

            ipc_send(g_att.client_pid, IP_MSG_ECHO_R, &r, sizeof(r));
            g_att.stato = ATT_NULLA;
        }
    }
}

/* =============================================================================
 * Smistamento dei frame
 * ============================================================================= */
static void tratta_frame(const unsigned char *f, unsigned int len)
{
    unsigned int tipo;

    if (len < ETH_INTEST) { g_st.scartati++; return; }

    tipo = prendi16(f + 12);
    if (tipo == ETH_TIPO_ARP)     tratta_arp(f, len);
    else if (tipo == ETH_TIPO_IP) tratta_ip(f, len);
    else                          g_st.scartati++;
}

/* =============================================================================
 * Instradamento: dentro la maschera si va diretti, fuori al gateway
 * ============================================================================= */
static int prossimo_salto(const unsigned char *dest, unsigned char *hop)
{
    int i, locale = 1;

    if_per(dest);

    for (i = 0; i < 4; i++)
        if ((dest[i] & g_cfg.maschera[i]) != (g_cfg.ip[i] & g_cfg.maschera[i]))
            locale = 0;

    if (locale) { memcpy(hop, dest, 4); return 0; }
    if (ip_nullo(g_cfg.gateway)) return -1;   /* fuori rete e senza gateway */

    memcpy(hop, g_cfg.gateway, 4);
    return 0;
}

/* =============================================================================
 * Scadenze
 * ============================================================================= */
/* Chiude l'operazione in corso rispondendo a chi l'aveva chiesta. La
 * risposta ha un TIPO diverso secondo l'operazione: un client che ha
 * mandato un IP_MSG_UDP_INVIA sta aspettando un IP_MSG_ESITO e non
 * riconoscerebbe mai un IP_MSG_ECHO_R — resterebbe fermo fino alla propria
 * scadenza senza capire perche'. */
static void chiudi_attesa(int codice)
{
    if (g_att.operazione == OP_UDP) {
        IpEsito e;

        e.codice = codice;
        ipc_send(g_att.client_pid, IP_MSG_ESITO, &e, sizeof(e));
    } else {
        IpEchoRisposta r;

        memset(&r, 0, sizeof(r));
        r.codice = codice;
        r.seq    = g_att.seq;
        ipc_send(g_att.client_pid, IP_MSG_ECHO_R, &r, sizeof(r));
    }
    g_att.stato = ATT_NULLA;
}

/* L'ARP e' arrivato: si fa quello per cui lo si stava aspettando. */
static void esegui_operazione(void)
{
    VoceArp *v;

    if_per(g_att.ip);
    v = arp_cerca(g_att.hop);

    if (v == NULL) return;              /* non ancora: si riprova al giro dopo */

    if (g_att.operazione == OP_UDP) {
        int rc = udp_manda(v->mac, g_att.ip, g_att.udp_porta_loc,
                           g_att.udp_porta_dest, g_att.udp_dati, g_att.udp_len);
        chiudi_attesa(rc);
        return;
    }

    manda_echo();
}

static void controlla_scadenze(void)
{
    tcp_scadenze();

    unsigned int ora = uptime_ms();

    if (g_att.stato == ATT_NULLA) return;

    if ((int)(ora - g_att.scadenza) >= 0) {
        /* ! DUE ERRORI DIVERSI, NON UNO. Se siamo ancora fermi all'ARP,
         * l'host non ha nemmeno risposto a «chi sei»: non è che il ping si
         * è perso, è che sulla rete locale non c'è nessuno a
         * quell'indirizzo. Dirlo con -EHOSTUNREACH invece che con
         * -ETIMEDOUT risparmia a chi guarda mezz'ora di ricerche
         * nel posto sbagliato. */
        chiudi_attesa(g_att.stato == ATT_ARP ? -EHOSTUNREACH : -ETIMEDOUT);
        return;
    }

    if (g_att.stato == ATT_ARP && (int)(ora - g_att.arp_prossimo) >= 0) {
        if_per(g_att.ip);
        arp_chiedi(g_att.hop);
        g_att.arp_prossimo = ora + ARP_RITENTA_MS;
        return;
    }

    /* L'ARP è arrivato mentre aspettavamo: adesso si può fare quello che si
     * stava aspettando di fare. Lo si fa qui e non dentro tratta_arp() per
     * non annidare un invio dentro l'elaborazione di un frame. */
    if (g_att.stato == ATT_ECHO && g_att.inizio == 0) esegui_operazione();
}

/* =============================================================================
 * Richieste dei client
 * ============================================================================= */
static void avvia_echo(unsigned int client, const IpEcho *e)
{
    IpEchoRisposta r;
    unsigned char  hop[4];

    if (g_att.stato != ATT_NULLA) {
        memset(&r, 0, sizeof(r));
        r.codice = -EBUSY;      /* una per volta: vedi ip_proto.h */
        r.seq    = e->seq;
        ipc_send(client, IP_MSG_ECHO_R, &r, sizeof(r));
        return;
    }

    if (prossimo_salto(e->ip, hop) != 0) {
        memset(&r, 0, sizeof(r));
        r.codice = -ENETUNREACH;
        r.seq    = e->seq;
        ipc_send(client, IP_MSG_ECHO_R, &r, sizeof(r));
        return;
    }

    g_att.operazione   = OP_ECHO;
    g_att.client_pid   = client;
    memcpy(g_att.ip, e->ip, 4);
    memcpy(g_att.hop, hop, 4);
    g_att.seq          = e->seq;
    g_att.payload      = e->payload;
    g_att.scadenza     = uptime_ms() + (e->timeout_ms ? e->timeout_ms : 2000);
    g_att.inizio       = 0;
    g_att.arp_prossimo = uptime_ms() + ARP_RITENTA_MS;

    if (arp_cerca(hop) != NULL) {
        g_att.stato = ATT_ECHO;
        manda_echo();
    } else {
        g_att.stato = ATT_ARP;
        arp_chiedi(hop);
    }
}

/* =============================================================================
 * Richieste UDP dei client
 * ============================================================================= */
static void rispondi_esito(unsigned int client, int codice)
{
    IpEsito e;

    e.codice = codice;
    ipc_send(client, IP_MSG_ESITO, &e, sizeof(e));
}

static void udp_apri_su(unsigned int client, unsigned int porta, int iface);

static void udp_apri(unsigned int client, const IpUdpApri *a)
{
    udp_apri_su(client, a->porta, -1);
}

static void udp_apri_su(unsigned int client, unsigned int porta, int iface)
{
    int i, libero = -1;

    /* Porta 0 = «scegline una tu». Si prende dalla fascia effimera, che
     * IANA riserva proprio a questo, e si salta quelle gia' aperte. */
    if (porta == 0) {
        int tentativi;

        /* ! (0.029, debug/bug_DNS001) NOT IN ORDER: the port of a DNS
         * question is half of what a forged answer has to guess. A counter
         * through SipHash with the secret, so never twice in a row. */
        isn_segreto();
        for (tentativi = 0; tentativi < 1024; tentativi++) {
            static const unsigned char zero[4] = { 0, 0, 0, 0 };

            porta = 49152u + (sip_quaterna(zero, 0, zero, g_porta_effimera++ & 0xFFFFu, 3) & 16383u);
            if (udp_cerca(porta) < 0) break;
        }
    }


    if (porta == 0 || porta > 65535) { rispondi_esito(client, -EINVAL); return; }

    /* ! UNA PORTA GIA' APERTA NON SI CONSEGNA DUE VOLTE. Senza questo
     * controllo due client si dividerebbero i datagrammi a caso, e il
     * secondo sembrerebbe funzionare a intermittenza. */
    if ((i = udp_cerca_scontro(porta, iface)) >= 0) {
        /* (0.011) ...unless its owner is dead: then the port is free again.
         * `dhcp` never closed port 68, and a second `dhcp` after the boot
         * one always failed with EADDRINUSE - found while wifid had to get
         * an address on the WiFi (2026-10-14). */
        if (padroni_vivi(&g_udp[i].proprietario, &g_udp[i].altri)) {
            rispondi_esito(client, -EADDRINUSE);
            return;
        }
        g_udp[i].usata = 0;
        udp_coda_vuota(i);
    }

    for (i = 0; i < (int)g_udp_n; i++) if (!g_udp[i].usata) { libero = i; break; }
    /* ! LE PORTE UDP ORFANE SI RIPRENDONO DALLA TABELLA UDP. Fino alla 0.004
     * qui si riprendevano le connessioni TCP orfane e si usava come indice UDP
     * il primo slot TCP libero: una porta di un programma morto non tornava mai,
     * e l'indice poteva cadere su una porta UDP ancora in uso. */
    if (libero < 0)
        for (i = 0; i < (int)g_udp_n; i++)
            if (!padroni_vivi(&g_udp[i].proprietario, &g_udp[i].altri)) { libero = i; break; }
    /* (0.023) none free: the table doubles */
    if (libero < 0) {
        unsigned int n = g_udp_n ? g_udp_n * 2u : 16u;
        UdpPorta    *v = (UdpPorta *)realloc(g_udp, n * sizeof(UdpPorta));

        if (v == NULL) { rispondi_esito(client, -ENFILE); return; }
        memset(v + g_udp_n, 0, (n - g_udp_n) * sizeof(UdpPorta));
        libero  = (int)g_udp_n;
        g_udp   = v;
        g_udp_n = n;
    }

    altri_libera(&g_udp[libero].altri);
    udp_coda_vuota(libero);         /* a dead owner's port left some */
    g_udp[libero].lettori.n    = 0;
    g_udp[libero].porta        = porta;
    g_udp[libero].proprietario = gruppo_di(client);
    g_udp[libero].usata        = 1;
    g_udp[libero].iface        = iface;

    /* Si risponde con il NUMERO di porta assegnato, non con uno zero: chi
     * ha chiesto «una qualunque» deve sapere quale gli e' toccata. */
    rispondi_esito(client, (int)porta);
}

static void udp_chiudi(unsigned int client, const IpUdpApri *a)
{
    int i = udp_cerca_di(a->porta, gruppo_di(client));

    if (i < 0) { rispondi_esito(client, -ENOENT); return; }
    if (!padrone_di(g_udp[i].proprietario, &g_udp[i].altri, gruppo_di(client))) {
        rispondi_esito(client, -EPERM);
        return;
    }
    /* (0.021) shared after fork: only this owner lets go */
    if (g_udp[i].altri.n > 0) {
        unsigned int g = gruppo_di(client);

        padrone_lascia(&g_udp[i].proprietario, &g_udp[i].altri, g);
        if (padroni_vivi(&g_udp[i].proprietario, &g_udp[i].altri)) {
            udp_lettori_togli_gruppo(i, g);
            rispondi_esito(client, 0);
            return;
        }
    }

    g_udp[i].usata = 0;
    udp_coda_vuota(i);
    altri_libera(&g_udp[i].altri);
    g_udp[i].lettori.n = 0;
    rispondi_esito(client, 0);
}

static void udp_invia_su(unsigned int client, const unsigned char *payload,
                         unsigned int len_msg);

/* (voce 101) from a port bound to a card, everything leaves by that card */
static void udp_invia(unsigned int client, const unsigned char *payload,
                      unsigned int len_msg)
{
    if (len_msg >= sizeof(IpUdpInvia)) {
        IpUdpInvia inv;
        int        i;

        memcpy(&inv, payload, sizeof(inv));
        i = udp_cerca_di(inv.porta_locale, gruppo_di(client));
        if (i >= 0 && g_udp[i].iface >= 0 && (unsigned int)g_udp[i].iface < g_ifs_n)
            g_if_forza = (unsigned int)g_udp[i].iface + 1;
    }
    udp_invia_su(client, payload, len_msg);
    g_if_forza = 0;
}

static void udp_invia_su(unsigned int client, const unsigned char *payload,
                         unsigned int len_msg)
{
    IpUdpInvia    inv;
    unsigned int  n;
    unsigned char hop[4];
    VoceArp      *v;
    int           i;

    if (len_msg < sizeof(inv)) { rispondi_esito(client, -EINVAL); return; }
    memcpy(&inv, payload, sizeof(inv));
    n = len_msg - sizeof(inv);

    if (n > UDP_CARICO_MAX) { rispondi_esito(client, -EMSGSIZE); return; }

    i = udp_cerca_di(inv.porta_locale, gruppo_di(client));
    if (i < 0 || !padrone_di(g_udp[i].proprietario, &g_udp[i].altri, gruppo_di(client))) {
        rispondi_esito(client, -EPERM);
        return;
    }
    if_per(inv.ip);           /* its card: e_broadcast and the MAC are its */

    /* A «tutti» non si chiede il MAC: lo si sa. E' il caso del client
     * DHCP, che deve poter parlare prima di avere un indirizzo — se
     * dovesse fare ARP non partirebbe mai. */
    if (e_broadcast(inv.ip)) {
        unsigned char tutti[6];
        int k;

        for (k = 0; k < 6; k++) tutti[k] = 0xFF;
        rispondi_esito(client,
                       udp_manda(tutti, inv.ip, inv.porta_locale,
                                 inv.porta, payload + sizeof(inv), n));
        return;
    }

    if (e_nostro(inv.ip)) {
        rispondi_esito(client, udp_manda(g_mac, inv.ip, inv.porta_locale,
                                         inv.porta, payload + sizeof(inv), n));
        return;
    }

    if (prossimo_salto(inv.ip, hop) != 0) {
        rispondi_esito(client, -ENETUNREACH);
        return;
    }

    v = arp_cerca(hop);
    if (v != NULL) {
        rispondi_esito(client,
                       udp_manda(v->mac, inv.ip, inv.porta_locale,
                                 inv.porta, payload + sizeof(inv), n));
        return;
    }

    /* MAC sconosciuto: si tiene da parte il datagramma e si chiede l'ARP.
     * La risposta al client arriva quando il pacchetto e' davvero partito,
     * o quando si rinuncia — cosi' chi ha chiamato non deve sapere che
     * esiste un ARP di mezzo.
     *
     * ! UNA SOLA OPERAZIONE IN SOSPESO. Se ce n'e' gia' una si rifiuta
     * subito invece di accodare: una coda vorrebbe le sue scadenze, e
     * -EBUSY e' una risposta che il chiamante puo' gestire. */
    if (g_att.stato != ATT_NULLA) { rispondi_esito(client, -EBUSY); return; }

    g_att.operazione      = OP_UDP;
    g_att.client_pid      = client;
    memcpy(g_att.ip, inv.ip, 4);
    memcpy(g_att.hop, hop, 4);
    g_att.udp_porta_dest  = inv.porta;
    g_att.udp_porta_loc   = inv.porta_locale;
    g_att.udp_len         = n;
    if (n) memcpy(g_att.udp_dati, payload + sizeof(inv), n);
    g_att.scadenza        = uptime_ms() + 2000;
    g_att.inizio          = 0;
    g_att.arp_prossimo    = uptime_ms() + ARP_RITENTA_MS;
    g_att.stato           = ATT_ARP;

    arp_chiedi(hop);
}

static void udp_ricevi(unsigned int client, const IpUdpApri *a)
{
    int i = udp_cerca_di(a->porta, gruppo_di(client));

    if (i < 0 || !padrone_di(g_udp[i].proprietario, &g_udp[i].altri, gruppo_di(client))) {
        rispondi_esito(client, -EPERM);
        return;
    }

    /* Non si risponde adesso: si ricorda chi aspetta, e gli si scrive
     * quando arriva un datagramma. Vedi ip_proto.h sul perche' lo stack
     * non spinge mai niente di sua iniziativa. */
    {
        Altri       *l = &g_udp[i].lettori;
        unsigned int a;

        if (udp_coda_dai(i, client) != 0) return;   /* one was already here */
        for (a = 0; a < l->n; a++) if (l->v[a] == client) return;    /* already */
        if (altri_metti(l, client) != 0) rispondi_esito(client, -ENOMEM);
    }
}

/* IP_EREDITA_RITIRA (0.032): the asker received ticket q->pid with recvmsg and
 * takes its place among the owners. ! THE KERNEL SAYS WHO RECEIVED IT, not
 * the message: ticket numbers are easy to guess. */
static void ritira_biglietto(unsigned int cliente, const IpEredita *q)
{
    unsigned int  t = q->pid, g = gruppo_di(cliente), id = q->id;
    unsigned int *primo = NULL;
    Altri        *altri = NULL;
    int           r;

    if (!(t & IP_BIGLIETTO) || biglietto_stato(t & ~IP_BIGLIETTO) != (int)g) {
        rispondi_esito(cliente, -EPERM);
        return;
    }
    if (q->tipo == (IP_EREDITA_TCP | IP_EREDITA_RITIRA)) {
        if (id != 0 && id <= g_tcp_n && g_tcp[id - 1]->stato != S_LIBERA) {
            primo = &g_tcp[id - 1]->proprietario;
            altri = &g_tcp[id - 1]->altri;
        }
    } else if (q->tipo == (IP_EREDITA_UDP | IP_EREDITA_RITIRA)) {
        int i = udp_cerca_di(id, t);

        if (i >= 0) {
            primo = &g_udp[i].proprietario;
            altri = &g_udp[i].altri;
        }
    }
    if (primo == NULL || !padrone_di(*primo, altri, t)) {
        rispondi_esito(cliente, -EBADF);        /* it closed on the way */
        return;
    }
    r = padrone_aggiungi(*primo, altri, g);
    if (r == 0) padrone_lascia(primo, altri, t);
    rispondi_esito(cliente, r);
}

/* IP_MSG_EREDITA (0.021): see ip_proto.h and «MORE THAN ONE OWNER» */
static void eredita(unsigned int cliente, const IpEredita *q)
{
    /* to a ticket (0.032): it is an owner by itself, not a process */
    unsigned int g = (q->pid & IP_BIGLIETTO) ? q->pid : gruppo_di(q->pid);
    int          r = -EINVAL;

    if (q->pid == 0) { rispondi_esito(cliente, -EINVAL); return; }
    if (q->tipo & IP_EREDITA_RITIRA) { ritira_biglietto(cliente, q); return; }
    if (q->tipo == IP_EREDITA_TCP) {
        Conn *c = tcp_da_id(q->id, cliente);

        r = c ? padrone_aggiungi(c->proprietario, &c->altri, g) : -EBADF;
    } else if (q->tipo == IP_EREDITA_UDP) {
        int i = udp_cerca_di(q->id, gruppo_di(cliente));

        if (i < 0 || !padrone_di(g_udp[i].proprietario, &g_udp[i].altri, gruppo_di(cliente)))
            r = -EBADF;
        else
            r = padrone_aggiungi(g_udp[i].proprietario, &g_udp[i].altri, g);
    } else if (q->tipo == IP_EREDITA_INS) {
        int      k;
        Insieme *s = ins_da_id(q->id, cliente, &k);

        r = s ? padrone_aggiungi(s->proprietario, &s->altri, g) : -EBADF;
    }
    rispondi_esito(cliente, r);
}

static void manda_tabella_arp(unsigned int client)
{
    IpArpTabella t;
    unsigned int ora = uptime_ms();
    int i;

    memset(&t, 0, sizeof(t));
    for (i = 0; i < IP_ARP_VOCI; i++) {
        if (!g_arp[i].usata) continue;
        if ((int)(ora - g_arp[i].scadenza) >= 0) continue;
        memcpy(t.voce[t.n].ip, g_arp[i].ip, 4);
        memcpy(t.voce[t.n].mac, g_arp[i].mac, 6);
        t.voce[t.n].scade_fra_ms = g_arp[i].scadenza - ora;
        t.n++;
    }
    ipc_send(client, IP_MSG_ARP_R, &t, sizeof(t));
}

/* =============================================================================
 * Collegamento al driver di scheda
 * ============================================================================= */
/* ! SI ASPETTA LA SCHEDA, e l'attesa e' piu' lunga di quella che la scheda usa
 * per il bus PCI: da quando la rete si accende da [modules] di kernel.cfg,
 * bus, scheda e stack partono INSIEME, e questo e' l'ultimo anello — deve dar
 * tempo ai due che lo precedono di accendersi in fila. Chi lo lancia a mano
 * dopo `netdetect -c` trova il servizio gia' registrato e non aspetta niente.
 *
 * ! WITHOUT A CARD IT STAYS, WITH 127.0.0.1 ONLY (0.014, 25 October 2026):
 * it used to end here, and with it the loopback, which lives in this
 * program; a machine without a network could not reach its own MariaDB
 * (mariadb-svc). g_pid_rete stays 0: frames for elsewhere are dropped, the
 * loopback queue works as always, and a card that arrives later is taken
 * with IP_MSG_LINK like a WiFi radio. */
/* ! TRENTA SECONDI, NON DIECI (8 ottobre 2026): una scheda vera puo' metterci
 * a negoziare il link, e chi aspetta poco lascia la macchina senza rete per
 * un driver che sarebbe arrivato un attimo dopo. Non costa niente a chi e'
 * svelto: l'attesa finisce appena il servizio compare. */
#define ATTESA_SCHEDA_MS  30000

/* The card service ip.drv works on: "rete0" unless -l says otherwise (a
 * machine whose only card is a WiFi radio starts on IP_LINK_WIFI). */
static char g_link[IPC_NAME_LEN] = NET_SERVIZIO_0;

/* every card's receive request in flight (see riarma_ricezione) */
static void if_riarma_tutte(void)
{
    unsigned int k, prima = g_ifi;

    for (k = 0; k < g_ifs_n; k++) { g_ifi = k; riarma_ricezione(); }
    g_ifi = prima;
}

/* (voce 101) the card services that came, and drivers started again: every
 * live reteN (holes up to 16, a dead driver's name) not yet an interface
 * becomes one - asked who it is, its NET_MSG_STATO comes in servi(). */
#define IF_BUCHI      16
#define IF_GIRO_MS    2000
static unsigned int g_if_visto = 0;

static void if_scopri(void)
{
    unsigned int n, buchi = 0, prima = g_ifi;

    for (n = 0; buchi < IF_BUCHI; n++) {
        char nome[IPC_NAME_LEN];
        int  pid, k;

        snprintf(nome, sizeof(nome), "rete%u", n);
        pid = ipc_lookup(nome);
        if (pid <= 0) { buchi++; continue; }
        buchi = 0;
        k = if_da_nome(nome);
        if (k < 0) {
            k = if_nuova(nome);
            if (k < 0) break;
            printf("ip: scheda '%s' aggiunta\n", nome);
        }
        if (g_ifs[k].pid == pid) continue;
        rete_cambiata();
        /* new, or its driver started again: a new receive request */
        g_ifi = (unsigned int)k;
        g_pid_rete      = pid;
        g_ricevi_armato = 0;
        ipc_send((unsigned int)pid, NET_MSG_INFO, NULL, 0);
        riarma_ricezione();
    }
    g_ifi = prima;
    g_if_visto = uptime_ms();
    /* a driver that stopped (or came back under the same pid) */
    for (n = 0; n < g_ifs_n; n++) {
        int viva = g_ifs[n].pid > 0 && pid_vivo((unsigned int)g_ifs[n].pid);

        if (viva != g_ifs[n].era_attiva) { g_ifs[n].era_attiva = viva; rete_cambiata(); }
    }
}

/* IP_MSG_INTERFACCE */
static void manda_interfacce(unsigned int client, const unsigned char *p, unsigned int len)
{
    static IpInterfacce r;
    IpInterfacceChiedi  q;
    unsigned int        i, pred = if_predefinita();

    q.da = 0;
    if (len >= sizeof(q)) memcpy(&q, p, sizeof(q));
    memset(&r, 0, sizeof(r));
    r.totale = g_ifs_n;
    r.da     = q.da;
    for (i = q.da; i < g_ifs_n && r.n < IP_INTERFACCE_PER_MSG; i++) {
        IpInterfaccia *v = &r.v[r.n++];

        strncpy(v->nome, g_ifs[i].nome, sizeof(v->nome) - 1);
        memcpy(v->mac, g_ifs[i].mac, 6);
        v->attiva      = g_ifs[i].pid > 0 && pid_vivo((unsigned int)g_ifs[i].pid);
        v->predefinita = (i == pred);
        v->cfg         = g_ifs[i].cfg;
    }
    r.gen = g_rete_gen;
    ipc_send(client, IP_MSG_INTERFACCE_R, &r, IP_INTERFACCE_TESTA + r.n * sizeof(IpInterfaccia));
}

static int aggancia_driver(void)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    NetStato      s;
    int           tentativi;

    g_pid_rete = ipc_attendi(g_link, ATTESA_SCHEDA_MS);
    if (g_pid_rete <= 0) {
        g_pid_rete = 0;
        printf("ip: nessuna scheda di rete ('%s' non e' attivo): solo 127.0.0.1.\n", g_link);
        printf("    Per la rete:  netdetect -c, poi riavvia ip.drv\n");
        return 0;
    }

    if (ipc_send(g_pid_rete, NET_MSG_INFO, NULL, 0) < 0) return -1;

    for (tentativi = 0; tentativi < 8; tentativi++) {
        if (ipc_recv_timeout(&meta, buf, sizeof(buf), 2000) < 0) return -1;
        if ((int)meta.sender_pid != g_pid_rete) continue;
        if (meta.tipo == NET_MSG_STATO) break;
    }
    if (meta.tipo != NET_MSG_STATO || meta.len < sizeof(s)) {
        printf("ip: il driver di rete non ha detto chi e'.\n");
        return -1;
    }

    memcpy(&s, buf, sizeof(s));
    memcpy(g_mac, s.mac, 6);
    memcpy(g_st.mac, s.mac, 6);
    return 0;
}

/* =============================================================================
 * Ciclo principale
 * ============================================================================= */
static void servi(void)
{
    IpcMessage    meta;
    unsigned char payload[IPC_MSG_MAX_DATA];

    if_scopri();
    if_riarma_tutte();

    for (;;) {
        int r = ipc_recv_timeout(&meta, payload, sizeof(payload), GIRO_MS);
        int k;

        if (r == 0) {
            /* (voce 101) a frame makes its card the current one */
            if ((k = if_da_pid((int)meta.sender_pid)) >= 0) {
                g_ifi = (unsigned int)k;
                if (meta.tipo == NET_MSG_FRAME) {
                    /* Prima si riarma, poi si guarda: vedi il commento di
                     * testa sul perché l'ordine conta. */
                    g_ricevi_armato = 0;
                    riarma_ricezione();
                    g_st.eth_byte_ricevuti += meta.len;
                    g_st.eth_frame_ricevuti++;
                    tratta_frame(payload, meta.len);
                } else if (meta.tipo == NET_MSG_ESITO) {
                    NetEsito e;

                    if (meta.len >= sizeof(e)) {
                        memcpy(&e, payload, sizeof(e));
                        if (e.codice != 0) g_st.scartati++;
                    }
                } else if (meta.tipo == NET_MSG_STATO && meta.len >= sizeof(NetStato)) {
                    /* the answer of a card we have just moved to (IP_MSG_LINK) */
                    NetStato s;

                    memcpy(&s, payload, sizeof(s));
                    if (memcmp(g_mac, s.mac, 6) != 0) {
                        memcpy(g_mac, s.mac, 6);
                        rete_cambiata();
                    }
                    if (g_ifi == 0) memcpy(g_st.mac, s.mac, 6);
                }
            } else {
                switch (meta.tipo) {

                case IP_MSG_LINK: {
                    /* Another card, while running (2026-10-14, @WIFI). The
                     * receive request pending at the old card is withdrawn,
                     * the new one is asked who it is - its answer, the MAC,
                     * arrives in this same loop - and the ARP table, which
                     * described the other network, is emptied. */
                    IpEsito es;
                    char    nome[IPC_NAME_LEN];
                    int     pid;
                    unsigned int k;

                    memset(nome, 0, sizeof(nome));
                    memcpy(nome, payload, meta.len < sizeof(nome) - 1 ? meta.len : sizeof(nome) - 1);
                    pid = ipc_lookup(nome);
                    es.codice = -ENOENT;
                    g_ifi = 0;            /* the card of interface 0 (voce 101) */
                    if (pid > 0) {
                        if (g_ricevi_armato) ipc_send(g_pid_rete, NET_MSG_ANNULLA, NULL, 0);
                        g_ricevi_armato = 0;
                        g_pid_rete = pid;
                        strcpy(g_link, nome);
                        strncpy(g_ifs[0].nome, nome, sizeof(g_ifs[0].nome) - 1);
                        for (k = 0; k < IP_ARP_VOCI; k++) g_arp[k].usata = 0;
                        ipc_send(g_pid_rete, NET_MSG_INFO, NULL, 0);
                        riarma_ricezione();
                        printf("ip: ora sulla scheda '%s'\n", nome);
                        rete_cambiata();
                        es.codice = 0;
                    }
                    ipc_send(meta.sender_pid, IP_MSG_ESITO, &es, sizeof(es));
                    break;
                }

                case IP_MSG_CONFIG: {
                    IpEsito  es;
                    IpConfig c;

                    es.codice = -EINVAL;
                    if (meta.len >= sizeof(c)) {
                        memcpy(&c, payload, sizeof(c));
                        g_ifs[0].cfg = c;     /* interface 0, as always */
                        g_st.cfg = c;
                        rete_cambiata();
                        es.codice = 0;
                    }
                    ipc_send(meta.sender_pid, IP_MSG_ESITO, &es, sizeof(es));
                    break;
                }

                case IP_MSG_CONFIG_IF: {
                    IpEsito    es;
                    IpConfigIf c;
                    int        i;

                    es.codice = -EINVAL;
                    if (meta.len >= sizeof(c)) {
                        memcpy(&c, payload, sizeof(c));
                        c.nome[sizeof(c.nome) - 1] = '\0';
                        if (if_da_nome(c.nome) < 0) if_scopri();
                        i = if_da_nome(c.nome);
                        es.codice = -ENOENT;
                        if (i >= 0) { g_ifs[i].cfg = c.cfg; rete_cambiata(); es.codice = 0; }
                    }
                    ipc_send(meta.sender_pid, IP_MSG_ESITO, &es, sizeof(es));
                    break;
                }

                case IP_MSG_INTERFACCE:
                    if_scopri();
                    manda_interfacce(meta.sender_pid, payload, meta.len);
                    break;

                case IP_MSG_UDP_APRI_IF: {
                    IpUdpApriIf a;
                    int         i;

                    if (meta.len < sizeof(a)) { rispondi_esito(meta.sender_pid, -EINVAL); break; }
                    memcpy(&a, payload, sizeof(a));
                    a.nome[sizeof(a.nome) - 1] = '\0';
                    if (if_da_nome(a.nome) < 0) if_scopri();
                    i = if_da_nome(a.nome);
                    if (i < 0) { rispondi_esito(meta.sender_pid, -ENODEV); break; }
                    udp_apri_su(meta.sender_pid, a.porta, i);
                    break;
                }

                case IP_MSG_STATO:
                    /* the default interface: the one old clients mean */
                    g_st.cfg = g_ifs[if_predefinita()].cfg;
                    memcpy(g_st.mac, g_ifs[if_predefinita()].mac, 6);
                    g_st.tcp_code_grandi = g_tx_grandi;
                    ipc_send(meta.sender_pid, IP_MSG_STATO_R, &g_st, sizeof(g_st));
                    break;

                case IP_MSG_ECHO: {
                    IpEcho e;

                    if (meta.len >= sizeof(e)) {
                        memcpy(&e, payload, sizeof(e));
                        avvia_echo(meta.sender_pid, &e);
                    }
                    break;
                }

                case IP_MSG_ARP: {
                    /* (D20c) with a card's name, that card's table */
                    IpArpChiedi q;
                    int         i = -1;

                    if (meta.len >= sizeof(q)) {
                        memcpy(&q, payload, sizeof(q));
                        q.nome[sizeof(q.nome) - 1] = '\0';
                        i = if_da_nome(q.nome);
                    }
                    g_ifi = i >= 0 ? (unsigned int)i : if_predefinita();
                    manda_tabella_arp(meta.sender_pid);
                    break;
                }

                case IP_MSG_UDP_APRI: {
                    IpUdpApri a;

                    if (meta.len >= sizeof(a)) {
                        memcpy(&a, payload, sizeof(a));
                        udp_apri(meta.sender_pid, &a);
                    } else rispondi_esito(meta.sender_pid, -EINVAL);
                    break;
                }

                case IP_MSG_UDP_CHIUDI: {
                    IpUdpApri a;

                    if (meta.len >= sizeof(a)) {
                        memcpy(&a, payload, sizeof(a));
                        udp_chiudi(meta.sender_pid, &a);
                    } else rispondi_esito(meta.sender_pid, -EINVAL);
                    break;
                }

                case IP_MSG_UDP_INVIA:
                    udp_invia(meta.sender_pid, payload, meta.len);
                    break;

                case IP_MSG_TCP_APRI: {
                    IpTcpApri a;

                    if (meta.len >= sizeof(a)) {
                        memcpy(&a, payload, sizeof(a));
                        tcp_apri(meta.sender_pid, &a);
                    } else rispondi_esito(meta.sender_pid, -EINVAL);
                    break;
                }

                case IP_MSG_TCP_ASCOLTA: {
                    IpTcpAscolta a;

                    if (meta.len >= sizeof(a)) {
                        memcpy(&a, payload, sizeof(a));
                        tcp_ascolta(meta.sender_pid, &a);
                    } else rispondi_esito(meta.sender_pid, -EINVAL);
                    break;
                }

                case IP_MSG_TCP_ACCETTA: {
                    IpTcpAccetta a;

                    if (meta.len >= sizeof(a)) {
                        memcpy(&a, payload, sizeof(a));
                        tcp_accetta(meta.sender_pid, &a);
                    } else rispondi_esito(meta.sender_pid, -EINVAL);
                    break;
                }

                case IP_MSG_TCP_INVIA:
                    tcp_invia(meta.sender_pid, payload, meta.len);
                    break;

                case IP_MSG_TCP_RICEVI:
                case IP_MSG_TCP_CHIUDI:
                case IP_MSG_TCP_SPEGNI:
                case IP_MSG_TCP_MEZZA:
                case IP_MSG_TCP_STATO: {
                    IpTcpRif r;

                    if (meta.len < sizeof(r)) {
                        rispondi_esito(meta.sender_pid, -EINVAL);
                        break;
                    }
                    memcpy(&r, payload, sizeof(r));
                    if (meta.tipo == IP_MSG_TCP_RICEVI)      tcp_ricevi(meta.sender_pid, &r);
                    else if (meta.tipo == IP_MSG_TCP_CHIUDI) tcp_chiudi(meta.sender_pid, &r, 0);
                    else if (meta.tipo == IP_MSG_TCP_SPEGNI) tcp_chiudi(meta.sender_pid, &r, 1);
                    else if (meta.tipo == IP_MSG_TCP_MEZZA)  tcp_mezza(meta.sender_pid, &r);
                    else                                     tcp_info(meta.sender_pid, &r);
                    break;
                }

                case IP_MSG_TCP_ASPETTA:
                    tcp_aspetta(meta.sender_pid, payload, meta.len);
                    break;

                case IP_MSG_INS_CREA:
                    ins_crea(meta.sender_pid);
                    break;

                case IP_MSG_RITIRA:
                    ritira(meta.sender_pid);
                    break;

                case IP_MSG_INS_CTL:
                case IP_MSG_INS_ATTENDI:
                case IP_MSG_INS_SVEGLIA:
                case IP_MSG_INS_CHIUDI: {
                    unsigned char q[sizeof(IpInsCtl)];

                    memset(q, 0, sizeof(q));
                    memcpy(q, payload, meta.len < sizeof(q) ? meta.len : sizeof(q));
                    if (meta.len < sizeof(IpInsRif)) {
                        rispondi_esito(meta.sender_pid, -EINVAL);
                    } else if (meta.tipo == IP_MSG_INS_CTL) {
                        ins_ctl(meta.sender_pid, (const IpInsCtl *)q);
                    } else if (meta.tipo == IP_MSG_INS_ATTENDI) {
                        ins_attendi(meta.sender_pid, (const IpInsAttendi *)q);
                    } else {
                        ins_sveglia_chiudi(meta.sender_pid, (const IpInsRif *)q,
                                           meta.tipo == IP_MSG_INS_CHIUDI);
                    }
                    break;
                }

                case IP_MSG_TCP_TABELLA: {
                    IpTcpChiediTabella q;

                    memset(&q, 0, sizeof(q));
                    if (meta.len >= sizeof(q)) memcpy(&q, payload, sizeof(q));
                    tcp_tabella(meta.sender_pid, &q);
                    break;
                }

                case IP_MSG_EREDITA: {
                    IpEredita q;

                    if (meta.len >= sizeof(q)) {
                        memcpy(&q, payload, sizeof(q));
                        eredita(meta.sender_pid, &q);
                    } else rispondi_esito(meta.sender_pid, -EINVAL);
                    break;
                }

                case IP_MSG_UDP_RICEVI: {
                    IpUdpApri a;

                    if (meta.len >= sizeof(a)) {
                        memcpy(&a, payload, sizeof(a));
                        udp_ricevi(meta.sender_pid, &a);
                    } else rispondi_esito(meta.sender_pid, -EINVAL);
                    break;
                }

                default: {
                    IpEsito es;

                    es.codice = -EINVAL;
                    ipc_send(meta.sender_pid, IP_MSG_ESITO, &es, sizeof(es));
                    break;
                }
                }
            }
        }

        /* what this message sent to this machine (see g_loop) */
        loop_svuota();

        controlla_scadenze();

        /* Se per qualsiasi motivo la richiesta di ricezione non è in volo
         * — il driver era occupato, l'invio è fallito — si riprova. Senza,
         * una singola ipc_send fallita spegnerebbe la ricezione per
         * sempre. (voce 101) Per ogni scheda, e ogni tanto si guarda se
         * ne sono arrivate altre. */
        if (uptime_ms() - g_if_visto >= IF_GIRO_MS) if_scopri();
        if_riarma_tutte();
    }
}

/* =============================================================================
 * main
 * ============================================================================= */
static int leggi_ip(const char *s, unsigned char *out)
{
    int i, v, cifre;

    for (i = 0; i < 4; i++) {
        v = 0; cifre = 0;
        while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; cifre++; }
        if (cifre == 0 || v > 255) return 0;
        out[i] = (unsigned char)v;
        if (i < 3) { if (*s != '.') return 0; s++; }
    }
    return (*s == '\0');
}

static void stampa_ip(const unsigned char *p)
{
    printf("%u.%u.%u.%u", p[0], p[1], p[2], p[3]);
}

static void stampa_config(void)
{
    if (ip_nullo(g_cfg.ip)) {
        /* ! SENZA INDIRIZZO NON SI STAMPANO MASCHERA E GATEWAY (8 ottobre
         * 2026). All'avvio questa riga esce un attimo prima che dhcp chieda
         * l'indirizzo, e «gateway nessuno» restava sullo schermo a far
         * credere che la rete non andasse quando andava: chi ha la macchina
         * davanti l'ha chiesto. Quel che vale adesso lo dice `ipcfg`. */
        printf("ip: stack pronto, MAC %02x:%02x:%02x:%02x:%02x:%02x, ancora senza "
               "indirizzo:\n", g_mac[0], g_mac[1], g_mac[2], g_mac[3], g_mac[4], g_mac[5]);
        printf("    lo chiede  dhcp  (o si da' a mano:  ip.drv -a IND)\n");
        return;
    } else {
        printf("ip: indirizzo  "); stampa_ip(g_cfg.ip);      printf("\n");
    }
    printf("    maschera   "); stampa_ip(g_cfg.maschera); printf("\n");
    printf("    gateway    ");
    if (ip_nullo(g_cfg.gateway)) printf("nessuno\n");
    else { stampa_ip(g_cfg.gateway); printf("\n"); }
    printf("    MAC        %02x:%02x:%02x:%02x:%02x:%02x\n",
           g_mac[0], g_mac[1], g_mac[2], g_mac[3], g_mac[4], g_mac[5]);
}

/* How many TCP connections (and poll/epoll sets) this stack takes: `-t N`,
 * else `tcpmax` of kernel.cfg (SYS_GETENV hands out the kernel's options),
 * else one per 32 KB of RAM (0.017: the user's choice, no number in the
 * code). Never below the 4096 of 0.016. */
static void tcp_limiti(unsigned int da_riga)
{
    const char *v = getenv("tcpmax");
    long        pagine;

    pagine = sysconf(_SC_PHYS_PAGES);
    if (pagine > 0 && (unsigned long)pagine / 16ul * 4096ul / TCP_RX_MAX > 256ul)
        g_rx_grandi_max = (unsigned int)((unsigned long)pagine / 16ul * 4096ul / TCP_RX_MAX);
    /* the large send queues (0.024): the same sixteenth, on their own count */
    if (pagine > 0 && (unsigned long)pagine / 16ul * 4096ul / TCP_TX_MAX > 256ul)
        g_tx_grandi_max = (unsigned int)((unsigned long)pagine / 16ul * 4096ul / TCP_TX_MAX);
    if (da_riga != 0) { g_tcp_max = da_riga; return; }
    if (v != NULL && v[0] >= '1' && v[0] <= '9') { g_tcp_max = (unsigned int)atoi(v); return; }
    g_tcp_max = pagine > 0 ? (unsigned int)((unsigned long)pagine / 8ul) : IP_TCP_CONNESSIONI;
    if (g_tcp_max < IP_TCP_CONNESSIONI) g_tcp_max = IP_TCP_CONNESSIONI;
}

static void uso(void)
{
    printf("uso: ip.drv [-a IND] [-m MASCHERA] [-g GATEWAY]\n");
    printf("     ip.drv -s        stampa la configurazione ed esce\n");
    printf("     ip.drv -i        dice se serve su questa macchina ed esce\n");
    printf("     ip.drv -l NOME   parte sulla scheda NOME invece che su rete0\n");
    printf("                      (una radio WiFi: wifi0)\n\n");
    printf("     ip.drv -q        i valori della rete 'user' di QEMU\n");
    printf("     ip.drv -w KB     la finestra di ricezione di TCP (4..63, di serie 63):\n");
    printf("                      piu' piccola per poca memoria o una scheda lenta\n");
    printf("     ip.drv -W KB     la coda d'invio di TCP (4..63, di serie 63; 4 =\n");
    printf("                      come fino alla 0.023)\n");
    printf("     ip.drv -t N      quante connessioni TCP al massimo (di serie tcpmax\n");
    printf("                      di kernel.cfg, o una ogni 32 KB di RAM)\n\n");
    printf("! SENZA ARGOMENTI NON HA INDIRIZZO, ed e' apposta: glielo da'\n");
    printf("  /bin/dhcp, oppure -a. Un indirizzo predefinito che non\n");
    printf("  appartiene alla rete a cui si e' attaccati sembra una\n");
    printf("  configurazione riuscita, e manda a cercare il guasto altrove.\n");
    printf("  -install    dice chi lo accende all'avvio\n");
}

int main(int argc, char **argv)
{
    int solo_stato = 0, i, rc;
    unsigned int tcp_riga = 0;

    /* ! NESSUN INDIRIZZO FINCHE' NON LO DA' QUALCUNO, e questo e' cambiato
     * l'11 settembre 2026 dopo una prova su una macchina vera.
     *
     * Fino a qui i valori predefiniti erano 10.0.2.15 / gw 10.0.2.2, cioe' la
     * rete «user» di QEMU, e il commento diceva che erano «gli unici indirizzi
     * utilizzabili finche' non c'e' un client DHCP». Era vero quando e' stato
     * scritto; poi /bin/dhcp e' arrivato, e quella riga e' diventata dannosa.
     *
     * Su un portatile attaccato a una rete 192.168.0.x, ip.drv stampava
     * «indirizzo 10.0.2.15» all'avvio — un indirizzo di un'altra rete, che
     * pero' SEMBRA una configurazione riuscita. Se poi il DHCP non risponde,
     * chi guarda vede un indirizzo e crede che la rete sia a posto: cerca il
     * guasto ovunque tranne che nell'unico posto dove sta.
     *
     * Uno stack senza indirizzo lo dice. E' scomodo e vero, che e' meglio di
     * comodo e falso. `-q` rimette i valori di QEMU per chi lavora senza un
     * server DHCP. */
    /* interface 0 before anything says g_cfg (voce 101) */
    if (if_nuova(NET_SERVIZIO_0) < 0) { printf("ip: niente memoria\n"); return 1; }
    g_ifi = 0;
    memset(g_cfg.ip, 0, 4);
    g_cfg.maschera[0] = 255; g_cfg.maschera[1] = 255;
    g_cfg.maschera[2] = 255; g_cfg.maschera[3] = 0;

    /* ! E NEMMENO IL GATEWAY, per la stessa ragione dell'indirizzo. Un
     * gateway di un'altra rete e' peggio di nessun gateway: nessuno vuol dire
     * «esce solo in locale», che e' vero e si vede; uno sbagliato vuol dire
     * pacchetti mandati a un indirizzo che nessuno ascolta, e sembra che sia
     * la rete a non funzionare. */
    memset(g_cfg.gateway, 0, 4);

    /* voce 24: nothing to install, says who starts it */
    if (argc == 2 && (strcmp(argv[1], "-install") == 0 || strcmp(argv[1], "-remove") == 0))
        return driver_chi_accende("ip.drv", "lo accende la catena della rete in /boot/avvio.sh (hwconfig); si installa la scheda, per esempio `e1000.drv -install`");

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-i") == 0) {
            /* La convenzione comune a tutti i driver: sonda, dice cosa ha
             * trovato ed esce con 0 se si applica a questa macchina.
             *
             * ! SI RISPONDE PRIMA DI aggancia_driver(), e la risposta e'
             * sempre si'. Questo non e' un driver di periferica: e' lo
             * stack IP, software puro, che sta sopra QUALUNQUE scheda si
             * riesca ad accendere. Legarne la presenza a una scheda gia'
             * attiva darebbe sempre «no» — al momento della sonda nessun
             * driver di rete e' ancora partito — e su ogni macchina si
             * finirebbe con le schede installate e lo stack no. */
            printf("ip: stack TCP/IP, ICMP e UDP - software, nessuna "
                   "periferica propria\n");
            printf("    Si applica ovunque ci sia una scheda di rete.\n");
            return 0;
        }
        if (strcmp(argv[i], "-q") == 0) {
            /* La rete «user» di QEMU: 10.0.2.15, gateway 10.0.2.2. Serve a
             * chi prova senza un server DHCP, ed e' una richiesta esplicita
             * invece di un valore che compare da solo. */
            g_cfg.ip[0] = 10; g_cfg.ip[1] = 0; g_cfg.ip[2] = 2; g_cfg.ip[3] = 15;
            g_cfg.gateway[0] = 10; g_cfg.gateway[1] = 0;
            g_cfg.gateway[2] = 2;  g_cfg.gateway[3] = 2;
            continue;
        }
        if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) {
            /* start on another card service (a WiFi link: IP_LINK_WIFI) */
            strncpy(g_link, argv[++i], sizeof(g_link) - 1);
            continue;
        }
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            int n = atoi(argv[++i]);

            if (n > 0) tcp_riga = (unsigned int)n;
            continue;
        }
        if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) {
            /* la finestra di ricezione di TCP, in KB: vedi TCP_RX_MAX */
            int kb = atoi(argv[++i]);

            if (kb < 4) kb = 4;
            g_rx_dim = (unsigned int)kb * 1024u;
            if (g_rx_dim > TCP_RX_MAX) g_rx_dim = TCP_RX_MAX;
        } else if (strcmp(argv[i], "-W") == 0 && i + 1 < argc) {
            /* the send queue of TCP, in KB (0.024): see TCP_TX_MAX; 4 = as
             * up to 0.023, never a large one */
            int kb = atoi(argv[++i]);

            if (kb < 4) kb = 4;
            g_tx_dim = (unsigned int)kb * 1024u;
            if (g_tx_dim > TCP_TX_MAX) g_tx_dim = TCP_TX_MAX;
        } else if (strcmp(argv[i], "-s") == 0) solo_stato = 1;
        else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (!leggi_ip(argv[++i], g_cfg.ip)) { uso(); return 1; }
        } else if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) {
            if (!leggi_ip(argv[++i], g_cfg.maschera)) { uso(); return 1; }
        } else if (strcmp(argv[i], "-g") == 0 && i + 1 < argc) {
            if (!leggi_ip(argv[++i], g_cfg.gateway)) { uso(); return 1; }
        } else { uso(); return 1; }
    }

    strncpy(g_ifs[0].nome, g_link, sizeof(g_ifs[0].nome) - 1);   /* -l */
    g_ifi = 0;
    if (aggancia_driver() != 0) return 1;

    /* L'identificatore delle nostre richieste echo: il PID. Deve solo
     * distinguere le nostre risposte da quelle di altri sulla stessa
     * rete, e il PID è un numero che nessun altro processo ha. */
    g_id_icmp = (unsigned int)getpid() & 0xFFFF;

    g_st.cfg = g_cfg;

    tcp_limiti(tcp_riga);
    if (solo_stato) { stampa_config(); return 0; }

    rc = ipc_register(IP_SERVIZIO);
    if (rc < 0) {
        printf("ip: ipc_register('%s') fallita (%d) - esco\n", IP_SERVIZIO, rc);
        return 1;
    }

    stampa_config();
    printf("ip: servizio '%s' attivo\n", IP_SERVIZIO);

    servi();
    return 0;
}
