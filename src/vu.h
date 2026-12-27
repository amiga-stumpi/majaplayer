/* Paula signal estimate. Only the metadata snapshot runs on CIA-B.
 * Positions are offsets into the currently loaded Chip RAM allocation.
 * Never dereference a player address without checking the complete range. */
#include <stdint.h>
#include <string.h>

struct VuNote {
    uint32_t start, loop;
    uint16_t words, repeat, period, gain;
};
struct VuTick {
    uint16_t latch, dma;
    struct VuNote note[4];
};
typedef char VuLayoutCheck[sizeof(struct VuTick) == 68 ? 1 : -1];
volatile struct VuTick vu_ticks[64];
volatile uint16_t vu_written;

struct VuHead {
    uint32_t pos, end, loop, loop_end, remainder;
};
static struct VuHead vu_heads[4];
static uint16_t vu_read;
static uint32_t vu_base, vu_size, vu_last;
static const signed char *vu_pcm;

static void vu_reset(const void *pcm, uint32_t bytes) {
    vu_pcm = pcm;
    vu_base = (uint32_t)(uintptr_t)pcm;
    vu_size = bytes;
    vu_read = 0;
    vu_last = 0;
    memset(vu_heads, 0, sizeof(vu_heads));
}
static int vu_range(uint32_t offset, uint32_t bytes) {
    return bytes > 2 && offset < vu_size && bytes <= vu_size - offset;
}
static void vu_advance(struct VuHead *h, uint32_t steps) {
    if (steps < h->end - h->pos) {
        h->pos += steps;
        return;
    }
    steps -= h->end - h->pos;
    if (!h->loop_end) {
        h->pos = h->end = 0;
        return;
    }
    uint32_t length = h->loop_end - h->loop;
    if (steps >= length)
        steps %= length;
    h->pos = h->loop + steps;
    h->end = h->loop_end;
}

/* Probe 16 instants shared by both voices on each side. Mix signed PCM
 * before rectification so phase cancellation and silent tails are visible. */
static void vu_voice(struct VuHead *h, const struct VuNote *n, int trigger, uint32_t clocks,
                     int16_t *mix) {
    if (trigger) {
        uint32_t bytes = (uint32_t)n->words * 2;
        uint32_t loop_bytes = (uint32_t)n->repeat * 2;
        memset(h, 0, sizeof(*h));
        if (!vu_range(n->start - vu_base, bytes))
            return;
        h->pos = n->start - vu_base;
        h->end = h->pos + bytes;
        if (vu_range(n->loop - vu_base, loop_bytes)) {
            h->loop = n->loop - vu_base;
            h->loop_end = h->loop + loop_bytes;
        }
    }
    if (!h->end || !n->period)
        return;
    clocks += h->remainder;
    uint32_t steps = clocks / n->period;
    h->remainder = clocks - steps * n->period;
    if (!mix || !n->gain || n->gain > 64) {
        vu_advance(h, steps);
        return;
    }
    /* Stagger within each sixteenth to avoid locking to periodic samples. */
    static const uint8_t offsets[16] = {0, 12, 5, 10, 3, 14, 7, 1, 13, 6, 9, 2, 15, 4, 11, 8};
    uint32_t prev = 0;
    for (int i = 0; i < 16; i++) {
        uint32_t at = (steps * (16 * i + offsets[i])) >> 8;
        vu_advance(h, at - prev);
        if (!h->end)
            return;
        mix[i] += (int16_t)vu_pcm[h->pos] * (int16_t)n->gain;
        prev = at;
    }
    vu_advance(h, steps - prev);
}
static unsigned vu_deflection(const int16_t *mix) {
    unsigned peak = 0, sum = 0;
    for (int i = 0; i < 16; i++) {
        int v = mix[i];
        unsigned a = v < 0 ? -v : v;
        if (a > peak)
            peak = a;
        sum += a;
    }
    /* Mean absolute level plus transient response, with headroom above 56. */
    unsigned value = (3 * (sum >> 4) + peak) >> 7;
    if (value > 56)
        value = 56 + ((value - 56) >> 2);
    return value > 86 ? 86 : value;
}
static uint32_t maja_levels(void) {
    uint16_t top = vu_written, count = (uint16_t)(top - vu_read);
    unsigned best[2] = {0, 0};
    if (!count)
        return vu_last;
    if (count > 63) {
        /* After a stalled UI, discard overwritten ticks and stale cursors. */
        memset(vu_heads, 0, sizeof(vu_heads));
        vu_read = (uint16_t)(top - 63);
        count = 63;
    }
    while (count) {
        struct VuTick t = vu_ticks[vu_read & 63];
        if ((uint16_t)(vu_written - vu_read) > 63)
            break;
        ++vu_read;
        int16_t mix[2][16];
        int measure = count <= 4;
        if (measure)
            memset(mix, 0, sizeof(mix));
        /* One CIA clock spans five Paula period clocks. */
        for (int ch = 0; ch < 4; ch++) {
            int side = (ch == 1 || ch == 2);
            vu_voice(&vu_heads[ch], &t.note[ch], t.dma & (1 << ch), ((uint32_t)t.latch + 1) * 5,
                     measure ? mix[side] : 0);
        }
        if (measure)
            for (int side = 0; side < 2; side++) {
                unsigned level = vu_deflection(mix[side]);
                if (level > best[side])
                    best[side] = level;
            }
        --count;
    }
    vu_last = ((uint32_t)best[0] << 16) | best[1];
    return vu_last;
}
