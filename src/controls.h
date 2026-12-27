static void local_step(struct AppState *app, int direction) {
    int i, count;
    if (g_archive_queue_count) {
        count = g_archive_queue_count;
        i = (g_archive_queue_pos - 1 + direction + count) % count;
        g_archive_queue_pos = i;
        archive_queue_play_next(app);
        return;
    }
    count = scan_archive_files();
    if (!count) {
        stop_player();
        set_status(app, "No MODs in mods/");
        redraw(app);
        return;
    }
    for (i = 0; i < count; i++)
        if (!archive_name_compare(current_file, g_archive_names[i]))
            break;
    if (i == count)
        i = direction < 0 ? count - 1 : 0;
    else
        i = (i + direction + count) % count;
    play_archive_file(app, g_archive_names[i]);
}
static void source(struct AppState *app, int radio) {
    if (radio != radio_mode) {
        archive_queue_clear();
        stop_player();
        app->have_mod = 0;
        radio_mode = radio;
        set_status(app, radio ? "Radio ready - press Play" : "Local - Play or Archive");
        redraw(app);
    }
}
static void deck_click(struct AppState *app, int x, int y) {
    if (x >= 546 && x <= 631 && y >= 180 && y <= 222) {
        set_volume(app->win->RPort, x, y);
        return;
    }
    if (x >= 16 && x < 281 && y >= 220 && y < 232) {
        if (x < 80)
            source(app, 0);
        else if (x < 141)
            source(app, 1);
        else if (x < 223)
            toggle_autoplay(app);
        else
            toggle_loop(app);
        return;
    }
    if (x < 294 || x >= 534)
        return;
    if (y >= 206 && y <= 227) {
        if (x < 374)
            do_archive(app);
        else if (x < 454)
            do_modinfo(app);
        else
            do_save(app);
        return;
    }
    if (y < 184 || y > 202)
        return;
    switch ((x - 294) / 48) {
    case 0:
        if (!radio_mode)
            local_step(app, -1);
        else if (g_player_active) {
            if (!restart_player_from_beginning()) {
                stop_player();
                set_status(app, "Restart failed");
            } else
                set_status(app, app->title);
            redraw(app);
        }
        break;
    case 1:
        if (g_player_active) {
            if (paused)
                pause_deck(app);
            else {
                set_status(app, app->title);
                redraw(app);
            }
        } else if (radio_mode)
            do_play(app);
        else if (!current_file[0] && !scan_archive_files())
            do_archive(app);
        else
            local_step(app, 0);
        break;
    case 2:
        pause_deck(app);
        break;
    case 3:
        do_stop(app);
        break;
    case 4:
        if (radio_mode)
            do_play(app);
        else
            local_step(app, 1);
        break;
    }
}
