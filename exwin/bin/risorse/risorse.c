/* =============================================================================
 * exwin/bin/risorse/risorse.c
 * EX-OS — Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * Gestione risorse (voce 143, 6 December 2026): what the machine is doing.
 *
 *   Processi      name, pid, user, CPU, memory, priority, threads; a click
 *                 on a heading sorts; right button: Priorita', Chiudi,
 *                 Termina
 *   Prestazioni   graphs of the last 60 samples: CPU, RAM, virtual memory
 *                 (the swap area), disk, network, GPU (the 2D engine)
 *   Utenti        every user with processes: how many, CPU, memory
 *
 *     risorse              the window
 *     risorse -prestazioni opens on the graphs (the taskbar clock's menu)
 *
 * WHERE THE NUMBERS COME FROM, all already in the system:
 *   /proc/stat, /proc/meminfo     CPU ticks, memory, swap
 *   /proc/PID/stat                CPU time, nice, threads, rss (kernel 0.385)
 *   /proc/disco                   per-disk sectors and busy milliseconds
 *   ip.drv IP_MSG_STATO           bytes through the card (ip.drv 0.030)
 *   accel2d ACC_MSG_INFO          the 2D engine's busy TSC (voce 143 D5)
 *
 * ! THE PERMISSIONS ARE THE KERNEL'S (D6). Termina is kill(SIGKILL): a user
 * stops only their own processes, root every one but init - drivers and
 * services run as root. Raising a priority is root's too. Here the answer
 * is turned into words on the status line. Another user's /proc/PID is
 * 0400: their processes show with the name only.
 *
 * ! CHIUDI ASKS, TERMINA DOES NOT (D7, the user: "Chiudi avvia la procedura di
 * chiusura del programma, Termina fa il kill"). Chiudi sends the X button
 * to every window of the process (WIN_MSG_CHIUDI, wserver 0.029), so the
 * program can ask to save; a process without windows gets SIGTERM, the
 * same request in its language.
 * ============================================================================= */

#include "libc.h"
#include "dirent.h"
#include <stdarg.h>
#include "pwd.h"
#include "exwin.h"
#include "kbd_proto.h"
#include "win_proto.h"
#include "ip_proto.h"
#include "accel_proto.h"

#define VERSIONE_APP "0.001"
EX_VERSIONE("risorse", VERSIONE_APP);

#define FIN_W       700
#define FIN_H       480
#define MENU_H      20
#define TAB_Y       (MENU_H + 4)
#define TAB_H       24
#define TESTA_Y     (TAB_Y + TAB_H + 4)
#define TESTA_H     20
#define STATO_H     20
#define CAR         8               /* the list's font: 8 pixels a character */
#define STORIA      60

#define ID_TAB      10
#define ID_LISTA    11
#define ID_UTENTI   12
#define ID_TESTA    20              /* 20 + column */
#define ID_ESCI     40
#define ID_VEL      50              /* 50 + index of g_vel */
#define ID_INFO     60

/* the columns of Processi, in characters */
enum { C_NOME, C_PID, C_UTENTE, C_CPU, C_MEM, C_PRIO, C_FILI, C_N };
static const char *const g_col_nome[C_N] = { "Nome", "PID", "Utente", "CPU", "Memoria", "Priorita'", "Fili" };
static const int g_col_larg[C_N] = { 20, 7, 11, 7, 11, 11, 5 };

static const unsigned int g_vel[] = { 500, 1000, 2000, 5000 };
static const char *const g_vel_nome[] = { "Ogni mezzo secondo", "Ogni secondo", "Ogni 2 secondi", "Ogni 5 secondi" };
#define N_VEL 4

typedef struct {
    int                pid, uid, nice, fili, leggibile, visto, zombie;
    char               nome[32];
    unsigned long long tick, tick_prima;
    unsigned int       rss;            /* pages */
    unsigned int       cpu_mille;      /* CPU share in thousandths of the machine */
} Proc;

typedef struct {
    int          uid, processi;
    unsigned int cpu_mille;
    unsigned long long kb;
} Utente;

static ExWindow     g_f, g_menu, g_tab, g_lista, g_utenti, g_stato;
static ExWindow     g_testa[C_N], g_testa_u;
static int          g_scheda = 0, g_vel_i = 1, g_w = FIN_W, g_h = FIN_H;
static int          g_ordina = C_CPU, g_rovescia = 1;

static Proc        *g_p;
static int          g_np, g_cap;
static int         *g_ordine;          /* the rows of the list, as indexes of g_p */
static Utente       g_u[64];
static int          g_nu;

/* the machine, sample by sample */
static unsigned long long g_cpu_usati, g_cpu_ozio, g_dcpu;   /* g_dcpu: ticks of the last interval, all CPUs */
static unsigned long long g_mem_tot, g_mem_lib, g_swap_tot, g_swap_lib;
static unsigned long long g_dsk_sett, g_dsk_ms, g_net_in, g_net_out;
static unsigned long long g_gpu_motore, g_gpu_ora;
static unsigned int       g_ms_prima;
static int                g_primo_giro = 1, g_gpu_c_e = 0, g_net_c_e = 0;
static char               g_gpu_nome[16];

/* the six graphs: 0..1000 per sample */
enum { G_CPU, G_RAM, G_VIRT, G_DISCO, G_RETE, G_GPU, G_N };
static unsigned short g_storia[G_N][STORIA];
static char           g_dida[G_N][64];
static unsigned long long g_rete_max = 1;   /* the network graph's scale: the most seen, B/s */

/* -----------------------------------------------------------------------------
 * Reading files of /proc
 * --------------------------------------------------------------------------- */
static int leggi_file(const char *percorso, char *buf, int max)
{
    int fd = open(percorso, O_RDONLY), n, tot = 0;

    if (fd < 0) return -1;
    while (tot < max - 1 && (n = (int)read(fd, buf + tot, (size_t)(max - 1 - tot))) > 0) tot += n;
    close(fd);
    buf[tot] = '\0';
    return tot;
}

static unsigned long long numero(const char **s)
{
    unsigned long long v = 0;
    int meno = 0;

    while (**s == ' ' || **s == '\t') (*s)++;
    if (**s == '-') { meno = 1; (*s)++; }
    while (**s >= '0' && **s <= '9') { v = v * 10u + (unsigned long long)(**s - '0'); (*s)++; }
    return meno ? (unsigned long long)(-(long long)v) : v;
}

static unsigned long long campo_kb(const char *testo, const char *nome)
{
    const char *p = strstr(testo, nome);

    if (!p) return 0;
    p += strlen(nome);
    return numero(&p);
}

/* a / b for rates and shares: programs link without libgcc, so no 64-bit
 * division at 32 bit (__udivdi3); a double keeps 53 bits, plenty here */
static unsigned long long quota(unsigned long long a, unsigned long long b)
{
    if (b == 0) return 0;
    return (unsigned long long)(long long)((double)(long long)a / (double)(long long)b);
}

static unsigned int ora_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned int)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

/* -----------------------------------------------------------------------------
 * The processes
 * --------------------------------------------------------------------------- */
static Proc *trova(int pid)
{
    int i;

    for (i = 0; i < g_np; i++) if (g_p[i].pid == pid) return &g_p[i];
    return 0;
}

static Proc *nuovo(int pid)
{
    Proc *p;

    if (g_np == g_cap) {
        int   cap = g_cap ? g_cap * 2 : 128;
        Proc *v = (Proc *)realloc(g_p, (size_t)cap * sizeof(Proc));
        int  *o = (int *)realloc(g_ordine, (size_t)cap * sizeof(int));

        if (!v || !o) { if (v) g_p = v; if (o) g_ordine = o; return 0; }
        g_p = v; g_ordine = o; g_cap = cap;
    }
    p = &g_p[g_np++];
    memset(p, 0, sizeof(*p));
    p->pid = pid;
    return p;
}

/* "pid (name) S ppid ..." : the fields after the name, from 1 (the state) */
static void leggi_stat(Proc *p)
{
    char        per[48], buf[512];
    const char *s, *fine;
    int         k;
    unsigned long long v[24];

    p->zombie = 0;
    snprintf(per, sizeof(per), "/proc/%d/stat", p->pid);
    if (leggi_file(per, buf, sizeof(buf)) <= 0) { p->leggibile = 0; return; }
    s = strchr(buf, '(');
    fine = strrchr(buf, ')');
    if (!s || !fine || fine < s) { p->leggibile = 0; return; }
    k = (int)(fine - s - 1);
    if (k > (int)sizeof(p->nome) - 1) k = (int)sizeof(p->nome) - 1;
    memcpy(p->nome, s + 1, (size_t)k);
    p->nome[k] = '\0';
    s = fine + 2;
    p->zombie = (*s == 'Z');               /* ended, its parent has not collected it */
    s++;                                   /* the state letter */
    for (k = 0; k < 22; k++) v[k] = numero(&s);
    /* after the state: ppid pgrp session tty tpgid flags minflt cminflt
     * majflt cmajflt utime stime cutime cstime priority nice threads
     * itrealvalue starttime vsize rss */
    p->tick = v[10] + v[11];
    p->nice = (int)(long long)v[15];
    p->fili = (int)v[16];
    p->rss  = (unsigned int)v[20];
    p->leggibile = 1;
}

static void leggi_processi(void)
{
    DIR           *d = opendir("/proc");
    struct dirent *e;
    int            i, j;

    for (i = 0; i < g_np; i++) g_p[i].visto = 0;
    if (d) {
        while ((e = readdir(d)) != 0) {
            const char *s = e->d_name;
            int         pid = 0;
            Proc       *p;
            struct stat st;
            char        per[32];

            if (*s < '0' || *s > '9') continue;
            while (*s >= '0' && *s <= '9') pid = pid * 10 + (*s++ - '0');
            if (*s) continue;
            p = trova(pid);
            if (!p) { p = nuovo(pid); if (!p) break; p->tick_prima = (unsigned long long)-1; }
            p->visto = 1;
            snprintf(per, sizeof(per), "/proc/%d", pid);
            p->uid = stat(per, &st) == 0 ? (int)st.st_uid : -1;
            leggi_stat(p);
            if (!p->leggibile && !p->nome[0]) snprintf(p->nome, sizeof(p->nome), "(pid %d)", pid);
        }
        closedir(d);
    }
    /* the ones gone, and the zombies (a process that ended and waits for its
     * parent: nothing left to stop, as Windows does not list it) */
    for (i = j = 0; i < g_np; i++) {
        if (!g_p[i].visto || g_p[i].zombie) continue;
        if (j != i) g_p[j] = g_p[i];
        j++;
    }
    g_np = j;
    for (i = 0; i < g_np; i++) {
        Proc *p = &g_p[i];
        unsigned long long dt = 0;

        if (p->leggibile && p->tick_prima != (unsigned long long)-1 && p->tick >= p->tick_prima)
            dt = p->tick - p->tick_prima;
        p->cpu_mille = g_dcpu ? (unsigned int)quota(dt * 1000u, g_dcpu) : 0;
        if (p->cpu_mille > 1000) p->cpu_mille = 1000;
        p->tick_prima = p->leggibile ? p->tick : (unsigned long long)-1;
    }
}

static const char *utente_di(int uid, char *buf, unsigned int max)
{
    struct passwd *pw;

    if (uid < 0) { snprintf(buf, max, "?"); return buf; }
    pw = getpwuid((uid_t)uid);
    if (pw && pw->pw_name && pw->pw_name[0]) snprintf(buf, max, "%s", pw->pw_name);
    else snprintf(buf, max, "%d", uid);
    return buf;
}

static const char *nome_prio(int nice)
{
    if (nice < 0)   return "alta";
    if (nice == 0)  return "normale";
    if (nice <= 10) return "bassa";
    return "minima";
}

static void kb_testo(unsigned long long kb, char *buf, unsigned int max)
{
    if (kb >= 10u * 1024u * 1024u) snprintf(buf, max, "%llu GB", kb / (1024u * 1024u));
    else if (kb >= 10u * 1024u)    snprintf(buf, max, "%llu MB", kb / 1024u);
    else                           snprintf(buf, max, "%llu KB", kb);
}

/* bytes per second, in the unit that shows a number */
static void velocita(unsigned long long b_s, char *buf, unsigned int max)
{
    if (b_s >= 10u * 1024u * 1024u) snprintf(buf, max, "%llu MB/s", b_s >> 20);
    else if (b_s >= 10u * 1024u)    snprintf(buf, max, "%llu KB/s", b_s >> 10);
    else                            snprintf(buf, max, "%llu B/s", b_s);
}

static int confronta(int a, int b)
{
    const Proc *x = &g_p[a], *y = &g_p[b];
    long long   d = 0;

    switch (g_ordina) {
    case C_NOME:   d = strcmp(x->nome, y->nome); break;
    case C_PID:    d = x->pid - y->pid; break;
    case C_UTENTE: d = x->uid - y->uid; break;
    case C_CPU:    d = (long long)x->cpu_mille - y->cpu_mille; if (!d) d = (long long)(x->tick - y->tick); break;
    case C_MEM:    d = (long long)x->rss - y->rss; break;
    case C_PRIO:   d = y->nice - x->nice; break;
    case C_FILI:   d = x->fili - y->fili; break;
    }
    if (!d) d = x->pid - y->pid;
    return g_rovescia ? (d > 0 ? -1 : d < 0) : (d > 0 ? 1 : -(d < 0));
}

static void ordina(void)
{
    int i, j;

    for (i = 0; i < g_np; i++) g_ordine[i] = i;
    for (i = 1; i < g_np; i++) {                 /* insertion: a few hundred rows */
        int k = g_ordine[i];

        for (j = i; j > 0 && confronta(g_ordine[j - 1], k) > 0; j--) g_ordine[j] = g_ordine[j - 1];
        g_ordine[j] = k;
    }
}

/* the text of a row, columns padded with spaces */
static void colonna(char *riga, int *pos, int col, const char *s, int destra)
{
    int l = (int)strlen(s), w = g_col_larg[col] - 1, i;

    if (l > w) l = w;
    if (destra) { for (i = 0; i < w - l; i++) riga[(*pos)++] = ' '; }
    memcpy(riga + *pos, s, (size_t)l); *pos += l;
    if (!destra) { for (i = l; i < w; i++) riga[(*pos)++] = ' '; }
    riga[(*pos)++] = ' ';
    riga[*pos] = '\0';
}

static void riempi_lista(void)
{
    unsigned int sel = ex_list_count(g_lista) ? ex_list_get_selected(g_lista) : 0;
    int          pid_scelto = -1, i, nuova_sel = -1;

    if (sel < (unsigned int)g_np && ex_list_count(g_lista)) {
        const char *t = ex_list_text(g_lista, sel);

        if (t && (int)strlen(t) > g_col_larg[C_NOME]) pid_scelto = atoi(t + g_col_larg[C_NOME]);
    }
    ordina();
    for (i = 0; i < g_np; i++) {
        Proc *p = &g_p[g_ordine[i]];
        char  riga[160], b[32];
        int   pos = 0;

        riga[0] = '\0';
        colonna(riga, &pos, C_NOME, p->nome, 0);
        snprintf(b, sizeof(b), "%d", p->pid);                 colonna(riga, &pos, C_PID, b, 1);
        riga[pos++] = ' '; riga[pos] = '\0';
        colonna(riga, &pos, C_UTENTE, utente_di(p->uid, b, sizeof(b)), 0);
        if (p->leggibile) {
            snprintf(b, sizeof(b), "%u,%u%%", p->cpu_mille / 10u, p->cpu_mille % 10u);
            colonna(riga, &pos, C_CPU, b, 1);
            kb_testo((unsigned long long)p->rss * 4u, b, sizeof(b));
            colonna(riga, &pos, C_MEM, b, 1);
            riga[pos++] = ' '; riga[pos] = '\0';
            colonna(riga, &pos, C_PRIO, nome_prio(p->nice), 0);
            snprintf(b, sizeof(b), "%d", p->fili);            colonna(riga, &pos, C_FILI, b, 1);
        }
        if ((unsigned int)i < ex_list_count(g_lista)) ex_list_set_text(g_lista, (unsigned int)i, riga);
        else ex_list_add(g_lista, riga);
        if (p->pid == pid_scelto) nuova_sel = i;
    }
    ex_list_truncate(g_lista, (unsigned int)g_np);
    if (nuova_sel >= 0 && (unsigned int)nuova_sel != sel) ex_list_select(g_lista, (unsigned int)nuova_sel);
}

static void riempi_utenti(void)
{
    int i, j;

    g_nu = 0;
    for (i = 0; i < g_np; i++) {
        Proc *p = &g_p[i];

        /* the kernel's idle task is nobody's work (Windows: System Idle) */
        if (p->pid == 1 && strcmp(p->nome, "idle") == 0) continue;
        for (j = 0; j < g_nu && g_u[j].uid != p->uid; j++) ;
        if (j == g_nu) {
            if (g_nu == (int)(sizeof(g_u) / sizeof(g_u[0]))) continue;
            memset(&g_u[g_nu], 0, sizeof(Utente));
            g_u[g_nu++].uid = p->uid;
        }
        g_u[j].processi++;
        g_u[j].cpu_mille += p->cpu_mille;
        g_u[j].kb += (unsigned long long)p->rss * 4u;
    }
    for (i = 0; i < g_nu; i++) {
        char riga[128], nome[32], kb[24];

        kb_testo(g_u[i].kb, kb, sizeof(kb));
        snprintf(riga, sizeof(riga), "%-20s %9d %6u,%u%% %11s",
                 utente_di(g_u[i].uid, nome, sizeof(nome)), g_u[i].processi,
                 (g_u[i].cpu_mille > 1000 ? 1000 : g_u[i].cpu_mille) / 10u,
                 (g_u[i].cpu_mille > 1000 ? 1000 : g_u[i].cpu_mille) % 10u, kb);
        if ((unsigned int)i < ex_list_count(g_utenti)) ex_list_set_text(g_utenti, (unsigned int)i, riga);
        else ex_list_add(g_utenti, riga);
    }
    ex_list_truncate(g_utenti, (unsigned int)g_nu);
}

/* -----------------------------------------------------------------------------
 * The machine: CPU, memory, disk, network, GPU
 * --------------------------------------------------------------------------- */
static void storia_metti(int g, unsigned int v)
{
    memmove(&g_storia[g][0], &g_storia[g][1], (STORIA - 1) * sizeof(g_storia[g][0]));
    g_storia[g][STORIA - 1] = (unsigned short)(v > 1000 ? 1000 : v);
}

static unsigned int       g_ricevuto_pid;
static unsigned int       g_ricevuto_tipo;
static int filtro_risposta(const IpcMessage *m, void *dato)
{
    (void)dato;
    return (m->sender_pid == g_ricevuto_pid && m->tipo == g_ricevuto_tipo) ? IPC_MIO : IPC_ALTRUI;
}

/* one question to a service, the answer by its sender and type: the window
 * server's events stay on the shelf for the message loop */
static int chiedi(int pid, unsigned int tipo, const void *dati, unsigned int len,
                  unsigned int tipo_r, void *buf, unsigned int max)
{
    IpcMessage meta;
    int        n;

    if (pid <= 0 || ipc_send((unsigned int)pid, tipo, dati, len) < 0) return -1;
    g_ricevuto_pid = (unsigned int)pid;
    g_ricevuto_tipo = tipo_r;
    n = ipc_scegli(filtro_risposta, 0, &meta, buf, max, 300);
    return n < 0 ? -1 : (int)meta.len;
}

static void leggi_macchina(void)
{
    char               buf[4096];
    const char        *s;
    unsigned int       ora = ora_ms(), dms = ora - g_ms_prima;
    unsigned long long usati = 0, ozio = 0, du, doz;

    if (dms == 0) dms = 1;

    /* CPU: "cpu  usati 0 0 ozio ..." */
    if (leggi_file("/proc/stat", buf, sizeof(buf)) > 0 && strncmp(buf, "cpu ", 4) == 0) {
        s = buf + 4;
        usati = numero(&s); numero(&s); numero(&s); ozio = numero(&s);
    }
    du  = usati >= g_cpu_usati ? usati - g_cpu_usati : 0;
    doz = ozio >= g_cpu_ozio ? ozio - g_cpu_ozio : 0;
    g_dcpu = du + doz;
    g_cpu_usati = usati; g_cpu_ozio = ozio;
    if (!g_primo_giro) {
        unsigned int v = g_dcpu ? (unsigned int)quota(du * 1000u, g_dcpu) : 0;

        storia_metti(G_CPU, v);
        snprintf(g_dida[G_CPU], sizeof(g_dida[G_CPU]), "%u%%", v / 10u);
    }

    /* memory and swap */
    if (leggi_file("/proc/meminfo", buf, sizeof(buf)) > 0) {
        g_mem_tot  = campo_kb(buf, "MemTotal:");
        g_mem_lib  = campo_kb(buf, "MemAvailable:");
        g_swap_tot = campo_kb(buf, "SwapTotal:");
        g_swap_lib = campo_kb(buf, "SwapFree:");
    }
    {
        unsigned long long usata = g_mem_tot > g_mem_lib ? g_mem_tot - g_mem_lib : 0;
        char a[24], b[24];

        storia_metti(G_RAM, g_mem_tot ? (unsigned int)quota(usata * 1000u, g_mem_tot) : 0);
        kb_testo(usata, a, sizeof(a)); kb_testo(g_mem_tot, b, sizeof(b));
        snprintf(g_dida[G_RAM], sizeof(g_dida[G_RAM]), "%s di %s", a, b);
        if (g_swap_tot) {
            usata = g_swap_tot > g_swap_lib ? g_swap_tot - g_swap_lib : 0;
            storia_metti(G_VIRT, (unsigned int)quota(usata * 1000u, g_swap_tot));
            kb_testo(usata, a, sizeof(a)); kb_testo(g_swap_tot, b, sizeof(b));
            snprintf(g_dida[G_VIRT], sizeof(g_dida[G_VIRT]), "%s di %s su disco", a, b);
        } else {
            storia_metti(G_VIRT, 0);
            snprintf(g_dida[G_VIRT], sizeof(g_dida[G_VIRT]), "nessuna area di scambio");
        }
    }

    /* disk: "hdN letture settori ms max scritture settori ms max ..." */
    {
        unsigned long long sett = 0, ms = 0;

        if (leggi_file("/proc/disco", buf, sizeof(buf)) > 0) {
            for (s = buf; *s; ) {
                unsigned long long v[8];
                int k;

                if (strncmp(s, "hd", 2) != 0) break;
                s += 2; numero(&s);
                for (k = 0; k < 8; k++) v[k] = numero(&s);
                sett += v[1] + v[5];
                ms   += v[2] + v[6];
                while (*s && *s != '\n') s++;
                if (*s) s++;
            }
        }
        if (!g_primo_giro) {
            unsigned long long ds = sett >= g_dsk_sett ? sett - g_dsk_sett : 0;
            unsigned long long dm = ms >= g_dsk_ms ? ms - g_dsk_ms : 0;
            unsigned int attivo = (unsigned int)quota(dm * 1000u, dms);

            char v[24];

            storia_metti(G_DISCO, attivo);
            velocita(quota(ds * 512000u, dms), v, sizeof(v));
            snprintf(g_dida[G_DISCO], sizeof(g_dida[G_DISCO]), "attivo %u%%, %s",
                     (attivo > 1000 ? 1000 : attivo) / 10u, v);
        }
        g_dsk_sett = sett; g_dsk_ms = ms;
    }

    /* network: the bytes through the card (ip.drv 0.030) */
    {
        unsigned char r[IPC_MSG_MAX_DATA];
        int           n = chiedi(ipc_lookup(IP_SERVIZIO), IP_MSG_STATO, 0, 0, IP_MSG_STATO_R, r, sizeof(r));

        if (n >= (int)sizeof(IpStato)) {
            IpStato st;
            IP_STATO_COPIA(&st, r, (unsigned int)n);
            if (g_net_c_e) {
                unsigned long long di = st.eth_byte_ricevuti - g_net_in, du2 = st.eth_byte_inviati - g_net_out;
                unsigned long long bs = quota((di + du2) * 1000u, dms);

                if (bs > g_rete_max) g_rete_max = bs;
                storia_metti(G_RETE, (unsigned int)quota(bs * 1000u, g_rete_max));
                char vg[24], vs[24];

                velocita(quota(di * 1000u, dms), vg, sizeof(vg));
                velocita(quota(du2 * 1000u, dms), vs, sizeof(vs));
                snprintf(g_dida[G_RETE], sizeof(g_dida[G_RETE]), "giu' %s, su %s", vg, vs);
            }
            g_net_in = st.eth_byte_ricevuti; g_net_out = st.eth_byte_inviati;
            g_net_c_e = 1;
        } else {
            storia_metti(G_RETE, 0);
            snprintf(g_dida[G_RETE], sizeof(g_dida[G_RETE]),
                     n < 0 ? "rete spenta" : "ip.drv prima della 0.030: niente byte");
            g_net_c_e = 0;
        }
    }

    /* GPU: the 2D engine's busy share between two answers */
    {
        AccInfo inf;
        int     me = getpid(), n;

        memset(&inf, 0, sizeof(inf));
        n = chiedi(ipc_lookup(ACC_SERVIZIO), ACC_MSG_INFO, &me, sizeof(me), ACC_MSG_INFO_R, &inf, sizeof(inf));
        if (n >= (int)sizeof(inf) && inf.tsc_ora) {
            memcpy(g_gpu_nome, inf.nome, sizeof(g_gpu_nome));
            g_gpu_nome[sizeof(g_gpu_nome) - 1] = '\0';
            if (g_gpu_c_e && inf.tsc_ora > g_gpu_ora) {
                unsigned long long dm = inf.tsc_motore - g_gpu_motore, dt = inf.tsc_ora - g_gpu_ora;
                unsigned int v = (unsigned int)quota(dm * 1000u, dt);

                storia_metti(G_GPU, v);
                snprintf(g_dida[G_GPU], sizeof(g_dida[G_GPU]), "%s, motore 2D %u%%, %u richieste",
                         g_gpu_nome, (v > 1000 ? 1000 : v) / 10u, inf.servite);
            }
            g_gpu_motore = inf.tsc_motore; g_gpu_ora = inf.tsc_ora;
            g_gpu_c_e = 1;
        } else {
            storia_metti(G_GPU, 0);
            snprintf(g_dida[G_GPU], sizeof(g_dida[G_GPU]),
                     n < 0 ? "nessun motore 2D: disegna la CPU" : "driver senza misura del motore");
            g_gpu_c_e = 0;
        }
    }

    g_ms_prima = ora;
    g_primo_giro = 0;
}

/* -----------------------------------------------------------------------------
 * Drawing the graphs
 * --------------------------------------------------------------------------- */
static const char *const g_gnome[G_N] = { "CPU", "Memoria (RAM)", "Memoria virtuale", "Disco", "Rete", "GPU" };
static const unsigned int g_gcol[G_N] = { 0x0040C060, 0x004080E0, 0x00A060E0, 0x00E0A030, 0x0030B0C0, 0x00E05050 };

static void grafico(int g, int x, int y, int w, int h)
{
    unsigned int fondo = 0x00102030, griglia = 0x00283848, c = g_gcol[g];
    int          gx = x, gy = y + 18, gw = w, gh = h - 36, i, k;

    ex_draw_text(g_f, x, y, g_gnome[g], ex_tema_colore(EX_TC_TESTO));
    ex_fill_rect(g_f, gx, gy, gw, gh, fondo);
    for (k = 1; k < 4; k++) ex_fill_rect(g_f, gx, gy + gh * k / 4, gw, 1, griglia);
    for (k = 1; k < 6; k++) ex_fill_rect(g_f, gx + gw * k / 6, gy, 1, gh, griglia);
    {
        int prima = -1;

        for (i = 0; i < STORIA; i++) {
            int x0 = gx + (gw - 1) * i / (STORIA - 1);
            int x1 = gx + (gw - 1) * (i + 1) / (STORIA - 1);
            int yv = gy + gh - 1 - (int)((unsigned int)(gh - 1) * g_storia[g][i] / 1000u);

            if (i < STORIA - 1) ex_fill_rect(g_f, x0, yv + 1, x1 - x0 + 1, gy + gh - yv - 1, (c >> 2) & 0x003F3F3F);
            if (prima >= 0) {
                int a = prima < yv ? prima : yv, b = prima < yv ? yv : prima;
                ex_fill_rect(g_f, x0, a, 2, b - a + 1, c);
            }
            if (i < STORIA - 1) ex_fill_rect(g_f, x0, yv, x1 - x0 + 1, 2, c);
            prima = yv;
        }
    }
    ex_draw_sunken(g_f, gx - 1, gy - 1, gw + 2, gh + 2);
    ex_draw_text(g_f, x, gy + gh + 2, g_dida[g], ex_tema_colore(EX_TC_TESTO));
}

static void disegna(void)
{
    ex_fill_rect(g_f, 0, 0, g_w, g_h, ex_tema_colore(EX_TC_FONDO));
    ex_draw_children(g_f);
    if (g_scheda == 1) {
        int top = TESTA_Y, alto = g_h - STATO_H - 4 - top, cw = (g_w - 30) / 2, ch = alto / 3, g;

        for (g = 0; g < G_N; g++)
            grafico(g, 10 + (g % 2) * (cw + 10), top + (g / 2) * ch, cw, ch - 6);
    }
    ex_update(g_f);
}

/* -----------------------------------------------------------------------------
 * Layout and the tabs
 * --------------------------------------------------------------------------- */
static void disponi(void)
{
    int c, x = 6 + (int)ex_list_margin(g_lista);
    int lista_y = TESTA_Y + TESTA_H, lista_h = g_h - lista_y - STATO_H - 4;

    ex_resize(g_tab, g_w - 12, TAB_H);
    for (c = 0; c < C_N; c++) {
        int w = g_col_larg[c] * CAR + ((c == C_PID || c == C_MEM) ? CAR : 0);

        ex_move(g_testa[c], x, TESTA_Y);
        ex_resize(g_testa[c], w, TESTA_H);
        x += w;
    }
    ex_move(g_lista, 6, lista_y);   ex_resize(g_lista, g_w - 12, lista_h);
    ex_move(g_testa_u, 6, TESTA_Y); ex_resize(g_testa_u, g_w - 12, TESTA_H);
    ex_move(g_utenti, 6, lista_y);  ex_resize(g_utenti, g_w - 12, lista_h);
    ex_move(g_stato, 6, g_h - STATO_H); ex_resize(g_stato, g_w - 12, STATO_H - 2);
}

static void mostra_scheda(int s)
{
    int c;

    g_scheda = s;
    for (c = 0; c < C_N; c++) ex_set_visible(g_testa[c], s == 0);
    ex_set_visible(g_lista, s == 0);
    ex_set_visible(g_testa_u, s == 2);
    ex_set_visible(g_utenti, s == 2);
    if (g_tab && ex_item_get_selected(g_tab) != (unsigned int)s) ex_item_select(g_tab, (unsigned int)s);
}

static void testate(void)
{
    int c;

    for (c = 0; c < C_N; c++) {
        char t[32];

        snprintf(t, sizeof(t), "%s%s", g_col_nome[c], c == g_ordina ? (g_rovescia ? " v" : " ^") : "");
        ex_set_text(g_testa[c], t);
    }
}

static void stato(const char *fmt, ...)
{
    char    b[160];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    ex_set_text(g_stato, b);
}

static void giro(void)
{
    leggi_macchina();
    leggi_processi();
    riempi_lista();
    riempi_utenti();
}

/* -----------------------------------------------------------------------------
 * The right button: priority, close, terminate
 * --------------------------------------------------------------------------- */
static Proc *scelto(void)
{
    unsigned int sel;
    const char  *t;

    if (!ex_list_count(g_lista)) return 0;
    sel = ex_list_get_selected(g_lista);
    t = ex_list_text(g_lista, sel);
    if (!t || (int)strlen(t) <= g_col_larg[C_NOME]) return 0;
    return trova(atoi(t + g_col_larg[C_NOME]));
}

static int ha_finestre(int pid)
{
    ExWindowEntry v[128];
    int           n = ex_list_windows(v, 128), i;

    for (i = 0; i < n; i++) if ((int)v[i].pid == pid) return 1;
    return 0;
}

static void errore_di(const char *cosa, Proc *p)
{
    if (errno == EPERM) stato("%s %s (%d): non e' tuo, o e' init - serve root", cosa, p->nome, p->pid);
    else if (errno == ESRCH) stato("%s %s (%d): il processo non c'e' piu'", cosa, p->nome, p->pid);
    else stato("%s %s (%d): errore %d", cosa, p->nome, p->pid, errno);
}

static void chiudi(Proc *p)
{
    if (ha_finestre(p->pid)) {
        WinRegione r;
        const char *srv = getenv("EXWIN_SERVER");
        int         pid_srv = ipc_lookup(srv && srv[0] ? srv : WIN_SERVIZIO);

        memset(&r, 0, sizeof(r));
        r.x = (unsigned int)p->pid;
        if (pid_srv > 0 && ipc_send((unsigned int)pid_srv, WIN_MSG_CHIUDI, &r, sizeof(r)) == 0)
            stato("Chiudi: chiesto a %s (%d) di chiudere le sue finestre", p->nome, p->pid);
        else
            stato("Chiudi: il server a finestre non risponde");
        return;
    }
    if (kill(p->pid, SIGTERM) == 0) stato("Chiudi: chiesto a %s (%d) di finire (TERM)", p->nome, p->pid);
    else errore_di("Chiudi", p);
}

static void menu_destro(int x, int y)
{
    static const char *const voci[] = {
        "Priorita' alta", "Priorita' normale", "Priorita' bassa", "Priorita' minima",
        "-", "Chiudi", "Termina"
    };
    static const int nice_di[] = { -10, 0, 10, 19 };
    Proc *p = scelto();
    int   k, pid;

    if (!p) return;
    /* ! BY PID AFTER THE MENU: the menu is modal, the timer goes on
     * refreshing g_p meanwhile, and a pointer taken before it pointed to
     * another process after it - Chiudi on fontprova closed exwin */
    pid = p->pid;
    k = ex_popup_menu(g_f, x, y, voci, 7);
    p = trova(pid);
    if (!p) { if (k >= 0) stato("Il processo %d non c'e' piu'", pid); return; }
    if (k >= 0 && k <= 3) {
        if (setpriority(PRIO_PROCESS, (unsigned int)p->pid, nice_di[k]) == 0)
            stato("%s (%d): priorita' %s", p->nome, p->pid, nome_prio(nice_di[k]));
        else
            errore_di("Priorita'", p);
    } else if (k == 5) {
        chiudi(p);
    } else if (k == 6) {
        if (kill(p->pid, SIGKILL) == 0) stato("Termina: %s (%d) chiuso subito", p->nome, p->pid);
        else errore_di("Termina", p);
    }
    giro();
    disegna();
}

/* -----------------------------------------------------------------------------
 * The choice of the refresh, kept in ~/.exwin/config/risorse.cfg
 * --------------------------------------------------------------------------- */
static const char *file_cfg(void)
{
    static char per[200];
    const char *home = getenv("HOME");

    snprintf(per, sizeof(per), "%s/.exwin/config/risorse.cfg", home && home[0] ? home : "");
    return per;
}

static void carica_cfg(void)
{
    char buf[256];
    const char *p;

    if (leggi_file(file_cfg(), buf, sizeof(buf)) <= 0) return;
    p = strstr(buf, "aggiorna=");
    if (p) {
        unsigned int ms = (unsigned int)atoi(p + 9);
        int i;

        for (i = 0; i < N_VEL; i++) if (g_vel[i] == ms) g_vel_i = i;
    }
}

static void salva_cfg(void)
{
    char  dir[200];
    FILE *f;
    const char *home = getenv("HOME");

    snprintf(dir, sizeof(dir), "%s/.exwin", home && home[0] ? home : "");
    mkdir(dir, 0755);
    snprintf(dir, sizeof(dir), "%s/.exwin/config", home && home[0] ? home : "");
    mkdir(dir, 0755);
    f = fopen(file_cfg(), "w");
    if (!f) return;
    fprintf(f, "# Gestione risorse: ogni quanti millisecondi si aggiorna\naggiorna=%u\n", g_vel[g_vel_i]);
    fclose(f);
}

static void segna_vel(void)
{
    int i;

    for (i = 0; i < N_VEL; i++) ex_menu_check(g_menu, ID_VEL + (unsigned int)i, i == g_vel_i);
    ex_set_timer(g_f, g_vel[g_vel_i]);
}

/* -----------------------------------------------------------------------------
 * The window procedure
 * --------------------------------------------------------------------------- */
static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        ex_quit(0);
        return 0;

    case EXM_TIMER:
        giro();
        if (g_scheda == 1) disegna();
        else if (!ex_redraw(g_scheda == 0 ? g_lista : g_utenti)) disegna();
        return EX_NO_REDRAW;

    case EXM_PAINT:
        disegna();
        return EX_NO_REDRAW;

    case EXM_SIZE:
        g_w = EX_X(lp); g_h = EX_Y(lp);
        disponi();
        disegna();
        return EX_NO_REDRAW;

    case EXM_KEY:
        if ((wp & KBD_KEY_MASK) == 27) { ex_quit(0); return 0; }
        if ((wp & KBD_KEY_MASK) == KBD_K_DEL && g_scheda == 0) {
            Proc *p = scelto();
            if (p) chiudi(p);
            return 0;
        }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_RIGHT_CLICK:
        if ((ExWindow)wp == g_lista || wp == ID_LISTA) { menu_destro(EX_X(lp), EX_Y(lp)); return EX_NO_REDRAW; }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_COMMAND:
        if (wp == ID_TAB) { mostra_scheda((int)lp); disegna(); return EX_NO_REDRAW; }
        if (wp >= ID_TESTA && wp < ID_TESTA + C_N) {
            int c = (int)(wp - ID_TESTA);

            if (c == g_ordina) g_rovescia = !g_rovescia;
            else { g_ordina = c; g_rovescia = (c == C_CPU || c == C_MEM || c == C_FILI); }
            testate();
            riempi_lista();
            return 0;
        }
        if (wp >= ID_VEL && wp < ID_VEL + N_VEL) {
            g_vel_i = (int)(wp - ID_VEL);
            segna_vel();
            salva_cfg();
            stato("Aggiornamento: %s", g_vel_nome[g_vel_i]);
            return 0;
        }
        if (wp == ID_ESCI) { ex_quit(0); return 0; }
        if (wp == ID_INFO) {
            stato("Gestione risorse %s - ExWin %s. Tasto destro su un processo: priorita', Chiudi, Termina",
                  VERSIONE_APP, ex_version());
            return 0;
        }
        return 0;

    default:
        return ex_default_proc(f, msg, wp, lp);
    }
}

int main(int argc, char **argv)
{
    ExMsg        m;
    unsigned int sw = 0, sh = 0;
    int          i, prima = 0, c;

    for (i = 1; i < argc; i++)
        if (strcmp(argv[i], "-prestazioni") == 0) prima = 1;

    ex_screen_size(&sw, &sh);
    if (sw == 0) {
        printf("risorse: il server a finestre non risponde.\n");
        printf("         Avvialo con:  exwin\n");
        return 1;
    }
    carica_cfg();
    if ((int)sw < g_w + 20) g_w = (int)sw - 20;
    if ((int)sh < g_h + 60) g_h = (int)sh - 60;

    g_f = ex_create("window", "Gestione risorse", EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                    EX_AUTO, EX_AUTO, g_w, g_h, 0, 0, proc);
    if (!g_f) {
        printf("risorse: non riesco a creare la finestra\n");
        return 1;
    }

    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "File", "Esci\tEsc", ID_ESCI);
    for (i = 0; i < N_VEL; i++) ex_menu_add_item(g_menu, "Visualizza", g_vel_nome[i], ID_VEL + (unsigned int)i);
    ex_menu_add_item(g_menu, "?", "Informazioni su", ID_INFO);

    g_tab = ex_create("tab", "", EX_CHILD, 6, TAB_Y, g_w - 12, TAB_H, g_f, ID_TAB, 0);
    ex_item_add(g_tab, "Processi");
    ex_item_add(g_tab, "Prestazioni");
    ex_item_add(g_tab, "Utenti");
    for (c = 0; c < C_N; c++)
        g_testa[c] = ex_create("button", g_col_nome[c], EX_CHILD, 0, TESTA_Y, 40, TESTA_H, g_f,
                               ID_TESTA + (unsigned int)c, 0);
    g_lista  = ex_create("list", "", EX_CHILD, 6, 0, 100, 100, g_f, ID_LISTA, 0);
    g_testa_u = ex_create("label", "Utente               Processi     CPU     Memoria", EX_CHILD,
                          6, TESTA_Y, 100, TESTA_H, g_f, 0, 0);
    g_utenti = ex_create("list", "", EX_CHILD, 6, 0, 100, 100, g_f, ID_UTENTI, 0);
    g_stato  = ex_create("label", "", EX_CHILD, 6, 0, 100, 18, g_f, 0, 0);
    if (!g_tab || !g_lista || !g_utenti || !g_stato) {
        printf("risorse: non riesco a creare i controlli\n");
        return 1;
    }
    ex_track_windows(g_f);

    disponi();
    testate();
    giro();
    mostra_scheda(prima);
    stato("Tasto destro su un processo: priorita', Chiudi (chiede), Termina (subito)");
    segna_vel();
    disegna();

    while (ex_get_message(&m)) ex_dispatch(&m);
    return 0;
}
