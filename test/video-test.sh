#!/bin/bash
# Tests for omarchy-ambient-video, GIF cache, poster extraction, smooth transitions,
# battery poster mode, process blocklist, always-animate, and drm_dpms.h.

source "$(dirname "$0")/lib.sh"

VIDEO_BIN=$ROOT/build/omarchy-ambient-video

assert "sources/video has source.conf and executable run" test -f "$ROOT/sources/video/source.conf" -a -x "$ROOT/sources/video/run"
assert "video source lists outputs=all and background+screensaver placements" \
  bash -c "grep -qx 'outputs=all' '$ROOT/sources/video/source.conf' && grep -q 'screensaver' '$ROOT/sources/video/source.conf'"

# 1. C unit test for shared video/drm_dpms.h
cat >"$scratch/test_drm_dpms.c" <<'EOF'
#include "drm_dpms.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

static void write_file(const char* p, const char* s) {
    FILE* f = fopen(p, "w");
    assert(f != NULL);
    fputs(s, f);
    fclose(f);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const char* root = argv[1];
    char d1[512], d2[512], p[600];
    snprintf(d1, sizeof(d1), "%s/card0-HDMI-A-3", root);
    snprintf(d2, sizeof(d2), "%s/card1-HDMI-A-3", root);
    assert(mkdir(d1, 0755) == 0);
    assert(mkdir(d2, 0755) == 0);

    snprintf(p, sizeof(p), "%s/status", d1); write_file(p, "disconnected\n");
    snprintf(p, sizeof(p), "%s/dpms", d1);   write_file(p, "Off\n");
    snprintf(p, sizeof(p), "%s/status", d2); write_file(p, "connected\n");
    snprintf(p, sizeof(p), "%s/dpms", d2);   write_file(p, "On\n");
    assert(!om_drm_output_is_dpms_off_at(root, "HDMI-A-3"));

    snprintf(p, sizeof(p), "%s/dpms", d2); write_file(p, "Off\n");
    assert(om_drm_output_is_dpms_off_at(root, "HDMI-A-3"));

    snprintf(p, sizeof(p), "%s/dpms", d2); write_file(p, "Standby\n");
    assert(om_drm_output_is_dpms_off_at(root, "HDMI-A-3"));

    snprintf(p, sizeof(p), "%s/dpms", d2); write_file(p, "Suspend\n");
    assert(om_drm_output_is_dpms_off_at(root, "HDMI-A-3"));

    assert(!om_drm_output_is_dpms_off_at(root, "DP-1"));
    assert(!om_drm_output_is_dpms_off_at("/nonexistent-drm-path", "HDMI-A-3"));

    setenv("OMARCHY_AMBIENT_DRM_DPMS", "0", 1);
    assert(!om_drm_output_is_dpms_off_at(root, "HDMI-A-3"));
    return 0;
}
EOF
mkdir -p "$scratch/fake-drm"
assert "drm_dpms.h compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_drm_dpms.c" -o "$scratch/test_drm_dpms"
assert "drm_dpms.h detects Off/Standby/Suspend and ignores disconnected/missing connectors" \
  "$scratch/test_drm_dpms" "$scratch/fake-drm"

# 2. Native omarchy-ambient-video CLI checks (when built)
if [[ -x $VIDEO_BIN ]] && command -v ffmpeg >/dev/null 2>&1; then
  ffmpeg -loglevel error -y -f lavfi -i testsrc=duration=0.4:size=320x180:rate=15 -pix_fmt yuv420p "$scratch/sample.mp4"
  ffmpeg -loglevel error -y -f lavfi -i testsrc=duration=0.4:size=160x90:rate=10 "$scratch/sample.gif"
  ffmpeg -loglevel error -y -f lavfi -i color=c=blue:size=160x90:d=0.1 -frames:v 1 "$scratch/still.png"

  assert "omarchy-ambient-video --check accepts mp4" "$VIDEO_BIN" --check "$scratch/sample.mp4"
  assert "omarchy-ambient-video --check accepts gif" "$VIDEO_BIN" --check "$scratch/sample.gif"
  assert "omarchy-ambient-video --check rejects still png" bash -c "! '$VIDEO_BIN' --check '$scratch/still.png' 2>/dev/null"

  export OMARCHY_AMBIENT_VIDEO_CACHE_DIR="$scratch/video-cache"
  mp4_1=$("$VIDEO_BIN" --prepare-gif "$scratch/sample.gif")
  mp4_2=$("$VIDEO_BIN" --prepare-gif "$scratch/sample.gif")
  assert "GIF --prepare-gif creates cached MP4 and hits cache on second call" test -s "$mp4_1" -a "$mp4_1" = "$mp4_2"

  poster_1=$("$VIDEO_BIN" --extract-poster "$scratch/sample.mp4")
  poster_2=$("$VIDEO_BIN" --extract-poster "$scratch/sample.mp4")
  assert "video --extract-poster creates cached PNG and hits cache on second call" test -s "$poster_1" -a "$poster_1" = "$poster_2"
fi

# 3. Phase 2 CLI policies: battery poster, always-animate, blocklist, set-background routing
mock_bin=$scratch/mock-bin
mkdir -p "$mock_bin" "$scratch/state/current" "$scratch/config/omarchy/ambient" "$scratch/run/omarchy-ambient"

cat >"$mock_bin/systemctl" <<'EOF'
#!/bin/bash
echo "systemctl $*" >>"$MOCK_LOG"
[[ $2 == is-active ]] && exit 1
exit 0
EOF
cat >"$mock_bin/systemd-run" <<'EOF'
#!/bin/bash
echo "systemd-run $*" >>"$MOCK_LOG"
exit 0
EOF
cat >"$mock_bin/omarchy-theme-bg-set" <<'EOF'
#!/bin/bash
echo "bg-set $*" >>"$MOCK_LOG"
exit 0
EOF
cat >"$mock_bin/hyprctl" <<'EOF'
#!/bin/bash
if [[ $* == *animations:enabled* ]]; then
  echo '{"int":1}'
else
  echo '[{"name":"eDP-1","dpmsStatus":true,"activeWorkspace":{"id":1}}]'
fi
EOF
cat >"$mock_bin/mock-video" <<'EOF'
#!/bin/bash
echo "mock-video $*" >>"$MOCK_LOG"
exit 0
EOF
chmod +x "$mock_bin"/*

run_amb() {
  MOCK_LOG="$scratch/mock.log" \
  PATH="$mock_bin:$PATH" \
  HOME="$scratch/home" \
  XDG_CONFIG_HOME="$scratch/config" \
  XDG_RUNTIME_DIR="$scratch/run" \
  OMARCHY_AMBIENT_POWER_SUPPLIES="$scratch/power" \
  OMARCHY_AMBIENT_VIDEO_BIN="$mock_bin/mock-video" \
  "$ROOT/bin/omarchy-ambient" "$@"
}

mkdir -p "$scratch/home/.local/state/omarchy/current" "$scratch/power/AC" "$scratch/theme/intros" "$scratch/theme/loops"
echo Mains >"$scratch/power/AC/type"
echo 1 >"$scratch/power/AC/online"

# battery poster mode
run_amb battery --set poster
assert_eq "battery --set poster persists and reports poster" "$(run_amb battery --get)" "poster"

# always-animate toggle
assert_eq "always-animate defaults to off" "$(run_amb always-animate status)" "off"
assert_eq "always-animate on enables flag" "$(run_amb always-animate on)" "on"
assert_eq "always-animate status reads on" "$(run_amb always-animate status)" "on"
assert_eq "always-animate off clears flag" "$(run_amb always-animate off)" "off"

# set-background routing: video -> start video with saved background.conf
printf 'fake-mp4' >"$scratch/theme/clip.mp4"
: >"$scratch/mock.log"
run_amb set-background "$scratch/theme/clip.mp4"
assert "set-background on video starts video unit" grep -q "supervise video $scratch/theme/clip.mp4" "$scratch/mock.log"
assert "set-background on video persists background.conf" grep -q "source=video" "$scratch/config/omarchy/ambient/background.conf"

# set-background routing: still + intros/<stem>.mp4 -> one-shot intro crossfading to still
printf 'fake-still' >"$scratch/theme/dawn.jpg"
printf 'fake-intro' >"$scratch/theme/intros/dawn.mp4"
: >"$scratch/mock.log"
run_amb set-background "$scratch/theme/dawn.jpg"
assert "set-background with theme intro runs --once --mute --to-still" \
  grep -q "mock-video --once --mute --to-still $scratch/theme/dawn.jpg --to-fade-ms 750" "$scratch/mock.log"
assert "set-background with theme intro updates still via omarchy-theme-bg-set" \
  grep -q "bg-set $scratch/theme/dawn.jpg" "$scratch/mock.log"

# set-background routing: still + loops/<stem>.mp4 on AC -> loop video
printf 'fake-still2' >"$scratch/theme/ocean.jpg"
printf 'fake-loop' >"$scratch/theme/loops/ocean.mp4"
: >"$scratch/mock.log"
run_amb set-background "$scratch/theme/ocean.jpg"
assert "set-background with theme loop on AC launches video loop" \
  grep -q "supervise video $scratch/theme/loops/ocean.mp4" "$scratch/mock.log"

# set-background routing: plain still -> stops unit & sets still
printf 'fake-still3' >"$scratch/theme/plain.png"
: >"$scratch/mock.log"
run_amb set-background "$scratch/theme/plain.png"
assert "set-background on plain still runs omarchy-theme-bg-set" \
  grep -q "bg-set $scratch/theme/plain.png" "$scratch/mock.log"

finish_tests
