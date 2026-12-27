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
        xdef _maja_volume,_maja_levels,_maja_order
_maja_volume:
        movem.l d2-d7/a2-a6,-(sp)
        move.l 48(sp),d0
        lea $dff000,a6
        jsr _mt_mastervol
        movem.l (sp)+,d2-d7/a2-a6
        rts
_maja_levels:
        lea mt_data(pc),a0
        move.w mt_chan1+n_volume(a0),d0
        add.w mt_chan4+n_volume(a0),d0
        swap d0
        move.w mt_chan2+n_volume(a0),d0
        add.w mt_chan3+n_volume(a0),d0
        rts
_maja_order:
        moveq #0,d0
        lea mt_data(pc),a0
        move.b mt_SongPos(a0),d0
        rts

        section .datachip,data_c
        xdef _panel,_reels
_panel: incbin "src/panel.raw"
_reels: incbin "src/reels.raw"
        xdef _details
_details: incbin "src/detail.raw"
        xdef _tape_masks,_composite
_tape_masks: ds.b 6272
_composite: ds.b 6272
        SECTION CODE,CODE

MINIMAL         EQU     0
OSCOMPAT        EQU     1
        include "../thirdparty/minimod/ptplayer.asm"
