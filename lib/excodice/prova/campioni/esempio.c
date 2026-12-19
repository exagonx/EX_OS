#include <stdio.h>
#include "mio.h"
#define MAX_RIGHE 100
#define QUADRATO(x) ((x) * (x))

/* a block comment
   across two lines */
typedef struct {
    int x, y;
    char *nome;
} Punto;

struct lista {
    struct lista *dopo;
    int valore;
} testa, *coda;

enum colore { ROSSO, VERDE = 2, BLU };

typedef int (*confronto)(const void *, const void *);

static int conta = 0;
const char *messaggi[] = { "uno", "due" };
unsigned long totale;

int somma(int a, int b);

int somma(int a, int b)
{
    int risultato = a + b;
    Punto p;
    for (int i = 0; i < 3; i++) risultato += i;
    p.x = risultato;
    return risultato; // fine
}

static void stampa(const Punto *p, int volte)
{
    char buf[64];
    if (volte > 0) printf("%d %s\n", p->x, "testo \"citato\"");
}
