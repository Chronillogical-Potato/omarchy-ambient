#!/bin/bash

# Themes applied without their background (B in the theme selector): the
# background on screen outlives the theme files it came from, nothing takes the
# new link for a new choice, and Omarchy's memory of each theme's own
# background stays right.

source "$(dirname "$0")/lib.sh"

state=$HOME/.local/state/omarchy
link=$state/current/background
memory=$state/theme-backgrounds
export OMARCHY_PATH=$scratch/omarchy
conf=$XDG_CONFIG_HOME/omarchy/ambient
mkdir -p "$conf" "$memory"
for theme in alpha beta gamma; do
  mkdir -p "$OMARCHY_PATH/themes/$theme/backgrounds/loops"
  echo "$theme still" >"$OMARCHY_PATH/themes/$theme/backgrounds/1.jpg"
  echo "$theme loop" >"$OMARCHY_PATH/themes/$theme/backgrounds/loops/1.mp4"
done

stub omarchy-shell 'printf "%s\n" "$*" >>"$HOME/omarchy-shell.calls"'
# What the real one does to these files, in its order.
stub omarchy-theme-set '
s=$HOME/.local/state/omarchy c=$HOME/.local/state/omarchy/current
[[ -d $OMARCHY_PATH/themes/$1 ]] || exit 1
echo "$1 ${OMARCHY_THEME_SKIP_BACKGROUND:-0}" >>"$HOME/theme-set.calls"
old=$(cat "$c/theme.name" 2>/dev/null); bg=$(readlink -f "$c/background" 2>/dev/null)
[[ -n $old && -f $bg ]] && echo "$bg" >"$s/theme-backgrounds/$old"
rm -rf "$c/theme"; cp -r "$OMARCHY_PATH/themes/$1" "$c/theme"; echo "$1" >"$c/theme.name"
[[ ${OMARCHY_THEME_SKIP_BACKGROUND:-} == 1 ]] && exit 0
next=$(cat "$s/theme-backgrounds/$1" 2>/dev/null); [[ -f $next ]] || next=$c/theme/backgrounds/1.jpg
ln -nsf "$next" "$c/background"'

# ------------------------------------------------------------ the setting
assert_eq "themes bring their background by default" "$("$AMBIENT" theme-background)" on
assert_eq "toggle turns that off" "$("$AMBIENT" theme-background toggle)" off
assert_eq "and it is remembered" "$("$AMBIENT" theme-background status)" off
assert_eq "toggle turns it on again" "$("$AMBIENT" theme-background toggle)" on
assert "an unknown value is refused" bash -c "! '$AMBIENT' theme-background maybe 2>/dev/null"
assert_eq "and changes nothing" "$("$AMBIENT" theme-background)" on

# ------------------------------------------------------------ keeping the background
"$AMBIENT" theme-set alpha
assert_eq "a theme brings its background" "$(cat "$link")" "alpha still"
"$AMBIENT" theme-set --keep-background beta
assert_eq "the theme changes" "$(cat "$state/current/theme.name")" beta
assert_eq "Omarchy is told to leave the background" "$(tail -1 "$HOME/theme-set.calls")" "beta 1"
assert_eq "the background stays, though both themes name it 1.jpg" "$(cat "$link")" "alpha still"
assert_eq "it now is the installed theme's file" "$(readlink "$link")" "$OMARCHY_PATH/themes/alpha/backgrounds/1.jpg"
assert_eq "the shell is told its new path" "$(tail -1 "$HOME/omarchy-shell.calls")" "-q background set $OMARCHY_PATH/themes/alpha/backgrounds/1.jpg"

"$AMBIENT" theme-set --keep-background gamma
assert_eq "it stays through a second theme" "$(cat "$link")" "alpha still"
assert "which is not remembered as the first one's own" test ! -e "$memory/beta"
"$AMBIENT" theme-set beta
assert_eq "with backgrounds on again, a theme brings its own" "$(cat "$link")" "beta still"
assert "and the one before it remembers nothing either" test ! -e "$memory/gamma"
"$AMBIENT" theme-set alpha
assert_eq "a background a theme did bring is remembered as before" "$(cat "$memory/beta")" "$state/current/theme/backgrounds/1.jpg"

# A pick made for a theme earlier survives a background carried through it.
echo mine >"$HOME/mine.jpg"
echo "$HOME/mine.jpg" >"$memory/beta"
"$AMBIENT" theme-set --keep-background beta
"$AMBIENT" theme-set gamma
assert_eq "an earlier pick for a theme is not lost" "$(cat "$memory/beta")" "$HOME/mine.jpg"

# ------------------------------------------------------------ a background of the user's
ln -nsf "$HOME/mine.jpg" "$link"
: >"$HOME/omarchy-shell.calls"
"$AMBIENT" theme-set --keep-background alpha
assert_eq "a file outside the theme keeps its link" "$(readlink "$link")" "$HOME/mine.jpg"
assert "and the shell hears nothing" test ! -s "$HOME/omarchy-shell.calls"

# ------------------------------------------------------------ files no installed theme has
echo drawn >"$state/current/theme/backgrounds/generated.jpg"
ln -nsf "$state/current/theme/backgrounds/generated.jpg" "$link"
"$AMBIENT" theme-set --keep-background beta
assert_eq "a background drawn for the theme is copied first" "$(cat "$link")" drawn
assert_eq "into Ambient's own data" "$(readlink "$link")" "$XDG_DATA_HOME/omarchy-ambient/kept/alpha/backgrounds/generated.jpg"

# ------------------------------------------------------------ a saved theme loop
"$AMBIENT" theme-set alpha
ln -nsf "$state/current/theme/backgrounds/1.jpg" "$link"
printf 'source=video\nchoice=%s\n' "$state/current/theme/backgrounds/loops/1.mp4" >"$conf/background.conf"
"$AMBIENT" theme-set --keep-background gamma
assert_eq "a saved loop of the old theme still plays at the next login" "$(sed -n 's/^choice=//p' "$conf/background.conf")" \
  "$OMARCHY_PATH/themes/alpha/backgrounds/loops/1.mp4"

# ------------------------------------------------------------ nobody takes it for a new background
echo enabled >"$state/ambient-replaced-owe"
printf 'source=omarchy-monolith\n' >"$conf/background.conf"
"$AMBIENT" theme-set alpha
ln -nsf "$state/current/theme/backgrounds/1.jpg" "$link"
rm -rf "$OMARCHY_PATH/themes/alpha/backgrounds/loops"
"$AMBIENT" theme-set --keep-background beta
stub systemctl 'printf "%s\n" "$*" >>"$HOME/systemctl.calls"; exit 0'
printf '' >"$HOME/systemctl.calls"
"$AMBIENT" _on-bg-change
assert "the live scene is not stopped" bash -c "! grep -q 'stop omarchy-ambient' '$HOME/systemctl.calls'"
assert_eq "and stays the saved one" "$(cat "$conf/background.conf")" "source=omarchy-monolith"
ln -nsf "$HOME/mine.jpg" "$link"
"$AMBIENT" _on-bg-change
assert "a picture picked afterwards does stop it" grep -q 'stop omarchy-ambient' "$HOME/systemctl.calls"

assert "a theme that does not exist fails" bash -c "! '$AMBIENT' theme-set --keep-background nope"
assert "no theme at all is a usage error" bash -c "! '$AMBIENT' theme-set 2>/dev/null"

finish_tests
