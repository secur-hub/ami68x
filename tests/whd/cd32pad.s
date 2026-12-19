; A WHDLoad Slave of ami68x's own for the CD32 pad (tests/run_whd.sh). The
; test holds buttons on port 1 from frame 2 (AMI68X_WHDJOY): with Custom1=1
; a pad with blue, yellow, forward and play pressed, with Custom1=0 a plain
; joystick with its fire button, which answers as a pad with red pressed. It reads port 1 the way the CD32 Slaves do
; (ReadJoypad.s in the WHDLoad dev package, written again here): POTGO
; drives pin 5 low, CIA-A clocks the fire line, POTGOR's DATRY gives the
; bits; ten bits tell a pad (the last two low) from a joystick, then seven
; give the buttons. Then resload_ReadJoyPort(1): RJP_TYPE_GAMECTRL with the
; same buttons, or for the joystick RJP_TYPE_JOYSTK with red. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). It ends with TDREASON_OK, or a failed
; check with TDREASON_FAILMSG.

resload_Abort		= 4
resload_Control		= 52
resload_ReadJoyPort	= 140

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

WHDLTAG_CUSTOM1_GET	= $88000007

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

name	dc.b	"ami68x CD32 pad test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/cd32pad.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1: 1 a pad
	lea	(12,a7),a7
	lea	$dff000,a6
	lea	$bfe001,a4
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off

	moveq	#5,d2			; the buttons are held from frame 2
	bsr	frames

	; a pad? ten bits, the last two low
	moveq	#10-1,d1
	bsr	shift
	and.w	#3,d0
	lea	(t_detect,pc),a0
	cmp.w	#3,d0
	bne	fail

	; the seven buttons, blue first, then the high bit
	moveq	#8-1,d1
	bsr	shift
	lea	(t_buttons,pc),a0
	move.w	#%01000000,d1		; the joystick: its fire button is red
	tst.l	d7
	beq.s	.cmp
	move.w	#%10101010,d1		; blue, yellow, forward, play
.cmp	cmp.w	d1,d0
	bne	fail

	; resload_ReadJoyPort
.rjp	moveq	#1,d0
	jsr	(resload_ReadJoyPort,a5)
	lea	(t_rjp,pc),a0
	tst.l	d7
	beq.s	.rj
	cmp.l	#$10aa0000,d0		; GAMECTRL, blue yellow forward play
	bne	fail
	bra.s	.ok
.rj	cmp.l	#$30400000,d0		; JOYSTK, red
	bne	fail
.ok	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

; D1+1 bits from port 1's pad into D0 (the first in the highest bit), a
; set bit for a low line
shift	moveq	#0,d0
	bset	#7,($200,a4)		; CIA-A DDRA: the fire line an output
	bclr	#7,(a4)			; low
	move.w	#$6f00,($34,a6)		; POTGO: pin 5 an output, low
.bit	tst.b	(a4)			; some time for the pad
	tst.b	(a4)
	move.w	($16,a6),d2		; POTGOR
	bset	#7,(a4)			; the clock
	bclr	#7,(a4)
	btst	#14,d2			; DATRY
	bne.s	.high
	bset	d1,d0
.high	dbf	d1,.bit
	bclr	#7,($200,a4)		; the fire line an input again
	move.w	#$ff00,($34,a6)
	or.b	#$c0,(a4)
	rts

; D2 frames go by (the beam's line going back to 0)
frames	moveq	#0,d3
.loop	move.l	($4,a6),d1
	lsr.l	#8,d1
	and.l	#$7ff,d1
	exg	d1,d3			; D3 the line now, D1 the one before
	cmp.l	d1,d3
	bcc.s	.loop			; not back to 0
	subq.l	#1,d2
	bne.s	.loop
	rts

fail	pea	(a0)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

t_detect	dc.b	"the pad's ID bits are not what the Custom1 case wants",0
t_buttons	dc.b	"the pad's seven buttons are not the ones held",0
t_rjp		dc.b	"resload_ReadJoyPort(1) is not the port's state",0
