; prova.library: a small shared library in 68k assembler, loaded from LIBS:
; by ami68x through its RomTag (RTF_AUTOINIT), like ramlib does.
; vasmm68k_mot -Fhunkexe -nosym -o prova.library provalib.s

LIB_OPENCNT = 32
LIB_SIZE    = 34
pl_SysBase  = LIB_SIZE
pl_SegList  = LIB_SIZE+4
pl_Calls    = LIB_SIZE+8
pl_SIZEOF   = LIB_SIZE+12

        section code,code

        moveq   #-1,d0                  ; not a program
        rts

romtag: dc.w    $4afc                   ; RTC_MATCHWORD
        dc.l    romtag
        dc.l    endskip
        dc.b    $80                     ; RTF_AUTOINIT
        dc.b    2                       ; version
        dc.b    9                       ; NT_LIBRARY
        dc.b    0                       ; priority
        dc.l    libname
        dc.l    idstring
        dc.l    inittab

libname:  dc.b  "prova.library",0
idstring: dc.b  "prova.library 2.1 (15.12.2026)",13,10,0
msg:      dc.b  "ciao dal codice 68k",0
msglen  = *-msg
        even

inittab:
        dc.l    pl_SIZEOF
        dc.l    functable
        dc.l    datatable
        dc.l    initroutine

functable:                              ; word offsets relative to the table
        dc.w    -1
        dc.w    Open-functable,Close-functable,Expunge-functable,Null-functable
        dc.w    Somma-functable,Saluta-functable,Conta-functable
        dc.w    -1

datatable:                              ; InitStruct commands (exec/initializers.i)
        dc.b    $a0,8,9,0               ; INITBYTE LN_TYPE,NT_LIBRARY
        dc.b    $80,10                  ; INITLONG LN_NAME,libname
        dc.l    libname
        dc.b    $a0,14,6,0              ; INITBYTE LIB_FLAGS,LIBF_SUMUSED|LIBF_CHANGED
        dc.b    $90,20                  ; INITWORD LIB_VERSION,2
        dc.w    2
        dc.b    $90,22                  ; INITWORD LIB_REVISION,1
        dc.w    1
        dc.b    $80,24                  ; INITLONG LIB_IDSTRING,idstring
        dc.l    idstring
        dc.l    0

; d0 = library, a0 = segment list, a6 = SysBase
initroutine:
        move.l  a5,-(sp)
        move.l  d0,a5
        move.l  a6,pl_SysBase(a5)
        move.l  a0,pl_SegList(a5)
        clr.l   pl_Calls(a5)
        move.l  (sp)+,a5
        rts

Open:   addq.w  #1,LIB_OPENCNT(a6)
        bclr    #3,14(a6)               ; LIBF_DELEXP
        move.l  a6,d0
        rts

Close:  subq.w  #1,LIB_OPENCNT(a6)
        moveq   #0,d0
        rts

Expunge:
Null:   moveq   #0,d0
        rts

; LONG Somma(LONG a, LONG b) (d0/d1)
Somma:  add.l   d1,d0
        addq.l  #1,pl_Calls(a6)
        rts

; void Saluta(char *buffer) (a0): calls exec CopyMem
Saluta: move.l  a6,-(sp)
        addq.l  #1,pl_Calls(a6)
        move.l  a0,a1
        lea     msg(pc),a0
        moveq   #msglen,d0
        move.l  pl_SysBase(a6),a6
        jsr     -624(a6)                ; CopyMem
        move.l  (sp)+,a6
        rts

; LONG Conta(void)
Conta:  move.l  pl_Calls(a6),d0
        rts

endskip:
