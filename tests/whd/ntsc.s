; A WHDLoad Slave of ami68x's own for PAL and NTSC (tests/run_whd.sh).
; Custom1 says which machine it expects: 0 PAL (the default), 1 NTSC (the
; NTSC option). It checks the Agnus ID in VPOSR (bit 12: NTSC), the
; E clock and the monitor that resload_Control gives (709379 and
; PAL_MONITOR_ID, 715909 and NTSC_MONITOR_ID), that Private3 is not 0 (a
; registered WHDLoad, for the Slaves of its shareware years), the lines of a frame read
; from the beam (VPOSR/VHPOSR: the last one 312 PAL, 262 NTSC); then it
; writes BEAMCON0 with the other PAL bit and checks that the frames have the
; other number of lines. It shows COLOR00 green, so a frame saved before the
; switch has the size of the machine's picture. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). It ends with TDREASON_OK, or a failed
; check with TDREASON_FAILMSG.

resload_Abort		= 4
resload_Control		= 52

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

WHDLTAG_ECLOCKFREQ_GET	= $88000001
WHDLTAG_MONITOR_GET	= $88000002
WHDLTAG_Private3	= $88000005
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

name	dc.b	"ami68x PAL and NTSC test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/ntsc.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1: 1 NTSC
	lea	(12,a7),a7
	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off
	move.w	#$0f0,($180,a6)		; COLOR00 green

	; the Agnus ID
	move.w	($4,a6),d0
	moveq	#0,d1
	btst	#12,d0
	beq.s	.pal
	moveq	#1,d1
.pal	lea	(t_id,pc),a0
	cmp.l	d7,d1
	bne	fail

	; the E clock and the monitor
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_MONITOR_GET
	clr.l	-(a7)
	pea	WHDLTAG_ECLOCKFREQ_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d0
	move.l	(12,a7),d1
	lea	(20,a7),a7
	lea	(t_tags,pc),a0
	tst.l	d7
	bne.s	.tn
	cmp.l	#709379,d0
	bne	fail
	cmp.l	#$00021000,d1
	bne	fail
	bra.s	.lines
.tn	cmp.l	#715909,d0
	bne	fail
	cmp.l	#$00011000,d1
	bne	fail

	; registered
.lines	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_Private3
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d0
	lea	(12,a7),a7
	lea	(t_reg,pc),a0
	tst.l	d0
	beq	fail

	; the lines of a frame
	moveq	#6,d2
	bsr	frames
	lea	(t_lines,pc),a0
	move.l	#262,d1
	tst.l	d7
	bne.s	.l1
	move.l	#312,d1
.l1	cmp.l	d1,d0
	bne	fail

	; BEAMCON0 with the other PAL bit
	move.w	#$0020,d0
	tst.l	d7
	bne.s	.b1
	moveq	#0,d0
.b1	move.w	d0,($1dc,a6)
	moveq	#3,d2
	bsr	frames
	lea	(t_beamcon,pc),a0
	move.l	#312,d1
	tst.l	d7
	bne.s	.b2
	move.l	#262,d1
.b2	cmp.l	d1,d0
	bne	fail

	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

; D2 frames go by; D0 = the last line of the last whole one
frames	moveq	#0,d0			; the highest line of this frame
	moveq	#0,d3			; the line before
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

fail	pea	(a0)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

t_id		dc.b	"VPOSR: the Agnus ID is not the machine's",0
t_tags		dc.b	"resload_Control: the E clock or the monitor are not the machine's",0
t_reg	dc.b	"Private3: 0, not registered",0
t_lines		dc.b	"the frames do not have the machine's lines",0
t_beamcon	dc.b	"BEAMCON0's PAL bit does not change the lines of a frame",0
