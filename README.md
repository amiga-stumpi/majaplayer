# MajaPlayer 0.19-dev

Development branch based on MajaRadio 0.15 (3b80531). PAL Amiga, MC68000,
Kickstart/Workbench 1.3 target. The GX-635DB inspired interface uses a fixed
640 x 256 four-colour custom screen. Hardware verification is pending.

In 0.19-dev the main timer samples the meters every 40 ms with immediate
attack and half-distance decay. The reels still advance ten times per second.
Both turn clockwise. Tape descends on the outside of the right supply reel
and rises on the left take-up reel. The fuller reel turns more slowly. The shared animation leaves the guides intact.

## Starting locally

Copy MajaPlayer and MajaPlayer.info into a writable directory. Put your
four-channel ProTracker modules in its mods subdirectory. Start the icon or
run MajaPlayer with that directory as the current directory. No TCP/IP stack
or bsdsocket.library is required for local playback.

- Play starts the first available title or resumes a paused player.
  Previous and Next step through the active queue or alphabetical archive.
  Stop clears a queue. Play after Stop tries the last local file again.
- Archive lists up to 64 entries named title.mod or MOD.title. Select a file
  and press Play. All and Random can be combined for a shuffled queue.
  Deleting a file requires confirmation.
- Autoplay advances locally, wrapping at the end. Loop repeats the current
  module. Without either option a queue plays through once.
- Click the volume dial around its circumference to select one of 17 levels.
  ModInfo shows the sample names. Project / Info shows the credits.
- The counter shows elapsed seconds. POS is the current order and order count.
  Tape fill approximates progress from the order list.
- Dialog sizes, archive preferences, Autoplay and Loop use MajaPlayer.conf.
  Existing MajaRadio.conf files are left untouched.

## Stereo meters

A small optional MAJA_VU hook in ptplayer records the previous CIA tick's
trigger mask, sample and loop data, actual period and effective gain.
The UI estimates playback positions from the timer and period, probes 16
points per tick and sums signed PCM for channels 0+3 (left) and 1+2 (right).
The display combines mean absolute signal and peaks. A decaying one-shot
can now reach zero even if the tracker volume stays at 64.

This is an estimate before the analog filter. Short peaks between probes,
DMA timing, pause and long network stalls can affect the reading.
The metadata ring takes 4352 bytes and uses ordinary RAM. A reader falling
more than 63 ticks behind discards stale positions and waits for retriggers.

## Radio

Choose Radio and press Play. Only this mode opens bsdsocket.library. The HTTP
service at mods.c64.social uses api/random.php with api/list.txt and
api/random.txt fallbacks. Next fetches a new module, Previous restarts the
current one. Download saves RAM:MajaRadio.mod in mods without replacing an
existing file. Radio Autoplay replays the old tune while fetching the next.
Network operations are synchronous. Controls and animation may stall while
waiting for the network. The original server tools are in www/.

## Build and verification

Use m68k-amigaos-gcc with libnix13, vasmm68k_mot, Python 3 and the Amitcp13
headers (bsdsocket.h and socket_limits.h, as in amiga-stumpi/MiniFTP include/).
The default toolchain prefix is /opt/amiga. Example with custom paths

    make clean
    make AMIGA=/opt/amiga INCLUDES=-I/opt/amitcp13/include
    make test

Output is build/MajaPlayer and build/MajaPlayer.info. For fetch diagnostics
use make clean followed by make debug and inspect RAM:MajaRadio_debug.log.
The build verifies the CHIP allocation of the 103560-byte graphics hunk.
The two screen planes need another 40960 bytes plus OS overhead.
The original MiniMod/ptplayer replay uses a CIA timer. Sample data needs
additional Chip RAM. Pattern data prefers Fast RAM.

The committed planar assets are ready for assembly. Rebuild them with
python3 tools/art.py using Pillow, NumPy and DejaVu fonts if editing geometry.
The tests use stand-ins for graphics, clock, file selection and playback.
They write build/deck.ppm without system text or window decorations.
To exercise the same tests under vamos with machine68k installed

    /opt/amiga/bin/m68k-amigaos-gcc -m68000 -mcrt=nix13 -O1 tests/deck.c -o build/check68k
    vamos -C 68000 -m 4096 build/check68k

Run make test68k with vamos and machine68k to exercise the 68000 ptplayer
interrupt path against RAM substitutes for the CIA and Paula registers.
The test checks a decaying synthetic impulse at fixed gain and a master
volume change. The separate PCM tests cover cancellation, stereo routing,
loops, invalid addresses, playback rates and counter wraparound.

On an actual PAL A500, verify startup without a stack, both local filename
styles, queue transitions, pause/resume, sound and animation, then radio
with a stack running. Check that closing frees the screen and CIA timer.
