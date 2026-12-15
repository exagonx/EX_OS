/* =============================================================================
 * bin/gpm/gpm.c - the mouse at the text console, for programs (voce 173)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     gpm                 the server, in the background (-f: in front)
 *     gpm -install        started at every boot (/boot/avvio.sh)
 *     gpm -remove         not any more
 *     gpm -version
 *
 * Linux's gpm, for EX-OS: it reads the mouse (the "mouse" service, else the
 * PS/2 one inside kbd.drv - kbd_proto.h's rule) and hands its events, in
 * character cells, to the programs of the console on screen through the unix
 * socket /dev/gpmctl, in gpm 1.20.7's format (lib/include/gpm.h). The client
 * side is /lib/libgpm.so.2 (lib/libgpm.c): FreeBASIC's GETMOUSE, mc, links.
 *
 * ! IT TAKES NOTHING FROM THE DESKTOP: since voce 173 a mouse driver keeps a
 * sum per reader (drivers/kbd/mouse_lettori.h), as Linux's /dev/input/mice,
 * so wserver and gpm both see every motion.
 *
 * Two threads: this one asks the driver and waits (IPC); the other accepts
 * and reads the clients with poll(). A client's socket is non-blocking: one
 * that stops reading loses events, it never stops the mouse for the others.
 * gpm draws no pointer on the console: the program shows where the mouse is
 * (FreeBASIC's GETMOUSE gives the cell, it draws nothing either).
 * ============================================================================= */
#include "libc.h"
#include "kbd_proto.h"
#include "gpm.h"
#include <linux/vt.h>
#include <pthread.h>
#include <sys/ioctl.h>

EX_VERSIONE("gpm", "0.001");

typedef struct {
    int          fd;
    int          ha_conn;       /* its Gpm_Connect arrived */
    Gpm_Connect  conn;
    unsigned int letti;         /* bytes of conn read so far */
    int          morto;         /* a write failed: the client thread closes it */
} Cliente;

static Cliente        *g_cli = 0;
static unsigned int    g_cli_n = 0, g_cli_posti = 0;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int             g_ascolto = -1;
static int             g_con = -1;          /* the console, for VT_GETSTATE and the size */

/* the pointer, in 1/8 of a cell across and 1/16 down: one mickey ~ one pixel
 * of a 640x400 text screen */
static int          g_sx = 0, g_sy = 0;
static unsigned int g_bott = 0;             /* gpm's GPM_B_* now down */
static unsigned int g_clic_b = 0, g_clic_n = 0;
static unsigned long long g_clic_t = 0;

static unsigned long long ora_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)(t.tv_nsec / 1000000L);   /* no 64-bit division at 32 bit */
}

static void misura(int *cols, int *righe)
{
    struct winsize w;

    *cols = 80; *righe = 25;
    if (g_con >= 0 && ioctl(g_con, TIOCGWINSZ, &w) == 0 && w.ws_col && w.ws_row) {
        *cols = w.ws_col; *righe = w.ws_row;
    }
}

static int console_visibile(void)
{
    struct vt_stat s;

    if (g_con >= 0 && ioctl(g_con, VT_GETSTATE, &s) == 0) return s.v_active;
    return 1;
}

/* MouseStato's buttons (left 1, right 2, middle 4) as gpm's */
static unsigned int bottoni_gpm(unsigned int b)
{
    return ((b & MOUSE_BTN_SIN) ? GPM_B_LEFT : 0u) | ((b & MOUSE_BTN_DES) ? GPM_B_RIGHT : 0u) |
           ((b & MOUSE_BTN_CEN) ? GPM_B_MIDDLE : 0u);
}

/* KBD_MOD_* as Linux's shift state (KG_SHIFT 0, KG_ALTGR 1, KG_CTRL 2, KG_ALT 3) */
static unsigned char mod_linux(unsigned int m)
{
    return (unsigned char)(((m & KBD_MOD_SHIFT) ? 1 : 0) | ((m & KBD_MOD_ALTGR) ? 2 : 0) |
                           ((m & KBD_MOD_CTRL) ? 4 : 0) | ((m & KBD_MOD_ALT) ? 8 : 0));
}

/* to every client of console vc that wants this kind of event */
static void manda(Gpm_Event *e)
{
    unsigned int i;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_cli_n; i++) {
        Cliente *c = &g_cli[i];

        if (!c->ha_conn || c->morto) continue;
        if (c->conn.vc != 0 && c->conn.vc != e->vc) continue;
        if (!(e->type & c->conn.eventMask)) continue;
        if ((e->modifiers & c->conn.minMod) != c->conn.minMod) continue;
        if (e->modifiers & ~c->conn.maxMod) continue;
        if (write(c->fd, e, sizeof(*e)) != (ssize_t)sizeof(*e) && errno != EAGAIN) c->morto = 1;
    }
    pthread_mutex_unlock(&g_lock);
}

static void evento(const MouseStato *s)
{
    int          cols, righe, vx, vy, nx, ny;
    unsigned int nb = bottoni_gpm(s->bottoni), giu = nb & ~g_bott, su = g_bott & ~nb;
    Gpm_Event    e;

    misura(&cols, &righe);
    vx = g_sx / 8; vy = g_sy / 16;
    g_sx += s->dx; g_sy += s->dy;
    if (g_sx < 0) g_sx = 0;
    if (g_sy < 0) g_sy = 0;
    if (g_sx > cols * 8 - 1)   g_sx = cols * 8 - 1;
    if (g_sy > righe * 16 - 1) g_sy = righe * 16 - 1;
    nx = g_sx / 8; ny = g_sy / 16;

    memset(&e, 0, sizeof(e));
    e.vc        = (unsigned short)console_visibile();
    e.modifiers = mod_linux(s->modificatori);
    e.x         = (short)(nx + 1);
    e.y         = (short)(ny + 1);
    e.margin    = (enum Gpm_Margin)((ny == 0 ? GPM_TOP : 0) | (ny == righe - 1 ? GPM_BOT : 0) |
                                    (nx == 0 ? GPM_LFT : 0) | (nx == cols - 1 ? GPM_RGT : 0));

    if (nx != vx || ny != vy || s->dz) {
        e.type    = g_bott ? GPM_DRAG : GPM_MOVE;
        e.buttons = (unsigned char)g_bott;
        e.dx      = (short)(nx - vx);
        e.dy      = (short)(ny - vy);
        e.wdy     = (short)-s->dz;          /* gpm: up is positive; ours is the page going down */
        e.clicks  = (int)g_clic_n;
        manda(&e);
        e.dx = e.dy = 0; e.wdy = 0;
    }
    if (giu) {
        unsigned long long t = ora_ms();

        /* the same button again within 250 ms is a double, then a triple click */
        if (giu == g_clic_b && t - g_clic_t < 250 && g_clic_n < 2) g_clic_n++;
        else g_clic_n = 0;
        g_clic_b = giu; g_clic_t = t;
        e.type    = GPM_DOWN | (g_clic_n == 0 ? GPM_SINGLE : g_clic_n == 1 ? GPM_DOUBLE : GPM_TRIPLE);
        e.buttons = (unsigned char)giu;
        e.clicks  = (int)g_clic_n;
        manda(&e);
    }
    if (su) {
        e.type    = GPM_UP | (g_clic_n == 0 ? GPM_SINGLE : g_clic_n == 1 ? GPM_DOUBLE : GPM_TRIPLE);
        e.buttons = (unsigned char)su;
        e.clicks  = (int)g_clic_n;
        manda(&e);
    }
    g_bott = nb;
}

/* --- the clients' thread -------------------------------------------------- */
static void cliente_via(unsigned int i)
{
    close(g_cli[i].fd);
    g_cli[i] = g_cli[g_cli_n - 1];
    g_cli_n--;
}

static void *filo_clienti(void *arg)
{
    struct pollfd *p = 0;
    unsigned int   posti = 0;

    (void)arg;
    for (;;) {
        unsigned int i, n;

        pthread_mutex_lock(&g_lock);
        for (i = 0; i < g_cli_n; )
            if (g_cli[i].morto) cliente_via(i); else i++;
        n = g_cli_n + 1;
        if (n > posti) {
            struct pollfd *q = (struct pollfd *)realloc(p, n * sizeof(*p));

            if (q) { p = q; posti = n; }
        }
        if (n > posti) n = posti;       /* no memory: the ones that fit */
        p[0].fd = g_ascolto; p[0].events = POLLIN; p[0].revents = 0;
        for (i = 1; i < n; i++) { p[i].fd = g_cli[i - 1].fd; p[i].events = POLLIN; p[i].revents = 0; }
        pthread_mutex_unlock(&g_lock);

        /* a second at most: a client marked dead by the other thread goes */
        if (poll(p, n, 1000) < 0) { if (errno != EINTR) usleep(100000); continue; }

        pthread_mutex_lock(&g_lock);
        for (i = 1; i < n; i++) {
            unsigned int k;
            Cliente     *c = 0;

            if (!p[i].revents) continue;
            for (k = 0; k < g_cli_n; k++) if (g_cli[k].fd == p[i].fd) { c = &g_cli[k]; break; }
            if (!c) continue;
            for (;;) {                  /* Gpm_Connect after Gpm_Connect: the last one counts */
                ssize_t r = read(c->fd, (char *)&c->conn + c->letti, sizeof(Gpm_Connect) - c->letti);

                if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) { c->morto = 1; break; }
                if (r < 0) break;
                c->letti += (unsigned int)r;
                if (c->letti == sizeof(Gpm_Connect)) { c->letti = 0; c->ha_conn = 1; }
            }
        }
        if (p[0].revents & POLLIN) {
            int fd = accept(g_ascolto, 0, 0);

            if (fd >= 0) {
                if (g_cli_n == g_cli_posti) {
                    unsigned int nuovi = g_cli_posti ? g_cli_posti * 2 : 8;
                    Cliente     *t = (Cliente *)realloc(g_cli, nuovi * sizeof(Cliente));

                    if (t) { g_cli = t; g_cli_posti = nuovi; }
                }
                if (g_cli_n < g_cli_posti) {
                    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
                    memset(&g_cli[g_cli_n], 0, sizeof(Cliente));
                    g_cli[g_cli_n].fd = fd;
                    g_cli_n++;
                } else close(fd);
            }
        }
        pthread_mutex_unlock(&g_lock);
    }
    return 0;
}

/* --- start ----------------------------------------------------------------- */
static int installa(int togli)
{
    int rc;

    if (getuid() != 0) { printf("gpm: -install e -remove solo da root.\n"); return 1; }
    rc = avvio_blocco("gpm", NULL);
    if (rc >= 0 && !togli)
        rc = avvio_blocco("gpm",
                          "# Il mouse alla console di testo per i programmi (FreeBASIC,\n"
                          "# mc, links). `gpm -remove` toglie questo blocco.\n"
                          "gpm\n");
    if (rc < 0) { printf("gpm: non riesco a scrivere /boot/avvio.sh (errno %d).\n", errno); return 1; }
    printf(togli ? "gpm: non parte piu' all'avvio.\n" : "gpm: parte a ogni avvio (/boot/avvio.sh).\n");
    return 0;
}

static int sorgente(void)
{
    int pid = ipc_lookup(MOUSE_SERVICE_NAME);

    if (pid <= 0) pid = ipc_lookup(KBD_SERVICE_NAME);
    return pid;
}

/* 1 if a gpm already answers on the name */
static int risponde(const struct sockaddr_un *a)
{
    int  prova = socket(AF_UNIX, SOCK_STREAM, 0), ok;

    if (prova < 0) return 0;
    ok = connect(prova, (const struct sockaddr *)a, sizeof(*a)) == 0;
    close(prova);
    return ok;
}

int main(int argc, char **argv)
{
    struct sockaddr_un a;
    pthread_t          t;
    int                davanti = 0, sotto = 0, i, src;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-install")) return installa(0);
        if (!strcmp(argv[i], "-remove"))  return installa(1);
        if (!strcmp(argv[i], "-f"))       davanti = 1;
        else if (!strcmp(argv[i], "-sotto")) sotto = 1;     /* the copy started below */
        else { printf("uso: gpm [-f] | -install | -remove | -version\n"); return 2; }
    }

    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path, GPM_NODE_CTL);
    src = sorgente();
    if (src <= 0) { printf("gpm: nessun mouse (ne' il servizio '%s' ne' '%s').\n",
                           MOUSE_SERVICE_NAME, KBD_SERVICE_NAME); return 1; }
    if (risponde(&a)) { printf("gpm: gira gia' (%s risponde).\n", GPM_NODE_CTL); return 1; }

    if (!davanti && !sotto) {
        /* ! NO fork IN A PROGRAM ON libc.so (telnetd.c, exwin.c): a copy of
         * this program in the background, and the shell gets its prompt */
        char *av[] = { "gpm", "-sotto", 0 };
        int   pid = spawn("/bin/gpm", av);

        if (pid < 0) { printf("gpm: non parto in sottofondo (errno %d).\n", errno); return 1; }
        /* ! SAY IT ONLY WHEN IT IS TRUE: the copy may fail its bind (a /dev
         * on a read-only disk, the CD) after we said "listening" */
        for (i = 0; i < 50; i++) {
            if (risponde(&a)) { printf("gpm: in ascolto su %s (pid %d)\n", GPM_NODE_CTL, pid); return 0; }
            if (kill(pid, 0) < 0) break;        /* the copy died: its error is on screen */
            usleep(100000);
        }
        printf("gpm: la copia in sottofondo non ascolta su %s.\n", GPM_NODE_CTL);
        return 1;
    }

    g_ascolto = socket(AF_UNIX, SOCK_STREAM, 0);
    if (g_ascolto < 0) { printf("gpm: socket: errno %d\n", errno); return 1; }
    if (bind(g_ascolto, (struct sockaddr *)&a, sizeof(a)) < 0) {
        if (errno != EADDRINUSE) { printf("gpm: bind %s: errno %d\n", GPM_NODE_CTL, errno); return 1; }
        /* the name of a gpm that ended (nobody answered above): as gpm, take it back */
        unlink(GPM_NODE_CTL);
        if (bind(g_ascolto, (struct sockaddr *)&a, sizeof(a)) < 0) {
            printf("gpm: bind %s: errno %d\n", GPM_NODE_CTL, errno); return 1;
        }
    }
    chmod(GPM_NODE_CTL, 0666);          /* every user's program may ask */
    if (listen(g_ascolto, 16) < 0) { printf("gpm: listen: errno %d\n", errno); return 1; }

    /* ! THE CONSOLE, NOT THE CALLER'S TERMINAL: from telnet fds 0-2 are a
     * pty, and VT_GETSTATE only answers on a console. Without a pty among
     * 0-2, /dev/tty is the process's console (kernel 0.389). */
    if (sotto) {
        close(0); close(1); close(2);
        g_con = open("/dev/tty", O_RDWR);
        open("/dev/null", O_RDONLY); open("/dev/null", O_WRONLY); open("/dev/null", O_WRONLY);
    } else g_con = open("/dev/tty", O_RDWR);
    signal(SIGPIPE, SIG_IGN);

    if (pthread_create(&t, 0, filo_clienti, 0) != 0) { printf("gpm: thread: errno %d\n", errno); return 1; }

    for (;;) {
        MouseLeggi r;
        MouseStato s;
        IpcMessage meta;

        r.attendi = 1;
        if (ipc_send((unsigned int)src, MOUSE_MSG_LEGGI, &r, sizeof(r)) < 0) {
            sleep(1);                   /* the driver restarted: find it again */
            src = sorgente();
            continue;
        }
        memset(&s, 0, sizeof(s));
        if (ipc_recv(&meta, &s, sizeof(s)) < 0) continue;
        if (meta.tipo != MOUSE_MSG_STATO) continue;
        if (meta.len < MOUSE_STATO_VECCHIO) continue;
        evento(&s);
    }
}
