; A WHDLoad Slave of ami68x's own for the chips' clock under ami68x --whdload
; (M5, tests/run_whd.sh): the vertical blank interrupt and the beam, the
; CIAs' timers (one-shot and continuous, polled and by interrupt) and
; time-of-day counters, the keyboard through CIA-A's serial port with the
; handshake, resload_Delay with interrupts going on, resload_ReadJoyPort.
; Built with vasm (vasmm68k_mot -Fhunkexe -nosym). Run with
; AMI68X_WHDKEYS="15:45,16:c5" (Esc down at frame 15, up at frame 16).
; A failed check ends it with TDREASON_FAILMSG; all good: TDREASON_OK.
; Custom1 picks a case that ends it otherwise:
;   1  waits for ever: the quit key (F10, typed by the test) must end it
;   2  resload_CRC16 from an interrupt during resload_Delay: RESLOADTWICE
;   3  waits for ever: the debug key (Help) must end it, TDREASON_DEBUG

resload_Abort		= 4
resload_CRC16		= 48
resload_Control		= 52
resload_Delay		= 84
resload_ReadJoyPort	= 140

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43
WHDLTAG_CUSTOM1_GET	= $88000007

BASEMEM	= $10000
V_N	= $2000			; VBL count (long)
C6_N	= $2004			; CIA-B interrupts (word)
KEY	= $2006			; last key decoded (word, -1 none)
VPOS1	= $2008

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
	dc.b	$5f			; ws_keydebug = Help
	dc.b	$59			; ws_keyexit = F10
	dc.l	0			; ws_ExpMem
	dc.w	name-base		; ws_name
	dc.w	copy-base		; ws_copy
	dc.w	info-base		; ws_info
	dc.w	0			; ws_kickname
	dc.l	0			; ws_kicksize
	dc.w	0			; ws_kickcrc
	dc.w	0			; ws_config

name	dc.b	"ami68x chips test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/chips.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1
	lea	(12,a7),a7
	lea	$dff000,a6
	lea	$bfe001,a4		; CIA-A
	lea	$bfd000,a3		; CIA-B
	clr.l	V_N.w
	clr.w	C6_N.w
	move.w	#-1,KEY.w
	lea	(h_vbl,pc),a0
	move.l	a0,$6c.w
	lea	(h_ports,pc),a0
	move.l	a0,$68.w
	lea	(h_exter,pc),a0
	move.l	a0,$78.w

; --- the beam moves
	move.w	(4,a6),d0		; VPOSR, VHPOSR
	swap	d0
	move.w	(6,a6),d0
	move.l	d0,VPOS1.w
	moveq	#100,d1
.bm	dbf	d1,.bm
	move.w	(4,a6),d0
	swap	d0
	move.w	(6,a6),d0
	cmp.l	VPOS1.w,d0
	bne	.beamok
	BAD	t_beam
.beamok

; --- CIA-A timer A, one-shot, polled: ICR's TA bit, then START off
	move.b	#$7f,($d00,a4)		; ICR: all masks off
	tst.b	($d00,a4)		; and nothing pending
	move.b	#$08,($e00,a4)		; CRA: one-shot, stopped
	move.b	#$00,($400,a4)		; TALO
	move.b	#$01,($500,a4)		; TAHI: $100, starts it (one-shot)
	btst	#0,($e00,a4)
	bne	.tastart
	BAD	t_tastart
.tastart move.l	#100000,d1
.tapoll	btst	#0,($d00,a4)		; ICR TA (reading clears it)
	bne	.tadone
	subq.l	#1,d1
	bne	.tapoll
	BAD	t_ta
.tadone	btst	#0,($e00,a4)
	beq	.taok
	BAD	t_tastop
.taok

; --- the vertical blank: 5 interrupts, CIA-A's TOD counting frames
	move.b	($a00,a4),d0		; TODHI (latches)
	moveq	#0,d2
	move.b	($900,a4),d2
	lsl.w	#8,d2
	move.b	($800,a4),d2		; TODLO (lets go of the latch)
	move.w	#$7fff,($9a,a6)
	move.w	#$7fff,($9c,a6)
	move.w	#$c020,($9a,a6)		; INTENA: master, VERTB
	move.w	#$2000,sr
.vw	stop	#$2000
	cmp.l	#5,V_N.w
	blo	.vw
	moveq	#0,d3
	move.b	($900,a4),d3
	lsl.w	#8,d3
	move.b	($800,a4),d3
	sub.w	d2,d3
	cmp.w	#4,d3
	blo	.todbad
	cmp.w	#7,d3
	bls	.vblok
.todbad	BAD	t_tod

.vblok
; --- CIA-B timer B, continuous, by interrupt (level 6, EXTER)
	move.b	#$7f,($d00,a3)
	tst.b	($d00,a3)
	move.b	#$00,($f00,a3)		; CRB: continuous, stopped
	move.b	#$00,($600,a3)		; TBLO
	move.b	#$20,($700,a3)		; TBHI: $2000 E clocks, about 11.5 ms
	move.b	#$82,($d00,a3)		; ICR: TB on
	move.w	#$a000,($9a,a6)		; INTENA: EXTER
	move.b	#$01,($f00,a3)		; start
.cw	stop	#$2000
	cmp.w	#3,C6_N.w
	blo	.cw
	move.b	#$00,($f00,a3)		; stop
	move.w	#$2000,($9a,a6)

; --- the keyboard: Esc down at frame 15, up at frame 16 (AMI68X_WHDKEYS)
	move.b	#$7f,($d00,a4)
	tst.b	($d00,a4)
	move.b	#$88,($d00,a4)		; ICR: SP on
	move.w	#$c008,($9a,a6)		; INTENA: PORTS
	cmp.l	#1,d7
	beq	forever
	cmp.l	#3,d7
	beq	forever
	move.l	V_N.w,d0
	add.l	#20,d0
.kw	stop	#$2000
	cmp.w	#$c5,KEY.w		; Esc up came after Esc down
	beq	.kup
	cmp.l	V_N.w,d0
	bhi	.kw
	BAD	t_key
.kup
; --- resload_Delay: 2/10 s = 10 frames, the VBL going on meanwhile
	cmp.l	#2,d7
	bne	.dl
	lea	(h_twice,pc),a0
	move.l	a0,$6c.w
.dl	move.l	V_N.w,d2
	moveq	#2,d0
	jsr	(resload_Delay,a5)
	move.l	V_N.w,d3
	sub.l	d2,d3
	cmp.l	#9,d3
	blo	.dbad
	cmp.l	#11,d3
	bls	.dok
.dbad	BAD	t_delay
.dok
; --- resload_ReadJoyPort: a joystick on port 1, nothing pressed; a mouse on 0
	moveq	#1,d0
	jsr	(resload_ReadJoyPort,a5)
	cmp.l	#$30000000,d0
	bne	.jbad
	move.l	#$40000000,d0
	jsr	(resload_ReadJoyPort,a5)
	and.l	#$f0000000,d0
	cmp.l	#$20000000,d0
	beq	.jok
.jbad	BAD	t_joy
.jok
	move.w	#$7fff,($9a,a6)
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

forever	stop	#$2000
	bra	forever

; the interrupt handlers
h_vbl	addq.l	#1,V_N.w
	move.w	#$0020,$dff09c
	rte
h_twice	movem.l	d0/a0,-(a7)
	lea	(name,pc),a0
	moveq	#4,d0
	jsr	(resload_CRC16,a5)	; not allowed while Delay runs
	movem.l	(a7)+,d0/a0
	move.w	#$0020,$dff09c
	rte
h_exter	tst.b	$bfdd00			; ICR: read, cleared
	addq.w	#1,C6_N.w
	move.w	#$2000,$dff09c
	rte
h_ports	movem.l	d0-d1,-(a7)
	move.b	$bfed01,d0		; ICR
	btst	#3,d0
	beq	.pq
	move.b	$bfec01,d0		; SDR: the key, rotated and inverted
	not.b	d0
	ror.b	#1,d0
	and.w	#$ff,d0
	move.w	d0,KEY.w
	bset	#6,$bfee01		; handshake: SP output ...
	moveq	#80,d1
.hs	dbf	d1,.hs
	bclr	#6,$bfee01		; ... and back
.pq	move.w	#$0008,$dff09c
	movem.l	(a7)+,d0-d1
	rte

fail	move.w	#$7fff,$dff09a
	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

t_beam	dc.b	"the beam does not move",0
t_tastart dc.b	"CIA-A timer A did not start",0
t_ta	dc.b	"CIA-A timer A did not run out",0
t_tastop dc.b	"CIA-A timer A (one-shot) did not stop",0
t_tod	dc.b	"CIA-A TOD did not count the frames",0
t_key	dc.b	"no Esc from the keyboard",0
t_delay	dc.b	"resload_Delay(2) did not last 10 frames",0
t_joy	dc.b	"resload_ReadJoyPort",0
	even
