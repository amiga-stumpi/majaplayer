# MajaRadio

MajaRadio is a small AmigaOS 1.3 Workbench MOD player front-end for the
mods.c64.social MOD archive service.

Version:

    MajaRadio v0.15 by Marcel Jaehne (c)2026

## Scope

- Kickstart/Workbench 1.3 compatible Intuition window
- 68000 compatible
- Network and file transfer buffers are static to avoid small Workbench stack crashes
- Uses `bsdsocket.library` for HTTP downloads
- Fetches server-side random metadata from `http://mods.c64.social/api/random.php` when available
- Falls back to local random selection from `api/list.txt` and then static `api/random.txt`
- Downloads the current MOD to:
  - `RAM:MajaRadio.mod`
- Download button saves the current MOD using the current MOD title as filename

## GUI

The window is dynamically resizable and the controls are recalculated on size changes.

- Play: fetches a random MOD, downloads it, loads it into Chip RAM, and starts embedded ptplayer playback.
- Stop: stops embedded playback, clears any archive queue, and frees the loaded module memory.
- Skip: stops the current MOD, chooses another random entry from `list.txt`, downloads it, and starts it.
- Download: saves the currently downloaded MOD file.
- Archive: opens a dynamically resizable archive window with saved `.mod` files from the local `mods` directory. Select an entry and press Play to load it. The All checkbox queues every archived MOD, Random chooses a random archived title, and All plus Random queues all archived MODs in random order.
- ModInfo: opens a small sample-name list for the currently loaded MOD. The list shows sample numbers 01..31 and their names from the MOD header.
- Autoplay: when enabled, restarts the current MOD at song end, downloads the next random MOD while the current one keeps playing, and switches to the new MOD only after the download has completed. Enabling Autoplay disables Loop.
- Loop: when enabled, keeps the current MOD looping. Loop takes precedence over Autoplay.
- Project -> Info: opens the MajaRadio information dialog.
- Title line: shows the currently loaded MOD title.
- During downloads the status line shows progress such as `128kB/500kB` and only the status line is redrawn while the counter changes.

## Playback

MajaRadio embeds the public-domain MiniMod/ptplayer replay code by Harry
Sintonen and Frank Wille. Playback runs from a CIA timer interrupt, so the
Workbench GUI remains responsive while music is playing.

The loader keeps header and pattern data in Fast/Slow RAM when available, and sample data in Chip RAM for Paula DMA. Autoplay and Loop use the embedded ptplayer song-end flag and do not depend on fixed playback timeouts. If neither mode is enabled, playback stops when the song reaches its end.

## Build

    make clean && make

Output:

    build/MajaRadio

## Debug build

For API/download troubleshooting:

    make clean && make debug

The debug build writes fetch diagnostics to:

    RAM:MajaRadio_debug.log

## Random selection

`api/random.php` performs server-side random selection from `api/list.txt` and returns the same plain text format as `random.txt`. If PHP is not enabled on the web server, MajaRadio falls back to loading `api/list.txt` and selecting a random module locally on the Amiga.

## Memory use

On startup MajaRadio shows available Fast/Slow RAM and Chip RAM in the status
line. Before downloading a MOD it checks the advertised `SIZE=` and skips files
that are too large for the currently available memory.

For playback, header and pattern data are allocated with Fast/Slow RAM priority
(`MEMF_FAST`) and fall back to public memory if needed. Sample data is allocated
in Chip RAM because Paula must be able to DMA it.

## Settings

MajaRadio stores window and checkbox settings in `MajaRadio.conf` in the startup/current directory. On startup it restores the main window position and size, the Archive window position and size, the ModInfo window position and size, Autoplay/Loop, and the Archive `all`/`random` checkbox states. Archive and ModInfo window settings are saved when those windows close; main window settings are saved when MajaRadio exits.

## Saved filenames

The Download button creates a local `mods` directory when needed and stores `RAM:MajaRadio.mod` there under a filename derived from the current MOD title. Spaces and Amiga path separators are replaced with underscores, and the saved filename is truncated to 31 characters including the `.mod` extension. The Archive button scans only the local `mods` directory for saved `.mod` files, shows them alphabetically, supports deletion with confirmation, and can play either one title, all titles, one random title, or all titles in random order.
