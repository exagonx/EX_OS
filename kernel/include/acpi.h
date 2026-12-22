/* =============================================================================
 * kernel/include/acpi.h — the ACPI pieces needed to power off and reboot
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * See kernel/arch/x86/acpi.c. Not a general ACPI implementation: the FADT
 * (power-management ports, the reset register) and the S5 values from the
 * DSDT, which is what turning a real PC off takes.
 * ============================================================================= */
#ifndef EXOS_ACPI_H
#define EXOS_ACPI_H

/* Reads the tables and logs what it found. Interrupts on (it reads through
 * the paging window). Harmless where there is no ACPI. */
void acpi_init(void);

/* S5 ("soft off"). Returns only if the machine is still on. */
void acpi_spegni(void);

/* The RSDP a UEFI firmware handed over (BootInfo): low memory is not
 * searched. Before smp_init. */
void acpi_rsdp_uefi(uint64_t rsdp);
/* An ACPI table by its signature, through the XSDT or the RSDT: its physical
 * address, 0 = not there. */
uint64_t acpi_tabella(const char *firma);

/* The FADT reset register, when the firmware declares one. Returns only if
 * the machine did not reset. */
int  acpi_ha_reset(void);     /* the FADT declares a reset register */
void acpi_riavvia(void);

/* =============================================================================
 * THE AML INTERPRETER IN A MODULE (voce 149, kernel 0.381)
 *
 * /dev/acpi.mod is ACPICA (acpica/, the user's choice) with its OS layer
 * (kernel/moduli/acpi/osexos.c). The kernel loads it at boot when kernel.cfg
 * says acpi = 1 (the default), and a task "acpi" reads the tables, builds
 * the namespace and runs _INI - in the kernel's own address space, where the
 * module's mappings live. At power off acpi_spegni switches to that space
 * and lets ACPICA do the ACPI way: _PTS(5), _SST, the sleep registers with
 * the _S5 values. Missing, refused or failed: the old path below (the FADT
 * and the _S5_ package found by pattern) as before.
 *
 * Phase 1: no SCI, the machine stays in the mode the firmware left it in
 * until power off (ACPI mode then, as acpi_spegni always did). Events -
 * power button, lid, thermal zones - are a later step.
 * ============================================================================= */
#define ACPI_IF_ABI     1u

typedef struct {
    uint32_t    abi;                    /* ACPI_IF_ABI */
    uint32_t    dim;                    /* sizeof(AcpiModulo) */
    const char *versione;
    int       (*avvio)(void);           /* the "acpi" task: 0 = ready */
    int       (*spegni)(void);          /* S5; returns only if still on */
} AcpiModulo;

typedef struct {
    uint32_t    abi;                    /* ACPI_IF_ABI */
    uint32_t    dim;                    /* sizeof(AcpiInterfaccia) */
    /* physical memory in the kernel's space, uncached; NULL = no room */
    void     *(*mappa)(uint64_t fis, uint32_t byte);
    void      (*smappa)(void *v, uint32_t byte);
    uint64_t  (*rsdp)(void);            /* 0 = none */
    /* waits: sleeping when the scheduler runs, on the clock otherwise */
    void      (*dormi_ms)(uint32_t ms);
    void      (*attendi_us)(uint32_t us);
    void      (*cedi)(void);
    uint64_t  (*tempo_100ns)(void);
    uint32_t  (*filo)(void);            /* the current task's pid */
    int       (*registra)(const AcpiModulo *m);
} AcpiInterfaccia;

const AcpiInterfaccia *acpi_interfaccia(void);
/* PASSO 15: loads /dev/acpi.mod and starts the "acpi" task (acpi = 1) */
void acpi_modulo_avvio(int acceso);

#endif /* EXOS_ACPI_H */
