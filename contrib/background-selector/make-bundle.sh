#!/bin/bash
# Build the release bundle that install.sh downloads, for this architecture.
#
#   contrib/background-selector/make-bundle.sh path/to/omarchy-ttfx-layer VERSION out/
#
# The renderer comes from omarchy-ttfx-layer, built with --no-default-features.

set -euo pipefail

renderer=${1:?renderer binary}
version=${2:?version}
out=${3:?output directory}
[[ -x $renderer ]] || { echo "make-bundle: $renderer is not an executable" >&2; exit 1; }
# A default-features build links GTK 4 and, through it, ~70 more libraries
# (GStreamer, CUPS, Vulkan, ICU...) that no scene or preview uses: every
# running TTFx scene pays ~8 MB of PSS and ~60 ms more to its first frame on
# a 2012 Mac mini. v0.7.4 shipped such a build; refuse it.
if command -v readelf >/dev/null; then
  if readelf -d "$renderer" 2>/dev/null | grep -qE '\(NEEDED\).*\[lib(gtk-4|gtk4-layer-shell|vte-2\.91-gtk4)\.so'; then
    echo "make-bundle: $renderer links GTK 4; build it with: cargo build --release --frozen --no-default-features" >&2
    exit 1
  fi
else
  echo "make-bundle: readelf not found; cannot check that the renderer was built without GTK" >&2
  exit 1
fi
root=$(cd "$(dirname "$0")/../.." && pwd)
here=$root/contrib/background-selector
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
b=$work/bundle

mkdir -p "$b/selector" "$b/sources" "$out"
make -s -C "$root" all
# The selector card shader is committed compiled; all rebuilds it when qsb exists.
[[ -f $here/live-preview/shaders/morphcard.frag.qsb ]] || { echo "make-bundle: missing morphcard.frag.qsb" >&2; exit 1; }
make -s -C "$root" install-core DESTDIR="$b/ambient" PREFIX=
# Ensure the native SVG and video renderer binaries are present.
if [[ -x $root/build/omarchy-ambient-svg ]]; then
  install -Dm755 "$root/build/omarchy-ambient-svg" "$b/ambient/lib/omarchy-ambient/svg/omarchy-ambient-svg"
  strip "$b/ambient/lib/omarchy-ambient/svg/omarchy-ambient-svg" 2>/dev/null || true
fi
# The native GLES renderer of crystal-drift and signal-field.
if [[ -x $root/build/omarchy-ambient-gl ]]; then
  install -Dm755 "$root/build/omarchy-ambient-gl" "$b/ambient/lib/omarchy-ambient/gl/omarchy-ambient-gl"
  strip "$b/ambient/lib/omarchy-ambient/gl/omarchy-ambient-gl" 2>/dev/null || true
fi
if [[ -x $root/build/omarchy-ambient-video ]]; then
  install -Dm755 "$root/build/omarchy-ambient-video" "$b/ambient/lib/omarchy-ambient/video/omarchy-ambient-video"
  strip "$b/ambient/lib/omarchy-ambient/video/omarchy-ambient-video" 2>/dev/null || true
fi
# The zero-GL engine beside it: the sources' run script prefers it and it
# hands over to omarchy-ambient-video by itself.
if [[ -x $root/build/omarchy-ambient-vdirect ]]; then
  install -Dm755 "$root/build/omarchy-ambient-vdirect" "$b/ambient/lib/omarchy-ambient/video/omarchy-ambient-vdirect"
  strip "$b/ambient/lib/omarchy-ambient/video/omarchy-ambient-vdirect" 2>/dev/null || true
fi
if [[ -x $root/build/omarchy-ambient-wpe ]]; then
  install -Dm755 "$root/build/omarchy-ambient-wpe" "$b/ambient/lib/omarchy-ambient/web/omarchy-ambient-wpe"
  strip "$b/ambient/lib/omarchy-ambient/web/omarchy-ambient-wpe" 2>/dev/null || true
fi
# install-core already placed the QML runner and its module.
strip "$b/ambient/lib/omarchy-ambient/omarchy-ambient-qml" 2>/dev/null || true
[[ -x $root/build/omarchy-ambient-jsgl ]] || { echo "make-bundle: missing omarchy-ambient-jsgl (install javascriptcoregtk-4.1, cairo, pango, libxml2, libxkbcommon)" >&2; exit 1; }
if readelf -d "$root/build/omarchy-ambient-jsgl" 2>/dev/null | grep -qE '\(NEEDED\).*\[lib(webkit|gtk|gdk|gstreamer|pipewire|pulse|python)'; then
  echo "make-bundle: omarchy-ambient-jsgl unexpectedly links browser/audio/python libraries" >&2
  exit 1
fi
install -Dm755 "$root/build/omarchy-ambient-jsgl" "$b/ambient/lib/omarchy-ambient/web/omarchy-ambient-jsgl"
strip "$b/ambient/lib/omarchy-ambient/web/omarchy-ambient-jsgl" 2>/dev/null || true
[[ -x $root/build/omarchy-ambient-web ]] || { echo "make-bundle: missing omarchy-ambient-web (install webkit2gtk-4.1 development files)" >&2; exit 1; }
install -Dm755 "$root/build/omarchy-ambient-web" "$b/ambient/lib/omarchy-ambient/web/omarchy-ambient-web"
strip "$b/ambient/lib/omarchy-ambient/web/omarchy-ambient-web" 2>/dev/null || true
if [[ -f $root/build/gst/libgstambientautoaudio.so ]]; then
  install -Dm755 "$root/build/gst/libgstambientautoaudio.so" "$b/ambient/lib/omarchy-ambient/web/gst/libgstambientautoaudio.so"
  strip "$b/ambient/lib/omarchy-ambient/web/gst/libgstambientautoaudio.so" 2>/dev/null || true
fi
cp "$renderer" "$b/selector/omarchy-ttfx-layer"
install -Dm755 "$root/build/omarchy-ambient-selector" "$b/selector/omarchy-ambient-selector"
strip "$b/selector/omarchy-ambient-selector" 2>/dev/null || true
cp "$here/catalog.json" "$b/selector/"
# The scenes the carousel offers; install.sh copies them beside the user's sources.
for dir in "$root"/sources/*/; do
  case $(basename "$dir") in amiga | screensaver | ttfx | vibes | video) continue ;; esac
  if [[ -f $dir/scene.svg && -x $root/build/omarchy-ambient-svg ]]; then
    "$root/build/omarchy-ambient-svg" --check "$dir/scene.svg"
  fi
  cp -r "$dir" "$b/sources/"
  # What a scene's shaders are generated from stays in the repository.
  rm -rf "$b/sources/$(basename "$dir")/src"
done
cp -r "$here/posters" "$b/"
mkdir -p "$b/hypr"
cp "$here/ambient-background-selector.lua" "$b/hypr/"
# The shell caches QML by path, so each version loads from its own directory.
mkdir -p "$b/plugin/v$version/bin"
# Service, BackgroundSwitcher, MorphCard, SelectorModel, PreviewGrid and the card shader.
cp "$here"/live-preview/*.qml "$here"/live-preview/*.js "$here/live-preview/manifest.json" "$b/plugin/v$version/"
morph_qsb=$here/live-preview/shaders/morphcard.frag.qsb
[[ -f $root/build/morphcard.frag.qsb ]] && morph_qsb=$root/build/morphcard.frag.qsb
install -Dm644 "$morph_qsb" "$b/plugin/v$version/shaders/morphcard.frag.qsb"
cp "$here/live-preview/bin/list.sh" "$b/plugin/v$version/bin/"
printf '%s\n' '#!/bin/bash' 'exec "$HOME/.local/bin/omarchy-ambient-select" "$@"' >"$b/plugin/v$version/bin/select"
printf '%s\n' '#!/bin/bash' 'exec "${XDG_DATA_HOME:-$HOME/.local/share}/omarchy-ambient/selector/ttfx-ambient-preview" "$@"' >"$b/plugin/v$version/bin/preview-daemon"
chmod 755 "$b/plugin/v$version/bin/select" "$b/plugin/v$version/bin/list.sh" "$b/plugin/v$version/bin/preview-daemon"
# The native preview painter is optional: without it the carousel uses Canvas.
if [[ -f $root/build/native/libambientcells.so ]]; then
  mkdir -p "$b/plugin/v$version/native/AmbientCells"
  cp "$root/build/native/libambientcells.so" "$here/live-preview/native/AmbientCells/qmldir" "$b/plugin/v$version/native/AmbientCells/"
  strip "$b/plugin/v$version/native/AmbientCells/libambientcells.so"
else
  echo "make-bundle: no Qt 6 development files or shader tools, the bundle keeps the Canvas preview" >&2
fi
mv "$b/plugin/v$version/manifest.json" "$b/plugin/"
tmp_manifest=$work/manifest.json.tmp
jq --arg v "$version" '.version = $v | .entryPoints.service = "v\($v)/Service.qml"' \
  "$b/plugin/manifest.json" >"$tmp_manifest"
mv "$tmp_manifest" "$b/plugin/manifest.json"
printf '%s\n' "$version" >"$b/VERSION"

bundle=omarchy-ambient-bundle-$(uname -m).tar.gz
tar -czf "$out/$bundle" -C "$work" bundle
(cd "$out" && sha256sum "$bundle" >>SHA256SUMS)
echo "$out/$bundle"
