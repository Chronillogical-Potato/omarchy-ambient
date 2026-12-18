#ifndef OMARCHY_AMBIENT_SVG_LAYERS_H
#define OMARCHY_AMBIENT_SVG_LAYERS_H

#include "theme.h"
#include "layer_cache.h"

#include <cairo.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <librsvg/rsvg.h>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define OM_MAX_AUTO_LAYERS 12
#define OM_AUTO_BUCKET_COUNT 8
#define OM_MAX_LAYERS 32
#define OM_MAX_SVG_BYTES (32u * 1024u * 1024u)
#define OM_MEMFD_MAGIC 0x4F4D5356u // "OMSV"
#define OM_MEMFD_VERSION 2u

// OmMemfdLayer.flags
#define OM_LAYER_FLAG_OPAQUE 1u // every texel of the layer has alpha 255
// OmMemfdLayer.occ_mask: one bit per cell of the OM_OCC_GRID x OM_OCC_GRID
// grid the renderer draws a layer with, bit (row * OM_OCC_GRID + column), row
// 0 at the top. A clear bit is a cell no texel of the layer can show in.
// OmMemfdLayer.opq_mask: the same grid, a set bit for a cell every texel of
// which is opaque. Such a cell is drawn without blending.
#define OM_OCC_GRID 8
#define OM_OCC_FULL UINT64_MAX

enum {
    OM_ANCHOR_BOTTOM = 0,
    OM_ANCHOR_TOP    = 1,
    OM_ANCHOR_LEFT   = 2,
    OM_ANCHOR_RIGHT  = 3,
    OM_ANCHOR_CENTER = 4
};

enum {
    OM_SHADER_NONE         = 0,
    OM_SHADER_WATER_RIPPLE = 1
};

enum {
    OM_BLEND_NORMAL = 0,
    OM_BLEND_ADD    = 1
};

typedef struct {
    char id[128];
    float depth;
    bool has_depth;
    bool has_any_data;
    float scroll_x;
    float scroll_y;
    float sway_amp;
    float sway_hz;
    float sway_phase;
    int anchor;
    float spin;
    float pulse_amp;
    float pulse_hz;
    int pulse_band; // 0 = none, 1 = bass, 2 = treble (accepted cleanly in v1)
    int shader;
    int blend;
    bool pin_zero;
    int cost; // a guess of librsvg's time for the layer (om_layer_cost)
} OmLayerSpec;

typedef struct {
    uint32_t magic;
    uint32_t version;
    float bg_r;
    float bg_g;
    float bg_b;
    uint32_t is_light;
    uint32_t canvas_w;
    uint32_t canvas_h;
    float overscan;
    uint32_t num_layers;
    uint32_t has_anim;
    uint32_t has_parallax;
} OmMemfdHeader;

typedef struct {
    float rect_x;
    float rect_y;
    float rect_w;
    float rect_h;
    uint32_t tex_w;
    uint32_t tex_h;
    float depth;
    float scroll_x;
    float scroll_y;
    float sway_amp;
    float sway_hz;
    float sway_phase;
    int32_t anchor;
    float spin;
    float pulse_amp;
    float pulse_hz;
    int32_t shader;
    int32_t blend;
    uint32_t data_bytes;
    uint32_t flags;
    uint64_t occ_mask;
    uint64_t opq_mask;
} OmMemfdLayer;

// What --check says of a rasterized layer.
typedef struct {
    char id[128];
    uint32_t tex_w, tex_h;
    float rect_x, rect_y, rect_w, rect_h;
    uint32_t flags;
    uint64_t occ_mask;
    uint64_t opq_mask;
} OmLayerStat;

static inline bool om_write_all(int fd, const void* buf, size_t len) {
    const uint8_t* p = (const uint8_t*)buf;
    while (len > 0) {
        ssize_t n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        p += (size_t)n;
        len -= (size_t)n;
    }
    return true;
}

// ------------------------------------------------------------------ Layer coverage

static inline int om_popcount64(uint64_t v) {
    int n = 0;
    while (v) {
        v &= v - 1;
        n++;
    }
    return n;
}

// The texels a grid cell can sample along one axis of `extent` texels: its
// own, and one more on each side, which GL_LINEAR blends in at the cell's
// edges.
static inline void om_occ_span(uint32_t cell, uint32_t extent, uint32_t* lo, uint32_t* hi) {
    uint64_t a = (uint64_t)cell * extent / OM_OCC_GRID;
    uint64_t b = ((uint64_t)(cell + 1) * extent + (OM_OCC_GRID - 1)) / OM_OCC_GRID;
    *lo = a > 0 ? (uint32_t)a - 1 : 0;
    *hi = b + 1 < extent ? (uint32_t)b + 1 : extent;
}

// Is every texel of a tex_w x tex_h block of premultiplied ARGB32 opaque?
static inline bool om_pixels_opaque(const uint8_t* pixels, size_t stride, uint32_t tex_w, uint32_t tex_h) {
    if (tex_w == 0 || tex_h == 0) return false;
    for (uint32_t y = 0; y < tex_h; y++) {
        const uint32_t* row = (const uint32_t*)(pixels + (size_t)y * stride);
        uint32_t all = 0xff000000u;
        for (uint32_t x = 0; x < tex_w; x++) all &= row[x];
        if (all != 0xff000000u) return false;
    }
    return true;
}

// Which cells of the grid hold a texel that shows (alpha above zero), and
// which hold opaque texels only, from the same block. A cell is read with
// the texel around it that GL_LINEAR reaches.
static inline void om_pixels_cells(const uint8_t* pixels, size_t stride, uint32_t tex_w, uint32_t tex_h,
                                   uint64_t* out_occ, uint64_t* out_opq) {
    uint64_t occ = 0, opq = 0;
    for (uint32_t cy = 0; cy < OM_OCC_GRID && tex_w > 0 && tex_h > 0; cy++) {
        uint32_t y0, y1;
        om_occ_span(cy, tex_h, &y0, &y1);
        for (uint32_t cx = 0; cx < OM_OCC_GRID; cx++) {
            uint32_t x0, x1;
            om_occ_span(cx, tex_w, &x0, &x1);
            uint32_t any = 0, all = 0xff000000u;
            for (uint32_t y = y0; y < y1; y++) {
                const uint32_t* row = (const uint32_t*)(pixels + (size_t)y * stride);
                for (uint32_t x = x0; x < x1; x++) {
                    any |= row[x];
                    all &= row[x];
                }
                // Something shows and something is not opaque: both are known.
                if ((any & 0xff000000u) && all != 0xff000000u) break;
            }
            uint64_t bit = 1ull << (cy * OM_OCC_GRID + cx);
            if (any & 0xff000000u) occ |= bit;
            if (all == 0xff000000u) opq |= bit;
        }
    }
    *out_occ = occ;
    *out_opq = opq;
}

static inline uint64_t om_pixels_occupancy(const uint8_t* pixels, size_t stride, uint32_t tex_w, uint32_t tex_h) {
    uint64_t occ, opq;
    om_pixels_cells(pixels, stride, tex_w, tex_h, &occ, &opq);
    return occ;
}

// The cells a layer can show in once it moves its texels about: the ripple
// shader reads up to a cell sideways, and a scrolling layer wraps along its
// axis, so every cell of a row (or column) shows what any of them holds.
static inline uint64_t om_occ_finalize(uint64_t mask, float scroll_x, float scroll_y, int shader) {
    if (shader == OM_SHADER_WATER_RIPPLE) {
        const uint64_t not_left = 0xfefefefefefefefeull, not_right = 0x7f7f7f7f7f7f7f7full;
        uint64_t wide = mask | ((mask << 1) & not_left) | ((mask >> 1) & not_right);
        mask = wide | (wide << OM_OCC_GRID) | (wide >> OM_OCC_GRID);
    }
    if (scroll_x != 0.0f) {
        for (int cy = 0; cy < OM_OCC_GRID; cy++) {
            uint64_t row = 0xffull << (cy * OM_OCC_GRID);
            if (mask & row) mask |= row;
        }
    }
    if (scroll_y != 0.0f) {
        uint64_t cols = 0;
        for (int cy = 0; cy < OM_OCC_GRID; cy++) cols |= (mask >> (cy * OM_OCC_GRID)) & 0xffull;
        mask = cols * 0x0101010101010101ull;
    }
    return mask;
}

// The cells that stay opaque through the same: one the ripple may read a
// neighbour of needs its neighbours opaque too (the texture's own edge
// repeats its last texel), and a scrolling layer its whole row or column.
static inline uint64_t om_opq_finalize(uint64_t mask, float scroll_x, float scroll_y, int shader) {
    if (shader == OM_SHADER_WATER_RIPPLE) {
        const uint64_t left_col = 0x0101010101010101ull, right_col = 0x8080808080808080ull;
        const uint64_t top_row = 0xffull, bottom_row = 0xffull << 56;
        uint64_t narrow = mask & ((mask << 1) | left_col) & ((mask >> 1) | right_col);
        mask = narrow & ((narrow << OM_OCC_GRID) | top_row) & ((narrow >> OM_OCC_GRID) | bottom_row);
    }
    if (scroll_x != 0.0f) {
        for (int cy = 0; cy < OM_OCC_GRID; cy++) {
            uint64_t row = 0xffull << (cy * OM_OCC_GRID);
            if ((mask & row) != row) mask &= ~row;
        }
    }
    if (scroll_y != 0.0f) {
        uint64_t cols = 0xffull;
        for (int cy = 0; cy < OM_OCC_GRID; cy++) cols &= (mask >> (cy * OM_OCC_GRID)) & 0xffull;
        mask = cols * 0x0101010101010101ull;
    }
    return mask;
}

// The opaque cells worth a draw of their own: a quarter of what the layer
// shows at least. Fewer would cost more in draw calls and blend switches
// than they save in blending.
static inline uint64_t om_opq_drawn(uint64_t occ, uint64_t opq) {
    opq &= occ;
    return om_popcount64(opq) * 4 >= om_popcount64(occ) ? opq : 0;
}

// Runs of neighbouring set bits, in bit order: what the renderer draws with
// one call each. Returns how many it wrote (32 at most: 64 cells, every other
// one set).
static inline int om_occ_runs(uint64_t mask, uint8_t* starts, uint8_t* lengths) {
    int n = 0;
    int i = 0;
    while (i < 64) {
        if (!((mask >> i) & 1ull)) {
            i++;
            continue;
        }
        int start = i;
        while (i < 64 && ((mask >> i) & 1ull)) i++;
        starts[n] = (uint8_t)start;
        lengths[n] = (uint8_t)(i - start);
        n++;
    }
    return n;
}

static inline char* om_read_file_all(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || (unsigned long)sz > OM_MAX_SVG_BYTES) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char* buf = (char*)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) { free(buf); return NULL; }
    buf[sz] = '\0';
    *out_len = (size_t)sz;
    return buf;
}

static inline bool om_is_non_layer_tag(const char* name) {
    if (!name) return true;
    static const char* const skip[] = {
        "defs", "style", "title", "desc", "metadata", "namedview",
        "clipPath", "mask", "linearGradient", "radialGradient",
        "pattern", "filter", "symbol", "script", "font", "font-face",
        "animate", "animateTransform", "animateMotion", "set", "mpath",
        "view", "cursor", "color-profile", NULL
    };
    for (int i = 0; skip[i]; i++) {
        if (strcmp(name, skip[i]) == 0) return true;
    }
    return false;
}

static inline bool om_strcasestr_contains(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle) return false;
    size_t nlen = strlen(needle);
    for (const char* p = hay; *p; p++) {
        if (strncasecmp(p, needle, nlen) == 0) return true;
    }
    return false;
}

static inline bool om_style_decl_matches(const char* style, const char* prop, const char* val) {
    if (!style || !*style) return false;
    size_t plen = strlen(prop);
    size_t vlen = strlen(val);
    const char* p = style;
    while (*p) {
        while (*p && (isspace((unsigned char)*p) || *p == ';')) p++;
        if (!*p) break;
        const char* colon = strchr(p, ':');
        const char* semi = strchr(p, ';');
        if (!colon || (semi && semi < colon)) {
            if (!semi) break;
            p = semi + 1;
            continue;
        }
        const char* pend = colon;
        while (pend > p && isspace((unsigned char)pend[-1])) pend--;
        if ((size_t)(pend - p) == plen && strncasecmp(p, prop, plen) == 0) {
            const char* v = colon + 1;
            while (*v && isspace((unsigned char)*v)) v++;
            const char* vend = semi ? semi : (v + strlen(v));
            while (vend > v && isspace((unsigned char)vend[-1])) vend--;
            // Strip !important
            if (vend - v >= 10 && strncasecmp(vend - 10, "!important", 10) == 0) {
                vend -= 10;
                while (vend > v && isspace((unsigned char)vend[-1])) vend--;
            }
            if ((size_t)(vend - v) == vlen && strncasecmp(v, val, vlen) == 0) {
                return true;
            }
        }
        if (!semi) break;
        p = semi + 1;
    }
    return false;
}

static inline bool om_style_opacity_zero(const char* style) {
    if (!style || !*style) return false;
    const char* p = style;
    while (*p) {
        while (*p && (isspace((unsigned char)*p) || *p == ';')) p++;
        if (!*p) break;
        const char* colon = strchr(p, ':');
        const char* semi = strchr(p, ';');
        if (!colon || (semi && semi < colon)) {
            if (!semi) break;
            p = semi + 1;
            continue;
        }
        const char* pend = colon;
        while (pend > p && isspace((unsigned char)pend[-1])) pend--;
        if ((size_t)(pend - p) == 7 && strncasecmp(p, "opacity", 7) == 0) {
            const char* v = colon + 1;
            char* endp = NULL;
            double op = strtod(v, &endp);
            if (endp && endp != v && op <= 0.0) return true;
        }
        if (!semi) break;
        p = semi + 1;
    }
    return false;
}

static inline bool om_node_is_hidden(xmlNodePtr node) {
    if (!node || node->type != XML_ELEMENT_NODE) return true;
    xmlChar* disp = xmlGetNoNsProp(node, BAD_CAST "display");
    if (disp) {
        bool hidden = strcasecmp((const char*)disp, "none") == 0;
        xmlFree(disp);
        if (hidden) return true;
    }
    xmlChar* vis = xmlGetNoNsProp(node, BAD_CAST "visibility");
    if (vis) {
        bool hidden = strcasecmp((const char*)vis, "hidden") == 0 ||
                      strcasecmp((const char*)vis, "collapse") == 0;
        xmlFree(vis);
        if (hidden) return true;
    }
    xmlChar* op = xmlGetNoNsProp(node, BAD_CAST "opacity");
    if (op) {
        char* endp = NULL;
        double v = strtod((const char*)op, &endp);
        bool hidden = (endp && endp != (const char*)op && v <= 0.0);
        xmlFree(op);
        if (hidden) return true;
    }
    xmlChar* style = xmlGetNoNsProp(node, BAD_CAST "style");
    if (style) {
        bool hidden = om_style_decl_matches((const char*)style, "display", "none") ||
                      om_style_decl_matches((const char*)style, "visibility", "hidden") ||
                      om_style_opacity_zero((const char*)style);
        xmlFree(style);
        if (hidden) return true;
    }
    return false;
}

static inline bool om_node_is_renderable(xmlNodePtr node) {
    if (!node || node->type != XML_ELEMENT_NODE) return false;
    if (om_is_non_layer_tag((const char*)node->name)) return false;
    if (om_node_is_hidden(node)) return false;
    return true;
}

static inline bool om_node_has_data_attrs(xmlNodePtr node) {
    for (xmlAttrPtr a = node->properties; a; a = a->next) {
        if (a->name && strncmp((const char*)a->name, "data-", 5) == 0) {
            return true;
        }
    }
    return false;
}

static inline void om_inherit_group_attrs(xmlNodePtr parent, xmlNodePtr child) {
    xmlChar* p_tf = xmlGetNoNsProp(parent, BAD_CAST "transform");
    if (p_tf && *p_tf) {
        xmlChar* c_tf = xmlGetNoNsProp(child, BAD_CAST "transform");
        if (c_tf && *c_tf) {
            size_t len = strlen((const char*)p_tf) + strlen((const char*)c_tf) + 2;
            char* merged = (char*)malloc(len);
            if (merged) {
                snprintf(merged, len, "%s %s", (const char*)p_tf, (const char*)c_tf);
                xmlSetProp(child, BAD_CAST "transform", BAD_CAST merged);
                free(merged);
            }
            xmlFree(c_tf);
        } else {
            if (c_tf) xmlFree(c_tf);
            xmlSetProp(child, BAD_CAST "transform", p_tf);
        }
    }
    if (p_tf) xmlFree(p_tf);

    xmlChar* p_op = xmlGetNoNsProp(parent, BAD_CAST "opacity");
    if (p_op && *p_op) {
        double pv = strtod((const char*)p_op, NULL);
        xmlChar* c_op = xmlGetNoNsProp(child, BAD_CAST "opacity");
        double cv = (c_op && *c_op) ? strtod((const char*)c_op, NULL) : 1.0;
        if (c_op) xmlFree(c_op);
        char buf[32];
        snprintf(buf, sizeof(buf), "%.4f", pv * cv);
        xmlSetProp(child, BAD_CAST "opacity", BAD_CAST buf);
    }
    if (p_op) xmlFree(p_op);

    xmlChar* p_st = xmlGetNoNsProp(parent, BAD_CAST "style");
    if (p_st && *p_st) {
        xmlChar* c_st = xmlGetNoNsProp(child, BAD_CAST "style");
        if (c_st && *c_st) {
            size_t len = strlen((const char*)p_st) + strlen((const char*)c_st) + 3;
            char* merged = (char*)malloc(len);
            if (merged) {
                snprintf(merged, len, "%s;%s", (const char*)p_st, (const char*)c_st);
                xmlSetProp(child, BAD_CAST "style", BAD_CAST merged);
                free(merged);
            }
            xmlFree(c_st);
        } else {
            if (c_st) xmlFree(c_st);
            xmlSetProp(child, BAD_CAST "style", p_st);
        }
    }
    if (p_st) xmlFree(p_st);
}

// Unwrap Figma single-frame <g> wrapper (up to depth 4)
static inline void om_unwrap_single_frame_groups(xmlNodePtr root) {
    for (int iter = 0; iter < 4; iter++) {
        xmlNodePtr only = NULL;
        int render_count = 0;
        for (xmlNodePtr c = root->children; c; c = c->next) {
            if (om_node_is_renderable(c)) {
                only = c;
                render_count++;
            }
        }
        if (render_count != 1 || !only || strcmp((const char*)only->name, "g") != 0) break;
        if (om_node_has_data_attrs(only)) break;

        int child_groups = 0;
        for (xmlNodePtr gc = only->children; gc; gc = gc->next) {
            if (om_node_is_renderable(gc) && strcmp((const char*)gc->name, "g") == 0) {
                child_groups++;
            }
        }
        if (child_groups < 2) break;

        xmlNodePtr gc = only->children;
        while (gc) {
            xmlNodePtr next = gc->next;
            if (gc->type == XML_ELEMENT_NODE) {
                xmlUnlinkNode(gc);
                if (om_node_is_renderable(gc)) {
                    om_inherit_group_attrs(only, gc);
                }
                xmlAddPrevSibling(only, gc);
            }
            gc = next;
        }
        xmlUnlinkNode(only);
        xmlFreeNode(only);
    }
}

static inline bool om_id_exists_in_tree(xmlNodePtr node, const char* id, xmlNodePtr skip_node) {
    for (xmlNodePtr cur = node; cur; cur = cur->next) {
        if (cur->type == XML_ELEMENT_NODE && cur != skip_node) {
            xmlChar* attr = xmlGetNoNsProp(cur, BAD_CAST "id");
            if (attr) {
                bool match = strcmp((const char*)attr, id) == 0;
                xmlFree(attr);
                if (match) return true;
            }
        }
        if (cur->children && om_id_exists_in_tree(cur->children, id, skip_node)) return true;
    }
    return false;
}

static inline void om_assign_synthetic_id(xmlNodePtr root, xmlNodePtr g, int* counter, char* out, size_t out_sz) {
    for (;;) {
        snprintf(out, out_sz, "__om_layer_%d", (*counter)++);
        if (!om_id_exists_in_tree(root, out, g)) {
            xmlSetProp(g, BAD_CAST "id", BAD_CAST out);
            return;
        }
    }
}

static inline void om_parse_layer_attrs(xmlNodePtr g, OmLayerSpec* spec, int idx) {
    memset(spec, 0, sizeof(*spec));
    spec->anchor = OM_ANCHOR_BOTTOM;
    spec->sway_hz = 0.11f;
    spec->sway_phase = (float)idx * 1.37f;
    spec->pulse_hz = 0.22f;

    xmlChar* id = xmlGetNoNsProp(g, BAD_CAST "id");
    if (id) {
        snprintf(spec->id, sizeof(spec->id), "%s", (const char*)id);
        xmlFree(id);
    }

    // Check id and inkscape:label for sky/bg/background/backdrop auto-pin
    if (idx == 0 ||
        om_strcasestr_contains(spec->id, "sky") ||
        om_strcasestr_contains(spec->id, "bg") ||
        om_strcasestr_contains(spec->id, "background") ||
        om_strcasestr_contains(spec->id, "backdrop")) {
        spec->pin_zero = true;
    }
    for (xmlAttrPtr a = g->properties; a; a = a->next) {
        if (a->name && strcmp((const char*)a->name, "label") == 0) {
            xmlChar* lbl = xmlNodeListGetString(g->doc, a->children, 1);
            if (lbl) {
                if (om_strcasestr_contains((const char*)lbl, "sky") ||
                    om_strcasestr_contains((const char*)lbl, "bg") ||
                    om_strcasestr_contains((const char*)lbl, "background") ||
                    om_strcasestr_contains((const char*)lbl, "backdrop")) {
                    spec->pin_zero = true;
                }
                xmlFree(lbl);
            }
        }
    }

    xmlChar* val = NULL;
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-depth")) != NULL) {
        char* endp = NULL;
        float d = strtof((const char*)val, &endp);
        if (endp != (const char*)val) {
            spec->depth = om_clampf(d, 0.0f, 1.0f);
            spec->has_depth = true;
            spec->has_any_data = true;
        }
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-scroll-x")) != NULL) {
        char* endp = NULL;
        float v = strtof((const char*)val, &endp);
        if (endp != (const char*)val) {
            spec->scroll_x = om_clampf(v, -0.5f, 0.5f);
            spec->has_any_data = true;
        }
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-scroll-y")) != NULL) {
        char* endp = NULL;
        float v = strtof((const char*)val, &endp);
        if (endp != (const char*)val) {
            spec->scroll_y = om_clampf(v, -0.5f, 0.5f);
            spec->has_any_data = true;
        }
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-sway")) != NULL) {
        float amp = 0.0f, hz = 0.11f;
        int n = sscanf((const char*)val, "%f,%f", &amp, &hz);
        if (n >= 1) {
            spec->sway_amp = om_clampf(amp, -0.08f, 0.08f);
            spec->sway_hz = (n >= 2) ? om_clampf(hz, 0.0f, 4.0f) : 0.11f;
            spec->has_any_data = true;
        }
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-anchor")) != NULL) {
        if (strcasecmp((const char*)val, "top") == 0) spec->anchor = OM_ANCHOR_TOP;
        else if (strcasecmp((const char*)val, "left") == 0) spec->anchor = OM_ANCHOR_LEFT;
        else if (strcasecmp((const char*)val, "right") == 0) spec->anchor = OM_ANCHOR_RIGHT;
        else if (strcasecmp((const char*)val, "center") == 0) spec->anchor = OM_ANCHOR_CENTER;
        else spec->anchor = OM_ANCHOR_BOTTOM;
        spec->has_any_data = true;
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-spin")) != NULL) {
        char* endp = NULL;
        float v = strtof((const char*)val, &endp);
        if (endp != (const char*)val) {
            spec->spin = om_clampf(v, -3.14159265f, 3.14159265f);
            spec->has_any_data = true;
        }
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-pulse")) != NULL) {
        float amp = 0.0f, hz = 0.22f;
        char band[32] = {0};
        int n = sscanf((const char*)val, "%f,%f,%31s", &amp, &hz, band);
        if (n >= 1) {
            spec->pulse_amp = om_clampf(amp, 0.0f, 0.95f);
            spec->pulse_hz = (n >= 2) ? om_clampf(hz, 0.0f, 4.0f) : 0.22f;
            if (n == 3) {
                if (strcasecmp(band, "bass") == 0) spec->pulse_band = 1;
                else if (strcasecmp(band, "treble") == 0) spec->pulse_band = 2;
            } else {
                // Also handle "<amp>,bass" without hz
                const char* comma = strchr((const char*)val, ',');
                if (comma) {
                    comma++;
                    while (*comma && isspace((unsigned char)*comma)) comma++;
                    if (strcasecmp(comma, "bass") == 0) spec->pulse_band = 1;
                    else if (strcasecmp(comma, "treble") == 0) spec->pulse_band = 2;
                }
            }
            spec->has_any_data = true;
        }
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-shader")) != NULL) {
        if (strcasecmp((const char*)val, "water_ripple") == 0) {
            spec->shader = OM_SHADER_WATER_RIPPLE;
        }
        spec->has_any_data = true;
        xmlFree(val);
    }
    if ((val = xmlGetNoNsProp(g, BAD_CAST "data-blend")) != NULL) {
        if (strcasecmp((const char*)val, "add") == 0) {
            spec->blend = OM_BLEND_ADD;
        }
        spec->has_any_data = true;
        xmlFree(val);
    }
}

// A guess of how long librsvg takes over a layer, only to draw the slow ones
// first: elements, and much more for each one that needs an offscreen group
// (opacity, filter, mask, clip-path). On kyoto it orders the layers exactly
// as their measured times do.
static inline int om_layer_cost(xmlNodePtr node) {
    int cost = 0;
    for (xmlNodePtr c = node; c; c = c->next) {
        if (c->type != XML_ELEMENT_NODE) continue;
        cost += 1;
        static const char* const grouped[] = { "opacity", "filter", "mask", "clip-path" };
        for (size_t k = 0; k < sizeof(grouped) / sizeof(grouped[0]); k++) {
            if (xmlHasProp(c, BAD_CAST grouped[k])) cost += 8;
        }
        if (c->children) cost += om_layer_cost(c->children);
    }
    return cost;
}

static inline int om_extract_svg_layers(xmlDocPtr doc, OmLayerSpec* layers, int max_layers) {
    xmlNodePtr root = xmlDocGetRootElement(doc);
    if (!root || strcmp((const char*)root->name, "svg") != 0) return -1;

    om_unwrap_single_frame_groups(root);

    // Wrap contiguous bare root primitives into <g id="__om_layer_k">
    int synth_counter = 0;
    xmlNodePtr cur = root->children;
    while (cur) {
        xmlNodePtr next = cur->next;
        if (om_node_is_renderable(cur) && strcmp((const char*)cur->name, "g") != 0) {
            xmlNodePtr wrapper = xmlNewNode(root->ns, BAD_CAST "g");
            xmlAddPrevSibling(cur, wrapper);
            while (cur && om_node_is_renderable(cur) && strcmp((const char*)cur->name, "g") != 0) {
                xmlNodePtr n2 = cur->next;
                xmlUnlinkNode(cur);
                xmlAddChild(wrapper, cur);
                cur = n2;
            }
            continue;
        }
        cur = next;
    }

    // Collect top-level renderable <g> nodes
    int raw_cap = 256;
    xmlNodePtr* raw_nodes = (xmlNodePtr*)malloc((size_t)raw_cap * sizeof(xmlNodePtr));
    if (!raw_nodes) return -1;
    int raw_count = 0;
    bool any_annotated = false;

    for (xmlNodePtr c = root->children; c; c = c->next) {
        if (om_node_is_renderable(c) && strcmp((const char*)c->name, "g") == 0) {
            if (raw_count >= raw_cap) {
                raw_cap *= 2;
                xmlNodePtr* grown = (xmlNodePtr*)realloc(raw_nodes, (size_t)raw_cap * sizeof(xmlNodePtr));
                if (!grown) { free(raw_nodes); return -1; }
                raw_nodes = grown;
            }
            if (om_node_has_data_attrs(c)) any_annotated = true;
            raw_nodes[raw_count++] = c;
        }
    }

    // Cap MAX_AUTO_LAYERS = 12: bucket unannotated >12 into 8 groups; hard-cap >max_layers into max_layers
    int target_buckets = 0;
    if (!any_annotated && raw_count > OM_MAX_AUTO_LAYERS) {
        target_buckets = OM_AUTO_BUCKET_COUNT;
    } else if (raw_count > max_layers) {
        target_buckets = max_layers;
    }

    if (target_buckets > 0) {
        xmlNodePtr buckets[OM_MAX_LAYERS];
        for (int b = 0; b < target_buckets; b++) {
            buckets[b] = xmlNewNode(root->ns, BAD_CAST "g");
            char bid[64];
            om_assign_synthetic_id(root, buckets[b], &synth_counter, bid, sizeof(bid));
            xmlAddChild(root, buckets[b]);
        }
        for (int i = 0; i < raw_count; i++) {
            int b = (i * target_buckets) / raw_count;
            if (b >= target_buckets) b = target_buckets - 1;
            xmlUnlinkNode(raw_nodes[i]);
            xmlAddChild(buckets[b], raw_nodes[i]);
        }
        raw_count = target_buckets;
        for (int b = 0; b < target_buckets; b++) raw_nodes[b] = buckets[b];
    }

    // Ensure unique id on every top-level layer and parse data-* attrs
    int count = raw_count < max_layers ? raw_count : max_layers;
    for (int i = 0; i < count; i++) {
        xmlNodePtr g = raw_nodes[i];
        xmlChar* id = xmlGetNoNsProp(g, BAD_CAST "id");
        bool need_id = (!id || !*id);
        if (!need_id) {
            // Check duplicate with earlier layer or invalid '#' character
            if (strchr((const char*)id, '#') != NULL) {
                need_id = true;
            } else {
                for (int j = 0; j < i; j++) {
                    if (strcmp(layers[j].id, (const char*)id) == 0) {
                        need_id = true;
                        break;
                    }
                }
            }
        }
        if (id) xmlFree(id);

        if (need_id) {
            char sid[64];
            om_assign_synthetic_id(root, g, &synth_counter, sid, sizeof(sid));
        }

        om_parse_layer_attrs(g, &layers[i], i);
        layers[i].cost = 1 + (g->children ? om_layer_cost(g->children) : 0);
    }
    free(raw_nodes);

    // Carbon's auto-ramp for any layer lacking explicit data-depth
    if (count > 0) {
        float s_n = fminf(1.0f, 0.30f + 0.233f * (float)(count - 1));
        for (int i = 0; i < count; i++) {
            if (!layers[i].has_depth) {
                if (layers[i].pin_zero || count == 1) {
                    layers[i].depth = 0.0f;
                } else {
                    float u = (float)i / (float)(count - 1);
                    layers[i].depth = s_n * powf(u, 1.25f);
                }
            }
        }
    }

    return count;
}

static inline void om_get_svg_intrinsic_size(RsvgHandle* handle, double* out_w, double* out_h) {
    gdouble iw = 0.0, ih = 0.0;
    if (rsvg_handle_get_intrinsic_size_in_pixels(handle, &iw, &ih) && iw > 0.0 && ih > 0.0) {
        *out_w = iw;
        *out_h = ih;
        return;
    }
    gboolean has_w = FALSE, has_h = FALSE, has_vb = FALSE;
    RsvgLength lw, lh;
    RsvgRectangle vb;
    rsvg_handle_get_intrinsic_dimensions(handle, &has_w, &lw, &has_h, &lh, &has_vb, &vb);
    if (has_vb && vb.width > 0.0 && vb.height > 0.0) {
        *out_w = vb.width;
        *out_h = vb.height;
        return;
    }
    if (has_w && has_h &&
        lw.unit != RSVG_UNIT_PERCENT && lh.unit != RSVG_UNIT_PERCENT &&
        lw.length > 0.0 && lh.length > 0.0) {
        *out_w = lw.length;
        *out_h = lh.length;
        return;
    }
    *out_w = 1920.0;
    *out_h = 1080.0;
}

static inline bool om_mkdir_p(const char* dir) {
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", dir);
    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
    return true;
}

static inline bool om_write_poster_from_handle(RsvgHandle* handle, const OmTheme* theme, const char* out_path) {
    double iw = 1920.0, ih = 1080.0;
    om_get_svg_intrinsic_size(handle, &iw, &ih);

    int pw = 960;
    int ph = (int)lrint((double)pw * (ih / iw));
    if (ph < 180) ph = 180;
    if (ph > 1440) ph = 1440;

    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return false;
    }
    cairo_t* cr = cairo_create(surface);
    cairo_set_source_rgb(cr, theme->bg_deep.r, theme->bg_deep.g, theme->bg_deep.b);
    cairo_paint(cr);

    // P0 librsvg 2.63.4 fix: pass viewport {0,0,iw,ih} and apply cover-fit via Cairo CTM
    double sx = (double)pw / iw;
    double sy = (double)ph / ih;
    double s = sx > sy ? sx : sy;
    double tx = ((double)pw - iw * s) * 0.5;
    double ty = ((double)ph - ih * s) * 0.5;
    cairo_translate(cr, tx, ty);
    cairo_scale(cr, s, s);

    RsvgRectangle viewport = { 0.0, 0.0, iw, ih };
    GError* err = NULL;
    gboolean ok = rsvg_handle_render_document(handle, cr, &viewport, &err);
    cairo_destroy(cr);
    if (!ok) {
        if (err) {
            fprintf(stderr, "omarchy-ambient-svg: poster render failed: %s\n", err->message);
            g_error_free(err);
        }
        cairo_surface_destroy(surface);
        return false;
    }

    // Atomic temp file + rename
    char dir_buf[PATH_MAX];
    char base_buf[PATH_MAX];
    snprintf(dir_buf, sizeof(dir_buf), "%s", out_path);
    snprintf(base_buf, sizeof(base_buf), "%s", out_path);
    const char* dir = dirname(dir_buf);
    const char* base = basename(base_buf);
    if (dir && *dir && strcmp(dir, ".") != 0) {
        om_mkdir_p(dir);
    }

    char tmp_path[PATH_MAX];
    int wn = snprintf(tmp_path, sizeof(tmp_path), "%s/.%s.%d.tmp", dir, base, (int)getpid());
    if (wn <= 0 || (size_t)wn >= sizeof(tmp_path)) {
        cairo_surface_destroy(surface);
        return false;
    }

    cairo_status_t st = cairo_surface_write_to_png(surface, tmp_path);
    cairo_surface_destroy(surface);
    if (st != CAIRO_STATUS_SUCCESS) {
        unlink(tmp_path);
        fprintf(stderr, "omarchy-ambient-svg: failed writing PNG %s: %s\n",
                out_path, cairo_status_to_string(st));
        return false;
    }
    if (rename(tmp_path, out_path) != 0) {
        unlink(tmp_path);
        fprintf(stderr, "omarchy-ambient-svg: failed renaming %s -> %s: %s\n",
                tmp_path, out_path, strerror(errno));
        return false;
    }
    return true;
}

// What librsvg is given for a scene: the document with the theme's variables
// expanded, the path its relative references resolve against, and the theme
// stylesheet. Kept apart from the parse so the layer cache can key on it.
typedef struct {
    char* svg;
    size_t svg_len;
    char* css;
    size_t css_len;
    char path[PATH_MAX];
} OmSvgInput;

static inline void om_svg_input_free(OmSvgInput* in) {
    free(in->svg);
    free(in->css);
    in->svg = in->css = NULL;
}

static inline bool om_svg_input_prepare(xmlDocPtr doc, const OmTheme* theme, const char* scene_path,
                                        OmSvgInput* in) {
    memset(in, 0, sizeof(*in));
    xmlChar* xml_mem = NULL;
    int xml_len = 0;
    xmlDocDumpMemory(doc, &xml_mem, &xml_len);
    if (!xml_mem || xml_len <= 0) {
        if (xml_mem) xmlFree(xml_mem);
        return false;
    }

    in->svg = om_theme_expand_vars(theme, (const char*)xml_mem, (size_t)xml_len, &in->svg_len);
    xmlFree(xml_mem);
    if (!in->svg) return false;

    if (!realpath(scene_path, in->path)) snprintf(in->path, sizeof(in->path), "%s", scene_path);
    in->css = om_theme_build_css(theme, &in->css_len);
    return true;
}

static inline RsvgHandle* om_svg_input_open(const OmSvgInput* in) {
    GFile* base_file = g_file_new_for_path(in->path);
    GInputStream* stream = g_memory_input_stream_new_from_data(in->svg, (gssize)in->svg_len, NULL);

    GError* err = NULL;
    RsvgHandle* handle = rsvg_handle_new_from_stream_sync(
        stream, base_file, RSVG_HANDLE_FLAGS_NONE, NULL, &err);
    g_object_unref(stream);
    g_object_unref(base_file);
    if (!handle) {
        if (err) {
            fprintf(stderr, "omarchy-ambient-svg: librsvg load error: %s\n", err->message);
            g_error_free(err);
        }
        return NULL;
    }

    if (in->css) {
        GError* css_err = NULL;
        if (!rsvg_handle_set_stylesheet(handle, (const guint8*)in->css, (gsize)in->css_len, &css_err)) {
            if (css_err) {
                fprintf(stderr, "omarchy-ambient-svg: stylesheet warning: %s\n", css_err->message);
                g_error_free(css_err);
            }
        }
    }
    return handle;
}

static inline RsvgHandle* om_load_rsvg_from_doc(xmlDocPtr doc, const OmTheme* theme, const char* scene_path) {
    OmSvgInput in;
    if (!om_svg_input_prepare(doc, theme, scene_path, &in)) {
        om_svg_input_free(&in);
        return NULL;
    }
    RsvgHandle* handle = om_svg_input_open(&in);
    om_svg_input_free(&in);
    return handle;
}

static inline int om_svg_check_file(const char* scene_path) {
    xmlInitParser();
    size_t raw_len = 0;
    char* raw = om_read_file_all(scene_path, &raw_len);
    if (!raw) {
        fprintf(stderr, "omarchy-ambient-svg: cannot read %s\n", scene_path);
        xmlCleanupParser();
        return 1;
    }

    // Strict libxml2 flags: XML_PARSE_NONET | XML_PARSE_NO_XXE, NEVER XML_PARSE_NOENT
    xmlDocPtr doc = xmlReadMemory(raw, (int)raw_len, scene_path, NULL,
                                  XML_PARSE_NONET | XML_PARSE_NO_XXE);
    free(raw);
    if (!doc) {
        fprintf(stderr, "omarchy-ambient-svg: invalid XML in %s\n", scene_path);
        xmlCleanupParser();
        return 1;
    }

    xmlNodePtr root = xmlDocGetRootElement(doc);
    if (!root || strcmp((const char*)root->name, "svg") != 0) {
        fprintf(stderr, "omarchy-ambient-svg: root element is not <svg> in %s\n", scene_path);
        xmlFreeDoc(doc);
        xmlCleanupParser();
        return 1;
    }

    OmLayerSpec layers[OM_MAX_LAYERS];
    int n_layers = om_extract_svg_layers(doc, layers, OM_MAX_LAYERS);
    if (n_layers < 0) {
        fprintf(stderr, "omarchy-ambient-svg: layer extraction failed for %s\n", scene_path);
        xmlFreeDoc(doc);
        xmlCleanupParser();
        return 1;
    }

    OmTheme theme;
    om_theme_load(&theme);

    RsvgHandle* handle = om_load_rsvg_from_doc(doc, &theme, scene_path);
    xmlFreeDoc(doc);
    if (!handle) {
        xmlCleanupParser();
        return 1;
    }

    // Verify librsvg can resolve intrinsic size and render cleanly
    double iw = 0, ih = 0;
    om_get_svg_intrinsic_size(handle, &iw, &ih);
    g_object_unref(handle);
    xmlCleanupParser();

    if (iw <= 0.0 || ih <= 0.0) {
        fprintf(stderr, "omarchy-ambient-svg: invalid SVG dimensions in %s\n", scene_path);
        return 1;
    }
    return 0;
}

static inline int om_svg_render_poster(const char* scene_path, const char* out_path) {
    xmlInitParser();
    size_t raw_len = 0;
    char* raw = om_read_file_all(scene_path, &raw_len);
    if (!raw) {
        fprintf(stderr, "omarchy-ambient-svg: cannot read %s\n", scene_path);
        xmlCleanupParser();
        return 1;
    }

    xmlDocPtr doc = xmlReadMemory(raw, (int)raw_len, scene_path, NULL,
                                  XML_PARSE_NONET | XML_PARSE_NO_XXE);
    free(raw);
    if (!doc) {
        fprintf(stderr, "omarchy-ambient-svg: invalid XML in %s\n", scene_path);
        xmlCleanupParser();
        return 1;
    }

    xmlNodePtr root = xmlDocGetRootElement(doc);
    if (!root || strcmp((const char*)root->name, "svg") != 0) {
        fprintf(stderr, "omarchy-ambient-svg: root element is not <svg> in %s\n", scene_path);
        xmlFreeDoc(doc);
        xmlCleanupParser();
        return 1;
    }

    OmTheme theme;
    om_theme_load(&theme);

    RsvgHandle* handle = om_load_rsvg_from_doc(doc, &theme, scene_path);
    xmlFreeDoc(doc);
    if (!handle) {
        xmlCleanupParser();
        return 1;
    }

    bool ok = om_write_poster_from_handle(handle, &theme, out_path);
    g_object_unref(handle);
    xmlCleanupParser();
    return ok ? 0 : 1;
}

// Parallel layer rendering. librsvg spends nearly all of a cold start in
// rsvg_handle_render_layer, one layer after another (kyoto on a 2012 i5:
// 1.3 s, of which the sky takes 0.56 s and the lake 0.41 s). Layers are
// independent: each is drawn alone into a cleared surface. So a few threads,
// each with a handle of its own (an RsvgHandle is never shared between
// threads), draw them at once, and keep from each only the box the writer can
// use: the tight bounding box padded by 2 px, at full span along a scrolling
// axis. The writer then takes the layers in document order and does exactly
// what it did with one surface, so the memfd is byte for byte the same.
typedef struct {
    int state;                       // 0 waiting, 1 being drawn, 2 drawn
    bool ok;                         // librsvg drew it (else it is skipped)
    int min_x, min_y, max_x, max_y;  // tight box; max_x < min_x when empty
    int rx, ry, rw, rh;              // the box kept in px, in canvas pixels
    uint8_t* px;                     // rw * 4 bytes per row
} OmLayerJob;

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    OmLayerJob* jobs;
    const OmLayerSpec* specs;
    int n;
    int order[OM_MAX_LAYERS];        // jobs by falling cost: slow layers first
    int next;                        // how many of order[] are taken
    bool failed;                     // out of memory: the writer gives up
    const OmSvgInput* input;
    int canvas_w, canvas_h;
    double tx, ty, scale;
    RsvgRectangle viewport;
} OmLayerPool;

// Threads drawing layers at once: OMARCHY_AMBIENT_SVG_THREADS (1-8), else
// half the online CPUs, at least two and at most three. Hyper-threads add
// little: on a 2-core, 4-thread i5 kyoto takes 1.30 s with one thread,
// 0.83 s with two and the same with three or four, for more CPU time.
static inline int om_layer_threads(int n_specs) {
    long want = 0;
    const char* env = getenv("OMARCHY_AMBIENT_SVG_THREADS");
    if (env && *env) {
        char* end = NULL;
        want = strtol(env, &end, 10);
        if (!end || *end || want < 1) want = 1;
        if (want > 8) want = 8;
    } else {
        long cpus = sysconf(_SC_NPROCESSORS_ONLN);
        want = cpus < 2 ? 1 : cpus / 2;
        if (cpus >= 2 && want < 2) want = 2;
        if (want > 3) want = 3;
    }
    if (want > n_specs) want = n_specs;
    return want < 1 ? 1 : (int)want;
}

// Draws job i with this thread's handle and surface, finds its tight box and
// copies the part the writer may need. Called without the pool lock.
static inline void om_layer_job_draw(OmLayerPool* pool, RsvgHandle* handle, cairo_t* cr,
                                     cairo_surface_t* surface, int i) {
    OmLayerJob job;
    memset(&job, 0, sizeof(job));
    job.max_x = job.max_y = -1;
    const OmLayerSpec* spec = &pool->specs[i];
    int canvas_w = pool->canvas_w, canvas_h = pool->canvas_h;

    char hash_id[136];
    snprintf(hash_id, sizeof(hash_id), "#%.127s", spec->id);

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_translate(cr, pool->tx, pool->ty);
    cairo_scale(cr, pool->scale, pool->scale);
    GError* err = NULL;
    job.ok = rsvg_handle_render_layer(handle, cr, hash_id, &pool->viewport, &err);
    cairo_restore(cr);
    if (err) g_error_free(err);

    bool oom = false;
    if (job.ok) {
        cairo_surface_flush(surface);
        int stride = cairo_image_surface_get_stride(surface);
        const uint8_t* pixels = cairo_image_surface_get_data(surface);
        int min_x = canvas_w, max_x = -1;
        int min_y = canvas_h, max_y = -1;
        for (int y = 0; y < canvas_h; y++) {
            const uint32_t* row = (const uint32_t*)(pixels + (size_t)y * (size_t)stride);
            int row_min = -1, row_max = -1;
            for (int x = 0; x < canvas_w; x++) {
                if ((row[x] & 0xff000000u) != 0) {
                    if (row_min < 0) row_min = x;
                    row_max = x;
                }
            }
            if (row_min >= 0) {
                if (min_y > y) min_y = y;
                max_y = y;
                if (row_min < min_x) min_x = row_min;
                if (row_max > max_x) max_x = row_max;
            }
        }
        job.min_x = min_x;
        job.min_y = min_y;
        job.max_x = max_x;
        job.max_y = max_y;
        if (max_x >= min_x && max_y >= min_y) {
            int x0 = min_x > 2 ? min_x - 2 : 0, y0 = min_y > 2 ? min_y - 2 : 0;
            int x1 = max_x + 2 < canvas_w ? max_x + 2 : canvas_w - 1;
            int y1 = max_y + 2 < canvas_h ? max_y + 2 : canvas_h - 1;
            if (spec->scroll_x != 0.0f) { x0 = 0; x1 = canvas_w - 1; }
            if (spec->scroll_y != 0.0f) { y0 = 0; y1 = canvas_h - 1; }
            job.rx = x0;
            job.ry = y0;
            job.rw = x1 - x0 + 1;
            job.rh = y1 - y0 + 1;
            size_t row_bytes = (size_t)job.rw * 4u;
            job.px = malloc(row_bytes * (size_t)job.rh);
            if (job.px) {
                for (int y = 0; y < job.rh; y++) {
                    memcpy(job.px + (size_t)y * row_bytes,
                           pixels + (size_t)(y0 + y) * (size_t)stride + (size_t)x0 * 4u, row_bytes);
                }
            } else {
                oom = true;
            }
        }
    }

    pthread_mutex_lock(&pool->mu);
    job.state = 2;
    pool->jobs[i] = job;
    if (oom) pool->failed = true;
    pthread_cond_broadcast(&pool->cv);
    pthread_mutex_unlock(&pool->mu);
}

// Takes the next waiting job, if any, under the lock. -1 when none is left.
static inline int om_layer_pool_take(OmLayerPool* pool) {
    int i = -1;
    pthread_mutex_lock(&pool->mu);
    if (!pool->failed && pool->next < pool->n) {
        i = pool->order[pool->next++];
        pool->jobs[i].state = 1;
    }
    pthread_mutex_unlock(&pool->mu);
    return i;
}

static void* om_layer_worker(void* arg) {
    OmLayerPool* pool = arg;
    RsvgHandle* handle = om_svg_input_open(pool->input);
    if (!handle) return NULL;
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pool->canvas_w, pool->canvas_h);
    if (cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS) {
        cairo_t* cr = cairo_create(surface);
        int i;
        while ((i = om_layer_pool_take(pool)) >= 0) om_layer_job_draw(pool, handle, cr, surface, i);
        cairo_destroy(cr);
    }
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    return NULL;
}

// Executed inside the short-lived pre-EGL forked child; writes all layers to memfd and _exit()s.
// `stats`, when given, gets one entry per layer written (max_stats at most).
// cache_dir: where to keep and look up the rasterized layers (layer_cache.h),
// or NULL. Used only for a background's own rasterization: never with stats,
// a preview or a poster to write, which need librsvg to run.
static inline int om_rasterize_to_memfd_impl(int memfd, const char* scene_path,
                                             int phys_w, int phys_h,
                                             bool on_battery, bool is_preview,
                                             const char* auto_poster_path,
                                             OmLayerStat* stats, int max_stats, int* out_stats,
                                             const char* cache_dir,
                                             const OmLayerKey* code_digest) {
    if (out_stats) *out_stats = 0;
    xmlInitParser();
    size_t raw_len = 0;
    char* raw = om_read_file_all(scene_path, &raw_len);
    if (!raw) {
        fprintf(stderr, "omarchy-ambient-svg: cannot read %s\n", scene_path);
        return 1;
    }

    xmlDocPtr doc = xmlReadMemory(raw, (int)raw_len, scene_path, NULL,
                                  XML_PARSE_NONET | XML_PARSE_NO_XXE);
    free(raw);
    if (!doc) {
        fprintf(stderr, "omarchy-ambient-svg: invalid XML in %s\n", scene_path);
        return 1;
    }

    OmLayerSpec specs[OM_MAX_LAYERS];
    int n_specs = om_extract_svg_layers(doc, specs, OM_MAX_LAYERS);
    if (n_specs < 0) {
        fprintf(stderr, "omarchy-ambient-svg: failed extracting layers from %s\n", scene_path);
        xmlFreeDoc(doc);
        return 1;
    }

    OmTheme theme;
    om_theme_load(&theme);

    OmSvgInput input;
    bool prepared = om_svg_input_prepare(doc, &theme, scene_path, &input);
    xmlFreeDoc(doc);
    if (!prepared) {
        om_svg_input_free(&input);
        return 1;
    }

    OmLayerKey key;
    bool use_cache = false;
    if (cache_dir && !stats && !is_preview && !(auto_poster_path && *auto_poster_path)) {
        om_layer_key_init(&key);
        key.ok = om_layer_svg_self_contained(input.svg, input.svg_len);
        if (key.ok) {
            uint32_t params[5] = { OM_MEMFD_VERSION, (uint32_t)phys_w, (uint32_t)phys_h,
                                   on_battery ? 1u : 0u, theme.is_light ? 1u : 0u };
            om_layer_key_mix_str(&key, "omarchy-ambient-svg layers");
            om_layer_key_mix(&key, params, sizeof(params));
            om_layer_key_mix(&key, &theme.bg_deep, sizeof(theme.bg_deep));
            om_layer_key_mix(&key, input.svg, input.svg_len);
            om_layer_key_mix(&key, input.css ? input.css : "", input.css ? input.css_len : 0);
            om_layer_key_mix_str(&key, input.path);
            om_layer_key_mix_code_digest(&key, code_digest);
        }
        if (key.ok && om_layer_cache_load(cache_dir, &key, memfd)) {
            om_svg_input_free(&input);
            return 0;
        }
        use_cache = key.ok;
    }

    RsvgHandle* handle = om_svg_input_open(&input);
    if (!handle) {
        om_svg_input_free(&input);
        return 1;
    }

    // Optional auto-poster write in preview mode (reusing already-parsed RsvgHandle!)
    if (auto_poster_path && *auto_poster_path) {
        om_write_poster_from_handle(handle, &theme, auto_poster_path);
    }

    bool has_anim = false;
    bool has_parallax = false;
    bool needs_overscan = false;
    for (int i = 0; i < n_specs; i++) {
        if (specs[i].depth > 0.0001f) {
            has_parallax = true;
            needs_overscan = true;
        }
        if (specs[i].scroll_x != 0.0f || specs[i].scroll_y != 0.0f ||
            specs[i].sway_amp != 0.0f || specs[i].spin != 0.0f ||
            specs[i].pulse_amp != 0.0f || specs[i].shader != OM_SHADER_NONE) {
            has_anim = true;
        }
        if (specs[i].sway_amp != 0.0f || specs[i].spin != 0.0f) {
            needs_overscan = true;
        }
    }

    float overscan = 1.0f;
    if (needs_overscan) {
        overscan = is_preview ? 1.04f : 1.08f;
    }

    if (phys_w < 64) phys_w = 1280;
    if (phys_h < 64) phys_h = 720;

    // Cap pixel budget: 2560x1440 AC, 1920x1080 battery or preview
    double max_px = (on_battery || is_preview) ? (1920.0 * 1080.0) : (2560.0 * 1440.0);
    double cur_px = (double)phys_w * (double)phys_h;
    double budget_scale = cur_px > max_px ? sqrt(max_px / cur_px) : 1.0;

    int canvas_w = (int)lrint((double)phys_w * budget_scale * (double)overscan);
    int canvas_h = (int)lrint((double)phys_h * budget_scale * (double)overscan);
    if (canvas_w < 64) canvas_w = 64;
    if (canvas_h < 64) canvas_h = 64;
    if (canvas_w > 3840) canvas_w = 3840;
    if (canvas_h > 2160) canvas_h = 2160;

    double iw = 1920.0, ih = 1080.0;
    om_get_svg_intrinsic_size(handle, &iw, &ih);

    // Cover-fit (xMidYMid slice) into (canvas_w, canvas_h)
    double sx = (double)canvas_w / iw;
    double sy = (double)canvas_h / ih;
    double scale = sx > sy ? sx : sy;
    double tx = ((double)canvas_w - iw * scale) * 0.5;
    double ty = ((double)canvas_h - ih * scale) * 0.5;

    // Single reusable Cairo surface
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, canvas_w, canvas_h);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        om_svg_input_free(&input);
        return 1;
    }
    cairo_t* cr = cairo_create(surface);
    int stride = cairo_image_surface_get_stride(surface);
    const uint8_t* pixels = cairo_image_surface_get_data(surface);

    OmMemfdHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = OM_MEMFD_MAGIC;
    hdr.version = OM_MEMFD_VERSION;
    hdr.bg_r = theme.bg_deep.r;
    hdr.bg_g = theme.bg_deep.g;
    hdr.bg_b = theme.bg_deep.b;
    hdr.is_light = theme.is_light ? 1u : 0u;
    hdr.canvas_w = (uint32_t)canvas_w;
    hdr.canvas_h = (uint32_t)canvas_h;
    hdr.overscan = overscan;
    hdr.has_anim = has_anim ? 1u : 0u;
    hdr.has_parallax = has_parallax ? 1u : 0u;

    if (!om_write_all(memfd, &hdr, sizeof(hdr))) {
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        om_svg_input_free(&input);
        return 1;
    }

    uint32_t written_layers = 0;
    RsvgRectangle viewport = { 0.0, 0.0, iw, ih };

    OmLayerJob jobs[OM_MAX_LAYERS];
    memset(jobs, 0, sizeof(jobs));
    OmLayerPool pool;
    memset(&pool, 0, sizeof(pool));
    pthread_mutex_init(&pool.mu, NULL);
    pthread_cond_init(&pool.cv, NULL);
    pool.jobs = jobs;
    pool.specs = specs;
    pool.n = n_specs;
    pool.input = &input;
    pool.canvas_w = canvas_w;
    pool.canvas_h = canvas_h;
    pool.tx = tx;
    pool.ty = ty;
    pool.scale = scale;
    pool.viewport = viewport;
    // Slowest first, so no thread is left with a long layer at the end; the
    // writer still takes them in document order.
    for (int i = 0; i < n_specs; i++) {
        int at = i;
        while (at > 0 && specs[pool.order[at - 1]].cost < specs[i].cost) {
            pool.order[at] = pool.order[at - 1];
            at--;
        }
        pool.order[at] = i;
    }

    pthread_t workers[8];
    int n_workers = 0;
    for (int t = 1; t < om_layer_threads(n_specs); t++) {
        if (pthread_create(&workers[n_workers], NULL, om_layer_worker, &pool) == 0) n_workers++;
    }

    bool write_failed = false;
    for (int i = 0; i < n_specs && !write_failed; i++) {
        // This thread draws too, until the layer it writes next is drawn.
        pthread_mutex_lock(&pool.mu);
        while (jobs[i].state != 2 && !pool.failed) {
            if (pool.next < pool.n) {
                int j = pool.order[pool.next++];
                jobs[j].state = 1;
                pthread_mutex_unlock(&pool.mu);
                om_layer_job_draw(&pool, handle, cr, surface, j);
                pthread_mutex_lock(&pool.mu);
            } else {
                pthread_cond_wait(&pool.cv, &pool.mu);
            }
        }
        bool failed = pool.failed;
        pthread_mutex_unlock(&pool.mu);
        if (failed) {
            write_failed = true;
            break;
        }

        OmLayerJob* job = &jobs[i];
        if (!job->ok) continue;
        int min_x = job->min_x, max_x = job->max_x;
        int min_y = job->min_y, max_y = job->max_y;

        // Skip completely empty / transparent layers (including .only-light/.only-dark)
        if (max_x < min_x || max_y < min_y) continue;

        // The kept box stands in for the canvas: pixel (x, y) of the canvas
        // is at PX(x, y), for every (x, y) the code below looks at.
        size_t job_stride = (size_t)job->rw * 4u;
#define OM_JOB_PX(x, y) (job->px + (size_t)((y) - job->ry) * job_stride + (size_t)((x) - job->rx) * 4u)

        // A layer whose every texel is opaque can be drawn without blending.
        bool opaque = om_pixels_opaque(OM_JOB_PX(min_x, min_y),
                                       job_stride, (uint32_t)(max_x - min_x + 1), (uint32_t)(max_y - min_y + 1));

        // Pad by 2 px for clean GL_LINEAR filtering. Only the bottom layer
        // gives the padding up for being opaque: nothing shows under its edge.
        if (!(opaque && written_layers == 0)) {
            int tight_w = max_x - min_x, tight_h = max_y - min_y;
            min_x = min_x > 2 ? min_x - 2 : 0;
            min_y = min_y > 2 ? min_y - 2 : 0;
            max_x = max_x + 2 < canvas_w ? max_x + 2 : canvas_w - 1;
            max_y = max_y + 2 < canvas_h ? max_y + 2 : canvas_h - 1;
            if (max_x - min_x != tight_w || max_y - min_y != tight_h) opaque = false;
        }

        // Preserve full span along scrolling axes so GL_REPEAT wraps seamlessly
        if (specs[i].scroll_x != 0.0f && (min_x != 0 || max_x != canvas_w - 1)) {
            min_x = 0;
            max_x = canvas_w - 1;
            opaque = false;
        }
        if (specs[i].scroll_y != 0.0f && (min_y != 0 || max_y != canvas_h - 1)) {
            min_y = 0;
            max_y = canvas_h - 1;
            opaque = false;
        }

        uint32_t tw = (uint32_t)(max_x - min_x + 1);
        uint32_t th = (uint32_t)(max_y - min_y + 1);
        size_t row_bytes = (size_t)tw * 4u;
        const uint8_t* tex_px = OM_JOB_PX(min_x, min_y);
        uint64_t occ = OM_OCC_FULL, opq = OM_OCC_FULL;
        if (!opaque) om_pixels_cells(tex_px, job_stride, tw, th, &occ, &opq);
        occ = om_occ_finalize(occ, specs[i].scroll_x, specs[i].scroll_y, specs[i].shader);
        opq = om_opq_finalize(opq, specs[i].scroll_x, specs[i].scroll_y, specs[i].shader) & occ;

        OmMemfdLayer lh;
        memset(&lh, 0, sizeof(lh));
        lh.rect_x = (float)min_x / (float)canvas_w;
        lh.rect_y = (float)min_y / (float)canvas_h;
        lh.rect_w = (float)tw / (float)canvas_w;
        lh.rect_h = (float)th / (float)canvas_h;
        lh.tex_w = tw;
        lh.tex_h = th;
        lh.depth = specs[i].depth;
        lh.scroll_x = specs[i].scroll_x;
        lh.scroll_y = specs[i].scroll_y;
        lh.sway_amp = specs[i].sway_amp;
        lh.sway_hz = specs[i].sway_hz;
        lh.sway_phase = specs[i].sway_phase;
        lh.anchor = specs[i].anchor;
        lh.spin = specs[i].spin;
        lh.pulse_amp = specs[i].pulse_amp;
        lh.pulse_hz = specs[i].pulse_hz;
        lh.shader = specs[i].shader;
        lh.blend = specs[i].blend;
        lh.data_bytes = (uint32_t)(row_bytes * (size_t)th);
        lh.flags = opaque ? OM_LAYER_FLAG_OPAQUE : 0u;
        lh.occ_mask = occ;
        lh.opq_mask = opq;
        if (stats && (int)written_layers < max_stats) {
            OmLayerStat* st = &stats[written_layers];
            memset(st, 0, sizeof(*st));
            memcpy(st->id, specs[i].id, sizeof(st->id));
            st->id[sizeof(st->id) - 1] = '\0';
            st->tex_w = tw;
            st->tex_h = th;
            st->rect_x = lh.rect_x;
            st->rect_y = lh.rect_y;
            st->rect_w = lh.rect_w;
            st->rect_h = lh.rect_h;
            st->flags = lh.flags;
            st->occ_mask = occ;
            st->opq_mask = opq;
        }

        if (!om_write_all(memfd, &lh, sizeof(lh))) {
            write_failed = true;
            break;
        }
        for (int y = min_y; y <= max_y; y++) {
            if (!om_write_all(memfd, OM_JOB_PX(min_x, y), row_bytes)) {
                write_failed = true;
                break;
            }
        }
#undef OM_JOB_PX
        free(job->px);
        job->px = NULL;
        if (write_failed) break;
        written_layers++;
    }

    // On a failure the workers stop taking layers; the ones being drawn finish.
    pthread_mutex_lock(&pool.mu);
    pool.failed = true;
    pthread_mutex_unlock(&pool.mu);
    for (int t = 0; t < n_workers; t++) pthread_join(workers[t], NULL);
    for (int i = 0; i < n_specs; i++) free(jobs[i].px);
    pthread_cond_destroy(&pool.cv);
    pthread_mutex_destroy(&pool.mu);
    om_svg_input_free(&input);
    if (write_failed) {
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        return 1;
    }

    // Fallback: if the SVG had no extractable top-level groups (e.g. only <use> or weird structure),
    // render the full document as a single layer at depth 0.
    if (written_layers == 0 && n_specs == 0) {
        cairo_save(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        cairo_translate(cr, tx, ty);
        cairo_scale(cr, scale, scale);
        GError* err = NULL;
        gboolean ok = rsvg_handle_render_document(handle, cr, &viewport, &err);
        cairo_restore(cr);
        if (err) g_error_free(err);
        if (ok) {
            cairo_surface_flush(surface);
            OmMemfdLayer lh;
            memset(&lh, 0, sizeof(lh));
            lh.rect_x = 0.0f;
            lh.rect_y = 0.0f;
            lh.rect_w = 1.0f;
            lh.rect_h = 1.0f;
            lh.tex_w = (uint32_t)canvas_w;
            lh.tex_h = (uint32_t)canvas_h;
            lh.data_bytes = (uint32_t)((size_t)canvas_w * (size_t)canvas_h * 4u);
            lh.flags = om_pixels_opaque(pixels, (size_t)stride, lh.tex_w, lh.tex_h) ? OM_LAYER_FLAG_OPAQUE : 0u;
            lh.occ_mask = lh.opq_mask = OM_OCC_FULL;
            if (!(lh.flags & OM_LAYER_FLAG_OPAQUE)) {
                om_pixels_cells(pixels, (size_t)stride, lh.tex_w, lh.tex_h, &lh.occ_mask, &lh.opq_mask);
            }
            if (stats && max_stats > 0) {
                memset(&stats[0], 0, sizeof(stats[0]));
                snprintf(stats[0].id, sizeof(stats[0].id), "(document)");
                stats[0].tex_w = lh.tex_w;
                stats[0].tex_h = lh.tex_h;
                stats[0].rect_w = 1.0f;
                stats[0].rect_h = 1.0f;
                stats[0].flags = lh.flags;
                stats[0].occ_mask = lh.occ_mask;
                stats[0].opq_mask = lh.opq_mask;
            }
            if (om_write_all(memfd, &lh, sizeof(lh))) {
                for (int y = 0; y < canvas_h; y++) {
                    if (!om_write_all(memfd, pixels + (size_t)y * (size_t)stride, (size_t)canvas_w * 4u)) {
                        break;
                    }
                }
                written_layers = 1;
            }
        }
    }

    hdr.num_layers = written_layers;
    if (pwrite(memfd, &hdr, sizeof(hdr), 0) != (ssize_t)sizeof(hdr)) {
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        return 1;
    }

    if (out_stats) *out_stats = (int)written_layers < max_stats ? (int)written_layers : max_stats;

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    if (use_cache) om_layer_cache_store(cache_dir, &key, memfd);
    return 0;
}

static inline int om_rasterize_to_memfd_stats(int memfd, const char* scene_path,
                                              int phys_w, int phys_h,
                                              bool on_battery, bool is_preview,
                                              const char* auto_poster_path,
                                              OmLayerStat* stats, int max_stats, int* out_stats) {
    return om_rasterize_to_memfd_impl(memfd, scene_path, phys_w, phys_h, on_battery, is_preview,
                                      auto_poster_path, stats, max_stats, out_stats, NULL, NULL);
}

// The background's rasterization, through the layer cache in cache_dir, with
// an optional pre-snapshotted code digest (so concurrent dlopen in a still
// worker thread cannot perturb the cache key between runs, #121).
static inline int om_rasterize_to_memfd_cached_code(int memfd, const char* scene_path,
                                                    int phys_w, int phys_h,
                                                    bool on_battery, bool is_preview,
                                                    const char* auto_poster_path,
                                                    const char* cache_dir,
                                                    const OmLayerKey* code_digest) {
    return om_rasterize_to_memfd_impl(memfd, scene_path, phys_w, phys_h, on_battery, is_preview,
                                      auto_poster_path, NULL, 0, NULL, cache_dir, code_digest);
}

static inline int om_rasterize_to_memfd_cached(int memfd, const char* scene_path,
                                               int phys_w, int phys_h,
                                               bool on_battery, bool is_preview,
                                               const char* auto_poster_path,
                                               const char* cache_dir) {
    return om_rasterize_to_memfd_cached_code(memfd, scene_path, phys_w, phys_h, on_battery, is_preview,
                                             auto_poster_path, cache_dir, NULL);
}

static inline int om_rasterize_to_memfd_child(int memfd, const char* scene_path,
                                              int phys_w, int phys_h,
                                              bool on_battery, bool is_preview,
                                              const char* auto_poster_path) {
    return om_rasterize_to_memfd_stats(memfd, scene_path, phys_w, phys_h, on_battery, is_preview,
                                       auto_poster_path, NULL, 0, NULL);
}

// --check: what the renderer will draw of each layer, from a rasterization at
// 1280x720 thrown away right after. One line a layer and a total, on `out`.
static inline int om_svg_print_coverage(const char* scene_path, FILE* out) {
    int fd = memfd_create("omarchy-svg-check", MFD_CLOEXEC);
    if (fd < 0) return 1;

    OmLayerStat stats[OM_MAX_LAYERS];
    int n = 0;
    int rc = om_rasterize_to_memfd_stats(fd, scene_path, 1280, 720, false, false, "", stats, OM_MAX_LAYERS, &n);
    close(fd);
    if (rc != 0) return rc;

    const int total_cells = OM_OCC_GRID * OM_OCC_GRID;
    double drawn_area = 0.0, full_area = 0.0, unblended_area = 0.0;
    int drawn_cells = 0, opaque_cells = 0;
    for (int i = 0; i < n; i++) {
        const OmLayerStat* st = &stats[i];
        int cells = om_popcount64(st->occ_mask);
        uint64_t unblended = om_opq_drawn(st->occ_mask, st->opq_mask);
        int solid = om_popcount64(unblended);
        uint8_t starts[32], lengths[32];
        int runs = om_occ_runs(unblended, starts, lengths) +
                   om_occ_runs(st->occ_mask & ~unblended, starts, lengths);
        double area = (double)st->rect_w * (double)st->rect_h;
        full_area += area;
        drawn_area += area * (double)cells / (double)total_cells;
        unblended_area += area * (double)solid / (double)total_cells;
        drawn_cells += cells;
        opaque_cells += solid;
        fprintf(out, "layer %d %s: rect %.3f,%.3f %.3fx%.3f tex %ux%u %s cells %d/%d (%.1f%% culled) unblended %d/%d draws %d occ 0x%016llx opq 0x%016llx\n",
                i, st->id, st->rect_x, st->rect_y, st->rect_w, st->rect_h, st->tex_w, st->tex_h,
                (st->flags & OM_LAYER_FLAG_OPAQUE) ? "opaque" : "blended",
                cells, total_cells, 100.0 * (double)(total_cells - cells) / (double)total_cells,
                solid, cells, runs,
                (unsigned long long)st->occ_mask, (unsigned long long)st->opq_mask);
    }
    bool l0_opaque = n > 0 && (stats[0].flags & OM_LAYER_FLAG_OPAQUE);
    bool l0_full = n > 0 && stats[0].rect_x <= 0.0f && stats[0].rect_y <= 0.0f &&
                   stats[0].rect_x + stats[0].rect_w >= 1.0f && stats[0].rect_y + stats[0].rect_h >= 1.0f;
    fprintf(out, "coverage: %d layers, cells %d/%d drawn (%.1f%% culled), fill %.2fx -> %.2fx of the screen (%.1f%% less), "
                 "unblended %.2fx (%.1f%% of what is drawn), layer0 %s%s unblended cells %d/%d\n",
            n, drawn_cells, n * total_cells,
            n > 0 ? 100.0 * (double)(n * total_cells - drawn_cells) / (double)(n * total_cells) : 0.0,
            full_area, drawn_area, full_area > 0.0 ? 100.0 * (1.0 - drawn_area / full_area) : 0.0,
            unblended_area, drawn_area > 0.0 ? 100.0 * unblended_area / drawn_area : 0.0,
            l0_opaque ? "opaque" : "blended", l0_full ? " full-rect" : " partial-rect",
            n > 0 ? om_popcount64(om_opq_drawn(stats[0].occ_mask, stats[0].opq_mask)) : 0,
            n > 0 ? om_popcount64(stats[0].occ_mask) : 0);
    (void)opaque_cells;
    return 0;
}

#endif
