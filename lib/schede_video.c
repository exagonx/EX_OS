/* =============================================================================
 * lib/schede_video.c - the display cards EX-OS has a dedicated driver for
 * EX-OS - Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * Why it exists: lib/include/schede_video.h. A card that is not here runs on
 * the generic VESA of svga.drv, which is not a fault: it is the default.
 * ============================================================================= */
#include "libc.h"
#include "schede_video.h"

#define QQ 0xFFFF

static const VideoNota g_note[] = {
    /* the Bochs display interface (voce 155, bga.drv 0.001) */
    { 0x1234, 0x1111, "QEMU/Bochs VGA", "/dev/bga.drv",
      "bga.drv -modi, poi bga.drv -install 1280x800 (la misura che vuoi) e riavvia" },
    { 0x80EE, 0xBEEF, "VirtualBox VGA", "/dev/bga.drv",
      "bga.drv -modi, poi bga.drv -install 1280x800 (la misura che vuoi) e riavvia" },
    /* VirtualBox's VMSVGA and VMware's SVGA II: the same device */
    { 0x15AD, 0x0405, "VMware SVGA II (VMSVGA di VirtualBox)", "/dev/vmsvga.drv",
      "vmsvga.drv -modi, poi vmsvga.drv -install 1280x800 (la misura che vuoi) e riavvia" },
    /* SiS 661/741/760 integrated (the Acer): mode by svga.drv, the 2D engine
     * offered by sis.drv -2dservizio, which hwconfig always writes */
    { 0x1039, 0x6330, "SiS 661/741/760 (Mirage)", "/dev/sis.drv",
      "nel blocco di /boot/avvio.sh scritto da hwconfig: sis.drv -2dservizio &" },
    /* NVIDIA: G80 and later, then NV4x - the driver's -i reads the chip */
    { 0x10DE, QQ, "NVIDIA G80/G9x/GT2xx", "/dev/nv50.drv",
      "nv50.drv -modi, poi nv50.drv -install 1024x768 (pannello: nv50.drv -install) e riavvia" },
    { 0x10DE, QQ, "NVIDIA NV4x (GeForce 6/7, C51/C61/C73)", "/dev/nv40.drv",
      "nv40.drv -stato, poi nv40.drv -install 1024x768 e riavvia" },
};

#define NOTE_N ((int)(sizeof(g_note) / sizeof(g_note[0])))

const VideoNota *video_riconosci(unsigned short venditore, unsigned short dispositivo, int k)
{
    int i;

    for (i = 0; i < NOTE_N; i++)
        if (g_note[i].venditore == venditore &&
            (g_note[i].dispositivo == QQ || g_note[i].dispositivo == dispositivo) && k-- == 0)
            return &g_note[i];
    return 0;
}

const VideoNota *video_nota(int i) { return (i >= 0 && i < NOTE_N) ? &g_note[i] : 0; }
int              video_note(void)  { return NOTE_N; }
