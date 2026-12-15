#!/bin/bash

# When a live background counts as seen: per output, and never while locked,
# under the screensaver or on battery. And when a screensaver does.

source "$(dirname "$0")/lib.sh"

eval "$(sed -n '/^on_battery() {/,/^}/p; /^screensaver_running() {/,/^}/p; /^compositor_view() {/,/^}/p; /^load_hyprland_plugin() {/,/^}/p; /^visible_outputs() {/,/^}/p' "$AMBIENT")"
POWER_SUPPLIES=$OMARCHY_AMBIENT_POWER_SUPPLIES
SCREENSAVER_LOCK=$XDG_RUNTIME_DIR/screensaver
battery_mode=off placement=background

visible() { visible_outputs | tr '\n' ' '; }

two='[{"name":"eDP-1","dpmsStatus":true,"activeWorkspace":{"id":1}},{"name":"DP-1","dpmsStatus":true,"activeWorkspace":{"id":2}}]'
monitors "$two"

workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false}]'
assert_eq "every output shows the background" "$(visible)" "eDP-1 DP-1 "

workspaces '[{"id":1,"hasfullscreen":true},{"id":2,"hasfullscreen":false}]'
assert_eq "a fullscreen window hides only its own output" "$(visible)" "DP-1 "

workspaces '[{"id":1,"hasfullscreen":true},{"id":2,"hasfullscreen":true}]'
assert_eq "fullscreen everywhere hides every output" "$(visible)" ""

workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false}]'
monitors '[{"name":"eDP-1","dpmsStatus":false,"activeWorkspace":{"id":1}},{"name":"DP-1","dpmsStatus":true,"activeWorkspace":{"id":2}}]'
assert_eq "an output that is off is hidden" "$(visible)" "DP-1 "

monitors '[{"name":"eDP-1","dpmsStatus":true,"activeWorkspace":{"id":1},"solitaryBlockedBy":["LOCK"]},{"name":"DP-1","dpmsStatus":true,"activeWorkspace":{"id":2}}]'
assert_eq "a locked session hides everything" "$(visible)" ""

monitors "$two"
echo 0 >"$scratch/power/AC/online"
assert_eq "running on battery hides everything when it is turned off then" "$(visible)" ""

battery_mode=20fps
assert_eq "at 20 fps it keeps going on battery" "$(visible)" "eDP-1 DP-1 "
battery_mode=full
assert_eq "and at full speed too" "$(visible)" "eDP-1 DP-1 "
battery_mode=off

rm -r "$scratch/power/AC"
assert_eq "a computer without a charger is never on battery" "$(visible)" "eDP-1 DP-1 "

echo $$ >"$SCREENSAVER_LOCK"
assert_eq "a running screensaver hides everything" "$(visible)" ""
sleep infinity &
echo $! >"$SCREENSAVER_LOCK"
kill -KILL $!
wait $! 2>/dev/null
assert_eq "a screensaver that died hides nothing" "$(visible)" "eDP-1 DP-1 "
: >"$SCREENSAVER_LOCK"
assert_eq "an ended screensaver hides nothing" "$(visible)" "eDP-1 DP-1 "

placement=screensaver
workspaces '[{"id":1,"hasfullscreen":true},{"id":2,"hasfullscreen":false}]'
assert_eq "a screensaver covers fullscreen windows too" "$(visible)" "eDP-1 DP-1 "
monitors '[{"name":"eDP-1","dpmsStatus":false,"activeWorkspace":{"id":1}},{"name":"DP-1","dpmsStatus":true,"activeWorkspace":{"id":2}}]'
assert_eq "a screensaver is hidden on an output that is off" "$(visible)" "DP-1 "
monitors '[{"name":"eDP-1","dpmsStatus":true,"activeWorkspace":{"id":1},"solitaryBlockedBy":["LOCK"]},{"name":"DP-1","dpmsStatus":true,"activeWorkspace":{"id":2}}]'
assert_eq "a screensaver learns the session locked" "$(visible)" "locked "

# With omarchy-hyprland-ambient loaded, the compositor answers for each
# output, windows that cover it included.
monitors "$two"
workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false}]'
plugin() { printf '%s\n' "$@" >"$scratch/ambient.txt"; }
placement=background
plugin "eDP-1 visible 37.50" "DP-1 covered 2.85"
assert_eq "the plugin hides an output tiled edge to edge" "$(visible)" "eDP-1 "
plugin "eDP-1 off 0.00" "DP-1 visible 100.00"
assert_eq "and one that is off" "$(visible)" "DP-1 "
plugin "eDP-1 locked 0.00" "DP-1 locked 0.00"
assert_eq "and everything while locked" "$(visible)" ""
plugin "eDP-1 visible 100.00" "DP-1 visible 100.00"
echo $$ >"$SCREENSAVER_LOCK"
assert_eq "a running screensaver still hides everything" "$(visible)" ""
: >"$SCREENSAVER_LOCK"

placement=screensaver
plugin "eDP-1 covered 0.00" "DP-1 off 0.00"
assert_eq "a screensaver ignores windows under it" "$(visible)" "eDP-1 "
plugin "eDP-1 locked 0.00" "DP-1 locked 0.00"
assert_eq "and learns the session locked from the plugin" "$(visible)" "locked "

echo "unexpected" >"$scratch/ambient.txt"
placement=background
assert_eq "an answer that is not the plugin's falls back to hyprctl" "$(visible)" "eDP-1 DP-1 "
rm "$scratch/ambient.txt"

# Loading the plugin: only the build made for the running Hyprland, once.
not() { ! "$@"; }
loads() { local n
  n=$(grep -c '^plugin load' "$scratch/hyprctl.log" 2>/dev/null)
  echo "${n:-0}"; }
HYPRLAND_PLUGIN=$scratch/plugin/ambient.so
assert "nothing to load when the plugin is not installed" not load_hyprland_plugin
mkdir -p "$scratch/plugin"
: >"$HYPRLAND_PLUGIN"
echo 11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947 >"$scratch/plugin/hyprland-commit"
echo '{"commit":"efb50993780079460b0cbed1363e2166a2de1d9f"}' >"$scratch/version.json"
assert "a build for another Hyprland is not loaded" not load_hyprland_plugin
assert_eq "not even tried" "$(loads)" 0
echo '{"commit":"11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947"}' >"$scratch/version.json"
assert "the build for this Hyprland loads" load_hyprland_plugin
assert_eq "once" "$(loads)" 1
assert "and a loaded plugin" load_hyprland_plugin
assert_eq "is not loaded again" "$(loads)" 1
rm "$scratch/ambient.txt"

# Tiled-coverage fallback when omarchy-hyprland-ambient is absent:
# eDP-1 logical work area = (2560 / 2) x ((1600 / 2) - 30) = 1280 x 770 = 985600
# DP-1  logical work area = 1920 x 1080 = 2073600
placement=background
battery_mode=20fps
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"dpmsStatus":true,"activeWorkspace":{"id":1}},{"name":"DP-1","width":1920,"height":1080,"scale":1,"reserved":[0,0,0,0],"dpmsStatus":true,"activeWorkspace":{"id":2}}]'
workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false},{"id":3,"hasfullscreen":false}]'

clients '[{"workspace":{"id":1},"size":[625,750],"floating":false,"mapped":true,"hidden":false},{"workspace":{"id":1},"size":[625,750],"floating":false,"mapped":true,"hidden":false}]'
assert_eq "two tiled windows covering >=95% of work area hide that output without plugin" "$(visible)" "DP-1 "

clients '[{"workspace":{"id":1},"size":[520,360],"floating":true,"mapped":true,"hidden":false}]'
assert_eq "a small floating window keeps the output visible" "$(visible)" "eDP-1 DP-1 "

clients '[{"workspace":{"id":1},"size":[1260,760],"floating":true,"mapped":true,"hidden":false}]'
assert_eq "even a large floating window is not counted as tiled coverage" "$(visible)" "eDP-1 DP-1 "

clients '[{"workspace":{"id":1},"size":[1260,760],"floating":false,"mapped":true,"hidden":true},{"workspace":{"id":1},"size":[1260,760],"floating":false,"mapped":false,"hidden":false}]'
assert_eq "hidden or unmapped tiled windows do not count toward coverage" "$(visible)" "eDP-1 DP-1 "

clients '[{"workspace":{"id":1},"size":[625,750],"floating":false,"mapped":true,"hidden":false},{"workspace":{"id":1},"size":[625,750],"floating":false,"mapped":true,"hidden":false}]'
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"dpmsStatus":true,"activeWorkspace":{"id":3}},{"name":"DP-1","width":1920,"height":1080,"scale":1,"reserved":[0,0,0,0],"dpmsStatus":true,"activeWorkspace":{"id":2}}]'
assert_eq "switching workspace away from tiled windows makes the output visible again" "$(visible)" "eDP-1 DP-1 "

monitors '[{"name":"DP-1","width":1920,"height":1080,"scale":1,"transform":1,"reserved":[0,30,0,0],"dpmsStatus":true,"activeWorkspace":{"id":2}}]'
clients '[{"workspace":{"id":2},"size":[1060,1870],"floating":false,"mapped":true,"hidden":false}]'
assert_eq "rotated monitor (transform % 2 == 1) swaps width/height for work area" "$(visible)" ""
rm -f "$scratch/clients.json"

finish_tests
