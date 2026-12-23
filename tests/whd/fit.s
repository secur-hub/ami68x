; A WHDLoad Slave of ami68x's own for the part of the frame Fit=Zoom and
; Stretch show, and for the place of AGA's wide fetches, under
; ami68x --whdload with the option AGA (tests/run_whd.sh). Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). It never ends by itself: the test reads
; the places (AMI68X_WHDBOX=1), saves a frame of the last part and types F10.
;
; Three pictures, one after another:
;   1  60 frames, the usual 320 x 256: 34,32 640x512 in the frame
;   2  after 5 black frames, for 60 more: as in Toki, a window from 145 to
;      400 with data only from 177, lines 60 to 235. It must be fitted from
;      its first frame, without the 32 empty pixels at the left: 130,64 446x352
;   3  right after, no black in between, other colours: 34,32 640x312. As in
;      Oscar's panel, FMODE 1 (32 bits a fetch) and DDFSTRT $30: the data show
;      from 129, as with $38, not 16 pixels before. The plane's first word is
;      set: a red column 16 pixels wide at the window's left edge

BASEMEM	= $40000
COPPER	= $3000
PLANE	= $20000
COLUMN	= $24000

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

name	dc.b	"ami68x picture's place test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/fit.s",0
	even

start	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off
	lea	PLANE,a0		; a plane all set
	move.w	#40*256/4-1,d0
.set	move.l	#-1,(a0)+
	dbf	d0,.set
	lea	COLUMN,a0		; a plane with each row's first word set
	move.w	#256-1,d0
.row	move.l	#$ffff0000,(a0)+
	moveq	#9-1,d1
.clr	clr.l	(a0)+
	dbf	d1,.clr
	dbf	d0,.row
	lea	(coplist,pc),a0
	lea	COPPER,a1
	moveq	#(coplist_end-coplist)/2-1,d0
.cop	move.w	(a0)+,(a1)+
	dbf	d0,.cop
	move.l	#COPPER,($80,a6)	; COP1LC
	clr.l	($108,a6)		; BPL1MOD, BPL2MOD
	clr.w	($102,a6)		; BPLCON1
	clr.w	($104,a6)		; BPLCON2
	clr.w	($1fc,a6)		; FMODE

	bsr	below
	move.w	#$2c81,($8e,a6)		; DIWSTRT
	move.w	#$2cc1,($90,a6)		; DIWSTOP
	move.w	#$0038,($92,a6)		; DDFSTRT
	move.w	#$00d0,($94,a6)		; DDFSTOP
	move.w	#$1200,($100,a6)	; BPLCON0: a plane
	clr.w	($180,a6)
	move.w	#$f00,($182,a6)
	move.w	#$8380,($96,a6)		; DMA on: copper, bitplanes
	moveq	#60,d2
	bsr.s	frames

	clr.w	($182,a6)		; black
	moveq	#5,d2
	bsr.s	frames

	move.w	#$3c91,($8e,a6)
	move.w	#$ec90,($90,a6)
	move.w	#$0050,($92,a6)
	move.w	#$00c0,($94,a6)
	move.w	#$0f0,($182,a6)
	moveq	#60,d2
	bsr.s	frames

	move.w	#$2c81,($8e,a6)
	move.w	#$c8c1,($90,a6)
	move.w	#$0030,($92,a6)
	move.w	#$00c0,($94,a6)
	move.w	#$0001,($1fc,a6)
	move.w	#$00f,($180,a6)
	move.w	#$f00,($182,a6)
	move.w	#COLUMN&$ffff,COPPER+6
.end	bra.s	.end

frames	bsr.s	below			; D2 frames, from below the picture to there
	subq.w	#1,d2
	bne.s	frames
	rts

below	move.w	#290,d1			; past line 301
	bsr.s	line
	move.w	#302,d1
line	move.l	($4,a6),d0		; VPOSR, VHPOSR
	lsr.l	#8,d0
	and.w	#$1ff,d0
	cmp.w	d1,d0
	bne.s	line
	rts

coplist	dc.w	$e0,PLANE>>16,$e2,PLANE&$ffff
	dc.w	$ffff,$fffe
coplist_end
