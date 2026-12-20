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
    char font[128];
    char text_align[16];
    char text_baseline[16];
    bool image_smoothing;
} C2dState;

#define C2D_STACK_MAX 32

struct JsglCanvas2D {
    cairo_surface_t *surface;
    cairo_t *cr;
    int width;
    int height;
    C2dState st;
    C2dState stack[C2D_STACK_MAX];
    int sp;
};

static JSClassRef g_c2d_cls = NULL;

static void c2d_state_init(C2dState *st) {
    memset(st, 0, sizeof(*st));
    st->fill_color = (JsglColor){0, 0, 0, 1};
    st->stroke_color = (JsglColor){0, 0, 0, 1};
    st->line_width = 1.0;
    st->global_alpha = 1.0;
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

static void c2d_ensure_surface(JsglCanvas2D *c, int w, int h) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (c->surface && c->width == w && c->height == h) return;
    if (c->cr) cairo_destroy(c->cr);
    if (c->surface) cairo_surface_destroy(c->surface);
    c->width = w;
    c->height = h;
    c->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    c->cr = cairo_create(c->surface);
}

static void c2d_finalize(JSObjectRef obj) {
    JsglCanvas2D *c = JSObjectGetPrivate(obj);
    if (!c) return;
    while (c->sp > 0) c2d_state_clear(&c->stack[--c->sp]);
    c2d_state_clear(&c->st);
    if (c->cr) cairo_destroy(c->cr);
    if (c->surface) cairo_surface_destroy(c->surface);
    free(c);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    cairo_save(c->cr);
    cairo_set_operator(c->cr, CAIRO_OPERATOR_CLEAR);
    cairo_rectangle(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0),
                    jsgl_to_f64(ctx, argv[2], 0), jsgl_to_f64(ctx, argv[3], 0));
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    cairo_save(c->cr);
    if (c->sp < C2D_STACK_MAX) {
        memset(&c->stack[c->sp], 0, sizeof(C2dState));
        c2d_state_copy(&c->stack[c->sp], &c->st);
        c->sp++;
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_restore(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    cairo_restore(c->cr);
    if (c->sp > 0) {
        c->sp--;
        c2d_state_copy(&c->st, &c->stack[c->sp]);
        c2d_state_clear(&c->stack[c->sp]);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_translate(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c && argc >= 2) cairo_translate(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_rotate(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c && argc >= 1) cairo_rotate(c->cr, jsgl_to_f64(ctx, argv[0], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_scale(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c && argc >= 2) cairo_scale(c->cr, jsgl_to_f64(ctx, argv[0], 1), jsgl_to_f64(ctx, argv[1], 1));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_set_transform(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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

static JSValueRef c2d_begin_path(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c) cairo_new_path(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_close_path(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)argc; (void)argv; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c) cairo_close_path(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_move_to(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c && argc >= 2) cairo_move_to(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_line_to(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c && argc >= 2) cairo_line_to(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_arc(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (c && argc >= 4)
        cairo_rectangle(c->cr, jsgl_to_f64(ctx, argv[0], 0), jsgl_to_f64(ctx, argv[1], 0),
                        jsgl_to_f64(ctx, argv[2], 0), jsgl_to_f64(ctx, argv[3], 0));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_round_rect(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (!c) return JSValueMakeUndefined(ctx);
    if (argc >= 1 && JSValueIsObjectOfClass(ctx, argv[0], g_path2d_cls)) {
        JsglPath2D *p = JSObjectGetPrivate((JSObjectRef)argv[0]);
        if (p && p->svg_d) cairo_apply_svg_path(c->cr, p->svg_d);
    }
    cairo_clip(c->cr);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef c2d_fill(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj, size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)fn; (void)exc;
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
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
    JsglCanvas2D *c = JSObjectGetPrivate(this_obj);
    if (!c || argc < 3 || !JSValueIsObject(ctx, argv[0])) return JSValueMakeUndefined(ctx);
    JsglCanvas2D *src = jsgl_canvas2d_from_canvas_obj(ctx, (JSObjectRef)argv[0]);
    if (!src || !src->surface) return JSValueMakeUndefined(ctx);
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
        if (strcmp(s, "round") == 0) cairo_set_line_join(c->cr, CAIRO_LINE_JOIN_ROUND);
        else if (strcmp(s, "bevel") == 0) cairo_set_line_join(c->cr, CAIRO_LINE_JOIN_BEVEL);
        else cairo_set_line_join(c->cr, CAIRO_LINE_JOIN_MITER);
        free(s);
        return true;
    }
    if (strcmp(name, "lineCap") == 0) {
        char *s = jsgl_val_to_cstr(ctx, val);
        if (strcmp(s, "round") == 0) cairo_set_line_cap(c->cr, CAIRO_LINE_CAP_ROUND);
        else if (strcmp(s, "square") == 0) cairo_set_line_cap(c->cr, CAIRO_LINE_CAP_SQUARE);
        else cairo_set_line_cap(c->cr, CAIRO_LINE_CAP_BUTT);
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
    { "beginPath", c2d_begin_path, kJSPropertyAttributeNone },
    { "closePath", c2d_close_path, kJSPropertyAttributeNone },
    { "moveTo", c2d_move_to, kJSPropertyAttributeNone },
    { "lineTo", c2d_line_to, kJSPropertyAttributeNone },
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
}

JSObjectRef jsgl_canvas2d_create_context(JSContextRef ctx, JSObjectRef canvas_obj, int width, int height) {
    JsglCanvas2D *c = calloc(1, sizeof(*c));
    c2d_state_init(&c->st);
    c2d_ensure_surface(c, width, height);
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
    if (c) jsgl_canvas2d_sync_size(ctx, canvas_obj, c);
    return c;
}

void jsgl_canvas2d_sync_size(JSContextRef ctx, JSObjectRef canvas_obj, JsglCanvas2D *c) {
    if (!c || !canvas_obj) return;
    int w = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas_obj, "width"));
    int h = jsgl_to_i32(ctx, jsgl_get_prop(ctx, canvas_obj, "height"));
    if (w > 0 && h > 0 && (w != c->width || h != c->height)) {
        c2d_ensure_surface(c, w, h);
    }
}

const uint8_t *jsgl_canvas2d_get_bgra(JsglCanvas2D *c, int *out_w, int *out_h, int *out_stride) {
    if (!c || !c->surface) return NULL;
    cairo_surface_flush(c->surface);
    if (out_w) *out_w = c->width;
    if (out_h) *out_h = c->height;
    if (out_stride) *out_stride = cairo_image_surface_get_stride(c->surface);
    return cairo_image_surface_get_data(c->surface);
}

bool jsgl_canvas2d_self_test(JSContextRef ctx) {
    JSObjectRef canvas = JSObjectMake(ctx, NULL, NULL);
    jsgl_set_num(ctx, canvas, "width", 1);
    jsgl_set_num(ctx, canvas, "height", 256);
    JSObjectRef c2d_obj = jsgl_canvas2d_create_context(ctx, canvas, 1, 256);
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    jsgl_set_prop(ctx, global, "__test_c2d", c2d_obj);
    JSStringRef code = JSStringCreateWithUTF8CString(
        "var g = __test_c2d.createLinearGradient(0, 0, 0, 256);"
        "g.addColorStop(0, '#0b0d14');"
        "g.addColorStop(0.5, 'rgb(122, 162, 247)');"
        "g.addColorStop(1, '#ffffff');"
        "__test_c2d.fillStyle = g;"
        "__test_c2d.fillRect(0, 0, 1, 256);"
        "var p = new Path2D('M 0 0 L 1 1 Z');"
        "__test_c2d.fill(p);"
        "__test_c2d.measureText('HELLO').width > 0;"
    );
    JSValueRef exc = NULL;
    JSValueRef res = JSEvaluateScript(ctx, code, NULL, NULL, 1, &exc);
    JSStringRelease(code);
    if (exc || !JSValueToBoolean(ctx, res)) {
        jsgl_log_exception(ctx, exc, "canvas2d_self_test");
        return false;
    }
    JsglCanvas2D *c = jsgl_canvas2d_from_canvas_obj(ctx, canvas);
    int w = 0, h = 0, stride = 0;
    const uint8_t *px = jsgl_canvas2d_get_bgra(c, &w, &h, &stride);
    if (!px || w != 1 || h != 256) return false;
    /* Top pixel should be dark (#0b0d14 -> R~11, G~13, B~20), bottom pixel bright white (R~255) */
    uint8_t top_b = px[0], top_r = px[2];
    uint8_t bot_r = px[255 * stride + 2];
    if (top_r > 25 || top_b > 35 || bot_r < 245) return false;
    return true;
}
