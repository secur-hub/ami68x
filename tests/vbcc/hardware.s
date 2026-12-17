; What small Workbench games read from the hardware, outside WHDLoad mode
; (tests/run_gui.sh): a TRAP #0 through a vector the program puts in the
; table itself (WBArmy), the fire buttons on CIA-A ($BFE001, MiniArcanoid),
; JOY1DAT and POTGOR, CIA-A's TOD counting frames, and lowlevel.library's
; ReadJoyPort and GetLanguageSelection. One line for each, "ok" or not.
; Built with vasm (vasmm68k_mot -Fhunkexe -nosym).

_LVOOpenLibrary		= -552
_LVOCloseLibrary	= -414
_LVOOutput		= -60
_LVOWrite		= -48
_LVODelay		= -198
_LVOReadJoyPort		= -30
_LVOGetLanguageSelection = -36

	section	code,code

start	move.l	4.w,a6
	lea	dosname(pc),a1
	moveq	#0,d0
	jsr	_LVOOpenLibrary(a6)
	move.l	d0,a5			; A5 = dos.library
	move.l	a5,a6
	jsr	_LVOOutput(a6)
	move.l	d0,d6			; D6 = the output

	; TRAP #0 through the program's own vector at $80
	move.l	$80.w,-(a7)
	lea	trap0(pc),a0
	move.l	a0,$80.w
	moveq	#0,d7
	trap	#0
	move.l	(a7)+,$80.w
	lea	t_trap(pc),a0
	cmp.l	#42,d7
	bsr	say

	; CIA-A port A: the fire buttons up (bits 7 and 6 set)
	move.b	$bfe001,d0
	and.b	#$c0,d0
	lea	t_cia(pc),a0
	cmp.b	#$c0,d0
	bsr	say

	; JOY1DAT: no direction; POTGOR: the buttons up
	move.w	$dff00c,d0
	lea	t_joy(pc),a0
	tst.w	d0
	bsr	say
	move.w	$dff016,d0
	and.w	#$5500,d0
	lea	t_pot(pc),a0
	cmp.w	#$5500,d0
	bsr	say

	; CIA-A's TOD: 50 a second
	moveq	#0,d4
	move.b	$bfe801,d4
	move.l	a5,a6
	moveq	#10,d1
	jsr	_LVODelay(a6)
	moveq	#0,d0
	move.b	$bfe801,d0
	sub.b	d4,d0
	lea	t_tod(pc),a0
	cmp.b	#5,d0
	shi	d1
	cmp.b	#20,d0
	scs	d2
	and.b	d2,d1
	cmp.b	#-1,d1
	bsr	say

	; lowlevel.library: a joystick on port 1, the mouse on port 0
	move.l	4.w,a6
	lea	llname(pc),a1
	moveq	#40,d0
	jsr	_LVOOpenLibrary(a6)
	lea	t_llopen(pc),a0
	tst.l	d0
	sne	d1
	cmp.b	#-1,d1
	bsr	say
	tst.l	d0
	beq.s	.done
	move.l	d0,a4
	move.l	a4,a6
	moveq	#1,d0
	jsr	_LVOReadJoyPort(a6)
	lea	t_ll1(pc),a0
	cmp.l	#$30000000,d0
	bsr	say
	moveq	#0,d0
	jsr	_LVOReadJoyPort(a6)
	and.l	#$f0000000,d0
	lea	t_ll0(pc),a0
	cmp.l	#$20000000,d0
	bsr	say
	jsr	_LVOGetLanguageSelection(a6)
	lea	t_lang(pc),a0
	cmp.l	#2,d0
	beq.s	.lang
	cmp.l	#6,d0
.lang	bsr	say
	move.l	a4,a1
	move.l	4.w,a6
	jsr	_LVOCloseLibrary(a6)
.done	move.l	a5,a1
	move.l	4.w,a6
	jsr	_LVOCloseLibrary(a6)
	moveq	#0,d0
	rts

trap0	moveq	#42,d7
	rte

; the text at A0, then "ok" if Z is set (the comparison before), else "NO"
say	movem.l	d0-d3/a0-a1/a6,-(a7)
	seq	flag
	move.l	a0,a1
.len	tst.b	(a1)+
	bne.s	.len
	move.l	a0,d2
	sub.l	a0,a1
	move.l	a1,d3
	subq.l	#1,d3
	move.l	a5,a6
	move.l	d6,d1
	jsr	_LVOWrite(a6)
	lea	t_ok(pc),a0
	tst.b	flag
	bne.s	.ok
	lea	t_no(pc),a0
.ok	move.l	a0,d2
	moveq	#3,d3
	move.l	d6,d1
	jsr	_LVOWrite(a6)
	movem.l	(a7)+,d0-d3/a0-a1/a6
	rts

dosname	dc.b	"dos.library",0
llname	dc.b	"lowlevel.library",0
t_trap	dc.b	"TRAP #0 dal vettore del programma: ",0
t_cia	dc.b	"CIA-A PRA, pulsanti su: ",0
t_joy	dc.b	"JOY1DAT fermo: ",0
t_pot	dc.b	"POTGOR, pulsanti su: ",0
t_tod	dc.b	"TOD del CIA-A a 50 Hz: ",0
t_llopen dc.b	"lowlevel.library aperta: ",0
t_ll1	dc.b	"ReadJoyPort(1) joystick: ",0
t_ll0	dc.b	"ReadJoyPort(0) mouse: ",0
t_lang	dc.b	"GetLanguageSelection: ",0
t_ok	dc.b	"ok",10,0,0
t_no	dc.b	"NO",10,0,0
	even

	section	data,data
flag	dc.b	0
	even
