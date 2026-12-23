/* =============================================================================
 * kernel/syscall/utente.c - the program's memory, touched with care
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! THE ONLY INSTRUCTIONS OF THE KERNEL ALLOWED TO FAULT ON A BAD POINTER
 * (voce 179). Each one stands in a table with the address to go on from:
 * page_fault_handler tries everything it knows first (promised pages, swap,
 * the file, the stack that grows, copy-on-write) and only then asks
 * utente_ripara(). The caller gets "no" and returns -EFAULT; before, some
 * bullshit pointer killed the program in the middle of the kernel.
 *
 * SMAP (voce 193.4): stac and clac are here and nowhere else (utente_apri,
 * utente_chiudi). The calls that still use the program's pointers directly
 * run opened by syscall_handler; the ones in g_chiuse (syscall.c) do not.
 * ============================================================================= */
#include "kernel.h"
#include "syscall.h"
#include "sched.h"
#include "paging.h"

#ifndef PAGE_SIZE
#define PAGE_SIZE 4096u
#endif
#include "utente.h"
#include "fpu.h"        /* g_smap */

int       ut_byte(const void *p);                      /* the byte, -1 = bad */
int       ut_tocca(void *p);                           /* 0, -1 = not writable */
uintptr_t ut_copia(void *d, const void *s, uintptr_t n);   /* bytes NOT copied */
extern const uintptr_t ut_tabella[], ut_tabella_fine[];

#if defined(__x86_64__)
#define VOCE(a, b) "    .quad " a ", " b "\n"
__asm__(
"    .text\n"
"    .globl ut_byte, ut_tocca, ut_copia\n"
"ut_byte:\n"
"1:  movzbl (%rdi), %eax\n"
"    ret\n"
"ut_tocca:\n"
"2:  lock orb $0, (%rdi)\n"
"    xorl %eax, %eax\n"
"    ret\n"
"ut_copia:\n"
"    movq %rdx, %rcx\n"
"3:  rep movsb\n"
"4:  movq %rcx, %rax\n"
"    ret\n"
"5:  movl $-1, %eax\n"
"    ret\n"
"    .section .rodata.utente, \"a\"\n"
"    .balign 8\n"
#else
#define VOCE(a, b) "    .long " a ", " b "\n"
__asm__(
"    .text\n"
"    .globl ut_byte, ut_tocca, ut_copia\n"
"ut_byte:\n"
"    movl 4(%esp), %edx\n"
"1:  movzbl (%edx), %eax\n"
"    ret\n"
"ut_tocca:\n"
"    movl 4(%esp), %edx\n"
"2:  lock orb $0, (%edx)\n"
"    xorl %eax, %eax\n"
"    ret\n"
"ut_copia:\n"
"    pushl %edi\n"
"    pushl %esi\n"
"    movl 12(%esp), %edi\n"
"    movl 16(%esp), %esi\n"
"    movl 20(%esp), %ecx\n"
"3:  rep movsb\n"
"4:  movl %ecx, %eax\n"
"    popl %esi\n"
"    popl %edi\n"
"    ret\n"
"5:  movl $-1, %eax\n"
"    ret\n"
"    .section .rodata.utente, \"a\"\n"
"    .balign 4\n"
#endif
"    .globl ut_tabella, ut_tabella_fine\n"
"ut_tabella:\n"
VOCE("1b", "5b") VOCE("2b", "5b") VOCE("3b", "4b")
"ut_tabella_fine:\n"
"    .text\n");

#define AC_ACCESO 0x40000u
uintptr_t utente_apri(void)
{
    uintptr_t f;

    if (!g_smap) return AC_ACCESO;
    __asm__ volatile ("pushf; pop %0; stac" : "=r"(f) : : "memory", "cc");
    return f & AC_ACCESO;
}

void utente_chiudi(uintptr_t prima)
{
    if (!prima) __asm__ volatile ("clac" : : : "memory", "cc");
}

/* The address to go on from if `ip` may fault, else 0. */
uintptr_t utente_ripara(uintptr_t ip)
{
    const uintptr_t *v;

    for (v = ut_tabella; v < ut_tabella_fine; v += 2) if (v[0] == ip) return v[1];
    return 0;
}

int utente_intervallo(uintptr_t a, uintptr_t n)
{
    /* ! BELOW USER_SPACE_BASE IS THE KERNEL (analisi voce 4): mapped in every
     * directory; nothing of a program lives there. */
    return a >= USER_SPACE_BASE && a < USER_SPACE_END && n <= USER_SPACE_END - a;
}

/* How many of the `n` bytes from `p` can be read (or written), counted from
 * the first; every page is brought in on the way. */
uintptr_t utente_fin_dove(const void *p, uintptr_t n, int scrivi)
{
    uintptr_t a = (uintptr_t)p, i = 0, ac;

    if (!utente_intervallo(a, n)) return 0;
    ac = utente_apri();
    while (i < n) {
        if (scrivi ? ut_tocca((void *)(a + i)) < 0 : ut_byte((const void *)(a + i)) < 0) break;
        i += PAGE_SIZE - ((a + i) & (PAGE_SIZE - 1));
    }
    utente_chiudi(ac);
    return i < n ? i : n;
}

int copia_da_utente(void *d, const void *u, uintptr_t n)
{
    uintptr_t ac, r;

    if (!utente_intervallo((uintptr_t)u, n)) return -EFAULT;
    ac = utente_apri();
    r = ut_copia(d, u, n);
    utente_chiudi(ac);
    return r ? -EFAULT : 0;
}

int copia_a_utente(void *u, const void *s, uintptr_t n)
{
    uintptr_t ac, r;

    if (!utente_intervallo((uintptr_t)u, n)) return -EFAULT;
    ac = utente_apri();
    r = ut_copia(u, s, n);
    utente_chiudi(ac);
    return r ? -EFAULT : 0;
}

/* The string with its 0, at most `max` bytes: its length, -EFAULT, or
 * -ENAMETOOLONG. `d` NULL = only look. */
int stringa_da_utente(char *d, const char *u, uint32_t max)
{
    uint32_t  i;
    int       r = -ENAMETOOLONG;
    uintptr_t ac = utente_apri();

    for (i = 0; i < max; i++) {
        int c = utente_intervallo((uintptr_t)(u + i), 1) ? ut_byte(u + i) : -1;

        if (c < 0) { r = -EFAULT; break; }
        if (d) d[i] = (char)c;
        if (c == 0) { r = (int)i; break; }
    }
    utente_chiudi(ac);
    return r;
}
