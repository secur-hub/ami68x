; A WHDLoad Slave of ami68x's own for the blitter against the beam under
; ami68x --whdload (tests/run_whd.sh): a blit over the plane on the screen
; goes on while the beam shows it, so the lines the beam comes to first
; still have what was there (Toki draws its next picture that way).
; Built with vasm (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself:
; the test saves a frame (AMI68X_WHDSHOT) and types F10 (AMI68X_WHDKEYS),
; then checks its pixels.
;
; Each frame is the same: plane 1 empty (COLOR00, blue); at line 100 a blit
; with the four channels fills it (COLOR01, red); at line 301, below the
; picture, another one empties it. The picture is 320 x 256 from line 44,
; with 5 planes, which take 100 of a line's 227 colour clocks; 4 go to the
; refresh. That leaves 123, 30.75 words of the blit, 1.54 lines of the plane.
;   Custom1=0  from the top: the beam, at line 56 of the plane, is caught at
;              line 160 or so: blue above, red below (line 87 or so if the
;              planes took nothing from the blitter)
;   Custom1=1  from the bottom (descending): they meet at line 134 or so

resload_Control		= 52
WHDLTAG_CUSTOM1_GET	= $88000007

BASEMEM	= $40000
COPPER	= $3000
SOURCE	= $8000
PLANE	= $20000
EMPTY	= $24000
SIZE	= 40*256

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

name	dc.b	"ami68x blitter and beam test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/blitbeam.s",0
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
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off

	lea	PLANE,a0		; both planes empty
	move.w	#$8000/4-1,d0
.clr	clr.l	(a0)+
	dbf	d0,.clr
	lea	(coplist,pc),a0
	lea	COPPER,a1
	moveq	#(coplist_end-coplist)/2-1,d0
.cop	move.w	(a0)+,(a1)+
	dbf	d0,.cop

	move.w	#$2c81,($8e,a6)		; DIWSTRT
	move.w	#$2cc1,($90,a6)		; DIWSTOP
	move.w	#$0038,($92,a6)		; DDFSTRT
	move.w	#$00d0,($94,a6)		; DDFSTOP
	clr.l	($108,a6)		; BPL1MOD, BPL2MOD
	clr.w	($102,a6)		; BPLCON1
	move.w	#$5200,($100,a6)	; BPLCON0: 5 planes
	clr.w	($104,a6)		; BPLCON2
	move.w	#$00f,($180,a6)		; COLOR00 blue
	move.w	#$f00,($182,a6)		; COLOR01 red
	move.l	#COPPER,($80,a6)	; COP1LC
	move.w	d0,($88,a6)		; COPJMP1
	move.w	#$83c0,($96,a6)		; DMA on: copper, bitplanes, blitter
	move.l	#$ffffffff,($44,a6)	; BLTAFWM, BLTALWM
	clr.l	($60,a6)		; the modulos
	clr.l	($64,a6)

.frame	move.w	#100,d1
	bsr.s	line
	move.w	#$0fff,($40,a6)		; BLTCON0: A B C D, all ones
	moveq	#0,d0			; BLTCON1
	move.l	#SOURCE,d2
	move.l	#PLANE,d3
	tst.l	d7
	beq.s	.up
	moveq	#2,d0			; descending: from the last word
	add.l	#SIZE-2,d2
	add.l	#SIZE-2,d3
.up	move.w	d0,($42,a6)
	move.l	d2,($48,a6)		; BLTCPT, BLTBPT, BLTAPT
	move.l	d2,($4c,a6)
	move.l	d2,($50,a6)
	move.l	d3,($54,a6)		; BLTDPT
	move.w	#(256<<6)|20,($58,a6)
	bsr.s	wait
	move.w	#301,d1
	bsr.s	line
	move.l	#$01000000,($40,a6)	; BLTCON0: D only, zeroes
	move.l	#PLANE,($54,a6)
	move.w	#(256<<6)|20,($58,a6)
	bsr.s	wait
	bra.s	.frame

wait	btst	#14-8,($2,a6)
	bne.s	wait
	rts

line	move.l	($4,a6),d0		; VPOSR, VHPOSR
	lsr.l	#8,d0
	and.w	#$1ff,d0
	cmp.w	d1,d0
	bne.s	line
	rts

coplist	dc.w	$e0,PLANE>>16,$e2,PLANE&$ffff
	dc.w	$e4,EMPTY>>16,$e6,EMPTY&$ffff
	dc.w	$e8,EMPTY>>16,$ea,EMPTY&$ffff
	dc.w	$ec,EMPTY>>16,$ee,EMPTY&$ffff
	dc.w	$f0,EMPTY>>16,$f2,EMPTY&$ffff
	dc.w	$ffff,$fffe
coplist_end
