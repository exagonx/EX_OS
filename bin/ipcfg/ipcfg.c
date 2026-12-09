/* =============================================================================
 * bin/ipcfg/ipcfg.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Mostra e cambia la configurazione dello stack IP.
 *
 *   ipcfg                                        indirizzo e contatori
 *   ipcfg -a 192.168.1.10 -m 255.255.255.0 -g 192.168.1.1
 *   ipcfg -r                                     tabella ARP
 *   ipcfg -tcp                                   le connessioni TCP
 *
 * -----------------------------------------------------------------------------
 * PERCHE' I CONTATORI SONO LA META' DEL PROGRAMMA
 *
 * Quando la rete non va, la domanda vera non è «va o non va»: è dove si
 * ferma. I contatori dello stack la separano in pezzi che si possono
 * guardare uno per uno.
 *
 *   ip ricevuti a zero          nessun pacchetto arriva: guarda il driver
 *                               (`nettest -c` dice se la SCHEDA ha ricevuto)
 *   scartati che salgono        arrivano pacchetti ma non per noi:
 *                               l'indirizzo configurato è sbagliato
 *   somme errate che salgono    i byte arrivano corrotti, oppure la nostra
 *                               somma di controllo ha un difetto
 *   frammenti che salgono       qualcuno manda pacchetti più grandi della
 *                               nostra MTU: non li riassembliamo
 *   risposte ARP date > 0       qualcuno ci cerca e noi rispondiamo:
 *                               metà del cammino funziona di sicuro
 *
 * Senza questi numeri ogni guasto di rete diventa una serie di tentativi.
 * ============================================================================= */

#include "libc.h"
#include "ip_proto.h"
#include "dns.h"
#include "rete.h"

/* +0.001 a ogni modifica: `ipcfg -version` la stampa. Vedi EX_VERSIONE in libc.h. */
EX_VERSIONE("ipcfg", "0.009");   /* 0.009: every card, -s (voce 101) */

static int pid_ip = 0;

/* A request to ip.drv. When its mailbox stays full (many connections at
 * once) the kernel gives up after about 10 s: say so instead of exiting
 * without a word. */
static int manda(unsigned int tipo, const void *dati, unsigned int len)
{
    if (ipc_send(pid_ip, tipo, dati, len) >= 0) return 0;
    printf("ipcfg: ip.drv non accetta la richiesta (casella piena?).\n");
    return -1;
}

static void stampa_ip(const unsigned char *p)
{
    printf("%u.%u.%u.%u", p[0], p[1], p[2], p[3]);
}

static int attendi(unsigned int tipo, unsigned char *buf, unsigned int *len)
{
    IpcMessage meta;
    int        i;

    for (i = 0; i < 16; i++) {
        if (ipc_recv_timeout(&meta, buf, IPC_MSG_MAX_DATA, 2000) < 0) return -1;
        if ((int)meta.sender_pid != pid_ip) continue;
        if (meta.tipo != tipo) continue;
        if (len) *len = meta.len;
        return 0;
    }
    return -1;
}

/* (voce 101) one page of the interfaces from `da`; -1 when the stack does
 * not know the message (ip.drv before 0.031 answers ESITO) */
static int leggi_interfacce(unsigned int da, IpInterfacce *out)
{
    static unsigned char buf[IPC_MSG_MAX_DATA];
    IpInterfacceChiedi   q;
    IpcMessage           meta;
    int                  i;

    q.da = da;
    if (manda(IP_MSG_INTERFACCE, &q, sizeof(q)) < 0) return -1;
    for (i = 0; i < 16; i++) {
        if (ipc_recv_timeout(&meta, buf, IPC_MSG_MAX_DATA, 2000) < 0) return -1;
        if ((int)meta.sender_pid != pid_ip) continue;
        if (meta.tipo == IP_MSG_ESITO) return -1;
        if (meta.tipo != IP_MSG_INTERFACCE_R || meta.len < IP_INTERFACCE_TESTA) continue;
        memset(out, 0, sizeof(*out));
        memcpy(out, buf, meta.len < sizeof(*out) ? meta.len : sizeof(*out));
        return 0;
    }
    return -1;
}

/* the interface nome: 0 and its data, -1 */
static int trova_interfaccia(const char *nome, IpInterfaccia *v)
{
    static IpInterfacce l;
    unsigned int        da = 0, k;

    for (;;) {
        if (leggi_interfacce(da, &l) != 0) return -1;
        for (k = 0; k < l.n; k++)
            if (strncmp(l.v[k].nome, nome, IP_NOME_IF) == 0) { *v = l.v[k]; return 0; }
        if (l.n == 0 || l.da + l.n >= l.totale) return -1;
        da = l.da + l.n;
    }
}

/* every card, when there is more than one */
static void mostra_interfacce(void)
{
    static IpInterfacce l;
    unsigned int        da = 0, k;

    for (;;) {
        if (leggi_interfacce(da, &l) != 0) return;
        if (da == 0) {
            if (l.totale < 2) return;
            printf("schede      (-s SCHEDA per cambiarne una)\n");
        }
        for (k = 0; k < l.n; k++) {
            const IpInterfaccia *v = &l.v[k];

            printf("  %-8s %02x:%02x:%02x:%02x:%02x:%02x  ", v->nome,
                   v->mac[0], v->mac[1], v->mac[2], v->mac[3], v->mac[4], v->mac[5]);
            if ((v->cfg.ip[0] | v->cfg.ip[1] | v->cfg.ip[2] | v->cfg.ip[3]) == 0)
                printf("senza indirizzo");
            else {
                stampa_ip(v->cfg.ip); printf("/"); stampa_ip(v->cfg.maschera);
                if (v->cfg.gateway[0] | v->cfg.gateway[1] | v->cfg.gateway[2] | v->cfg.gateway[3]) {
                    printf(" gw "); stampa_ip(v->cfg.gateway);
                }
            }
            if (!v->attiva) printf("  (driver fermo)");
            if (v->predefinita) printf("  (predefinita)");
            printf("\n");
        }
        if (l.n == 0 || l.da + l.n >= l.totale) break;
        da = l.da + l.n;
    }
    printf("\n");
}

static int mostra_stato(void)
{
    unsigned char buf[IPC_MSG_MAX_DATA];
    unsigned int  len;
    IpStato       s;

    if (manda(IP_MSG_STATO, NULL, 0) < 0) return 1;
    if (attendi(IP_MSG_STATO_R, buf, &len) != 0 || len < IP_STATO_MIN) {
        printf("ipcfg: lo stack non risponde.\n");
        return 1;
    }
    IP_STATO_COPIA(&s, buf, len);

    printf("indirizzo   "); stampa_ip(s.cfg.ip);       printf("\n");
    printf("maschera    "); stampa_ip(s.cfg.maschera); printf("\n");
    printf("gateway     ");
    if ((s.cfg.gateway[0] | s.cfg.gateway[1] |
         s.cfg.gateway[2] | s.cfg.gateway[3]) == 0) printf("nessuno\n");
    else { stampa_ip(s.cfg.gateway); printf("\n"); }
    printf("DNS         ");
    if ((s.cfg.dns[0] | s.cfg.dns[1] | s.cfg.dns[2] | s.cfg.dns[3]) == 0)
        printf("nessuno\n");
    else { stampa_ip(s.cfg.dns); printf("\n"); }
    printf("MAC         %02x:%02x:%02x:%02x:%02x:%02x\n\n",
           s.mac[0], s.mac[1], s.mac[2], s.mac[3], s.mac[4], s.mac[5]);
    mostra_interfacce();

    printf("IP inviati        %u\n", s.ip_inviati);
    printf("IP ricevuti       %u\n", s.ip_ricevuti);
    printf("scartati          %u\n", s.scartati);
    printf("somme errate      %u\n", s.checksum_errati);
    printf("frammenti         %u\n", s.frammenti);
    printf("ARP chiesti       %u\n", s.arp_richieste_inviate);
    printf("ARP risposti      %u\n", s.arp_risposte_date);
    printf("echo serviti      %u\n", s.echo_serviti);
    printf("UDP inviati       %u\n", s.udp_inviati);
    printf("UDP ricevuti      %u\n", s.udp_ricevuti);
    printf("UDP senza porta   %u\n", s.udp_senza_porta);

    /* I tre di TCP dicono se la finestra di ricezione basta. «riaperture» sono
     * gli ACK vuoti mandati per dire «adesso c'e' posto»; «finestra a zero» e'
     * quante volte il mittente si e' dovuto fermare del tutto. Vedi
     * @DIF-TCPBUF in in_lavorazione.txt. */
    printf("TCP letti          %u byte\n", s.tcp_byte_letti);
    printf("TCP riaperture     %u\n", s.tcp_riaperture);
    printf("TCP finestra a 0   %u\n", s.tcp_fin_zero);
    printf("TCP fuori sequenza %u\n", s.tcp_fuori_seq);
    printf("TCP buffer pieno   %u\n", s.tcp_pieno);
    /* sending (ip.drv 0.024): see IpStato */
    printf("TCP rimandati      %u subito, %u a tempo scaduto\n",
           s.tcp_rit_veloci, s.tcp_scadenze);
    printf("TCP code grandi    %u\n", s.tcp_code_grandi);
    /* ip.drv 0.029: zero with honest traffic (debug/bug_IP001) */
    printf("TCP fuori finestra %u (RST ignorati %u, challenge ACK %u)\n",
           s.tcp_fuori_fin, s.tcp_rst_ignorati, s.tcp_challenge);
    /* ip.drv 0.030: what went through the card */
    if (len >= sizeof(s))
        printf("scheda             %llu byte in %llu frame inviati, %llu byte in %llu ricevuti\n",
               s.eth_byte_inviati, s.eth_frame_inviati, s.eth_byte_ricevuti, s.eth_frame_ricevuti);
    return 0;
}

static int mostra_arp(void)
{
    unsigned char buf[IPC_MSG_MAX_DATA];
    unsigned int  len, i;
    IpArpTabella  t;

    if (manda(IP_MSG_ARP, NULL, 0) < 0) return 1;
    if (attendi(IP_MSG_ARP_R, buf, &len) != 0 || len < sizeof(t)) {
        printf("ipcfg: lo stack non risponde.\n");
        return 1;
    }
    memcpy(&t, buf, sizeof(t));

    if (t.n == 0) {
        printf("tabella ARP vuota.\n");
        printf("Si riempie da sola: ogni frame ARP che passa insegna un\n");
        printf("indirizzo, anche le richieste altrui.\n");
        return 0;
    }

    printf("%-16s %-18s scade fra\n", "indirizzo", "MAC");
    for (i = 0; i < t.n; i++) {
        char riga[20];

        sprintf(riga, "%u.%u.%u.%u", t.voce[i].ip[0], t.voce[i].ip[1],
                t.voce[i].ip[2], t.voce[i].ip[3]);
        printf("%-16s %02x:%02x:%02x:%02x:%02x:%02x  %u s\n", riga,
               t.voce[i].mac[0], t.voce[i].mac[1], t.voce[i].mac[2],
               t.voce[i].mac[3], t.voce[i].mac[4], t.voce[i].mac[5],
               t.voce[i].scade_fra_ms / 1000);
    }
    return 0;
}

/* -tcp: every busy slot of ip.drv's TCP table (26 October 2026, the MariaDB
 * stress test: with the table full no SYN got in, and nothing showed what
 * was filling it). The states are ip.drv's own, more than a program sees. */
static int mostra_tcp(void)
{
    static const char *nomi[] = { "libera", "syn-inv", "aperta", "fin-mio",
                                  "fin-suo", "ult-ack", "morta", "ascolta",
                                  "syn-ric" };
    static unsigned char buf[IPC_MSG_MAX_DATA];
    IpTcpChiediTabella q;
    IpTcpTabella      *t = (IpTcpTabella *)buf;
    unsigned int       len, i, righe = 0, occupati = 0, totale = 0;

    q.da = 0;
    do {
        if (manda(IP_MSG_TCP_TABELLA, &q, sizeof(q)) < 0) return 1;
        if (attendi(IP_MSG_TCP_TABELLA_R, buf, &len) != 0 ||
            len < sizeof(*t) - sizeof(t->riga)) {
            printf("ipcfg: lo stack non risponde (ip.drv prima della 0.015?).\n");
            return 1;
        }
        if (righe == 0) {
            totale = t->totale; occupati = t->occupati;
            printf(" id %-8s %5s  %-21s %8s %6s %6s\n",
                   "stato", "porta", "dall'altra parte", "gruppo", "rx", "tx");
        }
        for (i = 0; i < t->n; i++) {
            const IpTcpRiga *r = &t->riga[i];
            char altro[24];

            if (r->stato == IP_TCPS_ASCOLTA) strcpy(altro, "-");
            else sprintf(altro, "%u.%u.%u.%u:%u", r->ip[0], r->ip[1], r->ip[2],
                         r->ip[3], r->porta_rem);
            printf("%3u %-8s %5u  %-21s %8u %6u %6u%s\n", r->id,
                   r->stato < sizeof(nomi) / sizeof(nomi[0]) ? nomi[r->stato] : "?",
                   r->porta_loc, altro, r->proprietario, r->rx, r->tx,
                   (r->segni & 1) ? "  chiusa dal programma" : "");
            righe++;
        }
        q.da = t->prossimo;
    } while (q.da != 0);
    printf("%u slot occupati su %u.\n", occupati, totale);
    return 0;
}

int main(int argc, char **argv)
{
    unsigned char buf[IPC_MSG_MAX_DATA];
    unsigned int  len;
    IpConfig      c;
    IpStato       s;
    IpEsito       e;
    int           i, cambia = 0;
    const char   *scheda = NULL;      /* -s: one card (voce 101) */

    pid_ip = rete_richiedi(IP_SERVIZIO);
    if (pid_ip <= 0) return 1;

    if (argc == 1) return mostra_stato();
    if (argc == 2 && strcmp(argv[1], "-r") == 0) return mostra_arp();
    if (argc == 2 && strcmp(argv[1], "-tcp") == 0) return mostra_tcp();

    /* -l: lo stack su un'altra scheda (21 ottobre 2026). Lo faceva solo
     * wifid, e solo quando la radio cade: con la WiFi agganciata il cavo non
     * si poteva piu' usare ne' provare. L'indirizzo resta quello che era: se
     * sulla nuova rete ne serve un altro, dhcp o -a. */
    if (argc == 3 && strcmp(argv[1], "-l") == 0) {
        if (manda(IP_MSG_LINK, argv[2], (unsigned int)strlen(argv[2]) + 1) < 0) return 1;
        if (attendi(IP_MSG_ESITO, buf, &len) != 0 || len < sizeof(e)) {
            printf("ipcfg: lo stack non ha confermato.\n");
            return 1;
        }
        memcpy(&e, buf, sizeof(e));
        if (e.codice != 0) {
            printf("ipcfg: '%s' rifiutata (%d): il servizio c'e'?\n", argv[2], e.codice);
            return 1;
        }
        printf("ipcfg: lo stack ora usa '%s'\n", argv[2]);
        return 0;
    }

    /* Si parte dalla configurazione ATTUALE e si cambiano solo i campi
     * indicati: `ipcfg -g 1.2.3.4` non deve azzerare l'indirizzo solo
     * perché non è stato ripetuto sulla riga di comando. */
    if (manda(IP_MSG_STATO, NULL, 0) < 0) return 1;
    if (attendi(IP_MSG_STATO_R, buf, &len) != 0 || len < IP_STATO_MIN) {
        printf("ipcfg: lo stack non risponde.\n");
        return 1;
    }
    IP_STATO_COPIA(&s, buf, len);
    c = s.cfg;

    for (i = 1; i + 1 < argc; i++)
        if (strcmp(argv[i], "-s") == 0) scheda = argv[i + 1];
    if (scheda) {
        IpInterfaccia v;

        if (trova_interfaccia(scheda, &v) != 0) {
            printf("ipcfg: la scheda '%s' non c'e' (ipcfg le elenca).\n", scheda);
            return 1;
        }
        c = v.cfg;
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            i++;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (!ip_da_stringa(argv[++i], c.ip)) goto malformato;
            cambia = 1;
        } else if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) {
            if (!ip_da_stringa(argv[++i], c.maschera)) goto malformato;
            cambia = 1;
        } else if (strcmp(argv[i], "-g") == 0 && i + 1 < argc) {
            if (!ip_da_stringa(argv[++i], c.gateway)) goto malformato;
            cambia = 1;
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            /* the DNS server by hand: with a static address only DHCP set it */
            if (!ip_da_stringa(argv[++i], c.dns)) goto malformato;
            cambia = 1;
        } else {
            printf("uso: ipcfg                     indirizzo e contatori\n");
            printf("     ipcfg -a IND [-m MASC] [-g GW] [-d DNS]   cambia la configurazione\n");
            printf("     ipcfg -s SCHEDA -a IND ...   quella di una scheda (rete1...)\n");
            printf("     ipcfg -r                  tabella ARP\n");
            printf("     ipcfg -tcp                le connessioni TCP\n");
            printf("     ipcfg -l SCHEDA           lo stack su un'altra scheda (rete0, wifi0)\n");
            return 1;
        }
    }

    if (!cambia) return mostra_stato();

    if (scheda) {
        IpConfigIf ci;

        memset(&ci, 0, sizeof(ci));
        strncpy(ci.nome, scheda, sizeof(ci.nome) - 1);
        ci.cfg = c;
        if (manda(IP_MSG_CONFIG_IF, &ci, sizeof(ci)) < 0) return 1;
    } else if (manda(IP_MSG_CONFIG, &c, sizeof(c)) < 0) return 1;
    if (attendi(IP_MSG_ESITO, buf, &len) != 0 || len < sizeof(e)) {
        printf("ipcfg: lo stack non ha confermato.\n");
        return 1;
    }
    memcpy(&e, buf, sizeof(e));
    if (e.codice != 0) {
        printf("ipcfg: rifiutata (%d)\n", e.codice);
        return 1;
    }

    return mostra_stato();

malformato:
    printf("ipcfg: '%s' non e' un indirizzo IPv4.\n", argv[i]);
    return 1;
}
