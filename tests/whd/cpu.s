; A WHDLoad Slave of ami68x's own for the CPU under ami68x --whdload (M4,
; tests/run_whd.sh): exceptions forwarded to the Slave's handlers by the
; WHDLF_Emul* flags (TRAP, privilege violation, division by zero, CHK,
; TRAPV, line-A, illegal), their 68020 frames, trace, the level 1 interrupt
; from INTENA/INTREQ and its mask, and STOP. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). A failed check ends it with
; TDREASON_FAILMSG; all good: TDREASON_OK. Custom1 picks a case that must
; stop it instead:
;   1  line-F without WHDLF_EmulLineF: TDREASON_EXCEPTION "Line-F Emulator"
;   2  a read of $F80000 (no ROM here): TDREASON_ACCESSFAULT
;   3  a level 1 interrupt before any vector is set: TDREASON_EXCEPTION
;   4  STOP with no interrupt enabled: ami68x stops (exit code 20)
;   5  line-F again, run with NoVBRMove: the handler at $2C gets it, OK
;   6  a write to chip memory past BaseMem: TDREASON_ACCESSFAULT

resload_Abort		= 4
resload_Control		= 52

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43
WHDLTAG_CUSTOM1_GET	= $88000007

BASEMEM	= $10000
SCR	= $2000			; what the handlers saw:
F_SR	= SCR			;  the stacked SR (word)
F_PC	= SCR+4			;  the stacked PC
F_FV	= SCR+8			;  format and vector offset (word)
F_IA	= SCR+12		;  format 2: the instruction's address
F_N	= SCR+16		;  how many exceptions (word)
F_HSR	= SCR+18		;  SR inside the interrupt handler (word)

BAD	macro
	lea	(\1,pc),a0
	bra	fail
	endm

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	dc.w	(1<<1)|(1<<2)|(1<<7)|(1<<8)|(1<<9)|(1<<10)|(1<<14)|(1<<15)
					; ws_Flags: NoError EmulTrap EmulLineA EmulTrapV
					; EmulChk EmulPriv EmulDivZero EmulIllegal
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

name	dc.b	"ami68x CPU test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/cpu.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1
	addq.l	#8,a7
	addq.l	#4,a7
	lea	$dff000,a6

	cmp.l	#3,d7			; an interrupt, its vector still $CCCCCCCC
	bne	.c3
	move.w	#$c004,($9a,a6)		; INTENA: master, SOFT
	move.w	#$8004,($9c,a6)		; INTREQ: SOFT
	nop
	BAD	t_c3

.c3	lea	(h_skip,pc),a0		; the vectors
	move.l	a0,$10.w		; illegal
	move.l	a0,$20.w		; privilege violation
	move.l	a0,$28.w		; line-A
	move.l	a0,$2c.w		; line-F (NoVBRMove only)
	lea	(h_frame,pc),a0
	move.l	a0,$14.w		; division by zero
	move.l	a0,$18.w		; CHK
	move.l	a0,$1c.w		; TRAPV
	move.l	a0,$80.w		; TRAP #0
	lea	(h_super,pc),a0
	move.l	a0,$84.w		; TRAP #1: back to supervisor mode
	lea	(h_trace,pc),a0
	move.l	a0,$24.w
	lea	(h_level1,pc),a0
	move.l	a0,$64.w

	cmp.l	#1,d7
	beq	linef
	cmp.l	#5,d7
	beq	linef
	cmp.l	#2,d7
	bne	.c2
	tst.l	$f80000
	BAD	t_c2
.c2	cmp.l	#4,d7
	bne	.c4
	stop	#$2000
	BAD	t_c4
.c4	cmp.l	#6,d7
	bne	.c6
	move.w	#1,BASEMEM+$100
	BAD	t_c6
.c6

; --- TRAP #0: format 0, the PC after it, supervisor mode kept
	clr.w	F_N.w
	trap	#0
.t0	cmp.w	#1,F_N.w
	bne	.trapbad
	cmp.w	#$0080,F_FV.w
	bne	.trapbad
	lea	(.t0,pc),a0
	cmp.l	F_PC.w,a0
	bne	.trapbad
	move.w	F_SR.w,d0
	and.w	#$2000,d0
	bne	.trapok
.trapbad BAD	t_trap
.trapok

; --- user mode: a privileged instruction, then TRAP #1 back
	move.w	#$0000,sr
	clr.w	F_N.w
.pv	move.l	a0,usp			; privileged: skipped by the handler
	cmp.w	#1,F_N.w
	bne	.privbad
	cmp.w	#$0020,F_FV.w
	bne	.privbad
	lea	(.pv,pc),a0
	cmp.l	F_PC.w,a0
	bne	.privbad
	move.w	F_SR.w,d0
	and.w	#$2000,d0
	bne	.privbad
	trap	#1
	move	sr,d0
	and.w	#$ff00,d0
	cmp.w	#$2000,d0
	beq	.privok
.privbad BAD	t_priv
.privok

; --- division by zero: format 2, the PC after it, the instruction's address
	clr.w	F_N.w
	moveq	#0,d1
.dz	divu	d1,d0
.dz2	cmp.w	#1,F_N.w
	bne	.dzbad
	cmp.w	#$2014,F_FV.w
	bne	.dzbad
	lea	(.dz2,pc),a0
	cmp.l	F_PC.w,a0
	bne	.dzbad
	lea	(.dz,pc),a0
	cmp.l	F_IA.w,a0
	beq	.dzok
.dzbad	BAD	t_divz
.dzok

; --- CHK: format 2, vector 6
	clr.w	F_N.w
	moveq	#-1,d0
.ck	chk	#5,d0
	cmp.w	#1,F_N.w
	bne	.ckbad
	cmp.w	#$2018,F_FV.w
	bne	.ckbad
	lea	(.ck,pc),a0
	cmp.l	F_IA.w,a0
	beq	.ckok
.ckbad	BAD	t_chk
.ckok

; --- TRAPV with V set: format 2, vector 7
	clr.w	F_N.w
	move	#2,ccr
	trapv
	cmp.w	#1,F_N.w
	bne	.tvbad
	cmp.w	#$201c,F_FV.w
	beq	.tvok
.tvbad	BAD	t_trapv
.tvok

; --- line-A and ILLEGAL: the PC of the instruction itself
	clr.w	F_N.w
.la	dc.w	$a123
	cmp.w	#1,F_N.w
	bne	.labad
	cmp.w	#$0028,F_FV.w
	bne	.labad
	lea	(.la,pc),a0
	cmp.l	F_PC.w,a0
	beq	.laok
.labad	BAD	t_linea
.laok	clr.w	F_N.w
	illegal
	cmp.w	#1,F_N.w
	bne	.ilbad
	cmp.w	#$0010,F_FV.w
	beq	.ilok
.ilbad	BAD	t_illegal
.ilok

; --- trace: one instruction with T set, then the handler clears it
	clr.w	F_N.w
	moveq	#0,d2
	move.w	#0,-(a7)		; a format 0 frame for RTE
	pea	(.tr,pc)
	move.w	#$a000,-(a7)		; T1, S
	rte
.tr	moveq	#7,d2
.tr2	cmp.w	#1,F_N.w
	bne	.trbad
	cmp.w	#7,d2
	bne	.trbad
	cmp.w	#$2024,F_FV.w
	bne	.trbad
	lea	(.tr,pc),a0
	cmp.l	F_IA.w,a0
	bne	.trbad
	lea	(.tr2,pc),a0
	cmp.l	F_PC.w,a0
	beq	.trok
.trbad	BAD	t_trace
.trok

; --- the level 1 interrupt: held back by the mask, taken when it drops
	clr.w	F_N.w
	move.w	#$2700,sr
	move.w	#$c004,($9a,a6)		; INTENA: master, SOFT
	move.w	#$8004,($9c,a6)		; INTREQ: SOFT
	nop
	tst.w	F_N.w
	bne	.irqbad
	move.w	#$2000,sr
	cmp.w	#1,F_N.w
	bne	.irqbad
	cmp.w	#$0064,F_FV.w
	bne	.irqbad
	move.w	F_HSR.w,d0
	and.w	#$0700,d0
	cmp.w	#$0100,d0		; the handler runs with IPL 1
	bne	.irqbad
	cmp.w	#$2000,F_SR.w
	beq	.irqok
.irqbad	BAD	t_irq
.irqok

; --- STOP: the interrupt wakes it, then on after it
	clr.w	F_N.w
	move.w	#$2700,sr
	move.w	#$8004,($9c,a6)
	stop	#$2000
	cmp.w	#1,F_N.w
	beq	.stopok
	BAD	t_stop
.stopok
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

linef	dc.w	$fe00			; line-F: forwarded only with NoVBRMove
	cmp.l	#5,d7
	bne	.lf
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)
.lf	BAD	t_c1

; the handlers write down the frame they get
h_frame	move.w	(a7),F_SR.w
	move.l	(2,a7),F_PC.w
	move.w	(6,a7),F_FV.w
	clr.l	F_IA.w
	cmp.b	#$20,(6,a7)		; format 2: the instruction's address too
	blo	.f0
	move.l	(8,a7),F_IA.w
.f0	addq.w	#1,F_N.w
	rte
h_skip	move.w	(a7),F_SR.w		; ... and go on after the instruction
	move.l	(2,a7),F_PC.w
	move.w	(6,a7),F_FV.w
	addq.w	#1,F_N.w
	addq.l	#2,(2,a7)
	rte
h_super	or.w	#$2000,(a7)
	rte
h_trace	and.w	#$7fff,(a7)
	bra	h_frame
h_level1 move	sr,F_HSR.w
	move.w	#$0004,$dff09c		; INTREQ: SOFT off
	bra	h_frame

fail	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

t_c1	dc.b	"line-F was not stopped",0
t_c2	dc.b	"a read of $F80000 went on",0
t_c3	dc.b	"an interrupt with no vector went on",0
t_c4	dc.b	"STOP went on",0
t_c6	dc.b	"a write past BaseMem went on",0
t_trap	dc.b	"TRAP #0",0
t_priv	dc.b	"privilege violation",0
t_divz	dc.b	"division by zero",0
t_chk	dc.b	"CHK",0
t_trapv	dc.b	"TRAPV",0
t_linea	dc.b	"line-A",0
t_illegal dc.b	"ILLEGAL",0
t_trace	dc.b	"trace",0
t_irq	dc.b	"level 1 interrupt",0
t_stop	dc.b	"STOP",0
	even
