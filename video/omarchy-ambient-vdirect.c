// omarchy-ambient-vdirect: the video wallpaper engine without libmpv.
//
// One decode feeds every output, shown on the first rung of a ladder that
// works here (vdirect_util.h, om_vd_choose_path2):
//   A  VAAPI NV12/P010 surfaces as linux-dmabuf wl_buffers (ambient.so)
//   A' the same on a stock compositor, validated with a create round trip
//   B  one VideoProc pass to BGRX dmabufs (stock compositors on Intel/AMD)
//   C  EGL/GLES2 sampling the NV12 dmabufs (vdirect_egl.h: libEGL is opened
//      with dlopen only then, never linked)
//   D  software decode into wl_shm buffers (vdirect_shm.h: NVIDIA, no
//      VAAPI, GIF, or C failing), with no GPU device opened at all
// Crossfades use a wl_subsurface with wp_alpha_modifier_v1. The binary links
// wayland-client, libva, libva-drm and (static) libav* only.
//
// Sound (a clip with an audio track and no --mute) plays here too:
// vdirect_audio.h decodes it with FFmpeg's own decoders, resamples it with
// libswresample and streams it to PipeWire, whose library is opened with
// dlopen only then. A muted or silent clip never loads any audio library.
//
// The command line and the JSON-lines control socket are those of
// omarchy-ambient-video, --preview, --screensaver and --check included. Only
// a clip nothing here can show (PQ without ambient.so, a codec without a
// decoder, a container the slim FFmpeg cannot open) or whose sound has no
// decoder here goes to omarchy-ambient-video; any other failure exits 75
// unless OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1 allows the hand-over (a sound
// that cannot reach PipeWire otherwise plays muted).

#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/netlink.h>
#include <malloc.h>
#include <math.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_drmcommon.h>
#include <va/va_vpp.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_vaapi.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>

#include <linux/input-event-codes.h>
#include <wayland-client.h>
#include "alpha-modifier-v1-client.h"
#include "fractional-scale-v1-client.h"
#include "linux-dmabuf-v1-client.h"
#include "single-pixel-buffer-v1-client.h"
#include "viewporter-client.h"
#include "wlr-layer-shell-unstable-v1-client.h"

#include "../layer/fps_label.h"
#include "drm_dpms.h"
// Stills are decoded only around a crossfade: one thread, no pool, no
// malloc arenas left behind.
#define OM_STILL_MAX_THREADS 1
#include "still_decode.h"
#include "tile_damage.h"
#include "transcode.h"
#include "vdirect_util.h"
#include "vdirect_egl.h"
#include "vdirect_shm.h"
#include "vdirect_audio.h"

_Static_assert(OM_VD_TRC_SMPTE2084 == (int)AVCOL_TRC_SMPTE2084 && OM_VD_TRC_ARIB_STD_B67 == (int)AVCOL_TRC_ARIB_STD_B67,
               "OM_VD_TRC_* must match FFmpeg AVColorTransferCharacteristic");
_Static_assert(OM_VD_COL_SPC_RGB == (int)AVCOL_SPC_RGB &&
               OM_VD_COL_SPC_BT709 == (int)AVCOL_SPC_BT709 &&
               OM_VD_COL_SPC_UNSPECIFIED == (int)AVCOL_SPC_UNSPECIFIED &&
               OM_VD_COL_SPC_BT470BG == (int)AVCOL_SPC_BT470BG &&
               OM_VD_COL_SPC_SMPTE170M == (int)AVCOL_SPC_SMPTE170M &&
               OM_VD_COL_SPC_BT2020_NCL == (int)AVCOL_SPC_BT2020_NCL &&
               OM_VD_COL_SPC_BT2020_CL == (int)AVCOL_SPC_BT2020_CL,
               "OM_VD_COL_SPC_* must match FFmpeg AVColorSpace");
_Static_assert(OM_VD_COL_RANGE_UNSPECIFIED == (int)AVCOL_RANGE_UNSPECIFIED &&
               OM_VD_COL_RANGE_MPEG == (int)AVCOL_RANGE_MPEG &&
               OM_VD_COL_RANGE_JPEG == (int)AVCOL_RANGE_JPEG,
               "OM_VD_COL_RANGE_* must match FFmpeg AVColorRange");

#define PROG "omarchy-ambient-vdirect"
#define EXIT_FALLBACK 75

// DRMF_* fourccs and DRM_MOD_* modifiers: vdirect_util.h.

#define MAX_FMODS 512
#define MAX_VALIDATED 8
#define MAX_ORPHANS 16
#define MAX_RECTS 32
#define MAX_IPC_CLIENTS 4
#define FRAME_POOL 8
// Above this rate every commit asks for a frame callback; at or below it the
// frame timer paces presentation alone and frame callbacks are requested
// only to recover from a stall.
#define FRAME_CB_MIN_FPS 45.0
// Machines with this much RAM or less run as with --low-ram.
#define LOW_RAM_MIB 2560
#define VPP_RING 3
#define RELEASE_WATCHDOG_S 1.5
#define UNLOAD_AFTER_S 5.0
#define OCCLUDED_PCT 5.0
#define STALL_TIMEOUT_S 1.0

enum { BAT_FULL, BAT_20FPS, BAT_POSTER, BAT_OFF };
enum { FADE_NONE, FADE_FROM_STILL, FADE_TO_STILL };

typedef struct App App;

typedef struct Output {
    App* app;
    uint32_t reg_name;
    struct wl_output* wl_output;
    char name[64];
    int32_t scale;
    uint32_t frac120;
    int mode_w, mode_h;
    bool named, wl_done;

    OmFpsLabel fps;
    struct wl_surface* surface;
    struct zwlr_layer_surface_v1* layer;
    struct wp_viewport* viewport;
    struct wp_fractional_scale_v1* fscale;
    int lw, lh;
    bool configured, closed, mapped, region_dirty;
    double configured_at;
    struct wl_callback* frame_cb;
    double frame_cb_since;
    struct wl_buffer* shown;
    bool video_shown;  // `shown` is a video frame (partial damage applies)
    // The viewport state last sent, so an unchanged crop is not sent again.
    bool vp_valid;
    int32_t vp_src[4];
    int vp_dw, vp_dh;

    struct wl_surface* sub_surface;
    struct wl_subsurface* sub;
    struct wp_viewport* sub_viewport;
    struct wp_alpha_modifier_surface_v1* sub_alpha;
    struct wl_callback* sub_frame_cb;

    bool dpms_off;
    bool hypr_hidden;
    double visible_pct;
    OmVdIRect rects[MAX_RECTS];
    int rect_count;
    bool rects_valid;
    OmVdYuvState yuv;
    bool yuv_synced;
    OmVdEglWin egl;  // Path C's window on this surface
    int td_shown;  // 1 + the tile map frame `shown` is; 0 when unknown (damage in full)
    // Content damage of each step of the loop, for the map, place and margin below.
    OmTdStep* td_steps;
    const uint8_t* td_steps_bits;
    int td_steps_n, td_steps_margin;
    OmVdRect td_steps_at;

    struct Output* next;
} Output;

typedef struct {
    int fd;
    uint64_t generation;
    // A load names two absolute paths, each possibly JSON-escaped.
    char buf[2 * PATH_MAX + 256];
    size_t len;
} IpcClient;

typedef struct {
    struct wl_buffer* buf;
    int w, h;
    char path[PATH_MAX];
} ShmStill;

struct App {
    // Options
    int argc;
    char** argv;
    char video_path[PATH_MAX];
    int video_arg;            // argv index of the video (the one a fallback may swap for play_path)
    char play_path[PATH_MAX];  // a cached display-sized or GIF-transcoded copy actually played
    bool is_gif;
    // --intro (or a load's "intro"): played once, then the loop at loop_path
    // takes over in place under its last frame (media_swap).
    char intro_path[PATH_MAX];
    char loop_path[PATH_MAX];
    bool in_intro;
    char output_filter[64];
    char ns[128];
    uint32_t layer;
    char socket_path[PATH_MAX];
    char from_still[PATH_MAX];
    int fade_ms;
    char to_still[PATH_MAX];
    int to_fade_ms;
    bool muted, once, keep_open, low_ram, allow_4k, downscaled, no_fallback, loop;
    int user_fps;
    int backend_req;
    bool layer_set;
    // --screensaver: over everything, with the keyboard, never paused for
    // occlusion or the battery; silent unless OMARCHY_AMBIENT_SETTING_AUDIO=on.
    bool screensaver;
    // --preview: the selector's slanted box on the overlay layer.
    bool preview;
    int preview_skew;
    OmVdIRect preview_rect;
    bool has_preview_rect;
    struct wl_seat* seat;
    struct wl_pointer* pointer;
    // omarchy-ambient-video is what this clip needs (sound, PQ, a codec or
    // container this engine has no decoder for): the hand-over is allowed.
    bool mpv_wanted;
    bool has_audio;
    // The clip's sound (vdirect_audio.h): OM_VD_AUDIO_OFF without a track,
    // MUTED, or PIPEWIRE. audio_failed: PipeWire could not be reached once,
    // so later clips play muted without asking again.
    OmVdAudio audio;
    bool audio_failed;
    bool pq;
    int battery_mode;
    const char* fallback_reason;

    // Wayland
    struct wl_display* dpy;
    struct wl_registry* reg;
    struct wl_compositor* comp;
    struct wl_subcompositor* subcomp;
    struct wl_shm* shm;
    struct zwlr_layer_shell_v1* layer_shell;
    struct wp_viewporter* viewporter;
    struct wp_fractional_scale_manager_v1* fscale_mgr;
    struct zwp_linux_dmabuf_v1* dmabuf;
    struct wp_alpha_modifier_v1* alpha_mgr;
    struct wp_single_pixel_buffer_manager_v1* spb_mgr;
    OmVdFmod fmods[MAX_FMODS];
    int n_fmods;
    OmVdFmod validated[MAX_VALIDATED];
    int n_validated;
    OmVdFmod refused[MAX_VALIDATED];
    int n_refused;
    Output* outputs;
    bool surfaces_enabled;
    struct wl_buffer* black_buf;
    struct wl_buffer* orphans[MAX_ORPHANS];
    int n_orphans;

    // Decode
    AVFormatContext* fmt;
    AVCodecContext* dec;
    AVBufferRef* hw_dev;
    VADisplay va;
    AVPacket* pkt;
    int vs;
    bool demux_eof, draining;
    char va_node[64];
    enum AVCodecID codec_id;
    int level;
    int vid_w, vid_h, coded_w, coded_h;
    double vid_fps;
    double duration;
    double start_time;
    AVRational tb;
    int extra_surfaces;
    int extra_base;     // extra_surfaces without the retire ring's depth
    int pool_size;
    bool slim_pool_used, slim_pool_failed;
    int decode_errors;
    // Demuxed packets of a small looping file, replayed from memory after
    // the first pass (OM_VD_PKT_CACHE_MAX at most).
    AVPacket** pc;
    int pc_n, pc_cap, pc_pos;
    size_t pc_bytes;
    size_t pc_budget;   // om_vd_pkt_cache_budget, or OMARCHY_AMBIENT_VDIRECT_PKT_CACHE_MIB
    bool pc_eligible;   // this file may be cached at all
    bool pc_recording;  // this pass started at the first packet and is being kept
    bool pc_complete;   // a whole pass is in memory: loops replay it
    bool pc_replaying;  // packets come from memory in this pass

    OmVdLoopClock lclock;
    double clock_base;
    bool need_rebase;
    int divisor;
    uint64_t frame_index;
    AVFrame* pending;
    double pending_pts, pending_raw, pending_dur;
    AVFrame* frame_pool[FRAME_POOL];   // unreferenced AVFrames to reuse
    int n_frame_pool;
    OmVdRetire retiring;               // grace holds after wl_buffer.release (two releases deep)
    AVFrame* last_frame;
    double last_pts, last_raw;
    double skip_until_raw;
    bool eof_hold;

    // Presentation
    int path;
    bool nv12_stock;        // Path A' (NV12 on a compositor without ambient.so)
    unsigned rungs_failed;  // OM_VD_RUNG_* this clip already failed on
    bool hw_failed;         // VAAPI could not decode this clip
    bool sw_decode;         // the decoder runs in software (Path D)
    bool pool_for_vpp;      // the VAAPI pool was sized for VideoProc (one spare)
    bool verify_ino;        // OMARCHY_AMBIENT_VDIRECT_VERIFY_INO=1
    OmVdShmRing shm_ring;   // Path D
    OmVdShmConv shm_conv;
    OmVdEgl egl;            // Path C
    bool egl_failed;
    OmVdCache cache;
    const void* cache_hw_frames;  // AVHWFramesContext* the cached VASurfaceIDs belong to
    VAConfigID vpp_cfg;
    VAContextID vpp_ctx;
    VASurfaceID vpp_surf[VPP_RING];
    struct wl_buffer* vpp_buf[VPP_RING];
    bool vpp_busy[VPP_RING];
    double vpp_since[VPP_RING];
    bool vpp_ready;
    bool vpp_linear;  // the tiled BGRX surfaces did not import: LINEAR ones from now on
    int vpp_w, vpp_h;
    enum AVPixelFormat vpp_sw_fmt;
    bool vpp_sw_valid;
    char diag[256];   // why the last presentation step failed (sync, convert, export, import)
    struct wl_buffer* current_buf;
    int current_buf_w, current_buf_h;
    OmVdRect current_content;
    bool first_frame_shown;
    uint64_t presented;
    // Content damage: which tiles change from frame to frame (tile_damage.h)
    OmTd td;
    char td_path[PATH_MAX];  // the file td (or the child mapping it) is for
    pid_t td_pid;
    bool td_tried;
    bool td_off;

    // Policy
    bool user_paused, still_paused, occluded, unloaded, battery_paused, stalled;
    double paused_since;
    double saved_raw;
    bool has_charger, on_battery;
    double last_battery_check;
    char power_path[PATH_MAX];
    int uevent_fd;  // kernel uevents: a charger change wakes the loop

    // Stills and fades
    ShmStill still;     // fading still (sub-surfaces) or the held still (parent)
    bool still_on_parent;
    int fade_kind;
    int fade_ms_active;
    double fade_start;
    bool fade_exit_after;
    bool to_still_started;

    // IPC
    int ipc_fd;
    bool ipc_bound;
    IpcClient clients[MAX_IPC_CLIENTS];
    uint64_t ipc_gen;

    // Hyprland
    char hypr_sock[108], hypr_sock2[108];  // sun_path
    int hypr_fd;
    char hypr_buf[4096];
    size_t hypr_len;
    bool nv12_ext;
    bool hdr_output;
    int hdr_yuv_cm;      // 0: off/absent, 1: active, 2: lazy probing ("unknown")
    bool yuv_create_immed;
    bool p010_ext;       // the plugin samples P010 as well
    bool yuv_overrides;  // the plugin accepts `ambient yuv <OUTPUT> <matrix> <range>`
    bool hypr_yuv_dirty; // `ambient caps` reported an active override != "none" at start
    int yuv_colorspace;
    int yuv_color_range;
    char yuv_matrix[8];
    char yuv_range[8];
    bool hypr_plugin;
    bool hypr_ambient_events;  // the plugin sends ambient>> itself
    double hypr_retry_at;

    // Loop
    int tfd_frame, tfd_house, tfd_fade, sfd;
    double armed_due;   // what tfd_frame is armed for (0: disarmed)
    double house_due;   // what tfd_house is armed for (0: disarmed)
    double house_ran;   // when housekeeping last ran
    bool tick_wanted;   // something video_tick waits on changed
    bool house_wanted;  // run housekeeping at the end of this iteration
    bool quit;
    int exit_code;
};

static App* g_app;

// ------------------------------------------------------------------ Small helpers

static double now_mono(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static bool parse_int(const char* s, int* out) {
    if (!s || !*s) return false;
    char* end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno || !end || *end || v < INT_MIN || v > INT_MAX) return false;
    *out = (int)v;
    return true;
}

// A path copied whole or not at all (an empty string): never truncated.
static bool copy_path(char* dst, size_t dst_sz, const char* src) {
    size_t n = strnlen(src, dst_sz);
    if (n >= dst_sz) {
        dst[0] = '\0';
        return false;
    }
    memmove(dst, src, n + 1);
    return true;
}

static const char* env_or(const char* name, const char* def) {
    const char* v = getenv(name);
    return (v && *v) ? v : def;
}

static int parse_battery_mode(const char* m) {
    if (!m) return BAT_FULL;
    if (strcmp(m, "20fps") == 0) return BAT_20FPS;
    if (strcmp(m, "poster") == 0 || strcmp(m, "battery_poster") == 0) return BAT_POSTER;
    if (strcmp(m, "off") == 0) return BAT_OFF;
    return BAT_FULL;
}

static void arm_timer_abs(int fd, double when) {
    struct itimerspec its;
    memset(&its, 0, sizeof(its));
    if (when > 0) {
        its.it_value.tv_sec = (time_t)when;
        its.it_value.tv_nsec = (long)((when - floor(when)) * 1e9);
        if (its.it_value.tv_sec == 0 && its.it_value.tv_nsec == 0) its.it_value.tv_nsec = 1;
    }
    timerfd_settime(fd, TFD_TIMER_ABSTIME, &its, NULL);
}

static void arm_timer_periodic(int fd, int ms) {
    struct itimerspec its;
    memset(&its, 0, sizeof(its));
    if (ms > 0) {
        its.it_value.tv_sec = ms / 1000;
        its.it_value.tv_nsec = (long)(ms % 1000) * 1000000L;
        its.it_interval = its.it_value;
    }
    timerfd_settime(fd, 0, &its, NULL);
}

// A timerfd holds one 8-byte expiration count: one read empties it.
static void drain_fd(int fd) {
    uint64_t v;
    (void)!read(fd, &v, sizeof(v));
}

// The frame timer, re-armed only when its deadline really changes.
static void arm_frame(App* app, double due) {
    if (due <= 0) {
        if (app->armed_due == 0) return;
        app->armed_due = 0;
        arm_timer_abs(app->tfd_frame, 0);
        return;
    }
    if (app->armed_due > 0 && fabs(due - app->armed_due) < 1e-4) return;
    app->armed_due = due;
    arm_timer_abs(app->tfd_frame, due);
}

// MemTotal of /proc/meminfo in MiB, or 0 when unknown.
static long mem_total_mib(void) {
    FILE* f = fopen("/proc/meminfo", "re");
    if (!f) return 0;
    char line[128];
    long kb = 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "MemTotal: %ld kB", &kb) == 1) break;
    }
    fclose(f);
    return kb > 0 ? kb / 1024 : 0;
}

// ------------------------------------------------------------------ AVFrame reuse

// Decoded frames move between a few AVFrame structs instead of one
// av_frame_alloc()/av_frame_free() pair per frame.
static AVFrame* frame_get(App* app) {
    if (app->n_frame_pool > 0) return app->frame_pool[--app->n_frame_pool];
    return av_frame_alloc();
}

static void frame_put(App* app, AVFrame** f) {
    if (!f || !*f) return;
    av_frame_unref(*f);
    if (app->n_frame_pool < FRAME_POOL) app->frame_pool[app->n_frame_pool++] = *f;
    else av_frame_free(f);
    *f = NULL;
}

// ------------------------------------------------------------------ Minimal JSON

static const char* json_ws(const char* p) {
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

static const char* json_skip_string(const char* p) {
    if (*p != '"') return p;
    p++;
    while (*p && *p != '"') p += (*p == '\\' && p[1]) ? 2 : 1;
    return *p == '"' ? p + 1 : p;
}

static const char* json_skip_value(const char* p) {
    p = json_ws(p);
    if (*p == '"') return json_skip_string(p);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        while (*p) {
            if (*p == '"') { p = json_skip_string(p); continue; }
            if (*p == '{' || *p == '[') depth++;
            else if (*p == '}' || *p == ']') {
                depth--;
                p++;
                if (depth == 0) return p;
                continue;
            }
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && !isspace((unsigned char)*p)) p++;
    return p;
}

static bool json_string(const char* p, char* out, size_t out_sz) {
    p = json_ws(p);
    if (*p != '"' || out_sz == 0) return false;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) {
            char e = *p++;
            c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e;
        }
        if (i + 1 < out_sz) out[i++] = c;
    }
    out[i] = '\0';
    return *p == '"';
}

static const char* json_key(const char* obj, const char* key) {
    const char* p = json_ws(obj);
    if (*p != '{') return NULL;
    p++;
    while (*p) {
        p = json_ws(p);
        if (*p == '}' || !*p) return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        char k[64];
        if (!json_string(p, k, sizeof(k))) return NULL;
        p = json_ws(json_skip_string(p));
        if (*p != ':') return NULL;
        p = json_ws(p + 1);
        if (strcmp(k, key) == 0) return p;
        p = json_skip_value(p);
    }
    return NULL;
}

static void json_escape(const char* src, char* dst, size_t dst_sz) {
    size_t o = 0;
    for (const unsigned char* p = (const unsigned char*)(src ? src : ""); *p && o + 3 < dst_sz; p++) {
        if (*p == '"' || *p == '\\') { dst[o++] = '\\'; dst[o++] = (char)*p; }
        else if (*p == '\n') { dst[o++] = '\\'; dst[o++] = 'n'; }
        else if (*p >= 0x20) dst[o++] = (char)*p;
    }
    dst[o] = '\0';
}

// ------------------------------------------------------------------ Fallback

static bool is_executable_other(const char* path) {
    if (!path || !*path || access(path, X_OK) != 0) return false;
    char a[PATH_MAX], b[PATH_MAX];
    if (realpath(path, a) && realpath("/proc/self/exe", b) && strcmp(a, b) == 0) return false;
    return true;
}

static bool find_fallback_bin(char* out, size_t out_sz) {
    const char* env = getenv("OMARCHY_AMBIENT_VDIRECT_FALLBACK");
    if (env && *env) {
        if (!is_executable_other(env)) return false;
        snprintf(out, out_sz, "%s", env);
        return true;
    }
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n > 0) {
        self[n] = '\0';
        char* slash = strrchr(self, '/');
        if (slash) {
            *slash = '\0';
            char c[PATH_MAX + 64];
            snprintf(c, sizeof(c), "%s/omarchy-ambient-video", self);
            if (is_executable_other(c) && snprintf(out, out_sz, "%s", c) < (int)out_sz) return true;
        }
    }
    const char* home = getenv("HOME");
    char hc[PATH_MAX];
    snprintf(hc, sizeof(hc), "%s/.local/lib/omarchy-ambient/video/omarchy-ambient-video", home ? home : "/nonexistent");
    const char* cands[] = { hc, "/usr/lib/omarchy-ambient/video/omarchy-ambient-video",
                            "/usr/local/lib/omarchy-ambient/video/omarchy-ambient-video" };
    for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); i++) {
        if (is_executable_other(cands[i])) { snprintf(out, out_sz, "%s", cands[i]); return true; }
    }
    return false;
}

static void hypr_reset_all_yuv(App* app);
static void audio_teardown(App* app);

// Execs omarchy-ambient-video with the original arguments minus the options
// only this engine knows. A cached copy this engine already made (a
// display-sized downscale, a GIF's H.264 transcode) is what it gets to play,
// so it never decodes raw 4K or transcodes again. Never returns.
static void handover_exec(App* app, const char* why) {
    fprintf(stderr, PROG ": %s; handing over to omarchy-ambient-video\n", why);
    hypr_reset_all_yuv(app);
    audio_teardown(app);  // PipeWire's threads stop before the exec or exit
    if (app->no_fallback) exit(EXIT_FALLBACK);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);  // the other engine handles SIGTERM itself
    char bin[PATH_MAX];
    if (!find_fallback_bin(bin, sizeof(bin))) {
        fprintf(stderr, PROG ": omarchy-ambient-video not found\n");
        exit(EXIT_FALLBACK);
    }
    if (app->ipc_bound && app->socket_path[0]) unlink(app->socket_path);
    char** argv = calloc((size_t)app->argc + 2, sizeof(char*));
    if (!argv) exit(EXIT_FALLBACK);
    bool ready_copy = app->play_path[0] && om_file_is_ready(app->play_path);
    if (app->in_intro && app->intro_path[0]) {
        // The other engine has no --intro: it plays the intro once (from the
        // copy made for it, if any), then the loop below.
        om_vd_intro_argv(app->argc, app->argv, app->video_arg, ready_copy ? app->play_path : app->intro_path, bin,
                         argv);
        fflush(NULL);
        pid_t pid = fork();
        if (pid == 0) {
            execv(bin, argv);
            _exit(EXIT_FALLBACK);
        }
        int st;
        while (pid > 0 && waitpid(pid, &st, 0) < 0 && errno == EINTR) {
        }
        ready_copy = false;  // the copy was the intro's, not the loop's
    }
    om_vd_fallback_argv(app->argc, app->argv, app->video_arg, ready_copy ? app->play_path : NULL, bin, argv);
    fflush(NULL);
    execv(bin, argv);
    fprintf(stderr, PROG ": exec %s failed: %s\n", bin, strerror(errno));
    exit(EXIT_FALLBACK);
}

// libmpv plays only what this engine cannot: a clip with sound, PQ without
// ambient.so, a codec or container it has no decoder for (app->mpv_wanted).
// Anything else that fails before the first frame exits 75, unless
// OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1 asks for the old hand-over.
static bool mpv_handover_allowed(const App* app) {
    const char* allow = getenv("OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK");
    return app->mpv_wanted || (allow && strcmp(allow, "1") == 0);
}

static void fallback_exec(App* app, const char* why) {
    if (!mpv_handover_allowed(app)) {
        hypr_reset_all_yuv(app);
        audio_teardown(app);
        fprintf(stderr, PROG ": %s; not handing over to omarchy-ambient-video "
                "(OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1 allows it)\n", why);
        fflush(NULL);
        exit(EXIT_FALLBACK);
    }
    handover_exec(app, why);
}

// Before the first frame any failure hands over; after it, the error is ours.
static void fail_or_fallback(App* app, const char* why) {
    if (!app->first_frame_shown) fallback_exec(app, why);
    fprintf(stderr, PROG ": %s\n", why);
    app->quit = true;
    app->exit_code = 1;
}

// ------------------------------------------------------------------ Hyprland

static bool hypr_query(const char* sock_path, const char* cmd, char* out, size_t out_sz) {
    if (!sock_path[0]) return false;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) { close(fd); return false; }
    size_t len = strlen(cmd);
    if (send(fd, cmd, len, MSG_NOSIGNAL) != (ssize_t)len) { close(fd); return false; }
    size_t total = 0;
    while (total + 1 < out_sz) {
        ssize_t n = recv(fd, out + total, out_sz - 1 - total, 0);
        if (n <= 0) break;
        total += (size_t)n;
    }
    close(fd);
    out[total] = '\0';
    return total > 0;
}

static void hypr_paths(App* app) {
    const char* sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (!sig || !*sig) return;
    const char* rt = getenv("XDG_RUNTIME_DIR");
    char fb[64];
    if (!rt || !*rt) {
        snprintf(fb, sizeof(fb), "/run/user/%u", (unsigned)getuid());
        rt = fb;
    }
    if (snprintf(app->hypr_sock, sizeof(app->hypr_sock), "%s/hypr/%s/.socket.sock", rt, sig) >= (int)sizeof(app->hypr_sock) ||
        snprintf(app->hypr_sock2, sizeof(app->hypr_sock2), "%s/hypr/%s/.socket2.sock", rt, sig) >= (int)sizeof(app->hypr_sock2))
        app->hypr_sock[0] = app->hypr_sock2[0] = '\0';
}

static bool output_wanted(App* app, Output* o);

static void hypr_query_caps(App* app) {
    app->nv12_ext = false;
    app->hdr_output = false;
    app->hdr_yuv_cm = 0;
    app->yuv_create_immed = false;
    app->p010_ext = false;
    app->yuv_overrides = false;
    app->hypr_yuv_dirty = false;
    char buf[4096];
    if (hypr_query(app->hypr_sock, "ambient caps", buf, sizeof(buf))) {
        app->nv12_ext = om_vd_caps_flag(buf, "nv12_ext");
        app->hdr_yuv_cm = om_vd_caps_hdr_yuv_cm(buf);
        app->yuv_create_immed = strstr(buf, "yuv_import=create_immed") != NULL;
        app->p010_ext = om_vd_caps_flag(buf, "p010_ext") || om_vd_caps_flag(buf, "p010");
        app->yuv_overrides = app->nv12_ext &&
                             (om_vd_caps_has_key(buf, "yuv_overrides") || om_vd_caps_has_key(buf, "yuv_bt2020"));
        app->hypr_yuv_dirty = app->yuv_overrides && !strstr(buf, "yuv_overrides=none") &&
                              !strstr(buf, "\"yuv_overrides\":\"none\"");
        if (!strstr(buf, "unknown request")) app->hypr_plugin = true;
    }
    // Hyprland 0.57 renders GL_TEXTURE_EXTERNAL_OES via SH_FRAG_EXT without
    // SH_FEAT_CM (sRGB->HDR EOTF), washing out SDR video on HDR monitors
    // unless ambient.so advertises hdr_yuv_cm (1 or unknown/lazy). When
    // disallowed, disable Path A NV12/P010 external-texture import on HDR
    // outputs so vdirect uses GL_TEXTURE_2D RGBX (Path B VPP) or hands over
    // to omarchy-ambient-video, both of which go through Hyprland CM in SDR.
    if (app->hypr_sock[0]) {
        char mon_buf[16384];
        if (hypr_query(app->hypr_sock, "j/monitors", mon_buf, sizeof(mon_buf)) &&
            om_vd_monitors_json_has_hdr(mon_buf, app->output_filter)) {
            app->hdr_output = true;
            if (!om_vd_allow_nv12_on_output(app->nv12_ext, true, app->hdr_yuv_cm)) {
                app->nv12_ext = false;
                app->p010_ext = false;
                app->yuv_overrides = false;
                app->hypr_yuv_dirty = false;
            }
        }
    }
}

static void app_update_yuv_hint(App* app, int colorspace, int color_range, int width, int height) {
    const char *m = "auto", *r = "auto";
    om_vd_yuv_hint_for_frame(colorspace, color_range, width, height, &m, &r);
    app->yuv_colorspace = colorspace;
    app->yuv_color_range = color_range;
    snprintf(app->yuv_matrix, sizeof(app->yuv_matrix), "%s", m);
    snprintf(app->yuv_range, sizeof(app->yuv_range), "%s", r);
}

static void hypr_send_output_yuv(App* app, Output* o, const char* matrix, const char* range, bool force) {
    if (!app->yuv_overrides || !app->hypr_sock[0] || !o->named || !o->name[0]) return;
    if (!om_vd_yuv_needs_send(&o->yuv, matrix, range, force)) {
        o->yuv_synced = true;
        return;
    }
    char cmd[128], reply[128];
    if (!om_vd_format_yuv_cmd(o->name, matrix, range, cmd, sizeof(cmd))) return;
    if (hypr_query(app->hypr_sock, cmd, reply, sizeof(reply)) && strncmp(reply, "ok", 2) == 0) {
        om_vd_yuv_record_sent(&o->yuv, matrix, range);
        o->yuv_synced = true;
    }
}

static void hypr_sync_output_yuv(App* app, Output* o) {
    if (!app->surfaces_enabled || o->closed || !output_wanted(app, o)) return;
    // VideoProc hands the compositor BGRX surfaces: only the YUV path overrides YUV import.
    const char* m = (app->path == OM_VD_PATH_NV12 && app->yuv_matrix[0]) ? app->yuv_matrix : "auto";
    const char* r = (app->path == OM_VD_PATH_NV12 && app->yuv_range[0]) ? app->yuv_range : "auto";
    bool force = !o->yuv_synced && app->hypr_yuv_dirty;
    hypr_send_output_yuv(app, o, m, r, force);
}

static void hypr_sync_yuv(App* app) {
    if (!app->yuv_overrides || !app->surfaces_enabled) return;
    for (Output* o = app->outputs; o; o = o->next) hypr_sync_output_yuv(app, o);
}

static void hypr_reset_output_yuv(App* app, Output* o) {
    bool force = !o->yuv_synced && app->hypr_yuv_dirty && output_wanted(app, o);
    hypr_send_output_yuv(app, o, "auto", "auto", force);
}

static void hypr_reset_all_yuv(App* app) {
    if (!app->yuv_overrides || !app->hypr_sock[0]) return;
    for (Output* o = app->outputs; o; o = o->next) hypr_reset_output_yuv(app, o);
}

static const char* json_find_named(const char* json, const char* name) {
    const char* p = json_ws(json);
    if (*p == '{') {  // a single object
        const char* nv = json_key(p, "name");
        char n[64];
        return nv && json_string(nv, n, sizeof(n)) && strcmp(n, name) == 0 ? p : NULL;
    }
    if (*p != '[') return NULL;
    p++;
    while (*p) {
        p = json_ws(p);
        if (*p == ']' || !*p) break;
        if (*p == ',') { p++; continue; }
        if (*p == '{') {
            const char* nv = json_key(p, "name");
            char n[64];
            if (nv && json_string(nv, n, sizeof(n)) && strcmp(n, name) == 0) return p;
        }
        p = json_skip_value(p);
    }
    return NULL;
}

static void hypr_apply_entry(Output* out, const char* entry) {
    const char* v_vis = json_key(entry, "visible");
    const char* v_rects = json_key(entry, "opaque_visible_rects");
    const char* v_state = json_key(entry, "state");
    out->visible_pct = v_vis ? strtod(v_vis, NULL) : -1.0;
    out->rects_valid = false;
    out->rect_count = 0;
    if (v_rects && *v_rects == '[') {
        bool overflow = false;
        const char* p = v_rects + 1;
        while (*p) {
            p = json_ws(p);
            if (*p == ']' || !*p) break;
            if (*p == ',') { p++; continue; }
            int v[4] = { 0, 0, 0, 0 };
            bool ok = false;
            if (*p == '[') {
                int vi = 0;
                const char* q = p + 1;
                while (*q && *q != ']' && vi < 4) {
                    q = json_ws(q);
                    if (*q == ',') { q++; continue; }
                    char* e = NULL;
                    v[vi++] = (int)strtol(q, &e, 10);
                    if (e == q) break;
                    q = e;
                }
                ok = vi == 4;
            } else if (*p == '{') {
                const char* rx = json_key(p, "x");
                const char* ry = json_key(p, "y");
                const char* rw = json_key(p, "w");
                const char* rh = json_key(p, "h");
                if (!rw) rw = json_key(p, "width");
                if (!rh) rh = json_key(p, "height");
                if (rx && ry && rw && rh) {
                    v[0] = (int)strtol(rx, NULL, 10);
                    v[1] = (int)strtol(ry, NULL, 10);
                    v[2] = (int)strtol(rw, NULL, 10);
                    v[3] = (int)strtol(rh, NULL, 10);
                    ok = true;
                }
            }
            if (ok && v[2] > 0 && v[3] > 0) {
                if (out->rect_count < MAX_RECTS) out->rects[out->rect_count++] = (OmVdIRect){ v[0], v[1], v[2], v[3] };
                else overflow = true;
            }
            p = json_skip_value(p);
        }
        out->rects_valid = !overflow;
        if (overflow) out->rect_count = 0;
        if (out->visible_pct < 0 && out->rects_valid)
            out->visible_pct = 100.0 * om_vd_visible_fraction(out->rects, out->rect_count, out->lw, out->lh);
    }
    bool hidden_state = false;
    char st[32];
    if (v_state && json_string(v_state, st, sizeof(st)))
        hidden_state = !strcmp(st, "covered") || !strcmp(st, "off") || !strcmp(st, "locked") || !strcmp(st, "hidden");
    bool no_rects = out->rects_valid && out->rect_count == 0 && v_rects;
    out->hypr_hidden = hidden_state || no_rects || (out->visible_pct >= 0 && out->visible_pct < OCCLUDED_PCT);
}

static void update_visibility(App* app);

static void hypr_refresh(App* app) {
    if (!app->hypr_sock[0]) return;
    char* buf = malloc(65536);
    if (!buf) return;
    if (hypr_query(app->hypr_sock, "j/ambient", buf, 65536)) {
        const char* p = json_ws(buf);
        if (*p == '[' || *p == '{') {
            app->hypr_plugin = true;
            for (Output* o = app->outputs; o; o = o->next) {
                const char* e = json_find_named(buf, o->name);
                if (e) hypr_apply_entry(o, e);
            }
        }
    }
    free(buf);
    update_visibility(app);
}

static void hypr_connect2(App* app) {
    if (app->hypr_fd >= 0 || !app->hypr_sock2[0]) return;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", app->hypr_sock2);
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 && errno != EINPROGRESS) {
        close(fd);
        return;
    }
    app->hypr_fd = fd;
    app->hypr_len = 0;
}

static void hypr_event(App* app, const char* line, bool* refresh) {
    static const char* const window_events[] = {
        "workspace>>", "workspacev2>>", "focusedmon>>", "openwindow>>", "closewindow>>", "movewindow>>",
        "movewindowv2>>", "fullscreen>>", "changefloatingmode>>", "activespecial>>", "minimized>>",
    };
    if (!strncmp(line, "ambient>>", 9) || !strncmp(line, "ambient_rects>>", 15)) {
        app->hypr_ambient_events = true;
        *refresh = true;
    } else if (!strncmp(line, "dpms>>", 6)) {
        for (Output* o = app->outputs; o; o = o->next) o->dpms_off = om_drm_output_is_dpms_off_force(o->name);
        *refresh = true;
    } else if (!strncmp(line, "monitoradded", 12) || !strncmp(line, "monitorremoved", 14)) {
        *refresh = true;
    } else if (app->hypr_plugin && !app->hypr_ambient_events) {
        // A plugin that sends ambient>> when coverage changes makes the
        // window events noise: only an older one needs them to look again.
        for (size_t i = 0; i < sizeof(window_events) / sizeof(window_events[0]); i++) {
            if (!strncmp(line, window_events[i], strlen(window_events[i]))) { *refresh = true; break; }
        }
    }
}

static void hypr_drain(App* app) {
    bool refresh = false;
    for (;;) {
        if (app->hypr_len >= sizeof(app->hypr_buf) - 1) app->hypr_len = 0;
        ssize_t n = read(app->hypr_fd, app->hypr_buf + app->hypr_len, sizeof(app->hypr_buf) - 1 - app->hypr_len);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (n <= 0) {
            close(app->hypr_fd);
            app->hypr_fd = -1;
            app->hypr_retry_at = now_mono() + 5.0;
            break;
        }
        app->hypr_len += (size_t)n;
        app->hypr_buf[app->hypr_len] = '\0';
        char* start = app->hypr_buf;
        char* nl;
        while ((nl = strchr(start, '\n'))) {
            *nl = '\0';
            hypr_event(app, start, &refresh);
            start = nl + 1;
        }
        size_t rem = app->hypr_len - (size_t)(start - app->hypr_buf);
        memmove(app->hypr_buf, start, rem);
        app->hypr_len = rem;
    }
    if (refresh) hypr_refresh(app);
}

// ------------------------------------------------------------------ Battery

static bool probe_power(const char* dir_path, bool* has_charger, bool* on_battery) {
    *has_charger = false;
    *on_battery = false;
    DIR* d = opendir(dir_path);
    if (!d) return false;
    bool any_mains = false, any_online = false;
    struct dirent* de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char p[PATH_MAX], buf[32] = { 0 };
        if (snprintf(p, sizeof(p), "%s/%s/type", dir_path, de->d_name) >= (int)sizeof(p)) continue;
        FILE* f = fopen(p, "r");
        if (!f) continue;
        bool mains = fgets(buf, sizeof(buf), f) && strncmp(buf, "Mains", 5) == 0;
        fclose(f);
        if (!mains) continue;
        any_mains = true;
        if (snprintf(p, sizeof(p), "%s/%s/online", dir_path, de->d_name) >= (int)sizeof(p)) continue;
        f = fopen(p, "r");
        if (f) {
            if (fgets(buf, sizeof(buf), f) && buf[0] == '1') any_online = true;
            fclose(f);
        }
    }
    closedir(d);
    *has_charger = any_mains;
    *on_battery = any_mains && !any_online;
    return true;
}

static int fps_cap(const App* app) {
    int cap = app->user_fps;
    if (app->on_battery && app->battery_mode == BAT_20FPS) cap = (cap > 0 && cap < 20) ? cap : 20;
    if (app->preview) {
        // The carousel's preview: 30 fps, 20 on battery, as omarchy-ambient-video's.
        int pv = app->on_battery ? 20 : 30;
        cap = (cap > 0 && cap < pv) ? cap : pv;
    }
    return cap;
}

// ------------------------------------------------------------------ Wayland: buffers

static void buffer_release(void* data, struct wl_buffer* buf);
static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };

static bool fmod_advertised(App* app, uint32_t fmt, uint64_t mod) {
    return om_vd_fmod_listed(app->fmods, app->n_fmods, fmt, mod);
}

static bool fmt_advertised(App* app, uint32_t fmt) {
    return om_vd_fmt_listed(app->fmods, app->n_fmods, fmt);
}

typedef struct {
    struct wl_buffer* buf;
    int state;
} ParamsResult;

static void params_created(void* data, struct zwp_linux_buffer_params_v1* p, struct wl_buffer* b) {
    ParamsResult* r = data;
    r->buf = b;
    r->state = 1;
}

static void params_failed(void* data, struct zwp_linux_buffer_params_v1* p) {
    ParamsResult* r = data;
    r->state = -1;
}

static const struct zwp_linux_buffer_params_v1_listener params_listener = {
    .created = params_created,
    .failed = params_failed,
};

static void close_desc(VADRMPRIMESurfaceDescriptor* d) {
    for (uint32_t i = 0; i < d->num_objects && i < 4; i++) {
        if (d->objects[i].fd >= 0) close(d->objects[i].fd);
        d->objects[i].fd = -1;
    }
}

static bool export_surface(App* app, VASurfaceID sid, VADRMPRIMESurfaceDescriptor* d, bool* composed) {
    memset(d, 0, sizeof(*d));
    VAStatus st = vaExportSurfaceHandle(app->va, sid, VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
                                        VA_EXPORT_SURFACE_READ_ONLY | VA_EXPORT_SURFACE_COMPOSED_LAYERS, d);
    if (st == VA_STATUS_SUCCESS) {
        if (composed) *composed = true;
        return true;
    }
    memset(d, 0, sizeof(*d));
    st = vaExportSurfaceHandle(app->va, sid, VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
                               VA_EXPORT_SURFACE_READ_ONLY | VA_EXPORT_SURFACE_SEPARATE_LAYERS, d);
    if (composed) *composed = false;
    return st == VA_STATUS_SUCCESS;
}

typedef struct {
    uint32_t fmt;
    int n;
    int obj[4];
    uint32_t offset[4], pitch[4];
} PlaneLayout;

// Flattens an export into one wl_buffer's planes: a composed NV12/P010/BGRX
// layer, or separate luma + chroma layers put back together (R8 + GR88 as
// NV12, R16 + GR1616 as P010). Some drivers (i965) name a VideoProc surface
// by its VA fourcc, or not at all: fallback_fmt is what the caller created it
// as (0: no guess).
static bool desc_layout(const VADRMPRIMESurfaceDescriptor* d, PlaneLayout* pl, uint32_t fallback_fmt) {
    memset(pl, 0, sizeof(*pl));
    uint32_t pair = d->num_layers == 2 ? om_vd_two_layer_fmt(d->layers[0].drm_format, d->layers[1].drm_format) : 0;
    if (d->num_layers == 1) {
        pl->fmt = om_vd_single_layer_fmt(d->layers[0].drm_format, fallback_fmt);
        if (pl->fmt == 0) return false;
        pl->n = (int)d->layers[0].num_planes;
        if (pl->n < 1 || pl->n > 4) return false;
        for (int i = 0; i < pl->n; i++) {
            pl->obj[i] = (int)d->layers[0].object_index[i];
            pl->offset[i] = d->layers[0].offset[i];
            pl->pitch[i] = d->layers[0].pitch[i];
        }
    } else if (pair != 0) {
        pl->fmt = pair;
        pl->n = 2;
        for (int i = 0; i < 2; i++) {
            pl->obj[i] = (int)d->layers[i].object_index[0];
            pl->offset[i] = d->layers[i].offset[0];
            pl->pitch[i] = d->layers[i].pitch[0];
        }
    } else {
        return false;
    }
    for (int i = 0; i < pl->n; i++)
        if (pl->obj[i] < 0 || pl->obj[i] >= (int)d->num_objects) return false;
    return true;
}

static bool validated(App* app, uint32_t fmt, uint64_t mod) {
    for (int i = 0; i < app->n_validated; i++)
        if (app->validated[i].fmt == fmt && app->validated[i].mod == mod) return true;
    return false;
}

static bool refused(App* app, uint32_t fmt, uint64_t mod) {
    for (int i = 0; i < app->n_refused; i++)
        if (app->refused[i].fmt == fmt && app->refused[i].mod == mod) return true;
    return false;
}

static void remember_refused(App* app, uint32_t fmt, uint64_t mod) {
    if (refused(app, fmt, mod) || app->n_refused >= MAX_VALIDATED) return;
    app->refused[app->n_refused].fmt = fmt;
    app->refused[app->n_refused].mod = mod;
    app->n_refused++;
}

static struct zwp_linux_buffer_params_v1* make_params(App* app, const VADRMPRIMESurfaceDescriptor* d,
                                                      const PlaneLayout* pl, uint64_t mod) {
    struct zwp_linux_buffer_params_v1* params = zwp_linux_dmabuf_v1_create_params(app->dmabuf);
    for (int i = 0; i < pl->n; i++) {
        zwp_linux_buffer_params_v1_add(params, d->objects[pl->obj[i]].fd, (uint32_t)i, pl->offset[i], pl->pitch[i],
                                       (uint32_t)(mod >> 32), (uint32_t)(mod & 0xffffffffu));
    }
    return params;
}

// create() with a round trip: a refusal arrives as `failed`, never as a
// protocol error, so the next modifier can be tried.
static struct wl_buffer* create_checked(App* app, const VADRMPRIMESurfaceDescriptor* d, const PlaneLayout* pl,
                                        uint64_t mod, int w, int h) {
    struct zwp_linux_buffer_params_v1* params = make_params(app, d, pl, mod);
    ParamsResult r = { NULL, 0 };
    zwp_linux_buffer_params_v1_add_listener(params, &params_listener, &r);
    zwp_linux_buffer_params_v1_create(params, w, h, pl->fmt, 0);
    while (r.state == 0) {
        if (wl_display_roundtrip(app->dpy) < 0) break;
    }
    zwp_linux_buffer_params_v1_destroy(params);
    if (r.buf && app->n_validated < MAX_VALIDATED && !validated(app, pl->fmt, mod)) {
        app->validated[app->n_validated].fmt = pl->fmt;
        app->validated[app->n_validated].mod = mod;
        app->n_validated++;
    }
    return r.buf;
}

static const char* fourcc_str(uint32_t f, char out[5]);

// A wl_buffer over an exported surface. A format/modifier pair that already
// imported is created at once (create_immed); otherwise the surface's real
// modifier is tried first with a round trip, but only when the compositor
// lists that exact (format, modifier) pair, then the implicit one
// (DRM_FORMAT_MOD_INVALID: i965's Y-tiled BGRX on Gen7 under a compositor
// that lists XRGB8888 without that modifier still imports through GEM
// tiling). A pair the compositor refused is remembered and not tried again.
// A failure leaves its reason (format, modifier, pitch, display error) in
// app->diag.
static struct wl_buffer* desc_to_buffer(App* app, VADRMPRIMESurfaceDescriptor* d, int w, int h, uint32_t fallback_fmt,
                                        uint32_t* out_fmt, uint64_t* out_mod) {
    PlaneLayout pl;
    if (!app->dmabuf) {
        snprintf(app->diag, sizeof(app->diag), "import: no linux-dmabuf");
        return NULL;
    }
    if (!desc_layout(d, &pl, fallback_fmt)) {
        char f0[5], f1[5];
        snprintf(app->diag, sizeof(app->diag), "import: unusable export layout (%u layers, %s/%s)", d->num_layers,
                 fourcc_str(d->num_layers > 0 ? d->layers[0].drm_format : 0, f0),
                 fourcc_str(d->num_layers > 1 ? d->layers[1].drm_format : 0, f1));
        return NULL;
    }
    uint64_t surface_mod = d->objects[pl.obj[0]].drm_format_modifier;
    uint64_t mod = DRM_MOD_INVALID;
    bool immed = false;
    bool p010_ok = app->p010_ext || fmt_advertised(app, DRMF_P010);
    if (om_vd_yuv_immed_ok(pl.fmt, app->nv12_ext, app->yuv_create_immed, p010_ok)) {
        immed = true;
        mod = surface_mod;
    } else if (validated(app, pl.fmt, surface_mod)) {
        immed = true;
        mod = surface_mod;
    } else if (validated(app, pl.fmt, DRM_MOD_INVALID) && refused(app, pl.fmt, surface_mod)) {
        immed = true;
        mod = DRM_MOD_INVALID;
    }
    struct wl_buffer* buf = NULL;
    if (immed) {
        struct zwp_linux_buffer_params_v1* params = make_params(app, d, &pl, mod);
        buf = zwp_linux_buffer_params_v1_create_immed(params, w, h, pl.fmt, 0);
        zwp_linux_buffer_params_v1_destroy(params);
    } else if (fmt_advertised(app, pl.fmt)) {
        uint64_t tries[2];
        int n = om_vd_mod_tries(app->fmods, app->n_fmods, pl.fmt, surface_mod, refused(app, pl.fmt, surface_mod),
                                tries);
        for (int i = 0; i < n && !buf; i++) {
            buf = create_checked(app, d, &pl, tries[i], w, h);
            if (buf) mod = tries[i];
            else remember_refused(app, pl.fmt, tries[i]);
        }
    }
    if (buf) {
        wl_buffer_add_listener(buf, &buffer_listener, app);
    } else {
        char fc[5];
        snprintf(app->diag, sizeof(app->diag),
                 "import: %s refused fourcc=%s modifier=0x%016" PRIx64 "%s pitch=%u size=%dx%d planes=%d wl_error=%d",
                 immed ? "create_immed" : fmt_advertised(app, pl.fmt) ? "the compositor" : "unlisted format",
                 fourcc_str(pl.fmt, fc), surface_mod,
                 fmod_advertised(app, pl.fmt, surface_mod) ? " (listed)" : " (not listed)", pl.pitch[0], w, h, pl.n,
                 app->dpy ? wl_display_get_error(app->dpy) : 0);
    }
    if (out_fmt) *out_fmt = pl.fmt;
    if (out_mod) *out_mod = mod;
    return buf;
}

static int memfd_sized(size_t size) {
    int fd = memfd_create("omarchy-ambient-vdirect", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t)size) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

// An XRGB8888 wl_shm buffer of a decoded still. Our mapping and fd are gone
// as soon as the compositor has its own.
static struct wl_buffer* rgba_to_shm(App* app, const OmStillImage* img) {
    if (!app->shm || !img->rgba || img->width <= 0 || img->height <= 0) return NULL;
    int stride = img->width * 4;
    size_t size = (size_t)stride * (size_t)img->height;
    int fd = memfd_sized(size);
    if (fd < 0) return NULL;
    uint8_t* px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) {
        close(fd);
        return NULL;
    }
    const uint8_t* s = img->rgba;
    for (size_t i = 0; i < (size_t)img->width * (size_t)img->height; i++, s += 4) {
        px[i * 4 + 0] = s[2];
        px[i * 4 + 1] = s[1];
        px[i * 4 + 2] = s[0];
        px[i * 4 + 3] = 0xff;
    }
    struct wl_shm_pool* pool = wl_shm_create_pool(app->shm, fd, (int32_t)size);
    struct wl_buffer* buf = wl_shm_pool_create_buffer(pool, 0, img->width, img->height, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    wl_display_flush(app->dpy);
    munmap(px, size);
    close(fd);
    return buf;
}

static struct wl_buffer* make_black(App* app) {
    if (app->spb_mgr)
        return wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(app->spb_mgr, 0, 0, 0, UINT32_MAX);
    if (!app->shm) return NULL;
    int fd = memfd_sized(4);
    if (fd < 0) return NULL;
    struct wl_shm_pool* pool = wl_shm_create_pool(app->shm, fd, 4);
    struct wl_buffer* buf = wl_shm_pool_create_buffer(pool, 0, 1, 1, 4, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    wl_display_flush(app->dpy);
    close(fd);
    return buf;
}

static void largest_output_px(App* app, int* w, int* h) {
    *w = 0;
    *h = 0;
    for (Output* o = app->outputs; o; o = o->next) {
        int ow = o->mode_w, oh = o->mode_h;
        if ((ow <= 0 || oh <= 0) && o->lw > 0) {
            double s = o->frac120 ? o->frac120 / 120.0 : (o->scale > 0 ? o->scale : 1);
            ow = (int)lround(o->lw * s);
            oh = (int)lround(o->lh * s);
        }
        if (ow > *w) *w = ow;
        if (oh > *h) *h = oh;
    }
    if (*w <= 0 || *h <= 0) {
        *w = app->vid_w > 0 ? app->vid_w : 1920;
        *h = app->vid_h > 0 ? app->vid_h : 1080;
    }
}

static void show_current(App* app, Output* o);
static void sub_set_alpha(App* app, Output* o, double a, bool attach);

// Decodes a still into a new buffer. The one it replaces is destroyed only
// after every surface that showed it has the new one.
static bool still_load(App* app, const char* path) {
    int tw, th;
    largest_output_px(app, &tw, &th);
    OmStillImage img;
    if (!om_still_decode_file(path, tw, th, &img)) return false;
    struct wl_buffer* buf = rgba_to_shm(app, &img);
    int w = img.width, h = img.height;
    om_still_image_free(&img);
    malloc_trim(0);
    if (!buf) return false;
    struct wl_buffer* old = app->still.buf;
    app->still.buf = buf;
    app->still.w = w;
    app->still.h = h;
    snprintf(app->still.path, sizeof(app->still.path), "%s", path);
    if (old && app->still_on_parent) {
        for (Output* o = app->outputs; o; o = o->next) show_current(app, o);
    }
    if (old) {
        // A fade's sub-surfaces take the new still before the old one goes.
        for (Output* o = app->outputs; o; o = o->next)
            if (o->sub_surface) sub_set_alpha(app, o, -1, true);
        wl_buffer_destroy(old);
    }
    return true;
}

static void still_drop(App* app) {
    if (app->still.buf) wl_buffer_destroy(app->still.buf);
    app->still.buf = NULL;
    app->still_on_parent = false;
    malloc_trim(0);
}

// ------------------------------------------------------------------ Wayland: surfaces

static void frame_done(void* data, struct wl_callback* cb, uint32_t t);
static const struct wl_callback_listener frame_listener = { .done = frame_done };
static void sub_frame_done(void* data, struct wl_callback* cb, uint32_t t);
static const struct wl_callback_listener sub_frame_listener = { .done = sub_frame_done };

static void frame_done(void* data, struct wl_callback* cb, uint32_t t) {
    Output* o = data;
    wl_callback_destroy(cb);
    if (o->frame_cb == cb) o->frame_cb = NULL;
    if (o->app->stalled) o->app->tick_wanted = true;
    o->app->stalled = false;
}

static void sub_frame_done(void* data, struct wl_callback* cb, uint32_t t) {
    Output* o = data;
    wl_callback_destroy(cb);
    if (o->sub_frame_cb == cb) o->sub_frame_cb = NULL;
}

static bool output_wanted(App* app, Output* o) {
    if (!app->output_filter[0] || !strcmp(app->output_filter, "all") || !strcmp(app->output_filter, "*")) return true;
    return o->named && strcmp(o->name, app->output_filter) == 0;
}

static bool output_visible(const Output* o) {
    return o->configured && !o->closed && !o->dpms_off && !o->hypr_hidden;
}

static void set_opaque(App* app, Output* o) {
    if (!o->region_dirty) return;
    if (app->preview) {  // the slanted box blends over the carousel
        o->region_dirty = false;
        return;
    }
    struct wl_region* r = wl_compositor_create_region(app->comp);
    wl_region_add(r, 0, 0, o->lw, o->lh);
    wl_surface_set_opaque_region(o->surface, r);
    wl_region_destroy(r);
    o->region_dirty = false;
}

// Sends the viewport only when it changes. True when it did.
static bool set_viewport(Output* o, const int32_t src[4], int dw, int dh) {
    if (o->vp_valid && !memcmp(o->vp_src, src, sizeof(o->vp_src)) && o->vp_dw == dw && o->vp_dh == dh) return false;
    wp_viewport_set_source(o->viewport, src[0], src[1], src[2], src[3]);
    wp_viewport_set_destination(o->viewport, dw, dh);
    memcpy(o->vp_src, src, sizeof(o->vp_src));
    o->vp_dw = dw;
    o->vp_dh = dh;
    o->vp_valid = true;
    return true;
}

// The tiles that changed since the frame the output shows, as buffer
// rectangles. -1 when the whole picture is to be damaged.
static void td_steps_free(Output* o) {
    free(o->td_steps);
    o->td_steps = NULL;
    o->td_steps_bits = NULL;
    o->td_steps_n = 0;
}

// The remembered damage of the step to frame k, or NULL when it cannot be
// kept (no memory). A different map, place or margin starts over.
static OmTdStep* td_step(App* app, Output* o, OmVdRect content, int margin, int k) {
    if (o->td_steps_bits != app->td.bits || o->td_steps_n != app->td.n || o->td_steps_margin != margin ||
        memcmp(&o->td_steps_at, &content, sizeof(content)) != 0) {
        td_steps_free(o);
        o->td_steps = malloc(sizeof(OmTdStep) * (size_t)app->td.n);
        if (!o->td_steps) return NULL;
        for (int i = 0; i < app->td.n; i++) o->td_steps[i].n = OM_TD_STEP_UNKNOWN;
        o->td_steps_bits = app->td.bits;
        o->td_steps_n = app->td.n;
        o->td_steps_margin = margin;
        o->td_steps_at = content;
    }
    return &o->td_steps[k];
}

static int content_damage(App* app, Output* o, OmVdRect content, int td_idx, OmVdIRect* out, int max) {
    if (td_idx < 0 || o->td_shown <= 0 || app->td.n <= 0) return -1;
    // A scaled copy (the VPP path) is filtered: a changed source pixel moves
    // the scaled pixels around it, a few taps wide.
    double scale = fmax(content.w / app->td.w, content.h / app->td.h);
    int margin = OM_TD_MARGIN + (app->path == OM_VD_PATH_VPP ? (int)ceil(4.0 * fmax(scale, 1.0)) : 0);
    // One frame on from the one shown (the usual case): the loop has been
    // through this step before, or is about to remember it.
    OmTdStep* step = o->td_shown == td_idx ? td_step(app, o, content, margin, td_idx) : NULL;
    if (step && step->n != OM_TD_STEP_UNKNOWN) {
        if (step->n > 0) memcpy(out, step->r, sizeof(OmVdIRect) * (size_t)step->n);
        return step->n;
    }
    uint8_t bits[(OM_TD_MAX_TILES + 7) / 8];
    int n;
    if (!om_td_union(&app->td, o->td_shown - 1, td_idx, bits)) n = -1;
    else if (!om_td_any(bits, app->td.tx, app->td.ty)) n = 0;
    else if (om_td_share(&app->td, bits) > OM_TD_FULL_SHARE) n = -1;
    else if ((n = om_td_rects(&app->td, bits, content, margin, out, max)) > 0) {
        n = om_td_coalesce(out, n, OM_TD_SEND_RECTS);
        if (om_td_area(out, n) > OM_TD_FULL_SHARE * content.w * content.h) n = -1;
    }
    if (step) {
        step->n = (int8_t)n;
        if (n > 0) memcpy(step->r, out, sizeof(OmVdIRect) * (size_t)n);
    }
    return n;
}

static void damage_for(App* app, Output* o, OmVdRect src, OmVdRect content, int td_idx, bool full) {
    double vis = o->visible_pct;
    bool partial = !full && o->rects_valid && o->rect_count > 0 && vis >= 0 && vis < 99.9;
    OmVdIRect changed[OM_TD_MAX_RECTS];
    int nc = full ? -1 : content_damage(app, o, content, td_idx, changed, OM_TD_MAX_RECTS);
    if (nc == 0) {
        // The same picture: one pixel keeps the commit a frame without
        // redrawing anything that shows.
        wl_surface_damage_buffer(o->surface, (int)content.x, (int)content.y, 1, 1);
        return;
    }
    if (!partial && nc < 0) {
        wl_surface_damage_buffer(o->surface, 0, 0, INT32_MAX, INT32_MAX);
        return;
    }
    if (!partial) {
        for (int i = 0; i < nc; i++) wl_surface_damage_buffer(o->surface, changed[i].x, changed[i].y, changed[i].w, changed[i].h);
        return;
    }
    for (int i = 0; i < o->rect_count; i++) {
        OmVdIRect b;
        if (!om_vd_map_damage(src, o->lw, o->lh, o->rects[i], &b)) continue;
        if (nc < 0) {
            wl_surface_damage_buffer(o->surface, b.x, b.y, b.w, b.h);
            continue;
        }
        for (int k = 0; k < nc; k++) {
            OmVdIRect c;
            if (om_td_clip(b, changed[k], &c)) wl_surface_damage_buffer(o->surface, c.x, c.y, c.w, c.h);
        }
    }
}

// Attaches buf (content = the picture inside it) cover-cropped to the output.
// A video frame over a video frame with the same crop damages only what the
// windows above leave visible and, with a tile map (td_idx >= 0, the frame's
// index in it), only the tiles that changed; anything else is damaged in full.
static bool attach_cropped(App* app, Output* o, struct wl_buffer* buf, int bw, int bh, OmVdRect content, bool full_damage,
                           bool is_video, int td_idx) {
    int32_t fx[4];
    OmVdRect src = om_vd_cover_crop(0, 0, (int)lround(content.w), (int)lround(content.h), o->lw, o->lh);
    src.x += content.x;
    src.y += content.y;
    if (!om_vd_rect_to_fixed(src, bw, bh, fx)) return false;
    bool crop_changed = set_viewport(o, fx, o->lw, o->lh);
    wl_surface_attach(o->surface, buf, 0, 0);
    damage_for(app, o, src, content, td_idx, full_damage || crop_changed || !is_video || !o->video_shown || !o->mapped);
    set_opaque(app, o);
    o->shown = buf;
    o->video_shown = is_video;
    o->td_shown = is_video && td_idx >= 0 ? td_idx + 1 : 0;
    return true;
}

static void attach_black(App* app, Output* o) {
    if (!app->black_buf) app->black_buf = make_black(app);
    if (!app->black_buf) return;
    const int32_t whole[4] = { wl_fixed_from_int(-1), wl_fixed_from_int(-1), wl_fixed_from_int(-1), wl_fixed_from_int(-1) };
    set_viewport(o, whole, o->lw, o->lh);
    wl_surface_attach(o->surface, app->black_buf, 0, 0);
    wl_surface_damage_buffer(o->surface, 0, 0, INT32_MAX, INT32_MAX);
    set_opaque(app, o);
    o->shown = app->black_buf;
    o->video_shown = false;
    o->td_shown = 0;
}

// Frame callbacks pace presentation only above FRAME_CB_MIN_FPS. At 30 fps
// the frame timer does it alone: one wakeup per frame instead of a timer and
// a callback each, so the CPU can stay in its deep idle states. A stall
// (nothing could present) asks for one again to learn when to retry.
static bool want_frame_cb(const App* app) {
    double fps = app->vid_fps / (app->divisor > 0 ? app->divisor : 1);
    return app->stalled || fps > FRAME_CB_MIN_FPS || !app->first_frame_shown || app->fade_kind != FADE_NONE;
}

// The frame callback of the next commit (wl_surface_commit, or Path C's
// eglSwapBuffers).
static void request_frame_cb(Output* o) {
    if (!o->app->preview)
        om_fps_label_frame(&o->fps, o->app->comp, o->app->subcomp, o->app->shm, o->surface, o->lh, now_mono());
    if (o->frame_cb) wl_callback_destroy(o->frame_cb);
    o->frame_cb = NULL;
    if (want_frame_cb(o->app)) {
        o->frame_cb = wl_surface_frame(o->surface);
        wl_callback_add_listener(o->frame_cb, &frame_listener, o);
        o->frame_cb_since = now_mono();
    }
}

static void commit_with_frame(Output* o) {
    request_frame_cb(o);
    wl_surface_commit(o->surface);
    o->mapped = true;
}

static bool egl_redraw(App* app, Output* o);

static OmVdRect still_rect(App* app) {
    return (OmVdRect){ 0, 0, app->still.w, app->still.h };
}

// What an output shows when it is (re)configured or comes back.
static void show_current(App* app, Output* o) {
    if (!o->configured || o->closed) return;
    if (app->still_on_parent && app->still.buf) {
        attach_cropped(app, o, app->still.buf, app->still.w, app->still.h, still_rect(app), true, false, -1);
    } else if (app->path == OM_VD_PATH_EGL && app->first_frame_shown && egl_redraw(app, o)) {
        return;  // the swap committed it
    } else if (app->current_buf) {
        attach_cropped(app, o, app->current_buf, app->current_buf_w, app->current_buf_h, app->current_content, true, true, -1);
    } else if (app->fade_kind == FADE_FROM_STILL && app->still.buf) {
        attach_cropped(app, o, app->still.buf, app->still.w, app->still.h, still_rect(app), true, false, -1);
    } else if (!app->dec || app->unloaded || now_mono() - o->configured_at > 0.3) {
        attach_black(app, o);
    } else {
        return;  // the first frame is moments away: map with it, not with black
    }
    commit_with_frame(o);
}

static void sub_destroy(Output* o) {
    if (o->sub_frame_cb) wl_callback_destroy(o->sub_frame_cb);
    o->sub_frame_cb = NULL;
    if (o->sub_alpha) wp_alpha_modifier_surface_v1_destroy(o->sub_alpha);
    if (o->sub_viewport) wp_viewport_destroy(o->sub_viewport);
    if (o->sub) wl_subsurface_destroy(o->sub);
    if (o->sub_surface) wl_surface_destroy(o->sub_surface);
    o->sub_alpha = NULL;
    o->sub_viewport = NULL;
    o->sub = NULL;
    o->sub_surface = NULL;
}

static void sub_set_alpha(App* app, Output* o, double a, bool attach) {
    if (!o->sub_surface) return;
    if (attach) {
        int32_t fx[4];
        OmVdRect src = om_vd_cover_crop(0, 0, app->still.w, app->still.h, o->lw, o->lh);
        if (om_vd_rect_to_fixed(src, app->still.w, app->still.h, fx))
            wp_viewport_set_source(o->sub_viewport, fx[0], fx[1], fx[2], fx[3]);
        wp_viewport_set_destination(o->sub_viewport, o->lw, o->lh);
        wl_surface_attach(o->sub_surface, app->still.buf, 0, 0);
        wl_surface_damage_buffer(o->sub_surface, 0, 0, INT32_MAX, INT32_MAX);
    }
    if (o->sub_alpha && a >= 0) {  // a < 0: keep the current multiplier
        if (a > 1) a = 1;
        wp_alpha_modifier_surface_v1_set_multiplier(o->sub_alpha, (uint32_t)llround(a * (double)UINT32_MAX));
    }
    if (o->sub_frame_cb) wl_callback_destroy(o->sub_frame_cb);
    o->sub_frame_cb = wl_surface_frame(o->sub_surface);
    wl_callback_add_listener(o->sub_frame_cb, &sub_frame_listener, o);
    wl_surface_commit(o->sub_surface);
}

// A still above the video on a desynchronized sub-surface. One that exists
// already takes the current still and alpha: a fade to a still that starts
// while the fade from one still runs must not keep the old picture.
static bool sub_create(App* app, Output* o, double alpha) {
    if (o->sub_surface) {
        if (app->still.buf && o->configured) sub_set_alpha(app, o, alpha, true);
        return true;
    }
    if (!app->subcomp || !app->still.buf || !o->configured) return false;
    o->sub_surface = wl_compositor_create_surface(app->comp);
    o->sub = wl_subcompositor_get_subsurface(app->subcomp, o->sub_surface, o->surface);
    wl_subsurface_set_position(o->sub, 0, 0);
    wl_subsurface_place_above(o->sub, o->surface);
    wl_subsurface_set_desync(o->sub);
    o->sub_viewport = wp_viewporter_get_viewport(app->viewporter, o->sub_surface);
    if (app->alpha_mgr) o->sub_alpha = wp_alpha_modifier_v1_get_surface(app->alpha_mgr, o->sub_surface);
    struct wl_region* empty = wl_compositor_create_region(app->comp);
    wl_surface_set_input_region(o->sub_surface, empty);
    wl_region_destroy(empty);
    sub_set_alpha(app, o, alpha, true);
    return true;
}

static void vpp_drop_ring(App* app);
static bool vpp_init(App* app, bool wrap_buffers);

static void layer_configure(void* data, struct zwlr_layer_surface_v1* ls, uint32_t serial, uint32_t w, uint32_t h) {
    Output* o = data;
    App* app = o->app;
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    if (w == 0 || h == 0) return;
    bool first_cfg = !o->configured;
    bool resized = (int)w != o->lw || (int)h != o->lh;
    o->lw = (int)w;
    o->lh = (int)h;
    if (resized) o->region_dirty = true;
    if (first_cfg) o->configured_at = now_mono();
    o->configured = true;
    if (resized) o->vp_valid = false;
    hypr_sync_output_yuv(app, o);
    if (resized && app->path == OM_VD_PATH_VPP && app->vpp_ready && app->vid_w > 0 && app->vid_h > 0) {
        int ow = 0, oh = 0, tw = 0, th = 0;
        largest_output_px(app, &ow, &oh);
        om_vd_vpp_target_size(app->vid_w, app->vid_h, ow, oh, &tw, &th);
        if (tw != app->vpp_w || th != app->vpp_h) {
            vpp_drop_ring(app);
            vpp_init(app, true);
        }
    }
    show_current(app, o);
    if (o->sub_surface) sub_set_alpha(app, o, -1, true);
    if (first_cfg) {
        if (app->hypr_plugin) hypr_refresh(app);
        else update_visibility(app);
        app->house_wanted = true;
    }
    app->tick_wanted = true;  // a first frame may have waited for this output
}

static void output_destroy_surfaces(Output* o);
static bool buffer_still_shown(App* app, struct wl_buffer* buf);

static void layer_closed(void* data, struct zwlr_layer_surface_v1* ls) {
    Output* o = data;
    o->closed = true;
    output_destroy_surfaces(o);
    update_visibility(o->app);
    o->app->house_wanted = true;
    o->app->tick_wanted = true;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure,
    .closed = layer_closed,
};

static void fscale_preferred(void* data, struct wp_fractional_scale_v1* f, uint32_t scale) {
    Output* o = data;
    o->frac120 = scale;
}

static const struct wp_fractional_scale_v1_listener fscale_listener = { .preferred_scale = fscale_preferred };

static void output_create_surfaces(App* app, Output* o) {
    if (o->surface || o->closed || !app->surfaces_enabled || !app->layer_shell || !output_wanted(app, o)) return;
    hypr_sync_output_yuv(app, o);
    o->surface = wl_compositor_create_surface(app->comp);
    o->viewport = wp_viewporter_get_viewport(app->viewporter, o->surface);
    if (app->fscale_mgr) {
        o->fscale = wp_fractional_scale_manager_v1_get_fractional_scale(app->fscale_mgr, o->surface);
        wp_fractional_scale_v1_add_listener(o->fscale, &fscale_listener, o);
    }
    if (!app->preview && !app->screensaver) {  // a preview takes the carousel's clicks, a screensaver all input
        struct wl_region* empty = wl_compositor_create_region(app->comp);
        wl_surface_set_input_region(o->surface, empty);
        wl_region_destroy(empty);
    }
    o->layer = zwlr_layer_shell_v1_get_layer_surface(app->layer_shell, o->surface, o->wl_output, app->layer, app->ns);
    zwlr_layer_surface_v1_add_listener(o->layer, &layer_listener, o);
    if (app->preview && app->has_preview_rect) {
        // The box at x,y of the output, on top of the carousel.
        zwlr_layer_surface_v1_set_anchor(o->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
        zwlr_layer_surface_v1_set_margin(o->layer, app->preview_rect.y, 0, 0, app->preview_rect.x);
        zwlr_layer_surface_v1_set_size(o->layer, (uint32_t)app->preview_rect.w, (uint32_t)app->preview_rect.h);
    } else {
        zwlr_layer_surface_v1_set_anchor(o->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                                       ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_size(o->layer, 0, 0);
    }
    zwlr_layer_surface_v1_set_exclusive_zone(o->layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(o->layer, app->screensaver
                                                                   ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
                                                                   : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
    wl_surface_commit(o->surface);
    o->region_dirty = true;
}

static void output_destroy_surfaces(Output* o) {
    struct wl_buffer* prev_shown = o->shown;
    sub_destroy(o);
    om_fps_label_drop(&o->fps);
    o->fps.on = false;
    if (o->egl.win && o->app) om_vd_egl_win_destroy(&o->app->egl, &o->egl);
    if (o->frame_cb) wl_callback_destroy(o->frame_cb);
    o->frame_cb = NULL;
    if (o->fscale) wp_fractional_scale_v1_destroy(o->fscale);
    if (o->layer) zwlr_layer_surface_v1_destroy(o->layer);
    if (o->viewport) wp_viewport_destroy(o->viewport);
    if (o->surface) wl_surface_destroy(o->surface);
    o->fscale = NULL;
    o->layer = NULL;
    o->viewport = NULL;
    o->surface = NULL;
    o->configured = false;
    o->mapped = false;
    o->shown = NULL;
    o->video_shown = false;
    o->vp_valid = false;
    if (prev_shown && o->app) {
        App* app = o->app;
        for (int i = 0; i < app->n_orphans; i++) {
            if (app->orphans[i] == prev_shown && !buffer_still_shown(app, prev_shown)) {
                wl_buffer_destroy(prev_shown);
                app->orphans[i] = app->orphans[--app->n_orphans];
                break;
            }
        }
    }
}

static void out_geometry(void* d, struct wl_output* w, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sp,
                         const char* make, const char* model, int32_t tr) {}

static void out_mode(void* d, struct wl_output* w, uint32_t flags, int32_t mw, int32_t mh, int32_t refresh) {
    Output* o = d;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        o->mode_w = mw;
        o->mode_h = mh;
    }
}

static void out_done(void* d, struct wl_output* w) {
    Output* o = d;
    o->wl_done = true;
    output_create_surfaces(o->app, o);
    hypr_sync_output_yuv(o->app, o);
}

static void out_scale(void* d, struct wl_output* w, int32_t s) {
    ((Output*)d)->scale = s;
}

static void out_name(void* d, struct wl_output* w, const char* name) {
    Output* o = d;
    snprintf(o->name, sizeof(o->name), "%s", name);
    o->named = true;
    if (o->surface) hypr_sync_output_yuv(o->app, o);
}

static void out_desc(void* d, struct wl_output* w, const char* desc) {}

static const struct wl_output_listener output_listener = {
    .geometry = out_geometry,
    .mode = out_mode,
    .done = out_done,
    .scale = out_scale,
    .name = out_name,
    .description = out_desc,
};

static void dmabuf_format(void* d, struct zwp_linux_dmabuf_v1* z, uint32_t fmt) {
    App* app = d;
    if (!fmt_advertised(app, fmt) && app->n_fmods < MAX_FMODS) {
        app->fmods[app->n_fmods].fmt = fmt;
        app->fmods[app->n_fmods].mod = DRM_MOD_INVALID;
        app->n_fmods++;
    }
}

static void dmabuf_modifier(void* d, struct zwp_linux_dmabuf_v1* z, uint32_t fmt, uint32_t hi, uint32_t lo) {
    App* app = d;
    uint64_t mod = ((uint64_t)hi << 32) | lo;
    if (!fmod_advertised(app, fmt, mod) && app->n_fmods < MAX_FMODS) {
        app->fmods[app->n_fmods].fmt = fmt;
        app->fmods[app->n_fmods].mod = mod;
        app->n_fmods++;
    }
}

static const struct zwp_linux_dmabuf_v1_listener dmabuf_listener = {
    .format = dmabuf_format,
    .modifier = dmabuf_modifier,
};

// --preview: a left click on the box is the carousel's (printed on stdout).
static void ptr_enter(void* d, struct wl_pointer* p, uint32_t serial, struct wl_surface* s, wl_fixed_t x, wl_fixed_t y) {}
static void ptr_leave(void* d, struct wl_pointer* p, uint32_t serial, struct wl_surface* s) {}
static void ptr_motion(void* d, struct wl_pointer* p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void ptr_button(void* d, struct wl_pointer* p, uint32_t serial, uint32_t t, uint32_t button, uint32_t state) {
    App* app = d;
    if (app->preview && button == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_RELEASED) {
        fputs("click\n", stdout);
        fflush(stdout);
    }
}
static void ptr_axis(void* d, struct wl_pointer* p, uint32_t t, uint32_t axis, wl_fixed_t v) {}
static void ptr_frame(void* d, struct wl_pointer* p) {}
static void ptr_axis_source(void* d, struct wl_pointer* p, uint32_t src) {}
static void ptr_axis_stop(void* d, struct wl_pointer* p, uint32_t t, uint32_t axis) {}
static void ptr_axis_discrete(void* d, struct wl_pointer* p, uint32_t axis, int32_t v) {}

static const struct wl_pointer_listener pointer_listener = {
    .enter = ptr_enter,
    .leave = ptr_leave,
    .motion = ptr_motion,
    .button = ptr_button,
    .axis = ptr_axis,
    .frame = ptr_frame,
    .axis_source = ptr_axis_source,
    .axis_stop = ptr_axis_stop,
    .axis_discrete = ptr_axis_discrete,
};

static void seat_caps(void* d, struct wl_seat* seat, uint32_t caps) {
    App* app = d;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !app->pointer) {
        app->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(app->pointer, &pointer_listener, app);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && app->pointer) {
        wl_pointer_destroy(app->pointer);
        app->pointer = NULL;
    }
}

static void seat_name(void* d, struct wl_seat* seat, const char* name) {}

static const struct wl_seat_listener seat_listener = { .capabilities = seat_caps, .name = seat_name };

static void reg_global(void* data, struct wl_registry* reg, uint32_t name, const char* iface, uint32_t ver) {
    App* app = data;
#define BIND(ptr, ifc, v) ptr = wl_registry_bind(reg, name, &ifc, ver < (v) ? ver : (v))
    if (!strcmp(iface, wl_compositor_interface.name)) BIND(app->comp, wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_subcompositor_interface.name)) BIND(app->subcomp, wl_subcompositor_interface, 1);
    else if (!strcmp(iface, wl_shm_interface.name)) BIND(app->shm, wl_shm_interface, 1);
    else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name)) BIND(app->layer_shell, zwlr_layer_shell_v1_interface, 4);
    else if (!strcmp(iface, wp_viewporter_interface.name)) BIND(app->viewporter, wp_viewporter_interface, 1);
    else if (!strcmp(iface, wp_fractional_scale_manager_v1_interface.name))
        BIND(app->fscale_mgr, wp_fractional_scale_manager_v1_interface, 1);
    else if (!strcmp(iface, wp_alpha_modifier_v1_interface.name)) BIND(app->alpha_mgr, wp_alpha_modifier_v1_interface, 1);
    else if (!strcmp(iface, wp_single_pixel_buffer_manager_v1_interface.name))
        BIND(app->spb_mgr, wp_single_pixel_buffer_manager_v1_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name) && app->preview && !app->seat) {
        // Version 5 at most: no pointer events past axis_discrete.
        BIND(app->seat, wl_seat_interface, 5);
        wl_seat_add_listener(app->seat, &seat_listener, app);
    }
    else if (!strcmp(iface, zwp_linux_dmabuf_v1_interface.name) && ver >= 3) {
        // Version 3 still sends format+modifier events: no feedback table to map.
        app->dmabuf = wl_registry_bind(reg, name, &zwp_linux_dmabuf_v1_interface, 3);
        zwp_linux_dmabuf_v1_add_listener(app->dmabuf, &dmabuf_listener, app);
    } else if (!strcmp(iface, wl_output_interface.name)) {
        Output* o = calloc(1, sizeof(*o));
        if (!o) return;
        o->app = app;
        o->reg_name = name;
        o->scale = 1;
        o->visible_pct = -1;
        o->wl_done = ver < 2;
        o->wl_output = wl_registry_bind(reg, name, &wl_output_interface, ver < 4 ? ver : 4);
        wl_output_add_listener(o->wl_output, &output_listener, o);
        o->next = app->outputs;
        app->outputs = o;
    }
#undef BIND
}

static void reg_remove(void* data, struct wl_registry* reg, uint32_t name) {
    App* app = data;
    for (Output** pp = &app->outputs; *pp; pp = &(*pp)->next) {
        Output* o = *pp;
        if (o->reg_name != name) continue;
        output_destroy_surfaces(o);
        hypr_reset_output_yuv(app, o);
        if (wl_output_get_version(o->wl_output) >= 3) wl_output_release(o->wl_output);
        else wl_output_destroy(o->wl_output);
        *pp = o->next;
        td_steps_free(o);
        free(o);
        update_visibility(app);
        app->house_wanted = true;
        app->tick_wanted = true;
        return;
    }
}

static const struct wl_registry_listener reg_listener = { .global = reg_global, .global_remove = reg_remove };

// ------------------------------------------------------------------ Decoder

// ud: the App, whose AVFrame pool takes the struct back.
static void entry_drop_frame(OmVdCacheEntry* e, void* ud) {
    if (e->frame) {
        AVFrame* f = e->frame;
        frame_put((App*)ud, &f);
        e->frame = NULL;
    }
}

// Another output may still show a buffer one output let go of: a
// compositor that releases per surface must not free it under the other.
// One that is never released again is let go by the watchdog (housekeeping).
static bool buffer_still_shown(App* app, struct wl_buffer* buf) {
    if (buf == app->current_buf) return true;
    for (Output* o = app->outputs; o; o = o->next)
        if (o->shown == buf && o->surface) return true;
    return false;
}

static void buffer_release(void* data, struct wl_buffer* buf) {
    App* app = data;
    OmVdCacheEntry* e = om_vd_cache_find_buffer(&app->cache, buf);
    if (e) {
        if (!buffer_still_shown(app, buf)) {
            // Compositors (Hyprland) send wl_buffer.release on CPU commit
            // before the GPU 3D ring finishes sampling the outgoing NV12
            // surface. Retired frames stay two releases deep, so the VAAPI
            // decoder (e.g. Intel i965 VDBOX) never overwrites a surface
            // still in flight, even when two releases arrive in one dispatch.
            if (e->frame) {
                AVFrame* f = e->frame;
                e->frame = NULL;
                AVFrame* old = om_vd_retire_push(&app->retiring, f);
                frame_put(app, &old);
            }
            e->busy = false;
            if (!app->pending || app->stalled) app->tick_wanted = true;  // backpressure may have cleared
        }
        return;
    }
    for (int i = 0; i < VPP_RING; i++) {
        if (app->vpp_buf[i] == buf && !buffer_still_shown(app, buf)) {
            app->vpp_busy[i] = false;
            if (app->stalled) app->tick_wanted = true;
        }
    }
    for (int i = 0; i < OM_VD_SHM_SLOTS; i++) {
        if (app->shm_ring.buf[i] == buf) {
            om_vd_shm_ring_release(&app->shm_ring, buf);
            if (app->stalled) app->tick_wanted = true;
        }
    }
    for (int i = 0; i < app->n_orphans; i++) {
        if (app->orphans[i] == buf) {
            if (!buffer_still_shown(app, buf)) {
                wl_buffer_destroy(buf);
                app->orphans[i] = app->orphans[--app->n_orphans];
            }
            return;
        }
    }
}

static int pool_codec(enum AVCodecID id) {
    return id == AV_CODEC_ID_H264 ? OM_VD_CODEC_H264
           : id == AV_CODEC_ID_HEVC ? OM_VD_CODEC_HEVC
           : id == AV_CODEC_ID_VP9 ? OM_VD_CODEC_VP9
           : id == AV_CODEC_ID_AV1 ? OM_VD_CODEC_AV1
           : OM_VD_CODEC_OTHER;
}

static enum AVPixelFormat get_format(AVCodecContext* ctx, const enum AVPixelFormat* fmts) {
    App* app = ctx->opaque;
    for (const enum AVPixelFormat* p = fmts; *p != AV_PIX_FMT_NONE; p++) {
        if (*p != AV_PIX_FMT_VAAPI) continue;
        // The decoder has parsed the sequence header by now: its level and
        // reference count are the stream's own. VideoProc copies each frame
        // out at once, so it needs one spare surface, not the compositor's.
        int level = ctx->level > 0 ? ctx->level : app->level;
        int extra = app->path == OM_VD_PATH_VPP ? 1 : app->extra_surfaces;
        app->pool_for_vpp = app->path == OM_VD_PATH_VPP;
        int codec = pool_codec(ctx->codec_id);
        int want = app->slim_pool_failed ? 0
                   : om_vd_pool_size(codec, level, ctx->refs, ctx->has_b_frames, ctx->coded_width,
                                     ctx->coded_height, extra);
        if (want > 0 && !getenv("OMARCHY_AMBIENT_VDIRECT_NO_OVERLAP_POOL"))
            want = om_vd_pool_overlap(want, codec, ctx->refs, ctx->has_b_frames, extra);
        app->slim_pool_used = false;
        AVBufferRef* fr = NULL;
        if (avcodec_get_hw_frames_parameters(ctx, ctx->hw_device_ctx, AV_PIX_FMT_VAAPI, &fr) >= 0) {
            AVHWFramesContext* fc = (AVHWFramesContext*)fr->data;
            if (want > 0 && (fc->initial_pool_size == 0 || fc->initial_pool_size > want)) {
                fc->initial_pool_size = want;
                app->slim_pool_used = true;
            } else if (fc->initial_pool_size > 0) {
                fc->initial_pool_size += app->extra_surfaces;
            }
            app->pool_size = fc->initial_pool_size;
            if (av_hwframe_ctx_init(fr) >= 0) {
                av_buffer_unref(&ctx->hw_frames_ctx);
                ctx->hw_frames_ctx = fr;
                return AV_PIX_FMT_VAAPI;
            }
            av_buffer_unref(&fr);
            app->slim_pool_used = false;
        }
        ctx->extra_hw_frames = app->extra_surfaces;
        return AV_PIX_FMT_VAAPI;
    }
    return AV_PIX_FMT_NONE;  // no software decode in this engine
}

static bool read_hex_file(const char* path, unsigned* out) {
    FILE* f = fopen(path, "re");
    if (!f) return false;
    bool ok = fscanf(f, "%x", out) == 1;
    fclose(f);
    return ok;
}

// On Intel Gen6-Gen7.5 libva would try iHD first and keep iHD_drv_video.so
// and libstdc++ mapped (some 1.7 MB of PSS) before settling on i965: name
// i965 up front when it is installed and nobody chose a driver.
static void prefer_i965_for(const char* node) {
    const char* set = getenv("LIBVA_DRIVER_NAME");
    if ((set && *set) || access("/usr/lib/dri/i965_drv_video.so", R_OK) != 0) return;
    const char* base = strrchr(node, '/');
    base = base ? base + 1 : node;
    if (strncmp(base, "renderD", 7) != 0) return;
    char p[128];
    unsigned vendor = 0, device = 0;
    snprintf(p, sizeof(p), "/sys/class/drm/%s/device/vendor", base);
    if (!read_hex_file(p, &vendor)) return;
    snprintf(p, sizeof(p), "/sys/class/drm/%s/device/device", base);
    if (!read_hex_file(p, &device)) return;
    if (om_vd_intel_prefers_i965(vendor, device)) setenv("LIBVA_DRIVER_NAME", "i965", 0);
}

// The retire ring's depth for the driver just opened (vendor string or
// LIBVA_DRIVER_NAME), or OMARCHY_AMBIENT_VDIRECT_RETIRE_SLOTS; the NV12
// surface margin follows it. Taken only while no frame is retiring.
static void retire_for_driver(App* app, const char* vendor) {
    int a = om_vd_retire_slots_for(getenv("LIBVA_DRIVER_NAME"));
    int b = om_vd_retire_slots_for(vendor);
    int slots = a < b ? a : b, v = 0;
    const char* forced = getenv("OMARCHY_AMBIENT_VDIRECT_RETIRE_SLOTS");
    if (forced && parse_int(forced, &v) && v >= 1 && v <= OM_VD_RETIRE_SLOTS) slots = v;
    if (om_vd_retire_set_cap(&app->retiring, slots)) app->extra_surfaces = app->extra_base + slots;
}

static bool render_node_is_nvidia(const char* node) {
    const char* base = strrchr(node, '/');
    base = base ? base + 1 : node;
    if (strncmp(base, "renderD", 7) != 0) return false;
    char p[128];
    unsigned vendor = 0;
    snprintf(p, sizeof(p), "/sys/class/drm/%s/device/vendor", base);
    return read_hex_file(p, &vendor) && om_vd_vendor_is_nvidia(vendor);
}

static bool open_hw_device_once(App* app) {
    const char* forced = getenv("OMARCHY_AMBIENT_VAAPI_DEVICE");
    const bool allow_nv = getenv("OMARCHY_AMBIENT_ALLOW_NVIDIA_VAAPI") != NULL;
    char node[64];
    for (int i = forced && *forced ? -1 : 0; i < 8; i++) {
        if (i < 0) snprintf(node, sizeof(node), "%s", forced);
        else snprintf(node, sizeof(node), "/dev/dri/renderD%d", 128 + i);
        if (access(node, R_OK | W_OK) != 0) {
            if (i < 0) return false;
            continue;
        }
        // Reject NVIDIA render nodes via sysfs BEFORE av_hwdevice_ctx_create()
        // so nvidia_drv_video.so never initializes CUDA or blocks in vaTerminate.
        if (!allow_nv && render_node_is_nvidia(node)) {
            if (i < 0) return false;
            continue;
        }
        // On hybrid laptops, clear pinned LIBVA_DRIVER_NAME=nvidia before
        // opening an Intel/AMD iGPU render node.
        const char* drv = getenv("LIBVA_DRIVER_NAME");
        if (!allow_nv && drv && strcasecmp(drv, "nvidia") == 0) {
            unsetenv("LIBVA_DRIVER_NAME");
        }
        prefer_i965_for(node);
        if (av_hwdevice_ctx_create(&app->hw_dev, AV_HWDEVICE_TYPE_VAAPI, node, NULL, 0) >= 0) {
            AVHWDeviceContext* dc = (AVHWDeviceContext*)app->hw_dev->data;
            VADisplay va = ((AVVAAPIDeviceContext*)dc->hwctx)->display;
            const char* vend = va ? vaQueryVendorString(va) : NULL;
            if (vend && !allow_nv &&
                (strstr(vend, "NVIDIA") || strstr(vend, "nvidia") || strstr(vend, "NVDEC"))) {
                av_buffer_unref(&app->hw_dev);
                if (i < 0) return false;
                continue;
            }
            app->va = va;
            snprintf(app->va_node, sizeof(app->va_node), "%s", node);
            retire_for_driver(app, vend);
            return true;
        }
        if (i < 0) return false;
    }
    return false;
}

// Every render node, then once more through libva-v4l2-request (stateless
// V4L2 decoders such as Apple's on Asahi, Rockchip's or Allwinner's, whose
// DRM driver has no VAAPI driver of its own) when it is installed and nobody
// chose a driver.
static bool open_hw_device(App* app) {
    if (open_hw_device_once(app)) return true;
    const char* set = getenv("LIBVA_DRIVER_NAME");
    if ((set && *set) || access("/usr/lib/dri/v4l2_request_drv_video.so", R_OK) != 0) return false;
    setenv("LIBVA_DRIVER_NAME", "v4l2_request", 1);
    if (open_hw_device_once(app)) return true;
    unsetenv("LIBVA_DRIVER_NAME");  // the fallback engine picks its own
    return false;
}

// Whether the driver can encode H.264 at all: a decode-only driver (i965 on
// some parts, v4l2_request, Asahi) would only fail an h264_vaapi transcode
// after forking ffmpeg for it.
static bool va_can_encode_h264(App* app) {
    if (!app->va) return false;
    int max = vaMaxNumEntrypoints(app->va);
    if (max <= 0) return false;
    VAEntrypoint* eps = calloc((size_t)max, sizeof(*eps));
    if (!eps) return false;
    static const VAProfile profiles[] = { VAProfileH264High, VAProfileH264Main, VAProfileH264ConstrainedBaseline };
    bool ok = false;
    for (size_t p = 0; p < sizeof(profiles) / sizeof(profiles[0]) && !ok; p++) {
        int n = 0;
        if (vaQueryConfigEntrypoints(app->va, profiles[p], eps, &n) != VA_STATUS_SUCCESS) continue;
        for (int i = 0; i < n; i++) ok |= eps[i] == VAEntrypointEncSlice || eps[i] == VAEntrypointEncSliceLP;
    }
    free(eps);
    return ok;
}

// What VAAPI may decode (Paths A-C).
static bool codec_hw_supported(enum AVCodecID id) {
    return id == AV_CODEC_ID_H264 || id == AV_CODEC_ID_HEVC || id == AV_CODEC_ID_VP9 || id == AV_CODEC_ID_AV1;
}

// What the slim FFmpeg decodes in software (Path D). AV1 requires libdav1d
// explicitly because FFmpeg's built-in "av1" decoder is hwaccel-only.
static bool codec_sw_supported(enum AVCodecID id) {
    if (id == AV_CODEC_ID_AV1) return avcodec_find_decoder_by_name("libdav1d") != NULL;
    if (id != AV_CODEC_ID_H264 && id != AV_CODEC_ID_HEVC && id != AV_CODEC_ID_VP9 && id != AV_CODEC_ID_VP8 &&
        id != AV_CODEC_ID_GIF && id != AV_CODEC_ID_APNG && id != AV_CODEC_ID_MJPEG)
        return false;
    return avcodec_find_decoder(id) != NULL;
}

static bool codec_supported(enum AVCodecID id) {
    return codec_hw_supported(id) || codec_sw_supported(id);
}

// What the container header said is enough to decode: no probing pass.
static bool header_complete(const AVFormatContext* fmt) {
    int vs = av_find_best_stream((AVFormatContext*)fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (vs < 0) return false;
    const AVCodecParameters* par = fmt->streams[vs]->codecpar;
    return par->codec_id != AV_CODEC_ID_NONE && par->width > 0 && par->height > 0 && par->extradata &&
           par->extradata_size > 0;
}

// Opens the container (and reports an audio stream for the mute rule). MP4
// and Matroska headers carry the codec, size and parameter sets, so the
// stream-info pass (which decodes frames in software to learn them) runs
// only when they are missing, and then on a short leash.
static const char* media_inspect(App* app, bool* has_audio);

// A container media_prepare opened and probed already (app->fmt set by
// media_swap) is taken as it is: the file is not opened twice for a load.
static const char* media_open(App* app, bool* has_audio) {
    if (!app->fmt) {
        const char* open_path = app->play_path[0] ? app->play_path : app->video_path;
        AVDictionary* opts = NULL;
        av_dict_set(&opts, "protocol_whitelist", "file", 0);
        int rc = avformat_open_input(&app->fmt, open_path, NULL, &opts);
        av_dict_free(&opts);
        if (rc < 0) return "cannot open media";
        if (!header_complete(app->fmt)) {
            app->fmt->probesize = 256 * 1024;
            app->fmt->max_analyze_duration = 500000;
            if (avformat_find_stream_info(app->fmt, NULL) < 0) {
                avformat_close_input(&app->fmt);
                return "cannot read stream info";
            }
        }
    }
    const char* err = media_inspect(app, has_audio);
    if (err) avformat_close_input(&app->fmt);  // never adopted later as if it were good
    return err;
}

static const char* media_inspect(App* app, bool* has_audio) {
    app->vs = av_find_best_stream(app->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (app->vs < 0) return "no video stream";
    if (has_audio) *has_audio = av_find_best_stream(app->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0) >= 0;
    AVStream* st = app->fmt->streams[app->vs];
    AVCodecParameters* par = st->codecpar;
    if (!codec_supported(par->codec_id)) return "codec without a decoder here (VAAPI or software)";
    app->codec_id = par->codec_id;
    app->pq = om_vd_is_pq_trc((int)par->color_trc);
    app->level = par->level;
    app->vid_w = par->width;
    app->vid_h = par->height;
    app_update_yuv_hint(app, par->color_space, par->color_range, par->width, par->height);
    app->tb = st->time_base;
    if (app->tb.num <= 0 || app->tb.den <= 0) return "no time base";
    AVRational fr = st->avg_frame_rate.num ? st->avg_frame_rate : st->r_frame_rate;
    app->vid_fps = fr.num && fr.den ? av_q2d(fr) : 30.0;
    if (app->vid_fps <= 0 || app->vid_fps > 240) app->vid_fps = 30.0;
    app->start_time = st->start_time != AV_NOPTS_VALUE ? (double)st->start_time * av_q2d(st->time_base) : 0.0;
    app->duration = app->fmt->duration > 0 ? (double)app->fmt->duration / AV_TIME_BASE : 0.0;
    // An intro plays once: nothing of it is kept for loops.
    app->pc_eligible = om_vd_pkt_cache_eligible_cap(app->loop && !app->in_intro,
                                                    app->fmt->pb ? avio_size(app->fmt->pb) : -1, app->pc_budget);
    return NULL;
}

// A GIF by its first bytes. It plays natively (Path D) when the FFmpeg this
// engine links has the GIF demuxer and decoder; otherwise from a cached
// H.264 transcode, as before.
static bool gif_native(void) {
    return av_find_input_format("gif") && avcodec_find_decoder(AV_CODEC_ID_GIF);
}

static bool path_is_gif(const char* path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    unsigned char head[6];
    ssize_t n = read(fd, head, sizeof(head));
    close(fd);
    return n == (ssize_t)sizeof(head) && om_vd_is_gif_magic(head, sizeof(head));
}

// ------------------------------------------------------------------ Packet cache

static void pc_free(App* app) {
    for (int i = 0; i < app->pc_n; i++) av_packet_free(&app->pc[i]);
    free(app->pc);
    app->pc = NULL;
    app->pc_n = app->pc_cap = app->pc_pos = 0;
    app->pc_bytes = 0;
    app->pc_recording = app->pc_complete = app->pc_replaying = false;
}

// Gives up on the cache for this file (over budget, out of memory, a read
// error mid-pass): loops seek and read the file as before.
static void pc_abandon(App* app) {
    pc_free(app);
    app->pc_eligible = false;
}

// Keeps a copy of a demuxed video packet of the pass being recorded. A copy,
// not a reference: a Matroska lace's packet would otherwise pin the whole
// block it came from, past what the budget counts.
static void pc_keep(App* app, const AVPacket* pkt) {
    if (!app->pc_recording) return;
    size_t add = (size_t)pkt->size + AV_INPUT_BUFFER_PADDING_SIZE + sizeof(AVPacket) + sizeof(AVPacket*) + 64;
    for (int i = 0; i < pkt->side_data_elems; i++) add += pkt->side_data[i].size + sizeof(AVPacketSideData);
    if (!om_vd_pkt_cache_fits(app->pc_bytes, add, app->pc_budget)) {
        pc_abandon(app);
        return;
    }
    if (app->pc_n == app->pc_cap) {
        int cap = app->pc_cap ? app->pc_cap * 2 : 256;
        AVPacket** grown = realloc(app->pc, (size_t)cap * sizeof(*grown));
        if (!grown) {
            pc_abandon(app);
            return;
        }
        app->pc = grown;
        app->pc_cap = cap;
    }
    AVPacket* c = av_packet_alloc();
    if (!c || av_new_packet(c, pkt->size) < 0 || av_packet_copy_props(c, pkt) < 0) {
        av_packet_free(&c);
        pc_abandon(app);
        return;
    }
    if (pkt->size > 0) memcpy(c->data, pkt->data, (size_t)pkt->size);
    app->pc[app->pc_n++] = c;
    app->pc_bytes += add;
}

// Starts keeping the packets of the pass that begins now (at the file's
// first packet).
static void pc_start(App* app) {
    pc_free(app);
    app->pc_recording = app->pc_eligible;
}

static void retire_drain(App* app) {
    for (AVFrame* f = om_vd_retire_pop(&app->retiring); f; f = om_vd_retire_pop(&app->retiring)) frame_put(app, &f);
}

static void decoder_close(App* app) {
    frame_put(app, &app->pending);
    retire_drain(app);
    pc_free(app);
    frame_put(app, &app->last_frame);
    for (int i = 0; i < app->cache.count; i++) entry_drop_frame(&app->cache.e[i], app);
    if (app->dec) avcodec_free_context(&app->dec);
    if (app->pkt) av_packet_free(&app->pkt);
    if (app->fmt) avformat_close_input(&app->fmt);
}

// The container stays open from the start (main opened it to decide between
// the engines); it is opened again only after an unload closed it.
static const char* decoder_open(App* app, double seek_raw) {
    if (!app->fmt) {
        const char* err = media_open(app, NULL);
        if (err) return err;
    }
    if (!app->sw_decode && !app->hw_dev && !open_hw_device(app)) return "no usable VAAPI render node";
    if (app->sw_decode && !codec_sw_supported(app->codec_id)) return "no software decoder for this codec";
    const AVCodec* codec = NULL;
    if (app->codec_id == AV_CODEC_ID_AV1) {
        // FFmpeg registers libdav1d ahead of the built-in "av1" decoder, and
        // libdav1d has no VAAPI hwaccel hooks: select by name so HW and SW
        // paths never shadow each other.
        codec = avcodec_find_decoder_by_name(app->sw_decode ? "libdav1d" : "av1");
    } else {
        codec = avcodec_find_decoder(app->codec_id);
    }
    if (!codec) return "no decoder";
    app->dec = avcodec_alloc_context3(codec);
    if (!app->dec) return "out of memory";
    avcodec_parameters_to_context(app->dec, app->fmt->streams[app->vs]->codecpar);
    app->dec->opaque = app;
    app->dec->pkt_timebase = app->tb;
    if (app->sw_decode) {
        // Path D: keep memory lean. Above 1080p, FF_THREAD_FRAME multiplies
        // a 16-ref 4K DPB (+16 MiB per extra thread); slice threading adds
        // zero extra picture buffers. At <=1080p, two threads keep 30/60fps
        // comfortable with half the frame-thread RAM.
        int thr = om_vd_sw_threads(sysconf(_SC_NPROCESSORS_ONLN));
        if (app->codec_id == AV_CODEC_ID_AV1) {
            app->dec->thread_count = thr > 2 ? 2 : thr;
            av_opt_set(app->dec->priv_data, "max_frame_delay", "1", 0);
        } else if ((int64_t)app->vid_w * app->vid_h > 1920LL * 1080LL) {
            app->dec->thread_count = thr;
            app->dec->thread_type = FF_THREAD_SLICE;
        } else {
            app->dec->thread_count = thr > 2 ? 2 : thr;
            app->dec->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
        }
        app->pool_size = 0;
        app->slim_pool_used = false;
        app->pool_for_vpp = false;
    } else {
        app->dec->hw_device_ctx = av_buffer_ref(app->hw_dev);
        app->dec->get_format = get_format;
        app->dec->thread_count = 1;
    }
    if (avcodec_open2(app->dec, codec, NULL) < 0) return "cannot open decoder";
    app->pkt = av_packet_alloc();
    if (!app->pkt) return "out of memory";
    app->demux_eof = false;
    app->draining = false;
    app->skip_until_raw = -1;
    pc_free(app);
    if (seek_raw > 0) {
        int64_t ts = (int64_t)(seek_raw / av_q2d(app->tb));
        if (av_seek_frame(app->fmt, app->vs, ts, AVSEEK_FLAG_BACKWARD) >= 0) app->skip_until_raw = seek_raw;
    } else {
        pc_start(app);  // the first pass starts at the first packet: keep it for the loops
    }
    app->unloaded = false;
    return NULL;
}

// ------------------------------------------------------------------ Tile maps (content damage)

extern char** environ;

// Where the tile map of `path` is kept: beside the video cache, named for the
// file's real path, size and first and last 16 KiB. Not its modification
// time: the video cache touches the copies it plays, to keep them.
static bool td_map_path(const char* path, char* out, size_t out_sz) {
    char dir[PATH_MAX], real[PATH_MAX];
    struct stat st;
    if (!om_video_cache_dir(dir, sizeof(dir)) || !realpath(path, real)) return false;
    int fd = open(real, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
    uint64_t h = om_td_fnv(1469598103934665603ull, real, strlen(real));
    int64_t size = (int64_t)st.st_size;
    h = om_td_fnv(h, &size, sizeof(size));
    uint8_t buf[16 * 1024];
    for (int part = 0; ok && part < 2; part++) {
        off_t at = part == 0 ? 0 : (st.st_size > (off_t)sizeof(buf) ? st.st_size - (off_t)sizeof(buf) : 0);
        ssize_t n = pread(fd, buf, sizeof(buf), at);
        ok = n >= 0;
        if (ok) h = om_td_fnv(h, buf, (size_t)n);
    }
    close(fd);
    return ok && snprintf(out, out_sz, "%s/tiles-%016" PRIx64 ".bin", dir, h) < (int)out_sz;
}

// Whether tile (i, j) differs between two frames of the same format and size.
static bool td_tile_differs(const AVFrame* a, const AVFrame* b, const AVPixFmtDescriptor* d, const int* ls, int np,
                            int x0, int y0, int x1, int y1) {
    for (int p = 0; p < np; p++) {
        bool chroma = (p == 1 || p == 2) && !(d->flags & AV_PIX_FMT_FLAG_RGB);
        int sx = chroma ? d->log2_chroma_w : 0, sy = chroma ? d->log2_chroma_h : 0;
        int pw = AV_CEIL_RSHIFT(a->width, sx);
        if (pw <= 0 || ls[p] <= 0) continue;
        int px0 = x0 >> sx, px1 = AV_CEIL_RSHIFT(x1, sx), py0 = y0 >> sy, py1 = AV_CEIL_RSHIFT(y1, sy);
        size_t b0 = (size_t)px0 * (size_t)ls[p] / (size_t)pw;
        size_t b1 = ((size_t)px1 * (size_t)ls[p] + (size_t)pw - 1) / (size_t)pw;
        if (b1 > (size_t)ls[p]) b1 = (size_t)ls[p];
        if (b1 <= b0) continue;
        for (int y = py0; y < py1; y++) {
            const uint8_t* ra = a->data[p] + (ptrdiff_t)y * a->linesize[p] + b0;
            const uint8_t* rb = b->data[p] + (ptrdiff_t)y * b->linesize[p] + b0;
            if (memcmp(ra, rb, b1 - b0)) return true;
        }
    }
    return false;
}

static void td_diff(const OmTd* t, const AVFrame* a, const AVFrame* b, const AVPixFmtDescriptor* d, const int* ls, int np,
                    uint8_t* out) {
    memset(out, 0, om_td_frame_bytes(t->tx, t->ty));
    for (int j = 0; j < t->ty; j++) {
        for (int i = 0; i < t->tx; i++) {
            int x0 = i * t->tile, y0 = j * t->tile;
            int x1 = x0 + t->tile > t->w ? t->w : x0 + t->tile, y1 = y0 + t->tile > t->h ? t->h : y0 + t->tile;
            if (td_tile_differs(a, b, d, ls, np, x0, y0, x1, y1)) om_td_set(out, j * t->tx + i);
        }
    }
}

static bool td_write(const OmTd* t, const char* out_path) {
    char tmp[PATH_MAX];
    if (om_transcode_temp_part(out_path, "", tmp, sizeof(tmp)) != 0) return false;
    FILE* fp = fopen(tmp, "wb");
    if (!fp) {
        unlink(tmp);
        return false;
    }
    int32_t hdr[6] = { t->w, t->h, t->tile, t->tx, t->ty, t->n };
    size_t fb = om_td_frame_bytes(t->tx, t->ty);
    uint64_t sum = om_td_fnv(1469598103934665603ull, hdr, sizeof(hdr));
    sum = om_td_fnv(sum, t->pts, sizeof(double) * (size_t)t->n);
    sum = om_td_fnv(sum, t->bits, fb * (size_t)t->n);
    bool ok = fwrite(OM_TD_MAGIC, 1, OM_TD_MAGIC_LEN, fp) == OM_TD_MAGIC_LEN && fwrite(hdr, sizeof(hdr), 1, fp) == 1 &&
              fwrite(t->pts, sizeof(double), (size_t)t->n, fp) == (size_t)t->n &&
              fwrite(t->bits, fb, (size_t)t->n, fp) == (size_t)t->n && fwrite(&sum, sizeof(sum), 1, fp) == 1;
    ok = (fclose(fp) == 0) && ok;
    if (!ok || rename(tmp, out_path) != 0) {
        unlink(tmp);
        return false;
    }
    return true;
}

static bool td_read(OmTd* t, const char* path) {
    memset(t, 0, sizeof(*t));
    FILE* fp = fopen(path, "rb");
    if (!fp) return false;
    char magic[OM_TD_MAGIC_LEN];
    int32_t hdr[6];
    bool ok = fread(magic, 1, sizeof(magic), fp) == sizeof(magic) && !memcmp(magic, OM_TD_MAGIC, OM_TD_MAGIC_LEN) &&
              fread(hdr, sizeof(hdr), 1, fp) == 1;
    if (ok) {
        t->w = hdr[0], t->h = hdr[1], t->tile = hdr[2], t->tx = hdr[3], t->ty = hdr[4], t->n = hdr[5];
        ok = t->w > 0 && t->h > 0 && t->tile == OM_TD_TILE && t->tx == (t->w + t->tile - 1) / t->tile &&
             t->ty == (t->h + t->tile - 1) / t->tile && t->tx * t->ty <= OM_TD_MAX_TILES && t->n >= 2 &&
             t->n <= OM_TD_MAX_FRAMES;
    }
    size_t fb = ok ? om_td_frame_bytes(t->tx, t->ty) : 0;
    if (ok) {
        t->pts = malloc(sizeof(double) * (size_t)t->n);
        t->bits = malloc(fb * (size_t)t->n);
        uint64_t sum = 0, want;
        ok = t->pts && t->bits && fread(t->pts, sizeof(double), (size_t)t->n, fp) == (size_t)t->n &&
             fread(t->bits, fb, (size_t)t->n, fp) == (size_t)t->n && fread(&want, sizeof(want), 1, fp) == 1 &&
             fgetc(fp) == EOF;
        if (ok) {
            sum = om_td_fnv(1469598103934665603ull, hdr, sizeof(hdr));
            sum = om_td_fnv(sum, t->pts, sizeof(double) * (size_t)t->n);
            sum = om_td_fnv(sum, t->bits, fb * (size_t)t->n);
            ok = sum == want;
        }
        for (int k = 1; ok && k < t->n; k++) ok = t->pts[k] > t->pts[k - 1];
    }
    fclose(fp);
    if (!ok) om_td_free(t);
    return ok;
}

// --analyze-tiles VIDEO MAP: the child that maps a file, at idle priority.
// Decodes in software, two threads, and compares each frame with the one
// before it tile by tile, byte for byte.
static int analyze_tiles(const char* in, const char* out_path) {
    prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0);
    if (getppid() == 1) return 1;
    setpriority(PRIO_PROCESS, 0, 19);
    struct sched_param sp = { 0 };
    sched_setscheduler(0, SCHED_IDLE, &sp);
    syscall(SYS_ioprio_set, 1 /* IOPRIO_WHO_PROCESS */, 0, 3 << 13 /* IOPRIO_CLASS_IDLE */);
    av_log_set_level(AV_LOG_QUIET);

    AVFormatContext* fmt = NULL;
    AVCodecContext* dec = NULL;
    AVPacket* pkt = av_packet_alloc();
    AVFrame *cur = av_frame_alloc(), *prev = av_frame_alloc(), *first = av_frame_alloc();
    OmTd t = { 0 };
    int cap = 0, rc = 1;
    const AVPixFmtDescriptor* desc = NULL;
    int ls[4] = { 0 }, np = 0;
    AVDictionary* opts = NULL;
    av_dict_set(&opts, "protocol_whitelist", "file", 0);
    if (!pkt || !cur || !prev || !first || avformat_open_input(&fmt, in, NULL, &opts) < 0) goto done;
    if (avformat_find_stream_info(fmt, NULL) < 0) goto done;
    int vs = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (vs < 0) goto done;
    const AVCodec* codec = avcodec_find_decoder(fmt->streams[vs]->codecpar->codec_id);
    if (!codec || !(dec = avcodec_alloc_context3(codec))) goto done;
    if (avcodec_parameters_to_context(dec, fmt->streams[vs]->codecpar) < 0) goto done;
    // Two decoder threads, still at idle priority: the same frames (H.264 and
    // the rest decode bit-exactly at any thread count), and the map is ready a
    // third sooner (60 s of 1440p: 11.8 s instead of 17.7 s on a 2015 i5), so
    // tile damage starts that much earlier. More threads add next to nothing.
    dec->thread_count = 2;
    if (avcodec_open2(dec, codec, NULL) < 0) goto done;
    AVRational tb = fmt->streams[vs]->time_base;
    bool eof = false;
    for (;;) {
        int r = avcodec_receive_frame(dec, cur);
        if (r == AVERROR(EAGAIN)) {
            if (eof) break;
            r = av_read_frame(fmt, pkt);
            if (r < 0) {
                eof = true;
                avcodec_send_packet(dec, NULL);
            } else {
                if (pkt->stream_index == vs && avcodec_send_packet(dec, pkt) < 0 && pkt->size > 0) {
                    av_packet_unref(pkt);
                    goto done;
                }
                av_packet_unref(pkt);
            }
            continue;
        }
        if (r == AVERROR_EOF) break;
        if (r < 0 || (cur->flags & AV_FRAME_FLAG_CORRUPT) || cur->decode_error_flags) goto done;
        if (t.n == 0) {
            desc = av_pix_fmt_desc_get((enum AVPixelFormat)cur->format);
            if (!desc || (desc->flags & (AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM)))
                goto done;
            if (av_image_fill_linesizes(ls, (enum AVPixelFormat)cur->format, cur->width) < 0) goto done;
            np = av_pix_fmt_count_planes((enum AVPixelFormat)cur->format);
            t.w = cur->width, t.h = cur->height, t.tile = OM_TD_TILE;
            t.tx = (t.w + t.tile - 1) / t.tile, t.ty = (t.h + t.tile - 1) / t.tile;
            if (t.tx * t.ty > OM_TD_MAX_TILES) goto done;
        } else if (cur->width != t.w || cur->height != t.h || cur->format != first->format) {
            goto done;  // a stream that changes size or format is damaged in full
        }
        if (t.n >= OM_TD_MAX_FRAMES) goto done;
        if (t.n == cap) {
            cap = cap ? cap * 2 : 256;
            double* np2 = realloc(t.pts, sizeof(double) * (size_t)cap);
            if (!np2) goto done;
            t.pts = np2;
            uint8_t* nb = realloc(t.bits, om_td_frame_bytes(t.tx, t.ty) * (size_t)cap);
            if (!nb) goto done;
            t.bits = nb;
        }
        int64_t ts = cur->best_effort_timestamp != AV_NOPTS_VALUE ? cur->best_effort_timestamp : cur->pts;
        if (ts == AV_NOPTS_VALUE) goto done;
        t.pts[t.n] = (double)ts * av_q2d(tb);
        if (t.n > 0 && t.pts[t.n] <= t.pts[t.n - 1]) goto done;
        uint8_t* bits = t.bits + om_td_frame_bytes(t.tx, t.ty) * (size_t)t.n;
        if (t.n == 0) {
            memset(bits, 0, om_td_frame_bytes(t.tx, t.ty));  // filled in at the end, against the last frame
            av_frame_move_ref(first, cur);
        } else {
            td_diff(&t, t.n == 1 ? first : prev, cur, desc, ls, np, bits);
            if (t.n > 1) av_frame_unref(prev);
            av_frame_move_ref(prev, cur);
        }
        t.n++;
    }
    if (t.n < 2) goto done;
    td_diff(&t, prev, first, desc, ls, np, t.bits);
    rc = td_write(&t, out_path) ? 0 : 1;
done:
    av_dict_free(&opts);
    av_frame_free(&cur);
    av_frame_free(&prev);
    av_frame_free(&first);
    av_packet_free(&pkt);
    avcodec_free_context(&dec);
    avformat_close_input(&fmt);
    om_td_free(&t);
    return rc;
}

static void td_reset(App* app) {
    if (app->td_pid > 0) {
        kill(app->td_pid, SIGKILL);
        while (waitpid(app->td_pid, NULL, 0) < 0 && errno == EINTR) {
        }
    }
    app->td_pid = 0;
    app->td_tried = false;
    app->td_path[0] = '\0';
    om_td_free(&app->td);
    for (Output* o = app->outputs; o; o = o->next) {
        o->td_shown = 0;
        td_steps_free(o);
    }
}

// Loads the tile map of the file being played, or has a child make it once.
// Only a loop is worth it: a pass shown once is over before the map is.
static void td_poll(App* app) {
    if (app->td_off || !app->loop || app->once || app->in_intro || !app->first_frame_shown ||
        app->path == OM_VD_PATH_EGL || app->path == OM_VD_PATH_SHM)
        return;
    const char* path = app->play_path[0] ? app->play_path : app->video_path;
    if (strcmp(app->td_path, path) != 0) {
        td_reset(app);
        snprintf(app->td_path, sizeof(app->td_path), "%s", path);
    }
    if (app->td.n > 0) return;
    char map[PATH_MAX];
    if (app->td_pid > 0) {
        int st;
        pid_t r = waitpid(app->td_pid, &st, WNOHANG);
        if (r == 0 || (r < 0 && errno == EINTR)) return;
        app->td_pid = 0;
        if (td_map_path(path, map, sizeof(map)) && td_read(&app->td, map) &&
            (app->td.w != app->vid_w || app->td.h != app->vid_h))
            om_td_free(&app->td);
        return;
    }
    if (app->td_tried) return;
    app->td_tried = true;
    if (!td_map_path(path, map, sizeof(map))) return;
    if (td_read(&app->td, map)) {
        if (app->td.w != app->vid_w || app->td.h != app->vid_h) om_td_free(&app->td);
        return;
    }
    char dir[PATH_MAX];
    if (!om_video_cache_dir(dir, sizeof(dir)) || !om_mkdir_p(dir)) return;
    char* argv[] = { app->argv[0], "--analyze-tiles", (char*)path, map, NULL };
    pid_t pid;
    if (posix_spawn(&pid, "/proc/self/exe", NULL, NULL, argv, environ) == 0) app->td_pid = pid;
}

// The next decoded frame (1), the end of a --once file or of an intro (0),
// or an error (<0).
// At the end of the demuxer with looping on, the decoder is drained, then the
// demuxer seeks back to the first packet and the decoder is flushed: no
// re-open, and the presentation clock keeps running. A small file whose
// whole pass was kept in memory (pc_*) replays from there instead: no seek
// and no read per loop.
// ------------------------------------------------------------------ Audio

static bool decode_wanted(const App* app);

static void audio_teardown(App* app) {
    om_vd_audio_shutdown(&app->audio);
}

static void audio_give_up(App* app, const char* why) {
    fprintf(stderr, PROG ": %s; playing muted from here\n", why);
    om_vd_audio_stop(&app->audio, OM_VD_AUDIO_MUTED);
}

// The sound of the clip now open (app->video_path, app->has_audio), opened
// and connected corked, or muted. --mute (and a clip without a track) never
// reaches vdirect_audio.h's dlopen. Before any surface (may_hand_over), a
// track nothing here decodes goes to omarchy-ambient-video with the clip,
// and one PipeWire cannot take does when OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1;
// otherwise (always with --no-fallback, and for a clip loaded later) the
// clip plays muted, said once on stderr.
static void audio_open_clip(App* app, double seek_raw, bool may_hand_over) {
    OmVdAudio* a = &app->audio;
    if (!app->has_audio || app->muted || app->audio_failed) {
        // A clip loaded after one with sound: its stream, thread and ring go.
        if (a->live || a->dec || a->ring_ready) om_vd_audio_shutdown(a);
        a->state = app->has_audio ? OM_VD_AUDIO_MUTED : OM_VD_AUDIO_OFF;
        return;
    }
    int kind = OM_VD_AUDIO_ERR_NONE;
    if (om_vd_audio_start(a, app->video_path, seek_raw, &kind)) return;
    char why[224];
    snprintf(why, sizeof(why), "the sound cannot play here (%s)", a->err);
    if (may_hand_over && !app->no_fallback) {
        if (kind == OM_VD_AUDIO_ERR_CODEC) {
            app->mpv_wanted = true;  // libmpv may decode what this FFmpeg cannot
            fallback_exec(app, why);
        }
        const char* allow = getenv("OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK");
        if (allow && !strcmp(allow, "1")) fallback_exec(app, why);
    }
    if (kind == OM_VD_AUDIO_ERR_OUTPUT) app->audio_failed = true;  // not asked again for a later clip
    fprintf(stderr, PROG ": %s; playing muted\n", why);
    a->state = OM_VD_AUDIO_MUTED;
}

// A pass boundary: the video's loop clock wrapped (offset = the old pass's
// end) and its demuxer went back to the start; the audio's follows. What the
// ring holds past the old pass's end would sound over the new pass: flushed.
static void audio_rewind(App* app) {
    OmVdAudio* a = &app->audio;
    if (a->state != OM_VD_AUDIO_PIPEWIRE || !a->dec) return;
    if (a->active && a->ring_ready) {
        double heard_until = now_mono() + (double)om_vd_aring_pending(&a->ring) / OM_VD_AUDIO_RATE +
                             om_vd_audio_latency(a);
        if (heard_until > app->clock_base + app->lclock.offset + OM_VD_AUDIO_TOLERANCE_S) om_vd_aring_flush(&a->ring);
    }
    if (!om_vd_audio_decoder_rewind(a)) audio_give_up(app, "the audio could not rewind");
}

// The decoder goes (an unload, a still): the stream is corked, the audio
// demuxer closed with it; audio_reload reopens it where the video resumes.
static void audio_unload(App* app) {
    if (app->audio.state != OM_VD_AUDIO_PIPEWIRE) return;
    om_vd_audio_set_active(&app->audio, false);
    om_vd_audio_decoder_close(&app->audio);
}

static void audio_reload(App* app, double seek_raw) {
    OmVdAudio* a = &app->audio;
    if (a->state != OM_VD_AUDIO_PIPEWIRE || a->dec) return;
    if (!om_vd_audio_decoder_open(a, app->video_path, seek_raw, NULL)) audio_give_up(app, a->err);
}

// Keeps the ring ahead of the ear while the video plays, and the stream
// corked (ring flushed) whenever it does not: paused, occluded, on the
// battery poster, held on a still or its last frame, or unloaded.
static void audio_pump(App* app) {
    OmVdAudio* a = &app->audio;
    if (a->state != OM_VD_AUDIO_PIPEWIRE) return;
    bool play = a->dec && app->dec && !app->unloaded && decode_wanted(app) && app->first_frame_shown && !app->quit;
    if (!play) {
        om_vd_audio_set_active(a, false);
        return;
    }
    if (app->need_rebase) return;  // the clock is re-anchored with the next frame
    double first = app->lclock.have_first ? app->lclock.first : app->start_time;
    if (!om_vd_audio_fill(a, now_mono(), app->clock_base, app->lclock.offset, first, om_vd_audio_latency(a))) {
        audio_give_up(app, "the audio could not be decoded");
        return;
    }
    om_vd_audio_set_active(a, true);
}

// While sound plays, the frame timer wakes at least every 100 ms, so the
// ring (OM_VD_AUDIO_TARGET_S ahead) never runs dry between slow frames.
static double audio_wake(const App* app, double now, double due) {
    if (app->audio.state != OM_VD_AUDIO_PIPEWIRE || !app->audio.active) return due;
    return due - now > 0.1 ? now + 0.1 : due;
}

static void destroy_video_buffers_ex(App* app, bool keep_latched, bool keep_vpp);
static void egl_drop_holds(App* app, bool keep_latched);
static void shm_ring_drop(App* app);

// Rewinds a looping stream to its first packet after draining EOF.
// When `hard_reopen` is true (a normal seek or packet-cache pass produced zero
// frames), abandons the packet cache and reopens the container cleanly so a
// broken seek index or truncated cache never stalls infinite loops.
static bool loop_rewind(App* app, bool hard_reopen) {
    audio_rewind(app);
    if (hard_reopen) {
        pc_abandon(app);
        if (app->fmt) avformat_close_input(&app->fmt);
        if (media_open(app, NULL) != NULL) return false;
        app->pc_eligible = false;
    } else {
        if (app->pc_recording && app->pc_n > 0) {
            app->pc_recording = false;  // a whole pass is in memory now
            app->pc_complete = true;
        }
        if (app->pc_complete) {
            app->pc_pos = 0;
            app->pc_replaying = true;
        } else {
            int64_t ts = (int64_t)(app->start_time / av_q2d(app->tb));
            if (av_seek_frame(app->fmt, app->vs, ts, AVSEEK_FLAG_BACKWARD) < 0 &&
                av_seek_frame(app->fmt, -1, 0, AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_BYTE) < 0) {
                if (app->fmt) avformat_close_input(&app->fmt);
                if (media_open(app, NULL) != NULL) return false;
            }
            if (app->pc_eligible) pc_start(app);
        }
    }
    // avcodec_flush_buffers can destroy and recreate the VAAPI surface pool
    // (e.g. libva-v4l2request on Apple AVD), allocating brand-new dma-bufs
    // under the exact same numeric VASurfaceIDs. Drop cached wl_buffer
    // wrappers (keeping the currently shown frame latched as an orphan) so the
    // next loop never re-attaches stale dma-bufs from the previous pass.
    if (app->cache.count > 0 || app->egl.n_cache > 0) destroy_video_buffers_ex(app, true, true);
    avcodec_flush_buffers(app->dec);
    app->demux_eof = false;
    app->draining = false;
    return true;
}

static int decode_next(App* app, AVFrame** out, double* raw, double* dur) {
    AVFrame* f = frame_get(app);  // a pooled struct: no allocation per frame
    if (!f) return AVERROR(ENOMEM);
    int wraps = 0;
    for (int spins = 0; spins < 100000; spins++) {
        int r = avcodec_receive_frame(app->dec, f);
        if (r == 0) {
            int64_t ts = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
            double fd = f->duration > 0 ? (double)f->duration * av_q2d(app->tb) : 1.0 / app->vid_fps;
            *raw = ts != AV_NOPTS_VALUE ? (double)ts * av_q2d(app->tb) : app->last_raw + fd;
            *dur = fd;
            *out = f;
            return 1;
        }
        bool drain_done = (r == AVERROR(EAGAIN) && app->demux_eof && app->draining);
        if (r == AVERROR_EOF || drain_done) {
            if (!app->loop || app->in_intro) {
                frame_put(app, &f);
                return 0;
            }
            if (++wraps > 2) {
                frame_put(app, &f);
                return AVERROR_INVALIDDATA;
            }
            if (wraps == 1) om_vd_loop_wrap(&app->lclock);
            if (!loop_rewind(app, wraps > 1)) {
                frame_put(app, &f);
                return AVERROR(EIO);
            }
            continue;
        }
        if (r != AVERROR(EAGAIN)) {
            if (app->demux_eof && app->loop && !app->in_intro && ++wraps <= 2) {
                if (wraps == 1) om_vd_loop_wrap(&app->lclock);
                if (loop_rewind(app, wraps > 1)) continue;
            }
            frame_put(app, &f);
            return r;
        }
        if (app->demux_eof) {
            int sr = avcodec_send_packet(app->dec, NULL);
            if (sr != AVERROR(EAGAIN)) app->draining = true;
            continue;
        }
        bool from_cache = app->pc_replaying;
        if (from_cache) {
            if (app->pc_pos >= app->pc_n) {
                app->demux_eof = true;
                continue;
            }
            r = av_packet_ref(app->pkt, app->pc[app->pc_pos]);
            if (r < 0) {
                frame_put(app, &f);
                return r;
            }
        } else {
            r = av_read_frame(app->fmt, app->pkt);
            if (r == AVERROR_EOF || (r < 0 && app->fmt->pb && avio_feof(app->fmt->pb))) {
                app->demux_eof = true;
                continue;
            }
            if (r < 0) {
                if (app->pc_recording) pc_abandon(app);  // this pass would be missing packets
                frame_put(app, &f);
                return r;
            }
            if (app->pkt->stream_index != app->vs) {
                av_packet_unref(app->pkt);
                continue;
            }
            pc_keep(app, app->pkt);
        }
        r = avcodec_send_packet(app->dec, app->pkt);
        av_packet_unref(app->pkt);
        if (from_cache && r != AVERROR(EAGAIN)) app->pc_pos++;
        if (r < 0 && r != AVERROR(EAGAIN) && r != AVERROR_INVALIDDATA) {
            frame_put(app, &f);
            return r;
        }
    }
    frame_put(app, &f);
    return AVERROR(EIO);
}

// ------------------------------------------------------------------ VideoProc path

static void vpp_destroy(App* app, bool keep_latched) {
    for (int i = 0; i < VPP_RING; i++) {
        if (!app->vpp_buf[i]) continue;
        bool shown = false;
        for (Output* o = app->outputs; o; o = o->next) shown |= o->shown == app->vpp_buf[i];
        if (keep_latched && shown && app->n_orphans < MAX_ORPHANS) app->orphans[app->n_orphans++] = app->vpp_buf[i];
        else wl_buffer_destroy(app->vpp_buf[i]);
        app->vpp_buf[i] = NULL;
        app->vpp_busy[i] = false;
        app->vpp_since[i] = 0;
    }
    if (app->va && app->vpp_ready) {
        vaDestroyContext(app->va, app->vpp_ctx);
        vaDestroySurfaces(app->va, app->vpp_surf, VPP_RING);
        vaDestroyConfig(app->va, app->vpp_cfg);
    }
    app->vpp_ready = false;
    app->vpp_sw_valid = false;
}

static bool vpp_supported(App* app) {
    int max = vaMaxNumEntrypoints(app->va);
    if (max <= 0) return false;
    VAEntrypoint* eps = calloc((size_t)max, sizeof(*eps));
    if (!eps) return false;
    int n = 0;
    bool ok = false;
    if (vaQueryConfigEntrypoints(app->va, VAProfileNone, eps, &n) == VA_STATUS_SUCCESS) {
        for (int i = 0; i < n; i++) ok |= eps[i] == VAEntrypointVideoProc;
    }
    free(eps);
    return ok;
}

enum { WRAP_OK, WRAP_EXPORT, WRAP_IMPORT };

// A VideoProc surface exported and wrapped as a wl_buffer, once. Tells an
// export the driver refused (i965 on Gen7 exports a surface only once it was
// rendered to) from an import the compositor refused (a tiled modifier it
// does not take), which LINEAR surfaces fix.
static int vpp_wrap(App* app, int slot) {
    if (app->vpp_buf[slot]) return WRAP_OK;
    VADRMPRIMESurfaceDescriptor d;
    if (!export_surface(app, app->vpp_surf[slot], &d, NULL)) {
        snprintf(app->diag, sizeof(app->diag), "export: vaExportSurfaceHandle refused VideoProc surface %d (%s)", slot,
                 app->vpp_linear ? "linear" : "tiled");
        return WRAP_EXPORT;
    }
    app->vpp_buf[slot] = desc_to_buffer(app, &d, app->vpp_w, app->vpp_h, DRMF_XRGB8888, NULL, NULL);
    close_desc(&d);
    return app->vpp_buf[slot] ? WRAP_OK : WRAP_IMPORT;
}

// VPP_RING BGRX surfaces and the VideoProc context that renders into them,
// tiled as the driver likes (VA memory: what iHD/radeonsi tile and export
// best), or LINEAR: an external-buffer descriptor without
// VA_SURFACE_EXTBUF_DESC_ENABLE_TILING makes i965 set user_disable_tiling
// (and radeonsi PIPE_BIND_LINEAR), so the export carries
// DRM_FORMAT_MOD_LINEAR, which every compositor imports.
static bool vpp_create_surfaces(App* app, bool linear) {
    int w = app->vpp_w, h = app->vpp_h;
    if (vaCreateConfig(app->va, VAProfileNone, VAEntrypointVideoProc, NULL, 0, &app->vpp_cfg) != VA_STATUS_SUCCESS)
        return false;
    VASurfaceAttribExternalBuffers ext;
    memset(&ext, 0, sizeof(ext));
    ext.pixel_format = VA_FOURCC_BGRX;
    ext.width = (uint32_t)w;
    ext.height = (uint32_t)h;
    ext.num_planes = 1;
    ext.flags = 0;  // no VA_SURFACE_EXTBUF_DESC_ENABLE_TILING: linear
    VASurfaceAttrib attrs[3] = {
        { .type = VASurfaceAttribPixelFormat,
          .flags = VA_SURFACE_ATTRIB_SETTABLE,
          .value = { .type = VAGenericValueTypeInteger, .value = { .i = VA_FOURCC_BGRX } } },
        { .type = VASurfaceAttribMemoryType,
          .flags = VA_SURFACE_ATTRIB_SETTABLE,
          .value = { .type = VAGenericValueTypeInteger, .value = { .i = VA_SURFACE_ATTRIB_MEM_TYPE_VA } } },
        { .type = VASurfaceAttribExternalBufferDescriptor,
          .flags = VA_SURFACE_ATTRIB_SETTABLE,
          .value = { .type = VAGenericValueTypePointer, .value = { .p = &ext } } },
    };
    VAStatus st = vaCreateSurfaces(app->va, VA_RT_FORMAT_RGB32, (unsigned)w, (unsigned)h, app->vpp_surf, VPP_RING,
                                   attrs, linear ? 3 : 2);
    if (st != VA_STATUS_SUCCESS && !linear)
        st = vaCreateSurfaces(app->va, VA_RT_FORMAT_RGB32, (unsigned)w, (unsigned)h, app->vpp_surf, VPP_RING, attrs, 1);
    if (st != VA_STATUS_SUCCESS) {
        vaDestroyConfig(app->va, app->vpp_cfg);
        return false;
    }
    if (vaCreateContext(app->va, app->vpp_cfg, w, h, VA_PROGRESSIVE, app->vpp_surf, VPP_RING, &app->vpp_ctx) !=
        VA_STATUS_SUCCESS) {
        vaDestroySurfaces(app->va, app->vpp_surf, VPP_RING);
        vaDestroyConfig(app->va, app->vpp_cfg);
        return false;
    }
    app->vpp_ready = true;
    return true;
}

// The tiled surfaces did not import: the same ring again, LINEAR. Buffers on
// screen stay until the compositor lets them go.
static bool vpp_relinear(App* app) {
    if (app->vpp_linear) return false;
    fprintf(stderr, PROG ": %s; recreating the VideoProc surfaces LINEAR\n", app->diag[0] ? app->diag : "import failed");
    for (int i = 0; i < VPP_RING; i++)
        if (app->vpp_buf[i] && app->vpp_buf[i] == app->current_buf) app->current_buf = NULL;  // an orphan from now on
    vpp_destroy(app, true);
    app->vpp_linear = true;
    if (!vpp_create_surfaces(app, true)) {
        snprintf(app->diag, sizeof(app->diag), "convert: LINEAR VideoProc surfaces could not be created");
        return false;
    }
    return true;
}

// Three BGRX surfaces at the largest output's cover-preserving size (the
// video's own when that is smaller): VideoProc scales in the conversion pass.
// Tiled first; LINEAR when the compositor takes no tiled one. A surface some
// drivers (i965 on Gen7) export only after it was rendered to is wrapped
// after its first conversion instead (present_frame); init fails only when
// none of them would ever do.
static bool vpp_init(App* app, bool wrap_buffers) {
    if (app->vpp_ready) return true;
    if (!vpp_supported(app)) return false;
    int ow = 0, oh = 0;
    largest_output_px(app, &ow, &oh);
    om_vd_vpp_target_size(app->vid_w, app->vid_h, ow, oh, &app->vpp_w, &app->vpp_h);
    if (!vpp_create_surfaces(app, app->vpp_linear)) {
        if (app->vpp_linear || !vpp_create_surfaces(app, true)) return false;
        app->vpp_linear = true;
    }
    if (!wrap_buffers) return true;
    for (int i = 0; i < VPP_RING; i++) {
        int r = vpp_wrap(app, i);
        if (r == WRAP_IMPORT && !app->vpp_linear) {
            if (!vpp_relinear(app)) return false;
            i = -1;  // wrap the LINEAR ring from its first slot
            continue;
        }
        if (r != WRAP_OK && !fmt_advertised(app, DRMF_XRGB8888)) {
            fprintf(stderr, PROG ": VideoProc: %s\n", app->diag);
            vpp_destroy(app, false);
            return false;
        }
    }
    return true;
}

static enum AVPixelFormat frame_sw_format(const AVFrame* f) {
    if (f && f->hw_frames_ctx) return ((const AVHWFramesContext*)f->hw_frames_ctx->data)->sw_format;
    return f ? (enum AVPixelFormat)f->format : AV_PIX_FMT_NONE;
}

static int pix_fmt_bit_depth(enum AVPixelFormat fmt) {
    const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(fmt);
    return d && d->nb_components > 0 ? d->comp[0].depth : 0;
}

static bool vpp_convert(App* app, const AVFrame* f, int slot) {
    VASurfaceID src = (VASurfaceID)(uintptr_t)f->data[3];
    OmVdRect vis = om_vd_visible_rect(f->width, f->height, f->crop_left, f->crop_top);
    VARectangle in = { (int16_t)vis.x, (int16_t)vis.y, (uint16_t)vis.w, (uint16_t)vis.h };
    VARectangle outr = { 0, 0, (uint16_t)app->vpp_w, (uint16_t)app->vpp_h };
    bool bt2020 = f->colorspace == AVCOL_SPC_BT2020_NCL || f->colorspace == AVCOL_SPC_BT2020_CL;
    bool bt709 = f->colorspace == AVCOL_SPC_BT709 ||
                 (f->colorspace != AVCOL_SPC_BT470BG && f->colorspace != AVCOL_SPC_SMPTE170M && !bt2020 &&
                  vis.h >= 720);
    // A display-sized ring is a real downscale: the driver's high-quality
    // scaler (i965 AVS, iHD SFC) instead of a bilinear one that aliases.
    bool scaled = app->vpp_w < (int)vis.w || app->vpp_h < (int)vis.h;
    VAProcPipelineParameterBuffer p;
    memset(&p, 0, sizeof(p));
    p.surface = src;
    p.surface_region = &in;
    p.output_region = &outr;
    p.output_background_color = 0xff000000;
    p.surface_color_standard = bt2020 ? VAProcColorStandardBT2020
                               : bt709 ? VAProcColorStandardBT709
                                       : VAProcColorStandardBT601;
    p.output_color_standard = VAProcColorStandardBT709;
    p.filter_flags = VA_FRAME_PICTURE | (scaled ? VA_FILTER_SCALING_HQ : VA_FILTER_SCALING_DEFAULT) |
                     ((bt709 || bt2020 ? VA_SRC_BT709 : VA_SRC_BT601) & VA_SRC_COLOR_MASK);
    p.input_color_properties.color_range = f->color_range == AVCOL_RANGE_JPEG ? VA_SOURCE_RANGE_FULL : VA_SOURCE_RANGE_REDUCED;
    p.output_color_properties.color_range = VA_SOURCE_RANGE_FULL;
    VABufferID buf;
    if (vaCreateBuffer(app->va, app->vpp_ctx, VAProcPipelineParameterBufferType, sizeof(p), 1, &p, &buf) != VA_STATUS_SUCCESS) {
        snprintf(app->diag, sizeof(app->diag), "convert: vaCreateBuffer(pipeline) failed");
        return false;
    }
    VAStatus st = vaBeginPicture(app->va, app->vpp_ctx, app->vpp_surf[slot]);
    if (st == VA_STATUS_SUCCESS) st = vaRenderPicture(app->va, app->vpp_ctx, &buf, 1);
    if (st == VA_STATUS_SUCCESS) st = vaEndPicture(app->va, app->vpp_ctx);
    vaDestroyBuffer(app->va, buf);
    if (st != VA_STATUS_SUCCESS) {
        enum AVPixelFormat sw = frame_sw_format(f);
        const char* swn = av_get_pix_fmt_name(sw);
        snprintf(app->diag, sizeof(app->diag), "convert: VideoProc %s %dx%d -> BGRX %dx%d failed: %s",
                 swn ? swn : "?", (int)vis.w, (int)vis.h, app->vpp_w, app->vpp_h, vaErrorStr(st));
        return false;
    }
    st = vaSyncSurface(app->va, app->vpp_surf[slot]);
    if (st != VA_STATUS_SUCCESS) {
        snprintf(app->diag, sizeof(app->diag), "sync: VideoProc output: %s", vaErrorStr(st));
        return false;
    }
    app->vpp_sw_fmt = frame_sw_format(f);
    app->vpp_sw_valid = app->vpp_sw_fmt != AV_PIX_FMT_NONE;
    return true;
}

// ------------------------------------------------------------------ Presentation

// keep_vpp: the VideoProc ring stays (a load of a clip of the same display
// size), with the buffer on screen still the current one.
static void destroy_video_buffers_ex(App* app, bool keep_latched, bool keep_vpp) {
    retire_drain(app);
    for (int i = 0; i < app->cache.count; i++) {
        OmVdCacheEntry* e = &app->cache.e[i];
        if (!e->used) continue;
        entry_drop_frame(e, app);
        bool shown = false;
        for (Output* o = app->outputs; o; o = o->next) shown |= o->shown == e->buffer;
        if (keep_latched && shown && app->n_orphans < MAX_ORPHANS) app->orphans[app->n_orphans++] = e->buffer;
        else wl_buffer_destroy(e->buffer);
    }
    memset(&app->cache, 0, sizeof(app->cache));
    app->cache_hw_frames = NULL;
    // Path C: the images of the old surfaces go (after the GPU is done with
    // them); the frame on screen stays held for redraws until the next one.
    if (app->egl.ready) om_vd_egl_cache_clear(&app->egl);
    if (!keep_vpp) {
        egl_drop_holds(app, keep_latched);
        shm_ring_drop(app);
    }
    bool cur_vpp = false;
    if (keep_vpp && app->vpp_ready) {
        for (int i = 0; i < VPP_RING; i++) cur_vpp |= app->current_buf && app->vpp_buf[i] == app->current_buf;
    } else {
        vpp_destroy(app, keep_latched);
    }
    if (!cur_vpp) app->current_buf = NULL;
}

static void destroy_video_buffers(App* app, bool keep_latched) {
    destroy_video_buffers_ex(app, keep_latched, false);
}

static void egl_release(void* frame, void* ud) {
    AVFrame* f = frame;
    frame_put((App*)ud, &f);
}

// Path C's held frames go back to the pool; keep_latched keeps the one on
// screen (a redraw on reconfigure samples it).
static void egl_drop_holds(App* app, bool keep_latched) {
    if (!app->egl.ready) {
        for (int i = 0; i < app->egl.n_holds; i++) egl_release(app->egl.holds[i].frame, app);
        app->egl.n_holds = 0;
        return;
    }
    om_vd_egl_reap(&app->egl, !keep_latched, egl_release, app);
}

// A ring buffer still on some surface becomes an orphan, destroyed at its release.
static bool shm_keep(struct wl_buffer* b, void* ud) {
    App* app = ud;
    bool shown = false;
    for (Output* o = app->outputs; o; o = o->next) shown |= o->shown == b && o->surface;
    if (b == app->current_buf) app->current_buf = NULL;
    if (!shown || app->n_orphans >= MAX_ORPHANS) return false;
    app->orphans[app->n_orphans++] = b;
    return true;
}

static void shm_ring_drop(App* app) {
    if (om_vd_shm_ring_ready(&app->shm_ring)) om_vd_shm_ring_destroy(&app->shm_ring, shm_keep, app);
}

// The VideoProc ring goes (its buffer on screen an orphan until replaced).
static void vpp_drop_ring(App* app) {
    for (int i = 0; i < VPP_RING; i++)
        if (app->vpp_buf[i] && app->vpp_buf[i] == app->current_buf) app->current_buf = NULL;
    vpp_destroy(app, true);
}

static bool can_present(const Output* o, double now) {
    if (!output_visible(o) || !o->surface) return false;
    if (o->frame_cb) return false;  // the compositor has not drawn the last one: never queue another
    (void)now;
    return true;
}

// The video buffer to every output that can take it now.
static int present_buffer(App* app, struct wl_buffer* buf, int bw, int bh, OmVdRect content, int td_idx) {
    double now = now_mono();
    int n = 0;
    for (Output* o = app->outputs; o; o = o->next) {
        if (!can_present(o, now)) continue;
        if (app->fade_kind == FADE_FROM_STILL && !o->sub_surface && o->shown == app->still.buf && app->still.buf)
            sub_create(app, o, 1.0);
        if (!attach_cropped(app, o, buf, bw, bh, content, false, true, td_idx)) continue;
        commit_with_frame(o);
        n++;
    }
    if (n > 0) {
        app->current_buf = buf;
        app->current_buf_w = bw;
        app->current_buf_h = bh;
        app->current_content = content;
    }
    return n;  // the main loop flushes once per iteration
}

static void start_fade(App* app, int kind, int ms);

// An output's size in buffer pixels (fractional scale first).
static void output_px(const Output* o, int* w, int* h) {
    double s = o->frac120 ? o->frac120 / 120.0 : (o->scale > 0 ? o->scale : 1);
    *w = (int)lround(o->lw * s);
    *h = (int)lround(o->lh * s);
}

// The preview's mask in buffer pixels of a box bw pixels wide.
static void preview_mask_px(const App* app, int bw, float* skew, float* inset) {
    double s = app->preview_rect.w > 0 ? (double)bw / app->preview_rect.w : 1.0;
    *skew = (float)(om_vd_clamp_skew(app->preview_skew) * s);
    *inset = (float)(2.0 * s);
}

static uint64_t fd_ino(int fd) {
    struct stat st;
    return fd >= 0 && fstat(fd, &st) == 0 ? (uint64_t)st.st_ino : 0;
}

// Path D: the software frame converted into the free slot of the shm ring,
// sized for the largest output (cover-preserving, never above the video's
// own size), or for the preview's box and masked to it.
static int present_shm(App* app, AVFrame* f, OmVdRect content) {
    double now = now_mono();
    bool any = false;
    Output* first = NULL;
    for (Output* o = app->outputs; o; o = o->next) {
        if (!can_present(o, now)) continue;
        any = true;
        if (!first) first = o;
    }
    if (!any) return 0;  // nothing converts for no output
    int tw = 0, th = 0;
    OmVdRect crop = content;
    if (app->preview) {
        output_px(first, &tw, &th);
        crop = om_vd_cover_crop((int)content.x, (int)content.y, (int)lround(content.w), (int)lround(content.h), tw, th);
    } else {
        int ow = 0, oh = 0;
        largest_output_px(app, &ow, &oh);
        om_vd_shm_target((int)lround(content.w), (int)lround(content.h), ow, oh, &tw, &th);
    }
    if (tw <= 0 || th <= 0) return 0;
    OmVdShmRing* r = &app->shm_ring;
    if (!om_vd_shm_ring_ready(r) || r->w != tw || r->h != th) {
        shm_ring_drop(app);
        if (!om_vd_shm_ring_init(r, app->shm, tw, th, app->preview, &buffer_listener, app)) {
            snprintf(app->diag, sizeof(app->diag), "shm: a %dx%d wl_shm ring could not be made", tw, th);
            return -1;
        }
    }
    int slot = om_vd_shm_ring_pick(r, app->current_buf);
    if (slot < 0) return 0;  // both slots are on screen: wait for a release
    float skew = 0, inset = 0;
    if (app->preview) preview_mask_px(app, tw, &skew, &inset);
    if (!om_vd_shm_convert(&app->shm_conv, f, crop, om_vd_shm_ring_pixels(r, slot), r->stride, tw, th, app->preview,
                           skew, inset)) {
        const char* fn = av_get_pix_fmt_name((enum AVPixelFormat)f->format);
        snprintf(app->diag, sizeof(app->diag), "shm: swscale %s %dx%d -> %dx%d failed", fn ? fn : "?", f->width,
                 f->height, tw, th);
        return -1;
    }
    int n = present_buffer(app, r->buf[slot], tw, th, (OmVdRect){ 0, 0, tw, th }, -1);
    if (n <= 0) return n;
    om_vd_shm_ring_mark(r, slot, now_mono());
    frame_put(app, &app->last_frame);
    app->last_frame = f;  // the converted copy is on screen; snapshots read this one
    return n;
}

// A decoded VAAPI surface as two dmabuf planes for EGL. The descriptor's fds
// stay open until the caller closes it.
static bool egl_dmabuf_of(App* app, VASurfaceID sid, VADRMPRIMESurfaceDescriptor* d, OmVdEglDmabuf* out) {
    if (!export_surface(app, sid, d, NULL)) {
        snprintf(app->diag, sizeof(app->diag), "export: vaExportSurfaceHandle refused decoded surface %u",
                 (unsigned)sid);
        return false;
    }
    PlaneLayout pl;
    if (!desc_layout(d, &pl, 0) || pl.n != 2 || (pl.fmt != DRMF_NV12 && pl.fmt != DRMF_P010)) {
        snprintf(app->diag, sizeof(app->diag), "egl: decoded surface %u is not a two-plane NV12/P010 export",
                 (unsigned)sid);
        close_desc(d);
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->fourcc = pl.fmt;
    out->w = (int)d->width;
    out->h = (int)d->height;
    for (int i = 0; i < 2; i++) {
        out->fd[i] = d->objects[pl.obj[i]].fd;
        out->offset[i] = pl.offset[i];
        out->pitch[i] = pl.pitch[i];
    }
    out->mod = d->objects[pl.obj[0]].drm_format_modifier;
    return true;
}

// The EGL image of a decoded surface, imported once per pool surface. A
// recreated pool (hw_frames_ctx change) drops the old ones first.
static OmVdEglImage* egl_image_for(App* app, const AVFrame* f) {
    VASurfaceID sid = (VASurfaceID)(uintptr_t)f->data[3];
    const void* hw_frames = f->hw_frames_ctx ? (const void*)f->hw_frames_ctx->data : NULL;
    if (app->egl.n_cache > 0 && hw_frames != app->egl.cache_owner) om_vd_egl_cache_clear(&app->egl);
    app->egl.cache_owner = hw_frames;
    OmVdEglImage* im = om_vd_egl_cache_find(&app->egl, sid);
    if (im && app->verify_ino) {
        // OMARCHY_AMBIENT_VDIRECT_VERIFY_INO=1: the same VASurfaceID must still
        // be the same dma-buf, or the cache is stale (re-imported here).
        VADRMPRIMESurfaceDescriptor d;
        if (export_surface(app, sid, &d, NULL)) {
            uint64_t ino = d.num_objects ? fd_ino(d.objects[0].fd) : 0;
            close_desc(&d);
            if (ino && ino != im->ino) {
                fprintf(stderr, PROG ": verify-ino: surface %u changed dma-buf (%" PRIu64 " -> %" PRIu64 ")\n",
                        (unsigned)sid, im->ino, ino);
                om_vd_egl_cache_drop(&app->egl, sid);
                im = NULL;
            }
        }
    }
    if (im) return im;
    VADRMPRIMESurfaceDescriptor d;
    OmVdEglDmabuf db;
    if (!egl_dmabuf_of(app, sid, &d, &db)) return NULL;
    uint64_t ino = fd_ino(db.fd[0]);
    im = om_vd_egl_import(&app->egl, sid, &db, ino, (int)f->colorspace, (int)f->color_range, app->diag,
                          sizeof(app->diag));
    close_desc(&d);  // EGL holds its own references
    return im;
}

// Draws the image on one output's EGL window and swaps (attach + commit).
static bool egl_draw_output(App* app, Output* o, const OmVdEglImage* im, const AVFrame* f, OmVdRect content) {
    int bw = 0, bh = 0;
    output_px(o, &bw, &bh);
    if (!app->preview && o->viewport) {
        om_vd_egl_target(bw, bh, content.w, content.h, app->low_ram ? 4096 : 8192, &bw, &bh);
    }
    if (!om_vd_egl_win_ensure(&app->egl, &o->egl, o->surface, bw, bh)) {
        snprintf(app->diag, sizeof(app->diag), "egl: no %dx%d window surface", bw, bh);
        return false;
    }
    const int32_t whole[4] = { wl_fixed_from_int(-1), wl_fixed_from_int(-1), wl_fixed_from_int(-1),
                               wl_fixed_from_int(-1) };
    set_viewport(o, whole, o->lw, o->lh);
    set_opaque(app, o);
    OmVdEglDraw d = { content, (int)f->colorspace, (int)f->color_range, app->preview, 0, 0 };
    if (app->preview) preview_mask_px(app, o->egl.w, &d.skew_px, &d.inset_px);
    if (!om_vd_egl_draw(&app->egl, &o->egl, im, &d)) {
        snprintf(app->diag, sizeof(app->diag), "egl: draw failed (EGL error 0x%x)",
                 app->egl.GetError ? (unsigned)app->egl.GetError() : 0u);
        return false;
    }
    request_frame_cb(o);
    if (!om_vd_egl_swap(&app->egl, &o->egl)) {
        snprintf(app->diag, sizeof(app->diag), "egl: swap failed (EGL error 0x%x)",
                 app->egl.GetError ? (unsigned)app->egl.GetError() : 0u);
        return false;
    }
    o->shown = NULL;  // EGL's own buffers
    o->video_shown = true;
    o->td_shown = 0;
    o->mapped = true;
    return true;
}

// Path C: GLES2 samples the NV12/P010 surface itself; the frame stays held
// until the GPU has read it (a fence), the newest one for redraws.
static int present_egl(App* app, AVFrame* f, OmVdRect content) {
    double now = now_mono();
    bool any = false;
    for (Output* o = app->outputs; o; o = o->next) any |= can_present(o, now);
    if (!any) return 0;
    OmVdEglImage* im = egl_image_for(app, f);
    if (!im) return -1;
    int n = 0;
    for (Output* o = app->outputs; o; o = o->next) {
        if (!can_present(o, now)) continue;
        if (app->fade_kind == FADE_FROM_STILL && !o->sub_surface && o->shown == app->still.buf && app->still.buf)
            sub_create(app, o, 1.0);
        if (!egl_draw_output(app, o, im, f, content)) {
            if (o->frame_cb) wl_callback_destroy(o->frame_cb);
            o->frame_cb = NULL;
            if (n == 0) return -1;
            continue;
        }
        n++;
    }
    if (n <= 0) return n;
    om_vd_egl_hold(&app->egl, f, egl_release, app);
    om_vd_egl_reap(&app->egl, false, egl_release, app);
    app->current_buf = NULL;
    app->current_content = content;
    frame_put(app, &app->last_frame);
    return n;
}

// Path C on an output that was (re)configured: the frame on screen again.
static bool egl_redraw(App* app, Output* o) {
    AVFrame* f = om_vd_egl_newest(&app->egl);
    if (!f || !app->egl.ready || !o->surface || app->unloaded || !app->va) return false;
    OmVdEglImage* im = egl_image_for(app, f);
    if (!im) return false;
    OmVdRect content = om_vd_visible_rect(f->width, f->height, f->crop_left, f->crop_top);
    return egl_draw_output(app, o, im, f, content);
}

// Shows a decoded frame. Takes the frame when it returns > 0.
static int present_frame(App* app, AVFrame* f) {
    OmVdRect content = om_vd_visible_rect(f->width, f->height, f->crop_left, f->crop_top);
    int n;
    if (app->path == OM_VD_PATH_SHM) {
        n = present_shm(app, f, content);
        if (n <= 0) return n;
        goto shown;
    }
    VASurfaceID sid = (VASurfaceID)(uintptr_t)f->data[3];
    VAStatus sst = vaSyncSurface(app->va, sid);
    if (sst != VA_STATUS_SUCCESS) {
        snprintf(app->diag, sizeof(app->diag), "sync: decoded surface %u: %s", (unsigned)sid, vaErrorStr(sst));
        return -1;
    }
    int td_idx = -1;
    if (f == app->pending && app->td.n > 0 && app->fade_kind == FADE_NONE && (int)lround(content.w) == app->td.w &&
        (int)lround(content.h) == app->td.h)
        td_idx = om_td_index(&app->td, app->pending_raw);
    if (app->path == OM_VD_PATH_EGL) {
        n = present_egl(app, f, content);
        if (n <= 0) return n;
    } else if (app->path == OM_VD_PATH_VPP) {
        // The free slot used longest ago: a slot the compositor released a
        // moment ago may still be read by its GPU.
        bool cur[VPP_RING];
        for (int i = 0; i < VPP_RING; i++) cur[i] = app->vpp_buf[i] && app->vpp_buf[i] == app->current_buf;
        int slot = om_vd_lru_free_slot(app->vpp_busy, app->vpp_since, cur, VPP_RING);
        if (slot < 0) return 0;
        if (!vpp_convert(app, f, slot)) return -1;
        int wr = vpp_wrap(app, slot);  // rendered once now: exportable on every driver
        if (wr == WRAP_IMPORT && vpp_relinear(app)) {
            slot = 0;  // a new ring: every slot is free
            if (!vpp_convert(app, f, slot)) return -1;
            wr = vpp_wrap(app, slot);
        }
        if (wr != WRAP_OK) return -1;
        n = present_buffer(app, app->vpp_buf[slot], app->vpp_w, app->vpp_h,
                           (OmVdRect){ 0, 0, app->vpp_w, app->vpp_h }, td_idx);
        if (n <= 0) return n;
        app->vpp_busy[slot] = true;
        app->vpp_since[slot] = now_mono();
        frame_put(app, &app->last_frame);
        app->last_frame = f;  // ownership moves: the converted copy is on screen
    } else {
        if (!app->yuv_matrix[0] || (int)f->colorspace != app->yuv_colorspace ||
            (int)f->color_range != app->yuv_color_range) {
            app_update_yuv_hint(app, (int)f->colorspace, (int)f->color_range, (int)content.w, (int)content.h);
            hypr_sync_yuv(app);
        }
        const void* hw_frames = f->hw_frames_ctx ? (const void*)f->hw_frames_ctx->data : NULL;
        if (app->cache.count > 0 && hw_frames != app->cache_hw_frames)
            destroy_video_buffers_ex(app, true, true);
        app->cache_hw_frames = hw_frames;
        OmVdCacheEntry* e = om_vd_cache_find(&app->cache, sid);
        if (e && app->verify_ino) {
            // OMARCHY_AMBIENT_VDIRECT_VERIFY_INO=1: a cached wrapper must still
            // be the surface's dma-buf (bac04d5's stale-cache class of bug).
            VADRMPRIMESurfaceDescriptor vd;
            if (export_surface(app, sid, &vd, NULL)) {
                uint64_t ino = vd.num_objects ? fd_ino(vd.objects[0].fd) : 0;
                close_desc(&vd);
                if (ino && e->ino && ino != e->ino) {
                    fprintf(stderr, PROG ": verify-ino: surface %u changed dma-buf (%" PRIu64 " -> %" PRIu64 ")\n",
                            (unsigned)sid, e->ino, ino);
                    destroy_video_buffers_ex(app, true, true);
                    app->cache_hw_frames = hw_frames;
                    e = NULL;
                }
            }
        }
        if (!e) {
            // First sight of this pool surface: export it once, wrap it once.
            VADRMPRIMESurfaceDescriptor d;
            if (!export_surface(app, sid, &d, NULL)) {
                snprintf(app->diag, sizeof(app->diag), "export: vaExportSurfaceHandle refused decoded surface %u",
                         (unsigned)sid);
                return -1;
            }
            int bw = (int)d.width, bh = (int)d.height;
            om_vd_dmabuf_dims((int)d.width, (int)d.height, content, &bw, &bh);
            uint64_t ino = d.num_objects ? fd_ino(d.objects[0].fd) : 0;
            struct wl_buffer* buf = desc_to_buffer(app, &d, bw, bh, 0, NULL, NULL);
            if (bw > app->coded_w) app->coded_w = bw;
            if (bh > app->coded_h) app->coded_h = bh;
            close_desc(&d);
            if (!buf) return -1;
            e = om_vd_cache_add(&app->cache, sid, buf);
            if (!e) {
                // A dynamic pool went past the cache: let an idle wrapper go.
                for (int i = 0; i < app->cache.count && !e; i++) {
                    OmVdCacheEntry* old = &app->cache.e[i];
                    bool shown = false;
                    for (Output* o = app->outputs; o; o = o->next) shown |= o->shown == old->buffer;
                    if (!old->used || old->busy || old->frame || shown) continue;
                    wl_buffer_destroy(old->buffer);
                    old->used = false;
                    e = om_vd_cache_add(&app->cache, sid, buf);
                }
            }
            if (!e) {
                wl_buffer_destroy(buf);
                return 0;  // every wrapper is on screen: skip this frame
            }
            e->ino = ino;
        }
        // Buffers are the surfaces' own (coded) size; the viewport crops the picture.
        int bw = app->coded_w > 0 ? app->coded_w : f->width, bh = app->coded_h > 0 ? app->coded_h : f->height;
        n = present_buffer(app, e->buffer, bw, bh, content, td_idx);
        if (n <= 0) return n;
        if (e->frame) entry_drop_frame(e, app);  // a stale hold the watchdog had let go
        e->frame = f;
        e->busy = true;
        e->busy_since = now_mono();
        // The entry of current_buf keeps the frame on screen (shown_frame):
        // no clone per frame.
        frame_put(app, &app->last_frame);
    }
shown:
    app->presented++;
    if (!app->first_frame_shown) {
        app->first_frame_shown = true;
        if (app->fade_kind == FADE_FROM_STILL) start_fade(app, FADE_FROM_STILL, app->fade_ms);
        // Opening the file, the driver and the first decode left their
        // scratch in the heap: give it back once.
        malloc_trim(0);
    }
    return n;
}

// ------------------------------------------------------------------ Policy

static bool decode_wanted(const App* app) {
    return !app->user_paused && !app->still_paused && !app->occluded && !app->battery_paused && !app->eof_hold;
}

static void decoder_unload(App* app) {
    if (!app->dec || app->unloaded) return;
    app->saved_raw = app->last_raw;
    destroy_video_buffers(app, true);  // the last frame stays on screen, held by the compositor
    egl_drop_holds(app, false);        // Path C's copy is on screen: no surface of the pool stays pinned
    decoder_close(app);
    audio_unload(app);
    if (app->hw_dev) av_buffer_unref(&app->hw_dev);
    app->va = NULL;
    app->unloaded = true;
    malloc_trim(0);
}

static bool decoder_reload(App* app) {
    if (!app->unloaded) return true;
    const char* err = decoder_open(app, app->saved_raw);
    if (!err && app->path == OM_VD_PATH_VPP && !vpp_init(app, true)) err = "VideoProc re-init failed";
    if (err) {
        fprintf(stderr, PROG ": reload failed: %s\n", err);
        decoder_close(app);
        app->unloaded = true;
        return false;
    }
    audio_reload(app, app->saved_raw);
    app->need_rebase = true;
    return true;
}

static void update_visibility(App* app) {
    bool any_cfg = false, any_vis = false;
    for (Output* o = app->outputs; o; o = o->next) {
        if (!o->configured || o->closed) continue;
        any_cfg = true;
        o->dpms_off = om_drm_output_is_dpms_off(o->name);
        if (output_visible(o)) any_vis = true;
    }
    bool occ = any_cfg && !any_vis;
    if (occ != app->occluded) {
        app->occluded = occ;
        app->tick_wanted = true;
        app->house_wanted = true;  // unload later, or reload now
        if (occ) app->paused_since = now_mono();
        else {
            app->need_rebase = true;
            for (Output* o = app->outputs; o; o = o->next)
                if (output_visible(o) && o->frame_cb && now_mono() - o->frame_cb_since > STALL_TIMEOUT_S) {
                    wl_callback_destroy(o->frame_cb);  // a callback lost while it was dark
                    o->frame_cb = NULL;
                }
        }
    }
}

static void refresh_battery(App* app, double now, bool force) {
    if (!force && now - app->last_battery_check < 5.0) return;
    app->last_battery_check = now;
    bool hc, ob;
    probe_power(app->power_path, &hc, &ob);
    app->has_charger = hc;
    if (ob == app->on_battery) return;
    app->on_battery = ob;
    bool bp = ob && (app->battery_mode == BAT_POSTER || app->battery_mode == BAT_OFF);
    if (bp != app->battery_paused) {
        app->battery_paused = bp;
        if (bp) app->paused_since = now;
        else app->need_rebase = true;
    }
    app->divisor = om_vd_frame_divisor(app->vid_fps, fps_cap(app));
    app->tick_wanted = true;
    app->house_wanted = true;
}

// Kernel uevents: a charger plugged in or out wakes the loop at once, so on
// AC nothing polls /sys/class/power_supply. Without them (or with a test's
// fake power path) the supplies are polled as before.
static int uevent_open(void) {
    int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    if (fd < 0) return -1;
    struct sockaddr_nl sa = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    if (bind(fd, (struct sockaddr*)&sa, sizeof(sa)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void uevent_drain(App* app) {
    char buf[2048];
    bool power = false;
    for (;;) {
        ssize_t n = recv(app->uevent_fd, buf, sizeof(buf) - 1, 0);
        if (n <= 0) break;
        buf[n] = '\0';
        // NUL-separated KEY=value fields after the header.
        for (ssize_t i = 0; i < n; i += (ssize_t)strlen(buf + i) + 1)
            if (!strcmp(buf + i, "SUBSYSTEM=power_supply")) power = true;
    }
    if (power && app->has_charger) refresh_battery(app, now_mono(), true);
}

// ------------------------------------------------------------------ Fades

static void finish_to_still(App* app) {
    for (Output* o = app->outputs; o; o = o->next) {
        if (o->configured && !o->closed && o->surface) {
            attach_cropped(app, o, app->still.buf, app->still.w, app->still.h, still_rect(app), true, false, -1);
            commit_with_frame(o);
        }
        sub_destroy(o);
    }
    app->still_on_parent = true;
    app->still_paused = true;
    wl_display_flush(app->dpy);  // the still is up before the decoder goes
    // The still is on screen: nothing of the video needs to stay.
    destroy_video_buffers(app, false);
    decoder_close(app);
    audio_unload(app);
    if (app->hw_dev) av_buffer_unref(&app->hw_dev);
    app->va = NULL;
    app->unloaded = true;
    malloc_trim(0);
    if (app->fade_exit_after) app->quit = true;
}

// The still the video faded in from is gone; the one it fades out to at its
// end (--once --to-still) is decoded now, so the end never hitches.
static void from_still_done(App* app) {
    for (Output* o = app->outputs; o; o = o->next) sub_destroy(o);
    still_drop(app);
    if (app->to_still[0] && !app->to_still_started && access(app->to_still, R_OK) == 0)
        still_load(app, app->to_still);
}

static void start_fade(App* app, int kind, int ms) {
    app->fade_kind = kind;
    app->fade_ms_active = ms;
    app->fade_start = now_mono();
    bool instant = ms <= 0 || !app->alpha_mgr;
    if (kind == FADE_TO_STILL) {
        for (Output* o = app->outputs; o; o = o->next) sub_create(app, o, instant ? 1.0 : 0.0);
    }
    if (instant) {
        // No alpha modifier: a cut.
        app->fade_kind = FADE_NONE;
        if (kind == FADE_TO_STILL) finish_to_still(app);
        else from_still_done(app);
        return;
    }
    arm_timer_periodic(app->tfd_fade, 8);
}

static void fade_tick(App* app) {
    if (app->fade_kind == FADE_NONE) {
        arm_timer_periodic(app->tfd_fade, 0);
        return;
    }
    double t = (now_mono() - app->fade_start) * 1000.0 / (double)app->fade_ms_active;
    if (t > 1.0) t = 1.0;
    double e = t * t * (3.0 - 2.0 * t);  // smoothstep
    double a = app->fade_kind == FADE_FROM_STILL ? 1.0 - e : e;
    for (Output* o = app->outputs; o; o = o->next) {
        if (o->sub_surface && !o->sub_frame_cb) sub_set_alpha(app, o, a, false);
    }
    if (t < 1.0) return;
    int kind = app->fade_kind;
    app->fade_kind = FADE_NONE;
    arm_timer_periodic(app->tfd_fade, 0);
    if (kind == FADE_TO_STILL) finish_to_still(app);
    else from_still_done(app);
}

static bool begin_to_still(App* app, const char* path, int ms) {
    if (!(app->still.buf && strcmp(app->still.path, path) == 0 && !app->still_on_parent)) {
        if (!still_load(app, path)) return false;
    }
    app->to_still_started = true;
    start_fade(app, FADE_TO_STILL, ms);
    return true;
}

// Back from a held still to the video: the still fades out over it.
static void resume_from_still(App* app) {
    if (!app->still_paused) return;
    app->still_paused = false;
    if (app->unloaded && !decoder_reload(app)) return;
    if (app->still.buf && app->still_on_parent) {
        app->still_on_parent = false;
        app->fade_kind = FADE_FROM_STILL;  // starts once the first frame is up
        app->first_frame_shown = false;
        for (Output* o = app->outputs; o; o = o->next) {
            if (o->configured && !o->closed) {
                sub_create(app, o, 1.0);
                o->shown = NULL;
            }
        }
    }
    app->need_rebase = true;
}

// ------------------------------------------------------------------ Video clock

static int held_frames(const App* app) {
    return om_vd_cache_held(&app->cache) + (app->pending ? 1 : 0) + app->retiring.n + app->egl.n_holds;
}

static const char* media_prepare(App* app, const char* path, char* play, size_t play_sz, bool* gif,
                                 AVFormatContext** keep);
static const char* media_swap(App* app, const char* path, const char* play, bool gif, bool intro_phase,
                              AVFormatContext* prepared);

// The intro ended: the loop takes over in place, under the intro's last
// frame (latched on the same surfaces), due one frame duration after it, so
// there is neither a gap nor a still in between. A loop this engine cannot
// play goes to omarchy-ambient-video, as it would have without an intro.
static void intro_to_loop(App* app) {
    double dur = app->pending_dur > 0 ? app->pending_dur : 1.0 / (app->vid_fps > 0 ? app->vid_fps : 30.0);
    double next_due = app->clock_base + app->last_pts + dur * (app->divisor > 1 ? app->divisor : 1);
    char play[PATH_MAX];
    bool gif = false;
    AVFormatContext* fmt = NULL;
    const char* err = media_prepare(app, app->loop_path, play, sizeof(play), &gif, &fmt);
    if (!err) err = media_swap(app, app->loop_path, play, gif, false, fmt);
    if (err) {
        char why[PATH_MAX + 128];
        snprintf(why, sizeof(why), "the loop after the intro cannot play here (%s)", err);
        app->in_intro = false;
        app->play_path[0] = '\0';
        fallback_exec(app, why);
    }
    app->clock_base = next_due - app->pending_pts;
    app->need_rebase = false;
}

static void handle_eof(App* app) {
    if (app->in_intro) {
        intro_to_loop(app);
        return;
    }
    if (app->to_still[0] && !app->to_still_started) {
        app->fade_exit_after = app->once && !app->keep_open;
        if (!begin_to_still(app, app->to_still, app->to_fade_ms)) app->quit = !app->keep_open;
        app->eof_hold = true;
        return;
    }
    if (app->to_still_started) {
        app->eof_hold = true;  // the fade is running over the last frame
        return;
    }
    if (app->keep_open) app->eof_hold = true;
    else app->quit = true;
}

static const char* setup_path(App* app);

static void video_tick_frames(App* app) {
    if (!app->dec || app->unloaded || !decode_wanted(app) || app->quit) return;
    for (int guard = 0; guard < 256; guard++) {
        if (!app->pending) {
            // Backpressure: the compositor holds as many frames as the pool
            // has spares; decoding another would wait on (or overrun) it.
            if (app->path == OM_VD_PATH_NV12 && held_frames(app) >= app->extra_surfaces) return;
            AVFrame* f = NULL;
            double raw = 0, dur = 0;
            int r = decode_next(app, &f, &raw, &dur);
            if (r == 0) {
                bool intro = app->in_intro;
                handle_eof(app);
                if (intro && app->pending) continue;  // the loop's frame 1 is ready: on schedule
                return;
            }
            if (r < 0) {
                app->decode_errors++;
                if (app->slim_pool_used && !app->slim_pool_failed) {
                    if (!om_vd_slim_pool_should_fail(app->decode_errors, r == AVERROR(ENOMEM)))
                        continue;  // one bad packet: the next one decodes
                    // The right-sized pool was too small for this stream: the default one.
                    fprintf(stderr, PROG ": decode failed with the right-sized pool (%d surfaces, %d errors: %s); "
                            "the library's pool from now on\n", app->pool_size, app->decode_errors, av_err2str(r));
                    app->slim_pool_failed = true;
                    app->decode_errors = 0;
                    double at = app->last_raw;
                    destroy_video_buffers(app, true);
                    decoder_close(app);
                    const char* err = decoder_open(app, app->first_frame_shown ? at : 0);
                    if (!err && app->path == OM_VD_PATH_VPP && !vpp_init(app, true)) err = "VideoProc re-init failed";
                    if (err) fail_or_fallback(app, err);
                    continue;
                }
                if (app->decode_errors > 30 || !app->first_frame_shown) {
                    char why[128];
                    snprintf(why, sizeof(why), "decode failed: %s", av_err2str(r));
                    fail_or_fallback(app, why);
                } else {
                    // Always re-arm the frame timer on transient errors: tfd_frame was
                    // drained on entry, so returning without arming it would sleep forever.
                    arm_frame(app, now_mono() + 0.05);
                }
                return;
            }
            app->decode_errors = 0;
            if (app->skip_until_raw >= 0 && raw + dur * 0.5 < app->skip_until_raw) {
                frame_put(app, &f);
                continue;
            }
            app->skip_until_raw = -1;
            double pts = om_vd_loop_map(&app->lclock, raw, dur);
            app->frame_index++;
            if (app->divisor > 1 && (app->frame_index % (uint64_t)app->divisor) != 0 && app->first_frame_shown) {
                frame_put(app, &f);
                continue;
            }
            app->pending = f;
            app->pending_pts = pts;
            app->pending_raw = raw;
            app->pending_dur = dur;
        }
        double now = now_mono();
        if (app->need_rebase || !app->first_frame_shown) {
            app->clock_base = now - app->pending_pts;
            app->need_rebase = false;
        }
        double due = app->clock_base + app->pending_pts;
        if (due - now > 0.002) {
            arm_frame(app, audio_wake(app, now, due));
            return;
        }
        if (now - due > 0.25) app->clock_base = now - app->pending_pts;  // late: re-anchor, never burst
        int n = present_frame(app, app->pending);
        if (n < 0) {
            if (!app->first_frame_shown && app->backend_req == OM_VD_REQ_AUTO) {
                // This rung refused frame 1: the next one down the ladder.
                fprintf(stderr, PROG ": the %s path failed on frame 1 (%s); trying the next\n",
                        om_vd_status_path_name(app->path, app->nv12_stock), app->diag[0] ? app->diag : "unknown");
                app->rungs_failed |= om_vd_rung_bit(app->path, app->nv12_stock);
                const char* err = setup_path(app);
                if (!err) continue;
                fail_or_fallback(app, err);
                return;
            }
            char why[352];
            snprintf(why, sizeof(why), "the decoded surface could not be shown (%.255s)",
                     app->diag[0] ? app->diag : "unknown");
            fail_or_fallback(app, why);
            frame_put(app, &app->pending);
            return;
        }
        if (n == 0) {
            app->stalled = true;  // no output drew the last frame yet: wait for a frame callback
            bool any_cb = false;
            for (const Output* o = app->outputs; o; o = o->next) any_cb |= o->frame_cb != NULL;
            // At <= 30 fps no frame callback is armed during steady playback; arm a
            // short timer retry so poll() never sleeps forever without a callback.
            if (!any_cb) arm_frame(app, now_mono() + 0.05);
            return;
        }
        app->pending = NULL;
        app->stalled = false;
        td_poll(app);
        app->last_pts = app->pending_pts;
        app->last_raw = app->pending_raw;
        if (app->to_still[0] && !app->to_still_started && app->once && !app->in_intro && app->duration > 0 &&
            app->pending_raw + app->pending_dur >= app->duration + app->start_time - app->to_fade_ms / 1000.0) {
            app->fade_exit_after = !app->keep_open;
            if (!begin_to_still(app, app->to_still, app->to_fade_ms)) app->to_still_started = true;
        }
    }
}

// The frames that are due, then the sound that goes with them.
static void video_tick(App* app) {
    video_tick_frames(app);
    audio_pump(app);
}

// Whether the Wayland socket wakes the loop by itself this iteration
// (om_vd_wl_wake_wanted): in steady playback only the frame timer does, and
// the socket is read then, before the frame.
static bool wl_wake_wanted(const App* app) {
    double armed_in = app->armed_due > 0 ? app->armed_due - now_mono() : 0;
    bool cb = false, unmapped = false;
    for (const Output* o = app->outputs; o; o = o->next) {
        cb |= o->frame_cb || o->sub_frame_cb;
        unmapped |= !o->wl_done || (o->surface && !o->closed && (!o->configured || !o->mapped));
    }
    bool blocked = app->path == OM_VD_PATH_NV12 ? held_frames(app) >= app->extra_surfaces : false;
    if (app->path == OM_VD_PATH_VPP && app->vpp_ready) {
        bool cur[VPP_RING];
        for (int i = 0; i < VPP_RING; i++) cur[i] = app->vpp_buf[i] && app->vpp_buf[i] == app->current_buf;
        blocked = om_vd_lru_free_slot(app->vpp_busy, app->vpp_since, cur, VPP_RING) < 0;
    }
    if (app->path == OM_VD_PATH_SHM && om_vd_shm_ring_ready(&app->shm_ring))
        blocked = om_vd_shm_ring_pick(&app->shm_ring, app->current_buf) < 0;
    static int eager = -1;  // OMARCHY_AMBIENT_VDIRECT_EAGER_WL: every event wakes the loop, as before
    if (eager < 0) eager = getenv("OMARCHY_AMBIENT_VDIRECT_EAGER_WL") != NULL;
    return eager ||
           om_vd_wl_wake_wanted(armed_in, app->stalled, blocked, app->fade_kind != FADE_NONE, app->first_frame_shown,
                                cb, unmapped);
}

static bool idle_now(const App* app) {
    return app->occluded || app->battery_paused || app->user_paused;
}

static void housekeeping(App* app) {
    double now = now_mono();
    app->house_ran = now;
    om_vd_cache_expire(&app->cache, now, RELEASE_WATCHDOG_S, app->current_buf, entry_drop_frame, app);
    for (int i = 0; i < VPP_RING; i++)
        if (app->vpp_busy[i] && app->vpp_buf[i] != app->current_buf && now - app->vpp_since[i] > RELEASE_WATCHDOG_S)
            app->vpp_busy[i] = false;
    om_vd_shm_ring_expire(&app->shm_ring, now, RELEASE_WATCHDOG_S, app->current_buf);
    if (app->egl.n_holds > 1) om_vd_egl_reap(&app->egl, false, egl_release, app);
    for (Output* o = app->outputs; o; o = o->next)
        if (o->configured && !o->mapped && !o->closed) show_current(app, o);
    if (app->has_charger && (app->on_battery || app->uevent_fd < 0)) refresh_battery(app, now, false);
    if (app->hypr_fd < 0 && app->hypr_sock2[0] && now >= app->hypr_retry_at) {
        hypr_connect2(app);
        app->hypr_retry_at = now + 5.0;
    }
    update_visibility(app);
    bool idle = idle_now(app);
    if (idle && app->dec && !app->unloaded && now - app->paused_since >= UNLOAD_AFTER_S - 0.01 &&
        app->fade_kind == FADE_NONE)
        decoder_unload(app);
    if (!idle && app->unloaded && !app->still_paused && decoder_reload(app)) app->tick_wanted = true;
    if (idle || app->still_paused) arm_frame(app, 0);
    app->tick_wanted = true;  // whatever changed here, the video looks again
}

// When housekeeping has something to do next, or 0 for nothing: on AC,
// visible and with every buffer released it sleeps until an event wakes it.
static double house_next(const App* app, double now) {
    double next = 0;
#define HOUSE_AT(t)                              \
    do {                                         \
        double t_ = (t);                         \
        if (next == 0 || t_ < next) next = t_;   \
    } while (0)
    // The release watchdog. A buffer replaced a frame ago is normally
    // released within one refresh: only one that is late, or one the decoder
    // is waiting on, arms it, so steady playback never wakes for it.
    bool blocked = app->stalled || (app->path == OM_VD_PATH_NV12 && held_frames(app) >= app->extra_surfaces);
    for (int i = 0; i < app->cache.count; i++) {
        const OmVdCacheEntry* e = &app->cache.e[i];
        if (e->used && e->busy && e->buffer != app->current_buf && (blocked || now - e->busy_since >= 0.25))
            HOUSE_AT(e->busy_since + RELEASE_WATCHDOG_S + 0.01);
    }
    for (int i = 0; i < VPP_RING; i++)
        if (app->vpp_busy[i] && app->vpp_buf[i] != app->current_buf && (blocked || now - app->vpp_since[i] >= 0.25))
            HOUSE_AT(app->vpp_since[i] + RELEASE_WATCHDOG_S + 0.01);
    for (int i = 0; i < OM_VD_SHM_SLOTS; i++)
        if (app->shm_ring.busy[i] && app->shm_ring.buf[i] != app->current_buf &&
            (blocked || now - app->shm_ring.since[i] >= 0.25))
            HOUSE_AT(app->shm_ring.since[i] + RELEASE_WATCHDOG_S + 0.01);
    // Path C's older frames wait on their fences: reaped at the next frame,
    // or here while nothing is decoded.
    if (app->egl.n_holds > 1 && !decode_wanted(app)) HOUSE_AT(now + 0.25);
    bool any_off = false;
    for (const Output* o = app->outputs; o; o = o->next) {
        if (o->configured && !o->mapped && !o->closed) HOUSE_AT(o->configured_at + 0.35);
        any_off |= o->configured && !o->closed && o->dpms_off;
    }
    // On battery the supplies are read every 5 s; on AC a uevent says when.
    if (app->has_charger && (app->on_battery || app->uevent_fd < 0)) HOUSE_AT(app->last_battery_check + 5.0);
    if (app->hypr_fd < 0 && app->hypr_sock2[0]) HOUSE_AT(app->hypr_retry_at);
    // Without Hyprland's dpms>> events, or while an output is blanked, the
    // connectors are looked at once a second.
    if (app->hypr_fd < 0 || any_off) HOUSE_AT(now + 1.0);
    // Hidden, paused or on the battery poster: the decoder goes after a while.
    if (idle_now(app) && app->dec && !app->unloaded && app->fade_kind == FADE_NONE)
        HOUSE_AT(app->paused_since + UNLOAD_AFTER_S);
#undef HOUSE_AT
    return next;
}

static void house_schedule(App* app) {
    double now = now_mono();
    double next = house_next(app, now);
    if (next <= 0) return;  // an armed deadline fires once and finds nothing
    // A deadline housekeeping has just run for and could not settle (an
    // output whose black buffer could not be made) is retried, not spun on.
    if (next < now + 0.001) next = now - app->house_ran < 0.01 ? now + 0.25 : now + 0.001;
    if (app->house_due > now && app->house_due <= next + 1e-3) return;  // armed early enough
    app->house_due = next;
    arm_timer_abs(app->tfd_house, next);
}

// ------------------------------------------------------------------ Snapshot

// A temporary file of its own (mkstemp: O_EXCL, mode 0600) renamed over
// path. A symlink at path is never written through nor replaced.
static bool write_ppm_atomic(const char* path, const uint8_t* rgb, int w, int h) {
    struct stat st;
    if (lstat(path, &st) == 0 && (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode))) return false;
    char tmp[PATH_MAX + 16];
    if (snprintf(tmp, sizeof(tmp), "%s.XXXXXX", path) >= (int)sizeof(tmp)) return false;
    int fd = mkostemp(tmp, O_CLOEXEC);
    if (fd < 0) return false;
    FILE* f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(tmp);
        return false;
    }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    bool ok = fwrite(rgb, 3, (size_t)w * (size_t)h, f) == (size_t)w * (size_t)h;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return false;
    }
    return true;
}

static void snapshot_size(App* app, int* w, int* h) {
    *w = 0;
    *h = 0;
    for (Output* o = app->outputs; o; o = o->next) {
        if (!o->configured || o->closed) continue;
        double s = o->frac120 ? o->frac120 / 120.0 : (o->scale > 0 ? o->scale : 1);
        int pw = (int)lround(o->lw * s), ph = (int)lround(o->lh * s);
        if (pw * ph > *w * *h) {
            *w = pw;
            *h = ph;
        }
    }
    if (*w <= 0 || *h <= 0) largest_output_px(app, w, h);
}

// Cover-crops planes of fmt (src_w x src_h) into an RGB24 dw x dh image:
// the crop is a pointer offset into each plane, by the step and subsampling
// of the components that plane carries.
static bool scale_cover(const uint8_t* const planes[4], const int strides[4], enum AVPixelFormat fmt, int src_w,
                        int src_h, int dw, int dh, uint8_t* rgb) {
    OmVdRect c = om_vd_cover_crop(0, 0, src_w, src_h, dw, dh);
    int cx = (int)c.x & ~1, cy = (int)c.y & ~1;
    int cw = (int)c.w & ~1, ch = (int)c.h & ~1;
    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(fmt);
    if (!desc || cw < 2 || ch < 2) return false;
    const uint8_t* src[4] = { NULL, NULL, NULL, NULL };
    for (int i = 0; i < 4; i++) {
        if (!planes[i]) continue;
        int step = 1, sx = 0, sy = 0;
        for (int k = 0; k < desc->nb_components; k++) {
            if (desc->comp[k].plane != i) continue;
            step = desc->comp[k].step;
            bool chroma = (k == 1 || k == 2) && !(desc->flags & AV_PIX_FMT_FLAG_RGB);
            sx = chroma ? desc->log2_chroma_w : 0;
            sy = chroma ? desc->log2_chroma_h : 0;
            break;
        }
        src[i] = planes[i] + (size_t)(cy >> sy) * (size_t)strides[i] + (size_t)(cx >> sx) * (size_t)step;
    }
    struct SwsContext* sws = sws_getContext(cw, ch, fmt, dw, dh, AV_PIX_FMT_RGB24, SWS_BILINEAR, NULL, NULL, NULL);
    if (!sws) return false;
    uint8_t* dst[4] = { rgb, NULL, NULL, NULL };
    int dst_stride[4] = { dw * 3, 0, 0, 0 };
    int r = sws_scale(sws, src, strides, 0, ch, dst, dst_stride);
    sws_freeContext(sws);
    return r > 0;
}

static bool snapshot_still(App* app, const char* path, int dw, int dh) {
    OmStillImage img;
    if (!app->still.path[0] || !om_still_decode_file(app->still.path, dw, dh, &img)) return false;
    uint8_t* rgb = malloc((size_t)dw * (size_t)dh * 3);
    const uint8_t* planes[4] = { img.rgba, NULL, NULL, NULL };
    int strides[4] = { img.width * 4, 0, 0, 0 };
    bool ok = rgb && scale_cover(planes, strides, AV_PIX_FMT_RGBA, img.width, img.height, dw, dh, rgb) &&
              write_ppm_atomic(path, rgb, dw, dh);
    free(rgb);
    om_still_image_free(&img);
    return ok;
}

// The decoded frame on screen: the one its cache entry holds (NV12), or the
// last one VideoProc converted.
static const AVFrame* shown_frame(App* app) {
    if (app->last_frame) return app->last_frame;
    if (app->path == OM_VD_PATH_EGL && om_vd_egl_newest(&app->egl)) return om_vd_egl_newest(&app->egl);
    OmVdCacheEntry* e = om_vd_cache_find_buffer(&app->cache, app->current_buf);
    return e && e->frame ? (const AVFrame*)e->frame : NULL;
}

static bool snapshot(App* app, const char* path) {
    int dw, dh;
    snapshot_size(app, &dw, &dh);
    if (dw <= 0 || dh <= 0 || (int64_t)dw * dh > 64LL * 1024 * 1024) return false;
    if (app->still_on_parent) return snapshot_still(app, path, dw, dh);
    if (!shown_frame(app) && app->unloaded) {
        // The decoder was let go while hidden: bring it back for the frame it showed.
        if (!decoder_reload(app)) return false;
        for (int i = 0; i < 512 && !app->last_frame; i++) {
            AVFrame* f = NULL;
            double raw = 0, dur = 0;
            if (decode_next(app, &f, &raw, &dur) != 1) break;
            if (app->skip_until_raw >= 0 && raw + dur * 0.5 < app->skip_until_raw) {
                frame_put(app, &f);
                continue;
            }
            app->skip_until_raw = -1;
            app->pending = f;
            app->pending_raw = raw;
            app->pending_dur = dur;
            app->pending_pts = om_vd_loop_map(&app->lclock, raw, dur);
            app->last_frame = av_frame_clone(f);
        }
        app->paused_since = now_mono();
    }
    const AVFrame* shown = shown_frame(app);
    if (!shown) return false;
    AVFrame* sw = av_frame_alloc();
    if (!sw) return false;
    bool ok = false;
    // A software frame (Path D) is read as it is.
    int tr = shown->hw_frames_ctx ? av_hwframe_transfer_data(sw, shown, 0) : av_frame_ref(sw, shown);
    if (tr >= 0) {
        uint8_t* rgb = malloc((size_t)dw * (size_t)dh * 3);
        int vw = shown->width, vh = shown->height;
        const uint8_t* planes[4] = { sw->data[0], sw->data[1], sw->data[2], sw->data[3] };
        int strides[4] = { sw->linesize[0], sw->linesize[1], sw->linesize[2], sw->linesize[3] };
        ok = rgb && scale_cover(planes, strides, (enum AVPixelFormat)sw->format, vw, vh, dw, dh, rgb) &&
             write_ppm_atomic(path, rgb, dw, dh);
        free(rgb);
    }
    av_frame_free(&sw);
    return ok;
}

// ------------------------------------------------------------------ IPC

static bool ipc_init(App* app) {
    app->ipc_fd = -1;
    for (int i = 0; i < MAX_IPC_CLIENTS; i++) app->clients[i].fd = -1;
    if (!app->socket_path[0]) return true;
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    size_t slen = strlen(app->socket_path);
    if (slen >= sizeof(addr.sun_path)) return false;
    struct stat st;
    if (lstat(app->socket_path, &st) == 0) {
        if (!S_ISSOCK(st.st_mode)) {
            fprintf(stderr, PROG ": refusing to overwrite non-socket %s\n", app->socket_path);
            return false;
        }
        unlink(app->socket_path);
    }
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    memcpy(addr.sun_path, app->socket_path, slen + 1);
    mode_t old = umask(0077);
    int rc = bind(fd, (struct sockaddr*)&addr, sizeof(addr));
    umask(old);
    if (rc != 0 || listen(fd, MAX_IPC_CLIENTS) != 0) {
        close(fd);
        return false;
    }
    app->ipc_fd = fd;
    app->ipc_bound = true;
    return true;
}

static void ipc_send(IpcClient* c, const char* line) {
    if (c->fd < 0) return;
    struct iovec iov[2] = { { (void*)line, strlen(line) }, { (void*)"\n", 1 } };
    struct msghdr h = { .msg_iov = iov, .msg_iovlen = 2 };
    (void)sendmsg(c->fd, &h, MSG_NOSIGNAL);
}

static void status_json(App* app, char* out, size_t out_sz) {
    // During an intro the media this process owns is the loop that follows it.
    char media[PATH_MAX * 2], intro[PATH_MAX * 2];
    json_escape(app->in_intro ? app->loop_path : app->video_path, media, sizeof(media));
    json_escape(app->in_intro ? app->intro_path : "", intro, sizeof(intro));
    int outs = 0, vis = 0;
    for (Output* o = app->outputs; o; o = o->next) {
        if (!o->configured || o->closed) continue;
        outs++;
        vis += output_visible(o);
    }
    bool paused = !decode_wanted(app) || app->stalled || app->unloaded;
    double fps = app->vid_fps / (app->divisor > 0 ? app->divisor : 1);
    snprintf(out, out_sz,
             "{\"ok\":true,\"status\":\"ok\",\"kind\":\"video\",\"has_transition\":%s,\"backend\":\"vdirect\",\"path\":\"%s\",\"media\":\"%s\","
             "\"ready\":%s,\"paused\":%s,\"user_paused\":%s,\"still_paused\":%s,\"occluded\":%s,"
             "\"occlusion_paused\":%s,\"unloaded\":%s,\"battery_paused\":%s,\"stalled\":%s,\"eof\":%s,"
             "\"width\":%d,\"height\":%d,\"video_width\":%d,\"video_height\":%d,\"fps\":%.3f,"
             "\"pts\":%.3f,\"time_pos\":%.3f,\"loops\":%d,\"pool\":%d,\"slim_pool\":%s,\"nv12_ext\":%s,\"downscaled\":%s,"
             "\"outputs\":%d,\"visible_outputs\":%d,\"frames\":%" PRIu64 ",\"device\":\"%s\","
             "\"in_intro\":%s,\"intro\":\"%s\",\"pc_bytes\":%zu,\"pc_budget\":%zu,\"pc_complete\":%s,"
             "\"retire_slots\":%d,\"extra_surfaces\":%d,\"yuv_matrix\":\"%s\",\"yuv_range\":\"%s\","
             "\"hdr_output\":%s,\"hdr_yuv_cm\":%s,\"decoder\":\"%s\",\"preview\":%s,\"audio\":\"%s\"}",
             app->fade_kind != FADE_NONE ? "true" : "false",
             om_vd_status_path_name(app->path, app->nv12_stock), media, app->first_frame_shown || app->still_on_parent ? "true" : "false",
             paused ? "true" : "false", app->user_paused ? "true" : "false",
             app->still_paused || (app->battery_paused && app->battery_mode == BAT_POSTER) ? "true" : "false",
             app->occluded ? "true" : "false", app->occluded ? "true" : "false", app->unloaded ? "true" : "false",
             app->battery_paused ? "true" : "false", app->stalled ? "true" : "false", app->eof_hold ? "true" : "false",
             app->vid_w, app->vid_h, app->vid_w, app->vid_h, fps, app->last_pts, app->last_raw, app->lclock.passes,
             app->pool_size, app->slim_pool_used ? "true" : "false", app->nv12_ext ? "true" : "false",
             app->downscaled ? "true" : "false", outs, vis, app->presented, app->va_node,
             app->in_intro ? "true" : "false", intro, app->pc_bytes, app->pc_budget,
             app->pc_complete ? "true" : "false", om_vd_retire_cap(&app->retiring), app->extra_surfaces,
             app->yuv_matrix[0] ? app->yuv_matrix : "auto", app->yuv_range[0] ? app->yuv_range : "auto",
             app->hdr_output ? "true" : "false", app->hdr_yuv_cm != 0 ? "true" : "false",
             app->sw_decode ? "software" : "vaapi", app->preview ? "true" : "false",
             om_vd_audio_state_name(app->audio.state));
}

// Ends a crossfade in flight, and lets go of a held still, for a load.
static void fade_cancel(App* app) {
    if (app->fade_kind != FADE_NONE) {
        for (Output* o = app->outputs; o; o = o->next) sub_destroy(o);
        app->fade_kind = FADE_NONE;
        arm_timer_periodic(app->tfd_fade, 0);
    }
    // A still on the parent surface stays there until the new video's
    // frame 1 replaces it; its buffer goes with the next still or at exit.
    // Any other (a fade's, now gone with its sub-surfaces, or one decoded
    // ahead for an ending) is not shown anywhere: it goes now.
    bool still_shown = false;
    for (Output* o = app->outputs; o; o = o->next) still_shown |= app->still.buf && o->shown == app->still.buf;
    if (!app->still_on_parent && !still_shown && app->still.buf) still_drop(app);
    app->still_on_parent = false;
    app->still_paused = false;
    app->to_still[0] = '\0';
    app->to_still_started = false;
    app->fade_exit_after = false;
}

// {"cmd":"load"}: another clip (after an optional intro) in this process,
// on the same surfaces, under the frame on screen: no unit restart, no
// black, no still. Both files are checked before anything changes; a
// failure after the old decoder went brings the previous clip back.
static const char* media_load(App* app, const char* path, const char* intro, bool loop) {
    char play[PATH_MAX], intro_play[PATH_MAX];
    bool gif = false, intro_gif = false;
    AVFormatContext *fmt = NULL, *intro_fmt = NULL;
    const char* err = media_prepare(app, path, play, sizeof(play), &gif, intro[0] ? NULL : &fmt);
    if (!err && intro[0]) err = media_prepare(app, intro, intro_play, sizeof(intro_play), &intro_gif, &intro_fmt);
    if (err) {
        avformat_close_input(&fmt);
        avformat_close_input(&intro_fmt);
        return err;  // nothing changed: the current clip plays on
    }
    char prev[PATH_MAX];
    copy_path(prev, sizeof(prev), app->in_intro ? app->loop_path : app->video_path);
    bool prev_loop = app->loop, prev_once = app->once, prev_keep = app->keep_open;
    fade_cancel(app);
    app->loop = loop;
    app->once = !loop;
    if (!loop) app->keep_open = true;  // a loaded clip played once holds its last frame
    if (intro[0]) {
        copy_path(app->intro_path, sizeof(app->intro_path), intro);
        copy_path(app->loop_path, sizeof(app->loop_path), path);
        err = media_swap(app, intro, intro_play, intro_gif, true, intro_fmt);  // the loop is opened at its turn
    } else {
        app->intro_path[0] = '\0';
        err = media_swap(app, path, play, gif, false, fmt);
    }
    if (err) {
        fprintf(stderr, PROG ": load failed (%s); back to %s\n", err, prev);
        app->loop = prev_loop;
        app->once = prev_once;
        app->keep_open = prev_keep;
        app->in_intro = false;
        bool pgif = false;
        AVFormatContext* pfmt = NULL;
        if (!prev[0] || media_prepare(app, prev, play, sizeof(play), &pgif, &pfmt) ||
            media_swap(app, prev, play, pgif, false, pfmt))
            fprintf(stderr, PROG ": %s cannot play again either: holding the last frame\n", prev);
        app->need_rebase = true;
        return err;
    }
    app->need_rebase = true;
    // Paused (by the user, or on the battery poster): frame 1 still shows.
    if (app->user_paused || app->battery_paused) {
        bool up = app->user_paused, bp = app->battery_paused;
        app->user_paused = app->battery_paused = false;
        video_tick(app);
        app->user_paused = up;
        app->battery_paused = bp;
        if (up || bp) app->paused_since = now_mono();
    }
    return NULL;
}

static void ipc_line(App* app, IpcClient* c, const char* line) {
    const char* root = json_ws(line);
    if (!*root) return;
    char cmd[64];
    const char* v = *root == '{' ? json_key(root, "cmd") : NULL;
    if (!v || !json_string(v, cmd, sizeof(cmd))) {
        ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"missing cmd\"}");
        return;
    }
    if (!strcmp(cmd, "status")) {
        char reply[PATH_MAX * 4 + 1024];
        status_json(app, reply, sizeof(reply));
        ipc_send(c, reply);
    } else if (!strcmp(cmd, "snapshot")) {
        char path[PATH_MAX];
        const char* vp = json_key(root, "path");
        if (!vp || !json_string(vp, path, sizeof(path)) || path[0] != '/') {
            ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"invalid absolute path\"}");
            return;
        }
        if (snapshot(app, path)) {
            char esc[PATH_MAX * 2], reply[PATH_MAX * 2 + 128];
            json_escape(path, esc, sizeof(esc));
            snprintf(reply, sizeof(reply), "{\"ok\":true,\"status\":\"ok\",\"path\":\"%s\"}", esc);
            ipc_send(c, reply);
        } else {
            ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"snapshot failed\"}");
        }
    } else if (!strcmp(cmd, "fade-to-still")) {
        char path[PATH_MAX];
        const char* vp = json_key(root, "path");
        if (!vp || !json_string(vp, path, sizeof(path)) || path[0] != '/' || access(path, R_OK) != 0) {
            ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"invalid image path\"}");
            return;
        }
        int ms = 350;
        const char* vm = json_key(root, "ms");
        if (vm) {
            long p = strtol(vm, NULL, 10);
            if (p >= 0 && p <= 10000) ms = (int)p;
        }
        app->fade_exit_after = false;
        if (app->still_paused && app->still_on_parent) {
            // Already on a still: show the new one in its place.
            if (still_load(app, path)) ipc_send(c, "{\"ok\":true,\"status\":\"ok\",\"fading\":false}");
            else ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"failed to decode still\"}");
            return;
        }
        if (app->fade_kind != FADE_NONE) {
            for (Output* o = app->outputs; o; o = o->next) sub_destroy(o);
            app->fade_kind = FADE_NONE;
        }
        app->still_on_parent = false;
        if (begin_to_still(app, path, ms)) ipc_send(c, "{\"ok\":true,\"status\":\"ok\",\"fading\":true}");
        else ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"failed to decode still\"}");
    } else if (!strcmp(cmd, "pause")) {
        if (!app->user_paused) app->paused_since = now_mono();  // the decoder goes after UNLOAD_AFTER_S
        app->user_paused = true;
        app->house_wanted = true;
        ipc_send(c, "{\"ok\":true,\"status\":\"ok\",\"paused\":true}");
    } else if (!strcmp(cmd, "resume")) {
        app->user_paused = false;
        app->need_rebase = true;
        if (app->still_paused) resume_from_still(app);
        else if (app->unloaded && !app->occluded && !app->battery_paused) decoder_reload(app);
        app->tick_wanted = true;
        ipc_send(c, "{\"ok\":true,\"status\":\"ok\",\"paused\":false}");
    } else if (!strcmp(cmd, "load")) {
        char path[PATH_MAX], intro[PATH_MAX] = "";
        const char* vp = json_key(root, "path");
        if (!vp || !json_string(vp, path, sizeof(path)) || path[0] != '/' || access(path, R_OK) != 0) {
            ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"invalid media path\"}");
            return;
        }
        const char* vi = json_key(root, "intro");
        if (vi && *json_ws(vi) == '"' &&
            (!json_string(vi, intro, sizeof(intro)) || (intro[0] && (intro[0] != '/' || access(intro, R_OK) != 0)))) {
            ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"invalid intro path\"}");
            return;
        }
        const char* vl = json_key(root, "loop");
        bool loop = !(vl && !strncmp(json_ws(vl), "false", 5));
        const char* err = media_load(app, path, intro, loop);
        if (err) {
            char esc[1024], reply[1200];
            json_escape(err, esc, sizeof(esc));
            snprintf(reply, sizeof(reply), "{\"ok\":false,\"status\":\"error\",\"error\":\"%s\"}", esc);
            ipc_send(c, reply);
        } else {
            ipc_send(c, "{\"ok\":true,\"status\":\"ok\"}");
        }
    } else if (!strcmp(cmd, "quit")) {
        ipc_send(c, "{\"ok\":true,\"status\":\"ok\"}");
        app->quit = true;
    } else {
        ipc_send(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"unknown cmd\"}");
    }
}

static void ipc_accept(App* app) {
    for (;;) {
        int fd = accept4(app->ipc_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd < 0) return;
        int slot = -1;
        for (int i = 0; i < MAX_IPC_CLIENTS && slot < 0; i++)
            if (app->clients[i].fd < 0) slot = i;
        if (slot < 0) {
            close(fd);
            continue;
        }
        app->clients[slot] = (IpcClient){ .fd = fd, .generation = ++app->ipc_gen };
    }
}

static void ipc_drain(App* app, IpcClient* c) {
    for (;;) {
        if (c->len >= sizeof(c->buf) - 1) c->len = 0;
        ssize_t n = recv(c->fd, c->buf + c->len, sizeof(c->buf) - 1 - c->len, 0);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (n <= 0) {
            if (c->len > 0) {
                c->buf[c->len] = '\0';
                ipc_line(app, c, c->buf);
            }
            close(c->fd);
            c->fd = -1;
            c->len = 0;
            return;
        }
        c->len += (size_t)n;
        c->buf[c->len] = '\0';
        char* start = c->buf;
        char* nl;
        while ((nl = strchr(start, '\n'))) {
            *nl = '\0';
            if (nl > start && nl[-1] == '\r') nl[-1] = '\0';
            ipc_line(app, c, start);
            start = nl + 1;
        }
        size_t rem = c->len - (size_t)(start - c->buf);
        memmove(c->buf, start, rem);
        c->len = rem;
    }
}

// ------------------------------------------------------------------ Probe (headless)

static const char* fourcc_str(uint32_t f, char out[5]) {
    for (int i = 0; i < 4; i++) {
        char c = (char)((f >> (8 * i)) & 0xff);
        out[i] = isprint((unsigned char)c) ? c : '?';
    }
    out[4] = '\0';
    return out;
}

// Decodes the first frame and exports it the way playback would, without a
// compositor: what a machine's driver can do, as one JSON line.
static int run_probe(App* app) {
    const char* err = decoder_open(app, 0);
    AVFrame* f = NULL;
    double raw, dur;
    int r = err ? -1 : decode_next(app, &f, &raw, &dur);
    if (!err && r != 1) err = "no frame decoded";
    if (err) {
        printf("{\"ok\":false,\"error\":\"%s\",\"device\":\"%s\"}\n", err, app->va_node);
        fflush(stdout);
        _exit(1);
    }
    VASurfaceID sid = (VASurfaceID)(uintptr_t)f->data[3];
    vaSyncSurface(app->va, sid);
    VADRMPRIMESurfaceDescriptor d;
    bool composed = false;
    bool exp = export_surface(app, sid, &d, &composed);
    PlaneLayout pl;
    bool lay = exp && desc_layout(&d, &pl, 0);
    char fc[5] = "none";
    if (lay) fourcc_str(pl.fmt, fc);
    uint64_t mod = exp && d.num_objects ? d.objects[0].drm_format_modifier : 0;
    int layers = exp ? (int)d.num_layers : 0;
    if (exp) close_desc(&d);
    bool vpp = vpp_init(app, false);
    bool vpp_exp = false;
    uint64_t vpp_mod = 0;
    if (vpp && vpp_convert(app, f, 0)) {
        VADRMPRIMESurfaceDescriptor vd;
        if (export_surface(app, app->vpp_surf[0], &vd, NULL)) {
            vpp_exp = true;
            vpp_mod = vd.num_objects ? vd.objects[0].drm_format_modifier : 0;
            close_desc(&vd);
        }
    }
    const char* vendor = vaQueryVendorString(app->va);
    char vesc[256];
    json_escape(vendor ? vendor : "", vesc, sizeof(vesc));
    printf("{\"ok\":%s,\"device\":\"%s\",\"driver\":\"%s\",\"codec\":\"%s\",\"width\":%d,\"height\":%d,"
           "\"surface_width\":%u,\"surface_height\":%u,\"pool\":%d,\"slim_pool\":%s,\"export\":\"%s\","
           "\"fourcc\":\"%s\",\"modifier\":\"0x%016" PRIx64 "\",\"layers\":%d,\"vpp\":%s,\"vpp_export\":%s,"
           "\"vpp_modifier\":\"0x%016" PRIx64 "\"}\n",
           lay ? "true" : "false", app->va_node, vesc, avcodec_get_name(app->codec_id), f->width, f->height,
           exp ? d.width : 0u, exp ? d.height : 0u, app->pool_size, app->slim_pool_used ? "true" : "false",
           !exp ? "none" : composed ? "composed" : "separate", fc, mod, layers, vpp ? "true" : "false",
           vpp_exp ? "true" : "false", vpp_mod);
    fflush(stdout);
    _exit(lay ? 0 : 1);  // no driver teardown: see app_cleanup
}

// --check <video>: whether this engine plays the file, without a display or
// a GPU: the container opens and its video codec has a decoder here
// (VAAPI's codecs are named by id, no device is opened). One summary line on
// stdout; 0 when it plays, 1 otherwise (the reason on stderr).
static int run_check(App* app) {
    if (path_is_gif(app->video_path) && !gif_native()) {
        if (access(app->video_path, R_OK) != 0) {
            fprintf(stderr, PROG ": check: %s: cannot open media\n", app->video_path);
            return 1;
        }
        printf("ok codec=gif decode=software (cached H.264 copy) audio=none\n");
        return 0;
    }
    bool has_audio = false;
    const char* err = media_open(app, &has_audio);
    if (err) {
        fprintf(stderr, PROG ": check: %s: %s\n", app->video_path, err);
        return 1;
    }
    char acodec[32] = "none";
    bool audio_ok = !has_audio || om_vd_audio_codec_ok(app->fmt, acodec, sizeof(acodec));
    bool hw = codec_hw_supported(app->codec_id), sw = codec_sw_supported(app->codec_id);
    printf("ok codec=%s size=%dx%d fps=%.3f decode=%s%s audio=%s%s\n", avcodec_get_name(app->codec_id), app->vid_w,
           app->vid_h, app->vid_fps, hw && sw ? "vaapi,software" : hw ? "vaapi" : "software", app->pq ? " hdr=pq" : "",
           acodec, audio_ok ? "" : "(no decoder: libmpv)");
    fflush(stdout);
    avformat_close_input(&app->fmt);
    return 0;
}

// ------------------------------------------------------------------ Main

static void usage(FILE* f) {
    fprintf(f,
            "Usage: " PROG " [options] <video>\n"
            "Video wallpaper, screensaver and carousel preview without libmpv: VAAPI dmabufs (NV12, VideoProc),\n"
            "EGL loaded on demand, or software decode into wl_shm; sound through PipeWire (loaded on demand).\n\n"
            "  --output <name|all>       Output to cover (default: all)\n"
            "  --layer <background|bottom|top|overlay>\n"
            "  --namespace <ns>          Layer-shell namespace\n"
            "  --mute                    No audio: no audio library is ever loaded (without it, a clip's sound\n"
            "                            plays through PipeWire, or muted when PipeWire is not there)\n"
            "  --screensaver             Overlay layer with the keyboard, never paused for occlusion or battery;\n"
            "                            muted unless OMARCHY_AMBIENT_SETTING_AUDIO=on\n"
            "  --preview [<skew>]        The selector's live preview: a slanted box on the overlay layer;\n"
            "                            a left click prints \"click\", stdin EOF exits\n"
            "  --preview-rect x,y,w,h    The box on the output, in logical pixels\n"
            "  --preview-skew <N>        Its slant in pixels (also --preview's argument)\n"
            "  --loop | --once           Loop (default) or play once\n"
            "  --keep-open               With --once: hold the last frame\n"
            "  --fps <N>                 Cap the frame rate (an integer divisor of the video's)\n"
            "  --on-battery <mode>       full | 20fps | poster | off\n"
            "  --from-still <path>       Crossfade from this still into the video\n"
            "  --fade-ms <ms>            Its duration (default 300)\n"
            "  --to-still <path>         With --once: crossfade into this still at the end\n"
            "  --to-fade-ms <ms>         Its duration (default 750)\n"
            "  --intro <path>            Play this clip once first; <video> then loops on, gapless,\n"
            "                            under the intro's last frame (no still or black between)\n"
            "  --socket <path>           JSON-lines control socket (status, snapshot, fade-to-still,\n"
            "                            pause, resume, load, quit)\n"
            "  --low-ram                 Fewer spare decode surfaces (automatic with 2.5 GiB of RAM or less)\n"
            "  --backend <auto|nv12|vpp|egl|shm>\n"
            "                            Presentation path (env OMARCHY_AMBIENT_VDIRECT_PATH)\n"
            "  --hwdec <no|auto|vaapi>   omarchy-ambient-video's option: no = --backend shm, others = auto\n"
            "  --no-fallback             Exit 75 instead of running omarchy-ambient-video\n"
            "                            (which runs only for PQ, a video or audio codec nothing here decodes,\n"
            "                            or with OMARCHY_AMBIENT_ALLOW_MPV_FALLBACK=1); a sound that cannot\n"
            "                            play here then plays muted\n"
            "  --check <video>           Whether this engine plays the file (no display, no GPU): one line, exit 0/1\n"
            "  --probe <video>           Decode and export one frame headlessly; print JSON\n"
            "  -h, --help\n");
}

// --hwdec, omarchy-ambient-video's option, as a backend request: software
// decoding ("no") is Path D; any hardware or automatic choice is the ladder.
static int om_vd_hwdec_backend(const char* v) {
    if (!v) return OM_VD_REQ_AUTO;
    const char* sw[] = { "no", "none", "sw", "software", "false", "0", "off" };
    for (size_t i = 0; i < sizeof(sw) / sizeof(sw[0]); i++)
        if (!strcasecmp(v, sw[i])) return OM_VD_REQ_SHM;
    return OM_VD_REQ_AUTO;
}

static uint32_t parse_layer(const char* s) {
    if (!strcmp(s, "background")) return ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
    if (!strcmp(s, "top")) return ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    if (!strcmp(s, "overlay")) return ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    return ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
}

static void app_cleanup(App* app) {
    for (int i = 0; i < MAX_IPC_CLIENTS; i++)
        if (app->clients[i].fd >= 0) close(app->clients[i].fd);
    if (app->ipc_fd >= 0) close(app->ipc_fd);
    if (app->ipc_bound) unlink(app->socket_path);
    if (app->hypr_fd >= 0) close(app->hypr_fd);
    if (app->dpy) {
        // The surfaces go first, so the compositor unmaps them at once (and
        // resetting `ambient yuv` below never re-imports the outgoing frame).
        // The decoder and the VAAPI device are left to process exit: some
        // drivers' teardown (NVIDIA's CUDA-backed one) can block, and a
        // wallpaper must stop when told.
        for (Output* o = app->outputs; o; o = o->next) output_destroy_surfaces(o);
        wl_display_flush(app->dpy);
        wl_display_disconnect(app->dpy);
        app->dpy = NULL;
    }
    hypr_reset_all_yuv(app);
}

// A transcode was cut short by SIGTERM/SIGINT: nothing is on screen yet, so
// the wallpaper simply stops.
static void exit_interrupted(App* app) {
    fprintf(stderr, PROG ": stopped while preparing the video\n");
    app_cleanup(app);
    fflush(NULL);
    _exit(0);
}

// ------------------------------------------------------------------ Media: open, prepare, swap

// On low-RAM machines (<= 2.5 GiB), decoding raw 4K (3840x2720, pool=20)
// onto a 1080p display consumes ~450-890 MiB of RAM/Shmem/Swap and starves
// the system. Prepare/reuse a display-sized H.264 copy in the LRU cache
// (hardware VAAPI encode first, ~9 MiB PSS and 0 swap on playback). An
// intro is a one-shot clip here, whatever the loop after it is. NULL, or
// why the container that was open could not be opened again.
// The selector's --preview never starts a transcode (its box must come up
// at once), but takes a copy the wallpaper already left in the cache: a 4K
// clip previews from its display-sized H.264 at no cost.
static const char* adopt_downscaled(App* app, const char* cached) {
    avformat_close_input(&app->fmt);
    char prev[PATH_MAX];
    copy_path(prev, sizeof(prev), app->play_path);
    snprintf(app->play_path, sizeof(app->play_path), "%s", cached);
    const char* reopen_err = media_open(app, NULL);
    if (!reopen_err) {
        app->downscaled = true;
        return NULL;
    }
    avformat_close_input(&app->fmt);
    copy_path(app->play_path, sizeof(app->play_path), prev);
    return media_open(app, NULL) != NULL ? reopen_err : NULL;
}

static const char* maybe_downscale(App* app) {
    if (getenv("OMARCHY_AMBIENT_VDIRECT_NO_DOWNSCALE")) return NULL;
    bool once = app->once || app->in_intro;
    int ow = 0, oh = 0, tw = 0, th = 0;
    largest_output_px(app, &ow, &oh);
    if (app->preview) {
        char cached[PATH_MAX], src[PATH_MAX];
        copy_path(src, sizeof(src), app->play_path[0] ? app->play_path : app->video_path);
        if (app->allow_4k || !om_vd_downscale_size(app->vid_w, app->vid_h, ow, oh, &tw, &th) ||
            !om_transcode_downscale_cache_path(src, tw, th, cached, sizeof(cached)) || !om_file_is_ready(cached))
            return NULL;
        return adopt_downscaled(app, cached);
    }
    if (app->allow_4k || !om_vd_downscale_size(app->vid_w, app->vid_h, ow, oh, &tw, &th)) return NULL;
    bool sw_only = app->backend_req == OM_VD_BACKEND_SHM || app->hw_failed ||
                   !codec_hw_supported(app->codec_id) || (!app->hw_dev && !open_hw_device(app));
    bool want = om_vd_should_downscale(app->low_ram || sw_only, app->allow_4k, once, app->vid_w, app->vid_h, ow, oh, &tw, &th);
    char cached[PATH_MAX];
    // The source: the GIF's transcode when there is one, else the file.
    char src[PATH_MAX];
    copy_path(src, sizeof(src), app->play_path[0] ? app->play_path : app->video_path);
    if (!want && (app->low_ram || sw_only) && !app->allow_4k && once && om_vd_downscale_size(app->vid_w, app->vid_h, ow, oh, &tw, &th) &&
        om_transcode_downscale_cache_path(src, tw, th, cached, sizeof(cached)) && om_file_is_ready(cached)) {
        want = true;  // already cached for this intro: free 0 ms hit
    }
    if (!want) return NULL;
    // h264_vaapi only where the driver encodes H.264: a decode-only one
    // would fail it after an ffmpeg fork, before libx264 runs. On explicit
    // SHM (NVIDIA-only) or after VAAPI failure, never touch VAAPI/DRM.
    const char* va_hint = (app->backend_req != OM_VD_BACKEND_SHM && !app->hw_failed && (app->hw_dev || open_hw_device(app)) && va_can_encode_h264(app)) ? app->va_node : NULL;
    bool stopped = false;
    if (om_transcode_prepare_downscale_stop(src, tw, th, va_hint, app->sfd, &stopped, cached, sizeof(cached))) {
        return adopt_downscaled(app, cached);
    } else if (stopped) {
        exit_interrupted(app);
    }
    return NULL;
}

// Decodes frame 1 into `pending` (and its colours into the YUV hint, a
// PQ/HLG transfer into app->pq). NULL, or why not.
static const char* prime_decode(App* app) {
    if (app->pending) return NULL;
    AVFrame* f = NULL;
    double raw = 0, dur = 0;
    int r = decode_next(app, &f, &raw, &dur);
    if (r != 1 && !app->sw_decode && app->slim_pool_used) {
        fprintf(stderr, PROG ": frame 1 failed with the right-sized pool (%d surfaces: %s); the library's pool\n",
                app->pool_size, r < 0 ? av_err2str(r) : "no frame");
        app->slim_pool_failed = true;
        decoder_close(app);
        const char* err = decoder_open(app, 0);
        r = err ? -1 : decode_next(app, &f, &raw, &dur);
    }
    if (r != 1) return app->sw_decode ? "the first frame could not be decoded" : "VAAPI could not decode the first frame";
    if (!app->sw_decode) vaSyncSurface(app->va, (VASurfaceID)(uintptr_t)f->data[3]);
    OmVdRect vis = om_vd_visible_rect(f->width, f->height, f->crop_left, f->crop_top);
    app_update_yuv_hint(app, f->colorspace, f->color_range, (int)vis.w, (int)vis.h);
    if (om_vd_is_pq_trc((int)f->color_trc)) app->pq = true;
    app->pending = f;
    app->pending_raw = raw;
    app->pending_dur = dur;
    app->pending_pts = om_vd_loop_map(&app->lclock, raw, dur);
    app->frame_index = 1;
    return NULL;
}

// What the ladder (om_vd_choose_path2) knows of this machine and clip.
// Colours come from frame 1 once it is decoded, from the container before.
static void path_inputs(App* app, OmVdPathIn* in) {
    memset(in, 0, sizeof(*in));
    in->req = app->backend_req;
    bool hw_codec = codec_hw_supported(app->codec_id);
    if (hw_codec && !app->hw_failed && app->backend_req != OM_VD_REQ_SHM && !app->hw_dev && !open_hw_device(app))
        app->hw_failed = true;  // no VAAPI device (never NVIDIA's): asked once per clip
    in->hw_ok = hw_codec && !app->hw_failed && app->backend_req != OM_VD_REQ_SHM && app->hw_dev && app->va;
    const AVFrame* f = app->pending;
    int cs = f ? (int)f->colorspace : app->yuv_colorspace;
    int range = f ? (int)f->color_range : app->yuv_color_range;
    int h = f ? f->height : app->vid_h;
    bool full = range == AVCOL_RANGE_JPEG;
    bool bt2020 = cs == AVCOL_SPC_BT2020_NCL || cs == AVCOL_SPC_BT2020_CL;
    bool bg_layer = app->layer <= ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
    in->nv12_ext = app->nv12_ext && bg_layer;
    in->compositor_nv12 =
        app->dmabuf && (fmt_advertised(app, DRMF_NV12) || (in->nv12_ext && app->yuv_create_immed));
    in->hdr_out = app->hdr_output;
    in->hdr_yuv_cm = app->hdr_yuv_cm;
    in->pq = app->pq;
    in->preview = app->preview;
    in->vpp_ok = in->hw_ok && app->dmabuf && fmt_advertised(app, DRMF_XRGB8888) && vpp_supported(app);
    in->prefer_vpp_for_yuv = om_vd_prefer_vpp_for_yuv(app->backend_req, full, bt2020, in->vpp_ok, app->yuv_overrides);
    in->stock_color_ok = om_vd_stock_nv12_color_ok(cs, range, h);
    in->egl_ok = in->hw_ok && !app->egl_failed && !getenv("OMARCHY_AMBIENT_VDIRECT_NO_EGL");
    in->shm_ok = app->shm != NULL;
    in->sw_ok = codec_sw_supported(app->codec_id);
    in->has_audio = app->has_audio;
    // Sound plays here (vdirect_audio.h) or the clip plays muted: never a
    // reason to leave the ladder for libmpv any more.
    in->muted = true;
}

// Why no rung is left; PQ and a codec nothing here decodes are what
// omarchy-ambient-video is for (app->mpv_wanted).
static const char* path_none_reason(App* app, const OmVdPathIn* in, char* why, size_t why_sz) {
    if (app->backend_req == OM_VD_REQ_AUTO) {
        if (in->pq) {
            app->mpv_wanted = true;
            return "a PQ/HLG (HDR) clip needs ambient.so's NV12 path";
        }
        if (!in->hw_ok && !in->sw_ok) {
            app->mpv_wanted = true;
            snprintf(why, why_sz, "no decoder for %s here (VAAPI or software)", avcodec_get_name(app->codec_id));
            return why;
        }
        snprintf(why, why_sz, "no presentation path left (%.300s)", app->diag[0] ? app->diag : "none applies");
        return why;
    }
    snprintf(why, why_sz, "the %s backend is unavailable here (%.300s)", om_vd_path_name(app->backend_req),
             app->diag[0] ? app->diag : "not supported");
    return why;
}

// Makes the compositor (or EGL) take frame 1 on path p. False, with
// app->diag, when this rung cannot show the clip.
static bool path_prepare(App* app, int p) {
    AVFrame* f = app->pending;
    app->diag[0] = '\0';
    if (!f) return false;
    switch (p) {
        case OM_VD_PATH_NV12: {
            VASurfaceID sid = (VASurfaceID)(uintptr_t)f->data[3];
            if (om_vd_cache_find(&app->cache, sid)) return true;
            OmVdRect vis = om_vd_visible_rect(f->width, f->height, f->crop_left, f->crop_top);
            VADRMPRIMESurfaceDescriptor d;
            if (!export_surface(app, sid, &d, NULL)) {
                snprintf(app->diag, sizeof(app->diag), "export: vaExportSurfaceHandle refused decoded surface %u",
                         (unsigned)sid);
                return false;
            }
            int bw = (int)d.width, bh = (int)d.height;
            om_vd_dmabuf_dims((int)d.width, (int)d.height, vis, &bw, &bh);
            uint64_t ino = d.num_objects ? fd_ino(d.objects[0].fd) : 0;
            // A' on a stock compositor: desc_to_buffer validates the pair
            // with a create/created round trip before any create_immed.
            struct wl_buffer* buf = desc_to_buffer(app, &d, bw, bh, 0, NULL, NULL);
            close_desc(&d);
            if (!buf) return false;
            app->coded_w = bw;
            app->coded_h = bh;
            app->cache_hw_frames = f->hw_frames_ctx ? (const void*)f->hw_frames_ctx->data : NULL;
            OmVdCacheEntry* e = om_vd_cache_add(&app->cache, sid, buf);
            if (e) e->ino = ino;
            else wl_buffer_destroy(buf);
            return true;
        }
        case OM_VD_PATH_VPP: {
            enum AVPixelFormat sw = frame_sw_format(f);
            // 8-bit NV12 <-> 10-bit P010: a VideoProc context for the new surface format.
            if (app->vpp_ready && app->vpp_sw_valid && sw != AV_PIX_FMT_NONE && app->vpp_sw_fmt != sw)
                vpp_drop_ring(app);
            if (!vpp_init(app, true)) {
                if (!app->diag[0]) snprintf(app->diag, sizeof(app->diag), "VideoProc BGRX surfaces could not be shown");
                return false;
            }
            if (!app->vpp_sw_valid && sw != AV_PIX_FMT_NONE) {
                app->vpp_sw_fmt = sw;
                app->vpp_sw_valid = true;
            }
            return true;
        }
        case OM_VD_PATH_EGL:
            // libEGL and libwayland-egl are loaded here, never before.
            if (!om_vd_egl_init(&app->egl, app->dpy, app->va_node, app->preview, app->diag, sizeof(app->diag))) {
                app->egl_failed = true;
                return false;
            }
            // An import now when a context can be current without a window;
            // otherwise frame 1's draw is the test (video_tick demotes).
            if (app->egl.has_surfaceless && !egl_image_for(app, f)) return false;
            return true;
        case OM_VD_PATH_SHM:
            if (!app->shm) snprintf(app->diag, sizeof(app->diag), "shm: the compositor lacks wl_shm");
            return app->shm != NULL;
        default: return false;
    }
}

// Walks the ladder for the open clip: chooses a rung, opens the decoder it
// needs (VAAPI with a pool sized for it, or software for Path D), decodes
// frame 1, chooses again with frame 1's own colours, and makes the rung take
// it; a rung that cannot is marked failed and the next one tried. Frame 1 is
// left pending. NULL, or why nothing here can play the clip.
static const char* setup_path(App* app) {
    static char why[400];
    for (int guard = 0; guard < 16; guard++) {
        OmVdPathIn in;
        path_inputs(app, &in);
        bool stock = false;
        int p = om_vd_choose_path2(&in, app->rungs_failed, &stock);
        if (p == OM_VD_PATH_NONE) return path_none_reason(app, &in, why, sizeof(why));
        bool want_sw = p == OM_VD_PATH_SHM;
        if (!app->dec || app->sw_decode != want_sw || (app->pool_for_vpp && p != OM_VD_PATH_VPP)) {
            destroy_video_buffers_ex(app, true, p == OM_VD_PATH_VPP);
            if (app->dec) decoder_close(app);
            if (want_sw && app->hw_dev) {
                // Every VAAPI rung failed: the device goes, software from here.
                av_buffer_unref(&app->hw_dev);
                app->va = NULL;
                app->hw_failed = true;
            }
            app->sw_decode = want_sw;
            app->path = p;  // get_format sizes the pool for it
            app->nv12_stock = stock;
            const char* err = decoder_open(app, 0);
            if (!err) err = prime_decode(app);
            if (err) {
                snprintf(app->diag, sizeof(app->diag), "%s", err);
                if (want_sw) app->rungs_failed |= OM_VD_RUNG_SHM;
                else app->hw_failed = true;  // VAAPI cannot decode this clip: software, if anything
                decoder_close(app);
            }
            continue;  // chosen again with frame 1's colours
        }
        if (!app->pending) {
            const char* err = prime_decode(app);
            if (err) {
                snprintf(app->diag, sizeof(app->diag), "%s", err);
                if (want_sw) app->rungs_failed |= OM_VD_RUNG_SHM;
                else app->hw_failed = true;
                decoder_close(app);
            }
            continue;
        }
        if (p != app->path || stock != app->nv12_stock) destroy_video_buffers_ex(app, true, p == OM_VD_PATH_VPP);
        app->path = p;
        app->nv12_stock = stock;
        if (!path_prepare(app, p)) {
            fprintf(stderr, PROG ": the %s path is unavailable (%s)%s\n", om_vd_status_path_name(p, stock),
                    app->diag[0] ? app->diag : "unknown", app->backend_req == OM_VD_REQ_AUTO ? "; trying the next" : "");
            app->rungs_failed |= om_vd_rung_bit(p, stock);
            continue;
        }
        if (p != OM_VD_PATH_VPP && app->vpp_ready) vpp_drop_ring(app);
        hypr_sync_yuv(app);
        return NULL;
    }
    return "the presentation path did not settle";
}

// A clip about to replace the one playing, checked without touching it: a
// GIF gets (or finds) its cached H.264 copy (play; "" otherwise), and the
// container must hold a video stream decoded here (its sound plays here
// too, or the clip plays muted: media_swap).
// keep: where the container goes when it is good, opened and probed, for
// media_swap to take instead of opening the file again (closed otherwise).
static const char* media_prepare(App* app, const char* path, char* play, size_t play_sz, bool* gif,
                                 AVFormatContext** keep) {
    if (keep) *keep = NULL;
    play[0] = '\0';
    *gif = path_is_gif(path);
    if (*gif && !gif_native()) {
        bool stopped = false;
        if (!om_transcode_prepare_gif_interruptible(path, app->sfd, &stopped, play, play_sz)) {
            if (stopped) exit_interrupted(app);
            play[0] = '\0';
            return "the GIF could not be transcoded";
        }
    }
    AVFormatContext* fmt = NULL;
    AVDictionary* opts = NULL;
    av_dict_set(&opts, "protocol_whitelist", "file", 0);
    int rc = avformat_open_input(&fmt, play[0] ? play : path, NULL, &opts);
    av_dict_free(&opts);
    if (rc < 0) return "cannot open media";
    const char* err = NULL;
    if (!header_complete(fmt)) {
        fmt->probesize = 256 * 1024;
        fmt->max_analyze_duration = 500000;
        if (avformat_find_stream_info(fmt, NULL) < 0) err = "cannot read stream info";
    }
    int vs = err ? -1 : av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (!err && vs < 0) err = "no video stream";
    if (!err && !codec_supported(fmt->streams[vs]->codecpar->codec_id))
        err = "codec without a decoder here (VAAPI or software)";
    if (!err && keep) *keep = fmt;
    else avformat_close_input(&fmt);
    return err;
}

// Plays a prepared clip from now on, in place. The frame on screen stays
// latched (its wl_buffer an orphan the compositor keeps until frame 1 of
// the new clip replaces it, then let go in buffer_release), the old decoder
// closes, and the new one opens on the same VAAPI device, presentation path
// and surfaces: no black, no still, no new process. Frame 1 is left pending;
// the caller schedules it. Called with the old decoder still open, so every
// failure here leaves no clip playing: NULL, or why.
// `prepared`, media_prepare's container (or NULL), is taken over whatever
// happens. A VideoProc ring whose size the new clip keeps stays as it is.
static const char* media_swap(App* app, const char* path, const char* play, bool gif, bool intro_phase,
                              AVFormatContext* prepared) {
    frame_put(app, &app->pending);
    destroy_video_buffers_ex(app, true, app->vpp_ready);
    for (Output* o = app->outputs; o; o = o->next) o->video_shown = false;  // frame 1 is damaged in full
    td_reset(app);  // the old clip's tile map (and its analyzer child) must not damage the new one
    decoder_close(app);
    audio_unload(app);
    app->fmt = prepared;
    arm_frame(app, 0);
    malloc_trim(0);
    copy_path(app->video_path, sizeof(app->video_path), path);
    copy_path(app->play_path, sizeof(app->play_path), play ? play : "");
    app->is_gif = gif;
    app->downscaled = false;
    app->in_intro = intro_phase;
    app->eof_hold = false;
    app->stalled = false;
    app->decode_errors = 0;
    app->slim_pool_used = app->slim_pool_failed = false;
    app->coded_w = app->coded_h = 0;
    app->frame_index = 0;
    app->last_raw = app->last_pts = 0;
    om_vd_loop_init(&app->lclock);
    app->rungs_failed = 0;
    app->hw_failed = false;
    app->pq = false;
    bool has_audio = false;
    const char* err = media_open(app, &has_audio);
    app->has_audio = has_audio;
    if (!err) err = maybe_downscale(app);
    if (!err && app->vpp_ready) {
        int ow = 0, oh = 0, tw = 0, th = 0;
        largest_output_px(app, &ow, &oh);
        om_vd_vpp_target_size(app->vid_w, app->vid_h, ow, oh, &tw, &th);
        int old_depth = app->vpp_sw_valid ? pix_fmt_bit_depth(app->vpp_sw_fmt) : 0;
        int new_depth = pix_fmt_bit_depth((enum AVPixelFormat)app->fmt->streams[app->vs]->codecpar->format);
        bool depth_changed = old_depth > 0 && new_depth > 0 && old_depth != new_depth;
        if (tw != app->vpp_w || th != app->vpp_h || depth_changed) vpp_drop_ring(app);
    }
    if (!err) err = setup_path(app);
    if (err) return err;
    audio_open_clip(app, 0, false);  // surfaces exist: a sound that cannot play here is muted
    app->divisor = om_vd_frame_divisor(app->vid_fps, fps_cap(app));
    app->tick_wanted = true;
    return NULL;
}

int main(int argc, char** argv) {
    if (argc == 4 && !strcmp(argv[1], "--analyze-tiles")) return analyze_tiles(argv[2], argv[3]);
    // One process, one decode thread: two malloc arenas are plenty, freed
    // memory goes back to the kernel early, and large blocks (still
    // decodes, packets) are mmapped so they never pin the heap.
    mallopt(M_ARENA_MAX, 2);
    // Frame, fade and housekeeping timers may fire up to 1 ms late: the
    // kernel batches the wakeups with others (a 60 Hz frame is 16.7 ms).
    prctl(PR_SET_TIMERSLACK, 1000000UL, 0, 0, 0);
    mallopt(M_TRIM_THRESHOLD, 64 * 1024);
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
    static App appst;
    App* app = &appst;
    g_app = app;
    app->argc = argc;
    app->argv = argv;
    app->fade_ms = 300;
    app->to_fade_ms = 750;
    app->loop = true;
    app->ipc_fd = -1;
    app->hypr_fd = -1;
    app->uevent_fd = -1;
    app->tfd_frame = app->tfd_house = app->tfd_fade = app->sfd = -1;
    app->vs = -1;
    app->skip_until_raw = -1;
    app->layer = ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
    snprintf(app->ns, sizeof(app->ns), "omarchy-ambient-video");
    snprintf(app->power_path, sizeof(app->power_path), "%s", env_or("OMARCHY_AMBIENT_POWER_SUPPLIES", "/sys/class/power_supply"));
    app->battery_mode = parse_battery_mode(env_or("OMARCHY_AMBIENT_ON_BATTERY", "full"));
    app->backend_req = om_vd_parse_backend(env_or("OMARCHY_AMBIENT_VDIRECT_PATH", "auto"));
    app->td_off = !strcmp(env_or("OMARCHY_AMBIENT_VDIRECT_TILE_DAMAGE", "1"), "0");

    if (app->backend_req < 0) app->backend_req = OM_VD_REQ_AUTO;
    int fps = 0;
    if (parse_int(env_or("OMARCHY_AMBIENT_SETTING_FPS", ""), &fps) && fps > 0) app->user_fps = fps;

    bool probe = false, check = false, backend_set = false;
    int hwdec_req = -1;        // --hwdec, unless --backend says otherwise
    const char* defer = NULL;  // an option only omarchy-ambient-video has
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        bool has = i + 1 < argc;
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            usage(stdout);
            return 0;
        } else if (!strcmp(a, "--output") && has) {
            snprintf(app->output_filter, sizeof(app->output_filter), "%s", argv[++i]);
        } else if (!strcmp(a, "--layer") && has) {
            app->layer = parse_layer(argv[++i]);
            app->layer_set = true;
        } else if (!strcmp(a, "--namespace") && has) {
            snprintf(app->ns, sizeof(app->ns), "%s", argv[++i]);
        } else if (!strcmp(a, "--mute")) {
            app->muted = true;
        } else if (!strcmp(a, "--loop")) {
            app->loop = true;
            app->once = false;
        } else if (!strcmp(a, "--once")) {
            app->once = true;
            app->loop = false;
        } else if (!strcmp(a, "--keep-open")) {
            app->keep_open = true;
        } else if (!strcmp(a, "--low-ram")) {
            app->low_ram = true;
        } else if (!strcmp(a, "--no-fallback")) {
            app->no_fallback = true;
        } else if (!strcmp(a, "--probe")) {
            probe = true;
        } else if (!strcmp(a, "--fps") && has) {
            int v = 0;
            app->user_fps = parse_int(argv[++i], &v) && v > 0 ? v : 0;
        } else if (!strcmp(a, "--on-battery") && has) {
            app->battery_mode = parse_battery_mode(argv[++i]);
        } else if (!strcmp(a, "--from-still") && has) {
            snprintf(app->from_still, sizeof(app->from_still), "%s", argv[++i]);
        } else if ((!strcmp(a, "--fade-ms") || !strcmp(a, "--to-fade-ms")) && has) {
            int ms = 0;
            if (!parse_int(argv[++i], &ms) || ms < 0 || ms > 10000) {
                fprintf(stderr, PROG ": invalid %s\n", a);
                return 2;
            }
            if (!strcmp(a, "--fade-ms")) app->fade_ms = ms;
            else app->to_fade_ms = ms;
        } else if (!strcmp(a, "--intro") && has) {
            snprintf(app->intro_path, sizeof(app->intro_path), "%s", argv[++i]);
        } else if (!strcmp(a, "--to-still") && has) {
            snprintf(app->to_still, sizeof(app->to_still), "%s", argv[++i]);
        } else if (!strcmp(a, "--socket") && has) {
            snprintf(app->socket_path, sizeof(app->socket_path), "%s", argv[++i]);
        } else if (!strcmp(a, "--backend") && has) {
            int b = om_vd_parse_backend(argv[++i]);
            if (b < 0) {
                fprintf(stderr, PROG ": invalid --backend %s (auto, nv12, vpp, egl or shm)\n", argv[i]);
                return 2;
            }
            app->backend_req = b;
            backend_set = true;
        } else if (!strcmp(a, "--hwdec") && has) {
            hwdec_req = om_vd_hwdec_backend(argv[++i]);
        } else if (!strcmp(a, "--screensaver")) {
            app->screensaver = true;
        } else if (!strcmp(a, "--check")) {
            check = true;
            if (has && argv[i + 1][0] != '-' && !app->video_path[0]) {
                snprintf(app->video_path, sizeof(app->video_path), "%s", argv[++i]);
                app->video_arg = i;
            }
        } else if (!strcmp(a, "--allow-4k")) {
            app->allow_4k = true;
        } else if (!strcmp(a, "--preview")) {
            app->preview = true;
            int sk;
            if (has && parse_int(argv[i + 1], &sk)) {
                app->preview_skew = om_vd_clamp_skew(sk);
                i++;
            }
        } else if (!strcmp(a, "--preview-skew") && has) {
            int sk;
            if (!parse_int(argv[++i], &sk)) {
                fprintf(stderr, PROG ": invalid --preview-skew %s\n", argv[i]);
                return 2;
            }
            app->preview_skew = om_vd_clamp_skew(sk);
        } else if (!strcmp(a, "--preview-rect") && has) {
            if (!om_vd_parse_rect(argv[++i], &app->preview_rect)) {
                fprintf(stderr, PROG ": invalid --preview-rect %s (x,y,w,h)\n", argv[i]);
                return 2;
            }
            app->has_preview_rect = true;
        } else if (!strcmp(a, "--prepare-gif") || !strcmp(a, "--extract-poster")) {
            defer = a;
        } else if (!strcmp(a, "--poster") && has) {
            defer = a;
            i++;
        } else if (a[0] == '-' && a[1]) {
            fprintf(stderr, PROG ": unknown option %s\n", a);
            usage(stderr);
            return 2;
        } else if (!app->video_path[0]) {
            snprintf(app->video_path, sizeof(app->video_path), "%s", a);
            app->video_arg = i;
        } else {
            fprintf(stderr, PROG ": unexpected argument %s\n", a);
            return 2;
        }
    }
    if (defer) {
        char why[96];
        snprintf(why, sizeof(why), "%s is omarchy-ambient-video's", defer);
        app->mpv_wanted = true;  // a tool mode of the other engine, not a playback failure
        fallback_exec(app, why);
    }
    if (hwdec_req >= 0 && !backend_set) app->backend_req = hwdec_req;
    const char* vi = getenv("OMARCHY_AMBIENT_VDIRECT_VERIFY_INO");
    app->verify_ino = vi && !strcmp(vi, "1");
    if (app->screensaver && !app->preview) {
        // Over everything (overlay, the keyboard to itself), on AC or battery
        // alike, never paused for occlusion (no Hyprland caps), and silent
        // unless the source asks for sound (OMARCHY_AMBIENT_SETTING_AUDIO=on).
        if (!app->layer_set) app->layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
        app->battery_mode = BAT_FULL;
        if (!om_vd_audio_setting_on(getenv("OMARCHY_AMBIENT_SETTING_AUDIO"))) app->muted = true;
    }
    if (app->preview) {
        // The carousel's box: silent, looping, over everything, on AC or
        // battery alike (fps_cap: 30, 20 on battery), at the file's own size.
        app->muted = true;
        app->loop = true;
        app->once = false;
        app->keep_open = false;
        app->to_still[0] = app->from_still[0] = '\0';
        app->battery_mode = BAT_FULL;
        if (!app->layer_set) app->layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    }
    if (!app->video_path[0]) {
        usage(stderr);
        return 2;
    }
    if (app->to_still[0] && !app->once) app->to_still[0] = '\0';  // only an ending has a last frame
    // A small machine (2 GiB Mac mini) runs as with --low-ram on its own.
    // +OM_VD_RETIRE_SLOTS extra surfaces cover the wl_buffer.release retire
    // grace holds (two releases deep), so they never eat the slack the
    // compositor's late releases need.
    if (!app->low_ram && om_vd_low_ram(mem_total_mib(), LOW_RAM_MIB)) app->low_ram = true;
    app->extra_base = app->low_ram ? 3 : 4;
    app->extra_surfaces = app->extra_base + OM_VD_RETIRE_SLOTS;  // the driver may make the ring shallower
    app->pc_budget = om_vd_pkt_cache_budget(app->low_ram);
    int pc_mib = 0;
    if (parse_int(env_or("OMARCHY_AMBIENT_VDIRECT_PKT_CACHE_MIB", ""), &pc_mib) && pc_mib >= 0 && pc_mib <= 64)
        app->pc_budget = (size_t)pc_mib * 1024u * 1024u;
    av_log_set_level(getenv("OMARCHY_AMBIENT_VDIRECT_DEBUG") ? AV_LOG_VERBOSE : AV_LOG_FATAL);

    if (check) return run_check(app);
    if (probe) return run_probe(app);

    // --intro: the intro plays first, as a one-shot clip, and the video is
    // the loop that takes over under its last frame (intro_to_loop).
    if (app->intro_path[0]) {
        if (access(app->intro_path, R_OK) == 0 && copy_path(app->loop_path, sizeof(app->loop_path), app->video_path) &&
            copy_path(app->video_path, sizeof(app->video_path), app->intro_path)) {
            app->in_intro = true;
        } else {
            fprintf(stderr, PROG ": intro %s is not readable; playing the loop alone\n", app->intro_path);
            app->intro_path[0] = app->loop_path[0] = '\0';
        }
    }

    // Everything that decides between this engine and the other happens
    // before a surface exists, so a hand-over never flashes. The container
    // opened here is the one the decoder reads: it is opened once. A GIF is
    // opened only once its H.264 copy exists (below, once a compositor that
    // can show it is known to be there).
    bool has_audio = false;
    const char* err = NULL;
    app->is_gif = path_is_gif(app->video_path);
    bool gif_transcode = app->is_gif && !gif_native();
    if (!gif_transcode) {
        err = media_open(app, &has_audio);
        if (err) {
            app->mpv_wanted = true;  // a container or codec the slim FFmpeg lacks
            fallback_exec(app, err);
        }
        app->has_audio = has_audio;
    }

    signal(SIGPIPE, SIG_IGN);
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGHUP);
    sigprocmask(SIG_BLOCK, &mask, NULL);
    // Also the stop signal of the transcodes below: SIGTERM during a cold 4K
    // or GIF transcode kills ffmpeg at once.
    app->sfd = signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
    // Sound plays here (PipeWire, dlopened now and only now); a muted or
    // silent clip touches no audio library at all. After the mask above:
    // PipeWire's threads inherit it, so SIGTERM still reaches signalfd.
    audio_open_clip(app, 0, true);

    app->dpy = wl_display_connect(NULL);
    if (!app->dpy) {
        fallback_exec(app, "no Wayland display");
    }
    app->reg = wl_display_get_registry(app->dpy);
    wl_registry_add_listener(app->reg, &reg_listener, app);
    wl_display_roundtrip(app->dpy);
    wl_display_roundtrip(app->dpy);  // dmabuf formats, output names and modes
    if (!app->comp || !app->layer_shell || !app->viewporter || (!app->dmabuf && !app->shm)) {
        fallback_exec(app, "the compositor lacks layer-shell, viewporter, or both linux-dmabuf and wl_shm");
    }

    // The preview is the selector's and the screensaver covers everything:
    // neither takes Hyprland's caps, overrides or occlusion.
    if (!app->preview && !app->screensaver) {
        hypr_paths(app);
        hypr_query_caps(app);
    }
    // Without the GIF demuxer and decoder, a GIF plays from the same cached
    // H.264 copy omarchy-ambient-video makes (shared cache key).
    if (gif_transcode) {
        char cached[PATH_MAX];
        bool stopped = false;
        if (!om_transcode_prepare_gif_interruptible(app->video_path, app->sfd, &stopped, cached, sizeof(cached))) {
            if (stopped) exit_interrupted(app);
            app->mpv_wanted = true;
            fallback_exec(app, "the GIF could not be transcoded");
        }
        snprintf(app->play_path, sizeof(app->play_path), "%s", cached);
        err = media_open(app, NULL);
        if (err) {
            app->play_path[0] = '\0';  // the other engine starts from the GIF itself
            app->mpv_wanted = true;
            fallback_exec(app, err);
        }
    }
    err = maybe_downscale(app);  // the preview only reuses a cached copy
    if (err) fallback_exec(app, err);
    // The ladder: decode and present frame 1 now, so a refusal moves down a
    // rung (or exits) before any surface exists.
    err = setup_path(app);
    if (err) fallback_exec(app, err);
    app->divisor = om_vd_frame_divisor(app->vid_fps, fps_cap(app));
    if (app->from_still[0] && access(app->from_still, R_OK) == 0 && still_load(app, app->from_still))
        app->fade_kind = FADE_FROM_STILL;  // the fade starts with frame 1
    if (app->to_still[0] && access(app->to_still, R_OK) == 0 && app->fade_kind == FADE_NONE)
        still_load(app, app->to_still);  // ready before the end, so the end never hitches

    app->tfd_frame = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    app->tfd_house = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    app->tfd_fade = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    if (!ipc_init(app)) fprintf(stderr, PROG ": control socket unavailable: %s\n", app->socket_path);
    probe_power(app->power_path, &app->has_charger, &app->on_battery);
    // Uevents only stand for the real supplies, not a path a test points at.
    if (app->has_charger && !strcmp(app->power_path, "/sys/class/power_supply")) app->uevent_fd = uevent_open();
    app->last_battery_check = now_mono();
    app->battery_paused = app->on_battery && (app->battery_mode == BAT_POSTER || app->battery_mode == BAT_OFF);
    app->divisor = om_vd_frame_divisor(app->vid_fps, fps_cap(app));
    if (app->battery_paused) app->paused_since = now_mono();

    app->surfaces_enabled = true;
    for (Output* o = app->outputs; o; o = o->next) output_create_surfaces(app, o);
    wl_display_roundtrip(app->dpy);
    hypr_refresh(app);
    hypr_connect2(app);
    if (app->battery_paused) {
        // Poster mode on battery from the start: frame 1, then nothing.
        app->battery_paused = false;
        video_tick(app);
        app->battery_paused = true;
    }

    int fd_wl = wl_display_get_fd(app->dpy);
    app->tick_wanted = true;
    house_schedule(app);
    enum { PF_WL, PF_FRAME, PF_HOUSE, PF_FADE, PF_SIG, PF_IPC, PF_HYPR, PF_UEVENT, PF_STDIN, PF_FIXED };
    // The preview lives as long as the selector holds its stdin open.
    int fd_stdin = app->preview ? STDIN_FILENO : -1;
    while (!app->quit) {
        while (wl_display_prepare_read(app->dpy) != 0) wl_display_dispatch_pending(app->dpy);
        // The one flush of the iteration: everything video_tick, the fades
        // and the IPC queued goes out together.
        if (wl_display_flush(app->dpy) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(app->dpy);
            app->exit_code = 1;
            break;
        }
        // Only descriptors that exist are polled; slot[] maps them back.
        struct pollfd pfd[PF_FIXED + MAX_IPC_CLIENTS];
        int slot[PF_FIXED + MAX_IPC_CLIENTS];
        int fds[PF_FIXED] = { fd_wl,         app->tfd_frame, app->tfd_house,  app->tfd_fade, app->sfd,
                              app->ipc_fd,   app->hypr_fd,   app->uevent_fd, fd_stdin };
        // Steady playback sleeps through buffer releases (one wakeup per
        // frame, not two): the socket is still polled for a hang-up, and read
        // below whenever anything else wakes the loop.
        bool wl_wake = wl_wake_wanted(app);
        int n = 0;
        for (int k = 0; k < PF_FIXED; k++) {
            if (fds[k] < 0) continue;
            slot[n] = k;
            pfd[n++] = (struct pollfd){ fds[k], (short)(k == PF_WL && !wl_wake ? 0 : POLLIN), 0 };
        }
        for (int i = 0; i < MAX_IPC_CLIENTS; i++) {
            if (app->clients[i].fd < 0) continue;
            slot[n] = PF_FIXED + i;
            pfd[n++] = (struct pollfd){ app->clients[i].fd, POLLIN, 0 };
        }
        // Work already asked for is not left waiting for the next descriptor
        // to wake the loop: frame 1 at startup sat here ~340 ms on a 2012
        // Mac mini until the house timer fired. With a frame timer armed the
        // tick waits for it as before (a buffer release alone wakes nothing).
        bool work_now = (app->tick_wanted && app->armed_due <= 0) || app->house_wanted;
        int pr = poll(pfd, (nfds_t)n, work_now ? 0 : -1);
        if (pr < 0 && errno != EINTR) {
            wl_display_cancel_read(app->dpy);
            app->exit_code = 1;
            break;
        }
        short rev[PF_FIXED + MAX_IPC_CLIENTS] = { 0 };
        for (int i = 0; pr > 0 && i < n; i++) rev[slot[i]] = pfd[i].revents;
        if (!wl_wake && pr > 0 && !(rev[PF_WL] & POLLIN)) {
            // Woken by something else (the frame timer, mostly): whatever the
            // compositor queued meanwhile is read now, before the frame.
            struct pollfd q = { fd_wl, POLLIN, 0 };
            if (poll(&q, 1, 0) > 0) rev[PF_WL] |= q.revents;
        }
        if (rev[PF_WL] & POLLIN) {
            if (wl_display_read_events(app->dpy) < 0) {
                app->exit_code = 1;
                break;
            }
        } else {
            wl_display_cancel_read(app->dpy);
        }
        if (rev[PF_WL] & (POLLERR | POLLHUP)) {
            app->exit_code = 1;
            break;
        }
        if (wl_display_dispatch_pending(app->dpy) < 0) {
            app->exit_code = 1;
            break;
        }
        if (pr < 0) continue;
        if (rev[PF_SIG] & POLLIN) {
            struct signalfd_siginfo si;
            while (read(app->sfd, &si, sizeof(si)) == (ssize_t)sizeof(si)) app->quit = true;
        }
        if (rev[PF_FRAME] & POLLIN) {
            drain_fd(app->tfd_frame);
            app->armed_due = 0;
            app->tick_wanted = true;
        }
        if (rev[PF_FADE] & POLLIN) {
            drain_fd(app->tfd_fade);
            fade_tick(app);
        }
        if (rev[PF_HOUSE] & POLLIN) {
            drain_fd(app->tfd_house);
            app->house_due = 0;
            app->house_wanted = true;
        }
        if (rev[PF_UEVENT] & POLLIN) uevent_drain(app);
        if (rev[PF_STDIN] & (POLLIN | POLLHUP | POLLERR)) {
            char sink[256];
            ssize_t r = read(STDIN_FILENO, sink, sizeof(sink));
            if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) app->quit = true;
        }
        if (rev[PF_IPC] & POLLIN) ipc_accept(app);
        if (rev[PF_HYPR] & (POLLIN | POLLHUP | POLLERR)) hypr_drain(app);
        for (int i = 0; i < MAX_IPC_CLIENTS; i++) {
            if (app->clients[i].fd >= 0 && (rev[PF_FIXED + i] & (POLLIN | POLLHUP | POLLERR))) {
                ipc_drain(app, &app->clients[i]);
                app->tick_wanted = app->house_wanted = true;  // a command may have changed anything
            }
        }
        if (app->house_wanted) {
            app->house_wanted = false;
            housekeeping(app);
        }
        // The video looks again only when its timer fired or what it waits
        // on changed: a buffer release or frame callback by itself is not
        // a reason to run the decode loop.
        if (app->tick_wanted || app->stalled) {
            app->tick_wanted = false;
            video_tick(app);
        }
        house_schedule(app);
    }
    app_cleanup(app);
    fflush(NULL);
    _exit(app->exit_code);
}
