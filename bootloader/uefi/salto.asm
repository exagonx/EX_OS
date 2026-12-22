; =============================================================================
; bootloader/uefi/salto.asm - from the firmware's 64 bits to the kernel's 32
;
; Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
; SPDX-License-Identifier: GPL-2.0-or-later
;
; Voce 192. The 64-bit kernel starts in 32-bit protected mode, paging off, as
; Stage 2 leaves it (kernel/arch/x86_64/entry.asm). bootx64.c copies this
; piece to a page below 4 GB, after ExitBootServices, and calls it:
;   rcx = where the piece is, rdx = the list of copies {u32 from, to, bytes},
;   ended by bytes = 0.
; ! THE COPIES ARE DONE HERE, WITH PAGING OFF: 1 MB is where the kernel goes
; and may be where the firmware keeps the very page tables we run on. Copy
; from 64 bit and one fine board will saw off its own damn branch.
; =============================================================================
BITS 64
section .text
global salto_inizio
global salto_fine
salto_inizio:
    cli
    cld
    mov  ebx, ecx
    mov  esi, edx
    lea  eax, [rbx + gdt - salto_inizio]
    mov  [rbx + gdt_punt - salto_inizio + 2], eax
    lgdt [rbx + gdt_punt - salto_inizio]
    lea  esp, [rbx + 4096]
    push qword 0x08
    lea  rax, [rbx + trentadue - salto_inizio]
    push rax
    retfq
BITS 32
trentadue:
    mov  ax, 0x10
    mov  ds, ax
    mov  es, ax
    mov  ss, ax
    mov  fs, ax
    mov  gs, ax
    mov  eax, cr0
    and  eax, 0x7FFEFFFF            ; PG off (long mode with it), WP off
    mov  cr0, eax
    xor  eax, eax
    mov  cr3, eax
    mov  cr4, eax                   ; no PAE, PCIDE, LA57, CET: entry.asm sets its own
    mov  ecx, 0xC0000080
    rdmsr
    and  eax, ~0x100                ; LME
    wrmsr
.copia:
    mov  ecx, [esi + 8]
    jecxz .via
    push esi
    mov  edi, [esi + 4]
    mov  esi, [esi]
    rep  movsb
    pop  esi
    add  esi, 12
    jmp  .copia
.via:
    mov  esp, 0x7C00
    mov  eax, 0x100000
    jmp  eax
align 8
gdt:
    dq 0
    dq 0x00CF9A000000FFFF           ; 0x08 code, 32 bit, flat
    dq 0x00CF92000000FFFF           ; 0x10 data
gdt_punt:
    dw 23
    dq 0
salto_fine:
