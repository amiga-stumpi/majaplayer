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
    unsigned short *x, *y;
};

static int window_capable(unsigned intuition_version, unsigned graphics_version) {
    return intuition_version >= 36 && graphics_version >= 36;
}

/* Physical deck height in screen pixels at the original 632-pixel width. */
static int panel_aspect(unsigned rx, unsigned ry, int screen_w, int screen_h) {
    if (!rx || !ry || rx > 4096 || ry > 4096)
        return screen_w > 2 * screen_h ? GX_H : 2 * GX_H;
    int h = (2 * GX_H * rx + ry / 2) / ry;
    return h > 0 && h <= 4096 ? h : 2 * GX_H;
}
static int panel_height(int width, int aspect) { return (width * aspect + GX_W / 2) / GX_W; }
static int width_limit(int maxw, int maxh, int aspect) {
    /* Largest width whose rounded height fits. */
    int width = (maxh * GX_W + GX_W / 2 - 1) / aspect;
    return width < maxw ? width : maxw;
}
static int dragged_width(int oldw, int oldh, int w, int h, int aspect) {
    int dx = w - oldw, dy = h - oldh;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    if (dy * GX_W > dx * aspect)
        return (h * GX_W + aspect / 2) / aspect;
    return w;
}
static int fit_panel(struct Projection *p, int maxw, int maxh, int aspect) {
    if (maxw <= 0 || maxh <= 0)
        return 0;
    int width = width_limit(maxw, maxh, aspect);
    int height = panel_height(width, aspect);
    if (width < 1 || height < 1)
        return 0;
    p->w = width;
    p->h = height;
    for (int i = 0; i < width; i++)
        p->x[i] = GX_X + ((2 * i + 1) * GX_W) / (2 * width);
    for (int i = 0; i < height; i++)
        p->y[i] = GX_Y + ((2 * i + 1) * GX_H) / (2 * height);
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
