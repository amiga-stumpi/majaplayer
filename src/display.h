static struct IntuiText g_menu_info_text = {0, 1, JAM2, 6, 1, 0, (UBYTE *)"Info", 0};
static struct MenuItem g_project_info_item = {
    0, 0, 0, 88,      10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, (APTR)&g_menu_info_text,
    0, 0, 0, MENUNULL};
static struct IntuiText g_display_text = {0, 1, JAM2, 6, 1, 0, (UBYTE *)"Own screen", 0};
static struct MenuItem g_display_item = {
    0, 10, 0, 120,     10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, (APTR)&g_display_text,
    0, 0,  0, MENUNULL};
static struct Menu g_project_menu = {
    0, 0, 0, 62, 10, MENUENABLED, (CONST_STRPTR) "Project", &g_project_info_item, 0, 0, 0, 0};

static int open_private(struct Display *out) {
    struct NewScreen ns;
    struct NewWindow nw;
    struct Screen *deck_screen;
    memset(&ns, 0, sizeof(ns));
    ns.Width = 640;
    ns.Height = 256;
    ns.Depth = 2;
    ns.DetailPen = 0;
    ns.BlockPen = 1;
    ns.ViewModes = HIRES;
    ns.Type = CUSTOMSCREEN;
    ns.Font = &deck_font;
    ns.DefaultTitle = (UBYTE *)MAJA_WINDOW_TITLE;
    deck_screen = OpenScreen(&ns);
    if (!deck_screen)
        return 0;
    LoadRGB4(&deck_screen->ViewPort, deck_colors, 4);
    memset(&nw, 0, sizeof(nw));
    nw.Width = 640;
    nw.Height = 256;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW | IDCMP_MENUPICK;
    nw.Flags = WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_SMART_REFRESH | WFLG_ACTIVATE;
    nw.Title = (UBYTE *)MAJA_WINDOW_TITLE;
    nw.Screen = deck_screen;
    nw.Type = CUSTOMSCREEN;
    out->win = OpenWindow(&nw);
    if (!out->win) {
        CloseScreen(deck_screen);
        return 0;
    }
    out->screen = deck_screen;
    return 1;
}

static void close_display(struct Display *d) {
    WaitBlit();
    /* The visitor window keeps the public screen alive while releasing pens. */
    if (d->wb) {
        release_wb(d->wb, d->screen);
        CloseWindow(d->win);
    } else {
        CloseWindow(d->win);
        CloseScreen(d->screen);
    }
    memset(d, 0, sizeof(*d));
}

static int attach_menu(struct Window *win) {
    if (supports_wb()) {
        struct Screen *s = win->WScreen;
        int fh = s->RastPort.Font->tf_YSize;
        int fw = s->RastPort.Font->tf_XSize;
        g_display_text.IText = (UBYTE *)(active_display.wb ? "Own screen" : "Workbench");
        g_project_info_item.NextItem = &g_display_item;
        g_project_info_item.Height = g_display_item.Height = fh + 2;
        g_display_item.TopEdge = fh + 2;
        g_project_info_item.Width = g_display_item.Width = fw * 13 + 16;
        g_project_menu.Width = fw * 8 + 8;
        g_menu_info_text.FrontPen = g_display_text.FrontPen = 1;
        g_menu_info_text.BackPen = g_display_text.BackPen = 0;
    }
    return SetMenuStrip(win, &g_project_menu);
}

static int start_display(struct AppState *app) {
    if (!supports_wb() || !open_wb(&active_display)) {
        if (!open_private(&active_display))
            return 0;
    }
    app->win = active_display.win;
    return 1;
}

static int switch_display(struct AppState *app, int timer_ok) {
    struct Display next = {0}, old = active_display;
    if (!supports_wb())
        return 0;
    if (!(old.wb ? open_private(&next) : open_wb(&next))) {
        set_status(app, old.wb ? "Cannot open own screen" : "Cannot open Workbench window");
        draw_status(app);
        return 0;
    }
    if (!timer_ok)
        ModifyIDCMP(next.win, next.win->IDCMPFlags | IDCMP_INTUITICKS);
    ClearMenuStrip(old.win);
    active_display = next;
    if (!attach_menu(next.win)) {
        active_display = old;
        attach_menu(old.win);
        close_display(&next);
        set_status(app, "Cannot attach display menu");
        draw_status(app);
        return 0;
    }
    if (old.wb) {
        g_config.wb_width = old.wb->map.w;
        g_config.main_x = old.win->LeftEdge;
        g_config.main_y = old.win->TopEdge;
    }
    app->win = next.win;
    close_display(&old);
    if (next.wb)
        ScreenToFront(next.screen);
    restore(deck_port(app), 4, 11, 632, 242);
    redraw(app);
    return 1;
}
