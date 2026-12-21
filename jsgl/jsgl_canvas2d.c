#include "jsgl.h"
#include <pango/pangocairo.h>
#include <ctype.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---- CSS color parser (#rgb, #rrggbb, #rrggbbaa, rgb(), rgba(), named) ---- */

typedef struct {
    double r, g, b, a;
} JsglColor;

static bool parse_hex_nibble(char c, int *out) {
    if (c >= '0' && c <= '9') { *out = c - '0'; return true; }
    if (c >= 'a' && c <= 'f') { *out = 10 + (c - 'a'); return true; }
    if (c >= 'A' && c <= 'F') { *out = 10 + (c - 'A'); return true; }
    return false;
}

static bool jsgl_parse_color(const char *s, JsglColor *out) {
    if (!s) return false;
    while (isspace((unsigned char)*s)) s++;
    out->r = out->g = out->b = 0.0;
    out->a = 1.0;

    if (s[0] == '#') {
        size_t len = 0;
        while (isxdigit((unsigned char)s[1 + len])) len++;
        int d[8];
        if (len == 3 || len == 4) {
            for (size_t i = 0; i < len; i++) {
                if (!parse_hex_nibble(s[1 + i], &d[i])) return false;
            }
            out->r = (d[0] * 17) / 255.0;
            out->g = (d[1] * 17) / 255.0;
            out->b = (d[2] * 17) / 255.0;
            out->a = (len == 4) ? (d[3] * 17) / 255.0 : 1.0;
            return true;
        }
        if (len == 6 || len == 8) {
            for (size_t i = 0; i < len; i++) {
                if (!parse_hex_nibble(s[1 + i], &d[i])) return false;
            }
            out->r = (d[0] * 16 + d[1]) / 255.0;
            out->g = (d[2] * 16 + d[3]) / 255.0;
            out->b = (d[4] * 16 + d[5]) / 255.0;
            out->a = (len == 8) ? (d[6] * 16 + d[7]) / 255.0 : 1.0;
            return true;
        }
        return false;
    }

    if (strncasecmp(s, "rgba(", 5) == 0 || strncasecmp(s, "rgb(", 4) == 0) {
        const char *p = strchr(s, '(');
        if (!p) return false;
        p++;
        double vals[4] = {0, 0, 0, 1};
        int n = 0;
        while (*p && *p != ')' && n < 4) {
            while (*p && (isspace((unsigned char)*p) || *p == ',' || *p == '/')) p++;
            if (*p == ')') break;
            char *end = NULL;
            double v = strtod(p, &end);
            if (end == p) break;
            if (*end == '%') {
                v = (n < 3) ? (v * 2.55) : (v / 100.0);
                end++;
            }
            vals[n++] = v;
            p = end;
        }
        if (n < 3) return false;
        out->r = fmax(0.0, fmin(1.0, vals[0] / 255.0));
        out->g = fmax(0.0, fmin(1.0, vals[1] / 255.0));
        out->b = fmax(0.0, fmin(1.0, vals[2] / 255.0));
        out->a = (n >= 4) ? fmax(0.0, fmin(1.0, vals[3])) : 1.0;
        return true;
    }

    if (strcasecmp(s, "transparent") == 0) { out->a = 0.0; return true; }
    if (strcasecmp(s, "black") == 0) { return true; }
    if (strcasecmp(s, "white") == 0) { out->r = out->g = out->b = 1.0; return true; }
    if (strcasecmp(s, "red") == 0) { out->r = 1.0; return true; }
    if (strcasecmp(s, "green") == 0) { out->g = 0.5; return true; }
    if (strcasecmp(s, "lime") == 0) { out->g = 1.0; return true; }
    if (strcasecmp(s, "blue") == 0) { out->b = 1.0; return true; }
    if (strcasecmp(s, "yellow") == 0) { out->r = 1.0; out->g = 1.0; return true; }
    if (strcasecmp(s, "cyan") == 0) { out->g = 1.0; out->b = 1.0; return true; }
    if (strcasecmp(s, "magenta") == 0) { out->r = 1.0; out->b = 1.0; return true; }
    if (strcasecmp(s, "gray") == 0 || strcasecmp(s, "grey") == 0) { out->r = out->g = out->b = 0.5; return true; }
    return false;
}

/* ---- CanvasGradient ---- */

typedef struct {
    cairo_pattern_t *pat;
} JsglGradient;

static JSClassRef g_grad_cls = NULL;

static void grad_finalize(JSObjectRef obj) {
    JsglGradient *g = JSObjectGetPrivate(obj);
    if (g) {
        if (g->pat) cairo_pattern_destroy(g->pat);
        free(g);
    }
}

static JSValueRef grad_add_color_stop(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj,
                                      size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglGradient *g = JSObjectGetPrivate(this_obj);
    if (!g || !g->pat || argc < 2) return JSValueMakeUndefined(ctx);
    double off = jsgl_to_f64(ctx, argv[0], 0.0);
    char *cs = jsgl_val_to_cstr(ctx, argv[1]);
    JsglColor c;
    if (jsgl_parse_color(cs, &c)) {
        cairo_pattern_add_color_stop_rgba(g->pat, off, c.r, c.g, c.b, c.a);
    }
    free(cs);
    return JSValueMakeUndefined(ctx);
}

/* ---- Path2D (supports SVG path `d` string with M/m/L/l/H/h/V/v/C/c/Q/q/A/a/Z/z) ---- */

typedef struct {
    char *svg_d;
} JsglPath2D;

static JSClassRef g_path2d_cls = NULL;

static void path2d_finalize(JSObjectRef obj) {
    JsglPath2D *p = JSObjectGetPrivate(obj);
    if (p) {
        free(p->svg_d);
        free(p);
    }
}

static JSObjectRef path2d_construct(JSContextRef ctx, JSObjectRef ctor,
                                    size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)ctor; (void)exc;
    JsglPath2D *p = calloc(1, sizeof(*p));
    if (argc >= 1 && !JSValueIsUndefined(ctx, argv[0]) && !JSValueIsNull(ctx, argv[0])) {
        if (JSValueIsObjectOfClass(ctx, argv[0], g_path2d_cls)) {
            JsglPath2D *other = JSObjectGetPrivate((JSObjectRef)argv[0]);
            if (other && other->svg_d) p->svg_d = strdup(other->svg_d);
        } else {
            p->svg_d = jsgl_val_to_cstr(ctx, argv[0]);
        }
    }
    return JSObjectMake(ctx, g_path2d_cls, p);
}

static bool svg_skip_sep(const char **p) {
    while (**p && (isspace((unsigned char)**p) || **p == ',')) (*p)++;
    return **p != '\0';
}

static bool svg_read_num(const char **p, double *out) {
    svg_skip_sep(p);
    char *end = NULL;
    double v = strtod(*p, &end);
    if (end == *p) return false;
    *out = v;
    *p = end;
    return true;
}

static bool svg_read_flag(const char **p, int *out) {
    svg_skip_sep(p);
    if (**p == '0' || **p == '1') {
        *out = (**p == '1') ? 1 : 0;
        (*p)++;
        return true;
    }
    return false;
}

/* W3C SVG 1.1 F.6.5 elliptical arc to Cairo curves */
static void cairo_svg_arc(cairo_t *cr, double x1, double y1, double rx, double ry,
                          double phi_deg, int large_arc, int sweep, double x2, double y2) {
    if (fabs(x1 - x2) < 1e-9 && fabs(y1 - y2) < 1e-9) return;
    rx = fabs(rx);
    ry = fabs(ry);
    if (rx < 1e-9 || ry < 1e-9) {
        cairo_line_to(cr, x2, y2);
        return;
    }
    double phi = phi_deg * (M_PI / 180.0);
    double cphi = cos(phi), sphi = sin(phi);
    double dx2 = (x1 - x2) * 0.5, dy2 = (y1 - y2) * 0.5;
    double x1p = cphi * dx2 + sphi * dy2;
    double y1p = -sphi * dx2 + cphi * dy2;

    double rx2 = rx * rx, ry2 = ry * ry;
    double x1p2 = x1p * x1p, y1p2 = y1p * y1p;
    double lambda = x1p2 / rx2 + y1p2 / ry2;
    if (lambda > 1.0) {
        double s = sqrt(lambda);
        rx *= s; ry *= s;
        rx2 = rx * rx; ry2 = ry * ry;
    }
    double num = rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2;
    double den = rx2 * y1p2 + ry2 * x1p2;
    double coef = (den > 1e-12 && num > 0.0) ? sqrt(num / den) : 0.0;
    if (large_arc == sweep) coef = -coef;
    double cxp = coef * (rx * y1p / ry);
    double cyp = coef * (-ry * x1p / rx);
    double cx = cphi * cxp - sphi * cyp + (x1 + x2) * 0.5;
    double cy = sphi * cxp + cphi * cyp + (y1 + y2) * 0.5;

    double ux = (x1p - cxp) / rx, uy = (y1p - cyp) / ry;
    double vx = (-x1p - cxp) / rx, vy = (-y1p - cyp) / ry;
    double theta1 = atan2(uy, ux);
    double dtheta = atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    if (!sweep && dtheta > 0.0) dtheta -= 2.0 * M_PI;
    if (sweep && dtheta < 0.0) dtheta += 2.0 * M_PI;

    int segs = (int)ceil(fabs(dtheta) / (M_PI * 0.5));
    if (segs < 1) segs = 1;
    double delta = dtheta / segs;
    double t = (4.0 / 3.0) * tan(delta * 0.25);

    double cur = theta1;
    for (int i = 0; i < segs; i++) {
        double next = cur + delta;
        double c1 = cos(cur), s1 = sin(cur);
        double c2 = cos(next), s2 = sin(next);
        double p1x = c1 - t * s1, p1y = s1 + t * c1;
        double p2x = c2 + t * s2, p2y = s2 - t * c2;
        double q1x = cx + cphi * rx * p1x - sphi * ry * p1y;
        double q1y = cy + sphi * rx * p1x + cphi * ry * p1y;
        double q2x = cx + cphi * rx * p2x - sphi * ry * p2y;
        double q2y = cy + sphi * rx * p2x + cphi * ry * p2y;
        double q3x = cx + cphi * rx * c2 - sphi * ry * s2;
        double q3y = cy + sphi * rx * c2 + cphi * ry * s2;
        cairo_curve_to(cr, q1x, q1y, q2x, q2y, q3x, q3y);
        cur = next;
    }
}

static void cairo_apply_svg_path(cairo_t *cr, const char *d) {
    if (!d) return;
    cairo_new_path(cr);
    const char *p = d;
    char cmd = 0;
    double cx = 0, cy = 0, sx = 0, sy = 0;
    double last_cpx = 0, last_cpy = 0;
    char prev_cmd = 0;

    while (svg_skip_sep(&p)) {
        if (isalpha((unsigned char)*p)) {
            cmd = *p++;
        } else if (!cmd) {
            break;
        }
        bool rel = islower((unsigned char)cmd);
        char uc = (char)toupper((unsigned char)cmd);
        if (uc == 'Z') {
            cairo_close_path(cr);
            cx = sx; cy = sy;
            prev_cmd = uc;
            cmd = 0;
            continue;
        }
        if (uc == 'M' || uc == 'L') {
            double x, y;
            if (!svg_read_num(&p, &x) || !svg_read_num(&p, &y)) break;
            if (rel) { x += cx; y += cy; }
            if (uc == 'M') {
                cairo_move_to(cr, x, y);
                sx = x; sy = y;
                cmd = rel ? 'l' : 'L';
            } else {
                cairo_line_to(cr, x, y);
            }
            cx = x; cy = y;
            prev_cmd = uc;
        } else if (uc == 'H') {
            double x;
            if (!svg_read_num(&p, &x)) break;
            if (rel) x += cx;
            cairo_line_to(cr, x, cy);
            cx = x;
            prev_cmd = uc;
        } else if (uc == 'V') {
            double y;
            if (!svg_read_num(&p, &y)) break;
            if (rel) y += cy;
            cairo_line_to(cr, cx, y);
            cy = y;
            prev_cmd = uc;
        } else if (uc == 'C') {
            double x1, y1, x2, y2, x, y;
            if (!svg_read_num(&p, &x1) || !svg_read_num(&p, &y1) ||
                !svg_read_num(&p, &x2) || !svg_read_num(&p, &y2) ||
                !svg_read_num(&p, &x)  || !svg_read_num(&p, &y)) break;
            if (rel) { x1 += cx; y1 += cy; x2 += cx; y2 += cy; x += cx; y += cy; }
            cairo_curve_to(cr, x1, y1, x2, y2, x, y);
            last_cpx = x2; last_cpy = y2;
            cx = x; cy = y;
            prev_cmd = uc;
        } else if (uc == 'S') {
            double x2, y2, x, y;
            if (!svg_read_num(&p, &x2) || !svg_read_num(&p, &y2) ||
                !svg_read_num(&p, &x)  || !svg_read_num(&p, &y)) break;
            double x1 = (prev_cmd == 'C' || prev_cmd == 'S') ? (2 * cx - last_cpx) : cx;
            double y1 = (prev_cmd == 'C' || prev_cmd == 'S') ? (2 * cy - last_cpy) : cy;
            if (rel) { x2 += cx; y2 += cy; x += cx; y += cy; }
            cairo_curve_to(cr, x1, y1, x2, y2, x, y);
            last_cpx = x2; last_cpy = y2;
            cx = x; cy = y;
            prev_cmd = uc;
        } else if (uc == 'Q') {
            double qx, qy, x, y;
            if (!svg_read_num(&p, &qx) || !svg_read_num(&p, &qy) ||
                !svg_read_num(&p, &x)  || !svg_read_num(&p, &y)) break;
            if (rel) { qx += cx; qy += cy; x += cx; y += cy; }
            double c1x = cx + (2.0 / 3.0) * (qx - cx);
            double c1y = cy + (2.0 / 3.0) * (qy - cy);
            double c2x = x + (2.0 / 3.0) * (qx - x);
            double c2y = y + (2.0 / 3.0) * (qy - y);
            cairo_curve_to(cr, c1x, c1y, c2x, c2y, x, y);
            last_cpx = qx; last_cpy = qy;
            cx = x; cy = y;
            prev_cmd = uc;
        } else if (uc == 'A') {
            double rx, ry, rot, x, y;
            int la, sw;
            if (!svg_read_num(&p, &rx) || !svg_read_num(&p, &ry) ||
                !svg_read_num(&p, &rot) || !svg_read_flag(&p, &la) ||
                !svg_read_flag(&p, &sw) || !svg_read_num(&p, &x) ||
                !svg_read_num(&p, &y)) break;
            if (rel) { x += cx; y += cy; }
            cairo_svg_arc(cr, cx, cy, rx, ry, rot, la, sw, x, y);
            cx = x; cy = y;
            prev_cmd = uc;
        } else {
            break;
        }
    }
}

/* ---- CanvasRenderingContext2D ---- */

typedef struct {
    JsglColor fill_color;
    cairo_pattern_t *fill_grad;
    JsglColor stroke_color;
    cairo_pattern_t *stroke_grad;
    double line_width;
    double global_alpha;
    cairo_line_join_t line_join;
    cairo_line_cap_t line_cap;
    char font[128];
    char text_align[16];
    char text_baseline[16];
    bool image_smoothing;
} C2dState;

#define C2D_STACK_MAX 32
#define C2D_MAX_DIM   8192

struct JsglCanvas2D {
    cairo_surface_t *surface;     /* NULL when lazily unallocated or hibernated */
    cairo_t *cr;
    int width;
    int height;
    bool uploaded_to_gl;
    bool has_clip;
    uint64_t last_mutate_frame;
    uint32_t *rle_words;          /* Pairs: (count, argb32_pixel) */
    size_t rle_pairs;
    cairo_matrix_t saved_ctm;
    bool has_saved_ctm;
    C2dState st;
    C2dState stack[C2D_STACK_MAX];
    int sp;
    struct JsglCanvas2D *prev, *next;
};

static JSClassRef g_c2d_cls = NULL;
static JsglCanvas2D *g_c2d_head = NULL;

static void c2d_list_add(JsglCanvas2D *c) {
    c->prev = NULL;
    c->next = g_c2d_head;
    if (g_c2d_head) g_c2d_head->prev = c;
    g_c2d_head = c;
}

static void c2d_list_remove(JsglCanvas2D *c) {
    if (c->prev) c->prev->next = c->next;
    else if (g_c2d_head == c) g_c2d_head = c->next;
    if (c->next) c->next->prev = c->prev;
    c->prev = c->next = NULL;
}

static void c2d_state_init(C2dState *st) {
    memset(st, 0, sizeof(*st));
    st->fill_color = (JsglColor){0, 0, 0, 1};
    st->stroke_color = (JsglColor){0, 0, 0, 1};
    st->line_width = 1.0;
    st->global_alpha = 1.0;
    st->line_join = CAIRO_LINE_JOIN_MITER;
    st->line_cap = CAIRO_LINE_CAP_BUTT;
    snprintf(st->font, sizeof(st->font), "10px sans-serif");
    snprintf(st->text_align, sizeof(st->text_align), "start");
    snprintf(st->text_baseline, sizeof(st->text_baseline), "alphabetic");
    st->image_smoothing = true;
}

static void c2d_state_copy(C2dState *dst, const C2dState *src) {
    if (dst->fill_grad) cairo_pattern_destroy(dst->fill_grad);
    if (dst->stroke_grad) cairo_pattern_destroy(dst->stroke_grad);
    *dst = *src;
    if (dst->fill_grad) cairo_pattern_reference(dst->fill_grad);
    if (dst->stroke_grad) cairo_pattern_reference(dst->stroke_grad);
}

static void c2d_state_clear(C2dState *st) {
    if (st->fill_grad) { cairo_pattern_destroy(st->fill_grad); st->fill_grad = NULL; }
    if (st->stroke_grad) { cairo_pattern_destroy(st->stroke_grad); st->stroke_grad = NULL; }
}

static int c2d_clamp_dim(int v) {
    if (v < 1) return 1;
    if (v > C2D_MAX_DIM) return C2D_MAX_DIM;
    return v;
}

/* Lazy wake: allocate Cairo surface on demand and decompress RLE if hibernated. */
static bool c2d_wake(JsglCanvas2D *c) {
    if (!c) return false;
    if (c->surface && c->cr) return true;
    c->width = c2d_clamp_dim(c->width);
    c->height = c2d_clamp_dim(c->height);
    c->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, c->width, c->height);
    if (cairo_surface_status(c->surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(c->surface);
        c->surface = NULL;
        return false;
    }
    if (c->rle_words && c->rle_pairs > 0) {
        uint8_t *dst_base = cairo_image_surface_get_data(c->surface);
        int stride = cairo_image_surface_get_stride(c->surface);
        size_t total = (size_t)c->width * (size_t)c->height;
        size_t pos = 0;
        for (size_t i = 0; i < c->rle_pairs && pos < total; i++) {
            uint32_t run = c->rle_words[i * 2 + 0];
            uint32_t px  = c->rle_words[i * 2 + 1];
            while (run-- > 0 && pos < total) {
                int y = (int)(pos / (size_t)c->width);
                int x = (int)(pos % (size_t)c->width);
                ((uint32_t *)(dst_base + (size_t)y * (size_t)stride))[x] = px;
                pos++;
            }
        }
        cairo_surface_mark_dirty(c->surface);
        free(c->rle_words);
        c->rle_words = NULL;
        c->rle_pairs = 0;
    }
    c->cr = cairo_create(c->surface);
    if (c->has_saved_ctm) {
        cairo_set_matrix(c->cr, &c->saved_ctm);
        c->has_saved_ctm = false;
    }
    return true;
}

static JsglCanvas2D *c2d_live_mutate(JSObjectRef obj) {
    JsglCanvas2D *c = JSObjectGetPrivate(obj);
    if (!c || !c2d_wake(c)) return NULL;
    c->uploaded_to_gl = false;
    c->last_mutate_frame = jsgl_host_frame_no();
    return c;
}

/* Compress idle uploaded Cairo surface to word-RLE and release backing pages. */
static size_t c2d_hibernate(JsglCanvas2D *c) {
    if (!c || !c->surface || c->sp > 0 || c->has_clip) return 0;
    cairo_surface_flush(c->surface);
    const uint8_t *base = cairo_image_surface_get_data(c->surface);
    int stride = cairo_image_surface_get_stride(c->surface);
    size_t raw_bytes = (size_t)stride * (size_t)c->height;
    size_t total_px = (size_t)c->width * (size_t)c->height;
    if (!base || total_px == 0) return 0;

    /* Count runs first; abort hibernation if incompressible (> 50% of raw size) */
    size_t max_pairs = total_px / 4;
    if (max_pairs < 64) max_pairs = 64;
    size_t cap = 256, pairs = 0;
    uint32_t *rle = malloc(cap * 2 * sizeof(uint32_t));
    if (!rle) return 0;

    uint32_t cur_px = 0, cur_run = 0;
    bool ok = true;
    for (int y = 0; y < c->height && ok; y++) {
        const uint32_t *row = (const uint32_t *)(base + (size_t)y * (size_t)stride);
        for (int x = 0; x < c->width; x++) {
            uint32_t px = row[x];
            if (cur_run > 0 && px == cur_px && cur_run < UINT32_MAX) {
                cur_run++;
            } else {
                if (cur_run > 0) {
                    if (pairs >= max_pairs) { ok = false; break; }
                    if (pairs >= cap) {
                        cap *= 2;
                        uint32_t *nr = realloc(rle, cap * 2 * sizeof(uint32_t));
                        if (!nr) { ok = false; break; }
                        rle = nr;
                    }
                    rle[pairs * 2 + 0] = cur_run;
                    rle[pairs * 2 + 1] = cur_px;
                    pairs++;
                }
                cur_px = px;
                cur_run = 1;
            }
        }
    }
    if (ok && cur_run > 0) {
        if (pairs >= cap) {
            uint32_t *nr = realloc(rle, (pairs + 1) * 2 * sizeof(uint32_t));
            if (!nr) ok = false;
            else rle = nr;
        }
        if (ok) {
            rle[pairs * 2 + 0] = cur_run;
            rle[pairs * 2 + 1] = cur_px;
            pairs++;
        }
    }
    if (!ok) {
        free(rle);
        return 0;
    }

    /* Shrink RLE allocation to exact size */
    uint32_t *shrunk = realloc(rle, pairs * 2 * sizeof(uint32_t));
    if (shrunk) rle = shrunk;

    if (c->cr) {
        cairo_get_matrix(c->cr, &c->saved_ctm);
        c->has_saved_ctm = true;
        cairo_destroy(c->cr);
        c->cr = NULL;
    }
    cairo_surface_destroy(c->surface);
    c->surface = NULL;
    free(c->rle_words);
    c->rle_words = rle;
    c->rle_pairs = pairs;

    size_t rle_bytes = pairs * 2 * sizeof(uint32_t);
    return raw_bytes > rle_bytes ? (raw_bytes - rle_bytes) : 0;
}

static void c2d_reset_dims_lazy(JsglCanvas2D *c, int w, int h) {
    w = c2d_clamp_dim(w);
    h = c2d_clamp_dim(h);
    size_t freed = 0;
    if (c->surface) {
        freed = (size_t)cairo_image_surface_get_stride(c->surface) * (size_t)c->height;
    }
    if (c->cr) { cairo_destroy(c->cr); c->cr = NULL; }
    if (c->surface) { cairo_surface_destroy(c->surface); c->surface = NULL; }
    free(c->rle_words); c->rle_words = NULL; c->rle_pairs = 0;
    c->has_saved_ctm = false;
    c->uploaded_to_gl = false;
    c->has_clip = false;
    while (c->sp > 0) c2d_state_clear(&c->stack[--c->sp]);
    c2d_state_clear(&c->st);
    c2d_state_init(&c->st);
    c->width = w;
    c->height = h;
    if (freed > 0) jsgl_host_note_native_churn(freed);
}

static void c2d_finalize(JSObjectRef obj) {
    JsglCanvas2D *c = JSObjectGetPrivate(obj);
    if (!c) return;
    c2d_list_remove(c);
    while (c->sp > 0) c2d_state_clear(&c->stack[--c->sp]);
    c2d_state_clear(&c->st);
    size_t freed = c->surface ? (size_t)cairo_image_surface_get_stride(c->surface) * (size_t)c->height : 0;
    if (c->cr) cairo_destroy(c->cr);
    if (c->surface) cairo_surface_destroy(c->surface);
    free(c->rle_words);
    free(c);
    if (freed > 0) jsgl_host_note_native_churn(freed);
}

static void c2d_apply_source(JsglCanvas2D *c, bool is_stroke) {
    cairo_pattern_t *grad = is_stroke ? c->st.stroke_grad : c->st.fill_grad;
    JsglColor col = is_stroke ? c->st.stroke_color : c->st.fill_color;
    if (grad) {
        cairo_set_source(c->cr, grad);
    } else {
        cairo_set_source_rgba(c->cr, col.r, col.g, col.b, col.a * c->st.global_alpha);
    }
}

static void c2d_paint_with_alpha(JsglCanvas2D *c, bool is_stroke, bool preserve) {
    c2d_apply_source(c, is_stroke);
    if (is_stroke) {
        cairo_set_line_width(c->cr, c->st.line_width);
        cairo_set_line_join(c->cr, c->st.line_join);
        cairo_set_line_cap(c->cr, c->st.line_cap);
        if (preserve) cairo_stroke_preserve(c->cr);
        else cairo_stroke(c->cr);
    } else {
        if (preserve) cairo_fill_preserve(c->cr);
        else cairo_fill(c->cr);
    }
}

static PangoFontDescription *c2d_parse_font(const char *css_font) {
    double px = 14.0;
    bool bold = false, italic = false;
    char family[96] = "sans-serif";

    if (css_font) {
        if (strstr(css_font, "bold") || strstr(css_font, "700") || strstr(css_font, "800") || strstr(css_font, "900"))
            bold = true;
        if (strstr(css_font, "italic") || strstr(css_font, "oblique"))
            italic = true;
        const char *p = css_font;
        while (*p) {
            if (isdigit((unsigned char)*p)) {
                char *end = NULL;
                double v = strtod(p, &end);
                if (end > p && strncasecmp(end, "px", 2) == 0) {
                    px = v;
                    const char *fam = end + 2;
                    while (*fam && (isspace((unsigned char)*fam) || *fam == '/' || isdigit((unsigned char)*fam) || *fam == '.')) fam++;
                    if (*fam) {
                        size_t i = 0;
                        while (*fam && *fam != ',' && i + 1 < sizeof(family)) {
                            if (*fam != '"' && *fam != '\'') family[i++] = *fam;
                            fam++;
                        }
                        family[i] = '\0';
                    }
                    break;
                }
            }
            p++;
        }
    }
    PangoFontDescription *desc = pango_font_description_new();
    pango_font_description_set_family(desc, family[0] ? family : "sans-serif");
    pango_font_description_set_absolute_size(desc, px * PANGO_SCALE);
    if (bold) pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
    if (italic) pango_font_description_set_style(desc, PANGO_STYLE_ITALIC);
    return desc;
}

static JSValueRef c2d_fill_rect(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 4) return JSValueMakeUndefined(ctx);
    cairo_save(c->cr);
    cairo_new_path(c->cr);
    cairo_rectangle(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0),
                    jsgl_to_f64(ctx, argv[2], 0), jsgl_to_f64(ctx, argv[3], 0));
    c2d_paint_with_alpha(c, false, false);
    cairo_restore(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_stroke_rect(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 4) return JSValueMakeUndefined(ctx);
    cairo_save(c->cr);
    cairo_new_path(c->cr);
    cairo_rectangle(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0),
                    jsgl_to_f64(ctx, argv[2], 0), jsgl_to_f64(ctx, argv[3], 0));
    c2d_paint_with_alpha(c, true, false);
    cairo_restore(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_clear_rect(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (!c || argc < 4) return JSValueMakeUndefined(ctx);
    double x = jsgl_to_f64(ctx, argv[0], 0), y = jsgl_to_f64(ctx, argv[1], 0);
    double w = jsgl_to_f64(ctx, argv[2], 0), h = jsgl_to_f64(ctx, argv[3], 0);
    /* Fast path: full-canvas clearRect on unallocated/hibernated identity canvas skips decompression */
    if (!c->surface && !c->has_saved_ctm && c->sp == 0 && !c->has_clip &&
        x <= 0 && y <= 0 && x + w >= c->width && y + h >= c->height) {
        free(c->rle_words); c->rle_words = NULL; c->rle_pairs = 0;
        c->uploaded_to_gl = false;
        c->last_mutate_frame = jsgl_host_frame_no();
        return JSValueMakeUndefined(ctx);
    }
    if (!c2d_wake(c)) return JSValueMakeUndefined(ctx);
    c->uploaded_to_gl = false;
    c->last_mutate_frame = jsgl_host_frame_no();
    cairo_save(c->cr);
    cairo_new_path(c->cr);
    cairo_set_operator(c->cr, CAIRO_OPERATOR_CLEAR);
    cairo_rectangle(c->cr, x, y, w, h);
    cairo_fill(c->cr);
    cairo_restore(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_create_linear_gradient(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)this_obj; (void)exc;
    JsglGradient *g = calloc(1, sizeof(*g));
    double x0 = argc > 0 ? jsgl_to_f64(ctx, argv[0], 0) : 0;
    double y0 = argc > 1 ? jsgl_to_f64(ctx, argv[1], 0) : 0;
    double x1 = argc > 2 ? jsgl_to_f64(ctx, argv[2], 0) : 0;
    double y1 = argc > 3 ? jsgl_to_f64(ctx, argv[3], 0) : 0;
    g->pat = cairo_pattern_create_linear(x0, y0, x1, y1);
    return JSObjectMake(ctx, g_grad_cls, g);
}

static JSValueRef c2d_create_radial_gradient(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)this_obj; (void)exc;
    JsglGradient *g = calloc(1, sizeof(*g));
    double x0 = argc > 0 ? jsgl_to_f64(ctx, argv[0], 0) : 0;
    double y0 = argc > 1 ? jsgl_to_f64(ctx, argv[1], 0) : 0;
    double r0 = argc > 2 ? jsgl_to_f64(ctx, argv[2], 0) : 0;
    double x1 = argc > 3 ? jsgl_to_f64(ctx, argv[3], 0) : 0;
    double y1 = argc > 4 ? jsgl_to_f64(ctx, argv[4], 0) : 0;
    double r1 = argc > 5 ? jsgl_to_f64(ctx, argv[5], 0) : 0;
    g->pat = cairo_pattern_create_radial(x0, y0, r0, x1, y1, r1);
    return JSObjectMake(ctx, g_grad_cls, g);
}

static JSValueRef c2d_save(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (c->sp < C2D_STACK_MAX) {
        cairo_save(c->cr);
        memset(&c->stack[c->sp], 0, sizeof(C2dState));
        c2d_state_copy(&c->stack[c->sp], &c->st);
        c->sp++;
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_restore(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (c->sp > 0) {
        cairo_restore(c->cr);
        c->sp--;
        c2d_state_copy(&c->st, &c->stack[c->sp]);
        c2d_state_clear(&c->stack[c->sp]);
        if (c->sp == 0) c->has_clip = false;
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_translate(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c && argc >= 2) cairo_translate(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_rotate(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c && argc >= 1) cairo_rotate(c->cr, jsgl_to_f64(ctx, argv[0], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_scale(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c && argc >= 2) cairo_scale(c->cr, jsgl_to_f64(ctx, argv[0], 1), jsgl_to_f64(ctx, argv[1], 1));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_set_transform(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (argc >= 6) {
        cairo_matrix_t m;
        cairo_matrix_init(&m,
            jsgl_to_f64(ctx, argv[0], 1), jsgl_to_f64(ctx, argv[1], 0),
            jsgl_to_f64(ctx, argv[2], 0), jsgl_to_f64(ctx, argv[3], 1),
            jsgl_to_f64(ctx, argv[4], 0), jsgl_to_f64(ctx, argv[5], 0));
        cairo_set_matrix(c->cr, &m);
    } else {
        cairo_identity_matrix(c->cr);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_transform(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    if (argc < 6) return JSValueMakeUndefined(ctx);
    double a = jsgl_to_f64(ctx, argv[0], 1), b = jsgl_to_f64(ctx, argv[1], 0);
    double c0 = jsgl_to_f64(ctx, argv[2], 0), d = jsgl_to_f64(ctx, argv[3], 1);
    double e = jsgl_to_f64(ctx, argv[4], 0), f = jsgl_to_f64(ctx, argv[5], 0);
    if (!isfinite(a) || !isfinite(b) || !isfinite(c0) || !isfinite(d) || !isfinite(e) || !isfinite(f))
        return JSValueMakeUndefined(ctx);
    if (fabs(a * d - b * c0) <= 1e-12) return JSValueMakeUndefined(ctx);
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c) {
        cairo_matrix_t m;
        cairo_matrix_init(&m, a, b, c0, d, e, f);
        cairo_transform(c->cr, &m);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_reset_transform(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c) cairo_identity_matrix(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_set_line_dash(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    double dashes[32];
    int count = 0;
    bool clear_dash = false;
    if (argc < 1 || !JSValueIsObject(ctx, argv[0])) {
        clear_dash = true;
    } else {
        JSObjectRef arr = (JSObjectRef)argv[0];
        uint32_t n = jsgl_to_u32(ctx, jsgl_get_prop(ctx, arr, "length"));
        if (n == 0) {
            clear_dash = true;
        } else {
            if (n > 32) n = 32;
            double sum = 0.0;
            for (uint32_t i = 0; i < n; i++) {
                JSValueRef v = JSObjectGetPropertyAtIndex(ctx, arr, i, NULL);
                double dv = jsgl_to_f64(ctx, v, -1.0);
                /* HTML5 spec: ignore entire dash list if any entry is negative or non-finite */
                if (!isfinite(dv) || dv < 0.0) return JSValueMakeUndefined(ctx);
                dashes[i] = dv;
                sum += dv;
            }
            /* Cairo enters sticky CAIRO_STATUS_INVALID_DASH if all dashes are 0 */
            if (sum <= 0.0) return JSValueMakeUndefined(ctx);
            count = (int)n;
        }
    }
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (clear_dash) cairo_set_dash(c->cr, NULL, 0, 0.0);
    else cairo_set_dash(c->cr, dashes, count, 0.0);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_begin_path(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c) cairo_new_path(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_close_path(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c) cairo_close_path(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_move_to(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c && argc >= 2) cairo_move_to(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_line_to(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c && argc >= 2) cairo_line_to(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_quadratic_curve_to(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 4) return JSValueMakeUndefined(ctx);
    double cpx = jsgl_to_f64(ctx, argv[0], 0), cpy = jsgl_to_f64(ctx, argv[1], 0);
    double x = jsgl_to_f64(ctx, argv[2], 0), y = jsgl_to_f64(ctx, argv[3], 0);
    double x0 = cpx, y0 = cpy;
    if (cairo_has_current_point(c->cr)) {
        cairo_get_current_point(c->cr, &x0, &y0);
    } else {
        cairo_move_to(c->cr, cpx, cpy);
    }
    double cp1x = x0 + (2.0 / 3.0) * (cpx - x0);
    double cp1y = y0 + (2.0 / 3.0) * (cpy - y0);
    double cp2x = x + (2.0 / 3.0) * (cpx - x);
    double cp2y = y + (2.0 / 3.0) * (cpy - y);
    cairo_curve_to(c->cr, cp1x, cp1y, cp2x, cp2y, x, y);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_bezier_curve_to(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 6) return JSValueMakeUndefined(ctx);
    cairo_curve_to(c->cr,
        jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0),
        jsgl_to_f64(ctx, argv[2], 0), jsgl_to_f64(ctx, argv[3], 0),
        jsgl_to_f64(ctx, argv[4], 0), jsgl_to_f64(ctx, argv[5], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_arc(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 5) return JSValueMakeUndefined(ctx);
    double x = jsgl_to_f64(ctx, argv[0], 0), y = jsgl_to_f64(ctx, argv[1], 0);
    double r = jsgl_to_f64(ctx, argv[2], 0);
    double a0 = jsgl_to_f64(ctx, argv[3], 0), a1 = jsgl_to_f64(ctx, argv[4], 0);
    bool ccw = argc >= 6 ? jsgl_to_bool(ctx, argv[5]) : false;
    if (ccw) cairo_arc_negative(c->cr, x, y, r, a0, a1);
    else cairo_arc(c->cr, x, y, r, a0, a1);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_ellipse(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 7) return JSValueMakeUndefined(ctx);
    double x = jsgl_to_f64(ctx, argv[0], 0), y = jsgl_to_f64(ctx, argv[1], 0);
    double rx = jsgl_to_f64(ctx, argv[2], 1), ry = jsgl_to_f64(ctx, argv[3], 1);
    double rot = jsgl_to_f64(ctx, argv[4], 0);
    double a0 = jsgl_to_f64(ctx, argv[5], 0), a1 = jsgl_to_f64(ctx, argv[6], 0);
    bool ccw = argc >= 8 ? jsgl_to_bool(ctx, argv[7]) : false;
    cairo_save(c->cr);
    cairo_translate(c->cr, x, y);
    cairo_rotate(c->cr, rot);
    cairo_scale(c->cr, rx, ry);
    if (ccw) cairo_arc_negative(c->cr, 0, 0, 1.0, a0, a1);
    else cairo_arc(c->cr, 0, 0, 1.0, a0, a1);
    cairo_restore(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_rect(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (c && argc >= 4)
        cairo_rectangle(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0),
                        jsgl_to_f64(ctx, argv[2], 0), jsgl_to_f64(ctx, argv[3], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_round_rect(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 4) return JSValueMakeUndefined(ctx);
    double x = jsgl_to_f64(ctx, argv[0], 0), y = jsgl_to_f64(ctx, argv[1], 0);
    double w = jsgl_to_f64(ctx, argv[2], 0), h = jsgl_to_f64(ctx, argv[3], 0);
    double r = argc >= 5 ? jsgl_to_f64(ctx, argv[4], 0) : 0;
    if (r < 0) r = 0;
    double mr = fmin(fabs(w), fabs(h)) * 0.5;
    if (r > mr) r = mr;
    cairo_new_sub_path(c->cr);
    cairo_arc(c->cr, x + w - r, y + r, r, -M_PI * 0.5, 0);
    cairo_arc(c->cr, x + w - r, y + h - r, r, 0, M_PI * 0.5);
    cairo_arc(c->cr, x + r, y + h - r, r, M_PI * 0.5, M_PI);
    cairo_arc(c->cr, x + r, y + r, r, M_PI, M_PI * 1.5);
    cairo_close_path(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_clip(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (argc >= 1 && JSValueIsObjectOfClass(ctx, argv[0], g_path2d_cls)) {
        JsglPath2D *p = JSObjectGetPrivate((JSObjectRef)argv[0]);
        if (p && p->svg_d) cairo_apply_svg_path(c->cr, p->svg_d);
    }
    cairo_clip(c->cr);
    c->has_clip = true;
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_fill(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (argc >= 1 && JSValueIsObjectOfClass(ctx, argv[0], g_path2d_cls)) {
        JsglPath2D *p = JSObjectGetPrivate((JSObjectRef)argv[0]);
        if (p && p->svg_d) cairo_apply_svg_path(c->cr, p->svg_d);
    }
    c2d_paint_with_alpha(c, false, true);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_stroke(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (argc >= 1 && JSValueIsObjectOfClass(ctx, argv[0], g_path2d_cls)) {
        JsglPath2D *p = JSObjectGetPrivate((JSObjectRef)argv[0]);
        if (p && p->svg_d) cairo_apply_svg_path(c->cr, p->svg_d);
    }
    c2d_paint_with_alpha(c, true, true);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_fill_text(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 3) return JSValueMakeUndefined(ctx);
    char *txt = jsgl_val_to_cstr(ctx, argv[0]);
    double x = jsgl_to_f64(ctx, argv[1], 0);
    double y = jsgl_to_f64(ctx, argv[2], 0);
    PangoLayout *layout = pango_cairo_create_layout(c->cr);
    PangoFontDescription *desc = c2d_parse_font(c->st.font);
    pango_layout_set_font_description(layout, desc);
    pango_layout_set_text(layout, txt, -1);

    PangoRectangle ink, logical;
    pango_layout_get_pixel_extents(layout, &ink, &logical);
    double baseline = pango_layout_get_baseline(layout) / (double)PANGO_SCALE;

    double dx = 0, dy = -baseline;
    if (strcmp(c->st.text_align, "center") == 0) dx = -logical.width * 0.5;
    else if (strcmp(c->st.text_align, "right") == 0 || strcmp(c->st.text_align, "end") == 0) dx = -logical.width;

    if (strcmp(c->st.text_baseline, "top") == 0 || strcmp(c->st.text_baseline, "hanging") == 0) dy = 0;
    else if (strcmp(c->st.text_baseline, "middle") == 0) dy = -logical.height * 0.5;
    else if (strcmp(c->st.text_baseline, "bottom") == 0) dy = -logical.height;

    cairo_save(c->cr);
    c2d_apply_source(c, false);
    cairo_move_to(c->cr, x + dx, y + dy);
    pango_cairo_show_layout(c->cr, layout);
    cairo_restore(c->cr);

    pango_font_description_free(desc);
    g_object_unref(layout);
    free(txt);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_measure_text(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    JSObjectRef m = JSObjectMake(ctx, NULL, NULL);
    if (!c || argc < 1) {
        jsgl_set_num(ctx, m, "width", 0);
        jsgl_set_num(ctx, m, "fontBoundingBoxAscent", 0);
        jsgl_set_num(ctx, m, "fontBoundingBoxDescent", 0);
        return m;
    }
    char *txt = jsgl_val_to_cstr(ctx, argv[0]);
    PangoLayout *layout = pango_cairo_create_layout(c->cr);
    PangoFontDescription *desc = c2d_parse_font(c->st.font);
    pango_layout_set_font_description(layout, desc);
    pango_layout_set_text(layout, txt, -1);
    PangoRectangle logical;
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    double baseline = pango_layout_get_baseline(layout) / (double)PANGO_SCALE;
    jsgl_set_num(ctx, m, "width", (double)logical.width);
    jsgl_set_num(ctx, m, "fontBoundingBoxAscent", baseline);
    jsgl_set_num(ctx, m, "fontBoundingBoxDescent", fmax(0.0, logical.height - baseline));
    pango_font_description_free(desc);
    g_object_unref(layout);
    free(txt);
    return m;
}

static JSValueRef c2d_draw_image(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || argc < 3 || !JSValueIsObject(ctx, argv[0])) return JSValueMakeUndefined(ctx);
    JsglCanvas2D *src = jsgl_canvas2d_from_canvas_obj(ctx, (JSObjectRef)argv[0]);
    if (!src || !c2d_wake(src)) return JSValueMakeUndefined(ctx);
    src->last_mutate_frame = jsgl_host_frame_no();
    cairo_surface_flush(src->surface);

    double sx = 0, sy = 0, sw = src->width, sh = src->height;
    double dx = 0, dy = 0, dw = src->width, dh = src->height;
    if (argc == 3) {
        dx = jsgl_to_f64(ctx, argv[1], 0);
        dy = jsgl_to_f64(ctx, argv[2], 0);
    } else if (argc == 5) {
        dx = jsgl_to_f64(ctx, argv[1], 0); dy = jsgl_to_f64(ctx, argv[2], 0);
        dw = jsgl_to_f64(ctx, argv[3], sw); dh = jsgl_to_f64(ctx, argv[4], sh);
    } else if (argc >= 9) {
        sx = jsgl_to_f64(ctx, argv[1], 0); sy = jsgl_to_f64(ctx, argv[2], 0);
        sw = jsgl_to_f64(ctx, argv[3], sw); sh = jsgl_to_f64(ctx, argv[4], sh);
        dx = jsgl_to_f64(ctx, argv[5], 0); dy = jsgl_to_f64(ctx, argv[6], 0);
        dw = jsgl_to_f64(ctx, argv[7], sw); dh = jsgl_to_f64(ctx, argv[8], sh);
    }
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return JSValueMakeUndefined(ctx);

    cairo_save(c->cr);
    cairo_rectangle(c->cr, dx, dy, dw, dh);
    cairo_clip(c->cr);
    cairo_translate(c->cr, dx, dy);
    cairo_scale(c->cr, dw / sw, dh / sh);
    cairo_set_source_surface(c->cr, src->surface, -sx, -sy);
    cairo_pattern_set_filter(cairo_get_source(c->cr),
        c->st.image_smoothing ? CAIRO_FILTER_BILINEAR : CAIRO_FILTER_NEAREST);
    cairo_paint_with_alpha(c->cr, c->st.global_alpha);
    cairo_restore(c->cr);
    return JSValueMakeUndefined(ctx);
}

static bool c2d_set_property(JSContextRef ctx, JSObjectRef obj, JSStringRef prop, JSValueRef val, JSValueRef *exc) {
    (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(obj);
    if (!c) return false;
    char name[64];
    JSStringGetUTF8CString(prop, name, sizeof(name));

    if (strcmp(name, "fillStyle") == 0) {
        if (c->st.fill_grad) { cairo_pattern_destroy(c->st.fill_grad); c->st.fill_grad = NULL; }
        if (JSValueIsObjectOfClass(ctx, val, g_grad_cls)) {
            JsglGradient *g = JSObjectGetPrivate((JSObjectRef)val);
            if (g && g->pat) c->st.fill_grad = cairo_pattern_reference(g->pat);
        } else {
            char *cs = jsgl_val_to_cstr(ctx, val);
            jsgl_parse_color(cs, &c->st.fill_color);
            free(cs);
        }
        return true;
    }
    if (strcmp(name, "strokeStyle") == 0) {
        if (c->st.stroke_grad) { cairo_pattern_destroy(c->st.stroke_grad); c->st.stroke_grad = NULL; }
        if (JSValueIsObjectOfClass(ctx, val, g_grad_cls)) {
            JsglGradient *g = JSObjectGetPrivate((JSObjectRef)val);
            if (g && g->pat) c->st.stroke_grad = cairo_pattern_reference(g->pat);
        } else {
            char *cs = jsgl_val_to_cstr(ctx, val);
            jsgl_parse_color(cs, &c->st.stroke_color);
            free(cs);
        }
        return true;
    }
    if (strcmp(name, "lineWidth") == 0) {
        c->st.line_width = jsgl_to_f64(ctx, val, 1.0);
        return true;
    }
    if (strcmp(name, "lineJoin") == 0) {
        char *s = jsgl_val_to_cstr(ctx, val);
        if (strcmp(s, "round") == 0) c->st.line_join = CAIRO_LINE_JOIN_ROUND;
        else if (strcmp(s, "bevel") == 0) c->st.line_join = CAIRO_LINE_JOIN_BEVEL;
        else c->st.line_join = CAIRO_LINE_JOIN_MITER;
        free(s);
        return true;
    }
    if (strcmp(name, "lineCap") == 0) {
        char *s = jsgl_val_to_cstr(ctx, val);
        if (strcmp(s, "round") == 0) c->st.line_cap = CAIRO_LINE_CAP_ROUND;
        else if (strcmp(s, "square") == 0) c->st.line_cap = CAIRO_LINE_CAP_SQUARE;
        else c->st.line_cap = CAIRO_LINE_CAP_BUTT;
        free(s);
        return true;
    }
    if (strcmp(name, "globalAlpha") == 0) {
        c->st.global_alpha = fmax(0.0, fmin(1.0, jsgl_to_f64(ctx, val, 1.0)));
        return true;
    }
    if (strcmp(name, "font") == 0) {
        char *s = jsgl_val_to_cstr(ctx, val);
        snprintf(c->st.font, sizeof(c->st.font), "%s", s);
        free(s);
        return true;
    }
    if (strcmp(name, "textAlign") == 0) {
        char *s = jsgl_val_to_cstr(ctx, val);
        snprintf(c->st.text_align, sizeof(c->st.text_align), "%s", s);
        free(s);
        return true;
    }
    if (strcmp(name, "textBaseline") == 0) {
        char *s = jsgl_val_to_cstr(ctx, val);
        snprintf(c->st.text_baseline, sizeof(c->st.text_baseline), "%s", s);
        free(s);
        return true;
    }
    if (strcmp(name, "imageSmoothingEnabled") == 0) {
        c->st.image_smoothing = jsgl_to_bool(ctx, val);
        return true;
    }
    return false;
}

static JSObjectRef make_image_data_obj(JSContextRef ctx, int w, int h, JSObjectRef existing_arr, JSValueRef *exc) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > 4096) w = 4096;
    if (h > 4096) h = 4096;
    JSObjectRef arr = existing_arr;
    if (!arr) {
        arr = JSObjectMakeTypedArray(ctx, kJSTypedArrayTypeUint8ClampedArray, (size_t)w * (size_t)h * 4u, exc);
        if (!arr) return NULL;
    }
    JSObjectRef obj = JSObjectMake(ctx, NULL, NULL);
    jsgl_set_num(ctx, obj, "width", (double)w);
    jsgl_set_num(ctx, obj, "height", (double)h);
    jsgl_set_prop(ctx, obj, "data", arr);
    return obj;
}

static JSObjectRef imagedata_construct(JSContextRef ctx, JSObjectRef ctor, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)ctor;
    if (argc >= 2 && JSValueIsObject(ctx, argv[0]) &&
        JSValueGetTypedArrayType(ctx, argv[0], NULL) == kJSTypedArrayTypeUint8ClampedArray) {
        JSObjectRef arr = (JSObjectRef)argv[0];
        size_t blen = JSObjectGetTypedArrayByteLength(ctx, arr, NULL);
        int w = jsgl_to_i32(ctx, argv[1]);
        int h = argc >= 3 ? jsgl_to_i32(ctx, argv[2]) : (w > 0 ? (int)(blen / ((size_t)w * 4u)) : 0);
        return make_image_data_obj(ctx, w, h, arr, exc);
    }
    int w = argc >= 1 ? jsgl_to_i32(ctx, argv[0]) : 1;
    int h = argc >= 2 ? jsgl_to_i32(ctx, argv[1]) : 1;
    return make_image_data_obj(ctx, w, h, NULL, exc);
}

static JSValueRef c2d_create_image_data(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)this_obj;
    int64_t w = 1, h = 1;
    if (argc == 1 && JSValueIsObject(ctx, argv[0])) {
        w = (int64_t)jsgl_to_i32(ctx, jsgl_get_prop(ctx, (JSObjectRef)argv[0], "width"));
        h = (int64_t)jsgl_to_i32(ctx, jsgl_get_prop(ctx, (JSObjectRef)argv[0], "height"));
    } else if (argc >= 2) {
        w = (int64_t)jsgl_to_i32(ctx, argv[0]);
        h = (int64_t)jsgl_to_i32(ctx, argv[1]);
        if (w < 0) w = -w;
        if (h < 0) h = -h;
    }
    if (w > 4096) w = 4096;
    if (h > 4096) h = 4096;
    JSObjectRef obj = make_image_data_obj(ctx, (int)w, (int)h, NULL, exc);
    return obj ? (JSValueRef)obj : JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_get_image_data(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn;
    if (argc < 4) return JSValueMakeUndefined(ctx);
    int64_t sx = (int64_t)jsgl_to_i32(ctx, argv[0]);
    int64_t sy = (int64_t)jsgl_to_i32(ctx, argv[1]);
    int64_t sw = (int64_t)jsgl_to_i32(ctx, argv[2]);
    int64_t sh = (int64_t)jsgl_to_i32(ctx, argv[3]);
    if (sw < 0) { sx += sw; sw = -sw; }
    if (sh < 0) { sy += sh; sh = -sh; }
    if (sw > 4096) sw = 4096;
    if (sh > 4096) sh = 4096;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    JSObjectRef obj = make_image_data_obj(ctx, (int)sw, (int)sh, NULL, exc);
    if (!obj) return JSValueMakeUndefined(ctx);
    if (!c2d_wake(c)) return obj;
    cairo_surface_flush(c->surface);
    JSValueRef dv = jsgl_get_prop(ctx, obj, "data");
    uint8_t *dst = JSObjectGetTypedArrayBytesPtr(ctx, (JSObjectRef)dv, NULL);
    size_t dlen = JSObjectGetTypedArrayByteLength(ctx, (JSObjectRef)dv, NULL);
    int ow = jsgl_to_i32(ctx, jsgl_get_prop(ctx, obj, "width"));
    int oh = jsgl_to_i32(ctx, jsgl_get_prop(ctx, obj, "height"));
    if (!dst || ow <= 0 || oh <= 0 || dlen < (size_t)ow * (size_t)oh * 4u) return obj;
    const uint8_t *src = cairo_image_surface_get_data(c->surface);
    int stride = cairo_image_surface_get_stride(c->surface);
    for (int y = 0; y < oh; y++) {
        int64_t cy = sy + (int64_t)y;
        if (cy < 0 || cy >= (int64_t)c->height) continue;
        const uint8_t *srow = src + (size_t)cy * (size_t)stride;
        uint8_t *drow = dst + (size_t)y * (size_t)ow * 4u;
        for (int x = 0; x < ow; x++) {
            int64_t cx = sx + (int64_t)x;
            if (cx < 0 || cx >= (int64_t)c->width) continue;
            size_t si = (size_t)cx * 4u;
            size_t di = (size_t)x * 4u;
            uint8_t b = srow[si + 0];
            uint8_t g = srow[si + 1];
            uint8_t r = srow[si + 2];
            uint8_t a = srow[si + 3];
            if (a == 0) {
                drow[di + 0] = 0; drow[di + 1] = 0; drow[di + 2] = 0; drow[di + 3] = 0;
            } else if (a == 255) {
                drow[di + 0] = r; drow[di + 1] = g; drow[di + 2] = b; drow[di + 3] = 255;
            } else {
                uint32_t ur = ((uint32_t)r * 255u + (uint32_t)(a >> 1)) / (uint32_t)a;
                uint32_t ug = ((uint32_t)g * 255u + (uint32_t)(a >> 1)) / (uint32_t)a;
                uint32_t ub = ((uint32_t)b * 255u + (uint32_t)(a >> 1)) / (uint32_t)a;
                drow[di + 0] = (uint8_t)(ur > 255u ? 255u : ur);
                drow[di + 1] = (uint8_t)(ug > 255u ? 255u : ug);
                drow[di + 2] = (uint8_t)(ub > 255u ? 255u : ub);
                drow[di + 3] = a;
            }
        }
    }
    return obj;
}

static JSValueRef c2d_put_image_data(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    if (argc < 3 || !JSValueIsObject(ctx, argv[0])) return JSValueMakeUndefined(ctx);
    JSObjectRef img = (JSObjectRef)argv[0];
    /* Convert ALL JS arguments before waking Cairo or reading the TypedArray bytes pointer,
     * so user valueOf()/getters cannot resize the canvas or detach the ArrayBuffer mid-call. */
    int64_t iw = (int64_t)jsgl_to_i32(ctx, jsgl_get_prop(ctx, img, "width"));
    int64_t ih = (int64_t)jsgl_to_i32(ctx, jsgl_get_prop(ctx, img, "height"));
    JSValueRef dv = jsgl_get_prop(ctx, img, "data");
    int64_t dx = (int64_t)jsgl_to_i32(ctx, argv[1]);
    int64_t dy = (int64_t)jsgl_to_i32(ctx, argv[2]);
    int64_t dirty_x = 0, dirty_y = 0, dirty_w = iw, dirty_h = ih;
    if (argc >= 7) {
        dirty_x = (int64_t)jsgl_to_i32(ctx, argv[3]);
        dirty_y = (int64_t)jsgl_to_i32(ctx, argv[4]);
        dirty_w = (int64_t)jsgl_to_i32(ctx, argv[5]);
        dirty_h = (int64_t)jsgl_to_i32(ctx, argv[6]);
        if (dirty_w < 0) { dirty_x += dirty_w; dirty_w = -dirty_w; }
        if (dirty_h < 0) { dirty_y += dirty_h; dirty_h = -dirty_h; }
    }
    if (iw <= 0 || ih <= 0 || iw > 8192 || ih > 8192 || !dv || !JSValueIsObject(ctx, dv))
        return JSValueMakeUndefined(ctx);
    if (dirty_x < 0) { dirty_w += dirty_x; dirty_x = 0; }
    if (dirty_y < 0) { dirty_h += dirty_y; dirty_y = 0; }
    if (dirty_x > iw || dirty_y > ih) return JSValueMakeUndefined(ctx);
    if (dirty_w > iw - dirty_x) dirty_w = iw - dirty_x;
    if (dirty_h > ih - dirty_y) dirty_h = ih - dirty_y;
    if (dirty_w <= 0 || dirty_h <= 0) return JSValueMakeUndefined(ctx);

    /* No JS runs below this point. */
    JSTypedArrayType tt = JSValueGetTypedArrayType(ctx, dv, NULL);
    if (tt == kJSTypedArrayTypeNone) return JSValueMakeUndefined(ctx);
    const uint8_t *src = JSObjectGetTypedArrayBytesPtr(ctx, (JSObjectRef)dv, NULL);
    size_t slen = JSObjectGetTypedArrayByteLength(ctx, (JSObjectRef)dv, NULL);
    if (!src || slen < (size_t)iw * (size_t)ih * 4u) return JSValueMakeUndefined(ctx);

    JsglCanvas2D *c = c2d_live_mutate(this_obj);
    if (!c || !c->surface) return JSValueMakeUndefined(ctx);

    cairo_surface_flush(c->surface);
    uint8_t *dst = cairo_image_surface_get_data(c->surface);
    int stride = cairo_image_surface_get_stride(c->surface);
    int64_t y_end = dirty_y + dirty_h;
    int64_t x_end = dirty_x + dirty_w;
    for (int64_t y = dirty_y; y < y_end; y++) {
        int64_t cy = dy + y;
        if (cy < 0 || cy >= (int64_t)c->height) continue;
        const uint8_t *srow = src + (size_t)y * (size_t)iw * 4u;
        uint8_t *drow = dst + (size_t)cy * (size_t)stride;
        for (int64_t x = dirty_x; x < x_end; x++) {
            int64_t cx = dx + x;
            if (cx < 0 || cx >= (int64_t)c->width) continue;
            size_t si = (size_t)x * 4u;
            size_t di = (size_t)cx * 4u;
            uint8_t r = srow[si + 0];
            uint8_t g = srow[si + 1];
            uint8_t b = srow[si + 2];
            uint8_t a = srow[si + 3];
            if (a == 255) {
                drow[di + 0] = b; drow[di + 1] = g; drow[di + 2] = r; drow[di + 3] = 255;
            } else if (a == 0) {
                drow[di + 0] = 0; drow[di + 1] = 0; drow[di + 2] = 0; drow[di + 3] = 0;
            } else {
                drow[di + 0] = (uint8_t)(((uint32_t)b * (uint32_t)a + 127u) / 255u);
                drow[di + 1] = (uint8_t)(((uint32_t)g * (uint32_t)a + 127u) / 255u);
                drow[di + 2] = (uint8_t)(((uint32_t)r * (uint32_t)a + 127u) / 255u);
                drow[di + 3] = a;
            }
        }
    }
    cairo_surface_mark_dirty(c->surface);
    return JSValueMakeUndefined(ctx);
}

static JSStaticFunction g_grad_fns[] = {
    { "addColorStop", grad_add_color_stop, kJSPropertyAttributeNone },
    { NULL, NULL, 0 }
};

static JSStaticFunction g_c2d_fns[] = {
    { "fillRect", c2d_fill_rect, kJSPropertyAttributeNone },
    { "strokeRect", c2d_stroke_rect, kJSPropertyAttributeNone },
    { "clearRect", c2d_clear_rect, kJSPropertyAttributeNone },
    { "createLinearGradient", c2d_create_linear_gradient, kJSPropertyAttributeNone },
    { "createRadialGradient", c2d_create_radial_gradient, kJSPropertyAttributeNone },
    { "save", c2d_save, kJSPropertyAttributeNone },
    { "restore", c2d_restore, kJSPropertyAttributeNone },
    { "translate", c2d_translate, kJSPropertyAttributeNone },
    { "rotate", c2d_rotate, kJSPropertyAttributeNone },
    { "scale", c2d_scale, kJSPropertyAttributeNone },
    { "setTransform", c2d_set_transform, kJSPropertyAttributeNone },
    { "transform", c2d_transform, kJSPropertyAttributeNone },
    { "resetTransform", c2d_reset_transform, kJSPropertyAttributeNone },
    { "setLineDash", c2d_set_line_dash, kJSPropertyAttributeNone },
    { "beginPath", c2d_begin_path, kJSPropertyAttributeNone },
    { "closePath", c2d_close_path, kJSPropertyAttributeNone },
    { "moveTo", c2d_move_to, kJSPropertyAttributeNone },
    { "lineTo", c2d_line_to, kJSPropertyAttributeNone },
    { "quadraticCurveTo", c2d_quadratic_curve_to, kJSPropertyAttributeNone },
    { "bezierCurveTo", c2d_bezier_curve_to, kJSPropertyAttributeNone },
    { "arc", c2d_arc, kJSPropertyAttributeNone },
    { "ellipse", c2d_ellipse, kJSPropertyAttributeNone },
    { "rect", c2d_rect, kJSPropertyAttributeNone },
    { "roundRect", c2d_round_rect, kJSPropertyAttributeNone },
    { "clip", c2d_clip, kJSPropertyAttributeNone },
    { "fill", c2d_fill, kJSPropertyAttributeNone },
    { "stroke", c2d_stroke, kJSPropertyAttributeNone },
    { "fillText", c2d_fill_text, kJSPropertyAttributeNone },
    { "measureText", c2d_measure_text, kJSPropertyAttributeNone },
    { "drawImage", c2d_draw_image, kJSPropertyAttributeNone },
    { "createImageData", c2d_create_image_data, kJSPropertyAttributeNone },
    { "getImageData", c2d_get_image_data, kJSPropertyAttributeNone },
    { "putImageData", c2d_put_image_data, kJSPropertyAttributeNone },
    { NULL, NULL, 0 }
};

void jsgl_canvas2d_init_globals(JSContextRef ctx) {
    if (!g_grad_cls) {
        JSClassDefinition def = kJSClassDefinitionEmpty;
        def.className = "CanvasGradient";
        def.finalize = grad_finalize;
        def.staticFunctions = g_grad_fns;
        g_grad_cls = JSClassCreate(&def);
    }
    if (!g_path2d_cls) {
        JSClassDefinition def = kJSClassDefinitionEmpty;
        def.className = "Path2D";
        def.finalize = path2d_finalize;
        def.callAsConstructor = path2d_construct;
        g_path2d_cls = JSClassCreate(&def);
    }
    if (!g_c2d_cls) {
        JSClassDefinition def = kJSClassDefinitionEmpty;
        def.className = "CanvasRenderingContext2D";
        def.finalize = c2d_finalize;
        def.setProperty = c2d_set_property;
        def.staticFunctions = g_c2d_fns;
        g_c2d_cls = JSClassCreate(&def);
    }
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSObjectRef path_ctor = JSObjectMakeConstructor(ctx, g_path2d_cls, path2d_construct);
    jsgl_set_prop(ctx, global, "Path2D", path_ctor);
    JSObjectRef imgd_ctor = JSObjectMakeConstructor(ctx, NULL, imagedata_construct);
    jsgl_set_prop(ctx, global, "ImageData", imgd_ctor);
}

JSObjectRef jsgl_canvas2d_create_context(JSContextRef ctx, JSObjectRef canvas_obj, int width, int height) {
    /* Idempotent per HTML5 spec: reuse existing 2D context instead of leaking Cairo surfaces! */
    if (canvas_obj) {
        JSValueRef existing = jsgl_get_prop(ctx, canvas_obj, "__jsgl_c2d");
        if (existing && JSValueIsObjectOfClass(ctx, existing, g_c2d_cls)) {
            return (JSObjectRef)existing;
        }
    }
    JsglCanvas2D *c = calloc(1, sizeof(*c));
    c2d_state_init(&c->st);
    c->width = c2d_clamp_dim(width);
    c->height = c2d_clamp_dim(height);
    c->last_mutate_frame = jsgl_host_frame_no();
    c2d_list_add(c);
    JSObjectRef obj = JSObjectMake(ctx, g_c2d_cls, c);
    jsgl_set_prop(ctx, obj, "canvas", canvas_obj);
    jsgl_set_prop(ctx, canvas_obj, "__jsgl_c2d", obj);
    return obj;
}

JsglCanvas2D *jsgl_canvas2d_from_canvas_obj(JSContextRef ctx, JSObjectRef canvas_obj) {
    if (!canvas_obj) return NULL;
    JSValueRef v = jsgl_get_prop(ctx, canvas_obj, "__jsgl_c2d");
    if (!v || !JSValueIsObjectOfClass(ctx, v, g_c2d_cls)) return NULL;
    JsglCanvas2D *c = JSObjectGetPrivate((JSObjectRef)v);
    if (c) {
        int w = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas_obj, "width"));
        int h = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas_obj, "height"));
        if (w > 0 && h > 0 && (c2d_clamp_dim(w) != c->width || c2d_clamp_dim(h) != c->height)) {
            c2d_reset_dims_lazy(c, w, h);
        }
    }
    return c;
}

/* Called on explicit JS `canvas.width = ...` or `canvas.height = ...`:
 * HTML5 spec requires clearing pixels & resetting state even when size is unchanged! */
void jsgl_canvas2d_sync_size(JSContextRef ctx, JSObjectRef canvas_obj, JsglCanvas2D *c) {
    if (!c || !canvas_obj) return;
    int w = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas_obj, "width"));
    int h = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas_obj, "height"));
    if (w > 0 && h > 0) {
        c2d_reset_dims_lazy(c, w, h);
    }
}

const uint8_t *jsgl_canvas2d_get_bgra(JsglCanvas2D *c, int *out_w, int *out_h, int *out_stride) {
    if (!c || !c2d_wake(c)) return NULL;
    cairo_surface_flush(c->surface);
    if (out_w) *out_w = c->width;
    if (out_h) *out_h = c->height;
    if (out_stride) *out_stride = cairo_image_surface_get_stride(c->surface);
    return cairo_image_surface_get_data(c->surface);
}

void jsgl_canvas2d_mark_uploaded(JsglCanvas2D *c, uint64_t frame_no) {
    if (!c) return;
    c->uploaded_to_gl = true;
    (void)frame_no;
}

size_t jsgl_canvas2d_sweep(uint64_t frame_no) {
    size_t freed_total = 0;
    for (JsglCanvas2D *c = g_c2d_head; c; c = c->next) {
        if (!c->surface || !c->uploaded_to_gl) continue;
        if (frame_no < c->last_mutate_frame + 4) continue;
        if ((size_t)c->width * (size_t)c->height * 4 < 16384) continue;
        freed_total += c2d_hibernate(c);
    }
    if (freed_total > 0) jsgl_host_note_native_churn(freed_total);
    return freed_total;
}

bool jsgl_canvas2d_self_test(JSContextRef ctx) {
    JSObjectRef canvas = JSObjectMake(ctx, NULL, NULL);
    jsgl_set_num(ctx, canvas, "width", 128);
    jsgl_set_num(ctx, canvas, "height", 256);
    JSObjectRef c2d_obj = jsgl_canvas2d_create_context(ctx, canvas, 128, 256);
    /* Idempotent getContext('2d') must return the exact same wrapper object */
    JSObjectRef c2d_again = jsgl_canvas2d_create_context(ctx, canvas, 128, 256);
    if (!JSValueIsStrictEqual(ctx, c2d_obj, c2d_again)) return false;

    JSObjectRef global = JSContextGetGlobalObject(ctx);
    jsgl_set_prop(ctx, global, "__test_c2d", c2d_obj);
    JSStringRef code = JSStringCreateWithUTF8CString(
        "var g = __test_c2d.createLinearGradient(0, 0, 0, 256);"
        "g.addColorStop(0, '#0b0d14');"
        "g.addColorStop(0.5, 'rgb(122, 162, 247)');"
        "g.addColorStop(1, '#ffffff');"
        "__test_c2d.fillStyle = g;"
        "__test_c2d.fillRect(0, 0, 128, 256);"
        "var p = new Path2D('M 0 0 L 10 10 Z');"
        "__test_c2d.fill(p);"
        "__test_c2d.setLineDash([0, 0]);"
        "__test_c2d.transform(0, 0, 0, 0, 0, 0);"
        "var id = __test_c2d.createImageData(4, 4);"
        "id.data[0]=200; id.data[1]=100; id.data[2]=50; id.data[3]=255;"
        "__test_c2d.putImageData(id, 2, 2, 0, 0, 0x7fffffff, 4);"
        "var rd = __test_c2d.getImageData(2, 2, 1, 1);"
        "var id_ok = (rd.data[0]===200 && rd.data[1]===100 && rd.data[2]===50 && rd.data[3]===255);"
        "id_ok && __test_c2d.measureText('HELLO').width > 0;"
    );
    JSValueRef exc = NULL;
    JSValueRef res = JSEvaluateScript(ctx, code, NULL, NULL, 1, &exc);
    JSStringRelease(code);
    if (exc || !JSValueToBoolean(ctx, res)) {
        jsgl_log_exception(ctx, exc, "canvas2d_self_test");
        return false;
    }
    JsglCanvas2D *c = jsgl_canvas2d_from_canvas_obj(ctx, canvas);
    /* Test RLE hibernation + lossless wake */
    jsgl_canvas2d_mark_uploaded(c, 0);
    size_t freed = jsgl_canvas2d_sweep(10);
    if (freed == 0 || c->surface != NULL) return false;
    int w = 0, h = 0, stride = 0;
    const uint8_t *px = jsgl_canvas2d_get_bgra(c, &w, &h, &stride);
    if (!px || w != 128 || h != 256) return false;
    uint8_t top_b = px[0], top_r = px[2];
    uint8_t bot_r = px[255 * stride + 2];
    if (top_r > 25 || top_b > 35 || bot_r < 245) return false;
    return true;
}
