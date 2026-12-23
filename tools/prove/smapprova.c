/* tools/prove/smapprova.c - SMAP (voce 193.4): the program turns AC on by
 * itself before entering the kernel; the kernel must shut it at the door.
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void ac(int su)
{
#if defined(__x86_64__)
    if (su) __asm__ volatile ("pushf; orq $0x40000, (%%rsp); popf" : : : "memory", "cc");
    else    __asm__ volatile ("pushf; andq $~0x40000, (%%rsp); popf" : : : "memory", "cc");
#else
    if (su) __asm__ volatile ("pushf; orl $0x40000, (%%esp); popf" : : : "memory", "cc");
    else    __asm__ volatile ("pushf; andl $~0x40000, (%%esp); popf" : : : "memory", "cc");
#endif
}

int main(int argc, char **argv)
{
    char b[4096];
    size_t n;
    FILE *f = fopen("/proc/cpuinfo", "r");
    int smap = 0, p1, p2;

    while (f && (n = fread(b, 1, sizeof b - 1, f)) > 0) { b[n] = 0; if (strstr(b, " smap")) smap = 1; }
    if (f) fclose(f);
    printf("SMAPPROVA: smap %s\n", smap ? "acceso" : "assente"); fflush(stdout);
    if (argc > 1 && !strcmp(argv[1], "ac")) ac(1);
    p1 = getppid(); ac(0); p2 = getppid();
    printf("SMAPPROVA: %s\n", p1 == p2 && p1 > 0 ? "FINE" : "NO");
    return !(p1 == p2 && p1 > 0);
}
