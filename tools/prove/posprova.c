/* =============================================================================
 * tools/prove/posprova.c - printf with positional arguments, setlocale with
 * the names of real locales, pthread_mutex_timedlock (voce 180 G, H, I)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * posprova: lines "PP ok"/"PP MALE", then "PP FINE TUTTO" or
 * "PP FINE CON ERRORI". It passes on Linux too (the reference), with
 * it_IT.UTF-8 installed there.
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <locale.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <iconv.h>

static int g_male = 0;

static void esito(int ok, const char *cosa)
{
    printf("PP %s %s\n", ok ? "ok  " : "MALE", cosa);
    fflush(stdout);
    if (!ok) g_male++;
}

static void uguale(const char *avuto, const char *atteso, const char *cosa)
{
    char b[256];
    int  ok = strcmp(avuto, atteso) == 0;

    if (ok) snprintf(b, sizeof b, "%s: \"%s\"", cosa, avuto);
    else    snprintf(b, sizeof b, "%s: \"%s\", doveva essere \"%s\"", cosa, avuto, atteso);
    esito(ok, b);
}

/* --- I --------------------------------------------------------------------- */
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static volatile int    g_preso;

static void *tiene_poco(void *a)
{
    pthread_mutex_lock(&g_m);
    g_preso = 1;
    usleep((useconds_t)(long)a);
    pthread_mutex_unlock(&g_m);
    return NULL;
}

static long long ora_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void tra(struct timespec *t, long ms)
{
    clock_gettime(CLOCK_REALTIME, t);
    t->tv_sec  += ms / 1000;
    t->tv_nsec += (ms % 1000) * 1000000L;
    if (t->tv_nsec >= 1000000000L) { t->tv_sec++; t->tv_nsec -= 1000000000L; }
}

int main(void)
{
    char b[256];

    /* G */
    snprintf(b, sizeof b, "%2$s di %1$s", "Roma", "il Colosseo");
    uguale(b, "il Colosseo di Roma", "%2$s di %1$s");
    snprintf(b, sizeof b, "%3$d-%1$d-%2$d", 1, 2, 3);
    uguale(b, "3-1-2", "%3$d-%1$d-%2$d");
    snprintf(b, sizeof b, "%1$s %1$s", "due");
    uguale(b, "due due", "lo stesso argomento due volte");
    snprintf(b, sizeof b, "%2$lld %1$.2f %3$c", 2.5, 1234567890123LL, 'z');
    uguale(b, "1234567890123 2.50 z", "long long, double e char in disordine");
    snprintf(b, sizeof b, "[%1$*2$d] [%3$-*2$s]", 42, 6, "ab");
    uguale(b, "[    42] [ab    ]", "larghezza da un argomento (*2$)");
    snprintf(b, sizeof b, "%1$.*2$s", "abcdef", 3);
    uguale(b, "abc", "precisione da un argomento (.*2$)");
    snprintf(b, sizeof b, "%2$Lf %1$x %3$s", 255u, (long double)1.5, "fine");
    uguale(b, "1.500000 ff fine", "long double fra un unsigned e una stringa");
    snprintf(b, sizeof b, "%d%% %s", 5, "senza $");
    uguale(b, "5% senza $", "senza posizioni come prima");
    snprintf(b, sizeof b, "%1$s%%%2$d", "x", 7);
    uguale(b, "x%7", "%% fra due posizioni");
    {
        /* more arguments than the stack table holds (16) */
        snprintf(b, sizeof b, "%20$d %1$d %18$s", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
                 11, 12, 13, 14, 15, 16, 17, "diciotto", 19, 20);
        uguale(b, "20 1 diciotto", "venti argomenti");
    }

#ifdef __exos__
    /* L: %p with its width and every digit (glibc writes 0x1234, not
     * zero-padded: EX-OS keeps its own form) */
    snprintf(b, sizeof b, "[%-22p] [%22p]", (void *)0x1234, (void *)0x1234);
    if (sizeof(void *) == 4)
        uguale(b, "[0x00001234            ] [            0x00001234]", "%p con larghezza (32 bit)");
    else
        uguale(b, "[0x0000000000001234    ] [    0x0000000000001234]", "%p con larghezza (64 bit)");
    {
        /* the stack canary comes from SYS_RANDOM (240): it answers 8 bytes */
        unsigned long v = 0;
        long          r;
        extern __UINTPTR_TYPE__ __stack_chk_guard;
        __asm__ volatile ("int $0x80" : "=a"(r) : "a"(240), "b"(&v), "c"(sizeof(v)) : "memory");
        snprintf(b, sizeof b, "SYS_RANDOM da' %ld byte, canarino %#lx", r, (unsigned long)__stack_chk_guard);
        esito(r == (long)sizeof(v) && (__stack_chk_guard & 0xFF) == 0 && __stack_chk_guard != 0, b);
    }
#endif

    /* H */
    {
        const char *r = setlocale(LC_ALL, "C.UTF-8");
        esito(r != NULL, "setlocale C.UTF-8");
        r = setlocale(LC_ALL, "it_IT.UTF-8");
        esito(r != NULL && strcmp(r, "it_IT.UTF-8") == 0, "setlocale(LC_ALL, \"it_IT.UTF-8\") lo accetta e lo dice");
        r = setlocale(LC_MESSAGES, NULL);
        esito(r != NULL && strcmp(r, "it_IT.UTF-8") == 0, "LC_MESSAGES dice it_IT.UTF-8 (gettext traduce)");
        esito(MB_CUR_MAX > 1, "LC_CTYPE e' UTF-8 (MB_CUR_MAX > 1)");
        {
            wchar_t w[4];
            size_t  n = mbstowcs(w, "\xc3\xa8", 4);
            esito(n == 1 && w[0] == 0xE8, "mbstowcs legge la e accentata");
        }
        r = setlocale(LC_ALL, "it_IT.ISO-8859-1");
        esito(r == NULL, "it_IT.ISO-8859-1 rifiutata (non e' UTF-8)");
        r = setlocale(LC_ALL, "xx_YY.utf8");
#ifdef __exos__
        esito(r != NULL && strcmp(r, "xx_YY.utf8") == 0, "xx_YY.utf8 accettata come UTF-8 (come musl)");
#endif
        setlocale(LC_ALL, "C");
        setlocale(LC_CTYPE, "it_IT.UTF-8");
        r = setlocale(LC_ALL, NULL);
        snprintf(b, sizeof b, "%s", r ? r : "(NULL)");
        esito(r != NULL && strstr(r, "LC_CTYPE=it_IT.UTF-8") != NULL && strstr(r, "LC_NUMERIC=C") != NULL,
              "forma composta con il nome");
        if (r) {
            char salvata[256];
            snprintf(salvata, sizeof salvata, "%s", r);
            setlocale(LC_ALL, "C");
            r = setlocale(LC_ALL, salvata);
            esito(r != NULL && strcmp(setlocale(LC_CTYPE, NULL), "it_IT.UTF-8") == 0, "la forma composta si rimette");
        }
        setlocale(LC_ALL, "C");
    }

    /* H: iconv's single-byte code pages */
    {
        static const struct { const char *cs; const char *byte; const char *utf8; } t[] = {
            { "ISO-8859-2",   "\xa3\xf3" "d\xbc", "\xc5\x81\xc3\xb3" "d\xc5\xba" },   /* Lodz */
            { "WINDOWS-1251", "\xc6\xe8",         "\xd0\x96\xd0\xb8" },           /* Zhi */
            { "KOI8-R",       "\xf6\xc9",         "\xd0\x96\xd0\xb8" },
            { "ISO-8859-7",   "\xe1\xe2",         "\xce\xb1\xce\xb2" },           /* alpha beta */
            { "CP850",        "\x8a\xd5",         "\xc3\xa8\xc4\xb1" },           /* e-grave, dotless i */
            { "cp1250",       "\x8a",              "\xc5\xa0" },                   /* S-caron */
        };
        int i;
        for (i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
            char    in[16], out[32], *pi, *po;
            size_t  ni, no, r1, r2;
            iconv_t a = iconv_open("UTF-8", t[i].cs), z = iconv_open(t[i].cs, "UTF-8");
            int     ok = a != (iconv_t)-1 && z != (iconv_t)-1;

            if (ok) {
                strcpy(in, t[i].byte); pi = in; ni = strlen(in); po = out; no = sizeof out;
                r1 = iconv(a, &pi, &ni, &po, &no); *po = 0;
                ok = r1 != (size_t)-1 && strcmp(out, t[i].utf8) == 0;
                strcpy(in, t[i].utf8); pi = in; ni = strlen(in); po = out; no = sizeof out;
                r2 = iconv(z, &pi, &ni, &po, &no); *po = 0;
                ok = ok && r2 != (size_t)-1 && strcmp(out, t[i].byte) == 0;
            }
            if (a != (iconv_t)-1) iconv_close(a);
            if (z != (iconv_t)-1) iconv_close(z);
            snprintf(b, sizeof b, "iconv %s <-> UTF-8", t[i].cs);
            esito(ok, b);
        }
    }

    /* I */
    {
        pthread_t       t;
        struct timespec q;
        long long       t0, dt;
        int             r;

        g_preso = 0;
        pthread_create(&t, NULL, tiene_poco, (void *)300000L);
        while (!g_preso) usleep(1000);
        tra(&q, 100);
        t0 = ora_ms();
        r  = pthread_mutex_timedlock(&g_m, &q);
        dt = ora_ms() - t0;
        snprintf(b, sizeof b, "timedlock scade: %s dopo %lld ms", r == ETIMEDOUT ? "ETIMEDOUT" : strerror(r), dt);
        esito(r == ETIMEDOUT && dt >= 80 && dt < 250, b);
        tra(&q, 2000);
        t0 = ora_ms();
        r  = pthread_mutex_timedlock(&g_m, &q);
        dt = ora_ms() - t0;
        snprintf(b, sizeof b, "timedlock lo prende quando si libera: %d dopo %lld ms", r, dt);
        esito(r == 0 && dt < 400, b);
        if (r == 0) pthread_mutex_unlock(&g_m);
        pthread_join(t, NULL);
        q.tv_sec = 0; q.tv_nsec = 0;
        r = pthread_mutex_timedlock(&g_m, &q);
        esito(r == 0, "timedlock su un lucchetto libero, scadenza passata: lo prende");
        pthread_mutex_unlock(&g_m);
        {
            pthread_mutex_t     e;
            pthread_mutexattr_t a;
            pthread_mutexattr_init(&a);
            pthread_mutexattr_settype(&a, PTHREAD_MUTEX_ERRORCHECK);
            pthread_mutex_init(&e, &a);
            pthread_mutex_lock(&e);
            tra(&q, 50);
            r = pthread_mutex_timedlock(&e, &q);
            esito(r == EDEADLK, "errorcheck gia' mio: EDEADLK");
            pthread_mutex_unlock(&e);
        }
    }

    /* L: popen past descriptor 32 (it kept the pid in a table of 32) */
    {
        int   tenuti[40], n = 0, i, st;
        char  b[64] = "";
        FILE *f;

        while (n < 40 && (tenuti[n] = dup(1)) >= 0 && tenuti[n] < 40) n++;
        f = popen("echo tubo", "r");
        esito(f != NULL && fileno(f) >= 32, "popen con il descrittore oltre 32");
        if (f != NULL) {
            if (fgets(b, sizeof b, f) == NULL) b[0] = 0;
            st = pclose(f);
            uguale(b, "tubo\n", "popen oltre 32: legge");
            esito(st == 0, "pclose oltre 32: aspetta il figlio (non ECHILD)");
        }
        for (i = 0; i < n; i++) close(tenuti[i]);
    }

    printf("PP FINE %s\n", g_male ? "CON ERRORI" : "TUTTO");
    return g_male ? 1 : 0;
}
