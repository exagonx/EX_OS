/* =============================================================================
 * tools/prova-dl/prova-dl.c — the ELF loader of lib/libc_dl.c, inside EX-OS
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Built and run by tools/prova-dl/prova-dl.sh. Opens libuno.so (which needs
 * libdue.so, found through LD_LIBRARY_PATH) and checks what a shared object
 * needs: libc calls into the program, a dependency, a constructor, function
 * pointers, data through the GOT, thread-local variables per thread, dladdr,
 * dlclose, and the errors dlerror reports; dlinfo (D29).
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <pthread.h>
#include <link.h>

static int g_no;

static void ok(const char *cosa, int va)
{
    printf("  %s  %s\n", va ? "[OK]" : "[NO]", cosa);
    if (!va) g_no++;
}

static int (*g_tls)(int);

/* dl_iterate_phdr (D29): who is listed, and whether its PT_LOAD holds a
 * function we know is there */
typedef struct { int n, programma, uno, due, uno_ok, adds; const void *cerca; void *uno_tls; } Giro;

static int giro(struct dl_phdr_info *i, size_t dim, void *d)
{
    Giro *g = (Giro *)d;
    int   k, dentro = 0;

    if (dim < sizeof(*i)) return 1;
    for (k = 0; k < i->dlpi_phnum; k++) {
        uintptr_t a = (uintptr_t)i->dlpi_addr + (uintptr_t)i->dlpi_phdr[k].p_vaddr;

        if (i->dlpi_phdr[k].p_type == PT_LOAD && (uintptr_t)g->cerca >= a &&
            (uintptr_t)g->cerca < a + (uintptr_t)i->dlpi_phdr[k].p_memsz) dentro = 1;
    }
    g->n++;
    g->adds = (int)i->dlpi_adds;
    if (g->n == 1 && i->dlpi_name[0] == 0 && i->dlpi_phnum > 0) g->programma = 1;
    if (strstr(i->dlpi_name, "libuno.so")) { g->uno = 1; g->uno_ok = dentro; g->uno_tls = i->dlpi_tls_data; }
    if (strstr(i->dlpi_name, "libdue.so")) g->due = 1;
    printf("        %s  base %p  %d phdr%s\n", i->dlpi_name[0] ? i->dlpi_name : "(il programma)",
           (void *)(uintptr_t)i->dlpi_addr, (int)i->dlpi_phnum, dentro ? "  <- uno_copia" : "");
    return 0;
}

static void *filo(void *arg)
{
    int a = g_tls(10), b = g_tls(1);           /* its own copy, starting at 5 */
    *(int *)arg = (a == 15 && b == 16);
    return 0;
}

int main(int argc, char **argv)
{
    const char *dove = argc > 1 ? argv[1] : "/disk/libuno.so";
    void       *h = dlopen(dove, RTLD_NOW), *p;
    Dl_info     di;
    pthread_t   t;
    int         buono = 0;

    printf("prova-dl: dlopen of a real ELF shared object\n");
    ok(h ? "dlopen libuno.so (and its DT_NEEDED libdue.so)" : dlerror(), h != 0);
    if (!h) { printf("prova-dl: %d NO\n", g_no); return 1; }

    ok("the constructor ran (DT_INIT_ARRAY)",
       ((int (*)(void))dlsym(h, "uno_avviata"))() == 1234);
    ok("a dependency's function and data, a table of pointers (88)",
       ((int (*)(void))dlsym(h, "uno_somma"))() == 88);
    {
        char *s = ((char *(*)(const char *))dlsym(h, "uno_copia"))("ciao");
        ok("malloc and sprintf of the program, called from the library", s && strcmp(s, "[ciao]") == 0);
        free(s);                               /* the same heap: freed here */
    }
    ok("dlsym finds a symbol of the dependency through the handle", dlsym(h, "doppio") != 0);
    g_tls = (int (*)(int))dlsym(h, "uno_tls");
    ok("__thread in the library: 5 + 3 = 8", g_tls(3) == 8);
    pthread_create(&t, 0, filo, &buono);
    pthread_join(t, 0);
    ok("__thread: another thread has its own copy (15, 16)", buono);
    ok("__thread: this thread still has 8 + 1", g_tls(1) == 9);

    p = dlsym(h, "uno_copia");
    ok("dladdr names the library and the symbol",
       dladdr(p, &di) && di.dli_sname && strcmp(di.dli_sname, "uno_copia") == 0 &&
       strstr(di.dli_fname, "libuno.so") != 0);
    ok("dlsym(RTLD_DEFAULT, \"strlen\") is the libc's", dlsym(RTLD_DEFAULT, "strlen") == (void *)strlen);
    {
        Giro g = { 0 };

        g.cerca = p;
        dl_iterate_phdr(giro, &g);
        ok("dl_iterate_phdr: the program first, with no name", g.programma);
        ok("dl_iterate_phdr: libuno.so and libdue.so", g.uno && g.due);
        ok("dl_iterate_phdr: uno_copia inside libuno.so's PT_LOAD", g.uno_ok);
        ok("dl_iterate_phdr: dlpi_adds counts the loads", g.adds >= 2);
        ok("dl_iterate_phdr: dlpi_tls_data is this thread's t_mio (9)",
           g.uno_tls && *(int *)g.uno_tls == 9);
    }

    {
        /* dlinfo (D29): the link map, $ORIGIN, the search, TLS, headers */
        struct link_map *lm = 0, *x, *pr = 0;
        char             o[512];
        size_t           id = 0;
        void            *dati = 0, *hp = dlopen(0, RTLD_NOW);
        const ElfW(Phdr) *ph = 0;
        Dl_serinfo       sz, *si;
        int              n, k, uno = 0, due = 0, lib = 0, ld = 0, sub = 0, dinamico = 0;

        ok("dlinfo RTLD_DI_LINKMAP", dlinfo(h, RTLD_DI_LINKMAP, &lm) == 0 && lm &&
           strstr(lm->l_name, "libuno.so") && lm->l_ld != 0);
        for (x = lm; x && x->l_prev; x = x->l_prev) { }
        ok("link_map: the chain starts with the program, no name", x && x->l_name[0] == 0);
        for (; x; pr = x, x = x->l_next) {
            if (x->l_prev != pr) break;
            if (strstr(x->l_name, "libuno.so")) uno = 1;
            if (strstr(x->l_name, "libdue.so")) due = 1;
        }
        ok("link_map: libuno.so and libdue.so on it, l_prev right", uno && due && x == 0);
        x = 0;
        ok("dlinfo of dlopen(NULL): the program's link_map",
           dlinfo(hp, RTLD_DI_LINKMAP, &x) == 0 && x && x->l_name[0] == 0 && x->l_prev == 0);
        ok("dlinfo RTLD_DI_ORIGIN = /disk", dlinfo(h, RTLD_DI_ORIGIN, o) == 0 && strcmp(o, "/disk") == 0);
        ok("RTLD_DI_SERINFOSIZE", dlinfo(h, RTLD_DI_SERINFOSIZE, &sz) == 0 && sz.dls_cnt > 0 &&
           sz.dls_size >= sizeof(Dl_serinfo));
        si = (Dl_serinfo *)malloc(sz.dls_size);
        if (si) {
            *si = sz;
            n = dlinfo(h, RTLD_DI_SERINFO, si);
            for (k = 0; n == 0 && k < (int)si->dls_cnt; k++) {
                const char *d = si->dls_serpath[k].dls_name;
                unsigned    f = si->dls_serpath[k].dls_flags;
                printf("        %-24s %#x\n", d, f);
                if (strcmp(d, "/disk") == 0 && f == LA_SER_LIBPATH) ld = 1;
                if (strcmp(d, "/disk/sub") == 0 && f == LA_SER_RUNPATH) sub = 1;
                if (strcmp(d, "/lib") == 0 && f == LA_SER_DEFAULT) lib = 1;
            }
            ok("RTLD_DI_SERINFO: LD_LIBRARY_PATH, $ORIGIN/sub expanded, /lib",
               n == 0 && ld && sub && lib);
            free(si);
        }
        ok("RTLD_DI_TLS_MODID: libuno.so has a TLS block",
           dlinfo(h, RTLD_DI_TLS_MODID, &id) == 0 && id > 0);
        ok("RTLD_DI_TLS_DATA: this thread's t_mio is 9",
           dlinfo(h, RTLD_DI_TLS_DATA, &dati) == 0 && dati && *(int *)dati == 9);
        n = dlinfo(h, RTLD_DI_PHDR, &ph);
        for (k = 0; ph && k < n; k++) if (ph[k].p_type == PT_DYNAMIC) dinamico = 1;
        ok("RTLD_DI_PHDR: the headers, PT_DYNAMIC among them", n > 0 && dinamico);
        ok("an unsupported request: -1 and dlerror",
           dlinfo(h, RTLD_DI_CONFIGADDR, o) == -1 && dlerror() != 0);
    }

    ok("a missing symbol: NULL and dlerror", dlsym(h, "non_esiste") == 0 && dlerror() != 0);
    {
        void *x = dlopen("/disk/non-c-e.so", RTLD_NOW);
        const char *e = dlerror();
        ok("a missing file: NULL and dlerror", x == 0 && e != 0);
        if (e) printf("        (%s)\n", e);
    }
    {
        void *h2 = dlopen(dove, RTLD_NOW);
        ok("a second dlopen gives the same handle", h2 == h);
        dlclose(h2);
    }
    {
        /* one file, one module (ld-exos.so, 4 December 2026): LibreOffice
         * reached libsfxlo.so as program/../program/ too, and got it twice */
        char  altro[512];
        const char *b = strrchr(dove, '/');
        void *h3;

        snprintf(altro, sizeof altro, "%.*s/../%.*s%s", (int)(b - dove), dove,
                 (int)(b - dove) - 1, dove + 1, b);
        h3 = dlopen(altro, RTLD_NOW);
        ok("the same file by another path gives the same handle", h3 == h);
        if (h3 != h) printf("        (%s)\n", altro);
        if (h3) dlclose(h3);
    }
    dlclose(h);
    ok("dlclose", 1);
    {
        Giro g = { 0 };

        dl_iterate_phdr(giro, &g);
        ok("dl_iterate_phdr after dlclose: libuno.so gone", !g.uno && g.programma);
    }
    printf("prova-dl: %d NO\n", g_no);
    return g_no != 0;
}
