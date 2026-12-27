/* Run the real 68000 PFPlayer tick and snapshot path under vamos.
 * Hardware writes are ignored. One impulse with a decaying envelope on channel 0. */
#include "../src/vu.h"
#include <assert.h>
#include <stdio.h>
extern void maja_pf_start(void *, void *);
extern void test_setup(void);
extern void test_interrupt(void);
extern void maja_volume(int);
extern uint32_t maja_position(void);
extern uint32_t maja_order(void);
extern volatile uint8_t mt_Enable;
static uint16_t mod_words[1054], data_words[512];
int main(void) {
    unsigned char *m = (unsigned char *)mod_words;
    signed char *s = (signed char *)data_words;
    m[950] = 1;
    memcpy(m + 1080, "M.K.", 4);
    m[42] = 2;
    m[45] = 48;
    m[49] = 1;
    m[1084] = 1;
    m[1085] = 172;
    m[1086] = 16;
    for (int i = 0; i < 1024; i++)
        s[i] = (i & 1 ? 1 : -1) * (110 - i / 10);
    vu_reset(s, 1024);
    test_setup();
    maja_pf_start(m, s);
    unsigned peak = 0, last = 0;
    for (int i = 0; i < 16; i++) {
        test_interrupt();
        unsigned level = maja_levels();
        assert(!(level & 65535));
        level >>= 16;
        if (level > peak)
            peak = level;
        if (peak)
            assert(level <= last || level == peak);
        last = level;
        printf("%u ", level);
    }
    assert(peak && !last && vu_written == 16);
    assert(vu_ticks[6].note[0].period == 428 && vu_ticks[6].note[0].gain == 48);
    maja_volume(32);
    test_interrupt();
    assert(vu_ticks[16].note[0].gain == 24);
    assert(vu_ticks[0].dma == 1 && vu_ticks[0].note[0].words == 512);
    assert(vu_ticks[0].latch == 14186 && vu_ticks[0].note[0].start == vu_base);
    uint32_t pos = maja_position();
    mt_Enable = 0;
    for (int i = 0; i < 12; ++i)
        test_interrupt();
    assert(pos == maja_position() && vu_written == 17);
    mt_Enable = 255;
    for (int i = 0; i < 400; ++i)
        test_interrupt();
    assert((maja_position() >> 16) == 1 && maja_order() == 0);

    /* A second order reuses the same pattern. Trigger a loop on the right. */
    m[950] = 2;
    m[47] = 32;
    m[49] = 64;
    memcpy(m + 1088, m + 1084, 4);
    memset(m + 1084, 0, 4);
    vu_reset(s, 1024);
    maja_pf_start(m, s);
    assert(maja_position() == 0 && !vu_written);
    test_interrupt();
    assert(vu_ticks[0].dma == 2 && vu_ticks[0].note[1].loop == vu_base + 64);
    assert(vu_ticks[0].note[1].repeat == 64);
    unsigned right = maja_levels();
    assert((right & 65535) && !(right >> 16));
    for (int i = 0; i < 400; ++i)
        test_interrupt();
    assert(maja_order() == 1 && !(maja_position() >> 16));
    puts("PFPlayer 68000 capture, pause, wrap, restart, loop and stereo passed");
    return 0;
}
