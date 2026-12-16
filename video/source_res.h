#ifndef OMARCHY_AMBIENT_SOURCE_RES_H
#define OMARCHY_AMBIENT_SOURCE_RES_H

// Source-resolution swapchain: a video smaller than the output it covers
// gains nothing from a buffer at the output's full physical size. The part
// of the video a cover crop shows has the output's aspect ratio, and its
// native size is all the detail any buffer can carry, so the buffer is sized
// to that (keeping the output's aspect, so the compositor's wp_viewport
// scaling to the logical size never distorts it) and the compositor's own
// scaler does the rest. A 1080p video on a 2560x1600 panel fills 1728x1080
// pixels instead of 2560x1600 (-54%); on a 3456x2234 panel 1672x1080 (-77%).
// Both sides are rounded up to even pixels.

#include <math.h>
#include <stdbool.h>

// Below this scale the smaller buffer is worth a scaling pass in the
// compositor; above it the saving is too small to bother.
#define OM_SOURCE_RES_MAX_SCALE 0.95
#define OM_SOURCE_RES_MIN_SIDE  16

// phys: the output's physical buffer size; video: the decoded display size.
// Writes the buffer size to use and returns true when it is smaller than phys.
static inline bool om_source_res_buffer_size(int phys_w, int phys_h, int video_w, int video_h,
                                             int* out_w, int* out_h) {
    *out_w = phys_w;
    *out_h = phys_h;
    if (phys_w <= 0 || phys_h <= 0 || video_w <= 0 || video_h <= 0) return false;

    double out_aspect = (double)phys_w / (double)phys_h;
    double crop_w, crop_h;
    if ((double)video_w / (double)video_h > out_aspect) {
        crop_h = (double)video_h;           // wider video: its sides are cropped
        crop_w = crop_h * out_aspect;
    } else {
        crop_w = (double)video_w;           // taller video: top and bottom are cropped
        crop_h = crop_w / out_aspect;
    }
    double scale = crop_w / (double)phys_w; // == crop_h / phys_h
    if (scale >= OM_SOURCE_RES_MAX_SCALE) return false;

    // Even sides: 4:2:0 chroma and most scalers want them, and an odd edge
    // would show a half-sampled column or row.
    int w = ((int)lround((double)phys_w * scale) + 1) & ~1;
    int h = ((int)lround((double)phys_h * scale) + 1) & ~1;
    if (w < OM_SOURCE_RES_MIN_SIDE || h < OM_SOURCE_RES_MIN_SIDE) return false;
    *out_w = w;
    *out_h = h;
    return true;
}

#endif // OMARCHY_AMBIENT_SOURCE_RES_H
