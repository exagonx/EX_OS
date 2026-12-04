/* =============================================================================
 * kernel/moduli/acpi/ingresso.c - /dev/acpi.mod's entry point
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * The kernel hands its table (modulo.h); the "acpi" interface (the kernel's
 * acpi.h) gives the mappings, the waits and the clock; the module registers
 * avvio and spegni, which the kernel calls from its "acpi" task and from
 * acpi_spegni. See kernel/arch/x86/acpi.c and osexos.c.
 * ============================================================================= */
#include "modulo.h"
#include "ponte.h"

#define ACPIMOD_VERSIONE "0.001"

const AcpiInterfaccia     *g_k;
static const ModuloKernel *MK;

void ponte_log(int grave, const char *riga)
{
    MK->klog(grave == 2 ? LOG_ERROR : grave == 1 ? LOG_WARN : LOG_INFO, "ACPI: %s", riga);
}

void *ponte_alloca(unsigned long n) { return MK->kmalloc((size_t)n); }
void  ponte_libera(void *p)         { MK->kfree(p); }

static const AcpiModulo g_mod = {
    ACPI_IF_ABI,
    sizeof(AcpiModulo),
    ACPIMOD_VERSIONE,
    acpi_mod_avvio,
    acpi_mod_spegni,
};

int modulo_ingresso(const ModuloKernel *k)
{
    if (k == NULL || k->abi != MODULO_ABI || k->dim < sizeof(ModuloKernel)) return -1;
    MK = k;
    g_k = (const AcpiInterfaccia *)k->interfaccia("acpi", ACPI_IF_ABI);
    if (g_k == NULL || g_k->dim < sizeof(AcpiInterfaccia)) {
        k->klog(LOG_ERROR, "acpi.mod: the kernel has no \"acpi\" interface of abi %u",
                ACPI_IF_ABI);
        g_k = NULL;
        return -2;
    }
    k->klog(LOG_INFO, "acpi.mod %s: ACPICA 20260930", ACPIMOD_VERSIONE);
    return g_k->registra(&g_mod);
}
