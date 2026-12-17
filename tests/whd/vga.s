; A WHDLoad Slave of ami68x's own for the 31 kHz modes (tests/run_whd.sh):
; an ECS productivity screen as graphics.library sets it up, with
; BEAMCON0 $1B88 (VARVBEN LOLDIS VARVSYEN VARHSYEN VARBEAMEN BLANKEN),
; HTOTAL $71 (114 colour clocks a line), VTOTAL $20C (525 lines), the
; horizontal blanking from HBSTRT $08 to HBSTOP $1E, the vertical one from
; VBSTRT 0 to VBSTOP $1C. It checks the lines of a frame on the beam (the
; last one 524, V8-V10 in VPOSR), then shows one super hires plane
; (BPLCON0 SHRES) from lores $41 to $D1 (576 pixels), lines $30-$1EF
; (DIWHIGH): even lines $AAAA..., odd ones 0, colour 1 yellow on $003.
; The picture: from colour clock $1E, 672 x 497 in super hires pixels, a row
; a line, so the window's first pixel is x 20, line $30 row 20. Built with
; vasm (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself: the test
; saves a frame (AMI68X_WHDSHOT), types F10 (AMI68X_WHDKEYS) and checks the
; pixels; wrong lines end it with TDREASON_FAILMSG.

resload_Abort		= 4

TDREASON_FAILMSG	= 43

COPPER	= $3000
PLANE	= $10000
ROW	= 72			; bytes a line: 576 pixels
NLINES	= 448

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	$20000			; ws_BaseMemSize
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

name	dc.b	"ami68x 31 kHz test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/vga.s",0
	even

start	move.l	a0,a5			; A5 = resload
	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off

	; the plane: even lines $AAAA..., odd ones 0
	lea	PLANE,a0
	move.w	#NLINES/2-1,d1
.pl	moveq	#ROW/2-1,d0
.pa	move.w	#$aaaa,(a0)+
	dbf	d0,.pa
	moveq	#ROW/2-1,d0
.pb	clr.w	(a0)+
	dbf	d0,.pb
	dbf	d1,.pl

	; the copper: the plane pointer at each frame
	lea	COPPER,a0
	move.l	#$00e00000+(PLANE>>16),(a0)+
	move.l	#$00e20000+(PLANE&$ffff),(a0)+
	move.l	#$fffffffe,(a0)+
	move.l	#COPPER,($80,a6)

	; the beam: productivity
	move.w	#$0071,($1c0,a6)	; HTOTAL
	move.w	#$0008,($1c4,a6)	; HBSTRT
	move.w	#$001e,($1c6,a6)	; HBSTOP
	move.w	#$020c,($1c8,a6)	; VTOTAL
	move.w	#$0000,($1cc,a6)	; VBSTRT
	move.w	#$001c,($1ce,a6)	; VBSTOP
	move.w	#$1b88,($1dc,a6)	; BEAMCON0

	; the display
	move.w	#$1041,($100,a6)	; BPLCON0: 1 plane, SHRES, ECSENA
	move.w	#0,($102,a6)
	move.w	#0,($104,a6)
	move.w	#0,($108,a6)		; BPL1MOD
	move.w	#$3041,($8e,a6)		; DIWSTRT
	move.w	#$f0d1,($90,a6)		; DIWSTOP
	move.w	#$0100,($1e4,a6)	; DIWHIGH: the last line $1EF
	move.w	#$001c,($92,a6)		; DDFSTRT
	move.w	#$005c,($94,a6)		; DDFSTOP
	move.w	#$003,($180,a6)
	move.w	#$ff0,($182,a6)
	move.w	#$8380,($96,a6)		; DMA: copper, bitplanes

	; the lines of a frame
	moveq	#4,d2
	bsr	frames
	cmp.l	#524,d0
	beq.s	.wait
	pea	(t_lines,pc)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)
.wait	bra.s	.wait

; D2 frames go by; D0 = the last line of the last whole one
frames	moveq	#0,d0
	moveq	#0,d3
	moveq	#0,d4
.loop	move.l	($4,a6),d1		; VPOSR, VHPOSR
	lsr.l	#8,d1
	and.l	#$7ff,d1
	cmp.l	d3,d1
	bcc.s	.same
	move.l	d0,d4			; a new frame
	moveq	#0,d0
	subq.l	#1,d2
	beq.s	.done
.same	move.l	d1,d3
	cmp.l	d0,d1
	bls.s	.loop
	move.l	d1,d0
	bra.s	.loop
.done	move.l	d4,d0
	rts

t_lines	dc.b	"the frames do not have the 525 lines of VTOTAL",0
