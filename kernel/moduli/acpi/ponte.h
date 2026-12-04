/* =============================================================================
 * kernel/moduli/acpi/ponte.h - between the module's two halves
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * ingresso.c speaks the kernel's headers (modulo.h, kernel.h), osexos.c
 * ACPICA's: the two sets of names do not live together (both have an
 * acpi.h, and kernel.h defines what ACPICA defines its own way). This is
 * all they share, in plain C.
 * ============================================================================= */
#ifndef ACPI_PONTE_H
#define ACPI_PONTE_H

#ifndef KERNEL_H                    /* ingresso.c has the kernel's types */
#include <stdint.h>
#endif
#include "../../include/acpi.h"     /* the kernel's: AcpiInterfaccia, AcpiModulo */

extern const AcpiInterfaccia *g_k;

void  ponte_log(int grave, const char *riga);   /* grave: 0 info, 1 warn, 2 error */
void *ponte_alloca(unsigned long n);
void  ponte_libera(void *p);

/* osexos.c */
int   acpi_mod_avvio(void);
int   acpi_mod_spegni(void);

#endif /* ACPI_PONTE_H */
