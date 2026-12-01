/* tools/prove/hwprova.c - who holds a card's ports (kernel 0.374, hw_rivendica)
 *
 *     hwprova.drv prendi BASE N SECONDI   bind N ports, hold them, exit
 *     hwprova.drv exec BASE               bind 8 ports, then exec the plain
 *                                         copy /a/hwprova: does it keep them?
 *     hwprova     leggi BASE SECONDI      (plain program) read a port, hold
 *     hwprova.drv nove BASE SECONDI       bind 64 windows of 8 (there were
 *                                         8 at most until kernel 0.375), hold
 *     hwprova.drv crolla BASE             bind 8 ports and die of a fault
 *     hwprova     gara GIRI FIGLI BASE    (plain program) each round starts
 *                                         FIGLI drivers that bind the same
 *                                         ports in the same microsecond:
 *                                         exactly one must win
 *
 * Built twice from this file: hwprova.drv (a driver, by its name) and
 * hwprova (not a driver). BASE in hex. Every line starts with HW so the test
 * finds it among the shell's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/wait.h>
#include <libc.h>

static unsigned int esa(const char *s) { return (unsigned int)strtoul(s, 0, 16); }

static void dormi(int s) { if (s > 0) sleep((unsigned int)s); }

int main(int argc, char **argv)
{
    const char *cosa = argc > 1 ? argv[1] : "";
    int         pid = (int)getpid();

    if (!strcmp(cosa, "prendi") && argc > 4) {
        unsigned int b = esa(argv[2]), n = (unsigned int)atoi(argv[3]);
        int r = ioport_bind(b, n);

        printf("HW %d prendi 0x%x: %s (%d)\n", pid, b, r == 0 ? "PRESO" : "RIFIUTATO", r);
        fflush(stdout);
        dormi(atoi(argv[4]));
        return r == 0 ? 0 : 1;
    }
    if (!strcmp(cosa, "exec") && argc > 2) {
        char *av[] = { "hwprova", "leggi", argv[2], "20", 0 };
        int   r = ioport_bind(esa(argv[2]), 8);

        printf("HW %d driver prende 0x%x: %d, ora exec di un programma qualunque\n",
               pid, esa(argv[2]), r);
        fflush(stdout);
        execv("/a/hwprova", av);
        printf("HW exec fallita\n");
        return 1;
    }
    if (!strcmp(cosa, "leggi") && argc > 3) {
        int r = ioport_in(esa(argv[2]));

        printf("HW %d non-driver legge 0x%x: %s (%d)\n", pid, esa(argv[2]),
               r < 0 ? "NEGATO" : "LETTO", r);
        fflush(stdout);
        dormi(atoi(argv[3]));
        return 0;
    }
    if (!strcmp(cosa, "nove") && argc > 3) {
        unsigned int b = esa(argv[2]), k;
        int r = 0;

        for (k = 0; k < 64; k++) {
            r = ioport_bind(b + k * 8, 8);
            if (r != 0) break;
        }
        if (k == 64) printf("HW %d nove: 64 finestre prese, nessuna rifiutata\n", pid);
        else printf("HW %d nove: %u finestre prese, la %u rifiutata (%d) a 0x%x\n",
                    pid, k, k + 1, r, b + k * 8);
        fflush(stdout);
        dormi(atoi(argv[3]));
        return 0;
    }
    if (!strcmp(cosa, "crolla") && argc > 2) {
        int r = ioport_bind(esa(argv[2]), 8);

        printf("HW %d prende 0x%x (%d) e muore di un fault\n", pid, esa(argv[2]), r);
        fflush(stdout);
        *(volatile int *)0 = 1;
        return 0;
    }
    if (!strcmp(cosa, "via") && argc > 3) {         /* a racer of "gara" */
        unsigned int b = esa(argv[2]);
        time_t       t = (time_t)atol(argv[3]);
        int          r;

        while (time(0) < t) ;
        r = ioport_bind(b, 8);
        sleep(1);
        return r == 0 ? 0 : 1;
    }
    if (!strcmp(cosa, "gara") && argc > 4) {
        int giri = atoi(argv[2]), figli = atoi(argv[3]), g, f, sbagliati = 0;
        unsigned int b = esa(argv[4]);

        for (g = 0; g < giri; g++) {
            char base[16], quando[24];
            int  vinti = 0, st;

            snprintf(base, sizeof(base), "%x", b + (unsigned int)g * 8);
            snprintf(quando, sizeof(quando), "%ld", (long)time(0) + 2);
            for (f = 0; f < figli; f++) {
                if (fork() == 0) {
                    char *av[] = { "hwprova.drv", "via", base, quando, 0 };
                    execv("/a/hwprova.drv", av);
                    _exit(3);
                }
            }
            for (f = 0; f < figli; f++)
                if (wait(&st) > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0) vinti++;
            if (vinti != 1) sbagliati++;
            printf("HW gara giro %d porte 0x%s: %d vincitori su %d\n", g, base, vinti, figli);
            fflush(stdout);
        }
        printf("HW gara FINE: %d giri con vincitori diversi da uno\n", sbagliati);
        return sbagliati != 0;
    }
    printf("HW uso: prendi|exec|leggi|nove|crolla|gara\n");
    return 2;
}
