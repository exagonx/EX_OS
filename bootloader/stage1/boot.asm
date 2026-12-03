; =============================================================================
; bootloader/stage1/boot.asm — EX-OS Stage 1 Boot Sector (512 byte esatti)
; Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
; SPDX-License-Identifier: GPL-2.0-or-later
;
; Layout di caricamento (NO overlap):
;   - Root dir : 14 settori, LBA 19  -> 0x7E00 .. 0x9A00
;   - FAT1     :  9 settori, LBA  1  -> 0xA000 .. 0xB200  (caricata DOPO la
;                  root dir, quindi non viene sovrascritta)
;   - LOADER.BIN -> 0x0500 (segue la catena FAT a 0xA000)
;
; Prima del far jump a 0x0000:0x0500 viene inizializzata la porta seriale
; COM1 (0x3F8, 115200 8N1) cosi' Stage 2 puo' usarla immediatamente per il
; debug.
; =============================================================================
; ! LA MISURA DEL DISCHETTO SI SCEGLIE A COSTRUZIONE (10 ottobre 2026). Di serie
; e' 1,44 MB e questo file si assembla identico a prima. Con -DDISCHETTO=288
; e' un 2,88 MB: 36 settori per traccia.
; ! DAL 3 DICEMBRE 2026 IL 2,88 E' QUELLO STANDARD, TUTTO: cluster di DUE
; settori, FAT di 9, radice di 240 voci (15 settori), dati dal settore 34.
; Prima i cluster erano di uno e la FAT12 (al piu' 4084 cluster) ne lasciava
; usare 2 MB: col kernel a 520 KB la chiavetta a 64 bit non ci stava piu'
; ("Disk full"), e l'utente ha scelto il 2,88 intero. Stage 2 (loader.asm) ha
; le stesse costanti, e tools/mkchiave.sh formatta con gli stessi numeri.
%ifndef DISCHETTO
%define DISCHETTO 144
%endif
%if DISCHETTO = 288
%define F_SPT   36
%define F_SPF   9
%define F_TOT   5760            ; 1 + 2*9 + 15 + 2863 cluster da 2 settori
%define F_SPC   2               ; settori per cluster
%define F_SHC   1               ; log2(F_SPC)
%define F_RENT  240             ; voci della radice
%else
%define F_SPT   18
%define F_SPF   9
%define F_TOT   2880
%define F_SPC   1
%define F_SHC   0
%define F_RENT  224
%endif
%define F_RSEC  (F_RENT * 32 / 512)         ; 14 (1,44) o 15 (2,88)
%define F_ROOT  (1 + 2 * F_SPF)             ; 19
%define F_DATA  (F_ROOT + F_RSEC)           ; 33 (1,44) o 34 (2,88)

[BITS 16]
[ORG 0x7C00]

        jmp short _start
        nop

; ---- BPB FAT12 1.44MB --------------------------------------------------
        db 'EXOS    '   ; OEM name (8 byte)
        dw 512          ; BytesPerSector
        db F_SPC        ; SectorsPerCluster
        dw 1            ; ReservedSectors
        db 2            ; NumberOfFATs
        dw F_RENT       ; RootEntryCount
        dw F_TOT        ; TotalSectors16
        db 0xF0         ; MediaType
        dw F_SPF        ; SectorsPerFAT
        dw F_SPT        ; SectorsPerTrack
        dw 2            ; NumberOfHeads
        dd 0            ; HiddenSectors
        dd 0            ; TotalSectors32
        db 0x00         ; DriveNumber
        db 0            ; Reserved1
        db 0x29         ; BootSignature (extended BPB)
        dd 0xEA05EDA7   ; VolumeID
        db 'EX-OS      '; VolumeLabel (11 byte)
        db 'FAT12   '   ; FileSystemType (8 byte)

; ---- Entry point ---------------------------------------------------------
_start:
    cli
    xor  ax, ax
    mov  ds, ax
    mov  es, ax
    mov  ss, ax
    mov  sp, 0x7C00
    sti
    mov  [drv], dl

%ifdef GEOMETRIA_BIOS
    ; ! THE USB KEY BOOTED AS A HARD DISK (14 October 2026). A BIOS that
    ; emulates a USB stick as a hard disk (USB-HDD: many do it for anything
    ; above a few hundred MB) hands over DL = 0x80 and its own geometry,
    ; typically 63 sectors and 255 heads - not the floppy's 36 and 2 written
    ; in the BPB above. Reading with the floppy's numbers gives the wrong
    ; sectors from the second track on, LOADER.BIN is never found and this
    ; sector stops on its hlt without a word.
    ; ! AND THE BIOS'S OWN CHS NUMBERS ARE NOT TO BE TRUSTED EITHER: SeaBIOS
    ; took this 2.88 MB image as 72 sectors per track, which AH=08h cannot
    ; express (6 bits): it answered 8, and sector 25 was read from 217. So,
    ; from a hard disk, the reads are by LBA (INT 13h extensions, AH=42h, one
    ; sector at a time - every BIOS that boots USB as a hard disk has them);
    ; only if AH=41h says they are missing, CHS with the AH=08h geometry.
    ; As a floppy (DL < 0x80) nothing changes. Only the USB key images are
    ; assembled with GEOMETRIA_BIOS (Makefile, usb_caricatori).
    test dl, 0x80
    jz   .geo_fatta
    mov  ah, 0x41
    mov  bx, 0x55AA
    int  0x13
    jc   .geo_chs
    cmp  bx, 0xAA55
    jne  .geo_chs
    test cl, 1           ; "fixed disk access" subset: AH=42h is there
    jz   .geo_chs
    mov  byte [usa_lba], 1
    jmp  .geo_fatta
.geo_chs:
    mov  dl, [drv]
    mov  ah, 0x08
    int  0x13            ; CL[5:0] = sectors per track, DH = last head
    jc   .geo_fatta      ; no answer: keep the floppy's numbers
    and  cx, 0x3F
    jz   .geo_fatta
    mov  [g_spt], cx
    mov  dl, dh
    xor  dh, dh
    inc  dx
    mov  [g_teste], dx
.geo_fatta:
    xor  ax, ax          ; AH=08h may have changed ES (floppies return a table)
    mov  es, ax
%endif

    ; 1) Root dir a 0x7E00 (14 settori, LBA 19) — PRIMA
    mov  ax, F_ROOT
    mov  bx, 0x7E00
    mov  cx, F_RSEC
    call rsect

    ; 2) FAT1 a 0xA000 (9 settori, LBA 1) — DOPO, nessun overlap
    mov  ax, 1
    mov  bx, 0xA000
    mov  cx, F_SPF
    call rsect

    ; Cerca 'LOADER  BIN' nella root directory (224 entry da 32 byte)
    cld                  ; repe cmpsb richiede DF=0; int 13h non garantisce DF
    mov  di, 0x7E00
    mov  cx, F_RENT
.s:
    cmp  byte [di], 0
    je   halt
    cmp  byte [di], 0xE5
    je   .sk
    push cx
    push di
    mov  si, fname
    mov  cx, 11
    repe cmpsb
    pop  di
    pop  cx
    jz   .found
.sk:
    add  di, 32
    loop .s
    jmp  halt

.found:
    mov  ax, [di+26]    ; primo cluster di LOADER.BIN
    mov  bx, 0x0500     ; buffer destinazione (deve coincidere con ORG di
                         ; stage2 e con il jmp 0x0000:0x0500 piu' sotto)

.lp:
    cmp  ax, 0xFF8
    jae  .done
    cmp  ax, 2
    jb   .done
    push ax
    sub  ax, 2
%if F_SHC
    shl  ax, F_SHC       ; un cluster = F_SPC settori
%endif
    add  ax, F_DATA      ; LBA = (cluster-2)*F_SPC + F_DATA
    mov  cx, F_SPC
    call rsect           ; rsect (pusha/popa) ripristina BX al ritorno
    add  bx, 512 * F_SPC ; quindi il main loop avanza BX di un cluster
    pop  ax
    ; Prossimo cluster dalla FAT a 0xA000 (formula FAT12: offset = c + c/2)
    mov  si, ax
    mov  cx, ax
    shr  cx, 1
    add  si, cx
    add  si, 0xA000
    mov  cx, [si]
    test ax, 1
    jz   .ev
    shr  cx, 4
    jmp  .nx
.ev:
    and  cx, 0x0FFF
.nx:
    mov  ax, cx
    jmp  .lp

.done:
    ; ---- Init COM1 (0x3F8, 115200 8N1, FIFO, RTS/DTR) per Stage 2 -------
    mov  dx, 0x3F9
    xor  al, al
    out  dx, al          ; IER = 0
    mov  dx, 0x3FB
    mov  al, 0x80
    out  dx, al          ; DLAB = 1
    mov  dx, 0x3F8
    mov  al, 1
    out  dx, al          ; divisor low  -> 115200 baud
    mov  dx, 0x3F9
    xor  al, al
    out  dx, al          ; divisor high
    mov  dx, 0x3FB
    mov  al, 3
    out  dx, al          ; 8N1, DLAB = 0
    mov  dx, 0x3FA
    mov  al, 0xC7
    out  dx, al          ; FIFO enable, clear, 14-byte threshold
    mov  dx, 0x3FC
    mov  al, 0x0B
    out  dx, al          ; RTS, DTR, OUT2

    mov  dl, [drv]
    jmp  0x0000:0x0500   ; salta a Stage 2

; ---------------------------------------------------------------------------
; rsect: legge CX settori da LBA AX a ES:BX (CHS via INT 13h/AH=02)
; pusha/popa: tutti i registri (incluso BX) sono ripristinati al ritorno.
; ---------------------------------------------------------------------------
rsect:
    pusha
.rl:
%ifdef GEOMETRIA_BIOS
    cmp  byte [usa_lba], 0
    je   .chs
    push cx
    push ax
    mov  [dap_lba], ax
    mov  [dap_off], bx
    mov  si, dap
    mov  ah, 0x42
    mov  dl, [drv]
    int  0x13
    jc   halt
    pop  ax
    pop  cx
    add  bx, 512
    inc  ax
    loop .rl
    popa
    ret
.chs:
%endif
    push cx
    push ax
    xor  dx, dx
%ifdef GEOMETRIA_BIOS
    mov  cx, [g_spt]
%else
    mov  cx, F_SPT
%endif
    div  cx              ; AX = LBA/18 (traccia), DX = LBA%18
    inc  dx              ; DX = settore (1-based)
    mov  si, dx          ; salva il settore in SI (la prossima div lo
                         ; sovrascriverebbe se restasse in DX/CX)
    xor  dx, dx
%ifdef GEOMETRIA_BIOS
    mov  cx, [g_teste]   ; (cylinder < 256: the image is 5760 sectors)
%else
    mov  cx, 2
%endif
    div  cx              ; AX = cilindro, DX = testina
    mov  ch, al          ; CH = cilindro
    mov  dh, dl          ; DH = testina
    mov  ax, si          ; AX = settore (salvato)
    mov  cl, al          ; CL = settore (1-based)
    mov  ah, 0x02
    mov  al, 1
    mov  dl, [drv]
    int  0x13
    jc   .err
    add  bx, 512
    pop  ax
    inc  ax
    pop  cx
    loop .rl
    popa
    ret
.err:
    pop  ax
    pop  cx
    popa
halt:
    cli
    hlt
    jmp  halt

fname  db 'LOADER  BIN'
drv    db 0
%ifdef GEOMETRIA_BIOS
g_spt   dw F_SPT
g_teste dw 2
usa_lba db 0
; the Disk Address Packet of AH=42h: 16 bytes, one sector, segment 0
dap     db 16, 0
        dw 1
dap_off dw 0
        dw 0
dap_lba dd 0, 0
%endif

times 510-($ - $$) db 0
dw 0xAA55
