/* =============================================================================
 * bootloader/uefi/uefi.h - the little of UEFI that bootx64.c uses
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Voce 192. Written from the UEFI Specification 2.10 (chapters 4, 7, 9, 12,
 * 13). Tables are declared up to the last member used; a member not used is
 * a void * that keeps the place.
 * ============================================================================= */
#ifndef UEFI_H
#define UEFI_H

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef u64                EFI_STATUS;
typedef void              *EFI_HANDLE;
#define EFIAPI             __attribute__((ms_abi))
#define EFI_ERRORE(s)      ((s) >> 63)
#define EFI_BUFFER_TOO_SMALL 0x8000000000000005ull

typedef struct { u32 a; u16 b, c; u8 d[8]; } EFI_GUID;
typedef struct { u64 firma; u32 rev, lung, crc, ris; } EFI_TESTA;

typedef struct SimpleTextOut {
    void *reset;
    EFI_STATUS (EFIAPI *scrivi)(struct SimpleTextOut *, const u16 *);
} SimpleTextOut;

enum { AllocaOvunque, AllocaSotto, AllocaQui };
enum { MemRiservata, MemCaricatoreCodice, MemCaricatoreDati, MemAvvioCodice, MemAvvioDati,
       MemRuntimeCodice, MemRuntimeDati, MemLibera, MemRotta, MemAcpiReclaim, MemAcpiNvs,
       MemMmio, MemMmioPorte, MemPal, MemPersistente };

typedef struct { u32 tipo, ris; u64 fisico, virtuale, pagine, attributi; } EFI_MEMORIA;

typedef struct {
    EFI_TESTA testa;
    void *raise_tpl, *restore_tpl;
    EFI_STATUS (EFIAPI *alloca_pagine)(u32 come, u32 tipo, u64 pagine, u64 *dove);
    EFI_STATUS (EFIAPI *libera_pagine)(u64 dove, u64 pagine);
    EFI_STATUS (EFIAPI *mappa_memoria)(u64 *byte, EFI_MEMORIA *m, u64 *chiave, u64 *passo, u32 *versione);
    void *allocate_pool, *free_pool, *create_event, *set_timer, *wait_event, *signal_event, *close_event, *check_event;
    void *install_protocol, *reinstall_protocol, *uninstall_protocol;
    EFI_STATUS (EFIAPI *protocollo)(EFI_HANDLE, const EFI_GUID *, void **);
    void *riservato, *register_notify, *locate_handle, *locate_path, *install_table;
    void *load_image, *start_image, *exit, *unload_image;
    EFI_STATUS (EFIAPI *esci)(EFI_HANDLE, u64 chiave);
    void *monotonic;
    EFI_STATUS (EFIAPI *aspetta)(u64 microsecondi);
    EFI_STATUS (EFIAPI *cane)(u64 secondi, u64 codice, u64 byte, u16 *dati);
    void *connect, *disconnect, *open_protocol, *close_protocol, *open_info, *protocols_per_handle, *locate_handle_buffer;
    EFI_STATUS (EFIAPI *trova_protocollo)(const EFI_GUID *, void *, void **);
} EFI_AVVIO;

typedef struct { EFI_GUID guid; void *tabella; } EFI_CONFIG;

typedef struct {
    EFI_TESTA testa;
    u16 *fornitore; u32 revisione;
    EFI_HANDLE con_in_h; void *con_in;
    EFI_HANDLE con_out_h; SimpleTextOut *con_out;
    EFI_HANDLE err_h; SimpleTextOut *err;
    void *runtime;
    EFI_AVVIO *avvio;
    u64 n_config; EFI_CONFIG *config;
} EFI_SISTEMA;

typedef struct { u32 rev; EFI_HANDLE padre; EFI_SISTEMA *sistema; EFI_HANDLE dispositivo; } EFI_IMMAGINE;

typedef struct EFI_FILE {
    u64 rev;
    EFI_STATUS (EFIAPI *apri)(struct EFI_FILE *, struct EFI_FILE **, const u16 *, u64 modo, u64 attr);
    EFI_STATUS (EFIAPI *chiudi)(struct EFI_FILE *);
    void *cancella;
    EFI_STATUS (EFIAPI *leggi)(struct EFI_FILE *, u64 *byte, void *);
    void *scrivi;
    EFI_STATUS (EFIAPI *dove)(struct EFI_FILE *, u64 *);
    EFI_STATUS (EFIAPI *vai)(struct EFI_FILE *, u64);
} EFI_FILE;
typedef struct EFI_FS { u64 rev; EFI_STATUS (EFIAPI *radice)(struct EFI_FS *, EFI_FILE **); } EFI_FS;

typedef struct { u32 versione, largo, alto, formato, maschere[4], per_riga; } GOP_INFO;
typedef struct { u32 modi, modo; GOP_INFO *info; u64 info_byte, fb, fb_byte; } GOP_MODO;
typedef struct EFI_GOP {
    EFI_STATUS (EFIAPI *chiedi)(struct EFI_GOP *, u32, u64 *, GOP_INFO **);
    EFI_STATUS (EFIAPI *metti)(struct EFI_GOP *, u32);
    void *blt;
    GOP_MODO *modo;
} EFI_GOP;

#endif
