#pragma once

// The selector's F over what this project does not draw itself (a video the
// compositor takes straight from the decoder, an emulator): the same "FPS nn"
// box as svg/fps_hud.h, on a sub-surface of its own, so the picture under it is
// never touched. Nothing exists while show-fps is absent.

#include "../svg/fps_text.h"

#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#define OM_FPS_LABEL_DOT 4  // buffer pixels, at buffer scale 2

typedef struct {
    char flag[512];
    double looked, since;
    int frames;
    int shown;  // -1 => "--"
    int logical_h;
    bool on;
    struct wl_surface* surface;
    struct wl_subsurface* sub;
    struct wl_buffer* buf[2];  // taken in turns, each on screen for half a second at least
    uint32_t* px[2];
    int turn;
} OmFpsLabel;

#define OM_FPS_LABEL_STRIDE (OM_FPS_TEXT_W * OM_FPS_LABEL_DOT)
#define OM_FPS_LABEL_BYTES ((size_t)OM_FPS_LABEL_STRIDE * OM_FPS_TEXT_H * OM_FPS_LABEL_DOT * 4)

static inline void om_fps_label_drop(OmFpsLabel* l) {
    for (int i = 0; i < 2; i++) {
        if (l->buf[i]) wl_buffer_destroy(l->buf[i]);
        if (l->px[i]) munmap(l->px[i], OM_FPS_LABEL_BYTES);
        l->buf[i] = NULL;
        l->px[i] = NULL;
    }
    if (l->sub) wl_subsurface_destroy(l->sub);
    if (l->surface) wl_surface_destroy(l->surface);
    l->sub = NULL;
    l->surface = NULL;
    l->logical_h = 0;
}

static inline bool om_fps_label_make(OmFpsLabel* l, struct wl_compositor* comp, struct wl_subcompositor* subcomp,
                                     struct wl_shm* shm, struct wl_surface* parent) {
    for (int i = 0; i < 2; i++) {
        int fd = memfd_create("omarchy-ambient-fps", MFD_CLOEXEC);
        if (fd < 0) return false;
        void* map = ftruncate(fd, (off_t)OM_FPS_LABEL_BYTES) == 0
                        ? mmap(NULL, OM_FPS_LABEL_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
        if (map == MAP_FAILED) {
            close(fd);
            return false;
        }
        l->px[i] = map;
        struct wl_shm_pool* pool = wl_shm_create_pool(shm, fd, (int32_t)OM_FPS_LABEL_BYTES);
        // As wide as the label is with three digits.
        int w = (7 * 4 - 1 + 4) * OM_FPS_LABEL_DOT;
        l->buf[i] = wl_shm_pool_create_buffer(pool, 0, w + w % 2, OM_FPS_TEXT_H * OM_FPS_LABEL_DOT,
                                              OM_FPS_LABEL_STRIDE * 4, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
        close(fd);
    }
    l->surface = wl_compositor_create_surface(comp);
    l->sub = wl_subcompositor_get_subsurface(subcomp, l->surface, parent);
    wl_subsurface_set_desync(l->sub);
    wl_surface_set_buffer_scale(l->surface, 2);
    struct wl_region* none = wl_compositor_create_region(comp);
    wl_surface_set_input_region(l->surface, none);
    wl_region_destroy(none);
    return true;
}

static inline void om_fps_label_paint(OmFpsLabel* l) {
    uint8_t dots[OM_FPS_TEXT_W * OM_FPS_TEXT_H * 4];
    int w, h;
    om_fps_text(l->shown, dots, &w, &h);
    l->turn ^= 1;
    uint32_t* px = l->px[l->turn];
    memset(px, 0, OM_FPS_LABEL_BYTES);
    for (int y = 0; y < h * OM_FPS_LABEL_DOT; y++) {
        for (int x = 0; x < w * OM_FPS_LABEL_DOT; x++) {
            const uint8_t* d = &dots[((y / OM_FPS_LABEL_DOT) * w + x / OM_FPS_LABEL_DOT) * 4];
            px[y * OM_FPS_LABEL_STRIDE + x] = (uint32_t)d[3] << 24 | (uint32_t)d[0] << 16 | (uint32_t)d[1] << 8 | d[2];
        }
    }
    wl_surface_attach(l->surface, l->buf[l->turn], 0, 0);
    wl_surface_damage(l->surface, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(l->surface);
}

// One frame of the parent, right before its commit (which also places the label).
static inline void om_fps_label_frame(OmFpsLabel* l, struct wl_compositor* comp, struct wl_subcompositor* subcomp,
                                      struct wl_shm* shm, struct wl_surface* parent, int logical_h, double now) {
    if (!comp || !subcomp || !shm || !parent || logical_h <= 0) return;
    if (!l->flag[0]) {
        const char *xdg = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
        if (xdg && xdg[0] == '/') snprintf(l->flag, sizeof(l->flag), "%s/omarchy-ttfx-layer/show-fps", xdg);
        else snprintf(l->flag, sizeof(l->flag), "%s/.cache/omarchy-ttfx-layer/show-fps", home ? home : "");
    }
    l->frames++;
    if (l->looked <= 0 || now - l->looked >= 0.5) {
        l->looked = now;
        bool on = access(l->flag, F_OK) == 0;
        if (!on && l->on) om_fps_label_drop(l);
        if (on && !l->on) {
            l->since = now;
            l->frames = 0;
            l->shown = -1;
            if (!om_fps_label_make(l, comp, subcomp, shm, parent)) {
                om_fps_label_drop(l);
                return;
            }
            om_fps_label_paint(l);
        }
        l->on = on;
    }
    if (!l->on) return;
    if (l->logical_h != logical_h) {
        l->logical_h = logical_h;
        wl_subsurface_set_position(l->sub, 12, logical_h - 10 - OM_FPS_TEXT_H * OM_FPS_LABEL_DOT / 2);
    }
    double span = now - l->since;
    if (span < 0.5) return;
    int fps = (int)((double)l->frames / span + 0.5);
    if (fps > 999) fps = 999;
    l->since = now;
    l->frames = 0;
    // Longer than that it was covered or paused, not slow.
    if (span > 2.0 || fps == l->shown) return;
    l->shown = fps;
    om_fps_label_paint(l);
}
