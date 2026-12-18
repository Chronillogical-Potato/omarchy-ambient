#!/bin/bash

# Stage 2C-2: omarchy-ambient-wpe — pure C libWPEWebKit-2.0 + WPEPlatform 2.0
# zero-GL Wayland layer-shell web engine tests (compilation, ELF dependency
# hygiene, --check, ambient:// URI confinement, preview slant CSS, memory
# pressure / JSC tuning, DRM -> SHM fallback, and cgroup2 reclaim guards).

source "$(dirname "$0")/lib.sh"

SRC="$ROOT/web/omarchy-ambient-wpe.c"
assert "omarchy-ambient-wpe.c source exists" test -f "$SRC"

# Source-level protocol hygiene: never bind zwp_text_input_v3 or idle inhibitors.
assert "never binds zwp_text_input_manager_v3" \
  bash -c "! grep -E 'wl_registry_bind.*text_input' '$SRC'"
assert "never binds zwp_idle_inhibit_manager_v1" \
  bash -c "! grep -E 'wl_registry_bind.*idle_inhibit' '$SRC'"

# Locate WPEWebKit 2.0 + WPEPlatform 2.0 pkg-config (system or extracted sysroot).
WPE_SYSROOT=/tmp/wpe-sysroot-x86_64/usr
WPE_EXTRA_LDFLAGS=()
if pkg-config --exists wpe-webkit-2.0 wpe-platform-2.0 wayland-client 2>/dev/null; then
  HAVE_WPE_DEV=1
elif [[ -d $WPE_SYSROOT/lib/pkgconfig ]]; then
  export PKG_CONFIG_PATH="$WPE_SYSROOT/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
  export LD_LIBRARY_PATH="$WPE_SYSROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  WPE_EXTRA_LDFLAGS=("-L$WPE_SYSROOT/lib")
  if pkg-config --exists wpe-webkit-2.0 wpe-platform-2.0 wayland-client 2>/dev/null; then
    HAVE_WPE_DEV=1
  else
    HAVE_WPE_DEV=0
  fi
else
  HAVE_WPE_DEV=0
fi

if (( HAVE_WPE_DEV == 0 )); then
  echo "skip WPE binary compilation tests: wpe-webkit-2.0 headers not installed"
  finish_tests
  exit 0
fi

# Resolve or generate Wayland protocol glue without modifying $ROOT/build.
PROTO_INC="$ROOT/build"
PROTO_SRCS=(
  "$ROOT/build/wlr-layer-shell-unstable-v1.c"
  "$ROOT/build/xdg-shell.c"
  "$ROOT/build/fractional-scale-v1.c"
  "$ROOT/build/viewporter.c"
  "$ROOT/build/linux-dmabuf-v1.c"
)
need_gen=0
for f in "${PROTO_SRCS[@]}" \
  "$ROOT/build/wlr-layer-shell-unstable-v1-client.h" \
  "$ROOT/build/fractional-scale-v1-client.h" \
  "$ROOT/build/viewporter-client.h" \
  "$ROOT/build/linux-dmabuf-v1-client.h"; do
  [[ -f $f ]] || need_gen=1
done

if (( need_gen == 1 )); then
  PROTO_INC="$scratch/proto"
  mkdir -p "$PROTO_INC"
  WL_PROTO_DIR=$(pkg-config --variable=pkgdatadir wayland-protocols)
  declare -A XMLS=(
    [wlr-layer-shell-unstable-v1]="$ROOT/vendor/gtk4-layer-shell/protocol/wlr-layer-shell-unstable-v1.xml"
    [xdg-shell]="$WL_PROTO_DIR/stable/xdg-shell/xdg-shell.xml"
    [fractional-scale-v1]="$WL_PROTO_DIR/staging/fractional-scale/fractional-scale-v1.xml"
    [viewporter]="$WL_PROTO_DIR/stable/viewporter/viewporter.xml"
    [linux-dmabuf-v1]="$WL_PROTO_DIR/stable/linux-dmabuf/linux-dmabuf-v1.xml"
  )
  PROTO_SRCS=()
  for name in wlr-layer-shell-unstable-v1 xdg-shell fractional-scale-v1 viewporter linux-dmabuf-v1; do
    wayland-scanner client-header "${XMLS[$name]}" "$PROTO_INC/${name}-client.h"
    wayland-scanner private-code "${XMLS[$name]}" "$PROTO_INC/${name}.c"
    PROTO_SRCS+=("$PROTO_INC/${name}.c")
  done
fi

BIN="$scratch/omarchy-ambient-wpe"
# shellcheck disable=SC2046
${CC:-cc} -O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Werror \
  -I"$PROTO_INC" \
  $(pkg-config --cflags wpe-webkit-2.0 wpe-platform-2.0 wayland-client) \
  "${WPE_EXTRA_LDFLAGS[@]}" -Wl,--as-needed \
  -o "$BIN" "$SRC" "${PROTO_SRCS[@]}" \
  $(pkg-config --libs wpe-webkit-2.0 wpe-platform-2.0 wayland-client) -lm \
  >"$scratch/compile.log" 2>&1
compile_rc=$?

assert_eq "compiles with -Wall -Wextra -Werror (0 warnings, 0 errors)" "$compile_rc" "0"
assert_eq "compiler stderr/stdout is completely clean" "$(cat "$scratch/compile.log")" ""

# ------------------------------------------------------------ ELF NEEDED hygiene
needed=$(readelf -d "$BIN" | grep '(NEEDED)' || true)
assert "links libWPEWebKit-2.0" grep -qF 'libWPEWebKit-2.0.so' <<<"$needed"
assert "links libwayland-client" grep -qF 'libwayland-client.so' <<<"$needed"
assert "zero GTK/GDK dependencies" bash -c "! grep -Eq 'libgtk|libgdk' <<<\"\$1\"" _ "$needed"
assert "zero UI-process EGL/GLES/wayland-egl dependencies" \
  bash -c "! grep -Eq 'libEGL|libGLES|libGL\.|libwayland-egl' <<<\"\$1\"" _ "$needed"
assert "zero Python or layer preload library dependencies" \
  bash -c "! grep -Eq 'libpython|omarchy-ambient-layer' <<<\"\$1\"" _ "$needed"

# ------------------------------------------------------------ --check
check_out=$("$BIN" --check 2>&1)
check_rc=$?
assert_eq "--check exits 0" "$check_rc" "0"
assert "--check reports wpe version ok" grep -Eq '^wpe: [0-9]+\.[0-9]+\.[0-9]+ ok$' <<<"$check_out"

# ------------------------------------------------------------ Preview slant CSS
assert_eq "positive skew +28 polygon matches host.py slice_clip" \
  "$("$BIN" --test-slice-clip 28)" \
  "polygon(30px 2px, calc(100% - 2px) 2px, calc(100% - 30px) calc(100% - 2px), 2px calc(100% - 2px))"

assert_eq "negative skew -28 polygon matches host.py slice_clip" \
  "$("$BIN" --test-slice-clip -28)" \
  "polygon(2px 2px, calc(100% - 30px) 2px, calc(100% - 2px) calc(100% - 2px), 30px calc(100% - 2px))"

assert_eq "zero skew polygon insets by 2px" \
  "$("$BIN" --test-slice-clip 0)" \
  "polygon(2px 2px, calc(100% - 2px) 2px, calc(100% - 2px) calc(100% - 2px), 2px calc(100% - 2px))"

assert_eq "extreme positive skew clamps at +200 (202px)" \
  "$("$BIN" --test-slice-clip 999)" \
  "polygon(202px 2px, calc(100% - 2px) 2px, calc(100% - 202px) calc(100% - 2px), 2px calc(100% - 2px))"

assert_eq "extreme negative skew clamps at -200 (202px)" \
  "$("$BIN" --test-slice-clip -999)" \
  "polygon(2px 2px, calc(100% - 202px) 2px, calc(100% - 2px) calc(100% - 2px), 202px calc(100% - 2px))"

assert "preview stylesheet injects html clip-path !important" \
  grep -qF 'html { clip-path: polygon(30px 2px,' <<<"$("$BIN" --test-stylesheet 28)"
assert "background stylesheet omits preview clip-path" \
  bash -c "! grep -qF 'clip-path' <<<\"\$('$BIN' --test-stylesheet)\""

# ------------------------------------------------------------ URI confinement & theme.json
scene_dir="$scratch/scene"
mkdir -p "$scene_dir/assets" "$HOME/.local/state/omarchy/current/theme"
echo '<!doctype html><title>Glow</title>' >"$scene_dir/index.html"
echo 'sky-bytes' >"$scene_dir/assets/sky.png"
echo 'space-bytes' >"$scene_dir/assets/sky map.png"
echo 'top-secret' >"$scratch/outside.txt"
ln -s "$scratch/outside.txt" "$scene_dir/assets/escape.txt"

cat >"$HOME/.local/state/omarchy/current/theme/colors.toml" <<'EOF'
# Live Omarchy theme palette
background = "#1a1b26"
foreground = "#c0caf5"
accent = '#7aa2f7' # inline comment
numeric_ignored = 42
EOF

run_resolve() {
  OMARCHY_AMBIENT_SOURCE=glow \
  OMARCHY_AMBIENT_SOURCE_DIR="$scene_dir" \
  OMARCHY_AMBIENT_WEB_ASSETS_DIR="$ROOT/web" \
    "$BIN" --test-resolve "$1"
}

real_scene=$(realpath "$scene_dir")
real_web=$(realpath "$ROOT/web")

assert_eq "root / resolves to scene index.html" \
  "$(run_resolve '/')" "$real_scene/index.html"
assert_eq "nested asset resolves inside scene" \
  "$(run_resolve '/assets/sky.png')" "$real_scene/assets/sky.png"
assert_eq "URL-encoded path resolves inside scene" \
  "$(run_resolve '/assets/sky%20map.png')" "$real_scene/assets/sky map.png"
assert_eq "bundled Three.js resolves from _ambient/three/" \
  "$(run_resolve '/_ambient/three/three.module.js')" "$real_web/lib/three/three.module.js"
assert_eq "bundled svg-stage.html resolves from _ambient/svg-stage.html" \
  "$(run_resolve '/_ambient/svg-stage.html')" "$real_web/svg-stage.html"

assert "parent ../ traversal is rejected" bash -c "! OMARCHY_AMBIENT_SOURCE_DIR='$scene_dir' OMARCHY_AMBIENT_WEB_ASSETS_DIR='$ROOT/web' '$BIN' --test-resolve '/../outside.txt' >/dev/null 2>&1"
assert "URL-encoded %2e%2e%2f traversal is rejected" bash -c "! OMARCHY_AMBIENT_SOURCE_DIR='$scene_dir' OMARCHY_AMBIENT_WEB_ASSETS_DIR='$ROOT/web' '$BIN' --test-resolve '/%2e%2e%2foutside.txt' >/dev/null 2>&1"
assert "symlink escaping scene directory is rejected" bash -c "! OMARCHY_AMBIENT_SOURCE_DIR='$scene_dir' OMARCHY_AMBIENT_WEB_ASSETS_DIR='$ROOT/web' '$BIN' --test-resolve '/assets/escape.txt' >/dev/null 2>&1"
assert "traversal out of _ambient/ shared lib is rejected" bash -c "! OMARCHY_AMBIENT_SOURCE_DIR='$scene_dir' OMARCHY_AMBIENT_WEB_ASSETS_DIR='$ROOT/web' '$BIN' --test-resolve '/_ambient/../omarchy-ambient-web.c' >/dev/null 2>&1"
assert "NUL byte %00 injection is rejected" bash -c "! OMARCHY_AMBIENT_SOURCE_DIR='$scene_dir' OMARCHY_AMBIENT_WEB_ASSETS_DIR='$ROOT/web' '$BIN' --test-resolve '/index.html%00.png' >/dev/null 2>&1"
assert "remote url= blocks local ambient:// file serving" \
  bash -c "! OMARCHY_AMBIENT_SETTING_URL='https://example.com' OMARCHY_AMBIENT_SOURCE_DIR='$scene_dir' OMARCHY_AMBIENT_WEB_ASSETS_DIR='$ROOT/web' '$BIN' --test-resolve '/index.html' >/dev/null 2>&1"

theme_json=$(run_resolve '/_ambient/theme.json')
assert_eq "ambient://scene/_ambient/theme.json serves live string palette only" \
  "$theme_json" '{"background":"#1a1b26","foreground":"#c0caf5","accent":"#7aa2f7"}'

# ------------------------------------------------------------ Memory optimizations & config JSON
cfg_low=$(OMARCHY_AMBIENT_TEST_MEM_MB=8192 \
  OMARCHY_AMBIENT_SOURCE=glow \
  OMARCHY_AMBIENT_SOURCE_DIR="$scene_dir" \
  OMARCHY_AMBIENT_WEB_ASSETS_DIR="$ROOT/web" \
  OMARCHY_AMBIENT_SETTING_FPS=30 \
  OMARCHY_AMBIENT_SETTING_RESOLUTION=auto-2 \
  "$BIN" --test-config)

assert "8 GiB local profile sets 64 MiB web / 10 MiB net limits and 8 MiB JIT" \
  grep -qF 'WEB_LIMIT_MB=64 NET_LIMIT_MB=10 JSC_JIT_RES=8388608 JSC_FTL=0 JSC_DFG=0' <<<"$cfg_low"
assert "config JSON carries fps=30 and resolution auto-2" \
  grep -qF '"fps":30' <<<"$cfg_low"
assert "config JSON parses auto-2 steps=-2" \
  grep -qF '"resolution":{"auto":true,"steps":-2}' <<<"$cfg_low"

touch "$scene_dir/assets/sim.wasm"
cfg_wasm=$(OMARCHY_AMBIENT_TEST_MEM_MB=16384 \
  OMARCHY_AMBIENT_SOURCE=glow \
  OMARCHY_AMBIENT_SOURCE_DIR="$scene_dir" \
  OMARCHY_AMBIENT_WEB_ASSETS_DIR="$ROOT/web" \
  "$BIN" --test-config)
rm -f "$scene_dir/assets/sim.wasm"

assert "16 GiB WASM profile raises JIT reservation to 16 MiB and web limit to 160 MiB" \
  grep -qF 'WEB_LIMIT_MB=160 NET_LIMIT_MB=10 JSC_JIT_RES=16777216 JSC_FTL=0 JSC_DFG=0' <<<"$cfg_wasm"

# ------------------------------------------------------------ DRM NVIDIA skip -> SHM fallback
fake_drm="$scratch/fake-drm"
mkdir -p "$fake_drm/renderD128/device"
echo "0x10de" >"$fake_drm/renderD128/device/vendor"
assert_eq "NVIDIA-only DRM sysfs returns NULL DRM device for clean WPEBufferSHM fallback" \
  "$(OMARCHY_AMBIENT_DRM_SYSFS="$fake_drm" "$BIN" --test-drm)" \
  "drm:shm-fallback"

# ------------------------------------------------------------ Cgroup2 cold reclaim guards
fake_cg_root="$scratch/cgroup"
isolated_rel="user.slice/user-1000.slice/user@1000.service/omarchy-ambient-web-glow.scope"
shared_rel="user.slice/user-1000.slice/user@1000.service/app.slice/terminal.scope"
mkdir -p "$fake_cg_root/$isolated_rel" "$fake_cg_root/$shared_rel"
echo "50331648" >"$fake_cg_root/$isolated_rel/memory.current"
: >"$fake_cg_root/$isolated_rel/memory.reclaim"
echo "50331648" >"$fake_cg_root/$shared_rel/memory.current"
: >"$fake_cg_root/$shared_rel/memory.reclaim"

printf '0::/%s\n' "$isolated_rel" >"$scratch/cg_isolated"
printf '0::/%s\n' "$shared_rel" >"$scratch/cg_shared"
printf 'MemTotal:       16384000 kB\nSwapTotal:       4194304 kB\n' >"$scratch/mem_swap_on"
printf 'MemTotal:       16384000 kB\nSwapTotal:             0 kB\n' >"$scratch/mem_swap_off"

assert_eq "isolated omarchy-ambient-web-* cgroup with active swap/zram is eligible" \
  "$(OMARCHY_AMBIENT_TEST_PROC_CGROUP="$scratch/cg_isolated" \
     OMARCHY_AMBIENT_TEST_MEMINFO="$scratch/mem_swap_on" \
     OMARCHY_AMBIENT_TEST_CGROUP_ROOT="$fake_cg_root" \
     "$BIN" --test-cgroup-check)" \
  "$fake_cg_root/$isolated_rel"

assert "non-ambient cgroup is never touched by memory.reclaim" \
  bash -c "! OMARCHY_AMBIENT_TEST_PROC_CGROUP='$scratch/cg_shared' OMARCHY_AMBIENT_TEST_MEMINFO='$scratch/mem_swap_on' OMARCHY_AMBIENT_TEST_CGROUP_ROOT='$fake_cg_root' '$BIN' --test-cgroup-check >/dev/null 2>&1"

assert "swapless system skips memory.reclaim cleanly" \
  bash -c "! OMARCHY_AMBIENT_TEST_PROC_CGROUP='$scratch/cg_isolated' OMARCHY_AMBIENT_TEST_MEMINFO='$scratch/mem_swap_off' OMARCHY_AMBIENT_TEST_CGROUP_ROOT='$fake_cg_root' '$BIN' --test-cgroup-check >/dev/null 2>&1"

finish_tests
