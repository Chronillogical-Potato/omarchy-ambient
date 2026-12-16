#!/bin/bash

# Ambient replaces OWE while it is enabled and gives it back when disabled or
# removed: a marker with owed's prior state, a drop-in whose ExecCondition
# keeps systemd from starting owed (until Ambient is gone), and a path unit
# that hands a video picked through Omarchy's menu to Ambient. A supervisor
# without the takeover stops owed for its session and starts it again after.

source "$(dirname "$0")/lib.sh"

export OMARCHY_AMBIENT_PATH=$scratch/sources
marker=$HOME/.local/state/omarchy/ambient-replaced-owe
units=$XDG_CONFIG_HOME/systemd/user
dropin=$units/owed.service.d/50-omarchy-ambient.conf
bg_path=$units/omarchy-ambient-bg.path
bg_service=$units/omarchy-ambient-bg.service
calls=$HOME/systemctl.calls
shell_calls=$HOME/omarchy-shell.calls

stub omarchy-shell 'printf "%s\n" "$*" >>"$HOME/omarchy-shell.calls"'
stub systemd-run 'printf "%s\n" "$*" >>"$HOME/systemd-run.calls"; exit 0'
stub owe "
case \$1 in
  status) echo '{\"manual_pause\":false}' ;;
  *) echo \"\$1\" >>'$scratch/owe.log' ;;
esac"
# Taking over needs a video engine that runs; this machine may have none built.
stub video-engine 'exit 0'
export OMARCHY_AMBIENT_VIDEO_BIN=$scratch/stubs/video-engine
called() { grep -qxF -- "$1" "$calls" 2>/dev/null; }
count() { grep -cxF -- "$1" "$calls" 2>/dev/null || true; }
reset_calls() { : >"$calls"; : >"$shell_calls"; : >"$HOME/systemd-run.calls"; : >"$scratch/owe.log"; }

# ------------------------------------------------------------ no OWE here
owed_systemd none
reset_calls
"$AMBIENT" owe-takeover on
assert "without owed, taking over is a no-op: no marker" test ! -e "$marker"
assert "no drop-in" test ! -e "$dropin"
assert "no path unit" test ! -e "$bg_path" -a ! -e "$bg_service"
assert "and the shell is left alone" test ! -s "$shell_calls"
assert_eq "status says inactive" "$("$AMBIENT" owe-takeover status)" "inactive"
"$AMBIENT" owe-takeover off
assert "handing back what was never taken starts nothing" bash -c "! grep -qE '^--user (start|enable --now) owed' '$calls'"
assert "and never enables owed" bash -c "! test -e '$HOME/.owed/enabled'"

# A systemctl that answers every call with success and no words is not owed.
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; exit 0'
"$AMBIENT" owe-takeover on
assert "a stub systemctl that exits 0 is no false positive" test ! -e "$marker"

# ------------------------------------------------------------ owed enabled and running
owed_systemd both
reset_calls
"$AMBIENT" owe-takeover on
assert_eq "the marker records that owed was enabled" "$(cat "$marker" 2>/dev/null)" "enabled"
assert "the drop-in is written" test -f "$dropin"
assert "its ExecCondition checks the marker" grep -qF 'ExecCondition=/bin/sh -c '"'"'! [ -f "%h/.local/state/omarchy/ambient-replaced-owe" ]' "$dropin"
assert "and that omarchy-ambient is still there" grep -qF "command -v omarchy-ambient >/dev/null 2>&1 || [ -x \"$AMBIENT\" ]" "$dropin"
assert "the path unit watches the current state dir" grep -qxF 'PathChanged=%h/.local/state/omarchy/current' "$bg_path"
assert "its service runs _on-bg-change" grep -qxF "ExecStart=$AMBIENT _on-bg-change" "$bg_service"
assert "only while Ambient replaces OWE and is installed" \
  grep -qxF "ExecCondition=/bin/sh -c '[ -f \"%h/.local/state/omarchy/ambient-replaced-owe\" ] && { command -v omarchy-ambient >/dev/null 2>&1 || [ -x \"$AMBIENT\" ]; }'" "$bg_service"
assert "the path unit is enabled" test -e "$HOME/.owed/bg-path"
assert "systemd reloads" called "--user daemon-reload"
assert "owed is stopped" called "--user stop owed.service"
assert "and is not running" bash -c "! test -e '$HOME/.owed/active'"
assert_eq "the shell draws the background again" "$(cat "$shell_calls")" "-q background setSuspended false"
assert_eq "status says replaced" "$("$AMBIENT" owe-takeover status)" "replaced (was enabled)"

"$AMBIENT" owe-takeover on
assert_eq "taking over twice keeps the first state" "$(cat "$marker")" "enabled"
assert_eq "one ExecCondition" "$(grep -c '^ExecCondition=' "$dropin")" 1
assert_eq "nothing changed, so systemd reloads once" "$(count "--user daemon-reload")" 1

# An Omarchy update that starts owed again is skipped by the drop-in.
systemctl --user start owed.service
assert "owed does not start while Ambient replaces it" bash -c "! test -e '$HOME/.owed/active'"

"$AMBIENT" owe-takeover off
assert "handing back removes the drop-in" test ! -e "$dropin"
assert "and its directory" test ! -e "${dropin%/*}"
assert "and the marker" test ! -e "$marker"
assert "and the path units" test ! -e "$bg_path" -a ! -e "$bg_service"
assert "which are disabled first" called "--user disable --now omarchy-ambient-bg.path"
assert "and the live background stops before owed starts" called "--user stop omarchy-ambient"
assert "owed runs again" owed_active
assert "and is still enabled" owed_enabled
assert_eq "status says active" "$("$AMBIENT" owe-takeover status)" "active"
reset_calls
"$AMBIENT" owe-takeover off
assert "handing back twice does nothing" bash -c "! grep -qE 'owed' '$calls'"

# ------------------------------------------------------------ no video engine to take over with
owed_systemd both
reset_calls
OMARCHY_AMBIENT_VIDEO_BIN=$scratch/no-engine OMARCHY_AMBIENT_VDIRECT_BIN= \
  "$AMBIENT" owe-takeover on 2>"$scratch/err"
assert_eq "without a video engine it refuses" "$?" "1"
assert "and says why" grep -q "neither omarchy-ambient-vdirect nor omarchy-ambient-video can run here" "$scratch/err"
assert "leaving no marker" test ! -e "$marker" -a ! -e "$dropin"
assert "and owed running" owed_active

# ------------------------------------------------------------ owed running, not enabled
owed_systemd active
reset_calls
"$AMBIENT" owe-takeover on
assert_eq "the marker records that owed was only running" "$(cat "$marker")" "active"
"$AMBIENT" owe-takeover off
assert "owed is started again" called "--user start owed.service"
assert "but not enabled" bash -c "! grep -qF 'enable --now owed.service' '$calls'"
assert "and runs" owed_active

# ------------------------------------------------------------ owed enabled, then disabled meanwhile
owed_systemd both
"$AMBIENT" owe-takeover on
rm -f "$HOME/.owed/enabled"
reset_calls
"$AMBIENT" owe-takeover off
assert "an owed that was enabled is enabled again" called "--user enable --now owed.service"
assert "and runs" owed_active

# ------------------------------------------------------------ self-heal when Ambient is deleted
mkdir -p "$scratch/inst/bin"
cp "$AMBIENT" "$scratch/inst/bin/omarchy-ambient"
owed_systemd both
"$scratch/inst/bin/omarchy-ambient" owe-takeover on
assert "a copy elsewhere names itself in the drop-in" grep -qF "[ -x \"$scratch/inst/bin/omarchy-ambient\" ]" "$dropin"
systemctl --user start owed.service
assert "owed stays down while that copy exists" bash -c "! test -e '$HOME/.owed/active'"
rm -rf "$scratch/inst"
systemctl --user start owed.service
assert "owed starts again once Ambient is deleted without its uninstall" owed_active
"$AMBIENT" owe-takeover off
assert "and a later handback cleans up after it" test ! -e "$dropin" -a ! -e "$marker"

# ------------------------------------------------------------ enable and disable
make_source "$scratch/sources" fake $'name=Fake' 'exec sleep infinity'
mkdir -p "$XDG_CONFIG_HOME/omarchy/ambient"
printf 'source=fake\nchoice=mychoice\n' >"$XDG_CONFIG_HOME/omarchy/ambient/background.conf"
owed_systemd both
reset_calls
"$AMBIENT" enable
assert "enable replaces OWE" test -f "$marker" -a -f "$dropin"
assert "and owed is stopped" bash -c "! test -e '$HOME/.owed/active'"
assert "and brings the saved live background back" grep -q 'supervise fake mychoice' "$HOME/systemd-run.calls"
"$AMBIENT" disable
assert "disable stops the live background" called "--user stop omarchy-ambient"
assert "and forgets it" test ! -e "$XDG_CONFIG_HOME/omarchy/ambient/background.conf"
assert "and hands OWE back" test ! -e "$marker" -a ! -e "$dropin" -a ! -e "$bg_path"
assert "which runs again" owed_active

# ------------------------------------------------------------ _on-bg-change
cat >"$scratch/stubs/mock-video" <<'EOF'
#!/bin/bash
echo "mock-video $*" >>"$HOME/video.calls"
EOF
chmod +x "$scratch/stubs/mock-video"
export OMARCHY_AMBIENT_VIDEO_BIN=$scratch/stubs/mock-video
stub omarchy-theme-bg-set 'echo "bg-set $*" >>"$HOME/bg-set.calls"; ln -sfn "$1" "$HOME/.local/state/omarchy/current/background"'
theme=$scratch/theme
mkdir -p "$theme/loops"
printf 'png' >"$theme/plain.png"
printf 'mp4' >"$theme/clip.mp4"
printf 'gif' >"$theme/anim.gif"
printf 'jpg' >"$theme/ocean.jpg"
printf 'mp4' >"$theme/loops/ocean.mp4"
link=$HOME/.local/state/omarchy/current/background
bg_calls() { cat "$HOME/systemd-run.calls" "$HOME/bg-set.calls" 2>/dev/null; }
reset_bg() { : >"$HOME/systemd-run.calls"; : >"$HOME/bg-set.calls"; }

owed_systemd both
"$AMBIENT" owe-takeover on
reset_bg
ln -sfn "$theme/plain.png" "$link"
"$AMBIENT" _on-bg-change
assert "a plain still is left to the shell" test -z "$(bg_calls)"

ln -sfn "$theme/clip.mp4" "$link"
"$AMBIENT" _on-bg-change
assert "a video picked through Omarchy's menu plays in Ambient" grep -q "supervise video $theme/clip.mp4" "$HOME/systemd-run.calls"
assert_eq "and is saved for the next login" "$(cat "$XDG_CONFIG_HOME/omarchy/ambient/background.conf")" $'source=video\nchoice='"$theme/clip.mp4"

reset_bg
ln -sfn "$theme/anim.gif" "$link"
"$AMBIENT" _on-bg-change
assert "so does a GIF" grep -q "supervise video $theme/anim.gif" "$HOME/systemd-run.calls"

reset_bg
ln -sfn "$theme/ocean.jpg" "$link"
"$AMBIENT" _on-bg-change
assert "a still with a theme loop plays its loop" grep -q "supervise video $theme/loops/ocean.mp4" "$HOME/systemd-run.calls"
assert "under the still the shell keeps" grep -q "bg-set $theme/ocean.jpg" "$HOME/bg-set.calls"
reset_bg
"$AMBIENT" _on-bg-change
assert "the link set-background rewrites itself starts nothing again" test -z "$(bg_calls)"

reset_bg
ln -sfn "$theme/plain.png" "$link"
"$AMBIENT" _on-bg-change
ln -sfn "$theme/ocean.jpg" "$link"
"$AMBIENT" _on-bg-change
assert "the same theme picked again later does play" grep -q "supervise video $theme/loops/ocean.mp4" "$HOME/systemd-run.calls"

# Ambient's own write is expected once, never remembered for good: the same
# theme picked again after `omarchy-ambient stop` plays its loop again.
"$AMBIENT" _on-bg-change  # the write set-background made under the loop
assert "Ambient's own link write is expected once" test ! -e "$XDG_RUNTIME_DIR/omarchy-ambient/bg-expect"
"$AMBIENT" stop
reset_bg
"$AMBIENT" _on-bg-change
assert "the same theme loop picked again after a stop plays again" grep -q "supervise video $theme/loops/ocean.mp4" "$HOME/systemd-run.calls"
"$AMBIENT" _on-bg-change  # its own write again
reset_bg

# A video already playing is not started over by a second trigger.
printf 'video %s\n' "$theme/clip.mp4" >"$HOME/.local/state/omarchy/ambient"
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; [[ $* == *"is-active omarchy-ambient"* ]] && exit 0; exit 1'
ln -sfn "$theme/clip.mp4" "$link"
"$AMBIENT" _on-bg-change
assert "a video that already plays is left playing" test -z "$(bg_calls)"
rm -f "$HOME/.local/state/omarchy/ambient"
owed_systemd both

# A link changed again while _on-bg-change ran (systemd merges that trigger
# into the running one) is looked at before it ends.
stub systemd-run 'printf "%s\n" "$*" >>"$HOME/systemd-run.calls"
if [[ -f $HOME/switch-to ]]; then ln -sfn "$(cat "$HOME/switch-to")" "$HOME/.local/state/omarchy/current/background"; rm -f "$HOME/switch-to"; fi
exit 0'
reset_bg
echo "$theme/anim.gif" >"$HOME/switch-to"
ln -sfn "$theme/clip.mp4" "$link"
"$AMBIENT" _on-bg-change
assert "the link it was started for plays" grep -q "supervise video $theme/clip.mp4" "$HOME/systemd-run.calls"
assert "and so does the one picked while it ran" grep -q "supervise video $theme/anim.gif" "$HOME/systemd-run.calls"
stub systemd-run 'printf "%s\n" "$*" >>"$HOME/systemd-run.calls"; exit 0'

"$AMBIENT" owe-takeover off
reset_bg
ln -sfn "$theme/clip.mp4" "$link"
"$AMBIENT" _on-bg-change
assert "without the takeover it does nothing" test -z "$(bg_calls)"
assert "and handing back forgets what it expected" test ! -e "$XDG_RUNTIME_DIR/omarchy-ambient/bg-expect"
ln -sfn "$theme/plain.png" "$link"
rm -f "$XDG_CONFIG_HOME/omarchy/ambient/background.conf"
export OMARCHY_AMBIENT_VIDEO_BIN=$scratch/stubs/video-engine

# ------------------------------------------------------------ a supervisor's own session
events=$scratch/events
mkfifo "$events"
stub socat "exec cat '$events'"
stub inotifywait 'exec sleep infinity'
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
workspaces '[{"id":1,"hasfullscreen":false}]'
logged() { grep -qx "$1" "$scratch/log"; }
handoff=$XDG_RUNTIME_DIR/omarchy-ambient/owe-handoff
replacing=$XDG_RUNTIME_DIR/omarchy-ambient/owe-replacing
run_supervisor() {
  : >"$scratch/log"
  exec 9<>"$events"
  "$AMBIENT" run fake mychoice >"$scratch/log" 2>&1 &
  supervisor=$!
  eventually logged "started fake mychoice on eDP-1"
}
end_supervisor() {
  echo "background>>background" >&9
  eventually bash -c "! kill -0 $supervisor 2>/dev/null" && return 0
  # Never outlive the test (a later test scans /proc for its programs): one
  # that missed its event ends as a stop would end it.
  kill "$supervisor" 2>/dev/null
  eventually bash -c "! kill -0 $supervisor 2>/dev/null"
}

owed_systemd both
reset_calls
run_supervisor
assert "a live background stops a running owed for its session" called "--user stop owed.service"
assert "which then does not run" bash -c "! test -e '$HOME/.owed/active'"
assert "the shell is not left suspended" grep -qxF -- "-q background setSuspended false" "$shell_calls"
assert "owe is not paused as well" bash -c "! grep -qx pause '$scratch/owe.log'"
end_supervisor
assert "the supervisor ends" logged "stopped"
assert "owed is started again without waiting on it" called "--user --no-block start owed.service"
assert "and runs" owed_active
assert "owe was never resumed by hand" bash -c "! grep -qx resume '$scratch/owe.log'"

# Another live background taking its place inherits the stopped owed.
reset_calls
run_supervisor
mkdir -p "${replacing%/*}"
: >"$replacing"
end_supervisor
rm -f "$replacing"
assert "a supervisor being replaced leaves owed stopped" bash -c "! test -e '$HOME/.owed/active'"
assert "and hands it over" test -f "$handoff"
reset_calls
run_supervisor
assert "the next supervisor takes it" test ! -e "$handoff"
assert "and has nothing to stop" bash -c "! grep -qxF -- '--user stop owed.service' '$calls'"
end_supervisor
assert "it starts owed when it ends" owed_active

# The unit's ExecStopPost hands owed back when the supervisor could not
# (SIGKILL, the OOM killer): a flag says it holds owed stopped.
stopped_flag=$XDG_RUNTIME_DIR/omarchy-ambient/owe-stopped
owed_systemd both
make_source "$scratch/sources" fake $'name=Fake' 'exec sleep infinity'
"$AMBIENT" start fake mychoice >/dev/null 2>&1
assert "the live background's unit runs _owe-handback after it stops" \
  grep -qF -- "-p ExecStopPost=$AMBIENT _owe-handback" "$HOME/systemd-run.calls"
reset_calls
run_supervisor
assert "a supervisor holding owed stopped says so" test -f "$stopped_flag"
end_supervisor
assert "and clears it when it starts owed itself" test ! -e "$stopped_flag"
reset_calls
"$AMBIENT" _owe-handback
assert "after a clean end the ExecStopPost does nothing" bash -c "! grep -qF 'start owed.service' '$calls'"
# A supervisor killed with SIGKILL leaves the flag and a stopped owed.
systemctl --user stop owed.service
mkdir -p "${stopped_flag%/*}" && : >"$stopped_flag"
reset_calls
"$AMBIENT" _owe-handback
assert "after a SIGKILL the ExecStopPost starts owed" owed_active
assert "and clears the flag" test ! -e "$stopped_flag"
reset_calls
"$AMBIENT" _owe-handback
assert "once" bash -c "! grep -qF 'start owed.service' '$calls'"
# Handed to the supervisor that takes over, it stays stopped.
systemctl --user stop owed.service
: >"$stopped_flag"
: >"$handoff"
"$AMBIENT" _owe-handback
assert "an owed handed to the next supervisor stays stopped" bash -c "! test -e '$HOME/.owed/active'"
rm -f "$handoff" "$stopped_flag"
systemctl --user start owed.service

# owe-replacing left behind by a start that never finished is no hand-over.
reset_calls
run_supervisor
: >"$replacing"
touch -d '1 minute ago' "$replacing"
end_supervisor
assert "a stale owe-replacing is ignored: owed starts" owed_active
assert "no hand-over is left" test ! -e "$handoff"
assert "and the stale file is gone" test ! -e "$replacing"
: >"$replacing"
"$AMBIENT" stop
assert "stop forgets owe-replacing" test ! -e "$replacing"
: >"$replacing"
"$AMBIENT" disable >/dev/null 2>&1
assert "so does disable" test ! -e "$replacing"
: >"$replacing"
"$AMBIENT" owe-takeover off
assert "and owe-takeover off" test ! -e "$replacing"
owed_systemd both

# A hand-over is taken before anything can end the supervisor early: one
# whose scene is gone starts owed instead of stranding it.
systemctl --user stop owed.service
: >"$handoff"
reset_calls
"$AMBIENT" supervise no-such-scene x >/dev/null 2>&1
assert "a supervisor ending early consumes the hand-over" test ! -e "$handoff"
assert "and starts owed" owed_active
owed_systemd both

# Hyprland ending takes the session with it: owed is not started into it.
reset_calls
run_supervisor
echo "hyprland>>ended" >&9
eventually bash -c "! kill -0 $supervisor 2>/dev/null"
assert "the supervisor ends with Hyprland" logged "Hyprland ended"
assert "without starting owed" bash -c "! grep -qF 'start owed.service' '$calls'"
assert "nor leaving the flag for ExecStopPost" test ! -e "$stopped_flag"
owed_systemd both

# A user who paused OWE keeps it as it is.
stub owe "
case \$1 in
  status) echo '{\"manual_pause\":true}' ;;
  *) echo \"\$1\" >>'$scratch/owe.log' ;;
esac"
reset_calls
run_supervisor
assert "an owed paused by the user is not stopped" bash -c "! grep -qxF -- '--user stop owed.service' '$calls'"
end_supervisor
assert "nor started" bash -c "! grep -qF 'start owed.service' '$calls'"
stub owe "
case \$1 in
  status) echo '{\"manual_pause\":false}' ;;
  *) echo \"\$1\" >>'$scratch/owe.log' ;;
esac"

# With OWE replaced for good, a supervisor has nothing to stop or start.
"$AMBIENT" owe-takeover on
reset_calls
run_supervisor
assert "under the takeover a supervisor leaves owed alone" bash -c "! grep -qE '^--user (--no-block )?(stop|start) owed' '$calls'"
assert "and does not pause owe" bash -c "! grep -qx pause '$scratch/owe.log'"
end_supervisor
assert "nor starts owed when it ends" bash -c "! test -e '$HOME/.owed/active'"
"$AMBIENT" owe-takeover off
assert "until Ambient hands it back" owed_active

# ------------------------------------------------------------ a clip loaded in place
# A video supervisor stays for the background link a load in place set
# (hotswap-expect), and for a video or theme loop that _on-bg-change hands
# back to Ambient under the takeover; it takes the loaded clip as its choice
# (video-choice). Any other link still ends it.
rundir=$XDG_RUNTIME_DIR/omarchy-ambient
mkdir -p "$rundir"
make_source "$scratch/sources" video $'name=Video\noutputs=all' 'exec sleep infinity'
run_video_supervisor() {
  : >"$scratch/log"
  exec 9<>"$events"
  "$AMBIENT" run video "$theme/clip.mp4" >"$scratch/log" 2>&1 &
  supervisor=$!
  eventually logged "started video $theme/clip.mp4 on *"
}
link_event() { echo "fs>>$HOME/.local/state/omarchy/current/|CREATE|background" >&9; }
owed_systemd none
run_video_supervisor
ln -sfn "$theme/ocean.jpg" "$link"
printf '%s\n' "$theme/ocean.jpg" >"$rundir/hotswap-expect"
link_event
printf '%s\n' "$theme/loops/ocean.mp4" >"$rundir/video-choice"
echo "fs>>$rundir/|CLOSE_WRITE|video-choice" >&9
assert "a video supervisor takes the clip a load put in its engine" eventually logged "loaded $theme/loops/ocean.mp4"
assert "after staying for the link the load set (hotswap-expect)" kill -0 "$supervisor"
assert_eq "the status names the loaded clip" "$(cat "$HOME/.local/state/omarchy/ambient" 2>/dev/null)" "video $theme/loops/ocean.mp4"
ln -sfn "$theme/plain.png" "$link"
link_event
assert "any other link still ends it" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
assert "as an ordinary background" logged "stopped"

run_video_supervisor
printf '%s\n' "$theme/ocean.jpg" >"$rundir/hotswap-expect"
touch -d '1 minute ago' "$rundir/hotswap-expect"
ln -sfn "$theme/ocean.jpg" "$link"
link_event
assert "a stale hotswap-expect is no reason to stay" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
rm -f "$rundir/hotswap-expect"

owed_systemd both
"$AMBIENT" owe-takeover on
run_video_supervisor
ln -sfn "$theme/anim.gif" "$link"
link_event
echo "tick" >&9
sleep 0.3
assert "under the takeover a video picked through Omarchy's menu keeps the supervisor for _on-bg-change" kill -0 "$supervisor"
ln -sfn "$theme/plain.png" "$link"
link_event
assert "while a plain still ends it" eventually bash -c "! kill -0 $supervisor 2>/dev/null"
"$AMBIENT" owe-takeover off
rm -rf "$scratch/sources/video"

# Handing OWE back (owe-takeover off, disable, uninstall) stops an intro
# still playing first: it would draw over owed.
owed_systemd both
"$AMBIENT" owe-takeover on
echo unit >"$rundir/intro.pid"
reset_calls
"$AMBIENT" owe-takeover off
assert "handing OWE back stops an intro playing in its own unit" called "--user stop omarchy-ambient-intro.service"
assert "and forgets it" test ! -e "$rundir/intro.pid"
assert "before owed starts again" bash -c "[ \$(grep -nxF -- '--user stop omarchy-ambient-intro.service' '$calls' | cut -d: -f1) -lt \$(grep -nE -- '--user (enable --now|start) owed.service' '$calls' | head -1 | cut -d: -f1) ]"
"$AMBIENT" owe-takeover on
sleep 30 &
intro_child=$!
echo "$intro_child" >"$rundir/intro.pid"
"$AMBIENT" owe-takeover off
assert "and an intro child of set-background" eventually bash -c "! ps -o stat= -p $intro_child | grep -q '^[^Z]'"
wait "$intro_child" 2>/dev/null
owed_systemd both

# ------------------------------------------------------------ install and remove
stub omarchy 'exit 1'
export OMARCHY_PATH=$scratch/no-omarchy
owed_systemd both
restore_svc=$XDG_CONFIG_HOME/systemd/user/omarchy-ambient-restore.service
"$AMBIENT" install >"$scratch/out" 2>&1
assert "install replaces OWE" test -f "$marker" -a -f "$dropin" -a -f "$bg_path" -a -f "$restore_svc"
assert "restore service restores saved background on graphical-session" grep -q "ExecStart=.* restore" "$restore_svc"
assert "and says so" grep -q '^owe: replaced by omarchy-ambient' "$scratch/out"
assert_eq "installed still prints only the menu and idle state" "$("$AMBIENT" installed)" "menu=yes idle=no"
"$AMBIENT" remove >/dev/null 2>&1
assert "remove hands OWE back" test ! -e "$marker" -a ! -e "$dropin" -a ! -e "$bg_path" -a ! -e "$restore_svc"
assert "which runs again" owed_active
assert "and is enabled" owed_enabled

finish_tests
