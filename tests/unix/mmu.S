| The Unix mode's 68030 (src/unix_cpu.c): a small kernel of ours, started by
| ami68x --netbsd as NetBSD's is. It turns the MMU on and checks the bus
| errors and the instructions that start again after them, the U and M bits,
| PTEST, user mode, MOVES, the timer's interrupt and STOP, the 68882's
| state frames and code that is written again. "ok" or "FAIL" for each.
| It is linked at 0 and runs at the start of the fast RAM: PC-relative.

	.equ	BASE, 0x08000000
	.equ	TA,   BASE+0x100000	| first level: 256 entries of 16 MB
	.equ	TB,   BASE+0x102000	| second level for $08xxxxxx: 2048 pages of 8 KB
	.equ	VEC,  BASE+0x104000
	.equ	VARS, BASE+0x106000
	.equ	KSP,  BASE+0x180000
	.equ	USP,  BASE+0x190000
	.equ	nflt, 0			| VARS: how many bus errors,
	.equ	ssw,  4			| the last one's status word,
	.equ	ffmt, 6			| frame format
	.equ	fva,  8			| and address
	.equ	npriv,12
	.equ	nint, 16
	.equ	cont, 20

	.macro	CK txt			| Z set: ok
	jne	91f
	lea	%pc@(sok),%a0
	jra	92f
91:	lea	%pc@(sbad),%a0
92:	bsr	puts
	lea	%pc@(93f),%a0
	bsr	puts
	jra	94f
93:	.asciz	"\txt\n"
	.even
94:
	.endm
	.macro	PFLUSHA
	.word	0xF000,0x2400
	.endm

	.text
	.word	0
	.word	3
	.globl	_start
_start:
	movew	#0x2700,%sr
	movel	#KSP,%sp
	movel	#VARS,%a6
	| the tables: 4 MB of the fast RAM as they are, and the first 16 MB
	| (chip RAM and registers) with a page descriptor in the first level
	movel	#TA,%a0
	movew	#255,%d0
1:	clrl	%a0@+
	dbra	%d0,1b
	movel	#TB,%a0
	movel	#BASE+1,%d1
	movew	#511,%d0
2:	movel	%d1,%a0@+
	addl	#0x2000,%d1
	dbra	%d0,2b
	movew	#1535,%d0
3:	clrl	%a0@+
	dbra	%d0,3b
	movel	#TA,%a0
	movel	#1,%a0@
	movel	#TB+2,%a0@(8*4)
	| the vectors
	movel	#VEC,%a0
	movec	%a0,%vbr
	lea	%pc@(other),%a1
	movew	#255,%d0
4:	movel	%a1,%a0@+
	dbra	%d0,4b
	movel	#VEC,%a0
	lea	%pc@(berr),%a1
	movel	%a1,%a0@(2*4)
	lea	%pc@(privil),%a1
	movel	%a1,%a0@(8*4)
	lea	%pc@(level6),%a1
	movel	%a1,%a0@(30*4)
	lea	%pc@(trap0),%a1
	movel	%a1,%a0@(32*4)
	| the MMU on: SRP, CRP, TC
	lea	%pc@(root),%a0
	.word	0xF010,0x4800
	.word	0xF010,0x4C00
	lea	%pc@(tc),%a0
	.word	0xF010,0x4000
	cmpb	%d0,%d0
	CK	"MMU on"

	| a read of a page that is not there: the handler puts it in the table
	movel	#0x08800010,%a0
	movel	%a0@+,%d0
	cmpl	#0x08800014,%a0
	CK	"read again, (An)+ counted once"
	cmpl	#1,%a6@(nflt)
	CK	"one bus error"
	cmpl	#0x08800010,%a6@(fva)
	CK	"its address"
	cmpw	#0x0145,%a6@(ssw)
	CK	"its status word (data, read, long, supervisor)"
	cmpw	#0xA008,%a6@(ffmt)
	CK	"its frame ($A)"
	movel	#TB+0x400*4,%a0
	movel	%a0@,%d0
	andl	#0x18,%d0
	cmpl	#8,%d0
	CK	"U set by a read, M not"
	movel	#0x12345678,0x08800010
	movel	TB+0x400*4,%d0
	andl	#0x18,%d0
	cmpl	#0x18,%d0
	CK	"M set by a write"

	| MOVEM across two pages, neither there
	clrl	%a6@(nflt)
	moveq	#1,%d1
	moveq	#2,%d2
	moveq	#3,%d3
	moveq	#4,%d4
	movel	#0x08C02008,%a1
	moveml	%d1-%d4,%a1@-
	cmpl	#0x08C01FF8,%a1
	CK	"MOVEM -(An) across two pages"
	cmpl	#2,%a6@(nflt)
	CK	"two bus errors"
	movel	0x08C01FF8,%d0
	lsll	#8,%d0
	addl	0x08C01FFC,%d0
	lsll	#8,%d0
	addl	0x08C02000,%d0
	lsll	#8,%d0
	addl	0x08C02004,%d0
	cmpl	#0x01020304,%d0
	CK	"what it wrote"
	| a long word across two pages, at an odd address
	movel	#0xA1B2C3D4,0x08C01FFD
	movel	0x08C01FFD,%d0
	cmpl	#0xA1B2C3D4,%d0
	CK	"a long word across two pages"

	| a write to a write protected page
	movel	#0x08802000+5,TB+0x401*4
	PFLUSHA
	clrl	%a6@(nflt)
	movel	0x08802000,%d0
	tstl	%a6@(nflt)
	CK	"a protected page can be read"
	addqw	#7,0x08802006
	cmpw	#7,0x08802006
	CK	"written once the handler allows it"
	cmpl	#1,%a6@(nflt)
	CK	"one bus error for it"
	cmpw	#0x0125,%a6@(ssw)
	CK	"its status word (data, write, word)"

	| PTEST: a page that is there, one that is not
	movel	#0x08800000,%a0
	bsr	ptest
	andw	#0x8C00,%d0
	CK	"PTEST, valid page"
	movel	#0x08F00000,%a0
	bsr	ptest
	andw	#0x8C00,%d0
	cmpw	#0x0400,%d0
	CK	"PTEST, invalid page"

	| code in a page that is not there, then written again
	movel	#0x702A4E75,0x08900000	| moveq #42,d0; rts
	clrl	TB+0x480*4
	PFLUSHA
	clrl	%a6@(nflt)
	jsr	0x08900000
	cmpl	#42,%d0
	CK	"code in a page that was not there"
	cmpw	#0xB008,%a6@(ffmt)
	CK	"its frame ($B)"
	cmpl	#0x08900000,%a6@(fva)
	CK	"its stage B address"
	moveb	#43,0x08900001
	jsr	0x08900000
	cmpl	#43,%d0
	CK	"code written again"
	movel	#0x70074E75,0x08901FFE	| across two pages, the second not there
	jsr	0x08901FFE
	cmpl	#7,%d0
	CK	"code that ends in the next page"
	movel	#TB+0x481*4,%a0
	clrl	%a0@
	PFLUSHA
	clrl	%a6@(nflt)
	movew	#0x4EF9,0x08901FFE	| jmp back, its address in the page that is not there
	lea	%pc@(back),%a1
	movel	%a1,0x08902000
	clrl	%a0@
	PFLUSHA
	clrl	%a6@(nflt)
	jmp	0x08901FFE
back:	cmpl	#0x08902000,%a6@(fva)
	CK	"an instruction split between two pages"

	| MOVES with the user's function code
	moveq	#1,%d0
	movec	%d0,%dfc
	movec	%d0,%sfc
	movel	#0x08800020,%a0
	movel	#0xCAFE0123,%d1
	movesl	%d1,%a0@
	movesw	%a0@,%d2
	cmpw	#0xCAFE,%d2
	CK	"MOVES"
	movel	#0x08A00000,%a0
	movesl	%d1,%a0@
	cmpw	#0x0101,%a6@(ssw)
	CK	"MOVES: the bus error has the user's function code"

	| user mode
	movel	#USP,%a0
	movel	%a0,%usp
	lea	%pc@(home),%a0
	movel	%a0,%a6@(cont)
	clrl	%a6@(npriv)
	clrw	%sp@-
	pea	%pc@(user)
	clrw	%sp@-
	rte
user:	movew	%sr,%d5			| not allowed there: the handler goes past it
	movel	#0x55AA,%sp@-
	movel	0x08B00000,%d6
	trap	#0
home:	cmpl	#1,%a6@(npriv)
	CK	"user mode: MOVE SR is privileged"
	cmpw	#0x0141,%a6@(ssw)
	CK	"user mode: its bus error's status word"
	movel	%usp,%a0
	cmpl	#USP-4,%a0
	CK	"user mode: its own stack"
	cmpl	#KSP,%sp
	CK	"the supervisor's stack as it was"

	| the 68882's state frames
	fsave	%sp@-
	tstb	%sp@
	CK	"FSAVE before the FPU is used: null frame"
	frestore %sp@+
	fnop
	fsave	%sp@-
	cmpw	#0x1F38,%sp@
	CK	"FSAVE after FNOP: idle frame"
	lea	%sp@(60),%sp
	fmovel	#9,%fp0
	fsqrtx	%fp0
	fmovel	%fp0,%d0
	cmpl	#3,%d0
	CK	"FSQRT"
	fsave	%sp@-
	cmpw	#0x1F38,%sp@
	CK	"FSAVE after: idle frame of a 68882"
	frestore %sp@+
	cmpl	#KSP,%sp
	CK	"FRESTORE takes it all"

	| FMOVEM: the list is the other way round with -(An)
	fmovel	#2,%fp2
	fmovel	#5,%fp5
	.word	0xF227,0xE004		| fmovemx fp2,-(sp)
	fmovel	#9,%fp2
	.word	0xF21F,0xD020		| fmovemx (sp)+,fp2
	fmovel	%fp2,%d0
	cmpl	#2,%d0
	CK	"FMOVEM FP2 to the stack and back"

	| CIA-B's timer A, 100 times a second, and STOP
	moveb	#0x7F,0xBFDD00
	tstb	0xBFDD00
	moveb	#0xB4,0xBFD400
	moveb	#0x1B,0xBFD500
	moveb	#0x81,0xBFDD00
	moveb	#1,0xBFDE00
	movew	#0xE000,0xDFF09A
	moveq	#5,%d3
5:	stop	#0x2000
	subql	#1,%d3
	jne	5b
	movew	#0x2700,%sr
	cmpl	#5,%a6@(nint)
	CK	"STOP and the timer's interrupt"

	lea	%pc@(send),%a0
	bsr	puts
	reset				| AMI68X_UNIXONCE: the end
6:	jra	6b

ptest:	.word	0xF010,0x9E15		| ptestr #5,(a0),#7
	subql	#2,%sp
	.word	0xF017,0x6200		| pmove psr,(sp)
	movew	%sp@+,%d0
	rts

| the bus error: noted, and the page put in the table, or made writable
berr:	moveml	%d0-%d1/%a0,%sp@-
	addql	#1,%a6@(nflt)
	movew	%sp@(12+10),%a6@(ssw)
	movew	%sp@(12+6),%a6@(ffmt)
	movel	%sp@(12+16),%d0
	btst	#4,%sp@(12+6)
	jeq	1f
	movel	%sp@(12+36),%d0
1:	movel	%d0,%a6@(fva)
	movel	%d0,%d1
	andl	#0xFFFFE000,%d1
	addql	#1,%d1
	bfextu	%d0{#8:#11},%d0
	movel	#TB,%a0
	movel	%d1,%a0@(0,%d0:l:4)
	PFLUSHA
	moveml	%sp@+,%d0-%d1/%a0
	rte

privil:	addql	#1,%a6@(npriv)
	addql	#2,%sp@(2)
	rte

trap0:	addql	#8,%sp
	movel	%a6@(cont),%sp@-
	rts

level6:	tstb	0xBFDD00
	movew	#0x2000,0xDFF09C
	addql	#1,%a6@(nint)
	rte

other:	lea	%pc@(sother),%a0
	bsr	puts
	reset
7:	jra	7b

puts:	moveq	#0,%d0
	moveb	%a0@+,%d0
	jeq	8f
	orw	#0x100,%d0
	movew	%d0,0xDFF030
	jra	puts
8:	rts

	.balign	8
root:	.long	0x80000002, TA
tc:	.long	0x82D08B00
sok:	.asciz	"ok   "
sbad:	.asciz	"FAIL "
sother:	.asciz	"FAIL an exception that was not expected\n"
send:	.asciz	"end\n"
	.balign	4
