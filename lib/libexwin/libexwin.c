/* =============================================================================
 * lib/libexwin/libexwin.c - libexwin.so
 * EX-OS — Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * WHAT A PROGRAM WITHOUT WINDOWS MAY ASK THE WINDOW SERVER (D54, the user,
 * 17 December 2026: "una libreria libexwin.so che copre queste esigenze,
 * cosi' evitiamo conflitti" - no fake libX11). A program in the Terminale
 * (FreeBASIC's MULTIKEY) asks the keys held down; it loads this library
 * with dlopen, so a program that never asks carries nothing.
 *
 *   int exwin_tasti_giu(unsigned char giu[64])
 *       1  the window with the keyboard is this program's or an ancestor's
 *          (the Terminale it runs in): giu has one bit per physical key -
 *          bit n = PC set 1 code n, bit 256 + n = code n after 0xE0
 *       0  another window has the keyboard: giu all zero
 *      -1  no window server for this user, or no answer
 *
 * ! THE SERVER DECIDES WHO SEES THE KEYS (wserver, WIN_MSG_TASTI_GIU): a
 * program that is not under the focused window gets 0, never the keys.
 * ============================================================================= */
#include "libc.h"
#include "../../drivers/wserver/win_proto.h"

EX_VERSIONE("libexwin", "0.001");

static int g_server = -1;

/* the server of this desktop: EXWIN_SERVER if a client wrote it (the
 * Terminale did, and its children inherit it), else the user's own name */
static int server(void)
{
    char        nome[64];
    const char *e;

    if (g_server >= 0) return g_server;
    win_nome_servizio(nome, sizeof(nome));
    e = getenv("EXWIN_SERVER");
    if (e && e[0] && strlen(e) < sizeof(nome)) strcpy(nome, e);
    g_server = ipc_lookup(nome);
    return g_server;
}

static int filtro_stato(const IpcMessage *m, void *dato)
{
    return (m->tipo == WIN_MSG_TASTI_STATO && (int)m->sender_pid == *(int *)dato)
           ? IPC_MIO : IPC_ALTRUI;
}

int exwin_tasti_giu(unsigned char giu[64])
{
    IpcMessage    meta;
    WinTastiGiu   r;
    unsigned char buf[IPC_MSG_MAX_DATA];
    int           s, giri;

    memset(giu, 0, 64);
    if ((s = server()) < 0) return -1;
    if (ipc_send((unsigned int)s, WIN_MSG_TASTI_GIU, 0, 0) < 0) { g_server = -1; return -1; }
    /* MULTIKEY is asked in a loop: an answer late by more than 200 ms is
     * a server that is busy, the next question gets a fresh one */
    for (giri = 0; giri < 4; giri++) {
        if (ipc_scegli(filtro_stato, &s, &meta, buf, sizeof(buf), 50) < 0) continue;
        if (meta.len < sizeof(r)) continue;
        memcpy(&r, buf, sizeof(r));
        if (!r.fuoco) return 0;
        memcpy(giu, r.giu, 64);
        return 1;
    }
    return -1;
}
