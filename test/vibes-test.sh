#!/bin/bash
# Unit tests for sources/vibes (pure Game Vibes & Arcade screensaver player).

set -euo pipefail
source "$(dirname "$0")/lib.sh"

# Build mock game trees: a multi-game arcade pack (like cgranier/omarchy-arcade-screensavers),
# a standalone user Game Vibes game, and a shipped Game Vibes game.
mkdir -p "$scratch/vibes/arcade-screensavers/games/tokyo-drift-3d" \
         "$scratch/vibes/arcade-screensavers/games/hypr-blocks" \
         "$scratch/vibes/my-snake" \
         "$scratch/shipped/neon-swarm"

printf '<html><title>Arcade Hub</title></html>' >"$scratch/vibes/arcade-screensavers/index.html"
printf '{"slug":"tokyo-drift-3d","title":"Tokyo-Night Drift 3D"}' >"$scratch/vibes/arcade-screensavers/games/tokyo-drift-3d/game.json"
printf '<html><title>Tokyo-Night Drift 3D</title><div id="attractPill"></div></html>' >"$scratch/vibes/arcade-screensavers/games/tokyo-drift-3d/index.html"
printf '{"slug":"hypr-blocks","title":"Hypr-Blocks"}' >"$scratch/vibes/arcade-screensavers/games/hypr-blocks/game.json"
printf '<html><title>Hypr-Blocks</title></html>' >"$scratch/vibes/arcade-screensavers/games/hypr-blocks/index.html"
printf '<html><title>My Snake</title></html>' >"$scratch/vibes/my-snake/index.html"
printf '<html><title>Neon Swarm</title></html>' >"$scratch/shipped/neon-swarm/index.html"

dirs="$scratch/vibes:$scratch/shipped"
out=$(OMARCHY_AMBIENT_VIBES_DIRS="$dirs" "$ROOT/sources/vibes/run" --list)

assert "discovers nested pack game tokyo-drift-3d" grep -q $'^tokyo-drift-3d\tTokyo-Night Drift 3D\t' <<<"$out"
assert "discovers nested pack game hypr-blocks" grep -q $'^hypr-blocks\tHypr-Blocks\t' <<<"$out"
assert "skips multi-game pack hub root in game list" bash -c "! grep -q '^arcade-screensavers	' <<<'$out'"
assert "discovers standalone user game my-snake" grep -q $'^my-snake\tMy Snake\t' <<<"$out"
assert "discovers shipped game neon-swarm" grep -q $'^neon-swarm\tNeon Swarm\t' <<<"$out"
assert "marks arcade pack games as attract-capable" grep -q $'^tokyo-drift-3d\t.*\t1$' <<<"$out"
assert "marks plain game vibes as non-attract" grep -q $'^neon-swarm\t.*\t0$' <<<"$out"

# Stub omarchy-ambient to capture how sources/vibes/run invokes `omarchy-ambient web --screensaver`.
mkdir -p "$scratch/bin"
cat >"$scratch/bin/omarchy-ambient" <<'STUB'
#!/bin/bash
printf 'ARGS=%s\n' "$*"
printf 'SOURCE=%s\n' "${OMARCHY_AMBIENT_SOURCE:-}"
printf 'SOURCE_DIR=%s\n' "${OMARCHY_AMBIENT_SOURCE_DIR:-}"
printf 'WEB_MODE=%s\n' "${OMARCHY_AMBIENT_WEB_MODE:-}"
printf 'SETTING_VIBES=%s\n' "${OMARCHY_AMBIENT_SETTING_VIBES:-}"
STUB
chmod +x "$scratch/bin/omarchy-ambient"

run_out=$(PATH="$scratch/bin:$PATH" OMARCHY_AMBIENT_VIBES_DIRS="$dirs" "$ROOT/sources/vibes/run" tokyo-drift-3d)
assert "exact slug launches omarchy-ambient web --screensaver" grep -qx 'ARGS=web --screensaver' <<<"$run_out"
assert "sets OMARCHY_AMBIENT_SOURCE to vibes-<slug>" grep -qx 'SOURCE=vibes-tokyo-drift-3d' <<<"$run_out"
assert "sets OMARCHY_AMBIENT_SOURCE_DIR to game directory" grep -qx "SOURCE_DIR=$scratch/vibes/arcade-screensavers/games/tokyo-drift-3d" <<<"$run_out"
assert "sets OMARCHY_AMBIENT_WEB_MODE=vibes" grep -qx 'WEB_MODE=vibes' <<<"$run_out"

alias_out=$(PATH="$scratch/bin:$PATH" OMARCHY_AMBIENT_VIBES_DIRS="$dirs" "$ROOT/sources/vibes/run" omarchy-hypr-blocks)
assert "accepts omarchy-<slug> vibesSlug alias" grep -qx 'SOURCE=vibes-hypr-blocks' <<<"$alias_out"

rand_out=$(PATH="$scratch/bin:$PATH" OMARCHY_AMBIENT_VIBES_DIRS="$dirs" "$ROOT/sources/vibes/run" random)
assert "random prefers attract-capable games when available" grep -qE '^SOURCE=vibes-(tokyo-drift-3d|hypr-blocks)$' <<<"$rand_out"

assert "unknown game exits non-zero" bash -c "! PATH='$scratch/bin:$PATH' OMARCHY_AMBIENT_VIBES_DIRS='$dirs' '$ROOT/sources/vibes/run' no-such-game 2>/dev/null"
assert "omarchy-ambient check passes on sources/vibes" "$ROOT/bin/omarchy-ambient" check "$ROOT/sources/vibes" >/dev/null

finish_tests
