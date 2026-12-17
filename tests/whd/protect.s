; A WHDLoad Slave of ami68x's own for resload_Protect* (tests/run_whd.sh):
; WHDLoad's MMU, here the host's pages. Accesses on a protected page but
; outside the area go on; the blitter may write in a write-protected area
; (only the CPU is checked); ProtectRemove gives the memory back; an
; instruction copied before ProtectSMC runs. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). A failed check ends it with
; TDREASON_FAILMSG; all good: TDREASON_OK. Custom1 picks a case that must
; stop it instead:
;   1  a word written in a ProtectWrite area: TDREASON_EXCEPTION "Access Fault"
;   2  a long read from a ProtectRead area: TDREASON_EXCEPTION "Access Fault"
;   3  ProtectReadWrite on the page of the SSP: TDREASON_ILLEGALARGS
;   4  code changed in a ProtectSMC area, then run: TDREASON_SMC
;   5  ProtectRemove of an area that was not protected: TDREASON_ILLEGALARGS
;   6  a byte read from a ProtectReadWrite area: TDREASON_EXCEPTION

resload_Abort		= 4
resload_Control		= 52
resload_ProtectRead	= 60
resload_ProtectReadWrite = 64
resload_ProtectWrite	= 68
resload_ProtectRemove	= 72
resload_ProtectSMC	= 92

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43
WHDLTAG_CUSTOM1_GET	= $88000007

BASEMEM	= $10000
WA	= $5000			; the write protected area: 4 bytes at $8002
RA	= $6000			; the read protected area: 2 bytes at $9006
CODE	= $7000			; ProtectSMC

BAD	macro
	lea	(\1,pc),a0
	bra	fail
	endm

PROT	macro			; length, address, function
	move.l	#\1,d0
	lea	\2,a0
	jsr	(\3,a5)
	endm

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

name	dc.b	"ami68x Protect test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/protect.s",0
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

	; the memory as it was
	move.l	#$11223344,WA+2.w
	move.l	#$55667788,RA+4.w
	move.w	#$7000|5,CODE.w		; moveq #5,d0
	move.w	#$4e75,CODE+2.w		; rts

	cmp.l	#3,d7			; the stack's page: refused
	bne.s	.c3
	PROT	16,BASEMEM-$100,resload_ProtectReadWrite
	BAD	t_c3
.c3	cmp.l	#5,d7			; nothing protected there
	bne.s	.c5
	PROT	4,WA,resload_ProtectRemove
	BAD	t_c5
.c5

	; ---- ProtectWrite: 4 bytes at WA+2 ----
	PROT	4,WA+2,resload_ProtectWrite
	cmp.l	#$11223344,WA+2.w	; reading is fine
	beq.s	.w0
	BAD	t_wread
.w0	move.w	#$abcd,WA.w		; the same page, outside the area
	move.b	#$ef,WA+6.w
	cmp.w	#$abcd,WA.w
	bne.s	.w1
	cmp.b	#$ef,WA+6.w
	beq.s	.w2
.w1	BAD	t_wnear
.w2	move.l	#$01020304,WA+$100.w
	cmp.l	#$01020304,WA+$100.w
	beq.s	.w3
	BAD	t_wnear
.w3	cmp.l	#1,d7
	bne.s	.c1
	move.w	#1,WA+4.w		; in the area
	BAD	t_c1
.c1
	; the blitter writes there: not the CPU
	move.w	#$8240,($96,a6)		; DMAEN BLTEN
	move.w	#$01ff,($40,a6)		; BLTCON0: D only, minterm $FF
	clr.w	($42,a6)		; BLTCON1
	move.l	#WA+2,($54,a6)		; BLTDPT
	clr.w	($66,a6)		; BLTDMOD
	move.w	#(1<<6)|2,($58,a6)	; BLTSIZE: 2 words
.bw	btst	#14-8,($2,a6)
	bne.s	.bw
	cmp.l	#$ffffffff,WA+2.w
	beq.s	.w4
	BAD	t_blit
.w4	PROT	4,WA+2,resload_ProtectRemove
	move.l	#$12345678,WA+2.w	; free again
	cmp.l	#$12345678,WA+2.w
	beq.s	.w5
	BAD	t_wfree

	; ---- ProtectRead: 2 bytes at RA+6 ----
.w5	PROT	2,RA+6,resload_ProtectRead
	cmp.w	#$5566,RA+4.w		; RA+4, RA+5: outside
	bne.s	.r0
	move.w	#$4242,RA+6.w		; a write is fine
	move.w	RA+8.w,d0
	movem.l	RA+$40.w,d0-d6		; several reads on the page
	cmp.l	#2,d7
	bne.s	.c2
	move.l	RA+4.w,d0		; meets RA+6
	BAD	t_c2
.c2	PROT	2,RA+6,resload_ProtectRemove
	cmp.w	#$4242,RA+6.w
	beq.s	.r1
.r0	BAD	t_read

	; ---- ProtectReadWrite: 1 byte ----
.r1	PROT	1,RA+$11,resload_ProtectReadWrite
	move.b	RA+$10.w,d0
	move.b	RA+$12.w,d0
	cmp.l	#6,d7
	bne.s	.c6
	tst.b	RA+$11.w
	BAD	t_c6
.c6	PROT	1,RA+$11,resload_ProtectRemove

	; ---- ProtectSMC: what was there before runs; what is changed stops it ----
	PROT	$100,CODE,resload_ProtectSMC
	moveq	#0,d0
	jsr	CODE.w
	cmp.l	#5,d0
	beq.s	.s0
	BAD	t_smc
.s0	move.w	#$1234,CODE+$80.w	; data there, never run: fine
	cmp.l	#4,d7
	bne.s	.c4
	move.w	#$7000|6,CODE.w		; moveq #6,d0
	jsr	CODE.w
	BAD	t_c4
.c4	PROT	$100,CODE,resload_ProtectRemove

	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

fail	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

t_c1	dc.b	"a write in a ProtectWrite area went on",0
t_c2	dc.b	"a read of a ProtectRead area went on",0
t_c3	dc.b	"ProtectReadWrite on the stack's page was taken",0
t_c4	dc.b	"changed code in a ProtectSMC area ran",0
t_c5	dc.b	"ProtectRemove of nothing was taken",0
t_c6	dc.b	"a read of a ProtectReadWrite area went on",0
t_wread	dc.b	"a ProtectWrite area cannot be read",0
t_wnear	dc.b	"a write next to a ProtectWrite area went wrong",0
t_blit	dc.b	"the blitter did not write in a ProtectWrite area",0
t_wfree	dc.b	"after ProtectRemove the memory is not writable",0
t_read	dc.b	"a ProtectRead page went wrong",0
t_smc	dc.b	"code in a ProtectSMC area did not run",0
	even
