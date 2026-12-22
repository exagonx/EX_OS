/* tools/prove/tastigiu.c: libexwin.so's exwin_tasti_giu from a program that
 * is not under the focused window (the text console): the window server
 * must answer 0 and no keys (D54). Line "TG <answer> <keys down>". */
#include <stdio.h>
#include <dlfcn.h>

int main(void)
{
    void         *l = dlopen("libexwin.so", RTLD_NOW);
    int         (*giu)(unsigned char *);
    unsigned char b[64];
    int           r, i, n = 0;

    if (!l) { printf("TG NOLIB %s\n", dlerror()); return 2; }
    giu = (int (*)(unsigned char *))dlsym(l, "exwin_tasti_giu");
    if (!giu) { printf("TG NOSYM\n"); return 2; }
    r = giu(b);
    for (i = 0; i < 64; i++) n += b[i] != 0;
    printf("TG %d %d\n", r, n);
    return 0;
}
