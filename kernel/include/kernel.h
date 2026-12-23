/* =============================================================================
 * kernel/include/kernel.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef KERNEL_H
#define KERNEL_H

/* =============================================================================
 * Tipi base (freestanding — no stdint.h)
 * ============================================================================= */
typedef unsigned char       uint8_t;
typedef unsigned short      uint16_t;
typedef unsigned int        uint32_t;
typedef unsigned long long  uint64_t;
typedef signed char         int8_t;
typedef signed short        int16_t;
typedef signed int          int32_t;
typedef signed long long    int64_t;
/* ! I TIPI CHE SEGUONO LA MACCHINA (@EXOS-64, 10 ottobre 2026). Una misura,
 * un indirizzo scritto come numero, la distanza fra due puntatori: a 32 bit
 * sono di 32 bit, a 64 di 64. Erano scritti come uint32_t e basta - giusto
 * finche' la macchina era una sola. A 32 bit restano identici a prima.
 *
 * REGOLA per il codice comune: un indirizzo che passa per un numero e' un
 * uintptr_t, MAI un uint32_t. uint32_t resta per cio' che e' di 32 bit per
 * sua natura: un campo su disco, un registro, un numero di settore. */
#if defined(__x86_64__)
typedef uint64_t            size_t;
typedef int64_t             ssize_t;
typedef uint64_t            uintptr_t;
typedef int64_t             ptrdiff_t;
#else
typedef uint32_t            size_t;
typedef int32_t             ssize_t;
typedef uint32_t            uintptr_t;
typedef int32_t             ptrdiff_t;
#endif

/* ! UN INDIRIZZO FISICO E UNO VIRTUALE NON SONO LA STESSA COSA, e da oggi
 * hanno due nomi (@EXOS-64). vaddr_t e' un indirizzo come lo vede un
 * programma o il kernel: grande quanto un puntatore. paddr_t e' un indirizzo
 * di RAM: a 64 bit e' di 64 bit - e' li' che stanno i gigabyte oltre il
 * quarto. A 32 bit sono tutti e due uint32_t, come sono sempre stati.
 *
 * ! QUEL CHE RESTA DA FARE, DETTO SUBITO: molte variabili che tengono un
 * indirizzo sono ancora uint32_t. A 32 bit e' giusto; a 64 funziona finche'
 * tutto sta sotto i 4 GB, ed e' cosi' che la versione a 64 bit nascera'. Il
 * passo dopo - la memoria oltre i 4 GB - vuole che si cerchino una per una. */
typedef uintptr_t           vaddr_t;
#if defined(__x86_64__)
typedef uint64_t            paddr_t;
#else
typedef uint32_t            paddr_t;
#endif

/* ! DOVE UN INDIRIZZO FISICO VIENE USATO COME PUNTATORE, LO SI DICE. Il kernel
 * lo fa spesso - «scrivo in questa pagina di RAM» - e funziona perche' la
 * memoria bassa e' mappata su se stessa. Scritto come (uint8_t *)fis era
 * invisibile; DA_FISICO(fis) si cerca con grep, e il giorno che la RAM oltre
 * i 4 GB non sara' mappata su se stessa sono esattamente questi i punti da
 * rivedere. IN_NUMERO fa il viaggio contrario: un puntatore come numero. */
#define IN_NUMERO(p)        ((uintptr_t)(p))

/* THE DIRECT MAP (kernel 0.316, 64 bit). The fourth PML4 entry (slot 3,
 * 0x18000000000) maps ALL of RAM, below and above 4 GB, kernel only, and
 * every process space shares its tables by pointer: from any CR3 the kernel
 * reaches any physical page. Before it, a process space showed the kernel only
 * the first 64 MB, so page tables, kmalloc's heap and everything the kernel
 * wrote through a physical address had to live there (about 1200 processes
 * in QEMU with 1 GB, whatever the RAM). g_mappa_diretta is 0 until
 * paging_init builds it (the boot tables map low memory on itself), then
 * MAPPA_DIRETTA_BASE.
 *   DA_FISICO(p)     a physical address as a kernel pointer: below
 *                    USER_SPACE_BASE the identity, as always (pointers into
 *                    the first 64 MB keep their value: DMA, the trampoline,
 *                    the boot structures); above it, through the direct map.
 *   VERSO_FISICO(v)  the way back: a kernel pointer that DA_FISICO made, or
 *                    any pointer into the first 64 MB, as a physical address.
 *                    Where a pointer becomes an address for the hardware
 *                    (CR3, DMA, pmm_free_page) it is VERSO_FISICO, never
 *                    IN_NUMERO.
 * At 32 bit both are the identity. */
#if defined(__x86_64__)
#define MAPPA_DIRETTA_BASE  0x18000000000ull
#define MAPPA_DIRETTA_BYTE  0x8000000000ull     /* 512 GB: one PML4 entry */
extern uint64_t g_mappa_diretta;
static inline void *da_fisico_(uint64_t p)
{
    return (void *)(uintptr_t)(p >= 0x04000000ull ? p + g_mappa_diretta : p);
}
static inline uint64_t verso_fisico_(uint64_t v)
{
    if (g_mappa_diretta && v >= g_mappa_diretta && v < g_mappa_diretta + MAPPA_DIRETTA_BYTE)
        return v - g_mappa_diretta;
    return v;
}
#define DA_FISICO(p)        da_fisico_((uint64_t)(uintptr_t)(p))
#define VERSO_FISICO(v)     verso_fisico_((uint64_t)(uintptr_t)(v))
#else
#define DA_FISICO(p)        ((void *)(uintptr_t)(p))
#define VERSO_FISICO(v)     ((uintptr_t)(v))
#endif

#define NULL                ((void*)0)
#define TRUE                1
#define FALSE               0

/* =============================================================================
 * Macro utili
 * ============================================================================= */
#define ALIGN_UP(val, align)    (((val) + ((align)-1)) & ~((align)-1))
#define ALIGN_DOWN(val, align)  ((val) & ~((align)-1))
#define ARRAY_SIZE(arr)         (sizeof(arr) / sizeof((arr)[0]))
#define OFFSETOF(type, member)  ((size_t)&((type*)0)->member)
#define MIN(a,b)    ((a) < (b) ? (a) : (b))
#define MAX(a,b)    ((a) > (b) ? (a) : (b))

/* Attributi GCC */
#define PACKED          __attribute__((packed))
#define NORETURN        __attribute__((noreturn))
#define UNUSED          __attribute__((unused))
#define ALWAYS_INLINE   __attribute__((always_inline))
#define NOINLINE        __attribute__((noinline))
#define ALIGNED(n)      __attribute__((aligned(n)))
#define SECTION(s)      __attribute__((section(s)))
#define BARRIER()       __asm__ volatile("" ::: "memory")

/* =============================================================================
 * Struttura BootInfo — passata da Stage 2 al kernel
 * DEVE essere identica a quella in stage2.h
 * ============================================================================= */
typedef struct PACKED {
    uint32_t    magic;          /* 0x4D594F53 = "EXOS" */
    uint8_t     boot_drive;     /* Numero drive di boot */
    uint32_t    mem_lower;      /* KB di RAM sotto 1MB */
    uint32_t    mem_upper;      /* KB di RAM sopra 1MB */
    uint32_t    e820_count;     /* Numero entry E820 */
    uint32_t    e820_addr;      /* Indirizzo fisico tabella E820 */
    uint32_t    kernel_size;    /* Dimensione kernel in byte */

    /* =====================================================================
     * Framebuffer VESA — riempito da Stage 2, che e' l'unico a poterlo fare
     *
     * ! fb_addr == 0 VUOL DIRE MODO TESTO, ed e' il caso normale. La
     * modalita' grafica si imposta con INT 10h, cioe' con il BIOS, cioe' in
     * modo reale: quando questo kernel comincia a girare quella porta e'
     * gia' chiusa. Se qui c'e' zero non e' andato storto niente — vuol dire
     * che nessuno ha chiesto la grafica, o che la scheda non offriva la
     * risoluzione richiesta e Stage 2 ha ripiegato sul testo.
     *
     * Vedi il blocco "MODALITA' GRAFICA VESA" in bootloader/stage2/loader.asm
     * e il comando /dev/svga.drv, che sceglie la risoluzione.
     * ===================================================================== */
    uint32_t    fb_addr;        /* indirizzo fisico del framebuffer, 0 = testo */
    uint32_t    fb_pitch;       /* byte per riga di scansione */
    uint16_t    fb_width;       /* pixel in orizzontale */
    uint16_t    fb_height;      /* pixel in verticale */
    uint8_t     fb_bpp;         /* bit per pixel: 16, 24 o 32 */

    /* =====================================================================
     * IL VOLUME IN RAM — riempito da Stage 2, e quasi sempre zero
     *
     * ! rd_addr == 0 VUOL DIRE «niente», ed e' il caso normale. Quando c'e',
     * dentro quella memoria sta una copia intera del supporto da cui si e'
     * partiti, letta col BIOS finche' era disponibile, e il kernel ci monta
     * sopra la radice.
     *
     * ! SERVE A UNA MACCHINA IL CUI LETTORE STA SULL'USB. Il BIOS lo sa
     * usare, il kernel no: Stage 1 e Stage 2 si caricano benissimo da un CD
     * o da un floppy attaccati all'USB, e poi il kernel va a cercare quel
     * supporto sull'FDC o sul bus IDE, dove non c'e'. Il perche' per esteso
     * sta accanto a `ramdisco` in bootloader/stage2/loader.asm.
     *
     * ! E NON RESTA NIENTE ALLO SPEGNIMENTO. Una radice in RAM si scrive
     * come le altre e sparisce con la corrente: e' un patto, non un difetto,
     * e va detto a chi ci salva qualcosa.
     * ===================================================================== */
    uint32_t    rd_addr;        /* dove sta il volume, 0 = non c'e' */
    uint32_t    rd_byte;        /* quanto e' grande */

    /* The modes the card offers (Stage 2, 17 October 2026, @RISOLUZIONI):
     * modi_n entries of 8 bytes at modi_addr - width, height, bits per
     * pixel, 0, VBE number. Filled only when Stage 2 was asked for graphics
     * (it reads the list then); 0 entries otherwise. */
    uint32_t    modi_addr;
    uint32_t    modi_n;

    /* Which card and which screen (Stage 2, 22 October 2026): the address
     * of a VidInfoBoot, 0 if Stage 2 did not look. A Stage 2 older than this
     * does not write the field: the magic is what proves it. */
    uint32_t    vid_addr;

    /* The base system, rdboot.lz4 (Stage 2, @RDBOOT, 22 October 2026): the
     * block device "rdb0", mounted on /rdboot - NEVER the root. Valid only
     * when rb_firma == RB_FIRMA: a Stage 2 older than this leaves whatever
     * was there. Separate from rd_addr because both can be there: from a USB
     * floppy the whole medium is the root (rd0) AND the base comes with it.
     * Stage 2 puts the file as it is; rd_decomprimi (kernel/boot/rdlz4.c)
     * expands it and rewrites rb_addr/rb_byte for the expanded volume. */
    uint32_t    rb_firma;
    uint32_t    rb_addr;
    uint32_t    rb_byte;

    /* The boot logo (Stage 2, voce 150, 3 December 2026): valid only when
     * lg_firma == LG_FIRMA (an older Stage 2 leaves whatever was there).
     * lg_stato bit 0: the logo is on (LOGOMODE byte of the loader); bit 1:
     * the graphics was set only for it (no svga chosen); bit 2: no VESA mode,
     * wanted or found: 640x480 in 16 colours by registers (voce 184). */
    uint32_t    lg_firma;
    uint32_t    lg_stato;

    /* From UEFI (bootloader/uefi/bootx64.c, voce 192, 22 December 2026):
     * valid only when ue_firma == UE_FIRMA. Then there was no BIOS: nothing
     * of it in low memory, no VGA text mode, no floppy controller to probe.
     * ue_rsdp is the ACPI RSDP the firmware names, ue_fb_alto the high half
     * of the framebuffer's address. */
    uint32_t    ue_firma;
    uint32_t    ue_fb_alto;
    uint64_t    ue_rsdp;
} BootInfo;

#define UE_FIRMA 0x49464555   /* "UEFI" */

/* 1 = started by a UEFI firmware (kernel_main sets it once) */
extern int g_uefi;

#define RB_FIRMA 0x54424452   /* "RDBT" */
#define LG_FIRMA 0x4F474F4C   /* "LOGO" */

#define VIDINFO_MAGIC  0x49444956   /* "VIDI" */

/* What Stage 2 read with the BIOS: the strings of the video BIOS (VBE
 * VbeInfoBlock) and the screen's EDID (VBE 4F15). 304 bytes, the layout of
 * VIDINFO in bootloader/stage2/loader.asm and of VideoScheda in syscall.h. */
typedef struct PACKED {
    uint32_t    magic;          /* VIDINFO_MAGIC */
    uint8_t     edid_ok;        /* 1 = edid[] is a valid EDID block 0 */
    uint8_t     riserva;
    uint16_t    vbe_versione;   /* 0x0300 = VBE 3.0 */
    uint16_t    memoria_64k;    /* video memory, in 64 KB */
    uint8_t     riserva2[6];
    char        fornitore[48];  /* OemVendorName (VBE 2.0+) */
    char        prodotto[48];   /* OemProductName */
    char        revisione[16];  /* OemProductRev */
    char        oem[48];        /* OemString (every VBE) */
    uint8_t     edid[128];
} VidInfoBoot;

#define BOOTINFO_MAGIC  0x4D594F53  /* "EXOS" */

/* Struttura entry E820 */
typedef struct PACKED {
    uint32_t    base_low;
    uint32_t    base_high;
    uint32_t    length_low;
    uint32_t    length_high;
    uint32_t    type;
} E820Entry;

#define E820_TYPE_USABLE        1
#define E820_TYPE_RESERVED      2
#define E820_TYPE_ACPI_RECLAIM  3
#define E820_TYPE_ACPI_NVS      4
#define E820_TYPE_BAD           5

/* =============================================================================
 * Layout memoria kernel (indirizzi fisici)
 * ============================================================================= */
#define KERNEL_PHYS_BASE    0x00100000  /* 1MB: inizio kernel */
#define KERNEL_HEAP_BASE    0x00400000  /* 4MB: inizio heap kernel */
#define KERNEL_HEAP_SIZE    0x00400000  /* 4MB: dimensione heap kernel */

/* =============================================================================
 * USER_SPACE_BASE — il confine, e perche' vale 64 MB e non 8
 *
 * Questa costante dice DUE cose che sembrano una sola:
 *
 *   1. dove comincia lo spazio utente;
 *   2. quanta memoria il kernel vede in OGNI spazio di indirizzamento,
 *      perche' paging_create_directory() copia nella page directory di un
 *      processo esattamente le PDE che stanno sotto questa soglia.
 *
 * Il punto 2 e' quello che conta: tutto cio' che il kernel raggiunge al
 * proprio indirizzo FISICO — lo heap di kmalloc, gli stack kernel dei
 * processi, le page directory e le page table, l'immagine di un driver in
 * corso di rilocazione — deve stare sotto questa riga, o diventa
 * invisibile appena e' caricato il CR3 di un processo. E' il PMM a
 * garantirlo, con pmm_alloc_page_kernel().
 *
 * Era 8 MB, ed era stretto in modo non evidente: 64 processi × 128 KB di
 * stack kernel fanno 8 MB tondi, cioe' la soglia intera occupata da un
 * solo genere di allocazione. 64 MB danno margine a tutti e restano
 * lontani dal punto in cui i programmi vengono caricati (0x08000000).
 *
 * ! Alzarla ancora non e' gratis: ogni MB in piu' e' un MB che l'utente
 * non puo' usare e che nessun processo puo' mappare. La strada per
 * togliere del tutto il vincolo e' un'altra — il kernel nella zona alta
 * (higher-half), con la RAM mappata sopra 0xC0000000 e le PDE condivise
 * per puntatore invece che copiate.
 * ============================================================================= */
#define USER_SPACE_BASE     0x04000000  /* 64MB: inizio spazio utente */
#if defined(__x86_64__)
/* @EXOS64-SPAZIO, first step (16 October 2026): at 64 bit nothing of the
 * kernel lives between 3 and 4 GB of a process's space any more - the
 * framebuffer, the one thing that did, is seen by the kernel from above 4 GB
 * (paging_framebuffer_virt, kernel/arch/x86_64/paging64.c). The programs get
 * that gigabyte: stack, TLS and the heap's ceiling move up with this line.
 * The last 64 KB stay unmapped, a guard against wrapping arithmetic. */
#define USER_SPACE_END      0xFFFF0000  /* ~4GB: fine spazio utente */
#else
#define USER_SPACE_END      0xC0000000  /* 3GB: fine spazio utente */
#endif

/*
 * FIX BUG #3: BOOTINFO_PHYS_ADDR aggiornato da 0xB000 a 0xC000.
 * Stage 2 scrive BootInfo a BOOTINFO_ADDR = 0xC000 (stage2.h).
 * In precedenza era 0xB000 = DISK_BUFFER_ADDR: il buffer di lettura
 * settori sovrascriveva BootInfo durante il caricamento del kernel.
 * Il kernel leggeva quindi dati corrotti (l'ultimo cluster del kernel).
 */
#define BOOTINFO_PHYS_ADDR  0x0000C000

/* =============================================================================
 * Selettori GDT (devono corrispondere a gdt.c)
 * ============================================================================= */
#define GDT_NULL_SEL        0x00
#define GDT_KERNEL_CODE_SEL 0x08
#define GDT_KERNEL_DATA_SEL 0x10
#define GDT_USER_CODE_SEL   0x18
#define GDT_USER_DATA_SEL   0x20
#define GDT_TSS_SEL         0x28

/* Il segmento che i processi tengono in GS: identico a User Data tranne
 * per la BASE, che vale il thread pointer del processo corrente e viene
 * riscritta a ogni cambio di contesto (gdt_set_tls_base). E' cosi' che
 * `mov %gs:0x0, %ebx` — l'istruzione con cui il codice compilato accede a
 * una variabile __thread — trova qualcosa invece di leggere da zero.
 *
 * Per un processo SENZA variabili thread-local la base vale 0, e allora
 * questo selettore e' indistinguibile da 0x23. */
#define GDT_TLS_SEL         0x30

/* =============================================================================
 * Livelli di log
 * ============================================================================= */
#define LOG_NONE    0
#define LOG_ERROR   1
#define LOG_WARN    2
#define LOG_INFO    3
#define LOG_DEBUG   4

/* =============================================================================
 * Dichiarazioni funzioni kernel core
 * ============================================================================= */

/* kernel_main.c */
void kernel_main(BootInfo *info);

/* arch/x86/vga.c */
void vga_init(void);
void vga_clear(void);
void vga_putchar(char c);
void vga_puts(const char *s);
void vga_setcolor(uint8_t fg, uint8_t bg);
void vga_puts_at(const char *s, uint8_t row, uint8_t col);
void vga_gotoxy(uint8_t row, uint8_t col);
void vga_show_cursor(int on);
void vga_set_serial_mirror(int on);

/* arch/x86/gdt.c */
void gdt_install(void);

/* arch/x86/idt.c */
void idt_install(void);
void idt_set_gate(uint8_t num, uint32_t handler, uint16_t sel, uint8_t flags);

/* arch/x86/isr.c */
void isr_install(void);

/* Funzioni ASM in entry.asm */
void        gdt_flush(uint32_t gdtr_ptr);
void        idt_flush(uint32_t idtr_ptr);
void        tss_flush(uint16_t tss_selector);
uint32_t    read_cr0(void);
void        write_cr0(uint32_t val);
/* CR4 non esiste sul 386: chi la tocca deve prima sapere che la CPU la
 * ha. La discriminante e' CPUID, che a sua volta esiste solo dal 486
 * tardo in poi — vedi fpu_init() in kernel/arch/x86/fpu.c. */
uint32_t    read_cr4(void);
int         cpuid_disponibile(void);
uint32_t    cpuid_max(void);
uint32_t    cpuid_edx1(void);
uint32_t    cpuid_ecx1(void);
void        write_cr4(uint32_t val);
vaddr_t     read_cr2(void);     /* un indirizzo qualunque: a 64 bit non sta in 32 */
/* CR3 is as wide as a pointer: at 64 bit a page table may be above 4 GB
 * (0.316), and a truncated CR3 jumps to somebody else's tables */
uintptr_t   read_cr3(void);
void        write_cr3(uintptr_t val);
void        interrupts_enable(void);
void        interrupts_disable(void);
uint32_t    read_eflags(void);
uint8_t     port_inb(uint16_t port);
void        port_outb(uint16_t port, uint8_t val);
uint16_t    port_inw(uint16_t port);
/* Trasferimenti a blocchi: `rep insw` / `rep outsw`. Vedi il commento in
 * kernel/arch/x86/entry.asm — e' li' che sta la ragione per cui esistono. */
void        port_insw(uint16_t port, void *dst, uint32_t n_word);
void        port_outsw(uint16_t port, const void *src, uint32_t n_word);
void        port_outw(uint16_t port, uint16_t val);
uint32_t    port_inl(uint16_t port);
void        port_outl(uint16_t port, uint32_t val);
void        io_delay(void);
void        cpuid(uint32_t code, uint32_t *eax, uint32_t *ebx,
                  uint32_t *ecx, uint32_t *edx);

/* kprintf.c */
void kprintf(const char *fmt, ...);
void klog(int level, const char *fmt, ...);
void kpanic(const char *fmt, ...) NORETURN;
void klog_set_level(int level);

/* Registro dei problemi (ERROR/WARN). Popolato da klog() sempre, anche
 * quando il livello di log corrente li nasconde a video: serve al boot
 * silenzioso, che pulisce lo schermo e poi li ripropone. Vedi kprintf.c. */
uint32_t klog_problem_count(void);
uint32_t klog_copia(char *dst, uint32_t max, int quale);
void     klog_registra(char c);  /* 0 = avvio, 1 = ultimi */
void     klog_replay_problems(void);

#endif /* KERNEL_H */
