/* =============================================================================
 * kernel/include/vga.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef VGA_H
#define VGA_H

#include "kernel.h"

/* Costanti colore VGA (4 bit) */
typedef enum {
    VGA_COLOR_BLACK         = 0,
    VGA_COLOR_BLUE          = 1,
    VGA_COLOR_GREEN         = 2,
    VGA_COLOR_CYAN          = 3,
    VGA_COLOR_RED           = 4,
    VGA_COLOR_MAGENTA       = 5,
    VGA_COLOR_BROWN         = 6,
    VGA_COLOR_LIGHT_GREY    = 7,
    VGA_COLOR_DARK_GREY     = 8,
    VGA_COLOR_LIGHT_BLUE    = 9,
    VGA_COLOR_LIGHT_GREEN   = 10,
    VGA_COLOR_LIGHT_CYAN    = 11,
    VGA_COLOR_LIGHT_RED     = 12,
    VGA_COLOR_LIGHT_MAGENTA = 13,
    VGA_COLOR_YELLOW        = 14,
    VGA_COLOR_WHITE         = 15,
} VGAColor;

/* =============================================================================
 * Console virtuali
 *
 * Quante ne esistono. Ognuna costa 4000 byte di BSS del kernel per il
 * proprio buffer di schermo, più un processo shell che ci gira sopra:
 * quattro erano il compromesso classico (Alt+F1..F4) fra averne
 * abbastanza e non sprecare RAM su una macchina che ne ha 32 MB.
 *
 * ! CINQUE DA QUANDO LA GRAFICA HA LA SUA. Il server a finestre si prendeva
 * una delle quattro — la seconda — e chi lavorava in testo si ritrovava con
 * tre console invece di quattro, senza averlo chiesto. Alt+F1..F4 restano di
 * chi scrive; la grafica sta sulla quinta, Alt+F5, e non toglie niente a
 * nessuno. Costa 4000 byte e una shell in piu'.
 *
 * ! E DEVE COMBACIARE CON KBD_N_CONSOLE, in drivers/kbd/kbd_proto.h: e' il
 * driver a tradurre Alt+Fn in un cambio di console, e se i due numeri
 * divergono l'ultima console esiste ma non ci si arriva — oppure si chiede al
 * kernel di mostrarne una che non c'e'.
 *
 * La console 0 è quella di SISTEMA: ci finiscono i messaggi del kernel
 * (klog/kprintf) e tutto ciò che viene scritto prima che esista un
 * processo. Vedi kernel/arch/x86/vga.c.
 * ============================================================================= */
#define VGA_N_CONSOLE   5

/* Funzioni aggiuntive vga.c */
uint8_t vga_get_row(void);
uint8_t vga_get_col(void);

/* Scrittura su una console specifica. Chi scrive passa il numero: non
 * esiste una "console corrente" globale, perché il kernel è preemptabile
 * e il timer potrebbe cambiarla in mezzo a una scrittura. */
void     vga_putchar_su(uint32_t n, char c);
void     vga_solo_seriale(char c);      /* la seriale e basta, nessuna console */
void     vga_clear_su(uint32_t n);
void     vga_setcolor_su(uint32_t n, uint8_t fg, uint8_t bg);

/* Passa la console al framebuffer VESA, se Stage 2 ne ha impostato uno.
 * Senza framebuffer non fa niente e la console resta quella di testo.
 *
 * ! VA CHIAMATA DOPO paging_init(): il framebuffer sta fuori dalla RAM e
 * questa funzione lo mappa. Vedi il commento esteso in vga.c. */
void     vga_init_grafica(const BootInfo *info);

/* Commutazione. Ritorna 0, o -1 se il numero non esiste. */
/* =============================================================================
 * Rimettere il modo testo senza il BIOS — la rete di sicurezza della grafica
 *
 * vga_hw_modo3()        parla solo alla scheda (kernel/arch/x86/vga_modo3.c)
 * vga_ripristina_testo() rimette anche la console e ridisegna (vga.c)
 *
 * Chi vuole «rimettere lo schermo» chiama la seconda. Il perche' per esteso,
 * e il limite dichiarato su hardware reale con una VESA attiva, stanno in
 * testa a vga_modo3.c.
 * ============================================================================= */
void     vga_hw_modo3(void);
/* 640x480 in 16 colours, four planes at 0xA0000 (voce 184 step E). 0, or -1
 * if no VGA answers at the ports. logo = 1: the logo's 16 blues in the DAC. */
int      vga_hw_modo12(void);
int      vga_a_piani(void);         /* 1: the console is in that mode */
extern volatile uint32_t g_console_scrive;    /* a character is being drawn: no preemption */
void     vga_hw_tavolozza(int logo);
#define VGA_LOGO_LIVELLI 16
extern const uint8_t vga_logo_rampa[VGA_LOGO_LIVELLI][3];
void     vga_ripristina_testo(void);

/* The boot logo (voce 150, kernel 0.378): see vga.c. */
void     vga_logo_inizia(const BootInfo *info);
void     vga_logo_configura(int logo, int verboso);
int      vga_logo_immagine(const uint8_t *d, uint32_t n);
void     vga_logo_avanza(uint32_t perm);
void     vga_logo_programma(void);
void     vga_logo_fine(int testo);
uint32_t vga_logo_stato(void);

int      vga_switch_console(uint32_t n);
void     vga_lf_nudo(uint32_t n, int si);   /* termios ONLCR off (0.279) */

/* @EXTASKBAR: the status bar on the last line (vga.c). n == 0 hides it. */
void     vga_barra(const uint16_t *celle, uint32_t n);
int      vga_barra_accesa(void);
uint32_t vga_visible_console(void);

/* The text of console n as lines: the character of every cell, trailing
 * blanks cut, '\n' after each line, empty lines at the bottom dropped.
 * Writes at most max bytes into out (no '\0'); returns how many. See
 * SYS_CONSOLE_TESTO. */
uint32_t vga_console_testo(uint32_t n, char *out, uint32_t max);

/* The log ring of the graphics console: the last REG_DIM bytes written to
 * it (32 KB), each line stamped «hh:mm:ss   pid  », oldest first, starting
 * on a whole line. At most max bytes, no '\0'. See SYS_CONSOLE_REGISTRO. */
uint32_t vga_console_registro(char *out, uint32_t max);
/* At the claim of the graphics console: its screen goes into the ring. */
void     vga_registro_semina(uint32_t n);

/* Dice dov'e' il framebuffer e che forma ha. Tutti zero = modo testo.
 * Serve a SYS_VIDEO_INFO, cioe' al server grafico in ring 3. */
/* =============================================================================
 * vga_geometria — quante colonne e quante righe ha la console ADESSO
 *
 * ! NON SONO 80x25 PER SEMPRE, ed e' esattamente l'errore che questa funzione
 * viene a correggere. In modo testo lo sono; su una console disegnata dentro un
 * framebuffer dipendono dalla risoluzione — a 800x600 col carattere 8x16 sono
 * cento colonne per trentasette righe.
 *
 * Il driver tty rispondeva a TTY_IOCTL_GETSIZE con due costanti, e chiunque
 * gliele chiedesse riceveva 80x25 su uno schermo che ne aveva 100x37: un
 * programma a schermo intero disegnava su tre quarti di schermo, e `telnet`
 * dichiarava all'altro capo (NAWS) una finestra che non era la sua.
 * ========================================================================== */
void vga_geometria(uint32_t *colonne, uint32_t *righe, uint32_t *px_w,
                   uint32_t *px_h);

/* The modes Stage 2 found (BootInfo modi_addr/modi_n), kept by vga_modi_prendi
 * at boot; SYS_VIDEO_MODI reads them. Entries are VideoModo (syscall.h), 8
 * bytes each. */
#define VGA_MODI_MAX 48
void     vga_modi_prendi(const BootInfo *info);
uint32_t vga_modi_n(void);
void     vga_modi_copia(void *dst, uint32_t n);
/* The card and the screen (BootInfo vid_addr), kept the same way; 1 if
 * there, and then 304 bytes copied into dst. */
int      vga_scheda_copia(void *dst);

/* Il framebuffer si e' spostato (SYS_VIDEO_CAMBIA): si mappa quello nuovo e
 * la console si rifa' sulla sua misura. 0, o -1 se non si e' potuto (e allora
 * resta quello di prima). */
int  vga_cambia_fb(paddr_t fisico, uint32_t w, uint32_t h, uint32_t pitch,
                   uint32_t bpp);

void vga_avvio_ricorda(void);          /* 0.393: right after vga_init_grafica */
#define VGA_FB_ALTO 0xFFFFFFFFu    /* vga_info_fb: a screen above 4 GB */
paddr_t vga_fb_fisico(void);
void vga_info_avvio(uint32_t *addr, uint32_t *pitch, uint32_t *w, uint32_t *h,
                    uint32_t *bpp);
int  vga_rendi_avvio(void);             /* 0.393: back to the boot mode */
void vga_info_fb(uint32_t *addr, uint32_t *pitch, uint32_t *w, uint32_t *h,
                 uint32_t *bpp);

/* The console a graphics server has taken, or -1 (syscall_impl.c keeps it,
 * and checks that its holder is still alive). vga.c never draws that
 * console on the framebuffer: the desktop is there. */
int32_t console_grafica_attuale(void);

#endif /* VGA_H */
