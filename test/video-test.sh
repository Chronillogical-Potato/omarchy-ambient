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
    assert(argc == 2 || argc == 3);
    const char* root = argv[1];
    if (argc == 3) {
        // OMARCHY_AMBIENT_DRM_DPMS=0, read once at the first check: never off.
        setenv("OMARCHY_AMBIENT_DRM_DPMS", "0", 1);
        assert(!om_drm_output_is_dpms_off_at(root, "HDMI-A-3"));
        return 0;
    }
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
    return 0;
}
EOF
mkdir -p "$scratch/fake-drm"
assert "drm_dpms.h compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_drm_dpms.c" -o "$scratch/test_drm_dpms"
assert "drm_dpms.h detects Off/Standby/Suspend and ignores disconnected/missing connectors" \
  "$scratch/test_drm_dpms" "$scratch/fake-drm"
assert "OMARCHY_AMBIENT_DRM_DPMS=0 turns the DPMS check off" \
  "$scratch/test_drm_dpms" "$scratch/fake-drm" disabled

# 1b. The per-frame check keeps its sysfs files open and re-reads them with
# pread: no open/opendir per call, an answer reused for 500 ms, and a forced
# read whenever the caller has a cue.
cat >"$scratch/test_drm_cache.c" <<'EOF'
#include "drm_dpms.h"
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

static void write_file(const char* p, const char* s) {
    FILE* f = fopen(p, "w");
    assert(f != NULL);
    fputs(s, f);
    fclose(f);
}

static int open_fds(void) {
    int n = 0;
    DIR* d = opendir("/proc/self/fd");
    assert(d != NULL);
    while (readdir(d)) n++;
    closedir(d);
    return n;
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const char* root = argv[1];
    char dir[512], status[600], dpms[600];
    snprintf(dir, sizeof(dir), "%s/card1-eDP-1", root);
    assert(mkdir(dir, 0755) == 0);
    snprintf(status, sizeof(status), "%s/status", dir);
    snprintf(dpms, sizeof(dpms), "%s/dpms", dir);
    write_file(status, "connected\n");
    write_file(dpms, "On\n");
    setenv("OMARCHY_AMBIENT_DRM_ROOT", root, 1);

    assert(!om_drm_output_is_dpms_off("eDP-1"));
    int fds = open_fds();
    for (int i = 0; i < 1000; i++) assert(!om_drm_output_is_dpms_off("eDP-1"));
    assert(open_fds() == fds);  // nothing opened, nothing leaked

    // A blanked connector: the per-frame answer may lag by up to 500 ms...
    write_file(dpms, "Off\n");
    assert(!om_drm_output_is_dpms_off("eDP-1"));
    // ...a forced read sees it at once, through the same cached fds...
    assert(om_drm_output_is_dpms_off_force("eDP-1"));
    assert(open_fds() == fds);
    // ...and so does the per-frame check once 500 ms have passed.
    write_file(dpms, "On\n");
    assert(om_drm_output_is_dpms_off("eDP-1"));
    usleep(550 * 1000);
    assert(!om_drm_output_is_dpms_off("eDP-1"));

    // A disconnected status still wins over a stale dpms value.
    write_file(status, "disconnected\n");
    write_file(dpms, "Off\n");
    assert(!om_drm_output_is_dpms_off_force("eDP-1"));

    // An output it has not seen is probed at once; one without a connector
    // is never reported off.
    assert(!om_drm_output_is_dpms_off("HDMI-A-9"));
    return 0;
}
EOF
mkdir -p "$scratch/fake-drm-cache"
assert "drm_dpms.h cache compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_drm_cache.c" -o "$scratch/test_drm_cache"
assert "drm_dpms.h re-reads cached fds with pread, holds an answer 500 ms, and forces a fresh read on cue" \
  "$scratch/test_drm_cache" "$scratch/fake-drm-cache"

# 1c. Source-resolution swapchains: the cover-cropped part of a smaller video,
# at the output's own aspect, so the viewport scales it without distortion.
cat >"$scratch/test_source_res.c" <<'EOF'
#include "source_res.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void check(int pw, int ph, int vw, int vh, bool reduced, int ew, int eh) {
    int w = 0, h = 0;
    bool r = om_source_res_buffer_size(pw, ph, vw, vh, &w, &h);
    if (r != reduced || w != ew || h != eh) {
        fprintf(stderr, "%dx%d video %dx%d: got %d %dx%d, want %d %dx%d\n",
                pw, ph, vw, vh, r, w, h, reduced, ew, eh);
        assert(0);
    }
    // Never distorted: the buffer keeps the output's aspect within a pixel.
    assert(fabs((double)w / h - (double)pw / ph) < 1.0 / h + 1.0 / w + 1e-9);
    if (reduced) assert(w % 2 == 0 && h % 2 == 0);  // even sides for 4:2:0
}

int main(void) {
    check(2560, 1600, 1920, 1080, true, 1728, 1080);   // 1080p on a 16:10 MacBook: -54%
    check(3456, 2234, 1920, 1080, true, 1672, 1080);   // 1080p on an M2 Pro panel: -77%, even sides
    check(1920, 1080, 1280, 720, true, 1280, 720);     // 720p on 1080p, same aspect
    check(2560, 1600, 1080, 1920, true, 1080, 676);    // a portrait clip: its width bounds it, even sides
    check(2560, 1600, 3840, 2160, false, 2560, 1600);  // 4K: already enough detail
    check(1920, 1080, 1920, 1080, false, 1920, 1080);  // same size
    check(1920, 1080, 1860, 1050, false, 1920, 1080);  // within 5%: not worth scaling
    check(1920, 1080, 0, 0, false, 1920, 1080);        // size not known yet
    return 0;
}
EOF
assert "source_res.h compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_source_res.c" -o "$scratch/test_source_res" -lm
assert "source-resolution swapchains keep the output's aspect and only ever shrink" "$scratch/test_source_res"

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

# 2b. omarchy-ambient-vdirect: the zero-GL engine. Its pure math first.
cat >"$scratch/test_vdirect_util.c" <<'EOF'
#include "vdirect_util.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static int dropped;
static void drop(OmVdCacheEntry* e, void* ud) { (void)ud; e->frame = NULL; dropped++; }

static bool near(double a, double b) { return fabs(a - b) < 1e-6; }

int main(void) {
    // Cover crop: 1920x1080 inside a 1920x1088 surface on a 16:10 panel keeps
    // the full height and crops the sides; on 16:9 it is the whole picture.
    OmVdRect r = om_vd_cover_crop(0, 0, 1920, 1080, 1440, 900);
    assert(near(r.h, 1080) && near(r.w, 1728) && near(r.x, 96) && near(r.y, 0));
    r = om_vd_cover_crop(0, 0, 1920, 1080, 1920, 1080);
    assert(near(r.x, 0) && near(r.y, 0) && near(r.w, 1920) && near(r.h, 1080));
    r = om_vd_cover_crop(0, 0, 1080, 1920, 1920, 1080);  // portrait clip: top and bottom go
    assert(near(r.w, 1080) && near(r.h, 607.5) && near(r.y, 656.25));
    r = om_vd_cover_crop(8, 4, 1920, 1080, 1920, 1080);  // a cropped picture keeps its offset
    assert(near(r.x, 8) && near(r.y, 4));

    // wl_fixed source never leaves the buffer, even by 1/256 px.
    int32_t fx[4];
    assert(om_vd_rect_to_fixed(om_vd_cover_crop(0, 0, 1920, 1080, 3456, 2234), 1920, 1088, fx));
    assert(fx[0] >= 0 && fx[1] >= 0 && fx[0] + fx[2] <= 1920 * 256 && fx[1] + fx[3] <= 1088 * 256);
    OmVdRect over = { 0.3, 0.7, 1920.0, 1088.0 };
    assert(om_vd_rect_to_fixed(over, 1920, 1088, fx));
    assert(fx[0] + fx[2] <= 1920 * 256 && fx[1] + fx[3] <= 1088 * 256);
    assert(!om_vd_rect_to_fixed(over, 0, 1088, fx));
    OmVdRect tiny = { 0, 0, 0.5, 0.5 };
    assert(!om_vd_rect_to_fixed(tiny, 16, 16, fx));

    // Damage in logical coordinates lands on the buffer pixels it samples.
    OmVdRect src = { 96, 0, 1728, 1080 };
    OmVdIRect out;
    assert(om_vd_map_damage(src, 1440, 900, (OmVdIRect){ 0, 0, 1440, 900 }, &out));
    assert(out.x == 96 && out.y == 0 && out.w == 1728 && out.h == 1080);
    assert(om_vd_map_damage(src, 1440, 900, (OmVdIRect){ 720, 450, 10, 10 }, &out));
    assert(out.x == 960 && out.y == 540 && out.w == 12 && out.h == 12);
    assert(!om_vd_map_damage(src, 1440, 900, (OmVdIRect){ 0, 0, 0, 10 }, &out));
    OmVdIRect vis[2] = { { 0, 0, 720, 900 }, { 720, 0, 72, 90 } };
    assert(near(om_vd_visible_fraction(vis, 2, 1440, 900), 0.505));
    assert(near(om_vd_visible_fraction(vis, 0, 1440, 900), 0.0));

    // The presentation clock runs on across loops: 2 s file, 30 fps.
    OmVdLoopClock c;
    om_vd_loop_init(&c);
    double last = -1, dur = 1.0 / 30.0;
    for (int pass = 0; pass < 3; pass++) {
        for (int i = 0; i < 60; i++) {
            double p = om_vd_loop_map(&c, 0.033 + i * dur, dur);  // a file that starts at 33 ms
            assert(p > last);                                     // strictly monotonic
            if (i == 0 && pass > 0) assert(near(p - last, dur));  // no freeze, no jump at the seam
            last = p;
        }
        om_vd_loop_wrap(&c);
    }
    assert(c.passes == 3 && near(last, 3 * 2.0 - dur));
    om_vd_loop_init(&c);
    assert(near(om_vd_loop_map(&c, 5.0, dur), 0.0));
    assert(near(om_vd_loop_map(&c, 4.9, dur), 0.0));  // a stray early timestamp never runs it back

    // Integer divisors, never a 3:2 cadence.
    assert(om_vd_frame_divisor(60, 30) == 2);
    assert(om_vd_frame_divisor(59.94, 30) == 2);
    assert(om_vd_frame_divisor(30, 20) == 2);
    assert(om_vd_frame_divisor(24, 20) == 2);
    assert(om_vd_frame_divisor(30, 30) == 1);
    assert(om_vd_frame_divisor(25, 30) == 1);
    assert(om_vd_frame_divisor(120, 20) == 6);
    assert(om_vd_frame_divisor(30, 0) == 1);

    // Right-sized H.264 pools: level 4.0/4.1 1080p holds 4 references.
    assert(om_vd_h264_dpb_frames(40, 1920, 1088) == 4);
    assert(om_vd_h264_dpb_frames(42, 1920, 1080) == 4);
    assert(om_vd_h264_dpb_frames(31, 1280, 720) == 5);
    assert(om_vd_h264_dpb_frames(51, 1920, 1080) == 16);
    assert(om_vd_slim_pool_size(true, 41, 1920, 1088, 4) == 9);
    assert(om_vd_slim_pool_size(true, 31, 1280, 720, 4) == 10);
    assert(om_vd_slim_pool_size(true, 50, 1920, 1088, 4) == 0);   // above 4.2: library default
    assert(om_vd_slim_pool_size(true, 41, 3840, 2160, 4) == 0);   // above 1080p
    assert(om_vd_slim_pool_size(false, 41, 1920, 1088, 4) == 0);  // HEVC/VP9: default
    assert(om_vd_slim_pool_size(true, 0, 1920, 1088, 4) == 0);    // unknown level

    // Pools by codec, from the stream's own reference count when it is known.
    assert(om_vd_pool_size(OM_VD_CODEC_H264, 41, 0, 0, 1920, 1088, 4) == 9);   // level 4.1 DPB: 4
    assert(om_vd_pool_size(OM_VD_CODEC_H264, 41, 3, 2, 1920, 1088, 4) == 9);   // refs+reorder capped by the level
    assert(om_vd_pool_size(OM_VD_CODEC_H264, 51, 1, 0, 1920, 1088, 4) == 7);   // level 5.1 with one ref: 2, not 16
    assert(om_vd_pool_size(OM_VD_CODEC_H264, 51, 4, 2, 1920, 1088, 1) == 8);   // VideoProc: one spare
    assert(om_vd_pool_size(OM_VD_CODEC_HEVC, 120, 0, 0, 1920, 1088, 4) == 11); // HEVC 4.0 1080p: MaxDpbSize 6
    assert(om_vd_pool_size(OM_VD_CODEC_HEVC, 150, 0, 0, 1920, 1080, 4) == 21); // HEVC 5.0 1080p: 16
    assert(om_vd_pool_size(OM_VD_CODEC_HEVC, 150, 4, 2, 1920, 1080, 4) == 11); // ...or what the stream holds
    assert(om_vd_pool_size(OM_VD_CODEC_VP9, 0, 0, 0, 1920, 1080, 4) == 13);    // VP9: eight reference slots
    assert(om_vd_pool_size(OM_VD_CODEC_VP9, 0, 0, 0, 1920, 1080, 1) == 10);
    assert(om_vd_pool_size(OM_VD_CODEC_OTHER, 41, 4, 0, 1920, 1080, 4) == 0);  // unknown codec: library default
    assert(om_vd_pool_size(OM_VD_CODEC_AV1, 0, 0, 0, 1920, 1080, 4) == 13);    // AV1: eight reference slots
    assert(om_vd_pool_size(OM_VD_CODEC_AV1, 0, 0, 0, 3840, 2160, 1) == 10);
    assert(om_vd_pool_size(OM_VD_CODEC_AV1, 0, 0, 0, 0, 0, 4) == 0);
    assert(om_vd_pool_size(OM_VD_CODEC_H264, 0, 0, 0, 1920, 1088, 4) == 0);    // nothing known
    assert(om_vd_pool_size(OM_VD_CODEC_H264, 41, 4, 0, 0, 0, 4) == 0);         // size not known yet

    // Omarchy's 4K theme loop (1-synth-scape.mp4: High@6.0, 3840x2720, SPS
    // max_num_ref_frames 16, no reordering, every P frame a reference): 23
    // surfaces by the DPB, 19 once the held frames count inside it.
    assert(om_vd_pool_size(OM_VD_CODEC_H264, 60, 16, 0, 3840, 2720, 6) == 23);
    assert(om_vd_pool_overlap(23, OM_VD_CODEC_H264, 16, 0, 6) == 19);
    assert(om_vd_pool_overlap(om_vd_pool_size(OM_VD_CODEC_H264, 60, 16, 0, 3840, 2720, 5), OM_VD_CODEC_H264, 16, 0, 5) == 19);
    assert(om_vd_pool_overlap(9, OM_VD_CODEC_H264, 4, 0, 6) == 9);      // fewer refs than held frames: no overlap
    assert(om_vd_pool_overlap(23, OM_VD_CODEC_H264, 16, 2, 6) == 23);   // B-frames: held frames leave the DPB
    assert(om_vd_pool_overlap(21, OM_VD_CODEC_HEVC, 16, 0, 4) == 21);   // HEVC's RPS drops references early
    assert(om_vd_pool_overlap(18, OM_VD_CODEC_H264, 16, 0, 1) == 18);   // VideoProc's one spare: nothing to save
    assert(om_vd_pool_overlap(0, OM_VD_CODEC_H264, 16, 0, 6) == 0);     // library default stays
    assert(om_vd_pool_overlap(23, OM_VD_CODEC_H264, 16, 0, 6) > 16);    // never below the DPB itself

    // A right-sized pool is given up on ENOMEM at once, otherwise after 3 errors in a row.
    assert(!om_vd_slim_pool_should_fail(1, false) && !om_vd_slim_pool_should_fail(2, false));
    assert(om_vd_slim_pool_should_fail(3, false) && om_vd_slim_pool_should_fail(1, true));

    // i965 named up front on Sandy Bridge, Ivy Bridge and Haswell only.
    assert(om_vd_intel_prefers_i965(0x8086, 0x0166));   // HD 4000 (Mac mini 2012)
    assert(om_vd_intel_prefers_i965(0x8086, 0x0a26));   // Haswell ULT
    assert(om_vd_intel_prefers_i965(0x8086, 0x0d26));   // Haswell Iris Pro
    assert(om_vd_intel_prefers_i965(0x8086, 0x162b));   // Broadwell Iris 6100 (MacBook Pro 2015): i965, not C++ iHD
    assert(om_vd_intel_prefers_i965(0x8086, 0x1616));   // Broadwell HD 5500
    assert(om_vd_intel_prefers_i965(0x8086, 0x22b1));   // Braswell HD 405
    assert(!om_vd_intel_prefers_i965(0x8086, 0x2200));  // outside Cherry View's graphics IDs
    assert(!om_vd_intel_prefers_i965(0x8086, 0x1916));  // Skylake: iHD
    assert(!om_vd_intel_prefers_i965(0x8086, 0x0f31));  // Bay Trail aside
    assert(!om_vd_intel_prefers_i965(0x8086, 0x3e9b));  // Coffee Lake: iHD
    assert(!om_vd_intel_prefers_i965(0x1002, 0x0166));  // not Intel

    // Low-RAM mode on its own at 2.5 GiB or less.
    assert(om_vd_low_ram(1900, 2560) && om_vd_low_ram(2560, 2560));
    assert(!om_vd_low_ram(7800, 2560) && !om_vd_low_ram(0, 2560));

    // Low-RAM cover-preserving downscale policy (4K onto 1080p).
    int dw = 0, dh = 0;
    assert(om_vd_downscale_size(3840, 2720, 1920, 1080, &dw, &dh) && dw == 1920 && dh == 1360);
    assert(om_vd_downscale_size(3840, 2160, 1920, 1080, &dw, &dh) && dw == 1920 && dh == 1080);
    assert(!om_vd_downscale_size(1920, 1080, 1920, 1080, &dw, &dh));
    assert(!om_vd_downscale_size(1536, 1024, 1920, 1080, &dw, &dh));
    // Loops >1.5x output pixels downscale on low RAM; high RAM or --allow-4k never do.
    assert(om_vd_should_downscale(true, false, false, 3840, 2720, 1920, 1080, &dw, &dh) && dw == 1920 && dh == 1360);
    assert(om_vd_should_downscale(true, false, false, 2560, 1440, 1920, 1080, &dw, &dh) && dw == 1920 && dh == 1080);
    assert(!om_vd_should_downscale(false, false, false, 3840, 2720, 1920, 1080, &dw, &dh));
    assert(!om_vd_should_downscale(true, true, false, 3840, 2720, 1920, 1080, &dw, &dh));
    assert(!om_vd_should_downscale(true, false, false, 1920, 1080, 1920, 1080, &dw, &dh));
    // One-shot intros: 1440p plays immediately; true 4K (>2.5x) downscales.
    assert(!om_vd_should_downscale(true, false, true, 2560, 1440, 1920, 1080, &dw, &dh));
    assert(om_vd_should_downscale(true, false, true, 3840, 2160, 1920, 1080, &dw, &dh) && dw == 1920 && dh == 1080);

    // One wl_buffer per surface, held until released, expired by the watchdog.
    static OmVdCache cache;
    int a = 1, b = 2, fa = 3, fb = 4;
    OmVdCacheEntry* ea = om_vd_cache_add(&cache, 7, &a);
    OmVdCacheEntry* eb = om_vd_cache_add(&cache, 9, &b);
    assert(ea && eb && !om_vd_cache_add(&cache, 7, &a));  // exported once
    assert(om_vd_cache_find(&cache, 9) == eb && om_vd_cache_find_buffer(&cache, &a) == ea);
    ea->frame = &fa; ea->busy = true; ea->busy_since = 10.0;
    eb->frame = &fb; eb->busy = true; eb->busy_since = 10.0;
    assert(om_vd_cache_held(&cache) == 2);
    assert(om_vd_cache_expire(&cache, 11.0, 1.5, NULL, drop, NULL) == 0);
    assert(om_vd_cache_expire(&cache, 11.6, 1.5, &b, drop, NULL) == 1);  // the one on screen stays
    assert(dropped == 1 && !ea->busy && !ea->frame && eb->busy && eb->frame == &fb);
    for (uint32_t k = 100; k < 100 + OM_VD_CACHE_MAX - 2; k++) assert(om_vd_cache_add(&cache, k, &a));
    assert(!om_vd_cache_add(&cache, 5000, &a));  // full
    ea->used = false;
    assert(om_vd_cache_add(&cache, 5000, &a) == ea);  // a freed slot is reused

    // Path choice and the compositor's caps.
    assert(om_vd_choose_path(OM_VD_REQ_AUTO, true, true, true) == OM_VD_PATH_NV12);
    assert(om_vd_choose_path(OM_VD_REQ_AUTO, false, true, true) == OM_VD_PATH_VPP);
    assert(om_vd_choose_path(OM_VD_REQ_AUTO, true, false, true) == OM_VD_PATH_VPP);
    assert(om_vd_choose_path(OM_VD_REQ_AUTO, false, true, false) == OM_VD_PATH_NONE);  // M2 Pro without the plugin
    assert(om_vd_choose_path(OM_VD_REQ_AUTO, true, true, false) == OM_VD_PATH_NV12);   // M2 Pro with it
    assert(om_vd_choose_path(OM_VD_REQ_NV12, false, true, true) == OM_VD_PATH_NV12);
    assert(om_vd_choose_path(OM_VD_REQ_NV12, true, false, true) == OM_VD_PATH_NONE);
    assert(om_vd_choose_path(OM_VD_REQ_VPP, true, true, false) == OM_VD_PATH_NONE);
    assert(om_vd_parse_backend("auto") == OM_VD_REQ_AUTO && om_vd_parse_backend(NULL) == OM_VD_REQ_AUTO);
    assert(om_vd_parse_backend("nv12") == OM_VD_REQ_NV12 && om_vd_parse_backend("vaapi-vpp") == OM_VD_REQ_VPP);
    assert(om_vd_parse_backend("gl") == -1);
    assert(om_vd_caps_flag("rects=1 nv12_ext=1 version=3", "nv12_ext"));
    assert(om_vd_caps_flag("{\"nv12_ext\": true}", "nv12_ext"));
    assert(!om_vd_caps_flag("nv12_ext=0", "nv12_ext"));
    assert(!om_vd_caps_flag("nv12_ext=10", "nv12_ext"));
    assert(!om_vd_caps_flag("no_nv12_ext=1", "nv12_ext"));
    assert(!om_vd_caps_flag("unknown request", "nv12_ext"));
    assert(!om_vd_caps_flag(NULL, "nv12_ext"));
    assert(om_vd_caps_flag("nv12_ext=1 p010_ext=1", "p010_ext") && !om_vd_caps_flag("nv12_ext=1", "p010_ext"));

    // VideoProc ring at the largest output's cover size: 4K on 1080p converts
    // (and scales) into 1080p surfaces; a video smaller than the output keeps its size.
    om_vd_vpp_target_size(3840, 2160, 1920, 1080, &dw, &dh);
    assert(dw == 1920 && dh == 1080);

    // NV12/P010 dmabuf logical dimensions: trim macroblock padding (1088 -> 1080)
    // when top/left crop is zero so GL_CLAMP_TO_EDGE never samples green padding rows.
    int bw = 0, bh = 0;
    om_vd_dmabuf_dims(1920, 1088, (OmVdRect){ 0, 0, 1920, 1080 }, &bw, &bh);
    assert(bw == 1920 && bh == 1080);
    // Odd visible dimensions round up to even (4:2:0 invariant), clamped to coded size.
    om_vd_dmabuf_dims(1920, 1088, (OmVdRect){ 0, 0, 1919, 1079 }, &bw, &bh);
    assert(bw == 1920 && bh == 1080);
    // Non-zero top/left crop preserves coded dimensions for wp_viewport source cropping.
    om_vd_dmabuf_dims(1920, 1088, (OmVdRect){ 8, 4, 1904, 1072 }, &bw, &bh);
    assert(bw == 1920 && bh == 1088);
    // Exact-size surfaces pass through unchanged.
    om_vd_dmabuf_dims(3840, 2160, (OmVdRect){ 0, 0, 3840, 2160 }, &bw, &bh);
    assert(bw == 3840 && bh == 2160);
    om_vd_vpp_target_size(3840, 2720, 1920, 1080, &dw, &dh);
    assert(dw == 1920 && dh == 1360);  // cover: the wider axis keeps 1:1
    om_vd_vpp_target_size(1280, 720, 1920, 1080, &dw, &dh);
    assert(dw == 1280 && dh == 720);
    om_vd_vpp_target_size(1920, 1080, 1920, 1080, &dw, &dh);
    assert(dw == 1920 && dh == 1080);
    om_vd_vpp_target_size(3840, 2160, 0, 0, &dw, &dh);  // outputs not known yet: the video's own
    assert(dw == 3840 && dh == 2160);

    // Visible rectangle of a hwaccel frame: only right/bottom crops are applied by libavcodec.
    OmVdRect vr = om_vd_visible_rect(1920, 1080, 0, 0);
    assert(near(vr.x, 0) && near(vr.y, 0) && near(vr.w, 1920) && near(vr.h, 1080));
    vr = om_vd_visible_rect(1920, 1088, 0, 8);
    assert(near(vr.y, 8) && near(vr.w, 1920) && near(vr.h, 1080));
    vr = om_vd_visible_rect(1928, 1080, 8, 0);
    assert(near(vr.x, 8) && near(vr.w, 1920));
    vr = om_vd_visible_rect(16, 16, 32, 0);  // a nonsensical crop: the whole frame
    assert(near(vr.x, 0) && near(vr.w, 16));

    // Export layouts: composed and separate NV12, P010 (10-bit), BGRX by VA name.
    assert(om_vd_two_layer_fmt(DRMF_R8, DRMF_GR88) == DRMF_NV12);
    assert(om_vd_two_layer_fmt(DRMF_R8, DRMF_RG88) == DRMF_NV12);
    assert(om_vd_two_layer_fmt(DRMF_R16, DRMF_GR1616) == DRMF_P010);
    assert(om_vd_two_layer_fmt(DRMF_R16, DRMF_RG1616) == DRMF_P010);
    assert(om_vd_two_layer_fmt(DRMF_R8, DRMF_GR1616) == 0);
    assert(om_vd_two_layer_fmt(DRMF_R16, DRMF_GR88) == 0);
    assert(om_vd_single_layer_fmt(DRMF_P010, 0) == DRMF_P010);
    assert(om_vd_single_layer_fmt(DRMF_NV12, 0) == DRMF_NV12);
    assert(om_vd_single_layer_fmt(OM_VD_VA_BGRX, 0) == DRMF_XRGB8888);
    assert(om_vd_single_layer_fmt(OM_VD_VA_BGRA, 0) == DRMF_XRGB8888);
    assert(om_vd_single_layer_fmt(DRMF_BGRX8888, DRMF_XRGB8888) == DRMF_XRGB8888);
    assert(om_vd_single_layer_fmt(DRMF_BGRA8888, DRMF_XRGB8888) == DRMF_XRGB8888);
    assert(om_vd_single_layer_fmt(DRMF_BGRX8888, 0) == DRMF_BGRX8888);
    assert(om_vd_single_layer_fmt(DRMF_ARGB8888, 0) == DRMF_XRGB8888);
    assert(om_vd_single_layer_fmt(0, DRMF_XRGB8888) == DRMF_XRGB8888);
    assert(om_vd_single_layer_fmt(0, 0) == 0);
    assert(DRMF_P010 == 0x30313050u && DRMF_R16 == 0x20363152u && DRMF_GR1616 == 0x32335247u);

    // Modifiers: a surface's own only when the compositor lists that exact pair.
    const uint64_t y_tiled = 0x0100000000000002ULL;  // I915_FORMAT_MOD_Y_TILED
    OmVdFmod fm[] = { { DRMF_XRGB8888, DRM_MOD_LINEAR }, { DRMF_XRGB8888, DRM_MOD_INVALID },
                      { DRMF_NV12, y_tiled }, { DRMF_P010, DRM_MOD_LINEAR } };
    int nfm = (int)(sizeof(fm) / sizeof(fm[0]));
    assert(om_vd_fmod_listed(fm, nfm, DRMF_NV12, y_tiled));
    assert(!om_vd_fmod_listed(fm, nfm, DRMF_XRGB8888, y_tiled));  // Gen7 i965 BGRX: Y-tiled not listed
    assert(om_vd_fmt_listed(fm, nfm, DRMF_XRGB8888) && !om_vd_fmt_listed(fm, nfm, DRMF_R8));
    uint64_t tries[2];
    assert(om_vd_mod_tries(fm, nfm, DRMF_XRGB8888, y_tiled, false, tries) == 1 && tries[0] == DRM_MOD_INVALID);
    assert(om_vd_mod_tries(fm, nfm, DRMF_XRGB8888, DRM_MOD_LINEAR, false, tries) == 2 &&
           tries[0] == DRM_MOD_LINEAR && tries[1] == DRM_MOD_INVALID);
    assert(om_vd_mod_tries(fm, nfm, DRMF_XRGB8888, DRM_MOD_LINEAR, true, tries) == 1);  // refused once: not again
    assert(om_vd_mod_tries(fm, nfm, DRMF_NV12, y_tiled, false, tries) == 2 && tries[0] == y_tiled);
    assert(om_vd_mod_tries(fm, nfm, DRMF_NV12, DRM_MOD_INVALID, false, tries) == 1);

    // create_immed: NV12 with the plugin; P010 only when it is known to import.
    assert(om_vd_yuv_immed_ok(DRMF_NV12, true, true, false));
    assert(om_vd_yuv_immed_ok(DRMF_P010, true, true, true));
    assert(!om_vd_yuv_immed_ok(DRMF_P010, true, true, false));
    assert(!om_vd_yuv_immed_ok(DRMF_NV12, false, true, true) && !om_vd_yuv_immed_ok(DRMF_NV12, true, false, true));
    assert(!om_vd_yuv_immed_ok(DRMF_XRGB8888, true, true, true));

    // VideoProc slots: the free one used longest ago, never the one on screen.
    bool busy[3] = { false, false, false }, curr[3] = { false, false, false };
    double since[3] = { 0, 0, 0 };
    assert(om_vd_lru_free_slot(busy, since, curr, 3) == 0);
    since[0] = 5.0; since[1] = 3.0; since[2] = 4.0;
    assert(om_vd_lru_free_slot(busy, since, curr, 3) == 1);
    curr[1] = true;
    assert(om_vd_lru_free_slot(busy, since, curr, 3) == 2);
    busy[2] = true;
    assert(om_vd_lru_free_slot(busy, since, curr, 3) == 0);
    busy[0] = true;
    assert(om_vd_lru_free_slot(busy, since, curr, 3) == -1);
    assert(om_vd_lru_free_slot(busy, since, NULL, 3) == 1);

    // Retire ring: two releases in one dispatch both keep their grace.
    OmVdRetire rr = { { NULL, NULL }, 0, 0 };
    int r1 = 1, r2 = 2, r3 = 3;
    assert(om_vd_retire_push(&rr, &r1) == NULL && rr.n == 1);
    assert(om_vd_retire_push(&rr, &r2) == NULL && rr.n == 2);
    assert(om_vd_retire_push(&rr, &r3) == &r1 && rr.n == 2);  // the oldest ages out, FIFO
    assert(om_vd_retire_push(&rr, NULL) == NULL && rr.n == 2);
    assert(om_vd_retire_pop(&rr) == &r2 && om_vd_retire_pop(&rr) == &r3 && om_vd_retire_pop(&rr) == NULL && rr.n == 0);
    // One release deep on a stateless V4L2 decoder, two on Intel's 3D ring.
    assert(om_vd_retire_slots_for("v4l2_request") == 1 && om_vd_retire_slots_for("v4l2-request") == 1);
    assert(om_vd_retire_slots_for("iHD") == 2 && om_vd_retire_slots_for("i965") == 2 && om_vd_retire_slots_for(NULL) == 2);
    assert(om_vd_retire_set_cap(&rr, 1) && om_vd_retire_cap(&rr) == 1);
    assert(om_vd_retire_push(&rr, &r1) == NULL && om_vd_retire_push(&rr, &r2) == &r1 && rr.n == 1);
    assert(!om_vd_retire_set_cap(&rr, 2) && om_vd_retire_cap(&rr) == 1);  // not while a frame retires
    assert(om_vd_retire_pop(&rr) == &r2 && rr.n == 0);
    assert(!om_vd_retire_set_cap(&rr, 0) && !om_vd_retire_set_cap(&rr, 3));
    assert(om_vd_retire_set_cap(&rr, 2) && om_vd_retire_cap(&rr) == 2);

    // Lazy Wayland reads: steady playback wakes for the frame timer only.
    assert(!om_vd_wl_wake_wanted(0.040, false, false, false, true, false, false));
    assert(om_vd_wl_wake_wanted(0, false, false, false, true, false, false));      // disarmed: paused, blocked
    assert(om_vd_wl_wake_wanted(0.5, false, false, false, true, false, false));    // a slow clip: releases in time
    assert(om_vd_wl_wake_wanted(0.040, true, false, false, true, false, false));   // stalled
    assert(om_vd_wl_wake_wanted(0.040, false, true, false, true, false, false));   // backpressure
    assert(om_vd_wl_wake_wanted(0.040, false, false, true, true, false, false));   // a fade
    assert(om_vd_wl_wake_wanted(0.040, false, false, false, false, false, false)); // frame 1 not shown
    assert(om_vd_wl_wake_wanted(0.040, false, false, false, true, true, false));   // a frame callback
    assert(om_vd_wl_wake_wanted(0.040, false, false, false, true, false, true));   // configured, not mapped

    // GIFs by signature.
    assert(om_vd_is_gif_magic((const unsigned char*)"GIF89a....", 10));
    assert(om_vd_is_gif_magic((const unsigned char*)"GIF87a", 6));
    assert(!om_vd_is_gif_magic((const unsigned char*)"GIF88a", 6));
    assert(!om_vd_is_gif_magic((const unsigned char*)"GIF8", 4));
    assert(!om_vd_is_gif_magic((const unsigned char*)"\x00\x00\x00\x18" "ftypmp42", 12));

    // Fallback arguments: vdirect-only options go, a cached copy replaces the video.
    char* av[] = { "vdirect", "--output", "DP-1", "--backend", "vpp", "--loop", "--low-ram", "--mute",
                   "/v/4k.mp4", "--no-fallback", NULL };
    char* outv[12];
    int nout = om_vd_fallback_argv(10, av, 8, "/c/scale.mp4", "video", outv);
    assert(nout == 5 && !strcmp(outv[0], "video") && !strcmp(outv[1], "--output") && !strcmp(outv[2], "DP-1") &&
           !strcmp(outv[3], "--mute") && !strcmp(outv[4], "/c/scale.mp4") && outv[5] == NULL);
    nout = om_vd_fallback_argv(10, av, 8, NULL, "video", outv);
    assert(nout == 5 && !strcmp(outv[4], "/v/4k.mp4"));
    nout = om_vd_fallback_argv(10, av, 8, "", "video", outv);
    assert(nout == 5 && !strcmp(outv[4], "/v/4k.mp4"));

    // --intro is vdirect's alone: the other engine gets the loop without it.
    char* ai[] = { "vdirect", "--mute", "--intro", "/t/intros/dawn.mp4", "--socket", "/r/v.sock", "--from-still",
                   "/r/prev.ppm", "--loop", "/t/loops/dawn.mp4", NULL };
    char* outi[13];
    nout = om_vd_fallback_argv(10, ai, 9, NULL, "video", outi);
    assert(nout == 7 && !strcmp(outi[1], "--mute") && !strcmp(outi[2], "--socket") && !strcmp(outi[3], "/r/v.sock") &&
           !strcmp(outi[4], "--from-still") && !strcmp(outi[5], "/r/prev.ppm") && !strcmp(outi[6], "/t/loops/dawn.mp4") &&
           outi[7] == NULL);
    for (int i = 0; i < nout; i++) assert(strcmp(outi[i], "--intro") && strcmp(outi[i], "/t/intros/dawn.mp4"));
    // ...and plays the intro once before it: no socket, no loop, no ending of its own.
    nout = om_vd_intro_argv(10, ai, 9, "/t/intros/dawn.mp4", "video", outi);
    assert(nout == 6 && !strcmp(outi[0], "video") && !strcmp(outi[1], "--mute") && !strcmp(outi[2], "--from-still") &&
           !strcmp(outi[3], "/r/prev.ppm") && !strcmp(outi[4], "--once") && !strcmp(outi[5], "/t/intros/dawn.mp4") &&
           outi[6] == NULL);
    char* ao[] = { "vdirect", "--once", "--keep-open", "--to-still", "/t/dawn.jpg", "--to-fade-ms", "750",
                   "--backend", "nv12", "--intro", "/c/intro.mp4", "/t/clip.mp4", NULL };
    nout = om_vd_intro_argv(12, ao, 11, "/c/intro.mp4", "video", outi);
    assert(nout == 3 && !strcmp(outi[1], "--once") && !strcmp(outi[2], "/c/intro.mp4") && outi[3] == NULL);

    // In-memory loop packets: small looping files only, capped at 8 MiB.
    assert(om_vd_pkt_cache_eligible(true, 2 * 1024 * 1024));
    assert(om_vd_pkt_cache_eligible(true, OM_VD_PKT_CACHE_MAX));
    assert(!om_vd_pkt_cache_eligible(true, OM_VD_PKT_CACHE_MAX + 1));
    assert(!om_vd_pkt_cache_eligible(false, 1024));  // --once never loops
    assert(!om_vd_pkt_cache_eligible(true, -1) && !om_vd_pkt_cache_eligible(true, 0));
    assert(om_vd_pkt_cache_fits(0, 1000, OM_VD_PKT_CACHE_MAX));
    assert(om_vd_pkt_cache_fits(OM_VD_PKT_CACHE_MAX - 1000, 1000, OM_VD_PKT_CACHE_MAX));
    assert(!om_vd_pkt_cache_fits(OM_VD_PKT_CACHE_MAX - 999, 1000, OM_VD_PKT_CACHE_MAX));
    assert(!om_vd_pkt_cache_fits(0, OM_VD_PKT_CACHE_MAX + 1, OM_VD_PKT_CACHE_MAX));
    // 2 MiB with RAM to spare (the page cache keeps the file hot), 8 MiB on a small machine.
    assert(om_vd_pkt_cache_budget(false) == 2u * 1024u * 1024u && om_vd_pkt_cache_budget(true) == OM_VD_PKT_CACHE_MAX);
    assert(!om_vd_pkt_cache_eligible_cap(true, 3692696, om_vd_pkt_cache_budget(false)));  // the 3.5 MiB 4K loop
    assert(om_vd_pkt_cache_eligible_cap(true, 3692696, om_vd_pkt_cache_budget(true)));
    assert(om_vd_pkt_cache_eligible_cap(true, 1500000, om_vd_pkt_cache_budget(false)));
    assert(!om_vd_pkt_cache_eligible_cap(true, 1000, 0));  // OMARCHY_AMBIENT_VDIRECT_PKT_CACHE_MIB=0: off
    assert(!om_vd_pkt_cache_fits(2u * 1024u * 1024u - 999, 1000, om_vd_pkt_cache_budget(false)));

    // Color routing: NV12 for ordinary narrow clips, VideoProc for full range / BT.2020
    // unless ambient.so supports `ambient yuv` overrides (`yuv_overrides`).
    assert(!om_vd_prefer_vpp_for_color(OM_VD_REQ_AUTO, false, false, true));
    assert(om_vd_prefer_vpp_for_color(OM_VD_REQ_AUTO, true, false, true));
    assert(om_vd_prefer_vpp_for_color(OM_VD_REQ_AUTO, false, true, true));
    assert(!om_vd_prefer_vpp_for_color(OM_VD_REQ_AUTO, true, true, false));  // no VideoProc: NV12 anyway
    assert(!om_vd_prefer_vpp_for_color(OM_VD_REQ_NV12, true, true, true));   // an explicit --backend wins
    assert(om_vd_prefer_vpp_for_yuv(OM_VD_REQ_AUTO, true, false, true, false));
    assert(om_vd_prefer_vpp_for_yuv(OM_VD_REQ_AUTO, false, true, true, false));
    assert(!om_vd_prefer_vpp_for_yuv(OM_VD_REQ_AUTO, true, true, true, true));  // yuv_overrides keeps zero-copy NV12

    // Exact YUV matrix & range hints from FFmpeg colorspace/range.
    const char *ym = NULL, *yr = NULL;
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_BT470BG, OM_VD_COL_RANGE_MPEG, 640, 480, &ym, &yr);
    assert(!strcmp(ym, "bt601") && !strcmp(yr, "narrow"));
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_SMPTE170M, OM_VD_COL_RANGE_MPEG, 1920, 1080, &ym, &yr);
    assert(!strcmp(ym, "bt601") && !strcmp(yr, "narrow"));  // explicit BT.601 even at 1080p
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_BT709, OM_VD_COL_RANGE_MPEG, 640, 360, &ym, &yr);
    assert(!strcmp(ym, "bt709") && !strcmp(yr, "narrow"));  // sub-720p BT.709 overrides size heuristic
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_BT709, OM_VD_COL_RANGE_JPEG, 960, 540, &ym, &yr);
    assert(!strcmp(ym, "bt709") && !strcmp(yr, "full"));
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_BT2020_NCL, OM_VD_COL_RANGE_MPEG, 3840, 2160, &ym, &yr);
    assert(!strcmp(ym, "bt2020") && !strcmp(yr, "narrow"));
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_BT2020_CL, OM_VD_COL_RANGE_JPEG, 3840, 2160, &ym, &yr);
    assert(!strcmp(ym, "bt2020") && !strcmp(yr, "full"));
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_UNSPECIFIED, OM_VD_COL_RANGE_UNSPECIFIED, 1920, 1080, &ym, &yr);
    assert(!strcmp(ym, "auto") && !strcmp(yr, "auto"));
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_RGB, 99, 0, 0, &ym, &yr);
    assert(!strcmp(ym, "auto") && !strcmp(yr, "auto"));
    om_vd_yuv_hint_for_frame(OM_VD_COL_SPC_BT709, OM_VD_COL_RANGE_JPEG, 640, 360, NULL, NULL);

    // Caps key detection (`yuv_overrides=none` vs boolean flags).
    assert(om_vd_caps_has_key("nv12_ext=1\nyuv_bt2020=0\nyuv_overrides=none\n", "yuv_overrides"));
    assert(om_vd_caps_has_key("{\"yuv_overrides\":\"eDP-1=bt2020/full\"}", "yuv_overrides"));
    assert(om_vd_caps_has_key("nv12_ext=1 yuv_bt2020=0", "yuv_bt2020"));
    assert(!om_vd_caps_has_key("no_yuv_overrides=none", "yuv_overrides"));
    assert(!om_vd_caps_has_key("unknown request", "yuv_overrides"));
    assert(!om_vd_caps_has_key(NULL, "yuv_overrides"));

    // HDR YUV Color Management capability (`hdr_yuv_cm=1|0|unknown`) and NV12 HDR gate.
    assert(om_vd_caps_hdr_yuv_cm("nv12_ext=1\nhdr_yuv_cm=1\n") == 1);
    assert(om_vd_caps_hdr_yuv_cm("rects=1 hdr_yuv_cm=true version=4") == 1);
    assert(om_vd_caps_hdr_yuv_cm("hdr_yuv_cm=yes") == 1);
    assert(om_vd_caps_hdr_yuv_cm("{\"hdr_yuv_cm\": 1}") == 1);
    assert(om_vd_caps_hdr_yuv_cm("{\"hdr_yuv_cm\": true}") == 1);
    assert(om_vd_caps_hdr_yuv_cm("nv12_ext=1 yuv_cm=1") == 1);
    assert(om_vd_caps_hdr_yuv_cm("nv12_ext=1\nhdr_yuv_cm=unknown\n") == 2);
    assert(om_vd_caps_hdr_yuv_cm("rects=1 hdr_yuv_cm=unknown version=4") == 2);
    assert(om_vd_caps_hdr_yuv_cm("{\"hdr_yuv_cm\": \"unknown\"}") == 2);
    assert(om_vd_caps_hdr_yuv_cm("nv12_ext=1\nhdr_yuv_cm=0\n") == 0);
    assert(om_vd_caps_hdr_yuv_cm("hdr_yuv_cm=false") == 0);
    assert(om_vd_caps_hdr_yuv_cm("hdr_yuv_cm=no") == 0);
    assert(om_vd_caps_hdr_yuv_cm("{\"hdr_yuv_cm\": 0}") == 0);
    assert(om_vd_caps_hdr_yuv_cm("{\"hdr_yuv_cm\": false}") == 0);
    assert(om_vd_caps_hdr_yuv_cm("nv12_ext=1\np010_ext=1\nyuv_overrides=none\n") == 0);
    assert(om_vd_caps_hdr_yuv_cm("no_hdr_yuv_cm=1 no_yuv_cm=1") == 0);
    assert(om_vd_caps_hdr_yuv_cm("hdr_yuv_cm=10") == 0);
    assert(om_vd_caps_hdr_yuv_cm("hdr_yuv_cm=unknown2") == 0);
    assert(om_vd_caps_hdr_yuv_cm("unknown request") == 0);
    assert(om_vd_caps_hdr_yuv_cm("") == 0);
    assert(om_vd_caps_hdr_yuv_cm(NULL) == 0);

    // SDR vs HDR NV12 policy: SDR always allows NV12 when nv12_ext is present;
    // HDR allows NV12 only when plugin advertises hdr_yuv_cm=1 or unknown.
    assert(!om_vd_allow_nv12_on_output(false, false, 0));
    assert(!om_vd_allow_nv12_on_output(false, false, 1));
    assert(!om_vd_allow_nv12_on_output(false, true, 1));
    assert(!om_vd_allow_nv12_on_output(false, true, 2));
    assert(om_vd_allow_nv12_on_output(true, false, 0));   // SDR + old plugin
    assert(om_vd_allow_nv12_on_output(true, false, 1));   // SDR + hdr_yuv_cm=1
    assert(om_vd_allow_nv12_on_output(true, false, 2));   // SDR + hdr_yuv_cm=unknown
    assert(!om_vd_allow_nv12_on_output(true, true, 0));   // HDR + old plugin or hdr_yuv_cm=0
    assert(om_vd_allow_nv12_on_output(true, true, 1));    // HDR + hdr_yuv_cm=1
    assert(om_vd_allow_nv12_on_output(true, true, 2));    // HDR + hdr_yuv_cm=unknown

    // Per-output deduplication: sends only when (matrix, range) changes.
    OmVdYuvState ys = { { 0 }, { 0 } };
    assert(!om_vd_yuv_dedup(&ys, "auto", "auto", false));   // clean output starts at auto/auto
    assert(om_vd_yuv_dedup(&ys, "auto", "auto", true));     // force cleans stale override
    assert(om_vd_yuv_dedup(&ys, "bt709", "narrow", false));
    assert(!om_vd_yuv_dedup(&ys, "bt709", "narrow", false)); // duplicate suppressed
    assert(om_vd_yuv_dedup(&ys, "bt709", "full", false));    // range change sends
    assert(!om_vd_yuv_dedup(&ys, "bt709", "full", false));
    assert(om_vd_yuv_dedup(&ys, "bt2020", "full", false));   // matrix change sends
    assert(om_vd_yuv_dedup(&ys, "auto", "auto", false));     // exit reset sends once
    assert(!om_vd_yuv_dedup(&ys, "auto", "auto", false));    // second reset suppressed
    assert(!om_vd_yuv_dedup(&ys, "bogus", "narrow", true));
    assert(!om_vd_yuv_dedup(&ys, "bt709", "limited", true));

    // Hyprland socket1 `ambient yuv` wire command formatting.
    char cmd[64];
    assert(om_vd_format_yuv_cmd("eDP-1", "bt709", "narrow", cmd, sizeof(cmd)) &&
           !strcmp(cmd, "ambient yuv eDP-1 bt709 narrow"));
    assert(om_vd_format_yuv_cmd("DP-2", "bt2020", "full", cmd, sizeof(cmd)) &&
           !strcmp(cmd, "ambient yuv DP-2 bt2020 full"));
    assert(om_vd_format_yuv_cmd("HDMI-A-1", "auto", "auto", cmd, sizeof(cmd)) &&
           !strcmp(cmd, "ambient yuv HDMI-A-1 auto auto"));
    assert(om_vd_format_yuv_cmd("*", "bt601", "narrow", cmd, sizeof(cmd)) &&
           !strcmp(cmd, "ambient yuv * bt601 narrow"));
    assert(!om_vd_format_yuv_cmd("", "bt709", "narrow", cmd, sizeof(cmd)));
    assert(!om_vd_format_yuv_cmd(NULL, "bt709", "narrow", cmd, sizeof(cmd)));
    assert(!om_vd_format_yuv_cmd("DP 1", "bt709", "narrow", cmd, sizeof(cmd)));
    assert(!om_vd_format_yuv_cmd("DP-1\n", "bt709", "narrow", cmd, sizeof(cmd)));
    assert(!om_vd_format_yuv_cmd("DP-1", "bt470", "narrow", cmd, sizeof(cmd)));
    assert(!om_vd_format_yuv_cmd("DP-1", "bt709", "limited", cmd, sizeof(cmd)));
    assert(!om_vd_format_yuv_cmd("eDP-1", "bt2020", "narrow", cmd, 16));  // truncated buffer rejected
    return 0;
}
EOF
assert "vdirect_util.h compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_vdirect_util.c" -o "$scratch/test_vdirect_util" -lm
assert "vdirect cover-crop/viewport, loop clock, divisors, pool sizing, buffer cache and path choice" \
  "$scratch/test_vdirect_util"

# The zero-mpv ladder (A NV12 with ambient.so, A' stock NV12, B VideoProc,
# C EGL, D software into wl_shm) and the pure helpers of Paths C and D.
cat >"$scratch/test_vdirect_ladder.c" <<'EOF'
#include "vdirect_util.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static OmVdPathIn base(void) {
    OmVdPathIn in;
    memset(&in, 0, sizeof(in));
    in.req = OM_VD_BACKEND_AUTO;
    in.hw_ok = in.nv12_ext = in.compositor_nv12 = true;
    in.stock_color_ok = in.vpp_ok = in.egl_ok = in.shm_ok = in.sw_ok = in.muted = true;
    return in;
}

static int choose(const OmVdPathIn* in, unsigned failed, bool* stock) {
    return om_vd_choose_path2(in, failed, stock);
}

static bool near(float a, double b) { return fabs((double)a - b) < 1e-4; }

int main(void) {
    bool stock = true;
    OmVdPathIn in = base();
    // A: ambient.so samples NV12.
    assert(choose(&in, 0, &stock) == OM_VD_PATH_NV12 && !stock);
    // A refused: B, then C, then D.
    assert(choose(&in, OM_VD_RUNG_NV12, &stock) == OM_VD_PATH_VPP && !stock);
    assert(choose(&in, OM_VD_RUNG_NV12 | OM_VD_RUNG_VPP, NULL) == OM_VD_PATH_EGL);
    assert(choose(&in, OM_VD_RUNG_NV12 | OM_VD_RUNG_VPP | OM_VD_RUNG_EGL, NULL) == OM_VD_PATH_SHM);
    assert(choose(&in, 0x1f, NULL) == OM_VD_PATH_NONE);
    // A full-range or BT.2020 clip without `ambient yuv` overrides: VideoProc first.
    in.prefer_vpp_for_yuv = true;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_VPP);
    in.vpp_ok = false;  // no VideoProc: A still shows it
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NV12);
    // A' on a stock compositor: SDR, BT.709 narrow, validated import.
    in = base();
    in.nv12_ext = false;
    assert(choose(&in, 0, &stock) == OM_VD_PATH_NV12 && stock);
    assert(om_vd_rung_bit(OM_VD_PATH_NV12, true) == OM_VD_RUNG_NV12_STOCK);
    assert(choose(&in, OM_VD_RUNG_NV12_STOCK, &stock) == OM_VD_PATH_VPP && !stock);
    in.stock_color_ok = false;  // a BT.601 or full-range clip it would sample wrong
    assert(choose(&in, 0, &stock) == OM_VD_PATH_VPP && !stock);
    in.stock_color_ok = true;
    in.hdr_out = true;  // HDR output without ambient.so's colour management: B, then C
    assert(choose(&in, 0, NULL) == OM_VD_PATH_VPP);
    in.vpp_ok = false;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_EGL);
    // HDR output with ambient.so: A only with hdr_yuv_cm.
    in = base();
    in.hdr_out = true;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_VPP);
    in.hdr_yuv_cm = 1;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NV12);
    // PQ/HLG: A with ambient.so, otherwise libmpv (nothing else tone-maps).
    in = base();
    in.pq = true;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NV12);
    in.nv12_ext = false;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NONE);
    // The preview: a slanted box with alpha, never A or B.
    in = base();
    in.preview = true;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_EGL);
    assert(choose(&in, OM_VD_RUNG_EGL, NULL) == OM_VD_PATH_SHM);
    // NVIDIA-only, no VAAPI, or a codec VAAPI lacks (GIF): D.
    in = base();
    in.hw_ok = false;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_SHM);
    in.sw_ok = false;  // AV1 without VAAPI: nothing here
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NONE);
    in.sw_ok = true;
    in.shm_ok = false;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NONE);
    // Sound that is not muted is libmpv's, whatever else holds.
    in = base();
    in.has_audio = true;
    in.muted = false;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NONE);
    in.muted = true;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_NV12);
    // Forced backends take their rung or nothing.
    in = base();
    in.req = OM_VD_BACKEND_SHM;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_SHM);
    in.req = OM_VD_BACKEND_EGL;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_EGL);
    assert(choose(&in, OM_VD_RUNG_EGL, NULL) == OM_VD_PATH_NONE);
    in.req = OM_VD_BACKEND_VPP;
    assert(choose(&in, 0, NULL) == OM_VD_PATH_VPP);
    in.req = OM_VD_BACKEND_NV12;
    in.nv12_ext = false;
    assert(choose(&in, 0, &stock) == OM_VD_PATH_NV12 && stock);
    assert(choose(NULL, 0, NULL) == OM_VD_PATH_NONE);

    // Backend names, status names and the hardware rungs.
    assert(om_vd_parse_backend("egl") == OM_VD_BACKEND_EGL && om_vd_parse_backend("shm") == OM_VD_BACKEND_SHM);
    assert(om_vd_parse_backend("software") == OM_VD_BACKEND_SHM && om_vd_parse_backend("gl") == -1);
    assert(!strcmp(om_vd_path_name(OM_VD_PATH_EGL), "egl") && !strcmp(om_vd_path_name(OM_VD_PATH_SHM), "shm"));
    assert(!strcmp(om_vd_path_name(OM_VD_PATH_NV12), "nv12") && !strcmp(om_vd_path_name(OM_VD_PATH_VPP), "vpp"));
    assert(!strcmp(om_vd_status_path_name(OM_VD_PATH_NV12, true), "nv12-stock"));
    assert(!strcmp(om_vd_status_path_name(OM_VD_PATH_SHM, true), "shm"));
    assert(om_vd_path_is_hw(OM_VD_PATH_EGL) && !om_vd_path_is_hw(OM_VD_PATH_SHM));

    // Colour: what a stock compositor samples right, PQ/HLG, the BT.601/709 guess.
    assert(om_vd_stock_nv12_color_ok(OM_VD_COL_SPC_BT709, OM_VD_COL_RANGE_MPEG, 1080));
    assert(om_vd_stock_nv12_color_ok(OM_VD_COL_SPC_UNSPECIFIED, OM_VD_COL_RANGE_UNSPECIFIED, 1080));
    assert(!om_vd_stock_nv12_color_ok(OM_VD_COL_SPC_UNSPECIFIED, OM_VD_COL_RANGE_UNSPECIFIED, 480));
    assert(!om_vd_stock_nv12_color_ok(OM_VD_COL_SPC_BT709, OM_VD_COL_RANGE_JPEG, 1080));
    assert(!om_vd_stock_nv12_color_ok(OM_VD_COL_SPC_BT2020_NCL, OM_VD_COL_RANGE_MPEG, 2160));
    assert(om_vd_is_pq_trc(OM_VD_TRC_SMPTE2084) && om_vd_is_pq_trc(OM_VD_TRC_ARIB_STD_B67) && !om_vd_is_pq_trc(1));
    assert(om_vd_resolve_colorspace(OM_VD_COL_SPC_UNSPECIFIED, 480) == OM_VD_COL_SPC_SMPTE170M);
    assert(om_vd_resolve_colorspace(OM_VD_COL_SPC_UNSPECIFIED, 1080) == OM_VD_COL_SPC_BT709);
    assert(om_vd_resolve_colorspace(OM_VD_COL_SPC_BT2020_NCL, 480) == OM_VD_COL_SPC_BT2020_NCL);
    assert(om_vd_egl_vendor_is_nvidia("NVIDIA Corporation") && !om_vd_egl_vendor_is_nvidia("Mesa Project"));
    assert(!om_vd_egl_vendor_is_nvidia(NULL));

    // The YUV->RGB matrix of Path C's shader (row-major).
    float m[9], off[3];
    om_vd_yuv_matrix(OM_VD_COL_SPC_BT709, OM_VD_COL_RANGE_MPEG, m, off);
    assert(near(m[0], 255.0 / 219.0) && near(m[1], 0) && near(m[2], 1.5748 * 255.0 / 224.0));
    assert(near(m[4], -0.187324 * 255.0 / 224.0) && near(m[5], -0.468124 * 255.0 / 224.0));
    assert(near(m[7], 1.8556 * 255.0 / 224.0) && near(m[8], 0));
    assert(near(off[0], 16.0 / 255.0) && near(off[1], 128.0 / 255.0) && near(off[2], 128.0 / 255.0));
    // Narrow-range white and black land on 1 and 0 on every channel.
    for (int k = 0; k < 2; k++) {
        double yv = (k ? 235.0 : 16.0) / 255.0, want = k ? 1.0 : 0.0;
        for (int r = 0; r < 3; r++) {
            double v = m[r * 3] * (yv - off[0]) + m[r * 3 + 1] * (128.0 / 255.0 - off[1]) + m[r * 3 + 2] * (128.0 / 255.0 - off[2]);
            assert(fabs(v - want) < 1e-3);
        }
    }
    om_vd_yuv_matrix(OM_VD_COL_SPC_SMPTE170M, OM_VD_COL_RANGE_JPEG, m, off);
    assert(near(m[0], 1) && near(m[2], 1.402) && near(m[7], 1.772) && near(off[0], 0));
    om_vd_yuv_matrix(OM_VD_COL_SPC_BT2020_NCL, OM_VD_COL_RANGE_JPEG, m, off);
    assert(near(m[2], 1.4746) && near(m[7], 1.8814));

    // The preview's slanted box (positive skew: the top edge shifted right).
    float l, r;
    assert(om_vd_skew_span(10, 100, 200, 20, 2, &l, &r) && near(l, 19.9) && near(r, 195.9));
    assert(om_vd_skew_span(89, 100, 200, 20, 2, &l, &r) && near(l, 4.1) && near(r, 180.1));
    assert(om_vd_skew_span(50, 100, 200, -20, 2, &l, &r) && near(l, 12.1) && near(r, 188.1));
    assert(!om_vd_skew_span(99, 100, 200, 20, 2, &l, &r));  // the bottom inset row
    assert(!om_vd_skew_span(0, 100, 200, 0, 2, NULL, NULL));  // the top inset row
    assert(om_vd_skew_span(10, 100, 200, 0, 0, &l, &r) && near(l, 0) && near(r, 200));
    assert(!om_vd_skew_span(0, 0, 200, 0, 0, &l, &r));
    assert(om_vd_skew_alpha(100, 50, 200, 100, 20, 2) > 0.999f);
    assert(om_vd_skew_alpha(0, 50, 200, 100, 20, 2) == 0.0f);
    assert(om_vd_skew_alpha(199, 50, 200, 100, 20, 2) == 0.0f);
    assert(om_vd_skew_alpha(100, 0, 200, 100, 20, 2) == 0.0f);
    float edge = om_vd_skew_alpha(11, 50, 200, 100, 20, 2);  // the left edge at row 50 is x = 11.9
    assert(edge > 0.0f && edge < 1.0f);
    assert(om_vd_clamp_skew(500) == 200 && om_vd_clamp_skew(-500) == -200 && om_vd_clamp_skew(12) == 12);

    // Path D's buffer: the largest output's cover size, never above the clip's own.
    int tw, th;
    assert(om_vd_shm_target(3840, 2160, 1920, 1080, &tw, &th) && tw == 1920 && th == 1080);
    assert(!om_vd_shm_target(1280, 720, 1920, 1080, &tw, &th) && tw == 1280 && th == 720);
    assert(om_vd_shm_target(3840, 2160, 1080, 1920, &tw, &th) && tw == 3414 && th == 1920);  // portrait cover
    assert(om_vd_shm_target(3840, 1600, 2560, 1440, &tw, &th) && tw == 3456 && th == 1440);
    assert(!om_vd_shm_target(1920, 1080, 0, 0, &tw, &th) && tw == 1920 && th == 1080);
    assert(om_vd_shm_target(16384, 8192, 0, 0, &tw, &th) && tw == 8192 && th == 4096);
    assert(!om_vd_shm_target(0, 0, 1920, 1080, &tw, &th) && tw == 1 && th == 1);

    // Software decode threads: half the cores, one to four.
    assert(om_vd_sw_threads(1) == 1 && om_vd_sw_threads(2) == 1 && om_vd_sw_threads(6) == 3);
    assert(om_vd_sw_threads(16) == 4 && om_vd_sw_threads(-1) == 1);

    // --preview-rect x,y,w,h.
    OmVdIRect pr = { 0, 0, 0, 0 };
    assert(om_vd_parse_rect("10,20,320,180", &pr) && pr.x == 10 && pr.y == 20 && pr.w == 320 && pr.h == 180);
    assert(!om_vd_parse_rect("10,20,320", &pr) && !om_vd_parse_rect("10,20,0,180", &pr));
    assert(!om_vd_parse_rect("-1,20,320,180", &pr) && !om_vd_parse_rect("1,2,3,4x", &pr));
    assert(!om_vd_parse_rect("", &pr) && !om_vd_parse_rect(NULL, &pr));
    assert(pr.x == 10 && pr.w == 320);  // a refusal leaves it as it was

    // The hand-over drops --preview-skew (omarchy-ambient-video's skew is --preview's argument).
    char* av[] = { "vdirect", "--preview", "--preview-skew", "12", "--preview-rect", "0,0,320,180", "--mute", "/v.mp4", NULL };
    char* out[16];
    int n = om_vd_fallback_argv(8, av, 7, NULL, "mpv-engine", out);
    assert(n == 6 && !strcmp(out[1], "--preview") && !strcmp(out[2], "--preview-rect") && !strcmp(out[5], "/v.mp4"));
    return 0;
}
EOF
assert "the zero-mpv ladder header compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_vdirect_ladder.c" -o "$scratch/test_vdirect_ladder" -lm
assert "vdirect ladder (A, A', B, C, D, PQ, preview, sound), YUV matrices, skew mask, shm target, threads, preview rect" \
  "$scratch/test_vdirect_ladder"

# 2a. vdirect_audio.h's lock-free SPSC ring (the main loop fills it,
# PipeWire's realtime thread drains it), alone: no FFmpeg, no PipeWire.
# Push, pop, wrap, full, empty and flush on one thread, then a producer and
# a consumer thread passing a counted sequence with flushes in between.
cat >"$scratch/test_vdirect_audio_ring.c" <<'EOF'
#define OM_VD_AUDIO_RING_ONLY
#include "vdirect_audio.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>

static float frames[65536 * 2];

static void fill_seq(float* dst, uint32_t n, uint32_t from) {
    for (uint32_t i = 0; i < n; i++) dst[2 * i] = dst[2 * i + 1] = (float)(from + i);
}

static OmVdAudioRing tr;
static _Atomic bool done;
static _Atomic uint32_t flushes_asked;

// Producer: a rising sequence; every so often a flush. The consumer must see
// a strictly rising sequence (a flush only skips ahead), both channels equal.
static void* consumer(void* arg) {
    (void)arg;
    static float out[512 * 2];
    float last = -1.0f;
    unsigned long got = 0;
    for (;;) {
        uint32_t n = om_vd_aring_pop(&tr, out, 512);
        for (uint32_t i = 0; i < n; i++) {
            assert(out[2 * i] == out[2 * i + 1]);
            assert(out[2 * i] > last);
            last = out[2 * i];
        }
        got += n;
        if (!n && atomic_load(&done) && om_vd_aring_pop(&tr, out, 1) == 0) break;
    }
    return (void*)got;
}

int main(void) {
    OmVdAudioRing r;
    // Sizes: a power of two of frames, clamped to 64 KiB at least.
    assert(om_vd_aring_pow2_frames(OM_VD_AUDIO_RING_BYTES) == 32768);
    assert(om_vd_aring_pow2_frames(1000) == 8192);  // 64 KiB minimum
    assert(om_vd_aring_init(&r, OM_VD_AUDIO_RING_MIN_BYTES));
    assert(r.cap == 8192 && r.data);

    // Empty.
    static float out[65536 * 2];
    assert(om_vd_aring_pending(&r) == 0 && om_vd_aring_space(&r) == 8192);
    assert(om_vd_aring_pop(&r, out, 16) == 0);

    // Push and pop in order.
    fill_seq(frames, 100, 1);
    assert(om_vd_aring_push(&r, frames, 100) == 100);
    assert(om_vd_aring_pending(&r) == 100 && om_vd_aring_space(&r) == 8092);
    assert(om_vd_aring_pop(&r, out, 40) == 40);
    assert(out[0] == 1.0f && out[1] == 1.0f && out[78] == 40.0f);
    assert(om_vd_aring_pop(&r, out, 1000) == 60 && out[0] == 41.0f && out[118] == 100.0f);

    // Full: only what fits goes in; nothing unread is overwritten.
    fill_seq(frames, 9000, 1000);
    assert(om_vd_aring_push(&r, frames, 9000) == 8192);
    assert(om_vd_aring_space(&r) == 0 && om_vd_aring_push(&r, frames, 1) == 0);
    assert(om_vd_aring_pop(&r, out, 8192) == 8192);
    for (uint32_t i = 0; i < 8192; i++) assert(out[2 * i] == (float)(1000 + i));  // across the wrap (head started at 100)

    // Wrap: positions run past the end of the buffer and around.
    for (int round = 0; round < 5; round++) {
        fill_seq(frames, 5000, (uint32_t)round * 5000);
        assert(om_vd_aring_push(&r, frames, 5000) == 5000);
        assert(om_vd_aring_pop(&r, out, 5000) == 5000);
        assert(out[0] == (float)(round * 5000) && out[2 * 4999] == (float)(round * 5000 + 4999));
    }

    // Silence (NULL source).
    assert(om_vd_aring_push(&r, NULL, 10) == 10);
    assert(om_vd_aring_pop(&r, out, 10) == 10 && out[0] == 0.0f && out[19] == 0.0f);

    // Flush: the producer sees it at once (pending 0) but cannot overwrite
    // the dropped frames until the consumer applies it at its next pop.
    fill_seq(frames, 6000, 1);
    assert(om_vd_aring_push(&r, frames, 6000) == 6000);
    om_vd_aring_flush(&r);
    assert(om_vd_aring_pending(&r) == 0);
    assert(om_vd_aring_space(&r) == 8192 - 6000);
    fill_seq(frames, 50, 90000);
    assert(om_vd_aring_push(&r, frames, 50) == 50);  // written after the flush: kept
    assert(om_vd_aring_pending(&r) == 50);
    assert(om_vd_aring_pop(&r, out, 8192) == 50 && out[0] == 90000.0f);
    assert(om_vd_aring_space(&r) == 8192 && om_vd_aring_pending(&r) == 0);
    // A flush of an empty ring, and two in a row, are harmless.
    om_vd_aring_flush(&r);
    om_vd_aring_flush(&r);
    assert(om_vd_aring_pop(&r, out, 4) == 0 && om_vd_aring_pending(&r) == 0);
    // Free-running counters wrap past 2^32 too.
    atomic_store(&r.head, UINT32_MAX - 3);
    atomic_store(&r.tail, UINT32_MAX - 3);
    fill_seq(frames, 10, 7);
    assert(om_vd_aring_push(&r, frames, 10) == 10 && om_vd_aring_pending(&r) == 10);
    assert(om_vd_aring_pop(&r, out, 10) == 10 && out[0] == 7.0f && out[18] == 16.0f);
    om_vd_aring_free(&r);
    assert(!r.data && r.cap == 0 && om_vd_aring_space(&r) == 0 && om_vd_aring_pop(&r, out, 1) == 0);

    // Sync decisions: drop late audio, pad early audio, pass what is on time.
    assert(om_vd_audio_sync_frames(0.10, 0.10, 0.045) == 0);
    assert(om_vd_audio_sync_frames(0.10, 0.13, 0.045) == 0);
    assert(om_vd_audio_sync_frames(0.10, 0.00, 0.045) == -4800);  // 100 ms late: drop
    assert(om_vd_audio_sync_frames(0.00, 0.50, 0.045) == 24000);  // 500 ms early: silence first
    assert(om_vd_audio_setting_on("on") && om_vd_audio_setting_on("TRUE") && om_vd_audio_setting_on("1"));
    assert(!om_vd_audio_setting_on("off") && !om_vd_audio_setting_on("") && !om_vd_audio_setting_on(NULL));

    // Two threads, as in playback: 4M frames through a 64 KiB ring, flushes included.
    assert(om_vd_aring_init(&tr, OM_VD_AUDIO_RING_MIN_BYTES));
    pthread_t th;
    assert(pthread_create(&th, NULL, consumer, NULL) == 0);
    uint32_t next = 1;
    while (next < 4000000) {
        uint32_t n = 700;
        fill_seq(frames, n, next);
        uint32_t put = om_vd_aring_push(&tr, frames, n);
        next += put;
        if ((next / 700) % 997 == 0 && put) {
            om_vd_aring_flush(&tr);
            atomic_fetch_add(&flushes_asked, 1);
        }
    }
    atomic_store(&done, true);
    void* got = NULL;
    pthread_join(th, &got);
    assert((unsigned long)got > 0 && (unsigned long)got <= 4000000);
    om_vd_aring_free(&tr);
    return 0;
}
EOF
assert "vdirect_audio.h's ring compiles alone (no FFmpeg, no PipeWire) with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_vdirect_audio_ring.c" \
  -o "$scratch/test_vdirect_audio_ring" -lpthread -lm
assert "audio SPSC ring: push/pop, wrap, full, empty, flush (producer view and consumer apply), sync, two threads" \
  "$scratch/test_vdirect_audio_ring"

# The transcodes run under the engine's signalfd: SIGTERM during a cold 4K or
# GIF transcode kills ffmpeg at once. A timerfd stands in for the signal (a
# descriptor that turns readable), and sleep for ffmpeg.
cat >"$scratch/test_transcode_stop.c" <<'EOF'
#define _GNU_SOURCE  // as in the engines that include it: pipe2, mkstemps
#include "transcode.h"
#include <assert.h>
#include <sys/timerfd.h>

static int64_t ms_since(const struct timespec* t0) { return om_transcode_elapsed_ms(t0); }

int main(void) {
    char log[256];
    bool stopped = true;
    char* ok_argv[] = { "true", NULL };
    assert(om_spawn_run_timeout_ex("true", ok_argv, 5000, -1, log, sizeof(log), &stopped) && !stopped);
    assert(om_spawn_run_timeout("true", ok_argv, 5000, log, sizeof(log)));  // the old wrapper

    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    assert(tfd >= 0);
    assert(!om_transcode_stop_pending(tfd) && !om_transcode_stop_pending(-1));
    struct itimerspec its = { .it_value = { .tv_sec = 0, .tv_nsec = 100 * 1000000L } };
    assert(timerfd_settime(tfd, 0, &its, NULL) == 0);
    char* slow_argv[] = { "sleep", "5", NULL };
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    stopped = false;
    bool ok = om_spawn_run_timeout_ex("sleep", slow_argv, 60000, tfd, log, sizeof(log), &stopped);
    int64_t took = ms_since(&t0);
    assert(!ok && stopped);
    assert(took >= 90 && took < 1000);  // stopped within a poll, not after the child's 5 s
    assert(om_transcode_stop_pending(tfd));  // nothing consumed: the caller's loop still sees it

    // Already pending before the spawn: no child at all.
    clock_gettime(CLOCK_MONOTONIC, &t0);
    stopped = false;
    assert(!om_spawn_run_timeout_ex("sleep", slow_argv, 60000, tfd, log, sizeof(log), &stopped) && stopped);
    assert(ms_since(&t0) < 100);

    // A timeout is not a stop.
    char* mid_argv[] = { "sleep", "2", NULL };
    stopped = true;
    assert(!om_spawn_run_timeout_ex("sleep", mid_argv, 150, -1, log, sizeof(log), &stopped) && !stopped);
    return 0;
}
EOF
assert "transcode.h compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_transcode_stop.c" -o "$scratch/test_transcode_stop"
assert "a transcode stops at once when its stop descriptor turns readable (SIGTERM), not after ffmpeg ends" \
  "$scratch/test_transcode_stop"

# Content damage (tile_damage.h): which tiles changed, as buffer rectangles.
cat >"$scratch/test_tile_damage.c" <<'EOF'
#include "tile_damage.h"
#include <assert.h>

int main(void) {
    // A 256x128 picture: 4 x 2 tiles, 4 frames at 10 fps.
    double pts[4] = { 0.0, 0.1, 0.2, 0.3 };
    uint8_t bits[4] = { 0x01, 0x02, 0x00, 0x20 };  // frame 0: tile 0, 1: tile 1, 2: none, 3: tile 5
    OmTd t = { .w = 256, .h = 128, .tile = 64, .tx = 4, .ty = 2, .n = 4, .pts = pts, .bits = bits };
    assert(om_td_index(&t, 0.0) == 0 && om_td_index(&t, 0.21) == 2 && om_td_index(&t, 0.3) == 3);
    assert(om_td_index(&t, 0.5) == -1 && om_td_index(&t, -0.2) == -1);  // not a frame of this map
    uint8_t u = 0xff;
    assert(om_td_union(&t, 0, 1, &u) && u == 0x02);
    assert(om_td_union(&t, 0, 3, &u) && u == 0x22);  // skipped frames are included
    assert(om_td_union(&t, 1, 2, &u) && u == 0x00 && !om_td_any(&u, 4, 2));
    assert(!om_td_union(&t, 3, 0, &u));   // the loop started over: whole picture
    assert(!om_td_union(&t, 2, 2, &u));   // the same frame again
    assert(!om_td_union(&t, -1, 2, &u));  // nothing known about what is on screen
    assert(!om_td_union(&t, 0, 4, &u));

    // Rectangles: the picture sits at (0, 0) of a 256x128 buffer, 1:1.
    OmVdIRect r[OM_TD_MAX_RECTS];
    OmVdRect c = { 0, 0, 256, 128 };
    uint8_t one = 0x02;  // tile 1
    assert(om_td_rects(&t, &one, c, 2, r, OM_TD_MAX_RECTS) == 1);
    assert(r[0].x == 62 && r[0].y == 0 && r[0].w == 68 && r[0].h == 66);  // grown by the margin, clipped at the top
    uint8_t col = 0x22;  // tiles 1 and 5: one column, merged down
    assert(om_td_rects(&t, &col, c, 0, r, OM_TD_MAX_RECTS) == 1);
    assert(r[0].x == 64 && r[0].y == 0 && r[0].w == 64 && r[0].h == 128);
    uint8_t row = 0x07;  // tiles 0..2: one run
    assert(om_td_rects(&t, &row, c, 0, r, OM_TD_MAX_RECTS) == 1 && r[0].w == 192 && r[0].h == 64);
    uint8_t apart = 0x05;  // tiles 0 and 2: two runs
    assert(om_td_rects(&t, &apart, c, 0, r, OM_TD_MAX_RECTS) == 2);
    assert(om_td_rects(&t, &apart, c, 0, r, 1) == -1);  // more than allowed: damage the whole picture

    // A picture scaled into part of a bigger buffer (cropped decode, VPP).
    OmVdRect half = { 16, 8, 128, 64 };
    assert(om_td_rects(&t, &one, half, 0, r, OM_TD_MAX_RECTS) == 1);
    assert(r[0].x == 48 && r[0].y == 8 && r[0].w == 32 && r[0].h == 32);
    assert(om_td_rects(&t, &one, half, 40, r, OM_TD_MAX_RECTS) == 1);
    assert(r[0].x == 16 && r[0].y == 8 && r[0].x + r[0].w == 120 && r[0].y + r[0].h == 72);  // clipped to the picture

    // A ragged edge: 200x100 still has 4 x 2 tiles; the last ones are partial.
    OmTd e = t;
    e.w = 200, e.h = 100;
    uint8_t last = 0x80;  // tile 7, bottom right
    assert(om_td_rects(&e, &last, (OmVdRect){ 0, 0, 200, 100 }, 0, r, OM_TD_MAX_RECTS) == 1);
    assert(r[0].x == 192 && r[0].y == 64 && r[0].w == 8 && r[0].h == 36);

    // Coalescing: the closest pair merges first; far ones stay apart.
    OmVdIRect m[4] = { { 0, 0, 10, 10 }, { 12, 0, 10, 10 }, { 500, 500, 10, 10 }, { 0, 12, 10, 10 } };
    assert(om_td_coalesce(m, 4, 4) == 4);
    int k = om_td_coalesce(m, 4, 2);
    assert(k == 2 && om_td_area(m, k) == 22.0 * 22.0 + 100.0);
    assert(om_td_coalesce(m, k, 1) == 1 && m[0].x == 0 && m[0].y == 0 && m[0].w == 510 && m[0].h == 510);

    OmVdIRect o;
    assert(om_td_clip((OmVdIRect){ 0, 0, 10, 10 }, (OmVdIRect){ 5, 5, 10, 10 }, &o) && o.x == 5 && o.w == 5 && o.h == 5);
    assert(!om_td_clip((OmVdIRect){ 0, 0, 10, 10 }, (OmVdIRect){ 10, 0, 5, 5 }, &o));

    // The tile share settles whole-frame damage early: never where making,
    // merging and measuring the rectangles would not (1080p, ragged bottom
    // row, the margins and scales vdirect uses, random maps of any density).
    assert(om_td_share(&t, &one) == 0.125 && om_td_share(&e, &last) == 8.0 * 36.0 / 20000.0);
    OmTd hd = { .w = 1920, .h = 1080, .tile = 64, .tx = 30, .ty = 17, .n = 1 };
    uint8_t map[(30 * 17 + 7) / 8];
    unsigned seed = 1;
    int early = 0;
    for (int it = 0; it < 20000; it++) {
        int density = it % 100;
        for (size_t i = 0; i < sizeof(map); i++) map[i] = 0;
        for (int i = 0; i < 30 * 17; i++) {
            seed = seed * 1103515245u + 12345u;
            if ((int)((seed >> 16) % 100) < density) om_td_set(map, i);
        }
        OmVdRect cc = it & 1 ? (OmVdRect){ 0, 0, 1920, 1080 } : (OmVdRect){ -120, 0, 2160, 1215 };
        int margin = it & 1 ? OM_TD_MARGIN : OM_TD_MARGIN + 5;
        int n = om_td_rects(&hd, map, cc, margin, r, OM_TD_MAX_RECTS);
        if (n > 0) n = om_td_coalesce(r, n, OM_TD_SEND_RECTS);
        bool whole = n < 0 || (n > 0 && om_td_area(r, n) > OM_TD_FULL_SHARE * cc.w * cc.h);
        if (om_td_share(&hd, map) > OM_TD_FULL_SHARE) {
            assert(whole);
            early++;
        }
    }
    assert(early > 5000);

    // Coalescing keeps the pair costs between merges: the very rectangles the
    // plain search over every pair gives, on random sets of up to 64.
    for (int it = 0; it < 3000; it++) {
        OmVdIRect a[OM_TD_MAX_RECTS], b[OM_TD_MAX_RECTS];
        int n = 1 + it % OM_TD_MAX_RECTS, max = 1 + (it / 7) % 12;
        for (int i = 0; i < n; i++) {
            seed = seed * 1103515245u + 12345u;
            a[i] = (OmVdIRect){ (int)(seed >> 8) % 1900, (int)(seed >> 16) % 1060, 4 + (int)(seed >> 4) % 200, 4 + (int)(seed >> 20) % 120 };
            b[i] = a[i];
        }
        int na = om_td_coalesce(a, n, max), nb = n;
        while (nb > max) {  // the plain search
            int bi = 0, bj = 1;
            int64_t best = INT64_MAX;
            for (int i = 0; i < nb; i++)
                for (int j = i + 1; j < nb; j++)
                    if (om_td_grow(b[i], b[j]) < best) best = om_td_grow(b[i], b[j]), bi = i, bj = j;
            b[bi] = om_td_bbox(b[bi], b[bj]);
            b[bj] = b[--nb];
        }
        assert(na == nb && !memcmp(a, b, sizeof(OmVdIRect) * (size_t)na));
    }
    return 0;
}
EOF
assert "tile_damage.h compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "$scratch/test_tile_damage.c" -o "$scratch/test_tile_damage" -lm
assert "content damage: frame lookup, unions over skipped frames, full damage on a wrap, merged and clipped rectangles" \
  "$scratch/test_tile_damage"

# Stills: simple WebP files go through libwebp when it loads. Lossless must
# give the very ARGB FFmpeg's decoder gives, lossy the very Y'CbCr planes,
# and the scaled RGBA of the whole decode must not change by one byte.
if ffmpeg -hide_banner -encoders 2>/dev/null | grep -q libwebp && pkg-config --exists libavformat libavcodec libswscale libavutil; then
  ffmpeg -hide_banner -loglevel error -f lavfi -i "testsrc2=s=640x360:d=1,format=rgba" -frames:v 1 \
    -c:v libwebp -lossless 1 -y "$scratch/still.webp"
  ffmpeg -hide_banner -loglevel error -f lavfi -i "testsrc2=s=642x362:d=1" -frames:v 1 -c:v libwebp -y "$scratch/lossy.webp"
  ffmpeg -hide_banner -loglevel error -f lavfi -i "color=c=red@0.5:s=64x64:d=1,format=rgba" -frames:v 1 -c:v libwebp \
    -y "$scratch/alpha.webp"
  cat >"$scratch/test_still_webp.c" <<'EOC'
#define _GNU_SOURCE
#include "still_decode.h"
#include <assert.h>

static AVFrame* ffmpeg_decode(const char* path) {
    AVFormatContext* fmt = NULL;
    assert(avformat_open_input(&fmt, path, NULL, NULL) == 0 && avformat_find_stream_info(fmt, NULL) >= 0);
    const AVCodec* c = avcodec_find_decoder(fmt->streams[0]->codecpar->codec_id);
    AVCodecContext* d = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(d, fmt->streams[0]->codecpar);
    assert(avcodec_open2(d, c, NULL) == 0);
    AVPacket* k = av_packet_alloc();
    AVFrame* ref = av_frame_alloc();
    assert(av_read_frame(fmt, k) == 0 && avcodec_send_packet(d, k) == 0);
    avcodec_send_packet(d, NULL);
    assert(avcodec_receive_frame(d, ref) == 0);
    return ref;
}

static void same_planes(const AVFrame* a, const AVFrame* b) {
    assert(a->format == b->format && a->width == b->width && a->height == b->height);
    assert(a->colorspace == b->colorspace && a->color_range == b->color_range);
    const AVPixFmtDescriptor* d = av_pix_fmt_desc_get((enum AVPixelFormat)a->format);
    for (int p = 0; p < av_pix_fmt_count_planes((enum AVPixelFormat)a->format); p++) {
        int h = p ? AV_CEIL_RSHIFT(a->height, d->log2_chroma_h) : a->height;
        int bytes = av_image_get_linesize((enum AVPixelFormat)a->format, a->width, p);
        for (int y = 0; y < h; y++)
            assert(!memcmp(a->data[p] + y * a->linesize[p], b->data[p] + y * b->linesize[p], (size_t)bytes));
    }
}

int main(int argc, char** argv) {
    if (argc == 2) {  // print the checksum of the whole decode
        OmStillImage img;
        assert(om_still_decode_file(argv[1], 320, 180, &img));
        unsigned long long sum = 1469598103934665603ull;
        for (size_t i = 0; i < (size_t)img.width * img.height * 4; i++) sum = (sum ^ img.rgba[i]) * 1099511628211ull;
        printf("%dx%d %016llx\n", img.width, img.height, sum);
        om_still_image_free(&img);
        return 0;
    }
    for (int i = 1; i <= 2; i++) {
        AVFrame* fast = av_frame_alloc();
        assert(om_still_webp(argv[i], fast));
        same_planes(fast, ffmpeg_decode(argv[i]));
    }
    // WebP with alpha (VP8X) is left to FFmpeg.
    AVFrame* none = av_frame_alloc();
    assert(!om_still_webp(argv[3], none));
    return 0;
}
EOC
  # shellcheck disable=SC2046
  assert "still_decode.h builds with and without the libwebp path" \
    sh -c 'for v in "" -DOM_STILL_NO_LIBWEBP; do cc -O2 -std=gnu11 -Wall -Wextra -Werror $v -I"$1/video" $(pkg-config --cflags libavformat) \
      "$2/test_still_webp.c" -o "$2/test_still_webp$v" $(pkg-config --libs libavformat libavcodec libswscale libavutil) -lm || exit 1; done' \
    sh "$ROOT" "$scratch"
  if [[ -e /usr/lib/libwebp.so.7 || -e /usr/lib64/libwebp.so.7 ]]; then
    assert "libwebp gives FFmpeg's ARGB (lossless) and Y'CbCr planes (lossy) exactly; alpha WebP stays with FFmpeg" \
      "$scratch/test_still_webp" "$scratch/still.webp" "$scratch/lossy.webp" "$scratch/alpha.webp"
    webp_same=true
    for img in still lossy alpha; do
      [[ $("$scratch/test_still_webp" "$scratch/$img.webp") == $("$scratch/test_still_webp-DOM_STILL_NO_LIBWEBP" "$scratch/$img.webp") ]] || webp_same=false
    done
    assert "still decode of WebP gives the same RGBA with and without libwebp" $webp_same
  fi
else
  echo "skip WebP still path: ffmpeg without libwebp or libav* headers missing"
fi

# The mapping child, end to end: a lossless clip whose box jumps between the
# first two tiles. Every frame (and frame 0 against the last) changes those two only.
if [[ -x $ROOT/build/omarchy-ambient-vdirect ]] && ffmpeg -hide_banner -encoders 2>/dev/null | grep -q libx264; then
  ffmpeg -hide_banner -loglevel error -f lavfi \
    -i "color=c=gray:s=256x128:r=10:d=1,drawbox=x=0:y=0:w=32:h=32:c=red:t=fill:enable='eq(mod(n\,2)\,0)',drawbox=x=64:y=0:w=32:h=32:c=red:t=fill:enable='eq(mod(n\,2)\,1)'" \
    -c:v libx264 -qp 0 -pix_fmt yuv420p -y "$scratch/box.mp4"
  assert "vdirect --analyze-tiles maps a clip" \
    "$ROOT/build/omarchy-ambient-vdirect" --analyze-tiles "$scratch/box.mp4" "$scratch/box.tiles"
  assert "the map names the two tiles the box moves between, in every frame and across the loop" \
    python3 -c '
import struct, sys
d = open(sys.argv[1], "rb").read()
assert d[:7] == b"OMVTD1\n"
w, h, tile, tx, ty, n = struct.unpack("6i", d[7:31])
assert (w, h, tile, tx, ty, n) == (256, 128, 64, 4, 2, 10)
pts = struct.unpack("10d", d[31:111])
assert all(abs(pts[k] - k / 10) < 1e-6 for k in range(10))
assert list(d[111:121]) == [0x03] * 10 and len(d) == 121 + 8
' "$scratch/box.tiles"
  assert "a missing video leaves no map behind" \
    bash -c '! "$1" --analyze-tiles "$2/none.mp4" "$2/none.tiles" && [[ ! -e $2/none.tiles ]]' _ \
    "$ROOT/build/omarchy-ambient-vdirect" "$scratch"
else
  echo "skip vdirect --analyze-tiles: build/omarchy-ambient-vdirect or ffmpeg with libx264 missing"
fi

VDIRECT_BIN=$ROOT/build/omarchy-ambient-vdirect
if [[ -x $VDIRECT_BIN ]]; then
  # Linked against wayland-client, libva and libav* only: no GL stack at all.
  assert "omarchy-ambient-vdirect links no libmpv, EGL, GL, epoxy, libplacebo or gallium" \
    bash -c "! ldd '$VDIRECT_BIN' | awk '{print \$1}' | grep -E '^(libmpv|libEGL|libGL|libGLX|libGLESv2|libOpenGL|libepoxy|libplacebo|libgallium|libLLVM)'"
  assert "omarchy-ambient-vdirect needs libva and wayland-client directly" \
    bash -c "readelf -d '$VDIRECT_BIN' | grep -q 'NEEDED.*libva\.so' && readelf -d '$VDIRECT_BIN' | grep -q 'NEEDED.*libwayland-client'"
  assert "omarchy-ambient-vdirect --help documents the shared CLI" \
    bash -c "'$VDIRECT_BIN' --help | grep -q -- '--backend <auto|nv12|vpp|egl|shm>' && '$VDIRECT_BIN' --help | grep -q -- '--to-still' && '$VDIRECT_BIN' --help | grep -q -- '--preview-rect x,y,w,h'"
  assert "omarchy-ambient-vdirect --help documents --screensaver, --check and --hwdec" \
    bash -c "'$VDIRECT_BIN' --help | grep -q -- '--screensaver' && '$VDIRECT_BIN' --help | grep -q -- '--check <video>' && '$VDIRECT_BIN' --help | grep -q -- '--hwdec'"
  # Sound is dlopened like Path C's EGL: no audio library is ever NEEDED.
  assert "omarchy-ambient-vdirect NEEDS no libpipewire or libpulse" \
    bash -c "! readelf -d '$VDIRECT_BIN' | grep NEEDED | grep -Eq 'libpipewire|libpulse'"
  assert "omarchy-ambient-vdirect names libpipewire-0.3.so.0 for dlopen" \
    bash -c "strings '$VDIRECT_BIN' | grep -qx libpipewire-0.3.so.0"
  # Path C's EGL is dlopened when chosen: never a NEEDED entry, so Path A
  # maps no GL stack at all.
  assert "omarchy-ambient-vdirect NEEDS no libEGL, libGLES, libwayland-egl or libmpv" \
    bash -c "! readelf -d '$VDIRECT_BIN' | grep NEEDED | grep -Eq 'libEGL|libGLES|libGL\\.|libwayland-egl|libmpv|libepoxy'"
  assert "omarchy-ambient-vdirect names libEGL.so.1 and libwayland-egl.so.1 for dlopen" \
    bash -c "strings '$VDIRECT_BIN' | grep -qx libEGL.so.1 && strings '$VDIRECT_BIN' | grep -qx libwayland-egl.so.1"
  if [[ -f ${OMARCHY_AMBIENT_SLIM_FFMPEG_DIR:-$HOME/.cache/omarchy-ambient-slim-ffmpeg-$(uname -m)}/lib/libavcodec.a ]] &&
    ! readelf -d "$VDIRECT_BIN" | grep NEEDED | grep -q libavcodec; then
    assert "omarchy-ambient-vdirect links the slim FFmpeg statically: no libav* NEEDED" \
      bash -c "! readelf -d '$VDIRECT_BIN' | grep NEEDED | grep -Eq 'libav|libswscale|libswresample'"
  fi
  assert "omarchy-ambient-vdirect rejects a malformed --preview-rect with 2" \
    bash -c "'$VDIRECT_BIN' --preview --preview-rect 0,0,320 x.mp4 2>/dev/null; [ \$? -eq 2 ]"
  assert "omarchy-ambient-vdirect rejects a non-numeric --preview-skew with 2" \
    bash -c "'$VDIRECT_BIN' --preview --preview-skew wide x.mp4 2>/dev/null; [ \$? -eq 2 ]"
  assert "omarchy-ambient-vdirect rejects an unknown --backend with 2" \
    bash -c "'$VDIRECT_BIN' --backend gl x.mp4 2>/dev/null; [ \$? -eq 2 ]"
  assert "omarchy-ambient-vdirect rejects an unknown option with 2" \
    bash -c "'$VDIRECT_BIN' --bogus x.mp4 2>/dev/null; [ \$? -eq 2 ]"

  # The hand-over to omarchy-ambient-video: a stub logs what it was given.
  cat >"$scratch/mock-fallback" <<'EOF'
#!/bin/bash
printf '%s\n' "$*" >>"$FALLBACK_LOG"
exit 0
EOF
  chmod +x "$scratch/mock-fallback"
  # Never a real display or compositor: nothing here may reach the session,
  # and every case ends before a VAAPI device, EGL or wl_shm is touched.
  # vdirect_strict is the shipped policy: libmpv only for sound, PQ, a codec
  # or container nothing here decodes, or the other engine's tool modes;
  # anything else exits 75. vdirect allows the old hand-over
  # (OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1) to check the arguments it gets.
  vdirect_strict() {
    env -u HYPRLAND_INSTANCE_SIGNATURE -u OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK -u OMARCHY_AMBIENT_VDIRECT_PATH \
      WAYLAND_DISPLAY=omarchy-ambient-test-none \
      FALLBACK_LOG="$scratch/fallback.log" OMARCHY_AMBIENT_VDIRECT_FALLBACK="$scratch/mock-fallback" \
      "$VDIRECT_BIN" "$@" </dev/null
  }
  vdirect() {
    env -u HYPRLAND_INSTANCE_SIGNATURE -u OMARCHY_AMBIENT_VDIRECT_PATH OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1 \
      WAYLAND_DISPLAY=omarchy-ambient-test-none \
      FALLBACK_LOG="$scratch/fallback.log" OMARCHY_AMBIENT_VDIRECT_FALLBACK="$scratch/mock-fallback" \
      "$VDIRECT_BIN" "$@" </dev/null
  }

  if command -v ffmpeg >/dev/null 2>&1; then
    ffmpeg -nostdin -loglevel error -y -f lavfi -i testsrc=duration=0.4:size=320x180:rate=15 -c:v libx264 -pix_fmt yuv420p "$scratch/vd-h264.mp4" 2>/dev/null ||
      ffmpeg -nostdin -loglevel error -y -f lavfi -i testsrc=duration=0.4:size=320x180:rate=15 -pix_fmt yuv420p "$scratch/vd-h264.mp4"
    ffmpeg -nostdin -loglevel error -y -f lavfi -i testsrc=duration=0.4:size=320x180:rate=15 \
      -f lavfi -i sine=duration=0.4 -shortest -pix_fmt yuv420p "$scratch/vd-audio.mp4"
    ffmpeg -nostdin -loglevel error -y -f lavfi -i testsrc=duration=0.4:size=160x90:rate=10 "$scratch/vd.gif"
    # A track the slim FFmpeg has no decoder for (A-law): libmpv's, or muted.
    ffmpeg -nostdin -loglevel error -y -f lavfi -i testsrc=duration=0.4:size=320x180:rate=15 \
      -f lavfi -i sine=duration=0.4 -shortest -c:a pcm_alaw -pix_fmt yuv420p "$scratch/vd-alaw.mov"

    : >"$scratch/fallback.log"
    vdirect --mute --loop --low-ram --backend vpp --no-fallback --socket "$scratch/vd.sock" "$scratch/vd.gif"
    assert_eq "--no-fallback exits 75 for a file vdirect cannot play" "$?" "75"
    assert "--no-fallback never runs omarchy-ambient-video" test ! -s "$scratch/fallback.log"

    : >"$scratch/fallback.log"
    vdirect --output DP-1 --layer bottom --mute --loop --low-ram --backend vpp --fps 30 --socket "$scratch/vd.sock" "$scratch/vd.gif"
    assert_eq "a GIF hands over untranscoded when there is no display, vdirect-only options removed" \
      "$(cat "$scratch/fallback.log")" "--output DP-1 --layer bottom --mute --fps 30 --socket $scratch/vd.sock $scratch/vd.gif"

    # Sound plays in vdirect now (PipeWire, dlopened): a clip with an AAC
    # track and no --mute is never handed over for it. Here PipeWire is not
    # reachable (a missing library, or no server in the scratch runtime dir):
    # the clip goes on muted, then exits 75 for the missing display.
    nopw=$scratch/missing/libpipewire-0.3.so.0
    : >"$scratch/fallback.log"
    OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB=$nopw vdirect_strict --layer bottom "$scratch/vd-audio.mp4" 2>"$scratch/vd-audio.err"
    assert_eq "an unmuted clip with sound stays in vdirect (exit 75 for the missing display, not a hand-over)" "$?" "75"
    assert "an unmuted clip with sound never hands over to omarchy-ambient-video for its sound" \
      test ! -s "$scratch/fallback.log"
    assert "without PipeWire the sound is muted, said once on stderr" \
      grep -q 'the sound cannot play here (.*libpipewire.*); playing muted' "$scratch/vd-audio.err"
    LD_DEBUG=files vdirect_strict --mute --layer bottom "$scratch/vd-audio.mp4" >"$scratch/vd-mute.ld" 2>&1
    assert "--mute never dlopens an audio library (no libpipewire, no libpulse)" \
      bash -c "! grep -Eq 'libpipewire|libpulse' '$scratch/vd-mute.ld' && ! grep -q 'sound cannot play' '$scratch/vd-mute.ld'"
    LD_DEBUG=files vdirect_strict --layer bottom "$scratch/vd-h264.mp4" >"$scratch/vd-silent.ld" 2>&1
    assert "a clip without an audio track never dlopens an audio library either" \
      bash -c "! grep -Eq 'libpipewire|libpulse' '$scratch/vd-silent.ld'"
    if ldconfig -p 2>/dev/null | grep -q 'libpipewire-0\.3\.so\.0 '; then
      # The real library, with no server to reach (the scratch runtime dir):
      # loaded on demand, refused at connect, muted, no hang.
      : >"$scratch/fallback.log"
      LD_DEBUG=files timeout 20 env -u PIPEWIRE_REMOTE -u PIPEWIRE_RUNTIME_DIR -u PULSE_SERVER -u HYPRLAND_INSTANCE_SIGNATURE \
        -u OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK -u OMARCHY_AMBIENT_VDIRECT_PATH -u OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB \
        XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR" WAYLAND_DISPLAY=omarchy-ambient-test-none FALLBACK_LOG="$scratch/fallback.log" \
        OMARCHY_AMBIENT_VDIRECT_FALLBACK="$scratch/mock-fallback" "$VDIRECT_BIN" --layer bottom "$scratch/vd-audio.mp4" \
        </dev/null >"$scratch/vd-pw.ld" 2>&1
      assert_eq "an unmuted clip loads libpipewire-0.3.so.0 on demand and goes on muted without a server" "$?" "75"
      assert "libpipewire is dlopened only for the unmuted clip with sound" \
        bash -c "grep -q 'file=libpipewire-0.3.so.0' '$scratch/vd-pw.ld' && grep -q 'PipeWire is not running' '$scratch/vd-pw.ld'"
      assert "and it still never hands over" test ! -s "$scratch/fallback.log"
    fi
    : >"$scratch/fallback.log"
    OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB=$nopw vdirect --layer bottom "$scratch/vd-audio.mp4" 2>/dev/null
    assert_eq "OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1 hands a sound PipeWire cannot take to omarchy-ambient-video" \
      "$(cat "$scratch/fallback.log")" "--layer bottom $scratch/vd-audio.mp4"
    : >"$scratch/fallback.log"
    OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB=$nopw vdirect --no-fallback --layer bottom "$scratch/vd-audio.mp4" 2>"$scratch/vd-audio.err"
    assert_eq "--no-fallback keeps it in vdirect, muted (exit 75 for the missing display)" "$?" "75"
    assert "--no-fallback: muted with a note, never handed over" \
      bash -c "! test -s '$scratch/fallback.log' && grep -q 'playing muted' '$scratch/vd-audio.err'"
    # The slim FFmpeg has no A-law decoder; a system FFmpeg may have one.
    if vdirect_strict --mute --check "$scratch/vd-alaw.mov" 2>/dev/null | grep -q 'audio=pcm_alaw(no decoder'; then
      : >"$scratch/fallback.log"
      vdirect_strict --layer bottom "$scratch/vd-alaw.mov" 2>/dev/null
      assert_eq "a sound nothing here decodes (A-law) goes to omarchy-ambient-video with its clip" \
        "$(cat "$scratch/fallback.log")" "--layer bottom $scratch/vd-alaw.mov"
      : >"$scratch/fallback.log"
      vdirect_strict --no-fallback --layer bottom "$scratch/vd-alaw.mov" 2>"$scratch/vd-alaw.err"
      assert "with --no-fallback it plays muted instead" \
        bash -c "! test -s '$scratch/fallback.log' && grep -q 'no decoder for the pcm_alaw audio here.*playing muted' '$scratch/vd-alaw.err'"
    else
      echo "skip A-law hand-over: the FFmpeg this vdirect links decodes A-law (not the slim one)"
    fi

    : >"$scratch/fallback.log"
    vdirect_strict --mute --namespace omarchy-ambient-video "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "no Wayland display (an environment failure) exits 75" "$?" "75"
    assert "a muted clip never hands over to libmpv for an environment failure" test ! -s "$scratch/fallback.log"

    : >"$scratch/fallback.log"
    vdirect_strict --mute --backend shm "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "--backend shm parses (and exits 75 without a display)" "$?" "75"
    vdirect_strict --mute --backend egl "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "--backend egl parses (and exits 75 without a display)" "$?" "75"
    assert "neither forced backend hands over" test ! -s "$scratch/fallback.log"

    : >"$scratch/fallback.log"
    vdirect --mute --namespace omarchy-ambient-video "$scratch/vd-h264.mp4"
    assert_eq "OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1 brings the old hand-over back, before any surface exists" \
      "$(cat "$scratch/fallback.log")" "--mute --namespace omarchy-ambient-video $scratch/vd-h264.mp4"

    : >"$scratch/fallback.log"
    vdirect_strict --output eDP-1 --preview 12 --preview-rect 0,0,320,180 --mute "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "the selector's --preview is vdirect's own: no display exits 75" "$?" "75"
    assert "the preview never runs omarchy-ambient-video" test ! -s "$scratch/fallback.log"

    : >"$scratch/fallback.log"
    vdirect --output eDP-1 --preview --preview-skew 12 --preview-rect 0,0,320,180 --mute "$scratch/vd-h264.mp4"
    assert_eq "an allowed preview hand-over keeps --preview and --preview-rect, drops --preview-skew" \
      "$(cat "$scratch/fallback.log")" "--output eDP-1 --preview --preview-rect 0,0,320,180 --mute $scratch/vd-h264.mp4"

    : >"$scratch/fallback.log"
    vdirect_strict --screensaver --mute "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "--screensaver is vdirect's own now: no display exits 75" "$?" "75"
    assert "the screensaver never hands over to omarchy-ambient-video" test ! -s "$scratch/fallback.log"
    : >"$scratch/fallback.log"
    OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB=$nopw vdirect_strict --screensaver "$scratch/vd-audio.mp4" >"$scratch/vd-ss.err" 2>&1
    assert "a screensaver is muted unless OMARCHY_AMBIENT_SETTING_AUDIO=on: no audio is even tried" \
      bash -c "! grep -q 'sound cannot play' '$scratch/vd-ss.err' && ! test -s '$scratch/fallback.log'"
    OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB=$nopw OMARCHY_AMBIENT_SETTING_AUDIO=on vdirect_strict --screensaver "$scratch/vd-audio.mp4" \
      >"$scratch/vd-ss.err" 2>&1
    assert "with OMARCHY_AMBIENT_SETTING_AUDIO=on the screensaver's sound is tried (muted here, without PipeWire)" \
      grep -q 'sound cannot play here' "$scratch/vd-ss.err"
    : >"$scratch/fallback.log"
    vdirect --screensaver --mute "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "an allowed screensaver hand-over keeps --screensaver" \
      "$(cat "$scratch/fallback.log")" "--screensaver --mute $scratch/vd-h264.mp4"

    # --hwdec, omarchy-ambient-video's option: no = Path D, others = auto.
    : >"$scratch/fallback.log"
    vdirect_strict --hwdec no --mute "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "--hwdec no parses as vdirect's own (Path D): no display exits 75" "$?" "75"
    vdirect_strict --hwdec vaapi --mute "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "--hwdec vaapi parses (auto): no display exits 75" "$?" "75"
    assert "--hwdec never hands over by itself" test ! -s "$scratch/fallback.log"
    vdirect --hwdec no --mute "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "an allowed hand-over passes --hwdec on to omarchy-ambient-video" \
      "$(cat "$scratch/fallback.log")" "--hwdec no --mute $scratch/vd-h264.mp4"

    # --check: no display, no GPU, one line.
    : >"$scratch/fallback.log"
    check_out=$(vdirect_strict --check "$scratch/vd-h264.mp4" 2>/dev/null)
    assert_eq "--check <video> exits 0 for a clip vdirect plays" "$?" "0"
    assert_eq "--check prints one summary line" "$check_out" \
      "ok codec=h264 size=320x180 fps=15.000 decode=vaapi,software audio=none"
    check_out=$(vdirect_strict --check "$scratch/vd-audio.mp4" 2>/dev/null)
    assert "--check names the audio track it would play" grep -q 'audio=aac$' <<<"$check_out"
    check_out=$(vdirect_strict --mute --check "$scratch/vd-alaw.mov" 2>/dev/null)
    if readelf -d "$VDIRECT_BIN" | grep NEEDED | grep -q libavcodec; then
      assert "--check names an A-law track (a system FFmpeg decodes it)" grep -q 'audio=pcm_alaw' <<<"$check_out"
    else
      assert "--check flags a track the slim FFmpeg cannot decode" grep -q 'audio=pcm_alaw(no decoder: libmpv)$' <<<"$check_out"
    fi
    echo "not a video" >"$scratch/vd-notmedia.mp4"
    vdirect_strict --check "$scratch/vd-notmedia.mp4" >/dev/null 2>&1
    assert_eq "--check exits 1 for a file that is no media" "$?" "1"
    vdirect_strict --check "$scratch/missing.mp4" >/dev/null 2>&1
    assert_eq "--check exits 1 for a missing file" "$?" "1"
    assert "--check never hands over or needs a display" test ! -s "$scratch/fallback.log"

    # --intro: before a surface exists (no display here) the hand-over plays
    # the intro once in omarchy-ambient-video, then the loop without --intro.
    ffmpeg -nostdin -loglevel error -y -f lavfi -i testsrc=duration=0.2:size=320x180:rate=15 -pix_fmt yuv420p \
      "$scratch/vd-intro.mp4"
    : >"$scratch/fallback.log"
    vdirect --mute --intro "$scratch/vd-intro.mp4" --socket "$scratch/vd.sock" --loop "$scratch/vd-h264.mp4"
    assert_eq "--intro hands over as the intro once, then the loop alone" \
      "$(cat "$scratch/fallback.log")" "--mute --once $scratch/vd-intro.mp4
--mute --socket $scratch/vd.sock $scratch/vd-h264.mp4"

    : >"$scratch/fallback.log"
    vdirect --mute --intro "$scratch/missing-intro.mp4" "$scratch/vd-h264.mp4" 2>/dev/null
    assert_eq "an unreadable --intro is dropped: the loop plays alone" \
      "$(cat "$scratch/fallback.log")" "--mute $scratch/vd-h264.mp4"

    : >"$scratch/fallback.log"
    env -u OMARCHY_AMBIENT_VDIRECT_FALLBACK OMARCHY_AMBIENT_VDIRECT_FALLBACK="$scratch/missing-engine" \
      OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1 \
      WAYLAND_DISPLAY=omarchy-ambient-test-none "$VDIRECT_BIN" --mute "$scratch/vd.gif" </dev/null 2>/dev/null
    assert_eq "a missing omarchy-ambient-video exits 75 instead of looping" "$?" "75"

    # Every case above hands over before a VAAPI device is opened: the suite
    # never touches a GPU. The headless probe does, so it runs only when asked
    # (OMARCHY_AMBIENT_TEST_VAAPI=1 make test), on the hardware being qualified.
    if [[ ${OMARCHY_AMBIENT_TEST_VAAPI:-0} == 1 ]]; then
      probe=$(timeout 30 "$VDIRECT_BIN" --probe "$scratch/vd-h264.mp4" 2>/dev/null </dev/null || true)
      assert "--probe answers one JSON object with ok and device" \
        bash -c "jq -e 'has(\"ok\") and has(\"device\")' <<<'$probe' >/dev/null"
    fi
  fi
fi

# vdirect's control socket, CPU only: the engine's own ipc_drain/ipc_line
# (main renamed), driven over a socketpair. No display, no VAAPI: a load of a
# file that is no media fails in media_prepare, before anything is touched.
# A load line names two absolute paths, past the old 1024-byte buffer.
slim_dir=${OMARCHY_AMBIENT_SLIM_FFMPEG_DIR:-$(getent passwd "$(id -un)" | cut -d: -f6)/.cache/omarchy-ambient-slim-ffmpeg-$(uname -m)}
glue=()
for g in wlr-layer-shell-unstable-v1 xdg-shell fractional-scale-v1 viewporter linux-dmabuf-v1 alpha-modifier-v1 single-pixel-buffer-v1; do
  [[ -f $ROOT/build/$g.c ]] && glue+=("$ROOT/build/$g.c")
done
av_cflags=() av_libs=()
if [[ -f $slim_dir/lib/libavcodec.a ]]; then
  av_cflags=("-I$slim_dir/include")
  av_libs=("$slim_dir/lib/libavformat.a" "$slim_dir/lib/libavcodec.a" "$slim_dir/lib/libswscale.a")
  # The audio decoders' resampler (a slim build from before them has none: the system's).
  if [[ -f $slim_dir/lib/libswresample.a ]]; then av_libs+=("$slim_dir/lib/libswresample.a"); else av_libs+=(-lswresample); fi
  av_libs+=("$slim_dir/lib/libavutil.a")
  grep -q 'dav1d' "$slim_dir/lib/pkgconfig/libavcodec.pc" 2>/dev/null && av_libs+=(-ldav1d)
  av_libs+=(-lz)
elif pkg-config --exists libavformat libavcodec libswscale libswresample libavutil 2>/dev/null; then
  read -ra av_cflags <<<"$(pkg-config --cflags libavformat libavcodec libswscale libswresample libavutil)"
  read -ra av_libs <<<"$(pkg-config --libs libavformat libavcodec libswscale libswresample libavutil)"
fi
# vdirect_audio.h's PipeWire output: headers only, as the Makefile builds it (never linked).
pw_cflags=()
if pkg-config --exists libpipewire-0.3 2>/dev/null; then
  read -ra pw_cflags <<<"-DOM_VD_HAVE_PIPEWIRE=1 $(pkg-config --cflags libpipewire-0.3)"
fi
if ((${#glue[@]} == 7)) && ((${#av_libs[@]} > 0)) && pkg-config --exists libva libva-drm wayland-client 2>/dev/null; then
  cat >"$scratch/test_vdirect_ipc.c" <<'EOC'
#define main vdirect_main
#include "omarchy-ambient-vdirect.c"
#undef main
#include <assert.h>
#include <pthread.h>

typedef struct {
    int listen_fd;
    pthread_mutex_t mu;
    const char* caps_reply;
    const char* monitors_reply;
    char log[2048];
    int yuv_cmds;
} MockHypr;

static void mock_hypr_set(MockHypr* m, const char* caps, const char* monitors) {
    pthread_mutex_lock(&m->mu);
    m->caps_reply = caps;
    m->monitors_reply = monitors;
    pthread_mutex_unlock(&m->mu);
}

static void* mock_hypr_thread(void* arg) {
    MockHypr* m = arg;
    for (;;) {
        int c = accept(m->listen_fd, NULL, NULL);
        if (c < 0) break;
        char req[256] = { 0 };
        ssize_t n = recv(c, req, sizeof(req) - 1, 0);
        if (n > 0) {
            req[n] = '\0';
            pthread_mutex_lock(&m->mu);
            const char* caps = m->caps_reply;
            const char* mons = m->monitors_reply;
            pthread_mutex_unlock(&m->mu);
            if (!strcmp(req, "ambient caps")) {
                if (!caps) caps = "nv12_ext=1\np010_ext=1\nyuv_import=create_immed\nyuv_bt2020=0\nyuv_overrides=none\n";
                (void)send(c, caps, strlen(caps), MSG_NOSIGNAL);
            } else if (!strcmp(req, "j/monitors") && mons) {
                (void)send(c, mons, strlen(mons), MSG_NOSIGNAL);
            } else if (!strncmp(req, "ambient yuv ", 12)) {
                size_t cur = strlen(m->log);
                snprintf(m->log + cur, sizeof(m->log) - cur, "%s\n", req);
                m->yuv_cmds++;
                (void)send(c, "ok", 2, MSG_NOSIGNAL);
            } else {
                (void)send(c, "unknown request", 15, MSG_NOSIGNAL);
            }
        }
        close(c);
    }
    return NULL;
}

// Sends `line` in two pieces (the first without its newline) and returns the reply.
static void roundtrip(App* app, const char* line, char* reply, size_t sz) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) == 0);
    assert(fcntl(sv[0], F_SETFL, O_NONBLOCK) == 0);
    IpcClient* c = &app->clients[0];
    *c = (IpcClient){ .fd = sv[0], .generation = 1 };
    size_t n = strlen(line), half = n / 2;
    assert(write(sv[1], line, half) == (ssize_t)half);
    ipc_drain(app, c);  // half a line: kept for the rest
    assert(c->len == half);
    assert(write(sv[1], line + half, n - half) == (ssize_t)(n - half) && write(sv[1], "\n", 1) == 1);
    ipc_drain(app, c);
    ssize_t r = read(sv[1], reply, sz - 1);
    assert(r > 0);
    reply[r] = '\0';
    close(sv[1]);
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
}

static bool maps_mention(const char* what) {
    FILE* f = fopen("/proc/self/maps", "re");
    if (!f) return false;
    char line[1024];
    bool found = false;
    while (!found && fgets(line, sizeof(line), f)) found = strstr(line, what) != NULL;
    fclose(f);
    return found;
}

static bool copy_file(const char* from, const char* to) {
    FILE* in = fopen(from, "rb");
    FILE* out = in ? fopen(to, "wb") : NULL;
    bool ok = in && out;
    char buf[65536];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof(buf), in)) > 0) ok = fwrite(buf, 1, n, out) == n;
    if (in) fclose(in);
    if (out) fclose(out);
    return ok;
}

static float peak(const float* s, uint32_t frames) {
    float p = 0;
    for (uint32_t i = 0; i < frames * 2; i++) p = fabsf(s[i]) > p ? fabsf(s[i]) : p;
    return p;
}

// Path D, --hwdec, the sound (mute, failures, decode and sync without
// PipeWire), and the preview's cached downscale. CPU only, no display.
static void stage2_tests(const char* audio_clip, const char* h264_clip, const char* alaw_clip) {
    static App st2;
    App* app = &st2;
    g_app = app;
    app->ipc_fd = app->hypr_fd = app->uevent_fd = app->sfd = -1;
    app->tfd_frame = app->tfd_house = app->tfd_fade = -1;
    app->vs = -1;
    app->loop = true;
    for (int i = 0; i < MAX_IPC_CLIENTS; i++) app->clients[i].fd = -1;
    app->pc_budget = om_vd_pkt_cache_budget(false);
    static char reply[PATH_MAX * 4 + 1024];

    // Path D: a wl_shm buffer's contents are copied at commit, so its
    // release is honoured even while it is the one on screen (current_buf,
    // and an output's `shown`). Ignoring it left that slot held after the
    // next frame replaced it: both slots busy, a 1.5 s watchdog stall.
    struct wl_buffer* b0 = (struct wl_buffer*)(uintptr_t)0x1000;
    struct wl_buffer* b1 = (struct wl_buffer*)(uintptr_t)0x2000;
    struct wl_buffer* v0 = (struct wl_buffer*)(uintptr_t)0x3000;
    Output out = { .app = app, .surface = (struct wl_surface*)(uintptr_t)0x4000, .shown = b1 };
    app->outputs = &out;
    om_vd_shm_ring_zero(&app->shm_ring);
    app->shm_ring.buf[0] = b0;
    app->shm_ring.buf[1] = b1;
    om_vd_shm_ring_mark(&app->shm_ring, 0, 1.0);
    om_vd_shm_ring_mark(&app->shm_ring, 1, 2.0);
    app->current_buf = b1;
    app->stalled = true;
    app->tick_wanted = false;
    buffer_release(app, b0);
    assert(!app->shm_ring.busy[0] && app->shm_ring.busy[1] && app->tick_wanted);
    buffer_release(app, b1);  // the one on screen: released at once all the same
    assert(!app->shm_ring.busy[1]);
    assert(om_vd_shm_ring_pick(&app->shm_ring, b1) == 0);  // never the one on screen
    om_vd_shm_ring_mark(&app->shm_ring, 0, 3.0);
    app->current_buf = b0;
    out.shown = b0;
    assert(om_vd_shm_ring_pick(&app->shm_ring, b0) == 1);  // the slot freed while current: no stall
    om_vd_shm_ring_zero(&app->shm_ring);
    // Unlike a VideoProc dmabuf, which the GPU may still sample: held while on screen.
    app->vpp_buf[0] = v0;
    app->vpp_busy[0] = true;
    app->current_buf = v0;
    buffer_release(app, v0);
    assert(app->vpp_busy[0]);
    app->vpp_buf[0] = NULL;
    app->vpp_busy[0] = false;
    app->current_buf = NULL;
    app->outputs = NULL;
    app->stalled = false;

    // --hwdec, omarchy-ambient-video's option, as a backend request.
    assert(om_vd_hwdec_backend("no") == OM_VD_REQ_SHM && om_vd_hwdec_backend("None") == OM_VD_REQ_SHM);
    assert(om_vd_hwdec_backend("software") == OM_VD_REQ_SHM);
    assert(om_vd_hwdec_backend("auto") == OM_VD_REQ_AUTO && om_vd_hwdec_backend("vaapi") == OM_VD_REQ_AUTO);
    assert(om_vd_hwdec_backend("vaapi-copy") == OM_VD_REQ_AUTO && om_vd_hwdec_backend(NULL) == OM_VD_REQ_AUTO);

    // 4K/5K/6K/8K high-resolution sizing & OWE render-status 1:1 fields.
    {
        int w = 0, h = 0;
        // Path B (VPP) on a 4K display playing an 8K video must stay native 4K (not crushed to 2560).
        om_vd_vpp_target_size(7680, 4320, 3840, 2160, &w, &h);
        assert(w == 3840 && h == 2160);
        // Path B (VPP) on a 4K display playing 3840x2720 stays >= 3840 wide.
        om_vd_vpp_target_size(3840, 2720, 3840, 2160, &w, &h);
        assert(w == 3840 && h == 2720);
        // Path C (EGL) on an 8K display playing 1080p caps window to 1920x1080 (16x less VRAM).
        om_vd_egl_target(7680, 4320, 1920, 1080, 8192, &w, &h);
        assert(w == 1920 && h == 1080);
        // Path C (EGL) on an 8K display playing 4K caps window to 3840x2160.
        om_vd_egl_target(7680, 4320, 3840, 2160, 8192, &w, &h);
        assert(w == 3840 && h == 2160);
        // Path C (EGL) on an 8K display playing 8K keeps 8K on normal RAM, 4096 on low-RAM.
        om_vd_egl_target(7680, 4320, 7680, 4320, 8192, &w, &h);
        assert(w == 7680 && h == 4320);
        om_vd_egl_target(7680, 4320, 7680, 4320, 4096, &w, &h);
        assert(w == 4096 && h == 2304);
        // Path C (EGL) on 3456x2234 Retina playing 1080p keeps exact aspect at 1:1 source density.
        om_vd_egl_target(3456, 2234, 1920, 1080, 8192, &w, &h);
        assert(w == 1671 && h == 1080);
        // 8K DCI (8192x4320 -> 128x68 = 8704 tiles) fits within OM_TD_MAX_TILES.
        assert(OM_TD_MAX_TILES >= 8704);
        roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
        assert(strstr(reply, "\"kind\":\"video\"") && strstr(reply, "\"has_transition\":false"));
    }

    if (!audio_clip || access(audio_clip, R_OK) != 0) return;

    // --mute: nothing of the audio is touched (no dlopen, ring or decoder).
    snprintf(app->video_path, sizeof(app->video_path), "%s", audio_clip);
    app->has_audio = true;
    app->muted = true;
    audio_open_clip(app, 0, false);
    assert(app->audio.state == OM_VD_AUDIO_MUTED && !app->audio.ring_ready && !app->audio.dec && !app->audio.live);
    assert(!maps_mention("libpipewire"));
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"audio\":\"muted\""));
    app->has_audio = false;
    app->muted = false;
    audio_open_clip(app, 0, false);  // no track: off, nothing loaded either
    assert(app->audio.state == OM_VD_AUDIO_OFF && !app->audio.ring_ready && !maps_mention("libpipewire"));
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"audio\":\"off\""));

    // A track nothing here decodes: muted for this clip (a later load is
    // not marked failed); no hand-over once surfaces exist.
    if (alaw_clip && access(alaw_clip, R_OK) == 0 && !avcodec_find_decoder(AV_CODEC_ID_PCM_ALAW)) {
        snprintf(app->video_path, sizeof(app->video_path), "%s", alaw_clip);
        app->has_audio = true;
        audio_open_clip(app, 0, false);
        assert(app->audio.state == OM_VD_AUDIO_MUTED && !app->audio_failed && strstr(app->audio.err, "pcm_alaw"));
        assert(!maps_mention("libpipewire"));  // the codec is checked before any output is opened
    }

    // PipeWire's library missing: muted, remembered, never a crash or a hang.
    setenv("OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB", "/nonexistent/libpipewire-0.3-test.so.0", 1);
    snprintf(app->video_path, sizeof(app->video_path), "%s", audio_clip);
    app->has_audio = true;
    audio_open_clip(app, 0, false);
    assert(app->audio.state == OM_VD_AUDIO_MUTED && app->audio_failed && !app->audio.dec && !app->audio.live);
    audio_open_clip(app, 0, false);  // a later clip does not ask again
    assert(app->audio.state == OM_VD_AUDIO_MUTED);
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"audio\":\"muted\""));
    unsetenv("OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB");
    om_vd_audio_shutdown(&app->audio);

    // Decode, resample and sync without an output: the pump against a
    // video clock, the consumer played by hand.
    OmVdAudio a;
    memset(&a, 0, sizeof(a));
    bool codec_err = true;
    assert(om_vd_audio_decoder_open(&a, audio_clip, 0, &codec_err) && !codec_err && a.dec && !strcmp(a.codec, "aac"));
    assert(om_vd_aring_init(&a.ring, OM_VD_AUDIO_RING_BYTES));
    a.ring_ready = true;
    uint32_t target = (uint32_t)(OM_VD_AUDIO_TARGET_S * OM_VD_AUDIO_RATE);
    static float pcm[48000 * 2];
    // On time: the ring fills to the target, with the sine in it.
    assert(om_vd_audio_fill(&a, 100.0, 100.0, 0.0, 0.0, 0.03));
    uint32_t pend = om_vd_aring_pending(&a.ring);
    assert(pend >= target - 2048 && pend <= target);
    assert(om_vd_aring_pop(&a.ring, pcm, 4800) == 4800 && peak(pcm, 4800) > 0.05f);
    // Early: the video's next pass starts 0.3 s from now; silence first.
    assert(om_vd_audio_decoder_rewind(&a) && !a.eof && a.stage_n == 0);
    om_vd_aring_flush(&a.ring);
    assert(om_vd_aring_pending(&a.ring) == 0);
    assert(om_vd_audio_fill(&a, 200.0, 200.3, 0.0, 0.0, 0.03));
    assert(om_vd_aring_pop(&a.ring, pcm, 48000) == target);  // applies the flush: the new fill alone
    assert(peak(pcm, target) < 1e-6f);                       // 0.27 s due, 0.25 s ahead: all padding
    assert(om_vd_audio_fill(&a, 200.25, 200.3, 0.0, 0.0, 0.03));  // those 0.25 s were heard
    assert(om_vd_aring_pop(&a.ring, pcm, 4800) == 4800 && peak(pcm, 4800) > 0.05f);  // the sine, on time
    // Late: the video is 0.3 s into the pass already; that much is dropped.
    assert(om_vd_audio_decoder_rewind(&a));
    om_vd_aring_flush(&a.ring);
    assert(om_vd_audio_fill(&a, 300.0, 299.7, 0.0, 0.0, 0.03));
    uint32_t late = om_vd_aring_pop(&a.ring, pcm, 48000);
    assert(late > 0 && late < (uint32_t)(0.15 * OM_VD_AUDIO_RATE));  // ~0.4 s clip minus ~0.3 s dropped
    assert(peak(pcm, late) > 0.05f && a.eof);
    // At the end of the pass the pump waits for the video's rewind.
    assert(om_vd_audio_fill(&a, 300.1, 299.7, 0.0, 0.0, 0.03) && om_vd_aring_pending(&a.ring) == 0);
    om_vd_audio_decoder_close(&a);
    om_vd_aring_free(&a.ring);
    assert(!a.dec && !a.fmt && !a.swr);
    assert(!maps_mention("libpipewire"));

    // The preview never transcodes, but takes the wallpaper's cached
    // display-sized copy when there is one (0 ms).
    if (!h264_clip || access(h264_clip, R_OK) != 0) return;
    memset(app, 0, sizeof(*app));
    app->ipc_fd = app->hypr_fd = app->uevent_fd = app->sfd = -1;
    app->tfd_frame = app->tfd_house = app->tfd_fade = -1;
    app->vs = -1;
    app->loop = true;
    app->preview = app->muted = true;
    app->backend_req = OM_VD_REQ_SHM;
    snprintf(app->video_path, sizeof(app->video_path), "%s", h264_clip);
    assert(media_open(app, NULL) == NULL && app->vid_w == 320 && app->vid_h == 180);
    Output small = { .app = app, .mode_w = 160, .mode_h = 90 };
    app->outputs = &small;
    int tw = 0, th = 0;
    assert(om_vd_downscale_size(320, 180, 160, 90, &tw, &th) && tw == 160 && th == 90);
    char cached[PATH_MAX];
    assert(om_transcode_downscale_cache_path(h264_clip, tw, th, cached, sizeof(cached)));
    unlink(cached);
    assert(maybe_downscale(app) == NULL);
    assert(!app->downscaled && !app->play_path[0] && access(cached, F_OK) != 0);  // nothing started
    assert(copy_file(h264_clip, cached));
    assert(maybe_downscale(app) == NULL);
    assert(app->downscaled && !strcmp(app->play_path, cached) && app->fmt);
    avformat_close_input(&app->fmt);
    unlink(cached);
    app->outputs = NULL;
}

int main(int argc, char** argv) {
    assert(argc == 4 || argc == 7);
    static App st;
    App* app = &st;
    g_app = app;
    app->ipc_fd = app->hypr_fd = app->uevent_fd = app->sfd = -1;
    app->tfd_frame = app->tfd_house = app->tfd_fade = -1;
    app->vs = -1;
    app->muted = app->loop = true;
    for (int i = 0; i < MAX_IPC_CLIENTS; i++) app->clients[i].fd = -1;
    app->pc_budget = om_vd_pkt_cache_budget(false);
    av_log_set_level(AV_LOG_QUIET);
    const char* notmedia = argv[1];   // exists, > 1100 bytes, no media
    const char* missing = argv[2];    // as long, does not exist
    const char* hypr_sock = argv[3];  // short AF_UNIX path for mock .socket.sock
    assert(strlen(notmedia) > 1100 && strlen(missing) > 1100);
    static char line[4 * PATH_MAX + 256], esc1[2 * PATH_MAX], esc2[2 * PATH_MAX], reply[PATH_MAX * 4 + 1024];

    json_escape(notmedia, esc1, sizeof(esc1));
    json_escape(missing, esc2, sizeof(esc2));
    snprintf(line, sizeof(line), "{\"cmd\":\"load\",\"path\":\"%s\",\"intro\":\"%s\",\"loop\":true}", esc1, esc2);
    assert(strlen(line) > 2200);
    roundtrip(app, line, reply, sizeof(reply));
    assert(strstr(reply, "\"error\":\"invalid intro path\""));  // both paths read whole: the intro is checked

    snprintf(line, sizeof(line), "{\"cmd\":\"load\",\"path\":\"%s\",\"loop\":true}", esc1);
    assert(strlen(line) > 1100);
    roundtrip(app, line, reply, sizeof(reply));
    assert(strstr(reply, "\"ok\":false") && !strstr(reply, "invalid media path") && !strstr(reply, "missing cmd"));
    assert(app->video_path[0] == '\0' && !app->dec);  // refused before anything changed

    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"backend\":\"vdirect\""));
    assert(strstr(reply, "\"pc_bytes\":0,\"pc_budget\":2097152,\"pc_complete\":false"));
    assert(strstr(reply, "\"retire_slots\":2"));
    assert(strstr(reply, "\"yuv_matrix\":\"auto\",\"yuv_range\":\"auto\""));
    assert(strstr(reply, "\"hdr_output\":false,\"hdr_yuv_cm\":false"));

    // Zero-fork Hyprland .socket.sock `ambient yuv` lifecycle: caps discovery,
    // sub-720p BT.709 sync, deduplication, BT.2020/full swap, hotplug/unplug
    // (including wl_wake_wanted before wl_output.done), and auto/auto exit reset.
    MockHypr mh = { .listen_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), .mu = PTHREAD_MUTEX_INITIALIZER };
    assert(mh.listen_fd >= 0);
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    unlink(hypr_sock);
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", hypr_sock);
    assert(bind(mh.listen_fd, (struct sockaddr*)&addr, sizeof(addr)) == 0 && listen(mh.listen_fd, 8) == 0);
    pthread_t th;
    assert(pthread_create(&th, NULL, mock_hypr_thread, &mh) == 0);

    snprintf(app->hypr_sock, sizeof(app->hypr_sock), "%s", hypr_sock);
    hypr_query_caps(app);
    assert(app->nv12_ext && app->p010_ext && app->yuv_create_immed && app->yuv_overrides && !app->hypr_yuv_dirty);

    Output o1 = { .app = app, .named = true, .wl_done = true, .configured = true, .mapped = true };
    Output o2 = { .app = app, .named = true, .wl_done = true, .configured = true, .mapped = true };
    snprintf(o1.name, sizeof(o1.name), "eDP-1");
    snprintf(o2.name, sizeof(o2.name), "DP-1");
    o1.next = &o2;
    app->outputs = &o1;
    app->surfaces_enabled = true;
    app->path = OM_VD_PATH_NV12;
    app->extra_surfaces = 5;
    app->first_frame_shown = true;
    app->armed_due = now_mono() + 0.040;
    assert(!wl_wake_wanted(app));  // steady lazy playback sleeps through Wayland releases

    // Stream open with sub-720p BT.709 narrow -> sends once per output, deduplicates repeat.
    app_update_yuv_hint(app, AVCOL_SPC_BT709, AVCOL_RANGE_MPEG, 640, 360);
    hypr_sync_yuv(app);
    assert(mh.yuv_cmds == 2);
    assert(strstr(mh.log, "ambient yuv eDP-1 bt709 narrow\n") && strstr(mh.log, "ambient yuv DP-1 bt709 narrow\n"));
    hypr_sync_yuv(app);  // e.g. intro -> loop with identical color
    assert(mh.yuv_cmds == 2);
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"yuv_matrix\":\"bt709\",\"yuv_range\":\"narrow\""));

    // Swap to 10-bit BT.2020 full-range -> sends updated hint to both outputs.
    app_update_yuv_hint(app, AVCOL_SPC_BT2020_NCL, AVCOL_RANGE_JPEG, 3840, 2160);
    hypr_sync_yuv(app);
    assert(mh.yuv_cmds == 4);
    assert(strstr(mh.log, "ambient yuv eDP-1 bt2020 full\n") && strstr(mh.log, "ambient yuv DP-1 bt2020 full\n"));
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"yuv_matrix\":\"bt2020\",\"yuv_range\":\"full\""));

    // Hotplug HDMI-A-1 during steady lazy playback: before wl_output.done,
    // wl_wake_wanted forces Wayland socket wakeups so configure is never missed.
    Output o3 = { .app = app, .named = true, .wl_done = false };
    snprintf(o3.name, sizeof(o3.name), "HDMI-A-1");
    o2.next = &o3;
    app->armed_due = now_mono() + 0.040;
    assert(wl_wake_wanted(app));
    o3.wl_done = true;
    hypr_sync_yuv(app);  // only HDMI-A-1 gets a command; eDP-1 & DP-1 are deduplicated
    assert(mh.yuv_cmds == 5 && strstr(mh.log, "ambient yuv HDMI-A-1 bt2020 full\n"));

    // Unplug HDMI-A-1 -> resets HDMI-A-1 to auto auto immediately.
    hypr_reset_output_yuv(app, &o3);
    o2.next = NULL;
    assert(mh.yuv_cmds == 6 && strstr(mh.log, "ambient yuv HDMI-A-1 auto auto\n"));

    // VPP format-depth check: 8-bit YUV420P/NV12 keeps the ring; 8-bit <-> 10-bit P010 rebuilds it.
    assert(pix_fmt_bit_depth(AV_PIX_FMT_NV12) == 8 && pix_fmt_bit_depth(AV_PIX_FMT_YUV420P) == 8);
    assert(pix_fmt_bit_depth(AV_PIX_FMT_P010) == 10 && pix_fmt_bit_depth(AV_PIX_FMT_YUV420P10LE) == 10);

    // Path switch NV12 -> VPP resets YUV overrides to auto auto; switching back restores them.
    app_update_yuv_hint(app, AVCOL_SPC_BT2020_CL, AVCOL_RANGE_JPEG, 3840, 2160);
    hypr_sync_yuv(app);
    assert(mh.yuv_cmds == 6);   // BT2020_CL + JPEG is still bt2020/full: deduplicated!
    app->path = OM_VD_PATH_VPP;
    hypr_sync_yuv(app);
    assert(mh.yuv_cmds == 8);   // both outputs reset to auto auto on BGRX VPP path
    app->path = OM_VD_PATH_NV12;
    hypr_sync_yuv(app);
    assert(mh.yuv_cmds == 10);

    // HDR detection on Hyprland j/monitors JSON disables Path A NV12 external
    // textures (Hyprland 0.57 skips SH_FEAT_CM on SH_FRAG_EXT, washing out SDR
    // video on HDR screens), while SDR monitors keep NV12 active.
    assert(om_vd_monitors_json_has_hdr(
        "[{\"name\":\"eDP-1\",\"colorManagementPreset\":\"hdr\"}]", ""));
    assert(om_vd_monitors_json_has_hdr(
        "[{\"name\":\"eDP-1\",\"colorManagementPreset\":\"hdredid\"}]", "eDP-1"));
    assert(!om_vd_monitors_json_has_hdr(
        "[{\"name\":\"eDP-1\",\"colorManagementPreset\":\"srgb\"},{\"name\":\"DP-1\",\"colorManagementPreset\":\"hdr\"}]",
        "eDP-1"));
    assert(om_vd_monitors_json_has_hdr(
        "[{\"name\":\"eDP-1\",\"colorManagementPreset\":\"srgb\"},{\"name\":\"DP-1\",\"colorManagementPreset\":\"hdr\"}]",
        "DP-1"));
    assert(!om_vd_monitors_json_has_hdr(
        "[{\"name\":\"HDMI-A-3\",\"colorManagementPreset\":\"srgb\"}]", ""));

    // Clean exit -> resets remaining outputs to auto auto once.
    app_cleanup(app);
    assert(mh.yuv_cmds == 12);
    assert(strstr(mh.log, "ambient yuv eDP-1 auto auto\n") && strstr(mh.log, "ambient yuv DP-1 auto auto\n"));
    app_cleanup(app);
    assert(mh.yuv_cmds == 12);

    // HDR monitor + `hdr_yuv_cm` capability matrix via hypr_query_caps() and status JSON:
    const char* hdr_mons = "[{\"name\":\"eDP-1\",\"colorManagementPreset\":\"hdr\"}]";
    // 1) Old plugin (no hdr_yuv_cm): disables NV12 on HDR; status hdr_output=true, hdr_yuv_cm=false.
    mock_hypr_set(&mh, "nv12_ext=1\np010_ext=1\nyuv_import=create_immed\nyuv_overrides=none\n", hdr_mons);
    hypr_query_caps(app);
    assert(app->hdr_output && app->hdr_yuv_cm == 0 && !app->nv12_ext && !app->p010_ext && !app->yuv_overrides);
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"nv12_ext\":false") && strstr(reply, "\"hdr_output\":true,\"hdr_yuv_cm\":false"));

    // 2) hdr_yuv_cm=0: disables NV12 on HDR; status hdr_output=true, hdr_yuv_cm=false.
    mock_hypr_set(&mh, "nv12_ext=1\np010_ext=1\nyuv_import=create_immed\nyuv_overrides=none\nhdr_yuv_cm=0\n", hdr_mons);
    hypr_query_caps(app);
    assert(app->hdr_output && app->hdr_yuv_cm == 0 && !app->nv12_ext && !app->p010_ext && !app->yuv_overrides);
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"nv12_ext\":false") && strstr(reply, "\"hdr_output\":true,\"hdr_yuv_cm\":false"));

    // 3) hdr_yuv_cm=unknown (lazy probe): keeps NV12 enabled on HDR; status hdr_output=true, hdr_yuv_cm=true.
    mock_hypr_set(&mh, "nv12_ext=1\np010_ext=1\nyuv_import=create_immed\nyuv_overrides=none\nhdr_yuv_cm=unknown\n",
                  hdr_mons);
    hypr_query_caps(app);
    assert(app->hdr_output && app->hdr_yuv_cm == 2 && app->nv12_ext && app->p010_ext && app->yuv_overrides);
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"nv12_ext\":true") && strstr(reply, "\"hdr_output\":true,\"hdr_yuv_cm\":true"));

    // 4) hdr_yuv_cm=1 (active): keeps NV12 enabled on HDR; status hdr_output=true, hdr_yuv_cm=true.
    mock_hypr_set(&mh, "nv12_ext=1\np010_ext=1\nyuv_import=create_immed\nyuv_overrides=none\nhdr_yuv_cm=1\n", hdr_mons);
    hypr_query_caps(app);
    assert(app->hdr_output && app->hdr_yuv_cm == 1 && app->nv12_ext && app->p010_ext && app->yuv_overrides);
    roundtrip(app, "{\"cmd\":\"status\"}", reply, sizeof(reply));
    assert(strstr(reply, "\"nv12_ext\":true") && strstr(reply, "\"hdr_output\":true,\"hdr_yuv_cm\":true"));

    shutdown(mh.listen_fd, SHUT_RDWR);
    close(mh.listen_fd);
    pthread_join(th, NULL);
    unlink(hypr_sock);
    if (argc == 7) stage2_tests(argv[4], argv[5], argv[6]);
    return 0;
}
EOC
  long_dir=$scratch
  for i in 1 2 3 4 5 6; do long_dir=$long_dir/$(printf 'd%.0s' {1..190})$i; done
  mkdir -p "$long_dir"
  echo "not a video" >"$long_dir/not-media.mp4"
  # shellcheck disable=SC2046
  assert "vdirect's IPC harness builds (engine source, main renamed) with -Wall -Wextra -Werror" \
    cc -O1 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Werror -I"$ROOT/build" -I"$ROOT/video" "${av_cflags[@]}" \
    "${pw_cflags[@]}" $(pkg-config --cflags libva libva-drm wayland-client) -o "$scratch/test_vdirect_ipc" "$scratch/test_vdirect_ipc.c" \
    "${glue[@]}" "${av_libs[@]}" $(pkg-config --libs libva libva-drm wayland-client) -ldl -lpthread -lm
  assert "a load line of two long paths (> 2 KiB), status yuv_matrix/yuv_range, and zero-fork ambient yuv socket lifecycle" \
    "$scratch/test_vdirect_ipc" "$long_dir/not-media.mp4" "$long_dir/missing-intro.mp4" "$scratch/hypr.sock"
  if [[ -f $scratch/vd-audio.mp4 && -f $scratch/vd-h264.mp4 ]]; then
    assert "Path D releases a wl_shm buffer while on screen (no stall), --hwdec, --mute loads no audio, sound muted when PipeWire or the codec fails, decode+resample+A/V sync, preview reuses a cached downscale" \
      "$scratch/test_vdirect_ipc" "$long_dir/not-media.mp4" "$long_dir/missing-intro.mp4" "$scratch/hypr.sock" \
      "$scratch/vd-audio.mp4" "$scratch/vd-h264.mp4" "$scratch/vd-alaw.mov"
  fi
else
  echo "skip vdirect IPC harness: protocol glue (make build/omarchy-ambient-vdirect) or libav*/libva/wayland-client missing"
fi

# Path D's wl_shm ring and swscale conversion, CPU only: the ring's LRU over
# two slots (fake buffers: no compositor), then real conversions of a
# BT.709 frame into opaque BGR0 and into the preview's masked, premultiplied
# BGRA. No display, no GPU.
if ((${#av_libs[@]} > 0)) && pkg-config --exists wayland-client 2>/dev/null; then
  cat >"$scratch/test_vdirect_shm.c" <<'EOC'
#define _GNU_SOURCE
#include "vdirect_shm.h"
#include <assert.h>
#include <stdio.h>

static void fill_red_blue(AVFrame* f) {
    // BT.709 narrow: red (63,102,240) on the left half, blue (32,240,118) on the right.
    for (int y = 0; y < f->height; y++)
        for (int x = 0; x < f->width; x++) f->data[0][y * f->linesize[0] + x] = x < f->width / 2 ? 63 : 32;
    for (int y = 0; y < f->height / 2; y++)
        for (int x = 0; x < f->width / 2; x++) {
            bool left = x < f->width / 4;
            f->data[1][y * f->linesize[1] + x] = left ? 102 : 240;
            f->data[2][y * f->linesize[2] + x] = left ? 240 : 118;
        }
}

static const uint8_t* px_at(const uint8_t* img, int stride, int x, int y) {
    return img + (size_t)y * (size_t)stride + (size_t)x * 4;
}

int main(void) {
    OmVdShmRing r;
    om_vd_shm_ring_zero(&r);
    assert(r.fd == -1 && !om_vd_shm_ring_ready(&r));
    assert(!om_vd_shm_ring_init(&r, NULL, 64, 64, false, NULL, NULL));  // no wl_shm: no ring
    assert(r.fd == -1 && !r.map && !r.buf[0]);

    // LRU over two slots: never the one on screen, never a held one, oldest first.
    static uint8_t mem[32];
    struct wl_buffer* b0 = (struct wl_buffer*)(uintptr_t)0x10;
    struct wl_buffer* b1 = (struct wl_buffer*)(uintptr_t)0x20;
    r.buf[0] = b0;
    r.buf[1] = b1;
    r.map = mem;
    r.slot_size = 16;
    r.map_size = sizeof(mem);
    assert(om_vd_shm_ring_ready(&r));
    assert(om_vd_shm_ring_pick(&r, NULL) == 0);
    om_vd_shm_ring_mark(&r, 0, 1.0);
    assert(om_vd_shm_ring_pick(&r, b0) == 1);
    om_vd_shm_ring_mark(&r, 1, 2.0);
    assert(om_vd_shm_ring_pick(&r, b1) == -1);  // both held: wait for a release
    assert(om_vd_shm_ring_release(&r, b0) && !om_vd_shm_ring_release(&r, (struct wl_buffer*)(uintptr_t)0x30));
    assert(om_vd_shm_ring_pick(&r, b1) == 0);
    assert(om_vd_shm_ring_release(&r, b1));
    assert(om_vd_shm_ring_pick(&r, NULL) == 0);  // used longest ago
    assert(om_vd_shm_ring_pick(&r, b0) == 1);    // but not the one on screen
    om_vd_shm_ring_mark(&r, 0, 5.0);
    om_vd_shm_ring_mark(&r, 1, 6.0);
    assert(om_vd_shm_ring_expire(&r, 7.0, 3.0, b1) == 0);   // not late yet
    assert(om_vd_shm_ring_expire(&r, 10.0, 3.0, b1) == 1);  // the late one, not the one on screen
    assert(!r.busy[0] && r.busy[1]);
    assert(om_vd_shm_ring_pixels(&r, 1) == mem + 16 && !om_vd_shm_ring_pixels(&r, 2));
    om_vd_shm_ring_zero(&r);  // the fake buffers are never destroyed

    // A 64x32 BT.709 narrow frame, red | blue.
    AVFrame* f = av_frame_alloc();
    f->format = AV_PIX_FMT_YUV420P;
    f->width = 64;
    f->height = 32;
    assert(av_frame_get_buffer(f, 0) == 0);
    f->colorspace = AVCOL_SPC_BT709;
    f->color_range = AVCOL_RANGE_MPEG;
    fill_red_blue(f);
    OmVdShmConv c;
    om_vd_shm_conv_init(&c);
    static uint8_t img[32 * 16 * 4];
    const int stride = 32 * 4;
    assert(om_vd_shm_convert(&c, f, (OmVdRect){ 0, 0, 64, 32 }, img, stride, 32, 16, false, 0, 0));
    const uint8_t* p = px_at(img, stride, 4, 8);  // BGR0
    assert(p[2] > 235 && p[1] < 20 && p[0] < 20);
    p = px_at(img, stride, 28, 8);
    assert(p[0] > 235 && p[1] < 20 && p[2] < 20);
    // The crop is a plane offset: the right half alone is all blue.
    assert(om_vd_shm_convert(&c, f, (OmVdRect){ 32, 0, 32, 32 }, img, stride, 32, 16, false, 0, 0));
    p = px_at(img, stride, 2, 8);
    assert(p[0] > 235 && p[2] < 20);
    // The preview: premultiplied BGRA, transparent outside the slanted box.
    assert(om_vd_shm_convert(&c, f, (OmVdRect){ 0, 0, 64, 32 }, img, stride, 32, 16, true, 4.0f, 1.0f));
    p = px_at(img, stride, 8, 8);
    assert(p[3] == 255 && p[2] > 235);
    p = px_at(img, stride, 0, 8);  // left of the slanted edge
    assert(p[0] == 0 && p[1] == 0 && p[2] == 0 && p[3] == 0);
    p = px_at(img, stride, 16, 0);  // the top inset
    assert(p[3] == 0);
    for (int i = 0; i < 32 * 16; i++) assert(img[i * 4] <= img[i * 4 + 3] && img[i * 4 + 2] <= img[i * 4 + 3]);
    // Colour details follow the frame: a full-range BT.601 frame converts as such.
    f->colorspace = AVCOL_SPC_SMPTE170M;
    f->color_range = AVCOL_RANGE_JPEG;
    memset(f->data[0], 255, (size_t)f->linesize[0] * 32);
    memset(f->data[1], 128, (size_t)f->linesize[1] * 16);
    memset(f->data[2], 128, (size_t)f->linesize[2] * 16);
    assert(om_vd_shm_convert(&c, f, (OmVdRect){ 0, 0, 64, 32 }, img, stride, 32, 16, false, 0, 0));
    assert(c.cs == SWS_CS_ITU601 && c.range == 1);
    p = px_at(img, stride, 16, 8);
    assert(p[0] > 250 && p[1] > 250 && p[2] > 250);
    assert(!om_vd_shm_convert(&c, NULL, (OmVdRect){ 0, 0, 64, 32 }, img, stride, 32, 16, false, 0, 0));
    assert(!om_vd_shm_convert(&c, f, (OmVdRect){ 0, 0, 0, 32 }, img, stride, 32, 16, false, 0, 0));
    om_vd_shm_conv_free(&c);
    av_frame_free(&f);
    return 0;
}
EOC
  # shellcheck disable=SC2046
  assert "vdirect_shm.h (Path D) compiles cleanly with -Wall -Wextra -Werror" \
    cc -O1 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/video" "${av_cflags[@]}" $(pkg-config --cflags wayland-client) \
    -o "$scratch/test_vdirect_shm" "$scratch/test_vdirect_shm.c" "${av_libs[@]}" \
    $(pkg-config --libs wayland-client) $(pkg-config --libs libva libva-drm 2>/dev/null) -lm -lpthread
  assert "Path D: shm ring LRU, BT.709 BGR0 conversion and crop, the preview's masked premultiplied BGRA" \
    "$scratch/test_vdirect_shm"
else
  echo "skip vdirect Path D test: libav*/wayland-client missing"
fi

# 2c. Engine routing in sources/video/run: OMARCHY_AMBIENT_VIDEO_BACKEND.
cat >"$scratch/mock-vdirect" <<'EOF'
#!/bin/bash
[[ $1 == --help ]] && exit 0
echo "vdirect fallback=${OMARCHY_AMBIENT_VDIRECT_FALLBACK:-} $*" >>"$ROUTE_LOG"
EOF
cat >"$scratch/mock-mpv" <<'EOF'
#!/bin/bash
echo "mpv $*" >>"$ROUTE_LOG"
EOF
cat >"$scratch/broken-vdirect" <<'EOF'
#!/bin/bash
# Stands for a binary whose shared libraries are missing.
exit 127
EOF
chmod +x "$scratch/mock-vdirect" "$scratch/mock-mpv" "$scratch/broken-vdirect"
route() {
  : >"$scratch/route.log"
  env ROUTE_LOG="$scratch/route.log" OMARCHY_AMBIENT_VIDEO_BIN="$scratch/mock-mpv" "$@" \
    "$ROOT/sources/video/run" "$scratch/clip.mp4" </dev/null
  cut -d' ' -f1-2 "$scratch/route.log"
}
assert_eq "auto routes a background clip to vdirect, with omarchy-ambient-video as its fallback" \
  "$(route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect")" "vdirect fallback=$scratch/mock-mpv"
assert_eq "OMARCHY_AMBIENT_VIDEO_BACKEND=vdirect forces vdirect" \
  "$(route OMARCHY_AMBIENT_VIDEO_BACKEND=vdirect OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect")" "vdirect fallback=$scratch/mock-mpv"
assert_eq "OMARCHY_AMBIENT_VIDEO_BACKEND=mpv forces omarchy-ambient-video" \
  "$(route OMARCHY_AMBIENT_VIDEO_BACKEND=mpv OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect")" "mpv --namespace"
assert_eq "the screensaver keeps omarchy-ambient-video" \
  "$(route OMARCHY_AMBIENT_PLACEMENT=screensaver OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect")" "mpv --namespace"
assert_eq "a vdirect that cannot load its libraries is skipped" \
  "$(route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/broken-vdirect")" "mpv --namespace"
assert_eq "an explicit OMARCHY_AMBIENT_VIDEO_BIN alone pins omarchy-ambient-video" \
  "$(route)" "mpv --namespace"
route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect" OMARCHY_AMBIENT_SETTING_FPS=30 OMARCHY_AMBIENT_OUTPUT=DP-2 >/dev/null
assert "vdirect gets the same arguments as omarchy-ambient-video" \
  grep -q -- "--namespace omarchy-ambient-video --layer bottom --on-battery 20fps --output DP-2 --mute --fps 30 $scratch/clip.mp4" "$scratch/route.log"
route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect" >/dev/null
assert "a background clip is muted by default, so a clip with a sound track stays in vdirect" \
  grep -q -- " --mute $scratch/clip.mp4" "$scratch/route.log"
route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect" OMARCHY_AMBIENT_SETTING_AUDIO=on >/dev/null
assert "audio=on in the source keeps the sound" bash -c "! grep -q -- '--mute' '$scratch/route.log'"
route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect" OMARCHY_AMBIENT_PLACEMENT=screensaver >/dev/null
assert "the screensaver is muted once" bash -c "[ \$(grep -o -- '--mute' '$scratch/route.log' | wc -l) -eq 1 ]"
printf 'fake-intro' >"$scratch/intro.mp4"
route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect" OMARCHY_AMBIENT_INTRO="$scratch/intro.mp4" >/dev/null
assert "a theme intro goes to vdirect as --intro, before the loop it leads into" \
  grep -q -- "^vdirect .* --intro $scratch/intro.mp4 --mute $scratch/clip.mp4\$" "$scratch/route.log"
route OMARCHY_AMBIENT_VIDEO_BACKEND=mpv OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect" \
  OMARCHY_AMBIENT_INTRO="$scratch/intro.mp4" >/dev/null
assert "omarchy-ambient-video never gets --intro: it plays the loop alone" \
  bash -c "grep -q -- '^mpv .* $scratch/clip.mp4\$' '$scratch/route.log' && ! grep -q -- '--intro' '$scratch/route.log'"
route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/broken-vdirect" OMARCHY_AMBIENT_INTRO="$scratch/intro.mp4" >/dev/null
assert "nor does it when vdirect cannot load" bash -c "! grep -q -- '--intro' '$scratch/route.log'"
route OMARCHY_AMBIENT_VDIRECT_BIN="$scratch/mock-vdirect" OMARCHY_AMBIENT_INTRO="$scratch/missing.mp4" >/dev/null
assert "an unreadable intro is left out" bash -c "! grep -q -- '--intro' '$scratch/route.log'"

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

# set-background routing: the theme intro plays in vdirect when it is installed,
# in omarchy-ambient-video with OMARCHY_AMBIENT_VIDEO_BACKEND=mpv.
cat >"$mock_bin/mock-vdirect" <<'EOF2'
#!/bin/bash
[[ $1 == --help ]] && exit 0
echo "mock-vdirect fallback=${OMARCHY_AMBIENT_VDIRECT_FALLBACK:-} $*" >>"$MOCK_LOG"
exit 0
EOF2
chmod +x "$mock_bin/mock-vdirect"
: >"$scratch/mock.log"
OMARCHY_AMBIENT_VDIRECT_BIN="$mock_bin/mock-vdirect" run_amb set-background "$scratch/theme/dawn.jpg"
assert "set-background with theme intro runs it in vdirect, omarchy-ambient-video as its fallback" \
  grep -q -- "-E OMARCHY_AMBIENT_VDIRECT_FALLBACK=$mock_bin/mock-video $mock_bin/mock-vdirect --once --mute --to-still $scratch/theme/dawn.jpg --to-fade-ms 750" "$scratch/mock.log"
assert "an intro that ends on its still runs in a unit of its own: nothing waits for it" \
  bash -c "grep -q -- '^systemd-run --user --quiet --collect --unit=omarchy-ambient-intro ' '$scratch/mock.log' &&
    [ \"\$(cat '$scratch/run/omarchy-ambient/intro.pid')\" = unit ]"
assert "and it still stops the live background and sets the still under it" \
  bash -c "grep -qx 'systemctl --user stop omarchy-ambient' '$scratch/mock.log' && grep -q 'bg-set $scratch/theme/dawn.jpg' '$scratch/mock.log'"
printf 'fake-still5' >"$scratch/theme/plain-next.png"
: >"$scratch/mock.log"
OMARCHY_AMBIENT_VDIRECT_BIN="$mock_bin/mock-vdirect" run_amb set-background "$scratch/theme/plain-next.png"
assert "a newer switch stops the intro unit still playing" \
  grep -q "systemctl --user stop omarchy-ambient-intro.service" "$scratch/mock.log"
: >"$scratch/mock.log"
OMARCHY_AMBIENT_VIDEO_BACKEND=mpv OMARCHY_AMBIENT_VDIRECT_BIN="$mock_bin/mock-vdirect" run_amb set-background "$scratch/theme/dawn.jpg"
assert "OMARCHY_AMBIENT_VIDEO_BACKEND=mpv keeps the theme intro in omarchy-ambient-video" \
  bash -c "grep -q 'mock-video --once --mute --to-still' '$scratch/mock.log' && ! grep -q mock-vdirect '$scratch/mock.log'"

# set-background routing: still + loops/<stem>.mp4 on AC -> loop video
printf 'fake-still2' >"$scratch/theme/ocean.jpg"
printf 'fake-loop' >"$scratch/theme/loops/ocean.mp4"
: >"$scratch/mock.log"
run_amb set-background "$scratch/theme/ocean.jpg"
assert "set-background with theme loop on AC launches video loop" \
  grep -q "supervise video $scratch/theme/loops/ocean.mp4" "$scratch/mock.log"

# set-background routing: still + intro + loop in vdirect -> ONE unit, ONE
# process: the intro, then the loop under its last frame. Nothing blocks on
# the intro, and no separate intro process runs.
printf 'fake-still4' >"$scratch/theme/dusk.jpg"
printf 'fake-intro4' >"$scratch/theme/intros/dusk.mp4"
printf 'fake-loop4' >"$scratch/theme/loops/dusk.mp4"
: >"$scratch/mock.log"
start_ns=$(date +%s%N)
OMARCHY_AMBIENT_VDIRECT_BIN="$mock_bin/mock-vdirect" run_amb set-background "$scratch/theme/dusk.jpg"
took_ms=$((($(date +%s%N) - start_ns) / 1000000))
assert "intro + loop in vdirect start one unit that carries the intro" \
  grep -q -- "-E OMARCHY_AMBIENT_INTRO=$scratch/theme/intros/dusk.mp4 .*supervise video $scratch/theme/loops/dusk.mp4" "$scratch/mock.log"
assert_eq "intro + loop in vdirect start exactly one unit" "$(grep -c '^systemd-run' "$scratch/mock.log")" "1"
assert "and spawn no separate intro process or intro unit" \
  bash -c "! grep -q -- '--once' '$scratch/mock.log' && ! grep -q 'mock-vdirect' '$scratch/mock.log' && ! grep -q 'omarchy-ambient-intro' '$scratch/mock.log'"
assert "intro + loop save the loop as the background and set the still under it" \
  bash -c "grep -qx 'choice=$scratch/theme/loops/dusk.mp4' '$scratch/config/omarchy/ambient/background.conf' && grep -q 'bg-set $scratch/theme/dusk.jpg' '$scratch/mock.log'"
assert "intro + loop return without waiting for the intro (${took_ms} ms)" test "$took_ms" -lt 5000
: >"$scratch/mock.log"
OMARCHY_AMBIENT_VIDEO_BACKEND=mpv OMARCHY_AMBIENT_VDIRECT_BIN="$mock_bin/mock-vdirect" run_amb set-background "$scratch/theme/dusk.jpg"
assert "with OMARCHY_AMBIENT_VIDEO_BACKEND=mpv the intro plays first, then the loop's unit, without --intro" \
  bash -c "grep -q 'mock-video --once --mute --layer bottom --namespace omarchy-ambient-video --socket $scratch/run/omarchy-ambient/video.sock $scratch/theme/intros/dusk.mp4' '$scratch/mock.log' &&
    grep -q -- '-E OMARCHY_AMBIENT_INTRO= .*supervise video $scratch/theme/loops/dusk.mp4' '$scratch/mock.log' &&
    [ \"\$(grep -n mock-video '$scratch/mock.log' | head -1 | cut -d: -f1)\" -lt \"\$(grep -n 'supervise video' '$scratch/mock.log' | cut -d: -f1)\" ]"

# set-background routing: plain still -> stops unit & sets still
printf 'fake-still3' >"$scratch/theme/plain.png"
: >"$scratch/mock.log"
run_amb set-background "$scratch/theme/plain.png"
assert "set-background on plain still runs omarchy-theme-bg-set" \
  grep -q "bg-set $scratch/theme/plain.png" "$scratch/mock.log"

# owe_intro_cmd (`omarchy-ambient intro`) honors --to-fade-ms 300 with --to-still
ln -sfn "$scratch/theme/dawn.jpg" "$scratch/home/.local/state/omarchy/current/background"
: >"$scratch/mock.log"
run_amb intro "$scratch/theme/intros/dawn.mp4"
assert "owe intro passes --socket and --to-still with --to-fade-ms 300 instead of --fade-ms 300" \
  grep -q -- "mock-video --namespace omarchy-ambient-video --layer bottom --once --mute --socket $scratch/run/omarchy-ambient/video.sock --to-still $(realpath "$scratch/theme/dawn.jpg") --to-fade-ms 300 $scratch/theme/intros/dawn.mp4" "$scratch/mock.log"
rm -f "$scratch/home/.local/state/omarchy/current/background"

# 4. A new clip into the vdirect that runs (IPC load), in place: no unit
# restart, no snapshot. Anything a restart is right for falls back to one.
hot_run=$scratch/run/omarchy-ambient
hot_sock=$hot_run/video.sock
hot_live=$scratch/home/.local/state/omarchy/ambient
hot_conf=$scratch/config/omarchy/ambient/background.conf
cat >"$mock_bin/systemctl" <<EOF
#!/bin/bash
echo "systemctl \$*" >>"\$MOCK_LOG"
[[ \$2 == is-active ]] && exit 1
[[ \$* == *is-active* && -f '$scratch/unit-inactive' ]] && exit 1
exit 0
EOF
cat >"$mock_bin/socat" <<EOF
#!/bin/bash
read -r line
echo "socat \$*|\$line" >>"\$MOCK_LOG"
case \$line in
  *'"cmd":"status"'*) printf '{"ok":true,"status":"ok","backend":"%s"}\n' "\$(cat '$scratch/engine-backend' 2>/dev/null || echo vdirect)" ;;
  *'"cmd":"load"'*)
    if [[ -f '$scratch/load-fails' ]]; then echo '{"ok":false,"status":"error","error":"codec without a VAAPI path here"}'
    else echo '{"ok":true,"status":"ok"}'; fi ;;
  *) echo '{"ok":false,"status":"error"}' ;;
esac
EOF
chmod +x "$mock_bin/systemctl" "$mock_bin/socat"
hot_reset() {
  rm -f "$hot_sock" "$scratch/unit-inactive" "$scratch/engine-backend" "$scratch/load-fails" "$hot_run/video-choice" "$hot_run/hotswap-expect"
  run_amb set-background "$scratch/theme/hot-a.mp4" >/dev/null 2>&1  # no socket yet: a unit start writes video.sig
  printf 'video %s\n' "$scratch/theme/hot-a.mp4" >"$hot_live"
  python3 -c 'import socket, sys; socket.socket(socket.AF_UNIX).bind(sys.argv[1])' "$hot_sock"
  : >"$scratch/mock.log"
}
loaded() { grep -qF "\"cmd\":\"load\",\"path\":\"$1\"" "$scratch/mock.log"; }
restarted() { grep -q "^systemd-run .*supervise video $1\$" "$scratch/mock.log"; }

if command -v python3 >/dev/null 2>&1 && command -v jq >/dev/null 2>&1; then
  for f in hot-a hot-b hot-c; do printf 'fake-%s' "$f" >"$scratch/theme/$f.mp4"; done
  hot_b=$(realpath "$scratch/theme/hot-b.mp4")
  hot_reset
  assert "a video unit records what it was launched with (video.sig)" test -s "$hot_run/video.sig"
  run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "with vdirect running, a new clip is loaded in place" loaded "$hot_b"
  assert "as a looping clip, after a status check" \
    bash -c "grep -qF '\"cmd\":\"load\",\"path\":\"$hot_b\",\"loop\":true}' '$scratch/mock.log' &&
      [ \$(grep -n '\"cmd\":\"status\"' '$scratch/mock.log' | head -1 | cut -d: -f1) -lt \$(grep -n '\"cmd\":\"load\"' '$scratch/mock.log' | cut -d: -f1) ]"
  assert "no unit restart" bash -c "! grep -q '^systemd-run' '$scratch/mock.log' && ! grep -qx 'systemctl --user stop omarchy-ambient' '$scratch/mock.log'"
  assert "and no snapshot of the outgoing frame" bash -c "! grep -q snapshot '$scratch/mock.log'"
  assert_eq "the supervisor is handed the new clip (video-choice)" "$(cat "$hot_run/video-choice" 2>/dev/null)" "$hot_b"
  assert "and background.conf saves it for the next login" grep -qx "choice=$hot_b" "$hot_conf"

  hot_reset
  : >"$scratch/load-fails"
  run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "a load the engine refuses starts the unit over" bash -c "grep -qF '\"cmd\":\"load\"' '$scratch/mock.log' && grep -q '^systemd-run .*supervise video $hot_b\$' '$scratch/mock.log'"
  assert "and hands the supervisor nothing" test ! -e "$hot_run/video-choice"

  hot_reset
  echo mpv >"$scratch/engine-backend"
  run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "omarchy-ambient-video (no load) running: the unit starts over" bash -c "! grep -qF '\"cmd\":\"load\"' '$scratch/mock.log'"
  assert "with the new clip" restarted "$hot_b"

  hot_reset
  : >"$scratch/unit-inactive"
  run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "no live video unit: no IPC, a unit start" bash -c "! grep -q '^socat .*\"cmd\":\"load\"' '$scratch/mock.log' && grep -q '^systemd-run .*supervise video $hot_b\$' '$scratch/mock.log'"

  hot_reset
  printf 'fake %s\n' "$scratch/theme/hot-a.mp4" >"$hot_live"
  run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "another live background (not video): a unit start" bash -c "! grep -qF '\"cmd\":\"load\"' '$scratch/mock.log'"
  assert "for the clip" restarted "$hot_b"

  hot_reset
  sleep 30 &
  saver_pid=$!
  echo "$saver_pid" >"$hot_run/screensaver"
  run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "a screensaver running (whose engine may hold the socket): a unit start" \
    bash -c "! grep -qF '\"cmd\":\"load\"' '$scratch/mock.log' && grep -q '^systemd-run .*supervise video $hot_b\$' '$scratch/mock.log'"
  kill "$saver_pid" 2>/dev/null
  wait "$saver_pid" 2>/dev/null
  rm -f "$hot_run/screensaver"

  hot_reset
  OMARCHY_AMBIENT_VIDEO_BACKEND=mpv run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "what it would be launched with changed (video.sig): no IPC, a unit start" \
    bash -c "! grep -qE '\"cmd\":\"(status|load)\"' '$scratch/mock.log' && grep -q '^systemd-run .*supervise video $hot_b\$' '$scratch/mock.log'"

  hot_reset
  printf 'outputs=each\n' >"$scratch/config/omarchy/ambient/video.conf"
  run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "one program per output (outputs=each): a unit start" bash -c "! grep -qF '\"cmd\":\"load\"' '$scratch/mock.log'"
  rm -f "$scratch/config/omarchy/ambient/video.conf"

  hot_reset
  OMARCHY_AMBIENT_HOTSWAP=off run_amb set-background "$scratch/theme/hot-b.mp4"
  assert "OMARCHY_AMBIENT_HOTSWAP=off always starts the unit over" \
    bash -c "! grep -qF '\"cmd\":\"load\"' '$scratch/mock.log' && grep -q '^systemd-run .*supervise video $hot_b\$' '$scratch/mock.log'"

  # A theme still with a loop: the loop goes in place, the still is set under
  # it, and the supervisor is told to stay for that link (hotswap-expect).
  hot_reset
  ocean_still=$(realpath "$scratch/theme/ocean.jpg")
  ocean_loop=$(realpath "$scratch/theme/loops/ocean.mp4")
  run_amb set-background "$scratch/theme/ocean.jpg"
  assert "a theme loop is loaded in place" loaded "$ocean_loop"
  assert "without an intro" bash -c "! grep -q '\"intro\"' '$scratch/mock.log'"
  assert "no unit restart and no snapshot for it" \
    bash -c "! grep -q '^systemd-run' '$scratch/mock.log' && ! grep -q snapshot '$scratch/mock.log'"
  assert "its still is set under it" grep -q "bg-set $ocean_still" "$scratch/mock.log"
  assert_eq "and the supervisor stays for that link (hotswap-expect)" "$(cat "$hot_run/hotswap-expect" 2>/dev/null)" "$ocean_still"
  assert "the loop is the saved background" grep -qx "choice=$ocean_loop" "$hot_conf"

  # Intro and loop in vdirect: one load carries both.
  vd_amb() { OMARCHY_AMBIENT_VDIRECT_BIN="$mock_bin/mock-vdirect" run_amb "$@"; }
  rm -f "$hot_sock"
  vd_amb set-background "$scratch/theme/hot-a.mp4" >/dev/null 2>&1  # video.sig names vdirect now
  python3 -c 'import socket, sys; socket.socket(socket.AF_UNIX).bind(sys.argv[1])' "$hot_sock"
  printf 'video %s\n' "$scratch/theme/hot-a.mp4" >"$hot_live"
  : >"$scratch/mock.log"
  dusk_intro=$(realpath "$scratch/theme/intros/dusk.mp4")
  dusk_loop=$(realpath "$scratch/theme/loops/dusk.mp4")
  vd_amb set-background "$scratch/theme/dusk.jpg"
  assert "intro + loop are one load into the running vdirect" \
    grep -qF "\"cmd\":\"load\",\"path\":\"$dusk_loop\",\"loop\":true,\"intro\":\"$dusk_intro\"" "$scratch/mock.log"
  assert "no unit, no intro unit, no separate intro process" \
    bash -c "! grep -q '^systemd-run' '$scratch/mock.log' && ! grep -q mock-vdirect '$scratch/mock.log'"
  assert "the still goes under it" grep -q "bg-set $(realpath "$scratch/theme/dusk.jpg")" "$scratch/mock.log"
  rm -f "$hot_sock" "$hot_live" "$hot_run/hotswap-expect" "$hot_run/video-choice"
else
  echo "skip IPC load hot-swap tests: python3 or jq missing"
fi

finish_tests
