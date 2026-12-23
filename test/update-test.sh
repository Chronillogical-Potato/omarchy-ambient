#!/bin/bash

# The notice of a newer release and omarchy-ambient update: only for what
# install.sh put in place, GitHub asked once a day at most.

source "$(dirname "$0")/lib.sh"

mkdir -p "$HOME/.local/bin" "$XDG_DATA_HOME/omarchy-ambient/selector"
cp "$AMBIENT" "$HOME/.local/bin/omarchy-ambient"
installed=$HOME/.local/bin/omarchy-ambient
latest=$XDG_CACHE_HOME/omarchy-ambient/latest-release
: >"$scratch/asked"
asked() { grep -c . "$scratch/asked" 2>/dev/null || true; }
# GitHub: its latest page leads to the release's tag.
github() {
  stub curl 'echo "$*" >>"'"$scratch"'/asked"
case "$*" in
  *install.sh*) while (($# > 1)); do [[ $1 != -o ]] || printf "echo installer ran\nexit 7\n" >"$2"; shift; done ;;
  *) printf "%s" "'"$1"'" ;;
esac'
}
tag=https://github.com/avillagran/omarchy-ambient/releases/tag/v

github "${tag}0.9.10"
assert_eq "a checkout or a package is told nothing" "$("$installed" update check 0.9.9)" ""
assert_eq "and GitHub is not asked" "$(asked)" 0
assert "nor does it update itself" bash -c "! '$installed' update 2>/dev/null"

: >"$XDG_DATA_HOME/omarchy-ambient/selector/copied-ambient"
assert_eq "0.9.10 is newer than 0.9.9" "$("$installed" update check 0.9.9)" "0.9.10"
assert_eq "asked again the same day, GitHub is left alone" "$("$installed" update check 0.9.9; asked)" "0.9.10
1"
assert "it is told nothing but the page wanted" bash -c "! grep -qE '0\.9\.9|$USER@|User-Agent' '$scratch/asked'"
assert_eq "the latest has nothing newer" "$("$installed" update check 0.9.10)" ""
assert_eq "nor does one ahead of it" "$("$installed" update check 0.10.0)" ""
assert_eq "a version it cannot read gets no answer" "$("$installed" update check dev)" ""

touch -d "2 days ago" "$latest"
github "${tag}0.9.11"
assert_eq "a day later it asks again" "$("$installed" update check 0.9.9)" "0.9.11"

rm -f "$latest"
: >"$scratch/asked"
github ""
assert_eq "without an answer it says nothing" "$("$installed" update check 0.9.9)" ""
"$installed" update check 0.9.9
assert_eq "and does not insist" "$(asked)" 1
rm -f "$latest"
github 'https://example.com/tag/v9;rm'
assert_eq "an address that is not a release is no version" "$("$installed" update check 0.9.9)" ""

: >"$scratch/asked"
rm -f "$latest"
github "${tag}0.9.10"
assert_eq "the notice is on until told otherwise" "$("$installed" update notice)" "on"
"$installed" update notice off >/dev/null
assert_eq "turned off it says nothing" "$("$installed" update check 0.9.9)" ""
assert_eq "and never asks" "$(asked)" 0

status=0
output=$("$installed" update 2>&1) || status=$?
assert_eq "omarchy-ambient update runs the installer" "$output" "installer ran"
assert_eq "and ends as it does" "$status" 7
assert "leaving nothing behind" bash -c '! compgen -G "${TMPDIR:-/tmp}/omarchy-ambient-install.*" >/dev/null'

finish_tests
