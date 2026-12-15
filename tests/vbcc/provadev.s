; prova.device: a minimal exec device in 68k assembler, loaded from DEVS:.
; CMD_READ copies a message into io_Data; anything else is IOERR_NOCMD.
; vasmm68k_mot -Fhunkexe -nosym -o prova.device provadev.s

LIB_OPENCNT = 32
pd_SysBase  = 34
pd_SIZEOF   = 38
IO_COMMAND  = 28
IO_FLAGS    = 30
IO_ERROR    = 31
IO_ACTUAL   = 32
IO_LENGTH   = 36
IO_DATA     = 40

        section code,code
        moveq   #-1,d0
        rts

romtag: dc.w    $4afc
        dc.l    romtag,endskip
        dc.b    $80,1,3,0               ; RTF_AUTOINIT, version 1, NT_DEVICE
        dc.l    devname,idstring,inittab

devname:  dc.b  "prova.device",0
idstring: dc.b  "prova.device 1.0",13,10,0
msg:      dc.b  "dati dal device 68k",0
msglen  = *-msg
        even

inittab: dc.l   pd_SIZEOF,functable,datatable,initroutine
functable:
        dc.l    Open,Close,Expunge,Null,BeginIO,AbortIO,-1
datatable:
        dc.b    $a0,8,3,0               ; LN_TYPE = NT_DEVICE
        dc.b    $80,10
        dc.l    devname
        dc.b    $90,20
        dc.w    1
        dc.l    0

initroutine:
        move.l  d0,a0
        move.l  a6,pd_SysBase(a0)
        rts

; a1 = IORequest, d0 = unit
Open:   tst.l   d0
        bne.s   .bad                    ; only unit 0
        addq.w  #1,LIB_OPENCNT(a6)
        clr.b   IO_ERROR(a1)
        rts
.bad:   move.b  #-1,IO_ERROR(a1)        ; IOERR_OPENFAIL
        rts

Close:  subq.w  #1,LIB_OPENCNT(a6)
Expunge:
Null:   moveq   #0,d0
        rts

AbortIO: moveq  #0,d0
        rts

BeginIO:
        movem.l a2/a6,-(sp)
        move.l  a1,a2
        clr.b   IO_ERROR(a2)
        cmp.w   #2,IO_COMMAND(a2)       ; CMD_READ
        bne.s   .nocmd
        move.l  IO_LENGTH(a2),d0
        cmp.l   #msglen,d0
        bls.s   .len
        moveq   #msglen,d0
.len:   move.l  d0,IO_ACTUAL(a2)
        lea     msg(pc),a0
        move.l  IO_DATA(a2),a1
        move.l  pd_SysBase(a6),a6
        jsr     -624(a6)                ; CopyMem
        bra.s   .done
.nocmd: move.b  #-3,IO_ERROR(a2)        ; IOERR_NOCMD
        move.l  pd_SysBase(a6),a6
.done:  btst    #0,IO_FLAGS(a2)         ; IOF_QUICK: nothing to reply
        bne.s   .out
        move.l  a2,a1                   ; a6 is SysBase on both paths
        jsr     -378(a6)                ; ReplyMsg
.out:   movem.l (sp)+,a2/a6
        rts
endskip:
