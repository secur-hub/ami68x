; A WHDLoad Slave of ami68x's own for its states (the toolbar's "Save
; state" and "Load state"; tests/run_whd.sh). The picture depends on all
; the machine's state: the vertical blank interrupt counts frames in
; ExpMem and paints the top of the screen from the count, Custom1 and CIA-A
; timer A (running all the time); the main loop counts in D5 and leaves it
; in a copper list, which paints the bottom half. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself: the test saves
; a state at frame 30 with Custom1=0, then in another run with Custom1=1
; loads it at frame 10, and frame 60 must be the same as in the first run
; (and not as in a run with Custom1=1 and no state).

resload_Control		= 52
WHDLTAG_CUSTOM1_GET	= $88000007

BASEMEM	= $20000
COPPER	= $3000
MODE	= $100				; Custom1, kept in chip memory

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	17			; ws_Version
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	BASEMEM			; ws_BaseMemSize
	dc.l	0			; ws_ExecInstall
	dc.w	start-base		; ws_GameLoader
	dc.w	0			; ws_CurrentDir
	dc.w	0			; ws_DontCache
	dc.b	0			; ws_keydebug
	dc.b	$59			; ws_keyexit = F10
expmem	dc.l	$10000			; ws_ExpMem (WHDLoad writes its address here)
	dc.w	name-base		; ws_name
	dc.w	copy-base		; ws_copy
	dc.w	info-base		; ws_info
	dc.w	0			; ws_kickname
	dc.l	0			; ws_kicksize
	dc.w	0			; ws_kickcrc
	dc.w	0			; ws_config

name	dc.b	"ami68x state test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/state.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d0
	lea	(12,a7),a7
	and.w	#1,d0
	move.w	d0,MODE

	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off
	move.l	(expmem,pc),a0
	clr.l	(a0)			; the frame count, in ExpMem

	lea	(coplist,pc),a0
	lea	COPPER,a1
	moveq	#(coplist_end-coplist)/2-1,d0
.cop	move.w	(a0)+,(a1)+
	dbf	d0,.cop

	; CIA-A timer A: continuous, from $1234
	lea	$bfe001,a1
	move.b	#$34,($400,a1)
	move.b	#$12,($500,a1)
	move.b	#$11,($e00,a1)		; START, LOAD

	lea	(vbl,pc),a0
	move.l	a0,$6c
	move.w	#0,($100,a6)		; BPLCON0: no planes, the background only
	move.l	#COPPER,($80,a6)
	move.w	d0,($88,a6)
	move.w	#$8280,($96,a6)		; DMA on: the copper
	move.w	#$c020,($9a,a6)		; VERTB
	move.w	#$2000,sr

	moveq	#0,d5
.loop	addq.l	#1,d5
	move.w	d5,d0
	lsr.w	#4,d0
	and.w	#$0f0f,d0
	move.w	d0,COPPER+6		; the colour the copper writes at line $a0
	bra.s	.loop

; the vertical blank: COLOR00 from the count, Custom1 and the timer
vbl	movem.l	d0-d1/a0,-(a7)
	move.l	(expmem,pc),a0
	addq.l	#1,(a0)
	move.l	(a0),d0
	and.w	#$00f,d0		; blue: the count
	move.b	$bfe401,d1		; timer A low
	and.w	#$0f0,d1		; green: the timer
	or.w	d1,d0
	tst.w	MODE
	beq.s	.m0
	or.w	#$f00,d0		; red: Custom1
.m0	move.w	d0,$dff180
	move.w	#$0020,$dff09c
	move.w	#$0020,$dff09c
	movem.l	(a7)+,d0-d1/a0
	rte

coplist	dc.w	$a001,$fffe		; line $a0
	dc.w	$0180,$0000		; COLOR00, from the main loop
	dc.w	$ffff,$fffe
coplist_end
