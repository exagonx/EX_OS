/* tools/prove/mixmorto.c - a program that plays and dies (D20b mixer test):
 * opens the "audio" service at 11025 Hz stereo 8 bit, plays a 1700 Hz tone
 * for argv[1] seconds (2 if not given), then _exit without AUDIO_MSG_CHIUDI, as a program that crashed.
 * The driver must drop it (tools/prova_mixer.sh). */
#include "libc.h"
#include "../../drivers/audio/audio_proto.h"

static const signed char seno[16] = { 0, 38, 71, 92, 100, 92, 71, 38, 0, -38, -71, -92, -100, -92, -71, -38 };

int main(int argc, char **argv)
{
    AudioFormato  f = { 11025, 2, 8 };
    AudioEsito    e;
    ShmZona       z;
    IpcMessage    m;
    unsigned char buf[IPC_MSG_MAX_DATA];
    AudioAnello  *a;
    unsigned char *d;
    unsigned int  fase = 0, passo = (1700u * 16u * 65536u) / 11025u, fine;
    int           pid = ipc_lookup(AUDIO_SERVIZIO), partito = 0;

    if (pid <= 0) { printf("mixmorto: nessun servizio audio\n"); return 1; }
    ipc_send((unsigned int)pid, AUDIO_MSG_APRI, &f, sizeof(f));
    if (ipc_recv_timeout(&m, buf, sizeof(buf), 2000) < 0 || m.tipo != AUDIO_MSG_ESITO) return 1;
    memcpy(&e, buf, sizeof(e));
    if (e.esito) { printf("mixmorto: esito %d\n", e.esito); return 1; }
    printf("mixmorto: zona %s, %u Hz %u bit %u canali\n", e.zona, e.formato.rate, e.formato.bit, e.formato.canali);
    memset(&z, 0, sizeof(z));
    strcpy(z.nome, e.zona); z.byte = e.zona_byte;
    if (shm_apri(&z) < 0) { printf("mixmorto: zona non aperta\n"); return 1; }
    a = (AudioAnello *)z.virt; d = (unsigned char *)z.virt + a->dati_off;
    fine = uptime_ms() + (argc > 1 ? (unsigned int)atoi(argv[1]) * 1000u : 2000u);
    while (uptime_ms() < fine) {
        while (AUDIO_LIBERO(a) >= 2 && AUDIO_PIENO(a) < 11025u) {
            unsigned int i = a->scritto & (a->byte - 1);
            unsigned char v = (unsigned char)(128 + seno[(fase >> 16) & 15] * 5 / 10);

            d[i] = v; d[(i + 1) & (a->byte - 1)] = v;
            fase += passo;
            a->scritto += 2;
        }
        if (!partito) { ipc_send((unsigned int)pid, AUDIO_MSG_VIA, 0, 0); partito = 1; }
        usleep(20000);
    }
    printf("mixmorto: esco senza chiudere\n");
    _exit(0);
}
