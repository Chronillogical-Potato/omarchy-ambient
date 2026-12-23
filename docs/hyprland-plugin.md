# The Hyprland plugin

[omarchy-hyprland-ambient](https://github.com/avillagran/omarchy-hyprland-ambient) is an optional Hyprland plugin. It tells Ambient how much of each output a live background really shows.

## Why

A live background is stopped with SIGSTOP whenever nobody can see it. Without the plugin, Ambient decides this from `hyprctl`, which tells it about three cases:

- the output is off;
- the output shows a fullscreen window;
- the session is locked.

On a tiling desktop, windows usually cover the background edge to edge without being fullscreen, and leave only the gaps. A scene keeps moving in them, unless you choose to freeze it there: `omarchy-ambient freeze on`, or `R` in the selector. From `hyprctl clients` Ambient can only estimate when that is: it then stops the scene when the tiled windows of the showing workspace reach the edges of the output's work area but for the layout's own gaps and borders (their bounding box is within 40 px of it each way) and fill at least 85 % of that box. Floating windows, bars, layers and translucency are beyond it, and Hyprland keeps redrawing the blur behind translucent windows over the scene.

The plugin runs inside Hyprland, which knows the answer exactly. It subtracts the windows on the workspaces that are showing, and the bars above them, and reports how much of each output is left. When less than `min_visible` percent shows, Ambient stops the scene, and its last frame stays on screen. Ambient sets `min_visible` to 0 (stop only when nothing shows), or to the plugin's own 5 with `omarchy-ambient freeze on`; any other number you set stays.

While a scene runs, the plugin also saves Hyprland work. Without it, every frame of a background makes Hyprland damage the whole output and mark the blur behind translucent windows and bars stale. A 120 Hz scene behind a blurred window then makes Hyprland redraw and blur the whole output 120 times a second. The plugin limits each frame's damage to the parts no opaque window hides (`clip_damage`), and lets the blur be recomputed at most `blur_fps` times a second (15 by default). It recomputes the blur only when the part of the frame that changed lands near a window that reads Hyprland's precomputed blur. A change far from every blurred window, or one hidden under opaque windows, makes no recompute.

## How Ambient uses it

When the supervisor starts a background or a screensaver, it loads the plugin with `hyprctl plugin load` if both of these hold:

- the plugin is installed at `/usr/lib/omarchy-hyprland-ambient/ambient.so`, or wherever `OMARCHY_AMBIENT_HYPRLAND_PLUGIN` points;
- the `hyprland-commit` file next to it matches the Hyprland that is running.

Ambient never edits the Hyprland config. Right after a Hyprland upgrade, the session keeps running the old Hyprland until the next login, and Ambient leaves the new build alone until then.

With the plugin loaded:

- `visible_outputs` reads `hyprctl ambient`, one `OUTPUT STATE PERCENT` line per output, instead of combining `monitors` and `workspaces` through jq;
- a background runs where the state is `visible`;
- a screensaver runs on every output that is not `off`, and ends on `locked`;
- the plugin posts `ambient>>OUTPUT,STATE` on socket2 when an output's state changes, and that event makes the supervisor look again;
- Hyprland's fullscreen and workspace events no longer trigger a check.

If the plugin is missing, cannot load, or gives an answer Ambient does not recognize, Ambient falls back to `hyprctl` as before. `omarchy-ambient status --verbose` says which of the two answers (`compositor=plugin` or `compositor=fallback`), with each output's state and whether its program runs or is paused.

## What else it reports

`hyprctl ambient -j` describes each output in more detail than the plain text that Ambient reads:

```json
{
  "name": "eDP-1",
  "state": "visible",
  "visible": 29.53,
  "ambient": true,
  "output_box": [1920, 0, 1280, 720],
  "visible_rects": [[902, 0, 378, 720]],
  "opaque_visible_rects": [[888, 0, 392, 720]],
  "cursor_over_window": true
}
```

- `output_box` is the output's logical box, `[x, y, w, h]` in global coordinates.
- `visible_rects` are where the background shows once windows and bars are taken away.
- `opaque_visible_rects` are where no opaque window hides the background. Translucent windows, such as a terminal with background opacity, and bars do not count. A window that is being dragged, transformed by a plugin, or on a workspace that is sliding in does not count either. Each counted window is shrunk by at least 12 logical pixels at each edge, so its corners, border and shadow stay outside.
- `cursor_over_window` is true while the pointer is over a window on that output.

The rectangles are `[x, y, w, h]` in logical pixels relative to the output's top left corner. Both lists are empty while the output is `off` or `locked`.

On an output with an Ambient background, the plugin also posts `ambient_rects>>OUTPUT` on socket2 when `opaque_visible_rects` or `cursor_over_window` changes. It posts at once when more of the background shows or the pointer leaves a window, and after a 50 ms pause when less shows.

The supervisor acts on `ambient>>OUTPUT,STATE` (and skips `ambient_rects>>`), while `omarchy-ambient-svg`, `web/host.py`, and `omarchy-ttfx-layer` consume `j/ambient` and `ambient_rects>>` for `opaque_visible_rects` damage/scissor culling, `cursor_over_window` rest throttling, and `<20%` deep-rest / pixel-budget scaling.

## Settings

The settings live in the plugin:

```lua
hl.config({ plugin = { ambient = { min_visible = 5, see_through = false, clip_damage = true, blur_fps = 15, blur_fps_rest = 3, occlude_opacity = 95 } } })
```

- `min_visible = 0` keeps a scene running whenever any part of it shows. It follows `omarchy-ambient freeze` unless you set a number other than 0 and 5.
- `see_through = true` lets translucent windows leave the background showing.
- `clip_damage = false` lets each frame of a background damage the whole output, as Hyprland does by default.
- `blur_fps` is the most times a second that a background may make Hyprland recompute the blur behind translucent surfaces, from 0 to 240 (15 by default). `0` recomputes it on every frame, as Hyprland does by default.
- `blur_fps_rest` caps blur recomputes while `cursor_over_window` is true (3 by default, 0 uses `blur_fps`), cutting compositor GPU power while working in application windows.
- `occlude_opacity` is the minimum window opacity percent treated as solid for culling and damage clipping (95 by default, covering Chromium and Omarchy's 96–98.5 % windows while leaving glassy windows live; 100 restricts to strictly opaque Wayland surfaces).

See the plugin's README for details.
