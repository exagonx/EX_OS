/* =============================================================================
 * lib/include/stdlib.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <stdlib.h> — allocazione, conversioni numeriche, qsort.
 *
 * PERCHE' QUESTO FILE E' UNA FACCIATA. Tutte le dichiarazioni della libc
 * di EX-OS stanno in un header solo, libc.h, e i programmi di /bin lo
 * includono cosi' com'e'. Questi header con i nomi standard esistono
 * perche' il codice scritto per un sistema POSIX — a cominciare da un
 * compilatore da portare — scrive #include <stdlib.h> e si aspetta che
 * funzioni.
 *
 * Sono volutamente sottili: rimandano a libc.h invece di dichiarare un
 * sottoinsieme proprio. Due elenchi della stessa funzione sono due elenchi
 * che prima o poi divergono, e la divergenza si manifesta come un
 * prototipo sbagliato — cioe' argomenti passati storti, non un errore di
 * compilazione.
 *
 * Quando la libc verra' spezzata in un archivio vero (libc.a, un file per
 * area), questi header prenderanno il proprio contenuto e libc.h restera'
 * per compatibilita'. Fino ad allora, la fonte unica e' una sola.
 * ============================================================================= */

#ifndef EXOS_STDLIB_H
#define EXOS_STDLIB_H

#include "libc.h"

/* Per il codice di terzi (EXOS_SOLO_POSIX), come glibc: <stdlib.h> porta con
 * se' <sys/types.h>, e con lui gli interi a larghezza fissa. I programmi di
 * EX-OS non lo vedono. */
#ifdef EXOS_SOLO_POSIX
#include <sys/types.h>
#endif

/* the load average over 1, 5 and 15 minutes (kernel 0.388, /proc/loadavg) */
#ifdef __cplusplus
extern "C" {
#endif
int getloadavg(double carico[], int n);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_STDLIB_H */
