/* =============================================================================
 * drivers/accel/video_ferma.h - `<driver>.drv -ferma`, the client side
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * Shared by every driver that serves "video" (bga.drv 0.003, svga.drv 0.008, vmsvga.drv 0.003):
 * see video_proto.h, STOPPING THE DRIVER. One static function: include it
 * once, after libc.h and video_proto.h.
 * ============================================================================= */
#ifndef VIDEO_FERMA_H
#define VIDEO_FERMA_H

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"   /* its helpers are the server's */
#include "../wserver/win_proto.h"
#pragma GCC diagnostic pop

/* ! THE DESKTOP FIRST: it holds the screen, and only it can pause it - asked
 * for the boot mode (WIN_MSG_SCHERMO_MODO 0x0, wserver 0.034) it lays its
 * windows on it; then the service goes. Root may write to any graphics'
 * holder's mailbox (ipc_filtro lets root in). */
static int video_da_pid(const IpcMessage *m, void *dato)
{
    const unsigned int *q = (const unsigned int *)dato;

    return (m->sender_pid == q[0] && m->tipo == q[1]) ? IPC_MIO : IPC_ALTRUI;
}

static int video_ferma(const char *n)
{
    VideoInfo    a;
    IpcMessage   meta;
    VidEsito     e;
    int          svc, tenente;
    unsigned int q[2];

    if (getuid() != 0) { printf("%s: -ferma solo da root\n", n); return 1; }
    if (video_avvio(&a) != 0) {
        printf("%s: il kernel non sa il modo d'avvio (serve la 0.393): riavvia per toglierlo\n", n);
        return 1;
    }
    svc = ipc_lookup(VID_SERVIZIO);
    if (svc <= 0) { printf("%s: il servizio non e' acceso: niente da fermare\n", n); return 1; }
    tenente = console_grafica(5);
    if (tenente > 0) {
        WinRegione r;
        WinSchermo s;

        if (a.fisico == 0) {
            printf("%s: si e' partiti in modo testo e la scrivania non ci sta: chiudila prima\n", n);
            return 1;
        }
        memset(&r, 0, sizeof(r));
        memset(&s, 0, sizeof(s));
        s.esito = -ETIMEDOUT;
        q[0] = (unsigned int)tenente; q[1] = WIN_MSG_SCHERMATO;
        if (ipc_send((unsigned int)tenente, WIN_MSG_SCHERMO_MODO, &r, sizeof(r)) < 0 ||
            ipc_scegli(video_da_pid, q, &meta, &s, sizeof(s), 20000) < 0 || s.esito != 0) {
            printf("%s: la scrivania non torna al modo d'avvio (%d): il servizio resta\n", n, s.esito);
            return 1;
        }
    }
    memset(&e, 0, sizeof(e));
    e.esito = -ETIMEDOUT;
    q[0] = (unsigned int)svc; q[1] = VID_MSG_ESITO;
    if (ipc_send((unsigned int)svc, VID_MSG_FERMA, 0, 0) < 0 ||
        ipc_scegli(video_da_pid, q, &meta, &e, sizeof(e), 15000) < 0) {
        printf("%s: il servizio non risponde\n", n);
        return 1;
    }
    if (e.esito != 0) { printf("%s: il servizio non si ferma (errno %d)\n", n, -e.esito); return 1; }
    if (e.larghezza) printf("%s: servizio fermato, lo schermo e' tornato a %ux%u a %u bit\n",
                            n, e.larghezza, e.altezza, e.bit);
    else printf("%s: servizio fermato, lo schermo e' tornato in modo testo\n", n);
    return 0;
}

#endif
