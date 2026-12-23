/* =============================================================================
 * lib/libc_dl.c — a real ELF dynamic loader for dlopen (included by lib/libc.c)
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Until 14 October 2026 dlopen opened only EX-OS libraries (the ExLibTesta
 * table, see dlopen in lib/libc.c). This file loads ordinary ELF shared
 * objects, the ones `gcc -shared -fPIC` and rustc make - at 64 bit (x86_64,
 * RELA) and at 32 (i386, REL):
 *
 *   - the PT_LOAD segments mapped by the kernel from its cache of shared
 *     objects (SYS_SO_MAPPA, kernel 0.351): the code is one copy for all;
 *   - DT_NEEDED, loaded first, searched in LD_LIBRARY_PATH, DT_RUNPATH /
 *     DT_RPATH (with $ORIGIN), the loaders' DT_RPATH when there is no
 *     DT_RUNPATH (DlCatena), then /lib, /exos/lib, /exwin/lib and the CD's;
 *   - the relocations: RELATIVE, 64/32, PC32, GLOB_DAT, JUMP_SLOT (bound at
 *     load: there is no lazy binding), IRELATIVE, and TLS DTPMOD/DTPOFF;
 *   - DT_INIT and DT_INIT_ARRAY in dependency order, DT_FINI_ARRAY at the
 *     last dlclose, which unmaps;
 *   - thread-local variables of the general-dynamic model through
 *     __tls_get_addr: one block per thread and module, made on first use.
 *     The initial-exec model (R_X86_64_TPOFF64) needs room reserved in every
 *     thread's static block and is refused with a message.
 *
 * ! WHERE A LIBRARY FINDS malloc AND printf. EX-OS programs are static and
 * keep no symbol table at run time (not even with --export-dynamic: a static
 * link makes no .dynsym). So the libc carries its own: lib/libc_esportati.h,
 * written by tools/libc-esportati.py, is every global symbol of the libc as
 * an assembly table of name and address. It is kept only in programs that
 * call dlopen (--gc-sections drops it elsewhere), and it keeps the whole
 * libc in them - a library may want any of it. A program can export symbols
 * of its own with a table named __exos_esportati (see DlEsportato below).
 * Look-up order: that table, the libc's, then the libraries in load order.
 *
 * Only in the static libc.a: lib/libc.c includes it under !EXOS_LIBC_SO.
 * ! AND IN /lib/ld-exos.so (EXOS_LIBC_ELF, 0.350, voce 105): the shared libc
 * is also the interpreter, lib/libc_ld.c. There the libc is a module of the
 * global scope like any library - slot 1, after the program - and has no
 * table of its own: its .dynsym is the table.
 * ============================================================================= */

/* --- what libc.c does not define for itself --------------------------------------- */
#ifndef PROT_EXEC
#define PROT_EXEC 0x4
#endif
typedef long long          int64_t_dl;
typedef __INTPTR_TYPE__    intptr_t_dl;
#define int64_t  int64_t_dl
#define intptr_t intptr_t_dl
long  lseek(int fd, long offset, int whence);   /* defined further on in libc.c */
char *strstr(const char *fieno, const char *ago);
typedef struct { const char *dli_fname; void *dli_fbase; const char *dli_sname; void *dli_saddr; } DlInfo;

/* --- ELF, the few pieces used -------------------------------------------------- */
#if defined(__x86_64__)
typedef struct { unsigned int st_name; unsigned char st_info, st_other; unsigned short st_shndx;
                 uint64_t st_value, st_size; } DlSim;
typedef struct { uint32_t p_type, p_flags; uint64_t p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align; } DlFase;
typedef struct { uint64_t r_offset, r_info; int64_t r_addend; } DlRel;
#define DL_MACCHINA   62                  /* EM_X86_64 */
#define DL_CLASSE     2                   /* ELFCLASS64 */
#define DL_R_SIM(i)   ((unsigned int)((i) >> 32))
#define DL_R_TIPO(i)  ((unsigned int)((i) & 0xffffffffu))
#define DL_DT_REL     7                   /* DT_RELA, DT_RELASZ, DT_RELAENT */
#define DL_DT_RELSZ   8
#else
typedef struct { unsigned int st_name; uint32_t st_value, st_size; unsigned char st_info, st_other;
                 unsigned short st_shndx; } DlSim;
typedef struct { uint32_t p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align; } DlFase;
typedef struct { uint32_t r_offset, r_info; } DlRel;
#define DL_MACCHINA   3                   /* EM_386 */
#define DL_CLASSE     1
#define DL_R_SIM(i)   ((unsigned int)((i) >> 8))
#define DL_R_TIPO(i)  ((unsigned int)((i) & 0xff))
#define DL_DT_REL     17                  /* DT_REL, DT_RELSZ */
#define DL_DT_RELSZ   18
#endif
typedef struct { intptr_t d_tag; uintptr_t d_val; } DlDin;

typedef struct {
    unsigned char  e_ident[16];
    unsigned short e_type, e_machine;
    unsigned int   e_version;
    uintptr_t      e_entry, e_phoff, e_shoff;
    unsigned int   e_flags;
    unsigned short e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
} DlTestaElf;

/* a name and an address the program offers to the libraries it opens */
typedef struct { const char *nome; void *indirizzo; } DlEsportato;
extern const DlEsportato __exos_esportati[] __attribute__((weak));
extern const unsigned long __exos_esportati_n __attribute__((weak));

/* ! NO FIXED NUMBER OF LIBRARIES (4 November 2026, voce 85). Until then 32
 * modules, 16 DT_NEEDED each, 32 TLS modules, 256 thread blocks and 24
 * program headers: VLC with its Qt interface loads more than 32 libraries
 * (Qt, FreeType, HarfBuzz, FFmpeg and its codecs, libstdc++...). Now every
 * table grows. The tables read WITHOUT the lock (dlsym, dladdr,
 * __tls_get_addr: a library constructor run inside dlopen may call dlsym,
 * and the lock is not recursive) are never freed when they grow: a reader
 * still walking the old copy reads valid memory, and the old copies add up
 * to less than the last one (each is half the next). */
typedef struct DlTab { int n; void *v[]; } DlTab;
#define DL_MOD_MAGIA   0x464C4544u        /* "DELF": tells our handle from an ExLibTesta */

/* ! SAME LAYOUT AS struct link_map in lib/include/link.h (dlinfo) */
typedef struct DlLink {
    uintptr_t      l_addr;
    char          *l_name;
    void          *l_ld;
    struct DlLink *l_next, *l_prev;
} DlLink;

typedef struct DlModulo {
    unsigned int     magia;
    char            *percorso;            /* malloc'd: no length limit */
    unsigned long    dev, ino;            /* the file's identity (0 0 = unknown) */
    uintptr_t        base;                /* load bias: address = base + p_vaddr */
    void            *mappa;
    size_t           misura;
    const DlSim     *sim;
    const char      *str;
    unsigned int     nsim;
    const DlDin     *din;
    void           (**fini_v)(void);
    size_t           fini_n;
    void           (*fini)(void);
    struct DlModulo **dip;                /* DT_NEEDED, grows (dl_dip_metti) */
    int              ndip, dip_posti;
    int              conta;               /* dlopen calls and dependents */
    int              tls_id;              /* 0 = no PT_TLS */
    uintptr_t        tls_imm;             /* the initial image */
    size_t           tls_file, tls_mem, tls_alli;
    void           (*init)(void);         /* DT_INIT, DT_INIT_ARRAY */
    void           (**init_v)(void);
    size_t           init_n;
    const void      *rel_v, *jmp_v;       /* relocations, done by dl_finisci */
    size_t           rel_n, jmp_n;
    const uint32_t  *gnu, *sysv;          /* DT_GNU_HASH, DT_HASH: 0 = none (dl_tabelle) */
    DlLink           lm;                  /* dlinfo RTLD_DI_LINKMAP, linked at each call */
} DlModulo;

static DlTab *volatile g_dlm_tab;          /* every module loaded; 0 = free slot */
static unsigned long long g_dl_aggiunti = 1, g_dl_tolti;  /* dl_iterate_phdr's adds, subs */
static volatile int g_dl_lucchetto;      /* one dlopen at a time (the libc's mutex) */
/* ! THE LOADER'S LOCK IS RECURSIVE (1 December 2026, NSS on EX-OS): dlclose
 * held it while it ran the library's DT_FINI_ARRAY, and softoken's
 * destructor unloads freebl - dlclose again, from the same thread, on the
 * same lock: NSS_Shutdown never returned (certutil stayed blocked after its
 * last line; NSS_DISABLE_UNLOAD=1 got past it, which proved where). glibc's
 * dl_load_lock is recursive for this: a constructor or destructor may call
 * dlopen, dlclose, dlsym. The owner is flusso_chi(), as for flockfile. */
static volatile unsigned int g_dl_padrone;
static volatile int          g_dl_conta;

static unsigned int flusso_chi(void);

static void dl_prendi(void)
{
    unsigned int io = flusso_chi();

    if (g_dl_conta > 0 && g_dl_padrone == io) { g_dl_conta++; return; }
    mutex_prendi(&g_dl_lucchetto);
    g_dl_padrone = io;
    g_dl_conta   = 1;
}

static void dl_lascia(void)
{
    if (--g_dl_conta > 0) return;
    g_dl_padrone = 0;
    mutex_lascia(&g_dl_lucchetto);
}
static volatile int g_dl_tls_lucchetto;  /* the TLS table: a constructor run by
                                          * dlopen may touch a __thread */
static int       g_dl_non_dyn;            /* the last candidate was an ELF but not ET_DYN */
/* while a program linked to shared objects starts (dl_avvio_programma), the
 * constructors of its libraries wait for the program's own relocations, as
 * ld.so does: a COPY relocation must have put a variable in the program
 * before a constructor writes to it. They are run in the order the modules
 * were finished, dependencies first.
 * ! AND THE RELOCATIONS WAIT FOR THE WHOLE TREE (5 November 2026), for the
 * program and for dlopen: a library may use a symbol it does not take from
 * its own DT_NEEDED but from a library loaded after it. libapr calls modf
 * and names no libm - on Linux libm comes with the program, which names it
 * after libapr - and relocated as soon as its own dependencies were in,
 * libapr found no modf and httpd stopped before main ("modf: undefined
 * symbol"). Now every module of one load is mapped first, then all are
 * relocated in the same order (dependencies first), then the constructors
 * run: dl_finisci. */
static DlModulo **g_dl_da_avviare;        /* only while the program starts: one thread */
#ifdef EXOS_LIBC_ELF
static int      (*g_ld_dopo_programma)(void);   /* lib/libc_ld.c */
static DlModulo  *g_ld_libc;                    /* the libc as a module, slot 1 */
static int        g_ld_avviato;                 /* the interpreter did the start */
#endif
static int        g_dl_n_da_avviare, g_dl_posti_da_avviare;

static void dl_dici(const char *cosa, const char *chi)
{
    char *s = dl_testo();

    snprintf(s, DL_TESTO, "%s: %s", chi ? chi : "?", cosa);
    g_dl_errore = s;
}

/* a table with room for at least `minimo` entries, the old ones copied in;
 * the old table stays allocated (see DlTab above) */
static DlTab *dl_tab_cresci(DlTab *vecchia, int minimo)
{
    int    n = vecchia ? vecchia->n : 0, nuovo = n ? n * 2 : 32;
    DlTab *t;

    while (nuovo < minimo) nuovo *= 2;
    t = (DlTab *)calloc(1, sizeof(DlTab) + (size_t)nuovo * sizeof(void *));
    if (!t) return 0;
    t->n = nuovo;
    if (vecchia) memcpy(t->v, vecchia->v, (size_t)n * sizeof(void *));
    return t;
}

static DlTab *dl_tab_leggi(DlTab *volatile *dove)
{
    return __atomic_load_n(dove, __ATOMIC_ACQUIRE);
}

/* puts p in the first free slot from `primo` on, growing the table; the
 * index, or -1 without memory. Called with the dlopen lock held. */
static int dl_tab_metti(DlTab *volatile *dove, int primo, void *p)
{
    DlTab *t = dl_tab_leggi(dove), *nuova;
    int    i;

    for (i = primo; t && i < t->n; i++)
        if (!t->v[i]) { __atomic_store_n(&t->v[i], p, __ATOMIC_RELEASE); return i; }
    nuova = dl_tab_cresci(t, primo + 1);
    if (!nuova) return -1;
    i = t && t->n > primo ? t->n : primo;
    nuova->v[i] = p;
    __atomic_store_n(dove, nuova, __ATOMIC_RELEASE);
    return i;
}

static int dl_dip_metti(DlModulo *m, DlModulo *dm)
{
    if (m->ndip == m->dip_posti) {
        int        posti = m->dip_posti ? m->dip_posti * 2 : 8;
        DlModulo **v = (DlModulo **)realloc(m->dip, (size_t)posti * sizeof(DlModulo *));
        if (!v) return -1;
        m->dip = v; m->dip_posti = posti;
    }
    m->dip[m->ndip++] = dm;
    return 0;
}

/* --- the symbols ----------------------------------------------------------------- */
#if defined(__x86_64__)
#define DL_PAROLA ".quad"
#else
#define DL_PAROLA ".long"
#endif
#ifndef EXOS_LIBC_ELF
#include "libc_esportati.h"               /* g_dl_libc, g_dl_libc_n */
#endif

static void *dl_tabella(const DlEsportato *t, unsigned long n, const char *nome)
{
    unsigned long i;

    for (i = 0; i < n; i++)
        if (strcmp(t[i].nome, nome) == 0) return t[i].indirizzo;
    return 0;
}

static unsigned int dl_conta_sim(const DlDin *d, uintptr_t base)
{
    const uint32_t *h = 0, *g = 0;

    for (; d->d_tag; d++) {
        if (d->d_tag == 4) h = (const uint32_t *)(base + d->d_val);            /* DT_HASH */
        if (d->d_tag == 0x6ffffef5) g = (const uint32_t *)(base + d->d_val);   /* DT_GNU_HASH */
    }
    if (h) return h[1];
    if (g) {
        uint32_t        nb = g[0], primo = g[1], nbloom = g[2], max = 0, i;
        const uint32_t *secchi = g + 4 + nbloom * (sizeof(uintptr_t) / 4), *catena;

        for (i = 0; i < nb; i++) if (secchi[i] > max) max = secchi[i];
        if (max < primo) return primo;
        catena = secchi + nb;
        while (!(catena[max - primo] & 1)) max++;
        return max + 1;
    }
    return 0;
}

/* =============================================================================
 * THE SYMBOLS THROUGH THE HASH TABLES (25 November 2026, voce 120). Until
 * then dl_nel_modulo walked every symbol of every module with strcmp, for
 * every relocation: Firefox's 6829 against libstdc++, libm, the libc, in each
 * of its processes. The tables are in every object (ld writes DT_HASH, DT_GNU_HASH
 * or both: --hash-style=both in our Makefile): GNU first, with its bloom
 * filter that says "not here" without reading a string, DT_HASH otherwise,
 * the walk only for an object that has neither.
 * ! THE ANSWER IS THE SAME AS THE WALK'S: the first symbol in table order
 * that passes the test. GNU chains run in table order; a DT_HASH chain may
 * not, so the whole chain is read and the lowest index kept. And GNU_HASH
 * leaves out the symbols below symoffset, the undefined ones - among them
 * the program's FUNC with a value (its PLT slot is the function's address,
 * see dl_nel_modulo): those few are tested one by one, the test on the
 * fields before any strcmp. No malloc here: ld-exos.so comes here for
 * itself before it is relocated.
 * ============================================================================= */
static uint32_t dl_hash_gnu(const char *n)
{
    uint32_t h = 5381;

    while (*n) h = h * 33u + (unsigned char)*n++;
    return h;
}

static uint32_t dl_hash_sysv(const char *n)
{
    uint32_t h = 0, g;

    while (*n) {
        h = (h << 4) + (unsigned char)*n++;
        g = h & 0xf0000000u;
        if (g) h ^= g >> 24;
        h &= ~g;
    }
    return h;
}

static void dl_tabelle(DlModulo *m, const DlDin *d, uintptr_t base)
{
    const DlDin *x;

    m->nsim = dl_conta_sim(d, base);
    for (x = d; x->d_tag; x++) {
        if (x->d_tag == 4) m->sysv = (const uint32_t *)(base + x->d_val);          /* DT_HASH */
        if (x->d_tag == 0x6ffffef5) m->gnu = (const uint32_t *)(base + x->d_val);  /* DT_GNU_HASH */
    }
}

/* the walk's test for symbol i: 1 and the address in *p if it answers */
static int dl_prova_sim(const DlModulo *m, unsigned int i, const char *nome,
                        const DlSim **s_out, int plt, void **p)
{
    const DlSim *s = &m->sim[i];
    unsigned int leg = s->st_info >> 4;

    if (leg != 1 && leg != 2 && leg != 10) return 0;                           /* GLOBAL WEAK UNIQUE */
    if (s->st_shndx == 0 && (plt || (s->st_info & 0xf) != 2 || s->st_value == 0)) return 0;
    if (strcmp(m->str + s->st_name, nome) != 0) return 0;
    if (s_out) *s_out = s;
    if ((s->st_info & 0xf) == 6) *p = (void *)(uintptr_t)s->st_value;           /* STT_TLS: offset */
    else if ((s->st_info & 0xf) == 10)                                          /* STT_GNU_IFUNC */
        *p = ((void *(*)(void))(m->base + s->st_value))();
    else *p = (void *)(m->base + s->st_value);
    return 1;
}

/* a symbol DEFINED in module m, or 0.
 * ! THE PROGRAM'S PLT SLOT IS THE FUNCTION'S ADDRESS for everybody but the
 * PLT itself (19 November 2026, as glibc does): a program built without -fPIC
 * that takes &strlen gets its own PLT entry, an undefined FUNC symbol with a
 * value. Every other reference (GOT, R_*_32, dlsym) must get that same
 * address, or two pointers to one function differ; only the JUMP_SLOT that
 * fills the slot (plt = 1) goes to the real definition. */
static void *dl_nel_modulo_h(const DlModulo *m, const char *nome, uint32_t hg, uint32_t hs,
                             const DlSim **s_out, int plt)
{
    void        *p = 0;
    unsigned int i;

    if (m->gnu) {
        const uint32_t  *g = m->gnu;
        uint32_t         nb = g[0], primo = g[1], nbloom = g[2], spost = g[3];
        const uintptr_t *bloom = (const uintptr_t *)(g + 4);
        const uint32_t  *secchi = (const uint32_t *)(bloom + nbloom), *catena = secchi + nb;
        const unsigned   W = sizeof(uintptr_t) * 8u;
        uintptr_t        parola, maschera;

        if (!plt)                                /* below symoffset: see above */
            for (i = 1; i < primo && i < m->nsim; i++)
                if (m->sim[i].st_shndx == 0 && m->sim[i].st_value &&
                    (m->sim[i].st_info & 0xf) == 2 && dl_prova_sim(m, i, nome, s_out, plt, &p))
                    return p;
        if (nb == 0 || nbloom == 0) return 0;
        parola   = bloom[(hg / W) % nbloom];
        maschera = ((uintptr_t)1 << (hg % W)) | ((uintptr_t)1 << ((hg >> spost) % W));
        if ((parola & maschera) != maschera) return 0;
        i = secchi[hg % nb];
        if (i < primo) return 0;
        for (; i < m->nsim; i++) {
            uint32_t c = catena[i - primo];

            if (((c ^ hg) >> 1) == 0 && dl_prova_sim(m, i, nome, s_out, plt, &p)) return p;
            if (c & 1) break;
        }
        return 0;
    }
    if (m->sysv) {
        const uint32_t *h = m->sysv, *secchi = h + 2, *catena = secchi + h[0];
        uint32_t        nb = h[0], nc = h[1], giri = 0;
        unsigned int    meglio = 0;
        const DlSim    *ms = 0;
        void           *mp = 0;

        if (nb == 0) return 0;
        for (i = secchi[hs % nb]; i && i < nc && giri++ < nc; i = catena[i]) {
            const DlSim *s = 0;
            void        *q = 0;

            if ((meglio == 0 || i < meglio) && dl_prova_sim(m, i, nome, &s, plt, &q)) {
                meglio = i; ms = s; mp = q;
            }
        }
        if (meglio) { if (s_out) *s_out = ms; return mp; }
        return 0;
    }
    for (i = 1; i < m->nsim; i++)                /* no table: the walk */
        if (dl_prova_sim(m, i, nome, s_out, plt, &p)) return p;
    return 0;
}

static void *dl_nel_modulo(const DlModulo *m, const char *nome, const DlSim **s_out, int plt)
{
    return dl_nel_modulo_h(m, nome, dl_hash_gnu(nome), dl_hash_sysv(nome), s_out, plt);
}

/* the global scope: the program's table, the libc's, then every library */
static void *dl_globale(const char *nome, DlModulo **chi, const DlSim **s_out, int plt)
{
    void    *p;
    DlTab   *t = dl_tab_leggi(&g_dlm_tab);
    int      i;
    uint32_t hg = dl_hash_gnu(nome), hs = dl_hash_sysv(nome);   /* once, for every module */

    *chi = 0;
    if (__exos_esportati && &__exos_esportati_n &&
        (p = dl_tabella(__exos_esportati, __exos_esportati_n, nome)) != 0) return p;
#ifndef EXOS_LIBC_ELF
    if ((p = dl_tabella(g_dl_libc, g_dl_libc_n, nome)) != 0) return p;
#endif
    /* ! FOUND IS "THE MODULE DEFINES IT", NOT "THE VALUE IS NOT 0": the first
     * __thread variable of a library is at offset 0 of its block, and was
     * "undefined symbol" (4 November 2026, tools/prova-dl/prova-tante.sh) */
    for (i = 0; t && i < t->n; i++) {
        DlModulo    *m = (DlModulo *)t->v[i];
        const DlSim *s = 0;
        if (!m) continue;
        p = dl_nel_modulo_h(m, nome, hg, hs, &s, plt);
        if (p || s) { *chi = m; if (s_out) *s_out = s; return p; }
    }
    return 0;
}

/* --- thread-local storage --------------------------------------------------------- */
typedef struct { uintptr_t modulo, offset; } DlTlsIndice;

/* the block of each (thread, module) pair: a list of pieces that never move
 * nor go away, so __tls_get_addr walks it without the lock; a new piece is
 * added when every slot is taken */
#define DL_TLS_PEZZO 64
typedef struct DlTlsPezzo {
    struct DlTlsPezzo *volatile succ;
    struct { volatile uintptr_t tp; int id; void *blocco; } p[DL_TLS_PEZZO];
} DlTlsPezzo;
static DlTlsPezzo     g_dl_tls_primo;
static DlTab *volatile g_dl_tls_tab;            /* id -> module (v[0] unused) */

static uintptr_t dl_tp(void)
{
    uintptr_t tp;
#if defined(__x86_64__)
    __asm__ __volatile__("mov %%fs:0, %0" : "=r"(tp));
#else
    __asm__ __volatile__("movl %%gs:0, %0" : "=r"(tp));
#endif
    return tp;
}

/* ! THE DTV IN THE TCB (kernel 0.393, voce 180 J): every __thread access in
 * a library walked the list of all threads' blocks. Now each thread keeps
 * dtv[id] -> its block in its own TCB (dtv[0] = slots); the list stays the
 * record that dl_tls_lascia and dlinfo read. Grown only by its own thread. */
static void dl_dtv_metti(TcbExos *t, int id, void *b)
{
    void    **d = t->dtv, **n;
    uintptr_t k, vecchi = d ? (uintptr_t)d[0] : 0, nuovi;

    if ((uintptr_t)id < vecchi) { d[id] = b; return; }
    nuovi = ((uintptr_t)id + 16) & ~(uintptr_t)15;
    n = (void **)calloc(nuovi, sizeof(void *));
    if (!n) return;                     /* the list still answers */
    for (k = 1; k < vecchi; k++) n[k] = d[k];
    n[0] = (void *)nuovi;
    n[id] = b;
    t->dtv = n;
    free(d);
}

void *__tls_get_addr(DlTlsIndice *ti)
{
    uintptr_t   tp = dl_tp();
    int         i, id = (int)ti->modulo;
    DlModulo   *m;
    DlTab      *mt;
    DlTlsPezzo *z, *ultimo = 0;
    void       *b = 0;
    TcbExos    *t = tcb_mio();

    if (t && t->dtv && (uintptr_t)id < (uintptr_t)t->dtv[0] && id > 0 && t->dtv[id])
        return (char *)t->dtv[id] + ti->offset;
    for (z = &g_dl_tls_primo; z; z = __atomic_load_n(&z->succ, __ATOMIC_ACQUIRE))
        for (i = 0; i < DL_TLS_PEZZO; i++)
            if (z->p[i].tp == tp && z->p[i].id == id) {
                if (t && id > 0) dl_dtv_metti(t, id, z->p[i].blocco);
                return (char *)z->p[i].blocco + ti->offset;
            }
    mt = dl_tab_leggi(&g_dl_tls_tab);
    m = (mt && id > 0 && id < mt->n) ? (DlModulo *)mt->v[id] : 0;
    if (!m) return 0;
    if (posix_memalign(&b, m->tls_alli < sizeof(void *) ? sizeof(void *) : m->tls_alli, m->tls_mem) != 0)
        return 0;
    memcpy(b, (const void *)m->tls_imm, m->tls_file);
    memset((char *)b + m->tls_file, 0, m->tls_mem - m->tls_file);
    mutex_prendi(&g_dl_tls_lucchetto);
    for (z = &g_dl_tls_primo; z; ultimo = z, z = z->succ)
        for (i = 0; i < DL_TLS_PEZZO; i++)
            if (z->p[i].tp == 0) goto posto;
    z = (DlTlsPezzo *)calloc(1, sizeof(DlTlsPezzo));
    if (!z) { mutex_lascia(&g_dl_tls_lucchetto); free(b); return 0; }
    i = 0;
    __atomic_store_n(&ultimo->succ, z, __ATOMIC_RELEASE);
posto:
    z->p[i].id = id; z->p[i].blocco = b;
    __atomic_store_n(&z->p[i].tp, tp, __ATOMIC_RELEASE);
    mutex_lascia(&g_dl_tls_lucchetto);
    if (t) dl_dtv_metti(t, id, b);
    return (char *)b + ti->offset;
}

/* this thread's block of module id, if it made one already (no allocation):
 * dlinfo's RTLD_DI_TLS_DATA and dl_iterate_phdr's dlpi_tls_data */
static void *dl_tls_dato_mio(int id)
{
    uintptr_t   tp = dl_tp();
    TcbExos    *t = tcb_mio();
    DlTlsPezzo *z;
    int         i;

    if (id <= 0) return 0;
    if (t && t->dtv && (uintptr_t)id < (uintptr_t)t->dtv[0] && t->dtv[id]) return t->dtv[id];
    for (z = &g_dl_tls_primo; z; z = __atomic_load_n(&z->succ, __ATOMIC_ACQUIRE))
        for (i = 0; i < DL_TLS_PEZZO; i++)
            if (z->p[i].tp == tp && z->p[i].id == id) return z->p[i].blocco;
    return 0;
}

/* a thread that ends gives its blocks back (thread_esci calls it) */
void dl_tls_lascia(void)
{
    uintptr_t   tp = dl_tp();
    DlTlsPezzo *z;
    int         i;
    TcbExos    *t = tcb_mio();

    if (!tp) return;
    if (t && t->dtv) { void **d = t->dtv; t->dtv = 0; free(d); }
    if (t && t->dltesto) { char *s = t->dltesto; t->dlerr = 0; t->dltesto = 0; free(s); }
    for (z = &g_dl_tls_primo; z; z = __atomic_load_n(&z->succ, __ATOMIC_ACQUIRE))
        for (i = 0; i < DL_TLS_PEZZO; i++)
            if (z->p[i].tp == tp) { free(z->p[i].blocco); z->p[i].blocco = 0; z->p[i].tp = 0; }
}

#if !defined(__x86_64__)
/* i386 GNU TLS: the argument in %eax */
__attribute__((regparm(1))) void *___tls_get_addr(DlTlsIndice *ti);
__attribute__((regparm(1))) void *___tls_get_addr(DlTlsIndice *ti) { return __tls_get_addr(ti); }
#endif

/* --- loading ------------------------------------------------------------------------ */
static DlModulo *dl_carica(const char *nome, const char *runpath, const char *origine);

/* ! DT_RPATH IS INHERITED, DT_RUNPATH IS NOT (5 December 2026), as ld.so
 * does: a library with RPATH and no RUNPATH that needs another one is also
 * searched in the RPATHs of whoever loaded it, each with ITS $ORIGIN, up to
 * the program. LibreOffice's libexslt and libetonyek carry the build
 * machine's paths in RPATH and find libxml2.so.16 only through soffice.bin's
 * $ORIGIN: without the chain ExOffice died at once with "libxml2.so.16:
 * cannot open shared object file". One link per module being loaded, on the
 * C stack: no cap, and loading is serialized by g_dl_lucchetto. */
typedef struct DlCatena {
    const char      *rpath;        /* its DT_RPATH; 0: none, or RUNPATH */
    int              runpath;      /* it has DT_RUNPATH: no inheritance */
    const char      *origine;
    const char      *cerca;        /* its own RUNPATH or RPATH, whichever */
    const DlDin     *din;          /* its DT_NEEDED, for the siblings below */
    const char      *str;
    struct DlCatena *su;           /* who loaded it */
} DlCatena;
static DlCatena *g_dl_catena;
static DlCatena *g_dl_radice;       /* the program's link, kept for dlopen */

/* DT_RPATH only when there is no DT_RUNPATH (which cancels it, as on Linux) */
static void dl_anello(DlCatena *a, const DlDin *din, const char *str)
{
    const DlDin *d;

    a->rpath = 0;
    a->runpath = 0;
    a->cerca = 0;
    a->din = din;
    a->str = str;
    for (d = din; str && d->d_tag; d++) {
        if (d->d_tag == 29) { a->runpath = 1; a->cerca = str + d->d_val; }
        if (d->d_tag == 15) { a->rpath = str + d->d_val; if (!a->cerca) a->cerca = a->rpath; }
    }
    if (a->runpath) { a->rpath = 0; }
}

/* ! A SIBLING ALREADY THERE, AS ld.so's BREADTH-FIRST ORDER WOULD HAVE IT (5
 * December 2026). ld.so maps all the DT_NEEDED of a library before going
 * down into any of them, and then finds a name among the loaded ones whatever
 * the paths. At 32 bit LibreOffice's libxslt, libexslt, libraptor... have a
 * DT_RUNPATH of build-machine paths (no inheritance), and on Linux they get
 * libxml2.so.16 because libxsltfilterlo, which needs both, mapped it through
 * its $ORIGIN first. ld-exos goes depth-first; so, when a name is found
 * nowhere, the loaders up the chain that list it among THEIR DT_NEEDED look
 * for it with their own path - the file ld.so would already have loaded. */
static DlModulo *dl_lista(const char *lista, const char *nome, const char *origine);

static DlModulo *dl_fratello(const char *nome)
{
    DlCatena *c;

    for (c = g_dl_catena ? g_dl_catena->su : 0; c; c = c->su) {
        const DlDin *d;
        int          elenca = 0;

        for (d = c->din; c->str && d && d->d_tag && !elenca; d++)
            if (d->d_tag == 1 && strcmp(c->str + d->d_val, nome) == 0) elenca = 1;
        if (elenca) {
            DlModulo *m = dl_lista(getenv("LD_LIBRARY_PATH"), nome, c->origine);
            if (!m) m = dl_lista(c->cerca, nome, c->origine);
            if (m) return m;
        }
    }
    return 0;
}


/* ! A DT_NEEDED OF ld-exos.so IN A PROGRAM WITH libc.a (20 November 2026,
 * voce 105): since gcc -shared links -lc as on Linux, every library names the
 * shared libc. A static program has its libc inside and lends it through its
 * table (lib/libc_esportati.h): loading /lib/ld-exos.so as well would give it
 * a second libc, a second malloc and a second errno. In ld-exos.so itself the
 * name is the libc already in the global scope (dl_carica). */
static int dl_libc_nominata(const char *nome)
{
#ifdef EXOS_LIBC_ELF
    (void)nome;
    return 0;
#else
    const char *b = strrchr(nome, '/');
    return strcmp(b ? b + 1 : nome, "ld-exos.so") == 0;
#endif
}

static int dl_leggi_a(int fd, uintptr_t dove, size_t n, long off)
{
    if (lseek(fd, off, SEEK_SET) != off) return -1;
    while (n) {
        ssize_t r = read(fd, (void *)dove, n);
        if (r <= 0) return -1;
        dove += (size_t)r; n -= (size_t)r;
    }
    return 0;
}

static void dl_avvia_modulo(DlModulo *m)
{
    size_t i;

    if (m->init) m->init();
    for (i = 0; i < m->init_n; i++) {
        void (*fn)(void) = m->init_v[i];
        if (fn && fn != (void (*)(void))-1) fn();
    }
}

/* ! THE PROGRAM'S OWN TLS IN THE STATIC BLOCK (5 November 2026, Valkey): a
 * program linked with -rdynamic keeps a TPOFF relocation for its own
 * __thread variables (thread_shared_qb in valkey-server). Their block is the
 * one the kernel built under the thread pointer (kernel/loader/elf.c):
 * tp = block + ALIGN_UP(p_memsz, max(p_align, 4)), so a variable at offset
 * st_value is at tp - that size + st_value. The size is read from the
 * program's PT_TLS, found from __ehdr_start (the ELF header, loaded with the
 * first segment). 0 = no PT_TLS. A TLS variable of a library opened later
 * has no place in the static block: that stays an error. */
static DlModulo g_dl_prog_collegato;
#ifdef EXOS_LIBC_ELF
/* the program's headers, from the kernel's auxv (lib/libc_ld.c): here
 * __ehdr_start would be the libc's own */
static const DlFase *g_ld_phdr;
static int           g_ld_phnum;
#else
extern const DlTestaElf __ehdr_start __attribute__((weak));
#endif

static uintptr_t dl_tls_programma(void)
{
    static uintptr_t dim = (uintptr_t)-1;
    const DlFase    *f;
    int              i, n;

    if (dim != (uintptr_t)-1) return dim;
    dim = 0;
#ifdef EXOS_LIBC_ELF
    f = g_ld_phdr; n = g_ld_phnum;
    if (!f) return 0;
#else
    if (!&__ehdr_start) return 0;
    f = (const DlFase *)((const char *)&__ehdr_start + __ehdr_start.e_phoff);
    n = __ehdr_start.e_phnum;
#endif
    for (i = 0; i < n; i++)
        if (f[i].p_type == 7 && f[i].p_memsz) {                                     /* PT_TLS */
            uintptr_t a = f[i].p_align < 4 ? 4 : (uintptr_t)f[i].p_align;
            dim = ((uintptr_t)f[i].p_memsz + a - 1) & ~(a - 1);
        }
    return dim;
}

static int dl_riloca(DlModulo *m, const DlRel *r, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        unsigned int tipo = DL_R_TIPO(r[i].r_info), si = DL_R_SIM(r[i].r_info);
        uintptr_t   *p = (uintptr_t *)(m->base + r[i].r_offset), S = 0;
        DlModulo    *chi = m;
        const DlSim *s = 0;
#if defined(__x86_64__)
        intptr_t     A = (intptr_t)r[i].r_addend;
#else
        intptr_t     A = (intptr_t)*p;           /* REL: the addend is in place */
#endif
        if (tipo == 5 && si) {                   /* COPY (5 at 32 and 64 bit): only in a program */
            const DlSim *ds = &m->sim[si], *dove = 0;
            const char  *nome = m->str + ds->st_name;
            void        *da = 0;
            DlTab       *mt = dl_tab_leggi(&g_dlm_tab);
            int          k;

            for (k = 0; mt && k < mt->n && !da; k++) {  /* the definition, not the copy itself */
                DlModulo *x = (DlModulo *)mt->v[k];
                if (x && x != m) da = dl_nel_modulo(x, nome, &dove, 1);
            }
            if (!da) { dl_dici("undefined symbol (COPY)", nome); return -1; }
            memcpy(p, da, ds->st_size < dove->st_size ? ds->st_size : dove->st_size);
            continue;
        }
        if (si) {
            const DlSim *ds = &m->sim[si];
            const char  *nome = m->str + ds->st_name;

            if (ds->st_shndx != 0 && (ds->st_info >> 4) == 0) {             /* local */
                S = (ds->st_info & 0xf) == 6 ? ds->st_value : m->base + ds->st_value; s = ds;
            } else {
                S = (uintptr_t)dl_globale(nome, &chi, &s, tipo == 7);   /* JUMP_SLOT at 32 and 64 */
                if (!S && !(chi && s)) {
                    if ((ds->st_info >> 4) == 2) S = 0;                       /* weak: may be 0 */
                    else { dl_dici("undefined symbol", nome); return -1; }
                }
                if (!chi) chi = m;
            }
        }
#if defined(__x86_64__)
        switch (tipo) {
        case 0:  break;                                                  /* NONE */
        case 1:  *p = S + (uintptr_t)A; break;                           /* 64 */
        case 2:  *(uint32_t *)p = (uint32_t)(S + (uintptr_t)A - (uintptr_t)p); break;   /* PC32 */
        case 6: case 7: *p = S; break;                                   /* GLOB_DAT, JUMP_SLOT */
        case 8:  *p = m->base + (uintptr_t)A; break;                     /* RELATIVE */
        case 16: *p = si ? (uintptr_t)chi->tls_id : (uintptr_t)m->tls_id; break;      /* DTPMOD64 */
        case 17: *p = S + (uintptr_t)A; break;                           /* DTPOFF64 */
        case 37: *p = ((uintptr_t (*)(void))(m->base + (uintptr_t)A))(); break;        /* IRELATIVE */
        case 18: {                                                       /* TPOFF64 */
            uintptr_t dim = dl_tls_programma();

            if (chi != &g_dl_prog_collegato || dim == 0) {
                dl_dici("initial-exec TLS (R_X86_64_TPOFF64) of a library is not supported: "
                        "build it -fPIC with the general-dynamic model", m->percorso);
                return -1;
            }
            *p = S + (uintptr_t)A - dim;
            break;
        }
#else
        switch (tipo) {
        case 0:  break;
        case 1:  *p = S + (uintptr_t)A; break;                           /* 32 */
        case 2:  *p = S + (uintptr_t)A - (uintptr_t)p; break;            /* PC32 */
        case 6: case 7: *p = S; break;                                   /* GLOB_DAT, JMP_SLOT */
        case 8:  *p = m->base + (uintptr_t)A; break;                     /* RELATIVE */
        case 35: *p = si ? (uintptr_t)chi->tls_id : (uintptr_t)m->tls_id; break;      /* DTPMOD32 */
        case 36: *p = S + (uintptr_t)A; break;                           /* DTPOFF32 */
        case 42: *p = ((uintptr_t (*)(void))(m->base + (uintptr_t)A))(); break;        /* IRELATIVE */
        case 14: case 37: {                                              /* TLS_TPOFF, TLS_TPOFF32 */
            uintptr_t dim = dl_tls_programma();

            if (chi != &g_dl_prog_collegato || dim == 0) {
                dl_dici("initial-exec TLS (R_386_TLS_TPOFF) of a library is not supported: "
                        "build it -fPIC with the general-dynamic model", m->percorso);
                return -1;
            }
            *p = tipo == 14 ? S + (uintptr_t)A - dim : (uintptr_t)A + dim - S;
            break;
        }
#endif
        default: {
            char t[48];
            snprintf(t, sizeof(t), "relocation type %u not supported", tipo);
            dl_dici(t, m->percorso);
            return -1;
        }
        }
        (void)s;
    }
    return 0;
}

static void dl_libera(DlModulo *m)
{
    DlTab *t = dl_tab_leggi(&g_dlm_tab), *mt = dl_tab_leggi(&g_dl_tls_tab);
    int    i;

    for (i = 0; t && i < t->n; i++) if (t->v[i] == m) { t->v[i] = 0; g_dl_tolti++; }
    if (m->tls_id && mt && m->tls_id < mt->n) mt->v[m->tls_id] = 0;
    if (m->mappa) munmap(m->mappa, m->misura);
    m->magia = 0;
    free(m->dip);
    free(m->percorso);
    free(m);
}

static int  dl_debug(void);
static void dl_debug_dici(const char *a, const char *b, const char *c);

/* ! LD_DEBUG=statistics (9 December 2026), as glibc's: for each module the
 * time to map it, to relocate it and to run its constructors, wall clock and
 * the thread's CPU (disk or processor?). A Firefox child process took 4.6 s
 * to say hello to its parent in QEMU and nothing said where (voce 82). */
static int dl_stat(void)
{
    const char *v = getenv("LD_DEBUG");
    return v && (strstr(v, "statistics") || strstr(v, "all"));
}

typedef struct { long long muro, cpu; } DlOra;

static void dl_ora(DlOra *o)
{
    struct timespec t;
    enum { MONOTONO = 1, CPU_FILO = 3 };    /* libc.h's CLOCK_*: libc.c doesn't include it */
    o->muro = o->cpu = 0;
    if (clock_gettime(MONOTONO, &t) == 0) o->muro = (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
    if (clock_gettime(CPU_FILO, &t) == 0) o->cpu = (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* "ld-exos[pid]: statistica COSA CHI: N ms (cpu M ms) [altro]" */
static void dl_stat_dici(const char *cosa, const char *chi, const DlOra *da, const char *altro)
{
    DlOra a;
    char  r[640];
    int   n;

    dl_ora(&a);
    n = snprintf(r, sizeof r, "ld-exos[%d]: statistica %s %s: %lld ms (cpu %lld ms)%s%s\n",
                 (int)getpid(), cosa, chi ? chi : "?", (a.muro - da->muro) / 1000,
                 (a.cpu - da->cpu) / 1000, altro ? " " : "", altro ? altro : "");
    if (n > (int)sizeof r - 1) n = (int)sizeof r - 1;
    if (n > 0) write(2, r, (size_t)n);
}

static DlModulo *dl_da_file_vero(const char *percorso);

static DlModulo *dl_da_file(const char *percorso)
{
    DlOra     o;
    DlModulo *m;

    if (!dl_stat()) return dl_da_file_vero(percorso);
    dl_ora(&o);
    m = dl_da_file_vero(percorso);
    if (m && m != (DlModulo *)-1) dl_stat_dici("mappa", percorso, &o, 0);
    return m;
}

static DlModulo *dl_da_file_vero(const char *percorso)
{
    DlTestaElf    t;
    DlFase       *f;
    DlModulo     *m;
    int           fd, i, n;
    uintptr_t     lo = ~(uintptr_t)0, hi = 0;
    uintptr_t     din = 0;
    const DlDin  *d;
    const char   *runpath = 0;
    uintptr_t     rel = 0, jmp = 0, ia = 0, initf = 0;
    size_t        reln = 0, jmpn = 0, ian = 0;
    char         *origine;
    unsigned long id_dev = 0, id_ino = 0;

    fd = open(percorso, O_RDONLY);
    if (fd < 0) return 0;
    /* ! ONE FILE, ONE MODULE, WHATEVER THE PATH (4 December 2026), as glibc
     * compares dev and inode: LibreOffice reaches its libraries as
     * program/libsfxlo.so and program/../program/libsfxlo.so, the path text
     * differed, the library was loaded TWICE with two sets of statics - Writer
     * registered its document in one SfxApplication and the frame loader
     * looked in the other ("model is not based on SfxObjectShell") */
    {
        struct stat st;
        DlTab      *tt = dl_tab_leggi(&g_dlm_tab);

        if (fstat(fd, &st) == 0 && st.st_ino != 0) {
            for (i = 0; tt && i < tt->n; i++) {
                DlModulo *x = (DlModulo *)tt->v[i];
                if (x && (x->dev || x->ino) && x->dev == (unsigned long)st.st_dev &&
                    x->ino == (unsigned long)st.st_ino) {
                    close(fd);
                    x->conta++;
                    if (dl_debug()) dl_debug_dici("  gia' caricato come ", x->percorso, "");
                    return x;
                }
            }
            id_dev = (unsigned long)st.st_dev; id_ino = (unsigned long)st.st_ino;
        }
    }
    if (read(fd, &t, sizeof(t)) != (ssize_t)sizeof(t) || memcmp(t.e_ident, "\177ELF", 4) != 0) {
        close(fd); dl_dici("not an ELF file", percorso); return (DlModulo *)-1;
    }
    if (t.e_ident[4] == DL_CLASSE && t.e_machine == DL_MACCHINA && t.e_type == 2) {
        close(fd); g_dl_non_dyn = 1; return 0;     /* ET_EXEC: an EX-OS library, see dlopen */
    }
    if (t.e_ident[4] != DL_CLASSE || t.e_machine != DL_MACCHINA || t.e_type != 3 ||
        t.e_phnum == 0 || t.e_phentsize != sizeof(DlFase)) {
        close(fd); dl_dici("not a shared object for this machine (ET_DYN, same class)", percorso);
        return (DlModulo *)-1;
    }
    n = t.e_phnum;
    f = (DlFase *)malloc((size_t)n * sizeof(DlFase));
    if (!f) { close(fd); dl_dici("out of memory", percorso); return (DlModulo *)-1; }
    if (dl_leggi_a(fd, (uintptr_t)f, n * sizeof(DlFase), (long)t.e_phoff) != 0) {
        free(f); close(fd); dl_dici("cannot read the program headers", percorso); return (DlModulo *)-1;
    }
    for (i = 0; i < n; i++) if (f[i].p_type == 1) {                                 /* PT_LOAD */
        if (f[i].p_vaddr < lo) lo = f[i].p_vaddr;
        if (f[i].p_vaddr + f[i].p_memsz > hi) hi = f[i].p_vaddr + f[i].p_memsz;
    }
    if (hi <= lo) { free(f); close(fd); dl_dici("no loadable segment", percorso); return (DlModulo *)-1; }
    lo &= ~(uintptr_t)4095; hi = (hi + 4095) & ~(uintptr_t)4095;

    m = (DlModulo *)calloc(1, sizeof(DlModulo));
    if (m) m->percorso = strdup(percorso);
    if (!m || !m->percorso) { free(m); free(f); close(fd); dl_dici("out of memory", percorso); return (DlModulo *)-1; }
    m->magia = DL_MOD_MAGIA;
    m->dev = id_dev; m->ino = id_ino;
    /* ! THE KERNEL MAPS IT, FROM ITS CACHE (0.351): the read-only pages are
     * the same frames in every process, the writable ones our own copy.
     * Up to 0.350 the file was read here into anonymous pages, one copy of
     * the same code per process (kernel/loader/condivise.c). */
    {
        struct { uint32_t base, inizio, misura, entry; } e;
        int32_t r = _syscall3(SYS_SO_MAPPA, (uint32_t)fd, (uintptr_t)&e, (uintptr_t)percorso);

        if (r < 0) {
            free(f); close(fd); dl_libera(m);
            dl_dici(r == -ENOMEM ? "out of memory (mapping)" : "the kernel cannot map it", percorso);
            return (DlModulo *)-1;
        }
        m->mappa  = (void *)(uintptr_t)e.inizio;
        m->misura = e.misura;
        m->base   = (uintptr_t)e.base;
    }
    for (i = 0; i < n; i++) {
        if (f[i].p_type == 2) din = m->base + f[i].p_vaddr;                         /* PT_DYNAMIC */
        if (f[i].p_type == 7) {                                                     /* PT_TLS */
            m->tls_imm = m->base + f[i].p_vaddr; m->tls_file = f[i].p_filesz;
            m->tls_mem = f[i].p_memsz; m->tls_alli = f[i].p_align ? f[i].p_align : 1;
        }
    }
    free(f);
    close(fd);
    if (!din) { dl_libera(m); dl_dici("no PT_DYNAMIC", percorso); return (DlModulo *)-1; }
    m->din = (const DlDin *)din;

    for (d = m->din; d->d_tag; d++) {
        switch (d->d_tag) {
        case 5:  m->str = (const char *)(m->base + d->d_val); break;               /* DT_STRTAB */
        case 6:  m->sim = (const DlSim *)(m->base + d->d_val); break;              /* DT_SYMTAB */
        case DL_DT_REL:   rel = m->base + d->d_val; break;
        case DL_DT_RELSZ: reln = d->d_val / sizeof(DlRel); break;
        case 23: jmp = m->base + d->d_val; break;                                  /* DT_JMPREL */
        case 2:  jmpn = d->d_val / sizeof(DlRel); break;                           /* DT_PLTRELSZ */
        case 12: initf = m->base + d->d_val; break;                                /* DT_INIT */
        case 13: m->fini = (void (*)(void))(m->base + d->d_val); break;            /* DT_FINI */
        case 25: ia = m->base + d->d_val; break;                                   /* DT_INIT_ARRAY */
        case 27: ian = d->d_val / sizeof(void *); break;
        case 26: m->fini_v = (void (**)(void))(m->base + d->d_val); break;         /* DT_FINI_ARRAY */
        case 28: m->fini_n = d->d_val / sizeof(void *); break;
        }
    }
    for (d = m->din; d->d_tag; d++)
        if ((d->d_tag == 29 || d->d_tag == 15) && m->str) runpath = m->str + d->d_val;   /* RUNPATH, RPATH */
    dl_tabelle(m, m->din, m->base);
    if (!m->sim || !m->str) { dl_libera(m); dl_dici("no dynamic symbol table", percorso); return (DlModulo *)-1; }

    /* the module is in the global scope before its own relocations: it may
     * refer to its own exported symbols through the GOT */
    if (dl_tab_metti(&g_dlm_tab, 0, m) < 0) { dl_libera(m); dl_dici("out of memory", percorso); return (DlModulo *)-1; }
    g_dl_aggiunti++;
    if (m->tls_mem) {
        int k = dl_tab_metti(&g_dl_tls_tab, 1, m);                                 /* ids from 1 */
        if (k < 0) { dl_libera(m); dl_dici("out of memory", percorso); return (DlModulo *)-1; }
        m->tls_id = k;
    }

    /* the dependencies first */
    origine = strdup(percorso);
    if (!origine) { dl_libera(m); dl_dici("out of memory", percorso); return (DlModulo *)-1; }
    { char *b = strrchr(origine, '/'); if (b) *b = 0; else strcpy(origine, "."); }
    {
        DlCatena anello;

        dl_anello(&anello, m->din, m->str);
        anello.origine = origine;
        anello.su = g_dl_catena;
        g_dl_catena = &anello;
        for (d = m->din; d->d_tag; d++) {
            DlModulo *dm;
            if (d->d_tag != 1) continue;                                           /* DT_NEEDED */
            if (dl_libc_nominata(m->str + d->d_val)) continue;
            dm = dl_carica(m->str + d->d_val, runpath, origine);
            if (!dm || dl_dip_metti(m, dm) != 0) {
                g_dl_catena = anello.su;
                free(origine); dl_libera(m);
                if (dm) dl_dici("out of memory", percorso);                        /* else dlerror says it */
                return (DlModulo *)-1;
            }
        }
        g_dl_catena = anello.su;
    }
    free(origine);

    m->rel_v = (const void *)rel; m->rel_n = rel ? reln : 0;
    m->jmp_v = (const void *)jmp; m->jmp_n = jmp ? jmpn : 0;
    m->conta = 1;
    m->init = (void (*)(void))initf;
    m->init_v = (void (**)(void))ia;
    m->init_n = ian;
    /* relocated and started later, with the whole tree in (dl_finisci) */
    if (g_dl_n_da_avviare == g_dl_posti_da_avviare) {
        int        posti = g_dl_posti_da_avviare ? g_dl_posti_da_avviare * 2 : 32;
        DlModulo **v = (DlModulo **)realloc(g_dl_da_avviare, (size_t)posti * sizeof(DlModulo *));
        if (!v) { dl_libera(m); dl_dici("out of memory", percorso); return (DlModulo *)-1; }
        g_dl_da_avviare = v; g_dl_posti_da_avviare = posti;
    }
    g_dl_da_avviare[g_dl_n_da_avviare++] = m;
    return m;
}

/* The modules queued from `da` on: relocated, in the order they were
 * finished (dependencies first), then `dopo` (the program, whose COPY
 * relocations read the libraries' data), then their constructors. -1 when a
 * relocation fails (dlerror says which symbol): the new modules are freed,
 * none of them has run any code. The queue is taken out first, so a
 * constructor that calls dlopen starts a queue of its own. */
/* a load that failed half way: what it had queued goes, none of it has run */
static void dl_lascia_coda(int da)
{
    int i;

    for (i = g_dl_n_da_avviare - 1; i >= da; i--) dl_libera(g_dl_da_avviare[i]);
    g_dl_n_da_avviare = da;
}

static int dl_finisci(int da, DlModulo *dopo, const DlRel *drel, size_t dreln,
                      const DlRel *djmp, size_t djmpn)
{
    int        n = g_dl_n_da_avviare - da, i;
    DlModulo **v = 0;

    if (n > 0) {
        v = (DlModulo **)malloc((size_t)n * sizeof(DlModulo *));
        if (!v) { dl_dici("out of memory", "dl_finisci"); return -1; }
        memcpy(v, g_dl_da_avviare + da, (size_t)n * sizeof(DlModulo *));
    }
    g_dl_n_da_avviare = da;
    for (i = 0; i < n; i++) {
        DlModulo *m = v[i];
        DlOra     o;
        int       st = dl_stat();
        if (st) dl_ora(&o);
        if ((m->rel_n && dl_riloca(m, (const DlRel *)m->rel_v, m->rel_n) != 0) ||
            (m->jmp_n && dl_riloca(m, (const DlRel *)m->jmp_v, m->jmp_n) != 0)) {
            for (i = n - 1; i >= 0; i--) dl_libera(v[i]);
            free(v);
            return -1;
        }
        if (st) {
            char q[64];
            snprintf(q, sizeof q, "(%lu + %lu)", (unsigned long)m->rel_n, (unsigned long)m->jmp_n);
            dl_stat_dici("rilocazioni", m->percorso, &o, q);
        }
    }
    if (dopo && ((drel && dl_riloca(dopo, drel, dreln) != 0) ||
                 (djmp && dl_riloca(dopo, djmp, djmpn) != 0))) {
        free(v);
        return -1;
    }
#ifdef EXOS_LIBC_ELF
    /* the program has its COPY of the libc's variables now: the libc's own
     * references go there, and to what the program redefines (libc_ld.c) */
    if (dopo == &g_dl_prog_collegato && g_ld_dopo_programma && g_ld_dopo_programma() != 0) {
        free(v);
        return -1;
    }
#endif
    for (i = 0; i < n; i++) {
        if (dl_stat()) {
            DlOra o;
            dl_ora(&o);
            dl_avvia_modulo(v[i]);
            dl_stat_dici("costruttori", v[i]->percorso, &o, 0);
        } else dl_avvia_modulo(v[i]);
    }
    free(v);
    return 0;
}

/* ! LD_DEBUG=libs (22 November 2026), as glibc's: every name looked for,
 * every path tried and how it went, on stderr. Firefox said only "H264/AAC
 * codecs unsupported" while the same dlopen worked outside it, and the
 * reason was lost: dl_carica clears g_dl_errore at each level of DT_NEEDED. */
static int dl_debug(void)
{
    const char *v = getenv("LD_DEBUG");
    return v && (strstr(v, "libs") || strstr(v, "all"));
}

static void dl_debug_dici(const char *a, const char *b, const char *c)
{
    char r[512];
    int  n = snprintf(r, sizeof r, "ld-exos[%d]: %s%s%s\n", (int)getpid(), a ? a : "",
                      b ? b : "", c ? c : "");
    if (n > (int)sizeof r - 1) n = (int)sizeof r - 1;
    if (n > 0) write(2, r, (size_t)n);
}

/* one path from a search list, with $ORIGIN */
static DlModulo *dl_prova_dir(const char *dir, size_t dn, const char *nome, const char *origine)
{
    const char *o = origine ? origine : ".";
    char       *p;
    size_t      k = 0;
    DlModulo   *m;

    p = (char *)malloc(strlen(o) + dn + strlen(nome) + 2);      /* no length limit */
    if (!p) return 0;
    if (dn >= 7 && strncmp(dir, "$ORIGIN", 7) == 0) {
        k = strlen(o); memcpy(p, o, k);
        dir += 7; dn -= 7;
    }
    memcpy(p + k, dir, dn); k += dn;
    if (k && p[k - 1] != '/') p[k++] = '/';
    strcpy(p + k, nome);
    m = dl_da_file(p);
    if (dl_debug())
        dl_debug_dici("  provo ", p, m == (DlModulo *)-1 ? (g_dl_errore ? " -> errore" : " -> errore ?")
                                    : m ? " -> preso" : " -> non c'e'");
    if (m == (DlModulo *)-1 && g_dl_errore && dl_debug()) dl_debug_dici("    ", g_dl_errore, 0);
    free(p);
    return m;
}

static DlModulo *dl_lista(const char *lista, const char *nome, const char *origine)
{
    while (lista && *lista) {
        const char *fine = strchr(lista, ':');
        size_t      n = fine ? (size_t)(fine - lista) : strlen(lista);
        DlModulo   *m = n ? dl_prova_dir(lista, n, nome, origine) : 0;

        if (m) return m;
        lista = fine ? fine + 1 : 0;
    }
    return 0;
}

/* by name: already loaded? else search. 0 = not found or failed (dlerror set) */
/* already loaded: by its path, or by its file name when `nome` has no '/' */
static DlModulo *dl_gia(const char *nome)
{
    const char *base = strrchr(nome, '/');
    DlTab      *t = dl_tab_leggi(&g_dlm_tab);
    int         i;

    for (i = 0; t && i < t->n; i++) {
        DlModulo   *x = (DlModulo *)t->v[i];
        const char *b;
        if (!x) continue;
        b = strrchr(x->percorso, '/');
        if (strcmp(x->percorso, nome) == 0 ||
            (!base && b && strcmp(b + 1, nome) == 0)) return x;
    }
    return 0;
}

static DlModulo *dl_carica(const char *nome, const char *runpath, const char *origine)
{
    static const char *const dove = "/lib:/exos/lib:/exwin/lib:/cdrom/lib:/cdrom/exos/lib:/cdrom/exwin/lib";
    const char *base = strrchr(nome, '/');
    DlModulo   *m = dl_gia(nome);

    if (m) { m->conta++; return m; }
#ifdef EXOS_LIBC_ELF
    /* ! THE LIBC IS ALREADY HERE: it enters the global scope where a
     * DT_NEEDED names it, as ld.so does. A library before it in the program's
     * list wins over it (VLC's libvlc defines setlocale, putenv... for its
     * plugins: lib/override.c) */
    if (g_ld_libc && strcmp(base ? base + 1 : nome, "ld-exos.so") == 0) {
        if (dl_tab_metti(&g_dlm_tab, 0, g_ld_libc) < 0) { dl_dici("out of memory", nome); return 0; }
        return g_ld_libc;
    }
#endif
    g_dl_errore = 0;
    if (dl_debug()) dl_debug_dici("cerco ", nome, base ? "" : " (LD_LIBRARY_PATH, DT_RUNPATH, /lib...)");
    if (base) m = dl_da_file(nome);
    else {
        m = dl_lista(getenv("LD_LIBRARY_PATH"), nome, origine);
        if (!m) m = dl_lista(runpath, nome, origine);
        if (!m && g_dl_catena && !g_dl_catena->runpath) {
            DlCatena *c;                 /* the loaders' RPATHs, see DlCatena */
            for (c = g_dl_catena->su; c && !m; c = c->su)
                if (c->rpath) m = dl_lista(c->rpath, nome, c->origine);
        }
        if (!m) m = dl_lista(dove, nome, origine);
        if (!m) m = dl_fratello(nome);
    }
    if (m == (DlModulo *)-1) {
        if (dl_debug()) dl_debug_dici("non caricato ", nome, g_dl_errore ? ": errore sopra" : "");
        return 0;
    }
    if (!m && !g_dl_errore) dl_dici("cannot open shared object file: not found", nome);
    if (!m && dl_debug()) dl_debug_dici(g_dl_errore, 0, 0);
    return m;
}

/* --- a program linked to shared objects (3 November 2026) --------------------------
 *
 * `gcc prog.c -lavcodec` with libavcodec.so in the sysroot makes an ordinary
 * dynamic ET_EXEC: PT_INTERP, PT_DYNAMIC, DT_NEEDED, a GOT and a PLT. The
 * kernel loads only the PT_LOAD segments and ignores PT_INTERP, so the
 * program starts at _start as any other, with the libc inside it (the
 * sysroot has only libc.a). Before the constructors and main, _libc_start
 * calls this when _DYNAMIC is there, and it does the work of ld.so:
 *
 *   1. the program becomes module 0 of the global scope (load bias 0): a
 *      library that uses a variable the program has copied (COPY) finds the
 *      copy, as on Linux;
 *   2. DT_NEEDED, each with its own DT_NEEDED, through dl_carica (the same
 *      search as dlopen: LD_LIBRARY_PATH, DT_RUNPATH with $ORIGIN, /lib,
 *      /exos/lib, /exwin/lib and the same on the CD);
 *   3. the program's relocations: GLOB_DAT, JUMP_SLOT, 64/32, COPY;
 *   4. the constructors of the libraries, dependencies first.
 *
 * The libraries find malloc and printf in the libc's table, as with dlopen.
 * ! Only in the libc of the sysroot (EXOS_LIBC_PORTATI): the system's own
 * programs are linked with --gc-sections and must not keep the loader.
 * ! A library that cannot be found stops the program before main, with the
 * reason on stderr and exit code 127, as ld.so does.
 * ! The address of a library function taken in the program is the library's
 * address, not the program's PLT slot: no canonical PLT. Comparing such a
 * pointer from both sides is the only thing that differs from Linux. */
#ifdef EXOS_LIBC_ELF
static const DlDin *g_ld_prog_din;        /* the program's, from its PT_DYNAMIC */
static uintptr_t    g_ld_prog_base;       /* 0, or how far the kernel moved a PIE */
#define DL_PROG_DIN g_ld_prog_din
#define DL_PROG_BASE g_ld_prog_base
#else
extern const DlDin _DYNAMIC[] __attribute__((weak));
#define DL_PROG_DIN _DYNAMIC
#define DL_PROG_BASE ((uintptr_t)0)
#endif

static void dl_muori(const char *argv0)
{
    const char *e = g_dl_errore ? g_dl_errore : "shared object not loaded";

    write(2, argv0, strlen(argv0));
    write(2, ": ", 2);
    write(2, e, strlen(e));
    write(2, "\n", 1);
    _exit(127);
}

void __exos_dl_avvio_programma(const char *argv0)
{
    DlModulo     *m = &g_dl_prog_collegato;
    const DlDin  *d;
    const char   *runpath = 0;
    uintptr_t     rel = 0, jmp = 0;
    size_t        reln = 0, jmpn = 0;
    char         *origine;

#ifdef EXOS_LIBC_ELF
    /* called by the program's _libc_start: the interpreter already did it */
    if (g_ld_avviato > 1) return;
    g_ld_avviato = 2;
#endif
    if (!DL_PROG_DIN) return;                    /* a static program: nothing to do */
    if (!argv0) argv0 = "?";
    m->percorso = strdup(argv0);
    origine = strdup(argv0);
    if (!m->percorso || !origine) { dl_dici("out of memory", argv0); dl_muori(argv0); }
    m->base = DL_PROG_BASE;                      /* ET_EXEC: 0, addresses are absolute */
    m->din = DL_PROG_DIN;
    m->conta = 1 << 30;                          /* never closed */
    for (d = m->din; d->d_tag; d++) {
        switch (d->d_tag) {
        case 5:  m->str = (const char *)(m->base + d->d_val); break;
        case 6:  m->sim = (const DlSim *)(m->base + d->d_val); break;
        case DL_DT_REL:   rel = m->base + d->d_val; break;
        case DL_DT_RELSZ: reln = d->d_val / sizeof(DlRel); break;
        case 23: jmp = m->base + d->d_val; break;
        case 2:  jmpn = d->d_val / sizeof(DlRel); break;
        }
    }
    for (d = m->din; d->d_tag; d++)
        if ((d->d_tag == 29 || d->d_tag == 15) && m->str) runpath = m->str + d->d_val;
    dl_tabelle(m, m->din, m->base);
    if (!m->sim || !m->str) { dl_dici("no dynamic symbol table", argv0); dl_muori(argv0); }
    if (dl_tab_metti(&g_dlm_tab, 0, m) != 0) { dl_dici("out of memory", argv0); dl_muori(argv0); }
#ifdef EXOS_LIBC_ELF
    /* where the program is: RTLD_NEXT from it starts after it */
    {
        int i;
        for (i = 0; i < g_ld_phnum; i++)
            if (g_ld_phdr[i].p_type == 1 && g_ld_phdr[i].p_memsz) {
                uintptr_t a = (m->base + (uintptr_t)g_ld_phdr[i].p_vaddr) & ~(uintptr_t)4095;
                uintptr_t z = m->base + (uintptr_t)(g_ld_phdr[i].p_vaddr + g_ld_phdr[i].p_memsz);
                if (!m->mappa || a < (uintptr_t)m->mappa) {
                    m->misura += m->mappa ? (uintptr_t)m->mappa - a : 0;
                    m->mappa = (void *)a;
                }
                if (z > (uintptr_t)m->mappa + m->misura) m->misura = z - (uintptr_t)m->mappa;
            }
    }
#endif

    { char *b = strrchr(origine, '/'); if (b) *b = 0; else strcpy(origine, "."); }
    {
        /* the program: the root of the chain, kept for dlopen */
        static DlCatena radice;

        dl_anello(&radice, m->din, m->str);
        radice.origine = strdup(origine);
        radice.su = 0;
        g_dl_catena = &radice;
        g_dl_radice = &radice;
    }
    for (d = m->din; d->d_tag; d++) {
        DlModulo *dm;
        if (d->d_tag != 1) continue;             /* DT_NEEDED */
        if (dl_libc_nominata(m->str + d->d_val)) continue;
        dm = dl_carica(m->str + d->d_val, runpath, origine);
        if (!dm) dl_muori(argv0);
        if (dl_dip_metti(m, dm) != 0) { dl_dici("out of memory", argv0); dl_muori(argv0); }
    }
    g_dl_catena = 0;
    free(origine);
    if (dl_finisci(0, m, (const DlRel *)rel, rel ? reln : 0,
                   (const DlRel *)jmp, jmp ? jmpn : 0) != 0)
        dl_muori(argv0);
}

static void dl_chiudi(DlModulo *m)
{
    int i;

    if (!m || m->magia != DL_MOD_MAGIA || --m->conta > 0) return;
    for (i = (int)m->fini_n - 1; i >= 0; i--)
        if (m->fini_v[i] && m->fini_v[i] != (void (*)(void))-1) m->fini_v[i]();
    if (m->fini) m->fini();
    for (i = 0; i < m->ndip; i++) dl_chiudi(m->dip[i]);
    dl_libera(m);
}

/* a symbol in module m or in what it depends on, breadth first */
static void *dl_nel_grafo(DlModulo *m, const char *nome)
{
    DlModulo **coda, **v;
    void      *p = 0;
    int        a = 0, z = 0, posti = 32, i, j;

    coda = (DlModulo **)malloc((size_t)posti * sizeof(DlModulo *));
    if (!coda) return dl_nel_modulo(m, nome, 0, 0);
    coda[z++] = m;
    while (a < z && !p) {
        DlModulo *x = coda[a++];
        if ((p = dl_nel_modulo(x, nome, 0, 0)) != 0) break;
        for (i = 0; i < x->ndip; i++) {
            for (j = 0; j < z && coda[j] != x->dip[i]; j++) { }
            if (j < z) continue;
            if (z == posti) {
                v = (DlModulo **)realloc(coda, (size_t)posti * 2 * sizeof(DlModulo *));
                if (!v) break;
                coda = v; posti *= 2;
            }
            coda[z++] = x->dip[i];
        }
    }
    free(coda);
#ifndef EXOS_LIBC_ELF
    /* ! THE LIBC IS A DEPENDENCY OF EVERY LIBRARY (30 November 2026): in a
     * static program it is not a module (dl_libc_nominata skips the
     * DT_NEEDED), so dlsym on /lib/libresolv.so.2 - which only names the
     * libc - found no res_query. On Linux dlsym searches the handle's
     * dependencies, the libc among them: the same here, last. */
    if (!p) p = dl_tabella(g_dl_libc, g_dl_libc_n, nome);
#endif
    return p;
}

/* RTLD_NEXT: the first definition in the modules after the caller's, in the
 * order of the global scope. ! Until 19 November 2026 RTLD_NEXT was the
 * global scope: a library that wraps a function of the libc and calls the
 * real one through RTLD_NEXT found itself again, and ran in circles. */
static void *dl_dopo(const void *chi, const char *nome)
{
    uintptr_t x = (uintptr_t)chi;
    DlTab    *t = dl_tab_leggi(&g_dlm_tab);
    int       i, k = -1;

    for (i = 0; t && i < t->n; i++) {
        DlModulo *m = (DlModulo *)t->v[i];
        if (m && m->mappa && x >= (uintptr_t)m->mappa && x < (uintptr_t)m->mappa + m->misura) { k = i; break; }
    }
    /* not in a module: the program (module 0 if it is linked to any) */
    if (k < 0 && t && t->n > 0 && t->v[0] == &g_dl_prog_collegato) k = 0;
    for (i = k + 1; t && i < t->n; i++) {
        DlModulo    *m = (DlModulo *)t->v[i];
        const DlSim *s = 0;
        void        *p;
        if (!m) continue;
        p = dl_nel_modulo(m, nome, &s, 0);
        if (p || s) return p;
    }
#ifndef EXOS_LIBC_ELF
    /* the libc is inside the program: after every library, as on Linux */
    return dl_tabella(g_dl_libc, g_dl_libc_n, nome);
#else
    return 0;
#endif
}

static int dl_addr_elf(const void *a, DlInfo *info)
{
    uintptr_t x = (uintptr_t)a;
    DlTab    *t = dl_tab_leggi(&g_dlm_tab);
    int       i;

    for (i = 0; t && i < t->n; i++) {
        DlModulo    *m = (DlModulo *)t->v[i];
        const DlSim *meglio = 0;
        unsigned int k;

        if (!m || x < (uintptr_t)m->mappa || x >= (uintptr_t)m->mappa + m->misura) continue;
        for (k = 1; k < m->nsim; k++) {
            const DlSim *s = &m->sim[k];
            uintptr_t    v = m->base + s->st_value;
            if (s->st_shndx == 0 || (s->st_info & 0xf) == 6 || v > x) continue;
            if (!meglio || v > m->base + meglio->st_value) meglio = s;
        }
        info->dli_fname = m->percorso;
        info->dli_fbase = m->mappa;
        info->dli_sname = meglio ? m->str + meglio->st_name : 0;
        info->dli_saddr = meglio ? (void *)(m->base + meglio->st_value) : 0;
        return 1;
    }
    return 0;
}

/* dl_iterate_phdr (D29: HotSpot lists the loaded libraries with it, Gecko's
 * memory reports, libgcc's unwinder): the program first with an empty name
 * and address 0 (a PIE: how far it was moved), then every module loaded, as glibc; under the
 * dlopen lock, which is recursive, so the function may dlopen. dlpi_adds and
 * dlpi_subs count the loads and unloads. */
typedef struct {
    uintptr_t          dlpi_addr;
    const char        *dlpi_name;
    const DlFase      *dlpi_phdr;
    unsigned short     dlpi_phnum;
    unsigned long long dlpi_adds, dlpi_subs;
    size_t             dlpi_tls_modid;
    void              *dlpi_tls_data;
} DlPhdrInfo;

static int dl_fasi_di(const void *testa, const DlFase **f, int *n)
{
    const DlTestaElf *t = (const DlTestaElf *)testa;

    if (!t || t->e_ident[0] != 0x7f || t->e_ident[1] != 'E' || t->e_ident[2] != 'L' ||
        t->e_ident[3] != 'F' || !t->e_phoff || !t->e_phnum) return 0;
    *f = (const DlFase *)((const char *)t + t->e_phoff);
    *n = t->e_phnum;
    return 1;
}

int dl_iterate_phdr(int (*fn)(DlPhdrInfo *, size_t, void *), void *dato)
{
    DlPhdrInfo info;
    DlTab     *t;
    int        i, j, r = 0, n = 0;
    const DlFase *f = 0;

    dl_prendi();
    memset(&info, 0, sizeof(info));
#ifdef EXOS_LIBC_ELF
    f = g_ld_phdr; n = g_ld_phnum;
#else
    if (&__ehdr_start) dl_fasi_di(&__ehdr_start, &f, &n);
#endif
    info.dlpi_adds = g_dl_aggiunti;
    info.dlpi_subs = g_dl_tolti;
    if (f) {
        uintptr_t dim = dl_tls_programma();

        info.dlpi_addr  = DL_PROG_BASE;
        info.dlpi_name  = "";
        info.dlpi_phdr  = f;
        info.dlpi_phnum = (unsigned short)n;
        /* (voce 180 L 4.5) the calling thread's TLS of each object, as glibc:
         * the program's static block under the thread pointer */
        if (dim) info.dlpi_tls_data = (void *)(dl_tp() - dim);
        r = fn(&info, sizeof(info), dato);
    }
    t = dl_tab_leggi(&g_dlm_tab);
    for (i = 0; !r && t && i < t->n; i++) {
        DlModulo *m = (DlModulo *)t->v[i];
        uintptr_t b;

        if (!m || m == &g_dl_prog_collegato || m->magia != DL_MOD_MAGIA) continue;
        for (j = 0; j < i && t->v[j] != m; j++) ;
        if (j < i) continue;                                /* the libc, asked twice */
        b = m->base;
        if (b < (uintptr_t)m->mappa || b >= (uintptr_t)m->mappa + m->misura ||
            !dl_fasi_di((const void *)b, &f, &n)) continue;
        memset(&info, 0, sizeof(info));
        info.dlpi_addr  = b;
        info.dlpi_name  = m->percorso ? m->percorso : "";
        info.dlpi_phdr  = f;
        info.dlpi_phnum = (unsigned short)n;
        info.dlpi_adds  = g_dl_aggiunti;
        info.dlpi_subs  = g_dl_tolti;
        info.dlpi_tls_modid = (size_t)m->tls_id;
        info.dlpi_tls_data  = dl_tls_dato_mio(m->tls_id);   /* NULL until this thread used it */
        r = fn(&info, sizeof(info), dato);
    }
    dl_lascia();
    return r;
}

#ifdef EXOS_LIBC_ELF
#include "libc_ld.c"                      /* the interpreter: /lib/ld-exos.so */
#endif

#undef int64_t
#undef intptr_t
