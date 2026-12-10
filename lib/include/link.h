/* =============================================================================
 * lib/include/link.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <link.h> — the ELF objects loaded in the process, with dl_iterate_phdr:
 * the program first (empty name, as glibc), then every library libc_dl.c
 * loaded (D29, 9 December 2026: until then it never called the function,
 * from when EX-OS's programs were all static). The floppy's libc.so loads
 * no library and still calls nothing.
 * ============================================================================= */

#ifndef EXOS_LINK_H
#define EXOS_LINK_H

#include "libc.h"
#include "elf.h"

#ifdef __cplusplus
extern "C" {
#endif


#if defined(__x86_64__)
#define ElfW(tipo) Elf64_##tipo
#define __ELF_NATIVE_CLASS 64
#else
#define ElfW(tipo) Elf32_##tipo
#define __ELF_NATIVE_CLASS 32
#endif

struct dl_phdr_info {
    ElfW(Addr)          dlpi_addr;
    const char         *dlpi_name;
    const ElfW(Phdr)   *dlpi_phdr;
    ElfW(Half)          dlpi_phnum;
    unsigned long long  dlpi_adds;      /* libraries loaded so far */
    unsigned long long  dlpi_subs;      /* and unloaded */
    size_t              dlpi_tls_modid;
    void               *dlpi_tls_data;
};

/* ! lib/libc_dl.c has a copy (DlLink): keep identical. dlinfo
 * RTLD_DI_LINKMAP; the program first (empty name), then the global scope */
struct link_map {
    ElfW(Addr)       l_addr;        /* load bias */
    char            *l_name;        /* the file */
    ElfW(Dyn)       *l_ld;          /* its dynamic section */
    struct link_map *l_next, *l_prev;
};

/* the flags of a Dl_serpath (dlinfo RTLD_DI_SERINFO) */
#define LA_SER_ORIG     0x01
#define LA_SER_LIBPATH  0x02        /* LD_LIBRARY_PATH */
#define LA_SER_RUNPATH  0x04        /* DT_RUNPATH, DT_RPATH */
#define LA_SER_CONFIG   0x08
#define LA_SER_DEFAULT  0x40        /* the system's folders */
#define LA_SER_SECURE   0x80

int dl_iterate_phdr(int (*funzione)(struct dl_phdr_info *info, size_t dim, void *dato),
                    void *dato);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_LINK_H */
