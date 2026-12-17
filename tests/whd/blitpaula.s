; A WHDLoad Slave of ami68x's own for M7 under ami68x --whdload
; (tests/run_whd.sh): the blitter's time (BBUSY, the BLIT interrupt with
; STOP), its data (a clear and a shifted copy), Paula's audio DMA on the
; emulated clock (the AUD0 interrupt with STOP, its rate), the joystick
; (JOY1DAT, fire on CIA-A, ReadJoyPort) and the mouse (JOY0DAT, its button,
; ReadJoyPort with RJPF_WANTMOUSE), and the CPU's time: a loop of NOP and
; DBF, 14 cycles a turn on a 68000, measured in lines of 454 cycles.
; Built with vasm (vasmm68k_mot -Fhunkexe -nosym). Run with
; AMI68X_WHDJOY="5:1,10:18" (right at frame 5; up and fire at frame 10)
; and AMI68X_WHDMOUSE="15:10/-5/1" (the mouse moves by 10, -5 at frame 15
; with the left button down); AMI68X_WHDWAV gets the square wave of
; channel 0 (2216.8 Hz), which the test measures.
; A failed check ends it with TDREASON_FAILMSG; all good: TDREASON_OK.

resload_Abort		= 4
resload_ReadJoyPort	= 140

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

BASEMEM	= $20000
BUF	= $8000			; 20 words x 100 lines for the blits
SRC	= $C000
SND	= $D000			; 8 bytes of square wave
B_N	= $2000			; BLIT interrupts (word)
A_N	= $2002			; AUD0 interrupts (word)
LINE1	= $2004			; the line of the first AUD0 interrupt (word)
LINE10	= $2006			; the line of the tenth (word)

BAD	macro
	lea	(\1,pc),a0
	bra	fail
	endm

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	BASEMEM			; ws_BaseMemSize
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

name	dc.b	"ami68x blitter, Paula and ports test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/blitpaula.s",0
	even

start	move.l	a0,a5			; A5 = resload
	lea	$dff000,a6
	move.w	#$7fff,($9a,a6)
	move.w	#$7fff,($9c,a6)
	move.w	#$7fff,($96,a6)
	clr.w	B_N.w
	clr.w	A_N.w
	lea	(h_blit,pc),a0
	move.l	a0,$6c.w
	lea	(h_aud,pc),a0
	move.l	a0,$70.w

	; ---- the CPU's time: 8000 x (NOP 4 + DBF 10) = 112000 cycles, 246.7 lines ----
.cw	bsr	getline
	cmp.w	#20,d0
	bne.s	.cw
	move.w	#8000-1,d1
.cl	nop
	dbf	d1,.cl
	bsr	getline
	sub.w	#20,d0
	cmp.w	#240,d0
	blo.s	.cbad
	cmp.w	#254,d0
	bls.s	.blit
.cbad	BAD	t_cpu

	; ---- the blitter: a clear of 20 x 100 words, BBUSY while it runs ----
.blit
	lea	BUF,a0
	move.w	#2000-1,d0
.fill	move.w	#$ffff,(a0)+
	dbf	d0,.fill
	move.w	#$8240,($96,a6)		; DMAEN BLTEN
	move.w	#$0100,($40,a6)		; BLTCON0: D only, minterm 0
	clr.w	($42,a6)		; BLTCON1
	move.l	#BUF,($54,a6)		; BLTDPT
	clr.w	($66,a6)		; BLTDMOD
	move.w	#(100<<6)|20,($58,a6)	; BLTSIZE: starts it (8008 cycles)
	btst	#14-8,($2,a6)		; DMACONR BBUSY
	bne.s	.busy
	BAD	t_bbusy
.busy	moveq	#0,d1
.wait	addq.l	#1,d1
	btst	#14-8,($2,a6)
	bne.s	.wait
	cmp.l	#3,d1			; not over at once...
	bhs.s	.long
	BAD	t_bshort
.long	cmp.l	#100,d1			; ...nor waited for ever (time goes on while it is polled)
	bls.s	.notlong
	BAD	t_blong
.notlong
	nop
	btst	#6,($1f,a6)		; INTREQR BLIT
	bne.s	.irq
	BAD	t_bint
.irq	lea	BUF,a0
	move.w	#2000-1,d0
.chk	tst.w	(a0)+
	bne.s	.bdata
	dbf	d0,.chk
	bra.s	.cleared
.bdata	BAD	t_bclear

	; ---- a copy A -> D shifted by 4 ----
.cleared
	move.w	#$1234,SRC
	move.w	#$0040,($9c,a6)
	move.w	#$49f0,($40,a6)		; BLTCON0: ASH 4, A and D, D = A
	clr.w	($42,a6)
	move.w	#$ffff,($44,a6)		; BLTAFWM
	move.w	#$ffff,($46,a6)		; BLTALWM
	move.l	#SRC,($50,a6)		; BLTAPT
	move.l	#BUF,($54,a6)
	clr.w	($64,a6)
	move.w	#(1<<6)|1,($58,a6)
.w2	btst	#14-8,($2,a6)
	bne.s	.w2
	cmp.w	#$0123,BUF
	beq.s	.copied
	BAD	t_bcopy

	; ---- the BLIT interrupt wakes STOP ----
.copied	move.w	#$0040,($9c,a6)
	move.w	#$c040,($9a,a6)		; INTEN BLIT
	move.w	#$0100,($40,a6)
	clr.w	($42,a6)
	move.l	#BUF,($54,a6)
	move.w	#(100<<6)|20,($58,a6)
	stop	#$2000
	move.w	#$0040,($9a,a6)
	cmp.w	#1,B_N.w
	beq.s	.audio
	BAD	t_bstop

	; ---- Paula: channel 0, 8 bytes of square wave, period 200 ----
.audio	move.l	#$7f7f7f7f,SND
	move.l	#$80808080,SND+4
	move.l	#SND,($a0,a6)		; AUD0LC
	move.w	#4,($a4,a6)		; AUD0LEN: words
	move.w	#200,($a6,a6)		; AUD0PER
	move.w	#64,($a8,a6)		; AUD0VOL
	move.w	#$0080,($9c,a6)
	move.w	#$c080,($9a,a6)		; INTEN AUD0
	move.w	#$8201,($96,a6)		; DMAEN AUD0EN
.await	stop	#$2000
	cmp.w	#10,A_N.w
	blo.s	.await
	move.w	#$0080,($9a,a6)
	; nine blocks of 1600 colour clocks: 28800 cycles, 63.4 lines
	move.w	LINE10.w,d0
	sub.w	LINE1.w,d0
	bpl.s	.pos
	add.w	#313,d0
.pos	cmp.w	#60,d0
	blo.s	.arate
	cmp.w	#67,d0
	bls.s	.sound
.arate	BAD	t_arate
.sound	move.l	#8000,d1		; some sound for the WAV: about 20 ms more
.play	subq.l	#1,d1
	bne.s	.play	move.w	#$0001,($96,a6)		; AUD0 off

	; ---- the joystick (port 1): right at frame 5 ----
	move.l	#3000000,d1
.jr	subq.l	#1,d1
	beq.s	.jrbad
	move.w	($c,a6),d0		; JOY1DAT
	cmp.w	#$0003,d0		; right: X1 and X0
	bne.s	.jr
	bra.s	.ju
.jrbad	BAD	t_jright
	; up and fire at frame 10
.ju	move.l	#3000000,d1
.ju2	subq.l	#1,d1
	beq.s	.jubad
	move.w	($c,a6),d0
	cmp.w	#$0100,d0		; up: Y0 only
	bne.s	.ju2
	btst	#7,$bfe001		; fire: CIA-A PRA bit 7 low
	beq.s	.jfire
	BAD	t_jfire
.jubad	BAD	t_jup
.jfire	moveq	#1,d0
	jsr	(resload_ReadJoyPort,a5)
	cmp.l	#$30400008,d0		; RJP_TYPE_JOYSTK, red, up
	beq.s	.mouse
	BAD	t_jrjp

	; ---- the mouse (port 0): 10, -5 and the left button at frame 15 ----
.mouse	move.l	#3000000,d1
.m2	subq.l	#1,d1
	beq.s	.mbad
	move.w	($a,a6),d0		; JOY0DAT
	cmp.w	#$fb0a,d0
	bne.s	.m2
	btst	#6,$bfe001		; left button: CIA-A PRA bit 6 low
	beq.s	.mbut
	BAD	t_mbut
.mbad	BAD	t_mmove
.mbut	move.l	#$40000000,d0		; RJPF_WANTMOUSE, port 0
	jsr	(resload_ReadJoyPort,a5)
	cmp.l	#$2040fb0a,d0		; RJP_TYPE_MOUSE, red, counters
	beq.s	.ok
	BAD	t_mrjp

.ok	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

; D0 = the beam's line (V8 from VPOSR, V7-V0 from VHPOSR)
getline	move.w	($4,a6),d0
	and.w	#1,d0
	lsl.w	#8,d0
	move.b	($6,a6),d0
	rts

; the interrupt handlers
h_blit	addq.w	#1,B_N.w
	move.w	#$0040,$dff09c
	rte

h_aud	movem.l	d0-d1,-(a7)
	addq.w	#1,A_N.w
	move.w	$dff004,d0		; VPOSR: V8
	and.w	#1,d0
	lsl.w	#8,d0
	move.b	$dff006,d0		; VHPOSR: V7-V0
	cmp.w	#1,A_N.w
	bne.s	.h10
	move.w	d0,LINE1.w
.h10	cmp.w	#10,A_N.w
	bne.s	.hx
	move.w	d0,LINE10.w
.hx	move.w	#$0080,$dff09c
	movem.l	(a7)+,d0-d1
	rte

fail	move.w	#$7fff,$dff09a
	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

t_cpu	dc.b	"the NOP/DBF loop took the wrong number of lines",0
t_bbusy	dc.b	"BBUSY not set right after BLTSIZE",0
t_bshort dc.b	"the blit was over at once",0
t_blong	dc.b	"waiting for the blit took too many reads",0
t_bint	dc.b	"no BLIT in INTREQR after the blit",0
t_bclear dc.b	"the blit did not clear the buffer",0
t_bcopy	dc.b	"the shifted copy is wrong",0
t_bstop	dc.b	"the BLIT interrupt did not come once",0
t_arate	dc.b	"AUD0 interrupts at the wrong rate",0
t_jright dc.b	"JOY1DAT: no right",0
t_jup	dc.b	"JOY1DAT: no up",0
t_jfire	dc.b	"no fire on CIA-A",0
t_jrjp	dc.b	"ReadJoyPort(1) wrong",0
t_mmove	dc.b	"JOY0DAT: the mouse did not move",0
t_mbut	dc.b	"no left button on CIA-A",0
t_mrjp	dc.b	"ReadJoyPort(0, WANTMOUSE) wrong",0
	even
