/* Silent, synthetic sample blocks. No sound device or module required. */
#include "../src/vu.h"
#include <assert.h>
#include <stdio.h>
static signed char pcm[1024];
static struct VuTick tick;
static uint32_t step(unsigned dma) {
    tick.dma = dma;
    vu_ticks[vu_written & 63] = tick;
    ++vu_written;
    return maja_levels();
}
static void reset(void) {
    vu_written = 0;
    vu_reset(pcm, sizeof(pcm));
    memset(&tick, 0, sizeof(tick));
    memset(pcm, 0, sizeof(pcm));
    tick.latch = 2559; /* 64 signed bytes per tick at period 200 */
    for (int i = 0; i < 4; i++) {
        tick.note[i].start = vu_base;
        tick.note[i].words = 128;
        tick.note[i].period = 200;
        tick.note[i].gain = 48;
    }
}
int main(void) {
    reset();
    for (int i = 0; i < 192; i++)
        pcm[i] = (i & 1 ? 1 : -1) * (96 - 32 * (i / 64));
    unsigned a = step(1), b = step(0), c = step(0);
    printf("Fixed gain, PCM decay: %u %u %u %u\n", a >> 16, b >> 16, c >> 16, step(0) >> 16);
    assert(a > b && b > c && c > 0 && !(a & 65535) && !step(0));
    assert(step(1) == a);
    tick.note[0].gain = 0;
    assert(!step(1));
    reset();
    memset(pcm, 60, 256);
    memset(pcm + 256, -60, 256);
    tick.note[3].start = vu_base + 256;
    assert(step(9) == 0); /* equal and opposite on the left */
    assert((step(2) & 65535) > 0);
    reset();
    memset(pcm, 40, 128);
    tick.note[2].words = 64;
    tick.note[2].loop = vu_base + 12;
    tick.note[2].repeat = 7;
    uint32_t loop = step(4);
    assert(loop && loop < 65536);
    for (int i = 0; i < 150; i++)
        assert(step(0) == loop);
    tick.note[2].gain = 24;
    assert(step(0) < loop);
    tick.note[2].start = vu_base + 1023;
    assert(step(4) == 0);
    reset();
    tick.note[0].period = 400;
    step(1);
    assert(vu_heads[0].pos == 32);
    tick.note[0].period = 200;
    step(0);
    assert(vu_heads[0].pos == 96);
    tick.note[0].start = vu_base - 2;
    assert(step(1) == 0 && !vu_heads[0].end);
    vu_written = vu_read = 65535;
    memset(pcm, 40, 256);
    assert(step(2) && !vu_read);
    puts("PCM meter checks passed");
    return 0;
}
