; A WHDLoad Slave of ami68x's own for kickemu (tests/run_whd.sh): it asks
; for a Kickstart image by a table (ws_kickcrc = -1: the first name is not
; there, the second is), finds ExpMem at $200000 (below 16 MB: some Slaves
; check that the top byte of an address is 0 or ExpMem's) and the CRC16 of
; the image loaded in ws_kickcrc, patches the image (resload_Patch at
; ExpMem) and jumps to its entry, as kick13.s does. The image also stays at
; the ROM's address ($FC0000 for 256 KB), where its absolute jumps go: the
; two copies are one, a write to either shows in the other.
; The image is not a Kickstart: tests/whdkick.py makes it, with a CRC16 of
; $C0DE. Its code at $D2 takes its own address with lea (pc), reads a long
; at $FC0010 and jumps to $FC0200, where an ILLEGAL is patched into a jmp
; back here. Assembled with -DOLD=1 it is a Slave from before ws_kickname
; that calls resload_LoadKick: ExpMem moves to $200000 first. Built with
; vasm (vasmm68k_mot -Fhunkexe -nosym). A failed check ends it with
; TDREASON_FAILMSG; all good: TDREASON_OK.

resload_Abort		= 4
resload_Patch		= 100
resload_LoadKick	= 104

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43

KSIZE	= $40000
KCRC	= $C0DE
EXPMEM	= KSIZE+$10000		; the Kickstart, then 64 KB of fast memory

BAD	macro
	lea	(\1,pc),a0
	bra	fail
	endm

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	ifd	OLD
	dc.w	15			; ws_Version: no ws_kickname yet
	else
	dc.w	16			; ws_Version
	endc
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	$10000			; ws_BaseMemSize
	dc.l	0			; ws_ExecInstall
	dc.w	start-base		; ws_GameLoader
	dc.w	0			; ws_CurrentDir
	dc.w	0			; ws_DontCache
	dc.b	0			; ws_keydebug
	dc.b	$59			; ws_keyexit = F10
expmem	dc.l	EXPMEM			; ws_ExpMem
	dc.w	name-base		; ws_name
	dc.w	copy-base		; ws_copy
	dc.w	info-base		; ws_info
	dc.w	ktab-base		; ws_kickname: a table
	dc.l	KSIZE			; ws_kicksize
kcrc	dc.w	-1			; ws_kickcrc: -1, the table

ktab	dc.w	$1234,kname0-base	; not there
	dc.w	KCRC,kname-base
	dc.w	0

name	dc.b	"ami68x kickemu test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/kick.s",0
kname0	dc.b	"kick00000.none",0
kname	dc.b	"kick34005.A500",0
	even

start	move.l	a0,a5			; A5 = resload
	lea	(_resload,pc),a1
	move.l	a0,(a1)
	ifd	OLD
	move.l	#KSIZE,d0
	move.w	#KCRC,d1
	lea	(kname,pc),a0
	jsr	(resload_LoadKick,a5)
	else
	move.w	(kcrc,pc),d0		; the CRC16 of the image loaded
	cmp.w	#KCRC,d0
	beq.s	.crc
	BAD	m_crc
.crc
	endc
	move.l	(expmem,pc),d0		; ExpMem below 16 MB
	cmp.l	#$200000,d0
	beq.s	.exp
	BAD	m_exp
.exp	move.l	d0,a0
	move.l	a0,a1
	add.l	#KSIZE,a1
	move.l	#$a5a5a5a5,(a1)	; the fast memory after the image
	cmp.l	#$a5a5a5a5,(a1)
	beq.s	.fast
	BAD	m_fast
.fast	move.l	#$5a5a1234,($20,a0)	; ExpMem -> the ROM's address
	cmp.l	#$5a5a1234,$fc0020
	beq.s	.mir1
	BAD	m_mir1
.mir1	move.w	#$4321,$fc0024		; the ROM's address -> ExpMem
	cmp.w	#$4321,($24,a0)
	beq.s	.mir2
	BAD	m_mir2
.mir2	lea	(plist,pc),a0
	move.l	(expmem,pc),a1
	jsr	(resload_Patch,a5)
	move.l	(expmem,pc),a0
	jmp	(2,a0)			; the image's entry

plist	dc.w	$8002,$0200,back-plist	; PL_P $200,back
	dc.w	0			; PL_END

back	cmp.l	#$fc0000,a1		; lea (pc) in the image: it ran at $FC00D2
	beq.s	.pc
	BAD	m_pc
.pc	cmp.l	#$12345678,d0		; the long at $FC0010
	beq.s	.ok
	BAD	m_data
.ok	pea	TDREASON_OK
	move.l	(_resload,pc),a5
	jmp	(resload_Abort,a5)

fail	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	move.l	(_resload,pc),a5
	jmp	(resload_Abort,a5)

_resload dc.l	0

m_crc	dc.b	"ws_kickcrc is not the CRC16 of the image loaded",0
m_exp	dc.b	"ExpMem is not at $200000",0
m_mir1	dc.b	"a write to ExpMem is not at $FC0020",0
m_mir2	dc.b	"a write to $FC0024 is not in ExpMem",0
m_fast	dc.b	"no fast memory after the Kickstart",0
m_pc	dc.b	"the image did not run at $FC0000",0
m_data	dc.b	"the long at $FC0010 is wrong",0
	even
