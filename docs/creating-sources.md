# Creating a live background

A live background is any program that draws behind your windows: a terminal
effect, an emulator running a demo, a shader, a game in attract mode, a
dashboard. `omarchy-ambient` runs it, gives it an output to cover, and freezes
it whenever nobody can see it.

Each live background comes from a **source**: a directory with a
`source.conf` and an executable called `run`. Put your own in
`~/.config/omarchy/ambient/sources/<id>/` and it shows up in
**Style › Background**, next to the bundled ones. A source can also be a
screensaver; see [Screensavers](#screensavers).

## Your first source in two minutes

Matrix rain from `cmatrix`, behind your windows:

```sh
mkdir -p ~/.config/omarchy/ambient/sources/matrix
cd ~/.config/omarchy/ambient/sources/matrix

cat > source.conf <<'EOF'
name=Matrix
icon=󰘦
description=Falling green characters
needs=cmatrix kitty
packages=cmatrix kitty
EOF

cat > run <<'EOF'
#!/bin/bash
exec kitty +kitten panel --edge=center --layer=bottom --focus-policy=not-allowed \
  --output-name="$OMARCHY_AMBIENT_OUTPUT" cmatrix -b
EOF
chmod +x run

omarchy-ambient check .
omarchy-ambient start matrix
```

`omarchy-ambient stop`, choosing a theme, or setting an ordinary background
ends it.

## The directory

| File | Required | What it does |
| - | - | - |
| `source.conf` | yes, unless it is an HTML scene | Name, icon and behavior; see below |
| `run` | yes, unless it is an HTML scene | Draws the background. Runs in the foreground until it is told to stop |
| `index.html` | for an HTML scene | The page to draw; see [HTML and Three.js scenes](#html-and-threejs-scenes) |
| `prepare` | no | Runs once before every start, before `pick`. Use it to download or build what `run` needs, and exit early when it is already there |
| `pick` | no | Lets the user choose what to show (a demo, a level, a color). Prints the choice on stdout; printing nothing cancels |

The directory name is the source's id: lowercase letters, digits and dashes.
A source in `~/.config/omarchy/ambient/sources` replaces a bundled source with
the same id. Sources are looked for there, then in `~/Wallpapers/Web` (see
[Dropping in a page](#dropping-in-a-page)), then among the bundled ones.

## source.conf

Plain `key=value` lines; `#` starts a comment.

| Key | Default | Meaning |
| - | - | - |
| `name` | the id | Shown in the menu |
| `icon` | | A Nerd Font glyph shown next to the name |
| `description` | | Shown in search results |
| `order` | `50` | Lower comes first in the menu |
| `outputs` | `each` | `each`: one `run` per monitor, so each gets its own program. `focused`: one `run`, on the monitor that has focus when it starts. `all`: one `run` that covers every monitor by itself |
| `pause` | `stop` | `stop`: freeze the program with SIGSTOP while it can't be seen. `none`: never freeze it |
| `on_battery` | `20fps` | What to do on battery when the user has not chosen in Style > Background > On Battery, which wins: `full` or `20fps` keep going, `off` treats running on battery as unseen. `run` and `pause` are older names for `20fps` and `off`. The program gets the result as `OMARCHY_AMBIENT_ON_BATTERY`, and TTFx scenes as `TTFX_BG_ON_BATTERY`: they hold 20 fps on battery unless it is `full` |
| `needs` | | Commands the source needs, separated by spaces. `kitty\|ghostty` means either one will do |
| `placements` | `background` | Where it can run: `background`, `screensaver`, or both separated by a space |
| `input` | `dismiss` | As a screensaver. `dismiss`: any activity ends it. `own`: the source takes input itself and ends the screensaver by exiting 0 |
| `packages` | | Packages that provide them. When a need is missing, starting the source offers to install these |

Every other key is a setting of your own. It reaches `prepare`, `pick` and
`run` as `OMARCHY_AMBIENT_SETTING_<KEY>`, so `speed=3` arrives as
`OMARCHY_AMBIENT_SETTING_SPEED=3`. Users change any key, yours included, in
`~/.config/omarchy/ambient/<id>.conf` without touching the source:

```sh
# ~/.config/omarchy/ambient/amiga.conf
outputs=focused
```

## What `run` gets

`run` receives the user's choice (from `pick`, or from
`omarchy-ambient start <id> <choice>`) as its first argument, and this
environment:

| Variable | Value |
| - | - |
| `OMARCHY_AMBIENT_OUTPUT` | The monitor to cover, such as `eDP-1`. Empty when `outputs=all` |
| `OMARCHY_AMBIENT_WIDTH`, `OMARCHY_AMBIENT_HEIGHT` | That monitor's size in pixels |
| `OMARCHY_AMBIENT_SCALE` | Its scale factor |
| `OMARCHY_AMBIENT_REFRESH` | Its refresh rate in Hz, such as `120.0` |
| `OMARCHY_AMBIENT_CHOICE` | The choice again |
| `OMARCHY_AMBIENT_SOURCE`, `OMARCHY_AMBIENT_SOURCE_DIR` | The id and the source's directory |
| `OMARCHY_AMBIENT_DATA` | A directory that persists: `~/.local/share/omarchy-ambient/<id>`. Downloads go here |
| `OMARCHY_AMBIENT_RUNTIME` | A directory for this run only, removed when it ends |
| `OMARCHY_AMBIENT_NAMESPACE` | A layer namespace to use: `omarchy-ambient-<id>` |
| `OMARCHY_AMBIENT_PLACEMENT` | `background` or `screensaver` |
| `OMARCHY_AMBIENT_LAYER` | The layer to draw on: `bottom`, or `overlay` as a screensaver |
| `OMARCHY_AMBIENT_KEYBOARD` | `none`, or `exclusive` as a screensaver |
| `OMARCHY_AMBIENT_SETTING_*` | Your settings |

`prepare` and `pick` get the same variables, except the output and runtime
ones.

### Rules for `run`

- **Stay in the foreground.** Use `exec` for the last command, and don't
  daemonize. When `run` exits, it is restarted; a program that keeps dying
  within ten seconds of starting is given up on after five tries.
- **Draw behind the windows, on the given output.** See the next section.
- **Don't take input.** A background never gets keyboard focus.
- **Expect to be frozen.** With `pause=stop`, the whole process group gets
  SIGSTOP when the output is off or shows a fullscreen window, when windows
  cover all of it (or all but a strip, with `omarchy-ambient freeze on`), when
  the session is locked, and on battery when it is set to `off`, then SIGCONT
  when it is seen again. Most
  programs need nothing for this. Programs that measure time should cope with
  a sudden jump.
- **End on SIGTERM.** Anything still running three seconds later gets SIGKILL.

## Getting a program behind the windows

A Wayland program normally opens a window. A background has to be a layer
surface on the bottom layer instead. There are three ways to get one.

**The program can do it itself.** Kitty's panel kitten draws a terminal on
the bottom layer, on a named output, so any terminal program becomes a
background:

```sh
exec kitty +kitten panel --edge=center --layer=bottom --focus-policy=not-allowed \
  --output-name="$OMARCHY_AMBIENT_OUTPUT" your-program
```

**Anything else goes through `omarchy-ambient layer`.** It preloads a small
library that turns the program's first window into a full-screen layer
surface on `OMARCHY_AMBIENT_OUTPUT`, on the bottom layer, without keyboard
focus:

```sh
exec omarchy-ambient layer mpv --no-audio "av://lavfi:mandelbrot"
SDL_VIDEODRIVER=wayland exec omarchy-ambient layer fs-uae demo.fs-uae
```

The library builds on
[gtk4-layer-shell](https://github.com/wmww/gtk4-layer-shell)'s preload. It
also lets SDL programs (emulators, games) run, which the stock preload
doesn't. Some programs still won't cooperate. This is what has been tried:

| Program | Through `layer` |
| - | - |
| mpv, FS-UAE (SDL), ghostty | Works |
| kitty | Works, but its panel kitten is simpler |
| alacritty | Opens the surface but never starts its command |
| foot | Hangs at startup |

**A program written for this** can create its own layer surface with
gtk4-layer-shell, or any wlr-layer-shell binding, using
`OMARCHY_AMBIENT_OUTPUT` and the `bottom` layer.

## HTML and Three.js scenes

A directory with an `index.html` and no `run` is an HTML scene: omarchy-ambient draws the page itself, with WebKitGTK, which every
Omarchy already has (Aether uses it). It shows up in the carousel next to the
ASCII scenes, takes the same resolution and frame rate keys, and works as the
background and as the screensaver.

```sh
mkdir -p ~/.config/omarchy/ambient/sources/orbit
cd ~/.config/omarchy/ambient/sources/orbit

cat > source.conf <<'CONF'
name=Orbit
icon=󰮊
description=A torus knot turning over the theme's background
placements=background screensaver
fps=30
CONF

cat > index.html <<'PAGE'
<!doctype html>
<style>html, body { margin: 0; height: 100%; } canvas { display: block; width: 100vw; height: 100vh; }</style>
<script type="importmap">{ "imports": { "three": "/_ambient/three/three.module.js" } }</script>
<script type="module">
import * as THREE from 'three'
const theme = window.ambient?.theme ?? {}
const renderer = new THREE.WebGLRenderer({ antialias: true, powerPreference: 'low-power' })
document.body.appendChild(renderer.domElement)
const scene = new THREE.Scene()
scene.background = new THREE.Color(theme.background || '#111')
const camera = new THREE.PerspectiveCamera(50, 1, 0.1, 100)
camera.position.z = 5
const knot = new THREE.Mesh(new THREE.TorusKnotGeometry(1, 0.3, 160, 24), new THREE.MeshNormalMaterial())
scene.add(knot)
function fit() {
  renderer.setPixelRatio(devicePixelRatio)
  renderer.setSize(innerWidth, innerHeight)
  camera.aspect = innerWidth / innerHeight
  camera.updateProjectionMatrix()
}
addEventListener('resize', fit)
fit()
renderer.setAnimationLoop(now => {
  knot.rotation.set(now / 3000, now / 2000, 0)
  renderer.render(scene, camera)
})
</script>
PAGE

omarchy-ambient check .
omarchy-ambient start orbit
```

### Dropping in a page

`~/Wallpapers/Web` is for scenes that need no more than their page, beside
`~/Wallpapers/Videos` and `~/Wallpapers/Images`. Either form is a scene there,
with no `source.conf`:

- a directory with an `index.html`, along with its scripts and textures:
  `~/Wallpapers/Web/aurora/index.html` is the scene `aurora`;
- a single page: `~/Wallpapers/Web/aurora.html` is the scene `aurora`, and it
  may load the other files of `~/Wallpapers/Web`.

The page's `<title>` names it, and it runs at 30 fps, as the background and
as the screensaver. A `source.conf` in the directory overrides any of that,
and the carousel's arrows tune it like any scene, in
`~/.config/omarchy/ambient/<id>.conf`. Ids are letters, digits, dots, dashes
and underscores; a page named otherwise is left out. A scene dropped into the
folder shows up in the open carousel. `OMARCHY_AMBIENT_WEB_DIR` names another
folder.

The page loads from the directory as `ambient://scene/`, so modules,
`fetch()`, textures and models load by relative path, without a server.
Nothing outside the directory is served, links out of it included. Three.js
0.187 comes with omarchy-ambient at `/_ambient/three/three.module.js`, so a
scene works offline. `page=other.html` draws another page of the directory,
and `url=https://…` a remote page instead, which gets nothing from the
directory.

### Keeping it light

WebKit costs CPU time for every frame a page shows, more than the GPU scenes
do, and nothing for a page that doesn't change. omarchy-ambient keeps HTML
scenes to the same budget as the others:

- **Frame rate.** `requestAnimationFrame` runs at most at `fps=` (the
  carousel's + and −; `auto` follows the display's refresh rate), and at 20
  fps on battery unless Style › Background › On Battery says Full. Unplugging
  and plugging in take effect at once, without a restart. Frames that aren't
  due never wake the page: it sleeps on a timer until half a vsync before the
  next one. The bundled scenes start at 30 fps: on a MacBook Pro M2 that
  costs about what an ASCII scene costs at 60.
- **Resolution.** `devicePixelRatio` is the scale the scene draws at.
  `resolution=auto` keeps a 4K screen to about the pixels of a 1440p one.
  While the scene can't hold its frame rate it lowers the scale, a step of √2
  at a time, and climbs back when it has room; it starts from where it
  settled the next time. The carousel's arrows write `auto+N` or `auto-N`,
  which moves the finest level it may reach; a bare number fixes the level.
  A scene follows all this by sizing its canvas by `devicePixelRatio` and
  calling `setPixelRatio` again on `resize`, as the example does.
- **Unseen.** The page, its web process and its network process are frozen
  with the rest whenever the background can't be seen, so they cost nothing
  then.
- **Small.** One garbage collector thread instead of one per core, no page
  cache, no disk cache or cookies (the data store is ephemeral), sound muted,
  and no permission ever granted.

CSS animations, video and `setInterval` loops run outside
`requestAnimationFrame`, so the frame rate limit can't hold them. Animate with
`requestAnimationFrame`, as Three.js and canvas code do.

### What the page gets

`window.ambient`, before any script of the page runs:

| Property | Value |
| - | - |
| `theme` | The current Omarchy theme's colors, as `colors.toml` names them: `background`, `foreground`, `accent`, `blue`, `magenta`… |
| `settings` | Every other key of `source.conf` and the user's `<id>.conf`, as strings |
| `placement` | `background` or `screensaver` |
| `output` | The monitor, such as `eDP-1` |
| `fps` | The frame rate limit now, 0 for none |
| `onBattery` | Whether it runs on battery now |
| `scale` | The factor of the screen's own scale the scene draws at |
| `measuredFps` | The frame rate it reached over the last two seconds |
| `on(event, listener)` | Calls the listener on `fps`, `power` (`{onBattery}`) and `scale` |

The background gets the pointer wherever no window covers it, so
`pointermove` works as on any page. Clicks never take it anywhere: links,
forms and new windows are ignored, and there is no context menu.

Errors of the page reach the log (`journalctl --user -u omarchy-ambient`),
the first twenty of each run. `debug=1` in its settings writes its console
there too and lets the WebKit inspector attach.

### In the carousel

The selected HTML scene runs live in its slice: `omarchy-ambient preview`
draws it in a box over the slice, cut to its slant, at no more than 30 fps
(20 on battery). It starts once the carousel rests on the scene for a moment
and ends as soon as the selection moves on or the carousel closes.

The other slices show the scene's poster: `poster.jpg` (or `.png`, `.webp`) in
its directory, or `<id>.jpg` beside a loose `<id>.html`. A scene without one
gets a poster from its first live preview, kept in
`~/.cache/omarchy-ambient/web/posters` and taken again when the page changes.
A `preview.webm` in the directory plays in the slices instead.
`omarchy-ambient web --poster` saves a frame of the scene to make a poster of
your own; run it from the scene's directory:

```sh
OMARCHY_AMBIENT_SOURCE_DIR=. omarchy-ambient web --poster poster.png 4   # four seconds in
```

## Native `run` sources in the visual selector (`Super+Ctrl+W`)

Any user-created source in `~/.config/omarchy/ambient/sources/<id>/` with a
`source.conf` and an executable `run` automatically appears in the **Animated**
tab of `omarchy-ambient-selector` (`Super+Ctrl+W`) — whether `run` is a shell
script or a compiled binary (C++/Qt Quick 3D, Rust, Godot, SDL, etc.).

- Add `poster.png` (or `.jpg`, `.webp`) in the source directory for its card
  thumbnail, and optionally `preview.webm` or `preview.mp4` for hover previews.
- `placements` controls whether the source appears in background selection,
  screensaver selection, or both.
- Set `hidden=1` or `selector=false` in `source.conf` to keep a helper source
  out of the visual selector.

Example compiled C++/Qt Quick 3D source:

```sh
mkdir -p ~/.config/omarchy/ambient/sources/my-native-3d
cd ~/.config/omarchy/ambient/sources/my-native-3d

cat > source.conf <<'CONF'
name=My Native 3D
icon=󰆧
description=Compiled Qt Quick 3D background
order=30
placements=background screensaver
CONF

cat > run <<'RUN'
#!/bin/bash
exec "$OMARCHY_AMBIENT_SOURCE_DIR/my-native-3d-bin" \
  --output "$OMARCHY_AMBIENT_OUTPUT" \
  --layer "$OMARCHY_AMBIENT_LAYER"
RUN
chmod +x run
```

## Qt Quick and Qt Quick 3D (`.qml`) scenes

A directory with a `scene.qml` (or `main.qml`) and no `run` — or a loose
`<id>.qml` file in `~/Wallpapers/QML` (`OMARCHY_AMBIENT_QML_DIR`) — is a native
QML scene drawn by `omarchy-ambient-qml` on a `wlr-layer-shell` surface. It
appears in the **Native** tab of the selector, runs in `session.slice` with
`SIGSTOP`/`SIGCONT` occlusion pausing, and hot-reloads `colors.toml` live when
the Omarchy theme changes.

If a `.qml` scene imports `QtQuick3D` and `qt6-quick3d` is not installed yet,
`omarchy-ambient check` reports it and starting the scene offers to install
`qt6-quick3d` automatically.

```sh
mkdir -p ~/.config/omarchy/ambient/sources/prism-3d
cd ~/.config/omarchy/ambient/sources/prism-3d

cat > source.conf <<'CONF'
name=Prism 3D
icon=󰆧
description=Rotating Qt Quick 3D torus in the active Omarchy theme colors
placements=background screensaver
fps=60
CONF

cat > scene.qml <<'QML'
import QtQuick
import QtQuick3D

Item {
    anchors.fill: parent

    View3D {
        anchors.fill: parent
        environment: SceneEnvironment {
            clearColor: ambient.theme.background
            backgroundMode: SceneEnvironment.Color
            antialiasingMode: SceneEnvironment.MSAA
        }

        PerspectiveCamera { position: Qt.vector3d(0, 0, 320) }
        DirectionalLight { eulerRotation.x: -35; eulerRotation.y: 25 }

        Model {
            id: cube
            source: "#Cube"
            materials: PrincipledMaterial {
                baseColor: ambient.theme.accent
                roughness: 0.35
                metalness: 0.2
            }
            NumberAnimation on eulerRotation.y {
                from: 0; to: 360; duration: 12000; loops: Animation.Infinite
            }
        }
    }

    Connections {
        target: ambient
        function onResumed(pauseSeconds) {
            // Optional hook after SIGSTOP/SIGCONT occlusion pause
        }
    }
}
QML

omarchy-ambient check .
omarchy-ambient qml --poster poster.png scene.qml
omarchy-ambient start prism-3d
```

### The `ambient` QML context object

Every QML scene receives a root `ambient` object:

| Property / Method | Value |
| - | - |
| `ambient.theme` | Live map from `colors.toml`: `background`, `foreground`, `accent`, `cursor`, `color0`..`color15`, `black`, `red`, `green`, `yellow`, `blue`, `magenta`, `cyan`, `white`, `mode` (`"dark"` / `"light"`). Updates live via `themeChanged` |
| `ambient.settings` | Extra `key=value` entries from `source.conf` and `~/.config/omarchy/ambient/<id>.conf` (lowercased keys) |
| `ambient.output`, `ambient.placement` | Target output name and `"background"` / `"screensaver"` |
| `ambient.rate` | The frames a second it is really asked for, never `0` |
| `ambient.fps`, `ambient.onBattery` | Effective FPS limit (`0` = auto) and battery state. With the energy saver on it is 10 while windows leave less than 5 % of the background to be seen |
| `ambient.width`, `ambient.height`, `ambient.scale` | Surface geometry and device pixel ratio |
| `ambient.clampDelta(dt)`, `ambient.maxDelta` | Clamps frame delta time (default `0.1` s) so animations do not jump |
| `ambient.kept(name, make)` | What the function `make` returns, worked out once and read from the cache since. See below |
| `ambient.resumed(pauseSeconds)` | Signal emitted on `SIGCONT` after occlusion pause |
| `ambient.tick(dt)`, `ambient.time` | Signal emitted once per frame at the frame rate in force (up to 60 with `fps=auto`), with `dt` already clamped, and the seconds of scene time so far. Animate from it rather than from a `NumberAnimation`: it is what makes `fps`, the battery limit and recordings work |
| `ambient.drawn(dt)` | Signal emitted once per frame that reached the screen, with the seconds since the one before. `tick` can stay on time while the GPU is late, so judge speed by this one |
| `ambient.pointer` | `x`, `y` (-1..1 on this output, y up), `inside`, `idleSeconds`; signals `pressed(x, y, button)` and `wheel(steps)`. On Hyprland it also follows the pointer over windows; presses only arrive from the bare desktop, and `buttons` holds those still down |
| `ambient.keys` | The keys of a game, while the desktop itself has the focus: `focused`, `held` and the signal `pressed(key)`: `w a s d up left down right space escape`, by their place on the keyboard. See below |
| `ambient.gamepad` | The first game controller, hot-plugged: `connected`, `name`, `leftX`, `leftY`, `rightX`, `rightY` (-1..1, y up, dead zone applied), `leftTrigger`, `rightTrigger` (0..1), `held` (button names) and the signal `pressed(button)`: `a b x y l1 r1 l2 r2 l3 r3 select start up down left right`. Keyboards and mice are never opened |
| `ambient.load.cpu` | How busy the CPU was over the last second, 0..1 |
| `ambient.audio` | The music that is playing, all 0..1, smoothed and relative to how loud it has been lately: `level`, `bass`, `mid`, `treble`, `kick` (comes up within a tenth of a second on a beat and dies away), `energy` (the mood of the last seconds), `band(i)` for 16 bands from low to high, `spectrum` (the same as a `matrix4x4`: `spectrum[i / 4][i % 4]` in a shader), `playing`, and the signal `beat(strength)`. In silence everything is 0. It needs `pactl` and `parec` (`libpulse`) |

A shape built point by point in JavaScript takes seconds, and leaves the engine
with hundreds of megabytes it does not give back. `ambient.kept` has another
process build it, the first time the scene runs, and keeps the result in
`~/.cache/omarchy-ambient-qml/models`:

```qml
readonly property var body: ambient.kept("body", () => Car.body())
```

`make` may return numbers, strings, booleans, 2D, 3D and 4D vectors, and arrays
and objects of them, and may not depend on the theme, the settings or anything
else that changes while the name stays the same: put it in the name if it does, as
in `"leaves-" + view.quality`. The lists `positions`, `normals`, `uv0s`, `uv1s`
and `indexes` come back as lists of their own type, ready for a `ProceduralMesh`
and read like arrays. A change to any script or `.qml` file of the scene makes
its models again. `omarchy-ambient models` makes those of every scene ahead of
time; the installer and the selector run it in the background.

`ambient.keys` never takes the keyboard from a window. On Hyprland the surface
accepts it only while no window is focused, and lets go as soon as one opens or
gets the focus; other keys, and any chord with Ctrl, Alt or Super, are ignored.
As a screensaver, in previews and on other compositors it stays silent.

Pointer, keys, controller, load and audio each start on first use, so a scene that does
not read them pays nothing.

`ambient.audio` listens to the monitor of the default output, never to a
microphone, and only while something plays: in silence a single idle
`pactl subscribe` waits for a stream, so the sound card can go to sleep. Posters
and recordings do not hear, and `audio=0` in the source's settings keeps a scene
from listening at all.

### The `Omarchy.Ambient` module

`import Omarchy.Ambient` brings what the bundled Quick 3D scenes are made of:

| Type | What it is |
| - | - |
| `ThemeColors` | The theme's colors as real `color` properties that ease from one theme to the next, lifted where too dark to glow; `light` is 0..1 |
| `ThemeShift` | For scenes that make an event of a new theme: the palettes `before` and `after`, `progress` from 0 to 1 over `seconds`, the signal `shifted()`, and in each palette a `seed` of the theme's own and `pick(n)`, to give every theme its own shape and not only its colors |
| `Pilot` | Pointer, controller and an idle autopilot merged into smoothed `steerX`, `steerY`, `orbitX`, `orbitY`, `boost`, `manual`, and the signals `fire(x, y)`, `cycle(step)`, `button(name)` |
| `LogoGeometry` | The Omarchy mark as beveled geometry: `mark` (`"icon"` or `"wordmark"`), `depth`, `bevel`, `split`; `plain` for swarms of small copies |
| `LogoMask`, `LogoCells` | The mark as a texture with its glow, and as a list of cells, for shaders |
| `LogoSdf` | The distance to the mark's outline as a texture, `0.5 + cells / 8` and below 0.5 inside, for grooves, neon tubes and outlines that stay sharp up close |
| `Copies` | An instance table for a `CustomMaterial` that places copies by `INSTANCE_INDEX` |
| `GovernedView` | A `View3D` that lowers its resolution, which nobody notices happening, and then `quality` (2, 1, 0) until the frame rate holds, raises the first again when it can, and leaves both alone where they buy no frames; `quality=low`, `medium` or `high` in the settings fixes it |
| `Lens`, `Nebula` | The shared glow and antialiasing, and a sky of clouds and stars in the theme's colors |
| `Flock` | Fish, or anything that schools: each one steers, turns and beats its tail on its own, keeps clear of the others and of what is in the way, flees a hand that comes fast and comes to look at one that rests |

A scene is drawn with OpenGL unless its `source.conf` says `graphics=auto`, which
uses Vulkan on the GPUs of the M1, M2 and M3. Look at yours both ways first
(`graphics=opengl`, `graphics=vulkan`): in Vulkan the vertical axis of the screen
points down. A shader is fine as long as its position comes from Qt's matrices;
one that writes its own `POSITION`, or reads its position on the screen back from
it, multiplies that `y` by `NDC_Y_UP`; and `FRAGCOORD.y` counts from the top instead
of the bottom, which only grain does not mind. Try them with `omarchy-ambient start`:
`omarchy-ambient qml` reads no settings, and takes `QSG_RHI_BACKEND=vulkan` instead.

`Flock` is a simulation, not a displacement in a shader, so what the pointer does
to it lasts: those it frightens dart off, scare their neighbors and take
seconds to find their school again.

```qml
Flock {
    id: shoal
    low: Qt.vector3d(-20, -8, -10)      // the water they have
    high: Qt.vector3d(20, 8, 8)
    groups: [                            // one map per kind, numbered in this order
        { count: 150, size: 0.9, speed: 3.4, schools: 3, unity: 0.8, bold: 0.3 },
        { count: 4, size: 2, speed: 1.5, schools: 0, bold: 0.8, low: 0, high: 6 }
    ]
    obstacles: [Qt.vector4d(0, -2, 0, 4)]  // balls: x, y, z, radius
    presence: pilot.manual               // how much there is a hand
    reach: 5                             // from how far they mind it
}
Connections {
    target: ambient
    function onTick(dt) {
        shoal.eye = camera.scenePosition;   // the hand is on the line from here
        shoal.finger = scene.finger;        // to here
        shoal.step(dt);
    }
}
```

`feed(point, flakes)` drops food, `scare(point, reach, strength)` frightens and
`startle(strength)` makes some of them start, for a beat. A `CustomMaterial` draws
them from `shoal.texture` with `texelFetch(poses, ivec2(first + INSTANCE_INDEX,
row), 0)`:

| Row | `xyz` | `w` |
| - | - | - |
| 0 | Place | Phase of the tail, in radians |
| 1 | Heading | How hard it turns, -1..1 |
| 2 | Speed over its cruising speed, effort of the tail 0..1, fright 0..1 | Length |
| 3 | Not fish but food, 48 flakes: place | How much is left |

A thousand fish cost about a millisecond per step. Set `eye` and `finger` from
`onTick` as above: a binding on the camera is worked out again for every step of its
move, for every material that reads it.

[`sources/omarchy-monolith`](../sources/omarchy-monolith),
[`omarchy-swarm`](../sources/omarchy-swarm),
[`omarchy-hyperlane`](../sources/omarchy-hyperlane),
[`omarchy-tiles`](../sources/omarchy-tiles),
[`omarchy-tesseract`](../sources/omarchy-tesseract),
[`event-horizon-3d`](../sources/event-horizon-3d),
[`omarchy-downtown`](../sources/omarchy-downtown),
[`omarchy-keys`](../sources/omarchy-keys),
[`omarchy-quicksilver`](../sources/omarchy-quicksilver),
[`omarchy-domino`](../sources/omarchy-domino),
[`omarchy-neon`](../sources/omarchy-neon),
[`omarchy-atlantis`](../sources/omarchy-atlantis),
[`omarchy-ukiyo`](../sources/omarchy-ukiyo),
[`omarchy-sakura`](../sources/omarchy-sakura),
[`omarchy-aquarium`](../sources/omarchy-aquarium),
[`omarchy-cinque`](../sources/omarchy-cinque),
[`omarchy-zonda-hh`](../sources/omarchy-zonda-hh),
[`omarchy-zonda-bifrost`](../sources/omarchy-zonda-bifrost),
[`omarchy-zonda-tokyo`](../sources/omarchy-zonda-tokyo),
[`omarchy-yggdrasil`](../sources/omarchy-yggdrasil),
[`omarchy-lucid`](../sources/omarchy-lucid),
[`omarchy-mirror`](../sources/omarchy-mirror),
[`omarchy-umbra`](../sources/omarchy-umbra),
[`omarchy-manifold`](../sources/omarchy-manifold),
[`omarchy-limit`](../sources/omarchy-limit),
[`omarchy-slice`](../sources/omarchy-slice),
[`omarchy-threshold`](../sources/omarchy-threshold),
[`omarchy-fibration`](../sources/omarchy-fibration),
[`omarchy-calabi`](../sources/omarchy-calabi),
[`omarchy-strata`](../sources/omarchy-strata) and
[`omarchy-worldline`](../sources/omarchy-worldline) are built on it.
`omarchy-zonda-hh`, `omarchy-zonda-bifrost` and `omarchy-zonda-tokyo` are one car on
three roads, and all three are generated: edit the files in `omarchy-zonda-hh/src`
(`src/bifrost` and `src/tokyo` have those of one road alone) and run
`python3 src/generate.py` there. `make install` leaves `src` out.

### Posters and clips

`--poster out.png` draws one frame on the GPU without showing a window;
`--poster-ms` picks the moment. `--frames N` writes N raw RGBA frames to stdout,
evenly spaced at `--fps` however long each takes to draw:

```sh
omarchy-ambient qml --frames 300 --fps 30 --size 1280x720 scene.qml |
  ffmpeg -f rawvideo -pix_fmt rgba -s 1280x720 -r 30 -i - clip.mp4
```

## Screensavers

Add `screensaver` to `placements` and the source shows up in
**Style › Screensaver** too. When the idle timeout comes,
`omarchy-ambient screensaver` runs it over everything on every monitor (with
`outputs=each`), with the keyboard to itself and the cursor hidden. The first
mouse motion, click, scroll or key ends it, and so does the session locking.
A live background is frozen meanwhile.

`run` is the same program; it reads `OMARCHY_AMBIENT_PLACEMENT` to tell. It
must cover the whole output with an opaque surface, on
`OMARCHY_AMBIENT_LAYER` and with `OMARCHY_AMBIENT_KEYBOARD`.
`omarchy-ambient layer` does that already. A program that makes its own
layer surface follows them itself, and should not bind text input
(`zwp_text_input_v3`): Hyprland takes the input method's reply to it for user
activity, which ends the screensaver.

A screensaver may change what it shows at any time, even restart its program
for the next demo: dismissal does not depend on its surface. To avoid
showing the desktop in between, start the next program before ending the
last one, as [`sources/amiga/run`](../sources/amiga/run) does.

```sh
omarchy-ambient screensaver --set matrix   # choose it (installs and prepares it)
omarchy-ambient screensaver matrix         # preview it now
omarchy-ambient screensaver --set text     # back to Omarchy's own
```

## Trying it out

```sh
omarchy-ambient check ~/.config/omarchy/ambient/sources/matrix
omarchy-ambient run matrix        # in the foreground; Ctrl+C ends it
omarchy-ambient start matrix      # in the background, like the menu does
omarchy-ambient status
journalctl --user -u omarchy-ambient -f
```

The log shows each program starting, pausing, resuming, restarting and
ending, per output.

## Examples

- [`sources/crystal-drift`](../sources/crystal-drift) and
  [`sources/signal-field`](../sources/signal-field): HTML scenes in Three.js,
  in the theme's colors, following the cursor.

- [`sources/screensaver`](../sources/screensaver): the Omarchy screensaver's
  ttfx effects, through kitty's panel or ghostty.
- [`sources/amiga`](../sources/amiga): `prepare` downloads and verifies a demo
  pack, `pick` shows previews, and `run` plays the demo in FS-UAE through
  `omarchy-ambient layer`.
- [`examples/system-monitor`](../examples/system-monitor): a terminal program
  (btop) as the background.
- [`examples/mandelbrot`](../examples/mandelbrot): a graphical program (mpv)
  as the background, with a setting for its resolution.
- [`examples/c64`](../examples/c64): a Commodore 64 program of your own in
  VICE, as the background or the screensaver. Untested sketch: the VICE
  package isn't on the test machines yet.

Copy any of them into `~/.config/omarchy/ambient/sources/` to start your own.
