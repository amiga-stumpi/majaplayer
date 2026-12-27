        SECTION CODE,CODE

        xdef    _maja_pt_install
        xdef    _maja_pt_start
        xdef    _maja_pt_stop

_maja_pt_install:
        movem.l d2-d7/a2-a6,-(sp)
        lea     $dff000,a6
        jsr     _mt_install_sys_cia
        movem.l (sp)+,d2-d7/a2-a6
        rts

_maja_pt_start:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  48(sp),a0
        move.l  52(sp),a1
        moveq   #0,d0
        lea     $dff000,a6
        jsr     _mt_init
        clr.b   mt_dmaon+1
        clr.w   _vu_written
        st      _mt_Enable
        movem.l (sp)+,d2-d7/a2-a6
        rts

_maja_pt_stop:
        movem.l d2-d7/a2-a6,-(sp)
        lea     $dff000,a6
        jsr     _mt_end
        jsr     _mt_remove_sys_cia
        movem.l (sp)+,d2-d7/a2-a6
        rts

; deck helpers
        xdef _maja_volume,_maja_order
_maja_volume:
        movem.l d2-d7/a2-a6,-(sp)
        move.l 48(sp),d0
        lea $dff000,a6
        jsr _mt_mastervol
        movem.l (sp)+,d2-d7/a2-a6
        rts
_maja_order:
        moveq #0,d0
        lea mt_data(pc),a0
        move.b mt_SongPos(a0),d0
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

; One producer, one reader. See src/vu.h for the 68-byte tick layout.
MAJA_VU         EQU     1
        xref    _vu_written,_vu_ticks
vu_latch: dc.w  0
vu_capture:
        moveq   #63,d0
        and.w   _vu_written,d0
        mulu    #68,d0
        lea     _vu_ticks,a0
        adda.w  d0,a0
        move.w  vu_latch(pc),(a0)+
        move.w  mt_dmaon(pc),(a0)+
        lea     mt_chan1(a4),a1
        moveq   #3,d0
.next:  move.l  n_start(a1),(a0)+
        move.l  n_loopstart(a1),(a0)+
        move.l  n_length(a1),(a0)+    ; length and repeat length
        move.l  n_vuper(a1),(a0)+     ; period and gain written to Paula
        lea     n_sizeof(a1),a1
        dbf     d0,.next
        addq.w  #1,_vu_written         ; publish only after the last write
        rts

MINIMAL         EQU     0
OSCOMPAT        EQU     1
        include "../thirdparty/minimod/ptplayer.asm"
