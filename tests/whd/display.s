; A WHDLoad Slave of ami68x's own for the picture under ami68x --whdload
; (M6, tests/run_whd.sh): the copper (MOVE, WAIT, a colour changed in the
; middle of a line), the bitplane DMA with the display window and the data
; fetch, a sprite by DMA in front of the playfield, and Denise's modes.
; Built with vasm (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself:
; the test saves frame 10 (AMI68X_WHDSHOT) and types F10 at frame 12
; (AMI68X_WHDKEYS), then checks the pixels of the saved frame.
; Custom1 picks the mode:
;   0  lores, 2 planes (colours 0-3), sprite 0, copper colour changes
;   1  extra half-brite (6 planes)
;   2  dual playfield, playfield 2 in front (PF2PRI)
;   3  hold-and-modify (HAM6)
; A MOVE after the line's fetch is for the next line (Custom1=0 checks it).
; The playfield: 320 x 256 from DIWSTRT $2C81. The patterns, in plane order:
;   ALL ones; TOP: ones on the first 100 lines; LEFT: ones on the left half;
;   RIGHT: ones on the right half; ZERO.

resload_Control		= 52
WHDLTAG_CUSTOM1_GET	= $88000007

BASEMEM	= $40000
COPPER	= $3000
SPRITE	= $3800
NULLSPR	= $3900
PLANES	= $20000		; plane n at PLANES + n * $4000

P_ZERO	= 0
P_ALL	= 1
P_TOP	= 2
P_LEFT	= 3
P_RIGHT	= 4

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

name	dc.b	"ami68x display test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/display.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1
	lea	(12,a7),a7
	and.w	#3,d7
	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off

	; the planes
	lea	(modes,pc),a4
	mulu	#16,d7
	add.w	d7,a4			; A4 = this mode
	lea	PLANES,a0
	moveq	#5,d6
.plane	moveq	#0,d0
	move.b	(a4)+,d0
	bsr	fill
	add.l	#$4000,a0
	dbf	d6,.plane
	addq.l	#2,a4			; A4: BPLCON0, BPLCON2, COLOR01, COLOR09

	; the copper list, the sprites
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
	move.w	(a4)+,($100,a6)		; BPLCON0
	move.w	(a4)+,($104,a6)		; BPLCON2
	move.w	#$00f,($180,a6)		; COLOR00 blue (the copper sets it again)
	move.w	(a4)+,($182,a6)		; COLOR01
	move.w	#$0f0,($184,a6)		; COLOR02 green
	move.w	#$ff0,($186,a6)		; COLOR03 yellow
	move.w	(a4)+,($192,a6)		; COLOR09
	move.w	#$fff,($1a2,a6)		; COLOR17: sprite 0, white
	move.w	#$000,($1a4,a6)
	move.w	#$000,($1a6,a6)
	move.l	#COPPER,($80,a6)	; COP1LC
	move.w	d0,($88,a6)		; COPJMP1
	move.w	#$83a0,($96,a6)		; DMA on: copper, bitplanes, sprites
.loop	bra.s	.loop

; fills the plane at A0 with the pattern D0 (320 x 256, 40 bytes a line)
fill	movem.l	d0-d3/a0,-(a7)
	move.w	#255,d1			; lines
.line	moveq	#19,d2			; words
.word	moveq	#0,d3
	cmp.b	#P_ALL,d0
	beq.s	.one
	cmp.b	#P_TOP,d0
	bne.s	.notop
	cmp.w	#255-100,d1
	bgt.s	.one
	bra.s	.put
.notop	cmp.b	#P_LEFT,d0
	bne.s	.noleft
	cmp.w	#10,d2
	bge.s	.one
	bra.s	.put
.noleft	cmp.b	#P_RIGHT,d0
	bne.s	.put
	cmp.w	#10,d2
	bge.s	.put
.one	moveq	#-1,d3
.put	move.w	d3,(a0)+
	dbf	d2,.word
	dbf	d1,.line
	movem.l	(a7)+,d0-d3/a0
	rts

; each mode: the six planes' patterns, 2 bytes of padding, BPLCON0, BPLCON2,
; COLOR01, COLOR09
modes	dc.b	P_TOP,P_LEFT,P_ZERO,P_ZERO,P_ZERO,P_ZERO,0,0
	dc.w	$2200,$0024,$f00,$888
	dc.b	P_ALL,P_ZERO,P_ZERO,P_ZERO,P_ZERO,P_LEFT,0,0
	dc.w	$6200,$0024,$f00,$888
	dc.b	P_TOP,P_LEFT,P_ZERO,P_ZERO,P_ZERO,P_ZERO,0,0
	dc.w	$2600,$0064,$f00,$888
	dc.b	P_ALL,P_ZERO,P_ZERO,P_ZERO,P_RIGHT,P_ZERO,0,0
	dc.w	$6a00,$0024,$f00,$888

coplist	dc.w	$e0,PLANES>>16,$e2,0
	dc.w	$e4,PLANES>>16,$e6,$4000
	dc.w	$e8,PLANES>>16,$ea,$8000
	dc.w	$ec,PLANES>>16,$ee,$c000
	dc.w	$f0,(PLANES+$10000)>>16,$f2,0
	dc.w	$f4,(PLANES+$10000)>>16,$f6,$4000
	dc.w	$120,0,$122,SPRITE
	dc.w	$124,0,$126,NULLSPR
	dc.w	$128,0,$12a,NULLSPR
	dc.w	$12c,0,$12e,NULLSPR
	dc.w	$130,0,$132,NULLSPR
	dc.w	$134,0,$136,NULLSPR
	dc.w	$138,0,$13a,NULLSPR
	dc.w	$13c,0,$13e,NULLSPR
	dc.w	$180,$00f		; COLOR00 blue
	; at the end of line $50, after the fetch (DDFSTOP $D0): plane 1's
	; pointer for line $51, as it is anyway; seen on line $50 itself, the
	; planes would be a line ahead from there on (The Settlers)
	dc.w	$50d9,$fffe		; WAIT line $50, colour clock $D8
	dc.w	$e0,(PLANES+37*40)>>16,$e2,(PLANES+37*40)&$ffff
	dc.w	$c001,$fffe		; WAIT line $C0
	dc.w	$180,$f0f		; magenta
	dc.w	$d071,$fffe		; WAIT line $D0, colour clock $70
	dc.w	$180,$0ff		; cyan from there on
	dc.w	$ffff,$fffe		; the end
coplist_end

; sprite 0: lines $50-$57, from lores position $C1 (HSTART $C0), colour 1
sprite	dc.w	$5060,$5800
	rept	8
	dc.w	$ffff,$0000
	endr
	dc.w	0,0
sprite_end
