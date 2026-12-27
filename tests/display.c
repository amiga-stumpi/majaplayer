/* Compile for the 68000 with real NDK layouts and simulated Intuition calls.
 * No ROM needed. Check both ownership paths, geometry, pens and rollback. */
#include <assert.h>
#include <exec/memory.h>
#include <graphics/gfxbase.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <utility/tagitem.h>

#define MAJA_WINDOW_TITLE "Test"
static struct Library intuition, graphics;
#define IntuitionBase (&intuition)
#define GfxBase (&graphics)
static struct Screen pub, own;
static struct Window win[2];
static struct RastPort ports[2];
static struct DrawInfo info;
static struct TextFont font;
static struct ColorMap colors;
static int locks, pens, allocated, windows, private_screens, fail_menu, fail_screen, fail_wb,
    fail_alloc, draws;
static struct {
    int main_x, main_y;
} g_config;
struct AppState {
    struct Window *win;
    int song, paused;
};

static APTR AllocMem(ULONG bytes, ULONG flags) {
    if (fail_alloc && --fail_alloc == 0)
        return 0;
    ++allocated;
    return calloc(1, bytes);
}
static void FreeMem(APTR mem, ULONG bytes) {
    --allocated;
    free(mem);
}
static struct Screen *LockPubScreen(STRPTR name) {
    assert(intuition.lib_Version >= 36 && !strcmp((char *)name, "Workbench"));
    if (fail_wb)
        return 0;
    ++locks;
    return &pub;
}
static void UnlockPubScreen(STRPTR name, struct Screen *s) {
    assert(s == &pub);
    --locks;
}
static struct DrawInfo *GetScreenDrawInfo(struct Screen *s) {
    assert(locks == 1);
    return &info;
}
#define FreeScreenDrawInfo(s, d) ((void)0)
static struct Screen *OpenScreen(struct NewScreen *s) {
    assert(s->Depth == 2 && s->Width == 640 && s->Height == 256 && s->Type == CUSTOMSCREEN);
    if (fail_screen)
        return 0;
    private_screens++;
    return &own;
}
static void CloseScreen(struct Screen *s) {
    assert(s == &own && !win[0].WScreen);
    private_screens--;
}
static void LoadRGB4(struct ViewPort *vp, UWORD *p, int n) {
    assert(vp == &own.ViewPort && n == 4);
}
static LONG ObtainBestPenA(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, struct TagItem *tags) {
    assert(graphics.lib_Version >= 39);
    return 3 + pens++;
}
static void ReleasePen(struct ColorMap *cm, int n) {
    assert(graphics.lib_Version >= 39 && n >= 3);
    --pens;
}
static ULONG GetRGB4(struct ColorMap *cm, int n) {
    static UWORD values[] = {0x000, 0xfff, 0xaaa, 0x35b};
    return values[n % 4];
}
#define OpenFont(attr) (&font)
#define CloseFont(f) ((void)0)
#define SetFont(r, f) ((r)->Font = (f))
#define InitRastPort(r) ((void)0)
#define WaitBlit() ((void)0)
static void InitBitMap(struct BitMap *bm, int depth, int width, int h) {
    bm->Depth = depth;
    bm->Rows = h;
    bm->BytesPerRow = width / 8;
}
static struct Window *OpenWindow(struct NewWindow *nw) {
    assert(nw->Screen == &own && private_screens == 1 && !win[0].WScreen);
    ++windows;
    win[0].WScreen = &own;
    win[0].RPort = &ports[0];
    return win;
}
static struct Window *OpenWindowTagList(struct NewWindow *nw, struct TagItem *t) {
    assert(locks && !win[1].WScreen);
    struct Window *w = win + 1;
    w->BorderLeft = w->BorderRight = 4;
    w->BorderTop = 11;
    w->BorderBottom = 2;
    for (; t->ti_Tag; t++) {
        switch (t->ti_Tag) {
        case WA_PubScreen:
            w->WScreen = (struct Screen *)t->ti_Data;
            break;
        case WA_InnerWidth:
            w->Width = t->ti_Data + 8;
            break;
        case WA_InnerHeight:
            w->Height = t->ti_Data + 13;
            break;
        case WA_Flags:
            assert(t->ti_Data & WFLG_DRAGBAR);
            break;
        case WA_IDCMP:
            w->IDCMPFlags = t->ti_Data;
            break;
        }
    }
    assert(w->WScreen == &pub && w->Width <= pub.Width && w->Height <= pub.Height);
    w->RPort = ports + 1;
    ++windows;
    return w;
}
static void CloseWindow(struct Window *w) {
    assert(w->WScreen);
    w->WScreen = 0;
    --windows;
}
static int SetMenuStrip(struct Window *w, struct Menu *m) {
    if (fail_menu) {
        fail_menu = 0;
        return 0;
    }
    return 1;
}
#define ClearMenuStrip(w) ((void)0)
#define ModifyIDCMP(w, f) ((w)->IDCMPFlags = (f))
#define ScreenToFront(s) assert((s) == &pub)
static void BltBitMapRastPort(struct BitMap *bm, int x, int y, struct RastPort *rp, int u, int v,
                              int w, int h, int op) {
    assert(rp == ports + 1 && op == 0xc0);
    assert(x >= 0 && y >= 0 && x + w <= 640 && y + h <= bm->Rows);
    assert(u >= 4 && u + w <= win[1].Width - 4 && v >= 11 && v + h <= win[1].Height - 2);
    ++draws;
}
#include "../src/workbench.h"
#define restore(r, x, y, w, h) ((void)0)
#define set_status(a, s) ((void)0)
#define draw_status(a) ((void)0)
#define redraw(a) ((void)0)
#include "../src/display.h"

static void check_empty(void) {
    assert(!pens && !locks && !allocated && !private_screens && !windows);
}
static void start(int version, int width, int height, int depth, int ry) {
    intuition.lib_Version = graphics.lib_Version = version;
    font.tf_YSize = font.tf_XSize = 8;
    pub.Width = width;
    pub.Height = height;
    pub.WBorTop = 2;
    pub.WBorLeft = pub.WBorRight = 4;
    pub.WBorBottom = 2;
    pub.RastPort.Font = own.RastPort.Font = info.dri_Font = &font;
    pub.ViewPort.ColorMap = &colors;
    colors.Count = 1 << depth;
    info.dri_Depth = depth;
    info.dri_Resolution.X = 22;
    info.dri_Resolution.Y = ry;
}
int main(void) {
    struct AppState app = {0, 42, 1};
    start(34, 640, 256, 2, 44);
    assert(start_display(&app) && app.win == win && attach_menu(app.win));
    assert(!g_project_info_item.NextItem && !switch_display(&app, 1));
    close_display(&active_display);
    check_empty();
    puts("V34 private screen only OK");
    for (int version = 36; version <= 39; version += 3) {
        start(version, version == 36 ? 640 : 800, version == 36 ? 256 : 600, version == 36 ? 2 : 4,
              version == 36 ? 44 : 22);
        assert(start_display(&app) && app.win == win + 1 && attach_menu(app.win));
        assert(!locks && !private_screens && windows == 1);
        assert(g_project_info_item.NextItem && !strcmp((char *)g_display_text.IText, "Own screen"));
        struct WbDeck *wb = active_display.wb;
        assert(wb && wb->map.w == 632 && wb->map.h == (version == 36 ? 242 : 484));
        assert(pens == (version == 36 ? 0 : 4));
        WORD x, y;
        assert(panel_hit(&wb->map, 360, version == 36 ? 182 : 364, &x, &y) && x == 364 && y == 193);
        assert(!panel_hit(&wb->map, -1, 50, &x, &y));
        assert(!panel_hit(&wb->map, 632, 50, &x, &y));
        if (version == 36)
            assert(wb->pen[0] == 2 && wb->pen[1] == 0 && wb->pen[2] == 1 && wb->pen[3] == 3);
        /* Project a repeated 0,1,2,3 sequence through every plane. */
        memset(wb->image.Planes[0], 0x55, 80);
        memset(wb->image.Planes[1], 0x33, 80);
        wb_row(wb, 0, 0, 0, 39);
        for (int i = 0; i < 16; i++) {
            int pen = 0;
            for (int bit = 0; bit < wb->depth; bit++)
                pen |= ((*(UWORD *)wb->stripe.Planes[bit] >> (15 - i)) & 1) << bit;
            assert(pen == wb->pen[i % 4]);
        }
        draws = 0;
        present(68, 23, 224, 112);
        assert(draws > 0);
        fail_screen = 1;
        assert(!switch_display(&app, 1) && app.win == win + 1);
        fail_screen = 0;
        fail_menu = 1;
        assert(!switch_display(&app, 1) && windows == 1 && !private_screens);
        assert(switch_display(&app, 1) && app.win == win && windows == 1);
        assert(!pens && !allocated && !strcmp((char *)g_display_text.IText, "Workbench"));
        fail_wb = 1;
        assert(!switch_display(&app, 1) && app.win == win);
        fail_wb = 0;
        for (int i = 1; i <= 3; i++) {
            fail_alloc = i;
            assert(!switch_display(&app, 1) && app.win == win);
            assert(!allocated && !pens && !locks);
        }
        assert(switch_display(&app, 0) && app.win == win + 1 &&
               (app.win->IDCMPFlags & IDCMP_INTUITICKS));
        assert(app.song == 42 && app.paused == 1);
        close_display(&active_display);
        check_empty();
        printf("V%d Workbench, colours, controls, switching and rollback OK\n", version);
    }
    start(37, 640, 200, 2, 44);
    assert(start_display(&app) && active_display.wb);
    present(4, 11, 632, 242);
    assert(active_display.wb->map.h <= 187);
    close_display(&active_display);
    check_empty();
    puts("Small screen OK");
    return 0;
}
