        SECTION CODE,CODE

        xdef    _maja_pf_install
        xdef    _maja_pf_start
        xdef    _maja_pf_stop

_maja_pf_install:
        movem.l d2-d7/a2-a6,-(sp)
        lea     $dff000,a6
        jsr     pf_install
        movem.l (sp)+,d2-d7/a2-a6
        rts

_maja_pf_start:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  48(sp),a0
        move.l  52(sp),a1
        moveq   #0,d0
        lea     $dff000,a6
        jsr     pf_init
        clr.w   _vu_written
        st      _mt_Enable
        movem.l (sp)+,d2-d7/a2-a6
        rts

_maja_pf_stop:
        movem.l d2-d7/a2-a6,-(sp)
        lea     $dff000,a6
        jsr     pf_end
        jsr     pf_remove
        movem.l (sp)+,d2-d7/a2-a6
        rts

; deck helpers
        xdef _maja_volume,_maja_order
_maja_volume:
        movem.l d2-d7/a2-a6,-(sp)
        move.l 48(sp),d0
        lea $dff000,a6
        jsr pf_volume
        movem.l (sp)+,d2-d7/a2-a6
        rts
_maja_order:
        bsr     _maja_position
        lsr.w   #8,d0
        and.l   #255,d0
        rts
        xdef    _maja_position
_maja_position:
        move.l  a6,-(sp)
        lea     $dff000,a6
        bsr     pf_position
        move.l  (sp)+,a6
        rts

        section .reeldata,data
_reels: incbin "src/reels.raw"
        section .datachip,data_c
        xdef _panel,_reels
_panel: incbin "src/panel.raw"
        xdef _details
_details: incbin "src/detail.raw"
        xdef _tape_masks,_composite
_tape_masks: ds.b 6272
_composite: ds.b 6272
        SECTION CODE,CODE

; PaulaFrame 0.3.0 OS, pinned by tools/pf.py. All internal code is PC
; relative. Redirect only the Timer A server address during assembly.
; Leave Timer B (DMA) and the original tick handler intact.
pf:
        incbin "build/pf.bin",0,$3bd8
        lea     pf_tick(pc),a0
        incbin "build/pf.bin",$3bdc
pf_install      equ pf+$3b0c
pf_remove       equ pf+$3d10
pf_init         equ pf+$3de8
pf_end          equ pf+$3dbe
pf_volume       equ pf+$3816
pf_position     equ pf+$394e
        xdef _mt_Enable
_mt_Enable      equ pf+$408c

; The VU ring contains metadata only. Never read sample memory in the IRQ.
; State offsets are private to the checked OS object, relative to mt_Enable.
        xref _vu_written,_vu_ticks
pf_tick:
        bsr     pf
        tst.b   _mt_Enable
        beq.s   .done
        movem.l d1-d2/a0-a3,-(sp)
        lea     _mt_Enable(pc),a3
        moveq   #63,d0
        and.w   _vu_written,d0
        mulu    #68,d0
        lea     _vu_ticks,a0
        adda.w  d0,a0
        move.w  172(a3),(a0)+       ; CIA latch
        moveq   #0,d0
        move.b  116(a3),d0          ; new DMA requests
        move.w  d0,(a0)+
        lea     374(a3),a1
        moveq   #3,d2
.voice:
        move.l  60(a1),(a0)+        ; sample after offset
        move.l  84(a1),d0           ; active sample descriptor
        beq.s   .empty
        move.l  d0,a2
        move.l  6(a2),(a0)+
        move.w  78(a1),(a0)+
        move.w  10(a2),(a0)+
        bra.s   .level
.empty:
        clr.l   (a0)+
        clr.l   (a0)+
.level:
        move.w  38(a1),(a0)+        ; base period
        moveq   #0,d1
        move.b  37(a1),d1           ; last voice gain before master
        cmp.w   #64,d1
        bls.s   .scale
        moveq   #0,d1
.scale:
        mulu    18(a3),d1
        lsr.w   #6,d1
        move.w  d1,(a0)+
        lea     128(a1),a1
        dbf     d2,.voice
        addq.w  #1,_vu_written
        movem.l (sp)+,d1-d2/a0-a3
.done:
        moveq   #0,d0
        rts
