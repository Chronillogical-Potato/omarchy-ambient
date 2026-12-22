/*
 * omarchy-ambient-web.c — An HTML scene as a live background or screensaver,
 * in pure C11 on WebKit2GTK 4.1 + GTK 3: no Python, no PyGObject.
 *
 * A 1:1 port of web/scene_host.py (which web/host.py runs). `omarchy-ambient
 * web` runs it through the layer library (LD_PRELOAD), which turns its GTK
 * window into a layer surface on OMARCHY_AMBIENT_OUTPUT. The page loads from
 * the source's directory as ambient://scene/, so ES modules, fetch() and
 * textures work without a server, and the bundled Three.js is at
 * ambient://scene/_ambient/three/. runtime.js runs before the page and keeps
 * it within the frame rate limit and the resolution; this side tells it the
 * limit, the battery and the fps counter, and remembers what it learned.
 *
 * With --preview SKEW it is the selector's live preview instead: a box over
 * the carousel's selected slice, cut to the slice's slanted shape, at no more
 * than 30 fps. It learns nothing, says "click" when clicked, ends when the
 * carousel closes its stdin, and leaves a poster for a scene without one.
 *
 * Usage:
 *   omarchy-ambient-web [--preview [skew]] [--poster <out.png> [seconds]]
 *                       [--screensaver] [--check] [--self-test] [choice]
 *
 * Links only webkit2gtk-4.1, gtk+-3.0, gio-2.0, glib-2.0, pthread and libm.
 */

#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <malloc.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <cairo.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <glib.h>
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

extern char **environ;

/* malloc_trim is a glibc extension: a weak reference keeps the binary
 * loadable on a libc without it (the call is then skipped). */
#pragma weak malloc_trim

/* =========================================================================
 * Constants (same names and values as web/scene_host.py)
 * ========================================================================= */

#define LOCAL_NETWORK_LIMIT_MB 10
#define OCCLUDED_HIDE_DELAY_MS 1000
#define PIXEL_BUDGET_HIGH (1920 * 1080)
#define PIXEL_BUDGET_MID (1600 * 900)
#define PIXEL_BUDGET_LOW (1280 * 720)

#define JIT_RESERVATION_BYTES (8 * 1024 * 1024)
#define JIT_RESERVATION_WASM_BYTES (16 * 1024 * 1024)
#define WASM_SCAN_MAX_FILES 256
#define WASM_SCAN_MAX_BYTES (16 * 1024 * 1024)

#define RECLAIM_SCOPE_PREFIX "omarchy-ambient-web-"
#define COLD_RECLAIM_BYTES (64LL * 1024 * 1024)
#define COLD_RECLAIM_DELAY_MS 3000
#define OCCLUDED_RECLAIM_BYTES (256LL * 1024 * 1024)
#define OCCLUDED_RECLAIM_DELAY_MS 3000
/* A timer this late was held up by SIGSTOP or suspend, not by the main loop. */
#define OCCLUDED_RECLAIM_LATE_SECONDS 1.0

#define BATTERY_FPS 20
#define POWER_SAVER_FPS 15
#define POWER_SAVER_BATTERY_FPS 10
#define REST_AC_FPS 10
#define REST_BATTERY_FPS 6
#define PIXEL_BUDGET_DOWN_HYSTERESIS_MS 500
#define PREVIEW_FPS 30
#define LEARNED_DEBOUNCE_SECONDS 10
#define LEARNED_FPS_DELTA 5
#define GOVERNOR_INTERVAL_SECONDS 5
#define GOVERNOR_GPU_BUDGET 30.0
#define GOVERNOR_CPU_BUDGET 35.0
#define GOVERNOR_MAX_GPU_BASELINE 8.0
#define GOVERNOR_LOW_BUDGET_FPS 24
#define POSTER_AFTER 3
#define WINDOW_SHOW_FALLBACK_MS 1500
#define MAX_ERRORS 20

static const int GOVERNOR_LEVELS[] = {15, 20, 24, 30, 40, 60};
#define N_GOVERNOR_LEVELS ((int)G_N_ELEMENTS(GOVERNOR_LEVELS))

static const char *const IDLE_RESIDENCY_DIRS[] = {"gt/gt0", "power", "device/tile0/gt0/gtidle"};
static const char *const IDLE_RESIDENCY_FILES[] = {"rc6_residency_ms", "rc6p_residency_ms", "rc6pp_residency_ms"};

/* =========================================================================
 * Small utilities
 * ========================================================================= */

static const char *env_get(const char *name) { return getenv(name); }

static const char *env_nonempty(const char *name) {
    const char *v = getenv(name);
    return (v && *v) ? v : NULL;
}

static void env_setdefault(const char *name, const char *value) {
    if (value && !getenv(name))
        setenv(name, value, 0);
}

static double monotonic_sec(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* gc.collect() has no counterpart; malloc_trim(0) hands freed heap back. */
static void trim_process_memory(void) {
    if (malloc_trim)
        malloc_trim(0);
}

static gboolean is_regular_file(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static gboolean path_exists(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0;
}

/* Python str.isdigit() on ASCII: non-empty and all digits. */
static gboolean str_isdigit(const char *s) {
    if (!s || !*s)
        return FALSE;
    for (; *s; s++)
        if (!g_ascii_isdigit(*s))
            return FALSE;
    return TRUE;
}

/* Python str.strip() for ASCII whitespace; returns a new string. */
static char *str_strip_dup(const char *s) {
    char *d = g_strdup(s ? s : "");
    return g_strstrip(d);
}

/* Python int(): surrounding whitespace, a sign, digits with single '_' between. */
static gboolean py_int_parse(const char *s, long *out) {
    if (!s)
        return FALSE;
    char *t = str_strip_dup(s);
    const char *p = t;
    gboolean neg = FALSE;
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    if (!g_ascii_isdigit(*p)) {
        g_free(t);
        return FALSE;
    }
    long long v = 0;
    gboolean prev_digit = FALSE;
    for (; *p; p++) {
        if (g_ascii_isdigit(*p)) {
            if (v < 1000000000000LL)
                v = v * 10 + (*p - '0');
            prev_digit = TRUE;
        } else if (*p == '_' && prev_digit && g_ascii_isdigit(p[1])) {
            prev_digit = FALSE;
        } else {
            g_free(t);
            return FALSE;
        }
    }
    g_free(t);
    if (v > LONG_MAX / 2)
        v = LONG_MAX / 2;
    *out = neg ? -(long)v : (long)v;
    return TRUE;
}

static char *read_text_file(const char *path, gsize *len_out) {
    char *text = NULL;
    gsize len = 0;
    if (!path || !g_file_get_contents(path, &text, &len, NULL))
        return NULL;
    if (len_out)
        *len_out = len;
    return text;
}

static char *runtime_dir(void) {
    const char *xdg = env_nonempty("XDG_RUNTIME_DIR");
    if (xdg)
        return g_strdup(xdg);
    return g_strdup_printf("/run/user/%u", (unsigned)getuid());
}

/* Through a new file and a rename, so a link the user put there is replaced,
 * never written through (scene_host.py replace_file). */
static gboolean replace_file_bytes(const char *target, const void *data, size_t len, GError **error) {
    char *dir = g_path_get_dirname(target);
    if (g_mkdir_with_parents(dir, 0755) != 0) {
        int e = errno;
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(e), "%s: %s", dir, g_strerror(e));
        g_free(dir);
        return FALSE;
    }
    char *base = g_path_get_basename(target);
    char *temp = g_strdup_printf("%s/.%s.%d", dir, base, (int)getpid());
    g_free(dir);
    g_free(base);
    unlink(temp);
    int fd = open(temp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (fd < 0) {
        int e = errno;
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(e), "%s: %s", temp, g_strerror(e));
        g_free(temp);
        return FALSE;
    }
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, (const char *)data + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            int e = errno;
            g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(e), "%s: %s", temp, g_strerror(e));
            close(fd);
            unlink(temp);
            g_free(temp);
            return FALSE;
        }
        off += (size_t)n;
    }
    close(fd);
    if (rename(temp, target) != 0) {
        int e = errno;
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(e), "%s: %s", target, g_strerror(e));
        unlink(temp);
        g_free(temp);
        return FALSE;
    }
    g_free(temp);
    return TRUE;
}

/* =========================================================================
 * Minimal JSON DOM with Python json.loads / json.dumps semantics
 * (ordered objects, last duplicate wins in place, ensure_ascii output with
 * ", " / ": " separators, float repr like Python's).
 * ========================================================================= */

typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;

typedef struct JVal {
    JType t;
    gboolean b;
    double n;
    gboolean is_int; /* the literal had no fraction or exponent */
    char *s;
    GPtrArray *items; /* J_ARR / J_OBJ values (JVal*) */
    GPtrArray *keys;  /* J_OBJ keys (char*) */
} JVal;

static void jv_free(JVal *v);

static JVal *jv_new(JType t) {
    JVal *v = g_new0(JVal, 1);
    v->t = t;
    if (t == J_ARR || t == J_OBJ)
        v->items = g_ptr_array_new_with_free_func((GDestroyNotify)jv_free);
    if (t == J_OBJ)
        v->keys = g_ptr_array_new_with_free_func(g_free);
    return v;
}

static void jv_free(JVal *v) {
    if (!v)
        return;
    g_free(v->s);
    if (v->items)
        g_ptr_array_free(v->items, TRUE);
    if (v->keys)
        g_ptr_array_free(v->keys, TRUE);
    g_free(v);
}

static JVal *jv_int(long long i) {
    JVal *v = jv_new(J_NUM);
    v->n = (double)i;
    v->is_int = TRUE;
    return v;
}

static JVal *jv_double(double d) {
    JVal *v = jv_new(J_NUM);
    v->n = d;
    return v;
}

static JVal *jv_bool(gboolean b) {
    JVal *v = jv_new(J_BOOL);
    v->b = b ? TRUE : FALSE;
    return v;
}

static JVal *jv_str(const char *s) {
    JVal *v = jv_new(J_STR);
    v->s = g_strdup(s ? s : "");
    return v;
}

static JVal *jv_get(const JVal *obj, const char *key) {
    if (!obj || obj->t != J_OBJ)
        return NULL;
    for (guint i = 0; i < obj->keys->len; i++)
        if (strcmp(g_ptr_array_index(obj->keys, i), key) == 0)
            return g_ptr_array_index(obj->items, i);
    return NULL;
}

/* d[key] = value: replaces in place, appends when new. Takes ownership. */
static void jv_set(JVal *obj, const char *key, JVal *value) {
    for (guint i = 0; i < obj->keys->len; i++) {
        if (strcmp(g_ptr_array_index(obj->keys, i), key) == 0) {
            jv_free(g_ptr_array_index(obj->items, i));
            g_ptr_array_index(obj->items, i) = value;
            return;
        }
    }
    g_ptr_array_add(obj->keys, g_strdup(key));
    g_ptr_array_add(obj->items, value);
}

static JVal *jv_copy(const JVal *v) {
    if (!v)
        return NULL;
    JVal *c = jv_new(v->t);
    c->b = v->b;
    c->n = v->n;
    c->is_int = v->is_int;
    c->s = g_strdup(v->s);
    if (v->items)
        for (guint i = 0; i < v->items->len; i++)
            g_ptr_array_add(c->items, jv_copy(g_ptr_array_index(v->items, i)));
    if (v->keys)
        for (guint i = 0; i < v->keys->len; i++)
            g_ptr_array_add(c->keys, g_strdup(g_ptr_array_index(v->keys, i)));
    return c;
}

/* isinstance(x, (int, float)): bool is an int in Python. */
static gboolean jv_is_number(const JVal *v, double *out) {
    if (!v)
        return FALSE;
    if (v->t == J_NUM) {
        if (out)
            *out = v->n;
        return TRUE;
    }
    if (v->t == J_BOOL) {
        if (out)
            *out = v->b ? 1.0 : 0.0;
        return TRUE;
    }
    return FALSE;
}

/* isinstance(x, int) (bool included). */
static gboolean jv_is_pyint(const JVal *v) {
    return v && ((v->t == J_NUM && v->is_int) || v->t == J_BOOL);
}

/* Python truthiness. */
static gboolean jv_truthy(const JVal *v) {
    if (!v)
        return FALSE;
    switch (v->t) {
    case J_NULL: return FALSE;
    case J_BOOL: return v->b;
    case J_NUM: return v->n != 0.0;
    case J_STR: return v->s && v->s[0];
    case J_ARR:
    case J_OBJ: return v->items->len > 0;
    }
    return FALSE;
}

/* Python ==: numbers and bools compare by value, dicts ignore order. */
static gboolean jv_equal(const JVal *a, const JVal *b) {
    if (!a || !b)
        return a == b;
    double x, y;
    if (jv_is_number(a, &x) && jv_is_number(b, &y))
        return x == y;
    if (a->t != b->t)
        return FALSE;
    switch (a->t) {
    case J_NULL: return TRUE;
    case J_STR: return strcmp(a->s, b->s) == 0;
    case J_ARR:
        if (a->items->len != b->items->len)
            return FALSE;
        for (guint i = 0; i < a->items->len; i++)
            if (!jv_equal(g_ptr_array_index(a->items, i), g_ptr_array_index(b->items, i)))
                return FALSE;
        return TRUE;
    case J_OBJ:
        if (a->keys->len != b->keys->len)
            return FALSE;
        for (guint i = 0; i < a->keys->len; i++) {
            const JVal *other = jv_get(b, g_ptr_array_index(a->keys, i));
            if (!other || !jv_equal(g_ptr_array_index(a->items, i), other))
                return FALSE;
        }
        return TRUE;
    default:
        return FALSE;
    }
}

/* ---- parser ---- */

typedef struct {
    const char *p;
    const char *end;
    int depth;
} JParser;

static void jp_ws(JParser *jp) {
    while (jp->p < jp->end && (*jp->p == ' ' || *jp->p == '\t' || *jp->p == '\n' || *jp->p == '\r'))
        jp->p++;
}

static int jp_hex4(const char *p, const char *end) {
    if (end - p < 4)
        return -1;
    int v = 0;
    for (int i = 0; i < 4; i++) {
        int c = g_ascii_xdigit_value(p[i]);
        if (c < 0)
            return -1;
        v = v * 16 + c;
    }
    return v;
}

static char *jp_string(JParser *jp) {
    if (jp->p >= jp->end || *jp->p != '"')
        return NULL;
    jp->p++;
    GString *out = g_string_new(NULL);
    while (jp->p < jp->end) {
        unsigned char c = (unsigned char)*jp->p++;
        if (c == '"')
            return g_string_free(out, FALSE);
        if (c < 0x20)
            break;
        if (c != '\\') {
            g_string_append_c(out, (char)c);
            continue;
        }
        if (jp->p >= jp->end)
            break;
        char e = *jp->p++;
        switch (e) {
        case '"': g_string_append_c(out, '"'); break;
        case '\\': g_string_append_c(out, '\\'); break;
        case '/': g_string_append_c(out, '/'); break;
        case 'b': g_string_append_c(out, '\b'); break;
        case 'f': g_string_append_c(out, '\f'); break;
        case 'n': g_string_append_c(out, '\n'); break;
        case 'r': g_string_append_c(out, '\r'); break;
        case 't': g_string_append_c(out, '\t'); break;
        case 'u': {
            int cp = jp_hex4(jp->p, jp->end);
            if (cp < 0)
                goto fail;
            jp->p += 4;
            if (cp >= 0xD800 && cp <= 0xDBFF && jp->end - jp->p >= 6 && jp->p[0] == '\\' && jp->p[1] == 'u') {
                int lo = jp_hex4(jp->p + 2, jp->end);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    jp->p += 6;
                }
            }
            if (cp >= 0xD800 && cp <= 0xDFFF)
                cp = 0xFFFD;
            g_string_append_unichar(out, (gunichar)cp);
            break;
        }
        default:
            goto fail;
        }
    }
fail:
    g_string_free(out, TRUE);
    return NULL;
}

static JVal *jp_value(JParser *jp);

static JVal *jp_value(JParser *jp) {
    jp_ws(jp);
    if (jp->p >= jp->end || jp->depth > 64)
        return NULL;
    char c = *jp->p;
    if (c == '{') {
        jp->p++;
        jp->depth++;
        JVal *obj = jv_new(J_OBJ);
        jp_ws(jp);
        if (jp->p < jp->end && *jp->p == '}') {
            jp->p++;
            jp->depth--;
            return obj;
        }
        for (;;) {
            jp_ws(jp);
            char *key = jp_string(jp);
            if (!key)
                goto obj_fail;
            jp_ws(jp);
            if (jp->p >= jp->end || *jp->p != ':') {
                g_free(key);
                goto obj_fail;
            }
            jp->p++;
            JVal *val = jp_value(jp);
            if (!val) {
                g_free(key);
                goto obj_fail;
            }
            jv_set(obj, key, val);
            g_free(key);
            jp_ws(jp);
            if (jp->p < jp->end && *jp->p == ',') {
                jp->p++;
                continue;
            }
            if (jp->p < jp->end && *jp->p == '}') {
                jp->p++;
                jp->depth--;
                return obj;
            }
            goto obj_fail;
        }
    obj_fail:
        jv_free(obj);
        return NULL;
    }
    if (c == '[') {
        jp->p++;
        jp->depth++;
        JVal *arr = jv_new(J_ARR);
        jp_ws(jp);
        if (jp->p < jp->end && *jp->p == ']') {
            jp->p++;
            jp->depth--;
            return arr;
        }
        for (;;) {
            JVal *val = jp_value(jp);
            if (!val)
                goto arr_fail;
            g_ptr_array_add(arr->items, val);
            jp_ws(jp);
            if (jp->p < jp->end && *jp->p == ',') {
                jp->p++;
                continue;
            }
            if (jp->p < jp->end && *jp->p == ']') {
                jp->p++;
                jp->depth--;
                return arr;
            }
            goto arr_fail;
        }
    arr_fail:
        jv_free(arr);
        return NULL;
    }
    if (c == '"') {
        char *s = jp_string(jp);
        if (!s)
            return NULL;
        JVal *v = jv_new(J_STR);
        v->s = s;
        return v;
    }
    if (jp->end - jp->p >= 4 && strncmp(jp->p, "true", 4) == 0) {
        jp->p += 4;
        return jv_bool(TRUE);
    }
    if (jp->end - jp->p >= 5 && strncmp(jp->p, "false", 5) == 0) {
        jp->p += 5;
        return jv_bool(FALSE);
    }
    if (jp->end - jp->p >= 4 && strncmp(jp->p, "null", 4) == 0) {
        jp->p += 4;
        return jv_new(J_NULL);
    }
    if (c == '-' || g_ascii_isdigit(c)) {
        const char *s = jp->p;
        if (*jp->p == '-')
            jp->p++;
        if (jp->p >= jp->end || !g_ascii_isdigit(*jp->p))
            return NULL;
        if (*jp->p == '0')
            jp->p++;
        else
            while (jp->p < jp->end && g_ascii_isdigit(*jp->p))
                jp->p++;
        gboolean is_int = TRUE;
        if (jp->p < jp->end && *jp->p == '.') {
            is_int = FALSE;
            jp->p++;
            if (jp->p >= jp->end || !g_ascii_isdigit(*jp->p))
                return NULL;
            while (jp->p < jp->end && g_ascii_isdigit(*jp->p))
                jp->p++;
        }
        if (jp->p < jp->end && (*jp->p == 'e' || *jp->p == 'E')) {
            is_int = FALSE;
            jp->p++;
            if (jp->p < jp->end && (*jp->p == '+' || *jp->p == '-'))
                jp->p++;
            if (jp->p >= jp->end || !g_ascii_isdigit(*jp->p))
                return NULL;
            while (jp->p < jp->end && g_ascii_isdigit(*jp->p))
                jp->p++;
        }
        char *lit = g_strndup(s, (gsize)(jp->p - s));
        JVal *v = jv_new(J_NUM);
        v->n = g_ascii_strtod(lit, NULL);
        v->is_int = is_int;
        g_free(lit);
        return v;
    }
    return NULL;
}

/* json.loads: the whole text is one value (surrounding whitespace allowed). */
static JVal *json_parse(const char *text, gssize len) {
    if (!text)
        return NULL;
    JParser jp = {text, text + (len < 0 ? (gssize)strlen(text) : len), 0};
    JVal *v = jp_value(&jp);
    if (!v)
        return NULL;
    jp_ws(&jp);
    if (jp.p != jp.end) {
        jv_free(v);
        return NULL;
    }
    return v;
}

/* ---- serializer ---- */

/* Python repr(float): the shortest round-trip digits, fixed notation for
 * exponents in [-4, 16), else d.ddde+XX. */
static void py_float_repr(GString *out, double v) {
    if (isnan(v)) {
        g_string_append(out, "NaN");
        return;
    }
    if (isinf(v)) {
        g_string_append(out, v > 0 ? "Infinity" : "-Infinity");
        return;
    }
    if (v == 0.0) {
        g_string_append(out, signbit(v) ? "-0.0" : "0.0");
        return;
    }
    char buf[64];
    for (int prec = 1; prec <= 17; prec++) {
        snprintf(buf, sizeof(buf), "%.*e", prec - 1, v);
        if (strtod(buf, NULL) == v)
            break;
    }
    /* buf: [-]d[.ddd]e(+|-)XX */
    const char *p = buf;
    gboolean neg = (*p == '-');
    if (neg)
        p++;
    char digits[32];
    int nd = 0;
    for (; *p && *p != 'e'; p++)
        if (g_ascii_isdigit(*p) && nd < 31)
            digits[nd++] = *p;
    digits[nd] = '\0';
    while (nd > 1 && digits[nd - 1] == '0')
        digits[--nd] = '\0';
    int exp10 = (*p == 'e') ? atoi(p + 1) : 0;
    if (neg)
        g_string_append_c(out, '-');
    if (exp10 >= -4 && exp10 < 16) {
        if (exp10 >= nd - 1) {
            g_string_append(out, digits);
            for (int i = 0; i < exp10 - (nd - 1); i++)
                g_string_append_c(out, '0');
            g_string_append(out, ".0");
        } else if (exp10 >= 0) {
            g_string_append_len(out, digits, exp10 + 1);
            g_string_append_c(out, '.');
            g_string_append(out, digits + exp10 + 1);
        } else {
            g_string_append(out, "0.");
            for (int i = 0; i < -exp10 - 1; i++)
                g_string_append_c(out, '0');
            g_string_append(out, digits);
        }
    } else {
        g_string_append_c(out, digits[0]);
        if (nd > 1) {
            g_string_append_c(out, '.');
            g_string_append(out, digits + 1);
        }
        g_string_append_printf(out, "e%c%02d", exp10 < 0 ? '-' : '+', abs(exp10));
    }
}

/* json.dumps string, ensure_ascii=True. Bytes that are not UTF-8 come out as
 * the lone surrogates Python's surrogateescape gives them (\udcXX). */
static void json_append_string(GString *out, const char *s) {
    g_string_append_c(out, '"');
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p) {
        unsigned char c = *p;
        if (c < 0x80) {
            switch (c) {
            case '"': g_string_append(out, "\\\""); break;
            case '\\': g_string_append(out, "\\\\"); break;
            case '\n': g_string_append(out, "\\n"); break;
            case '\r': g_string_append(out, "\\r"); break;
            case '\t': g_string_append(out, "\\t"); break;
            case '\b': g_string_append(out, "\\b"); break;
            case '\f': g_string_append(out, "\\f"); break;
            default:
                if (c < 0x20)
                    g_string_append_printf(out, "\\u%04x", c);
                else
                    g_string_append_c(out, (char)c);
            }
            p++;
            continue;
        }
        const char *next = NULL;
        gunichar u = g_utf8_get_char_validated((const char *)p, -1);
        if (u == (gunichar)-1 || u == (gunichar)-2) {
            g_string_append_printf(out, "\\u%04x", 0xDC00u + c);
            p++;
            continue;
        }
        next = g_utf8_next_char((const char *)p);
        if (u >= 0x10000) {
            gunichar v = u - 0x10000;
            g_string_append_printf(out, "\\u%04x\\u%04x", 0xD800u + (v >> 10), 0xDC00u + (v & 0x3FF));
        } else {
            g_string_append_printf(out, "\\u%04x", u);
        }
        p = (const unsigned char *)next;
    }
    g_string_append_c(out, '"');
}

static void json_append_value(GString *out, const JVal *v) {
    if (!v) {
        g_string_append(out, "null");
        return;
    }
    switch (v->t) {
    case J_NULL: g_string_append(out, "null"); break;
    case J_BOOL: g_string_append(out, v->b ? "true" : "false"); break;
    case J_NUM:
        if (v->is_int && fabs(v->n) < 9.2e18)
            g_string_append_printf(out, "%lld", (long long)v->n);
        else
            py_float_repr(out, v->n);
        break;
    case J_STR: json_append_string(out, v->s); break;
    case J_ARR:
        g_string_append_c(out, '[');
        for (guint i = 0; i < v->items->len; i++) {
            if (i)
                g_string_append(out, ", ");
            json_append_value(out, g_ptr_array_index(v->items, i));
        }
        g_string_append_c(out, ']');
        break;
    case J_OBJ:
        g_string_append_c(out, '{');
        for (guint i = 0; i < v->keys->len; i++) {
            if (i)
                g_string_append(out, ", ");
            json_append_string(out, g_ptr_array_index(v->keys, i));
            g_string_append(out, ": ");
            json_append_value(out, g_ptr_array_index(v->items, i));
        }
        g_string_append_c(out, '}');
        break;
    }
}

static char *json_dumps(const JVal *v) {
    GString *out = g_string_new(NULL);
    json_append_value(out, v);
    return g_string_free(out, FALSE);
}

/* =========================================================================
 * Process-wide configuration, read once before WebKit starts
 * ========================================================================= */

typedef struct {
    gboolean low_ram;
    gboolean mid_ram;
    const char *jsc_ram_size;
    const char *malloc_trim_threshold; /* NULL: leave glibc's default */
    int auto_ac_fps;
    int pixel_budget_ac;
    int web_limit_mb;
    int network_limit_mb;
    double conservative_threshold;
    double strict_threshold;
    double poll_interval;
} RamProfile;

static char *ROOT;            /* the scene's directory, resolved */
static char *HERE;            /* web/: runtime.js, svg-stage.html, lib/ */
static char *LIB;             /* web/lib */
static const char *SOURCE;    /* the source's id */
static JVal *SETTINGS;        /* OMARCHY_AMBIENT_SETTING_* as {name: value} */
static int TOTAL_RAM_MB;
static RamProfile RAM_PROFILE;
static char *CACHE;
static char *LEARNED;
static char *COUNTER;
static char *THEME;
static char *THEME_STATE_DIR; /* ~/.local/state/omarchy/current */
static char *POWER_SUPPLIES;
static char *PLATFORM_PROFILE; /* NULL: none */
static const char *BATTERY_MODE;
static char *PAUSE_MODE;
static char *ALWAYS_ANIMATE;
static gboolean ENERGY_SAVER;
static char *POSTERS;
static char *DRM_SYSFS;
static char *PROC_FS;
static double CLK_TCK = 100.0;

static const char *setting(const char *name) {
    JVal *v = jv_get(SETTINGS, name);
    return (v && v->t == J_STR) ? v->s : NULL;
}

/* SETTINGS.get('url') truthy, unstripped (as serve() and the poster check use it). */
static gboolean setting_url_raw(void) {
    const char *u = setting("url");
    return u && *u;
}

/* bool((SETTINGS.get('url') or '').strip()) */
static gboolean setting_url_stripped(void) {
    const char *u = setting("url");
    if (!u)
        return FALSE;
    char *t = str_strip_dup(u);
    gboolean has = t[0] != '\0';
    g_free(t);
    return has;
}

static JVal *collect_settings(char **envp) {
    static const char prefix[] = "OMARCHY_AMBIENT_SETTING_";
    JVal *obj = jv_new(J_OBJ);
    for (char **e = envp; e && *e; e++) {
        if (strncmp(*e, prefix, sizeof(prefix) - 1) != 0)
            continue;
        const char *eq = strchr(*e, '=');
        if (!eq)
            continue;
        char *name = g_strndup(*e + sizeof(prefix) - 1, (gsize)(eq - *e - (sizeof(prefix) - 1)));
        char *lower = g_ascii_strdown(name, -1);
        jv_set(obj, lower, jv_str(eq + 1));
        g_free(lower);
        g_free(name);
    }
    return obj;
}

/* The layer library is loaded in this process already. The processes WebKit
 * starts have no window to turn into a layer, so they don't get it. */
static void strip_layer_preload(void) {
    const char *layer = env_nonempty("OMARCHY_AMBIENT_LAYER_LIB");
    const char *preload = getenv("LD_PRELOAD");
    if (!preload)
        return;
    GString *kept = g_string_new(NULL);
    const char *p = preload;
    while (*p) {
        while (*p == ':' || *p == ' ' || *p == '\t')
            p++;
        const char *start = p;
        while (*p && *p != ':' && *p != ' ' && *p != '\t')
            p++;
        if (p == start)
            continue;
        char *entry = g_strndup(start, (gsize)(p - start));
        const char *slash = strrchr(entry, '/');
        const char *base = slash ? slash + 1 : entry;
        gboolean drop = (layer && strcmp(entry, layer) == 0) || strcmp(base, "omarchy-ambient-layer.so") == 0;
        if (!drop) {
            if (kept->len)
                g_string_append_c(kept, ':');
            g_string_append(kept, entry);
        }
        g_free(entry);
    }
    if (kept->len)
        setenv("LD_PRELOAD", kept->str, 1);
    else
        unsetenv("LD_PRELOAD");
    g_string_free(kept, TRUE);
}

/* =========================================================================
 * RAM profile, JIT pool and WebAssembly detection
 * ========================================================================= */

static int total_ram_mb(const char *meminfo) {
    const char *names[] = {"OMARCHY_AMBIENT_TEST_MEM_MB", "OMARCHY_AMBIENT_MEM_MB"};
    for (size_t i = 0; i < G_N_ELEMENTS(names); i++) {
        const char *override = env_nonempty(names[i]);
        if (override) {
            char *t = str_strip_dup(override);
            if (str_isdigit(t) && strlen(t) < 10 && atoi(t) > 0) {
                int v = atoi(t);
                g_free(t);
                return v;
            }
            g_free(t);
        }
    }
    FILE *f = fopen(meminfo ? meminfo : "/proc/meminfo", "r");
    if (!f)
        return 0;
    char line[256];
    int mb = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "MemTotal:", 9) != 0)
            continue;
        char **parts = g_strsplit_set(line, " \t\n", -1);
        int seen = 0;
        for (int i = 0; parts[i]; i++) {
            if (!parts[i][0])
                continue;
            if (++seen == 2 && str_isdigit(parts[i]))
                mb = (int)(g_ascii_strtoull(parts[i], NULL, 10) / 1024);
        }
        g_strfreev(parts);
        break;
    }
    fclose(f);
    return mb;
}

static RamProfile ram_profile(int ram_mb, gboolean has_url) {
    gboolean low_ram = ram_mb > 0 && ram_mb <= 4096;
    gboolean very_low_ram = ram_mb > 0 && ram_mb <= 2560;
    gboolean mid_ram = ram_mb > 4096 && ram_mb <= 8192;
    RamProfile p;
    memset(&p, 0, sizeof(p));
    if (low_ram) {
        p.low_ram = TRUE;
        p.jsc_ram_size = "33554432";
        p.malloc_trim_threshold = "65536";
        p.auto_ac_fps = very_low_ram ? 20 : 24;
        p.pixel_budget_ac = PIXEL_BUDGET_LOW;
        p.web_limit_mb = very_low_ram ? 96 : 112;
        p.network_limit_mb = has_url ? 24 : LOCAL_NETWORK_LIMIT_MB;
        p.conservative_threshold = 0.35;
        p.strict_threshold = 0.60;
        p.poll_interval = 5.0;
    } else if (mid_ram) {
        p.mid_ram = TRUE;
        p.jsc_ram_size = "67108864";
        p.auto_ac_fps = 60;
        p.pixel_budget_ac = PIXEL_BUDGET_MID;
        p.web_limit_mb = 128;
        p.network_limit_mb = has_url ? 32 : LOCAL_NETWORK_LIMIT_MB;
        p.conservative_threshold = 0.45;
        p.strict_threshold = 0.70;
        p.poll_interval = 10.0;
    } else {
        p.jsc_ram_size = "67108864";
        p.auto_ac_fps = 60;
        p.pixel_budget_ac = PIXEL_BUDGET_HIGH;
        p.web_limit_mb = 192;
        p.network_limit_mb = has_url ? 48 : LOCAL_NETWORK_LIMIT_MB;
        p.conservative_threshold = 0.5;
        p.strict_threshold = 0.75;
        p.poll_interval = 15.0;
    }
    return p;
}

static gboolean has_suffix_ci(const char *name, const char *suffix) {
    size_t n = strlen(name), s = strlen(suffix);
    return n >= s && g_ascii_strcasecmp(name + n - s, suffix) == 0;
}

/* os.walk(root): a directory it cannot list is skipped, links to directories
 * are not followed. _has_wasm matches '.wasm' case-sensitively. */
static gboolean has_wasm_walk(const char *dir, int depth) {
    if (depth > 64)
        return FALSE;
    DIR *d = opendir(dir);
    if (!d)
        return FALSE;
    GPtrArray *subdirs = g_ptr_array_new_with_free_func(g_free);
    gboolean found = FALSE;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        char *child = g_build_filename(dir, ent->d_name, NULL);
        struct stat st;
        gboolean is_dir = stat(child, &st) == 0 && S_ISDIR(st.st_mode);
        struct stat lst;
        gboolean is_link = lstat(child, &lst) == 0 && S_ISLNK(lst.st_mode);
        if (is_dir) {
            if (!is_link)
                g_ptr_array_add(subdirs, child);
            else
                g_free(child);
            continue;
        }
        g_free(child);
        if (g_str_has_suffix(ent->d_name, ".wasm")) {
            found = TRUE;
            break;
        }
    }
    closedir(d);
    for (guint i = 0; !found && i < subdirs->len; i++)
        found = has_wasm_walk(g_ptr_array_index(subdirs, i), depth + 1);
    g_ptr_array_free(subdirs, TRUE);
    return found;
}

static gboolean has_wasm(const char *root) { return has_wasm_walk(root, 0); }

typedef struct {
    int files;
    long long budget;
} WasmScan;

static gboolean text_names_wasm(const char *lower, size_t len) {
    return memmem(lower, len, "wasm", 4) != NULL || memmem(lower, len, "webassembly", 11) != NULL;
}

/* 1: names wasm (or too big to read through, or unreadable); 0: not. */
static int references_wasm_walk(const char *dir, int depth, WasmScan *scan) {
    if (depth > 64)
        return 0;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    GPtrArray *subdirs = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        char *child = g_build_filename(dir, ent->d_name, NULL);
        struct stat st, lst;
        gboolean is_dir = stat(child, &st) == 0 && S_ISDIR(st.st_mode);
        gboolean is_link = lstat(child, &lst) == 0 && S_ISLNK(lst.st_mode);
        if (is_dir) {
            if (!is_link)
                g_ptr_array_add(subdirs, child);
            else
                g_free(child);
        } else {
            g_ptr_array_add(files, g_strdup(ent->d_name));
            g_free(child);
        }
    }
    closedir(d);
    int result = 0;
    static const char *const suffixes[] = {".html", ".htm", ".js", ".mjs", ".svg"};
    for (guint i = 0; i < files->len && !result; i++) {
        const char *name = g_ptr_array_index(files, i);
        if (has_suffix_ci(name, ".wasm")) {
            result = 1;
            break;
        }
        gboolean wanted = FALSE;
        for (size_t s = 0; s < G_N_ELEMENTS(suffixes); s++)
            if (has_suffix_ci(name, suffixes[s]))
                wanted = TRUE;
        if (!wanted)
            continue;
        char *path = g_build_filename(dir, name, NULL);
        if (!is_regular_file(path)) {
            g_free(path);
            continue;
        }
        scan->files++;
        if (scan->files > WASM_SCAN_MAX_FILES || scan->budget >= WASM_SCAN_MAX_BYTES) {
            g_free(path);
            result = 1;
            break;
        }
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        g_free(path);
        if (fd < 0) {
            result = 1;
            break;
        }
        long long allowed = WASM_SCAN_MAX_BYTES - scan->budget;
        const size_t buf_cap = 65536 + 16;
        char *buf = g_malloc(buf_cap);
        size_t carry = 0;
        while (allowed > 0) {
            size_t want = buf_cap - 16;
            if ((long long)want > allowed)
                want = (size_t)allowed;
            ssize_t n = read(fd, buf + carry, want);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                break;
            allowed -= n;
            scan->budget += n;
            size_t total = carry + (size_t)n;
            for (size_t k = carry; k < total; k++)
                buf[k] = (char)g_ascii_tolower(buf[k]);
            if (text_names_wasm(buf, total)) {
                result = 1;
                break;
            }
            carry = total < 10 ? total : 10;
            memmove(buf, buf + total - carry, carry);
        }
        g_free(buf);
        close(fd);
    }
    for (guint i = 0; i < subdirs->len && !result; i++)
        result = references_wasm_walk(g_ptr_array_index(subdirs, i), depth + 1, scan);
    g_ptr_array_free(files, TRUE);
    g_ptr_array_free(subdirs, TRUE);
    return result;
}

/* A page or script under root names WebAssembly or a .wasm file. A directory
 * too big to read through counts as naming it. */
static gboolean references_wasm(const char *root) {
    WasmScan scan = {0, 0};
    return references_wasm_walk(root, 0, &scan) != 0;
}

/* JSC_jitMemoryReservationSize for a scene left with the Baseline JIT alone. */
static const char *jit_reservation_size(const char *root, gboolean has_url) {
    if (has_url || references_wasm(root))
        return "16777216"; /* JIT_RESERVATION_WASM_BYTES */
    return "8388608"; /* JIT_RESERVATION_BYTES */
}

/* =========================================================================
 * cgroup reclaim: only this background's own transient scope, never any other
 * ========================================================================= */

/* This process's cgroup v2 path, as /user.slice/...; NULL without one. */
static char *own_cgroup(const char *proc_cgroup) {
    FILE *f = fopen(proc_cgroup ? proc_cgroup : "/proc/self/cgroup", "r");
    if (!f)
        return NULL;
    char *result = NULL;
    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, f) > 0) {
        if (strncmp(line, "0::", 3) != 0)
            continue;
        char *path = g_strdup(line + 3);
        size_t n = strlen(path);
        while (n > 0 && path[n - 1] == '\n')
            path[--n] = '\0';
        gboolean bad = path[0] != '/' || g_str_has_suffix(path, " (deleted)");
        if (!bad) {
            char **parts = g_strsplit(path, "/", -1);
            for (int i = 0; parts[i]; i++)
                if (strcmp(parts[i], "..") == 0)
                    bad = TRUE;
            g_strfreev(parts);
        }
        if (bad)
            g_free(path);
        else
            result = path;
        break;
    }
    free(line);
    fclose(f);
    return result;
}

/* A swap device (zram, a partition, a file) is on. */
static gboolean swap_active(const char *proc_swaps) {
    FILE *f = fopen(proc_swaps ? proc_swaps : "/proc/swaps", "r");
    if (!f)
        return FALSE;
    char *line = NULL;
    size_t cap = 0;
    gboolean first = TRUE, active = FALSE;
    while (!active && getline(&line, &cap, f) > 0) {
        if (first) {
            first = FALSE;
            continue;
        }
        char **parts = g_strsplit_set(line, " \t\n", -1);
        int idx = 0;
        for (int i = 0; parts[i]; i++) {
            if (!parts[i][0])
                continue;
            if (idx == 2 && str_isdigit(parts[i]) && g_ascii_strtoull(parts[i], NULL, 10) > 0)
                active = TRUE;
            idx++;
        }
        g_strfreev(parts);
    }
    free(line);
    fclose(f);
    return active;
}

/* memory.reclaim of this process's cgroup, when that is a background's own
 * scope, the file can be written and there is swap to reclaim into; else NULL. */
static char *reclaim_file(const char *proc_cgroup, const char *cgroup_fs, const char *proc_swaps) {
    char *path = own_cgroup(proc_cgroup);
    if (!path)
        return NULL;
    const char *slash = strrchr(path, '/');
    const char *name = slash ? slash + 1 : path;
    if (!g_str_has_prefix(name, RECLAIM_SCOPE_PREFIX) || !g_str_has_suffix(name, ".scope")) {
        g_free(path);
        return NULL;
    }
    const char *rel = path;
    while (*rel == '/')
        rel++;
    char *target = g_build_filename(cgroup_fs ? cgroup_fs : "/sys/fs/cgroup", rel, "memory.reclaim", NULL);
    g_free(path);
    if (!is_regular_file(target) || access(target, W_OK) != 0 || !swap_active(proc_swaps)) {
        g_free(target);
        return NULL;
    }
    return target;
}

/* Only a background reclaims: not the selector's preview, a poster or the
 * screensaver, which are short-lived or in nobody's scope. */
static gboolean reclaim_wanted(gboolean preview, const char *placement, int argc, char **argv) {
    if (preview || g_strcmp0(placement, "background") != 0)
        return FALSE;
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "--poster") == 0)
            return FALSE;
    return TRUE;
}

/* Writes to memory.reclaim from a thread of its own: the write blocks while
 * the kernel compresses pages (50 to 900 ms), which the main loop and the
 * Wayland connection must never wait for. */
typedef struct {
    gboolean enabled;
    pthread_mutex_t lock;
    gboolean busy;
} CgroupReclaimer;

typedef struct {
    CgroupReclaimer *owner;
    long long amount;
} ReclaimJob;

static void *reclaimer_write(void *arg) {
    ReclaimJob *job = arg;
    /* Looked up again each time: never a cgroup this process moved to since. */
    char *target = reclaim_file(NULL, NULL, NULL);
    if (target) {
        int fd = open(target, O_WRONLY | O_CLOEXEC);
        if (fd >= 0) {
            char buf[32];
            int n = snprintf(buf, sizeof(buf), "%lld", job->amount);
            /* EAGAIN: the kernel found less to reclaim than was asked. */
            ssize_t ignored = write(fd, buf, (size_t)n);
            (void)ignored;
            close(fd);
        }
        g_free(target);
    }
    pthread_mutex_lock(&job->owner->lock);
    job->owner->busy = FALSE;
    pthread_mutex_unlock(&job->owner->lock);
    g_free(job);
    return NULL;
}

static void reclaimer_init(CgroupReclaimer *r) {
    pthread_mutex_init(&r->lock, NULL);
    r->busy = FALSE;
    char *target = reclaim_file(NULL, NULL, NULL);
    r->enabled = target != NULL;
    g_free(target);
}

/* Asks for `amount` bytes back; FALSE when off or one write is still going. */
static gboolean reclaimer_request(CgroupReclaimer *r, long long amount) {
    if (!r || !r->enabled)
        return FALSE;
    pthread_mutex_lock(&r->lock);
    if (r->busy) {
        pthread_mutex_unlock(&r->lock);
        return FALSE;
    }
    r->busy = TRUE;
    pthread_mutex_unlock(&r->lock);
    ReclaimJob *job = g_new0(ReclaimJob, 1);
    job->owner = r;
    job->amount = amount;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t tid;
    int rc = pthread_create(&tid, &attr, reclaimer_write, job);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        g_free(job);
        pthread_mutex_lock(&r->lock);
        r->busy = FALSE;
        pthread_mutex_unlock(&r->lock);
        return FALSE;
    }
    return TRUE;
}

/* =========================================================================
 * Settings parsers, slant clip
 * ========================================================================= */

/* 0 is auto: the display's own rate. */
static int parse_fps(const char *value) {
    char *v = str_strip_dup(value);
    int r = 0;
    if (str_isdigit(v) && strlen(v) < 10) {
        long n = atol(v);
        if (n >= 1 && n <= 240)
            r = (int)n;
    }
    g_free(v);
    return r;
}

static int parse_rest_fps(const char *value, int fallback) {
    if (!value)
        return fallback;
    char *v = str_strip_dup(value);
    int r = fallback;
    if (strcmp(v, "0") == 0)
        r = 0;
    else if (str_isdigit(v) && strlen(v) < 10) {
        long n = atol(v);
        if (n >= 1 && n <= 240)
            r = (int)n;
    }
    g_free(v);
    return r;
}

static double parse_refresh(const char *value) {
    const char *v = (value && *value) ? value : "0";
    char *t = str_strip_dup(v);
    char *end = NULL;
    double r = g_ascii_strtod(t, &end);
    gboolean ok = end && end != t && *end == '\0' && !isnan(r);
    g_free(t);
    if (!ok)
        return 0;
    return (r >= 1 && r <= 1000) ? r : 0;
}

typedef struct {
    gboolean is_auto;
    int steps;
} Resolution;

/* auto, auto+N or auto-N adapt below level N; a bare number fixes it. */
static Resolution parse_resolution(const char *value) {
    char *v = str_strip_dup((value && *value) ? value : "auto");
    Resolution r = {g_str_has_prefix(v, "auto"), 0};
    if (strcmp(v, "auto") != 0 && v[0] != '\0') {
        long steps = 0;
        if (py_int_parse(r.is_auto ? v + 4 : v, &steps))
            r.steps = (int)CLAMP(steps, -8, 8);
        else {
            r.is_auto = TRUE;
            r.steps = 0;
        }
    }
    g_free(v);
    return r;
}

/* The slice's slant in pixels after --preview; FALSE when this is no preview. */
static gboolean preview_skew(int argc, char **argv, int *out) {
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--preview") != 0)
            continue;
        long v = 0;
        *out = (i + 1 < argc && py_int_parse(argv[i + 1], &v)) ? (int)CLAMP(v, -200, 200) : 0;
        return TRUE;
    }
    return FALSE;
}

/* The slice's shape as a clip-path, inset so the carousel's border shows around it. */
static char *slice_clip(int skew) {
    int k = abs(skew), inset = 2;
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

/* =========================================================================
 * colors.toml: the top-level string values, as tomllib gives them
 * ========================================================================= */

static gboolean toml_bare_key_char(char c) {
    return g_ascii_isalnum(c) || c == '_' || c == '-';
}

/* Parses one TOML basic ("...") or literal ('...') string at *p; NULL when it
 * is no string or is malformed (*bad set for malformed). */
static char *toml_string(const char **pp, gboolean *bad) {
    const char *p = *pp;
    char q = *p;
    if (q != '"' && q != '\'')
        return NULL;
    if (p[1] == q && p[2] == q) /* multi-line strings: not a theme color */
        return NULL;
    p++;
    GString *out = g_string_new(NULL);
    while (*p && *p != q) {
        if (q == '"' && *p == '\\') {
            p++;
            switch (*p) {
            case 'b': g_string_append_c(out, '\b'); break;
            case 't': g_string_append_c(out, '\t'); break;
            case 'n': g_string_append_c(out, '\n'); break;
            case 'f': g_string_append_c(out, '\f'); break;
            case 'r': g_string_append_c(out, '\r'); break;
            case 'e': g_string_append_c(out, '\x1b'); break;
            case '"': g_string_append_c(out, '"'); break;
            case '\\': g_string_append_c(out, '\\'); break;
            case 'u':
            case 'U': {
                int n = (*p == 'u') ? 4 : 8;
                gunichar cp = 0;
                for (int i = 1; i <= n; i++) {
                    int x = g_ascii_xdigit_value(p[i]);
                    if (x < 0) {
                        *bad = TRUE;
                        g_string_free(out, TRUE);
                        return NULL;
                    }
                    cp = cp * 16 + (gunichar)x;
                }
                if (!g_unichar_validate(cp)) {
                    *bad = TRUE;
                    g_string_free(out, TRUE);
                    return NULL;
                }
                g_string_append_unichar(out, cp);
                p += n;
                break;
            }
            default:
                *bad = TRUE;
                g_string_free(out, TRUE);
                return NULL;
            }
            p++;
            continue;
        }
        if ((unsigned char)*p < 0x20 && *p != '\t') {
            *bad = TRUE;
            g_string_free(out, TRUE);
            return NULL;
        }
        g_string_append_c(out, *p++);
    }
    if (*p != q) {
        *bad = TRUE;
        g_string_free(out, TRUE);
        return NULL;
    }
    *pp = p + 1;
    return g_string_free(out, FALSE);
}

/* {key: value} for the top-level keys whose values are strings; {} when the
 * file is missing or not TOML (a repeated key, a broken string). */
static JVal *parse_theme_toml(const char *path) {
    JVal *obj = jv_new(J_OBJ);
    char *text = read_text_file(path, NULL);
    if (!text)
        return obj;
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    gboolean in_table = FALSE, bad = FALSE;
    char **lines = g_strsplit(text, "\n", -1);
    for (int i = 0; lines[i] && !bad; i++) {
        char *line = g_strstrip(lines[i]);
        if (!line[0] || line[0] == '#')
            continue;
        if (line[0] == '[') {
            in_table = TRUE;
            continue;
        }
        if (in_table)
            continue;
        /* The key: bare, or one quoted string; a dotted key makes a table. */
        const char *p = line;
        char *key = NULL;
        if (*p == '"' || *p == '\'') {
            key = toml_string(&p, &bad);
            if (!key)
                continue;
        } else {
            const char *s = p;
            while (toml_bare_key_char(*p))
                p++;
            if (p == s)
                continue;
            key = g_strndup(s, (gsize)(p - s));
        }
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p != '=') {
            g_free(key);
            continue; /* dotted keys, array continuation lines */
        }
        p++;
        while (*p == ' ' || *p == '\t')
            p++;
        if (g_hash_table_contains(seen, key)) {
            bad = TRUE;
            g_free(key);
            break;
        }
        g_hash_table_add(seen, g_strdup(key));
        char *value = toml_string(&p, &bad);
        if (value) {
            while (*p == ' ' || *p == '\t')
                p++;
            if (*p == '\0' || *p == '#')
                jv_set(obj, key, jv_str(value));
            else
                bad = TRUE;
            g_free(value);
        }
        g_free(key);
    }
    g_strfreev(lines);
    g_hash_table_destroy(seen);
    g_free(text);
    if (bad) {
        jv_free(obj);
        obj = jv_new(J_OBJ);
    }
    return obj;
}

/* =========================================================================
 * Power: chargers, battery, platform profile
 * ========================================================================= */

static char *read_stripped(const char *path) {
    char *text = read_text_file(path, NULL);
    if (!text)
        return NULL;
    return g_strstrip(text);
}

static gboolean has_charger(const char *supplies) {
    DIR *d = opendir(supplies);
    if (!d)
        return FALSE;
    gboolean found = FALSE;
    struct dirent *ent;
    while (!found && (ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        char *p = g_build_filename(supplies, ent->d_name, "type", NULL);
        char *type = read_stripped(p);
        g_free(p);
        if (!type)
            break; /* Python's any() stops at the OSError: False */
        found = strcmp(type, "Mains") == 0;
        g_free(type);
    }
    closedir(d);
    return found;
}

/* As the supervisor decides it: a charger, and none of them online. */
static gboolean on_battery(const char *supplies) {
    DIR *d = opendir(supplies);
    if (!d)
        return FALSE;
    gboolean mains = FALSE, online = FALSE;
    struct dirent *ent;
    while (!online && (ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        char *tp = g_build_filename(supplies, ent->d_name, "type", NULL);
        char *type = read_stripped(tp);
        g_free(tp);
        if (!type || strcmp(type, "Mains") != 0) {
            g_free(type);
            continue;
        }
        g_free(type);
        mains = TRUE;
        char *op = g_build_filename(supplies, ent->d_name, "online", NULL);
        char *on = read_stripped(op);
        g_free(op);
        if (on && strcmp(on, "1") == 0)
            online = TRUE;
        g_free(on);
    }
    closedir(d);
    return online ? FALSE : mains;
}

static char *resolve_platform_profile_path(void) {
    const char *override = env_get("OMARCHY_AMBIENT_PLATFORM_PROFILE");
    if (override)
        return override[0] ? g_strdup(override) : NULL;
    if (env_nonempty("OMARCHY_AMBIENT_POWER_SUPPLIES"))
        return g_build_filename(POWER_SUPPLIES, "platform_profile", NULL);
    return g_strdup("/sys/firmware/acpi/platform_profile");
}

/* The profile's name, lowercased; NULL when there is none. */
static char *read_platform_profile(const char *path) {
    if (!path)
        return NULL;
    char *v = read_stripped(path);
    if (!v)
        return NULL;
    if (!v[0]) {
        g_free(v);
        return NULL;
    }
    char *lower = g_ascii_strdown(v, -1);
    g_free(v);
    return lower;
}

static gboolean profile_is_saver(const char *profile) {
    return profile && (strcmp(profile, "low-power") == 0 || strcmp(profile, "power-saver") == 0);
}

/* =========================================================================
 * Serving: a file under the scene's directory, or the shared library
 * ========================================================================= */

static gboolean path_within(const char *target, const char *root) {
    size_t n = strlen(root);
    while (n > 1 && root[n - 1] == '/')
        n--;
    if (n == 1 && root[0] == '/')
        return target[0] == '/';
    return strncmp(target, root, n) == 0 && (target[n] == '\0' || target[n] == '/');
}

/* Path.resolve(): realpath when the path exists, else the path made absolute. */
static char *resolve_path(const char *path) {
    char *real = realpath(path, NULL);
    if (real) {
        char *out = g_strdup(real);
        free(real);
        return out;
    }
    return g_canonicalize_filename(path, NULL);
}

/* scene_host.py Scene.resolve(): nothing outside the scene's directory, the
 * bundled library or web/svg-stage.html, links included. */
static char *resolve_scene_file(const char *root, const char *here, const char *lib, const char *relative) {
    if (!relative || strlen(relative) != strnlen(relative, PATH_MAX))
        return NULL;
    if (strcmp(relative, "_ambient/svg-stage.html") == 0) {
        char *cand = g_build_filename(here, "svg-stage.html", NULL);
        char *stage = realpath(cand, NULL);
        g_free(cand);
        if (!stage)
            return NULL;
        char *out = is_regular_file(stage) ? g_strdup(stage) : NULL;
        free(stage);
        return out;
    }
    char *base;
    if (g_str_has_prefix(relative, "_ambient/")) {
        base = resolve_path(lib);
        relative += strlen("_ambient/");
    } else {
        base = g_strdup(root);
    }
    char *joined = (relative[0] == '/') ? g_strdup(relative) : g_build_filename(base, relative, NULL);
    char *target = realpath(joined, NULL);
    g_free(joined);
    char *out = NULL;
    if (target && path_within(target, base) && is_regular_file(target))
        out = g_strdup(target);
    free(target);
    g_free(base);
    return out;
}

/* urllib.parse.unquote(path).lstrip('/') or 'index.html'; NULL for a NUL byte. */
static char *request_relative(const char *raw) {
    char *unq = g_uri_unescape_string(raw && *raw ? raw : "/", NULL);
    if (!unq)
        return NULL;
    const char *p = unq;
    while (*p == '/')
        p++;
    char *rel = g_strdup(*p ? p : "index.html");
    g_free(unq);
    return rel;
}

static const char *guess_mime_type(const char *path) {
    static const struct {
        const char *ext;
        const char *type;
    } table[] = {
        {".html", "text/html"}, {".htm", "text/html"}, {".js", "text/javascript"},
        {".mjs", "text/javascript"}, {".css", "text/css"}, {".json", "application/json"},
        {".wasm", "application/wasm"}, {".svg", "image/svg+xml"}, {".png", "image/png"},
        {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".webp", "image/webp"},
        {".avif", "image/avif"}, {".gif", "image/gif"}, {".ico", "image/vnd.microsoft.icon"},
        {".bmp", "image/bmp"}, {".glb", "model/gltf-binary"}, {".gltf", "model/gltf+json"},
        {".ktx2", "image/ktx2"}, {".glsl", "text/plain"}, {".vert", "text/plain"},
        {".frag", "text/plain"}, {".wgsl", "text/plain"}, {".txt", "text/plain"},
        {".xml", "text/xml"}, {".csv", "text/csv"}, {".woff2", "font/woff2"},
        {".woff", "font/woff"}, {".ttf", "font/ttf"}, {".otf", "font/otf"},
        {".mp4", "video/mp4"}, {".webm", "video/webm"}, {".mp3", "audio/mpeg"},
        {".ogg", "audio/ogg"}, {".wav", "audio/x-wav"}, {".bin", "application/octet-stream"},
    };
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *dot = strrchr(base, '.');
    if (dot)
        for (size_t i = 0; i < G_N_ELEMENTS(table); i++)
            if (g_ascii_strcasecmp(dot, table[i].ext) == 0)
                return table[i].type;
    return "application/octet-stream";
}

/* =========================================================================
 * GpuMeter: zero-fork sysfs GPU busy % (Intel RC6, AMD busy%, Apple AGX busy_ns)
 * ========================================================================= */

typedef enum { GPU_NONE = 0, GPU_RC6, GPU_BUSY_PERCENT, GPU_AGX_BUSY_NS } GpuKind;

typedef struct {
    GpuKind kind;
    char *paths[4];
    int n_paths;
    gboolean ever_advanced;
    double baseline;
    gboolean has_prev_val;
    uint64_t prev_val;
    gboolean has_prev_t;
    double prev_t;
} GpuMeter;

static gboolean read_uint(const char *path, uint64_t *out) {
    char *v = read_stripped(path);
    if (!v)
        return FALSE;
    gboolean ok = str_isdigit(v) && strlen(v) < 20;
    if (ok)
        *out = g_ascii_strtoull(v, NULL, 10);
    g_free(v);
    return ok;
}

static gboolean parse_agx_busy_ns(const char *text, uint64_t *out) {
    gboolean ok = FALSE;
    char **lines = g_strsplit(text ? text : "", "\n", -1);
    for (int i = 0; lines[i] && !ok; i++) {
        char *line = g_strstrip(lines[i]);
        if (!g_str_has_prefix(line, "busy_ns"))
            continue;
        const char *tail = line + 7;
        if (!*tail || !strchr(":= \t", *tail))
            continue;
        while (*tail && strchr(":= \t", *tail))
            tail++;
        const char *end = tail;
        while (*end && !g_ascii_isspace(*end))
            end++;
        char *token = g_strndup(tail, (gsize)(end - tail));
        if (str_isdigit(token) && strlen(token) < 20) {
            *out = g_ascii_strtoull(token, NULL, 10);
            ok = TRUE;
        }
        g_free(token);
    }
    g_strfreev(lines);
    return ok;
}

static gboolean read_agx_busy_ns(const char *path, uint64_t *out) {
    char *text = read_text_file(path, NULL);
    if (!text)
        return FALSE;
    gboolean ok = parse_agx_busy_ns(text, out);
    g_free(text);
    return ok;
}

static void gpu_meter_init(GpuMeter *m, const char *drm_root) {
    memset(m, 0, sizeof(*m));
    DIR *d = opendir(drm_root);
    if (!d)
        return;
    GPtrArray *cards = g_ptr_array_new_with_free_func(g_free);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL)
        if (g_str_has_prefix(ent->d_name, "card") && str_isdigit(ent->d_name + 4))
            g_ptr_array_add(cards, g_strdup(ent->d_name));
    closedir(d);
    g_ptr_array_sort_values(cards, (GCompareFunc)g_strcmp0);
    uint64_t dummy;
    for (guint ci = 0; ci < cards->len && m->kind == GPU_NONE; ci++) {
        char *card = g_build_filename(drm_root, (const char *)g_ptr_array_index(cards, ci), NULL);
        for (size_t di = 0; di < G_N_ELEMENTS(IDLE_RESIDENCY_DIRS) && m->kind == GPU_NONE; di++) {
            int count = 0;
            for (size_t fi = 0; fi < G_N_ELEMENTS(IDLE_RESIDENCY_FILES); fi++) {
                char *p = g_build_filename(card, IDLE_RESIDENCY_DIRS[di], IDLE_RESIDENCY_FILES[fi], NULL);
                if (read_uint(p, &dummy))
                    m->paths[count++] = p;
                else
                    g_free(p);
            }
            if (count) {
                m->kind = GPU_RC6;
                m->n_paths = count;
                break;
            }
            char *idle = g_build_filename(card, IDLE_RESIDENCY_DIRS[di], "idle_residency_ms", NULL);
            if (read_uint(idle, &dummy)) {
                m->kind = GPU_RC6;
                m->paths[0] = idle;
                m->n_paths = 1;
                break;
            }
            g_free(idle);
        }
        if (m->kind == GPU_NONE) {
            char *busy = g_build_filename(card, "device/gpu_busy_percent", NULL);
            if (read_uint(busy, &dummy)) {
                m->kind = GPU_BUSY_PERCENT;
                m->paths[0] = busy;
                m->n_paths = 1;
            } else {
                g_free(busy);
                char *agx = g_build_filename(card, "device/agx_stats", NULL);
                if (read_agx_busy_ns(agx, &dummy)) {
                    m->kind = GPU_AGX_BUSY_NS;
                    m->paths[0] = agx;
                    m->n_paths = 1;
                } else {
                    g_free(agx);
                }
            }
        }
        g_free(card);
    }
    g_ptr_array_free(cards, TRUE);
}

static void gpu_meter_clear(GpuMeter *m) {
    for (int i = 0; i < m->n_paths; i++)
        g_free(m->paths[i]);
    memset(m, 0, sizeof(*m));
}

static gboolean gpu_meter_rc6_sum(GpuMeter *m, uint64_t *out) {
    uint64_t total = 0, v;
    for (int i = 0; i < m->n_paths; i++) {
        if (!read_uint(m->paths[i], &v))
            return FALSE;
        total += v;
    }
    *out = total;
    return TRUE;
}

static double gpu_meter_set_baseline(GpuMeter *m, double raw) {
    m->baseline = CLAMP(raw, 0.0, GOVERNOR_MAX_GPU_BASELINE);
    return m->baseline;
}

static void gpu_meter_prime(GpuMeter *m, double now) {
    if (m->kind == GPU_RC6)
        m->has_prev_val = gpu_meter_rc6_sum(m, &m->prev_val);
    else if (m->kind == GPU_AGX_BUSY_NS)
        m->has_prev_val = read_agx_busy_ns(m->paths[0], &m->prev_val);
    else
        m->has_prev_val = FALSE;
    m->prev_t = now;
    m->has_prev_t = TRUE;
}

static gboolean gpu_meter_raw_sample(GpuMeter *m, double now, double *out) {
    uint64_t v;
    if (m->kind == GPU_NONE)
        return FALSE;
    if (m->kind == GPU_BUSY_PERCENT) {
        gboolean ok = read_uint(m->paths[0], &v);
        m->prev_t = now;
        m->has_prev_t = TRUE;
        if (!ok)
            return FALSE;
        *out = CLAMP((double)v, 0.0, 100.0);
        return TRUE;
    }
    gboolean ok = (m->kind == GPU_RC6) ? gpu_meter_rc6_sum(m, &v) : read_agx_busy_ns(m->paths[0], &v);
    if (!ok)
        return FALSE;
    if (!m->has_prev_val || !m->has_prev_t) {
        m->prev_val = v;
        m->prev_t = now;
        m->has_prev_val = m->has_prev_t = TRUE;
        return FALSE;
    }
    double dt = now - m->prev_t;
    int64_t delta = (int64_t)(v - m->prev_val);
    m->prev_val = v;
    m->prev_t = now;
    if (m->kind == GPU_RC6) {
        double dt_ms = dt * 1000.0;
        if (dt_ms <= 0.0 || delta < 0)
            return FALSE;
        if (delta > 0)
            m->ever_advanced = TRUE;
        if (!m->ever_advanced)
            return FALSE;
        *out = CLAMP((1.0 - (double)delta / dt_ms) * 100.0, 0.0, 100.0);
        return TRUE;
    }
    double dt_ns = dt * 1e9;
    if (dt_ns <= 0.0 || delta < 0)
        return FALSE;
    *out = CLAMP(((double)delta / dt_ns) * 100.0, 0.0, 100.0);
    return TRUE;
}

static double gpu_meter_calibrate_from_rest(GpuMeter *m, double now) {
    if (m->has_prev_t && (now - m->prev_t) >= 0.25) {
        double raw;
        if (gpu_meter_raw_sample(m, now, &raw))
            gpu_meter_set_baseline(m, raw);
    } else {
        gpu_meter_prime(m, now);
    }
    return m->baseline;
}

static gboolean gpu_meter_sample(GpuMeter *m, double now, double *out) {
    double raw;
    if (!gpu_meter_raw_sample(m, now, &raw))
        return FALSE;
    *out = CLAMP(MAX(raw * 0.2, raw - m->baseline), 0.0, 100.0);
    return TRUE;
}

/* =========================================================================
 * ProcCpuMeter: zero-fork /proc/<pid>/stat CPU % (1-core scale), this host +
 * its WebKitWebProcess
 * ========================================================================= */

typedef struct {
    pid_t root_pid;
    char *proc_root;
    double clk_tck;
    GArray *web_pids;
    GHashTable *prev_ticks; /* pid -> uint64 ticks (boxed) */
    gboolean has_prev_t;
    double prev_t;
} ProcCpuMeter;

/* (comm, ppid, utime + stime) from /proc/<pid>/stat. */
static gboolean read_pid_stat(const char *proc_root, pid_t pid, char **comm, pid_t *ppid, uint64_t *ticks) {
    char *path = g_strdup_printf("%s/%d/stat", proc_root, (int)pid);
    char *text = read_text_file(path, NULL);
    g_free(path);
    if (!text)
        return FALSE;
    char *l = strchr(text, '(');
    char *r = strrchr(text, ')');
    gboolean ok = FALSE;
    if (l && r && r > l && r[1] != '\0') {
        char **fields = g_strsplit_set(r + 2, " \t\n", -1);
        GPtrArray *f = g_ptr_array_new();
        for (int i = 0; fields[i]; i++)
            if (fields[i][0])
                g_ptr_array_add(f, fields[i]);
        if (f->len >= 13) {
            long pp, ut, st;
            if (py_int_parse(g_ptr_array_index(f, 1), &pp) && py_int_parse(g_ptr_array_index(f, 11), &ut) &&
                py_int_parse(g_ptr_array_index(f, 12), &st)) {
                if (comm)
                    *comm = g_strndup(l + 1, (gsize)(r - l - 1));
                if (ppid)
                    *ppid = (pid_t)pp;
                if (ticks)
                    *ticks = (uint64_t)(ut + st);
                ok = TRUE;
            }
        }
        g_ptr_array_free(f, TRUE);
        g_strfreev(fields);
    }
    g_free(text);
    return ok;
}

static gboolean is_web_comm(const char *comm) { return g_str_has_prefix(comm, "WebKitWeb"); }

static void ticks_put(GHashTable *t, pid_t pid, uint64_t v) {
    uint64_t *box = g_new(uint64_t, 1);
    *box = v;
    g_hash_table_insert(t, GINT_TO_POINTER((int)pid), box);
}

/* A web process: put its ticks and remember it. */
static void cpu_meter_try_web(ProcCpuMeter *m, GHashTable *ticks, GArray *kept, pid_t pid) {
    char *comm = NULL;
    uint64_t t;
    if (read_pid_stat(m->proc_root, pid, &comm, NULL, &t) && is_web_comm(comm)) {
        ticks_put(ticks, pid, t);
        g_array_append_val(kept, pid);
    }
    g_free(comm);
}

static GArray *read_children_file(const char *proc_root, pid_t pid) {
    char *path = g_strdup_printf("%s/%d/task/%d/children", proc_root, (int)pid, (int)pid);
    char *text = read_text_file(path, NULL);
    g_free(path);
    if (!text)
        return NULL;
    GArray *out = g_array_new(FALSE, FALSE, sizeof(pid_t));
    char **toks = g_strsplit_set(text, " \t\n", -1);
    for (int i = 0; toks[i]; i++) {
        if (str_isdigit(toks[i])) {
            pid_t p = (pid_t)atoi(toks[i]);
            g_array_append_val(out, p);
        }
    }
    g_strfreev(toks);
    g_free(text);
    return out;
}

static GHashTable *cpu_meter_collect(ProcCpuMeter *m) {
    GHashTable *ticks = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    uint64_t root_t;
    if (!read_pid_stat(m->proc_root, m->root_pid, NULL, NULL, &root_t))
        return ticks;
    ticks_put(ticks, m->root_pid, root_t);
    GArray *kept = g_array_new(FALSE, FALSE, sizeof(pid_t));
    for (guint i = 0; i < m->web_pids->len; i++)
        cpu_meter_try_web(m, ticks, kept, g_array_index(m->web_pids, pid_t, i));
    if (kept->len) {
        g_array_free(m->web_pids, TRUE);
        m->web_pids = kept;
        return ticks;
    }
    GArray *direct = read_children_file(m->proc_root, m->root_pid);
    if (direct) {
        for (guint i = 0; i < direct->len; i++) {
            pid_t cpid = g_array_index(direct, pid_t, i);
            char *comm = NULL;
            uint64_t t;
            if (!read_pid_stat(m->proc_root, cpid, &comm, NULL, &t)) {
                g_free(comm);
                continue;
            }
            if (is_web_comm(comm)) {
                ticks_put(ticks, cpid, t);
                g_array_append_val(kept, cpid);
            } else {
                GArray *grand = read_children_file(m->proc_root, cpid);
                for (guint j = 0; grand && j < grand->len; j++)
                    cpu_meter_try_web(m, ticks, kept, g_array_index(grand, pid_t, j));
                if (grand)
                    g_array_free(grand, TRUE);
            }
            g_free(comm);
        }
        g_array_free(direct, TRUE);
    } else {
        /* No children file: every process whose parent or grandparent is us. */
        GHashTable *ppids = g_hash_table_new(g_direct_hash, g_direct_equal);
        GHashTable *comms = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
        GHashTable *pticks = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
        DIR *d = opendir(m->proc_root);
        struct dirent *ent;
        while (d && (ent = readdir(d)) != NULL) {
            if (!str_isdigit(ent->d_name))
                continue;
            pid_t pid = (pid_t)atoi(ent->d_name);
            if (pid == m->root_pid)
                continue;
            char *comm = NULL;
            pid_t pp;
            uint64_t t;
            if (read_pid_stat(m->proc_root, pid, &comm, &pp, &t)) {
                g_hash_table_insert(ppids, GINT_TO_POINTER((int)pid), GINT_TO_POINTER((int)pp));
                g_hash_table_insert(comms, GINT_TO_POINTER((int)pid), comm);
                ticks_put(pticks, pid, t);
            } else {
                g_free(comm);
            }
        }
        if (d)
            closedir(d);
        GHashTableIter it;
        gpointer k, v;
        g_hash_table_iter_init(&it, ppids);
        while (g_hash_table_iter_next(&it, &k, &v)) {
            int pp = GPOINTER_TO_INT(v);
            gboolean child = pp == (int)m->root_pid;
            gboolean grandchild = !child && g_hash_table_contains(ppids, GINT_TO_POINTER(pp)) &&
                                  GPOINTER_TO_INT(g_hash_table_lookup(ppids, GINT_TO_POINTER(pp))) == (int)m->root_pid;
            if ((child || grandchild) && is_web_comm(g_hash_table_lookup(comms, k))) {
                pid_t pid = (pid_t)GPOINTER_TO_INT(k);
                ticks_put(ticks, pid, *(uint64_t *)g_hash_table_lookup(pticks, k));
                g_array_append_val(kept, pid);
            }
        }
        g_hash_table_destroy(ppids);
        g_hash_table_destroy(comms);
        g_hash_table_destroy(pticks);
    }
    g_array_free(m->web_pids, TRUE);
    m->web_pids = kept;
    return ticks;
}

static void cpu_meter_init(ProcCpuMeter *m, pid_t root_pid, const char *proc_root, double clk_tck) {
    memset(m, 0, sizeof(*m));
    m->root_pid = root_pid;
    m->proc_root = g_strdup(proc_root);
    m->clk_tck = clk_tck > 0 ? clk_tck : 100.0;
    m->web_pids = g_array_new(FALSE, FALSE, sizeof(pid_t));
}

static void cpu_meter_clear(ProcCpuMeter *m) {
    if (m->prev_ticks)
        g_hash_table_destroy(m->prev_ticks);
    if (m->web_pids)
        g_array_free(m->web_pids, TRUE);
    g_free(m->proc_root);
    memset(m, 0, sizeof(*m));
}

static void cpu_meter_prime(ProcCpuMeter *m, double now) {
    if (m->prev_ticks)
        g_hash_table_destroy(m->prev_ticks);
    m->prev_ticks = cpu_meter_collect(m);
    m->prev_t = now;
    m->has_prev_t = TRUE;
}

static gboolean cpu_meter_sample(ProcCpuMeter *m, double now, double *out) {
    GHashTable *curr = cpu_meter_collect(m);
    if (!m->has_prev_t || !m->prev_ticks || g_hash_table_size(m->prev_ticks) == 0) {
        if (m->prev_ticks)
            g_hash_table_destroy(m->prev_ticks);
        m->prev_ticks = curr;
        m->prev_t = now;
        m->has_prev_t = TRUE;
        return FALSE;
    }
    double dt = now - m->prev_t;
    GHashTable *prev = m->prev_ticks;
    m->prev_ticks = curr;
    m->prev_t = now;
    gboolean ok = FALSE;
    if (dt > 0.0 && g_hash_table_size(curr) > 0) {
        uint64_t delta = 0;
        gboolean matched = FALSE, negative = FALSE;
        GHashTableIter it;
        gpointer k, v;
        g_hash_table_iter_init(&it, curr);
        while (g_hash_table_iter_next(&it, &k, &v)) {
            uint64_t *pv = g_hash_table_lookup(prev, k);
            if (!pv)
                continue;
            if (*(uint64_t *)v < *pv) {
                negative = TRUE;
                break;
            }
            delta += *(uint64_t *)v - *pv;
            matched = TRUE;
        }
        if (!negative && matched) {
            *out = MAX(0.0, (((double)delta / m->clk_tck) / dt) * 100.0);
            ok = TRUE;
        }
    }
    g_hash_table_destroy(prev);
    return ok;
}

/* =========================================================================
 * The scene
 * ========================================================================= */

typedef struct Scene {
    int status;
    int errors;
    gboolean preview;
    int skew;
    char *placement;
    char *output;
    gboolean energy_saver;
    int fps;
    int rest_fps;
    char *resolution_setting;
    JVal *learned;
    gboolean learned_dirty;
    guint learned_timer;
    JVal *learned_written;
    double learned_written_at;
    gboolean watch_battery;
    gboolean battery;
    gboolean power_saver;
    GDBusProxy *power_profiles;
    gboolean cursor_over_window;
    gboolean occluded;
    double visible_pct;
    guint budget_down_timer;
    int hypr_fd;
    guint hypr_watch;
    GByteArray *hypr_buf;
    guint hypr_debounce;
    gboolean hypr_query_inflight;
    gboolean hypr_query_pending;
    guint governor_timer;
    int governor_clean_ticks;
    int governor_gpu_over_ticks;
    gboolean has_rest_since;
    double rest_since;
    gboolean window_shown;
    guint show_timer;
    guint occluded_hide_timer;
    gboolean view_hidden;
    guint cold_reclaim_timer;
    gboolean cold_reclaim_asked;
    guint occluded_reclaim_timer;
    double occluded_reclaim_due;
    CgroupReclaimer *reclaimer;
    gboolean sysfs_platform_profile;
    GpuMeter *gpu_meter;
    ProcCpuMeter *cpu_meter;
    int auto_fps;
    int active_pixel_budget;
    double refresh;
    JVal *theme;
    char *bg_hex;
    /* GTK / WebKit */
    WebKitWebView *view;
    GtkWidget *window;
    WebKitUserContentManager *content;
    GtkCssProvider *css;
    GFileMonitor *counter_monitor;
    GFileMonitor *profile_monitor;
    GDBusProxy *upower;
    guint battery_poll;
    int inotify_fd;
    int wd_state;
    int wd_theme;
    guint inotify_watch;
    guint theme_debounce;
    guint stdin_watch;
    char *start_uri;
    gboolean vibes;
    gboolean in_main;
    gboolean quitting;
    char *runtime_js;
} Scene;

static void scene_quit(Scene *s, int status);
static void scene_tell(Scene *s, JVal *message);
static void scene_flush_learned(Scene *s);

static gboolean counter_exists(void) { return path_exists(COUNTER); }

/* ---- pure state: frame rate, pixel budget, governor levels ---- */

static gboolean scene_is_resting(const Scene *s) { return s->energy_saver ? s->cursor_over_window : FALSE; }

static gboolean scene_is_occluded(const Scene *s) { return s->occluded; }

static int scene_effective_fps(const Scene *s) {
    int cap = s->fps;
    if (!cap && !s->preview)
        cap = s->auto_fps;
#define LIMIT(rate) (cap = cap ? MIN(cap, (rate)) : (rate))
    if (s->energy_saver) {
        if (s->battery)
            LIMIT(BATTERY_FPS);
        if (s->power_saver)
            LIMIT(s->battery ? POWER_SAVER_BATTERY_FPS : POWER_SAVER_FPS);
        if (s->cursor_over_window && s->rest_fps > 0)
            LIMIT(s->battery ? MIN(s->rest_fps, REST_BATTERY_FPS) : s->rest_fps);
    }
#undef LIMIT
    return cap;
}

static int scene_target_pixel_budget(const Scene *s) {
    if (!s->energy_saver)
        return MIN(PIXEL_BUDGET_HIGH, RAM_PROFILE.pixel_budget_ac);
    int budget;
    if (s->visible_pct > 50.0)
        budget = PIXEL_BUDGET_HIGH;
    else if (s->visible_pct > 20.0)
        budget = PIXEL_BUDGET_MID;
    else
        budget = PIXEL_BUDGET_LOW;
    budget = MIN(budget, RAM_PROFILE.pixel_budget_ac);
    if (s->battery || s->power_saver)
        budget = MIN(budget, PIXEL_BUDGET_MID);
    if (!s->fps && !s->preview && s->auto_fps <= GOVERNOR_LOW_BUDGET_FPS)
        budget = MIN(budget, PIXEL_BUDGET_LOW);
    return budget;
}

/* The governor's levels at or under the RAM profile's AC rate and the display's refresh. */
static int scene_allowed_levels(const Scene *s, int out[N_GOVERNOR_LEVELS]) {
    int top = RAM_PROFILE.auto_ac_fps;
    if (s->refresh > 0) {
        int by_refresh = -1;
        for (int i = 0; i < N_GOVERNOR_LEVELS; i++)
            if (GOVERNOR_LEVELS[i] <= s->refresh * 1.02)
                by_refresh = GOVERNOR_LEVELS[i];
        top = MIN(top, by_refresh > 0 ? by_refresh : GOVERNOR_LEVELS[0]);
    }
    int n = 0;
    for (int i = 0; i < N_GOVERNOR_LEVELS; i++)
        if (GOVERNOR_LEVELS[i] <= top)
            out[n++] = GOVERNOR_LEVELS[i];
    if (!n)
        out[n++] = MIN(GOVERNOR_LEVELS[0], top);
    return n;
}

static int scene_initial_auto_fps(const Scene *s) {
    int levels[N_GOVERNOR_LEVELS];
    int n = scene_allowed_levels(s, levels);
    double learned_fps;
    if (jv_is_number(jv_get(s->learned, "fps"), &learned_fps) && learned_fps > 0) {
        int below = -1;
        for (int i = 0; i < n; i++)
            if (levels[i] <= (int)learned_fps)
                below = levels[i];
        return below > 0 ? below : levels[0];
    }
    return levels[n - 1];
}

/* ---- the pixel budget, with a hysteresis on the way down ---- */

static gboolean on_budget_down(gpointer data) {
    Scene *s = data;
    s->budget_down_timer = 0;
    int target = scene_target_pixel_budget(s);
    if (target < s->active_pixel_budget) {
        s->active_pixel_budget = target;
        JVal *m = jv_new(J_OBJ);
        jv_set(m, "pixelBudget", jv_int(target));
        scene_tell(s, m);
    }
    return G_SOURCE_REMOVE;
}

static void clear_source(guint *id) {
    if (*id) {
        g_source_remove(*id);
        *id = 0;
    }
}

static gboolean scene_sync_pixel_budget(Scene *s, gboolean immediate_down) {
    int target = scene_target_pixel_budget(s);
    if (target > s->active_pixel_budget || (immediate_down && target < s->active_pixel_budget)) {
        clear_source(&s->budget_down_timer);
        s->active_pixel_budget = target;
        return TRUE;
    }
    if (target == s->active_pixel_budget) {
        clear_source(&s->budget_down_timer);
        return FALSE;
    }
    if (!s->budget_down_timer)
        s->budget_down_timer = g_timeout_add(PIXEL_BUDGET_DOWN_HYSTERESIS_MS, on_budget_down, s);
    return FALSE;
}

/* ---- talking to runtime.js ---- */

static void scene_tell(Scene *s, JVal *message) {
    if (s->view) {
        char *json = json_dumps(message);
        char *script = g_strdup_printf("window.__ambientHost && __ambientHost(%s)", json);
        webkit_web_view_evaluate_javascript(s->view, script, -1, NULL, NULL, NULL, NULL, NULL);
        g_free(script);
        g_free(json);
    }
    jv_free(message);
}

static void scene_tell_power(Scene *s) {
    JVal *m = jv_new(J_OBJ);
    jv_set(m, "powerSaver", jv_bool(s->power_saver));
    jv_set(m, "fps", jv_int(scene_effective_fps(s)));
    jv_set(m, "pixelBudget", jv_int(s->active_pixel_budget));
    scene_tell(s, m);
}

static int learned_level(const Scene *s) {
    const JVal *lv = jv_get(s->learned, "level");
    if (!lv)
        return 0;
    /* str(level).lstrip('-').isdigit(): an int, never a float or a bool. */
    if (lv->t == J_NUM && lv->is_int)
        return (int)lv->n;
    if (lv->t == J_STR) {
        const char *p = lv->s;
        while (*p == '-')
            p++;
        return str_isdigit(p) ? atoi(lv->s) : 0;
    }
    return 0;
}

/* True when running a finished Game Vibes or Arcade HTML/WebGL game in player mode. */
static gboolean is_vibes_mode(void) {
    const char *mode = env_nonempty("OMARCHY_AMBIENT_WEB_MODE");
    if (mode && strcmp(mode, "vibes") == 0)
        return TRUE;
    const char *sv = setting("vibes");
    return sv && (strcmp(sv, "1") == 0 || strcmp(sv, "true") == 0 || strcmp(sv, "yes") == 0);
}

/* Check for system GStreamer autoaudiosink (gst-plugins-good). */
static gboolean has_system_autoaudiosink(void) {
    static const char *const paths[] = {
        "/usr/lib/gstreamer-1.0/libgstautodetect.so",
        "/usr/lib64/gstreamer-1.0/libgstautodetect.so",
        "/usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstautodetect.so",
        "/usr/lib/x86_64-linux-gnu/gstreamer-1.0/libgstautodetect.so",
    };
    for (size_t i = 0; i < G_N_ELEMENTS(paths); i++)
        if (access(paths[i], R_OK) == 0)
            return TRUE;
    return FALSE;
}

static gboolean has_system_pipewiresink(void) {
    static const char *const paths[] = {
        "/usr/lib/gstreamer-1.0/libgstpipewire.so",
        "/usr/lib64/gstreamer-1.0/libgstpipewire.so",
        "/usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstpipewire.so",
        "/usr/lib/x86_64-linux-gnu/gstreamer-1.0/libgstpipewire.so",
    };
    for (size_t i = 0; i < G_N_ELEMENTS(paths); i++)
        if (access(paths[i], R_OK) == 0)
            return TRUE;
    return FALSE;
}

/* Locate our bundled PipeWire-backed autoaudiosink GStreamer plugin directory,
 * installed beside omarchy-ambient-web (web/gst/) or in build/gst/. */
static char *find_ambient_gst_dir(void) {
    if (!HERE || !HERE[0])
        return NULL;
    char *cands[2] = {
        g_build_filename(HERE, "gst", NULL),
        g_build_filename(HERE, "..", "build", "gst", NULL),
    };
    char *found = NULL;
    for (int i = 0; i < 2 && !found; i++) {
        char *so = g_build_filename(cands[i], "libgstambientautoaudio.so", NULL);
        if (access(so, R_OK) == 0)
            found = resolve_path(cands[i]);
        g_free(so);
    }
    g_free(cands[0]);
    g_free(cands[1]);
    return found;
}

/* WebKitGTK's AudioDestinationGStreamer requires `autoaudiosink`. Use system
 * gst-plugins-good when present, otherwise our bundled PipeWire-backed shim
 * (requiring only stock gst-plugin-pipewire). */
static gboolean has_gst_autoaudiosink(void) {
    if (has_system_autoaudiosink())
        return TRUE;
    if (!has_system_pipewiresink())
        return FALSE;
    char *dir = find_ambient_gst_dir();
    gboolean ok = dir != NULL;
    g_free(dir);
    return ok;
}

/* Strictly resolve ../three.min.js or ../../shared/three.min.js for Game Vibes
 * / Arcade games without ever opening general parent-directory traversal. */
static char *resolve_vibes_three_js(const char *root, const char *lib) {
    const char *home = env_nonempty("HOME");
    const char *omarchy_path = env_nonempty("OMARCHY_PATH");
    if (!omarchy_path)
        omarchy_path = "/usr/share/omarchy";
    char *cands[5] = {NULL, NULL, NULL, NULL, NULL};
    int n = 0;
    if (root && root[0]) {
        cands[n++] = g_build_filename(root, "..", "three.min.js", NULL);
        cands[n++] = g_build_filename(root, "..", "..", "shared", "three.min.js", NULL);
    }
    if (home && home[0])
        cands[n++] = g_build_filename(home, "Games", "vibes", "three.min.js", NULL);
    cands[n++] = g_build_filename(omarchy_path, "default", "games", "vibes", "three.min.js", NULL);
    if (lib && lib[0])
        cands[n++] = g_build_filename(lib, "three", "three.min.js", NULL);
    char *out = NULL;
    for (int i = 0; i < n && !out; i++) {
        char *real = realpath(cands[i], NULL);
        if (real && is_regular_file(real))
            out = g_strdup(real);
        free(real);
    }
    for (int i = 0; i < n; i++)
        g_free(cands[i]);
    return out;
}

static gboolean parse_hex_rgb(const char *hex, int *r, int *g, int *b) {
    if (!hex)
        return FALSE;
    if (*hex == '#')
        hex++;
    if (strlen(hex) != 6)
        return FALSE;
    for (int i = 0; i < 6; i++)
        if (!g_ascii_isxdigit(hex[i]))
            return FALSE;
    unsigned int v = (unsigned int)strtoul(hex, NULL, 16);
    *r = (int)((v >> 16) & 0xff);
    *g = (int)((v >> 8) & 0xff);
    *b = (int)(v & 0xff);
    return TRUE;
}

/* Enrich raw colors.toml keys with the semantic palette keys Game Vibes &
 * Arcade games read (red/green/blue/muted/bright_* / mode), in pure C11. */
static JVal *vibes_palette_object(const JVal *theme) {
    JVal *p = (theme && theme->t == J_OBJ) ? jv_copy(theme) : jv_new(J_OBJ);
    static const struct {
        const char *alias;
        const char *src;
    } map[] = {
        {"bg", "background"}, {"fg", "foreground"},
        {"red", "color1"}, {"green", "color2"}, {"yellow", "color3"},
        {"blue", "color4"}, {"magenta", "color5"}, {"purple", "color5"},
        {"cyan", "color6"}, {"muted", "color8"},
        {"bright_red", "color9"}, {"bright_green", "color10"}, {"bright_yellow", "color11"},
        {"bright_blue", "color12"}, {"bright_magenta", "color13"}, {"bright_purple", "color13"},
        {"bright_cyan", "color14"}, {"bright_foreground", "color15"}, {"bright_fg", "color15"},
        {"orange", "color3"},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(map); i++) {
        if (!jv_get(p, map[i].alias)) {
            const JVal *v = jv_get(p, map[i].src);
            if (v && v->t == J_STR)
                jv_set(p, map[i].alias, jv_str(v->s));
        }
    }
    int r = 0, g = 0, b = 0;
    const JVal *bg = jv_get(p, "background");
    if (bg && bg->t == J_STR && parse_hex_rgb(bg->s, &r, &g, &b)) {
        double lum = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
        if (!jv_get(p, "mode"))
            jv_set(p, "mode", jv_str(lum > 0.5 ? "light" : "dark"));
        if (!jv_get(p, "darker_background")) {
            char buf[8];
            int dr = (int)(r * 0.7), dg = (int)(g * 0.7), db = (int)(b * 0.7);
            snprintf(buf, sizeof(buf), "#%02x%02x%02x", dr, dg, db);
            jv_set(p, "darker_background", jv_str(buf));
        }
        if (!jv_get(p, "lighter_background")) {
            char buf[8];
            int lr = MIN(255, r + 18), lg = MIN(255, g + 18), lb = MIN(255, b + 18);
            snprintf(buf, sizeof(buf), "#%02x%02x%02x", lr, lg, lb);
            jv_set(p, "lighter_background", jv_str(buf));
        }
    }
    return p;
}

static JVal *scene_config(const Scene *s) {
    gboolean idle_rest = !s->preview && g_strcmp0(s->placement, "background") == 0 && s->rest_fps > 0;
    Resolution res = parse_resolution(s->resolution_setting);
    JVal *c = jv_new(J_OBJ);
    jv_set(c, "source", jv_str(SOURCE));
    jv_set(c, "placement", jv_str(s->placement));
    jv_set(c, "output", jv_str(s->output));
    jv_set(c, "settings", jv_copy(SETTINGS));
    jv_set(c, "theme", s->vibes ? vibes_palette_object(s->theme) : jv_copy(s->theme));
    jv_set(c, "vibes", jv_bool(s->vibes));
    jv_set(c, "audioAvailable", jv_bool(s->vibes && has_gst_autoaudiosink()));
    jv_set(c, "fps", jv_int(scene_effective_fps(s)));
    jv_set(c, "resting", jv_bool(scene_is_resting(s)));
    jv_set(c, "paused", jv_bool(scene_is_occluded(s)));
    jv_set(c, "restFps", jv_int(idle_rest ? s->rest_fps : 0));
    jv_set(c, "restBatteryFps", jv_int(idle_rest ? MIN(s->rest_fps, REST_BATTERY_FPS) : 0));
    jv_set(c, "onBattery", jv_bool(s->energy_saver ? s->battery : FALSE));
    jv_set(c, "powerSaver", jv_bool(s->energy_saver ? s->power_saver : FALSE));
    jv_set(c, "pixelBudget", jv_int(s->active_pixel_budget));
    jv_set(c, "batteryMode", jv_str(BATTERY_MODE));
    JVal *r = jv_new(J_OBJ);
    jv_set(r, "auto", jv_bool(res.is_auto));
    jv_set(r, "steps", jv_int(res.steps));
    jv_set(c, "resolution", r);
    jv_set(c, "learnedLevel", jv_int(learned_level(s)));
    jv_set(c, "counter", jv_bool(s->preview ? FALSE : counter_exists()));
    jv_set(c, "refresh", s->refresh > 0 ? jv_double(s->refresh) : jv_int(0));
    return c;
}

/* ---- what the scene learned ---- */

static JVal *read_learned(const char *resolution) {
    char *text = read_text_file(LEARNED, NULL);
    JVal *v = text ? json_parse(text, -1) : NULL;
    g_free(text);
    if (v && v->t == J_OBJ) {
        const JVal *r = jv_get(v, "resolution");
        if (r && r->t == J_STR && strcmp(r->s, resolution) == 0)
            return v;
    }
    jv_free(v);
    return jv_new(J_OBJ);
}

static void scene_flush_learned(Scene *s) {
    clear_source(&s->learned_timer);
    if (!s->learned_dirty || s->preview || jv_equal(s->learned, s->learned_written)) {
        s->learned_dirty = FALSE;
        return;
    }
    char *json = json_dumps(s->learned);
    GError *error = NULL;
    if (replace_file_bytes(LEARNED, json, strlen(json), &error)) {
        jv_free(s->learned_written);
        s->learned_written = jv_copy(s->learned);
        s->learned_written_at = monotonic_sec();
        s->learned_dirty = FALSE;
    } else {
        fprintf(stderr, "could not keep what %s learned: %s\n", SOURCE, error->message);
        g_error_free(error);
    }
    g_free(json);
}

static gboolean on_learned_timer(gpointer data) {
    Scene *s = data;
    s->learned_timer = 0;
    scene_flush_learned(s);
    return G_SOURCE_REMOVE;
}

/* ---- the adaptive frame rate governor ---- */

static gboolean scene_governor_wanted(const Scene *s) {
    return !s->fps && !s->preview && !scene_is_occluded(s) && !scene_is_resting(s);
}

static gboolean on_governor_tick(gpointer data);

static void scene_sync_governor(Scene *s, double t) {
    if (!scene_governor_wanted(s)) {
        clear_source(&s->governor_timer);
        if (!s->fps && !s->preview && scene_is_resting(s) && !scene_is_occluded(s)) {
            if (!s->has_rest_since && s->gpu_meter) {
                s->has_rest_since = TRUE;
                s->rest_since = t;
                gpu_meter_prime(s->gpu_meter, t);
            }
        } else {
            s->has_rest_since = FALSE;
        }
        return;
    }
    if (s->has_rest_since) {
        if (s->gpu_meter)
            gpu_meter_calibrate_from_rest(s->gpu_meter, t);
        s->has_rest_since = FALSE;
    }
    if (!s->governor_timer) {
        if (s->gpu_meter)
            gpu_meter_prime(s->gpu_meter, t);
        if (s->cpu_meter)
            cpu_meter_prime(s->cpu_meter, t);
        s->governor_timer = g_timeout_add_seconds(GOVERNOR_INTERVAL_SECONDS, on_governor_tick, s);
    }
}

static void scene_tell_changes(Scene *s, int prev_eff, int prev_budget) {
    JVal *m = jv_new(J_OBJ);
    if (scene_effective_fps(s) != prev_eff)
        jv_set(m, "fps", jv_int(scene_effective_fps(s)));
    if (s->active_pixel_budget != prev_budget)
        jv_set(m, "pixelBudget", jv_int(s->active_pixel_budget));
    if (m->keys->len)
        scene_tell(s, m);
    else
        jv_free(m);
}

/* One governor step; returns FALSE when the governor stops. Split out of the
 * timer so --self-test can drive it with fixed readings. */
static gboolean scene_governor_step(Scene *s, gboolean have_gpu, double gpu_busy, gboolean have_cpu, double cpu_busy) {
    if (s->energy_saver && (s->battery || s->power_saver)) {
        /* Do not mutate the AC auto ceiling while battery or power-saver caps FPS. */
        s->governor_clean_ticks = 0;
        s->governor_gpu_over_ticks = 0;
        return TRUE;
    }
    gboolean over_gpu = have_gpu && gpu_busy > GOVERNOR_GPU_BUDGET;
    gboolean over_cpu = have_cpu && cpu_busy > GOVERNOR_CPU_BUDGET;
    int levels[N_GOVERNOR_LEVELS];
    int n = scene_allowed_levels(s, levels);
    if (over_gpu || over_cpu) {
        s->governor_clean_ticks = 0;
        s->governor_gpu_over_ticks = over_gpu ? s->governor_gpu_over_ticks + 1 : 0;
        int next_fps = levels[0];
        for (int i = 0; i < n; i++)
            if (levels[i] < s->auto_fps)
                next_fps = levels[i];
        if (next_fps < s->auto_fps) {
            int prev_eff = scene_effective_fps(s), prev_budget = s->active_pixel_budget;
            s->auto_fps = next_fps;
            scene_sync_pixel_budget(s, TRUE);
            /* Persist when our own process CPU is active or GPU stays over budget across >=2 ticks. */
            gboolean persist = over_cpu ||
                               (over_gpu && ((have_cpu && cpu_busy >= 8.0) || s->governor_gpu_over_ticks >= 2));
            if (!s->preview && persist) {
                double cur;
                gboolean same = jv_is_number(jv_get(s->learned, "fps"), &cur) && cur == next_fps;
                if (!same) {
                    jv_set(s->learned, "fps", jv_int(next_fps));
                    s->learned_dirty = TRUE;
                    scene_flush_learned(s);
                }
            }
            scene_tell_changes(s, prev_eff, prev_budget);
        }
    } else {
        s->governor_gpu_over_ticks = 0;
        gboolean under_gpu = !have_gpu || gpu_busy <= GOVERNOR_GPU_BUDGET * 0.55;
        gboolean under_cpu = !have_cpu || cpu_busy <= GOVERNOR_CPU_BUDGET * 0.55;
        if ((have_gpu || have_cpu) && under_gpu && under_cpu && s->auto_fps < levels[n - 1]) {
            if (++s->governor_clean_ticks >= 3) {
                s->governor_clean_ticks = 0;
                int higher = -1;
                for (int i = n - 1; i >= 0; i--)
                    if (levels[i] > s->auto_fps)
                        higher = levels[i];
                if (higher > 0) {
                    int prev_eff = scene_effective_fps(s), prev_budget = s->active_pixel_budget;
                    s->auto_fps = higher;
                    scene_sync_pixel_budget(s, FALSE);
                    double cur;
                    if (!s->preview && jv_is_number(jv_get(s->learned, "fps"), &cur) && cur < s->auto_fps) {
                        jv_set(s->learned, "fps", jv_int(s->auto_fps));
                        s->learned_dirty = TRUE;
                        scene_flush_learned(s);
                    }
                    scene_tell_changes(s, prev_eff, prev_budget);
                }
            }
        } else {
            s->governor_clean_ticks = 0;
        }
    }
    return TRUE;
}

static gboolean on_governor_tick(gpointer data) {
    Scene *s = data;
    if (!scene_governor_wanted(s)) {
        s->governor_timer = 0;
        s->governor_clean_ticks = 0;
        s->governor_gpu_over_ticks = 0;
        return G_SOURCE_REMOVE;
    }
    double t = monotonic_sec(), gpu = 0, cpu = 0;
    gboolean have_gpu = s->gpu_meter && gpu_meter_sample(s->gpu_meter, t, &gpu);
    gboolean have_cpu = s->cpu_meter && cpu_meter_sample(s->cpu_meter, t, &cpu);
    return scene_governor_step(s, have_gpu, gpu, have_cpu, cpu) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* ---- the page ---- */

static char *scene_page_name(void) {
    const char *page = setting("page");
    if (page) {
        char *p = str_strip_dup(page);
        if (p[0])
            return p;
        g_free(p);
    }
    char *index = g_build_filename(ROOT, "index.html", NULL);
    gboolean has_index = is_regular_file(index);
    g_free(index);
    if (has_index)
        return g_strdup("index.html");
    char *svg = g_build_filename(ROOT, "scene.svg", NULL);
    gboolean has_svg = is_regular_file(svg);
    g_free(svg);
    return g_strdup(has_svg ? "scene.svg" : "index.html");
}

static char *scene_resolve(const char *relative) { return resolve_scene_file(ROOT, HERE, LIB, relative); }

G_GNUC_NORETURN static void scene_fail(const char *text) {
    fprintf(stderr, "%s: %s\n", SOURCE, text);
    exit(1);
}

static char *scene_page_uri(const Scene *s) {
    const char *url_raw = setting("url");
    char *url = str_strip_dup(url_raw ? url_raw : "");
    if (url[0]) {
        if (!g_str_has_prefix(url, "https://") && !g_str_has_prefix(url, "http://")) {
            char *msg = g_strdup_printf("url=%s is not an http or https address", url);
            scene_fail(msg);
        }
        return url;
    }
    g_free(url);
    char *page = scene_page_name();
    char *resolved = scene_resolve(page);
    if (!resolved) {
        char *full = page[0] == '/' ? g_strdup(page) : g_build_filename(ROOT, page, NULL);
        char *msg = g_strdup_printf("%s is not a page in %s", full, ROOT);
        scene_fail(msg);
    }
    g_free(resolved);
    char *quoted = g_uri_escape_string(page, "/", FALSE);
    char *uri;
    if (has_suffix_ci(page, ".svg")) {
        uri = g_strdup_printf("ambient://scene/_ambient/svg-stage.html#%s", quoted);
    } else if (s && s->vibes) {
        JVal *pal = vibes_palette_object(s->theme);
        char *pal_json = json_dumps(pal);
        jv_free(pal);
        char *pal_enc = g_uri_escape_string(pal_json ? pal_json : "{}", NULL, FALSE);
        g_free(pal_json);
        const char *q = g_strcmp0(s->placement, "screensaver") == 0 ? "mode=attract&screensaver=1" : "mode=attract";
        uri = g_strdup_printf("ambient://scene/%s?%s#palette=%s", quoted, q, pal_enc);
        g_free(pal_enc);
    } else {
        uri = g_strdup_printf("ambient://scene/%s", quoted);
    }
    g_free(quoted);
    g_free(page);
    return uri;
}

/* Where a scene keeps its poster: poster.jpg in its directory, or <id>.jpg
 * beside a loose <id>.html or <id>.svg. */
static gboolean own_poster_exists(void) {
    char *base = g_path_get_basename(ROOT);
    char *html = g_strdup_printf("%s/%s.html", ROOT, SOURCE);
    char *svg = g_strdup_printf("%s/%s.svg", ROOT, SOURCE);
    gboolean loose = strcmp(base, SOURCE) != 0 && (is_regular_file(html) || is_regular_file(svg));
    g_free(base);
    g_free(html);
    g_free(svg);
    const char *stem = loose ? SOURCE : "poster";
    static const char *const exts[] = {".jpg", ".png", ".webp"};
    for (size_t i = 0; i < G_N_ELEMENTS(exts); i++) {
        char *p = g_strdup_printf("%s/%s%s", ROOT, stem, exts[i]);
        gboolean found = is_regular_file(p);
        g_free(p);
        if (found)
            return TRUE;
    }
    return FALSE;
}

/* A scene without a poster of its own gets one from its preview, again when its page changes. */
static gboolean poster_wanted(const char *page) {
    if (!page || own_poster_exists())
        return FALSE;
    char *poster = g_strdup_printf("%s/%s.png", POSTERS, SOURCE);
    struct stat ps, pg;
    gboolean wanted = TRUE;
    if (stat(poster, &ps) == 0 && stat(page, &pg) == 0) {
        double pt = (double)ps.st_mtim.tv_sec + ps.st_mtim.tv_nsec * 1e-9;
        double gt = (double)pg.st_mtim.tv_sec + pg.st_mtim.tv_nsec * 1e-9;
        wanted = pt < gt;
    }
    g_free(poster);
    return wanted;
}

/* ---- serving ambient:// ---- */

static gboolean on_quit_signal(gpointer data);

static void on_ambient_request(WebKitURISchemeRequest *request, gpointer data) {
    Scene *s = data;
    char *relative = request_relative(webkit_uri_scheme_request_get_path(request));
    if (s && s->vibes && relative) {
        if (strcmp(relative, "__exit") == 0) {
            const char *ok = "{\"ok\":true}";
            GInputStream *mem = g_memory_input_stream_new_from_data(g_strdup(ok), (gssize)strlen(ok), g_free);
            webkit_uri_scheme_request_finish(request, mem, (gint64)strlen(ok), "application/json");
            g_object_unref(mem);
            g_free(relative);
            if (!s->preview && g_strcmp0(s->placement, "screensaver") == 0)
                g_idle_add(on_quit_signal, s);
            return;
        }
        if (strcmp(relative, "__theme") == 0) {
            JVal *pal = vibes_palette_object(s->theme);
            char *json = json_dumps(pal);
            jv_free(pal);
            if (!json)
                json = g_strdup("{}");
            gsize len = strlen(json);
            GInputStream *mem = g_memory_input_stream_new_from_data(json, (gssize)len, g_free);
            webkit_uri_scheme_request_finish(request, mem, (gint64)len, "application/json");
            g_object_unref(mem);
            g_free(relative);
            return;
        }
    }
    /* A remote page gets nothing from the scene's directory. */
    char *target = (relative && !setting_url_raw()) ? scene_resolve(relative) : NULL;
    if (!target && s && s->vibes && relative &&
        (strcmp(relative, "three.min.js") == 0 || strcmp(relative, "shared/three.min.js") == 0)) {
        target = resolve_vibes_three_js(ROOT, LIB);
    }
    if (!target) {
        GError *e = g_error_new(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "%s: not found", relative ? relative : "");
        webkit_uri_scheme_request_finish_error(request, e);
        g_error_free(e);
        g_free(relative);
        return;
    }
    GFile *file = g_file_new_for_path(target);
    GError *error = NULL;
    GFileInputStream *stream = g_file_read(file, NULL, &error);
    struct stat st;
    if (stream && stat(target, &st) == 0) {
        webkit_uri_scheme_request_finish(request, G_INPUT_STREAM(stream), (gint64)st.st_size, guess_mime_type(target));
    } else {
        GError *e = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, error ? error->message : g_strerror(errno));
        webkit_uri_scheme_request_finish_error(request, e);
        g_error_free(e);
    }
    if (error)
        g_error_free(error);
    if (stream)
        g_object_unref(stream);
    g_object_unref(file);
    g_free(target);
    g_free(relative);
}

static gboolean on_decide_policy(WebKitWebView *view, WebKitPolicyDecision *decision, WebKitPolicyDecisionType kind,
                                 gpointer data) {
    (void)view;
    (void)data;
    /* The page itself, its reloads and its frames load; a click on the
     * desktop never takes the background anywhere else. */
    if (kind == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
        WebKitNavigationAction *action =
            webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        WebKitNavigationType type = webkit_navigation_action_get_navigation_type(action);
        if (type == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED || type == WEBKIT_NAVIGATION_TYPE_FORM_SUBMITTED ||
            type == WEBKIT_NAVIGATION_TYPE_FORM_RESUBMITTED) {
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }
    } else if (kind == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_context_menu(WebKitWebView *v, WebKitContextMenu *m, GdkEvent *e, WebKitHitTestResult *h, gpointer d) {
    (void)v; (void)m; (void)e; (void)h; (void)d;
    return TRUE;
}

static gboolean on_permission_request(WebKitWebView *v, WebKitPermissionRequest *request, gpointer d) {
    (void)v; (void)d;
    webkit_permission_request_deny(request);
    return TRUE;
}

static GtkWidget *on_create(WebKitWebView *v, WebKitNavigationAction *a, gpointer d) {
    (void)v; (void)a; (void)d;
    return NULL;
}

/* ---- revealing the window ---- */

static void scene_reveal_window(Scene *s) {
    clear_source(&s->show_timer);
    if (s->window_shown)
        return;
    s->window_shown = TRUE;
    if (s->window) {
        if (s->view_hidden)
            gtk_widget_show(s->window);
        else
            gtk_widget_show_all(s->window);
        if (s->vibes && s->view && !s->view_hidden)
            gtk_widget_grab_focus(GTK_WIDGET(s->view));
    }
}

static gboolean on_show_timeout(gpointer data) {
    Scene *s = data;
    s->show_timer = 0;
    scene_reveal_window(s);
    return G_SOURCE_REMOVE;
}

static void on_load_changed(WebKitWebView *v, WebKitLoadEvent event, gpointer d) {
    (void)v; (void)d;
    if (event == WEBKIT_LOAD_FINISHED)
        trim_process_memory();
}

/* ---- reclaiming ---- */

static gboolean on_cold_reclaim(gpointer data) {
    Scene *s = data;
    s->cold_reclaim_timer = 0;
    if (s->reclaimer)
        reclaimer_request(s->reclaimer, COLD_RECLAIM_BYTES);
    return G_SOURCE_REMOVE;
}

/* Once per run, a while after the page said ready: what parsing and shader
 * compiling left behind goes to zram. */
static void scene_schedule_cold_reclaim(Scene *s) {
    if (!s->reclaimer || s->cold_reclaim_asked)
        return;
    s->cold_reclaim_asked = TRUE;
    s->cold_reclaim_timer = g_timeout_add(COLD_RECLAIM_DELAY_MS, on_cold_reclaim, s);
}

/* Not for a scene that keeps running unseen (pause=none, always animate) or
 * that can be heard. */
static gboolean scene_occluded_reclaim_allowed(const Scene *s) {
    if (!s->reclaimer || s->preview || !s->occluded)
        return FALSE;
    if (strcmp(PAUSE_MODE, "none") == 0)
        return FALSE;
    struct stat st;
    if (stat(ALWAYS_ANIMATE, &st) == 0)
        return FALSE;
    if (errno != ENOENT && errno != ENOTDIR)
        return FALSE;
    if (s->view && !webkit_web_view_get_is_muted(s->view))
        return FALSE;
    return TRUE;
}

static gboolean on_occluded_reclaim(gpointer data);

static void scene_arm_occluded_reclaim(Scene *s) {
    if (!s->reclaimer || s->occluded_reclaim_timer)
        return;
    s->occluded_reclaim_due = monotonic_sec() + OCCLUDED_RECLAIM_DELAY_MS / 1000.0;
    s->occluded_reclaim_timer = g_timeout_add(OCCLUDED_RECLAIM_DELAY_MS, on_occluded_reclaim, s);
}

static void scene_cancel_occluded_reclaim(Scene *s) { clear_source(&s->occluded_reclaim_timer); }

static void scene_drain_hypr_events(Scene *s);

static gboolean scene_occluded_reclaim_fire(Scene *s, double now) {
    s->occluded_reclaim_timer = 0;
    double late = now - s->occluded_reclaim_due;
    /* As for hiding the view: what was queued before a SIGCONT is read first. */
    scene_drain_hypr_events(s);
    if (!s->occluded)
        return FALSE;
    if (late > OCCLUDED_RECLAIM_LATE_SECONDS) {
        /* Frozen through the wait: the three seconds are counted again, awake. */
        scene_arm_occluded_reclaim(s);
        return FALSE;
    }
    if (scene_occluded_reclaim_allowed(s))
        return reclaimer_request(s->reclaimer, OCCLUDED_RECLAIM_BYTES);
    return FALSE;
}

static gboolean on_occluded_reclaim(gpointer data) {
    scene_occluded_reclaim_fire(data, monotonic_sec());
    return G_SOURCE_REMOVE;
}

/* ---- occlusion: hide the view a while after it is covered ---- */

static gboolean on_occluded_hide_timeout(gpointer data) {
    Scene *s = data;
    s->occluded_hide_timer = 0;
    /* Drain queued socket2 events (an ambient>><out>,visible buffered before
     * SIGCONT) so the view is never hidden on an already-visible desktop. */
    scene_drain_hypr_events(s);
    if (s->occluded && !s->preview && !s->view_hidden) {
        s->view_hidden = TRUE;
        if (s->window)
            gtk_widget_set_app_paintable(s->window, FALSE);
        if (s->view)
            gtk_widget_hide(GTK_WIDGET(s->view));
        trim_process_memory();
    }
    return G_SOURCE_REMOVE;
}

static void scene_sync_occluded_view(Scene *s) {
    if (s->preview)
        return;
    if (s->occluded) {
        trim_process_memory();
        if (!s->view_hidden && !s->occluded_hide_timer)
            s->occluded_hide_timer = g_timeout_add(OCCLUDED_HIDE_DELAY_MS, on_occluded_hide_timeout, s);
        scene_arm_occluded_reclaim(s);
    } else {
        scene_cancel_occluded_reclaim(s);
        clear_source(&s->occluded_hide_timer);
        if (s->view_hidden) {
            s->view_hidden = FALSE;
            if (s->window)
                gtk_widget_set_app_paintable(s->window, TRUE);
            if (s->view)
                gtk_widget_show(GTK_WIDGET(s->view));
        }
    }
}

static void scene_apply_ambient_state(Scene *s, gboolean over, gboolean occluded, double visible) {
    JVal *m = jv_new(J_OBJ);
    gboolean changed = FALSE;
    if (over != s->cursor_over_window) {
        s->cursor_over_window = over;
        jv_set(m, "resting", jv_bool(scene_is_resting(s)));
        jv_set(m, "fps", jv_int(scene_effective_fps(s)));
        changed = TRUE;
    }
    if (occluded != s->occluded) {
        s->occluded = occluded;
        jv_set(m, "paused", jv_bool(scene_is_occluded(s)));
        changed = TRUE;
        scene_sync_occluded_view(s);
    }
    if (visible != s->visible_pct) {
        s->visible_pct = visible;
        if (scene_sync_pixel_budget(s, FALSE))
            jv_set(m, "pixelBudget", jv_int(s->active_pixel_budget));
    }
    if (changed)
        scene_sync_governor(s, monotonic_sec());
    if (m->keys->len)
        scene_tell(s, m);
    else
        jv_free(m);
}

/* ---- Hyprland: the ambient plugin's socket2 events and j/ambient ---- */

static char *hypr_socket_path(const char *name) {
    const char *sig = env_nonempty("HYPRLAND_INSTANCE_SIGNATURE");
    if (!sig)
        return NULL;
    char *run = runtime_dir();
    char *p = g_build_filename(run, "hypr", sig, name, NULL);
    g_free(run);
    return p;
}

static gboolean is_socket(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISSOCK(st.st_mode);
}

typedef struct {
    gboolean found;
    gboolean over;
    gboolean occluded;
    double visible;
} AmbientState;

/* scene_host.py _parse_ambient_state: the entry for `output` in hyprctl
 * ambient -j, as cursor/occluded/visible (current values fill what it lacks). */
static AmbientState parse_ambient_state(const char *text, const char *output, gboolean cur_over, gboolean cur_occluded,
                                        double cur_visible) {
    AmbientState st = {FALSE, cur_over, cur_occluded, cur_visible};
    JVal *data = json_parse(text, -1);
    if (!data)
        return st;
    JVal *single = NULL;
    GPtrArray *entries = NULL;
    if (data->t == J_ARR)
        entries = data->items;
    else if (data->t == J_OBJ) {
        single = data;
    }
    guint n = entries ? entries->len : (single ? 1 : 0);
    for (guint i = 0; i < n && !st.found; i++) {
        JVal *e = entries ? g_ptr_array_index(entries, i) : single;
        if (!e || e->t != J_OBJ)
            continue;
        JVal *name = jv_get(e, "name");
        if (!name || name->t != J_STR || g_strcmp0(name->s, output) != 0)
            continue;
        JVal *cow = jv_get(e, "cursor_over_window");
        JVal *rects = jv_get(e, "opaque_visible_rects");
        JVal *vis = jv_get(e, "visible");
        JVal *state = jv_get(e, "state");
        if (!cow && !rects && !vis && !state)
            continue;
        st.found = TRUE;
        st.over = cow ? jv_truthy(cow) : cur_over;
        const char *sv = (state && state->t == J_STR) ? state->s : NULL;
        if (sv && (!strcmp(sv, "covered") || !strcmp(sv, "locked") || !strcmp(sv, "off") || !strcmp(sv, "hidden")))
            st.occluded = TRUE;
        else if (rects && rects->t == J_ARR)
            st.occluded = rects->items->len == 0;
        else if (sv && !strcmp(sv, "visible"))
            st.occluded = FALSE;
        else
            st.occluded = cur_occluded;
        double v;
        st.visible = jv_is_number(vis, &v) ? v : cur_visible;
    }
    jv_free(data);
    return st;
}

/* j/ambient on Hyprland's request socket; NULL when it cannot be asked. */
static char *query_ambient_socket(void) {
    char *path = hypr_socket_path(".socket.sock");
    if (!is_socket(path)) {
        g_free(path);
        return NULL;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        g_free(path);
        return NULL;
    }
    memcpy(addr.sun_path, path, strlen(path) + 1);
    g_free(path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return NULL;
    struct timeval tv = {0, 250000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    static const char req[] = "j/ambient";
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        send(fd, req, sizeof(req) - 1, MSG_NOSIGNAL) != (ssize_t)(sizeof(req) - 1)) {
        close(fd);
        return NULL;
    }
    GString *resp = g_string_new(NULL);
    char buf[65536];
    gboolean failed = FALSE;
    for (;;) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0) {
            failed = TRUE; /* a timeout is an OSError in Python too */
            break;
        }
        if (n == 0)
            break;
        g_string_append_len(resp, buf, n);
        if (resp->len > 4 * 1024 * 1024)
            break;
    }
    close(fd);
    if (failed) {
        g_string_free(resp, TRUE);
        return NULL;
    }
    return g_string_free(resp, FALSE);
}

static void scene_connect_hypr_socket(Scene *s);
static void scene_schedule_ambient_query(Scene *s);

static gboolean scene_apply_ambient_text(Scene *s, const char *text, gboolean connect_on_ok) {
    AmbientState st = parse_ambient_state(text, s->output, s->cursor_over_window, s->occluded, s->visible_pct);
    if (!st.found)
        return FALSE;
    if (connect_on_ok)
        scene_connect_hypr_socket(s);
    scene_apply_ambient_state(s, st.over, st.occluded, st.visible);
    return TRUE;
}

typedef struct {
    Scene *scene;
    gboolean connect_on_ok;
} HyprctlCall;

static void on_hyprctl_done(GObject *source, GAsyncResult *result, gpointer data) {
    HyprctlCall *call = data;
    Scene *s = call->scene;
    s->hypr_query_inflight = FALSE;
    char *out = NULL;
    GError *error = NULL;
    gboolean ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(source), result, &out, NULL, &error);
    if (error)
        g_error_free(error);
    if (ok && out && out[0] && !s->quitting)
        scene_apply_ambient_text(s, out, call->connect_on_ok);
    g_free(out);
    if (s->hypr_query_pending && !s->quitting) {
        s->hypr_query_pending = FALSE;
        scene_schedule_ambient_query(s);
    }
    g_free(call);
}

static void scene_query_ambient_json(Scene *s, gboolean connect_on_ok) {
    char *text = query_ambient_socket();
    if (text) {
        scene_apply_ambient_text(s, text, connect_on_ok);
        g_free(text);
        return;
    }
    if (s->hypr_query_inflight) {
        s->hypr_query_pending = TRUE;
        return;
    }
    GError *error = NULL;
    GSubprocess *proc = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, &error,
                                         "hyprctl", "ambient", "-j", NULL);
    if (!proc) {
        g_clear_error(&error);
        return;
    }
    s->hypr_query_inflight = TRUE;
    HyprctlCall *call = g_new0(HyprctlCall, 1);
    call->scene = s;
    call->connect_on_ok = connect_on_ok;
    g_subprocess_communicate_utf8_async(proc, NULL, NULL, on_hyprctl_done, call);
    g_object_unref(proc);
}

static gboolean on_ambient_query(gpointer data) {
    Scene *s = data;
    s->hypr_debounce = 0;
    scene_query_ambient_json(s, FALSE);
    return G_SOURCE_REMOVE;
}

static void scene_schedule_ambient_query(Scene *s) {
    if (!s->hypr_debounce)
        s->hypr_debounce = g_timeout_add(50, on_ambient_query, s);
}

static gboolean scene_handle_hypr_line(Scene *s, const char *line) {
    if (!s->output || !s->output[0])
        return FALSE;
    char *rects = g_strdup_printf("ambient_rects>>%s", s->output);
    char *amb = g_strdup_printf("ambient>>%s", s->output);
    size_t rl = strlen(rects), al = strlen(amb);
    gboolean matched = FALSE;
    if (strcmp(line, rects) == 0 || (strncmp(line, rects, rl) == 0 && line[rl] == ',')) {
        matched = TRUE;
    } else if (strcmp(line, amb) == 0) {
        matched = TRUE;
    } else if (strncmp(line, amb, al) == 0 && line[al] == ',') {
        const char *rest = line + al + 1;
        const char *comma = strchr(rest, ',');
        char *state = comma ? g_strndup(rest, (gsize)(comma - rest)) : g_strdup(rest);
        g_strstrip(state);
        if (!strcmp(state, "covered") || !strcmp(state, "locked") || !strcmp(state, "off"))
            scene_apply_ambient_state(s, s->cursor_over_window, TRUE, 0.0);
        else if (!strcmp(state, "visible"))
            scene_apply_ambient_state(s, s->cursor_over_window, FALSE, s->visible_pct > 0.0 ? s->visible_pct : 100.0);
        g_free(state);
        matched = TRUE;
    }
    g_free(rects);
    g_free(amb);
    return matched;
}

/* Feeds socket2 bytes through the line handler (shared with --self-test). */
static gboolean scene_feed_hypr(Scene *s, const uint8_t *data, size_t len) {
    g_byte_array_append(s->hypr_buf, data, (guint)len);
    gboolean matched = FALSE;
    for (;;) {
        uint8_t *nl = memchr(s->hypr_buf->data, '\n', s->hypr_buf->len);
        if (!nl)
            break;
        size_t ll = (size_t)(nl - s->hypr_buf->data);
        char *line = g_strndup((const char *)s->hypr_buf->data, ll);
        size_t n = strlen(line);
        while (n > 0 && line[n - 1] == '\r')
            line[--n] = '\0';
        if (scene_handle_hypr_line(s, line))
            matched = TRUE;
        g_free(line);
        g_byte_array_remove_range(s->hypr_buf, 0, (guint)(ll + 1));
    }
    if (s->hypr_buf->len > 65536)
        g_byte_array_remove_range(s->hypr_buf, 0, s->hypr_buf->len - 4096);
    return matched;
}

/* TRUE: keep watching. */
static gboolean scene_on_hypr_event(Scene *s, GIOCondition cond) {
    if ((cond & G_IO_IN) && s->hypr_fd >= 0) {
        uint8_t buf[4096];
        ssize_t n = read(s->hypr_fd, buf, sizeof(buf));
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return TRUE;
        if (n > 0) {
            if (scene_feed_hypr(s, buf, (size_t)n))
                scene_schedule_ambient_query(s);
            return TRUE;
        }
    }
    s->hypr_watch = 0;
    if (s->hypr_fd >= 0) {
        close(s->hypr_fd);
        s->hypr_fd = -1;
    }
    if (s->occluded || s->view_hidden) {
        char *probe = query_ambient_socket();
        if (!probe) {
            scene_apply_ambient_state(s, FALSE, FALSE, 100.0);
        } else {
            g_free(probe);
            scene_query_ambient_json(s, TRUE);
        }
    }
    return FALSE;
}

static gboolean on_hypr_socket2(gint fd, GIOCondition cond, gpointer data) {
    (void)fd;
    return scene_on_hypr_event(data, cond) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* Reads what socket2 already holds (an ambient>><out>,visible sent before
 * SIGCONT, say), so a timer that fires on waking never acts on what was true
 * before the process was frozen. */
static void scene_drain_hypr_events(Scene *s) {
    if (s->hypr_fd < 0)
        return;
    guint watch = s->hypr_watch;
    /* Everything already queued, not just one read. */
    for (int i = 0; i < 64 && s->hypr_fd >= 0 && s->hypr_watch == watch; i++) {
        if (!scene_on_hypr_event(s, G_IO_IN))
            break;
        int avail = 0;
        if (s->hypr_fd < 0 || ioctl(s->hypr_fd, FIONREAD, &avail) != 0 || avail <= 0)
            break;
    }
    /* The socket closed or reconnected under the drain: drop the old watch. */
    if (watch && (s->hypr_fd < 0 || watch != s->hypr_watch))
        g_source_remove(watch);
}

static void scene_connect_hypr_socket(Scene *s) {
    if (s->hypr_fd >= 0)
        return;
    char *path = hypr_socket_path(".socket2.sock");
    if (!path)
        return;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        g_free(path);
        return;
    }
    memcpy(addr.sun_path, path, strlen(path) + 1);
    g_free(path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return;
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    s->hypr_fd = fd;
    s->hypr_watch = g_unix_fd_add(fd, G_IO_IN | G_IO_HUP | G_IO_ERR, on_hypr_socket2, s);
}

static void scene_watch_hyprland(Scene *s) {
    if (!s->output || !s->output[0])
        return;
    char *path = hypr_socket_path(".socket2.sock");
    gboolean ok = is_socket(path);
    g_free(path);
    if (!ok)
        return;
    /* Only subscribe to socket2 if the ambient Hyprland plugin is loaded and responds. */
    scene_query_ambient_json(s, TRUE);
}

/* ---- what runtime.js says ---- */

static void scene_handle_message(Scene *s, const char *text) {
    JVal *message = json_parse(text, -1);
    if (!message || message->t != J_OBJ) {
        jv_free(message);
        return;
    }
    if (s->vibes && jv_truthy(jv_get(message, "quit"))) {
        jv_free(message);
        if (!s->preview && g_strcmp0(s->placement, "screensaver") == 0)
            scene_quit(s, 0);
        return;
    }
    const JVal *audio = s->vibes ? jv_get(message, "audio") : NULL;
    if (audio && s->view) {
        webkit_web_view_set_is_muted(s->view, !jv_truthy(audio));
    }
    if (jv_truthy(jv_get(message, "ready"))) {
        scene_reveal_window(s);
        if (s->governor_timer) {
            double now = monotonic_sec();
            if (s->gpu_meter)
                gpu_meter_prime(s->gpu_meter, now);
            if (s->cpu_meter)
                cpu_meter_prime(s->cpu_meter, now);
        }
        JVal *m = jv_new(J_OBJ);
        jv_set(m, "fps", jv_int(scene_effective_fps(s)));
        jv_set(m, "resting", jv_bool(scene_is_resting(s)));
        jv_set(m, "paused", jv_bool(scene_is_occluded(s)));
        jv_set(m, "onBattery", jv_bool(s->battery));
        jv_set(m, "powerSaver", jv_bool(s->power_saver));
        jv_set(m, "pixelBudget", jv_int(s->active_pixel_budget));
        jv_set(m, "counter", jv_bool(counter_exists()));
        scene_tell(s, m);
        trim_process_memory();
        scene_schedule_cold_reclaim(s);
    }
    JVal *learned = jv_get(message, "learned");
    if (learned && learned->t == J_OBJ) {
        JVal *prev_level = jv_copy(jv_get(s->learned, "level"));
        gboolean changed = FALSE;
        static const char *const keys[] = {"level", "fps"};
        for (size_t i = 0; i < G_N_ELEMENTS(keys); i++) {
            double v;
            if (!jv_is_number(jv_get(learned, keys[i]), &v) || !isfinite(v))
                continue;
            JVal *value = jv_int((long long)v); /* int() truncates toward zero */
            if (!jv_equal(jv_get(s->learned, keys[i]), value)) {
                jv_set(s->learned, keys[i], value);
                changed = TRUE;
            } else {
                jv_free(value);
            }
        }
        if (changed && !s->preview && !jv_equal(s->learned, s->learned_written)) {
            s->learned_dirty = TRUE;
            gboolean level_changed = !jv_equal(jv_get(s->learned, "level"), prev_level);
            const JVal *wf = jv_get(s->learned_written, "fps");
            const JVal *cf = jv_get(s->learned, "fps");
            gboolean fps_jump = jv_is_pyint(cf) && jv_is_pyint(wf) &&
                                fabs((cf->t == J_BOOL ? cf->b : cf->n) - (wf->t == J_BOOL ? wf->b : wf->n)) >=
                                    LEARNED_FPS_DELTA;
            if (level_changed || fps_jump)
                scene_flush_learned(s);
            else if (!s->learned_timer)
                s->learned_timer = g_timeout_add_seconds(LEARNED_DEBOUNCE_SECONDS, on_learned_timer, s);
        }
        jv_free(prev_level);
    }
    JVal *error = jv_get(message, "error");
    if (error && s->errors < MAX_ERRORS) {
        s->errors++;
        if (error->t == J_STR) {
            fprintf(stderr, "%s: %s\n", SOURCE, error->s);
        } else {
            char *dump = json_dumps(error);
            fprintf(stderr, "%s: %s\n", SOURCE, dump);
            g_free(dump);
        }
        if (s->errors == MAX_ERRORS)
            fprintf(stderr, "%s: further errors are not shown\n", SOURCE);
    }
    jv_free(message);
}

static void on_script_message(WebKitUserContentManager *ucm, WebKitJavascriptResult *result, gpointer data) {
    (void)ucm;
    JSCValue *value = webkit_javascript_result_get_js_value(result);
    if (!value)
        return;
    char *text = jsc_value_to_string(value);
    if (text)
        scene_handle_message(data, text);
    g_free(text);
}

/* ---- power profile, battery ---- */

static void scene_set_power_saver(Scene *s, gboolean saver) {
    if (saver == s->power_saver)
        return;
    s->power_saver = saver;
    scene_sync_pixel_budget(s, TRUE);
    scene_tell_power(s);
}

static void on_sysfs_profile_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent e, gpointer data) {
    (void)m; (void)f; (void)o; (void)e;
    char *profile = read_platform_profile(PLATFORM_PROFILE);
    if (!profile)
        return;
    scene_set_power_saver(data, profile_is_saver(profile));
    g_free(profile);
}

static gboolean proxy_profile_is_saver(GDBusProxy *proxy, GVariant *changed, gboolean *out) {
    GVariant *prop = changed ? g_variant_lookup_value(changed, "ActiveProfile", NULL) : NULL;
    if (!prop)
        prop = g_dbus_proxy_get_cached_property(proxy, "ActiveProfile");
    if (!prop)
        return FALSE;
    gboolean ok = g_variant_is_of_type(prop, G_VARIANT_TYPE_STRING);
    if (ok)
        *out = strcmp(g_variant_get_string(prop, NULL), "power-saver") == 0;
    g_variant_unref(prop);
    return ok;
}

static void on_power_profile_changed(GDBusProxy *proxy, GVariant *changed, GStrv invalidated, gpointer data) {
    (void)invalidated;
    gboolean saver;
    if (proxy_profile_is_saver(proxy, changed, &saver))
        scene_set_power_saver(data, saver);
}

static void scene_init_power_profiles(Scene *s) {
    s->sysfs_platform_profile = FALSE;
    char *profile = read_platform_profile(PLATFORM_PROFILE);
    if (profile) {
        s->sysfs_platform_profile = TRUE;
        s->power_profiles = NULL;
        s->power_saver = profile_is_saver(profile);
        g_free(profile);
        return;
    }
    GDBusProxy *proxy = g_dbus_proxy_new_for_bus_sync(
        G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START, NULL, "org.freedesktop.UPower.PowerProfiles",
        "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles", NULL, NULL);
    if (!proxy)
        return;
    char *owner = g_dbus_proxy_get_name_owner(proxy);
    if (!owner) {
        g_object_unref(proxy);
        return;
    }
    g_free(owner);
    s->power_profiles = proxy;
    gboolean saver;
    if (proxy_profile_is_saver(proxy, NULL, &saver))
        s->power_saver = saver;
}

static void scene_power_changed(Scene *s) {
    gboolean battery = on_battery(POWER_SUPPLIES);
    if (battery == s->battery)
        return;
    s->battery = battery;
    scene_sync_pixel_budget(s, TRUE);
    JVal *m = jv_new(J_OBJ);
    jv_set(m, "onBattery", jv_bool(battery));
    jv_set(m, "fps", jv_int(scene_effective_fps(s)));
    jv_set(m, "pixelBudget", jv_int(s->active_pixel_budget));
    scene_tell(s, m);
}

static gboolean on_battery_poll(gpointer data) {
    scene_power_changed(data);
    return G_SOURCE_CONTINUE;
}

static void on_upower_changed(GDBusProxy *p, GVariant *c, GStrv i, gpointer data) {
    (void)p; (void)c; (void)i;
    scene_power_changed(data);
}

/* ---- the fps counter and the live theme ---- */

static void on_counter_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent e, gpointer data) {
    (void)m; (void)f; (void)o; (void)e;
    JVal *msg = jv_new(J_OBJ);
    jv_set(msg, "counter", jv_bool(counter_exists()));
    scene_tell(data, msg);
}

static void scene_install_scripts(Scene *s);
static void scene_apply_background(Scene *s);

/* colors.toml changed: the page starts again under the new colors (window.ambient.theme is frozen).
 * Ignore a transiently missing, empty or half-written file during a theme swap. */
static void scene_reload_theme(Scene *s) {
    if (!is_regular_file(THEME))
        return;
    JVal *theme = parse_theme_toml(THEME);
    if (!theme->items || theme->items->len == 0 || jv_equal(theme, s->theme)) {
        jv_free(theme);
        return;
    }
    jv_free(s->theme);
    s->theme = theme;
    scene_apply_background(s);
    scene_install_scripts(s);
    if (s->vibes && s->view && !setting_url_stripped()) {
        JVal *msg = jv_new(J_OBJ);
        jv_set(msg, "theme", vibes_palette_object(s->theme));
        scene_tell(s, msg);
    } else if (s->view && !setting_url_stripped()) {
        webkit_web_view_reload(s->view);
    }
}

static gboolean on_theme_debounce(gpointer data) {
    Scene *s = data;
    s->theme_debounce = 0;
    scene_reload_theme(s);
    return G_SOURCE_REMOVE;
}

static void scene_rearm_theme_watch(Scene *s) {
    if (s->inotify_fd < 0)
        return;
    if (s->wd_theme >= 0) {
        inotify_rm_watch(s->inotify_fd, s->wd_theme);
        s->wd_theme = -1;
    }
    char *dir = g_path_get_dirname(THEME);
    s->wd_theme = inotify_add_watch(s->inotify_fd, dir, IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_ATTRIB | IN_DELETE_SELF);
    g_free(dir);
}

static gboolean on_inotify(gint fd, GIOCondition cond, gpointer data) {
    Scene *s = data;
    if (!(cond & G_IO_IN))
        return G_SOURCE_CONTINUE;
    uint8_t buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    gboolean touched = FALSE, rearm = FALSE;
    for (;;) {
        ssize_t len = read(fd, buf, sizeof(buf));
        if (len <= 0)
            break;
        for (size_t off = 0; off < (size_t)len;) {
            const struct inotify_event *ev = (const struct inotify_event *)(buf + off);
            if (ev->wd == s->wd_state) {
                if (ev->len && strcmp(ev->name, "theme") == 0)
                    rearm = touched = TRUE;
            } else if (ev->wd == s->wd_theme) {
                if (ev->mask & (IN_DELETE_SELF | IN_IGNORED))
                    rearm = TRUE;
                if (!ev->len || strcmp(ev->name, "colors.toml") == 0)
                    touched = TRUE;
            }
            off += sizeof(struct inotify_event) + ev->len;
        }
    }
    if (rearm)
        scene_rearm_theme_watch(s);
    if (touched) {
        clear_source(&s->theme_debounce);
        s->theme_debounce = g_timeout_add(200, on_theme_debounce, s);
    }
    return G_SOURCE_CONTINUE;
}

static void scene_watch_theme(Scene *s) {
    s->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (s->inotify_fd < 0)
        return;
    if (g_file_test(THEME_STATE_DIR, G_FILE_TEST_IS_DIR))
        s->wd_state = inotify_add_watch(s->inotify_fd, THEME_STATE_DIR, IN_CREATE | IN_MOVED_TO | IN_ATTRIB | IN_CLOSE_WRITE | IN_DELETE);
    scene_rearm_theme_watch(s);
    s->inotify_watch = g_unix_fd_add(s->inotify_fd, G_IO_IN, on_inotify, s);
}

static void scene_watch(Scene *s) {
    if (!s->preview) {
        char *dir = g_path_get_dirname(COUNTER);
        g_mkdir_with_parents(dir, 0755);
        g_free(dir);
        GFile *f = g_file_new_for_path(COUNTER);
        s->counter_monitor = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
        g_object_unref(f);
        if (s->counter_monitor)
            g_signal_connect(s->counter_monitor, "changed", G_CALLBACK(on_counter_changed), s);
    }
    if (s->sysfs_platform_profile && PLATFORM_PROFILE) {
        GFile *f = g_file_new_for_path(PLATFORM_PROFILE);
        s->profile_monitor = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
        g_object_unref(f);
        if (s->profile_monitor)
            g_signal_connect(s->profile_monitor, "changed", G_CALLBACK(on_sysfs_profile_changed), s);
    } else if (s->power_profiles) {
        g_signal_connect(s->power_profiles, "g-properties-changed", G_CALLBACK(on_power_profile_changed), s);
    }
    if (!s->preview && g_strcmp0(s->placement, "background") == 0)
        scene_watch_hyprland(s);
    scene_watch_theme(s);
    scene_sync_governor(s, monotonic_sec());
    if (!s->watch_battery)
        return;
    /* UPower says when the charger comes or goes; without it, look every few
     * seconds, as the supervisor does. */
    s->upower = NULL;
    if (!env_nonempty("OMARCHY_AMBIENT_POWER_SUPPLIES")) {
        s->upower = g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START, NULL,
                                                  "org.freedesktop.UPower", "/org/freedesktop/UPower",
                                                  "org.freedesktop.UPower", NULL, NULL);
        if (s->upower) {
            char *owner = g_dbus_proxy_get_name_owner(s->upower);
            if (!owner)
                g_clear_object(&s->upower);
            g_free(owner);
        }
    }
    if (s->upower)
        g_signal_connect(s->upower, "g-properties-changed", G_CALLBACK(on_upower_changed), s);
    else
        s->battery_poll = g_timeout_add_seconds(5, on_battery_poll, s);
}

/* ---- previewing ---- */

static gboolean on_preview_click(GtkWidget *w, GdkEventButton *event, gpointer data) {
    (void)w; (void)data;
    if (event->button == 1) {
        fputs("click\n", stdout);
        fflush(stdout);
    }
    return FALSE;
}

/* The carousel holds our stdin open while it shows us; when it closes it, or
 * the shell is gone, so is the preview. */
static gboolean on_stdin(gint fd, GIOCondition cond, gpointer data) {
    Scene *s = data;
    if (cond & G_IO_IN) {
        char buf[4096];
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0 && errno == EINTR)
            return G_SOURCE_CONTINUE;
        if (n > 0)
            return G_SOURCE_CONTINUE;
    }
    s->stdin_watch = 0;
    scene_quit(s, 0);
    return G_SOURCE_REMOVE;
}

static void on_leave_poster_ready(GObject *src, GAsyncResult *res, gpointer data) {
    (void)data;
    GError *error = NULL;
    cairo_surface_t *surface = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(src), res, &error);
    if (!surface) {
        fprintf(stderr, "%s: no poster: %s\n", SOURCE, error ? error->message : "no snapshot");
        g_clear_error(&error);
        return;
    }
    char *target = g_strdup_printf("%s/%s.png", POSTERS, SOURCE);
    char *temp = g_strdup_printf("%s/.%s.png.%d", POSTERS, SOURCE, (int)getpid());
    if (g_mkdir_with_parents(POSTERS, 0755) != 0) {
        fprintf(stderr, "%s: no poster: %s: %s\n", SOURCE, POSTERS, g_strerror(errno));
    } else {
        cairo_status_t st = cairo_surface_write_to_png(surface, temp);
        if (st != CAIRO_STATUS_SUCCESS) {
            fprintf(stderr, "%s: no poster: %s\n", SOURCE, cairo_status_to_string(st));
            unlink(temp);
        } else if (rename(temp, target) != 0) {
            fprintf(stderr, "%s: no poster: %s: %s\n", SOURCE, target, g_strerror(errno));
            unlink(temp);
        }
    }
    g_free(temp);
    g_free(target);
    cairo_surface_destroy(surface);
}

static gboolean on_leave_poster(gpointer data) {
    Scene *s = data;
    if (!s->view)
        return G_SOURCE_REMOVE;
    webkit_web_view_get_snapshot(s->view, WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_TRANSPARENT_BACKGROUND,
                                 NULL, on_leave_poster_ready, s);
    return G_SOURCE_REMOVE;
}

/* ---- ending ---- */

static gboolean on_load_failed(WebKitWebView *v, WebKitLoadEvent e, gchar *uri, GError *error, gpointer data) {
    (void)v; (void)e;
    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED))
        return FALSE;
    fprintf(stderr, "%s: %s did not load: %s\n", SOURCE, uri, error ? error->message : "");
    scene_quit(data, 1);
    return TRUE;
}

static void on_web_process_terminated(WebKitWebView *v, WebKitWebProcessTerminationReason reason, gpointer data) {
    (void)v;
    GEnumClass *klass = g_type_class_ref(WEBKIT_TYPE_WEB_PROCESS_TERMINATION_REASON);
    GEnumValue *ev = g_enum_get_value(klass, (gint)reason);
    fprintf(stderr, "%s: the web process ended (%s)\n", SOURCE, ev ? ev->value_nick : "unknown");
    g_type_class_unref(klass);
    scene_quit(data, 1);
}

static void scene_quit(Scene *s, int status) {
    scene_flush_learned(s);
    clear_source(&s->show_timer);
    clear_source(&s->occluded_hide_timer);
    scene_cancel_occluded_reclaim(s);
    clear_source(&s->cold_reclaim_timer);
    clear_source(&s->budget_down_timer);
    clear_source(&s->governor_timer);
    clear_source(&s->hypr_debounce);
    clear_source(&s->hypr_watch);
    clear_source(&s->theme_debounce);
    if (s->hypr_fd >= 0) {
        close(s->hypr_fd);
        s->hypr_fd = -1;
    }
    s->status = status;
    s->quitting = TRUE;
    if (s->in_main && gtk_main_level() > 0)
        gtk_main_quit();
}

static gboolean on_quit_signal(gpointer data) {
    scene_quit(data, 0);
    return G_SOURCE_REMOVE;
}

static void on_window_destroy(GtkWidget *w, gpointer data) {
    (void)w;
    Scene *s = data;
    s->window = NULL;
    s->view = NULL;
    scene_quit(s, 0);
}

/* ---- WebKit setup ---- */

static WebKitMemoryPressureSettings *make_memory_pressure(int limit_mb) {
    WebKitMemoryPressureSettings *p = webkit_memory_pressure_settings_new();
    webkit_memory_pressure_settings_set_memory_limit(p, (guint)limit_mb);
    /* WebKit requires strict > conservative on each call (defaults 0.33 / 0.50),
     * so strict is updated before conservative. */
    webkit_memory_pressure_settings_set_strict_threshold(p, RAM_PROFILE.strict_threshold);
    webkit_memory_pressure_settings_set_conservative_threshold(p, RAM_PROFILE.conservative_threshold);
    webkit_memory_pressure_settings_set_kill_threshold(p, 0.0);
    webkit_memory_pressure_settings_set_poll_interval(p, RAM_PROFILE.poll_interval);
    return p;
}

static void scene_install_scripts(Scene *s) {
    if (!s->content)
        return;
    webkit_user_content_manager_remove_all_scripts(s->content);
    JVal *config = scene_config(s);
    char *json = json_dumps(config);
    jv_free(config);
    char *source = g_strdup_printf("const config = %s;\n%s", json, s->runtime_js ? s->runtime_js : "");
    g_free(json);
    WebKitUserScript *script = webkit_user_script_new(source, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                      WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(s->content, script);
    webkit_user_script_unref(script);
    g_free(source);
    if (s->preview) {
        /* The root's background paints the whole surface, past its clip-path:
         * give the root a see-through one, so the body paints its own inside
         * the clip, and lay the root's color as a shadow that the clip cuts. */
        WebKitUserScript *end = webkit_user_script_new(
            "{ const root = document.documentElement, color = getComputedStyle(root).backgroundColor;"
            "root.style.setProperty('background', 'linear-gradient(transparent, transparent)', 'important');"
            "root.style.setProperty('box-shadow', `inset 0 0 0 100vmax ${color}`, 'important'); }",
            WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(s->content, end);
        webkit_user_script_unref(end);
    }
}

/* The theme's background behind the page (and the window, while the view is hidden). */
static void scene_apply_background(Scene *s) {
    const JVal *bg = jv_get(s->theme, "background");
    g_free(s->bg_hex);
    s->bg_hex = g_strdup((bg && bg->t == J_STR) ? bg->s : "#000000");
    GdkRGBA rgba;
    if (s->preview) {
        /* See-through until the page paints, and outside the slice's shape. */
        gdk_rgba_parse(&rgba, "rgba(0,0,0,0)");
    } else if (!gdk_rgba_parse(&rgba, s->bg_hex)) {
        g_free(s->bg_hex);
        s->bg_hex = g_strdup("#000000");
        gdk_rgba_parse(&rgba, s->bg_hex);
    }
    if (s->view)
        webkit_web_view_set_background_color(s->view, &rgba);
    if (!s->preview && s->window) {
        if (!s->css) {
            s->css = gtk_css_provider_new();
            gtk_style_context_add_provider(gtk_widget_get_style_context(s->window), GTK_STYLE_PROVIDER(s->css),
                                           GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        }
        char *css = g_strdup_printf("window { background-color: %s; }", s->bg_hex);
        gtk_css_provider_load_from_data(s->css, css, -1, NULL);
        g_free(css);
    }
}

static void settings_set(GObject *settings, const char *name, gboolean value) {
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(settings), name))
        g_object_set(settings, name, value, NULL);
}

static WebKitWebContext *make_web_context(void) {
    WebKitMemoryPressureSettings *network = make_memory_pressure(RAM_PROFILE.network_limit_mb);
    webkit_website_data_manager_set_memory_pressure_settings(network);
    webkit_memory_pressure_settings_free(network);

    GObjectClass *klass = g_type_class_ref(WEBKIT_TYPE_WEB_CONTEXT);
    WebKitWebContext *context = NULL;
    if (g_object_class_find_property(klass, "website-data-manager") &&
        g_object_class_find_property(klass, "memory-pressure-settings")) {
        WebKitWebsiteDataManager *data_manager = webkit_website_data_manager_new_ephemeral();
        WebKitMemoryPressureSettings *web = make_memory_pressure(RAM_PROFILE.web_limit_mb);
        if (g_object_class_find_property(klass, "process-swap-on-cross-site-navigation-enabled"))
            context = g_object_new(WEBKIT_TYPE_WEB_CONTEXT, "website-data-manager", data_manager,
                                   "memory-pressure-settings", web,
                                   "process-swap-on-cross-site-navigation-enabled", FALSE, NULL);
        else
            context = g_object_new(WEBKIT_TYPE_WEB_CONTEXT, "website-data-manager", data_manager,
                                   "memory-pressure-settings", web, NULL);
        webkit_memory_pressure_settings_free(web);
        g_object_unref(data_manager);
    }
    g_type_class_unref(klass);
    if (!context)
        context = webkit_web_context_new_ephemeral();
    return context;
}

static Scene *scene_new(gboolean preview, int skew, const char *placement_override) {
    Scene *s = g_new0(Scene, 1);
    s->hypr_fd = -1;
    s->inotify_fd = -1;
    s->wd_state = s->wd_theme = -1;
    s->hypr_buf = g_byte_array_new();
    s->preview = preview;
    s->vibes = is_vibes_mode();
    s->skew = skew;
    s->placement = g_strdup(placement_override ? placement_override
                                               : (env_nonempty("OMARCHY_AMBIENT_PLACEMENT") ? env_nonempty("OMARCHY_AMBIENT_PLACEMENT") : "background"));
    s->output = g_strdup(env_nonempty("OMARCHY_AMBIENT_OUTPUT") ? env_nonempty("OMARCHY_AMBIENT_OUTPUT") : "");
    s->energy_saver = ENERGY_SAVER;
    s->fps = parse_fps(setting("fps"));
    s->rest_fps = !s->energy_saver ? 0 : parse_rest_fps(setting("rest_fps"), REST_AC_FPS);
    if (s->preview)
        s->fps = s->fps ? MIN(s->fps, PREVIEW_FPS) : PREVIEW_FPS;
    const char *res = setting("resolution");
    s->resolution_setting = str_strip_dup(res && *res ? res : "auto");
    s->learned = read_learned(s->resolution_setting);
    jv_set(s->learned, "resolution", jv_str(s->resolution_setting));
    s->learned_written = jv_copy(s->learned);
    s->watch_battery = strcmp(BATTERY_MODE, "20fps") == 0 && has_charger(POWER_SUPPLIES);
    s->battery = s->watch_battery && on_battery(POWER_SUPPLIES);
    s->visible_pct = 100.0;
    s->refresh = parse_refresh(env_get("OMARCHY_AMBIENT_REFRESH"));
    return s;
}

/* Everything WebKit and GTK: after gtk_init. */
static void scene_start(Scene *s, int argc, char **argv) {
    if (reclaim_wanted(s->preview, s->placement, argc, argv)) {
        CgroupReclaimer *r = g_new0(CgroupReclaimer, 1);
        reclaimer_init(r);
        if (r->enabled)
            s->reclaimer = r;
        else
            g_free(r);
    }
    if (!s->fps && !s->preview) {
        s->gpu_meter = g_new0(GpuMeter, 1);
        gpu_meter_init(s->gpu_meter, DRM_SYSFS);
        s->cpu_meter = g_new0(ProcCpuMeter, 1);
        cpu_meter_init(s->cpu_meter, getpid(), PROC_FS, CLK_TCK);
    }
    s->auto_fps = scene_initial_auto_fps(s);
    scene_init_power_profiles(s);
    s->active_pixel_budget = scene_target_pixel_budget(s);
    s->theme = parse_theme_toml(THEME);

    char *runtime_path = g_build_filename(HERE, "runtime.js", NULL);
    s->runtime_js = read_text_file(runtime_path, NULL);
    if (!s->runtime_js) {
        fprintf(stderr, "%s: %s is missing\n", SOURCE, runtime_path);
        exit(1);
    }
    g_free(runtime_path);

    WebKitWebContext *context = make_web_context();
    webkit_web_context_set_cache_model(context, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
    webkit_web_context_register_uri_scheme(context, "ambient", on_ambient_request, s, NULL);
    WebKitSecurityManager *security = webkit_web_context_get_security_manager(context);
    webkit_security_manager_register_uri_scheme_as_secure(security, "ambient");
    webkit_security_manager_register_uri_scheme_as_cors_enabled(security, "ambient");

    s->content = webkit_user_content_manager_new();
    scene_install_scripts(s);
    char *style = g_strdup("html, body { overflow: hidden; cursor: default; -webkit-user-select: none; user-select: none; }");
    if (s->preview) {
        char *clip = slice_clip(s->skew);
        char *with = g_strdup_printf("%s html { clip-path: %s !important; }", style, clip);
        g_free(clip);
        g_free(style);
        style = with;
    }
    WebKitUserStyleSheet *sheet = webkit_user_style_sheet_new(style, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                              WEBKIT_USER_STYLE_LEVEL_USER, NULL, NULL);
    webkit_user_content_manager_add_style_sheet(s->content, sheet);
    webkit_user_style_sheet_unref(sheet);
    g_free(style);
    g_signal_connect(s->content, "script-message-received::ambient", G_CALLBACK(on_script_message), s);
    webkit_user_content_manager_register_script_message_handler(s->content, "ambient");

    const char *debug_setting = setting("debug");
    gboolean debug = debug_setting && strcmp(debug_setting, "1") == 0;
    GObject *settings = G_OBJECT(webkit_settings_new());
    settings_set(settings, "enable-webgl", TRUE);
    webkit_settings_set_hardware_acceleration_policy(WEBKIT_SETTINGS(settings), WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS);
    settings_set(settings, "enable-developer-extras", debug);
    settings_set(settings, "enable-write-console-messages-to-stdout", debug);
    static const char *const off[] = {
        "enable-page-cache", "enable-html5-database", "enable-html5-local-storage", "enable-webaudio",
        "enable-site-specific-quirks", "enable-media-stream", "enable-webrtc", "enable-dns-prefetching",
        "enable-back-forward-navigation-gestures", "enable-smooth-scrolling",
        "javascript-can-open-windows-automatically", "media-playback-requires-user-gesture",
        "allow-file-access-from-file-urls", "allow-universal-access-from-file-urls",
    };
    for (size_t i = 0; i < G_N_ELEMENTS(off); i++)
        settings_set(settings, off[i], FALSE);
    if (s->vibes) {
        gboolean audio_ok = has_gst_autoaudiosink();
        settings_set(settings, "enable-webaudio", audio_ok);
        settings_set(settings, "enable-html5-local-storage", TRUE);
        if (!audio_ok)
            fprintf(stderr, "%s: audio disabled (install gst-plugins-good for Web Audio sound)\n", SOURCE);
    }

    s->view = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", context, "user-content-manager",
                                           s->content, "settings", settings, NULL));
    g_object_unref(settings);
    g_object_unref(context);
    webkit_web_view_set_is_muted(s->view, TRUE);
    g_signal_connect(s->view, "decide-policy", G_CALLBACK(on_decide_policy), s);
    g_signal_connect(s->view, "context-menu", G_CALLBACK(on_context_menu), s);
    g_signal_connect(s->view, "permission-request", G_CALLBACK(on_permission_request), s);
    g_signal_connect(s->view, "create", G_CALLBACK(on_create), s);
    g_signal_connect(s->view, "load-changed", G_CALLBACK(on_load_changed), s);
    g_signal_connect(s->view, "load-failed", G_CALLBACK(on_load_failed), s);
    g_signal_connect(s->view, "web-process-terminated", G_CALLBACK(on_web_process_terminated), s);

    s->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    char *title = g_strdup_printf("omarchy-ambient %s", SOURCE);
    gtk_window_set_title(GTK_WINDOW(s->window), title);
    g_free(title);
    gtk_window_set_decorated(GTK_WINDOW(s->window), FALSE);
    /* Skip GTK 3's redundant full-screen Cairo-GL window background draw behind
     * the WebView; the theme CSS keeps the window themed while the view is
     * hidden under occlusion. */
    gtk_widget_set_app_paintable(s->window, TRUE);
    scene_apply_background(s);
    if (s->preview) {
        GdkVisual *visual = gdk_screen_get_rgba_visual(gtk_widget_get_screen(s->window));
        if (visual)
            gtk_widget_set_visual(s->window, visual);
        g_signal_connect(s->view, "button-release-event", G_CALLBACK(on_preview_click), s);
        s->stdin_watch = g_unix_fd_add(0, G_IO_IN | G_IO_HUP | G_IO_ERR, on_stdin, s);
        char *page = scene_page_name();
        char *resolved = scene_resolve(page);
        if (poster_wanted(resolved) && !setting_url_raw())
            g_timeout_add_seconds(POSTER_AFTER, on_leave_poster, s);
        g_free(resolved);
        g_free(page);
    }

    int width = 1280, height = 720;
    const char *sw = env_get("OMARCHY_AMBIENT_WIDTH"), *sh = env_get("OMARCHY_AMBIENT_HEIGHT");
    const char *sc = env_nonempty("OMARCHY_AMBIENT_SCALE");
    long w, h;
    double scale = 1.0;
    gboolean ok = sw && sh && py_int_parse(sw, &w) && py_int_parse(sh, &h);
    if (ok && sc) {
        char *t = str_strip_dup(sc);
        char *end = NULL;
        scale = g_ascii_strtod(t, &end);
        ok = end && end != t && *end == '\0' && !isnan(scale);
        g_free(t);
        if (scale == 0.0)
            scale = 1.0;
    }
    if (ok && isfinite(w / scale) && isfinite(h / scale)) {
        width = (int)(w / scale);
        height = (int)(h / scale);
    }
    gtk_window_set_default_size(GTK_WINDOW(s->window), width, height);
    gtk_container_add(GTK_CONTAINER(s->window), GTK_WIDGET(s->view));
    g_signal_connect(s->window, "destroy", G_CALLBACK(on_window_destroy), s);

    scene_watch(s);
    s->start_uri = scene_page_uri(s);
    s->show_timer = g_timeout_add(WINDOW_SHOW_FALLBACK_MS, on_show_timeout, s);
    webkit_web_view_load_uri(s->view, s->start_uri);
}

/* ---- --poster: what the scene shows `after` seconds into it, then the end ---- */

typedef struct {
    Scene *scene;
    char *path;
} PosterJob;

static void on_cli_poster_ready(GObject *src, GAsyncResult *res, gpointer data) {
    PosterJob *job = data;
    GError *error = NULL;
    cairo_surface_t *surface = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(src), res, &error);
    int status = 0;
    if (!surface) {
        fprintf(stderr, "%s: no snapshot: %s\n", SOURCE, error ? error->message : "none");
        g_clear_error(&error);
        status = 1;
    } else {
        cairo_status_t st = cairo_surface_write_to_png(surface, job->path);
        if (st != CAIRO_STATUS_SUCCESS) {
            fprintf(stderr, "%s: no snapshot: %s\n", SOURCE, cairo_status_to_string(st));
            status = 1;
        }
        cairo_surface_destroy(surface);
    }
    scene_quit(job->scene, status);
    g_free(job->path);
    g_free(job);
}

static gboolean on_cli_poster_timer(gpointer data) {
    PosterJob *job = data;
    Scene *s = job->scene;
    if (!s->view) {
        g_free(job->path);
        g_free(job);
        return G_SOURCE_REMOVE;
    }
    webkit_web_view_get_snapshot(s->view, WEBKIT_SNAPSHOT_REGION_VISIBLE,
                                 s->preview ? WEBKIT_SNAPSHOT_OPTIONS_TRANSPARENT_BACKGROUND : WEBKIT_SNAPSHOT_OPTIONS_NONE,
                                 NULL, on_cli_poster_ready, job);
    return G_SOURCE_REMOVE;
}

/* =========================================================================
 * Startup: configuration and the environment WebKit is started with
 * ========================================================================= */

static char *resolve_web_assets_dir(void) {
    const char *override = env_nonempty("OMARCHY_AMBIENT_WEB_ASSETS_DIR");
    if (override)
        return resolve_path(override);
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = '\0';
        char *dir = g_path_get_dirname(exe);
        static const char *const rel[] = {".", "web", "../web", "../lib/omarchy-ambient/web", "../share/omarchy-ambient/web"};
        for (size_t i = 0; i < G_N_ELEMENTS(rel); i++) {
            char *cand = g_build_filename(dir, rel[i], NULL);
            char *js = g_build_filename(cand, "runtime.js", NULL);
            gboolean ok = is_regular_file(js);
            g_free(js);
            if (ok) {
                char *real = resolve_path(cand);
                g_free(cand);
                g_free(dir);
                return real;
            }
            g_free(cand);
        }
        g_free(dir);
    }
    static const char *const fallbacks[] = {"/usr/lib/omarchy-ambient/web", "/usr/local/lib/omarchy-ambient/web"};
    for (size_t i = 0; i < G_N_ELEMENTS(fallbacks); i++) {
        char *js = g_build_filename(fallbacks[i], "runtime.js", NULL);
        gboolean ok = is_regular_file(js);
        g_free(js);
        if (ok)
            return resolve_path(fallbacks[i]);
    }
    return g_strdup("/usr/lib/omarchy-ambient/web");
}

static void init_paths(void) {
    const char *src_dir = env_nonempty("OMARCHY_AMBIENT_SOURCE_DIR");
    ROOT = resolve_path(src_dir ? src_dir : ".");
    HERE = resolve_web_assets_dir();
    LIB = g_build_filename(HERE, "lib", NULL);
    SOURCE = env_nonempty("OMARCHY_AMBIENT_SOURCE") ? env_nonempty("OMARCHY_AMBIENT_SOURCE") : "web";
    const char *home = g_get_home_dir();
    const char *xdg_cache = env_nonempty("XDG_CACHE_HOME");
    CACHE = xdg_cache ? g_strdup(xdg_cache) : g_build_filename(home, ".cache", NULL);
    char *learned_name = g_strdup_printf("%s.json", SOURCE);
    LEARNED = g_build_filename(CACHE, "omarchy-ambient", "web", learned_name, NULL);
    g_free(learned_name);
    /* The carousel's F: running scenes show their frame rate while it exists. */
    COUNTER = g_build_filename(CACHE, "omarchy-ttfx-layer", "show-fps", NULL);
    THEME_STATE_DIR = g_build_filename(home, ".local/state/omarchy/current", NULL);
    THEME = g_build_filename(THEME_STATE_DIR, "theme", "colors.toml", NULL);
    const char *supplies = env_nonempty("OMARCHY_AMBIENT_POWER_SUPPLIES");
    POWER_SUPPLIES = g_strdup(supplies ? supplies : "/sys/class/power_supply");
    PLATFORM_PROFILE = resolve_platform_profile_path();
    BATTERY_MODE = env_nonempty("OMARCHY_AMBIENT_ON_BATTERY") ? env_nonempty("OMARCHY_AMBIENT_ON_BATTERY") : "20fps";
    /* The source's pause= as the supervisor read it: none keeps running unseen. */
    char *pause = str_strip_dup(env_nonempty("OMARCHY_AMBIENT_PAUSE") ? env_nonempty("OMARCHY_AMBIENT_PAUSE") : "stop");
    PAUSE_MODE = g_ascii_strdown(pause, -1);
    g_free(pause);
    char *run = runtime_dir();
    ALWAYS_ANIMATE = g_build_filename(run, "omarchy-ambient", "always-animate", NULL);
    g_free(run);
    char *saver = g_ascii_strdown(env_get("OMARCHY_AMBIENT_ENERGY_SAVER") ? env_get("OMARCHY_AMBIENT_ENERGY_SAVER") : "", -1);
    ENERGY_SAVER = strcmp(saver, "0") != 0 && strcmp(saver, "off") != 0 && strcmp(saver, "false") != 0;
    g_free(saver);
    /* Posters the previews leave, for the scenes that bring none. */
    POSTERS = g_build_filename(CACHE, "omarchy-ambient", "web", "posters", NULL);
    DRM_SYSFS = g_strdup(env_nonempty("OMARCHY_AMBIENT_DRM_SYSFS") ? env_nonempty("OMARCHY_AMBIENT_DRM_SYSFS") : "/sys/class/drm");
    PROC_FS = g_strdup(env_nonempty("OMARCHY_AMBIENT_PROC_FS") ? env_nonempty("OMARCHY_AMBIENT_PROC_FS") : "/proc");
    long tck = sysconf(_SC_CLK_TCK);
    CLK_TCK = tck > 0 ? (double)tck : 100.0;
}

/* scene_host.py's module top: every variable WebKit, JSC, Mesa and glibc read
 * at their start, set before gtk_init and the first WebKit object. */
static void apply_pre_webkit_env(void) {
    gboolean has_url = setting_url_stripped();
    TOTAL_RAM_MB = total_ram_mb(NULL);
    RAM_PROFILE = ram_profile(TOTAL_RAM_MB, has_url);
    /* GTK 3 paints the window with GL every frame: mixing GL frames with its
     * shared-memory ones makes Mesa's explicit sync a protocol error on the layer. */
    env_setdefault("GDK_GL", "always");
    /* One Skia GPU painting thread avoids a second Mesa EGL/Skia context;
     * one CPU painting thread avoids extra idle worker threads. */
    env_setdefault("WEBKIT_SKIA_GPU_PAINTING_THREADS", "1");
    env_setdefault("WEBKIT_SKIA_CPU_PAINTING_THREADS", "1");
    /* One garbage collector thread instead of one per core. */
    env_setdefault("JSC_numberOfGCMarkers", "1");
    /* Keep NVIDIA GPUs out of P2 performance state under GL/WebKit contexts. */
    env_setdefault("CUDA_DISABLE_PERF_BOOST", "1");
    /* Ambient scenes run small loops: no upper JIT tiers, a capped JSC heap. */
    env_setdefault("JSC_useFTLJIT", "0");
    env_setdefault("JSC_useDFGJIT", "0");
    env_setdefault("JSC_useConcurrentJIT", "0");
    env_setdefault("JSC_useDOMJIT", "0");
    env_setdefault("JSC_useRegExpJIT", "0");
    env_setdefault("JSC_forceRAMSize", RAM_PROFILE.jsc_ram_size);
    /* Local scenes without WebAssembly don't need Wasm; bmalloc stays on so
     * WebKit's MemoryPressureHandler stays installed. */
    gboolean local_non_wasm = !has_url && !has_wasm(ROOT);
    gboolean very_low_ram = TOTAL_RAM_MB > 0 && TOTAL_RAM_MB <= 2560;
    gboolean force_no_jit = g_strcmp0(env_get("OMARCHY_AMBIENT_FORCE_NO_JIT"), "1") == 0;
    if (local_non_wasm) {
        env_setdefault("JSC_useWasm", "0");
        env_setdefault("MALLOC_ARENA_MAX", "2");
        if (RAM_PROFILE.malloc_trim_threshold)
            env_setdefault("MALLOC_TRIM_THRESHOLD_", RAM_PROFILE.malloc_trim_threshold);
    }
    const char *jit = setting("jit");
    if (jit && strcmp(jit, "0") == 0) {
        if (local_non_wasm && !very_low_ram && !force_no_jit)
            env_setdefault("JSC_jitMemoryReservationSize", "4194304");
        else
            env_setdefault("JSC_useJIT", "0");
    } else if (force_no_jit) {
        env_setdefault("JSC_useJIT", "0");
    } else if (g_strcmp0(env_get("JSC_useFTLJIT"), "0") == 0 && g_strcmp0(env_get("JSC_useDFGJIT"), "0") == 0) {
        /* Only the Baseline JIT is left: it runs as fast in a pool this size.
         * JSC_jitMemoryReservationSize in the environment wins. */
        if (!getenv("JSC_jitMemoryReservationSize"))
            setenv("JSC_jitMemoryReservationSize", jit_reservation_size(ROOT, has_url), 0);
    }
    /* glibc read MALLOC_* when this process started: the same limits for it
     * now, through mallopt (WebKit's children read the environment). */
    long arena;
    if (py_int_parse(env_get("MALLOC_ARENA_MAX"), &arena) && arena > 0)
        mallopt(M_ARENA_MAX, (int)arena);
    long trim;
    if (py_int_parse(env_get("MALLOC_TRIM_THRESHOLD_"), &trim) && trim > 0) {
        mallopt(M_TRIM_THRESHOLD, (int)MIN(trim, INT_MAX));
        /* A fixed trim threshold also fixes the mmap threshold: keep glibc's default. */
        mallopt(M_MMAP_THRESHOLD, 128 * 1024);
    }
}

/* =========================================================================
 * --check: WebKitGTK 4.1 is there and usable, without a display
 * ========================================================================= */

static int run_check(void) {
    init_paths();
    int bad = 0;
    printf("webkit2gtk-4.1 %u.%u.%u (built against %d.%d.%d)\n", webkit_get_major_version(), webkit_get_minor_version(),
           webkit_get_micro_version(), WEBKIT_MAJOR_VERSION, WEBKIT_MINOR_VERSION, WEBKIT_MICRO_VERSION);
    printf("gtk %u.%u.%u\n", gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
    if (webkit_get_major_version() < 2 || (webkit_get_major_version() == 2 && webkit_get_minor_version() < 40)) {
        fprintf(stderr, "check: WebKitGTK 2.40 or newer is needed\n");
        bad = 1;
    }
    static const char *const assets[] = {"runtime.js", "svg-stage.html", "lib/three/three.module.js"};
    for (size_t i = 0; i < G_N_ELEMENTS(assets); i++) {
        char *p = g_build_filename(HERE, assets[i], NULL);
        gboolean ok = is_regular_file(p);
        printf("%s %s\n", ok ? "ok" : "MISSING", p);
        if (!ok && i < 2)
            bad = 1;
        g_free(p);
    }
    /* Boxed objects that need neither a display nor GTK (a WebKitSettings or
     * WebKitWebView would reach for GTK's style machinery). */
    WebKitMemoryPressureSettings *mp = webkit_memory_pressure_settings_new();
    WebKitUserScript *script = webkit_user_script_new("void 0", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                      WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    gboolean ok = mp != NULL && script != NULL;
    if (mp)
        webkit_memory_pressure_settings_free(mp);
    if (script)
        webkit_user_script_unref(script);
    if (!ok) {
        fprintf(stderr, "check: WebKit objects could not be made\n");
        bad = 1;
    }
    printf("%s\n", bad ? "check failed" : "ok webkit2gtk-4.1 ready");
    return bad ? 2 : 0;
}

/* =========================================================================
 * --self-test: the pure parts, on fixtures in a private temporary directory.
 * Fixtures never point outside it; cleanup unlinks each path it made (links
 * themselves, never their targets) and never walks a tree.
 * ========================================================================= */

static int st_failures;
static GPtrArray *st_made; /* paths in creation order */
static char *st_dir;

static void st_check(gboolean ok, const char *name, const char *detail) {
    if (ok) {
        printf("ok %s\n", name);
    } else {
        printf("FAIL %s%s%s\n", name, detail ? ": " : "", detail ? detail : "");
        st_failures++;
    }
}

static void st_check_str(const char *got, const char *want, const char *name) {
    gboolean ok = g_strcmp0(got, want) == 0;
    char *detail = ok ? NULL : g_strdup_printf("got [%s] want [%s]", got ? got : "(null)", want ? want : "(null)");
    st_check(ok, name, detail);
    g_free(detail);
}

static void st_check_int(long long got, long long want, const char *name) {
    char *detail = got == want ? NULL : g_strdup_printf("got %lld want %lld", got, want);
    st_check(got == want, name, detail);
    g_free(detail);
}

static char *st_path(const char *rel) { return g_build_filename(st_dir, rel, NULL); }

static char *st_mkdir(const char *rel) {
    char *p = st_path(rel);
    /* One level at a time, so each directory made is remembered for cleanup. */
    char **parts = g_strsplit(rel, "/", -1);
    GString *acc = g_string_new(st_dir);
    for (int i = 0; parts[i]; i++) {
        if (!parts[i][0])
            continue;
        g_string_append_c(acc, '/');
        g_string_append(acc, parts[i]);
        if (mkdir(acc->str, 0700) == 0)
            g_ptr_array_add(st_made, g_strdup(acc->str));
    }
    g_string_free(acc, TRUE);
    g_strfreev(parts);
    return p;
}

static char *st_write(const char *rel, const char *content) {
    char *dir = g_path_get_dirname(rel);
    if (strcmp(dir, ".") != 0)
        g_free(st_mkdir(dir));
    g_free(dir);
    char *p = st_path(rel);
    gboolean existed = path_exists(p);
    g_file_set_contents(p, content, -1, NULL);
    if (!existed)
        g_ptr_array_add(st_made, g_strdup(p));
    return p;
}

/* A link inside the fixture directory to another fixture path. */
static char *st_symlink(const char *target_rel, const char *link_rel) {
    char *target = st_path(target_rel);
    char *link = st_path(link_rel);
    if (symlink(target, link) == 0)
        g_ptr_array_add(st_made, g_strdup(link));
    g_free(target);
    return link;
}

static void st_cleanup(void) {
    for (guint i = st_made->len; i > 0; i--) {
        const char *p = g_ptr_array_index(st_made, i - 1);
        struct stat st;
        if (lstat(p, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode))
            rmdir(p);
        else
            unlink(p);
    }
    /* Files a test made through the code under test (the learned file). */
    rmdir(st_dir);
}

static Scene *st_scene(void) {
    Scene *s = g_new0(Scene, 1);
    s->hypr_fd = -1;
    s->inotify_fd = -1;
    s->hypr_buf = g_byte_array_new();
    s->placement = g_strdup("background");
    s->output = g_strdup("DP-1");
    s->energy_saver = TRUE;
    s->rest_fps = REST_AC_FPS;
    s->resolution_setting = g_strdup("auto");
    s->learned = jv_new(J_OBJ);
    jv_set(s->learned, "resolution", jv_str("auto"));
    s->learned_written = jv_copy(s->learned);
    s->visible_pct = 100.0;
    s->auto_fps = scene_initial_auto_fps(s);
    s->active_pixel_budget = scene_target_pixel_budget(s);
    s->theme = jv_new(J_OBJ);
    return s;
}

static void st_scene_free(Scene *s) {
    clear_source(&s->budget_down_timer);
    clear_source(&s->governor_timer);
    clear_source(&s->occluded_hide_timer);
    clear_source(&s->occluded_reclaim_timer);
    clear_source(&s->learned_timer);
    clear_source(&s->hypr_debounce);
    jv_free(s->learned);
    jv_free(s->learned_written);
    jv_free(s->theme);
    g_byte_array_free(s->hypr_buf, TRUE);
    g_free(s->placement);
    g_free(s->output);
    g_free(s->resolution_setting);
    g_free(s);
}

static void st_json(void) {
    JVal *v = json_parse("{\"a\": 1, \"b\": [true, null, 2.5], \"c\": \"\\u00e9\\ud83d\\ude00\", \"a\": 3}", -1);
    char *out = json_dumps(v);
    st_check_str(out, "{\"a\": 3, \"b\": [true, null, 2.5], \"c\": \"\\u00e9\\ud83d\\ude00\"}", "json round trip (dup key, ensure_ascii)");
    g_free(out);
    jv_free(v);
    st_check(json_parse("{\"a\": 1,}", -1) == NULL && json_parse("[1] x", -1) == NULL, "json rejects malformed", NULL);
    static const struct { double v; const char *want; } floats[] = {
        {59.95, "59.95"}, {1e16, "1e+16"}, {1e-5, "1e-05"}, {100.0, "100.0"}, {0.1, "0.1"}, {123456.5, "123456.5"},
    };
    gboolean ok = TRUE;
    for (size_t i = 0; i < G_N_ELEMENTS(floats); i++) {
        GString *g = g_string_new(NULL);
        py_float_repr(g, floats[i].v);
        if (strcmp(g->str, floats[i].want) != 0) {
            printf("  float %s -> %s\n", floats[i].want, g->str);
            ok = FALSE;
        }
        g_string_free(g, TRUE);
    }
    st_check(ok, "json float repr matches Python", NULL);
    JVal *a = json_parse("{\"x\": 1, \"y\": 2.0}", -1), *b = json_parse("{\"y\": 2, \"x\": true}", -1);
    st_check(jv_equal(a, b), "json equality like Python dicts", NULL);
    jv_free(a);
    jv_free(b);
}

static void st_ram(void) {
    char *saved1 = g_strdup(getenv("OMARCHY_AMBIENT_TEST_MEM_MB"));
    char *saved2 = g_strdup(getenv("OMARCHY_AMBIENT_MEM_MB"));
    unsetenv("OMARCHY_AMBIENT_TEST_MEM_MB");
    unsetenv("OMARCHY_AMBIENT_MEM_MB");
    char *mi = st_write("meminfo", "MemFree:  100 kB\nMemTotal:       16318464 kB\n");
    st_check_int(total_ram_mb(mi), 15936, "total_ram_mb reads MemTotal");
    setenv("OMARCHY_AMBIENT_MEM_MB", "3000", 1);
    st_check_int(total_ram_mb(mi), 3000, "total_ram_mb OMARCHY_AMBIENT_MEM_MB override");
    setenv("OMARCHY_AMBIENT_TEST_MEM_MB", "2048", 1);
    st_check_int(total_ram_mb(mi), 2048, "total_ram_mb OMARCHY_AMBIENT_TEST_MEM_MB wins");
    setenv("OMARCHY_AMBIENT_TEST_MEM_MB", "-5", 1);
    unsetenv("OMARCHY_AMBIENT_MEM_MB");
    st_check_int(total_ram_mb(mi), 15936, "total_ram_mb ignores a bad override");
    unsetenv("OMARCHY_AMBIENT_TEST_MEM_MB");
    if (saved1)
        setenv("OMARCHY_AMBIENT_TEST_MEM_MB", saved1, 1);
    if (saved2)
        setenv("OMARCHY_AMBIENT_MEM_MB", saved2, 1);
    g_free(saved1);
    g_free(saved2);
    g_free(mi);

    RamProfile vl = ram_profile(2048, FALSE), l = ram_profile(4096, TRUE), m = ram_profile(8192, FALSE),
               h = ram_profile(32768, TRUE), u = ram_profile(0, FALSE);
    st_check(vl.low_ram && vl.auto_ac_fps == 20 && vl.web_limit_mb == 96 && vl.network_limit_mb == 10 &&
                 !strcmp(vl.jsc_ram_size, "33554432") && !strcmp(vl.malloc_trim_threshold, "65536") &&
                 vl.pixel_budget_ac == PIXEL_BUDGET_LOW && vl.poll_interval == 5.0,
             "ram_profile very low (2 GiB)", NULL);
    st_check(l.low_ram && l.auto_ac_fps == 24 && l.web_limit_mb == 112 && l.network_limit_mb == 24 &&
                 l.conservative_threshold == 0.35 && l.strict_threshold == 0.60,
             "ram_profile low (4 GiB, url)", NULL);
    st_check(m.mid_ram && !m.low_ram && m.web_limit_mb == 128 && m.pixel_budget_ac == PIXEL_BUDGET_MID &&
                 m.malloc_trim_threshold == NULL && m.poll_interval == 10.0,
             "ram_profile mid (8 GiB)", NULL);
    st_check(!h.low_ram && !h.mid_ram && h.web_limit_mb == 192 && h.network_limit_mb == 48 &&
                 h.pixel_budget_ac == PIXEL_BUDGET_HIGH && h.strict_threshold == 0.75,
             "ram_profile high (32 GiB, url)", NULL);
    st_check(!u.low_ram && !u.mid_ram && u.web_limit_mb == 192, "ram_profile unknown RAM is high", NULL);
}

static void st_wasm(void) {
    char *plain = st_mkdir("wasm-plain");
    g_free(st_write("wasm-plain/index.html", "<html><script src=app.js></script></html>"));
    g_free(st_write("wasm-plain/app.js", "requestAnimationFrame(() => {})"));
    g_free(st_write("wasm-plain/notes.txt", "wasm in a text file does not count"));
    st_check(!has_wasm(plain) && !references_wasm(plain), "no wasm in a plain scene", NULL);
    st_check_str(jit_reservation_size(plain, FALSE), "8388608", "JIT pool 8 MiB for a local non-Wasm scene");
    st_check_str(jit_reservation_size(plain, TRUE), "16777216", "JIT pool 16 MiB for a url scene");
    char *named = st_mkdir("wasm-named/sub");
    g_free(st_write("wasm-named/index.html", "<html></html>"));
    g_free(st_write("wasm-named/sub/x.mjs", "await WebAssembly.instantiate(bytes)"));
    char *named_root = st_path("wasm-named");
    st_check(!has_wasm(named_root) && references_wasm(named_root), "a script naming WebAssembly", NULL);
    st_check_str(jit_reservation_size(named_root, FALSE), "16777216", "JIT pool 16 MiB for a Wasm scene");
    g_free(st_write("wasm-named/sub/m.wasm", "\0asm"));
    st_check(has_wasm(named_root), "has_wasm finds a .wasm file", NULL);
    char *missing = st_path("wasm-missing");
    st_check(!has_wasm(missing) && !references_wasm(missing), "missing directory: no wasm", NULL);
    g_free(plain);
    g_free(named);
    g_free(named_root);
    g_free(missing);
}

static void st_cgroup(void) {
    char *cg = st_write("proc-cgroup", "0::/user.slice/user-1000.slice/omarchy-ambient-web-DP-1-42.scope\n");
    char *own = own_cgroup(cg);
    st_check_str(own, "/user.slice/user-1000.slice/omarchy-ambient-web-DP-1-42.scope", "own_cgroup");
    g_free(own);
    char *deleted = st_write("proc-cgroup-deleted", "0::/user.slice/omarchy-ambient-web-x.scope (deleted)\n");
    char *dotdot = st_write("proc-cgroup-dotdot", "0::/user.slice/../omarchy-ambient-web-x.scope\n");
    char *v1 = st_write("proc-cgroup-v1", "1:name=systemd:/x\n");
    char *a = own_cgroup(deleted), *b = own_cgroup(dotdot), *c = own_cgroup(v1);
    st_check(!a && !b && !c, "own_cgroup refuses (deleted), .. and no v2 line", NULL);
    g_free(a); g_free(b); g_free(c);

    char *noswap = st_write("swaps-none", "Filename\tType\tSize\tUsed\tPriority\n");
    char *zero = st_write("swaps-zero", "Filename\tType\tSize\tUsed\tPriority\n/dev/zram0 partition 0 0 100\n");
    char *zram = st_write("swaps-zram", "Filename\tType\tSize\tUsed\tPriority\n/dev/zram0                              partition\t8388604\t0\t100\n");
    st_check(!swap_active(noswap) && !swap_active(zero) && swap_active(zram), "swap_active", NULL);

    char *fs = st_mkdir("cgfs/user.slice/user-1000.slice/omarchy-ambient-web-DP-1-42.scope");
    g_free(fs);
    char *reclaim = st_write("cgfs/user.slice/user-1000.slice/omarchy-ambient-web-DP-1-42.scope/memory.reclaim", "");
    char *cgfs = st_path("cgfs");
    char *got = reclaim_file(cg, cgfs, zram);
    st_check_str(got, reclaim, "reclaim_file: own scope, writable, swap on");
    g_free(got);
    got = reclaim_file(cg, cgfs, noswap);
    st_check(got == NULL, "reclaim_file: no swap, no reclaim", NULL);
    g_free(got);
    char *app = st_write("proc-cgroup-app", "0::/user.slice/user-1000.slice/app.slice/foo.scope\n");
    char *noscope = st_write("proc-cgroup-noscope", "0::/user.slice/omarchy-ambient-web-DP-1-42.service\n");
    char *g1 = reclaim_file(app, cgfs, zram), *g2 = reclaim_file(noscope, cgfs, zram), *g3 = reclaim_file(deleted, cgfs, zram);
    st_check(!g1 && !g2 && !g3, "reclaim_file: never another cgroup", NULL);
    g_free(g1); g_free(g2); g_free(g3);
    char *missing_fs = st_path("cgfs-missing");
    got = reclaim_file(cg, missing_fs, zram);
    st_check(got == NULL, "reclaim_file: memory.reclaim missing", NULL);
    g_free(got);

    char *argv_bg[] = {"host", NULL};
    char *argv_poster[] = {"host", "--poster", "/x.png", NULL};
    st_check(reclaim_wanted(FALSE, "background", 1, argv_bg) && !reclaim_wanted(TRUE, "background", 1, argv_bg) &&
                 !reclaim_wanted(FALSE, "screensaver", 1, argv_bg) && !reclaim_wanted(FALSE, "background", 3, argv_poster),
             "reclaim_wanted: background only", NULL);
    CgroupReclaimer off = {0};
    pthread_mutex_init(&off.lock, NULL);
    st_check(!reclaimer_request(&off, 1024), "CgroupReclaimer off asks nothing", NULL);
    g_free(cg); g_free(deleted); g_free(dotdot); g_free(v1); g_free(noswap); g_free(zero); g_free(zram);
    g_free(reclaim); g_free(cgfs); g_free(app); g_free(noscope); g_free(missing_fs);
}

static void st_clip(void) {
    char *c0 = slice_clip(0), *c40 = slice_clip(40), *cm = slice_clip(-40);
    st_check_str(c0, "polygon(2px 2px, calc(100% - 2px) 2px, calc(100% - 2px) calc(100% - 2px), 2px calc(100% - 2px))", "slice_clip(0)");
    st_check_str(c40, "polygon(42px 2px, calc(100% - 2px) 2px, calc(100% - 42px) calc(100% - 2px), 2px calc(100% - 2px))", "slice_clip(40)");
    st_check_str(cm, "polygon(2px 2px, calc(100% - 42px) 2px, calc(100% - 2px) calc(100% - 2px), 42px calc(100% - 2px))", "slice_clip(-40)");
    g_free(c0); g_free(c40); g_free(cm);
    int skew = 99;
    char *a1[] = {"h", "--preview", "500"};
    char *a2[] = {"h", "--preview"};
    char *a3[] = {"h", "--preview", "x"};
    char *a4[] = {"h", "x"};
    gboolean p1 = preview_skew(3, a1, &skew);
    int s1 = skew;
    gboolean p2 = preview_skew(2, a2, &skew);
    int s2 = skew;
    gboolean p3 = preview_skew(3, a3, &skew);
    int s3 = skew;
    st_check(p1 && s1 == 200 && p2 && s2 == 0 && p3 && s3 == 0 && !preview_skew(2, a4, &skew), "preview_skew", NULL);
}

static void st_serving(void) {
    char *root = st_mkdir("scene/sub");
    g_free(root);
    g_free(st_write("scene/index.html", "<html></html>"));
    g_free(st_write("scene/sub/a.js", "1"));
    g_free(st_write("outside/secret.txt", "secret"));
    g_free(st_write("web/svg-stage.html", "<html></html>"));
    g_free(st_write("web/lib/three/three.module.js", "export {}"));
    g_free(st_write("web/lib-outside.js", "x"));
    g_free(st_symlink("outside/secret.txt", "scene/escape"));
    g_free(st_symlink("outside", "scene/escape-dir"));
    g_free(st_symlink("scene/sub/a.js", "scene/inside"));
    char *r = st_path("scene"), *here = st_path("web"), *lib = st_path("web/lib");
    char *rr = resolve_path(r), *rh = resolve_path(here);
    char *got = resolve_scene_file(rr, rh, lib, "index.html");
    char *want = g_build_filename(rr, "index.html", NULL);
    st_check_str(got, want, "ambient:// serves the page");
    g_free(got); g_free(want);
    got = resolve_scene_file(rr, rh, lib, "sub/../sub/a.js");
    st_check(got != NULL, "ambient:// serves sub/../sub/a.js", NULL);
    g_free(got);
    got = resolve_scene_file(rr, rh, lib, "inside");
    st_check(got != NULL && g_str_has_suffix(got, "/scene/sub/a.js"), "ambient:// a link inside the scene", NULL);
    g_free(got);
    const char *bad[] = {"../outside/secret.txt", "escape", "escape-dir/secret.txt", "sub/../../outside/secret.txt",
                         "/etc/passwd", "sub", "_ambient/../lib-outside.js", "_ambient/../../outside/secret.txt", "missing.html"};
    gboolean all_refused = TRUE;
    for (size_t i = 0; i < G_N_ELEMENTS(bad); i++) {
        char *g = resolve_scene_file(rr, rh, lib, bad[i]);
        if (g) {
            printf("  served %s -> %s\n", bad[i], g);
            all_refused = FALSE;
        }
        g_free(g);
    }
    st_check(all_refused, "ambient:// refuses traversal, link escapes, directories", NULL);
    got = resolve_scene_file(rr, rh, lib, "_ambient/three/three.module.js");
    st_check(got != NULL && g_str_has_suffix(got, "/web/lib/three/three.module.js"), "ambient:// _ambient/ serves the bundled library", NULL);
    g_free(got);
    got = resolve_scene_file(rr, rh, lib, "_ambient/svg-stage.html");
    st_check(got != NULL && g_str_has_suffix(got, "/web/svg-stage.html"), "ambient:// _ambient/svg-stage.html", NULL);
    g_free(got);
    char *q1 = request_relative("/"), *q2 = request_relative("/sub/a%20b.js"), *q3 = request_relative("/a%00b"),
         *q4 = request_relative("//%2e%2e/x");
    st_check(!g_strcmp0(q1, "index.html") && !g_strcmp0(q2, "sub/a b.js") && q3 == NULL && !g_strcmp0(q4, "../x"),
             "request path unquoting (NUL refused)", NULL);
    g_free(q1); g_free(q2); g_free(q3); g_free(q4);
    st_check(!strcmp(guess_mime_type("a.MJS"), "text/javascript") && !strcmp(guess_mime_type("m.wasm"), "application/wasm") &&
                 !strcmp(guess_mime_type("x.glb"), "model/gltf-binary") && !strcmp(guess_mime_type("s.frag"), "text/plain") &&
                 !strcmp(guess_mime_type("noext"), "application/octet-stream"),
             "mime types", NULL);
    g_free(r); g_free(here); g_free(lib); g_free(rr); g_free(rh);
}

static void st_theme(void) {
    char *t = st_write("colors.toml",
                       "# Tokyo Night\naccent = \"#7aa2f7\"\nbackground = \"#1a1b26\" # trailing\n"
                       "foreground = '#c0caf5'\nopacity = 0.9\n\"quoted key\" = \"q\\u00e9\"\n"
                       "[extra]\nnested = \"no\"\n");
    JVal *v = parse_theme_toml(t);
    char *json = json_dumps(v);
    st_check_str(json, "{\"accent\": \"#7aa2f7\", \"background\": \"#1a1b26\", \"foreground\": \"#c0caf5\", \"quoted key\": \"q\\u00e9\"}",
                 "colors.toml top-level strings");
    g_free(json);
    jv_free(v);
    char *dup = st_write("colors-dup.toml", "background = \"#000\"\nbackground = \"#111\"\n");
    char *broken = st_write("colors-broken.toml", "background = \"#000\n");
    char *missing = st_path("colors-missing.toml");
    JVal *d = parse_theme_toml(dup), *b = parse_theme_toml(broken), *m = parse_theme_toml(missing);
    st_check(d->keys->len == 0 && b->keys->len == 0 && m->keys->len == 0, "colors.toml invalid or missing is {}", NULL);
    jv_free(d); jv_free(b); jv_free(m);
    g_free(t); g_free(dup); g_free(broken); g_free(missing);
}

static void st_parsers(void) {
    st_check(parse_fps("60") == 60 && parse_fps(" 30 ") == 30 && parse_fps("0") == 0 && parse_fps("241") == 0 &&
                 parse_fps("abc") == 0 && parse_fps(NULL) == 0 && parse_fps("+5") == 0 && parse_fps("240") == 240,
             "parse_fps", NULL);
    st_check(parse_rest_fps(NULL, 10) == 10 && parse_rest_fps("0", 10) == 0 && parse_rest_fps(" 5 ", 10) == 5 &&
                 parse_rest_fps("x", 10) == 10 && parse_rest_fps("00", 10) == 10 && parse_rest_fps("300", 7) == 7,
             "parse_rest_fps", NULL);
    static const struct { const char *in; gboolean is_auto; int steps; } res[] = {
        {"auto", TRUE, 0}, {NULL, TRUE, 0}, {"", TRUE, 0}, {"auto+3", TRUE, 3}, {"auto-2", TRUE, -2}, {"4", FALSE, 4},
        {"12", FALSE, 8}, {"-9", FALSE, -8}, {"abc", TRUE, 0}, {"autox", TRUE, 0}, {"auto+1_0", TRUE, 8}, {" auto ", TRUE, 0},
    };
    gboolean ok = TRUE;
    for (size_t i = 0; i < G_N_ELEMENTS(res); i++) {
        Resolution r = parse_resolution(res[i].in);
        if (r.is_auto != res[i].is_auto || r.steps != res[i].steps) {
            printf("  resolution [%s] -> %d %d\n", res[i].in ? res[i].in : "None", r.is_auto, r.steps);
            ok = FALSE;
        }
    }
    st_check(ok, "parse_resolution", NULL);
    st_check(fabs(parse_refresh("59.95") - 59.95) < 1e-9 && parse_refresh("0") == 0 && parse_refresh("2000") == 0 &&
                 parse_refresh("x") == 0 && parse_refresh(NULL) == 0 && parse_refresh("144") == 144,
             "parse_refresh", NULL);
}

static void st_meters(void) {
    char *drm = st_mkdir("drm/card0/gt/gt0");
    g_free(drm);
    char *rc6 = st_write("drm/card0/gt/gt0/rc6_residency_ms", "1000\n");
    g_free(st_write("drm/card0-HDMI-A-1/status", "connected"));
    char *drm_root = st_path("drm");
    GpuMeter m;
    gpu_meter_init(&m, drm_root);
    st_check(m.kind == GPU_RC6 && m.n_paths == 1, "GpuMeter finds Intel RC6 residency", NULL);
    gpu_meter_prime(&m, 0.0);
    g_file_set_contents(rc6, "1500\n", -1, NULL);
    double pct = -1;
    gboolean got = gpu_meter_sample(&m, 1.0, &pct);
    st_check(got && fabs(pct - 50.0) < 1e-6, "GpuMeter RC6 busy 50%", NULL);
    g_file_set_contents(rc6, "2490\n", -1, NULL);
    gpu_meter_set_baseline(&m, 20.0);
    got = gpu_meter_sample(&m, 2.0, &pct);
    st_check(got && fabs(pct - 0.2) < 1e-6 && m.baseline == GOVERNOR_MAX_GPU_BASELINE,
             "GpuMeter baseline capped at 8%, floor at 20% of raw", NULL);
    gpu_meter_clear(&m);

    g_free(st_write("drm-amd/card1/device/gpu_busy_percent", "42\n"));
    char *amd = st_path("drm-amd");
    gpu_meter_init(&m, amd);
    got = m.kind == GPU_BUSY_PERCENT && gpu_meter_sample(&m, 0.0, &pct);
    st_check(got && pct == 42.0, "GpuMeter AMD gpu_busy_percent", NULL);
    gpu_meter_clear(&m);

    g_free(st_write("drm-agx/card0/device/agx_stats", "foo 1\nbusy_ns: 1000\n"));
    char *agx = st_path("drm-agx");
    gpu_meter_init(&m, agx);
    gpu_meter_prime(&m, 0.0);
    char *agx_file = st_path("drm-agx/card0/device/agx_stats");
    g_file_set_contents(agx_file, "busy_ns=250001000\n", -1, NULL);
    got = m.kind == GPU_AGX_BUSY_NS && gpu_meter_sample(&m, 1.0, &pct);
    st_check(got && fabs(pct - 25.0) < 1e-6, "GpuMeter Apple AGX busy_ns", NULL);
    gpu_meter_clear(&m);
    uint64_t ns = 0;
    st_check(parse_agx_busy_ns("busy_nsX 5\nbusy_ns 12a\n  busy_ns:\t77 x\n", &ns) && ns == 77 &&
                 !parse_agx_busy_ns("busy_ns\nbusy_ns: \n", &ns),
             "agx_stats busy_ns parsing", NULL);

    g_free(st_write("proc/100/stat", "100 (omarchy (amb) web) S 1 100 100 0 -1 4194560 0 0 0 0 30 20 0 0 20 0 1 0\n"));
    g_free(st_write("proc/100/task/100/children", "200 300 "));
    char *web = st_write("proc/200/stat", "200 (WebKitWebProcess) S 100 100 100 0 -1 0 0 0 0 0 100 0 0 0 20 0 1 0\n");
    g_free(st_write("proc/300/stat", "300 (WebKitNetworkProcess) S 100 100 100 0 -1 0 0 0 0 0 999 0 0 0 20 0 1 0\n"));
    char *proc = st_path("proc");
    ProcCpuMeter c;
    cpu_meter_init(&c, 100, proc, 100.0);
    cpu_meter_prime(&c, 0.0);
    st_check(c.web_pids->len == 1 && g_array_index(c.web_pids, pid_t, 0) == 200, "ProcCpuMeter finds WebKitWebProcess only", NULL);
    g_file_set_contents(web, "200 (WebKitWebProcess) S 100 100 100 0 -1 0 0 0 0 0 140 10 0 0 20 0 1 0\n", -1, NULL);
    got = cpu_meter_sample(&c, 2.0, &pct);
    st_check(got && fabs(pct - 25.0) < 1e-6, "ProcCpuMeter 50 ticks over 2 s = 25%", NULL);
    g_file_set_contents(web, "200 (WebKitWebProcess) S 100 100 100 0 -1 0 0 0 0 0 1 0 0 0 20 0 1 0\n", -1, NULL);
    st_check(!cpu_meter_sample(&c, 3.0, &pct), "ProcCpuMeter ignores ticks going backwards", NULL);
    cpu_meter_clear(&c);
    g_free(rc6); g_free(drm_root); g_free(amd); g_free(agx); g_free(agx_file); g_free(web); g_free(proc);
}

static void st_power(void) {
    g_free(st_write("supply/AC/type", "Mains\n"));
    char *online = st_write("supply/AC/online", "0\n");
    g_free(st_write("supply/BAT0/type", "Battery\n"));
    char *supply = st_path("supply");
    st_check(has_charger(supply) && on_battery(supply), "on_battery: charger offline", NULL);
    g_file_set_contents(online, "1\n", -1, NULL);
    st_check(!on_battery(supply), "on_battery: charger online", NULL);
    g_free(st_write("desktop/BAT9/type", "Battery\n"));
    char *desktop = st_path("desktop"), *none = st_path("no-supplies");
    st_check(!has_charger(desktop) && !on_battery(desktop) && !has_charger(none) && !on_battery(none),
             "no charger: never on battery", NULL);
    char *prof = st_write("platform_profile", "Low-Power\n");
    char *p = read_platform_profile(prof);
    char *empty = st_write("platform_profile_empty", "\n");
    char *e = read_platform_profile(empty);
    st_check(profile_is_saver(p) && e == NULL && !profile_is_saver("balanced") && profile_is_saver("power-saver"),
             "platform profile low-power / power-saver", NULL);
    g_free(p); g_free(e); g_free(prof); g_free(empty); g_free(online); g_free(supply); g_free(desktop); g_free(none);

    Scene *s = st_scene();
    st_check(s->auto_fps == 60 && scene_effective_fps(s) == 60 && s->active_pixel_budget == PIXEL_BUDGET_HIGH,
             "energy saver: AC, visible, 60 fps auto", NULL);
    s->battery = TRUE;
    st_check(scene_effective_fps(s) == BATTERY_FPS && scene_target_pixel_budget(s) == PIXEL_BUDGET_MID,
             "energy saver: battery caps 20 fps and the mid budget", NULL);
    s->power_saver = TRUE;
    st_check(scene_effective_fps(s) == POWER_SAVER_BATTERY_FPS, "energy saver: power saver on battery 10 fps", NULL);
    s->cursor_over_window = TRUE;
    st_check(scene_effective_fps(s) == REST_BATTERY_FPS && scene_is_resting(s), "energy saver: resting on battery 6 fps", NULL);
    s->battery = s->power_saver = FALSE;
    st_check(scene_effective_fps(s) == REST_AC_FPS, "energy saver: resting on AC 10 fps", NULL);
    s->energy_saver = FALSE;
    s->battery = TRUE;
    st_check(scene_effective_fps(s) == 60 && !scene_is_resting(s) && scene_target_pixel_budget(s) == PIXEL_BUDGET_HIGH,
             "energy saver off: no caps", NULL);
    s->energy_saver = TRUE;
    s->battery = FALSE;
    s->cursor_over_window = FALSE;
    s->visible_pct = 30.0;
    st_check(scene_target_pixel_budget(s) == PIXEL_BUDGET_MID, "pixel budget: 30% visible is mid", NULL);
    s->visible_pct = 10.0;
    st_check(scene_target_pixel_budget(s) == PIXEL_BUDGET_LOW, "pixel budget: 10% visible is low", NULL);
    s->refresh = 50.0;
    int levels[N_GOVERNOR_LEVELS];
    int n = scene_allowed_levels(s, levels);
    st_check(n == 5 && levels[n - 1] == 40, "governor levels under a 50 Hz display", NULL);
    s->refresh = 0;
    jv_set(s->learned, "fps", jv_int(33));
    st_check(scene_initial_auto_fps(s) == 30, "learned 33 fps starts at 30", NULL);
    s->fps = 0;
    s->preview = TRUE;
    s->fps = PREVIEW_FPS;
    st_check(scene_effective_fps(s) == 30, "preview capped at 30 fps", NULL);
    st_scene_free(s);
}

static void st_scene_logic(void) {
    /* Hyprland: j/ambient JSON and socket2 lines. */
    AmbientState a = parse_ambient_state(
        "[{\"name\":\"HDMI-A-1\",\"state\":\"covered\"},{\"name\":\"DP-1\",\"cursor_over_window\":true,"
        "\"opaque_visible_rects\":[],\"visible\":12.5}]", "DP-1", FALSE, FALSE, 100.0);
    st_check(a.found && a.over && a.occluded && a.visible == 12.5, "j/ambient: empty rects is occluded", NULL);
    a = parse_ambient_state("{\"name\":\"DP-1\",\"state\":\"visible\",\"opaque_visible_rects\":[[0,0,10,10]]}", "DP-1", TRUE, TRUE, 40.0);
    st_check(a.found && a.over && !a.occluded && a.visible == 40.0, "j/ambient: visible keeps the cursor and percent", NULL);
    a = parse_ambient_state("{\"name\":\"DP-1\",\"state\":\"hidden\",\"opaque_visible_rects\":[[1]]}", "DP-1", FALSE, FALSE, 100.0);
    st_check(a.found && a.occluded, "j/ambient: hidden wins over rects", NULL);
    a = parse_ambient_state("[{\"name\":\"DP-1\"},{\"name\":\"DP-2\",\"visible\":5}]", "DP-1", FALSE, FALSE, 100.0);
    AmbientState b = parse_ambient_state("not json", "DP-1", FALSE, FALSE, 100.0);
    st_check(!a.found && !b.found, "j/ambient: nothing about this output", NULL);

    Scene *s = st_scene();
    const char *lines = "workspace>>2\nambient_rects>>DP-1,0,0,10,10\nambient>>DP-1,covered,extra\r\n";
    gboolean matched = scene_feed_hypr(s, (const uint8_t *)lines, strlen(lines));
    st_check(matched && s->occluded && s->visible_pct == 0.0 && s->occluded_hide_timer != 0, "socket2 covered: occluded, hide armed", NULL);
    st_check(s->governor_timer == 0, "governor stops while occluded", NULL);
    const char *part1 = "ambient>>DP-1,vis", *part2 = "ible\n";
    scene_feed_hypr(s, (const uint8_t *)part1, strlen(part1));
    gboolean still = s->occluded;
    scene_feed_hypr(s, (const uint8_t *)part2, strlen(part2));
    st_check(still && !s->occluded && s->visible_pct == 100.0 && s->occluded_hide_timer == 0 && s->governor_timer != 0,
             "socket2 visible across reads: un-occluded, hide cancelled, governor back", NULL);
    const char *other = "ambient>>DP-10,covered\n";
    st_check(!scene_feed_hypr(s, (const uint8_t *)other, strlen(other)) && !s->occluded, "socket2: another output is ignored", NULL);

    /* Occluded reclaim: a late timer (SIGSTOP, suspend) counts the wait again. */
    CgroupReclaimer off = {0};
    pthread_mutex_init(&off.lock, NULL);
    s->reclaimer = &off;
    s->occluded = TRUE;
    s->occluded_reclaim_due = 100.0;
    gboolean asked = scene_occluded_reclaim_fire(s, 105.0);
    st_check(!asked && s->occluded_reclaim_timer != 0, "occluded reclaim: late timer re-arms", NULL);
    clear_source(&s->occluded_reclaim_timer);
    s->occluded_reclaim_due = 100.0;
    scene_occluded_reclaim_fire(s, 100.2);
    st_check(s->occluded_reclaim_timer == 0, "occluded reclaim: on time does not re-arm", NULL);
    st_check(scene_occluded_reclaim_allowed(s), "occluded reclaim allowed (pause=stop, muted)", NULL);
    g_free(PAUSE_MODE);
    PAUSE_MODE = g_strdup("none");
    st_check(!scene_occluded_reclaim_allowed(s), "occluded reclaim: pause=none keeps memory", NULL);
    g_free(PAUSE_MODE);
    PAUSE_MODE = g_strdup("stop");
    char *aa = st_write("always-animate", "");
    g_free(ALWAYS_ANIMATE);
    ALWAYS_ANIMATE = aa;
    st_check(!scene_occluded_reclaim_allowed(s), "occluded reclaim: always-animate keeps memory", NULL);
    s->occluded = FALSE;
    s->occluded_reclaim_due = 0;
    scene_occluded_reclaim_fire(s, 50.0);
    st_check(s->occluded_reclaim_timer == 0, "occluded reclaim: visible again, nothing", NULL);
    s->reclaimer = NULL;

    /* Governor: steps down, persists after two GPU-over ticks, climbs after three clean ones. */
    s->occluded = FALSE;
    s->auto_fps = 60;
    scene_governor_step(s, TRUE, 50.0, FALSE, 0);
    gboolean first = s->auto_fps == 40 && jv_get(s->learned, "fps") == NULL;
    scene_governor_step(s, TRUE, 50.0, FALSE, 0);
    st_check(first && s->auto_fps == 30, "governor steps 60 -> 40 -> 30 over budget", NULL);
    char *learned = read_text_file(LEARNED, NULL);
    st_check_str(learned, "{\"resolution\": \"auto\", \"fps\": 30}", "governor persists after two GPU ticks");
    g_free(learned);
    st_check(scene_target_pixel_budget(s) == PIXEL_BUDGET_HIGH && s->active_pixel_budget == PIXEL_BUDGET_HIGH,
             "pixel budget stays high above 24 fps", NULL);
    scene_governor_step(s, TRUE, 10.0, TRUE, 5.0);
    scene_governor_step(s, TRUE, 10.0, TRUE, 5.0);
    gboolean held = s->auto_fps == 30;
    scene_governor_step(s, TRUE, 10.0, TRUE, 5.0);
    st_check(held && s->auto_fps == 40, "governor climbs after three clean ticks", NULL);
    learned = read_text_file(LEARNED, NULL);
    st_check_str(learned, "{\"resolution\": \"auto\", \"fps\": 40}", "governor raises the learned rate");
    g_free(learned);
    s->battery = TRUE;
    scene_governor_step(s, TRUE, 90.0, TRUE, 90.0);
    st_check(s->auto_fps == 40, "governor holds while on battery", NULL);
    s->battery = FALSE;

    /* runtime.js messages: learned level flushes at once, fps waits for the debounce. */
    scene_handle_message(s, "{\"learned\": {\"level\": 2.7, \"fps\": 41}}");
    learned = read_text_file(LEARNED, NULL);
    st_check_str(learned, "{\"resolution\": \"auto\", \"fps\": 41, \"level\": 2}", "learned level change written at once");
    g_free(learned);
    scene_handle_message(s, "{\"learned\": {\"fps\": 43}}");
    st_check(s->learned_dirty && s->learned_timer != 0, "learned small fps change debounced", NULL);
    scene_handle_message(s, "{\"learned\": {\"fps\": 48}}");
    learned = read_text_file(LEARNED, NULL);
    st_check_str(learned, "{\"resolution\": \"auto\", \"fps\": 48, \"level\": 2}", "learned fps jump >= 5 written at once");
    g_free(learned);
    st_check(s->learned_timer == 0, "flush cancels the debounce", NULL);
    s->errors = MAX_ERRORS;
    scene_handle_message(s, "{\"error\": \"silenced\"}");
    scene_handle_message(s, "[1, 2]");
    st_check(s->errors == MAX_ERRORS, "error messages stop at the limit", NULL);

    /* Config: the JSON runtime.js starts with. */
    s->learned_dirty = FALSE;
    s->refresh = 59.95;
    jv_set(s->theme, "background", jv_str("#101010"));
    JVal *config = scene_config(s);
    char *cj = json_dumps(config);
    jv_free(config);
    st_check(strstr(cj, "\"source\": \"selftest\"") && strstr(cj, "\"restFps\": 10, \"restBatteryFps\": 6") &&
                 strstr(cj, "\"resolution\": {\"auto\": true, \"steps\": 0}, \"learnedLevel\": 2") &&
                 strstr(cj, "\"refresh\": 59.95") && strstr(cj, "\"theme\": {\"background\": \"#101010\"}") &&
                 strstr(cj, "\"batteryMode\": \"20fps\""),
             "config JSON keys and values", cj);
    g_free(cj);
    char *learned_dir = g_path_get_dirname(LEARNED);
    unlink(LEARNED);
    rmdir(learned_dir);
    g_free(learned_dir);
    st_scene_free(s);
}

static void st_vibes(void) {
    /* Semantic palette enrichment from raw colors.toml keys. */
    JVal *raw = jv_new(J_OBJ);
    jv_set(raw, "background", jv_str("#1a1b26"));
    jv_set(raw, "foreground", jv_str("#a9b1d6"));
    jv_set(raw, "accent", jv_str("#7aa2f7"));
    jv_set(raw, "color1", jv_str("#f7768e"));
    jv_set(raw, "color2", jv_str("#9ece6a"));
    jv_set(raw, "color4", jv_str("#7aa2f7"));
    jv_set(raw, "color8", jv_str("#414868"));
    jv_set(raw, "color15", jv_str("#c0caf5"));
    JVal *pal = vibes_palette_object(raw);
    const JVal *mode = jv_get(pal, "mode");
    const JVal *red = jv_get(pal, "red");
    const JVal *muted = jv_get(pal, "muted");
    const JVal *bfg = jv_get(pal, "bright_foreground");
    st_check(mode && mode->t == J_STR && strcmp(mode->s, "dark") == 0 &&
                 red && red->t == J_STR && strcmp(red->s, "#f7768e") == 0 &&
                 muted && muted->t == J_STR && strcmp(muted->s, "#414868") == 0 &&
                 bfg && bfg->t == J_STR && strcmp(bfg->s, "#c0caf5") == 0 &&
                 jv_get(pal, "darker_background") != NULL && jv_get(pal, "lighter_background") != NULL,
             "vibes palette enriches dark colors.toml with semantic keys", NULL);
    jv_free(pal);

    jv_set(raw, "background", jv_str("#eff1f5"));
    pal = vibes_palette_object(raw);
    mode = jv_get(pal, "mode");
    st_check(mode && mode->t == J_STR && strcmp(mode->s, "light") == 0,
             "vibes palette detects light theme mode", NULL);
    jv_free(pal);
    jv_free(raw);

    /* Strict three.min.js resolution for Game Vibes / Arcade packs. */
    g_free(st_write("vibes-pack/shared/three.min.js", "/* three */"));
    g_free(st_write("vibes-pack/games/drift/index.html", "<html></html>"));
    char *groot = st_path("vibes-pack/games/drift");
    char *three = resolve_vibes_three_js(groot, LIB);
    st_check(three != NULL && g_str_has_suffix(three, "/vibes-pack/shared/three.min.js"),
             "vibes resolves ../../shared/three.min.js", three);
    g_free(three);
    g_free(groot);

    g_free(st_write("vibes-flat/three.min.js", "/* flat three */"));
    g_free(st_write("vibes-flat/dodge/index.html", "<html></html>"));
    char *froot = st_path("vibes-flat/dodge");
    three = resolve_vibes_three_js(froot, LIB);
    st_check(three != NULL && g_str_has_suffix(three, "/vibes-flat/three.min.js"),
             "vibes resolves ../three.min.js", three);
    g_free(three);

    /* Vibes page URI carries attract/screensaver query + encoded #palette=. */
    char *prev_root = ROOT;
    ROOT = froot;
    Scene *s = st_scene();
    g_free(s->placement);
    s->placement = g_strdup("screensaver");
    s->vibes = TRUE;
    jv_set(s->theme, "background", jv_str("#1a1b26"));
    char *uri = scene_page_uri(s);
    st_check(g_str_has_prefix(uri, "ambient://scene/index.html?mode=attract&screensaver=1#palette=") &&
                 strstr(uri, "1a1b26") != NULL,
             "vibes screensaver URI includes attract query and palette hash", uri);
    g_free(uri);
    st_scene_free(s);
    ROOT = prev_root;
    g_free(froot);
}

static int run_self_test(void) {
    st_made = g_ptr_array_new_with_free_func(g_free);
    GError *error = NULL;
    st_dir = g_dir_make_tmp("omarchy-ambient-web-selftest-XXXXXX", &error);
    if (!st_dir) {
        fprintf(stderr, "self-test: no temporary directory: %s\n", error->message);
        return 1;
    }
    SETTINGS = jv_new(J_OBJ);
    SOURCE = "selftest";
    RAM_PROFILE = ram_profile(16384, FALSE);
    BATTERY_MODE = "20fps";
    PAUSE_MODE = g_strdup("stop");
    ALWAYS_ANIMATE = st_path("always-animate");
    LEARNED = st_path("learned/selftest.json");
    COUNTER = st_path("show-fps");
    HERE = st_path("web");
    LIB = st_path("web/lib");
    ROOT = st_path("scene");

    st_json();
    st_ram();
    st_wasm();
    st_cgroup();
    st_clip();
    st_serving();
    st_theme();
    st_parsers();
    st_meters();
    st_power();
    st_scene_logic();
    st_vibes();

    st_cleanup();
    g_ptr_array_free(st_made, TRUE);
    if (st_failures) {
        printf("%d self-test(s) FAILED\n", st_failures);
        return 1;
    }
    printf("ok all self-tests passed\n");
    return 0;
}

/* =========================================================================
 * main
 * ========================================================================= */

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    gboolean check = FALSE, self_test = FALSE, screensaver = FALSE;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--check") == 0)
            check = TRUE;
        else if (strcmp(argv[i], "--self-test") == 0)
            self_test = TRUE;
        else if (strcmp(argv[i], "--screensaver") == 0)
            screensaver = TRUE;
    }
    if (self_test)
        return run_self_test();
    if (check)
        return run_check();

    /* Everything WebKit's processes read at their start, before GTK or WebKit runs. */
    strip_layer_preload();
    SETTINGS = collect_settings(environ);
    init_paths();
    apply_pre_webkit_env();

    int skew = 0;
    gboolean preview = preview_skew(argc, argv, &skew);
    Scene *s = scene_new(preview, skew, screensaver ? "screensaver" : NULL);

    if (s->vibes) {
        /* Disable GTK3's Wayland text-input-v3 / fcitx5 IM module on the
         * overlay surface so printable game keys (WASD, P, Q, M) deliver raw
         * KeyboardEvent.code instead of being intercepted by IME composition. */
        g_setenv("GTK_IM_MODULE", "gtk-im-context-none", TRUE);
        /* If gst-plugins-good (autoaudiosink) is absent, expose our bundled
         * PipeWire-backed autoaudiosink GStreamer plugin to WebKitWebProcess. */
        if (!has_system_autoaudiosink() && has_system_pipewiresink()) {
            char *gst_dir = find_ambient_gst_dir();
            if (gst_dir) {
                const char *cur = env_nonempty("GST_PLUGIN_PATH");
                char *next = cur ? g_strdup_printf("%s:%s", gst_dir, cur) : g_strdup(gst_dir);
                g_setenv("GST_PLUGIN_PATH", next, TRUE);
                g_free(next);
                g_free(gst_dir);
            }
        }
    }

    if (!gtk_init_check(&argc, &argv)) {
        fprintf(stderr, "%s: cannot open a display (WebKitGTK 4.1 needs Wayland or X11)\n", SOURCE);
        return 1;
    }
    scene_start(s, argc, argv);

    for (int i = 1; i < argc - 1; i++) {
        if (strcmp(argv[i], "--poster") != 0)
            continue;
        double after = POSTER_AFTER;
        if (i + 2 < argc) {
            char *t = str_strip_dup(argv[i + 2]);
            char *end = NULL;
            double v = g_ascii_strtod(t, &end);
            if (end && end != t && *end == '\0' && isfinite(v))
                after = MAX(0.0, v);
            g_free(t);
        }
        PosterJob *job = g_new0(PosterJob, 1);
        job->scene = s;
        job->path = g_strdup(argv[i + 1]);
        g_timeout_add((guint)MIN(after * 1000.0, (double)G_MAXUINT), on_cli_poster_timer, job);
        break;
    }
    g_unix_signal_add(SIGTERM, on_quit_signal, s);
    g_unix_signal_add(SIGINT, on_quit_signal, s);
    if (!s->quitting) {
        s->in_main = TRUE;
        gtk_main();
        s->in_main = FALSE;
    }
    scene_flush_learned(s);
    return s->status;
}
