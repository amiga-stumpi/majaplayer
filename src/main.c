#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <devices/timer.h>
#include <clib/alib_protos.h>
#include <intuition/intuition.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <string.h>

#include "amitcp13/bsdsocket.h"

#define MAJA_WINDOW_TITLE "AkaiPlay v0.25-dev"
#define MAJA_INFO_VERSION "v0.25-dev"
#define MAJA_VERSION "AkaiPlay v0.25-dev by Marcel Jaehne (c)2026"
#define MAJA_API_URL "http://mods.c64.social/api/random.php"
#define MAJA_STATIC_RANDOM_URL "http://mods.c64.social/api/random.txt"
#define MAJA_LIST_URL "http://mods.c64.social/api/list.txt"
#define MAJA_TEMP_FILE "RAM:AkaiPlay.mod"
#define MAJA_ARCHIVE_DIR "mods"
#define MAJA_ARCHIVE_PREFIX "mods/"
#define MAJA_CONFIG_FILE "AkaiPlay.conf"
#define MAJA_CONFIG_BUF_SIZE 512

#define GUI_MIN_W 336
#define GUI_MIN_H 112
#define API_BUF_SIZE 2048
#define LIST_LINE_SIZE 384
#define HTTP_BUF_SIZE 2048
#define TITLE_SIZE 96
#define URL_SIZE 256
#define STATUS_SIZE 96
#define SAVE_NAME_SIZE 128
#define SAVE_FILENAME_MAX 31
#define SAVE_BASENAME_MAX (SAVE_FILENAME_MAX - 4)
#define ARCHIVE_MAX_FILES 64
#define ARCHIVE_VISIBLE_ROWS 10
#define ARCHIVE_MIN_W 300
#define ARCHIVE_MIN_H 150
#define MEMORY_RESERVE_BYTES 65536UL
#define PTH_SAMPLE_OFFSET 20
#define PTH_SAMPLE_SIZE 30
#define PTH_SAMPLE_NAME_SIZE 22
#define PTH_SAMPLE_COUNT 31
#define PTH_ORDERLIST 952
#define PTH_SIZEOF 1084
#define PATTERN_SIZE 1024

#ifndef AKAIPLAY_DEBUG
#define AKAIPLAY_DEBUG 0
#endif

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
static struct Library *SocketBase;

struct ButtonRect {
    WORD x;
    WORD y;
    WORD w;
    WORD h;
    const char *label;
};

struct GuiPens {
    UBYTE bg;
    UBYTE fg;
    UBYTE border;
    UBYTE highlight;
};

static void gui_get_pens(struct Window *win, struct GuiPens *pens)
{
    pens->bg = win ? win->DetailPen : 0;
    pens->fg = win ? win->BlockPen : 1;
    if (pens->fg == pens->bg)
        pens->fg = pens->bg ? 0 : 1;
    pens->border = pens->fg;
    pens->highlight = pens->fg;
}

static void gui_set_text(struct Window *win)
{
    struct GuiPens pens;

    gui_get_pens(win, &pens);
    SetAPen(win->RPort, pens.fg);
    SetBPen(win->RPort, pens.bg);
    SetDrMd(win->RPort, JAM1);
}

static void gui_clear_rect(struct Window *win, WORD x1, WORD y1, WORD x2, WORD y2)
{
    struct GuiPens pens;

    gui_get_pens(win, &pens);
    SetAPen(win->RPort, pens.bg);
    RectFill(win->RPort, x1, y1, x2, y2);
    gui_set_text(win);
}


struct AppState {
    struct Window *win;
    char title[TITLE_SIZE];
    char url[URL_SIZE];
    char status[STATUS_SIZE];
    ULONG mod_size;
    int have_mod;
    int autoplay;
    int loop;
};

struct AppConfig {
    WORD main_x;
    WORD main_y;
    WORD wb_width;
    WORD main_w;
    WORD main_h;
    WORD archive_x;
    WORD archive_y;
    WORD archive_w;
    WORD archive_h;
    WORD modinfo_x;
    WORD modinfo_y;
    WORD modinfo_w;
    WORD modinfo_h;
    int autoplay;
    int loop;
    int archive_all;
    int archive_random;
};

static struct Amitcp13BsdSockAddrIn g_addr;
static struct Amitcp13BsdFdSet g_rfds;
static struct Amitcp13BsdFdSet g_wfds;
static struct Amitcp13BsdTimeVal g_timeout;
static ULONG g_wait_signals;

struct TimerState {
    struct MsgPort *port;
    struct timerequest *req;
    ULONG sigmask;
    int device_open;
    int pending;
};


extern LONG maja_pt_install(void);
extern void maja_pt_start(APTR module, APTR samples);
extern void maja_pt_stop(void);
extern volatile UBYTE mt_SongEnd;
static LONG g_one;
static int g_so_error;
static int g_so_error_len;
static char g_http_host[80];
static char g_http_path[256];
static char g_http_dummy_path[16];
static char g_http_req[384];
static char g_http_buf[HTTP_BUF_SIZE];
static char g_api_buf[API_BUF_SIZE];
static char g_list_line[LIST_LINE_SIZE];
static char g_selected_line[LIST_LINE_SIZE];
static char g_file_buf[1024];
static char g_save_name[SAVE_NAME_SIZE];
static char g_archive_names[ARCHIVE_MAX_FILES][SAVE_NAME_SIZE];
static char g_archive_queue[ARCHIVE_MAX_FILES][SAVE_NAME_SIZE];
static struct FileInfoBlock g_archive_fib;
static int g_archive_queue_count;
static int g_archive_queue_pos;
static UBYTE g_mod_header[PTH_SIZEOF];
static int g_mod_header_valid;
static char g_last_error[STATUS_SIZE];
static APTR g_mod_mem;
static APTR g_sample_mem;
static ULONG g_mod_size;
static ULONG g_sample_size;
static int g_player_active;
static struct FileInfoBlock g_fib;
static ULONG g_rand_state;
static struct AppConfig g_config;
static char g_config_buf[MAJA_CONFIG_BUF_SIZE];

static int play_archive_file(struct AppState *app, const char *filename);
static int archive_queue_pending(void);
static int archive_queue_play_next(struct AppState *app);
static void archive_queue_clear(void);
static void do_modinfo(struct AppState *app);

static int call_socket(struct Library *base, int domain, int type, int protocol)
{
    register int d0 __asm("d0") = domain;
    register int d1 __asm("d1") = type;
    register int d2 __asm("d2") = protocol;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-30:W)"
        : "+r" (d0), "+r" (d1), "+r" (d2)
        : "r" (a6)
        : "a0", "a1", "cc", "memory");
    return d0;
}

static int call_connect(struct Library *base, int fd,
                        const struct Amitcp13BsdSockAddr *addr, int addrlen)
{
    register int d0 __asm("d0") = fd;
    register const struct Amitcp13BsdSockAddr *a0 __asm("a0") = addr;
    register int d1 __asm("d1") = addrlen;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-54:W)"
        : "+r" (d0), "+r" (a0), "+r" (d1)
        : "r" (a6)
        : "a1", "cc", "memory");
    return d0;
}

static int call_send(struct Library *base, int fd, const void *buf, int len, int flags)
{
    register int d0 __asm("d0") = fd;
    register const void *a0 __asm("a0") = buf;
    register int d1 __asm("d1") = len;
    register int d2 __asm("d2") = flags;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-66:W)"
        : "+r" (d0), "+r" (a0), "+r" (d1), "+r" (d2)
        : "r" (a6)
        : "a1", "cc", "memory");
    return d0;
}

static int call_recv(struct Library *base, int fd, void *buf, int len, int flags)
{
    register int d0 __asm("d0") = fd;
    register void *a0 __asm("a0") = buf;
    register int d1 __asm("d1") = len;
    register int d2 __asm("d2") = flags;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-78:W)"
        : "+r" (d0), "+r" (a0), "+r" (d1), "+r" (d2)
        : "r" (a6)
        : "a1", "cc", "memory");
    return d0;
}

static int call_getsockopt(struct Library *base, int fd, int level, int optname,
                           void *optval, int *optlen)
{
    register int d0 __asm("d0") = fd;
    register int d1 __asm("d1") = level;
    register int d2 __asm("d2") = optname;
    register void *a0 __asm("a0") = optval;
    register int *a1 __asm("a1") = optlen;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-96:W)"
        : "+r" (d0), "+r" (d1), "+r" (d2), "+r" (a0), "+r" (a1)
        : "r" (a6)
        : "cc", "memory");
    return d0;
}

static int call_ioctl(struct Library *base, int fd, ULONG request, void *argp)
{
    register int d0 __asm("d0") = fd;
    register ULONG d1 __asm("d1") = request;
    register void *a0 __asm("a0") = argp;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-114:W)"
        : "+r" (d0), "+r" (d1), "+r" (a0)
        : "r" (a6)
        : "a1", "cc", "memory");
    return d0;
}

static int call_close_socket(struct Library *base, int fd)
{
    register int d0 __asm("d0") = fd;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-120:W)"
        : "+r" (d0)
        : "r" (a6)
        : "d1", "a0", "a1", "cc", "memory");
    return d0;
}

static int call_waitselect(struct Library *base, int nfds,
                           struct Amitcp13BsdFdSet *readfds,
                           struct Amitcp13BsdFdSet *writefds,
                           const struct Amitcp13BsdTimeVal *timeout)
{
    register int d0 __asm("d0") = nfds;
    register ULONG *d1 __asm("d1") = &g_wait_signals;
    register struct Amitcp13BsdFdSet *a0 __asm("a0") = readfds;
    register struct Amitcp13BsdFdSet *a1 __asm("a1") = writefds;
    register struct Amitcp13BsdFdSet *a2 __asm("a2") = 0;
    register const struct Amitcp13BsdTimeVal *a3 __asm("a3") = timeout;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-126:W)"
        : "+r" (d0), "+r" (d1), "+r" (a0), "+r" (a1), "+r" (a2), "+r" (a3)
        : "r" (a6)
        : "cc", "memory");
    return d0;
}

static int call_errno(struct Library *base)
{
    register int d0 __asm("d0");
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr a6@(-162:W)"
        : "=r" (d0)
        : "r" (a6)
        : "d1", "a0", "a1", "cc", "memory");
    return d0;
}

static struct hostent *call_gethostbyname(struct Library *base, const char *name)
{
    register const char *a0 __asm("a0") = name;
    register struct Library *a6 __asm("a6") = base;
    register struct hostent *d0 __asm("d0");

    __asm volatile ("jsr a6@(-210:W)"
        : "=r" (d0), "+r" (a0)
        : "r" (a6)
        : "d1", "a1", "cc", "memory");
    return d0;
}

static int streq_prefix(const char *s, const char *prefix)
{
    while (*prefix) {
        if (*s++ != *prefix++)
            return 0;
    }
    return 1;
}

static int str_len(const char *s)
{
    int n = 0;
    while (s && s[n])
        ++n;
    return n;
}

static void str_copy(char *dst, int dst_size, const char *src)
{
    int i = 0;
    if (!dst || dst_size <= 0)
        return;
    if (src) {
        while (src[i] && i < dst_size - 1) {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = 0;
}

static void debug_write(const char *text)
{
#if AKAIPLAY_DEBUG
    BPTR fh;
    if (!text)
        return;
    fh = Open((STRPTR)"RAM:AkaiPlay_debug.log", MODE_READWRITE);
    if (!fh)
        fh = Open((STRPTR)"RAM:AkaiPlay_debug.log", MODE_NEWFILE);
    if (!fh)
        return;
    Seek(fh, 0, OFFSET_END);
    Write(fh, (APTR)text, str_len(text));
    Write(fh, (APTR)"\n", 1);
    Close(fh);
#else
    (void)text;
#endif
}

static void debug_reset(void)
{
#if AKAIPLAY_DEBUG
    BPTR fh;
    fh = Open((STRPTR)"RAM:AkaiPlay_debug.log", MODE_NEWFILE);
    if (fh) {
        Write(fh, (APTR)"AkaiPlay debug start\n", sizeof("AkaiPlay debug start\n") - 1);
        Close(fh);
    }
#endif
}

static void debug_i(const char *prefix, int value)
{
#if AKAIPLAY_DEBUG
    char num[16];
    char line[96];
    int pos = 0;
    int i;
    int neg;
    ULONG v;

    if (!prefix)
        prefix = "";
    while (*prefix && pos < (int)sizeof(line) - 1)
        line[pos++] = *prefix++;
    neg = value < 0;
    v = neg ? (ULONG)(-value) : (ULONG)value;
    i = sizeof(num) - 1;
    num[i] = 0;
    do {
        --i;
        num[i] = (char)('0' + (v % 10UL));
        v /= 10UL;
    } while (v && i > 0);
    if (neg && i > 0)
        num[--i] = '-';
    while (num[i] && pos < (int)sizeof(line) - 1)
        line[pos++] = num[i++];
    line[pos] = 0;
    debug_write(line);
#else
    (void)prefix;
    (void)value;
#endif
}

static void set_last_error(const char *status)
{
    str_copy(g_last_error, STATUS_SIZE, status);
    debug_write(status);
}

#include "vu.h"
#include "workbench.h"
#include "deck.h"
static void do_archive(struct AppState *app);
static void local_step(struct AppState *app, int direction);

static ULONG parse_ulong_value(const char *s)
{
    ULONG value = 0;

    if (!s)
        return 0;
    while (*s >= '0' && *s <= '9') {
        value = value * 10UL + (ULONG)(*s - '0');
        ++s;
    }
    return value;
}

static void append_number(char *dst, int dst_size, ULONG value)
{
    char tmp[12];
    int i = 0;
    int pos;

    pos = str_len(dst);
    do {
        tmp[i++] = (char)('0' + (value % 10UL));
        value /= 10UL;
    } while (value && i < (int)sizeof(tmp));
    while (i > 0 && pos < dst_size - 1)
        dst[pos++] = tmp[--i];
    dst[pos] = 0;
}

static void build_memory_status(char *dst, int dst_size)
{
    ULONG fast_k = AvailMem(MEMF_FAST) / 1024UL;
    ULONG chip_k = AvailMem(MEMF_CHIP) / 1024UL;

    str_copy(dst, dst_size, "Ready Fast ");
    append_number(dst, dst_size, fast_k);
    str_copy(dst + str_len(dst), dst_size - str_len(dst), "K Chip ");
    append_number(dst, dst_size, chip_k);
    str_copy(dst + str_len(dst), dst_size - str_len(dst), "K");
}

static int value_in_range(ULONG value, ULONG min_value, ULONG max_value)
{
    return value >= min_value && value <= max_value;
}

static void config_defaults(void)
{
    g_config.main_x = 24;
    g_config.main_y = 24;
    g_config.wb_width = 0;
    g_config.main_w = 360;
    g_config.main_h = 116;
    g_config.archive_x = 0;
    g_config.archive_y = 0;
    g_config.archive_w = ARCHIVE_MIN_W;
    g_config.archive_h = 190;
    g_config.modinfo_x = 0;
    g_config.modinfo_y = 0;
    g_config.modinfo_w = 300;
    g_config.modinfo_h = 190;
    g_config.autoplay = 0;
    g_config.loop = 0;
    g_config.archive_all = 0;
    g_config.archive_random = 0;
}

static int key_equals(const char *line, const char *key)
{
    while (*key) {
        if (*line++ != *key++)
            return 0;
    }
    return *line == '=';
}

static void config_set_value(const char *line)
{
    const char *value;
    ULONG n;

    value = line;
    while (*value && *value != '=')
        ++value;
    if (*value == '=')
        ++value;
    n = parse_ulong_value(value);

    if (key_equals(line, "main_x") && value_in_range(n, 0, 1000))
        g_config.main_x = (WORD)n;
    else if (key_equals(line, "main_y") && value_in_range(n, 0, 1000))
        g_config.main_y = (WORD)n;
    else if (key_equals(line, "wb_width") && value_in_range(n, GX_W / 2, 32767))
        g_config.wb_width = (WORD)n;
    else if (key_equals(line, "main_w") && value_in_range(n, GUI_MIN_W, 1000))
        g_config.main_w = (WORD)n;
    else if (key_equals(line, "main_h") && value_in_range(n, GUI_MIN_H, 1000))
        g_config.main_h = (WORD)n;
    else if (key_equals(line, "archive_x") && value_in_range(n, 0, 1000))
        g_config.archive_x = (WORD)n;
    else if (key_equals(line, "archive_y") && value_in_range(n, 0, 1000))
        g_config.archive_y = (WORD)n;
    else if (key_equals(line, "archive_w") && value_in_range(n, ARCHIVE_MIN_W, 1000))
        g_config.archive_w = (WORD)n;
    else if (key_equals(line, "archive_h") && value_in_range(n, ARCHIVE_MIN_H, 1000))
        g_config.archive_h = (WORD)n;
    else if (key_equals(line, "modinfo_x") && value_in_range(n, 0, 1000))
        g_config.modinfo_x = (WORD)n;
    else if (key_equals(line, "modinfo_y") && value_in_range(n, 0, 1000))
        g_config.modinfo_y = (WORD)n;
    else if (key_equals(line, "modinfo_w") && value_in_range(n, 220, 1000))
        g_config.modinfo_w = (WORD)n;
    else if (key_equals(line, "modinfo_h") && value_in_range(n, 90, 1000))
        g_config.modinfo_h = (WORD)n;
    else if (key_equals(line, "autoplay"))
        g_config.autoplay = n ? 1 : 0;
    else if (key_equals(line, "loop"))
        g_config.loop = n ? 1 : 0;
    else if (key_equals(line, "archive_all"))
        g_config.archive_all = n ? 1 : 0;
    else if (key_equals(line, "archive_random"))
        g_config.archive_random = n ? 1 : 0;
}

static void config_parse_buffer(LONG len)
{
    LONG i;
    int pos = 0;
    char line[80];

    for (i = 0; i < len; ++i) {
        char c = g_config_buf[i];
        if (c == '\r')
            continue;
        if (c == '\n') {
            line[pos] = 0;
            if (pos > 0 && line[0] != '#')
                config_set_value(line);
            pos = 0;
        } else if (pos < (int)sizeof(line) - 1) {
            line[pos++] = c;
        }
    }
    if (pos > 0) {
        line[pos] = 0;
        if (line[0] != '#')
            config_set_value(line);
    }
    if (g_config.loop)
        g_config.autoplay = 0;
}

static void load_config(void)
{
    BPTR fh;
    LONG len;

    config_defaults();
    fh = Open((STRPTR)MAJA_CONFIG_FILE, MODE_OLDFILE);
    /* Import the old preferences only until AkaiPlay has saved its own. */
    if (!fh)
        fh = Open((STRPTR)"MajaPlayer.conf", MODE_OLDFILE);
    if (!fh)
        return;
    len = Read(fh, g_config_buf, sizeof(g_config_buf));
    Close(fh);
    if (len > 0)
        config_parse_buffer(len);
}

static void config_write_line(BPTR fh, const char *key, ULONG value)
{
    char line[40];

    str_copy(line, sizeof(line), key);
    str_copy(line + str_len(line), sizeof(line) - str_len(line), "=");
    append_number(line, sizeof(line), value);
    str_copy(line + str_len(line), sizeof(line) - str_len(line), "\n");
    Write(fh, (APTR)line, str_len(line));
}

static void save_config(void)
{
    BPTR fh;

    fh = Open((STRPTR)MAJA_CONFIG_FILE, MODE_NEWFILE);
    if (!fh)
        return;
    Write(fh, (APTR)"# AkaiPlay configuration\n", sizeof("# AkaiPlay configuration\n") - 1);
    config_write_line(fh, "main_x", (ULONG)g_config.main_x);
    config_write_line(fh, "main_y", (ULONG)g_config.main_y);
    if (g_config.wb_width)
        config_write_line(fh, "wb_width", (ULONG)g_config.wb_width);
    config_write_line(fh, "main_w", (ULONG)g_config.main_w);
    config_write_line(fh, "main_h", (ULONG)g_config.main_h);
    config_write_line(fh, "archive_x", (ULONG)g_config.archive_x);
    config_write_line(fh, "archive_y", (ULONG)g_config.archive_y);
    config_write_line(fh, "archive_w", (ULONG)g_config.archive_w);
    config_write_line(fh, "archive_h", (ULONG)g_config.archive_h);
    config_write_line(fh, "modinfo_x", (ULONG)g_config.modinfo_x);
    config_write_line(fh, "modinfo_y", (ULONG)g_config.modinfo_y);
    config_write_line(fh, "modinfo_w", (ULONG)g_config.modinfo_w);
    config_write_line(fh, "modinfo_h", (ULONG)g_config.modinfo_h);
    config_write_line(fh, "autoplay", (ULONG)g_config.autoplay);
    config_write_line(fh, "loop", (ULONG)g_config.loop);
    config_write_line(fh, "archive_all", (ULONG)g_config.archive_all);
    config_write_line(fh, "archive_random", (ULONG)g_config.archive_random);
    Close(fh);
}

static void update_main_config(const struct AppState *app)
{
    if (!app || !app->win)
        return;
    if (active_display.wb)
        g_config.wb_width = active_display.wb->map.w;
    if (active_display.wb || !supports_wb()) {
        g_config.main_x = app->win->LeftEdge;
        g_config.main_y = app->win->TopEdge;
        g_config.main_w = app->win->Width;
        g_config.main_h = app->win->Height;
    }
    g_config.autoplay = app->autoplay ? 1 : 0;
    g_config.loop = app->loop ? 1 : 0;
}

static int module_size_allowed(ULONG size)
{
    ULONG public_avail;

    if (size == 0)
        return 1;
    public_avail = AvailMem(MEMF_PUBLIC);
    if (public_avail <= MEMORY_RESERVE_BYTES)
        return 0;
    /* RAM: download plus split player allocation coexist briefly. */
    if (size > (public_avail - MEMORY_RESERVE_BYTES) / 2UL)
        return 0;
    return 1;
}

static int parse_http_url(const char *url, char *host, int host_size,
                          char *path, int path_size, UWORD *port)
{
    const char *p;
    int i;

    if (!streq_prefix(url, "http://"))
        return 0;
    p = url + 7;
    i = 0;
    while (*p && *p != '/' && *p != ':' && i < host_size - 1)
        host[i++] = *p++;
    host[i] = 0;
    if (host[0] == 0)
        return 0;
    *port = 80;
    if (*p == ':') {
        ULONG value = 0;
        ++p;
        if (*p < '0' || *p > '9')
            return 0;
        while (*p >= '0' && *p <= '9') {
            value = value * 10 + (ULONG)(*p - '0');
            if (value > 65535UL)
                return 0;
            ++p;
        }
        if (value == 0)
            return 0;
        *port = (UWORD)value;
    }
    if (*p == 0)
        str_copy(path, path_size, "/");
    else
        str_copy(path, path_size, p);
    return 1;
}

static int send_all(struct Library *base, int fd, const char *buf, int len)
{
    int pos = 0;
    int sent;
    int err;

    while (pos < len) {
        sent = call_send(base, fd, buf + pos, len - pos, 0);
        if (sent > 0) {
            pos += sent;
            continue;
        }
        err = call_errno(base);
        if (err == AMITCP13_EWOULDBLOCK || err == AMITCP13_EAGAIN) {
            AMITCP13_BSD_FD_ZERO(&g_wfds);
            AMITCP13_BSD_FD_SET(fd, &g_wfds);
            g_timeout.tv_sec = 2;
            g_timeout.tv_usec = 0;
            g_wait_signals = 0;
            if (call_waitselect(base, fd + 1, 0, &g_wfds, &g_timeout) > 0)
                continue;
        }
        return 0;
    }
    return 1;
}

static int wait_for_connect(struct Library *base, int fd)
{
    int r;

    AMITCP13_BSD_FD_ZERO(&g_wfds);
    AMITCP13_BSD_FD_SET(fd, &g_wfds);
    g_timeout.tv_sec = 20;
    g_timeout.tv_usec = 0;
    g_wait_signals = 0;
    r = call_waitselect(base, fd + 1, 0, &g_wfds, &g_timeout);
    debug_i("Connect WaitSelect ret=", r);
    if (r <= 0)
        return 0;
    if (!AMITCP13_BSD_FD_ISSET(fd, &g_wfds))
        return 0;
    g_so_error = -1;
    g_so_error_len = sizeof(g_so_error);
    if (call_getsockopt(base, fd, AMITCP13_SOL_SOCKET, AMITCP13_SO_ERROR,
                        &g_so_error, &g_so_error_len) < 0) {
        debug_i("SO_ERROR getsockopt errno=", call_errno(base));
        set_last_error("Connect check failed");
        return 0;
    }
    debug_i("SO_ERROR value=", g_so_error);
    if (g_so_error == 0)
        return 1;
    if (g_so_error == AMITCP13_ECONNREFUSED)
        set_last_error("Connect refused");
    else if (g_so_error == AMITCP13_ETIMEDOUT)
        set_last_error("Connect timeout");
    else
        set_last_error("Connect error");
    return 0;
}

static int open_http_socket(const char *url, char *path, int path_size)
{
    UWORD port;
    struct hostent *he;
    int fd;

    if (!SocketBase) {
        set_last_error("bsdsocket missing");
        return -1;
    }
    debug_write("HTTP parse URL");
    if (!parse_http_url(url, g_http_host, sizeof(g_http_host), path, path_size, &port)) {
        set_last_error("Bad URL");
        return -1;
    }
    debug_write("DNS start");
    he = call_gethostbyname(SocketBase, g_http_host);
    if (!he || !he->h_addr_list || !he->h_addr_list[0]) {
        debug_i("DNS errno=", call_errno(SocketBase));
        set_last_error("DNS failed");
        return -1;
    }
    debug_write("DNS ok");
    fd = call_socket(SocketBase, AMITCP13_AF_INET, AMITCP13_SOCK_STREAM, AMITCP13_IPPROTO_TCP);
    debug_i("Socket fd=", fd);
    if (fd < 0) {
        debug_i("Socket errno=", call_errno(SocketBase));
        set_last_error("Socket failed");
        return -1;
    }
    g_one = 1;
    debug_i("Ioctl ret=", call_ioctl(SocketBase, fd, AMITCP13_FIONBIO, &g_one));
    memset(&g_addr, 0, sizeof(g_addr));
    g_addr.sin_len = sizeof(g_addr);
    g_addr.sin_family = AMITCP13_AF_INET;
    g_addr.sin_port = port;
    g_addr.sin_addr.s_addr = *(ULONG *)he->h_addr_list[0];
    debug_write("Connect start");
    if (call_connect(SocketBase, fd, (const struct Amitcp13BsdSockAddr *)&g_addr, sizeof(g_addr)) < 0) {
        int err = call_errno(SocketBase);
        debug_i("Connect errno=", err);
        if (err != AMITCP13_EINPROGRESS && err != AMITCP13_EALREADY) {
            call_close_socket(SocketBase, fd);
            set_last_error("Connect failed");
            return -1;
        }
        if (!wait_for_connect(SocketBase, fd)) {
            call_close_socket(SocketBase, fd);
            if (!g_last_error[0])
                set_last_error("Connect timeout");
            return -1;
        }
    }
    debug_write("Connect ok");
    return fd;
}

static int send_http_get(int fd, const char *host_path_url, const char *path)
{
    UWORD port;
    int pos = 0;

    if (!parse_http_url(host_path_url, g_http_host, sizeof(g_http_host), g_http_dummy_path, sizeof(g_http_dummy_path), &port))
        return 0;
    pos = 0;
#define ADDTXT(t) do { const char *q = (t); while (*q && pos < (int)sizeof(g_http_req) - 1) g_http_req[pos++] = *q++; } while (0)
    ADDTXT("GET ");
    ADDTXT(path);
    ADDTXT(" HTTP/1.0\r\nHost: ");
    ADDTXT(g_http_host);
    ADDTXT("\r\nConnection: close\r\n\r\n");
#undef ADDTXT
    g_http_req[pos] = 0;
    debug_i("HTTP request bytes=", pos);
    return send_all(SocketBase, fd, g_http_req, pos);
}

static int find_header_end(char *buf, int len)
{
    int i;
    for (i = 0; i + 3 < len; ++i) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n')
            return i + 4;
    }
    for (i = 0; i + 1 < len; ++i) {
        if (buf[i] == '\n' && buf[i + 1] == '\n')
            return i + 2;
    }
    return -1;
}

static int recv_wait(int fd, char *buf, int len)
{
    int r;
    int err;

    AMITCP13_BSD_FD_ZERO(&g_rfds);
    AMITCP13_BSD_FD_SET(fd, &g_rfds);
    g_timeout.tv_sec = 20;
    g_timeout.tv_usec = 0;
    g_wait_signals = 0;
    r = call_waitselect(SocketBase, fd + 1, &g_rfds, 0, &g_timeout);
    debug_i("Recv WaitSelect ret=", r);
    if (r <= 0)
        return r;
    if (!AMITCP13_BSD_FD_ISSET(fd, &g_rfds))
        return 0;
    r = call_recv(SocketBase, fd, buf, len, 0);
    debug_i("Recv ret=", r);
    if (r < 0) {
        err = call_errno(SocketBase);
        debug_i("Recv errno=", err);
        if (err == AMITCP13_EWOULDBLOCK || err == AMITCP13_EAGAIN)
            return 0;
    }
    return r;
}

static int http_get_small(const char *url, char *out, int out_size)
{
    int fd;
    int used = 0;
    int header_done = 0;
    int r;
    int off;
    int copy;

    fd = open_http_socket(url, g_http_path, sizeof(g_http_path));
    if (fd < 0)
        return 0;
    if (!send_http_get(fd, url, g_http_path)) {
        set_last_error("HTTP send failed");
        call_close_socket(SocketBase, fd);
        return 0;
    }
    while (used < out_size - 1) {
        r = recv_wait(fd, g_http_buf, sizeof(g_http_buf));
        if (r <= 0)
            break;
        off = 0;
        if (!header_done) {
            off = find_header_end(g_http_buf, r);
            if (off < 0)
                continue;
            header_done = 1;
        }
        copy = r - off;
        if (copy > out_size - 1 - used)
            copy = out_size - 1 - used;
        if (copy > 0) {
            memcpy(out + used, g_http_buf + off, copy);
            used += copy;
        }
    }
    out[used] = 0;
    debug_i("HTTP body bytes=", used);
    call_close_socket(SocketBase, fd);
    if (used <= 0) {
        set_last_error("HTTP no data");
        return 0;
    }
    return 1;
}

static void set_download_status(struct AppState *app, ULONG done, ULONG total)
{
    static ULONG last_download_spin;
    char line[STATUS_SIZE];

    str_copy(line, sizeof(line), "Downloading... ");
    append_number(line, sizeof(line), done / 1024UL);
    str_copy(line + str_len(line), sizeof(line) - str_len(line), "kB/");
    if (total)
        append_number(line, sizeof(line), (total + 1023UL) / 1024UL);
    else
        append_number(line, sizeof(line), 0);
    str_copy(line + str_len(line), sizeof(line) - str_len(line), "kB");
    set_status(app, line);
    draw_status(app);
    if (g_player_active && !paused && seconds_now() != last_download_spin) {
        last_download_spin = seconds_now();
        animate(app, 1);
    }
}

static int http_download_file(struct AppState *app, const char *url, const char *filename, ULONG total_size)
{
    BPTR fh;
    int fd;
    int header_done = 0;
    int r;
    int off;
    LONG body_bytes;
    ULONG downloaded = 0;
    ULONG shown_k = 0xffffffffUL;

    set_download_status(app, 0, total_size);
    fd = open_http_socket(url, g_http_path, sizeof(g_http_path));
    if (fd < 0)
        return 0;
    if (!send_http_get(fd, url, g_http_path)) {
        call_close_socket(SocketBase, fd);
        return 0;
    }
    fh = Open((STRPTR)filename, MODE_NEWFILE);
    if (!fh) {
        call_close_socket(SocketBase, fd);
        return 0;
    }
    while (1) {
        r = recv_wait(fd, g_http_buf, sizeof(g_http_buf));
        if (r == 0)
            break;
        if (r < 0) {
            Close(fh);
            call_close_socket(SocketBase, fd);
            return 0;
        }
        off = 0;
        if (!header_done) {
            off = find_header_end(g_http_buf, r);
            if (off < 0)
                continue;
            header_done = 1;
        }
        body_bytes = r - off;
        if (body_bytes > 0) {
            if (Write(fh, g_http_buf + off, body_bytes) != body_bytes) {
                Close(fh);
                call_close_socket(SocketBase, fd);
                return 0;
            }
            downloaded += (ULONG)body_bytes;
            if (downloaded / 1024UL != shown_k ||
                (total_size && downloaded >= total_size)) {
                shown_k = downloaded / 1024UL;
                set_download_status(app, downloaded, total_size);
            }
        }
    }
    Close(fh);
    call_close_socket(SocketBase, fd);
    return header_done;
}

static const char *field_value(char *body, const char *field)
{
    char *p = body;
    int flen = str_len(field);

    while (*p) {
        if (streq_prefix(p, field) && p[flen] == '=')
            return p + flen + 1;
        while (*p && *p != '\n')
            ++p;
        if (*p == '\n')
            ++p;
    }
    return 0;
}

static void copy_line(char *dst, int dst_size, const char *src)
{
    int i = 0;
    while (src && src[i] && src[i] != '\r' && src[i] != '\n' && i < dst_size - 1) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}

static ULONG next_random(void)
{
    struct DateStamp ds;

    if (!g_rand_state) {
        DateStamp(&ds);
        g_rand_state = ((ULONG)ds.ds_Days << 16) ^
                       ((ULONG)ds.ds_Minute << 4) ^
                       (ULONG)ds.ds_Tick ^
                       (ULONG)(APTR)&ds;
        if (!g_rand_state)
            g_rand_state = 0x13572468UL;
    }
    g_rand_state = g_rand_state * 1103515245UL + 12345UL;
    return g_rand_state;
}

static int parse_list_line(char *line, char *title, int title_size, char *url, int url_size, ULONG *size_out)
{
    char *p;
    char *size_src;
    char *path;
    char *title_src;
    int pos;

    if (!line || line[0] == '#' || line[0] == 0)
        return 0;
    p = line;
    while (*p && *p != '|')
        ++p;
    if (*p != '|')
        return 0;
    ++p;
    size_src = p;
    while (*p && *p != '|')
        ++p;
    if (*p != '|')
        return 0;
    *p++ = 0;
    if (size_out)
        *size_out = parse_ulong_value(size_src);
    path = p;
    while (*p && *p != '|')
        ++p;
    if (*p != '|')
        return 0;
    *p++ = 0;
    title_src = p;
    copy_line(title, title_size, title_src);
    if (title[0] == 0)
        str_copy(title, title_size, "Unknown MOD");

    pos = 0;
#define ADDURL(t) do { const char *q = (t); while (*q && pos < url_size - 1) url[pos++] = *q++; } while (0)
    if (streq_prefix(path, "http://"))
        ADDURL(path);
    else {
        ADDURL("http://mods.c64.social");
        ADDURL(path);
    }
#undef ADDURL
    url[pos] = 0;
    return url[0] != 0;
}

static int consider_list_line(char *line, ULONG *count)
{
    char tmp[LIST_LINE_SIZE];
    char title[TITLE_SIZE];
    char url[URL_SIZE];

    str_copy(tmp, sizeof(tmp), line);
    if (!parse_list_line(tmp, title, sizeof(title), url, sizeof(url), 0))
        return 0;
    ++(*count);
    if ((next_random() % *count) == 0)
        str_copy(g_selected_line, sizeof(g_selected_line), line);
    return 1;
}

static int fetch_random_mod_from_list(struct AppState *app)
{
    int fd;
    int header_done = 0;
    int r;
    int off;
    int i;
    int line_pos = 0;
    ULONG count = 0;

    g_selected_line[0] = 0;
    debug_write("LIST fetch start");
    fd = open_http_socket(MAJA_LIST_URL, g_http_path, sizeof(g_http_path));
    if (fd < 0)
        return 0;
    if (!send_http_get(fd, MAJA_LIST_URL, g_http_path)) {
        set_last_error("LIST send failed");
        call_close_socket(SocketBase, fd);
        return 0;
    }
    while (1) {
        r = recv_wait(fd, g_http_buf, sizeof(g_http_buf));
        if (r == 0)
            break;
        if (r < 0) {
            call_close_socket(SocketBase, fd);
            set_last_error("LIST recv failed");
            return 0;
        }
        off = 0;
        if (!header_done) {
            off = find_header_end(g_http_buf, r);
            if (off < 0)
                continue;
            header_done = 1;
        }
        for (i = off; i < r; ++i) {
            char c = g_http_buf[i];
            if (c == '\r')
                continue;
            if (c == '\n') {
                g_list_line[line_pos] = 0;
                consider_list_line(g_list_line, &count);
                line_pos = 0;
            } else if (line_pos < LIST_LINE_SIZE - 1) {
                g_list_line[line_pos++] = c;
            }
        }
    }
    if (line_pos > 0) {
        g_list_line[line_pos] = 0;
        consider_list_line(g_list_line, &count);
    }
    call_close_socket(SocketBase, fd);
    debug_i("LIST entries=", (int)count);
    if (!header_done || count == 0 || !g_selected_line[0]) {
        set_last_error("LIST empty");
        return 0;
    }
    if (!parse_list_line(g_selected_line, app->title, TITLE_SIZE, app->url, URL_SIZE, &app->mod_size)) {
        set_last_error("LIST parse failed");
        return 0;
    }
    debug_write("LIST selected");
    return 1;
}

static int parse_random_api_response(struct AppState *app)
{
    const char *title;
    const char *size;
    const char *url;

    if (!streq_prefix(g_api_buf, "OK")) {
        set_status(app, "API returned error");
        return 0;
    }
    title = field_value(g_api_buf, "TITLE");
    size = field_value(g_api_buf, "SIZE");
    app->mod_size = parse_ulong_value(size);
    url = field_value(g_api_buf, "URL");
    if (!url) {
        set_status(app, "API has no URL");
        return 0;
    }
    copy_line(app->url, URL_SIZE, url);
    if (title)
        copy_line(app->title, TITLE_SIZE, title);
    else
        str_copy(app->title, TITLE_SIZE, "Unknown MOD");
    return 1;
}

static int fetch_random_mod_info(struct AppState *app)
{
    debug_write("random.php fetch start");
    if (http_get_small(MAJA_API_URL, g_api_buf, sizeof(g_api_buf))) {
        if (parse_random_api_response(app))
            return 1;
    }

    debug_write("random.php failed, fallback list.txt");
    if (fetch_random_mod_from_list(app))
        return 1;

    debug_write("LIST failed, fallback random.txt");
    if (!http_get_small(MAJA_STATIC_RANDOM_URL, g_api_buf, sizeof(g_api_buf))) {
        set_status(app, g_last_error[0] ? g_last_error : "API failed");
        return 0;
    }
    return parse_random_api_response(app);
}

static int copy_file(const char *src, const char *dst)
{
    BPTR in;
    BPTR out;
    LONG r;

    in = Open((STRPTR)src, MODE_OLDFILE);
    if (!in)
        return 0;
    out = Open((STRPTR)dst, MODE_NEWFILE);
    if (!out) {
        Close(in);
        return 0;
    }
    while ((r = Read(in, g_file_buf, sizeof(g_file_buf))) > 0) {
        if (Write(out, g_file_buf, r) != r) {
            Close(out);
            Close(in);
            return 0;
        }
    }
    Close(out);
    Close(in);
    return r == 0;
}

static void free_loaded_mod(void)
{
    if (g_mod_mem) {
        FreeMem(g_mod_mem, g_mod_size);
        g_mod_mem = 0;
        g_mod_size = 0;
    }
    if (g_sample_mem) {
        FreeMem(g_sample_mem, g_sample_size);
        g_sample_mem = 0;
        g_sample_size = 0;
    }
}

static void stop_player(void)
{
    if (g_player_active) {
        maja_pt_stop();
        g_player_active = 0;
    }
    paused = 0;
    free_loaded_mod();
}

static LONG file_size(const char *filename)
{
    BPTR lock;
    LONG size = -1;

    lock = Lock((STRPTR)filename, ACCESS_READ);
    if (!lock)
        return -1;
    if (Examine(lock, &g_fib))
        size = g_fib.fib_Size;
    UnLock(lock);
    return size;
}

static int load_mod_for_player(const char *filename)
{
    BPTR fh;
    LONG size;
    LONG got;
    UBYTE *h;
    int i;
    UBYTE max_pattern = 0;
    ULONG header_pattern_size;
    ULONG sample_size;

    stop_player();
    g_mod_header_valid = 0;
    size = file_size(filename);
    if (size <= PTH_SIZEOF)
        return 0;

    fh = Open((STRPTR)filename, MODE_OLDFILE);
    if (!fh)
        return 0;
    got = Read(fh, g_mod_header, PTH_SIZEOF);
    if (got != PTH_SIZEOF) {
        Close(fh);
        return 0;
    }

    if (!g_mod_header[950] || g_mod_header[950] > 128 ||
        (memcmp(g_mod_header + 1080, "M.K.", 4) && memcmp(g_mod_header + 1080, "M!K!", 4) &&
         memcmp(g_mod_header + 1080, "4CHN", 4) && memcmp(g_mod_header + 1080, "FLT4", 4))) {
        Close(fh);
        return 0;
    }
    for (i = 0; i < 128; ++i) {
        if (g_mod_header[PTH_ORDERLIST + i] > max_pattern)
            max_pattern = g_mod_header[PTH_ORDERLIST + i];
    }
    header_pattern_size = (ULONG)PTH_SIZEOF + ((ULONG)max_pattern + 1UL) * (ULONG)PATTERN_SIZE;
    if (header_pattern_size >= (ULONG)size) {
        Close(fh);
        return 0;
    }
    sample_size = (ULONG)size - header_pattern_size;
    {
        ULONG required = 0;
        for (i = 0; i < 31; i++) {
            const UBYTE *h = g_mod_header + 20 + 30 * i;
            ULONG words = h[22] * 256UL + h[23], offset = h[26] * 256UL + h[27],
                  loop = h[28] * 256UL + h[29];
            if (h[25] > 64 || (loop > 1 && offset + loop > words)) {
                Close(fh);
                return 0;
            }
            required += words * 2;
        }
        if (required > sample_size) {
            Close(fh);
            return 0;
        }
    }

    if (AvailMem(MEMF_PUBLIC) <= header_pattern_size + MEMORY_RESERVE_BYTES) {
        Close(fh);
        return 0;
    }
    if (AvailMem(MEMF_CHIP) <= sample_size + MEMORY_RESERVE_BYTES / 2UL) {
        Close(fh);
        return 0;
    }

    g_mod_mem = AllocMem(header_pattern_size, MEMF_FAST);
    if (!g_mod_mem)
        g_mod_mem = AllocMem(header_pattern_size, MEMF_PUBLIC);
    if (!g_mod_mem) {
        Close(fh);
        return 0;
    }
    g_mod_size = header_pattern_size;
    g_sample_mem = AllocMem(sample_size, MEMF_CHIP);
    if (!g_sample_mem) {
        Close(fh);
        free_loaded_mod();
        return 0;
    }
    g_sample_size = sample_size;

    h = (UBYTE *)g_mod_mem;
    for (i = 0; i < PTH_SIZEOF; ++i)
        h[i] = g_mod_header[i];
    got = Read(fh, h + PTH_SIZEOF, header_pattern_size - PTH_SIZEOF);
    if (got != (LONG)(header_pattern_size - PTH_SIZEOF)) {
        Close(fh);
        free_loaded_mod();
        return 0;
    }
    got = Read(fh, g_sample_mem, sample_size);
    Close(fh);
    if (got != (LONG)sample_size) {
        free_loaded_mod();
        return 0;
    }
    g_mod_header_valid = 1;
    return 1;
}

static int launch_player(void)
{
    if (!g_mod_mem)
        return 0;
    if (!maja_pt_install())
        return 0;
    vu_reset(g_sample_mem, g_sample_size);
    maja_pt_start(g_mod_mem, g_sample_mem);
    g_player_active = 1;
    deck_start();
    return 1;
}

static int restart_player_from_beginning(void)
{
    if (!g_mod_mem)
        return 0;
    maja_pt_stop();
    g_player_active = 0;
    if (!maja_pt_install())
        return 0;
    mt_SongEnd = 0;
    vu_reset(g_sample_mem, g_sample_size);
    maja_pt_start(g_mod_mem, g_sample_mem);
    g_player_active = 1;
    deck_start();
    return 1;
}

static void draw_button(struct Window *win, const struct ButtonRect *b)
{
    struct RastPort *rp = win->RPort;
    struct GuiPens pens;

    gui_get_pens(win, &pens);
    SetAPen(rp, pens.bg);
    RectFill(rp, b->x + 1, b->y + 1, b->x + b->w - 1, b->y + b->h - 1);
    SetAPen(rp, pens.border);
    SetBPen(rp, pens.bg);
    SetDrMd(rp, JAM1);
    Move(rp, b->x, b->y);
    Draw(rp, b->x + b->w, b->y);
    Draw(rp, b->x + b->w, b->y + b->h);
    Draw(rp, b->x, b->y + b->h);
    Draw(rp, b->x, b->y);
    Move(rp, b->x + 8, b->y + 12);
    Text(rp, (STRPTR)b->label, str_len(b->label));
}

static void draw_button_pressed(struct Window *win, const struct ButtonRect *b)
{
    struct RastPort *rp = win->RPort;
    struct GuiPens pens;

    gui_get_pens(win, &pens);
    SetAPen(rp, pens.highlight);
    RectFill(rp, b->x + 1, b->y + 1, b->x + b->w - 1, b->y + b->h - 1);
    SetAPen(rp, pens.bg);
    SetBPen(rp, pens.highlight);
    SetDrMd(rp, JAM1);
    Move(rp, b->x + 8, b->y + 12);
    Text(rp, (STRPTR)b->label, str_len(b->label));
    gui_set_text(win);
}

static void flash_button(struct Window *win, const struct ButtonRect *b)
{
    draw_button_pressed(win, b);
    Delay(2);
    draw_button(win, b);
}

static void draw_checkbox(struct Window *win, const struct ButtonRect *b, int checked)
{
    struct RastPort *rp = win->RPort;

    gui_set_text(win);
    Move(rp, b->x, b->y);
    Draw(rp, b->x + b->w, b->y);
    Draw(rp, b->x + b->w, b->y + b->h);
    Draw(rp, b->x, b->y + b->h);
    Draw(rp, b->x, b->y);
    if (checked) {
        Move(rp, b->x + 2, b->y + 5);
        Draw(rp, b->x + 4, b->y + 8);
        Draw(rp, b->x + 8, b->y + 2);
    }
    Move(rp, b->x + b->w + 6, b->y + 9);
    Text(rp, (STRPTR)b->label, str_len(b->label));
}

static int hit(const struct ButtonRect *b, WORD x, WORD y)
{
    return x >= b->x && x <= b->x + b->w && y >= b->y && y <= b->y + b->h;
}

static int hit_checkbox(const struct ButtonRect *b, WORD x, WORD y)
{
    WORD label_w = (WORD)(str_len(b->label) * 8);
    return x >= b->x && x <= b->x + b->w + 8 + label_w &&
           y >= b->y && y <= b->y + b->h + 2;
}

static void do_play(struct AppState *app)
{
    if (!radio_mode)
        return;
    if (!SocketBase)
        SocketBase = OpenLibrary((STRPTR) "bsdsocket.library", 0);
    if (!SocketBase) {
        set_status(app, "Radio unavailable - check TCP/IP");
        redraw(app);
        return;
    }
    stop_player();
    archive_queue_clear();
    app->have_mod = 0;
    g_last_error[0] = 0;
    debug_reset();
    set_status(app, "Fetching random MOD...");
    redraw(app);
    if (!fetch_random_mod_info(app)) {
        redraw(app);
        return;
    }
    if (!module_size_allowed(app->mod_size)) {
        set_status(app, "MOD too large");
        redraw(app);
        return;
    }
    set_status(app, "Downloading MOD...");
    redraw(app);
    app->have_mod = 0;
    if (!http_download_file(app, app->url, MAJA_TEMP_FILE, app->mod_size)) {
        set_status(app, "Download failed");
        redraw(app);
        return;
    }
    set_status(app, "Loading MOD...");
    redraw(app);
    if (!load_mod_for_player(MAJA_TEMP_FILE)) {
        set_status(app, "MOD load failed");
        redraw(app);
        return;
    }
    if (!launch_player()) {
        free_loaded_mod();
        set_status(app, "Player init failed");
        redraw(app);
        return;
    }
    app->have_mod = 1;
    mt_SongEnd = 0;
    set_status(app, app->title);
    redraw(app);
}

static void do_stop(struct AppState *app)
{
    archive_queue_clear();
    stop_player();
    set_status(app, "Stopped");
    redraw(app);
}

static int timer_init(struct TimerState *timer)
{
    timer->port = 0;
    timer->req = 0;
    timer->sigmask = 0;
    timer->device_open = 0;
    timer->pending = 0;

    timer->port = CreatePort(0, 0);
    if (!timer->port)
        return 0;
    timer->req = (struct timerequest *)CreateExtIO(timer->port, sizeof(struct timerequest));
    if (!timer->req) {
        DeletePort(timer->port);
        timer->port = 0;
        return 0;
    }
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)timer->req, 0) != 0) {
        DeleteExtIO((struct IORequest *)timer->req);
        DeletePort(timer->port);
        timer->req = 0;
        timer->port = 0;
        return 0;
    }
    timer->device_open = 1;
    timer->sigmask = 1UL << timer->port->mp_SigBit;
    return 1;
}

static void timer_queue(struct TimerState *timer)
{
    if (!timer || !timer->device_open || timer->pending)
        return;
    timer->req->tr_node.io_Command = TR_ADDREQUEST;
    timer->req->tr_time.tv_secs = 0;
    timer->req->tr_time.tv_micro = 40000;
    SendIO((struct IORequest *)timer->req);
    timer->pending = 1;
}

static void timer_cleanup(struct TimerState *timer)
{
    if (!timer)
        return;
    if (timer->req) {
        if (timer->pending) {
            AbortIO((struct IORequest *)timer->req);
            WaitIO((struct IORequest *)timer->req);
            timer->pending = 0;
        }
        if (timer->device_open) {
            CloseDevice((struct IORequest *)timer->req);
            timer->device_open = 0;
        }
        DeleteExtIO((struct IORequest *)timer->req);
        timer->req = 0;
    }
    if (timer->port) {
        DeletePort(timer->port);
        timer->port = 0;
    }
    timer->sigmask = 0;
}

static void do_autoplay_next(struct AppState *app)
{
    char old_title[TITLE_SIZE];
    ULONG old_mod_size;

    str_copy(old_title, sizeof(old_title), app->title);
    old_mod_size = app->mod_size;

    if (!restart_player_from_beginning()) {
        stop_player();
        set_status(app, "Autoplay restart failed");
        draw_status(app);
        return;
    }

    g_last_error[0] = 0;
    set_status(app, "Fetching random MOD...");
    draw_status(app);
    if (!fetch_random_mod_info(app)) {
        str_copy(app->title, TITLE_SIZE, old_title);
        app->mod_size = old_mod_size;
        set_status(app, g_last_error[0] ? g_last_error : "API failed");
        draw_status(app);
        return;
    }
    if (!module_size_allowed(app->mod_size)) {
        str_copy(app->title, TITLE_SIZE, old_title);
        app->mod_size = old_mod_size;
        set_status(app, "MOD too large");
        draw_status(app);
        return;
    }
    app->have_mod = 0;
    if (!http_download_file(app, app->url, MAJA_TEMP_FILE, app->mod_size)) {
        str_copy(app->title, TITLE_SIZE, old_title);
        app->mod_size = old_mod_size;
        set_status(app, "Download failed");
        draw_status(app);
        return;
    }
    set_status(app, "Loading MOD...");
    draw_status(app);
    if (!load_mod_for_player(MAJA_TEMP_FILE)) {
        set_status(app, "MOD load failed");
        redraw(app);
        return;
    }
    if (!launch_player()) {
        free_loaded_mod();
        set_status(app, "Player init failed");
        redraw(app);
        return;
    }
    app->have_mod = 1;
    mt_SongEnd = 0;
    set_status(app, app->title);
    redraw(app);
}

static void check_playback_end(struct AppState *app)
{
    if (!g_player_active || paused || mt_SongEnd == 0)
        return;
    if (app->loop) {
        started = seconds_now();
        mt_SongEnd = 0;
        return;
    }
    if (!radio_mode && (archive_queue_pending() || app->autoplay)) {
        local_step(app, 1);
        return;
    }
    if (radio_mode && app->autoplay) {
        do_autoplay_next(app);
        return;
    }
    stop_player();
    set_status(app, "Finished");
    redraw(app);
}

static void toggle_loop(struct AppState *app)
{
    app->loop = !app->loop;
    if (app->loop) {
        app->autoplay = 0;
        mt_SongEnd = 0;
        set_status(app, "Loop on");
    } else {
        set_status(app, "Loop off");
    }
    redraw(app);
}

static int safe_filename_char(char c)
{
    if (c >= 'A' && c <= 'Z')
        return 1;
    if (c >= 'a' && c <= 'z')
        return 1;
    if (c >= '0' && c <= '9')
        return 1;
    return c == '_' || c == '-' || c == '.';
}

static void build_save_name(struct AppState *app)
{
    int i;
    int pos = 0;
    const char *src = app->title;

    if (!src || !src[0])
        src = "AkaiPlay_saved";
    for (i = 0; src[i] && pos < SAVE_BASENAME_MAX; ++i) {
        char c = src[i];
        if (c == ' ' || c == '/' || c == ':' || c == '\\')
            c = '_';
        if (!safe_filename_char(c))
            c = '_';
        if (c == '_' && pos > 0 && g_save_name[pos - 1] == '_')
            continue;
        g_save_name[pos++] = c;
    }
    while (pos > 0 && g_save_name[pos - 1] == '_')
        --pos;
    if (pos == 0) {
        str_copy(g_save_name, SAVE_NAME_SIZE, "AkaiPlay_saved.mod");
        return;
    }
    g_save_name[pos++] = '.';
    g_save_name[pos++] = 'm';
    g_save_name[pos++] = 'o';
    g_save_name[pos++] = 'd';
    g_save_name[pos] = 0;
}

static int ensure_archive_dir(void)
{
    BPTR lock;

    lock = Lock((STRPTR)MAJA_ARCHIVE_DIR, ACCESS_READ);
    if (lock) {
        UnLock(lock);
        return 1;
    }
    lock = CreateDir((STRPTR)MAJA_ARCHIVE_DIR);
    if (lock) {
        UnLock(lock);
        return 1;
    }
    return 0;
}

static void build_archive_path(char *dst, int dst_size, const char *filename)
{
    str_copy(dst, dst_size, MAJA_ARCHIVE_PREFIX);
    str_copy(dst + str_len(dst), dst_size - str_len(dst), filename);
}

static void do_save(struct AppState *app)
{
    char path[SAVE_NAME_SIZE + 16];

    if (!app->have_mod) {
        set_status(app, "No MOD loaded");
        redraw(app);
        return;
    }
    build_save_name(app);
    if (!ensure_archive_dir()) {
        set_status(app, "Save failed");
        redraw(app);
        return;
    }
    build_archive_path(path, sizeof(path), g_save_name);
    if (file_size(path) >= 0)
        set_status(app, "Already in archive");
    else if (copy_file(MAJA_TEMP_FILE, path))
        show_notice(app, "Saved current MOD", 5);
    else
        set_status(app, "Save failed");
    redraw(app);
}

static char ascii_lower(char c)
{
    if (c >= 'A' && c <= 'Z')
        return (char)(c + ('a' - 'A'));
    return c;
}

static int is_mod_filename(const char *name)
{
    int len = str_len(name);

    if (len < 5)
        return 0;
    if (ascii_lower(name[0]) == 'm' && ascii_lower(name[1]) == 'o' && ascii_lower(name[2]) == 'd' &&
        name[3] == '.')
        return 1;
    return name[len - 4] == '.' &&
           ascii_lower(name[len - 3]) == 'm' &&
           ascii_lower(name[len - 2]) == 'o' &&
           ascii_lower(name[len - 1]) == 'd';
}

static void title_from_filename(char *dst, int dst_size, const char *filename)
{
    int i = 0;
    int len = str_len(filename);
    int end = len;

    if (len > 4 && filename[len - 4] == '.' && is_mod_filename(filename))
        end = len - 4;
    while (filename && i < end && i < dst_size - 1) {
        dst[i] = filename[i];
        ++i;
    }
    dst[i] = 0;
    if (dst[0] == 0)
        str_copy(dst, dst_size, "Archived MOD");
}

static int archive_name_compare(const char *a, const char *b)
{
    char ca;
    char cb;

    while (*a || *b) {
        ca = ascii_lower(*a);
        cb = ascii_lower(*b);
        if (ca < cb)
            return -1;
        if (ca > cb)
            return 1;
        if (*a)
            ++a;
        if (*b)
            ++b;
    }
    return 0;
}

static void sort_archive_files(int count)
{
    int i;
    int j;
    char tmp[SAVE_NAME_SIZE];

    for (i = 0; i < count - 1; ++i) {
        for (j = i + 1; j < count; ++j) {
            if (archive_name_compare(g_archive_names[i], g_archive_names[j]) > 0) {
                str_copy(tmp, sizeof(tmp), g_archive_names[i]);
                str_copy(g_archive_names[i], SAVE_NAME_SIZE, g_archive_names[j]);
                str_copy(g_archive_names[j], SAVE_NAME_SIZE, tmp);
            }
        }
    }
}

static int scan_archive_files(void)
{
    BPTR lock;
    int count = 0;

    lock = Lock((STRPTR)MAJA_ARCHIVE_DIR, ACCESS_READ);
    if (!lock)
        return 0;
    if (!Examine(lock, &g_archive_fib)) {
        UnLock(lock);
        return 0;
    }
    while (count < ARCHIVE_MAX_FILES && ExNext(lock, &g_archive_fib)) {
        if (g_archive_fib.fib_DirEntryType < 0 && is_mod_filename((const char *)g_archive_fib.fib_FileName)) {
            str_copy(g_archive_names[count], SAVE_NAME_SIZE, (const char *)g_archive_fib.fib_FileName);
            ++count;
        }
    }
    UnLock(lock);
    sort_archive_files(count);
    return count;
}

/* Workbench dialog content starts below any size of system title bar. */
static WORD dialog_width(struct Window *win)
{
    return active_display.wb ? win->GZZWidth : win->Width;
}

static WORD dialog_height(struct Window *win)
{
    return active_display.wb ? win->GZZHeight : win->Height;
}

static int archive_visible_rows(struct Window *win)
{
    int rows;

    rows = ((int)dialog_height(win) - 88) / 10;
    if (rows < 3)
        rows = 3;
    if (rows > ARCHIVE_MAX_FILES)
        rows = ARCHIVE_MAX_FILES;
    return rows;
}

static int archive_clamp_top(int top, int count, int visible_rows)
{
    int max_top = count - visible_rows;

    if (max_top < 0)
        max_top = 0;
    if (top < 0)
        return 0;
    if (top > max_top)
        return max_top;
    return top;
}

static void layout_archive_controls(struct Window *win,
                                    struct ButtonRect *up,
                                    struct ButtonRect *down,
                                    struct ButtonRect *play,
                                    struct ButtonRect *del,
                                    struct ButtonRect *all_box,
                                    struct ButtonRect *random_box)
{
    WORD bottom_y = (WORD)(dialog_height(win) - 24);
    WORD check_y = (WORD)(dialog_height(win) - 62);

    up->x = (WORD)(dialog_width(win) - 36);
    up->y = 18;
    up->w = 28;
    up->h = 14;
    up->label = "Up";
    down->x = (WORD)(dialog_width(win) - 36);
    down->y = 38;
    down->w = 28;
    down->h = 14;
    down->label = "Dn";
    all_box->x = 8;
    all_box->y = check_y;
    all_box->w = 10;
    all_box->h = 10;
    all_box->label = "all";
    random_box->x = 74;
    random_box->y = check_y;
    random_box->w = 10;
    random_box->h = 10;
    random_box->label = "random";
    play->x = (WORD)(dialog_width(win) / 2 - 68);
    play->y = bottom_y;
    play->w = 56;
    play->h = 14;
    play->label = "Play";
    del->x = (WORD)(play->x + 72);
    del->y = bottom_y;
    del->w = 64;
    del->h = 14;
    del->label = "Delete";
}

static void draw_archive_window(struct Window *win, int count, int top, int selected,
                                const struct ButtonRect *up,
                                const struct ButtonRect *down,
                                const struct ButtonRect *play,
                                const struct ButtonRect *del,
                                const struct ButtonRect *all_box,
                                const struct ButtonRect *random_box,
                                int all_checked,
                                int random_checked)
{
    struct RastPort *rp = win->RPort;
    int i;
    int visible_rows = archive_visible_rows(win);
    int rows = count - top;
    int idx;
    char info[40];

    if (rows > visible_rows)
        rows = visible_rows;
    if (rows < 0)
        rows = 0;

    gui_clear_rect(win, 2, 10, dialog_width(win) - 3, dialog_height(win) - 3);

    Move(rp, 8, 22);
    if (count == 0) {
        Text(rp, (STRPTR)"No archived MODs", 16);
    } else {
        for (i = 0; i < rows; ++i) {
            idx = top + i;
            if (idx == selected) {
                struct GuiPens pens;
                gui_get_pens(win, &pens);
                SetAPen(rp, pens.highlight);
                RectFill(rp, 6, (WORD)(15 + i * 10), dialog_width(win) - 42, (WORD)(25 + i * 10));
                SetAPen(rp, pens.bg);
                SetBPen(rp, pens.highlight);
            } else {
                gui_set_text(win);
            }
            SetDrMd(rp, JAM1);
            Move(rp, 8, (WORD)(24 + i * 10));
            Text(rp, (STRPTR)g_archive_names[idx], str_len(g_archive_names[idx]));
        }
    }

    gui_set_text(win);
    draw_button(win, up);
    draw_button(win, down);
    draw_checkbox(win, all_box, all_checked);
    draw_checkbox(win, random_box, random_checked);
    draw_button(win, play);
    draw_button(win, del);

    Move(rp, 8, (WORD)(dialog_height(win) - 40));
    str_copy(info, sizeof(info), "Files ");
    append_number(info, sizeof(info), (ULONG)count);
    if (count > visible_rows) {
        str_copy(info + str_len(info), sizeof(info) - str_len(info), "  Scroll ");
        append_number(info, sizeof(info), (ULONG)(top + 1));
    }
    Text(rp, (STRPTR)info, str_len(info));
}

static void archive_queue_clear(void)
{
    g_archive_queue_count = 0;
    g_archive_queue_pos = 0;
}

static int archive_queue_pending(void)
{
    return g_archive_queue_pos < g_archive_queue_count;
}

static void archive_queue_shuffle(void)
{
    int i;
    int j;
    char tmp[SAVE_NAME_SIZE];

    for (i = g_archive_queue_count - 1; i > 0; --i) {
        j = (int)(next_random() % (ULONG)(i + 1));
        if (j != i) {
            str_copy(tmp, sizeof(tmp), g_archive_queue[i]);
            str_copy(g_archive_queue[i], SAVE_NAME_SIZE, g_archive_queue[j]);
            str_copy(g_archive_queue[j], SAVE_NAME_SIZE, tmp);
        }
    }
}

static void archive_queue_from_archive(int count, int random_order)
{
    int i;

    archive_queue_clear();
    if (count > ARCHIVE_MAX_FILES)
        count = ARCHIVE_MAX_FILES;
    for (i = 0; i < count; ++i)
        str_copy(g_archive_queue[i], SAVE_NAME_SIZE, g_archive_names[i]);
    g_archive_queue_count = count;
    g_archive_queue_pos = 0;
    if (random_order)
        archive_queue_shuffle();
}

static int archive_queue_play_next(struct AppState *app)
{
    char name[SAVE_NAME_SIZE];

    if (!archive_queue_pending())
        return 0;
    str_copy(name, sizeof(name), g_archive_queue[g_archive_queue_pos]);
    ++g_archive_queue_pos;
    if (!play_archive_file(app, name))
        return 0;
    return 1;
}

static int play_archive_file(struct AppState *app, const char *filename)
{
    char path[SAVE_NAME_SIZE + 16];

    radio_mode = 0;
    app->have_mod = 0;
    set_status(app, "Loading archive...");
    redraw(app);
    build_archive_path(path, sizeof(path), filename);
    if (!load_mod_for_player(path)) {
        set_status(app, "Archive load failed");
        redraw(app);
        return 0;
    }
    if (!launch_player()) {
        free_loaded_mod();
        set_status(app, "Player init failed");
        redraw(app);
        return 0;
    }
    mt_SongEnd = 0;
    app->have_mod = 0;
    title_from_filename(app->title, TITLE_SIZE, filename);
    str_copy(current_file, sizeof(current_file), filename);
    set_status(app, app->title);
    redraw(app);
    return 1;
}

static void draw_info_window(struct Window *win)
{
    struct RastPort *rp = win->RPort;
    struct ButtonRect ok;

    gui_clear_rect(win, 2, 10, dialog_width(win) - 3, dialog_height(win) - 3);
    Move(rp, 12, 24);
    Text(rp, (STRPTR) "AkaiPlay for Kick1.3", str_len("AkaiPlay for Kick1.3"));
    Move(rp, 12, 38);
    Text(rp, (STRPTR)"Version: ", str_len("Version: "));
    Text(rp, (STRPTR)MAJA_INFO_VERSION, str_len(MAJA_INFO_VERSION));
    Move(rp, 12, 52);
    Text(rp, (STRPTR)"by Marcel Jaehne", str_len("by Marcel Jaehne"));
    Move(rp, 12, 66);
    Text(rp, (STRPTR)"(c) 2026", str_len("(c) 2026"));
    Move(rp, 12, 84);
    Text(rp, (STRPTR)"If you want to buy me a coffe,", str_len("If you want to buy me a coffe,"));
    Move(rp, 12, 98);
    Text(rp, (STRPTR)"send me a buck to:", str_len("send me a buck to:"));
    Move(rp, 12, 112);
    Text(rp, (STRPTR)"https://paypal.me/mytubefree", str_len("https://paypal.me/mytubefree"));
    ok.x = 129;
    ok.y = 132;
    ok.w = 42;
    ok.h = 14;
    ok.label = "OK";
    draw_button(win, &ok);
}

static struct Window *open_dialog(struct NewWindow *nw)
{
    if (active_display.wb) {
        struct Screen *s = active_display.screen;
        nw->Type = PUBLICSCREEN;
        nw->Flags |= WFLG_GIMMEZEROZERO;
        nw->IDCMPFlags |= IDCMP_INTUITICKS;
        nw->DetailPen = active_display.wb->pen[0];
        nw->BlockPen = active_display.wb->pen[1];
        struct TagItem tags[] = {
            {WA_PubScreen, (ULONG)s}, {WA_AutoAdjust, TRUE},
            {WA_InnerWidth, nw->Width}, {WA_InnerHeight, nw->Height}, {TAG_DONE, 0}
        };
        struct Window *win = OpenWindowTagList(nw, tags);
        if (win) SetFont(win->RPort, active_display.wb->font);
        return win;
    }
    if (nw->Width > 640)
        nw->Width = 640;
    if (nw->Height > 256)
        nw->Height = 256;
    if (nw->LeftEdge + nw->Width > 640)
        nw->LeftEdge = 0;
    if (nw->TopEdge + nw->Height > 256)
        nw->TopEdge = 0;
    nw->IDCMPFlags |= IDCMP_INTUITICKS;
    return OpenWindow(nw);
}

static void do_info(struct AppState *app)
{
    struct NewWindow nw;
    struct Window *win;
    ULONG sigmask;
    int done = 0;
    struct ButtonRect ok;

    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = 0;
    nw.TopEdge = 0;
    nw.Width = 300;
    nw.Height = 160;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW;
    nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET |
               WFLG_SMART_REFRESH | WFLG_ACTIVATE;
    nw.Title = (UBYTE *)"Info";
    nw.Type = CUSTOMSCREEN;
    nw.Screen = active_display.screen;
    win = open_dialog(&nw);
    if (!win) {
        set_status(app, "Info window failed");
        redraw(app);
        return;
    }
    ok.x = 129;
    ok.y = 132;
    ok.w = 42;
    ok.h = 14;
    ok.label = "OK";
    draw_info_window(win);
    sigmask = 1UL << win->UserPort->mp_SigBit;

    while (!done) {
        struct IntuiMessage *msg;
        Wait(sigmask);
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)) != 0) {
            ULONG cls = msg->Class;
            WORD mx = msg->MouseX - (active_display.wb ? win->BorderLeft : 0);
            WORD my = msg->MouseY - (active_display.wb ? win->BorderTop : 0);
            UWORD code = msg->Code;
            ReplyMsg((struct Message *)msg);
            if (cls == IDCMP_INTUITICKS) {
                expire_notice(deck_app);
                if (g_player_active && !paused)
                    animate(deck_app, 1);
            } else if (cls == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (cls == IDCMP_REFRESHWINDOW) {
                BeginRefresh(win);
                draw_info_window(win);
                EndRefresh(win, TRUE);
            } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                if (hit(&ok, mx, my)) {
                    flash_button(win, &ok);
                    done = 1;
                }
            }
        }
    }
    CloseWindow(win);
}

static int modinfo_visible_rows(struct Window *win)
{
    int rows;

    rows = ((int)dialog_height(win) - 42) / 10;
    if (rows < 4)
        rows = 4;
    if (rows > PTH_SAMPLE_COUNT)
        rows = PTH_SAMPLE_COUNT;
    return rows;
}

static int modinfo_clamp_top(int top, int visible_rows)
{
    int max_top = PTH_SAMPLE_COUNT - visible_rows;

    if (max_top < 0)
        max_top = 0;
    if (top < 0)
        return 0;
    if (top > max_top)
        return max_top;
    return top;
}

static void sample_name(char *dst, int dst_size, int sample_index)
{
    int i;
    int end;
    int offset = PTH_SAMPLE_OFFSET + sample_index * PTH_SAMPLE_SIZE;

    for (i = 0; i < PTH_SAMPLE_NAME_SIZE && i < dst_size - 1; ++i)
        dst[i] = (char)g_mod_header[offset + i];
    dst[i] = 0;
    end = str_len(dst);
    while (end > 0 && (dst[end - 1] == ' ' || dst[end - 1] == 0)) {
        --end;
        dst[end] = 0;
    }
    if (dst[0] == 0)
        str_copy(dst, dst_size, "-");
}

static void draw_modinfo_window(struct Window *win, int top,
                                const struct ButtonRect *up,
                                const struct ButtonRect *down)
{
    struct RastPort *rp = win->RPort;
    int rows = modinfo_visible_rows(win);
    int i;
    int idx;
    char line[48];
    char name[24];

    gui_clear_rect(win, 2, 10, dialog_width(win) - 3, dialog_height(win) - 3);

    Move(rp, 8, 22);
    Text(rp, (STRPTR)"No  Sample", str_len("No  Sample"));
    for (i = 0; i < rows; ++i) {
        idx = top + i;
        if (idx >= PTH_SAMPLE_COUNT)
            break;
        sample_name(name, sizeof(name), idx);
        line[0] = (char)('0' + ((idx + 1) / 10));
        line[1] = (char)('0' + ((idx + 1) % 10));
        line[2] = ' ';
        line[3] = ' ';
        line[4] = 0;
        str_copy(line + 4, sizeof(line) - 4, name);
        Move(rp, 8, (WORD)(36 + i * 10));
        Text(rp, (STRPTR)line, str_len(line));
    }
    draw_button(win, up);
    draw_button(win, down);
}

static void do_modinfo(struct AppState *app)
{
    struct NewWindow nw;
    struct Window *win;
    ULONG sigmask;
    int done = 0;
    int top = 0;
    struct ButtonRect up;
    struct ButtonRect down;

    if (!g_mod_header_valid) {
        set_status(app, "No MOD loaded");
        redraw(app);
        return;
    }

    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = g_config.modinfo_x;
    nw.TopEdge = g_config.modinfo_y;
    nw.Width = g_config.modinfo_w;
    nw.Height = g_config.modinfo_h;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW | IDCMP_NEWSIZE;
    nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET |
               WFLG_SIZEGADGET | WFLG_SMART_REFRESH | WFLG_ACTIVATE;
    nw.Title = (UBYTE *)"ModInfo";
    nw.MinWidth = 220;
    nw.MinHeight = 90;
    nw.MaxWidth = 1000;
    nw.MaxHeight = 1000;
    nw.Type = CUSTOMSCREEN;
    nw.Screen = active_display.screen;
    win = open_dialog(&nw);
    if (!win) {
        set_status(app, "ModInfo window failed");
        redraw(app);
        return;
    }
    up.x = (WORD)(dialog_width(win) - 36);
    up.y = 18;
    up.w = 28;
    up.h = 14;
    up.label = "Up";
    down.x = (WORD)(dialog_width(win) - 36);
    down.y = 38;
    down.w = 28;
    down.h = 14;
    down.label = "Dn";
    top = modinfo_clamp_top(top, modinfo_visible_rows(win));
    draw_modinfo_window(win, top, &up, &down);
    sigmask = 1UL << win->UserPort->mp_SigBit;

    while (!done) {
        struct IntuiMessage *msg;
        Wait(sigmask);
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)) != 0) {
            ULONG cls = msg->Class;
            WORD mx = msg->MouseX - (active_display.wb ? win->BorderLeft : 0);
            WORD my = msg->MouseY - (active_display.wb ? win->BorderTop : 0);
            UWORD code = msg->Code;
            ReplyMsg((struct Message *)msg);
            if (cls == IDCMP_INTUITICKS) {
                expire_notice(deck_app);
                if (g_player_active && !paused)
                    animate(deck_app, 1);
            } else if (cls == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (cls == IDCMP_REFRESHWINDOW) {
                BeginRefresh(win);
                up.x = (WORD)(dialog_width(win) - 36);
                down.x = up.x;
                top = modinfo_clamp_top(top, modinfo_visible_rows(win));
                draw_modinfo_window(win, top, &up, &down);
                EndRefresh(win, TRUE);
            } else if (cls == IDCMP_NEWSIZE) {
                up.x = (WORD)(dialog_width(win) - 36);
                down.x = up.x;
                top = modinfo_clamp_top(top, modinfo_visible_rows(win));
                draw_modinfo_window(win, top, &up, &down);
            } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                if (hit(&up, mx, my)) {
                    flash_button(win, &up);
                    top = modinfo_clamp_top(top - 1, modinfo_visible_rows(win));
                    draw_modinfo_window(win, top, &up, &down);
                } else if (hit(&down, mx, my)) {
                    flash_button(win, &down);
                    top = modinfo_clamp_top(top + 1, modinfo_visible_rows(win));
                    draw_modinfo_window(win, top, &up, &down);
                }
            }
        }
    }
    g_config.modinfo_x = win->LeftEdge;
    g_config.modinfo_y = win->TopEdge;
    g_config.modinfo_w = dialog_width(win);
    g_config.modinfo_h = dialog_height(win);
    save_config();
    CloseWindow(win);
}

static void draw_delete_confirm_window(struct Window *win, const char *filename,
                                       const struct ButtonRect *yes,
                                       const struct ButtonRect *cancel)
{
    struct RastPort *rp = win->RPort;
    char shown[SAVE_NAME_SIZE];

    gui_clear_rect(win, 2, 10, dialog_width(win) - 3, dialog_height(win) - 3);
    Move(rp, 12, 26);
    Text(rp, (STRPTR)"Delete selected MOD?", str_len("Delete selected MOD?"));
    str_copy(shown, sizeof(shown), filename);
    shown[31] = 0;
    Move(rp, 12, 44);
    Text(rp, (STRPTR)shown, str_len(shown));
    draw_button(win, yes);
    draw_button(win, cancel);
}

static int confirm_archive_delete(const char *filename)
{
    struct NewWindow nw;
    struct Window *win;
    ULONG sigmask;
    int done = 0;
    int confirmed = 0;
    struct ButtonRect yes;
    struct ButtonRect cancel;

    yes.x = 56;
    yes.y = 66;
    yes.w = 64;
    yes.h = 14;
    yes.label = "Delete";
    cancel.x = 146;
    cancel.y = 66;
    cancel.w = 64;
    cancel.h = 14;
    cancel.label = "Cancel";

    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = 0;
    nw.TopEdge = 0;
    nw.Width = 270;
    nw.Height = 92;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW;
    nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET |
               WFLG_SMART_REFRESH | WFLG_ACTIVATE;
    nw.Title = (UBYTE *)"Confirm Delete";
    nw.Type = CUSTOMSCREEN;
    nw.Screen = active_display.screen;
    win = open_dialog(&nw);
    if (!win)
        return 0;
    draw_delete_confirm_window(win, filename, &yes, &cancel);
    sigmask = 1UL << win->UserPort->mp_SigBit;

    while (!done) {
        struct IntuiMessage *msg;
        Wait(sigmask);
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)) != 0) {
            ULONG cls = msg->Class;
            WORD mx = msg->MouseX - (active_display.wb ? win->BorderLeft : 0);
            WORD my = msg->MouseY - (active_display.wb ? win->BorderTop : 0);
            UWORD code = msg->Code;
            ReplyMsg((struct Message *)msg);
            if (cls == IDCMP_INTUITICKS) {
                expire_notice(deck_app);
                if (g_player_active && !paused)
                    animate(deck_app, 1);
            } else if (cls == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (cls == IDCMP_REFRESHWINDOW) {
                BeginRefresh(win);
                draw_delete_confirm_window(win, filename, &yes, &cancel);
                EndRefresh(win, TRUE);
            } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                if (hit(&yes, mx, my)) {
                    flash_button(win, &yes);
                    confirmed = 1;
                    done = 1;
                } else if (hit(&cancel, mx, my)) {
                    flash_button(win, &cancel);
                    done = 1;
                }
            }
        }
    }
    CloseWindow(win);
    return confirmed;
}

static void do_archive(struct AppState *app)
{
    struct NewWindow nw;
    struct Window *win;
    ULONG sigmask;
    int done = 0;
    int count;
    int selected = -1;
    int top = 0;
    int row;
    int delete_failed = 0;
    int all_checked = g_config.archive_all;
    int random_checked = g_config.archive_random;
    int queue_started = 0;
    char selected_name[SAVE_NAME_SIZE];
    char delete_path[SAVE_NAME_SIZE + 16];
    struct ButtonRect up;
    struct ButtonRect down;
    struct ButtonRect play;
    struct ButtonRect del;
    struct ButtonRect all_box;
    struct ButtonRect random_box;

    selected_name[0] = 0;
    count = scan_archive_files();

    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = g_config.archive_x;
    nw.TopEdge = g_config.archive_y;
    nw.Width = g_config.archive_w;
    nw.Height = g_config.archive_h;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW | IDCMP_NEWSIZE;
    nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET |
               WFLG_SIZEGADGET | WFLG_SMART_REFRESH | WFLG_ACTIVATE;
    nw.Title = (UBYTE *)"Archive";
    nw.MinWidth = ARCHIVE_MIN_W;
    nw.MinHeight = ARCHIVE_MIN_H;
    nw.MaxWidth = 1000;
    nw.MaxHeight = 1000;
    nw.Type = CUSTOMSCREEN;
    nw.Screen = active_display.screen;
    win = open_dialog(&nw);
    if (!win) {
        set_status(app, "Archive window failed");
        redraw(app);
        return;
    }
    layout_archive_controls(win, &up, &down, &play, &del, &all_box, &random_box);
    top = archive_clamp_top(top, count, archive_visible_rows(win));
    draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
    sigmask = 1UL << win->UserPort->mp_SigBit;

    while (!done) {
        struct IntuiMessage *msg;
        Wait(sigmask);
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)) != 0) {
            ULONG cls = msg->Class;
            WORD mx = msg->MouseX - (active_display.wb ? win->BorderLeft : 0);
            WORD my = msg->MouseY - (active_display.wb ? win->BorderTop : 0);
            UWORD code = msg->Code;
            ReplyMsg((struct Message *)msg);
            if (cls == IDCMP_INTUITICKS) {
                expire_notice(deck_app);
                if (g_player_active && !paused)
                    animate(deck_app, 1);
            } else if (cls == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (cls == IDCMP_REFRESHWINDOW) {
                BeginRefresh(win);
                layout_archive_controls(win, &up, &down, &play, &del, &all_box, &random_box);
                top = archive_clamp_top(top, count, archive_visible_rows(win));
                draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                EndRefresh(win, TRUE);
            } else if (cls == IDCMP_NEWSIZE) {
                layout_archive_controls(win, &up, &down, &play, &del, &all_box, &random_box);
                top = archive_clamp_top(top, count, archive_visible_rows(win));
                draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
            } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                if (hit(&up, mx, my)) {
                    flash_button(win, &up);
                    top = archive_clamp_top(top - 1, count, archive_visible_rows(win));
                    draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                } else if (hit(&down, mx, my)) {
                    flash_button(win, &down);
                    top = archive_clamp_top(top + 1, count, archive_visible_rows(win));
                    draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                } else if (hit_checkbox(&all_box, mx, my)) {
                    all_checked = !all_checked;
                    draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                } else if (hit_checkbox(&random_box, mx, my)) {
                    random_checked = !random_checked;
                    draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                } else if (hit(&play, mx, my)) {
                    flash_button(win, &play);
                    if (count > 0 && all_checked) {
                        archive_queue_from_archive(count, random_checked);
                        queue_started = 1;
                        done = 1;
                    } else if (count > 0 && random_checked) {
                        selected = (int)(next_random() % (ULONG)count);
                        str_copy(selected_name, SAVE_NAME_SIZE, g_archive_names[selected]);
                        done = 1;
                    } else if (selected >= 0 && selected < count) {
                        str_copy(selected_name, SAVE_NAME_SIZE, g_archive_names[selected]);
                        done = 1;
                    }
                } else if (hit(&del, mx, my)) {
                    flash_button(win, &del);
                    if (selected >= 0 && selected < count &&
                        confirm_archive_delete(g_archive_names[selected])) {
                        build_archive_path(delete_path, sizeof(delete_path), g_archive_names[selected]);
                        if (DeleteFile((STRPTR)delete_path)) {
                            count = scan_archive_files();
                            if (selected >= count)
                                selected = count - 1;
                            if (selected < 0)
                                selected = -1;
                            top = archive_clamp_top(top, count, archive_visible_rows(win));
                        } else {
                            delete_failed = 1;
                        }
                        draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                    } else {
                        draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                    }
                } else if (mx >= 4 && mx < dialog_width(win) - 34 && my >= 14 &&
                           my < 14 + archive_visible_rows(win) * 10) {
                    row = (my - 16) / 10;
                    if (row >= 0 && row < archive_visible_rows(win) && top + row < count) {
                        selected = top + row;
                        draw_archive_window(win, count, top, selected, &up, &down, &play, &del, &all_box, &random_box, all_checked, random_checked);
                    }
                }
            }
        }
    }
    g_config.archive_x = win->LeftEdge;
    g_config.archive_y = win->TopEdge;
    g_config.archive_w = dialog_width(win);
    g_config.archive_h = dialog_height(win);
    g_config.archive_all = all_checked ? 1 : 0;
    g_config.archive_random = random_checked ? 1 : 0;
    save_config();
    CloseWindow(win);
    if (delete_failed) {
        set_status(app, "Delete failed");
        redraw(app);
    }
    if (queue_started) {
        if (!archive_queue_play_next(app)) {
            archive_queue_clear();
            set_status(app, "Archive queue empty");
            redraw(app);
        }
    } else if (selected_name[0]) {
        archive_queue_clear();
        play_archive_file(app, selected_name);
    }
}

static int init_libraries(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 0);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 0);
    if (!IntuitionBase || !GfxBase)
        return 0;
    return 1;
}

static void close_libraries(void)
{
    if (SocketBase)
        CloseLibrary(SocketBase);
    if (GfxBase)
        CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase)
        CloseLibrary((struct Library *)IntuitionBase);
}

#include "controls.h"

#include "display.h"

int main(void)
{
    static struct AppState app;
    struct TimerState timer;
    ULONG window_sigmask;
    ULONG timer_sigmask;
    ULONG sigmask;
    int timer_ok;
    int done = 0;

    memset(&app, 0, sizeof(app));
    memset(&timer, 0, sizeof(timer));
    archive_queue_clear();

    if (!init_libraries()) {
        close_libraries();
        return 20;
    }
    load_config();
    app.autoplay = g_config.autoplay;
    app.loop = g_config.loop;
    str_copy(app.title, TITLE_SIZE, "No module loaded");
    deck_init();
    if (!start_display(&app)) {
        close_libraries();
        return 20;
    }
    if(supports_wb() && !active_display.wb)
        set_status(&app,"Workbench unavailable - using own screen");
    else
        build_memory_status(app.status, STATUS_SIZE);
    deck_app = &app;
    restore(deck_port(&app), 4, 11, 632, 242);
    redraw(&app);
    if (!attach_menu(app.win) && supports_wb()) {
        close_display(&active_display);
        close_libraries();
        return 20;
    }
    window_sigmask = 1UL << app.win->UserPort->mp_SigBit;
    timer_ok = timer_init(&timer);
    if (!timer_ok)
        ModifyIDCMP(app.win, app.win->IDCMPFlags | IDCMP_INTUITICKS);
    timer_sigmask = timer_ok ? timer.sigmask : 0;
    sigmask = window_sigmask | timer_sigmask;
    if (timer_ok)
        timer_queue(&timer);

    while (!done) {
        struct IntuiMessage *msg;
        ULONG signals = Wait(sigmask);
        if (timer_ok && (signals & timer_sigmask)) {
            if (GetMsg(timer.port) != 0) {
                timer.pending = 0;
                timer_queue(&timer);
                check_playback_end(&app);
                expire_notice(&app);
                if (g_player_active && !paused)
                    deck_tick(&app);
            }
        }
        if (!(signals & window_sigmask))
            continue;
        while ((msg = (struct IntuiMessage *)GetMsg(app.win->UserPort)) != 0) {
            ULONG cls = msg->Class;
            WORD mx = msg->MouseX;
            WORD my = msg->MouseY;
            UWORD code = msg->Code;
            ReplyMsg((struct Message *)msg);
            if (cls == IDCMP_INTUITICKS) {
                expire_notice(deck_app);
                if (!timer_ok)
                    check_playback_end(&app);
                if (g_player_active && !paused)
                    animate(deck_app, 1);
            } else if (cls == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (cls == IDCMP_REFRESHWINDOW) {
                BeginRefresh(app.win);
                restore(deck_port(&app), 4, 11, 632, 242);
                redraw(&app);
                EndRefresh(app.win, TRUE);
            } else if (cls == IDCMP_NEWSIZE) {
                resize_wb(&active_display);
                restore(deck_port(&app), 4, 11, 632, 242);
                redraw(&app);
            } else if (cls == IDCMP_MENUPICK) {
                if (code == MENUNULL || MENUNUM(code) != 0) continue;
                if (ITEMNUM(code) == 0) do_info(&app);
                else if (ITEMNUM(code) == 1 && supports_wb() && !done) {
                    if (switch_display(&app, timer_ok)) {
                        window_sigmask = 1UL << app.win->UserPort->mp_SigBit;
                        sigmask = window_sigmask | timer_sigmask;
                        break;
                    }
                }
            } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                if (active_display.wb && !projection_current(&active_display))
                    continue;
                if (!active_display.wb || panel_hit(&active_display.wb->map,
                        mx-app.win->BorderLeft,my-app.win->BorderTop,&mx,&my))
                    deck_click(&app, mx, my);
            }
        }
    }

    timer_cleanup(&timer);
    archive_queue_clear();
    stop_player();
    update_main_config(&app);
    save_config();
    ClearMenuStrip(app.win);
    close_display(&active_display);
    close_libraries();
    return 0;
}
