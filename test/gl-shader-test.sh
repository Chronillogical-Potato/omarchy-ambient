#!/bin/bash

# Native GLES 3.0 Shadertoy / GLSL Fragment Shader Engine (Stage 2B) tests:
# 0-warning compilation, readelf/ldd zero-new-dependency hygiene,
# headless --check for Shadertoy mainImage, GLSL Sandbox u_time/u_resolution/gl_FragColor,
# GLSL 100/120/300 es/330 + duplicate precision stripping, Omarchy live theme uniforms
# (u_theme_bg, u_theme_fg, u_theme_accent, u_theme_palette[16]), clean rejection of
# iChannel0..iChannel3 / external samplers / missing / empty / >256 KiB / malformed files,
# Khronos glslangValidator ES 300 link verification, live inotify reload, and
# crystal-drift + signal-field regression checks. CPU-only (zero GPU/Wayland needed).

source "$(dirname "$0")/lib.sh"

GL_SRC=$ROOT/gl/omarchy-ambient-gl.c
GL_BIN=$ROOT/build/omarchy-ambient-gl

assert "gl/omarchy-ambient-gl.c exists" test -f "$GL_SRC"

# ------------------------------------------------------------ 1. Compile & readelf hygiene
if command -v cc >/dev/null && [[ -f $ROOT/build/wlr-layer-shell-unstable-v1-client.h ]]; then
  cc -O2 -std=gnu11 -Wall -Wextra \
    -I"$ROOT/build" -I"$ROOT/svg" -I"$ROOT/video" \
    "$GL_SRC" \
    "$ROOT/build/wlr-layer-shell-unstable-v1.c" \
    "$ROOT/build/xdg-shell.c" \
    "$ROOT/build/fractional-scale-v1.c" \
    "$ROOT/build/viewporter.c" \
    $(pkg-config --cflags --libs egl glesv2 wayland-client wayland-egl) \
    -lm -Wl,--as-needed -o "$scratch/omarchy-ambient-gl" >"$scratch/gl-shader-cc.log" 2>&1
  cc_rc=$?
  [[ -s $scratch/gl-shader-cc.log ]] && cat "$scratch/gl-shader-cc.log" >&2
  assert "omarchy-ambient-gl compiles with 0 warnings and 0 errors (-Wall -Wextra)" \
    test $cc_rc -eq 0 -a ! -s "$scratch/gl-shader-cc.log"
  [[ -x $GL_BIN ]] || GL_BIN=$scratch/omarchy-ambient-gl
fi

assert "build/omarchy-ambient-gl binary is executable" test -x "$GL_BIN"

if command -v readelf >/dev/null; then
  needed_libs=$(readelf -d "$GL_BIN" | awk '/\(NEEDED\)/ { gsub(/\[|\]/, "", $NF); print $NF }' | sort)
  unexpected_libs=$(grep -Ev '^(libEGL\.so\.[0-9]+|libGLESv2\.so\.[0-9]+|libwayland-client\.so\.[0-9]+|libwayland-egl\.so\.[0-9]+|libm\.so\.[0-9]+|libc\.so\.[0-9]+|libgcc_s\.so\.[0-9]+|ld-linux-aarch64\.so\.[0-9]+)$' <<<"$needed_libs" || true)
  assert_eq "readelf -d confirms ZERO new shared library dependencies" "$unexpected_libs" ""
fi

# ------------------------------------------------------------ 2. Shadertoy, GLSL Sandbox & Omarchy Theme --check
cat >"$scratch/plasma.glsl" <<'EOF'
// Classic Shadertoy mainImage procedural plasma (mentions iChannel0 in comment only)
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 uv = fragCoord / iResolution.xy;
    float v = 0.5 + 0.5 * cos(iTime + uv.x * 6.0 + sin(uv.y * 4.0 + iTimeDelta));
    vec2 m = iMouse.xy / max(iResolution.xy, vec2(1.0));
    float f = float(iFrame) * 0.0001 + iDate.w * 0.00001;
    fragColor = vec4(vec3(v, m.x * 0.2 + v * 0.8, fract(v + f)), 1.0);
}
EOF

out_st=$("$GL_BIN" --check --shader "$scratch/plasma.glsl" --name plasma-wave 2>&1)
rc_st=$?
assert_eq "Shadertoy mainImage shader passes --check with exit 0" "$rc_st" "0"
assert_eq "Shadertoy --check prints exact entry=mainImage summary" "$out_st" "shader: $scratch/plasma.glsl entry=mainImage ok"

cat >"$scratch/sandbox.frag" <<'EOF'
#version 120
#ifdef GL_ES
precision mediump float;
#endif
#extension GL_OES_standard_derivatives : enable

uniform float u_time;
uniform vec2 u_resolution;
uniform vec2 u_mouse;

void main(void) {
    vec2 st = gl_FragCoord.xy / u_resolution.xy;
    float edge = fwidth(st.x);
    float glow = 0.5 + 0.5 * sin(u_time * 2.0 + st.x * 8.0 + u_mouse.x * 0.01 + edge);
    gl_FragColor = vec4(vec3(glow, st.y, 1.0 - glow), 1.0);
}
EOF

out_sb=$("$GL_BIN" --check --shader="$scratch/sandbox.frag" 2>&1)
rc_sb=$?
assert_eq "GLSL Sandbox u_time/u_resolution/gl_FragColor shader passes --check" "$rc_sb" "0"
assert_eq "GLSL Sandbox --check prints exact entry=main summary" "$out_sb" "shader: $scratch/sandbox.frag entry=main ok"

cat >"$scratch/omarchy-theme.glsl" <<'EOF'
#version 300 es
precision highp float;

uniform vec3 u_theme_accent;
uniform vec3 u_theme_palette[16];

void mainImage(out vec4 O, vec2 U) {
    vec2 uv = U / iResolution.xy;
    vec3 base = mix(u_theme_bg, u_theme_fg, uv.y * 0.15);
    vec3 tint = mix(u_theme_palette[0], u_theme_accent, 0.5 + 0.5 * sin(iTime + uv.x * 3.14159));
    O = vec4(mix(base, tint, 0.6), 1.0);
}
EOF

out_th=$("$GL_BIN" --check --shader "$scratch/omarchy-theme.glsl" \
  --name omarchy-wave --output eDP-1 --layer bottom --namespace omarchy-ambient-shader \
  --fps 60 --rest-fps 10 --on-battery 20fps --energy-saver on \
  --preview -24 --preview-rect 60,80,640,360 --fade-in 250 2>&1)
rc_th=$?
assert_eq "Omarchy theme uniform shader (u_theme_accent, u_theme_palette[0]) passes --check with full CLI suite" "$rc_th" "0"
assert_eq "Omarchy theme shader summary reports entry=mainImage ok" "$out_th" "shader: $scratch/omarchy-theme.glsl entry=mainImage ok"

cat >"$scratch/es300-out.frag" <<'EOF'
#version 330 core
layout(location = 0) out vec4 fragOut;
void main() {
    vec2 uv = gl_FragCoord.xy / u_resolution;
    fragOut = vec4(u_theme_accent * uv.x + u_theme_palette[4] * uv.y, 1.0);
}
EOF
assert "GLSL 330/300es custom 'out vec4' shader passes --check" \
  bash -c "'$GL_BIN' --check --shader '$scratch/es300-out.frag' --screensaver --energy-saver off --on-battery full >/dev/null"

assert "positional .glsl path auto-selects custom shader mode" \
  bash -c "'$GL_BIN' --check '$scratch/plasma.glsl' >/dev/null"

# ------------------------------------------------------------ 3. Clean Rejections (Web/WPE Fallback & Safety Caps)
cat >"$scratch/ichannel0.glsl" <<'EOF'
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 uv = fragCoord / iResolution.xy;
    fragColor = texture(iChannel0, uv);
}
EOF
rc_ch0=$("$GL_BIN" --check --shader "$scratch/ichannel0.glsl" >/dev/null 2>&1; echo $?)
assert "shader referencing iChannel0 is rejected cleanly with non-zero exit" test "$rc_ch0" -ne 0

cat >"$scratch/ichannel3_macro.glsl" <<'EOF'
#define SAMPLE_BG(uv) texture(iChannel3, uv)
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    fragColor = SAMPLE_BG(fragCoord / iResolution.xy);
}
EOF
rc_ch3=$("$GL_BIN" --check --shader "$scratch/ichannel3_macro.glsl" >/dev/null 2>&1; echo $?)
assert "shader referencing iChannel3 inside #define macro is rejected cleanly" test "$rc_ch3" -ne 0

cat >"$scratch/ext_sampler.frag" <<'EOF'
uniform sampler2D backbuffer;
void main() {
    gl_FragColor = texture2D(backbuffer, gl_FragCoord.xy / u_resolution);
}
EOF
rc_smp=$("$GL_BIN" --check --shader "$scratch/ext_sampler.frag" >/dev/null 2>&1; echo $?)
assert "shader declaring external sampler2D is rejected cleanly" test "$rc_smp" -ne 0

# Missing, empty, directory, oversized (>256 KiB), boundary (==256 KiB), and malformed shaders
rc_missing=$("$GL_BIN" --check --shader "$scratch/does-not-exist.glsl" >/dev/null 2>&1; echo $?)
assert "missing shader file is rejected cleanly" test "$rc_missing" -ne 0

: >"$scratch/empty.glsl"
rc_empty=$("$GL_BIN" --check --shader "$scratch/empty.glsl" >/dev/null 2>&1; echo $?)
assert "empty shader file is rejected cleanly" test "$rc_empty" -ne 0

mkdir -p "$scratch/dir.glsl"
rc_dir=$("$GL_BIN" --check --shader "$scratch/dir.glsl" >/dev/null 2>&1; echo $?)
assert "directory path is rejected cleanly" test "$rc_dir" -ne 0

# Exact 256 KiB boundary (262144 bytes) passes; 262145 bytes fails
{
  printf 'void mainImage(out vec4 c, in vec2 f) { c = vec4(f / iResolution.xy, 0.5, 1.0); }\n'
  head -c $((262144 - 82)) /dev/zero | tr '\0' ' '
} >"$scratch/exact-256k.glsl"
assert_eq "exact 256 KiB shader file size is 262144 bytes" "$(wc -c <"$scratch/exact-256k.glsl" | tr -d ' ')" "262144"
assert "exact 256 KiB shader file passes --check" \
  bash -c "'$GL_BIN' --check --shader '$scratch/exact-256k.glsl' >/dev/null"

cp "$scratch/exact-256k.glsl" "$scratch/over-256k.glsl"
printf ' ' >>"$scratch/over-256k.glsl"
rc_over=$("$GL_BIN" --check --shader "$scratch/over-256k.glsl" >/dev/null 2>&1; echo $?)
assert "oversized (>256 KiB) shader file is rejected cleanly" test "$rc_over" -ne 0

printf 'void main() { gl_FragColor = vec4(1.0);\0 }\n' >"$scratch/nul.frag"
rc_nul=$("$GL_BIN" --check --shader "$scratch/nul.frag" >/dev/null 2>&1; echo $?)
assert "binary/NUL-containing shader file is rejected cleanly" test "$rc_nul" -ne 0

cat >"$scratch/unbalanced.glsl" <<'EOF'
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    fragColor = vec4(1.0);
EOF
rc_unbal=$("$GL_BIN" --check --shader "$scratch/unbalanced.glsl" >/dev/null 2>&1; echo $?)
assert "shader with unbalanced braces is rejected cleanly" test "$rc_unbal" -ne 0

cat >"$scratch/no-entry.glsl" <<'EOF'
vec3 helper(vec2 uv) { return vec3(uv, 1.0); }
EOF
rc_noent=$("$GL_BIN" --check --shader "$scratch/no-entry.glsl" >/dev/null 2>&1; echo $?)
assert "shader missing mainImage and main is rejected cleanly" test "$rc_noent" -ne 0

# ------------------------------------------------------------ 4. Built-in crystal-drift & signal-field Regressions
assert "existing crystal-drift --check still passes 100%" "$GL_BIN" --check --scene crystal-drift
assert "existing signal-field --check still passes 100%" "$GL_BIN" --check --scene signal-field
assert "existing crystal-drift source dir auto-detect --check still passes" "$GL_BIN" --check "$ROOT/sources/crystal-drift"
assert "existing signal-field source dir auto-detect --check still passes" "$GL_BIN" --check "$ROOT/sources/signal-field"

# ------------------------------------------------------------ 5. Preprocessed GLES 3.00 Validation & Live Inotify Unit Tests
if command -v cc >/dev/null && [[ -f $ROOT/build/wlr-layer-shell-unstable-v1-client.h ]]; then
  cat >"$scratch/gl-shader-unit.c" <<'EOF'
#define OMARCHY_AMBIENT_GL_UNIT_TEST
#include "omarchy-ambient-gl.c"

static int g_fail = 0;
static void check(const char* name, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    if (!ok) g_fail++;
}

static bool write_file_str(const char* path, const char* s) {
    FILE* f = fopen(path, "w");
    if (!f) return false;
    fputs(s, f);
    fclose(f);
    return true;
}

static int count_substr(const char* hay, const char* needle) {
    int c = 0;
    size_t nlen = strlen(needle);
    const char* p = hay;
    while ((p = strstr(p, needle)) != NULL) {
        c++;
        p += nlen;
    }
    return c;
}

static bool near_rgb(OmRgb a, OmRgb b, float eps) {
    return fabsf(a.r - b.r) <= eps && fabsf(a.g - b.g) <= eps && fabsf(a.b - b.b) <= eps;
}

int main(int argc, char** argv) {
    const char* dir = (argc > 1) ? argv[1] : "/tmp";
    char vert_out[512], frag1_out[512], frag2_out[512], frag3_out[512], frag4_out[512];
    snprintf(vert_out, sizeof(vert_out), "%s/gen.vert", dir);
    snprintf(frag1_out, sizeof(frag1_out), "%s/gen_shadertoy.frag", dir);
    snprintf(frag2_out, sizeof(frag2_out), "%s/gen_sandbox.frag", dir);
    snprintf(frag3_out, sizeof(frag3_out), "%s/gen_theme.frag", dir);
    snprintf(frag4_out, sizeof(frag4_out), "%s/gen_es300.frag", dir);
    write_file_str(vert_out, CUSTOM_VERT_SRC);

    char p1[512], p2[512], p3[512], p4[512];
    snprintf(p1, sizeof(p1), "%s/plasma.glsl", dir);
    snprintf(p2, sizeof(p2), "%s/sandbox.frag", dir);
    snprintf(p3, sizeof(p3), "%s/omarchy-theme.glsl", dir);
    snprintf(p4, sizeof(p4), "%s/es300-out.frag", dir);

    char *g1 = NULL, *g2 = NULL, *g3 = NULL, *g4 = NULL;
    int e1 = 0, e2 = 0, e3 = 0, e4 = 0;
    char err[256];

    bool ok1 = load_and_preprocess_custom_shader(p1, &g1, &e1, err, sizeof(err));
    bool ok2 = load_and_preprocess_custom_shader(p2, &g2, &e2, err, sizeof(err));
    bool ok3 = load_and_preprocess_custom_shader(p3, &g3, &e3, err, sizeof(err));
    bool ok4 = load_and_preprocess_custom_shader(p4, &g4, &e4, err, sizeof(err));

    check("all 4 shader flavors preprocess cleanly into #version 300 es",
          ok1 && ok2 && ok3 && ok4 &&
          e1 == SHADER_ENTRY_MAIN_IMAGE &&
          e2 == SHADER_ENTRY_MAIN &&
          e3 == SHADER_ENTRY_MAIN_IMAGE &&
          e4 == SHADER_ENTRY_MAIN);

    check("preprocessed shaders strip leading #version and duplicate precision directives",
          g2 && strncmp(g2, "#version 300 es\n", 16) == 0 &&
          count_substr(g2, "#version") == 1 &&
          count_substr(g2, "precision mediump") == 0 &&
          count_substr(g2, "GL_OES_standard_derivatives") == 0);

    check("user-declared uniforms (u_time, u_resolution, u_theme_accent, u_theme_palette) are not redeclared",
          g2 && count_substr(g2, "uniform float u_time;") == 1 &&
          count_substr(g2, "uniform vec2 u_resolution;") == 1 &&
          g3 && count_substr(g3, "uniform vec3 u_theme_accent;") == 1 &&
          count_substr(g3, "uniform vec3 u_theme_palette[16];") == 1 &&
          count_substr(g3, "uniform vec3 u_theme_bg;") == 1 &&
          count_substr(g3, "uniform vec3 u_theme_fg;") == 1);

    check("wrappers apply om_priv_preview_mask slant-clip and fragColor.a = 1.0",
          g1 && strstr(g1, "om_priv_c.a = 1.0;") != NULL &&
          strstr(g1, "om_priv_preview_mask(") != NULL &&
          g2 && strstr(g2, "#define gl_FragColor om_priv_gl_FragColor") != NULL &&
          strstr(g2, "om_priv_preview_mask(") != NULL &&
          g4 && count_substr(g4, "out vec4") == 1);

    if (g1) write_file_str(frag1_out, g1);
    if (g2) write_file_str(frag2_out, g2);
    if (g3) write_file_str(frag3_out, g3);
    if (g4) write_file_str(frag4_out, g4);
    free(g1); free(g2); free(g3); free(g4);

    // Ported Shadertoy file defining BOTH mainImage() helper and void main()
    const char* dual_src =
        "void mainImage(out vec4 c, in vec2 f) { c = vec4(f / iResolution.xy, 0.0, 1.0); }\n"
        "void main() { mainImage(gl_FragColor, gl_FragCoord.xy); }\n";
    char* g_dual = NULL;
    int e_dual = 0;
    bool ok_dual = preprocess_custom_shader_source(dual_src, strlen(dual_src), &g_dual, &e_dual, err, sizeof(err));
    char frag5_out[512];
    snprintf(frag5_out, sizeof(frag5_out), "%s/gen_dual.frag", dir);
    if (g_dual) write_file_str(frag5_out, g_dual);
    check("shader defining both mainImage and void main wraps main without duplicate main() error",
          ok_dual && e_dual == SHADER_ENTRY_MAIN);
    free(g_dual);

    // Live Omarchy theme color extraction & inotify hot-reload detection (theme + shader file)
    char tdir_a[512], tdir_b[512], om_root[512], st_cur[512], toml_a[768], toml_b[768], link_p[768];
    snprintf(tdir_a, sizeof(tdir_a), "%s/th_a", dir);
    snprintf(tdir_b, sizeof(tdir_b), "%s/th_b", dir);
    snprintf(om_root, sizeof(om_root), "%s/omarchy", dir);
    snprintf(st_cur, sizeof(st_cur), "%s/omarchy/current", dir);
    mkdir(tdir_a, 0755); mkdir(tdir_b, 0755); mkdir(om_root, 0755); mkdir(st_cur, 0755);
    snprintf(toml_a, sizeof(toml_a), "%s/colors.toml", tdir_a);
    snprintf(toml_b, sizeof(toml_b), "%s/colors.toml", tdir_b);
    snprintf(link_p, sizeof(link_p), "%s/theme", st_cur);

    write_file_str(toml_a,
        "background = \"#111522\"\n"
        "foreground = \"#dde4f8\"\n"
        "accent = \"#ff6688\"\n"
        "color0 = \"#111522\"\n"
        "color4 = \"#4488ff\"\n"
        "color13 = \"#ee88ff\"\n");
    write_file_str(toml_b,
        "background = \"#faf6ee\"\n"
        "foreground = \"#1e222a\"\n"
        "accent = \"#108870\"\n"
        "color0 = \"#efe9dc\"\n"
        "color4 = \"#2060b0\"\n");

    unlink(link_p);
    if (symlink(tdir_a, link_p) != 0) {}
    setenv("XDG_STATE_HOME", dir, 1);
    unsetenv("OMARCHY_AMBIENT_THEME");

    App app;
    memset(&app, 0, sizeof(app));
    app.scene_kind = SCENE_CUSTOM_SHADER;
    app.inotify_fd = -1;
    app.wd_state_current = -1;
    app.wd_theme_dir = -1;
    app.wd_shader_dir = -1;
    app.hypr_fd = -1;
    app.timer_fd = -1;
    app.chosen_output_idx = -1;
    app.scale_120 = 120;
    app.int_scale = 1;
    app.logical_w = 1920;
    app.logical_h = 1080;
    app.rest_fps = 10;
    snprintf(app.shader_path, sizeof(app.shader_path), "%s", p1);

    load_gl_theme_colors(&app.theme);
    check("load_gl_theme_colors populates u_theme_bg, u_theme_fg, u_theme_accent, and 16 ANSI palette slots",
          near_rgb(app.theme.bg_srgb, om_hex_lit(0x111522), 1e-3f) &&
          near_rgb(app.theme.fg_srgb, om_hex_lit(0xdde4f8), 1e-3f) &&
          near_rgb(app.theme.accent_srgb, om_hex_lit(0xff6688), 1e-3f) &&
          near_rgb(app.theme.ansi_srgb[0], om_hex_lit(0x111522), 1e-3f) &&
          near_rgb(app.theme.ansi_srgb[4], om_hex_lit(0x4488ff), 1e-3f) &&
          near_rgb(app.theme.ansi_srgb[13], om_hex_lit(0xee88ff), 1e-3f));

    theme_watch_init(&app);
    app.need_redraw = false;
    char link_tmp[768];
    snprintf(link_tmp, sizeof(link_tmp), "%s/theme.tmp", st_cur);
    unlink(link_tmp);
    if (symlink(tdir_b, link_tmp) == 0) rename(link_tmp, link_p);
    theme_watch_drain(&app);
    check("inotify reloads live theme colors for custom shader on atomic symlink swap",
          app.need_redraw &&
          near_rgb(app.theme.bg_srgb, om_hex_lit(0xfaf6ee), 1e-3f) &&
          near_rgb(app.theme.fg_srgb, om_hex_lit(0x1e222a), 1e-3f) &&
          near_rgb(app.theme.accent_srgb, om_hex_lit(0x108870), 1e-3f) &&
          near_rgb(app.theme.ansi_srgb[0], om_hex_lit(0xefe9dc), 1e-3f));

    app.need_redraw = false;
    write_file_str(p1, "void mainImage(out vec4 c, in vec2 f) { c = vec4(1.0); }\n");
    theme_watch_drain(&app);
    if (app.inotify_fd >= 0) close(app.inotify_fd);
    check("inotify detects live shader file edit and schedules redraw", app.need_redraw);

    return g_fail ? 1 : 0;
}
EOF

  cc -O2 -std=gnu11 -Wall -Wextra \
    -I"$ROOT/gl" -I"$ROOT/build" -I"$ROOT/svg" -I"$ROOT/video" \
    "$scratch/gl-shader-unit.c" \
    "$ROOT/build/wlr-layer-shell-unstable-v1.c" \
    "$ROOT/build/xdg-shell.c" \
    "$ROOT/build/fractional-scale-v1.c" \
    "$ROOT/build/viewporter.c" \
    $(pkg-config --cflags --libs egl glesv2 wayland-client wayland-egl) \
    -lm -Wl,--as-needed -o "$scratch/gl-shader-unit" >"$scratch/gl-shader-unit.cc.log" 2>&1
  unit_cc_rc=$?
  [[ -s $scratch/gl-shader-unit.cc.log ]] && cat "$scratch/gl-shader-unit.cc.log" >&2
  assert "C11 shader unit test binary compiles with 0 warnings and 0 errors" \
    test $unit_cc_rc -eq 0 -a ! -s "$scratch/gl-shader-unit.cc.log"

  "$scratch/gl-shader-unit" "$scratch" >"$scratch/gl-shader-unit.out" 2>&1
  unit_rc=$?
  cat "$scratch/gl-shader-unit.out"
  assert "C11 shader unit assertions pass 100%" test $unit_rc -eq 0

  if command -v glslangValidator >/dev/null; then
    for frag in gen_shadertoy.frag gen_sandbox.frag gen_theme.frag gen_es300.frag gen_dual.frag; do
      assert "glslangValidator links CUSTOM_VERT_SRC + $frag as valid GLSL ES 3.00" \
        bash -c "glslangValidator -l '$scratch/gen.vert' '$scratch/$frag' >/dev/null"
    done
  fi
fi

finish_tests
