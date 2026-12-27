/* The PAL deck uses tall pixels and has its own Intuition borders. Only
 * the interior is projected onto a Workbench window. */
#define GX_X 4
#define GX_Y 11
#define GX_W 632
#define GX_H 242
#define GX_ROWS 16
#define GX_STRIDE 80
struct Projection {
    int w, h;
    unsigned short x[GX_W], y[GX_H * 2];
};

static int window_capable(unsigned intuition_version, unsigned graphics_version) {
    return intuition_version >= 36 && graphics_version >= 36;
}

static int fit_panel(struct Projection *p, int maxw, int maxh, unsigned rx, unsigned ry) {
    if (maxw <= 0 || maxh <= 0)
        return 0;
    /* DrawInfo resolution is measured in ticks per pixel. */
    if (!rx || !ry || rx > 4096 || ry > 4096) {
        rx = 1;
        ry = maxw > 2 * maxh ? 2 : 1;
    }
    int height = (2 * GX_H * rx + ry / 2) / ry;
    if (height > GX_H * 2)
        height = GX_H * 2;
    if (height < 1)
        return 0;
    int width = maxw < GX_W ? maxw : GX_W;
    if (width * height > maxh * GX_W)
        width = maxh * GX_W / height;
    if (width < 1)
        return 0;
    p->w = width;
    p->h = (height * width + GX_W / 2) / GX_W;
    if (!p->h)
        return 0;
    for (int i = 0; i < p->w; i++)
        p->x[i] = GX_X + (i * GX_W + width / 2) / width;
    for (int i = 0; i < p->h; i++)
        p->y[i] = GX_Y + (i * GX_H + p->h / 2) / p->h;
    return 1;
}
static int panel_hit(const struct Projection *p, int x, int y, WORD *mx, WORD *my) {
    if (x < 0 || y < 0 || x >= p->w || y >= p->h)
        return 0;
    *mx = p->x[x];
    *my = p->y[y];
    return 1;
}

/* Index of the first output sample at or beyond this panel coordinate. */
static int edge(const unsigned short *map, int n, int value) {
    int lo = 0;
    while (lo < n) {
        int mid = (lo + n) / 2;
        if (map[mid] < value)
            lo = mid + 1;
        else
            n = mid;
    }
    return lo;
}

/* Truth table of one destination bit for the four deck colours.
 * Process 16 pixels at a time even with nonstandard Workbench pens. */
static unsigned short map_word(unsigned short a, unsigned short b, int table) {
    switch (table) {
    case 0:
        return 0;
    case 1:
        return ~(a | b);
    case 2:
        return a & ~b;
    case 3:
        return ~b;
    case 4:
        return ~a & b;
    case 5:
        return ~a;
    case 6:
        return a ^ b;
    case 7:
        return ~(a & b);
    case 8:
        return a & b;
    case 9:
        return ~(a ^ b);
    case 10:
        return a;
    case 11:
        return a | ~b;
    case 12:
        return b;
    case 13:
        return ~a | b;
    case 14:
        return a | b;
    default:
        return 65535;
    }
}
static int color_distance(unsigned a, unsigned b) {
    int r = (int)((a >> 8) & 15) - (int)((b >> 8) & 15);
    int g = (int)((a >> 4) & 15) - (int)((b >> 4) & 15);
    int blue = (int)(a & 15) - (int)(b & 15);
    return 3 * r * r + 5 * g * g + 2 * blue * blue;
}
