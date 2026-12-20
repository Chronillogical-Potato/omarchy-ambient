#!/usr/bin/env bash
# Phase 1 pure-CPU regression tests for omarchy-ambient-jsgl & launcher Gate A.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN="$ROOT/build/omarchy-ambient-jsgl"
if [[ ! -x $BIN ]]; then
  make -C "$ROOT" jsgl >/dev/null
fi
[[ -x $BIN ]] || { echo "SKIP: omarchy-ambient-jsgl not built"; exit 0; }

echo "=== jsgl-test.sh ==="

# 1. --check & --self-test (includes jail escape, circular ESM, Canvas2D RLE, WebGL2 bounds)
"$BIN" --check
(cd "$ROOT" && "$BIN" --self-test)

# 2. Gate A --probe accepts pure WebGL2/Three.js scenes and rejects unsupported APIs
(cd "$ROOT" && "$BIN" --probe sources/crystal-drift/index.html)
(cd "$ROOT" && "$BIN" --probe sources/signal-field/index.html)

TMP=$(mktemp -d /tmp/jsgl-test-XXXXXX)
trap 'rm -rf "$TMP"' EXIT

cat >"$TMP/bad_fetch.html" <<'EOF'
<!doctype html><html><body><script>fetch('/api/data');</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_fetch.html" 2>/dev/null); then
  echo "FAIL: --probe accepted fetch()" >&2; exit 1
fi

cat >"$TMP/bad_img.html" <<'EOF'
<!doctype html><html><body><img src="photo.png"><script>console.log(1);</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_img.html" 2>/dev/null); then
  echo "FAIL: --probe accepted <img>" >&2; exit 1
fi

cat >"$TMP/bad_shared_worker.html" <<'EOF'
<!doctype html><html><body><script>const w = new SharedWorker('w.js');</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_shared_worker.html" 2>/dev/null); then
  echo "FAIL: --probe accepted SharedWorker" >&2; exit 1
fi

cat >"$TMP/good_vibes.html" <<'EOF'
<!doctype html><html><body><div id="hud"></div><script>
const ac = new AudioContext();
const w = new Worker(URL.createObjectURL(new Blob(['self.onmessage=()=>{}'])));
document.getElementById('hud').innerHTML = '<span>OK</span>';
</script></body></html>
EOF
if ! (cd "$ROOT" && "$BIN" --probe "$TMP/good_vibes.html"); then
  echo "FAIL: --probe rejected supported Worker + AudioContext + innerHTML" >&2; exit 1
fi

cat >"$TMP/bad_window_fetch.html" <<'EOF'
<!doctype html><html><body><script>window.fetch('/api/data');</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_window_fetch.html" 2>/dev/null); then
  echo "FAIL: --probe accepted window.fetch()" >&2; exit 1
fi

cat >"$TMP/bad_three_texloader.html" <<'EOF'
<!doctype html><html><body><script>const l = new THREE.TextureLoader();</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_three_texloader.html" 2>/dev/null); then
  echo "FAIL: --probe accepted THREE.TextureLoader" >&2; exit 1
fi

cat >"$TMP/bad_inner_img.html" <<'EOF'
<!doctype html><html><body><script>document.body.innerHTML = '<img src="a.png">';</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_inner_img.html" 2>/dev/null); then
  echo "FAIL: --probe accepted innerHTML <img>" >&2; exit 1
fi

cat >"$TMP/bad_jail.html" <<'EOF'
<!doctype html><html><body><script type="module">import '/_ambient/../../../../etc/passwd';</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_jail.html" 2>/dev/null); then
  echo "FAIL: --probe accepted jail escape" >&2; exit 1
fi

# 3. Launcher web_jsgl routing: Gate A cache, crash-loop breaker, preview/vibes/webkitgtk carve-outs
XDG_CACHE_HOME="$TMP/cache" bash -c '
  set -euo pipefail
  source <(awk "/^(jsgl_bin|jsgl_gate_stamp|web_jsgl)\(\)/,/^}/" "'"$ROOT"'/bin/omarchy-ambient")
  root="'"$ROOT"'"
  jsgl_host="'"$BIN"'"
  export OMARCHY_AMBIENT_SOURCE_DIR="'"$ROOT"'/sources/crystal-drift"
  export OMARCHY_AMBIENT_WEB_LIB="'"$ROOT"'/web"
  drm_nvidia_only() { return 1; }

  # First call passes Gate A and writes trying stamp
  got=$(web_jsgl index.html)
  [[ $got == "'"$BIN"'" ]] || { echo "FAIL: expected jsgl bin, got $got" >&2; exit 1; }

  # Second call while stamp is still "trying" (simulates prior crash) MUST trip crash-loop breaker!
  if web_jsgl index.html >/dev/null 2>&1; then
    echo "FAIL: crash-loop breaker did not trip on stale trying stamp" >&2; exit 1
  fi

  # Mark stamp ok -> next call passes without re-probing
  stamp=$(jsgl_gate_stamp "'"$BIN"'" index.html)
  printf "ok\n" >"$stamp"
  got=$(web_jsgl index.html)
  [[ $got == "'"$BIN"'" ]] || { echo "FAIL: ok stamp did not pass" >&2; exit 1; }

  # Game Vibes now route through jsgl once Gate A passes
  printf "ok\n" >"$stamp"
  got=$(OMARCHY_AMBIENT_WEB_MODE=vibes web_jsgl index.html)
  [[ $got == "'"$BIN"'" ]] || { echo "FAIL: vibes did not route through jsgl, got $got" >&2; exit 1; }
  printf "ok\n" >"$stamp"

  # Fallback stamp blocks jsgl unless explicitly forced via engine=jsgl
  printf "fallback\n" >"$stamp"
  if web_jsgl index.html >/dev/null 2>&1; then echo "FAIL: fallback stamp not respected" >&2; exit 1; fi
  got=$(OMARCHY_AMBIENT_WEB_ENGINE=jsgl web_jsgl index.html)
  [[ $got == "'"$BIN"'" ]] || { echo "FAIL: forced engine=jsgl ignored, got $got" >&2; exit 1; }
  printf "ok\n" >"$stamp"

  # Previews, posters, engine=webkitgtk, and NVIDIA-only must fail closed
  if web_jsgl --preview 12 index.html >/dev/null 2>&1; then echo "FAIL: preview not excluded" >&2; exit 1; fi
  if web_jsgl --poster /tmp/x.png index.html >/dev/null 2>&1; then echo "FAIL: poster not excluded" >&2; exit 1; fi
  if OMARCHY_AMBIENT_WEB_ENGINE=webkitgtk web_jsgl index.html >/dev/null 2>&1; then echo "FAIL: webkitgtk override ignored" >&2; exit 1; fi
  drm_nvidia_only() { return 0; }
  if web_jsgl index.html >/dev/null 2>&1; then echo "FAIL: nvidia-only not excluded" >&2; exit 1; fi
'

echo "jsgl-test.sh: PASS"
