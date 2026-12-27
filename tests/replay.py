"""Generate a test-only wrapper that redirects hardware writes into RAM."""
from pathlib import Path
src = Path('thirdparty/minimod/ptplayer.asm').read_text()
for old, new in [('$dff000','test_custom'),('$bfe001','test_a'),('$bfd000','test_b')]:
    src=src.replace(old,new)
Path('build/test_pt.asm').write_text(src)
wrapper = Path('src/ptplayer_wrapper.asm').read_text().replace('$dff000','test_custom')
wrapper=wrapper.split('        include "../thirdparty')[0]+'''
        xdef _test_interrupt
_test_interrupt:
        bra mt_cia_timer_a_code
test_custom: ds.b 512
test_a: ds.b 4096
test_b: ds.b 4096
        include "build/test_pt.asm"
'''
wrapper=wrapper.replace('        jsr     _mt_init','        move.l #1773447,mt_data+mt_timerval\n        jsr     _mt_init')
Path('build/test_wrapper.asm').write_text(wrapper)
