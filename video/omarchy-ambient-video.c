#define _GNU_SOURCE

#include "../layer/fps_label.h"
#include "drm_dpms.h"
#include "source_res.h"
// A still is decoded once around a crossfade: no decoder thread pool, and no
// glibc arenas left behind by threads that ran once.
#define OM_STILL_MAX_THREADS 1
#include "still_decode.h"
#include "transcode.h"

#include "fractional-scale-v1-client.h"
#include "viewporter-client.h"
#include "wlr-layer-shell-unstable-v1-client.h"

#include <epoxy/gl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <libavutil/avstring.h>
#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_gl.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifdef __GLIBC__
#include <malloc.h>
#endif

#define MAX_DAMAGE_RECTS  32
#define MAX_IPC_CLIENTS   16
#define IPC_LINE_MAX      4096
#define LOOP_EDL_COPIES   256
#define LOOP_EDL_MAX_LEN  (1 << 20)

// A still shown only while a one-shot clip fades in or out is decoded no
// larger than this, whatever the panel: nobody reads detail in under a second.
#define FADE_STILL_MAX_LONG   2560
#define FADE_STILL_MAX_SHORT  1600
// --to-still is decoded this long before the clip ends, not at startup.
#define TO_STILL_PRELOAD_LEAD_S 1.0

typedef EGLBoolean (*PFNEGLSWAPBUFFERSWITHDAMAGE_FN)(EGLDisplay, EGLSurface, const EGLint*, EGLint);

enum {
    BAT_MODE_FULL   = 0,
    BAT_MODE_20FPS  = 1,
    BAT_MODE_POSTER = 2,
    BAT_MODE_OFF    = 3
};

typedef enum {
    STILL_MODE_NONE = 0,
    STILL_MODE_FROM_FADE_OUT, // Held at 1.0 until frame 1 is ready, then fades 1.0 -> 0.0
    STILL_MODE_TO_FADE_IN,    // Fades 0.0 -> 1.0 over playing/EOF video, then pauses decode
    STILL_MODE_STATIC_HELD    // Held at 1.0 with video decode paused (or 4K poster fallback)
} StillMode;

typedef struct {
    int x, y, w, h;
} RectI;

struct App;

typedef struct VideoOutput {
    struct App* app;
    struct VideoOutput* next;

    uint32_t registry_name;
    struct wl_output* wl_output;
    char name[64];
    int32_t int_scale;
    int32_t refresh_mhz;

    OmFpsLabel fps;
    struct wl_surface* surface;
    struct zwlr_layer_surface_v1* layer_surface;
    struct wp_fractional_scale_v1* frac_scale;
    struct wp_viewport* viewport;
    struct wl_callback* frame_cb;

    struct wl_egl_window* egl_win;
    EGLSurface egl_surf;
    int egl_w, egl_h;
    bool swap_interval_set;

    bool surface_created;
    bool configured;
    bool closed;
    int logical_w, logical_h;
    int buf_w, buf_h;      // the swapchain: physical size, or less (source_res.h)
    int phys_w, phys_h;    // the output's physical pixels
    uint32_t scale_120;
    int applied_buffer_scale;
    bool vp_dest_set;
    int vp_dest_w, vp_dest_h;

    bool frame_pending;
    bool need_redraw;
    int full_init_frames;
    uint64_t swap_count;
    uint64_t held_still_swaps;

    bool opaque_applied;
    bool is_opaque;
    int opaque_w, opaque_h;

    bool dpms_off;
    double last_dpms_check;

    bool hypr_occluded;
    float visible_pct;
    RectI opaque_rects[MAX_DAMAGE_RECTS];
    int opaque_rect_count;
    bool opaque_rects_overflow;
} VideoOutput;

typedef struct {
    pthread_t thread;
    int done_fd[2];
    char path[PATH_MAX];
    int target_w;
    int target_h;
    int fade_ms;
    bool for_to_still_preload;
    bool for_battery_poster;
    int reply_client_idx;
    uint64_t reply_client_gen;
    OmStillImage img;
    bool ok;
    atomic_bool cancelled;
} AsyncStillJob;

typedef struct {
    int fd;
    uint64_t generation;
    char buf[IPC_LINE_MAX];
    size_t len;
} IpcClient;

typedef struct {
    GLuint tex;
    int w;
    int h;
    bool opaque;
} GpuStill;

typedef struct App {
    // CLI / config
    const char* input_arg;
    char orig_media_path[PATH_MAX];
    char play_media_path[PATH_MAX];
    char from_still_path[PATH_MAX];
    char to_still_path[PATH_MAX];
    char socket_path[PATH_MAX];
    char target_output_name[64];
    char layer_str[32];
    char ns_str[128];
    char hwdec_override[128];
    char power_supplies_path[512];

    bool is_preview;
    int preview_skew;
    bool has_preview_rect;
    RectI preview_rect;
    bool is_screensaver;

    bool once;
    bool keep_open_eof;
    bool muted;
    bool allow_4k;
    bool source_res;       // size swapchains to the video (OMARCHY_AMBIENT_SOURCE_RES=0: off)
    int fade_ms;
    int to_fade_ms;
    int user_fps;
    int battery_mode;
    bool low_ram;

    // Power state
    bool has_charger;
    bool on_battery;
    bool battery_poster_active;
    double last_battery_check;

    // Wayland
    struct wl_display* display;
    struct wl_registry* registry;
    struct wl_compositor* compositor;
    struct wl_subcompositor* subcomp;
    struct wl_shm* shm;
    struct zwlr_layer_shell_v1* layer_shell;
    struct wp_fractional_scale_manager_v1* frac_mgr;
    struct wp_viewporter* viewporter;
    struct wl_seat* seat;
    struct wl_pointer* pointer;
    bool registry_ready;

    VideoOutput* outputs;
    int output_count;

    // EGL / OpenGL / GLES
    EGLDisplay egl_dpy;
    EGLConfig egl_cfg;
    EGLContext egl_ctx;
    EGLSurface current_surf;
    bool is_gles;
    bool has_surfaceless;
    PFNEGLSWAPBUFFERSWITHDAMAGE_FN swap_damage_fn;

    // Blit & Preview Mask shaders, compiled the first time a still or the
    // preview's mask is drawn: pure video playback never needs them.
    GLuint blit_prog;
    bool blit_prog_failed;
    GLint blit_u_tex;
    GLint blit_u_alpha;
    GLint blit_u_uv_offset;
    GLint blit_u_uv_scale;

    GLuint mask_prog;
    bool mask_prog_failed;
    GLint mask_u_viewport_px;
    GLint mask_u_skew_px;
    GLint mask_u_inset_px;

    GLuint quad_vao;
    GLuint quad_vbo;

    // libmpv single-decode handle + render context
    mpv_handle* mpv;
    mpv_render_context* mpv_gl;
    int mpv_wakeup_pipe[2];
    bool mpv_drop_fences;
    bool mpv_file_loaded;
    bool mpv_has_frame;
    bool mpv_ready;
    bool mpv_eof;
    bool mpv_paused_actual;
    bool mpv_pause_known;
    int mpv_video_w;
    int mpv_video_h;
    int mpv_edl_copies;
    double mpv_copy_length;
    // The loop length of the media itself, measured by the startup probe so
    // the file is not opened again just for it (GIFs play a transcoded MP4).
    bool loop_len_probed;
    double probed_loop_len;
    char mpv_hwdec_current[64];
    char mpv_error[256];

    // Poster fallback & Still transitions
    bool poster_only_mode;
    GpuStill base_poster;
    GpuStill active_still;
    GpuStill preloaded_to_still;
    StillMode still_mode;
    int active_fade_ms;
    bool fade_started;
    double fade_start_time;
    bool eof_transition_triggered;
    bool eof_still_settled;    // the --to-still was presented: exited or video released
    bool video_released;       // libmpv torn down under a held --to-still (--keep-open)
    double to_still_check_at;  // when to next ask mpv how much of the clip is left
    int probe_video_w, probe_video_h; // the container's size, until mpv reports its own
    AsyncStillJob* still_job;

    // Pause reasons (orthogonal!)
    bool user_paused;
    bool occlusion_paused;
    bool still_paused;
    bool battery_off_paused;

    // Hyprland IPC
    char hypr_sock_path[PATH_MAX];
    char hypr_sock2_path[PATH_MAX];
    int hypr_fd;
    char hypr_buf[8192];
    size_t hypr_buf_len;
    bool hypr_plugin_active;

    // Control Unix socket IPC
    int ipc_listen_fd;
    bool ipc_bound;
    IpcClient ipc_clients[MAX_IPC_CLIENTS];
    uint64_t ipc_next_gen;

    // Timing
    int timer_fd;
    double start_time;
} App;

static volatile sig_atomic_t g_quit = 0;
static int g_sig_pipe[2] = { -1, -1 };

static void on_signal(int sig) {
    int saved = errno;
    (void)sig;
    g_quit = 1;
    if (g_sig_pipe[1] >= 0) {
        char c = 'q';
        ssize_t r = write(g_sig_pipe[1], &c, 1);
        (void)r;
    }
    errno = saved;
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

static float clamp01f(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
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

static bool parse_strict_int(const char* s, int* out_val) {
    if (!s || !*s) return false;
    char* endp = NULL;
    long v = strtol(s, &endp, 10);
    if (!endp || endp == s || *endp != '\0') return false;
    if (v < INT_MIN || v > INT_MAX) return false;
    *out_val = (int)v;
    return true;
}

static bool has_gif_extension(const char* path) {
    if (!path) return false;
    const char* dot = strrchr(path, '.');
    return dot && strcasecmp(dot, ".gif") == 0;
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
        if (snprintf(p_type, sizeof(p_type), "%s/%s/type", dir_path, ent->d_name) >= (int)sizeof(p_type)) {
            continue;
        }
        if (!read_small_file(p_type, buf, sizeof(buf))) continue;
        if (strcmp(buf, "Mains") != 0) continue;
        any_mains = true;
        if (snprintf(p_on, sizeof(p_on), "%s/%s/online", dir_path, ent->d_name) < (int)sizeof(p_on)) {
            if (read_small_file(p_on, buf, sizeof(buf)) && strcmp(buf, "1") == 0) {
                any_online = true;
            }
        }
    }
    closedir(d);
    *out_has_charger = any_mains;
    *out_on_battery = any_mains && !any_online;
    return true;
}

// ------------------------------------------------------------------ Media Probe & --check

static bool is_static_image_demuxer(const char* fmt_name) {
    if (!fmt_name || !*fmt_name) return false;
    if (strcmp(fmt_name, "image2") == 0 ||
        strcmp(fmt_name, "png_pipe") == 0 ||
        strcmp(fmt_name, "jpeg_pipe") == 0 ||
        strcmp(fmt_name, "mjpeg") == 0 ||
        strcmp(fmt_name, "ppm_pipe") == 0 ||
        strcmp(fmt_name, "pgm_pipe") == 0 ||
        strcmp(fmt_name, "pbm_pipe") == 0 ||
        strcmp(fmt_name, "pam_pipe") == 0 ||
        strcmp(fmt_name, "bmp_pipe") == 0 ||
        strcmp(fmt_name, "svg_pipe") == 0 ||
        strcmp(fmt_name, "tiff_pipe") == 0 ||
        strcmp(fmt_name, "qoi_pipe") == 0) {
        return true;
    }
    return false;
}

// How long one copy of a seamless EDL loop is: the media's duration, but only
// for a silent video whose first frame is at 0 (anything else loops through
// loop-file instead). 0.0 when it does not qualify. Reads up to 32 packets.
static double edl_loop_length_from_ctx(AVFormatContext* fmt) {
    int video_idx = -1;
    bool has_audio = false;
    double length = -1.0;

    for (unsigned int i = 0; i < fmt->nb_streams; i++) {
        AVStream* st = fmt->streams[i];
        if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            has_audio = true;
        } else if (video_idx < 0 && st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
                   !(st->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            video_idx = (int)i;
        }
        if (st->duration != AV_NOPTS_VALUE && st->duration > 0) {
            double d = (double)st->duration * av_q2d(st->time_base);
            if (d > length) length = d;
        }
    }
    if (fmt->duration != AV_NOPTS_VALUE && fmt->duration > 0) {
        length = (double)fmt->duration / (double)AV_TIME_BASE;
    }

    int64_t first_pts = AV_NOPTS_VALUE;
    AVPacket* pkt = has_audio ? NULL : av_packet_alloc();
    for (int i = 0, seen = 0;
         pkt && video_idx >= 0 && seen < 8 && i < 32 && av_read_frame(fmt, pkt) >= 0;
         i++) {
        if (pkt->stream_index == video_idx && pkt->pts != AV_NOPTS_VALUE) {
            int64_t t = av_rescale_q(pkt->pts, fmt->streams[video_idx]->time_base, AV_TIME_BASE_Q);
            if (first_pts == AV_NOPTS_VALUE || t < first_pts) first_pts = t;
            seen++;
        }
        av_packet_unref(pkt);
    }
    if (pkt) av_packet_free(&pkt);

    if (has_audio || first_pts == AV_NOPTS_VALUE ||
        llabs(first_pts) > (AV_TIME_BASE / 1000) || length <= 0.0) {
        return 0.0;
    }
    return length;
}

// The containers a seamless EDL loop is built for.
static const char* const EDL_LOOP_FORMATS = "mov,mp4,m4a,3gp,3g2,mj2,matroska,webm";

// out_loop_len (optional): the EDL loop length of the same file, measured in
// the same open, so playback start does not open the file again for it.
static bool probe_media_container(const char* path, int* out_w, int* out_h, bool* out_is_gif,
                                  double* out_loop_len) {
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (out_is_gif) *out_is_gif = false;
    if (out_loop_len) *out_loop_len = 0.0;

    if (!path || !*path) return false;
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || access(path, R_OK) != 0) {
        return false;
    }

    AVFormatContext* fmt = NULL;
    AVDictionary* opts = NULL;
    av_dict_set(&opts, "protocol_whitelist", "file", 0);
    int rc = avformat_open_input(&fmt, path, NULL, &opts);
    av_dict_free(&opts);
    if (rc < 0 || !fmt) return false;

    const char* ifmt = (fmt->iformat && fmt->iformat->name) ? fmt->iformat->name : "";
    if (is_static_image_demuxer(ifmt)) {
        avformat_close_input(&fmt);
        return false;
    }

    if (out_is_gif && (strcmp(ifmt, "gif") == 0 || has_gif_extension(path))) {
        *out_is_gif = true;
    }

    int v_idx = -1;
    for (unsigned int i = 0; i < fmt->nb_streams; i++) {
        AVStream* s = fmt->streams[i];
        if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
            !(s->disposition & AV_DISPOSITION_ATTACHED_PIC) &&
            s->codecpar->codec_id != AV_CODEC_ID_NONE &&
            s->codecpar->width > 0 && s->codecpar->height > 0) {
            v_idx = (int)i;
            break;
        }
    }

    if (v_idx < 0) {
        fmt->probesize = 2 * 1024 * 1024;
        fmt->max_analyze_duration = 2 * AV_TIME_BASE;
        if (avformat_find_stream_info(fmt, NULL) < 0) {
            avformat_close_input(&fmt);
            return false;
        }
        for (unsigned int i = 0; i < fmt->nb_streams; i++) {
            AVStream* s = fmt->streams[i];
            if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
                !(s->disposition & AV_DISPOSITION_ATTACHED_PIC) &&
                s->codecpar->codec_id != AV_CODEC_ID_NONE &&
                s->codecpar->width > 0 && s->codecpar->height > 0) {
                v_idx = (int)i;
                break;
            }
        }
    }

    if (v_idx < 0) {
        avformat_close_input(&fmt);
        return false;
    }

    const AVCodecParameters* par = fmt->streams[v_idx]->codecpar;
    // Reject single-frame WebP or static AVIF/HEIC images
    if (strcmp(ifmt, "webp_pipe") == 0) {
        avformat_close_input(&fmt);
        return false;
    }
    const char* dot = strrchr(path, '.');
    if (dot && (strcasecmp(dot, ".avif") == 0 ||
                strcasecmp(dot, ".heic") == 0 ||
                strcasecmp(dot, ".heif") == 0)) {
        if (fmt->streams[v_idx]->nb_frames <= 1) {
            avformat_close_input(&fmt);
            return false;
        }
    }
    if (!avcodec_find_decoder(par->codec_id)) {
        avformat_close_input(&fmt);
        return false;
    }

    if (out_w) *out_w = par->width;
    if (out_h) *out_h = par->height;
    if (out_loop_len && av_match_list(ifmt, EDL_LOOP_FORMATS, ',')) {
        *out_loop_len = edl_loop_length_from_ctx(fmt);
    }
    avformat_close_input(&fmt);
    return true;
}

// ------------------------------------------------------------------ Minimal JSON Helpers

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
        if (c == '\\' && *p) {
            char esc = *p++;
            switch (esc) {
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case '"': c = '"'; break;
                case '\\': c = '\\'; break;
                case '/': c = '/'; break;
                default: c = esc; break;
            }
        }
        if (i + 1 < out_sz) out[i++] = c;
    }
    out[i] = '\0';
    if (*p != '"') return false;
    p++;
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

static void json_escape_str(const char* src, char* dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return;
    if (!src) src = "";
    size_t o = 0;
    for (const unsigned char* p = (const unsigned char*)src; *p && o + 2 < dst_sz; p++) {
        unsigned char c = *p;
        if (c == '"' || c == '\\') {
            if (o + 3 >= dst_sz) break;
            dst[o++] = '\\';
            dst[o++] = (char)c;
        } else if (c == '\n') {
            if (o + 3 >= dst_sz) break;
            dst[o++] = '\\';
            dst[o++] = 'n';
        } else if (c == '\r') {
            if (o + 3 >= dst_sz) break;
            dst[o++] = '\\';
            dst[o++] = 'r';
        } else if (c == '\t') {
            if (o + 3 >= dst_sz) break;
            dst[o++] = '\\';
            dst[o++] = 't';
        } else if (c >= 0x20) {
            dst[o++] = (char)c;
        }
    }
    dst[o] = '\0';
}

// ------------------------------------------------------------------ Forward Declarations

static void app_request_all_redraw(App* app);
static void app_sync_pause_policy(App* app);
static bool egl_make_surfaceless_current(App* app);
static bool egl_prepare_output(App* app, VideoOutput* out);
static void gpu_still_free(App* app, GpuStill* gs);
static bool gpu_still_upload(App* app, OmStillImage* img, GpuStill* out_gs);
static void ipc_send_client_line(IpcClient* c, const char* json_line);

// ------------------------------------------------------------------ Hyprland IPC & Occlusion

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
            (!target_name || !*target_name || strcmp(name, target_name) == 0)) {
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
                (!target_name || !*target_name || strcmp(name, target_name) == 0)) {
                return p;
            }
        }
        p = json_skip_value(p);
    }
    return NULL;
}

static void hypr_apply_entry_to_output(App* app, VideoOutput* out, const char* entry) {
    const char* v_vis = json_obj_find_key(entry, "visible");
    const char* v_rects = json_obj_find_key(entry, "opaque_visible_rects");
    const char* v_state = json_obj_find_key(entry, "state");
    if (!v_vis && !v_rects && !v_state) return;

    app->hypr_plugin_active = true;
    bool was_occluded = out->hypr_occluded;

    if (v_vis) {
        out->visible_pct = strtof(v_vis, NULL);
    }

    bool occluded_by_rects = false;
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

        bool changed = (overflow != out->opaque_rects_overflow) ||
                       (!overflow && new_count != out->opaque_rect_count);
        if (!changed && !overflow) {
            for (int i = 0; i < new_count; i++) {
                if (memcmp(&new_rects[i], &out->opaque_rects[i], sizeof(RectI)) != 0) {
                    changed = true;
                    break;
                }
            }
        }
        if (changed) {
            out->opaque_rects_overflow = overflow;
            if (overflow) {
                out->opaque_rect_count = 0;
            } else {
                memcpy(out->opaque_rects, new_rects, (size_t)new_count * sizeof(RectI));
                out->opaque_rect_count = new_count;
            }
            if (out->full_init_frames < 4) out->full_init_frames = 4;
            out->need_redraw = true;
        }
        occluded_by_rects = (!overflow && new_count == 0);
    }

    bool occluded_by_state = false;
    if (v_state) {
        char st[32];
        if (json_parse_string(v_state, st, sizeof(st), NULL)) {
            if (strcmp(st, "covered") == 0 ||
                strcmp(st, "off") == 0 ||
                strcmp(st, "locked") == 0 ||
                strcmp(st, "hidden") == 0) {
                occluded_by_state = true;
            }
        }
    }

    out->hypr_occluded = occluded_by_state || occluded_by_rects;
    if (was_occluded && !out->hypr_occluded) {
        if (out->full_init_frames < 4) out->full_init_frames = 4;
        out->need_redraw = true;
    }
}

static bool hypr_refresh_ambient(App* app) {
    if (!app->hypr_sock_path[0] || app->is_preview || app->is_screensaver) return false;
    char buf[32768];
    if (!hypr_query_socket(app->hypr_sock_path, "j/ambient", buf, sizeof(buf))) {
        return false;
    }
    bool any = false;
    for (VideoOutput* out = app->outputs; out; out = out->next) {
        const char* entry = json_find_named_entry(buf, out->name);
        if (entry) {
            hypr_apply_entry_to_output(app, out, entry);
            any = true;
        }
    }
    if (any) {
        app_sync_pause_policy(app);
    }
    return any;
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

static bool hypr_event_matches_any_output(App* app, const char* rest) {
    if (!app->target_output_name[0]) return true;
    size_t len = strlen(app->target_output_name);
    return strncmp(rest, app->target_output_name, len) == 0 &&
           (rest[len] == '\0' || rest[len] == ',');
}

static void hypr_handle_event_line(App* app, const char* line) {
    if (strncmp(line, "ambient_rects>>", 15) == 0) {
        if (hypr_event_matches_any_output(app, line + 15)) {
            hypr_refresh_ambient(app);
        }
    } else if (strncmp(line, "ambient>>", 9) == 0) {
        if (hypr_event_matches_any_output(app, line + 9)) {
            hypr_refresh_ambient(app);
        }
    } else if (strncmp(line, "dpms>>", 6) == 0) {
        for (VideoOutput* out = app->outputs; out; out = out->next) {
            out->last_dpms_check = 0.0;
            bool was_off = out->dpms_off;
            out->dpms_off = om_drm_output_is_dpms_off_force(out->name);
            if (was_off && !out->dpms_off) {
                if (out->full_init_frames < 4) out->full_init_frames = 4;
                out->need_redraw = true;
            }
        }
        hypr_refresh_ambient(app);
        app_sync_pause_policy(app);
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

static bool output_should_skip_swaps(const App* app, const VideoOutput* out) {
    if (out->dpms_off) return true;
    if (!app->is_preview && !app->is_screensaver && app->hypr_plugin_active && out->hypr_occluded) {
        return true;
    }
    return false;
}

static bool output_is_hidden_for_decode(const App* app, const VideoOutput* out) {
    if (output_should_skip_swaps(app, out)) return true;
    if (!app->is_preview && !app->is_screensaver && app->hypr_plugin_active && out->visible_pct < 5.0f) {
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ Wayland Multi-Output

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

static void output_set_opaque_region(VideoOutput* out, bool want_opaque) {
    App* app = out->app;
    if (app->is_preview) want_opaque = false;
    if (out->opaque_applied && out->is_opaque == want_opaque &&
        (!want_opaque || (out->opaque_w == out->logical_w && out->opaque_h == out->logical_h))) {
        return;
    }
    if (app->compositor && out->surface) {
        struct wl_region* reg = NULL;
        if (want_opaque && out->logical_w > 0 && out->logical_h > 0) {
            reg = wl_compositor_create_region(app->compositor);
            if (reg) {
                wl_region_add(reg, 0, 0, out->logical_w, out->logical_h);
            }
        }
        wl_surface_set_opaque_region(out->surface, reg);
        if (reg) wl_region_destroy(reg);
    }
    out->opaque_applied = true;
    out->is_opaque = want_opaque;
    out->opaque_w = out->logical_w;
    out->opaque_h = out->logical_h;
}

static void output_attach_egl_if_ready(VideoOutput* out) {
    App* app = out->app;
    if (!app->egl_dpy || app->egl_dpy == EGL_NO_DISPLAY || !out->configured || !out->surface) {
        return;
    }
    if (out->buf_w <= 0 || out->buf_h <= 0) return;

    if (!out->egl_win) {
        out->egl_win = wl_egl_window_create(out->surface, out->buf_w, out->buf_h);
        if (!out->egl_win) {
            fprintf(stderr, "omarchy-ambient-video: wl_egl_window_create failed (%s)\n", out->name);
            return;
        }
        out->egl_w = out->buf_w;
        out->egl_h = out->buf_h;
    } else if (out->egl_w != out->buf_w || out->egl_h != out->buf_h) {
        wl_egl_window_resize(out->egl_win, out->buf_w, out->buf_h, 0, 0);
        out->egl_w = out->buf_w;
        out->egl_h = out->buf_h;
    }

    if (out->egl_surf == EGL_NO_SURFACE) {
        out->egl_surf = eglCreateWindowSurface(app->egl_dpy, app->egl_cfg,
                                               (EGLNativeWindowType)out->egl_win, NULL);
        if (out->egl_surf == EGL_NO_SURFACE) {
            fprintf(stderr, "omarchy-ambient-video: eglCreateWindowSurface failed (%s): 0x%x\n",
                    out->name, eglGetError());
            return;
        }
        out->swap_interval_set = false;
        out->need_redraw = true;
        out->full_init_frames = 4;
    }
}

// The output's physical pixels: what a full-resolution buffer would be.
static void output_physical_size(const VideoOutput* out, int* pw, int* ph) {
    int w, h;
    if (out->frac_scale && out->viewport && out->scale_120 > 0) {
        w = (int)(((int64_t)out->logical_w * (int64_t)out->scale_120 + 60) / 120);
        h = (int)(((int64_t)out->logical_h * (int64_t)out->scale_120 + 60) / 120);
    } else {
        int s = out->int_scale > 0 ? out->int_scale : 1;
        w = out->logical_w * s;
        h = out->logical_h * s;
    }
    *pw = w < 1 ? 1 : w;
    *ph = h < 1 ? 1 : h;
}

// The video's display size: mpv's once it reports one, the container's until then.
static void app_video_size(const App* app, int* vw, int* vh) {
    if (app->mpv_video_w > 0 && app->mpv_video_h > 0) {
        *vw = app->mpv_video_w;
        *vh = app->mpv_video_h;
    } else {
        *vw = app->probe_video_w;
        *vh = app->probe_video_h;
    }
}

// The swapchain a video alone plays in: its own size (source_res.h) where a
// viewport can scale it, else the physical size. The preview's mask needs
// every pixel.
static void output_source_buffer_size(const VideoOutput* out, int pw, int ph, int* bw, int* bh) {
    const App* app = out->app;
    *bw = pw;
    *bh = ph;
    if (!out->viewport || !app->source_res || app->is_preview || app->poster_only_mode) return;
    int vw, vh;
    app_video_size(app, &vw, &vh);
    om_source_res_buffer_size(pw, ph, vw, vh, bw, bh);
}

// A one-shot clip's crossfades last under a second: the swapchain stays the
// video's for them, rather than a full-panel one allocated for a few frames.
// So it does for a --to-still shown without a fade just before exiting.
static bool app_in_once_fade(const App* app) {
    if (!app->once) return false;
    return app->still_mode == STILL_MODE_FROM_FADE_OUT ||
           app->still_mode == STILL_MODE_TO_FADE_IN ||
           (app->eof_transition_triggered && !app->keep_open_eof);
}

// The swapchain size: the video's own while only video shows or a one-shot
// clip crossfades. Any other still (a held poster, a fade of a looping
// video) is drawn at full resolution.
static void output_desired_buffer_size(const VideoOutput* out, int pw, int ph, int* bw, int* bh) {
    const App* app = out->app;
    if (!app_in_once_fade(app) &&
        (app->still_mode != STILL_MODE_NONE || app->active_still.tex)) {
        *bw = pw;
        *bh = ph;
        return;
    }
    output_source_buffer_size(out, pw, ph, bw, bh);
}

static void output_update_geometry(VideoOutput* out) {
    if (out->logical_w <= 0 || out->logical_h <= 0 || !out->surface) return;

    int pw, ph;
    output_physical_size(out, &pw, &ph);
    out->phys_w = pw;
    out->phys_h = ph;

    // With a viewport the buffer is scaled to the logical size by the
    // compositor, whatever its size: fractional scales and source-resolution
    // swapchains alike. Without one, integer buffer scales only.
    if (out->viewport) {
        if (!out->vp_dest_set || out->vp_dest_w != out->logical_w || out->vp_dest_h != out->logical_h) {
            wp_viewport_set_destination(out->viewport, out->logical_w, out->logical_h);
            out->vp_dest_set = true;
            out->vp_dest_w = out->logical_w;
            out->vp_dest_h = out->logical_h;
        }
        if (out->applied_buffer_scale != 1) {
            wl_surface_set_buffer_scale(out->surface, 1);
            out->applied_buffer_scale = 1;
        }
    } else {
        int s = out->int_scale > 0 ? out->int_scale : 1;
        if (out->applied_buffer_scale != s) {
            wl_surface_set_buffer_scale(out->surface, s);
            out->applied_buffer_scale = s;
        }
    }

    int new_bw, new_bh;
    output_desired_buffer_size(out, pw, ph, &new_bw, &new_bh);

    if (new_bw != out->buf_w || new_bh != out->buf_h) {
        out->buf_w = new_bw;
        out->buf_h = new_bh;
        if (out->egl_win) {
            wl_egl_window_resize(out->egl_win, out->buf_w, out->buf_h, 0, 0);
            out->egl_w = out->buf_w;
            out->egl_h = out->buf_h;
        }
        out->full_init_frames = 4;
        out->need_redraw = true;
    }
    output_attach_egl_if_ready(out);
}

// Called before each frame: a swapchain follows the video's size and the
// still modes without any Wayland request while nothing changes.
static void output_refresh_buffer_policy(VideoOutput* out) {
    if (!out->viewport || out->phys_w <= 0 || out->phys_h <= 0) return;
    int bw, bh;
    output_desired_buffer_size(out, out->phys_w, out->phys_h, &bw, &bh);
    if (bw != out->buf_w || bh != out->buf_h) output_update_geometry(out);
}

static void frac_preferred_scale(void* data, struct wp_fractional_scale_v1* fs, uint32_t scale) {
    (void)fs;
    VideoOutput* out = (VideoOutput*)data;
    if (scale > 0 && scale != out->scale_120) {
        out->scale_120 = scale;
        if (out->configured) output_update_geometry(out);
    }
}

static const struct wp_fractional_scale_v1_listener frac_listener = {
    .preferred_scale = frac_preferred_scale,
};

static void layer_configure(void* data, struct zwlr_layer_surface_v1* ls,
                            uint32_t serial, uint32_t width, uint32_t height) {
    VideoOutput* out = (VideoOutput*)data;
    App* app = out->app;
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    if (width > 0) out->logical_w = (int)width;
    if (height > 0) out->logical_h = (int)height;
    if (out->logical_w <= 0) out->logical_w = app->has_preview_rect ? app->preview_rect.w : 1280;
    if (out->logical_h <= 0) out->logical_h = app->has_preview_rect ? app->preview_rect.h : 720;
    out->configured = true;
    out->need_redraw = true;
    output_update_geometry(out);
    app_sync_pause_policy(app);
}

static void layer_closed(void* data, struct zwlr_layer_surface_v1* ls) {
    (void)ls;
    VideoOutput* out = (VideoOutput*)data;
    out->closed = true;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure,
    .closed = layer_closed,
};

static void frame_done(void* data, struct wl_callback* cb, uint32_t cb_time) {
    (void)cb_time;
    VideoOutput* out = (VideoOutput*)data;
    if (cb == out->frame_cb) {
        wl_callback_destroy(cb);
        out->frame_cb = NULL;
        out->frame_pending = false;
        App* app = out->app;
        if (app->fade_started &&
            (app->still_mode == STILL_MODE_FROM_FADE_OUT ||
             app->still_mode == STILL_MODE_TO_FADE_IN)) {
            out->need_redraw = true;
        }
    }
}

static const struct wl_callback_listener frame_listener = {
    .done = frame_done,
};

static void output_create_layer_surface(App* app, VideoOutput* out) {
    if (out->surface_created || !app->compositor || !app->layer_shell) return;

    out->surface = wl_compositor_create_surface(app->compositor);
    if (!out->surface) return;
    out->surface_created = true;

    if (app->frac_mgr && app->viewporter) {
        out->frac_scale = wp_fractional_scale_manager_v1_get_fractional_scale(app->frac_mgr, out->surface);
        if (out->frac_scale) {
            wp_fractional_scale_v1_add_listener(out->frac_scale, &frac_listener, out);
        }
    }
    // Also without fractional scaling: a source-resolution swapchain is
    // scaled to the output by the viewport.
    if (app->viewporter) {
        out->viewport = wp_viewporter_get_viewport(app->viewporter, out->surface);
    }

    const char* ns = app->ns_str[0] ? app->ns_str : "omarchy-ambient-video";
    out->layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        app->layer_shell, out->surface, out->wl_output, resolve_layer_enum(app), ns);
    if (!out->layer_surface) return;

    zwlr_layer_surface_v1_add_listener(out->layer_surface, &layer_listener, out);
    zwlr_layer_surface_v1_set_exclusive_zone(out->layer_surface, -1);

    if (app->is_screensaver) {
        zwlr_layer_surface_v1_set_keyboard_interactivity(
            out->layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    } else {
        zwlr_layer_surface_v1_set_keyboard_interactivity(
            out->layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
    }

    if (app->is_preview && app->has_preview_rect) {
        zwlr_layer_surface_v1_set_anchor(out->layer_surface,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
        zwlr_layer_surface_v1_set_margin(out->layer_surface,
            app->preview_rect.y, 0, 0, app->preview_rect.x);
        zwlr_layer_surface_v1_set_size(out->layer_surface,
            (uint32_t)app->preview_rect.w, (uint32_t)app->preview_rect.h);
    } else {
        zwlr_layer_surface_v1_set_anchor(out->layer_surface,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_size(out->layer_surface, 0, 0);
    }

    if (!app->is_preview && !app->is_screensaver) {
        struct wl_region* empty_in = wl_compositor_create_region(app->compositor);
        if (empty_in) {
            wl_surface_set_input_region(out->surface, empty_in);
            wl_region_destroy(empty_in);
        }
    }

    wl_surface_commit(out->surface);
}

static bool output_matches_target(const App* app, const VideoOutput* out) {
    if (!app->target_output_name[0]) return true;
    return out->name[0] && strcmp(out->name, app->target_output_name) == 0;
}

static void output_destroy(App* app, VideoOutput* out) {
    if (!out) return;

    VideoOutput** link = &app->outputs;
    while (*link) {
        if (*link == out) {
            *link = out->next;
            app->output_count--;
            break;
        }
        link = &(*link)->next;
    }

    om_fps_label_drop(&out->fps);
    if (out->frame_cb) wl_callback_destroy(out->frame_cb);
    if (out->egl_surf != EGL_NO_SURFACE && app->egl_dpy != EGL_NO_DISPLAY) {
        if (app->current_surf == out->egl_surf) {
            egl_make_surfaceless_current(app);
        }
        eglDestroySurface(app->egl_dpy, out->egl_surf);
    }
    if (out->egl_win) wl_egl_window_destroy(out->egl_win);
    if (out->layer_surface) zwlr_layer_surface_v1_destroy(out->layer_surface);
    if (out->frac_scale) wp_fractional_scale_v1_destroy(out->frac_scale);
    if (out->viewport) wp_viewport_destroy(out->viewport);
    if (out->surface) wl_surface_destroy(out->surface);
    if (out->wl_output) wl_output_destroy(out->wl_output);
    free(out);
}

static void output_geometry_cb(void* data, struct wl_output* wlo, int32_t x, int32_t y,
                               int32_t pw, int32_t ph, int32_t sub, const char* make,
                               const char* model, int32_t tf) {
    (void)data; (void)wlo; (void)x; (void)y; (void)pw; (void)ph;
    (void)sub; (void)make; (void)model; (void)tf;
}

static void output_mode_cb(void* data, struct wl_output* wlo, uint32_t flags,
                           int32_t w, int32_t h, int32_t refresh) {
    (void)wlo; (void)w; (void)h;
    VideoOutput* out = (VideoOutput*)data;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        out->refresh_mhz = refresh;
    }
}

static void output_done_cb(void* data, struct wl_output* wlo) {
    (void)wlo;
    VideoOutput* out = (VideoOutput*)data;
    App* app = out->app;
    if (app->registry_ready && !out->surface_created && output_matches_target(app, out)) {
        output_create_layer_surface(app, out);
        hypr_refresh_ambient(app);
    }
}

static void output_scale_cb(void* data, struct wl_output* wlo, int32_t factor) {
    (void)wlo;
    VideoOutput* out = (VideoOutput*)data;
    if (factor > 0 && factor != out->int_scale) {
        out->int_scale = factor;
        if (out->configured && (!out->frac_scale || out->scale_120 == 0)) {
            output_update_geometry(out);
        }
    }
}

static void output_name_cb(void* data, struct wl_output* wlo, const char* name) {
    (void)wlo;
    VideoOutput* out = (VideoOutput*)data;
    snprintf(out->name, sizeof(out->name), "%s", name ? name : "");
    out->last_dpms_check = 0.0;
    out->dpms_off = om_drm_output_is_dpms_off_force(out->name);
}

static void output_desc_cb(void* data, struct wl_output* wlo, const char* desc) {
    (void)data; (void)wlo; (void)desc;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry_cb,
    .mode = output_mode_cb,
    .done = output_done_cb,
    .scale = output_scale_cb,
    .name = output_name_cb,
    .description = output_desc_cb,
};

// Pointer listener for --preview carousel click pass-through
static void pointer_enter(void* data, struct wl_pointer* ptr, uint32_t serial,
                          struct wl_surface* surf, wl_fixed_t sx, wl_fixed_t sy) {
    (void)data; (void)ptr; (void)serial; (void)surf; (void)sx; (void)sy;
}
static void pointer_leave(void* data, struct wl_pointer* ptr, uint32_t serial,
                          struct wl_surface* surf) {
    (void)data; (void)ptr; (void)serial; (void)surf;
}
static void pointer_motion(void* data, struct wl_pointer* ptr, uint32_t time_ms,
                           wl_fixed_t sx, wl_fixed_t sy) {
    (void)data; (void)ptr; (void)time_ms; (void)sx; (void)sy;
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
static void pointer_frame(void* data, struct wl_pointer* ptr) { (void)data; (void)ptr; }
static void pointer_axis_source(void* data, struct wl_pointer* ptr, uint32_t src) {
    (void)data; (void)ptr; (void)src;
}
static void pointer_axis_stop(void* data, struct wl_pointer* ptr, uint32_t time_ms, uint32_t axis) {
    (void)data; (void)ptr; (void)time_ms; (void)axis;
}
static void pointer_axis_discrete(void* data, struct wl_pointer* ptr, uint32_t axis, int32_t d) {
    (void)data; (void)ptr; (void)axis; (void)d;
}
static void pointer_axis_value120(void* data, struct wl_pointer* ptr, uint32_t axis, int32_t v) {
    (void)data; (void)ptr; (void)axis; (void)v;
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

static VideoOutput* output_alloc(App* app, struct wl_output* wlo, uint32_t reg_name) {
    VideoOutput* out = (VideoOutput*)calloc(1, sizeof(*out));
    if (!out) return NULL;
    out->app = app;
    out->registry_name = reg_name;
    out->wl_output = wlo;
    out->int_scale = 1;
    out->scale_120 = 0;
    out->egl_surf = EGL_NO_SURFACE;
    out->visible_pct = 100.0f;
    out->full_init_frames = 4;

    VideoOutput** tail = &app->outputs;
    while (*tail) tail = &(*tail)->next;
    *tail = out;
    app->output_count++;
    return out;
}

static void registry_global(void* data, struct wl_registry* reg, uint32_t id,
                            const char* iface, uint32_t ver) {
    App* app = (App*)data;
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        app->compositor = wl_registry_bind(reg, id, &wl_compositor_interface, ver < 4 ? ver : 4);
    } else if (strcmp(iface, wl_subcompositor_interface.name) == 0) {
        app->subcomp = wl_registry_bind(reg, id, &wl_subcompositor_interface, 1);
    } else if (strcmp(iface, wl_shm_interface.name) == 0) {
        app->shm = wl_registry_bind(reg, id, &wl_shm_interface, 1);
    } else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        app->layer_shell = wl_registry_bind(reg, id, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4);
    } else if (strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        app->frac_mgr = wl_registry_bind(reg, id, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (strcmp(iface, wp_viewporter_interface.name) == 0) {
        app->viewporter = wl_registry_bind(reg, id, &wp_viewporter_interface, 1);
    } else if (strcmp(iface, wl_seat_interface.name) == 0 && app->is_preview && !app->seat) {
        app->seat = wl_registry_bind(reg, id, &wl_seat_interface, ver < 7 ? ver : 7);
        wl_seat_add_listener(app->seat, &seat_listener, app);
    } else if (strcmp(iface, wl_output_interface.name) == 0) {
        struct wl_output* wlo = wl_registry_bind(reg, id, &wl_output_interface, ver < 4 ? ver : 4);
        if (wlo) {
            VideoOutput* out = output_alloc(app, wlo, id);
            if (out) {
                wl_output_add_listener(wlo, &output_listener, out);
            } else {
                wl_output_destroy(wlo);
            }
        }
    }
}

static void registry_global_remove(void* data, struct wl_registry* reg, uint32_t id) {
    (void)reg;
    App* app = (App*)data;
    for (VideoOutput* out = app->outputs; out; out = out->next) {
        if (out->registry_name == id) {
            output_destroy(app, out);
            app_sync_pause_policy(app);
            break;
        }
    }
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

// The largest physical output: the size a still is decoded to and a snapshot
// is taken at, whatever smaller swapchain a video plays in.
static void outputs_max_buffer_size(const App* app, int* out_w, int* out_h) {
    int mw = 0, mh = 0;
    for (const VideoOutput* o = app->outputs; o; o = o->next) {
        int w = o->phys_w > 0 ? o->phys_w : o->buf_w;
        int h = o->phys_h > 0 ? o->phys_h : o->buf_h;
        if (w > mw) mw = w;
        if (h > mh) mh = h;
    }
    if (mw <= 0) mw = 1920;
    if (mh <= 0) mh = 1080;
    *out_w = mw;
    *out_h = mh;
}

// The size a still is decoded to when it shows only during a one-shot clip's
// crossfade: the swapchain it is drawn into (see output_desired_buffer_size),
// capped.
static void fade_still_decode_size(const App* app, int* out_w, int* out_h) {
    int mw = 0, mh = 0;
    for (const VideoOutput* o = app->outputs; o; o = o->next) {
        int pw = o->phys_w > 0 ? o->phys_w : o->buf_w;
        int ph = o->phys_h > 0 ? o->phys_h : o->buf_h;
        if (pw <= 0 || ph <= 0) continue;
        int bw, bh;
        output_source_buffer_size(o, pw, ph, &bw, &bh);
        if (bw > mw) mw = bw;
        if (bh > mh) mh = bh;
    }
    if (mw <= 0 || mh <= 0) outputs_max_buffer_size(app, &mw, &mh);

    double longer = mw > mh ? mw : mh;
    double shorter = mw > mh ? mh : mw;
    double s = 1.0;
    if (longer > FADE_STILL_MAX_LONG) s = FADE_STILL_MAX_LONG / longer;
    if (shorter * s > FADE_STILL_MAX_SHORT) s = FADE_STILL_MAX_SHORT / shorter;
    if (s < 1.0) {
        mw = (int)lrint(mw * s);
        mh = (int)lrint(mh * s);
    }
    *out_w = mw < 1 ? 1 : mw;
    *out_h = mh < 1 ? 1 : mh;
}

static void app_request_all_redraw(App* app) {
    for (VideoOutput* out = app->outputs; out; out = out->next) {
        if (out->configured && !out->closed) {
            out->need_redraw = true;
        }
    }
}

// ------------------------------------------------------------------ EGL / Desktop GL 3.2+ or GLES 3.0

static const char* GLSL_HDR_DESKTOP = "#version 150\n";
static const char* GLSL_HDR_GLES3   = "#version 300 es\nprecision highp float;\n";

static const char* QUAD_VS_BODY =
    "in vec2 a_pos;\n"
    "in vec2 a_uv;\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

static const char* BLIT_FS_BODY =
    "in vec2 v_uv;\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_alpha;\n"
    "uniform vec2 u_uv_offset;\n"
    "uniform vec2 u_uv_scale;\n"
    "out vec4 o_frag;\n"
    "void main() {\n"
    "    vec2 uv = v_uv * u_uv_scale + u_uv_offset;\n"
    "    o_frag = texture(u_tex, uv) * u_alpha;\n"
    "}\n";

static const char* MASK_FS_BODY =
    "in vec2 v_uv;\n"
    "uniform vec2 u_viewport_px;\n"
    "uniform float u_skew_px;\n"
    "uniform float u_inset_px;\n"
    "out vec4 o_frag;\n"
    "void main() {\n"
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
    "    float clip = mx * my;\n"
    "    o_frag = vec4(0.0, 0.0, 0.0, clip);\n"
    "}\n";

static GLuint compile_gl_shader(GLenum type, bool is_gles, const char* body) {
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    const char* srcs[2] = { is_gles ? GLSL_HDR_GLES3 : GLSL_HDR_DESKTOP, body };
    glShaderSource(sh, 2, srcs, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(sh, sizeof(log), NULL, log);
        fprintf(stderr, "omarchy-ambient-video: shader compile error: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint link_quad_program(bool is_gles, const char* fs_body) {
    GLuint vs = compile_gl_shader(GL_VERTEX_SHADER, is_gles, QUAD_VS_BODY);
    GLuint fs = compile_gl_shader(GL_FRAGMENT_SHADER, is_gles, fs_body);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_pos");
    glBindAttribLocation(prog, 1, "a_uv");
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof(log), NULL, log);
        fprintf(stderr, "omarchy-ambient-video: shader link error: %s\n", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static bool try_create_egl_context(App* app, bool gles) {
    if (!eglBindAPI(gles ? EGL_OPENGL_ES_API : EGL_OPENGL_API)) {
        return false;
    }
    // A background covers its output: an opaque XRGB8888 surface spares the
    // compositor blending it over what is beneath. Only the preview, with its
    // slanted mask, needs alpha.
    const EGLint want_alpha = app->is_preview ? 8 : 0;
    const EGLint cfg_attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, gles ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, want_alpha,
        EGL_DEPTH_SIZE, 0,
        EGL_STENCIL_SIZE, 0,
        EGL_NONE
    };
    EGLConfig cfgs[64];
    EGLint ncfg = 0;
    if (!eglChooseConfig(app->egl_dpy, cfg_attrs, cfgs, 64, &ncfg) || ncfg < 1) {
        return false;
    }
    // EGL sorts deeper configs first and treats ALPHA_SIZE 0 as "at least 0":
    // pick an exact 8-bit RGB one with (or without) alpha, else the first.
    app->egl_cfg = cfgs[0];
    for (EGLint i = 0; i < ncfg; i++) {
        EGLint r = 0, g = 0, b = 0, a = 0;
        eglGetConfigAttrib(app->egl_dpy, cfgs[i], EGL_RED_SIZE, &r);
        eglGetConfigAttrib(app->egl_dpy, cfgs[i], EGL_GREEN_SIZE, &g);
        eglGetConfigAttrib(app->egl_dpy, cfgs[i], EGL_BLUE_SIZE, &b);
        eglGetConfigAttrib(app->egl_dpy, cfgs[i], EGL_ALPHA_SIZE, &a);
        if (r == 8 && g == 8 && b == 8 && a == want_alpha) {
            app->egl_cfg = cfgs[i];
            break;
        }
    }

    static const EGLint gl_vers[][2] = {
        {4, 6}, {4, 5}, {4, 4}, {4, 3}, {4, 2}, {4, 1}, {4, 0}, {3, 3}, {3, 2}, {0, 0}
    };
    static const EGLint es_vers[][2] = {
        {3, 0}, {0, 0}
    };
    const EGLint (*vers)[2] = gles ? es_vers : gl_vers;
    for (int i = 0; vers[i][0] > 0; i++) {
        const EGLint ctx_attrs[] = {
            EGL_CONTEXT_MAJOR_VERSION, vers[i][0],
            EGL_CONTEXT_MINOR_VERSION, vers[i][1],
            EGL_NONE
        };
        EGLContext ctx = eglCreateContext(app->egl_dpy, app->egl_cfg, EGL_NO_CONTEXT, ctx_attrs);
        if (ctx != EGL_NO_CONTEXT) {
            app->egl_ctx = ctx;
            app->is_gles = gles;
            return true;
        }
    }
    return false;
}

static bool egl_make_surfaceless_current(App* app) {
    if (!app->egl_dpy || app->egl_dpy == EGL_NO_DISPLAY || app->egl_ctx == EGL_NO_CONTEXT) {
        return false;
    }
    if (app->has_surfaceless) {
        if (eglGetCurrentContext() == app->egl_ctx && app->current_surf == EGL_NO_SURFACE) {
            return true;
        }
        if (eglMakeCurrent(app->egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, app->egl_ctx)) {
            app->current_surf = EGL_NO_SURFACE;
            return true;
        }
    }
    for (VideoOutput* out = app->outputs; out; out = out->next) {
        if (out->egl_surf != EGL_NO_SURFACE) {
            return egl_prepare_output(app, out);
        }
    }
    return false;
}

// For GL work that targets an FBO, a texture or no framebuffer at all (mpv's
// render-context update, texture uploads, snapshots): the context being
// current is enough, with whichever of our surfaces is bound. Unbinding the
// output's surface for it and binding it again to draw cost a driver flush
// and two eglMakeCurrent calls every frame; with one output now none.
// output_destroy() unbinds a surface before destroying it, so a bound
// current_surf is always one of ours.
static bool egl_ensure_current(App* app) {
    if (app->egl_ctx != EGL_NO_CONTEXT && eglGetCurrentContext() == app->egl_ctx) {
        return true;
    }
    return egl_make_surfaceless_current(app);
}

static bool egl_prepare_output(App* app, VideoOutput* out) {
    if (!out || !out->configured) return false;
    output_attach_egl_if_ready(out);
    if (out->egl_surf == EGL_NO_SURFACE) return false;

    if (out->egl_win && (out->egl_w != out->buf_w || out->egl_h != out->buf_h)) {
        wl_egl_window_resize(out->egl_win, out->buf_w, out->buf_h, 0, 0);
        out->egl_w = out->buf_w;
        out->egl_h = out->buf_h;
    }

    if (app->current_surf != out->egl_surf || eglGetCurrentContext() != app->egl_ctx) {
        if (!eglMakeCurrent(app->egl_dpy, out->egl_surf, out->egl_surf, app->egl_ctx)) {
            fprintf(stderr, "omarchy-ambient-video: eglMakeCurrent failed (%s): 0x%x\n",
                    out->name, eglGetError());
            return false;
        }
        app->current_surf = out->egl_surf;
        if (!out->swap_interval_set) {
            eglSwapInterval(app->egl_dpy, 0);
            out->swap_interval_set = true;
        }
        // Restore GL_BACK draw/read buffers after surfaceless context init (required on NVIDIA)
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (app->is_gles) {
            const GLenum back = GL_BACK;
            glDrawBuffers(1, &back);
        } else {
            glDrawBuffer(GL_BACK);
        }
        glReadBuffer(GL_BACK);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, out->buf_w, out->buf_h);
    return true;
}

static bool init_egl_and_shaders(App* app) {
    app->egl_dpy = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, app->display, NULL);
    if (app->egl_dpy == EGL_NO_DISPLAY) {
        app->egl_dpy = eglGetDisplay((EGLNativeDisplayType)app->display);
    }
    if (app->egl_dpy == EGL_NO_DISPLAY) {
        fprintf(stderr, "omarchy-ambient-video: eglGetDisplay failed\n");
        return false;
    }

    EGLint major = 0, minor = 0;
    if (!eglInitialize(app->egl_dpy, &major, &minor)) {
        fprintf(stderr, "omarchy-ambient-video: eglInitialize failed\n");
        return false;
    }

    // Prefer Desktop OpenGL 3.2+ for libmpv, fall back cleanly to OpenGL ES 3.0 (Asahi/ARM)
    if (!try_create_egl_context(app, false) && !try_create_egl_context(app, true)) {
        fprintf(stderr, "omarchy-ambient-video: no OpenGL 3.2+ or OpenGL ES 3.0 context available\n");
        return false;
    }

    for (VideoOutput* out = app->outputs; out; out = out->next) {
        output_attach_egl_if_ready(out);
    }

    if (eglMakeCurrent(app->egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, app->egl_ctx)) {
        app->has_surfaceless = true;
        app->current_surf = EGL_NO_SURFACE;
    } else {
        app->has_surfaceless = false;
        bool bound = false;
        for (VideoOutput* out = app->outputs; out; out = out->next) {
            if (egl_prepare_output(app, out)) {
                bound = true;
                break;
            }
        }
        if (!bound) {
            fprintf(stderr, "omarchy-ambient-video: eglMakeCurrent failed\n");
            return false;
        }
    }

    const char* exts = eglQueryString(app->egl_dpy, EGL_EXTENSIONS);
    if (exts) {
        if (strstr(exts, "EGL_KHR_swap_buffers_with_damage")) {
            app->swap_damage_fn = (PFNEGLSWAPBUFFERSWITHDAMAGE_FN)eglGetProcAddress("eglSwapBuffersWithDamageKHR");
        } else if (strstr(exts, "EGL_EXT_swap_buffers_with_damage")) {
            app->swap_damage_fn = (PFNEGLSWAPBUFFERSWITHDAMAGE_FN)eglGetProcAddress("eglSwapBuffersWithDamageEXT");
        }
    }

    // The blit and preview-mask programs are compiled when first needed
    // (ensure_blit_prog, ensure_mask_prog): plain video playback keeps the
    // driver's shader compiler heap out of its memory.

    // Image row 0 is top row (v=0 -> y=+1)
    static const float quad_verts[] = {
        -1.0f, -1.0f,  0.0f, 1.0f,
         1.0f, -1.0f,  1.0f, 1.0f,
        -1.0f,  1.0f,  0.0f, 0.0f,
         1.0f,  1.0f,  1.0f, 0.0f,
    };
    glGenVertexArrays(1, &app->quad_vao);
    glBindVertexArray(app->quad_vao);
    glGenBuffers(1, &app->quad_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, app->quad_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad_verts), quad_verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);
    return true;
}

// Both need the context current.
static bool ensure_blit_prog(App* app) {
    if (app->blit_prog) return true;
    if (app->blit_prog_failed) return false;
    app->blit_prog = link_quad_program(app->is_gles, BLIT_FS_BODY);
    if (!app->blit_prog) {
        app->blit_prog_failed = true;
        return false;
    }
    app->blit_u_tex       = glGetUniformLocation(app->blit_prog, "u_tex");
    app->blit_u_alpha     = glGetUniformLocation(app->blit_prog, "u_alpha");
    app->blit_u_uv_offset = glGetUniformLocation(app->blit_prog, "u_uv_offset");
    app->blit_u_uv_scale  = glGetUniformLocation(app->blit_prog, "u_uv_scale");
    return true;
}

static bool ensure_mask_prog(App* app) {
    if (app->mask_prog) return true;
    if (app->mask_prog_failed) return false;
    app->mask_prog = link_quad_program(app->is_gles, MASK_FS_BODY);
    if (!app->mask_prog) {
        app->mask_prog_failed = true;
        return false;
    }
    app->mask_u_viewport_px = glGetUniformLocation(app->mask_prog, "u_viewport_px");
    app->mask_u_skew_px     = glGetUniformLocation(app->mask_prog, "u_skew_px");
    app->mask_u_inset_px    = glGetUniformLocation(app->mask_prog, "u_inset_px");
    return true;
}

static void gpu_still_free(App* app, GpuStill* gs) {
    if (!gs) return;
    if (gs->tex) {
        if (egl_ensure_current(app)) {
            glDeleteTextures(1, &gs->tex);
        }
    }
    memset(gs, 0, sizeof(*gs));
}

static bool gpu_still_upload(App* app, OmStillImage* img, GpuStill* out_gs) {
    if (!app || !img || !img->rgba || img->width <= 0 || img->height <= 0 || !out_gs) return false;
    if (!egl_ensure_current(app)) return false;
    // Compiled here, between frames, rather than in the middle of one.
    if (!ensure_blit_prog(app)) return false;

    om_still_premultiply_rgba(img);

    GLint max_tex = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
    if (max_tex > 0 && (img->width > max_tex || img->height > max_tex)) {
        return false;
    }

    while (glGetError() != GL_NO_ERROR) {}
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img->width, img->height,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, img->rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &tex);
        return false;
    }

    gpu_still_free(app, out_gs);
    out_gs->tex = tex;
    out_gs->w = img->width;
    out_gs->h = img->height;
    out_gs->opaque = img->opaque;
    return true;
}

static void draw_still_quad(App* app, const GpuStill* gs, int dst_w, int dst_h,
                            float alpha, bool blend_over_existing) {
    if (!gs || !gs->tex || dst_w <= 0 || dst_h <= 0 || alpha <= 0.0f) return;
    if (!ensure_blit_prog(app)) return;

    float scale_u = 1.0f, scale_v = 1.0f;
    if (gs->w > 0 && gs->h > 0) {
        float src_aspect = (float)gs->w / (float)gs->h;
        float dst_aspect = (float)dst_w / (float)dst_h;
        if (dst_aspect > src_aspect) {
            scale_v = src_aspect / dst_aspect;
        } else {
            scale_u = dst_aspect / src_aspect;
        }
    }
    float off_u = (1.0f - scale_u) * 0.5f;
    float off_v = (1.0f - scale_v) * 0.5f;

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    if (!blend_over_existing) {
        float bg_a = app->is_preview ? 0.0f : 1.0f;
        glClearColor(0.0f, 0.0f, 0.0f, bg_a);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    if (blend_over_existing || !gs->opaque || alpha < 1.0f) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glDisable(GL_BLEND);
    }

    glUseProgram(app->blit_prog);
    glActiveTexture(GL_TEXTURE0);
    if (app->is_gles || epoxy_gl_version() >= 33) {
        glBindSampler(0, 0);
    }
    glBindTexture(GL_TEXTURE_2D, gs->tex);
    glUniform1i(app->blit_u_tex, 0);
    glUniform1f(app->blit_u_alpha, alpha);
    glUniform2f(app->blit_u_uv_offset, off_u, off_v);
    glUniform2f(app->blit_u_uv_scale, scale_u, scale_v);
    glBindVertexArray(app->quad_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_BLEND);
}

static void draw_preview_clip_mask(App* app, const VideoOutput* out, bool dst_is_opaque) {
    if (!app->is_preview || out->buf_w <= 0 || out->buf_h <= 0) return;
    if (!ensure_mask_prog(app)) return;

    float scale_f = out->logical_w > 0 ? (float)out->buf_w / (float)out->logical_w : 1.0f;
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    if (dst_is_opaque) {
        glBlendFuncSeparate(GL_ZERO, GL_SRC_ALPHA, GL_ONE, GL_ZERO);
    } else {
        glBlendFuncSeparate(GL_ZERO, GL_SRC_ALPHA, GL_ZERO, GL_SRC_ALPHA);
    }

    glUseProgram(app->mask_prog);
    glUniform2f(app->mask_u_viewport_px, (float)out->buf_w, (float)out->buf_h);
    glUniform1f(app->mask_u_skew_px, (float)app->preview_skew * scale_f);
    glUniform1f(app->mask_u_inset_px, 2.0f * scale_f);
    glBindVertexArray(app->quad_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_BLEND);
}

// ------------------------------------------------------------------ Async Still Decode Worker

static void* async_still_thread_fn(void* arg) {
    AsyncStillJob* job = (AsyncStillJob*)arg;
    job->ok = om_still_decode_file_cancel(job->path, job->target_w, job->target_h,
                                          &job->img, &job->cancelled);
    char c = '1';
    while (write(job->done_fd[1], &c, 1) < 0 && errno == EINTR) {}
    return NULL;
}

static void async_still_cancel_and_free(App* app) {
    if (!app->still_job) return;
    AsyncStillJob* job = app->still_job;
    app->still_job = NULL;
    atomic_store(&job->cancelled, true);
    pthread_join(job->thread, NULL);
    close(job->done_fd[0]);
    close(job->done_fd[1]);
    om_still_image_free(&job->img);
    free(job);
}

static bool async_still_start(App* app, const char* path, int fade_ms,
                              bool for_to_still_preload, bool for_battery_poster,
                              int reply_client_idx, uint64_t reply_client_gen) {
    async_still_cancel_and_free(app);

    AsyncStillJob* job = (AsyncStillJob*)calloc(1, sizeof(*job));
    if (!job) return false;
    atomic_init(&job->cancelled, false);
    if (pipe2(job->done_fd, O_CLOEXEC | O_NONBLOCK) != 0) {
        free(job);
        return false;
    }
    // The --to-still of a clip that exits after its fade is only ever seen
    // crossfading; one held under --keep-open is a wallpaper at full size.
    int mw = 0, mh = 0;
    if (for_to_still_preload && !app->keep_open_eof) {
        fade_still_decode_size(app, &mw, &mh);
    } else {
        outputs_max_buffer_size(app, &mw, &mh);
    }
    snprintf(job->path, sizeof(job->path), "%s", path);
    job->target_w = mw;
    job->target_h = mh;
    job->fade_ms = fade_ms;
    job->for_to_still_preload = for_to_still_preload;
    job->for_battery_poster = for_battery_poster;
    job->reply_client_idx = reply_client_idx;
    job->reply_client_gen = reply_client_gen;

    if (pthread_create(&job->thread, NULL, async_still_thread_fn, job) != 0) {
        close(job->done_fd[0]);
        close(job->done_fd[1]);
        free(job);
        return false;
    }
    app->still_job = job;
    return true;
}

static void reset_held_still_swaps(App* app) {
    for (VideoOutput* out = app->outputs; out; out = out->next) {
        out->held_still_swaps = 0;
        if (out->full_init_frames < 4) out->full_init_frames = 4;
    }
}

static void start_fade_to_uploaded_still(App* app, int fade_ms, bool is_battery_poster) {
    app->still_mode = (fade_ms > 0) ? STILL_MODE_TO_FADE_IN : STILL_MODE_STATIC_HELD;
    app->active_fade_ms = fade_ms;
    app->fade_started = false;
    app->battery_poster_active = is_battery_poster;
    reset_held_still_swaps(app);
    if (fade_ms <= 0) {
        app->still_paused = true;
        app_sync_pause_policy(app);
    }
    app_request_all_redraw(app);
}

// The --once clip ended: crossfade to its uploaded --to-still.
static void begin_eof_still_fade(App* app) {
    app->eof_transition_triggered = true;
    gpu_still_free(app, &app->active_still);
    app->active_still = app->preloaded_to_still;
    memset(&app->preloaded_to_still, 0, sizeof(app->preloaded_to_still));
    start_fade_to_uploaded_still(app, app->to_fade_ms, false);
}

static void async_still_reap_if_done(App* app) {
    AsyncStillJob* job = app->still_job;
    if (!job) return;

    char c = 0;
    ssize_t n = read(job->done_fd[0], &c, 1);
    if (n <= 0) return;

    app->still_job = NULL;
    pthread_join(job->thread, NULL);

    IpcClient* reply_client = NULL;
    if (job->reply_client_idx >= 0 && job->reply_client_idx < MAX_IPC_CLIENTS) {
        IpcClient* cand = &app->ipc_clients[job->reply_client_idx];
        if (cand->fd >= 0 && cand->generation == job->reply_client_gen) {
            reply_client = cand;
        }
    }

    if (job->for_to_still_preload) {
        if (job->ok && !atomic_load(&job->cancelled) &&
            gpu_still_upload(app, &job->img, &app->preloaded_to_still)) {
            if (app->mpv_eof && !app->eof_transition_triggered) begin_eof_still_fade(app);
        } else {
            // Nothing to fade to: the clip ends as one without --to-still
            // does, rather than decoding again at every wakeup.
            fprintf(stderr, "omarchy-ambient-video: warning: could not decode --to-still %s\n",
                    job->path);
            app->to_still_path[0] = '\0';
            app_request_all_redraw(app);
        }
    } else if (job->ok && !atomic_load(&job->cancelled)) {
        if (gpu_still_upload(app, &job->img, &app->active_still)) {
            // Without video underneath there is nothing to crossfade over.
            start_fade_to_uploaded_still(app, app->video_released ? 0 : job->fade_ms,
                                         job->for_battery_poster);
            if (reply_client) {
                ipc_send_client_line(reply_client, "{\"ok\":true,\"status\":\"ok\"}");
            }
        } else if (reply_client) {
            ipc_send_client_line(reply_client,
                "{\"ok\":false,\"status\":\"error\",\"error\":\"texture upload failed\"}");
        }
    } else if (reply_client) {
        ipc_send_client_line(reply_client,
            "{\"ok\":false,\"status\":\"error\",\"error\":\"still decode failed\"}");
    }

    close(job->done_fd[0]);
    close(job->done_fd[1]);
    om_still_image_free(&job->img);
    free(job);
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

// ------------------------------------------------------------------ libmpv Setup & Seamless EDL

// Apple silicon under Asahi Linux: Mesa's renderer reads "Apple M2 Pro
// (G14S B1)" (AGX, the asahi kernel driver).
static bool apple_gl(const char* vendor, const char* renderer) {
    return (vendor && (strstr(vendor, "Apple") || strstr(vendor, "Asahi"))) ||
           (renderer && (strstr(renderer, "Apple") || strstr(renderer, "AGX") || strstr(renderer, "Asahi") ||
                         strstr(renderer, "asahi")));
}

// The VAAPI driver an Apple GPU decodes through, by preference: asahi (libva
// loads it by the kernel driver's name on its own), aurora, then
// libva-v4l2-request for the stateless V4L2 decoder. NULL: none installed.
static const char* apple_va_driver(void) {
    static const char* const names[] = { "asahi", "aurora", "v4l2_request" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        char path[96];
        snprintf(path, sizeof(path), "/usr/lib/dri/%s_drv_video.so", names[i]);
        if (access(path, R_OK) == 0) return names[i];
    }
    return NULL;
}

static bool vaapi_interop_only(const char* vendor, const char* renderer) {
    return (vendor && (strstr(vendor, "Intel") || strstr(vendor, "AMD"))) ||
           (renderer && (strstr(renderer, "AMD") || strstr(renderer, "radeonsi") || strstr(renderer, "Intel"))) ||
           (apple_gl(vendor, renderer) && apple_va_driver() != NULL);
}

static bool cuda_interop_only(const char* vendor) {
    return vendor && strstr(vendor, "NVIDIA");
}

static bool nouveau_chipset_token(const char* s) {
    if (!s || s[0] != 'N' || s[1] != 'V') return false;
    s += 2;
    int digits = 0;
    while ((*s >= '0' && *s <= '9') || (*s >= 'A' && *s <= 'F')) {
        digits++;
        s++;
    }
    return (digits == 2 || digits == 3) && (*s == '\0' || *s == ' ' || *s == '(');
}

static bool nouveau_gl(const char* vendor, const char* renderer) {
    if (vendor && strstr(vendor, "nouveau")) return true;
    if (!vendor || !renderer || !strstr(vendor, "Mesa")) return false;
    if (strstr(renderer, "nouveau") || nouveau_chipset_token(renderer)) return true;
    const char* on = strstr(renderer, " on ");
    return on && nouveau_chipset_token(on + 4);
}

static const char* select_default_hwdec(const char* vendor, const char* renderer) {
    if (nouveau_gl(vendor, renderer)) return "no";
    if (vaapi_interop_only(vendor, renderer)) return "vaapi,vaapi-copy";
    if (cuda_interop_only(vendor)) return "nvdec,nvdec-copy";
    return "auto-safe";
}

static const char* select_hwdec_interop(const char* vendor, const char* renderer, const char* hwdec_ov) {
    const char* hwdec = (hwdec_ov && *hwdec_ov) ? hwdec_ov : select_default_hwdec(vendor, renderer);
    if (strcmp(hwdec, "no") == 0) return "no";
    if (vaapi_interop_only(vendor, renderer)) return "vaapi";
    if ((!hwdec_ov || !*hwdec_ov) && cuda_interop_only(vendor)) return "cuda";
    return NULL;
}

static GLsync GLAPIENTRY no_fence_sync(GLenum condition, GLbitfield flags) {
    (void)condition;
    (void)flags;
    return NULL;
}

static void* mpv_get_proc_addr(void* ctx, const char* name) {
    App* app = (App*)ctx;
    if (app->mpv_drop_fences && strcmp(name, "glFenceSync") == 0) {
        return (void*)no_fence_sync;
    }
    return (void*)eglGetProcAddress(name);
}

static void on_mpv_wakeup(void* data) {
    App* app = (App*)data;
    char c = 'w';
    ssize_t r = write(app->mpv_wakeup_pipe[1], &c, 1);
    (void)r;
}

static void on_mpv_render_update(void* data) {
    App* app = (App*)data;
    char c = 'r';
    ssize_t r = write(app->mpv_wakeup_pipe[1], &c, 1);
    (void)r;
}

static void mpv_set_opt(mpv_handle* h, const char* k, const char* v) {
    int rc = mpv_set_option_string(h, k, v);
    if (rc < 0) {
        fprintf(stderr, "omarchy-ambient-video: mpv option %s=%s failed: %s\n",
                k, v, mpv_error_string(rc));
    }
}

static void mpv_apply_extra_env_options(mpv_handle* h) {
    const char* extra = getenv("OMARCHY_AMBIENT_MPV_OPTIONS");
    if (!extra || !*extra) return;
    char* copy = strdup(extra);
    if (!copy) return;
    char* save = NULL;
    for (char* tok = strtok_r(copy, ";", &save); tok; tok = strtok_r(NULL, ";", &save)) {
        char* eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = '\0';
        mpv_set_opt(h, tok, eq + 1);
    }
    free(copy);
}

static double probe_edl_loop_length(const char* path) {
    AVFormatContext* fmt = NULL;
    AVDictionary* opts = NULL;
    av_dict_set(&opts, "format_whitelist", EDL_LOOP_FORMATS, 0);
    av_dict_set(&opts, "protocol_whitelist", "file", 0);
    if (avformat_open_input(&fmt, path, NULL, &opts) < 0) {
        av_dict_free(&opts);
        return 0.0;
    }
    av_dict_free(&opts);
    double length = edl_loop_length_from_ctx(fmt);
    avformat_close_input(&fmt);
    return length;
}

static char* build_loop_edl(const char* path, int* out_copies) {
    size_t len = strlen(path);
    char hdr[32];
    int hlen = snprintf(hdr, sizeof(hdr), "%%%zu%%", len);
    if (hlen <= 0) return NULL;
    size_t per = (size_t)hlen + len + 1u;
    int n = LOOP_EDL_COPIES;
    if ((size_t)n * per + 7u > LOOP_EDL_MAX_LEN) {
        n = (int)((LOOP_EDL_MAX_LEN - 7u) / per);
    }
    if (n < 2) return NULL;

    char* edl = (char*)malloc((size_t)n * per + 8u);
    if (!edl) return NULL;
    char* p = edl + sprintf(edl, "edl://");
    for (int i = 0; i < n; i++) {
        memcpy(p, hdr, (size_t)hlen);
        p += hlen;
        memcpy(p, path, len);
        p += len;
        *p++ = (i + 1 < n) ? ';' : '\0';
    }
    *out_copies = n;
    return edl;
}

static bool init_mpv_engine(App* app) {
    if (!egl_make_surfaceless_current(app)) return false;

    const char* vendor = (const char*)glGetString(GL_VENDOR);
    const char* renderer = (const char*)glGetString(GL_RENDERER);

    // Hybrid Intel/AMD laptop hygiene: drop LIBVA_DRIVER_NAME=nvidia when GL renders on Intel/AMD
    const char* va_drv = getenv("LIBVA_DRIVER_NAME");
    if (vaapi_interop_only(vendor, renderer) && va_drv && strcmp(va_drv, "nvidia") == 0) {
        unsetenv("LIBVA_DRIVER_NAME");
        va_drv = NULL;
    }
    // Apple silicon: libva looks for asahi_drv_video.so by the kernel
    // driver's name; any other installed driver has to be named.
    if (apple_gl(vendor, renderer) && (!va_drv || !*va_drv)) {
        const char* drv = apple_va_driver();
        if (drv && strcmp(drv, "asahi") != 0) setenv("LIBVA_DRIVER_NAME", drv, 1);
    }

    if (pipe2(app->mpv_wakeup_pipe, O_NONBLOCK | O_CLOEXEC) != 0) {
        return false;
    }

    app->mpv = mpv_create();
    if (!app->mpv) return false;

    mpv_request_log_messages(app->mpv, "error");
    mpv_set_opt(app->mpv, "vo", "libmpv");

    const char* hwdec = app->hwdec_override[0] ? app->hwdec_override
                                               : select_default_hwdec(vendor, renderer);
    mpv_set_opt(app->mpv, "hwdec", hwdec);

    const char* interop = select_hwdec_interop(vendor, renderer, app->hwdec_override);
    if (interop) {
        mpv_set_opt(app->mpv, "gpu-hwdec-interop", interop);
    }

    mpv_set_opt(app->mpv, "config", "no");
    mpv_set_opt(app->mpv, "terminal", "no");
    mpv_set_opt(app->mpv, "osc", "no");
    mpv_set_opt(app->mpv, "load-scripts", "no");
    mpv_set_opt(app->mpv, "load-auto-profiles", "no");
    mpv_set_opt(app->mpv, "load-commands", "no");
    mpv_set_opt(app->mpv, "load-console", "no");
    mpv_set_opt(app->mpv, "load-context-menu", "no");
    mpv_set_opt(app->mpv, "load-positioning", "no");
    mpv_set_opt(app->mpv, "load-select", "no");
    mpv_set_opt(app->mpv, "load-stats-overlay", "no");
    mpv_set_opt(app->mpv, "ytdl", "no");
    mpv_set_opt(app->mpv, "idle", "yes");

    mpv_set_opt(app->mpv, "sub", "no");
    mpv_set_opt(app->mpv, "sid", "no");
    mpv_set_opt(app->mpv, "audio-display", "no");
    mpv_set_opt(app->mpv, "audio-fallback-to-null", "yes");
    bool silent = app->muted || app->is_preview;
    mpv_set_opt(app->mpv, "mute", silent ? "yes" : "no");
    if (silent) {
        // Nothing would be heard: no audio decoder, no audio output opened.
        mpv_set_opt(app->mpv, "aid", "no");
        mpv_set_opt(app->mpv, "ao", "null");
    }

    mpv_set_opt(app->mpv, "profile", "fast");
    mpv_set_opt(app->mpv, "scale", "bilinear");
    mpv_set_opt(app->mpv, "cscale", "bilinear");
    mpv_set_opt(app->mpv, "interpolation", "no");
    mpv_set_opt(app->mpv, "framedrop", "no");
    mpv_set_opt(app->mpv, "panscan", "1.0");
    mpv_set_opt(app->mpv, "keep-open", "yes");
    mpv_set_opt(app->mpv, "video-sync", "audio");
    // Render SDR cleanly into our 8-bit XRGB8888 surface so Hyprland's
    // color-management shader handles SDR->HDR mapping on HDR displays.
    mpv_set_opt(app->mpv, "target-colorspace-hint", "no");

    // Low-RAM (<= 2560 MiB MemTotal) vs standard hwdec frame budget. A local
    // file needs little demuxer cache: 8 MiB holds over a second of 4K. A
    // one-shot clip lives for seconds and takes the smaller of each.
    mpv_set_opt(app->mpv, "demuxer-max-bytes", app->once ? "2MiB" : "8MiB");
    mpv_set_opt(app->mpv, "hwdec-extra-frames", (app->low_ram || app->once) ? "1" : "2");
    // The hardware decoder does the work; each software decoder thread
    // keeps its own frame contexts all the same.
    mpv_set_opt(app->mpv, "vd-lavc-threads", "2");
    mpv_set_opt(app->mpv, "demuxer-max-back-bytes", "0");
    mpv_set_opt(app->mpv, "demuxer-readahead-secs", "1");

    mpv_apply_extra_env_options(app->mpv);

    int rc = mpv_initialize(app->mpv);
    if (rc < 0) {
        fprintf(stderr, "omarchy-ambient-video: mpv_initialize failed: %s\n", mpv_error_string(rc));
        return false;
    }

    // Workaround for mpv 0.40/0.41 per-frame GLsync leak under render API
    char* ver_str = mpv_get_property_string(app->mpv, "mpv-version");
    if (ver_str) {
        int maj = -1, min = -1;
        if (sscanf(ver_str, "mpv v%d.%d", &maj, &min) != 2) {
            sscanf(ver_str, "mpv %d.%d", &maj, &min);
        }
        if (maj == 0 && (min == 40 || min == 41)) {
            app->mpv_drop_fences = true;
        }
        mpv_free(ver_str);
    }

    mpv_opengl_init_params gl_init = {
        .get_proc_address = mpv_get_proc_addr,
        .get_proc_address_ctx = app,
    };
    mpv_render_param rparams[] = {
        { MPV_RENDER_PARAM_API_TYPE, (void*)MPV_RENDER_API_TYPE_OPENGL },
        { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl_init },
        { MPV_RENDER_PARAM_WL_DISPLAY, app->display },
        { MPV_RENDER_PARAM_INVALID, NULL }
    };
    rc = mpv_render_context_create(&app->mpv_gl, app->mpv, rparams);
    if (rc < 0) {
        fprintf(stderr, "omarchy-ambient-video: mpv_render_context_create failed: %s\n",
                mpv_error_string(rc));
        return false;
    }

    mpv_render_context_set_update_callback(app->mpv_gl, on_mpv_render_update, app);
    mpv_set_wakeup_callback(app->mpv, on_mpv_wakeup, app);
    mpv_observe_property(app->mpv, 1, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(app->mpv, 2, "dwidth", MPV_FORMAT_INT64);
    mpv_observe_property(app->mpv, 3, "dheight", MPV_FORMAT_INT64);
    mpv_observe_property(app->mpv, 4, "hwdec-current", MPV_FORMAT_STRING);

    // Load media file (using 256-copy seamless EDL loop unless --once)
    char* edl = NULL;
    int copies = 1;
    double copy_len = 0.0;
    if (!app->once) {
        copy_len = app->loop_len_probed ? app->probed_loop_len
                                        : probe_edl_loop_length(app->play_media_path);
        if (copy_len > 0.0) {
            edl = build_loop_edl(app->play_media_path, &copies);
        }
    }

    mpv_set_property_string(app->mpv, "loop-file", app->once ? "no" : "inf");
    const char* cmd[] = { "loadfile", edl ? edl : app->play_media_path, "replace", NULL };
    rc = mpv_command(app->mpv, cmd);
    free(edl);
    if (rc < 0) {
        fprintf(stderr, "omarchy-ambient-video: loadfile failed: %s\n", mpv_error_string(rc));
        return false;
    }

    app->mpv_edl_copies = copies;
    app->mpv_copy_length = (copies > 1) ? copy_len : 0.0;
    app->mpv_pause_known = false;
    return true;
}

// Frees libmpv, its render context and the hardware decoder it holds open.
static void release_mpv_engine(App* app) {
    if (app->mpv_gl) {
        egl_make_surfaceless_current(app);
        mpv_render_context_set_update_callback(app->mpv_gl, NULL, NULL);
        mpv_render_context_free(app->mpv_gl);
        app->mpv_gl = NULL;
    }
    if (app->mpv) {
        mpv_set_wakeup_callback(app->mpv, NULL, NULL);
        mpv_terminate_destroy(app->mpv);
        app->mpv = NULL;
    }
    for (int i = 0; i < 2; i++) {
        if (app->mpv_wakeup_pipe[i] >= 0) close(app->mpv_wakeup_pipe[i]);
        app->mpv_wakeup_pipe[i] = -1;
    }
}

static void mpv_apply_pause(App* app, bool paused) {
    if (!app->mpv) return;
    if (app->mpv_pause_known && app->mpv_paused_actual == paused) return;
    int flag = paused ? 1 : 0;
    if (mpv_set_property(app->mpv, "pause", MPV_FORMAT_FLAG, &flag) >= 0) {
        app->mpv_paused_actual = paused;
        app->mpv_pause_known = true;
    }
}

static void app_sync_pause_policy(App* app) {
    if (app->is_preview || app->is_screensaver) {
        app->occlusion_paused = false;
    } else {
        int configured_count = 0;
        int hidden_count = 0;
        for (VideoOutput* out = app->outputs; out; out = out->next) {
            if (!out->configured || out->closed) continue;
            configured_count++;
            if (output_is_hidden_for_decode(app, out)) {
                hidden_count++;
            }
        }
        // Auto-pause decode when ALL configured outputs are hidden (< 5% visible / covered / off / locked)
        app->occlusion_paused = (configured_count > 0 && hidden_count == configured_count);
    }

    app->battery_off_paused = (!app->is_preview && !app->is_screensaver &&
                               app->on_battery && app->battery_mode == BAT_MODE_OFF);

    bool want_pause = app->poster_only_mode ||
                      app->user_paused ||
                      app->still_paused ||
                      app->occlusion_paused ||
                      app->battery_off_paused;

    bool was_paused = app->mpv_pause_known && app->mpv_paused_actual;
    mpv_apply_pause(app, want_pause);
    if (was_paused && !want_pause) {
        app_request_all_redraw(app);
    }
}

static bool mpv_drain_events_and_updates(App* app) {
    if (!app->mpv || app->mpv_wakeup_pipe[0] < 0) return false;

    char drain[128];
    while (read(app->mpv_wakeup_pipe[0], drain, sizeof(drain)) > 0) {}

    bool resized = false;
    for (;;) {
        mpv_event* ev = mpv_wait_event(app->mpv, 0.0);
        if (!ev || ev->event_id == MPV_EVENT_NONE) break;

        if (ev->event_id == MPV_EVENT_LOG_MESSAGE) {
            mpv_event_log_message* msg = (mpv_event_log_message*)ev->data;
            if (msg && msg->text && msg->log_level <= MPV_LOG_LEVEL_ERROR) {
                fprintf(stderr, "omarchy-ambient-video: mpv/%s: %s",
                        msg->prefix ? msg->prefix : "core", msg->text);
            }
        } else if (ev->event_id == MPV_EVENT_START_FILE) {
            app->mpv_file_loaded = false;
            app->mpv_has_frame = false;
            app->mpv_ready = false;
            app->mpv_eof = false;
            app->mpv_error[0] = '\0';
        } else if (ev->event_id == MPV_EVENT_FILE_LOADED) {
            app->mpv_file_loaded = true;
            app->mpv_pause_known = false;
            app_sync_pause_policy(app);
        } else if (ev->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            mpv_event_property* prop = (mpv_event_property*)ev->data;
            if (!prop || !prop->name) continue;
            if (strcmp(prop->name, "eof-reached") == 0 &&
                prop->format == MPV_FORMAT_FLAG && prop->data) {
                bool eof_now = (*(int*)prop->data) != 0;
                if (eof_now && !app->mpv_eof) {
                    app->mpv_eof = true;
                    app_request_all_redraw(app);
                } else {
                    app->mpv_eof = eof_now;
                }
            } else if (strcmp(prop->name, "dwidth") == 0) {
                int w = (prop->format == MPV_FORMAT_INT64 && prop->data && *(int64_t*)prop->data > 0)
                        ? (int)(*(int64_t*)prop->data) : 0;
                if (w != app->mpv_video_w) {
                    app->mpv_video_w = w;
                    resized = true;
                }
            } else if (strcmp(prop->name, "dheight") == 0) {
                int h = (prop->format == MPV_FORMAT_INT64 && prop->data && *(int64_t*)prop->data > 0)
                        ? (int)(*(int64_t*)prop->data) : 0;
                if (h != app->mpv_video_h) {
                    app->mpv_video_h = h;
                    resized = true;
                }
            } else if (strcmp(prop->name, "hwdec-current") == 0) {
                const char* s = (prop->format == MPV_FORMAT_STRING && prop->data && *(char**)prop->data)
                                ? *(char**)prop->data : "";
                snprintf(app->mpv_hwdec_current, sizeof(app->mpv_hwdec_current), "%s", s);
            }
        } else if (ev->event_id == MPV_EVENT_END_FILE) {
            mpv_event_end_file* ef = (mpv_event_end_file*)ev->data;
            if (ef && ef->reason == MPV_END_FILE_REASON_ERROR) {
                snprintf(app->mpv_error, sizeof(app->mpv_error), "%s", mpv_error_string(ef->error));
                fprintf(stderr, "omarchy-ambient-video: playback error: %s\n", app->mpv_error);
            }
        }
    }

    if (!app->mpv_gl) return false;
    if (!egl_ensure_current(app)) return false;

    uint64_t flags = mpv_render_context_update(app->mpv_gl);
    bool new_frame = (flags & MPV_RENDER_UPDATE_FRAME) != 0;
    if (new_frame && app->mpv_file_loaded) {
        app->mpv_has_frame = true;
    }
    if (app->mpv_has_frame && app->mpv_video_w > 0 && app->mpv_video_h > 0) {
        app->mpv_ready = true;
    }

    // Trigger --once EOF transition if eof-reached just fired
    if (app->once && app->mpv_eof && !app->eof_transition_triggered) {
        if (app->to_still_path[0]) {
            if (app->preloaded_to_still.tex) {
                begin_eof_still_fade(app);
            } else if (!app->still_job) {
                async_still_start(app, app->to_still_path, app->to_fade_ms, true, false, -1, 0);
            }
        }
    }

    // --to-still is decoded when the clip is about to end, and never while
    // the --from-still is still up: neither its RGBA nor its texture sits
    // beside the from-still's or idles through the clip. mpv is asked how
    // much is left only when the last answer says it could be time (a pause
    // just means asking again), and a clip that ends first decodes above.
    if (app->once && app->to_still_path[0] && !app->mpv_eof && !app->eof_transition_triggered &&
        !app->preloaded_to_still.tex && !app->still_job && app->mpv_ready &&
        app->still_mode == STILL_MODE_NONE && !app->active_still.tex) {
        double now = now_monotonic();
        if (now >= app->to_still_check_at) {
            double remaining = -1.0;
            if (mpv_get_property(app->mpv, "time-remaining", MPV_FORMAT_DOUBLE, &remaining) < 0) {
                app->to_still_check_at = now + 0.25;
            } else if (remaining > TO_STILL_PRELOAD_LEAD_S) {
                app->to_still_check_at = now + (remaining - TO_STILL_PRELOAD_LEAD_S);
            } else {
                async_still_start(app, app->to_still_path, app->to_fade_ms, true, false, -1, 0);
            }
        }
    }

    return new_frame || (resized && app->mpv_has_frame);
}

static bool mpv_render_to_fbo(App* app, int fbo_id, int w, int h) {
    if (!app->mpv_gl || w <= 0 || h <= 0) return false;
    mpv_opengl_fbo fbo = {
        .fbo = fbo_id,
        .w = w,
        .h = h,
        .internal_format = 0,
    };
    int flip = 1;
    int block = 0;
    mpv_render_param params[] = {
        { MPV_RENDER_PARAM_OPENGL_FBO, &fbo },
        { MPV_RENDER_PARAM_FLIP_Y, &flip },
        { MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block },
        { MPV_RENDER_PARAM_INVALID, NULL }
    };
    int rc = mpv_render_context_render(app->mpv_gl, params);
    if (rc < 0) {
        if (!app->mpv_error[0]) {
            snprintf(app->mpv_error, sizeof(app->mpv_error), "%s", mpv_error_string(rc));
        }
        return false;
    }
    return true;
}

static double mpv_current_time_pos(App* app) {
    if (!app->mpv || !app->mpv_ready) return -1.0;
    double pos = -1.0;
    if (mpv_get_property(app->mpv, "time-pos", MPV_FORMAT_DOUBLE, &pos) >= 0 && pos >= 0.0) {
        if (app->mpv_copy_length > 0.0) {
            pos = fmod(pos, app->mpv_copy_length);
            if (app->mpv_copy_length - pos < 0.001) pos = 0.0;
        }
    }
    return pos;
}

// ------------------------------------------------------------------ Composite Render & Damage Swaps

static float compute_still_alpha(App* app, double now, bool* out_fade_finished) {
    *out_fade_finished = false;
    if (app->still_mode == STILL_MODE_NONE || !app->active_still.tex) return 0.0f;
    if (app->still_mode == STILL_MODE_STATIC_HELD) return 1.0f;

    // Wait to start FROM_FADE_OUT until frame 1 (or base_poster) is ready
    bool base_ready = app->poster_only_mode ? (app->base_poster.tex != 0) : app->mpv_has_frame;
    if (app->still_mode == STILL_MODE_FROM_FADE_OUT && !base_ready) {
        return 1.0f;
    }

    if (!app->fade_started) {
        app->fade_started = true;
        app->fade_start_time = now;
    }
    if (app->active_fade_ms <= 0) {
        *out_fade_finished = true;
        return (app->still_mode == STILL_MODE_TO_FADE_IN) ? 1.0f : 0.0f;
    }

    double elapsed_ms = (now - app->fade_start_time) * 1000.0;
    if (elapsed_ms >= (double)app->active_fade_ms) {
        *out_fade_finished = true;
        return (app->still_mode == STILL_MODE_TO_FADE_IN) ? 1.0f : 0.0f;
    }

    float t = clamp01f((float)(elapsed_ms / (double)app->active_fade_ms));
    return (app->still_mode == STILL_MODE_TO_FADE_IN) ? t : (1.0f - t);
}

// Renders current visual scene into bound framebuffer (fbo_id = 0 for window, or >0 for snapshot).
// Returns true if content was drawn; sets *out_drew_video and *out_opaque.
static bool render_composite_target(App* app, int fbo_id, int w, int h, double now,
                                    bool* out_drew_video, bool* out_opaque,
                                    bool* out_drew_full_held_still) {
    *out_drew_video = false;
    *out_opaque = true;
    *out_drew_full_held_still = false;

    bool fade_finished = false;
    float still_alpha = compute_still_alpha(app, now, &fade_finished);
    bool base_ready = app->poster_only_mode ? (app->base_poster.tex != 0) : app->mpv_has_frame;

    // Case 1: Still completely covers the screen (alpha == 1.0), skip video draw!
    if (app->active_still.tex && still_alpha >= 0.9999f &&
        (app->still_mode == STILL_MODE_STATIC_HELD ||
         (app->still_mode == STILL_MODE_FROM_FADE_OUT && !base_ready) ||
         (app->still_mode == STILL_MODE_TO_FADE_IN && fade_finished))) {
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo_id);
        glViewport(0, 0, w, h);
        draw_still_quad(app, &app->active_still, w, h, 1.0f, false);
        *out_opaque = app->active_still.opaque;
        if (app->still_mode == STILL_MODE_STATIC_HELD ||
            (app->still_mode == STILL_MODE_TO_FADE_IN && fade_finished)) {
            *out_drew_full_held_still = true;
        }
        return true;
    }

    // Case 2: Base video (or 4K poster fallback) + optional fading still overlay
    if (app->poster_only_mode) {
        if (!app->base_poster.tex) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo_id);
        glViewport(0, 0, w, h);
        draw_still_quad(app, &app->base_poster, w, h, 1.0f, false);
        *out_opaque = app->base_poster.opaque;
    } else {
        if (!app->mpv_has_frame) {
            // Do not swap a black buffer before frame 1 arrives
            return false;
        }
        if (!mpv_render_to_fbo(app, fbo_id, w, h)) return false;
        *out_drew_video = true;
        *out_opaque = true;
    }

    if (app->active_still.tex && still_alpha > 0.0f) {
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo_id);
        glViewport(0, 0, w, h);
        draw_still_quad(app, &app->active_still, w, h, still_alpha, true);
    }
    return true;
}

static int build_output_damage_rects(const App* app, const VideoOutput* out, EGLint* dmg_out) {
    bool in_crossfade = (app->still_mode == STILL_MODE_FROM_FADE_OUT ||
                         app->still_mode == STILL_MODE_TO_FADE_IN);
    if (app->is_preview || app->is_screensaver || !app->hypr_plugin_active ||
        !app->swap_damage_fn || in_crossfade || out->full_init_frames > 0 ||
        out->opaque_rects_overflow || out->opaque_rect_count <= 0 ||
        out->opaque_rect_count > MAX_DAMAGE_RECTS ||
        out->logical_w <= 0 || out->logical_h <= 0) {
        return 0;
    }

    double sx = (double)out->buf_w / (double)out->logical_w;
    double sy = (double)out->buf_h / (double)out->logical_h;
    int n_dmg = 0;

    for (int i = 0; i < out->opaque_rect_count; i++) {
        const RectI* r = &out->opaque_rects[i];
        int bx1 = (int)floor((double)r->x * sx);
        int by1 = (int)floor((double)r->y * sy);
        int bx2 = (int)ceil((double)(r->x + r->w) * sx);
        int by2 = (int)ceil((double)(r->y + r->h) * sy);
        if (bx1 < 0) bx1 = 0;
        if (by1 < 0) by1 = 0;
        if (bx2 > out->buf_w) bx2 = out->buf_w;
        if (by2 > out->buf_h) by2 = out->buf_h;
        int bw = bx2 - bx1;
        int bh = by2 - by1;
        if (bw <= 0 || bh <= 0) continue;

        // Invert from Wayland top-left to EGL/GL bottom-left coordinates
        dmg_out[n_dmg * 4 + 0] = bx1;
        dmg_out[n_dmg * 4 + 1] = out->buf_h - by2;
        dmg_out[n_dmg * 4 + 2] = bw;
        dmg_out[n_dmg * 4 + 3] = bh;
        n_dmg++;
    }
    return n_dmg;
}

static void render_pending_outputs(App* app, double now) {
    bool any_video_swapped = false;
    bool fade_finished = false;
    (void)compute_still_alpha(app, now, &fade_finished);

    for (VideoOutput* out = app->outputs; out; out = out->next) {
        if (!out->configured || out->closed || !out->need_redraw || out->frame_pending) {
            continue;
        }

        // Pre-swap DRM DPMS check so Mesa never blocks on a blanked connector
        // (cached sysfs fds, re-read at most every 500 ms: drm_dpms.h)
        bool was_dpms_off = out->dpms_off;
        out->dpms_off = om_drm_output_is_dpms_off(out->name);
        out->last_dpms_check = now;
        if (was_dpms_off != out->dpms_off) {
            app_sync_pause_policy(app);
        }

        if (output_should_skip_swaps(app, out)) {
            out->need_redraw = false;
            continue;
        }

        output_refresh_buffer_policy(out);
        if (!egl_prepare_output(app, out)) {
            continue;
        }

        bool drew_video = false;
        bool is_opaque = true;
        bool drew_held_still = false;
        if (!render_composite_target(app, 0, out->buf_w, out->buf_h, now,
                                     &drew_video, &is_opaque, &drew_held_still)) {
            continue;
        }

        if (app->is_preview) {
            draw_preview_clip_mask(app, out, is_opaque);
            is_opaque = false;
        }

        // Re-check DRM DPMS right before swap in case connector blanked during
        // GL render (free within the 500 ms the cached answer holds)
        if (om_drm_output_is_dpms_off(out->name)) {
            out->dpms_off = true;
            app_sync_pause_policy(app);
            continue;
        }

        bool actively_fading = app->fade_started &&
                               (app->still_mode == STILL_MODE_FROM_FADE_OUT ||
                                app->still_mode == STILL_MODE_TO_FADE_IN);
        bool video_running = (!app->poster_only_mode && app->mpv_has_frame &&
                              !app->still_paused && !app->user_paused &&
                              !app->battery_off_paused);
        bool want_frame_cb = video_running || actively_fading;
        if (want_frame_cb && !out->frame_cb) {
            out->frame_cb = wl_surface_frame(out->surface);
            if (out->frame_cb) {
                wl_callback_add_listener(out->frame_cb, &frame_listener, out);
                out->frame_pending = true;
            }
        }

        output_set_opaque_region(out, is_opaque);
        if (!app->is_preview)
            om_fps_label_frame(&out->fps, app->compositor, app->subcomp, app->shm, out->surface, out->logical_h, now);

        EGLint dmg[MAX_DAMAGE_RECTS * 4];
        int n_dmg = build_output_damage_rects(app, out, dmg);
        if (out->full_init_frames > 0) out->full_init_frames--;

        EGLBoolean swapped;
        if (n_dmg > 0 && app->swap_damage_fn) {
            swapped = app->swap_damage_fn(app->egl_dpy, out->egl_surf, dmg, n_dmg);
        } else {
            swapped = eglSwapBuffers(app->egl_dpy, out->egl_surf);
        }

        if (!swapped) {
            if (out->frame_cb) {
                wl_callback_destroy(out->frame_cb);
                out->frame_cb = NULL;
            }
            out->frame_pending = false;
            continue;
        }

        out->swap_count++;
        if (drew_held_still) out->held_still_swaps++;
        out->need_redraw = actively_fading;
        if (drew_video) any_video_swapped = true;
    }

    if (any_video_swapped && app->mpv_gl) {
        mpv_render_context_report_swap(app->mpv_gl);
    }

    // Finalize completed fades once presented
    if (fade_finished) {
        if (app->still_mode == STILL_MODE_FROM_FADE_OUT) {
            gpu_still_free(app, &app->active_still);
            app->still_mode = STILL_MODE_NONE;
            app->fade_started = false;
            for (VideoOutput* out = app->outputs; out; out = out->next) {
                if (out->full_init_frames < 2) out->full_init_frames = 2;
            }
            app_request_all_redraw(app);
        } else if (app->still_mode == STILL_MODE_TO_FADE_IN) {
            bool all_visible_presented = true;
            for (VideoOutput* out = app->outputs; out; out = out->next) {
                if (!out->configured || out->closed || output_should_skip_swaps(app, out)) continue;
                if (out->held_still_swaps == 0) {
                    all_visible_presented = false;
                    out->need_redraw = true;
                }
            }
            if (all_visible_presented) {
                app->still_mode = STILL_MODE_STATIC_HELD;
                app->fade_started = false;
                app->still_paused = true;
                app_sync_pause_policy(app);
            }
        }
    }

    // The --once clip's --to-still covers every visible output (after its
    // fade, or at once with --to-fade-ms 0): the video is never shown again.
    // Without --keep-open the process is done; with it, the still is all
    // that stays, so libmpv and its hardware decoder go.
    if (app->once && app->eof_transition_triggered && !app->eof_still_settled &&
        app->still_mode == STILL_MODE_STATIC_HELD) {
        bool all_visible_presented = true;
        for (VideoOutput* out = app->outputs; out; out = out->next) {
            if (!out->configured || out->closed || output_should_skip_swaps(app, out)) continue;
            if (out->held_still_swaps == 0) {
                all_visible_presented = false;
                out->need_redraw = true;
            }
        }
        if (all_visible_presented) {
            app->eof_still_settled = true;
            if (!app->keep_open_eof) {
                wl_display_flush(app->display);
                g_quit = 1;
            } else {
                release_mpv_engine(app);
                app->video_released = true;
#ifdef __GLIBC__
                malloc_trim(0);
#endif
                // The held still is drawn into a full-size swapchain.
                app_request_all_redraw(app);
            }
        }
    }

    // One-shot --once without --to-still: once EOF is reached and final frame is presented, exit cleanly
    if (app->once && app->mpv_eof && !app->to_still_path[0] &&
        app->still_mode == STILL_MODE_NONE) {
        if (app->keep_open_eof) {
            if (!app->still_paused) {
                app->still_paused = true;
                app_sync_pause_policy(app);
            }
        } else {
            wl_display_flush(app->display);
            g_quit = 1;
        }
    }
}

// ------------------------------------------------------------------ Snapshot (Offscreen FBO -> Private PPM)

static bool save_live_snapshot_ppm(App* app, const char* out_path) {
    if (!out_path || out_path[0] != '/') return false;

    struct stat lst;
    if (lstat(out_path, &lst) == 0) {
        if (S_ISLNK(lst.st_mode) || !S_ISREG(lst.st_mode)) return false;
    }

    if (!egl_ensure_current(app)) return false;

    int w = 0, h = 0;
    outputs_max_buffer_size(app, &w, &h);
    if (w <= 0 || h <= 0) return false;

    GLuint tex = 0, fbo = 0;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);

    bool ok = false;
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        bool drew_video = false, is_opaque = true, drew_held = false;
        if (render_composite_target(app, (int)fbo, w, h, now_monotonic(),
                                    &drew_video, &is_opaque, &drew_held)) {
            size_t npx = (size_t)w * (size_t)h;
            uint8_t* rgba = (uint8_t*)malloc(npx * 4u);
            uint8_t* rgb = (uint8_t*)malloc(npx * 3u);
            if (rgba && rgb) {
                while (glGetError() != GL_NO_ERROR) {}
                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                glPixelStorei(GL_PACK_ALIGNMENT, 4);
                glPixelStorei(GL_PACK_ROW_LENGTH, 0);
                glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
                glPixelStorei(GL_PACK_SKIP_ROWS, 0);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);

                if (glGetError() == GL_NO_ERROR) {
                    // GL row 0 is bottom-left; flip vertically to top-down PPM P6
                    for (int y = 0; y < h; y++) {
                        const uint8_t* srow = rgba + (size_t)(h - 1 - y) * (size_t)w * 4u;
                        uint8_t* drow = rgb + (size_t)y * (size_t)w * 3u;
                        for (int x = 0; x < w; x++) {
                            drow[x * 3 + 0] = srow[x * 4 + 0];
                            drow[x * 3 + 1] = srow[x * 4 + 1];
                            drow[x * 3 + 2] = srow[x * 4 + 2];
                        }
                    }

                    char tmp_path[PATH_MAX + 32];
                    if (snprintf(tmp_path, sizeof(tmp_path), "%s.tmp-XXXXXX", out_path) < (int)sizeof(tmp_path)) {
                        int fd = mkstemp(tmp_path);
                        if (fd >= 0) {
                            (void)fchmod(fd, 0600);
                            FILE* fp = fdopen(fd, "wb");
                            if (fp) {
                                size_t total_rgb = npx * 3u;
                                if (fprintf(fp, "P6\n%d %d\n255\n", w, h) > 0 &&
                                    fwrite(rgb, 1, total_rgb, fp) == total_rgb &&
                                    fflush(fp) == 0) {
                                    ok = true;
                                }
                                if (fclose(fp) != 0) ok = false;
                                if (ok && rename(tmp_path, out_path) != 0) ok = false;
                            } else {
                                close(fd);
                            }
                            if (!ok) unlink(tmp_path);
                        }
                    }
                }
            }
            free(rgba);
            free(rgb);
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (tex) glDeleteTextures(1, &tex);
    app->current_surf = EGL_NO_SURFACE;
    return ok;
}

// ------------------------------------------------------------------ Control Unix Socket IPC

static bool ipc_init(App* app) {
    app->ipc_listen_fd = -1;
    for (int i = 0; i < MAX_IPC_CLIENTS; i++) {
        app->ipc_clients[i].fd = -1;
    }
    if (!app->socket_path[0]) return true;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(app->socket_path) >= sizeof(addr.sun_path)) {
        fprintf(stderr, "omarchy-ambient-video: --socket path too long\n");
        return false;
    }

    char parent[PATH_MAX];
    snprintf(parent, sizeof(parent), "%s", app->socket_path);
    char* slash = strrchr(parent, '/');
    if (slash && slash != parent) {
        *slash = '\0';
        om_mkdir_p(parent);
    }

    struct stat st;
    if (lstat(app->socket_path, &st) == 0) {
        if (S_ISSOCK(st.st_mode)) {
            unlink(app->socket_path);
        } else {
            fprintf(stderr, "omarchy-ambient-video: refusing to overwrite non-socket %s\n",
                    app->socket_path);
            return false;
        }
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        fprintf(stderr, "omarchy-ambient-video: socket() failed: %s\n", strerror(errno));
        return false;
    }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", app->socket_path);

    mode_t old_mask = umask(0077);
    int brc = bind(fd, (struct sockaddr*)&addr, sizeof(addr));
    umask(old_mask);
    if (brc != 0) {
        fprintf(stderr, "omarchy-ambient-video: bind(%s) failed: %s\n",
                app->socket_path, strerror(errno));
        close(fd);
        return false;
    }
    (void)chmod(app->socket_path, 0600);

    if (listen(fd, MAX_IPC_CLIENTS) != 0) {
        fprintf(stderr, "omarchy-ambient-video: listen(%s) failed: %s\n",
                app->socket_path, strerror(errno));
        close(fd);
        unlink(app->socket_path);
        return false;
    }

    app->ipc_listen_fd = fd;
    app->ipc_bound = true;
    app->ipc_next_gen = 1;
    return true;
}

static void ipc_close_client(IpcClient* c) {
    if (c->fd >= 0) {
        close(c->fd);
        c->fd = -1;
    }
    c->len = 0;
}

static void ipc_cleanup(App* app) {
    for (int i = 0; i < MAX_IPC_CLIENTS; i++) {
        ipc_close_client(&app->ipc_clients[i]);
    }
    if (app->ipc_listen_fd >= 0) {
        close(app->ipc_listen_fd);
        app->ipc_listen_fd = -1;
    }
    if (app->ipc_bound && app->socket_path[0]) {
        unlink(app->socket_path);
        app->ipc_bound = false;
    }
}

static void ipc_send_client_line(IpcClient* c, const char* json_line) {
    if (!c || c->fd < 0 || !json_line) return;
    struct iovec iov[2] = {
        { .iov_base = (void*)json_line, .iov_len = strlen(json_line) },
        { .iov_base = (void*)"\n",      .iov_len = 1 }
    };
    struct msghdr hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.msg_iov = iov;
    hdr.msg_iovlen = 2;
    (void)sendmsg(c->fd, &hdr, MSG_NOSIGNAL);
}

static void ipc_accept_pending(App* app) {
    if (app->ipc_listen_fd < 0) return;
    for (;;) {
        int cfd = accept4(app->ipc_listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) break;

        int slot = -1;
        for (int i = 0; i < MAX_IPC_CLIENTS; i++) {
            if (app->ipc_clients[i].fd < 0) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            close(cfd);
            continue;
        }
        app->ipc_clients[slot].fd = cfd;
        app->ipc_clients[slot].generation = app->ipc_next_gen++;
        app->ipc_clients[slot].len = 0;
    }
}

static void ipc_handle_line(App* app, int client_idx, const char* line) {
    IpcClient* c = &app->ipc_clients[client_idx];
    const char* root = json_skip_ws(line);
    if (!*root) return;
    if (*root != '{') {
        ipc_send_client_line(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"invalid json\"}");
        return;
    }

    const char* v_cmd = json_obj_find_key(root, "cmd");
    char cmd[64];
    if (!v_cmd || !json_parse_string(v_cmd, cmd, sizeof(cmd), NULL)) {
        ipc_send_client_line(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"missing cmd\"}");
        return;
    }

    if (strcmp(cmd, "snapshot") == 0) {
        const char* v_path = json_obj_find_key(root, "path");
        char snap_path[PATH_MAX];
        if (!v_path || !json_parse_string(v_path, snap_path, sizeof(snap_path), NULL) ||
            snap_path[0] != '/') {
            ipc_send_client_line(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"invalid absolute path\"}");
            return;
        }
        if (save_live_snapshot_ppm(app, snap_path)) {
            char esc[PATH_MAX * 2];
            char reply[PATH_MAX * 2 + 128];
            json_escape_str(snap_path, esc, sizeof(esc));
            snprintf(reply, sizeof(reply), "{\"ok\":true,\"status\":\"ok\",\"path\":\"%s\"}", esc);
            ipc_send_client_line(c, reply);
        } else {
            ipc_send_client_line(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"snapshot failed\"}");
        }
    } else if (strcmp(cmd, "fade-to-still") == 0) {
        const char* v_path = json_obj_find_key(root, "path");
        char img_path[PATH_MAX];
        if (!v_path || !json_parse_string(v_path, img_path, sizeof(img_path), NULL) ||
            img_path[0] != '/' || !om_file_is_ready(img_path) || access(img_path, R_OK) != 0) {
            ipc_send_client_line(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"invalid image path\"}");
            return;
        }
        int ms = 350;
        const char* v_ms = json_obj_find_key(root, "ms");
        if (v_ms) {
            char* endp = NULL;
            long parsed = strtol(v_ms, &endp, 10);
            if (endp != v_ms && parsed >= 0 && parsed <= 10000) {
                ms = (int)parsed;
            }
        }
        if (!async_still_start(app, img_path, ms, false, false, client_idx, c->generation)) {
            ipc_send_client_line(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"failed to start decode\"}");
        }
    } else if (strcmp(cmd, "pause") == 0) {
        app->user_paused = true;
        app_sync_pause_policy(app);
        ipc_send_client_line(c, "{\"ok\":true,\"status\":\"ok\",\"paused\":true}");
    } else if (strcmp(cmd, "resume") == 0) {
        app->user_paused = false;
        if (app->still_paused && !app->battery_poster_active && !app->video_released) {
            app->still_paused = false;
            if (app->active_still.tex) {
                app->still_mode = STILL_MODE_FROM_FADE_OUT;
                app->active_fade_ms = app->fade_ms;
                app->fade_started = false;
            } else {
                app->still_mode = STILL_MODE_NONE;
            }
        }
        app_sync_pause_policy(app);
        app_request_all_redraw(app);
        ipc_send_client_line(c, "{\"ok\":true,\"status\":\"ok\",\"paused\":false}");
    } else if (strcmp(cmd, "status") == 0) {
        int cfg_outs = 0, vis_outs = 0, mw = 0, mh = 0, pw = 0, ph = 0;
        uint64_t swaps = 0;
        for (const VideoOutput* out = app->outputs; out; out = out->next) {
            swaps += out->swap_count;
            if (!out->configured || out->closed) continue;
            cfg_outs++;
            if (!output_is_hidden_for_decode(app, out)) vis_outs++;
            if (out->buf_w > mw) mw = out->buf_w;
            if (out->buf_h > mh) mh = out->buf_h;
            if (out->phys_w > pw) pw = out->phys_w;
            if (out->phys_h > ph) ph = out->phys_h;
        }
        char esc_media[PATH_MAX * 2];
        char esc_hwdec[128];
        json_escape_str(app->orig_media_path, esc_media, sizeof(esc_media));
        json_escape_str(app->mpv_hwdec_current[0] ? app->mpv_hwdec_current : "no",
                        esc_hwdec, sizeof(esc_hwdec));

        bool eff_paused = app->poster_only_mode ||
                          (app->mpv_pause_known && app->mpv_paused_actual);
        bool ready = app->poster_only_mode ? (app->base_poster.tex != 0) : app->mpv_ready;
        char reply[PATH_MAX * 2 + 1024];
        snprintf(reply, sizeof(reply),
                 "{\"ok\":true,\"status\":\"ok\",\"media\":\"%s\",\"ready\":%s,"
                 "\"paused\":%s,\"user_paused\":%s,\"occlusion_paused\":%s,\"still_paused\":%s,"
                 "\"poster_only\":%s,\"eof\":%s,\"hwdec\":\"%s\",\"low_ram\":%s,"
                 "\"outputs\":%d,\"visible_outputs\":%d,\"max_width\":%d,\"max_height\":%d,"
                 "\"phys_width\":%d,\"phys_height\":%d,"
                 "\"video_width\":%d,\"video_height\":%d,\"time_pos\":%.3f,\"swaps\":%" PRIu64 "}",
                 esc_media,
                 ready ? "true" : "false",
                 eff_paused ? "true" : "false",
                 app->user_paused ? "true" : "false",
                 app->occlusion_paused ? "true" : "false",
                 app->still_paused ? "true" : "false",
                 app->poster_only_mode ? "true" : "false",
                 app->mpv_eof ? "true" : "false",
                 esc_hwdec,
                 app->low_ram ? "true" : "false",
                 cfg_outs, vis_outs, mw, mh, pw, ph,
                 app->mpv_video_w, app->mpv_video_h,
                 mpv_current_time_pos(app),
                 swaps);
        ipc_send_client_line(c, reply);
    } else if (strcmp(cmd, "quit") == 0) {
        ipc_send_client_line(c, "{\"ok\":true,\"status\":\"ok\"}");
        g_quit = 1;
    } else {
        ipc_send_client_line(c, "{\"ok\":false,\"status\":\"error\",\"error\":\"unknown cmd\"}");
    }
}

static void ipc_drain_client(App* app, int idx) {
    IpcClient* c = &app->ipc_clients[idx];
    if (c->fd < 0) return;

    for (;;) {
        if (c->len >= sizeof(c->buf) - 1u) {
            c->len = 0;
        }
        ssize_t n = recv(c->fd, c->buf + c->len, sizeof(c->buf) - 1u - c->len, 0);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            ipc_close_client(c);
            return;
        }
        if (n == 0) {
            if (c->len > 0) {
                c->buf[c->len] = '\0';
                ipc_handle_line(app, idx, c->buf);
            }
            ipc_close_client(c);
            return;
        }
        c->len += (size_t)n;
        c->buf[c->len] = '\0';

        char* start = c->buf;
        char* nl;
        while ((nl = strchr(start, '\n')) != NULL) {
            *nl = '\0';
            if (nl > start && nl[-1] == '\r') nl[-1] = '\0';
            ipc_handle_line(app, idx, start);
            start = nl + 1;
            if (c->fd < 0) return;
        }
        size_t rem = c->len - (size_t)(start - c->buf);
        if (rem > 0 && start != c->buf) {
            memmove(c->buf, start, rem);
        }
        c->len = rem;
    }
}

// ------------------------------------------------------------------ Timer & Battery Helpers

static void arm_timer_ms(int tfd, int ms) {
    if (tfd < 0) return;
    struct itimerspec its;
    memset(&its, 0, sizeof(its));
    if (ms > 0) {
        its.it_value.tv_sec = ms / 1000;
        its.it_value.tv_nsec = (long)(ms % 1000) * 1000000L;
    }
    timerfd_settime(tfd, 0, &its, NULL);
}

static int compute_swap_fps_cap(const App* app) {
    int cap = app->user_fps;
    if (app->on_battery && app->battery_mode == BAT_MODE_20FPS) {
        cap = (cap > 0 && cap < 20) ? cap : 20;
    }
    if (app->is_preview) {
        int pv = (app->on_battery && app->battery_mode == BAT_MODE_20FPS) ? 20 : 30;
        cap = (cap > 0 && cap < pv) ? cap : pv;
    }
    return cap;
}

static void refresh_battery_policy(App* app, double now) {
    if (!app->has_charger || (now - app->last_battery_check) < 5.0) return;
    bool hc = false, ob = false;
    probe_power_supplies(app->power_supplies_path, &hc, &ob);
    bool changed = (ob != app->on_battery);
    app->has_charger = hc;
    app->on_battery = ob;
    app->last_battery_check = now;
    if (!changed) return;

    if (!app->is_preview && !app->is_screensaver && app->battery_mode == BAT_MODE_POSTER &&
        !app->poster_only_mode) {
        // A one-shot clip that reached its --to-still has no video left to stop.
        if (app->on_battery && !app->battery_poster_active && !app->eof_transition_triggered) {
            char poster_png[PATH_MAX];
            if (om_transcode_extract_poster(app->orig_media_path, poster_png, sizeof(poster_png))) {
                async_still_start(app, poster_png, 350, false, true, -1, 0);
            }
        } else if (!app->on_battery && app->battery_poster_active) {
            app->battery_poster_active = false;
            app->still_paused = false;
            if (app->active_still.tex) {
                app->still_mode = STILL_MODE_FROM_FADE_OUT;
                app->active_fade_ms = 350;
                app->fade_started = false;
            } else {
                app->still_mode = STILL_MODE_NONE;
            }
            app_request_all_redraw(app);
        }
    }
    app_sync_pause_policy(app);
}

// ------------------------------------------------------------------ Usage & Main

static void print_usage(FILE* out) {
    fprintf(out,
        "Usage: omarchy-ambient-video [options] <media-path>\n"
        "  --check <path>          Validate playable video/GIF container headlessly\n"
        "  --prepare-gif <gif>     Transcode/cache GIF -> MP4 and print cached .mp4 path\n"
        "  --extract-poster <path> Extract/cache 1st-frame PNG poster and print .png path\n"
        "  --poster <out.png>      Extract 1st-frame PNG poster directly to <out.png>\n"
        "  --output <name>         Target single Wayland output (default: all outputs)\n"
        "  --layer <layer>         bottom | background | overlay | top\n"
        "  --namespace <ns>        Layer surface namespace (default: omarchy-ambient-video)\n"
        "  --preview [<skew>]      Slanted carousel live preview mode\n"
        "  --preview-rect x,y,w,h  Preview box in logical pixels (or OMARCHY_AMBIENT_RECT)\n"
        "  --screensaver           Screensaver overlay mode with exclusive keyboard\n"
        "  --from-still <path>     Fade out outgoing still smoothly over incoming video\n"
        "  --fade-ms <ms>          Fade-out duration for --from-still (default: 300)\n"
        "  --once                  Play clip once (holding final frame at EOF)\n"
        "  --keep-open             With --once, stay resident holding final frame at EOF\n"
        "  --mute                  Mute audio track\n"
        "  --to-still <path>       With --once, fade smoothly into <path> at EOF\n"
        "  --to-fade-ms <ms>       Fade-in duration for --to-still at EOF (default: 750)\n"
        "  --socket <path>         Control Unix socket path for JSON-lines IPC\n"
        "  --allow-4k              Allow 4K video decode even if MemAvailable < 400 MiB\n"
        "  --hwdec <mode>          Override vendor hwdec (or OMARCHY_AMBIENT_HWDEC)\n"
        "  --fps <N|auto>          Frame rate cap (1..240 or auto)\n"
        "  --on-battery <mode>     full | 20fps | poster | off\n"
        "  -h, --help              Show this help\n");
}

static bool copy_file_atomic(const char* src_path, const char* dst_path) {
    int sfd = open(src_path, O_RDONLY | O_CLOEXEC);
    if (sfd < 0) return false;

    char tmp[PATH_MAX + 32];
    if (snprintf(tmp, sizeof(tmp), "%s.part-XXXXXX", dst_path) >= (int)sizeof(tmp)) {
        close(sfd);
        return false;
    }
    int dfd = mkstemp(tmp);
    if (dfd < 0) {
        close(sfd);
        return false;
    }
    (void)fchmod(dfd, 0644);

    uint8_t buf[32768];
    bool ok = true;
    for (;;) {
        ssize_t r = read(sfd, buf, sizeof(buf));
        if (r < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        if (r == 0) break;
        size_t off = 0;
        while (off < (size_t)r) {
            ssize_t w = write(dfd, buf + off, (size_t)r - off);
            if (w < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            off += (size_t)w;
        }
        if (!ok) break;
    }
    close(sfd);
    if (close(dfd) != 0) ok = false;
    if (ok && rename(tmp, dst_path) != 0) ok = false;
    if (!ok) unlink(tmp);
    return ok;
}

int main(int argc, char** argv) {
    // Startup hygiene BEFORE Wayland/EGL/driver threads
    setenv("CUDA_DISABLE_PERF_BOOST", "1", 0);
#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 2);
    mallopt(M_TRIM_THRESHOLD, 0);
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
#endif

    App app;
    memset(&app, 0, sizeof(app));
    app.egl_dpy = EGL_NO_DISPLAY;
    app.egl_ctx = EGL_NO_CONTEXT;
    app.current_surf = EGL_NO_SURFACE;
    app.mpv_wakeup_pipe[0] = -1;
    app.mpv_wakeup_pipe[1] = -1;
    app.hypr_fd = -1;
    app.ipc_listen_fd = -1;
    app.timer_fd = -1;
    app.fade_ms = 300;
    app.to_fade_ms = 750;
    app.low_ram = om_sys_is_low_ram();
    app.source_res = strcmp(env_or("OMARCHY_AMBIENT_SOURCE_RES", "1"), "0") != 0;

    // Environment defaults
    snprintf(app.target_output_name, sizeof(app.target_output_name), "%s",
             env_or("OMARCHY_AMBIENT_OUTPUT", ""));
    if (strcmp(env_or("OMARCHY_AMBIENT_PLACEMENT", "background"), "screensaver") == 0) {
        app.is_screensaver = true;
    }
    snprintf(app.layer_str, sizeof(app.layer_str), "%s", env_or("OMARCHY_AMBIENT_LAYER", ""));
    snprintf(app.ns_str, sizeof(app.ns_str), "%s", env_or("OMARCHY_AMBIENT_NAMESPACE", ""));
    snprintf(app.hwdec_override, sizeof(app.hwdec_override), "%s", env_or("OMARCHY_AMBIENT_HWDEC", ""));
    snprintf(app.power_supplies_path, sizeof(app.power_supplies_path), "%s",
             env_or("OMARCHY_AMBIENT_POWER_SUPPLIES", "/sys/class/power_supply"));
    app.user_fps = parse_fps_str(env_or("OMARCHY_AMBIENT_FPS",
                                        env_or("OMARCHY_AMBIENT_SETTING_FPS", "auto")));

    const char* bat_env = env_or("OMARCHY_AMBIENT_ON_BATTERY", "full");
    if (strcmp(bat_env, "20fps") == 0) app.battery_mode = BAT_MODE_20FPS;
    else if (strcmp(bat_env, "poster") == 0 || strcmp(bat_env, "battery_poster") == 0) app.battery_mode = BAT_MODE_POSTER;
    else if (strcmp(bat_env, "off") == 0) app.battery_mode = BAT_MODE_OFF;
    else app.battery_mode = BAT_MODE_FULL;

    if (parse_rect_str(getenv("OMARCHY_AMBIENT_RECT"), &app.preview_rect)) {
        app.has_preview_rect = true;
    }

    bool mode_check = false;
    bool mode_prepare_gif = false;
    bool mode_extract_poster = false;
    const char* direct_poster_out = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--check") == 0) {
            mode_check = true;
            if (i + 1 < argc && argv[i + 1][0] != '-' && !app.input_arg) {
                app.input_arg = argv[++i];
            }
        } else if (strcmp(argv[i], "--prepare-gif") == 0) {
            mode_prepare_gif = true;
            if (i + 1 < argc && argv[i + 1][0] != '-' && !app.input_arg) {
                app.input_arg = argv[++i];
            }
        } else if (strcmp(argv[i], "--extract-poster") == 0) {
            mode_extract_poster = true;
            if (i + 1 < argc && argv[i + 1][0] != '-' && !app.input_arg) {
                app.input_arg = argv[++i];
            }
        } else if (strcmp(argv[i], "--poster") == 0 && i + 1 < argc) {
            direct_poster_out = argv[++i];
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            snprintf(app.target_output_name, sizeof(app.target_output_name), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--layer") == 0 && i + 1 < argc) {
            snprintf(app.layer_str, sizeof(app.layer_str), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--namespace") == 0 && i + 1 < argc) {
            snprintf(app.ns_str, sizeof(app.ns_str), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--preview") == 0) {
            app.is_preview = true;
            int sk = 0;
            if (i + 1 < argc && parse_strict_int(argv[i + 1], &sk)) {
                i++;
                if (sk < -200) sk = -200;
                if (sk > 200) sk = 200;
                app.preview_skew = sk;
            }
        } else if (strcmp(argv[i], "--preview-rect") == 0 && i + 1 < argc) {
            if (!parse_rect_str(argv[++i], &app.preview_rect)) {
                fprintf(stderr, "omarchy-ambient-video: invalid --preview-rect\n");
                return 2;
            }
            app.has_preview_rect = true;
        } else if (strcmp(argv[i], "--screensaver") == 0) {
            app.is_screensaver = true;
        } else if (strcmp(argv[i], "--from-still") == 0 && i + 1 < argc) {
            snprintf(app.from_still_path, sizeof(app.from_still_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--fade-ms") == 0 && i + 1 < argc) {
            int ms = 300;
            if (!parse_strict_int(argv[++i], &ms) || ms < 0 || ms > 10000) {
                fprintf(stderr, "omarchy-ambient-video: invalid --fade-ms\n");
                return 2;
            }
            app.fade_ms = ms;
        } else if (strcmp(argv[i], "--once") == 0) {
            app.once = true;
        } else if (strcmp(argv[i], "--keep-open") == 0) {
            app.keep_open_eof = true;
        } else if (strcmp(argv[i], "--mute") == 0) {
            app.muted = true;
        } else if (strcmp(argv[i], "--to-still") == 0 && i + 1 < argc) {
            snprintf(app.to_still_path, sizeof(app.to_still_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--to-fade-ms") == 0 && i + 1 < argc) {
            int ms = 750;
            if (!parse_strict_int(argv[++i], &ms) || ms < 0 || ms > 10000) {
                fprintf(stderr, "omarchy-ambient-video: invalid --to-fade-ms\n");
                return 2;
            }
            app.to_fade_ms = ms;
        } else if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
            snprintf(app.socket_path, sizeof(app.socket_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--allow-4k") == 0) {
            app.allow_4k = true;
        } else if (strcmp(argv[i], "--hwdec") == 0 && i + 1 < argc) {
            snprintf(app.hwdec_override, sizeof(app.hwdec_override), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
            app.user_fps = parse_fps_str(argv[++i]);
        } else if (strcmp(argv[i], "--on-battery") == 0 && i + 1 < argc) {
            const char* m = argv[++i];
            if (strcmp(m, "20fps") == 0) app.battery_mode = BAT_MODE_20FPS;
            else if (strcmp(m, "poster") == 0 || strcmp(m, "battery_poster") == 0) app.battery_mode = BAT_MODE_POSTER;
            else if (strcmp(m, "off") == 0) app.battery_mode = BAT_MODE_OFF;
            else app.battery_mode = BAT_MODE_FULL;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "omarchy-ambient-video: unknown option %s\n", argv[i]);
            print_usage(stderr);
            return 2;
        } else if (!app.input_arg) {
            app.input_arg = argv[i];
        } else {
            fprintf(stderr, "omarchy-ambient-video: unexpected argument %s\n", argv[i]);
            return 2;
        }
    }

    if (!app.input_arg || !*app.input_arg) {
        print_usage(stderr);
        return 2;
    }

    // Headless CLI modes (zero Wayland/EGL dependency)
    if (mode_check) {
        return probe_media_container(app.input_arg, NULL, NULL, NULL, NULL) ? 0 : 1;
    }
    if (mode_prepare_gif) {
        char out_mp4[PATH_MAX];
        if (!om_transcode_prepare_gif(app.input_arg, out_mp4, sizeof(out_mp4))) {
            return 1;
        }
        printf("%s\n", out_mp4);
        return 0;
    }
    if (mode_extract_poster) {
        char out_png[PATH_MAX];
        if (!om_transcode_extract_poster(app.input_arg, out_png, sizeof(out_png))) {
            return 1;
        }
        printf("%s\n", out_png);
        return 0;
    }
    if (direct_poster_out) {
        char cached_png[PATH_MAX];
        if (!om_transcode_extract_poster(app.input_arg, cached_png, sizeof(cached_png))) {
            return 1;
        }
        char dir_copy[PATH_MAX];
        snprintf(dir_copy, sizeof(dir_copy), "%s", direct_poster_out);
        char* slash = strrchr(dir_copy, '/');
        if (slash && slash != dir_copy) {
            *slash = '\0';
            om_mkdir_p(dir_copy);
        }
        return copy_file_atomic(cached_png, direct_poster_out) ? 0 : 1;
    }

    // Validate & probe media container (and measure its EDL loop in the same open)
    int media_w = 0, media_h = 0;
    bool media_is_gif = false;
    double media_loop_len = 0.0;
    if (!probe_media_container(app.input_arg, &media_w, &media_h, &media_is_gif,
                               app.once ? NULL : &media_loop_len)) {
        fprintf(stderr, "omarchy-ambient-video: invalid or unsupported video/GIF: %s\n", app.input_arg);
        return 1;
    }
    snprintf(app.orig_media_path, sizeof(app.orig_media_path), "%s", app.input_arg);
    app.probe_video_w = media_w;
    app.probe_video_h = media_h;

    if (media_is_gif) {
        if (!om_transcode_prepare_gif(app.orig_media_path, app.play_media_path,
                                      sizeof(app.play_media_path))) {
            fprintf(stderr, "omarchy-ambient-video: failed to prepare GIF: %s\n", app.orig_media_path);
            return 1;
        }
    } else {
        snprintf(app.play_media_path, sizeof(app.play_media_path), "%s", app.orig_media_path);
        app.loop_len_probed = !app.once;
        app.probed_loop_len = media_loop_len;
    }

    // 4K low-MemAvailable (< 400 MiB) guard -> clean fallback to cached poster
    bool is_4k = (media_w >= 3840 || media_h >= 2160 ||
                  (int64_t)media_w * (int64_t)media_h > 2560LL * 1600LL);
    uint64_t avail_kb = om_sys_mem_available_kb();
    char poster_fallback_path[PATH_MAX] = {0};
    if (is_4k && !app.allow_4k && avail_kb > 0 && avail_kb < (400ULL * 1024ULL)) {
        fprintf(stderr,
                "omarchy-ambient-video: MemAvailable=%llu MiB (< 400 MiB); refusing 4K decode (%dx%d), "
                "falling back to cached poster\n",
                (unsigned long long)(avail_kb / 1024ULL), media_w, media_h);
        if (!om_transcode_extract_poster(app.orig_media_path, poster_fallback_path,
                                         sizeof(poster_fallback_path))) {
            fprintf(stderr, "omarchy-ambient-video: failed to extract fallback poster\n");
            return 1;
        }
        app.poster_only_mode = true;
    }

    // Signals & self-pipe
    if (pipe2(g_sig_pipe, O_NONBLOCK | O_CLOEXEC) != 0) {
        fprintf(stderr, "omarchy-ambient-video: pipe2 failed\n");
        return 1;
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    if (!ipc_init(&app)) {
        close(g_sig_pipe[0]);
        close(g_sig_pipe[1]);
        return 1;
    }

    probe_power_supplies(app.power_supplies_path, &app.has_charger, &app.on_battery);
    app.last_battery_check = now_monotonic();

    // 1. Connect to Wayland and bind globals + outputs
    app.display = wl_display_connect(NULL);
    if (!app.display) {
        fprintf(stderr, "omarchy-ambient-video: cannot connect to Wayland display\n");
        ipc_cleanup(&app);
        close(g_sig_pipe[0]);
        close(g_sig_pipe[1]);
        return 1;
    }
    app.registry = wl_display_get_registry(app.display);
    wl_registry_add_listener(app.registry, &registry_listener, &app);
    wl_display_roundtrip(app.display);
    wl_display_roundtrip(app.display); // receive wl_output.name/scale

    if (!app.compositor || !app.layer_shell) {
        fprintf(stderr, "omarchy-ambient-video: compositor lacks wl_compositor or zwlr_layer_shell_v1\n");
        ipc_cleanup(&app);
        wl_display_disconnect(app.display);
        close(g_sig_pipe[0]);
        close(g_sig_pipe[1]);
        return 1;
    }

    app.registry_ready = true;
    int created_surfaces = 0;
    for (VideoOutput* out = app.outputs; out; out = out->next) {
        if (output_matches_target(&app, out)) {
            output_create_layer_surface(&app, out);
            created_surfaces++;
        }
    }
    // Fallback if compositor advertised no matching named output (e.g. unnamed/virtual output)
    if (created_surfaces == 0) {
        VideoOutput* fallback = output_alloc(&app, NULL, 0);
        if (fallback) {
            snprintf(fallback->name, sizeof(fallback->name), "%s",
                     app.target_output_name[0] ? app.target_output_name : "default");
            output_create_layer_surface(&app, fallback);
            created_surfaces = 1;
        }
    }

    // Wait until at least one created surface configures so we know real output buffer sizes
    for (;;) {
        bool any_cfg = false;
        bool any_alive = false;
        for (VideoOutput* out = app.outputs; out; out = out->next) {
            if (!out->surface_created || out->closed) continue;
            any_alive = true;
            if (out->configured) any_cfg = true;
        }
        if (any_cfg || !any_alive || g_quit) break;
        if (wl_display_dispatch(app.display) < 0) {
            fprintf(stderr, "omarchy-ambient-video: Wayland connection lost during configure\n");
            g_quit = 1;
            break;
        }
    }

    int exit_code = 0;
    if (g_quit) goto shutdown;

    // 2. Initialize single shared EGL context + GL/GLES shaders
    if (!init_egl_and_shaders(&app)) {
        exit_code = 1;
        goto shutdown;
    }

    int max_bw = 1920, max_bh = 1080;
    outputs_max_buffer_size(&app, &max_bw, &max_bh);

    // 3. Load optional --from-still transition image BEFORE starting video so frame 0 shows it
    if (app.from_still_path[0]) {
        // A one-shot clip fades out of it in its own, smaller swapchain.
        int from_w = max_bw, from_h = max_bh;
        if (app.once) fade_still_decode_size(&app, &from_w, &from_h);
        OmStillImage from_img;
        if (om_still_decode_file(app.from_still_path, from_w, from_h, &from_img)) {
            if (gpu_still_upload(&app, &from_img, &app.active_still)) {
                app.still_mode = STILL_MODE_FROM_FADE_OUT;
                app.active_fade_ms = app.fade_ms;
                app.fade_started = false;
            }
            om_still_image_free(&from_img);
#ifdef __GLIBC__
            // The decoded RGBA lives on in the texture: hand its pages back.
            malloc_trim(0);
#endif
        } else {
            fprintf(stderr, "omarchy-ambient-video: warning: could not decode --from-still %s\n",
                    app.from_still_path);
        }
    }

    // 4. Initialize poster fallback OR single-decode libmpv engine
    if (app.poster_only_mode) {
        OmStillImage pimg;
        if (!om_still_decode_file(poster_fallback_path, max_bw, max_bh, &pimg) ||
            !gpu_still_upload(&app, &pimg, &app.base_poster)) {
            om_still_image_free(&pimg);
            fprintf(stderr, "omarchy-ambient-video: failed to upload fallback poster\n");
            exit_code = 1;
            goto shutdown;
        }
        om_still_image_free(&pimg);
#ifdef __GLIBC__
        malloc_trim(0);
#endif
    } else {
        if (!init_mpv_engine(&app)) {
            exit_code = 1;
            goto shutdown;
        }
    }

    // 5. Connect to Hyprland socket2 + query initial j/ambient occlusion & rects
    hypr_init(&app);
    app_sync_pause_policy(&app);

    // Trigger immediate battery_poster if started on battery with BAT_MODE_POSTER
    if (!app.is_preview && !app.is_screensaver && app.on_battery &&
        app.battery_mode == BAT_MODE_POSTER && !app.poster_only_mode) {
        char poster_png[PATH_MAX];
        if (om_transcode_extract_poster(app.orig_media_path, poster_png, sizeof(poster_png))) {
            async_still_start(&app, poster_png, 0, false, true, -1, 0);
        }
    }

    app.timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (app.timer_fd < 0) {
        fprintf(stderr, "omarchy-ambient-video: timerfd_create failed\n");
        exit_code = 1;
        goto shutdown;
    }

    app.start_time = now_monotonic();
    app_request_all_redraw(&app);
    render_pending_outputs(&app, app.start_time);

    // 6. Event-driven poll loop (0% CPU when all outputs occluded or static still held)
    int wl_fd = wl_display_get_fd(app.display);
    bool throttle_waiting = false;

    while (!g_quit) {
        // Reap any closed outputs; exit if all target surfaces were closed by compositor
        bool any_surface_alive = false;
        for (VideoOutput* out = app.outputs; out; ) {
            VideoOutput* next = out->next;
            if (out->closed) {
                output_destroy(&app, out);
            } else if (out->surface_created) {
                any_surface_alive = true;
            }
            out = next;
        }
        if (!any_surface_alive && app.output_count == 0) break;

        double now = now_monotonic();
        refresh_battery_policy(&app, now);

        // Re-check DRM DPMS periodically on blanked outputs when no Hyprland socket2 event fires
        for (VideoOutput* out = app.outputs; out; out = out->next) {
            if (out->dpms_off && (now - out->last_dpms_check) >= 0.5) {
                out->last_dpms_check = now;
                if (!om_drm_output_is_dpms_off_force(out->name)) {
                    out->dpms_off = false;
                    if (out->full_init_frames < 4) out->full_init_frames = 4;
                    out->need_redraw = true;
                    app_sync_pause_policy(&app);
                }
            }
        }

        if (!throttle_waiting) {
            bool had_redraw = false;
            for (const VideoOutput* out = app.outputs; out; out = out->next) {
                if (out->configured && !out->closed && out->need_redraw && !out->frame_pending) {
                    had_redraw = true;
                    break;
                }
            }
            if (had_redraw) {
                render_pending_outputs(&app, now);
                if (g_quit) break;

                int fps_cap = compute_swap_fps_cap(&app);
                bool in_fade = (app.still_mode == STILL_MODE_FROM_FADE_OUT ||
                                app.still_mode == STILL_MODE_TO_FADE_IN);
                if (fps_cap > 0 && !in_fade) {
                    int period_ms = (int)lrint(1000.0 / (double)fps_cap);
                    if (period_ms < 4) period_ms = 4;
                    arm_timer_ms(app.timer_fd, period_ms);
                    throttle_waiting = true;
                } else {
                    arm_timer_ms(app.timer_fd, 0);
                }
            }
        }

        while (wl_display_prepare_read(app.display) != 0) {
            if (wl_display_dispatch_pending(app.display) < 0) {
                g_quit = 1;
                break;
            }
        }
        if (g_quit) break;

        bool wl_want_write = false;
        if (wl_display_flush(app.display) < 0) {
            if (errno == EAGAIN) {
                wl_want_write = true;
            } else {
                wl_display_cancel_read(app.display);
                break;
            }
        }

        struct pollfd pfds[8 + MAX_IPC_CLIENTS];
        nfds_t nfds = 0;

        int idx_sig = (int)nfds;
        pfds[nfds++] = (struct pollfd){ .fd = g_sig_pipe[0], .events = POLLIN };

        int idx_wl = (int)nfds;
        pfds[nfds++] = (struct pollfd){
            .fd = wl_fd,
            .events = (short)(POLLIN | (wl_want_write ? POLLOUT : 0))
        };

        int idx_tm = (int)nfds;
        pfds[nfds++] = (struct pollfd){ .fd = app.timer_fd, .events = POLLIN };

        int idx_mpv = -1;
        if (app.mpv_wakeup_pipe[0] >= 0) {
            idx_mpv = (int)nfds;
            pfds[nfds++] = (struct pollfd){ .fd = app.mpv_wakeup_pipe[0], .events = POLLIN };
        }

        int idx_hypr = -1;
        if (app.hypr_fd >= 0) {
            idx_hypr = (int)nfds;
            pfds[nfds++] = (struct pollfd){ .fd = app.hypr_fd, .events = POLLIN };
        }

        int idx_job = -1;
        if (app.still_job) {
            idx_job = (int)nfds;
            pfds[nfds++] = (struct pollfd){ .fd = app.still_job->done_fd[0], .events = POLLIN };
        }

        int idx_in = -1;
        if (app.is_preview) {
            idx_in = (int)nfds;
            pfds[nfds++] = (struct pollfd){ .fd = STDIN_FILENO, .events = POLLIN | POLLHUP | POLLERR };
        }

        int idx_ipc_srv = -1;
        if (app.ipc_listen_fd >= 0) {
            idx_ipc_srv = (int)nfds;
            pfds[nfds++] = (struct pollfd){ .fd = app.ipc_listen_fd, .events = POLLIN };
        }

        int ipc_client_pfd[MAX_IPC_CLIENTS];
        for (int i = 0; i < MAX_IPC_CLIENTS; i++) {
            if (app.ipc_clients[i].fd >= 0) {
                ipc_client_pfd[i] = (int)nfds;
                pfds[nfds++] = (struct pollfd){ .fd = app.ipc_clients[i].fd, .events = POLLIN };
            } else {
                ipc_client_pfd[i] = -1;
            }
        }

        // Only wake periodically if an output is DPMS-off without Hyprland socket2
        bool any_dpms_off = false;
        for (const VideoOutput* out = app.outputs; out; out = out->next) {
            if (out->dpms_off) { any_dpms_off = true; break; }
        }
        int timeout_ms = (any_dpms_off && app.hypr_fd < 0) ? 500 : -1;

        int pr = poll(pfds, nfds, timeout_ms);
        if (pr < 0) {
            wl_display_cancel_read(app.display);
            if (errno == EINTR) continue;
            break;
        }

        if (pfds[idx_wl].revents & POLLIN) {
            if (wl_display_read_events(app.display) < 0) break;
            if (wl_display_dispatch_pending(app.display) < 0) break;
        } else {
            wl_display_cancel_read(app.display);
            if (pfds[idx_wl].revents & (POLLHUP | POLLERR)) break;
        }

        if (pfds[idx_sig].revents & POLLIN) {
            char sink[32];
            while (read(g_sig_pipe[0], sink, sizeof(sink)) > 0) {}
            break;
        }

        if (pfds[idx_tm].revents & POLLIN) {
            uint64_t exp = 0;
            ssize_t r = read(app.timer_fd, &exp, sizeof(exp));
            (void)r;
            throttle_waiting = false;
        }

        if (idx_hypr >= 0 && (pfds[idx_hypr].revents & (POLLIN | POLLHUP | POLLERR))) {
            hypr_drain_socket2(&app);
        }

        if (idx_job >= 0 && (pfds[idx_job].revents & (POLLIN | POLLHUP | POLLERR))) {
            async_still_reap_if_done(&app);
        }

        if (idx_mpv >= 0 && (pfds[idx_mpv].revents & POLLIN)) {
            if (mpv_drain_events_and_updates(&app)) {
                app_request_all_redraw(&app);
            }
        }

        if (idx_ipc_srv >= 0 && (pfds[idx_ipc_srv].revents & POLLIN)) {
            ipc_accept_pending(&app);
        }

        for (int i = 0; i < MAX_IPC_CLIENTS; i++) {
            int pidx = ipc_client_pfd[i];
            if (pidx >= 0 && (pfds[pidx].revents & (POLLIN | POLLHUP | POLLERR))) {
                ipc_drain_client(&app, i);
            }
        }

        if (idx_in >= 0 && (pfds[idx_in].revents & (POLLIN | POLLHUP | POLLERR))) {
            char sink[256];
            ssize_t r = read(STDIN_FILENO, sink, sizeof(sink));
            if (r <= 0) break; // Carousel closed stdin -> exit cleanly
        }
    }

shutdown:
    async_still_cancel_and_free(&app);
    ipc_cleanup(&app);

    if (app.timer_fd >= 0) close(app.timer_fd);
    if (app.hypr_fd >= 0) close(app.hypr_fd);

    release_mpv_engine(&app);

    if (app.egl_dpy != EGL_NO_DISPLAY) {
        if (egl_make_surfaceless_current(&app)) {
            if (app.base_poster.tex) glDeleteTextures(1, &app.base_poster.tex);
            if (app.active_still.tex) glDeleteTextures(1, &app.active_still.tex);
            if (app.preloaded_to_still.tex) glDeleteTextures(1, &app.preloaded_to_still.tex);
            if (app.quad_vbo) glDeleteBuffers(1, &app.quad_vbo);
            if (app.quad_vao) glDeleteVertexArrays(1, &app.quad_vao);
            if (app.blit_prog) glDeleteProgram(app.blit_prog);
            if (app.mask_prog) glDeleteProgram(app.mask_prog);
        }
    }

    while (app.outputs) {
        output_destroy(&app, app.outputs);
    }

    if (app.egl_dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(app.egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (app.egl_ctx != EGL_NO_CONTEXT) eglDestroyContext(app.egl_dpy, app.egl_ctx);
        eglTerminate(app.egl_dpy);
        eglReleaseThread();
    }

    if (app.pointer) wl_pointer_destroy(app.pointer);
    if (app.seat) wl_seat_destroy(app.seat);
    if (app.frac_mgr) wp_fractional_scale_manager_v1_destroy(app.frac_mgr);
    if (app.viewporter) wp_viewporter_destroy(app.viewporter);
    if (app.layer_shell) zwlr_layer_shell_v1_destroy(app.layer_shell);
    if (app.compositor) wl_compositor_destroy(app.compositor);
    if (app.registry) wl_registry_destroy(app.registry);
    if (app.display) wl_display_disconnect(app.display);

    if (g_sig_pipe[0] >= 0) close(g_sig_pipe[0]);
    if (g_sig_pipe[1] >= 0) close(g_sig_pipe[1]);
    return exit_code;
}
