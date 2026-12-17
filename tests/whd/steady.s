; A WHDLoad Slave of ami68x's own for SteadyColors (tests/run_whd.sh): a
; colour of the sprites that the game cycles for its pointer and that the
; picture uses too, as The Secret of Monkey Island does with COLOR17.
; Built with vasm (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself:
; the test saves frame 50 (AMI68X_WHDSHOT) and types F10 at frame 52
; (AMI68X_WHDKEYS), then checks the pixels of the saved frame.
; The picture: lores, 5 planes, 320 x 256 from DIWSTRT $2C81. Plane 1 all
; ones, plane 5 ones on the first 100 lines: colour 17 there, colour 1
; (red) below. Sprite 0 on lines $50-$57 from HSTART $C0, colour 1 of the
; sprite: COLOR17 too. The copper list writes COLOR17 from a word that the
; VBL interrupt changes: $00B (the "room's" colour, dark blue) for the
; first 10 frames, then the pointer's cycle, white, white, grey, dark grey,
; one step a frame. Without SteadyColors the picture's colour 17 pulses
; with the sprite; with it, the picture keeps $00B and the sprite cycles.


BASEMEM	= $40000
COPPER	= $3000
SPRITE	= $3800
NULLSPR	= $3900
FRAMES	= $100
PLANES	= $20000		; plane n at PLANES + n * $4000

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

name	dc.b	"ami68x SteadyColors test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/steady.s",0
	even

start	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off
	move.w	#$7fff,($9c,a6)
	clr.l	FRAMES

	; the planes: plane 1 all ones, plane 5 the first 100 lines, the others zero
	lea	PLANES,a0
	moveq	#0,d1			; plane number
.plane	move.w	#255,d2			; lines
.line	moveq	#19,d3			; words
.word	moveq	#0,d0
	tst.w	d1
	beq.s	.one
	cmp.w	#4,d1
	bne.s	.put
	cmp.w	#255-100,d2
	ble.s	.put
.one	moveq	#-1,d0
.put	move.w	d0,(a0)+
	dbf	d3,.word
	dbf	d2,.line
	lea	($4000-256*40,a0),a0	; the next plane (each $4000 bytes)
	addq.w	#1,d1
	cmp.w	#5,d1
	bne.s	.plane

	; the copper list, the sprite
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

	; the display
	move.w	#$2c81,($8e,a6)		; DIWSTRT
	move.w	#$2cc1,($90,a6)		; DIWSTOP
	move.w	#$0038,($92,a6)		; DDFSTRT
	move.w	#$00d0,($94,a6)		; DDFSTOP
	clr.w	($108,a6)		; BPL1MOD
	clr.w	($10a,a6)		; BPL2MOD
	clr.w	($102,a6)		; BPLCON1
	move.w	#$5200,($100,a6)	; BPLCON0: 5 planes
	move.w	#$0024,($104,a6)	; BPLCON2: sprites in front
	move.w	#$000,($180,a6)		; COLOR00 black
	move.w	#$f00,($182,a6)		; COLOR01 red
	move.l	#COPPER,($80,a6)	; COP1LC
	move.w	d0,($88,a6)		; COPJMP1
	lea	(vbl,pc),a0
	move.l	a0,$6c
	move.w	#$c020,($9a,a6)		; VERTB
	move.w	#$83a0,($96,a6)		; DMA on: copper, bitplanes, sprites
.loop	bra.s	.loop

; the VBL: the frame counted, COLOR17's word in the copper list set
vbl	movem.l	d0/a0,-(a7)
	move.l	FRAMES,d0
	addq.l	#1,FRAMES
	sub.l	#10,d0
	bpl.s	.cycle
	move.w	#$00b,COPPER+col17-coplist+2	; the "room's" colour
	bra.s	.done
.cycle	and.w	#3,d0
	add.w	d0,d0
	lea	(cycle,pc),a0
	move.w	(a0,d0.w),COPPER+col17-coplist+2
.done	move.w	#$0020,$dff09c
	move.w	#$0020,$dff09c
	movem.l	(a7)+,d0/a0
	rte

cycle	dc.w	$fff,$fff,$777,$333	; the pointer's cycle

coplist	dc.w	$e0,PLANES>>16,$e2,0
	dc.w	$e4,PLANES>>16,$e6,$4000
	dc.w	$e8,PLANES>>16,$ea,$8000
	dc.w	$ec,PLANES>>16,$ee,$c000
	dc.w	$f0,(PLANES+$10000)>>16,$f2,0
	dc.w	$120,0,$122,SPRITE
	dc.w	$124,0,$126,NULLSPR
	dc.w	$128,0,$12a,NULLSPR
	dc.w	$12c,0,$12e,NULLSPR
	dc.w	$130,0,$132,NULLSPR
	dc.w	$134,0,$136,NULLSPR
	dc.w	$138,0,$13a,NULLSPR
	dc.w	$13c,0,$13e,NULLSPR
	dc.w	$180,$000		; COLOR00 black
col17	dc.w	$1a2,$00b		; COLOR17: set by the VBL
	dc.w	$ffff,$fffe		; the end
coplist_end

; sprite 0: lines $50-$57, from lores position $C1 (HSTART $C0), colour 1
sprite	dc.w	$5060,$5800
	rept	8
	dc.w	$ffff,$0000
	endr
	dc.w	0,0
sprite_end
