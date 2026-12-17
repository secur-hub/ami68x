; A WHDLoad Slave of ami68x's own for AGA's scan doubling and sprites in
; the border (tests/run_whd.sh). FMODE BSCAN2: the bitplanes take BPL1MOD
; on the lines of DIWSTRT's parity and BPL2MOD on the others (here -40 and
; 0: each row shown twice); FMODE SSCAN2: each line of sprite data shown
; on two lines; BPLCON3 BRDSPRT (with ECSENA): sprites outside the display
; window, turned on by the copper at line $48. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself: the test saves
; frame 50, types F10 and checks the pixels:
;   x 100, lines $2C-$30 (y 32-40): rows 0 0 1 1 2: bg bg green green bg
;   x 12, sprite 0 left of the window (x 10-41, the window from x 34),
;   lines $40-$4F (data line = (line - $40) / 2): line $47 (y 86) the
;   border: bg; $48 (y 88) data 4: red; $4A, $4B (y 92, 94) data 5: blue

resload_Abort		= 4

BASEMEM	= $40000
COPPER	= $3000
SPRITE	= $3800
NULLSPR	= $3900
PLANE	= $10000

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	dc.w	(1<<1)|(1<<5)		; ws_Flags: NoError ReqAGA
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

name	dc.b	"ami68x scan doubling test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/scan.s",0
	even

start	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off

	; the plane: 256 rows of 40 bytes, the odd ones all set
	lea	PLANE,a0
	move.w	#255,d1
.row	moveq	#0,d2
	btst	#0,d1			; counting down from 255: odd d1 is an even row
	bne.s	.set
	moveq	#-1,d2
.set	moveq	#9,d0
.l	move.l	d2,(a0)+
	dbf	d0,.l
	dbf	d1,.row

	lea	(coplist,pc),a0
	lea	COPPER,a1
	move.w	#(coplist_end-coplist)/2-1,d0
.cop	move.w	(a0)+,(a1)+
	dbf	d0,.cop
	lea	(sprite,pc),a0
	lea	SPRITE,a1
	moveq	#(sprite_end-sprite)/2-1,d0
.spr	move.w	(a0)+,(a1)+
	dbf	d0,.spr
	clr.l	NULLSPR
	clr.l	NULLSPR+4

	move.w	#$003,($180,a6)		; the background $000033
	move.w	#$0f0,($182,a6)		; colour 1 green
	move.w	#$f00,($1a2,a6)		; sprite 0 colour 1 red
	move.w	#$00f,($1a4,a6)		; sprite 0 colour 2 blue
	move.w	#$2c81,($8e,a6)		; DIWSTRT
	move.w	#$2cc1,($90,a6)		; DIWSTOP
	move.w	#$0038,($92,a6)		; DDFSTRT
	move.w	#$00d0,($94,a6)		; DDFSTOP
	move.w	#-40,($108,a6)		; BPL1MOD: the same row again
	clr.w	($10a,a6)		; BPL2MOD: the next row
	clr.w	($102,a6)		; BPLCON1
	move.w	#$0024,($104,a6)	; BPLCON2
	move.w	#$0c00,($106,a6)	; BPLCON3
	move.w	#$c000,($1fc,a6)	; FMODE: BSCAN2, SSCAN2
	move.l	#COPPER,($80,a6)	; COP1LC
	move.w	d0,($88,a6)		; COPJMP1
	move.w	#$83a0,($96,a6)		; DMA on: copper, bitplanes, sprites
.loop	bra.s	.loop

coplist	dc.w	$e0,PLANE>>16,$e2,PLANE&$ffff
	dc.w	$120,0,$122,SPRITE
	dc.w	$124,0,$126,NULLSPR
	dc.w	$128,0,$12a,NULLSPR
	dc.w	$12c,0,$12e,NULLSPR
	dc.w	$130,0,$132,NULLSPR
	dc.w	$134,0,$136,NULLSPR
	dc.w	$138,0,$13a,NULLSPR
	dc.w	$13c,0,$13e,NULLSPR
	dc.w	$100,$1201		; BPLCON0: 1 plane, COLOR, ECSENA
	dc.w	$106,$0c00		; no sprites in the border yet
	dc.w	$4801,$fffe		; line $48
	dc.w	$106,$0c02		; BRDSPRT
	dc.w	$ffff,$fffe		; the end
coplist_end

; sprite 0, 16 pixels from lores $74 (left of the window), lines $40-$4F:
; 8 lines of data, each shown twice; even ones colour 1, odd ones colour 2
sprite	dc.w	$403a,$5000
	rept	4
	dc.w	$ffff,0
	dc.w	0,$ffff
	endr
	dc.w	0,0
sprite_end
