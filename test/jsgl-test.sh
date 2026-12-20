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

cat >"$TMP/bad_worker.html" <<'EOF'
<!doctype html><html><body><script>const w = new Worker('w.js');</script></body></html>
EOF
if (cd "$ROOT" && "$BIN" --probe "$TMP/bad_worker.html" 2>/dev/null); then
  echo "FAIL: --probe accepted Worker" >&2; exit 1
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

  # Previews, posters, vibes mode, engine=webkitgtk, and NVIDIA-only must fail closed
  if web_jsgl --preview 12 index.html >/dev/null 2>&1; then echo "FAIL: preview not excluded" >&2; exit 1; fi
  if web_jsgl --poster /tmp/x.png index.html >/dev/null 2>&1; then echo "FAIL: poster not excluded" >&2; exit 1; fi
  if OMARCHY_AMBIENT_WEB_MODE=vibes web_jsgl index.html >/dev/null 2>&1; then echo "FAIL: vibes not excluded in Phase 1" >&2; exit 1; fi
  if OMARCHY_AMBIENT_WEB_ENGINE=webkitgtk web_jsgl index.html >/dev/null 2>&1; then echo "FAIL: webkitgtk override ignored" >&2; exit 1; fi
  drm_nvidia_only() { return 0; }
  if web_jsgl index.html >/dev/null 2>&1; then echo "FAIL: nvidia-only not excluded" >&2; exit 1; fi
'

echo "jsgl-test.sh: PASS"
