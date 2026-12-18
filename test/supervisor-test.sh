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

# ============================================================ Stage 2C-1
# A web background's host in a cgroup scope of its own, zram reclaim through
# that scope's memory.reclaim (by the host for itself, by the supervisor for a
# host it froze), the Baseline JIT's memory cap, fragment shader scenes drawn
# by omarchy-ambient-gl --shader, and omarchy-ambient-wpe. CPU only: the host,
# the renderers, systemd-run, /proc and the cgroup tree are stand-ins.
real_python=$(command -v python3)
layer_lib_built=false
[[ -r $ROOT/build/omarchy-ambient-layer.so ]] && layer_lib_built=true
stub systemctl 'exit 1'
stub socat "exec cat '$events'"
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
workspaces '[{"id":1,"hasfullscreen":false}]'

# ------------------------------------------------------------ web/host.py
# Imported with a stand-in for PyGObject: what it decides needs no display.
mkdir -p "$scratch/gi/gi/repository" "$scratch/hostscene" "$scratch/wasmscene" "$scratch/wasmfile"
cat >"$scratch/gi/gi/__init__.py" <<'EOF'
def require_version(*_): pass
EOF
cat >"$scratch/gi/gi/repository/__init__.py" <<'EOF'
from types import SimpleNamespace
Gdk = Gio = Gtk = WebKit2 = SimpleNamespace()
GLib = SimpleNamespace(unix_signal_add=None)
EOF
echo '<!doctype html><script type="module" src="scene.js"></script>' >"$scratch/hostscene/index.html"
echo 'requestAnimationFrame(function draw() {})' >"$scratch/hostscene/scene.js"
echo '<!doctype html><script src="physics.js"></script>' >"$scratch/wasmscene/index.html"
echo 'WebAssembly.instantiateStreaming(fetch("physics.bin"))' >"$scratch/wasmscene/physics.js"
echo '<!doctype html>' >"$scratch/wasmfile/index.html"
: >"$scratch/wasmfile/engine.wasm"

PYTHONPATH=$scratch/gi XDG_CACHE_HOME=$scratch/cache "$real_python" - "$ROOT/web/host.py" "$scratch" >"$scratch/host-2c1.out" 2>&1 <<'EOF'
import importlib.util, os, socket, sys, time
from pathlib import Path
from types import SimpleNamespace

host_path, scratch = sys.argv[1], Path(sys.argv[2])


def say(name, ok, detail=''):
    print(('ok   ' if ok else 'FAIL ') + name + (f' ({detail})' if detail and not ok else ''))


def load(scene, **extra):
    for key in [k for k in os.environ if k.startswith(('JSC_', 'OMARCHY_AMBIENT_SETTING_'))
                or k in ('OMARCHY_AMBIENT_FORCE_NO_JIT', 'OMARCHY_AMBIENT_PAUSE')]:
        del os.environ[key]
    os.environ.update({'OMARCHY_AMBIENT_SOURCE': scene, 'OMARCHY_AMBIENT_SOURCE_DIR': str(scratch / scene),
                       'OMARCHY_AMBIENT_TEST_MEM_MB': '16384', **extra})
    spec = importlib.util.spec_from_file_location('host', host_path)
    host = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(host)
    return host


def jit():
    return os.environ.get('JSC_jitMemoryReservationSize')


# --- the Baseline JIT's memory cap
load('hostscene')
say('a scene left with the Baseline JIT gets JSC_jitMemoryReservationSize=8388608',
    jit() == '8388608' and os.environ.get('JSC_useFTLJIT') == '0' and os.environ.get('JSC_useDFGJIT') == '0'
    and 'JSC_useJIT' not in os.environ, jit())
load('wasmscene')
say('a script that names WebAssembly gets 16777216', jit() == '16777216', jit())
load('wasmfile')
say('and so does a scene with a .wasm file', jit() == '16777216', jit())
load('hostscene', OMARCHY_AMBIENT_SETTING_URL='https://example.com')
say('and a remote page, which cannot be read here', jit() == '16777216', jit())
load('hostscene', JSC_jitMemoryReservationSize='33554432')
say('JSC_jitMemoryReservationSize in the environment wins', jit() == '33554432', jit())
load('hostscene', JSC_useDFGJIT='1')
say('with an upper JIT tier turned back on there is no cap', jit() is None, jit())
load('hostscene', OMARCHY_AMBIENT_SETTING_JIT='0')
say('jit=0 keeps its own 4 MiB', jit() == '4194304', jit())
load('hostscene', OMARCHY_AMBIENT_FORCE_NO_JIT='1')
say('and no JIT at all needs none', jit() is None and os.environ.get('JSC_useJIT') == '0', jit())

# --- which cgroup's memory.reclaim may be written
host = load('hostscene')
cgfs, proc = scratch / 'host-cgfs', scratch / 'host-proc'
proc.mkdir()
swap_on, swap_off = proc / 'swaps-on', proc / 'swaps-off'
header = 'Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n'
swap_on.write_text(header + '/dev/zram0                              partition\t8388604\t\t0\t\t100\n')
swap_off.write_text(header)
count = [0]


def cgroup(path, reclaim=True, mode=0o600, line=None):
    count[0] += 1
    listing = proc / f'cgroup-{count[0]}'
    listing.write_text(line if line is not None else f'0::{path}\n')
    if reclaim:
        directory = cgfs / path.lstrip('/')
        directory.mkdir(parents=True, exist_ok=True)
        (directory / 'memory.reclaim').write_text('')
        os.chmod(directory / 'memory.reclaim', mode)
    return str(listing)


def allowed(listing, swaps=swap_on):
    return host.reclaim_file(listing, str(cgfs), str(swaps))


app = '/user.slice/user-1000.slice/user@1000.service/app.slice'
scope = f'{app}/omarchy-ambient-web-eDP-1-4242.scope'
own = cgroup(scope)
say('the host reads its own cgroup', host.own_cgroup(own) == scope, host.own_cgroup(own))
say('an omarchy-ambient-web-* scope of its own is reclaimed',
    allowed(own) == str(cgfs / scope.lstrip('/') / 'memory.reclaim'), allowed(own))
say('never the session scope', allowed(cgroup('/user.slice/user-1000.slice/session-2.scope')) is None)
say('never app.slice', allowed(cgroup(app)) is None)
say('never another app scope', allowed(cgroup(f'{app}/app-foot-1234.scope')) is None)
say("never the supervisor's own unit", allowed(cgroup(f'{app}/omarchy-ambient.service')) is None)
say('never a unit that only borrows the name', allowed(cgroup(f'{app}/omarchy-ambient-web-evil.service')) is None)
say('never a cgroup under the scope', allowed(cgroup(f'{scope}/inner')) is None)
say('never a cgroup that was deleted', allowed(cgroup(f'{scope} (deleted)', reclaim=False)) is None)
say('never a cgroup v1 path', allowed(cgroup('/x', reclaim=False, line='12:memory:/omarchy-ambient-web-a-1.scope\n')) is None)
say('not without swap or zram', allowed(own, swap_off) is None and allowed(own, proc / 'no-swaps') is None)
say('not without a memory.reclaim', allowed(cgroup(f'{app}/omarchy-ambient-web-DP-1-7.scope', reclaim=False)) is None)
if os.geteuid() != 0:
    say('not when memory.reclaim cannot be written',
        allowed(cgroup(f'{app}/omarchy-ambient-web-DP-2-8.scope', mode=0o400)) is None)
say('a preview, a poster and the screensaver reclaim nothing',
    host.reclaim_wanted(False, 'background', ['host.py', 'choice'])
    and not host.reclaim_wanted(True, 'background', ['host.py', '--preview', '0'])
    and not host.reclaim_wanted(False, 'background', ['host.py', '--poster', 'out.png', '3'])
    and not host.reclaim_wanted(False, 'screensaver', ['host.py']))


def wait_for(check, seconds=3.0):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if check():
            return True
        time.sleep(0.01)
    return check()


# --- the write itself, off the main loop
target = Path(allowed(own))
reclaimer = host.CgroupReclaimer(lambda: str(target))
say('the cold trim writes 64 MiB to memory.reclaim',
    reclaimer.enabled and reclaimer.request(host.COLD_RECLAIM_BYTES) and wait_for(lambda: target.read_text() == '67108864'),
    target.read_text())
refused = host.CgroupReclaimer(lambda: None)
say('a host outside such a scope writes nothing', refused.enabled is False and refused.request(1) is False)
moved = {'path': str(target)}
target.write_text('')
late = host.CgroupReclaimer(lambda: moved['path'])
moved['path'] = None
say('the cgroup is looked up again for every write',
    late.request(5) and wait_for(lambda: not late._busy) and target.read_text() == '')
fifo = scratch / 'memory.reclaim.fifo'
os.mkfifo(fifo)
slow = host.CgroupReclaimer(lambda: str(fifo))
started = time.monotonic()
first = slow.request(host.OCCLUDED_RECLAIM_BYTES)
took = time.monotonic() - started
second = slow.request(1)
fd = os.open(fifo, os.O_RDONLY)
data = os.read(fd, 64)
os.close(fd)
say('a write that blocks in the kernel never blocks the main loop, and one is enough at a time',
    first and took < 0.25 and second is False and data == b'268435456' and wait_for(lambda: not slow._busy),
    f'{took:.3f}s {data!r}')

# --- when the host asks: after ready, and occluded three seconds
timers, last = {}, [100]


def timeout_add(ms, callback):
    last[0] += 1
    timers[last[0]] = (ms, callback)
    return last[0]


host.GLib = SimpleNamespace(timeout_add=timeout_add, source_remove=lambda tid: timers.pop(tid, None),
                            IOCondition=SimpleNamespace(IN=1, HUP=16, ERR=8))
asked, hidden = [], []


def scene():
    s = host.Scene.__new__(host.Scene)
    s.preview, s.occluded, s.output, s.cursor_over_window, s.visible_pct = False, False, 'eDP-1', False, 100.0
    s._reclaimer = SimpleNamespace(enabled=True, request=lambda amount: asked.append(amount) or True)
    s._cold_reclaim_timer, s._cold_reclaim_asked = 0, False
    s._occluded_reclaim_timer, s._occluded_reclaim_due = 0, 0.0
    s._occluded_hide_timer, s._view_hidden = 0, False
    s._hypr_sock, s._hypr_watch, s._hypr_buf = None, 0, b''
    s.view = SimpleNamespace(get_is_muted=lambda: True, hide=lambda: hidden.append(True), show=lambda: None)
    s.window = SimpleNamespace(set_app_paintable=lambda _: None)
    s._sync_pixel_budget = lambda **_: False
    s._sync_governor = lambda *_: None
    s._schedule_ambient_query = lambda: None
    s.tell = lambda **_: None
    timers.clear()
    asked.clear()
    hidden.clear()
    return s


def occlude(s, value=True):
    s.occluded = value
    s._sync_occluded_view()


s = scene()
s._schedule_cold_reclaim()
s._schedule_cold_reclaim()
cold = [t for t in timers.values() if t[0] == 3000]
say('ready schedules the cold trim once, 3 s on', len(cold) == 1 and asked == [])
cold[0][1]()
say('and it asks for 64 MiB', asked == [67108864] and s._cold_reclaim_timer == 0, asked)
s = scene()
s._reclaimer = None
s._schedule_cold_reclaim()
occlude(s)
say('without a scope of its own nothing is scheduled', [t for t in timers.values() if t[0] == 3000] == [])

s = scene()
occlude(s)
say('covered, the reclaim waits 3 s beside the 1 s view.hide()',
    sorted(t[0] for t in timers.values()) == [1000, 3000] and asked == [])
occlude(s, False)
say('seen again before that, both timers are gone and nothing was asked',
    timers == {} and s._occluded_reclaim_timer == 0 and s._occluded_hide_timer == 0 and asked == [])
occlude(s)
say('covered 3 s, it asks for 256 MiB', s._on_occluded_reclaim(s._occluded_reclaim_due) is False and asked == [268435456], asked)

s = scene()
occlude(s)
due = s._occluded_reclaim_due
s._on_occluded_reclaim(due + 5)
say('a timer that fires late (frozen by SIGSTOP) counts the 3 s again instead',
    asked == [] and s._occluded_reclaim_timer != 0 and s._occluded_reclaim_due > due)

for name, change in (('pause=none', lambda s: setattr(host, 'PAUSE_MODE', 'none')),
                     ('always-animate', lambda s: setattr(host, 'ALWAYS_ANIMATE', scratch)),
                     ('a scene that can be heard', lambda s: setattr(s.view, 'get_is_muted', lambda: False))):
    s = scene()
    kept = host.PAUSE_MODE, host.ALWAYS_ANIMATE
    change(s)
    occlude(s)
    s._on_occluded_reclaim(s._occluded_reclaim_due)
    host.PAUSE_MODE, host.ALWAYS_ANIMATE = kept
    say(f'{name} is left its memory', asked == [], asked)

# What Hyprland queued on socket2 before a SIGCONT is read before either timer acts.
s = scene()
ours, hyprland = socket.socketpair()
ours.setblocking(False)
s._hypr_sock = ours
occlude(s)
hyprland.sendall(b'ambient>>eDP-1,visible\n')
s._on_occluded_reclaim(s._occluded_reclaim_due)
say('an ambient>>visible already queued calls the reclaim off',
    s.occluded is False and asked == [] and s._occluded_reclaim_timer == 0 and s._occluded_hide_timer == 0)
occlude(s)
hyprland.sendall(b'ambient>>eDP-1,visible\n')
s._on_occluded_hide_timeout()
say('and view.hide() too', s.occluded is False and hidden == [] and s._view_hidden is False)
occlude(s)
s._on_occluded_hide_timeout()
say('with nothing queued, a covered view is hidden as before', hidden == [True] and s._view_hidden is True)
print('host checks done')
EOF
cat "$scratch/host-2c1.out"
failures=$((failures + $(grep -c '^FAIL' "$scratch/host-2c1.out")))
assert "the host checks ran to their end" grep -qx 'host checks done' "$scratch/host-2c1.out"

# ------------------------------------------------------------ stand-ins
# omarchy-ambient-gl: --check fails for a shader that reads an iChannel
# texture, as the real one does. python3 is web/host.py: it stays up under
# the supervisor, and with FAKE_CGROUP it is in that cgroup of the stand-in
# tree. omarchy-ambient-wpe passes its --check unless told not to.
gl_calls=$scratch/gl.calls host_calls=$scratch/host.calls wpe_calls=$scratch/wpe.calls scope_calls=$scratch/scope.calls
stub fake-gl '
shader=
for ((i = 1; i < $#; i++)); do
  if [[ ${!i} == --shader ]]; then j=$((i + 1)); shader=${!j}; fi
done
if [[ " $* " == *" --check "* ]]; then
  [[ -z $shader ]] || ! grep -q iChannel "$shader" || exit 1
  exit "${FAKE_GL_CHECK:-0}"
fi
echo "$*" >>"'"$gl_calls"'"
[[ " $* " == *" --preview "* ]] || exec sleep infinity'
stub python3 '
[[ $1 != -c ]] || exit 0
if [[ $1 == */web/host.py ]]; then
  echo "$$ $* [preload=$LD_PRELOAD pause=$OMARCHY_AMBIENT_PAUSE]" >>"'"$host_calls"'"
  if [[ -n ${FAKE_CGROUP:-} ]]; then
    mkdir -p "$OMARCHY_AMBIENT_PROC_FS/$$" "$OMARCHY_AMBIENT_CGROUP_FS$FAKE_CGROUP"
    echo "0::$FAKE_CGROUP" >"$OMARCHY_AMBIENT_PROC_FS/$$/cgroup"
    : >"$OMARCHY_AMBIENT_CGROUP_FS$FAKE_CGROUP/memory.reclaim"
  fi
  [[ -z ${OMARCHY_AMBIENT_RUNTIME:-} ]] || exec sleep infinity
  exit 0
fi
exec "'"$real_python"'" "$@"'
stub fake-wpe '
[[ " $* " != *" --check "* ]] || exit "${FAKE_WPE_CHECK:-0}"
echo "$$ $* [preload=$LD_PRELOAD]" >>"'"$wpe_calls"'"
[[ -z ${FAKE_WPE_DIES:-} ]] || exit 1
[[ -z ${OMARCHY_AMBIENT_RUNTIME:-} ]] || exec sleep infinity'
export OMARCHY_AMBIENT_GL_BIN=$scratch/stubs/fake-gl OMARCHY_AMBIENT_WPE_BIN=
reset_calls() { : >"$gl_calls"; : >"$host_calls"; : >"$wpe_calls"; : >"$scope_calls"; }
reset_calls

# ------------------------------------------------------------ fragment shader scenes
shaders=$scratch/shaders
export OMARCHY_AMBIENT_PATH=$shaders
mkdir -p "$shaders"/{plasma,single,both,texture,texpage,asset,two}
frag='void mainImage(out vec4 color, in vec2 at) { color = vec4(at / iResolution.xy, 0.5 + 0.5 * sin(iTime), 1.0); }'
textured='void mainImage(out vec4 color, in vec2 at) { color = texture(iChannel0, at / iResolution.xy); }'
echo "$frag" >"$shaders/plasma/shader.frag"
echo "$frag" >"$shaders/single/waves.glsl"
echo "$frag" >"$shaders/both/shader.glsl"
echo '<title>Both Ways</title>' >"$shaders/both/index.html"
echo "$textured" >"$shaders/texture/shader.frag"
echo "$textured" >"$shaders/texpage/shader.frag"
echo '<title>Textured Page</title>' >"$shaders/texpage/index.html"
echo '<title>Asset</title>' >"$shaders/asset/index.html"
echo "$frag" >"$shaders/asset/tint.frag"
echo "$frag" >"$shaders/two/a.frag"
echo "$frag" >"$shaders/two/b.frag"
echo "$frag" >"$shaders/ripple.frag"
echo "$frag" >"$shaders/glow.glsl"

assert_eq "shader scenes are found: shader.frag or shader.glsl, a directory's only shader, and loose .frag and .glsl files" \
  "$("$AMBIENT" list | cut -f2 | sort | paste -sd' ')" "asset both glow plasma ripple single texpage texture"
assert_eq "a shader alone is named for its id" "$("$AMBIENT" list | awk -F'\t' '$2 == "plasma" { print $1 }')" "plasma"
assert_eq "beside a page, the scene keeps the page's title" "$("$AMBIENT" list | awk -F'\t' '$2 == "both" { print $1 }')" "Both Ways"

eval "$(sed -n '/^plain_scene() {/,/^}/p; /^loose_scene() {/,/^}/p; /^dir_shader() {/,/^}/p; /^scene_shader() {/,/^}/p; /^scene_defaults() {/,/^}/p; /^settings_lines() {/,/^}/p; /^load_settings() {/,/^}/p; /^page_title_reply() {/,/^}/p; /^setting_reply() {/,/^}/p; /^setting() {/,/^}/p; /^scene_page_reply() {/,/^}/p; /^scene_page() {/,/^}/p; /^page_source() {/,/^}/p; /^web_source() {/,/^}/p; /^svg_bin() {/,/^}/p; /^gl_bin() {/,/^}/p; /^gl_scene() {/,/^}/p; /^GL_SCENES=/p; /^shader_ready() {/,/^}/p; /^shader_command() {/,/^}/p; /^scene_engine() {/,/^}/p; /^source_dir_reply() {/,/^}/p; /^source_dir() {/,/^}/p; /^wpe_bin() {/,/^}/p; /^own_cgroup() {/,/^}/p; /^web_reclaim_file() {/,/^}/p' "$AMBIENT")"
CONFIG_DIR=$XDG_CONFIG_HOME/omarchy/ambient SOURCE_PATH=$shaders builtin_sources=$ROOT/sources root=$ROOT
SETTINGS_MEMO= memo_settings=false
svg_host= gl_host= wpe_host=$scratch/none placement=background
engine_of() { local dir; dir=$(source_dir "$1") && scene_engine "$1" "$dir"; }

assert_eq "a directory's only .glsl is its shader" "$(scene_shader single "$shaders/single")" "$shaders/single/waves.glsl"
assert_eq "a loose <id>.frag is its shader" "$(scene_shader ripple "$shaders")" "$shaders/ripple.frag"
assert "a shader beside a page under another name is the page's own" bash -c "$(declare -f dir_shader scene_shader); ! scene_shader asset '$shaders/asset'"
assert "two shaders and no shader.frag are no scene" bash -c "$(declare -f dir_shader scene_shader); ! scene_shader two '$shaders/two'"
for scene in plasma single ripple glow both; do
  assert_eq "$scene is drawn by omarchy-ambient-gl --shader" "$(engine_of "$scene")" "shader"
done
assert_eq "a page that brings its own shader file stays with WebKit" "$(engine_of asset)" "web"
assert_eq "a shader that fails --check (iChannel0) falls back to its index.html" "$(engine_of texpage)" "web"
assert_eq "and without a page nothing draws it" "$(engine_of texture)" "none"
assert_eq "OMARCHY_AMBIENT_FORCE_WEB=1 keeps the page" "$(OMARCHY_AMBIENT_FORCE_WEB=1 engine_of both)" "web"
assert_eq "without omarchy-ambient-gl the page draws the scene" "$(OMARCHY_AMBIENT_GL_BIN=$scratch/none engine_of both)" "web"
assert_eq "and a shader alone has nothing to draw it" "$(OMARCHY_AMBIENT_GL_BIN=$scratch/none engine_of plasma)" "none"
mkdir -p "$CONFIG_DIR"
for value in web webkitgtk; do
  echo "engine=$value" >"$CONFIG_DIR/both.conf"
  assert_eq "engine=$value in the user's settings keeps the page" "$(engine_of both)" "web"
done
rm -f "$CONFIG_DIR/both.conf"
if [[ -x $ROOT/build/omarchy-ambient-gl ]] && "$ROOT/build/omarchy-ambient-gl" --help 2>&1 | grep -q -- '--shader'; then
  assert_eq "the real renderer's --check takes a Shadertoy shader" "$(OMARCHY_AMBIENT_GL_BIN=$ROOT/build/omarchy-ambient-gl engine_of plasma)" "shader"
  assert_eq "and refuses one that reads iChannel0: the page draws it" "$(OMARCHY_AMBIENT_GL_BIN=$ROOT/build/omarchy-ambient-gl engine_of texpage)" "web"
fi

assert_eq "a shader alone checks out" "$("$AMBIENT" check "$shaders/plasma" 2>&1)" "plasma: ok"
assert_eq "the check names a shader nothing can draw" "$("$AMBIENT" check "$shaders/texture" 2>&1)" \
  "texture: shader.frag is not a shader omarchy-ambient-gl draws by itself, and there is no page to fall back to"
assert_eq "and it does not start" "$("$AMBIENT" start texture 2>&1)" \
  "texture needs a shader omarchy-ambient-gl draws by itself (no iChannel textures or buffers)"

OMARCHY_AMBIENT_LAYER=overlay OMARCHY_AMBIENT_NAMESPACE=ns OMARCHY_AMBIENT_ON_BATTERY=full OMARCHY_AMBIENT_ENERGY_SAVER=0 \
  OMARCHY_AMBIENT_SETTING_REST_FPS=0 placement=screensaver shader_command plasma "$shaders/plasma" ""
assert_eq "as the screensaver it gets --screensaver, and --rest-fps after --energy-saver" "${gl_run[*]:1}" \
  "--shader $shaders/plasma/shader.frag --name plasma --layer overlay --namespace ns --fps 30 --on-battery full --energy-saver=off --rest-fps 0 --screensaver --fade-in 300"

reset_calls
"$AMBIENT" preview ripple eDP-1 10,20,300,200 14 </dev/null
assert_eq "the selector's preview of a loose shader runs omarchy-ambient-gl --shader --preview in the carousel's box" "$(cat "$gl_calls")" \
  "--shader $shaders/ripple.frag --name ripple --output eDP-1 --layer overlay --namespace omarchy-ambient-selector-web --fps 30 --on-battery 20fps --preview 14 --preview-rect 10,20,300,200"
assert "and no browser" test ! -s "$host_calls"
assert_eq "a shader nothing draws has no preview" "$("$AMBIENT" preview texture eDP-1 10,20,300,200 14 2>&1 </dev/null; echo $?)" \
  $'texture is a shader omarchy-ambient-gl cannot draw here, and it has no page\n2'

# As the background, under the supervisor.
run_scene() {
  reset_calls
  : >"$scratch/log"
  exec 9<>"$events"
  "$AMBIENT" run "$1" >"$scratch/log" 2>&1 &
  supervisor=$!
  eventually logged "started $1 on eDP-1"
}
end_scene() {
  echo "background>>background" >&9
  eventually bash -c "! kill -0 $supervisor 2>/dev/null"
}
run_scene plasma
assert "a shader scene starts as the background" eventually test -s "$gl_calls"
assert_eq "omarchy-ambient-gl --shader gets the scene's name and the standard flags" "$(cat "$gl_calls")" \
  "--shader $shaders/plasma/shader.frag --name plasma --output eDP-1 --layer bottom --namespace omarchy-ambient-plasma --fps 30 --on-battery 20fps --energy-saver=on --fade-in 300"
assert "and no browser" test ! -s "$host_calls"
assert_eq "the status names the engine" "$(stub systemctl "[[ \$* == *is-active* ]] || { [[ \$* == *MainPID* ]] && echo $supervisor; }"; "$AMBIENT" status --verbose | sed -n 's/^engine=//p'; stub systemctl 'exit 1')" "shader"
end_scene

if $layer_lib_built; then
  run_scene texpage
  assert "a shader that fails --check runs its index.html in web/host.py" eventually test -s "$host_calls"
  assert "and omarchy-ambient-gl draws nothing" test ! -s "$gl_calls"
  assert_eq "the host learns the scene's pause" "$(sed -n 's/.*pause=\([a-z]*\)\]$/\1/p' "$host_calls")" "stop"
  end_scene

  # ---------------------------------------------------------- omarchy-ambient-wpe
  web_env=(OMARCHY_AMBIENT_SOURCE=asset "OMARCHY_AMBIENT_SOURCE_DIR=$shaders/asset" OMARCHY_AMBIENT_OUTPUT=eDP-1 OMARCHY_AMBIENT_PLACEMENT=background)
  web_host_line() { echo "$ROOT/web/host.py$1 [preload=$ROOT/build/omarchy-ambient-layer.so pause=]"; }
  ran() { cut -d' ' -f2- "$1"; }
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_WPE_BIN="$scratch/none" "$AMBIENT" web mychoice </dev/null
  assert_eq "without omarchy-ambient-wpe the scene runs in web/host.py" "$(ran "$host_calls")" "$(web_host_line " mychoice")"
  assert "and nothing else" test ! -s "$wpe_calls"
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_WPE_BIN="$scratch/stubs/fake-wpe" "$AMBIENT" web mychoice </dev/null
  assert_eq "an omarchy-ambient-wpe that passes its --check is preferred: the host's arguments, and no layer library" "$(ran "$wpe_calls")" \
    "mychoice [preload=]"
  assert "and web/host.py does not run" test ! -s "$host_calls"
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_WPE_BIN="$scratch/stubs/fake-wpe" FAKE_WPE_CHECK=1 "$AMBIENT" web </dev/null
  assert_eq "one that fails its --check (no libWPEWebKit) leaves the scene to web/host.py" "$(ran "$host_calls")" "$(web_host_line "")"
  assert "and does not run" test ! -s "$wpe_calls"
  for forced in OMARCHY_AMBIENT_SETTING_ENGINE=webkitgtk OMARCHY_AMBIENT_WEB_ENGINE=webkitgtk; do
    reset_calls
    env "${web_env[@]}" OMARCHY_AMBIENT_WPE_BIN="$scratch/stubs/fake-wpe" "$forced" "$AMBIENT" web </dev/null
    assert_eq "${forced#OMARCHY_AMBIENT_} keeps web/host.py" "$(ran "$host_calls")$(cat "$wpe_calls")" "$(web_host_line "")"
  done
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_WPE_BIN="$scratch/stubs/fake-wpe" "$AMBIENT" web --preview 0 </dev/null
  assert_eq "the selector's preview is always web/host.py's" "$(ran "$host_calls")$(cat "$wpe_calls")" "$(web_host_line " --preview 0")"
  mkdir -p "$scratch/lib/web" "$scratch/flat"
  cp "$scratch/stubs/fake-wpe" "$scratch/lib/web/omarchy-ambient-wpe"
  cp "$scratch/stubs/fake-wpe" "$scratch/flat/omarchy-ambient-wpe"
  assert_eq "omarchy-ambient-wpe is looked for under OMARCHY_AMBIENT_LIB/web" "$(unset OMARCHY_AMBIENT_WPE_BIN; OMARCHY_AMBIENT_LIB=$scratch/lib wpe_bin)" \
    "$scratch/lib/web/omarchy-ambient-wpe"
  assert_eq "and in OMARCHY_AMBIENT_LIB itself" "$(unset OMARCHY_AMBIENT_WPE_BIN; OMARCHY_AMBIENT_LIB=$scratch/flat wpe_bin)" \
    "$scratch/flat/omarchy-ambient-wpe"

  # An omarchy-ambient-wpe that passes its check and then dies gives way.
  export OMARCHY_AMBIENT_WPE_BIN=$scratch/stubs/fake-wpe FAKE_WPE_DIES=1
  run_scene asset
  assert "omarchy-ambient-wpe is tried first" eventually test -s "$wpe_calls"
  echo tick >&9
  assert "it died at once: the scene is started again" eventually logged "restarting on eDP-1"
  assert "by web/host.py this time" eventually test -s "$host_calls"
  end_scene
  export OMARCHY_AMBIENT_WPE_BIN=
  unset FAKE_WPE_DIES

  # ---------------------------------------------------------- a scope of its own
  # systemd-run --scope execs its command: so does the stand-in, and the
  # host has the pid the scope was named for.
  stub systemd-run '
echo "$*" >>"'"$scope_calls"'"
while (($# > 0)) && [[ $1 != -- ]]; do shift; done
shift
[[ $1 != true ]] || exit "${FAKE_SCOPE_PROBE:-0}"
[[ -z ${FAKE_SCOPE_FAILS:-} ]] || exit 1
exec "$@"'
  scope_props="-p MemoryAccounting=yes -p Delegate=yes"
  reset_calls
  env "${web_env[@]}" "$AMBIENT" web mychoice </dev/null
  assert "without a user manager's socket (a test, a bare TTY) systemd-run is never asked" test ! -s "$scope_calls"
  assert_eq "and the host runs as it always has" "$(ran "$host_calls")" "$(web_host_line " mychoice")"

  "$real_python" -c 'import socket, sys; socket.socket(socket.AF_UNIX).bind(sys.argv[1])' "$XDG_RUNTIME_DIR/bus"
  reset_calls
  env "${web_env[@]}" "$AMBIENT" web mychoice </dev/null
  host_pid=$(cut -d' ' -f1 "$host_calls")
  assert_eq "a background's host is probed for, then run in omarchy-ambient-web-<output>-<pid>.scope" "$(cat "$scope_calls")" \
    "--user --scope --quiet --collect --unit=omarchy-ambient-scope-probe-$host_pid.scope $scope_props -- true
--user --scope --quiet --collect --unit=omarchy-ambient-web-eDP-1-$host_pid.scope $scope_props -- env LD_PRELOAD=$ROOT/build/omarchy-ambient-layer.so python3 $ROOT/web/host.py mychoice"
  assert_eq "the host keeps the pid the scope is named for, the layer library and its arguments" "$(ran "$host_calls")" "$(web_host_line " mychoice")"
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_OUTPUT= "$AMBIENT" web </dev/null
  assert "a host for every output is in omarchy-ambient-web-all-<pid>.scope" grep -q -- "--unit=omarchy-ambient-web-all-$(cut -d' ' -f1 "$host_calls").scope " "$scope_calls"
  reset_calls
  env "${web_env[@]}" "OMARCHY_AMBIENT_OUTPUT=HDMI A/1" "$AMBIENT" web </dev/null
  assert "an output's name is made safe for a unit" grep -q -- "--unit=omarchy-ambient-web-HDMI_A_1-$(cut -d' ' -f1 "$host_calls").scope " "$scope_calls"
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_WPE_BIN="$scratch/stubs/fake-wpe" "$AMBIENT" web </dev/null
  assert "omarchy-ambient-wpe runs in the scope too" grep -q -- "-- env LD_PRELOAD= $scratch/stubs/fake-wpe\$" "$scope_calls"

  mkdir -p "$scratch/selfproc/self"
  echo "0::/user.slice/user-1000.slice/user@1000.service/app.slice/omarchy-ambient.service" >"$scratch/selfproc/self/cgroup"
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_PROC_FS="$scratch/selfproc" "$AMBIENT" web </dev/null
  assert_eq "under the supervisor's unit the scope is bound to it, and ends with it" "$(grep -c -- " $scope_props -p BindsTo=omarchy-ambient.service -- " "$scope_calls")" "2"
  echo "0::/user.slice/user-1000.slice/user@1000.service/app.slice/omarchy-ambient-web-eDP-1-7.scope" >"$scratch/selfproc/self/cgroup"
  reset_calls
  env "${web_env[@]}" OMARCHY_AMBIENT_PROC_FS="$scratch/selfproc" "$AMBIENT" web </dev/null
  assert "a host already in such a scope is not put in another" test ! -s "$scope_calls" -a -s "$host_calls"

  reset_calls
  env "${web_env[@]}" FAKE_SCOPE_PROBE=1 "$AMBIENT" web mychoice </dev/null
  assert_eq "when the probe scope cannot be started, only it was asked for" "$(wc -l <"$scope_calls")" "1"
  assert_eq "and the host runs directly" "$(ran "$host_calls")" "$(web_host_line " mychoice")"
  for unscoped in "OMARCHY_AMBIENT_NO_WEB_SCOPE=1 web" "OMARCHY_AMBIENT_PLACEMENT=screensaver web" "X=1 web --preview 0" "X=1 web --poster $scratch/poster.png 1"; do
    reset_calls
    env "${web_env[@]}" ${unscoped%% *} "$AMBIENT" ${unscoped#* } </dev/null
    assert "no scope with ${unscoped/X=1 /}" test ! -s "$scope_calls" -a -s "$host_calls"
  done

  # A scope that starts for the probe and not for the host: the supervisor
  # runs the host again without one.
  export FAKE_SCOPE_FAILS=1
  run_scene asset
  assert "the scope is asked for" eventually grep -q -- '--unit=omarchy-ambient-web-eDP-1-' "$scope_calls"
  echo tick >&9
  assert "its host never started: the scene is started again" eventually logged "restarting on eDP-1"
  assert "outside a scope this time" eventually test -s "$host_calls"
  assert_eq "which was asked for only once" "$(grep -c -- '--unit=omarchy-ambient-web-' "$scope_calls")" "1"
  end_scene
  unset FAKE_SCOPE_FAILS
  rm -f "$XDG_RUNTIME_DIR/bus"
  stub systemd-run 'printf "%s\n" "$*" >>"$HOME/systemd-run.calls"; exit 1'

  # ---------------------------------------------------------- reclaim of a frozen host
  # The supervisor freezes a covered host at once, before the host's own
  # timer can run: it writes to the scope's memory.reclaim itself, once the
  # host has stayed frozen.
  fake_proc=$scratch/proc fake_cgroups=$scratch/cgroups
  app_slice=/user.slice/user-1000.slice/user@1000.service/app.slice
  mkdir -p "$fake_proc" "$fake_cgroups"
  printf 'Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n/dev/zram0                              partition\t8388604\t\t0\t\t100\n' >"$fake_proc/swaps"
  export OMARCHY_AMBIENT_PROC_FS=$fake_proc OMARCHY_AMBIENT_CGROUP_FS=$fake_cgroups OMARCHY_AMBIENT_RECLAIM_DELAY=1.5
  export FAKE_CGROUP=$app_slice/omarchy-ambient-web-eDP-1-1.scope
  reclaim=$fake_cgroups$FAKE_CGROUP/memory.reclaim
  run_scene asset
  assert "the host of a web background starts in its scope" eventually test -e "$reclaim"
  workspaces '[{"id":1,"hasfullscreen":true}]'
  echo "fullscreen>>1" >&9
  assert "a covered web background is frozen" eventually logged "paused on eDP-1"
  assert "nothing is reclaimed the moment it is frozen" test ! -s "$reclaim"
  workspaces '[{"id":1,"hasfullscreen":false}]'
  echo "fullscreen>>0" >&9
  assert "seen again before the delay, it resumes" eventually logged "resumed on eDP-1"
  sleep 1.8
  assert "and a pause that short reclaims nothing" test ! -s "$reclaim"
  workspaces '[{"id":1,"hasfullscreen":true}]'
  echo "fullscreen>>1" >&9
  assert "frozen and left frozen" eventually bash -c "[[ \$(grep -cx 'paused on eDP-1' '$scratch/log') == 2 ]]"
  assert "256 MiB are asked back from its own scope" eventually bash -c "[[ \$(cat '$reclaim') == 268435456 ]]"
  assert_eq "while it stays frozen" "$(state_of eDP-1)" "T"
  workspaces '[{"id":1,"hasfullscreen":false}]'
  end_scene
  unset FAKE_CGROUP

  # A host in any other cgroup is frozen and nothing more.
  export FAKE_CGROUP=/user.slice/user-1000.slice/session-2.scope OMARCHY_AMBIENT_RECLAIM_DELAY=0.2
  reclaim=$fake_cgroups$FAKE_CGROUP/memory.reclaim
  run_scene asset
  eventually test -e "$reclaim"
  workspaces '[{"id":1,"hasfullscreen":true}]'
  echo "fullscreen>>1" >&9
  assert "a host in the session's own cgroup is frozen too" eventually logged "paused on eDP-1"
  sleep 0.8
  assert "and the session's memory.reclaim is never written" test -e "$reclaim" -a ! -s "$reclaim"
  workspaces '[{"id":1,"hasfullscreen":false}]'
  end_scene
  unset FAKE_CGROUP OMARCHY_AMBIENT_PROC_FS OMARCHY_AMBIENT_CGROUP_FS OMARCHY_AMBIENT_RECLAIM_DELAY
else
  echo "skip the web host launches: build the layer library first"
fi

# Which cgroup the supervisor writes to, by the frozen program's pid.
CGROUP_FS=$scratch/guard-cgroups PROC_FS=$scratch/guard-proc WEB_SCOPE_PREFIX=omarchy-ambient-web-
app_slice=/user.slice/user-1000.slice/user@1000.service/app.slice
guard_pid=100
in_cgroup() {
  guard_pid=$((guard_pid + 1))
  mkdir -p "$PROC_FS/$guard_pid" "$CGROUP_FS$1"
  echo "0::$1" >"$PROC_FS/$guard_pid/cgroup"
  : >"$CGROUP_FS$1/memory.reclaim"
}
swap_on() { printf 'Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n/dev/zram0                              partition\t8388604\t\t0\t\t100\n' >"$PROC_FS/swaps"; }
mkdir -p "$PROC_FS"
swap_on
in_cgroup "$app_slice/omarchy-ambient-web-eDP-1-4242.scope"
web_pid=$guard_pid
assert "the supervisor reclaims from a web host's own scope" web_reclaim_file "$web_pid"
assert_eq "through that scope's memory.reclaim" "$web_reclaim_path" "$CGROUP_FS$app_slice/omarchy-ambient-web-eDP-1-4242.scope/memory.reclaim"
for other in /user.slice/user-1000.slice/session-2.scope "$app_slice" "$app_slice/app-foot-1234.scope" "$app_slice/omarchy-ambient.service" \
  "$app_slice/omarchy-ambient-web-evil.service" "$app_slice/omarchy-ambient-web-eDP-1-4242.scope/inner"; do
  in_cgroup "$other"
  assert "never from ${other##*/}" bash -c "$(declare -f own_cgroup web_reclaim_file); CGROUP_FS='$CGROUP_FS' PROC_FS='$PROC_FS' WEB_SCOPE_PREFIX=$WEB_SCOPE_PREFIX; ! web_reclaim_file $guard_pid && [[ -z \$web_reclaim_path ]]"
done
assert "never for a process that is gone" bash -c "$(declare -f own_cgroup web_reclaim_file); CGROUP_FS='$CGROUP_FS' PROC_FS='$PROC_FS' WEB_SCOPE_PREFIX=$WEB_SCOPE_PREFIX; ! web_reclaim_file 99999"
printf 'Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n' >"$PROC_FS/swaps"
assert "not without swap or zram" bash -c "$(declare -f own_cgroup web_reclaim_file); CGROUP_FS='$CGROUP_FS' PROC_FS='$PROC_FS' WEB_SCOPE_PREFIX=$WEB_SCOPE_PREFIX; ! web_reclaim_file $web_pid"
swap_on
if ((EUID != 0)); then
  chmod 400 "$CGROUP_FS$app_slice/omarchy-ambient-web-eDP-1-4242.scope/memory.reclaim"
  assert "not when memory.reclaim cannot be written" bash -c "$(declare -f own_cgroup web_reclaim_file); CGROUP_FS='$CGROUP_FS' PROC_FS='$PROC_FS' WEB_SCOPE_PREFIX=$WEB_SCOPE_PREFIX; ! web_reclaim_file $web_pid"
fi

# Pausing by hand reaches the hosts in their scopes as well as the unit.
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; [[ $* == *is-active* || $* == *" kill "* ]]'
: >"$HOME/systemctl.calls"
"$AMBIENT" pause
"$AMBIENT" resume
assert_eq "pause and resume signal the unit and the web scopes" "$(grep ' kill ' "$HOME/systemctl.calls")" \
  '--user kill -s STOP omarchy-ambient
--user kill -s STOP omarchy-ambient-web-*.scope
--user kill -s CONT omarchy-ambient
--user kill -s CONT omarchy-ambient-web-*.scope'
stub systemctl 'exit 1'

# ------------------------------------------------------------ the selector
"$real_python" - "$ROOT/contrib/background-selector/background_selector.py" "$shaders" "$scratch" >"$scratch/selector-2c1.out" 2>&1 <<'EOF'
import importlib.util, os, sys
from pathlib import Path
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('ambient_background_selector', sys.argv[1])
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
shaders, scratch = Path(sys.argv[2]), Path(sys.argv[3])
missing = Path('/nonexistent/omarchy-ambient-2c1')
m.SOURCE_DIRS, m.WEB_DIR, m.PARALLAX_DIR, m.TARGET, m.WEB_POSTERS = [], shaders, missing, missing, missing
m.CONFIG = scratch / 'selector-config'
m.CONFIG.mkdir()


def say(name, ok, detail=''):
    print(('ok   ' if ok else 'FAIL ') + name + (f' ({detail})' if detail and not ok else ''))


def web():
    return {i['id']: i for i in m.choices('web')}


found = web()
say('the selector finds shader scenes among the web ones, in directories and loose',
    sorted(found) == ['asset', 'both', 'glow', 'plasma', 'ripple', 'single', 'texpage', 'texture'], sorted(found))
say('a shader omarchy-ambient-gl draws is previewed as the native scenes are, under Web',
    all(found[i]['kind'] == 'gl' and found[i]['category'] == 'web' for i in ('plasma', 'single', 'both', 'ripple', 'glow')),
    {i: (found[i]['kind'], found[i]['category']) for i in found})
say("a page with a shader file of its own stays an HTML scene", found['asset']['kind'] == 'web')
say('a shader alone is named for its id, and beside a page for its title',
    found['plasma']['label'] == 'plasma' and found['both']['label'] == 'Both Ways' and 'page' not in m.scene_settings('plasma'))
say('the shader is the one omarchy-ambient draws',
    m.scene_shader('single') == shaders / 'single/waves.glsl' and m.scene_shader('ripple') == shaders / 'ripple.frag'
    and m.scene_shader('both') == shaders / 'both/shader.glsl' and m.scene_shader('asset') is None and m.locate('two') is None)
rows = [r.split('\t') for r in m.format_preview_list_11('web').splitlines()]
say('the carousel is told so', ['gl', 'plasma', 'plasma'] in [r[:3] for r in rows] and all(r[10] == 'web' for r in rows), rows)
(m.CONFIG / 'both.conf').write_text('engine=web\n')
say('engine=web keeps the page', web()['both']['kind'] == 'web')
(m.CONFIG / 'both.conf').unlink()
os.environ['OMARCHY_AMBIENT_GL_BIN'] = '/nonexistent/omarchy-ambient-gl'
say('without omarchy-ambient-gl they are plain web scenes', {i['kind'] for i in web().values()} == {'web'})
with patch.object(os, 'execvp') as execvp:
    m.main(['--preview-web', 'ripple', 'DP-1', '10,20,768,475', '28'])
say('the live preview goes through omarchy-ambient preview, which runs omarchy-ambient-gl --shader --preview',
    execvp.call_args[0] == (m.AMBIENT, [m.AMBIENT, 'preview', 'ripple', 'DP-1', '10,20,768,475', '28']), execvp.call_args)
print('selector checks done')
EOF
cat "$scratch/selector-2c1.out"
failures=$((failures + $(grep -c '^FAIL' "$scratch/selector-2c1.out")))
assert "the selector checks ran to their end" grep -qx 'selector checks done' "$scratch/selector-2c1.out"

finish_tests
