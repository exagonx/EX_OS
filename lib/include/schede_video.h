/* =============================================================================
 * lib/include/schede_video.h - which driver wants this display card
 * EX-OS - Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * The third table beside lib/rete.c (network) and lib/audio.c (sound), for
 * voce 157 (the user, 3/12/2026: "dare le istruzioni quando viene rilevato
 * che l'hardware non e' tutto supportato"). netupdate -check reads it to say
 * which dedicated video driver a card has and how to turn it on.
 *
 * ! A ROW MAY BE A WHOLE VENDOR (dispositivo PCI_QUALUNQUE 0xFFFF). NVIDIA is
 * told apart by the chip's architecture register, not by the PCI number:
 * nv40.drv and nv50.drv both sit on 10de:*, and the driver's own `-i` is the
 * only one that knows. So a lookup gives every row that matches, and the
 * caller asks each driver.
 *
 * ! `driver` NULL MEANS "KNOWN CARD, DRIVER STILL TO WRITE", as in the other
 * two tables. `uso` is the line to give the user: how to turn it on.
 * ============================================================================= */
#ifndef SCHEDE_VIDEO_H
#define SCHEDE_VIDEO_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned short venditore;
    unsigned short dispositivo;   /* 0xFFFF = every card of the vendor */
    const char    *modello;
    const char    *driver;        /* NULL = known, driver still to write */
    const char    *uso;           /* how to turn it on, for the user */
} VideoNota;

/* The k-th row matching the card (k = 0, 1, ...), NULL after the last. */
const VideoNota *video_riconosci(unsigned short venditore, unsigned short dispositivo, int k);
const VideoNota *video_nota(int i);
int              video_note(void);

#ifdef __cplusplus
}
#endif
#endif
