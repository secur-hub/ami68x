; ami68x's tests/run_whd.sh: runs its arguments as Shell command lines with
; SystemTagList, as the Shell would ("shellcmd WHDLoad Slave=x.slave"); a
; "+" between words separates two commands ("shellcmd CD DH0:Game + WHDLoad
; Slave=x.slave"). Returns the last command's return code.
; Built with vasm (vasmm68k_mot -Fhunkexe).

	section	code,code

start	move.l	a0,a2
	clr.b	-1(a0,d0.l)		; the line's newline: its end
	move.l	4.w,a6
	lea	(dosname,pc),a1
	moveq	#36,d0
	jsr	-552(a6)		; OpenLibrary
	moveq	#20,d7
	tst.l	d0
	beq.s	.x
	move.l	d0,a6
.next	move.l	a2,a3			; one command: up to "+" or the end
.find	move.b	(a3)+,d0
	beq.s	.last
	cmp.b	#"+",d0
	bne.s	.find
	clr.b	-1(a3)
	bsr.s	.run
	move.l	a3,a2
	bra.s	.next
.last	bsr.s	.run
.x	move.l	d7,d0
	rts
.run	move.l	a2,d1
	moveq	#0,d2
	jsr	-606(a6)		; SystemTagList(line, NULL)
	move.l	d0,d7
	rts

dosname	dc.b	"dos.library",0
