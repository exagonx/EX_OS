/* =============================================================================
 * tools/prove/appuntiprova.c - the desktop's clipboard in the window server
 * (wserver 0.021, WIN_MSG_APPUNTI_* in drivers/wserver/win_proto.h)
 *
 *     appuntiprova metti N     puts N bytes (a known pattern) in the clipboard
 *     appuntiprova leggi N     reads it back and checks length and pattern
 *     appuntiprova filo N      puts N bytes from a second thread (the zone is
 *                              named after the process, not the thread)
 *     appuntiprova scrivi TESTO   puts TESTO (for a paste into another program)
 *     appuntiprova mostra      prints "APPU TESTO <the clipboard>"
 *
 * One line per run, "APPU OK ..." or "APPU NO ...". Small texts travel in the
 * message, big ones (more than IPC_MSG_MAX_DATA) through a zone: tools/
 * prova_appunti.sh tries both, from different processes, and after the
 * process that copied has exited.
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <libc.h>
#include "win_proto.h"

static int         g_server;
static const char *g_testo;     /* scrivi: the text instead of the pattern */

static char segno(unsigned int i, unsigned int n) { return (char)('a' + (i * 7u + n) % 26u); }

static int solo_dati(const IpcMessage *m, void *d)
{
    (void)d;
    return m->tipo == WIN_MSG_APPUNTI_DATI ? IPC_MIO : IPC_ALTRUI;
}

static int aspetta(WinAppunti *r, char *dati, unsigned int max)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];

    if (ipc_scegli(solo_dati, 0, &meta, buf, sizeof(buf), 5000) < 0 || meta.len < sizeof(*r))
        return -1;
    memcpy(r, buf, sizeof(*r));
    if (dati && (r->flag & WIN_APPUNTI_DENTRO) && r->n <= max)
        memcpy(dati, buf + sizeof(*r), r->n);
    return 0;
}

static void *zona(ShmZona *z, unsigned int n)
{
    memset(z, 0, sizeof(*z));
    win_nome_appunti(z->nome, sizeof(z->nome), (unsigned int)getpid());
    z->byte = n ? n : 1;
    z->flag = SHM_CREA;
    if (shm_apri(z) != 0 || z->byte < n) return 0;
    return (void *)(unsigned long)z->virt;
}

static int metti_testo(const char *s);

static int metti(unsigned int n)
{
    unsigned char m[IPC_MSG_MAX_DATA];
    WinAppunti    q, r;
    ShmZona       z;
    char         *d;
    unsigned int  i, l = sizeof(q);

    memset(&q, 0, sizeof(q));
    q.n = n;
    if (n <= sizeof(m) - sizeof(q)) {
        d = (char *)m + sizeof(q);
        l += n;
    } else {
        d = (char *)zona(&z, n);
        if (!d) { printf("APPU NO zona di %u byte\n", n); return 1; }
        q.flag = WIN_APPUNTI_ZONA;
    }
    for (i = 0; i < n; i++) d[i] = g_testo ? g_testo[i] : segno(i, n);
    memcpy(m, &q, sizeof(q));
    if (ipc_send((unsigned int)g_server, WIN_MSG_APPUNTI_METTI, m, l) < 0 ||
        aspetta(&r, 0, 0) != 0) {
        printf("APPU NO metti %u: il server non risponde\n", n);
        return 1;
    }
    if (q.flag) shm_chiudi(d);
    if (r.esito != 0 || r.n != n) {
        printf("APPU NO metti %u: esito %d n %u\n", n, r.esito, r.n);
        return 1;
    }
    printf("APPU OK metti %u (%s) giro %u\n", n, q.flag ? "zona" : "messaggio", r.giro);
    return 0;
}

static int metti_testo(const char *s)
{
    g_testo = s;
    return metti((unsigned int)strlen(s));
}

/* mostra: whatever is there, as it is */
static int mostra(void)
{
    WinAppunti q, r;
    char       t[IPC_MSG_MAX_DATA + 1];

    memset(&q, 0, sizeof(q));
    if (ipc_send((unsigned int)g_server, WIN_MSG_APPUNTI_CHIEDI, &q, sizeof(q)) < 0 ||
        aspetta(&r, t, IPC_MSG_MAX_DATA) != 0 || r.esito != 0) {
        printf("APPU NO mostra: il server non risponde\n");
        return 1;
    }
    if (!(r.flag & WIN_APPUNTI_DENTRO)) { printf("APPU TESTO (%u byte, troppi da mostrare)\n", r.n); return 0; }
    t[r.n] = '\0';
    printf("APPU TESTO %s\n", t);
    return 0;
}

static int leggi(unsigned int n)
{
    WinAppunti q, r;
    ShmZona    z;
    char      *t = (char *)malloc(n + IPC_MSG_MAX_DATA + 1);
    const char *come = "messaggio";
    unsigned int i;

    memset(&q, 0, sizeof(q));
    if (!t || ipc_send((unsigned int)g_server, WIN_MSG_APPUNTI_CHIEDI, &q, sizeof(q)) < 0 ||
        aspetta(&r, t, IPC_MSG_MAX_DATA) != 0 || r.esito != 0) {
        printf("APPU NO leggi %u: il server non risponde\n", n);
        return 1;
    }
    if (r.n != n) { printf("APPU NO leggi: %u byte invece di %u\n", r.n, n); return 1; }
    if (!(r.flag & WIN_APPUNTI_DENTRO)) {
        char *d = (char *)zona(&z, r.n);

        come = "zona";
        q.passo = 1;
        if (!d || ipc_send((unsigned int)g_server, WIN_MSG_APPUNTI_CHIEDI, &q, sizeof(q)) < 0 ||
            aspetta(&r, 0, 0) != 0 || r.esito != 0) {
            printf("APPU NO leggi %u dalla zona\n", n);
            return 1;
        }
        memcpy(t, d, r.n);
        shm_chiudi(d);
    }
    for (i = 0; i < n; i++)
        if (t[i] != segno(i, n)) { printf("APPU NO leggi %u: byte %u diverso\n", n, i); return 1; }
    printf("APPU OK leggi %u (%s) giro %u\n", n, come, r.giro);
    return 0;
}

static unsigned int g_n_filo;
static int          g_esito_filo = 1;

static void *filo(void *a) { (void)a; g_esito_filo = metti(g_n_filo); return 0; }

int main(int argc, char **argv)
{
    char         nome[32];
    unsigned int n;

    if (argc < 2 || (argc < 3 && strcmp(argv[1], "mostra") != 0)) {
        printf("uso: appuntiprova metti|leggi|filo N, scrivi TESTO, mostra\n");
        return 2;
    }
    n = argc >= 3 ? (unsigned int)strtoul(argv[2], 0, 10) : 0;
    win_nome_servizio(nome, sizeof(nome));
    g_server = ipc_lookup(nome);
    if (g_server < 0) { printf("APPU NO nessun server '%s'\n", nome); return 1; }

    if (strcmp(argv[1], "metti") == 0) return metti(n);
    if (strcmp(argv[1], "scrivi") == 0) return metti_testo(argv[2]);
    if (strcmp(argv[1], "mostra") == 0) return mostra();
    if (strcmp(argv[1], "leggi") == 0) return leggi(n);
    if (strcmp(argv[1], "filo") == 0) {
        pthread_t t;

        g_n_filo = n;
        if (pthread_create(&t, 0, filo, 0) != 0) { printf("APPU NO pthread_create\n"); return 1; }
        pthread_join(t, 0);
        return g_esito_filo;
    }
    printf("uso: appuntiprova metti|leggi|filo N\n");
    return 2;
}
