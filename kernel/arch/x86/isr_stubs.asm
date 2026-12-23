; =============================================================================
; kernel/arch/x86/isr_stubs.asm
; EX-OS — Extensible Operating System
;
; Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
;
; SPDX-License-Identifier: GPL-2.0-or-later
; This file is part of EX-OS, distributed under the GNU GPL v2.
; See the LICENSE file in the project root for the full license text.
; =============================================================================

[BITS 32]

extern isr_handler      ; Handler C in isr.c
extern irq_handler      ; Handler C IRQ in isr.c
extern syscall_handler  ; Handler C syscall in syscall/syscall.c
extern irq_prima        ; what does not wait for the lock (0.324, isr.c)
extern bkl_entra        ; il lucchetto del kernel, con piu' processori (smp.c)
extern bkl_esci
extern smp_ap_irq       ; timer e messaggi dei processori in piu' (smp.c)

; =============================================================================
; Macro per stub senza error code (la CPU non lo pusha)
; =============================================================================
; ! AC IS THE PROGRAM'S TO SET (popf in ring 3): without this it would walk in
; with SMAP already open. iret gives it back its own flags.
extern g_smap
%macro CHIUDI_UTENTE 0
    cmp byte [g_smap], 0
    je %%no
    clac
%%no:
%endmacro

%macro ISR_NOERRCODE 1
global isr%1
isr%1:
    cli
    push dword 0        ; Error code fittizio
    push dword %1       ; Numero vettore
    jmp isr_common_stub
%endmacro

; =============================================================================
; Macro per stub CON error code (la CPU lo ha già pushato)
; =============================================================================
%macro ISR_ERRCODE 1
global isr%1
isr%1:
    cli
    ; Error code già sullo stack dalla CPU
    push dword %1       ; Numero vettore
    jmp isr_common_stub
%endmacro

; =============================================================================
; Macro per IRQ hardware (rimappati a vettori 32-47)
; =============================================================================
%macro IRQ 2
global irq%1
irq%1:
    cli
    push dword 0        ; No error code per IRQ
    push dword %2       ; Numero vettore (32 + n)
    jmp irq_common_stub
%endmacro

; =============================================================================
; Definizione stub per tutte le eccezioni CPU (0-31)
; =============================================================================

; Eccezioni senza error code
ISR_NOERRCODE 0     ; #DE Division Error
ISR_NOERRCODE 1     ; #DB Debug
ISR_NOERRCODE 2     ; NMI
ISR_NOERRCODE 3     ; #BP Breakpoint
ISR_NOERRCODE 4     ; #OF Overflow
ISR_NOERRCODE 5     ; #BR Bound Range Exceeded
ISR_NOERRCODE 6     ; #UD Invalid Opcode
ISR_NOERRCODE 7     ; #NM Device Not Available
ISR_ERRCODE   8     ; #DF Double Fault
ISR_NOERRCODE 9     ; Coprocessor Segment Overrun (obsoleto)
ISR_ERRCODE   10    ; #TS Invalid TSS
ISR_ERRCODE   11    ; #NP Segment Not Present
ISR_ERRCODE   12    ; #SS Stack-Segment Fault
ISR_ERRCODE   13    ; #GP General Protection Fault
ISR_ERRCODE   14    ; #PF Page Fault
ISR_NOERRCODE 15    ; Riservato Intel
ISR_NOERRCODE 16    ; #MF x87 FPU Floating-Point Error
ISR_ERRCODE   17    ; #AC Alignment Check
ISR_NOERRCODE 18    ; #MC Machine Check
ISR_NOERRCODE 19    ; #XM/#XF SIMD Floating-Point Exception
ISR_NOERRCODE 20    ; #VE Virtualization Exception
ISR_ERRCODE   21    ; #CP Control Protection Exception
ISR_NOERRCODE 22
ISR_NOERRCODE 23
ISR_NOERRCODE 24
ISR_NOERRCODE 25
ISR_NOERRCODE 26
ISR_NOERRCODE 27
ISR_NOERRCODE 28
ISR_ERRCODE   29    ; #HV Hypervisor Injection (AMD)
ISR_ERRCODE   30    ; #VC VMM Communication (AMD)
ISR_NOERRCODE 31

; =============================================================================
; Definizione stub per IRQ hardware (0-15)
; IRQ n → vettore 32+n
; =============================================================================
IRQ  0, 32      ; IRQ0  → INT 32  Timer PIT
IRQ  1, 33      ; IRQ1  → INT 33  Tastiera PS/2
IRQ  2, 34      ; IRQ2  → INT 34  Cascade
IRQ  3, 35      ; IRQ3  → INT 35  COM2
IRQ  4, 36      ; IRQ4  → INT 36  COM1
IRQ  5, 37      ; IRQ5  → INT 37  LPT2/Sound
IRQ  6, 38      ; IRQ6  → INT 38  Floppy
IRQ  7, 39      ; IRQ7  → INT 39  LPT1/Spurious
IRQ  8, 40      ; IRQ8  → INT 40  RTC
IRQ  9, 41      ; IRQ9  → INT 41  ACPI
IRQ 10, 42      ; IRQ10 → INT 42
IRQ 11, 43      ; IRQ11 → INT 43
IRQ 12, 44      ; IRQ12 → INT 44  PS/2 Mouse
IRQ 13, 45      ; IRQ13 → INT 45  FPU
IRQ 14, 46      ; IRQ14 → INT 46  ATA Primary
IRQ 15, 47      ; IRQ15 → INT 47  ATA Secondary

; =============================================================================
; Stub syscall int 0x80
; ============================================================================= */
global isr128
isr128:
    ; Non disabilitare interrupt per syscall (trap gate nella IDT)
    push dword 0            ; No error code
    push dword 128          ; Numero vettore
    jmp syscall_stub

; =============================================================================
; isr_common_stub — Routine comune per tutte le eccezioni CPU
; =============================================================================
; =============================================================================
; ! GS NON SI TOCCA — e' il thread pointer del processo
;
; Questi tre stub salvavano DS e poi caricavano il selettore dati del kernel
; in DS, ES, FS **e GS**; all'uscita rimettevano in tutti e quattro il DS
; salvato. Su un ritorno a ring3 quello significa GS = 0x23, cioe' il
; selettore dati utente qualunque cosa il processo ci avesse messo.
;
; Da agosto 2026 un processo ci tiene il descrittore TLS (0x33), la cui base
; e' il suo thread pointer. Se il primo tick di timer glielo riscrive, ogni
; accesso a una variabile __thread finisce a leggere da un altro segmento —
; ed e' un guasto che compare a caso, perche' dipende da quando arriva
; l'interrupt.
;
; La soluzione e' non toccarlo affatto: **il kernel non usa GS**. Non c'e'
; una riga di codice kernel che dereferenzi %gs — niente percpu, niente
; stack canary — quindi lasciarlo con il valore dell'utente non espone
; nulla. E il valore che l'utente ci puo' mettere e' comunque limitato da
; una regola della CPU: `mov gs, ax` con un selettore piu' privilegiato di
; CPL solleva #GP al momento del caricamento, non dopo.
;
; ES e FS restano allineati a DS: non li usa nessuno, e cambiarli sarebbe
; rumore in un diff che ha gia' una ragione sola.
; =============================================================================
isr_common_stub:
    ; Salva tutti i registri general-purpose
    pushad

    ; Salva DS e imposta segmento dati kernel (GS no: vedi sopra)
    mov ax, ds
    push eax                ; Salva DS originale
    mov ax, 0x10            ; Kernel data segment selector
    mov ds, ax
    mov es, ax
    mov fs, ax
    cld                     ; C wants DF clear, the interrupted code may not (std; int 0x80)
    CHIUDI_UTENTE

    ; Chiama handler C: isr_handler(InterruptFrame *frame)
    ; ESP punta alla struttura InterruptFrame
    call bkl_entra          ; piu' processori: nel kernel uno per volta (smp.h)
    push esp                ; Argomento: puntatore al frame
    call isr_handler
    add esp, 4              ; Pulisci argomento
    cli                     ; da qui a iret non deve entrare nessuno
    push esp
    call bkl_esci           ; si lascia il kernel se si torna in ring 3
    add esp, 4

    ; Ripristina DS
    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax

    ; Ripristina registri general-purpose
    popad

    ; Rimuovi int_no e err_code dallo stack
    add esp, 8

    ; Ritorno da interrupt (ripristina EIP, CS, EFLAGS + ESP/SS se ring3)
    iret

; =============================================================================
; irq_common_stub — Routine comune per tutti gli IRQ hardware
; =============================================================================
irq_common_stub:
    pushad

    mov ax, ds
    push eax
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    cld                     ; C wants DF clear, the interrupted code may not (std; int 0x80)
    CHIUDI_UTENTE

    ; ! WHAT DOES NOT WAIT, FIRST (0.324): the instant, the end of interrupt
    ; and an edge into its ring, before the lock that may make this
    ; processor wait for the other one (isr.c, irq_prima). 1 = this entry
    ; interrupted bkl_entra itself: back at once, it cannot wait twice.
    push esp
    call irq_prima
    add esp, 4
    test eax, eax
    jnz .indietro
    ; Chiama handler C: irq_handler(InterruptFrame *frame)
    call bkl_entra
    push esp
    call irq_handler
    add esp, 4
    cli
    push esp
    call bkl_esci
    add esp, 4
.indietro:
    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax

    popad
    add esp, 8
    iret

; =============================================================================
; syscall_stub — Routine per int 0x80
;
; Convenzione syscall (stile Linux):
;   EAX = numero syscall
;   EBX = argomento 1
;   ECX = argomento 2
;   EDX = argomento 3
;   ESI = argomento 4
;   EDI = argomento 5
;   EAX = valore di ritorno (modificato da syscall_handler)
; =============================================================================
syscall_stub:
    pushad

    mov ax, ds
    push eax
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    cld                     ; C wants DF clear, the interrupted code may not (std; int 0x80)
    CHIUDI_UTENTE

    ; Chiama handler C syscall
    call bkl_entra
    push esp
    call syscall_handler
    add esp, 4
    cli
    push esp
    call bkl_esci
    add esp, 4

    ; EAX dal frame contiene il valore di ritorno
    ; Lo copiamo nel frame pushad così popad lo ripristina correttamente
    ; (syscall_handler modifica frame->eax con il return value)

    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax

    popad
    add esp, 8
    iret

; Marca stack come non-eseguibile
; =============================================================================
; Timer e messaggi dei processori in piu' (tappa 3 dell'SMP, kernel 0.246)
;
; Fino alla 0.245 un processore in piu' stava sempre fermo dentro il kernel, e
; ai suoi due interrupt bastava salvare i registri. Adesso puo' arrivare mentre
; esegue un programma: servono i segmenti del kernel, il telaio intero (lo
; scheduler puo' cambiare processo qui dentro) e il lucchetto.
; =============================================================================
global smp_irq_battito
smp_irq_battito:
    push dword 0
    push dword 0xF0         ; VETTORE_BATTITO
    jmp smp_irq_comune

global smp_irq_messaggio
smp_irq_messaggio:
    push dword 0
    push dword 0xF1         ; VETTORE_MESSAGGIO
    jmp smp_irq_comune

global smp_irq_fine
smp_irq_fine:
    push dword 0
    push dword 0xF3         ; VETTORE_FINE (0.409)
    jmp smp_irq_comune

smp_irq_comune:
    pushad
    mov ax, ds
    push eax
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    cld
    CHIUDI_UTENTE

    call bkl_entra
    push esp
    call smp_ap_irq
    add esp, 4
    cli
    push esp
    call bkl_esci
    add esp, 4

    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax
    popad
    add esp, 8
    iret

; =============================================================================
; smp_irq_tlb - "drop your TLB" from the holder of the kernel's lock (0.321)
;
; ! NO bkl_entra HERE. The sender holds the lock and waits for the answer: a
; receiver that queued for the lock would wait for the sender for ever. The
; C side (smp_tlb_ricevi in smp.c) reloads CR3, clears its flag and sends
; the EOI, touching nothing shared. From ring 3 or from the kernel alike.
; =============================================================================
extern smp_tlb_ricevi
global smp_irq_tlb
smp_irq_tlb:
    pushad
    mov ax, ds
    push eax
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    cld
    CHIUDI_UTENTE
    call smp_tlb_ricevi
    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax
    popad
    iret

; smp_ap_salta(pila, funzione): il processore in piu' lascia la pila del
; trampolino per quella del suo compito d'ozio e ci chiama `funzione`, che non
; torna.
global smp_ap_salta
smp_ap_salta:
    mov eax, [esp + 4]
    mov ecx, [esp + 8]
    mov esp, eax
    xor ebp, ebp
    call ecx
.fermo:
    cli
    hlt
    jmp .fermo

section .note.GNU-stack noalloc noexec nowrite progbits
