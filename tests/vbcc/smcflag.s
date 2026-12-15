; Self-modifying code vs the JIT's cross-block flag analysis.
; Block A (tst + bra) jumps to B. While B starts with MOVEQ, which rewrites
; the flags, the JIT may drop A's flag stores. Then B is patched into SEQ,
; which reads Z: A must be retranslated, or SEQ sees a stale Z.
; Exit code 0 = correct, 255 = stale flags.
        section code,code
start:  moveq   #1,d0
        bsr.s   blocca          ; first run: B = moveq
        move.w  #$57C1,patch    ; B := seq d1
        move.w  #4,ccr          ; Z = 1 in memory: the stale value
        moveq   #1,d0
        bsr.s   blocca          ; second run: tst.l d0 gives Z = 0, so seq d1 -> 0
        moveq   #0,d0
        move.b  d1,d0
        rts
blocca: tst.l   d0              ; block A
        bra.w   patch           ; a real branch: the block ends here
patch:  moveq   #5,d1           ; block B
        rts
