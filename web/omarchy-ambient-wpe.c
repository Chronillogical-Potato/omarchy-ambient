/*
 * omarchy-ambient-wpe.c — Zero-GTK, Zero-Python, Zero-UI-EGL Wayland Layer-Shell
 * Web Engine built directly on libWPEWebKit-2.0 + WPEPlatform 2.0.
 *
 * Architecture:
 *   - Subclasses WPEDisplay, WPEView, WPEToplevel, WPEScreen, and
 *     WPEScreenSyncObserver directly over libwayland-client.
 *   - Owns wl_surface + zwlr_layer_surface_v1 + wp_fractional_scale_v1 +
 *     wp_viewporter + zwp_linux_dmabuf_v1 + wl_shm (never binds
 *     zwp_text_input_v3 or idle inhibitors, never preloads
 *     omarchy-ambient-layer.so, never links GTK/GDK/EGL/GLESv2/wayland-egl).
 *   - Imports WPEBufferDMABuf planes directly into zwp_linux_dmabuf_v1
 *     wl_buffers (zero-copy scanout/compositing), falling back automatically
 *     to WPEBufferSHM -> wl_shm on NVIDIA-only or no-DRM systems.
 *   - Full 1:1 feature parity with web/host.py, plus multi-monitor
 *     related-view process sharing (OMARCHY_AMBIENT_OUTPUT=all) and
 *     non-blocking background cgroup2 memory.reclaim on isolated
 *     omarchy-ambient-web-* scopes.
 */

#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifdef __GLIBC__
#include <malloc.h>
#endif

#include <gio/gio.h>
#include <glib-object.h>
#include <glib-unix.h>
#include <glib.h>
#include <jsc/jsc.h>
#include <wayland-client.h>
#include <wpe/webkit.h>
#include <wpe/wpe-platform.h>

#include "fractional-scale-v1-client.h"
#include "linux-dmabuf-v1-client.h"
#include "viewporter-client.h"
#include "wlr-layer-shell-unstable-v1-client.h"

/* Standard DRM fourcc & modifier constants (avoids needing libdrm headers). */
#ifndef DRM_FORMAT_ARGB8888
#define DRM_FORMAT_ARGB8888 0x34325241u
#endif
#ifndef DRM_FORMAT_XRGB8888
#define DRM_FORMAT_XRGB8888 0x34325258u
#endif
#ifndef DRM_FORMAT_ABGR8888
#define DRM_FORMAT_ABGR8888 0x34324241u
#endif
#ifndef DRM_FORMAT_XBGR8888
#define DRM_FORMAT_XBGR8888 0x34324258u
#endif
#ifndef DRM_FORMAT_MOD_LINEAR
#define DRM_FORMAT_MOD_LINEAR 0ULL
#endif
#ifndef DRM_FORMAT_MOD_INVALID
#define DRM_FORMAT_MOD_INVALID 0x00ffffffffffffffULL
#endif

/* Linux evdev mouse button codes (<linux/input-event-codes.h>). */
#ifndef BTN_LEFT
#define BTN_LEFT 0x110
#define BTN_RIGHT 0x111
#define BTN_MIDDLE 0x112
#endif

#define LOCAL_NETWORK_LIMIT_MB 10u
#define OCCLUDED_HIDE_DELAY_MS 1000u
#define PIXEL_BUDGET_HIGH (1920 * 1080)
#define PIXEL_BUDGET_MID (1600 * 900)
#define PIXEL_BUDGET_LOW (1280 * 720)
#define PIXEL_BUDGET_DOWN_HYSTERESIS_MS 500u

#define BATTERY_FPS 20
#define POWER_SAVER_FPS 15
#define POWER_SAVER_BATTERY_FPS 10
#define REST_AC_FPS 10
#define REST_BATTERY_FPS 6
#define PREVIEW_FPS 30
#define LEARNED_DEBOUNCE_SECONDS 10u
#define LEARNED_FPS_DELTA 5

#define GOVERNOR_INTERVAL_SECONDS 5u
#define GOVERNOR_GPU_BUDGET 30.0
#define GOVERNOR_CPU_BUDGET 35.0
#define GOVERNOR_MAX_GPU_BASELINE 8.0
#define GOVERNOR_LOW_BUDGET_FPS 24

#define POSTER_AFTER_DEFAULT 3
#define MAX_ERRORS 20
#define MAX_MONITORS 16
#define MAX_DMABUF_PAIRS 512
#define MAX_DMABUF_TRANCHES 16

static const int GOVERNOR_LEVELS[] = {15, 20, 24, 30, 40, 60};
#define N_GOVERNOR_LEVELS ((int)(sizeof(GOVERNOR_LEVELS) / sizeof(GOVERNOR_LEVELS[0])))

/* Forward declarations */
typedef struct _OmWpeDisplay OmWpeDisplay;
typedef struct _OmWpeScreen OmWpeScreen;
typedef struct _OmWpeScreenSyncObserver OmWpeScreenSyncObserver;
typedef struct _OmWpeToplevel OmWpeToplevel;
typedef struct _OmWpeView OmWpeView;
typedef struct OmApp OmApp;
typedef struct OmMonitorSlot OmMonitorSlot;

static void om_app_quit(OmApp *app, int status);
static void om_app_on_preview_click(OmApp *app);

/* =========================================================================
 * Utility helpers: memory trim, monotonic clock, env, JSON escaping, PNG
 * ========================================================================= */

static void trim_process_memory(void) {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

static double monotonic_sec(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static const char *env_nonempty(const char *name) {
    const char *v = getenv(name);
    return (v && *v) ? v : NULL;
}

static const char *env_or(const char *name, const char *fallback) {
    const char *v = env_nonempty(name);
    return v ? v : fallback;
}

static void strip_layer_preload(void) {
    const char *layer = env_nonempty("OMARCHY_AMBIENT_LAYER_LIB");
    const char *preload = getenv("LD_PRELOAD");
    if (!layer || !preload || !*preload)
        return;

    GString *kept = g_string_new(NULL);
    char **parts = g_strsplit(preload, ":", -1);
    for (int i = 0; parts && parts[i]; i++) {
        if (!parts[i][0] || strcmp(parts[i], layer) == 0)
            continue;
        if (kept->len > 0)
            g_string_append_c(kept, ':');
        g_string_append(kept, parts[i]);
    }
    g_strfreev(parts);

    if (kept->len > 0)
        setenv("LD_PRELOAD", kept->str, 1);
    else
        unsetenv("LD_PRELOAD");
    g_string_free(kept, TRUE);
}

static void json_append_escaped(GString *out, const char *s) {
    g_string_append_c(out, '"');
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            switch (*p) {
            case '"':  g_string_append(out, "\\\""); break;
            case '\\': g_string_append(out, "\\\\"); break;
            case '\b': g_string_append(out, "\\b"); break;
            case '\f': g_string_append(out, "\\f"); break;
            case '\n': g_string_append(out, "\\n"); break;
            case '\r': g_string_append(out, "\\r"); break;
            case '\t': g_string_append(out, "\\t"); break;
            default:
                if (*p < 0x20)
                    g_string_append_printf(out, "\\u%04x", (unsigned)*p);
                else
                    g_string_append_c(out, (char)*p);
                break;
            }
        }
    }
    g_string_append_c(out, '"');
}

/* Atomic write through temp file + rename so user symlinks are replaced, never written through. */
static gboolean atomic_write_bytes(const char *target_path, const uint8_t *data, size_t len, GError **error) {
    char *dir = g_path_get_dirname(target_path);
    if (g_mkdir_with_parents(dir, 0755) != 0) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "mkdir %s: %s", dir, g_strerror(errno));
        g_free(dir);
        return FALSE;
    }
    char *base = g_path_get_basename(target_path);
    char *tmp = g_strdup_printf("%s/.%s.%d.%u", dir, base, (int)getpid(), (unsigned)g_random_int());
    g_free(dir);
    g_free(base);

    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "open %s: %s", tmp, g_strerror(errno));
        g_free(tmp);
        return FALSE;
    }

    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                        "write %s: %s", tmp, g_strerror(errno));
            close(fd);
            unlink(tmp);
            g_free(tmp);
            return FALSE;
        }
        off += (size_t)n;
    }
    close(fd);

    if (rename(tmp, target_path) != 0) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "rename %s -> %s: %s", tmp, target_path, g_strerror(errno));
        unlink(tmp);
        g_free(tmp);
        return FALSE;
    }
    g_free(tmp);
    return TRUE;
}

/* Dependency-free RFC 2083 PNG encoder (stored deflate blocks + CRC32 + Adler32)
 * for WebKitImage snapshots (32-bit native premultiplied ARGB32/BGRA -> RGBA8). */
static uint32_t png_crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (-(crc & 1u)));
    }
    return ~crc;
}

static void png_append_be32(GByteArray *arr, uint32_t v) {
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    g_byte_array_append(arr, b, 4);
}

static void png_append_chunk(GByteArray *arr, const char type[4], const uint8_t *data, uint32_t len) {
    png_append_be32(arr, len);
    g_byte_array_append(arr, (const uint8_t *)type, 4);
    if (len > 0 && data)
        g_byte_array_append(arr, data, len);
    uint32_t crc = png_crc32_update(0, (const uint8_t *)type, 4);
    if (len > 0 && data)
        crc = png_crc32_update(crc, data, len);
    png_append_be32(arr, crc);
}

static gboolean save_webkit_image_to_png(WebKitImage *image, const char *path, GError **error) {
    int width = webkit_image_get_width(image);
    int height = webkit_image_get_height(image);
    guint stride = webkit_image_get_stride(image);
    GBytes *bytes = webkit_image_as_bytes(image);
    if (width <= 0 || height <= 0 || !bytes) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "empty WebKitImage snapshot");
        if (bytes)
            g_bytes_unref(bytes);
        return FALSE;
    }

    gsize total_bytes = 0;
    const uint8_t *src = g_bytes_get_data(bytes, &total_bytes);
    if (!src || total_bytes < (gsize)stride * (gsize)(height - 1) + (gsize)width * 4u) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "truncated WebKitImage buffer");
        g_bytes_unref(bytes);
        return FALSE;
    }

    size_t row_raw = 1u + (size_t)width * 4u;
    size_t raw_size = row_raw * (size_t)height;
    uint8_t *raw = g_malloc(raw_size);

    for (int y = 0; y < height; y++) {
        const uint32_t *srow = (const uint32_t *)(src + (size_t)y * stride);
        uint8_t *drow = raw + (size_t)y * row_raw;
        drow[0] = 0; /* Filter type 0 (None) */
        for (int x = 0; x < width; x++) {
            uint32_t px = srow[x]; /* Native 0xAARRGGBB premultiplied */
            uint8_t a = (uint8_t)(px >> 24);
            uint8_t r = (uint8_t)(px >> 16);
            uint8_t g = (uint8_t)(px >> 8);
            uint8_t b = (uint8_t)(px);
            if (a > 0 && a < 255) {
                r = (uint8_t)MIN(255u, ((unsigned)r * 255u + a / 2u) / a);
                g = (uint8_t)MIN(255u, ((unsigned)g * 255u + a / 2u) / a);
                b = (uint8_t)MIN(255u, ((unsigned)b * 255u + a / 2u) / a);
            }
            drow[1 + x * 4 + 0] = r;
            drow[1 + x * 4 + 1] = g;
            drow[1 + x * 4 + 2] = b;
            drow[1 + x * 4 + 3] = a;
        }
    }
    g_bytes_unref(bytes);

    /* Zlib stream with stored deflate blocks (max 65535 bytes per block) + Adler-32. */
    GByteArray *zstream = g_byte_array_sized_new((guint)(raw_size + (raw_size / 65535u + 2u) * 5u + 6u));
    const uint8_t zhdr[2] = {0x78, 0x01};
    g_byte_array_append(zstream, zhdr, 2);

    uint32_t s1 = 1, s2 = 0;
    size_t pos = 0;
    while (pos < raw_size) {
        size_t chunk = raw_size - pos;
        if (chunk > 65535u)
            chunk = 65535u;
        uint8_t final_blk = (pos + chunk >= raw_size) ? 0x01 : 0x00;
        uint16_t clen = (uint16_t)chunk;
        uint16_t nlen = (uint16_t)~clen;
        uint8_t bhdr[5] = {
            final_blk,
            (uint8_t)(clen & 0xff), (uint8_t)(clen >> 8),
            (uint8_t)(nlen & 0xff), (uint8_t)(nlen >> 8),
        };
        g_byte_array_append(zstream, bhdr, 5);
        g_byte_array_append(zstream, raw + pos, (guint)chunk);

        const uint8_t *p = raw + pos;
        size_t rem = chunk;
        while (rem > 0) {
            size_t n = rem > 5552u ? 5552u : rem;
            rem -= n;
            for (size_t i = 0; i < n; i++) {
                s1 += p[i];
                s2 += s1;
            }
            s1 %= 65521u;
            s2 %= 65521u;
            p += n;
        }
        pos += chunk;
    }
    g_free(raw);
    png_append_be32(zstream, (s2 << 16) | s1);

    GByteArray *png = g_byte_array_sized_new(zstream->len + 64u);
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    g_byte_array_append(png, sig, 8);

    uint8_t ihdr[13];
    ihdr[0] = (uint8_t)((uint32_t)width >> 24);
    ihdr[1] = (uint8_t)((uint32_t)width >> 16);
    ihdr[2] = (uint8_t)((uint32_t)width >> 8);
    ihdr[3] = (uint8_t)((uint32_t)width);
    ihdr[4] = (uint8_t)((uint32_t)height >> 24);
    ihdr[5] = (uint8_t)((uint32_t)height >> 16);
    ihdr[6] = (uint8_t)((uint32_t)height >> 8);
    ihdr[7] = (uint8_t)((uint32_t)height);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 6;  /* color type RGBA */
    ihdr[10] = 0; /* compression */
    ihdr[11] = 0; /* filter */
    ihdr[12] = 0; /* interlace */
    png_append_chunk(png, "IHDR", ihdr, 13);
    png_append_chunk(png, "IDAT", zstream->data, zstream->len);
    png_append_chunk(png, "IEND", NULL, 0);
    g_byte_array_free(zstream, TRUE);

    gboolean ok = atomic_write_bytes(path, png->data, png->len, error);
    g_byte_array_free(png, TRUE);
    return ok;
}

/* =========================================================================
 * Pure functions shared with web/host.py (RAM profile, slant clip, URI confinement)
 * ========================================================================= */

typedef struct {
    gboolean low_ram;
    gboolean very_low_ram;
    gboolean mid_ram;
    const char *jsc_ram_size;
    const char *malloc_trim_threshold;
    int auto_ac_fps;
    int pixel_budget_ac;
    guint web_limit_mb;
    guint network_limit_mb;
    double conservative_threshold;
    double strict_threshold;
    double poll_interval;
} OmRamProfile;

static int detect_total_ram_mb(const char *meminfo_path) {
    const char *override = env_nonempty("OMARCHY_AMBIENT_TEST_MEM_MB");
    if (override) {
        char *end = NULL;
        long val = strtol(override, &end, 10);
        if (end && *end == '\0' && val > 0 && val < 1048576)
            return (int)val;
    }
    FILE *f = fopen(meminfo_path ? meminfo_path : "/proc/meminfo", "r");
    if (!f)
        return 0;
    char line[256];
    int mb = 0;
    while (fgets(line, sizeof(line), f)) {
        unsigned long kb = 0;
        if (sscanf(line, "MemTotal: %lu kB", &kb) == 1) {
            mb = (int)(kb / 1024ul);
            break;
        }
    }
    fclose(f);
    return mb;
}

static OmRamProfile compute_ram_profile(int ram_mb, gboolean has_url, gboolean has_wasm) {
    gboolean very_low = (ram_mb > 0 && ram_mb <= 2560);
    gboolean low = (ram_mb > 0 && ram_mb <= 4096);
    gboolean le_8g = (ram_mb > 0 && ram_mb <= 8192);
    gboolean mid = (ram_mb > 4096 && ram_mb <= 8192);
    gboolean heavy = (has_url || has_wasm);

    OmRamProfile p;
    memset(&p, 0, sizeof(p));
    p.low_ram = low;
    p.very_low_ram = very_low;
    p.mid_ram = mid;

    /* Zero-loss WPE 2.54 memory pressure bounds:
     * <= 8 GiB: 64 MiB local / 96 MiB heavy-or-mid; > 8 GiB: 96 MiB local / 160 MiB heavy.
     * Local network process limit: 10 MiB. */
    if (low) {
        p.jsc_ram_size = "33554432";
        p.malloc_trim_threshold = "65536";
        p.auto_ac_fps = very_low ? 20 : 24;
        p.pixel_budget_ac = PIXEL_BUDGET_LOW;
        p.web_limit_mb = heavy ? 96u : 64u;
        p.network_limit_mb = has_url ? 24u : LOCAL_NETWORK_LIMIT_MB;
        p.conservative_threshold = 0.35;
        p.strict_threshold = 0.60;
        p.poll_interval = 5.0;
    } else if (le_8g) {
        p.jsc_ram_size = "67108864";
        p.malloc_trim_threshold = NULL;
        p.auto_ac_fps = 60;
        p.pixel_budget_ac = PIXEL_BUDGET_MID;
        p.web_limit_mb = heavy ? 96u : 64u;
        p.network_limit_mb = has_url ? 32u : LOCAL_NETWORK_LIMIT_MB;
        p.conservative_threshold = 0.45;
        p.strict_threshold = 0.70;
        p.poll_interval = 10.0;
    } else {
        p.jsc_ram_size = "67108864";
        p.malloc_trim_threshold = NULL;
        p.auto_ac_fps = 60;
        p.pixel_budget_ac = PIXEL_BUDGET_HIGH;
        p.web_limit_mb = heavy ? 160u : 96u;
        p.network_limit_mb = has_url ? 48u : LOCAL_NETWORK_LIMIT_MB;
        p.conservative_threshold = 0.50;
        p.strict_threshold = 0.75;
        p.poll_interval = 15.0;
    }
    return p;
}

static gboolean dir_has_wasm(const char *dir_path, int depth) {
    if (!dir_path || depth > 8)
        return FALSE;
    DIR *d = opendir(dir_path);
    if (!d)
        return depth == 0 ? TRUE : FALSE;

    gboolean found = FALSE;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        size_t nlen = strlen(ent->d_name);
        if (nlen > 5 && g_ascii_strcasecmp(ent->d_name + nlen - 5, ".wasm") == 0) {
            found = TRUE;
            break;
        }
        char *child = g_build_filename(dir_path, ent->d_name, NULL);
        struct stat st;
        if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode)) {
            if (dir_has_wasm(child, depth + 1)) {
                g_free(child);
                found = TRUE;
                break;
            }
        }
        g_free(child);
    }
    closedir(d);
    return found;
}

static int parse_fps_value(const char *val) {
    if (!val)
        return 0;
    while (*val && g_ascii_isspace(*val))
        val++;
    if (!*val)
        return 0;
    const char *p = val;
    while (*p && g_ascii_isdigit(*p))
        p++;
    while (*p && g_ascii_isspace(*p))
        p++;
    if (*p != '\0')
        return 0;
    long n = strtol(val, NULL, 10);
    return (n >= 1 && n <= 240) ? (int)n : 0;
}

static int parse_rest_fps_value(const char *val, int fallback) {
    if (!val)
        return fallback;
    while (*val && g_ascii_isspace(*val))
        val++;
    if (strcmp(val, "0") == 0)
        return 0;
    int parsed = parse_fps_value(val);
    return parsed > 0 ? parsed : fallback;
}

static double parse_refresh_value(const char *val) {
    if (!val || !*val)
        return 0.0;
    char *end = NULL;
    double r = g_ascii_strtod(val, &end);
    if (end == val || !isfinite(r))
        return 0.0;
    return (r >= 1.0 && r <= 1000.0) ? r : 0.0;
}

typedef struct {
    gboolean is_auto;
    int steps;
} OmResolution;

static OmResolution parse_resolution_value(const char *raw) {
    char *trimmed = g_strdup(raw ? raw : "auto");
    g_strstrip(trimmed);
    gboolean is_auto = g_str_has_prefix(trimmed, "auto");
    const char *num = is_auto ? (trimmed + 4) : trimmed;
    int steps = 0;
    if (trimmed[0] != '\0' && strcmp(trimmed, "auto") != 0) {
        char *end = NULL;
        long v = strtol(num, &end, 10);
        if (!end || *end != '\0' || num[0] == '\0') {
            is_auto = TRUE;
            steps = 0;
        } else {
            if (v < -8) v = -8;
            if (v > 8) v = 8;
            steps = (int)v;
        }
    }
    g_free(trimmed);
    return (OmResolution){.is_auto = is_auto, .steps = steps};
}

static gboolean parse_preview_skew(int argc, char **argv, int *out_skew) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--preview") == 0) {
            int skew = 0;
            if (i + 1 < argc) {
                char *end = NULL;
                long v = strtol(argv[i + 1], &end, 10);
                if (end && *end == '\0' && argv[i + 1][0] != '\0') {
                    if (v < -200) v = -200;
                    if (v > 200) v = 200;
                    skew = (int)v;
                }
            }
            if (out_skew)
                *out_skew = skew;
            return TRUE;
        }
    }
    return FALSE;
}

/* Exact 1:1 match with web/host.py slice_clip(skew). */
static char *format_slice_clip(int skew) {
    if (skew < -200) skew = -200;
    if (skew > 200) skew = 200;
    int k = abs(skew);
    int inset = 2;
    char *tl, *tr, *br, *bl;
    if (skew >= 0) {
        tl = g_strdup_printf("%dpx", k + inset);
        tr = g_strdup_printf("calc(100%% - %dpx)", inset);
        br = g_strdup_printf("calc(100%% - %dpx)", k + inset);
        bl = g_strdup_printf("%dpx", inset);
    } else {
        tl = g_strdup_printf("%dpx", inset);
        tr = g_strdup_printf("calc(100%% - %dpx)", k + inset);
        br = g_strdup_printf("calc(100%% - %dpx)", inset);
        bl = g_strdup_printf("%dpx", k + inset);
    }
    char *poly = g_strdup_printf("polygon(%s %dpx, %s %dpx, %s calc(100%% - %dpx), %s calc(100%% - %dpx))",
                                 tl, inset, tr, inset, br, inset, bl, inset);
    g_free(tl);
    g_free(tr);
    g_free(br);
    g_free(bl);
    return poly;
}

static char *format_user_stylesheet(gboolean preview, int skew) {
    const char *base = "html, body { overflow: hidden; cursor: default; -webkit-user-select: none; user-select: none; }";
    if (!preview)
        return g_strdup(base);
    char *clip = format_slice_clip(skew);
    char *css = g_strdup_printf("%s html { clip-path: %s !important; }", base, clip);
    g_free(clip);
    return css;
}

/* Locate web/ directory containing runtime.js, svg-stage.html, and lib/three/. */
static char *resolve_web_assets_dir(const char *argv0) {
    const char *override = env_nonempty("OMARCHY_AMBIENT_WEB_ASSETS_DIR");
    if (override) {
        char *real = realpath(override, NULL);
        if (real)
            return real;
    }

    char exe_buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe_buf, sizeof(exe_buf) - 1);
    if (n > 0) {
        exe_buf[n] = '\0';
        char *exe_dir = g_path_get_dirname(exe_buf);
        const char *rel_candidates[] = {
            ".",              /* installed in lib/omarchy-ambient/web/ or web/ */
            "../web",         /* built in build/omarchy-ambient-wpe */
            "../lib/omarchy-ambient/web",
            NULL
        };
        for (int i = 0; rel_candidates[i]; i++) {
            char *cand = g_build_filename(exe_dir, rel_candidates[i], NULL);
            char *check_js = g_build_filename(cand, "runtime.js", NULL);
            if (g_file_test(check_js, G_FILE_TEST_IS_REGULAR)) {
                char *real = realpath(cand, NULL);
                g_free(check_js);
                g_free(cand);
                g_free(exe_dir);
                if (real)
                    return real;
            }
            g_free(check_js);
            g_free(cand);
        }
        g_free(exe_dir);
    }

    if (argv0 && *argv0) {
        char *arg_dir = g_path_get_dirname(argv0);
        char *cand = g_build_filename(arg_dir, "../web", NULL);
        char *real = realpath(cand, NULL);
        g_free(cand);
        g_free(arg_dir);
        if (real) {
            char *check_js = g_build_filename(real, "runtime.js", NULL);
            gboolean ok = g_file_test(check_js, G_FILE_TEST_IS_REGULAR);
            g_free(check_js);
            if (ok)
                return real;
            free(real);
        }
    }

    const char *fallbacks[] = {
        "web",
        "/usr/local/lib/omarchy-ambient/web",
        "/usr/lib/omarchy-ambient/web",
        NULL
    };
    for (int i = 0; fallbacks[i]; i++) {
        char *real = realpath(fallbacks[i], NULL);
        if (real) {
            char *check_js = g_build_filename(real, "runtime.js", NULL);
            gboolean ok = g_file_test(check_js, G_FILE_TEST_IS_REGULAR);
            g_free(check_js);
            if (ok)
                return real;
            free(real);
        }
    }
    return g_strdup(".");
}

static gboolean path_is_within_root(const char *target_real, const char *root_real) {
    if (!target_real || !root_real)
        return FALSE;
    size_t rlen = strlen(root_real);
    while (rlen > 1 && root_real[rlen - 1] == '/')
        rlen--;
    if (rlen == 1 && root_real[0] == '/')
        return target_real[0] == '/';
    if (strncmp(target_real, root_real, rlen) != 0)
        return FALSE;
    return target_real[rlen] == '\0' || target_real[rlen] == '/';
}

/* Unescapes URL path, rejecting %00 NUL bytes, and strips leading slashes. */
static char *decode_uri_relpath(const char *raw_path) {
    const char *p = raw_path ? raw_path : "/";
    char *unesc = g_uri_unescape_string(p, NULL);
    if (!unesc)
        return NULL; /* Rejects embedded %00 automatically */
    const char *rel = unesc;
    while (*rel == '/')
        rel++;
    char *result = g_strdup(*rel ? rel : "index.html");
    g_free(unesc);
    return result;
}

/* Strict path-traversal & symlink-escape confinement matching host.py Scene.resolve().
 * Returns newly allocated canonical filesystem path, or NULL if outside root / missing / non-file. */
static char *resolve_ambient_file(const char *scene_root_real,
                                  const char *web_assets_real,
                                  const char *relative_raw,
                                  gboolean has_remote_url) {
    if (has_remote_url || !relative_raw)
        return NULL;

    const char *relative = relative_raw;
    while (*relative == '/')
        relative++;
    if (*relative == '\0')
        relative = "index.html";

    if (strcmp(relative, "_ambient/svg-stage.html") == 0) {
        if (!web_assets_real)
            return NULL;
        char *cand = g_build_filename(web_assets_real, "svg-stage.html", NULL);
        char *real = realpath(cand, NULL);
        g_free(cand);
        if (!real)
            return NULL;
        struct stat st;
        if (stat(real, &st) != 0 || !S_ISREG(st.st_mode) || !path_is_within_root(real, web_assets_real)) {
            free(real);
            return NULL;
        }
        char *out = g_strdup(real);
        free(real);
        return out;
    }

    char *base_real = NULL;
    const char *sub_rel = NULL;
    if (g_str_has_prefix(relative, "_ambient/")) {
        if (!web_assets_real)
            return NULL;
        char *lib_dir = g_build_filename(web_assets_real, "lib", NULL);
        char *r = realpath(lib_dir, NULL);
        g_free(lib_dir);
        if (!r)
            return NULL;
        base_real = g_strdup(r);
        free(r);
        sub_rel = relative + strlen("_ambient/");
    } else {
        if (!scene_root_real)
            return NULL;
        base_real = g_strdup(scene_root_real);
        sub_rel = relative;
    }

    if (!sub_rel || *sub_rel == '\0') {
        g_free(base_real);
        return NULL;
    }

    char *joined = g_build_filename(base_real, sub_rel, NULL);
    char *target_real = realpath(joined, NULL);
    g_free(joined);
    if (!target_real) {
        g_free(base_real);
        return NULL;
    }

    struct stat st;
    gboolean ok = path_is_within_root(target_real, base_real) &&
                  stat(target_real, &st) == 0 && S_ISREG(st.st_mode);
    g_free(base_real);
    if (!ok) {
        free(target_real);
        return NULL;
    }
    char *out = g_strdup(target_real);
    free(target_real);
    return out;
}

static const char *guess_mime_type(const char *path, char **out_allocated) {
    if (out_allocated)
        *out_allocated = NULL;
    const char *dot = strrchr(path, '.');
    if (dot) {
        if (g_ascii_strcasecmp(dot, ".html") == 0 || g_ascii_strcasecmp(dot, ".htm") == 0)
            return "text/html";
        if (g_ascii_strcasecmp(dot, ".js") == 0 || g_ascii_strcasecmp(dot, ".mjs") == 0)
            return "text/javascript";
        if (g_ascii_strcasecmp(dot, ".css") == 0)
            return "text/css";
        if (g_ascii_strcasecmp(dot, ".json") == 0)
            return "application/json";
        if (g_ascii_strcasecmp(dot, ".wasm") == 0)
            return "application/wasm";
        if (g_ascii_strcasecmp(dot, ".svg") == 0)
            return "image/svg+xml";
        if (g_ascii_strcasecmp(dot, ".png") == 0)
            return "image/png";
        if (g_ascii_strcasecmp(dot, ".jpg") == 0 || g_ascii_strcasecmp(dot, ".jpeg") == 0)
            return "image/jpeg";
        if (g_ascii_strcasecmp(dot, ".webp") == 0)
            return "image/webp";
        if (g_ascii_strcasecmp(dot, ".avif") == 0)
            return "image/avif";
        if (g_ascii_strcasecmp(dot, ".gif") == 0)
            return "image/gif";
        if (g_ascii_strcasecmp(dot, ".glb") == 0)
            return "model/gltf-binary";
        if (g_ascii_strcasecmp(dot, ".gltf") == 0)
            return "model/gltf+json";
        if (g_ascii_strcasecmp(dot, ".ktx2") == 0)
            return "image/ktx2";
        if (g_ascii_strcasecmp(dot, ".glsl") == 0 || g_ascii_strcasecmp(dot, ".vert") == 0 ||
            g_ascii_strcasecmp(dot, ".frag") == 0 || g_ascii_strcasecmp(dot, ".wgsl") == 0 ||
            g_ascii_strcasecmp(dot, ".txt") == 0)
            return "text/plain";
        if (g_ascii_strcasecmp(dot, ".woff2") == 0)
            return "font/woff2";
        if (g_ascii_strcasecmp(dot, ".woff") == 0)
            return "font/woff";
        if (g_ascii_strcasecmp(dot, ".ttf") == 0)
            return "font/ttf";
        if (g_ascii_strcasecmp(dot, ".mp4") == 0)
            return "video/mp4";
        if (g_ascii_strcasecmp(dot, ".webm") == 0)
            return "video/webm";
    }
    gboolean uncertain = FALSE;
    char *ct = g_content_type_guess(path, NULL, 0, &uncertain);
    if (ct) {
        char *mime = g_content_type_get_mime_type(ct);
        g_free(ct);
        if (mime) {
            if (out_allocated) {
                *out_allocated = mime;
                return mime;
            }
            g_free(mime);
        }
    }
    return "application/octet-stream";
}

/* =========================================================================
 * Theme colors.toml parser -> JSON object + background hex
 * ========================================================================= */

static char *parse_theme_toml_to_json(const char *toml_path, char **out_bg_hex) {
    if (out_bg_hex)
        *out_bg_hex = g_strdup("#000000");

    GHashTable *kv = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    GPtrArray *keys = g_ptr_array_new();

    FILE *f = toml_path ? fopen(toml_path, "r") : NULL;
    if (f) {
        char line[1024];
        while (fgets(line, sizeof(line), f)) {
            gboolean in_dq = FALSE, in_sq = FALSE;
            for (char *c = line; *c; c++) {
                if (*c == '"' && !in_sq && (c == line || c[-1] != '\\'))
                    in_dq = !in_dq;
                else if (*c == '\'' && !in_dq)
                    in_sq = !in_sq;
                else if (*c == '#' && !in_dq && !in_sq) {
                    *c = '\0';
                    break;
                }
            }
            char *trimmed = g_strstrip(line);
            if (!trimmed[0] || trimmed[0] == '[')
                continue;
            char *eq = strchr(trimmed, '=');
            if (!eq)
                continue;
            *eq = '\0';
            char *key = g_strstrip(trimmed);
            char *val = g_strstrip(eq + 1);
            if (!key[0] || !val[0])
                continue;

            /* Strip TOML key quotes if present */
            size_t klen = strlen(key);
            if (klen >= 2 && ((key[0] == '"' && key[klen - 1] == '"') ||
                              (key[0] == '\'' && key[klen - 1] == '\''))) {
                key[klen - 1] = '\0';
                key++;
            }

            /* Only string values are included, matching host.py isinstance(v, str). */
            size_t vlen = strlen(val);
            if (vlen >= 2 && ((val[0] == '"' && val[vlen - 1] == '"') ||
                              (val[0] == '\'' && val[vlen - 1] == '\''))) {
                char quote = val[0];
                val[vlen - 1] = '\0';
                val++;
                GString *unesc = g_string_new(NULL);
                for (const char *p = val; *p; p++) {
                    if (quote == '"' && *p == '\\' && p[1]) {
                        p++;
                        switch (*p) {
                        case 'n': g_string_append_c(unesc, '\n'); break;
                        case 'r': g_string_append_c(unesc, '\r'); break;
                        case 't': g_string_append_c(unesc, '\t'); break;
                        case '"': g_string_append_c(unesc, '"'); break;
                        case '\\': g_string_append_c(unesc, '\\'); break;
                        default: g_string_append_c(unesc, *p); break;
                        }
                    } else {
                        g_string_append_c(unesc, *p);
                    }
                }
                if (!g_hash_table_contains(kv, key)) {
                    char *kcopy = g_strdup(key);
                    g_ptr_array_add(keys, kcopy);
                    g_hash_table_insert(kv, kcopy, g_string_free(unesc, FALSE));
                } else {
                    g_hash_table_insert(kv, g_strdup(key), g_string_free(unesc, FALSE));
                }
            }
        }
        fclose(f);
    }

    const char *bg = g_hash_table_lookup(kv, "background");
    if (bg && *bg && out_bg_hex) {
        g_free(*out_bg_hex);
        *out_bg_hex = g_strdup(bg);
    }

    GString *json = g_string_new("{");
    gboolean first = TRUE;
    for (guint i = 0; i < keys->len; i++) {
        const char *k = g_ptr_array_index(keys, i);
        const char *v = g_hash_table_lookup(kv, k);
        if (!v)
            continue;
        if (!first)
            g_string_append_c(json, ',');
        first = FALSE;
        json_append_escaped(json, k);
        g_string_append_c(json, ':');
        json_append_escaped(json, v);
    }
    g_string_append_c(json, '}');

    g_ptr_array_free(keys, TRUE);
    g_hash_table_destroy(kv);
    return g_string_free(json, FALSE);
}

/* =========================================================================
 * Cgroup2 Cold & Occluded Memory Reclaim (Non-blocking background thread)
 * ========================================================================= */

static volatile gint g_reclaim_inflight = 0;

typedef struct {
    char *cgroup_dir;
    double fraction;
} OmReclaimJob;

/* Verifies /proc/self/cgroup unified path ends in an isolated omarchy-ambient-web-*
 * cgroup AND SwapTotal > 0 (swap or zram active). Returns cgroup fs dir or NULL. */
static char *resolve_isolated_web_cgroup_dir(const char *proc_cgroup_override,
                                             const char *meminfo_override,
                                             const char *cgroup_root_override) {
    const char *meminfo_path = meminfo_override ? meminfo_override
                                                : env_or("OMARCHY_AMBIENT_TEST_MEMINFO", "/proc/meminfo");
    FILE *mf = fopen(meminfo_path, "r");
    if (!mf)
        return NULL;
    unsigned long swap_total_kb = 0;
    char line[512];
    while (fgets(line, sizeof(line), mf)) {
        if (sscanf(line, "SwapTotal: %lu kB", &swap_total_kb) == 1)
            break;
    }
    fclose(mf);
    if (swap_total_kb == 0)
        return NULL;

    const char *cg_proc = proc_cgroup_override ? proc_cgroup_override
                                               : env_or("OMARCHY_AMBIENT_TEST_PROC_CGROUP", "/proc/self/cgroup");
    FILE *cf = fopen(cg_proc, "r");
    if (!cf)
        return NULL;

    char *rel_path = NULL;
    while (fgets(line, sizeof(line), cf)) {
        g_strchomp(line);
        if (strncmp(line, "0::/", 4) == 0) {
            rel_path = g_strdup(line + 4);
            break;
        }
    }
    fclose(cf);
    if (!rel_path || !*rel_path) {
        g_free(rel_path);
        return NULL;
    }

    /* Strip trailing slashes and inspect the leaf unit/scope name. */
    size_t rlen = strlen(rel_path);
    while (rlen > 0 && rel_path[rlen - 1] == '/')
        rel_path[--rlen] = '\0';
    const char *leaf = strrchr(rel_path, '/');
    leaf = leaf ? (leaf + 1) : rel_path;

    if (!g_str_has_prefix(leaf, "omarchy-ambient-web-")) {
        g_free(rel_path);
        return NULL;
    }

    const char *cg_root = cgroup_root_override ? cgroup_root_override
                                               : env_or("OMARCHY_AMBIENT_TEST_CGROUP_ROOT", "/sys/fs/cgroup");
    char *full_dir = g_build_filename(cg_root, rel_path, NULL);
    g_free(rel_path);

    char *reclaim_file = g_build_filename(full_dir, "memory.reclaim", NULL);
    char *current_file = g_build_filename(full_dir, "memory.current", NULL);
    gboolean writable = (access(reclaim_file, W_OK) == 0 && access(current_file, R_OK) == 0);
    g_free(reclaim_file);
    g_free(current_file);

    if (!writable) {
        g_free(full_dir);
        return NULL;
    }
    return full_dir;
}

static void *reclaim_worker_thread(void *arg) {
    OmReclaimJob *job = arg;
    char *current_path = g_build_filename(job->cgroup_dir, "memory.current", NULL);
    char *reclaim_path = g_build_filename(job->cgroup_dir, "memory.reclaim", NULL);

    char *contents = NULL;
    if (g_file_get_contents(current_path, &contents, NULL, NULL) && contents) {
        unsigned long long cur_bytes = g_ascii_strtoull(contents, NULL, 10);
        if (cur_bytes >= (8ULL << 20)) {
            unsigned long long target = (unsigned long long)((double)cur_bytes * job->fraction);
            target &= ~4095ULL; /* page-align */
            if (target >= (2ULL << 20)) {
                int fd = open(reclaim_path, O_WRONLY | O_CLOEXEC);
                if (fd >= 0) {
                    char buf[64];
                    int n = snprintf(buf, sizeof(buf), "%llu\n", target);
                    if (n > 0) {
                        ssize_t ign = write(fd, buf, (size_t)n);
                        (void)ign;
                    }
                    close(fd);
                }
            }
        }
    }
    g_free(contents);
    g_free(current_path);
    g_free(reclaim_path);
    g_free(job->cgroup_dir);
    g_free(job);
    g_atomic_int_set(&g_reclaim_inflight, 0);
    return NULL;
}

static void schedule_cgroup_reclaim(double fraction) {
    if (!g_atomic_int_compare_and_exchange(&g_reclaim_inflight, 0, 1))
        return;

    char *cg_dir = resolve_isolated_web_cgroup_dir(NULL, NULL, NULL);
    if (!cg_dir) {
        g_atomic_int_set(&g_reclaim_inflight, 0);
        return;
    }

    OmReclaimJob *job = g_new0(OmReclaimJob, 1);
    job->cgroup_dir = cg_dir;
    job->fraction = fraction;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 128 * 1024);

    pthread_t tid;
    if (pthread_create(&tid, &attr, reclaim_worker_thread, job) != 0) {
        g_free(job->cgroup_dir);
        g_free(job);
        g_atomic_int_set(&g_reclaim_inflight, 0);
    }
    pthread_attr_destroy(&attr);
}

/* =========================================================================
 * Zero-fork sysfs GpuMeter & /proc ProcCpuMeter (1:1 parity with host.py)
 * ========================================================================= */

typedef enum {
    GPU_METER_NONE = 0,
    GPU_METER_RC6,
    GPU_METER_BUSY_PERCENT,
    GPU_METER_AGX_BUSY_NS
} OmGpuMeterKind;

typedef struct {
    OmGpuMeterKind kind;
    char *paths[4];
    int n_paths;
    gboolean ever_advanced;
    double baseline;
    gboolean has_prev;
    uint64_t prev_val;
    double prev_t;
} OmGpuMeter;

static gboolean read_sysfs_u64(const char *path, uint64_t *out) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return FALSE;
    char buf[128];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0)
        return FALSE;
    buf[n] = '\0';
    char *s = g_strstrip(buf);
    if (!*s)
        return FALSE;
    for (const char *p = s; *p; p++) {
        if (!g_ascii_isdigit(*p))
            return FALSE;
    }
    *out = g_ascii_strtoull(s, NULL, 10);
    return TRUE;
}

static gboolean read_agx_busy_ns(const char *path, uint64_t *out) {
    char *text = NULL;
    if (!g_file_get_contents(path, &text, NULL, NULL) || !text)
        return FALSE;
    gboolean ok = FALSE;
    char **lines = g_strsplit(text, "\n", -1);
    for (int i = 0; lines && lines[i]; i++) {
        char *line = g_strstrip(lines[i]);
        if (g_str_has_prefix(line, "busy_ns")) {
            const char *tail = line + 7;
            if (!*tail || (*tail != ':' && *tail != '=' && *tail != ' ' && *tail != '\t'))
                continue;
            while (*tail == ':' || *tail == '=' || *tail == ' ' || *tail == '\t')
                tail++;
            const char *end = tail;
            while (*end && g_ascii_isdigit(*end))
                end++;
            if (end > tail) {
                *out = g_ascii_strtoull(tail, NULL, 10);
                ok = TRUE;
                break;
            }
        }
    }
    g_strfreev(lines);
    g_free(text);
    return ok;
}

static void gpu_meter_init(OmGpuMeter *m) {
    memset(m, 0, sizeof(*m));
    const char *drm_root = env_or("OMARCHY_AMBIENT_DRM_SYSFS", "/sys/class/drm");
    DIR *d = opendir(drm_root);
    if (!d)
        return;

    GPtrArray *cards = g_ptr_array_new_with_free_func(g_free);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "card", 4) == 0 && g_ascii_isdigit(ent->d_name[4])) {
            const char *p = ent->d_name + 4;
            while (*p && g_ascii_isdigit(*p))
                p++;
            if (*p == '\0')
                g_ptr_array_add(cards, g_strdup(ent->d_name));
        }
    }
    closedir(d);

    g_ptr_array_sort(cards, (GCompareFunc)g_strcmp0);

    static const char *rc6_dirs[] = {"gt/gt0", "power", "device/tile0/gt0/gtidle"};
    static const char *rc6_files[] = {"rc6_residency_ms", "rc6p_residency_ms", "rc6pp_residency_ms"};

    for (guint ci = 0; ci < cards->len && m->kind == GPU_METER_NONE; ci++) {
        const char *card = g_ptr_array_index(cards, ci);
        for (size_t di = 0; di < G_N_ELEMENTS(rc6_dirs); di++) {
            int count = 0;
            for (size_t fi = 0; fi < G_N_ELEMENTS(rc6_files); fi++) {
                char *p = g_build_filename(drm_root, card, rc6_dirs[di], rc6_files[fi], NULL);
                uint64_t dummy = 0;
                if (read_sysfs_u64(p, &dummy))
                    m->paths[count++] = p;
                else
                    g_free(p);
            }
            if (count > 0) {
                m->kind = GPU_METER_RC6;
                m->n_paths = count;
                break;
            }
            char *idle_p = g_build_filename(drm_root, card, rc6_dirs[di], "idle_residency_ms", NULL);
            uint64_t dummy = 0;
            if (read_sysfs_u64(idle_p, &dummy)) {
                m->kind = GPU_METER_RC6;
                m->paths[0] = idle_p;
                m->n_paths = 1;
                break;
            }
            g_free(idle_p);
        }
        if (m->kind != GPU_METER_NONE)
            break;

        char *busy_p = g_build_filename(drm_root, card, "device/gpu_busy_percent", NULL);
        uint64_t dummy = 0;
        if (read_sysfs_u64(busy_p, &dummy)) {
            m->kind = GPU_METER_BUSY_PERCENT;
            m->paths[0] = busy_p;
            m->n_paths = 1;
            break;
        }
        g_free(busy_p);

        char *agx_p = g_build_filename(drm_root, card, "device/agx_stats", NULL);
        if (read_agx_busy_ns(agx_p, &dummy)) {
            m->kind = GPU_METER_AGX_BUSY_NS;
            m->paths[0] = agx_p;
            m->n_paths = 1;
            break;
        }
        g_free(agx_p);
    }
    g_ptr_array_free(cards, TRUE);
}

static void gpu_meter_clear(OmGpuMeter *m) {
    for (int i = 0; i < m->n_paths; i++)
        g_clear_pointer(&m->paths[i], g_free);
    m->n_paths = 0;
    m->kind = GPU_METER_NONE;
}

static gboolean gpu_meter_read_rc6_sum(OmGpuMeter *m, uint64_t *out) {
    uint64_t sum = 0;
    for (int i = 0; i < m->n_paths; i++) {
        uint64_t v = 0;
        if (!read_sysfs_u64(m->paths[i], &v))
            return FALSE;
        sum += v;
    }
    *out = sum;
    return TRUE;
}

static void gpu_meter_prime(OmGpuMeter *m, double now) {
    if (m->kind == GPU_METER_RC6) {
        m->has_prev = gpu_meter_read_rc6_sum(m, &m->prev_val);
    } else if (m->kind == GPU_METER_AGX_BUSY_NS) {
        m->has_prev = read_agx_busy_ns(m->paths[0], &m->prev_val);
    } else {
        m->has_prev = FALSE;
    }
    m->prev_t = now;
}

static gboolean gpu_meter_raw_sample(OmGpuMeter *m, double now, double *out_pct) {
    if (m->kind == GPU_METER_NONE)
        return FALSE;
    if (m->kind == GPU_METER_BUSY_PERCENT) {
        uint64_t v = 0;
        m->prev_t = now;
        if (!read_sysfs_u64(m->paths[0], &v))
            return FALSE;
        *out_pct = CLAMP((double)v, 0.0, 100.0);
        return TRUE;
    }
    if (m->kind == GPU_METER_RC6) {
        uint64_t v = 0;
        if (!gpu_meter_read_rc6_sum(m, &v))
            return FALSE;
        if (!m->has_prev) {
            m->prev_val = v;
            m->prev_t = now;
            m->has_prev = TRUE;
            return FALSE;
        }
        double dt_ms = (now - m->prev_t) * 1000.0;
        int64_t delta = (int64_t)(v - m->prev_val);
        m->prev_val = v;
        m->prev_t = now;
        if (dt_ms <= 0.0 || delta < 0)
            return FALSE;
        if (delta > 0)
            m->ever_advanced = TRUE;
        if (!m->ever_advanced)
            return FALSE;
        *out_pct = CLAMP((1.0 - (double)delta / dt_ms) * 100.0, 0.0, 100.0);
        return TRUE;
    }
    if (m->kind == GPU_METER_AGX_BUSY_NS) {
        uint64_t v = 0;
        if (!read_agx_busy_ns(m->paths[0], &v))
            return FALSE;
        if (!m->has_prev) {
            m->prev_val = v;
            m->prev_t = now;
            m->has_prev = TRUE;
            return FALSE;
        }
        double dt_ns = (now - m->prev_t) * 1e9;
        int64_t delta = (int64_t)(v - m->prev_val);
        m->prev_val = v;
        m->prev_t = now;
        if (dt_ns <= 0.0 || delta < 0)
            return FALSE;
        *out_pct = CLAMP(((double)delta / dt_ns) * 100.0, 0.0, 100.0);
        return TRUE;
    }
    return FALSE;
}

static void gpu_meter_calibrate_from_rest(OmGpuMeter *m, double now) {
    if (m->prev_t > 0.0 && (now - m->prev_t) >= 0.25) {
        double raw = 0.0;
        if (gpu_meter_raw_sample(m, now, &raw))
            m->baseline = CLAMP(raw, 0.0, GOVERNOR_MAX_GPU_BASELINE);
    } else {
        gpu_meter_prime(m, now);
    }
}

static gboolean gpu_meter_sample(OmGpuMeter *m, double now, double *out_pct) {
    double raw = 0.0;
    if (!gpu_meter_raw_sample(m, now, &raw))
        return FALSE;
    double adj = MAX(raw * 0.2, raw - m->baseline);
    *out_pct = CLAMP(adj, 0.0, 100.0);
    return TRUE;
}

typedef struct {
    pid_t root_pid;
    double clk_tck;
    GHashTable *prev_ticks; /* GINT_TO_POINTER(pid) -> uint64_t* */
    GArray *web_pids;
    double prev_t;
    gboolean has_prev;
} OmProcCpuMeter;

static gboolean read_pid_stat_ticks(const char *proc_root, pid_t pid, char comm_out[64], pid_t *ppid_out, uint64_t *ticks_out) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%d/stat", proc_root, (int)pid);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return FALSE;
    char buf[1024];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0)
        return FALSE;
    buf[n] = '\0';

    char *lp = strchr(buf, '(');
    char *rp = strrchr(buf, ')');
    if (!lp || !rp || rp <= lp)
        return FALSE;

    size_t clen = (size_t)(rp - lp - 1);
    if (clen >= 64)
        clen = 63;
    memcpy(comm_out, lp + 1, clen);
    comm_out[clen] = '\0';

    if (rp[1] != ' ')
        return FALSE;
    char state = '\0';
    int ppid = 0;
    unsigned long utime = 0, stime = 0;
    /* Fields after ') ': state(0) ppid(1) pgrp(2) session(3) tty(4) tpgid(5)
     * flags(6) minflt(7) cminflt(8) majflt(9) cmajflt(10) utime(11) stime(12) */
    int matched = sscanf(rp + 2,
                         "%c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu",
                         &state, &ppid, &utime, &stime);
    if (matched != 4)
        return FALSE;
    if (ppid_out)
        *ppid_out = (pid_t)ppid;
    *ticks_out = (uint64_t)utime + (uint64_t)stime;
    return TRUE;
}

static gboolean is_wpe_web_comm(const char *comm) {
    return g_str_has_prefix(comm, "WPEWeb") || g_str_has_prefix(comm, "WebKitWeb");
}

static GHashTable *cpu_meter_collect_ticks(OmProcCpuMeter *m) {
    const char *proc_root = env_or("OMARCHY_AMBIENT_PROC_FS", "/proc");
    GHashTable *ticks = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);

    char comm[64];
    pid_t ppid = 0;
    uint64_t root_t = 0;
    if (!read_pid_stat_ticks(proc_root, m->root_pid, comm, &ppid, &root_t))
        return ticks;

    uint64_t *rv = g_new(uint64_t, 1);
    *rv = root_t;
    g_hash_table_insert(ticks, GINT_TO_POINTER((int)m->root_pid), rv);

    GArray *kept = g_array_new(FALSE, FALSE, sizeof(pid_t));
    for (guint i = 0; i < m->web_pids->len; i++) {
        pid_t pid = g_array_index(m->web_pids, pid_t, i);
        uint64_t ct = 0;
        if (read_pid_stat_ticks(proc_root, pid, comm, &ppid, &ct) && is_wpe_web_comm(comm)) {
            uint64_t *cv = g_new(uint64_t, 1);
            *cv = ct;
            g_hash_table_insert(ticks, GINT_TO_POINTER((int)pid), cv);
            g_array_append_val(kept, pid);
        }
    }
    if (kept->len > 0) {
        g_array_free(m->web_pids, TRUE);
        m->web_pids = kept;
        return ticks;
    }

    char cpath[256];
    snprintf(cpath, sizeof(cpath), "%s/%d/task/%d/children", proc_root, (int)m->root_pid, (int)m->root_pid);
    char *ctext = NULL;
    if (g_file_get_contents(cpath, &ctext, NULL, NULL) && ctext) {
        char **toks = g_strsplit_set(ctext, " \t\n", -1);
        for (int i = 0; toks && toks[i]; i++) {
            if (!toks[i][0])
                continue;
            pid_t cpid = (pid_t)atoi(toks[i]);
            if (cpid <= 0)
                continue;
            uint64_t ct = 0;
            if (!read_pid_stat_ticks(proc_root, cpid, comm, &ppid, &ct))
                continue;
            if (is_wpe_web_comm(comm)) {
                uint64_t *cv = g_new(uint64_t, 1);
                *cv = ct;
                g_hash_table_insert(ticks, GINT_TO_POINTER((int)cpid), cv);
                g_array_append_val(kept, cpid);
            } else {
                char gcpath[256];
                char *gctext = NULL;
                snprintf(gcpath, sizeof(gcpath), "%s/%d/task/%d/children", proc_root, (int)cpid, (int)cpid);
                if (g_file_get_contents(gcpath, &gctext, NULL, NULL) && gctext) {
                    char **gtoks = g_strsplit_set(gctext, " \t\n", -1);
                    for (int j = 0; gtoks && gtoks[j]; j++) {
                        pid_t gpid = (pid_t)atoi(gtoks[j]);
                        uint64_t gt = 0;
                        if (gpid > 0 && read_pid_stat_ticks(proc_root, gpid, comm, &ppid, &gt) && is_wpe_web_comm(comm)) {
                            uint64_t *gv = g_new(uint64_t, 1);
                            *gv = gt;
                            g_hash_table_insert(ticks, GINT_TO_POINTER((int)gpid), gv);
                            g_array_append_val(kept, gpid);
                        }
                    }
                    g_strfreev(gtoks);
                }
                g_free(gctext);
            }
        }
        g_strfreev(toks);
    }
    g_free(ctext);

    g_array_free(m->web_pids, TRUE);
    m->web_pids = kept;
    return ticks;
}

static void cpu_meter_init(OmProcCpuMeter *m) {
    memset(m, 0, sizeof(*m));
    m->root_pid = getpid();
    long tck = sysconf(_SC_CLK_TCK);
    m->clk_tck = (tck > 0) ? (double)tck : 100.0;
    m->web_pids = g_array_new(FALSE, FALSE, sizeof(pid_t));
}

static void cpu_meter_clear(OmProcCpuMeter *m) {
    if (m->prev_ticks)
        g_hash_table_destroy(m->prev_ticks);
    m->prev_ticks = NULL;
    if (m->web_pids)
        g_array_free(m->web_pids, TRUE);
    m->web_pids = NULL;
}

static void cpu_meter_prime(OmProcCpuMeter *m, double now) {
    if (m->prev_ticks)
        g_hash_table_destroy(m->prev_ticks);
    m->prev_ticks = cpu_meter_collect_ticks(m);
    m->prev_t = now;
    m->has_prev = TRUE;
}

static gboolean cpu_meter_sample(OmProcCpuMeter *m, double now, double *out_pct) {
    GHashTable *curr = cpu_meter_collect_ticks(m);
    if (!m->has_prev || !m->prev_ticks || g_hash_table_size(m->prev_ticks) == 0) {
        if (m->prev_ticks)
            g_hash_table_destroy(m->prev_ticks);
        m->prev_ticks = curr;
        m->prev_t = now;
        m->has_prev = TRUE;
        return FALSE;
    }
    double dt = now - m->prev_t;
    GHashTable *prev = m->prev_ticks;
    m->prev_ticks = curr;
    m->prev_t = now;
    if (dt <= 0.0 || g_hash_table_size(curr) == 0) {
        g_hash_table_destroy(prev);
        return FALSE;
    }

    uint64_t delta_ticks = 0;
    gboolean matched = FALSE;
    GHashTableIter iter;
    gpointer key, val;
    g_hash_table_iter_init(&iter, curr);
    while (g_hash_table_iter_next(&iter, &key, &val)) {
        const uint64_t *pv = g_hash_table_lookup(prev, key);
        if (pv) {
            uint64_t cv = *(const uint64_t *)val;
            if (cv < *pv) {
                g_hash_table_destroy(prev);
                return FALSE;
            }
            delta_ticks += (cv - *pv);
            matched = TRUE;
        }
    }
    g_hash_table_destroy(prev);
    if (!matched)
        return FALSE;
    *out_pct = MAX(0.0, (((double)delta_ticks / m->clk_tck) / dt) * 100.0);
    return TRUE;
}

/* =========================================================================
 * Custom WPEPlatform 2.0 Subclasses:
 *   1. OmWpeScreenSyncObserver
 *   2. OmWpeScreen
 *   3. OmWpeToplevel
 *   4. OmWpeView
 *   5. OmWpeDisplay (+ deadlock-free Wayland GSource)
 * ========================================================================= */

/* ---- 1. OmWpeScreenSyncObserver ---- */
#define OM_TYPE_WPE_SCREEN_SYNC_OBSERVER (om_wpe_screen_sync_observer_get_type())
G_DECLARE_FINAL_TYPE(OmWpeScreenSyncObserver, om_wpe_screen_sync_observer, OM, WPE_SCREEN_SYNC_OBSERVER, WPEScreenSyncObserver)

struct _OmWpeScreenSyncObserver {
    WPEScreenSyncObserver parent_instance;
    OmWpeScreen *screen; /* unowned back-pointer */
    gboolean active;
    guint fallback_timer_id;
    gint64 last_vsync_us;
};

G_DEFINE_TYPE(OmWpeScreenSyncObserver, om_wpe_screen_sync_observer, WPE_TYPE_SCREEN_SYNC_OBSERVER)

static int om_wpe_screen_get_interval_ms(OmWpeScreen *screen);

static void om_wpe_screen_sync_observer_emit_sync(OmWpeScreenSyncObserver *self) {
    if (!self->active)
        return;
    self->last_vsync_us = g_get_monotonic_time();
    WPEScreenSyncObserverClass *klass = WPE_SCREEN_SYNC_OBSERVER_GET_CLASS(self);
    if (klass && klass->sync)
        klass->sync(WPE_SCREEN_SYNC_OBSERVER(self));
}

static gboolean om_wpe_screen_sync_fallback_cb(gpointer data) {
    OmWpeScreenSyncObserver *self = OM_WPE_SCREEN_SYNC_OBSERVER(data);
    if (!self->active) {
        self->fallback_timer_id = 0;
        return G_SOURCE_REMOVE;
    }
    int interval_ms = om_wpe_screen_get_interval_ms(self->screen);
    gint64 now_us = g_get_monotonic_time();
    /* Only fire fallback tick if Wayland wl_surface.frame hasn't driven vsync recently
     * (e.g. before the very first wl_surface commit). */
    if (now_us - self->last_vsync_us >= (gint64)interval_ms * 900)
        om_wpe_screen_sync_observer_emit_sync(self);
    return G_SOURCE_CONTINUE;
}

static void om_wpe_screen_sync_observer_start(WPEScreenSyncObserver *observer) {
    OmWpeScreenSyncObserver *self = OM_WPE_SCREEN_SYNC_OBSERVER(observer);
    self->active = TRUE;
    if (!self->fallback_timer_id) {
        int interval_ms = om_wpe_screen_get_interval_ms(self->screen);
        self->fallback_timer_id = g_timeout_add((guint)interval_ms, om_wpe_screen_sync_fallback_cb, self);
    }
}

static void om_wpe_screen_sync_observer_stop(WPEScreenSyncObserver *observer) {
    OmWpeScreenSyncObserver *self = OM_WPE_SCREEN_SYNC_OBSERVER(observer);
    self->active = FALSE;
    if (self->fallback_timer_id) {
        g_source_remove(self->fallback_timer_id);
        self->fallback_timer_id = 0;
    }
}

static void om_wpe_screen_sync_observer_finalize(GObject *object) {
    OmWpeScreenSyncObserver *self = OM_WPE_SCREEN_SYNC_OBSERVER(object);
    om_wpe_screen_sync_observer_stop(WPE_SCREEN_SYNC_OBSERVER(self));
    G_OBJECT_CLASS(om_wpe_screen_sync_observer_parent_class)->finalize(object);
}

static void om_wpe_screen_sync_observer_init(OmWpeScreenSyncObserver *self) {
    self->active = FALSE;
}

static void om_wpe_screen_sync_observer_class_init(OmWpeScreenSyncObserverClass *klass) {
    GObjectClass *gobject_class = G_OBJECT_CLASS(klass);
    WPEScreenSyncObserverClass *sync_class = WPE_SCREEN_SYNC_OBSERVER_CLASS(klass);
    gobject_class->finalize = om_wpe_screen_sync_observer_finalize;
    sync_class->start = om_wpe_screen_sync_observer_start;
    sync_class->stop = om_wpe_screen_sync_observer_stop;
    /* Keep sync_class->sync as WPEScreenSyncObserver's base callback dispatcher! */
}

/* ---- 2. OmWpeScreen ---- */
#define OM_TYPE_WPE_SCREEN (om_wpe_screen_get_type())
G_DECLARE_FINAL_TYPE(OmWpeScreen, om_wpe_screen, OM, WPE_SCREEN, WPEScreen)

struct _OmWpeScreen {
    WPEScreen parent_instance;
    uint32_t global_name;
    struct wl_output *wl_output;
    char *output_name;
    gboolean announced;
    OmWpeScreenSyncObserver *sync_observer;
};

G_DEFINE_TYPE(OmWpeScreen, om_wpe_screen, WPE_TYPE_SCREEN)

static int om_wpe_screen_get_interval_ms(OmWpeScreen *screen) {
    int mhz = screen ? wpe_screen_get_refresh_rate(WPE_SCREEN(screen)) : 60000;
    if (mhz <= 0)
        mhz = 60000;
    int ms = (int)(1000000 / mhz);
    return CLAMP(ms, 4, 100);
}

static void om_wpe_screen_notify_vsync(OmWpeScreen *self) {
    if (self && self->sync_observer && self->sync_observer->active)
        om_wpe_screen_sync_observer_emit_sync(self->sync_observer);
}

static WPEScreenSyncObserver *om_wpe_screen_get_sync_observer(WPEScreen *screen) {
    OmWpeScreen *self = OM_WPE_SCREEN(screen);
    if (!self->sync_observer) {
        self->sync_observer = g_object_new(OM_TYPE_WPE_SCREEN_SYNC_OBSERVER, NULL);
        self->sync_observer->screen = self;
    }
    return WPE_SCREEN_SYNC_OBSERVER(self->sync_observer);
}

static void om_wpe_screen_invalidate(WPEScreen *screen) {
    OmWpeScreen *self = OM_WPE_SCREEN(screen);
    if (self->sync_observer) {
        om_wpe_screen_sync_observer_stop(WPE_SCREEN_SYNC_OBSERVER(self->sync_observer));
        self->sync_observer->screen = NULL;
        g_clear_object(&self->sync_observer);
    }
    if (self->wl_output) {
        if (wl_output_get_version(self->wl_output) >= WL_OUTPUT_RELEASE_SINCE_VERSION)
            wl_output_release(self->wl_output);
        else
            wl_output_destroy(self->wl_output);
        self->wl_output = NULL;
    }
}

static void om_wpe_screen_finalize(GObject *object) {
    OmWpeScreen *self = OM_WPE_SCREEN(object);
    om_wpe_screen_invalidate(WPE_SCREEN(self));
    g_clear_pointer(&self->output_name, g_free);
    G_OBJECT_CLASS(om_wpe_screen_parent_class)->finalize(object);
}

static void om_wpe_screen_init(OmWpeScreen *self) {
    wpe_screen_set_scale(WPE_SCREEN(self), 1.0);
    wpe_screen_set_refresh_rate(WPE_SCREEN(self), 60000);
    wpe_screen_set_size(WPE_SCREEN(self), 1920, 1080);
}

static void om_wpe_screen_class_init(OmWpeScreenClass *klass) {
    GObjectClass *gobject_class = G_OBJECT_CLASS(klass);
    WPEScreenClass *screen_class = WPE_SCREEN_CLASS(klass);
    gobject_class->finalize = om_wpe_screen_finalize;
    screen_class->invalidate = om_wpe_screen_invalidate;
    screen_class->get_sync_observer = om_wpe_screen_get_sync_observer;
}

/* ---- 3. OmWpeToplevel ---- */
#define OM_TYPE_WPE_TOPLEVEL (om_wpe_toplevel_get_type())
G_DECLARE_FINAL_TYPE(OmWpeToplevel, om_wpe_toplevel, OM, WPE_TOPLEVEL, WPEToplevel)

struct _OmWpeToplevel {
    WPEToplevel parent_instance;
    OmWpeScreen *screen; /* ref'd or NULL */
};

G_DEFINE_TYPE(OmWpeToplevel, om_wpe_toplevel, WPE_TYPE_TOPLEVEL)

static WPEScreen *om_wpe_toplevel_get_screen(WPEToplevel *toplevel) {
    OmWpeToplevel *self = OM_WPE_TOPLEVEL(toplevel);
    if (self->screen)
        return WPE_SCREEN(self->screen);
    WPEDisplay *dpy = wpe_toplevel_get_display(toplevel);
    if (dpy && wpe_display_get_n_screens(dpy) > 0)
        return wpe_display_get_screen(dpy, 0);
    return NULL;
}

static gboolean om_wpe_toplevel_resize(WPEToplevel *toplevel, int width, int height) {
    if (width > 0 && height > 0)
        wpe_toplevel_resized(toplevel, width, height);
    return TRUE;
}

static void om_wpe_toplevel_finalize(GObject *object) {
    OmWpeToplevel *self = OM_WPE_TOPLEVEL(object);
    g_clear_object(&self->screen);
    G_OBJECT_CLASS(om_wpe_toplevel_parent_class)->finalize(object);
}

static void om_wpe_toplevel_init(OmWpeToplevel *self) {
    (void)self;
}

static void om_wpe_toplevel_class_init(OmWpeToplevelClass *klass) {
    GObjectClass *gobject_class = G_OBJECT_CLASS(klass);
    WPEToplevelClass *toplevel_class = WPE_TOPLEVEL_CLASS(klass);
    gobject_class->finalize = om_wpe_toplevel_finalize;
    toplevel_class->get_screen = om_wpe_toplevel_get_screen;
    toplevel_class->resize = om_wpe_toplevel_resize;
}

/* ---- 4. OmWpeView & Wayland Buffer Wrappers ---- */
#define OM_TYPE_WPE_VIEW (om_wpe_view_get_type())
G_DECLARE_FINAL_TYPE(OmWpeView, om_wpe_view, OM, WPE_VIEW, WPEView)

typedef struct {
    struct wl_buffer *wl_buf;
    void *shm_map;
    size_t shm_size;
    int width;
    int height;
    guint stride;
    OmWpeView *active_view; /* weak/cleared on view finalize */
    WPEBuffer *in_flight_buf;
    gboolean in_use;
} OmBufferAttachment;

struct _OmWpeView {
    WPEView parent_instance;
    OmWpeToplevel *toplevel;
    OmWpeScreen *target_screen;
    struct wl_surface *wl_surface;
    struct zwlr_layer_surface_v1 *layer_surface;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fractional_scale;
    struct wl_callback *frame_cb;
    WPEBuffer *pending_frame_buf;
    GPtrArray *tracked_attachments;

    int logical_w;
    int logical_h;
    double scale;
    gboolean has_fractional_scale;
    gboolean configured;
    gboolean closed;
    gboolean is_preview;
    gboolean occluded_hidden;
};

G_DEFINE_TYPE(OmWpeView, om_wpe_view, WPE_TYPE_VIEW)

/* ---- 5. OmWpeDisplay & Wayland GSource ---- */
#define OM_TYPE_WPE_DISPLAY (om_wpe_display_get_type())
G_DECLARE_FINAL_TYPE(OmWpeDisplay, om_wpe_display, OM, WPE_DISPLAY, WPEDisplay)

typedef struct {
    uint32_t format;
    uint32_t pad;
    uint64_t modifier;
} OmDmabufTableEntry;

typedef struct {
    uint32_t fourcc;
    uint64_t modifier;
} OmDmabufPair;

typedef struct {
    uint32_t flags;
    GArray *pairs; /* OmDmabufPair */
} OmDmabufTranche;

typedef struct {
    GSource source;
    struct wl_display *wl_display;
    OmWpeDisplay *om_display;
    GPollFD pfd;
    gboolean reading;
} OmWaylandSource;

struct _OmWpeDisplay {
    WPEDisplay parent_instance;
    OmApp *app;

    struct wl_display *wl_display;
    struct wl_registry *wl_registry;
    struct wl_compositor *wl_compositor;
    uint32_t compositor_version;
    struct wl_shm *wl_shm;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct wp_viewporter *viewporter;
    struct wp_fractional_scale_manager_v1 *fractional_scale_mgr;
    struct zwp_linux_dmabuf_v1 *dmabuf;
    uint32_t dmabuf_version;
    struct zwp_linux_dmabuf_feedback_v1 *dmabuf_feedback;
    struct wl_seat *wl_seat;
    struct wl_pointer *wl_pointer;

    GSource *wl_source;
    GPtrArray *screens; /* OmWpeScreen* */
    GPtrArray *views;   /* OmWpeView* (weak list) */

    /* Context set right before g_object_new(WEBKIT_TYPE_WEB_VIEW) */
    OmWpeScreen *pending_view_screen;
    gboolean is_preview;

    /* Pointer tracking */
    OmWpeView *pointer_view;
    double pointer_x;
    double pointer_y;
    WPEModifiers pointer_mods;

    /* DRM & DMABuf formats */
    gboolean drm_probed;
    WPEDRMDevice *drm_device;
    gboolean has_main_dev_t;
    dev_t main_dev_t;
    OmDmabufTableEntry *feedback_table;
    size_t feedback_table_len;
    uint32_t current_tranche_flags;
    GArray *current_tranche_pairs;
    GPtrArray *tranches; /* OmDmabufTranche* */
    GArray *legacy_pairs; /* OmDmabufPair */
};

G_DEFINE_TYPE(OmWpeDisplay, om_wpe_display, WPE_TYPE_DISPLAY)

static void dmabuf_tranche_free(gpointer p) {
    OmDmabufTranche *t = p;
    if (!t)
        return;
    if (t->pairs)
        g_array_free(t->pairs, TRUE);
    g_free(t);
}

/* Wayland GSource callbacks: canonical prepare_read / check / dispatch pattern. */
static gboolean wl_source_prepare(GSource *base, gint *timeout) {
    OmWaylandSource *src = (OmWaylandSource *)base;
    *timeout = -1;
    if (!src->wl_display)
        return FALSE;

    if (src->reading) {
        wl_display_cancel_read(src->wl_display);
        src->reading = FALSE;
    }

    if (wl_display_prepare_read(src->wl_display) != 0)
        return TRUE; /* Events already queued: dispatch immediately without poll() */

    int ret = wl_display_flush(src->wl_display);
    if (ret < 0 && errno == EAGAIN) {
        src->pfd.events = G_IO_IN | G_IO_OUT | G_IO_ERR | G_IO_HUP;
    } else if (ret < 0) {
        wl_display_cancel_read(src->wl_display);
        return TRUE;
    } else {
        src->pfd.events = G_IO_IN | G_IO_ERR | G_IO_HUP;
    }
    src->reading = TRUE;
    return FALSE;
}

static gboolean wl_source_check(GSource *base) {
    OmWaylandSource *src = (OmWaylandSource *)base;
    if (!src->wl_display)
        return FALSE;

    if (src->reading) {
        if (src->pfd.revents & G_IO_IN) {
            if (wl_display_read_events(src->wl_display) < 0) {
                src->reading = FALSE;
                return TRUE;
            }
        } else {
            wl_display_cancel_read(src->wl_display);
        }
        src->reading = FALSE;
    }
    if (src->pfd.revents & G_IO_OUT)
        wl_display_flush(src->wl_display);

    return (src->pfd.revents & (G_IO_IN | G_IO_ERR | G_IO_HUP)) != 0;
}

static gboolean wl_source_dispatch(GSource *base, GSourceFunc callback, gpointer user_data) {
    (void)callback;
    (void)user_data;
    OmWaylandSource *src = (OmWaylandSource *)base;
    if (!src->wl_display)
        return G_SOURCE_REMOVE;

    if (src->reading) {
        wl_display_cancel_read(src->wl_display);
        src->reading = FALSE;
    }

    if ((src->pfd.revents & (G_IO_ERR | G_IO_HUP)) ||
        wl_display_dispatch_pending(src->wl_display) < 0) {
        if (src->om_display && src->om_display->app)
            om_app_quit(src->om_display->app, 0);
        return G_SOURCE_REMOVE;
    }
    wl_display_flush(src->wl_display);
    return G_SOURCE_CONTINUE;
}

static void wl_source_finalize(GSource *base) {
    OmWaylandSource *src = (OmWaylandSource *)base;
    if (src->reading && src->wl_display) {
        wl_display_cancel_read(src->wl_display);
        src->reading = FALSE;
    }
}

static GSourceFuncs wl_source_funcs = {
    .prepare = wl_source_prepare,
    .check = wl_source_check,
    .dispatch = wl_source_dispatch,
    .finalize = wl_source_finalize,
};

/* ---- Wayland listeners for wl_output, dmabuf, pointer, layer_surface ---- */

static void on_wl_output_geometry(void *data, struct wl_output *wl_output,
                                  int32_t x, int32_t y, int32_t phys_w, int32_t phys_h,
                                  int32_t subpixel, const char *make, const char *model,
                                  int32_t transform) {
    OmWpeScreen *screen = OM_WPE_SCREEN(data);
    wpe_screen_set_position(WPE_SCREEN(screen), x, y);
    if (phys_w > 0 && phys_h > 0)
        wpe_screen_set_physical_size(WPE_SCREEN(screen), phys_w, phys_h);
}

static void on_wl_output_mode(void *data, struct wl_output *wl_output,
                              uint32_t flags, int32_t width, int32_t height, int32_t refresh) {
    OmWpeScreen *screen = OM_WPE_SCREEN(data);
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        if (width > 0 && height > 0)
            wpe_screen_set_size(WPE_SCREEN(screen), width, height);
        if (refresh > 0)
            wpe_screen_set_refresh_rate(WPE_SCREEN(screen), refresh);
    }
}

static void on_wl_output_done(void *data, struct wl_output *wl_output) {
    (void)data;
    (void)wl_output;
}

static void on_wl_output_scale(void *data, struct wl_output *wl_output, int32_t factor) {
    OmWpeScreen *screen = OM_WPE_SCREEN(data);
    if (factor > 0)
        wpe_screen_set_scale(WPE_SCREEN(screen), (double)factor);
}

static void on_wl_output_name(void *data, struct wl_output *wl_output, const char *name) {
    OmWpeScreen *screen = OM_WPE_SCREEN(data);
    g_free(screen->output_name);
    screen->output_name = g_strdup(name ? name : "");
}

static void on_wl_output_description(void *data, struct wl_output *wl_output, const char *desc) {
    (void)data;
    (void)wl_output;
    (void)desc;
}

static const struct wl_output_listener wl_output_listener = {
    .geometry = on_wl_output_geometry,
    .mode = on_wl_output_mode,
    .done = on_wl_output_done,
    .scale = on_wl_output_scale,
    .name = on_wl_output_name,
    .description = on_wl_output_description,
};

/* zwp_linux_dmabuf_feedback_v1 listener */
static void on_dmabuf_feedback_done(void *data, struct zwp_linux_dmabuf_feedback_v1 *fb) {
    (void)data;
    (void)fb;
}

static void on_dmabuf_feedback_format_table(void *data, struct zwp_linux_dmabuf_feedback_v1 *fb,
                                            int32_t fd, uint32_t size) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (self->feedback_table && self->feedback_table != MAP_FAILED) {
        munmap(self->feedback_table, self->feedback_table_len);
        self->feedback_table = NULL;
        self->feedback_table_len = 0;
    }
    if (fd >= 0 && size >= sizeof(OmDmabufTableEntry)) {
        void *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map != MAP_FAILED) {
            self->feedback_table = map;
            self->feedback_table_len = size;
        }
    }
    if (fd >= 0)
        close(fd);
}

static void on_dmabuf_feedback_main_device(void *data, struct zwp_linux_dmabuf_feedback_v1 *fb,
                                           struct wl_array *device) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (device && device->size >= sizeof(dev_t)) {
        memcpy(&self->main_dev_t, device->data, sizeof(dev_t));
        self->has_main_dev_t = TRUE;
    }
}

static void on_dmabuf_feedback_tranche_target_device(void *data, struct zwp_linux_dmabuf_feedback_v1 *fb,
                                                     struct wl_array *device) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (!self->has_main_dev_t && device && device->size >= sizeof(dev_t)) {
        memcpy(&self->main_dev_t, device->data, sizeof(dev_t));
        self->has_main_dev_t = TRUE;
    }
}

static void on_dmabuf_feedback_tranche_flags(void *data, struct zwp_linux_dmabuf_feedback_v1 *fb,
                                             uint32_t flags) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    self->current_tranche_flags = flags;
}

static void on_dmabuf_feedback_tranche_formats(void *data, struct zwp_linux_dmabuf_feedback_v1 *fb,
                                               struct wl_array *indices) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (!self->feedback_table || !indices)
        return;
    if (!self->current_tranche_pairs)
        self->current_tranche_pairs = g_array_new(FALSE, FALSE, sizeof(OmDmabufPair));

    size_t max_entries = self->feedback_table_len / sizeof(OmDmabufTableEntry);
    size_t n_idx = indices->size / sizeof(uint16_t);
    const uint16_t *idx_arr = indices->data;
    for (size_t i = 0; i < n_idx && self->current_tranche_pairs->len < MAX_DMABUF_PAIRS; i++) {
        uint16_t idx = idx_arr[i];
        if (idx < max_entries) {
            OmDmabufPair pair = {
                .fourcc = self->feedback_table[idx].format,
                .modifier = self->feedback_table[idx].modifier,
            };
            g_array_append_val(self->current_tranche_pairs, pair);
        }
    }
}

static void on_dmabuf_feedback_tranche_done(void *data, struct zwp_linux_dmabuf_feedback_v1 *fb) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (self->current_tranche_pairs && self->current_tranche_pairs->len > 0 &&
        self->tranches->len < MAX_DMABUF_TRANCHES) {
        OmDmabufTranche *t = g_new0(OmDmabufTranche, 1);
        t->flags = self->current_tranche_flags;
        t->pairs = g_steal_pointer(&self->current_tranche_pairs);
        g_ptr_array_add(self->tranches, t);
    } else if (self->current_tranche_pairs) {
        g_array_set_size(self->current_tranche_pairs, 0);
    }
    self->current_tranche_flags = 0;
}

static const struct zwp_linux_dmabuf_feedback_v1_listener dmabuf_feedback_listener = {
    .done = on_dmabuf_feedback_done,
    .format_table = on_dmabuf_feedback_format_table,
    .main_device = on_dmabuf_feedback_main_device,
    .tranche_done = on_dmabuf_feedback_tranche_done,
    .tranche_target_device = on_dmabuf_feedback_tranche_target_device,
    .tranche_formats = on_dmabuf_feedback_tranche_formats,
    .tranche_flags = on_dmabuf_feedback_tranche_flags,
};

/* Legacy zwp_linux_dmabuf_v1 v1-v3 listener */
static void on_dmabuf_legacy_format(void *data, struct zwp_linux_dmabuf_v1 *dmabuf, uint32_t format) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (self->dmabuf_version < 3 && self->legacy_pairs->len < MAX_DMABUF_PAIRS) {
        OmDmabufPair p = {.fourcc = format, .modifier = DRM_FORMAT_MOD_INVALID};
        g_array_append_val(self->legacy_pairs, p);
    }
}

static void on_dmabuf_legacy_modifier(void *data, struct zwp_linux_dmabuf_v1 *dmabuf,
                                      uint32_t format, uint32_t mod_hi, uint32_t mod_lo) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (self->legacy_pairs->len < MAX_DMABUF_PAIRS) {
        OmDmabufPair p = {
            .fourcc = format,
            .modifier = ((uint64_t)mod_hi << 32) | (uint64_t)mod_lo,
        };
        g_array_append_val(self->legacy_pairs, p);
    }
}

static const struct zwp_linux_dmabuf_v1_listener dmabuf_legacy_listener = {
    .format = on_dmabuf_legacy_format,
    .modifier = on_dmabuf_legacy_modifier,
};

/* wl_pointer & wl_seat listeners (never binds wl_keyboard or zwp_text_input_v3) */
static OmWpeView *om_wpe_display_find_view_by_surface(OmWpeDisplay *self, struct wl_surface *surface) {
    if (!surface)
        return NULL;
    for (guint i = 0; i < self->views->len; i++) {
        OmWpeView *v = g_ptr_array_index(self->views, i);
        if (v && v->wl_surface == surface)
            return v;
    }
    return NULL;
}

static void on_pointer_enter(void *data, struct wl_pointer *ptr, uint32_t serial,
                             struct wl_surface *surface, wl_fixed_t sx, wl_fixed_t sy) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    OmWpeView *view = om_wpe_display_find_view_by_surface(self, surface);
    self->pointer_view = view;
    self->pointer_x = wl_fixed_to_double(sx);
    self->pointer_y = wl_fixed_to_double(sy);
    if (view) {
        WPEEvent *ev = wpe_event_pointer_move_new(WPE_EVENT_POINTER_ENTER, WPE_VIEW(view),
                                                  WPE_INPUT_SOURCE_MOUSE, 0, self->pointer_mods,
                                                  self->pointer_x, self->pointer_y, 0.0, 0.0);
        wpe_view_event(WPE_VIEW(view), ev);
        wpe_event_unref(ev);
    }
}

static void on_pointer_leave(void *data, struct wl_pointer *ptr, uint32_t serial,
                             struct wl_surface *surface) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    OmWpeView *view = om_wpe_display_find_view_by_surface(self, surface);
    if (!view)
        view = self->pointer_view;
    if (view) {
        WPEEvent *ev = wpe_event_pointer_move_new(WPE_EVENT_POINTER_LEAVE, WPE_VIEW(view),
                                                  WPE_INPUT_SOURCE_MOUSE, 0, self->pointer_mods,
                                                  self->pointer_x, self->pointer_y, 0.0, 0.0);
        wpe_view_event(WPE_VIEW(view), ev);
        wpe_event_unref(ev);
    }
    if (self->pointer_view == view)
        self->pointer_view = NULL;
}

static void on_pointer_motion(void *data, struct wl_pointer *ptr, uint32_t time,
                              wl_fixed_t sx, wl_fixed_t sy) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    double nx = wl_fixed_to_double(sx);
    double ny = wl_fixed_to_double(sy);
    double dx = nx - self->pointer_x;
    double dy = ny - self->pointer_y;
    self->pointer_x = nx;
    self->pointer_y = ny;
    if (self->pointer_view) {
        WPEEvent *ev = wpe_event_pointer_move_new(WPE_EVENT_POINTER_MOVE, WPE_VIEW(self->pointer_view),
                                                  WPE_INPUT_SOURCE_MOUSE, time, self->pointer_mods,
                                                  nx, ny, dx, dy);
        wpe_view_event(WPE_VIEW(self->pointer_view), ev);
        wpe_event_unref(ev);
    }
}

static void on_pointer_button(void *data, struct wl_pointer *ptr, uint32_t serial,
                              uint32_t time, uint32_t button, uint32_t state) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    guint wpe_btn = 0;
    WPEModifiers mod_bit = 0;
    if (button == BTN_LEFT) {
        wpe_btn = WPE_BUTTON_PRIMARY;
        mod_bit = WPE_MODIFIER_POINTER_BUTTON1;
    } else if (button == BTN_MIDDLE) {
        wpe_btn = WPE_BUTTON_MIDDLE;
        mod_bit = WPE_MODIFIER_POINTER_BUTTON2;
    } else if (button == BTN_RIGHT) {
        wpe_btn = WPE_BUTTON_SECONDARY;
        mod_bit = WPE_MODIFIER_POINTER_BUTTON3;
    } else {
        wpe_btn = (button >= BTN_LEFT) ? (button - BTN_LEFT + 1) : 1;
    }

    gboolean pressed = (state == WL_POINTER_BUTTON_STATE_PRESSED);
    if (pressed)
        self->pointer_mods |= mod_bit;
    else
        self->pointer_mods &= ~mod_bit;

    if (self->pointer_view) {
        guint press_count = pressed
                                ? wpe_view_compute_press_count(WPE_VIEW(self->pointer_view),
                                                               self->pointer_x, self->pointer_y,
                                                               wpe_btn, time)
                                : 0;
        WPEEvent *ev = wpe_event_pointer_button_new(pressed ? WPE_EVENT_POINTER_DOWN : WPE_EVENT_POINTER_UP,
                                                    WPE_VIEW(self->pointer_view), WPE_INPUT_SOURCE_MOUSE,
                                                    time, self->pointer_mods, wpe_btn,
                                                    self->pointer_x, self->pointer_y, press_count);
        wpe_view_event(WPE_VIEW(self->pointer_view), ev);
        wpe_event_unref(ev);
    }

    if (!pressed && button == BTN_LEFT && self->is_preview && self->app)
        om_app_on_preview_click(self->app);
}

static void on_pointer_axis(void *data, struct wl_pointer *ptr, uint32_t time,
                            uint32_t axis, wl_fixed_t value) {
    (void)data;
    (void)ptr;
    (void)time;
    (void)axis;
    (void)value;
}

static void on_pointer_frame(void *data, struct wl_pointer *ptr) {
    (void)data;
    (void)ptr;
}

static void on_pointer_axis_source(void *data, struct wl_pointer *ptr, uint32_t src) {
    (void)data;
    (void)ptr;
    (void)src;
}

static void on_pointer_axis_stop(void *data, struct wl_pointer *ptr, uint32_t t, uint32_t a) {
    (void)data;
    (void)ptr;
    (void)t;
    (void)a;
}

static void on_pointer_axis_discrete(void *data, struct wl_pointer *ptr, uint32_t a, int32_t d) {
    (void)data;
    (void)ptr;
    (void)a;
    (void)d;
}

static const struct wl_pointer_listener wl_pointer_listener = {
    .enter = on_pointer_enter,
    .leave = on_pointer_leave,
    .motion = on_pointer_motion,
    .button = on_pointer_button,
    .axis = on_pointer_axis,
    .frame = on_pointer_frame,
    .axis_source = on_pointer_axis_source,
    .axis_stop = on_pointer_axis_stop,
    .axis_discrete = on_pointer_axis_discrete,
};

static void on_seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !self->wl_pointer) {
        self->wl_pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(self->wl_pointer, &wl_pointer_listener, self);
        wpe_display_set_available_input_devices(WPE_DISPLAY(self), WPE_AVAILABLE_INPUT_DEVICE_MOUSE);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && self->wl_pointer) {
        if (wl_pointer_get_version(self->wl_pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
            wl_pointer_release(self->wl_pointer);
        else
            wl_pointer_destroy(self->wl_pointer);
        self->wl_pointer = NULL;
        wpe_display_set_available_input_devices(WPE_DISPLAY(self), WPE_AVAILABLE_INPUT_DEVICE_NONE);
    }
}

static void on_seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener wl_seat_listener = {
    .capabilities = on_seat_capabilities,
    .name = on_seat_name,
};

/* Registry listener: binds ONLY required display/layer/buffer globals.
 * NEVER binds zwp_text_input_manager_v3, zwp_idle_inhibit_manager_v1, or xdg_exporter. */
static void on_registry_global(void *data, struct wl_registry *registry,
                               uint32_t name, const char *interface, uint32_t version) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        uint32_t v = MIN(version, 6u);
        self->wl_compositor = wl_registry_bind(registry, name, &wl_compositor_interface, v);
        self->compositor_version = v;
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        self->wl_shm = wl_registry_bind(registry, name, &wl_shm_interface, 1u);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        uint32_t v = MIN(version, 4u);
        self->layer_shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, v);
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0) {
        self->viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1u);
    } else if (strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        self->fractional_scale_mgr = wl_registry_bind(registry, name,
                                                      &wp_fractional_scale_manager_v1_interface, 1u);
    } else if (strcmp(interface, zwp_linux_dmabuf_v1_interface.name) == 0) {
        uint32_t v = MIN(version, 4u);
        self->dmabuf = wl_registry_bind(registry, name, &zwp_linux_dmabuf_v1_interface, v);
        self->dmabuf_version = v;
        if (v >= 4u) {
            self->dmabuf_feedback = zwp_linux_dmabuf_v1_get_default_feedback(self->dmabuf);
            zwp_linux_dmabuf_feedback_v1_add_listener(self->dmabuf_feedback, &dmabuf_feedback_listener, self);
        } else {
            zwp_linux_dmabuf_v1_add_listener(self->dmabuf, &dmabuf_legacy_listener, self);
        }
    } else if (strcmp(interface, wl_output_interface.name) == 0) {
        uint32_t v = MIN(version, 4u);
        struct wl_output *out = wl_registry_bind(registry, name, &wl_output_interface, v);
        OmWpeScreen *screen = g_object_new(OM_TYPE_WPE_SCREEN, "id", (guint)name, NULL);
        screen->global_name = name;
        screen->wl_output = out;
        wl_output_add_listener(out, &wl_output_listener, screen);
        g_ptr_array_add(self->screens, screen);
        /* If display is already connected, announce hotplugged screen immediately. */
        if (self->wl_source) {
            screen->announced = TRUE;
            wpe_display_screen_added(WPE_DISPLAY(self), WPE_SCREEN(screen));
        }
    } else if (strcmp(interface, wl_seat_interface.name) == 0 && !self->wl_seat) {
        uint32_t v = MIN(version, 5u);
        self->wl_seat = wl_registry_bind(registry, name, &wl_seat_interface, v);
        wl_seat_add_listener(self->wl_seat, &wl_seat_listener, self);
    }
}

static void on_registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(data);
    for (guint i = 0; i < self->screens->len; i++) {
        OmWpeScreen *screen = g_ptr_array_index(self->screens, i);
        if (screen->global_name == name) {
            g_object_ref(screen);
            g_ptr_array_remove_index(self->screens, i);
            if (screen->announced)
                wpe_display_screen_removed(WPE_DISPLAY(self), WPE_SCREEN(screen));
            g_object_unref(screen);
            break;
        }
    }
}

static const struct wl_registry_listener wl_registry_listener = {
    .global = on_registry_global,
    .global_remove = on_registry_global_remove,
};

/* ---- OmWpeView Wayland Layer-Shell & Zero-GL DMABuf/SHM Rendering ---- */

static void om_wpe_view_update_opaque_region(OmWpeView *self) {
    if (!self->wl_surface)
        return;
    OmWpeDisplay *dpy = OM_WPE_DISPLAY(wpe_view_get_display(WPE_VIEW(self)));
    if (self->is_preview || !dpy || !dpy->wl_compositor || self->logical_w <= 0 || self->logical_h <= 0) {
        wl_surface_set_opaque_region(self->wl_surface, NULL);
        return;
    }
    struct wl_region *reg = wl_compositor_create_region(dpy->wl_compositor);
    wl_region_add(reg, 0, 0, self->logical_w, self->logical_h);
    wl_surface_set_opaque_region(self->wl_surface, reg);
    wl_region_destroy(reg);
}

static void on_layer_surface_configure(void *data, struct zwlr_layer_surface_v1 *surface,
                                       uint32_t serial, uint32_t width, uint32_t height) {
    OmWpeView *self = OM_WPE_VIEW(data);
    zwlr_layer_surface_v1_ack_configure(surface, serial);

    int lw = (width > 0) ? (int)width : self->logical_w;
    int lh = (height > 0) ? (int)height : self->logical_h;
    if (lw <= 0) lw = 1280;
    if (lh <= 0) lh = 720;

    gboolean size_changed = (lw != self->logical_w || lh != self->logical_h);
    self->logical_w = lw;
    self->logical_h = lh;
    om_wpe_view_update_opaque_region(self);

    if (self->toplevel) {
        wpe_toplevel_resized(WPE_TOPLEVEL(self->toplevel), lw, lh);
        wpe_toplevel_state_changed(WPE_TOPLEVEL(self->toplevel),
                                   WPE_TOPLEVEL_STATE_FULLSCREEN | WPE_TOPLEVEL_STATE_ACTIVE);
    }
    if (size_changed || !self->configured)
        wpe_view_resized(WPE_VIEW(self), lw, lh);

    if (!self->configured) {
        self->configured = TRUE;
        if (!self->occluded_hidden)
            wpe_view_map(WPE_VIEW(self));
    }
}

static void on_layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *surface) {
    OmWpeView *self = OM_WPE_VIEW(data);
    self->closed = TRUE;
    wpe_view_unmap(WPE_VIEW(self));
    wpe_view_closed(WPE_VIEW(self));
    OmWpeDisplay *dpy = OM_WPE_DISPLAY(wpe_view_get_display(WPE_VIEW(self)));
    if (dpy && dpy->app)
        om_app_quit(dpy->app, 0);
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = on_layer_surface_configure,
    .closed = on_layer_surface_closed,
};

static void on_fractional_scale_preferred(void *data, struct wp_fractional_scale_v1 *fs,
                                          uint32_t scale_120) {
    OmWpeView *self = OM_WPE_VIEW(data);
    if (scale_120 == 0)
        return;
    double new_scale = (double)scale_120 / 120.0;
    self->has_fractional_scale = TRUE;
    if (fabs(new_scale - self->scale) > 1e-4) {
        self->scale = new_scale;
        if (self->toplevel)
            wpe_toplevel_scale_changed(WPE_TOPLEVEL(self->toplevel), new_scale);
    }
}

static const struct wp_fractional_scale_v1_listener fractional_scale_listener = {
    .preferred_scale = on_fractional_scale_preferred,
};

static void on_wl_buffer_release(void *data, struct wl_buffer *wl_buffer) {
    OmBufferAttachment *att = data;
    if (!att || !att->in_use)
        return;
    att->in_use = FALSE;
    WPEBuffer *buf = g_steal_pointer(&att->in_flight_buf);
    if (buf) {
        if (att->active_view && !att->active_view->closed)
            wpe_view_buffer_released(WPE_VIEW(att->active_view), buf);
        g_object_unref(buf);
    }
}

static const struct wl_buffer_listener wl_buffer_listener = {
    .release = on_wl_buffer_release,
};

static void om_buffer_attachment_destroy(gpointer data) {
    OmBufferAttachment *att = data;
    if (!att)
        return;
    if (att->active_view && att->active_view->tracked_attachments)
        g_ptr_array_remove_fast(att->active_view->tracked_attachments, att);
    if (att->in_flight_buf) {
        WPEBuffer *buf = g_steal_pointer(&att->in_flight_buf);
        g_object_unref(buf);
    }
    if (att->wl_buf) {
        wl_buffer_destroy(att->wl_buf);
        att->wl_buf = NULL;
    }
    if (att->shm_map && att->shm_map != MAP_FAILED && att->shm_size > 0) {
        munmap(att->shm_map, att->shm_size);
        att->shm_map = NULL;
    }
    g_free(att);
}

static void on_surface_frame_done(void *data, struct wl_callback *cb, uint32_t cb_time) {
    OmWpeView *self = OM_WPE_VIEW(data);
    if (cb)
        wl_callback_destroy(cb);
    if (self->frame_cb == cb)
        self->frame_cb = NULL;

    WPEBuffer *rendered_buf = g_steal_pointer(&self->pending_frame_buf);
    if (rendered_buf) {
        if (!self->closed)
            wpe_view_buffer_rendered(WPE_VIEW(self), rendered_buf);
        g_object_unref(rendered_buf);
    }

    if (self->target_screen)
        om_wpe_screen_notify_vsync(self->target_screen);
}

static const struct wl_callback_listener surface_frame_listener = {
    .done = on_surface_frame_done,
};

/* Synchronous fallback only for ancient compositors with zwp_linux_dmabuf_v1 v1 (no create_immed). */
typedef struct {
    struct wl_buffer *buffer;
    gboolean done;
} OmDmabufCreateSync;

static void on_dmabuf_params_created(void *data, struct zwp_linux_buffer_params_v1 *params,
                                     struct wl_buffer *buffer) {
    OmDmabufCreateSync *sync = data;
    sync->buffer = buffer;
    sync->done = TRUE;
}

static void on_dmabuf_params_failed(void *data, struct zwp_linux_buffer_params_v1 *params) {
    OmDmabufCreateSync *sync = data;
    sync->buffer = NULL;
    sync->done = TRUE;
}

static const struct zwp_linux_buffer_params_v1_listener dmabuf_params_listener = {
    .created = on_dmabuf_params_created,
    .failed = on_dmabuf_params_failed,
};

static OmBufferAttachment *ensure_dmabuf_wl_buffer(OmWpeView *self, OmWpeDisplay *dpy,
                                                   WPEBuffer *buffer, GError **error) {
    OmBufferAttachment *att = wpe_buffer_get_user_data(buffer);
    if (att && att->wl_buf)
        return att;

    if (!dpy->dmabuf) {
        g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                            "Compositor lacks zwp_linux_dmabuf_v1");
        return NULL;
    }

    WPEBufferDMABuf *dmabuf = WPE_BUFFER_DMA_BUF(buffer);
    int width = wpe_buffer_get_width(buffer);
    int height = wpe_buffer_get_height(buffer);
    guint32 format = wpe_buffer_dma_buf_get_format(dmabuf);
    guint32 n_planes = wpe_buffer_dma_buf_get_n_planes(dmabuf);
    guint64 modifier = wpe_buffer_dma_buf_get_modifier(dmabuf);

    struct zwp_linux_buffer_params_v1 *params = zwp_linux_dmabuf_v1_create_params(dpy->dmabuf);
    for (guint32 p = 0; p < n_planes; p++) {
        int fd = wpe_buffer_dma_buf_get_fd(dmabuf, p);
        guint32 offset = wpe_buffer_dma_buf_get_offset(dmabuf, p);
        guint32 stride = wpe_buffer_dma_buf_get_stride(dmabuf, p);
        zwp_linux_buffer_params_v1_add(params, fd, p, offset, stride,
                                       (uint32_t)(modifier >> 32),
                                       (uint32_t)(modifier & 0xffffffffu));
    }

    struct wl_buffer *wl_buf = NULL;
    if (dpy->dmabuf_version >= ZWP_LINUX_BUFFER_PARAMS_V1_CREATE_IMMED_SINCE_VERSION) {
        wl_buf = zwp_linux_buffer_params_v1_create_immed(params, width, height, format, 0);
        zwp_linux_buffer_params_v1_destroy(params);
    } else {
        OmDmabufCreateSync sync = {0};
        zwp_linux_buffer_params_v1_add_listener(params, &dmabuf_params_listener, &sync);
        zwp_linux_buffer_params_v1_create(params, width, height, format, 0);
        wl_display_roundtrip(dpy->wl_display);
        zwp_linux_buffer_params_v1_destroy(params);
        wl_buf = sync.buffer;
    }

    if (!wl_buf) {
        g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                            "Failed to import WPEBufferDMABuf into wl_buffer");
        return NULL;
    }

    att = g_new0(OmBufferAttachment, 1);
    att->wl_buf = wl_buf;
    att->width = width;
    att->height = height;
    att->active_view = self;
    g_ptr_array_add(self->tracked_attachments, att);
    wl_buffer_add_listener(wl_buf, &wl_buffer_listener, att);
    wpe_buffer_set_user_data(buffer, att, om_buffer_attachment_destroy);
    return att;
}

static int create_anon_shm_fd(size_t size) {
    int fd = -1;
#ifdef __linux__
    fd = memfd_create("omarchy-ambient-wpe-shm", MFD_CLOEXEC);
#endif
    if (fd < 0) {
        char tmpl[] = "/dev/shm/omarchy-ambient-wpe-XXXXXX";
        fd = mkostemp(tmpl, O_CLOEXEC);
        if (fd >= 0)
            unlink(tmpl);
    }
    if (fd < 0)
        return -1;
    if (ftruncate(fd, (off_t)size) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static OmBufferAttachment *ensure_shm_wl_buffer(OmWpeView *self, OmWpeDisplay *dpy,
                                                WPEBuffer *buffer,
                                                const WPERectangle *damage_rects,
                                                guint n_damage_rects,
                                                GError **error) {
    if (!dpy->wl_shm) {
        g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                            "Compositor lacks wl_shm");
        return NULL;
    }

    WPEBufferSHM *shm_buf = WPE_BUFFER_SHM(buffer);
    int width = wpe_buffer_get_width(buffer);
    int height = wpe_buffer_get_height(buffer);
    guint stride = wpe_buffer_shm_get_stride(shm_buf);
    GBytes *data = wpe_buffer_shm_get_data(shm_buf);
    if (width <= 0 || height <= 0 || stride < (guint)width * 4u || !data) {
        g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                            "Invalid WPEBufferSHM geometry");
        return NULL;
    }

    gsize src_len = 0;
    const uint8_t *src = g_bytes_get_data(data, &src_len);
    size_t needed = (size_t)stride * (size_t)height;
    if (!src || src_len < needed) {
        g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                            "Truncated WPEBufferSHM byte payload");
        return NULL;
    }

    OmBufferAttachment *att = wpe_buffer_get_user_data(buffer);
    gboolean fresh = FALSE;
    if (!att || !att->wl_buf || att->width != width || att->height != height || att->stride != stride) {
        int fd = create_anon_shm_fd(needed);
        if (fd < 0) {
            g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                                "Failed to allocate wl_shm backing memfd");
            return NULL;
        }
        void *map = mmap(NULL, needed, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (map == MAP_FAILED) {
            close(fd);
            g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                                "Failed to mmap wl_shm backing memfd");
            return NULL;
        }
        struct wl_shm_pool *pool = wl_shm_create_pool(dpy->wl_shm, fd, (int32_t)needed);
        uint32_t fmt = self->is_preview ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888;
        struct wl_buffer *wl_buf = wl_shm_pool_create_buffer(pool, 0, width, height, (int32_t)stride, fmt);
        wl_shm_pool_destroy(pool);
        close(fd);

        if (!wl_buf) {
            munmap(map, needed);
            g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                                "wl_shm_pool_create_buffer failed");
            return NULL;
        }

        att = g_new0(OmBufferAttachment, 1);
        att->wl_buf = wl_buf;
        att->shm_map = map;
        att->shm_size = needed;
        att->width = width;
        att->height = height;
        att->stride = stride;
        att->active_view = self;
        g_ptr_array_add(self->tracked_attachments, att);
        wl_buffer_add_listener(wl_buf, &wl_buffer_listener, att);
        wpe_buffer_set_user_data(buffer, att, om_buffer_attachment_destroy);
        fresh = TRUE;
    }

    (void)fresh;
    (void)damage_rects;
    (void)n_damage_rects;
    /* Each WPEBufferSHM owns a distinct memfd buffer; surface damage rects
     * only cover changes since the immediately preceding frame, not buffer-age
     * changes across 2+ alternating SHM buffers, so always copy the full frame. */
    memcpy(att->shm_map, src, needed);
    return att;
}

typedef struct {
    OmWpeView *view;
    WPEBuffer *buffer;
} OmImmediateBufferDone;

static gboolean complete_buffer_idle_cb(gpointer data) {
    OmImmediateBufferDone *d = data;
    if (!d->view->closed) {
        wpe_view_buffer_rendered(WPE_VIEW(d->view), d->buffer);
        wpe_view_buffer_released(WPE_VIEW(d->view), d->buffer);
    }
    g_object_unref(d->buffer);
    g_object_unref(d->view);
    g_free(d);
    return G_SOURCE_REMOVE;
}

static gboolean om_wpe_view_render_buffer(WPEView *view,
                                          WPEBuffer *buffer,
                                          const WPERectangle *damage_rects,
                                          guint n_damage_rects,
                                          GError **error) {
    OmWpeView *self = OM_WPE_VIEW(view);
    OmWpeDisplay *dpy = OM_WPE_DISPLAY(wpe_view_get_display(view));
    if (!dpy || !self->wl_surface || self->closed) {
        g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                            "Wayland surface unavailable");
        return FALSE;
    }

    /* Drain any explicit rendering fence before implicit-sync Wayland attach. */
    int fence_fd = wpe_buffer_take_rendering_fence(buffer);
    if (fence_fd >= 0) {
        struct pollfd pfd = {.fd = fence_fd, .events = POLLIN};
        (void)poll(&pfd, 1, 50);
        close(fence_fd);
    }

    /* Never attach a buffer prior to initial layer_surface.configure or while occluded. */
    if (!self->configured || self->occluded_hidden) {
        OmImmediateBufferDone *done = g_new0(OmImmediateBufferDone, 1);
        done->view = g_object_ref(self);
        done->buffer = g_object_ref(buffer);
        g_idle_add(complete_buffer_idle_cb, done);
        return TRUE;
    }

    OmBufferAttachment *att = NULL;
    if (WPE_IS_BUFFER_DMA_BUF(buffer)) {
        att = ensure_dmabuf_wl_buffer(self, dpy, buffer, error);
    } else if (WPE_IS_BUFFER_SHM(buffer)) {
        att = ensure_shm_wl_buffer(self, dpy, buffer, damage_rects, n_damage_rects, error);
    } else {
        g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                            "Unsupported WPEBuffer subclass");
        return FALSE;
    }
    if (!att || !att->wl_buf)
        return FALSE;

    att->active_view = self;
    if (att->in_flight_buf && att->in_flight_buf != buffer) {
        WPEBuffer *old = g_steal_pointer(&att->in_flight_buf);
        wpe_view_buffer_released(view, old);
        g_object_unref(old);
    }
    if (!att->in_flight_buf)
        att->in_flight_buf = g_object_ref(buffer);
    att->in_use = TRUE;

    /* Complete any superseded frame callback so no buffer ever misses buffer_rendered. */
    if (self->frame_cb) {
        wl_callback_destroy(self->frame_cb);
        self->frame_cb = NULL;
    }
    if (self->pending_frame_buf) {
        WPEBuffer *prev = g_steal_pointer(&self->pending_frame_buf);
        wpe_view_buffer_rendered(view, prev);
        g_object_unref(prev);
    }

    self->pending_frame_buf = g_object_ref(buffer);
    self->frame_cb = wl_surface_frame(self->wl_surface);
    wl_callback_add_listener(self->frame_cb, &surface_frame_listener, self);

    wl_surface_attach(self->wl_surface, att->wl_buf, 0, 0);
    if (dpy->compositor_version >= WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION)
        wl_surface_damage_buffer(self->wl_surface, 0, 0, INT32_MAX, INT32_MAX);
    else
        wl_surface_damage(self->wl_surface, 0, 0, INT32_MAX, INT32_MAX);

    if (self->viewport) {
        wp_viewport_set_destination(self->viewport, self->logical_w, self->logical_h);
    } else if (!self->has_fractional_scale && dpy->compositor_version >= WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION) {
        int int_scale = MAX(1, (int)llround(self->scale));
        wl_surface_set_buffer_scale(self->wl_surface, int_scale);
    }

    wl_surface_commit(self->wl_surface);
    wl_display_flush(dpy->wl_display);
    return TRUE;
}

static gboolean om_wpe_view_can_be_mapped(WPEView *view) {
    OmWpeView *self = OM_WPE_VIEW(view);
    return self->configured && !self->occluded_hidden && !self->closed;
}

static void om_wpe_view_set_opaque_rectangles(WPEView *view, WPERectangle *rects, guint n_rects) {
    OmWpeView *self = OM_WPE_VIEW(view);
    OmWpeDisplay *dpy = OM_WPE_DISPLAY(wpe_view_get_display(view));
    if (!self->wl_surface || !dpy || !dpy->wl_compositor)
        return;
    if (self->is_preview) {
        wl_surface_set_opaque_region(self->wl_surface, NULL);
        return;
    }
    if (!rects || n_rects == 0) {
        om_wpe_view_update_opaque_region(self);
        return;
    }
    struct wl_region *reg = wl_compositor_create_region(dpy->wl_compositor);
    for (guint i = 0; i < n_rects; i++)
        wl_region_add(reg, rects[i].x, rects[i].y, rects[i].width, rects[i].height);
    wl_surface_set_opaque_region(self->wl_surface, reg);
    wl_region_destroy(reg);
}

static void om_wpe_view_set_occluded_hidden(OmWpeView *self, gboolean hidden) {
    if (self->occluded_hidden == hidden)
        return;
    self->occluded_hidden = hidden;
    if (hidden) {
        wpe_view_unmap(WPE_VIEW(self));
        if (self->frame_cb) {
            wl_callback_destroy(self->frame_cb);
            self->frame_cb = NULL;
        }
        if (self->pending_frame_buf) {
            WPEBuffer *prev = g_steal_pointer(&self->pending_frame_buf);
            wpe_view_buffer_rendered(WPE_VIEW(self), prev);
            g_object_unref(prev);
        }
    } else if (self->configured && !self->closed) {
        wpe_view_map(WPE_VIEW(self));
    }
}

static void om_wpe_view_dispose(GObject *object) {
    OmWpeView *self = OM_WPE_VIEW(object);
    self->closed = TRUE;

    WPEDisplay *base_dpy = wpe_view_get_display(WPE_VIEW(self));
    if (base_dpy && OM_IS_WPE_DISPLAY(base_dpy)) {
        OmWpeDisplay *dpy = OM_WPE_DISPLAY(base_dpy);
        if (dpy->pointer_view == self)
            dpy->pointer_view = NULL;
        if (dpy->views)
            g_ptr_array_remove_fast(dpy->views, self);
    }

    if (self->tracked_attachments) {
        for (guint i = 0; i < self->tracked_attachments->len; i++) {
            OmBufferAttachment *att = g_ptr_array_index(self->tracked_attachments, i);
            if (att)
                att->active_view = NULL;
        }
        g_ptr_array_set_size(self->tracked_attachments, 0);
    }

    if (self->frame_cb) {
        wl_callback_destroy(self->frame_cb);
        self->frame_cb = NULL;
    }
    g_clear_object(&self->pending_frame_buf);

    if (self->fractional_scale) {
        wp_fractional_scale_v1_destroy(self->fractional_scale);
        self->fractional_scale = NULL;
    }
    if (self->viewport) {
        wp_viewport_destroy(self->viewport);
        self->viewport = NULL;
    }
    if (self->layer_surface) {
        zwlr_layer_surface_v1_destroy(self->layer_surface);
        self->layer_surface = NULL;
    }
    if (self->wl_surface) {
        wl_surface_destroy(self->wl_surface);
        self->wl_surface = NULL;
    }
    g_clear_object(&self->toplevel);
    g_clear_object(&self->target_screen);

    G_OBJECT_CLASS(om_wpe_view_parent_class)->dispose(object);
}

static void om_wpe_view_finalize(GObject *object) {
    OmWpeView *self = OM_WPE_VIEW(object);
    if (self->tracked_attachments) {
        g_ptr_array_free(self->tracked_attachments, TRUE);
        self->tracked_attachments = NULL;
    }
    G_OBJECT_CLASS(om_wpe_view_parent_class)->finalize(object);
}

static void om_wpe_view_init(OmWpeView *self) {
    self->logical_w = 1280;
    self->logical_h = 720;
    self->scale = 1.0;
    self->tracked_attachments = g_ptr_array_new();
}

static void om_wpe_view_class_init(OmWpeViewClass *klass) {
    GObjectClass *gobject_class = G_OBJECT_CLASS(klass);
    WPEViewClass *view_class = WPE_VIEW_CLASS(klass);
    gobject_class->dispose = om_wpe_view_dispose;
    gobject_class->finalize = om_wpe_view_finalize;
    view_class->render_buffer = om_wpe_view_render_buffer;
    view_class->can_be_mapped = om_wpe_view_can_be_mapped;
    view_class->set_opaque_rectangles = om_wpe_view_set_opaque_rectangles;
}

/* ---- Layer-shell surface setup inside OmWpeDisplay::create_view ---- */

static enum zwlr_layer_shell_v1_layer resolve_layer_from_env(gboolean is_preview) {
    const char *layer = env_nonempty("OMARCHY_AMBIENT_LAYER");
    if (!layer)
        return is_preview ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
    if (strcmp(layer, "background") == 0)
        return ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
    if (strcmp(layer, "top") == 0)
        return ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    if (strcmp(layer, "overlay") == 0)
        return ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    return ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
}

static enum zwlr_layer_surface_v1_keyboard_interactivity resolve_keyboard_from_env(void) {
    const char *kb = env_or("OMARCHY_AMBIENT_KEYBOARD", "none");
    if (strcmp(kb, "exclusive") == 0)
        return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
    if (strcmp(kb, "on_demand") == 0)
        return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
    return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
}

typedef struct {
    int x, y, width, height;
} OmRect;

static gboolean parse_rect_from_env(OmRect *out) {
    const char *val = env_nonempty("OMARCHY_AMBIENT_RECT");
    char tail = '\0';
    if (!val || sscanf(val, "%d,%d,%d,%d%c", &out->x, &out->y, &out->width, &out->height, &tail) != 4 ||
        out->x < 0 || out->y < 0 || out->width <= 0 || out->height <= 0) {
        return FALSE;
    }
    return TRUE;
}

static WPEView *om_wpe_display_create_view(WPEDisplay *display) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(display);
    OmWpeView *view = g_object_new(OM_TYPE_WPE_VIEW, "display", display, NULL);
    view->is_preview = self->is_preview;
    g_ptr_array_add(self->views, view);

    OmWpeScreen *screen = self->pending_view_screen;
    if (!screen && self->screens->len > 0)
        screen = g_ptr_array_index(self->screens, 0);
    if (screen)
        view->target_screen = g_object_ref(screen);

    double init_scale = 1.0;
    const char *env_scale = env_nonempty("OMARCHY_AMBIENT_SCALE");
    if (env_scale) {
        double s = g_ascii_strtod(env_scale, NULL);
        if (s > 0.1 && s <= 8.0)
            init_scale = s;
    } else if (screen) {
        double s = wpe_screen_get_scale(WPE_SCREEN(screen));
        if (s > 0.1)
            init_scale = s;
    }
    view->scale = init_scale;

    int init_w = 1280, init_h = 720;
    OmRect rect = {0};
    gboolean has_rect = parse_rect_from_env(&rect);
    if (has_rect) {
        init_w = rect.width;
        init_h = rect.height;
    } else {
        const char *ew = env_nonempty("OMARCHY_AMBIENT_WIDTH");
        const char *eh = env_nonempty("OMARCHY_AMBIENT_HEIGHT");
        if (ew && eh) {
            int pw = atoi(ew), ph = atoi(eh);
            if (pw > 0 && ph > 0) {
                init_w = MAX(1, (int)(pw / init_scale));
                init_h = MAX(1, (int)(ph / init_scale));
            }
        } else if (screen) {
            int sw = wpe_screen_get_width(WPE_SCREEN(screen));
            int sh = wpe_screen_get_height(WPE_SCREEN(screen));
            if (sw > 0 && sh > 0) {
                init_w = MAX(1, (int)(sw / init_scale));
                init_h = MAX(1, (int)(sh / init_scale));
            }
        }
    }
    view->logical_w = init_w;
    view->logical_h = init_h;

    OmWpeToplevel *toplevel = g_object_new(OM_TYPE_WPE_TOPLEVEL,
                                           "display", display,
                                           "max-views", 1u,
                                           NULL);
    if (screen)
        toplevel->screen = g_object_ref(screen);
    view->toplevel = toplevel;
    wpe_view_set_toplevel(WPE_VIEW(view), WPE_TOPLEVEL(toplevel));
    wpe_toplevel_scale_changed(WPE_TOPLEVEL(toplevel), init_scale);
    wpe_toplevel_resized(WPE_TOPLEVEL(toplevel), init_w, init_h);
    if (screen)
        wpe_toplevel_screen_changed(WPE_TOPLEVEL(toplevel));
    wpe_view_resized(WPE_VIEW(view), init_w, init_h);

    if (self->wl_compositor && self->layer_shell) {
        view->wl_surface = wl_compositor_create_surface(self->wl_compositor);
        if (self->viewporter)
            view->viewport = wp_viewporter_get_viewport(self->viewporter, view->wl_surface);
        if (self->fractional_scale_mgr) {
            view->fractional_scale = wp_fractional_scale_manager_v1_get_fractional_scale(
                self->fractional_scale_mgr, view->wl_surface);
            wp_fractional_scale_v1_add_listener(view->fractional_scale, &fractional_scale_listener, view);
        }

        const char *ns = env_or("OMARCHY_AMBIENT_NAMESPACE",
                                view->is_preview ? "omarchy-ambient-selector-web" : "omarchy-ambient");
        struct wl_output *target_wl_out = screen ? screen->wl_output : NULL;
        view->layer_surface = zwlr_layer_shell_v1_get_layer_surface(
            self->layer_shell, view->wl_surface, target_wl_out,
            resolve_layer_from_env(view->is_preview), ns);

        zwlr_layer_surface_v1_add_listener(view->layer_surface, &layer_surface_listener, view);

        if (has_rect) {
            zwlr_layer_surface_v1_set_size(view->layer_surface, (uint32_t)rect.width, (uint32_t)rect.height);
            zwlr_layer_surface_v1_set_anchor(view->layer_surface,
                                             ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                                                 ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
            zwlr_layer_surface_v1_set_margin(view->layer_surface, rect.y, 0, 0, rect.x);
        } else {
            zwlr_layer_surface_v1_set_size(view->layer_surface, 0, 0);
            zwlr_layer_surface_v1_set_anchor(view->layer_surface,
                                             ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                                                 ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                                 ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                                                 ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        }
        zwlr_layer_surface_v1_set_exclusive_zone(view->layer_surface, -1);
        zwlr_layer_surface_v1_set_keyboard_interactivity(view->layer_surface, resolve_keyboard_from_env());
        om_wpe_view_update_opaque_region(view);

        /* Initial bufferless commit required by wlr-layer-shell to receive configure. */
        wl_surface_commit(view->wl_surface);
        wl_display_flush(self->wl_display);
    }

    return WPE_VIEW(view);
}

static WPEToplevel *om_wpe_display_create_toplevel(WPEDisplay *display, guint max_views) {
    return WPE_TOPLEVEL(g_object_new(OM_TYPE_WPE_TOPLEVEL,
                                     "display", display,
                                     "max-views", max_views,
                                     NULL));
}

/* ---- DRM Device Auto-Detection (Non-NVIDIA /dev/dri/renderD* + primary card) ---- */

static gboolean is_nvidia_drm_node(const char *drm_sysfs, const char *node_name) {
    if (env_nonempty("OMARCHY_AMBIENT_ALLOW_NVIDIA_DMABUF"))
        return FALSE;
    char *vendor_path = g_build_filename(drm_sysfs, node_name, "device/vendor", NULL);
    char *text = NULL;
    gboolean is_nv = FALSE;
    if (g_file_get_contents(vendor_path, &text, NULL, NULL) && text) {
        g_strstrip(text);
        if (g_ascii_strcasecmp(text, "0x10de") == 0)
            is_nv = TRUE;
    }
    g_free(text);
    g_free(vendor_path);
    return is_nv;
}

static char *find_matching_primary_card(const char *drm_sysfs, const char *render_name) {
    char *render_dev_link = g_build_filename(drm_sysfs, render_name, "device", NULL);
    char *render_dev_real = realpath(render_dev_link, NULL);
    g_free(render_dev_link);
    if (!render_dev_real)
        return NULL;

    DIR *d = opendir(drm_sysfs);
    char *primary_dev = NULL;
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (strncmp(ent->d_name, "card", 4) != 0 || !g_ascii_isdigit(ent->d_name[4]))
                continue;
            const char *p = ent->d_name + 4;
            while (*p && g_ascii_isdigit(*p))
                p++;
            if (*p != '\0')
                continue;

            char *card_dev_link = g_build_filename(drm_sysfs, ent->d_name, "device", NULL);
            char *card_dev_real = realpath(card_dev_link, NULL);
            g_free(card_dev_link);
            if (card_dev_real && strcmp(card_dev_real, render_dev_real) == 0) {
                char *cand = g_build_filename("/dev/dri", ent->d_name, NULL);
                if (access(cand, F_OK) == 0) {
                    primary_dev = cand;
                    free(card_dev_real);
                    break;
                }
                g_free(cand);
            }
            free(card_dev_real);
        }
        closedir(d);
    }
    free(render_dev_real);
    return primary_dev;
}

static WPEDRMDevice *om_wpe_display_get_drm_device(WPEDisplay *display) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(display);
    if (self->drm_probed)
        return self->drm_device;
    self->drm_probed = TRUE;

    const char *drm_sysfs = env_or("OMARCHY_AMBIENT_DRM_SYSFS", "/sys/class/drm");
    const char *explicit_dev = env_nonempty("WPE_DRM_DEVICE");
    if (explicit_dev) {
        if (access(explicit_dev, R_OK | W_OK) == 0) {
            char *base = g_path_get_basename(explicit_dev);
            char *primary = g_str_has_prefix(base, "renderD")
                                ? find_matching_primary_card(drm_sysfs, base)
                                : g_strdup(explicit_dev);
            self->drm_device = wpe_drm_device_new(primary ? primary : explicit_dev, explicit_dev);
            g_free(primary);
            g_free(base);
        }
        return self->drm_device;
    }

    if (env_nonempty("OMARCHY_AMBIENT_FORCE_SHM"))
        return NULL;

    DIR *d = opendir(drm_sysfs);
    if (!d)
        return NULL;

    GPtrArray *renders = g_ptr_array_new_with_free_func(g_free);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "renderD", 7) == 0 && g_ascii_isdigit(ent->d_name[7]))
            g_ptr_array_add(renders, g_strdup(ent->d_name));
    }
    closedir(d);
    g_ptr_array_sort(renders, (GCompareFunc)g_strcmp0);

    const char *chosen_render_name = NULL;
    /* Prefer the compositor's dmabuf feedback main_device if it is a non-NVIDIA render/card node. */
    if (self->has_main_dev_t) {
        for (guint i = 0; i < renders->len; i++) {
            const char *rname = g_ptr_array_index(renders, i);
            if (is_nvidia_drm_node(drm_sysfs, rname))
                continue;
            char *rdev = g_build_filename("/dev/dri", rname, NULL);
            char *cdev = find_matching_primary_card(drm_sysfs, rname);
            struct stat st_r, st_c;
            gboolean match = (stat(rdev, &st_r) == 0 && st_r.st_rdev == self->main_dev_t) ||
                             (cdev && stat(cdev, &st_c) == 0 && st_c.st_rdev == self->main_dev_t);
            if (match && access(rdev, R_OK | W_OK) == 0)
                chosen_render_name = rname;
            g_free(rdev);
            g_free(cdev);
            if (chosen_render_name)
                break;
        }
    }

    if (!chosen_render_name) {
        for (guint i = 0; i < renders->len; i++) {
            const char *rname = g_ptr_array_index(renders, i);
            if (is_nvidia_drm_node(drm_sysfs, rname))
                continue;
            char *rdev = g_build_filename("/dev/dri", rname, NULL);
            gboolean ok = (access(rdev, R_OK | W_OK) == 0);
            g_free(rdev);
            if (ok) {
                chosen_render_name = rname;
                break;
            }
        }
    }

    if (chosen_render_name) {
        char *render_path = g_build_filename("/dev/dri", chosen_render_name, NULL);
        char *primary_path = find_matching_primary_card(drm_sysfs, chosen_render_name);
        self->drm_device = wpe_drm_device_new(primary_path ? primary_path : render_path, render_path);
        g_free(primary_path);
        g_free(render_path);
    }

    g_ptr_array_free(renders, TRUE);
    return self->drm_device;
}

static WPEBufferFormats *om_wpe_display_get_preferred_buffer_formats(WPEDisplay *display) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(display);
    WPEDRMDevice *drm = wpe_display_get_drm_device(display);
    if (!drm || !self->dmabuf)
        return NULL;

    WPEBufferFormatsBuilder *builder = wpe_buffer_formats_builder_new(drm);

    if (self->tranches->len > 0) {
        for (guint ti = 0; ti < self->tranches->len; ti++) {
            OmDmabufTranche *t = g_ptr_array_index(self->tranches, ti);
            WPEBufferFormatUsage usage =
                (t->flags & ZWP_LINUX_DMABUF_FEEDBACK_V1_TRANCHE_FLAGS_SCANOUT)
                    ? WPE_BUFFER_FORMAT_USAGE_SCANOUT
                    : WPE_BUFFER_FORMAT_USAGE_RENDERING;
            wpe_buffer_formats_builder_append_group(builder, drm, usage);
            for (guint pi = 0; pi < t->pairs->len; pi++) {
                OmDmabufPair p = g_array_index(t->pairs, OmDmabufPair, pi);
                wpe_buffer_formats_builder_append_format(builder, p.fourcc, p.modifier);
            }
        }
    } else if (self->legacy_pairs->len > 0) {
        wpe_buffer_formats_builder_append_group(builder, drm, WPE_BUFFER_FORMAT_USAGE_RENDERING);
        for (guint pi = 0; pi < self->legacy_pairs->len; pi++) {
            OmDmabufPair p = g_array_index(self->legacy_pairs, OmDmabufPair, pi);
            wpe_buffer_formats_builder_append_format(builder, p.fourcc, p.modifier);
        }
    } else {
        wpe_buffer_formats_builder_append_group(builder, drm, WPE_BUFFER_FORMAT_USAGE_RENDERING);
        wpe_buffer_formats_builder_append_format(builder, DRM_FORMAT_ARGB8888, DRM_FORMAT_MOD_LINEAR);
        wpe_buffer_formats_builder_append_format(builder, DRM_FORMAT_XRGB8888, DRM_FORMAT_MOD_LINEAR);
    }

    /* Advertise CPU mapping formats alongside DMABuf groups. */
    wpe_buffer_formats_builder_append_group(builder, NULL, WPE_BUFFER_FORMAT_USAGE_MAPPING);
    wpe_buffer_formats_builder_append_format(builder, DRM_FORMAT_ARGB8888, DRM_FORMAT_MOD_LINEAR);
    wpe_buffer_formats_builder_append_format(builder, DRM_FORMAT_XRGB8888, DRM_FORMAT_MOD_LINEAR);

    /* Note: wpe_buffer_formats_builder_end() unrefs @builder automatically in WPE 2.54.4. */
    return wpe_buffer_formats_builder_end(builder);
}

static gboolean om_wpe_display_use_explicit_sync(WPEDisplay *display) {
    (void)display;
    return FALSE;
}

static guint om_wpe_display_get_n_screens(WPEDisplay *display) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(display);
    return self->screens ? self->screens->len : 0;
}

static WPEScreen *om_wpe_display_get_screen(WPEDisplay *display, guint index) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(display);
    if (!self->screens || index >= self->screens->len)
        return NULL;
    return WPE_SCREEN(g_ptr_array_index(self->screens, index));
}

static gboolean om_wpe_display_connect(WPEDisplay *display, GError **error) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(display);
    if (self->wl_display)
        return TRUE;

    self->wl_display = wl_display_connect(NULL);
    if (!self->wl_display) {
        g_set_error_literal(error, WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_CONNECTION_FAILED,
                            "Failed to connect to Wayland display");
        return FALSE;
    }

    self->wl_registry = wl_display_get_registry(self->wl_display);
    wl_registry_add_listener(self->wl_registry, &wl_registry_listener, self);
    /* First roundtrip: discover globals and bind wl_output, zwlr_layer_shell_v1, zwp_linux_dmabuf_v1 */
    if (wl_display_roundtrip(self->wl_display) < 0) {
        g_set_error_literal(error, WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_CONNECTION_FAILED,
                            "Wayland initial registry roundtrip failed");
        return FALSE;
    }
    /* Second roundtrip: receive wl_output names/modes/scales and dmabuf feedback tranches */
    if (wl_display_roundtrip(self->wl_display) < 0) {
        g_set_error_literal(error, WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_CONNECTION_FAILED,
                            "Wayland second roundtrip failed");
        return FALSE;
    }

    if (!self->wl_compositor || !self->wl_shm || !self->layer_shell) {
        g_set_error_literal(error, WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_NOT_SUPPORTED,
                            "Wayland compositor lacks wl_compositor, wl_shm, or zwlr_layer_shell_v1");
        return FALSE;
    }

    /* Integrate Wayland fd into GLib GMainContext via deadlock-free GSource. */
    OmWaylandSource *wsrc = (OmWaylandSource *)g_source_new(&wl_source_funcs, sizeof(OmWaylandSource));
    wsrc->wl_display = self->wl_display;
    wsrc->om_display = self;
    wsrc->pfd.fd = wl_display_get_fd(self->wl_display);
    wsrc->pfd.events = G_IO_IN | G_IO_ERR | G_IO_HUP;
    wsrc->reading = FALSE;
    g_source_add_poll(&wsrc->source, &wsrc->pfd);
    g_source_set_priority(&wsrc->source, G_PRIORITY_DEFAULT);
    g_source_set_can_recurse(&wsrc->source, TRUE);
    g_source_attach(&wsrc->source, NULL);
    self->wl_source = &wsrc->source;

    for (guint i = 0; i < self->screens->len; i++) {
        OmWpeScreen *s = g_ptr_array_index(self->screens, i);
        if (!s->announced) {
            s->announced = TRUE;
            wpe_display_screen_added(display, WPE_SCREEN(s));
        }
    }
    return TRUE;
}

static OmWpeScreen *om_wpe_display_find_screen_by_name(OmWpeDisplay *self, const char *name) {
    if (!name || !*name)
        return NULL;
    for (guint i = 0; i < self->screens->len; i++) {
        OmWpeScreen *s = g_ptr_array_index(self->screens, i);
        if (s->output_name && strcmp(s->output_name, name) == 0)
            return s;
    }
    return NULL;
}

static void om_wpe_display_dispose(GObject *object) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(object);
    if (self->wl_source) {
        OmWaylandSource *wsrc = (OmWaylandSource *)self->wl_source;
        wsrc->om_display = NULL;
        wsrc->wl_display = NULL;
        g_source_destroy(self->wl_source);
        g_source_unref(self->wl_source);
        self->wl_source = NULL;
    }
    if (self->screens) {
        for (guint i = 0; i < self->screens->len; i++) {
            OmWpeScreen *s = g_ptr_array_index(self->screens, i);
            wpe_screen_invalidate(WPE_SCREEN(s));
        }
        g_ptr_array_set_size(self->screens, 0);
    }
    if (self->wl_pointer) {
        if (wl_pointer_get_version(self->wl_pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
            wl_pointer_release(self->wl_pointer);
        else
            wl_pointer_destroy(self->wl_pointer);
        self->wl_pointer = NULL;
    }
    if (self->wl_seat) {
        if (wl_seat_get_version(self->wl_seat) >= WL_SEAT_RELEASE_SINCE_VERSION)
            wl_seat_release(self->wl_seat);
        else
            wl_seat_destroy(self->wl_seat);
        self->wl_seat = NULL;
    }
    if (self->dmabuf_feedback) {
        zwp_linux_dmabuf_feedback_v1_destroy(self->dmabuf_feedback);
        self->dmabuf_feedback = NULL;
    }
    if (self->dmabuf) {
        zwp_linux_dmabuf_v1_destroy(self->dmabuf);
        self->dmabuf = NULL;
    }
    if (self->fractional_scale_mgr) {
        wp_fractional_scale_manager_v1_destroy(self->fractional_scale_mgr);
        self->fractional_scale_mgr = NULL;
    }
    if (self->viewporter) {
        wp_viewporter_destroy(self->viewporter);
        self->viewporter = NULL;
    }
    if (self->layer_shell) {
        if (zwlr_layer_shell_v1_get_version(self->layer_shell) >= ZWLR_LAYER_SHELL_V1_DESTROY_SINCE_VERSION)
            zwlr_layer_shell_v1_destroy(self->layer_shell);
        self->layer_shell = NULL;
    }
    if (self->wl_shm) {
        wl_shm_destroy(self->wl_shm);
        self->wl_shm = NULL;
    }
    if (self->wl_compositor) {
        wl_compositor_destroy(self->wl_compositor);
        self->wl_compositor = NULL;
    }
    if (self->wl_registry) {
        wl_registry_destroy(self->wl_registry);
        self->wl_registry = NULL;
    }
    if (self->wl_display) {
        wl_display_disconnect(self->wl_display);
        self->wl_display = NULL;
    }
    G_OBJECT_CLASS(om_wpe_display_parent_class)->dispose(object);
}

static void om_wpe_display_finalize(GObject *object) {
    OmWpeDisplay *self = OM_WPE_DISPLAY(object);
    if (self->feedback_table && self->feedback_table != MAP_FAILED) {
        munmap(self->feedback_table, self->feedback_table_len);
        self->feedback_table = NULL;
    }
    if (self->current_tranche_pairs)
        g_array_free(self->current_tranche_pairs, TRUE);
    if (self->tranches)
        g_ptr_array_free(self->tranches, TRUE);
    if (self->legacy_pairs)
        g_array_free(self->legacy_pairs, TRUE);
    if (self->screens)
        g_ptr_array_free(self->screens, TRUE);
    if (self->views)
        g_ptr_array_free(self->views, TRUE);
    if (self->drm_device) {
        wpe_drm_device_unref(self->drm_device);
        self->drm_device = NULL;
    }
    G_OBJECT_CLASS(om_wpe_display_parent_class)->finalize(object);
}

static void om_wpe_display_init(OmWpeDisplay *self) {
    self->screens = g_ptr_array_new_with_free_func(g_object_unref);
    self->views = g_ptr_array_new();
    self->tranches = g_ptr_array_new_with_free_func(dmabuf_tranche_free);
    self->legacy_pairs = g_array_new(FALSE, FALSE, sizeof(OmDmabufPair));
    /* OmWpeDisplay::create_view already creates and attaches our per-monitor
     * OmWpeToplevel with screen, scale, and layer state; prevent wpe_view_new()
     * from immediately overwriting it with a blank default toplevel. */
    WPESettings *settings = wpe_display_get_settings(WPE_DISPLAY(self));
    if (settings) {
        wpe_settings_set_boolean(settings,
                                 WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL,
                                 FALSE, WPE_SETTINGS_SOURCE_PLATFORM, NULL);
    }
}

static void om_wpe_display_class_init(OmWpeDisplayClass *klass) {
    GObjectClass *gobject_class = G_OBJECT_CLASS(klass);
    WPEDisplayClass *display_class = WPE_DISPLAY_CLASS(klass);
    gobject_class->dispose = om_wpe_display_dispose;
    gobject_class->finalize = om_wpe_display_finalize;
    display_class->connect = om_wpe_display_connect;
    display_class->create_view = om_wpe_display_create_view;
    display_class->create_toplevel = om_wpe_display_create_toplevel;
    display_class->get_drm_device = om_wpe_display_get_drm_device;
    display_class->get_preferred_buffer_formats = om_wpe_display_get_preferred_buffer_formats;
    display_class->use_explicit_sync = om_wpe_display_use_explicit_sync;
    display_class->get_n_screens = om_wpe_display_get_n_screens;
    display_class->get_screen = om_wpe_display_get_screen;
}

/* =========================================================================
 * OmApp: Full 1:1 Host Logic, Multi-Monitor related-view, Inotify & Hyprland
 * ========================================================================= */

struct OmMonitorSlot {
    OmApp *app;
    char *output_name;
    double refresh_hz;
    OmWpeScreen *screen;
    WebKitUserContentManager *ucm;
    WebKitWebView *web_view;
    OmWpeView *wpe_view;

    gboolean ready;
    gboolean cursor_over_window;
    gboolean occluded;
    double visible_pct;
    int active_pixel_budget;
    guint budget_down_timer;
    guint occluded_hide_timer;
    double occluded_due_sec;
};

struct OmApp {
    GMainLoop *loop;
    int exit_status;
    int errors_shown;

    gboolean is_preview;
    int preview_skew;
    gboolean has_poster_cli;
    char *poster_cli_path;
    double poster_cli_after;

    char *source;
    char *source_root_real;
    char *web_assets_real;
    char *runtime_js_code;
    char *placement;
    char *output_spec;
    char *battery_mode;
    gboolean energy_saver;
    gboolean has_remote_url;
    char *remote_url;

    GHashTable *settings; /* lowercased key -> value */
    char *settings_json;

    int fixed_fps;
    int rest_fps;
    char *resolution_setting;
    OmResolution resolution;

    int total_ram_mb;
    OmRamProfile ram_profile;
    gboolean has_wasm;

    /* Learned JSON state */
    char *learned_path;
    gboolean has_learned_level;
    int learned_level;
    gboolean has_learned_fps;
    int learned_fps;
    gboolean learned_dirty;
    int written_level;
    gboolean has_written_level;
    int written_fps;
    gboolean has_written_fps;
    guint learned_timer_id;

    /* Paths watched via inotify */
    char *counter_path;
    char *posters_dir;
    char *theme_state_dir;
    char *theme_colors_path;
    char *theme_json;
    char *theme_bg_hex;
    int inotify_fd;
    guint inotify_watch_src;
    int wd_counter_dir;
    int wd_state_dir;
    int wd_theme_dir;

    /* Power & battery state */
    gboolean watch_battery;
    gboolean on_battery;
    gboolean power_saver;
    char *platform_profile_path;
    gboolean sysfs_platform_profile;
    GFileMonitor *profile_monitor;
    GDBusProxy *power_profiles_proxy;
    GDBusProxy *upower_proxy;
    guint battery_poll_timer;

    /* Auto-FPS & CPU/GPU Governor */
    int auto_fps;
    OmGpuMeter gpu_meter;
    OmProcCpuMeter cpu_meter;
    guint governor_timer;
    int governor_clean_ticks;
    int governor_gpu_over_ticks;
    double rest_since;
    gboolean has_rest_since;

    /* Reclaim timers */
    guint ready_reclaim_timer;

    /* Hyprland ambient socket integration */
    int hypr_sock_fd;
    guint hypr_watch_src;
    GByteArray *hypr_buf;
    guint hypr_debounce_timer;
    gboolean hypr_query_inflight;
    gboolean hypr_query_pending;

    /* WPE & WebKit objects */
    OmWpeDisplay *display;
    WebKitNetworkSession *network_session;
    WebKitWebContext *web_context;
    WebKitSettings *web_settings;
    GPtrArray *slots; /* OmMonitorSlot* */

    guint preview_stdin_src;
    guint preview_poster_timer;
    guint cli_poster_timer;
};

/* ---- Power & Battery helpers ---- */

static gboolean sysfs_has_charger(void) {
    const char *ps_root = env_or("OMARCHY_AMBIENT_POWER_SUPPLIES", "/sys/class/power_supply");
    DIR *d = opendir(ps_root);
    if (!d)
        return FALSE;
    gboolean found = FALSE;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.')
            continue;
        char *tpath = g_build_filename(ps_root, ent->d_name, "type", NULL);
        char *text = NULL;
        if (g_file_get_contents(tpath, &text, NULL, NULL) && text) {
            g_strstrip(text);
            if (strcmp(text, "Mains") == 0)
                found = TRUE;
        }
        g_free(text);
        g_free(tpath);
        if (found)
            break;
    }
    closedir(d);
    return found;
}

static gboolean sysfs_on_battery(void) {
    const char *ps_root = env_or("OMARCHY_AMBIENT_POWER_SUPPLIES", "/sys/class/power_supply");
    DIR *d = opendir(ps_root);
    if (!d)
        return FALSE;
    gboolean mains_seen = FALSE;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.')
            continue;
        char *tpath = g_build_filename(ps_root, ent->d_name, "type", NULL);
        char *text = NULL;
        gboolean is_mains = FALSE;
        if (g_file_get_contents(tpath, &text, NULL, NULL) && text) {
            g_strstrip(text);
            is_mains = (strcmp(text, "Mains") == 0);
        }
        g_free(text);
        g_free(tpath);
        if (!is_mains)
            continue;
        mains_seen = TRUE;

        char *opath = g_build_filename(ps_root, ent->d_name, "online", NULL);
        char *otext = NULL;
        gboolean online = FALSE;
        if (g_file_get_contents(opath, &otext, NULL, NULL) && otext) {
            g_strstrip(otext);
            online = (strcmp(otext, "1") == 0);
        }
        g_free(otext);
        g_free(opath);
        if (online) {
            closedir(d);
            return FALSE;
        }
    }
    closedir(d);
    return mains_seen;
}

static char *resolve_platform_profile_path(void) {
    const char *override = getenv("OMARCHY_AMBIENT_PLATFORM_PROFILE");
    if (override != NULL)
        return *override ? g_strdup(override) : NULL;
    const char *ps_override = env_nonempty("OMARCHY_AMBIENT_POWER_SUPPLIES");
    if (ps_override)
        return g_build_filename(ps_override, "platform_profile", NULL);
    return g_strdup("/sys/firmware/acpi/platform_profile");
}

static gboolean read_platform_profile_saver(const char *path, gboolean *out_saver) {
    if (!path)
        return FALSE;
    char *text = NULL;
    if (!g_file_get_contents(path, &text, NULL, NULL) || !text)
        return FALSE;
    g_strstrip(text);
    if (!*text) {
        g_free(text);
        return FALSE;
    }
    *out_saver = (g_ascii_strcasecmp(text, "low-power") == 0 ||
                  g_ascii_strcasecmp(text, "power-saver") == 0);
    g_free(text);
    return TRUE;
}

/* ---- Learned JSON read/write (minimal dependency-free JSON object parser) ---- */

static gboolean json_extract_string_field(const char *json, const char *key, char **out_val) {
    char *pat = g_strdup_printf("\"%s\"", key);
    const char *p = strstr(json, pat);
    g_free(pat);
    if (!p)
        return FALSE;
    p = strchr(p + strlen(key) + 2, ':');
    if (!p)
        return FALSE;
    p++;
    while (*p && g_ascii_isspace(*p))
        p++;
    if (*p != '"')
        return FALSE;
    p++;
    GString *s = g_string_new(NULL);
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
            case 'n': g_string_append_c(s, '\n'); break;
            case 'r': g_string_append_c(s, '\r'); break;
            case 't': g_string_append_c(s, '\t'); break;
            default: g_string_append_c(s, *p); break;
            }
        } else {
            g_string_append_c(s, *p);
        }
        p++;
    }
    if (*p != '"') {
        g_string_free(s, TRUE);
        return FALSE;
    }
    *out_val = g_string_free(s, FALSE);
    return TRUE;
}

static gboolean json_extract_int_field(const char *json, const char *key, int *out_val) {
    char *pat = g_strdup_printf("\"%s\"", key);
    const char *p = strstr(json, pat);
    g_free(pat);
    if (!p)
        return FALSE;
    p = strchr(p + strlen(key) + 2, ':');
    if (!p)
        return FALSE;
    p++;
    while (*p && g_ascii_isspace(*p))
        p++;
    if (*p != '-' && !g_ascii_isdigit(*p))
        return FALSE;
    char *end = NULL;
    double dv = g_ascii_strtod(p, &end);
    if (end == p || !isfinite(dv))
        return FALSE;
    *out_val = (int)dv;
    return TRUE;
}

static gboolean json_extract_bool_field(const char *json, const char *key, gboolean *out_val) {
    char *pat = g_strdup_printf("\"%s\"", key);
    const char *p = strstr(json, pat);
    g_free(pat);
    if (!p)
        return FALSE;
    p = strchr(p + strlen(key) + 2, ':');
    if (!p)
        return FALSE;
    p++;
    while (*p && g_ascii_isspace(*p))
        p++;
    if (strncmp(p, "true", 4) == 0) {
        *out_val = TRUE;
        return TRUE;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out_val = FALSE;
        return TRUE;
    }
    return FALSE;
}

static void om_app_load_learned(OmApp *app) {
    char *text = NULL;
    if (!g_file_get_contents(app->learned_path, &text, NULL, NULL) || !text)
        return;
    char *res = NULL;
    if (json_extract_string_field(text, "resolution", &res) &&
        strcmp(res, app->resolution_setting) == 0) {
        int lvl = 0, fps = 0;
        if (json_extract_int_field(text, "level", &lvl)) {
            app->has_learned_level = TRUE;
            app->learned_level = lvl;
            app->has_written_level = TRUE;
            app->written_level = lvl;
        }
        if (json_extract_int_field(text, "fps", &fps) && fps > 0) {
            app->has_learned_fps = TRUE;
            app->learned_fps = fps;
            app->has_written_fps = TRUE;
            app->written_fps = fps;
        }
    }
    g_free(res);
    g_free(text);
}

static void om_app_flush_learned(OmApp *app) {
    if (app->learned_timer_id) {
        g_source_remove(app->learned_timer_id);
        app->learned_timer_id = 0;
    }
    if (!app->learned_dirty || app->is_preview) {
        app->learned_dirty = FALSE;
        return;
    }
    if (app->has_learned_level == app->has_written_level &&
        (!app->has_learned_level || app->learned_level == app->written_level) &&
        app->has_learned_fps == app->has_written_fps &&
        (!app->has_learned_fps || app->learned_fps == app->written_fps)) {
        app->learned_dirty = FALSE;
        return;
    }

    GString *json = g_string_new("{\"resolution\":");
    json_append_escaped(json, app->resolution_setting);
    if (app->has_learned_level)
        g_string_append_printf(json, ",\"level\":%d", app->learned_level);
    if (app->has_learned_fps)
        g_string_append_printf(json, ",\"fps\":%d", app->learned_fps);
    g_string_append_c(json, '}');

    GError *err = NULL;
    if (atomic_write_bytes(app->learned_path, (const uint8_t *)json->str, json->len, &err)) {
        app->has_written_level = app->has_learned_level;
        app->written_level = app->learned_level;
        app->has_written_fps = app->has_learned_fps;
        app->written_fps = app->learned_fps;
        app->learned_dirty = FALSE;
    } else {
        fprintf(stderr, "could not keep what %s learned: %s\n",
                app->source, err ? err->message : "write error");
        g_clear_error(&err);
    }
    g_string_free(json, TRUE);
}

static gboolean on_learned_debounce_timer(gpointer data) {
    OmApp *app = data;
    app->learned_timer_id = 0;
    om_app_flush_learned(app);
    return G_SOURCE_REMOVE;
}

/* ---- Effective FPS, Pixel Budget & runtime.js Config Generation ---- */

static int om_slot_effective_fps(OmApp *app, OmMonitorSlot *slot) {
    int cap = app->fixed_fps;
    if (!cap && !app->is_preview)
        cap = app->auto_fps;

    if (app->energy_saver) {
        if (app->on_battery)
            cap = cap ? MIN(cap, BATTERY_FPS) : BATTERY_FPS;
        if (app->power_saver) {
            int ps_rate = app->on_battery ? POWER_SAVER_BATTERY_FPS : POWER_SAVER_FPS;
            cap = cap ? MIN(cap, ps_rate) : ps_rate;
        }
        if (slot && slot->cursor_over_window && app->rest_fps > 0) {
            int r_rate = app->on_battery ? MIN(app->rest_fps, REST_BATTERY_FPS) : app->rest_fps;
            cap = cap ? MIN(cap, r_rate) : r_rate;
        }
    }
    return cap;
}

static int om_slot_target_pixel_budget(OmApp *app, OmMonitorSlot *slot) {
    if (!app->energy_saver)
        return MIN(PIXEL_BUDGET_HIGH, app->ram_profile.pixel_budget_ac);

    double vis = slot ? slot->visible_pct : 100.0;
    int budget = (vis > 50.0) ? PIXEL_BUDGET_HIGH : (vis > 20.0) ? PIXEL_BUDGET_MID : PIXEL_BUDGET_LOW;
    budget = MIN(budget, app->ram_profile.pixel_budget_ac);
    if (app->on_battery || app->power_saver)
        budget = MIN(budget, PIXEL_BUDGET_MID);
    if (!app->fixed_fps && !app->is_preview && app->auto_fps <= GOVERNOR_LOW_BUDGET_FPS)
        budget = MIN(budget, PIXEL_BUDGET_LOW);
    return budget;
}

static void om_slot_eval_host_msg(OmMonitorSlot *slot, const char *json_payload) {
    if (!slot || !slot->web_view || !json_payload)
        return;
    char *js = g_strdup_printf("window.__ambientHost && __ambientHost(%s)", json_payload);
    webkit_web_view_evaluate_javascript(slot->web_view, js, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(js);
}

static gboolean on_slot_budget_down_timer(gpointer data) {
    OmMonitorSlot *slot = data;
    slot->budget_down_timer = 0;
    int target = om_slot_target_pixel_budget(slot->app, slot);
    if (target < slot->active_pixel_budget) {
        slot->active_pixel_budget = target;
        char msg[64];
        snprintf(msg, sizeof(msg), "{\"pixelBudget\":%d}", target);
        om_slot_eval_host_msg(slot, msg);
    }
    return G_SOURCE_REMOVE;
}

static gboolean om_slot_sync_pixel_budget(OmMonitorSlot *slot, gboolean immediate_down) {
    int target = om_slot_target_pixel_budget(slot->app, slot);
    if (target > slot->active_pixel_budget || (immediate_down && target < slot->active_pixel_budget)) {
        if (slot->budget_down_timer) {
            g_source_remove(slot->budget_down_timer);
            slot->budget_down_timer = 0;
        }
        slot->active_pixel_budget = target;
        return TRUE;
    }
    if (target == slot->active_pixel_budget) {
        if (slot->budget_down_timer) {
            g_source_remove(slot->budget_down_timer);
            slot->budget_down_timer = 0;
        }
        return FALSE;
    }
    if (!slot->budget_down_timer)
        slot->budget_down_timer = g_timeout_add(PIXEL_BUDGET_DOWN_HYSTERESIS_MS, on_slot_budget_down_timer, slot);
    return FALSE;
}

static char *om_app_build_config_json(OmApp *app, OmMonitorSlot *slot) {
    gboolean idle_rest = !app->is_preview && strcmp(app->placement, "background") == 0 && app->rest_fps > 0;
    int eff_fps = om_slot_effective_fps(app, slot);
    gboolean resting = (slot && slot->cursor_over_window && app->energy_saver);
    gboolean paused = (slot && slot->occluded);
    int budget = slot ? slot->active_pixel_budget : om_slot_target_pixel_budget(app, NULL);
    gboolean counter_on = !app->is_preview && g_file_test(app->counter_path, G_FILE_TEST_EXISTS);
    double refresh = (slot && slot->refresh_hz > 0.0)
                         ? slot->refresh_hz
                         : parse_refresh_value(getenv("OMARCHY_AMBIENT_REFRESH"));
    const char *out_name = (slot && slot->output_name) ? slot->output_name : app->output_spec;

    GString *s = g_string_sized_new(1024);
    g_string_append(s, "{\"source\":");
    json_append_escaped(s, app->source);
    g_string_append(s, ",\"placement\":");
    json_append_escaped(s, app->placement);
    g_string_append(s, ",\"output\":");
    json_append_escaped(s, out_name ? out_name : "");
    g_string_append_printf(s, ",\"settings\":%s", app->settings_json);
    g_string_append_printf(s, ",\"theme\":%s", app->theme_json);
    g_string_append_printf(s, ",\"fps\":%d", eff_fps);
    g_string_append_printf(s, ",\"resting\":%s", resting ? "true" : "false");
    g_string_append_printf(s, ",\"paused\":%s", paused ? "true" : "false");
    g_string_append_printf(s, ",\"restFps\":%d", idle_rest ? app->rest_fps : 0);
    g_string_append_printf(s, ",\"restBatteryFps\":%d",
                           idle_rest ? MIN(app->rest_fps, REST_BATTERY_FPS) : 0);
    g_string_append_printf(s, ",\"onBattery\":%s",
                           (app->energy_saver && app->on_battery) ? "true" : "false");
    g_string_append_printf(s, ",\"powerSaver\":%s",
                           (app->energy_saver && app->power_saver) ? "true" : "false");
    g_string_append_printf(s, ",\"pixelBudget\":%d", budget);
    g_string_append(s, ",\"batteryMode\":");
    json_append_escaped(s, app->battery_mode);
    g_string_append_printf(s, ",\"resolution\":{\"auto\":%s,\"steps\":%d}",
                           app->resolution.is_auto ? "true" : "false", app->resolution.steps);
    g_string_append_printf(s, ",\"learnedLevel\":%d",
                           app->has_learned_level ? app->learned_level : 0);
    g_string_append_printf(s, ",\"counter\":%s", counter_on ? "true" : "false");

    char rbuf[32];
    g_ascii_dtostr(rbuf, sizeof(rbuf), refresh);
    g_string_append_printf(s, ",\"refresh\":%s}", rbuf);
    return g_string_free(s, FALSE);
}

static void om_slot_refresh_user_scripts(OmApp *app, OmMonitorSlot *slot) {
    if (!slot || !slot->ucm)
        return;
    webkit_user_content_manager_remove_all_scripts(slot->ucm);
    webkit_user_content_manager_remove_all_style_sheets(slot->ucm);

    char *cfg_json = om_app_build_config_json(app, slot);
    char *startup_src = g_strdup_printf("const config = %s;\n%s",
                                        cfg_json,
                                        app->runtime_js_code ? app->runtime_js_code : "");
    g_free(cfg_json);

    WebKitUserScript *startup = webkit_user_script_new(
        startup_src,
        WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        NULL, NULL);
    webkit_user_content_manager_add_script(slot->ucm, startup);
    webkit_user_script_unref(startup);
    g_free(startup_src);

    char *css_src = format_user_stylesheet(app->is_preview, app->preview_skew);
    WebKitUserStyleSheet *sheet = webkit_user_style_sheet_new(
        css_src,
        WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
        WEBKIT_USER_STYLE_LEVEL_USER,
        NULL, NULL);
    webkit_user_content_manager_add_style_sheet(slot->ucm, sheet);
    webkit_user_style_sheet_unref(sheet);
    g_free(css_src);

    if (app->is_preview) {
        const char *end_js =
            "{ const root = document.documentElement, color = getComputedStyle(root).backgroundColor;"
            "root.style.setProperty('background', 'linear-gradient(transparent, transparent)', 'important');"
            "root.style.setProperty('box-shadow', `inset 0 0 0 100vmax ${color}`, 'important'); }";
        WebKitUserScript *end_script = webkit_user_script_new(
            end_js,
            WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END,
            NULL, NULL);
        webkit_user_content_manager_add_script(slot->ucm, end_script);
        webkit_user_script_unref(end_script);
    }
}

static void om_slot_sync_full_state(OmApp *app, OmMonitorSlot *slot) {
    gboolean counter_on = !app->is_preview && g_file_test(app->counter_path, G_FILE_TEST_EXISTS);
    char *msg = g_strdup_printf(
        "{\"fps\":%d,\"resting\":%s,\"paused\":%s,\"onBattery\":%s,\"powerSaver\":%s,\"pixelBudget\":%d,\"counter\":%s}",
        om_slot_effective_fps(app, slot),
        (slot->cursor_over_window && app->energy_saver) ? "true" : "false",
        slot->occluded ? "true" : "false",
        app->on_battery ? "true" : "false",
        app->power_saver ? "true" : "false",
        slot->active_pixel_budget,
        counter_on ? "true" : "false");
    om_slot_eval_host_msg(slot, msg);
    g_free(msg);
}

/* ---- Auto-FPS Governor ---- */

static int om_app_allowed_governor_levels(OmApp *app, int out_levels[N_GOVERNOR_LEVELS]) {
    int top = app->ram_profile.auto_ac_fps;
    double refresh = parse_refresh_value(getenv("OMARCHY_AMBIENT_REFRESH"));
    if (refresh <= 0.0 && app->slots && app->slots->len > 0) {
        double max_r = 0.0;
        for (guint i = 0; i < app->slots->len; i++) {
            OmMonitorSlot *s = g_ptr_array_index(app->slots, i);
            if (s->refresh_hz > max_r)
                max_r = s->refresh_hz;
        }
        refresh = max_r;
    }
    if (refresh > 0.0) {
        int best = GOVERNOR_LEVELS[0];
        for (int i = 0; i < N_GOVERNOR_LEVELS; i++) {
            if ((double)GOVERNOR_LEVELS[i] <= refresh * 1.02)
                best = GOVERNOR_LEVELS[i];
        }
        top = MIN(top, best);
    }
    int n = 0;
    for (int i = 0; i < N_GOVERNOR_LEVELS; i++) {
        if (GOVERNOR_LEVELS[i] <= top)
            out_levels[n++] = GOVERNOR_LEVELS[i];
    }
    if (n == 0)
        out_levels[n++] = MIN(GOVERNOR_LEVELS[0], top);
    return n;
}

static int om_app_initial_auto_fps(OmApp *app) {
    int levels[N_GOVERNOR_LEVELS];
    int n = om_app_allowed_governor_levels(app, levels);
    if (app->has_learned_fps && app->learned_fps > 0) {
        int pick = levels[0];
        for (int i = 0; i < n; i++) {
            if (levels[i] <= app->learned_fps)
                pick = levels[i];
        }
        return pick;
    }
    return levels[n - 1];
}

static gboolean om_app_all_occluded(OmApp *app) {
    if (!app->slots || app->slots->len == 0)
        return FALSE;
    for (guint i = 0; i < app->slots->len; i++) {
        OmMonitorSlot *s = g_ptr_array_index(app->slots, i);
        if (!s->occluded)
            return FALSE;
    }
    return TRUE;
}

static gboolean om_app_all_resting(OmApp *app) {
    if (!app->energy_saver || !app->slots || app->slots->len == 0)
        return FALSE;
    for (guint i = 0; i < app->slots->len; i++) {
        OmMonitorSlot *s = g_ptr_array_index(app->slots, i);
        if (!s->cursor_over_window)
            return FALSE;
    }
    return TRUE;
}

static gboolean om_app_governor_wanted(OmApp *app) {
    return !app->fixed_fps && !app->is_preview && !om_app_all_occluded(app) && !om_app_all_resting(app);
}

static gboolean on_governor_tick(gpointer data) {
    OmApp *app = data;
    if (!om_app_governor_wanted(app)) {
        app->governor_timer = 0;
        app->governor_clean_ticks = 0;
        app->governor_gpu_over_ticks = 0;
        return G_SOURCE_REMOVE;
    }
    double now = monotonic_sec();
    double gpu_busy = 0.0, cpu_busy = 0.0;
    gboolean has_gpu = gpu_meter_sample(&app->gpu_meter, now, &gpu_busy);
    gboolean has_cpu = cpu_meter_sample(&app->cpu_meter, now, &cpu_busy);

    if (app->energy_saver && (app->on_battery || app->power_saver)) {
        app->governor_clean_ticks = 0;
        app->governor_gpu_over_ticks = 0;
        return G_SOURCE_CONTINUE;
    }

    gboolean over_gpu = has_gpu && gpu_busy > GOVERNOR_GPU_BUDGET;
    gboolean over_cpu = has_cpu && cpu_busy > GOVERNOR_CPU_BUDGET;
    int levels[N_GOVERNOR_LEVELS];
    int n_levels = om_app_allowed_governor_levels(app, levels);

    if (over_gpu || over_cpu) {
        app->governor_clean_ticks = 0;
        app->governor_gpu_over_ticks = over_gpu ? (app->governor_gpu_over_ticks + 1) : 0;
        int next_fps = levels[0];
        for (int i = 0; i < n_levels; i++) {
            if (levels[i] < app->auto_fps)
                next_fps = levels[i];
        }
        if (next_fps < app->auto_fps) {
            app->auto_fps = next_fps;
            gboolean should_persist = over_cpu ||
                                      (over_gpu && ((has_cpu && cpu_busy >= 8.0) || app->governor_gpu_over_ticks >= 2));
            if (!app->is_preview && should_persist && (!app->has_learned_fps || app->learned_fps != next_fps)) {
                app->has_learned_fps = TRUE;
                app->learned_fps = next_fps;
                app->learned_dirty = TRUE;
                om_app_flush_learned(app);
            }
            for (guint i = 0; i < app->slots->len; i++) {
                OmMonitorSlot *s = g_ptr_array_index(app->slots, i);
                om_slot_sync_pixel_budget(s, TRUE);
                char msg[96];
                snprintf(msg, sizeof(msg), "{\"fps\":%d,\"pixelBudget\":%d}",
                         om_slot_effective_fps(app, s), s->active_pixel_budget);
                om_slot_eval_host_msg(s, msg);
            }
        }
    } else {
        app->governor_gpu_over_ticks = 0;
        gboolean under_gpu = !has_gpu || gpu_busy <= GOVERNOR_GPU_BUDGET * 0.55;
        gboolean under_cpu = !has_cpu || cpu_busy <= GOVERNOR_CPU_BUDGET * 0.55;
        if ((has_gpu || has_cpu) && under_gpu && under_cpu && app->auto_fps < levels[n_levels - 1]) {
            app->governor_clean_ticks++;
            if (app->governor_clean_ticks >= 3) {
                app->governor_clean_ticks = 0;
                int next_fps = app->auto_fps;
                for (int i = 0; i < n_levels; i++) {
                    if (levels[i] > app->auto_fps) {
                        next_fps = levels[i];
                        break;
                    }
                }
                if (next_fps > app->auto_fps) {
                    app->auto_fps = next_fps;
                    if (!app->is_preview && app->has_learned_fps && app->learned_fps < app->auto_fps) {
                        app->learned_fps = app->auto_fps;
                        app->learned_dirty = TRUE;
                        om_app_flush_learned(app);
                    }
                    for (guint i = 0; i < app->slots->len; i++) {
                        OmMonitorSlot *s = g_ptr_array_index(app->slots, i);
                        om_slot_sync_pixel_budget(s, FALSE);
                        char msg[96];
                        snprintf(msg, sizeof(msg), "{\"fps\":%d,\"pixelBudget\":%d}",
                                 om_slot_effective_fps(app, s), s->active_pixel_budget);
                        om_slot_eval_host_msg(s, msg);
                    }
                }
            }
        } else {
            app->governor_clean_ticks = 0;
        }
    }
    return G_SOURCE_CONTINUE;
}

static void om_app_sync_governor(OmApp *app) {
    double now = monotonic_sec();
    if (!om_app_governor_wanted(app)) {
        if (app->governor_timer) {
            g_source_remove(app->governor_timer);
            app->governor_timer = 0;
        }
        if (!app->fixed_fps && !app->is_preview && om_app_all_resting(app) && !om_app_all_occluded(app)) {
            if (!app->has_rest_since) {
                app->has_rest_since = TRUE;
                app->rest_since = now;
                gpu_meter_prime(&app->gpu_meter, now);
            }
        } else {
            app->has_rest_since = FALSE;
        }
        return;
    }
    if (app->has_rest_since) {
        gpu_meter_calibrate_from_rest(&app->gpu_meter, now);
        app->has_rest_since = FALSE;
    }
    if (!app->governor_timer) {
        gpu_meter_prime(&app->gpu_meter, now);
        cpu_meter_prime(&app->cpu_meter, now);
        app->governor_timer = g_timeout_add_seconds(GOVERNOR_INTERVAL_SECONDS, on_governor_tick, app);
    }
}

/* ---- Hyprland ambient occlusion & resting socket integration ---- */

static char *om_app_hypr_socket_path(const char *sock_name) {
    const char *sig = env_nonempty("HYPRLAND_INSTANCE_SIGNATURE");
    if (!sig)
        return NULL;
    char fallback_run[64];
    snprintf(fallback_run, sizeof(fallback_run), "/run/user/%u", (unsigned)getuid());
    const char *run_dir = env_or("XDG_RUNTIME_DIR", fallback_run);
    return g_build_filename(run_dir, "hypr", sig, sock_name, NULL);
}

static gboolean on_hypr_socket2_event(gint fd, GIOCondition cond, gpointer data);

static gboolean om_app_occluded_reclaim_allowed(const OmApp *app) {
    if (!app || app->is_preview || app->has_poster_cli)
        return FALSE;
    const char *pause_mode = env_nonempty("OMARCHY_AMBIENT_PAUSE");
    if (pause_mode && g_ascii_strcasecmp(pause_mode, "none") == 0)
        return FALSE;
    char fallback_run[64];
    snprintf(fallback_run, sizeof(fallback_run), "/run/user/%u", (unsigned)getuid());
    const char *run_dir = env_or("XDG_RUNTIME_DIR", fallback_run);
    char *aa_path = g_build_filename(run_dir, "omarchy-ambient", "always-animate", NULL);
    gboolean aa = (access(aa_path, F_OK) == 0);
    g_free(aa_path);
    return !aa;
}

static gboolean on_slot_occluded_hide_timeout(gpointer data) {
    OmMonitorSlot *slot = data;
    OmApp *app = slot->app;
    slot->occluded_hide_timer = 0;

    /* Drain any queued Hyprland socket2 events (e.g. ambient>><out>,visible
     * buffered before SIGCONT) so we never hide/reclaim on a visible desktop. */
    if (app && app->hypr_sock_fd >= 0) {
        on_hypr_socket2_event(app->hypr_sock_fd, G_IO_IN, app);
    }
    if (!slot->occluded || !app || app->is_preview || !slot->wpe_view)
        return G_SOURCE_REMOVE;

    /* If the timer fired late (process was frozen across SIGSTOP/SIGCONT or
     * system suspend), re-arm for a fresh delay instead of acting on stale time. */
    double now = monotonic_sec();
    if (slot->occluded_due_sec > 0.0 && now - slot->occluded_due_sec > 0.5) {
        slot->occluded_due_sec = now + (double)OCCLUDED_HIDE_DELAY_MS / 1000.0;
        slot->occluded_hide_timer = g_timeout_add(OCCLUDED_HIDE_DELAY_MS,
                                                  on_slot_occluded_hide_timeout, slot);
        return G_SOURCE_REMOVE;
    }

    om_wpe_view_set_occluded_hidden(slot->wpe_view, TRUE);
    trim_process_memory();
    if (om_app_all_occluded(app) && om_app_occluded_reclaim_allowed(app))
        schedule_cgroup_reclaim(0.60);
    return G_SOURCE_REMOVE;
}

static void om_slot_apply_ambient_state(OmMonitorSlot *slot,
                                        gboolean cursor_over_window,
                                        gboolean occluded,
                                        double visible_pct) {
    OmApp *app = slot->app;
    GString *updates = g_string_new("{");
    gboolean has_upd = FALSE;
    gboolean state_changed = FALSE;

    if (cursor_over_window != slot->cursor_over_window) {
        slot->cursor_over_window = cursor_over_window;
        g_string_append_printf(updates, "\"resting\":%s,\"fps\":%d",
                               (slot->cursor_over_window && app->energy_saver) ? "true" : "false",
                               om_slot_effective_fps(app, slot));
        has_upd = TRUE;
        state_changed = TRUE;
    }
    if (occluded != slot->occluded) {
        slot->occluded = occluded;
        if (has_upd)
            g_string_append_c(updates, ',');
        g_string_append_printf(updates, "\"paused\":%s", occluded ? "true" : "false");
        has_upd = TRUE;
        state_changed = TRUE;

        if (!app->is_preview) {
            if (occluded) {
                trim_process_memory();
                if (!slot->occluded_hide_timer) {
                    slot->occluded_due_sec = monotonic_sec() + (double)OCCLUDED_HIDE_DELAY_MS / 1000.0;
                    slot->occluded_hide_timer = g_timeout_add(OCCLUDED_HIDE_DELAY_MS,
                                                              on_slot_occluded_hide_timeout, slot);
                }
            } else {
                slot->occluded_due_sec = 0.0;
                if (slot->occluded_hide_timer) {
                    g_source_remove(slot->occluded_hide_timer);
                    slot->occluded_hide_timer = 0;
                }
                if (slot->wpe_view)
                    om_wpe_view_set_occluded_hidden(slot->wpe_view, FALSE);
            }
        }
    }
    if (fabs(visible_pct - slot->visible_pct) > 1e-3) {
        slot->visible_pct = visible_pct;
        if (om_slot_sync_pixel_budget(slot, FALSE)) {
            if (has_upd)
                g_string_append_c(updates, ',');
            g_string_append_printf(updates, "\"pixelBudget\":%d", slot->active_pixel_budget);
            has_upd = TRUE;
        }
    }
    g_string_append_c(updates, '}');

    if (state_changed)
        om_app_sync_governor(app);
    if (has_upd)
        om_slot_eval_host_msg(slot, updates->str);
    g_string_free(updates, TRUE);
}

static char *query_hypr_ambient_socket(void) {
    char *sock_path = om_app_hypr_socket_path(".socket.sock");
    if (!sock_path)
        return NULL;
    struct stat st;
    if (stat(sock_path, &st) != 0 || !S_ISSOCK(st.st_mode)) {
        g_free(sock_path);
        return NULL;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        g_free(sock_path);
        return NULL;
    }
    struct timeval tv = {.tv_sec = 0, .tv_usec = 250000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(sock_path) >= sizeof(addr.sun_path)) {
        close(fd);
        g_free(sock_path);
        return NULL;
    }
    memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);
    g_free(sock_path);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return NULL;
    }
    const char req[] = "j/ambient";
    if (send(fd, req, sizeof(req) - 1, MSG_NOSIGNAL) != (ssize_t)(sizeof(req) - 1)) {
        close(fd);
        return NULL;
    }
    GString *resp = g_string_new(NULL);
    char buf[8192];
    for (;;) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0)
            break;
        g_string_append_len(resp, buf, n);
        if (resp->len > 524288)
            break;
    }
    close(fd);
    return g_string_free(resp, FALSE);
}

static gboolean parse_and_apply_hypr_ambient_json(OmApp *app, const char *text) {
    if (!text || !*text)
        return FALSE;
    gboolean any_matched = FALSE;

    /* Walk top-level JSON objects in array `[ {...}, {...} ]` or single `{...}`. */
    const char *p = text;
    while (*p) {
        const char *obj_start = strchr(p, '{');
        if (!obj_start)
            break;
        int depth = 0;
        gboolean in_str = FALSE;
        const char *q = obj_start;
        for (; *q; q++) {
            if (*q == '"' && (q == obj_start || q[-1] != '\\'))
                in_str = !in_str;
            else if (!in_str) {
                if (*q == '{')
                    depth++;
                else if (*q == '}') {
                    depth--;
                    if (depth == 0)
                        break;
                }
            }
        }
        if (depth != 0 || !*q)
            break;

        char *obj = g_strndup(obj_start, (gsize)(q - obj_start + 1));
        char *out_name = NULL;
        if (json_extract_string_field(obj, "name", &out_name) && out_name) {
            for (guint i = 0; i < app->slots->len; i++) {
                OmMonitorSlot *slot = g_ptr_array_index(app->slots, i);
                if (!slot->output_name || strcmp(slot->output_name, out_name) != 0)
                    continue;
                if (!strstr(obj, "\"cursor_over_window\"") && !strstr(obj, "\"opaque_visible_rects\"") &&
                    !strstr(obj, "\"visible\"") && !strstr(obj, "\"state\""))
                    continue;

                gboolean over = slot->cursor_over_window;
                json_extract_bool_field(obj, "cursor_over_window", &over);

                gboolean occluded = slot->occluded;
                char *st = NULL;
                if (json_extract_string_field(obj, "state", &st) && st) {
                    if (strcmp(st, "covered") == 0 || strcmp(st, "locked") == 0 ||
                        strcmp(st, "off") == 0 || strcmp(st, "hidden") == 0)
                        occluded = TRUE;
                    else if (strcmp(st, "visible") == 0)
                        occluded = FALSE;
                }
                g_free(st);

                const char *rects = strstr(obj, "\"opaque_visible_rects\"");
                if (rects) {
                    const char *lb = strchr(rects, '[');
                    const char *rb = lb ? strchr(lb, ']') : NULL;
                    if (lb && rb) {
                        gboolean empty = TRUE;
                        for (const char *c = lb + 1; c < rb; c++) {
                            if (!g_ascii_isspace(*c)) {
                                empty = FALSE;
                                break;
                            }
                        }
                        if (empty)
                            occluded = TRUE;
                    }
                }

                double vis = slot->visible_pct;
                const char *vp = strstr(obj, "\"visible\"");
                if (vp) {
                    const char *col = strchr(vp + 9, ':');
                    if (col) {
                        col++;
                        while (*col && g_ascii_isspace(*col))
                            col++;
                        char *end = NULL;
                        double dv = g_ascii_strtod(col, &end);
                        if (end != col && isfinite(dv))
                            vis = dv;
                    }
                }

                om_slot_apply_ambient_state(slot, over, occluded, vis);
                any_matched = TRUE;
            }
        }
        g_free(out_name);
        g_free(obj);
        p = q + 1;
    }
    return any_matched;
}

static void om_app_connect_hypr_socket2(OmApp *app);

static void om_app_query_ambient_json(OmApp *app, gboolean connect_on_ok) {
    char *resp = query_hypr_ambient_socket();
    if (resp) {
        gboolean ok = parse_and_apply_hypr_ambient_json(app, resp);
        g_free(resp);
        if (ok && connect_on_ok)
            om_app_connect_hypr_socket2(app);
    }
}

static gboolean on_hypr_debounce_cb(gpointer data) {
    OmApp *app = data;
    app->hypr_debounce_timer = 0;
    om_app_query_ambient_json(app, FALSE);
    return G_SOURCE_REMOVE;
}

static gboolean handle_hypr_event_line(OmApp *app, const char *line) {
    gboolean matched = FALSE;
    for (guint i = 0; i < app->slots->len; i++) {
        OmMonitorSlot *slot = g_ptr_array_index(app->slots, i);
        if (!slot->output_name || !*slot->output_name)
            continue;

        char rects_pfx[128], amb_pfx[128];
        snprintf(rects_pfx, sizeof(rects_pfx), "ambient_rects>>%s", slot->output_name);
        snprintf(amb_pfx, sizeof(amb_pfx), "ambient>>%s", slot->output_name);

        size_t rlen = strlen(rects_pfx);
        if (strcmp(line, rects_pfx) == 0 || (strncmp(line, rects_pfx, rlen) == 0 && line[rlen] == ',')) {
            matched = TRUE;
            continue;
        }
        size_t alen = strlen(amb_pfx);
        if (strcmp(line, amb_pfx) == 0) {
            matched = TRUE;
            continue;
        }
        if (strncmp(line, amb_pfx, alen) == 0 && line[alen] == ',') {
            const char *rest = line + alen + 1;
            const char *comma = strchr(rest, ',');
            char *st = comma ? g_strndup(rest, (gsize)(comma - rest)) : g_strdup(rest);
            g_strstrip(st);
            if (strcmp(st, "covered") == 0 || strcmp(st, "locked") == 0 || strcmp(st, "off") == 0) {
                om_slot_apply_ambient_state(slot, slot->cursor_over_window, TRUE, 0.0);
            } else if (strcmp(st, "visible") == 0) {
                double vis = slot->visible_pct > 0.0 ? slot->visible_pct : 100.0;
                om_slot_apply_ambient_state(slot, slot->cursor_over_window, FALSE, vis);
            }
            g_free(st);
            matched = TRUE;
        }
    }
    return matched;
}

static gboolean on_hypr_socket2_event(gint fd, GIOCondition cond, gpointer data) {
    OmApp *app = data;
    if (cond & G_IO_IN) {
        uint8_t buf[4096];
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return G_SOURCE_CONTINUE;
        if (n > 0) {
            g_byte_array_append(app->hypr_buf, buf, (guint)n);
            gboolean matched = FALSE;
            for (;;) {
                uint8_t *nl = memchr(app->hypr_buf->data, '\n', app->hypr_buf->len);
                if (!nl)
                    break;
                size_t llen = (size_t)(nl - app->hypr_buf->data);
                char *line = g_strndup((const char *)app->hypr_buf->data, llen);
                if (llen > 0 && line[llen - 1] == '\r')
                    line[llen - 1] = '\0';
                if (handle_hypr_event_line(app, line))
                    matched = TRUE;
                g_free(line);
                g_byte_array_remove_range(app->hypr_buf, 0, (guint)(llen + 1));
            }
            if (app->hypr_buf->len > 65536)
                g_byte_array_remove_range(app->hypr_buf, 0, app->hypr_buf->len - 4096);
            if (matched && !app->hypr_debounce_timer)
                app->hypr_debounce_timer = g_timeout_add(50, on_hypr_debounce_cb, app);
            return G_SOURCE_CONTINUE;
        }
    }

    app->hypr_watch_src = 0;
    if (app->hypr_sock_fd >= 0) {
        close(app->hypr_sock_fd);
        app->hypr_sock_fd = -1;
    }
    char *probe = query_hypr_ambient_socket();
    if (!probe) {
        for (guint i = 0; i < app->slots->len; i++) {
            OmMonitorSlot *s = g_ptr_array_index(app->slots, i);
            if (s->occluded)
                om_slot_apply_ambient_state(s, FALSE, FALSE, 100.0);
        }
    } else {
        g_free(probe);
        om_app_query_ambient_json(app, TRUE);
    }
    return G_SOURCE_REMOVE;
}

static void om_app_connect_hypr_socket2(OmApp *app) {
    if (app->hypr_sock_fd >= 0)
        return;
    char *sock_path = om_app_hypr_socket_path(".socket2.sock");
    if (!sock_path)
        return;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        g_free(sock_path);
        return;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(sock_path) >= sizeof(addr.sun_path)) {
        close(fd);
        g_free(sock_path);
        return;
    }
    memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);
    g_free(sock_path);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 && errno != EINPROGRESS) {
        close(fd);
        return;
    }
    app->hypr_sock_fd = fd;
    app->hypr_watch_src = g_unix_fd_add(fd, G_IO_IN | G_IO_HUP | G_IO_ERR, on_hypr_socket2_event, app);
}

/* ---- Inotify live reload: show-fps counter + Omarchy colors.toml theme ---- */

static void om_app_apply_bg_color_to_view(OmApp *app, WebKitWebView *view) {
    WebKitColor color = {0.0, 0.0, 0.0, app->is_preview ? 0.0 : 1.0};
    if (!app->is_preview && app->theme_bg_hex) {
        if (!webkit_color_parse(&color, app->theme_bg_hex))
            webkit_color_parse(&color, "#000000");
    }
    webkit_web_view_set_background_color(view, &color);
}

static void om_app_reload_theme_live(OmApp *app) {
    char *new_bg = NULL;
    char *new_json = parse_theme_toml_to_json(app->theme_colors_path, &new_bg);
    if (g_strcmp0(new_json, app->theme_json) == 0) {
        g_free(new_json);
        g_free(new_bg);
        return;
    }
    g_free(app->theme_json);
    g_free(app->theme_bg_hex);
    app->theme_json = new_json;
    app->theme_bg_hex = new_bg;

    for (guint i = 0; i < app->slots->len; i++) {
        OmMonitorSlot *slot = g_ptr_array_index(app->slots, i);
        if (!slot->web_view)
            continue;
        om_app_apply_bg_color_to_view(app, slot->web_view);
        om_slot_refresh_user_scripts(app, slot);
        if (!app->has_remote_url)
            webkit_web_view_reload(slot->web_view);
    }
}

static void om_app_rearm_theme_dir_watch(OmApp *app) {
    if (app->inotify_fd < 0)
        return;
    if (app->wd_theme_dir >= 0) {
        inotify_rm_watch(app->inotify_fd, app->wd_theme_dir);
        app->wd_theme_dir = -1;
    }
    char *theme_dir = g_build_filename(app->theme_state_dir, "theme", NULL);
    app->wd_theme_dir = inotify_add_watch(app->inotify_fd, theme_dir,
                                          IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_ATTRIB | IN_DELETE_SELF);
    g_free(theme_dir);
}

static gboolean on_inotify_event(gint fd, GIOCondition cond, gpointer data) {
    OmApp *app = data;
    if (!(cond & G_IO_IN))
        return G_SOURCE_CONTINUE;

    uint8_t buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    gboolean counter_touched = FALSE;
    gboolean theme_touched = FALSE;
    gboolean rearm_theme = FALSE;

    for (;;) {
        ssize_t len = read(fd, buf, sizeof(buf));
        if (len <= 0)
            break;
        size_t off = 0;
        while (off < (size_t)len) {
            const struct inotify_event *ev = (const struct inotify_event *)(buf + off);
            if (ev->wd == app->wd_counter_dir) {
                if (ev->len == 0 || strcmp(ev->name, "show-fps") == 0)
                    counter_touched = TRUE;
            } else if (ev->wd == app->wd_state_dir) {
                if (ev->len > 0 && strcmp(ev->name, "theme") == 0) {
                    rearm_theme = TRUE;
                    theme_touched = TRUE;
                }
            } else if (ev->wd == app->wd_theme_dir) {
                if (ev->mask & (IN_DELETE_SELF | IN_IGNORED))
                    rearm_theme = TRUE;
                if (ev->len == 0 || strcmp(ev->name, "colors.toml") == 0)
                    theme_touched = TRUE;
            }
            off += sizeof(struct inotify_event) + ev->len;
        }
    }

    if (rearm_theme)
        om_app_rearm_theme_dir_watch(app);
    if (counter_touched && !app->is_preview) {
        gboolean on = g_file_test(app->counter_path, G_FILE_TEST_EXISTS);
        char msg[48];
        snprintf(msg, sizeof(msg), "{\"counter\":%s}", on ? "true" : "false");
        for (guint i = 0; i < app->slots->len; i++)
            om_slot_eval_host_msg(g_ptr_array_index(app->slots, i), msg);
    }
    if (theme_touched)
        om_app_reload_theme_live(app);
    return G_SOURCE_CONTINUE;
}

static void om_app_setup_inotify(OmApp *app) {
    app->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    app->wd_counter_dir = -1;
    app->wd_state_dir = -1;
    app->wd_theme_dir = -1;
    if (app->inotify_fd < 0)
        return;

    if (!app->is_preview) {
        char *cdir = g_path_get_dirname(app->counter_path);
        g_mkdir_with_parents(cdir, 0755);
        app->wd_counter_dir = inotify_add_watch(app->inotify_fd, cdir,
                                                IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM | IN_CLOSE_WRITE);
        g_free(cdir);
    }
    if (g_file_test(app->theme_state_dir, G_FILE_TEST_IS_DIR)) {
        app->wd_state_dir = inotify_add_watch(app->inotify_fd, app->theme_state_dir,
                                              IN_CREATE | IN_MOVED_TO | IN_ATTRIB | IN_CLOSE_WRITE);
        om_app_rearm_theme_dir_watch(app);
    }
    app->inotify_watch_src = g_unix_fd_add(app->inotify_fd, G_IO_IN, on_inotify_event, app);
}

/* ---- Power & Battery live watchers ---- */

static void om_app_notify_power_update(OmApp *app) {
    for (guint i = 0; i < app->slots->len; i++) {
        OmMonitorSlot *slot = g_ptr_array_index(app->slots, i);
        om_slot_sync_pixel_budget(slot, TRUE);
        char msg[160];
        snprintf(msg, sizeof(msg),
                 "{\"onBattery\":%s,\"powerSaver\":%s,\"fps\":%d,\"pixelBudget\":%d}",
                 app->on_battery ? "true" : "false",
                 app->power_saver ? "true" : "false",
                 om_slot_effective_fps(app, slot),
                 slot->active_pixel_budget);
        om_slot_eval_host_msg(slot, msg);
    }
}

static void on_sysfs_profile_changed(GFileMonitor *mon, GFile *file, GFile *other,
                                     GFileMonitorEvent ev, gpointer data) {
    OmApp *app = data;
    gboolean saver = FALSE;
    if (read_platform_profile_saver(app->platform_profile_path, &saver) && saver != app->power_saver) {
        app->power_saver = saver;
        om_app_notify_power_update(app);
    }
}

static void on_dbus_power_profile_props(GDBusProxy *proxy, GVariant *changed,
                                        const gchar *const *invalidated, gpointer data) {
    OmApp *app = data;
    GVariant *val = changed ? g_variant_lookup_value(changed, "ActiveProfile", G_VARIANT_TYPE_STRING) : NULL;
    if (!val)
        val = g_dbus_proxy_get_cached_property(proxy, "ActiveProfile");
    if (!val)
        return;
    const char *prof = g_variant_get_string(val, NULL);
    gboolean saver = (prof && strcmp(prof, "power-saver") == 0);
    g_variant_unref(val);
    if (saver != app->power_saver) {
        app->power_saver = saver;
        om_app_notify_power_update(app);
    }
}

static gboolean on_battery_poll_cb(gpointer data) {
    OmApp *app = data;
    gboolean bat = sysfs_on_battery();
    if (bat != app->on_battery) {
        app->on_battery = bat;
        om_app_notify_power_update(app);
    }
    return G_SOURCE_CONTINUE;
}

static void on_upower_props_changed(GDBusProxy *proxy, GVariant *changed,
                                    const gchar *const *invalidated, gpointer data) {
    on_battery_poll_cb(data);
}

static void om_app_init_power_watchers(OmApp *app) {
    app->platform_profile_path = resolve_platform_profile_path();
    gboolean saver = FALSE;
    if (read_platform_profile_saver(app->platform_profile_path, &saver)) {
        app->sysfs_platform_profile = TRUE;
        app->power_saver = saver;
        GFile *gf = g_file_new_for_path(app->platform_profile_path);
        app->profile_monitor = g_file_monitor_file(gf, G_FILE_MONITOR_NONE, NULL, NULL);
        g_object_unref(gf);
        if (app->profile_monitor)
            g_signal_connect(app->profile_monitor, "changed", G_CALLBACK(on_sysfs_profile_changed), app);
    } else if (!env_nonempty("OMARCHY_AMBIENT_POWER_SUPPLIES")) {
        GDBusProxy *proxy = g_dbus_proxy_new_for_bus_sync(
            G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START, NULL,
            "org.freedesktop.UPower.PowerProfiles",
            "/org/freedesktop/UPower/PowerProfiles",
            "org.freedesktop.UPower.PowerProfiles",
            NULL, NULL);
        if (proxy) {
            char *owner = g_dbus_proxy_get_name_owner(proxy);
            if (owner) {
                g_free(owner);
                app->power_profiles_proxy = proxy;
                GVariant *prop = g_dbus_proxy_get_cached_property(proxy, "ActiveProfile");
                if (prop) {
                    const char *s = g_variant_get_string(prop, NULL);
                    app->power_saver = (s && strcmp(s, "power-saver") == 0);
                    g_variant_unref(prop);
                }
                g_signal_connect(proxy, "g-properties-changed", G_CALLBACK(on_dbus_power_profile_props), app);
            } else {
                g_object_unref(proxy);
            }
        }
    }

    if (!app->watch_battery)
        return;

    if (!env_nonempty("OMARCHY_AMBIENT_POWER_SUPPLIES")) {
        GDBusProxy *up = g_dbus_proxy_new_for_bus_sync(
            G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START, NULL,
            "org.freedesktop.UPower",
            "/org/freedesktop/UPower",
            "org.freedesktop.UPower",
            NULL, NULL);
        if (up) {
            char *owner = g_dbus_proxy_get_name_owner(up);
            if (owner) {
                g_free(owner);
                app->upower_proxy = up;
                g_signal_connect(up, "g-properties-changed", G_CALLBACK(on_upower_props_changed), app);
                return;
            }
            g_object_unref(up);
        }
    }
    app->battery_poll_timer = g_timeout_add_seconds(5, on_battery_poll_cb, app);
}

/* ---- URI scheme serving (`ambient://`) ---- */

static void on_ambient_uri_scheme_request(WebKitURISchemeRequest *request, gpointer user_data) {
    OmApp *app = user_data;
    char *rel = decode_uri_relpath(webkit_uri_scheme_request_get_path(request));
    if (!rel || app->has_remote_url) {
        GError *err = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "not found");
        webkit_uri_scheme_request_finish_error(request, err);
        g_error_free(err);
        g_free(rel);
        return;
    }

    /* Virtual live theme JSON endpoint: ambient://scene/_ambient/theme.json */
    if (strcmp(rel, "_ambient/theme.json") == 0) {
        const char *json = app->theme_json ? app->theme_json : "{}";
        gsize len = strlen(json);
        GBytes *bytes = g_bytes_new(json, len);
        GInputStream *mem_stream = g_memory_input_stream_new_from_bytes(bytes);
        webkit_uri_scheme_request_finish(request, mem_stream, (gint64)len, "application/json");
        g_object_unref(mem_stream);
        g_bytes_unref(bytes);
        g_free(rel);
        return;
    }

    char *target = resolve_ambient_file(app->source_root_real, app->web_assets_real, rel, app->has_remote_url);
    if (!target) {
        GError *err = g_error_new(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "%s: not found", rel);
        webkit_uri_scheme_request_finish_error(request, err);
        g_error_free(err);
        g_free(rel);
        return;
    }
    g_free(rel);

    struct stat st;
    if (stat(target, &st) != 0) {
        GError *err = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, g_strerror(errno));
        webkit_uri_scheme_request_finish_error(request, err);
        g_error_free(err);
        g_free(target);
        return;
    }

    GFile *gf = g_file_new_for_path(target);
    GError *err = NULL;
    GFileInputStream *stream = g_file_read(gf, NULL, &err);
    g_object_unref(gf);
    if (!stream) {
        webkit_uri_scheme_request_finish_error(request, err);
        g_clear_error(&err);
        g_free(target);
        return;
    }

    char *alloc_mime = NULL;
    const char *mime = guess_mime_type(target, &alloc_mime);
    webkit_uri_scheme_request_finish(request, G_INPUT_STREAM(stream), (gint64)st.st_size, mime);
    g_free(alloc_mime);
    g_object_unref(stream);
    g_free(target);
}

/* ---- runtime.js script-message-received::ambient & WebView Signals ---- */

static gboolean on_post_ready_reclaim_timer(gpointer data) {
    OmApp *app = data;
    app->ready_reclaim_timer = 0;
    trim_process_memory();
    schedule_cgroup_reclaim(0.25);
    return G_SOURCE_REMOVE;
}

static void on_script_message_ambient(WebKitUserContentManager *ucm, JSCValue *value, gpointer user_data) {
    OmMonitorSlot *slot = user_data;
    OmApp *app = slot->app;
    if (!value || !jsc_value_is_string(value))
        return;

    char *raw = jsc_value_to_string(value);
    if (!raw)
        return;

    gboolean is_ready = FALSE;
    if (json_extract_bool_field(raw, "ready", &is_ready) && is_ready) {
        slot->ready = TRUE;
        if (app->governor_timer) {
            double now = monotonic_sec();
            gpu_meter_prime(&app->gpu_meter, now);
            cpu_meter_prime(&app->cpu_meter, now);
        }
        om_slot_sync_full_state(app, slot);
        trim_process_memory();
        if (!app->ready_reclaim_timer)
            app->ready_reclaim_timer = g_timeout_add(1500, on_post_ready_reclaim_timer, app);
    }

    const char *learned_sub = strstr(raw, "\"learned\"");
    if (learned_sub) {
        const char *brace = strchr(learned_sub, '{');
        if (brace) {
            gboolean prev_has_lvl = app->has_learned_level;
            int prev_lvl = app->learned_level;
            gboolean changed = FALSE;
            int lvl = 0, fps = 0;
            if (json_extract_int_field(brace, "level", &lvl)) {
                if (!app->has_learned_level || app->learned_level != lvl) {
                    app->has_learned_level = TRUE;
                    app->learned_level = lvl;
                    changed = TRUE;
                }
            }
            if (json_extract_int_field(brace, "fps", &fps)) {
                if (!app->has_learned_fps || app->learned_fps != fps) {
                    app->has_learned_fps = TRUE;
                    app->learned_fps = fps;
                    changed = TRUE;
                }
            }
            if (changed && !app->is_preview) {
                app->learned_dirty = TRUE;
                gboolean lvl_changed = (app->has_learned_level != prev_has_lvl) ||
                                       (app->has_learned_level && app->learned_level != prev_lvl);
                gboolean fps_jump = (app->has_learned_fps && app->has_written_fps &&
                                     abs(app->learned_fps - app->written_fps) >= LEARNED_FPS_DELTA);
                if (lvl_changed || fps_jump) {
                    om_app_flush_learned(app);
                } else if (!app->learned_timer_id) {
                    app->learned_timer_id = g_timeout_add_seconds(LEARNED_DEBOUNCE_SECONDS,
                                                                  on_learned_debounce_timer, app);
                }
            }
        }
    }

    char *err_msg = NULL;
    if (json_extract_string_field(raw, "error", &err_msg) && err_msg) {
        if (app->errors_shown < MAX_ERRORS) {
            app->errors_shown++;
            fprintf(stderr, "%s: %s\n", app->source, err_msg);
            if (app->errors_shown == MAX_ERRORS)
                fprintf(stderr, "%s: further errors are not shown\n", app->source);
        }
    }
    g_free(err_msg);
    g_free(raw);
}

static gboolean on_view_decide_policy(WebKitWebView *view, WebKitPolicyDecision *decision,
                                      WebKitPolicyDecisionType type, gpointer user_data) {
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
        WebKitNavigationPolicyDecision *nav_dec = WEBKIT_NAVIGATION_POLICY_DECISION(decision);
        WebKitNavigationAction *act = webkit_navigation_policy_decision_get_navigation_action(nav_dec);
        WebKitNavigationType ntype = webkit_navigation_action_get_navigation_type(act);
        if (ntype == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED ||
            ntype == WEBKIT_NAVIGATION_TYPE_FORM_SUBMITTED ||
            ntype == WEBKIT_NAVIGATION_TYPE_FORM_RESUBMITTED) {
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }
    } else if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_view_context_menu(WebKitWebView *view, WebKitContextMenu *menu,
                                     WebKitHitTestResult *hit, gpointer user_data) {
    return TRUE;
}

static gboolean on_view_permission_request(WebKitWebView *view, WebKitPermissionRequest *req,
                                           gpointer user_data) {
    webkit_permission_request_deny(req);
    return TRUE;
}

static WebKitWebView *on_view_create(WebKitWebView *view, WebKitNavigationAction *act, gpointer user_data) {
    return NULL;
}

static gboolean on_view_script_dialog(WebKitWebView *view, WebKitScriptDialog *dlg, gpointer user_data) {
    return TRUE;
}

static void on_view_load_changed(WebKitWebView *view, WebKitLoadEvent event, gpointer user_data) {
    if (event == WEBKIT_LOAD_FINISHED)
        trim_process_memory();
}

static gboolean on_view_load_failed(WebKitWebView *view, WebKitLoadEvent event,
                                    const gchar *failing_uri, GError *error, gpointer user_data) {
    OmApp *app = user_data;
    if (error && g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED))
        return FALSE;
    fprintf(stderr, "%s: %s did not load: %s\n",
            app->source, failing_uri ? failing_uri : "(uri)",
            (error && error->message) ? error->message : "load failed");
    om_app_quit(app, 1);
    return TRUE;
}

static void on_view_web_process_terminated(WebKitWebView *view,
                                           WebKitWebProcessTerminationReason reason,
                                           gpointer user_data) {
    OmApp *app = user_data;
    const char *nick = "crashed";
    if (reason == WEBKIT_WEB_PROCESS_EXCEEDED_MEMORY_LIMIT)
        nick = "exceeded-memory-limit";
    else if (reason == WEBKIT_WEB_PROCESS_TERMINATED_BY_API)
        nick = "terminated-by-api";
    fprintf(stderr, "%s: the web process ended (%s)\n", app->source, nick);
    om_app_quit(app, 1);
}

/* ---- Preview click, stdin EOF watch, and Poster PNG Snapshots ---- */

static void om_app_on_preview_click(OmApp *app) {
    if (app && app->is_preview) {
        printf("click\n");
        fflush(stdout);
    }
}

static gboolean on_preview_stdin_event(gint fd, GIOCondition cond, gpointer data) {
    OmApp *app = data;
    if (cond & G_IO_IN) {
        char buf[4096];
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0)
            return G_SOURCE_CONTINUE;
        if (n < 0 && (errno == EAGAIN || errno == EINTR))
            return G_SOURCE_CONTINUE;
    }
    app->preview_stdin_src = 0;
    om_app_quit(app, 0);
    return G_SOURCE_REMOVE;
}

static gboolean om_app_poster_wanted(OmApp *app, const char *resolved_page) {
    if (!resolved_page || app->has_remote_url)
        return FALSE;

    char *root_base = g_path_get_basename(app->source_root_real);
    char *loose_html = g_strdup_printf("%s/%s.html", app->source_root_real, app->source);
    char *loose_svg = g_strdup_printf("%s/%s.svg", app->source_root_real, app->source);
    gboolean is_loose = (strcmp(root_base, app->source) != 0) &&
                        (g_file_test(loose_html, G_FILE_TEST_IS_REGULAR) ||
                         g_file_test(loose_svg, G_FILE_TEST_IS_REGULAR));
    g_free(loose_html);
    g_free(loose_svg);
    g_free(root_base);

    const char *stem = is_loose ? app->source : "poster";
    static const char *exts[] = {".jpg", ".png", ".webp"};
    for (size_t i = 0; i < G_N_ELEMENTS(exts); i++) {
        char *own = g_strdup_printf("%s/%s%s", app->source_root_real, stem, exts[i]);
        gboolean exists = g_file_test(own, G_FILE_TEST_IS_REGULAR);
        g_free(own);
        if (exists)
            return FALSE;
    }

    char *cached_png = g_strdup_printf("%s/%s.png", app->posters_dir, app->source);
    struct stat st_poster, st_page;
    gboolean wanted = TRUE;
    if (stat(cached_png, &st_poster) == 0 && stat(resolved_page, &st_page) == 0)
        wanted = (st_poster.st_mtime < st_page.st_mtime);
    g_free(cached_png);
    return wanted;
}

static void on_preview_leave_poster_ready(GObject *src_obj, GAsyncResult *res, gpointer user_data) {
    OmApp *app = user_data;
    GError *err = NULL;
    WebKitImage *img = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(src_obj), res, &err);
    if (!img) {
        fprintf(stderr, "%s: no poster: %s\n", app->source, err ? err->message : "snapshot failed");
        g_clear_error(&err);
        return;
    }
    char *target = g_strdup_printf("%s/%s.png", app->posters_dir, app->source);
    if (!save_webkit_image_to_png(img, target, &err)) {
        fprintf(stderr, "%s: no poster: %s\n", app->source, err ? err->message : "png write failed");
        g_clear_error(&err);
    }
    g_free(target);
    g_object_unref(img);
}

static gboolean on_preview_leave_poster_timer(gpointer data) {
    OmApp *app = data;
    app->preview_poster_timer = 0;
    if (app->slots->len > 0) {
        OmMonitorSlot *s = g_ptr_array_index(app->slots, 0);
        if (s->web_view) {
            webkit_web_view_get_snapshot(s->web_view,
                                         WEBKIT_SNAPSHOT_REGION_VISIBLE,
                                         WEBKIT_SNAPSHOT_OPTIONS_TRANSPARENT_BACKGROUND,
                                         NULL, on_preview_leave_poster_ready, app);
        }
    }
    return G_SOURCE_REMOVE;
}

static void on_cli_poster_ready(GObject *src_obj, GAsyncResult *res, gpointer user_data) {
    OmApp *app = user_data;
    GError *err = NULL;
    WebKitImage *img = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(src_obj), res, &err);
    if (!img) {
        fprintf(stderr, "%s: no snapshot: %s\n", app->source, err ? err->message : "snapshot failed");
        g_clear_error(&err);
        om_app_quit(app, 1);
        return;
    }
    if (!save_webkit_image_to_png(img, app->poster_cli_path, &err)) {
        fprintf(stderr, "%s: no snapshot: %s\n", app->source, err ? err->message : "png write failed");
        g_clear_error(&err);
        g_object_unref(img);
        om_app_quit(app, 1);
        return;
    }
    g_object_unref(img);
    om_app_quit(app, 0);
}

static gboolean on_cli_poster_timer(gpointer data) {
    OmApp *app = data;
    app->cli_poster_timer = 0;
    if (app->slots->len > 0) {
        OmMonitorSlot *s = g_ptr_array_index(app->slots, 0);
        if (s->web_view) {
            webkit_web_view_get_snapshot(
                s->web_view,
                WEBKIT_SNAPSHOT_REGION_VISIBLE,
                app->is_preview ? WEBKIT_SNAPSHOT_OPTIONS_TRANSPARENT_BACKGROUND
                                : WEBKIT_SNAPSHOT_OPTIONS_NONE,
                NULL, on_cli_poster_ready, app);
        }
    }
    return G_SOURCE_REMOVE;
}

/* ---- Page name & start URI resolution ---- */

static char *om_app_page_name(OmApp *app) {
    const char *explicit_page = g_hash_table_lookup(app->settings, "page");
    if (explicit_page) {
        char *p = g_strdup(explicit_page);
        g_strstrip(p);
        if (*p)
            return p;
        g_free(p);
    }
    char *idx = g_build_filename(app->source_root_real, "index.html", NULL);
    gboolean has_idx = g_file_test(idx, G_FILE_TEST_IS_REGULAR);
    g_free(idx);
    if (has_idx)
        return g_strdup("index.html");

    char *svg = g_build_filename(app->source_root_real, "scene.svg", NULL);
    gboolean has_svg = g_file_test(svg, G_FILE_TEST_IS_REGULAR);
    g_free(svg);
    if (has_svg)
        return g_strdup("scene.svg");

    return g_strdup("index.html");
}

static char *om_app_resolve_start_uri(OmApp *app, char **out_resolved_local_page) {
    if (out_resolved_local_page)
        *out_resolved_local_page = NULL;

    if (app->has_remote_url) {
        if (!g_str_has_prefix(app->remote_url, "https://") &&
            !g_str_has_prefix(app->remote_url, "http://")) {
            fprintf(stderr, "%s: url=%s is not an http or https address\n",
                    app->source, app->remote_url);
            exit(1);
        }
        return g_strdup(app->remote_url);
    }

    char *page = om_app_page_name(app);
    char *resolved = resolve_ambient_file(app->source_root_real, app->web_assets_real, page, FALSE);
    if (!resolved) {
        fprintf(stderr, "%s: %s/%s is not a page in %s\n",
                app->source, app->source_root_real, page, app->source_root_real);
        g_free(page);
        exit(1);
    }
    if (out_resolved_local_page)
        *out_resolved_local_page = resolved;
    else
        g_free(resolved);

    char *escaped = g_uri_escape_string(page, "/", FALSE);
    size_t plen = strlen(page);
    gboolean is_svg = (plen > 4 && g_ascii_strcasecmp(page + plen - 4, ".svg") == 0);
    g_free(page);

    char *uri = is_svg ? g_strdup_printf("ambient://scene/_ambient/svg-stage.html#%s", escaped)
                       : g_strdup_printf("ambient://scene/%s", escaped);
    g_free(escaped);
    return uri;
}

/* ---- Pre-WebKit JSC & Malloc Environment Setup ---- */

static void apply_pre_webkit_env_optimizations(const OmRamProfile *prof,
                                               gboolean has_url,
                                               gboolean has_wasm,
                                               const char *jit_setting) {
    strip_layer_preload();

    setenv("WEBKIT_SKIA_GPU_PAINTING_THREADS", "1", 0);
    setenv("WEBKIT_SKIA_CPU_PAINTING_THREADS", "1", 0);
    setenv("JSC_numberOfGCMarkers", "1", 0);
    setenv("CUDA_DISABLE_PERF_BOOST", "1", 0);

    setenv("JSC_useFTLJIT", "0", 0);
    setenv("JSC_useDFGJIT", "0", 0);
    setenv("JSC_useConcurrentJIT", "0", 0);
    setenv("JSC_useDOMJIT", "0", 0);
    setenv("JSC_useRegExpJIT", "0", 0);
    setenv("JSC_forceRAMSize", prof->jsc_ram_size, 0);

    /* 8 MiB JIT reservation for JS/WebGL scenes; 16 MiB when WASM or remote URL is present. */
    setenv("JSC_jitMemoryReservationSize",
           (has_wasm || has_url) ? "16777216" : "8388608", 0);

    gboolean local_non_wasm = (!has_url && !has_wasm);
    gboolean force_no_jit = (g_strcmp0(getenv("OMARCHY_AMBIENT_FORCE_NO_JIT"), "1") == 0);
    if (local_non_wasm) {
        setenv("JSC_useWasm", "0", 0);
        setenv("MALLOC_ARENA_MAX", "2", 0);
        if (prof->malloc_trim_threshold)
            setenv("MALLOC_TRIM_THRESHOLD_", prof->malloc_trim_threshold, 0);
    }
    if (g_strcmp0(jit_setting, "0") == 0) {
        if (local_non_wasm && !prof->very_low_ram && !force_no_jit)
            setenv("JSC_jitMemoryReservationSize", "4194304", 1);
        else
            setenv("JSC_useJIT", "0", 0);
    } else if (force_no_jit) {
        setenv("JSC_useJIT", "0", 0);
    }
}

static WebKitMemoryPressureSettings *make_memory_pressure_settings(guint limit_mb,
                                                                   const OmRamProfile *prof) {
    WebKitMemoryPressureSettings *mp = webkit_memory_pressure_settings_new();
    webkit_memory_pressure_settings_set_memory_limit(mp, limit_mb);
    /* WebKit asserts strict > conservative on every setter call (defaults 0.33 / 0.50),
     * so strict_threshold MUST be updated before conservative_threshold. */
    webkit_memory_pressure_settings_set_strict_threshold(mp, prof->strict_threshold);
    webkit_memory_pressure_settings_set_conservative_threshold(mp, prof->conservative_threshold);
    webkit_memory_pressure_settings_set_kill_threshold(mp, 0.0);
    webkit_memory_pressure_settings_set_poll_interval(mp, prof->poll_interval);
    return mp;
}

/* ---- Multi-Monitor Slot Construction (related-view sharing 1 WebProcess) ---- */

static void om_slot_free(gpointer p) {
    OmMonitorSlot *slot = p;
    if (!slot)
        return;
    if (slot->budget_down_timer)
        g_source_remove(slot->budget_down_timer);
    if (slot->occluded_hide_timer)
        g_source_remove(slot->occluded_hide_timer);
    g_clear_object(&slot->web_view);
    g_clear_object(&slot->ucm);
    g_clear_object(&slot->screen);
    g_free(slot->output_name);
    g_free(slot);
}

static OmMonitorSlot *om_app_create_monitor_slot(OmApp *app,
                                                 OmWpeScreen *screen,
                                                 const char *explicit_output_name,
                                                 WebKitWebView *related_view) {
    OmMonitorSlot *slot = g_new0(OmMonitorSlot, 1);
    slot->app = app;
    slot->visible_pct = 100.0;
    if (screen) {
        slot->screen = g_object_ref(screen);
        slot->output_name = g_strdup(screen->output_name ? screen->output_name : "");
        int mhz = wpe_screen_get_refresh_rate(WPE_SCREEN(screen));
        if (mhz > 0)
            slot->refresh_hz = (double)mhz / 1000.0;
    } else {
        slot->output_name = g_strdup(explicit_output_name ? explicit_output_name : "");
    }
    double env_ref = parse_refresh_value(getenv("OMARCHY_AMBIENT_REFRESH"));
    if (env_ref > 0.0 && (!screen || app->slots->len == 0))
        slot->refresh_hz = env_ref;

    slot->active_pixel_budget = om_slot_target_pixel_budget(app, slot);

    slot->ucm = webkit_user_content_manager_new();
    g_signal_connect(slot->ucm, "script-message-received::ambient",
                     G_CALLBACK(on_script_message_ambient), slot);
    webkit_user_content_manager_register_script_message_handler(slot->ucm, "ambient", NULL);
    om_slot_refresh_user_scripts(app, slot);

    /* Route OmWpeDisplay::create_view to this monitor's wl_output! */
    app->display->pending_view_screen = screen;
    if (!related_view) {
        slot->web_view = WEBKIT_WEB_VIEW(g_object_new(
            WEBKIT_TYPE_WEB_VIEW,
            "display", WPE_DISPLAY(app->display),
            "web-context", app->web_context,
            "network-session", app->network_session,
            "user-content-manager", slot->ucm,
            "settings", app->web_settings,
            NULL));
    } else {
        /* Multi-monitor related-view: inherits display, web-context, and network-session
         * from view 0 so ALL monitors share ONE WPEWebProcess + ONE WPENetworkProcess! */
        slot->web_view = WEBKIT_WEB_VIEW(g_object_new(
            WEBKIT_TYPE_WEB_VIEW,
            "related-view", related_view,
            "user-content-manager", slot->ucm,
            "settings", app->web_settings,
            NULL));
    }
    app->display->pending_view_screen = NULL;

    WPEView *wv = webkit_web_view_get_wpe_view(slot->web_view);
    if (wv && OM_IS_WPE_VIEW(wv))
        slot->wpe_view = OM_WPE_VIEW(wv);

    webkit_web_view_set_is_muted(slot->web_view, TRUE);
    om_app_apply_bg_color_to_view(app, slot->web_view);

    g_signal_connect(slot->web_view, "decide-policy", G_CALLBACK(on_view_decide_policy), app);
    g_signal_connect(slot->web_view, "context-menu", G_CALLBACK(on_view_context_menu), app);
    g_signal_connect(slot->web_view, "permission-request", G_CALLBACK(on_view_permission_request), app);
    g_signal_connect(slot->web_view, "create", G_CALLBACK(on_view_create), app);
    g_signal_connect(slot->web_view, "script-dialog", G_CALLBACK(on_view_script_dialog), app);
    g_signal_connect(slot->web_view, "load-changed", G_CALLBACK(on_view_load_changed), app);
    g_signal_connect(slot->web_view, "load-failed", G_CALLBACK(on_view_load_failed), app);
    g_signal_connect(slot->web_view, "web-process-terminated", G_CALLBACK(on_view_web_process_terminated), app);

    g_ptr_array_add(app->slots, slot);
    return slot;
}

/* ---- Shutdown & UNIX Signal Handling ---- */

static void om_app_quit(OmApp *app, int status) {
    if (!app)
        return;
    om_app_flush_learned(app);
    app->exit_status = status;

    if (app->ready_reclaim_timer) {
        g_source_remove(app->ready_reclaim_timer);
        app->ready_reclaim_timer = 0;
    }
    if (app->governor_timer) {
        g_source_remove(app->governor_timer);
        app->governor_timer = 0;
    }
    if (app->battery_poll_timer) {
        g_source_remove(app->battery_poll_timer);
        app->battery_poll_timer = 0;
    }
    if (app->hypr_debounce_timer) {
        g_source_remove(app->hypr_debounce_timer);
        app->hypr_debounce_timer = 0;
    }
    if (app->hypr_watch_src) {
        g_source_remove(app->hypr_watch_src);
        app->hypr_watch_src = 0;
    }
    if (app->hypr_sock_fd >= 0) {
        close(app->hypr_sock_fd);
        app->hypr_sock_fd = -1;
    }
    if (app->inotify_watch_src) {
        g_source_remove(app->inotify_watch_src);
        app->inotify_watch_src = 0;
    }
    if (app->inotify_fd >= 0) {
        close(app->inotify_fd);
        app->inotify_fd = -1;
    }
    if (app->preview_stdin_src) {
        g_source_remove(app->preview_stdin_src);
        app->preview_stdin_src = 0;
    }
    if (app->preview_poster_timer) {
        g_source_remove(app->preview_poster_timer);
        app->preview_poster_timer = 0;
    }
    if (app->cli_poster_timer) {
        g_source_remove(app->cli_poster_timer);
        app->cli_poster_timer = 0;
    }
    if (app->loop && g_main_loop_is_running(app->loop))
        g_main_loop_quit(app->loop);
}

static gboolean on_unix_signal_quit(gpointer data) {
    OmApp *app = data;
    om_app_quit(app, 0);
    return G_SOURCE_REMOVE;
}

/* ---- Settings env collector ---- */

extern char **environ;

static GHashTable *collect_settings_from_env(char **out_json) {
    GHashTable *tbl = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    GPtrArray *keys = g_ptr_array_new();
    const char *pfx = "OMARCHY_AMBIENT_SETTING_";
    size_t plen = strlen(pfx);

    for (char **ep = environ; ep && *ep; ep++) {
        if (strncmp(*ep, pfx, plen) != 0)
            continue;
        const char *eq = strchr(*ep + plen, '=');
        if (!eq || eq == *ep + plen)
            continue;
        char *raw_key = g_strndup(*ep + plen, (gsize)(eq - (*ep + plen)));
        char *low_key = g_ascii_strdown(raw_key, -1);
        g_free(raw_key);
        if (!g_hash_table_contains(tbl, low_key))
            g_ptr_array_add(keys, low_key);
        g_hash_table_insert(tbl, low_key, g_strdup(eq + 1));
    }

    g_ptr_array_sort(keys, (GCompareFunc)g_strcmp0);
    GString *js = g_string_new("{");
    for (guint i = 0; i < keys->len; i++) {
        const char *k = g_ptr_array_index(keys, i);
        const char *v = g_hash_table_lookup(tbl, k);
        if (i > 0)
            g_string_append_c(js, ',');
        json_append_escaped(js, k);
        g_string_append_c(js, ':');
        json_append_escaped(js, v ? v : "");
    }
    g_string_append_c(js, '}');
    g_ptr_array_free(keys, TRUE);
    if (out_json)
        *out_json = g_string_free(js, FALSE);
    else
        g_string_free(js, TRUE);
    return tbl;
}

static void om_app_init_state(OmApp *app, int argc, char **argv) {
    memset(app, 0, sizeof(*app));
    app->inotify_fd = -1;
    app->hypr_sock_fd = -1;
    app->hypr_buf = g_byte_array_new();
    app->slots = g_ptr_array_new_with_free_func(om_slot_free);

    app->is_preview = parse_preview_skew(argc, argv, &app->preview_skew);
    for (int i = 1; i < argc - 1; i++) {
        if (strcmp(argv[i], "--poster") == 0) {
            app->has_poster_cli = TRUE;
            app->poster_cli_path = g_strdup(argv[i + 1]);
            app->poster_cli_after = POSTER_AFTER_DEFAULT;
            if (i + 2 < argc) {
                char *end = NULL;
                double a = g_ascii_strtod(argv[i + 2], &end);
                if (end != argv[i + 2] && isfinite(a) && a >= 0.0)
                    app->poster_cli_after = a;
            }
            break;
        }
    }

    const char *src_dir_raw = env_or("OMARCHY_AMBIENT_SOURCE_DIR", ".");
    char *rroot = realpath(src_dir_raw, NULL);
    app->source_root_real = rroot ? g_strdup(rroot) : g_strdup(src_dir_raw);
    free(rroot);

    app->web_assets_real = resolve_web_assets_dir(argc > 0 ? argv[0] : NULL);
    char *rjs_path = g_build_filename(app->web_assets_real, "runtime.js", NULL);
    g_file_get_contents(rjs_path, &app->runtime_js_code, NULL, NULL);
    g_free(rjs_path);

    app->settings = collect_settings_from_env(&app->settings_json);

    const char *raw_url = g_hash_table_lookup(app->settings, "url");
    if (raw_url) {
        char *u = g_strdup(raw_url);
        g_strstrip(u);
        if (*u) {
            app->has_remote_url = TRUE;
            app->remote_url = u;
        } else {
            g_free(u);
        }
    }

    app->has_wasm = !app->has_remote_url && dir_has_wasm(app->source_root_real, 0);
    app->total_ram_mb = detect_total_ram_mb(NULL);
    app->ram_profile = compute_ram_profile(app->total_ram_mb, app->has_remote_url, app->has_wasm);

    const char *jit_setting = g_hash_table_lookup(app->settings, "jit");
    apply_pre_webkit_env_optimizations(&app->ram_profile, app->has_remote_url, app->has_wasm, jit_setting);

    app->source = g_strdup(env_or("OMARCHY_AMBIENT_SOURCE", "web"));
    app->placement = g_strdup(env_or("OMARCHY_AMBIENT_PLACEMENT", "background"));
    app->output_spec = g_strdup(env_or("OMARCHY_AMBIENT_OUTPUT", ""));
    app->battery_mode = g_strdup(env_or("OMARCHY_AMBIENT_ON_BATTERY", "20fps"));

    const char *es = env_or("OMARCHY_AMBIENT_ENERGY_SAVER", "1");
    app->energy_saver = !(g_ascii_strcasecmp(es, "0") == 0 ||
                          g_ascii_strcasecmp(es, "off") == 0 ||
                          g_ascii_strcasecmp(es, "false") == 0);

    app->fixed_fps = parse_fps_value(g_hash_table_lookup(app->settings, "fps"));
    app->rest_fps = app->energy_saver
                        ? parse_rest_fps_value(g_hash_table_lookup(app->settings, "rest_fps"), REST_AC_FPS)
                        : 0;
    if (app->is_preview)
        app->fixed_fps = app->fixed_fps ? MIN(app->fixed_fps, PREVIEW_FPS) : PREVIEW_FPS;

    const char *res_raw = g_hash_table_lookup(app->settings, "resolution");
    app->resolution_setting = g_strdup(res_raw ? res_raw : "auto");
    g_strstrip(app->resolution_setting);
    if (!*app->resolution_setting) {
        g_free(app->resolution_setting);
        app->resolution_setting = g_strdup("auto");
    }
    app->resolution = parse_resolution_value(app->resolution_setting);

    const char *home = env_or("HOME", g_get_home_dir());
    char *default_cache = g_build_filename(home, ".cache", NULL);
    const char *cache_dir = env_or("XDG_CACHE_HOME", default_cache);

    char *learned_fname = g_strdup_printf("%s.json", app->source);
    app->learned_path = g_build_filename(cache_dir, "omarchy-ambient", "web", learned_fname, NULL);
    g_free(learned_fname);
    app->counter_path = g_build_filename(cache_dir, "omarchy-ttfx-layer", "show-fps", NULL);
    app->posters_dir = g_build_filename(cache_dir, "omarchy-ambient", "web", "posters", NULL);
    g_free(default_cache);

    app->theme_state_dir = g_build_filename(home, ".local", "state", "omarchy", "current", NULL);
    app->theme_colors_path = g_build_filename(app->theme_state_dir, "theme", "colors.toml", NULL);
    app->theme_json = parse_theme_toml_to_json(app->theme_colors_path, &app->theme_bg_hex);

    om_app_load_learned(app);

    app->watch_battery = (strcmp(app->battery_mode, "20fps") == 0) && sysfs_has_charger();
    app->on_battery = app->watch_battery && sysfs_on_battery();

    if (!app->fixed_fps && !app->is_preview) {
        gpu_meter_init(&app->gpu_meter);
        cpu_meter_init(&app->cpu_meter);
    }
    app->auto_fps = om_app_initial_auto_fps(app);
}

static void om_app_cleanup(OmApp *app) {
    if (app->slots) {
        g_ptr_array_free(app->slots, TRUE);
        app->slots = NULL;
    }
    g_clear_object(&app->web_settings);
    g_clear_object(&app->web_context);
    g_clear_object(&app->network_session);
    g_clear_object(&app->display);
    g_clear_object(&app->profile_monitor);
    g_clear_object(&app->power_profiles_proxy);
    g_clear_object(&app->upower_proxy);
    if (app->loop) {
        g_main_loop_unref(app->loop);
        app->loop = NULL;
    }

    gpu_meter_clear(&app->gpu_meter);
    cpu_meter_clear(&app->cpu_meter);

    if (app->hypr_buf)
        g_byte_array_free(app->hypr_buf, TRUE);
    if (app->settings)
        g_hash_table_destroy(app->settings);

    g_free(app->poster_cli_path);
    g_free(app->source);
    g_free(app->source_root_real);
    g_free(app->web_assets_real);
    g_free(app->runtime_js_code);
    g_free(app->placement);
    g_free(app->output_spec);
    g_free(app->battery_mode);
    g_free(app->remote_url);
    g_free(app->settings_json);
    g_free(app->resolution_setting);
    g_free(app->learned_path);
    g_free(app->counter_path);
    g_free(app->posters_dir);
    g_free(app->theme_state_dir);
    g_free(app->theme_colors_path);
    g_free(app->theme_json);
    g_free(app->theme_bg_hex);
    g_free(app->platform_profile_path);
}

/* =========================================================================
 * Main Entry & Headless Self-Test / Verification Subcommands
 * ========================================================================= */

int main(int argc, char **argv) {
    /* 1. --check: verify libWPEWebKit-2.0 & WPEPlatform-2.0 symbols and print version. */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--check") == 0) {
            GType dpy_type = wpe_display_get_type();
            GType view_type = webkit_web_view_get_type();
            if (dpy_type == G_TYPE_INVALID || view_type == G_TYPE_INVALID)
                return 1;
            printf("wpe: %u.%u.%u ok\n",
                   webkit_get_major_version(),
                   webkit_get_minor_version(),
                   webkit_get_micro_version());
            return 0;
        }
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: omarchy-ambient-wpe [--check] [--preview <skew>] [--poster <path> <after>]\n");
            return 0;
        }
    }

    /* 2. Headless unit-test entrypoints for test/wpe-test.sh (zero Wayland needed):
     *    --test-resolve <uri_path>
     *    --test-slice-clip <skew>
     *    --test-stylesheet [<skew>]
     *    --test-config
     *    --test-cgroup-check */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--test-slice-clip") == 0 && i + 1 < argc) {
            char *end = NULL;
            long v = strtol(argv[i + 1], &end, 10);
            int skew = (end && *end == '\0' && argv[i + 1][0]) ? (int)CLAMP(v, -200, 200) : 0;
            char *clip = format_slice_clip(skew);
            printf("%s\n", clip);
            g_free(clip);
            return 0;
        }
        if (strcmp(argv[i], "--test-stylesheet") == 0) {
            gboolean prev = (i + 1 < argc);
            int skew = 0;
            if (prev) {
                char *end = NULL;
                long v = strtol(argv[i + 1], &end, 10);
                skew = (end && *end == '\0' && argv[i + 1][0]) ? (int)CLAMP(v, -200, 200) : 0;
            }
            char *css = format_user_stylesheet(prev, skew);
            printf("%s\n", css);
            g_free(css);
            return 0;
        }
        if (strcmp(argv[i], "--test-resolve") == 0 && i + 1 < argc) {
            OmApp app;
            om_app_init_state(&app, argc, argv);
            char *rel = decode_uri_relpath(argv[i + 1]);
            int rc = 1;
            if (rel && !app.has_remote_url && strcmp(rel, "_ambient/theme.json") == 0) {
                printf("%s\n", app.theme_json ? app.theme_json : "{}");
                rc = 0;
            } else if (rel) {
                char *resolved = resolve_ambient_file(app.source_root_real,
                                                      app.web_assets_real,
                                                      rel,
                                                      app.has_remote_url);
                if (resolved) {
                    printf("%s\n", resolved);
                    g_free(resolved);
                    rc = 0;
                }
            }
            g_free(rel);
            om_app_cleanup(&app);
            return rc;
        }
        if (strcmp(argv[i], "--test-config") == 0) {
            OmApp app;
            om_app_init_state(&app, argc, argv);
            char *cfg = om_app_build_config_json(&app, NULL);
            printf("%s\n", cfg);
            printf("WEB_LIMIT_MB=%u NET_LIMIT_MB=%u JSC_JIT_RES=%s JSC_FTL=%s JSC_DFG=%s\n",
                   app.ram_profile.web_limit_mb,
                   app.ram_profile.network_limit_mb,
                   env_or("JSC_jitMemoryReservationSize", ""),
                   env_or("JSC_useFTLJIT", ""),
                   env_or("JSC_useDFGJIT", ""));
            g_free(cfg);
            om_app_cleanup(&app);
            return 0;
        }
        if (strcmp(argv[i], "--test-cgroup-check") == 0) {
            char *cg = resolve_isolated_web_cgroup_dir(NULL, NULL, NULL);
            if (cg) {
                printf("%s\n", cg);
                g_free(cg);
                return 0;
            }
            return 1;
        }
        if (strcmp(argv[i], "--test-drm") == 0) {
            OmWpeDisplay *dpy = g_object_new(OM_TYPE_WPE_DISPLAY, NULL);
            WPEDRMDevice *drm = om_wpe_display_get_drm_device(WPE_DISPLAY(dpy));
            WPEBufferFormats *fmts = om_wpe_display_get_preferred_buffer_formats(WPE_DISPLAY(dpy));
            if (drm) {
                printf("drm:%s:%s\n",
                       wpe_drm_device_get_primary_node(drm) ? wpe_drm_device_get_primary_node(drm) : "",
                       wpe_drm_device_get_render_node(drm) ? wpe_drm_device_get_render_node(drm) : "");
            } else {
                printf("drm:shm-fallback\n");
            }
            if (fmts)
                g_object_unref(fmts);
            g_object_unref(dpy);
            return 0;
        }
    }

    /* 3. Live Wayland + WPEWebKit 2.0 Execution */
    OmApp app;
    om_app_init_state(&app, argc, argv);

    char *resolved_local_page = NULL;
    char *start_uri = om_app_resolve_start_uri(&app, &resolved_local_page);

    app.display = g_object_new(OM_TYPE_WPE_DISPLAY, NULL);
    app.display->app = &app;
    app.display->is_preview = app.is_preview;
    wpe_display_set_primary(WPE_DISPLAY(app.display));

    GError *err = NULL;
    if (!wpe_display_connect(WPE_DISPLAY(app.display), &err)) {
        fprintf(stderr, "%s: Wayland display connection failed: %s\n",
                app.source, err ? err->message : "no Wayland compositor");
        g_clear_error(&err);
        g_free(resolved_local_page);
        g_free(start_uri);
        om_app_cleanup(&app);
        return 1;
    }

    /* Apply tight WebKitMemoryPressureSettings to NetworkProcess & WebProcess. */
    WebKitMemoryPressureSettings *net_mp =
        make_memory_pressure_settings(app.ram_profile.network_limit_mb, &app.ram_profile);
    webkit_network_session_set_memory_pressure_settings(net_mp);
    webkit_memory_pressure_settings_free(net_mp);
    app.network_session = webkit_network_session_new_ephemeral();

    /* Determine multi-view count before configuring WebProcess memory limits:
     * bin/omarchy-ambient passes OMARCHY_AMBIENT_OUTPUT="" for outputs=all. */
    gboolean want_all_outputs = (!app.is_preview && !app.has_poster_cli &&
        (app.output_spec[0] == '\0' ||
         g_ascii_strcasecmp(app.output_spec, "all") == 0 ||
         strcmp(app.output_spec, "*") == 0));
    guint planned_views = 1;
    if (want_all_outputs && app.display->screens->len > 1) {
        planned_views = MIN(app.display->screens->len, (guint)MAX_MONITORS);
    } else if (!app.is_preview && !app.has_poster_cli && strchr(app.output_spec, ',') != NULL) {
        guint cnt = 0;
        char **tmp = g_strsplit(app.output_spec, ",", MAX_MONITORS);
        for (int i = 0; tmp && tmp[i]; i++) {
            if (*g_strstrip(tmp[i]))
                cnt++;
        }
        g_strfreev(tmp);
        if (cnt > 1)
            planned_views = cnt;
    }

    guint web_limit = app.ram_profile.web_limit_mb;
    if (planned_views > 1) {
        /* Multi-monitor shared WebProcess gets modest extra headroom (+24 MiB per extra view). */
        web_limit += (planned_views - 1u) * 24u;
    }
    WebKitMemoryPressureSettings *web_mp =
        make_memory_pressure_settings(web_limit, &app.ram_profile);
    app.web_context = WEBKIT_WEB_CONTEXT(g_object_new(
        WEBKIT_TYPE_WEB_CONTEXT,
        "memory-pressure-settings", web_mp,
        NULL));
    webkit_memory_pressure_settings_free(web_mp);

    webkit_web_context_set_cache_model(app.web_context, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
    webkit_web_context_register_uri_scheme(app.web_context, "ambient",
                                           on_ambient_uri_scheme_request, &app, NULL);
    WebKitSecurityManager *sec = webkit_web_context_get_security_manager(app.web_context);
    webkit_security_manager_register_uri_scheme_as_secure(sec, "ambient");
    webkit_security_manager_register_uri_scheme_as_cors_enabled(sec, "ambient");

    gboolean debug = (g_strcmp0(g_hash_table_lookup(app.settings, "debug"), "1") == 0);
    app.web_settings = webkit_settings_new();
    webkit_settings_set_enable_webgl(app.web_settings, TRUE);
    webkit_settings_set_enable_2d_canvas_acceleration(app.web_settings, TRUE);
    webkit_settings_set_enable_developer_extras(app.web_settings, debug);
    webkit_settings_set_enable_write_console_messages_to_stdout(app.web_settings, debug);
    webkit_settings_set_enable_page_cache(app.web_settings, FALSE);
    webkit_settings_set_enable_html5_database(app.web_settings, FALSE);
    webkit_settings_set_enable_html5_local_storage(app.web_settings, FALSE);
    webkit_settings_set_enable_webaudio(app.web_settings, FALSE);
    webkit_settings_set_enable_site_specific_quirks(app.web_settings, FALSE);
    webkit_settings_set_enable_media_stream(app.web_settings, FALSE);
    webkit_settings_set_enable_webrtc(app.web_settings, FALSE);
    webkit_settings_set_enable_smooth_scrolling(app.web_settings, FALSE);
    webkit_settings_set_javascript_can_open_windows_automatically(app.web_settings, FALSE);
    webkit_settings_set_media_playback_requires_user_gesture(app.web_settings, FALSE);
    webkit_settings_set_allow_file_access_from_file_urls(app.web_settings, FALSE);
    webkit_settings_set_allow_universal_access_from_file_urls(app.web_settings, FALSE);

    /* Create monitor view(s):
     * - OMARCHY_AMBIENT_OUTPUT=all (or comma-separated list): view 0 owns the
     *   WebContext/NetworkSession; views 1..N-1 pass "related-view", view0 so
     *   all monitors share ONE WPEWebProcess + ONE WPENetworkProcess. */
    if (want_all_outputs && app.display->screens->len > 0) {
        WebKitWebView *root_view = NULL;
        for (guint i = 0; i < app.display->screens->len && i < MAX_MONITORS; i++) {
            OmWpeScreen *scr = g_ptr_array_index(app.display->screens, i);
            OmMonitorSlot *slot = om_app_create_monitor_slot(&app, scr, NULL, root_view);
            if (!root_view)
                root_view = slot->web_view;
        }
    } else if (!app.is_preview && strchr(app.output_spec, ',') != NULL) {
        char **names = g_strsplit(app.output_spec, ",", MAX_MONITORS);
        WebKitWebView *root_view = NULL;
        for (int i = 0; names && names[i]; i++) {
            char *nm = g_strstrip(names[i]);
            if (!*nm)
                continue;
            OmWpeScreen *scr = om_wpe_display_find_screen_by_name(app.display, nm);
            OmMonitorSlot *slot = om_app_create_monitor_slot(&app, scr, nm, root_view);
            if (!root_view)
                root_view = slot->web_view;
        }
        g_strfreev(names);
    }

    if (app.slots->len == 0) {
        OmWpeScreen *scr = om_wpe_display_find_screen_by_name(app.display, app.output_spec);
        if (!scr && app.output_spec[0] != '\0') {
            fprintf(stderr, "omarchy-ambient-wpe: no output named %s, using the compositor's choice\n",
                    app.output_spec);
        }
        om_app_create_monitor_slot(&app, scr, app.output_spec, NULL);
    }

    om_app_init_power_watchers(&app);
    om_app_setup_inotify(&app);
    if (!app.is_preview && strcmp(app.placement, "background") == 0)
        om_app_query_ambient_json(&app, TRUE);
    om_app_sync_governor(&app);

    if (app.is_preview) {
        app.preview_stdin_src = g_unix_fd_add(STDIN_FILENO,
                                              G_IO_IN | G_IO_HUP | G_IO_ERR,
                                              on_preview_stdin_event, &app);
        if (om_app_poster_wanted(&app, resolved_local_page))
            app.preview_poster_timer = g_timeout_add_seconds(POSTER_AFTER_DEFAULT,
                                                             on_preview_leave_poster_timer, &app);
    }
    g_free(resolved_local_page);

    if (app.has_poster_cli) {
        guint delay_ms = (guint)MAX(10.0, app.poster_cli_after * 1000.0);
        app.cli_poster_timer = g_timeout_add(delay_ms, on_cli_poster_timer, &app);
    }

    for (guint i = 0; i < app.slots->len; i++) {
        OmMonitorSlot *slot = g_ptr_array_index(app.slots, i);
        webkit_web_view_load_uri(slot->web_view, start_uri);
    }
    g_free(start_uri);

    app.loop = g_main_loop_new(NULL, FALSE);
    guint sigterm_id = g_unix_signal_add(SIGTERM, on_unix_signal_quit, &app);
    guint sigint_id = g_unix_signal_add(SIGINT, on_unix_signal_quit, &app);

    g_main_loop_run(app.loop);

    if (sigterm_id)
        g_source_remove(sigterm_id);
    if (sigint_id)
        g_source_remove(sigint_id);

    int status = app.exit_status;
    om_app_cleanup(&app);
    return status;
}
