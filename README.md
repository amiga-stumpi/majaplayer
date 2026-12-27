# AkaiPlay 0.26-dev

Development branch based on MajaRadio 0.15 (3b80531). One MC68000 executable
for Kickstart/Workbench 1.3 and later. Hardware verification is pending.

## Display selection

- AmigaOS 1.3 retains the original four-colour 640 x 256 PAL screen and
  Project / Info menu. No public screen or pen allocation APIs are used.
- AmigaOS 2.0 and later start in a draggable Workbench window. Choose
  Project / Own screen to open the original PAL deck. Project / Workbench
  returns to the desktop. Each launch tries Workbench first, regardless of
  the last display used. If Workbench cannot open, the player tries PAL
  and reports the fallback in the status line.
- Switching opens the destination first and keeps the playback engine,
  active queue, radio mode, volume and pause state. A failed switch leaves
  the existing view open. The two views briefly need memory at the same time.
- Drag the lower-right size gadget to shrink or enlarge the window.
  On release the player adjusts the other dimension to preserve the deck's
  proportions, taking the Workbench pixel aspect ratio into account. For
  example a 632-pixel-wide panel uses 242 rows on a typical PAL high-resolution
  screen or 484 rows with square pixels. The minimum inner width is 316
  pixels when space permits. The maximum depends on the available screen
  area. AkaiPlay.conf saves the panel width as wb_width and the player
  recomputes its height on startup. Mouse hit testing uses the same sampling
  tables as drawing. Large views reuse the Chip RAM buffer in 640-pixel tiles.
- On 2.x the player uses existing Workbench pens. On 3.x and later with at
  least eight colours it requests shared pens for the original palette.
  Actual colours depend on availability. Only the private screen calls LoadRGB4.
- The Workbench renderer uses a 40960-byte offscreen canvas plus 1280 bytes
  per display plane (up to eight) in Chip RAM. Window refresh updates the
  full panel, while animation updates only the moving areas.

The main timer samples the meters every 40 ms with immediate
attack and half-distance decay. The reels now use the same 40 ms tick, targeting
25 updates per second. The full reel moves one 3-degree frame per tick,
the empty reel two. Dialogs and timer fallback use Intuition ticks.
Actual throughput depends on CPU speed and Workbench scaling.
Both turn clockwise. Tape descends on the outside of the right supply reel
and rises on the left take-up reel. The fuller reel turns more slowly. The shared animation leaves the guides intact.

## Starting locally

Copy AkaiPlay and AkaiPlay.info into a writable directory. Put your
four-channel ProTracker modules in its mods subdirectory. Start the icon or
run AkaiPlay with that directory as the current directory. No TCP/IP stack
or bsdsocket.library is required for local playback.

- Play starts the first available title or resumes a paused player.
  Previous and Next step through the active queue or alphabetical archive.
  Stop clears a queue. Play after Stop tries the last local file again.
- Archive lists up to 64 entries named title.mod or MOD.title. Select a file
  and press Play. All and Random can be combined for a shuffled queue.
  Deleting a file requires confirmation.
- During playback, Autoplay on/off appears for three seconds before the title returns.
  After a successful save, "Saved current MOD" appears for five seconds.
  A newer status message cancels either timeout.
- Autoplay advances locally, wrapping at the end. Loop repeats the current
  module. Without either option a queue plays through once.
- Click the volume dial around its circumference to select one of 17 levels.
  ModInfo shows the sample names. Project / Info shows the credits.
- The counter shows elapsed seconds. POS is the current order and order count.
  Tape fill approximates progress from the order list.
- Dialog sizes, archive preferences, Autoplay and Loop use AkaiPlay.conf.
  If AkaiPlay.conf is missing, AkaiPlay reads MajaPlayer.conf from the
  same directory. It only writes AkaiPlay.conf. Both MajaPlayer.conf
  and MajaRadio.conf are left untouched.

## Replay engine

Local playback and radio both use [PaulaFrame (PFPlayer)](https://github.com/Foxxxxman/pfplayer/tree/98754c383ba453b3c2f6d51269d79f3fcf88fa38).
The OS object from PaulaFrame-0.3.0.zip is included in thirdparty/pfplayer
with its original license and reference. Upstream ships this engine as an
object file only. The non-mixer object and license are carried over from
0.2.4. No external player, runtime download or mixer is required.

The OS version reserves the four audio voices and both CIA-B timers.
The pass counter from pf_position drives track end and repeat handling.
The build checks the object digest and extracts its position-independent
code. src/pfplayer.asm redirects the Timer A server address to a wrapper
that calls the original handler and captures meter data. Only the address
of this callback changes in the embedded code. The channel layout and
entry offsets are version-specific. Review both before changing the object.

## Stereo meters

The PFPlayer wrapper records each music tick's trigger mask, sample and
loop data, base period and scaled gain. Rapid pitch modulation can differ
from the period used in the meter estimate.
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
current one. Download saves RAM:AkaiPlay.mod in mods without replacing an
existing file. Radio Autoplay replays the old tune while fetching the next.
Network operations are synchronous. Controls and animation may stall while
waiting for the network. The original server tools are in www/.

## Build and verification

Use m68k-amigaos-gcc with the nix20 headers and libnix13, vasmm68k_mot, Python 3 and the Amitcp13
headers (bsdsocket.h and socket_limits.h, as in amiga-stumpi/MiniFTP include/).
The default toolchain prefix is /opt/amiga. Example with custom paths

    make clean
    make AMIGA=/opt/amiga INCLUDES=-I/opt/amitcp13/include
    make test

Output is build/AkaiPlay and build/AkaiPlay.info. For fetch diagnostics
use make clean followed by make debug and inspect RAM:AkaiPlay_debug.log.
The compile step uses nix20 declarations for runtime-gated library routines.
The final link uses the nix13 startup and runtime.
The build verifies the CHIP allocation of the 87600-byte graphics hunk.
The 125440-byte reel array uses ordinary memory and can reside in Fast RAM.
Compared with 0.22, allow 109480 extra bytes of total artwork memory.
The two screen planes need another 40960 bytes plus OS overhead.
Sample data needs
additional Chip RAM. Pattern data prefers Fast RAM.

The committed planar assets are ready for assembly. Rebuild them with
python3 tools/art.py using Pillow, NumPy and DejaVu fonts if editing geometry.
The tests use stand-ins for graphics, clock, file selection and playback.
They write build/deck.ppm without system text or window decorations.
To exercise the same tests under vamos with machine68k installed

    /opt/amiga/bin/m68k-amigaos-gcc -m68000 -mcrt=nix13 -O1 tests/deck.c -o build/check68k
    vamos -C 68000 -m 4096 build/check68k

Run make test68k with vamos and machine68k to exercise the PFPlayer
68000 tick handlers. The test sets up the channel table directly and
ignores hardware writes. It checks a decaying synthetic impulse, master
volume, pause, restart, position changes, loops and the pass counter.
Verify real sound, CIA acquisition and release on an Amiga. The separate PCM tests cover cancellation, stereo routing,
loops, invalid addresses, playback rates and counter wraparound.

The display tests in make test68k use the real 68000 data layouts and
stand-ins for Intuition and graphics. They check V34, V36, V37 and V39,
palette remapping, mouse coordinates, both menu directions, small desktops,
resizing on both axes, tile boundaries, failure recovery and resource ownership. These tests do not boot Workbench.

On a real 2.x or 3.x Workbench, check a running track and a paused track in
both directions, uncover the window, try Archive and ModInfo, then quit
and restart to confirm the Workbench default.

On an actual PAL A500, verify startup without a stack, both local filename
styles, queue transitions, pause/resume, sound and animation, then radio
with a stack running. Check that closing frees the screen and CIA timer.
