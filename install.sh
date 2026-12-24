#!/bin/bash
# Install omarchy-ambient, its unified background & theme selector, and scenes for the current user. No sudo.
#
#   curl -fsSL https://raw.githubusercontent.com/avillagran/omarchy-ambient/main/install.sh | bash
#   curl -fsSL https://raw.githubusercontent.com/avillagran/omarchy-ambient/main/install.sh | bash -s -- --uninstall

set -euo pipefail

release=${OMARCHY_AMBIENT_RELEASE:-https://github.com/avillagran/omarchy-ambient/releases/latest/download}
config=${XDG_CONFIG_HOME:-$HOME/.config}
data=${XDG_DATA_HOME:-$HOME/.local/share}
cache=$HOME/.cache # Where the selector looks for posters.
bindir=$HOME/.local/bin
plugin_id=avillagran.ambient-selector
selector=$data/omarchy-ambient/selector
manifest=$selector/installed-sources
backups=$data/omarchy-ambient-backup
# What this script cannot prove is unchanged since it wrote it goes here, never away.
saved=$data/omarchy-ambient-saved
# One "id fingerprint" line for every scene it copied, as it copied it.
sums=$selector/source-sums

say() { printf '%s\n' "$*"; }

# Omarchy 4.x ships the omarchy-plugin-* commands and the newer `omarchy
# plugin` CLI side by side; either does, so a release that drops the old names
# still installs. The CLI wants OMARCHY_PATH, which a login session sets.
export OMARCHY_PATH=${OMARCHY_PATH:-/usr/share/omarchy}
plugin_cli() { command -v omarchy >/dev/null && omarchy plugin --help >/dev/null 2>&1; }
plugins() { command -v omarchy-plugin-enable >/dev/null || plugin_cli; }
plugin() {
  local verb=$1
  shift
  if command -v "omarchy-plugin-$verb" >/dev/null; then
    "omarchy-plugin-$verb" "$@"
  elif plugin_cli; then
    omarchy plugin "$verb" "$@"
  else
    return 127
  fi
}
restart_shell() {
  if command -v omarchy-restart-shell >/dev/null; then
    omarchy-restart-shell
  elif command -v omarchy >/dev/null; then
    omarchy restart shell
  else
    return 127
  fi
}
die() { printf 'omarchy-ambient: %s\n' "$*" >&2; exit 1; }

# Move something that is not ours aside, once. Uninstalling puts it back as it was.
keep() {
  local target=$1 slot
  [[ -e $target || -L $target ]] || return 0
  grep -qxF "$target" "$backups/index" 2>/dev/null && return 0
  mkdir -p "$backups"
  slot=$backups/1
  [[ -f $backups/index ]] && slot=$backups/$(($(wc -l <"$backups/index") + 1))
  cp -a "$target" "$slot"
  printf '%s\n' "$target" >>"$backups/index"
}

# Something there now is the user's: it stays, and what it replaced is saved.
restore_kept() {
  local target n=0
  [[ -f $backups/index ]] || return 0
  while IFS= read -r target; do
    n=$((n + 1))
    if [[ -e $target || -L $target ]]; then
      [[ $(fingerprint "$target") == "$(fingerprint "$backups/$n")" ]] || save "$backups/$n" "$(basename "$target")" copy
      continue
    fi
    mkdir -p "$(dirname "$target")"
    cp -a "$backups/$n" "$target"
  done <"$backups/index"
  rm -rf "$backups"
}

# The names, types, modes, link targets and bytes of a file, link or tree.
fingerprint() {
  [[ -e $1 || -L $1 ]] || { echo none; return 0; }
  {
    find "$1" -printf '%y %m %P %l\n' | LC_ALL=C sort
    if [[ -d $1 && ! -L $1 ]]; then
      (cd "$1" && find . -type f -print0 | LC_ALL=C sort -z | xargs -0r sha256sum)
    elif [[ -f $1 && ! -L $1 ]]; then
      sha256sum <"$1"
    fi
  } | sha256sum | cut -d' ' -f1
}

# Move (or copy) something to the saved folder under a name of its own, and say so.
save() {
  local from=$1 name=$2 how=${3:-move} to n=1
  mkdir -p "$saved"
  to=$saved/$name
  while [[ -e $to || -L $to ]]; do n=$((n + 1)); to=$saved/$name.$n; done
  if [[ $how == copy ]]; then cp -a "$from" "$to"; else mv "$from" "$to"; fi
  say "Saved $name in $to"
}

recorded_sum() { [[ -f $sums ]] && awk -v id="$1" '$1 == id { print $2; exit }' "$sums"; }

# A scene this script copied, and nobody has changed since.
untouched() {
  local recorded
  recorded=$(recorded_sum "$1" || true)
  [[ -n $recorded && $recorded == "$(fingerprint "$config/omarchy/ambient/sources/$1")" ]]
}

# The renderer link a scene finds in its data folder, unless that place is the user's.
link_renderer() {
  local dir=$data/omarchy-ambient/$1/bin link
  link=$dir/omarchy-ttfx-layer
  [[ -L $dir ]] && return 0
  if [[ -e $link || -L $link ]] && [[ $(readlink "$link") != "$selector/"* ]]; then return 0; fi
  mkdir -p "$dir"
  ln -sfn "$selector/omarchy-ttfx-layer" "$link"
}

is_ours() { [[ -f $manifest ]] && grep -qxF "$1" "$manifest"; }

forget_source() {
  local id=$1 conf dir link
  dir=$config/omarchy/ambient/sources/$id
  if [[ ! -e $dir && ! -L $dir ]] || untouched "$id"; then
    rm -rf "$dir"
  elif [[ -n $(recorded_sum "$id") ]]; then
    # Edited since: a source of the user's now, as docs/creating-sources.md allows.
    say "Kept your edited scene $dir"
  else
    # Copied by an older install.sh, which kept no fingerprint to compare with.
    save "$dir" "$id"
  fi
  link=$data/omarchy-ambient/$id/bin/omarchy-ttfx-layer
  if [[ ! -L $data/omarchy-ambient/$id/bin && $(readlink "$link" 2>/dev/null) == "$selector/"* ]]; then
    rm -f "$link"
  fi
  rmdir "$data/omarchy-ambient/$id/bin" 2>/dev/null || true
  # Ours, unless the user has since edited it.
  conf=$config/omarchy/ambient/$id.conf
  if [[ ! -L $conf && $(cat "$conf" 2>/dev/null) == on_battery=run ]]; then rm -f "$conf"; fi
  rmdir "$data/omarchy-ambient/$id" 2>/dev/null || true
}

# Super+Ctrl+Space opens this selector instead of Omarchy's own background menu:
# a Lua file beside the user's bindings, and one marked require in hyprland.lua.
hyprland_lua=$config/hypr/hyprland.lua
shortcut=$config/hypr/ambient-background-selector.lua
shortcut_mark="-- Installed by omarchy-ambient's install.sh; its --uninstall removes it."
shortcut_require='require("hypr.ambient-background-selector")'
require_begin="-- >>> omarchy-ambient: Super+Ctrl+Space opens the Ambient selector"
require_end="-- <<< omarchy-ambient"

# Ours: a plain file that starts with the mark. A link is the user's, whatever it points at.
our_shortcut() { [[ -f $shortcut && ! -L $shortcut && $(head -n1 "$shortcut") == "$shortcut_mark" ]]; }

bind_shortcut() {
  local lua=$1 temp
  [[ -f $hyprland_lua ]] || { say "Bind Super+Ctrl+Space by hand to: omarchy-ambient-select current"; return 0; }
  if our_shortcut; then
    # Edited since the last run: saved before it is replaced.
    [[ $(fingerprint "$shortcut") == "$(cat "$selector/shortcut-sum" 2>/dev/null)" ]] ||
      save "$shortcut" "$(basename "$shortcut")" copy
  else
    keep "$shortcut"
  fi
  # The file first: Hyprland reloads as soon as hyprland.lua changes. A new file
  # renamed into place replaces a link instead of writing through it.
  temp=$(mktemp "$shortcut.XXXXXX")
  { printf '%s\n' "$shortcut_mark"; cat "$lua"; } >"$temp"
  chmod 644 "$temp"
  mv -fT "$temp" "$shortcut"
  fingerprint "$shortcut" >"$selector/shortcut-sum"
  grep -qF "$shortcut_require" "$hyprland_lua" || {
    [[ -z $(tail -c1 "$hyprland_lua") ]] || printf '\n' >>"$hyprland_lua"
    printf '%s\n%s\n%s\n' "$require_begin" "$shortcut_require" "$require_end" >>"$hyprland_lua"
  }
  hyprctl reload >/dev/null 2>&1 || true
}

unbind_shortcut() {
  local temp
  if grep -qxF -- "$require_begin" "$hyprland_lua" 2>/dev/null; then
    temp=$(mktemp "$hyprland_lua.XXXXXX")
    BEGIN_MARK=$require_begin END_MARK=$require_end awk '
      $0 == ENVIRON["BEGIN_MARK"] { skip = 1; next }
      skip && $0 == ENVIRON["END_MARK"] { skip = 0; next }
      !skip' "$hyprland_lua" >"$temp"
    cat "$temp" >"$hyprland_lua"
    rm -f "$temp"
  fi
  if our_shortcut; then
    if [[ $(fingerprint "$shortcut") == "$(cat "$selector/shortcut-sum" 2>/dev/null)" ]]; then
      rm -f "$shortcut"
    else
      save "$shortcut" "$(basename "$shortcut")"
    fi
  fi
  hyprctl reload >/dev/null 2>&1 || true
}

# omarchy-ambient replaces OWE while it is installed (owe_takeover). Its own
# remove hands owed back; this is what is left when that could not run, as
# when the command is already gone: the same files, the same systemctl calls.
# As omarchy-ambient's owe_restore does: a marker means owed was replaced,
# and whatever it says (enabled, active, or nothing readable) owed runs
# again; "enabled" enables it as well. No marker: owed is left as it is.
owe_handback() {
  local marker=$HOME/.local/state/omarchy/ambient-replaced-owe units=$config/systemd/user prior= replaced=false
  local login_intro_marker=$HOME/.local/state/omarchy/ambient-login-intro.session-id
  local dropin=$config/systemd/user/owed.service.d/50-omarchy-ambient.conf
  local run=${XDG_RUNTIME_DIR:-/run/user/$UID}/omarchy-ambient
  if [[ -f $run/intro.pid ]]; then
    local intro_pid=
    read -r intro_pid 2>/dev/null <"$run/intro.pid" || true
    rm -f "$run/intro.pid"
    if [[ $intro_pid == unit ]]; then
      systemctl --user stop omarchy-ambient-intro.service >/dev/null 2>&1 || true
    elif [[ $intro_pid =~ ^[0-9]+$ ]]; then
      kill -TERM "$intro_pid" 2>/dev/null || true
    fi
  fi
  rm -f "$run/owe-replacing" "$run/owe-handoff" "$run/owe-stopped" "$run/bg-expect" "$run/hotswap-expect" "$run/bg-link-sig" "$run/intro-hold"
  local owe_shim=${OMARCHY_AMBIENT_OWE_SHIM_PATH:-$HOME/.local/bin/owe}
  if [[ -f $owe_shim ]] && grep -qF "# omarchy-ambient-owe-shim" "$owe_shim" 2>/dev/null; then
    rm -f "$owe_shim"
  fi
  [[ -e $marker || -e $dropin || -e $units/omarchy-ambient-bg.path || -e $units/omarchy-ambient-bg.service || -e $units/omarchy-ambient-restore.service || -e $login_intro_marker ]] || return 0
  systemctl --user disable --now omarchy-ambient-bg.path >/dev/null 2>&1 || true
  systemctl --user stop omarchy-ambient-bg.service omarchy-ambient-intro.service >/dev/null 2>&1 || true
  systemctl --user disable omarchy-ambient-restore.service >/dev/null 2>&1 || true
  rm -f "$dropin" "$units/omarchy-ambient-bg.path" "$units/omarchy-ambient-bg.service" "$units/omarchy-ambient-restore.service" "$login_intro_marker"
  rmdir "${dropin%/*}" 2>/dev/null || true
  if [[ -f $marker ]]; then
    replaced=true
    read -r prior 2>/dev/null <"$marker" || true
    rm -f "$marker"
  fi
  systemctl --user daemon-reload >/dev/null 2>&1 || true
  $replaced || return 0
  # owed and a live background of Ambient's never run side by side.
  systemctl --user stop omarchy-ambient >/dev/null 2>&1 || true
  if [[ $prior == enabled && ! $(systemctl --user is-enabled owed.service 2>/dev/null) =~ ^enabled ]]; then
    systemctl --user enable --now owed.service >/dev/null 2>&1 || true
  else
    systemctl --user start owed.service >/dev/null 2>&1 || true
  fi
}

# An omarchy-ambient that is not in $bindir: the system package's.
packaged_ambient() {
  local dir
  # The tests name theirs: this machine may have the package.
  [[ -z ${OMARCHY_AMBIENT_PACKAGE+x} ]] || { echo "$OMARCHY_AMBIENT_PACKAGE"; return; }
  while read -rd: dir; do
    [[ -n $dir && ! $dir -ef $bindir && -x $dir/omarchy-ambient && -d ${dir%/*}/share/omarchy-ambient/sources ]] || continue
    echo "$dir/omarchy-ambient"
    return
  done <<<"$PATH:"
}

uninstall() {
  local id conf active packaged rebuild_menu=false ambient_stays=false turned_on=false
  packaged=$(packaged_ambient)
  # Only what was on goes on from the package.
  if [[ -e $HOME/.local/state/omarchy/ambient-replaced-owe ]] ||
    grep -q '>>> omarchy-ambient' "$config/omarchy/extensions/omarchy-menu.jsonc" 2>/dev/null; then
    turned_on=true
  fi
  [[ -f $manifest ]] || die "nothing to remove: this installer did not install it here"
  # One rule for OWE: an omarchy-ambient left at $bindir once this is done
  # keeps replacing it (one that was here before this installer, restored
  # below, or a build or package of the user's this installer never
  # replaced); with none left, the live background ends and OWE is handed
  # back, however the menu rows go.
  if grep -qxF "$bindir/omarchy-ambient" "$backups/index" 2>/dev/null; then
    ambient_stays=true
  elif [[ -e $bindir/omarchy-ambient && ! -L $bindir/omarchy-ambient && ! -e $selector/copied-ambient ]]; then
    ambient_stays=true
  elif [[ -n $packaged ]]; then
    ambient_stays=true
  fi
  if [[ -n $packaged ]]; then
    # It goes on from the package, with the same background.
    systemctl --user stop omarchy-ambient >/dev/null 2>&1 || true
  elif ! $ambient_stays; then
    rm -f "${XDG_RUNTIME_DIR:-/run/user/$UID}/omarchy-ambient/owe-replacing"
    systemctl --user stop omarchy-ambient >/dev/null 2>&1 || true
  fi
  if [[ -x $bindir/omarchy-ambient ]]; then
    active=$("$bindir/omarchy-ambient" status 2>/dev/null | awk '{print $1}')
    if [[ -z $packaged && -n $active ]] && is_ours "$active"; then
      "$bindir/omarchy-ambient" stop >/dev/null 2>&1 || true
    fi
    if [[ -e $selector/added-menu ]]; then
      if $ambient_stays; then
        OMARCHY_AMBIENT_KEEP_OWE_TAKEOVER=1 "$bindir/omarchy-ambient" remove >/dev/null 2>&1 || true
      else
        "$bindir/omarchy-ambient" remove >/dev/null 2>&1 || true
      fi
    else
      rebuild_menu=true
      $ambient_stays || "$bindir/omarchy-ambient" owe-takeover off >/dev/null 2>&1 || true
    fi
  fi
  plugin disable "$plugin_id" >/dev/null 2>&1 || true
  # A saved choice of ours would point at a scene that is about to go.
  for conf in screensaver.conf background.conf; do
    id=$(sed -n 's/^[[:space:]]*source[[:space:]]*=[[:space:]]*\([A-Za-z0-9][A-Za-z0-9._-]*\).*$/\1/p' \
      "$config/omarchy/ambient/$conf" 2>/dev/null || true)
    # A link is the user's, wherever it points.
    if [[ -n $id && -n $packaged && -d ${packaged%/bin/*}/share/omarchy-ambient/sources/$id ]]; then
      continue
    fi
    if [[ -n $id && ! -L $config/omarchy/ambient/$conf ]]; then
      if is_ours "$id"; then
        rm -f "$config/omarchy/ambient/$conf"
      elif ! $ambient_stays && [[ -e $selector/copied-ambient && -d $HOME/.local/share/omarchy-ambient/sources/$id ]]; then
        if grep -qxF "$config/omarchy/ambient/$conf" "$backups/index" 2>/dev/null; then
          rm -f "$config/omarchy/ambient/$conf"
        else
          save "$config/omarchy/ambient/$conf" "$conf"
        fi
      fi
    fi
  done
  if [[ -f $manifest ]]; then
    while read -r id; do
      [[ $id =~ ^[a-z0-9-]+$ ]] || continue
      forget_source "$id"
    done <"$manifest"
  fi
  # Only what this installer put there, never a build or package of the user's.
  if [[ $(readlink "$bindir/omarchy-ttfx-layer" 2>/dev/null) == "$selector/"* ]]; then
    rm -f "$bindir/omarchy-ttfx-layer"
  fi
  if [[ -e $selector/copied-ambient ]]; then
    rm -rf "$bindir/omarchy-ambient" "$HOME/.local/lib/omarchy-ambient" \
      "$HOME/.local/share/omarchy-ambient/sources"
  elif [[ -L $bindir/omarchy-ambient ]]; then
    rm -f "$bindir/omarchy-ambient"
  fi
  unbind_shortcut
  rm -rf "${config:?}/omarchy/plugins/$plugin_id" "$selector" "${cache:?}/omarchy/ambient-selector" "${cache:?}/omarchy-ttfx-layer"
  if ! $ambient_stays; then
    # The models may still be in the making, in the background: with its programs gone that
    # ends with the scene at hand. A cache is no reason to stop before giving back what was kept.
    made=${XDG_CACHE_HOME:-$HOME/.cache}/omarchy-ambient-qml
    if [[ -e $made/models.lock ]]; then flock -w 20 "$made/models.lock" true 2>/dev/null || true; fi
    rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/omarchy-ambient" "$made" || true
    rmdir "$data/omarchy-ambient/vibes" "$data/omarchy-ambient/video" "$data/omarchy-ambient/ttfx" "$data/omarchy-ambient/screensaver" "$data/omarchy-ambient" 2>/dev/null || true
  fi
  rm -f "$bindir/omarchy-ambient-select" "$bindir/omarchy-ambient-background-select"
  rmdir "$config/omarchy/ambient/sources" "$config/omarchy/ambient" 2>/dev/null || true
  restore_kept
  # Nothing of omarchy-ambient's is left to keep OWE replaced.
  $ambient_stays || owe_handback
  # The menu was already there: it must only list what is left.
  if [[ -n $packaged ]] && $turned_on; then
    "$packaged" install >/dev/null 2>&1 || true
    "$packaged" selector enable >/dev/null 2>&1 || true
    "$packaged" restore >/dev/null 2>&1 || true
  elif [[ -z $packaged ]] && $rebuild_menu && [[ -x $bindir/omarchy-ambient ]]; then
    "$bindir/omarchy-ambient" install >/dev/null 2>&1 || true
  fi
  if [[ -d $config/omarchy/plugins/$plugin_id ]] && plugins; then
    plugin enable "$plugin_id" >/dev/null 2>&1 || true
  fi
  if [[ -n $packaged ]]; then
    if $turned_on; then
      say "This copy is removed; omarchy-ambient goes on from the package, $packaged."
      say "Load its selector with: omarchy restart shell"
      say "Its shortcuts are one line, after the others, in ~/.config/hypr/hyprland.lua:"
      say "  pcall(dofile, \"${packaged%/bin/*}/share/omarchy-ambient/hypr/ambient-background-selector.lua\")"
    else
      say "This copy is removed. The package is installed but off: omarchy-ambient install turns it on."
    fi
    return
  fi
  say "omarchy-ambient removed. Any config you edited in $config/omarchy/ambient stays."
}

case ${1:-} in
  --uninstall) uninstall; exit 0 ;;
  "") ;;
  *) die "usage: install.sh [--uninstall]" ;;
esac

[[ $EUID -ne 0 ]] || die "run this as your user, not as root"
case $(uname -m) in
  x86_64) arch=x86_64 ;;
  aarch64) arch=aarch64 ;;
  *) die "$(uname -m) is not supported" ;;
esac
command -v hyprctl >/dev/null || die "this needs Omarchy on Hyprland"
# The selector is an Omarchy plugin, and plugins arrived in Omarchy 4.0.
plugins || die "this needs Omarchy 4.0 or newer"

missing=()
for pair in curl:curl jq:jq socat:socat inotifywait:inotify-tools \
  sha256sum:coreutils tar:tar parec:libpulse; do
  command -v "${pair%%:*}" >/dev/null || missing+=("${pair##*:}")
done
((${#missing[@]} == 0)) || die "install these first: sudo pacman -S ${missing[*]}"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
bundle=omarchy-ambient-bundle-$arch.tar.gz

say "Downloading $bundle"
fetch() { curl -fsSL --retry 3 --retry-delay 2 --retry-all-errors "$@"; }
# GitHub's download links can answer 504 for hours while its API serves the
# very same files, so the default release falls back to the API.
api=https://api.github.com/repos/avillagran/omarchy-ambient/releases/latest
get() {
  local name=$1 dest=$2 url
  fetch "$release/$name" -o "$dest" 2>/dev/null && return 0
  [[ -z ${OMARCHY_AMBIENT_RELEASE:-} ]] || return 1
  url=$(fetch "$api" | jq -r --arg name "$name" '.assets[] | select(.name == $name) | .url') || return 1
  [[ $url == https://* ]] && fetch -H "Accept: application/octet-stream" "$url" -o "$dest"
}
get "$bundle" "$work/$bundle" || die "could not download $release/$bundle"
get SHA256SUMS "$work/SHA256SUMS" || die "could not download the checksums"
(cd "$work" && grep -F " $bundle" SHA256SUMS | sha256sum -c --quiet -) >/dev/null 2>&1 ||
  die "$bundle does not match its checksum"
tar -xzf "$work/$bundle" -C "$work"
b=$work/bundle
[[ -f $b/VERSION ]] || die "$bundle is not a bundle"

for req_bin in "$b/selector/omarchy-ttfx-layer" "$b/selector/omarchy-ambient-selector"; do
  [[ -f $req_bin ]] || continue
  absent=$({ ldd "$req_bin" 2>/dev/null || true; } | awk '/not found/ {print $1}' | tr '\n' ' ')
  [[ -z $absent ]] || die "$(basename "$req_bin") needs libraries this system lacks: $absent"
done

# What the first install replaces is kept; later runs replace their own files.
first=true
[[ -f $manifest ]] && first=false
if $first; then
  keep "$bindir/omarchy-ambient"
  keep "$bindir/omarchy-ambient-select"
  keep "$bindir/omarchy-ambient-background-select"
  keep "$HOME/.local/lib/omarchy-ambient"
  keep "$HOME/.local/share/omarchy-ambient/sources"
  keep "$config/omarchy/plugins/$plugin_id"
  keep "$cache/omarchy/ambient-selector"
  keep "$config/omarchy/ambient/screensaver.conf"
  keep "$config/omarchy/ambient/background.conf"
  # Kept above; a link here would have the posters written into its target.
  [[ ! -L $cache/omarchy/ambient-selector ]] || rm -f "$cache/omarchy/ambient-selector"
fi

mkdir -p "$bindir" "$selector" "$config/omarchy/ambient/sources" "$config/omarchy/plugins" \
  "$cache/omarchy/ambient-selector"

# Always install this release's omarchy-ambient under ~/.local so the bundle's
# engines (vdirect, gl, svg, 1:1 owe CLI) work even over an older /usr package;
# --uninstall removes ~/.local and restores whatever was here before.
rm -f "$bindir/omarchy-ambient"
install -Dm755 "$b/ambient/bin/omarchy-ambient" "$bindir/omarchy-ambient"
mkdir -p "$HOME/.local/lib" "$HOME/.local/share/omarchy-ambient"
rm -rf "$HOME/.local/lib/omarchy-ambient" "$HOME/.local/share/omarchy-ambient/sources"
cp -r "$b/ambient/lib/omarchy-ambient" "$HOME/.local/lib/"
cp -r "$b/ambient/share/omarchy-ambient/sources" "$HOME/.local/share/omarchy-ambient/"
: >"$selector/copied-ambient"

# The native SVG renderer is optional: where its libraries are missing, SVG
# scenes are drawn by WebKitGTK instead, so that earns a line and no more.
svg_renderer=$HOME/.local/lib/omarchy-ambient/svg/omarchy-ambient-svg
if [[ -f $svg_renderer ]]; then
  absent=$({ ldd "$svg_renderer" 2>/dev/null || true; } | awk '/not found/ {print $1}' | tr '\n' ' ')
  [[ -z $absent ]] ||
    say "The native SVG renderer lacks libraries here (${absent% }): SVG scenes are drawn by WebKitGTK until they are installed."
fi
video_renderer=$HOME/.local/lib/omarchy-ambient/video/omarchy-ambient-video
if [[ -f $video_renderer ]]; then
  absent=$({ ldd "$video_renderer" 2>/dev/null || true; } | awk '/not found/ {print $1}' | tr '\n' ' ')
  [[ -z $absent ]] ||
    say "The native video renderer lacks libraries here (${absent% }): video wallpapers need mpv, ffmpeg and libepoxy."
fi
vdirect_renderer=${video_renderer%/*}/omarchy-ambient-vdirect
if [[ -f $vdirect_renderer ]]; then
  absent=$({ ldd "$vdirect_renderer" 2>/dev/null || true; } | awk '/not found/ {print $1}' | tr '\n' ' ')
  [[ -z $absent ]] ||
    say "The zero-GL video engine lacks libraries here (${absent% }): videos play in omarchy-ambient-video until libva and ffmpeg are installed."
fi
gl_renderer=$HOME/.local/lib/omarchy-ambient/gl/omarchy-ambient-gl
if [[ -f $gl_renderer ]]; then
  absent=$({ ldd "$gl_renderer" 2>/dev/null || true; } | awk '/not found/ {print $1}' | tr '\n' ' ')
  [[ -z $absent ]] ||
    say "The native GLES 3.0 renderer lacks libraries here (${absent% }): 3D scenes fall back to WebKitGTK until EGL/GLESv2 are installed."
fi
web_renderer=$HOME/.local/lib/omarchy-ambient/web/omarchy-ambient-web
if [[ -f $web_renderer ]]; then
  absent=$({ ldd "$web_renderer" 2>/dev/null || true; } | awk '/not found/ {print $1}' | tr '\n' ' ')
  [[ -z $absent ]] ||
    say "The native HTML host lacks libraries here (${absent% }): HTML scenes need webkit2gtk-4.1."
fi
jsgl_renderer=$HOME/.local/lib/omarchy-ambient/web/omarchy-ambient-jsgl
if [[ -f $jsgl_renderer ]]; then
  absent=$({ ldd "$jsgl_renderer" 2>/dev/null || true; } | awk '/not found/ {print $1}' | tr '\n' ' ')
  [[ -z $absent ]] ||
    say "The browserless JS/WebGL2 host lacks libraries here (${absent% }): Game Vibes and HTML scenes fall back to WebKitGTK until they are installed."
fi

# Unlink first: a running scene keeps its old copy, and Linux refuses to overwrite it.
rm -rf "$selector/background_selector.py" "$selector/run-preview.py" "$selector/__pycache__"
for file in "$b"/selector/*; do
  rm -f "$selector/$(basename "$file")"
  cp "$file" "$selector/"
done
ln -sfn "$selector/omarchy-ttfx-layer" "$selector/ttfx-ambient-preview"
command -v omarchy-ttfx-layer >/dev/null || ln -sfn "$selector/omarchy-ttfx-layer" "$bindir/omarchy-ttfx-layer"
cp --remove-destination "$b"/posters/* "$cache/omarchy/ambient-selector/"

known=$(cat "$manifest" 2>/dev/null || true)
old_sums=$(cat "$sums" 2>/dev/null || true)
new_sums=$(mktemp "$selector/source-sums.XXXXXX")
: >"$manifest"
for dir in "$b"/sources/*/; do
  id=$(basename "$dir")
  target=$config/omarchy/ambient/sources/$id
  if ! grep -qxF "$id" <<<"$known"; then
    keep "$target"
    keep "$data/omarchy-ambient/$id/bin"
    rm -rf "$target" "$data/omarchy-ambient/$id/bin"
  elif [[ -e $target || -L $target ]] && ! untouched "$id"; then
    if [[ -n $(recorded_sum "$id") ]]; then
      # The user's edit replaces the release copy, as any source of theirs would.
      say "Kept your edited scene $target; delete it to get this release's"
      awk -v id="$id" '$1 == id' <<<"$old_sums" >>"$new_sums"
      link_renderer "$id"
      printf '%s\n' "$id" >>"$manifest"
      continue
    fi
    # From an older install.sh, which kept no fingerprint: saved unless it is this very copy.
    [[ $(fingerprint "$target") == "$(fingerprint "${dir%/}")" ]] || save "$target" "$id" copy
  fi
  rm -rf "$target"
  cp -r "$dir" "$target"
  printf '%s %s\n' "$id" "$(fingerprint "$target")" >>"$new_sums"
  link_renderer "$id"
  # Earlier installs wrote on_battery=run for every scene, when battery
  # paused them by default; Background > On Battery decides for all of them now.
  conf=$config/omarchy/ambient/$id.conf
  if [[ ! -L $conf && $(cat "$conf" 2>/dev/null) == on_battery=run ]]; then rm -f "$conf"; fi
  printf '%s\n' "$id" >>"$manifest"
done

# A source this release no longer ships must not stay behind in the lists.
while read -r id; do
  [[ $id =~ ^[a-z0-9-]+$ && ! -d $b/sources/$id ]] || continue
  [[ $("$bindir/omarchy-ambient" status 2>/dev/null | awk '{print $1}') != "$id" ]] ||
    "$bindir/omarchy-ambient" stop >/dev/null 2>&1 || true
  forget_source "$id"
done <<<"$known"
mv -f "$new_sums" "$sums"

rm -rf "${config:?}/omarchy/plugins/$plugin_id"
cp -r "$b/plugin" "$config/omarchy/plugins/$plugin_id"
find "$config/omarchy/plugins/$plugin_id" -name list.sh -exec chmod +x {} +
# A link here must be replaced, not written through to whatever it points at.
rm -f "$bindir/omarchy-ambient-select" "$bindir/omarchy-ambient-background-select"
cat >"$bindir/omarchy-ambient-select" <<SCRIPT
#!/bin/bash
export OMARCHY_AMBIENT_BIN="$bindir/omarchy-ambient"
if [[ -x \$OMARCHY_AMBIENT_BIN ]]; then
  case \${1:-} in
    --preview-web)   (( \$# == 4 || \$# == 5 )) && { shift; exec "\$OMARCHY_AMBIENT_BIN" preview "\$@"; } ;;
    --preview-video) (( \$# == 4 || \$# == 5 )) && exec "\$OMARCHY_AMBIENT_BIN" preview video "\$3" "\$4" "\${5:-0}" "\$2" ;;
    --restore)       (( \$# == 1 )) && exec "\$OMARCHY_AMBIENT_BIN" restore ;;
  esac
fi
exec "$selector/omarchy-ambient-selector" "\$@"
SCRIPT
chmod +x "$bindir/omarchy-ambient-select"
# The first name of this command, and the one the plugin calls.
ln -s omarchy-ambient-select "$bindir/omarchy-ambient-background-select"

# A bundle before 0.4.1 has no shortcut to install.
[[ -f $b/hypr/ambient-background-selector.lua ]] && bind_shortcut "$b/hypr/ambient-background-selector.lua"

# The shell only knows the plugin after a rescan, which takes a moment.
enabled=false
if plugins; then
  omarchy-shell -q shell rescanPlugins
  # Longer when the shell was already scanning: this one waits its turn.
  for _ in {1..60}; do
    plugin enable "$plugin_id" >/dev/null 2>&1 && { enabled=true; break; }
    sleep 0.25
  done
fi
$enabled || say "Enable the plugin by hand: omarchy plugin enable $plugin_id"
# A shell that already ran the selector keeps the old one until it reloads it.
if $enabled; then
  for _ in {1..10}; do
    [[ $(omarchy-shell "$plugin_id" version 2>/dev/null) == "$(<"$b/VERSION")" ]] && break
    sleep 0.5
  done
  if [[ $(omarchy-shell "$plugin_id" version 2>/dev/null) != "$(<"$b/VERSION")" ]] &&
    { command -v omarchy-restart-shell || command -v omarchy; } >/dev/null; then
    say "Restarting the Omarchy shell so it loads the new selector."
    restart_shell >/dev/null 2>&1 || say "Restart the shell by hand: omarchy restart shell"
  fi
fi
if $first && [[ $("$bindir/omarchy-ambient" installed 2>/dev/null) != "menu=yes idle=yes" ]]; then
  : >"$selector/added-menu"
fi
# A later run only refreshes rows that are there: someone may have removed them.
if $first || [[ $("$bindir/omarchy-ambient" installed 2>/dev/null) == menu=yes* ]]; then
  "$bindir/omarchy-ambient" install >/dev/null 2>&1 || say "Could not add the menu rows: run omarchy-ambient install."
fi
"$bindir/omarchy-ambient-select" --warm-cache >/dev/null 2>&1 || true
# In the background: a scene picked before its models are made makes them itself.
setsid "$bindir/omarchy-ambient" models </dev/null >/dev/null 2>&1 &

say ""
say "Installed $(<"$b/VERSION")."
say ""
say "Backgrounds: Super+Ctrl+Space / Super+Ctrl+W  (omarchy-ambient-select backgrounds)"
say "Themes:      Super+Shift+Ctrl+Space / Super+Ctrl+T  (omarchy-ambient-select themes)"
say "View mode:   Tab or G inside the selector to morph Carousel <-> Tiles"
say "Screensaver: omarchy-ambient-select screensaver"
say "Try one:     omarchy-ambient start sand-clock-galaxy"
say "Back:        omarchy-ambient stop"
[[ :$PATH: == *:"$bindir":* ]] || say "Add $bindir to your PATH."
