/* =============================================================================
 * lib/extls/extls.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * I pezzi che TLS 1.3 chiede e che non stanno da nessun'altra parte
 *
 * Qui dentro, per adesso, tre cose:
 *
 *     HMAC-SHA256      l'impronta con una chiave: il mattone del resto
 *     HKDF             da un segreto a tutte le chiavi che servono
 *     RSA-PSS          la firma che TLS 1.3 vuole AL POSTO di PKCS#1 v1.5
 *
 * L'handshake e il record verranno dopo, e staranno accanto a questi.
 *
 * -----------------------------------------------------------------------------
 * ! PERCHE' RSA-PSS SE PKCS#1 v1.5 GIA' C'E'
 *
 * Non e' un doppione: TLS 1.3 ha TOLTO PKCS#1 v1.5 dalla CertificateVerify.
 * Restano due usi diversi e tutt'e due necessari — i certificati sono firmati
 * quasi sempre in v1.5 (e quello sta in lib/excert), mentre la firma che il
 * server fa sul dialogo in corso e' PSS. Un TLS che sa fare solo v1.5 non
 * completa nessun handshake 1.3.
 *
 * ! E PSS SI VERIFICA RICOSTRUENDO, come v1.5: si rifa' il valore atteso e si
 * confronta. La differenza e' che PSS porta un sale casuale, quindi non si puo'
 * ricostruire la busta intera — si ricostruisce l'IMPRONTA FINALE, che dal
 * sale dipende, e si confronta quella.
 *
 * -----------------------------------------------------------------------------
 * ! L'IMPRONTA LA METTE CHI CHIAMA, come in lib/excert. Dentro EX-OS e' la
 * libc; nella prova sull'host e' OpenSSL. Una seconda copia di SHA-256 e' cio'
 * che questo progetto ha imparato a temere di piu'.
 * ============================================================================= */

#ifndef EXTLS_H
#define EXTLS_H

#include "excert.h"

#ifdef __cplusplus
extern "C" {
#endif

void sha256(const void *dati, __SIZE_TYPE__ len, unsigned char out[32]);   /* size_t, come in libc.h */

#define EXTLS_IMPRONTA  32       /* SHA-256 */
#define EXTLS_BLOCCO    64       /* il blocco di SHA-256, per HMAC */

/* --- HMAC-SHA256 -----------------------------------------------------------
 *
 * ! LA CHIAVE PIU' LUNGA DEL BLOCCO SI ACCORCIA CON L'IMPRONTA, e non e' un
 * dettaglio: senza, due chiavi diverse ma lunghe darebbero risultati diversi
 * da quelli di chiunque altro, e l'handshake fallirebbe senza dire perche'. */
void extls_hmac(const unsigned char *chiave, unsigned int chiave_n,
                const unsigned char *dati, unsigned int dati_n,
                unsigned char out[EXTLS_IMPRONTA]);

/* --- HKDF (RFC 5869) --------------------------------------------------------
 *
 * `extract` concentra un segreto qualunque in una chiave; `expand` ne tira
 * fuori quanti byte servono, con un'etichetta che li rende diversi fra loro.
 *
 * ! IL SALE PUO' ESSERE VUOTO, e allora vale un blocco di zeri: e' la regola
 * della RFC, ed e' proprio il caso di TLS 1.3 al primo passo del key schedule.
 */
void extls_hkdf_extract(const unsigned char *sale, unsigned int sale_n,
                        const unsigned char *ikm, unsigned int ikm_n,
                        unsigned char prk[EXTLS_IMPRONTA]);

/* Rende 0, o -1 se si chiedono piu' di 255 blocchi (il tetto della RFC). */
int extls_hkdf_expand(const unsigned char prk[EXTLS_IMPRONTA],
                      const unsigned char *info, unsigned int info_n,
                      unsigned char *out, unsigned int out_n);

/* HKDF-Expand-Label di TLS 1.3: l'etichetta e' «tls13 » + nome, e la
 * struttura la impacchetta questa funzione — sbagliarne un byte vuol dire
 * chiavi diverse da quelle del server, cioe' un handshake che finisce con un
 * «bad record mac» e nessuna idea del perche'. */
int extls_expand_label(const unsigned char segreto[EXTLS_IMPRONTA],
                       const char *etichetta,
                       const unsigned char *contesto, unsigned int contesto_n,
                       unsigned char *out, unsigned int out_n);

/* --- RSA-PSS ----------------------------------------------------------------
 *
 * Verifica `firma` sul messaggio di cui `impronta` e' lo SHA-256, con la
 * chiave pubblica (`modulo`, `esponente`) in byte, ordine di rete.
 *
 * `sale_atteso` e' quanti byte di sale pretendere: in TLS 1.3 e' 32, cioe'
 * quanto l'impronta. Passando -1 si accetta il sale che c'e'.
 *
 * Rende 0 se la firma e' buona, -1 altrimenti — e -1 vuol dire «non mi fido»,
 * non «riprova». */
int extls_rsa_pss_verifica(const unsigned char *modulo, unsigned int modulo_n,
                           const unsigned char *esponente, unsigned int esp_n,
                           const unsigned char impronta[EXTLS_IMPRONTA],
                           const unsigned char *firma, unsigned int firma_n,
                           int sale_atteso);

/* =============================================================================
 * IL CLIENTE TLS 1.3
 *
 * ! UNA SOLA STRADA, E SCELTA APPOSTA. TLS 1.3 permette una decina di
 * combinazioni; qui se ne parla UNA:
 *
 *     scambio di chiavi   X25519
 *     cifrario            TLS_CHACHA20_POLY1305_SHA256
 *     firma del server    RSA-PSS con SHA-256, ECDSA su P-256 e P-384
 *
 * Non e' poverta': e' il fatto che ognuna delle altre combinazioni sarebbe
 * un'altra implementazione da provare, e una crittografia provata a meta' e'
 * peggio di una che non c'e' — perche' la barra scrive `https://` lo stesso.
 * Questi tre pezzi EX-OS li ha gia' e sono gia' provati contro OpenSSL:
 * X25519, ChaCha20 e Poly1305 stanno in lib/excrypt dai tempi di sshd.
 *
 * ! QUESTO PARAGRAFO DICEVA UNA COSA FALSA DA SETTIMANE, e si tiene la
 * correzione invece di cancellarlo. Diceva: «un sito che offre SOLO
 * certificati ECDSA non si apre: la verifica della catena vuole RSA e la P-256
 * non c'e'». Era vero quando e' stato scritto; dal 25 agosto 2026 lib/excert
 * verifica ECDSA su P-256 e P-384, e il client annuncia le due firme
 * corrispondenti — sta scritto venti righe piu' in basso, dentro il codice.
 * Chi leggeva l'intestazione e chi leggeva il codice ottenevano due risposte
 * diverse, e l'intestazione e' quella che si legge per prima.
 *
 * ! IL PREZZO VERO, OGGI: la catena si verifica con RSA PKCS#1 v1.5
 * (SHA-256/384/512) e con ECDSA su P-256 e P-384. Fuori restano le curve piu'
 * grandi, Ed25519, e RSA-PSS DENTRO i certificati — che e' un'altra cosa dal
 * PSS della CertificateVerify, quello c'e'.
 *
 * ! E LA VERIFICA NON E' OPZIONALE. Senza magazzino di CA la stretta di mano
 * fallisce: non c'e' un modo di dire «cifra e fidati». Cifrare con chiunque
 * risponda vuol dire cifrare con chi sta in mezzo, e in quel caso il lucchetto
 * mente a chi lo guarda.
 * ============================================================================= */

/* Il trasporto sotto: TCP, e nient'altro che questo cliente debba sapere.
 * `leggi` rende i byte letti, 0 se l'altro ha chiuso, <0 per errore. */
typedef struct {
    void *stato;
    int (*leggi)(void *stato, unsigned char *dst, unsigned int max,
                 unsigned int ms);
    int (*scrivi)(void *stato, const unsigned char *src, unsigned int n);
} ExTlsSotto;

#define EXTLS_OK                 0
#define EXTLS_ERR_RETE          -1   /* la connessione e' caduta */
#define EXTLS_ERR_PROTOCOLLO    -2   /* byte che non stanno in TLS 1.3 */
#define EXTLS_ERR_VERSIONE      -3   /* l'altro non parla 1.3 */
#define EXTLS_ERR_CIFRARIO      -4   /* non ha scelto il nostro */
#define EXTLS_ERR_CERTIFICATO   -5   /* catena non valida */
#define EXTLS_ERR_NOME          -6   /* certificato di un altro sito */
#define EXTLS_ERR_FIRMA         -7   /* CertificateVerify sbagliata */
#define EXTLS_ERR_FINISHED      -8   /* le chiavi non coincidono */
#define EXTLS_ERR_ALLERTA       -9   /* l'altro ha detto di no */
#define EXTLS_ERR_SPAZIO       -10   /* un messaggio piu' grande dei buffer */
#define EXTLS_ERR_HRR          -11   /* HelloRetryRequest: non gestito */
#define EXTLS_ERR_USO          -12   /* argomenti mancanti */

/* Quanti byte occupa una connessione. Chi chiama alloca: qui dentro non si
 * chiama malloc, cosi' la stessa libreria gira dentro EX-OS e sull'host. */
unsigned int extls_misura(void);

/* La stretta di mano. `t` e' `extls_misura()` byte azzerati o no, non importa.
 * `adesso` e' l'ora in «AAAAMMGGhhmmssZ», per le date dei certificati.
 * `casuale` riempie di byte imprevedibili — dentro EX-OS e' getrandom().
 *
 * Rende EXTLS_OK o uno dei codici qui sopra. */
int extls_stretta(void *t, const ExTlsSotto *sotto, const char *host,
                  const ExMagazzino *magazzino, const char *adesso,
                  void (*casuale)(unsigned char *, unsigned int));

/* =============================================================================
 * LA RIPRESA E IL CERTIFICATO GIA' VISTO (22 ottobre 2026, FTPS)
 *
 * L'utente: il server FTP vero non ha un certificato di una CA, e vsftpd -
 * di serie, require_ssl_reuse=YES - vuole che la connessione dei dati
 * RIPRENDA la sessione TLS dei comandi. Due cose che il cliente non faceva.
 *
 * ! LA RIPRESA E' QUELLA DI TLS 1.3 (RFC 8446, 2.2 e 4.6.1): dopo la stretta
 * il server manda uno o piu' NewSessionTicket; da ognuno, col segreto di
 * ripresa di QUESTA connessione, viene una chiave condivisa (PSK). La
 * prossima stretta la offre (pre_shared_key, psk_dhe_ke: con lo scambio
 * X25519 lo stesso, cioe' sempre con segretezza in avanti) e un server che
 * la accetta non manda certificato ne' firma: chi ha la chiave e' lo stesso
 * server di prima, gia' verificato. Un server che non la accetta fa la
 * stretta intera, e si verifica tutto come sempre.
 *
 * ! IL CERTIFICATO GIA' VISTO NON E' «CIFRA E FIDATI». E' l'impronta SHA-256
 * di UN certificato che la persona ha guardato e accettato (come la chiave
 * di un server ssh): se il server presenta proprio quello, catena e nome non
 * si chiedono; la FIRMA della stretta si verifica lo stesso, quindi chi non
 * ha la chiave privata di quel certificato non passa. Un certificato diverso
 * - anche di un attaccante con una CA vera - non c'entra con l'impronta, e
 * si verifica come sempre. La decisione e il file stanno in chi ospita
 * (exhttp): qui dentro c'e' solo il confronto.
 * ============================================================================= */
#define EXTLS_BIGLIETTO_MAX  1024
#define EXTLS_BIGLIETTI_N       4    /* quanti se ne tengono per connessione */

typedef struct {
    unsigned char psk[EXTLS_IMPRONTA];
    unsigned char biglietto[EXTLS_BIGLIETTO_MAX];
    unsigned int  biglietto_n;
    unsigned int  eta_aggiunta;      /* ticket_age_add */
    unsigned int  durata_s;          /* ticket_lifetime */
} ExTlsSessione;

typedef struct {
    const unsigned char *fidata;     /* EXTLS_IMPRONTA byte, o 0 */
    const ExTlsSessione *riprendi;   /* un biglietto da offrire, o 0 */
    unsigned int         eta_ms;     /* da quanto c'e' quel biglietto */
    /* ALPN: 0 = "http/1.1" (il browser), "" = nessuno, o il protocollo, o
     * un elenco in ordine di preferenza ("h2,http/1.1": extls_alpn_scelto).
     * ! vsftpd 3.0.5 RIFIUTA (allarme 120) un ALPN che non sia "ftp": con
     * http/1.1 l'FTPS di casa non si apriva nemmeno. */
    const char          *alpn;
} ExTlsOpzioni;

/* extls_stretta con le opzioni (o = 0 e' extls_stretta). */
int extls_stretta_con(void *t, const ExTlsSotto *sotto, const char *host,
                      const ExMagazzino *magazzino, const char *adesso,
                      void (*casuale)(unsigned char *, unsigned int),
                      const ExTlsOpzioni *o);

/* Il piu' vecchio dei biglietti arrivati e non ancora presi: 1 se ce n'era
 * uno (e da adesso e' di chi l'ha preso), 0 se no. I biglietti arrivano
 * leggendo (extls_leggi), in mezzo ai dati. */
int extls_biglietto_prendi(void *t, ExTlsSessione *s);

/* 1 se la stretta appena fatta e' una ripresa. */
int extls_ripresa(void *t);

/* The protocol the server chose with ALPN, after the handshake: "h2",
 * "http/1.1", "ftp", or "" when it chose none (25 November 2026, BROWSER002
 * P4). Always one of those offered in ExTlsOpzioni.alpn, which may be a
 * comma-separated list in order of preference ("h2,http/1.1"). */
const char *extls_alpn_scelto(const void *t);

/* L'impronta SHA-256 del certificato del sito (il DER intero), dopo una
 * stretta riuscita o rifiutata per il certificato. 0 se c'e', -1 se no
 * (! diceva "1 se c'e'": il codice rende 0, e telnet ci e' cascato). */
int extls_impronta_sito(void *t, unsigned char out[EXTLS_IMPRONTA]);

/* =============================================================================
 * A CHE PUNTO E' LA STRETTA
 *
 * ! LA STRETTA E' LUNGA, E CHI ASPETTA NON SA PERCHE'. Su una macchina lenta
 * sono secondi: una chiave effimera da calcolare, una catena di certificati da
 * verificare, una firma. Chi guarda vede una finestra ferma e non ha modo di
 * sapere se stia lavorando o se sia morta.
 *
 * ! IL GANCIO SI CHIAMA FRA UN PASSO E L'ALTRO, non dentro: qui si dice DOVE
 * si e' arrivati, e chi ospita ne fa quel che vuole — una riga di stato, un
 * ridisegno, o niente. Rendendo 0 ANNULLA: la stretta si ferma con
 * EXTLS_ERR_RETE, che e' la verita' piu' vicina — la connessione non si e'
 * stabilita.
 *
 * ! E NON RENDE LA STRETTA INTERROMPIBILE DENTRO UN CONTO. Un x25519 o una
 * verifica di firma sono un blocco solo: fra un passo e l'altro si respira,
 * dentro no.
 *
 * ! I TEMPI ADESSO SONO MISURATI, e questo gancio e' lo strumento che li ha
 * misurati: `scarica -tempi <url>` stampa i millisecondi fra un passo e
 * l'altro, e fra due passi non c'e' che il lavoro di quel passo. L'8 settembre
 * 2026, dentro QEMU (la macchina delle prove):
 *
 *     x25519, il segreto condiviso                      30 ms
 *     CertificateVerify, RSA-PSS                     20-30 ms
 *     CertificateVerify, ECDSA P-256               130-150 ms
 *     la CATENA, 3 anelli RSA (www.gnu.org)       150-170 ms
 *     la CATENA, 4 anelli ECDSA (example.com)     830-870 ms
 *
 * Tre strette su example.com, due su www.gnu.org: le righe di CONTO non
 * ballano — x25519 rende 30 ms ogni volta, la catena di example.com 830-870. Quelle che ballano sono le
 * righe che aspettano la rete, e infatti non sono queste.
 *
 * ! IL NUMERO CHE STAVA SCRITTO QUI ERA 150 ms, E NON ERA STATO MISURATO.
 * Sbagliava di sei volte, e sbagliava soprattutto BERSAGLIO: guardava una
 * firma sola, mentre il blocco che tiene ferma la finestra e' la catena.
 *
 * ! E LA CATENA NON ERA UN BLOCCO SOLO: adesso e' spezzata. Il gancio arriva
 * fino a excert_catena_valida (ExCertPasso, in excert.h) e viene chiamato una
 * volta per anello — EXTLS_P_ANELLO qui sotto. Non e' entrata una riga in
 * excurva ne' in exbig: e' un parametro in piu' a una funzione che gli anelli
 * li scorreva gia' in un ciclo.
 *
 * Rimisurato lo stesso giorno, sulla stessa catena di quattro anelli ECDSA
 * (i tempi sono quelli fra una chiamata del gancio e la successiva):
 *
 *     prima              un blocco solo               830-870 ms
 *     dopo   anello 0    la foglia, chiave P-256      130-140 ms
 *            anello 1    un intermedio, P-384         330-350 ms
 *            anello 2    un intermedio, P-384         340-350 ms
 *            la radice   cercata nel magazzino, RSA        30 ms
 *
 * Il pezzo piu' lungo passa da 850 a 350 ms, ed e' UNA firma P-384: il numero
 * che prima si sapeva solo per differenza, adesso misurato — e la stima per
 * differenza (330) era giusta. Su una catena RSA (www.gnu.org, tre anelli) il
 * piu' lungo scende da 170 a 70 ms.
 *
 * ! SOTTO QUESTO NON SI SCENDE SENZA ENTRARE NEL CONTO di una firma sola, e
 * li' si', servirebbe un gancio dentro excurva ed exbig: 350 ms di finestra
 * ferma sono un terzo di secondo, si vedono ma non sembrano una macchina
 * morta. La rinuncia, quella, regge — e adesso si appoggia a un numero.
 * ========================================================================== */
#define EXTLS_P_CHIAVE       0   /* la nostra meta' dello scambio      */
#define EXTLS_P_HELLO        1   /* il ServerHello e' arrivato         */
#define EXTLS_P_SEGRETO      2   /* il segreto condiviso e' calcolato  */
#define EXTLS_P_CERTIFICATI  3   /* i certificati sono arrivati        */
#define EXTLS_P_FIRMA        4   /* la firma del server torna          */
#define EXTLS_P_CATENA       5   /* la catena e' valida                */
#define EXTLS_P_FATTO        6   /* si puo' parlare                    */

/* ! UN PASSO CHE SI RIPETE, ED E' L'UNICO. Gli altri sei passano una volta
 * sola e in ordine; questo arriva una volta PER ANELLO della catena, subito
 * dopo EXTLS_P_CATENA e prima di EXTLS_P_FATTO. Chi mostra una riga di stato
 * la riscrive uguale e non se ne accorge; chi misura vede il conto di UNA
 * firma invece di quello di tutta la catena, che era il punto (@DIF-TLS).
 *
 * ! AGGIUNTO IN CODA, E NON E' UN VEZZO. I sei numeri di prima sono gia' in
 * giro — il browser li traduce in una riga di stato, `scarica -tempi` li
 * cronometra — e infilarlo in mezzo avrebbe spostato EXTLS_P_FATTO sotto ai
 * piedi di chi li usa. */
#define EXTLS_P_ANELLO       7   /* un anello della catena, uno per volta */

typedef int (*ExTlsPasso)(void *dato, int passo);   /* 0 = annulla */

void extls_passo_metti(ExTlsPasso f, void *dato);

/* Il nome del passo, per chi lo vuole scrivere a schermo. */
const char *extls_passo_nome(int passo);

/* Dopo la stretta: dati applicativi, cifrati. Stessa firma del trasporto. */
int  extls_leggi(void *t, unsigned char *dst, unsigned int max,
                 unsigned int ms);
int  extls_scrivi(void *t, const unsigned char *src, unsigned int n);

/* ! QUANTI BYTE IN CHIARO SONO GIA' PRONTI, e non ancora letti. Rende 0 se non
 * ce n'e' — e allora una lettura andrebbe ad aspettare — e -1 se la
 * connessione e' finita.
 *
 * ! SERVE A CHI ASPETTA PER CONTO D'ALTRI. `extls_leggi` di suo non sa dire
 * «non c'e' ancora niente» senza bloccarsi, e chi legge dentro un ciclo di
 * messaggi ha bisogno di saperlo PRIMA: e' l'unico modo di andarsene a fare
 * altro invece di dormire. Senza questa, un record gia' decifrato e non ancora
 * consegnato resterebbe li' mentre chi lo aspetta guarda il trasporto sotto e
 * non ci trova niente. */
int  extls_pronto(void *t);

/* Manda close_notify. Il trasporto sotto lo chiude chi l'ha aperto. */
void extls_chiudi(void *t);

/* =============================================================================
 * Il magazzino delle CA, letto da un file PEM
 *
 * `der` e' dove finiscono i byte decifrati, e DEVE restare vivo quanto il
 * magazzino: ExCert non copia niente, tiene fette che puntano li' dentro.
 *
 * Rende quanti certificati ha capito (>= 0), -1 per argomenti sbagliati, -2 se
 * `der` e' troppo piccolo. Un certificato che non si capisce si salta.
 * ============================================================================= */
int extls_magazzino_pem(ExMagazzino *m, const char *pem, unsigned int pem_n,
                        unsigned char *der, unsigned int der_max,
                        unsigned int *der_usati);

/* Il codice dell'ultimo allarme ricevuto (0 = nessuno). Vale la pena
 * stamparlo accanto a EXTLS_ERR_ALLERTA: 40 e' «non abbiamo niente in
 * comune», 112 «questo nome non e' mio», 48 «non mi fido del tuo
 * certificato». */
unsigned int extls_allarme(void *t);

/* L'ultimo errore incontrato leggendo, DOPO la stretta: `extls_leggi` rende
 * byte e non codici, e senza questo «zero byte» non dice perche'. */
int extls_ultimo(void *t);

/* Quando la catena non e' valida: il codice EXCERT_* che l'ha detto. Nove casi
 * diversi che «certificato non verificabile» non distingue. */
int extls_motivo(void *t);

/* Quale anello della catena ha fatto fallire: 0 e' il certificato del sito,
 * l'ultimo e' quello che avrebbe dovuto agganciarsi a una radice. Ha senso
 * solo dopo un EXTLS_ERR_CERTIFICATO. */
int extls_anello(void *t);

/* Una riga in italiano per un codice di errore. */
const char *extls_perche(int codice);

#ifdef __cplusplus
}
#endif

#endif /* EXTLS_H */
