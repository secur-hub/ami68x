; Kickstart 1.x programs as MetaComCo's ABasiC (1985): AmigaDOS's BCPL
; routines called at -28 in dos.library with D0 = the global, the CON:
; handler started on the program's own window (RAW with dn_Startup = -1),
; its port put in pr_ConsoleTask, then Open("*").
; The test adds a second HUNK_END after the code hunk, as ABasiC's linker
; did: the data hunk must still be number 1.
; Output (stdout): "console: ok", "letto: x", "fine"; exit code 0.
        section code,code
start:  move.l  4.w,a6
        lea     dosname(pc),a1
        jsr     -408(a6)                ; OldOpenLibrary
        move.l  d0,dosbase
        lea     intname(pc),a1
        jsr     -408(a6)
        move.l  d0,intbase
        move.l  dosbase,a6
        jsr     -60(a6)                 ; Output
        move.l  d0,stdout
        move.l  intbase,a6
        lea     newwin,a0
        jsr     -204(a6)                ; OpenWindow
        move.l  d0,window
        beq     fail
        ; the device node of "CON"
        move.l  #conname,d1
        lsr.l   #2,d1
        moveq   #$7C,d0
        move.l  dosbase,a6
        jsr     -28(a6)
        tst.l   d0
        beq     fail
        move.l  d0,d1
        lsl.l   #2,d0
        move.l  d0,a2
        move.l  #-1,$1C(a2)             ; dn_Startup: RAW
        move.l  window,d2
        moveq   #$70,d0
        jsr     -28(a6)                 ; its handler, on our window
        clr.l   $1C(a2)
        move.l  d0,conport
        beq     fail
        sub.l   a1,a1
        move.l  4.w,a6
        jsr     -294(a6)                ; FindTask(NULL)
        move.l  d0,a0
        move.l  conport,164(a0)         ; pr_ConsoleTask
        move.l  dosbase,a6
        move.l  #star,d1
        move.l  #1005,d2
        jsr     -30(a6)                 ; Open("*", MODE_OLDFILE)
        move.l  d0,confh
        beq     fail
        move.l  confh,d1
        move.l  #ciao,d2
        moveq   #ciaolen,d3
        jsr     -48(a6)                 ; Write
        cmp.l   #ciaolen,d0
        bne     fail
        move.l  stdout,d1
        move.l  #okmsg,d2
        moveq   #oklen,d3
        jsr     -48(a6)
        move.l  confh,d1
        move.l  #buf+7,d2
        moveq   #1,d3
        jsr     -42(a6)                 ; Read: one key, at once (RAW)
        cmp.l   #1,d0
        bne     fail
        move.l  stdout,d1
        move.l  #buf,d2
        moveq   #9,d3
        jsr     -48(a6)
        move.l  confh,d1
        jsr     -36(a6)                 ; Close
        move.l  conport,d2              ; sendpkt(-, port, ACTION_END)
        move.l  #1007,d3
        moveq   #$30,d0
        jsr     -28(a6)
        move.l  intbase,a6
        move.l  window,a0
        jsr     -72(a6)                 ; CloseWindow
        move.l  dosbase,a6
        move.l  stdout,d1
        move.l  #fine,d2
        moveq   #5,d3
        jsr     -48(a6)
        moveq   #0,d0
        rts
fail:   moveq   #20,d0
        rts
dosname: dc.b   "dos.library",0
intname: dc.b   "intuition.library",0

        section data,data
        cnop    0,4
conname: dc.b   3,"CON"
star:   dc.b    "*",0
ciao:   dc.b    "ABasiC-style console",10
ciaolen = *-ciao
okmsg:  dc.b    "console: ok",10
oklen = *-okmsg
buf:    dc.b    "letto: ?",10
fine:   dc.b    "fine",10
        cnop    0,2
newwin: dc.w    20,20,300,100
        dc.b    0,1
        dc.l    0                       ; IDCMP
        dc.l    $100E                   ; WFLG_DRAGBAR|DEPTHGADGET|CLOSEGADGET|ACTIVATE
        dc.l    0,0,wtitle,0,0
        dc.w    100,50,640,400
        dc.w    1                       ; WBENCHSCREEN
wtitle: dc.b    "BCPL",0
        cnop    0,4
dosbase: dc.l   0
intbase: dc.l   0
stdout: dc.l    0
window: dc.l    0
conport: dc.l   0
confh:  dc.l    0
