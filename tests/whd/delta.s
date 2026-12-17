; A WHDLoad Slave of ami68x's own for resload_Delta (tests/run_whd.sh):
; it loads src.bin, d.wdlt and dst.bin made by tests/whddelta.py, applies
; the WDelta file to src.bin and compares the result with dst.bin. The
; damaged d.wdlt files of whddelta.py stop it with TDREASON_WDLTWD,
; WDLTIN, WDLTAPPLY or WDLTOUT. Built with vasm (vasmm68k_mot -Fhunkexe
; -nosym). A failed check ends it with TDREASON_FAILMSG; all good:
; TDREASON_OK.

resload_Abort		= 4
resload_LoadFile	= 8
resload_Delta		= 108

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

SRC	= $10000
WDLT	= $20000
OUT	= $30000
DST	= $40000

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	11			; ws_Version: resload_Delta
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	$60000			; ws_BaseMemSize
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

name	dc.b	"ami68x Delta test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/delta.s",0
n_src	dc.b	"src.bin",0
n_wdlt	dc.b	"d.wdlt",0
n_dst	dc.b	"dst.bin",0
	even

start	move.l	a0,a5			; A5 = resload
	lea	(n_src,pc),a0
	lea	SRC,a1
	jsr	(resload_LoadFile,a5)
	lea	(n_wdlt,pc),a0
	lea	WDLT,a1
	jsr	(resload_LoadFile,a5)
	lea	(n_dst,pc),a0
	lea	DST,a1
	jsr	(resload_LoadFile,a5)
	move.l	d0,d7			; D7 = length of dst.bin
	lea	SRC,a0
	lea	OUT,a1
	lea	WDLT,a2
	jsr	(resload_Delta,a5)
	lea	OUT,a0
	lea	DST,a1
	move.l	d7,d0
	subq.l	#1,d0
.cmp	cmpm.b	(a0)+,(a1)+
	bne.s	.bad
	dbf	d0,.cmp
	cmp.l	(WDLT+8),d7		; the header's output length
	bne.s	.bad
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)
.bad	pea	(m_bad,pc)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

m_bad	dc.b	"the result is not dst.bin",0
	even
