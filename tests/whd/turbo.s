; A WHDLoad Slave of ami68x's own for the CPU's speed (tests/run_whd.sh):
; the option Turbo, Turbo=Auto and the game's .ami68x file. Custom1 says
; how many times faster than an A500's 68000 it expects the CPU to be (0
; or 1: an A500's). A VBL interrupt counts the frames in memory, as games
; do; the main loop counts the turns of a loop (a register goes up, memory
; is read, no chip register) during 10 frames: the chips keep their time
; with Turbo, so the count grows with the CPU. Custom2=0: a game that
; waits first (a loop on the frame count that changes no register, 3
; frames), then works without waiting; the automatic Turbo sees it late
; and goes 4 times as fast after a frame (the count starts 2 frames
; later). Custom2=1: a game that never waits; the automatic Turbo leaves
; it an A500's. On an A500's 68000 the count is TURNS (cputime.c); it must
; be Custom1 times that, within 5 %. Built with vasm (vasmm68k_mot
; -Fhunkexe -nosym). It ends with TDREASON_OK, or a failed check with
; TDREASON_FAILMSG.

resload_Abort		= 4
resload_Control		= 52

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

WHDLTAG_CUSTOM1_GET	= $88000007
WHDLTAG_CUSTOM2_GET	= $88000008

FRAMES	= $100				; the frame count (the VBL interrupt)
TURNS	= 44378				; 10 PAL frames on an A500's 68000 (32 cycles a turn, and the VBL)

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

name	dc.b	"ami68x Turbo test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/turbo.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM2_GET
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1: the speed expected
	move.l	(12,a7),d6		; D6 = Custom2: 0 waits first, 1 never waits
	lea	(20,a7),a7
	tst.l	d7
	bne.s	.k
	moveq	#1,d7
.k	lea	$dff000,a6
	move.w	#$7fff,($96,a6)		; DMA off
	move.w	#$7fff,($9a,a6)		; interrupts off
	move.w	#$7fff,($9c,a6)
	lea	FRAMES,a2
	clr.l	(a2)
	lea	(vbl,pc),a0
	move.l	a0,$6c
	move.w	#$c020,($9a,a6)		; VERTB
	move.w	#$2000,sr

	moveq	#0,d0
	moveq	#3,d3			; 3 frames: waiting, or working
	tst.l	d6
	bne.s	.busy
.wait	cmp.l	(a2),d3			; nothing changes but the count
	bne.s	.wait
	bra.s	.go
.busy	addq.l	#1,d0
	cmp.l	(a2),d3
	bne.s	.busy
.go	addq.l	#2,d3			; 2 frames for the automatic Turbo to see
.skip	addq.l	#1,d0
	cmp.l	(a2),d3
	bne.s	.skip
	moveq	#0,d0			; the turns
	add.l	#10,d3			; in 10 frames
.loop	addq.l	#1,d0
	cmp.l	(a2),d3
	bne.s	.loop
	move.w	#$7fff,($9a,a6)

	move.l	#TURNS,d1		; what is expected
	mulu	d7,d1
	move.l	d1,d3			; 5 % of it
	divu	#20,d3
	and.l	#$ffff,d3
	move.l	d1,d4
	sub.l	d3,d4
	lea	(t_slow,pc),a0
	cmp.l	d4,d0
	blo.s	fail
	add.l	d3,d1
	lea	(t_fast,pc),a0
	cmp.l	d1,d0
	bhi.s	fail
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

fail	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

vbl	addq.l	#1,FRAMES
	move.w	#$0020,$dff09c
	move.w	#$0020,$dff09c
	rte

t_slow	dc.b	"the CPU is slower than Custom1 says",0
t_fast	dc.b	"the CPU is faster than Custom1 says",0
	even
