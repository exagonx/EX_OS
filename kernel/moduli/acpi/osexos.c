/* =============================================================================
 * kernel/moduli/acpi/osexos.c - ACPICA's OS layer for EX-OS (voce 149)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * The AcpiOs* functions ACPICA asks of its host (acpiosxf.h), on the kernel's
 * "acpi" interface (ponte.h), and the two things the kernel asks of the
 * module:
 *
 *   acpi_mod_avvio   in the "acpi" task at boot: tables, namespace, _INI.
 *                    The machine is left in the mode the firmware chose -
 *                    no SCI, no GPE written (phase 1: the events, power
 *                    button and lid, come later; a GPE disabled at boot can
 *                    take a laptop's fan or battery from its firmware).
 *   acpi_mod_spegni  at power off, scheduler stopped, interrupts off, in the
 *                    kernel's address space: ACPI mode, _PTS(5) and _SST,
 *                    then the sleep registers with the _S5 values.
 *
 * ! S5 THAT DOES NOT HAPPEN MUST COME BACK: ACPICA, after SLP_EN, waits 10 s,
 * writes again and then loops on WAK_STS for ever. AcpiOsEnterSleep (called
 * right before that write) does the write itself, waits 3 s and answers
 * AE_CTRL_TERMINATE: the kernel then says what it saw and tries the old way.
 * The GPEs are switched off and their status cleared there too, as
 * kernel/arch/x86/acpi.c does (the .247 sat with its fans on otherwise):
 * without event init ACPICA knows no GPE block to do it.
 *
 * Waits: sleeping while the scheduler runs, on the clock at power off.
 * Locks: interrupts off and a test-and-set. Semaphores: a count under a
 * lock, waiters yield until it is there or the timeout (ms, 0xFFFF = for
 * ever) passes. AcpiOsExecute runs the function at once: without SCI the
 * only callers are Notify handlers, and none is installed.
 * ============================================================================= */
#include "acpi.h"
#include "accommon.h"
#include "achware.h"
#include "ponte.h"

#define _COMPONENT          ACPI_OS_SERVICES
        ACPI_MODULE_NAME    ("osexos")

/* --- interrupts -------------------------------------------------------------- */
static unsigned long flags_salva_cli(void)
{
    unsigned long f;

    __asm__ volatile ("pushf; pop %0; cli" : "=r" (f) :: "memory");
    return f;
}

static void flags_rimetti(unsigned long f)
{
    if (f & 0x200u) __asm__ volatile ("sti" ::: "memory");
}

/* --- the log ----------------------------------------------------------------- */
static char     g_riga[200];
static unsigned g_lung;

static void riga_fuori(void)
{
    if (g_lung == 0) return;
    g_riga[g_lung] = '\0';
    /* ACPICA's messages carry their own "ACPI: ", and so does the kernel's */
    {
        const char *r = strncmp(g_riga, "ACPI: ", 6) == 0 ? g_riga + 6 : g_riga;

        /* ACPICA's errors and warnings as the kernel's WARN: dmesg shows them */
        ponte_log(strstr(r, "Error") || strstr(r, "Warning") || strstr(r, "Exception") ? 1 : 0, r);
    }
    g_lung = 0;
}

void AcpiOsVprintf(const char *Format, va_list Args)
{
    char     t[256];
    unsigned i;

    vsnprintf(t, sizeof(t), Format, Args);
    for (i = 0; t[i]; i++) {
        if (t[i] == '\n') { riga_fuori(); continue; }
        if (g_lung >= sizeof(g_riga) - 1) riga_fuori();
        g_riga[g_lung++] = t[i];
    }
}

void ACPI_INTERNAL_VAR_XFACE AcpiOsPrintf(const char *Format, ...)
{
    va_list a;

    va_start(a, Format);
    AcpiOsVprintf(Format, a);
    va_end(a);
}

/* --- start, end, tables ---------------------------------------------------- */
ACPI_STATUS AcpiOsInitialize(void) { return AE_OK; }
ACPI_STATUS AcpiOsTerminate(void)  { return AE_OK; }

ACPI_PHYSICAL_ADDRESS AcpiOsGetRootPointer(void)
{
    return (ACPI_PHYSICAL_ADDRESS)g_k->rsdp();
}

ACPI_STATUS AcpiOsPredefinedOverride(const ACPI_PREDEFINED_NAMES *InitVal, ACPI_STRING *NewVal)
{
    (void)InitVal;
    *NewVal = NULL;
    return AE_OK;
}

ACPI_STATUS AcpiOsTableOverride(ACPI_TABLE_HEADER *ExistingTable, ACPI_TABLE_HEADER **NewTable)
{
    (void)ExistingTable;
    *NewTable = NULL;
    return AE_OK;
}

ACPI_STATUS AcpiOsPhysicalTableOverride(ACPI_TABLE_HEADER *ExistingTable,
                                        ACPI_PHYSICAL_ADDRESS *NewAddress, UINT32 *NewTableLength)
{
    (void)ExistingTable;
    *NewAddress = 0;
    *NewTableLength = 0;
    return AE_OK;
}

/* --- memory ------------------------------------------------------------------ */
void *AcpiOsAllocate(ACPI_SIZE Size) { return ponte_alloca((unsigned long)Size); }
void  AcpiOsFree(void *Memory)       { if (Memory) ponte_libera(Memory); }

void *AcpiOsMapMemory(ACPI_PHYSICAL_ADDRESS Where, ACPI_SIZE Length)
{
    return g_k->mappa((uint64_t)Where, (uint32_t)Length);
}

void AcpiOsUnmapMemory(void *LogicalAddress, ACPI_SIZE Size)
{
    g_k->smappa(LogicalAddress, (uint32_t)Size);
}

ACPI_STATUS AcpiOsReadMemory(ACPI_PHYSICAL_ADDRESS Address, UINT64 *Value, UINT32 Width)
{
    void *v = g_k->mappa((uint64_t)Address, Width / 8u);

    if (v == NULL) return AE_NO_MEMORY;
    switch (Width) {
    case 8:  *Value = *(volatile UINT8 *)v;  break;
    case 16: *Value = *(volatile UINT16 *)v; break;
    case 32: *Value = *(volatile UINT32 *)v; break;
    case 64: *Value = *(volatile UINT64 *)v; break;
    default: g_k->smappa(v, Width / 8u); return AE_BAD_PARAMETER;
    }
    g_k->smappa(v, Width / 8u);
    return AE_OK;
}

ACPI_STATUS AcpiOsWriteMemory(ACPI_PHYSICAL_ADDRESS Address, UINT64 Value, UINT32 Width)
{
    void *v = g_k->mappa((uint64_t)Address, Width / 8u);

    if (v == NULL) return AE_NO_MEMORY;
    switch (Width) {
    case 8:  *(volatile UINT8 *)v  = (UINT8)Value;  break;
    case 16: *(volatile UINT16 *)v = (UINT16)Value; break;
    case 32: *(volatile UINT32 *)v = (UINT32)Value; break;
    case 64: *(volatile UINT64 *)v = Value;         break;
    default: g_k->smappa(v, Width / 8u); return AE_BAD_PARAMETER;
    }
    g_k->smappa(v, Width / 8u);
    return AE_OK;
}

/* --- ports and PCI configuration ------------------------------------------- */
static UINT32 porta_in(UINT16 p, UINT32 w)
{
    UINT32 v = 0;

    if (w == 8)       { UINT8 b;  __asm__ volatile ("inb %1, %0" : "=a" (b) : "Nd" (p)); v = b; }
    else if (w == 16) { UINT16 b; __asm__ volatile ("inw %1, %0" : "=a" (b) : "Nd" (p)); v = b; }
    else              { __asm__ volatile ("inl %1, %0" : "=a" (v) : "Nd" (p)); }
    return v;
}

static void porta_out(UINT16 p, UINT32 v, UINT32 w)
{
    if (w == 8)       __asm__ volatile ("outb %0, %1" :: "a" ((UINT8)v), "Nd" (p));
    else if (w == 16) __asm__ volatile ("outw %0, %1" :: "a" ((UINT16)v), "Nd" (p));
    else              __asm__ volatile ("outl %0, %1" :: "a" (v), "Nd" (p));
}

ACPI_STATUS AcpiOsReadPort(ACPI_IO_ADDRESS Address, UINT32 *Value, UINT32 Width)
{
    if (Width != 8 && Width != 16 && Width != 32) return AE_BAD_PARAMETER;
    *Value = porta_in((UINT16)Address, Width);
    return AE_OK;
}

ACPI_STATUS AcpiOsWritePort(ACPI_IO_ADDRESS Address, UINT32 Value, UINT32 Width)
{
    if (Width != 8 && Width != 16 && Width != 32) return AE_BAD_PARAMETER;
    porta_out((UINT16)Address, Value, Width);
    return AE_OK;
}

/* mechanism 1 (0xCF8/0xCFC), the first 256 bytes; the segment must be 0 */
static ACPI_STATUS pci_indirizzo(ACPI_PCI_ID *Id, UINT32 Reg, UINT32 Width)
{
    if (Id->Segment != 0 || Reg + Width / 8u > 256u || Id->Device > 31 || Id->Function > 7)
        return AE_SUPPORT;
    if (Width != 8 && Width != 16 && Width != 32 && Width != 64) return AE_BAD_PARAMETER;
    porta_out(0xCF8, 0x80000000u | ((UINT32)Id->Bus << 16) | ((UINT32)Id->Device << 11) |
                     ((UINT32)Id->Function << 8) | (Reg & 0xFCu), 32);
    return AE_OK;
}

ACPI_STATUS AcpiOsReadPciConfiguration(ACPI_PCI_ID *PciId, UINT32 Reg, UINT64 *Value, UINT32 Width)
{
    unsigned long f = flags_salva_cli();
    ACPI_STATUS   s;

    *Value = 0;
    if (Width == 64) {
        UINT64 alto;

        s = pci_indirizzo(PciId, Reg, 64);
        if (s == AE_OK) { *Value = porta_in(0xCFC, 32); }
        if (s == AE_OK && (s = pci_indirizzo(PciId, Reg + 4, 32)) == AE_OK) {
            alto = porta_in(0xCFC, 32);
            *Value |= alto << 32;
        }
    } else {
        s = pci_indirizzo(PciId, Reg, Width);
        if (s == AE_OK) *Value = porta_in((UINT16)(0xCFC + (Reg & 3u)), Width);
    }
    flags_rimetti(f);
    return s;
}

ACPI_STATUS AcpiOsWritePciConfiguration(ACPI_PCI_ID *PciId, UINT32 Reg, UINT64 Value, UINT32 Width)
{
    unsigned long f = flags_salva_cli();
    ACPI_STATUS   s;

    if (Width == 64) {
        s = pci_indirizzo(PciId, Reg, 64);
        if (s == AE_OK) porta_out(0xCFC, (UINT32)Value, 32);
        if (s == AE_OK && (s = pci_indirizzo(PciId, Reg + 4, 32)) == AE_OK)
            porta_out(0xCFC, (UINT32)(Value >> 32), 32);
    } else {
        s = pci_indirizzo(PciId, Reg, Width);
        if (s == AE_OK) porta_out((UINT16)(0xCFC + (Reg & 3u)), (UINT32)Value, Width);
    }
    flags_rimetti(f);
    return s;
}

/* --- time -------------------------------------------------------------------- */
void   AcpiOsSleep(UINT64 Milliseconds) { g_k->dormi_ms((uint32_t)Milliseconds); }
void   AcpiOsStall(UINT32 Microseconds) { g_k->attendi_us(Microseconds); }
UINT64 AcpiOsGetTimer(void)             { return g_k->tempo_100ns(); }

/* --- threads ----------------------------------------------------------------- */
ACPI_THREAD_ID AcpiOsGetThreadId(void) { return (ACPI_THREAD_ID)g_k->filo() + 1u; }

ACPI_STATUS AcpiOsExecute(ACPI_EXECUTE_TYPE Type, ACPI_OSD_EXEC_CALLBACK Function, void *Context)
{
    (void)Type;
    if (Function == NULL) return AE_BAD_PARAMETER;
    Function(Context);
    return AE_OK;
}

void AcpiOsWaitEventsComplete(void) { }

/* --- locks ------------------------------------------------------------------- */
typedef struct { volatile int preso; } Lucchetto;

static void lucchetto_prendi(Lucchetto *l)
{
    while (__sync_lock_test_and_set(&l->preso, 1))
        while (l->preso) __asm__ volatile ("pause");
}

static void lucchetto_lascia(Lucchetto *l) { __sync_lock_release(&l->preso); }

ACPI_STATUS AcpiOsCreateLock(ACPI_SPINLOCK *OutHandle)
{
    Lucchetto *l = (Lucchetto *)ponte_alloca(sizeof(Lucchetto));

    if (l == NULL) return AE_NO_MEMORY;
    l->preso = 0;
    *OutHandle = l;
    return AE_OK;
}

void AcpiOsDeleteLock(ACPI_SPINLOCK Handle) { if (Handle) ponte_libera(Handle); }

ACPI_CPU_FLAGS AcpiOsAcquireLock(ACPI_SPINLOCK Handle)
{
    unsigned long f = flags_salva_cli();

    lucchetto_prendi((Lucchetto *)Handle);
    return (ACPI_CPU_FLAGS)f;
}

void AcpiOsReleaseLock(ACPI_SPINLOCK Handle, ACPI_CPU_FLAGS Flags)
{
    lucchetto_lascia((Lucchetto *)Handle);
    flags_rimetti((unsigned long)Flags);
}

/* --- semaphores -------------------------------------------------------------- */
typedef struct { Lucchetto l; UINT32 unita, max; } Semaforo;

ACPI_STATUS AcpiOsCreateSemaphore(UINT32 MaxUnits, UINT32 InitialUnits, ACPI_SEMAPHORE *OutHandle)
{
    Semaforo *s;

    if (OutHandle == NULL || InitialUnits > MaxUnits) return AE_BAD_PARAMETER;
    s = (Semaforo *)ponte_alloca(sizeof(Semaforo));
    if (s == NULL) return AE_NO_MEMORY;
    s->l.preso = 0;
    s->unita = InitialUnits;
    s->max = MaxUnits;
    *OutHandle = s;
    return AE_OK;
}

ACPI_STATUS AcpiOsDeleteSemaphore(ACPI_SEMAPHORE Handle)
{
    if (Handle == NULL) return AE_BAD_PARAMETER;
    ponte_libera(Handle);
    return AE_OK;
}

static int semaforo_prova(Semaforo *s, UINT32 n)
{
    unsigned long f = flags_salva_cli();
    int           ok = 0;

    lucchetto_prendi(&s->l);
    if (s->unita >= n) { s->unita -= n; ok = 1; }
    lucchetto_lascia(&s->l);
    flags_rimetti(f);
    return ok;
}

ACPI_STATUS AcpiOsWaitSemaphore(ACPI_SEMAPHORE Handle, UINT32 Units, UINT16 Timeout)
{
    Semaforo *s = (Semaforo *)Handle;
    UINT64    via, fine = 0;

    if (s == NULL || Units == 0) return AE_BAD_PARAMETER;
    if (semaforo_prova(s, Units)) return AE_OK;
    if (Timeout == 0) return AE_TIME;
    via = g_k->tempo_100ns();
    if (Timeout != ACPI_WAIT_FOREVER) fine = via + (UINT64)Timeout * 10000u;
    for (;;) {
        g_k->cedi();
        if (semaforo_prova(s, Units)) return AE_OK;
        if (Timeout != ACPI_WAIT_FOREVER && g_k->tempo_100ns() >= fine) return AE_TIME;
    }
}

ACPI_STATUS AcpiOsSignalSemaphore(ACPI_SEMAPHORE Handle, UINT32 Units)
{
    Semaforo     *s = (Semaforo *)Handle;
    unsigned long f;
    ACPI_STATUS   r = AE_OK;

    if (s == NULL || Units == 0) return AE_BAD_PARAMETER;
    f = flags_salva_cli();
    lucchetto_prendi(&s->l);
    if (s->unita + Units > s->max) r = AE_LIMIT;
    else s->unita += Units;
    lucchetto_lascia(&s->l);
    flags_rimetti(f);
    return r;
}

/* --- the FACS global lock, as Linux takes it (the word at offset 16) --------- */
int AcpiOsAcquireGlobalLock(void *FacsPtr)
{
    volatile UINT32 *lock = (volatile UINT32 *)((UINT8 *)FacsPtr + 16);
    UINT32           vecchio, nuovo;

    do {
        vecchio = *lock;
        nuovo = ((vecchio & ~3u) + 2u) + ((vecchio >> 1) & 1u);
    } while (!__sync_bool_compare_and_swap(lock, vecchio, nuovo));
    return nuovo < 3u;
}

int AcpiOsReleaseGlobalLock(void *FacsPtr)
{
    volatile UINT32 *lock = (volatile UINT32 *)((UINT8 *)FacsPtr + 16);
    UINT32           vecchio, nuovo;

    do {
        vecchio = *lock;
        nuovo = vecchio & ~3u;
    } while (!__sync_bool_compare_and_swap(lock, vecchio, nuovo));
    return (int)(vecchio & 1u);
}

/* --- interrupts: phase 1 has no SCI ------------------------------------------ */
ACPI_STATUS AcpiOsInstallInterruptHandler(UINT32 InterruptNumber, ACPI_OSD_HANDLER ServiceRoutine,
                                          void *Context)
{
    (void)ServiceRoutine; (void)Context;
    AcpiOsPrintf("SCI %u non installata (fase 1: niente eventi)\n", InterruptNumber);
    return AE_NOT_IMPLEMENTED;
}

ACPI_STATUS AcpiOsRemoveInterruptHandler(UINT32 InterruptNumber, ACPI_OSD_HANDLER ServiceRoutine)
{
    (void)InterruptNumber; (void)ServiceRoutine;
    return AE_NOT_EXIST;
}

ACPI_STATUS AcpiOsSignal(UINT32 Function, void *Info)
{
    if (Function == ACPI_SIGNAL_FATAL) {
        ACPI_SIGNAL_FATAL_INFO *i = (ACPI_SIGNAL_FATAL_INFO *)Info;

        if (i) AcpiOsPrintf("Fatal dall'AML: tipo 0x%X codice 0x%X argomento 0x%X\n",
                            i->Type, i->Code, i->Argument);
    }
    return AE_OK;
}

/* --- S5 ------------------------------------------------------------------------ */
/* one byte of a GPE block (a Generic Address), in I/O or memory space */
static void gpe_scrivi(ACPI_GENERIC_ADDRESS *g, UINT32 off, UINT8 v)
{
    if (g->Address == 0) return;
    if (g->SpaceId == ACPI_ADR_SPACE_SYSTEM_IO)
        porta_out((UINT16)(g->Address + off), v, 8);
    else if (g->SpaceId == ACPI_ADR_SPACE_SYSTEM_MEMORY)
        (void)AcpiOsWriteMemory((ACPI_PHYSICAL_ADDRESS)(g->Address + off), v, 8);
}

/* enables to 0 first, then the status bits cleared by writing ones */
static void gpe_spegni(ACPI_GENERIC_ADDRESS *g, UINT8 lung)
{
    UINT32 meta = lung / 2u, i;

    for (i = 0; i < meta; i++) gpe_scrivi(g, meta + i, 0);
    for (i = 0; i < meta; i++) gpe_scrivi(g, i, 0xFF);
}

ACPI_STATUS AcpiOsEnterSleep(UINT8 SleepState, UINT32 RegaValue, UINT32 RegbValue)
{
    UINT32 ms;

    if (SleepState != ACPI_STATE_S5) return AE_OK;
    gpe_spegni(&AcpiGbl_FADT.XGpe0Block, AcpiGbl_FADT.Gpe0BlockLength);
    gpe_spegni(&AcpiGbl_FADT.XGpe1Block, AcpiGbl_FADT.Gpe1BlockLength);
    (void)AcpiHwClearAcpiStatus();
    (void)AcpiHwWritePm1Control(RegaValue, RegbValue);
    for (ms = 0; ms < 3000; ms++) g_k->attendi_us(1000);
    {
        UINT32 c = 0, st = 0;

        (void)AcpiHwRegisterRead(ACPI_REGISTER_PM1_CONTROL, &c);
        (void)AcpiHwRegisterRead(ACPI_REGISTER_PM1_STATUS, &st);
        AcpiOsPrintf("S5 scritto (PM1a 0x%X, PM1b 0x%X) ma la macchina e' accesa: "
                     "PM1_CNT ora 0x%X, PM1_STS 0x%X\n", RegaValue, RegbValue, c, st);
    }
    riga_fuori();
    return AE_CTRL_TERMINATE;
}

/* --- what the kernel calls ------------------------------------------------------ */
static int passo(const char *cosa, ACPI_STATUS s)
{
    if (ACPI_SUCCESS(s)) return 0;
    AcpiOsPrintf("%s: %s\n", cosa, AcpiFormatException(s));
    riga_fuori();
    return -1;
}

int acpi_mod_avvio(void)
{
    ACPI_HANDLE h;
    UINT8       a = 0, b = 0;

    if (passo("AcpiInitializeSubsystem", AcpiInitializeSubsystem()) ||
        passo("AcpiInitializeTables", AcpiInitializeTables(NULL, 16, FALSE)) ||
        passo("AcpiLoadTables", AcpiLoadTables()) ||
        passo("AcpiEnableSubsystem", AcpiEnableSubsystem(ACPI_NO_ACPI_ENABLE |
                                                          ACPI_NO_EVENT_INIT |
                                                          ACPI_NO_HANDLER_INIT)) ||
        passo("AcpiInitializeObjects", AcpiInitializeObjects(ACPI_FULL_INITIALIZATION))) {
        riga_fuori();
        return -1;
    }
    if (ACPI_FAILURE(AcpiGetSleepTypeData(ACPI_STATE_S5, &a, &b))) {
        AcpiOsPrintf("_S5 non c'e' nel namespace\n");
        riga_fuori();
        return -2;
    }
    AcpiOsPrintf("namespace pronto: _S5 SLP_TYP a=%u b=%u, _PTS %s, modo %s\n", a, b,
                 ACPI_SUCCESS(AcpiGetHandle(NULL, "\\_PTS", &h)) ? "presente" : "assente",
                 AcpiHwGetMode() == ACPI_SYS_MODE_ACPI ? "ACPI" : "legacy");
    riga_fuori();
    return 0;
}

int acpi_mod_spegni(void)
{
    ACPI_STATUS s;

    if (AcpiHwGetMode() != ACPI_SYS_MODE_ACPI) (void)passo("AcpiEnable", AcpiEnable());
    s = AcpiEnterSleepStatePrep(ACPI_STATE_S5);
    (void)passo("AcpiEnterSleepStatePrep(5)", s);
    __asm__ volatile ("cli" ::: "memory");
    (void)passo("AcpiEnterSleepState(5)", AcpiEnterSleepState(ACPI_STATE_S5));
    riga_fuori();
    return -1;
}
