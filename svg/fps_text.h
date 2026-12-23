#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// The "FPS nn" label as dots: 3x5 glyphs in a bordered box.
#define OM_FPS_TEXT_W 48
#define OM_FPS_TEXT_H 9

static inline const uint8_t* om_fps_hud_glyph(char ch) {
    static const uint8_t g_0[5] = {7, 5, 5, 5, 7};
    static const uint8_t g_1[5] = {2, 6, 2, 2, 7};
    static const uint8_t g_2[5] = {7, 1, 7, 4, 7};
    static const uint8_t g_3[5] = {7, 1, 7, 1, 7};
    static const uint8_t g_4[5] = {5, 5, 7, 1, 1};
    static const uint8_t g_5[5] = {7, 4, 7, 1, 7};
    static const uint8_t g_6[5] = {7, 4, 7, 5, 7};
    static const uint8_t g_7[5] = {7, 1, 2, 2, 2};
    static const uint8_t g_8[5] = {7, 5, 7, 5, 7};
    static const uint8_t g_9[5] = {7, 5, 7, 1, 7};
    static const uint8_t g_F[5] = {7, 4, 6, 4, 4};
    static const uint8_t g_P[5] = {7, 5, 7, 4, 4};
    static const uint8_t g_S[5] = {7, 4, 7, 1, 7};
    static const uint8_t g_dash[5] = {0, 0, 7, 0, 0};
    static const uint8_t g_sp[5] = {0, 0, 0, 0, 0};
    switch (ch) {
        case '0': return g_0;
        case '1': return g_1;
        case '2': return g_2;
        case '3': return g_3;
        case '4': return g_4;
        case '5': return g_5;
        case '6': return g_6;
        case '7': return g_7;
        case '8': return g_8;
        case '9': return g_9;
        case 'F': return g_F;
        case 'P': return g_P;
        case 'S': return g_S;
        case '-': return g_dash;
        default:  return g_sp;
    }
}

// Premultiplied RGBA, rows of *out_w dots without padding. fps < 0: "--".
static inline void om_fps_text(int fps, uint8_t* pixels, int* out_w, int* out_h) {
    char label[24];
    if (fps >= 0) {
        snprintf(label, sizeof(label), "FPS %d", fps);
    } else {
        snprintf(label, sizeof(label), "FPS --");
    }
    int len = (int)strlen(label);
    if (len > 10) len = 10;

    // 3x5 glyphs with 1-dot spacing, 2-dot horizontal padding, 2-dot vertical padding.
    int gw = len * 4 - 1;
    int w = gw + 4;
    int h = 5 + 4;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint8_t* p = &pixels[(y * w + x) * 4];
            bool border = (x == 0 || y == 0 || x == w - 1 || y == h - 1);
            if (border) {
                // Premultiplied rgba(255, 255, 255, 52)
                p[0] = 52; p[1] = 52; p[2] = 52; p[3] = 52;
            } else {
                // Premultiplied rgba(8, 10, 14, 212)
                p[0] = 7; p[1] = 8; p[2] = 12; p[3] = 212;
            }
        }
    }

    for (int i = 0; i < len; i++) {
        const uint8_t* g = om_fps_hud_glyph(label[i]);
        int ox = 2 + i * 4;
        for (int gy = 0; gy < 5; gy++) {
            uint8_t row = g[gy];
            for (int gx = 0; gx < 3; gx++) {
                if ((row >> (2 - gx)) & 1) {
                    int px = ox + gx;
                    int py = 2 + gy;
                    if (px >= 0 && px < w && py >= 0 && py < h) {
                        uint8_t* p = &pixels[(py * w + px) * 4];
                        p[0] = 238; p[1] = 238; p[2] = 238; p[3] = 255;
                    }
                }
            }
        }
    }

    *out_w = w;
    *out_h = h;
}
