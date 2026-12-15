#!/bin/bash

# The supervisor end to end, with Hyprland, OWE and the event stream stubbed:
# one program per output, paused where it can't be seen, restarted when it
# dies, and everything undone when an ordinary background is set.

source "$(dirname "$0")/lib.sh"

export OMARCHY_AMBIENT_PATH=$scratch/sources
events=$scratch/events
mkfifo "$events"

stub systemctl 'exit 0'
stub socat "exec cat '$events'"
stub inotifywait 'exec sleep infinity'
stub owe "
case \$1 in
  status) echo '{\"manual_pause\":false}' ;;
  *) echo \"\$1\" >>'$scratch/owe.log' ;;
esac"

monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}},{"name":"DP-1","width":3840,"height":2160,"scale":1.5,"focused":false,"dpmsStatus":true,"activeWorkspace":{"id":2}}]'
workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false}]'

make_source "$scratch/sources" fake $'name=Fake\ngreeting=hello' "
echo \"\$OMARCHY_AMBIENT_OUTPUT \$OMARCHY_AMBIENT_WIDTH \$OMARCHY_AMBIENT_SCALE \$OMARCHY_AMBIENT_SETTING_GREETING \$1 \$OMARCHY_AMBIENT_DATA\" >>'$scratch/runs'
exec sleep infinity"

# The program covering an output, found by the environment it was given.
program_on() {
  # A real background on the same output must not be mistaken for this test's.
  local env
  for env in $(grep -lzx "OMARCHY_AMBIENT_OUTPUT=$1" /proc/[0-9]*/environ 2>/dev/null); do
    grep -qzx "HOME=$HOME" "$env" 2>/dev/null && { cut -d/ -f3 <<<"$env"; return; }
  done
}
state_of() { ps -o stat= -p "$(program_on "$1")" | cut -c1; }
logged() { grep -qx "$1" "$scratch/log"; }

exec 9<>"$events"
"$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!

assert "a program starts on each output" eventually bash -c "[[ \$(cat '$scratch/runs' 2>/dev/null | wc -l) == 2 ]]"
assert_eq "each program learns its output, size and settings" "$(sort "$scratch/runs")" \
  "DP-1 3840 1.5 hello mychoice $XDG_DATA_HOME/omarchy-ambient/fake
eDP-1 2560 2 hello mychoice $XDG_DATA_HOME/omarchy-ambient/fake"
assert_eq "OWE is paused" "$(cat "$scratch/owe.log")" "pause"
assert_eq "the status names the source and choice" "$(cat "$HOME/.local/state/omarchy/ambient")" "fake mychoice"

workspaces '[{"id":1,"hasfullscreen":true},{"id":2,"hasfullscreen":false}]'
echo "fullscreen>>1" >&9
assert "a fullscreen window pauses the program on its output" eventually logged "paused on eDP-1"
assert_eq "that program is stopped" "$(state_of eDP-1)" "T"
assert_eq "the other output's program keeps running" "$(state_of DP-1)" "S"

workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false}]'
echo "fullscreen>>0" >&9
assert "leaving fullscreen resumes it" eventually logged "resumed on eDP-1"

kill "$(program_on DP-1)"
assert "a program that dies is restarted" bash -c "for i in {1..70}; do grep -q 'restarting on DP-1' '$scratch/log' && exit 0; sleep 0.1; done; exit 1"

echo "monitorremoved>>DP-1" >&9
assert "an unplugged output's program ends" eventually logged "ended on DP-1"

monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}},{"name":"HDMI-A-1","width":1920,"height":1080,"scale":1,"focused":false,"dpmsStatus":true,"activeWorkspace":{"id":3}}]'
echo "monitoradded>>HDMI-A-1" >&9
assert "a new output gets its own program" eventually logged "started fake mychoice on HDMI-A-1"

echo "background>>background" >&9
assert "an ordinary background ends the live one" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
assert "the supervisor says it stopped" logged "stopped"
assert_eq "OWE is resumed" "$(tail -n 1 "$scratch/owe.log")" "resume"
assert "the status file is gone" test ! -e "$HOME/.local/state/omarchy/ambient"
assert "no program is left behind" bash -c "! grep -qszx 'OMARCHY_AMBIENT_SOURCE=fake' /proc/[0-9]*/environ"

# A Hyprland session that ends closes its event socket, and a new session
# never inherits the old one's programs: the supervisor ends with it instead
# of restarting programs it can no longer place.
: >"$scratch/log"
stub socat 'sleep 2'
"$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 9>&- &
supervisor=$!
assert "it starts as usual" eventually logged "started fake mychoice on eDP-1"
assert "the supervisor ends with Hyprland" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
assert "and says why" logged "Hyprland ended"
assert "the status file is gone" test ! -e "$HOME/.local/state/omarchy/ambient"
assert "no program is left behind" bash -c "! grep -qszx 'OMARCHY_AMBIENT_SOURCE=fake' /proc/[0-9]*/environ"

# Starting on an output the compositor plugin reports as covered must let the
# background map and paint a first frame before SIGSTOP freezes it, while an
# output that is off still pauses at once.
: >"$scratch/log"
: >"$scratch/runs"
stub socat "exec cat '$events'"
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}},{"name":"DP-1","width":3840,"height":2160,"scale":1.5,"focused":false,"dpmsStatus":false,"activeWorkspace":{"id":2}}]'
printf '%s\n' "eDP-1 covered 1.50" "DP-1 off 0.00" >"$scratch/ambient.txt"
exec 9<>"$events"
OMARCHY_AMBIENT_STARTUP_GRACE=2 "$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!
assert "a covered output starts its program" eventually logged "started fake mychoice on eDP-1"
assert "an off output pauses at once" eventually logged "paused on DP-1"
assert "a covered output stays running long enough to paint its first frame" bash -c "! grep -qx 'paused on eDP-1' '$scratch/log'"
assert_eq "its process is still running" "$(state_of eDP-1)" "S"
sleep 2.2
echo tick >&9
assert "and pauses once the startup grace passes" eventually logged "paused on eDP-1"
assert_eq "its process is now stopped" "$(state_of eDP-1)" "T"
echo "background>>background" >&9
assert "supervisor exits cleanly" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
rm -f "$scratch/ambient.txt"

# The same without the plugin: a background started from a tiled terminal is
# covered from its first moment, and still has to paint a first frame before
# SIGSTOP, or the gaps between the windows keep the old wallpaper.
# tiled <workspace> <x> <y> <width> <height>, and floating the same way.
tiled() { printf '{"workspace":{"id":%s},"at":[%s,%s],"size":[%s,%s],"floating":false,"mapped":true,"hidden":false}' "$@"; }
floating() { tiled "$@" | sed 's/"floating":false/"floating":true/'; }
: >"$scratch/log"
: >"$scratch/runs"
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}},{"name":"DP-1","width":3840,"height":2160,"scale":1.5,"focused":false,"dpmsStatus":false,"activeWorkspace":{"id":2}}]'
clients "[$(tiled 1 12 42 1256 746)]"
exec 9<>"$events"
OMARCHY_AMBIENT_STARTUP_GRACE=2 "$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!
assert "an output under tiled windows starts its program without the plugin" eventually logged "started fake mychoice on eDP-1"
assert "an off output pauses at once without the plugin" eventually logged "paused on DP-1"
assert "the covered output stays running long enough to paint its first frame" bash -c "! grep -qx 'paused on eDP-1' '$scratch/log'"
assert_eq "its process is still running without the plugin" "$(state_of eDP-1)" "S"
sleep 2.2
echo tick >&9
assert "and pauses once the startup grace passes without the plugin" eventually logged "paused on eDP-1"
assert_eq "its process is now stopped without the plugin" "$(state_of eDP-1)" "T"
echo "background>>background" >&9
assert "supervisor exits cleanly after the fallback grace" eventually bash -c "! kill -0 $supervisor 2>/dev/null"

# A session that is locked gets no grace: nothing of it can be seen.
: >"$scratch/log"
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1},"solitaryBlockedBy":["LOCK"]}]'
exec 9<>"$events"
OMARCHY_AMBIENT_STARTUP_GRACE=30 "$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!
assert "a locked session pauses at once without the plugin" eventually logged "paused on eDP-1"
echo "background>>background" >&9
assert "supervisor exits cleanly after the locked start" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
rm -f "$scratch/clients.json"

# Persistence across reboots / Hyprland restarts: start saves background.conf,
# Hyprland ending preserves it so restore brings it back on the next session,
# while stop or an ordinary static background clears it.
bg_conf=$XDG_CONFIG_HOME/omarchy/ambient/background.conf
: >"$HOME/systemd-run.calls"
stub systemctl 'exit 1'
stub systemd-run 'printf "%s\n" "$*" >>"$HOME/systemd-run.calls"; exit 0'
"$AMBIENT" start fake mychoice
assert_eq "start saves the chosen background" "$(cat "$bg_conf")" $'source=fake\nchoice=mychoice'
assert "and starts its unit" grep -q 'supervise fake mychoice' "$HOME/systemd-run.calls"

# Hyprland ending keeps background.conf intact.
: >"$scratch/log"
stub socat 'sleep 1'
"$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 9>&- &
supervisor=$!
assert "supervisor ends with Hyprland" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
assert "Hyprland ending preserves background.conf" test -f "$bg_conf"

# restore relaunches when the unit is inactive, and is a no-op when active.
: >"$HOME/systemd-run.calls"
"$AMBIENT" restore
assert "restore starts the saved background on a new session" grep -q 'supervise fake mychoice' "$HOME/systemd-run.calls"
: >"$HOME/systemd-run.calls"
stub systemctl '[[ $* == *is-active* ]]'
"$AMBIENT" restore
assert "restore is a no-op when the unit is already active" test ! -s "$HOME/systemd-run.calls"

# Switching back to a static wallpaper clears background.conf.
stub systemctl 'exit 1'
stub socat "exec cat '$events'"
exec 9<>"$events"
"$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!
assert "supervisor starts before static switch" eventually logged "started fake mychoice on eDP-1"
echo "background>>background" >&9
assert "static background ends supervisor" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
assert "static background clears background.conf" test ! -e "$bg_conf"

# Explicit stop also clears background.conf.
"$AMBIENT" start fake mychoice
assert "start saves again" test -f "$bg_conf"
"$AMBIENT" stop
assert "stop clears background.conf" test ! -e "$bg_conf"
: >"$HOME/systemd-run.calls"
"$AMBIENT" restore
assert "restore does nothing after stop" test ! -s "$HOME/systemd-run.calls"

# Tiled-coverage fallback in the supervisor loop (without ambient.so):
# 2 tiled windows edge to edge pause via SIGSTOP, floating window keeps it
# visible, and switching workspace away resumes via SIGCONT.
: >"$scratch/log"
: >"$scratch/runs"
stub socat "exec cat '$events'"
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
workspaces '[{"id":1,"hasfullscreen":false},{"id":3,"hasfullscreen":false}]'
clients "[$(floating 1 400 255 480 320)]"
exec 9<>"$events"
"$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!
assert "starts visible with 1 small floating window" eventually logged "started fake mychoice on eDP-1"
assert_eq "program stays running under floating window" "$(state_of eDP-1)" "S"

clients "[$(tiled 1 12 42 621 746),$(tiled 1 647 42 621 746)]"
echo "openwindow>>1002,1,foot,foot" >&9
assert "opening 2nd tiled window edge to edge pauses output on openwindow>>" eventually logged "paused on eDP-1"
assert_eq "tiled-covered output process is stopped (SIGSTOP)" "$(state_of eDP-1)" "T"

monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":3}}]'
echo "workspace>>3" >&9
assert "switching workspace away from tiled windows resumes output" eventually logged "resumed on eDP-1"
assert_eq "resumed output process is running (SIGCONT)" "$(state_of eDP-1)" "S"

monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
echo "workspace>>1" >&9
assert "switching back to tiled workspace pauses again" eventually bash -c "[[ \$(grep -cx 'paused on eDP-1' '$scratch/log') == 2 ]]"
assert_eq "stopped again on tiled workspace" "$(state_of eDP-1)" "T"

clients "[$(tiled 1 12 42 1256 746),$(floating 1 390 215 500 400)]"
echo "changefloatingmode>>1002,1" >&9
assert_eq "a floating window over a tiled one leaves the output covered" "$(sleep 0.5; state_of eDP-1)" "T"
clients "[$(tiled 1 12 42 621 746),$(floating 1 700 215 500 400)]"
echo "movewindow>>1002,1" >&9
assert "tiled windows that no longer reach the edges resume the output" eventually bash -c "[[ \$(grep -cx 'resumed on eDP-1' '$scratch/log') == 2 ]]"
assert_eq "running again after movewindow>>" "$(state_of eDP-1)" "S"

# A burst of window events is one look at hyprctl, not one per event; and a
# stream of them that never rests is still looked at while it lasts.
mv "$scratch/stubs/hyprctl" "$scratch/stubs/hyprctl.real"
stub hyprctl "[[ \$* != *--batch* ]] || echo look >>'$scratch/looks'; exec '$scratch/stubs/hyprctl.real' \"\$@\""
looks() { wc -l <"$scratch/looks" 2>/dev/null || echo 0; }
echo tick >&9
assert "the supervisor looks when told to" eventually test -s "$scratch/looks"
sleep 0.3
before=$(looks)
printf 'openwindow>>%x,1,foot,foot\n' {1..20} >&9
sleep 0.7
assert_eq "twenty window events at once are one look" "$(($(looks) - before))" 1

before=$(looks)
for _ in {1..30}; do
  echo "movewindow>>1002,1" >&9
  sleep 0.04
done
during=$(($(looks) - before))
assert "events that keep coming are looked at before they end" test "$during" -ge 2
assert "and far less often than they come" test "$during" -lt 30
mv "$scratch/stubs/hyprctl.real" "$scratch/stubs/hyprctl"

echo "background>>background" >&9
assert "supervisor exits cleanly after tiled fallback checks" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
rm -f "$scratch/clients.json"

# status --verbose, for people; the plain status stays the one line the
# selector reads.
: >"$scratch/log"
stub socat "exec cat '$events'"
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}},{"name":"DP-1","width":3840,"height":2160,"scale":1.5,"focused":false,"dpmsStatus":false,"activeWorkspace":{"id":2}}]'
workspaces '[{"id":1,"hasfullscreen":false},{"id":2,"hasfullscreen":false}]'
assert_eq "status says none when nothing runs" "$("$AMBIENT" status)" "none"
assert_eq "and so does the verbose one, with who would answer and the battery choice" "$("$AMBIENT" status --verbose)" \
  $'source=none\ncompositor=fallback\nbattery_mode=20fps'
exec 9<>"$events"
"$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!
assert "the off output is paused" eventually logged "paused on DP-1"
stub systemctl "
case \"\$*\" in
  *is-active*) exit 0 ;;
  *MainPID*) echo $supervisor ;;
  *) exit 1 ;;
esac"
assert_eq "the plain status is unchanged" "$("$AMBIENT" status)" "fake mychoice"
assert_eq "the verbose status names the source, engine, compositor, battery and outputs" "$("$AMBIENT" status --verbose)" \
  $'source=fake\nchoice=mychoice\nengine=run\ncompositor=fallback\nbattery_mode=20fps\non_battery=no\noutput=eDP-1 state=visible program=running\noutput=DP-1 state=off program=paused'
echo 0 >"$scratch/power/AC/online"
mkdir -p "$XDG_CONFIG_HOME/omarchy/ambient"
echo on_battery=off >"$XDG_CONFIG_HOME/omarchy/ambient/battery.conf"
printf '%s\n' "eDP-1 covered 1.50" "DP-1 off 0.00" >"$scratch/ambient.txt"
assert_eq "with the plugin it shows the plugin's own view, and the battery" "$("$AMBIENT" status --verbose)" \
  $'source=fake\nchoice=mychoice\nengine=run\ncompositor=plugin\nbattery_mode=off\non_battery=yes\noutput=eDP-1 state=covered visible=1.50% program=running\noutput=DP-1 state=off visible=0.00% program=paused'
rm -f "$scratch/ambient.txt" "$XDG_CONFIG_HOME/omarchy/ambient/battery.conf"
echo 1 >"$scratch/power/AC/online"
stub systemctl 'exit 1'
echo "background>>background" >&9
assert "supervisor exits cleanly after the status checks" eventually bash -c "! kill -0 $supervisor 2>/dev/null"

finish_tests
