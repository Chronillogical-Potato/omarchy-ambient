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
# 2 tiled windows covering >=95% pause via SIGSTOP, floating window keeps it
# visible, and switching workspace away resumes via SIGCONT.
: >"$scratch/log"
: >"$scratch/runs"
stub socat "exec cat '$events'"
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
workspaces '[{"id":1,"hasfullscreen":false},{"id":3,"hasfullscreen":false}]'
clients '[{"workspace":{"id":1},"size":[480,320],"floating":true,"mapped":true,"hidden":false}]'
exec 9<>"$events"
"$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
supervisor=$!
assert "starts visible with 1 small floating window" eventually logged "started fake mychoice on eDP-1"
assert_eq "program stays running under floating window" "$(state_of eDP-1)" "S"

clients '[{"workspace":{"id":1},"size":[625,750],"floating":false,"mapped":true,"hidden":false},{"workspace":{"id":1},"size":[625,750],"floating":false,"mapped":true,"hidden":false}]'
echo "openwindow>>1002,1,foot,foot" >&9
assert "opening 2nd tiled window covering >=95% pauses output on openwindow>>" eventually logged "paused on eDP-1"
assert_eq "tiled-covered output process is stopped (SIGSTOP)" "$(state_of eDP-1)" "T"

monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":3}}]'
echo "workspace>>3" >&9
assert "switching workspace away from tiled windows resumes output" eventually logged "resumed on eDP-1"
assert_eq "resumed output process is running (SIGCONT)" "$(state_of eDP-1)" "S"

monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"reserved":[0,30,0,0],"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
echo "workspace>>1" >&9
assert "switching back to tiled workspace pauses again" eventually bash -c "[[ \$(grep -cx 'paused on eDP-1' '$scratch/log') == 2 ]]"
assert_eq "stopped again on tiled workspace" "$(state_of eDP-1)" "T"

clients '[{"workspace":{"id":1},"size":[625,750],"floating":false,"mapped":true,"hidden":false},{"workspace":{"id":1},"size":[500,400],"floating":true,"mapped":true,"hidden":false}]'
echo "changefloatingmode>>1002,1" >&9
assert "floating one of the tiled windows drops below 95% and resumes" eventually bash -c "[[ \$(grep -cx 'resumed on eDP-1' '$scratch/log') == 2 ]]"
assert_eq "running again after changefloatingmode>>" "$(state_of eDP-1)" "S"

echo "background>>background" >&9
assert "supervisor exits cleanly after tiled fallback checks" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
rm -f "$scratch/clients.json"

finish_tests
