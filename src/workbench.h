#include "wb_layout.h"

static struct TextAttr deck_font = {(STRPTR) "topaz.font", 8, FS_NORMAL, FPF_ROMFONT};
static UWORD deck_colors[] = {0xbbb, 0x111, 0xfff, 0xfb3};
struct WbDeck {
    struct Projection map;
    struct TextFont *font;
    struct RastPort canvas;
    struct BitMap image, stripe;
    int owned[4], pen[4], table[8];
    int depth, identity, aspect, min_w;
    int seen_w, seen_h, pending_w, pending_h;
    ULONG allocation;
};
struct Display {
    struct Window *win;
    struct Screen *screen;
    struct WbDeck *wb;
};
static struct Display active_display;
static int supports_wb(void) {
    return window_capable(((struct Library *)IntuitionBase)->lib_Version,
                          ((struct Library *)GfxBase)->lib_Version);
}
static struct RastPort *deck_port(struct AppState *app) {
    return active_display.wb ? &active_display.wb->canvas : app->win->RPort;
}
static int pen_used(struct WbDeck *wb, int n) {
    for (int k = 0; k < 4; k++)
        if (wb->pen[k] == n)
            return 1;
    return 0;
}
static void choose_pens(struct WbDeck *wb, struct ColorMap *cm) {
    static const int priority[] = {1, 2, 0, 3};
    int count = 1 << wb->depth;
    if (count > cm->Count)
        count = cm->Count;
    for (int i = 0; i < 4; i++)
        wb->pen[i] = -1;
    for (int k = 0; k < 4; k++) {
        int i = priority[k], c = deck_colors[i], best = 4096, pen = -1;
        if (((struct Library *)GfxBase)->lib_Version >= 39 && wb->depth >= 3) {
            struct TagItem precision[] = {{OBP_Precision, PRECISION_IMAGE}, {TAG_DONE, 0}};
            LONG n =
                ObtainBestPenA(cm, ((c >> 8) & 15) * 0x11111111UL, ((c >> 4) & 15) * 0x11111111UL,
                               (c & 15) * 0x11111111UL, precision);
            if (n >= 0 && n < count && !pen_used(wb, n)) {
                wb->pen[i] = n;
                wb->owned[i] = 1;
                continue;
            }
            if (n >= 0)
                ReleasePen(cm, n);
        }
        /* V36/V37 have no shared pen allocation. Never edit a public palette. */
        for (int j = 0; j < count; j++) {
            if (pen_used(wb, j))
                continue;
            int delta = color_distance(GetRGB4(cm, j), c);
            if (delta < best) {
                best = delta;
                pen = j;
            }
        }
        if (pen < 0)
            pen = (i == 3 ? wb->pen[2] : wb->pen[1]);
        wb->pen[i] = pen;
    }
    /* On two-colour screens the panel and lit indicators use the light pen. */
    if (count < 4) {
        wb->pen[0] = wb->pen[2];
        wb->pen[3] = wb->pen[2];
    }
    wb->identity = wb->depth == 2;
    for (int i = 0; i < 4; i++) {
        if (wb->pen[i] != i)
            wb->identity = 0;
        for (int bit = 0; bit < wb->depth; bit++)
            wb->table[bit] |= ((wb->pen[i] >> bit) & 1) << i;
    }
}
static void release_wb(struct WbDeck *wb, struct Screen *screen) {
    WaitBlit();
    for (int i = 0; i < 4; i++)
        if (wb->owned[i])
            ReleasePen(screen->ViewPort.ColorMap, wb->pen[i]);
    if (wb->font)
        CloseFont(wb->font);
    if (wb->image.Planes[0])
        FreeMem(wb->image.Planes[0], 40960);
    if (wb->stripe.Planes[0])
        FreeMem(wb->stripe.Planes[0], GX_STRIDE * GX_ROWS * wb->depth);
    FreeMem(wb, wb->allocation);
}
static int open_wb(struct Display *out) {
    struct Screen *s = LockPubScreen((STRPTR) "Workbench");
    if (!s)
        return 0;
    ULONG bytes = sizeof(struct WbDeck) + (s->Width + s->Height) * sizeof(UWORD);
    struct WbDeck *wb = AllocMem(bytes, MEMF_PUBLIC | MEMF_CLEAR);
    if (wb) {
        wb->allocation = bytes;
        wb->map.x = (UWORD *)(wb + 1);
        wb->map.y = wb->map.x + s->Width;
    }
    struct DrawInfo *di = GetScreenDrawInfo(s);
    struct Window *w = 0;
    if (!wb || !di || !di->dri_Font || !s->ViewPort.ColorMap || s->ViewPort.ColorMap->Count < 2)
        goto fail;
    wb->depth = di->dri_Depth > 8 ? 8 : di->dri_Depth;
    if (!wb->depth)
        goto fail;
    int maxw = s->Width - s->WBorLeft - s->WBorRight;
    int maxh = s->Height - s->WBorTop - di->dri_Font->tf_YSize - 1 - s->WBorBottom;
    unsigned rx = di->dri_Resolution.X, ry = di->dri_Resolution.Y;
    wb->aspect = panel_aspect(rx, ry, s->Width, s->Height);
    int preferred = g_config.wb_width >= GX_W / 2 ? g_config.wb_width : GX_W;
    if (!fit_panel(&wb->map, preferred < maxw ? preferred : maxw, maxh, wb->aspect))
        goto fail;
    wb->font = OpenFont(&deck_font);
    if (!wb->font)
        goto fail;
    InitBitMap(&wb->image, 2, 640, 256);
    wb->image.Planes[0] = AllocMem(40960, MEMF_CHIP | MEMF_CLEAR);
    if (!wb->image.Planes[0])
        goto fail;
    wb->image.Planes[1] = wb->image.Planes[0] + 20480;
    InitRastPort(&wb->canvas);
    wb->canvas.BitMap = &wb->image;
    SetFont(&wb->canvas, wb->font);
    choose_pens(wb, s->ViewPort.ColorMap);
    InitBitMap(&wb->stripe, wb->depth, 640, GX_ROWS);
    wb->stripe.Planes[0] = AllocMem(GX_STRIDE * GX_ROWS * wb->depth, MEMF_CHIP | MEMF_CLEAR);
    if (!wb->stripe.Planes[0])
        goto fail;
    for (int i = 1; i < wb->depth; i++)
        wb->stripe.Planes[i] = wb->stripe.Planes[0] + i * GX_STRIDE * GX_ROWS;

    struct TagItem tags[] = {{WA_PubScreen, (ULONG)s},
                             {WA_InnerWidth, wb->map.w},
                             {WA_InnerHeight, wb->map.h},
                             {WA_Left, g_config.main_x > 0 ? g_config.main_x : 0},
                             {WA_Top, g_config.main_y > 0 ? g_config.main_y : 0},
                             {WA_MinWidth, 100},
                             {WA_MinHeight, 48},
                             {WA_MaxWidth, s->Width},
                             {WA_MaxHeight, s->Height},
                             {WA_Title, (ULONG)MAJA_WINDOW_TITLE},
                             {WA_AutoAdjust, TRUE},
                             {WA_Flags, WFLG_SIZEGADGET | WFLG_SIZEBBOTTOM | WFLG_DRAGBAR |
                                            WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE |
                                            WFLG_SIMPLE_REFRESH},
                             {WA_IDCMP, IDCMP_NEWSIZE | IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS |
                                            IDCMP_REFRESHWINDOW | IDCMP_MENUPICK},
                             {TAG_DONE, 0}};
    w = OpenWindowTagList(0, tags);
    if (!w)
        goto fail;
    int bw = w->BorderLeft + w->BorderRight, bh = w->BorderTop + w->BorderBottom;
    int avail = width_limit(w->Width - bw, w->Height - bh, wb->aspect);
    if (avail < 1)
        goto fail;
    wb->min_w = avail < GX_W / 2 ? avail : GX_W / 2;
    WindowLimits(w, wb->min_w + bw, panel_height(wb->min_w, wb->aspect) + bh, s->Width, s->Height);
    wb->seen_w = w->Width - bw;
    wb->seen_h = w->Height - bh;
    if (!fit_panel(&wb->map, wb->seen_w, wb->seen_h, wb->aspect))
        goto fail;
    if (wb->map.w != wb->seen_w || wb->map.h != wb->seen_h) {
        wb->pending_w = wb->map.w;
        wb->pending_h = wb->map.h;
        SizeWindow(w, wb->pending_w - wb->seen_w, wb->pending_h - wb->seen_h);
    }
    out->win = w;
    out->screen = s;
    out->wb = wb;
    FreeScreenDrawInfo(s, di);
    UnlockPubScreen(0, s);
    return 1;
fail:
    if (w)
        CloseWindow(w);
    if (wb)
        release_wb(wb, s);
    if (di)
        FreeScreenDrawInfo(s, di);
    UnlockPubScreen(0, s);
    return 0;
}
/* SizeWindow is asynchronous. Respond once to a user drag, never feed
 * Intuition's confirmation back into a second correction. */
static void resize_wb(struct Display *d) {
    struct WbDeck *wb = d->wb;
    struct Window *w = d->win;
    if (!wb)
        return;
    int bw = w->BorderLeft + w->BorderRight, bh = w->BorderTop + w->BorderBottom;
    int width = w->Width - bw, height = w->Height - bh;
    if (width == wb->seen_w && height == wb->seen_h)
        return;
    int confirmed = width == wb->pending_w && height == wb->pending_h;
    int target = dragged_width(wb->seen_w, wb->seen_h, width, height, wb->aspect);
    wb->pending_w = wb->pending_h = 0;
    wb->seen_w = width;
    wb->seen_h = height;
    if (!fit_panel(&wb->map, width, height, wb->aspect))
        return;
    if (confirmed || panel_height(width, wb->aspect) == height)
        return;
    int limit = width_limit(d->screen->Width - w->LeftEdge - bw,
                            d->screen->Height - w->TopEdge - bh, wb->aspect);
    if (target < wb->min_w)
        target = wb->min_w;
    if (target > limit)
        target = limit;
    if (target < wb->min_w)
        return;
    int target_h = panel_height(target, wb->aspect);
    if (target != width || target_h != height) {
        wb->pending_w = target;
        wb->pending_h = target_h;
        SizeWindow(w, target - width, target_h - height);
    }
}
static int projection_current(struct Display *d) {
    struct Window *w = d->win;
    return w->Width - w->BorderLeft - w->BorderRight == d->wb->seen_w &&
           w->Height - w->BorderTop - w->BorderBottom == d->wb->seen_h;
}
/* Native projections can reuse aligned words. Narrow screens use the same
 * nearest-neighbour coordinate table as the hit test. */
static void wb_row(struct WbDeck *wb, int row, int sy, int first, int last, int tile) {
    UBYTE *a = wb->image.Planes[0] + GX_STRIDE * sy;
    UBYTE *b = wb->image.Planes[1] + GX_STRIDE * sy;
    for (int col = first; col <= last; col++) {
        UWORD low = 0, high = 0;
        if (wb->map.w == GX_W) {
            low = ((UWORD *)a)[col];
            high = ((UWORD *)b)[col];
        } else {
            for (int i = 0; i < 16; i++) {
                int dx = tile + col * 16 + i - GX_X;
                low <<= 1;
                high <<= 1;
                if (dx < 0 || dx >= wb->map.w)
                    continue;
                int sx = wb->map.x[dx], shift = 7 - (sx & 7);
                low |= (a[sx >> 3] >> shift) & 1;
                high |= (b[sx >> 3] >> shift) & 1;
            }
        }
        for (int bit = 0; bit < wb->depth; bit++)
            ((UWORD *)wb->stripe.Planes[bit])[row * 40 + col] = map_word(low, high, wb->table[bit]);
    }
}
static void present(int x, int y, int width, int height) {
    struct WbDeck *wb = active_display.wb;
    if (!wb || !projection_current(&active_display))
        return;
    struct Window *w = active_display.win;
    struct Projection *p = &wb->map;
    int x0 = edge(p->x, p->w, x), x1 = edge(p->x, p->w, x + width);
    int y0 = edge(p->y, p->h, y), y1 = edge(p->y, p->h, y + height);
    if (x1 <= x0 || y1 <= y0)
        return;
    if (wb->identity && p->w == GX_W && p->h == GX_H) {
        BltBitMapRastPort(&wb->image, x0 + GX_X, y0 + GX_Y, w->RPort, w->BorderLeft + x0,
                          w->BorderTop + y0, x1 - x0, y1 - y0, 0xc0);
        return;
    }
    /* Tile larger views through the original 640-pixel Chip RAM buffer. */
    for (int left = x0; left < x1;) {
        int tile = ((left + GX_X) / 640) * 640;
        int end = tile + 640 - GX_X;
        if (end > x1)
            end = x1;
        int first = (left + GX_X - tile) / 16, last = (end + GX_X - tile - 1) / 16;
        for (int top = y0; top < y1; top += GX_ROWS) {
            int rows = y1 - top;
            if (rows > GX_ROWS)
                rows = GX_ROWS;
            WaitBlit();
            for (int row = 0; row < rows; row++) {
                if (row && p->y[top + row] == p->y[top + row - 1]) {
                    for (int bit = 0; bit < wb->depth; bit++) {
                        UBYTE *dst = wb->stripe.Planes[bit] + row * GX_STRIDE + first * 2;
                        memcpy(dst, dst - GX_STRIDE, (last - first + 1) * 2);
                    }
                } else
                    wb_row(wb, row, p->y[top + row], first, last, tile);
            }
            BltBitMapRastPort(&wb->stripe, left + GX_X - tile, 0, w->RPort, w->BorderLeft + left,
                              w->BorderTop + top, end - left, rows, 0xc0);
        }
        left = end;
    }
}
