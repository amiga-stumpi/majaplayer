/* Private deck renderer, 640 x 256 PAL hires. All blitter sources are in Chip RAM. */
extern UBYTE panel[], details[], reels[], tape_masks[], composite[];
extern ULONG maja_order(void);
extern void maja_volume(LONG value);
extern volatile UBYTE mt_Enable;

static struct BitMap face, result, logo, light, shine, both;
static int radio_mode, paused, volume = 52;
static int phase[2] = {0, 0}, old_fill[2] = {-1, -1}, meter[2];
static ULONG started, pause_time;
static char current_file[SAVE_NAME_SIZE];
static struct AppState *deck_app;

static ULONG seconds_now(void) {
    ULONG sec, micro;
    CurrentTime(&sec, &micro);
    return sec;
}
static void deck_start(void) {
    paused = 0;
    started = seconds_now();
    maja_volume(volume);
}
static void deck_init(void) {
    InitBitMap(&face, 2, 640, 256);
    face.Planes[0] = panel;
    face.Planes[1] = panel + 20480;
    InitBitMap(&result, 1, 224, 112);
    result.Planes[0] = composite;
    InitBitMap(&logo, 1, 64, 32);
    InitBitMap(&light, 1, 224, 112);
    light.Planes[0] = details + 120 * 258;
    InitBitMap(&shine, 1, 224, 112);
    shine.Planes[0] = composite + 3136;
    InitBitMap(&both, 2, 224, 112);
    both.Planes[0] = composite;
    both.Planes[1] = composite + 3136;
}
static void restore(struct RastPort *rp, int x, int y, int w, int h) {
    BltBitMapRastPort(&face, x, y, rp, x, y, w, h, 0xc0);
}
static void paint(struct RastPort *rp, int pen, int x, int y, int w, int h) {
    SetAPen(rp, pen);
    RectFill(rp, x, y, x + w - 1, y + h - 1);
}
static void display_text(struct RastPort *rp, int x, int y, int pen, const char *s, int limit) {
    int n = str_len(s);
    SetDrMd(rp, JAM2);
    SetAPen(rp, pen);
    SetBPen(rp, 1);
    Move(rp, x, y);
    Text(rp, (STRPTR)s, n > limit ? limit : n);
}
static void digits(char *p, ULONG n, int count) {
    while (count) {
        p[--count] = '0' + n % 10;
        n /= 10;
    }
}
static ULONG last_sec, last_pos;
static int draw_time(struct RastPort *rp, int force) {
    char counter[] = "0000", clock[] = "00:00   POS 000/000";
    ULONG sec = g_player_active ? ((paused ? pause_time : seconds_now()) - started) : 0;
    ULONG pos = g_player_active ? maja_order() + 1 : 0;
    if (!force && sec == last_sec && pos == last_pos)
        return 0;
    last_sec = sec;
    last_pos = pos;
    digits(counter, sec, 4);
    digits(clock, sec / 60, 2);
    digits(clock + 3, sec % 60, 2);
    digits(clock + 12, pos, 3);
    digits(clock + 16, g_player_active ? g_mod_header[950] : 0, 3);
    display_text(rp, 304, 129, 2, counter, 4);
    display_text(rp, 444, 246, 3, clock, 19);
    return 1;
}
static ULONG notice_duration;
static ULONG notice_sec, notice_usec;

static void set_status(struct AppState *app, const char *status)
{
    notice_duration = 0;
    str_copy(app->status, STATUS_SIZE, status);
}

static void draw_status(struct AppState *app) {
    struct RastPort *rp = deck_port(app);
    paint(rp, 1, 32, 237, 407, 13);
    display_text(rp, 38, 246, 3, radio_mode ? "RADIO |" : "LOCAL |", 7);
    display_text(rp, 103, 246, 3, app->status, 41);
    draw_time(rp, 1);
    present(30,236,580,15);
    present(291,121,59,12);
}
/* Dither the area outside the pack radius but inside the flange.
   Only rebuild when the order crosses a fill boundary. */
static void pack_mask(UBYTE *mask, int fill) {
    int y, x, r = 52 + fill * 3;
    WaitBlit();
    memset(mask, 255, 3136);
    for (y = 7; y <= 105; y++) {
        int dy = (y - 56) * 2, inner = 0, outer = 0;
        while (outer * outer + dy * dy < 98 * 98)
            outer++;
        while (inner * inner + dy * dy < r * r)
            inner++;
        for (x = inner; x < outer; x++) {
            int a = 112 + x, b = 111 - x;
            if ((x + y) & 1) {
                mask[y * 28 + a / 8] &= ~(128 >> (a & 7));
                mask[y * 28 + b / 8] &= ~(128 >> (b & 7));
            }
        }
    }
}
/* With outer guides both reels turn clockwise. Side 1 feeds side 0. */
static void spin(struct RastPort *rp, int side, int fill, int elapsed_ms) {
    /* Tenths of a degree. 75..150 degrees/s gives exactly one or two
       3-degree frames per 40 ms tick at the two ends of the tape. */
    phase[side] += (30 - fill) * (elapsed_ms / 20);
    if (phase[side] >= 3600)
        phase[side] -= 3600;
    int index = phase[side] / 30;
    UBYTE *mask = tape_masks + side * 3136;
    if (old_fill[side] != fill) {
        pack_mask(mask, fill);
        old_fill[side] = fill;
    }
    /* Frames can live in Fast RAM. Combine the copy and mask in one
       CPU pass, waiting for the previous reel's final blit first. */
    const ULONG *src = (const ULONG *)(reels + (index % 40) * 3136);
    const ULONG *pack = (const ULONG *)mask;
    ULONG *dst = (ULONG *)composite;
    WaitBlit();
    for (int i = 0; i < 3136 / 4; ++i)
        dst[i] = src[i] & pack[i];
    /* Each logo has a two-byte position followed by a word-aligned mask. */
    UBYTE *stamp = details + 258 * index;
    logo.Planes[0] = stamp + 2;
    BltBitMap(&logo, 0, 0, &result, stamp[0], stamp[1], 64, 32, 0xe0, 1, 0);
    BltBitMap(&light, 0, 0, &shine, 0, 0, 224, 112, 0xc0, 1, 0);
    BltBitMap(&result, 0, 0, &shine, 0, 0, 224, 112, 0x20, 1, 0);
    /* Leave the static panel corners intact. The shared frame was cut from
       the left reel and includes its tape, not the right guide path. */
    static const WORD strips[][3] = {
        /* top, height, horizontal inset */
        {0, 12, 48}, {12, 14, 22}, {26, 61, 0}, {87, 14, 22}, {101, 11, 48}
    };
    for (int i = 0; i < 5; ++i) {
        int y = strips[i][0], h = strips[i][1], x = strips[i][2];
        BltBitMapRastPort(&both, x, y, rp, 68 + 280 * side + x, 23 + y,
                          224 - 2 * x, h, 0xc0);
    }
}
static void update_deck(struct AppState *app, int elapsed_ms) {
    int moving = elapsed_ms != 0;
    struct RastPort *rp = deck_port(app);
    ULONG levels = 0;
    int side, fill = 0;
    if (g_player_active) {
        int length = g_mod_header[950];
        if (length > 1)
            fill = maja_order() * 15 / (length - 1);
        if (fill > 15)
            fill = 15;
    }
    if (g_player_active && !paused)
        levels = maja_levels();
    for (side = 0; side < 2; side++) {
        int x = 83 + 129 * side;
        int target = side ? (levels & 65535) : (levels >> 16);
        int dx;
        if (target > 86)
            target = 86;
        spin(rp, side, side ? 15 - fill : fill, elapsed_ms);
        if (moving)
            present(68 + 280 * side, 23, 224, 112);
        if (moving && target == meter[side])
            continue;
        if (!moving || target > meter[side])
            meter[side] = target;
        else
            meter[side] = (meter[side] + target) / 2;
        dx = meter[side] - 43;
        restore(rp, x - 46, 188, 93, 27);
        SetAPen(rp, 1);
        Move(rp, x, 214);
        Draw(rp, x + dx, 189 + dx * dx / 448);
        Move(rp, x + 1, 214);
        Draw(rp, x + dx + 1, 189 + dx * dx / 448);
        if(moving)present(x-46,188,93,27);
    }
    if (moving && draw_time(rp, 0)) {
        present(291,121,59,12);
        present(444,237,154,13);
    }
}
/* Intuition ticks in dialogs and when timer.device is unavailable. */
static void animate(struct AppState *app, int moving) {
    update_deck(app, moving ? 100 : 0);
}
static void deck_tick(struct AppState *app) {
    update_deck(app, 40);
}
static const WORD knob[][2] = {{-17, 9},   {-21, 6},  {-24, 2}, {-24, -1}, {-22, -5}, {-19, -8},
                               {-13, -10}, {-7, -12}, {0, -12}, {7, -12},  {13, -10}, {19, -8},
                               {22, -5},   {24, -1},  {24, 2},  {21, 6},   {17, 9}};
static void draw_knob(struct RastPort *rp) {
    int n = (volume + 2) / 4, i;
    restore(rp, 556, 185, 65, 33);
    SetAPen(rp, 1);
    for (i = -2; i <= 2; i++) {
        Move(rp, 588 + i, 201);
        Draw(rp, 588 + i + knob[n][0], 201 + knob[n][1]);
    }
}
static void set_volume(struct RastPort *rp, int x, int y) {
    int i, best = 100000;
    for (i = 0; i < 17; i++) {
        int dx = x - 588 - knob[i][0], dy = y - 201 - knob[i][1];
        int dist = dx * dx + 4 * dy * dy;
        if (dist < best) {
            best = dist;
            volume = i * 4;
        }
    }
    if (g_player_active && !paused)
        maja_volume(volume);
    draw_knob(rp);
    present(556,185,65,33);
}
static void redraw(struct AppState *app) {
    int i, active = g_player_active ? (paused ? 2 : 1) : 3;
    struct RastPort *rp = deck_port(app);
    paint(rp, radio_mode ? 0 : 3, 23, 223, 10, 4);
    paint(rp, radio_mode ? 3 : 0, 83, 223, 10, 4);
    paint(rp, app->autoplay ? 3 : 0, 144, 223, 10, 4);
    paint(rp, app->loop ? 3 : 0, 226, 223, 10, 4);
    for (i = 0; i < 5; i++)
        paint(rp, i == active ? 3 : 0, 308 + 48 * i, 178, 19, 2);
    draw_knob(rp);
    animate(app, 0);
    draw_status(app);
    present(4,11,632,242);
}
static void show_notice(struct AppState *app, const char *text, ULONG seconds)
{
    set_status(app, text);
    CurrentTime(&notice_sec, &notice_usec);
    notice_duration = seconds;
}

static void toggle_autoplay(struct AppState *app)
{
    app->autoplay = !app->autoplay;
    if (app->autoplay)
        app->loop = 0;
    const char *text = app->autoplay ? "Autoplay on" : "Autoplay off";
    if (g_player_active && !paused)
        show_notice(app, text, 3);
    else
        set_status(app, text);
    redraw(app);
}

static void expire_notice(struct AppState *app)
{
    ULONG sec, usec;
    if (!notice_duration)
        return;
    CurrentTime(&sec, &usec);
    sec -= notice_sec;
    if (sec < notice_duration || (sec == notice_duration && usec < notice_usec))
        return;
    /* Any intervening status (including Stop or Pause) cancels the notice. */
    set_status(app, app->title);
    draw_status(app);
}

static void pause_deck(struct AppState *app) {
    if (!g_player_active)
        return;
    if (paused) {
        started += seconds_now() - pause_time;
        maja_volume(volume);
        mt_Enable = 255;
        paused = 0;
        set_status(app, app->title);
    } else {
        mt_Enable = 0;
        maja_volume(0);
        pause_time = seconds_now();
        paused = 1;
        set_status(app, "Paused");
    }
    redraw(app);
}
