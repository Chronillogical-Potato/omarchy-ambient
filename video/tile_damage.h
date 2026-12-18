// Content damage for video backgrounds.
//
// Most video wallpapers change a small part of the picture from one frame to
// the next: a character moves, the backdrop holds still. The compositor
// redraws (and re-blurs, under a translucent bar) whatever a commit damages,
// so damaging only what changed saves most of the composition work on a
// machine where that work, not the decode, is the cost.
//
// Which tiles of a frame differ from the frame before is found once per file,
// by an idle-priority child that decodes it in software, and kept in a small
// map beside the video cache. H.264, HEVC, VP9 and AV1 decoding is bit exact,
// so a tile the software decoder finds equal is equal in the hardware
// decoder's frames as well: the picture on screen is the same pixel for pixel.
//
// Pure helpers here; the child and the file I/O are in omarchy-ambient-vdirect.c.

#ifndef OMARCHY_AMBIENT_TILE_DAMAGE_H
#define OMARCHY_AMBIENT_TILE_DAMAGE_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "vdirect_util.h"

#define OM_TD_MAGIC "OMVTD1\n"
#define OM_TD_MAGIC_LEN 7
#define OM_TD_TILE 64
// More frames than this (25 minutes at 24 fps) are not mapped.
#define OM_TD_MAX_FRAMES 36000
// Buffer pixels added around each changed tile: a scaled picture is sampled
// bilinearly, so a changed pixel also moves its neighbours on screen.
#define OM_TD_MARGIN 2
// Damage that would take more rectangles than this is sent whole instead.
#define OM_TD_MAX_RECTS 64
// At most this many rectangles go to the compositor (om_td_coalesce).
#define OM_TD_SEND_RECTS 8
// Damage covering more of the picture than this is sent whole. Measured on an
// Ivy Bridge HD 4000 (theme loops, 1080p): partial damage over half the
// picture cost the compositor as much as or more than whole frames; under a
// fifth it saved up to a watt.
#define OM_TD_FULL_SHARE 0.35
// Pictures with more tiles than this (beyond 8K DCI: 8192x4320 = 8704 tiles) are not mapped.
#define OM_TD_MAX_TILES 16384

// What one step of a loop (frame k - 1 to frame k) damages, worked out once:
// a loop shows the same steps over and over. n as content damage gives it.
#define OM_TD_STEP_UNKNOWN (-2)
typedef struct {
    int8_t n;  // OM_TD_STEP_UNKNOWN, -1 whole frame, 0 nothing, or rectangles in r
    OmVdIRect r[OM_TD_SEND_RECTS];
} OmTdStep;

typedef struct {
    int w, h;       // the decoded picture (cropped), in pixels
    int tile;       // tile edge, in pixels
    int tx, ty;     // tiles across and down
    int n;          // frames
    double* pts;    // presentation time of each frame, seconds, ascending
    uint8_t* bits;  // n bitsets of tx * ty: tile i of frame k differs from frame k - 1
                    // (frame 0 from the last frame, which a loop shows before it)
} OmTd;

static inline size_t om_td_frame_bytes(int tx, int ty) {
    return (size_t)(tx * ty + 7) / 8;
}

static inline bool om_td_bit(const uint8_t* bits, int i) {
    return (bits[i >> 3] >> (i & 7)) & 1;
}

static inline void om_td_set(uint8_t* bits, int i) {
    bits[i >> 3] |= (uint8_t)(1u << (i & 7));
}

static inline void om_td_free(OmTd* t) {
    free(t->pts);
    free(t->bits);
    memset(t, 0, sizeof(*t));
}

// The frame shown at `raw` seconds: the one whose time is nearest, within
// half a frame. -1 when none is (a different file, a seek past the end).
static inline int om_td_index(const OmTd* t, double raw) {
    if (!t || t->n <= 0 || !t->pts) return -1;
    int lo = 0, hi = t->n - 1;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (t->pts[mid] < raw) lo = mid + 1;
        else hi = mid;
    }
    int best = lo;
    if (lo > 0 && fabs(t->pts[lo - 1] - raw) < fabs(t->pts[lo] - raw)) best = lo - 1;
    double gap = t->n > 1 ? (t->pts[t->n - 1] - t->pts[0]) / (t->n - 1) : 0.04;
    if (gap <= 0) gap = 0.04;
    return fabs(t->pts[best] - raw) <= gap * 0.5 ? best : -1;
}

// What changed going from frame `from` to frame `to`, which comes after it in
// the same pass: the tiles of frames from + 1 .. to, ORed into `out`. False
// when that is unknown or not worth knowing, and the whole picture is to be
// damaged: no frame before, the same frame again, or a step back (the loop
// started over, a seek), so each pass begins with one whole frame.
static inline bool om_td_union(const OmTd* t, int from, int to, uint8_t* out) {
    if (!t || from < 0 || to < 0 || from >= t->n || to >= t->n || to <= from) return false;
    size_t fb = om_td_frame_bytes(t->tx, t->ty);
    memset(out, 0, fb);
    for (int k = from + 1; k <= to; k++) {
        const uint8_t* b = t->bits + (size_t)k * fb;
        for (size_t i = 0; i < fb; i++) out[i] |= b[i];
    }
    return true;
}

static inline bool om_td_any(const uint8_t* bits, int tx, int ty) {
    size_t fb = om_td_frame_bytes(tx, ty);
    for (size_t i = 0; i < fb; i++)
        if (bits[i]) return true;
    return false;
}

// The share of the picture the changed tiles cover (edge tiles clipped). The
// rectangles made from them cover at least as much once scaled, grown and
// merged, so a share over OM_TD_FULL_SHARE settles on whole-frame damage
// before any rectangle is made.
static inline double om_td_share(const OmTd* t, const uint8_t* bits) {
    if (!t || t->w <= 0 || t->h <= 0) return 1.0;
    int64_t area = 0;
    int last_w = t->w - (t->tx - 1) * t->tile, last_h = t->h - (t->ty - 1) * t->tile;
    for (int j = 0; j < t->ty; j++) {
        int th = j == t->ty - 1 ? last_h : t->tile;
        for (int i = 0; i < t->tx; i++)
            if (om_td_bit(bits, j * t->tx + i)) area += (int64_t)(i == t->tx - 1 ? last_w : t->tile) * th;
    }
    return (double)area / ((double)t->w * (double)t->h);
}

// The changed tiles as buffer rectangles: runs along each tile row, merged
// with the run of the row above when they span the same columns, mapped from
// picture pixels into `content` (where the picture sits in the buffer), grown
// by `margin` and clipped to `content`. The count, or -1 when more than `max`
// would be needed.
static inline int om_td_rects(const OmTd* t, const uint8_t* bits, OmVdRect content, int margin, OmVdIRect* out, int max) {
    if (!t || t->w <= 0 || t->h <= 0 || content.w <= 0 || content.h <= 0) return -1;
    double sx = content.w / (double)t->w, sy = content.h / (double)t->h;
    int cx1 = (int)floor(content.x), cy1 = (int)floor(content.y);
    int cx2 = (int)ceil(content.x + content.w), cy2 = (int)ceil(content.y + content.h);
    int count = 0;
    // Runs of the previous tile row, to merge into: [first, last] column and rect index.
    int prev_first[OM_TD_MAX_RECTS], prev_last[OM_TD_MAX_RECTS], prev_rect[OM_TD_MAX_RECTS], prev_n = 0;
    for (int j = 0; j < t->ty; j++) {
        int cur_first[OM_TD_MAX_RECTS], cur_last[OM_TD_MAX_RECTS], cur_rect[OM_TD_MAX_RECTS], cur_n = 0;
        for (int i = 0; i < t->tx; i++) {
            if (!om_td_bit(bits, j * t->tx + i)) continue;
            int first = i;
            while (i + 1 < t->tx && om_td_bit(bits, j * t->tx + i + 1)) i++;
            int last = i;
            double px1 = first * t->tile, px2 = (last + 1) * t->tile;
            double py1 = j * t->tile, py2 = (j + 1) * t->tile;
            if (px2 > t->w) px2 = t->w;
            if (py2 > t->h) py2 = t->h;
            int x1 = (int)floor(content.x + px1 * sx) - margin, x2 = (int)ceil(content.x + px2 * sx) + margin;
            int y1 = (int)floor(content.y + py1 * sy) - margin, y2 = (int)ceil(content.y + py2 * sy) + margin;
            if (x1 < cx1) x1 = cx1;
            if (y1 < cy1) y1 = cy1;
            if (x2 > cx2) x2 = cx2;
            if (y2 > cy2) y2 = cy2;
            if (x2 <= x1 || y2 <= y1) continue;
            int merged = -1;
            for (int p = 0; p < prev_n; p++) {
                if (prev_first[p] == first && prev_last[p] == last) {
                    merged = prev_rect[p];
                    break;
                }
            }
            if (cur_n >= OM_TD_MAX_RECTS) return -1;
            if (merged >= 0) {
                OmVdIRect* r = &out[merged];
                int bottom = y2 > r->y + r->h ? y2 : r->y + r->h;
                r->h = bottom - r->y;
                cur_rect[cur_n] = merged;
            } else {
                if (count >= max) return -1;
                out[count] = (OmVdIRect){ x1, y1, x2 - x1, y2 - y1 };
                cur_rect[cur_n] = count++;
            }
            cur_first[cur_n] = first;
            cur_last[cur_n] = last;
            cur_n++;
        }
        memcpy(prev_first, cur_first, sizeof(int) * (size_t)cur_n);
        memcpy(prev_last, cur_last, sizeof(int) * (size_t)cur_n);
        memcpy(prev_rect, cur_rect, sizeof(int) * (size_t)cur_n);
        prev_n = cur_n;
    }
    return count;
}

static inline OmVdIRect om_td_bbox(OmVdIRect a, OmVdIRect b) {
    int x1 = a.x < b.x ? a.x : b.x, y1 = a.y < b.y ? a.y : b.y;
    int x2 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int y2 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (OmVdIRect){ x1, y1, x2 - x1, y2 - y1 };
}

static inline int64_t om_td_grow(OmVdIRect a, OmVdIRect b) {
    OmVdIRect u = om_td_bbox(a, b);
    return (int64_t)u.w * u.h - (int64_t)a.w * a.h - (int64_t)b.w * b.h;
}

// Fewer, larger rectangles: the compositor pays for each rectangle it is
// given (region work and a draw per rectangle and element, blur included), so
// past `max` the two whose bounding box adds the least area are merged (the
// first such pair in (i, j) order on a tie), until `max` are left. What each
// pair would add is kept between merges; a merge recomputes only the pairs of
// the two slots it changed. Returns the new count.
static inline int om_td_coalesce(OmVdIRect* r, int n, int max) {
    if (max < 1) max = 1;
    if (n <= max) return n;
    if (n > OM_TD_MAX_RECTS) {  // more than the table holds: one box covers them all
        for (int i = 1; i < n; i++) r[0] = om_td_bbox(r[0], r[i]);
        return 1;
    }
    int64_t grow[OM_TD_MAX_RECTS][OM_TD_MAX_RECTS];
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) grow[i][j] = om_td_grow(r[i], r[j]);
    while (n > max) {
        int bi = 0, bj = 1;
        int64_t best = INT64_MAX;
        for (int i = 0; i < n; i++) {
            const int64_t* row = grow[i];
            for (int j = i + 1; j < n; j++)
                if (row[j] < best) best = row[j], bi = i, bj = j;
        }
        r[bi] = om_td_bbox(r[bi], r[bj]);
        r[bj] = r[--n];
        for (int k = 0; k < n; k++) {
            if (k != bi) {
                int64_t g = om_td_grow(r[k < bi ? k : bi], r[k < bi ? bi : k]);
                if (k < bi) grow[k][bi] = g;
                else grow[bi][k] = g;
            }
            if (bj < n && k != bj) {
                int64_t g = om_td_grow(r[k < bj ? k : bj], r[k < bj ? bj : k]);
                if (k < bj) grow[k][bj] = g;
                else grow[bj][k] = g;
            }
        }
    }
    return n;
}

// The area the rectangles cover, overlaps counted twice (an upper bound).
static inline double om_td_area(const OmVdIRect* r, int n) {
    double a = 0;
    for (int i = 0; i < n; i++) a += (double)r[i].w * (double)r[i].h;
    return a;
}

// The intersection of a and b, false when empty.
static inline bool om_td_clip(OmVdIRect a, OmVdIRect b, OmVdIRect* out) {
    int x1 = a.x > b.x ? a.x : b.x, y1 = a.y > b.y ? a.y : b.y;
    int x2 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int y2 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    if (x2 <= x1 || y2 <= y1) return false;
    *out = (OmVdIRect){ x1, y1, x2 - x1, y2 - y1 };
    return true;
}

// FNV-1a, for the map's file name: the video's path, size and mtime.
static inline uint64_t om_td_fnv(uint64_t h, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

#endif
