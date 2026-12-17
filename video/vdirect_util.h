#ifndef OMARCHY_AMBIENT_VDIRECT_UTIL_H
#define OMARCHY_AMBIENT_VDIRECT_UTIL_H

// Pure helpers of omarchy-ambient-vdirect: cover-crop viewport math, the
// monotonic presentation clock across packet-level loops, integer frame
// divisors, the H.264 decode-pool sizing, damage mapping, the per-surface
// wl_buffer cache, and the presentation-path choice. No libva, libav or
// Wayland here, so test/video-test.sh compiles it alone with -Werror.

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct {
    double x, y, w, h;
} OmVdRect;

typedef struct {
    int x, y, w, h;
} OmVdIRect;

// ------------------------------------------------------------------ Cover crop

// The part of a video_w x video_h picture (whose visible area starts at
// off_x,off_y inside a possibly larger coded surface, e.g. 1920x1080 inside
// 1920x1088) that fills a dest_w x dest_h output without distortion: the
// centred crop with the output's aspect ratio (mpv's panscan=1.0).
static inline OmVdRect om_vd_cover_crop(int off_x, int off_y, int video_w, int video_h,
                                        int dest_w, int dest_h) {
    OmVdRect r = { (double)off_x, (double)off_y, (double)video_w, (double)video_h };
    if (video_w <= 0 || video_h <= 0 || dest_w <= 0 || dest_h <= 0) return r;
    double va = (double)video_w / (double)video_h;
    double da = (double)dest_w / (double)dest_h;
    if (va > da) {
        r.w = (double)video_h * da;
        r.x = (double)off_x + ((double)video_w - r.w) / 2.0;
    } else if (va < da) {
        r.h = (double)video_w / da;
        r.y = (double)off_y + ((double)video_h - r.h) / 2.0;
    }
    return r;
}

// A source rectangle in wl_fixed_t units (1/256 px) that never leaves the
// buffer: wp_viewport.set_source raises out_of_buffer for a rectangle even
// 1/256 px past its edge, so the origin is rounded down and the size is
// clamped to what is left.
static inline bool om_vd_rect_to_fixed(OmVdRect r, int buf_w, int buf_h, int32_t out[4]) {
    if (buf_w <= 0 || buf_h <= 0) return false;
    int64_t bw = (int64_t)buf_w * 256, bh = (int64_t)buf_h * 256;
    int64_t x = (int64_t)floor(r.x * 256.0);
    int64_t y = (int64_t)floor(r.y * 256.0);
    int64_t w = (int64_t)floor(r.w * 256.0);
    int64_t h = (int64_t)floor(r.h * 256.0);
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= bw || y >= bh) return false;
    if (w > bw - x) w = bw - x;
    if (h > bh - y) h = bh - y;
    if (w < 256 || h < 256) return false;  // under a pixel: not a crop worth sending
    if (x > INT32_MAX || y > INT32_MAX || w > INT32_MAX || h > INT32_MAX) return false;
    out[0] = (int32_t)x;
    out[1] = (int32_t)y;
    out[2] = (int32_t)w;
    out[3] = (int32_t)h;
    return true;
}

// A rectangle in surface-local (logical) coordinates mapped to the buffer
// pixels a viewport with source src and destination dest_w x dest_h samples,
// for wl_surface.damage_buffer. Rounded outwards and clipped to src.
static inline bool om_vd_map_damage(OmVdRect src, int dest_w, int dest_h, OmVdIRect in, OmVdIRect* out) {
    if (dest_w <= 0 || dest_h <= 0 || in.w <= 0 || in.h <= 0 || src.w <= 0 || src.h <= 0) return false;
    double sx = src.w / (double)dest_w, sy = src.h / (double)dest_h;
    double x1 = src.x + (double)in.x * sx, y1 = src.y + (double)in.y * sy;
    double x2 = src.x + (double)(in.x + in.w) * sx, y2 = src.y + (double)(in.y + in.h) * sy;
    if (x1 < src.x) x1 = src.x;
    if (y1 < src.y) y1 = src.y;
    if (x2 > src.x + src.w) x2 = src.x + src.w;
    if (y2 > src.y + src.h) y2 = src.y + src.h;
    int ix1 = (int)floor(x1), iy1 = (int)floor(y1), ix2 = (int)ceil(x2), iy2 = (int)ceil(y2);
    if (ix2 <= ix1 || iy2 <= iy1) return false;
    *out = (OmVdIRect){ ix1, iy1, ix2 - ix1, iy2 - iy1 };
    return true;
}

// Share of a w x h output the given (non-overlapping) visible rectangles cover.
static inline double om_vd_visible_fraction(const OmVdIRect* rects, int count, int w, int h) {
    if (w <= 0 || h <= 0) return 1.0;
    double area = 0.0;
    for (int i = 0; i < count; i++) {
        int x1 = rects[i].x < 0 ? 0 : rects[i].x;
        int y1 = rects[i].y < 0 ? 0 : rects[i].y;
        int x2 = rects[i].x + rects[i].w > w ? w : rects[i].x + rects[i].w;
        int y2 = rects[i].y + rects[i].h > h ? h : rects[i].y + rects[i].h;
        if (x2 > x1 && y2 > y1) area += (double)(x2 - x1) * (double)(y2 - y1);
    }
    double f = area / ((double)w * (double)h);
    return f > 1.0 ? 1.0 : f;
}

// ------------------------------------------------------------------ Presentation clock

// Maps decoder timestamps to one monotonic presentation timeline across
// packet-level loops: each pass through the file continues where the last
// frame of the previous pass ended, so a seek back to 0 never freezes or
// jumps the wall clock.
typedef struct {
    double offset;    // timeline position of this pass's first frame
    double first;     // file timestamp of this pass's first frame
    double last_end;  // timeline end of the latest frame (pts + duration)
    bool have_first;
    int passes;
} OmVdLoopClock;

static inline void om_vd_loop_init(OmVdLoopClock* c) {
    memset(c, 0, sizeof(*c));
}

static inline double om_vd_loop_map(OmVdLoopClock* c, double pts, double dur) {
    if (!c->have_first) {
        c->first = pts;
        c->have_first = true;
    }
    double p = c->offset + (pts - c->first);
    if (p < c->offset) p = c->offset;  // a stray early timestamp never runs the clock backwards
    if (dur <= 0.0 || !isfinite(dur)) dur = 0.0;
    if (p + dur > c->last_end) c->last_end = p + dur;
    return p;
}

// Called at the end of a pass, before seeking back to the start.
static inline void om_vd_loop_wrap(OmVdLoopClock* c) {
    c->offset = c->last_end;
    c->have_first = false;
    c->passes++;
}

// Integer frame divisor for an fps cap: 60 fps capped to 30 shows every 2nd
// frame, 30 fps on the 20 fps battery cap every 2nd (15 even frames rather
// than a juddering 3:2 pattern). 1 = every frame.
static inline int om_vd_frame_divisor(double video_fps, int cap) {
    if (cap <= 0 || video_fps <= 0.0 || !isfinite(video_fps)) return 1;
    if (video_fps <= (double)cap + 0.5) return 1;
    int k = (int)ceil(video_fps / (double)cap - 1e-6);
    return k < 1 ? 1 : k;
}

// ------------------------------------------------------------------ H.264 decode pool

// MaxDpbMbs of H.264 Table A-1 for a level_idc (9 = level 1b).
static inline int om_vd_h264_max_dpb_mbs(int level_idc) {
    switch (level_idc) {
        case 9: case 10: return 396;
        case 11: return 900;
        case 12: case 13: case 20: return 2376;
        case 21: return 4752;
        case 22: case 30: return 8100;
        case 31: return 18000;
        case 32: return 20480;
        case 40: case 41: return 32768;
        case 42: return 34816;
        case 50: return 110400;
        case 51: case 52: return 184320;
        case 60: case 61: case 62: return 696320;
        default: return 0;
    }
}

// Reference frames a conforming stream of that level and size can hold.
static inline int om_vd_h264_dpb_frames(int level_idc, int w, int h) {
    int max_mbs = om_vd_h264_max_dpb_mbs(level_idc);
    if (max_mbs <= 0 || w <= 0 || h <= 0) return 0;
    int mbs = ((w + 15) / 16) * ((h + 15) / 16);
    int n = max_mbs / mbs;
    if (n < 1) n = 1;
    if (n > 16) n = 16;
    return n;
}

// Right-sized VAAPI surface pool for H.264 up to 1080p at level <= 4.2: the
// DPB, the surface being decoded, and `extra` for the frames the compositor
// still shows. 0 = leave the library's default pool (17 + extra for H.264).
static inline int om_vd_slim_pool_size(bool is_h264, int level_idc, int coded_w, int coded_h, int extra) {
    if (!is_h264 || level_idc <= 0 || level_idc > 42) return 0;
    if (coded_w <= 0 || coded_h <= 0 || coded_w > 1920 || coded_h > 1088) return 0;
    int dpb = om_vd_h264_dpb_frames(level_idc, coded_w, coded_h);
    if (dpb <= 0) return 0;
    if (extra < 0) extra = 0;
    return dpb + 1 + extra;
}

// ------------------------------------------------------------------ Decode pool by codec

enum { OM_VD_CODEC_OTHER = 0, OM_VD_CODEC_H264 = 1, OM_VD_CODEC_HEVC = 2, OM_VD_CODEC_VP9 = 3, OM_VD_CODEC_AV1 = 4 };

// MaxDpbSize of HEVC A.4.2 for a general_level_idc (30 x the level) and a
// picture of w x h luma samples.
static inline int om_vd_hevc_dpb_frames(int level_idc, int w, int h) {
    long max_luma_ps;
    if (level_idc <= 0 || w <= 0 || h <= 0) return 0;
    if (level_idc <= 30) max_luma_ps = 36864;
    else if (level_idc <= 60) max_luma_ps = 122880;
    else if (level_idc <= 63) max_luma_ps = 245760;
    else if (level_idc <= 90) max_luma_ps = 552960;
    else if (level_idc <= 93) max_luma_ps = 983040;
    else if (level_idc <= 123) max_luma_ps = 2228224;
    else if (level_idc <= 156) max_luma_ps = 8912896;
    else max_luma_ps = 35651584;
    long ps = (long)w * (long)h;
    const int max_dpb_pic_buf = 6;
    int n;
    if (ps <= max_luma_ps >> 2) n = max_dpb_pic_buf * 4;
    else if (ps <= max_luma_ps >> 1) n = max_dpb_pic_buf * 2;
    else if (ps <= (3 * max_luma_ps) >> 2) n = (max_dpb_pic_buf * 4) / 3;
    else n = max_dpb_pic_buf;
    return n > 16 ? 16 : n;
}

// Right-sized VAAPI surface pool: the frames the stream can hold for
// reference (`refs` when the decoder knows them, plus `reorder` frames
// waiting for output; otherwise the level's DPB), the surface being
// decoded, and `extra` for the frames the compositor or VideoProc still
// reads. 0 = no better answer than the library's default pool.
static inline int om_vd_pool_size(int codec, int level_idc, int refs, int reorder, int coded_w, int coded_h,
                                  int extra) {
    if (coded_w <= 0 || coded_h <= 0) return 0;
    if (extra < 0) extra = 0;
    if (reorder < 0) reorder = 0;
    int dpb = 0;
    switch (codec) {
        case OM_VD_CODEC_H264: {
            int level_dpb = om_vd_h264_dpb_frames(level_idc, coded_w, coded_h);
            if (refs > 0) {
                // No reorder depth in the SPS (no VUI bitstream restriction):
                // one frame of margin for B-frames the decoder learns of late.
                dpb = refs + (reorder > 0 ? reorder : 1);
                if (level_dpb > 0 && dpb > level_dpb) dpb = level_dpb;
            } else {
                dpb = level_dpb;
            }
            break;
        }
        case OM_VD_CODEC_HEVC: {
            int level_dpb = om_vd_hevc_dpb_frames(level_idc, coded_w, coded_h);
            if (refs > 0) {
                dpb = refs + reorder;
                if (level_dpb > 0 && dpb > level_dpb) dpb = level_dpb;
            } else {
                dpb = level_dpb;
            }
            break;
        }
        case OM_VD_CODEC_VP9: dpb = 8; break;  // VP9 keeps eight reference slots
        case OM_VD_CODEC_AV1: dpb = 8; break;  // AV1: NUM_REF_FRAMES is eight as well
        default: return 0;
    }
    if (dpb <= 0) return 0;
    if (dpb > 16) dpb = 16;
    return dpb + 1 + extra;
}

// The frames the compositor holds are the newest decoded ones. In an H.264
// stream without reordering whose sliding window keeps `refs` frames (P-only
// hardware and zero-latency encodes: Omarchy's 4K theme loops declare 16),
// those same surfaces are still in the DPB, so the `extra` held frames need
// no surfaces of their own beyond OM_VD_OVERLAP_MARGIN (a non-reference
// frame on screen, the IDR at a loop wrap). A stream that proves this wrong
// runs out of surfaces (AVERROR(ENOMEM)) and gets the full pool back
// (slim_pool_failed). `pool` as om_vd_pool_size made it.
#define OM_VD_OVERLAP_MARGIN 2

static inline int om_vd_pool_overlap(int pool, int codec, int refs, int reorder, int extra) {
    if (pool <= 0 || codec != OM_VD_CODEC_H264 || reorder != 0) return pool;
    if (extra <= OM_VD_OVERLAP_MARGIN || refs < extra) return pool;
    int lean = pool - extra + OM_VD_OVERLAP_MARGIN;
    return lean > refs ? lean : pool;
}

// A right-sized pool is given up for the library's only when it really ran
// short: a surface the pool could not hand out (ENOMEM) at once, any other
// error only once it repeats, so one corrupt packet never costs the savings.
#define OM_VD_SLIM_FAIL_ERRORS 3

static inline bool om_vd_slim_pool_should_fail(int consecutive_errors, bool enomem) {
    return enomem || consecutive_errors >= OM_VD_SLIM_FAIL_ERRORS;
}

// ------------------------------------------------------------------ VAAPI driver choice

// Intel Gen6/Gen7/Gen7.5 (Sandy Bridge, Ivy Bridge, Haswell, Bay Trail's
// 0x0f.. aside) run on the legacy i965 VAAPI driver only: libva trying
// iHD first loads iHD_drv_video.so and libstdc++ for nothing and keeps them
// mapped. Gen8 (Broadwell 0x16xx, Braswell/Cherry View 0x22b0-0x22bf) runs
// on both, and i965 decodes and converts all it can there; iHD is C++ and
// its STB_GNU_UNIQUE symbols make dlclose a no-op, so an unloaded decoder
// still keeps some 4.7 MB of it mapped. True for the PCI device IDs where
// i965 should be named up front.
static inline bool om_vd_intel_prefers_i965(unsigned vendor, unsigned device) {
    if (vendor != 0x8086) return false;
    return (device >= 0x0100 && device <= 0x01ff) || (device >= 0x0400 && device <= 0x04ff) ||
           (device >= 0x0a00 && device <= 0x0dff) || (device >= 0x1600 && device <= 0x16ff) ||
           (device >= 0x22b0 && device <= 0x22bf);
}

// A machine with this little memory plays with the smaller surface margin.
static inline bool om_vd_low_ram(long mem_total_mib, long threshold_mib) {
    return mem_total_mib > 0 && mem_total_mib <= threshold_mib;
}

// Cover-preserving even downscale target for a vid_w x vid_h video shown on an
// out_w x out_h display: keeps >= 1:1 pixel density along the tighter cover
// axis so the display never upscales, while cutting 4K decode pools and memory
// bandwidth on low-RAM machines. Returns false when no downscale is needed.
static inline bool om_vd_downscale_size(int vid_w, int vid_h, int out_w, int out_h, int* dst_w, int* dst_h) {
    if (vid_w <= 0 || vid_h <= 0 || out_w <= 0 || out_h <= 0) return false;
    double sx = (double)out_w / (double)vid_w;
    double sy = (double)out_h / (double)vid_h;
    double scale = sx > sy ? sx : sy;
    if (scale >= 1.0) return false;
    int tw = ((int)ceil((double)vid_w * scale) + 1) & ~1;
    int th = ((int)ceil((double)vid_h * scale) + 1) & ~1;
    if (tw < 2) tw = 2;
    if (th < 2) th = 2;
    // Cap extreme aspect ratios so H.264 Level 4.1 / low-RAM decode stays lean.
    const int max_dim = 2560;
    if (tw > max_dim || th > max_dim) {
        double cap = (double)max_dim / (double)(tw > th ? tw : th);
        tw = ((int)floor((double)tw * cap)) & ~1;
        th = ((int)floor((double)th * cap)) & ~1;
        if (tw < 2) tw = 2;
        if (th < 2) th = 2;
    }
    if (tw > (vid_w & ~1)) tw = vid_w & ~1;
    if (th > (vid_h & ~1)) th = vid_h & ~1;
    if (tw < 2 || th < 2) return false;
    if ((int64_t)tw * (int64_t)th >= (int64_t)vid_w * (int64_t)vid_h) return false;
    if (dst_w) *dst_w = tw;
    if (dst_h) *dst_h = th;
    return true;
}

// Whether a low-RAM machine should play a cached display-sized copy instead of
// decoding oversized video directly. Loops (>1.5x output pixels) stay resident
// indefinitely and always benefit; one-shot intros only downscale past 2.5x
// (true 4K) so 1440p intros start with zero wait.
static inline bool om_vd_should_downscale(bool low_ram, bool allow_4k, bool once,
                                          int vid_w, int vid_h, int out_w, int out_h,
                                          int* dst_w, int* dst_h) {
    if (!low_ram || allow_4k || vid_w <= 0 || vid_h <= 0 || out_w <= 0 || out_h <= 0) return false;
    int64_t vid_px = (int64_t)vid_w * (int64_t)vid_h;
    int64_t out_px = (int64_t)out_w * (int64_t)out_h;
    int64_t num = once ? 5 : 3;
    if (vid_px * 2 <= out_px * num) return false;
    return om_vd_downscale_size(vid_w, vid_h, out_w, out_h, dst_w, dst_h);
}

// Size of the VideoProc (BGRX) surfaces: the cover-preserving size of the
// largest output when that is smaller than the video, else the video's own.
// VideoProc then scales in the same pass that converts, for free, and a 4K
// clip on a 1080p output keeps three 1080p BGRX surfaces (~24 MiB) instead
// of three 4K ones (~95 MiB).
static inline void om_vd_vpp_target_size(int vid_w, int vid_h, int out_w, int out_h, int* dst_w, int* dst_h) {
    int tw = vid_w, th = vid_h;
    int sw = 0, sh = 0;
    if (om_vd_downscale_size(vid_w, vid_h, out_w, out_h, &sw, &sh)) {
        tw = sw;
        th = sh;
    }
    if (dst_w) *dst_w = tw;
    if (dst_h) *dst_h = th;
}

// The visible picture of a decoded hardware frame. libavcodec applies only
// the right/bottom crop to hwaccel frames (width/height shrink), and leaves
// crop_left/crop_top for the caller: the visible size is what remains past
// that origin.
static inline OmVdRect om_vd_visible_rect(int width, int height, size_t crop_left, size_t crop_top) {
    double l = (double)crop_left, t = (double)crop_top;
    double w = (double)width - l, h = (double)height - t;
    if (w < 1.0 || h < 1.0) return (OmVdRect){ 0, 0, (double)width, (double)height };
    return (OmVdRect){ l, t, w, h };
}

// ------------------------------------------------------------------ DRM formats and modifiers

#define OM_VD_FOURCC(a, b, c, d) \
    ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
#define DRMF_NV12 OM_VD_FOURCC('N', 'V', '1', '2')
#define DRMF_P010 OM_VD_FOURCC('P', '0', '1', '0')
#define DRMF_XRGB8888 OM_VD_FOURCC('X', 'R', '2', '4')
#define DRMF_ARGB8888 OM_VD_FOURCC('A', 'R', '2', '4')
#define DRMF_R8 OM_VD_FOURCC('R', '8', ' ', ' ')
#define DRMF_GR88 OM_VD_FOURCC('G', 'R', '8', '8')
#define DRMF_RG88 OM_VD_FOURCC('R', 'G', '8', '8')
#define DRMF_R16 OM_VD_FOURCC('R', '1', '6', ' ')
#define DRMF_GR1616 OM_VD_FOURCC('G', 'R', '3', '2')
#define DRMF_RG1616 OM_VD_FOURCC('R', 'G', '3', '2')
// VA fourccs and i965's mislabelled BGRX export (BX24/BA24 for [B,G,R,X] memory).
#define OM_VD_VA_BGRX OM_VD_FOURCC('B', 'G', 'R', 'X')
#define OM_VD_VA_BGRA OM_VD_FOURCC('B', 'G', 'R', 'A')
#define DRMF_BGRX8888 OM_VD_FOURCC('B', 'X', '2', '4')
#define DRMF_BGRA8888 OM_VD_FOURCC('B', 'A', '2', '4')
#define DRM_MOD_INVALID 0x00ffffffffffffffULL
#define DRM_MOD_LINEAR 0ULL

// The format of a one-layer (composed) export, as a wl_buffer takes it: VA
// names mapped to DRM ones, an unnamed layer taken as what the caller created
// (fallback, 0 for no guess), and alpha dropped (a video never blends with
// what is under it). 0: not usable.
static inline uint32_t om_vd_single_layer_fmt(uint32_t fmt, uint32_t fallback) {
    if (fmt == OM_VD_VA_BGRX || fmt == OM_VD_VA_BGRA) fmt = DRMF_XRGB8888;
    else if (fallback == DRMF_XRGB8888 && (fmt == DRMF_BGRX8888 || fmt == DRMF_BGRA8888)) fmt = DRMF_XRGB8888;
    else if (fmt == 0) fmt = fallback;
    if (fmt == DRMF_ARGB8888) fmt = DRMF_XRGB8888;
    return fmt;
}

// The format two separate layers (luma + interleaved chroma) make together:
// R8 + GR88 is NV12, R16 + GR1616 is P010 (10-bit HEVC/VP9/AV1). 0: none.
static inline uint32_t om_vd_two_layer_fmt(uint32_t luma, uint32_t chroma) {
    if (luma == DRMF_R8 && (chroma == DRMF_GR88 || chroma == DRMF_RG88)) return DRMF_NV12;
    if (luma == DRMF_R16 && (chroma == DRMF_GR1616 || chroma == DRMF_RG1616)) return DRMF_P010;
    return 0;
}

typedef struct {
    uint32_t fmt;
    uint64_t mod;
} OmVdFmod;

// The exact (format, modifier) pair is in the compositor's linux-dmabuf list.
static inline bool om_vd_fmod_listed(const OmVdFmod* list, int n, uint32_t fmt, uint64_t mod) {
    for (int i = 0; i < n; i++)
        if (list[i].fmt == fmt && list[i].mod == mod) return true;
    return false;
}

static inline bool om_vd_fmt_listed(const OmVdFmod* list, int n, uint32_t fmt) {
    for (int i = 0; i < n; i++)
        if (list[i].fmt == fmt) return true;
    return false;
}

// The modifiers worth a create() round trip for a surface exported with
// surface_mod: that one only when the compositor lists it for the format and
// has not refused it, then the implicit one (DRM_FORMAT_MOD_INVALID). Returns
// how many it put in tries[2].
static inline int om_vd_mod_tries(const OmVdFmod* list, int n, uint32_t fmt, uint64_t surface_mod,
                                  bool surface_refused, uint64_t tries[2]) {
    int k = 0;
    if (surface_mod != DRM_MOD_INVALID && !surface_refused && om_vd_fmod_listed(list, n, fmt, surface_mod))
        tries[k++] = surface_mod;
    tries[k++] = DRM_MOD_INVALID;
    return k;
}

// A wl_buffer created without a round trip (create_immed): only for YUV the
// Hyprland plugin samples and promises to import immediately. NV12 always;
// P010 only when the compositor lists it or the plugin says it samples it,
// because a create_immed it cannot import is a fatal protocol error.
static inline bool om_vd_yuv_immed_ok(uint32_t fmt, bool nv12_ext, bool yuv_create_immed, bool p010_ok) {
    if (!nv12_ext || !yuv_create_immed) return false;
    return fmt == DRMF_NV12 || (fmt == DRMF_P010 && p010_ok);
}

// ------------------------------------------------------------------ VideoProc ring and retire ring

// The free VideoProc slot used longest ago: not busy, not the buffer on
// screen (is_current), oldest `since` (a never-used slot, since 0, first).
// -1 when every slot is taken.
static inline int om_vd_lru_free_slot(const bool* busy, const double* since, const bool* is_current, int n) {
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (busy[i] || (is_current && is_current[i])) continue;
        if (best < 0 || since[i] < since[best]) best = i;
    }
    return best;
}

// Frames the compositor released but whose surfaces its GPU may still be
// sampling: each stays for two more releases (FIFO), so two releases in one
// dispatch both keep their one-frame grace. Push returns the frame that ages
// out (to give back to the decoder) or NULL.
// `cap` (1..OM_VD_RETIRE_SLOTS; 0 means OM_VD_RETIRE_SLOTS) is how deep.
#define OM_VD_RETIRE_SLOTS 2

typedef struct {
    void* f[OM_VD_RETIRE_SLOTS];
    int n;
    int cap;
} OmVdRetire;

static inline int om_vd_retire_cap(const OmVdRetire* r) {
    return r->cap > 0 && r->cap <= OM_VD_RETIRE_SLOTS ? r->cap : OM_VD_RETIRE_SLOTS;
}

// How deep the grace runs for a VAAPI driver: Intel's 3D ring (i965, iHD)
// can still sample a surface two releases after Hyprland let it go; a
// stateless V4L2 decoder (v4l2_request: Asahi, Rockchip, Allwinner) gets a
// frame of grace, as it never writes a surface the DPB still names.
static inline int om_vd_retire_slots_for(const char* driver) {
    if (driver && (strstr(driver, "v4l2_request") || strstr(driver, "v4l2-request"))) return 1;
    return OM_VD_RETIRE_SLOTS;
}

static inline void* om_vd_retire_push(OmVdRetire* r, void* frame) {
    void* out = NULL;
    if (!frame) return NULL;
    if (r->n >= om_vd_retire_cap(r)) {
        out = r->f[0];
        for (int i = 1; i < r->n; i++) r->f[i - 1] = r->f[i];
        r->f[--r->n] = NULL;
    }
    r->f[r->n++] = frame;
    return out;
}

// A new depth, taken only while the ring is empty (a decoder just opened):
// false, and nothing changed, otherwise.
static inline bool om_vd_retire_set_cap(OmVdRetire* r, int cap) {
    if (r->n != 0 || cap < 1 || cap > OM_VD_RETIRE_SLOTS) return false;
    r->cap = cap;
    return true;
}

// ------------------------------------------------------------------ Lazy Wayland reads

// Past this far ahead, the frame timer is no reason to leave the socket
// unread: a release the watchdog would otherwise mistake for a lost one.
#define OM_VD_WL_LAZY_MAX_S 0.2

// Whether the loop must wake for the Wayland socket by itself. In steady
// playback the frame timer is armed (`armed_in`, seconds ahead; <= 0 when
// disarmed) and what the compositor sends meanwhile (buffer releases) is
// needed only by the next frame: the loop reads the socket when the timer
// fires, before the frame, and sleeps through the rest. Anything that waits
// on the compositor wakes it at once: a stall or backpressure (a release),
// a fade, frame 1 not shown yet, a frame callback, a surface configured but
// not mapped.
static inline bool om_vd_wl_wake_wanted(double armed_in, bool stalled, bool blocked, bool fading, bool first_shown,
                                        bool cb_pending, bool unmapped) {
    if (armed_in <= 0 || armed_in > OM_VD_WL_LAZY_MAX_S) return true;
    return stalled || blocked || fading || !first_shown || cb_pending || unmapped;
}

// Takes the oldest frame out (NULL when empty): for draining the ring.
static inline void* om_vd_retire_pop(OmVdRetire* r) {
    if (r->n <= 0) return NULL;
    void* out = r->f[0];
    for (int i = 1; i < r->n; i++) r->f[i - 1] = r->f[i];
    r->f[--r->n] = NULL;
    return out;
}

// ------------------------------------------------------------------ Inputs, fallback and policy

// A GIF by its signature (GIF87a / GIF89a): played from a cached H.264 copy.
static inline bool om_vd_is_gif_magic(const unsigned char* buf, size_t n) {
    return n >= 6 && memcmp(buf, "GIF8", 4) == 0 && (buf[4] == '7' || buf[4] == '9') && buf[5] == 'a';
}

// The arguments omarchy-ambient-video gets: ours minus the options only this
// engine knows, with the positional video at video_idx replaced by `replace`
// (a cached display-sized or GIF-transcoded copy) when given. out has room
// for argc + 1 entries; returns how many it filled before its NULL.
static inline int om_vd_fallback_argv(int argc, char* const* argv, int video_idx, const char* replace, char* bin,
                                      char** out) {
    int n = 0;
    out[n++] = bin;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        if (strcmp(a, "--backend") == 0 || strcmp(a, "--intro") == 0) {
            i++;
            continue;
        }
        if (strcmp(a, "--no-fallback") == 0 || strcmp(a, "--loop") == 0 || strcmp(a, "--low-ram") == 0) continue;
        out[n++] = (i == video_idx && replace && *replace) ? (char*)replace : argv[i];
    }
    out[n] = NULL;
    return n;
}

// The arguments omarchy-ambient-video gets to play an --intro once before
// the loop (it has no --intro of its own): ours minus this engine's options,
// the playback mode, the ending, the control socket (the loop binds it) and
// the positional loop, then --once and the intro. out has room for argc + 2
// entries; returns how many it filled before its NULL.
static inline int om_vd_intro_argv(int argc, char* const* argv, int video_idx, const char* intro, char* bin,
                                   char** out) {
    int n = 0;
    out[n++] = bin;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        if (strcmp(a, "--backend") == 0 || strcmp(a, "--intro") == 0 || strcmp(a, "--socket") == 0 ||
            strcmp(a, "--to-still") == 0 || strcmp(a, "--to-fade-ms") == 0) {
            i++;
            continue;
        }
        if (strcmp(a, "--no-fallback") == 0 || strcmp(a, "--loop") == 0 || strcmp(a, "--low-ram") == 0 ||
            strcmp(a, "--once") == 0 || strcmp(a, "--keep-open") == 0 || i == video_idx)
            continue;
        out[n++] = argv[i];
    }
    out[n++] = (char*)"--once";
    out[n++] = (char*)intro;
    out[n] = NULL;
    return n;
}

// Loops of a container this small are replayed from demuxed packets kept in
// memory after the first pass: no seek and no read per loop.
#define OM_VD_PKT_CACHE_MAX (8u * 1024u * 1024u)
// With RAM to spare the page cache keeps a small loop's file hot by itself:
// the copy in this process is worth it only for the smallest loops.
#define OM_VD_PKT_CACHE_LEAN (2u * 1024u * 1024u)

static inline size_t om_vd_pkt_cache_budget(bool low_ram) {
    return low_ram ? OM_VD_PKT_CACHE_MAX : OM_VD_PKT_CACHE_LEAN;
}

static inline bool om_vd_pkt_cache_eligible_cap(bool loop, int64_t file_size, size_t cap) {
    return loop && cap > 0 && file_size > 0 && file_size <= (int64_t)cap;
}

static inline bool om_vd_pkt_cache_eligible(bool loop, int64_t file_size) {
    return om_vd_pkt_cache_eligible_cap(loop, file_size, OM_VD_PKT_CACHE_MAX);
}

// One more packet of `add` bytes still fits the budget.
static inline bool om_vd_pkt_cache_fits(size_t used, size_t add, size_t cap) {
    return add <= cap && used <= cap - add;
}

// ------------------------------------------------------------------ wl_buffer cache

// One wl_buffer per exported surface, created once and reused every time the
// decoder hands that surface back. `frame` is the reference that keeps the
// surface out of the decoder's pool while the compositor may still sample it.
#define OM_VD_CACHE_MAX 64

typedef struct {
    uint32_t key;
    void* buffer;
    void* frame;
    bool used;
    bool busy;
    double busy_since;
} OmVdCacheEntry;

typedef struct {
    OmVdCacheEntry e[OM_VD_CACHE_MAX];
    int count;
} OmVdCache;

static inline OmVdCacheEntry* om_vd_cache_find(OmVdCache* c, uint32_t key) {
    for (int i = 0; i < c->count; i++) {
        if (c->e[i].used && c->e[i].key == key) return &c->e[i];
    }
    return NULL;
}

static inline OmVdCacheEntry* om_vd_cache_find_buffer(OmVdCache* c, const void* buffer) {
    if (!buffer) return NULL;
    for (int i = 0; i < c->count; i++) {
        if (c->e[i].used && c->e[i].buffer == buffer) return &c->e[i];
    }
    return NULL;
}

static inline OmVdCacheEntry* om_vd_cache_add(OmVdCache* c, uint32_t key, void* buffer) {
    if (om_vd_cache_find(c, key)) return NULL;
    for (int i = 0; i < c->count; i++) {
        if (!c->e[i].used) {
            c->e[i] = (OmVdCacheEntry){ .key = key, .buffer = buffer, .used = true };
            return &c->e[i];
        }
    }
    if (c->count >= OM_VD_CACHE_MAX) return NULL;
    c->e[c->count] = (OmVdCacheEntry){ .key = key, .buffer = buffer, .used = true };
    return &c->e[c->count++];
}

static inline int om_vd_cache_held(const OmVdCache* c) {
    int n = 0;
    for (int i = 0; i < c->count; i++) {
        if (c->e[i].used && c->e[i].frame) n++;
    }
    return n;
}

// Entries the compositor has held past `timeout` seconds (an output that went
// dark or unmapped and never released them), except the one still on screen.
// Returns how many it found; each is passed to drop() to let its frame go.
static inline int om_vd_cache_expire(OmVdCache* c, double now, double timeout, const void* keep_buffer,
                                     void (*drop)(OmVdCacheEntry*, void*), void* ud) {
    int n = 0;
    for (int i = 0; i < c->count; i++) {
        OmVdCacheEntry* e = &c->e[i];
        if (!e->used || !e->busy || e->buffer == keep_buffer) continue;
        if (now - e->busy_since < timeout) continue;
        if (drop) drop(e, ud);
        e->busy = false;
        n++;
    }
    return n;
}

// ------------------------------------------------------------------ Path choice

enum { OM_VD_REQ_AUTO = 0, OM_VD_REQ_NV12 = 1, OM_VD_REQ_VPP = 2 };
enum { OM_VD_PATH_NONE = 0, OM_VD_PATH_NV12 = 1, OM_VD_PATH_VPP = 2 };

static inline int om_vd_parse_backend(const char* s) {
    if (!s || !*s || strcmp(s, "auto") == 0) return OM_VD_REQ_AUTO;
    if (strcmp(s, "nv12") == 0 || strcmp(s, "vaapi-nv12") == 0) return OM_VD_REQ_NV12;
    if (strcmp(s, "vpp") == 0 || strcmp(s, "vaapi-vpp") == 0) return OM_VD_REQ_VPP;
    return -1;
}

// nv12_ext: the compositor plugin samples NV12 dmabufs on layer surfaces;
// compositor_nv12: linux-dmabuf advertises NV12 at all; vpp_ok: the driver has
// VideoProc and its BGRX surfaces export and import.
static inline int om_vd_choose_path(int req, bool nv12_ext, bool compositor_nv12, bool vpp_ok) {
    switch (req) {
        case OM_VD_REQ_NV12: return compositor_nv12 ? OM_VD_PATH_NV12 : OM_VD_PATH_NONE;
        case OM_VD_REQ_VPP: return vpp_ok ? OM_VD_PATH_VPP : OM_VD_PATH_NONE;
        default:
            if (nv12_ext && compositor_nv12) return OM_VD_PATH_NV12;
            if (vpp_ok) return OM_VD_PATH_VPP;
            return OM_VD_PATH_NONE;
    }
}

// Hyprland's NV12 sampling assumes BT.709 limited range (BT.601 below 720p):
// without `ambient yuv` overrides, a full-range or BT.2020 clip goes through
// VideoProc when it can, which converts with the clip's own range and matrix.
// Only for --backend auto.
static inline bool om_vd_prefer_vpp_for_color(int req, bool full_range, bool bt2020, bool vpp_ok) {
    return req == OM_VD_REQ_AUTO && vpp_ok && (full_range || bt2020);
}

// With `yuv_overrides` in `hyprctl ambient caps`, ambient.so imports YUV
// dmabufs directly with BT.601/BT.709/BT.2020 and narrow/full range, so
// full-range and BT.2020 clips stay on the zero-copy NV12/P010 path.
static inline bool om_vd_prefer_vpp_for_yuv(int req, bool full_range, bool bt2020, bool vpp_ok, bool yuv_overrides) {
    return !yuv_overrides && om_vd_prefer_vpp_for_color(req, full_range, bt2020, vpp_ok);
}

static inline const char* om_vd_path_name(int path) {
    return path == OM_VD_PATH_NV12 ? "vaapi-nv12" : path == OM_VD_PATH_VPP ? "vaapi-vpp" : "none";
}

// ------------------------------------------------------------------ YUV color hints and caps

// ISO/IEC 23091-2 / ITU-T H.273 values matching FFmpeg's AVColorSpace and
// AVColorRange (_Static_assert-checked in omarchy-ambient-vdirect.c).
#define OM_VD_COL_SPC_RGB 0
#define OM_VD_COL_SPC_BT709 1
#define OM_VD_COL_SPC_UNSPECIFIED 2
#define OM_VD_COL_SPC_BT470BG 5
#define OM_VD_COL_SPC_SMPTE170M 6
#define OM_VD_COL_SPC_BT2020_NCL 9
#define OM_VD_COL_SPC_BT2020_CL 10

#define OM_VD_COL_RANGE_UNSPECIFIED 0
#define OM_VD_COL_RANGE_MPEG 1
#define OM_VD_COL_RANGE_JPEG 2

// Maps a frame's FFmpeg AVColorSpace and AVColorRange to the matrix and range
// tokens `hyprctl ambient yuv <OUTPUT> <matrix> <range>` expects.
static inline void om_vd_yuv_hint_for_frame(int colorspace, int color_range, int width, int height,
                                            const char** out_matrix, const char** out_range) {
    (void)width;
    (void)height;
    const char* matrix = "auto";
    switch (colorspace) {
        case OM_VD_COL_SPC_BT470BG:
        case OM_VD_COL_SPC_SMPTE170M: matrix = "bt601"; break;
        case OM_VD_COL_SPC_BT709: matrix = "bt709"; break;
        case OM_VD_COL_SPC_BT2020_NCL:
        case OM_VD_COL_SPC_BT2020_CL: matrix = "bt2020"; break;
        default: matrix = "auto"; break;
    }
    const char* range = "auto";
    switch (color_range) {
        case OM_VD_COL_RANGE_MPEG: range = "narrow"; break;
        case OM_VD_COL_RANGE_JPEG: range = "full"; break;
        default: range = "auto"; break;
    }
    if (out_matrix) *out_matrix = matrix;
    if (out_range) *out_range = range;
}

static inline bool om_vd_valid_yuv_matrix(const char* m) {
    return m && (strcmp(m, "auto") == 0 || strcmp(m, "bt601") == 0 ||
                 strcmp(m, "bt709") == 0 || strcmp(m, "bt2020") == 0);
}

static inline bool om_vd_valid_yuv_range(const char* r) {
    return r && (strcmp(r, "auto") == 0 || strcmp(r, "narrow") == 0 || strcmp(r, "full") == 0);
}

// Formats the Hyprland socket1 dispatch `ambient yuv <OUTPUT> <matrix> <range>`
// (matching `ambient caps` over .socket.sock, zero fork).
static inline bool om_vd_format_yuv_cmd(const char* output, const char* matrix, const char* range,
                                        char* buf, size_t buf_sz) {
    if (!output || !*output || !buf || buf_sz == 0) return false;
    for (const char* p = output; *p; p++) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') return false;
    }
    if (!om_vd_valid_yuv_matrix(matrix) || !om_vd_valid_yuv_range(range)) return false;
    int n = snprintf(buf, buf_sz, "ambient yuv %s %s %s", output, matrix, range);
    return n > 0 && (size_t)n < buf_sz;
}

// Per-output deduplication state for `ambient yuv`. Zero-initialized = "auto"/"auto".
typedef struct {
    char matrix[8];
    char range[8];
} OmVdYuvState;

static inline const char* om_vd_yuv_cur_matrix(const OmVdYuvState* s) {
    return s && s->matrix[0] ? s->matrix : "auto";
}

static inline const char* om_vd_yuv_cur_range(const OmVdYuvState* s) {
    return s && s->range[0] ? s->range : "auto";
}

static inline bool om_vd_yuv_needs_send(const OmVdYuvState* s, const char* matrix, const char* range, bool force) {
    if (!s || !om_vd_valid_yuv_matrix(matrix) || !om_vd_valid_yuv_range(range)) return false;
    if (force) return true;
    return strcmp(om_vd_yuv_cur_matrix(s), matrix) != 0 || strcmp(om_vd_yuv_cur_range(s), range) != 0;
}

static inline void om_vd_yuv_record_sent(OmVdYuvState* s, const char* matrix, const char* range) {
    if (!s || !om_vd_valid_yuv_matrix(matrix) || !om_vd_valid_yuv_range(range)) return;
    snprintf(s->matrix, sizeof(s->matrix), "%s", matrix);
    snprintf(s->range, sizeof(s->range), "%s", range);
}

static inline bool om_vd_yuv_dedup(OmVdYuvState* s, const char* matrix, const char* range, bool force) {
    if (!om_vd_yuv_needs_send(s, matrix, range, force)) return false;
    om_vd_yuv_record_sent(s, matrix, range);
    return true;
}

// True when a `hyprctl ambient caps` reply names `key` as a whole token
// (`key=...` or `"key":...`), whatever its value (e.g. `yuv_overrides=none`).
static inline bool om_vd_caps_has_key(const char* reply, const char* key) {
    if (!reply || !key || !*key) return false;
    size_t kl = strlen(key);
    for (const char* p = strstr(reply, key); p; p = strstr(p + 1, key)) {
        bool start_ok = p == reply || !(p[-1] == '_' || (p[-1] >= 'a' && p[-1] <= 'z') ||
                                        (p[-1] >= 'A' && p[-1] <= 'Z') || (p[-1] >= '0' && p[-1] <= '9'));
        if (!start_ok) continue;
        const char* q = p + kl;
        if (*q == '"') q++;
        while (*q == ' ') q++;
        if (*q == '=' || *q == ':') return true;
    }
    return false;
}

// True when a `hyprctl ambient caps` reply carries key=1 (or "key":1 / true)
// as a whole token: "nv12_ext=1 rects=1" or {"nv12_ext":1}.
static inline bool om_vd_caps_flag(const char* reply, const char* key) {
    if (!reply || !key || !*key) return false;
    size_t kl = strlen(key);
    for (const char* p = strstr(reply, key); p; p = strstr(p + 1, key)) {
        bool start_ok = p == reply || !(p[-1] == '_' || (p[-1] >= 'a' && p[-1] <= 'z') ||
                                        (p[-1] >= 'A' && p[-1] <= 'Z') || (p[-1] >= '0' && p[-1] <= '9'));
        if (!start_ok) continue;
        const char* q = p + kl;
        if (*q == '"') q++;
        while (*q == ' ') q++;
        if (*q != '=' && *q != ':') continue;
        q++;
        while (*q == ' ') q++;
        if (*q == '1' && !(q[1] >= '0' && q[1] <= '9')) return true;
        if (strncmp(q, "true", 4) == 0 || strncmp(q, "yes", 3) == 0) return true;
    }
    return false;
}

// Extracts a token value (`key=val` or `"key":"val"` / `"key":val`) from a
// `hyprctl ambient caps` reply into `out`.
static inline bool om_vd_caps_value(const char* reply, const char* key, char* out, size_t out_sz) {
    if (!reply || !key || !*key || !out || out_sz == 0) return false;
    size_t kl = strlen(key);
    for (const char* p = strstr(reply, key); p; p = strstr(p + 1, key)) {
        bool start_ok = p == reply || !(p[-1] == '_' || (p[-1] >= 'a' && p[-1] <= 'z') ||
                                        (p[-1] >= 'A' && p[-1] <= 'Z') || (p[-1] >= '0' && p[-1] <= '9'));
        if (!start_ok) continue;
        const char* q = p + kl;
        if (*q == '"') q++;
        while (*q == ' ' || *q == '\t') q++;
        if (*q != '=' && *q != ':') continue;
        q++;
        while (*q == ' ' || *q == '\t') q++;
        bool quoted = (*q == '"');
        if (quoted) q++;
        size_t i = 0;
        while (*q && (quoted ? (*q != '"')
                             : (*q != ' ' && *q != '\t' && *q != '\n' && *q != '\r' && *q != ',' && *q != '}'))) {
            if (i + 1 < out_sz) out[i++] = *q;
            q++;
        }
        out[i] = '\0';
        return i > 0;
    }
    return false;
}

// Parses `hdr_yuv_cm` (or `yuv_cm`) from a `hyprctl ambient caps` reply:
//   1: supported (`hdr_yuv_cm=1|true|yes` or `yuv_cm=1|true|yes`)
//   2: lazy/probing (`hdr_yuv_cm=unknown` — plugin probes on first frame)
//   0: unsupported or old plugin (`hdr_yuv_cm=0|false|no` or absent)
static inline int om_vd_caps_hdr_yuv_cm(const char* caps_reply) {
    char val[32];
    if (om_vd_caps_value(caps_reply, "hdr_yuv_cm", val, sizeof(val))) {
        if (strcmp(val, "1") == 0 || strcasecmp(val, "true") == 0 || strcasecmp(val, "yes") == 0) return 1;
        if (strcasecmp(val, "unknown") == 0) return 2;
        return 0;
    }
    if (om_vd_caps_value(caps_reply, "yuv_cm", val, sizeof(val))) {
        if (strcmp(val, "1") == 0 || strcasecmp(val, "true") == 0 || strcasecmp(val, "yes") == 0) return 1;
    }
    return 0;
}

// Whether Path A zero-copy NV12/P010 external-texture import stays enabled on
// the target output(s): always on SDR when `nv12_ext` is advertised; on HDR
// only when `ambient.so` advertises `hdr_yuv_cm=1` or `hdr_yuv_cm=unknown`.
static inline bool om_vd_allow_nv12_on_output(bool nv12_ext, bool hdr_output, int hdr_yuv_cm_state) {
    return nv12_ext && (!hdr_output || hdr_yuv_cm_state != 0);
}

// Logical dimensions passed to linux-dmabuf for a decoded NV12/P010 surface.
// Macroblock-aligned allocations (e.g. 1920x1080 coded as 1920x1088) carry
// zero-filled padding rows (Y=0, U=0, V=0 -> green) past the visible bottom
// edge. When there is no top/left crop, importing the visible even-rounded
// size makes GL_CLAMP_TO_EDGE clamp inside valid pixels instead of blending
// row 1079 with the green padding row 1080 under GL_LINEAR filtering.
static inline void om_vd_dmabuf_dims(int coded_w, int coded_h, OmVdRect visible, int* out_w, int* out_h) {
    int w = coded_w;
    int h = coded_h;
    if (coded_w > 0 && coded_h > 0 && visible.x <= 0.0 && visible.y <= 0.0 &&
        visible.w >= 2.0 && visible.h >= 2.0) {
        int vw = ((int)visible.w + 1) & ~1;
        int vh = ((int)visible.h + 1) & ~1;
        if (vw > 0 && vw <= coded_w) w = vw;
        if (vh > 0 && vh <= coded_h) h = vh;
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

// Parse a Hyprland `j/monitors` JSON reply and return true if any targeted
// monitor (all monitors when `output_filter` is empty/"all"/"*") runs in an
// HDR color-management preset (`"hdr"` or `"hdredid"`). Hyprland 0.57 draws
// `GL_TEXTURE_EXTERNAL_OES` via `SH_FRAG_EXT` without `SH_FEAT_CM` (sRGB->HDR
// EOTF), which washes out SDR video on HDR displays; callers must avoid Path A
// NV12 (`TEXTURE_EXTERNAL`) and use `GL_TEXTURE_2D` RGBX (Path B VPP or
// omarchy-ambient-video) so Hyprland applies color management cleanly.
static inline bool om_vd_monitors_json_has_hdr(const char* json, const char* output_filter) {
    if (!json || !*json) return false;
    bool filter_all = !output_filter || !*output_filter ||
                      strcmp(output_filter, "all") == 0 || strcmp(output_filter, "*") == 0;
    const char* p = json;
    while (*p) {
        if (*p != '{') { p++; continue; }
        int depth = 0;
        bool in_str = false;
        const char* obj_start = p;
        const char* obj_end = NULL;
        for (const char* q = p; *q; q++) {
            if (in_str) {
                if (*q == '\\' && q[1]) { q++; continue; }
                if (*q == '"') in_str = false;
                continue;
            }
            if (*q == '"') { in_str = true; continue; }
            if (*q == '{') depth++;
            else if (*q == '}') {
                depth--;
                if (depth == 0) { obj_end = q + 1; break; }
            }
        }
        if (!obj_end) break;
        bool matched = filter_all;
        if (!matched) {
            const char* np = obj_start;
            while (np < obj_end) {
                np = strstr(np, "\"name\"");
                if (!np || np >= obj_end) break;
                np += 6;
                while (np < obj_end && (*np == ' ' || *np == '\t' || *np == ':' || *np == '\n' || *np == '\r')) np++;
                if (np < obj_end && *np == '"') {
                    np++;
                    const char* ne = np;
                    while (ne < obj_end && *ne != '"') ne++;
                    size_t fl = strlen(output_filter);
                    if ((size_t)(ne - np) == fl && strncmp(np, output_filter, fl) == 0) {
                        matched = true;
                        break;
                    }
                    np = ne;
                }
            }
        }
        if (matched) {
            const char* cp = obj_start;
            while (cp < obj_end) {
                cp = strstr(cp, "\"colorManagementPreset\"");
                if (!cp || cp >= obj_end) break;
                cp += 23;
                while (cp < obj_end && (*cp == ' ' || *cp == '\t' || *cp == ':' || *cp == '\n' || *cp == '\r')) cp++;
                if (cp < obj_end && *cp == '"') {
                    cp++;
                    const char* ce = cp;
                    while (ce < obj_end && *ce != '"') ce++;
                    size_t cl = (size_t)(ce - cp);
                    if ((cl == 3 && strncasecmp(cp, "hdr", 3) == 0) ||
                        (cl == 7 && strncasecmp(cp, "hdredid", 7) == 0)) {
                        return true;
                    }
                    cp = ce;
                }
            }
        }
        p = obj_end;
    }
    return false;
}

// PCI vendor ID 0x10de is NVIDIA: skip before vaInitialize() so
// nvidia-vaapi-driver never initializes CUDA or risks teardown hangs.
static inline bool om_vd_vendor_is_nvidia(unsigned vendor_id) {
    return vendor_id == 0x10deu;
}

#endif // OMARCHY_AMBIENT_VDIRECT_UTIL_H
