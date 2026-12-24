#!/bin/bash
# install.sh: a checked download, everything under the home, a clean removal.

source "$(dirname "$0")/lib.sh"

for name in socat parec inotifywait omarchy-plugin-disable; do stub "$name" 'exit 0'; done
stub omarchy-shell '[[ $2 == version ]] && echo "${AMBIENT_TEST_SELECTOR_VERSION:-9.9.9}"; exit 0'
stub omarchy-restart-shell 'echo restart >>"$HOME/selector-restarts"'
# As on a live shell: unknown until the rescan has been picked up.
stub omarchy-plugin-enable "n=\$(cat '$scratch/tries' 2>/dev/null || echo 0); echo \$((n + 1)) >'$scratch/tries'; ((n >= 2))"
monitors '[]'
workspaces '[]'
fake_omarchy appearance

b=$scratch/pack/bundle
mkdir -p "$b/selector" "$b/posters" "$b/plugin/bin" "$b/sources/demo" "$b/hypr" "$scratch/site"
cp "$ROOT/contrib/background-selector/ambient-background-selector.lua" "$b/hypr/"
make -s -C "$ROOT" install DESTDIR="$b/ambient" PREFIX= >/dev/null
echo 9.9.9 >"$b/VERSION"
printf '#!/bin/bash\n' >"$b/selector/omarchy-ttfx-layer"
chmod +x "$b/selector/omarchy-ttfx-layer"
printf '#!/bin/bash\n' >"$b/selector/omarchy-ambient-selector"
chmod +x "$b/selector/omarchy-ambient-selector"
touch "$b/posters/demo.jpg" "$b/plugin/manifest.json"
printf '#!/bin/bash\n' >"$b/plugin/bin/list.sh"
printf 'name=Demo\n' >"$b/sources/demo/source.conf"
bundle=omarchy-ambient-bundle-$(uname -m).tar.gz
tar -czf "$scratch/site/$bundle" -C "$scratch/pack" bundle
(cd "$scratch/site" && sha256sum "$bundle" >SHA256SUMS)

export OMARCHY_AMBIENT_RELEASE=file://$scratch/site
install_sh=$ROOT/install.sh

# An Omarchy without plugins is told so before anything is downloaded.
old_omarchy=$scratch/old-omarchy
mkdir -p "$old_omarchy"
ln -s "$(command -v uname)" "$old_omarchy/uname"
ln -s "$scratch/stubs/hyprctl" "$old_omarchy/hyprctl"
output=$(PATH=$old_omarchy "$(command -v bash)" "$install_sh" 2>&1) && status=0 || status=$?
assert "an Omarchy before 4.0 stops the install" test "$status" -ne 0
assert_eq "and says why" "$output" "omarchy-ambient: this needs Omarchy 4.0 or newer"

mkdir -p "$HOME/.config/omarchy/ambient" "$XDG_CONFIG_HOME/hypr"
printf 'on_battery=pause\n' >"$HOME/.config/omarchy/ambient/keep.conf"
hyprland_lua=$XDG_CONFIG_HOME/hypr/hyprland.lua
shortcut=$XDG_CONFIG_HOME/hypr/ambient-background-selector.lua
# Without a final newline, as an editor may leave it.
printf 'require("default.hypr.omarchy")\nrequire("hypr.bindings")' >"$hyprland_lua"
hyprland_before=$(cat "$hyprland_lua")
assert "it installs" bash "$install_sh"
data=$XDG_DATA_HOME/omarchy-ambient
sources=$XDG_CONFIG_HOME/omarchy/ambient/sources
assert "the scene is a source" test -f "$sources/demo/source.conf"
assert "the scene finds the renderer" test -x "$data/demo/bin/omarchy-ttfx-layer"
assert "the preview finds the renderer" test -x "$data/selector/ttfx-ambient-preview"
assert "the plugin is in place" test -x "$XDG_CONFIG_HOME/omarchy/plugins/avillagran.ambient-selector/bin/list.sh"
assert "the poster is in the cache" test -f "$HOME/.cache/omarchy/ambient-selector/demo.jpg"
assert "the command is on the path" test -x "$HOME/.local/bin/omarchy-ambient"
assert "the selector command is on the path" test -x "$HOME/.local/bin/omarchy-ambient-select"
assert "the selector wrapper runs the native binary without Python" bash -c "grep -q 'omarchy-ambient-selector' '$HOME/.local/bin/omarchy-ambient-select' && ! grep -q 'python' '$HOME/.local/bin/omarchy-ambient-select'"
assert "a shell on this version needs no restart" test ! -e "$HOME/selector-restarts"
assert_eq "the old name is an alias" "$(readlink "$HOME/.local/bin/omarchy-ambient-background-select")" omarchy-ambient-select
assert_eq "it waits for the shell to know the plugin" "$(cat "$scratch/tries")" 3
assert "no per-scene battery setting is written" test ! -e "$XDG_CONFIG_HOME/omarchy/ambient/demo.conf"
assert "Super+Ctrl+Space is bound" grep -q 'o.bind("SUPER + CTRL + SPACE"' "$shortcut"
assert "to the selector" grep -q 'avillagran.ambient-selector toggleBackgrounds' "$shortcut"
assert "Super+Shift+Ctrl+Space is bound to themes" grep -q 'avillagran.ambient-selector toggleThemes' "$shortcut"
assert_eq "hyprland.lua loads it once" "$(grep -c 'require("hypr.ambient-background-selector")' "$hyprland_lua")" 1
assert_eq "after the user's own lines" "$(sed -n 2p "$hyprland_lua")" 'require("hypr.bindings")'

printf 'on_battery=run\n' >"$XDG_CONFIG_HOME/omarchy/ambient/demo.conf"
assert "it installs over an earlier install" bash "$install_sh"
assert "whose per-scene battery setting goes" test ! -e "$XDG_CONFIG_HOME/omarchy/ambient/demo.conf"
printf 'on_battery=pause\n' >"$XDG_CONFIG_HOME/omarchy/ambient/demo.conf"
# An update must work while a scene runs from the installed renderer.
cp "$(command -v sleep)" "$b/selector/omarchy-ttfx-layer"
tar -czf "$scratch/site/$bundle" -C "$scratch/pack" bundle
(cd "$scratch/site" && sha256sum "$bundle" >SHA256SUMS)
assert "it installs the real program" bash "$install_sh"
"$data/selector/omarchy-ttfx-layer" 30 &
running=$!
assert "it installs again" bash "$install_sh"
kill "$running"
assert_eq "a second run keeps the user's settings" "$(cat "$XDG_CONFIG_HOME/omarchy/ambient/demo.conf")" "on_battery=pause"
assert_eq "and loads the shortcut still once" "$(grep -c 'require("hypr.ambient-background-selector")' "$hyprland_lua")" 1

# The native SVG renderer is optional: libraries it lacks earn a line, never a
# failed install. Where Omarchy's package is installed, its renderer is the one
# that runs, and an older package has none to check.
if [[ ! -x /usr/bin/omarchy-ambient || -f /usr/lib/omarchy-ambient/svg/omarchy-ambient-svg ]]; then
  output=$(bash "$install_sh" 2>&1) && status=0 || status=$?
  assert "an SVG renderer with all its libraries earns no line" bash -c '[[ $1 == 0 && $2 != *"SVG renderer"* ]]' _ "$status" "$output"
  real_ldd=$(command -v ldd)
  stub ldd "
case \$1 in
  */omarchy-ambient-svg) printf '\\tlibrsvg-2.so.2 => not found\\n\\tlibcairo.so.2 => not found\\n\\tlibc.so.6 => /usr/lib/libc.so.6 (0x0)\\n' ;;
  *) exec '$real_ldd' \"\$@\" ;;
esac"
  output=$(bash "$install_sh" 2>&1) && status=0 || status=$?
  assert "an SVG renderer that lacks libraries does not stop the install" test "$status" -eq 0
  assert "which names them and says what draws SVG scenes meanwhile" grep -qxF \
    "The native SVG renderer lacks libraries here (librsvg-2.so.2 libcairo.so.2): SVG scenes are drawn by WebKitGTK until they are installed." <<<"$output"
  assert "and the rest of the install is done" grep -q '^Installed 9.9.9\.$' <<<"$output"
  rm "$scratch/stubs/ldd"
fi

export AMBIENT_TEST_SELECTOR_VERSION=old
assert "an older running selector requests a shell restart" bash "$install_sh"
unset AMBIENT_TEST_SELECTOR_VERSION
assert_eq "the restart stays inside the fixture" "$(cat "$HOME/selector-restarts")" restart

mkdir -p "$b/sources/other"
printf 'name=Other\n' >"$b/sources/other/source.conf"
tar -czf "$scratch/site/$bundle" -C "$scratch/pack" bundle
(cd "$scratch/site" && sha256sum "$bundle" >SHA256SUMS)
assert "it installs a new source" bash "$install_sh"

# Simulate our source being active; removal must reach only the fake unit.
printf 'demo\n' >"$HOME/.local/state/omarchy/ambient"
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; [[ $* == *is-active* ]] && exit 0; exit 1'
assert "it uninstalls" bash "$install_sh" --uninstall
assert "service removal stays inside the fixture" grep -q -- '--user stop omarchy-ambient' "$HOME/systemctl.calls"
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; exit 1'
assert "the source is gone" test ! -e "$sources/demo"
assert "a config it created is gone" test ! -e "$XDG_CONFIG_HOME/omarchy/ambient/other.conf"
assert_eq "an edited one stays" "$(cat "$XDG_CONFIG_HOME/omarchy/ambient/demo.conf")" "on_battery=pause"
assert "the plugin is gone" test ! -e "$XDG_CONFIG_HOME/omarchy/plugins/avillagran.ambient-selector"
assert "the selector is gone" test ! -e "$data/selector"
assert "the renderer link is gone" test ! -e "$HOME/.local/bin/omarchy-ttfx-layer"
assert_eq "config files stay" "$(cat "$XDG_CONFIG_HOME/omarchy/ambient/keep.conf")" "on_battery=pause"
assert "the shortcut is gone" test ! -e "$shortcut"
# Only the final newline it added stays.
assert_eq "hyprland.lua is as it was" "$(cat "$hyprland_lua")" "$hyprland_before"

printf 'corrupt' >>"$scratch/site/$bundle"
output=$(bash "$install_sh" 2>&1) && status=0 || status=$?
assert "a corrupt download stops the install" test "$status" -ne 0
assert_eq "and says why" "$output" "Downloading $bundle
omarchy-ambient: $bundle does not match its checksum"
assert "and installs nothing" test ! -e "$sources/demo"

# Somebody already using Ambient loses nothing, down to the last byte.
for name in omarchy-plugin-enable; do stub "$name" 'exit 0'; done
sed -i 's/corrupt$//' "$scratch/site/$bundle"
tar -czf "$scratch/site/$bundle" -C "$scratch/pack" bundle
(cd "$scratch/site" && sha256sum "$bundle" >SHA256SUMS)
plugin=$XDG_CONFIG_HOME/omarchy/plugins/avillagran.ambient-selector
mkdir -p "$sources/demo" "$plugin/old" "$data/demo/bin" "$HOME/.local/bin" "$HOME/.cache/omarchy/ambient-selector"
printf 'mine\n' >"$sources/demo/source.conf"
printf 'mine\n' >"$plugin/old/Service.qml"
printf 'mine\n' >"$scratch/my-selector"
ln -s "$scratch/my-selector" "$HOME/.local/bin/omarchy-ambient-background-select"
printf 'mine\n' >"$HOME/.cache/omarchy/ambient-selector/mine.jpg"
ln -s /somewhere/mine "$data/demo/bin/omarchy-ttfx-layer"
printf '#!/bin/bash\necho mine\n' >"$HOME/.local/bin/omarchy-ambient"
chmod +x "$HOME/.local/bin/omarchy-ambient"
printf -- '-- mine\n' >"$shortcut"
printf 'require("hypr.ambient-background-selector")\n' >"$hyprland_lua"
hyprland_before=$(sha256sum <"$hyprland_lua")
install_output=$(bash "$install_sh" 2>&1)
assert_eq "a hyprland.lua that loads it already is left alone" "$(sha256sum <"$hyprland_lua")" "$hyprland_before"
assert "it installs over an existing setup" test -f "$data/selector/installed-sources"
assert_eq "its source is in use" "$(cat "$sources/demo/source.conf")" "name=Demo"
assert "and again" bash "$install_sh"
assert "it uninstalls that too" bash "$install_sh" --uninstall
assert_eq "the existing source is back" "$(cat "$sources/demo/source.conf")" "mine"
assert_eq "the existing plugin is back" "$(cat "$plugin/old/Service.qml")" "mine"
assert_eq "the file behind an existing command is untouched" "$(cat "$scratch/my-selector")" "mine"
assert_eq "the existing command is back" "$(readlink "$HOME/.local/bin/omarchy-ambient-background-select")" "$scratch/my-selector"
assert_eq "the existing poster is back" "$(cat "$HOME/.cache/omarchy/ambient-selector/mine.jpg")" "mine"
assert_eq "the existing link is back" "$(readlink "$data/demo/bin/omarchy-ttfx-layer")" "/somewhere/mine"
assert_eq "the existing program is back" "$("$HOME/.local/bin/omarchy-ambient")" "mine"
assert_eq "the existing shortcut is back" "$(cat "$shortcut")" "-- mine"
assert_eq "and so is its hyprland.lua" "$(sha256sum <"$hyprland_lua")" "$hyprland_before"
assert_eq "its output has no stray errors" "$(grep -c 'No such file' <<<"$install_output")" 0
assert "the backup is gone" test ! -e "$XDG_DATA_HOME/omarchy-ambient-backup"

output=$(bash "$install_sh" --uninstall 2>&1) && status=0 || status=$?
assert "uninstalling what it did not install stops" test "$status" -ne 0
assert_eq "and touches nothing" "$(cat "$sources/demo/source.conf")" "mine"

# A screensaver chosen among its scenes goes with them; an earlier choice comes back.
printf 'source=amiga\n' >"$XDG_CONFIG_HOME/omarchy/ambient/screensaver.conf"
rm -rf "$sources/demo" "$data/demo" "$HOME/.local/bin/omarchy-ambient"
assert "it installs beside a chosen screensaver" bash "$install_sh"
printf 'source=demo\n' >"$XDG_CONFIG_HOME/omarchy/ambient/screensaver.conf"
assert "it uninstalls with a scene as the screensaver" bash "$install_sh" --uninstall
assert_eq "the earlier screensaver is back" "$(cat "$XDG_CONFIG_HOME/omarchy/ambient/screensaver.conf")" "source=amiga"

# Upgrade from <=0.8.1 where background.conf wasn't backed up: never lose a user's
# bundled-engine background.conf (e.g. source=video); move it to saved instead.
rm -rf "$sources/demo" "$data/demo" "$HOME/.local/bin/omarchy-ambient" "$XDG_DATA_HOME/omarchy-ambient-saved"
assert "it installs cleanly before upgrade-path check" bash "$install_sh"
mkdir -p "$HOME/.local/share/omarchy-ambient/sources/video"
printf 'source=video\nchoice=/tmp/my-loop.mp4\n' >"$XDG_CONFIG_HOME/omarchy/ambient/background.conf"
assert "it uninstalls with an unbacked-up video background.conf" bash "$install_sh" --uninstall
assert "dangling video background.conf is removed from config" test ! -e "$XDG_CONFIG_HOME/omarchy/ambient/background.conf"
assert "user's unbacked-up video background.conf is preserved in saved" \
  grep -qx 'choice=/tmp/my-loop.mp4' "$XDG_DATA_HOME/omarchy-ambient-saved/background.conf"
rm -rf "$XDG_DATA_HOME/omarchy-ambient-saved"

# Someone who already had Ambient's menu rows ends with the same menu, not stale rows.
rm -rf "$sources/demo" "$data/demo" "$HOME/.local/bin/omarchy-ambient"
menu=$XDG_CONFIG_HOME/omarchy/extensions/omarchy-menu.jsonc
"$AMBIENT" install >/dev/null 2>&1
assert_eq "the menu starts installed" "$("$AMBIENT" installed)" "menu=yes idle=yes"
ln -s "$AMBIENT" "$HOME/.local/bin/omarchy-ambient"
before=$(sha256sum <"$menu")
assert "it installs beside the menu" bash "$install_sh"
assert "Background > Selector opens its selector" grep -qF "\"action\":\"$HOME/.local/bin/omarchy-ambient-select backgrounds\"" "$menu"
assert "it uninstalls beside the menu" bash "$install_sh" --uninstall
assert_eq "the menu is as it was" "$(sha256sum <"$menu")" "$before"

# A shortcut that is a link: its target is never written through, and comes back as it was.
rm -rf "$sources/demo" "$sources/other" "$data/demo" "$data/other"
mkdir -p "$scratch/dotfiles"
printf -- '-- my own bindings\n' >"$scratch/dotfiles/selector.lua"
rm -f "$shortcut"
ln -s "$scratch/dotfiles/selector.lua" "$shortcut"
assert "it installs beside a linked shortcut" bash "$install_sh"
assert_eq "the link's target is untouched" "$(cat "$scratch/dotfiles/selector.lua")" "-- my own bindings"
assert "its own shortcut is a plain file" test -f "$shortcut" -a ! -L "$shortcut"
assert "it uninstalls beside a linked shortcut" bash "$install_sh" --uninstall
assert_eq "the link is back" "$(readlink "$shortcut")" "$scratch/dotfiles/selector.lua"
assert_eq "and its target still holds the user's lines" "$(cat "$scratch/dotfiles/selector.lua")" "-- my own bindings"

# A scene edited after the install is the user's: updates and removal keep it.
rm -f "$shortcut"
saved=$XDG_DATA_HOME/omarchy-ambient-saved
assert "it installs for an edit" bash "$install_sh"
printf 'name=Mine\n' >"$sources/demo/source.conf"
printf '#!/bin/bash\necho my work\n' >"$sources/demo/run"
printf 'mine\n' >"$data/demo/bin/notes"
output=$(bash "$install_sh" 2>&1)
assert_eq "an update keeps the edited scene" "$(cat "$sources/demo/source.conf")" "name=Mine"
assert "and says so" grep -qF "Kept your edited scene $sources/demo" <<<"$output"
assert_eq "an untouched scene is still updated" "$(cat "$sources/other/source.conf")" "name=Other"
printf -- '-- my tweak\n' >>"$shortcut"
output=$(bash "$install_sh" --uninstall 2>&1)
assert_eq "removal keeps the edited scene" "$(cat "$sources/demo/run")" $'#!/bin/bash\necho my work'
assert "and says so" grep -qF "Kept your edited scene $sources/demo" <<<"$output"
assert "the untouched scene goes" test ! -e "$sources/other"
assert_eq "a file the user put beside the renderer link stays" "$(cat "$data/demo/bin/notes")" "mine"
assert "the renderer link goes" test ! -e "$data/demo/bin/omarchy-ttfx-layer" -a ! -L "$data/demo/bin/omarchy-ttfx-layer"
assert "the edited shortcut leaves Hyprland" test ! -e "$shortcut"
assert_eq "but is saved" "$(tail -n1 "$saved/ambient-background-selector.lua")" "-- my tweak"

# An install by an older install.sh kept no fingerprints: nothing it cannot check is lost.
rm -rf "$sources/demo" "$data/demo" "$saved"
assert "it installs for an older install" bash "$install_sh"
rm "$data/selector/source-sums" "$data/selector/shortcut-sum"
printf 'name=Mine\n' >"$sources/demo/source.conf"
assert "an update over an older install works" bash "$install_sh"
assert_eq "the scene is this release's" "$(cat "$sources/demo/source.conf")" "name=Demo"
assert_eq "the one it replaced is saved" "$(cat "$saved/demo/source.conf")" "name=Mine"
assert "an untouched scene is not saved" test ! -e "$saved/other"
rm "$data/selector/source-sums"
output=$(bash "$install_sh" --uninstall 2>&1)
assert "removal of an older install moves its scenes aside" test ! -e "$sources/demo"
assert_eq "into the saved folder" "$(cat "$saved/demo.2/source.conf")" "name=Demo"
assert "and says where" grep -qF "Saved demo in $saved/demo.2" <<<"$output"

# Installed, Ambient replaces OWE; removed, it hands OWE back as it was:
# through its own remove, through owe-takeover off when the menu rows were
# not its to remove, and by itself when the command is already gone.
marker=$HOME/.local/state/omarchy/ambient-replaced-owe
dropin=$XDG_CONFIG_HOME/systemd/user/owed.service.d/50-omarchy-ambient.conf
bg_path=$XDG_CONFIG_HOME/systemd/user/omarchy-ambient-bg.path
restore_svc=$XDG_CONFIG_HOME/systemd/user/omarchy-ambient-restore.service
handed_back() { [[ ! -e $marker && ! -e $dropin && ! -e $bg_path && ! -e $restore_svc ]] && owed_active && owed_enabled; }
# Taking over needs a video engine that runs; the bundle here may have none.
stub video-engine 'exit 0'
export OMARCHY_AMBIENT_VIDEO_BIN=$scratch/stubs/video-engine
rm -rf "$sources/demo" "$sources/other" "$data/demo" "$data/other" "$saved"

# Someone's own omarchy-ambient (here a link to this checkout) comes back on
# removal, and goes on replacing OWE.
rm -f "$HOME/.local/bin/omarchy-ambient"
ln -s "$AMBIENT" "$HOME/.local/bin/omarchy-ambient"
owed_systemd both
assert "it installs beside the user's own Ambient" bash "$install_sh"
assert "which replaces OWE" test -f "$marker" -a -f "$dropin" -a -f "$bg_path"
assert "it uninstalls beside the user's own Ambient" bash "$install_sh" --uninstall
assert_eq "whose command is back" "$(readlink "$HOME/.local/bin/omarchy-ambient")" "$AMBIENT"
assert "and still replaces OWE" test -f "$marker" -a -f "$dropin" -a -f "$bg_path"
assert "so owed stays down" bash -c "! test -e '$HOME/.owed/active'"
"$AMBIENT" owe-takeover off
rm -f "$HOME/.local/bin/omarchy-ambient"
rm -rf "$sources/demo" "$sources/other" "$data/demo" "$data/other"

owed_systemd both
assert "it installs over a running OWE" bash "$install_sh"
assert "which it replaces" test -f "$marker" -a -f "$dropin" -a -f "$bg_path"
assert "and stops" bash -c "! test -e '$HOME/.owed/active'"
assert "the drop-in names the installed command" grep -qF "[ -x \"$HOME/.local/bin/omarchy-ambient\" ]" "$dropin"
: >"$HOME/systemctl.calls"
assert "it uninstalls a takeover" bash "$install_sh" --uninstall
assert "and OWE is back, enabled and running" handed_back
assert "the live background unit is stopped whatever it plays" grep -qxF -- "--user stop omarchy-ambient" "$HOME/systemctl.calls"

# The system package beside this copy: it goes on alone, with what was chosen.
make -s -C "$ROOT" install DESTDIR="$scratch/pkg" PREFIX=/usr >/dev/null
packaged=$scratch/pkg/usr/bin/omarchy-ambient
kept=$(basename "$(dirname "$(find "$scratch/pkg/usr/share/omarchy-ambient/sources" -name source.conf | sort | head -1)")")
old_path=$PATH
PATH=$scratch/pkg/usr/bin:$PATH
unset OMARCHY_AMBIENT_PACKAGE
owed_systemd both
rm -rf "$plugin"
"$packaged" install >/dev/null 2>&1
assert "the package is on first" test "$(readlink "$plugin")" = "$scratch/pkg/usr/share/omarchy-ambient/plugin"
assert "it installs beside the package" bash "$install_sh"
printf 'source=%s\n' "$kept" >"$HOME/.config/omarchy/ambient/background.conf"
printf 'source=demo\n' >"$HOME/.config/omarchy/ambient/screensaver.conf"
printf 'enabled=yes\nspeed=2\n' >"$HOME/.config/omarchy/ambient/outro.conf"
"$HOME/.local/bin/omarchy-ambient" install >/dev/null 2>&1
rm -f "$HOME/systemd-run.calls"
output=$(bash "$install_sh" --uninstall 2>&1) && status=0 || status=$?
assert "it uninstalls beside the package" test "$status" -eq 0
assert "and says who goes on" grep -qF "goes on from the package, $packaged" <<<"$output"
assert "this copy is gone" test ! -e "$HOME/.local/bin/omarchy-ambient"
assert "the package's is not" test -x "$packaged"
assert "a background the package has stays chosen" grep -qxF "source=$kept" "$HOME/.config/omarchy/ambient/background.conf"
assert "a scene that went is not" bash -c "! grep -qxF source=demo '$HOME/.config/omarchy/ambient/screensaver.conf'"
assert "and is drawn again" grep -qF "$scratch/pkg/usr" "$HOME/systemd-run.calls"
assert_eq "the menu is the package's" "$("$packaged" installed | cut -d' ' -f1)" "menu=yes"
assert "and names nothing of this copy" bash -c "! grep -qF '$HOME/.local/bin/omarchy-ambient' '$HOME/.config/omarchy/extensions/omarchy-menu.jsonc'"
assert "the selector is the package's too" test "$(readlink "$plugin")" = "$scratch/pkg/usr/share/omarchy-ambient/plugin"
assert "the shutdown outro is the package's" grep -qF "$packaged" "$HOME/.local/bin/omarchy-system"
assert "the shortcut line it prints names a file there is" test -f "$(sed -n 's/.*pcall(dofile, "\(.*\)").*/\1/p' <<<"$output")"
assert "OWE stays replaced, by the package" grep -qF "$packaged" "$dropin"
"$packaged" remove >/dev/null 2>&1
rm -f "$HOME/.config/omarchy/ambient/background.conf" "$HOME/.config/omarchy/ambient/outro.conf"

# Turned off before this copy goes: taking it away does not turn the package on.
owed_systemd both
assert "it installs beside the package again" bash "$install_sh"
"$HOME/.local/bin/omarchy-ambient" remove >/dev/null 2>&1
output=$(bash "$install_sh" --uninstall 2>&1)
assert "a package that was off is said to be" grep -qF "installed but off" <<<"$output"
assert_eq "and stays off" "$("$packaged" installed)" "menu=no idle=no"
assert "with OWE as it was" handed_back

PATH=$old_path
# The same directory by another name is still this copy, not a package.
# A machine with the package would find that one, and it is not for a test.
if ! command -v omarchy-ambient >/dev/null; then
  ln -s "$HOME/.local" "$scratch/same"
  PATH=$scratch/same/bin:$PATH
  owed_systemd both
  assert "it installs with its directory under another name" bash "$install_sh"
  output=$(bash "$install_sh" --uninstall 2>&1)
  assert "it does not take itself for a package" grep -qF "omarchy-ambient removed." <<<"$output"
  assert "and hands OWE back all the same" handed_back
  rm "$scratch/same"
fi
PATH=$old_path
export OMARCHY_AMBIENT_PACKAGE=

owed_systemd both
assert "it installs for a menu that was already there" bash "$install_sh"
rm -f "$data/selector/added-menu"
# Right after an install the models are still being made.
made=${XDG_CACHE_HOME:-$HOME/.cache}/omarchy-ambient-qml
mkdir -p "$made"
(
  exec 7>>"$made/models.lock"
  flock 7
  : >"$scratch/making"
  for ((i = 0, end = SECONDS + 2; SECONDS < end; i++)); do mkdir -p "$made/scenes/$i" && : >"$made/scenes/$i/a"; done 2>/dev/null
) &
until [[ -e $scratch/making ]]; do sleep 0.02; done
assert "it uninstalls without removing the menu rows" bash "$install_sh" --uninstall
assert "with the models still in the making" test ! -e "$made"
wait $!
assert "and still hands OWE back" handed_back

owed_systemd both
assert "it installs again" bash "$install_sh"
rm -f "$HOME/.local/bin/omarchy-ambient"
assert "it uninstalls with the command already gone" bash "$install_sh" --uninstall
assert "and hands OWE back by itself" handed_back

# A marker that says nothing readable still means owed was replaced: it runs
# again, as omarchy-ambient's own owe-takeover off would do.
for garbled in '' 'zz?'; do
  owed_systemd both
  bash "$install_sh" >/dev/null 2>&1
  printf '%s' "$garbled" >"$marker"
  systemctl --user stop owed.service
  rm -f "$HOME/.local/bin/omarchy-ambient"
  bash "$install_sh" --uninstall >/dev/null 2>&1
  assert "a marker reading '$garbled' still brings owed back" owed_active
  assert "and is removed" test ! -e "$marker"
done
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; exit 1'

# The bundle builder refuses a renderer built with the default features:
# it links GTK 4 and some 70 libraries no scene uses.
if command -v cc >/dev/null && command -v readelf >/dev/null && pkg-config --exists gtk4 2>/dev/null; then
  echo 'int main(void) { return 0; }' >"$scratch/gtk-renderer.c"
  cc -o "$scratch/gtk-renderer" "$scratch/gtk-renderer.c" -Wl,--no-as-needed $(pkg-config --libs gtk4) 2>/dev/null
  out=$(bash "$ROOT/contrib/background-selector/make-bundle.sh" "$scratch/gtk-renderer" 0.0.0 "$scratch/bundle-out" 2>&1)
  status=$?
  assert "make-bundle refuses a renderer that links GTK 4" test "$status" -ne 0
  assert "and says how to build it" grep -q -- "--no-default-features" <<<"$out"
  assert "before building anything" test ! -e "$scratch/bundle-out"
fi

finish_tests
