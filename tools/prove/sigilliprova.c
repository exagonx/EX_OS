/* =============================================================================
 * tools/prove/sigilliprova.c - memfd seals (kernel 0.396, voce 178)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * F_ADD_SEALS and F_GET_SEALS as Linux has them: what libfilezilla does with
 * its buffer pool (MFD_ALLOW_SEALING, ftruncate, F_SEAL_SHRINK, mmap), then
 * every seal and its refusal, F_SEAL_WRITE against a mapping of this process
 * and against one a child inherited with fork. Prints "SG OK/NO ...", the
 * last line "SG FINE TUTTO" or "SG FINE n NO". The same on Linux.
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <sys/stat.h>

static int g_no;

static void esito(int ok, const char *cosa)
{
    printf("SG %s %s\n", ok ? "OK" : "NO", cosa);
    if (!ok) g_no++;
}

/* -1 with this errno */
static int fallisce(int r, int e) { return r == -1 && errno == e; }

int main(void)
{
    const long P = 4096;
    int fd, fd2, f3, p[2], st;
    char *m, *m2, b[8] = "abcdefg";
    pid_t figlio;

    setvbuf(stdout, NULL, _IONBF, 0);

    /* 1. born without MFD_ALLOW_SEALING: F_SEAL_SEAL already */
    fd = memfd_create("prova", MFD_CLOEXEC);
    esito(fd >= 0, "memfd_create senza sigilli");
    esito(fcntl(fd, F_GET_SEALS) == F_SEAL_SEAL, "nasce con F_SEAL_SEAL");
    esito(fallisce(fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK), EPERM), "F_ADD_SEALS: EPERM");
    close(fd);

    /* 2. libfilezilla's buffer pool */
    fd = memfd_create("aio_buffer_pool", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    esito(fd >= 0, "memfd_create(MFD_ALLOW_SEALING)");
    esito(fcntl(fd, F_GET_SEALS) == 0, "nessun sigillo all'inizio");
    esito(ftruncate(fd, 4 * P) == 0, "ftruncate 16 KB");
    esito(fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK) == 0, "F_SEAL_SHRINK");
    esito(fcntl(fd, F_GET_SEALS) == F_SEAL_SHRINK, "F_GET_SEALS = SHRINK");
    m = mmap(NULL, 4 * P, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    esito(m != MAP_FAILED, "mmap scrivibile dopo SHRINK");
    if (m != MAP_FAILED) { memset(m, 'x', 4 * P); esito(m[4 * P - 1] == 'x', "scritto nella mappatura"); }
    esito(fallisce(ftruncate(fd, 2 * P), EPERM), "SHRINK: ftruncate piu' corto EPERM");
    esito(ftruncate(fd, 4 * P) == 0, "SHRINK: ftruncate uguale va");
    esito(ftruncate(fd, 6 * P) == 0, "SHRINK: ftruncate piu' lungo va");

    /* 3. F_SEAL_WRITE while this process maps it writable */
    esito(fallisce(fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE), EBUSY), "WRITE con mappatura scrivibile: EBUSY");
    esito(fcntl(fd, F_GET_SEALS) == F_SEAL_SHRINK, "dopo EBUSY il sigillo non c'e'");
    esito(pwrite(fd, b, 4, 0) == 4, "write ancora permessa");
    if (m != MAP_FAILED) munmap(m, 4 * P);
    esito(fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE) == 0, "WRITE dopo munmap");
    esito(fallisce(pwrite(fd, b, 4, 0), EPERM), "WRITE: write EPERM");
    m = mmap(NULL, P, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    esito(m == MAP_FAILED && errno == EPERM, "WRITE: mmap scrivibile EPERM");
    m = mmap(NULL, P, PROT_READ, MAP_SHARED, fd, 0);
    esito(m != MAP_FAILED && memcmp(m, "abcd", 4) == 0, "WRITE: mmap in lettura va e vede i dati");
    if (m != MAP_FAILED) munmap(m, P);

    /* 4. F_SEAL_GROW and F_SEAL_SEAL */
    esito(fcntl(fd, F_ADD_SEALS, F_SEAL_GROW) == 0, "F_SEAL_GROW");
    esito(fallisce(ftruncate(fd, 8 * P), EPERM), "GROW: ftruncate piu' lungo EPERM");
    esito(fcntl(fd, F_ADD_SEALS, F_SEAL_SEAL) == 0, "F_SEAL_SEAL");
    esito(fallisce(fcntl(fd, F_ADD_SEALS, F_SEAL_FUTURE_WRITE), EPERM), "dopo SEAL: EPERM");
    esito(fcntl(fd, F_GET_SEALS) == (F_SEAL_SHRINK | F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SEAL),
          "F_GET_SEALS = i quattro");
    esito(fallisce(fcntl(fd, F_ADD_SEALS, 0x1000), EPERM) || fallisce(fcntl(fd, F_ADD_SEALS, 0x1000), EINVAL),
          "sigillo sconosciuto rifiutato");
    close(fd);

    /* 5. GROW stops a write past the end; FUTURE_WRITE keeps the mapping */
    fd = memfd_create("crescita", MFD_ALLOW_SEALING);
    esito(ftruncate(fd, P) == 0 && fcntl(fd, F_ADD_SEALS, F_SEAL_GROW) == 0, "GROW su un oggetto da 4 KB");
    esito(pwrite(fd, b, 4, 0) == 4, "GROW: write dentro va");
    esito(fallisce(pwrite(fd, b, 4, P), EPERM), "GROW: write oltre la fine EPERM");
    m = mmap(NULL, P, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    esito(m != MAP_FAILED, "mmap scrivibile prima di FUTURE_WRITE");
    esito(fcntl(fd, F_ADD_SEALS, F_SEAL_FUTURE_WRITE) == 0, "FUTURE_WRITE con la mappatura: va");
    if (m != MAP_FAILED) { m[0] = 'Z'; esito(1, "la mappatura di prima scrive ancora"); }
    esito(fallisce(pwrite(fd, b, 1, 1), EPERM), "FUTURE_WRITE: write EPERM");
    m2 = mmap(NULL, P, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    esito(m2 == MAP_FAILED && errno == EPERM, "FUTURE_WRITE: nuova mmap scrivibile EPERM");
    if (m != MAP_FAILED) munmap(m, P);
    close(fd);

    /* 6. a writable mapping inherited by fork counts too */
    fd = memfd_create("figlio", MFD_ALLOW_SEALING);
    ftruncate(fd, 2 * P);
    m = mmap(NULL, 2 * P, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    esito(m != MAP_FAILED, "mmap prima di fork");
    if (pipe(p) != 0) { esito(0, "pipe"); return 1; }
    figlio = fork();
    if (figlio == 0) {
        char c;
        close(p[1]);
        m[P] = 'F';                         /* the child writes through it */
        read(p[0], &c, 1);                  /* until the parent says */
        _exit(m[P] == 'F' ? 0 : 3);
    }
    close(p[0]);
    if (m != MAP_FAILED) munmap(m, 2 * P);  /* the parent lets go of its own */
    usleep(200000);
    esito(fallisce(fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE), EBUSY), "WRITE con la mappatura del figlio: EBUSY");
    write(p[1], "v", 1);
    close(p[1]);
    waitpid(figlio, &st, 0);
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 0, "il figlio ha scritto nella memoria condivisa");
    esito(fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE) == 0, "WRITE dopo l'uscita del figlio");
    close(fd);

    /* 7. what is not a memfd */
    if (pipe(p) == 0) {
        esito(fallisce(fcntl(p[1], F_ADD_SEALS, F_SEAL_SHRINK), EINVAL), "una pipe (scrittura): EINVAL");
        esito(fallisce(fcntl(p[0], F_ADD_SEALS, F_SEAL_SHRINK), EPERM), "una pipe (lettura): EPERM");
        close(p[0]); close(p[1]);
    }
    fd2 = memfd_create("solalettura", MFD_ALLOW_SEALING);
    f3 = -1;
    {
        char perc[64];
        snprintf(perc, sizeof(perc), "/proc/self/fd/%d", fd2);
        f3 = open(perc, O_RDONLY);
    }
    if (f3 >= 0) {                          /* Linux: a read-only fd cannot seal */
        esito(fallisce(fcntl(f3, F_ADD_SEALS, F_SEAL_SHRINK), EPERM), "fd in sola lettura: EPERM");
        close(f3);
    }
    close(fd2);

    if (g_no) printf("SG FINE %d NO\n", g_no);
    else      printf("SG FINE TUTTO\n");
    return g_no ? 1 : 0;
}
