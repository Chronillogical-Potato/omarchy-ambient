# Shared by the tests: a scratch home, stub commands, and assertions.

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
AMBIENT=$ROOT/bin/omarchy-ambient
failures=0

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT

# Commands the user installed in the real home must not stand in for the
# ones under test.
PATH=$(tr ':' '\n' <<<"$PATH" | grep -vxF "$HOME/.local/bin" | paste -sd:)
export HOME=$scratch/home XDG_CONFIG_HOME=$scratch/home/.config XDG_DATA_HOME=$scratch/home/.local/share
export XDG_CACHE_HOME=$scratch/home/.cache XDG_STATE_HOME=$scratch/home/.local/state
export OMARCHY_AMBIENT_POWER_SUPPLIES=$scratch/power XDG_RUNTIME_DIR=$scratch/run
# Nor does the omarchy-ambient package, when this machine has it.
export OMARCHY_AMBIENT_PACKAGE=
# No test depends on how much memory this machine has free: the live preview
# of an HTML scene is refused when little is. Tests of that name their own.
export OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB=4194304
# A scratch HOME does not isolate systemctl when the real session bus is inherited.
export DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
# Keep host tests deterministic even when build/omarchy-ambient-wpe or -jsgl are built.
export OMARCHY_AMBIENT_WPE_BIN= OMARCHY_AMBIENT_JSGL_BIN=
mkdir -p "$HOME/.local/state/omarchy/current" "$scratch/stubs" "$scratch/power/AC" "$XDG_RUNTIME_DIR"
echo Mains >"$scratch/power/AC/type"
echo 1 >"$scratch/power/AC/online"
export PATH="$scratch/stubs:$PATH"

stub() {
  printf '#!/bin/bash\n%s\n' "$2" >"$scratch/stubs/$1"
  chmod +x "$scratch/stubs/$1"
}

# No fixture may stop or start the real user service. Tests that need an active
# unit provide their own response; even an absolute systemctl cannot reach it.
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; exit 1'
stub systemd-run 'printf "%s\n" "$*" >>"$HOME/systemd-run.calls"; exit 1'
# Nor the real omarchy CLI: it would reach the live shell. Tests that need it stub it.
stub omarchy 'exit 1'

# hyprctl answers from monitors.json and workspaces.json in the scratch dir,
# and logs anything else it is asked to hyprctl.log. "ambient" is the
# omarchy-hyprland-ambient plugin: it answers from ambient.txt when a test
# loaded it, and like Hyprland without the plugin otherwise.
stub hyprctl '
case "$*" in
  *--batch*)
    cat "'"$scratch"'/monitors.json" "'"$scratch"'/workspaces.json"
    if [ -f "'"$scratch"'/clients.json" ]; then cat "'"$scratch"'/clients.json"; fi
    ;;
  *monitors*) cat "'"$scratch"'/monitors.json" ;;
  ambient) if [ -f "'"$scratch"'/ambient.txt" ]; then cat "'"$scratch"'/ambient.txt"; else echo "unknown request"; fi ;;
  "version -j") cat "'"$scratch"'/version.json" 2>/dev/null ;;
  "plugin load "*) echo "$*" >>"'"$scratch"'/hyprctl.log"; echo "eDP-1 visible 100.00" >"'"$scratch"'/ambient.txt"; echo ok ;;
  *) echo "$*" >>"'"$scratch"'/hyprctl.log" ;;
esac'

# An Omarchy of the tests' own, whether this machine has one or not (a
# package's clean build has none).
fake_omarchy() { # fake_omarchy <style|appearance>
  export OMARCHY_PATH=$scratch/omarchy
  rm -rf "$OMARCHY_PATH"
  mkdir -p "$OMARCHY_PATH/default/omarchy" "$OMARCHY_PATH/bin" "$OMARCHY_PATH/shell/plugins/services/idle"
  if [[ $1 == style ]]; then
    printf '{\n  "style.background": {"label":"Background"},\n  "style.screensaver": {"label":"Screensaver"}\n}\n'
  else
    printf '{\n  "appearance.background": {"label":"Background"},\n  "appearance.branding.screensaver": {"label":"Screensaver"}\n}\n'
  fi >"$OMARCHY_PATH/default/omarchy/omarchy-menu.jsonc"
  printf '#!/bin/bash\necho stock "$@"\n' >"$OMARCHY_PATH/bin/omarchy-launch-screensaver"
  chmod +x "$OMARCHY_PATH/bin/omarchy-launch-screensaver"
  printf 'runProcess(screensaverProcess, "screensaver", "[[ locked ]] || omarchy-launch-screensaver")\n' \
    >"$OMARCHY_PATH/shell/plugins/services/idle/Service.qml"
  printf '{"id":"omarchy.idle","name":"Idle","entryPoints":{"service":"Service.qml"}}\n' \
    >"$OMARCHY_PATH/shell/plugins/services/idle/manifest.json"
}

# Waits for a log to say something, however slow the machine: at most 20 s.
wait_for() { # wait_for <text> <file> [times]
  local _
  for _ in {1..200}; do
    (($(grep -cF -- "$1" "$2" 2>/dev/null) >= ${3:-1})) && return 0
    sleep 0.1
  done
  return 1
}

monitors() { echo "$1" >"$scratch/monitors.json"; }
workspaces() { echo "$1" >"$scratch/workspaces.json"; }
clients() { echo "$1" >"$scratch/clients.json"; }

# A source in its own directory: source <dir> <id> <source.conf> <run>
make_source() {
  mkdir -p "$1/$2"
  echo "$3" >"$1/$2/source.conf"
  printf '#!/bin/bash\n%s\n' "$4" >"$1/$2/run"
  chmod +x "$1/$2/run"
}

assert() {
  local name=$1
  shift
  if "$@"; then
    echo "ok   $name"
  else
    echo "FAIL $name"
    failures=$((failures + 1))
  fi
}

assert_eq() {
  if [[ $2 == "$3" ]]; then
    echo "ok   $1"
  else
    printf 'FAIL %s\n  expected: %q\n  actual:   %q\n' "$1" "$3" "$2"
    failures=$((failures + 1))
  fi
}

# Waits up to five seconds for a command to succeed.
eventually() {
  local i
  for ((i = 0; i < 50; i++)); do
    "$@" && return 0
    sleep 0.1
  done
  return 1
}

# A user systemd that runs owed.service (OWE's daemon), kept in $HOME/.owed:
# owed_systemd both|enabled|active|none. Starting owed honours the
# ExecCondition= of its drop-ins, run as systemd would run it.
owed_systemd() {
  rm -rf "$HOME/.owed"
  mkdir -p "$HOME/.owed"
  case $1 in
    both) echo enabled >"$HOME/.owed/enabled"; : >"$HOME/.owed/active" ;;
    enabled) echo enabled >"$HOME/.owed/enabled" ;;
    active) : >"$HOME/.owed/active" ;;
  esac
  stub systemctl '
printf "%s\n" "$*" >>"$HOME/systemctl.calls"
st=$HOME/.owed quiet=false args=()
for a in "$@"; do
  case $a in
    -q | --quiet) quiet=true ;;
    --user | --no-block) ;;
    *) args+=("$a") ;;
  esac
done
owed_start() {
  local conf cond
  for conf in "${XDG_CONFIG_HOME:-$HOME/.config}"/systemd/user/owed.service.d/*.conf; do
    [[ -f $conf ]] || continue
    cond=$(sed -n "s|^ExecCondition=||p" "$conf" | sed "s|%h|$HOME|g")
    [[ -z $cond ]] || eval "$cond" || return 0
  done
  : >"$st/active"
}
case "${args[*]}" in
  "is-enabled owed.service")
    s=$(cat "$st/enabled" 2>/dev/null || echo disabled)
    $quiet || echo "$s"
    [[ $s == enabled ]] ;;
  "is-active owed.service")
    if [[ -f $st/active ]]; then $quiet || echo active; else $quiet || echo inactive; exit 3; fi ;;
  "stop owed.service") rm -f "$st/active" ;;
  "start owed.service") owed_start ;;
  "enable --now owed.service") echo enabled >"$st/enabled"; owed_start ;;
  "enable --now omarchy-ambient-bg.path") : >"$st/bg-path" ;;
  "disable --now omarchy-ambient-bg.path") rm -f "$st/bg-path" ;;
  daemon-reload | "stop omarchy-ambient-bg.service") ;;
  is-active*) $quiet || echo inactive; exit 3 ;;
  *) exit 1 ;;
esac'
}
owed_active() { [[ -f $HOME/.owed/active ]]; }
owed_enabled() { [[ -f $HOME/.owed/enabled ]]; }

finish_tests() {
  ((failures == 0)) || { echo "$failures failed"; exit 1; }
}
