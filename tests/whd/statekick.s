; A WHDLoad Slave of ami68x's own for the states of the Slaves that call
; resload_LoadKick (tests/run_whd.sh). Resumed from its first instruction
; (Resume=Yes), a game has not called it yet in that run, and the image
; (tests/whdkick.py: not a Kickstart) must be at the ROM's address all the
; same, still one with its copy in ExpMem. The main loop checks it for ever:
; a long of the image at $FC0010, and a count written in ExpMem that must
; read back at $FC0024. The image's size goes where a Kickstart has it, 20
; bytes before its end, for the states that do not say it themselves. The
; quit key ends it; a failed check, TDREASON_FAILMSG. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym).

resload_Abort		= 4
resload_LoadKick	= 104
TDREASON_FAILMSG	= 43

KSIZE	= $40000

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	15			; ws_Version: no ws_kickname yet
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	$10000			; ws_BaseMemSize
	dc.l	0			; ws_ExecInstall
	dc.w	start-base		; ws_GameLoader
	dc.w	0			; ws_CurrentDir
	dc.w	0			; ws_DontCache
	dc.b	0			; ws_keydebug
	dc.b	$59			; ws_keyexit = F10
expmem	dc.l	KSIZE+$10000		; ws_ExpMem
	dc.w	name-base		; ws_name
	dc.w	copy-base		; ws_copy
	dc.w	info-base		; ws_info

name	dc.b	"ami68x state and LoadKick test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/statekick.s",0
kname	dc.b	"kick34005.A500",0
	even

start	move.l	a0,a5			; A5 = resload
	move.w	#$7fff,$dff096
	move.w	#$7fff,$dff09a
	move.l	#KSIZE,d0
	move.w	#$c0de,d1
	lea	(kname,pc),a0
	jsr	(resload_LoadKick,a5)
	move.l	(expmem,pc),a4
	move.l	a4,a0
	add.l	#KSIZE-20,a0
	move.l	#KSIZE,(a0)
	moveq	#0,d7
.loop	addq.l	#1,d7
	move.l	d7,($24,a4)
	cmp.l	$fc0024,d7
	bne.s	.bad
	move.l	$fc0010,d0
	cmp.l	#$12345678,d0
	beq.s	.loop
.bad	pea	(m_rom,pc)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

m_rom	dc.b	"the image is not at the ROM's address",0
	even
