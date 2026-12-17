#define _GNU_SOURCE

#include "../svg/theme.h"
#include "../video/drm_dpms.h"

#include "fractional-scale-v1-client.h"
#include "viewporter-client.h"
#include "wlr-layer-shell-unstable-v1-client.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include "../svg/fps_hud.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <limits.h>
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
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#define MAX_OUTPUTS 32
#define CRYSTAL_COUNT 90
#define CRYSTAL_VERTS 24
#define STAR_COUNT 600
#define SIGNAL_COLS_HI 200
#define SIGNAL_ROWS_HI 120
#define SIGNAL_POINTS_HI (SIGNAL_COLS_HI * SIGNAL_ROWS_HI)
#define SIGNAL_COLS_LO 160
#define SIGNAL_ROWS_LO 96
#define SIGNAL_POINTS_LO (SIGNAL_COLS_LO * SIGNAL_ROWS_LO)

#define PIXELS_1440P (2560LL * 1440LL)
#define PIXELS_1080P (1920LL * 1080LL)

#define PI_F 3.14159265358979323846f
#define TWO_PI_F 6.28318530717958647692f

#define GOV_SAMPLE_INTERVAL_SEC 2.0
#define GOV_GPU_HIGH_PCT 35.0
#define GOV_CPU_HIGH_PCT 40.0
#define GOV_GPU_LOW_PCT 18.0
#define GOV_CPU_LOW_PCT 20.0
#define GOV_RECOVER_TICKS 5

#define MAX_SHADER_FILE_BYTES (256 * 1024)

enum {
    SCENE_NONE = 0,
    SCENE_CRYSTAL_DRIFT = 1,
    SCENE_SIGNAL_FIELD = 2,
    SCENE_CUSTOM_SHADER = 3,
};

enum {
    SHADER_ENTRY_NONE = 0,
    SHADER_ENTRY_MAIN_IMAGE = 1,
    SHADER_ENTRY_MAIN = 2,
};

enum {
    BAT_MODE_20FPS = 0,
    BAT_MODE_FULL  = 1,
    BAT_MODE_OFF   = 2,
};

enum {
    GPU_METER_NONE = 0,
    GPU_METER_RC6 = 1,
    GPU_METER_BUSY_PCT = 2,
    GPU_METER_AGX_NS = 3,
};

typedef struct {
    int x, y, w, h;
} RectI;

typedef struct {
    float x, y, z;
} Vec3;

typedef struct {
    struct wl_output* wl_output;
    uint32_t global_id;
    char name[64];
    int32_t scale;
    int32_t refresh_mhz;
} OutputInfo;

typedef struct {
    float x, y, z;
    float rise;
    float phase;
    float rx, ry, rz;
    float vx, vy, vz;
    float sxz, sy;
} CrystalDriftItem;

typedef struct {
    OmRgb bg_srgb;
    OmRgb bg_lin;
    bool is_light;

    // crystal-drift colors
    OmRgb palette_srgb[7];
    OmRgb palette_lin[7];
    int palette_count;
    OmRgb hemi_sky_lin;
    OmRgb hemi_ground_lin;
    OmRgb point_lin;
    OmRgb star_srgb;

    // signal-field colors
    OmRgb low_lin;
    OmRgb high_lin;
    OmRgb sky_stop0_srgb;
    OmRgb sky_stop1_srgb;
    OmRgb sky_stop2_srgb;
    OmRgb sky_stop3_srgb;

    // custom shader Omarchy live theme colors (sRGB [0..1])
    OmRgb fg_srgb;
    OmRgb accent_srgb;
    OmRgb ansi_srgb[16];
} GlThemeColors;

typedef struct {
    GLint loc;
    GLenum type;
} TypedUniform;

typedef struct {
    GLint u_fade;
    GLint u_preview;
    GLint u_vp;
    GLint u_skew;
    GLint u_inset;

    TypedUniform iResolution;
    TypedUniform iTime;
    TypedUniform iTimeDelta;
    TypedUniform iFrame;
    TypedUniform iMouse;
    TypedUniform iDate;

    TypedUniform u_resolution;
    TypedUniform u_time;
    TypedUniform u_mouse;
    TypedUniform legacy_resolution;
    TypedUniform legacy_time;
    TypedUniform legacy_mouse;

    GLint u_theme_bg;
    GLint u_theme_fg;
    GLint u_theme_accent;
    GLint u_theme_palette;
} CustomShaderUniforms;

typedef struct {
    int kind;
    int fds[3];
    int fd_count;
    bool ever_advanced;
    bool has_prev_gpu;
    uint64_t prev_gpu_val;
    double prev_gpu_time;

    bool has_prev_cpu;
    double prev_cpu_sec;
    double prev_cpu_wall;

    int active_fps;     // 60 -> 30 -> 20
    bool slow_gpu;      // true when stepped down <= 30 fps
    int clean_ticks;
    double last_sample_time;
    double last_gpu_pct;
    double last_cpu_pct;
} GpuGovernor;

typedef struct {
    // CLI / configuration
    int scene_kind;
    const char* raw_scene_arg;
    bool has_explicit_scene;
    char shader_path[PATH_MAX];
    char shader_name[128];
    int shader_entry_kind;
    char* custom_glsl_src;
    bool is_preview;
    int preview_skew;
    bool has_preview_rect;
    RectI preview_rect;
    bool is_screensaver;
    char output_name[64];
    char layer_str[32];
    char ns_str[128];
    int user_fps; // 0 = auto
    int rest_fps; // default 10 AC / 6 battery, 0 disables rest
    bool has_custom_rest_fps;
    int battery_mode;
    int fade_in_ms;
    char power_supplies_path[512];
    char drm_sysfs_path[512];

    // System / power
    int total_ram_mb;
    bool low_ram;
    bool has_charger;
    bool on_battery;
    double last_battery_check;

    // Theme + shader inotify
    GlThemeColors theme;
    int inotify_fd;
    int wd_state_current;
    int wd_theme_dir;
    char watched_theme_dir[PATH_MAX];
    int wd_shader_dir;
    char watched_shader_dir[PATH_MAX];
    char shader_basename[256];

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
    uint32_t scale_120;
    int int_scale;

    // EGL / GLES 3.0
    struct wl_egl_window* egl_win;
    EGLDisplay egl_dpy;
    EGLConfig egl_cfg;
    EGLContext egl_ctx;
    EGLSurface egl_surf;
    bool egl_has_alpha;

    // GL resources: shared preview bg / sky quad
    GLuint vao_empty;
    GLuint prog_sky;
    GLint u_sky_stop0, u_sky_stop1, u_sky_stop2, u_sky_stop3;
    GLint u_sky_fade, u_sky_preview, u_sky_vp, u_sky_skew, u_sky_inset;

    // GL resources: crystal-drift
    GLuint prog_crystal;
    GLuint vao_crystal;
    GLuint vbo_octa;
    GLuint vbo_inst_color;
    GLuint vbo_inst_mat;
    GLint u_cr_view, u_cr_proj, u_cr_cam_pos;
    GLint u_cr_hemi_sky, u_cr_hemi_ground, u_cr_dir_col, u_cr_dir_dir;
    GLint u_cr_pt_pos, u_cr_pt_col, u_cr_fog_col;
    GLint u_cr_fade, u_cr_preview, u_cr_vp, u_cr_skew, u_cr_inset;

    GLuint prog_stars;
    GLuint vao_stars;
    GLuint vbo_stars;
    GLint u_st_view, u_st_proj, u_st_rot_z, u_st_color;
    GLint u_st_fade, u_st_preview, u_st_vp, u_st_skew, u_st_inset;

    // GL resources: signal-field
    GLuint prog_field;
    GLuint vao_field_hi;
    GLuint vbo_field_hi;
    GLuint vao_field_lo;
    GLuint vbo_field_lo;
    GLint u_sf_view, u_sf_proj, u_sf_time, u_sf_pulse, u_sf_size, u_sf_pointer;
    GLint u_sf_low_lin, u_sf_high_lin;
    GLint u_sf_fade, u_sf_preview, u_sf_vp, u_sf_skew, u_sf_inset;

    // GL resources: custom shader
    GLuint prog_custom;
    CustomShaderUniforms custom_u;

    // Scene simulation state
    uint32_t rng_state;
    CrystalDriftItem crystals[CRYSTAL_COUNT];
    float crystal_matrices[CRYSTAL_COUNT * 16];
    float crystal_colors[CRYSTAL_COUNT * 3];
    float star_positions[STAR_COUNT * 3];

    // Pointer & camera physics
    bool pointer_inside;
    bool pointer_has_pos;
    bool pointer_active;
    bool pointer_ever_moved;
    bool pointer_button_down;
    double pointer_last_x, pointer_last_y;
    double pointer_click_x, pointer_click_y;
    double last_pointer_time;
    float ptr_ndc_x, ptr_ndc_y;

    // crystal-drift aim
    float aim_x, aim_y;

    // signal-field lean & ripple
    float target_x, target_y;
    float lean_x, lean_y;
    float hit_xz[2];
    float stir;
    float pulse;
    bool pointer_dirty;

    // Hyprland IPC
    char hypr_sock_path[PATH_MAX];
    char hypr_sock2_path[PATH_MAX];
    int hypr_fd;
    char hypr_buf[8192];
    size_t hypr_buf_len;
    bool hypr_plugin_active;
    bool cursor_over_window;
    bool occluded;
    float visible_pct;

    // Governor & timing
    GpuGovernor gov;
    OmFpsHud fps_hud;
    int timer_fd;
    bool frame_pending;
    bool need_redraw;
    bool fading_in;
    double fade_start_time;
    double start_time;
    double last_frame_time;
    double anim_time;
    float last_dt;
    int frame_index;
} App;

static volatile sig_atomic_t g_quit = 0;
static volatile sig_atomic_t g_resumed = 0;

static void on_signal(int sig) {
    (void)sig;
    g_quit = 1;
}

static void on_sigcont(int sig) {
    (void)sig;
    g_resumed = 1;
}

static double now_monotonic(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static double now_process_cpu(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static const char* env_or(const char* key, const char* fallback) {
    const char* v = getenv(key);
    return (v && *v) ? v : fallback;
}

// ------------------------------------------------------------------ PRNG & Math

static uint32_t rng_next_u32(uint32_t* state) {
    uint32_t x = *state;
    if (x == 0) x = 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static float rng_range(uint32_t* state, float low, float high) {
    float u = (float)(rng_next_u32(state) >> 8) * (1.0f / 16777216.0f);
    return low + u * (high - low);
}

static OmRgb rgb_srgb_to_linear(OmRgb c) {
    return (OmRgb){
        om_srgb_to_linear(c.r),
        om_srgb_to_linear(c.g),
        om_srgb_to_linear(c.b),
    };
}

static OmRgb rgb_linear_to_srgb(OmRgb c) {
    return (OmRgb){
        om_linear_to_srgb(c.r),
        om_linear_to_srgb(c.g),
        om_linear_to_srgb(c.b),
    };
}

static OmRgb rgb_lerp(OmRgb a, OmRgb b, float t) {
    return (OmRgb){
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
    };
}

static Vec3 vec3_sub(Vec3 a, Vec3 b) {
    return (Vec3){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static Vec3 vec3_cross(Vec3 a, Vec3 b) {
    return (Vec3){
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

static float vec3_dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static Vec3 vec3_normalize(Vec3 v) {
    float len = sqrtf(vec3_dot(v, v));
    if (len <= 1e-8f) return (Vec3){ 0.0f, 0.0f, 0.0f };
    float inv = 1.0f / len;
    return (Vec3){ v.x * inv, v.y * inv, v.z * inv };
}

static void mat4_perspective(float out[16], float fov_deg, float aspect, float near_z, float far_z) {
    memset(out, 0, 16 * sizeof(float));
    if (aspect <= 1e-6f) aspect = 1.0f;
    float f = 1.0f / tanf(fov_deg * 0.5f * (PI_F / 180.0f));
    float nf = 1.0f / (near_z - far_z);
    out[0]  = f / aspect;
    out[5]  = f;
    out[10] = (far_z + near_z) * nf;
    out[11] = -1.0f;
    out[14] = (2.0f * far_z * near_z) * nf;
}

static void mat4_look_at(float out[16], Vec3 eye, Vec3 target, Vec3 up) {
    Vec3 f = vec3_normalize(vec3_sub(target, eye));
    Vec3 s = vec3_normalize(vec3_cross(f, up));
    Vec3 u = vec3_cross(s, f);

    out[0]  = s.x;  out[4]  = s.y;  out[8]  = s.z;  out[12] = -vec3_dot(s, eye);
    out[1]  = u.x;  out[5]  = u.y;  out[9]  = u.z;  out[13] = -vec3_dot(u, eye);
    out[2]  = -f.x; out[6]  = -f.y; out[10] = -f.z; out[14] =  vec3_dot(f, eye);
    out[3]  = 0.0f; out[7]  = 0.0f; out[11] = 0.0f; out[15] = 1.0f;
}

// Exact Three.js Euler('XYZ') + scale (sxz, sy, sxz) + translation column-major 4x4 matrix
static void crystal_compose_matrix(float out[16], float x, float y, float z,
                                   float rx, float ry, float rz, float sxz, float sy) {
    float a = cosf(rx), b = sinf(rx);
    float cy = cosf(ry), dy = sinf(ry);
    float e = cosf(rz), f = sinf(rz);
    float ae = a * e, af = a * f, be = b * e, bf = b * f;

    out[0]  = (cy * e) * sxz;
    out[1]  = (af + be * dy) * sxz;
    out[2]  = (bf - ae * dy) * sxz;
    out[3]  = 0.0f;
    out[4]  = (-cy * f) * sy;
    out[5]  = (ae - bf * dy) * sy;
    out[6]  = (be + af * dy) * sy;
    out[7]  = 0.0f;
    out[8]  = dy * sxz;
    out[9]  = (-b * cy) * sxz;
    out[10] = (a * cy) * sxz;
    out[11] = 0.0f;
    out[12] = x;
    out[13] = y;
    out[14] = z;
    out[15] = 1.0f;
}

// Exact THREE.Raycaster.setFromCamera(screen, camera) intersection with y = 0 ground plane
static bool signal_ray_ground_hit(Vec3 cam_pos, Vec3 look_target, float fov_deg, float aspect,
                                  float ndc_x, float ndc_y, float* out_hx, float* out_hz) {
    if (aspect <= 1e-6f) aspect = 1.0f;
    Vec3 forward = vec3_normalize(vec3_sub(look_target, cam_pos));
    Vec3 right = vec3_normalize(vec3_cross(forward, (Vec3){ 0.0f, 1.0f, 0.0f }));
    Vec3 cam_up = vec3_cross(right, forward);

    float tan_half = tanf(fov_deg * 0.5f * (PI_F / 180.0f));
    float sx = ndc_x * aspect * tan_half;
    float sy = ndc_y * tan_half;

    Vec3 dir = {
        forward.x + right.x * sx + cam_up.x * sy,
        forward.y + right.y * sx + cam_up.y * sy,
        forward.z + right.z * sx + cam_up.z * sy,
    };

    if (fabsf(dir.y) <= 1e-6f) return false;
    float t = -cam_pos.y / dir.y;
    if (t < 0.0f) return false;

    *out_hx = cam_pos.x + t * dir.x;
    *out_hz = cam_pos.z + t * dir.z;
    return true;
}

// Exact 24 non-indexed vertices (pos.xyz, normal.xyz) of THREE.OctahedronGeometry(1, 0)
static void build_octahedron_vertices(float out[CRYSTAL_VERTS * 6]) {
    const float n = 0.5773502691896258f; // 1 / sqrt(3)
    static const float faces[8][4][3] = {
        // +X hemisphere (4 faces, CCW outward)
        { {  0.0f,  1.0f,  0.0f }, {  0.0f,  0.0f,  1.0f }, {  1.0f,  0.0f,  0.0f }, {  n,  n,  n } },
        { {  0.0f,  0.0f,  1.0f }, {  0.0f, -1.0f,  0.0f }, {  1.0f,  0.0f,  0.0f }, {  n, -n,  n } },
        { {  0.0f, -1.0f,  0.0f }, {  0.0f,  0.0f, -1.0f }, {  1.0f,  0.0f,  0.0f }, {  n, -n, -n } },
        { {  0.0f,  0.0f, -1.0f }, {  0.0f,  1.0f,  0.0f }, {  1.0f,  0.0f,  0.0f }, {  n,  n, -n } },
        // -X hemisphere (4 faces, CCW outward)
        { {  0.0f,  1.0f,  0.0f }, {  0.0f,  0.0f, -1.0f }, { -1.0f,  0.0f,  0.0f }, { -n,  n, -n } },
        { {  0.0f,  0.0f, -1.0f }, {  0.0f, -1.0f,  0.0f }, { -1.0f,  0.0f,  0.0f }, { -n, -n, -n } },
        { {  0.0f, -1.0f,  0.0f }, {  0.0f,  0.0f,  1.0f }, { -1.0f,  0.0f,  0.0f }, { -n, -n,  n } },
        { {  0.0f,  0.0f,  1.0f }, {  0.0f,  1.0f,  0.0f }, { -1.0f,  0.0f,  0.0f }, { -n,  n,  n } },
    };

    int k = 0;
    for (int f = 0; f < 8; f++) {
        for (int v = 0; v < 3; v++) {
            out[k++] = faces[f][v][0];
            out[k++] = faces[f][v][1];
            out[k++] = faces[f][v][2];
            out[k++] = faces[f][3][0];
            out[k++] = faces[f][3][1];
            out[k++] = faces[f][3][2];
        }
    }
}

static void build_signal_grid(float* out_xz, int cols, int rows) {
    if (cols < 2 || rows < 2) return;
    for (int r = 0; r < rows; r++) {
        float z = 6.0f - ((float)r / (float)(rows - 1)) * 46.0f;
        for (int c = 0; c < cols; c++) {
            int idx = (r * cols + c) * 2;
            out_xz[idx + 0] = ((float)c / (float)(cols - 1) - 0.5f) * 44.0f;
            out_xz[idx + 1] = z;
        }
    }
}

static void signal_grid_tier(bool low_tier, int* out_cols, int* out_rows, float* out_size_mult) {
    if (low_tier) {
        *out_cols = SIGNAL_COLS_LO;
        *out_rows = SIGNAL_ROWS_LO;
        *out_size_mult = 1.25f;
    } else {
        *out_cols = SIGNAL_COLS_HI;
        *out_rows = SIGNAL_ROWS_HI;
        *out_size_mult = 1.0f;
    }
}

// Exact 4-stop vertical sky gradient evaluator (t in [0, 1] from top to bottom)
static OmRgb eval_signal_sky_gradient(const GlThemeColors* tc, float t_top) {
    float t = om_clampf(t_top, 0.0f, 1.0f);
    if (t <= 0.30f) {
        return rgb_lerp(tc->sky_stop0_srgb, tc->sky_stop1_srgb, t / 0.30f);
    }
    if (t <= 0.38f) {
        return rgb_lerp(tc->sky_stop1_srgb, tc->sky_stop2_srgb, (t - 0.30f) / 0.08f);
    }
    if (t <= 0.75f) {
        return rgb_lerp(tc->sky_stop2_srgb, tc->sky_stop3_srgb, (t - 0.38f) / 0.37f);
    }
    return tc->sky_stop3_srgb;
}

// ------------------------------------------------------------------ CLI & Config Helpers

static int match_scene_token(const char* tok, size_t len) {
    if (len == 13 && strncmp(tok, "crystal-drift", 13) == 0) return SCENE_CRYSTAL_DRIFT;
    if (len == 12 && strncmp(tok, "signal-field", 12) == 0) return SCENE_SIGNAL_FIELD;
    return SCENE_NONE;
}

static int parse_scene_kind(const char* arg) {
    if (!arg || !*arg) return SCENE_NONE;
    size_t len = strlen(arg);
    while (len > 0 && arg[len - 1] == '/') len--;
    if (len == 0) return SCENE_NONE;

    int direct = match_scene_token(arg, len);
    if (direct != SCENE_NONE) return direct;

    // Inspect last path component (e.g. /path/to/sources/crystal-drift)
    const char* slash = memrchr(arg, '/', len);
    const char* base = slash ? (slash + 1) : arg;
    size_t base_len = (size_t)((arg + len) - base);
    int by_base = match_scene_token(base, base_len);
    if (by_base != SCENE_NONE) return by_base;

    // If pointing to a file inside the scene dir (index.html, scene.js, source.conf), inspect parent dir
    if (slash && slash > arg) {
        size_t parent_end = (size_t)(slash - arg);
        while (parent_end > 0 && arg[parent_end - 1] == '/') parent_end--;
        if (parent_end > 0) {
            const char* pslash = memrchr(arg, '/', parent_end);
            const char* pbase = pslash ? (pslash + 1) : arg;
            size_t pbase_len = (size_t)((arg + parent_end) - pbase);
            return match_scene_token(pbase, pbase_len);
        }
    }
    return SCENE_NONE;
}

static bool parse_rect_str(const char* s, RectI* r) {
    if (!s || !*s) return false;
    char trailing = 0;
    if (sscanf(s, "%d,%d,%d,%d%c", &r->x, &r->y, &r->w, &r->h, &trailing) != 4) return false;
    return r->x >= 0 && r->y >= 0 && r->w > 0 && r->h > 0;
}

static bool parse_fps_strict(const char* s, int* out_fps) {
    if (!s || !*s) {
        *out_fps = 0;
        return true;
    }
    while (isspace((unsigned char)*s)) s++;
    if (!*s || strcasecmp(s, "auto") == 0) {
        *out_fps = 0;
        return true;
    }
    char* endp = NULL;
    long v = strtol(s, &endp, 10);
    if (!endp || endp == s) return false;
    while (isspace((unsigned char)*endp)) endp++;
    if (*endp != '\0' || v < 1 || v > 240) return false;
    *out_fps = (int)v;
    return true;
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

static bool is_valid_layer_name(const char* s) {
    if (!s || !*s) return true;
    return strcmp(s, "background") == 0 ||
           strcmp(s, "bottom") == 0 ||
           strcmp(s, "top") == 0 ||
           strcmp(s, "overlay") == 0;
}

static bool has_shader_extension(const char* path) {
    if (!path || !*path) return false;
    size_t len = strlen(path);
    if (len > 5 && strcasecmp(path + len - 5, ".glsl") == 0) return true;
    if (len > 5 && strcasecmp(path + len - 5, ".frag") == 0) return true;
    return false;
}

static bool parse_battery_mode_strict(const char* s, int* out_mode) {
    if (!s || !*s) return false;
    if (strcmp(s, "20fps") == 0) {
        *out_mode = BAT_MODE_20FPS;
        return true;
    }
    if (strcmp(s, "full") == 0) {
        *out_mode = BAT_MODE_FULL;
        return true;
    }
    if (strcmp(s, "off") == 0 || strcmp(s, "poster") == 0 || strcmp(s, "battery_poster") == 0) {
        *out_mode = BAT_MODE_OFF;
        return true;
    }
    return false;
}

static bool parse_energy_saver_str(const char* s, bool* out_enabled) {
    if (!s || !*s) return false;
    if (strcmp(s, "0") == 0 || strcasecmp(s, "off") == 0 ||
        strcasecmp(s, "false") == 0 || strcasecmp(s, "no") == 0) {
        *out_enabled = false;
        return true;
    }
    if (strcmp(s, "1") == 0 || strcasecmp(s, "on") == 0 ||
        strcasecmp(s, "true") == 0 || strcasecmp(s, "yes") == 0) {
        *out_enabled = true;
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ Custom Shader Reader & GLES 3.00 Preprocessor

typedef struct {
    uint32_t pos;
    uint32_t len;
    int16_t brace_depth;
    int16_t paren_depth;
} GlslTok;

static bool glsl_is_ident_start(char c) {
    unsigned char u = (unsigned char)c;
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '_';
}

static bool glsl_is_ident_char(char c) {
    unsigned char u = (unsigned char)c;
    return glsl_is_ident_start(c) || (u >= '0' && u <= '9');
}

static bool glsl_tok_eq(const char* src, const GlslTok* t, const char* lit) {
    size_t n = strlen(lit);
    return (size_t)t->len == n && memcmp(src + t->pos, lit, n) == 0;
}

static bool glsl_is_precision_qual(const char* src, const GlslTok* t) {
    return glsl_tok_eq(src, t, "lowp") ||
           glsl_tok_eq(src, t, "mediump") ||
           glsl_tok_eq(src, t, "highp");
}

static bool glsl_is_unsupported_external_ident(const char* s, size_t len, char* err, size_t err_sz) {
    if (len == 9 && memcmp(s, "iChannel", 8) == 0 && s[8] >= '0' && s[8] <= '9') {
        snprintf(err, err_sz, "unsupported external texture channel '%.*s' (requires Web/WPE fallback)",
                 (int)len, s);
        return true;
    }
    if ((len == 9 && memcmp(s, "sampler2D", 9) == 0) ||
        (len == 9 && memcmp(s, "sampler3D", 9) == 0) ||
        (len == 11 && memcmp(s, "samplerCube", 11) == 0) ||
        (len == 14 && memcmp(s, "sampler2DArray", 14) == 0) ||
        (len == 15 && memcmp(s, "sampler2DShadow", 15) == 0) ||
        (len == 17 && memcmp(s, "samplerCubeShadow", 17) == 0) ||
        (len == 18 && memcmp(s, "samplerExternalOES", 18) == 0) ||
        (len == 10 && memcmp(s, "isampler2D", 10) == 0) ||
        (len == 10 && memcmp(s, "usampler2D", 10) == 0) ||
        (len == 10 && memcmp(s, "isampler3D", 10) == 0) ||
        (len == 10 && memcmp(s, "usampler3D", 10) == 0) ||
        (len == 12 && memcmp(s, "isamplerCube", 12) == 0) ||
        (len == 12 && memcmp(s, "usamplerCube", 12) == 0)) {
        snprintf(err, err_sz, "unsupported external sampler '%.*s' (requires Web/WPE fallback)",
                 (int)len, s);
        return true;
    }
    if (len == 11 && memcmp(s, "gl_Position", 11) == 0) {
        snprintf(err, err_sz, "vertex shader built-in 'gl_Position' is invalid in fragment shader");
        return true;
    }
    return false;
}

static bool read_shader_file_capped(const char* path, char** out_buf, size_t* out_len,
                                    char* err, size_t err_sz) {
    *out_buf = NULL;
    if (out_len) *out_len = 0;
    if (!path || !*path) {
        snprintf(err, err_sz, "missing shader file path");
        return false;
    }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        snprintf(err, err_sz, "cannot open shader file: %s", strerror(errno));
        return false;
    }
    struct stat st;
    if (fstat(fd, &st) != 0) {
        snprintf(err, err_sz, "cannot stat shader file: %s", strerror(errno));
        close(fd);
        return false;
    }
    if (S_ISDIR(st.st_mode)) {
        snprintf(err, err_sz, "shader path is a directory");
        close(fd);
        return false;
    }
    if (S_ISREG(st.st_mode)) {
        if (st.st_size == 0) {
            snprintf(err, err_sz, "shader file is empty");
            close(fd);
            return false;
        }
        if (st.st_size > MAX_SHADER_FILE_BYTES) {
            snprintf(err, err_sz, "shader file exceeds 256 KiB safety cap (%lld bytes)",
                     (long long)st.st_size);
            close(fd);
            return false;
        }
    }

    size_t cap = (S_ISREG(st.st_mode) && st.st_size > 0)
               ? ((size_t)st.st_size + 2)
               : 4096;
    if (cap > MAX_SHADER_FILE_BYTES + 2) cap = MAX_SHADER_FILE_BYTES + 2;
    char* buf = (char*)malloc(cap);
    if (!buf) {
        snprintf(err, err_sz, "out of memory reading shader");
        close(fd);
        return false;
    }

    size_t total = 0;
    for (;;) {
        if (total + 1 >= cap) {
            if (cap >= MAX_SHADER_FILE_BYTES + 2) {
                // Probe 1 extra byte to detect oversized stream
                char extra = 0;
                ssize_t r = read(fd, &extra, 1);
                if (r < 0 && errno == EINTR) continue;
                if (r > 0) {
                    snprintf(err, err_sz, "shader file exceeds 256 KiB safety cap");
                    free(buf);
                    close(fd);
                    return false;
                }
                break;
            }
            size_t next_cap = cap * 2;
            if (next_cap > MAX_SHADER_FILE_BYTES + 2) next_cap = MAX_SHADER_FILE_BYTES + 2;
            char* grown = (char*)realloc(buf, next_cap);
            if (!grown) {
                snprintf(err, err_sz, "out of memory reading shader");
                free(buf);
                close(fd);
                return false;
            }
            buf = grown;
            cap = next_cap;
        }
        ssize_t n = read(fd, buf + total, cap - 1 - total);
        if (n < 0) {
            if (errno == EINTR) continue;
            snprintf(err, err_sz, "read error: %s", strerror(errno));
            free(buf);
            close(fd);
            return false;
        }
        if (n == 0) break;
        total += (size_t)n;
        if (total > MAX_SHADER_FILE_BYTES) {
            snprintf(err, err_sz, "shader file exceeds 256 KiB safety cap");
            free(buf);
            close(fd);
            return false;
        }
    }
    close(fd);

    if (total == 0) {
        snprintf(err, err_sz, "shader file is empty");
        free(buf);
        return false;
    }
    if (memchr(buf, '\0', total) != NULL) {
        snprintf(err, err_sz, "shader file contains binary NUL bytes");
        free(buf);
        return false;
    }
    buf[total] = '\0';
    *out_buf = buf;
    if (out_len) *out_len = total;
    return true;
}

typedef struct {
    const char* name;
    const char* decl;
} BuiltinUniformSpec;

static const BuiltinUniformSpec BUILTIN_SHADER_UNIFORMS[13] = {
    { "iResolution",     "uniform vec3 iResolution;\n" },
    { "iTime",           "uniform float iTime;\n" },
    { "iTimeDelta",      "uniform float iTimeDelta;\n" },
    { "iFrame",          "uniform int iFrame;\n" },
    { "iMouse",          "uniform vec4 iMouse;\n" },
    { "iDate",           "uniform vec4 iDate;\n" },
    { "u_resolution",    "uniform vec2 u_resolution;\n" },
    { "u_time",          "uniform float u_time;\n" },
    { "u_mouse",         "uniform vec2 u_mouse;\n" },
    { "u_theme_bg",      "uniform vec3 u_theme_bg;\n" },
    { "u_theme_fg",      "uniform vec3 u_theme_fg;\n" },
    { "u_theme_accent",  "uniform vec3 u_theme_accent;\n" },
    { "u_theme_palette", "uniform vec3 u_theme_palette[16];\n" },
};

static bool preprocess_custom_shader_source(const char* raw_src, size_t raw_len,
                                            char** out_glsl, int* out_entry_kind,
                                            char* err, size_t err_sz) {
    *out_glsl = NULL;
    if (out_entry_kind) *out_entry_kind = SHADER_ENTRY_NONE;
    if (!raw_src || raw_len == 0) {
        snprintf(err, err_sz, "shader source is empty");
        return false;
    }
    if (raw_len > MAX_SHADER_FILE_BYTES) {
        snprintf(err, err_sz, "shader source exceeds 256 KiB safety cap");
        return false;
    }

    char* clean = (char*)malloc(raw_len + 2);
    if (!clean) {
        snprintf(err, err_sz, "out of memory preprocessing shader");
        return false;
    }

    // Stage A: Strip UTF-8 BOM, normalize CRLF -> LF, and replace // and /* */ comments with spaces
    size_t i = 0;
    size_t o = 0;
    if (raw_len >= 3 &&
        (unsigned char)raw_src[0] == 0xEF &&
        (unsigned char)raw_src[1] == 0xBB &&
        (unsigned char)raw_src[2] == 0xBF) {
        i = 3;
    }

    while (i < raw_len) {
        char c = raw_src[i];
        if (c == '\r') {
            clean[o++] = '\n';
            i += (i + 1 < raw_len && raw_src[i + 1] == '\n') ? 2 : 1;
            continue;
        }
        if (c == '/' && i + 1 < raw_len && raw_src[i + 1] == '/') {
            clean[o++] = ' ';
            clean[o++] = ' ';
            i += 2;
            while (i < raw_len && raw_src[i] != '\n' && raw_src[i] != '\r') {
                clean[o++] = ' ';
                i++;
            }
            continue;
        }
        if (c == '/' && i + 1 < raw_len && raw_src[i + 1] == '*') {
            clean[o++] = ' ';
            clean[o++] = ' ';
            i += 2;
            bool closed_comment = false;
            while (i < raw_len) {
                if (raw_src[i] == '*' && i + 1 < raw_len && raw_src[i + 1] == '/') {
                    clean[o++] = ' ';
                    clean[o++] = ' ';
                    i += 2;
                    closed_comment = true;
                    break;
                }
                if (raw_src[i] == '\r') {
                    clean[o++] = '\n';
                    i += (i + 1 < raw_len && raw_src[i + 1] == '\n') ? 2 : 1;
                } else if (raw_src[i] == '\n') {
                    clean[o++] = '\n';
                    i++;
                } else {
                    clean[o++] = ' ';
                    i++;
                }
            }
            if (!closed_comment) {
                snprintf(err, err_sz, "unterminated block comment in shader");
                free(clean);
                return false;
            }
            continue;
        }
        clean[o++] = c;
        i++;
    }
    clean[o] = '\0';
    size_t clean_len = o;

    // Stage B: Scan whole-word identifiers across comment-stripped source (including #define macros)
    // for unsupported external channels/samplers, and strip #version / handle #extension directives.
    for (size_t p = 0; p < clean_len;) {
        if (glsl_is_ident_start(clean[p])) {
            size_t start = p++;
            while (p < clean_len && glsl_is_ident_char(clean[p])) p++;
            if (glsl_is_unsupported_external_ident(clean + start, p - start, err, err_sz)) {
                free(clean);
                return false;
            }
        } else if (isdigit((unsigned char)clean[p])) {
            p++;
            while (p < clean_len && (glsl_is_ident_char(clean[p]) || clean[p] == '.')) p++;
        } else {
            p++;
        }
    }

    char hoisted_ext[1024];
    size_t hoisted_len = 0;
    hoisted_ext[0] = '\0';

    for (size_t line_start = 0; line_start < clean_len;) {
        size_t line_end = line_start;
        while (line_end < clean_len && clean[line_end] != '\n') {
            if (clean[line_end] == '\\' && line_end + 1 < clean_len && clean[line_end + 1] == '\n') {
                line_end += 2;
                continue;
            }
            line_end++;
        }

        size_t p = line_start;
        while (p < line_end && (clean[p] == ' ' || clean[p] == '\t')) p++;
        if (p < line_end && clean[p] == '#') {
            size_t q = p + 1;
            while (q < line_end && (clean[q] == ' ' || clean[q] == '\t')) q++;
            size_t d_start = q;
            while (q < line_end && glsl_is_ident_char(clean[q])) q++;
            size_t d_len = q - d_start;

            if (d_len == 7 && memcmp(clean + d_start, "version", 7) == 0) {
                while (q < line_end && (clean[q] == ' ' || clean[q] == '\t')) q++;
                if (q >= line_end || !isdigit((unsigned char)clean[q])) {
                    snprintf(err, err_sz, "malformed #version directive");
                    free(clean);
                    return false;
                }
                for (size_t k = line_start; k < line_end; k++) {
                    if (clean[k] != '\n') clean[k] = ' ';
                }
            } else if (d_len == 9 && memcmp(clean + d_start, "extension", 9) == 0) {
                while (q < line_end && (clean[q] == ' ' || clean[q] == '\t')) q++;
                size_t e_start = q;
                while (q < line_end && glsl_is_ident_char(clean[q])) q++;
                size_t e_len = q - e_start;

                if ((e_len == 25 && memcmp(clean + e_start, "GL_OES_EGL_image_external", 25) == 0) ||
                    (e_len == 31 && memcmp(clean + e_start, "GL_OES_EGL_image_external_essl3", 31) == 0)) {
                    snprintf(err, err_sz, "unsupported external image #extension");
                    free(clean);
                    return false;
                }
                bool obsolete_gles2_ext =
                    (e_len == 27 && memcmp(clean + e_start, "GL_OES_standard_derivatives", 27) == 0) ||
                    (e_len == 25 && memcmp(clean + e_start, "GL_EXT_shader_texture_lod", 25) == 0) ||
                    (e_len == 17 && memcmp(clean + e_start, "GL_EXT_frag_depth", 17) == 0) ||
                    (e_len == 19 && memcmp(clean + e_start, "GL_EXT_draw_buffers", 19) == 0);

                if (!obsolete_gles2_ext && e_len > 0) {
                    size_t dir_len = line_end - p;
                    if (hoisted_len + dir_len + 2 < sizeof(hoisted_ext)) {
                        for (size_t k = 0; k < dir_len; k++) {
                            char ch = clean[p + k];
                            hoisted_ext[hoisted_len++] = (ch == '\n') ? ' ' : ch;
                        }
                        hoisted_ext[hoisted_len++] = '\n';
                        hoisted_ext[hoisted_len] = '\0';
                    }
                }
                for (size_t k = line_start; k < line_end; k++) {
                    if (clean[k] != '\n') clean[k] = ' ';
                }
            }
        }
        line_start = (line_end < clean_len) ? (line_end + 1) : clean_len;
    }

    // Stage C: Tokenize non-preprocessor GLSL statements to check balanced delimiters,
    // strip duplicate precision directives, detect user-declared uniforms & out vec4,
    // and identify mainImage vs main entry point.
    size_t tok_cap = 256;
    size_t tok_cnt = 0;
    GlslTok* toks = (GlslTok*)malloc(tok_cap * sizeof(GlslTok));
    if (!toks) {
        snprintf(err, err_sz, "out of memory tokenizing shader");
        free(clean);
        return false;
    }

    int brace_depth = 0;
    int paren_depth = 0;
    int bracket_depth = 0;
    bool at_line_head = true;

    for (size_t p = 0; p < clean_len;) {
        char c = clean[p];
        if (c == '\n') {
            at_line_head = true;
            p++;
            continue;
        }
        if (c == ' ' || c == '\t') {
            p++;
            continue;
        }
        if (c == '\\' && p + 1 < clean_len && clean[p + 1] == '\n') {
            p += 2;
            continue;
        }
        if (at_line_head && c == '#') {
            // Skip preprocessor directive (including backslash-newline continuations)
            while (p < clean_len && clean[p] != '\n') {
                if (clean[p] == '\\' && p + 1 < clean_len && clean[p + 1] == '\n') {
                    p += 2;
                    continue;
                }
                p++;
            }
            continue;
        }
        at_line_head = false;

        unsigned char uc = (unsigned char)c;
        if (uc < 0x20 || uc >= 0x7F || c == '$' || c == '@' || c == '`' || c == '"' || c == '\'') {
            snprintf(err, err_sz, "invalid character in GLSL source");
            free(toks);
            free(clean);
            return false;
        }

        uint32_t t_pos = (uint32_t)p;
        uint32_t t_len = 1;
        int16_t cur_brace = (int16_t)brace_depth;
        int16_t cur_paren = (int16_t)paren_depth;

        if (glsl_is_ident_start(c)) {
            p++;
            while (p < clean_len && glsl_is_ident_char(clean[p])) p++;
            t_len = (uint32_t)(p - t_pos);
        } else if (isdigit(uc) || (c == '.' && p + 1 < clean_len && isdigit((unsigned char)clean[p + 1]))) {
            p++;
            while (p < clean_len && (glsl_is_ident_char(clean[p]) || clean[p] == '.')) {
                if ((clean[p] == 'e' || clean[p] == 'E') && p + 1 < clean_len &&
                    (clean[p + 1] == '+' || clean[p + 1] == '-')) {
                    p += 2;
                    continue;
                }
                p++;
            }
            t_len = (uint32_t)(p - t_pos);
        } else {
            if (c == '{') {
                brace_depth++;
            } else if (c == '}') {
                brace_depth--;
                if (brace_depth < 0) {
                    snprintf(err, err_sz, "unbalanced '}' in shader");
                    free(toks);
                    free(clean);
                    return false;
                }
            } else if (c == '(') {
                paren_depth++;
            } else if (c == ')') {
                paren_depth--;
                if (paren_depth < 0) {
                    snprintf(err, err_sz, "unbalanced ')' in shader");
                    free(toks);
                    free(clean);
                    return false;
                }
            } else if (c == '[') {
                bracket_depth++;
            } else if (c == ']') {
                bracket_depth--;
                if (bracket_depth < 0) {
                    snprintf(err, err_sz, "unbalanced ']' in shader");
                    free(toks);
                    free(clean);
                    return false;
                }
            }
            p++;
        }

        if (tok_cnt >= tok_cap) {
            size_t next_cap = tok_cap * 2;
            GlslTok* grown = (GlslTok*)realloc(toks, next_cap * sizeof(GlslTok));
            if (!grown) {
                snprintf(err, err_sz, "out of memory tokenizing shader");
                free(toks);
                free(clean);
                return false;
            }
            toks = grown;
            tok_cap = next_cap;
        }
        toks[tok_cnt++] = (GlslTok){
            .pos = t_pos,
            .len = t_len,
            .brace_depth = cur_brace,
            .paren_depth = cur_paren,
        };
    }

    if (brace_depth != 0 || paren_depth != 0 || bracket_depth != 0) {
        snprintf(err, err_sz, "unbalanced braces or parentheses in shader");
        free(toks);
        free(clean);
        return false;
    }

    uint32_t user_declared_mask = 0;
    char user_out_vec4[128];
    user_out_vec4[0] = '\0';
    bool has_void_main = false;
    bool has_main_image = false;

    for (size_t t = 0; t < tok_cnt; t++) {
        const GlslTok* tk = &toks[t];

        // 1. Strip duplicate 'precision <qual> <type>;' statements
        if (tk->paren_depth == 0 && glsl_tok_eq(clean, tk, "precision")) {
            size_t s = t + 1;
            while (s < tok_cnt && !glsl_tok_eq(clean, &toks[s], ";")) {
                if (glsl_tok_eq(clean, &toks[s], "{") || glsl_tok_eq(clean, &toks[s], "}")) break;
                s++;
            }
            if (s >= tok_cnt || !glsl_tok_eq(clean, &toks[s], ";") || s < t + 3) {
                snprintf(err, err_sz, "malformed precision directive");
                free(toks);
                free(clean);
                return false;
            }
            size_t end_byte = (size_t)toks[s].pos + (size_t)toks[s].len;
            for (size_t b = (size_t)tk->pos; b < end_byte; b++) {
                if (clean[b] != '\n') clean[b] = ' ';
            }
            t = s;
            continue;
        }

        if (tk->brace_depth != 0 || tk->paren_depth != 0) continue;

        // 2. Track user-declared top-level uniforms so preamble skips redeclaring them
        if (glsl_tok_eq(clean, tk, "uniform")) {
            size_t u = t + 1;
            if (u < tok_cnt && glsl_is_precision_qual(clean, &toks[u])) u++;
            if (u >= tok_cnt) continue;
            // Skip type token (if followed by '{', it's a uniform block)
            u++;
            if (u < tok_cnt && glsl_tok_eq(clean, &toks[u], "{")) continue;

            while (u < tok_cnt && !glsl_tok_eq(clean, &toks[u], ";")) {
                if (glsl_tok_eq(clean, &toks[u], "{")) break;
                const char* id_ptr = clean + toks[u].pos;
                size_t id_len = toks[u].len;
                if (id_len > 0 && glsl_is_ident_start(id_ptr[0])) {
                    for (int b = 0; b < 13; b++) {
                        size_t blen = strlen(BUILTIN_SHADER_UNIFORMS[b].name);
                        if (id_len == blen && memcmp(id_ptr, BUILTIN_SHADER_UNIFORMS[b].name, blen) == 0) {
                            user_declared_mask |= (1u << b);
                        }
                    }
                }
                u++;
                // Skip array brackets or '= initializer' until ',' or ';'
                while (u < tok_cnt &&
                       !(toks[u].paren_depth == 0 &&
                         (glsl_tok_eq(clean, &toks[u], ",") || glsl_tok_eq(clean, &toks[u], ";")))) {
                    if (glsl_tok_eq(clean, &toks[u], "{")) break;
                    u++;
                }
                if (u < tok_cnt && glsl_tok_eq(clean, &toks[u], ",")) u++;
            }
            continue;
        }

        // 3. Detect top-level 'out [precision] vec4 <name>;' in GLSL 300 es / 330 shaders
        if (glsl_tok_eq(clean, tk, "out")) {
            size_t q = t + 1;
            if (q < tok_cnt && glsl_is_precision_qual(clean, &toks[q])) q++;
            if (q + 2 < tok_cnt &&
                glsl_tok_eq(clean, &toks[q], "vec4") &&
                toks[q + 1].len > 0 &&
                toks[q + 1].len < sizeof(user_out_vec4) &&
                glsl_is_ident_start(clean[toks[q + 1].pos]) &&
                glsl_tok_eq(clean, &toks[q + 2], ";")) {
                memcpy(user_out_vec4, clean + toks[q + 1].pos, toks[q + 1].len);
                user_out_vec4[toks[q + 1].len] = '\0';
            }
            continue;
        }

        // 4. Detect 'void main()' / 'void main(void)' and 'void mainImage(out vec4 ..., [in] vec2 ...)'
        if (glsl_tok_eq(clean, tk, "void") && t + 3 < tok_cnt) {
            const GlslTok* fn = &toks[t + 1];
            const GlslTok* lp = &toks[t + 2];
            if (!glsl_tok_eq(clean, lp, "(")) continue;

            if (glsl_tok_eq(clean, fn, "main")) {
                size_t rp = t + 3;
                if (rp < tok_cnt && glsl_tok_eq(clean, &toks[rp], "void")) rp++;
                if (rp + 1 < tok_cnt &&
                    glsl_tok_eq(clean, &toks[rp], ")") &&
                    glsl_tok_eq(clean, &toks[rp + 1], "{")) {
                    has_void_main = true;
                }
            } else if (glsl_tok_eq(clean, fn, "mainImage")) {
                size_t p_idx = t + 3;
                int commas = 0;
                bool p0_vec4 = false;
                bool p1_vec2 = false;
                while (p_idx < tok_cnt) {
                    if (toks[p_idx].paren_depth == 1 && glsl_tok_eq(clean, &toks[p_idx], ")")) {
                        break;
                    }
                    if (toks[p_idx].paren_depth == 1 && glsl_tok_eq(clean, &toks[p_idx], ",")) {
                        commas++;
                    } else if (commas == 0 && glsl_tok_eq(clean, &toks[p_idx], "vec4")) {
                        p0_vec4 = true;
                    } else if (commas == 1 && glsl_tok_eq(clean, &toks[p_idx], "vec2")) {
                        p1_vec2 = true;
                    }
                    p_idx++;
                }
                if (p_idx + 1 < tok_cnt &&
                    glsl_tok_eq(clean, &toks[p_idx], ")") &&
                    glsl_tok_eq(clean, &toks[p_idx + 1], "{") &&
                    commas == 1 && p0_vec4 && p1_vec2) {
                    has_main_image = true;
                }
            }
        }
    }

    free(toks);

    int entry_kind = SHADER_ENTRY_NONE;
    if (has_void_main) {
        entry_kind = SHADER_ENTRY_MAIN;
    } else if (has_main_image) {
        entry_kind = SHADER_ENTRY_MAIN_IMAGE;
    } else {
        snprintf(err, err_sz, "missing 'void mainImage(out vec4, in vec2)' or 'void main()' entry point");
        free(clean);
        return false;
    }

    // Stage D: Assemble final GLES 3.00 es fragment shader with preamble & preview slant-clip epilogue
    size_t out_cap = clean_len + hoisted_len + 8192;
    char* out = (char*)malloc(out_cap);
    if (!out) {
        snprintf(err, err_sz, "out of memory assembling GLES 3.00 shader");
        free(clean);
        return false;
    }

    const char* out_var = user_out_vec4[0] ? user_out_vec4 : "om_priv_frag_out";
    size_t len = 0;

    int n = snprintf(out + len, out_cap - len,
        "#version 300 es\n"
        "%s"
        "precision highp float;\n"
        "precision highp int;\n"
        "#define texture2D texture\n"
        "#define textureCube texture\n"
        "uniform float om_priv_fade;\n"
        "uniform int om_priv_preview_clip;\n"
        "uniform vec2 om_priv_viewport_px;\n"
        "uniform float om_priv_skew_px;\n"
        "uniform float om_priv_inset_px;\n"
        "%s",
        hoisted_ext,
        user_out_vec4[0] ? "" : "out vec4 om_priv_frag_out;\n");
    if (n > 0) len += (size_t)n;

    for (int b = 0; b < 13; b++) {
        if ((user_declared_mask & (1u << b)) == 0) {
            size_t dlen = strlen(BUILTIN_SHADER_UNIFORMS[b].decl);
            memcpy(out + len, BUILTIN_SHADER_UNIFORMS[b].decl, dlen);
            len += dlen;
        }
    }

    n = snprintf(out + len, out_cap - len,
        "float om_priv_preview_mask(vec2 vp, float skew_px, float inset_px) {\n"
        "    float y_top = vp.y - gl_FragCoord.y;\n"
        "    float t = clamp(y_top / max(vp.y, 1.0), 0.0, 1.0);\n"
        "    float k = abs(skew_px);\n"
        "    float lx = (skew_px >= 0.0) ? mix(k + inset_px, inset_px, t) : mix(inset_px, k + inset_px, t);\n"
        "    float rx = (skew_px >= 0.0) ? mix(vp.x - inset_px, vp.x - k - inset_px, t)\n"
        "                                : mix(vp.x - k - inset_px, vp.x - inset_px, t);\n"
        "    float mx = smoothstep(lx - 0.75, lx + 0.75, gl_FragCoord.x)\n"
        "             * smoothstep(rx + 0.75, rx - 0.75, gl_FragCoord.x);\n"
        "    float my = smoothstep(inset_px - 0.5, inset_px + 0.5, y_top)\n"
        "             * smoothstep(vp.y - inset_px + 0.5, vp.y - inset_px - 0.5, y_top);\n"
        "    return mx * my;\n"
        "}\n");
    if (n > 0) len += (size_t)n;

    if (entry_kind == SHADER_ENTRY_MAIN) {
        if (!user_out_vec4[0]) {
            n = snprintf(out + len, out_cap - len,
                "vec4 om_priv_gl_FragColor;\n"
                "#define gl_FragColor om_priv_gl_FragColor\n");
            if (n > 0) len += (size_t)n;
        }
        n = snprintf(out + len, out_cap - len, "#define main om_priv_user_main\n");
        if (n > 0) len += (size_t)n;
    }

    n = snprintf(out + len, out_cap - len, "#line 1\n");
    if (n > 0) len += (size_t)n;

    memcpy(out + len, clean, clean_len);
    len += clean_len;
    out[len++] = '\n';
    free(clean);

    if (entry_kind == SHADER_ENTRY_MAIN_IMAGE) {
        n = snprintf(out + len, out_cap - len,
            "void main() {\n"
            "    vec4 om_priv_c = vec4(0.0, 0.0, 0.0, 1.0);\n"
            "    vec2 om_priv_fc = gl_FragCoord.xy;\n"
            "    mainImage(om_priv_c, om_priv_fc);\n"
            "    om_priv_c.a = 1.0;\n"
            "    float om_priv_clip = (om_priv_preview_clip == 1)\n"
            "        ? om_priv_preview_mask(om_priv_viewport_px, om_priv_skew_px, om_priv_inset_px)\n"
            "        : 1.0;\n"
            "    %s = vec4(clamp(om_priv_c.rgb, 0.0, 1.0) * (om_priv_fade * om_priv_clip), om_priv_clip);\n"
            "}\n",
            out_var);
        if (n > 0) len += (size_t)n;
    } else if (!user_out_vec4[0]) {
        n = snprintf(out + len, out_cap - len,
            "#undef main\n"
            "#undef gl_FragColor\n"
            "void main() {\n"
            "    om_priv_gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);\n"
            "    om_priv_user_main();\n"
            "    float om_priv_clip = (om_priv_preview_clip == 1)\n"
            "        ? om_priv_preview_mask(om_priv_viewport_px, om_priv_skew_px, om_priv_inset_px)\n"
            "        : 1.0;\n"
            "    om_priv_frag_out = vec4(clamp(om_priv_gl_FragColor.rgb, 0.0, 1.0) * (om_priv_fade * om_priv_clip), om_priv_clip);\n"
            "}\n");
        if (n > 0) len += (size_t)n;
    } else {
        n = snprintf(out + len, out_cap - len,
            "#undef main\n"
            "void main() {\n"
            "    %s = vec4(0.0, 0.0, 0.0, 1.0);\n"
            "    om_priv_user_main();\n"
            "    float om_priv_clip = (om_priv_preview_clip == 1)\n"
            "        ? om_priv_preview_mask(om_priv_viewport_px, om_priv_skew_px, om_priv_inset_px)\n"
            "        : 1.0;\n"
            "    %s = vec4(clamp(%s.rgb, 0.0, 1.0) * (om_priv_fade * om_priv_clip), om_priv_clip);\n"
            "}\n",
            out_var, out_var, out_var);
        if (n > 0) len += (size_t)n;
    }

    out[len] = '\0';
    *out_glsl = out;
    if (out_entry_kind) *out_entry_kind = entry_kind;
    return true;
}

static bool load_and_preprocess_custom_shader(const char* path, char** out_glsl,
                                              int* out_entry_kind, char* err, size_t err_sz) {
    char* raw = NULL;
    size_t raw_len = 0;
    if (!read_shader_file_capped(path, &raw, &raw_len, err, err_sz)) {
        return false;
    }
    bool ok = preprocess_custom_shader_source(raw, raw_len, out_glsl, out_entry_kind, err, err_sz);
    free(raw);
    return ok;
}

static int resolve_initial_fade_ms(const char* env_fade) {
    if (!env_fade || !*env_fade) return 0;
    while (isspace((unsigned char)*env_fade)) env_fade++;
    if (!*env_fade) return 0;
    char* endp = NULL;
    long fm = strtol(env_fade, &endp, 10);
    if (!endp || endp == env_fade) return 0;
    while (isspace((unsigned char)*endp)) endp++;
    if (*endp != '\0') return 0;
    if (fm <= 0) return 0;
    if (fm > 3000) return 3000;
    return (int)fm;
}

static float fade_smoothstep(double elapsed_ms, int fade_ms) {
    if (fade_ms <= 0) return 1.0f;
    double u = elapsed_ms / (double)fade_ms;
    if (u <= 0.0) return 0.0f;
    if (u >= 1.0) return 1.0f;
    return (float)(u * u * (3.0 - 2.0 * u));
}

static int detect_total_ram_mb(const char* meminfo_path) {
    const char* override = getenv("OMARCHY_AMBIENT_TEST_MEM_MB");
    if (override && *override) {
        char* endp = NULL;
        long v = strtol(override, &endp, 10);
        if (endp && *endp == '\0' && v > 0) return (int)v;
    }
    FILE* f = fopen(meminfo_path ? meminfo_path : "/proc/meminfo", "r");
    if (!f) return 0;
    char line[256];
    int mb = 0;
    while (fgets(line, sizeof(line), f)) {
        unsigned long kb = 0;
        if (sscanf(line, "MemTotal: %lu kB", &kb) == 1 && kb > 0) {
            mb = (int)(kb / 1024UL);
            break;
        }
    }
    fclose(f);
    return mb;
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

// ------------------------------------------------------------------ Theme Loading & Inotify

static void load_gl_theme_colors(GlThemeColors* out) {
    memset(out, 0, sizeof(*out));

    OmTheme base_theme;
    om_theme_load(&base_theme);
    out->is_light = base_theme.is_light;

    OmRawPalette p;
    memset(&p, 0, sizeof(p));
    char path[1024];
    if (om_resolve_theme_path(path, sizeof(path))) {
        om_parse_toml_file(path, &p);
    }

    // Bidirectional ANSI color0..color15 fallback for themes defining only ANSI slots
    if (!p.background.set && p.color[0].set) om_set_opt(&p.background, p.color[0].val);
    if (!p.green.set && p.color[2].set) om_set_opt(&p.green, p.color[2].val);
    if (!p.blue.set && p.color[4].set) om_set_opt(&p.blue, p.color[4].val);
    if (!p.magenta.set && p.color[5].set) om_set_opt(&p.magenta, p.color[5].val);
    if (!p.cyan.set && p.color[6].set) om_set_opt(&p.cyan, p.color[6].val);
    if (!p.foreground.set && p.color[7].set) om_set_opt(&p.foreground, p.color[7].val);
    if (!p.bright_blue.set && p.color[12].set) om_set_opt(&p.bright_blue, p.color[12].val);
    if (!p.bright_magenta.set && p.color[13].set) om_set_opt(&p.bright_magenta, p.color[13].val);
    if (!p.bright_foreground.set && p.color[15].set) om_set_opt(&p.bright_foreground, p.color[15].val);

    OmRgb bg = p.background.set ? p.background.val : om_hex_lit(0x0b0d14);
    out->bg_srgb = bg;
    out->bg_lin = rgb_srgb_to_linear(bg);

    // crystal-drift palette: ['accent', 'blue', 'magenta', 'cyan', 'bright_blue', 'bright_magenta', 'green']
    const OmOptRgb candidates[7] = {
        p.accent, p.blue, p.magenta, p.cyan, p.bright_blue, p.bright_magenta, p.green
    };
    int n_pal = 0;
    for (int i = 0; i < 7; i++) {
        if (candidates[i].set) {
            out->palette_srgb[n_pal] = candidates[i].val;
            out->palette_lin[n_pal] = rgb_srgb_to_linear(candidates[i].val);
            n_pal++;
        }
    }
    if (n_pal == 0) {
        static const uint32_t fallbacks[4] = { 0x7aa2f7, 0xbb9af7, 0x7dcfff, 0x9ece6a };
        for (int i = 0; i < 4; i++) {
            OmRgb c = om_hex_lit(fallbacks[i]);
            out->palette_srgb[n_pal] = c;
            out->palette_lin[n_pal] = rgb_srgb_to_linear(c);
            n_pal++;
        }
    }
    out->palette_count = n_pal;

    OmRgb hemi_sky = p.bright_foreground.set ? p.bright_foreground.val
                   : (p.foreground.set ? p.foreground.val : om_hex_lit(0xc0caf5));
    out->hemi_sky_lin = rgb_srgb_to_linear(hemi_sky);
    out->hemi_ground_lin = out->bg_lin;

    OmRgb pt_col = p.accent.set ? p.accent.val
                 : (p.blue.set ? p.blue.val : om_hex_lit(0x7aa2f7));
    out->point_lin = rgb_srgb_to_linear(pt_col);

    out->star_srgb = p.foreground.set ? p.foreground.val : om_hex_lit(0xa9b1d6);

    // signal-field low & high + 4-stop sky gradient
    OmRgb low_srgb = p.blue.set ? p.blue.val
                   : (p.accent.set ? p.accent.val : om_hex_lit(0x7aa2f7));
    OmRgb high_srgb = p.bright_magenta.set ? p.bright_magenta.val
                    : (p.magenta.set ? p.magenta.val : om_hex_lit(0xbb9af7));
    out->low_lin = rgb_srgb_to_linear(low_srgb);
    out->high_lin = rgb_srgb_to_linear(high_srgb);

    out->sky_stop0_srgb = out->bg_srgb;
    out->sky_stop1_srgb = rgb_linear_to_srgb(rgb_lerp(out->bg_lin, out->high_lin, 0.10f));
    out->sky_stop2_srgb = rgb_linear_to_srgb(rgb_lerp(out->bg_lin, out->low_lin, 0.22f));
    out->sky_stop3_srgb = out->bg_srgb;

    // Omarchy Live Theme sRGB uniforms for custom shaders
    out->fg_srgb = out->star_srgb;
    out->accent_srgb = pt_col;
    static const char* const ansi_keys[16] = {
        "color0", "color1", "color2", "color3", "color4", "color5", "color6", "color7",
        "color8", "color9", "color10", "color11", "color12", "color13", "color14", "color15"
    };
    for (int i = 0; i < 16; i++) {
        const OmToken* tok = om_theme_find_token(&base_theme, ansi_keys[i], strlen(ansi_keys[i]));
        out->ansi_srgb[i] = tok ? tok->rgb : out->bg_srgb;
    }
    if (!p.color[0].set && !p.darker_background.set) {
        out->ansi_srgb[0] = out->bg_srgb;
    }
}

static void sync_crystal_instance_colors(App* app) {
    int n_pal = app->theme.palette_count > 0 ? app->theme.palette_count : 1;
    for (int i = 0; i < CRYSTAL_COUNT; i++) {
        OmRgb c = app->theme.palette_lin[i % n_pal];
        app->crystal_colors[i * 3 + 0] = c.r;
        app->crystal_colors[i * 3 + 1] = c.g;
        app->crystal_colors[i * 3 + 2] = c.b;
    }
    if (app->vbo_inst_color) {
        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_inst_color);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(app->crystal_colors), app->crystal_colors);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
}

static void refresh_theme_watches(App* app) {
    if (app->inotify_fd < 0) return;

    char resolved[PATH_MAX];
    char dir_buf[PATH_MAX];
    dir_buf[0] = '\0';

    if (om_resolve_theme_path(resolved, sizeof(resolved)) && resolved[0]) {
        char real_buf[PATH_MAX];
        const char* use_path = realpath(resolved, real_buf) ? real_buf : resolved;
        char copy[PATH_MAX];
        snprintf(copy, sizeof(copy), "%s", use_path);
        const char* dn = dirname(copy);
        if (dn && *dn) {
            snprintf(dir_buf, sizeof(dir_buf), "%s", dn);
        }
    }

    if (dir_buf[0] && strcmp(dir_buf, app->watched_theme_dir) != 0) {
        if (app->wd_theme_dir >= 0) {
            inotify_rm_watch(app->inotify_fd, app->wd_theme_dir);
            app->wd_theme_dir = -1;
        }
        app->wd_theme_dir = inotify_add_watch(
            app->inotify_fd, dir_buf,
            IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_DELETE_SELF | IN_MOVE_SELF);
        snprintf(app->watched_theme_dir, sizeof(app->watched_theme_dir), "%s", dir_buf);
    }
}

static bool reload_custom_shader_program(App* app);

static void refresh_shader_watch(App* app) {
    if (app->inotify_fd < 0 || app->scene_kind != SCENE_CUSTOM_SHADER || !app->shader_path[0]) {
        return;
    }
    char real_buf[PATH_MAX];
    const char* use_path = realpath(app->shader_path, real_buf) ? real_buf : app->shader_path;

    char copy_dir[PATH_MAX];
    char copy_base[PATH_MAX];
    snprintf(copy_dir, sizeof(copy_dir), "%s", use_path);
    snprintf(copy_base, sizeof(copy_base), "%s", use_path);
    const char* dn = dirname(copy_dir);
    const char* bn = basename(copy_base);
    if (!dn || !*dn || !bn || !*bn) return;

    snprintf(app->shader_basename, sizeof(app->shader_basename), "%s", bn);
    if (strcmp(dn, app->watched_shader_dir) != 0) {
        if (app->wd_shader_dir >= 0 && app->wd_shader_dir != app->wd_theme_dir &&
            app->wd_shader_dir != app->wd_state_current) {
            inotify_rm_watch(app->inotify_fd, app->wd_shader_dir);
        }
        app->wd_shader_dir = inotify_add_watch(
            app->inotify_fd, dn,
            IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_MODIFY);
        snprintf(app->watched_shader_dir, sizeof(app->watched_shader_dir), "%s", dn);
    }
}

static void theme_watch_init(App* app) {
    app->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    app->wd_state_current = -1;
    app->wd_theme_dir = -1;
    app->wd_shader_dir = -1;
    if (app->inotify_fd < 0) return;

    const char* home = getenv("HOME");
    const char* xdg_state = getenv("XDG_STATE_HOME");
    char current_dir[PATH_MAX];
    int n = 0;
    if (xdg_state && *xdg_state) {
        n = snprintf(current_dir, sizeof(current_dir), "%s/omarchy/current", xdg_state);
    } else if (home && *home) {
        n = snprintf(current_dir, sizeof(current_dir), "%s/.local/state/omarchy/current", home);
    }
    if (n > 0 && (size_t)n < sizeof(current_dir)) {
        app->wd_state_current = inotify_add_watch(
            app->inotify_fd, current_dir,
            IN_CREATE | IN_MOVED_TO | IN_CLOSE_WRITE | IN_DELETE | IN_ATTRIB);
    }
    refresh_theme_watches(app);
    refresh_shader_watch(app);
}

static void theme_watch_drain(App* app) {
    if (app->inotify_fd < 0) return;
    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    bool theme_changed = false;
    bool shader_changed = false;
    for (;;) {
        ssize_t n = read(app->inotify_fd, buf, sizeof(buf));
        if (n <= 0) break;
        ssize_t off = 0;
        while (off < n) {
            const struct inotify_event* ev = (const struct inotify_event*)(buf + off);
            if (ev->wd == app->wd_state_current || ev->wd == app->wd_theme_dir) {
                theme_changed = true;
            }
            if (app->wd_shader_dir >= 0 && ev->wd == app->wd_shader_dir) {
                if (ev->len > 0 && app->shader_basename[0] &&
                    strcmp(ev->name, app->shader_basename) == 0) {
                    shader_changed = true;
                }
            }
            off += (ssize_t)sizeof(struct inotify_event) + (ssize_t)ev->len;
        }
    }
    if (theme_changed) {
        app->watched_theme_dir[0] = '\0';
        refresh_theme_watches(app);
        load_gl_theme_colors(&app->theme);
        if (app->scene_kind == SCENE_CRYSTAL_DRIFT) {
            sync_crystal_instance_colors(app);
        }
        app->need_redraw = true;
    }
    if (shader_changed) {
        if (app->egl_dpy != EGL_NO_DISPLAY) {
            reload_custom_shader_program(app);
        }
        app->need_redraw = true;
    }
}

// ------------------------------------------------------------------ Power & Governor

static bool read_small_file(const char* path, char* buf, size_t sz) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, buf, sz - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ' || buf[n - 1] == '\t')) {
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
        int nt = snprintf(p_type, sizeof(p_type), "%s/%s/type", dir_path, ent->d_name);
        if (nt <= 0 || (size_t)nt >= sizeof(p_type)) continue;
        if (!read_small_file(p_type, buf, sizeof(buf))) continue;
        if (strcmp(buf, "Mains") != 0) continue;
        any_mains = true;
        int no = snprintf(p_on, sizeof(p_on), "%s/%s/online", dir_path, ent->d_name);
        if (no > 0 && (size_t)no < sizeof(p_on) &&
            read_small_file(p_on, buf, sizeof(buf)) && strcmp(buf, "1") == 0) {
            any_online = true;
        }
    }
    closedir(d);
    *out_has_charger = any_mains;
    *out_on_battery = any_mains && !any_online;
    return true;
}

static bool pread_u64_fd(int fd, uint64_t* out) {
    char buf[64];
    int n = om_drm_pread_attr(fd, buf, sizeof(buf));
    if (n <= 0) return false;
    char* endp = NULL;
    unsigned long long v = strtoull(buf, &endp, 10);
    if (!endp || endp == buf || *endp != '\0') return false;
    *out = (uint64_t)v;
    return true;
}

static bool parse_agx_busy_ns_str(const char* text, uint64_t* out) {
    if (!text) return false;
    const char* p = text;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (strncmp(p, "busy_ns", 7) == 0) {
            const char* q = p + 7;
            if (*q == ':' || *q == '=' || *q == ' ' || *q == '\t') {
                while (*q == ':' || *q == '=' || *q == ' ' || *q == '\t') q++;
                if (isdigit((unsigned char)*q)) {
                    char* endp = NULL;
                    unsigned long long v = strtoull(q, &endp, 10);
                    if (endp && endp > q) {
                        *out = (uint64_t)v;
                        return true;
                    }
                }
            }
        }
        while (*p && *p != '\n') p++;
    }
    return false;
}

static bool pread_agx_busy_ns_fd(int fd, uint64_t* out) {
    char buf[2048];
    int n = om_drm_pread_attr(fd, buf, sizeof(buf));
    if (n <= 0) return false;
    return parse_agx_busy_ns_str(buf, out);
}

static bool is_drm_card_name(const char* name) {
    if (strncmp(name, "card", 4) != 0) return false;
    const char* p = name + 4;
    if (!isdigit((unsigned char)*p)) return false;
    while (isdigit((unsigned char)*p)) p++;
    return *p == '\0';
}

static void governor_close(GpuGovernor* gov) {
    for (int i = 0; i < gov->fd_count; i++) {
        if (gov->fds[i] >= 0) close(gov->fds[i]);
        gov->fds[i] = -1;
    }
    gov->fd_count = 0;
    gov->kind = GPU_METER_NONE;
}

static void governor_init(GpuGovernor* gov, const char* drm_root) {
    memset(gov, 0, sizeof(*gov));
    gov->fds[0] = gov->fds[1] = gov->fds[2] = -1;
    gov->active_fps = 60;
    gov->slow_gpu = false;

    if (!drm_root || !*drm_root) return;
    DIR* dir = opendir(drm_root);
    if (!dir) return;

    char cards[16][256];
    int n_cards = 0;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL && n_cards < 16) {
        if (is_drm_card_name(ent->d_name) && strlen(ent->d_name) < sizeof(cards[0])) {
            memcpy(cards[n_cards], ent->d_name, strlen(ent->d_name) + 1);
            n_cards++;
        }
    }
    closedir(dir);

    // Lexicographical sort so card0 is probed deterministically before card1
    for (int i = 0; i < n_cards; i++) {
        for (int j = i + 1; j < n_cards; j++) {
            if (strcmp(cards[i], cards[j]) > 0) {
                char tmp[256];
                memcpy(tmp, cards[i], sizeof(tmp));
                memcpy(cards[i], cards[j], sizeof(tmp));
                memcpy(cards[j], tmp, sizeof(tmp));
            }
        }
    }

    static const char* const rc6_dirs[3] = { "gt/gt0", "power", "device/tile0/gt0/gtidle" };
    static const char* const rc6_files[3] = { "rc6_residency_ms", "rc6p_residency_ms", "rc6pp_residency_ms" };

    for (int c = 0; c < n_cards; c++) {
        for (int d = 0; d < 3; d++) {
            int found_fds[3] = { -1, -1, -1 };
            int found_cnt = 0;
            for (int f = 0; f < 3; f++) {
                char p[PATH_MAX];
                int n = snprintf(p, sizeof(p), "%s/%s/%s/%s", drm_root, cards[c], rc6_dirs[d], rc6_files[f]);
                if (n <= 0 || (size_t)n >= sizeof(p)) continue;
                int fd = open(p, O_RDONLY | O_CLOEXEC);
                if (fd >= 0) {
                    uint64_t dummy = 0;
                    if (pread_u64_fd(fd, &dummy)) {
                        found_fds[found_cnt++] = fd;
                    } else {
                        close(fd);
                    }
                }
            }
            if (found_cnt > 0) {
                gov->kind = GPU_METER_RC6;
                gov->fd_count = found_cnt;
                for (int i = 0; i < found_cnt; i++) gov->fds[i] = found_fds[i];
                return;
            }

            char idle_p[PATH_MAX];
            int ni = snprintf(idle_p, sizeof(idle_p), "%s/%s/%s/idle_residency_ms", drm_root, cards[c], rc6_dirs[d]);
            if (ni > 0 && (size_t)ni < sizeof(idle_p)) {
                int fd = open(idle_p, O_RDONLY | O_CLOEXEC);
                if (fd >= 0) {
                    uint64_t dummy = 0;
                    if (pread_u64_fd(fd, &dummy)) {
                        gov->kind = GPU_METER_RC6;
                        gov->fds[0] = fd;
                        gov->fd_count = 1;
                        return;
                    }
                    close(fd);
                }
            }
        }

        char amd_p[PATH_MAX];
        int na = snprintf(amd_p, sizeof(amd_p), "%s/%s/device/gpu_busy_percent", drm_root, cards[c]);
        if (na > 0 && (size_t)na < sizeof(amd_p)) {
            int fd = open(amd_p, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                uint64_t dummy = 0;
                if (pread_u64_fd(fd, &dummy)) {
                    gov->kind = GPU_METER_BUSY_PCT;
                    gov->fds[0] = fd;
                    gov->fd_count = 1;
                    return;
                }
                close(fd);
            }
        }

        char agx_p[PATH_MAX];
        int ng = snprintf(agx_p, sizeof(agx_p), "%s/%s/device/agx_stats", drm_root, cards[c]);
        if (ng > 0 && (size_t)ng < sizeof(agx_p)) {
            int fd = open(agx_p, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                uint64_t dummy = 0;
                if (pread_agx_busy_ns_fd(fd, &dummy)) {
                    gov->kind = GPU_METER_AGX_NS;
                    gov->fds[0] = fd;
                    gov->fd_count = 1;
                    return;
                }
                close(fd);
            }
        }
    }
}

static bool governor_read_gpu_counter(const GpuGovernor* gov, uint64_t* out_val) {
    if (gov->kind == GPU_METER_RC6) {
        uint64_t sum = 0;
        for (int i = 0; i < gov->fd_count; i++) {
            uint64_t v = 0;
            if (!pread_u64_fd(gov->fds[i], &v)) return false;
            sum += v;
        }
        *out_val = sum;
        return true;
    }
    if (gov->kind == GPU_METER_BUSY_PCT) {
        return pread_u64_fd(gov->fds[0], out_val);
    }
    if (gov->kind == GPU_METER_AGX_NS) {
        return pread_agx_busy_ns_fd(gov->fds[0], out_val);
    }
    return false;
}

static void governor_prime(GpuGovernor* gov, double wall_now, double cpu_now) {
    uint64_t gval = 0;
    if (gov->kind != GPU_METER_NONE && governor_read_gpu_counter(gov, &gval)) {
        gov->prev_gpu_val = gval;
        gov->prev_gpu_time = wall_now;
        gov->has_prev_gpu = true;
    } else {
        gov->has_prev_gpu = false;
    }
    gov->prev_cpu_sec = cpu_now;
    gov->prev_cpu_wall = wall_now;
    gov->has_prev_cpu = true;
    gov->last_sample_time = wall_now;
}

static bool governor_sample_gpu(GpuGovernor* gov, double wall_now, double* out_pct) {
    if (gov->kind == GPU_METER_NONE) return false;
    uint64_t val = 0;
    if (!governor_read_gpu_counter(gov, &val)) return false;

    if (gov->kind == GPU_METER_BUSY_PCT) {
        gov->prev_gpu_time = wall_now;
        double pct = (double)val;
        if (pct < 0.0) pct = 0.0;
        if (pct > 100.0) pct = 100.0;
        *out_pct = pct;
        return true;
    }

    if (!gov->has_prev_gpu) {
        gov->prev_gpu_val = val;
        gov->prev_gpu_time = wall_now;
        gov->has_prev_gpu = true;
        return false;
    }

    double dt = wall_now - gov->prev_gpu_time;
    uint64_t prev = gov->prev_gpu_val;
    gov->prev_gpu_val = val;
    gov->prev_gpu_time = wall_now;
    if (dt <= 1e-4 || val < prev) return false;

    uint64_t delta = val - prev;
    if (gov->kind == GPU_METER_RC6) {
        if (delta > 0) gov->ever_advanced = true;
        if (!gov->ever_advanced) return false;
        double dt_ms = dt * 1000.0;
        double pct = (1.0 - (double)delta / dt_ms) * 100.0;
        if (pct < 0.0) pct = 0.0;
        if (pct > 100.0) pct = 100.0;
        *out_pct = pct;
        return true;
    }

    if (gov->kind == GPU_METER_AGX_NS) {
        double dt_ns = dt * 1e9;
        double pct = ((double)delta / dt_ns) * 100.0;
        if (pct < 0.0) pct = 0.0;
        if (pct > 100.0) pct = 100.0;
        *out_pct = pct;
        return true;
    }
    return false;
}

static bool governor_sample_cpu(GpuGovernor* gov, double wall_now, double cpu_now, double* out_pct) {
    if (!gov->has_prev_cpu) {
        gov->prev_cpu_sec = cpu_now;
        gov->prev_cpu_wall = wall_now;
        gov->has_prev_cpu = true;
        return false;
    }
    double dt = wall_now - gov->prev_cpu_wall;
    double dcpu = cpu_now - gov->prev_cpu_sec;
    gov->prev_cpu_sec = cpu_now;
    gov->prev_cpu_wall = wall_now;
    if (dt <= 1e-4 || dcpu < 0.0) return false;
    double pct = (dcpu / dt) * 100.0;
    if (pct < 0.0) pct = 0.0;
    *out_pct = pct;
    return true;
}

// Evaluates 60 -> 30 -> 20 active FPS stepping; returns true when slow_gpu tier changed
static bool governor_evaluate_samples(GpuGovernor* gov, bool has_gpu, double gpu_pct,
                                      bool has_cpu, double cpu_pct) {
    if (has_gpu) gov->last_gpu_pct = gpu_pct;
    if (has_cpu) gov->last_cpu_pct = cpu_pct;
    bool prev_slow = gov->slow_gpu;

    bool overloaded = (has_gpu && gpu_pct > GOV_GPU_HIGH_PCT) ||
                      (has_cpu && cpu_pct > GOV_CPU_HIGH_PCT);
    if (overloaded) {
        gov->clean_ticks = 0;
        if (gov->active_fps > 30) gov->active_fps = 30;
        else if (gov->active_fps > 20) gov->active_fps = 20;
    } else {
        bool gpu_calm = !has_gpu || gpu_pct <= GOV_GPU_LOW_PCT;
        bool cpu_calm = !has_cpu || cpu_pct <= GOV_CPU_LOW_PCT;
        if ((has_gpu || has_cpu) && gpu_calm && cpu_calm && gov->active_fps < 60) {
            gov->clean_ticks++;
            if (gov->clean_ticks >= GOV_RECOVER_TICKS) {
                gov->clean_ticks = 0;
                if (gov->active_fps < 30) gov->active_fps = 30;
                else gov->active_fps = 60;
            }
        } else {
            gov->clean_ticks = 0;
        }
    }

    gov->slow_gpu = (gov->active_fps <= 30);
    return gov->slow_gpu != prev_slow;
}

static bool governor_tick(GpuGovernor* gov, double wall_now, double cpu_now) {
    if ((wall_now - gov->last_sample_time) < GOV_SAMPLE_INTERVAL_SEC) return false;
    gov->last_sample_time = wall_now;
    double gpu_pct = 0.0, cpu_pct = 0.0;
    bool has_gpu = governor_sample_gpu(gov, wall_now, &gpu_pct);
    bool has_cpu = governor_sample_cpu(gov, wall_now, cpu_now, &cpu_pct);
    return governor_evaluate_samples(gov, has_gpu, gpu_pct, has_cpu, cpu_pct);
}

// ------------------------------------------------------------------ Render-Scale & Target FPS

static void compute_render_buffer_size(int logical_w, int logical_h, uint32_t scale_120, int int_scale,
                                       bool has_frac, bool has_viewport, bool is_preview,
                                       bool on_battery, bool low_ram, bool slow_gpu,
                                       int* out_bw, int* out_bh) {
    if (logical_w < 1) logical_w = 1;
    if (logical_h < 1) logical_h = 1;

    int bw, bh;
    if (has_frac && has_viewport && scale_120 > 0) {
        bw = (int)(((int64_t)logical_w * (int64_t)scale_120 + 60) / 120);
        bh = (int)(((int64_t)logical_h * (int64_t)scale_120 + 60) / 120);
    } else {
        int s = int_scale > 0 ? int_scale : 1;
        bw = logical_w * s;
        bh = logical_h * s;
    }

    if (has_viewport && !is_preview) {
        int64_t max_pixels = (on_battery || low_ram || slow_gpu) ? PIXELS_1080P : PIXELS_1440P;
        int64_t cur_pixels = (int64_t)bw * (int64_t)bh;
        if (cur_pixels > max_pixels) {
            double ratio = sqrt((double)max_pixels / (double)cur_pixels);
            bw = (int)lrint((double)bw * ratio);
            bh = (int)lrint((double)bh * ratio);
        }
    }

    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;
    *out_bw = bw;
    *out_bh = bh;
}

static bool pointer_input_active(const App* app, double now) {
    if (app->is_screensaver || app->cursor_over_window || !app->pointer_active) {
        return false;
    }
    double age = now - app->last_pointer_time;
    if (age < 1.0) return true;
    if (app->scene_kind == SCENE_CRYSTAL_DRIFT) {
        return (fabsf(app->ptr_ndc_x - app->aim_x) + fabsf(app->ptr_ndc_y - app->aim_y)) > 0.008f;
    }
    if (app->scene_kind == SCENE_SIGNAL_FIELD) {
        return age < 3.5 && (app->pulse > 0.03f || app->stir > 0.03f);
    }
    return false;
}

static int active_auto_ceiling(const App* app) {
    int lim = app->gov.active_fps > 0 ? app->gov.active_fps : 60;
    if (lim > 60) lim = 60; // Cap >60Hz panels (120/144/240Hz) to 60fps in auto mode
    if (app->chosen_output_idx >= 0) {
        int32_t mhz = app->outputs[app->chosen_output_idx].refresh_mhz;
        if (mhz >= 1000 && mhz < 59500) {
            int panel_hz = (int)((mhz + 500) / 1000);
            if (panel_hz >= 1 && panel_hz < lim) lim = panel_hz;
        }
    }
    if (app->low_ram && lim > 30) lim = 30;
    return lim;
}

// Returns target FPS:
//   < 0 => occluded / battery-off / DPMS-off: disarm timerfd & sleep in poll(-1) (0.00% CPU, 0.0% GPU)
//   > 0 => paced FPS (caps >60Hz panels to 60fps in auto mode)
static int compute_target_fps(const App* app, double now) {
    if (!app->is_preview && !app->is_screensaver) {
        if (app->hypr_plugin_active && app->occluded) return -1;
        if (app->on_battery && app->battery_mode == BAT_MODE_OFF) return -1;
    }

    int cap = app->user_fps; // 0 = auto
    int auto_lim = active_auto_ceiling(app);

    if (app->is_preview) {
        int pv = (app->on_battery && app->battery_mode == BAT_MODE_20FPS) ? 20 : 30;
        return (cap > 0 && cap < pv) ? cap : pv;
    }

    if (app->is_screensaver) {
        int ss = (app->on_battery && app->battery_mode == BAT_MODE_20FPS) ? 20 : auto_lim;
        return (cap > 0) ? ((app->on_battery && app->battery_mode == BAT_MODE_20FPS && cap > 20) ? 20 : cap) : ss;
    }

    if (app->fading_in) {
        return cap > 0 ? cap : auto_lim;
    }

    bool active_input = pointer_input_active(app, now);

    if (app->on_battery && app->battery_mode == BAT_MODE_20FPS) {
        int lim = 20;
        if (!active_input && app->rest_fps > 0) {
            lim = app->rest_fps < 6 ? app->rest_fps : 6;
        }
        return (cap > 0 && cap < lim) ? cap : lim;
    }

    if (app->rest_fps > 0) {
        if (app->cursor_over_window && app->visible_pct < 20.0f) {
            int lim = app->has_custom_rest_fps ? app->rest_fps : 6;
            return (cap > 0 && cap < lim) ? cap : lim;
        }
        if (!active_input) {
            int lim = app->rest_fps;
            return (cap > 0 && cap < lim) ? cap : lim;
        }
    }

    return cap > 0 ? cap : auto_lim;
}

static void arm_timer_ns(int tfd, int64_t ns) {
    if (tfd < 0) return;
    struct itimerspec its;
    memset(&its, 0, sizeof(its));
    if (ns > 0) {
        its.it_value.tv_sec = (time_t)(ns / 1000000000LL);
        its.it_value.tv_nsec = (long)(ns % 1000000000LL);
    }
    timerfd_settime(tfd, 0, &its, NULL);
}

// ------------------------------------------------------------------ Hyprland IPC (socket + socket2)

static const char* json_skip_ws(const char* p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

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

static bool hypr_parse_ambient_json(App* app, const char* json) {
    const char* entry = json_find_named_entry(json, app->output_name);
    if (!entry) return false;

    const char* v_over = json_obj_find_key(entry, "cursor_over_window");
    const char* v_vis = json_obj_find_key(entry, "visible");
    const char* v_rects = json_obj_find_key(entry, "opaque_visible_rects");
    const char* v_state = json_obj_find_key(entry, "state");
    if (!v_over && !v_vis && !v_rects && !v_state) return false;

    bool prev_occluded = app->occluded;
    app->hypr_plugin_active = true;

    if (v_over) {
        app->cursor_over_window = (strncmp(v_over, "true", 4) == 0);
        if (app->cursor_over_window) app->pointer_active = false;
    }
    if (v_vis) {
        app->visible_pct = strtof(v_vis, NULL);
    }
    if (v_rects && *v_rects == '[') {
        const char* p = json_skip_ws(v_rects + 1);
        app->occluded = (*p == ']');
    }
    if (v_state) {
        char st[32];
        if (json_parse_string(v_state, st, sizeof(st), NULL)) {
            if (strcmp(st, "covered") == 0 || strcmp(st, "off") == 0 ||
                strcmp(st, "locked") == 0 || strcmp(st, "hidden") == 0) {
                app->occluded = true;
            } else if (strcmp(st, "visible") == 0 && !v_rects) {
                app->occluded = false;
            }
        }
    }
    if (prev_occluded && !app->occluded) {
        app->need_redraw = true;
    }
    return true;
}

static bool hypr_refresh_ambient(App* app) {
    char buf[32768];
    if (!hypr_query_socket(app->hypr_sock_path, "j/ambient", buf, sizeof(buf))) {
        return false;
    }
    return hypr_parse_ambient_json(app, buf);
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

    hypr_refresh_ambient(app);
    hypr_connect_socket2(app);
}

static bool event_matches_output(const char* rest, const char* output_name, const char** after_out) {
    if (!output_name || !*output_name) {
        const char* comma = strchr(rest, ',');
        if (after_out) *after_out = comma ? (comma + 1) : NULL;
        return true;
    }
    size_t olen = strlen(output_name);
    if (strncmp(rest, output_name, olen) != 0) return false;
    if (rest[olen] == '\0') {
        if (after_out) *after_out = NULL;
        return true;
    }
    if (rest[olen] == ',') {
        if (after_out) *after_out = rest + olen + 1;
        return true;
    }
    return false;
}

static void hypr_handle_event_line(App* app, const char* line) {
    if (strncmp(line, "ambient>>", 9) == 0) {
        const char* payload = NULL;
        if (!event_matches_output(line + 9, app->output_name, &payload)) return;
        app->hypr_plugin_active = true;
        if (payload && *payload) {
            const char* comma = strchr(payload, ',');
            size_t slen = comma ? (size_t)(comma - payload) : strlen(payload);
            if ((slen == 7 && strncmp(payload, "covered", 7) == 0) ||
                (slen == 6 && strncmp(payload, "locked", 6) == 0) ||
                (slen == 3 && strncmp(payload, "off", 3) == 0) ||
                (slen == 6 && strncmp(payload, "hidden", 6) == 0)) {
                app->occluded = true;
                app->pointer_active = false;
            } else if (slen == 7 && strncmp(payload, "visible", 7) == 0) {
                bool was_occ = app->occluded;
                app->occluded = false;
                if (was_occ) app->need_redraw = true;
            }
        }
        hypr_refresh_ambient(app);
    } else if (strncmp(line, "ambient_rects>>", 15) == 0) {
        if (event_matches_output(line + 15, app->output_name, NULL)) {
            hypr_refresh_ambient(app);
        }
    } else if (strncmp(line, "dpms>>", 6) == 0) {
        // dpms>>0,<output> or dpms>>1,<output>
        const char* rest = line + 6;
        bool on = (rest[0] == '1');
        const char* out_part = (rest[0] && rest[1] == ',') ? (rest + 2) : "";
        if (!app->output_name[0] || !*out_part || strcmp(out_part, app->output_name) == 0) {
            const char* active_out = app->output_name[0]
                ? app->output_name
                : (app->chosen_output_idx >= 0 ? app->outputs[app->chosen_output_idx].name : "");
            (void)om_drm_output_is_dpms_off_force(active_out);
            if (on) app->need_redraw = true;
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
            hypr_connect_socket2(app);
            if (!hypr_refresh_ambient(app)) {
                app->hypr_plugin_active = false;
                app->occluded = false;
                app->need_redraw = true;
            }
            break;
        }
        if (n == 0) {
            close(app->hypr_fd);
            app->hypr_fd = -1;
            hypr_connect_socket2(app);
            if (!hypr_refresh_ambient(app)) {
                app->hypr_plugin_active = false;
                app->occluded = false;
                app->need_redraw = true;
            }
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

static void update_opaque_region(App* app, bool opaque) {
    if (!app->compositor || !app->surface || app->logical_w <= 0 || app->logical_h <= 0) return;
    struct wl_region* reg = wl_compositor_create_region(app->compositor);
    if (opaque && !app->is_preview) {
        wl_region_add(reg, 0, 0, app->logical_w, app->logical_h);
    }
    wl_surface_set_opaque_region(app->surface, reg);
    wl_region_destroy(reg);
}

static void update_surface_geometry(App* app) {
    if (app->logical_w <= 0 || app->logical_h <= 0) return;
    int new_bw = 1, new_bh = 1;
    bool bat_throttle = app->on_battery && app->battery_mode != BAT_MODE_FULL;
    compute_render_buffer_size(
        app->logical_w, app->logical_h, app->scale_120, app->int_scale,
        app->frac_scale != NULL, app->viewport != NULL, app->is_preview,
        bat_throttle, app->low_ram, app->gov.slow_gpu,
        &new_bw, &new_bh);

    if (app->viewport) {
        wp_viewport_set_destination(app->viewport, app->logical_w, app->logical_h);
        if (app->surface) wl_surface_set_buffer_scale(app->surface, 1);
    } else if (app->surface) {
        int s = app->int_scale > 0 ? app->int_scale : 1;
        wl_surface_set_buffer_scale(app->surface, s);
    }

    if (new_bw != app->buf_w || new_bh != app->buf_h) {
        app->buf_w = new_bw;
        app->buf_h = new_bh;
        if (app->egl_win) {
            wl_egl_window_resize(app->egl_win, app->buf_w, app->buf_h, 0, 0);
        }
        app->need_redraw = true;
    }

    update_opaque_region(app, !app->is_preview && (!app->fading_in || !app->egl_has_alpha));
}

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
    app->pointer_inside = false;
    app->pointer_has_pos = false;
    app->pointer_active = false;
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
    app->pointer_ever_moved = true;
    if (app->logical_w > 0 && app->logical_h > 0) {
        float nx = om_clampf((float)(x / (double)app->logical_w) * 2.0f - 1.0f, -1.0f, 1.0f);
        float ny = om_clampf(-((float)(y / (double)app->logical_h) * 2.0f - 1.0f), -1.0f, 1.0f);
        app->ptr_ndc_x = nx;
        app->ptr_ndc_y = ny;
        app->target_x = nx;
        app->target_y = ny;
        app->pointer_dirty = true;
        app->stir = 1.0f;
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
    if (!app->is_screensaver && button == BTN_LEFT) {
        bool down = (state == WL_POINTER_BUTTON_STATE_PRESSED);
        app->pointer_button_down = down;
        if (down && app->pointer_has_pos) {
            app->pointer_ever_moved = true;
            app->pointer_click_x = app->pointer_last_x;
            app->pointer_click_y = app->pointer_last_y;
        }
        if (app->scene_kind == SCENE_CUSTOM_SHADER && !app->is_preview) {
            app->pointer_active = true;
            app->last_pointer_time = now_monotonic();
            app->need_redraw = true;
        }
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

// ------------------------------------------------------------------ Scene Simulation (CPU)

static void init_scene_simulation(App* app, uint32_t seed) {
    app->rng_state = seed ? seed : 0x6D2B79F5u;
    app->hit_xz[0] = 0.0f;
    app->hit_xz[1] = -6.0f;
    app->stir = 0.0f;
    app->pulse = 0.0f;
    app->aim_x = 0.0f;
    app->aim_y = 0.0f;
    app->lean_x = 0.0f;
    app->lean_y = 0.0f;
    app->last_dt = 1.0f / 60.0f;
    app->frame_index = 0;

    if (app->scene_kind == SCENE_CRYSTAL_DRIFT) {
        int n_pal = app->theme.palette_count > 0 ? app->theme.palette_count : 1;
        for (int i = 0; i < CRYSTAL_COUNT; i++) {
            CrystalDriftItem* c = &app->crystals[i];
            c->x = rng_range(&app->rng_state, -16.0f, 16.0f);
            c->y = rng_range(&app->rng_state, -11.0f, 11.0f);
            c->z = rng_range(&app->rng_state, -18.0f, 5.0f);
            float size = rng_range(&app->rng_state, 0.2f, 1.0f);
            c->rise = rng_range(&app->rng_state, 0.12f, 0.40f);
            c->phase = rng_range(&app->rng_state, 0.0f, TWO_PI_F);
            c->rx = rng_range(&app->rng_state, 0.0f, 6.0f);
            c->ry = rng_range(&app->rng_state, 0.0f, 6.0f);
            c->rz = rng_range(&app->rng_state, 0.0f, 6.0f);
            c->vx = rng_range(&app->rng_state, -0.25f, 0.25f);
            c->vy = rng_range(&app->rng_state, -0.40f, 0.40f);
            c->vz = rng_range(&app->rng_state, -0.25f, 0.25f);
            c->sxz = size * 0.55f;
            c->sy = size * 1.35f;

            OmRgb col = app->theme.palette_lin[i % n_pal];
            app->crystal_colors[i * 3 + 0] = col.r;
            app->crystal_colors[i * 3 + 1] = col.g;
            app->crystal_colors[i * 3 + 2] = col.b;

            crystal_compose_matrix(&app->crystal_matrices[i * 16],
                                   c->x + sinf(c->phase) * 0.4f, c->y, c->z,
                                   c->rx, c->ry, c->rz, c->sxz, c->sy);
        }

        for (int i = 0; i < STAR_COUNT; i++) {
            app->star_positions[i * 3 + 0] = rng_range(&app->rng_state, -40.0f, 40.0f);
            app->star_positions[i * 3 + 1] = rng_range(&app->rng_state, -25.0f, 25.0f);
            app->star_positions[i * 3 + 2] = rng_range(&app->rng_state, -45.0f, -20.0f);
        }
    }
}

static void step_scene_simulation(App* app, double now) {
    double raw_dt = now - app->last_frame_time;
    if (raw_dt < 0.0) raw_dt = 0.0;
    if (raw_dt > 0.1) raw_dt = 0.1; // Match scene.js: Math.min(0.1, (now - last) / 1000)
    float dt = (float)raw_dt;
    app->last_frame_time = now;
    app->anim_time += raw_dt;
    app->last_dt = (dt > 1e-5f) ? dt : (1.0f / 60.0f);

    if (app->pointer_active && !pointer_input_active(app, now)) {
        app->pointer_active = false;
    }

    float aspect = (app->logical_w > 0 && app->logical_h > 0)
                 ? ((float)app->logical_w / (float)app->logical_h)
                 : (app->buf_h > 0 ? (float)app->buf_w / (float)app->buf_h : 1.0f);

    if (app->scene_kind == SCENE_CRYSTAL_DRIFT) {
        if (fabsf(app->ptr_ndc_x - app->aim_x) + fabsf(app->ptr_ndc_y - app->aim_y) > 1e-6f) {
            float k = 1.0f - expf(-dt * 1.5f);
            app->aim_x += (app->ptr_ndc_x - app->aim_x) * k;
            app->aim_y += (app->ptr_ndc_y - app->aim_y) * k;
        }

        float sway_time = (float)(app->anim_time * 0.2); // now_ms / 5000
        for (int i = 0; i < CRYSTAL_COUNT; i++) {
            CrystalDriftItem* c = &app->crystals[i];
            c->y += c->rise * dt;
            if (c->y > 12.0f) {
                c->y = -12.0f;
                c->x = rng_range(&app->rng_state, -16.0f, 16.0f);
            }
            c->rx += c->vx * dt;
            c->ry += c->vy * dt;
            c->rz += c->vz * dt;
            float px = c->x + sinf(sway_time + c->phase) * 0.4f;
            crystal_compose_matrix(&app->crystal_matrices[i * 16],
                                   px, c->y, c->z, c->rx, c->ry, c->rz, c->sxz, c->sy);
        }
    } else if (app->scene_kind == SCENE_SIGNAL_FIELD) {
        float t = (float)app->anim_time;
        app->pulse += (app->stir - app->pulse) * (1.0f - expf(-dt * 3.0f));
        app->stir *= expf(-dt * 0.8f);
        float lk = 1.0f - expf(-dt * 1.2f);
        app->lean_x += (app->target_x - app->lean_x) * lk;
        app->lean_y += (app->target_y - app->lean_y) * lk;

        if (app->pointer_dirty) {
            app->pointer_dirty = false;
            Vec3 cam_pos = {
                sinf(t * 0.05f) * 2.0f + app->lean_x * 1.5f,
                5.2f + app->lean_y * 0.8f,
                11.0f,
            };
            Vec3 look_at = { 0.0f, -0.5f, -10.0f };
            float hx = 0.0f, hz = -6.0f;
            if (signal_ray_ground_hit(cam_pos, look_at, 50.0f, aspect,
                                      app->ptr_ndc_x, app->ptr_ndc_y, &hx, &hz)) {
                app->hit_xz[0] = hx;
                app->hit_xz[1] = hz;
            }
        }
    }
}

// ------------------------------------------------------------------ GLES 3.0 Shaders

#define GLSL_COMMON_HELPERS \
    "float preview_mask(vec2 vp, float skew_px, float inset_px) {\n" \
    "    float y_top = vp.y - gl_FragCoord.y;\n" \
    "    float t = clamp(y_top / max(vp.y, 1.0), 0.0, 1.0);\n" \
    "    float k = abs(skew_px);\n" \
    "    float lx = (skew_px >= 0.0) ? mix(k + inset_px, inset_px, t) : mix(inset_px, k + inset_px, t);\n" \
    "    float rx = (skew_px >= 0.0) ? mix(vp.x - inset_px, vp.x - k - inset_px, t)\n" \
    "                                : mix(vp.x - k - inset_px, vp.x - inset_px, t);\n" \
    "    float mx = smoothstep(lx - 0.75, lx + 0.75, gl_FragCoord.x)\n" \
    "             * smoothstep(rx + 0.75, rx - 0.75, gl_FragCoord.x);\n" \
    "    float my = smoothstep(inset_px - 0.5, inset_px + 0.5, y_top)\n" \
    "             * smoothstep(vp.y - inset_px + 0.5, vp.y - inset_px - 0.5, y_top);\n" \
    "    return mx * my;\n" \
    "}\n" \
    "vec3 linear_to_srgb(vec3 c) {\n" \
    "    c = clamp(c, 0.0, 1.0);\n" \
    "    vec3 hi = pow(c, vec3(1.0 / 2.4)) * 1.055 - vec3(0.055);\n" \
    "    vec3 lo = c * 12.92;\n" \
    "    return mix(hi, lo, vec3(lessThanEqual(c, vec3(0.0031308))));\n" \
    "}\n"

static const char* SKY_VERT_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "out float v_top_t;\n"
    "void main() {\n"
    "    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);\n"
    "    v_top_t = (1.0 - pos.y) * 0.5;\n"
    "    gl_Position = vec4(pos, 0.0, 1.0);\n"
    "}\n";

static const char* CUSTOM_VERT_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "void main() {\n"
    "    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);\n"
    "    gl_Position = vec4(pos, 0.0, 1.0);\n"
    "}\n";

static const char* SKY_FRAG_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "in float v_top_t;\n"
    "uniform vec3 u_stop0;\n"
    "uniform vec3 u_stop1;\n"
    "uniform vec3 u_stop2;\n"
    "uniform vec3 u_stop3;\n"
    "uniform float u_fade;\n"
    "uniform int u_preview_clip;\n"
    "uniform vec2 u_viewport_px;\n"
    "uniform float u_skew_px;\n"
    "uniform float u_inset_px;\n"
    "out vec4 o_color;\n"
    GLSL_COMMON_HELPERS
    "void main() {\n"
    "    float t = clamp(v_top_t, 0.0, 1.0);\n"
    "    vec3 col;\n"
    "    if (t <= 0.30) col = mix(u_stop0, u_stop1, t / 0.30);\n"
    "    else if (t <= 0.38) col = mix(u_stop1, u_stop2, (t - 0.30) / 0.08);\n"
    "    else if (t <= 0.75) col = mix(u_stop2, u_stop3, (t - 0.38) / 0.37);\n"
    "    else col = u_stop3;\n"
    "    float clip = (u_preview_clip == 1) ? preview_mask(u_viewport_px, u_skew_px, u_inset_px) : 1.0;\n"
    "    o_color = vec4(col * (u_fade * clip), clip);\n"
    "}\n";

static const char* CRYSTAL_VERT_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec3 a_norm;\n"
    "layout(location = 2) in vec3 a_color;\n"
    "layout(location = 3) in vec4 a_m0;\n"
    "layout(location = 4) in vec4 a_m1;\n"
    "layout(location = 5) in vec4 a_m2;\n"
    "layout(location = 6) in vec4 a_m3;\n"
    "uniform mat4 u_view;\n"
    "uniform mat4 u_proj;\n"
    "out vec3 v_world_pos;\n"
    "out float v_fog_depth;\n"
    "flat out vec3 v_normal;\n"
    "flat out vec3 v_color;\n"
    "void main() {\n"
    "    mat4 model = mat4(a_m0, a_m1, a_m2, a_m3);\n"
    "    vec4 wp = model * vec4(a_pos, 1.0);\n"
    "    v_world_pos = wp.xyz;\n"
    "    vec3 c0 = a_m0.xyz;\n"
    "    vec3 c1 = a_m1.xyz;\n"
    "    vec3 c2 = a_m2.xyz;\n"
    "    vec3 nw = c0 * (a_norm.x / max(dot(c0, c0), 1e-8))\n"
    "            + c1 * (a_norm.y / max(dot(c1, c1), 1e-8))\n"
    "            + c2 * (a_norm.z / max(dot(c2, c2), 1e-8));\n"
    "    v_normal = normalize(nw);\n"
    "    v_color = a_color;\n"
    "    vec4 vp = u_view * wp;\n"
    "    v_fog_depth = -vp.z;\n"
    "    gl_Position = u_proj * vp;\n"
    "}\n";

static const char* CRYSTAL_FRAG_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "in vec3 v_world_pos;\n"
    "in float v_fog_depth;\n"
    "flat in vec3 v_normal;\n"
    "flat in vec3 v_color;\n"
    "uniform vec3 u_cam_pos;\n"
    "uniform vec3 u_hemi_sky;\n"
    "uniform vec3 u_hemi_ground;\n"
    "uniform vec3 u_dir_col;\n"
    "uniform vec3 u_dir_dir;\n"
    "uniform vec3 u_pt_pos;\n"
    "uniform vec3 u_pt_col;\n"
    "uniform vec3 u_fog_col;\n"
    "uniform float u_fade;\n"
    "uniform int u_preview_clip;\n"
    "uniform vec2 u_viewport_px;\n"
    "uniform float u_skew_px;\n"
    "uniform float u_inset_px;\n"
    "out vec4 o_color;\n"
    GLSL_COMMON_HELPERS
    "const float RECIPROCAL_PI = 0.3183098861837907;\n"
    "const vec3 SPEC_COLOR = vec3(0.09084171);\n" // #555555 in linear sRGB
    "const float SHININESS = 60.0;\n"
    "vec3 blinn_phong_spec(vec3 L, vec3 V, vec3 N) {\n"
    "    vec3 H = normalize(L + V);\n"
    "    float dotNH = clamp(dot(N, H), 0.0, 1.0);\n"
    "    float dotVH = clamp(dot(V, H), 0.0, 1.0);\n"
    "    float fresnel = exp2((-5.55473 * dotVH - 6.98316) * dotVH);\n"
    "    vec3 F = SPEC_COLOR * (1.0 - fresnel) + vec3(fresnel);\n"
    "    float D = RECIPROCAL_PI * (SHININESS * 0.5 + 1.0) * pow(dotNH, SHININESS);\n"
    "    return F * (0.25 * D);\n"
    "}\n"
    "void main() {\n"
    "    vec3 N = normalize(v_normal);\n"
    "    vec3 V = normalize(u_cam_pos - v_world_pos);\n"
    "    vec3 lambert = RECIPROCAL_PI * v_color;\n"
    "    vec3 hemi_irr = mix(u_hemi_ground, u_hemi_sky, 0.5 * N.y + 0.5);\n"
    "    vec3 lit = hemi_irr * lambert;\n"
    "    float d_nl = clamp(dot(N, u_dir_dir), 0.0, 1.0);\n"
    "    if (d_nl > 0.0) {\n"
    "        vec3 dir_irr = d_nl * u_dir_col;\n"
    "        lit += dir_irr * (lambert + blinn_phong_spec(u_dir_dir, V, N));\n"
    "    }\n"
    "    vec3 lvec = u_pt_pos - v_world_pos;\n"
    "    float dist = length(lvec);\n"
    "    if (dist < 16.0) {\n"
    "        vec3 pt_dir = lvec / max(dist, 1e-6);\n"
    "        float p_nl = clamp(dot(N, pt_dir), 0.0, 1.0);\n"
    "        if (p_nl > 0.0) {\n"
    "            float att = 1.0 / max(pow(dist, 1.5), 0.01);\n"
    "            float r = dist / 16.0;\n"
    "            float r2 = r * r;\n"
    "            float fall = clamp(1.0 - r2 * r2, 0.0, 1.0);\n"
    "            att *= fall * fall;\n"
    "            vec3 pt_irr = (p_nl * att) * u_pt_col;\n"
    "            lit += pt_irr * (lambert + blinn_phong_spec(pt_dir, V, N));\n"
    "        }\n"
    "    }\n"
    "    vec3 srgb = linear_to_srgb(lit);\n"
    "    float fog = smoothstep(9.0, 30.0, v_fog_depth);\n"
    "    srgb = mix(srgb, u_fog_col, fog);\n"
    "    float clip = (u_preview_clip == 1) ? preview_mask(u_viewport_px, u_skew_px, u_inset_px) : 1.0;\n"
    "    o_color = vec4(srgb * (u_fade * clip), clip);\n"
    "}\n";

static const char* STARS_VERT_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "layout(location = 0) in vec3 a_pos;\n"
    "uniform mat4 u_view;\n"
    "uniform mat4 u_proj;\n"
    "uniform float u_rot_z;\n"
    "uniform vec2 u_viewport_px;\n"
    "void main() {\n"
    "    float c = cos(u_rot_z), s = sin(u_rot_z);\n"
    "    vec3 p = vec3(a_pos.x * c - a_pos.y * s, a_pos.x * s + a_pos.y * c, a_pos.z);\n"
    "    vec4 vp = u_view * vec4(p, 1.0);\n"
    "    gl_PointSize = max(1.0, 0.08 * (0.5 * u_viewport_px.y) / max(-vp.z, 0.1));\n"
    "    gl_Position = u_proj * vp;\n"
    "}\n";

static const char* STARS_FRAG_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "uniform vec3 u_color;\n"
    "uniform float u_fade;\n"
    "uniform int u_preview_clip;\n"
    "uniform vec2 u_viewport_px;\n"
    "uniform float u_skew_px;\n"
    "uniform float u_inset_px;\n"
    "out vec4 o_color;\n"
    GLSL_COMMON_HELPERS
    "void main() {\n"
    "    float clip = (u_preview_clip == 1) ? preview_mask(u_viewport_px, u_skew_px, u_inset_px) : 1.0;\n"
    "    float a = 0.6 * u_fade * clip;\n"
    "    o_color = vec4(u_color * a, a);\n"
    "}\n";

static const char* FIELD_VERT_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "layout(location = 0) in vec2 a_xz;\n"
    "uniform mat4 u_view;\n"
    "uniform mat4 u_proj;\n"
    "uniform float u_time;\n"
    "uniform float u_pulse;\n"
    "uniform float u_size;\n"
    "uniform vec2 u_pointer;\n"
    "out float v_height;\n"
    "out float v_distance;\n"
    "void main() {\n"
    "    vec3 p = vec3(a_xz.x, 0.0, a_xz.y);\n"
    "    float h = sin(p.x * 0.32 + u_time * 0.55) * 0.55\n"
    "            + sin(p.z * 0.22 - u_time * 0.40) * 0.75\n"
    "            + sin((p.x + p.z) * 0.13 + u_time * 0.25) * 0.5;\n"
    "    float d = distance(p.xz, u_pointer);\n"
    "    h += u_pulse * sin(d * 1.5 - u_time * 3.5) * exp(-d * 0.22) * 1.3;\n"
    "    p.y = h;\n"
    "    v_height = h;\n"
    "    vec4 view = u_view * vec4(p, 1.0);\n"
    "    v_distance = -view.z;\n"
    "    gl_PointSize = u_size * 34.0 / max(v_distance, 0.1);\n"
    "    gl_Position = u_proj * view;\n"
    "}\n";

static const char* FIELD_FRAG_SRC =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "in float v_height;\n"
    "in float v_distance;\n"
    "uniform vec3 u_low_lin;\n"
    "uniform vec3 u_high_lin;\n"
    "uniform float u_fade;\n"
    "uniform int u_preview_clip;\n"
    "uniform vec2 u_viewport_px;\n"
    "uniform float u_skew_px;\n"
    "uniform float u_inset_px;\n"
    "out vec4 o_color;\n"
    GLSL_COMMON_HELPERS
    "void main() {\n"
    "    vec2 c = gl_PointCoord - 0.5;\n"
    "    float r = dot(c, c);\n"
    "    float far = smoothstep(6.0, 44.0, v_distance);\n"
    "    vec3 lin = mix(u_low_lin, u_high_lin, smoothstep(-1.4, 1.9, v_height))\n"
    "             * (0.55 + 0.45 * smoothstep(-1.0, 2.0, v_height));\n"
    "    vec3 srgb = linear_to_srgb(lin) * u_fade;\n"
    "    float glow = smoothstep(0.25, 0.0, r);\n"
    "    float clip = (u_preview_clip == 1) ? preview_mask(u_viewport_px, u_skew_px, u_inset_px) : 1.0;\n"
    "    o_color = vec4(srgb, glow * glow * (1.0 - far) * clip);\n"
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
        fprintf(stderr, "omarchy-ambient-gl: shader compile error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link_program(const char* vs_src, const char* fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDetachShader(p, vs);
    glDetachShader(p, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "omarchy-ambient-gl: program link error: %s\n", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

static TypedUniform query_typed_uniform(GLuint prog, const char* name, GLenum default_type) {
    TypedUniform tu;
    tu.loc = glGetUniformLocation(prog, name);
    tu.type = default_type;
    if (tu.loc < 0) return tu;

    GLint active_cnt = 0;
    glGetProgramiv(prog, GL_ACTIVE_UNIFORMS, &active_cnt);
    size_t want_len = strlen(name);
    for (GLint i = 0; i < active_cnt; i++) {
        char uname[128];
        GLsizei ulen = 0;
        GLint usize = 0;
        GLenum utype = 0;
        glGetActiveUniform(prog, (GLuint)i, sizeof(uname), &ulen, &usize, &utype, uname);
        if (ulen <= 0) continue;
        // Strip optional "[0]" array suffix reported by drivers
        if ((size_t)ulen > 3 && strcmp(uname + ulen - 3, "[0]") == 0) {
            ulen -= 3;
            uname[ulen] = '\0';
        }
        if ((size_t)ulen == want_len && memcmp(uname, name, want_len) == 0) {
            tu.type = utype;
            break;
        }
    }
    return tu;
}

static void cache_custom_shader_uniforms(GLuint prog, CustomShaderUniforms* u) {
    memset(u, 0, sizeof(*u));
    u->u_fade    = glGetUniformLocation(prog, "om_priv_fade");
    u->u_preview = glGetUniformLocation(prog, "om_priv_preview_clip");
    u->u_vp      = glGetUniformLocation(prog, "om_priv_viewport_px");
    u->u_skew    = glGetUniformLocation(prog, "om_priv_skew_px");
    u->u_inset   = glGetUniformLocation(prog, "om_priv_inset_px");

    u->iResolution = query_typed_uniform(prog, "iResolution", GL_FLOAT_VEC3);
    u->iTime       = query_typed_uniform(prog, "iTime",       GL_FLOAT);
    u->iTimeDelta  = query_typed_uniform(prog, "iTimeDelta",  GL_FLOAT);
    u->iFrame      = query_typed_uniform(prog, "iFrame",      GL_INT);
    u->iMouse      = query_typed_uniform(prog, "iMouse",      GL_FLOAT_VEC4);
    u->iDate       = query_typed_uniform(prog, "iDate",       GL_FLOAT_VEC4);

    u->u_resolution      = query_typed_uniform(prog, "u_resolution", GL_FLOAT_VEC2);
    u->u_time            = query_typed_uniform(prog, "u_time",       GL_FLOAT);
    u->u_mouse           = query_typed_uniform(prog, "u_mouse",      GL_FLOAT_VEC2);
    u->legacy_resolution = query_typed_uniform(prog, "resolution",   GL_FLOAT_VEC2);
    u->legacy_time       = query_typed_uniform(prog, "time",         GL_FLOAT);
    u->legacy_mouse      = query_typed_uniform(prog, "mouse",        GL_FLOAT_VEC2);

    u->u_theme_bg      = glGetUniformLocation(prog, "u_theme_bg");
    u->u_theme_fg      = glGetUniformLocation(prog, "u_theme_fg");
    u->u_theme_accent  = glGetUniformLocation(prog, "u_theme_accent");
    u->u_theme_palette = glGetUniformLocation(prog, "u_theme_palette");
    if (u->u_theme_palette < 0) {
        u->u_theme_palette = glGetUniformLocation(prog, "u_theme_palette[0]");
    }
}

static void upload_typed_float(const TypedUniform* tu, float v) {
    if (tu->loc < 0) return;
    if (tu->type == GL_FLOAT) glUniform1f(tu->loc, v);
    else if (tu->type == GL_INT) glUniform1i(tu->loc, (GLint)v);
}

static void upload_typed_int(const TypedUniform* tu, int v) {
    if (tu->loc < 0) return;
    if (tu->type == GL_INT) glUniform1i(tu->loc, (GLint)v);
    else if (tu->type == GL_UNSIGNED_INT) glUniform1ui(tu->loc, (GLuint)v);
    else if (tu->type == GL_FLOAT) glUniform1f(tu->loc, (float)v);
}

static void upload_typed_vec3_or_vec2(const TypedUniform* tu, float x, float y, float z) {
    if (tu->loc < 0) return;
    if (tu->type == GL_FLOAT_VEC3) glUniform3f(tu->loc, x, y, z);
    else if (tu->type == GL_FLOAT_VEC2) glUniform2f(tu->loc, x, y);
    else if (tu->type == GL_FLOAT_VEC4) glUniform4f(tu->loc, x, y, z, 1.0f);
}

static void upload_typed_vec4_or_vec2(const TypedUniform* tu, float x, float y, float z, float w) {
    if (tu->loc < 0) return;
    if (tu->type == GL_FLOAT_VEC4) glUniform4f(tu->loc, x, y, z, w);
    else if (tu->type == GL_FLOAT_VEC2) glUniform2f(tu->loc, x, y);
    else if (tu->type == GL_FLOAT_VEC3) glUniform3f(tu->loc, x, y, z);
}

static bool reload_custom_shader_program(App* app) {
    if (app->scene_kind != SCENE_CUSTOM_SHADER || !app->shader_path[0]) return false;
    char* glsl = NULL;
    int entry = SHADER_ENTRY_NONE;
    char err[256];
    if (!load_and_preprocess_custom_shader(app->shader_path, &glsl, &entry, err, sizeof(err))) {
        fprintf(stderr, "omarchy-ambient-gl%s%s%s: hot-reload skipped (%s): %s\n",
                app->shader_name[0] ? " [" : "",
                app->shader_name[0] ? app->shader_name : "",
                app->shader_name[0] ? "]" : "",
                app->shader_path, err);
        return false;
    }
    GLuint new_prog = link_program(CUSTOM_VERT_SRC, glsl);
    free(glsl);
    glReleaseShaderCompiler();
#ifdef __GLIBC__
    malloc_trim(0);
#endif
    if (!new_prog) {
        return false;
    }
    if (app->prog_custom) {
        glDeleteProgram(app->prog_custom);
    }
    app->prog_custom = new_prog;
    app->shader_entry_kind = entry;
    cache_custom_shader_uniforms(app->prog_custom, &app->custom_u);
    return true;
}

static bool init_egl_and_gl(App* app) {
    app->egl_dpy = eglGetDisplay((EGLNativeDisplayType)app->display);
    if (app->egl_dpy == EGL_NO_DISPLAY) {
        fprintf(stderr, "omarchy-ambient-gl: eglGetDisplay failed\n");
        return false;
    }
    EGLint major = 0, minor = 0;
    if (!eglInitialize(app->egl_dpy, &major, &minor)) {
        fprintf(stderr, "omarchy-ambient-gl: eglInitialize failed\n");
        return false;
    }
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "omarchy-ambient-gl: eglBindAPI(GLES) failed\n");
        return false;
    }

    EGLint alpha_req = preferred_egl_alpha_size(app->is_preview);
    EGLint depth_req = (app->scene_kind == SCENE_CRYSTAL_DRIFT) ? 24 : 0;
    EGLint cfg_attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, alpha_req,
        EGL_DEPTH_SIZE, depth_req,
        EGL_STENCIL_SIZE, 0,
        EGL_NONE
    };
    EGLConfig cfgs[64];
    EGLint num_cfg = 0;
    if (!eglChooseConfig(app->egl_dpy, cfg_attrs, cfgs, 64, &num_cfg) || num_cfg < 1) {
        if (depth_req == 24) {
            cfg_attrs[13] = 16;
            eglChooseConfig(app->egl_dpy, cfg_attrs, cfgs, 64, &num_cfg);
        }
        if (num_cfg < 1 && !app->is_preview) {
            cfg_attrs[11] = 8;
            eglChooseConfig(app->egl_dpy, cfg_attrs, cfgs, 64, &num_cfg);
        }
        if (num_cfg < 1) {
            fprintf(stderr, "omarchy-ambient-gl: no matching EGL ES3 config\n");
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
        fprintf(stderr, "omarchy-ambient-gl: no matching EGL ES3 alpha config\n");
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
        fprintf(stderr, "omarchy-ambient-gl: eglCreateContext(ES 3.0) failed\n");
        return false;
    }

    app->egl_win = wl_egl_window_create(app->surface, app->buf_w, app->buf_h);
    if (!app->egl_win) {
        fprintf(stderr, "omarchy-ambient-gl: wl_egl_window_create failed\n");
        return false;
    }
    app->egl_surf = eglCreateWindowSurface(app->egl_dpy, app->egl_cfg,
                                           (EGLNativeWindowType)app->egl_win, NULL);
    if (app->egl_surf == EGL_NO_SURFACE) {
        fprintf(stderr, "omarchy-ambient-gl: eglCreateWindowSurface failed\n");
        return false;
    }
    if (!eglMakeCurrent(app->egl_dpy, app->egl_surf, app->egl_surf, app->egl_ctx)) {
        fprintf(stderr, "omarchy-ambient-gl: eglMakeCurrent failed\n");
        return false;
    }
    eglSwapInterval(app->egl_dpy, 0);

    glGenVertexArrays(1, &app->vao_empty);
    if (app->scene_kind != SCENE_CUSTOM_SHADER) {
        app->prog_sky = link_program(SKY_VERT_SRC, SKY_FRAG_SRC);
        if (!app->prog_sky) return false;
        app->u_sky_stop0   = glGetUniformLocation(app->prog_sky, "u_stop0");
        app->u_sky_stop1   = glGetUniformLocation(app->prog_sky, "u_stop1");
        app->u_sky_stop2   = glGetUniformLocation(app->prog_sky, "u_stop2");
        app->u_sky_stop3   = glGetUniformLocation(app->prog_sky, "u_stop3");
        app->u_sky_fade    = glGetUniformLocation(app->prog_sky, "u_fade");
        app->u_sky_preview = glGetUniformLocation(app->prog_sky, "u_preview_clip");
        app->u_sky_vp      = glGetUniformLocation(app->prog_sky, "u_viewport_px");
        app->u_sky_skew    = glGetUniformLocation(app->prog_sky, "u_skew_px");
        app->u_sky_inset   = glGetUniformLocation(app->prog_sky, "u_inset_px");
    }

    if (app->scene_kind == SCENE_CRYSTAL_DRIFT) {
        app->prog_crystal = link_program(CRYSTAL_VERT_SRC, CRYSTAL_FRAG_SRC);
        app->prog_stars = link_program(STARS_VERT_SRC, STARS_FRAG_SRC);
        if (!app->prog_crystal || !app->prog_stars) return false;

        app->u_cr_view        = glGetUniformLocation(app->prog_crystal, "u_view");
        app->u_cr_proj        = glGetUniformLocation(app->prog_crystal, "u_proj");
        app->u_cr_cam_pos     = glGetUniformLocation(app->prog_crystal, "u_cam_pos");
        app->u_cr_hemi_sky    = glGetUniformLocation(app->prog_crystal, "u_hemi_sky");
        app->u_cr_hemi_ground = glGetUniformLocation(app->prog_crystal, "u_hemi_ground");
        app->u_cr_dir_col     = glGetUniformLocation(app->prog_crystal, "u_dir_col");
        app->u_cr_dir_dir     = glGetUniformLocation(app->prog_crystal, "u_dir_dir");
        app->u_cr_pt_pos      = glGetUniformLocation(app->prog_crystal, "u_pt_pos");
        app->u_cr_pt_col      = glGetUniformLocation(app->prog_crystal, "u_pt_col");
        app->u_cr_fog_col     = glGetUniformLocation(app->prog_crystal, "u_fog_col");
        app->u_cr_fade        = glGetUniformLocation(app->prog_crystal, "u_fade");
        app->u_cr_preview     = glGetUniformLocation(app->prog_crystal, "u_preview_clip");
        app->u_cr_vp          = glGetUniformLocation(app->prog_crystal, "u_viewport_px");
        app->u_cr_skew        = glGetUniformLocation(app->prog_crystal, "u_skew_px");
        app->u_cr_inset       = glGetUniformLocation(app->prog_crystal, "u_inset_px");

        app->u_st_view    = glGetUniformLocation(app->prog_stars, "u_view");
        app->u_st_proj    = glGetUniformLocation(app->prog_stars, "u_proj");
        app->u_st_rot_z   = glGetUniformLocation(app->prog_stars, "u_rot_z");
        app->u_st_color   = glGetUniformLocation(app->prog_stars, "u_color");
        app->u_st_fade    = glGetUniformLocation(app->prog_stars, "u_fade");
        app->u_st_preview = glGetUniformLocation(app->prog_stars, "u_preview_clip");
        app->u_st_vp      = glGetUniformLocation(app->prog_stars, "u_viewport_px");
        app->u_st_skew    = glGetUniformLocation(app->prog_stars, "u_skew_px");
        app->u_st_inset   = glGetUniformLocation(app->prog_stars, "u_inset_px");

        float octa_verts[CRYSTAL_VERTS * 6];
        build_octahedron_vertices(octa_verts);

        glGenVertexArrays(1, &app->vao_crystal);
        glGenBuffers(1, &app->vbo_octa);
        glGenBuffers(1, &app->vbo_inst_color);
        glGenBuffers(1, &app->vbo_inst_mat);

        glBindVertexArray(app->vao_crystal);

        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_octa);
        glBufferData(GL_ARRAY_BUFFER, sizeof(octa_verts), octa_verts, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));

        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_inst_color);
        glBufferData(GL_ARRAY_BUFFER, sizeof(app->crystal_colors), app->crystal_colors, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
        glVertexAttribDivisor(2, 1);

        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_inst_mat);
        glBufferData(GL_ARRAY_BUFFER, sizeof(app->crystal_matrices), app->crystal_matrices, GL_DYNAMIC_DRAW);
        for (GLuint col = 0; col < 4; col++) {
            GLuint loc = 3 + col;
            glEnableVertexAttribArray(loc);
            glVertexAttribPointer(loc, 4, GL_FLOAT, GL_FALSE, 16 * sizeof(float),
                                  (void*)((size_t)col * 4 * sizeof(float)));
            glVertexAttribDivisor(loc, 1);
        }

        glGenVertexArrays(1, &app->vao_stars);
        glGenBuffers(1, &app->vbo_stars);
        glBindVertexArray(app->vao_stars);
        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_stars);
        glBufferData(GL_ARRAY_BUFFER, sizeof(app->star_positions), app->star_positions, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
        glBindVertexArray(0);
    } else if (app->scene_kind == SCENE_SIGNAL_FIELD) {
        app->prog_field = link_program(FIELD_VERT_SRC, FIELD_FRAG_SRC);
        if (!app->prog_field) return false;

        app->u_sf_view     = glGetUniformLocation(app->prog_field, "u_view");
        app->u_sf_proj     = glGetUniformLocation(app->prog_field, "u_proj");
        app->u_sf_time     = glGetUniformLocation(app->prog_field, "u_time");
        app->u_sf_pulse    = glGetUniformLocation(app->prog_field, "u_pulse");
        app->u_sf_size     = glGetUniformLocation(app->prog_field, "u_size");
        app->u_sf_pointer  = glGetUniformLocation(app->prog_field, "u_pointer");
        app->u_sf_low_lin  = glGetUniformLocation(app->prog_field, "u_low_lin");
        app->u_sf_high_lin = glGetUniformLocation(app->prog_field, "u_high_lin");
        app->u_sf_fade     = glGetUniformLocation(app->prog_field, "u_fade");
        app->u_sf_preview  = glGetUniformLocation(app->prog_field, "u_preview_clip");
        app->u_sf_vp       = glGetUniformLocation(app->prog_field, "u_viewport_px");
        app->u_sf_skew     = glGetUniformLocation(app->prog_field, "u_skew_px");
        app->u_sf_inset    = glGetUniformLocation(app->prog_field, "u_inset_px");

        float* grid_hi = (float*)malloc((size_t)SIGNAL_POINTS_HI * 2 * sizeof(float));
        float* grid_lo = (float*)malloc((size_t)SIGNAL_POINTS_LO * 2 * sizeof(float));
        if (!grid_hi || !grid_lo) {
            free(grid_hi);
            free(grid_lo);
            return false;
        }
        build_signal_grid(grid_hi, SIGNAL_COLS_HI, SIGNAL_ROWS_HI);
        build_signal_grid(grid_lo, SIGNAL_COLS_LO, SIGNAL_ROWS_LO);

        glGenVertexArrays(1, &app->vao_field_hi);
        glGenBuffers(1, &app->vbo_field_hi);
        glBindVertexArray(app->vao_field_hi);
        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_field_hi);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)SIGNAL_POINTS_HI * 2 * sizeof(float)),
                     grid_hi, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);

        glGenVertexArrays(1, &app->vao_field_lo);
        glGenBuffers(1, &app->vbo_field_lo);
        glBindVertexArray(app->vao_field_lo);
        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_field_lo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)SIGNAL_POINTS_LO * 2 * sizeof(float)),
                     grid_lo, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);

        glBindVertexArray(0);
        free(grid_hi);
        free(grid_lo);
    } else if (app->scene_kind == SCENE_CUSTOM_SHADER) {
        if (!app->custom_glsl_src) {
            char err[256];
            if (!load_and_preprocess_custom_shader(app->shader_path, &app->custom_glsl_src,
                                                   &app->shader_entry_kind, err, sizeof(err))) {
                fprintf(stderr, "omarchy-ambient-gl%s%s%s: %s: %s\n",
                        app->shader_name[0] ? " [" : "",
                        app->shader_name[0] ? app->shader_name : "",
                        app->shader_name[0] ? "]" : "",
                        app->shader_path, err);
                return false;
            }
        }
        app->prog_custom = link_program(CUSTOM_VERT_SRC, app->custom_glsl_src);
        free(app->custom_glsl_src);
        app->custom_glsl_src = NULL;
        if (!app->prog_custom) return false;
        cache_custom_shader_uniforms(app->prog_custom, &app->custom_u);
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

// ------------------------------------------------------------------ Rendering

static void render_frame(App* app, double now) {
    if (app->buf_w <= 0 || app->buf_h <= 0) return;

    const char* active_out = app->output_name[0]
        ? app->output_name
        : (app->chosen_output_idx >= 0 ? app->outputs[app->chosen_output_idx].name : "");
    if (!app->is_preview && om_drm_output_is_dpms_off(active_out)) {
        app->need_redraw = false;
        return;
    }

    float fade = 1.0f;
    if (app->fading_in && app->fade_in_ms > 0) {
        if (app->fade_start_time <= 0.0) app->fade_start_time = now;
        double elapsed_ms = (now - app->fade_start_time) * 1000.0;
        if (elapsed_ms >= (double)app->fade_in_ms) {
            app->fading_in = false;
            update_opaque_region(app, !app->is_preview);
        } else {
            fade = fade_smoothstep(elapsed_ms, app->fade_in_ms);
        }
    }

    float aspect = (app->logical_w > 0 && app->logical_h > 0)
                 ? ((float)app->logical_w / (float)app->logical_h)
                 : ((float)app->buf_w / (float)app->buf_h);
    float scale_f = app->logical_w > 0 ? (float)app->buf_w / (float)app->logical_w : 1.0f;
    float skew_px = (float)app->preview_skew * scale_f;
    float inset_px = 2.0f * scale_f;

    glViewport(0, 0, app->buf_w, app->buf_h);

    if (app->scene_kind == SCENE_CRYSTAL_DRIFT) {
        const GlThemeColors* tc = &app->theme;
        glDepthMask(GL_TRUE);
        if (app->is_preview) {
            glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glUseProgram(app->prog_sky);
            glUniform3f(app->u_sky_stop0, tc->bg_srgb.r, tc->bg_srgb.g, tc->bg_srgb.b);
            glUniform3f(app->u_sky_stop1, tc->bg_srgb.r, tc->bg_srgb.g, tc->bg_srgb.b);
            glUniform3f(app->u_sky_stop2, tc->bg_srgb.r, tc->bg_srgb.g, tc->bg_srgb.b);
            glUniform3f(app->u_sky_stop3, tc->bg_srgb.r, tc->bg_srgb.g, tc->bg_srgb.b);
            glUniform1f(app->u_sky_fade, fade);
            glUniform1i(app->u_sky_preview, 1);
            glUniform2f(app->u_sky_vp, (float)app->buf_w, (float)app->buf_h);
            glUniform1f(app->u_sky_skew, skew_px);
            glUniform1f(app->u_sky_inset, inset_px);
            glBindVertexArray(app->vao_empty);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        } else {
            glClearColor(tc->bg_srgb.r * fade, tc->bg_srgb.g * fade, tc->bg_srgb.b * fade, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }

        Vec3 cam_pos = { app->aim_x * 1.8f, app->aim_y * 1.1f, 12.0f };
        Vec3 look_at = { 0.0f, 0.0f, -4.0f };
        float view_mat[16], proj_mat[16];
        mat4_look_at(view_mat, cam_pos, look_at, (Vec3){ 0.0f, 1.0f, 0.0f });
        mat4_perspective(proj_mat, 55.0f, aspect, 0.1f, 80.0f);

        Vec3 dir_l = vec3_normalize((Vec3){ 5.0f, 8.0f, 10.0f });

        // Upload dynamic crystal matrices & draw 90 instanced flat-shaded octahedra
        glBindBuffer(GL_ARRAY_BUFFER, app->vbo_inst_mat);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(app->crystal_matrices), app->crystal_matrices);
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        if (app->is_preview) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            glDisable(GL_BLEND);
        }

        glUseProgram(app->prog_crystal);
        glUniformMatrix4fv(app->u_cr_view, 1, GL_FALSE, view_mat);
        glUniformMatrix4fv(app->u_cr_proj, 1, GL_FALSE, proj_mat);
        glUniform3f(app->u_cr_cam_pos, cam_pos.x, cam_pos.y, cam_pos.z);
        glUniform3f(app->u_cr_hemi_sky,
                    tc->hemi_sky_lin.r * 1.1f, tc->hemi_sky_lin.g * 1.1f, tc->hemi_sky_lin.b * 1.1f);
        glUniform3f(app->u_cr_hemi_ground,
                    tc->hemi_ground_lin.r * 1.1f, tc->hemi_ground_lin.g * 1.1f, tc->hemi_ground_lin.b * 1.1f);
        glUniform3f(app->u_cr_dir_col, 1.4f, 1.4f, 1.4f);
        glUniform3f(app->u_cr_dir_dir, dir_l.x, dir_l.y, dir_l.z);
        glUniform3f(app->u_cr_pt_pos, app->aim_x * 10.0f, app->aim_y * 6.0f, 3.0f);
        glUniform3f(app->u_cr_pt_col,
                    tc->point_lin.r * 60.0f, tc->point_lin.g * 60.0f, tc->point_lin.b * 60.0f);
        glUniform3f(app->u_cr_fog_col, tc->bg_srgb.r, tc->bg_srgb.g, tc->bg_srgb.b);
        glUniform1f(app->u_cr_fade, fade);
        glUniform1i(app->u_cr_preview, app->is_preview ? 1 : 0);
        glUniform2f(app->u_cr_vp, (float)app->buf_w, (float)app->buf_h);
        glUniform1f(app->u_cr_skew, skew_px);
        glUniform1f(app->u_cr_inset, inset_px);

        glBindVertexArray(app->vao_crystal);
        glDrawArraysInstanced(GL_TRIANGLES, 0, CRYSTAL_VERTS, CRYSTAL_COUNT);

        // 600 background stars (depth test on, depth write off, alpha 0.6, Z rotation now/400000)
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

        glUseProgram(app->prog_stars);
        glUniformMatrix4fv(app->u_st_view, 1, GL_FALSE, view_mat);
        glUniformMatrix4fv(app->u_st_proj, 1, GL_FALSE, proj_mat);
        glUniform1f(app->u_st_rot_z, (float)(app->anim_time / 400.0));
        glUniform3f(app->u_st_color, tc->star_srgb.r, tc->star_srgb.g, tc->star_srgb.b);
        glUniform1f(app->u_st_fade, fade);
        glUniform1i(app->u_st_preview, app->is_preview ? 1 : 0);
        glUniform2f(app->u_st_vp, (float)app->buf_w, (float)app->buf_h);
        glUniform1f(app->u_st_skew, skew_px);
        glUniform1f(app->u_st_inset, inset_px);

        glBindVertexArray(app->vao_stars);
        glDrawArrays(GL_POINTS, 0, STAR_COUNT);
        glDepthMask(GL_TRUE);
        glBindVertexArray(0);
    } else if (app->scene_kind == SCENE_SIGNAL_FIELD) {
        const GlThemeColors* tc = &app->theme;
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);

        if (app->is_preview) {
            glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            glDisable(GL_BLEND);
        }

        // Fullscreen 4-stop vertical sky gradient quad (GL_BLEND disabled, depth off)
        glUseProgram(app->prog_sky);
        glUniform3f(app->u_sky_stop0, tc->sky_stop0_srgb.r, tc->sky_stop0_srgb.g, tc->sky_stop0_srgb.b);
        glUniform3f(app->u_sky_stop1, tc->sky_stop1_srgb.r, tc->sky_stop1_srgb.g, tc->sky_stop1_srgb.b);
        glUniform3f(app->u_sky_stop2, tc->sky_stop2_srgb.r, tc->sky_stop2_srgb.g, tc->sky_stop2_srgb.b);
        glUniform3f(app->u_sky_stop3, tc->sky_stop3_srgb.r, tc->sky_stop3_srgb.g, tc->sky_stop3_srgb.b);
        glUniform1f(app->u_sky_fade, fade);
        glUniform1i(app->u_sky_preview, app->is_preview ? 1 : 0);
        glUniform2f(app->u_sky_vp, (float)app->buf_w, (float)app->buf_h);
        glUniform1f(app->u_sky_skew, skew_px);
        glUniform1f(app->u_sky_inset, inset_px);
        glBindVertexArray(app->vao_empty);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // Additive wave field points
        float t = (float)app->anim_time;
        Vec3 cam_pos = {
            sinf(t * 0.05f) * 2.0f + app->lean_x * 1.5f,
            5.2f + app->lean_y * 0.8f,
            11.0f,
        };
        Vec3 look_at = { 0.0f, -0.5f, -10.0f };
        float view_mat[16], proj_mat[16];
        mat4_look_at(view_mat, cam_pos, look_at, (Vec3){ 0.0f, 1.0f, 0.0f });
        mat4_perspective(proj_mat, 50.0f, aspect, 0.1f, 100.0f);

        bool bat_throttle = app->on_battery && app->battery_mode != BAT_MODE_FULL;
        bool low_tier = bat_throttle || app->low_ram || app->gov.slow_gpu;
        int cols = SIGNAL_COLS_HI, rows = SIGNAL_ROWS_HI;
        float size_mult = 1.0f;
        signal_grid_tier(low_tier, &cols, &rows, &size_mult);
        int min_dim = app->buf_w < app->buf_h ? app->buf_w : app->buf_h;
        float pt_size = ((float)min_dim / 540.0f) * size_mult;

        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);

        glUseProgram(app->prog_field);
        glUniformMatrix4fv(app->u_sf_view, 1, GL_FALSE, view_mat);
        glUniformMatrix4fv(app->u_sf_proj, 1, GL_FALSE, proj_mat);
        glUniform1f(app->u_sf_time, t);
        glUniform1f(app->u_sf_pulse, app->pulse);
        glUniform1f(app->u_sf_size, pt_size);
        glUniform2f(app->u_sf_pointer, app->hit_xz[0], app->hit_xz[1]);
        glUniform3f(app->u_sf_low_lin, tc->low_lin.r, tc->low_lin.g, tc->low_lin.b);
        glUniform3f(app->u_sf_high_lin, tc->high_lin.r, tc->high_lin.g, tc->high_lin.b);
        glUniform1f(app->u_sf_fade, fade);
        glUniform1i(app->u_sf_preview, app->is_preview ? 1 : 0);
        glUniform2f(app->u_sf_vp, (float)app->buf_w, (float)app->buf_h);
        glUniform1f(app->u_sf_skew, skew_px);
        glUniform1f(app->u_sf_inset, inset_px);

        glBindVertexArray(low_tier ? app->vao_field_lo : app->vao_field_hi);
        glDrawArrays(GL_POINTS, 0, cols * rows);
        glBindVertexArray(0);
    } else if (app->scene_kind == SCENE_CUSTOM_SHADER && app->prog_custom) {
        const GlThemeColors* tc = &app->theme;
        const CustomShaderUniforms* u = &app->custom_u;

        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);

        glUseProgram(app->prog_custom);

        float fbw = (float)app->buf_w;
        float fbh = (float)app->buf_h;
        float t = (float)app->anim_time;
        float dt = (app->last_dt > 1e-5f) ? app->last_dt : (1.0f / 60.0f);

        if (u->u_fade >= 0)    glUniform1f(u->u_fade, fade);
        if (u->u_preview >= 0) glUniform1i(u->u_preview, app->is_preview ? 1 : 0);
        if (u->u_vp >= 0)      glUniform2f(u->u_vp, fbw, fbh);
        if (u->u_skew >= 0)    glUniform1f(u->u_skew, skew_px);
        if (u->u_inset >= 0)   glUniform1f(u->u_inset, inset_px);

        float mx = 0.0f, my = 0.0f, cz = 0.0f, cw = 0.0f;
        if (app->pointer_ever_moved && app->logical_w > 0 && app->logical_h > 0) {
            float sx_scale = fbw / (float)app->logical_w;
            float sy_scale = fbh / (float)app->logical_h;
            mx = om_clampf((float)app->pointer_last_x * sx_scale, 0.0f, fbw);
            my = om_clampf(fbh - (float)app->pointer_last_y * sy_scale, 0.0f, fbh);
            if (app->pointer_click_x > 0.0 || app->pointer_click_y > 0.0 || app->pointer_button_down) {
                float cx = om_clampf((float)app->pointer_click_x * sx_scale, 0.0f, fbw);
                float cy = om_clampf(fbh - (float)app->pointer_click_y * sy_scale, 0.0f, fbh);
                cz = app->pointer_button_down ? cx : -cx;
                cw = app->pointer_button_down ? cy : -cy;
            }
        }

        upload_typed_vec3_or_vec2(&u->iResolution, fbw, fbh, 1.0f);
        upload_typed_float(&u->iTime, t);
        upload_typed_float(&u->iTimeDelta, dt);
        upload_typed_int(&u->iFrame, app->frame_index);
        upload_typed_vec4_or_vec2(&u->iMouse, mx, my, cz, cw);

        if (u->iDate.loc >= 0) {
            struct timespec ts_real;
            if (clock_gettime(CLOCK_REALTIME, &ts_real) == 0) {
                struct tm tm_loc;
                if (localtime_r(&ts_real.tv_sec, &tm_loc) != NULL) {
                    float secs = (float)(tm_loc.tm_hour * 3600 + tm_loc.tm_min * 60 + tm_loc.tm_sec)
                               + (float)ts_real.tv_nsec * 1e-9f;
                    upload_typed_vec4_or_vec2(&u->iDate,
                                              (float)(tm_loc.tm_year + 1900),
                                              (float)tm_loc.tm_mon,
                                              (float)tm_loc.tm_mday,
                                              secs);
                }
            }
        }

        upload_typed_vec3_or_vec2(&u->u_resolution, fbw, fbh, 1.0f);
        upload_typed_float(&u->u_time, t);
        upload_typed_vec4_or_vec2(&u->u_mouse, mx, my, cz, cw);

        upload_typed_vec3_or_vec2(&u->legacy_resolution, fbw, fbh, 1.0f);
        upload_typed_float(&u->legacy_time, t);
        upload_typed_vec4_or_vec2(&u->legacy_mouse,
                                  fbw > 0.0f ? (mx / fbw) : 0.0f,
                                  fbh > 0.0f ? (my / fbh) : 0.0f,
                                  0.0f, 0.0f);

        if (u->u_theme_bg >= 0) {
            glUniform3f(u->u_theme_bg, tc->bg_srgb.r, tc->bg_srgb.g, tc->bg_srgb.b);
        }
        if (u->u_theme_fg >= 0) {
            glUniform3f(u->u_theme_fg, tc->fg_srgb.r, tc->fg_srgb.g, tc->fg_srgb.b);
        }
        if (u->u_theme_accent >= 0) {
            glUniform3f(u->u_theme_accent, tc->accent_srgb.r, tc->accent_srgb.g, tc->accent_srgb.b);
        }
        if (u->u_theme_palette >= 0) {
            float pal[16 * 3];
            for (int i = 0; i < 16; i++) {
                pal[i * 3 + 0] = tc->ansi_srgb[i].r;
                pal[i * 3 + 1] = tc->ansi_srgb[i].g;
                pal[i * 3 + 2] = tc->ansi_srgb[i].b;
            }
            glUniform3fv(u->u_theme_palette, 16, pal);
        }

        glBindVertexArray(app->vao_empty);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        app->frame_index++;
    }

    om_fps_hud_draw(&app->fps_hud, now_monotonic(), app->buf_w, app->buf_h, app->logical_w, app->is_preview);

    if (!app->frame_cb) {
        app->frame_cb = wl_surface_frame(app->surface);
        wl_callback_add_listener(app->frame_cb, &frame_listener, app);
        app->frame_pending = true;
    }

    eglSwapBuffers(app->egl_dpy, app->egl_surf);
    app->need_redraw = app->fading_in;
}

// ------------------------------------------------------------------ Headless --check Validation

static int run_headless_check(App* app) {
    if (app->scene_kind != SCENE_CRYSTAL_DRIFT &&
        app->scene_kind != SCENE_SIGNAL_FIELD &&
        app->scene_kind != SCENE_CUSTOM_SHADER) {
        fprintf(stderr, "omarchy-ambient-gl: unsupported scene (expected crystal-drift, signal-field, or --shader <path>)\n");
        return 2;
    }
    if (!is_valid_layer_name(app->layer_str)) {
        fprintf(stderr, "omarchy-ambient-gl: invalid --layer '%s'\n", app->layer_str);
        return 2;
    }

    int custom_entry = SHADER_ENTRY_NONE;
    if (app->scene_kind == SCENE_CUSTOM_SHADER) {
        char* preprocessed = NULL;
        char err[256];
        if (!load_and_preprocess_custom_shader(app->shader_path, &preprocessed, &custom_entry,
                                               err, sizeof(err))) {
            fprintf(stderr, "omarchy-ambient-gl: shader check failed (%s): %s\n",
                    app->shader_path[0] ? app->shader_path : "<missing>", err);
            return 1;
        }
        free(preprocessed);
        app->shader_entry_kind = custom_entry;
    }

    load_gl_theme_colors(&app->theme);
    if (!isfinite(app->theme.bg_srgb.r) || !isfinite(app->theme.bg_srgb.g) || !isfinite(app->theme.bg_srgb.b) ||
        !isfinite(app->theme.fg_srgb.r) || !isfinite(app->theme.accent_srgb.r)) {
        fprintf(stderr, "omarchy-ambient-gl: invalid theme colors\n");
        return 1;
    }

    app->logical_w = 1920;
    app->logical_h = 1080;
    int bw_ac = 0, bh_ac = 0, bw_bat = 0, bh_bat = 0;
    compute_render_buffer_size(3840, 2160, 240, 2, true, true, false, false, false, false, &bw_ac, &bh_ac);
    compute_render_buffer_size(3840, 2160, 240, 2, true, true, false, true, false, false, &bw_bat, &bh_bat);
    if ((int64_t)bw_ac * (int64_t)bh_ac > PIXELS_1440P + 4096 ||
        (int64_t)bw_bat * (int64_t)bh_bat > PIXELS_1080P + 4096) {
        fprintf(stderr, "omarchy-ambient-gl: viewport render-scale invariant failed\n");
        return 1;
    }

    init_scene_simulation(app, 0x12345678u);
    app->start_time = 10.0;
    app->last_frame_time = 10.0;
    app->ptr_ndc_x = 0.25f;
    app->ptr_ndc_y = -0.15f;
    app->target_x = 0.25f;
    app->target_y = -0.15f;
    app->pointer_dirty = true;
    app->stir = 1.0f;
    step_scene_simulation(app, 10.016);

    float view_mat[16], proj_mat[16];
    mat4_look_at(view_mat, (Vec3){ 0.0f, 5.2f, 11.0f }, (Vec3){ 0.0f, -0.5f, -10.0f }, (Vec3){ 0.0f, 1.0f, 0.0f });
    mat4_perspective(proj_mat, 55.0f, 16.0f / 9.0f, 0.1f, 80.0f);
    for (int i = 0; i < 16; i++) {
        if (!isfinite(view_mat[i]) || !isfinite(proj_mat[i])) return 1;
    }
    if (app->scene_kind == SCENE_CRYSTAL_DRIFT) {
        float octa[CRYSTAL_VERTS * 6];
        build_octahedron_vertices(octa);
        for (int i = 0; i < CRYSTAL_COUNT * 16; i++) {
            if (!isfinite(app->crystal_matrices[i])) return 1;
        }
        for (int i = 0; i < CRYSTAL_VERTS * 6; i++) {
            if (!isfinite(octa[i])) return 1;
        }
    } else if (app->scene_kind == SCENE_SIGNAL_FIELD) {
        if (!isfinite(app->hit_xz[0]) || !isfinite(app->hit_xz[1]) || !isfinite(app->pulse)) {
            return 1;
        }
        OmRgb sky_mid = eval_signal_sky_gradient(&app->theme, 0.34f);
        if (!isfinite(sky_mid.r) || !isfinite(sky_mid.g) || !isfinite(sky_mid.b)) return 1;
    } else if (app->scene_kind == SCENE_CUSTOM_SHADER) {
        for (int i = 0; i < 16; i++) {
            if (!isfinite(app->theme.ansi_srgb[i].r) ||
                !isfinite(app->theme.ansi_srgb[i].g) ||
                !isfinite(app->theme.ansi_srgb[i].b)) {
                return 1;
            }
        }
    }

    int rest_target = compute_target_fps(app, 10.016);
    if (app->rest_fps > 0 && !app->is_preview && !app->is_screensaver && rest_target != app->rest_fps) {
        fprintf(stderr, "omarchy-ambient-gl: rest FPS boot invariant failed (got %d, expected %d)\n",
                rest_target, app->rest_fps);
        return 1;
    }
    if (app->scene_kind == SCENE_CUSTOM_SHADER) {
        printf("shader: %s entry=%s ok\n",
               app->shader_path,
               custom_entry == SHADER_ENTRY_MAIN_IMAGE ? "mainImage" : "main");
        fflush(stdout);
    }
    return 0;
}

// ------------------------------------------------------------------ Usage & Main

static void print_usage(FILE* out) {
    fprintf(out,
        "Usage: omarchy-ambient-gl [source-dir|shader.glsl] [options]\n"
        "  --scene <name>          crystal-drift | signal-field (or auto-detect from source dir)\n"
        "  --shader <path>         Custom Shadertoy / GLSL fragment shader (.glsl | .frag, <=256 KiB)\n"
        "  --name <label>          Scene/shader label for Wayland namespace & logs\n"
        "  --check                 Headless CPU validation without opening Wayland/EGL\n"
        "  --preview [skew]        Carousel live preview mode with slanted clip\n"
        "  --preview-rect x,y,w,h  Preview box in logical pixels (or OMARCHY_AMBIENT_RECT)\n"
        "  --screensaver           Screensaver overlay mode with exclusive keyboard\n"
        "  --output <name>         Target Wayland output name (or OMARCHY_AMBIENT_OUTPUT)\n"
        "  --layer <layer>         background | bottom | top | overlay\n"
        "  --namespace <ns>        Layer surface namespace (default omarchy-ambient-gl)\n"
        "  --fps <N|auto>          Frame rate cap (1..240 or auto)\n"
        "  --rest-fps <N>          Idle rest FPS (0..240, or OMARCHY_AMBIENT_SETTING_REST_FPS)\n"
        "  --on-battery <mode>     20fps | full | off (or OMARCHY_AMBIENT_ON_BATTERY)\n"
        "  --energy-saver <on|off> Enable or disable idle rest FPS clamping\n"
        "  --fade-in <ms>          Smooth fade-in duration in ms (0..3000)\n");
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

#ifdef OMARCHY_AMBIENT_GL_UNIT_TEST
#define main om_gl_app_main
#endif

int main(int argc, char** argv) {
    setenv("CUDA_DISABLE_PERF_BOOST", "1", 0);
#ifdef __GLIBC__
    mallopt(M_TRIM_THRESHOLD, 64 * 1024);
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
#endif

    App app;
    memset(&app, 0, sizeof(app));
    app.inotify_fd = -1;
    app.wd_state_current = -1;
    app.wd_theme_dir = -1;
    app.wd_shader_dir = -1;
    app.hypr_fd = -1;
    app.timer_fd = -1;
    app.chosen_output_idx = -1;
    app.scale_120 = 120;
    app.int_scale = 1;
    app.visible_pct = 100.0f;
    app.gov.fds[0] = app.gov.fds[1] = app.gov.fds[2] = -1;
    app.gov.active_fps = 60;

    bool mode_check = false;

    // Environment defaults
    snprintf(app.output_name, sizeof(app.output_name), "%s", env_or("OMARCHY_AMBIENT_OUTPUT", ""));
    const char* placement = env_or("OMARCHY_AMBIENT_PLACEMENT", "background");
    if (strcmp(placement, "screensaver") == 0) app.is_screensaver = true;
    snprintf(app.layer_str, sizeof(app.layer_str), "%s", env_or("OMARCHY_AMBIENT_LAYER", ""));
    snprintf(app.ns_str, sizeof(app.ns_str), "%s", env_or("OMARCHY_AMBIENT_NAMESPACE", ""));

    const char* env_fps = env_or("OMARCHY_AMBIENT_FPS", env_or("OMARCHY_AMBIENT_SETTING_FPS", "auto"));
    if (!parse_fps_strict(env_fps, &app.user_fps)) {
        app.user_fps = 0;
    }
    app.rest_fps = parse_rest_fps_str(getenv("OMARCHY_AMBIENT_SETTING_REST_FPS"), 10, &app.has_custom_rest_fps);
    const char* env_es = getenv("OMARCHY_AMBIENT_ENERGY_SAVER");
    if (env_es && (!strcmp(env_es, "0") || !strcasecmp(env_es, "off") || !strcasecmp(env_es, "false"))) {
        app.rest_fps = 0;
        app.has_custom_rest_fps = true;
    }
    app.fade_in_ms = resolve_initial_fade_ms(getenv("OMARCHY_AMBIENT_FADE_MS"));

    const char* bat_mode = env_or("OMARCHY_AMBIENT_ON_BATTERY", "20fps");
    if (strcmp(bat_mode, "full") == 0) app.battery_mode = BAT_MODE_FULL;
    else if (strcmp(bat_mode, "off") == 0) app.battery_mode = BAT_MODE_OFF;
    else app.battery_mode = BAT_MODE_20FPS;

    snprintf(app.power_supplies_path, sizeof(app.power_supplies_path), "%s",
             env_or("OMARCHY_AMBIENT_POWER_SUPPLIES", "/sys/class/power_supply"));
    snprintf(app.drm_sysfs_path, sizeof(app.drm_sysfs_path), "%s",
             env_or("OMARCHY_AMBIENT_DRM_SYSFS", "/sys/class/drm"));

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
        } else if (strcmp(argv[i], "--scene") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "omarchy-ambient-gl: --scene requires a scene name\n");
                return 2;
            }
            app.raw_scene_arg = argv[++i];
            app.has_explicit_scene = true;
            app.scene_kind = parse_scene_kind(app.raw_scene_arg);
        } else if (strncmp(argv[i], "--scene=", 8) == 0) {
            app.raw_scene_arg = argv[i] + 8;
            app.has_explicit_scene = true;
            app.scene_kind = parse_scene_kind(app.raw_scene_arg);
        } else if (strcmp(argv[i], "--shader") == 0) {
            if (i + 1 >= argc || !argv[i + 1][0]) {
                fprintf(stderr, "omarchy-ambient-gl: --shader requires a file path\n");
                return 2;
            }
            const char* sp = argv[++i];
            if (strlen(sp) >= sizeof(app.shader_path)) {
                fprintf(stderr, "omarchy-ambient-gl: --shader path too long\n");
                return 2;
            }
            snprintf(app.shader_path, sizeof(app.shader_path), "%s", sp);
            app.raw_scene_arg = sp;
            app.has_explicit_scene = true;
            app.scene_kind = SCENE_CUSTOM_SHADER;
        } else if (strncmp(argv[i], "--shader=", 9) == 0) {
            const char* sp = argv[i] + 9;
            if (!*sp || strlen(sp) >= sizeof(app.shader_path)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --shader path\n");
                return 2;
            }
            snprintf(app.shader_path, sizeof(app.shader_path), "%s", sp);
            app.raw_scene_arg = sp;
            app.has_explicit_scene = true;
            app.scene_kind = SCENE_CUSTOM_SHADER;
        } else if (strcmp(argv[i], "--name") == 0) {
            if (i + 1 >= argc || !argv[i + 1][0]) {
                fprintf(stderr, "omarchy-ambient-gl: --name requires a label\n");
                return 2;
            }
            snprintf(app.shader_name, sizeof(app.shader_name), "%s", argv[++i]);
        } else if (strncmp(argv[i], "--name=", 7) == 0) {
            if (!argv[i][7]) {
                fprintf(stderr, "omarchy-ambient-gl: --name requires a label\n");
                return 2;
            }
            snprintf(app.shader_name, sizeof(app.shader_name), "%s", argv[i] + 7);
        } else if (strcmp(argv[i], "--screensaver") == 0) {
            app.is_screensaver = true;
        } else if (strcmp(argv[i], "--on-battery") == 0) {
            if (i + 1 >= argc || !parse_battery_mode_strict(argv[++i], &app.battery_mode)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --on-battery (expected 20fps, full, or off)\n");
                return 2;
            }
        } else if (strncmp(argv[i], "--on-battery=", 13) == 0) {
            if (!parse_battery_mode_strict(argv[i] + 13, &app.battery_mode)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --on-battery (expected 20fps, full, or off)\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--energy-saver") == 0) {
            bool es_on = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                if (!parse_energy_saver_str(argv[++i], &es_on)) {
                    fprintf(stderr, "omarchy-ambient-gl: invalid --energy-saver (expected on/off or 1/0)\n");
                    return 2;
                }
            }
            if (!es_on) {
                app.rest_fps = 0;
                app.has_custom_rest_fps = true;
            } else if (app.rest_fps == 0) {
                app.rest_fps = 10;
            }
        } else if (strncmp(argv[i], "--energy-saver=", 15) == 0) {
            bool es_on = true;
            if (!parse_energy_saver_str(argv[i] + 15, &es_on)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --energy-saver (expected on/off or 1/0)\n");
                return 2;
            }
            if (!es_on) {
                app.rest_fps = 0;
                app.has_custom_rest_fps = true;
            } else if (app.rest_fps == 0) {
                app.rest_fps = 10;
            }
        } else if (strcmp(argv[i], "--preview") == 0) {
            app.is_preview = true;
            if (i + 1 < argc && (isdigit((unsigned char)argv[i + 1][0]) ||
                (argv[i + 1][0] == '-' && isdigit((unsigned char)argv[i + 1][1])))) {
                int sk = (int)strtol(argv[++i], NULL, 10);
                if (sk < -200) sk = -200;
                if (sk > 200) sk = 200;
                app.preview_skew = sk;
            }
        } else if (strncmp(argv[i], "--preview=", 10) == 0) {
            app.is_preview = true;
            char* endp = NULL;
            long sk = strtol(argv[i] + 10, &endp, 10);
            if (!endp || endp == argv[i] + 10 || *endp != '\0') {
                fprintf(stderr, "omarchy-ambient-gl: invalid --preview skew\n");
                return 2;
            }
            if (sk < -200) sk = -200;
            if (sk > 200) sk = 200;
            app.preview_skew = (int)sk;
        } else if (strcmp(argv[i], "--preview-rect") == 0) {
            if (i + 1 >= argc || !parse_rect_str(argv[++i], &app.preview_rect)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --preview-rect\n");
                return 2;
            }
            app.has_preview_rect = true;
        } else if (strncmp(argv[i], "--preview-rect=", 15) == 0) {
            if (!parse_rect_str(argv[i] + 15, &app.preview_rect)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --preview-rect\n");
                return 2;
            }
            app.has_preview_rect = true;
        } else if (strcmp(argv[i], "--output") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "omarchy-ambient-gl: --output requires a name\n");
                return 2;
            }
            snprintf(app.output_name, sizeof(app.output_name), "%s", argv[++i]);
        } else if (strncmp(argv[i], "--output=", 9) == 0) {
            snprintf(app.output_name, sizeof(app.output_name), "%s", argv[i] + 9);
        } else if (strcmp(argv[i], "--layer") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "omarchy-ambient-gl: --layer requires a value\n");
                return 2;
            }
            snprintf(app.layer_str, sizeof(app.layer_str), "%s", argv[++i]);
            if (!is_valid_layer_name(app.layer_str)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --layer '%s'\n", app.layer_str);
                return 2;
            }
        } else if (strncmp(argv[i], "--layer=", 8) == 0) {
            snprintf(app.layer_str, sizeof(app.layer_str), "%s", argv[i] + 8);
            if (!is_valid_layer_name(app.layer_str)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --layer '%s'\n", app.layer_str);
                return 2;
            }
        } else if (strcmp(argv[i], "--namespace") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "omarchy-ambient-gl: --namespace requires a value\n");
                return 2;
            }
            snprintf(app.ns_str, sizeof(app.ns_str), "%s", argv[++i]);
        } else if (strncmp(argv[i], "--namespace=", 12) == 0) {
            snprintf(app.ns_str, sizeof(app.ns_str), "%s", argv[i] + 12);
        } else if (strcmp(argv[i], "--fps") == 0) {
            if (i + 1 >= argc || !parse_fps_strict(argv[++i], &app.user_fps)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --fps (expected auto or 1..240)\n");
                return 2;
            }
        } else if (strncmp(argv[i], "--fps=", 6) == 0) {
            if (!parse_fps_strict(argv[i] + 6, &app.user_fps)) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --fps (expected auto or 1..240)\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--rest-fps") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "omarchy-ambient-gl: --rest-fps requires 0..240\n");
                return 2;
            }
            bool ok = false;
            int rf = parse_rest_fps_str(argv[++i], -1, &ok);
            if (!ok || rf < 0) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --rest-fps\n");
                return 2;
            }
            app.rest_fps = rf;
            app.has_custom_rest_fps = true;
        } else if (strncmp(argv[i], "--rest-fps=", 11) == 0) {
            bool ok = false;
            int rf = parse_rest_fps_str(argv[i] + 11, -1, &ok);
            if (!ok || rf < 0) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --rest-fps\n");
                return 2;
            }
            app.rest_fps = rf;
            app.has_custom_rest_fps = true;
        } else if (strcmp(argv[i], "--fade-in") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "omarchy-ambient-gl: --fade-in requires ms\n");
                return 2;
            }
            char* endp = NULL;
            long fm = strtol(argv[++i], &endp, 10);
            if (!endp || *endp != '\0' || fm < 0) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --fade-in\n");
                return 2;
            }
            if (fm > 3000) fm = 3000;
            app.fade_in_ms = (int)fm;
        } else if (strncmp(argv[i], "--fade-in=", 10) == 0) {
            char* endp = NULL;
            long fm = strtol(argv[i] + 10, &endp, 10);
            if (!endp || *endp != '\0' || fm < 0) {
                fprintf(stderr, "omarchy-ambient-gl: invalid --fade-in\n");
                return 2;
            }
            if (fm > 3000) fm = 3000;
            app.fade_in_ms = (int)fm;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "omarchy-ambient-gl: unknown option %s\n", argv[i]);
            print_usage(stderr);
            return 2;
        } else if (!app.has_explicit_scene) {
            app.raw_scene_arg = argv[i];
            app.has_explicit_scene = true;
            app.scene_kind = parse_scene_kind(app.raw_scene_arg);
            if (app.scene_kind == SCENE_NONE && has_shader_extension(app.raw_scene_arg) &&
                strlen(app.raw_scene_arg) < sizeof(app.shader_path)) {
                snprintf(app.shader_path, sizeof(app.shader_path), "%s", app.raw_scene_arg);
                app.scene_kind = SCENE_CUSTOM_SHADER;
            }
        } else {
            fprintf(stderr, "omarchy-ambient-gl: unexpected argument %s\n", argv[i]);
            return 2;
        }
    }

    if (!app.has_explicit_scene) {
        const char* env_sh = getenv("OMARCHY_AMBIENT_SHADER");
        if (env_sh && *env_sh && strlen(env_sh) < sizeof(app.shader_path)) {
            snprintf(app.shader_path, sizeof(app.shader_path), "%s", env_sh);
            app.scene_kind = SCENE_CUSTOM_SHADER;
        }
        const char* env_src = getenv("OMARCHY_AMBIENT_SOURCE");
        if (app.scene_kind == SCENE_NONE && env_src && *env_src) {
            app.scene_kind = parse_scene_kind(env_src);
            if (app.scene_kind == SCENE_NONE && has_shader_extension(env_src) &&
                strlen(env_src) < sizeof(app.shader_path)) {
                snprintf(app.shader_path, sizeof(app.shader_path), "%s", env_src);
                app.scene_kind = SCENE_CUSTOM_SHADER;
            }
        }
        if (app.scene_kind == SCENE_NONE) {
            const char* env_dir = getenv("OMARCHY_AMBIENT_SOURCE_DIR");
            if (env_dir && *env_dir) {
                app.scene_kind = parse_scene_kind(env_dir);
            }
        }
    }

    if (app.scene_kind == SCENE_NONE) {
        fprintf(stderr, "omarchy-ambient-gl: unknown or missing scene%s%s\n",
                app.raw_scene_arg ? ": " : "", app.raw_scene_arg ? app.raw_scene_arg : "");
        return 2;
    }

    if (!is_valid_layer_name(app.layer_str)) {
        fprintf(stderr, "omarchy-ambient-gl: invalid layer '%s'\n", app.layer_str);
        return 2;
    }

    app.total_ram_mb = detect_total_ram_mb("/proc/meminfo");
    app.low_ram = (app.total_ram_mb > 0 && app.total_ram_mb <= 4096);

    if (mode_check) {
        return run_headless_check(&app);
    }

    if (app.scene_kind == SCENE_CUSTOM_SHADER) {
        char err[256];
        if (!load_and_preprocess_custom_shader(app.shader_path, &app.custom_glsl_src,
                                               &app.shader_entry_kind, err, sizeof(err))) {
            fprintf(stderr, "omarchy-ambient-gl%s%s%s: %s: %s\n",
                    app.shader_name[0] ? " [" : "",
                    app.shader_name[0] ? app.shader_name : "",
                    app.shader_name[0] ? "]" : "",
                    app.shader_path, err);
            return 1;
        }
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sa.sa_handler = on_sigcont;
    sigaction(SIGCONT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    probe_power_supplies(app.power_supplies_path, &app.has_charger, &app.on_battery);
    app.last_battery_check = now_monotonic();
    load_gl_theme_colors(&app.theme);
    theme_watch_init(&app);
    governor_init(&app.gov, app.drm_sysfs_path);

    struct timespec ts_seed;
    clock_gettime(CLOCK_REALTIME, &ts_seed);
    uint32_t seed = (uint32_t)ts_seed.tv_nsec ^ (uint32_t)ts_seed.tv_sec ^ (uint32_t)getpid();
    init_scene_simulation(&app, seed);

    if (app.fade_in_ms > 0 && !app.is_preview) {
        app.fading_in = true;
    }

    // 1. Connect to Wayland and configure layer surface
    app.display = wl_display_connect(NULL);
    if (!app.display) {
        fprintf(stderr, "omarchy-ambient-gl: cannot connect to Wayland display\n");
        governor_close(&app.gov);
        if (app.inotify_fd >= 0) close(app.inotify_fd);
        return 1;
    }
    app.registry = wl_display_get_registry(app.display);
    wl_registry_add_listener(app.registry, &registry_listener, &app);
    wl_display_roundtrip(app.display);
    wl_display_roundtrip(app.display);

    if (!app.compositor || !app.layer_shell) {
        fprintf(stderr, "omarchy-ambient-gl: compositor lacks wl_compositor or zwlr_layer_shell_v1\n");
        governor_close(&app.gov);
        if (app.inotify_fd >= 0) close(app.inotify_fd);
        wl_display_disconnect(app.display);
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

    app.surface = wl_compositor_create_surface(app.compositor);
    if (app.viewporter) {
        app.viewport = wp_viewporter_get_viewport(app.viewporter, app.surface);
    }
    if (app.frac_mgr && app.viewport) {
        app.frac_scale = wp_fractional_scale_manager_v1_get_fractional_scale(app.frac_mgr, app.surface);
        wp_fractional_scale_v1_add_listener(app.frac_scale, &frac_listener, &app);
    }

    char default_ns[192];
    const char* ns = "omarchy-ambient-gl";
    if (app.ns_str[0]) {
        ns = app.ns_str;
    } else if (app.shader_name[0]) {
        snprintf(default_ns, sizeof(default_ns), "omarchy-ambient-%s", app.shader_name);
        ns = default_ns;
    }
    app.layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        app.layer_shell, app.surface, target_output, resolve_layer_enum(&app), ns);
    zwlr_layer_surface_v1_add_listener(app.layer_surface, &layer_listener, &app);
    zwlr_layer_surface_v1_set_exclusive_zone(app.layer_surface, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        app.layer_surface,
        app.is_screensaver ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
                           : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);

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
            fprintf(stderr, "omarchy-ambient-gl: Wayland connection lost during configure\n");
            governor_close(&app.gov);
            if (app.inotify_fd >= 0) close(app.inotify_fd);
            return 1;
        }
    }
    if (app.closed || g_quit) {
        governor_close(&app.gov);
        if (app.inotify_fd >= 0) close(app.inotify_fd);
        return 0;
    }

    // 2. Initialize EGL & GLES 3.0
    if (!init_egl_and_gl(&app)) {
        governor_close(&app.gov);
        if (app.inotify_fd >= 0) close(app.inotify_fd);
        return 1;
    }
    glReleaseShaderCompiler();
#ifdef __GLIBC__
    malloc_trim(0);
#endif
    update_opaque_region(&app, !app.is_preview && (!app.fading_in || !app.egl_has_alpha));

    // 3. Hyprland socket2 + timerfd
    hypr_init(&app);
    app.timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (app.timer_fd < 0) {
        fprintf(stderr, "omarchy-ambient-gl: timerfd_create failed\n");
        governor_close(&app.gov);
        if (app.inotify_fd >= 0) close(app.inotify_fd);
        return 1;
    }

    app.start_time = now_monotonic();
    app.last_frame_time = app.start_time;
    app.last_pointer_time = app.start_time - 10.0;
    app.need_redraw = true;
    governor_prime(&app.gov, app.start_time, now_process_cpu());

    // Render first frame before sleeping so surface maps cleanly even if starting covered
    step_scene_simulation(&app, app.start_time);
    render_frame(&app, app.start_time);

    // 4. Event-driven poll loop (0.00% CPU, 0.0% GPU when occluded or DPMS-off)
    int wl_fd = wl_display_get_fd(app.display);
    bool timer_due = false;
    bool gov_was_active = false;

    while (!g_quit && !app.closed) {
        if (g_resumed) {
            g_resumed = 0;
            if (!app.is_preview && !app.is_screensaver && app.hypr_sock_path[0]) {
                if (app.hypr_fd < 0) hypr_connect_socket2(&app);
                if (!hypr_refresh_ambient(&app)) {
                    app.hypr_plugin_active = false;
                    app.occluded = false;
                    app.need_redraw = true;
                }
            }
        }
        double now = now_monotonic();

        if (app.has_charger && (now - app.last_battery_check) >= 5.0) {
            bool hc = false, ob = false;
            probe_power_supplies(app.power_supplies_path, &hc, &ob);
            bool changed = (ob != app.on_battery);
            app.has_charger = hc;
            app.on_battery = ob;
            app.last_battery_check = now;
            if (changed) update_surface_geometry(&app);
        }

        const char* active_out = app.output_name[0]
            ? app.output_name
            : (app.chosen_output_idx >= 0 ? app.outputs[app.chosen_output_idx].name : "");
        bool dpms_off = (!app.is_preview && om_drm_output_is_dpms_off(active_out));

        int fps = dpms_off ? -1 : compute_target_fps(&app, now);

        bool bat_throttle = app.on_battery && app.battery_mode != BAT_MODE_FULL;
        bool gov_active_now = (fps > 0 && app.user_fps == 0 && !app.is_preview &&
                               !bat_throttle && (app.is_screensaver || pointer_input_active(&app, now) || app.rest_fps == 0));
        if (gov_active_now) {
            if (!gov_was_active) {
                governor_prime(&app.gov, now, now_process_cpu());
                gov_was_active = true;
            } else if (governor_tick(&app.gov, now, now_process_cpu())) {
                update_surface_geometry(&app);
                fps = compute_target_fps(&app, now);
            }
        } else {
            gov_was_active = false;
        }

        if (fps < 0) {
            if (dpms_off && app.hypr_fd < 0) {
                // Without Hyprland socket2 events, recheck sysfs DPMS every 2 s
                struct itimerspec cur;
                if (timerfd_gettime(app.timer_fd, &cur) == 0 &&
                    cur.it_value.tv_sec == 0 && cur.it_value.tv_nsec == 0) {
                    arm_timer_ns(app.timer_fd, 2000000000LL);
                }
            } else {
                arm_timer_ns(app.timer_fd, 0);
            }
            timer_due = false;
        } else {
            // Native 60Hz vsync frame-callback pacing when target == 60 on a ~60Hz panel
            int32_t mhz = (app.chosen_output_idx >= 0) ? app.outputs[app.chosen_output_idx].refresh_mhz : 0;
            bool vsync_60 = (fps == 60 && mhz >= 58000 && mhz <= 62000);

            if (!app.frame_pending && (app.need_redraw || vsync_60 || timer_due)) {
                step_scene_simulation(&app, now);
                render_frame(&app, now);
                timer_due = false;

                int next_fps = compute_target_fps(&app, now);
                bool next_vsync_60 = (next_fps == 60 && mhz >= 58000 && mhz <= 62000);
                if (next_fps > 0 && !next_vsync_60) {
                    int64_t period_ns = 1000000000LL / (int64_t)next_fps;
                    if (period_ns < 4000000LL) period_ns = 4000000LL;
                    arm_timer_ns(app.timer_fd, period_ns);
                } else {
                    arm_timer_ns(app.timer_fd, 0);
                }
            } else if (!vsync_60 && !timer_due) {
                struct itimerspec cur;
                if (timerfd_gettime(app.timer_fd, &cur) == 0 &&
                    cur.it_value.tv_sec == 0 && cur.it_value.tv_nsec == 0) {
                    int64_t period_ns = 1000000000LL / (int64_t)fps;
                    if (period_ns < 4000000LL) period_ns = 4000000LL;
                    arm_timer_ns(app.timer_fd, period_ns);
                }
            }
        }

        while (wl_display_prepare_read(app.display) != 0) {
            wl_display_dispatch_pending(app.display);
        }
        if (wl_display_flush(app.display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(app.display);
            break;
        }

        struct pollfd fds[5];
        nfds_t nfds = 0;
        int idx_wl = (int)nfds;
        fds[nfds++] = (struct pollfd){ .fd = wl_fd, .events = POLLIN, .revents = 0 };
        int idx_tm = (int)nfds;
        fds[nfds++] = (struct pollfd){ .fd = app.timer_fd, .events = POLLIN, .revents = 0 };
        int idx_hy = -1;
        if (app.hypr_fd >= 0) {
            idx_hy = (int)nfds;
            fds[nfds++] = (struct pollfd){ .fd = app.hypr_fd, .events = POLLIN, .revents = 0 };
        }
        int idx_ino = -1;
        if (app.inotify_fd >= 0) {
            idx_ino = (int)nfds;
            fds[nfds++] = (struct pollfd){ .fd = app.inotify_fd, .events = POLLIN, .revents = 0 };
        }
        int idx_in = -1;
        if (app.is_preview) {
            idx_in = (int)nfds;
            fds[nfds++] = (struct pollfd){ .fd = STDIN_FILENO, .events = POLLIN | POLLHUP | POLLERR, .revents = 0 };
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

        if (idx_ino >= 0 && (fds[idx_ino].revents & POLLIN)) {
            theme_watch_drain(&app);
        }

        if (idx_in >= 0 && (fds[idx_in].revents & (POLLIN | POLLHUP | POLLERR))) {
            char sink[256];
            ssize_t r = read(STDIN_FILENO, sink, sizeof(sink));
            if (r <= 0) break;
        }
    }

    // Cleanup
    free(app.custom_glsl_src);
    app.custom_glsl_src = NULL;
    governor_close(&app.gov);
    if (app.inotify_fd >= 0) close(app.inotify_fd);
    if (app.timer_fd >= 0) close(app.timer_fd);
    if (app.hypr_fd >= 0) close(app.hypr_fd);
    if (app.frame_cb) wl_callback_destroy(app.frame_cb);

    if (app.egl_dpy != EGL_NO_DISPLAY) {
        om_fps_hud_cleanup(&app.fps_hud);
        if (app.vbo_octa) glDeleteBuffers(1, &app.vbo_octa);
        if (app.vbo_inst_color) glDeleteBuffers(1, &app.vbo_inst_color);
        if (app.vbo_inst_mat) glDeleteBuffers(1, &app.vbo_inst_mat);
        if (app.vbo_stars) glDeleteBuffers(1, &app.vbo_stars);
        if (app.vbo_field_hi) glDeleteBuffers(1, &app.vbo_field_hi);
        if (app.vbo_field_lo) glDeleteBuffers(1, &app.vbo_field_lo);
        if (app.vao_empty) glDeleteVertexArrays(1, &app.vao_empty);
        if (app.vao_crystal) glDeleteVertexArrays(1, &app.vao_crystal);
        if (app.vao_stars) glDeleteVertexArrays(1, &app.vao_stars);
        if (app.vao_field_hi) glDeleteVertexArrays(1, &app.vao_field_hi);
        if (app.vao_field_lo) glDeleteVertexArrays(1, &app.vao_field_lo);
        if (app.prog_sky) glDeleteProgram(app.prog_sky);
        if (app.prog_crystal) glDeleteProgram(app.prog_crystal);
        if (app.prog_stars) glDeleteProgram(app.prog_stars);
        if (app.prog_field) glDeleteProgram(app.prog_field);
        if (app.prog_custom) glDeleteProgram(app.prog_custom);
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

#ifdef OMARCHY_AMBIENT_GL_UNIT_TEST
#undef main
#endif
