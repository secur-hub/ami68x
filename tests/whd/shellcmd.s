; ami68x's tests/run_whd.sh: runs its arguments as a Shell command line with
; SystemTagList, as the Shell would ("shellcmd WHDLoad Slave=x.slave"), and
; returns the command's return code. Built with vasm (vasmm68k_mot -Fhunkexe).

	section	code,code

start	move.l	a0,a2
	clr.b	-1(a0,d0.l)		; the line's newline: its end
	move.l	4.w,a6
	lea	(dosname,pc),a1
	moveq	#36,d0
	jsr	-552(a6)		; OpenLibrary
	tst.l	d0
	beq.s	.x
	move.l	d0,a6
	move.l	a2,d1
	moveq	#0,d2
	jsr	-606(a6)		; SystemTagList(line, NULL)
	rts
.x	moveq	#20,d0
	rts

dosname	dc.b	"dos.library",0
