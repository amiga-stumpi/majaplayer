/* Host-side planar renderer and state checks. No ROM or MOD required. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t UBYTE;
typedef uint32_t ULONG;
typedef int LONG;
typedef short WORD;
#define SAVE_NAME_SIZE 128
#define JAM2 1
#define str_len strlen
struct BitMap {
    int w, h, n;
    UBYTE *Planes[2];
};
struct RastPort {
    int pen, x, y;
};
struct Window {
    struct RastPort *RPort;
};
struct AppState {
    struct Window *win;
    int autoplay, loop;
    char title[96], status[96];
    int have_mod;
};
UBYTE panel[40960], details[34096], reels[125440], tape_masks[6272], composite[6272],
    g_mod_header[1084];
volatile UBYTE mt_Enable;
static int g_player_active = 1, now = 84, order = 11, gain;
static UBYTE screen[256][640];
static ULONG micros;
void CurrentTime(ULONG *s, ULONG *u) {
    *s = now;
    *u = micros;
}
void maja_volume(int n) { gain = n; }
static ULONG levels_test = (58UL << 16) | 39;
ULONG maja_levels(void) { return levels_test; }
ULONG maja_order(void) { return order; }
void WaitBlit(void) {}
void InitBitMap(struct BitMap *b, int n, int w, int h) {
    b->n = n;
    b->w = w;
    b->h = h;
}
void BltBitMap(struct BitMap *a, int x, int y, struct BitMap *b, int u, int v, int w, int h, int op,
               int mask, int tmp) {
    assert(!x && !y && mask == 1 && !tmp && w == a->w && h == a->h && u + w <= b->w &&
           v + h <= b->h);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int z = j * w + i, t = (v + j) * b->w + u + i;
            int src = (a->Planes[0][z / 8] >> (7 - z % 8)) & 1,
                dst = (b->Planes[0][t / 8] >> (7 - t % 8)) & 1;
            if (op & (1 << (4 + 2 * src + dst)))
                b->Planes[0][t / 8] |= 128 >> (t % 8);
            else
                b->Planes[0][t / 8] &= ~(128 >> (t % 8));
        }
}
void BltBitMapRastPort(struct BitMap *a, int x, int y, struct RastPort *rp, int u, int v, int w,
                       int h, int op) {
    assert(op == 0xc0 && rp && x + w <= a->w && y + h <= a->h && u + w <= 640 && v + h <= 256);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int z = (y + j) * a->w + x + i, c = 0;
            for (int p = 0; p < a->n; p++)
                c |= ((a->Planes[p][z / 8] >> (7 - z % 8)) & 1) << p;
            screen[v + j][u + i] = c;
        }
}
void SetAPen(struct RastPort *r, int c) { r->pen = c; }
void SetBPen(struct RastPort *r, int c) {}
void SetDrMd(struct RastPort *r, int c) {}
void RectFill(struct RastPort *r, int x, int y, int u, int v) {
    assert(x >= 0 && y >= 0 && u < 640 && v < 256);
    for (; y <= v; y++)
        memset(screen[y] + x, r->pen, u - x + 1);
}
void Move(struct RastPort *r, int x, int y) {
    r->x = x;
    r->y = y;
}
void Draw(struct RastPort *r, int x, int y) {
    int dx = x - r->x, dy = y - r->y, n = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    for (int i = 0; i <= n; i++)
        screen[r->y + dy * i / n][r->x + dx * i / n] = r->pen;
}
typedef char *STRPTR;
void Text(struct RastPort *r, char *s, int n) { assert(r->x + n * 8 <= 640 && r->y < 256); }
#define STATUS_SIZE 96
#define str_copy(dst,size,src) strcpy(dst,src)
#define deck_port(app) ((app)->win->RPort)
#define present(x,y,w,h) ((void)0)
#include "../src/deck.h"
static int g_archive_queue_count, g_archive_queue_pos, radio_requests, played, selected;
static char *g_archive_names[] = {"a.mod", "b.mod", "c.mod"};
static int scan_archive_files(void) { return 3; }
#define archive_name_compare strcmp
static void archive_queue_clear(void) { g_archive_queue_count = g_archive_queue_pos = 0; }
static void stop_player(void) {
    g_player_active = 0;
    paused = 0;
}
static void play_archive_file(struct AppState *a, const char *s) {
    strcpy(current_file, s);
    selected = *s - 'a';
    played++;
    g_player_active = 1;
    deck_start();
}
static void archive_queue_play_next(struct AppState *a) {
    play_archive_file(a, g_archive_names[g_archive_queue_pos++]);
}
static void do_play(struct AppState *a) {
    assert(radio_mode);
    radio_requests++;
}
static void do_stop(struct AppState *a) {
    stop_player();
    archive_queue_clear();
}
static void toggle_loop(struct AppState *a) { a->loop = !a->loop; }
static int restart_player_from_beginning(void) { return 1; }
static void do_archive(struct AppState *a) {}
static void do_modinfo(struct AppState *a) {}
static void do_save(struct AppState *a) {}
#include "../src/controls.h"
void read_asset(char *name, UBYTE *out, int n) {
    FILE *f = fopen(name, "rb");
    assert(f && fread(out, 1, n, f) == (size_t)n && fgetc(f) == EOF);
    fclose(f);
}
int main(void) {
    struct RastPort rp = {0};
    struct Window w = {&rp};
    struct AppState a = {&w, 0, 0, "Space Dreams.mod", "Space Dreams.mod"};
    read_asset("src/detail.raw", details, sizeof(details));
    read_asset("src/panel.raw", panel, sizeof(panel));
    read_asset("src/reels.raw", reels, sizeof(reels));
    deck_app = &a;
    deck_init();
    restore(&rp, 4, 11, 632, 242);
    g_mod_header[950] = 32;
    deck_start();
    started = 0;
    phase[1] = 300;
    redraw(&a);
    UBYTE rgb[][3] = {{187, 187, 187}, {17, 17, 17}, {255, 255, 255}, {255, 187, 51}};
    FILE *out = fopen("build/deck.ppm", "wb");
    assert(out);
    fprintf(out, "P6\n640 256\n255\n");
    for (int j = 0; j < 256; j++)
        for (int i = 0; i < 640; i++)
            fwrite(rgb[screen[j][i]], 1, 3, out);
    fclose(out);
    /* The right-hand guide runs outside the flange towards x=548.
       Both lower corners must equal the original panel at every angle. */
    for (int i=0; i<120; i++) {
        phase[1] = i*30;
        redraw(&a);
        for (int y=120; y<135; y++) {
            for (int x=348; x<572; x++) {
                int dx=x-460, dy=2*(y-79);
                if (dx*dx+dy*dy <= 130*130) continue;
                int z=y*640+x;
                int bit=7-z%8;
                int color=((panel[z/8]>>bit)&1) | (((panel[20480+z/8]>>bit)&1)<<1);
                assert(screen[y][x]==color);
            }
        }
    }
    int start = phase[0];
    levels_test = 69UL << 16;
    deck_tick(&a);
    assert(meter[0] == 69 && phase[0] == start + 50);
    levels_test = 69;
    deck_tick(&a);
    assert(meter[0] == 34 && meter[1] == 69 && phase[0] == start + 100);
    for(int i=2;i<25;i++) deck_tick(&a);
    assert(phase[0] == (start + 25 * 50) % 3600);
    assert(meter[0] == 0);
    int before = phase[0];
    pause_deck(&a);
    assert(paused && !gain && !mt_Enable);
    now += 25;
    pause_deck(&a);
    assert(!paused && gain == 52 && mt_Enable && started == 25 && phase[0] == before);
    set_volume(&rp, 571, 210);
    assert(!gain);
    set_volume(&rp, 605, 210);
    assert(gain == 64);
    for (order = 0; order < 32; order++) {
        int left = phase[0], right = phase[1];
        animate(&a, 1);
        int dl = (phase[0] + 3600 - left) % 3600;
        int dr = (phase[1] + 3600 - right) % 3600;
        assert(dl >= 75 && dl <= 150 && dr >= 75 && dr <= 150);
        assert(old_fill[0] == order * 15 / 31);
        assert(old_fill[1] == 15 - old_fill[0]);
        if (order == 0) assert(dl > dr);
        if (order == 31) assert(dl < dr);
    }
    assert(old_fill[0] == 15 && old_fill[1] == 0);
    /* Full supply reel: no repeated frame, including the wrap at 360 degrees. */
    order = 0;
    phase[0] = phase[1] = 0;
    for (int i = 1; i <= 120; ++i) {
        deck_tick(&a);
        assert(phase[1] == (i * 30) % 3600);
        assert(phase[0] == (i * 60) % 3600);
    }
    g_player_active = 0;
    redraw(&a);
    assert(!meter[0] && !meter[1]);
    deck_click(&a, 364, 193);
    assert(played == 1 && selected == 0);
    deck_click(&a, 317, 193);
    assert(selected == 2);
    deck_click(&a, 510, 193);
    assert(selected == 0);
    g_archive_queue_count = 3;
    g_archive_queue_pos = 3;
    deck_click(&a, 510, 193);
    assert(selected == 0 && g_archive_queue_pos == 1 && !radio_requests);
    deck_click(&a, 96, 226);
    assert(radio_mode && !g_player_active && !radio_requests);
    deck_click(&a, 365, 193);
    assert(radio_requests == 1);
    deck_click(&a, 29, 226);
    deck_click(&a, 365, 193);
    assert(!radio_mode && g_player_active && radio_requests == 1);
    micros = 700000;
    deck_click(&a, 160, 226);
    assert(a.autoplay && !strcmp(a.status, "Autoplay on"));
    now += 3;
    micros--;
    expire_notice(&a);
    assert(!strcmp(a.status, "Autoplay on"));
    micros++;
    expire_notice(&a);
    assert(!strcmp(a.status, a.title));
    deck_click(&a, 160, 226);
    now += 2;
    deck_click(&a, 160, 226);
    now++;
    expire_notice(&a);
    assert(!strcmp(a.status, "Autoplay on"));
    deck_click(&a, 160, 226);
    assert(!strcmp(a.status, "Autoplay off"));
    set_status(&a, "New message");
    now += 4;
    expire_notice(&a);
    assert(!strcmp(a.status, "New message"));
    show_notice(&a, "Saved current MOD", 5);
    now += 5;
    micros--;
    expire_notice(&a);
    assert(!strcmp(a.status, "Saved current MOD"));
    micros++;
    expire_notice(&a);
    assert(!strcmp(a.status, a.title));
    show_notice(&a, "Saved current MOD", 5);
    pause_deck(&a);
    now += 6;
    expire_notice(&a);
    assert(!strcmp(a.status, "Paused"));
    puts("Deck host checks passed");
}
