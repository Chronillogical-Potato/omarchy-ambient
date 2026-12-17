#ifndef OMARCHY_AMBIENT_FPS_HUD_H
#define OMARCHY_AMBIENT_FPS_HUD_H

#ifndef GL_ES_VERSION_2_0
#include <GLES2/gl2.h>
#endif
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Lightweight bottom-left "FPS nn" HUD shared by native GLES2/GLES3 engines
// (omarchy-ambient-gl and omarchy-ambient-svg). Reads the same show-fps flag
// file as omarchy-ttfx-layer and web/host.py:
//   $XDG_CACHE_HOME/omarchy-ttfx-layer/show-fps (or ~/.cache/...)
// Zero GL objects are created and zero draws happen while show-fps is absent.

typedef struct {
    char flag_path[512];
    bool initialized;
    bool enabled;
    bool prev_enabled;
    double last_stat;
    double window_start;
    int frames;
    int shown_fps;      // -1 => "--"
    int uploaded_fps;   // -2 => never uploaded
    int tex_w;
    int tex_h;

    bool gl_ready;
    bool gl_failed;
    GLuint prog;
    GLuint vbo;
    GLuint tex;
    GLint a_pos;
    GLint a_uv;
    GLint u_tex;
} OmFpsHud;

static inline void om_fps_hud_init(OmFpsHud* hud) {
    memset(hud, 0, sizeof(*hud));
    hud->shown_fps = -1;
    hud->uploaded_fps = -2;
    const char* xdg = getenv("XDG_CACHE_HOME");
    if (xdg && xdg[0] == '/') {
        snprintf(hud->flag_path, sizeof(hud->flag_path), "%s/omarchy-ttfx-layer/show-fps", xdg);
    } else {
        const char* home = getenv("HOME");
        if (home && home[0]) {
            snprintf(hud->flag_path, sizeof(hud->flag_path), "%s/.cache/omarchy-ttfx-layer/show-fps", home);
        }
    }
    hud->initialized = true;
}

static inline void om_fps_hud_cleanup(OmFpsHud* hud) {
    if (!hud) return;
    if (hud->tex) { glDeleteTextures(1, &hud->tex); hud->tex = 0; }
    if (hud->vbo) { glDeleteBuffers(1, &hud->vbo); hud->vbo = 0; }
    if (hud->prog) { glDeleteProgram(hud->prog); hud->prog = 0; }
    hud->gl_ready = false;
    hud->uploaded_fps = -2;
}

static inline bool om_fps_hud_poll(OmFpsHud* hud, double now, bool is_preview) {
    if (!hud || is_preview) return false;
    if (!hud->initialized) om_fps_hud_init(hud);
    if (!hud->flag_path[0]) return false;
    if (hud->last_stat <= 0.0 || now - hud->last_stat >= 0.5) {
        hud->last_stat = now;
        bool on = (access(hud->flag_path, F_OK) == 0);
        if (on && !hud->enabled) {
            hud->window_start = now;
            hud->frames = 0;
            hud->shown_fps = -1;
            hud->uploaded_fps = -2;
        }
        hud->prev_enabled = hud->enabled;
        hud->enabled = on;
    }
    return hud->enabled;
}

// Returns true when either currently enabled or transitioning off (caller should
// render full frame once to erase the HUD cleanly).
static inline bool om_fps_hud_needs_full_frame(const OmFpsHud* hud) {
    return hud && (hud->enabled || hud->prev_enabled);
}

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

static inline GLuint om_fps_hud_compile(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static inline bool om_fps_hud_init_gl(OmFpsHud* hud) {
    if (hud->gl_ready) return true;
    if (hud->gl_failed) return false;

    static const char* vs_src =
        "attribute vec2 a_pos;\n"
        "attribute vec2 a_uv;\n"
        "varying vec2 v_uv;\n"
        "void main() {\n"
        "  v_uv = a_uv;\n"
        "  gl_Position = vec4(a_pos, 0.0, 1.0);\n"
        "}\n";
    static const char* fs_src =
        "precision mediump float;\n"
        "varying vec2 v_uv;\n"
        "uniform sampler2D u_tex;\n"
        "void main() {\n"
        "  gl_FragColor = texture2D(u_tex, v_uv);\n"
        "}\n";

    GLuint vs = om_fps_hud_compile(GL_VERTEX_SHADER, vs_src);
    GLuint fs = om_fps_hud_compile(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        hud->gl_failed = true;
        return false;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(prog);
        hud->gl_failed = true;
        return false;
    }
    hud->prog = prog;
    hud->a_pos = glGetAttribLocation(prog, "a_pos");
    hud->a_uv = glGetAttribLocation(prog, "a_uv");
    hud->u_tex = glGetUniformLocation(prog, "u_tex");
    glGenBuffers(1, &hud->vbo);
    glGenTextures(1, &hud->tex);
    glBindTexture(GL_TEXTURE_2D, hud->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    hud->gl_ready = true;
    return true;
}

static inline void om_fps_hud_upload(OmFpsHud* hud) {
    char label[24];
    if (hud->shown_fps >= 0) {
        snprintf(label, sizeof(label), "FPS %d", hud->shown_fps);
    } else {
        snprintf(label, sizeof(label), "FPS --");
    }
    int len = (int)strlen(label);
    if (len > 10) len = 10;

    // 3x5 glyphs with 1-dot spacing, 2-dot horizontal padding, 2-dot vertical padding.
    int gw = len * 4 - 1;
    int w = gw + 4;
    int h = 5 + 4;
    uint8_t pixels[48 * 12 * 4];
    if (w > 48) w = 48;
    if (h > 12) h = 12;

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

    hud->tex_w = w;
    hud->tex_h = h;
    glBindTexture(GL_TEXTURE_2D, hud->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glBindTexture(GL_TEXTURE_2D, 0);
    hud->uploaded_fps = hud->shown_fps;
}

static inline void om_fps_hud_draw(OmFpsHud* hud, double now, int buf_w, int buf_h, int logical_w, bool is_preview) {
    if (!om_fps_hud_poll(hud, now, is_preview)) return;
    if (buf_w <= 0 || buf_h <= 0) return;

    hud->frames++;
    if (hud->window_start <= 0.0) {
        hud->window_start = now;
    } else if (now - hud->window_start >= 0.5) {
        double dt = now - hud->window_start;
        if (dt > 0.0) {
            int f = (int)lround((double)hud->frames / dt);
            if (f < 0) f = 0;
            if (f > 999) f = 999;
            hud->shown_fps = f;
        }
        hud->window_start = now;
        hud->frames = 0;
    }

    if (!om_fps_hud_init_gl(hud)) return;
    if (hud->uploaded_fps != hud->shown_fps) {
        om_fps_hud_upload(hud);
    }

    // Scale dot size cleanly to physical pixels (~2 logical px per dot).
    float scale = (logical_w > 0) ? ((float)buf_w / (float)logical_w) : 1.0f;
    if (scale < 1.0f) scale = 1.0f;
    float dot = roundf(2.0f * scale);
    if (dot < 2.0f) dot = 2.0f;
    float px_w = (float)hud->tex_w * dot;
    float px_h = (float)hud->tex_h * dot;
    float margin_x = roundf(12.0f * scale);
    float margin_y = roundf(10.0f * scale);

    // Bottom-left corner in NDC (OpenGL y = -1 at bottom, +1 at top).
    float x0 = -1.0f + 2.0f * margin_x / (float)buf_w;
    float x1 = -1.0f + 2.0f * (margin_x + px_w) / (float)buf_w;
    float y0 = -1.0f + 2.0f * margin_y / (float)buf_h;
    float y1 = -1.0f + 2.0f * (margin_y + px_h) / (float)buf_h;

    const float verts[16] = {
        x0, y1, 0.0f, 0.0f,
        x1, y1, 1.0f, 0.0f,
        x0, y0, 0.0f, 1.0f,
        x1, y0, 1.0f, 1.0f,
    };

#ifdef GL_ES_VERSION_3_0
    glBindVertexArray(0);
#endif
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(hud->prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hud->tex);
    glUniform1i(hud->u_tex, 0);

    glBindBuffer(GL_ARRAY_BUFFER, hud->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STREAM_DRAW);
    glEnableVertexAttribArray((GLuint)hud->a_pos);
    glVertexAttribPointer((GLuint)hud->a_pos, 2, GL_FLOAT, GL_FALSE, 4 * (GLsizei)sizeof(float), (const void*)0);
    glEnableVertexAttribArray((GLuint)hud->a_uv);
    glVertexAttribPointer((GLuint)hud->a_uv, 2, GL_FLOAT, GL_FALSE, 4 * (GLsizei)sizeof(float), (const void*)(2 * sizeof(float)));

    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glDisableVertexAttribArray((GLuint)hud->a_pos);
    glDisableVertexAttribArray((GLuint)hud->a_uv);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
}

#endif // OMARCHY_AMBIENT_FPS_HUD_H
