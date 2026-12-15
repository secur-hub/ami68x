; startup minimale: salva i registri, prende SysBase, chiama main
	section	code,code
	xref	_main
	xdef	_SysBase
start:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	4.w,a6
	move.l	a6,_SysBase
	jsr	_main
	movem.l	(sp)+,d2-d7/a2-a6
	rts

	section	bss,bss
_SysBase:
	ds.l	1
