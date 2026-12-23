#!/bin/bash

# When a live background counts as seen: per output, and never while locked,
# under the screensaver or on battery. And when a screensaver does.

source "$(dirname "$0")/lib.sh"

eval "$(sed -n '/^on_battery() {/,/^}/p; /^screensaver_running() {/,/^}/p; /^compositor_view() {/,/^}/p; /^load_hyprland_plugin() {/,/^}/p; /^visible_outputs() {/,/^}/p; /^freeze_choice() {/,/^}/p; /^apply_plugin_freeze() {/,/^}/p' "$AMBIENT")"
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

# Tiled-coverage fallback when omarchy-hyprland-ambient is absent. Windows are
# where Hyprland's layout puts them with Omarchy's defaults (gaps_out=10,
# gaps_in=5, border_size=2): 12 px from the work area's edges, 14 px apart.
# eDP-1 logical work area = (2560 / 2) x ((1600 / 2) - 30) = 1280 x 770 at 0,30
# DP-1  logical work area = 1920 x (1080 - 28) = 1920 x 1052 at 1280,28
placement=background
battery_mode=20fps
FREEZE_CONF=$XDG_CONFIG_HOME/omarchy/ambient/freeze
edp='{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"dpmsStatus":true,"activeWorkspace":{"id":1}}'
dp='{"name":"DP-1","x":1280,"width":1920,"height":1080,"scale":1,"reserved":[0,28,0,0],"dpmsStatus":true,"activeWorkspace":{"id":2}}'
monitors "[$edp,$dp]"
workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false},{"id":3,"hasfullscreen":false}]'
# tiled <workspace> <x> <y> <width> <height>, and floating the same way.
tiled() { printf '{"workspace":{"id":%s},"at":[%s,%s],"size":[%s,%s],"floating":false,"mapped":true,"hidden":false}' "$@"; }
floating() { tiled "$@" | sed 's/"floating":false/"floating":true/'; }

# 2 x 621 x 746 = 926532 of 985600: 94.0 % of the work area, which the gaps
# and borders alone keep under the 95 % a plain sum of areas would ask for.
clients "[$(tiled 1 12 42 621 746),$(tiled 1 647 42 621 746)]"
assert_eq "a background keeps moving in the gaps between tiled windows" "$(visible)" "eDP-1 DP-1 "
assert_eq "omarchy-ambient freeze is off until told otherwise" "$("$AMBIENT" freeze)" "off"
assert_eq "omarchy-ambient freeze toggle turns it on" "$("$AMBIENT" freeze toggle)" "on"
assert_eq "and it is remembered" "$(freeze_choice)" "on"
assert_eq "two tiled windows hide their output, gaps and borders or not" "$(visible)" "DP-1 "

# 4 x 941 x 507 = 1908348 of 2019840: 94.48 %.
clients "[$(tiled 2 1292 40 941 507),$(tiled 2 2247 40 941 507),$(tiled 2 1292 561 941 507),$(tiled 2 2247 561 941 507)]"
assert_eq "a 2x2 grid of tiled windows hides its output" "$(visible)" "eDP-1 "

clients "[$(tiled 1 12 42 1256 746)]"
assert_eq "one tiled window hides its output" "$(visible)" "DP-1 "

clients "[$(tiled 2 1840 404 800 300)]"
assert_eq "a small pseudotiled window keeps the output visible" "$(visible)" "eDP-1 DP-1 "

# Two tiles of the grid hold pseudotiled windows: the four still reach every
# edge, and half of what they span shows the background.
clients "[$(tiled 2 1292 40 941 507),$(tiled 2 2517 143 400 300),$(tiled 2 1562 664 400 300),$(tiled 2 2247 561 941 507)]"
assert_eq "tiled windows that leave half their span open keep the output visible" "$(visible)" "eDP-1 DP-1 "

# gaps_out=25: 27 px of background on every side of the windows.
clients "[$(tiled 1 27 57 606 716),$(tiled 1 647 57 606 716)]"
assert_eq "wide outer gaps keep the output visible" "$(visible)" "eDP-1 DP-1 "

clients "[$(floating 1 380 235 520 360)]"
assert_eq "a small floating window keeps the output visible" "$(visible)" "eDP-1 DP-1 "

clients "[$(floating 1 10 35 1260 760)]"
assert_eq "even a large floating window is not counted as tiled coverage" "$(visible)" "eDP-1 DP-1 "

clients "[$(tiled 1 12 42 1256 746 | sed 's/"hidden":false/"hidden":true/'),$(tiled 1 12 42 1256 746 | sed 's/"mapped":true/"mapped":false/')]"
assert_eq "hidden or unmapped tiled windows do not count toward coverage" "$(visible)" "eDP-1 DP-1 "

clients "[$(tiled 1 12 42 621 746),$(tiled 1 647 42 621 746)]"
monitors "[${edp/\"id\":1/\"id\":3},$dp]"
assert_eq "switching workspace away from tiled windows makes the output visible again" "$(visible)" "eDP-1 DP-1 "

monitors "[${edp/\"activeWorkspace\"/\"specialWorkspace\":{\"id\":-98\},\"activeWorkspace\"},$dp]"
clients "[$(tiled -98 12 42 1256 746)]"
assert_eq "tiled windows on an open special workspace hide the output too" "$(visible)" "DP-1 "

# Hyprland 0.57 omits numeric id on special/named workspaces and identifies them by address
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"dpmsStatus":true,"activeWorkspace":{"id":1},"specialWorkspace":{"address":"special:minimized","type":"special","name":"special:minimized"}},'"$dp"']'
clients '[{"workspace":{"address":"special:minimized","name":"special:minimized"},"at":[12,42],"size":[1256,746],"mapped":true,"hidden":false,"floating":false}]'
assert_eq "Hyprland 0.57 id-less special workspace with covering tiled window hides the output" "$(visible)" "DP-1 "

monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"dpmsStatus":true,"activeWorkspace":{"address":"named:work","name":"work"}},'"$dp"']'
clients '[{"workspace":{"address":"special:minimized","name":"special:minimized"},"at":[12,42],"size":[1256,746],"mapped":true,"hidden":false,"floating":false}]'
assert_eq "Hyprland 0.57 empty id-less named workspace is not falsely hidden by a hidden special workspace" "$(visible)" "eDP-1 DP-1 "

monitors '[{"name":"DP-1","width":1920,"height":1080,"scale":1,"transform":1,"reserved":[0,30,0,0],"dpmsStatus":true,"activeWorkspace":{"id":2}}]'
clients "[$(tiled 2 12 42 1056 1866)]"
assert_eq "rotated monitor (transform % 2 == 1) swaps width/height for work area" "$(visible)" ""

monitors "[$edp,$dp]"
rm -f "$scratch/clients.json"
assert_eq "a hyprctl that answers without clients hides nothing" "$(visible)" "eDP-1 DP-1 "

# The plugin decides by its min_visible, which follows the choice.
min_visible() { # <what the plugin has>: what it is told
  : >"$scratch/told"
  stub hyprctl 'case "$*" in getoption*) echo "{\"option\": \"plugin:ambient:min_visible\", \"int\": '"$1"', \"set\": false }" ;; eval*) echo "$*" >>"'"$scratch"'/told" ;; esac'
  apply_plugin_freeze
  grep -o "min_visible = [0-9]*" "$scratch/told"
}
assert_eq "freezing, the plugin already stops at its 5 percent" "$(min_visible 5)" ""
assert_eq "freezing again, it is told so" "$(min_visible 0)" "min_visible = 5"
"$AMBIENT" freeze off >/dev/null
assert_eq "not freezing, it goes on while any part shows" "$(min_visible 5)" "min_visible = 0"
assert_eq "a number of the user's own stays" "$(min_visible 12)" ""
assert "a word it does not know is refused" bash -c "! '$AMBIENT' freeze maybe 2>/dev/null"

assert_eq "the native scenes' quality is automatic until told otherwise" "$("$AMBIENT" quality)" "auto"
assert_eq "omarchy-ambient quality fixes it" "$("$AMBIENT" quality medium)" "medium"
assert_eq "and it is remembered" "$("$AMBIENT" quality)" "medium"
assert "a quality it does not know is refused" bash -c "! '$AMBIENT' quality best 2>/dev/null"
for id in plain fixed; do
  mkdir -p "$XDG_CONFIG_HOME/omarchy/ambient/sources/$id"
  printf 'name=%s\nquality=auto\n' "$id" >"$XDG_CONFIG_HOME/omarchy/ambient/sources/$id/source.conf"
done
echo quality=high >"$XDG_CONFIG_HOME/omarchy/ambient/fixed.conf"
told() ( # <source>: the quality it is started with
  eval "$(sed -n '/^export_source_env() {/,/^}/p; /^quality_choice() {/,/^}/p' "$AMBIENT")"
  load_settings() { declare -gA OM_SET=(); local k v; while IFS='=' read -r k v; do OM_SET[$k]=$v; done < <(cat "$2/source.conf" "$XDG_CONFIG_HOME/omarchy/ambient/$1.conf" 2>/dev/null); }
  ensure_dir() { mkdir -p "$1"; }
  QUALITY_CONF=$XDG_CONFIG_HOME/omarchy/ambient/quality DATA_DIR=$scratch/data RESERVED_KEYS=" name " self=$AMBIENT layer_lib= OM_SCENE=
  export_source_env "$1" "$XDG_CONFIG_HOME/omarchy/ambient/sources/$1"
  echo "$OMARCHY_AMBIENT_SETTING_QUALITY"
)
assert_eq "a scene starts with the quality chosen for all" "$(told plain)" "medium"
assert_eq "and one with its own keeps that" "$(told fixed)" "high"

finish_tests
