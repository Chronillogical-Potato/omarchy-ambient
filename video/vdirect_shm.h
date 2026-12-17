#ifndef OMARCHY_AMBIENT_VDIRECT_SHM_H
#define OMARCHY_AMBIENT_VDIRECT_SHM_H

// Path D of omarchy-ambient-vdirect: software-decoded frames converted with
// swscale into a two-slot ring of wl_shm buffers. No EGL, no GLES, no
// /dev/dri and no /dev/nvidia*: what plays a muted clip on NVIDIA machines,
// machines without VAAPI, codecs VAAPI lacks (GIF), and wherever Paths A-C
// failed.
//
// Backgrounds convert into opaque XRGB8888 (AV_PIX_FMT_BGR0) at the largest
// output's cover-preserving size (om_vd_shm_target), the viewport crops and
// scales the rest. The selector's preview converts the cover-cropped picture
// into ARGB8888 (AV_PIX_FMT_BGRA) at the box's own size and masks it to the
// slanted parallelogram (om_vd_skew_span), premultiplied as wl_shm expects.
//
// Needs memfd_create: include after defining _GNU_SOURCE.

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <libavutil/frame.h>
#include <libavutil/pixdesc.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
#include <wayland-client.h>

#include "vdirect_util.h"

#define OM_VD_SHM_SLOTS 2

// ------------------------------------------------------------------ The ring

typedef struct {
    int fd;
    uint8_t* map;
    size_t slot_size, map_size;
    struct wl_shm_pool* pool;
    struct wl_buffer* buf[OM_VD_SHM_SLOTS];
    bool busy[OM_VD_SHM_SLOTS];     // attached and not released yet
    double since[OM_VD_SHM_SLOTS];  // when it was last attached (LRU)
    int w, h, stride;
    bool alpha;                     // ARGB8888 (the preview) rather than XRGB8888
} OmVdShmRing;

static inline void om_vd_shm_ring_zero(OmVdShmRing* r) {
    memset(r, 0, sizeof(*r));
    r->fd = -1;
}

static inline bool om_vd_shm_ring_ready(const OmVdShmRing* r) {
    return r->buf[0] != NULL;
}

// The slot to convert the next frame into: free (released) and not the one
// on screen, the one used longest ago first, so a buffer the compositor gave
// back a moment ago is not written while it may still be read. -1: both
// are held (the caller waits for a release).
static inline int om_vd_shm_ring_pick(const OmVdShmRing* r, const void* current) {
    bool cur[OM_VD_SHM_SLOTS];
    for (int i = 0; i < OM_VD_SHM_SLOTS; i++) cur[i] = r->buf[i] && (const void*)r->buf[i] == current;
    return om_vd_lru_free_slot(r->busy, r->since, cur, OM_VD_SHM_SLOTS);
}

static inline void om_vd_shm_ring_mark(OmVdShmRing* r, int slot, double now) {
    if (slot < 0 || slot >= OM_VD_SHM_SLOTS) return;
    r->busy[slot] = true;
    r->since[slot] = now;
}

// A wl_buffer.release: true when the buffer is one of the ring's.
static inline bool om_vd_shm_ring_release(OmVdShmRing* r, const struct wl_buffer* b) {
    for (int i = 0; i < OM_VD_SHM_SLOTS; i++) {
        if (b && r->buf[i] == b) {
            r->busy[i] = false;
            return true;
        }
    }
    return false;
}

// A held slot past `timeout` seconds (an output that went dark and never
// released it) is free again, except the one on screen.
static inline int om_vd_shm_ring_expire(OmVdShmRing* r, double now, double timeout, const void* current) {
    int n = 0;
    for (int i = 0; i < OM_VD_SHM_SLOTS; i++) {
        if (r->busy[i] && (const void*)r->buf[i] != current && now - r->since[i] > timeout) {
            r->busy[i] = false;
            n++;
        }
    }
    return n;
}

static inline uint8_t* om_vd_shm_ring_pixels(const OmVdShmRing* r, int slot) {
    if (!r->map || slot < 0 || slot >= OM_VD_SHM_SLOTS) return NULL;
    return r->map + (size_t)slot * r->slot_size;
}

// Two w x h buffers in one memfd. `listener` gets each buffer's release.
static inline bool om_vd_shm_ring_init(OmVdShmRing* r, struct wl_shm* shm, int w, int h, bool alpha,
                                       const struct wl_buffer_listener* listener, void* ud) {
    om_vd_shm_ring_zero(r);
    if (!shm || w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
    r->w = w;
    r->h = h;
    r->stride = w * 4;
    r->alpha = alpha;
    r->slot_size = (size_t)r->stride * (size_t)h;
    r->map_size = r->slot_size * OM_VD_SHM_SLOTS;
    if (r->map_size > (size_t)INT32_MAX) return false;
    r->fd = memfd_create("omarchy-ambient-vdirect-shm", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (r->fd < 0) return false;
    if (ftruncate(r->fd, (off_t)r->map_size) != 0) {
        close(r->fd);
        r->fd = -1;
        return false;
    }
    void* m = mmap(NULL, r->map_size, PROT_READ | PROT_WRITE, MAP_SHARED, r->fd, 0);
    if (m == MAP_FAILED) {
        close(r->fd);
        r->fd = -1;
        return false;
    }
    r->map = m;
    r->pool = wl_shm_create_pool(shm, r->fd, (int32_t)r->map_size);
    for (int i = 0; i < OM_VD_SHM_SLOTS; i++) {
        r->buf[i] = wl_shm_pool_create_buffer(r->pool, (int32_t)((size_t)i * r->slot_size), w, h, r->stride,
                                              alpha ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
        if (listener) wl_buffer_add_listener(r->buf[i], listener, ud);
    }
    // The pool's own fd is the compositor's from here: ours goes.
    close(r->fd);
    r->fd = -1;
    return true;
}

// keep(buffer, ud): the buffer is still on some surface; the caller takes it
// over (an orphan destroyed when the compositor lets it go) and true is
// returned; otherwise it is destroyed here. The mapping goes either way:
// the compositor holds its own.
static inline void om_vd_shm_ring_destroy(OmVdShmRing* r, bool (*keep)(struct wl_buffer*, void*), void* ud) {
    for (int i = 0; i < OM_VD_SHM_SLOTS; i++) {
        if (!r->buf[i]) continue;
        if (!(keep && keep(r->buf[i], ud))) wl_buffer_destroy(r->buf[i]);
        r->buf[i] = NULL;
    }
    if (r->pool) wl_shm_pool_destroy(r->pool);
    if (r->map) munmap(r->map, r->map_size);
    if (r->fd >= 0) close(r->fd);
    om_vd_shm_ring_zero(r);
}

// ------------------------------------------------------------------ Conversion

typedef struct {
    struct SwsContext* sws;
    int cs, range;           // the colour details last set on sws (-1: none yet)
    // What sws was made for: sws_getCachedContext may free a context and get
    // a new one at the same address, so a pointer compare cannot tell.
    int sw, sh, sfmt, dw, dh, dfmt;
    // The preview mask, per row: [full_l, full_r) fully covered, edges soft.
    float* row_l;
    float* row_r;
    int mask_w, mask_h;
    float mask_skew, mask_inset;
} OmVdShmConv;

static inline void om_vd_shm_conv_init(OmVdShmConv* c) {
    memset(c, 0, sizeof(*c));
    c->cs = c->range = -1;
}

static inline void om_vd_shm_conv_free(OmVdShmConv* c) {
    if (c->sws) sws_freeContext(c->sws);
    av_free(c->row_l);
    av_free(c->row_r);
    om_vd_shm_conv_init(c);
}

// swscale's coefficient table of a frame's matrix (unspecified: by height).
static inline int om_vd_shm_sws_cs(int colorspace, int height) {
    switch (om_vd_resolve_colorspace(colorspace, height)) {
        case OM_VD_COL_SPC_BT470BG:
        case OM_VD_COL_SPC_SMPTE170M: return SWS_CS_ITU601;
        case OM_VD_COL_SPC_BT2020_NCL:
        case OM_VD_COL_SPC_BT2020_CL: return SWS_CS_BT2020;
        default: return SWS_CS_ITU709;
    }
}

static inline bool om_vd_shm_full_range(enum AVPixelFormat fmt, int color_range) {
    return color_range == AVCOL_RANGE_JPEG || fmt == AV_PIX_FMT_YUVJ420P || fmt == AV_PIX_FMT_YUVJ422P ||
           fmt == AV_PIX_FMT_YUVJ444P || fmt == AV_PIX_FMT_YUVJ440P;
}

// Plane pointers of fmt offset to (cx, cy): the crop is a pointer offset by
// each plane's step and subsampling.
static inline bool om_vd_shm_crop_planes(const AVFrame* f, int cx, int cy, const uint8_t* out[4]) {
    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get((enum AVPixelFormat)f->format);
    if (!desc) return false;
    for (int i = 0; i < 4; i++) {
        out[i] = f->data[i];
        if (!f->data[i]) continue;
        if (desc->flags & AV_PIX_FMT_FLAG_PAL && i == 1) continue;  // the palette, not pixels
        int step = 1, sx = 0, sy = 0;
        for (int k = 0; k < desc->nb_components; k++) {
            if (desc->comp[k].plane != i) continue;
            step = desc->comp[k].step;
            bool chroma = (k == 1 || k == 2) && !(desc->flags & AV_PIX_FMT_FLAG_RGB);
            sx = chroma ? desc->log2_chroma_w : 0;
            sy = chroma ? desc->log2_chroma_h : 0;
            break;
        }
        out[i] = f->data[i] + (size_t)(cy >> sy) * (size_t)f->linesize[i] + (size_t)(cx >> sx) * (size_t)step;
    }
    return true;
}

// The preview's mask table for a w x h box: rebuilt only when it changes.
static inline bool om_vd_shm_mask_prepare(OmVdShmConv* c, int w, int h, float skew, float inset) {
    if (c->row_l && c->mask_w == w && c->mask_h == h && c->mask_skew == skew && c->mask_inset == inset) return true;
    av_free(c->row_l);
    av_free(c->row_r);
    c->row_l = av_malloc_array((size_t)h, sizeof(float));
    c->row_r = av_malloc_array((size_t)h, sizeof(float));
    if (!c->row_l || !c->row_r) {
        av_free(c->row_l);
        av_free(c->row_r);
        c->row_l = c->row_r = NULL;
        return false;
    }
    for (int y = 0; y < h; y++) {
        float l = 0, r = 0;
        if (!om_vd_skew_span(y, h, w, skew, inset, &l, &r)) l = r = -1.0f;
        c->row_l[y] = l;
        c->row_r[y] = r;
    }
    c->mask_w = w;
    c->mask_h = h;
    c->mask_skew = skew;
    c->mask_inset = inset;
    return true;
}

// Premultiplied BGRA masked to the slanted box: pixels outside go to
// transparent black, the soft edges are scaled by their coverage.
static inline void om_vd_shm_apply_mask(const OmVdShmConv* c, uint8_t* px, int stride, int w, int h, bool src_alpha) {
    for (int y = 0; y < h; y++) {
        uint8_t* row = px + (size_t)y * (size_t)stride;
        float l = c->row_l[y], r = c->row_r[y];
        bool vis_row = r > l;
        float vy = vis_row ? om_vd_skew_alpha((int)((l + r) * 0.5f), y, w, h, c->mask_skew, c->mask_inset) : 0.0f;
        if (!vis_row || vy <= 0.0f) {
            memset(row, 0, (size_t)w * 4);
            continue;
        }
        int full_l = (int)ceilf(l + 0.75f), full_r = (int)floorf(r - 0.75f);
        if (full_l < 0) full_l = 0;
        if (full_r > w) full_r = w;
        for (int x = 0; x < w; x++) {
            uint8_t* p = row + (size_t)x * 4;
            float a = (x >= full_l && x < full_r && vy >= 1.0f) ? 1.0f : om_vd_skew_alpha(x, y, w, h, c->mask_skew, c->mask_inset);
            if (src_alpha) a *= (float)p[3] / 255.0f;
            if (a >= 1.0f) {
                p[3] = 255;
                continue;
            }
            if (a <= 0.0f) {
                p[0] = p[1] = p[2] = p[3] = 0;
                continue;
            }
            p[0] = (uint8_t)((float)p[0] * a + 0.5f);
            p[1] = (uint8_t)((float)p[1] * a + 0.5f);
            p[2] = (uint8_t)((float)p[2] * a + 0.5f);
            p[3] = (uint8_t)(255.0f * a + 0.5f);
        }
    }
}

// Converts the `crop` part of a software-decoded frame (YUV420P, YUVJ420P,
// NV12, P010, RGBA, BGRA, PAL8...) into a dw x dh BGR0 (or, with alpha,
// premultiplied and masked BGRA) image at dst. False, and nothing written
// worth showing, when swscale refused.
static inline bool om_vd_shm_convert(OmVdShmConv* c, const AVFrame* f, OmVdRect crop, uint8_t* dst, int dst_stride,
                                     int dw, int dh, bool alpha, float skew, float inset) {
    if (!f || !dst || dw <= 0 || dh <= 0 || f->width <= 0 || f->height <= 0) return false;
    int cx = (int)crop.x & ~1, cy = (int)crop.y & ~1;
    int cw = (int)crop.w, ch = (int)crop.h;
    if (cw < 1 || ch < 1 || cx < 0 || cy < 0) return false;
    if (cx + cw > f->width) cw = f->width - cx;
    if (cy + ch > f->height) ch = f->height - cy;
    if (cw < 1 || ch < 1) return false;
    enum AVPixelFormat sfmt = (enum AVPixelFormat)f->format;
    const uint8_t* src[4];
    if (!om_vd_shm_crop_planes(f, cx, cy, src)) return false;
    enum AVPixelFormat dfmt = alpha ? AV_PIX_FMT_BGRA : AV_PIX_FMT_BGR0;
    bool same = c->sws && c->sw == cw && c->sh == ch && c->sfmt == (int)sfmt && c->dw == dw && c->dh == dh &&
                c->dfmt == (int)dfmt;
    c->sws = sws_getCachedContext(c->sws, cw, ch, sfmt, dw, dh, dfmt, SWS_BILINEAR, NULL, NULL, NULL);
    if (!c->sws) return false;
    if (!same) {
        // A new context starts from swscale's defaults (BT.601): set ours again.
        c->cs = c->range = -1;
        c->sw = cw;
        c->sh = ch;
        c->sfmt = (int)sfmt;
        c->dw = dw;
        c->dh = dh;
        c->dfmt = (int)dfmt;
    }
    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(sfmt);
    bool yuv = desc && !(desc->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL)) && desc->nb_components >= 3;
    if (yuv) {
        int cs = om_vd_shm_sws_cs((int)f->colorspace, f->height);
        int range = om_vd_shm_full_range(sfmt, (int)f->color_range) ? 1 : 0;
        if (cs != c->cs || range != c->range) {
            sws_setColorspaceDetails(c->sws, sws_getCoefficients(cs), range, sws_getCoefficients(SWS_CS_DEFAULT), 1, 0,
                                     1 << 16, 1 << 16);
            c->cs = cs;
            c->range = range;
        }
    }
    uint8_t* dsts[4] = { dst, NULL, NULL, NULL };
    int dstr[4] = { dst_stride, 0, 0, 0 };
    if (sws_scale(c->sws, src, f->linesize, 0, ch, dsts, dstr) <= 0) return false;
    if (alpha) {
        bool src_alpha = desc && (desc->flags & AV_PIX_FMT_FLAG_ALPHA);
        if (!om_vd_shm_mask_prepare(c, dw, dh, skew, inset)) return false;
        om_vd_shm_apply_mask(c, dst, dst_stride, dw, dh, src_alpha);
    }
    return true;
}

#endif  // OMARCHY_AMBIENT_VDIRECT_SHM_H
