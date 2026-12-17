/* =============================================================================
 * drivers/svga/bios.h - the video BIOS called live (voce 184 step D)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * ============================================================================= */
#ifndef SVGA_BIOS_H
#define SVGA_BIOS_H

/* What VBE function 4F01 says of a mode */
typedef struct {
    unsigned int fisico;            /* the linear framebuffer, 0 = none */
    unsigned int larghezza, altezza;
    unsigned int passo;             /* bytes per line */
    unsigned int bit;
    unsigned int attributi;         /* ModeAttributes */
} BiosModo;

/* the emulator's memory and the card's ROM: 0, or -1 with a reason printed */
int bios_apri(void);
/* int 10h with these registers; ax and bx come back. 0, or -1 when the BIOS
 * ran past the time allowed (it is stopped). */
int bios_int10(unsigned int *ax, unsigned int *bx, unsigned int cx,
               unsigned int dx, unsigned int es, unsigned int di);
/* VBE 4F01 into m: 0, or -1 */
int bios_vbe_info(unsigned int modo, BiosModo *m);
/* VBE 4F02 with the linear framebuffer: 0, or -1 */
int bios_vbe_metti(unsigned int modo);
/* VBE 4F03: the mode now, or -1 */
int bios_vbe_attuale(void);
/* mode 3, text 80x25: 0, or -1 */
int bios_testo(void);

#endif
