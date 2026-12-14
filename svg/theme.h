#ifndef OMARCHY_AMBIENT_SVG_THEME_H
#define OMARCHY_AMBIENT_SVG_THEME_H

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    float r;
    float g;
    float b;
} OmRgb;

typedef struct {
    float L;
    float a;
    float b;
} OmOklab;

typedef struct {
    const char* name;
    OmRgb rgb;
    char hex[8];
} OmToken;

#define OM_MAX_TOKENS 64

typedef struct {
    bool is_light;
    OmRgb bg_deep;
    OmToken tokens[OM_MAX_TOKENS];
    int token_count;
} OmTheme;

static inline float om_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float om_srgb_to_linear(float c) {
    c = om_clampf(c, 0.0f, 1.0f);
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static inline float om_linear_to_srgb(float c) {
    c = om_clampf(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? 12.92f * c : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

static inline float om_rel_luminance(OmRgb c) {
    return 0.2126f * om_srgb_to_linear(c.r) +
           0.7152f * om_srgb_to_linear(c.g) +
           0.0722f * om_srgb_to_linear(c.b);
}

static inline OmOklab om_rgb_to_oklab(OmRgb srgb) {
    float r = om_srgb_to_linear(srgb.r);
    float g = om_srgb_to_linear(srgb.g);
    float b = om_srgb_to_linear(srgb.b);

    float l = 0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b;
    float m = 0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b;
    float s = 0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b;

    float l_ = cbrtf(l);
    float m_ = cbrtf(m);
    float s_ = cbrtf(s);

    OmOklab lab;
    lab.L = 0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_;
    lab.a = 1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_;
    lab.b = 0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_;
    return lab;
}

static inline void om_oklab_to_linear_raw(OmOklab lab, float* out_r, float* out_g, float* out_b) {
    float l_ = lab.L + 0.3963377774f * lab.a + 0.2158037573f * lab.b;
    float m_ = lab.L - 0.1055613458f * lab.a - 0.0638541728f * lab.b;
    float s_ = lab.L - 0.0894841775f * lab.a - 1.2914855480f * lab.b;

    float l = l_ * l_ * l_;
    float m = m_ * m_ * m_;
    float s = s_ * s_ * s_;

    *out_r = +4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
    *out_g = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
    *out_b = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;
}

static inline OmRgb om_oklab_to_rgb(OmOklab lab) {
    lab.L = om_clampf(lab.L, 0.0f, 1.0f);
    float r, g, b;
    om_oklab_to_linear_raw(lab, &r, &g, &b);

    // Gamut-safe chroma binary search when out of [0, 1] linear sRGB
    if (r < 0.0f || r > 1.0f || g < 0.0f || g > 1.0f || b < 0.0f || b > 1.0f) {
        float lo = 0.0f, hi = 1.0f;
        for (int i = 0; i < 12; i++) {
            float mid = 0.5f * (lo + hi);
            OmOklab probe = { lab.L, lab.a * mid, lab.b * mid };
            float pr, pg, pb;
            om_oklab_to_linear_raw(probe, &pr, &pg, &pb);
            if (pr >= -1e-4f && pr <= 1.0001f &&
                pg >= -1e-4f && pg <= 1.0001f &&
                pb >= -1e-4f && pb <= 1.0001f) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        OmOklab safe = { lab.L, lab.a * lo, lab.b * lo };
        om_oklab_to_linear_raw(safe, &r, &g, &b);
    }

    OmRgb out;
    out.r = om_linear_to_srgb(r);
    out.g = om_linear_to_srgb(g);
    out.b = om_linear_to_srgb(b);
    return out;
}

static inline OmOklab om_oklab_clamp_chroma(OmOklab lab, float max_c) {
    float c = hypotf(lab.a, lab.b);
    if (c > max_c && c > 1e-6f) {
        float s = max_c / c;
        lab.a *= s;
        lab.b *= s;
    }
    return lab;
}

static inline OmOklab om_oklab_mix(OmOklab x, OmOklab y, float t) {
    OmOklab m;
    m.L = x.L + (y.L - x.L) * t;
    m.a = x.a + (y.a - x.a) * t;
    m.b = x.b + (y.b - x.b) * t;
    return m;
}

static inline void om_rgb_to_hex(OmRgb c, char out[8]) {
    int r = (int)lrintf(om_clampf(c.r, 0.0f, 1.0f) * 255.0f);
    int g = (int)lrintf(om_clampf(c.g, 0.0f, 1.0f) * 255.0f);
    int b = (int)lrintf(om_clampf(c.b, 0.0f, 1.0f) * 255.0f);
    snprintf(out, 8, "#%02x%02x%02x", r, g, b);
}

static inline int om_hex_nibble(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static inline bool om_parse_hex_color(const char* s, OmRgb* out) {
    if (!s) return false;
    while (*s && isspace((unsigned char)*s)) s++;
    if (*s == '#') s++;
    size_t n = 0;
    while (om_hex_nibble(s[n]) >= 0) n++;
    if (n == 3) {
        int r = om_hex_nibble(s[0]);
        int g = om_hex_nibble(s[1]);
        int b = om_hex_nibble(s[2]);
        out->r = (float)(r * 17) / 255.0f;
        out->g = (float)(g * 17) / 255.0f;
        out->b = (float)(b * 17) / 255.0f;
        return true;
    }
    if (n == 6 || n == 8) {
        int r = (om_hex_nibble(s[0]) << 4) | om_hex_nibble(s[1]);
        int g = (om_hex_nibble(s[2]) << 4) | om_hex_nibble(s[3]);
        int b = (om_hex_nibble(s[4]) << 4) | om_hex_nibble(s[5]);
        out->r = (float)r / 255.0f;
        out->g = (float)g / 255.0f;
        out->b = (float)b / 255.0f;
        return true;
    }
    return false;
}

static inline OmRgb om_hex_lit(uint32_t hex) {
    OmRgb c;
    c.r = (float)((hex >> 16) & 0xff) / 255.0f;
    c.g = (float)((hex >> 8) & 0xff) / 255.0f;
    c.b = (float)(hex & 0xff) / 255.0f;
    return c;
}

typedef struct {
    OmRgb val;
    bool set;
} OmOptRgb;

typedef struct {
    int mode; // 0 = unset, 1 = dark, 2 = light
    OmOptRgb background;
    OmOptRgb dark_background;
    OmOptRgb darker_background;
    OmOptRgb lighter_background;
    OmOptRgb foreground;
    OmOptRgb light_foreground;
    OmOptRgb bright_foreground;
    OmOptRgb muted;
    OmOptRgb accent;
    OmOptRgb red;
    OmOptRgb green;
    OmOptRgb yellow;
    OmOptRgb blue;
    OmOptRgb magenta;
    OmOptRgb cyan;
    OmOptRgb orange;
    OmOptRgb bright_red;
    OmOptRgb bright_green;
    OmOptRgb bright_yellow;
    OmOptRgb bright_blue;
    OmOptRgb bright_magenta;
    OmOptRgb bright_cyan;
    OmOptRgb color[16];
} OmRawPalette;

static inline void om_set_opt(OmOptRgb* slot, OmRgb rgb) {
    slot->val = rgb;
    slot->set = true;
}

static inline void om_parse_toml_file(const char* path, OmRawPalette* p) {
    FILE* f = fopen(path, "r");
    if (!f) return;

    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        // Strip comments outside quotes
        bool in_dq = false, in_sq = false;
        for (char* c = line; *c; c++) {
            if (*c == '"' && !in_sq) in_dq = !in_dq;
            else if (*c == '\'' && !in_dq) in_sq = !in_sq;
            else if (*c == '#' && !in_dq && !in_sq) {
                *c = '\0';
                break;
            }
        }
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';

        // Trim key
        char* key = line;
        while (*key && isspace((unsigned char)*key)) key++;
        char* kend = key + strlen(key);
        while (kend > key && isspace((unsigned char)kend[-1])) *--kend = '\0';
        if (!*key) continue;

        // Trim value and quotes
        char* val = eq + 1;
        while (*val && isspace((unsigned char)*val)) val++;
        char* vend = val + strlen(val);
        while (vend > val && isspace((unsigned char)vend[-1])) *--vend = '\0';
        if (vend - val >= 2 &&
            ((val[0] == '"' && vend[-1] == '"') || (val[0] == '\'' && vend[-1] == '\''))) {
            val++;
            *--vend = '\0';
        }
        if (!*val) continue;

        if (strcmp(key, "mode") == 0) {
            if (strcasecmp(val, "light") == 0) p->mode = 2;
            else if (strcasecmp(val, "dark") == 0) p->mode = 1;
            continue;
        }

        OmRgb rgb;
        if (!om_parse_hex_color(val, &rgb)) continue;

        if (strcmp(key, "background") == 0) om_set_opt(&p->background, rgb);
        else if (strcmp(key, "dark_background") == 0) om_set_opt(&p->dark_background, rgb);
        else if (strcmp(key, "darker_background") == 0) om_set_opt(&p->darker_background, rgb);
        else if (strcmp(key, "lighter_background") == 0) om_set_opt(&p->lighter_background, rgb);
        else if (strcmp(key, "foreground") == 0) om_set_opt(&p->foreground, rgb);
        else if (strcmp(key, "light_foreground") == 0) om_set_opt(&p->light_foreground, rgb);
        else if (strcmp(key, "bright_foreground") == 0) om_set_opt(&p->bright_foreground, rgb);
        else if (strcmp(key, "muted") == 0) om_set_opt(&p->muted, rgb);
        else if (strcmp(key, "accent") == 0) om_set_opt(&p->accent, rgb);
        else if (strcmp(key, "red") == 0) om_set_opt(&p->red, rgb);
        else if (strcmp(key, "green") == 0) om_set_opt(&p->green, rgb);
        else if (strcmp(key, "yellow") == 0) om_set_opt(&p->yellow, rgb);
        else if (strcmp(key, "blue") == 0) om_set_opt(&p->blue, rgb);
        else if (strcmp(key, "magenta") == 0) om_set_opt(&p->magenta, rgb);
        else if (strcmp(key, "cyan") == 0) om_set_opt(&p->cyan, rgb);
        else if (strcmp(key, "orange") == 0) om_set_opt(&p->orange, rgb);
        else if (strcmp(key, "bright_red") == 0) om_set_opt(&p->bright_red, rgb);
        else if (strcmp(key, "bright_green") == 0) om_set_opt(&p->bright_green, rgb);
        else if (strcmp(key, "bright_yellow") == 0) om_set_opt(&p->bright_yellow, rgb);
        else if (strcmp(key, "bright_blue") == 0) om_set_opt(&p->bright_blue, rgb);
        else if (strcmp(key, "bright_magenta") == 0) om_set_opt(&p->bright_magenta, rgb);
        else if (strcmp(key, "bright_cyan") == 0) om_set_opt(&p->bright_cyan, rgb);
        else if (strncmp(key, "color", 5) == 0 && isdigit((unsigned char)key[5])) {
            char* endp = NULL;
            long idx = strtol(key + 5, &endp, 10);
            if (endp && *endp == '\0' && idx >= 0 && idx < 16) {
                om_set_opt(&p->color[idx], rgb);
            }
        }
    }
    fclose(f);
}

static inline void om_theme_add_token(OmTheme* t, const char* name, OmRgb rgb) {
    for (int i = 0; i < t->token_count; i++) {
        if (strcmp(t->tokens[i].name, name) == 0) {
            t->tokens[i].rgb = rgb;
            om_rgb_to_hex(rgb, t->tokens[i].hex);
            return;
        }
    }
    if (t->token_count >= OM_MAX_TOKENS) return;
    OmToken* tok = &t->tokens[t->token_count++];
    tok->name = name;
    tok->rgb = rgb;
    om_rgb_to_hex(rgb, tok->hex);
}

static inline const OmToken* om_theme_find_token(const OmTheme* t, const char* name, size_t len) {
    char norm[64];
    if (len == 0 || len >= sizeof(norm)) return NULL;
    for (size_t i = 0; i < len; i++) {
        char c = (char)tolower((unsigned char)name[i]);
        norm[i] = (c == '_') ? '-' : c;
    }
    norm[len] = '\0';
    for (int i = 0; i < t->token_count; i++) {
        if (strcmp(t->tokens[i].name, norm) == 0) return &t->tokens[i];
    }
    return NULL;
}

static inline bool om_resolve_theme_path(char* out, size_t out_sz) {
    const char* override = getenv("OMARCHY_AMBIENT_THEME");
    if (override && *override) {
        snprintf(out, out_sz, "%s", override);
        return access(out, R_OK) == 0;
    }
    const char* home = getenv("HOME");
    if (!home) home = "";
    const char* xdg_state = getenv("XDG_STATE_HOME");
    if (xdg_state && *xdg_state) {
        snprintf(out, out_sz, "%s/omarchy/current/theme/colors.toml", xdg_state);
    } else {
        snprintf(out, out_sz, "%s/.local/state/omarchy/current/theme/colors.toml", home);
    }
    if (access(out, R_OK) == 0) return true;

    const char* xdg_cfg = getenv("XDG_CONFIG_HOME");
    if (xdg_cfg && *xdg_cfg) {
        snprintf(out, out_sz, "%s/omarchy/current/theme/colors.toml", xdg_cfg);
    } else {
        snprintf(out, out_sz, "%s/.config/omarchy/current/theme/colors.toml", home);
    }
    if (access(out, R_OK) == 0) return true;
    out[0] = '\0';
    return false;
}

static inline void om_theme_load(OmTheme* theme) {
    memset(theme, 0, sizeof(*theme));
    OmRawPalette p;
    memset(&p, 0, sizeof(p));

    char path[1024];
    if (om_resolve_theme_path(path, sizeof(path))) {
        om_parse_toml_file(path, &p);
    }

    // Bidirectional aliasing between named Omarchy keys and ANSI color0..color15
    if (!p.background.set && p.color[0].set) om_set_opt(&p.background, p.color[0].val);
    if (!p.red.set && p.color[1].set) om_set_opt(&p.red, p.color[1].val);
    if (!p.green.set && p.color[2].set) om_set_opt(&p.green, p.color[2].val);
    if (!p.yellow.set && p.color[3].set) om_set_opt(&p.yellow, p.color[3].val);
    if (!p.blue.set && p.color[4].set) om_set_opt(&p.blue, p.color[4].val);
    if (!p.magenta.set && p.color[5].set) om_set_opt(&p.magenta, p.color[5].val);
    if (!p.cyan.set && p.color[6].set) om_set_opt(&p.cyan, p.color[6].val);
    if (!p.foreground.set && p.color[7].set) om_set_opt(&p.foreground, p.color[7].val);
    if (!p.muted.set && p.color[8].set) om_set_opt(&p.muted, p.color[8].val);
    if (!p.bright_red.set && p.color[9].set) om_set_opt(&p.bright_red, p.color[9].val);
    if (!p.bright_green.set && p.color[10].set) om_set_opt(&p.bright_green, p.color[10].val);
    if (!p.bright_yellow.set && p.color[11].set) om_set_opt(&p.bright_yellow, p.color[11].val);
    if (!p.bright_blue.set && p.color[12].set) om_set_opt(&p.bright_blue, p.color[12].val);
    if (!p.bright_magenta.set && p.color[13].set) om_set_opt(&p.bright_magenta, p.color[13].val);
    if (!p.bright_cyan.set && p.color[14].set) om_set_opt(&p.bright_cyan, p.color[14].val);
    if (!p.bright_foreground.set && p.color[15].set) om_set_opt(&p.bright_foreground, p.color[15].val);

    // Tokyo Night fallback defaults for anything still unset
    OmRgb background = p.background.set ? p.background.val : om_hex_lit(0x1a1b26);
    OmRgb foreground = p.foreground.set ? p.foreground.val : om_hex_lit(0xa9b1d6);
    OmRgb red = p.red.set ? p.red.val : om_hex_lit(0xf7768e);
    OmRgb green = p.green.set ? p.green.val : om_hex_lit(0x9ece6a);
    OmRgb yellow = p.yellow.set ? p.yellow.val : om_hex_lit(0xe0af68);
    OmRgb blue = p.blue.set ? p.blue.val : om_hex_lit(0x7aa2f7);
    OmRgb magenta = p.magenta.set ? p.magenta.val : om_hex_lit(0xad8ee6);
    OmRgb cyan = p.cyan.set ? p.cyan.val : om_hex_lit(0x449dab);
    OmRgb accent = p.accent.set ? p.accent.val : blue;
    OmRgb muted = p.muted.set ? p.muted.val :
                  (p.lighter_background.set ? p.lighter_background.val : om_hex_lit(0x414868));
    OmRgb orange = p.orange.set ? p.orange.val :
                   (p.bright_yellow.set ? p.bright_yellow.val
                                        : om_oklab_to_rgb(om_oklab_mix(om_rgb_to_oklab(red), om_rgb_to_oklab(yellow), 0.55f)));
    OmRgb bright_red = p.bright_red.set ? p.bright_red.val : red;
    OmRgb bright_green = p.bright_green.set ? p.bright_green.val : green;
    OmRgb bright_yellow = p.bright_yellow.set ? p.bright_yellow.val : yellow;
    OmRgb bright_blue = p.bright_blue.set ? p.bright_blue.val : blue;
    OmRgb bright_magenta = p.bright_magenta.set ? p.bright_magenta.val : magenta;
    OmRgb bright_cyan = p.bright_cyan.set ? p.bright_cyan.val : cyan;
    OmRgb light_fg = p.light_foreground.set ? p.light_foreground.val : foreground;
    OmRgb bright_fg = p.bright_foreground.set ? p.bright_foreground.val : light_fg;

    // Back-populate ANSI color0..color15 from named keys if unset
    OmRgb ansi[16];
    ansi[0]  = p.color[0].set  ? p.color[0].val  : (p.darker_background.set ? p.darker_background.val : background);
    ansi[1]  = p.color[1].set  ? p.color[1].val  : red;
    ansi[2]  = p.color[2].set  ? p.color[2].val  : green;
    ansi[3]  = p.color[3].set  ? p.color[3].val  : yellow;
    ansi[4]  = p.color[4].set  ? p.color[4].val  : blue;
    ansi[5]  = p.color[5].set  ? p.color[5].val  : magenta;
    ansi[6]  = p.color[6].set  ? p.color[6].val  : cyan;
    ansi[7]  = p.color[7].set  ? p.color[7].val  : foreground;
    ansi[8]  = p.color[8].set  ? p.color[8].val  : muted;
    ansi[9]  = p.color[9].set  ? p.color[9].val  : bright_red;
    ansi[10] = p.color[10].set ? p.color[10].val : bright_green;
    ansi[11] = p.color[11].set ? p.color[11].val : bright_yellow;
    ansi[12] = p.color[12].set ? p.color[12].val : bright_blue;
    ansi[13] = p.color[13].set ? p.color[13].val : bright_magenta;
    ansi[14] = p.color[14].set ? p.color[14].val : bright_cyan;
    ansi[15] = p.color[15].set ? p.color[15].val : bright_fg;

    // Light/dark detection (Carbon spec)
    theme->is_light = (p.mode == 2) || (om_rel_luminance(background) > 0.42f);

    OmOklab bg_lab = om_rgb_to_oklab(background);
    OmOklab muted_lab = om_rgb_to_oklab(muted);
    OmOklab acc_lab = om_rgb_to_oklab(accent);
    OmOklab fg_lab = om_rgb_to_oklab(bright_fg);
    OmOklab yel_lab = om_rgb_to_oklab(yellow);
    OmOklab org_lab = om_rgb_to_oklab(orange);
    OmOklab red_lab = om_rgb_to_oklab(red);

    // Atmospheric tint hue: stay anchored to bg + muted (never let matte-black's orange `blue`
    // tint atmospheric mountains orange), strictly clamped to C <= 0.045.
    OmOklab atmo_tint = om_oklab_mix(bg_lab, muted_lab, 0.35f);
    atmo_tint = om_oklab_clamp_chroma(atmo_tint, 0.045f);

    OmOklab deep_lab, mid_lab, far_lab, rmid_lab, near_lab, sil_lab, mist_lab, cel_lab;

    if (!theme->is_light) {
        // Dark mode: monotonic lightness floors (delta L >= 0.04, here 0.06 steps)
        // so vantablack (#000) never collapses to flat black.
        float l_sil = fmaxf(0.08f, bg_lab.L - 0.09f);
        float l_near = l_sil + 0.06f;
        float l_rmid = l_near + 0.06f;
        float l_far = l_rmid + 0.06f;

        if (p.darker_background.set) {
            deep_lab = om_rgb_to_oklab(p.darker_background.val);
            if (deep_lab.L > bg_lab.L) deep_lab.L = fmaxf(0.03f, bg_lab.L - 0.04f);
            deep_lab = om_oklab_clamp_chroma(deep_lab, 0.035f);
        } else if (p.dark_background.set) {
            deep_lab = om_rgb_to_oklab(p.dark_background.val);
            deep_lab = om_oklab_clamp_chroma(deep_lab, 0.035f);
        } else {
            deep_lab = om_oklab_clamp_chroma((OmOklab){ fmaxf(0.04f, bg_lab.L - 0.05f), bg_lab.a * 0.8f, bg_lab.b * 0.8f }, 0.035f);
        }

        mid_lab = om_oklab_clamp_chroma((OmOklab){
            fmaxf(bg_lab.L + 0.05f, l_rmid + 0.03f),
            atmo_tint.a * 1.05f,
            atmo_tint.b * 1.05f
        }, 0.042f);

        far_lab  = om_oklab_clamp_chroma((OmOklab){ l_far,  atmo_tint.a,        atmo_tint.b        }, 0.045f);
        rmid_lab = om_oklab_clamp_chroma((OmOklab){ l_rmid, atmo_tint.a * 0.90f, atmo_tint.b * 0.90f }, 0.045f);
        near_lab = om_oklab_clamp_chroma((OmOklab){ l_near, atmo_tint.a * 0.72f, atmo_tint.b * 0.72f }, 0.038f);
        sil_lab  = om_oklab_clamp_chroma((OmOklab){ l_sil,  atmo_tint.a * 0.45f, atmo_tint.b * 0.45f }, 0.025f);

        mist_lab = om_oklab_clamp_chroma((OmOklab){
            om_clampf(l_far + 0.16f, 0.42f, 0.72f),
            atmo_tint.a * 0.7f,
            atmo_tint.b * 0.7f
        }, 0.032f);

        cel_lab = om_oklab_mix(fg_lab, yel_lab, 0.25f);
        cel_lab.L = om_clampf(fmaxf(cel_lab.L, 0.90f), 0.86f, 0.96f);
        cel_lab = om_oklab_clamp_chroma(cel_lab, 0.055f);
    } else {
        // Light mode: bright luminous sky, misty far ridges darkening monotonically toward foreground
        float l_bg = om_clampf(bg_lab.L, 0.78f, 0.98f);
        deep_lab = om_oklab_clamp_chroma((OmOklab){ fmaxf(0.74f, l_bg - 0.03f), atmo_tint.a * 0.7f, atmo_tint.b * 0.7f }, 0.030f);
        mid_lab  = om_oklab_clamp_chroma((OmOklab){ fminf(0.98f, l_bg + 0.02f), atmo_tint.a * 0.4f, atmo_tint.b * 0.4f }, 0.025f);

        float l_far  = fminf(0.86f, l_bg - 0.08f);
        float l_rmid = l_far - 0.10f;
        float l_near = l_rmid - 0.11f;
        float l_sil  = fmaxf(0.20f, l_near - 0.12f);

        far_lab  = om_oklab_clamp_chroma((OmOklab){ l_far,  atmo_tint.a,        atmo_tint.b        }, 0.045f);
        rmid_lab = om_oklab_clamp_chroma((OmOklab){ l_rmid, atmo_tint.a * 0.95f, atmo_tint.b * 0.95f }, 0.045f);
        near_lab = om_oklab_clamp_chroma((OmOklab){ l_near, atmo_tint.a * 0.85f, atmo_tint.b * 0.85f }, 0.042f);
        sil_lab  = om_oklab_clamp_chroma((OmOklab){ l_sil,  atmo_tint.a * 0.65f, atmo_tint.b * 0.65f }, 0.035f);

        mist_lab = om_oklab_clamp_chroma((OmOklab){ fminf(0.98f, l_bg + 0.02f), atmo_tint.a * 0.25f, atmo_tint.b * 0.25f }, 0.015f);

        cel_lab = om_oklab_mix(yel_lab, org_lab, 0.35f);
        cel_lab.L = om_clampf(fmaxf(cel_lab.L, 0.84f), 0.80f, 0.94f);
        cel_lab = om_oklab_clamp_chroma(cel_lab, 0.11f);
    }

    OmOklab acc_soft_lab = om_oklab_clamp_chroma(om_oklab_mix(mid_lab, acc_lab, 0.45f), 0.10f);

    OmOklab lantern_lab = om_oklab_mix(yel_lab, org_lab, 0.40f);
    lantern_lab.L = theme->is_light ? 0.72f : 0.78f;
    lantern_lab = om_oklab_clamp_chroma(lantern_lab, 0.15f);

    OmOklab torii_lab = om_oklab_mix(red_lab, bg_lab, 0.22f);
    torii_lab.L = theme->is_light ? 0.50f : 0.55f;
    torii_lab = om_oklab_clamp_chroma(torii_lab, 0.16f);

    OmOklab rim_lab = om_oklab_mix(acc_lab, fg_lab, 0.55f);
    rim_lab.L = theme->is_light ? 0.85f : 0.82f;
    rim_lab = om_oklab_clamp_chroma(rim_lab, 0.11f);

    OmRgb bg_deep = om_oklab_to_rgb(deep_lab);
    theme->bg_deep = bg_deep;

    // Register all derived atmospheric tokens
    om_theme_add_token(theme, "bg", background);
    om_theme_add_token(theme, "fg", foreground);
    om_theme_add_token(theme, "accent", accent);
    om_theme_add_token(theme, "bg-deep", bg_deep);
    om_theme_add_token(theme, "bg-mid", om_oklab_to_rgb(mid_lab));
    om_theme_add_token(theme, "ridge-far", om_oklab_to_rgb(far_lab));
    om_theme_add_token(theme, "ridge-mid", om_oklab_to_rgb(rmid_lab));
    om_theme_add_token(theme, "ridge-near", om_oklab_to_rgb(near_lab));
    om_theme_add_token(theme, "silhouette-fg", om_oklab_to_rgb(sil_lab));
    om_theme_add_token(theme, "mist", om_oklab_to_rgb(mist_lab));
    om_theme_add_token(theme, "celestial", om_oklab_to_rgb(cel_lab));
    om_theme_add_token(theme, "accent-soft", om_oklab_to_rgb(acc_soft_lab));
    om_theme_add_token(theme, "lantern-warm", om_oklab_to_rgb(lantern_lab));
    om_theme_add_token(theme, "torii-tint", om_oklab_to_rgb(torii_lab));
    om_theme_add_token(theme, "rim-light", om_oklab_to_rgb(rim_lab));

    // ANSI color0..color15
    static const char* const color_names[16] = {
        "color0", "color1", "color2", "color3", "color4", "color5", "color6", "color7",
        "color8", "color9", "color10", "color11", "color12", "color13", "color14", "color15"
    };
    for (int i = 0; i < 16; i++) {
        om_theme_add_token(theme, color_names[i], ansi[i]);
    }

    // Named convenience aliases
    om_theme_add_token(theme, "background", background);
    om_theme_add_token(theme, "foreground", foreground);
    om_theme_add_token(theme, "muted", muted);
    om_theme_add_token(theme, "red", red);
    om_theme_add_token(theme, "green", green);
    om_theme_add_token(theme, "yellow", yellow);
    om_theme_add_token(theme, "blue", blue);
    om_theme_add_token(theme, "magenta", magenta);
    om_theme_add_token(theme, "cyan", cyan);
    om_theme_add_token(theme, "orange", orange);
    om_theme_add_token(theme, "bright-foreground", bright_fg);
    om_theme_add_token(theme, "light-foreground", light_fg);
}

// Build concrete hex CSS stylesheet with !important (P0 librsvg 2.63.4 fix)
static inline char* om_theme_build_css(const OmTheme* t, size_t* out_len) {
    size_t cap = (size_t)t->token_count * 160 + 512;
    char* buf = (char*)malloc(cap);
    if (!buf) return NULL;
    size_t pos = 0;

    for (int i = 0; i < t->token_count; i++) {
        const OmToken* tok = &t->tokens[i];
        int n = snprintf(buf + pos, cap - pos,
            ".fill-%s { fill: %s !important; }\n"
            ".stroke-%s { stroke: %s !important; }\n"
            ".stop-%s { stop-color: %s !important; }\n",
            tok->name, tok->hex,
            tok->name, tok->hex,
            tok->name, tok->hex);
        if (n > 0) pos += (size_t)n;
    }

    int n = snprintf(buf + pos, cap - pos,
        "%s { opacity: 0 !important; }\n"
        "%s { opacity: 1 !important; }\n",
        t->is_light ? ".only-dark" : ".only-light",
        t->is_light ? ".only-light" : ".only-dark");
    if (n > 0) pos += (size_t)n;

    if (out_len) *out_len = pos;
    return buf;
}

// Single-pass var(--<tok>[, <fallback>]) / var(--om-<tok>[, <fallback>]) expander (P0 librsvg 2.63.4 fix)
static inline char* om_theme_expand_vars(const OmTheme* t, const char* src, size_t src_len, size_t* out_len) {
    size_t cap = src_len + 1024;
    char* out = (char*)malloc(cap);
    if (!out) return NULL;
    size_t o = 0;
    size_t i = 0;

    while (i < src_len) {
        if (i + 6 < src_len &&
            src[i] == 'v' && src[i + 1] == 'a' && src[i + 2] == 'r' && src[i + 3] == '(') {
            size_t j = i + 4;
            while (j < src_len && isspace((unsigned char)src[j])) j++;
            if (j + 2 < src_len && src[j] == '-' && src[j + 1] == '-') {
                size_t name_start = j + 2;
                size_t name_end = name_start;
                while (name_end < src_len &&
                       (isalnum((unsigned char)src[name_end]) || src[name_end] == '-' || src[name_end] == '_')) {
                    name_end++;
                }
                size_t k = name_end;
                while (k < src_len && isspace((unsigned char)src[k])) k++;

                size_t fb_start = 0, fb_end = 0;
                bool has_fb = false;
                bool valid = false;

                if (k < src_len && src[k] == ')') {
                    valid = true;
                    k++;
                } else if (k < src_len && src[k] == ',') {
                    k++;
                    while (k < src_len && isspace((unsigned char)src[k])) k++;
                    fb_start = k;
                    int depth = 1;
                    while (k < src_len && depth > 0) {
                        if (src[k] == '(') depth++;
                        else if (src[k] == ')') {
                            depth--;
                            if (depth == 0) break;
                        }
                        k++;
                    }
                    if (depth == 0 && k < src_len && src[k] == ')') {
                        fb_end = k;
                        while (fb_end > fb_start && isspace((unsigned char)src[fb_end - 1])) fb_end--;
                        has_fb = true;
                        valid = true;
                        k++;
                    }
                }

                if (valid && name_end > name_start) {
                    const char* tok_name = src + name_start;
                    size_t tok_len = name_end - name_start;
                    if (tok_len > 3 && strncmp(tok_name, "om-", 3) == 0) {
                        tok_name += 3;
                        tok_len -= 3;
                    }
                    const OmToken* tok = om_theme_find_token(t, tok_name, tok_len);
                    const char* repl = NULL;
                    size_t repl_len = 0;
                    if (tok) {
                        repl = tok->hex;
                        repl_len = strlen(tok->hex);
                    } else if (has_fb) {
                        repl = src + fb_start;
                        repl_len = fb_end - fb_start;
                    }
                    if (repl) {
                        if (o + repl_len + 16 > cap) {
                            cap = (o + repl_len + 1024) * 2;
                            char* grown = (char*)realloc(out, cap);
                            if (!grown) { free(out); return NULL; }
                            out = grown;
                        }
                        memcpy(out + o, repl, repl_len);
                        o += repl_len;
                        i = k;
                        continue;
                    }
                }
            }
        }

        if (o + 16 > cap) {
            cap = (cap + 1024) * 2;
            char* grown = (char*)realloc(out, cap);
            if (!grown) { free(out); return NULL; }
            out = grown;
        }
        out[o++] = src[i++];
    }

    out[o] = '\0';
    if (out_len) *out_len = o;
    return out;
}

#endif
