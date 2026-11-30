/* =============================================================================
 * tools/prove/resolvprova.c - res_query and its family (30 November 2026)
 *
 *     resolvprova [dominio]          (default gmail.com)
 *
 * The way Thunderbird's DNS worker uses them: dlopen("libresolv.so.2"),
 * dlsym res_query, dn_expand, dn_skipname, ns_get16 - then the MX records
 * of the domain read out of the answer. Then the same functions called
 * directly, a name that does not exist (h_errno 1, HOST_NOT_FOUND), the TXT
 * and SRV records, dn_comp and dn_expand back. Lines for the test script:
 *   RES OK <what> ...    RES NO <what> ...
 * ============================================================================= */
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>
#include <netdb.h>
#include <resolv.h>
#include <arpa/nameser.h>

typedef int (*f_query)(const char *, int, int, unsigned char *, int);
typedef int (*f_expand)(const unsigned char *, const unsigned char *, const unsigned char *, char *, int);
typedef int (*f_skip)(const unsigned char *, const unsigned char *);
typedef unsigned int (*f_get16)(const unsigned char *);

static int esito = 0;
#define SI(...) do { printf("RES OK "); printf(__VA_ARGS__); printf("\n"); } while (0)
#define NO(...) do { printf("RES NO "); printf(__VA_ARGS__); printf("\n"); esito = 1; } while (0)

/* the records of type `tipo` in the answer: count them, print MX/SRV/TXT */
static int leggi(const unsigned char *a, int n, int tipo, f_expand espandi, f_skip salta, f_get16 g16)
{
    const unsigned char *p = a + NS_HFIXEDSZ, *fine = a + n;
    int qd = (int)g16(a + 4), an = (int)g16(a + 6), i, trovati = 0;
    char nome[NS_MAXDNAME];

    for (i = 0; i < qd; i++) {
        int l = salta(p, fine);
        if (l < 0) return -1;
        p += l + NS_QFIXEDSZ;
    }
    for (i = 0; i < an && p < fine; i++) {
        int l = salta(p, fine), t, rl;
        if (l < 0) return -1;
        p += l;
        if (p + NS_RRFIXEDSZ > fine) return -1;
        t = (int)g16(p); rl = (int)g16(p + 8);
        p += NS_RRFIXEDSZ;
        if (p + rl > fine) return -1;
        if (t == tipo && tipo == ns_t_mx && espandi(a, fine, p + 2, nome, sizeof(nome)) > 0) {
            printf("    MX %u %s\n", g16(p), nome); trovati++;
        } else if (t == tipo && tipo == ns_t_srv && espandi(a, fine, p + 6, nome, sizeof(nome)) > 0) {
            printf("    SRV %u %u %u %s\n", g16(p), g16(p + 2), g16(p + 4), nome); trovati++;
        } else if (t == tipo && tipo == ns_t_txt && rl > 0) {
            printf("    TXT %.*s\n", p[0] < rl ? p[0] : rl - 1, (const char *)p + 1); trovati++;
        }
        p += rl;
    }
    return trovati;
}

int main(int argc, char **argv)
{
    const char   *dom = argc > 1 ? argv[1] : "gmail.com";
    unsigned char a[NS_MAXMSG > 65535 ? 65535 : NS_MAXMSG];
    void         *h;
    f_query       q;
    f_expand      e;
    f_skip        s;
    f_get16       g;
    int           n, k;

    /* 1. Thunderbird's way */
    h = dlopen("libresolv.so.2", RTLD_NOW);
    if (!h) { NO("dlopen libresolv.so.2: %s", dlerror()); return 1; }
    q = (f_query)dlsym(h, "res_query");
    e = (f_expand)dlsym(h, "dn_expand");
    s = (f_skip)dlsym(h, "dn_skipname");
    g = (f_get16)dlsym(h, "ns_get16");
    if (!q || !e || !s || !g || !dlsym(h, "ns_get32")) { NO("dlsym sulla libresolv: %s", dlerror()); return 1; }
    SI("dlopen libresolv.so.2 e dlsym di res_query, dn_expand, dn_skipname, ns_get16, ns_get32");
    n = q(dom, ns_c_in, ns_t_mx, a, sizeof(a));
    if (n < 12) NO("res_query MX %s: %d, h_errno %d", dom, n, h_errno);
    else if ((k = leggi(a, n, ns_t_mx, e, s, g)) > 0) SI("MX di %s attraverso la libresolv: %d record, %d byte", dom, k, n);
    else NO("MX di %s: risposta di %d byte senza record leggibili (%d)", dom, n, k);

    /* 2. linked directly */
    n = res_query(dom, C_IN, T_MX, a, sizeof(a));
    if (n >= 12 && leggi(a, n, ns_t_mx, dn_expand, dn_skipname, ns_get16) > 0) SI("res_query collegata: MX di %s", dom);
    else NO("res_query collegata: %d, h_errno %d", n, h_errno);
    n = res_search("non-esiste-davvero-exos-prova.invalid.", C_IN, T_A, a, sizeof(a));
    if (n < 0 && h_errno == HOST_NOT_FOUND) SI("un nome che non c'e': -1, h_errno HOST_NOT_FOUND");
    else NO("un nome che non c'e': %d, h_errno %d", n, h_errno);
    n = res_query(dom, C_IN, T_TXT, a, sizeof(a));
    if (n >= 12 && (k = leggi(a, n, ns_t_txt, dn_expand, dn_skipname, ns_get16)) > 0) SI("TXT di %s: %d record, %d byte", dom, k, n);
    else NO("TXT di %s: %d, h_errno %d", dom, n, h_errno);
    n = res_query("_submission._tcp.gmail.com", C_IN, T_SRV, a, sizeof(a));
    if (n >= 12 && leggi(a, n, ns_t_srv, dn_expand, dn_skipname, ns_get16) > 0) SI("SRV _submission._tcp.gmail.com");
    else NO("SRV _submission._tcp.gmail.com: %d, h_errno %d", n, h_errno);
    {
        unsigned char c[300];
        char          t[NS_MAXDNAME];
        int           l = dn_comp("mail.exos.prova", c, sizeof(c), 0, 0);

        if (l == 17 && dn_expand(c, c + l, c, t, sizeof(t)) == 17 && strcmp(t, "mail.exos.prova") == 0)
            SI("dn_comp e dn_expand: andata e ritorno");
        else NO("dn_comp/dn_expand: %d '%s'", l, l > 0 ? t : "");
    }
    if (res_init() == 0 && _res.nscount == 1) SI("res_init: un server (%u.%u.%u.%u)",
        ((unsigned char *)&_res.nsaddr_list[0].sin_addr)[0], ((unsigned char *)&_res.nsaddr_list[0].sin_addr)[1],
        ((unsigned char *)&_res.nsaddr_list[0].sin_addr)[2], ((unsigned char *)&_res.nsaddr_list[0].sin_addr)[3]);
    else NO("res_init: nscount %d", _res.nscount);
    printf("RES FINE %s\n", esito ? "NO" : "TUTTO");
    return esito;
}
