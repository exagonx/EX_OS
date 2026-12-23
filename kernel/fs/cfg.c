/* =============================================================================
 * kernel/fs/cfg.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Parser per /boot/kernel.cfg in formato INI.
 *
 * Formato supportato:
 *   # commento (riga intera)
 *   [sezione]
 *   chiave = valore      (spazi attorno a = ignorati)
 *   chiave=valore        (forma compatta)
 *
 * Valori letti e applicati:
 *   [kernel] loglevel, timer_hz
 *   [env]    PATH, HOME, TERM, OSNAME, OSVER e qualsiasi altra variabile
 *   [boot]   shell, modules
 *   [modules] nome=percorso
 * ============================================================================= */

#include "kernel.h"
#include "cfg.h"
#include "kmalloc.h"
#include "fat12.h"
#include "vfs.h"
#include "rtc.h"       /* rtc_fuso_metti: /boot/fuso.cfg (0.340) */
#include "version.h"   /* EXOS_*: identità iniettata in [env], vedi cfg_load */

/* Definite più in basso, usate da cfg_load: iniettano OSNAME/OSVER/AUTHOR
 * in [env] a partire da version.h. */
static void cfg_env_set_identity(KernelConfig *cfg, const char *key,
                                  const char *value);
static void cfg_apply_identity(KernelConfig *cfg);
static void cfg_path_base(KernelConfig *c);

/* =============================================================================
 * Stato configurazione globale
 * ============================================================================= */
static KernelConfig g_config;
static int          g_config_loaded = 0;

/* =============================================================================
 * Helper stringhe (senza libc)
 * ============================================================================= */

static uint32_t cfg_strlen(const char *s)
{
    uint32_t n = 0;
    while (s && *s++) n++;
    return n;
}

static void cfg_strcpy(char *dst, const char *src, uint32_t max)
{
    uint32_t i = 0;
    if (!src || !dst || max == 0) return;
    while (i < max - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

static int cfg_strcmp(const char *a, const char *b)
{
    while (*a && *b && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

static int __attribute__((unused)) cfg_strncmp(const char *a, const char *b, uint32_t n)
{
    while (n-- && *a && *b && *a == *b) { a++; b++; }
    return n == (uint32_t)-1 ? 0 : ((unsigned char)*a - (unsigned char)*b);
}

/* Converte stringa in intero (solo decimale positivo) */
static uint32_t cfg_atoi(const char *s)
{
    uint32_t v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (uint32_t)(*s++ - '0');
    return v;
}

/* Rimuove spazi iniziali e finali in-place, ritorna puntatore al primo non-spazio */
static char *cfg_trim(char *s)
{
    if (!s) return s;
    /* Spazi iniziali */
    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    /* Spazi finali */
    uint32_t len = cfg_strlen(s);
    while (len > 0 && (s[len-1] == ' ' || s[len-1] == '\t' ||
                        s[len-1] == '\r' || s[len-1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

/* =============================================================================
 * cfg_apply_key — Applica una coppia sezione/chiave/valore alla config
 * ============================================================================= */

/* one more slot in a growing array of the config (voce 35): it doubles, the
 * old one goes back to the heap - nobody holds it while the file is read */
static int cfg_posto(void **arr, uint32_t *posti, uint32_t usati, uint32_t dim,
                     const char *sez, const char *key)
{
    uint32_t  n, k;
    uint8_t  *nuovo;

    if (usati < *posti) return 0;
    n = *posti ? *posti * 2u : 16u;
    nuovo = (uint8_t *)kmalloc(n * dim);
    if (nuovo == NULL) {
        klog(LOG_WARN, "CFG: [%s] niente memoria: '%s' ignorata", sez, key);
        return -1;
    }
    for (k = 0; k < usati * dim; k++) nuovo[k] = ((uint8_t *)*arr)[k];
    if (*arr) kfree(*arr);
    *arr   = nuovo;
    *posti = n;
    return 0;
}

static void cfg_apply_key(KernelConfig *cfg, const char *section,
                           const char *key, const char *value)
{
    klog(LOG_DEBUG, "CFG: [%s] %s = %s", section, key, value);

    /* --- [kernel] --- */
    if (cfg_strcmp(section, "kernel") == 0) {
        if (cfg_strcmp(key, "loglevel") == 0) {
            cfg->loglevel = (uint32_t)cfg_atoi(value);
            extern void klog_set_level(int);
            klog_set_level((int)cfg->loglevel);
            return;
        }
        if (cfg_strcmp(key, "timer_hz") == 0) {
            cfg->timer_hz = (uint32_t)cfg_atoi(value);
            return;
        }
        /* ! IL KERNEL NON LA CONTROLLA E NON LA USA. La stringa viene
         * solo conservata e riconsegnata a chi la chiede: chi sa quali
         * disposizioni esistono e' il driver di tastiera, e duplicare
         * quell'elenco qui darebbe due liste che divergono. Un nome
         * sbagliato lo segnala il driver, che ha di che segnalarlo. */
        if (cfg_strcmp(key, "keymap") == 0) {
            cfg_strcpy(cfg->keymap, value, sizeof(cfg->keymap));
            return;
        }
        /* Solo conservata e riconsegnata, come keymap: chi traduce sono i
         * programmi, e il kernel tiene soltanto il posto dove la scelta e'
         * scritta una volta sola. */
        if (cfg_strcmp(key, "lingua") == 0) {
            cfg_strcpy(cfg->lingua, value, sizeof(cfg->lingua));
            return;
        }
        /* Solo conservata e riconsegnata, come keymap: chi la usa e'
         * /dev/svga.drv, e chi la impone e' Stage 2. Vedi cfg.h. */
        if (cfg_strcmp(key, "svga") == 0) {
            cfg_strcpy(cfg->svga, value, sizeof(cfg->svga));
            return;
        }
        /* Il nome del dispositivo a blocchi dell'area di scambio: la apre
         * kernel_main dopo aver registrato i dischi. Vedi cfg.h. */
        if (cfg_strcmp(key, "swap") == 0) {
            cfg_strcpy(cfg->swap, value, sizeof(cfg->swap));
            return;
        }
        /* ! STESSA REGOLA DI verboseboot: dev'essere un numero, e un valore
         * che numero non e' NON e' ne' vero ne' falso — e' un errore, e la
         * risposta a un errore e' il default. Qui il default e' 1, quindi solo
         * uno zero scritto per bene spegne il DMA. */
        if (cfg_strcmp(key, "atadma") == 0) {
            cfg->ata_dma = 1;
            if (value[0] >= '0' && value[0] <= '9' && cfg_atoi(value) == 0)
                cfg->ata_dma = 0;
            return;
        }
        /* Come atadma: solo uno zero scritto per bene spegne. */
        if (cfg_strcmp(key, "mount_attesa") == 0) {
            if (value[0] >= '0' && value[0] <= '9')
                cfg->mount_attesa = (uint32_t)cfg_atoi(value);
            return;
        }
        if (cfg_strcmp(key, "ahci") == 0) {
            cfg->ahci = value[0] == '1' ? 1 : (value[0] >= '2' && value[0] <= '9') ? 2 : 0;
            return;
        }
        /* tcpmax = N: the TCP connections of ip.drv, kept as text and
         * handed to it by cfg_get_option (cfg.h) */
        if (cfg_strcmp(key, "tcpmax") == 0) {
            cfg_strcpy(cfg->tcp_max, value, sizeof(cfg->tcp_max));
            return;
        }
        if (cfg_strcmp(key, "cachedisco") == 0) {
            cfg_strcpy(cfg->cache_disco, value, sizeof(cfg->cache_disco));
            return;
        }
        if (cfg_strcmp(key, "riservakernel") == 0) {
            cfg_strcpy(cfg->riserva_kernel, value, sizeof(cfg->riserva_kernel));
            return;
        }
        /* netrx / nettx = N: the network cards' rings (cfg.h) */
        if (cfg_strcmp(key, "netrx") == 0) {
            cfg_strcpy(cfg->net_rx, value, sizeof(cfg->net_rx));
            return;
        }
        if (cfg_strcmp(key, "nettx") == 0) {
            cfg_strcpy(cfg->net_tx, value, sizeof(cfg->net_tx));
            return;
        }
        /* fdmax = N: the descriptors a program may hold (cfg.h). Only a
         * number counts; anything else leaves the default (from the RAM). */
        if (cfg_strcmp(key, "fdmax") == 0) {
            if (value[0] >= '1' && value[0] <= '9')
                cfg->fd_max = (uint32_t)cfg_atoi(value);
            return;
        }
        /* memlock = KB: mlock's limit for users (cfg.h, 0.393) */
        if (cfg_strcmp(key, "memlock") == 0) {
            if (value[0] >= '0' && value[0] <= '9')
                cfg->mem_blocca_kb = (uint32_t)cfg_atoi(value);
            return;
        }
        /* ipccoda = N: messages one mailbox may hold (cfg.h) */
        if (cfg_strcmp(key, "ipccoda") == 0) {
            if (value[0] >= '1' && value[0] <= '9')
                cfg->ipc_coda = (uint32_t)cfg_atoi(value);
            return;
        }
        /* procmax = N: processes and threads together (cfg.h) */
        if (cfg_strcmp(key, "procmax") == 0) {
            if (value[0] >= '1' && value[0] <= '9')
                cfg->proc_max = (uint32_t)cfg_atoi(value);
            return;
        }
        if (cfg_strcmp(key, "discoirq") == 0) {
            cfg->disco_irq = (value[0] != '0');
            return;
        }
        if (cfg_strcmp(key, "timerfine") == 0) {
            cfg->timer_fine = (value[0] != '0');
            return;
        }
        if (cfg_strcmp(key, "smp") == 0) {
            cfg->smp = 2;
            if (value[0] >= '0' && value[0] <= '9') {
                /* 0 = contati e basta, 1 = svegliati e fermi, 2 = lavorano. */
                cfg->smp = (uint32_t)cfg_atoi(value);
                if (cfg->smp > 2) cfg->smp = 2;
            }
            return;
        }
        if (cfg_strcmp(key, "verboseboot") == 0) {
            /* Il valore predefinito è 0 (agosto 2026: prima era 1) e resta
             * 0 in tutti i casi dubbi: SOLO un numero diverso da zero fa
             * parlare il sistema.
             *
             * IL VALORE DEV'ESSERE UN NUMERO, e il controllo non è una
             * formalità. cfg_atoi() si ferma al primo carattere non
             * numerico e ritorna 0, quindi senza il controllo
             * `verboseboot = si` varrebbe zero — cioè un refuso deciderebbe
             * il comportamento invece di essere ignorato. La regola vale in
             * entrambe le direzioni ed è la ragione per cui questa riga non
             * è un semplice `cfg_atoi(value) != 0`: un valore non numerico
             * non è né vero né falso, è un errore, e la risposta a un
             * errore è il default.
             *
             * Il default è impostato in cfg_load() PRIMA di leggere il
             * file, così vale anche se il file manca o è illeggibile. */
            cfg->verbose_boot = 0;
            if (value[0] >= '0' && value[0] <= '9' && cfg_atoi(value) != 0) {
                cfg->verbose_boot = 1;
            }
            return;
        }
        if (cfg_strcmp(key, "logo") == 0) {
            /* The same rule the other way round: only "0" turns it off, a
             * value that is not a number leaves the default (1). */
            cfg->logo = 1;
            if (value[0] >= '0' && value[0] <= '9' && cfg_atoi(value) == 0) cfg->logo = 0;
            return;
        }
        if (cfg_strcmp(key, "acpi") == 0) {
            /* as logo: only "0" turns it off (voce 149) */
            cfg->acpi = 1;
            if (value[0] >= '0' && value[0] <= '9' && cfg_atoi(value) == 0) cfg->acpi = 0;
            return;
        }
    }

    /* --- [boot] --- */
    if (cfg_strcmp(section, "boot") == 0) {
        if (cfg_strcmp(key, "shell") == 0) {
            cfg_strcpy(cfg->shell_path, value, sizeof(cfg->shell_path));
            return;
        }

        if (cfg_strcmp(key, "login") == 0) {
            cfg_strcpy(cfg->login_path, value, sizeof(cfg->login_path));
            return;
        }
        if (cfg_strcmp(key, "modules") == 0) {
            cfg_strcpy(cfg->modules_list, value, sizeof(cfg->modules_list));
            return;
        }
    }

    /* --- [modules] --- */
    if (cfg_strcmp(section, "modules") == 0) {
        if (cfg_posto((void **)&cfg->modules, &cfg->module_posti, cfg->module_count,
                      sizeof(CfgModule), "modules", key) == 0) {
            cfg_strcpy(cfg->modules[cfg->module_count].name,
                       key, CFG_NAME_LEN);
            cfg_strcpy(cfg->modules[cfg->module_count].path,
                       value, CFG_PATH_LEN);
            cfg->module_count++;
        }
        return;
    }

    /* --- [mount] ---
     * Solo raccolta: il montaggio vero avviene al PASSO 13d, dopo
     * blk_init(). Qui i dispositivi non esistono ancora. */
    if (cfg_strcmp(section, "mount") == 0) {
        /* as many as the file lists (0.343): the array doubles, the old one
         * goes back to the heap - nobody holds it while the file is read */
        if (cfg->mount_count == cfg->mount_posti) {
            uint32_t  posti = cfg->mount_posti ? cfg->mount_posti * 2u : 8u, i;
            CfgMount *n = (CfgMount *)kmalloc(posti * sizeof(CfgMount));

            if (n == NULL) {
                klog(LOG_WARN, "CFG: [mount] niente memoria: '%s' ignorata", key);
                return;
            }
            for (i = 0; i < cfg->mount_count; i++) n[i] = cfg->mounts[i];
            if (cfg->mounts) kfree(cfg->mounts);
            cfg->mounts      = n;
            cfg->mount_posti = posti;
        }
        cfg_strcpy(cfg->mounts[cfg->mount_count].punto, key, CFG_NAME_LEN);
        cfg_strcpy(cfg->mounts[cfg->mount_count].dev, value, CFG_NAME_LEN);
        cfg->mount_count++;
        return;
    }

    /* --- [env] --- */
    if (cfg_strcmp(section, "env") == 0) {
        if (cfg_posto((void **)&cfg->env, &cfg->env_posti, cfg->env_count,
                      sizeof(CfgEnvVar), "env", key) == 0) {
            cfg_strcpy(cfg->env[cfg->env_count].key,
                       key, CFG_NAME_LEN);
            cfg_strcpy(cfg->env[cfg->env_count].value,
                       value, CFG_PATH_LEN);
            cfg->env_count++;
        }
        return;
    }
}

/* =============================================================================
 * cfg_parse_buffer — Parsa il contenuto di kernel.cfg già in memoria
 * ============================================================================= */
static void cfg_parse_buffer(KernelConfig *cfg, char *buf, uint32_t size)
{
    char    section[CFG_NAME_LEN] = "";
    char   *p   = buf;
    char   *end = buf + size;
    uint32_t line_no = 0;

    while (p < end) {
        /* Trova la fine della riga corrente */
        char *line_start = p;
        while (p < end && *p != '\n' && *p != '\0') p++;
        if (p < end) *p++ = '\0';  /* Termina la riga */

        line_no++;
        char *line = cfg_trim(line_start);

        /* Salta righe vuote e commenti */
        if (!line || *line == '\0' || *line == '#' || *line == ';') continue;

        /* Sezione: [nome] */
        if (*line == '[') {
            char *close = line + 1;
            while (*close && *close != ']') close++;
            if (*close == ']') {
                *close = '\0';
                cfg_strcpy(section, line + 1, CFG_NAME_LEN);
                /* Trim nome sezione */
                char *s = cfg_trim(section);
                if (s != section) cfg_strcpy(section, s, CFG_NAME_LEN);
            } else {
                klog(LOG_WARN, "CFG: riga %u: sezione malformata: %s", line_no, line);
            }
            continue;
        }

        /* Coppia chiave=valore */
        char *eq = line;
        while (*eq && *eq != '=') eq++;
        if (*eq != '=') {
            if (*line) klog(LOG_WARN, "CFG: riga %u ignorata: %s", line_no, line);
            continue;
        }

        *eq = '\0';
        char *key   = cfg_trim(line);
        char *value = cfg_trim(eq + 1);

        if (!key || *key == '\0') continue;

        cfg_apply_key(cfg, section, key, value);
    }
}

/* =============================================================================
 * cfg_load — Carica e parsa /boot/kernel.cfg dal FAT12
 *
 * Ritorna: puntatore alla configurazione globale, NULL se errore
 * ============================================================================= */
/* The defaults, and the identity: what the kernel runs with until the file
 * is read, and what stays when it is missing. */
static int g_config_base = 0;

static void cfg_valori_base(void)
{
    /* Valori di default */
    {
        uint8_t *p = (uint8_t *)&g_config;
        uint32_t n = sizeof(KernelConfig);
        while (n--) *p++ = 0;
    }
    g_config.loglevel     = 3;
    g_config.timer_hz     = 100;
    g_config.verbose_boot = 0;   /* default: avvio silenzioso. Vedi cfg.h */
    g_config.logo = 1;           /* default: the boot logo (voce 150) */
    g_config.acpi = 1;           /* default: /dev/acpi.mod (voce 149) */
    g_config.ata_dma      = 1;   /* default: il DMA si usa. Vedi cfg.h */
    g_config.disco_irq    = 1;   /* voce 194 */
    g_config.timer_fine   = 1;   /* voce 179 J */
    g_config.smp          = 2;   /* default: every processor works (voce 92) */
    g_config.ahci         = 0;   /* default: i dischi restano dove sono. Vedi cfg.h */
    g_config.mount_attesa = 15;  /* seconds for a CD of [mount] at boot (cfg.h) */
    g_config.keymap[0]    = '\0'; /* nessuna: il driver tiene la sua */
    cfg_strcpy(g_config.shell_path, "/bin/sh", sizeof(g_config.shell_path));

    /* Identità disponibile anche se il file manca o è illeggibile: le
     * uscite anticipate qui sotto ritornano senza parsare nulla, e
     * `uname`/`env` devono comunque dire cosa sta girando. */
    cfg_apply_identity(&g_config);
    g_config_base = 1;
}

KernelConfig *cfg_load(void)
{
    int      handle;
    uint32_t i;

    klog(LOG_INFO, "CFG: lettura /boot/kernel.cfg...");

    cfg_valori_base();

    /* Apri il file */
    handle = vfs_open("/boot/kernel.cfg", 0x0000);
    if (handle < 0) {
        /* Prova anche KERNEL.CFG in maiuscolo (FAT12 è case-insensitive) */
        handle = vfs_open("/boot/KERNEL.CFG", 0x0000);
    }
    if (handle < 0) {
        klog(LOG_WARN, "CFG: /boot/kernel.cfg non trovato, uso valori default");
        g_config_loaded = 1;
        return &g_config;
    }

    /* Leggi tutto il file in un buffer.
     *
     * TRAPPOLA TROVATA (2026-07-31, 0.132): il buffer era di 4096 byte e
     * il file ne era arrivato a 5246. Il kernel ne leggeva 4095 e
     * proseguiva SENZA DIRE NULLA: la sezione [mount], che sta in fondo,
     * spariva. Il sintomo era "il montaggio automatico non funziona",
     * senza un errore da nessuna parte, e nessuna riga di codice
     * sbagliata da cercare.
     *
     * Il buffer e' stato portato a 8192, ma la dimensione non e' il vero
     * rimedio: qualunque tetto si sceglie, un giorno il file lo supera.
     * 0.347 (voce 35): no ceiling. The buffer starts at 8 KB and doubles
     * while a read fills it; the file is read again from the start. */
    uint32_t cfg_dim = 8192;
    char    *cfg_buf = NULL;
    int      n;

    for (;;) {
        cfg_buf = (char *)kmalloc(cfg_dim);
        if (cfg_buf == NULL) {
            vfs_close(handle);
            klog(LOG_ERROR, "CFG: niente memoria per /boot/kernel.cfg (%u byte), uso valori default",
                 cfg_dim);
            g_config_loaded = 1;
            return &g_config;
        }
        n = vfs_read(handle, cfg_buf, cfg_dim - 1, 0);
        if (n < (int)(cfg_dim - 1)) break;
        kfree(cfg_buf);
        cfg_dim *= 2u;
        vfs_close(handle);
        handle = vfs_open("/boot/kernel.cfg", 0x0000);
        if (handle < 0) handle = vfs_open("/boot/KERNEL.CFG", 0x0000);
        if (handle < 0) { cfg_buf = NULL; n = -1; break; }
    }
    if (handle >= 0) vfs_close(handle);

    if (n <= 0) {
        if (cfg_buf) kfree(cfg_buf);
        klog(LOG_WARN, "CFG: file vuoto o errore lettura, uso valori default");
        g_config_loaded = 1;
        return &g_config;
    }

    cfg_buf[n] = '\0';

    /* Parsa il contenuto */
    cfg_parse_buffer(&g_config, cfg_buf, (uint32_t)n);
    kfree(cfg_buf);

    /* Ri-applicata DOPO il parsing: se il file conteneva OSNAME o OSVER,
     * il valore di version.h deve vincere comunque. Vedi
     * cfg_env_set_identity per il perché. */
    cfg_apply_identity(&g_config);

    cfg_path_base(&g_config);

    g_config_loaded = 1;

    /* Log della configurazione caricata */
    klog(LOG_INFO, "CFG: configurazione caricata:");
    klog(LOG_INFO, "  loglevel  = %u", g_config.loglevel);
    klog(LOG_INFO, "  timer_hz  = %u", g_config.timer_hz);
    klog(LOG_INFO, "  verbose   = %u", g_config.verbose_boot);
    klog(LOG_INFO, "  shell     = %s", g_config.shell_path);
    klog(LOG_INFO, "  moduli    = %s (%u)", g_config.modules_list, g_config.module_count);

    for (i = 0; i < g_config.module_count; i++) {
        klog(LOG_INFO, "  modulo[%u]: %s = %s",
             i, g_config.modules[i].name, g_config.modules[i].path);
    }
    for (i = 0; i < g_config.env_count; i++) {
        klog(LOG_INFO, "  env[%u]: %s = %s",
             i, g_config.env[i].key, g_config.env[i].value);
    }

    return &g_config;
}

/* =============================================================================
 * cfg_path_base — /rdboot/bin e /rdboot/dev in fondo al PATH (@RDBOOT passo 3)
 *
 * ! IN FONDO, NON IN CIMA: su un disco installato vince il programma del
 * disco, che netupdate tiene aggiornato; quello del sistema di base serve
 * quando il disco non ce l'ha o non c'e' (smontato, o avvio da floppy). Un
 * kernel.cfg che /rdboot lo nomina gia' (quello del dischetto) resta com'e'.
 * ============================================================================= */
static void cfg_path_base(KernelConfig *c)
{
    static const char coda[] = ":/rdboot/bin:/rdboot/dev";
    VfsStat  st;
    uint32_t i, j, n;

    if (vfs_stat("/rdboot/bin", &st) != 0) return;
    for (i = 0; i < c->env_count; i++) {
        char *v = c->env[i].value;

        if (c->env[i].key[0] != 'P' || c->env[i].key[1] != 'A' ||
            c->env[i].key[2] != 'T' || c->env[i].key[3] != 'H' ||
            c->env[i].key[4] != '\0') continue;
        for (n = 0; v[n]; n++)
            if (v[n] == '/' && v[n + 1] == 'r' && v[n + 2] == 'd' && v[n + 3] == 'b' &&
                v[n + 4] == 'o' && v[n + 5] == 'o' && v[n + 6] == 't') return;
        if (n + sizeof(coda) > CFG_PATH_LEN) {
            klog(LOG_WARN, "CFG: PATH troppo lungo per aggiungere /rdboot");
            return;
        }
        for (j = 0; coda[j]; j++) v[n + j] = coda[j];
        v[n + j] = '\0';
        return;
    }
}

/* =============================================================================
 * cfg_get — Ritorna la configurazione corrente (deve essere già caricata)
 * ============================================================================= */
/* ! BEFORE STEP 13b THE DEFAULTS, NOT THE FILE (16 December 2026): the
 * scheduler asks at step 10 (fd_limite_sistema, proc_tetto), when no file
 * system is mounted yet - the lazy cfg_load failed there on every boot, and
 * "kernel.cfg non trovato" was one of the silent boot's problems on every
 * machine (the .253's dmesg) while step 13b read the file fine a moment
 * later. Asked early, the defaults; kernel_main's cfg_load reads the file. */
KernelConfig *cfg_get(void)
{
    if (!g_config_loaded && !g_config_base) cfg_valori_base();
    return &g_config;
}

/* =============================================================================
 * cfg_env_set_identity — inietta l'identità del sistema in [env]
 *
 * OSNAME/OSVER/AUTHOR NON sono configurabili: sono derivati da
 * kernel/include/version.h, la fonte unica di verità. Questa funzione li
 * scrive (o li sovrascrive, se qualcuno li ha messi nel file) subito dopo
 * il parsing.
 *
 * PERCHÉ SOVRASCRIVERE invece di lasciarli configurabili: `ver` legge la
 * globale del kernel, `uname` e `env` leggono l'ambiente. Se le due
 * sorgenti potessero divergere, il sistema riporterebbe due versioni
 * diverse di sé stesso a seconda del comando — che è esattamente il
 * difetto trovato in questa stessa sessione (la sezione [env] duplicava
 * valori hardcoded altrove). In più la versione si incrementa a ogni
 * modifica del KERNEL: un file di configurazione, che vive sul floppy e
 * non viene ricompilato, non può esserne la fonte.
 *
 * Restano configurabili tutte le altre variabili di [env] (PATH, HOME,
 * TERM, ...): quelle sono davvero scelte dell'utente.
 * ============================================================================= */
static void cfg_env_set_identity(KernelConfig *cfg, const char *key,
                                  const char *value)
{
    uint32_t i;

    for (i = 0; i < cfg->env_count; i++) {
        if (cfg_strcmp(cfg->env[i].key, key) == 0) {
            cfg_strcpy(cfg->env[i].value, value, CFG_PATH_LEN);
            return;
        }
    }
    if (cfg_posto((void **)&cfg->env, &cfg->env_posti, cfg->env_count,
                  sizeof(CfgEnvVar), "env", key) == 0) {
        cfg_strcpy(cfg->env[cfg->env_count].key,   key,   CFG_NAME_LEN);
        cfg_strcpy(cfg->env[cfg->env_count].value, value, CFG_PATH_LEN);
        cfg->env_count++;
    }
}

static void cfg_apply_identity(KernelConfig *cfg)
{
    cfg_env_set_identity(cfg, "OSNAME", EXOS_NAME);
    cfg_env_set_identity(cfg, "OSVER",  EXOS_VERSION);
    cfg_env_set_identity(cfg, "AUTHOR", EXOS_AUTHOR);
}

/* =============================================================================
 * cfg_getenv — Cerca una variabile d'ambiente nella configurazione
 * Ritorna il valore o NULL se non trovata
 * ============================================================================= */
const char *cfg_getenv(const char *key)
{
    uint32_t i;
    KernelConfig *cfg = cfg_get();
    for (i = 0; i < cfg->env_count; i++) {
        if (cfg_strcmp(cfg->env[i].key, key) == 0) {
            return cfg->env[i].value;
        }
    }
    return NULL;
}

/* =============================================================================
 * cfg_get_option — espone ai processi utente le opzioni scalari che NON
 * stanno nella sezione [env].
 *
 * `verboseboot` vive in [kernel] perché è una scelta di sistema, non una
 * variabile d'ambiente — ma la shell deve conoscerla per decidere se
 * stampare il proprio banner, altrimenti un boot silenzioso resterebbe
 * silenzioso solo a metà. Invece di spostarla in [env] (dove
 * semanticamente non appartiene) o di dare alla shell un secondo canale,
 * SYS_GETENV interroga anche questa funzione quando la chiave non è in
 * [env]: per il chiamante è una sola API, "leggi la configurazione".
 *
 * Ritorna un puntatore a un letterale statico, mai a memoria temporanea:
 * il chiamante (sys_getenv) copia subito in un buffer utente.
 * ============================================================================= */
const char *cfg_get_option(const char *key)
{
    KernelConfig *cfg = cfg_get();

    if (cfg_strcmp(key, "verboseboot") == 0) {
        return cfg->verbose_boot ? "1" : "0";
    }
    if (cfg_strcmp(key, "logo") == 0) {
        return cfg->logo ? "1" : "0";
    }
    if (cfg_strcmp(key, "acpi") == 0) {
        return cfg->acpi ? "1" : "0";
    }
    if (cfg_strcmp(key, "shell") == 0) {
        return cfg->shell_path;
    }
    if (cfg_strcmp(key, "keymap") == 0) {
        return cfg->keymap[0] ? cfg->keymap : NULL;
    }
    if (cfg_strcmp(key, "lingua") == 0) {
        return cfg->lingua[0] ? cfg->lingua : NULL;
    }
    if (cfg_strcmp(key, "tcpmax") == 0) {
        return cfg->tcp_max[0] ? cfg->tcp_max : NULL;
    }
    if (cfg_strcmp(key, "cachedisco") == 0) {
        return cfg->cache_disco[0] ? cfg->cache_disco : NULL;
    }
    if (cfg_strcmp(key, "riservakernel") == 0) {
        return cfg->riserva_kernel[0] ? cfg->riserva_kernel : NULL;
    }
    if (cfg_strcmp(key, "netrx") == 0) {
        return cfg->net_rx[0] ? cfg->net_rx : NULL;
    }
    if (cfg_strcmp(key, "nettx") == 0) {
        return cfg->net_tx[0] ? cfg->net_tx : NULL;
    }
    return NULL;
}

/* =============================================================================
 * cfg_fuso_carica - the time zone from /boot/fuso.cfg (kernel 0.340)
 *
 * The file of `date -fuso:` (bin/date/date.c): "minuti = 60" east of UTC and
 * "legale = ue" or "no". Without it the kernel keeps UTC+1 with European
 * summer time, what `date` assumes, and says so.
 * ============================================================================= */
void cfg_fuso_carica(void)
{
    static char buf[1024];
    int32_t minuti = 60, ue = 1, segno;
    int     h, n;
    char   *riga, *fine, *v;

    h = vfs_open("/boot/fuso.cfg", 0x0000);
    if (h < 0) {
        klog(LOG_INFO, "FUSO: /boot/fuso.cfg non c'e': UTC+1 con l'ora legale europea (supposto)");
        return;
    }
    n = vfs_read(h, buf, sizeof(buf) - 1, 0);
    vfs_close(h);
    if (n < 0) n = 0;
    buf[n] = '\0';
    for (riga = buf; *riga; riga = fine) {
        for (fine = riga; *fine && *fine != '\n'; fine++) { }
        if (*fine) *fine++ = '\0';
        riga = cfg_trim(riga);
        if (*riga == '#') continue;
        for (v = riga; *v && *v != '='; v++) { }
        if (*v != '=') continue;
        *v++ = '\0';
        riga = cfg_trim(riga);
        v    = cfg_trim(v);
        if (cfg_strcmp(riga, "minuti") == 0) {
            segno = 1;
            if (*v == '-') { segno = -1; v++; } else if (*v == '+') v++;
            minuti = segno * (int32_t)cfg_atoi(v);
        } else if (cfg_strcmp(riga, "legale") == 0) {
            ue = cfg_strcmp(v, "ue") == 0;
        }
    }
    if (rtc_fuso_metti(minuti, ue) != 0) {
        klog(LOG_WARN, "FUSO: /boot/fuso.cfg dice %d minuti, fuori da -840..840: resta UTC+1", minuti);
        return;
    }
    klog(LOG_INFO, "FUSO: UTC%c%d:%02d, ora legale %s (/boot/fuso.cfg)", minuti < 0 ? '-' : '+',
         (minuti < 0 ? -minuti : minuti) / 60, (minuti < 0 ? -minuti : minuti) % 60, ue ? "europea" : "mai");
}
