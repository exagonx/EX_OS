/* =============================================================================
 * tools/alsa-exos/pcm_exos.c - ALSA's PCM type "exos": EX-OS's sound mixer
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * libasound_module_pcm_exos.so, loaded by alsa-lib for `type exos` (the
 * "default" device: 50-exos.conf). D58: the JDK's libjsound and any ported
 * program that speaks ALSA play through the "audio" service as Exilla's
 * cubeb backend does - one ring in shared memory per stream, the driver
 * mixes every program and converts the format (D20b), so the stream asks
 * the card for exactly what the program gives: 8 bit unsigned or 16 bit
 * signed little endian, 1 or 2 channels, 1000-192000 Hz (plug converts the
 * rest, as on Linux).
 *
 * The position is the ring's own counter (`suonato`, written by the
 * driver); poll wakes from an eventfd a small thread writes when the ring
 * has room for avail_min, so a blocking write sleeps instead of spinning.
 * The driver's answers are taken with ipc_scegli: the program's own
 * messages (a window's events) are never touched.
 * Playback only: no driver records yet (AUDIO_CAP_REGISTRA).
 * ============================================================================= */
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <libc.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdarg.h>
#include <stdio.h>
#include "audio_proto.h"

/* EXOS_ALSA_TRACCIA=N: the first N calls on stderr (what ALSA asked, what
 * the ring said) - how the stall of the mmap path was seen */
static int g_traccia = -1;
static void traccia(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void traccia(const char *fmt, ...)
{
    va_list a;

    if (g_traccia < 0) { const char *v = getenv("EXOS_ALSA_TRACCIA"); g_traccia = v ? atoi(v) : 0; }
    if (g_traccia <= 0) return;
    g_traccia--;
    va_start(a, fmt);
    fputs("exos: ", stderr);
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    va_end(a);
}

typedef struct {
    snd_pcm_ioplug_t io;
    int              pid;           /* the "audio" service */
    AudioAnello     *anello;        /* NULL: no ring yet */
    void            *zona;
    unsigned char   *dati;
    unsigned int     base;          /* suonato at the last prepare */
    unsigned int     visto;         /* suonato at the last pointer */
    unsigned long long suonati64;   /* bytes played since prepare */
    snd_pcm_uframes_t confine;      /* ALSA's boundary */
    unsigned int     fatti;         /* frames given by the program since prepare */
    unsigned int     byte_frame;
    int              evento;        /* eventfd: POLLIN = room in the ring */
    pthread_t        filo;
    volatile int     vivo;          /* the waker runs */
    int              avviato;       /* filo was created: join it */
    volatile int     suona;
} Exos;

static int dal_driver(const IpcMessage *m, void *dato)
{
    const int *pid = (const int *)dato;

    if ((int)m->sender_pid != *pid) return IPC_ALTRUI;
    return m->tipo == AUDIO_MSG_ESITO ? IPC_MIO : IPC_ALTRUI;
}

static void anello_lascia(Exos *e)
{
    if (e->anello == NULL) return;
    ipc_send((unsigned int)e->pid, AUDIO_MSG_CHIUDI, 0, 0);
    shm_chiudi(e->zona);
    e->anello = NULL;
    e->zona = NULL;
}

/* ALSA's avail: the buffer less what waits to be played (after prepare the
 * ring holds only this stream's frames, so the two agree) */
static snd_pcm_sframes_t libero_frame(const Exos *e)
{
    snd_pcm_sframes_t pieno;

    if (e->anello == NULL || e->byte_frame == 0) return 0;
    pieno = (snd_pcm_sframes_t)(AUDIO_PIENO(e->anello) / e->byte_frame);
    return (snd_pcm_sframes_t)e->io.buffer_size > pieno ? (snd_pcm_sframes_t)e->io.buffer_size - pieno : 0;
}

/* the waker: every ~quarter of a period, room for avail_min -> POLLIN */
static void *sveglia(void *x)
{
    Exos *e = (Exos *)x;

    while (e->vivo) {
        unsigned int us = 2000;

        if (e->io.rate && e->io.period_size)
            us = (unsigned int)((unsigned long long)e->io.period_size * 250000u / e->io.rate);
        if (us < 1000) us = 1000;
        if (us > 50000) us = 50000;
        usleep(us);
        if (e->anello && libero_frame(e) >= (snd_pcm_sframes_t)e->io.period_size)
            eventfd_write(e->evento, 1);
    }
    return NULL;
}

static int exos_start(snd_pcm_ioplug_t *io)
{
    Exos *e = io->private_data;

    if (e->anello == NULL) return -EBADFD;
    traccia("start");
    e->suona = 1;
    return ipc_send((unsigned int)e->pid, AUDIO_MSG_VIA, 0, 0) < 0 ? -EIO : 0;
}

static int exos_stop(snd_pcm_ioplug_t *io)
{
    Exos *e = io->private_data;

    traccia("stop");
    e->suona = 0;
    if (e->anello) ipc_send((unsigned int)e->pid, AUDIO_MSG_FERMA, 0, 0);
    return 0;
}

/* the frames played since prepare, up to ALSA's boundary
 * ! NOT MODULO buffer_size: the card takes whole DMA halves, and at the start
 * it swallowed a whole 4800-frame buffer at once - 4800 % 4800 is 0, ALSA
 * saw no movement and avail stayed 0 for ever (the poll test stalled after
 * 0.2 s, seen with EXOS_ALSA_TRACCIA). SND_PCM_IOPLUG_FLAG_BOUNDARY_WA lets
 * the position run to the boundary; the count is 64 bits, so suonato's wrap
 * at 4 GB moves it forward too */
static snd_pcm_sframes_t exos_pointer(snd_pcm_ioplug_t *io)
{
    Exos *e = io->private_data;
    unsigned int ora;

    if (e->anello == NULL) return 0;
    ora = e->anello->suonato;
    e->suonati64 += ora - e->visto;
    e->visto = ora;
    traccia("pointer %llu (scritto %u suonato %u)", e->suonati64 / e->byte_frame,
            e->anello->scritto, ora);
    return (snd_pcm_sframes_t)((e->suonati64 / e->byte_frame) % e->confine);
}

static snd_pcm_sframes_t exos_transfer(snd_pcm_ioplug_t *io, const snd_pcm_channel_area_t *areas,
                                       snd_pcm_uframes_t offset, snd_pcm_uframes_t size)
{
    Exos               *e = io->private_data;
    const unsigned char *src;
    snd_pcm_sframes_t   spazio = libero_frame(e);
    unsigned int        n, testa, tratto;

    if (e->anello == NULL) return -EBADFD;
    traccia("transfer %lu da %lu, spazio %ld", (unsigned long)size, (unsigned long)offset, (long)spazio);
    if (spazio <= 0) return 0;
    if ((snd_pcm_sframes_t)size > spazio) size = (snd_pcm_uframes_t)spazio;
    src = (const unsigned char *)areas[0].addr + (areas[0].first + areas[0].step * offset) / 8;
    n = (unsigned int)size * e->byte_frame;
    testa = e->anello->scritto & (e->anello->byte - 1);
    tratto = e->anello->byte - testa;
    if (tratto > n) tratto = n;
    memcpy(e->dati + testa, src, tratto);
    if (n > tratto) memcpy(e->dati, src + tratto, n - tratto);
    __sync_synchronize();               /* samples first, counter after */
    e->anello->scritto += n;
    e->fatti += (unsigned int)size;
    return (snd_pcm_sframes_t)size;
}

/* a ring for the format of hw_params; a new prepare with the same format
 * keeps it and only restarts the count */
static int exos_prepare(snd_pcm_ioplug_t *io)
{
    Exos        *e = io->private_data;
    AudioFormato f;
    AudioEsito   r;
    IpcMessage   meta;
    ShmZona      z;

    f.rate   = io->rate;
    f.canali = io->channels;
    f.bit    = io->format == SND_PCM_FORMAT_U8 ? 8 : 16;
    traccia("prepare %u Hz %u canali %u bit, buffer %lu periodo %lu, accesso %d", f.rate, f.canali,
            f.bit, (unsigned long)io->buffer_size, (unsigned long)io->period_size, (int)io->access);
    /* another format, or frames left from before a drop: a new ring - the
     * client cannot take back what it wrote, and the driver would play it
     * at the restart while the position went below zero */
    if (e->anello && (e->anello->rate != f.rate || e->anello->canali != f.canali ||
                      e->anello->bit != f.bit || AUDIO_PIENO(e->anello) != 0))
        anello_lascia(e);
    if (e->anello == NULL) {
        memset(&r, 0, sizeof(r));
        r.esito = -ETIMEDOUT;
        if (ipc_send((unsigned int)e->pid, AUDIO_MSG_APRI, &f, sizeof(f)) < 0 ||
            ipc_scegli(dal_driver, &e->pid, &meta, &r, sizeof(r), 5000) < 0)
            return -EIO;
        if (r.esito != 0) return r.esito;
        /* the mixer converts, so it grants what was asked; anything else
         * would be played at the wrong speed */
        if (r.formato.rate != f.rate || r.formato.canali != f.canali || r.formato.bit != f.bit) {
            ipc_send((unsigned int)e->pid, AUDIO_MSG_CHIUDI, 0, 0);
            return -EINVAL;
        }
        memset(&z, 0, sizeof(z));
        strncpy(z.nome, r.zona, sizeof(z.nome) - 1);
        z.byte = r.zona_byte;
        if (shm_apri(&z) < 0) {
            ipc_send((unsigned int)e->pid, AUDIO_MSG_CHIUDI, 0, 0);
            return -EIO;
        }
        e->zona   = (void *)(uintptr_t)z.virt;
        e->anello = (AudioAnello *)e->zona;
        e->dati   = (unsigned char *)e->zona + e->anello->dati_off;
    } else {
        ipc_send((unsigned int)e->pid, AUDIO_MSG_FERMA, 0, 0);
    }
    e->byte_frame = (f.bit / 8u) * f.canali;
    /* what is still in the ring counts as played: a prepare drops it */
    e->base  = e->anello->scritto;
    e->visto = e->base;
    e->suonati64 = 0;
    e->fatti = 0;
    {
        snd_pcm_sw_params_t *sw;

        snd_pcm_sw_params_alloca(&sw);
        e->confine = io->buffer_size;
        if (snd_pcm_sw_params_current(io->pcm, sw) == 0)
            snd_pcm_sw_params_get_boundary(sw, &e->confine);
    }
    e->suona = 0;
    return 0;
}

/* ! THE DRIVER COUNTS A BYTE PLAYED WHEN IT COPIES IT INTO THE CARD'S DMA,
 * not when the card plays it: with the ring empty the last piece is still in
 * the DMA, and close's CHIUDI stops the card under it (0.2 s lost, measured).
 * So silence goes after the sound, as `audio` does (coda_e_attesa): at least
 * 200 ms and 16 KB, what the ring has room for; done when the ring is empty
 * or the count stands still for a third of a second (a card takes whole
 * blocks only). ioplug calls drain on a stream never started too (a sound
 * shorter than the start threshold): it starts here. */
static int exos_drain(snd_pcm_ioplug_t *io)
{
    Exos        *e = io->private_data;
    unsigned int zeri, libero, ultimo, fermo = 0;
    unsigned char vuoto = io->format == SND_PCM_FORMAT_U8 ? 0x80 : 0;

    if (e->anello == NULL || AUDIO_PIENO(e->anello) == 0) return 0;
    zeri = io->rate / 5 * e->byte_frame;
    if (zeri < 16384) zeri = 16384;
    libero = AUDIO_LIBERO(e->anello);
    if (zeri > libero) zeri = libero;
    zeri -= zeri % e->byte_frame;
    while (zeri > 0) {
        unsigned int testa  = e->anello->scritto & (e->anello->byte - 1);
        unsigned int tratto = e->anello->byte - testa;

        if (tratto > zeri) tratto = zeri;
        memset(e->dati + testa, vuoto, tratto);
        __sync_synchronize();
        e->anello->scritto += tratto;
        zeri -= tratto;
    }
    if (!e->suona) exos_start(io);
    ultimo = e->anello->suonato;
    while (AUDIO_PIENO(e->anello) != 0 && fermo < 66) {
        usleep(5000);
        if (e->anello->suonato != ultimo) { ultimo = e->anello->suonato; fermo = 0; }
        else fermo++;
    }
    return 0;
}

static int exos_delay(snd_pcm_ioplug_t *io, snd_pcm_sframes_t *d)
{
    Exos *e = io->private_data;

    *d = e->anello ? (snd_pcm_sframes_t)(AUDIO_PIENO(e->anello) / e->byte_frame) : 0;
    return 0;
}

static int exos_poll_revents(snd_pcm_ioplug_t *io, struct pollfd *pfd, unsigned int n,
                             unsigned short *revents)
{
    Exos     *e = io->private_data;
    eventfd_t v;

    (void)n;
    if (pfd[0].revents & POLLIN) eventfd_read(e->evento, &v);
    *revents = (libero_frame(e) >= (snd_pcm_sframes_t)io->period_size || !e->anello) ? POLLOUT : 0;
    traccia("revents %s, libero %ld", *revents ? "POLLOUT" : "0", (long)libero_frame(e));
    return 0;
}

static int exos_close(snd_pcm_ioplug_t *io)
{
    Exos *e = io->private_data;

    e->vivo = 0;
    if (e->avviato) pthread_join(e->filo, NULL);
    anello_lascia(e);
    close(e->evento);
    free(e);
    return 0;
}

static const snd_pcm_ioplug_callback_t exos_cb = {
    .start        = exos_start,
    .stop         = exos_stop,
    .pointer      = exos_pointer,
    .transfer     = exos_transfer,
    .prepare      = exos_prepare,
    .drain        = exos_drain,
    .delay        = exos_delay,
    .poll_revents = exos_poll_revents,
    .close        = exos_close,
};

static int vincoli(Exos *e)
{
    /* ! MMAP TOO: every converter of alsa-lib (lfloat, linear, rate, route)
     * wants its slave to offer mmap access, so with RW alone plug could not
     * put FLOAT on top (hw_params: EINVAL, the same on Linux's libasound,
     * seen with a fake ioplug on the host). ioplug keeps the mmap buffer
     * itself and calls transfer at each commit, as pulse's plugin does */
    static const unsigned int accessi[] = { SND_PCM_ACCESS_RW_INTERLEAVED, SND_PCM_ACCESS_MMAP_INTERLEAVED };
    static const unsigned int formati[] = { SND_PCM_FORMAT_U8, SND_PCM_FORMAT_S16_LE };
    int r;

    if ((r = snd_pcm_ioplug_set_param_list(&e->io, SND_PCM_IOPLUG_HW_ACCESS, 2, accessi)) < 0 ||
        (r = snd_pcm_ioplug_set_param_list(&e->io, SND_PCM_IOPLUG_HW_FORMAT, 2, formati)) < 0 ||
        (r = snd_pcm_ioplug_set_param_minmax(&e->io, SND_PCM_IOPLUG_HW_CHANNELS, 1, 2)) < 0 ||
        (r = snd_pcm_ioplug_set_param_minmax(&e->io, SND_PCM_IOPLUG_HW_RATE, 1000, 192000)) < 0 ||
        /* the driver's ring is AUDIO_ANELLO_BYTE: ALSA's buffer no bigger */
        (r = snd_pcm_ioplug_set_param_minmax(&e->io, SND_PCM_IOPLUG_HW_BUFFER_BYTES,
                                             1024, AUDIO_ANELLO_BYTE)) < 0 ||
        (r = snd_pcm_ioplug_set_param_minmax(&e->io, SND_PCM_IOPLUG_HW_PERIOD_BYTES,
                                             256, AUDIO_ANELLO_BYTE / 2)) < 0 ||
        (r = snd_pcm_ioplug_set_param_minmax(&e->io, SND_PCM_IOPLUG_HW_PERIODS, 2, 64)) < 0)
        return r;
    return 0;
}

SND_PCM_PLUGIN_DEFINE_FUNC(exos)
{
    snd_config_iterator_t i, next;
    Exos *e;
    int   r;

    (void)root;
    snd_config_for_each(i, next, conf) {
        snd_config_t *n = snd_config_iterator_entry(i);
        const char   *id;

        if (snd_config_get_id(n, &id) < 0) continue;
        if (!strcmp(id, "comment") || !strcmp(id, "type") || !strcmp(id, "hint")) continue;
        SNDERR("exos: campo sconosciuto %s", id);
        return -EINVAL;
    }
    if (stream != SND_PCM_STREAM_PLAYBACK) {
        SNDERR("exos: nessun driver di EX-OS registra ancora");
        return -ENOTSUP;
    }
    e = calloc(1, sizeof(*e));
    if (e == NULL) return -ENOMEM;
    e->pid = ipc_lookup(AUDIO_SERVIZIO);
    if (e->pid <= 0) {
        SNDERR("exos: il servizio '%s' non c'e' (nessun driver audio acceso)", AUDIO_SERVIZIO);
        free(e);
        return -ENODEV;
    }
    e->evento = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (e->evento < 0) { r = -errno; free(e); return r; }
    e->io.version      = SND_PCM_IOPLUG_VERSION;
    e->io.name         = "EX-OS mixer";
    e->io.callback     = &exos_cb;
    e->io.private_data = e;
    e->io.poll_fd      = e->evento;
    e->io.poll_events  = POLLIN;
    e->io.mmap_rw      = 0;
    e->io.flags        = SND_PCM_IOPLUG_FLAG_BOUNDARY_WA;
    if ((r = snd_pcm_ioplug_create(&e->io, name, stream, mode)) < 0) {
        close(e->evento);
        free(e);
        return r;
    }
    if ((r = vincoli(e)) < 0) {
        snd_pcm_ioplug_delete(&e->io);
        return r;
    }
    e->vivo = 1;
    if (pthread_create(&e->filo, NULL, sveglia, e) != 0) {
        e->vivo = 0;
        snd_pcm_ioplug_delete(&e->io);
        return -EAGAIN;
    }
    e->avviato = 1;
    *pcmp = e->io.pcm;
    return 0;
}

SND_PCM_PLUGIN_SYMBOL(exos);
