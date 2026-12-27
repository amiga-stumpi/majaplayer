/* Run the real 68000 ptplayer tick and snapshot path with RAM-backed
 * register stand-ins. One impulse with a decaying envelope on channel 0. */
#include "../src/vu.h"
#include <assert.h>
#include <stdio.h>
extern void maja_pt_start(void *, void *);
extern void test_interrupt(void);
extern void maja_volume(int);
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
    maja_pt_start(m, s);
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
    puts("68000 replay capture passed");
    return 0;
}
