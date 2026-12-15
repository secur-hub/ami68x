| Minimal AmigaOS startup for the test programs (no C library).
| Entry: a0 = argument string, d0 = its length (as AmigaDOS provides).
        .section .text.startup
        .globl  _start
_start:
        movem.l %d2-%d7/%a2-%a6, -(%sp)
        move.l  %a0, __argstr
        move.l  %d0, __arglen
        move.l  4.w, %a6
        move.l  %a6, SysBase
        jsr     __main
        movem.l (%sp)+, %d2-%d7/%a2-%a6
        rts

        .bss
        .globl  SysBase, __argstr, __arglen
        .align  4
SysBase:    .long 0
__argstr:   .long 0
__arglen:   .long 0
