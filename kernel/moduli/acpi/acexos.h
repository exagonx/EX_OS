/* =============================================================================
 * kernel/moduli/acpi/acexos.h - ACPICA's platform header for EX-OS
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * ACPICA (acpica/, the 20260930 release, the user's choice for voce 149) runs
 * inside the kernel as the module /dev/acpi.mod. acenv.h picks this file
 * with -D_EXOS (the line added on the clone's branch exos-20260930): the
 * module is built by the host's gcc, which says __linux__, and aclinux.h is
 * the wrong world.
 *
 * ! NO C LIBRARY: a module names no symbol (kernel/include/modulo.h), so
 * ACPICA's own string and ctype functions are used (utclib.c, no
 * ACPI_USE_SYSTEM_CLIBRARY), and va_list is the compiler's.
 * ! NO 64-BIT DIVISION AT 32 BIT: acgcc.h asks for the native one, which at
 * 32 bit is a call to libgcc's __udivdi3 - and modules have no libgcc. Taken
 * back here (this file comes after acgcc.h): ACPICA divides by its own
 * routine (utmath.c).
 * ============================================================================= */
#ifndef ACEXOS_H
#define ACEXOS_H

#if defined(__x86_64__)
#define ACPI_MACHINE_WIDTH          64
#else
#define ACPI_MACHINE_WIDTH          32
#define ACPI_32BIT_PHYSICAL_ADDRESS
#undef  ACPI_USE_NATIVE_MATH64
#undef  ACPI_USE_NATIVE_DIVIDE
/* utmath.c's 32-bit pieces, in gcc's asm (acmsvc.h has them for MSVC only) */
#define ACPI_DIV_64_BY_32(n_hi, n_lo, d32, q32, r32) \
    __asm__ ("divl %4" : "=a" (q32), "=d" (r32) : "a" (n_lo), "d" (n_hi), "rm" (d32))
#define ACPI_MUL_64_BY_32(n_hi, n_lo, m32, p32, c32) \
    __asm__ ("mull %3" : "=a" (p32), "=d" (c32) : "a" (n_lo), "rm" (m32))
#define ACPI_SHIFT_LEFT_64_BY_32(n_hi, n_lo, s32) \
    __asm__ ("shldl %%cl, %0, %1\n\tshll %%cl, %0" \
             : "+r" (n_lo), "+r" (n_hi) : "c" ((unsigned char)((s32) & 31)))
#define ACPI_SHIFT_RIGHT_64_BY_32(n_hi, n_lo, s32) \
    __asm__ ("shrdl %%cl, %1, %0\n\tshrl %%cl, %1" \
             : "+r" (n_lo), "+r" (n_hi) : "c" ((unsigned char)((s32) & 31)))
#define ACPI_SHIFT_RIGHT_64(n_hi, n_lo) \
    __asm__ ("shrl $1, %1\n\trcrl $1, %0" : "+r" (n_lo), "+r" (n_hi))
#endif

#define COMPILER_DEPENDENT_INT64    long long
#define COMPILER_DEPENDENT_UINT64   unsigned long long

#define ACPI_USE_BUILTIN_STDARG
#define ACPI_USE_DO_WHILE_0
#define ACPI_USE_LOCAL_CACHE
#define ACPI_CACHE_T                ACPI_MEMORY_LIST

/* the kernel's lock and semaphore objects, opaque to ACPICA */
#define ACPI_SPINLOCK               void *
#define ACPI_SEMAPHORE              void *
#define ACPI_CPU_FLAGS              unsigned long

#define ACPI_FLUSH_CPU_CACHE()      __asm__ volatile ("wbinvd" ::: "memory")

/* the global lock of the FACS, as Linux does it (cmpxchg on the word) */
int AcpiOsAcquireGlobalLock(void *FacsPtr);
int AcpiOsReleaseGlobalLock(void *FacsPtr);
#define ACPI_ACQUIRE_GLOBAL_LOCK(FacsPtr, Acq)  ((Acq) = AcpiOsAcquireGlobalLock(FacsPtr))
#define ACPI_RELEASE_GLOBAL_LOCK(FacsPtr, Pnd)  ((Pnd) = AcpiOsReleaseGlobalLock(FacsPtr))

#endif /* ACEXOS_H */
