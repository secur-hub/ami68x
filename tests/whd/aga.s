; A WHDLoad Slave of ami68x's own for the AGA chipset (tests/run_whd.sh):
; WHDLF_ReqAGA, so the machine has Alice and Lisa. Lisa's ID ($F8 in
; DENISEID), 8 bitplanes fetched 64 bits at a time (FMODE), the palette of
; 256 colours in banks with their low bits (BPLCON3 BANK, LOCT), HAM8,
; BPLCON4's XOR of the colour index (BPLAM), dual playfield with playfield
; 2's colours at 16 (PF2OF), and a sprite 32 pixels wide (FMODE SPR32) with
; its colours from bank 3 (BPLCON4 ESPRM). Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself: the test saves
; frame 50 (AMI68X_WHDSHOT), types F10 (AMI68X_WHDKEYS) and checks the
; pixels. The playfield: 320 x 256 lores from DIWSTRT $2C81; rows:
;     0-29  index 37: bank 1, colour 5           $112233
;    30-59  index 200: bank 6, colour 8 + LOCT   $ADBECF
;    60-89  index 255: bank 7, colour 31         $FF0000
;   90-119  HAM8: colour 5 ($445566), then red modified to 63  $FC5566
;  120-149  index 37 with BPLAM $C8: 237         $00FF00
;  150-179  dual playfield, playfield 2 colour 3 at PF2OF 16: 19  $0000FF
;  180-209  index 0, sprite 0 from lores $C1, 32 pixels: 49  $FFFF00
;  220-249  index 37 fetched 16 bits (FMODE 0) with BPLCON1 $0C00: the
;           scroll bits PF1H6-7 are beyond a fetch unit and do nothing, so
;           the row starts at the window's left edge   $112233
; A wrong DENISEID ends it with TDREASON_FAILMSG. Built with -DNOREQ=1 it
; has no ReqAGA, as Slaves older than ws_Version 13: the "AGA" in its name
; is what gives it the AGA chips.

resload_Abort		= 4

TDREASON_FAILMSG	= 43

BASEMEM	= $60000
COPPER	= $3000
SPRITE	= $3800
NULLSPR	= $3900
PLANES	= $20000		; plane n at PLANES + n * PLSIZE
PLSIZE	= 40*256

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	ifd	NOREQ
	dc.w	(1<<1)			; ws_Flags: NoError; AGA from "AGA" in ws_name
	else
	dc.w	(1<<1)|(1<<5)		; ws_Flags: NoError ReqAGA
	endc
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

name	dc.b	"ami68x AGA test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/aga.s",0
	even

start	move.l	a0,a5			; A5 = resload
	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off
	move.w	($7c,a6),d0		; DENISEID: Lisa
	and.w	#$ff,d0
	cmp.w	#$f8,d0
	beq.s	.lisa
	pea	(t_lisa,pc)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

	; the planes, by rows
.lisa	lea	(rows,pc),a4
.rows	movem.w	(a4)+,d0-d3
	tst.w	d1
	beq.s	.rdone
	bsr	region
	bra.s	.rows
.rdone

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
	clr.l	NULLSPR+4

	; the colours: bank, register, high bits, low bits (LOCT)
	lea	(colours,pc),a4
.col	movem.w	(a4)+,d0-d3
	tst.w	d0
	bmi.s	.cdone
	lsl.w	#8,d0
	lsl.w	#5,d0
	or.w	#$0c00,d0
	move.w	d0,($106,a6)		; BPLCON3: the bank
	add.w	d1,d1
	lea	($180,a6),a0
	move.w	d2,(a0,d1.w)
	or.w	#$0200,d0		; LOCT
	move.w	d0,($106,a6)
	move.w	d3,(a0,d1.w)
	bra.s	.col
.cdone	move.w	#$0c00,($106,a6)

	; the display
	move.w	#$2c81,($8e,a6)		; DIWSTRT
	move.w	#$2cc1,($90,a6)		; DIWSTOP
	move.w	#$0038,($92,a6)		; DDFSTRT
	move.w	#$00d0,($94,a6)		; DDFSTOP: 6 fetches of 64 bits, 384 pixels
	move.w	#-8,($108,a6)		; BPL1MOD: back to 320 pixels a row
	move.w	#-8,($10a,a6)		; BPL2MOD
	clr.w	($102,a6)		; BPLCON1
	move.l	#COPPER,($80,a6)	; COP1LC
	move.w	d0,($88,a6)		; COPJMP1
	move.w	#$83a0,($96,a6)		; DMA on: copper, bitplanes, sprites
.loop	bra.s	.loop

; rows D0 to D0 + D1 - 1 of the 8 planes: the first word of each row has
; the colour index D2, the other 19 words D3
region	movem.l	d0-d7/a0,-(a7)
	moveq	#0,d4			; the plane
.pl	lea	PLANES,a0
	move.l	d4,d5
	mulu	#PLSIZE,d5
	add.l	d5,a0
	move.l	d0,d5
	mulu	#40,d5
	add.l	d5,a0			; the first row in this plane
	moveq	#0,d6
	btst	d4,d2
	beq.s	.w0
	moveq	#-1,d6
.w0	moveq	#0,d7
	btst	d4,d3
	beq.s	.w1
	moveq	#-1,d7
.w1	move.w	d1,d5
	subq.w	#1,d5
.row	move.w	d6,(a0)+
	rept	19
	move.w	d7,(a0)+
	endr
	dbf	d5,.row
	addq.w	#1,d4
	cmp.w	#8,d4
	bne.s	.pl
	movem.l	(a7)+,d0-d7/a0
	rts

; first row, rows, index of the first word, index of the others
rows	dc.w	0,30,37,37
	dc.w	30,30,200,200
	dc.w	60,30,255,255
	dc.w	90,30,5<<2,(63<<2)|2	; HAM8: colour 5, then red to 63
	dc.w	120,30,37,37
	dc.w	150,30,$0a,$0a		; planes 2 and 4: playfield 2, colour 3
	dc.w	180,40,0,0
	dc.w	220,30,37,37
	dc.w	250,6,0,0
	dc.w	0,0,0,0

colours	dc.w	1,5,$123,$123		; index 37
	dc.w	6,8,$abc,$def		; index 200
	dc.w	7,31,$f00,$f00		; index 255
	dc.w	0,5,$456,$456		; index 5, HAM8's base
	dc.w	7,13,$0f0,$0f0		; index 237 = 37 ^ $C8
	dc.w	0,19,$00f,$00f		; index 19 = 3 + 16
	dc.w	1,17,$ff0,$ff0		; index 49 = 48 + 1
	dc.w	0,0,$000,$000		; the background
	dc.w	-1,0,0,0

coplist	dc.w	$e0,PLANES>>16,$e2,PLANES&$ffff
	dc.w	$e4,(PLANES+PLSIZE*1)>>16,$e6,(PLANES+PLSIZE*1)&$ffff
	dc.w	$e8,(PLANES+PLSIZE*2)>>16,$ea,(PLANES+PLSIZE*2)&$ffff
	dc.w	$ec,(PLANES+PLSIZE*3)>>16,$ee,(PLANES+PLSIZE*3)&$ffff
	dc.w	$f0,(PLANES+PLSIZE*4)>>16,$f2,(PLANES+PLSIZE*4)&$ffff
	dc.w	$f4,(PLANES+PLSIZE*5)>>16,$f6,(PLANES+PLSIZE*5)&$ffff
	dc.w	$f8,(PLANES+PLSIZE*6)>>16,$fa,(PLANES+PLSIZE*6)&$ffff
	dc.w	$fc,(PLANES+PLSIZE*7)>>16,$fe,(PLANES+PLSIZE*7)&$ffff
	dc.w	$120,0,$122,SPRITE
	dc.w	$124,0,$126,NULLSPR
	dc.w	$128,0,$12a,NULLSPR
	dc.w	$12c,0,$12e,NULLSPR
	dc.w	$130,0,$132,NULLSPR
	dc.w	$134,0,$136,NULLSPR
	dc.w	$138,0,$13a,NULLSPR
	dc.w	$13c,0,$13e,NULLSPR
	dc.w	$100,$0211		; BPLCON0: 8 planes (BPU3), COLOR, ECSENA
	dc.w	$102,$0000		; BPLCON1
	dc.w	$104,$0024		; BPLCON2: sprites in front
	dc.w	$10c,$0011		; BPLCON4
	dc.w	$1fc,$0007		; FMODE: bitplanes 64 bits, sprites 32 pixels
	dc.w	$8601,$fffe		; row 90: HAM8
	dc.w	$100,$0a11
	dc.w	$a401,$fffe		; row 120: BPLAM $C8
	dc.w	$100,$0211
	dc.w	$10c,$c811
	dc.w	$c201,$fffe		; row 150: dual playfield, PF2OF 16
	dc.w	$10c,$0011
	dc.w	$106,$1000
	dc.w	$100,$0611
	dc.w	$e001,$fffe		; row 180: sprites from bank 3
	dc.w	$100,$0211
	dc.w	$106,$0c00
	dc.w	$10c,$0031
	dc.w	$ffdf,$fffe		; row 220 (line $108): 16-bit fetches
	dc.w	$0801,$fffe
	dc.w	$1fc,$0000		; FMODE 0: a fetch unit of 16 pixels
	dc.w	$102,$0c00		; BPLCON1: PF1H6-7, 48 pixels on a fetch of 64
	dc.w	$ffff,$fffe		; the end
coplist_end

; sprite 0, 32 pixels wide: lines $E5-$EE, from lores position $C1, colour 1
sprite	dc.w	$e560,0,$ef00,0		; POS and CTL: the first word of each fetch
	rept	10
	dc.l	$ffffffff,0		; DATA, DATB
	endr
	dc.l	0,0
sprite_end

t_lisa	dc.b	"DENISEID is not Lisa's ($F8)",0
	even
