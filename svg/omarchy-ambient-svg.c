#define _GNU_SOURCE

#include "layers.h"
#include "still_probe.h"
#include "still_webp.h"
#include "theme.h"
#include "drm_dpms.h"

#include "fractional-scale-v1-client.h"
#include "viewporter-client.h"
#include "wlr-layer-shell-unstable-v1-client.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include "fps_hud.h"
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/falloc.h>
#include <linux/input-event-codes.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#define MAX_OUTPUTS 32
#define MAX_DAMAGE_RECTS 32
// The compositor's visible rects in buffer pixels, once none overlaps another.
#define MAX_SCISSOR_RECTS 64
#define GRID_N 8
#define GRID_VERTS ((GRID_N + 1) * (GRID_N + 1))
#define GRID_INDICES (GRID_N * GRID_N * 6)
#define TWO_PI 6.28318530717958647692f
#define OM_SVG_STILL_MAGIC 0x4F4D5354u // "OMST"
#define OM_SVG_STILL_MAX_PIXELS (64LL * 1024LL * 1024LL)

#ifndef EGL_BUFFER_AGE_EXT
#define EGL_BUFFER_AGE_EXT 0x313D
#endif

typedef EGLBoolean (*PFNEGLSWAPBUFFERSWITHDAMAGE_FN)(EGLDisplay, EGLSurface, const EGLint*, EGLint);

typedef struct {
    uint32_t magic;
    uint32_t width;
    uint32_t height;
    uint32_t data_bytes;
} OmStillMemfdHeader;

enum {
    BAT_MODE_20FPS = 0,
    BAT_MODE_FULL  = 1,
    BAT_MODE_OFF   = 2
};

typedef struct {
    int x, y, w, h;
} RectI;

typedef struct {
    struct wl_output* wl_output;
    uint32_t global_id;
    char name[64];
    int32_t scale;
    int32_t refresh_mhz;
} OutputInfo;

typedef struct {
    GLuint tex;
    float rect_x, rect_y, rect_w, rect_h;
    float depth;
    float scroll_x, scroll_y;
    float sway_amp, sway_hz, sway_phase;
    int anchor;
    float spin;
    float pulse_amp, pulse_hz;
    int shader;
    int blend;
    uint32_t flags;       // OM_LAYER_FLAG_*
    uint64_t occ_mask;    // the grid cells the layer can show in
    uint64_t opq_mask;    // those of them that hold opaque texels only
    // The cells as runs of neighbours, one draw each: all that show, then
    // the opaque ones and the rest apart.
    uint8_t run_start[32], run_len[32];
    uint8_t opq_start[32], opq_len[32];
    uint8_t mix_start[32], mix_len[32];
    int n_runs, n_opq, n_mix;
} GpuLayer;

// ------------------------------------------------------------------ Meter & governor types

enum { GPU_METER_NONE = 0, GPU_METER_RC6, GPU_METER_BUSY_PERCENT, GPU_METER_AGX };
#define GPU_METER_MAX_BASELINE 8.0

// How busy the GPU is, from sysfs counters whose descriptors stay open: each
// sample is one pread per file, no open, no readdir, no allocation.
typedef struct {
    int kind;
    int fds[3];
    int n_fds;
    bool ever_advanced; // an RC6 counter that never moved measures nothing
    bool has_prev;
    uint64_t prev_val;
    double prev_t;
    double baseline;    // what the GPU does with the scene at rest, taken off
} GpuMeter;

#define GOV_MAX_LEVELS 4
#define GOV_GPU_BUDGET 35.0
#define GOV_CPU_BUDGET 35.0
#define GOV_FLOOR_FPS 20.0
// A panel up to 75 Hz is drawn at its own rate; a faster one at its largest
// divisor at or under this (120 -> 60, 144 -> 72, 165 -> 55, 240 -> 60).
#define GOV_TOP_FPS 75.5
#define GOV_STEP_UP_FRACTION 0.55
#define GOV_STEP_UP_SAMPLES 10
#define GOV_SAMPLE_SECONDS 1.0
#define GOV_STALE_SECONDS 2.5
#define GOV_MIN_FRAMES 5
#define PIXEL_BUDGET_AC (2560.0 * 1440.0)
#define PIXEL_BUDGET_LOW (1920.0 * 1080.0)

typedef enum { GOV_HOLD = 0, GOV_DOWN, GOV_UP } GovAction;
enum { FPS_CLASS_OTHER = 0, FPS_CLASS_ACTIVE, FPS_CLASS_REST };

// The rate an active scene is drawn at: divisors of the panel's refresh rate,
// from the top one down, moved by what a second of frames cost.
typedef struct {
    bool armed;                 // false: the top level, never moved
    double refresh_hz;
    int divisors[GOV_MAX_LEVELS];
    int n_levels;
    int level;                  // index into divisors, 0 the fastest
    int clean_samples;
    int over_samples;
    bool slow_class;            // at the floor and still over budget: fewer pixels
    int slow_strikes;
    // The second being measured.
    bool primed;
    double window_start;
    int frames_active, frames_rest;
    double cpu_prev;
    double last_gpu, last_cpu, last_fps;
} FpsGovernor;

typedef struct {
    // CLI / config
    const char* scene_path;
    bool is_preview;
    int preview_skew;
    bool has_preview_rect;
    RectI preview_rect;
    bool is_screensaver;
    char output_name[64];
    char layer_str[32];
    char ns_str[128];
    int user_fps; // 0 = auto
    int rest_fps; // 0 = disabled, 1..240 = AC rest FPS (default 10)
    bool has_custom_rest_fps;
    int battery_mode;
    char power_supplies_path[512];
    char auto_poster_path[PATH_MAX];
    char from_still_path[PATH_MAX];

    // Battery
    bool has_charger;
    bool on_battery;
    double last_battery_check;

    // Wayland
    struct wl_display* display;
    struct wl_registry* registry;
    struct wl_compositor* compositor;
    struct zwlr_layer_shell_v1* layer_shell;
    struct wp_fractional_scale_manager_v1* frac_mgr;
    struct wp_viewporter* viewporter;
    struct wl_seat* seat;
    struct wl_pointer* pointer;
    struct wl_surface* surface;
    struct zwlr_layer_surface_v1* layer_surface;
    struct wp_fractional_scale_v1* frac_scale;
    struct wp_viewport* viewport;
    struct wl_callback* frame_cb;

    OutputInfo outputs[MAX_OUTPUTS];
    int output_count;
    int chosen_output_idx;

    bool configured;
    bool closed;
    int logical_w, logical_h;
    int buf_w, buf_h;
    uint32_t scale_120; // fractional scale * 120
    int int_scale;

    // EGL / GLES
    struct wl_egl_window* egl_win;
    EGLDisplay egl_dpy;
    EGLConfig egl_cfg;
    EGLContext egl_ctx;
    EGLSurface egl_surf;
    PFNEGLSWAPBUFFERSWITHDAMAGE_FN swap_damage_fn;
    bool has_buffer_age;
    bool egl_has_alpha;
    GLuint still_tex;

    GLuint prog;
    GLuint vao, vbo, ebo;
    GLint u_rect, u_parallax, u_scroll, u_overscan, u_aspect;
    GLint u_spin_angle, u_pivot, u_sway, u_sway_phase, u_anchor;
    GLint u_time, u_alpha, u_shader, u_additive, u_tex;
    GLint u_solid_mode, u_solid_color;
    GLint u_preview_clip, u_viewport_px, u_skew_px, u_inset_px;

    // Scene state from memfd
    float bg_r, bg_g, bg_b;
    bool is_light;
    float overscan;
    bool has_anim;
    bool has_parallax;
    GpuLayer layers[OM_MAX_LAYERS];
    int layer_count;

    // Pointer & Physics
    bool pointer_inside;
    bool pointer_has_pos;
    bool pointer_active;
    double pointer_last_x, pointer_last_y;
    double last_pointer_time;
    float gaze_target_x, gaze_target_y;
    float gaze_x, gaze_y;

    // Workspace glide spring (Carbon spec: W_max = 0.012, omega = 13.0)
    bool ws_init;
    int base_ws_id;
    int active_ws_id;
    float ws_target;
    float ws_x;
    float ws_v;

    // Hyprland IPC
    char hypr_sock_path[PATH_MAX];
    char hypr_sock2_path[PATH_MAX];
    int hypr_fd;
    char hypr_buf[8192];
    size_t hypr_buf_len;
    char focused_mon[64];
    bool hypr_plugin_active;
    bool cursor_over_window;
    bool occluded;
    float visible_pct;
    RectI opaque_rects[MAX_DAMAGE_RECTS];
    int opaque_rect_count;
    bool opaque_rects_overflow;

    // Governor
    GpuMeter gpu_meter;
    FpsGovernor gov;
    OmFpsHud fps_hud;
    bool gov_log;
    int fps_class;        // what the last compute_target_fps answered for
    bool blend_on;        // GL_BLEND as last set
    bool has_pointer_on_output; // the plugin says where the pointer is
    bool pointer_on_output;

    // Frame timing
    int timer_fd;
    double pace_deadline; // when the timer was last armed for, CLOCK_MONOTONIC
    bool frame_pending;
    bool need_redraw;
    bool need_full_redraw;
    int full_init_frames;
    int frames_since_rect_change;
    int fade_in_ms;
    bool fading_in;
    double fade_start_time;
    double start_time;
    double last_frame_time;
    double anim_time;
} App;

static volatile sig_atomic_t g_quit = 0;

static void on_signal(int sig) {
    (void)sig;
    g_quit = 1;
}

static double now_monotonic(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static const char* env_or(const char* key, const char* fallback) {
    const char* v = getenv(key);
    return (v && *v) ? v : fallback;
}

static bool parse_rect_str(const char* s, RectI* r) {
    if (!s || !*s) return false;
    char trailing = 0;
    if (sscanf(s, "%d,%d,%d,%d%c", &r->x, &r->y, &r->w, &r->h, &trailing) != 4) return false;
    return r->x >= 0 && r->y >= 0 && r->w > 0 && r->h > 0;
}

static int parse_fps_str(const char* s) {
    if (!s || !*s) return 0;
    if (strcasecmp(s, "auto") == 0) return 0;
    char* endp = NULL;
    long v = strtol(s, &endp, 10);
    if (endp && *endp == '\0' && v >= 1 && v <= 240) return (int)v;
    return 0;
}

static int parse_rest_fps_str(const char* s, int fallback, bool* out_custom) {
    if (out_custom) *out_custom = false;
    if (!s || !*s) return fallback;
    while (isspace((unsigned char)*s)) s++;
    if (!*s) return fallback;
    char* endp = NULL;
    long v = strtol(s, &endp, 10);
    if (!endp || endp == s) return fallback;
    while (isspace((unsigned char)*endp)) endp++;
    if (*endp != '\0') return fallback;
    if (v >= 0 && v <= 240) {
        if (out_custom) *out_custom = true;
        return (int)v;
    }
    return fallback;
}

static int resolve_initial_fade_ms(const char* env_fade, const char* env_still) {
    if (env_fade && *env_fade) {
        while (isspace((unsigned char)*env_fade)) env_fade++;
        if (*env_fade) {
            char* endp = NULL;
            long fm = strtol(env_fade, &endp, 10);
            if (endp && endp != env_fade) {
                while (isspace((unsigned char)*endp)) endp++;
                if (*endp == '\0') {
                    if (fm <= 0) return 0;
                    if (fm > 3000) return 3000;
                    return (int)fm;
                }
            }
        }
    }
    if (env_still && *env_still) return 300;
    return 0;
}

static float still_crossfade_smoothstep(double elapsed_ms, int fade_ms) {
    if (fade_ms <= 0) return 1.0f;
    double u = elapsed_ms / (double)fade_ms;
    if (u <= 0.0) return 0.0f;
    if (u >= 1.0) return 1.0f;
    return (float)(u * u * (3.0 - 2.0 * u));
}

static bool has_egl_ext(const char* exts, const char* ext) {
    if (!exts || !ext || !*ext) return false;
    size_t len = strlen(ext);
    const char* p = exts;
    while ((p = strstr(p, ext)) != NULL) {
        bool start_ok = (p == exts || p[-1] == ' ');
        bool end_ok = (p[len] == '\0' || p[len] == ' ');
        if (start_ok && end_ok) return true;
        p += len;
    }
    return false;
}

static int preferred_egl_alpha_size(bool is_preview) {
    return is_preview ? 8 : 0;
}

static int select_egl_config_index(const EGLint* alpha_sizes, int count, bool is_preview) {
    if (!alpha_sizes || count <= 0) return -1;
    EGLint wanted = is_preview ? 8 : 0;
    for (int i = 0; i < count; i++) {
        if (is_preview ? (alpha_sizes[i] >= wanted) : (alpha_sizes[i] == 0)) {
            return i;
        }
    }
    return is_preview ? -1 : 0;
}

static bool should_scissor_for_buffer_age(bool has_buffer_age, bool query_ok, EGLint age,
                                          int frames_since_rect_change, int full_init_frames) {
    if (has_buffer_age) {
        return query_ok && age > 0 && age <= frames_since_rect_change;
    }
    return full_init_frames <= 0;
}

// ------------------------------------------------------------------ GPU / CPU meters

static bool meter_pread_text(int fd, char* buf, size_t sz) {
    if (fd < 0 || sz < 2) return false;
    ssize_t n = pread(fd, buf, sz - 1, 0);
    if (n <= 0) return false;
    buf[n] = '\0';
    return true;
}

// A file that holds one unsigned number and nothing else.
static bool meter_parse_uint(const char* text, uint64_t* out) {
    while (isspace((unsigned char)*text)) text++;
    if (!isdigit((unsigned char)*text)) return false;
    char* endp = NULL;
    errno = 0;
    unsigned long long v = strtoull(text, &endp, 10);
    if (errno != 0) return false;
    while (isspace((unsigned char)*endp)) endp++;
    if (*endp != '\0') return false;
    *out = (uint64_t)v;
    return true;
}

// Asahi's agx_stats: the line "busy_ns: <n>" among others.
static bool meter_parse_agx_busy_ns(const char* text, uint64_t* out) {
    const char* line = text;
    while (line && *line) {
        const char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, "busy_ns", 7) == 0) {
            const char* tail = p + 7;
            if (*tail == ':' || *tail == '=' || *tail == ' ' || *tail == '\t') {
                while (*tail == ':' || *tail == '=' || *tail == ' ' || *tail == '\t') tail++;
                if (isdigit((unsigned char)*tail)) {
                    char* endp = NULL;
                    errno = 0;
                    unsigned long long v = strtoull(tail, &endp, 10);
                    if (errno == 0 && (*endp == '\0' || isspace((unsigned char)*endp))) {
                        *out = (uint64_t)v;
                        return true;
                    }
                }
            }
        }
        line = strchr(line, '\n');
        if (line) line++;
    }
    return false;
}

static bool meter_read_uint_fd(int fd, uint64_t* out) {
    char buf[64];
    return meter_pread_text(fd, buf, sizeof(buf)) && meter_parse_uint(buf, out);
}

static bool meter_read_agx_fd(int fd, uint64_t* out) {
    char buf[4096];
    return meter_pread_text(fd, buf, sizeof(buf)) && meter_parse_agx_busy_ns(buf, out);
}

// Opens `path` if it holds an unsigned number now; -1 otherwise.
static int meter_open_uint(const char* path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    uint64_t v;
    if (!meter_read_uint_fd(fd, &v)) {
        close(fd);
        return -1;
    }
    return fd;
}

static void gpu_meter_close(GpuMeter* m) {
    for (int i = 0; i < m->n_fds; i++) {
        if (m->fds[i] >= 0) close(m->fds[i]);
    }
    memset(m, 0, sizeof(*m));
    for (int i = 0; i < 3; i++) m->fds[i] = -1;
}

// Finds the first card that says how busy it is, in the order web/host.py
// looks: Intel's RC6 residencies (rc6 + rc6p + rc6pp, under gt/gt0, power or
// Xe's gtidle), AMD's gpu_busy_percent, Asahi's agx_stats.
static void gpu_meter_open(GpuMeter* m, const char* drm_root) {
    memset(m, 0, sizeof(*m));
    for (int i = 0; i < 3; i++) m->fds[i] = -1;
    if (!drm_root || !*drm_root) return;

    int cards[16];
    int n_cards = 0;
    DIR* d = opendir(drm_root);
    if (!d) return;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL && n_cards < 16) {
        if (strncmp(ent->d_name, "card", 4) != 0 || !isdigit((unsigned char)ent->d_name[4])) continue;
        char* endp = NULL;
        long id = strtol(ent->d_name + 4, &endp, 10);
        if (*endp != '\0' || id < 0 || id > 4095) continue;
        cards[n_cards++] = (int)id;
    }
    closedir(d);
    for (int i = 1; i < n_cards; i++) {
        for (int j = i; j > 0 && cards[j - 1] > cards[j]; j--) {
            int t = cards[j];
            cards[j] = cards[j - 1];
            cards[j - 1] = t;
        }
    }

    static const char* const rc6_dirs[] = { "gt/gt0", "power", "device/tile0/gt0/gtidle" };
    static const char* const rc6_files[] = { "rc6_residency_ms", "rc6p_residency_ms", "rc6pp_residency_ms" };
    char path[PATH_MAX];
    for (int c = 0; c < n_cards; c++) {
        for (size_t r = 0; r < sizeof(rc6_dirs) / sizeof(rc6_dirs[0]); r++) {
            for (size_t f = 0; f < sizeof(rc6_files) / sizeof(rc6_files[0]); f++) {
                snprintf(path, sizeof(path), "%s/card%d/%s/%s", drm_root, cards[c], rc6_dirs[r], rc6_files[f]);
                int fd = meter_open_uint(path);
                if (fd >= 0) m->fds[m->n_fds++] = fd;
            }
            if (m->n_fds == 0) {
                snprintf(path, sizeof(path), "%s/card%d/%s/idle_residency_ms", drm_root, cards[c], rc6_dirs[r]);
                int fd = meter_open_uint(path);
                if (fd >= 0) m->fds[m->n_fds++] = fd;
            }
            if (m->n_fds > 0) {
                m->kind = GPU_METER_RC6;
                return;
            }
        }
        snprintf(path, sizeof(path), "%s/card%d/device/gpu_busy_percent", drm_root, cards[c]);
        int fd = meter_open_uint(path);
        if (fd >= 0) {
            m->fds[m->n_fds++] = fd;
            m->kind = GPU_METER_BUSY_PERCENT;
            return;
        }
        snprintf(path, sizeof(path), "%s/card%d/device/agx_stats", drm_root, cards[c]);
        fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            uint64_t v;
            if (meter_read_agx_fd(fd, &v)) {
                m->fds[m->n_fds++] = fd;
                m->kind = GPU_METER_AGX;
                return;
            }
            close(fd);
        }
    }
}

static bool gpu_meter_read_counter(const GpuMeter* m, uint64_t* out) {
    if (m->kind == GPU_METER_RC6) {
        uint64_t total = 0;
        for (int i = 0; i < m->n_fds; i++) {
            uint64_t v;
            if (!meter_read_uint_fd(m->fds[i], &v)) return false;
            total += v;
        }
        *out = total;
        return true;
    }
    if (m->kind == GPU_METER_AGX) return meter_read_agx_fd(m->fds[0], out);
    return false;
}

// Starts a measurement at `now`: the next sample covers what follows.
static void gpu_meter_prime(GpuMeter* m, double now) {
    uint64_t v = 0;
    m->has_prev = gpu_meter_read_counter(m, &v);
    m->prev_val = v;
    m->prev_t = now;
}

// Percent busy since the last sample or prime, or a negative number when
// there is none to give: no meter, the first reading, a counter that went
// back, or an RC6 counter that has never advanced (RC6 off reads as 100 %).
static double gpu_meter_raw_sample(GpuMeter* m, double now) {
    if (m->kind == GPU_METER_NONE) return -1.0;
    if (m->kind == GPU_METER_BUSY_PERCENT) {
        uint64_t v;
        m->prev_t = now;
        if (!meter_read_uint_fd(m->fds[0], &v)) return -1.0;
        return v > 100 ? 100.0 : (double)v;
    }
    uint64_t v;
    if (!gpu_meter_read_counter(m, &v)) return -1.0;
    if (!m->has_prev) {
        m->has_prev = true;
        m->prev_val = v;
        m->prev_t = now;
        return -1.0;
    }
    double dt = now - m->prev_t;
    bool back = v < m->prev_val;
    uint64_t delta = back ? 0 : v - m->prev_val;
    m->prev_val = v;
    m->prev_t = now;
    if (dt <= 0.0 || back) return -1.0;
    double busy;
    if (m->kind == GPU_METER_RC6) {
        if (delta > 0) m->ever_advanced = true;
        if (!m->ever_advanced) return -1.0;
        busy = (1.0 - (double)delta / (dt * 1000.0)) * 100.0;
    } else {
        busy = (double)delta / (dt * 1e9) * 100.0;
    }
    return busy < 0.0 ? 0.0 : (busy > 100.0 ? 100.0 : busy);
}

static void gpu_meter_set_baseline(GpuMeter* m, double raw) {
    if (raw < 0.0) return;
    m->baseline = raw > GPU_METER_MAX_BASELINE ? GPU_METER_MAX_BASELINE : raw;
}

// What of a raw reading is the scene's: the rest baseline off, a fifth kept.
static double gpu_meter_net(const GpuMeter* m, double raw) {
    if (raw < 0.0) return -1.0;
    double net = raw - m->baseline;
    double floor = raw * 0.2;
    return net > floor ? net : floor;
}

static double process_cpu_seconds(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

// ------------------------------------------------------------------ Active-FPS governor

// The levels of a panel: its refresh rate over 1, 2, 3..., the first at or
// under GOV_TOP_FPS and up to three more under it, none below GOV_FLOOR_FPS
// (60 Hz: 60/30/20; 120 Hz: 60/40/30/24; 144 Hz: 72/48/36/28.8).
static int gov_build_levels(double refresh_hz, int* divisors) {
    if (refresh_hz < 1.0) refresh_hz = 60.0;
    int n = 0;
    for (int d = 1; d <= 64 && n < GOV_MAX_LEVELS; d++) {
        double fps = refresh_hz / (double)d;
        if (fps > GOV_TOP_FPS) continue;
        if (n > 0 && fps < GOV_FLOOR_FPS - 0.25) break; // 59.94 / 3 counts as 20
        divisors[n++] = d;
        if (fps < GOV_FLOOR_FPS - 0.25) break; // a panel slower than the floor has its own rate only
    }
    if (n == 0) divisors[n++] = 1;
    return n;
}

static void gov_init(FpsGovernor* g, double refresh_hz, bool armed) {
    memset(g, 0, sizeof(*g));
    g->refresh_hz = refresh_hz >= 1.0 ? refresh_hz : 60.0;
    g->n_levels = gov_build_levels(g->refresh_hz, g->divisors);
    g->armed = armed;
    g->last_gpu = g->last_cpu = -1.0;
}

static double gov_level_fps(const FpsGovernor* g, int level) {
    if (level >= g->n_levels) level = g->n_levels - 1;
    if (level < 0) level = 0;
    return g->refresh_hz / (double)g->divisors[level];
}

// What compute_target_fps answers for an active scene: 0 for every frame the
// compositor asks for (the panel's own rate), or the level's rate, under the
// user's cap when there is one.
static int gov_active_cap(const FpsGovernor* g, int user_cap) {
    int lvl = (g->n_levels > 0 && g->divisors[g->level] > 1) ? (int)lrint(gov_level_fps(g, g->level)) : 0;
    if (user_cap > 0) {
        if (!g->armed) return user_cap;
        return (lvl > 0 && lvl < user_cap) ? lvl : user_cap;
    }
    return lvl;
}

// One second of an active scene: how busy the GPU and this process were
// (percent, negative for unknown) at `actual_fps` frames a second. The cost
// of a frame is taken as constant, so a level's load is the measured one
// times its rate over the measured rate.
//
// Over budget twice running (or once by half again): down to the fastest
// level the model puts under budget, the floor if none. At the floor and
// still over: the slow class, which draws fewer pixels. Under 0.55 of the
// budget, with the next level up projected under budget, ten samples
// running: one level up.
static GovAction gov_feed(FpsGovernor* g, double gpu_busy, double cpu_busy, double actual_fps) {
    g->last_gpu = gpu_busy;
    g->last_cpu = cpu_busy;
    g->last_fps = actual_fps;
    if (!g->armed || g->n_levels <= 0) return GOV_HOLD;
    if (gpu_busy < 0.0 && cpu_busy < 0.0) return GOV_HOLD;
    double cur_fps = actual_fps > 1.0 ? actual_fps : gov_level_fps(g, g->level);
    bool over_gpu = gpu_busy > GOV_GPU_BUDGET, over_cpu = cpu_busy > GOV_CPU_BUDGET;

    if (over_gpu || over_cpu) {
        g->clean_samples = 0;
        g->over_samples++;
        bool severe = gpu_busy > GOV_GPU_BUDGET * 1.5 || cpu_busy > GOV_CPU_BUDGET * 1.5;
        if (g->over_samples < 2 && !severe) return GOV_HOLD;
        if (g->level >= g->n_levels - 1) {
            if (g->over_samples >= 2 && !g->slow_class) {
                g->slow_class = true;
                g->slow_strikes++;
                g->over_samples = 0;
                return GOV_DOWN;
            }
            return GOV_HOLD;
        }
        int target = g->n_levels - 1;
        for (int l = g->level + 1; l < g->n_levels; l++) {
            double ratio = gov_level_fps(g, l) / cur_fps;
            bool gpu_ok = gpu_busy < 0.0 || gpu_busy * ratio <= GOV_GPU_BUDGET;
            bool cpu_ok = cpu_busy < 0.0 || cpu_busy * ratio <= GOV_CPU_BUDGET;
            if (gpu_ok && cpu_ok) {
                target = l;
                break;
            }
        }
        g->level = target;
        g->over_samples = 0;
        return GOV_DOWN;
    }

    g->over_samples = 0;
    bool under_gpu = gpu_busy < 0.0 || gpu_busy <= GOV_GPU_BUDGET * GOV_STEP_UP_FRACTION;
    bool under_cpu = cpu_busy < 0.0 || cpu_busy <= GOV_CPU_BUDGET * GOV_STEP_UP_FRACTION;
    if (g->level == 0 || !under_gpu || !under_cpu) {
        g->clean_samples = 0;
        return GOV_HOLD;
    }
    double ratio = gov_level_fps(g, g->level - 1) / cur_fps;
    if ((gpu_busy >= 0.0 && gpu_busy * ratio > GOV_GPU_BUDGET) ||
        (cpu_busy >= 0.0 && cpu_busy * ratio > GOV_CPU_BUDGET)) {
        g->clean_samples = 0;
        return GOV_HOLD;
    }
    if (++g->clean_samples < GOV_STEP_UP_SAMPLES) return GOV_HOLD;
    g->clean_samples = 0;
    g->level--;
    // Back at the top with room to spare: the first slow class is forgiven
    // (another program's load, gone now); a second one stays.
    if (g->level == 0 && g->slow_class && g->slow_strikes < 2) g->slow_class = false;
    return GOV_UP;
}

// What a drawn frame did to the second being measured.
enum {
    GOV_SAMPLE_NONE = 0, // still running, or nothing is measured (a preview, battery)
    GOV_SAMPLE_PRIMED,   // a new second begins with this frame: start the meters
    GOV_SAMPLE_ACTIVE,   // a full second of active frames
    GOV_SAMPLE_REST,     // a full second of rest frames
    GOV_SAMPLE_MIXED     // a full second of both, or of too few: read the meters and drop it
};

// Counts a drawn frame and says when a second of them is full. A second that
// began before a pause (no frame for GOV_STALE_SECONDS) is dropped and a new
// one begins. *out_dt is a full second's length, *out_fps its frame rate.
static int gov_window_frame(FpsGovernor* g, double now, int fps_class, double* out_dt, double* out_fps) {
    if (fps_class != FPS_CLASS_ACTIVE && fps_class != FPS_CLASS_REST) {
        g->primed = false;
        return GOV_SAMPLE_NONE;
    }
    if (!g->primed || now - g->window_start > GOV_STALE_SECONDS || now < g->window_start) {
        g->primed = true;
        g->window_start = now;
        g->frames_active = g->frames_rest = 0;
        return GOV_SAMPLE_PRIMED;
    }
    if (fps_class == FPS_CLASS_ACTIVE) g->frames_active++;
    else g->frames_rest++;
    double dt = now - g->window_start;
    if (dt < GOV_SAMPLE_SECONDS) return GOV_SAMPLE_NONE;
    int kind = GOV_SAMPLE_MIXED;
    if (g->frames_rest == 0 && g->frames_active >= GOV_MIN_FRAMES) kind = GOV_SAMPLE_ACTIVE;
    else if (g->frames_active == 0 && g->frames_rest > 0) kind = GOV_SAMPLE_REST;
    if (out_dt) *out_dt = dt;
    if (out_fps) *out_fps = (double)(g->frames_active + g->frames_rest) / dt;
    g->window_start = now;
    g->frames_active = g->frames_rest = 0;
    return kind;
}

// ------------------------------------------------------------------ Render scale & pacing

// The buffer a surface of native_w x native_h device pixels is drawn into:
// the same shape, scaled down to hold `budget_px` pixels at most. The
// compositor stretches it back over the surface (wp_viewport).
static void om_budget_buffer_size(int native_w, int native_h, double budget_px, int* out_w, int* out_h) {
    double px = (double)native_w * (double)native_h;
    double s = (budget_px > 0.0 && px > budget_px) ? sqrt(budget_px / px) : 1.0;
    int w = (int)lrint((double)native_w * s);
    int h = (int)lrint((double)native_h * s);
    *out_w = w < 1 ? 1 : w;
    *out_h = h < 1 ? 1 : h;
}

// The time between two frames at `fps`. A rate that is the panel's over a
// whole number takes exactly that many refreshes, so no frame is shown one
// refresh longer than its neighbours.
static double fps_period_seconds(double refresh_hz, int fps) {
    if (fps <= 0) return 0.0;
    double period = 1.0 / (double)fps;
    if (refresh_hz >= 1.0) {
        double d = floor(refresh_hz / (double)fps + 0.5);
        if (d >= 1.0 && fabs(refresh_hz / d - (double)fps) <= 0.51 + 0.01 * (double)fps) {
            period = d / refresh_hz;
        }
    }
    return period < 0.004 ? 0.004 : period;
}

// When the timer fires next: a period after the last deadline, so the delay
// of each wakeup does not add up and drift across the panel's refreshes, or a
// period from now when that deadline is gone (the first frame, a frame that
// came late, a change of rate).
static double pace_next_deadline(double prev_deadline, double now, double period) {
    double next = prev_deadline + period;
    if (prev_deadline <= 0.0 || next <= now || next > now + period * 1.5) next = now + period;
    return next;
}

// ------------------------------------------------------------------ Power

static bool read_small_file(const char* path, char* buf, size_t sz) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, buf, sz - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ')) {
        buf[--n] = '\0';
    }
    return true;
}

static bool probe_power_supplies(const char* dir_path, bool* out_has_charger, bool* out_on_battery) {
    *out_has_charger = false;
    *out_on_battery = false;
    DIR* d = opendir(dir_path);
    if (!d) return false;

    bool any_mains = false;
    bool any_online = false;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char p_type[PATH_MAX], p_on[PATH_MAX], buf[64];
        snprintf(p_type, sizeof(p_type), "%s/%s/type", dir_path, ent->d_name);
        if (!read_small_file(p_type, buf, sizeof(buf))) continue;
        if (strcmp(buf, "Mains") != 0) continue;
        any_mains = true;
        snprintf(p_on, sizeof(p_on), "%s/%s/online", dir_path, ent->d_name);
        if (read_small_file(p_on, buf, sizeof(buf)) && strcmp(buf, "1") == 0) {
            any_online = true;
        }
    }
    closedir(d);
    *out_has_charger = any_mains;
    *out_on_battery = any_mains && !any_online;
    return true;
}

// ------------------------------------------------------------------ Hyprland IPC + Minimal JSON

static const char* json_skip_ws(const char* p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static const char* json_skip_value(const char* p);

static const char* json_skip_string(const char* p) {
    if (*p != '"') return p;
    p++;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p += 2;
        else p++;
    }
    return *p == '"' ? p + 1 : p;
}

static const char* json_skip_value(const char* p) {
    p = json_skip_ws(p);
    if (!*p) return p;
    if (*p == '"') return json_skip_string(p);
    if (*p == '{' || *p == '[') {
        char open = *p, close = (*p == '{') ? '}' : ']';
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                p = json_skip_string(p);
                continue;
            }
            if (*p == open) depth++;
            else if (*p == close) {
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

static bool json_parse_string(const char* p, char* out, size_t out_sz, const char** next) {
    p = json_skip_ws(p);
    if (*p != '"') return false;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) c = *p++;
        if (i + 1 < out_sz) out[i++] = c;
    }
    out[i] = '\0';
    if (*p == '"') p++;
    if (next) *next = p;
    return true;
}

// Find top-level key inside a single JSON object [obj_start .. obj_end), returns pointer to value
static const char* json_obj_find_key(const char* obj_start, const char* key) {
    const char* p = json_skip_ws(obj_start);
    if (*p != '{') return NULL;
    p++;
    while (*p) {
        p = json_skip_ws(p);
        if (*p == '}') return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        char kbuf[64];
        const char* after_k = NULL;
        if (!json_parse_string(p, kbuf, sizeof(kbuf), &after_k)) return NULL;
        p = json_skip_ws(after_k);
        if (*p != ':') return NULL;
        p = json_skip_ws(p + 1);
        if (strcmp(kbuf, key) == 0) return p;
        p = json_skip_value(p);
    }
    return NULL;
}

static bool hypr_query_socket(const char* sock_path, const char* cmd, char* out, size_t out_sz) {
    if (!sock_path || !*sock_path) return false;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;

    struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(sock_path) >= sizeof(addr.sun_path)) {
        close(fd);
        return false;
    }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        close(fd);
        return false;
    }
    size_t clen = strlen(cmd);
    if (send(fd, cmd, clen, MSG_NOSIGNAL) != (ssize_t)clen) {
        close(fd);
        return false;
    }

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

static const char* json_find_named_entry(const char* json, const char* target_name) {
    const char* p = json_skip_ws(json);
    if (*p == '{') {
        const char* nv = json_obj_find_key(p, "name");
        char name[64];
        if (nv && json_parse_string(nv, name, sizeof(name), NULL) &&
            (!*target_name || strcmp(name, target_name) == 0)) {
            return p;
        }
        return NULL;
    }
    if (*p != '[') return NULL;
    p++;
    while (*p) {
        p = json_skip_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p == '{') {
            const char* nv = json_obj_find_key(p, "name");
            char name[64];
            if (nv && json_parse_string(nv, name, sizeof(name), NULL) &&
                (!*target_name || strcmp(name, target_name) == 0)) {
                return p;
            }
        }
        p = json_skip_value(p);
    }
    return NULL;
}

static bool hypr_refresh_ambient(App* app) {
    char buf[32768];
    if (!hypr_query_socket(app->hypr_sock_path, "j/ambient", buf, sizeof(buf))) {
        return false;
    }
    const char* entry = json_find_named_entry(buf, app->output_name);
    if (!entry) return false;

    const char* v_over = json_obj_find_key(entry, "cursor_over_window");
    const char* v_vis = json_obj_find_key(entry, "visible");
    const char* v_rects = json_obj_find_key(entry, "opaque_visible_rects");
    if (!v_over && !v_vis && !v_rects) return false;

    app->hypr_plugin_active = true;

    if (v_over) {
        app->cursor_over_window = (strncmp(v_over, "true", 4) == 0);
    }
    // Plugins before pointer_on_output say nothing: the pointer counts as here.
    const char* v_on = json_obj_find_key(entry, "pointer_on_output");
    app->has_pointer_on_output = v_on != NULL;
    app->pointer_on_output = !v_on || strncmp(v_on, "false", 5) != 0;
    if (v_vis) {
        app->visible_pct = strtof(v_vis, NULL);
    }
    if (v_rects && *v_rects == '[') {
        RectI new_rects[MAX_DAMAGE_RECTS];
        int new_count = 0;
        bool overflow = false;
        const char* p = v_rects + 1;
        while (*p) {
            p = json_skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            if (*p == '[') {
                // [x, y, w, h]
                int vals[4] = {0, 0, 0, 0};
                int vi = 0;
                const char* q = p + 1;
                while (*q && *q != ']' && vi < 4) {
                    q = json_skip_ws(q);
                    if (*q == ',') { q++; continue; }
                    char* endp = NULL;
                    vals[vi++] = (int)strtol(q, &endp, 10);
                    if (endp == q) break;
                    q = endp;
                }
                if (vi == 4 && vals[2] > 0 && vals[3] > 0) {
                    if (new_count < MAX_DAMAGE_RECTS) {
                        new_rects[new_count++] = (RectI){ vals[0], vals[1], vals[2], vals[3] };
                    } else {
                        overflow = true;
                        break;
                    }
                }
            } else if (*p == '{') {
                // {"x":..., "y":..., "w":..., "h":...}
                const char* rx = json_obj_find_key(p, "x");
                const char* ry = json_obj_find_key(p, "y");
                const char* rw = json_obj_find_key(p, "w");
                if (!rw) rw = json_obj_find_key(p, "width");
                const char* rh = json_obj_find_key(p, "h");
                if (!rh) rh = json_obj_find_key(p, "height");
                if (rx && ry && rw && rh) {
                    int w = (int)strtol(rw, NULL, 10);
                    int h = (int)strtol(rh, NULL, 10);
                    if (w > 0 && h > 0) {
                        if (new_count < MAX_DAMAGE_RECTS) {
                            new_rects[new_count++] = (RectI){
                                (int)strtol(rx, NULL, 10),
                                (int)strtol(ry, NULL, 10),
                                w, h
                            };
                        } else {
                            overflow = true;
                            break;
                        }
                    }
                }
            }
            p = json_skip_value(p);
        }

        bool changed = (overflow != app->opaque_rects_overflow) || (!overflow && new_count != app->opaque_rect_count);
        if (!changed && !overflow) {
            for (int i = 0; i < new_count; i++) {
                if (memcmp(&new_rects[i], &app->opaque_rects[i], sizeof(RectI)) != 0) {
                    changed = true;
                    break;
                }
            }
        }
        if (changed) {
            app->opaque_rects_overflow = overflow;
            if (overflow) {
                app->opaque_rect_count = 0;
            } else {
                memcpy(app->opaque_rects, new_rects, (size_t)new_count * sizeof(RectI));
                app->opaque_rect_count = new_count;
            }
            app->need_full_redraw = true;
            app->frames_since_rect_change = 0;
            if (app->full_init_frames < 4) app->full_init_frames = 4;
            app->need_redraw = true;
        }
        app->occluded = (!overflow && new_count == 0);
    }

    const char* v_state = json_obj_find_key(entry, "state");
    if (v_state) {
        char st[32];
        if (json_parse_string(v_state, st, sizeof(st), NULL)) {
            if (strcmp(st, "off") == 0 || strcmp(st, "locked") == 0 || strcmp(st, "hidden") == 0) {
                app->occluded = true;
            }
        }
    }
    return true;
}

static void hypr_query_monitors(App* app) {
    char buf[32768];
    if (!hypr_query_socket(app->hypr_sock_path, "j/monitors", buf, sizeof(buf))) return;

    const char* p = json_skip_ws(buf);
    if (*p != '[') return;
    p++;
    while (*p) {
        p = json_skip_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p == '{') {
            char name[64] = {0};
            const char* nv = json_obj_find_key(p, "name");
            if (nv) json_parse_string(nv, name, sizeof(name), NULL);

            const char* fv = json_obj_find_key(p, "focused");
            if (fv && strncmp(fv, "true", 4) == 0 && name[0]) {
                snprintf(app->focused_mon, sizeof(app->focused_mon), "%s", name);
            }

            if (!app->output_name[0] || strcmp(name, app->output_name) == 0) {
                const char* aw = json_obj_find_key(p, "activeWorkspace");
                if (aw && *aw == '{') {
                    const char* wid = json_obj_find_key(aw, "id");
                    if (wid) {
                        int id = (int)strtol(wid, NULL, 10);
                        if (!app->ws_init) {
                            app->ws_init = true;
                            app->base_ws_id = id;
                            app->active_ws_id = id;
                        } else if (id != app->active_ws_id) {
                            app->active_ws_id = id;
                            app->ws_target = 0.012f * tanhf((float)(id - app->base_ws_id) * 0.5f);
                            app->need_redraw = true;
                        }
                    }
                }
            }
        }
        p = json_skip_value(p);
    }
}

static void hypr_connect_socket2(App* app) {
    if (app->hypr_fd >= 0 || !app->hypr_sock2_path[0]) return;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(app->hypr_sock2_path) >= sizeof(addr.sun_path)) {
        close(fd);
        return;
    }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", app->hypr_sock2_path);
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 && errno != EINPROGRESS) {
        close(fd);
        return;
    }
    app->hypr_fd = fd;
}

static void hypr_init(App* app) {
    app->hypr_fd = -1;
    app->visible_pct = 100.0f;
    if (app->is_preview || app->is_screensaver) return;

    const char* sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (!sig || !*sig) return;

    const char* xdg_rt = getenv("XDG_RUNTIME_DIR");
    char rt_fallback[64];
    if (!xdg_rt || !*xdg_rt) {
        snprintf(rt_fallback, sizeof(rt_fallback), "/run/user/%u", (unsigned)getuid());
        xdg_rt = rt_fallback;
    }
    snprintf(app->hypr_sock_path, sizeof(app->hypr_sock_path), "%s/hypr/%s/.socket.sock", xdg_rt, sig);
    snprintf(app->hypr_sock2_path, sizeof(app->hypr_sock2_path), "%s/hypr/%s/.socket2.sock", xdg_rt, sig);

    hypr_query_monitors(app);
    hypr_refresh_ambient(app);
    hypr_connect_socket2(app);
}

static void hypr_handle_event_line(App* app, const char* line) {
    if (strncmp(line, "ambient_rects>>", 15) == 0) {
        const char* rest = line + 15;
        if (!app->output_name[0] ||
            (strncmp(rest, app->output_name, strlen(app->output_name)) == 0 &&
             (rest[strlen(app->output_name)] == '\0' || rest[strlen(app->output_name)] == ','))) {
            hypr_refresh_ambient(app);
        }
    } else if (strncmp(line, "ambient>>", 9) == 0) {
        const char* rest = line + 9;
        if (!app->output_name[0] ||
            (strncmp(rest, app->output_name, strlen(app->output_name)) == 0 &&
             (rest[strlen(app->output_name)] == '\0' || rest[strlen(app->output_name)] == ','))) {
            hypr_refresh_ambient(app);
        }
    } else if (strncmp(line, "focusedmonv2>>", 14) == 0) {
        const char* rest = line + 14;
        const char* comma = strchr(rest, ',');
        size_t mlen = comma ? (size_t)(comma - rest) : strlen(rest);
        if (mlen >= sizeof(app->focused_mon)) mlen = sizeof(app->focused_mon) - 1;
        memcpy(app->focused_mon, rest, mlen);
        app->focused_mon[mlen] = '\0';
        if (comma && (!app->output_name[0] || strcmp(app->focused_mon, app->output_name) == 0)) {
            char* endp = NULL;
            long id = strtol(comma + 1, &endp, 10);
            if (endp != comma + 1) {
                if (!app->ws_init) {
                    app->ws_init = true;
                    app->base_ws_id = (int)id;
                    app->active_ws_id = (int)id;
                } else if ((int)id != app->active_ws_id) {
                    app->active_ws_id = (int)id;
                    app->ws_target = 0.012f * tanhf((float)((int)id - app->base_ws_id) * 0.5f);
                    app->need_redraw = true;
                }
            }
        }
    } else if (strncmp(line, "workspacev2>>", 13) == 0) {
        const char* rest = line + 13;
        bool for_us = (!app->output_name[0] || !app->focused_mon[0] ||
                       strcmp(app->focused_mon, app->output_name) == 0);
        if (for_us) {
            char* endp = NULL;
            long id = strtol(rest, &endp, 10);
            if (endp != rest) {
                if (!app->ws_init) {
                    app->ws_init = true;
                    app->base_ws_id = (int)id;
                    app->active_ws_id = (int)id;
                } else if ((int)id != app->active_ws_id) {
                    app->active_ws_id = (int)id;
                    app->ws_target = 0.012f * tanhf((float)((int)id - app->base_ws_id) * 0.5f);
                    app->need_redraw = true;
                }
            }
        }
    }
}

static void hypr_drain_socket2(App* app) {
    if (app->hypr_fd < 0) return;
    for (;;) {
        if (app->hypr_buf_len >= sizeof(app->hypr_buf) - 1) {
            app->hypr_buf_len = 0;
        }
        ssize_t n = read(app->hypr_fd, app->hypr_buf + app->hypr_buf_len,
                         sizeof(app->hypr_buf) - 1 - app->hypr_buf_len);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            close(app->hypr_fd);
            app->hypr_fd = -1;
            break;
        }
        if (n == 0) {
            close(app->hypr_fd);
            app->hypr_fd = -1;
            break;
        }
        app->hypr_buf_len += (size_t)n;
        app->hypr_buf[app->hypr_buf_len] = '\0';

        char* start = app->hypr_buf;
        char* nl;
        while ((nl = strchr(start, '\n')) != NULL) {
            *nl = '\0';
            if (nl > start && nl[-1] == '\r') nl[-1] = '\0';
            hypr_handle_event_line(app, start);
            start = nl + 1;
        }
        size_t rem = app->hypr_buf_len - (size_t)(start - app->hypr_buf);
        if (rem > 0 && start != app->hypr_buf) {
            memmove(app->hypr_buf, start, rem);
        }
        app->hypr_buf_len = rem;
    }
}

// ------------------------------------------------------------------ Wayland Listeners

static void output_geometry(void* data, struct wl_output* out, int32_t x, int32_t y,
                            int32_t pw, int32_t ph, int32_t sub, const char* make,
                            const char* model, int32_t tf) {
    (void)data; (void)out; (void)x; (void)y; (void)pw; (void)ph;
    (void)sub; (void)make; (void)model; (void)tf;
}

static void output_mode(void* data, struct wl_output* out, uint32_t flags,
                        int32_t w, int32_t h, int32_t refresh) {
    (void)out; (void)w; (void)h;
    OutputInfo* info = (OutputInfo*)data;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        info->refresh_mhz = refresh;
    }
}

static void output_done(void* data, struct wl_output* out) {
    (void)data; (void)out;
}

static void output_scale(void* data, struct wl_output* out, int32_t factor) {
    (void)out;
    OutputInfo* info = (OutputInfo*)data;
    if (factor > 0) info->scale = factor;
}

static void output_name_cb(void* data, struct wl_output* out, const char* name) {
    (void)out;
    OutputInfo* info = (OutputInfo*)data;
    snprintf(info->name, sizeof(info->name), "%s", name ? name : "");
}

static void output_description(void* data, struct wl_output* out, const char* desc) {
    (void)data; (void)out; (void)desc;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name_cb,
    .description = output_description,
};

static void pointer_enter(void* data, struct wl_pointer* ptr, uint32_t serial,
                          struct wl_surface* surf, wl_fixed_t sx, wl_fixed_t sy) {
    (void)ptr; (void)serial;
    App* app = (App*)data;
    if (surf != app->surface) return;
    app->pointer_inside = true;
    app->pointer_has_pos = true;
    app->pointer_last_x = wl_fixed_to_double(sx);
    app->pointer_last_y = wl_fixed_to_double(sy);
}

static void pointer_leave(void* data, struct wl_pointer* ptr, uint32_t serial,
                          struct wl_surface* surf) {
    (void)ptr; (void)serial; (void)surf;
    App* app = (App*)data;
    bool was_active = app->pointer_active;
    app->pointer_inside = false;
    app->pointer_has_pos = false;
    app->pointer_active = false;
    if (was_active) {
        app->need_redraw = true;
    }
}

static void pointer_motion(void* data, struct wl_pointer* ptr, uint32_t time_ms,
                           wl_fixed_t sx, wl_fixed_t sy) {
    (void)ptr; (void)time_ms;
    App* app = (App*)data;
    if (!app->pointer_inside || app->is_screensaver) return;
    double x = wl_fixed_to_double(sx);
    double y = wl_fixed_to_double(sy);
    if (!app->pointer_has_pos) {
        app->pointer_has_pos = true;
        app->pointer_last_x = x;
        app->pointer_last_y = y;
        return;
    }
    if (fabs(x - app->pointer_last_x) + fabs(y - app->pointer_last_y) < 2.0) {
        return;
    }
    app->pointer_last_x = x;
    app->pointer_last_y = y;
    if (app->logical_w > 0 && app->logical_h > 0) {
        float nx = om_clampf((float)(x / (double)app->logical_w) * 2.0f - 1.0f, -1.0f, 1.0f);
        float ny = om_clampf((float)(y / (double)app->logical_h) * 2.0f - 1.0f, -1.0f, 1.0f);
        app->gaze_target_x = -nx * 0.025f;
        app->gaze_target_y = -ny * 0.014f;
        app->pointer_active = true;
        app->last_pointer_time = now_monotonic();
        app->need_redraw = true;
    }
}

static void pointer_button(void* data, struct wl_pointer* ptr, uint32_t serial,
                           uint32_t time_ms, uint32_t button, uint32_t state) {
    (void)ptr; (void)serial; (void)time_ms;
    App* app = (App*)data;
    if (app->is_preview && button == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_RELEASED) {
        puts("click");
        fflush(stdout);
    }
}

static void pointer_axis(void* data, struct wl_pointer* ptr, uint32_t time_ms,
                         uint32_t axis, wl_fixed_t value) {
    (void)data; (void)ptr; (void)time_ms; (void)axis; (void)value;
}

static void pointer_frame(void* data, struct wl_pointer* ptr) {
    (void)data; (void)ptr;
}

static void pointer_axis_source(void* data, struct wl_pointer* ptr, uint32_t src) {
    (void)data; (void)ptr; (void)src;
}

static void pointer_axis_stop(void* data, struct wl_pointer* ptr, uint32_t time_ms, uint32_t axis) {
    (void)data; (void)ptr; (void)time_ms; (void)axis;
}

static void pointer_axis_discrete(void* data, struct wl_pointer* ptr, uint32_t axis, int32_t discrete) {
    (void)data; (void)ptr; (void)axis; (void)discrete;
}

static void pointer_axis_value120(void* data, struct wl_pointer* ptr, uint32_t axis, int32_t val) {
    (void)data; (void)ptr; (void)axis; (void)val;
}

static void pointer_axis_rel_dir(void* data, struct wl_pointer* ptr, uint32_t axis, uint32_t dir) {
    (void)data; (void)ptr; (void)axis; (void)dir;
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
    .axis_value120 = pointer_axis_value120,
    .axis_relative_direction = pointer_axis_rel_dir,
};

static void seat_capabilities(void* data, struct wl_seat* seat, uint32_t caps) {
    App* app = (App*)data;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !app->pointer) {
        app->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(app->pointer, &pointer_listener, app);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && app->pointer) {
        wl_pointer_destroy(app->pointer);
        app->pointer = NULL;
    }
}

static void seat_name(void* data, struct wl_seat* seat, const char* name) {
    (void)data; (void)seat; (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name,
};

static void registry_global(void* data, struct wl_registry* reg, uint32_t id,
                            const char* iface, uint32_t ver) {
    App* app = (App*)data;
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        app->compositor = wl_registry_bind(reg, id, &wl_compositor_interface, ver < 4 ? ver : 4);
    } else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        app->layer_shell = wl_registry_bind(reg, id, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4);
    } else if (strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        app->frac_mgr = wl_registry_bind(reg, id, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (strcmp(iface, wp_viewporter_interface.name) == 0) {
        app->viewporter = wl_registry_bind(reg, id, &wp_viewporter_interface, 1);
    } else if (strcmp(iface, wl_seat_interface.name) == 0 && !app->seat) {
        app->seat = wl_registry_bind(reg, id, &wl_seat_interface, ver < 7 ? ver : 7);
        wl_seat_add_listener(app->seat, &seat_listener, app);
    } else if (strcmp(iface, wl_output_interface.name) == 0 && app->output_count < MAX_OUTPUTS) {
        OutputInfo* info = &app->outputs[app->output_count++];
        memset(info, 0, sizeof(*info));
        info->global_id = id;
        info->scale = 1;
        info->wl_output = wl_registry_bind(reg, id, &wl_output_interface, ver < 4 ? ver : 4);
        wl_output_add_listener(info->wl_output, &output_listener, info);
    }
}

static void registry_global_remove(void* data, struct wl_registry* reg, uint32_t id) {
    (void)data; (void)reg; (void)id;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static void update_opaque_region(App* app, bool opaque) {
    if (!app->compositor || !app->surface || app->logical_w <= 0 || app->logical_h <= 0) return;
    struct wl_region* reg = wl_compositor_create_region(app->compositor);
    if (opaque && !app->is_preview) {
        wl_region_add(reg, 0, 0, app->logical_w, app->logical_h);
    }
    wl_surface_set_opaque_region(app->surface, reg);
    wl_region_destroy(reg);
}

// The pixels a background is drawn with at most: 2560x1440 on AC, 1920x1080
// on battery or once the governor found the GPU slow. The rasterizer caps its
// textures the same way, so a larger buffer would only stretch them.
static double pixel_budget_px(const App* app) {
    return (app->on_battery || app->gov.slow_class) ? PIXEL_BUDGET_LOW : PIXEL_BUDGET_AC;
}

// The surface in device pixels, from the fractional scale when the compositor
// gave one and the output's whole scale otherwise.
static void native_surface_size(const App* app, int* out_w, int* out_h) {
    int64_t s120 = (app->frac_scale && app->scale_120 > 0)
        ? (int64_t)app->scale_120 : (int64_t)(app->int_scale > 0 ? app->int_scale : 1) * 120;
    *out_w = (int)(((int64_t)app->logical_w * s120 + 60) / 120);
    *out_h = (int)(((int64_t)app->logical_h * s120 + 60) / 120);
}

static void update_surface_geometry(App* app) {
    if (app->logical_w <= 0 || app->logical_h <= 0) return;
    int new_bw, new_bh;
    if (app->viewport) {
        // Any buffer size goes: the viewport says how large the surface is,
        // and the buffer holds the pixel budget at most (a 5K or Retina
        // output is not shaded pixel for pixel).
        int native_w, native_h;
        native_surface_size(app, &native_w, &native_h);
        om_budget_buffer_size(native_w, native_h, pixel_budget_px(app), &new_bw, &new_bh);
        wp_viewport_set_destination(app->viewport, app->logical_w, app->logical_h);
        wl_surface_set_buffer_scale(app->surface, 1);
    } else {
        int s = app->int_scale > 0 ? app->int_scale : 1;
        new_bw = app->logical_w * s;
        new_bh = app->logical_h * s;
        wl_surface_set_buffer_scale(app->surface, s);
    }
    if (new_bw < 1) new_bw = 1;
    if (new_bh < 1) new_bh = 1;

    if (new_bw != app->buf_w || new_bh != app->buf_h) {
        app->buf_w = new_bw;
        app->buf_h = new_bh;
        if (app->egl_win) {
            wl_egl_window_resize(app->egl_win, app->buf_w, app->buf_h, 0, 0);
        }
        app->need_full_redraw = true;
        app->frames_since_rect_change = 0;
        app->full_init_frames = 4;
        app->need_redraw = true;
    }

    // Set opaque region in background/screensaver mode (empty only during translucent compositor fade-in or --preview)
    update_opaque_region(app, !app->is_preview && (!app->fading_in || app->still_tex != 0 || !app->egl_has_alpha));
}

static void frac_preferred_scale(void* data, struct wp_fractional_scale_v1* fs, uint32_t scale) {
    (void)fs;
    App* app = (App*)data;
    if (scale > 0 && scale != app->scale_120) {
        app->scale_120 = scale;
        if (app->configured) update_surface_geometry(app);
    }
}

static const struct wp_fractional_scale_v1_listener frac_listener = {
    .preferred_scale = frac_preferred_scale,
};

static void layer_configure(void* data, struct zwlr_layer_surface_v1* ls,
                            uint32_t serial, uint32_t width, uint32_t height) {
    App* app = (App*)data;
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    if (width > 0) app->logical_w = (int)width;
    if (height > 0) app->logical_h = (int)height;
    if (app->logical_w <= 0) app->logical_w = app->has_preview_rect ? app->preview_rect.w : 1280;
    if (app->logical_h <= 0) app->logical_h = app->has_preview_rect ? app->preview_rect.h : 720;
    app->configured = true;
    update_surface_geometry(app);
}

static void layer_closed(void* data, struct zwlr_layer_surface_v1* ls) {
    (void)ls;
    App* app = (App*)data;
    app->closed = true;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure,
    .closed = layer_closed,
};

static void frame_done(void* data, struct wl_callback* cb, uint32_t cb_time) {
    (void)cb_time;
    App* app = (App*)data;
    if (cb == app->frame_cb) {
        wl_callback_destroy(cb);
        app->frame_cb = NULL;
        app->frame_pending = false;
    }
}

static const struct wl_callback_listener frame_listener = {
    .done = frame_done,
};

// ------------------------------------------------------------------ GLES 3.0 Shaders & Setup

static const char* VERT_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(location = 0) in vec2 a_pos;\n"
    "uniform vec4 u_rect;\n"
    "uniform vec2 u_parallax;\n"
    "uniform float u_overscan;\n"
    "uniform float u_aspect;\n"
    "uniform float u_spin_angle;\n"
    "uniform vec2 u_pivot;\n"
    "uniform vec2 u_sway;\n"
    "uniform float u_sway_phase;\n"
    "uniform int u_anchor;\n"
    "uniform float u_time;\n"
    "uniform int u_solid_mode;\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "    if (u_solid_mode == 1) {\n"
    "        v_uv = a_pos;\n"
    "        gl_Position = vec4(a_pos.x * 2.0 - 1.0, 1.0 - a_pos.y * 2.0, 0.0, 1.0);\n"
    "        return;\n"
    "    }\n"
    "    v_uv = a_pos;\n"
    "    vec2 p = u_rect.xy + a_pos * u_rect.zw;\n"
    "    if (u_sway.x != 0.0) {\n"
    "        float wave = sin(u_time * 6.2831853 * u_sway.y + u_sway_phase) * u_sway.x;\n"
    "        if (u_anchor == 0) {\n"
    "            float w = 1.0 - a_pos.y;\n"
    "            p.x += wave * w * w;\n"
    "        } else if (u_anchor == 1) {\n"
    "            float w = a_pos.y;\n"
    "            p.x += wave * w * w;\n"
    "        } else if (u_anchor == 2) {\n"
    "            float w = a_pos.x;\n"
    "            p.y += wave * w * w;\n"
    "        } else if (u_anchor == 3) {\n"
    "            float w = 1.0 - a_pos.x;\n"
    "            p.y += wave * w * w;\n"
    "        } else {\n"
    "            p.x += wave * (a_pos.y - 0.5);\n"
    "        }\n"
    "    }\n"
    "    if (u_spin_angle != 0.0) {\n"
    "        vec2 d = p - u_pivot;\n"
    "        d.x *= u_aspect;\n"
    "        float ca = cos(u_spin_angle);\n"
    "        float sa = sin(u_spin_angle);\n"
    "        d = vec2(d.x * ca - d.y * sa, d.x * sa + d.y * ca);\n"
    "        d.x /= u_aspect;\n"
    "        p = u_pivot + d;\n"
    "    }\n"
    "    vec2 s = (p - 0.5) * u_overscan + 0.5 + u_parallax;\n"
    "    gl_Position = vec4(s.x * 2.0 - 1.0, 1.0 - s.y * 2.0, 0.0, 1.0);\n"
    "}\n";

static const char* FRAG_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "in vec2 v_uv;\n"
    "uniform sampler2D u_tex;\n"
    "uniform vec2 u_scroll;\n"
    "uniform float u_time;\n"
    "uniform float u_alpha;\n"
    "uniform int u_shader;\n"
    "uniform float u_additive;\n"
    "uniform int u_solid_mode;\n"
    "uniform vec3 u_solid_color;\n"
    "uniform int u_preview_clip;\n"
    "uniform vec2 u_viewport_px;\n"
    "uniform float u_skew_px;\n"
    "uniform float u_inset_px;\n"
    "out vec4 o_color;\n"
    "float preview_mask() {\n"
    "    float y_top = u_viewport_px.y - gl_FragCoord.y;\n"
    "    float t = clamp(y_top / max(u_viewport_px.y, 1.0), 0.0, 1.0);\n"
    "    float k = abs(u_skew_px);\n"
    "    float inset = u_inset_px;\n"
    "    float left_x = (u_skew_px >= 0.0) ? mix(k + inset, inset, t) : mix(inset, k + inset, t);\n"
    "    float right_x = (u_skew_px >= 0.0) ? mix(u_viewport_px.x - inset, u_viewport_px.x - k - inset, t)\n"
    "                                       : mix(u_viewport_px.x - k - inset, u_viewport_px.x - inset, t);\n"
    "    float mx = smoothstep(left_x - 0.75, left_x + 0.75, gl_FragCoord.x)\n"
    "             * smoothstep(right_x + 0.75, right_x - 0.75, gl_FragCoord.x);\n"
    "    float my = smoothstep(inset - 0.5, inset + 0.5, y_top)\n"
    "             * smoothstep(u_viewport_px.y - inset + 0.5, u_viewport_px.y - inset - 0.5, y_top);\n"
    "    return mx * my;\n"
    "}\n"
    "void main() {\n"
    // No discard for what the preview mask cuts: the output is premultiplied by
    // clip, so under GL_ONE / GL_ONE_MINUS_SRC_ALPHA a masked fragment adds
    // nothing, and a shader without discard keeps the early fragment tests.
    "    float clip = (u_preview_clip == 1) ? preview_mask() : 1.0;\n"
    "    if (u_solid_mode == 1) {\n"
    "        o_color = vec4(u_solid_color * clip, clip);\n"
    "        return;\n"
    "    }\n"
    "    vec2 uv = v_uv - u_scroll;\n"
    "    if (u_shader == 1) {\n"
    "        float w = sin(uv.y * 42.0 - u_time * 2.2) * 0.0028\n"
    "                + sin(uv.y * 85.0 + uv.x * 14.0 + u_time * 1.4) * 0.0014;\n"
    "        uv.x += w * (0.35 + 0.65 * uv.y);\n"
    "    }\n"
    "    vec4 c = texture(u_tex, uv) * (u_alpha * clip);\n"
    "    c.a *= (1.0 - u_additive);\n"
    "    o_color = c;\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "omarchy-ambient-svg: shader error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static bool init_egl_and_gl(App* app) {
    app->egl_dpy = eglGetDisplay((EGLNativeDisplayType)app->display);
    if (app->egl_dpy == EGL_NO_DISPLAY) {
        fprintf(stderr, "omarchy-ambient-svg: eglGetDisplay failed\n");
        return false;
    }
    EGLint major = 0, minor = 0;
    if (!eglInitialize(app->egl_dpy, &major, &minor)) {
        fprintf(stderr, "omarchy-ambient-svg: eglInitialize failed\n");
        return false;
    }
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "omarchy-ambient-svg: eglBindAPI(GLES) failed\n");
        return false;
    }

    EGLint alpha_req = preferred_egl_alpha_size(app->is_preview);
    EGLint cfg_attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, alpha_req,
        EGL_DEPTH_SIZE, 0,
        EGL_STENCIL_SIZE, 0,
        EGL_NONE
    };
    EGLConfig cfgs[64];
    EGLint num_cfg = 0;
    if (!eglChooseConfig(app->egl_dpy, cfg_attrs, cfgs, 64, &num_cfg) || num_cfg < 1) {
        if (!app->is_preview) {
            cfg_attrs[11] = 8;
            if (!eglChooseConfig(app->egl_dpy, cfg_attrs, cfgs, 64, &num_cfg) || num_cfg < 1) {
                fprintf(stderr, "omarchy-ambient-svg: no matching EGL ES3 config\n");
                return false;
            }
        } else {
            fprintf(stderr, "omarchy-ambient-svg: no matching EGL ES3 config\n");
            return false;
        }
    }
    if (num_cfg > 64) num_cfg = 64;
    EGLint alpha_sizes[64];
    for (EGLint i = 0; i < num_cfg; i++) {
        EGLint a = 8;
        eglGetConfigAttrib(app->egl_dpy, cfgs[i], EGL_ALPHA_SIZE, &a);
        alpha_sizes[i] = a;
    }
    int chosen_cfg = select_egl_config_index(alpha_sizes, (int)num_cfg, app->is_preview);
    if (chosen_cfg < 0) {
        fprintf(stderr, "omarchy-ambient-svg: no matching EGL ES3 config\n");
        return false;
    }
    app->egl_cfg = cfgs[chosen_cfg];
    app->egl_has_alpha = (alpha_sizes[chosen_cfg] > 0);

    const EGLint ctx_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION, 3,
        EGL_CONTEXT_MINOR_VERSION, 0,
        EGL_NONE
    };
    app->egl_ctx = eglCreateContext(app->egl_dpy, app->egl_cfg, EGL_NO_CONTEXT, ctx_attrs);
    if (app->egl_ctx == EGL_NO_CONTEXT) {
        fprintf(stderr, "omarchy-ambient-svg: eglCreateContext(ES 3.0) failed\n");
        return false;
    }

    app->egl_win = wl_egl_window_create(app->surface, app->buf_w, app->buf_h);
    if (!app->egl_win) {
        fprintf(stderr, "omarchy-ambient-svg: wl_egl_window_create failed\n");
        return false;
    }
    app->egl_surf = eglCreateWindowSurface(app->egl_dpy, app->egl_cfg,
                                           (EGLNativeWindowType)app->egl_win, NULL);
    if (app->egl_surf == EGL_NO_SURFACE) {
        fprintf(stderr, "omarchy-ambient-svg: eglCreateWindowSurface failed\n");
        return false;
    }
    if (!eglMakeCurrent(app->egl_dpy, app->egl_surf, app->egl_surf, app->egl_ctx)) {
        fprintf(stderr, "omarchy-ambient-svg: eglMakeCurrent failed\n");
        return false;
    }
    eglSwapInterval(app->egl_dpy, 0);

    const char* exts = eglQueryString(app->egl_dpy, EGL_EXTENSIONS);
    if (exts) {
        if (has_egl_ext(exts, "EGL_KHR_swap_buffers_with_damage")) {
            app->swap_damage_fn = (PFNEGLSWAPBUFFERSWITHDAMAGE_FN)eglGetProcAddress("eglSwapBuffersWithDamageKHR");
        } else if (has_egl_ext(exts, "EGL_EXT_swap_buffers_with_damage")) {
            app->swap_damage_fn = (PFNEGLSWAPBUFFERSWITHDAMAGE_FN)eglGetProcAddress("eglSwapBuffersWithDamageEXT");
        }
        app->has_buffer_age = has_egl_ext(exts, "EGL_EXT_buffer_age") ||
                              has_egl_ext(exts, "EGL_KHR_partial_update");
    }

    GLuint vs = compile_shader(GL_VERTEX_SHADER, VERT_SRC);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, FRAG_SRC);
    if (!vs || !fs) return false;

    app->prog = glCreateProgram();
    glAttachShader(app->prog, vs);
    glAttachShader(app->prog, fs);
    glLinkProgram(app->prog);
    glDetachShader(app->prog, vs);
    glDetachShader(app->prog, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glReleaseShaderCompiler();

    GLint linked = 0;
    glGetProgramiv(app->prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512];
        glGetProgramInfoLog(app->prog, sizeof(log), NULL, log);
        fprintf(stderr, "omarchy-ambient-svg: program link error: %s\n", log);
        return false;
    }

    app->u_rect         = glGetUniformLocation(app->prog, "u_rect");
    app->u_parallax     = glGetUniformLocation(app->prog, "u_parallax");
    app->u_scroll       = glGetUniformLocation(app->prog, "u_scroll");
    app->u_overscan     = glGetUniformLocation(app->prog, "u_overscan");
    app->u_aspect       = glGetUniformLocation(app->prog, "u_aspect");
    app->u_spin_angle   = glGetUniformLocation(app->prog, "u_spin_angle");
    app->u_pivot        = glGetUniformLocation(app->prog, "u_pivot");
    app->u_sway         = glGetUniformLocation(app->prog, "u_sway");
    app->u_sway_phase   = glGetUniformLocation(app->prog, "u_sway_phase");
    app->u_anchor       = glGetUniformLocation(app->prog, "u_anchor");
    app->u_time         = glGetUniformLocation(app->prog, "u_time");
    app->u_alpha        = glGetUniformLocation(app->prog, "u_alpha");
    app->u_shader       = glGetUniformLocation(app->prog, "u_shader");
    app->u_additive     = glGetUniformLocation(app->prog, "u_additive");
    app->u_tex          = glGetUniformLocation(app->prog, "u_tex");
    app->u_solid_mode   = glGetUniformLocation(app->prog, "u_solid_mode");
    app->u_solid_color  = glGetUniformLocation(app->prog, "u_solid_color");
    app->u_preview_clip = glGetUniformLocation(app->prog, "u_preview_clip");
    app->u_viewport_px  = glGetUniformLocation(app->prog, "u_viewport_px");
    app->u_skew_px      = glGetUniformLocation(app->prog, "u_skew_px");
    app->u_inset_px     = glGetUniformLocation(app->prog, "u_inset_px");

    // Shared 8x8 unit grid VBO (81 verts, 384 indices)
    float verts[GRID_VERTS * 2];
    int vi = 0;
    for (int y = 0; y <= GRID_N; y++) {
        for (int x = 0; x <= GRID_N; x++) {
            verts[vi++] = (float)x / (float)GRID_N;
            verts[vi++] = (float)y / (float)GRID_N;
        }
    }
    GLushort indices[GRID_INDICES];
    int ii = 0;
    for (int y = 0; y < GRID_N; y++) {
        for (int x = 0; x < GRID_N; x++) {
            GLushort i0 = (GLushort)(y * (GRID_N + 1) + x);
            GLushort i1 = (GLushort)(i0 + 1);
            GLushort i2 = (GLushort)(i0 + (GRID_N + 1));
            GLushort i3 = (GLushort)(i2 + 1);
            indices[ii++] = i0; indices[ii++] = i2; indices[ii++] = i1;
            indices[ii++] = i1; indices[ii++] = i2; indices[ii++] = i3;
        }
    }

    glGenVertexArrays(1, &app->vao);
    glGenBuffers(1, &app->vbo);
    glGenBuffers(1, &app->ebo);
    glBindVertexArray(app->vao);
    glBindBuffer(GL_ARRAY_BUFFER, app->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, app->ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
    glBindVertexArray(0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    app->blend_on = true;
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    return true;
}

static void punch_memfd_pages(int fd, size_t* prev_punched, size_t consumed_off, size_t page_size) {
    if (fd < 0 || page_size == 0) return;
    size_t punch_end = (consumed_off / page_size) * page_size;
    if (punch_end > *prev_punched) {
        size_t len = punch_end - *prev_punched;
        if (fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
                      (off_t)*prev_punched, (off_t)len) != 0) {
            // Best-effort shmem release; ignore if filesystem lacks hole punch
        }
        *prev_punched = punch_end;
    }
}

static bool upload_layers_from_memfd(App* app, int memfd) {
    struct stat st;
    if (fstat(memfd, &st) != 0 || (size_t)st.st_size < sizeof(OmMemfdHeader)) {
        fprintf(stderr, "omarchy-ambient-svg: invalid rasterizer memfd\n");
        return false;
    }
    size_t total = (size_t)st.st_size;
    const uint8_t* map = (const uint8_t*)mmap(NULL, total, PROT_READ, MAP_PRIVATE, memfd, 0);
    if (map == MAP_FAILED) {
        fprintf(stderr, "omarchy-ambient-svg: mmap failed: %s\n", strerror(errno));
        return false;
    }

    OmMemfdHeader hdr;
    memcpy(&hdr, map, sizeof(hdr));
    if (hdr.magic != OM_MEMFD_MAGIC || hdr.version != OM_MEMFD_VERSION) {
        fprintf(stderr, "omarchy-ambient-svg: corrupt rasterizer header\n");
        munmap((void*)map, total);
        return false;
    }

    app->bg_r = hdr.bg_r;
    app->bg_g = hdr.bg_g;
    app->bg_b = hdr.bg_b;
    app->is_light = hdr.is_light != 0;
    app->overscan = hdr.overscan > 0.0f ? hdr.overscan : 1.0f;
    app->has_anim = hdr.has_anim != 0;
    app->has_parallax = hdr.has_parallax != 0;

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    long pg_sys = sysconf(_SC_PAGESIZE);
    size_t page_size = (pg_sys > 0) ? (size_t)pg_sys : 4096u;
    size_t prev_punched = 0;
    size_t off = sizeof(hdr);
    uint32_t count = hdr.num_layers < OM_MAX_LAYERS ? hdr.num_layers : OM_MAX_LAYERS;
    app->layer_count = 0;

    for (uint32_t i = 0; i < count; i++) {
        if (off + sizeof(OmMemfdLayer) > total) break;
        OmMemfdLayer lh;
        memcpy(&lh, map + off, sizeof(lh));
        off += sizeof(lh);
        if (off + lh.data_bytes > total) break;

        GpuLayer* gl = &app->layers[app->layer_count];
        memset(gl, 0, sizeof(*gl));
        gl->rect_x = lh.rect_x;
        gl->rect_y = lh.rect_y;
        gl->rect_w = lh.rect_w;
        gl->rect_h = lh.rect_h;
        gl->depth = lh.depth;
        gl->scroll_x = lh.scroll_x;
        gl->scroll_y = lh.scroll_y;
        gl->sway_amp = lh.sway_amp;
        gl->sway_hz = lh.sway_hz;
        gl->sway_phase = lh.sway_phase;
        gl->anchor = lh.anchor;
        gl->spin = lh.spin;
        gl->pulse_amp = lh.pulse_amp;
        gl->pulse_hz = lh.pulse_hz;
        gl->shader = lh.shader;
        gl->blend = lh.blend;
        gl->flags = lh.flags;
        gl->occ_mask = lh.occ_mask;
        gl->opq_mask = om_opq_drawn(lh.occ_mask, lh.opq_mask);
        gl->n_runs = om_occ_runs(gl->occ_mask, gl->run_start, gl->run_len);
        gl->n_opq = om_occ_runs(gl->opq_mask, gl->opq_start, gl->opq_len);
        gl->n_mix = om_occ_runs(gl->occ_mask & ~gl->opq_mask, gl->mix_start, gl->mix_len);

        glGenTextures(1, &gl->tex);
        glBindTexture(GL_TEXTURE_2D, gl->tex);
        // Zero-copy Cairo BGRA8888 -> GL_RGBA8 via core GLES 3.0 texture swizzle
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_GREEN);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ALPHA);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                        gl->scroll_x != 0.0f ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                        gl->scroll_y != 0.0f ? GL_REPEAT : GL_CLAMP_TO_EDGE);

        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)lh.tex_w, (GLsizei)lh.tex_h,
                     0, GL_RGBA, GL_UNSIGNED_BYTE, map + off);
        off += lh.data_bytes;
        punch_memfd_pages(memfd, &prev_punched, off, page_size);
        app->layer_count++;
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    munmap((void*)map, total);
    if (total > prev_punched) {
        size_t tail_end = ((total + page_size - 1u) / page_size) * page_size;
        if (fallocate(memfd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
                      (off_t)prev_punched, (off_t)(tail_end - prev_punched)) != 0) {
            // Best-effort tail release before close(memfd)
        }
    }
    return true;
}

static bool om_decode_still_to_memfd(int fd, const char* path, int dst_w, int dst_h) {
    if (fd < 0 || !path || !*path || dst_w <= 0 || dst_h <= 0) return false;
    if ((int64_t)dst_w * (int64_t)dst_h > OM_SVG_STILL_MAX_PIXELS) return false;

    // The size from the header where the format keeps it there: gdk-pixbuf
    // decodes a JPEG or WebP in full only to tell it (still_probe.h).
    gint info_w = 0, info_h = 0;
    if (om_still_probe_dims(path, &info_w, &info_h) ||
        gdk_pixbuf_get_file_info(path, &info_w, &info_h) != NULL) {
        if (info_w > 0 && info_h > 0 &&
            (int64_t)info_w * (int64_t)info_h > OM_SVG_STILL_MAX_PIXELS) {
            return false;
        }
    }

    // A simple opaque WebP goes to libwebp itself: the same pixels, without
    // gdk-pixbuf's loader round trip (still_webp.h).
    GdkPixbuf* raw = om_webp_load_pixbuf(path, OM_SVG_STILL_MAX_PIXELS);
    if (!raw) raw = gdk_pixbuf_new_from_file(path, NULL);
    if (!raw) return false;

    GdkPixbuf* src = gdk_pixbuf_apply_embedded_orientation(raw);
    if (src) {
        g_object_unref(raw);
    } else {
        src = raw;
    }

    int src_w = gdk_pixbuf_get_width(src);
    int src_h = gdk_pixbuf_get_height(src);
    if (src_w <= 0 || src_h <= 0 ||
        (int64_t)src_w * (int64_t)src_h > OM_SVG_STILL_MAX_PIXELS) {
        g_object_unref(src);
        return false;
    }

    GdkPixbuf* dst = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, dst_w, dst_h);
    if (!dst) {
        g_object_unref(src);
        return false;
    }
    gdk_pixbuf_fill(dst, 0x000000ffu);

    double sx = (double)dst_w / (double)src_w;
    double sy = (double)dst_h / (double)src_h;
    double s = sx > sy ? sx : sy;
    double ox = ((double)dst_w - (double)src_w * s) * 0.5;
    double oy = ((double)dst_h - (double)src_h * s) * 0.5;
    gdk_pixbuf_composite(src, dst, 0, 0, dst_w, dst_h, ox, oy, s, s, GDK_INTERP_BILINEAR, 255);
    g_object_unref(src);

    size_t row_bytes = (size_t)dst_w * 4u;
    size_t total_bytes = row_bytes * (size_t)dst_h;
    if (total_bytes > UINT32_MAX) {
        g_object_unref(dst);
        return false;
    }

    OmStillMemfdHeader hdr = {
        .magic = OM_SVG_STILL_MAGIC,
        .width = (uint32_t)dst_w,
        .height = (uint32_t)dst_h,
        .data_bytes = (uint32_t)total_bytes,
    };
    bool ok = om_write_all(fd, &hdr, sizeof(hdr));
    const guchar* pixels = gdk_pixbuf_get_pixels(dst);
    int stride = gdk_pixbuf_get_rowstride(dst);
    if (ok) {
        if (stride == (int)row_bytes) {
            ok = om_write_all(fd, pixels, total_bytes);
        } else {
            for (int y = 0; y < dst_h && ok; y++) {
                ok = om_write_all(fd, pixels + (size_t)y * (size_t)stride, row_bytes);
            }
        }
    }
    g_object_unref(dst);
    return ok;
}

// The still a start fades from is the current background, the same file
// start after start, and decoding and scaling it is most of a start whose
// layers come from the cache (a 2880x1800 JPEG: ~290 ms on a 2012 i5). It is
// kept beside the layers, keyed on the file (real path, device, inode, size,
// mtime, ctime), the output size and the code. The key is taken before the
// layers are drawn: drawing them can load libraries, which the code part of
// a key taken afterwards would then count.
static bool om_still_cache_key_code(OmLayerKey* key, const char* path, int dst_w, int dst_h,
                                    const OmLayerKey* code_digest) {
    char real[PATH_MAX];
    if (!path || !*path || !realpath(path, real)) return false;
    uint32_t params[3] = { OM_SVG_STILL_MAGIC, (uint32_t)dst_w, (uint32_t)dst_h };
    om_layer_key_init(key);
    om_layer_key_mix_str(key, "omarchy-ambient-svg still");
    om_layer_key_mix(key, params, sizeof(params));
    om_layer_key_mix_file_id(key, real);
    om_layer_key_mix_code_digest(key, code_digest);
    return key->ok;
}

__attribute__((unused))
static bool om_still_cache_key(OmLayerKey* key, const char* path, int dst_w, int dst_h) {
    return om_still_cache_key_code(key, path, dst_w, dst_h, NULL);
}

// key: from om_still_cache_key, or NULL to decode without the cache.
static bool om_decode_still_to_memfd_cached(int fd, const char* path, int dst_w, int dst_h,
                                            const char* cache_dir, const OmLayerKey* key) {
    if (cache_dir && key && om_layer_cache_load(cache_dir, key, fd)) return true;
    bool ok = om_decode_still_to_memfd(fd, path, dst_w, dst_h);
    if (ok && cache_dir && key) om_layer_cache_store(cache_dir, key, fd);
    return ok;
}

// The still the scene fades in from, decoded on a thread of its own while the
// layers are drawn: the two share nothing but the cache directory, whose
// writers never collide (per-process, per-key temporary names).
typedef struct {
    int fd;
    const char* path;
    int dst_w, dst_h;
    const char* cache_dir;
    const OmLayerKey* key;
} OmStillJob;

static void* om_still_job_run(void* arg) {
    OmStillJob* job = (OmStillJob*)arg;
    om_decode_still_to_memfd_cached(job->fd, job->path, job->dst_w, job->dst_h, job->cache_dir, job->key);
    return NULL;
}

static bool upload_still_from_memfd(App* app, int still_fd) {
    if (still_fd < 0) return false;
    struct stat st;
    if (fstat(still_fd, &st) != 0 || (size_t)st.st_size < sizeof(OmStillMemfdHeader)) {
        return false;
    }
    size_t total = (size_t)st.st_size;
    const uint8_t* map = (const uint8_t*)mmap(NULL, total, PROT_READ, MAP_PRIVATE, still_fd, 0);
    if (map == MAP_FAILED) return false;

    OmStillMemfdHeader hdr;
    memcpy(&hdr, map, sizeof(hdr));
    uint64_t expected = (uint64_t)hdr.width * (uint64_t)hdr.height * 4ULL;
    if (hdr.magic != OM_SVG_STILL_MAGIC || hdr.width == 0 || hdr.height == 0 ||
        hdr.data_bytes != expected || sizeof(hdr) + (size_t)hdr.data_bytes > total) {
        munmap((void*)map, total);
        return false;
    }

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenTextures(1, &app->still_tex);
    glBindTexture(GL_TEXTURE_2D, app->still_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)hdr.width, (GLsizei)hdr.height,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, map + sizeof(hdr));
    glBindTexture(GL_TEXTURE_2D, 0);
    munmap((void*)map, total);

    long pg_sys = sysconf(_SC_PAGESIZE);
    size_t page_size = (pg_sys > 0) ? (size_t)pg_sys : 4096u;
    size_t tail_end = ((total + page_size - 1u) / page_size) * page_size;
    if (fallocate(still_fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, 0, (off_t)tail_end) != 0) {}
    return app->still_tex != 0;
}

static void release_still_texture(App* app) {
    if (!app->still_tex) return;
    glDeleteTextures(1, &app->still_tex);
    app->still_tex = 0;
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

// ------------------------------------------------------------------ Physics & Cadence

static bool pointer_input_active(const App* app, double now) {
    if (app->is_screensaver || app->cursor_over_window || !app->pointer_active) {
        return false;
    }
    if ((now - app->last_pointer_time) < 0.5) {
        return true;
    }
    return fabsf(app->gaze_x - app->gaze_target_x) > 0.002f ||
           fabsf(app->gaze_y - app->gaze_target_y) > 0.002f;
}

static bool step_physics(App* app, double now) {
    double dt_d = now - app->last_frame_time;
    if (dt_d < 0.0) dt_d = 0.0;
    if (dt_d > 0.15) dt_d = 0.15;
    float dt = (float)dt_d;
    app->last_frame_time = now;
    app->anim_time += dt_d;

    bool moving = false;

    // 1. Workspace glide: critically damped spring (omega = 13.0, snap < 0.00008)
    if (app->ws_x != app->ws_target || app->ws_v != 0.0f) {
        const float omega = 13.0f;
        float dx = app->ws_x - app->ws_target;
        float e = expf(-omega * dt);
        float c1 = dx;
        float c2 = app->ws_v + omega * dx;
        app->ws_x = app->ws_target + (c1 + c2 * dt) * e;
        app->ws_v = (c2 - omega * (c1 + c2 * dt)) * e;
        if (fabsf(app->ws_x - app->ws_target) < 0.00008f && fabsf(app->ws_v) < 0.0008f) {
            app->ws_x = app->ws_target;
            app->ws_v = 0.0f;
        } else {
            moving = true;
        }
    }

    // 2. Pointer gaze & irrational 23:17 idle Lissajous drift
    float t = (float)app->anim_time;
    if (app->pointer_active && !pointer_input_active(app, now)) {
        app->pointer_active = false;
    }
    bool active_gaze = pointer_input_active(app, now);
    float tx = 0.0f, ty = 0.0f;
    float tau = 1.40f;

    if (active_gaze) {
        tx = app->gaze_target_x;
        ty = app->gaze_target_y;
        tau = 0.18f;
    } else if (app->is_screensaver && app->has_parallax) {
        // Gentle autonomous drift for screensaver
        tx = 0.012f * sinf(t * (TWO_PI / 23.0f));
        ty = 0.007f * sinf(t * (TWO_PI / 17.0f));
        tau = 0.50f;
    } else if ((app->has_anim || app->is_preview) && app->has_parallax) {
        // Irrational/coprime 23:17 Lissajous idle drift
        tx = 0.0022f * sinf(t * (TWO_PI / 23.0f));
        ty = 0.0016f * sinf(t * (TWO_PI / 17.0f));
        tau = 1.40f;
    } else {
        // Static SVG: relax strictly to (0, 0) so we drop to 0 fps / 0% CPU
        tx = 0.0f;
        ty = 0.0f;
        tau = 1.40f;
    }

    float alpha = (dt > 0.0f) ? (1.0f - expf(-dt / tau)) : 1.0f;
    app->gaze_x += (tx - app->gaze_x) * alpha;
    app->gaze_y += (ty - app->gaze_y) * alpha;

    if (active_gaze && (now - app->last_pointer_time) >= 0.5 &&
        fabsf(app->gaze_x - app->gaze_target_x) <= 0.002f &&
        fabsf(app->gaze_y - app->gaze_target_y) <= 0.002f) {
        app->pointer_active = false;
    }

    if (fabsf(app->gaze_x - tx) < 0.00004f && fabsf(app->gaze_y - ty) < 0.00004f) {
        app->gaze_x = tx;
        app->gaze_y = ty;
    } else {
        moving = true;
    }

    if (app->has_anim) moving = true;
    if (app->is_screensaver && app->has_parallax) moving = true;
    if (app->is_preview && app->has_parallax) moving = true;
    return moving;
}

// Returns target FPS:
//   < 0  => paused / sleep indefinitely (0% CPU)
//   == 0 => uncapped frame-callback paced (60/120 Hz)
//   > 0  => timer-capped FPS
static int compute_target_fps(App* app, double now, bool physics_active) {
    app->fps_class = FPS_CLASS_OTHER;
    if (!app->is_preview && !app->is_screensaver) {
        if (app->hypr_plugin_active && app->occluded) return -1;
        if (app->on_battery && app->battery_mode == BAT_MODE_OFF) return -1;
    }
    if (!physics_active && !app->need_redraw) return -1;

    int cap = app->user_fps; // 0 = auto

    if (app->is_preview) {
        if (app->fading_in) return cap;
        int pv = (app->on_battery && app->battery_mode == BAT_MODE_20FPS) ? 20 : 30;
        return (cap > 0 && cap < pv) ? cap : pv;
    }

    // What an active scene runs at: the governor's level (the panel's rate
    // or a divisor of it, 60 on a 120 Hz panel), under the user's cap.
    int active = gov_active_cap(&app->gov, cap);

    if (app->fading_in) {
        return active; // 0 => every frame of the panel during the crossfade
    }

    if (app->is_screensaver) {
        if (app->on_battery && app->battery_mode == BAT_MODE_20FPS) {
            return (cap > 0 && cap < 20) ? cap : 20;
        }
        app->fps_class = FPS_CLASS_ACTIVE;
        if (active > 0 && (double)active <= GOV_TOP_FPS) return active;
        return (cap > 0 && cap < 60) ? cap : 60;
    }

    // Background mode
    bool active_input = pointer_input_active(app, now) ||
                        (app->ws_x != app->ws_target || app->ws_v != 0.0f);

    if (app->on_battery && app->battery_mode == BAT_MODE_20FPS) {
        int lim = 20;
        if (!active_input && app->rest_fps > 0) {
            lim = app->rest_fps < 6 ? app->rest_fps : 6;
        }
        return (cap > 0 && cap < lim) ? cap : lim;
    }

    // AC (or battery_mode == full)
    if (app->rest_fps > 0) {
        if (app->cursor_over_window && app->visible_pct < 20.0f) {
            int lim = app->has_custom_rest_fps ? app->rest_fps : 6;
            return (cap > 0 && cap < lim) ? cap : lim;
        }
        // The pointer is on another output: nobody is moving anything here.
        if (!active_input && app->hypr_plugin_active && app->has_pointer_on_output && !app->pointer_on_output) {
            int lim = app->has_custom_rest_fps ? app->rest_fps : (app->rest_fps < 6 ? app->rest_fps : 6);
            app->fps_class = FPS_CLASS_REST;
            return (cap > 0 && cap < lim) ? cap : lim;
        }
        if (!active_input) {
            int lim = app->rest_fps;
            app->fps_class = FPS_CLASS_REST;
            return (cap > 0 && cap < lim) ? cap : lim;
        }
    }
    app->fps_class = FPS_CLASS_ACTIVE;
    return active; // 0 => frame-callback paced at the panel's rate
}

static void arm_timer_ms(int tfd, int ms) {
    struct itimerspec its;
    memset(&its, 0, sizeof(its));
    if (ms > 0) {
        its.it_value.tv_sec = ms / 1000;
        its.it_value.tv_nsec = (long)(ms % 1000) * 1000000L;
    }
    timerfd_settime(tfd, 0, &its, NULL);
}

// Arms the timer for a moment of CLOCK_MONOTONIC, in seconds.
static void arm_timer_at(int tfd, double deadline) {
    struct itimerspec its;
    memset(&its, 0, sizeof(its));
    double whole = floor(deadline);
    its.it_value.tv_sec = (time_t)whole;
    its.it_value.tv_nsec = (long)((deadline - whole) * 1e9);
    if (its.it_value.tv_nsec > 999999999L) its.it_value.tv_nsec = 999999999L;
    if (its.it_value.tv_sec == 0 && its.it_value.tv_nsec == 0) its.it_value.tv_nsec = 1;
    timerfd_settime(tfd, TFD_TIMER_ABSTIME, &its, NULL);
}

static double app_refresh_hz(const App* app) {
    return app->gov.refresh_hz;
}

// Arms the frame timer for the next frame at `fps`, on the beat of the last.
static void arm_frame_timer(App* app, int fps) {
    double period = fps_period_seconds(app_refresh_hz(app), fps);
    app->pace_deadline = pace_next_deadline(app->pace_deadline, now_monotonic(), period);
    arm_timer_at(app->timer_fd, app->pace_deadline);
}

// Should the governor move the active rate? Yes for --fps auto (or none), no
// for an explicit --fps N and for previews; OMARCHY_AMBIENT_SVG_GOVERNOR=1|0
// says otherwise for a background or a screensaver.
static bool governor_wanted(const char* env, int user_fps, bool is_preview) {
    if (is_preview) return false;
    if (env && *env) {
        if (strcmp(env, "1") == 0 || strcasecmp(env, "on") == 0 || strcasecmp(env, "true") == 0) return true;
        if (strcmp(env, "0") == 0 || strcasecmp(env, "off") == 0 || strcasecmp(env, "false") == 0) return false;
    }
    return user_fps == 0;
}

// The panel's refresh rate: the output's current mode, else what the
// launcher read from Hyprland (OMARCHY_AMBIENT_REFRESH), else 60.
static double resolve_refresh_hz(int32_t refresh_mhz, const char* env_refresh) {
    if (refresh_mhz >= 1000) return (double)refresh_mhz / 1000.0;
    if (env_refresh && *env_refresh) {
        char* endp = NULL;
        double v = strtod(env_refresh, &endp);
        if (endp != env_refresh && v >= 1.0 && v <= 1000.0) return v;
    }
    return 60.0;
}

// After each frame drawn: once a second of frames is full, the GPU and CPU
// meters are read and the governor fed. No timer of its own: a scene that
// draws nothing measures nothing and wakes nothing.
static void governor_after_frame(App* app, double now, int fps_class) {
    FpsGovernor* g = &app->gov;
    if (!g->armed) return;
    // On battery the rate is the battery's, not the governor's.
    if (app->on_battery && app->battery_mode == BAT_MODE_20FPS) fps_class = FPS_CLASS_OTHER;
    double dt = 0.0, seconds_fps = 0.0;
    int kind = gov_window_frame(g, now, fps_class, &dt, &seconds_fps);
    if (kind == GOV_SAMPLE_NONE) return;
    if (kind == GOV_SAMPLE_PRIMED) {
        gpu_meter_prime(&app->gpu_meter, now);
        g->cpu_prev = process_cpu_seconds();
        return;
    }

    // Every full second reads the meters, so the next one starts from here.
    double cpu_now = process_cpu_seconds();
    double cpu_busy = dt > 0.0 ? (cpu_now - g->cpu_prev) / dt * 100.0 : -1.0;
    g->cpu_prev = cpu_now;
    double raw = gpu_meter_raw_sample(&app->gpu_meter, now);
    if (kind == GOV_SAMPLE_REST) {
        // What the GPU does while the scene rests is not the active scene's.
        gpu_meter_set_baseline(&app->gpu_meter, raw);
        return;
    }
    if (kind != GOV_SAMPLE_ACTIVE) return;

    int level_before = g->level;
    bool slow_before = g->slow_class;
    GovAction action = gov_feed(g, gpu_meter_net(&app->gpu_meter, raw), cpu_busy, seconds_fps);
    if (action == GOV_HOLD) return;
    if (app->gov_log) {
        fprintf(stderr, "omarchy-ambient-svg: governor %.1f -> %.1f fps%s (gpu %.0f%% cpu %.0f%% at %.1f fps)\n",
                gov_level_fps(g, level_before), gov_level_fps(g, g->level),
                g->slow_class ? " slow-class" : "", g->last_gpu, g->last_cpu, seconds_fps);
    }
    app->pace_deadline = 0.0;
    if (g->slow_class != slow_before) update_surface_geometry(app);
}

// ------------------------------------------------------------------ Rendering

static void scene_clear(const App* app) {
    if (app->is_preview) {
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    } else {
        glClearColor(app->bg_r, app->bg_g, app->bg_b, 1.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT);
}

// What every draw of a frame shares: the program, the grid and the uniforms
// that are the same for all its layers.
static void scene_begin(App* app, float t, float aspect) {
    float scale_f = app->logical_w > 0 ? (float)app->buf_w / (float)app->logical_w : 1.0f;

    glUseProgram(app->prog);
    glBindVertexArray(app->vao);
    glUniform1i(app->u_preview_clip, app->is_preview ? 1 : 0);
    glUniform2f(app->u_viewport_px, (float)app->buf_w, (float)app->buf_h);
    glUniform1f(app->u_skew_px, (float)app->preview_skew * scale_f);
    glUniform1f(app->u_inset_px, 2.0f * scale_f);
    glUniform1f(app->u_overscan, app->overscan);
    glUniform1f(app->u_aspect, aspect);
    glUniform1f(app->u_time, t);
    glUniform1i(app->u_tex, 0);
    glUniform1i(app->u_solid_mode, 0);
    glActiveTexture(GL_TEXTURE0);
}

// A layer's texture and uniforms: set once per layer and frame, however many
// rects it is then drawn into.
static void layer_bind(App* app, const GpuLayer* L, float t) {
    glBindTexture(GL_TEXTURE_2D, L->tex);

    glUniform4f(app->u_rect, L->rect_x, L->rect_y, L->rect_w, L->rect_h);
    glUniform2f(app->u_parallax, (app->gaze_x + app->ws_x) * L->depth, app->gaze_y * L->depth);
    glUniform2f(app->u_scroll, L->scroll_x * t, L->scroll_y * t);
    glUniform1f(app->u_spin_angle, L->spin * t);
    glUniform2f(app->u_pivot, L->rect_x + 0.5f * L->rect_w, L->rect_y + 0.5f * L->rect_h);
    glUniform2f(app->u_sway, L->sway_amp, L->sway_hz);
    glUniform1f(app->u_sway_phase, L->sway_phase);
    glUniform1i(app->u_anchor, L->anchor);
    glUniform1i(app->u_shader, L->shader);

    float alpha = 1.0f;
    if (L->pulse_amp > 0.0f) {
        alpha = 1.0f - L->pulse_amp * 0.5f * (1.0f - cosf(TWO_PI * L->pulse_hz * t));
    }

    // Light mode additive safety: render additive as 0.65x normal premultiplied alpha
    float additive = 0.0f;
    if (L->blend == OM_BLEND_ADD) {
        if (app->is_light) {
            alpha *= 0.65f;
            additive = 0.0f;
        } else {
            additive = 1.0f;
        }
    }
    glUniform1f(app->u_alpha, alpha);
    glUniform1f(app->u_additive, additive);
}

static void set_blend(App* app, bool on) {
    if (app->blend_on == on) return;
    app->blend_on = on;
    if (on) glEnable(GL_BLEND);
    else glDisable(GL_BLEND);
}

// Can the layer's opaque texels go without blending? At full strength they
// write what they hold over what is there, blended or not. A pulse or an
// additive layer changes its alpha, and a preview's is cut by its mask.
static bool layer_may_skip_blend(const App* app, const GpuLayer* L) {
    return !app->is_preview && L->pulse_amp <= 0.0f && L->blend != OM_BLEND_ADD;
}

// Does the layer cover every pixel of the buffer this frame, opaque all
// over? Then nothing that was there shows, and the buffer needs no clear.
static bool layer_covers_buffer(const App* app, const GpuLayer* L) {
    if (!(L->flags & OM_LAYER_FLAG_OPAQUE) || !layer_may_skip_blend(app, L)) return false;
    if (L->occ_mask != OM_OCC_FULL) return false;
    if (L->sway_amp != 0.0f || L->spin != 0.0f) return false;
    float px = (app->gaze_x + app->ws_x) * L->depth + 0.5f;
    float py = app->gaze_y * L->depth + 0.5f;
    float x0 = (L->rect_x - 0.5f) * app->overscan + px;
    float x1 = (L->rect_x + L->rect_w - 0.5f) * app->overscan + px;
    float y0 = (L->rect_y - 0.5f) * app->overscan + py;
    float y1 = (L->rect_y + L->rect_h - 0.5f) * app->overscan + py;
    return x0 <= 0.0f && y0 <= 0.0f && x1 >= 1.0f && y1 >= 1.0f;
}

static void draw_cell_runs(const uint8_t* starts, const uint8_t* lengths, int n) {
    for (int r = 0; r < n; r++) {
        glDrawElements(GL_TRIANGLES, (GLsizei)lengths[r] * 6, GL_UNSIGNED_SHORT,
                       (const void*)((size_t)starts[r] * 6u * sizeof(GLushort)));
    }
}

// The layer's quad, bound by the caller: only the grid cells its texels can
// show in, the opaque ones without blending.
static void layer_draw_cells(App* app, const GpuLayer* L) {
    if (!layer_may_skip_blend(app, L) || L->n_opq == 0) {
        set_blend(app, true);
        draw_cell_runs(L->run_start, L->run_len, L->n_runs);
        return;
    }
    set_blend(app, false);
    draw_cell_runs(L->opq_start, L->opq_len, L->n_opq);
    if (L->n_mix > 0) {
        set_blend(app, true);
        draw_cell_runs(L->mix_start, L->mix_len, L->n_mix);
    }
}

// The buffer pixels a layer's quad can reach this frame, as a rect in GL's
// bottom-left coordinates: the vertex shader's own arithmetic, with the sway
// at its widest and a spin at any angle, and a pixel to spare on every side.
static RectI layer_bounds_px(const App* app, const GpuLayer* L, float aspect) {
    float x0 = L->rect_x, y0 = L->rect_y;
    float x1 = x0 + L->rect_w, y1 = y0 + L->rect_h;
    float cx = L->rect_x + 0.5f * L->rect_w, cy = L->rect_y + 0.5f * L->rect_h;

    if (L->sway_amp != 0.0f) {
        float amp = fabsf(L->sway_amp);
        if (L->anchor == 2 || L->anchor == 3) {
            y0 -= amp;
            y1 += amp;
        } else {
            x0 -= amp;
            x1 += amp;
        }
    }
    if (L->spin != 0.0f && aspect > 0.0f) {
        // Whatever the angle, the quad stays inside the circle through its
        // farthest corner, which the shader draws in aspect-corrected space.
        float hx = fmaxf(cx - x0, x1 - cx) * aspect;
        float hy = fmaxf(cy - y0, y1 - cy);
        float r = sqrtf(hx * hx + hy * hy);
        x0 = cx - r / aspect;
        x1 = cx + r / aspect;
        y0 = cy - r;
        y1 = cy + r;
    }

    float ox = 0.5f + (app->gaze_x + app->ws_x) * L->depth;
    float oy = 0.5f + app->gaze_y * L->depth;
    int left = (int)floorf(((x0 - 0.5f) * app->overscan + ox) * (float)app->buf_w) - 1;
    int right = (int)ceilf(((x1 - 0.5f) * app->overscan + ox) * (float)app->buf_w) + 1;
    int top = (int)floorf(((y0 - 0.5f) * app->overscan + oy) * (float)app->buf_h) - 1;
    int bottom = (int)ceilf(((y1 - 0.5f) * app->overscan + oy) * (float)app->buf_h) + 1;
    return (RectI){ left, app->buf_h - bottom, right - left, bottom - top };
}

static bool rects_intersect(RectI a, RectI b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// The parts of r outside c, at most four, into out. Returns how many.
static int rect_subtract(RectI r, RectI c, RectI* out) {
    if (!rects_intersect(r, c)) {
        out[0] = r;
        return 1;
    }
    int n = 0;
    int r_x2 = r.x + r.w, r_y2 = r.y + r.h;
    int c_x2 = c.x + c.w, c_y2 = c.y + c.h;
    int mid_y1 = r.y > c.y ? r.y : c.y;
    int mid_y2 = r_y2 < c_y2 ? r_y2 : c_y2;
    if (c.y > r.y) out[n++] = (RectI){ r.x, r.y, r.w, c.y - r.y };
    if (c_y2 < r_y2) out[n++] = (RectI){ r.x, c_y2, r.w, r_y2 - c_y2 };
    if (c.x > r.x) out[n++] = (RectI){ r.x, mid_y1, c.x - r.x, mid_y2 - mid_y1 };
    if (c_x2 < r_x2) out[n++] = (RectI){ c_x2, mid_y1, r_x2 - c_x2, mid_y2 - mid_y1 };
    return n;
}

// Rewrites n rects as rects that cover the same pixels and never overlap. A
// translucent layer drawn into each of them then blends every pixel once;
// rounded out to buffer pixels at a fractional scale, neighbouring rects of
// the compositor share a row or a column. Returns how many there are, or -1
// when they do not fit in cap.
static int rects_make_disjoint(const RectI* in, int n, RectI* out, int cap) {
    int count = 0;
    for (int i = 0; i < n; i++) {
        RectI pieces[MAX_SCISSOR_RECTS];
        int n_pieces = 1;
        int placed = count;
        pieces[0] = in[i];
        for (int j = 0; j < placed && n_pieces > 0; j++) {
            RectI next[MAX_SCISSOR_RECTS];
            int n_next = 0;
            for (int k = 0; k < n_pieces; k++) {
                if (n_next + 4 > MAX_SCISSOR_RECTS) return -1;
                n_next += rect_subtract(pieces[k], out[j], next + n_next);
            }
            memcpy(pieces, next, (size_t)n_next * sizeof(RectI));
            n_pieces = n_next;
        }
        if (count + n_pieces > cap) return -1;
        memcpy(out + count, pieces, (size_t)n_pieces * sizeof(RectI));
        count += n_pieces;
    }
    return count;
}

// The whole frame in one pass.
static void draw_scene_pass(App* app) {
    float t = (float)app->anim_time;
    float aspect = app->buf_h > 0 ? (float)app->buf_w / (float)app->buf_h : 1.0f;

    // An opaque bottom layer over all of the buffer leaves nothing of a clear
    // to see. The buffer's old contents are given up instead, so a tiling GPU
    // neither clears its tiles nor loads the last frame into them.
    if (app->layer_count > 0 && layer_covers_buffer(app, &app->layers[0])) {
        const GLenum attachments[1] = { GL_COLOR };
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, attachments);
    } else {
        scene_clear(app);
    }
    scene_begin(app, t, aspect);

    // In preview mode, paint bg_deep strictly inside the slanted slice clip
    if (app->is_preview) {
        glUniform1i(app->u_solid_mode, 1);
        glUniform3f(app->u_solid_color, app->bg_r, app->bg_g, app->bg_b);
        glDrawElements(GL_TRIANGLES, GRID_INDICES, GL_UNSIGNED_SHORT, 0);
        glUniform1i(app->u_solid_mode, 0);
    }

    for (int i = 0; i < app->layer_count; i++) {
        const GpuLayer* L = &app->layers[i];
        if (L->occ_mask == 0) continue;
        layer_bind(app, L, t);
        layer_draw_cells(app, L);
    }
    set_blend(app, true);

    // Smooth crossfade from OMARCHY_AMBIENT_FROM_STILL (`mix(still, scene, smoothstep)`),
    // or premultiplied fade-in when no outgoing still texture was supplied.
    if (app->fading_in && app->fade_in_ms > 0) {
        double now = now_monotonic();
        if (app->fade_start_time <= 0.0) app->fade_start_time = now;
        double elapsed_ms = (now - app->fade_start_time) * 1000.0;
        if (elapsed_ms >= (double)app->fade_in_ms) {
            app->fading_in = false;
            release_still_texture(app);
            update_opaque_region(app, !app->is_preview);
        } else {
            float fade = still_crossfade_smoothstep(elapsed_ms, app->fade_in_ms);
            glUniform4f(app->u_rect, 0.0f, 0.0f, 1.0f, 1.0f);
            glUniform2f(app->u_parallax, 0.0f, 0.0f);
            glUniform1f(app->u_overscan, 1.0f);
            glUniform2f(app->u_sway, 0.0f, 0.0f);
            glUniform1f(app->u_spin_angle, 0.0f);
            if (app->still_tex != 0) {
                glBindTexture(GL_TEXTURE_2D, app->still_tex);
                glUniform2f(app->u_scroll, 0.0f, 0.0f);
                glUniform1i(app->u_shader, 0);
                glUniform1f(app->u_additive, 0.0f);
                glUniform1i(app->u_solid_mode, 0);
                glUniform1f(app->u_alpha, 1.0f - fade);
                glDrawElements(GL_TRIANGLES, GRID_INDICES, GL_UNSIGNED_SHORT, 0);
            } else {
                glUniform1i(app->u_solid_mode, 1);
                glUniform3f(app->u_solid_color, 0.0f, 0.0f, 0.0f);
                glBlendColor(0.0f, 0.0f, 0.0f, fade);
                glBlendFunc(GL_ZERO, GL_CONSTANT_ALPHA);
                glDrawElements(GL_TRIANGLES, GRID_INDICES, GL_UNSIGNED_SHORT, 0);
                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                glUniform1i(app->u_solid_mode, 0);
            }
            app->need_redraw = true;
        }
    }

    glBindVertexArray(0);
}

// The frame through what windows leave to see: n rects of buffer pixels in
// GL's coordinates, none overlapping another. The layers are the outer loop,
// so each one's texture and uniforms are set once instead of once per rect,
// and a layer is drawn only into the rects its quad can reach.
static void draw_scene_scissored(App* app, const RectI* rects, int n) {
    float t = (float)app->anim_time;
    float aspect = app->buf_h > 0 ? (float)app->buf_w / (float)app->buf_h : 1.0f;

    // Nothing to clear under an opaque bottom layer that covers the buffer.
    if (!(app->layer_count > 0 && layer_covers_buffer(app, &app->layers[0]))) {
        for (int r = 0; r < n; r++) {
            glScissor(rects[r].x, rects[r].y, rects[r].w, rects[r].h);
            scene_clear(app);
        }
    }

    scene_begin(app, t, aspect);
    for (int i = 0; i < app->layer_count; i++) {
        const GpuLayer* L = &app->layers[i];
        if (L->occ_mask == 0) continue;
        RectI reach = layer_bounds_px(app, L, aspect);
        bool bound = false;
        for (int r = 0; r < n; r++) {
            if (!rects_intersect(reach, rects[r])) continue;
            if (!bound) {
                layer_bind(app, L, t);
                bound = true;
            }
            glScissor(rects[r].x, rects[r].y, rects[r].w, rects[r].h);
            layer_draw_cells(app, L);
        }
    }
    set_blend(app, true);

    glBindVertexArray(0);
}

static void render_frame(App* app) {
    if (app->buf_w <= 0 || app->buf_h <= 0) return;

    const char* active_out = app->output_name[0]
        ? app->output_name
        : (app->chosen_output_idx >= 0 ? app->outputs[app->chosen_output_idx].name : "");
    if (!app->is_preview && om_drm_output_is_dpms_off(active_out)) {
        app->need_redraw = false;
        return;
    }

    glViewport(0, 0, app->buf_w, app->buf_h);

    double hud_now = now_monotonic();
    bool hud_was = app->fps_hud.enabled;
    bool hud_on = om_fps_hud_poll(&app->fps_hud, hud_now, app->is_preview);
    if (hud_was && !hud_on) {
        // Erase HUD across all swapchain backbuffers cleanly on toggle-off.
        app->need_full_redraw = true;
        app->full_init_frames = 4;
        app->frames_since_rect_change = 0;
    }
    bool force_full = app->need_full_redraw || app->fading_in || hud_on;
    bool use_scissor = (!app->is_preview && !app->is_screensaver &&
                        app->hypr_plugin_active && !force_full &&
                        !app->opaque_rects_overflow &&
                        app->opaque_rect_count > 0 && app->opaque_rect_count <= MAX_DAMAGE_RECTS &&
                        app->logical_w > 0 && app->logical_h > 0);
    if (use_scissor) {
        EGLint age = 0;
        bool query_ok = app->has_buffer_age &&
                        (eglQuerySurface(app->egl_dpy, app->egl_surf, EGL_BUFFER_AGE_EXT, &age) == EGL_TRUE);
        if (!should_scissor_for_buffer_age(app->has_buffer_age, query_ok, age,
                                           app->frames_since_rect_change, app->full_init_frames)) {
            use_scissor = false;
        }
    }
    if (app->full_init_frames > 0) {
        app->full_init_frames--;
    }

    RectI clip[MAX_SCISSOR_RECTS];
    EGLint dmg[MAX_SCISSOR_RECTS * 4];
    int n_dmg = 0;

    if (use_scissor) {
        double sx = (double)app->buf_w / (double)app->logical_w;
        double sy = (double)app->buf_h / (double)app->logical_h;
        RectI px[MAX_DAMAGE_RECTS];
        int n_px = 0;
        for (int i = 0; i < app->opaque_rect_count; i++) {
            const RectI* r = &app->opaque_rects[i];
            int bx1 = (int)floor((double)r->x * sx);
            int by1 = (int)floor((double)r->y * sy);
            int bx2 = (int)ceil((double)(r->x + r->w) * sx);
            int by2 = (int)ceil((double)(r->y + r->h) * sy);
            if (bx1 < 0) bx1 = 0;
            if (by1 < 0) by1 = 0;
            if (bx2 > app->buf_w) bx2 = app->buf_w;
            if (by2 > app->buf_h) by2 = app->buf_h;
            int bw = bx2 - bx1;
            int bh = by2 - by1;
            if (bw <= 0 || bh <= 0) continue;
            px[n_px++] = (RectI){ bx1, app->buf_h - by2, bw, bh };
        }
        n_dmg = rects_make_disjoint(px, n_px, clip, MAX_SCISSOR_RECTS);
        int64_t area = 0;
        for (int i = 0; i < n_dmg; i++) {
            dmg[i * 4 + 0] = clip[i].x;
            dmg[i * 4 + 1] = clip[i].y;
            dmg[i * 4 + 2] = clip[i].w;
            dmg[i * 4 + 3] = clip[i].h;
            area += (int64_t)clip[i].w * (int64_t)clip[i].h;
        }
        // If damage covers almost entire screen, one full pass is faster
        if (n_dmg <= 0 || area >= (int64_t)((double)app->buf_w * (double)app->buf_h * 0.85)) {
            use_scissor = false;
        }
    }

    if (use_scissor) {
        glEnable(GL_SCISSOR_TEST);
        draw_scene_scissored(app, clip, n_dmg);
        glDisable(GL_SCISSOR_TEST);
    } else {
        glDisable(GL_SCISSOR_TEST);
        draw_scene_pass(app);
    }

    if (hud_on) {
        om_fps_hud_draw(&app->fps_hud, hud_now, app->buf_w, app->buf_h, app->logical_w, app->is_preview);
        app->blend_on = true;
    }

    if (!app->frame_cb) {
        app->frame_cb = wl_surface_frame(app->surface);
        wl_callback_add_listener(app->frame_cb, &frame_listener, app);
        app->frame_pending = true;
    }

    if (use_scissor && app->swap_damage_fn && n_dmg > 0) {
        app->swap_damage_fn(app->egl_dpy, app->egl_surf, dmg, n_dmg);
    } else {
        eglSwapBuffers(app->egl_dpy, app->egl_surf);
    }

    if (app->fading_in) {
        // Intermediate fade frames must not satisfy post-fade back-buffer age checks.
        app->frames_since_rect_change = 0;
        if (app->full_init_frames < 4) app->full_init_frames = 4;
    } else if (app->frames_since_rect_change < 1000000) {
        app->frames_since_rect_change++;
    }
    app->need_redraw = app->fading_in;
    app->need_full_redraw = false;
}

// ------------------------------------------------------------------ Auto-poster helper

static void resolve_auto_poster_path(App* app) {
    app->auto_poster_path[0] = '\0';
    if (!app->is_preview) return;
    const char* source = getenv("OMARCHY_AMBIENT_SOURCE");
    if (!source || !*source) return;

    // Check if scene already ships its own poster
    const char* src_dir = getenv("OMARCHY_AMBIENT_SOURCE_DIR");
    char dir_fallback[PATH_MAX];
    if (!src_dir || !*src_dir) {
        snprintf(dir_fallback, sizeof(dir_fallback), "%s", app->scene_path);
        src_dir = dirname(dir_fallback);
    }
    static const char* const exts[] = { ".jpg", ".png", ".webp" };
    for (int i = 0; i < 3; i++) {
        char own[PATH_MAX];
        snprintf(own, sizeof(own), "%s/poster%s", src_dir, exts[i]);
        if (access(own, F_OK) == 0) return;
        snprintf(own, sizeof(own), "%s/%s%s", src_dir, source, exts[i]);
        if (access(own, F_OK) == 0) return;
    }

    const char* xdg_cache = getenv("XDG_CACHE_HOME");
    const char* home = getenv("HOME");
    if (!home) home = "";
    char cache_poster[PATH_MAX];
    if (xdg_cache && *xdg_cache) {
        snprintf(cache_poster, sizeof(cache_poster), "%s/omarchy-ambient/web/posters/%s.png", xdg_cache, source);
    } else {
        snprintf(cache_poster, sizeof(cache_poster), "%s/.cache/omarchy-ambient/web/posters/%s.png", home, source);
    }

    struct stat st_scene, st_poster;
    if (stat(app->scene_path, &st_scene) == 0 && stat(cache_poster, &st_poster) == 0) {
        if (st_poster.st_mtime >= st_scene.st_mtime) return;
    }
    snprintf(app->auto_poster_path, sizeof(app->auto_poster_path), "%s", cache_poster);
}

// ------------------------------------------------------------------ Usage & Main

static void print_usage(FILE* out) {
    fprintf(out,
        "Usage: omarchy-ambient-svg <scene.svg> [options]\n"
        "  --check                 Validate SVG + layers + librsvg load headlessly\n"
        "  --poster <out.png>      Render themed poster PNG headlessly\n"
        "  --preview <skew>        Carousel live preview mode with slanted clip\n"
        "  --preview-rect x,y,w,h  Preview box in logical pixels (or OMARCHY_AMBIENT_RECT)\n"
        "  --output <name>         Target Wayland output name\n"
        "  --layer <layer>         bottom | overlay | background | top\n"
        "  --fps <N|auto>          Frame rate cap (1..240), or auto: the panel's rate up to\n"
        "                          75 Hz, a divisor of it above (120 -> 60), lowered while\n"
        "                          the GPU or this process is over 35 %% busy\n"
        "                          (OMARCHY_AMBIENT_SVG_GOVERNOR=0|1 turns that off or on)\n"
        "  --fade-in <ms>          Smooth premultiplied fade-in over outgoing background\n"
        "  --namespace <ns>        Layer surface namespace\n");
}

static enum zwlr_layer_shell_v1_layer resolve_layer_enum(const App* app) {
    if (app->layer_str[0]) {
        if (strcmp(app->layer_str, "background") == 0) return ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
        if (strcmp(app->layer_str, "top") == 0) return ZWLR_LAYER_SHELL_V1_LAYER_TOP;
        if (strcmp(app->layer_str, "overlay") == 0) return ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
        return ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
    }
    if (app->is_preview || app->is_screensaver) return ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    return ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
}

#ifdef OMARCHY_AMBIENT_SVG_UNIT_TEST
#define main om_svg_app_main
#endif

int main(int argc, char** argv) {
    // Keep NVIDIA out of P2 performance state and return freed heap promptly
    setenv("CUDA_DISABLE_PERF_BOOST", "1", 0);
#ifdef __GLIBC__
    mallopt(M_TRIM_THRESHOLD, 0);
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
#endif

    App app;
    memset(&app, 0, sizeof(app));
    app.hypr_fd = -1;
    app.timer_fd = -1;
    app.chosen_output_idx = -1;
    // No fractional scale until the compositor sends one, which Hyprland does
    // only once the surface shows. Until then the output's own scale sizes
    // the buffer: the layers are rasterized once, at that size, and at 1x on
    // a 2x panel they were stretched to twice their pixels for good.
    app.scale_120 = 0;
    app.int_scale = 1;
    app.visible_pct = 100.0f;
    app.pointer_on_output = true;
    for (int i = 0; i < 3; i++) app.gpu_meter.fds[i] = -1;

    bool mode_check = false;
    const char* poster_out = NULL;
    double t_main = now_monotonic();

    // Read environment defaults first (CLI flags override them)
    snprintf(app.output_name, sizeof(app.output_name), "%s", env_or("OMARCHY_AMBIENT_OUTPUT", ""));
    const char* placement = env_or("OMARCHY_AMBIENT_PLACEMENT", "background");
    if (strcmp(placement, "screensaver") == 0) app.is_screensaver = true;
    snprintf(app.layer_str, sizeof(app.layer_str), "%s", env_or("OMARCHY_AMBIENT_LAYER", ""));
    snprintf(app.ns_str, sizeof(app.ns_str), "%s", env_or("OMARCHY_AMBIENT_NAMESPACE", ""));

    const char* env_fps = env_or("OMARCHY_AMBIENT_FPS", env_or("OMARCHY_AMBIENT_SETTING_FPS", "auto"));
    app.user_fps = parse_fps_str(env_fps);
    app.rest_fps = parse_rest_fps_str(getenv("OMARCHY_AMBIENT_SETTING_REST_FPS"), 10, &app.has_custom_rest_fps);
    const char* env_es = getenv("OMARCHY_AMBIENT_ENERGY_SAVER");
    if (env_es && (!strcmp(env_es, "0") || !strcasecmp(env_es, "off") || !strcasecmp(env_es, "false"))) {
        app.rest_fps = 0;
        app.has_custom_rest_fps = true;
    }

    snprintf(app.from_still_path, sizeof(app.from_still_path), "%s",
             env_or("OMARCHY_AMBIENT_FROM_STILL", ""));
    app.fade_in_ms = resolve_initial_fade_ms(getenv("OMARCHY_AMBIENT_FADE_MS"), app.from_still_path);

    const char* bat_mode = env_or("OMARCHY_AMBIENT_ON_BATTERY", "20fps");
    if (strcmp(bat_mode, "full") == 0) app.battery_mode = BAT_MODE_FULL;
    else if (strcmp(bat_mode, "off") == 0) app.battery_mode = BAT_MODE_OFF;
    else app.battery_mode = BAT_MODE_20FPS;

    snprintf(app.power_supplies_path, sizeof(app.power_supplies_path), "%s",
             env_or("OMARCHY_AMBIENT_POWER_SUPPLIES", "/sys/class/power_supply"));

    if (parse_rect_str(getenv("OMARCHY_AMBIENT_RECT"), &app.preview_rect)) {
        app.has_preview_rect = true;
    }

    // Parse CLI arguments
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--check") == 0) {
            mode_check = true;
        } else if (strcmp(argv[i], "--poster") == 0 && i + 1 < argc) {
            poster_out = argv[++i];
        } else if (strcmp(argv[i], "--preview") == 0) {
            app.is_preview = true;
            if (i + 1 < argc && (isdigit((unsigned char)argv[i + 1][0]) ||
                (argv[i + 1][0] == '-' && isdigit((unsigned char)argv[i + 1][1])))) {
                int sk = (int)strtol(argv[++i], NULL, 10);
                if (sk < -200) sk = -200;
                if (sk > 200) sk = 200;
                app.preview_skew = sk;
            }
        } else if (strcmp(argv[i], "--preview-rect") == 0 && i + 1 < argc) {
            if (!parse_rect_str(argv[++i], &app.preview_rect)) {
                fprintf(stderr, "omarchy-ambient-svg: invalid --preview-rect\n");
                return 2;
            }
            app.has_preview_rect = true;
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            snprintf(app.output_name, sizeof(app.output_name), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--layer") == 0 && i + 1 < argc) {
            snprintf(app.layer_str, sizeof(app.layer_str), "%s", argv[++i]);
            if (strcmp(app.layer_str, "overlay") == 0 && !app.is_preview &&
                !getenv("OMARCHY_AMBIENT_PLACEMENT")) {
                // Explicit --layer overlay without placement keeps overlay layer
            }
        } else if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
            app.user_fps = parse_fps_str(argv[++i]);
        } else if (strcmp(argv[i], "--fade-in") == 0 && i + 1 < argc) {
            int fm = (int)strtol(argv[++i], NULL, 10);
            if (fm < 0) fm = 0;
            if (fm > 3000) fm = 3000;
            app.fade_in_ms = fm;
        } else if (strcmp(argv[i], "--namespace") == 0 && i + 1 < argc) {
            snprintf(app.ns_str, sizeof(app.ns_str), "%s", argv[++i]);
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "omarchy-ambient-svg: unknown option %s\n", argv[i]);
            print_usage(stderr);
            return 2;
        } else if (!app.scene_path) {
            app.scene_path = argv[i];
        } else {
            fprintf(stderr, "omarchy-ambient-svg: unexpected argument %s\n", argv[i]);
            return 2;
        }
    }

    if (!app.scene_path) {
        print_usage(stderr);
        return 2;
    }

    // Headless modes (no Wayland / EGL required)
    if (mode_check) {
        int rc = om_svg_check_file(app.scene_path);
        // What the renderer will draw of each layer: opaque or blended, and
        // the grid cells it skips. It takes a rasterization, so a caller that
        // throws the output away (>/dev/null, as the launcher's check does)
        // or sets OMARCHY_AMBIENT_SVG_CHECK_COVERAGE=0 is spared it.
        const char* cov = getenv("OMARCHY_AMBIENT_SVG_CHECK_COVERAGE");
        struct stat out_st, null_st;
        bool to_null = fstat(STDOUT_FILENO, &out_st) == 0 && stat("/dev/null", &null_st) == 0 &&
                       S_ISCHR(out_st.st_mode) && out_st.st_rdev == null_st.st_rdev;
        if (rc == 0 && !to_null && !(cov && strcmp(cov, "0") == 0)) {
            if (om_svg_print_coverage(app.scene_path, stdout) != 0) {
                fprintf(stderr, "omarchy-ambient-svg: coverage unavailable for %s\n", app.scene_path);
            }
            fflush(stdout);
        }
        return rc;
    }
    if (poster_out) {
        return om_svg_render_poster(app.scene_path, poster_out);
    }

    // Signals (no SA_RESTART so poll() wakes cleanly)
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    probe_power_supplies(app.power_supplies_path, &app.has_charger, &app.on_battery);
    app.last_battery_check = now_monotonic();
    resolve_auto_poster_path(&app);

    if (app.fade_in_ms > 0 && !app.is_preview) {
        app.fading_in = true;
    }

    // 1. Connect to Wayland and create layer surface BEFORE fork/EGL so we know exact output size
    app.display = wl_display_connect(NULL);
    if (!app.display) {
        fprintf(stderr, "omarchy-ambient-svg: cannot connect to Wayland display\n");
        return 1;
    }
    app.registry = wl_display_get_registry(app.display);
    wl_registry_add_listener(app.registry, &registry_listener, &app);
    wl_display_roundtrip(app.display);
    wl_display_roundtrip(app.display); // receive wl_output.name/scale and wl_seat capabilities

    if (!app.compositor || !app.layer_shell) {
        fprintf(stderr, "omarchy-ambient-svg: compositor lacks wl_compositor or zwlr_layer_shell_v1\n");
        return 1;
    }

    struct wl_output* target_output = NULL;
    if (app.output_name[0]) {
        for (int i = 0; i < app.output_count; i++) {
            if (strcmp(app.outputs[i].name, app.output_name) == 0) {
                target_output = app.outputs[i].wl_output;
                app.chosen_output_idx = i;
                app.int_scale = app.outputs[i].scale > 0 ? app.outputs[i].scale : 1;
                break;
            }
        }
    } else if (app.output_count > 0) {
        app.chosen_output_idx = 0;
        app.int_scale = app.outputs[0].scale > 0 ? app.outputs[0].scale : 1;
    }

    // The governor: armed for --fps auto, with the panel's own levels.
    {
        int32_t mhz = app.chosen_output_idx >= 0 ? app.outputs[app.chosen_output_idx].refresh_mhz : 0;
        bool armed = governor_wanted(getenv("OMARCHY_AMBIENT_SVG_GOVERNOR"), app.user_fps, app.is_preview);
        gov_init(&app.gov, resolve_refresh_hz(mhz, getenv("OMARCHY_AMBIENT_REFRESH")), armed);
        const char* gl = getenv("OMARCHY_AMBIENT_SVG_GOVERNOR_LOG");
        app.gov_log = gl && *gl && strcmp(gl, "0") != 0;
        if (armed) {
            gpu_meter_open(&app.gpu_meter, env_or("OMARCHY_AMBIENT_DRM_SYSFS", "/sys/class/drm"));
        }
        if (app.gov_log) {
            fprintf(stderr, "omarchy-ambient-svg: governor %s, %.2f Hz, top %.1f fps, floor %.1f fps, gpu meter %d\n",
                    armed ? "armed" : "off", app.gov.refresh_hz, gov_level_fps(&app.gov, 0),
                    gov_level_fps(&app.gov, app.gov.n_levels - 1), app.gpu_meter.kind);
        }
    }

    app.surface = wl_compositor_create_surface(app.compositor);
    // A viewport whenever the compositor has them, fractional scale or not:
    // it lets the buffer be smaller than the surface (update_surface_geometry).
    if (app.viewporter) {
        app.viewport = wp_viewporter_get_viewport(app.viewporter, app.surface);
        if (app.frac_mgr) {
            app.frac_scale = wp_fractional_scale_manager_v1_get_fractional_scale(app.frac_mgr, app.surface);
            wp_fractional_scale_v1_add_listener(app.frac_scale, &frac_listener, &app);
        }
    }

    const char* ns = app.ns_str[0] ? app.ns_str
                                   : (app.is_preview ? "omarchy-ambient-selector-web" : "omarchy-ambient");
    app.layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        app.layer_shell, app.surface, target_output, resolve_layer_enum(&app), ns);
    zwlr_layer_surface_v1_add_listener(app.layer_surface, &layer_listener, &app);
    zwlr_layer_surface_v1_set_exclusive_zone(app.layer_surface, -1);

    if (app.is_screensaver) {
        zwlr_layer_surface_v1_set_keyboard_interactivity(
            app.layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    } else {
        zwlr_layer_surface_v1_set_keyboard_interactivity(
            app.layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
    }

    if (app.is_preview && app.has_preview_rect) {
        zwlr_layer_surface_v1_set_anchor(app.layer_surface,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
        zwlr_layer_surface_v1_set_margin(app.layer_surface,
            app.preview_rect.y, 0, 0, app.preview_rect.x);
        zwlr_layer_surface_v1_set_size(app.layer_surface,
            (uint32_t)app.preview_rect.w, (uint32_t)app.preview_rect.h);
    } else {
        zwlr_layer_surface_v1_set_anchor(app.layer_surface,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_size(app.layer_surface, 0, 0);
    }

    wl_surface_commit(app.surface);
    while (!app.configured && !app.closed && !g_quit) {
        if (wl_display_dispatch(app.display) < 0) {
            fprintf(stderr, "omarchy-ambient-svg: Wayland connection lost during configure\n");
            return 1;
        }
    }
    if (app.closed || g_quit) return 0;

    // 2. Forked memfd rasterizer child BEFORE EGL initialization (0 bytes librsvg/cairo heap in parent!)
    // The parent brings EGL up while it works (step 3).
    int memfd = memfd_create("omarchy-svg", MFD_CLOEXEC);
    if (memfd < 0) {
        fprintf(stderr, "omarchy-ambient-svg: memfd_create failed: %s\n", strerror(errno));
        return 1;
    }
    int still_memfd = -1;
    if (!app.is_preview && app.fade_in_ms > 0 && app.from_still_path[0]) {
        still_memfd = memfd_create("omarchy-svg-still", MFD_CLOEXEC);
    }

    // OMARCHY_AMBIENT_SVG_TIMING=1 says where the start went, once the first
    // frame is out. The child ends in its own time, so it leaves the moment
    // it did in a page it shares with this process.
    const char* timing_env = getenv("OMARCHY_AMBIENT_SVG_TIMING");
    bool timing = timing_env && *timing_env && strcmp(timing_env, "0") != 0;
    double* raster_done = NULL;
    if (timing) {
        raster_done = (double*)mmap(NULL, sizeof(double), PROT_READ | PROT_WRITE,
                                    MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (raster_done == MAP_FAILED) raster_done = NULL;
    }

    double t_fork = now_monotonic();
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "omarchy-ambient-svg: fork failed: %s\n", strerror(errno));
        if (still_memfd >= 0) close(still_memfd);
        close(memfd);
        return 1;
    }
    if (pid == 0) {
        char cache_dir[PATH_MAX];
        bool cached = om_layer_cache_dir(cache_dir, sizeof(cache_dir));
        // Snapshot code/library digest once BEFORE spawning still_thread so
        // concurrent dlopen(libwebp)/gdk-pixbuf in still_thread cannot change
        // the layer cache key between cold run 1 and warm run 2 (#121).
        OmLayerKey code_digest;
        const OmLayerKey* code_ptr = (cached && om_layer_code_digest(&code_digest)) ? &code_digest : NULL;
        OmLayerKey still_key;
        bool still_keyed = cached && still_memfd >= 0 &&
                           om_still_cache_key_code(&still_key, app.from_still_path, app.buf_w, app.buf_h, code_ptr);
        // The still alongside the layers, not after them: the start waits
        // for the slower of the two instead of both.
        OmStillJob still_job = { still_memfd, app.from_still_path, app.buf_w, app.buf_h,
                                 still_keyed ? cache_dir : NULL, still_keyed ? &still_key : NULL };
        pthread_t still_thread;
        bool still_threaded = still_memfd >= 0 &&
                              pthread_create(&still_thread, NULL, om_still_job_run, &still_job) == 0;
        int rc = om_rasterize_to_memfd_cached_code(
            memfd, app.scene_path, app.buf_w, app.buf_h,
            app.on_battery, app.is_preview, app.auto_poster_path,
            cached ? cache_dir : NULL, code_ptr);
        if (still_threaded) {
            pthread_join(still_thread, NULL);
        } else if (rc == 0 && still_memfd >= 0) {
            om_still_job_run(&still_job);
        }
        if (raster_done) *raster_done = now_monotonic();
        _exit(rc);
    }

    // 3. Initialize EGL / GLES 3.0 while the child rasterizes: neither waits
    // for the other, and the child, forked before any of it, has none of it.
    bool egl_ok = init_egl_and_gl(&app);
    double t_egl = now_monotonic();

    // Whatever became of EGL, the child is left to finish: it may be writing
    // the scene's poster.
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }
    if (!egl_ok) {
        if (still_memfd >= 0) close(still_memfd);
        close(memfd);
        return 1;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "omarchy-ambient-svg: rasterizer child failed\n");
        if (still_memfd >= 0) close(still_memfd);
        close(memfd);
        return 1;
    }
    double t_raster = (raster_done && *raster_done > 0.0) ? *raster_done : now_monotonic();
    if (raster_done) munmap(raster_done, sizeof(double));

    // 4. Upload textures from memfd
    double t_upload = now_monotonic();
    if (!upload_layers_from_memfd(&app, memfd)) {
        if (still_memfd >= 0) close(still_memfd);
        close(memfd);
        return 1;
    }
    close(memfd);
    if (still_memfd >= 0) {
        upload_still_from_memfd(&app, still_memfd);
        close(still_memfd);
    }
    if (!app.still_tex && !app.egl_has_alpha) app.fading_in = false;
#ifdef __GLIBC__
    malloc_trim(0);
#endif
    update_opaque_region(&app, !app.is_preview && (!app.fading_in || app.still_tex != 0 || !app.egl_has_alpha));
    double t_uploaded = now_monotonic();

    // 5. Hyprland IPC & timerfd
    hypr_init(&app);

    app.timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (app.timer_fd < 0) {
        fprintf(stderr, "omarchy-ambient-svg: timerfd_create failed\n");
        return 1;
    }

    app.start_time = now_monotonic();
    app.last_frame_time = app.start_time;
    app.last_pointer_time = app.start_time - 10.0;
    app.need_redraw = true;
    app.need_full_redraw = true;
    app.full_init_frames = 4;

    // Initial render
    step_physics(&app, app.start_time);
    render_frame(&app);
    if (timing) {
        fprintf(stderr,
                "omarchy-ambient-svg: timing raster=%.1fms egl=%.1fms upload=%.1fms first_frame=%.1fms\n",
                (t_raster - t_fork) * 1000.0, (t_egl - t_fork) * 1000.0,
                (t_uploaded - t_upload) * 1000.0, (now_monotonic() - t_main) * 1000.0);
    }

    // 6. Event-driven poll loop (0% CPU when occluded or static-settled)
    int wl_fd = wl_display_get_fd(app.display);
    bool timer_due = false;

    while (!g_quit && !app.closed) {
        double now = now_monotonic();

        // Periodically refresh battery status (every 5s while awake)
        if (app.has_charger && (now - app.last_battery_check) >= 5.0) {
            bool hc = false, ob = false;
            probe_power_supplies(app.power_supplies_path, &hc, &ob);
            bool budget_changed = (ob != app.on_battery);
            app.has_charger = hc;
            app.on_battery = ob;
            app.last_battery_check = now;
            // The pixel budget follows the charger.
            if (budget_changed) update_surface_geometry(&app);
        }

        bool physics_active = app.fading_in ||
                              app.has_anim ||
                              (app.ws_x != app.ws_target || app.ws_v != 0.0f) ||
                              pointer_input_active(&app, now) ||
                              (app.gaze_x != 0.0f || app.gaze_y != 0.0f) ||
                              ((app.is_screensaver || app.is_preview) && app.has_parallax);

        int fps = compute_target_fps(&app, now, physics_active);
        int fps_class = app.fps_class;

        if (fps < 0) {
            // Occluded or static-settled: disarm timer, zero wakeups!
            arm_timer_ms(app.timer_fd, 0);
            app.pace_deadline = 0.0;
            timer_due = false;
        } else if (!app.frame_pending && (app.need_redraw || fps == 0 || timer_due)) {
            bool still_moving = step_physics(&app, now);
            render_frame(&app);
            timer_due = false;
            governor_after_frame(&app, now, fps_class);
            int next_fps = compute_target_fps(&app, now, still_moving);
            if (next_fps > 0) {
                arm_frame_timer(&app, next_fps);
            } else {
                arm_timer_ms(app.timer_fd, 0);
                app.pace_deadline = 0.0;
            }
        } else if (fps > 0 && !timer_due) {
            // Ensure timer is armed if we woke up from sleep into capped mode
            struct itimerspec cur;
            if (timerfd_gettime(app.timer_fd, &cur) == 0 &&
                cur.it_value.tv_sec == 0 && cur.it_value.tv_nsec == 0) {
                app.pace_deadline = 0.0;
                arm_frame_timer(&app, fps);
            }
        }

        while (wl_display_prepare_read(app.display) != 0) {
            wl_display_dispatch_pending(app.display);
        }
        if (wl_display_flush(app.display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(app.display);
            break;
        }

        struct pollfd fds[4];
        nfds_t nfds = 0;
        int idx_wl = (int)nfds;
        fds[nfds++] = (struct pollfd){ .fd = wl_fd, .events = POLLIN };
        int idx_tm = (int)nfds;
        fds[nfds++] = (struct pollfd){ .fd = app.timer_fd, .events = POLLIN };
        int idx_hy = -1;
        if (app.hypr_fd >= 0) {
            idx_hy = (int)nfds;
            fds[nfds++] = (struct pollfd){ .fd = app.hypr_fd, .events = POLLIN };
        }
        int idx_in = -1;
        if (app.is_preview) {
            idx_in = (int)nfds;
            fds[nfds++] = (struct pollfd){ .fd = STDIN_FILENO, .events = POLLIN | POLLHUP | POLLERR };
        }

        int pr = poll(fds, nfds, -1);
        if (pr < 0) {
            wl_display_cancel_read(app.display);
            if (errno == EINTR) continue;
            break;
        }

        if (fds[idx_wl].revents & POLLIN) {
            if (wl_display_read_events(app.display) < 0) break;
            wl_display_dispatch_pending(app.display);
        } else {
            wl_display_cancel_read(app.display);
            if (fds[idx_wl].revents & (POLLHUP | POLLERR)) break;
        }

        if (fds[idx_tm].revents & POLLIN) {
            uint64_t exp = 0;
            ssize_t r = read(app.timer_fd, &exp, sizeof(exp));
            (void)r;
            timer_due = true;
        }

        if (idx_hy >= 0 && (fds[idx_hy].revents & (POLLIN | POLLHUP | POLLERR))) {
            hypr_drain_socket2(&app);
        }

        if (idx_in >= 0 && (fds[idx_in].revents & (POLLIN | POLLHUP | POLLERR))) {
            char sink[256];
            ssize_t r = read(STDIN_FILENO, sink, sizeof(sink));
            if (r <= 0) {
                break; // Carousel closed stdin -> exit cleanly
            }
        }
    }

    // Cleanup
    gpu_meter_close(&app.gpu_meter);
    if (app.timer_fd >= 0) close(app.timer_fd);
    if (app.hypr_fd >= 0) close(app.hypr_fd);
    if (app.frame_cb) wl_callback_destroy(app.frame_cb);

    if (app.egl_dpy != EGL_NO_DISPLAY) {
        om_fps_hud_cleanup(&app.fps_hud);
        release_still_texture(&app);
        for (int i = 0; i < app.layer_count; i++) {
            if (app.layers[i].tex) glDeleteTextures(1, &app.layers[i].tex);
        }
        if (app.vbo) glDeleteBuffers(1, &app.vbo);
        if (app.ebo) glDeleteBuffers(1, &app.ebo);
        if (app.vao) glDeleteVertexArrays(1, &app.vao);
        if (app.prog) glDeleteProgram(app.prog);
        eglMakeCurrent(app.egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (app.egl_surf != EGL_NO_SURFACE) eglDestroySurface(app.egl_dpy, app.egl_surf);
        if (app.egl_ctx != EGL_NO_CONTEXT) eglDestroyContext(app.egl_dpy, app.egl_ctx);
        eglTerminate(app.egl_dpy);
    }
    if (app.egl_win) wl_egl_window_destroy(app.egl_win);
    if (app.layer_surface) zwlr_layer_surface_v1_destroy(app.layer_surface);
    if (app.frac_scale) wp_fractional_scale_v1_destroy(app.frac_scale);
    if (app.viewport) wp_viewport_destroy(app.viewport);
    if (app.surface) wl_surface_destroy(app.surface);
    if (app.pointer) wl_pointer_destroy(app.pointer);
    if (app.seat) wl_seat_destroy(app.seat);
    for (int i = 0; i < app.output_count; i++) {
        if (app.outputs[i].wl_output) wl_output_destroy(app.outputs[i].wl_output);
    }
    if (app.frac_mgr) wp_fractional_scale_manager_v1_destroy(app.frac_mgr);
    if (app.viewporter) wp_viewporter_destroy(app.viewporter);
    if (app.layer_shell) zwlr_layer_shell_v1_destroy(app.layer_shell);
    if (app.compositor) wl_compositor_destroy(app.compositor);
    if (app.registry) wl_registry_destroy(app.registry);
    if (app.display) wl_display_disconnect(app.display);
    return 0;
}

#ifdef OMARCHY_AMBIENT_SVG_UNIT_TEST
#undef main
#endif
