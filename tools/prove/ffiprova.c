/* tools/prove/ffiprova.c - libffi on EX-OS (tools/prova_libffi.sh, voce 144)
 *
 * 1. ffi_call: a function with int, double, pointer and a struct by value
 * 2. ffi_call with variadic arguments (printf-like, snprintf)
 * 3. a closure: a C function pointer made at run time, called from C
 *    (memory writable and executable: libffi's mmap)
 * 4. a closure passed to qsort as the comparator, 1000 numbers
 * 5. 200 closures made and freed: no leak of the executable pages
 * One line FF OK/NO per check, FF FINE TUTTO at the end if all are OK. */
#include <ffi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ok = 1;
static void giudica(int n, int bene, const char *cosa)
{
    printf("FF %s %d. %s\n", bene ? "OK" : "NO", n, cosa);
    if (!bene) ok = 0;
}

typedef struct { int a; double b; char c; } Mucchio;
static double somma(int i, double d, const char *s, Mucchio m)
{
    return i + d + (double)strlen(s) + m.a + m.b + m.c;
}

static void chiusura_somma(ffi_cif *cif, void *ret, void **args, void *dato)
{
    (void)cif;
    *(ffi_arg *)ret = *(int *)args[0] + *(int *)args[1] + *(int *)dato;
}

static void chiusura_confronta(ffi_cif *cif, void *ret, void **args, void *dato)
{
    const int *a = *(const int **)args[0], *b = *(const int **)args[1];
    (void)cif;
    ++*(int *)dato;
    *(ffi_arg *)ret = (ffi_arg)(ffi_sarg)((*a > *b) - (*a < *b));
}

int main(void)
{
    /* 1 */
    {
        ffi_type *campi[] = { &ffi_type_sint, &ffi_type_double, &ffi_type_schar, NULL };
        ffi_type tipo_m = { 0, 0, FFI_TYPE_STRUCT, campi };
        ffi_type *arg[] = { &ffi_type_sint, &ffi_type_double, &ffi_type_pointer, &tipo_m };
        ffi_cif cif;
        int i = 3; double d = 0.5; const char *s = "cinque"; Mucchio m = { 10, 0.25, 7 };
        void *val[] = { &i, &d, &s, &m };
        double r = 0;
        int st = ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 4, &ffi_type_double, arg);
        if (st == FFI_OK) ffi_call(&cif, FFI_FN(somma), &r, val);
        printf("    somma = %g (attesa 26.75)\n", r);
        giudica(1, st == FFI_OK && r == 26.75, "ffi_call: int, double, puntatore, struct per valore");
    }
    /* 2 */
    {
        ffi_type *arg[] = { &ffi_type_pointer, &ffi_type_sint, &ffi_type_pointer, &ffi_type_sint, &ffi_type_double };
        ffi_cif cif;
        char buf[64]; char *pb = buf; int n = sizeof buf; const char *fmt = "%d-%.2f"; int x = 42; double y = 2.5;
        void *val[] = { &pb, &n, &fmt, &x, &y };
        ffi_arg r = 0;
        int st = ffi_prep_cif_var(&cif, FFI_DEFAULT_ABI, 3, 5, &ffi_type_sint, arg);
        buf[0] = 0;
        if (st == FFI_OK) ffi_call(&cif, FFI_FN(snprintf), &r, val);
        printf("    snprintf -> \"%s\"\n", buf);
        giudica(2, st == FFI_OK && strcmp(buf, "42-2.50") == 0 && (int)r == 7, "ffi_call variadica (snprintf)");
    }
    /* 3 */
    {
        ffi_cif cif; ffi_type *arg[] = { &ffi_type_sint, &ffi_type_sint };
        void *codice = NULL; int dieci = 10, r = -1;
        ffi_closure *c = ffi_closure_alloc(sizeof(ffi_closure), &codice);
        if (c && ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 2, &ffi_type_sint, arg) == FFI_OK &&
            ffi_prep_closure_loc(c, &cif, chiusura_somma, &dieci, codice) == FFI_OK)
            r = ((int (*)(int, int))codice)(5, 7);
        printf("    chiusura(5, 7) = %d (attesa 22)\n", r);
        giudica(3, r == 22, "una chiusura chiamata dal C");
        if (c) ffi_closure_free(c);
    }
    /* 4 */
    {
        ffi_cif cif; ffi_type *arg[] = { &ffi_type_pointer, &ffi_type_pointer };
        void *codice = NULL; int chiamate = 0, i, ordinati = 1;
        int *v = malloc(1000 * sizeof(int));
        ffi_closure *c = ffi_closure_alloc(sizeof(ffi_closure), &codice);
        for (i = 0; i < 1000; i++) v[i] = (i * 7919) % 1000;
        if (c && ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 2, &ffi_type_sint, arg) == FFI_OK &&
            ffi_prep_closure_loc(c, &cif, chiusura_confronta, &chiamate, codice) == FFI_OK)
            qsort(v, 1000, sizeof(int), (int (*)(const void *, const void *))codice);
        else ordinati = 0;
        for (i = 1; i < 1000; i++) if (v[i - 1] > v[i]) ordinati = 0;
        printf("    qsort: %d confronti\n", chiamate);
        giudica(4, ordinati && chiamate > 1000, "una chiusura come confronto di qsort");
        if (c) ffi_closure_free(c);
        free(v);
    }
    /* 5 */
    {
        int giro, bene = 1;
        for (giro = 0; giro < 200 && bene; giro++) {
            ffi_cif cif; ffi_type *arg[] = { &ffi_type_sint, &ffi_type_sint };
            void *codice = NULL; int d = giro;
            ffi_closure *c = ffi_closure_alloc(sizeof(ffi_closure), &codice);
            if (!c || ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 2, &ffi_type_sint, arg) != FFI_OK ||
                ffi_prep_closure_loc(c, &cif, chiusura_somma, &d, codice) != FFI_OK ||
                ((int (*)(int, int))codice)(1, 2) != 3 + giro) bene = 0;
            if (c) ffi_closure_free(c);
        }
        giudica(5, bene, "200 chiusure fatte e liberate");
    }
    if (ok) printf("FF FINE TUTTO\n");
    return ok ? 0 : 1;
}
