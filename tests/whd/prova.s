; A WHDLoad Slave of ami68x's own, for ami68x --whdload (tests/run_whd.sh):
; the resload functions WHDLoad's QA suite does not check, and the machine
; state at the start. Written from WHDLoad's autodoc and whdload.i; built with
; vasm (vasmm68k_mot -Fhunkexe -nosym). Every failed check ends the program
; with TDREASON_FAILMSG and a text that says which one; all good: TDREASON_OK.
; Expects the data directory made by run_whd.sh: sub/a.txt ("ciao\n"),
; sub/B.txt, sub/dir/, disk.1 (1024 bytes, byte n = n & 255), pack.tpwm
; ("Amiga! " 40 times, TPWM-packed), bad.rnc (RNC1 with a wrong CRC);
; options Custom2=77 FileLog. With Custom3=1 it loads bad.rnc, and WHDLoad
; must stop it with TDREASON_DECRUNCH.

resload_Abort		= 4
resload_LoadFile	= 8
resload_SaveFile	= 12
resload_ListFiles	= 20
resload_Decrunch	= 24
resload_LoadFileDecrunch = 28
resload_GetFileSize	= 36
resload_DiskLoad	= 40
resload_CRC16		= 48
resload_Control		= 52
resload_SaveFileOffset	= 56
resload_LoadFileOffset	= 76
resload_Relocate	= 80
resload_DeleteFile	= 88
resload_GetFileSizeDec	= 112
resload_PatchSeg	= 116
resload_Examine		= 120
resload_ExNext		= 124
resload_VSNPrintF	= 132
resload_Log		= 136

TDREASON_OK		= -1
TDREASON_FAILMSG	= 43
WHDLTAG			= $88000000
WHDLTAG_BUTTONWAIT_GET	= WHDLTAG+6
WHDLTAG_CUSTOM2_GET	= WHDLTAG+8
WHDLTAG_CUSTOM3_GET	= WHDLTAG+9
WHDLTAG_IOERR_GET	= WHDLTAG+14
WHDLTAG_VERSION_GET	= WHDLTAG+17
WHDLTAG_TIME_GET	= WHDLTAG+20
WHDLTAG_KEYTRANS_GET	= WHDLTAG+22
WHDLTAG_EXPMEMSIZE_GET	= WHDLTAG+40
WHDLTAG_ALIGN		= $88100002
WHDLTAG_LOADSEG		= $88100003

BASEMEM	= $10000
EXPMEM	= $8000

BAD	macro
	lea	(\1,pc),a0
	bra	fail
	endm

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	dc.w	(1<<1)|(1<<13)		; ws_Flags: NoError Examine
	dc.l	BASEMEM			; ws_BaseMemSize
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
	dc.w	0			; ws_kickname
	dc.l	0			; ws_kicksize
	dc.w	0			; ws_kickcrc
	dc.w	0			; ws_config

name	dc.b	"ami68x resload test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/prova.s",0
	even

start	move.l	a0,a5			; A5 = resload
; --- the machine as WHDLoad leaves it
	move	sr,d0
	cmp.w	#$2000,d0
	beq	.sr
	BAD	t_sr
.sr	cmp.l	#BASEMEM,a7
	beq	.ssp
	BAD	t_ssp
.ssp	move.l	usp,a1
	cmp.l	#BASEMEM-$400,a1
	beq	.usp
	BAD	t_usp
.usp	cmp.l	#$f0000001,4.w
	bne	.mem
	cmp.l	#$fffffffe,$1000.w
	bne	.mem
	cmp.l	#$cccccccc,$2000.w
	bne	.mem
	move.l	(expmem,pc),a0
	cmp.l	#$dddddddd,(EXPMEM-4,a0)
	beq	.memok
.mem	BAD	t_mem
.memok
; --- resload_Control
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_EXPMEMSIZE_GET
	clr.l	-(a7)
	pea	WHDLTAG_KEYTRANS_GET
	clr.l	-(a7)
	pea	WHDLTAG_TIME_GET
	clr.l	-(a7)
	pea	WHDLTAG_BUTTONWAIT_GET
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM2_GET
	clr.l	-(a7)
	pea	WHDLTAG_VERSION_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	tst.l	d0
	beq	.ctlbad
	cmp.l	#20,(4,a7)		; version
	bne	.ctlbad
	cmp.l	#77,(12,a7)		; Custom2
	bne	.ctlbad
	tst.l	(20,a7)			; ButtonWait not given
	bne	.ctlbad
	move.l	(28,a7),a0		; whdload_time
	move.b	(13,a0),d0		; month
	beq	.ctlbad
	cmp.b	#12,d0
	bhi	.ctlbad
	move.l	(36,a7),a0		; keymap
	cmp.b	#"q",($10,a0)
	bne	.ctlbad
	cmp.b	#"Q",($90,a0)
	bne	.ctlbad
	cmp.l	#EXPMEM,(44,a7)
	beq	.ctlok
.ctlbad	BAD	t_control
.ctlok	lea	(52,a7),a7		; 13 longwords: 6 tags, their data, TAG_DONE
; --- resload_CRC16: CRC-16/ARC of "123456789" is $BB3D
	lea	(digits,pc),a0
	moveq	#9,d0
	jsr	(resload_CRC16,a5)
	cmp.w	#$bb3d,d0
	beq	.crc
	BAD	t_crc
.crc
; --- resload_VSNPrintF
	move.w	#"Z",-(a7)
	pea	(s_xy,pc)
	move.w	#42,-(a7)
	move.l	#$beef,-(a7)
	move.l	#-5,-(a7)
	pea	(s_abc,pc)
	move.l	a7,a2
	lea	(fmt,pc),a1
	lea	$2000.w,a0
	moveq	#80,d0
	jsr	(resload_VSNPrintF,a5)
	lea	(20,a7),a7
	moveq	#want_end-want-1,d1
	cmp.l	d1,d0
	bne	.vsnbad
	lea	$2000.w,a1
	add.l	d1,a1
	cmp.l	a1,a0			; A0 = the final 0
	bne	.vsnbad
	lea	$2000.w,a0
	lea	(want,pc),a1
.vsncmp	move.b	(a0)+,d1
	cmp.b	(a1)+,d1
	bne	.vsnbad
	tst.b	d1
	bne	.vsncmp
	bra	.vsnok
.vsnbad	BAD	t_vsn
.vsnok
; --- resload_SaveFile, GetFileSize (any case), LoadFile
	moveq	#want_end-want-1,d0
	lea	(n_new,pc),a0
	lea	$2000.w,a1
	jsr	(resload_SaveFile,a5)
	lea	(n_newuc,pc),a0
	jsr	(resload_GetFileSize,a5)
	cmp.l	#want_end-want-1,d0
	beq	.size
	BAD	t_size
.size	lea	(n_new,pc),a0
	lea	$3000.w,a1
	jsr	(resload_LoadFile,a5)
	cmp.l	#want_end-want-1,d0
	bne	.loadbad
	lea	$3000.w,a0
	lea	(want,pc),a1
	moveq	#want_end-want-2,d1
.ldcmp	cmpm.b	(a0)+,(a1)+
	dbne	d1,.ldcmp
	beq	.loadok
.loadbad
	BAD	t_load
.loadok
; --- resload_SaveFileOffset past the end: the gap is $DD
	moveq	#3,d0
	moveq	#40,d1
	lea	(n_new,pc),a0
	lea	(digits,pc),a1
	jsr	(resload_SaveFileOffset,a5)
	lea	(n_new,pc),a0
	jsr	(resload_GetFileSize,a5)
	cmp.l	#43,d0
	bne	.sfobad
	moveq	#2,d0
	moveq	#39,d1
	lea	(n_new,pc),a0
	lea	$3000.w,a1
	jsr	(resload_LoadFileOffset,a5)
	cmp.w	#$dd31,$3000.w		; $DD, then "1"
	beq	.sfook
.sfobad	BAD	t_sfo
.sfook
; --- resload_ListFiles: only the files, in the buffer
	move.l	#$100,d0
	lea	(n_sub,pc),a0
	lea	$4000.w,a1
	jsr	(resload_ListFiles,a5)
	cmp.l	#2,d0
	bne	.lfbad
	tst.l	d1
	bne	.lfbad
	cmp.b	#"a",$4000.w
	bne	.lfbad
	cmp.b	#"B",$4006.w
	beq	.lfok
.lfbad	BAD	t_list
.lfok
; --- resload_Examine and ExNext: a directory with 3 entries, a file of 5 bytes
	lea	(n_sub,pc),a0
	lea	$5000.w,a1
	jsr	(resload_Examine,a5)
	tst.l	d0
	beq	.exbad
	tst.l	$5004.w			; fib_DirEntryType > 0: a directory
	ble	.exbad
	moveq	#0,d7
.next	lea	$5000.w,a0
	jsr	(resload_ExNext,a5)
	tst.l	d0
	beq	.end
	addq.l	#1,d7
	bra	.next
.end	cmp.l	#232,d1			; ERROR_NO_MORE_ENTRIES
	bne	.exbad
	cmp.l	#3,d7
	bne	.exbad
	move.l	#$CAFEBABE,$5000+228.w	; fib_Reserved: WHDLoad leaves it alone (kickemu's
	move.l	#$12345678,$5000+256.w	; kickfs.s keeps its lock's fields there)
	lea	(n_subfile,pc),a0
	lea	$5000.w,a1
	jsr	(resload_Examine,a5)
	tst.l	d0
	beq	.exbad
	cmp.l	#5,$5000+124.w		; fib_Size
	bne	.exbad
	cmp.l	#$CAFEBABE,$5000+228.w
	bne	.exbad
	cmp.l	#$12345678,$5000+256.w
	bne	.exbad
	cmp.b	#"a",$5000+8.w		; fib_FileName
	beq	.exok
.exbad	BAD	t_examine
.exok
; --- resload_DeleteFile, then GetFileSize: 0 and IoErr 205
	lea	(n_new,pc),a0
	jsr	(resload_DeleteFile,a5)
	lea	(n_new,pc),a0
	jsr	(resload_GetFileSize,a5)
	tst.l	d0
	bne	.delbad
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_IOERR_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d0
	lea	(12,a7),a7
	cmp.l	#205,d0
	beq	.delok
.delbad	BAD	t_delete
.delok
; --- resload_DiskLoad: bytes 512-515 of disk.1
	move.l	#512,d0
	moveq	#4,d1
	moveq	#1,d2
	lea	$6000.w,a0
	jsr	(resload_DiskLoad,a5)
	cmp.l	#$00010203,$6000.w
	beq	.diskok
	BAD	t_disk
.diskok
; --- packed files: bad.rnc with Custom3=1 (never comes back)
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM3_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d0
	lea	(12,a7),a7
	tst.l	d0
	beq	.nobadrnc
	lea	(n_badrnc,pc),a0
	lea	$6100.w,a1
	jsr	(resload_LoadFileDecrunch,a5)
	BAD	t_badrnc
.nobadrnc
; --- pack.tpwm: GetFileSizeDec, LoadFileDecrunch, Decrunch in place
	lea	(n_pack,pc),a0
	jsr	(resload_GetFileSizeDec,a5)
	cmp.l	#280,d0
	bne	.packbad
	lea	(n_pack,pc),a0
	lea	$6100.w,a1
	jsr	(resload_LoadFileDecrunch,a5)
	cmp.l	#280,d0
	bne	.packbad
	cmp.l	#"Amig",$6100.w
	bne	.packbad
	cmp.l	#"ga! ",$6100+276.w
	bne	.packbad
	lea	(n_pack,pc),a0
	lea	$6400.w,a1
	jsr	(resload_LoadFile,a5)
	lea	$6400.w,a0
	move.l	a0,a1
	jsr	(resload_Decrunch,a5)
	cmp.l	#280,d0
	bne	.packbad
	cmp.l	#"ga! ",$6400+276.w
	bne	.packbad
	lea	(digits,pc),a0		; not packed: 0
	lea	$6800.w,a1
	jsr	(resload_Decrunch,a5)
	tst.l	d0
	beq	.packok
.packbad BAD	t_pack
.packok
; --- resload_Relocate with WHDLTAG_LOADSEG into ExpMem, run it, PatchSeg it
	move.l	(expmem,pc),a3
	add.w	#$100,a3		; A3 = the executable
	lea	(exe,pc),a0
	move.l	a3,a1
	moveq	#(exe_end-exe)/4-1,d0
.cp	move.l	(a0)+,(a1)+
	dbf	d0,.cp
	clr.l	-(a7)
	pea	-1
	pea	WHDLTAG_LOADSEG
	pea	8
	pea	WHDLTAG_ALIGN
	move.l	a3,a0
	move.l	a7,a1
	jsr	(resload_Relocate,a5)
	lea	(20,a7),a7
	cmp.l	#32,d0			; 2 hunks of 8 bytes, each with its 8-byte header
	bne	.relbad
	jsr	(8,a3)			; move.l data,d0 / rts
	cmp.l	#$12345678,d0
	bne	.relbad
	lea	(pl,pc),a0
	move.l	a3,d0
	addq.l	#4,d0
	lsr.l	#2,d0
	move.l	d0,a1			; the segment list (BPTR)
	jsr	(resload_PatchSeg,a5)
	jsr	(8,a3)
	cmp.l	#$cafebabe,d0
	beq	.relok
.relbad	BAD	t_reloc
.relok
; --- resload_Log (option FileLog: into .whdl_log)
	pea	7
	pea	(s_ok,pc)
	lea	(logfmt,pc),a0
	jsr	(resload_Log,a5)
	addq.l	#8,a7
; --- done
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

fail	move.l	a0,-(a7)
	pea	TDREASON_FAILMSG
	jmp	(resload_Abort,a5)

; patch list for PatchSeg: PL_L 8,$CAFEBABE (the data hunk), PL_END
pl	dc.w	$8000|8,8
	dc.l	$cafebabe
	dc.w	0

	cnop	0,4
; an AmigaDOS executable: a code hunk "move.l data,d0 / rts", a data hunk
exe	dc.l	$3f3,0,2,0,1,2,1
	dc.l	$3e9,2
	dc.w	$2039
	dc.l	0
	dc.w	$4e75
	dc.l	$3ec,1,1,2,0
	dc.l	$3f2
	dc.l	$3ea,1,$12345678
	dc.l	$3f2
exe_end

digits	dc.b	"123456789",0
s_abc	dc.b	"abc",0
s_xy	dc.b	"xy",0
s_ok	dc.b	"ok",0
fmt	dc.b	"%s=%ld $%lx [%04d] [%-4s] %c%%",0
want	dc.b	"abc=-5 $beef [0042] [xy  ] Z%",0
want_end
logfmt	dc.b	"Log %s %ld",0
n_new	dc.b	"neu.bin",0
n_newuc	dc.b	"NEU.BIN",0
n_sub	dc.b	"sub",0
n_subfile dc.b	"sub/A.TXT",0
t_sr	dc.b	"SR is not $2000",0
t_ssp	dc.b	"SSP is not BaseMem",0
t_usp	dc.b	"USP is not BaseMem-$400",0
t_mem	dc.b	"BaseMem or ExpMem not filled as WHDLoad fills them",0
t_control dc.b	"resload_Control",0
t_crc	dc.b	"resload_CRC16",0
t_vsn	dc.b	"resload_VSNPrintF",0
t_size	dc.b	"resload_GetFileSize",0
t_load	dc.b	"resload_LoadFile",0
t_sfo	dc.b	"resload_SaveFileOffset",0
t_list	dc.b	"resload_ListFiles",0
t_examine dc.b	"resload_Examine/ExNext",0
t_delete dc.b	"resload_DeleteFile",0
t_disk	dc.b	"resload_DiskLoad",0
t_reloc	dc.b	"resload_Relocate/PatchSeg",0
t_pack	dc.b	"resload_Decrunch/LoadFileDecrunch/GetFileSizeDec",0
t_badrnc dc.b	"bad.rnc unpacked without complaint",0
n_pack	dc.b	"pack.tpwm",0
n_badrnc dc.b	"bad.rnc",0
	even
