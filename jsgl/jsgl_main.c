#include "jsgl.h"

#include "../svg/theme.h"
#include "../svg/fps_hud.h"
#include "fractional-scale-v1-client.h"
#include "viewporter-client.h"
#include "wlr-layer-shell-unstable-v1-client.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <jsc/jsc.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#include <xkbcommon/xkbcommon.h>

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>
#ifdef __linux__
#include <linux/sched.h>
#include <linux/sched/types.h>
#endif

extern char **environ;

static volatile sig_atomic_t g_quit = 0;
static volatile sig_atomic_t g_resumed = 0;
static void on_sig(int sig) { (void)sig; g_quit = 1; }
static void on_sigcont(int sig) { (void)sig; g_resumed = 1; }

double jsgl_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

void jsgl_log_exception(JSContextRef ctx, JSValueRef exc, const char *where) {
    if (!exc) return;
    char *msg = jsgl_val_to_cstr(ctx, exc);
    char *stack = NULL;
    if (JSValueIsObject(ctx, exc)) {
        JSValueRef sv = jsgl_get_prop(ctx, (JSObjectRef)exc, "stack");
        if (sv && !JSValueIsUndefined(ctx, sv)) stack = jsgl_val_to_cstr(ctx, sv);
    }
    fprintf(stderr, "omarchy-ambient-jsgl [%s]: %s\n", where ? where : "js", msg);
    if (stack && stack[0]) fprintf(stderr, "%s\n", stack);
    free(stack);
    free(msg);
}

/* ---- Global host state ---- */

typedef struct {
    uint32_t id;
    struct wl_output *wl;
    char name[64];
} JsglOutputSlot;

typedef struct {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct wp_viewporter *viewporter;
    struct wp_fractional_scale_manager_v1 *frac_mgr;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct wl_keyboard *keyboard;
    JsglOutputSlot outputs[16];
    int output_count;
    struct wl_output *target_output;
    uint32_t target_output_id;
    char target_output_name[64];

    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer_surface;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *frac_scale;
    struct wl_egl_window *egl_win;
    struct wl_callback *frame_cb;

    EGLDisplay egl_dpy;
    EGLConfig egl_cfg;
    EGLContext egl_ctx;
    EGLSurface egl_surf;

    struct xkb_context *xkb_ctx;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;

    int logical_w, logical_h;
    int buf_w, buf_h;
    double scale;
    double eff_scale;
    bool configured;
    int unacked_frames;
    uint32_t pcore_uclamp;
    bool screensaver;
    bool vibes_mode;
    bool deferred_kb_on_demand;
    bool no_cap;
    int target_fps;
    int effective_fps;
    bool on_battery;
    char pause_mode[32];
    char battery_mode[32];
    char source_name[128];
    double t0_ms;

    JSGlobalContextRef js;
    JsglGlContext *gl;
    JSObjectRef gl_js_obj;
    JSObjectRef gl_canvas;
    JSObjectRef ptr_dispatch_fn;
    JSObjectRef key_dispatch_fn;
    JSObjectRef wheel_dispatch_fn;
    JsglPage page;
    OmTheme theme;
    OmFpsHud fps_hud;
    bool shader_trimmed;
    char storage_path[PATH_MAX];

    /* Probation (Gate B) & fallback */
    uint64_t frame_no;
    size_t native_churn_bytes;
    double last_trim_ms;
    bool probation_passed;
    bool tripwire_hit;
    char tripwire_reason[160];
    char fallback_bin[PATH_MAX];
    char fallback_preload[PATH_MAX];
    char stamp_path[PATH_MAX];
    int orig_argc;
    char **orig_argv;

    /* Live theme inotify + Worker eventfd */
    int theme_ifd;
    int worker_efd;

    int bench_frames;
    char dump_frame_path[PATH_MAX];
} Host;

static Host g_host;

uint64_t jsgl_host_frame_no(void) { return g_host.frame_no; }

void jsgl_host_tripwire(const char *reason) {
    g_host.tripwire_hit = true;
    if (reason && !g_host.tripwire_reason[0]) {
        snprintf(g_host.tripwire_reason, sizeof(g_host.tripwire_reason), "%s", reason);
    }
}

void jsgl_host_note_native_churn(size_t bytes) {
    g_host.native_churn_bytes += bytes;
}

/* ---- Telemetry helpers (/proc/self/smaps_rollup + fdinfo GEM) ---- */

static void read_self_memory(double *pss_mib, double *anon_mib, double *file_mib,
                             double *gem_mib, double *gem_net_mib) {
    *pss_mib = *anon_mib = *file_mib = *gem_mib = 0.0;
    if (gem_net_mib) *gem_net_mib = 0.0;
    FILE *f = fopen("/proc/self/smaps_rollup", "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            long kb = 0;
            if (sscanf(line, "Pss: %ld kB", &kb) == 1) *pss_mib = kb / 1024.0;
            else if (sscanf(line, "Pss_Anon: %ld kB", &kb) == 1) *anon_mib = kb / 1024.0;
            else if (sscanf(line, "Pss_File: %ld kB", &kb) == 1) *file_mib = kb / 1024.0;
        }
        fclose(f);
    }
    DIR *d = opendir("/proc/self/fdinfo");
    if (d) {
        struct dirent *de;
        double total_kb = 0.0, shared_kb = 0.0;
        long seen_clients[64];
        int seen_n = 0;
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.') continue;
            char p[320];
            snprintf(p, sizeof(p), "/proc/self/fdinfo/%s", de->d_name);
            FILE *ff = fopen(p, "r");
            if (!ff) continue;
            char line[256];
            long cid = -1;
            double fd_kb = 0.0, fd_sh_kb = 0.0;
            while (fgets(line, sizeof(line), ff)) {
                long long v = 0;
                char unit[16] = {0};
                if (sscanf(line, "drm-client-id: %lld", &v) == 1) {
                    cid = (long)v;
                } else if (strncmp(line, "drm-resident-", 13) == 0 &&
                           strncmp(line, "drm-resident-stolen-", 20) != 0) {
                    const char *colon = strchr(line, ':');
                    if (colon) {
                        int n = sscanf(colon + 1, " %lld %15s", &v, unit);
                        if (n >= 1 && v > 0) {
                            if (n >= 2 && strncasecmp(unit, "MiB", 3) == 0) fd_kb += (double)v * 1024.0;
                            else if (n >= 2 && strncasecmp(unit, "KiB", 3) == 0) fd_kb += (double)v;
                            else if (n >= 2 && strncasecmp(unit, "GiB", 3) == 0) fd_kb += (double)v * 1024.0 * 1024.0;
                            else fd_kb += (double)v / 1024.0;
                        }
                    }
                } else if (strncmp(line, "drm-shared-", 11) == 0 &&
                           strncmp(line, "drm-shared-stolen-", 18) != 0) {
                    const char *colon = strchr(line, ':');
                    if (colon) {
                        int n = sscanf(colon + 1, " %lld %15s", &v, unit);
                        if (n >= 1 && v > 0) {
                            if (n >= 2 && strncasecmp(unit, "MiB", 3) == 0) fd_sh_kb += (double)v * 1024.0;
                            else if (n >= 2 && strncasecmp(unit, "KiB", 3) == 0) fd_sh_kb += (double)v;
                            else if (n >= 2 && strncasecmp(unit, "GiB", 3) == 0) fd_sh_kb += (double)v * 1024.0 * 1024.0;
                            else fd_sh_kb += (double)v / 1024.0;
                        }
                    }
                }
            }
            fclose(ff);
            if (cid >= 0 && fd_kb > 0.0) {
                bool dup = false;
                for (int i = 0; i < seen_n; i++) if (seen_clients[i] == cid) { dup = true; break; }
                if (!dup) {
                    if (seen_n < 64) seen_clients[seen_n++] = cid;
                    total_kb += fd_kb;
                    shared_kb += fd_sh_kb;
                }
            }
        }
        closedir(d);
        *gem_mib = total_kb / 1024.0;
        if (gem_net_mib) *gem_net_mib = (total_kb > shared_kb ? total_kb - shared_kb : 0.0) / 1024.0;
    }
}

static bool dump_framebuffer_png(const char *path, int w, int h) {
    if (!path || !path[0] || w <= 0 || h <= 0) return false;
    uint8_t *rgba = malloc((size_t)w * (size_t)h * 4);
    if (!rgba) return false;
    GLint prev_fbo = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glFinish();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prev_fbo);

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    uint8_t *dst = cairo_image_surface_get_data(surf);
    int stride = cairo_image_surface_get_stride(surf);
    for (int y = 0; y < h; y++) {
        const uint8_t *sr = rgba + (size_t)(h - 1 - y) * (size_t)w * 4;
        uint8_t *dr = dst + (size_t)y * (size_t)stride;
        for (int x = 0; x < w; x++) {
            dr[x * 4 + 0] = sr[x * 4 + 2];
            dr[x * 4 + 1] = sr[x * 4 + 1];
            dr[x * 4 + 2] = sr[x * 4 + 0];
            dr[x * 4 + 3] = 255;
        }
    }
    cairo_surface_mark_dirty(surf);
    cairo_status_t st = cairo_surface_write_to_png(surf, path);
    cairo_surface_destroy(surf);
    free(rgba);
    return st == CAIRO_STATUS_SUCCESS;
}

/* ---- Native callbacks exposed to JS ---- */

static JSValueRef native_console_log(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    for (size_t i = 0; i < ac; i++) {
        char *s = jsgl_val_to_cstr(ctx, av[i]);
        fprintf(stderr, "%s%s", i ? " " : "[jsgl] ", s);
        free(s);
    }
    fprintf(stderr, "\n");
    return JSValueMakeUndefined(ctx);
}

static JSValueRef native_perf_now(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    return JSValueMakeNumber(ctx, jsgl_now_ms() - g_host.t0_ms);
}

static JSValueRef native_get_context(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2 || !JSValueIsObject(ctx, av[0])) return JSValueMakeNull(ctx);
    JSObjectRef canvas = (JSObjectRef)av[0];
    char *kind = jsgl_val_to_cstr(ctx, av[1]);
    JSValueRef ret = JSValueMakeNull(ctx);

    if (strcmp(kind, "webgl2") == 0 || strcmp(kind, "webgl") == 0 || strcmp(kind, "experimental-webgl") == 0) {
        if (!g_host.gl_js_obj && g_host.egl_ctx != EGL_NO_CONTEXT) {
            g_host.gl_js_obj = jsgl_webgl2_create(ctx, g_host.buf_w > 0 ? g_host.buf_w : 1280,
                                                  g_host.buf_h > 0 ? g_host.buf_h : 720, &g_host.gl);
            JSValueProtect(ctx, g_host.gl_js_obj);
            jsgl_set_prop(ctx, g_host.gl_js_obj, "canvas", canvas);
            g_host.gl_canvas = canvas;
            JSValueProtect(ctx, g_host.gl_canvas);
        }
        ret = g_host.gl_js_obj ? (JSValueRef)g_host.gl_js_obj : JSValueMakeNull(ctx);
    } else if (strcmp(kind, "2d") == 0) {
        int w = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas, "width"));
        int h = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas, "height"));
        if (w <= 0) w = 300;
        if (h <= 0) h = 150;
        ret = jsgl_canvas2d_create_context(ctx, canvas, w, h);
    }
    free(kind);
    return ret;
}

static JSValueRef native_canvas_resize(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3 && JSValueIsObject(ctx, av[0])) {
        JSObjectRef canvas = (JSObjectRef)av[0];
        JsglCanvas2D *c2d = jsgl_canvas2d_from_canvas_obj(ctx, canvas);
        if (c2d) {
            jsgl_canvas2d_sync_size(ctx, canvas, c2d);
        } else if (g_host.gl_canvas && JSValueIsStrictEqual(ctx, canvas, g_host.gl_canvas)) {
            int w = jsgl_to_i32(ctx, av[1]);
            int h = jsgl_to_i32(ctx, av[2]);
            if (w >= 1 && h >= 1 && w <= 4096 && h <= 4096 &&
                (w != g_host.buf_w || h != g_host.buf_h)) {
                g_host.buf_w = w;
                g_host.buf_h = h;
                if (g_host.egl_win) wl_egl_window_resize(g_host.egl_win, w, h, 0, 0);
                if (g_host.gl) jsgl_webgl2_resize(g_host.gl, w, h);
            }
        }
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef native_quit(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    if (g_host.screensaver) g_quit = 1;
    return JSValueMakeUndefined(ctx);
}

static JSValueRef native_set_inner_html(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2 && JSValueIsObject(ctx, av[0])) {
        char *html = jsgl_val_to_cstr(ctx, av[1]);
        jsgl_dom_set_inner_html(ctx, (JSObjectRef)av[0], html);
        free(html);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef native_tripwire(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    char *reason = (ac >= 1) ? jsgl_val_to_cstr(ctx, av[0]) : strdup("unsupported runtime API");
    jsgl_host_tripwire(reason);
    free(reason);
    return JSValueMakeUndefined(ctx);
}

static void init_storage_path(const char *html_path) {
    g_host.storage_path[0] = '\0';
    const char *xdg = getenv("XDG_STATE_HOME");
    const char *home = getenv("HOME");
    char dir[PATH_MAX];
    if (xdg && xdg[0]) {
        snprintf(dir, sizeof(dir), "%s/omarchy/ambient-jsgl/storage", xdg);
    } else if (home && home[0]) {
        snprintf(dir, sizeof(dir), "%s/.local/state/omarchy/ambient-jsgl/storage", home);
    } else {
        return;
    }
    /* Create parent dirs best-effort */
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", dir);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; mkdir(tmp, 0700); *p = '/'; }
    }
    mkdir(tmp, 0700);

    /* Key name: source_name if set, else parent dir + basename of html_path */
    char key[128] = {0};
    const char *src = g_host.source_name[0] ? g_host.source_name : html_path;
    if (src && src[0]) {
        /* If path ends in /index.html, use parent directory name */
        const char *slash = strrchr(src, '/');
        const char *pick = src;
        size_t plen = strlen(src);
        if (slash && strcmp(slash + 1, "index.html") == 0 && slash > src) {
            const char *prev = slash - 1;
            while (prev > src && *prev != '/') prev--;
            pick = (*prev == '/') ? prev + 1 : prev;
            plen = (size_t)(slash - pick);
        } else if (slash) {
            pick = slash + 1;
            plen = strlen(pick);
        }
        size_t out = 0;
        for (size_t i = 0; i < plen && out + 1 < sizeof(key); i++) {
            unsigned char c = (unsigned char)pick[i];
            key[out++] = (isalnum(c) || c == '-' || c == '_') ? (char)c : '_';
        }
        key[out] = '\0';
    }
    if (!key[0]) snprintf(key, sizeof(key), "default");
    size_t dlen = strlen(dir), klen = strlen(key);
    if (dlen + klen + 16 < sizeof(g_host.storage_path)) {
        memcpy(g_host.storage_path, dir, dlen);
        g_host.storage_path[dlen] = '/';
        memcpy(g_host.storage_path + dlen + 1, key, klen);
        memcpy(g_host.storage_path + dlen + 1 + klen, ".json", 6);
    }
}

static JSValueRef native_ls_load(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    if (!g_host.storage_path[0]) return jsgl_str(ctx, "{}");
    int fd = open(g_host.storage_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return jsgl_str(ctx, "{}");
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 262144) {
        close(fd);
        return jsgl_str(ctx, "{}");
    }
    char *buf = malloc((size_t)st.st_size + 1);
    if (!buf) { close(fd); return jsgl_str(ctx, "{}"); }
    ssize_t n = read(fd, buf, (size_t)st.st_size);
    close(fd);
    if (n <= 0) { free(buf); return jsgl_str(ctx, "{}"); }
    buf[n] = '\0';
    JSValueRef ret = jsgl_str(ctx, buf);
    free(buf);
    return ret;
}

static JSValueRef native_ls_save(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (!g_host.storage_path[0] || ac < 1) return JSValueMakeUndefined(ctx);
    char *json = jsgl_val_to_cstr(ctx, av[0]);
    size_t len = strlen(json);
    if (len > 262144) { free(json); return JSValueMakeUndefined(ctx); }
    char tmp[PATH_MAX + 32];
    snprintf(tmp, sizeof(tmp), "%s.tmp.%d", g_host.storage_path, (int)getpid());
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd >= 0) {
        size_t off = 0;
        bool ok = true;
        while (off < len) {
            ssize_t w = write(fd, json + off, len - off);
            if (w <= 0) { ok = false; break; }
            off += (size_t)w;
        }
        if (ok && fsync(fd) != 0) ok = false;
        close(fd);
        if (!ok || rename(tmp, g_host.storage_path) != 0) unlink(tmp);
    }
    free(json);
    return JSValueMakeUndefined(ctx);
}

/* ---- Minimal JS Browser/DOM/Event/rAF/Audio Shim ---- */

static const char *JSGL_BOOTSTRAP_JS =
"(function(G){\n"
"  G.window = G; G.self = G; G.globalThis = G;\n"
"  G.devicePixelRatio = 1;\n"
"  G.innerWidth = 1280; G.innerHeight = 720;\n"
"  G.navigator = { userAgent: 'omarchy-ambient-jsgl', language: 'en-US', hardwareConcurrency: 4, maxTouchPoints: 0 };\n"
"  G.performance = { now: __jsgl_now, timeOrigin: Date.now() };\n"
"  G.queueMicrotask = function(fn){ Promise.resolve().then(fn); };\n"
"  G.AbortSignal = class AbortSignal { constructor(){ this.aborted = false; this.reason = undefined; } addEventListener(){} removeEventListener(){} };\n"
"  G.AbortController = class AbortController { constructor(){ this.signal = new G.AbortSignal(); } abort(r){ this.signal.aborted = true; this.signal.reason = r; } };\n"
"  const _blobs = new Map(); let _blobSeq = 1;\n"
"  G.__jsgl_get_blob = function(u){ return _blobs.has(u) ? _blobs.get(u) : null; };\n"
"  G.Blob = class Blob {\n"
"    constructor(parts=[], opts={}){\n"
"      this._parts = parts; this.type = opts.type || '';\n"
"      this._text = Array.isArray(parts) ? parts.map(p => typeof p === 'string' ? p : String(p)).join('') : String(parts || '');\n"
"    }\n"
"  };\n"
"  G.URL = class URL {\n"
"    constructor(u, base){ this.href = String(u || ''); this.pathname = this.href; this.search = ''; this.hash = ''; this.origin = 'ambient://'; }\n"
"    static createObjectURL(blob){ const u = 'blob:ambient://' + (_blobSeq++); if (blob && typeof blob._text === 'string') _blobs.set(u, blob._text); return u; }\n"
"    static revokeObjectURL(u){ _blobs.delete(u); }\n"
"  };\n"
"  G.TextEncoder = class TextEncoder {\n"
"    encode(s=''){\n"
"      const u = unescape(encodeURIComponent(String(s)));\n"
"      const b = new Uint8Array(u.length);\n"
"      for (let i = 0; i < u.length; i++) b[i] = u.charCodeAt(i);\n"
"      return b;\n"
"    }\n"
"  };\n"
"  G.TextDecoder = class TextDecoder {\n"
"    decode(buf){\n"
"      if (!buf) return '';\n"
"      const u = buf instanceof Uint8Array ? buf : new Uint8Array(buf.buffer || buf, buf.byteOffset || 0, buf.byteLength || buf.length || 0);\n"
"      let s = '';\n"
"      for (let i = 0; i < u.length; i++) s += String.fromCharCode(u[i]);\n"
"      try { return decodeURIComponent(escape(s)); } catch { return s; }\n"
"    }\n"
"  };\n"
"  G.matchMedia = function(q){ return { matches: false, media: String(q || ''), addEventListener(){}, removeEventListener(){}, addListener(){}, removeListener(){} }; };\n"
"  G.ResizeObserver = class ResizeObserver { constructor(cb){ this._cb = cb; } observe(){} unobserve(){} disconnect(){} };\n"
"  G.MutationObserver = class MutationObserver { constructor(cb){ this._cb = cb; } observe(){} disconnect(){} takeRecords(){ return []; } };\n"
"  G.getComputedStyle = function(el){ return (el && el.style) ? el.style : makeStyle(); };\n"
"  G.Image = class Image { constructor(){ __jsgl_tripwire('runtime Image() unsupported'); this.width = 0; this.height = 0; this.complete = false; } };\n"
"  G.HTMLImageElement = G.Image;\n"
"  G.fetch = function(){ __jsgl_tripwire('runtime fetch() unsupported'); return Promise.reject(new Error('fetch unsupported')); };\n"
"  G.console = { log: __jsgl_log, warn: __jsgl_log, error: __jsgl_log, info: __jsgl_log, debug: function(){} };\n"
"  G.history = { length: 2, back: function(){ __jsgl_quit(); } };\n"
"  G.location = { href: 'ambient://index.html', hash: '', search: '', pathname: '/index.html', origin: 'ambient://' };\n"
"  const _ss = Object.create(null);\n"
"  G.sessionStorage = {\n"
"    getItem(k){ return Object.prototype.hasOwnProperty.call(_ss, k) ? _ss[k] : null; },\n"
"    setItem(k,v){ _ss[String(k)] = String(v); },\n"
"    removeItem(k){ delete _ss[String(k)]; },\n"
"    clear(){ for (const k in _ss) delete _ss[k]; }\n"
"  };\n"
"  const _ls = Object.create(null);\n"
"  let _lsLoaded = false;\n"
"  function _lsEnsure(){\n"
"    if (_lsLoaded) return; _lsLoaded = true;\n"
"    try {\n"
"      const raw = __jsgl_ls_load();\n"
"      const obj = raw ? JSON.parse(raw) : null;\n"
"      if (obj && typeof obj === 'object') { for (const k of Object.keys(obj)) _ls[k] = String(obj[k]); }\n"
"    } catch {}\n"
"  }\n"
"  function _lsFlush(){\n"
"    try { const out = {}; for (const k in _ls) out[k] = _ls[k]; __jsgl_ls_save(JSON.stringify(out)); } catch {}\n"
"  }\n"
"  G.localStorage = {\n"
"    getItem(k){ _lsEnsure(); return Object.prototype.hasOwnProperty.call(_ls, k) ? _ls[k] : null; },\n"
"    setItem(k,v){ _lsEnsure(); _ls[String(k)] = String(v); _lsFlush(); },\n"
"    removeItem(k){ _lsEnsure(); delete _ls[String(k)]; _lsFlush(); },\n"
"    clear(){ _lsEnsure(); for (const k in _ls) delete _ls[k]; _lsFlush(); }\n"
"  };\n"
"  G.URLSearchParams = class URLSearchParams {\n"
"    constructor(s='') {\n"
"      this._m = new Map();\n"
"      s = String(s || '').replace(/^[?#]/, '');\n"
"      for (const part of s.split('&')) {\n"
"        if (!part) continue;\n"
"        const eq = part.indexOf('=');\n"
"        const k = decodeURIComponent((eq >= 0 ? part.slice(0, eq) : part).replace(/\\+/g, ' '));\n"
"        const v = eq >= 0 ? decodeURIComponent(part.slice(eq + 1).replace(/\\+/g, ' ')) : '';\n"
"        this._m.set(k, v);\n"
"      }\n"
"    }\n"
"    get(k){ return this._m.has(k) ? this._m.get(k) : null; }\n"
"    has(k){ return this._m.has(k); }\n"
"  };\n"
"  let _rafId = 1, _rafs = new Map();\n"
"  G.requestAnimationFrame = function(cb){ const id = _rafId++; _rafs.set(id, cb); return id; };\n"
"  G.cancelAnimationFrame = function(id){ _rafs.delete(id); };\n"
"  G.__jsgl_tick = function(ts){\n"
"    const batch = Array.from(_rafs.values());\n"
"    _rafs.clear();\n"
"    for (let i = 0; i < batch.length; i++) batch[i](ts);\n"
"    return _rafs.size;\n"
"  };\n"
"  let _tId = 1, _timers = new Map();\n"
"  G.setTimeout = function(fn, ms=0){ const id = _tId++; _timers.set(id, { fn, at: __jsgl_now() + (+ms || 0), iv: 0 }); return id; };\n"
"  G.clearTimeout = function(id){ _timers.delete(id); };\n"
"  G.setInterval = function(fn, ms=0){ const id = _tId++; const iv = Math.max(1, +ms || 16); _timers.set(id, { fn, at: __jsgl_now() + iv, iv }); return id; };\n"
"  G.clearInterval = G.clearTimeout;\n"
"  G.__jsgl_run_timers = function(now){\n"
"    for (const [id, t] of Array.from(_timers.entries())) {\n"
"      if (t.at <= now) {\n"
"        if (t.iv > 0) t.at = now + t.iv; else _timers.delete(id);\n"
"        if (typeof t.fn === 'function') t.fn();\n"
"      }\n"
"    }\n"
"  };\n"
"  function makeStyle() {\n"
"    const m = Object.create(null);\n"
"    return new Proxy(m, {\n"
"      get(t, k) {\n"
"        if (k === 'setProperty') return (n, v) => { t[n] = String(v); };\n"
"        if (k === 'getPropertyValue') return (n) => t[n] ?? '';\n"
"        if (k === 'removeProperty') return (n) => { delete t[n]; };\n"
"        return t[k] ?? '';\n"
"      },\n"
"      set(t, k, v) { t[k] = String(v); return true; }\n"
"    });\n"
"  }\n"
"  class EventTarget {\n"
"    constructor(){ this._ev = Object.create(null); }\n"
"    addEventListener(type, fn, opts){\n"
"      if (!fn) return;\n"
"      const cap = typeof opts === 'boolean' ? opts : !!(opts && opts.capture);\n"
"      (this._ev[type] || (this._ev[type] = [])).push({ fn, cap });\n"
"    }\n"
"    removeEventListener(type, fn){\n"
"      const list = this._ev[type]; if (!list) return;\n"
"      this._ev[type] = list.filter(x => x.fn !== fn);\n"
"    }\n"
"    dispatchEvent(ev){\n"
"      if (!ev || !ev.type) return true;\n"
"      ev.target = ev.target || this; ev.currentTarget = this;\n"
"      ev.preventDefault = ev.preventDefault || function(){ ev.defaultPrevented = true; };\n"
"      ev.stopPropagation = ev.stopPropagation || function(){ ev._stopped = true; };\n"
"      ev.stopImmediatePropagation = ev.stopImmediatePropagation || function(){ ev._stopped = true; ev._imm = true; };\n"
"      const propFn = this['on' + ev.type];\n"
"      if (typeof propFn === 'function') { propFn.call(this, ev); if (ev._imm) return !ev.defaultPrevented; }\n"
"      const list = (this._ev[ev.type] || []).slice();\n"
"      for (const h of list) { h.fn.call(this, ev); if (ev._imm) break; }\n"
"      return !ev.defaultPrevented;\n"
"    }\n"
"  }\n"
"  const _winTarget = new EventTarget();\n"
"  G.addEventListener = _winTarget.addEventListener.bind(_winTarget);\n"
"  G.removeEventListener = _winTarget.removeEventListener.bind(_winTarget);\n"
"  G.dispatchEvent = function(ev){\n"
"    const pfn = G['on' + (ev && ev.type)];\n"
"    if (typeof pfn === 'function') pfn.call(G, ev);\n"
"    return _winTarget.dispatchEvent(ev);\n"
"  };\n"
"  G.Event = class Event { constructor(t, o={}){ this.type = t; Object.assign(this, o); } };\n"
"  G.CustomEvent = class CustomEvent extends G.Event { constructor(t, o={}){ super(t, o); this.detail = o.detail !== undefined ? o.detail : null; } };\n"
"  class Element extends EventTarget {\n"
"    constructor(tag){\n"
"      super();\n"
"      this.tagName = String(tag || 'DIV').toUpperCase();\n"
"      this.nodeName = this.tagName;\n"
"      this.id = ''; this.className = ''; this.textContent = ''; this.hidden = false; this.disabled = false;\n"
"      this.children = []; this.parentElement = null; this.parentNode = null;\n"
"      this.style = makeStyle(); this.dataset = Object.create(null); this._attrs = Object.create(null);\n"
"      this._w = 300; this._h = 150;\n"
"      const self = this;\n"
"      this.classList = {\n"
"        _set(){ return new Set(self.className.split(/\\s+/).filter(Boolean)); },\n"
"        _save(s){ self.className = Array.from(s).join(' '); },\n"
"        add(...cs){ const s = this._set(); cs.forEach(c => s.add(c)); this._save(s); },\n"
"        remove(...cs){ const s = this._set(); cs.forEach(c => s.delete(c)); this._save(s); },\n"
"        toggle(c, f){ const s = this._set(); const has = s.has(c); const on = f !== undefined ? !!f : !has; if (on) s.add(c); else s.delete(c); this._save(s); return on; },\n"
"        contains(c){ return this._set().has(c); }\n"
"      };\n"
"    }\n"
"    get width(){ return this._w; }\n"
"    set width(v){ this._w = v | 0; if (this.tagName === 'CANVAS') __jsgl_canvas_resize(this, this._w, this._h); }\n"
"    get height(){ return this._h; }\n"
"    set height(v){ this._h = v | 0; if (this.tagName === 'CANVAS') __jsgl_canvas_resize(this, this._w, this._h); }\n"
"    get innerHTML(){ return this.textContent || ''; }\n"
"    set innerHTML(v){ __jsgl_set_inner_html(this, v == null ? '' : String(v)); }\n"
"    get childNodes(){ return this.children; }\n"
"    get firstChild(){ return this.children[0] || null; }\n"
"    get lastChild(){ return this.children.length ? this.children[this.children.length - 1] : null; }\n"
"    get firstElementChild(){ return this.children.find(c => c.tagName !== '#TEXT') || null; }\n"
"    get lastElementChild(){ for (let i = this.children.length - 1; i >= 0; i--) if (this.children[i].tagName !== '#TEXT') return this.children[i]; return null; }\n"
"    get nextSibling(){ const p = this.parentElement; if (!p) return null; const i = p.children.indexOf(this); return i >= 0 ? (p.children[i + 1] || null) : null; }\n"
"    get previousSibling(){ const p = this.parentElement; if (!p) return null; const i = p.children.indexOf(this); return i > 0 ? p.children[i - 1] : null; }\n"
"    get nextElementSibling(){ let n = this.nextSibling; while (n && n.tagName === '#TEXT') n = n.nextSibling; return n; }\n"
"    get previousElementSibling(){ let n = this.previousSibling; while (n && n.tagName === '#TEXT') n = n.previousSibling; return n; }\n"
"    get clientWidth(){ return this.tagName === 'CANVAS' ? G.innerWidth : this._w; }\n"
"    get clientHeight(){ return this.tagName === 'CANVAS' ? G.innerHeight : this._h; }\n"
"    getBoundingClientRect(){\n"
"      const w = this.tagName === 'CANVAS' ? G.innerWidth : this._w;\n"
"      const h = this.tagName === 'CANVAS' ? G.innerHeight : this._h;\n"
"      return { left: 0, top: 0, x: 0, y: 0, width: w, height: h, right: w, bottom: h };\n"
"    }\n"
"    setAttribute(k, v){\n"
"      v = String(v); this._attrs[k] = v;\n"
"      if (k === 'id') this.id = v;\n"
"      else if (k === 'class') this.className = v;\n"
"      else if (k === 'hidden') this.hidden = true;\n"
"      else if (k === 'width' && this.tagName === 'CANVAS') { const n = parseInt(v, 10); if (n > 0) this.width = n; }\n"
"      else if (k === 'height' && this.tagName === 'CANVAS') { const n = parseInt(v, 10); if (n > 0) this.height = n; }\n"
"      else if (k.startsWith('data-')) this.dataset[k.slice(5).replace(/-([a-z])/g, (_,c)=>c.toUpperCase())] = v;\n"
"    }\n"
"    getAttribute(k){ return Object.prototype.hasOwnProperty.call(this._attrs, k) ? this._attrs[k] : null; }\n"
"    removeAttribute(k){ delete this._attrs[k]; if (k === 'hidden') this.hidden = false; }\n"
"    appendChild(el){\n"
"      if (!el || typeof el !== 'object') return el;\n"
"      if (el.tagName === '#DOCUMENT-FRAGMENT') {\n"
"        const kids = el.children.slice();\n"
"        for (const k of kids) this.appendChild(k);\n"
"        return el;\n"
"      }\n"
"      if (el.parentElement) el.remove(); el.parentElement = this; el.parentNode = this; this.children.push(el); return el;\n"
"    }\n"
"    removeChild(el){ const i = this.children.indexOf(el); if (i >= 0) { this.children.splice(i, 1); el.parentElement = null; el.parentNode = null; } return el; }\n"
"    insertBefore(el, ref){\n"
"      if (!el || typeof el !== 'object') return el;\n"
"      if (el.tagName === '#DOCUMENT-FRAGMENT') {\n"
"        const kids = el.children.slice();\n"
"        for (const k of kids) this.insertBefore(k, ref);\n"
"        return el;\n"
"      }\n"
"      if (el.parentElement) el.remove(); el.parentElement = this; el.parentNode = this; const i = ref ? this.children.indexOf(ref) : -1; if (i >= 0) this.children.splice(i, 0, el); else this.children.push(el); return el;\n"
"    }\n"
"    cloneNode(deep){\n"
"      const c = new Element(this.tagName);\n"
"      c.id = this.id; c.className = this.className; c.textContent = this.textContent;\n"
"      c.hidden = this.hidden; c.disabled = this.disabled; c._w = this._w; c._h = this._h;\n"
"      if (this.value !== undefined) c.value = this.value;\n"
"      for (const k in this._attrs) c._attrs[k] = this._attrs[k];\n"
"      for (const k in this.dataset) c.dataset[k] = this.dataset[k];\n"
"      if (deep) { for (const ch of this.children) c.appendChild(ch.cloneNode(true)); }\n"
"      return c;\n"
"    }\n"
"    get content(){\n"
"      if (this.tagName !== 'TEMPLATE') return undefined;\n"
"      const frag = new Element('#document-fragment');\n"
"      frag.children = this.children;\n"
"      return frag;\n"
"    }\n"
"    contains(other){ let n = other; while (n) { if (n === this) return true; n = n.parentElement; } return false; }\n"
"    append(...els){ for (const el of els) { if (typeof el === 'string') this.appendChild(doc.createTextNode(el)); else this.appendChild(el); } }\n"
"    prepend(...els){ for (let i = els.length - 1; i >= 0; i--) { const el = typeof els[i] === 'string' ? doc.createTextNode(els[i]) : els[i]; if (el && typeof el === 'object') { if (el.parentElement) el.remove(); el.parentElement = this; el.parentNode = this; this.children.unshift(el); } } }\n"
"    replaceChildren(...els){ for (const c of this.children) { c.parentElement = null; c.parentNode = null; } this.children = []; this.textContent = ''; this.append(...els); }\n"
"    after(...els){ const p = this.parentElement; if (!p) return; const idx = p.children.indexOf(this); if (idx < 0) return; const ref = p.children[idx + 1] || null; for (const el of els) p.insertBefore(typeof el === 'string' ? doc.createTextNode(el) : el, ref); }\n"
"    before(...els){ const p = this.parentElement; if (!p) return; for (const el of els) p.insertBefore(typeof el === 'string' ? doc.createTextNode(el) : el, this); }\n"
"    remove(){ if (this.parentElement) { this.parentElement.children = this.parentElement.children.filter(c => c !== this); this.parentElement = null; this.parentNode = null; } }\n"
"    focus(){ doc.activeElement = this; }\n"
"    blur(){ if (doc.activeElement === this) doc.activeElement = body; }\n"
"    scrollIntoView(){}\n"
"    matches(sel){ return this._match(sel); }\n"
"    insertAdjacentHTML(){ __jsgl_tripwire('runtime insertAdjacentHTML unsupported'); }\n"
"    setPointerCapture(){}\n"
"    releasePointerCapture(){}\n"
"    getContext(kind, attrs){ return __jsgl_get_context(this, kind, attrs); }\n"
"    toDataURL(){ return 'data:image/png;base64,'; }\n"
"    _match(sel){\n"
"      sel = sel.trim(); if (!sel || this.tagName === '#TEXT') return false;\n"
"      if (sel === '*') return true;\n"
"      let i = 0; const n = sel.length;\n"
"      /* Optional leading tag name */\n"
"      let tagStart = 0;\n"
"      while (i < n && /[A-Za-z0-9_-]/.test(sel[i])) i++;\n"
"      if (i > tagStart && this.tagName !== sel.slice(tagStart, i).toUpperCase()) return false;\n"
"      while (i < n) {\n"
"        const ch = sel[i];\n"
"        if (ch === '#') {\n"
"          i++; const s = i; while (i < n && /[A-Za-z0-9_-]/.test(sel[i])) i++;\n"
"          if (this.id !== sel.slice(s, i)) return false;\n"
"        } else if (ch === '.') {\n"
"          i++; const s = i; while (i < n && /[A-Za-z0-9_-]/.test(sel[i])) i++;\n"
"          if (!this.classList.contains(sel.slice(s, i))) return false;\n"
"        } else if (ch === '[') {\n"
"          const end = sel.indexOf(']', i + 1); if (end < 0) return false;\n"
"          const inner = sel.slice(i + 1, end).trim(); i = end + 1;\n"
"          const eq = inner.indexOf('=');\n"
"          if (eq < 0) {\n"
"            if (!Object.prototype.hasOwnProperty.call(this._attrs, inner)) return false;\n"
"          } else {\n"
"            const ak = inner.slice(0, eq).trim();\n"
"            let av = inner.slice(eq + 1).trim();\n"
"            if ((av.startsWith('\"') && av.endsWith('\"')) || (av.startsWith(\"'\") && av.endsWith(\"'\"))) av = av.slice(1, -1);\n"
"            if (this.getAttribute(ak) !== av) return false;\n"
"          }\n"
"        } else {\n"
"          return false;\n"
"        }\n"
"      }\n"
"      return true;\n"
"    }\n"
"    querySelectorAll(sel){\n"
"      const parts = String(sel || '').split(',').map(s => s.trim()).filter(Boolean);\n"
"      const out = [];\n"
"      const walk = (n) => {\n"
"        for (const c of n.children) {\n"
"          for (const p of parts) {\n"
"            const segs = p.split(/\\s+/);\n"
"            if (c._match(segs[segs.length - 1])) { out.push(c); break; }\n"
"          }\n"
"          walk(c);\n"
"        }\n"
"      };\n"
"      walk(this); return out;\n"
"    }\n"
"    querySelector(sel){ return this.querySelectorAll(sel)[0] || null; }\n"
"    closest(sel){ let n = this; while (n) { if (n._match && n._match(sel)) return n; n = n.parentElement; } return null; }\n"
"  }\n"
"  G.HTMLElement = Element; G.HTMLCanvasElement = Element;\n"
"  const docEl = new Element('html');\n"
"  const head = new Element('head');\n"
"  const body = new Element('body');\n"
"  docEl.appendChild(head); docEl.appendChild(body);\n"
"  const doc = new EventTarget();\n"
"  doc.documentElement = docEl; doc.head = head; doc.body = body; doc.activeElement = body; doc.hidden = false; doc.visibilityState = 'visible';\n"
"  const _b64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';\n"
"  G.atob = function(s){\n"
"    s = String(s).replace(/[\\t\\n\\f\\r ]+/g, '');\n"
"    let out = '', buf = 0, bits = 0;\n"
"    for (let i = 0; i < s.length; i++) {\n"
"      const ch = s[i]; if (ch === '=') break;\n"
"      const v = _b64.indexOf(ch); if (v < 0) continue;\n"
"      buf = (buf << 6) | v; bits += 6;\n"
"      if (bits >= 8) { bits -= 8; out += String.fromCharCode((buf >> bits) & 255); }\n"
"    }\n"
"    return out;\n"
"  };\n"
"  G.btoa = function(s){\n"
"    s = String(s); let out = '';\n"
"    for (let i = 0; i < s.length; i += 3) {\n"
"      const a = s.charCodeAt(i) & 255, b = i + 1 < s.length ? s.charCodeAt(i + 1) & 255 : 0, c = i + 2 < s.length ? s.charCodeAt(i + 2) & 255 : 0;\n"
"      const n = (a << 16) | (b << 8) | c;\n"
"      out += _b64[(n >> 18) & 63] + _b64[(n >> 12) & 63] + (i + 1 < s.length ? _b64[(n >> 6) & 63] : '=') + (i + 2 < s.length ? _b64[n & 63] : '=');\n"
"    }\n"
"    return out;\n"
"  };\n"
"  G.queueMicrotask = (fn) => Promise.resolve().then(fn);\n"
"  G.URLSearchParams = class URLSearchParams {\n"
"    constructor(q){\n"
"      this._p = [];\n"
"      if (typeof q === 'string') {\n"
"        const s = q.startsWith('?') ? q.slice(1) : q;\n"
"        if (s) for (const part of s.split('&')) {\n"
"          const eq = part.indexOf('=');\n"
"          const k = decodeURIComponent((eq < 0 ? part : part.slice(0, eq)).replace(/\\+/g, ' '));\n"
"          const v = eq < 0 ? '' : decodeURIComponent(part.slice(eq + 1).replace(/\\+/g, ' '));\n"
"          this._p.push([k, v]);\n"
"        }\n"
"      }\n"
"    }\n"
"    get(k){ const r = this._p.find(x => x[0] === k); return r ? r[1] : null; }\n"
"    getAll(k){ return this._p.filter(x => x[0] === k).map(x => x[1]); }\n"
"    has(k){ return this._p.some(x => x[0] === k); }\n"
"    entries(){ return this._p[Symbol.iterator](); }\n"
"    [Symbol.iterator](){ return this._p[Symbol.iterator](); }\n"
"  };\n"
"  doc.createElement = (tag) => new Element(tag);\n"
"  doc.createElementNS = (ns, tag) => new Element(tag);\n"
"  doc.createTextNode = (txt) => { const e = new Element('#text'); e.textContent = String(txt ?? ''); return e; };\n"
"  doc.getElementById = (id) => {\n"
"    const find = (n) => { if (n.id === id) return n; for (const c of n.children) { const r = find(c); if (r) return r; } return null; };\n"
"    return find(docEl);\n"
"  };\n"
"  doc.querySelector = (s) => docEl.querySelector(s);\n"
"  doc.querySelectorAll = (s) => docEl.querySelectorAll(s);\n"
"  G.document = doc;\n"
"  /* window.ambient v1 bridge + zero-eval input dispatchers */\n"
"  const _ambListeners = Object.create(null);\n"
"  G.ambient = {\n"
"    version: 1, source: 'web', placement: 'background', output: '',\n"
"    fps: 60, measuredFps: 60, onBattery: false, scale: 1, settings: Object.create(null), theme: {},\n"
"    on(ev, fn){ (_ambListeners[ev] || (_ambListeners[ev] = [])).push(fn); }\n"
"  };\n"
"  G.__jsgl_emit_ambient = function(ev, data){\n"
"    for (const fn of (_ambListeners[ev] || [])) { try { fn(data); } catch(e){ console.error(e); } }\n"
"  };\n"
"  G.__jsgl_dispatch_ptr = function(type, x, y, btn, buttons){\n"
"    const ev = new Event(type, { clientX: x, clientY: y, button: btn, buttons: buttons, bubbles: true });\n"
"    const c = doc.querySelector('canvas');\n"
"    if (c) { ev.target = c; c.dispatchEvent(ev); }\n"
"    if (!ev._stopped) doc.dispatchEvent(ev);\n"
"    if (!ev._stopped) G.dispatchEvent(ev);\n"
"  };\n"
"  G.__jsgl_dispatch_click = function(target, x, y){\n"
"    const ev = new Event('click', { clientX: x, clientY: y, button: 0, buttons: 0, bubbles: true });\n"
"    ev.target = target;\n"
"    let cur = target;\n"
"    while (cur && !ev._stopped) { cur.dispatchEvent(ev); cur = cur.parentElement; }\n"
"    if (!ev._stopped) doc.dispatchEvent(ev);\n"
"    if (!ev._stopped) G.dispatchEvent(ev);\n"
"  };\n"
"  G.__jsgl_dispatch_wheel = function(x, y, dy){\n"
"    const ev = new Event('wheel', { clientX: x, clientY: y, deltaY: dy, deltaX: 0, deltaMode: 0, bubbles: true });\n"
"    const c = doc.querySelector('canvas');\n"
"    if (c) { ev.target = c; c.dispatchEvent(ev); }\n"
"    if (!ev._stopped) doc.dispatchEvent(ev);\n"
"    if (!ev._stopped) G.dispatchEvent(ev);\n"
"  };\n"
"  G.__jsgl_dispatch_key = function(type, code, key, repeat, shiftKey, ctrlKey, altKey, metaKey, keyCode){\n"
"    const ev = new Event(type, { code: code, key: key, repeat: !!repeat, shiftKey: !!shiftKey, ctrlKey: !!ctrlKey, altKey: !!altKey, metaKey: !!metaKey, keyCode: keyCode|0, which: keyCode|0 });\n"
"    G.dispatchEvent(ev); doc.dispatchEvent(ev);\n"
"  };\n"
"})(globalThis);\n";

static void populate_ambient_env(JSContextRef ctx) {
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSValueRef amb_v = jsgl_get_prop(ctx, global, "ambient");
    if (!amb_v || !JSValueIsObject(ctx, amb_v)) return;
    JSObjectRef amb = (JSObjectRef)amb_v;
    jsgl_set_prop(ctx, amb, "source", jsgl_str(ctx, g_host.source_name[0] ? g_host.source_name : "web"));
    jsgl_set_prop(ctx, amb, "placement", jsgl_str(ctx, g_host.screensaver ? "screensaver" : "background"));
    jsgl_set_prop(ctx, amb, "output", jsgl_str(ctx, g_host.target_output_name));
    jsgl_set_num(ctx, amb, "fps", (double)(g_host.effective_fps > 0 ? g_host.effective_fps : g_host.target_fps));
    jsgl_set_prop(ctx, amb, "onBattery", JSValueMakeBoolean(ctx, g_host.on_battery));
    jsgl_set_num(ctx, amb, "scale", g_host.eff_scale > 0.0 ? g_host.eff_scale : g_host.scale);

    /* Collect OMARCHY_AMBIENT_SETTING_* into ambient.settings (lowercased keys) */
    JSObjectRef set_obj = JSObjectMake(ctx, NULL, NULL);
    const char *pfx = "OMARCHY_AMBIENT_SETTING_";
    size_t plen = strlen(pfx);
    if (environ) {
        for (char **ep = environ; *ep; ep++) {
            if (strncmp(*ep, pfx, plen) != 0) continue;
            const char *eq = strchr(*ep + plen, '=');
            if (!eq) continue;
            size_t klen = (size_t)(eq - (*ep + plen));
            if (klen == 0 || klen >= 120) continue;
            char key[128];
            for (size_t i = 0; i < klen; i++) key[i] = (char)tolower((unsigned char)(*ep + plen)[i]);
            key[klen] = '\0';
            jsgl_set_prop(ctx, set_obj, key, jsgl_str(ctx, eq + 1));
        }
    }
    jsgl_set_prop(ctx, amb, "settings", set_obj);
}

static bool detect_on_battery(void) {
    const char *ps = getenv("OMARCHY_AMBIENT_POWER_SUPPLIES");
    if (!ps || !ps[0]) ps = "/sys/class/power_supply";
    DIR *d = opendir(ps);
    if (!d) return false;
    bool has_ac = false, ac_online = false;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char tp[320], op[320], buf[64];
        snprintf(tp, sizeof(tp), "%s/%s/type", ps, de->d_name);
        FILE *tf = fopen(tp, "r");
        if (!tf) continue;
        bool is_mains = fgets(buf, sizeof(buf), tf) && strncmp(buf, "Mains", 5) == 0;
        fclose(tf);
        if (!is_mains) continue;
        has_ac = true;
        snprintf(op, sizeof(op), "%s/%s/online", ps, de->d_name);
        FILE *of = fopen(op, "r");
        if (of) {
            if (fgets(buf, sizeof(buf), of) && buf[0] == '1') ac_online = true;
            fclose(of);
        }
    }
    closedir(d);
    return has_ac && !ac_online;
}

/* On heterogeneous big.LITTLE CPUs (Apple Silicon, Intel hybrid), periodic
 * sleeping at 60 FPS keeps Linux EAS util_avg below the E-core threshold,
 * parking interactive 3D games on 2x slower E-cores. Setting uclamp_min just
 * above the E-core capacity lets EAS schedule Game Vibes on P-cores while on AC
 * and automatically fall back to E-cores on battery or wallpapers. */
static uint32_t detect_pcore_uclamp(void) {
    DIR *d = opendir("/sys/devices/system/cpu");
    if (!d) return 0;
    uint32_t min_cap = UINT32_MAX, max_cap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strncmp(de->d_name, "cpu", 3) != 0 || !isdigit((unsigned char)de->d_name[3])) continue;
        char p[320];
        snprintf(p, sizeof(p), "/sys/devices/system/cpu/%s/cpu_capacity", de->d_name);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        unsigned long cap = 0;
        if (fscanf(f, "%lu", &cap) == 1 && cap > 0 && cap <= 1024) {
            if ((uint32_t)cap < min_cap) min_cap = (uint32_t)cap;
            if ((uint32_t)cap > max_cap) max_cap = (uint32_t)cap;
        }
        fclose(f);
    }
    closedir(d);
    if (min_cap == UINT32_MAX || max_cap <= min_cap) return 0;
    uint32_t target = min_cap + 64u;
    if (target > max_cap) target = max_cap;
    return target;
}

static void apply_pcore_uclamp(bool want_pcore) {
#if defined(__linux__) && defined(SYS_sched_setattr) && defined(SCHED_FLAG_UTIL_CLAMP_MIN)
    if (g_host.pcore_uclamp == 0) return;
    struct sched_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.size = sizeof(attr);
    attr.sched_flags = SCHED_FLAG_KEEP_POLICY | SCHED_FLAG_KEEP_PARAMS | SCHED_FLAG_UTIL_CLAMP_MIN;
    attr.sched_util_min = want_pcore ? g_host.pcore_uclamp : 0u;
    (void)syscall(SYS_sched_setattr, 0, &attr, 0u);
#else
    (void)want_pcore;
#endif
}

static void add_theme_watches(int fd) {
    if (fd < 0) return;
    const char *home = getenv("HOME");
    const char *xdg_state = getenv("XDG_STATE_HOME");
    const char *xdg_config = getenv("XDG_CONFIG_HOME");
    const char *override = getenv("OMARCHY_AMBIENT_THEME");
    char p[PATH_MAX];
    uint32_t mask = IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF;
    if (override && override[0]) {
        inotify_add_watch(fd, override, mask);
    }
    if (xdg_state && xdg_state[0]) {
        snprintf(p, sizeof(p), "%s/omarchy/current", xdg_state);
        inotify_add_watch(fd, p, mask);
        snprintf(p, sizeof(p), "%s/omarchy/current/theme", xdg_state);
        inotify_add_watch(fd, p, mask);
    } else if (home) {
        snprintf(p, sizeof(p), "%s/.local/state/omarchy/current", home);
        inotify_add_watch(fd, p, mask);
        snprintf(p, sizeof(p), "%s/.local/state/omarchy/current/theme", home);
        inotify_add_watch(fd, p, mask);
    }
    if (xdg_config && xdg_config[0]) {
        snprintf(p, sizeof(p), "%s/omarchy/current", xdg_config);
        inotify_add_watch(fd, p, mask);
        snprintf(p, sizeof(p), "%s/omarchy/current/theme", xdg_config);
        inotify_add_watch(fd, p, mask);
    } else if (home) {
        snprintf(p, sizeof(p), "%s/.config/omarchy/current", home);
        inotify_add_watch(fd, p, mask);
        snprintf(p, sizeof(p), "%s/.config/omarchy/current/theme", home);
        inotify_add_watch(fd, p, mask);
    }
}

static int setup_theme_inotify(void) {
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd < 0) return -1;
    add_theme_watches(fd);
    return fd;
}

static void apply_theme_to_js(JSContextRef ctx, const OmTheme *theme) {
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSValueRef amb_v = jsgl_get_prop(ctx, global, "ambient");
    if (!amb_v || !JSValueIsObject(ctx, amb_v)) return;
    JSObjectRef t_obj = JSObjectMake(ctx, NULL, NULL);
    for (int i = 0; i < theme->token_count; i++) {
        jsgl_set_prop(ctx, t_obj, theme->tokens[i].name, jsgl_str(ctx, theme->tokens[i].hex));
    }
    jsgl_set_prop(ctx, t_obj, "mode", jsgl_str(ctx, theme->is_light ? "light" : "dark"));
    jsgl_set_prop(ctx, (JSObjectRef)amb_v, "theme", t_obj);

    /* Also populate location.hash `#palette=...` for Game Vibes scenes */
    JSStringRef json = JSValueCreateJSONString(ctx, t_obj, 0, NULL);
    if (json) {
        size_t sz = JSStringGetMaximumUTF8CStringSize(json);
        char *jbuf = malloc(sz ? sz : 1);
        JSStringGetUTF8CString(json, jbuf, sz);
        JSStringRelease(json);
        /* Build #palette=<url-encoded JSON> via JS encodeURIComponent */
        jsgl_set_prop(ctx, global, "__jsgl_pal_json", jsgl_str(ctx, jbuf));
        free(jbuf);
        JSStringRef sc = JSStringCreateWithUTF8CString(
            "location.hash = '#palette=' + encodeURIComponent(__jsgl_pal_json); delete globalThis.__jsgl_pal_json;");
        JSEvaluateScript(ctx, sc, NULL, NULL, 1, NULL);
        JSStringRelease(sc);
    }
}

static bool init_js_vm(JsglJitMode jit_mode, int logical_w, int logical_h, double scale) {
    setenv("GIO_USE_VFS", "local", 1);

    /* Configure JSC JIT tier BEFORE creating the VM/context */
    long mem_kb = 0;
    FILE *mf = fopen("/proc/meminfo", "r");
    if (mf) {
        char line[128];
        while (fgets(line, sizeof(line), mf)) {
            if (sscanf(line, "MemTotal: %ld kB", &mem_kb) == 1) break;
        }
        fclose(mf);
    }
    JsglJitMode eff = jit_mode;
    if (eff == JSGL_JIT_AUTO) {
        /* Wallpapers stay on LLInt (JIT_OFF) across all RAM tiers for minimum PSS.
         * Game Vibes & interactive screensavers use Baseline JIT on <=4.5 GiB hosts
         * and DFG JIT (no FTL, 8 MiB reservation) on >=6 GiB hosts for locked 60 FPS. */
        if (g_host.vibes_mode || g_host.screensaver) {
            eff = (mem_kb > 0 && mem_kb <= 4500000L) ? JSGL_JIT_BASELINE : JSGL_JIT_DFG;
        } else {
            eff = JSGL_JIT_OFF;
        }
    }

    if (eff == JSGL_JIT_OFF) {
        jsc_options_set_boolean("useJIT", FALSE);
    } else if (eff == JSGL_JIT_BASELINE) {
        jsc_options_set_boolean("useDFGJIT", FALSE);
        jsc_options_set_boolean("useFTLJIT", FALSE);
        jsc_options_set_boolean("useConcurrentJIT", FALSE);
        uint32_t jit_res = (mem_kb > 0 && mem_kb <= 4500000L) ? (2u * 1024u * 1024u) : (4u * 1024u * 1024u);
        jsc_options_set_uint("jitMemoryReservationSize", jit_res);
    } else if (eff == JSGL_JIT_DFG) {
        jsc_options_set_boolean("useFTLJIT", FALSE);
        jsc_options_set_boolean("useConcurrentJIT", FALSE);
        jsc_options_set_uint("jitMemoryReservationSize", 8 * 1024 * 1024);
    }

    g_host.js = JSGlobalContextCreate(NULL);
    if (!g_host.js) return false;

    JSObjectRef global = JSContextGetGlobalObject(g_host.js);
    jsgl_set_fn(g_host.js, global, "__jsgl_log", native_console_log);
    jsgl_set_fn(g_host.js, global, "__jsgl_now", native_perf_now);
    jsgl_set_fn(g_host.js, global, "__jsgl_get_context", native_get_context);
    jsgl_set_fn(g_host.js, global, "__jsgl_canvas_resize", native_canvas_resize);
    jsgl_set_fn(g_host.js, global, "__jsgl_quit", native_quit);
    jsgl_set_fn(g_host.js, global, "__jsgl_set_inner_html", native_set_inner_html);
    jsgl_set_fn(g_host.js, global, "__jsgl_tripwire", native_tripwire);
    jsgl_set_fn(g_host.js, global, "__jsgl_ls_load", native_ls_load);
    jsgl_set_fn(g_host.js, global, "__jsgl_ls_save", native_ls_save);
    jsgl_canvas2d_init_globals(g_host.js);

    JSStringRef boot = JSStringCreateWithUTF8CString(JSGL_BOOTSTRAP_JS);
    JSValueRef exc = NULL;
    JSEvaluateScript(g_host.js, boot, NULL, NULL, 1, &exc);
    JSStringRelease(boot);
    if (exc) {
        jsgl_log_exception(g_host.js, exc, "bootstrap");
        return false;
    }
    jsgl_audio_init(g_host.js, g_host.vibes_mode || g_host.screensaver);
    jsgl_set_num(g_host.js, global, "innerWidth", (double)logical_w);
    jsgl_set_num(g_host.js, global, "innerHeight", (double)logical_h);
    jsgl_set_num(g_host.js, global, "devicePixelRatio", scale);
    g_host.ptr_dispatch_fn = (JSObjectRef)jsgl_get_prop(g_host.js, global, "__jsgl_dispatch_ptr");
    g_host.key_dispatch_fn = (JSObjectRef)jsgl_get_prop(g_host.js, global, "__jsgl_dispatch_key");
    g_host.wheel_dispatch_fn = (JSObjectRef)jsgl_get_prop(g_host.js, global, "__jsgl_dispatch_wheel");
    g_host.worker_efd = jsgl_worker_init(g_host.js, g_host.t0_ms);
    return true;
}

/* ---- Wayland + EGL setup ---- */

static void update_surface_size(void) {
    if (g_host.logical_w <= 0 || g_host.logical_h <= 0) return;
    int bw = (int)lround((double)g_host.logical_w * g_host.scale);
    int bh = (int)lround((double)g_host.logical_h * g_host.scale);
    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;
    /* Cap buffer pixels near 900p (~1.30M px) in background mode (keeping screensaver
     * crisp at 1440p) unless --no-cap, cutting Retina/4K GEM VRAM & fragment fill ~38%. */
    double eff_scale = g_host.scale;
    int64_t max_px = g_host.screensaver ? (2560LL * 1440LL) : (1440LL * 960LL);
    double target_px = g_host.screensaver ? (2560.0 * 1440.0) : (1440.0 * 900.0);
    if (!g_host.no_cap && (int64_t)bw * bh > max_px) {
        double ratio = sqrt(target_px / (double)((int64_t)bw * bh));
        bw = (int)lround(bw * ratio);
        bh = (int)lround(bh * ratio);
        eff_scale = (double)bw / (double)g_host.logical_w;
    }
    g_host.buf_w = bw;
    g_host.buf_h = bh;
    g_host.eff_scale = eff_scale;
    if (g_host.viewport) {
        wp_viewport_set_destination(g_host.viewport, g_host.logical_w, g_host.logical_h);
    }
    if (g_host.egl_win) {
        wl_egl_window_resize(g_host.egl_win, bw, bh, 0, 0);
    }
    if (g_host.gl) {
        jsgl_webgl2_resize(g_host.gl, bw, bh);
    }
    if (g_host.js) {
        JSObjectRef global = JSContextGetGlobalObject(g_host.js);
        jsgl_set_num(g_host.js, global, "innerWidth", g_host.logical_w);
        jsgl_set_num(g_host.js, global, "innerHeight", g_host.logical_h);
        jsgl_set_num(g_host.js, global, "devicePixelRatio", eff_scale);
        JSValueRef amb_v = jsgl_get_prop(g_host.js, global, "ambient");
        if (amb_v && JSValueIsObject(g_host.js, amb_v)) {
            jsgl_set_num(g_host.js, (JSObjectRef)amb_v, "scale", eff_scale);
        }
        JSStringRef s = JSStringCreateWithUTF8CString(
            "__jsgl_emit_ambient('scale', ambient.scale); dispatchEvent(new Event('resize'));");
        JSEvaluateScript(g_host.js, s, NULL, NULL, 1, NULL);
        JSStringRelease(s);
    }
}

static void on_layer_configure(void *data, struct zwlr_layer_surface_v1 *surf, uint32_t serial, uint32_t w, uint32_t h) {
    (void)data;
    zwlr_layer_surface_v1_ack_configure(surf, serial);
    if (w > 0 && h > 0) {
        g_host.logical_w = (int)w;
        g_host.logical_h = (int)h;
    }
    g_host.configured = true;
    update_surface_size();
}
static void on_layer_closed(void *data, struct zwlr_layer_surface_v1 *surf) {
    (void)data; (void)surf;
    g_quit = 1;
}
static const struct zwlr_layer_surface_v1_listener g_layer_listener = {
    .configure = on_layer_configure,
    .closed = on_layer_closed,
};

static void on_frac_scale(void *data, struct wp_fractional_scale_v1 *fs, uint32_t scale120) {
    (void)data; (void)fs;
    if (scale120 > 0) {
        g_host.scale = (double)scale120 / 120.0;
        if (g_host.configured) update_surface_size();
    }
}
static const struct wp_fractional_scale_v1_listener g_frac_listener = {
    .preferred_scale = on_frac_scale,
};

static double g_ptr_x = 0, g_ptr_y = 0;
static uint32_t g_ptr_buttons = 0;

static void on_ptr_enter(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)ser; (void)s;
    g_ptr_x = wl_fixed_to_double(x);
    g_ptr_y = wl_fixed_to_double(y);
}
static void on_ptr_leave(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *s) {
    (void)d; (void)p; (void)ser; (void)s;
}
static void on_ptr_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t sx, wl_fixed_t sy) {
    (void)d; (void)p; (void)t;
    g_ptr_x = wl_fixed_to_double(sx);
    g_ptr_y = wl_fixed_to_double(sy);
    jsgl_hud_on_pointer_motion(g_ptr_x, g_ptr_y);
    if (!g_host.js || !g_host.ptr_dispatch_fn) return;
    JSValueRef args[5] = {
        jsgl_str(g_host.js, "pointermove"),
        JSValueMakeNumber(g_host.js, g_ptr_x),
        JSValueMakeNumber(g_host.js, g_ptr_y),
        JSValueMakeNumber(g_host.js, 0),
        JSValueMakeNumber(g_host.js, (double)g_ptr_buttons),
    };
    JSObjectCallAsFunction(g_host.js, g_host.ptr_dispatch_fn, NULL, 5, args, NULL);
}
static void on_ptr_button(void *d, struct wl_pointer *p, uint32_t ser, uint32_t t, uint32_t btn, uint32_t state) {
    (void)d; (void)p; (void)ser; (void)t;
    if (!g_host.js || !g_host.ptr_dispatch_fn) return;
    int js_btn = (btn == 0x110) ? 0 : (btn == 0x112) ? 1 : (btn == 0x111) ? 2 : 0;
    uint32_t mask = (js_btn == 0) ? 1u : (js_btn == 2) ? 2u : 4u;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) g_ptr_buttons |= mask;
    else g_ptr_buttons &= ~mask;
    if (js_btn == 0 && state == WL_POINTER_BUTTON_STATE_PRESSED) {
        if (jsgl_hud_on_pointer_click(g_host.js, g_ptr_x, g_ptr_y)) return;
    }
    const char *ev = (state == WL_POINTER_BUTTON_STATE_PRESSED) ? "pointerdown" : "pointerup";
    JSValueRef args[5] = {
        jsgl_str(g_host.js, ev),
        JSValueMakeNumber(g_host.js, g_ptr_x),
        JSValueMakeNumber(g_host.js, g_ptr_y),
        JSValueMakeNumber(g_host.js, (double)js_btn),
        JSValueMakeNumber(g_host.js, (double)g_ptr_buttons),
    };
    JSObjectCallAsFunction(g_host.js, g_host.ptr_dispatch_fn, NULL, 5, args, NULL);
    if (js_btn == 0 && state == WL_POINTER_BUTTON_STATE_RELEASED) {
        JSValueRef cargs[5] = {
            jsgl_str(g_host.js, "click"),
            JSValueMakeNumber(g_host.js, g_ptr_x),
            JSValueMakeNumber(g_host.js, g_ptr_y),
            JSValueMakeNumber(g_host.js, 0),
            JSValueMakeNumber(g_host.js, (double)g_ptr_buttons),
        };
        JSObjectCallAsFunction(g_host.js, g_host.ptr_dispatch_fn, NULL, 5, cargs, NULL);
    }
}
static void on_ptr_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {
    (void)d; (void)p; (void)t;
    if (a != WL_POINTER_AXIS_VERTICAL_SCROLL || !g_host.js || !g_host.wheel_dispatch_fn) return;
    /* Scale Wayland ~15px/notch to browser ~90-100px/notch for responsive 3D camera zoom */
    JSValueRef args[3] = {
        JSValueMakeNumber(g_host.js, g_ptr_x),
        JSValueMakeNumber(g_host.js, g_ptr_y),
        JSValueMakeNumber(g_host.js, wl_fixed_to_double(v) * 6.0),
    };
    JSObjectCallAsFunction(g_host.js, g_host.wheel_dispatch_fn, NULL, 3, args, NULL);
}
static void on_ptr_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void on_ptr_axis_src(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void on_ptr_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)d; (void)p; (void)t; (void)a; }
static void on_ptr_axis_disc(void *d, struct wl_pointer *p, uint32_t a, int32_t dsc) { (void)d; (void)p; (void)a; (void)dsc; }
static const struct wl_pointer_listener g_ptr_listener = {
    .enter = on_ptr_enter, .leave = on_ptr_leave, .motion = on_ptr_motion,
    .button = on_ptr_button, .axis = on_ptr_axis, .frame = on_ptr_frame,
    .axis_source = on_ptr_axis_src, .axis_stop = on_ptr_axis_stop, .axis_discrete = on_ptr_axis_disc,
};

static void on_kb_keymap(void *d, struct wl_keyboard *k, uint32_t fmt, int32_t fd, uint32_t sz) {
    (void)d; (void)k;
    if (fmt != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
    char *map = mmap(NULL, sz, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;
    if (g_host.xkb_state) { xkb_state_unref(g_host.xkb_state); g_host.xkb_state = NULL; }
    if (g_host.xkb_keymap) { xkb_keymap_unref(g_host.xkb_keymap); g_host.xkb_keymap = NULL; }
    g_host.xkb_keymap = xkb_keymap_new_from_string(g_host.xkb_ctx, map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map, sz);
    if (g_host.xkb_keymap) g_host.xkb_state = xkb_state_new(g_host.xkb_keymap);
}
static void on_kb_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *keys) { (void)d; (void)k; (void)s; (void)sf; (void)keys; }
static void on_kb_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) { (void)d; (void)k; (void)s; (void)sf; }
static void on_kb_key(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t t, uint32_t key, uint32_t state) {
    (void)d; (void)k; (void)ser; (void)t;
    if (!g_host.js || !g_host.xkb_state) return;
    xkb_keysym_t sym = xkb_state_key_get_one_sym(g_host.xkb_state, key + 8);
    if (g_host.screensaver && state == WL_KEYBOARD_KEY_STATE_PRESSED && (sym == XKB_KEY_q || sym == XKB_KEY_Q)) {
        g_quit = 1;
        return;
    }
    char key_str[32] = {0};
    xkb_state_key_get_utf8(g_host.xkb_state, key + 8, key_str, sizeof(key_str));
    const char *code_str = "";
    char kc[16] = {0};
    switch (sym) {
        case XKB_KEY_space: code_str = "Space"; snprintf(key_str, sizeof(key_str), " "); break;
        case XKB_KEY_Escape: code_str = "Escape"; snprintf(key_str, sizeof(key_str), "Escape"); break;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: code_str = "Enter"; snprintf(key_str, sizeof(key_str), "Enter"); break;
        case XKB_KEY_BackSpace: code_str = "Backspace"; snprintf(key_str, sizeof(key_str), "Backspace"); break;
        case XKB_KEY_Tab: code_str = "Tab"; snprintf(key_str, sizeof(key_str), "Tab"); break;
        case XKB_KEY_Left: code_str = "ArrowLeft"; snprintf(key_str, sizeof(key_str), "ArrowLeft"); break;
        case XKB_KEY_Right: code_str = "ArrowRight"; snprintf(key_str, sizeof(key_str), "ArrowRight"); break;
        case XKB_KEY_Up: code_str = "ArrowUp"; snprintf(key_str, sizeof(key_str), "ArrowUp"); break;
        case XKB_KEY_Down: code_str = "ArrowDown"; snprintf(key_str, sizeof(key_str), "ArrowDown"); break;
        case XKB_KEY_Shift_L: code_str = "ShiftLeft"; snprintf(key_str, sizeof(key_str), "Shift"); break;
        case XKB_KEY_Shift_R: code_str = "ShiftRight"; snprintf(key_str, sizeof(key_str), "Shift"); break;
        case XKB_KEY_Control_L: code_str = "ControlLeft"; snprintf(key_str, sizeof(key_str), "Control"); break;
        case XKB_KEY_Control_R: code_str = "ControlRight"; snprintf(key_str, sizeof(key_str), "Control"); break;
        case XKB_KEY_Alt_L: code_str = "AltLeft"; snprintf(key_str, sizeof(key_str), "Alt"); break;
        case XKB_KEY_Alt_R: code_str = "AltRight"; snprintf(key_str, sizeof(key_str), "Alt"); break;
        case XKB_KEY_minus: code_str = "Minus"; break;
        case XKB_KEY_equal: code_str = "Equal"; break;
        case XKB_KEY_bracketleft: code_str = "BracketLeft"; break;
        case XKB_KEY_bracketright: code_str = "BracketRight"; break;
        default:
            if (sym >= 'a' && sym <= 'z') {
                snprintf(kc, sizeof(kc), "Key%c", (char)(sym - 32));
                code_str = kc;
            } else if (sym >= 'A' && sym <= 'Z') {
                snprintf(kc, sizeof(kc), "Key%c", (char)sym);
                code_str = kc;
            } else if (sym >= '0' && sym <= '9') {
                snprintf(kc, sizeof(kc), "Digit%c", (char)sym);
                code_str = kc;
            } else if (sym >= XKB_KEY_F1 && sym <= XKB_KEY_F12) {
                snprintf(kc, sizeof(kc), "F%u", (unsigned)(sym - XKB_KEY_F1 + 1));
                code_str = kc;
                snprintf(key_str, sizeof(key_str), "%s", kc);
            }
            break;
    }
    const char *ev = (state == WL_KEYBOARD_KEY_STATE_PRESSED) ? "keydown" : "keyup";
    if (g_host.key_dispatch_fn) {
        bool sh = xkb_state_mod_name_is_active(g_host.xkb_state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
        bool ct = xkb_state_mod_name_is_active(g_host.xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
        bool al = xkb_state_mod_name_is_active(g_host.xkb_state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
        bool me = xkb_state_mod_name_is_active(g_host.xkb_state, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE) > 0;
        int kcode = 0;
        if (sym == XKB_KEY_space) kcode = 32;
        else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) kcode = 13;
        else if (sym == XKB_KEY_Escape) kcode = 27;
        else if (sym == XKB_KEY_BackSpace) kcode = 8;
        else if (sym == XKB_KEY_Tab) kcode = 9;
        else if (sym == XKB_KEY_Left) kcode = 37;
        else if (sym == XKB_KEY_Up) kcode = 38;
        else if (sym == XKB_KEY_Right) kcode = 39;
        else if (sym == XKB_KEY_Down) kcode = 40;
        else if (sym >= 'a' && sym <= 'z') kcode = (int)(sym - 32);
        else if (sym >= 'A' && sym <= 'Z') kcode = (int)sym;
        else if (sym >= '0' && sym <= '9') kcode = (int)sym;
        JSValueRef args[9] = {
            jsgl_str(g_host.js, ev),
            jsgl_str(g_host.js, code_str),
            jsgl_str(g_host.js, key_str),
            JSValueMakeBoolean(g_host.js, false),
            JSValueMakeBoolean(g_host.js, sh),
            JSValueMakeBoolean(g_host.js, ct),
            JSValueMakeBoolean(g_host.js, al),
            JSValueMakeBoolean(g_host.js, me),
            JSValueMakeNumber(g_host.js, (double)kcode),
        };
        JSObjectCallAsFunction(g_host.js, g_host.key_dispatch_fn, NULL, 9, args, NULL);
    }
}
static void on_kb_mods(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    (void)d; (void)k; (void)ser;
    if (g_host.xkb_state) xkb_state_update_mask(g_host.xkb_state, dep, lat, lock, 0, 0, grp);
}
static void on_kb_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t del) { (void)d; (void)k; (void)r; (void)del; }
static const struct wl_keyboard_listener g_kb_listener = {
    .keymap = on_kb_keymap, .enter = on_kb_enter, .leave = on_kb_leave,
    .key = on_kb_key, .modifiers = on_kb_mods, .repeat_info = on_kb_repeat,
};

static void on_seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !g_host.pointer) {
        g_host.pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(g_host.pointer, &g_ptr_listener, NULL);
    }
    const char *kb_env = getenv("OMARCHY_AMBIENT_KEYBOARD");
    bool want_kb = g_host.screensaver || g_host.vibes_mode ||
                   (kb_env && (strcmp(kb_env, "exclusive") == 0 || strcmp(kb_env, "on_demand") == 0));
    if (want_kb && (caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g_host.keyboard) {
        g_host.keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(g_host.keyboard, &g_kb_listener, NULL);
    }
}
static void on_seat_name(void *d, struct wl_seat *s, const char *n) { (void)d; (void)s; (void)n; }
static const struct wl_seat_listener g_seat_listener = { .capabilities = on_seat_caps, .name = on_seat_name };

static void on_out_geom(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sp, const char *mk, const char *md, int32_t tr) {
    (void)d; (void)o; (void)x; (void)y; (void)pw; (void)ph; (void)sp; (void)mk; (void)md; (void)tr;
}
static void on_out_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) {
    (void)d; (void)o; (void)f; (void)w; (void)h; (void)r;
}
static void on_out_done(void *d, struct wl_output *o) { (void)d; (void)o; }
static void on_out_scale(void *d, struct wl_output *o, int32_t f) { (void)d; (void)o; (void)f; }
static void on_out_name(void *d, struct wl_output *o, const char *name) {
    JsglOutputSlot *slot = (JsglOutputSlot *)d;
    if (!slot || !name) return;
    snprintf(slot->name, sizeof(slot->name), "%s", name);
    if (g_host.target_output_name[0] && strcmp(name, g_host.target_output_name) == 0) {
        g_host.target_output = o;
        g_host.target_output_id = slot->id;
    }
}
static void on_out_desc(void *d, struct wl_output *o, const char *desc) { (void)d; (void)o; (void)desc; }
static const struct wl_output_listener g_out_listener = {
    .geometry = on_out_geom, .mode = on_out_mode, .done = on_out_done,
    .scale = on_out_scale, .name = on_out_name, .description = on_out_desc,
};

static void on_frame_done(void *d, struct wl_callback *cb, uint32_t time) {
    (void)d; (void)time;
    wl_callback_destroy(cb);
    g_host.frame_cb = NULL;
    g_host.unacked_frames = 0;
}
static const struct wl_callback_listener g_frame_listener = { .done = on_frame_done };

static void on_reg_global(void *d, struct wl_registry *reg, uint32_t id, const char *iface, uint32_t ver) {
    (void)d;
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        g_host.compositor = wl_registry_bind(reg, id, &wl_compositor_interface, ver < 4 ? ver : 4);
    } else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        g_host.layer_shell = wl_registry_bind(reg, id, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4);
    } else if (strcmp(iface, wp_viewporter_interface.name) == 0) {
        g_host.viewporter = wl_registry_bind(reg, id, &wp_viewporter_interface, 1);
    } else if (strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        g_host.frac_mgr = wl_registry_bind(reg, id, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (strcmp(iface, wl_seat_interface.name) == 0 && !g_host.seat) {
        g_host.seat = wl_registry_bind(reg, id, &wl_seat_interface, ver < 5 ? ver : 5);
        wl_seat_add_listener(g_host.seat, &g_seat_listener, NULL);
    } else if (strcmp(iface, wl_output_interface.name) == 0 && g_host.output_count < 16) {
        JsglOutputSlot *slot = &g_host.outputs[g_host.output_count++];
        slot->id = id;
        slot->name[0] = '\0';
        slot->wl = wl_registry_bind(reg, id, &wl_output_interface, ver < 4 ? ver : 4);
        wl_output_add_listener(slot->wl, &g_out_listener, slot);
    }
}
static void on_reg_remove(void *d, struct wl_registry *r, uint32_t id) {
    (void)d; (void)r;
    if (g_host.target_output_id != 0 && id == g_host.target_output_id) g_quit = 1;
}
static const struct wl_registry_listener g_reg_listener = { .global = on_reg_global, .global_remove = on_reg_remove };

static bool init_wayland_and_egl(void) {
    g_host.scale = 1.0;
    g_host.logical_w = 1280;
    g_host.logical_h = 720;
    g_host.xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

    g_host.display = wl_display_connect(NULL);
    if (!g_host.display) { fprintf(stderr, "jsgl: no Wayland display\n"); return false; }
    g_host.registry = wl_display_get_registry(g_host.display);
    wl_registry_add_listener(g_host.registry, &g_reg_listener, NULL);
    wl_display_roundtrip(g_host.display);
    wl_display_roundtrip(g_host.display);

    if (!g_host.compositor || !g_host.layer_shell) {
        fprintf(stderr, "jsgl: missing wl_compositor or zwlr_layer_shell_v1\n");
        return false;
    }
    if (g_host.target_output_name[0] && !g_host.target_output) {
        fprintf(stderr, "jsgl: requested output '%s' not found\n", g_host.target_output_name);
        return false;
    }

    g_host.surface = wl_compositor_create_surface(g_host.compositor);
    uint32_t layer = g_host.screensaver ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
    const char *layer_env = getenv("OMARCHY_AMBIENT_LAYER");
    if (layer_env && layer_env[0]) {
        if (strcmp(layer_env, "background") == 0) layer = ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
        else if (strcmp(layer_env, "bottom") == 0) layer = ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
        else if (strcmp(layer_env, "top") == 0) layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
        else if (strcmp(layer_env, "overlay") == 0) layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    }
    const char *ns_env = getenv("OMARCHY_AMBIENT_NAMESPACE");
    const char *ns = (ns_env && ns_env[0]) ? ns_env : (g_host.screensaver ? "omarchy-ambient-screensaver" : "omarchy-ambient-jsgl");
    g_host.layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        g_host.layer_shell, g_host.surface, g_host.target_output, layer, ns);
    zwlr_layer_surface_v1_set_anchor(g_host.layer_surface,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(g_host.layer_surface, -1);
    uint32_t kb_mode = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    g_host.deferred_kb_on_demand = false;
    const char *kb_env = getenv("OMARCHY_AMBIENT_KEYBOARD");
    if (g_host.screensaver || (kb_env && strcmp(kb_env, "exclusive") == 0)) {
        kb_mode = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
    } else if ((!kb_env || strcmp(kb_env, "none") != 0) &&
               (g_host.vibes_mode || (kb_env && strcmp(kb_env, "on_demand") == 0))) {
        /* Map with NONE first and upgrade to ON_DEMAND after first commit so
         * Hyprland 0.57+ does not steal keyboard focus on layer map. */
        g_host.deferred_kb_on_demand = true;
    }
    zwlr_layer_surface_v1_set_keyboard_interactivity(g_host.layer_surface, kb_mode);
    zwlr_layer_surface_v1_add_listener(g_host.layer_surface, &g_layer_listener, NULL);

    if (g_host.viewporter) g_host.viewport = wp_viewporter_get_viewport(g_host.viewporter, g_host.surface);
    if (g_host.frac_mgr) {
        g_host.frac_scale = wp_fractional_scale_manager_v1_get_fractional_scale(g_host.frac_mgr, g_host.surface);
        wp_fractional_scale_v1_add_listener(g_host.frac_scale, &g_frac_listener, NULL);
    }

    wl_surface_commit(g_host.surface);
    while (!g_host.configured && wl_display_dispatch(g_host.display) >= 0) {}
    /* Catch fractional_scale.preferred_scale before creating the EGL swapchain so
     * Mesa never allocates & discards a full-size initial swapchain in bo-cache. */
    wl_display_roundtrip(g_host.display);

    g_host.egl_dpy = eglGetDisplay((EGLNativeDisplayType)g_host.display);
    if (g_host.egl_dpy == EGL_NO_DISPLAY || !eglInitialize(g_host.egl_dpy, NULL, NULL)) {
        fprintf(stderr, "jsgl: eglInitialize failed\n");
        return false;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfg_attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
        EGL_NONE
    };
    EGLint n = 0;
    if (!eglChooseConfig(g_host.egl_dpy, cfg_attrs, &g_host.egl_cfg, 1, &n) || n < 1) {
        fprintf(stderr, "jsgl: eglChooseConfig failed\n");
        return false;
    }
    const char *egl_exts = eglQueryString(g_host.egl_dpy, EGL_EXTENSIONS);
    bool has_robust = egl_exts && strstr(egl_exts, "EGL_EXT_create_context_robustness") != NULL;
    EGLint ctx_attrs_robust[] = {
        EGL_CONTEXT_CLIENT_VERSION, 3,
        EGL_CONTEXT_OPENGL_ROBUST_ACCESS_EXT, EGL_TRUE,
        EGL_NONE
    };
    EGLint ctx_attrs_plain[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    g_host.egl_ctx = eglCreateContext(g_host.egl_dpy, g_host.egl_cfg, EGL_NO_CONTEXT,
                                      has_robust ? ctx_attrs_robust : ctx_attrs_plain);
    if (g_host.egl_ctx == EGL_NO_CONTEXT && has_robust) {
        g_host.egl_ctx = eglCreateContext(g_host.egl_dpy, g_host.egl_cfg, EGL_NO_CONTEXT, ctx_attrs_plain);
    }
    if (g_host.egl_ctx == EGL_NO_CONTEXT) {
        fprintf(stderr, "jsgl: eglCreateContext GLES3 failed\n");
        return false;
    }
    g_host.egl_win = wl_egl_window_create(g_host.surface, g_host.buf_w, g_host.buf_h);
    g_host.egl_surf = eglCreateWindowSurface(g_host.egl_dpy, g_host.egl_cfg, (EGLNativeWindowType)g_host.egl_win, NULL);
    if (!eglMakeCurrent(g_host.egl_dpy, g_host.egl_surf, g_host.egl_surf, g_host.egl_ctx)) {
        fprintf(stderr, "jsgl: eglMakeCurrent failed\n");
        return false;
    }
    eglSwapInterval(g_host.egl_dpy, 0);
    return true;
}

static void teardown_host(void) {
    jsgl_audio_shutdown();
    if (g_host.theme_ifd >= 0) { close(g_host.theme_ifd); g_host.theme_ifd = -1; }
    if (g_host.js) {
        jsgl_worker_shutdown_all(g_host.js);
        g_host.worker_efd = -1;
        jsgl_hud_destroy(g_host.js);
        if (g_host.gl_canvas) { JSValueUnprotect(g_host.js, g_host.gl_canvas); g_host.gl_canvas = NULL; }
        if (g_host.gl_js_obj) { JSValueUnprotect(g_host.js, g_host.gl_js_obj); g_host.gl_js_obj = NULL; }
        jsgl_webgl2_destroy(g_host.gl); g_host.gl = NULL;
        jsgl_page_free(&g_host.page);
        JSGlobalContextRelease(g_host.js); g_host.js = NULL;
    }
    if (g_host.egl_dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_host.egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_host.egl_surf != EGL_NO_SURFACE) eglDestroySurface(g_host.egl_dpy, g_host.egl_surf);
        if (g_host.egl_ctx != EGL_NO_CONTEXT) eglDestroyContext(g_host.egl_dpy, g_host.egl_ctx);
        eglTerminate(g_host.egl_dpy);
        g_host.egl_dpy = EGL_NO_DISPLAY;
    }
    if (g_host.frame_cb) { wl_callback_destroy(g_host.frame_cb); g_host.frame_cb = NULL; }
    if (g_host.egl_win) { wl_egl_window_destroy(g_host.egl_win); g_host.egl_win = NULL; }
    if (g_host.layer_surface) { zwlr_layer_surface_v1_destroy(g_host.layer_surface); g_host.layer_surface = NULL; }
    if (g_host.viewport) { wp_viewport_destroy(g_host.viewport); g_host.viewport = NULL; }
    if (g_host.frac_scale) { wp_fractional_scale_v1_destroy(g_host.frac_scale); g_host.frac_scale = NULL; }
    if (g_host.surface) { wl_surface_destroy(g_host.surface); g_host.surface = NULL; }
    if (g_host.display) { wl_display_disconnect(g_host.display); g_host.display = NULL; }
}

static void write_stamp(const char *status) {
    if (!g_host.stamp_path[0]) return;
    FILE *f = fopen(g_host.stamp_path, "w");
    if (f) { fprintf(f, "%s\n", status); fclose(f); }
}

static int fallback_or_exit75_ex(const char *reason, bool write_fb_stamp) {
    fprintf(stderr, "omarchy-ambient-jsgl: fallback (%s)\n", reason ? reason : "gate");
    if (write_fb_stamp) write_stamp("fallback");
    else if (g_host.stamp_path[0]) unlink(g_host.stamp_path);
    teardown_host();
    if (g_host.fallback_bin[0] && access(g_host.fallback_bin, X_OK) == 0) {
        unsetenv("OMARCHY_AMBIENT_JSGL_FALLBACK");
        if (g_host.fallback_preload[0]) setenv("LD_PRELOAD", g_host.fallback_preload, 1);
        char **av = calloc((size_t)g_host.orig_argc + 1, sizeof(char *));
        av[0] = g_host.fallback_bin;
        int n = 1;
        for (int i = 1; i < g_host.orig_argc; i++) {
            /* Strip jsgl-only flags before exec'ing omarchy-ambient-web */
            if (strncmp(g_host.orig_argv[i], "--jit=", 6) == 0 ||
                strcmp(g_host.orig_argv[i], "--no-cap") == 0 ||
                strcmp(g_host.orig_argv[i], "--vibes") == 0) continue;
            if ((strcmp(g_host.orig_argv[i], "--fps") == 0 ||
                 strcmp(g_host.orig_argv[i], "--bench-frames") == 0 ||
                 strcmp(g_host.orig_argv[i], "--dump-frame") == 0) && i + 1 < g_host.orig_argc) {
                i++;
                continue;
            }
            av[n++] = g_host.orig_argv[i];
        }
        av[n] = NULL;
        execv(g_host.fallback_bin, av);
        perror("omarchy-ambient-jsgl: execv fallback failed");
    }
    return 75;
}

static int fallback_or_exit75(const char *reason) {
    return fallback_or_exit75_ex(reason, true);
}

/* ---- Pure CPU self-test (safe on NODE, zero GPU/Wayland) ---- */

static int run_self_test(void) {
    printf("jsgl --self-test:\n");
    if (!jsgl_webgl2_self_test()) { fprintf(stderr, "FAIL webgl2_self_test\n"); return 1; }
    printf("ok   webgl2 BGRA->RGBA premultiply + UNPACK_FLIP_Y\n");

    if (!init_js_vm(JSGL_JIT_OFF, 1280, 720, 1.0)) { fprintf(stderr, "FAIL init_js_vm\n"); return 1; }
    printf("ok   JSC VM init (LLInt useJIT=0)\n");

    /* Verify compound CSS selector matching ([data-do], [data-choice], tag.class) + click dispatch */
    {
        const char *dom_test =
            "(function(){\n"
            "  const d = document.createElement('div'); d.id = 'hud';\n"
            "  d.innerHTML = '<button class=\"icon lit\" data-do=\"new\">New</button><button data-choice=\"hard\">Hard</button>';\n"
            "  document.body.appendChild(d);\n"
            "  const b1 = document.querySelectorAll('[data-do]');\n"
            "  const b2 = document.querySelectorAll('button.lit[data-do=\"new\"]');\n"
            "  const b3 = document.querySelectorAll('[data-choice=hard]');\n"
            "  let clicked = '';\n"
            "  if (b1.length !== 1 || b2.length !== 1 || b3.length !== 1) return false;\n"
            "  b1[0].addEventListener('click', () => { clicked = b1[0].dataset.do; });\n"
            "  __jsgl_dispatch_click(b1[0], 10, 10);\n"
            "  let onhit = 0; b3[0].onclick = () => { onhit++; };\n"
            "  __jsgl_dispatch_click(b3[0], 20, 20);\n"
            "  d.remove();\n"
            "  return clicked === 'new' && onhit === 1;\n"
            "})();";
        JSStringRef sc = JSStringCreateWithUTF8CString(dom_test);
        JSValueRef exc = NULL;
        JSValueRef res = JSEvaluateScript(g_host.js, sc, NULL, NULL, 1, &exc);
        JSStringRelease(sc);
        if (exc || !jsgl_to_bool(g_host.js, res)) {
            if (exc) jsgl_log_exception(g_host.js, exc, "dom_selector_self_test");
            fprintf(stderr, "FAIL dom_selector_self_test\n");
            return 1;
        }
        printf("ok   DOM compound/[attr] selector + click/onclick dispatch\n");
    }

    if (!jsgl_canvas2d_self_test(g_host.js)) { fprintf(stderr, "FAIL canvas2d_self_test\n"); return 1; }
    printf("ok   canvas2d Cairo gradient + Path2D + Pango measureText\n");

    if (!jsgl_esm_self_test(g_host.js)) { fprintf(stderr, "FAIL esm_self_test\n"); return 1; }
    printf("ok   ESM static linker (including real three.module.js + three.core.js)\n");

    if (!jsgl_worker_self_test(g_host.js)) { fprintf(stderr, "FAIL worker_self_test\n"); return 1; }
    printf("ok   Worker pthread + binary structuredClone + TypedArray zero-copy transfer\n");

    if (!jsgl_audio_self_test(g_host.js)) { fprintf(stderr, "FAIL audio_self_test\n"); return 1; }
    printf("ok   PipeWire 5-node Web Audio synth (Osc + Gain + Biquad + BufferSource)\n");

    double pss = 0, anon = 0, fl = 0, gem = 0, gem_net = 0;
    read_self_memory(&pss, &anon, &fl, &gem, &gem_net);
    printf("ok   CPU self-test memory: PSS=%.1f MiB (anon=%.1f, file=%.1f)\n", pss, anon, fl);
    JSGlobalContextRelease(g_host.js);
    printf("jsgl self-test: PASS\n");
    return 0;
}

static char *find_ambient_web_dir(const char *argv0) {
    (void)argv0;
    const char *env = getenv("OMARCHY_AMBIENT_WEB_LIB");
    if (env && env[0] && access(env, R_OK) == 0) {
        char *r = realpath(env, NULL);
        if (r) return r;
    }
    struct stat st;
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0 && (size_t)n < sizeof(exe) - 1) {
        exe[n] = '\0';
        char *slash = strrchr(exe, '/');
        if (slash && slash != exe) {
            *slash = '\0';
            static const char *const rels[] = {"", "/../web", "/../lib/omarchy-ambient/web"};
            for (size_t i = 0; i < sizeof(rels) / sizeof(rels[0]); i++) {
                char dir[PATH_MAX], probe[PATH_MAX];
                if (snprintf(dir, sizeof(dir), "%s%s", exe, rels[i]) >= (int)sizeof(dir)) continue;
                if (snprintf(probe, sizeof(probe), "%s/lib/three/three.module.js", dir) >= (int)sizeof(probe)) continue;
                if (stat(probe, &st) == 0 && S_ISREG(st.st_mode)) {
                    char *r = realpath(dir, NULL);
                    if (r) return r;
                }
            }
        }
    }
    static const char *const sys_dirs[] = {"/usr/lib/omarchy-ambient/web", "/usr/local/lib/omarchy-ambient/web"};
    for (size_t i = 0; i < sizeof(sys_dirs) / sizeof(sys_dirs[0]); i++) {
        char probe[PATH_MAX];
        if (snprintf(probe, sizeof(probe), "%s/lib/three/three.module.js", sys_dirs[i]) >= (int)sizeof(probe)) continue;
        if (stat(probe, &st) == 0 && S_ISREG(st.st_mode)) {
            char *r = realpath(sys_dirs[i], NULL);
            if (r) return r;
        }
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        char dir[PATH_MAX], probe[PATH_MAX];
        if (snprintf(dir, sizeof(dir), "%s/.local/lib/omarchy-ambient/web", home) < (int)sizeof(dir) &&
            snprintf(probe, sizeof(probe), "%s/lib/three/three.module.js", dir) < (int)sizeof(probe) &&
            stat(probe, &st) == 0 && S_ISREG(st.st_mode)) {
            char *r = realpath(dir, NULL);
            if (r) return r;
        }
    }
    return NULL;
}

static bool resolve_html_target(const char *arg_path, char *out_path, size_t out_sz) {
    struct stat st;
    if (arg_path && arg_path[0]) {
        if (stat(arg_path, &st) == 0 && S_ISREG(st.st_mode)) {
            snprintf(out_path, out_sz, "%s", arg_path);
            return true;
        }
        const char *sdir = getenv("OMARCHY_AMBIENT_SOURCE_DIR");
        if (sdir && sdir[0]) {
            snprintf(out_path, out_sz, "%s/%s", sdir, arg_path);
            if (stat(out_path, &st) == 0 && S_ISREG(st.st_mode)) return true;
            snprintf(out_path, out_sz, "%s/%s/index.html", sdir, arg_path);
            if (stat(out_path, &st) == 0 && S_ISREG(st.st_mode)) return true;
        }
        return false;
    }
    const char *sdir = getenv("OMARCHY_AMBIENT_SOURCE_DIR");
    if (sdir && sdir[0]) {
        const char *page_env = getenv("OMARCHY_AMBIENT_SETTING_PAGE");
        if (page_env && page_env[0]) {
            snprintf(out_path, out_sz, "%s/%s", sdir, page_env);
            if (stat(out_path, &st) == 0 && S_ISREG(st.st_mode)) return true;
        }
        snprintf(out_path, out_sz, "%s/index.html", sdir);
        if (stat(out_path, &st) == 0 && S_ISREG(st.st_mode)) return true;
    }
    return false;
}

static int run_check(void) {
    jsc_options_set_boolean("useJIT", FALSE);
    JSGlobalContextRef ctx = JSGlobalContextCreate(NULL);
    if (!ctx) return 1;
    JSGlobalContextRelease(ctx);
    return 0;
}

static int run_probe(const char *argv0, const char *arg_path) {
    char target[PATH_MAX];
    if (!resolve_html_target(arg_path, target, sizeof(target))) {
        fprintf(stderr, "jsgl --probe: cannot resolve html target '%s'\n", arg_path ? arg_path : "");
        return 75;
    }
    jsc_options_set_boolean("useJIT", FALSE);
    JSGlobalContextRef ctx = JSGlobalContextCreate(NULL);
    if (!ctx) return 75;
    char *web_dir = find_ambient_web_dir(argv0);
    char reason[256] = {0};
    bool ok = jsgl_page_probe(ctx, target, web_dir, true, reason, sizeof(reason));
    free(web_dir);
    JSGlobalContextRelease(ctx);
    if (!ok) {
        fprintf(stderr, "jsgl --probe: fallback (%s)\n", reason);
        return 75;
    }
    return 0;
}

static void update_timer_fps(int tfd, int fps) {
    if (fps < 1) fps = 1;
    if (fps > 120) fps = 120;
    g_host.effective_fps = fps;
    long ns_step = 1000000000L / fps;
    struct itimerspec its = {
        .it_interval = { .tv_sec = ns_step / 1000000000L, .tv_nsec = ns_step % 1000000000L },
        .it_value = { .tv_sec = 0, .tv_nsec = 1000000L },
    };
    timerfd_settime(tfd, 0, &its, NULL);
}

int main(int argc, char **argv) {
    memset(&g_host, 0, sizeof(g_host));
    g_host.theme_ifd = -1;
    g_host.worker_efd = -1;
    g_host.t0_ms = jsgl_now_ms();
    g_host.target_fps = 60;
    g_host.orig_argc = argc;
    g_host.orig_argv = argv;
    snprintf(g_host.pause_mode, sizeof(g_host.pause_mode), "%s",
             getenv("OMARCHY_AMBIENT_PAUSE") ? getenv("OMARCHY_AMBIENT_PAUSE") : "stop");
    snprintf(g_host.battery_mode, sizeof(g_host.battery_mode), "%s",
             getenv("OMARCHY_AMBIENT_ON_BATTERY") ? getenv("OMARCHY_AMBIENT_ON_BATTERY") : "20fps");
    if (getenv("OMARCHY_AMBIENT_OUTPUT"))
        snprintf(g_host.target_output_name, sizeof(g_host.target_output_name), "%s", getenv("OMARCHY_AMBIENT_OUTPUT"));
    if (getenv("OMARCHY_AMBIENT_SOURCE"))
        snprintf(g_host.source_name, sizeof(g_host.source_name), "%s", getenv("OMARCHY_AMBIENT_SOURCE"));
    if (getenv("OMARCHY_AMBIENT_PLACEMENT") && strcmp(getenv("OMARCHY_AMBIENT_PLACEMENT"), "screensaver") == 0)
        g_host.screensaver = true;
    if ((getenv("OMARCHY_AMBIENT_WEB_MODE") && strcmp(getenv("OMARCHY_AMBIENT_WEB_MODE"), "vibes") == 0) ||
        (getenv("OMARCHY_AMBIENT_SETTING_VIBES") && strcmp(getenv("OMARCHY_AMBIENT_SETTING_VIBES"), "1") == 0))
        g_host.vibes_mode = true;
    if (getenv("OMARCHY_AMBIENT_SETTING_FPS")) {
        int f = atoi(getenv("OMARCHY_AMBIENT_SETTING_FPS"));
        if (f > 0 && f <= 120) g_host.target_fps = f;
    }
    if (getenv("OMARCHY_AMBIENT_JSGL_FALLBACK"))
        snprintf(g_host.fallback_bin, sizeof(g_host.fallback_bin), "%s", getenv("OMARCHY_AMBIENT_JSGL_FALLBACK"));
    if (getenv("OMARCHY_AMBIENT_JSGL_FALLBACK_PRELOAD"))
        snprintf(g_host.fallback_preload, sizeof(g_host.fallback_preload), "%s", getenv("OMARCHY_AMBIENT_JSGL_FALLBACK_PRELOAD"));
    if (getenv("OMARCHY_AMBIENT_JSGL_STAMP"))
        snprintf(g_host.stamp_path, sizeof(g_host.stamp_path), "%s", getenv("OMARCHY_AMBIENT_JSGL_STAMP"));

    JsglJitMode jit_mode = JSGL_JIT_AUTO;
    const char *html_arg = NULL;
    bool probe_mode = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--self-test") == 0) return run_self_test();
        else if (strcmp(argv[i], "--check") == 0) return run_check();
        else if (strcmp(argv[i], "--probe") == 0) probe_mode = true;
        else if (strcmp(argv[i], "--screensaver") == 0) g_host.screensaver = true;
        else if (strcmp(argv[i], "--vibes") == 0) g_host.vibes_mode = true;
        else if (strcmp(argv[i], "--no-cap") == 0) g_host.no_cap = true;
        else if (strcmp(argv[i], "--jit=off") == 0) jit_mode = JSGL_JIT_OFF;
        else if (strcmp(argv[i], "--jit=baseline") == 0) jit_mode = JSGL_JIT_BASELINE;
        else if (strcmp(argv[i], "--jit=dfg") == 0) jit_mode = JSGL_JIT_DFG;
        else if (strcmp(argv[i], "--jit=auto") == 0) jit_mode = JSGL_JIT_AUTO;
        else if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) g_host.target_fps = atoi(argv[++i]);
        else if (strcmp(argv[i], "--bench-frames") == 0 && i + 1 < argc) g_host.bench_frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--dump-frame") == 0 && i + 1 < argc) snprintf(g_host.dump_frame_path, sizeof(g_host.dump_frame_path), "%s", argv[++i]);
        else if (argv[i][0] != '-') html_arg = argv[i];
    }

    if (probe_mode) return run_probe(argv[0], html_arg);

    char html_path[PATH_MAX];
    if (!resolve_html_target(html_arg, html_path, sizeof(html_path))) {
        fprintf(stderr, "usage: omarchy-ambient-jsgl [--check] [--probe] [--self-test] [--screensaver] [--no-cap] [--jit=off|baseline|dfg|auto] [--fps N] [--bench-frames N] [--dump-frame out.png] [index.html|choice]\n");
        return 2;
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGCONT, on_sigcont);

    /* Transient Wayland/EGL environment failures must NOT permanently poison the scene stamp */
    if (!init_wayland_and_egl()) return fallback_or_exit75_ex("wayland/egl init failed", false);
    init_storage_path(html_path);
    if (!init_js_vm(jit_mode, g_host.logical_w, g_host.logical_h,
                    g_host.eff_scale > 0.0 ? g_host.eff_scale : g_host.scale)) {
        return fallback_or_exit75("jsc vm init failed");
    }

    g_host.on_battery = detect_on_battery();
    g_host.pcore_uclamp = detect_pcore_uclamp();
    apply_pcore_uclamp((g_host.vibes_mode || g_host.screensaver) && !g_host.on_battery);
    g_host.effective_fps = g_host.target_fps;
    if (g_host.on_battery && strncmp(g_host.battery_mode, "20", 2) == 0 && g_host.effective_fps > 20)
        g_host.effective_fps = 20;

    om_theme_load(&g_host.theme);
    populate_ambient_env(g_host.js);
    apply_theme_to_js(g_host.js, &g_host.theme);
    g_host.theme_ifd = setup_theme_inotify();

    char *web_dir = find_ambient_web_dir(argv[0]);
    char err[512] = {0};
    double t_load0 = jsgl_now_ms();
    if (!jsgl_page_load_and_run(g_host.js, &g_host.page, html_path, web_dir, err, sizeof(err))) {
        free(web_dir);
        return fallback_or_exit75(err);
    }
    free(web_dir);
    double t_load_ms = jsgl_now_ms() - t_load0;

    /* Fire DOMContentLoaded + load */
    JSStringRef ev_code = JSStringCreateWithUTF8CString(
        "document.dispatchEvent(new Event('DOMContentLoaded')); dispatchEvent(new Event('load'));");
    JSValueRef exc = NULL;
    JSEvaluateScript(g_host.js, ev_code, NULL, NULL, 1, &exc);
    JSStringRelease(ev_code);
    if (exc) {
        jsgl_log_exception(g_host.js, exc, "DOMContentLoaded");
        return fallback_or_exit75("DOMContentLoaded exception");
    }

    JSObjectRef global = JSContextGetGlobalObject(g_host.js);
    JSObjectRef tick_fn = (JSObjectRef)jsgl_get_prop(g_host.js, global, "__jsgl_tick");
    JSObjectRef timer_fn = (JSObjectRef)jsgl_get_prop(g_host.js, global, "__jsgl_run_timers");

    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    update_timer_fps(tfd, g_host.effective_fps);

    int wl_fd = wl_display_get_fd(g_host.display);
    int frames = 0;
    double sum_js_ms = 0.0, sum_frame_ms = 0.0;
    double steady_js_ms = 0.0;
    int steady_frames = 0;
    double bench_t0 = jsgl_now_ms();
    double last_bat_check = bench_t0;
    int exc_burst = 0;
    double exc_window_ms = bench_t0;
    bool use_frame_cb = (g_host.bench_frames == 0 && strcmp(g_host.pause_mode, "none") != 0);
    bool want_frame = false;
    double last_worker_ms = 0.0;
    bool worker_idle_trim_pending = false;
    double last_loop_ms = bench_t0;

    while (!g_quit) {
        double loop_now = jsgl_now_ms();
        if (g_resumed || (loop_now - last_loop_ms) > 1000.0) {
            g_resumed = 0;
            double gap = loop_now - last_loop_ms;
            if (gap > 200.0) {
                /* Shift monotonic references past the SIGSTOP pause so games do not
                 * experience a 30-minute performance.now() jump, Gate B probation does
                 * not time out if stopped while loading, and post-pause GC/trim is
                 * deferred instead of stalling the first resume frame. */
                g_host.t0_ms += gap;
                bench_t0 += gap;
                if (last_worker_ms > 0.0) last_worker_ms = loop_now;
                if (g_host.last_trim_ms > 0.0) g_host.last_trim_ms = loop_now;
                last_bat_check = loop_now - 9500.0;
            }
            if (g_host.probation_passed) {
                g_host.unacked_frames = 0;
                want_frame = true;
            }
        }
        last_loop_ms = loop_now;
        while (wl_display_prepare_read(g_host.display) != 0) {
            if (wl_display_dispatch_pending(g_host.display) < 0) { g_quit = 1; break; }
        }
        if (g_quit) break;
        if (wl_display_flush(g_host.display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(g_host.display);
            g_quit = 1;
            break;
        }

        struct pollfd pfds[4] = {
            { .fd = wl_fd, .events = POLLIN },
            { .fd = tfd, .events = POLLIN },
            { .fd = g_host.worker_efd, .events = POLLIN },
            { .fd = g_host.theme_ifd, .events = POLLIN },
        };
        int nfds = 2;
        int widx = -1, tidx = -1;
        if (g_host.worker_efd >= 0) { widx = nfds; pfds[nfds++].fd = g_host.worker_efd; }
        if (g_host.theme_ifd >= 0) { tidx = nfds; pfds[nfds++].fd = g_host.theme_ifd; }
        int pr = poll(pfds, nfds, 100);
        if (pr > 0 && (pfds[0].revents & (POLLHUP | POLLERR | POLLNVAL))) {
            wl_display_cancel_read(g_host.display);
            g_quit = 1;
            break;
        }
        if (pr > 0 && (pfds[0].revents & POLLIN)) {
            if (wl_display_read_events(g_host.display) < 0 ||
                wl_display_dispatch_pending(g_host.display) < 0) {
                g_quit = 1;
                break;
            }
        } else {
            wl_display_cancel_read(g_host.display);
        }

        /* Drain Worker replies immediately on eventfd wakeup (<15us latency) */
        if (pr > 0 && widx >= 0 && (pfds[widx].revents & POLLIN)) {
            jsgl_worker_drain(g_host.js);
            last_worker_ms = jsgl_now_ms();
            worker_idle_trim_pending = true;
        }
        /* One-shot cleanup 2s after a Worker burst goes idle (e.g. checkmate sculpting) */
        if (worker_idle_trim_pending && g_host.probation_passed &&
            (jsgl_now_ms() - last_worker_ms) >= 2000.0) {
            worker_idle_trim_pending = false;
            glReleaseShaderCompiler();
            JSGarbageCollect(g_host.js);
#ifdef __GLIBC__
            malloc_trim(0);
#endif
        }

        /* Live Omarchy theme hot-reload via inotify (re-arms watches after symlink/dir replacement) */
        if (pr > 0 && tidx >= 0 && (pfds[tidx].revents & POLLIN)) {
            char ibuf[2048];
            while (read(g_host.theme_ifd, ibuf, sizeof(ibuf)) > 0) {}
            add_theme_watches(g_host.theme_ifd);
            OmTheme next_t;
            memset(&next_t, 0, sizeof(next_t));
            om_theme_load(&next_t);
            if (next_t.token_count > 0) {
                g_host.theme = next_t;
                apply_theme_to_js(g_host.js, &g_host.theme);
                jsgl_hud_invalidate();
                JSStringRef em = JSStringCreateWithUTF8CString("__jsgl_emit_ambient('theme', ambient.theme);");
                JSEvaluateScript(g_host.js, em, NULL, NULL, 1, NULL);
                JSStringRelease(em);
            }
        }

        if (pr > 0 && (pfds[1].revents & POLLIN)) {
            uint64_t exp = 0;
            if (read(tfd, &exp, sizeof(exp)) < 0) {}
            want_frame = true;
        }

        /* Allow 2-deep swapchain pipelining (unacked_frames < 2) so CPU and GPU
         * overlap in parallel instead of serializing 1-deep (which halves 60->30 FPS
         * whenever CPU+GPU > 16.67ms), while still pausing completely at 0% CPU/GPU
         * when occluded or DPMS-off once 2 frames go unacknowledged by the compositor. */
        if (want_frame && (!use_frame_cb || !g_host.probation_passed || g_host.unacked_frames < 2)) {
            want_frame = false;

            double f0 = jsgl_now_ms();
            double now = f0 - g_host.t0_ms;

            /* Periodic battery status check (every 10s) */
            if (f0 - last_bat_check >= 10000.0) {
                last_bat_check = f0;
                bool bat = detect_on_battery();
                if (bat != g_host.on_battery) {
                    g_host.on_battery = bat;
                    apply_pcore_uclamp((g_host.vibes_mode || g_host.screensaver) && !bat);
                    int want_fps = g_host.target_fps;
                    if (bat && strncmp(g_host.battery_mode, "20", 2) == 0 && want_fps > 20) want_fps = 20;
                    update_timer_fps(tfd, want_fps);
                    populate_ambient_env(g_host.js);
                    JSStringRef em = JSStringCreateWithUTF8CString(
                        "__jsgl_emit_ambient('power', { onBattery: ambient.onBattery });"
                        "__jsgl_emit_ambient('fps', ambient.fps);");
                    JSEvaluateScript(g_host.js, em, NULL, NULL, 1, NULL);
                    JSStringRelease(em);
                }
            }

            JSValueRef arg[1] = { JSValueMakeNumber(g_host.js, now) };
            JSValueRef tex = NULL;
            JSObjectCallAsFunction(g_host.js, timer_fn, NULL, 1, arg, &tex);
            if (tex) {
                jsgl_log_exception(g_host.js, tex, "timers");
                if (!g_host.probation_passed) { close(tfd); return fallback_or_exit75("timer exception during probation"); }
            }

            JSValueRef rex = NULL;
            JSObjectCallAsFunction(g_host.js, tick_fn, NULL, 1, arg, &rex);
            if (rex) {
                jsgl_log_exception(g_host.js, rex, "rAF");
                if (!g_host.probation_passed) { close(tfd); return fallback_or_exit75("rAF exception during probation"); }
                if (f0 - exc_window_ms > 1000.0) { exc_window_ms = f0; exc_burst = 0; }
                if (++exc_burst > 10) { close(tfd); return fallback_or_exit75("rAF exception storm"); }
            }
            double js_ms = jsgl_now_ms() - f0;

            /* Runtime tripwire check on EVERY frame (both during probation and after) */
            {
                const char *tw = g_host.tripwire_hit ? g_host.tripwire_reason : jsgl_webgl2_tripwire_reason(g_host.gl);
                if (tw) {
                    close(tfd);
                    return fallback_or_exit75(tw);
                }
            }

            /* Gate B probation: verify WebGL2 context + draw call within 2s before presenting */
            if (!g_host.probation_passed) {
                if (g_host.gl && jsgl_webgl2_draw_count(g_host.gl) > 0) {
                    g_host.probation_passed = true;
                    write_stamp("ok");
                    if (g_host.deferred_kb_on_demand && g_host.layer_surface) {
                        g_host.deferred_kb_on_demand = false;
                        zwlr_layer_surface_v1_set_keyboard_interactivity(
                            g_host.layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
                    }
                } else if ((jsgl_now_ms() - bench_t0) > 2000.0) {
                    close(tfd);
                    return fallback_or_exit75("no WebGL2 draw calls during 2s probation");
                }
            }

            /* Composite dirty-checked Cairo/Pango HUD overlay (0 cost on wallpapers) */
            if (g_host.probation_passed) {
                int top_inset = g_host.screensaver ? 0 : 32;
                jsgl_hud_composite(g_host.js, &g_host.theme, g_host.buf_w, g_host.buf_h, g_host.logical_w, g_host.logical_h, top_inset);
            }

            if (g_host.bench_frames > 0 && frames + 1 >= g_host.bench_frames && g_host.dump_frame_path[0]) {
                dump_framebuffer_png(g_host.dump_frame_path, g_host.buf_w, g_host.buf_h);
            }

            if (g_host.probation_passed) {
                if (use_frame_cb) {
                    if (!g_host.frame_cb) {
                        g_host.frame_cb = wl_surface_frame(g_host.surface);
                        wl_callback_add_listener(g_host.frame_cb, &g_frame_listener, NULL);
                    }
                    g_host.unacked_frames++;
                }
                eglSwapBuffers(g_host.egl_dpy, g_host.egl_surf);
            }
            double frame_ms = jsgl_now_ms() - f0;

            frames++;
            g_host.frame_no = (uint64_t)frames;
            sum_js_ms += js_ms;
            sum_frame_ms += frame_ms;
            if (frames >= 15) {
                steady_js_ms += js_ms;
                steady_frames++;
            }

            /* Hibernate idle uploaded Cairo surfaces after 4 frames */
            jsgl_canvas2d_sweep(g_host.frame_no);

            if (frames == 10 && !g_host.shader_trimmed) {
                glReleaseShaderCompiler();
                JSGarbageCollect(g_host.js);
#ifdef __GLIBC__
                malloc_trim(0);
#endif
                g_host.shader_trimmed = true;
                g_host.last_trim_ms = f0;
                g_host.native_churn_bytes = 0;
            } else if (g_host.native_churn_bytes >= (4u << 20) && (f0 - g_host.last_trim_ms) >= 1000.0) {
                JSGarbageCollect(g_host.js);
#ifdef __GLIBC__
                malloc_trim(0);
#endif
                g_host.last_trim_ms = f0;
                g_host.native_churn_bytes = 0;
            }

            if (g_host.bench_frames > 0 && frames >= g_host.bench_frames) {
                double elapsed_s = (jsgl_now_ms() - bench_t0) / 1000.0;
                double pss = 0, anon = 0, fl = 0, gem = 0, gem_net = 0;
                read_self_memory(&pss, &anon, &fl, &gem, &gem_net);
                printf("JSGL_BENCH: html=%s buf=%dx%d load_ms=%.1f frames=%d fps=%.1f js_ms=%.2f steady_js_ms=%.2f frame_ms=%.2f pss_mib=%.1f anon_mib=%.1f file_mib=%.1f gem_mib=%.1f gem_net_mib=%.1f\n",
                       html_path, g_host.buf_w, g_host.buf_h, t_load_ms, frames,
                       elapsed_s > 0 ? frames / elapsed_s : 0.0,
                       sum_js_ms / frames,
                       steady_frames > 0 ? steady_js_ms / steady_frames : sum_js_ms / frames,
                       sum_frame_ms / frames,
                       pss, anon, fl, gem, gem_net);
                break;
            }
        }
    }

    /* On clean SIGTERM/SIGINT before probation finished, clear stale "trying" stamp */
    if (g_quit && !g_host.probation_passed && g_host.stamp_path[0]) {
        unlink(g_host.stamp_path);
    }
    close(tfd);
    teardown_host();
    return 0;
}
