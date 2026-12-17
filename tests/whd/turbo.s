; A WHDLoad Slave of ami68x's own for the option Turbo (tests/run_whd.sh).
; Custom1 says how many times faster than an A500's 68000 it expects the
; CPU to be (0 or 1: an A500's). With the interrupts off it waits for a
; vertical blank (INTREQR VERTB), then counts the turns of a loop during
; 10 frames: the chips keep their time with Turbo, so the count grows with
; the CPU. On an A500's 68000 a turn is 34 cycles (cputime.c), 41787 turns
; in 10 PAL frames; the count must be Custom1 times that, within 5 %.
; Built with vasm (vasmm68k_mot -Fhunkexe -nosym). It ends with
; TDREASON_OK, or a failed check with TDREASON_FAILMSG.

resload_Abort		= 4
resload_Control		= 52

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

WHDLTAG_CUSTOM1_GET	= $88000007

TURNS	= 41787				; 10 PAL frames on an A500's 68000

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	$10000			; ws_BaseMemSize
	dc.l	0			; ws_ExecInstall
	dc.w	start-base		; ws_GameLoader
	dc.w	0			; ws_CurrentDir
	dc.w	0			; ws_DontCache
	dc.b	0			; ws_keydebug
	dc.b	$59			; ws_keyexit = F10
	dc.l	0			; ws_ExpMem
	dc.w	name-base		; ws_name
	dc.w	copy-base		; ws_copy
	dc.w	info-base		; ws_info
	dc.w	0			; ws_kickname
	dc.l	0			; ws_kicksize
	dc.w	0			; ws_kickcrc
	dc.w	0			; ws_config

name	dc.b	"ami68x Turbo test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/turbo.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1: the speed expected
	lea	(12,a7),a7
	tst.l	d7
	bne.s	.k
	moveq	#1,d7
.k	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off
	move.w	#$0020,($9c,a6)		; VERTB cleared
.w0	btst	#5,($1f,a6)		; a vertical blank
	beq.s	.w0
	move.w	#$0020,($9c,a6)
	moveq	#0,d0			; the turns
	moveq	#9,d2			; 10 frames
.loop	addq.l	#1,d0
	btst	#5,($1f,a6)
	beq.s	.loop
	move.w	#$0020,($9c,a6)
	dbf	d2,.loop

	move.l	#TURNS,d1		; what is expected
	mulu	d7,d1
	move.l	d1,d3			; 5 % of it
	divu	#20,d3
	and.l	#$ffff,d3
	move.l	d1,d4
	sub.l	d3,d4
	lea	(t_slow,pc),a0
	cmp.l	d4,d0
	blo.s	fail
	add.l	d3,d1
	lea	(t_fast,pc),a0
	cmp.l	d1,d0
	bhi.s	fail
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

fail	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

t_slow	dc.b	"the CPU is slower than Custom1 says",0
t_fast	dc.b	"the CPU is faster than Custom1 says",0
	even
