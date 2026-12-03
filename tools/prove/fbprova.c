/* =============================================================================
 * tools/prove/fbprova.c - video_cambia from text mode, as nv50.drv does it
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     fbprova.drv FISICO [LxA]      (built as a .drv: video_cambia is for drivers)
 *
 * The .253 (nForce MCP73, GT218, 3 December 2026) froze dead at nv50.drv's
 * video_cambia after an update left it booting in text mode. Here QEMU's
 * standard VGA (Bochs, ports 0x1CE/0x1CF) is put in LxA at 32 bit by hand,
 * and the kernel is told the framebuffer is at FISICO (its BAR 0). It prints
 * the answer; if the kernel survives, the shell comes back.
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <libc.h>

static void bga(unsigned int idx, unsigned int val)
{
    ioport_out16(0x1CE, idx);
    ioport_out16(0x1CF, val);
}

int main(int argc, char **argv)
{
    VideoCambio v;
    unsigned int w = 1024, h = 768;
    int r;

    if (argc < 2) { printf("uso: fbprova.drv FISICO [LxA]\n"); return 1; }
    if (argc >= 3 && sscanf(argv[2], "%ux%u", &w, &h) != 2) return 1;
    if (ioport_bind(0x1CE, 2) != 0) { printf("fbprova: porte 0x1CE rifiutate\n"); return 1; }
    bga(4, 0);                  /* off */
    bga(1, w);
    bga(2, h);
    bga(3, 32);
    bga(4, 0x41);               /* on, linear framebuffer */
    memset(&v, 0, sizeof(v));
    v.fisico = (unsigned int)strtoul(argv[1], NULL, 0);
    v.larghezza = w; v.altezza = h; v.passo = w * 4; v.bit = 32;
    printf("fbprova: video_cambia 0x%08x %ux%u...\n", v.fisico, w, h);
    r = video_cambia(&v);
    printf("fbprova: video_cambia = %d (errno %d)\n", r, r ? errno : 0);
    return r ? 1 : 0;
}
