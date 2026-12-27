        include "src/pfplayer.asm"
        xdef _test_setup,_test_interrupt
; Simulate the OS installer's internal channel setup without claiming CIA.
_test_setup:
        movem.l d2-d7/a2-a6,-(sp)
        lea _mt_Enable(pc),a4
        st 180(a4)
        st 196(a4)
        bsr pf+$3a2e
        movem.l (sp)+,d2-d7/a2-a6
        rts
_test_interrupt:
        movem.l d2-d7/a2-a6,-(sp)
        ; Resolve the very same PC-relative Timer A vector used by install.
        lea pf+$3bda(pc),a0
        adda.w (a0),a0
        jsr (a0)
        bsr pf+$42
        bsr pf+$42
        movem.l (sp)+,d2-d7/a2-a6
        rts
