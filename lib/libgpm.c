/* =============================================================================
 * lib/libgpm.c - /lib/libgpm.so.2, the console mouse's client side (voce 173)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gpm 1.20.7's library interface (lib/include/gpm.h), written for EX-OS: the
 * server is bin/gpm, on the unix socket /dev/gpmctl. FreeBASIC's GETMOUSE
 * opens this file with dlopen and asks Gpm_Open, Gpm_Close, Gpm_GetEvent and
 * gpm_fd; mc, links, w3m and every curses program with gpm support link it.
 *
 * Gpm_Open(conn, flag): flag > 0 is a console number, 0 the caller's own
 * (from /proc/self/stat's tty_nr: major 4 is a console, minor its number),
 * -1 every console. Outside a console with TERM=xterm* it goes into gpm's
 * xterm mode as gpm does: gpm_fd -2, the terminal reports the mouse
 * (ESC[?1000h) and Gpm_Getc turns ESC[M b x y into events. Elsewhere -1.
 * Opens nest, as gpm's stack: each one sends its Gpm_Connect, Gpm_Close goes
 * back to the one before; the last close shuts the socket.
 * ============================================================================= */
#include "libc.h"
#include "gpm.h"

int          gpm_flag = 0;
int          gpm_fd = -1;
int          gpm_hflag = 0;
int          gpm_morekeys = 0;
int          gpm_zerobased = 0;
int          gpm_visiblepointer = 0;
int          gpm_mx = 0, gpm_my = 0;
Gpm_Handler *gpm_handler = 0;
void        *gpm_data = 0;

/* the stack of connections (Gpm_Open inside Gpm_Open), grows */
static Gpm_Connect *g_pila = 0;
static int          g_pila_n = 0, g_pila_posti = 0;

/* the caller's console, 1-based, from tty_nr; 0 if it is not on one */
static int console_mia(void)
{
    char buf[512];
    int  fd = open("/proc/self/stat", O_RDONLY), n, campo = 1;
    long tty = 0;
    char *p;

    if (fd < 0) return 0;
    n = (int)read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = '\0';
    p = strrchr(buf, ')');              /* the name may hold spaces */
    if (!p) return 0;
    campo = 2;
    for (p++; *p && campo < 7; p++) if (*p == ' ') campo++;
    tty = strtol(p, 0, 10);
    if (((tty >> 8) & 0xFFF) != 4) return 0;    /* not a console (pts is 136) */
    return (int)(tty & 0xFF);
}

static int scrivi_tutto(int fd, const void *b, size_t n)
{
    const char *p = (const char *)b;

    while (n > 0) {
        ssize_t k = write(fd, p, n);

        if (k < 0) { if (errno == EINTR) continue; return -1; }
        p += k; n -= (size_t)k;
    }
    return 0;
}

int Gpm_Open(Gpm_Connect *conn, int flag)
{
    Gpm_Connect c;

    if (!conn) { errno = EINVAL; return -1; }
    c = *conn;
    c.pid = getpid();

    if (flag > 0) c.vc = flag;
    else if (flag < 0) c.vc = 0;        /* every console */
    else c.vc = console_mia();

    if (flag == 0 && c.vc == 0) {
        const char *t = getenv("TERM");

        if (t && strncmp(t, "xterm", 5) == 0) {     /* gpm's xterm mode */
            if (gpm_flag == 0) { fputs("\033[?1001s\033[?1000h", stdout); fflush(stdout); }
            gpm_fd = -2;
            gpm_flag++;
            return -2;
        }
        errno = ENOTTY;
        return -1;
    }

    if (g_pila_n == g_pila_posti) {
        int          nuovi = g_pila_posti ? g_pila_posti * 2 : 4;
        Gpm_Connect *t = (Gpm_Connect *)realloc(g_pila, (size_t)nuovi * sizeof(Gpm_Connect));

        if (!t) { errno = ENOMEM; return -1; }
        g_pila = t; g_pila_posti = nuovi;
    }

    if (gpm_fd < 0) {
        struct sockaddr_un a;
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);

        if (fd < 0) return -1;
        memset(&a, 0, sizeof(a));
        a.sun_family = AF_UNIX;
        strcpy(a.sun_path, GPM_NODE_CTL);
        if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
            int e = errno;

            close(fd); errno = e;
            return -1;                  /* no server: as gpm, -1 */
        }
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        gpm_fd = fd;
    }
    if (scrivi_tutto(gpm_fd, &c, sizeof(c)) < 0) {
        if (g_pila_n == 0) { close(gpm_fd); gpm_fd = -1; }
        return -1;
    }
    g_pila[g_pila_n++] = c;
    gpm_flag++;
    return gpm_fd;
}

int Gpm_Close(void)
{
    if (gpm_flag <= 0) return -1;
    gpm_flag--;
    if (gpm_fd == -2) {
        if (gpm_flag == 0) { fputs("\033[?1000l\033[?1001r", stdout); fflush(stdout); gpm_fd = -1; }
        return 0;
    }
    if (g_pila_n > 0) g_pila_n--;
    if (g_pila_n > 0 && gpm_fd >= 0)
        scrivi_tutto(gpm_fd, &g_pila[g_pila_n - 1], sizeof(Gpm_Connect));   /* back to the one before */
    if (gpm_flag == 0 && gpm_fd >= 0) { close(gpm_fd); gpm_fd = -1; g_pila_n = 0; }
    return 0;
}

/* 1 an event, 0 the server is gone (or xterm mode: events come by Gpm_Getc),
 * -1 an error */
int Gpm_GetEvent(Gpm_Event *event)
{
    size_t got = 0;

    if (!event || gpm_flag <= 0 || gpm_fd < 0) return 0;
    while (got < sizeof(Gpm_Event)) {
        ssize_t k = read(gpm_fd, (char *)event + got, sizeof(Gpm_Event) - got);

        if (k == 0) {                   /* the server closed: as gpm, give up */
            close(gpm_fd); gpm_fd = -1; gpm_flag = 0; g_pila_n = 0;
            return 0;
        }
        if (k < 0) { if (errno == EINTR) continue; return -1; }
        got += (size_t)k;
    }
    if (gpm_zerobased) { event->x--; event->y--; }
    gpm_mx = event->x; gpm_my = event->y;
    return 1;
}

/* 1 if nothing comes from the mouse in `millisec`, 0 if something did */
int Gpm_Repeat(int millisec)
{
    struct pollfd p;

    if (gpm_fd < 0) { usleep((unsigned int)millisec * 1000u); return 1; }
    p.fd = gpm_fd; p.events = POLLIN; p.revents = 0;
    return poll(&p, 1, millisec) == 0;
}

/* xterm's ESC[M b x y into an event (gpm's xterm mode) */
static int xterm_evento(FILE *f, Gpm_Event *e)
{
    static unsigned char giu = 0;
    int b = fgetc(f), x = fgetc(f), y = fgetc(f);

    if (b < 0 || x < 0 || y < 0) return 0;
    memset(e, 0, sizeof(*e));
    b -= 32; x -= 32; y -= 32;
    e->x = (short)x; e->y = (short)y;
    e->modifiers = (unsigned char)(((b & 4) ? 1 : 0) | ((b & 8) ? 8 : 0) | ((b & 16) ? 4 : 0));
    if ((b & 64) != 0) {                /* the wheel */
        e->type = GPM_MOVE;
        e->wdy = (short)((b & 1) ? -1 : 1);
        return 1;
    }
    switch (b & 3) {
    case 0: e->buttons = GPM_B_LEFT;   break;
    case 1: e->buttons = GPM_B_MIDDLE; break;
    case 2: e->buttons = GPM_B_RIGHT;  break;
    default: e->buttons = giu; e->type = GPM_UP | GPM_SINGLE; giu = 0; return 1;
    }
    giu = e->buttons;
    e->type = GPM_DOWN | GPM_SINGLE;
    return 1;
}

/* A key from f; mouse events meanwhile go to gpm_handler, and a non-zero
 * answer of the handler is returned as the key (gpm's rule). */
int Gpm_Getc(void *fv)
{
    FILE *f = (FILE *)fv;

    if (gpm_flag <= 0) return fgetc(f);
    for (;;) {
        Gpm_Event e;
        int       r;

        if (gpm_fd == -2) {             /* xterm mode: the events are in the keys */
            int c = fgetc(f);

            if (c != 0x1B) return c;
            c = fgetc(f);
            if (c != '[') { if (c >= 0) ungetc(c, f); return 0x1B; }
            c = fgetc(f);
            if (c != 'M') { if (c >= 0) ungetc(c, f); ungetc('[', f); return 0x1B; }
            if (!xterm_evento(f, &e)) return -1;
            gpm_mx = e.x; gpm_my = e.y;
        } else {
            struct pollfd p[2];

            p[0].fd = fileno(f); p[0].events = POLLIN; p[0].revents = 0;
            p[1].fd = gpm_fd;    p[1].events = POLLIN; p[1].revents = 0;
            if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; return -1; }
            if (p[0].revents) return fgetc(f);
            if (!p[1].revents) continue;
            r = Gpm_GetEvent(&e);
            if (r <= 0) return fgetc(f);     /* no server any more: just keys */
        }
        if (gpm_handler && (r = gpm_handler(&e, gpm_data)) != 0) return r;
    }
}
