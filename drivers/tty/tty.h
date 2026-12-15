/* =============================================================================
 * drivers/tty/tty.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef TTY_H
#define TTY_H

#include "kernel.h"
#include "pty.h"       /* PtyTermios */

/* ioctl comandi TTY */
#define TTY_IOCTL_GETSIZE    0x01
#define TTY_IOCTL_SETRAW     0x02
#define TTY_IOCTL_SETCOOKED  0x03
#define TTY_IOCTL_CLEAR      0x04
#define TTY_IOCTL_SETCOLOR   0x05

/* Struttura dimensioni finestra */
typedef struct {
    uint16_t rows;
    uint16_t cols;
    uint16_t xpixel;
    uint16_t ypixel;
} TtyWinSize;

/* =============================================================================
 * Sorgente dell'input
 *
 * Da luglio 2026 la tastiera può essere servita in due modi diversi, e
 * il TTY deve sapere quale dei due è attivo:
 *
 *   TTY_INPUT_IPC       — /dev/kbd.drv gira come processo ring3, possiede
 *                          IRQ1 e le porte del KBC, e consegna righe
 *                          complete via IPC. È la configurazione normale.
 *   TTY_INPUT_INTERNAL  — nessun driver ring3 disponibile: il TTY
 *                          registra il proprio handler IRQ1 in-kernel e
 *                          fa tutto da sé (il comportamento storico).
 *                          Fallback, così un kbd.drv mancante o crashato
 *                          non lascia il sistema senza console.
 *   TTY_INPUT_NONE      — stato iniziale, fra drv_init() e la scelta
 *                          fatta da kernel_main al PASSO 14b.
 *
 * La scelta è fatta una volta da kernel_main, ma tty_set_input_source()
 * può essere richiamata a runtime: drv_read() la usa per degradare a
 * INTERNAL se il servizio kbd sparisce.
 * ============================================================================= */
#define TTY_INPUT_NONE      0
#define TTY_INPUT_INTERNAL  1
#define TTY_INPUT_IPC       2

void tty_set_input_source(int src);

/* =============================================================================
 * PER poll() — guardare l'input senza consumarlo, e aspettarlo senza bloccarsi
 *
 * Stesso motivo delle funzioni gemelle in kernel/include/pipe.h: poll() deve
 * guardare N sorgenti e bloccarsi una volta sola su tutte insieme, quindi gli
 * serve lo stato senza il consumo e la registrazione senza il blocco.
 *
 * ! `_locked`: si chiamano con gli interrupt gia' disabilitati. Fra il
 * «non c'e' niente» e il sched_block() non ci puo' stare niente, o si riapre
 * la race del risveglio perduto documentata in testa a tty.c — quella che nel
 * luglio 2026 teneva la shell ferma al prompt.
 *
 * ! IL POSTO IN ATTESA E' UNO SOLO PER TUTTO IL SISTEMA, non uno per console:
 * e' cosi' da sempre, perche' l'input lo serve il processo in primo piano e
 * di primo piano ce n'e' uno. tty_attesa_registra_locked rende 0 se il posto
 * e' di qualcun altro, e chi chiama deve ripiegare invece di rubarglielo.
 * ============================================================================= */
int  tty_input_pronto_locked(uint32_t console);

/* The termios of a text console (kernel 0.279): see tty.c. PtyTermios is in
 * kernel/include/pty.h. */
void tty_termios_leggi(uint32_t console, PtyTermios *out);
void tty_termios_scrivi(uint32_t console, const PtyTermios *t);
void tty_console_dati(uint32_t console, uint32_t quanti);
/* The Linux console's ioctls (kernel 0.389, voce 173): the keyboard mode
 * of a console (K_RAW 0, K_XLATE 1, K_MEDIUMRAW 2, K_UNICODE 3, K_OFF 4),
 * its display mode (KD_TEXT 0, KD_GRAPHICS 1), and a question to kbd.drv
 * for KDGKBENT and KDGETLED (-errno without kbd.drv). */
uint32_t tty_kbmodo(uint32_t console);
/* the console answers CSI 5n, 6n, c into its own input (0.389, vga.c) */
void     tty_console_risposta(uint32_t console, const char *s, uint32_t n);
int      tty_kbmodo_metti(uint32_t console, uint32_t modo);
uint32_t tty_kdmodo(uint32_t console);
int      tty_kdmodo_metti(uint32_t console, uint32_t modo);
int      tty_kbd_voce(uint32_t tabella, uint32_t indice, uint32_t *valore, uint32_t *led);
int  tty_attesa_registra_locked(unsigned int pid);
void tty_attesa_togli_locked(unsigned int pid);

/* Interfaccia driver standard */
int  drv_init(void);
int  drv_read(void *buf, size_t n);
int  drv_write(const void *buf, size_t n);
int  drv_ioctl(int cmd, void *arg);
void drv_exit(void);

/* Quale delle due strade serve la tastiera adesso: TTY_INPUT_*. Serve a una
 * diagnostica — le due si escludono a vicenda, e sapere su quale si e' finiti
 * e' la prima domanda quando nessun tasto fa niente. */
int tty_input_source(void);

#endif /* TTY_H */
