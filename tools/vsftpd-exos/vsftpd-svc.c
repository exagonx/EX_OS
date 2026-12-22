/* =============================================================================
 * tools/vsftpd-exos/vsftpd-svc.c — the FTP service of EX-OS (voce 189)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     vsftpd-svc -install     the user ftp, /etc/vsftpd.conf, the TLS
 *                             certificate, the empty directory, and the block
 *                             in /boot/avvio.sh that starts the server
 *     vsftpd-svc -remove      stops it and takes the block away (the
 *                             configuration and the certificate stay)
 *     vsftpd-svc -avvia       starts vsftpd and waits until port 21 answers
 *     vsftpd-svc -ferma       SIGTERM, and waits until it has ended
 *     vsftpd-svc -stato       running or not
 *
 * ! THE SERVER RUNS BEFORE ANYONE LOGS IN: login runs /boot/avvio.sh as root
 * at boot, and only root may bind port 21 (ip.drv: ports below
 * IPPORT_RESERVED). vsftpd drops to the user who logs in by itself (its two
 * processes per session: one root, which only does what needs root, one as
 * the user), and talks to the network before the login as ftp.
 * ! IN THE FOREGROUND, NOT background=YES: started with spawn_ex the pid is
 * vsftpd's own, and goes into PIDFILE; with background=YES it would fork,
 * and nobody would know which process to stop.
 * The users: those of /boot/utenti with a password in /boot/ombra (getspnam
 * and crypt of the libc, lib/libc_crypt.c), each closed in their home.
 * ============================================================================= */
#include <libc.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <pwd.h>
#include <poll.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <openssl/evp.h>
#include <openssl/x509.h>
#include <openssl/pem.h>
#include <openssl/rand.h>

EX_VERSIONE("vsftpd-svc", "0.001");

#define VSFTPD      "/exos/bin/vsftpd"
#define MODELLO     "/exos/vsftpd/vsftpd.conf"
#define CONF        "/etc/vsftpd.conf"
#define CERTDIR     "/etc/vsftpd"
#define CERT        CERTDIR "/vsftpd.pem"
#define CHIAVE      CERTDIR "/vsftpd.key"
#define RUNDIR      "/var/run/vsftpd"
#define VUOTA       RUNDIR "/empty"
#define PIDFILE     RUNDIR "/vsftpd.pid"
#define LOGDIR      "/var/log"
#define LOG         LOGDIR "/vsftpd.log"
#define USCITA      LOGDIR "/vsftpd.out"        /* what vsftpd prints itself */
#define UTENTI      "/boot/utenti"
#define UTENTE      "ftp"
#define PORTA       21
#define BLOCCO      "vsftpd-svc"

static void uso(void)
{
    printf("uso: vsftpd-svc -install | -remove | -avvia | -ferma | -stato\n\n");
    printf("  -install   crea l'utente " UTENTE ", " CONF ", il certificato TLS e\n");
    printf("             accende il server a ogni avvio (un blocco in\n");
    printf("             /boot/avvio.sh). Solo root.\n");
    printf("  -remove    lo ferma e toglie il blocco; " CONF " resta\n");
    printf("  -avvia     accende vsftpd e aspetta che la porta %d risponda\n", PORTA);
    printf("  -ferma     lo ferma (SIGTERM)\n");
    printf("  -stato     dice se gira\n\n");
    printf("Entrano gli utenti di " UTENTI " con la loro password, ognuno nella\n");
    printf("sua cartella; FTPS (AUTH TLS) e' offerto. Registro: " LOG ".\n");
}

/* ----------------------------------------------------------------------------- */

static int esiste(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

/* mkdir -p with this mode */
static int cartella(const char *p, mode_t modo)
{
    char b[256];
    size_t i, n = strlen(p);

    if (n >= sizeof b) return -1;
    memcpy(b, p, n + 1);
    for (i = 1; i <= n; i++) {
        if (b[i] != '/' && b[i] != 0) continue;
        b[i] = 0;
        if (!esiste(b) && mkdir(b, i == n ? modo : 0755) != 0) {
            printf("vsftpd-svc: non riesco a creare %s (%s)\n", b, strerror(errno));
            return -1;
        }
        b[i] = p[i];
    }
    return 0;
}

static void dormi_ms(long ms)
{
    struct timespec t;
    t.tv_sec = ms / 1000; t.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&t, NULL);
}

/* The pid in the pid file if that program is alive, else 0. */
static int pid_vivo(void)
{
    FILE *f = fopen(PIDFILE, "r");
    int   pid = 0;

    if (!f) return 0;
    if (fscanf(f, "%d", &pid) != 1) pid = 0;
    fclose(f);
    if (pid > 1 && kill(pid, 0) == 0) return pid;
    return 0;
}

/* 1 if the server greets on 127.0.0.1:21 within ms ("220 ..."). The
 * connect is non-blocking and waited with poll, so a port nobody listens
 * on costs ms and not the TCP timeout. */
static int risponde(long ms)
{
    struct sockaddr_in a;
    struct pollfd p;
    char   r[8];
    int    s = socket(AF_INET, SOCK_STREAM, 0), ok = 0, e = 0;
    socklen_t el = sizeof e;

    if (s < 0) return 0;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(PORTA);
    a.sin_addr.s_addr = htonl(0x7F000001);
    if (connect(s, (struct sockaddr *)&a, sizeof a) != 0 && errno != EINPROGRESS) goto fine;
    p.fd = s; p.events = POLLOUT; p.revents = 0;
    if (poll(&p, 1, (int)ms) != 1) goto fine;
    if (getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &el) != 0 || e != 0) goto fine;
    p.events = POLLIN; p.revents = 0;
    if (poll(&p, 1, (int)ms) != 1) goto fine;
    ok = read(s, r, 3) == 3 && memcmp(r, "220", 3) == 0;
fine:
    close(s);
    return ok;
}

/* the last lines of a file, when something went wrong */
static void coda_di(const char *p)
{
    FILE *f = fopen(p, "r");
    char  r[256], ultime[8][256];
    int   n = 0, i;

    if (!f) return;
    while (fgets(r, sizeof r, f)) { strcpy(ultime[n % 8], r); n++; }
    fclose(f);
    if (n == 0) return;
    printf("  le ultime righe di %s:\n", p);
    for (i = n > 8 ? n - 8 : 0; i < n; i++) printf("    %s", ultime[i % 8]);
}

/* ----------------------------------------------------------------------------- */

static int avvia(void)
{
    char       *argv[4];
    SpawnRedir  r[3];
    int         pid, i, st;
    FILE       *f;

    if ((pid = pid_vivo())) { printf("vsftpd-svc: vsftpd gira gia' (pid %d)\n", pid); return 0; }
    if (!esiste(CONF) || !esiste(VUOTA)) {
        printf("vsftpd-svc: manca la configurazione: prima `vsftpd-svc -install`\n");
        return 1;
    }
    if (getuid() != 0) { printf("vsftpd-svc: la porta %d e' solo di root\n", PORTA); return 1; }
    /* ! ip.drv FIRST: at boot it is started a line earlier and waits up to
     * 30 s for a card (ip.drv 0.014); vsftpd's bind would fail before. */
    if (ipc_attendi("ip", 40000) <= 0) {
        printf("vsftpd-svc: ip.drv non gira: `ip.drv &`\n");
        return 1;
    }
    argv[0] = (char *)VSFTPD;
    argv[1] = (char *)CONF;
    argv[2] = (char *)"-obackground=NO";
    argv[3] = NULL;
    r[0].fd = 0; r[0].flags = O_RDONLY; r[0].percorso = "/dev/null"; r[0].fd_padre = -1;
    r[1].fd = 1; r[1].flags = O_WRONLY | O_CREAT | O_APPEND; r[1].percorso = USCITA; r[1].fd_padre = -1;
    r[2].fd = 2; r[2].flags = O_WRONLY | O_CREAT | O_APPEND; r[2].percorso = USCITA; r[2].fd_padre = -1;
    pid = spawn_ex(VSFTPD, argv, environ, r, 3);
    if (pid < 0) { printf("vsftpd-svc: non parte " VSFTPD " (%s)\n", strerror(-pid)); return 1; }
    if ((f = fopen(PIDFILE, "w"))) { fprintf(f, "%d\n", pid); fclose(f); }
    for (i = 0; i < 20; i++) {
        if (waitpid(pid, &st, WNOHANG) == pid) {
            printf("vsftpd-svc: vsftpd si e' fermato (codice %d)\n", WEXITSTATUS(st));
            unlink(PIDFILE);
            coda_di(USCITA);
            return 1;
        }
        if (risponde(500)) {
            printf("vsftpd-svc: vsftpd pronto sulla porta %d (pid %d)\n", PORTA, pid);
            return 0;
        }
        dormi_ms(500);
    }
    printf("vsftpd-svc: vsftpd (pid %d) non risponde sulla porta %d\n", pid, PORTA);
    coda_di(USCITA);
    return 1;
}

static int ferma(void)
{
    int pid = pid_vivo(), i;

    if (!pid) { printf("vsftpd-svc: vsftpd non gira\n"); unlink(PIDFILE); return 0; }
    if (kill(pid, SIGTERM) != 0) {
        printf("vsftpd-svc: kill %d: %s\n", pid, strerror(errno));
        return 1;
    }
    for (i = 0; i < 40; i++) {
        if (kill(pid, 0) != 0) {
            unlink(PIDFILE);
            printf("vsftpd-svc: vsftpd fermato (le sessioni aperte finiscono da sole)\n");
            return 0;
        }
        dormi_ms(250);
    }
    printf("vsftpd-svc: vsftpd (pid %d) non si e' fermato in 10 s\n", pid);
    return 1;
}

static int stato(void)
{
    int pid = pid_vivo();

    if (!pid) { printf("vsftpd-svc: vsftpd non gira\n"); return 3; }
    printf("vsftpd-svc: vsftpd gira (pid %d), %s sulla porta %d\n",
           pid, risponde(2000) ? "risponde" : "NON risponde", PORTA);
    return 0;
}

/* The uid of ftp, made if there is none: the first free from 100, below the
 * people (exuser gives them 1000 and up). No line in /boot/ombra: nobody
 * logs in as ftp. */
static unsigned int utente_ftp(void)
{
    struct passwd *pw = getpwnam(UTENTE);
    unsigned char  preso[900];
    unsigned int   uid;
    char           riga[160];
    FILE          *f;

    if (pw && strcmp(pw->pw_name, UTENTE) == 0) return (unsigned int)pw->pw_uid;
    f = fopen(UTENTI, "r");
    if (!f) {
        printf("vsftpd-svc: manca " UTENTI ": serve un sistema installato\n");
        return 0;
    }
    memset(preso, 0, sizeof preso);
    while (fgets(riga, sizeof riga, f)) {
        char *a = strchr(riga, ':');
        if (a && (uid = (unsigned int)strtoul(a + 1, NULL, 10)) >= 100 && uid < 1000)
            preso[uid - 100] = 1;
    }
    fclose(f);
    for (uid = 100; uid < 1000 && preso[uid - 100]; uid++) ;
    if (uid == 1000) { printf("vsftpd-svc: nessun uid libero fra 100 e 999\n"); return 0; }
    f = fopen(UTENTI, "a");
    if (!f || fprintf(f, UTENTE ":%u:%u\n", uid, uid) < 0) {
        printf("vsftpd-svc: non riesco a scrivere " UTENTI " (%s)\n", strerror(errno));
        if (f) fclose(f);
        return 0;
    }
    fclose(f);
    printf("  utente " UTENTE " (uid %u), senza password: nessuno entra come " UTENTE "\n", uid);
    return uid;
}

/* An EC P-256 key and a self-signed certificate, CN = the machine's name,
 * with the libcrypto of EX-OS. RAND may refuse on a machine just switched
 * on: a few tries. Without it FTPS is off (ssl_enable=NO in the file). */
static int certificato(void)
{
    EVP_PKEY      *k = NULL;
    X509          *x = NULL;
    X509_NAME     *n;
    unsigned char  sn[8];
    char           nome[64];
    FILE          *f;
    int            i, ok = 0;

    if (esiste(CERT) && esiste(CHIAVE)) return 1;
    if (gethostname(nome, sizeof nome) != 0 || !nome[0]) strcpy(nome, "ex-os");
    nome[sizeof nome - 1] = 0;
    for (i = 0; i < 10 && !k; i++) {
        k = EVP_EC_gen("P-256");
        if (!k) dormi_ms(1000);
    }
    if (!k || RAND_bytes(sn, sizeof sn) != 1 || !(x = X509_new())) goto fine;
    sn[0] &= 0x7F;                                     /* a positive serial */
    X509_set_version(x, X509_VERSION_3);
    ASN1_INTEGER_set_uint64(X509_get_serialNumber(x),
        ((uint64_t)sn[0] << 56) | ((uint64_t)sn[1] << 48) | ((uint64_t)sn[2] << 40) |
        ((uint64_t)sn[3] << 32) | ((uint64_t)sn[4] << 24) | ((uint64_t)sn[5] << 16) |
        ((uint64_t)sn[6] << 8) | sn[7]);
    X509_gmtime_adj(X509_getm_notBefore(x), 0);
    X509_gmtime_adj(X509_getm_notAfter(x), 10L * 365 * 24 * 3600);
    X509_set_pubkey(x, k);
    if (!(n = X509_NAME_new())) goto fine;
    X509_NAME_add_entry_by_txt(n, "O", MBSTRING_ASC, (const unsigned char *)"EX-OS", -1, -1, 0);
    X509_NAME_add_entry_by_txt(n, "CN", MBSTRING_ASC, (const unsigned char *)nome, -1, -1, 0);
    X509_set_subject_name(x, n);
    X509_set_issuer_name(x, n);
    X509_NAME_free(n);
    if (!X509_sign(x, k, EVP_sha256())) goto fine;
    if (!(f = fopen(CHIAVE, "w"))) goto fine;
    chmod(CHIAVE, 0600);
    ok = PEM_write_PrivateKey(f, k, NULL, NULL, 0, NULL, NULL);
    fclose(f);
    if (ok && (f = fopen(CERT, "w"))) {
        ok = PEM_write_X509(f, x);
        fclose(f);
    } else {
        ok = 0;
    }
    if (!ok) { unlink(CHIAVE); unlink(CERT); }
fine:
    X509_free(x);
    EVP_PKEY_free(k);
    if (ok) printf("  certificato TLS in " CERT " (CN %s)\n", nome);
    return ok;
}

/* /etc/vsftpd.conf from the package's model; ssl_enable=NO when there is
 * no certificate. */
static int scrivi_conf(int tls)
{
    FILE *da = fopen(MODELLO, "r"), *a;
    char  riga[512];

    if (!da) { printf("vsftpd-svc: manca " MODELLO "\n"); return -1; }
    if (!(a = fopen(CONF, "w"))) {
        printf("vsftpd-svc: non riesco a scrivere " CONF " (%s)\n", strerror(errno));
        fclose(da);
        return -1;
    }
    while (fgets(riga, sizeof riga, da))
        fputs(!tls && strncmp(riga, "ssl_enable=", 11) == 0 ? "ssl_enable=NO\n" : riga, a);
    fclose(da);
    if (fclose(a) != 0) return -1;
    printf("  " CONF " scritto%s\n", tls ? "" : " (senza FTPS: niente certificato)");
    return 0;
}

static int installa(void)
{
    char righe[256];

    if (getuid() != 0) { printf("vsftpd-svc: -install e -remove solo da root\n"); return 1; }
    if (!esiste(VSFTPD)) {
        printf("vsftpd-svc: manca " VSFTPD ": `netupdate -install:vsftpd` o il CD\n");
        printf("            degli strumenti (gruppo [vsftpd])\n");
        return 1;
    }
    if (utente_ftp() == 0) return 1;
    /* ! THE EMPTY DIRECTORY IS root's AND STAYS EMPTY: the process before
     * the login is closed in it (chroot), so it can read nothing */
    if (cartella("/etc", 0755) || cartella(CERTDIR, 0700) || cartella(VUOTA, 0555) ||
        cartella(LOGDIR, 0755))
        return 1;
    if (!esiste(CONF)) {
        if (scrivi_conf(certificato()) != 0) return 1;
    } else {
        printf("  " CONF " c'e' gia': lo lascio com'e'\n");
        if (!esiste(CERT)) certificato();
    }
    snprintf(righe, sizeof righe, "# FTP e FTPS, porta %d (" CONF ")\n%s" "/exos/bin/vsftpd-svc -avvia\n",
             PORTA, (avvio_ha_riga("ip.drv") || avvio_ha_riga("/dev/ip.drv")) ? "" : "ip.drv &\n");
    if (avvio_blocco(BLOCCO, NULL) < 0 || avvio_blocco(BLOCCO, righe) < 0) {
        printf("vsftpd-svc: non riesco a scrivere /boot/avvio.sh (%s)\n", strerror(errno));
        return 1;
    }
    printf("  /boot/avvio.sh: il server parte a ogni avvio\n");
    if (ipc_lookup("ip") <= 0) {
        char *av[2] = { (char *)"/dev/ip.drv", NULL };
        if (spawn(av[0], av) < 0) printf("vsftpd-svc: non parte /dev/ip.drv\n");
        else printf("  ip.drv acceso\n");
    }
    return avvia();
}

static int togli(void)
{
    int r;

    if (getuid() != 0) { printf("vsftpd-svc: -install e -remove solo da root\n"); return 1; }
    r = ferma();
    if (avvio_blocco(BLOCCO, NULL) < 0) {
        printf("vsftpd-svc: non riesco a scrivere /boot/avvio.sh (%s)\n", strerror(errno));
        return 1;
    }
    printf("  tolto da /boot/avvio.sh; " CONF " e il certificato restano\n");
    return r;
}

int main(int argc, char **argv)
{
    if (argc != 2) { uso(); return 2; }
    if (strcmp(argv[1], "-install") == 0) return installa();
    if (strcmp(argv[1], "-remove") == 0)  return togli();
    if (strcmp(argv[1], "-avvia") == 0)   return avvia();
    if (strcmp(argv[1], "-ferma") == 0)   return ferma();
    if (strcmp(argv[1], "-stato") == 0)   return stato();
    uso();
    return strcmp(argv[1], "-?") == 0 ? 0 : 2;
}
