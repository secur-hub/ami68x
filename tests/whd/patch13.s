; A WHDLoad Slave of ami68x's own (tests/run_whd.sh) made for WHDLoad 13,
; like Cannon Fodder CD32 1.2: its patch list skips 2 bytes with PL_S (no room
; for a BRA.W: WHDLoad writes a NOP, fixed in 13.0) and writes a long at an
; odd address with PL_L (WHDLoad checks the alignment only for Slaves made
; for 17 or later; QA 5005/5006 check that). Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). A failed check ends it with
; TDREASON_FAILMSG; all good: TDREASON_OK.

resload_Abort		= 4
resload_Patch		= 100

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

BASEMEM	= $10000
CODE	= $1000

PLCMD_END	= 0
PLCMD_S		= 4
PLCMD_L		= 8
PLW		= $8000		; the address as a word

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	13			; ws_Version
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

name	dc.b	"ami68x patch list test (WHDLoad 13)",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/patch13.s",0
	even

start	move.l	a0,a5			; A5 = resload
	lea	CODE.w,a1
	move.l	#$70057207,(a1)		; moveq #5,d0; moveq #7,d1
	move.w	#$4e75,(4,a1)		; rts
	clr.l	($10,a1)
	clr.l	($14,a1)
	lea	(plist,pc),a0
	jsr	(resload_Patch,a5)

	cmp.w	#$4e71,CODE.w		; PL_S 0,2: a NOP
	bne.s	.s0
	cmp.w	#$7207,CODE+2.w		; the next instruction untouched
	beq.s	.s1
.s0	lea	(t_skip,pc),a0
	bra.s	fail
.s1	moveq	#9,d0
	moveq	#0,d1
	jsr	CODE.w
	cmp.l	#9,d0			; moveq #5,d0 skipped
	bne.s	.s0
	cmp.l	#7,d1
	bne.s	.s0

	lea	CODE+$10.w,a0		; PL_L $11,"DISK"
	lea	(t_disk,pc),a1
	moveq	#5,d0
.l0	cmpm.b	(a0)+,(a1)+
	dbne	d0,.l0
	beq.s	.ok
	lea	(t_odd,pc),a0
	bra.s	fail

.ok	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

fail	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

plist	dc.w	PLW|PLCMD_S,0,0		; PL_S 0,2
	dc.w	PLW|PLCMD_L,$11		; PL_L $11,"DISK"
	dc.b	"DISK"
	dc.w	PLCMD_END

t_disk	dc.b	0,"DISK",0
t_skip	dc.b	"PL_S of 2 bytes did not write a NOP",0
t_odd	dc.b	"PL_L at an odd address did not write its long",0
	even
