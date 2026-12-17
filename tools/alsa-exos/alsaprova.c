/* =============================================================================
 * tools/alsa-exos/alsaprova.c - ALSA through EX-OS's mixer (D58)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Three tones one after another, each a different way in, as the JDK's
 * libjsound and other ports do it; tools/alsa-exos/prova.sh hears them in
 * QEMU's output:
 *   1000 Hz 2.5 s  "default", S16_LE stereo 44100, blocking writei, drain
 *    440 Hz 2.0 s  "exos" itself, U8 mono 22050, hw_params by hand
 *   1700 Hz 2.0 s  "default", FLOAT_LE mono 48000 (plug converts),
 *                  non-blocking with poll() on the PCM's descriptors
 * then: capture refused, snd_pcm_delay/avail sane, close and reopen.
 * Lines "AL ok ..." / "AL MALE ...", "AL FINE n MALE" at the end.
 * alsaprova N: only tone N (1, 2, 3).
 * ============================================================================= */
#include <alsa/asoundlib.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int male;

static void esito(int ok, const char *cosa, const char *piu)
{
    printf("AL %s %s%s%s\n", ok ? "ok" : "MALE", cosa, piu ? ": " : "", piu ? piu : "");
    fflush(stdout);
    if (!ok) male++;
}

static double ora(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* 1: "default", S16 stereo 44100, snd_pcm_set_params, blocking */
static void prova_bloccante(void)
{
    snd_pcm_t *p;
    int        r, rate = 44100, n = rate * 5 / 2, fatti = 0;
    short      buf[2 * 1024];
    double     t0;
    char       s[96];

    r = snd_pcm_open(&p, "default", SND_PCM_STREAM_PLAYBACK, 0);
    esito(r == 0, "apro default", r ? snd_strerror(r) : NULL);
    if (r) return;
    r = snd_pcm_set_params(p, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, rate, 1, 200000);
    esito(r == 0, "default S16_LE 2 canali 44100", r ? snd_strerror(r) : NULL);
    if (r) { snd_pcm_close(p); return; }
    t0 = ora();
    while (fatti < n) {
        int k = n - fatti > 1024 ? 1024 : n - fatti, i;
        for (i = 0; i < k; i++)
            buf[2 * i] = buf[2 * i + 1] = (short)(14000 * sin(2 * M_PI * 1000.0 * (fatti + i) / rate));
        r = snd_pcm_writei(p, buf, k);
        if (r == -EPIPE) { snd_pcm_prepare(p); continue; }
        if (r < 0) { esito(0, "writei", snd_strerror(r)); break; }
        fatti += r;
    }
    snd_pcm_drain(p);
    snprintf(s, sizeof s, "%.2f s per 2.50 s di suono", ora() - t0);
    /* blocking writes paced by the card: not faster than the sound */
    esito(ora() - t0 > 2.2 && ora() - t0 < 4.0, "writei bloccante al passo della scheda", s);
    snd_pcm_close(p);
}

/* 2: "exos" by hand, U8 mono 22050 */
static void prova_u8(void)
{
    snd_pcm_t           *p;
    snd_pcm_hw_params_t *hw;
    unsigned int         rate = 22050;
    snd_pcm_uframes_t    per = 512, buf = 4096;
    unsigned char        b[512];
    int                  r, fatti = 0, n = 22050 * 2;
    snd_pcm_sframes_t    d;

    r = snd_pcm_open(&p, "exos", SND_PCM_STREAM_PLAYBACK, 0);
    esito(r == 0, "apro exos", r ? snd_strerror(r) : NULL);
    if (r) return;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_hw_params_any(p, hw);
    r = snd_pcm_hw_params_set_access(p, hw, SND_PCM_ACCESS_RW_INTERLEAVED);
    if (!r) r = snd_pcm_hw_params_set_format(p, hw, SND_PCM_FORMAT_U8);
    if (!r) r = snd_pcm_hw_params_set_channels(p, hw, 1);
    if (!r) r = snd_pcm_hw_params_set_rate_near(p, hw, &rate, 0);
    if (!r) r = snd_pcm_hw_params_set_period_size_near(p, hw, &per, 0);
    if (!r) r = snd_pcm_hw_params_set_buffer_size_near(p, hw, &buf);
    if (!r) r = snd_pcm_hw_params(p, hw);
    esito(r == 0 && rate == 22050, "exos U8 mono 22050", r ? snd_strerror(r) : NULL);
    if (r) { snd_pcm_close(p); return; }
    /* FLOAT is not ours: only plug converts */
    snd_pcm_hw_params_any(p, hw);
    esito(snd_pcm_hw_params_test_format(p, hw, SND_PCM_FORMAT_FLOAT_LE) != 0, "exos rifiuta FLOAT_LE", NULL);
    while (fatti < n) {
        int i, k = n - fatti > 512 ? 512 : n - fatti;
        for (i = 0; i < k; i++) b[i] = (unsigned char)(128 + 55 * sin(2 * M_PI * 440.0 * (fatti + i) / rate));
        r = snd_pcm_writei(p, b, k);
        if (r == -EPIPE) { snd_pcm_prepare(p); continue; }
        if (r < 0) { esito(0, "writei U8", snd_strerror(r)); break; }
        fatti += r;
        if (fatti > 11025 && fatti <= 11025 + 512) {
            r = snd_pcm_delay(p, &d);
            esito(r == 0 && d > 0 && d <= (snd_pcm_sframes_t)buf + 16384, "snd_pcm_delay", NULL);
        }
    }
    snd_pcm_drain(p);
    snd_pcm_close(p);
}

/* set_params said no: the same steps one by one, the first that fails and
 * what the device offers at that point */
static void diagnosi(snd_pcm_t *p, snd_pcm_format_t fmt, unsigned int canali, unsigned int rate,
                     unsigned int us)
{
    snd_pcm_hw_params_t *hw;
    snd_output_t        *out;
    unsigned int         t = us, pt = us / 4;
    int                  r, passo = 0;

    snd_output_stdio_attach(&out, stdout, 0);
    snd_pcm_hw_params_alloca(&hw);
    r = snd_pcm_hw_params_any(p, hw);
    if (!r) { passo = 1; r = snd_pcm_hw_params_set_access(p, hw, SND_PCM_ACCESS_RW_INTERLEAVED); }
    if (!r) { passo = 2; r = snd_pcm_hw_params_set_format(p, hw, fmt); }
    if (!r) { passo = 3; r = snd_pcm_hw_params_set_channels(p, hw, canali); }
    if (!r) { passo = 4; r = snd_pcm_hw_params_set_rate(p, hw, rate, 0); }
    if (!r) { passo = 5; r = snd_pcm_hw_params_set_buffer_time_near(p, hw, &t, 0); }
    if (!r) { passo = 6; r = snd_pcm_hw_params_set_period_time_near(p, hw, &pt, 0); }
    if (!r) { passo = 7; r = snd_pcm_hw_params(p, hw); }
    printf("AL diagnosi: passo %d (0 any, 1 access, 2 format, 3 channels, 4 rate, 5 buffer %u us, "
           "6 period %u us, 7 hw_params): %s\n", passo, t, pt, r ? snd_strerror(r) : "ok");
    snd_pcm_hw_params_dump(hw, out);
    snd_pcm_dump(p, out);
    snd_output_close(out);
    fflush(stdout);
}

/* 3: "default" FLOAT mono 48000, non-blocking with poll */
static void prova_poll(void)
{
    snd_pcm_t     *p;
    struct pollfd *pf;
    int            r, n = 48000 * 2, fatti = 0, giri = 0, quanti, invano = 0;
    float          b[960];
    char           s[64];

    r = snd_pcm_open(&p, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
    esito(r == 0, "apro default non bloccante", r ? snd_strerror(r) : NULL);
    if (r) return;
    r = snd_pcm_set_params(p, SND_PCM_FORMAT_FLOAT_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, 48000, 1, 100000);
    esito(r == 0, "default FLOAT_LE mono 48000", r ? snd_strerror(r) : NULL);
    if (r) { diagnosi(p, SND_PCM_FORMAT_FLOAT_LE, 1, 48000, 100000); snd_pcm_close(p); return; }
    quanti = snd_pcm_poll_descriptors_count(p);
    pf = calloc((size_t)(quanti > 0 ? quanti : 1), sizeof *pf);
    snd_pcm_poll_descriptors(p, pf, (unsigned int)quanti);
    while (fatti < n) {
        unsigned short rev = 0;
        int i, k;
        snd_pcm_sframes_t av = snd_pcm_avail_update(p);
        if (av == -EPIPE) { snd_pcm_prepare(p); continue; }
        if (av <= 0) {
            r = poll(pf, (nfds_t)quanti, 2000);
            if (r <= 0) { esito(0, "poll", r ? "errore" : "2 s senza spazio"); break; }
            snd_pcm_poll_descriptors_revents(p, pf, (unsigned int)quanti, &rev);
            giri++;
            continue;
        }
        k = av > 960 ? 960 : (int)av;
        if (k > n - fatti) k = n - fatti;
        for (i = 0; i < k; i++) b[i] = (float)(0.45 * sin(2 * M_PI * 1700.0 * (fatti + i) / 48000.0));
        r = snd_pcm_writei(p, b, k);
        if (r == -EAGAIN) {
            /* avail said there was room: a writei that never takes it is a
             * spin, not a wait */
            if (++invano > 1000) { esito(0, "writei non bloccante", "-EAGAIN 1000 volte con avail > 0"); break; }
            continue;
        }
        invano = 0;
        if (r == -EPIPE) { snd_pcm_prepare(p); continue; }
        if (r < 0) { esito(0, "writei non bloccante", snd_strerror(r)); break; }
        fatti += r;
    }
    snprintf(s, sizeof s, "%d attese", giri);
    esito(fatti >= n && giri > 5, "poll() sveglia quando c'e' spazio", s);
    snd_pcm_nonblock(p, 0);
    snd_pcm_drain(p);
    snd_pcm_close(p);
    free(pf);
}

int main(int argc, char **argv)
{
    snd_pcm_t *p;
    int        r, sola = argc > 1 ? atoi(argv[1]) : 0;    /* 1, 2 or 3: that one only */

    printf("AL libasound %s\n", snd_asoundlib_version());
    if (!sola || sola == 1) prova_bloccante();
    if (!sola || sola == 2) prova_u8();
    if (!sola || sola == 3) prova_poll();
    if (sola) { printf("AL FINE %d MALE\n", male); return male != 0; }
    r = snd_pcm_open(&p, "exos", SND_PCM_STREAM_CAPTURE, 0);
    esito(r < 0, "exos non registra (nessun driver registra)", r < 0 ? snd_strerror(r) : NULL);
    if (r == 0) snd_pcm_close(p);
    r = snd_pcm_open(&p, "default", SND_PCM_STREAM_PLAYBACK, 0);
    esito(r == 0, "riapro default dopo le chiusure", r ? snd_strerror(r) : NULL);
    if (r == 0) snd_pcm_close(p);
    printf("AL FINE %d MALE\n", male);
    return male != 0;
}
