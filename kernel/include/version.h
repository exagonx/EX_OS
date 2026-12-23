/* =============================================================================
 * kernel/include/version.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Identità del sistema: nome, versione, autore, licenza.
 *
 * QUESTA È LA FONTE UNICA DI VERITÀ. Prima di luglio 2026 le stesse
 * informazioni erano duplicate in almeno cinque punti (due banner del
 * kernel, env_init/print_banner/cmd_uname della shell) più la sezione
 * [env] di /boot/kernel.cfg, che però non veniva letta da nessuno. Il
 * risultato era che modificare il file di configurazione non aveva alcun
 * effetto visibile, e il nome era scritto "ExOS" in un punto e "EX-OS"
 * ovunque altro.
 *
 * Ora esiste una sola stringa, `g_os_version`, composta a compile time da
 * queste macro. Kernel e programmi utente mostrano quella:
 *   - il kernel la stampa all'avvio;
 *   - i processi ring3 la ottengono con SYS_VERSION (vedi syscall.h), che
 *     la copia in un buffer utente — la shell la espone con `ver`/`version`.
 *
 * ---------------------------------------------------------------------------
 * REGOLA DI VERSIONAMENTO
 *
 *   EXOS_VERSION va incrementata di 0.001 a OGNI modifica del kernel.
 *
 * Formato "MAGGIORE.mmm" con tre decimali sempre presenti: 0.101 e non
 * 0.101000 né 0.1010. La versione precedente del progetto era "0.1", che
 * in questo schema si legge 0.100 — da lì la numerazione prosegue.
 *
 * È una stringa e non un numero di proposito: un float non rappresenta
 * 0.001 in modo esatto, e stamparlo richiederebbe aritmetica in virgola
 * mobile che questo kernel non usa. Dal 2026-08-02 la FPU viene
 * inizializzata e il suo stato salvato a ogni cambio di contesto (vedi
 * kernel/include/fpu.h), ma è per i programmi ring3: il kernel resta
 * senza virgola mobile e senza softfloat. Incrementarla è un'operazione
 * manuale e deliberata: chi tocca il kernel aggiorna la riga qui sotto.
 * ---------------------------------------------------------------------------
 * ============================================================================= */

#ifndef VERSION_H
#define VERSION_H

/* Nome breve e nome esteso */
#define EXOS_NAME       "EX OS"
#define EXOS_LONGNAME   "Extensible Operating System"

/* ▲ INCREMENTARE DI 0.001 A OGNI MODIFICA DEL KERNEL ▲ */
/* 0.176 -> 0.184: otto modifiche al kernel non ancora contate, dal 14 al 17
 * agosto 2026 — SYS_VIDEO_INFO, SYS_LOG, SPAWN_F_CONSOLE, il tetto di
 * mmio_map alzato a 16 MB, SYS_LIB_APRI con kernel/loader/lib.c, la guardia
 * su `kex` letto senza essere stato riempito, SpawnExtra ridotta a una
 * definizione sola (lib/include/spawn_abi.h) e il formato ELF salito in
 * elf.h perche' i lettori sono diventati due. */

/* 0.184 -> 0.202: diciotto modifiche al kernel rimaste non contate per
 * TREDICI commit, dal 17 al 20 agosto 2026. La riga qui sotto era ferma
 * mentre il kernel cambiava sotto, ed e' proprio il modo in cui un numero di
 * versione smette di voler dire qualcosa: non si aggiorna quando si aggiorna
 * il README, si aggiorna quando si tocca il kernel.
 *
 *   1  i permessi mordono: ext2 scrive il proprietario, vfs_permesso decide
 *   2  SYS_CHMOD e SYS_CHOWN
 *   3  memfun: memcpy e memset a otto byte per volta con MMX
 *   4  ipc_rimetti: un messaggio letto per sbaglio si rimette a posto
 *   5  il TSC, con la calibrazione (kernel/arch/x86/tsc.c)
 *   6  PSE: le pagine da 4 MB per la mappatura del framebuffer
 *   7  i pty (kernel/ipc/pty.c) e i gruppi di processi
 *   8  Ctrl+C che morde: il segnale arriva al gruppo in primo piano
 *   9  tre difetti in sched.h e shm.h trovati usando il sistema
 *  10  l'entropia (kernel/arch/x86/entropia.c), che e' servita a SSH
 *  11  aprire due volte una libreria non ne azzera piu' i dati (loader/lib.c)
 *  12  rename allineato a POSIX: la destinazione si sostituisce
 *  13  LIB_MAX da 4 a 12 — ed e' una cache di TUTTO il sistema, non per processo
 *  14  VfsStat non inizializzata: modo, uid e gid restavano quel che c'era
 *      nello stack sui rami ISO 9660, FAT12 e radice, e vfs_permesso DECIDE
 *      con modo
 *  15  SYS_STATPERM (253): modo, uid e gid di un percorso senza aprirlo
 *  16  la scia del cursore sulla console in modo grafico (arch/x86/vga.c)
 *  17  il recovery come root quando `login` non si apre (kernel_main.c), e
 *      sessantotto stringhe del kernel rese ASCII perche' il font della
 *      console e' indicizzato per BYTE
 *  18  SYS_SU (254) con SHA-256 dentro il kernel (kernel/crypto/sha256.c), e
 *      vfs_open_autorita() perche' il kernel non poteva leggere /boot/ombra
 */
/* 0.202 -> 0.203: SPAWN_F_UTENTE — spawn() sa far nascere il figlio con
 * l'identita' di un altro utente, e solo se chi chiama e' gia' root
 * (sys_spawn in kernel/syscall/syscall_impl.c, blocco EXTRA a 604 byte con
 * magia 'SPO0').
 *
 * ! LA MAGIA E' CAMBIATA, QUINDI OGNI PROGRAMMA VA RICOMPILATO: un binario
 * vecchio passa un blocco 'SPNZ', il kernel non lo riconosce e lo IGNORA —
 * cioe' perde redirezioni e ambiente, in silenzio. E' gia' successo il 14
 * agosto, e sta scritto in lib/include/spawn_abi.h.
 *
 * Serviva a `login`, che e' un ciclo: scendendo con setuid() per lanciare la
 * shell diventava lui stesso l'utente, e al primo `exit` non poteva piu'
 * leggere /boot/ombra — la console non faceva piu' entrare nessuno.
 */
/* 0.203 -> 0.204: sys_spawn capisce TUTTE le forme pubblicate del blocco EXTRA,
 * non solo l'ultima — 'SPNZ' (596 byte) accanto a 'SPO0' (604).
 *
 * ! LA 0.203 AVEVA ROTTO IL gcc CHE GIRA DENTRO EX-OS, e questo e' il difetto
 * che la voce corregge. Bumpando la magia, i binari compilati contro la libc
 * del 14 agosto — cioe' tutto il CD degli strumenti — passavano un blocco che
 * il kernel non riconosceva e IGNORAVA: partivano senza redirezioni e senza
 * ambiente, in silenzio. Il driver `gcc` redirige l'uscita di cc1 su un file
 * temporaneo: quell'uscita finiva a video.
 *
 * ! LA MAGIA DICE LA FORMA, NON «CAPISCO / NON CAPISCO». Il kernel legge tanti
 * byte quanti ne dichiara la magia, azzera i campi che quella forma non aveva
 * e spegne i bit di `flag` che allora non volevano dire niente. Ricostruire il
 * bersaglio resta la cosa giusta da fare, ma non e' piu' un'emergenza.
 *
 * ! E LA VERIFICA DEL PUNTATORE ADESSO E' DELLA MISURA GIUSTA: chiedere 604
 * byte leggibili a un blocco che ne ha 596 rifiuta un chiamante legittimo la
 * cui struttura finisce a ridosso di una pagina — una volta ogni mille, sul
 * programma sbagliato.
 */
/* 0.204 -> 0.205: i segni delle lettere accentate ridisegnati nel font della
 * console grafica (kernel/arch/x86/font8x16.c), 28 glifi.
 *
 * ! NON E' SOLO ESTETICA, E' LEGGIBILITA': nel font di partenza i segni stanno
 * DUE righe sopra la lettera mentre il punto della `i` ne sta una sola, quindi
 * `a` accentata sembrava una `a` normale con una macchia che galleggia sopra.
 * Adesso i segni stanno dove sta il punto della `i`, e il grave e l'acuto sono
 * un tratto continuo invece di una scaletta spezzata: a otto pixel di
 * larghezza due quadratini staccati non si leggono come un accento.
 *
 * ! E IL COMMENTO IN TESTA AL FONT DICEVA IL FALSO: «l'ordine e' Latin-1, non
 * CP437», mentre i dati sono sempre stati CP437 — come la tastiera, che lo
 * dichiara. Chi si fosse fidato di quella riga avrebbe "corretto" la tastiera
 * e rotto ogni tasto accentato.
 */
/* 0.205 -> 0.206: due cose, tutt'e due «il kernel tiene il posto, non decide».
 *
 * ! LE CONSOLE DIVENTANO CINQUE (VGA_N_CONSOLE, kernel/include/vga.h). Il
 * server a finestre si prendeva una delle quattro — la seconda — e chi
 * lavorava in testo si ritrovava con tre console invece di quattro senza
 * averlo chiesto. Adesso Alt+F1..F4 restano di chi scrive e la grafica sta
 * sulla quinta. Costa 4000 byte di BSS e una shell in piu'.
 * ! E DEVE COMBACIARE CON KBD_N_CONSOLE (drivers/kbd/kbd_proto.h): e' il
 * driver a tradurre Alt+Fn in un cambio di console, e se i due numeri
 * divergono l'ultima console esiste ma non ci si arriva.
 *
 * ! `lingua` IN [kernel] DI kernel.cfg (kernel/fs/cfg.c, cfg.h). La sceglie
 * l'installatore e la riconsegna `cfg_get_option`, esattamente come `keymap`:
 * il kernel non la usa per NIENTE — tradurre e' lavoro dei programmi, e ognuno
 * sa quali messaggi ha — ma sa dove sta scritta, cosi' che non ce ne siano
 * due.
 */
/* 0.207 -> 0.208: SYS_LIB_TROVA (238) — «questa libreria ce l'ho gia' dentro?»
 *
 * ! DUE STUB NELLO STESSO PROCESSO POSSONO SCEGLIERE DUE LIBRERIE DIVERSE, e
 * fino a oggi non c'era modo di accorgersene. Ogni programma e ogni libreria
 * si portano dentro le poche righe che risolvono i nomi, e sono copie
 * separate con dati separati: finche' la libreria da aprire era una sola non
 * faceva differenza. Da quando ce ne sono DUE che offrono la stessa
 * interfaccia — exjs.so e quickjs.so, i due motori JavaScript — il browser ne
 * apriva una ed exdom.so l'altra, e nello stesso processo giravano due motori
 * che non si vedevano.
 *
 * ! IL SINTOMO ERA UN PAGE FAULT DENTRO IL PRIMO MOTORE con in mano un
 * contesto costruito dal secondo, e non somigliava affatto alla sua causa.
 *
 * ! LA RISPOSTA NON PUO' DARSELA RING 3: un programma non ha modo di sapere
 * quali pagine gli sono mappate senza provare a leggerle, e provare vuol dire
 * un fault. Il caricatore invece lo sa, perche' la tavola delle pagine del
 * processo E' l'elenco. Vedi kernel/loader/lib.c.
 *
 * ! E IL NUMERO 238 E' UN BUCO RIEMPITO, non un allargamento: la tabella
 * arriva a 255 ed entra in una pagina.
 */
/* 0.206 -> 0.207: SYS_CONSOLE_GRAFICA (233) — chi tiene la console della
 * grafica, e quale sia.
 *
 * ! SERVE PERCHE' UNA CONSOLE SENZA NESSUNO SOPRA NON E' UN POSTO DOVE
 * ANDARE. La grafica sta sull'ultima console; finche' il server non c'e',
 * quella e' uno schermo nero con una shell che nessuno guarda, e portarcisi
 * con Alt+Fn vuol dire sparire nel nulla senza sapere come tornare. Adesso il
 * driver di tastiera chiede, e se non c'e' grafica quel tasto non fa niente.
 *
 * ! E LO STATO STA NEL KERNEL, NON NEL SERVER, apposta: quando il server muore
 * — anche ucciso — qualcuno deve poter dire «li' non c'e' piu' niente». Un
 * flag tenuto dal server morirebbe con lui e lascerebbe la porta aperta su una
 * stanza vuota. Il kernel ricontrolla da se' che chi l'ha presa sia vivo.
 *
 * Lo usa anche `exwin`, che con questa voce sa quando la grafica e' finita e
 * riporta l'utente alla console da cui era partito.
 */
/* 0.208 -> 0.209: I FILI, e la loro pila che cresce su richiesta.
 *
 * ! LE SYSCALL DEI FILI SONO ARRIVATE SENZA ALZARE LA VERSIONE, ed e' un
 * pezzo di storia che va detto invece di essere lisciato: SYS_THREAD_CREA
 * (201), SYS_THREAD_ESCI (202), SYS_THREAD_ATTENDI (203), SYS_ATTESA_DORMI
 * (204), SYS_ATTESA_SVEGLIA (205), SYS_THREAD_FERMA (206) e
 * SYS_THREAD_FERMARSI (207) sono state scritte il 4 settembre 2026, tutte fra
 * la 0.208 e questa riga, e nessuna di quelle modifiche ha toccato questo
 * file. La 0.209 e' la prima versione che le DICHIARA: un programma che chiede
 * la versione al kernel per sapere se puo' creare un filo, fino a ieri
 * riceveva una risposta che non lo diceva.
 *
 * E la novita' vera di questa voce e' che LA PILA DI UN FILO CRESCE SU
 * RICHIESTA. Della piazzola si impegnano il blocco TLS e le prime otto pagine;
 * il resto arriva quando il filo scende davvero e si ferma sulla guardia sotto
 * la piazzola. Sette fili costano 980 KB invece di 1344.
 *
 * ! IL PEZZO CHE NON E' OVVIO E' «DI CHI E' LA PAGINA». I fili condividono la
 * memoria, quindi a faultare dentro la pila di un filo puo' essere QUALCUN
 * ALTRO — un buffer grande di cui il padrone ha toccato solo la cima e regalato
 * il fondo. Per questo pf_cresci_stack chiede prima di chi e' la pila
 * (proc_filo_dello_stack) e poi la impegna, e li' la condizione «vicino a ESP»
 * non si applica: sarebbe un paragone fra due piazzole diverse.
 *
 * ! E DUE COSE CHE SI PAGAVANO ALTROVE, tutt'e due in proc_reap_zombie: la
 * piazzola di un filo morto restava mappata fino alla fine del processo (le
 * piazzole si riusano: sedici pagine perse per filo, e i suoi dati sotto i
 * piedi di chi arriva), e la page directory di un gruppo veniva distrutta UNA
 * VOLTA PER OGNI zombie che la condivideva — le volte dopo la prima
 * ripercorrendo tabelle gia' liberate. Non e' provato che fosse la causa dei
 * due difetti rari aperti (il panic in kfree, il driver con lo stack a zero),
 * ma la forma e' quella.
 */
/* 0.209 -> 0.210: IL CONTROLLER DEL FLOPPY SI ACCENDE ALLA PRIMA LETTURA.
 *
 * Avviando da disco, `fat12_init` non veniva chiamata mai — e giustamente, che
 * sondare un floppy inesistente costa dodici righe rosse a ogni avvio. Ma con
 * lei restavano non fatte tre cose: registrare l'handler dell'IRQ6,
 * smascherarlo nel PIC e azzerare il controller. Chi montava un floppy a
 * macchina accesa lo leggeva LO STESSO, perche' ogni settore, dopo aver
 * aspettato invano l'interrupt, ripiegava sul polling di MSR — ma a passo
 * d'uomo: sedici kilobyte in piu' di cinque minuti.
 *
 * Adesso «prepara il controller» e «monta il volume» sono due cose:
 * fdc_prepara() gira una volta sola, alla prima lettura vera, e la chiama
 * fdc_rw_sector — l'unico punto da cui si parla al ferro, quindi l'unico che
 * non si puo' dimenticare. Chi avvia da disco non paga niente finche' non
 * monta un floppy; chi lo monta trova il controller pronto.
 *
 * ! IL RIPIEGO A POLLING RESTA, E DEVE RESTARE: e' la rete per un chipset che
 * l'IRQ6 non lo instrada. Quel che e' cambiato e' che adesso, quando l'IRQ
 * puo' arrivare, arriva — e il warning torna a voler dire qualcosa.
 */
/* 0.210 -> 0.211: LO SLOT DI UN PROCESSO SI PRENDE, NON SI GUARDA E BASTA.
 *
 * pcb_alloc() cercava uno slot PROC_UNUSED, lo azzerava e lo restituiva senza
 * marcarlo e con gli interrupt aperti: restava dichiarato LIBERO per tutto il
 * resto di proc_create(), cioe' anche durante l'allocazione dei 128 KB di
 * stack kernel — trentadue pagine da cercare, mappare, e un CR3 da ricaricare.
 * Un tick li' in mezzo, e un secondo creatore riceveva LO STESSO PCB: lo
 * azzerava da capo, sopra il contesto che il primo aveva gia' scritto, e ne
 * usciva un task con EIP=0 ed ESP=0 — il fault a 0x00000000 di @DIF-DRIVER,
 * aperto dal 24 agosto 2026.
 *
 * Adesso la ricerca e la presa stanno nella stessa sezione critica, e lo stato
 * si scrive PRIMA di restituire lo slot.
 *
 * ! COME E' STATO INCHIODATO, che e' la parte che vale: una sched_yield()
 * messa apposta nella finestra sospetta piu' un rilevatore che dice «slot n
 * dato DUE VOLTE». Senza la cura suona; con la cura, a parita' di sonda e di
 * carico, non suona. E' lo stesso metodo con cui a settembre era stato preso
 * il filo che partiva con la pila a zero.
 */
/* 0.211 -> 0.212: UN CANARINO IN CODA A OGNI BLOCCO DELLO HEAP DEL KERNEL.
 *
 * @DIF-PANIC aveva lasciato una domanda aperta: l'intestazione rotta che kfree
 * trovava l'aveva scritta la lettura fuori regione (chiusa il 7 settembre
 * 2026) oppure qualcuno che scrive oltre il proprio blocco? La firma rotta non
 * lo dice — quando la si trova, chi l'ha rotta e' gia' andato via.
 *
 * Adesso ogni blocco usato porta, subito dopo i byte CHIESTI, una parola nota
 * (0xC0DA5EED) e l'indirizzo di ritorno di chi l'ha allocato. Chi sconfina
 * cancella la parola, e alla liberazione — o al controllo periodico che init
 * fa ogni cinque secondi — si sa che e' successo, su quale blocco, e CHI
 * l'aveva chiesto. Il prezzo e' quattro byte per allocazione: su un avvio
 * normale, 136 byte.
 *
 * ! CHE init GIRI DAVVERO E' STATO MISURATO: 2200 giri in 2900 tick con la
 * rete accesa, e i fili abbandonati raccolti. Una misura precedente diceva il
 * contrario, e mentiva: la sonda stampava a LOG_INFO, che dopo l'avvio non si
 * vede piu' (diario, 8 settembre: «UNA SONDA CHE MENTE»).
 *
 * ! IL CANARINO STA DOPO I BYTE CHIESTI, NON ALLA FINE DEL BLOCCO: chi scrive
 * uno o due byte di troppo finisce dentro l'arrotondamento a otto, e alla fine
 * del blocco non lo vedrebbe nessuno.
 *
 * Il quinto caso di tools/banco-kmalloc/prova.sh lo dimostra sull'ospite in un
 * secondo, senza QEMU.
 */
/* 0.217 -> 0.218: L'OROLOGIO SI PUO' RIMETTERE.
 *
 * Da quando esiste (agosto 2026) l'orologio CMOS di EX-OS si LEGGEVA e basta:
 * c'era SYS_TIME e non c'era il suo gemello. Non era un buco teorico, si
 * vedeva sulla macchina vera — l'Acer Aspire 3000 segnava il 2005, e ogni file
 * che caricava sul server arrivava datato «Feb 9 2005». L'unico modo di
 * rimetterlo era entrare nel BIOS.
 *
 * Adesso c'e' SYS_TIME_SET (213), che chiama rtc_write() in
 * kernel/arch/x86/rtc.c, ed e' di root come mount: l'ora di sistema non e'
 * un'impostazione personale, e chi la sposta cambia la data di ogni file che
 * chiunque altro scrivera' — e con essa il giudizio di `netupdate -check` su
 * che cosa e' piu' recente.
 *
 * ! LA SCRITTURA HA UNA TRAPPOLA IN PIU' DELLE TRE DELLA LETTURA: non si
 * scrive mentre il chip conta. Se l'aggiornamento cade in mezzo ai sei
 * registri, il chip riscrive sopra a meta' di quel che si e' appena messo. Il
 * bit SET del registro B ferma il conteggio per la durata della scrittura.
 *
 * ! E SI SCRIVE NEL FORMATO CHE C'E' GIA' — BCD o binario, 12 o 24 ore, come
 * dice il registro B. Cambiarlo sarebbe piu' comodo e romperebbe la lettura
 * del BIOS, che quel formato lo conosce dall'accensione.
 *
 * Il comando che la usa e' /bin/date, con -set-date: e -set-time:.
 */
/* 0.218 -> 0.219: IL TESTO DELLA CONSOLE DELLA GRAFICA SI PUO' LEGGERE.
 *
 * SYS_CONSOLE_TESTO (214) rende, riga per riga, i caratteri della console su
 * cui gira la grafica. Dal 22 settembre 2026 quel testo resta nelle sue celle
 * e non si dipinge piu' sopra le finestre (vga.c, e_visibile): era giusto, ma
 * nessuno poteva piu' leggerlo. E' il registro della scrivania, e la finestra
 * che lo mostra e' «Registro di sistema» nel menu Avvio (@EXWIN-LOG).
 *
 * ! SOLO QUELLA CONSOLE, E SOLO ALLO STESSO UTENTE di chi la tiene (o a root):
 * il registro della scrivania di un altro non e' di chi chiede.
 */
/* 0.219 -> 0.220: L'ANELLO DEL REGISTRO (@EXWIN-LOG, 27 settembre 2026).
 *
 * Tutto cio' che si scrive sulla console della grafica si copia anche in un
 * anello di 32 KB (vga.c, reg_metti), ogni riga con l'ora e il pid di chi
 * l'ha cominciata; SYS_CONSOLE_REGISTRO (215) lo rende. Prima il registro era
 * una schermata sola, e cio' che scorreva via si perdeva.
 */
/* 0.220 -> 0.221: CTRL+C SULLA CONSOLE DI TESTO (@TASTI-SISTEMA, 28 settembre
 * 2026).
 *
 * SYS_PTY_CTL(PTY_CTL_FG) sullo stdin di una console non risponde piu' ENOTTY:
 * annota per quella console chi Ctrl+C deve fermare (sched_console_ctrlc), e
 * SYS_CONSOLE_CTRLC (216) lo rende al driver della tastiera, che chiede prima
 * di fermarlo. La shell lo dichiarava gia': nessun programma cambia.
 */
/* 0.221 -> 0.222: UN FILO CARICA LE PAGINE DELL'ESEGUIBILE (28 settembre
 * 2026, Exilla). pf_carica_da_file cercava i segmenti nel PCB di chi faultava,
 * e quello di un filo non ne ha: sono del capogruppo. Un filo che eseguiva per
 * primo una pagina di codice moriva sulla propria EIP. Vedi immagine_di() in
 * kernel/mm/paging.c.
 *
 * E, nella stessa versione, il resto della tappa 1: SYS_THREAD_STACCA (217)
 * per i fili che nessuno aspetta, SYS_THREAD_PILA (218) per sapere dove sta la
 * pila di un filo; MAX_PROCESSES 64 -> 128, FILO_MAX 8 -> 64, la riserva di
 * pila di un filo 64 KB -> 2 MB (indirizzi, non RAM). */
/* 0.222 -> 0.223: IPC_SENZA_ATTESA (28 settembre 2026, profilo-A).
 *
 * Un bit nel tipo di ipc_send (kernel/include/ipc.h): su una casella piena
 * rende subito -EBUSY invece di riprovare per dieci secondi. Lo usa wserver
 * (0.004) per i movimenti del mouse: col mouse veloce dentro Pennello il
 * server restava fermo in ipc_send verso un client pieno, e sembrava tutto
 * bloccato. ! wserver 0.004 vuole questo kernel: su uno vecchio il bit
 * arriverebbe dentro il tipo e il client non riconoscerebbe i movimenti.
 */
/* 0.223 -> 0.224: DUE PROCESSI CHE CARICANO INSIEME LA STESSA LIBRERIA
 * (29 settembre 2026, profilo-A, @NAV-32MB). lib_apri segnava lo slot come
 * usato solo a lettura finita: chi arrivava mentre il primo aspettava il
 * disco prendeva lo stesso slot e lo ricominciava, e il primo moriva su
 * «LIB: pagina ... non allocata». Ora lo slot si prenota (LIB_IN_CARICO) e
 * il secondo aspetta; il buffer di lettura non e' piu' static. Vedi
 * kernel/loader/lib.c. */
/* 0.224 -> 0.225: mkdir, rmdir e unlink rispondono ENOENT, ENOTDIR ed EISDIR
 * invece di EIO (29 settembre 2026, profilo-B, @RUST-STD). Il ramo ext2 del VFS
 * faceva di ogni errore «errore di I/O», anche del genitore che non c'e': la
 * std di Rust (create_dir_all, remove_file) non poteva distinguere. Vedi
 * modifica() in kernel/fs/vfs.c. */
/* 0.225 -> 0.226: SYS_PROC_GRUPPO (164), il tgid di un pid (29 settembre 2026,
 * profilo-B, @SOCKET-BSD). Lo stack IP assegna le connessioni al PROGRAMMA e non
 * al filo che le ha aperte: con i socket BSD un filo apre e un altro legge. */
/* 0.226 -> 0.227: SEGNALI CON LA CONSEGNA VERA E mprotect (29 settembre 2026,
 * profilo-A, @SEGNALI, per Exilla). SYS_MPROTECT (125), SYS_SEG_AZIONE,
 * _MASCHERA, _RITORNO, _PILA, _MANDA (165-169). Un'eccezione in ring 3 con un
 * gestore installato salta al gestore invece di uccidere; i segnali mandati
 * si consegnano all'uscita da una syscall. mmap onora PROT_NONE. Vedi
 * kernel/sched/segnali.c e paging_proteggi in kernel/mm/paging.c. */
/* 0.227 -> 0.228: SYS_FSTAT (108), fstat di un descrittore aperto (30 settembre
 * 2026, profilo-B, @EXILLA-NSS). fstat() dava st_ino = 0 e stat() l'identita'
 * vera: SQLite, che le confronta, credeva il file spostato e non ci scriveva
 * piu' («attempt to write a readonly database»). Vedi sys_fstat. */
/* 0.228 -> 0.229: la pila del filo principale si riserva per 8 MB invece di
 * 256 KB (1 ottobre 2026, profilo-B, @EXILLA-GECKO): Gecko ne da' 512 a
 * JavaScript. Vedi USER_STACK_MAX in kernel/include/sched.h. */
/* 0.229 -> 0.230: lo spazio degli indirizzi e' del gruppo. I fili avevano
 * ciascuno una COPIA di heap_end, ferma alla nascita: sbrk e mmap di un filo
 * davano indirizzi gia' dati a un altro, e vi mappavano pagine azzerate sopra
 * (la malloc di Gecko perdeva i suoi dati). Ora sbrk, mmap, munmap, shm, dma,
 * fb e mmio lavorano sul heap_end del capogruppo, sotto un suo lucchetto.
 * E le tabelle delle pagine dello spazio utente nascono sempre con PG_USER:
 * una fascia di 4 MB aperta da una mappatura PROT_NONE restava del kernel. */
/* 0.230 -> 0.231: 128 fili per processo (erano 64) e 192 processi nel sistema
 * (erano 128). Firefox con una finestra vera di ExWin superava i 63 fili e si
 * fermava in nsThreadPool. */
/* 0.231 -> 0.232: 128 descrittori per processo (erano 32); FD_IPC, che vale
 * MAX_FD, passa a 128. Firefox con la finestra vera apriva piu' di 32 file e
 * non trovava piu' i caratteri. */
/* 0.232 -> 0.233: ftruncate su un file aperto (SYS_FTRUNCATE 109) e 256 file
 * aperti nel sistema invece di 64: SQLite di Firefox non apriva i suoi
 * database e non poteva troncarli. */
/* 0.233 -> 0.234: mmap MAP_FIXED sopra pagine gia' mappate libera prima le
 * pagine fisiche che sostituisce (restavano allocate per sempre), e con
 * PROT_NONE riserva soltanto: e' come il JIT di SpiderMonkey impegna e
 * restituisce la sua memoria. */
/* 0.234 -> 0.235: ext2 legge e scrive i blocchi contigui di un file in un
 * comando solo, i dati dei file non passano piu' dalla cache dei settori, e
 * la cache (da 64 KB a 1 MB, con tabella hash) tiene i metadati; una write()
 * che non cambia lunghezza, blocchi o data non riscrive inode e superblocco.
 * Firefox aspettava il disco. */
/* 0.235 -> 0.236: la memoria anonima (mmap, sbrk, mprotect di una riserva)
 * si da' al primo accesso invece che alla richiesta: vedi PG_PIGRA in
 * paging.h. Firefox occupava 329 MB di heap in gran parte mai toccati.
 * Nella stessa versione due corse fra i fili di un programma: la tabella
 * delle pagine nuova si installa a interrupt spenti (paging_map_page), e
 * la creazione di un filo prende il lucchetto dello spazio di
 * indirizzamento (sys_thread_crea). Erano lo stack che spariva a Firefox. */
/* 0.236 -> 0.237: piu' processori, tappa 1. All'avvio si cercano nelle
 * tabelle ACPI (MADT) e MP, si svegliano e si lasciano fermi: vedi smp.h.
 * EX-OS lavora ancora con uno solo. Nuova SYS_CPU_INFO (181). */
/* 0.237 -> 0.238: piu' processori, tappa 2. L'APIC locale sta in una pagina
 * fissa che ogni spazio di indirizzamento vede; ogni processore in piu' ha
 * il suo timer a 100 Hz e riceve i messaggi degli altri (IPI). */
/* 0.238 -> 0.239: i controller IDE/SATA in modo nativo PCI (le porte dai
 * BAR invece di 0x1F0 e 0x170): vedi g_can in kernel/block/ata.c. Serve ai
 * dischi SATA di quasi ogni scheda che non e' in AHCI. */
/* 0.239 -> 0.240: i canali nativi vanno in PIO (sul SATA NVIDIA MCP73 il DMA
 * del bus master lasciava il disco occupato), e un disco rimasto in BSY dopo
 * un DMA fallito si resetta. */
/* 0.240 -> 0.241: avviandosi da disco la radice si cerca su tutti i dischi
 * (hd0..hd3) e non solo su hd0: un disco SATA su un canale nativo sta nel
 * primo posto libero, che puo' essere un altro. Vedi vfs_init. */
/* 0.241 -> 0.242: il kernel tiene un registro dei propri messaggi (l'avvio e
 * gli ultimi), che `dmesg` legge con SYS_KLOG: su una macchina vera guidata
 * dalla rete era l'unica cosa che non si poteva sapere. */
/* 0.242 -> 0.243: la console grafica scorre senza leggere dalla memoria video
 * (ridisegna le sole celle cambiate) e mtrr.c, scritto da settembre, e'
 * collegato: il framebuffer si dichiara combinabile in scrittura. */
/* 0.243 -> 0.244: il diario dei programmi (SYS_LOG) va sulla seriale e nel
 * registro letto da `dmesg`, non piu' sulla console; il messaggio
 * dell'entropia raccolta non e' piu' scritto come un errore. */
/* 0.244 -> 0.245: i dischi SATA dietro un controller AHCI (ahci.c). Quelli
 * dei controller che si dichiarano AHCI si usano sempre; con `ahci = 1` in
 * kernel.cfg passano all'AHCI anche quelli visti prima dai registri IDE. */
/* 0.245 -> 0.246: tappa 3 dell'SMP. Con `smp = 2` in kernel.cfg i processori
 * in piu' eseguono processi: un lucchetto unico sul kernel, GDT e TSS per
 * processore, il processo corrente per processore. Il predefinito non cambia
 * (smp = 1: svegliati e fermi), e con un processore solo niente di tutto
 * questo si accende. Vedi kernel/include/smp.h. */
/* 0.248 -> 0.249: ext3 and ext4 are READ (kernel/fs/ext2.c): extent trees,
 * 64-bit group descriptors, flex_bg, indexed directories read linearly. Such
 * a volume is mounted read-only; plain ext2 is written as before. */
/* 0.249 -> 0.250: SYS_PROC_UID, the uid of another process: a service
 * learns who sent it a message (wifid, @WIFI). */
/* 0.250 -> 0.251: ata_attendi_drq_muto looks at ERR/DF only once BSY is
 * clear (a stale ERR under BSY made the boot-time partition table read
 * fail on the MCP77 laptop: no hd2p1, no root); blk.c retries the table
 * once and says so when it cannot read it. */
/* 0.251 -> 0.252: kernel/arch/x86/acpi.c - shutdown turns a real PC off
 * through ACPI S5 (FADT PM1a/PM1b, _S5_ from the DSDT, SMI_CMD/ACPI_ENABLE
 * when needed); reboot tries the ACPI reset register, the 8042, the 0xCF9
 * port, then the triple fault (now with a 10-byte descriptor at 64 bit). */
/* 0.252 -> 0.253: reboot on the laptop stopped after the filesystem sync.
 * The waits between methods were counted `pause` loops (under a millisecond
 * on an Athlon); now about 1 us per write to port 0x80, the 8042 pulse is
 * sent ten times as Linux does, and each method prints its line on the
 * screen. The ACPI log says why there is no reset register. */
/* 0.253 -> 0.254: reboot tries the 0xCF9 port before the 8042 (the laptop
 * stopped for good inside the 8042 step), and shows each 8042 attempt. */
/* 0.254 -> 0.255: @EXTASKBAR - the last line of the screen can belong to a
 * status bar (vga_barra), consoles have the alternate screen (ESC[?1049h/l),
 * and what background processes ('&', SPAWN_F_SOTTOFONDO) write goes to a
 * ring that /bin/extaskbar collects, while it runs (SYS_EXTASKBAR = 26). */
/* 0.255 -> 0.256: @EXOS64-SPAZIO first step, 64 bit only: the framebuffer is
 * seen by the kernel from above 4 GB (an alias every space shares), and a
 * process's space ends just below 4 GB instead of 3: the heap's ceiling goes
 * from about 2681 to 3705 MB. The 32-bit kernel is identical. */
/* 0.256 -> 0.257: @EXOS64-SPAZIO step 2, 64 bit only: the RAM above 4 GB is a
 * second pool of the PMM, given to the anonymous pages of programs
 * (pmm_alloc_page_utente); everything else keeps the RAM below 4 GB. The
 * 32-bit kernel is identical. */
/* 0.257 -> 0.258: /dev/null, both architectures: a descriptor of type
 * FD_NULL - open("/dev/null") and a spawn redirection to it give one; read
 * returns end of file, write takes everything, poll says ready. */
/* 0.258 -> 0.259: stat on ext2 and FAT no longer reports every file as
 * read-only (kernel/fs/vfs.c, stat_interno): the volume, the inode's write
 * bits or the FAT attribute decide. Found by rustc running on EX-OS. */
/* 0.259 -> 0.260: rename() moves between directories on ext2 (it was
 * ENOSYS): libgit2 moves every object from .git/objects into a subdirectory.
 * A directory moved gets its ".." rewritten and the link moves from the old
 * parent to the new one; into itself is EINVAL. FAT still renames in place
 * only. */
/* 0.260 -> 0.261: SYS_VIDEO_MODI (27) - the video modes the card offers, as
 * Stage 2 lists them at boot (BootInfo modi_addr/modi_n, a table at 0xD400),
 * for svga.drv -lista and the Video panel (@RISOLUZIONI). Stage 2 also takes
 * any resolution of that list (mode 4, written by svga.drv). */
/* 0.261 -> 0.262: the shared-memory cap ("one whole screen") is counted at
 * 4 bytes a pixel: on a 16-bit screen the window server's 32-bit windows
 * did not fit and ExWin did not start (kernel/mm/shm.c). */
/* 0.262 -> 0.263: kernel modules (kernel/loader/modulo.c, SYS_MODULO 28),
 * and ext2/ext3/ext4 WRITING moved out of the kernel into the first one,
 * /dev/ext4.mod (kernel/moduli/ext4/), loaded right after the root is
 * mounted; without it every ext2 volume is read-only. EXT2_MAX_MOUNT 4. */
/* 0.263 -> 0.264: the disk lock (ata_prendi/ata_lascia: controllers, DMA
 * buffer and sector cache had none - swap and the raw-sector syscalls
 * bypass the VFS lock), blk.c's read-ahead window for sequential file
 * reads, word copies in blk.c and ata.c (@DISCO-VELOCE). */
/* 0.264 -> 0.265: the journal hooks of the ext2 interface (EXT2_IF_ABI 4):
 * block reads see the open transaction's copies, metadata writes go into it,
 * a data run over a journaled block commits first - ext3 writing in
 * /dev/ext4.mod 0.003 (@EXT3-GIORNALE). */
/* 0.265 -> 0.266: AHCI waits timed with the TSC, not g_ticks: the switch
 * comes from a syscall with interrupts off, the timer stood still and a
 * wait that never came true hung the machine (kernel/block/ahci.c). */
/* 0.266 -> 0.267: SYS_VIDEO_SCHEDA (29), which card and which screen: the
 * video BIOS's names and the screen's EDID, read by Stage 2 (BootInfo
 * vid_addr, VIDINFO at 0xD600) - for svga.drv -lista and the Video panel
 * (@SCHEDA-VIDEO). */
/* 0.267 -> 0.268: an open file follows the file, not its name: rename moves
 * the open handles along, unlink or rename-over of an open file hides it as
 * ~EXVnnnn.DEL until the last close (kernel/fs/vfs.c). netupdate replacing
 * itself read pages of the new binary and died (tools/prova_aperti.sh). */
/* 0.268 -> 0.269: the base system, rdboot.lz4 (@RDBOOT steps 1, 1b, 2):
 * an ext2 volume holding only /rdboot, LZ4-compressed ('EXLZ',
 * tools/lz4exos.py). From a disk bootinstall writes its sector map into the
 * 'RDMAPPA' table inside Stage 2; from a floppy or CD Stage 2 builds the map
 * from the FAT12 chain of /RDBOOT.LZ4. Stage 2 loads it to 10 MB, the kernel
 * expands it to 6 MB before the PMM (kernel/boot/rdlz4.c) - a 16 MB machine
 * boots - and registers it as "rdb0" (BootInfo rb_firma/rb_addr/rb_byte, apart
 * from the whole-medium rd0). The VFS mounts it on /rdboot; `umount /` leaves
 * it as the root, `mount dev /` puts a disk back over it. The floppy now
 * carries only LOADER.BIN, KERNEL.BIN, RDBOOT.LZ4 and kernel.cfg pointing at
 * /rdboot; libc.so and ext4.mod are also looked for in /rdboot
 * (tools/prova_rdboot.sh). Step 3: booting from a disk with the base in RAM,
 * the disk is read for kernel.cfg and taken off /; drivers start from
 * /rdboot, and the kernel task "sistema" runs /rdboot/bin/chkdsk -r on the
 * unmounted disk if it was not unmounted clean (ext2 s_state, cleared on a
 * read/write mount and set again on umount and power off), mounts it back
 * on / and starts what was missing from it (tools/prova_sistema.sh). */
/* 0.269 -> 0.270: who uses a mount (@RDBOOT step 4). SYS_PROC_USO (180) lists
 * the processes with uid, open files and the mount their program comes from,
 * or, given a mount point, only those that use it and how: the program, open
 * files, the current directory (vfs_punto_di_handle/_percorso). New programs
 * ps and kill in the base system; umount says who holds a busy volume
 * (tools/prova_uso.sh). */
/* 0.270 -> 0.271: more than one IPC name per process. The names are in a
 * single kernel table (ipc.c, g_nomi, IPC_NOMI_MAX = 128) instead of one
 * field per process, which a second ipc_register overwrote: a USB driver
 * serving a mouse became "mouse" and lost its "usb.<driver>" window. New
 * command usb (-status, -unplug, -refresh) talks to those windows; the USB
 * drivers keep quiet at boot unless verbose (tools/prova_usb.sh). */
/* 0.271 -> 0.272: the kernel console can move to another framebuffer
 * without a reboot. New SYS_VIDEO_CAMBIA (30, root and a driver only,
 * refused while the desktop holds the graphics): vga_cambia_fb remaps the
 * framebuffer and redraws the consoles; at 32 bit paging_mappa_framebuffer
 * copies the new PDEs into every process. nv50.drv -nativo uses it to put
 * the CQ60 panel at its native 1366x768. */
/* 0.272 -> 0.273: the console goes up to 170 columns (VGA_MAX_COLS, was
 * 128): the CQ60 panel at its native 1366x768 is 170, and with 128 the text
 * stopped at 1024 pixels. 160 KB of cells for five consoles. */
/* 0.273 -> 0.274: the system disk comes off and back with the machine on
 * (@RDBOOT step 5, /rdboot/bin/system -unload / -load). For it: console
 * login and shell are the base system's copies (/rdboot/bin, kernel and
 * login 0.005); `umount /` moves to "/" the processes whose directory the
 * base does not have; init reaps a zombie whose parent died after it, and
 * closes a zombie's program at once (a zombie kept its mount busy until
 * reaped); SYS_EXEC passes argv and envp (it ignored them). */
/* 0.274 -> 0.275: the framebuffer is write-combining through the PAT (entry
 * 1, PWT alone, set to WC on every CPU: mtrr.c pat_imposta). On the CQ60 the
 * MTRR range alone left the CPU writing the screen at 45 MB/s (nv50.drv
 * -2dmisura), 90 ms for one 1366x768 frame: the choppy desktop. The old note
 * in mtrr.c («MTRR UC + PAT WC = UC») was wrong: PAT WC is WC. The MTRR
 * table is now written to the log every time a framebuffer is set up. */
/* 0.275 -> 0.276: SYS_MEMINFO tells the swap area too: size, KB in use and
 * pages written out / read back since boot (swap_traffico). MemInfo grows by
 * four fields at the end; the old size (MEMINFO_SIZE_V1) is still accepted,
 * so programs built before keep working. `mem` 0.002 prints it: on the CQ60
 * nothing said whether Firefox ever reached the swap.
 * And the swap works again, at 32 and 64 bit (tools/prova_swapmem.sh): at 32
 * bit paging_vittima read a 4 MB directory entry as a table (kernel panic at
 * the first eviction); at both the page was written while still mapped (its
 * owner's writes during the disk wait were lost), the one bounce buffer was
 * shared by concurrent evictions and swap-ins with no lock (now the disk
 * lock), the owner could die meanwhile, and a fault with nothing to evict
 * killed its process at once instead of waiting for the other CPU (kbd, at
 * 64 bit). Pages a device uses (dma_alloc, mmio_map, framebuffer) carry
 * PG_FISSA and are never evicted. */
/* 0.276 -> 0.277: SYS_PREAD (8) and SYS_PWRITE (9), reading and writing at a
 * given position without touching the descriptor's offset. libc did them as
 * lseek + read + lseek, and threads share the descriptor table: two threads
 * reading the same file read each other's spot. On the CQ60 Firefox showed
 * no text ("Unable to load glyph", "logins.db: file is not a database"): its
 * font files were mapped by pread from many threads at once. read, write and
 * lseek on a file now hold the descriptor's position (posizione_di) while
 * they move it, so the offset cannot go back after two concurrent reads.
 * In libc the stdio streams got their lock (flockfile, recursive). */
/* 0.277 -> 0.278: waitpid and thread_attendi return EINTR to an interrupted
 * process instead of blocking again, so it reaches the exit on the way out of
 * the syscall. telnetd interrupted the shell of a session whose client had
 * left; the shell was waiting for a child (gfedit, opened on a 32-bit program
 * the 64-bit kernel refused) and both stayed alive with the session's pty. */
/* 0.278 -> 0.279: termios. A pty keeps a struct termios (PtyTermios, Linux
 * values): ICRNL/INLCR/IGNCR/ISTRIP in input, OPOST+ONLCR in output and on
 * the echo (telnetd 0.012 no longer turns LF into CR LF itself), ICANON,
 * ECHO, ECHOE, ECHOK, ISIG, NOFLSH, VMIN/VTIME; ioctl TCGETS/TCSETS/TCSETSW/
 * TCSETSF/TCFLSH/TIOCGWINSZ/TIOCSWINSZ on either end of a pty, so isatty()
 * is true in a telnet session. TIOCGWINSZ on the console gives the real
 * size instead of 80x25. The console has its termios too, per virtual
 * console (tty.c, VERASE ^H): TCGETS/TCSETS reach kbd.drv (KBD_MSG_SETTERM,
 * KbdReadLineT) which then hands over bytes instead of lines (ICANON off),
 * without echo (ECHO off), with ^C as a byte (ISIG off), Enter as CR (ICRNL
 * off), arrows as their whole ESC [ sequence; VMIN/VTIME on the console too;
 * poll() on stdin is true as soon as a key is there (SYS_CONSOLE_PRONTO 170,
 * kbd.drv tells the kernel). OPOST off stops LF from returning the column
 * (vga_lf_nudo). The shell (0.009) puts sane modes back before each prompt.
 * Prerequisite of ncurses (voce 30 in the queue).
 * The console also learnt what curses needs (ICH, DCH, ECH, IL, DL, CHA/HPA,
 * VPA, CNL/CPL, DECSTBM, RI, IND, NEL, ESC 7/8, CSI s/u, SGR 7/27/22, RIS,
 * ESC ( swallowed), its erasures redraw only the cells that change, and in
 * byte mode kbd.drv sends F1-F12, Insert, Delete, Page Up/Down.
 * elf.c: the log line after the TLS block read tls->p_memsz with tls NULL
 * (a program with no __thread); the 64-bit GCC took it as proof that tls was
 * not NULL, dropped the "tls ? : 0" above it, and tls_off/tls_filesz came
 * from address 0: every pthread_create of such a 64-bit program failed with
 * EIO ("non riesco a leggere l'immagine TLS per il filo").
 * Signals (segnali.c, for MariaDB's signal thread and readline): sigwait
 * (SYS_SEG_ATTENDI 171) takes a pending signal of the set or sleeps until
 * one comes, with an optional timeout (sigtimedwait); sigsuspend
 * (SYS_SEG_SOSPENDI 172) swaps the mask until a handler has run. A signal
 * with the default action sent to a program whose thread blocks it now stays
 * pending, as POSIX wants, instead of ending the program: that is how a
 * server blocks SIGTERM in every thread and waits for it in one.
 * vfs.c: open(dir, O_RDONLY) gives a descriptor (VfsFile.cartella) instead of
 * EISDIR, as POSIX lets it: fstat, dup, close and fsync work, read and
 * ftruncate give EISDIR, write EBADF, any write or create flag EISDIR
 * (MariaDB opens its data directory to fsync it). On ext2 and FAT a
 * directory opened with O_TRUNC was truncated before being refused.
 * Shutdown (segnali_arresto, called by sys_reboot before power off or
 * restart): SIGTERM to every program that is not a driver nor the caller,
 * and up to 30 s for them to end, so a server (mariadbd) closes its files
 * before the disks are synced; the console says who did not end in time.
 * setuid/setgid change every thread of the program, not only the caller:
 * mariadbd drops to the user mysql after it has started its threads. */
/* 0.279 -> 0.280: a line in front of a full IPC mailbox (ipc.c). A sender
 * that found the mailbox full used to sleep 5 ms and retry for up to 10 s:
 * whoever retried first won, so under load (a dozen MariaDB threads talking
 * to ip.drv) some senders lost every round and got EBUSY after 10 s, and
 * everything moved in steps of a 10 ms tick. Now the sender joins the
 * destination's line and sleeps; ipc_recv, freeing a slot, promises it to
 * the oldest sender in line and wakes it (Process.ipc_fila_*). A sender with
 * IPC_SENZA_ATTESA still takes any free slot at once. A process that ends
 * leaves the line it stands in, and the senders waiting for it get ESRCH
 * (ipc_processo_finito, at every turn into a zombie). Also: a driver
 * started by a program (spawn, e.g. netdetect starting e1000.drv) gets
 * PRIO_HIGH as the drivers of the boot do (proc_set_ready); with
 * PRIO_NORMAL it took turns with the server's threads and its card's
 * receive ring overflowed. */
/* 0.280 -> 0.281: descriptors without a fixed ceiling (the user's choice,
 * 27 October 2026: only the limits of a configuration that can be changed).
 * The table of a process is no longer fds[128] in the PCB but blocks of 128
 * that are added when it fills (FdTabella in sched.h, fd_libero in sched.c);
 * entries never move, so a thread asleep in read keeps its pointer while
 * another opens more. The limit is RLIMIT_NOFILE: fdmax in kernel.cfg, or
 * one descriptor per 2 KB of RAM (1048576 on 2 GB); SYS_FD_LIMITE (257)
 * reads and sets it (setrlimit). Number 128 is never given (it is FD_IPC,
 * the mailbox in poll). FD_SERVIZIO and SYS_FD_RISERVA (256): the libc's
 * sockets, epoll sets and shm zones take their numbers from the kernel, the
 * lowest free like files and pipes, instead of the ranges 1024-2047,
 * 2048-3071 and 3072- they had in the libc. */
/* 0.281 -> 0.282: the process table grows (the user's rule, 28 October
 * 2026: processes, threads and connections limited only by the hardware and
 * a server's configuration). MAX_PROCESSES (192) is gone: the PCBs live in
 * blocks of PROC_BLOCCO (8) from the kernel zone, added by pcb_alloc when
 * every slot is taken and never freed; PROC_POSTO(i) reaches slot i through
 * a directory sized once for g_proc_max, the hardware ceiling (RAM / 128 KB
 * and the 64 MB kernel zone / 128 KB, since every process and thread has a
 * 128 KB kernel stack there). `procmax` in kernel.cfg sets a lower one. The
 * wait lists of the VFS and disk locks and the shutdown list are allocated
 * for g_proc_max instead of being MAX_PROCESSES arrays. */
/* 0.282 -> 0.283: a redirection of sys_spawn gives back what the child had
 * inherited on that descriptor (fd_lascia): every CGI of Apache left one
 * reference on logs/error_log and the disk would not unmount after
 * `httpd -k stop`. dup2 counts a pty like a pipe. umount says which file
 * keeps a mount busy. A program that faults prints the addresses of its
 * segments found on its stack ("sulla pila"), with a thread's leader map. */
/* 0.283 -> 0.284: fsync is real (SYS_FSYNC, voce 34). The libc answered 0
 * without doing anything, on the belief that every write reaches the disk:
 * it reaches the disk's controller, whose write cache keeps it, and on a FAT
 * volume not even that (fat.c's cache waits for fat_sync). Now fsync of a
 * file syncs the volume it lives on and sends the disk FLUSH CACHE, as
 * Linux does: InnoDB's commit is durable, and a comparison of MariaDB
 * against Linux measures the same work on both. */
/* 0.284 -> 0.285: voce 34, the first two steps. fsync on ext2 flushes the
 * disk after giving the VFS lock back (ext2_fsync_prepara does the rest
 * under it): every file operation of every thread used to wait for the
 * disk's cache. The ATA waits that take the disk's time (end of a DMA run,
 * FLUSH CACHE) yield the CPU after a few readings (ata_cedi) instead of
 * spinning: on one CPU the spinning thread was taking the time of all. */
/* 0.285 -> 0.286: FLUSH CACHE waits up to 30 s (ATA_TMO_FLUSH_MS, and
 * TMO_FLUSH_MS in ahci.c), as Linux's libata: with the 5 s of any command a
 * flush that had a lot to write (under QEMU, an image just written on the
 * host) timed out and fsync said EIO (MariaDB's bootstrap stopped). */
/* 0.286 -> 0.287: dma_alloc without the 64 pages (256 KB) of
 * DMA_PAGINE_MAX: up to a sixteenth of the RAM per call (voce 41, the
 * network rings sized from the RAM or kernel.cfg); netrx and nettx in
 * kernel.cfg, handed to the network drivers by SYS_GETENV; the contiguous
 * pages of dma_alloc come from above the kernel band and below 4 GB
 * (pmm_alloc_pages started at page 0, and 5 MB of e1000 rings there took
 * the place of the kernel stacks); at 64 bit with RAM above 4 GB, munmap,
 * sbrk shrinking, mmap MAP_FIXED, spawn and the ELF loader kept the page's
 * physical address in a uint32_t: a page above 4 GB freed (or written) the
 * page with its low 32 bits, and with 8 GB MariaDB's munmaps freed 10202
 * pages of others (kbd, ip.drv, e1000.drv and the shell died). */
/* 0.287 -> 0.288: a zombie reaped twice. init_reaper_task (idle priority,
 * preempted anywhere) saw PROC_ZOMBIE, lost the CPU while the parent's
 * waitpid collected the child, then reaped the slot again with pid 0:
 * irq_unbind_process(0) masked IRQ 0-7 (timer included) and the boot froze
 * after "libc.so caricata" (prova_mariadb_svc, intermittent, more often
 * with the host busy). proc_reap_zombie now takes the PCB with a
 * compare-and-swap (in_raccolta) and the second reaper goes away;
 * irq_unbind_process ignores pid 0. */
/* 0.288 -> 0.289: shared memory without fixed numbers (voce 42, point 1):
 * the zones of the system (SHM_MAX_ZONE, 24) and those a process keeps open
 * (SHM_PER_PROC, 20) are tables that double when full, a process's on its
 * first shm_apri; the window server opens one per window and its 17th
 * window was refused. The table of zones has a lock of its own
 * (shm_prendi): growing frees the old block, and a preempted syscall would
 * have come back to it. */
/* 0.289 -> 0.290: /proc (voce 45), kernel/fs/procfs.c: a read-only filesystem
 * written at each read, in the format of Linux, with a CPU counter for each
 * thread in task/<tid>/stat. */
/* 0.290 -> 0.291: file locks (voce 38): F_GETLK, F_SETLK, F_SETLKW for real, a
 * table in vfs.c per owner and byte range, gone with the close or the exit. */
/* 0.291 -> 0.292: ext3 and ext4 in the tools (fs_tipo 2/3/4, /proc/mounts).
 * 0.292 -> 0.293: a /dev/ext4.mod the kernel refuses no longer leaves the disk
 * read-only: the copy in /rdboot/dev is tried, as when it is missing.
 * 0.293 -> 0.294: sys_open takes the descriptor before vfs_open, which can
 * sleep: two threads got one number, and SQLite "disk I/O error" (voce 38). */
/* 0.294 -> 0.295: ahci -t, the pass to AHCI with an HBA reset as Linux does
 * on the MCP77, compared sample by sample with what IDE read; a failure resets
 * the machine without a sync (power_reset_ora). The normal boot is unchanged. */
/* 0.295 -> 0.296: ahci = 2 in kernel.cfg makes the ahci -t pass at every boot;
 * ahci -s writes it when the session's pass needed the reset. */
/* 0.296 -> 0.297: extra processors at 64 bit: kernel/arch/x86/smp.c now serves
 * both, tramp64.asm reaches long mode, one GDT and TSS per processor, the
 * kernel lock in isr64.asm. */
/* 0.297 -> 0.298: after ahci -t the DVD's IDE registers are left alone; a
 * command without an answer resets the port and is tried once more. */
/* 0.298 -> 0.299: guardia: a countdown in the kernel that resets the machine
 * unless called again, from the timer and from the kernel lock's wait. */
/* 0.299 -> 0.300: tsc_ms; the AHCI clock counts only the time it watched, a
 * timeout looks at CI once more, slow commands go to the log (voce 58). */
/* 0.300 -> 0.301: sched_sonda: the countdown of guardia writes who holds the
 * locks and where each process waits, at 1/2 and 3/4 of the time (voce 58). */
/* 0.301 -> 0.302: poweroff, reboot and halt unmount the volumes (vfs_spegnimento):
 * the journal is shut and needs_recovery goes off; what cannot be unmounted is
 * closed for writing. segnali_arresto ends with SIGKILL, the caller's own
 * descriptors are closed, umount flushes after the clean mark. */
/* 0.302 -> 0.303: the counters of the disks (BlkConti, /proc/disco, disk -stat). */
/* 0.303 -> 0.304: the page cache of the disks (blk.c, cachedisco in kernel.cfg);
 * the journal counts why it commits, in the log at unmount. */
/* 0.304 -> 0.305: ext2_read no longer walks the path at every read (risolvi),
 * nor the extent tree at every block of a run. */
/* 0.305 -> 0.306: /proc/interrupts; the journal says why it commits every 1000
 * commits, not only at unmount. */
/* 0.306 -> 0.307: the journal commits at fsync, after 5 s, when half full and when
 * blocks were freed, not at every operation (compito_giornale). */
/* 0.307 -> 0.308: SYS_SYNC (260), for /bin/sync; a disk error in ext2_read is
 * an error, not zeros or the end of the file, and a short read of a page of the
 * executable fails instead of filling up with zeros. */
/* 0.308 -> 0.309: USER_STACK_SLACK at 64 bit covers the red zone. */
/* 0.309 -> 0.310: the DMA pages of a dead driver are not given back. */
/* 0.310 -> 0.311: the CPU frequency (voce 78): cpufreq.c finds the P-states of
 * AMD family 10h+ and Intel Sandy Bridge+, a governor at each processor's tick
 * follows the load, SYS_CPUFREQ (261) for /dev/cpufreq.drv. */
/* 0.311 -> 0.312: SYS_ATTIVITA (262), the time of the last key or mouse
 * movement, for /dev/dpms.drv (voce 78 b): the input drivers touch it, the
 * screen driver reads it. */
/* 0.312 -> 0.313: fork (voce 33). SYS_FORK (263): a copy of the process,
 * copy-on-write (PG_COW; CR0.WP on, the old kernel writes into read-only
 * pages let through); PG_CONDIVISA for shm and MAP_SHARED anonymous memory,
 * now given at once; page owners without a ceiling (g_oltre) and counted
 * above 4 GB too; mprotect makes a shared page copy-on-write instead of
 * EACCES; waitpid collects the children of the whole process, 0 and < -1
 * mean any child; SIGCHLD to the parent. A pipe remembers every process
 * waiting on it (many read one pipe after fork). */
/* 0.313 -> 0.314: the kernel stacks are measured (/proc/pile): each new one
 * is filled with a pattern, and how much of it was ever overwritten is the
 * depth it reached - the measure before the stacks move out of the first
 * 64 MB (voce 33 f). */
/* 0.314 -> 0.315: the kernel stacks leave the first 64 MB at 64 bit: a
 * window of the kernel (the third PML4 entry), shared by every process, with
 * pages from all the RAM; the ceiling of processes and threads is the RAM
 * (voce 33 f). 32 bit as before. */
/* 0.315 -> 0.316: the direct map at 64 bit (kernel.h, paging64.c): all of
 * RAM in PML4 slot 3, shared by every process space; DA_FISICO goes through
 * it above 64 MB, VERSO_FISICO comes back. Page tables, kmalloc's heap and
 * the PCB blocks come from all of RAM; CR3 travels whole (context_switch,
 * read_cr3/write_cr3: truncated, a table above 4 GB hung the machine). The
 * kernel windows are supervisor-only at every level. The executable's handle
 * is taken atomically before it is closed (PROC_EXE_PRENDI): a double close
 * took the parent's reference after thousands of forked children. */
/* 0.316 -> 0.317: a pty remembers every waiter on each side (attese.h,
 * shared with the pipes): up to 0.316 the second reader or writer replaced
 * the first, which slept until something else came (voce 33 h). The alarm:
 * SYS_ALLARME (264) sends SIGALRM (alarm, setitimer ITIMER_REAL; alarm() in
 * the libc did nothing), and a caught signal cuts short read, write,
 * waitpid, poll, sleep and F_SETLKW with EINTR -- or restarts the call after
 * the handler when it has SA_RESTART (segnali_riavvia). Up to 0.316 only
 * kill -9 and Ctrl+C ended a wait. A pipe with O_NONBLOCK gives EAGAIN
 * instead of a wait (fcntl kept the flag, read and write ignored it: Valkey
 * hung after BGSAVE). */
/* 0.317 -> 0.318: the pseudo-terminals have names. /dev/ptmx opens a new
 * pair and gives its master, the slave locked; /dev/pts/N opens the slave of
 * pair N once unlocked (TIOCGPTN, TIOCSPTLCK, as on Linux), and the master
 * waits for it instead of reading the end of the data. stat and fstat say
 * "character device" for /dev/null, /dev/ptmx, /dev/pts/N and for a pty's
 * descriptors; PTY_EXOS_QUALE (0x54E0) tells ttyname which pair and end.
 * Up to 0.317 a pty had no name and posix_openpt/ptsname could not exist. */
/* 0.318 -> 0.319: every processor works by default (voce 92). smp = 2 is the
 * default in kernel.cfg (it is a mode: ALL the processors found run
 * programs; 1 parks them, 0 only counts). No ceiling on how many: the list
 * and every per-processor table (GDT, TSS, current and idle process, kernel
 * lock, CR0.WP, frequency) are as long as what the MADT or MP table lists,
 * where up to 0.318 SMP_CPU_MAX = 16 sized them. SYS_CPU_INFO gives the
 * header then as many entries as the caller has room for; CPUFREQ_OP_CPU
 * reads every processor; /proc/cpuinfo counts the ones at work. */
/* 0.319 -> 0.320: shutdown, reboot and halt move to processor 0 first
 * (sched_sul_primo): from processor 1 the countdown waited for g_ticks while
 * holding the kernel's lock, and processor 0 - where the clock rises - waited
 * for the lock. The laptop stopped at "Spegnimento fra 3...". The clock waits
 * of ata.c and fat12.c let the lock go by on other processors
 * (bkl_fai_passare). */
/* 0.320 -> 0.321: the threads of one program run on several processors at
 * once (voce 92 b, stage 4). A change to the tables of a space - unmap,
 * mprotect, copy-on-write, fork, the swap, a map over a present page -
 * reaches the TLB of every other processor running that space: a message on
 * vector 0xF2 whose entry does not take the kernel's lock, a full CR3 reload
 * there, and the sender waits for all (smp_tlb_spazio). munmap, sbrk and a
 * thread's stack send one round per call, freeing the frames after it
 * (paging_lotto_*). sched_puo_qui no longer keeps two threads of one space
 * apart. A fault on a page another thread has just brought in goes back at
 * once (pf_gia_a_posto). exec from a thread ends its brothers and keeps the
 * old space until the last one has left it. */
/* 0.321 -> 0.322: sched_sonda reads a waiting process's stack only up to its
 * kernel_stack_top. It read 128 words from kernel_esp whatever was there, and
 * at 64 bit the first dump asked of it (tools/prova-letture, 8 November 2026)
 * read the unmapped page past a stack and ended in a kernel page fault.
 * And the hang of voce 5 at two processors: the current process (g_current,
 * proc_get_current) is read with interrupts off. Kernel code can be switched
 * away by a tick and come back on the other processor; between cpu_n() and
 * g_corrente[n] it got the process of the processor just left, so the disk
 * lock taken by one thread was "given back" in the name of e1000.drv and
 * stayed taken, and every file waited behind it. The batch of freed pages
 * (paging_lotto_*) belongs to the process, not to the processor. sched_sonda
 * says where the disk lock was taken; ata_lascia says once if it is given
 * back by someone who does not hold it. */
/* 0.323 (voce 98): IRQ edges with their instant, for the parallel port driver
 * (drivers/lpt). SYS_IRQ_FRONTI (266): the stubs note the finest clock (TSC,
 * or the PIT on a 486) at the entry of a hardware interrupt, before the
 * kernel's lock; a line in this mode keeps every edge with its instant in a
 * ring the driver reads, notifies once until read, and is not masked between
 * edges. Only for the sole owner of an edge-triggered line (ISA). */
/* 0.323 -> 0.324 (voce 98): no edge lost with two processors, and the
 * parallel port without system calls. irq_prima (isr.c), called by the
 * stubs BEFORE the kernel's lock, notes the instant, sends the end of
 * interrupt (an interrupt waiting for the lock with its bit in service
 * blocked IRQ 7, the lowest) and puts an edge in its ring under a lock of
 * the rings' own. The boot processor waits for the kernel's lock with
 * interrupts on for the edge lines only (pic_attesa, APIC priority raised)
 * while some line is in edge mode. The 8259 code for both kernels is in
 * pic.c, with the mask kept in memory. SYS_IOPORT_DIRETTO (267): the TSS
 * of every processor has the I/O bitmap, and a driver's ioport_bind windows
 * are open to in/out in ring 3 while it runs. */
/* 0.324 -> 0.325 (voce 93): mountinfo gives /proc as VOL_FS_PROC (10). It
 * went through fat_tipo(-1), and mount printed "FAT4294967295". */
/* 0.325 -> 0.326 (voce 94): the position of an open file is shared by every
 * descriptor that came from the same open - dup, dup2, spawn, fork - as
 * POSIX wants. It lives in the VFS handle (VfsPosizione), which vfs_dup
 * already shared; its lock too, taken over if the holder is gone. A script
 * run with `> log &` and its background child wrote over each other. */
/* 0.326 -> 0.327 (voce 99): mmio_map also maps the legacy hole
 * 0xA0000-0xFFFFF (VGA memory, option ROMs), which is below the end of RAM
 * but never RAM. The video BIOS of an IGP lives only at 0xC0000, and
 * nv40.drv needs its PLL table; sonda.drv -rom failed for the same reason. */
/* 0.327 -> 0.328 (voce 99): the PMM keeps the page 0xD000 (Stage 2's E820
 * map, VBE modes and card strings). With 4 GB and more the kernel's pages
 * wrapped down there before the copy: no modes in svga.drv -lista. */
/* 0.328 -> 0.329 (voce 99): leaving the desktop on a framebuffer given by a
 * driver (video_cambia: nv50.drv, nv40.drv) no longer goes to VGA mode 3,
 * which those displays ignore (the .247 looked frozen): the framebuffer is
 * wiped and the consoles redrawn in it. Power off through ACPI as ACPICA
 * does it: GPEs off, wake status cleared, PM1 control read-modify-write,
 * SLP_TYP then SLP_EN (the MCP73 stayed on). */
/* 0.329 -> 0.330 (analisi_kernel voci 3, 4, 46): cld in the three 32-bit
 * entries (a program with DF=1 made every rep movs of the kernel copy
 * backwards); syscall pointers below USER_SPACE_BASE refused (they reached
 * the kernel itself); read/write/pread/pwrite/ftruncate honour the access
 * mode of the open, open asks read AND write where both are meant, O_TRUNC
 * asks write, truncate checks write permission. Voci 1 and 2: kmalloc,
 * kfree and the public PMM functions run with interrupts off (IF put back
 * as it was): the timer could switch process halfway through the free list
 * or between a bitmap test and its set. Voce 6 step 1: the file, disk,
 * shm and address-space locks are taken over from a dead holder (zombie or
 * gone), with an error in the log, instead of waiting forever. */
/* 0.330 -> 0.331 (analisi_kernel, more voci): the console parser caps its
 * numbers and clamps row/col (64); waitpid and thread_attendi look and sleep
 * with interrupts off (7); a failed exec leaves the program whole (10);
 * unmapping a swapped page gives its slot back (12); the 32-bit ELF size
 * check, and no user page below USER_SPACE_BASE (61); blk_risposta trusts
 * the kernel's sector count (50); irq_bind and irq_fronti only for drivers
 * (13); setfg and PTY FG only on one's own processes (52, 43 in part);
 * O_EXCL (47); FAT12 cluster bounds and loop caps (65); ext4 extent tree
 * checks (66); a bad user pointer kills the program, not the kernel (5);
 * the TLS buffer has its own lock and a failed thread frees its stack
 * (8, 9); library page copies with interrupts off and the right frame freed
 * on error (69, 68); the PID chosen with interrupts off, never one in use,
 * and the process count right (18); a ring 3 disk box freed when its caller
 * dies, ticks compared across the wrap (51); the disk, file and pty locks
 * give IF back as found, the swap-in turns it on itself (54); new FAT
 * clusters zeroed when a write does not cover them (71). */
/* 0.331 -> 0.332 (analisi_kernel voci 55, 70, 67, 53): the pty copies the
 * program's bytes and termios with interrupts on (55); two handles of one
 * floppy file share size and clusters, a deleted open file keeps its chain
 * until the last close, a rename is not undone (70); getrandom is a
 * SHA-256 generator over the pool, RDRAND only reseeds it, no 32-byte cap
 * (67); a full pty input makes the master write short or EAGAIN instead of
 * eating the bytes, PTY_DIM 4096, POLLOUT only with room (53). */
/* 0.332 -> 0.333 (analisi_kernel voci 73, 56, 63, 74, 75, each step 1):
 * dynlink.c and drvmgr.c, never called, out of the kernel (73); the ext2
 * path cache is forgotten only by operations on names and mounts, an inode
 * written makes a hit read the inode again instead of walking the path (56);
 * the AHCI command wait yields to the other threads, with the disk lock held
 * (63); ext4.mod 0.006 holds the blocks an unlink frees until the commit
 * instead of committing at once (74); a FAT file read or written in pieces
 * goes on from the last cluster reached (75). */
/* 0.333 -> 0.334 (analisi_kernel voce 22): a pid finds its PCB through a
 * hint table instead of a scan, and SYS_ATTESA_SVEGLIA looks only at the
 * threads asleep on that address (a hash of FIFO lists) instead of every
 * slot; sched_unblock_locked and padre_vivo go through proc_get_by_pid. */
/* 0.334 -> 0.335 (analisi_kernel voce 21): sched_block notes the nearest
 * deadline of the sleepers and timed waits, and the timer scans the table
 * only once it has come instead of at every tick. Voce 24 (a message to an
 * idle processor) was tried and measured worse under the single kernel
 * lock: it waits in fuori_uso/voce24-ipi.patch. */
/* 0.335 -> 0.336 (analisi_kernel voce 27): sleep, usleep and nanosleep
 * last at least the time asked (+1 tick, one deadline for the whole sleep
 * in sys_sleep), the same rounding for the timed thread waits; the timer
 * compares the deadlines by difference (voce 26). */
/* 0.336 -> 0.337 (analisi_kernel voce 75, the ISO part): iso9660.c
 * remembers the resolved paths until the next mount or umount, and reads
 * whole blocks of a file straight into the caller's buffer, up to 64 in one
 * command. */
/* 0.337 -> 0.338 (analisi_kernel voce 6, steps 2-4): proc_gruppo_termina
 * no longer makes the threads of the group zombies where they are: each one
 * gets da_finire, a waiting one is woken, and it ends itself at its next
 * return to ring 3 (sched_fine_chiesta, now with one processor too). exit
 * of the leader, a fatal fault and exec wait for them (proc_gruppo_aspetta,
 * 2 s, then the old way). The file lock is handed to the first in line
 * instead of raced for (voce 28, vfs.c g_fs_passato): with one processor
 * the thread that let it go always took it back. */
/* 0.338 -> 0.339: Stat carries mode, owner, link count and Unix times
 * (56 bytes, SYS_STAT 268 and SYS_FSTAT 269); the libc no longer makes up
 * st_mode, st_uid, st_gid, st_nlink. 106 and 108 answer ENOSYS with a
 * WARN: a program linked to the old libc must be relinked. fat.c dates
 * what it creates, writes and truncates from the RTC (was 1 Jan 2026). */
/* 0.339 -> 0.340: a time zone. The CMOS clock stays local time; the kernel
 * knows the zone (rtc.c, /boot/fuso.cfg at boot, SYS_FUSO 270 and
 * SYS_FUSO_SET 271) and keeps file times in UTC: ext2 inodes, FAT dates
 * converted from local, the CD with the zone it declares. The libc turns
 * the clock into UTC for time() and back for localtime/mktime. */
/* 0.340 -> 0.341: munmap checks the end of the range as mmap and mprotect
 * do: a range past USER_SPACE_END ran through the kernel's pages, wrapped
 * round to the identity map and freed its frames (any user, machine down). */
/* 0.341 -> 0.342: cpufreq on Core 2 reads the two pairs the processor
 * declares (198h, 19Dh, the bus from CDh) and prints them in dmesg, writing
 * nothing (voce 78, the user's choice); the dmesg line of the states lists
 * the n there are, not always four. */
/* 0.342 -> 0.343: no ceiling on mounted volumes (voce 50). The mount
 * tables of the VFS (6), ext2 (4), FAT (4), ISO 9660 (2) and kernel.cfg's
 * [mount] (5) grow on demand: arrays of pointers that double, slots that
 * never move (posti.h). The ext4 module keeps its state for a volume in the
 * Ext2Mount (EXT2_IF_ABI 5). */
/* 0.343 -> 0.344: the page cache is made after kernel.cfg (PASSO 13b), so
 * cachedisco counts - up to 0.343 it was made at 13a and never saw it
 * (voce 27, measured on the PC di prova). dmesg says when the 4 MB table
 * trims the default 1/8 of the RAM. bootinst names the file it maps
 * (kernel.new too) in its errors (voce 60). */
/* 0.344 -> 0.345: ATA waits 30 s for BSY and for a DMA run (were 5 and 8),
 * the user's choice of 2/11 (voce 40); the BSY waits of a PIO transfer and
 * of a channel reset yield. "timeout BSY" now says the ms waited, the
 * caller, the pid and the disk lock's holder: that is how voce 70's
 * "Profile Missing" in QEMU turned out to be FLUSH CACHE at mount waiting
 * for the host to write a fresh 1.1 GB image (60 s), not the kernel.
 * A failed FLUSH CACHE is tried once more after a channel reset, as
 * Linux's libata does (the user's choice of 17/11). */
/* 0.345 -> 0.346 (voce 37): SYS_IPC_RECV_SEG (272) and _SEG_R (273), the
 * IPC wait with a timeout that a caught signal cuts short (-EINTR, mailbox
 * still empty); _SEG_R is restarted after a handler with SA_RESTART. The
 * libc's poll, epoll_wait, send and recv on a socket wait with them and
 * withdraw the request from ip.drv (IP_MSG_RITIRA, ip.drv 0.026). */
/* 0.346 -> 0.347 (voce 35): no more fixed tables for block devices (16),
 * ring-3 disks (8), partitions per disk (16), floppy open files (64), the
 * [modules] (16) and [env] (32) of kernel.cfg, and kernel.cfg itself (8 KB):
 * they all grow. */
/* 0.347 -> 0.348: waitpid takes WNOWAIT, the child stays a zombie; the
 * libc's waitid is made on it (Qt's QProcess, 18/11/2026). A thread of the
 * process in the foreground reads the console: the check compared the
 * thread's own pid, and every thread but the first read end of input
 * (VLC -I ncurses, whose keys never arrived). */
/* 0.348 -> 0.349 (voce 105): FD_CLOEXEC is real - the O_CLOEXEC bit of a
 * descriptor's flags, F_GETFD/F_SETFD/F_DUPFD_CLOEXEC, and exec closes what
 * has it and gives back the numbers of the libc's own descriptors; until
 * now fork + exec handed the new program every descriptor. And
 * pthread_cancel cuts short a thread asleep in a cancellation point: the
 * libc marks the call with SYS_PUNTO, the wait ends EINTR. */
/* 0.349 -> 0.350 (voce 105, the shared libc): PT_INTERP is no longer
 * ignored. The kernel maps the interpreter (ET_DYN, resident) after the
 * program, puts an auxv at the top of the stack - AT_PHDR, AT_PHENT,
 * AT_PHNUM, AT_PAGESZ, AT_BASE, AT_ENTRY - and its address in the first of
 * the four words (the fake return address, 0 before and still 0 for a
 * static program), and starts the interpreter. */
/* 0.350 -> 0.351 (voce 105): the shared objects in one copy for the whole
 * machine (loader/condivise.c). The read-only pages of an ET_DYN are the
 * cache's frames in every process, at any base; the writable ones a copy,
 * pure .bss a promise. The interpreter comes from there, and SYS_SO_MAPPA
 * (274) gives the same to dlopen. Key: VFS identity, size, mtime. */
/* 0.351 -> 0.352: at 64 bit int 0x80 is a trap gate, as at 32. It was an
 * interrupt gate, and every system call ran with interrupts off: a wait on
 * the clock inside one (ata_attesa_ms, mounting an empty CD drive) never
 * ended, and `system -load` hung. */
/* 0.352 -> 0.353: the line of a pty grows up to PTY_RIGA_MAX (32768, a
 * spawn), its input ring takes a whole line: a command pasted over telnet
 * or ssh stopped at 255 characters. */
/* 0.353 -> 0.354: fd_libero takes the number it finds (FD_SERVIZIO) with
 * interrupts off, and the table grows the same way: the timer could switch
 * to another thread between the look and the take, two threads got one
 * descriptor and SQLite said "disk I/O error" (EBADF). At 64 bit the window
 * is open since 0.352, when system calls started running with interrupts
 * on. */
/* 0.354 -> 0.355 (voce 111, step 3): x on every folder of a path (open,
 * stat, chdir, exec, create, unlink, rename, truncate, chmod), r to list a
 * folder, x to cd into it, and the sticky bit: in a 1777 folder only the
 * owner of a file, of the folder or root take its name away. Until 0.354
 * only the final file was looked at: /root/privata 0700 listed, stat-ed,
 * read and entered by any user (permprova on the .253). */
/* 0.355 -> 0.356 (voce 111, step 4): every message carries the sender's uid
 * and gid, stamped at ipc_send; SYS_IPC_RECV_CHI (275) hands them to the
 * receiver with the header (IpcMessage of the user unchanged). The network
 * card drivers take INVIA, RICEVI, ANNULLA and REFERTO only from root. The
 * mailbox and the names table grow (ipccoda in kernel.cfg, or from the RAM)
 * instead of the 4 and 128 written in the code. */
/* 0.356 -> 0.357: at a page fault the callers on the user stack: up to 48
 * code addresses in 64 KB, on lines that fit klog, whole 64-bit addresses
 * (Firefox at nsDocShellLoadState::Serialize gave one caller, 23/11/2026). */
/* 0.357 -> 0.358: socketpair(AF_UNIX, SOCK_STREAM): FD_UNIX, an end made of
 * two pipes, inherited, dup'ed, polled and closed like a pipe; SYS_UNIX_MANDA
 * and SYS_UNIX_RICEVI for send/recv with MSG_DONTWAIT (voce 115, Firefox with
 * more processes). fstat of a pipe says S_IFIFO, of an end S_IFSOCK.
 * SCM_RIGHTS: descriptors travel with the byte they went with (PipeAllegato),
 * orphans closed by the kernel. FD_SHM (mm/shmfd.c): memory that is a
 * descriptor, ftruncate, mmap MAP_SHARED, SYS_SHMFD_CREA. mmap of another
 * non-anonymous fd: ENODEV. */
/* 0.358 -> 0.359: who may write to a mailbox (SYS_IPC_FILTRO 280, looked at
 * in sys_ipc_send) and who sits at each console (SYS_CONSOLE_UTENTE 281,
 * written by login): keyboard, mouse, audio, screen and fb_map are of root
 * and of the console users, wserver of its own user and root (voce 111 4b,
 * the user's choice of 23/11/2026). exec clears the filter. */
/* 0.359 -> 0.360: vfs_read in pieces of 256 KB, the VFS lock let go between
 * them (a stat waited 5.6 s while Firefox read its omni.ja whole); a line in
 * the log when the lock is held over 500 ms (voce 117). The shared-object
 * cache yields every 64 KB it reads inside SYS_SO_MAPPA (one call held the
 * big kernel lock 335 ms, everything else stopped); a line in the log when a
 * processor holds the kernel over 100 ms, with the PID and its last call;
 * the PIO wait for BSY yields like the other waits. */
/* 0.360 -> 0.361: exec loads the new thread pointer into the processor
 * before jumping to the program (FS base at 64 bit, the GS descriptor at 32):
 * a child forked from a thread started the new program with the TLS of the
 * old one and died at its first %fs:0 (Firefox's file dialog, voce 118). */
/* 0.361 -> 0.362: an idle processor no longer sleeps holding the kernel's
 * lock (bkl_ozio and hlt with an interrupt in between: 10-60 ms holds, 40 a
 * second); a PIO read lets the other processors have the kernel's lock
 * every millisecond: on the .253 the copy itself is the wait (12 MB/s) and
 * processor 0 lost 30-90 ms of clock a second while Firefox's files were
 * read; once a second the log says the holds of the lock over 10 ms when they
 * add up to 50 ms (voce 117). Optical drives on AHCI ports: the PACKET
 * command through the controller (ahci_pacchetto), DMA for READ; after the
 * switch to AHCI the controller's IDE channels are not asked again (the .253
 * waited 5 s at boot on its DVD, dead under AHCI). */
/* 0.362 -> 0.363: mount over an existing EMPTY folder, as Linux does (the
 * .253 had an empty /cdrom and the boot's CD was refused in red); the parent
 * lists that folder once, with the identity of the mounted volume. */
/* 0.363 -> 0.364: how much of a long hold of the VFS lock is the device:
 * the block layer adds up device time, commands and sectors (blk_lavoro),
 * and once a second "VFS 1s: ..." says the holds over 50 ms with the device
 * part of the longest (voce 117). */
/* 0.364 -> 0.365: the device time of one command over ~1.4 s no longer
 * wraps (tsc_us), FLUSH CACHE and every ATAPI packet count as device work,
 * and the disk's APM level is said at boot (voce 117). */
/* 0.365 -> 0.366: Gecko's frozen shared memory is read-only for real (voce
 * 115 step 4): open("/proc/self/fd/N") of an FD_SHM is that memory again,
 * never with more access; its pages map PG_CONDIVISA_RO and mprotect never
 * makes them writable (EACCES). PTE_E_COW leaves shared pages out. The
 * "VFS 1s" measure goes to LOG_DEBUG: it filled the console (loglevel = 4
 * in /boot/kernel.cfg shows it again). */
/* 0.366 -> 0.367: SYS_SU has a brake per calling uid (1 s per failure,
 * from the 3rd in a row EAGAIN for 2^(n-3) s up to 5 minutes), reads its
 * files into buffers of their own size instead of a static one shared by
 * every call, compares in constant time and reads the administrators every
 * time: no more oracle on non-administrators' passwords (debug/bug_SU001).
 * /dev/pts/N has an owner, group and mode (the creator, 0620), checked at
 * open as for a file; stat says them; SYS_FCHOWN/SYS_FCHMOD (282, 283) on a
 * pty, so login gives the terminal to the user (debug/bug_PTY001).
 * Named shared zones have an owner, group and mode (SHM_MODO, default
 * 0600) and SHM_ESCL creates or fails: wserver's windows and the clipboard
 * are no longer anyone's (debug/bug_SHM001). */
/* 0.367 -> 0.368: programs no longer take the kernel band to the last
 * page: riservakernel MB (kernel.cfg, 1/8 of the band if not said) stay
 * for page tables and kernel stacks, so when the RAM runs out the program
 * asking gets "RAM finita" and the others live (Firefox's parent died at
 * 1536 MB for a child, debug/bug_FIREFOX001 C3). "fascia kernel esaurita"
 * once a second with the count. */
/* 0.368 -> 0.369: the whole read-only pages of an executable in one copy
 * for the whole machine (kernel/mm/filecache.c): the first fault reads the
 * page, every later fault of any process on the same page of the same
 * file (identity, size, mtime) gets the same frame. The frames nobody maps
 * go back when the RAM runs out (fc_cedi). Firefox's 8-11 processes share
 * one copy of their 277 MB executable (debug/bug_FIREFOX001 C2). */
/* 0.369 -> 0.370: mmap of a file without PROT_WRITE is done by the kernel
 * with the pages of filecache.c, one copy for the whole machine (whole
 * pages shared, the last partial page private), all mapped at the call;
 * the libc asks it first and copies the file only on ENODEV. Gecko's two
 * omni.ja (106 MB) no longer cost 106 MB per process (debug/bug_FIREFOX001
 * C1). */
/* 0.370 -> 0.371 (voce 120): zones of files at the first touch
 * (kernel/mm/zone.c): a file mapped without writing and the whole
 * read-only pages of a .so come from filecache.c when a page is touched,
 * not read whole at mmap / at the first SYS_SO_MAPPA (omni.ja, 106 MB, was
 * read by Firefox's first process before it could do anything). A fault
 * on a page filecache already has takes no VFS lock (the key is read at
 * exec / mmap); a missing page comes with 128 KB around it in one request,
 * and the neighbours in the cache are mapped with it, as on Linux.
 * Also: sched_yield lets the other processors through every time, not only
 * with nobody to yield to - two threads yielding to each other on processor
 * 1 kept the kernel's lock for ever, processor 0 (clock, disk interrupt)
 * stood in bkl_entra: Firefox froze 3 starts out of 8 in QEMU, 0 out of 10
 * after. */
/* 0.371 -> 0.372 (voce 123, step A): the line of a long hold of the file
 * lock (over 500 ms) is followed by its split: device reads, writes (of
 * which file data, counted in ext2.c scrivi_corsa), flushes - commands and
 * ms each (blk.c counts them by kind).
 * And (voce 131): mkdir of a path already there is EEXIST before any other
 * check (vfs.c, modifica) - it was EBUSY on a mount's root, and Firefox's
 * QuotaManager, making <profile>/storage with its parents, stopped at /disk:
 * localStorage and indexedDB gave QuotaExceededError. The real cause was
 * statvfs: the libc filled it with zeros, and with no free space the
 * QuotaManager gave every site a quota of 0. Now SYS_STATFS (284): size,
 * free and available blocks, inodes, read-only, from ext2/3/4 (the reserved
 * blocks of the superblock) and FAT (the free clusters). */
/* 0.372 -> 0.373 (voce 103, Thunderbird 161): statfs says the type of the
 * filesystem (VfsSpazio.tipo, Linux's f_type numbers) to a libc that asks
 * with VFS_SPAZIO_TIPO in esi/rsi - Gecko 161 checks a font file's volume
 * with statfs().f_type (UnscaledFontFreeType::ValidateFontDescriptor).
 * And, for Thunderbird and Qt (voce 85): SYS_TEMPI 285 sets the dates of a
 * file (ext2 ABI 6, ext4.mod 0.010, FAT); SYS_PPOLL 286 waits with the
 * signal mask of the wait; sigpending tells the pending signals;
 * SYS_ATTESA_DORMI/SVEGLIA_COMUNE 287/288 wait between processes by the
 * physical address of a shared page (sem_open, sem_init pshared); inotify
 * (FD_INOTIFY, kernel/fs/inotify.c, 289-291, told by the VFS); FIONREAD on
 * inotify, pipes and unix pairs. */
/* 0.373 -> 0.374 (voce 133): one card, one driver. ioport_bind and mmio_map
 * write down who holds what (hw_rivendica): a second thread group asking
 * for ports or a window of a card already held gets EBUSY, unless both
 * declared it shareable (IOPORT_CONDIVISA, MMIO_CONDIVISA: video). The PC's
 * own ranges (PCI config, VGA, keyboard/EC, CMOS, ISA DMA, the legacy hole)
 * stay common. Released at reap. A second e1000.drv used to reset the card
 * under the first one. */
/* 0.374 -> 0.375 (the user's check of hw_rivendica, 30/11/2026,
 * tools/prova_hw_proprieta.sh): exec gives back the hardware - a driver
 * that exec'd a plain program left it its ports (ioport_in answered) and
 * its claims (a new driver got EBUSY); now no windows, claims, IRQ, and the
 * I/O bitmap closed. ioport_bind finds room before claiming (a window
 * refused for room stayed claimed), and the windows are a list that grows:
 * no more 8 at most. Dead by a fault and 4 drivers racing on 4 processors
 * were already right. */
/* 0.375 -> 0.376 (the user, 2/12/2026: a system installed in VirtualBox
 * stopped at boot waiting for the empty CD drive): the IDE waits of ata.c
 * (ata_attesa_ms, BSY, DRQ, DMA) count on the stopwatch of crono.h (TSC)
 * as AHCI did since 21/10 - g_ticks does not move with the interrupts off,
 * and atapi_supporto's 250 ms on an empty drive could last for ever; and
 * a CD of [mount] has mount_attesa seconds (kernel.cfg, 15 by default),
 * then atapi_scadenza stops sending commands and the boot goes on. */
/* 0.376 -> 0.377 (voce 144 D17, the user: "il comando nel kernel/procfs"
 * if the kernel does not grow much): /proc/PID/task/TID/syscall (Linux's:
 * number, arguments, sp, pc from the frame at the top of the kernel stack;
 * "running" on a processor) and wchan (attesa_dove, the address it sleeps
 * on) - to see where LibreOffice's threads stand. Also voce 143 D8 (the
 * user: yes to the priority syscall): SYS_PRIORITA, nice -20..19 on the five
 * classes, every thread of the process moved between the run queues; spawn
 * inherits the parent's class (not a driver's); /proc/PID/stat says the
 * nice; libc getpriority/setpriority/nice for real, /bin/nice, /bin/renice.
 * EXEC AFTER THE FIRST ONE OF A BOOT (found by tools/prova_priorita.sh at
 * 64 bit, `nice -n -5 nice`): paging_switch skipped the CR3 load when the
 * new directory had the pointer it last set itself - context_switch loads
 * CR3 without telling it, and exec's directory could reuse the frame of the
 * previous exec's: the new program ran on the old tables (ld-exos.so with no
 * auxv, sh on another file's bytes). It now compares with the loaded CR3,
 * at 32 and 64 bit. /proc/.../syscall: a frame only if it came from ring 3. */
/* 0.377 -> 0.378 (voce 150, the user: "agli utenti non servono i messaggi
 * di diagnostica e caricamento"): THE BOOT LOGO - Stage 2 sets 800x600 when
 * no resolution is chosen and its LOGOMODE byte is 1 (BootInfo lg_firma,
 * lg_stato); vga.c covers every console with the crystal of /boot/logo.exl
 * (tools/logo-exl.py: palette + EXLZ block, read at PASSO 13b) and a bar
 * moved by the boot steps and by every program started while it is up; the
 * consoles keep writing behind it. kernel.cfg logo = 1 by default; logo = 0
 * or verboseboot = 1 bring the text back. It ends at Alt+Fn, at a panic, at
 * SYS_LOGO LOGO_FINE (login, kbd.drv at Esc), or under the desktop.
 * Also (voce 152): IPC_FILTRO_MIO admits root as syscall.h says - a program
 * started as root from a user's Start menu never reached that user's wserver. */
/* 0.378 -> 0.379 (voce 156): statfs of an ISO volume says its size (the
 * PVD's block count, 2048-byte blocks) - it said 0 blocks, and the file
 * manager could only write "spazio sconosciuto" for the CD. */
/* 0.379 -> 0.380: at 64 bit a framebuffer that comes after the boot (a
 * machine booted in text, then nv50.drv's video_cambia) gives the alias's
 * PML4 entry to every process space, as 32 bit does since 0.272: the kernel
 * drew the console on an alias the driver's space did not have, fault on
 * fault, triple fault - the .253 froze at nv50.drv -avvio (paging64.c). */
/* 0.380 -> 0.381 (voce 149, the user's choice: ACPICA): /dev/acpi.mod, the
 * AML interpreter as a kernel module. kernel.cfg acpi = 1 (the default)
 * loads it in PASSO 15 and the task "acpi" builds the namespace and runs
 * _INI; power off then goes through _PTS(5) and the _S5 values, in the
 * kernel's address space where the module's mappings are (acpi.c), and back
 * to the old way when the machine stays on. sched_fermo(). Also (voce 155):
 * 16- and 32-bit port access on unaligned ports allowed (the Bochs display's
 * data register 0x1CF, the SVGA II value register at BAR0 + 1). */
/* 0.381 -> 0.382 (voce 144, the user: "implementa le syscall mancanti"):
 * unix sockets with a name - socket(AF_UNIX, SOCK_STREAM), bind, listen,
 * accept, connect, getsockname, shutdown (SYS_UNIX_PRESA 294,
 * FD_UNIX_PRESA, kernel/ipc/unixnome.c). A connection is a socketpair of
 * 0.358. LibreOffice's osl pipe (one office per user) wants them; so do Qt's
 * QLocalServer and MariaDB's socket. shutdown() of a unix end for real
 * (pipe_spegni): until 0.381 the libc said ENOTSOCK.
 * Also in 0.382: /dev/zero, /dev/random, /dev/urandom; Stage 2 loads the
 * kernel above 1 MB; SYS_TRACCIA 295 (the syscalls of a process on the
 * serial line, /bin/traccia); SYMBOLIC AND HARD LINKS (the user's choice:
 * real links) - ext2/ext4 read them (ext2_link_primo, ext2_readlink), the
 * VFS follows them in every path (segui_nl: across volumes, 40 at most,
 * ELOOP), SYS_COLLEGAMENTO 296 (readlink, symlink, link, lstat), O_NOFOLLOW,
 * DT_LNK in readdir; ext4.mod 0.012 writes them (write module ABI 7).
 * exec gives the process the new program's name (it kept the parent's). */
/* 0.382 -> 0.383 (voce 144, ExOffice): under traccia a fault the program
 * catches with its own handler (SIGSEGV, SIGILL, SIGFPE, SIGTRAP, SIGBUS) is
 * written on the serial line with its instruction and address - ExOffice's
 * Writer window turned one into "Unspecified Application Error" and nothing
 * said where. */
/* 0.383 -> 0.384 (ExOffice, 5 December 2026): a bound unix socket's name is
 * written with the socket type (vfs_mknod, ext2 write module ABI 8 with
 * mknod, ext4.mod 0.013) - LibreOffice clears an orphan single-instance
 * socket only when stat() says S_IFSOCK; as a plain file, after a power-off
 * with ExOffice open, bind() said EADDRINUSE and it ended with 1 at every
 * start. */
/* 0.384 -> 0.385 (voce 143, Gestione risorse): the memory of a process -
 * /proc/PID/stat writes rss (pages in RAM) and /proc/PID/status VmRSS and
 * VmSwap, counted on its page tables (paging_conta_utente, 32 and 64 bit,
 * interrupts off as the swap's victim search); before, rss was 0. */
/* 0.385 -> 0.386 (voce 160, GLib under GTK and GIMP): eventfd - SYS_EVENTFD
 * 297 gives an FD_EVENTFD descriptor over a 64-bit counter
 * (kernel/ipc/eventfd.c): read, write, poll, dup, fork, spawn, fstat, closed
 * at exit; EFD_SEMAPHORE, O_NONBLOCK, O_CLOEXEC. GLib wakes its main loops
 * with it. And (the user, 7 December 2026: the mouse in jerks while a program
 * loads) a woken process that beats the running one gets the processor at
 * once, not at the end of its 40 ms quantum; who waited for something
 * (spinta) goes before those of its level that compute; kill, Ctrl+C and
 * Termina reach a program that never calls the kernel (sched.c,
 * sched_uscita_ring3; tools/prova_latenza.sh). */
/* 0.386 -> 0.387 (voce 167, the telnet client for BBSes): the text console
 * takes SGR 5 and 25 as ANSI.SYS, bit 7 of the attribute (blink on the VGA
 * text mode, as DOS; the console on the framebuffer draws it as the bright
 * background of the BBSes' iCE colours - it dropped the bit), and 100-107,
 * the bright backgrounds of aixterm; before, ANSI art lost those colours. And
 * the console on the framebuffer draws CP437 as text mode does: font8x16 has
 * Latin-15 letters where the double frames, half blocks and Greek go (a
 * BBS's frame came out "OUUI"); the 75 glyphs it lacks are in
 * font8x16_cp437.h, for the console only (exwin.so draws Latin-1 with them). */
/* 0.387 -> 0.388 (D20b, the sound mixer): dma_alloc with DMA_ISA in byte
 * gives contiguous pages below 16 MB (pmm_alloc_pages_isa); since 0.287 the
 * search started above the kernel band and a Sound Blaster's buffer landed
 * at 66 MB - the card refused to play on every machine with the RAM.
 * And D20a: MAP_SHARED writable of a file is the file's own pages, one
 * object per file in mm/filemap.c, the same frames in every process,
 * read()/write() through them, SYS_MSYNC 298; it was ENODEV and a libc copy
 * per process. D29 (OpenJDK): SYS_TEMPO_CPU 299, SYS_SCARTA 300 (madvise),
 * SYS_RESIDENTI 301 (mincore), copy-on-write file zones, the load average;
 * a process's CPU clock keeps the time of its threads that ended;
 * /proc/PID/maps; named FIFOs (SYS_MKNOD 302, pipe_fifo_apri); a blocking
 * write() on a pipe ends when all is written, up to PIPE_BUF whole;
 * extended attributes on ext2/3/4 (SYS_XATTR 303, write module ABI 9);
 * the umask (SYS_UMASK 304, tagged modes); what a signal carries
 * (SegDato: si_code, si_pid, si_value), SYS_SEG_CODA 305, SYS_SEG_ATTENDI_INFO
 * 306, POSIX timers SYS_TIMER 307 on wall and CPU clocks; exec resets the
 * caught signals; a blocked SIGCHLD stays pending. D44: every process keeps
 * its end as Unix encodes it too (stato_unix: code << 8, or the signal),
 * read by SYS_ATTENDI_UNIX 308; SYS_WAITPID keeps the old status for the
 * programs already built; SIGCHLD says CLD_KILLED for a death by signal.
 * (D42 seccomp, SYS_SECCOMP 309, went in with 0.388 too.) */
/* 0.389 (14 December 2026): seccomp's Linux view of 40 more calls (D42
 * step 2); /dev/tty, the controlling terminal (FD_TTY on a console, the
 * pty's slave on a pty); O_NONBLOCK honoured by console and pty slave
 * reads (EAGAIN); fstat of a console says character device (voce 173,
 * FreeBASIC's unix layer). Socket names under a read-only /dev kept by the
 * kernel, as devtmpfs (D55: gpm's /dev/gpmctl from the CD).
 * Also in 0.389 (15 December 2026, the .253): init's reaper emptied the
 * zones of a NEW process that had taken a reaped zombie's slot while it
 * slept in vfs_close - grep and pm died on libc.so; a fault's obituary
 * lists the zones. SYS_PRESA 311 (D42 step 3). */
/* 0.390 (15 December 2026): sys_thread_crea, out of thread slots, collects
 * the group's own detached threads that ended and tries again - they waited
 * for init's reaper (100 ms) and a loop of detached pthread_create got
 * EAGAIN with every thread over (voce 180 D). */
/* 0.391 (16 December 2026, D59): an address space has references - one for
 * its existence, one per walker (a reaper, /proc, the swap) - and the last
 * to let go destroys it; a second reaper destroyed it under a thread's
 * stack being unmapped (kernel panic in voce_pd, already in 0.389). */
/* 0.392 (16 December 2026, voce 184 step B): the desktop pauses the
 * graphics (SYS_CONSOLE_GRAFICA 3/4, 5 says who holds it) so a card's driver
 * changes the mode while it runs; fb_map maps the new screen again. */
/* 0.393 (16 December 2026, voce 184 step A): the boot mode is kept
 * (SYS_VIDEO_AVVIO 312) and video_cambia with fisico 0 takes the screen back
 * to it - a card driver that stops gives it back. */
/* 0.394 (21 December 2026, domande D67): signal-driven I/O. fcntl F_SETOWN,
 * F_GETOWN, F_SETSIG, F_GETSIG and the O_ASYNC of F_SETFL: the owner gets
 * SIGIO (or F_SETSIG's signal, with si_fd, si_band, si_code POLL_IN or
 * POLL_OUT) where poll() is woken - pipes, unix pairs and listening unix
 * sockets, ptys, the console, eventfd, inotify (kernel/ipc/asincrono.c).
 * F_SETOWN_EX and F_GETOWN_EX too: the libc's F_GETOWN asks with them, a
 * group's negative id is not an error code. */
/* 0.395 (22 December 2026, D57 and D64 point 2): SYS_STATAT (317) writes the
 * libc's own struct stat (100, 104 or 120 bytes) from a dirfd and a path,
 * and SYS_GETDENTS64 (318) gives Linux's directory records from an open
 * directory: the buffer of the call is the caller's struct, as on Linux,
 * for a seccomp broker; SYS_STATFS with VFS_SPAZIO_LINUX writes Linux's
 * struct statfs (statfs64 at 32 bit). munmap's holes below heap_end go into
 * a list of the space and mmap uses them before heap_end grows (mm/zone.c,
 * buchi_*); the libc puts blocks of 256 KB or more on mmap. */
/* 0.396 (22 December 2026, voce 178, libfilezilla): memfd seals. fcntl
 * F_ADD_SEALS and F_GET_SEALS on an FD_SHM: F_SEAL_SEAL, SHRINK, GROW, WRITE,
 * FUTURE_WRITE as Linux; memfd_create(MFD_ALLOW_SEALING) makes one that can
 * be sealed, everything else is born with F_SEAL_SEAL. F_SEAL_WRITE says
 * EBUSY while a space maps the object writable (kernel/mm/shmfd.c, looked
 * up in the live page tables: fork's copies are mappings too). */
/* 0.397 (22 December 2026, voce 189, vsftpd): chroot. SYS_CHROOT (319), root
 * only, on a directory: the process's root (Process.radice, inherited by
 * fork and spawn, shared by threads) is where "/" starts for resolve_path,
 * percorso_at, the symbolic links and PT_INTERP; ".." stops there; getcwd
 * answers from inside, ENOENT outside it. SYS_ACCESS (320): access() looks at
 * the permissions. Real, effective and saved ids (SYS_SETRESUID 321 ..
 * SYS_GETRESGID 324): every check uses the effective ones, root comes back
 * only while the real or the saved one is 0. SYS_BIGLIETTO (325): TCP and UDP
 * sockets travel with SCM_RIGHTS (kernel/ipc/biglietto.c, ip.drv 0.032). */
/* 0.398 (22 December 2026, voce 192): started by UEFI too, at 64 bit
 * (bootloader/uefi/bootx64.c). BootInfo carries ue_firma, the RSDP and the
 * high half of the framebuffer's address; then the kernel does not search the
 * BIOS's low memory (ACPI, _MP_), finds the processors through the XSDT, does
 * not probe a floppy controller, and maps a framebuffer above 4 GB. Leaving
 * graphics stays in the GOP's mode: there is no VGA text mode behind it. */
/* 0.399 (22 December 2026, testkernel.txt): bkl_esci() puts CR0.WP back only
 * on the way to ring 3 (a read() into a PROT_READ page stopped the machine,
 * from any user, since 0.313); sys_access() knows the devices open() knows
 * (/dev/null, zero, random, urandom, tty, ptmx, pts/N), lost in 0.397;
 * vfs_accoda(): O_APPEND finds the end and writes under one lock. */
/* 0.400 (22 December 2026, voce 193 points 1 and 2): SMEP and UMIP where the
 * CPU has them, on every processor (cpu_protezioni in fpu.c); at 64 bit NX -
 * EFER.NXE, PTE_NX - so stack, heap, data, TLS, shared and device memory run
 * no code, mmap and mprotect obey PROT_EXEC, the ELF loader obeys PF_X and
 * PT_GNU_STACK (missing: an executable stack, as Linux). */
/* 0.401 (22 December 2026, voce 179 points A, B, C): a program's memory is
 * touched through kernel/syscall/utente.c - a bad pointer is -EFAULT and no
 * longer the end of the program, a read-only page is not written, a size_t
 * is not cut to 32 bits, paths and argv are copied once (spawn and exec read
 * argv twice, and a thread could make the child get kernel memory).
 * kmalloc counts the region's header: a request as big as its pages gave
 * birth to a fake 4 GB block (panic "heap corrotto"). */
/* 0.402 (23 December 2026, voce 193 point 3): the kernel's own W^X at 64 bit.
 * Code runs and is read-only, constants are read-only, everything else does
 * not run: heap, stacks, the direct map, the framebuffer, device registers.
 * Modules live in pages of their own (codice_prendi, paging64.c) with each
 * segment's rights; page 0x8000 runs only while the other processors start. */
/* 0.403 (23 December 2026, voci 184 E and 196): the console in 640x480, 16
 * colours, by the VGA's registers (svga = vga, or no VESA mode found), logo
 * included; nobody switches in the middle of a character. fat_write sends
 * whole sectors in runs straight from the caller's buffer, up to 64 KB a
 * command: a stick got one command per sector. recvmsg on a Unix socket
 * asks for writable pages, not readable ones. */

/* 0.404 (23 December 2026, what voce 189 left): a program linked as PIE
 * starts (ET_DYN with an interpreter, loader/elf.c; ld-exos.so finds how far
 * it was moved); supplementary groups, SYS_SETGROUPS and SYS_GETGROUPS
 * (sched/gruppi.c), read by every check on files, shared zones and ptys, and
 * the owner of a file may give it to a group of theirs; ENOTDIR for a path
 * that goes through a file. */
/* 0.405 (23 December 2026, voce 193 point 4, first step): SMAP, at 32 and 64
 * bit, on the processors that have it. The kernel does not see a program's
 * memory unless it opens it: utente.c, and the system calls not converted
 * yet (all but g_chiuse in syscall.c). AC is shut at every entry: a program
 * can set it by itself. An access outside is a panic with the address. */

/* 0.406 (23 December 2026, voce 194 step 1): whoever waits for the disk sleeps
 * and the disk's interrupt wakes them, IDE and AHCI (block/discoirq.c); the
 * look at every tick stays under it. discoirq = 0 in kernel.cfg: as before.
 * And the idle task gives way at once to whoever an interrupt woke: it went
 * back to sleep until the next tick, for every device. */

/* 0.407 (23 December 2026, listabug K1 and K2): sigreturn to an address that
 * is not the program's ends the program and not the machine (64 bit); an ext
 * directory with an impossible size is refused, it held the VFS for ever. */

/* 0.408 (23 December 2026): the run queue closes interrupts by itself. A
 * program made ready after its file was read from the disk was queued with
 * interrupts on, a tick in the middle broke the chain and the machine could
 * stop while starting (#GP in sched_pick_next at 64 bit). */

/* 0.409 (23 December 2026): the bugs of listabug.txt, kernel and libc
 * together; what each one was is in manuali/novita.md. */
#define EXOS_VERSION    "0.409"

/* Autore e contatto */
#define EXOS_AUTHOR     "Graziano Falcone"
#define EXOS_EMAIL      "exagonx@hotmail.com"

/* Licenza */
#define EXOS_LICENSE    "GPL 2.0"
#define EXOS_COPYRIGHT  "Copyright (C) 2025"

/* Architettura di destinazione */
#if defined(__x86_64__)
#define EXOS_ARCH       "x86 64-bit"
#else
#define EXOS_ARCH       "x86 32-bit"
#endif

/* =============================================================================
 * g_os_version — la variabile globale richiesta.
 *
 * Stringa unica e completa, pronta da stampare. Definita in
 * kernel/version.c, dichiarata qui, `const` perché nessuno deve poterla
 * modificare a runtime: è l'identità del sistema, non uno stato.
 * ============================================================================= */
extern const char g_os_version[];

/* Variante compatta su una riga sola, per il boot silenzioso
 * (verboseboot=0) e per i log, dove il blocco multiriga sarebbe rumore. */
extern const char g_os_version_short[];

#endif /* VERSION_H */
