#include "jsgl.h"
#include "../svg/theme.h"
#include "../svg/fps_hud.h"

#include <pango/pangocairo.h>
#include <libxml/HTMLparser.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * jsgl_hud.c — Lightweight Dirty-Checked Cairo/Pango HUD Overlay + Hit-Testing
 * for Game Vibes & generic HTML overlays (#hud, #banner, .screen.show, .dialog.show).
 *
 * Memory budget:
 *   - 0 B RAM / 0 B VRAM on wallpapers with no HUD elements.
 *   - < 1.5 MiB VRAM on Game Vibes (compact top bar texture + compact centered card
 *     texture + untextured GPU quad for fullscreen scrims).
 *   - Re-rasterizes ONLY when visible DOM state hash or hover index changes.
 *   - Saves & restores GLES3 bindings so Three.js WebGLState cache stays coherent.
 */

#define HUD_MAX_HITS 64

typedef struct {
    float x, y, w, h;
    JSObjectRef elem;
    bool is_active;
} HudHitBox;

typedef struct {
    GLuint prog;
    GLuint vao;
    GLuint vbo;
    GLint u_solid;
    GLint u_color;
    GLint u_tex;
    GLuint bar_tex;
    int bar_w, bar_h;
    float bar_y;
    GLuint card_tex;
    int card_w, card_h;
    float card_x, card_y;
    bool has_scrim;
    bool is_dialog;
    float scrim_rgba[4];
    bool has_bar;
    bool has_card;
    bool has_hud_dom;

    uint64_t last_hash;
    int last_w, last_h, last_inset;
    int hover_idx;
    uint32_t frame_tick;
    bool force_check;

    HudHitBox hits[HUD_MAX_HITS];
    int hit_count;
    OmFpsHud fps_hud;
} JsglHud;

static JsglHud g_hud;

/* ---- Color helpers from OmTheme ---- */

static void hex_to_rgb(const char *hex, double *r, double *g, double *b) {
    *r = *g = *b = 1.0;
    if (!hex) return;
    if (*hex == '#') hex++;
    if (strlen(hex) < 6) return;
    unsigned int rv = 0, gv = 0, bv = 0;
    if (sscanf(hex, "%2x%2x%2x", &rv, &gv, &bv) == 3) {
        *r = rv / 255.0;
        *g = gv / 255.0;
        *b = bv / 255.0;
    }
}

static const char *theme_tok(const OmTheme *t, const char *name, const char *fallback) {
    if (t) {
        for (int i = 0; i < t->token_count; i++) {
            if (strcmp(t->tokens[i].name, name) == 0 && t->tokens[i].hex[0])
                return t->tokens[i].hex;
        }
    }
    return fallback;
}

/* ---- JS DOM traversal helpers ---- */

static bool el_has_class(JSContextRef ctx, JSObjectRef el, const char *cls) {
    char *cn = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "className"));
    bool found = false;
    if (cn && cn[0]) {
        const char *p = cn;
        size_t clen = strlen(cls);
        while (*p) {
            while (*p == ' ' || *p == '\t' || *p == '\n') p++;
            const char *s = p;
            while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
            if ((size_t)(p - s) == clen && memcmp(s, cls, clen) == 0) { found = true; break; }
        }
    }
    free(cn);
    return found;
}

static bool el_is_hidden(JSContextRef ctx, JSObjectRef el) {
    if (jsgl_to_bool(ctx, jsgl_get_prop(ctx, el, "hidden"))) return true;
    JSValueRef st = jsgl_get_prop(ctx, el, "style");
    if (st && JSValueIsObject(ctx, st)) {
        char *disp = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, (JSObjectRef)st, "display"));
        bool none = (disp && strcmp(disp, "none") == 0);
        free(disp);
        if (none) return true;
    }
    return false;
}

/* Recursively collect visible inner text of a DOM subtree (depth-capped + UTF-8 safe) */
static void collect_text_rec(JSContextRef ctx, JSObjectRef el, bool skip_buttons, bool hud_root, int depth, char *out, size_t cap, size_t *len) {
    if (!el || depth > 32 || el_is_hidden(ctx, el)) return;
    char *tag = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "tagName"));
    bool skip = (tag && (strcmp(tag, "SVG") == 0 || strcmp(tag, "PATH") == 0 || strcmp(tag, "SCRIPT") == 0 || strcmp(tag, "STYLE") == 0 ||
                         strcmp(tag, "TEMPLATE") == 0 || (skip_buttons && strcmp(tag, "BUTTON") == 0)));
    free(tag);
    if (skip) return;

    /* Skip toast/status banners directly under #hud unless .show is active */
    if (hud_root) {
        char *id = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "id"));
        bool hide_toast = (id && (strcmp(id, "status") == 0 || strcmp(id, "toast") == 0) && !el_has_class(ctx, el, "show"));
        free(id);
        if (hide_toast) return;
    }

    char *tc = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "textContent"));
    if (tc && tc[0]) {
        /* Collapse whitespace runs */
        bool prev_sp = (*len == 0 || out[*len - 1] == ' ');
        for (const char *p = tc; *p && *len + 1 < cap; p++) {
            unsigned char c = (unsigned char)*p;
            if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
                if (!prev_sp) { out[(*len)++] = ' '; prev_sp = true; }
            } else {
                out[(*len)++] = (char)c;
                prev_sp = false;
            }
        }
        /* Trim incomplete trailing UTF-8 multibyte sequence if truncated */
        while (*len > 0 && ((unsigned char)out[*len - 1] & 0xC0) == 0x80) (*len)--;
        if (*len > 0 && ((unsigned char)out[*len - 1] & 0x80) != 0) (*len)--;
        out[*len] = '\0';
    }
    free(tc);

    JSValueRef ch_v = jsgl_get_prop(ctx, el, "children");
    if (!ch_v || !JSValueIsObject(ctx, ch_v)) return;
    JSObjectRef ch = (JSObjectRef)ch_v;
    uint32_t n = jsgl_to_u32(ctx, jsgl_get_prop(ctx, ch, "length"));
    for (uint32_t i = 0; i < n; i++) {
        JSValueRef child = JSObjectGetPropertyAtIndex(ctx, ch, i, NULL);
        if (child && JSValueIsObject(ctx, child)) {
            if (*len > 0 && out[*len - 1] != ' ' && *len + 1 < cap) { out[(*len)++] = ' '; out[*len] = '\0'; }
            collect_text_rec(ctx, (JSObjectRef)child, skip_buttons, false, depth + 1, out, cap, len);
        }
    }
}

static void collect_text(JSContextRef ctx, JSObjectRef el, char *out, size_t cap) {
    size_t len = 0;
    out[0] = '\0';
    collect_text_rec(ctx, el, false, false, 0, out, cap, &len);
    while (len > 0 && out[len - 1] == ' ') out[--len] = '\0';
}

static void collect_hud_summary(JSContextRef ctx, JSObjectRef hud_el, char *out, size_t cap) {
    size_t len = 0;
    out[0] = '\0';
    JSValueRef ch_v = jsgl_get_prop(ctx, hud_el, "children");
    if (!ch_v || !JSValueIsObject(ctx, ch_v)) return;
    JSObjectRef ch = (JSObjectRef)ch_v;
    uint32_t n = jsgl_to_u32(ctx, jsgl_get_prop(ctx, ch, "length"));
    for (uint32_t i = 0; i < n; i++) {
        JSValueRef child = JSObjectGetPropertyAtIndex(ctx, ch, i, NULL);
        if (child && JSValueIsObject(ctx, child)) {
            if (len > 0 && out[len - 1] != ' ' && len + 1 < cap) { out[len++] = ' '; out[len] = '\0'; }
            collect_text_rec(ctx, (JSObjectRef)child, true, true, 0, out, cap, &len);
        }
    }
    while (len > 0 && out[len - 1] == ' ') out[--len] = '\0';
}

/* FNV-1a hash of visible HUD DOM state for zero-cost dirty checking */
static void hash_str(uint64_t *h, const char *s) {
    if (!s) return;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        *h ^= *p;
        *h *= 1099511628211ULL;
    }
    *h ^= 0xff;
    *h *= 1099511628211ULL;
}

static void hash_dom_rec(JSContextRef ctx, JSObjectRef el, uint64_t *h, int depth) {
    if (!el || depth > 12) return;
    char *tag = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "tagName"));
    if (tag && (strcmp(tag, "CANVAS") == 0 || strcmp(tag, "SVG") == 0 || strcmp(tag, "PATH") == 0 ||
                strcmp(tag, "SCRIPT") == 0 || strcmp(tag, "STYLE") == 0 || strcmp(tag, "TEMPLATE") == 0)) {
        free(tag);
        return;
    }
    hash_str(h, tag);
    free(tag);
    char *cn = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "className"));
    hash_str(h, cn);
    free(cn);
    bool hid = el_is_hidden(ctx, el);
    bool dis = jsgl_to_bool(ctx, jsgl_get_prop(ctx, el, "disabled"));
    *h ^= (uint64_t)(hid | (dis << 1));
    *h *= 1099511628211ULL;
    if (hid) return;
    char *tc = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "textContent"));
    hash_str(h, tc);
    free(tc);

    JSValueRef ch_v = jsgl_get_prop(ctx, el, "children");
    if (!ch_v || !JSValueIsObject(ctx, ch_v)) return;
    JSObjectRef ch = (JSObjectRef)ch_v;
    uint32_t n = jsgl_to_u32(ctx, jsgl_get_prop(ctx, ch, "length"));
    for (uint32_t i = 0; i < n; i++) {
        JSValueRef child = JSObjectGetPropertyAtIndex(ctx, ch, i, NULL);
        if (child && JSValueIsObject(ctx, child)) hash_dom_rec(ctx, (JSObjectRef)child, h, depth + 1);
    }
}

static JSObjectRef find_by_id(JSContextRef ctx, const char *id) {
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSValueRef doc_v = jsgl_get_prop(ctx, global, "document");
    if (!doc_v || !JSValueIsObject(ctx, doc_v)) return NULL;
    JSValueRef fn = jsgl_get_prop(ctx, (JSObjectRef)doc_v, "getElementById");
    if (!fn || !JSValueIsObject(ctx, fn)) return NULL;
    JSValueRef a[1] = { jsgl_str(ctx, id) };
    JSValueRef res = JSObjectCallAsFunction(ctx, (JSObjectRef)fn, (JSObjectRef)doc_v, 1, a, NULL);
    return (res && JSValueIsObject(ctx, res)) ? (JSObjectRef)res : NULL;
}

static JSObjectRef find_visible_overlay(JSContextRef ctx, const char *cls_name) {
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSValueRef doc_v = jsgl_get_prop(ctx, global, "document");
    if (!doc_v || !JSValueIsObject(ctx, doc_v)) return NULL;
    JSValueRef body_v = jsgl_get_prop(ctx, (JSObjectRef)doc_v, "body");
    if (!body_v || !JSValueIsObject(ctx, body_v)) return NULL;
    JSValueRef ch_v = jsgl_get_prop(ctx, (JSObjectRef)body_v, "children");
    if (!ch_v || !JSValueIsObject(ctx, ch_v)) return NULL;
    JSObjectRef ch = (JSObjectRef)ch_v;
    uint32_t n = jsgl_to_u32(ctx, jsgl_get_prop(ctx, ch, "length"));
    for (uint32_t i = 0; i < n; i++) {
        JSValueRef item = JSObjectGetPropertyAtIndex(ctx, ch, i, NULL);
        if (!item || !JSValueIsObject(ctx, item)) continue;
        JSObjectRef el = (JSObjectRef)item;
        if (el_has_class(ctx, el, cls_name) && el_has_class(ctx, el, "show") && !el_is_hidden(ctx, el)) {
            return el;
        }
    }
    return NULL;
}

/* ---- Cairo / Pango Drawing Helpers ---- */

static void hud_round_rect(cairo_t *cr, double x, double y, double w, double h, double r) {
    if (r > w * 0.5) r = w * 0.5;
    if (r > h * 0.5) r = h * 0.5;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI * 0.5, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI * 0.5);
    cairo_arc(cr, x + r, y + h - r, r, M_PI * 0.5, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, M_PI * 1.5);
    cairo_close_path(cr);
}

static int draw_pango_text_ex(cairo_t *cr, const char *text, const char *font_str,
                              double x, double y, double max_w, PangoAlignment align,
                              bool single_line_ellipsize,
                              double r, double g, double b, double a, int *out_w) {
    if (!text || !text[0]) { if (out_w) *out_w = 0; return 0; }
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *desc = pango_font_description_from_string(font_str);
    pango_layout_set_font_description(layout, desc);
    if (max_w > 0) {
        pango_layout_set_width(layout, (int)(max_w * PANGO_SCALE));
        if (single_line_ellipsize) {
            pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        } else {
            pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
        }
    }
    pango_layout_set_alignment(layout, align);
    pango_layout_set_text(layout, text, -1);

    PangoRectangle logical;
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    double dx = x;
    if (max_w <= 0) {
        if (align == PANGO_ALIGN_CENTER) dx -= logical.width * 0.5;
        else if (align == PANGO_ALIGN_RIGHT) dx -= logical.width;
    }
    cairo_save(cr);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_move_to(cr, dx, y);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);

    int h = logical.height;
    if (out_w) *out_w = logical.width;
    pango_font_description_free(desc);
    g_object_unref(layout);
    return h;
}

static int draw_pango_text(cairo_t *cr, const char *text, const char *font_str,
                           double x, double y, double max_w, PangoAlignment align,
                           double r, double g, double b, double a, int *out_w) {
    return draw_pango_text_ex(cr, text, font_str, x, y, max_w, align, false, r, g, b, a, out_w);
}

static void upload_cairo_surface_to_tex(cairo_surface_t *surf, GLuint *tex, int *out_w, int *out_h) {
    if (!surf || cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) return;
    cairo_surface_flush(surf);
    int w = cairo_image_surface_get_width(surf);
    int h = cairo_image_surface_get_height(surf);
    int stride = cairo_image_surface_get_stride(surf);
    const uint8_t *src = cairo_image_surface_get_data(surf);
    if (!src || w <= 0 || h <= 0) return;
    uint8_t *rgba = malloc((size_t)w * (size_t)h * 4);
    if (!rgba) return;
    /* Keep Cairo's premultiplied alpha for GL_ONE, GL_ONE_MINUS_SRC_ALPHA blending; only swap B<->R */
    for (int y = 0; y < h; y++) {
        const uint8_t *sr = src + (size_t)y * (size_t)stride;
        uint8_t *dr = rgba + (size_t)y * (size_t)w * 4;
        for (int x = 0; x < w; x++) {
            dr[x * 4 + 0] = sr[x * 4 + 2];
            dr[x * 4 + 1] = sr[x * 4 + 1];
            dr[x * 4 + 2] = sr[x * 4 + 0];
            dr[x * 4 + 3] = sr[x * 4 + 3];
        }
    }
    if (!*tex) glGenTextures(1, tex);
    GLint prev_align = 4, prev_pbo = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_align);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &prev_pbo);
    if (prev_pbo) glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, *tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_align);
    if (prev_pbo) glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)prev_pbo);
    free(rgba);
    *out_w = w;
    *out_h = h;
}

static void hud_add_hit(JSContextRef ctx, float x, float y, float w, float h, JSObjectRef elem, bool active) {
    if (g_hud.hit_count >= HUD_MAX_HITS || !elem) return;
    JSValueProtect(ctx, elem);
    g_hud.hits[g_hud.hit_count++] = (HudHitBox){ x, y, w, h, elem, active };
}

static void hud_clear_hits(JSContextRef ctx) {
    for (int i = 0; i < g_hud.hit_count; i++) {
        if (ctx && g_hud.hits[i].elem) JSValueUnprotect(ctx, g_hud.hits[i].elem);
    }
    g_hud.hit_count = 0;
}

/* Collect interactive buttons inside a subtree (depth-capped) */
static void collect_buttons_rec(JSContextRef ctx, JSObjectRef el, JSObjectRef *out, int *cnt, int max_n, int depth) {
    if (!el || depth > 32 || el_is_hidden(ctx, el) || *cnt >= max_n) return;
    char *tag = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, el, "tagName"));
    if (tag && strcmp(tag, "TEMPLATE") == 0) { free(tag); return; }
    bool is_btn = (tag && strcmp(tag, "BUTTON") == 0);
    free(tag);
    if (is_btn && !jsgl_to_bool(ctx, jsgl_get_prop(ctx, el, "disabled"))) {
        out[(*cnt)++] = el;
        return;
    }
    JSValueRef ch_v = jsgl_get_prop(ctx, el, "children");
    if (!ch_v || !JSValueIsObject(ctx, ch_v)) return;
    JSObjectRef ch = (JSObjectRef)ch_v;
    uint32_t n = jsgl_to_u32(ctx, jsgl_get_prop(ctx, ch, "length"));
    for (uint32_t i = 0; i < n && *cnt < max_n; i++) {
        JSValueRef child = JSObjectGetPropertyAtIndex(ctx, ch, i, NULL);
        if (child && JSValueIsObject(ctx, child)) collect_buttons_rec(ctx, (JSObjectRef)child, out, cnt, max_n, depth + 1);
    }
}

static void collect_buttons(JSContextRef ctx, JSObjectRef el, JSObjectRef *out, int *cnt, int max_n) {
    collect_buttons_rec(ctx, el, out, cnt, max_n, 0);
}

static void button_label(JSContextRef ctx, JSObjectRef btn, char *out, size_t cap) {
    collect_text(ctx, btn, out, cap);
    if (out[0]) return;
    /* Fallback to aria-label, data-do, or title attribute for icon-only buttons */
    JSValueRef get_a = jsgl_get_prop(ctx, btn, "getAttribute");
    if (get_a && JSValueIsObject(ctx, get_a)) {
        const char *attrs[3] = { "aria-label", "data-do", "title" };
        for (int i = 0; i < 3; i++) {
            JSValueRef a1[1] = { jsgl_str(ctx, attrs[i]) };
            JSValueRef av = JSObjectCallAsFunction(ctx, (JSObjectRef)get_a, btn, 1, a1, NULL);
            if (!av || JSValueIsNull(ctx, av) || JSValueIsUndefined(ctx, av)) continue;
            char *dd = jsgl_val_to_cstr(ctx, av);
            if (dd && dd[0]) {
                snprintf(out, cap, "%s", dd);
                if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 32);
                free(dd);
                return;
            }
            free(dd);
        }
    }
    snprintf(out, cap, "Act");
}

/* ---- Rasterize top #hud bar & centered .screen/.dialog card ---- */

typedef struct {
    double bg_r, bg_g, bg_b;
    double fg_r, fg_g, fg_b;
    double ac_r, ac_g, ac_b;
    int cw, ch;
    float ox, oy;
    double cur_y;
} HudModalCtx;

static void paint_modal_children(JSContextRef ctx, cairo_t *cr, JSObjectRef container, HudModalCtx *m, int depth) {
    if (!container || depth > 8 || m->cur_y >= m->ch - 24.0) return;
    JSValueRef ich_v = jsgl_get_prop(ctx, container, "children");
    uint32_t icnt = (ich_v && JSValueIsObject(ctx, ich_v)) ? jsgl_to_u32(ctx, jsgl_get_prop(ctx, (JSObjectRef)ich_v, "length")) : 0;
    for (uint32_t i = 0; i < icnt && m->cur_y < m->ch - 24.0; i++) {
        JSValueRef iv = JSObjectGetPropertyAtIndex(ctx, (JSObjectRef)ich_v, i, NULL);
        if (!iv || !JSValueIsObject(ctx, iv)) continue;
        JSObjectRef child = (JSObjectRef)iv;
        if (el_is_hidden(ctx, child)) continue;
        char *tag = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, child, "tagName"));
        if (!tag) continue;

        if (strcmp(tag, "SECTION") == 0 || strcmp(tag, "HEADER") == 0 || strcmp(tag, "MAIN") == 0 ||
            strcmp(tag, "FOOTER") == 0 || strcmp(tag, "ARTICLE") == 0 || strcmp(tag, "NAV") == 0) {
            paint_modal_children(ctx, cr, child, m, depth + 1);
        } else if (strcmp(tag, "H1") == 0 || strcmp(tag, "H2") == 0) {
            char txt[160];
            collect_text(ctx, child, txt, sizeof(txt));
            if (!txt[0]) {
                JSValueRef ga = jsgl_get_prop(ctx, child, "getAttribute");
                if (ga && JSValueIsObject(ctx, ga)) {
                    JSValueRef a[1] = { jsgl_str(ctx, "aria-label") };
                    JSValueRef av = JSObjectCallAsFunction(ctx, (JSObjectRef)ga, child, 1, a, NULL);
                    if (av && !JSValueIsNull(ctx, av) && !JSValueIsUndefined(ctx, av)) {
                        char *al = jsgl_val_to_cstr(ctx, av);
                        if (al) { snprintf(txt, sizeof(txt), "%s", al); free(al); }
                    }
                }
            }
            if (txt[0]) {
                const char *font = (strcmp(tag, "H1") == 0) ? "Sans Bold 26" : "Sans Bold 18";
                int th = draw_pango_text(cr, txt, font, 28.0, m->cur_y, m->cw - 56.0, PANGO_ALIGN_CENTER,
                                         m->ac_r, m->ac_g, m->ac_b, 1.0, NULL);
                m->cur_y += th + 14.0;
            }
        } else if (strcmp(tag, "P") == 0) {
            char txt[256];
            collect_text(ctx, child, txt, sizeof(txt));
            if (txt[0]) {
                bool dim = el_has_class(ctx, child, "dim");
                bool key = el_has_class(ctx, child, "key");
                int th = draw_pango_text(cr, txt, key ? "Sans Bold 12" : "Sans 12",
                                         32.0, m->cur_y, m->cw - 64.0, PANGO_ALIGN_CENTER,
                                         key ? m->ac_r : m->fg_r, key ? m->ac_g : m->fg_g, key ? m->ac_b : m->fg_b,
                                         dim ? 0.68 : 0.94, NULL);
                m->cur_y += th + 10.0;
            }
        } else if (strcmp(tag, "BUTTON") == 0) {
            if (!jsgl_to_bool(ctx, jsgl_get_prop(ctx, child, "disabled"))) {
                char lbl[64];
                button_label(ctx, child, lbl, sizeof(lbl));
                double bw = fmin((double)(m->cw - 96), 280.0);
                double bh = 34.0;
                double bx = ((double)m->cw - bw) * 0.5;
                bool on = el_has_class(ctx, child, "play") || el_has_class(ctx, child, "on") || el_has_class(ctx, child, "lit");
                int my_hit = g_hud.hit_count;
                bool hov = (my_hit == g_hud.hover_idx);
                hud_round_rect(cr, bx, m->cur_y, bw, bh, 7.0);
                if (on) cairo_set_source_rgba(cr, m->ac_r, m->ac_g, m->ac_b, hov ? 1.0 : 0.88);
                else cairo_set_source_rgba(cr, m->fg_r, m->fg_g, m->fg_b, hov ? 0.25 : 0.13);
                cairo_fill(cr);
                draw_pango_text_ex(cr, lbl, "Sans Bold 11", bx + 8.0, m->cur_y + 8.0, bw - 16.0, PANGO_ALIGN_CENTER,
                                   true, on ? m->bg_r : m->fg_r, on ? m->bg_g : m->fg_g, on ? m->bg_b : m->fg_b, 0.98, NULL);
                hud_add_hit(ctx, m->ox + (float)bx, m->oy + (float)m->cur_y, (float)bw, (float)bh, child, on);
                m->cur_y += bh + 10.0;
            }
        } else if (strcmp(tag, "TABLE") == 0) {
            JSValueRef rows_v = jsgl_get_prop(ctx, child, "children");
            uint32_t rn = (rows_v && JSValueIsObject(ctx, rows_v)) ? jsgl_to_u32(ctx, jsgl_get_prop(ctx, (JSObjectRef)rows_v, "length")) : 0;
            for (uint32_t r = 0; r < rn && m->cur_y < m->ch - 36.0; r++) {
                JSValueRef rv = JSObjectGetPropertyAtIndex(ctx, (JSObjectRef)rows_v, r, NULL);
                if (!rv || !JSValueIsObject(ctx, rv)) continue;
                char row_txt[160];
                collect_text(ctx, (JSObjectRef)rv, row_txt, sizeof(row_txt));
                if (row_txt[0]) {
                    int th = draw_pango_text(cr, row_txt, "Monospace 10", 36.0, m->cur_y, m->cw - 72.0, PANGO_ALIGN_LEFT,
                                             m->fg_r, m->fg_g, m->fg_b, 0.88, NULL);
                    m->cur_y += th + 5.0;
                }
            }
            m->cur_y += 8.0;
        } else if (strcmp(tag, "DIV") == 0) {
            char *cid = jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, child, "id"));
            bool is_logo = (cid && strcmp(cid, "logo") == 0);
            free(cid);
            if (is_logo) {
                JSValueRef doc_v = jsgl_get_prop(ctx, JSContextGetGlobalObject(ctx), "document");
                char *dt = (doc_v && JSValueIsObject(ctx, doc_v)) ? jsgl_val_to_cstr(ctx, jsgl_get_prop(ctx, (JSObjectRef)doc_v, "title")) : strdup("");
                if (dt && dt[0]) {
                    int th = draw_pango_text(cr, dt, "Sans Bold 26", 28.0, m->cur_y, m->cw - 56.0, PANGO_ALIGN_CENTER,
                                             m->ac_r, m->ac_g, m->ac_b, 0.98, NULL);
                    m->cur_y += th + 12.0;
                }
                free(dt);
            } else {
                JSObjectRef row_btns[16];
                int rbc = 0;
                collect_buttons(ctx, child, row_btns, &rbc, 16);
                if (rbc > 0) {
                    char non_btn[160];
                    size_t nbl = 0;
                    non_btn[0] = '\0';
                    collect_text_rec(ctx, child, true, false, 0, non_btn, sizeof(non_btn), &nbl);
                    if (non_btn[0]) {
                        int th = draw_pango_text(cr, non_btn, "Sans 11", 32.0, m->cur_y, m->cw - 64.0, PANGO_ALIGN_CENTER,
                                                 m->fg_r, m->fg_g, m->fg_b, 0.88, NULL);
                        m->cur_y += th + 6.0;
                    }
                    int cols = rbc > 5 ? 5 : rbc;
                    double gap = 8.0;
                    double total_w = m->cw - 64.0;
                    double bw = (total_w - gap * (cols - 1)) / cols;
                    double bh = 32.0;
                    for (int b = 0; b < rbc; b++) {
                        int col = b % cols;
                        if (col == 0 && b > 0) m->cur_y += bh + 8.0;
                        char lbl[64];
                        button_label(ctx, row_btns[b], lbl, sizeof(lbl));
                        double bx = 32.0 + col * (bw + gap);
                        bool on = el_has_class(ctx, row_btns[b], "on") || el_has_class(ctx, row_btns[b], "lit") || el_has_class(ctx, row_btns[b], "sel");
                        int my_hit = g_hud.hit_count;
                        bool hov = (my_hit == g_hud.hover_idx);
                        hud_round_rect(cr, bx, m->cur_y, bw, bh, 7.0);
                        if (on) cairo_set_source_rgba(cr, m->ac_r, m->ac_g, m->ac_b, hov ? 1.0 : 0.88);
                        else cairo_set_source_rgba(cr, m->fg_r, m->fg_g, m->fg_b, hov ? 0.25 : 0.13);
                        cairo_fill(cr);
                        draw_pango_text_ex(cr, lbl, "Sans Bold 10", bx + 6.0, m->cur_y + 8.0, bw - 12.0, PANGO_ALIGN_CENTER,
                                           true, on ? m->bg_r : m->fg_r, on ? m->bg_g : m->fg_g, on ? m->bg_b : m->fg_b, 0.98, NULL);
                        hud_add_hit(ctx, m->ox + (float)bx, m->oy + (float)m->cur_y, (float)bw, (float)bh, row_btns[b], on);
                    }
                    m->cur_y += bh + 12.0;
                } else {
                    char txt[200];
                    collect_text(ctx, child, txt, sizeof(txt));
                    if (txt[0]) {
                        int th = draw_pango_text(cr, txt, "Sans 12", 32.0, m->cur_y, m->cw - 64.0, PANGO_ALIGN_CENTER,
                                                 m->fg_r, m->fg_g, m->fg_b, 0.85, NULL);
                        m->cur_y += th + 10.0;
                    }
                }
            }
        }
        free(tag);
    }
}

static void hud_rebuild(JSContextRef ctx, const OmTheme *theme, int win_w, int win_h) {
    hud_clear_hits(ctx);
    g_hud.has_bar = false;
    g_hud.has_card = false;
    g_hud.has_scrim = false;
    g_hud.is_dialog = false;

    double bg_r, bg_g, bg_b, fg_r, fg_g, fg_b, ac_r, ac_g, ac_b;
    hex_to_rgb(theme_tok(theme, "background", "#0f141e"), &bg_r, &bg_g, &bg_b);
    hex_to_rgb(theme_tok(theme, "foreground", "#e6ecf5"), &fg_r, &fg_g, &fg_b);
    hex_to_rgb(theme_tok(theme, "accent", "#7aa2f7"), &ac_r, &ac_g, &ac_b);

    /* 1. Top #hud bar + optional #banner */
    JSObjectRef hud_el = find_by_id(ctx, "hud");
    JSObjectRef banner_el = find_by_id(ctx, "banner");
    if (hud_el && !el_is_hidden(ctx, hud_el)) {
        int bw = win_w > 1280 ? 1280 : win_w;
        int bh = 54;
        cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, bw, bh);
        cairo_t *cr = cairo_create(surf);

        /* Subtle translucent bar pill */
        cairo_set_source_rgba(cr, bg_r, bg_g, bg_b, 0.72);
        cairo_rectangle(cr, 0, 0, bw, bh - 8);
        cairo_fill(cr);
        cairo_set_source_rgba(cr, ac_r, ac_g, ac_b, 0.25);
        cairo_rectangle(cr, 0, bh - 9, bw, 1);
        cairo_fill(cr);

        /* Partition HUD buttons into left vs right groups by ancestor .side style attribute */
        JSObjectRef btns[16], lbtns[16], rbtns[16];
        double lpw[16], rpw[16];
        char llbl[16][64], rlbl[16][64];
        int bcnt = 0, lcnt = 0, rcnt = 0;
        collect_buttons(ctx, hud_el, btns, &bcnt, 16);

        double scale_x = (double)win_w / (double)bw;
        for (int i = 0; i < bcnt; i++) {
            bool is_right = false;
            JSObjectRef cur = btns[i];
            for (int d = 0; d < 5 && cur; d++) {
                JSValueRef ga = jsgl_get_prop(ctx, cur, "getAttribute");
                if (ga && JSValueIsObject(ctx, ga)) {
                    JSValueRef a1[1] = { jsgl_str(ctx, "style") };
                    char *sa = jsgl_val_to_cstr(ctx, JSObjectCallAsFunction(ctx, (JSObjectRef)ga, cur, 1, a1, NULL));
                    if (sa && strstr(sa, "right:") != NULL) { is_right = true; free(sa); break; }
                    free(sa);
                }
                JSValueRef pv = jsgl_get_prop(ctx, cur, "parentElement");
                cur = (pv && JSValueIsObject(ctx, pv)) ? (JSObjectRef)pv : NULL;
            }
            char lbl[64];
            button_label(ctx, btns[i], lbl, sizeof(lbl));
            PangoLayout *ml = pango_cairo_create_layout(cr);
            PangoFontDescription *md = pango_font_description_from_string("Sans Bold 11");
            pango_layout_set_font_description(ml, md);
            pango_layout_set_text(ml, lbl, -1);
            PangoRectangle lr;
            pango_layout_get_pixel_extents(ml, NULL, &lr);
            double pw = lr.width + 20.0;
            pango_font_description_free(md);
            g_object_unref(ml);

            if (is_right) {
                rbtns[rcnt] = btns[i];
                rpw[rcnt] = pw;
                snprintf(rlbl[rcnt], sizeof(rlbl[rcnt]), "%s", lbl);
                rcnt++;
            } else {
                lbtns[lcnt] = btns[i];
                lpw[lcnt] = pw;
                snprintf(llbl[lcnt], sizeof(llbl[lcnt]), "%s", lbl);
                lcnt++;
            }
        }

        double lx = 14.0;
        for (int i = 0; i < lcnt; i++) {
            bool lit = el_has_class(ctx, lbtns[i], "lit") || el_has_class(ctx, lbtns[i], "on");
            double pw = lpw[i], ph = 28.0, py = 9.0, px = lx;
            lx += pw + 6.0;
            int my_hit = g_hud.hit_count;
            bool hov = (my_hit == g_hud.hover_idx);
            hud_round_rect(cr, px, py, pw, ph, 6.0);
            if (lit) cairo_set_source_rgba(cr, ac_r, ac_g, ac_b, hov ? 0.95 : 0.80);
            else cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, hov ? 0.24 : 0.12);
            cairo_fill(cr);
            draw_pango_text(cr, llbl[i], "Sans Bold 11", px + pw * 0.5, py + 6.0, 0, PANGO_ALIGN_CENTER,
                            lit ? bg_r : fg_r, lit ? bg_g : fg_g, lit ? bg_b : fg_b, 0.96, NULL);
            hud_add_hit(ctx, (float)(px * scale_x), (float)py + g_hud.bar_y, (float)(pw * scale_x), (float)ph, lbtns[i], lit);
        }

        double rtotal = 0.0;
        for (int i = 0; i < rcnt; i++) rtotal += rpw[i] + (i > 0 ? 6.0 : 0.0);
        double rx = bw - 14.0 - rtotal;
        for (int i = 0; i < rcnt; i++) {
            bool lit = el_has_class(ctx, rbtns[i], "lit") || el_has_class(ctx, rbtns[i], "on");
            double pw = rpw[i], ph = 28.0, py = 9.0, px = rx;
            rx += pw + 6.0;
            int my_hit = g_hud.hit_count;
            bool hov = (my_hit == g_hud.hover_idx);
            hud_round_rect(cr, px, py, pw, ph, 6.0);
            if (lit) cairo_set_source_rgba(cr, ac_r, ac_g, ac_b, hov ? 0.95 : 0.80);
            else cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, hov ? 0.24 : 0.12);
            cairo_fill(cr);
            draw_pango_text(cr, rlbl[i], "Sans Bold 11", px + pw * 0.5, py + 6.0, 0, PANGO_ALIGN_CENTER,
                            lit ? bg_r : fg_r, lit ? bg_g : fg_g, lit ? bg_b : fg_b, 0.96, NULL);
            hud_add_hit(ctx, (float)(px * scale_x), (float)py + g_hud.bar_y, (float)(pw * scale_x), (float)ph, rbtns[i], lit);
        }

        /* Center HUD summary text (score / wave / time / status / best, excluding buttons & hidden toasts) */
        char summary[256];
        collect_hud_summary(ctx, hud_el, summary, sizeof(summary));
        if (banner_el && !el_is_hidden(ctx, banner_el) && el_has_class(ctx, banner_el, "show")) {
            char bt[96];
            collect_text(ctx, banner_el, bt, sizeof(bt));
            if (bt[0]) {
                size_t sl = strlen(summary);
                snprintf(summary + sl, sizeof(summary) - sl, "   ·   %s", bt);
            }
        }
        if (summary[0]) {
            draw_pango_text_ex(cr, summary, "Monospace Bold 12", bw * 0.5 - 240.0, 13.0, 480.0, PANGO_ALIGN_CENTER,
                               true, fg_r, fg_g, fg_b, 0.95, NULL);
        }

        cairo_destroy(cr);
        upload_cairo_surface_to_tex(surf, &g_hud.bar_tex, &g_hud.bar_w, &g_hud.bar_h);
        cairo_surface_destroy(surf);
        g_hud.has_bar = true;
    }

    /* 2. Active modal (.dialog.show has higher z-order than .screen.show) */
    JSObjectRef modal = find_visible_overlay(ctx, "dialog");
    bool is_dialog = (modal != NULL);
    if (!modal) modal = find_visible_overlay(ctx, "screen");
    if (modal) {
        g_hud.has_scrim = true;
        g_hud.is_dialog = is_dialog;
        g_hud.scrim_rgba[0] = (float)(is_dialog ? 0.0 : bg_r);
        g_hud.scrim_rgba[1] = (float)(is_dialog ? 0.0 : bg_g);
        g_hud.scrim_rgba[2] = (float)(is_dialog ? 0.0 : bg_b);
        g_hud.scrim_rgba[3] = is_dialog ? 0.56f : 0.50f;

        int cw = win_w < 740 ? (win_w - 40) : 680;
        if (cw < 320) cw = 320;
        int ch = win_h < 540 ? (win_h - 80) : 440;
        if (ch < 220) ch = 220;

        cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cw, ch);
        cairo_t *cr = cairo_create(surf);

        /* Card panel with subtle accent border */
        hud_round_rect(cr, 2, 2, cw - 4, ch - 4, 14.0);
        cairo_set_source_rgba(cr, bg_r, bg_g, bg_b, 0.90);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, ac_r, ac_g, ac_b, 0.55);
        cairo_set_line_width(cr, 1.5);
        cairo_stroke(cr);

        float ox = (float)(win_w - cw) * 0.5f;
        float oy = (float)(win_h - ch) * 0.5f;
        g_hud.card_x = ox;
        g_hud.card_y = oy;

        /* Walk inner wrapper children (div -> h1/h2, p, table, .choice, .buttons) */
        JSObjectRef inner = modal;
        JSValueRef mch = jsgl_get_prop(ctx, modal, "children");
        if (mch && JSValueIsObject(ctx, mch) && jsgl_to_u32(ctx, jsgl_get_prop(ctx, (JSObjectRef)mch, "length")) == 1) {
            JSValueRef first = JSObjectGetPropertyAtIndex(ctx, (JSObjectRef)mch, 0, NULL);
            if (first && JSValueIsObject(ctx, first)) inner = (JSObjectRef)first;
        }

        HudModalCtx mctx = {
            .bg_r = bg_r, .bg_g = bg_g, .bg_b = bg_b,
            .fg_r = fg_r, .fg_g = fg_g, .fg_b = fg_b,
            .ac_r = ac_r, .ac_g = ac_g, .ac_b = ac_b,
            .cw = cw, .ch = ch, .ox = ox, .oy = oy, .cur_y = 28.0
        };
        paint_modal_children(ctx, cr, inner, &mctx, 0);

        cairo_destroy(cr);
        upload_cairo_surface_to_tex(surf, &g_hud.card_tex, &g_hud.card_w, &g_hud.card_h);
        cairo_surface_destroy(surf);
        g_hud.has_card = true;
    }
}

/* ---- Minimal GLES3 2D Quad Shader (Preserves Three.js GL State) ---- */

static bool hud_ensure_gl(void) {
    if (g_hud.prog) return true;
    const char *vs_src =
        "#version 300 es\n"
        "layout(location=0) in vec2 aPos;\n"
        "layout(location=1) in vec2 aUv;\n"
        "out vec2 vUv;\n"
        "void main(){ vUv = aUv; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
    const char *fs_src =
        "#version 300 es\n"
        "precision mediump float;\n"
        "in vec2 vUv;\n"
        "uniform sampler2D uTex;\n"
        "uniform int uSolid;\n"
        "uniform vec4 uColor;\n"
        "out vec4 oCol;\n"
        "void main(){ oCol = (uSolid != 0) ? vec4(uColor.rgb * uColor.a, uColor.a) : texture(uTex, vUv); }\n";

    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &vs_src, NULL);
    glCompileShader(vs);
    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &fs_src, NULL);
    glCompileShader(fs);
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(p); return false; }
    g_hud.prog = p;
    g_hud.u_solid = glGetUniformLocation(p, "uSolid");
    g_hud.u_color = glGetUniformLocation(p, "uColor");
    g_hud.u_tex = glGetUniformLocation(p, "uTex");
    glGenVertexArrays(1, &g_hud.vao);
    glGenBuffers(1, &g_hud.vbo);
    glBindVertexArray(g_hud.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_hud.vbo);
    glBufferData(GL_ARRAY_BUFFER, 6 * 4 * sizeof(float), NULL, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)(2 * sizeof(float)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

static void hud_draw_quad(float x, float y, float w, float h, float win_w, float win_h,
                          GLuint tex, bool solid, const float rgba[4]) {
    float x0 = (x / win_w) * 2.0f - 1.0f;
    float x1 = ((x + w) / win_w) * 2.0f - 1.0f;
    float y0 = 1.0f - (y / win_h) * 2.0f;
    float y1 = 1.0f - ((y + h) / win_h) * 2.0f;
    float verts[24] = {
        x0, y0, 0.0f, 0.0f,
        x1, y0, 1.0f, 0.0f,
        x0, y1, 0.0f, 1.0f,
        x1, y0, 1.0f, 0.0f,
        x1, y1, 1.0f, 1.0f,
        x0, y1, 0.0f, 1.0f,
    };
    glUniform1i(g_hud.u_solid, solid ? 1 : 0);
    if (solid) {
        glUniform4fv(g_hud.u_color, 1, rgba);
    } else {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
        glUniform1i(g_hud.u_tex, 0);
    }
    glBindBuffer(GL_ARRAY_BUFFER, g_hud.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(verts), verts);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void jsgl_hud_composite(JSContextRef ctx, const void *theme_ptr, int buf_w, int buf_h, int logical_w, int logical_h, int top_inset) {
    const OmTheme *theme = (const OmTheme *)theme_ptr;
    if (!ctx || buf_w <= 0 || buf_h <= 0 || logical_w <= 0 || logical_h <= 0) return;

    double now_sec = jsgl_now_ms() * 0.001;
    bool draw_fps = om_fps_hud_poll(&g_hud.fps_hud, now_sec, false);

    g_hud.frame_tick++;
    bool do_check = g_hud.force_check || g_hud.last_hash == 0 ||
                    logical_w != g_hud.last_w || logical_h != g_hud.last_h ||
                    top_inset != g_hud.last_inset || (g_hud.frame_tick & 3u) == 0;
    bool need_rebuild = false;
    uint64_t h = g_hud.last_hash;

    if (do_check) {
        g_hud.force_check = false;
        /* Quick detection: zero cost on wallpapers with no #hud / .screen / .dialog */
        JSObjectRef hud_el = find_by_id(ctx, "hud");
        JSObjectRef dlg = find_visible_overlay(ctx, "dialog");
        JSObjectRef scr = find_visible_overlay(ctx, "screen");
        if (!hud_el && !dlg && !scr) {
            g_hud.has_hud_dom = false;
        } else {
            g_hud.has_hud_dom = true;
            h = 14695981039346656037ULL;
            if (hud_el) hash_dom_rec(ctx, hud_el, &h, 0);
            if (dlg) hash_dom_rec(ctx, dlg, &h, 0);
            if (scr) hash_dom_rec(ctx, scr, &h, 0);
            JSObjectRef ban = find_by_id(ctx, "banner");
            if (ban) hash_dom_rec(ctx, ban, &h, 0);
            h ^= (uint64_t)(uint32_t)(g_hud.hover_idx + 17) * 1099511628211ULL;
            h ^= (uint64_t)(uint32_t)(top_inset + 3) * 1099511628211ULL;
            if (h != g_hud.last_hash || logical_w != g_hud.last_w || logical_h != g_hud.last_h || top_inset != g_hud.last_inset) {
                need_rebuild = true;
            }
        }
    }

    bool draw_overlay = g_hud.has_hud_dom && (need_rebuild || g_hud.has_scrim || g_hud.has_bar || g_hud.has_card);
    if (!draw_overlay && !draw_fps) return;

    /* Save Three.js GL bindings before any texture upload or HUD draw */
    GLint prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_fbo = 0, prev_active = 0, prev_tex0 = 0, prev_unpack = 4;
    GLint prev_vp[4] = {0};
    GLboolean prev_blend = glIsEnabled(GL_BLEND);
    GLboolean prev_depth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prev_cull = glIsEnabled(GL_CULL_FACE);
    GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean prev_stencil = glIsEnabled(GL_STENCIL_TEST);
    GLboolean prev_cmask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
    GLint prev_src_rgb = 0, prev_dst_rgb = 0, prev_src_a = 0, prev_dst_a = 0;
    GLint prev_eq_rgb = GL_FUNC_ADD, prev_eq_a = GL_FUNC_ADD;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex0);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_eq_rgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prev_eq_a);
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_cmask);

    if (need_rebuild) {
        g_hud.last_hash = h;
        g_hud.last_w = logical_w;
        g_hud.last_h = logical_h;
        g_hud.last_inset = top_inset;
        g_hud.bar_y = (float)top_inset;
        hud_rebuild(ctx, theme, logical_w, logical_h);
    }

    if ((g_hud.has_scrim || g_hud.has_bar || g_hud.has_card) && hud_ensure_gl()) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glViewport(0, 0, buf_w, buf_h);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(g_hud.prog);
        glBindVertexArray(g_hud.vao);

        if (g_hud.has_scrim) {
            hud_draw_quad(0, 0, (float)logical_w, (float)logical_h, (float)logical_w, (float)logical_h, 0, true, g_hud.scrim_rgba);
        }
        if (g_hud.has_bar && g_hud.bar_tex) {
            hud_draw_quad(0, g_hud.bar_y, (float)logical_w, (float)g_hud.bar_h, (float)logical_w, (float)logical_h, g_hud.bar_tex, false, NULL);
        }
        if (g_hud.has_card && g_hud.card_tex) {
            hud_draw_quad(g_hud.card_x, g_hud.card_y, (float)g_hud.card_w, (float)g_hud.card_h,
                          (float)logical_w, (float)logical_h, g_hud.card_tex, false, NULL);
        }
    }

    if (draw_fps) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glViewport(0, 0, buf_w, buf_h);
        glBindVertexArray(0);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        om_fps_hud_draw(&g_hud.fps_hud, now_sec, buf_w, buf_h, logical_w, false);
    }

    /* Restore Three.js GL state identically */
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prev_fbo);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glColorMask(prev_cmask[0], prev_cmask[1], prev_cmask[2], prev_cmask[3]);
    glUseProgram((GLuint)prev_prog);
    glBindVertexArray((GLuint)prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex0);
    glActiveTexture((GLenum)prev_active);
    glBlendEquationSeparate((GLenum)prev_eq_rgb, (GLenum)prev_eq_a);
    glBlendFuncSeparate((GLenum)prev_src_rgb, (GLenum)prev_dst_rgb, (GLenum)prev_src_a, (GLenum)prev_dst_a);
    if (prev_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (prev_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prev_stencil) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
    if (prev_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
}

bool jsgl_hud_on_pointer_motion(double x, double y) {
    if (!g_hud.has_hud_dom) return false;
    int hit = -1;
    for (int i = g_hud.hit_count - 1; i >= 0; i--) {
        HudHitBox *b = &g_hud.hits[i];
        if (x >= b->x && x <= b->x + b->w && y >= b->y && y <= b->y + b->h) { hit = i; break; }
    }
    if (hit != g_hud.hover_idx) {
        g_hud.hover_idx = hit;
        g_hud.force_check = true;
    }
    return hit >= 0;
}

bool jsgl_hud_on_pointer_click(JSContextRef ctx, double x, double y) {
    if (!g_hud.has_hud_dom || !ctx) return false;
    g_hud.force_check = true;
    for (int i = g_hud.hit_count - 1; i >= 0; i--) {
        HudHitBox *b = &g_hud.hits[i];
        if (x >= b->x && x <= b->x + b->w && y >= b->y && y <= b->y + b->h) {
            JSObjectRef global = JSContextGetGlobalObject(ctx);
            JSValueRef fn = jsgl_get_prop(ctx, global, "__jsgl_dispatch_click");
            if (fn && JSValueIsObject(ctx, fn)) {
                JSValueRef args[3] = { b->elem, JSValueMakeNumber(ctx, x), JSValueMakeNumber(ctx, y) };
                JSValueRef exc = NULL;
                JSObjectCallAsFunction(ctx, (JSObjectRef)fn, NULL, 3, args, &exc);
                if (exc) jsgl_log_exception(ctx, exc, "hud-click");
            }
            return true; /* Consumed by HUD button; do not leak to 3D canvas */
        }
    }
    /* Only true modal .dialog blocks clicks to 3D canvas; .screen has pointer-events:none so click-to-start works */
    return g_hud.is_dialog;
}

void jsgl_hud_invalidate(void) {
    g_hud.last_hash = 0;
}

void jsgl_hud_destroy(JSContextRef ctx) {
    hud_clear_hits(ctx);
    om_fps_hud_cleanup(&g_hud.fps_hud);
    if (g_hud.bar_tex) glDeleteTextures(1, &g_hud.bar_tex);
    if (g_hud.card_tex) glDeleteTextures(1, &g_hud.card_tex);
    if (g_hud.vbo) glDeleteBuffers(1, &g_hud.vbo);
    if (g_hud.vao) glDeleteVertexArrays(1, &g_hud.vao);
    if (g_hud.prog) glDeleteProgram(g_hud.prog);
    memset(&g_hud, 0, sizeof(g_hud));
    g_hud.hover_idx = -1;
}
