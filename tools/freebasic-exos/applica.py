#!/usr/bin/env python3
# =============================================================================
# tools/freebasic-exos/applica.py
# EX-OS — Extensible Operating System
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
# =============================================================================
"""Mette (o toglie) il bersaglio EX-OS nella runtime di un albero di FreeBASIC.

    python3 tools/freebasic-exos/applica.py <albero-fb> [--togli]

! PERCHE' UNO SCRIPT E NON UNA PATCH. Una patch a contesto scade appena
qualcuno tocca una riga vicina alle nostre. Qui si sostituiscono stringhe
ESATTE: sopravvive a tutto cio' che non tocca proprio quelle righe, e
quando invece le tocca LO DICE, invece di applicarsi a meta'. E' anche
idempotente: rilanciarlo non fa danni.

! DAL 14 DICEMBRE 2026 (voce 173) EX-OS PRENDE GLI STRATI DI LINUX,
src/rtlib/unix/ e src/rtlib/linux/, come un Linux qualunque. Ad agosto
EX-OS non aveva termios, segnali, thread ne' offset a 64 bit, e la runtime
aveva uno strato suo (src/rtlib/exos/, modellato su dos/) con 4 funzioni di
console: libfb.a chiamava 38 funzioni di piattaforma che nessuno definiva
(INKEY, GETKEY, MULTIKEY, LOCATE, COLOR, CLS, TIMER, SLEEP, SETDATE...), e
ogni programma che ne usava una non si collegava ("undefined reference to
fb_ConsoleKeyHit"). Oggi il sistema ha cio' che quegli strati chiedono
(/dev/tty, termios, i KD*/VT* della console Linux, ioperm, settimeofday,
pthread): e' il sistema che si adatta alla runtime, non il contrario.

Che cosa cambia:

  src/rtlib/fb_config.h   __exos__ -> HOST_EXOS, HOST_LINUX, HOST_UNIX
  src/rtlib/unix/hinit.c  TERM=vga (la console di EX-OS) e' una console
                          come "linux", se la console risponde a KDGKBMODE

Licenze: i file modificati appartengono a FreeBASIC: la runtime
(src/rtlib/) e' LGPL v2.1 con eccezione di collegamento.
"""

import os
import shutil
import sys

QUI = os.path.dirname(os.path.abspath(__file__))

# (percorso relativo, testo da cercare, testo da metterci)
MODIFICHE = [
    (
        "src/rtlib/fb_config.h",
        """#elif defined __linux__
	#define HOST_LINUX
	#define HOST_UNIX""",
        """#elif defined __exos__
	/* EX-OS (voce 173, 14/12/2026): the Linux layers, unix/ and linux/;
	   the system answers what they ask. HOST_EXOS for the few lines
	   that are EX-OS's own. */
	#define HOST_EXOS
	#define HOST_LINUX
	#define HOST_UNIX
#elif defined __linux__
	#define HOST_LINUX
	#define HOST_UNIX""",
    ),
    (
        "src/rtlib/unix/hinit.c",
        """	if ((!strcmp(term, "console")) || (!strncmp(term, "linux", 5)))
		__fb_con.inited = INIT_CONSOLE;""",
        """	if ((!strcmp(term, "console")) || (!strncmp(term, "linux", 5)))
		__fb_con.inited = INIT_CONSOLE;
#ifdef HOST_EXOS
	/* EX-OS's console is TERM=vga, and it answers the Linux console's
	   KD* ioctls; a pty inheriting TERM=vga does not, so ask it. */
	else if (!strcmp(term, "vga") && ioctl(STDIN_FILENO, KDGKBMODE, &i) == 0)
		__fb_con.inited = INIT_CONSOLE;
#endif""",
    ),
    (
        "src/rtlib/unix/hinit.c",
        """#include <sys/ioctl.h>
#include <fcntl.h>""",
        """#include <sys/ioctl.h>
#include <fcntl.h>
#ifdef HOST_EXOS
#include <linux/kd.h>
#endif""",
    ),
    # MULTIKEY IN THE EXWIN TERMINALE (D54, 22 December 2026): there is no X
    # server, so the X11 branch (or nothing, with DISABLE_X11) gave every key
    # up. The keys held down come from the window server through
    # libexwin.so, opened as libX11.so would be: the server answers only to
    # a program under the focused window (wserver, WIN_MSG_TASTI_GIU).
    (
        "src/rtlib/linux/io_multikey.c",
        """static int keyboard_init(void)
{""",
        """#ifdef HOST_EXOS
#include "../fb_private_hdynload.h"     /* with DISABLE_X11 nobody includes it */
typedef int (*EXWIN_TASTI_GIU)(unsigned char *giu);
static FB_DYLIB exwin_lib = NULL;
static struct { EXWIN_TASTI_GIU TastiGiu; } EXW = { NULL };

/* one bit per physical key: bit n = set 1 code n, bit 256 + n = after 0xE0
   (the arrows): FreeBASIC's SC_* are the set 1 codes, so both are n */
static void keyboard_exwin_handler(void)
{
	unsigned char giu[64];
	int i;

	if (EXW.TastiGiu(giu) != 1) {
		memset(key_state, FALSE, 128);
		return;
	}
	for (i = 0; i < 128; i++)
		key_state[i] = (((giu[i >> 3] | giu[32 + (i >> 3)]) >> (i & 7)) & 1) ? TRUE : FALSE;
}
#endif

static int keyboard_init(void)
{""",
    ),
    (
        "src/rtlib/linux/io_multikey.c",
        """		ioctl(key_fd, KDGETLED, &key_leds);
	}
""",
        """		ioctl(key_fd, KDGETLED, &key_leds);
	}
#ifdef HOST_EXOS
	else if (getenv("EXWIN_TERMINALE")) {
		const char *const funcs[] = { "exwin_tasti_giu", NULL };

		exwin_lib = fb_hDynLoad("libexwin.so", funcs, (void **)&EXW);
		if (!exwin_lib)
			return -1;
		__fb_con.keyboard_handler = keyboard_exwin_handler;
	}
#endif
""",
    ),
    (
        "src/rtlib/linux/io_multikey.c",
        """		key_fd = -1;
	}
""",
        """		key_fd = -1;
	}
#ifdef HOST_EXOS
	else if (exwin_lib) {
		fb_hDynUnload(&exwin_lib);
	}
#endif
""",
    ),
]


def applica(albero):
    fatti = posto = 0

    for rel, vecchio, nuovo in MODIFICHE:
        p = os.path.join(albero, rel)
        testo = open(p, encoding="utf-8").read()

        if nuovo in testo:
            print("  = %s (gia' a posto)" % rel)
            posto += 1
            continue

        if testo.count(vecchio) != 1:
            print("  ! %s: il punto di aggancio non c'e' o e' ambiguo (%d volte)"
                  % (rel, testo.count(vecchio)), file=sys.stderr)
            print("    Upstream ha toccato proprio quelle righe: va rifatto a mano.",
                  file=sys.stderr)
            sys.exit(1)

        open(p, "w", encoding="utf-8").write(testo.replace(vecchio, nuovo))
        print("  + %s" % rel)
        fatti += 1

    # ! lo strato di agosto, se l'albero lo ha ancora: con HOST_LINUX le sue
    # funzioni sarebbero doppie di quelle di unix/
    vecchio_strato = os.path.join(albero, "src/rtlib/exos")
    if os.path.isdir(vecchio_strato):
        shutil.rmtree(vecchio_strato)
        print("  - src/rtlib/exos/ (lo strato di agosto: ora unix/ e linux/)")

    print("\nApplicazione: %d modifiche, %d gia' a posto." % (fatti, posto))


def togli(albero):
    tolti = 0
    for rel, vecchio, nuovo in reversed(MODIFICHE):
        p = os.path.join(albero, rel)
        testo = open(p, encoding="utf-8").read()
        if nuovo not in testo:
            continue
        open(p, "w", encoding="utf-8").write(testo.replace(nuovo, vecchio))
        print("  - %s" % rel)
        tolti += 1

    print("\nRimozione: %d modifiche tolte." % tolti)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)

    albero = os.path.abspath(sys.argv[1])
    if not os.path.isfile(os.path.join(albero, "src/rtlib/fb_config.h")):
        print("'%s' non e' un albero di FreeBASIC" % albero, file=sys.stderr)
        sys.exit(1)

    if "--togli" in sys.argv:
        print("Tolgo il bersaglio exos da %s" % albero)
        togli(albero)
    else:
        print("Applico il bersaglio exos in %s" % albero)
        applica(albero)


if __name__ == "__main__":
    main()
