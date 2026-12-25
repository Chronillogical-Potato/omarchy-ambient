# omarchy-ambient

Live backgrounds and screensavers for [Omarchy](https://omarchy.org): programs
that draw behind your windows instead of a still image or a video, or over
everything once you step away.

It **replaces OWE** (Omarchy's default wallpaper engine) reversibly with 1:1 `owe` CLI parity and replaces the built-in background/theme selector with a unified Carousel ↔ Tiles selector. Installing disables `owed.service` so zero background OWE RAM/CPU is spent, and `--uninstall` hands OWE and your shortcuts straight back.

It comes with three:

- **Omarchy Effects**: the Omarchy screensaver's ttfx effects drawn on the GPU
  by `omarchy-ttfx-layer`, which keeps its frame rate within what the
  computer can afford. The package and `install.sh` bring it; `binary=` in
  `~/.config/omarchy/ambient/ttfx.conf` names another.
- **Amiga Demos**: classic demoscene productions running in FS-UAE. The demos
  are downloaded the first time you choose them. As a screensaver it goes
  through all of them, muted.
- **Terminal Effects**: the same effects in a kitty or ghostty terminal, for
  computers without the GPU renderer. It needs `ttfx`.

All three run as the background; Omarchy Effects and Amiga Demos also run as
the screensaver.

Anyone can add more: a terminal program, an emulator, a shader, a game, or a
web page. See [Creating a live background](docs/creating-sources.md).

## HTML and Three.js scenes

A web page is a scene too: drop a folder with an `index.html`, or a single
`.html` file, into `~/Wallpapers/Web`. omarchy-ambient draws it with
WebKitGTK, which every Omarchy already has, and ships Three.js for it to
import offline. HTML scenes sit in the carousel with the others, playing live
in the selected slice, follow the theme's colors, and get the same care:

- the frame rate limit holds `requestAnimationFrame` itself, and frames that
  aren't due never wake the page; 20 fps on battery, switched the moment the
  charger comes or goes;
- the scale they draw at stays near 1440p on a 4K screen, and drops while a
  scene can't keep up;
- the page and every WebKit process freeze whenever the background can't be
  seen.

Two come with it, Crystal Drift and Signal Field, running at up to 60 fps on AC (`fps=auto`) and resting at 10 fps while you work in application windows.

| | | |
|---|---|---|
| ![Crystal Drift](sources/crystal-drift/poster.jpg) | ![Signal Field](sources/signal-field/poster.jpg) | ![Kyoto Nocturne](sources/kyoto-nocturne/poster.jpg) |
| Crystal Drift *(Three.js)* | Signal Field *(Three.js)* | Kyoto Nocturne *(Native SVG Parallax)* |

### Qt Quick 3D scenes

Real 3D, drawn on the GPU by `omarchy-ambient-qml` and built around the Omarchy mark. All of them ease into a new theme live, move to the music that is playing, follow the pointer and a game controller, and fly themselves when nobody touches anything. The package brings what they need; with `install.sh`, starting one offers to install `qt6-quick3d` and `layer-shell-qt`.

| | | |
|---|---|---|
| ![Monolith](sources/omarchy-monolith/poster.jpg) | ![Swarm](sources/omarchy-swarm/poster.jpg) | ![Hyperlane](sources/omarchy-hyperlane/poster.jpg) |
| **Monolith**: the mark over a sea of 17,000 mirrors; shatter it | **Swarm**: 12,000 cubes that become the mark, its name, a planet, a galaxy, a tiled desktop | **Hyperlane**: full speed down a tunnel that spells Omarchy |
| ![Tiling Cosmos](sources/omarchy-tiles/poster.jpg) | ![Fourth Shelf](sources/omarchy-tesseract/poster.jpg) | ![Event Horizon 3D](sources/event-horizon-3d/poster.jpg) |
| **Tiling Cosmos**: windows that open, tile and swap in space, with the keys that do it | **Fourth Shelf**: a library folded through a true four-dimensional cube | **Event Horizon 3D**: a black hole that bends every ray of light, and every rock falling to it is the mark |
| ![Ukiyo-e](sources/omarchy-ukiyo/poster.jpg) | ![Hanami](sources/omarchy-sakura/poster.jpg) | ![After Hours](sources/omarchy-neon/poster.jpg) |
| **Ukiyo-e**: a woodblock print that moves; raise a great wave beside the torii | **Hanami**: a cherry tree in bloom whose petals fly up and draw the mark on the moon | **After Hours**: the sign in neon over a wet street; short it out |
| ![Atlantis](sources/omarchy-atlantis/poster.jpg) | ![Aquarium 3D](sources/omarchy-aquarium/poster.jpg) | ![Downtown](sources/omarchy-downtown/poster.jpg) |
| **Atlantis**: the mark alight in a drowned temple; the pointer carries a lantern the shoals come to or flee | **Aquarium 3D**: a planted tank where every fish swims on its own; hold still, move fast or feed them | **Downtown**: a city at night whose tallest blocks spell the mark; cause a blackout |
| ![Super](sources/omarchy-keys/poster.jpg) | ![Quicksilver](sources/omarchy-quicksilver/poster.jpg) | ![Domino](sources/omarchy-domino/poster.jpg) |
| **Super**: a keyboard that types the name; click a key | **Quicksilver**: the mark in liquid metal; melt it and it pulls itself together | **Domino**: big dominoes that topple one onto the next until they lie as the mark |
| ![Cinque](sources/omarchy-cinque/poster.jpg) | ![Zonda HH](sources/omarchy-zonda-hh/poster.jpg) | ![Yggdrasil](sources/omarchy-yggdrasil/poster.jpg) |
| **Cinque**: a white roadster before a tiled house among cherry trees in bloom; brush the blossoms to send their petals down, click to rev it | **Zonda HH**: a blue racing car flat out on a neon circuit, through giant marks that turn to the music; pick its lane, click for nitro. On an empty workspace, hold WASD or the arrows and it becomes a game, with marks to collect and your longest drive to beat | **Yggdrasil**: threads of light spun from the mark grow into the world tree among the clouds of space, leaves and all; click to send a wave through it, right click for the next view |
| ![Lucid](sources/omarchy-lucid/poster.jpg) | ![Mirror](sources/omarchy-mirror/poster.jpg) | ![Umbra](sources/omarchy-umbra/poster.jpg) |
| **Lucid**: a city of stone that folds over itself until its streets hang overhead, and the way goes on up there | **Mirror**: a flight between two cities face to face, through rings of sparks that hold the mark, while mirrors close into a kaleidoscope and space turns like a screw; right click for the next shape | **Umbra**: a dark dimension of crusted worlds, lanterns and tendrils that carry the music, under an eye with the mark for a pupil; click and it sends out a wave of light, right click turns the colors of the place |
| ![Manifold](sources/omarchy-manifold/poster.jpg) | ![Limit](sources/omarchy-limit/poster.jpg) | ![Slice](sources/omarchy-slice/poster.jpg) |
| **Manifold**: inside a curved space of four dimensions, where every thread comes back around; each theme divides it into another shape, and a new theme swallows the old universe in a growing ball; click for the next universe, right click for the next view | **Limit**: a window onto the hyperbolic plane, where the same tile fits without end; each theme lays other tiles on a plane of another shape; click for a wave, right click for other tiles | **Slice**: a creature of four dimensions of which only a slice fits in ours, with the mark for a heart; each theme brings another one, and the old one leaves through the fourth dimension; click for a pulse, right click for the next one |
| ![Threshold](sources/omarchy-threshold/poster.jpg) | ![Strata](sources/omarchy-strata/poster.jpg) | ![Fibration](sources/omarchy-fibration/poster.jpg) |
| **Threshold**: an endless flight through doors that are the mark, each one onto another world with its own up; the worlds of a new theme come at you from the far end; click for a pulse, right click for other worlds | **Strata**: a fall without end through sheets of cut paper that hold the mark; each theme cuts them another way, and its sheets come up from below; click for a wave going down, right click for another cut | **Fibration**: the circles that fill a sphere of four dimensions, hundreds of luminous strands that turn inside out around the mark; click for a wave, right click for the next view |
| ![Calabi](sources/omarchy-calabi/poster.jpg) | ![Worldline](sources/omarchy-worldline/poster.jpg) | ![Zonda HH Bifrost](sources/omarchy-zonda-bifrost/poster.jpg) |
| **Calabi**: one Omarchy mark that opens through the fourth dimension and turns out to be many, joined in the folded shape of string theory, with as many folds as the theme says; click to close or open it, right click for the next shape | **Worldline**: the mark flies and leaves behind it, solid, everything it was, with the music you played carved in it; click to send a pulse into the past, right click for the next dance | **Zonda HH Bifrost**: the same car and game on the bridge of the gods as the north would build it today: a road plaited from the northern lights with runes along it, hung by stays of light over a fjord |
| ![Zonda HH Tokyo](sources/omarchy-zonda-tokyo/poster.jpg) | | |
| **Zonda HH Tokyo**: the same car on an expressway through a Tokyo of the years to come, among neon signs that say Omarchy, under torii, a bullet train, the tower and Mount Fuji. Hold WASD or the arrows on an empty workspace and seven rivals come out: a race without end, lap after lap, with slipstreams and nitro to earn | | |

| | Pointer | Controller |
|---|---|---|
| Steer, look around | move | left stick, right stick to orbit |
| Fire: shatter, blast, wave, feed, next move | click the desktop | A |
| Boost, brake | wheel | RT, LT |
| Next shape, workspace or fold | right click | LB, RB |

Their detail is full, and lowered only where the frame rate does not hold. `Q` in the background selector, or `omarchy-ambient quality high`, `medium` or `low`, fixes it for all of them: `medium` and `low` take less graphics memory, which on Apple Silicon and integrated graphics is the system's own. `quality=` in `~/.config/omarchy/ambient/<id>.conf` does it for one scene. On the GPUs of the M1, M2 and M3 they are drawn with Vulkan if its driver (`vulkan-aurora` on Omarchy, there from the start) is installed, and with OpenGL everywhere else; `graphics=opengl` or `graphics=vulkan` in the same file fixes it. For music they listen to what the speakers play, never to a microphone, and only while something plays; `audio=0` turns it off.

Zonda HH in four Omarchy themes, and as it runs on the desktop of a MacBook Pro M3 Pro. A theme changes everything but the color of the car:

![Zonda HH in Tokyo Night, Retro 82, Gruvbox and Catppuccin Latte](docs/media/zonda-hh-themes.jpg)

![Zonda HH as the background of a MacBook Pro M3 Pro](docs/media/zonda-hh-m3-pro.jpg)

#### On Apple Silicon (`v0.9.13`)

![Frame rate and memory of Zonda HH and Cinque on seven Macs, 0.9.12 against 0.9.13](docs/benchmarks/v0913-native-3d-apple.png)

The two heaviest scenes on seven models of the Omarchy Mac Lab, 0.9.12 → 0.9.13 on the same Mac in the same session, full screen, asked for 60 fps with automatic detail. Zonda HH: average of seconds 6 to 40 of a later start. Cinque: the last 10 of the first 30 seconds of its first start ever, shaders compiled on the way.

| Mac | Job | Zonda HH, fps | Zonda HH, memory | Cinque, fps | Cinque, memory |
|---|---|---|---|---|---|
| MacBook Pro 13, M1 | `j1225-054116-e3c7` | 58 → 60 | 143 → 92 MB | 60 → 60 | 260 → 167 MB |
| MacBook Pro 14, M1 Pro | `j1225-054105-5328` | 59 → 59 | 112 → 92 MB | 63 → 49 | 267 → 156 MB |
| MacBook Pro 14, M2 Pro | `j1225-054116-76c4` | 59 → 59 | 115 → 92 MB | 57 → 49 | 267 → 157 MB |
| MacBook Pro 16, M2 Max | `j1225-054106-89f4` | 59 → 59 | 113 → 92 MB | 80 → 57 | 268 → 156 MB |
| MacBook Air 13, M3 | `j1225-054111-ffaf` | 52 → 54 | 133 → 94 MB | 47 → 40 | 301 → 169 MB |
| MacBook Pro 14, M3 Pro | `j1225-054112-caae` | 59 → 59 | 117 → 95 MB | 64 → 58 | 247 → 160 MB |
| MacBook Neo, A18 Pro | `j1225-060944-df1b` | 37 → 48 | 145 → 130 MB | 60 → 28 | 291 → 280 MB |

- The memory is what Vulkan saves on the M1, M2 and M3. The A18 Pro holds its frame rate better with OpenGL, so it stays there.
- Cinque draws fewer frames than before on most of them because it keeps its detail, which 0.9.12 gave up in those first seconds; `omarchy-ambient quality low` gives it up from the start.
- The Neo has no fan, and heat sets its pace: between 30 and 60 fps in both versions, and no two runs are alike. In this one Cinque compiled its simpler shaders at second 27, where 0.9.12 had done it at second 11.
- The M3 Air's driver keeps its GPU at 618 MHz, which holds both scenes below 60 fps.

### ASCII scenes in the theme's colors

With `omarchy-ttfx-layer` 0.5.4 or newer, every ASCII scene (Neon City, Event Horizon, the Sand Clocks, Matrix…) is drawn in the current theme's colors and eases into a new one live; a light theme turns it into ink on paper. `colors=original` in `~/.config/omarchy/ambient/<id>.conf` keeps the colors a scene was written in.

### Animated & 2.5D parallax SVG scenes

Drop any layered `.svg` file (or a folder with `scene.svg`) into `~/Wallpapers/Web` — Inkscape and Figma artboards work out of the box. omarchy-ambient inspects it in ~1 ms and routes it automatically:

- **Native GLES 3.0 parallax engine** (`omarchy-ambient-svg`, default for layered SVGs): rasterizes each top-level `<g>` group once inside a short-lived forked `memfd` worker (leaving zero `librsvg`/`cairo` heap in the renderer), adapts colors live from Omarchy's `colors.toml` via OKLab tokens for both dark and light themes, and composites at up to **120 Hz** with cursor gaze parallax, smooth critically damped **Hyprland workspace glide** (`Super+1..5`), seamless `data-scroll-x` mist/clouds, `data-sway` wind bend, `data-spin`, `data-pulse`, and `data-shader="water_ripple"`. On Apple M2 Pro Retina (`3456×2234@120Hz`), **Kyoto Nocturne** runs at **1.4 % CPU**, **34.9 MB PSS** (6.3× less RAM than WebKitGTK), and **0.415 W GPU**.
- **Automatic WebKitGTK fallback**: SVGs containing `<script>`, SMIL `<animate>`, or CSS `@keyframes` route seamlessly to `web/svg-stage.html`, pausing and stepping animations on `runtime.js`'s capped clock so FPS limits, rest mode, battery mode, and occlusion pause still apply.
- **Short of memory**: the selector starts one live WebKitGTK preview at a time, keeps the scene's poster instead when less than 700 MB of memory is available, and on machines with 2.5 GiB of RAM or less plays only the selected video slice. The native engine's previews cost a fraction of a browser and always run.

`OMARCHY_AMBIENT_SVG_TIMING=1` makes `omarchy-ambient-svg` say on stderr where its start went: `raster=` (the worker), `egl=` (EGL and GLES, brought up while the worker runs), `upload=` (the textures) and `first_frame=` (from launch to the first frame).

The worker keeps the layers it rasterized in `~/.cache/omarchy-ambient/svg` (128 MiB at most, the most recently used kept), so the next start with the same scene, theme, size and libraries copies them instead of running librsvg again: on a 2012 Mac mini, Kyoto Nocturne's first frame comes after 0.15 s instead of 1.55 s, from byte-identical layers. Scenes with text or references to files outside the document are always rasterized. The current background the scene fades in from is kept there too, decoded and scaled, so a start no longer decodes the same wallpaper again (on that Mac mini, the first frame of a start from the cache moves from ~0.38 s to ~0.19 s). Without a cached copy, the worker draws the layers on two or three threads at once (half the CPUs; `OMARCHY_AMBIENT_SVG_THREADS` sets it), with the same bytes as one thread: 0.83 s instead of 1.3 s there. The background it fades in from is decoded at the same time on a thread of its own, and a plain WebP (lossy, or lossless without alpha) goes to libwebp directly instead of through gdk-pixbuf's loader, with the same pixels: on a 2015 MacBook Pro, Kyoto Nocturne's first frame without a cached copy, fading in from a 5120x2880 theme WebP, comes after 0.35 s instead of 0.76 s. `OMARCHY_AMBIENT_SVG_CACHE=0` turns the cache off, `OMARCHY_AMBIENT_SVG_CACHE_DIR` moves it and `OMARCHY_AMBIENT_SVG_CACHE_MB` sets its size.

[Writing one](docs/creating-sources.md#html-and-threejs-scenes) takes a page;
a `source.conf` beside it is optional.

## Try the ASCII scenes

Install them for your user:

```sh
curl -fsSL https://raw.githubusercontent.com/avillagran/omarchy-ambient/main/install.sh | bash
```

Installed this way, `omarchy-ambient update` brings the latest release, and the selector shows a line when there is one: it asks GitHub at most once a day, only when you open it. `omarchy-ambient update notice off` turns that off. Packages update with the system.

It needs Omarchy 4.0 or newer, on x86_64 or ARM64.
It installs for your user under `~/.local`, without sudo, verifies the download,
replaces OWE reversibly (with 1:1 `owe` CLI compatibility), and warms the
selector caches. Remove it with the same command, ending in
`| bash -s -- --uninstall` (which hands OWE and your shortcuts right back).
After the install:
- `Super+Ctrl+Space` or `Super+Ctrl+W` opens the unified **Backgrounds** selector (categories: **Images**, **Native** for Qt Quick and Qt Quick 3D scenes, **Parallax**, **Videos**, **Animated**, **Web**)
- `Super+Shift+Ctrl+Space` or `Super+Ctrl+T` opens the unified **Themes** selector (with live `colors.toml` palette swatches); `B` there turns off the background change, so a theme you apply leaves your background as it is
- `Tab` or `G` smoothly morphs between **Carousel** and **Tiles Grid**

Updates and the uninstall only replace or remove files that are still as the
installer left them: a scene or shortcut you edit afterwards stays where it is,
and anything it cannot check is moved to `~/.local/share/omarchy-ambient-saved`
instead of deleted. A file you keep as a symlink is never written through.

### As a system package

The `omarchy-ambient` package, from a repository that carries it or built from
`packaging/arch/PKGBUILD`, changes nothing until you turn it on:

```sh
omarchy-ambient install   # the selector, menu entries, live screensaver, and OWE's place
```

Log out and back in once, so that Omarchy's own background commands reach it too.

The shortcuts are one optional line at the end of `~/.config/hypr/hyprland.lua`:

```lua
pcall(dofile, "/usr/share/omarchy-ambient/hypr/ambient-background-selector.lua")
```

Coming from `install.sh`, install the package first and then run
`install.sh --uninstall`: the package takes over with the background you had chosen. Run
`omarchy-ambient remove` before removing the package, to take the menu entries
and the selector out and hand OWE back.

```sh
omarchy-ambient start sand-clock-galaxy            # try one
omarchy-ambient-select backgrounds                 # 6-category background selector (Carousel <-> Tiles)
omarchy-ambient-select themes                      # theme selector with colors.toml swatches
omarchy-ambient-select screensaver                 # pick the screensaver, the same way
omarchy-ambient stop                               # back to your wallpaper
```

In the carousel, arrows left and right choose a scene and up and down change its
resolution, live behind the carousel. Plus and minus set its frame rate limit, by
10 or by 20 with Shift, and F shows the fps. Enter keeps it, Escape restores it.
Scenes find their own pace: they climb to what the machine affords, up to the
display's refresh rate, and a machine with room to spare gets a finer grid from
the next start. On battery they drop to 20 fps, unless Style > Background >
On Battery says Full or Turn Off.

One engine runs them all: every scene works as a background and as a screensaver.
Every scene is drawn from text glyphs on the GPU, reacts to what is playing, and
follows the cursor.

| | | |
|---|---|---|
| ![Sunset Drive](docs/media/sunset-drive.jpg) | ![Lunar Drift](docs/media/lunar-drift.jpg) | ![Neon City](docs/media/neon-city.jpg) |
| Sunset Drive | Lunar Drift | Neon City |
| ![Neon Transit](docs/media/neon-transit.jpg) | ![Eye](docs/media/eye.jpg) | ![Cockpit](docs/media/cockpit.jpg) |
| Neon Transit | Eye | Cockpit |
| ![Aquarium](docs/media/aquarium.jpg) | ![Jellyfish](docs/media/jellyfish.jpg) | ![Data Globe](docs/media/data-globe.jpg) |
| Aquarium | Jellyfish | Data Globe |
| ![Sand Clock Galaxy](docs/media/sand-clock-galaxy.jpg) | ![Sand Clock Chladni](docs/media/sand-clock-chladni.jpg) | ![Sand Clock Dunes](docs/media/sand-clock-dunes.jpg) |
| Sand Clock Galaxy | Sand Clock Chladni | Sand Clock Dunes |
| ![Event Horizon](docs/media/event-horizon.jpg) | ![Supernova](docs/media/supernova.jpg) | ![Abyss](docs/media/abyss.jpg) |
| Event Horizon | Supernova | Abyss |
| ![Solar System](docs/media/solar-system.jpg) | ![Load Canyon](docs/media/load-canyon.jpg) | ![Neon Avenue](docs/media/neon-avenue.jpg) |
| Solar System | Load Canyon | Neon Avenue |
| ![Packet Grid](docs/media/packet-grid.jpg) | ![Silicon](docs/media/silicon.jpg) | ![Sand Clock Ferrofluid](docs/media/sand-clock-ferrofluid.jpg) |
| Packet Grid | Silicon | Sand Clock Ferrofluid |
| ![Sand Clock Excavation](docs/media/sand-clock-excavation.jpg) | ![Sand Clock Zen](docs/media/sand-clock-zen.jpg) | ![Sand Clock Foundry](docs/media/sand-clock-foundry.jpg) |
| Sand Clock Excavation | Sand Clock Zen | Sand Clock Foundry |
| ![Sand Clock Swarm](docs/media/sand-clock-swarm.jpg) | ![Sand Clock Shore](docs/media/sand-clock-shore.jpg) | ![Sand Clock Glass](docs/media/sand-clock-glass.jpg) |
| Sand Clock Swarm | Sand Clock Shore | Sand Clock Glass |
| ![Sand Clock Dust Devil](docs/media/sand-clock-dust-devil.jpg) | ![Sand Clock Spectrum](docs/media/sand-clock-spectrum.jpg) | ![Sand Clock Mandala](docs/media/sand-clock-mandala.jpg) |
| Sand Clock Dust Devil | Sand Clock Spectrum | Sand Clock Mandala |

The sand clocks are toys to play with. The cursor never clicks, so they read
its motion: the time breaks into sand wherever the cursor passes and pours
back, circling stirs a vortex, and a quick side to side shake blows the clock
apart for a moment. They hear beats, drops and silence too. Ten are built
around play: Ferrofluid is black magnetic fluid the cursor pulls into spikes;
Excavation hides relics under sand for the cursor to brush off; Zen is a garden
it rakes; Foundry fuses sand into circuit traces that beats run along; Swarm is
nanobots that turn into a live waveform with music; Shore keeps glowing
footprints until a wave takes them; Glass gathers dust in front of a neon city
for the cursor to wipe; Dust Devil raises a whirlwind where the cursor rests;
Spectrum pours sand into equalizer tubes the cursor blows apart; Mandala repeats
every stroke round the time and sweeps it all into the new minute.

Event Horizon through Silicon are solid 3D: a perspective camera,
depth-tested triangles and ray-traced spheres, shaded with glyphs. Several draw the machine itself, read
from `/proc`: Solar System and Load Canyon show per-core CPU load, memory and
swap; Neon Avenue lights its windows and fills its sky lanes with CPU load;
Packet Grid turns network traffic into pulses of light, downloads running at
you and uploads away; Silicon raises and heats one core per CPU, fills its
memory chips with use and sends disk and network traffic along its traces. All
three answer the music and the cursor: it steers the flight down the avenue
and scans the facade it points at, marks the grid's floor and draws packets
in, and turns the board to name the core it rests on. Event Horizon swallows
the rocks and star dust the cursor throws in, and each one it eats flares the
photon ring.

In the four journeys (Neon City, Vector Highway, Circuit Run and Sunset Drive)
the cursor brings what it rests on into focus: in Neon City the tower under it
wakes, with a scan line climbing its windows and its name over the roof; on the
other roads a palm, a cactus, a sign, a prism, a ridge or a patch of moon
ground lights up, framed, with its name or altitude over it. Every beat sends a
ring of light out from the cursor. Load Canyon turns almost all the way round
with the cursor, so the newest relief can be watched from afar, and Abyss keeps
three shoals: silver fish, large golden ones and glowing lanternfish.

## How it works

Each live background is a program that draws its own layer surface on the
bottom layer, behind the windows and above the regular wallpaper. Nothing is
converted to video. A supervisor runs it as the `omarchy-ambient` user unit
and:

- starts one program per monitor (or one in total), and follows monitors
  being plugged in and out;
- pauses OWE while a live background runs, and resumes it afterwards;
- freezes a monitor's program with SIGSTOP while the monitor is off, shows
  a fullscreen window or is covered edge to edge by tiled windows, and while
  the session is locked, so a background nobody sees costs nothing. With
  the optional [omarchy-hyprland-ambient](docs/hyprland-plugin.md) plugin
  Hyprland itself says how much of each output shows, floating windows and
  bars included, and stops redrawing and re-blurring the parts of a running
  scene that opaque windows hide;
- on battery, does what Style > Background > On Battery says: Full, 20 FPS
  (the default; only the scenes slow down) or Turn Off, and sends a
  notification when unplugging or plugging in changes what you see;
- restarts a program that dies, and gives up on one that keeps dying;
- remembers the active live background in `~/.config/omarchy/ambient/background.conf` and restores it automatically on the next login (`omarchy-ambient restore`);
- ends and clears the saved choice when you run `omarchy-ambient stop` or set an ordinary background or theme.

### Video wallpapers without GL (zero-`mpv` `vdirect`)

Video wallpapers, screensavers, intros, GIFs, and selector previews play in `omarchy-ambient-vdirect`, a single C process linking only `wayland-client`, `libva`, `libdav1d`, `zlib`, and a slim static FFmpeg build — **no `libmpv`, no EGL, no GL, no PipeWire at link time** (EGL and PipeWire load via `dlopen` only on paths that need them):

- **Path A (`vaapi-nv12`)**: zero-copy decoder dmabuf scanout when the compositor samples NV12 on layer surfaces (`hyprctl ambient caps` reports `nv12_ext=1` with [omarchy-hyprland-ambient](docs/hyprland-plugin.md), which also adds per-surface RGB10_A2 HDR color-management blit so SDR videos never look washed out on HDR displays). Runs at **7–12 MiB PSS** on Intel HD 4000 and **10 MiB PSS** on Apple Silicon with `ambient.so`.
- **Path B (`vaapi-vpp`)**: single hardware VideoProc pass to BGRX on stock Intel/AMD compositors.
- **Path C (`lazy-egl`)**: on-demand `dlopen` EGL/GLES2 YUV upload on Apple Silicon stock Hyprland (**34–37 MiB PSS** vs **147–151 MiB** with `libmpv`).
- **Path D (`wl_shm`)**: CPU decode (`libdav1d` AV1, H.264, HEVC, VP8/VP9, native GIF/APNG) into `wl_shm` with **zero NVIDIA/CUDA/VAAPI touch** on NVIDIA hosts (**37.9 MiB PSS** on RTX 3070 Ti vs **335.8 MiB** `libmpv`, 0 Xid).
- **On-demand audio (`dlopen` PipeWire)**: clips with `audio=on` play synchronized audio via `libpipewire` loaded only when unmuted (**38–40 MiB PSS** on Apple Silicon, **50.5 MiB** on NVIDIA, `0` `libmpv` maps).
- **Exact tile damage (`tile_damage.h`)**: looping clips compute a tiny 64 px tile-change map once at idle priority so Hyprland only redraws and re-blurs tiles that actually move (`OMARCHY_AMBIENT_VDIRECT_TILE_DAMAGE=0` disables it).
- **Zero-restart IPC `load` hot-swap**: switching themes with video loops swaps clips in place inside the same `vdirect` process (verified across **12 consecutive video themes** on a 2012 Mac mini with 0 restarts and 0 stalls).

To leave FFmpeg's shared libraries out of the process too, build the slim
static FFmpeg it needs once (it downloads only when asked) and link it:

```sh
video/build-slim-ffmpeg.sh --fetch        # or --src ffmpeg-7.1.1.tar.xz
make SLIM_FFMPEG_DIR=build/slim-ffmpeg
```

The slim build is configured with `--enable-small` and `-Os` with function
and data sections, the engine is linked with `--gc-sections`, and the
script patches FFmpeg's H.264 decoder (idempotently, in its own copy of the
sources) to split packets with small padding when a VAAPI device decodes,
as FFmpeg's HEVC decoder already does: no per-frame slice copy into a
256 KiB RBSP buffer.

### Performance & optimization (`v0.8.1`, 100% Zero-Python)

Measured live across **all 12 reachable distinct Apple Silicon models in the Omarchy Mac Lab** (A18 Pro MacBook Neo, M1, M1 Pro Dual-4K, M2 Air/13″/Pro/Max, M3 Air/Pro, M4 Base/Pro/Max), **Mac mini Late 2012** (`1920×1080@60Hz`, 1.8 GiB RAM, Intel HD 4000), **MacBook Pro 2015** (`2560×1600@59Hz`, Iris 6100, 8 GB), **Apple M2 Pro 16″** (`3456×2234@120Hz`), and **NODE** (`AMD Ryzen 9 5900X`, 32 GiB, `x86_64` CPU-only) (`omarchy-ambient 0.8.1` **100% zero-Python C11/C++17** + `omarchy-ttfx-layer` zero-GTK4 + optional [`omarchy-hyprland-ambient`](docs/hyprland-plugin.md)):

![1:1 Stock OWE vs omarchy-ambient v0.8.1 (Zero-Python)](docs/benchmarks/v081-owe-vs-ambient-1to1.png)

#### 1:1 Head-to-Head: Stock OWE vs `omarchy-ambient v0.8.1` (16 Physical Machines, Identical Stock Media)

Measured back-to-back on the exact same stock Omarchy theme files (`2-waves.webp`, `1-totoro.mp4`, `1-cosmic.mp4`, `1-color-fade.mp4`, `intros/1-totoro.mp4`) and `owe pause` — comparing total kernel-accounted process-tree PSS (`owed`+`owe-render` vs `omarchy-ambient`+`vdirect`), CPU%/GPU%, and `wait4` 10-run median CLI/selector latency (`12/12` Mac Lab GUI runs passed `4/4` with `hotswap_same_pid`, `py_files=0`, and `CLEANUP_LEFTOVER_PROCS=none`):

| Machine (Arch / RAM / Display) | Evidence / Job ID | Still (`2-waves`) OWE → Amb | Video 1 (`1-totoro`) OWE → Amb | Video 2 (`1-cosmic`) OWE → Amb | Video 3 (`1-color-fade`) OWE → Amb | Paused OWE → Amb | Intro (`1-totoro`) OWE → Amb | Selector `preview-list` Py → C++17 |
|---|---|---|---|---|---|---|---|---|
| **MacBook Neo (`neo2`, A18 Pro)** (8 GB, 2408×1506@59Hz) | `j1219-092655-455e` | `85.3` → **`0.0 MiB`** | `190.7` → **`47.7 MiB`** (**4.0×**) | `143.9` → **`48.1 MiB`** (GPU `32.4→22.9%`) | `107.4` → **`40.0 MiB`** | `107.5` → **`34.0 MiB`** | `6.87` → **`5.69 s`** | `38.09` → **`2.87 ms`** (**13.3×**) |
| **M1 MBP 13″** (16 GB, 2560×1600@60Hz) | `j1219-092600-abb3` | `85.1` → **`0.0 MiB`** | `192.3` → **`48.0 MiB`** (**4.0×**) | `146.7` → **`48.4 MiB`** (`1.4→0.4%` CPU) | `109.2` → **`40.2 MiB`** | `109.2` → **`34.3 MiB`** | `6.61` → **`5.71 s`** | `32.23` → **`1.65 ms`** (**19.5×**) |
| **M1 Pro 14″ Dual-4K** (16 GB, 3K@120Hz + 4K@60Hz) | `j1219-112656-0118` | `85.6` → **`0.0 MiB`** | `191.8` → **`47.3 MiB`** (**4.1×**, GPU `1.6→0.5%`) | `142.9` → **`47.8 MiB`** (`2.0→0.8%` CPU) | `108.1` → **`39.7 MiB`** | `108.1` → **`33.6 MiB`** | `6.61` → **`5.67 s`** | `32.90` → **`1.96 ms`** (**16.8×**) |
| **M2 Air 15″** (8 GB, 2880×1864@59Hz) | `j1219-082959-17ef` | `87.3` → **`0.0 MiB`** | `195.8` → **`48.9 MiB`** (**4.0×**) | `147.0` → **`49.4 MiB`** (`1.2→0.6%` CPU) | `109.5` → **`41.0 MiB`** | `109.5` → **`35.1 MiB`** | `6.81` → **`5.69 s`** | `28.95` → **`1.38 ms`** (**21.0×**) |
| **M2 MBP 13″ Touch Bar** (16 GB, 2560×1600@60Hz) | `j1219-085138-656a` | `87.5` → **`0.0 MiB`** | `192.6` → **`49.1 MiB`** (**3.9×**) | `144.4` → **`49.7 MiB`** (`1.2→0.8%` CPU) | `105.4` → **`41.6 MiB`** | `105.4` → **`35.6 MiB`** | `6.63` → **`5.68 s`** | `29.40` → **`1.36 ms`** (**21.6×**) |
| **M2 Pro 14″** (16 GB, 3024×1964@120Hz) | `j1219-083009-a2eb` | `88.2` → **`0.0 MiB`** | `196.5` → **`49.1 MiB`** (**4.0×**) | `148.8` → **`50.1 MiB`** (`1.8→0.6%` CPU) | `110.4` → **`41.8 MiB`** | `110.4` → **`35.8 MiB`** | `6.81` → **`5.73 s`** | `46.26` → **`3.45 ms`** (**13.4×**) |
| **M2 Max 16″** (32 GB, 3456×2234@120Hz) | `j1219-085128-ca16` | `85.6` → **`0.0 MiB`** | `190.8` → **`47.3 MiB`** (**4.0×**) | `143.2` → **`47.8 MiB`** (`1.2→1.0%` CPU) | `106.2` → **`39.8 MiB`** | `106.2` → **`33.8 MiB`** | `6.81` → **`5.68 s`** | `45.52` → **`3.41 ms`** (**13.3×**) |
| **M3 Air 13″** (16 GB, 2560×1664@60Hz) | `j1219-092611-5520` | `86.6` → **`0.0 MiB`** | `192.0` → **`47.8 MiB`** (**4.0×**) | `143.8` → **`48.3 MiB`** | `106.9` → **`40.0 MiB`** | `107.0` → **`34.0 MiB`** | `6.63` → **`5.65 s`** | `25.54` → **`1.20 ms`** (**21.3×**) |
| **M3 Pro 14″** (18 GB, 3024×1964@120Hz) | `j1219-092621-2bca` | `87.6` → **`0.0 MiB`** | `193.0` → **`49.4 MiB`** (**3.9×**) | `146.3` → **`50.0 MiB`** | `108.9` → **`41.8 MiB`** | `108.9` → **`35.9 MiB`** | `6.85` → **`5.66 s`** | `41.00` → **`2.64 ms`** (**15.5×**) |
| **M4 Base 14″** (16 GB, 3024×1964@120Hz) | `j1219-092632-55ef` | `88.0` → **`0.0 MiB`** | `193.7` → **`49.5 MiB`** (**3.9×**) | `146.9` → **`50.3 MiB`** | `109.2` → **`42.1 MiB`** | `109.3` → **`36.2 MiB`** | `6.81` → **`5.68 s`** | `36.54` → **`2.58 ms`** (**14.2×**) |
| **M4 Pro 16″** (48 GB, 3456×2234@120Hz) | `j1219-085146-995e` | `84.5` → **`0.0 MiB`** | `190.1` → **`46.6 MiB`** (**4.1×**) | `143.1` → **`46.9 MiB`** (`1.2→0.4%` CPU) | `106.1` → **`38.8 MiB`** | `106.2` → **`32.9 MiB`** | `6.81` → **`5.65 s`** | `24.96` → **`1.60 ms`** (**15.6×**) |
| **M4 Max 16″** (36 GB, 3456×2234@120Hz) | `j1219-092642-3e21` | `86.7` → **`0.0 MiB`** | `191.9` → **`47.8 MiB`** (**4.0×**, CPU `1.8→0.4%`) | `145.0` → **`48.2 MiB`** | `107.0` → **`40.2 MiB`** | `107.0` → **`34.2 MiB`** | `6.61` → **`5.65 s`** | `24.71` → **`1.58 ms`** (**15.6×**) |
| **M2 Pro 16″ (5 tiled windows + `ambient.so`)** | Live local (`aarch64`) | `65.5` → **`11.4 MiB`** | `103.6` (`8.9%` CPU) → **`17.5 MiB`** (**`0.0%` CPU**) | `112.2` (`7.9%` CPU) → **`10.9 MiB`** (**`0.0%` CPU**) | `78.5` (`8.5%` CPU) → **`10.9 MiB`** (**`0.0%` CPU**) | `78.6` → **`11.0 MiB`** | — *(occluded)* | `48.19` → **`9.88 ms`** (**4.9×**) |
| **MBP 2015** (Iris 6100, 8 GB, 2560×1600@59Hz) | Live local (`x86_64`) | `68.9` → **`0.0 MiB`** | `173.1` (`11.1%` / `63%` GPU) → **`24.5 MiB`** (**`3.0%` / `31%`**) | `124.5` (`10.4%` / `64%`) → **`25.3 MiB`** (**`3.7%` / `30%`**) | `88.9` (`9.5%` / `33%`) → **`21.3 MiB`** (**`2.8%` / `25%`**) | `88.9` → **`14.5 MiB`** | `7.07` → **`5.68 s`** | `79.29` → **`5.81 ms`** (**13.6×**) |
| **Mac mini 2012** (HD 4000, 1.8 GiB, 1080p@60Hz) | Live local (`x86_64`) | `0.9` → **`0.0 MiB`** | `171.2` (`26.1%` / `84%` GPU) → **`12.1 MiB`** (**`2.0%` / `15%`**) | `82.6` (`13.1%` CPU) → **`12.2 MiB`** (**`2.9%` CPU**) | `47.5` (`9.1%` CPU) → **`11.6 MiB`** (**`2.6%` CPU**) | `47.5` → **`9.2 MiB`** | `7.03` → **`5.83 s`** | `104.08` → **`9.49 ms`** (**11.0×**) |
| **NODE** (Ryzen 9 5900X, 32 GB, CPU-only) | Local `wait4` (`x86_64`) | — *(no GPU run)* | `owe-render`: 11 libs (`libmpv`+`libEGL`+`libav*`) vs `vdirect`: 0 EGL/mpv | — | — | — | — | `42.10` → **`4.08 ms`** (**10.3×**) |

*Honest trade-off:* Stock `/usr/bin/owe status` (resident C daemon socket) replies in `0.16–1.52 ms` vs Ambient's stateless Bash shim `7.5–32.9 ms` — the explicit trade-off for **0.0 MiB idle RAM** on static wallpapers. Peak selector RSS drops from **19.1–24.0 MiB** (Python) to **3.1–5.2 MiB** (C++17), with **10×–58×** latency speedup across `--preview-list`, `--list-themes`, and `--energy-saver-get` (down to **`0.37 ms`** on M3 Air).

### Reversed boot-intro shutdown/reboot outro (opt-in)

Turn on a smooth reversed playback of the current wallpaper's theme intro when rebooting or shutting down (closes windows first, plays the reversed intro at configurable speed—default `1.5×`, pre-cached in `~/.cache/omarchy-ambient/outros` with a 150 MiB LRU cap so shutdown itself never blocks—and hands off straight into Omarchy's `ShutdownCover` → Plymouth with zero black flash):

```sh
omarchy-ambient outro on          # enable at 1.5x (reversible ~/.local/bin/omarchy-system shim)
omarchy-ambient outro preview     # watch the exact choreography live without rebooting
omarchy-ambient outro speed 2.0   # adjust playback speed (0.5..4.0)
omarchy-ambient outro off         # disable and remove the shim
```

![omarchy-ambient v0.8.0 Performance Breakthrough](docs/benchmarks/v080-evolution-deck.png)

![Omarchy Mac Lab 10-Model Apple Silicon Matrix](docs/benchmarks/v080-maclab-10models.png)

#### Headline `v0.8.0` wins (real hardware, 0 capability loss)

| Subsystem | Legacy / Before | Now (`v0.8.0`) | Gain |
|---|---|---|---|
| **Video wallpaper (`vdirect`, zero `libmpv`)** | 147–151 MiB (Mac) · 335.8 MiB (NVIDIA) | **7–12 MiB** (HD 4000) · **10 MiB** (Mac + `ambient.so`) · **34–37 MiB** (stock Mac) · **37.9 MiB** (NVIDIA, 0 Xid) | **−76% to −97% RAM** |
| **Unmuted video + PipeWire (`dlopen`)** | 335.8 MiB (`libmpv`) | **37.6–39.9 MiB** (10/10 Macs) · **50.5 MiB** (NVIDIA) | **−85% to −88% RAM** |
| **Native GLES 3.0 3D & custom `.frag` shaders** | ~265 MiB (WebKitGTK) | **19–23 MiB PSS** (`0.0–0.5%` CPU) | **−92% RAM** |
| **Occluded HTML WebKit (cgroup2 zram reclaim)** | 262–268 MiB active (0 reclaim) | **28–32 MiB PSS** (single display, `alive=yes`, `scene_host.pyc`) | **−88% to −89% RAM** |
| **CLI `omarchy-ambient list` (41 scenes)** | ~1,050 ms (fork pipelines) | **28.6–57.6 ms** (Apple Silicon) · **54.6 ms** (NODE) · **124.1 ms** (2012 Mac mini) | **8.5× to 17× faster** |
| **SVG Parallax (`kyoto-nocturne`) cold → warm** | 1.55 s cold / 265 MiB WebKit | **0.15 s warm** (`#120+#121` HiDPI cache: **0 misses on 10/10 Macs + mini**), **22–24 MiB PSS** | **10.3× faster · −91% RAM** |
| **TTFx ASCII scenes (`ttfx-bg-rs`, zero-GTK4)** | GTK4 default build + `powerprofilesctl` | **30–32 MiB PSS** (single-display Mac / 31 MiB on 2012 mini), `busctl` power query (**−98% CPU**) | **−8 MiB PSS · −60 ms startup** |
| **Native GIF / APNG (`vdirect`)** | 335.8 MiB (`libmpv`) | **5.1 MiB PSS** (NODE) | **−98.5% RAM** |

#### Omarchy Mac Lab — 10-Model Apple Silicon Qualification (`v0.8.0`, `140/140 PASS`)

Every run is self-cleaning (`0` packages installed, `0` QML selector errors, `0` duplicate SVG `#120+#121` cache misses across all 10 models):

| Model (RAM) | Mac Lab Job ID | CLI `list` | SVG Cache | Video `vdirect` (`mpv=0`) | PipeWire `dlopen` | `.frag` GLES3 | HTML WebKit (`pyc=1` → occl.) | SVG / GL / TTFx PSS |
|---|---|---|---|---|---|---|---|---|
| **MacBook Neo** (8 GB) | `j1218-192316-5e01` | 34.3 ms | 8→8 (0 miss) | 34 MiB (1.5% CPU) | 38.3 MiB | 20 MiB | 264 → **28 MiB** (−89%) | 23 / 21 / 30 MiB |
| **M1 Pro 14″** (16 GB, 2-mon 3K+4K) | `j1218-192317-9ca6` | 42.6 ms | 7→7 (0 miss) | 34 MiB (1.0% CPU) | 37.7 MiB | 37 MiB | 383 → 218 MiB *(eDP recl.)* | 41 / 38 / 54 MiB |
| **M2 Air 15″** (8 GB) | `j1218-192316-5df0` | 53.8 ms | 7→7 (0 miss) | 35 MiB (1.5% CPU) | 39.3 MiB | 20 MiB | 267 → **32 MiB** (−88%) | 23 / 21 / 31 MiB |
| **M2 MBP 13″ Touch Bar** (16 GB) | `j1218-192318-5235` | 39.1 ms | 7→7 (0 miss) | 35 MiB (1.0% CPU) | 39.3 MiB | 22 MiB | 267 → **32 MiB** (−88%) | 23 / 21 / 31 MiB |
| **M2 Pro 14″** (16 GB) | `j1218-192319-47ba` | 56.7 ms | 7→7 (0 miss) | 37 MiB (1.0% CPU) | 39.2 MiB | 22 MiB | 267 → **32 MiB** (−88%) | 23 / 21 / 31 MiB |
| **M2 Max** (32 GB) | `j1218-192319-d996` | 35.0 ms | 7→7 (0 miss) | 35 MiB (1.0% CPU) | 37.6 MiB | 21 MiB | 263 → **28 MiB** (−89%) | 21 / 20 / 30 MiB |
| **M3 Air 13″** (16 GB) | `j1218-192320-5f92` | 35.4 ms | 8→8 (0 miss) | 35 MiB (1.0% CPU) | 38.0 MiB | 19 MiB | 264 → **28 MiB** (−89%) | 22 / 21 / 30 MiB |
| **M3 Pro 14″** (18 GB + `ambient.so`) | `j1218-192320-030f` | **28.6 ms** | 8→8 (0 miss) | **10 MiB** (0.0% CPU) | 39.6 MiB | 22 MiB | 267 → **31 MiB** (−88%) | 24 / 21 / 32 MiB |
| **M4 Base 14″** (16 GB) | `j1218-192320-fe70` | 57.6 ms | 8→8 (0 miss) | 37 MiB (1.0% CPU) | 39.9 MiB | 23 MiB | 268 → **32 MiB** (−88%) | 24 / 22 / 32 MiB |
| **M4 Max 16″** (36 GB + `ambient.so`) | `j1218-192320-cafc` | 31.9 ms | 8→8 (0 miss) | **10 MiB** (0.0% CPU) | 38.2 MiB | 20 MiB | 262 → **29 MiB** (−89%) | 23 / 21 / 30 MiB |

#### Legacy & mid-tier Intel qualification (`0.7.3` → `0.7.4` → `0.8.0`)
| Hardware & Scene | Before | Now (`0.7.4 / 0.5.2 / 0.1.3`) | Improvement |
|---|---|---|---|
| **Mac mini 2012 (1.8 GiB, HD 4000)** · `ttfx:abyss` (`auto`) | 21.1 % CPU · 97.9 % GPU · 64 °C | **5.5 % CPU · 32.7 % GPU · 53 °C** *(15 fps)* | **−74 % CPU · −67 % GPU · −11 °C** |
| **Mac mini 2012 (1.8 GiB, HD 4000)** · `web:crystal-drift` | 56.0 % CPU · 65.0 % GPU · 236.3 MB PSS · 60 °C | **9.7 % CPU · 27.4 % GPU · 227.8 MB PSS · 52 °C** | **−83 % CPU · −58 % GPU · −8.5 MB PSS** |
| **Mac mini 2012 (1.8 GiB, HD 4000)** · `svg:kyoto-nocturne` | 665.7 MB `MemAvail` · serial EGL | **740.4 MB `MemAvail` · 22.6 % GPU · 100 % EGL overlapped** | **+74.7 MB free RAM · −102 ms startup** |
| **MacBook Pro 2015 (Iris 6100, 60 Hz)** · `ttfx:abyss` (`auto`) | 27.3 % CPU · 55.2 % GPU · 60 fps · 74 °C | **11.8 % CPU · 26.9 % GPU · 30 fps (0 judder) · 67 °C** | **−57 % CPU · −51 % GPU · −7 °C** |
| **MacBook Pro 2015 (Iris 6100, 60 Hz)** · `svg:kyoto-nocturne` | 4.1 % CPU · 9.3 % Hypr · 54.7 % GPU · 81 °C | **0.8 % CPU · 2.0 % Hypr · 12.5 % GPU · 64 °C** | **−80 % CPU · −77 % GPU · −17 °C** |
| **MacBook Pro 2015 (Iris 6100, 60 Hz)** · `web:crystal-drift` | 33.6 % CPU · 36.3 % GPU · 231.4 MB PSS · 88 °C | **7.4 % CPU · 18.2 % GPU · 216.7 MB PSS · 66 °C** | **−78 % CPU · −50 % GPU · −14.7 MB · −22 °C** |
| **Apple M2 Pro (`aarch64`, 120 Hz)** · `936×279` producer | `v0.5.1` | **`neon-avenue` 0.50 ms · `abyss` 0.60 ms · `silicon` 3.16 ms** | **<6–7.2 % of 120 Hz frame budget** |

#### Working desktop & idle footprint (`cursor_over_window: true`, tiled windows, Apple M2 Pro)
| Workload | Before (`0.7.2 / 0.5.0 / 0.1.1`) | Now (`0.7.4 / 0.5.2 / 0.1.3`) | Reduction |
|---|---|---|---|
| **Native GPU scene** (`sand-clock-glass`, `936×279`) | 44.9 % CPU · 77.9 MB PSS · 3.66 W GPU · Hyprland 10.1 % | **4.0 % CPU · 49.0 MB PSS · 0.71 W GPU · Hyprland 4.4 %** | **−91 % CPU · −37 % PSS · −81 % GPU W** |
| **WebKitGTK Three.js** (`crystal-drift`) | 16.0 % CPU · 364.5 MB PSS · 1.65 W GPU | **8.5 % CPU · 220.6 MB PSS · 0.59 W GPU** | **−47 % CPU · −40 % PSS · −64 % GPU W** |
| **Native SVG Parallax** (`kyoto-nocturne`, 120 Hz FULL) | — | **1.4 % CPU · 34.9 MB PSS · 0.415 W GPU** | **6.3× less RAM vs WebKitGTK** |
| **Quickshell Selector** (closed) | 429.9 MB PSS | **389.5 MB PSS** *(Loader unloaded 400 ms after close)* | **−40.4 MB PSS** |
| **Covered (`visible < 5 %` with plugin)** | 0.0 % (`SIGSTOP`) | **0.0 % (`SIGSTOP`, 0 Hz plugin timer wakeups)** | **0 wakes/s** |

#### FULL 120 Hz active CPU (`936×279` = 261,144 cells, `TTFX_BG_REST_FPS=0`, Apple M2 Pro)
| Scene | Before (CPU rasterizer) | Now (GLES 3.0 Pass-1 + `CellPlane`) | Speedup | Visual parity (GPU test) |
|---|---|---|---|---|
| **`neon-avenue`** | 118.9 % CPU | **31.7 % CPU** *(110 fps)* | **3.8× less CPU** | 99.87 % cells (±2 LSB), 48.1 dB |
| **`load-canyon`** | 84.0 % CPU | **25.2 % CPU** *(111 fps)* | **3.3× less CPU** | 99.95 % cells (±2 LSB), 56.7 dB |
| **`abyss`** | 102.2 % CPU | **54.7 % CPU** *(118 fps)* | **1.9× less CPU** | 99.96 % cells (±2 LSB), 60.7 dB |
| **`event-horizon`** | 86–90 % CPU *(0.4.2)* | **13.9 % CPU** *(115 fps)* | **6.3× less CPU** | 99.94 % pixels, 57.7 dB |
| **`sand-clock-glass`** | 111.2 % CPU *(4.11 ms/f)* | **52.5 % settling / 0.065 ms settled** | **63.4× settled** | 100 % bit-exact (60 frames) |

Works across **Apple Silicon (Asahi AGX)**, **NVIDIA** (`dlopen` NVML with Optimus D3cold guard), **Intel** (RC6), and **AMD/ATI** (`gpu_busy_percent`):
- **GLES 3.0 GPU Pass-1 Cell-Mesh Engine**: offloads `event-horizon`, `load-canyon`, `neon-avenue`, and `abyss` into a portable pre-projected (`clip w = 1`, zero `noperspective`) hardware triangle + fragment pass writing directly into the `cols×rows` cell FBO with `DEPTH_COMPONENT24` invalidated for TBDR GPUs and automatic CPU fallback (`TTFX_BG_SCENE_CPU=1`).
- **Zero-scatter `CellPlane` handoff & incremental sand shading**: dense scenes swap pre-packed RGBA planes + per-row `u64` digests in O(1) (`fill` `1,273 µs → 39 µs`), `DirectCell` is compacted 40 B → 16 B, and `sand-clock-glass` updates only dirty cells bit-identically.
- **Native GLES 3.0 SVG Parallax Engine**: forked `memfd` rasterizer + OKLab dark/light theme tokens + `opaque_visible_rects` scissor culling + workspace glide spring (`0 %` CPU when occluded or settled).
- **Compositor damage & rest-aware blur** (with `omarchy-hyprland-ambient`): clips background damage to visible strips, recomputes blur only where changes touch blur readers, throttles to `blur_fps_rest = 3` while working in windows, and disarms idle timers completely when covered/off/locked.

## Usage

```sh
omarchy-ambient list                    # the sources, as menu rows
omarchy-ambient start screensaver       # start one, in the background
omarchy-ambient start amiga             # pick a demo first
omarchy-ambient status                  # what is running, or "none"
omarchy-ambient status --verbose        # source, engine, plugin or fallback, battery, each output
omarchy-ambient restore                 # restart the last saved live background (idempotent)
omarchy-ambient stop
```

### In Omarchy's menus

Omarchy releases that know about omarchy-ambient offer live backgrounds
and screensavers by themselves. On the others, one command turns
**Style › Background** into a submenu (Theme, Screensaver, Amiga Demos when
installed, Random), where **Screensaver** opens the selector with live
previews straight away, adds **Set ASCII Scenes …** to the screensaver menu,
and routes the idle screensaver through omarchy-ambient:

```sh
omarchy-ambient install     # menu rows, and the idle service routed
omarchy-ambient installed   # menu=yes|no|native idle=yes|no|native
omarchy-ambient remove      # Omarchy's own menu and idle service back
```

The rows go between two marked lines in
`~/.config/omarchy/extensions/omarchy-menu.jsonc`, and nothing else in that
file changes. The idle service is cloned into
`~/.config/omarchy/plugins/omarchy-ambient.idle`, because Omarchy's idle
service runs its own screensaver launcher by a path no user file can
override. The selector lists every scene by itself, so a new source needs no new row.

### As the screensaver

```sh
omarchy-ambient screensaver --set amiga   # use it at the idle timeout
omarchy-ambient screensaver               # run it now; any activity ends it
omarchy-ambient screensaver --get         # the selected one, or "text"
omarchy-ambient screensaver --set text    # back to Omarchy's own
```

### Behind windows

```sh
omarchy-ambient freeze on                 # stop while windows leave only the gaps
omarchy-ambient freeze off                # keep moving in the gaps (the default)
```

`R` in the background selector does the same. Where nothing of a background can
be seen (a fullscreen window, the lock screen, a screen that is off) it always
stops, and with the energy saver on (`E`) native scenes draw 10 frames a second
in the gaps.

### On battery

```sh
omarchy-ambient battery --get             # full, 20fps (the default) or off
omarchy-ambient battery --set off         # pause backgrounds until the charger is back
```

The choice is kept in `~/.config/omarchy/ambient/battery.conf` and holds for
every source; a running background starts again to take it. Without one, a
source's own `on_battery` stands. The menu shows it only where there is a
charger (`omarchy-ambient battery --available`).

A screensaver covers every monitor with the keyboard to itself and the cursor
hidden, ends on the first mouse motion, click, scroll or key, and gives way to
the lock screen. Omarchy's launcher has to hand over to it; see
[docs/omarchy](docs/omarchy/README.md). The design is in
[docs/screensaver-mode.md](docs/screensaver-mode.md).

## Install

Building needs C11 and C++17 compilers (`gcc`/`g++`), `wayland-scanner`,
`wayland-protocols`, `webkit2gtk-4.1` development headers, and `jq`.
With the Qt 6 Quick development files and Qt Shader Tools it also builds the
GPU painter of the selector's previews; without them the previews use Canvas.

```sh
make
make install PREFIX=~/.local
omarchy-ambient selector enable   # link the selector into the Omarchy shell
```

`make install` puts in the program, its sources and scenes, and the background
selector: `omarchy-ambient-select`, the shell plugin it opens, and the scene
posters. `omarchy-ambient selector enable` links that plugin into
`~/.config/omarchy/plugins` and enables it; the selector also does it the first
time it opens. `omarchy-ambient selector disable` takes it back.

Video wallpapers build with `mpv`, `ffmpeg` and `libepoxy` (the libmpv engine)
and `libva` (the zero-GL engine), and play in hardware with the GPU's VAAPI
driver (`intel-media-driver`, `libva-intel-driver` or Mesa's).

At run time it needs **zero Python** — only `bash`, `jq`, `socat`,
`inotifywait` (inotify-tools) and Hyprland. HTML scenes run in the native C11
`omarchy-ambient-web` host over `webkit2gtk-4.1` (which Omarchy ships for
Aether, no `python-gobject`), and the selector runs as the native C++17
`omarchy-ambient-selector` binary. The
Omarchy Effects source and the ASCII scenes need
[omarchy-ttfx-layer](https://github.com/avillagran/omarchy-ttfx-layer) on the
PATH. The package and `install.sh` bring it. Each other source lists what else it needs, and offers to install it the
first time it starts. `packaging/arch/PKGBUILD` builds the package for x86_64
and aarch64.

### Coming from omarchy-bg-live

This was called omarchy-bg-live at first. `make install` removes the old
program, the first run moves `~/.config/omarchy/bg-live` and
`~/.local/share/omarchy-bg-live` over, and `omarchy-ambient install` swaps the
old menu rows and idle clone for the new ones. `omarchy-ambient omarchy
install|uninstall|status` still work.

## Tests

```sh
make test
```

`test/hardware` checks it all on a real Hyprland session, with nobody at the
keyboard (a virtual pointer and `wtype` stand in for the user). They draw on
the screen, so run them where nobody is working:

```sh
make -C test/hardware
test/hardware/screensaver-check.sh amiga 20   # every input ends it, nothing reaches the window under it, 20 cycles
test/hardware/background-check.sh amiga       # bottom layer, frozen under fullscreen and the screensaver
test/hardware/trial-idle.sh install .         # route the real idle cycle through a checkout (undo with undo)
```

## License

MIT. `vendor/gtk4-layer-shell` is gtk4-layer-shell 1.3.0 by Sophie Winter,
also MIT; see its LICENSE.
