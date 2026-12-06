/* =============================================================================
 * lib/rete.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Stato della catena di rete e istruzioni per accenderla. Il perché sta
 * in lib/include/rete.h.
 * ============================================================================= */

#include "libc.h"
#include "rete.h"
#include "pci_proto.h"
#include "net_proto.h"
#include "ip_proto.h"

/* =============================================================================
 * LA TABELLA DELLE SCHEDE — il perche' sta in lib/include/rete.h
 *
 * ! Solo ASCII nei nomi: chi la stampa usa printf("%-44s"), che conta BYTE e
 * non colonne, e un trattino lungo UTF-8 ne occupa tre — la tabella si sfalsa
 * di due caratteri sulle sole righe che lo contengono, che e' il modo piu'
 * fastidioso di sbagliare un allineamento.
 * ============================================================================= */
static const ReteScheda g_note[] = {
    /* AMD PCnet — e' la scheda predefinita di VirtualBox */
    { 0x1022, 0x2000, "AMD PCnet-PCI II / FAST III (Am79C970/C973)", "/dev/pcnet.drv" },
    { 0x1022, 0x2001, "AMD PCnet-Home",                             "/dev/pcnet.drv" },

    /* Intel e1000 — e' la scheda predefinita di QEMU. I tre numeri sono
     * quelli che /dev/e1000.drv riconosce davvero (g_modelli in
     * drivers/e1000/e1000.c): aggiungerne uno qui senza aggiungerlo la'
     * vuol dire un driver che parte e non trova niente. */
    { 0x8086, 0x100E, "Intel 82540EM (e1000)",                      "/dev/e1000.drv" },
    { 0x8086, 0x100F, "Intel 82545EM (e1000)",                      "/dev/e1000.drv" },
    { 0x8086, 0x10D3, "Intel 82574L (e1000e)",                      "/dev/e1000.drv" },

    /* NVIDIA nForce: l'Ethernet integrata nei chipset MCP. Gli stessi numeri
     * di g_modelli in drivers/nforce/nforce.c. Provata sul ferro solo la
     * prima (MCP73, referto in sonda/mb_oem_000). */
    { 0x10DE, 0x07DC, "NVIDIA nForce MCP73 Ethernet",               "/dev/nforce.drv" },
    { 0x10DE, 0x07DD, "NVIDIA nForce MCP73 Ethernet",               "/dev/nforce.drv" },
    { 0x10DE, 0x07DE, "NVIDIA nForce MCP73 Ethernet",               "/dev/nforce.drv" },
    { 0x10DE, 0x07DF, "NVIDIA nForce MCP73 Ethernet",               "/dev/nforce.drv" },
    { 0x10DE, 0x0760, "NVIDIA nForce MCP77 Ethernet",               "/dev/nforce.drv" },
    { 0x10DE, 0x0AB0, "NVIDIA nForce MCP79 Ethernet",               "/dev/nforce.drv" },
    { 0x10DE, 0x054C, "NVIDIA nForce MCP67 Ethernet",               "/dev/nforce.drv" },

    /* ! LA SiS 900 E' L'UNICA DI QUESTA TABELLA IL CUI DRIVER NON VIENE DA UN
     * DOCUMENTO. SiS non ha mai pubblicato i registri: la mappa e' stata
     * misurata sul driver Windows del portatile con tools/scava.py, cercando
     * le chiamate a WRITE_PORT_ULONG e l'offset sommato alla base prima di
     * ognuna. Le due righe coprono la stessa scheda con i due identificativi
     * che usa: 0900 da sola, 7016 quando il ponte sud la presenta insieme al
     * proprio. */
    { 0x1039, 0x0900, "SiS 900 10/100 (integrata)",                 "/dev/sis900.drv" },
    { 0x1039, 0x7016, "SiS 7016 10/100",                            "/dev/sis900.drv" },

    /* Famiglia NE2000 PCI: schede diverse, stessa programmazione */
    { 0x10EC, 0x8029, "Realtek RTL8029(AS) - NE2000 PCI",           "/dev/ne2k.drv"  },
    /* Le Gigabit PCI di Realtek: gli stessi numeri di g_modelli in
     * drivers/rtl8169/rtl8169.c. Non le 8168/8111 su PCI Express.
     * Provata sul ferro la RTL8169SC (8 ottobre 2026). */
    { 0x10EC, 0x8169, "Realtek RTL8169/8110 Gigabit",               "/dev/rtl8169.drv" },
    { 0x10EC, 0x8167, "Realtek RTL8169SC/8110SC Gigabit",           "/dev/rtl8169.drv" },
    { 0x1186, 0x4300, "D-Link DGE-528T (RTL8169)",                  "/dev/rtl8169.drv" },
    { 0x1259, 0xC107, "Allied Telesyn AT-2500TX (RTL8169)",         "/dev/rtl8169.drv" },
    { 0x16EC, 0x0116, "U.S. Robotics USR997902 (RTL8169)",          "/dev/rtl8169.drv" },
    { 0x1737, 0x1032, "Linksys EG1032 (RTL8169)",                   "/dev/rtl8169.drv" },
    { 0x1050, 0x0940, "Winbond W89C940 - NE2000 PCI",               "/dev/ne2k.drv"  },
    { 0x1106, 0x0926, "VIA VT86C926 Amazon - NE2000 PCI",           "/dev/ne2k.drv"  },
    { 0x8E2E, 0x3000, "KTI ET32P2 - NE2000 PCI",                    "/dev/ne2k.drv"  },

    /* ! LE SCHEDE SENZA FILI NON SONO SCHEDE DI RETE PIU' LENTE, e la
     * differenza va detta qui perche' e' qui che si guarda. Una scheda
     * Ethernet, appena accesa, consegna pacchetti; una wireless prima deve
     * cercare le reti, agganciarsi a una, autenticarsi e scambiare le chiavi
     * — e solo dopo somiglia a una scheda. Percio' un driver wireless non
     * puo' limitarsi a parlare la lingua di net_proto.h: gli servono i
     * comandi in piu' (-showlist, -connect:SSID, -status), che sono gli
     * stessi per TUTTE le schede senza fili.
     *
     * ! E LA BROADCOM E' IL CASO PEGGIORE, non un caso qualunque. Broadcom
     * non ha mai pubblicato i registri di questo chip: il driver libero che
     * esiste su Linux (b43) e' nato decompilando quello di Windows. E
     * soprattutto la scheda NON FA NIENTE senza un firmware proprietario che
     * non si puo' ridistribuire — su Linux lo si estrae dal driver Broadcom
     * con b43-fwcutter. Riconoscerla dagli ID PCI, come si fa qui, e'
     * immediato; farla trasmettere e' un altro paio di maniche, e chi ci
     * prova deve saperlo prima di cominciare, non dopo. */
    { 0x14E4, 0x4318, "Broadcom BCM4318 802.11g (AirForce One 54g)", NULL },

    /* Modelli noti ma senza driver: dirlo per nome evita di far cercare
     * un guasto a chi ha semplicemente una scheda che non gestiamo. */
    { 0x8086, 0x1229, "Intel 82557/8/9 (EtherExpress Pro/100)",     NULL },
    { 0x10EC, 0x8139, "Realtek RTL8139",                            NULL },
    { 0x1011, 0x0019, "DEC 21140 (Tulip)",                          NULL },
    { 0x1AF4, 0x1000, "virtio-net",                                 NULL },
};

#define N_NOTE ((int)(sizeof(g_note) / sizeof(g_note[0])))

const ReteScheda *rete_riconosci(unsigned short venditore,
                                 unsigned short dispositivo)
{
    int i;

    for (i = 0; i < N_NOTE; i++)
        if (g_note[i].venditore == venditore &&
            g_note[i].dispositivo == dispositivo) return &g_note[i];
    return NULL;
}

const ReteScheda *rete_scheda(int i)
{
    if (i < 0 || i >= N_NOTE) return NULL;
    return &g_note[i];
}

int rete_schede_note(void) { return N_NOTE; }

typedef struct {
    const char *nome;       /* che cos'è, per chi legge */
    const char *servizio;   /* nome nel registro IPC, NULL = si controlla altrove */
    const char *comando;    /* come si accende */
} Anello;

static const Anello g_catena[RETE_PASSI] = {
    { "bus PCI",        PCI_SERVIZIO,   "/dev/pci.drv &" },
    { "scheda di rete", NET_SERVIZIO_0, "netdetect -c"   },
    { "stack IP",       IP_SERVIZIO,    "/dev/ip.drv &"  },
    { "indirizzo",      NULL,           "dhcp"           },
};

/* L'ultimo anello non è un servizio: è una CONFIGURAZIONE. Si controlla
 * chiedendo allo stack se ha un indirizzo diverso da zero.
 *
 * ! SI USA UNA SCADENZA BREVE. Questa funzione viene chiamata quando
 * qualcosa già non va, e un ipc_recv senza scadenza trasformerebbe «lo
 * stack è impallato» in «il comando che doveva spiegartelo è impallato
 * anche lui». */
static int indirizzo_configurato(int pid_ip)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    IpStato       s;
    int           i;

    if (pid_ip <= 0) return 0;
    if (ipc_send(pid_ip, IP_MSG_STATO, NULL, 0) < 0) return 0;

    for (i = 0; i < 8; i++) {
        if (ipc_recv_timeout(&meta, buf, sizeof(buf), 1000) < 0) return 0;
        if ((int)meta.sender_pid != pid_ip) continue;
        if (meta.tipo != IP_MSG_STATO_R) continue;
        if (meta.len < IP_STATO_MIN) return 0;

        IP_STATO_COPIA(&s, buf, meta.len);
        return (s.cfg.ip[0] | s.cfg.ip[1] | s.cfg.ip[2] | s.cfg.ip[3]) != 0;
    }
    return 0;
}

/* Riempie `fatto[]` con lo stato di ogni anello. */
static void esamina(int *fatto)
{
    int pid_ip = 0, i;

    for (i = 0; i < RETE_PASSI; i++) fatto[i] = 0;

    for (i = 0; i < RETE_PASSI; i++) {
        if (g_catena[i].servizio == NULL) continue;
        if (ipc_lookup(g_catena[i].servizio) > 0) {
            fatto[i] = 1;
            if (i == RETE_PASSO_STACK) pid_ip = ipc_lookup(IP_SERVIZIO);
        }
    }

    if (fatto[RETE_PASSO_STACK])
        fatto[RETE_PASSO_INDIRIZZO] = indirizzo_configurato(pid_ip);
}

int rete_primo_mancante(void)
{
    int fatto[RETE_PASSI], i;

    esamina(fatto);
    for (i = 0; i < RETE_PASSI; i++) if (!fatto[i]) return i;
    return RETE_PASSI;
}

void rete_istruzioni(void)
{
    int fatto[RETE_PASSI], i, primo = RETE_PASSI;

    esamina(fatto);
    for (i = 0; i < RETE_PASSI; i++) if (!fatto[i]) { primo = i; break; }

    if (primo == RETE_PASSI) {
        printf("La rete e' pronta: bus, scheda, stack e indirizzo ci sono.\n");
        printf("`ipcfg` mostra la configurazione, `ipcfg -r` la tabella ARP.\n");
        return;
    }

    printf("\nStato della catena di rete:\n\n");
    for (i = 0; i < RETE_PASSI; i++) {
        printf("  %-8s %-16s %s\n",
               fatto[i] ? "[ok]" : "[manca]",
               g_catena[i].nome,
               g_catena[i].comando);
    }

    /* ! SI INDICA UN PASSO SOLO. Elencare tutti i comandi mancanti
     * sembra piu' utile e non lo e': ognuno serve al successivo, quindi
     * lanciarli tutti insieme fa fallire quelli dopo il primo per un
     * motivo diverso da quello vero, e chi legge insegue l'errore
     * sbagliato. */
    printf("\nIl prossimo passo e':\n\n    %s\n\n", g_catena[primo].comando);

    if (primo == RETE_PASSO_SCHEDA) {
        printf("Se `netdetect -c` non trova niente, `netdetect` da solo\n");
        printf("elenca le schede viste e dice quale driver servirebbe.\n\n");
    }
    if (primo == RETE_PASSO_INDIRIZZO) {
        printf("Senza un server DHCP l'indirizzo si mette a mano:\n");
        printf("    ipcfg -a 192.168.1.10 -m 255.255.255.0 -g 192.168.1.1\n\n");
    }
}

/* =============================================================================
 * ! SI ASPETTA UN POCO, E NON E' UNA CORTESIA
 *
 * Un servizio lanciato con '&' esiste come processo molto prima di essere
 * REGISTRATO: deve trovare l'hardware, inizializzarlo e solo allora
 * chiamare ipc_register(). Fra i due momenti passano decine di
 * millisecondi.
 *
 * Chi scrive uno script — un autoexec, per esempio — lancia il servizio e
 * usa il comando successivo subito dopo. Senza questa attesa quel comando
 * trova il registro vuoto e stampa le istruzioni per accendere una cosa
 * che si sta gia' accendendo. E' esattamente quello che e' successo alla
 * prima prova di /boot/autoexec.sh: `dhcp` falliva perche' `/dev/ip.drv &`
 * era partito due righe sopra.
 *
 * Due secondi sono un compromesso: abbastanza perche' un servizio che sta
 * partendo faccia in tempo, abbastanza poco da non far sembrare bloccato
 * un comando su una macchina dove quel servizio non c'e' proprio.
 * ============================================================================= */
#define ATTESA_SERVIZIO_MS  2000
#define PASSO_MS             100

int rete_richiedi(const char *servizio)
{
    int pid, trascorso;

    for (trascorso = 0; ; trascorso += PASSO_MS) {
        pid = ipc_lookup(servizio);
        if (pid > 0) return pid;
        if (trascorso >= ATTESA_SERVIZIO_MS) break;
        usleep(PASSO_MS * 1000);
    }

    printf("Il servizio '%s' non e' attivo.\n", servizio);
    rete_istruzioni();
    return pid;
}
