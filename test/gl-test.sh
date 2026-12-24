#!/bin/bash

# Native GLES 3.0 engine (gl/omarchy-ambient-gl.c) for crystal-drift & signal-field:
# 0-warning compilation, ldd hygiene (zero GTK/WebKit/librsvg/cairo/pango/mpv/libav),
# headless --check CLI validation, theme color parsing + live inotify reload,
# Three.js mathematical parity, pointer/occlusion/DPMS rest invariants, and
# GPU/CPU governor + wp_viewport render-scale caps. CPU-only (zero GPU/Wayland needed).

source "$(dirname "$0")/lib.sh"

GL_SRC=$ROOT/gl/omarchy-ambient-gl.c
GL_BIN=$ROOT/build/omarchy-ambient-gl

assert "gl/omarchy-ambient-gl.c exists" test -f "$GL_SRC"

# ------------------------------------------------------------ 1. Compile & ldd hygiene
if command -v cc >/dev/null && [[ -f $ROOT/build/wlr-layer-shell-unstable-v1-client.h ]]; then
  cc -O2 -std=gnu11 -Wall -Wextra \
    -I"$ROOT/build" -I"$ROOT/svg" -I"$ROOT/video" \
    "$GL_SRC" \
    "$ROOT/build/wlr-layer-shell-unstable-v1.c" \
    "$ROOT/build/xdg-shell.c" \
    "$ROOT/build/fractional-scale-v1.c" \
    "$ROOT/build/viewporter.c" \
    $(pkg-config --cflags --libs egl glesv2 wayland-client wayland-egl) \
    -lm -Wl,--as-needed -o "$scratch/omarchy-ambient-gl" >"$scratch/gl-cc.log" 2>&1
  cc_rc=$?
  [[ -s $scratch/gl-cc.log ]] && cat "$scratch/gl-cc.log" >&2
  assert "omarchy-ambient-gl compiles with 0 warnings and 0 errors" test $cc_rc -eq 0 -a ! -s "$scratch/gl-cc.log"
  [[ -x $GL_BIN ]] || GL_BIN=$scratch/omarchy-ambient-gl
fi

assert "build/omarchy-ambient-gl binary is executable" test -x "$GL_BIN"

ldd_out=$(ldd "$GL_BIN" 2>&1)
assert "ldd links wayland-client, wayland-egl, EGL, and GLESv2" \
  bash -c "grep -q 'libwayland-client' <<<'$ldd_out' && grep -q 'libwayland-egl' <<<'$ldd_out' && grep -q 'libEGL' <<<'$ldd_out' && grep -q 'libGLESv2' <<<'$ldd_out'"
assert "ldd has ZERO gtk/webkit/rsvg/cairo/pango/glib/pixbuf/xml2/mpv/libav*" \
  bash -c "! grep -qiE 'gtk|gdk|webkit|javascriptcore|soup|rsvg|cairo|pango|glib|gobject|gio|pixbuf|xml2|mpv|libav|libswscale|libswresample|epoxy' <<<'$ldd_out'"

# ------------------------------------------------------------ 2. Headless --check & CLI contract
assert "--help prints usage and exits 0" bash -c "'$GL_BIN' --help | grep -q 'omarchy-ambient-gl'"
assert "--check validates --scene crystal-drift" "$GL_BIN" --check --scene crystal-drift
assert "--check validates --scene signal-field" "$GL_BIN" --check --scene signal-field
assert "--check validates --scene=crystal-drift" "$GL_BIN" --check --scene=crystal-drift
assert "--check validates --scene=signal-field" "$GL_BIN" --check --scene=signal-field
assert "--check auto-detects crystal-drift from source directory" "$GL_BIN" --check "$ROOT/sources/crystal-drift"
assert "--check auto-detects signal-field from source directory" "$GL_BIN" --check "$ROOT/sources/signal-field/"
assert "--check auto-detects crystal-drift from file inside source dir" "$GL_BIN" --check "$ROOT/sources/crystal-drift/index.html"
assert "--check auto-detects signal-field from scene.js path" "$GL_BIN" --check "$ROOT/sources/signal-field/scene.js"
assert "--check auto-detects scene from OMARCHY_AMBIENT_SOURCE env" \
  env OMARCHY_AMBIENT_SOURCE=crystal-drift "$GL_BIN" --check
assert "--check auto-detects scene from OMARCHY_AMBIENT_SOURCE_DIR env" \
  env OMARCHY_AMBIENT_SOURCE_DIR="$ROOT/sources/signal-field" "$GL_BIN" --check

assert "--check accepts full CLI flag suite" \
  "$GL_BIN" --check --scene crystal-drift \
    --output eDP-1 --layer background --namespace omarchy-ambient-gl-custom \
    --fps 60 --rest-fps 12 --preview 28 --preview-rect 100,200,768,475 --fade-in 300

assert "--check succeeds with OMARCHY_AMBIENT_SETTING_REST_FPS=0" \
  env OMARCHY_AMBIENT_SETTING_REST_FPS=0 "$GL_BIN" --check --scene signal-field
assert "--check succeeds with --fps auto" \
  "$GL_BIN" --check --scene signal-field --fps auto

# Invalid scene & option rejections
assert_eq "rejects missing scene with exit code 2" \
  "$("$GL_BIN" --check >/dev/null 2>&1; echo $?)" "2"
assert_eq "rejects unknown --scene with exit code 2" \
  "$("$GL_BIN" --check --scene neon-city >/dev/null 2>&1; echo $?)" "2"
assert_eq "rejects invalid positional directory even if OMARCHY_AMBIENT_SOURCE is valid" \
  "$(OMARCHY_AMBIENT_SOURCE=crystal-drift "$GL_BIN" --check "$ROOT/sources/kyoto-nocturne" >/dev/null 2>&1; echo $?)" "2"
assert_eq "rejects invalid --fps 900 with exit code 2" \
  "$("$GL_BIN" --check --scene crystal-drift --fps 900 >/dev/null 2>&1; echo $?)" "2"
assert_eq "rejects invalid --layer bogus with exit code 2" \
  "$("$GL_BIN" --check --scene crystal-drift --layer bogus >/dev/null 2>&1; echo $?)" "2"
assert_eq "rejects malformed --preview-rect with exit code 2" \
  "$("$GL_BIN" --check --scene crystal-drift --preview-rect 10,20,30 >/dev/null 2>&1; echo $?)" "2"
assert_eq "rejects unknown CLI flag with exit code 2" \
  "$("$GL_BIN" --check --scene crystal-drift --not-a-flag >/dev/null 2>&1; echo $?)" "2"

# ------------------------------------------------------------ 3. C11 CPU Unit Tests
if command -v cc >/dev/null && [[ -f $ROOT/build/wlr-layer-shell-unstable-v1-client.h ]]; then
  cat >"$scratch/gl-unit.c" <<'EOF'
#define OMARCHY_AMBIENT_GL_UNIT_TEST
#include "omarchy-ambient-gl.c"

static int g_fail = 0;
static void check(const char* name, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    if (!ok) g_fail++;
}

static bool write_text_file(const char* path, const char* content) {
    FILE* f = fopen(path, "w");
    if (!f) return false;
    fputs(content, f);
    fclose(f);
    return true;
}

static bool near_f(float a, float b, float eps) {
    return fabsf(a - b) <= eps;
}

static bool near_rgb(OmRgb a, OmRgb b, float eps) {
    return near_f(a.r, b.r, eps) && near_f(a.g, b.g, eps) && near_f(a.b, b.b, eps);
}

static App make_test_app(int scene_kind, const char* rest_env) {
    App app;
    memset(&app, 0, sizeof(app));
    app.scene_kind = scene_kind;
    app.inotify_fd = -1;
    app.wd_state_current = -1;
    app.wd_theme_dir = -1;
    app.hypr_fd = -1;
    app.timer_fd = -1;
    app.chosen_output_idx = -1;
    app.scale_120 = 120;
    app.int_scale = 1;
    app.logical_w = 1920;
    app.logical_h = 1080;
    app.visible_pct = 100.0f;
    app.battery_mode = BAT_MODE_20FPS;
    app.gov.fds[0] = app.gov.fds[1] = app.gov.fds[2] = -1;
    app.gov.active_fps = 60;
    app.last_pointer_time = -10.0;
    app.rest_fps = parse_rest_fps_str(rest_env, 10, &app.has_custom_rest_fps);
    load_gl_theme_colors(&app.theme);
    init_scene_simulation(&app, 0xCAFEBABEu);
    return app;
}

int main(int argc, char** argv) {
    const char* scratch = (argc > 1) ? argv[1] : "/tmp";

    // 1. Theme color parsing & live inotify reload
    char theme_dir_a[512], theme_dir_b[512], state_cur[512];
    char toml_a[1024], toml_b[1024], link_theme[1024];
    snprintf(theme_dir_a, sizeof(theme_dir_a), "%s/theme_a", scratch);
    snprintf(theme_dir_b, sizeof(theme_dir_b), "%s/theme_b", scratch);
    snprintf(state_cur, sizeof(state_cur), "%s/omarchy/current", scratch);
    mkdir(theme_dir_a, 0755);
    mkdir(theme_dir_b, 0755);
    char om_parent[512];
    snprintf(om_parent, sizeof(om_parent), "%s/omarchy", scratch);
    mkdir(om_parent, 0755);
    mkdir(state_cur, 0755);

    snprintf(toml_a, sizeof(toml_a), "%s/colors.toml", theme_dir_a);
    snprintf(toml_b, sizeof(toml_b), "%s/colors.toml", theme_dir_b);
    snprintf(link_theme, sizeof(link_theme), "%s/theme", state_cur);

    write_text_file(toml_a,
        "background = \"#101420\"\n"
        "foreground = \"#d0d8f0\"\n"
        "bright_foreground = \"#eef2ff\"\n"
        "accent = \"#ff5577\"\n"
        "blue = \"#3388ff\"\n"
        "magenta = \"#aa55ff\"\n"
        "bright_magenta = \"#dd77ff\"\n");
    write_text_file(toml_b,
        "background = \"#f5f2e8\"\n"
        "foreground = \"#22252a\"\n"
        "accent = \"#208060\"\n"
        "blue = \"#1860a0\"\n"
        "magenta = \"#903070\"\n");

    unlink(link_theme);
    if (symlink(theme_dir_a, link_theme) != 0) {}
    setenv("XDG_STATE_HOME", scratch, 1);
    unsetenv("OMARCHY_AMBIENT_THEME");

    GlThemeColors tc;
    load_gl_theme_colors(&tc);
    check("theme colors parse background, 4-entry crystal palette, and signal-field low/high",
          !tc.is_light &&
          near_rgb(tc.bg_srgb, om_hex_lit(0x101420), 1e-3f) &&
          tc.palette_count == 4 &&
          near_rgb(tc.palette_srgb[0], om_hex_lit(0xff5577), 1e-3f) &&
          near_rgb(tc.palette_srgb[1], om_hex_lit(0x3388ff), 1e-3f) &&
          near_rgb(tc.palette_srgb[2], om_hex_lit(0xaa55ff), 1e-3f) &&
          near_rgb(tc.palette_srgb[3], om_hex_lit(0xdd77ff), 1e-3f) &&
          near_rgb(tc.star_srgb, om_hex_lit(0xd0d8f0), 1e-3f));

    // Exact 4-stop vertical sky gradient invariants
    OmRgb s0 = eval_signal_sky_gradient(&tc, 0.0f);
    OmRgb s30 = eval_signal_sky_gradient(&tc, 0.30f);
    OmRgb s38 = eval_signal_sky_gradient(&tc, 0.38f);
    OmRgb s75 = eval_signal_sky_gradient(&tc, 0.75f);
    OmRgb s100 = eval_signal_sky_gradient(&tc, 1.0f);
    OmRgb want30 = rgb_linear_to_srgb(rgb_lerp(tc.bg_lin, tc.high_lin, 0.10f));
    OmRgb want38 = rgb_linear_to_srgb(rgb_lerp(tc.bg_lin, tc.low_lin, 0.22f));
    check("signal-field 4-stop sky gradient matches linear-sRGB lerp stops at 0, 0.30, 0.38, 0.75..1.0",
          near_rgb(s0, tc.bg_srgb, 1e-5f) &&
          near_rgb(s30, want30, 1e-5f) &&
          near_rgb(s38, want38, 1e-5f) &&
          near_rgb(s75, tc.bg_srgb, 1e-5f) &&
          near_rgb(s100, tc.bg_srgb, 1e-5f));

    // Live inotify theme reload on atomic symlink swap
    App ino_app = make_test_app(SCENE_CRYSTAL_DRIFT, NULL);
    theme_watch_init(&ino_app);
    ino_app.need_redraw = false;
    char link_tmp[1024];
    snprintf(link_tmp, sizeof(link_tmp), "%s/theme.tmp", state_cur);
    unlink(link_tmp);
    if (symlink(theme_dir_b, link_tmp) == 0) {
        rename(link_tmp, link_theme);
    }
    theme_watch_drain(&ino_app);
    if (ino_app.inotify_fd >= 0) close(ino_app.inotify_fd);
    check("inotify detects atomic theme symlink swap and reloads palette + crystal instance colors",
          ino_app.need_redraw && ino_app.theme.is_light &&
          near_rgb(ino_app.theme.bg_srgb, om_hex_lit(0xf5f2e8), 1e-3f) &&
          near_f(ino_app.crystal_colors[0], om_srgb_to_linear((float)0x20 / 255.0f), 1e-3f));

    // 2. Octahedron 24-vertex flat-shading geometry & crystal-drift simulation invariants
    float octa[CRYSTAL_VERTS * 6];
    build_octahedron_vertices(octa);
    bool octa_normals_ok = true;
    for (int f = 0; f < 8; f++) {
        const float* v0 = &octa[(f * 3 + 0) * 6];
        const float* v1 = &octa[(f * 3 + 1) * 6];
        const float* v2 = &octa[(f * 3 + 2) * 6];
        Vec3 e1 = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
        Vec3 e2 = { v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2] };
        Vec3 cn = vec3_normalize(vec3_cross(e1, e2));
        for (int k = 0; k < 3; k++) {
            const float* vk = &octa[(f * 3 + k) * 6];
            if (!near_f(cn.x, vk[3], 1e-5f) || !near_f(cn.y, vk[4], 1e-5f) || !near_f(cn.z, vk[5], 1e-5f)) {
                octa_normals_ok = false;
            }
        }
    }
    check("24 non-indexed octahedron vertices have exact CCW outward flat-shading normals", octa_normals_ok);

    App cr = make_test_app(SCENE_CRYSTAL_DRIFT, NULL);
    cr.crystals[0].y = 11.99f;
    cr.crystals[0].rise = 0.40f;
    cr.last_frame_time = 0.0;
    step_scene_simulation(&cr, 0.05);
    check("crystals rising past y > 12 wrap cleanly to y = -12",
          near_f(cr.crystals[0].y, -12.0f, 1e-5f) &&
          cr.crystals[0].x >= -16.0f && cr.crystals[0].x <= 16.0f);

    // 3. Signal-field 200x120 & low-tier 160x96 grid bounds + ray-plane y=0 hit
    float* grid_hi = (float*)malloc((size_t)SIGNAL_POINTS_HI * 2 * sizeof(float));
    build_signal_grid(grid_hi, SIGNAL_COLS_HI, SIGNAL_ROWS_HI);
    bool grid_bounds_ok = near_f(grid_hi[0], -22.0f, 1e-5f) &&
                          near_f(grid_hi[1], 6.0f, 1e-5f) &&
                          near_f(grid_hi[(SIGNAL_POINTS_HI - 1) * 2 + 0], 22.0f, 1e-5f) &&
                          near_f(grid_hi[(SIGNAL_POINTS_HI - 1) * 2 + 1], -40.0f, 1e-5f);
    free(grid_hi);
    int lo_c = 0, lo_r = 0;
    float lo_mult = 0.0f;
    signal_grid_tier(true, &lo_c, &lo_r, &lo_mult);
    check("signal-field builds exact 200x120 [-22,22]x[-40,6] grid and scaled 160x96 low-power tier",
          grid_bounds_ok && SIGNAL_POINTS_HI == 24000 && lo_c == 160 && lo_r == 96 && lo_mult > 1.0f);

    float hx = 0.0f, hz = 0.0f;
    bool hit_ok = signal_ray_ground_hit((Vec3){ 0.0f, 5.2f, 11.0f }, (Vec3){ 0.0f, -0.5f, -10.0f },
                                        50.0f, 16.0f / 9.0f, 0.0f, 0.0f, &hx, &hz);
    // Center ray from (0, 5.2, 11) through (0, -0.5, -10) hits y=0 at t = 5.2 / 5.7 => z = 11 - 21*(5.2/5.7) = -8.157895
    check("signal-field cursor ray-plane y=0 intersection hits exact world (x, z)",
          hit_ok && near_f(hx, 0.0f, 1e-5f) && near_f(hz, 11.0f - 21.0f * (5.2f / 5.7f), 1e-4f));

    // 4. Rest FPS boot, >=2px pointer jitter filter, pointer_leave immediate rest, and occlusion
    App bg = make_test_app(SCENE_CRYSTAL_DRIFT, NULL);
    check("background boots directly in rest FPS (10 AC / 6 battery)",
          compute_target_fps(&bg, 0.0) == 10);
    bg.on_battery = true;
    check("background on battery rests at 6 fps",
          compute_target_fps(&bg, 0.0) == 6);
    bg.on_battery = false;

    App bg_no_rest = make_test_app(SCENE_SIGNAL_FIELD, "0");
    check("OMARCHY_AMBIENT_SETTING_REST_FPS=0 disables rest clamp",
          compute_target_fps(&bg_no_rest, 0.0) == 60);

    struct wl_surface* fake_surf = (struct wl_surface*)(uintptr_t)0x5678;
    bg.surface = fake_surf;
    pointer_enter(&bg, NULL, 1, fake_surf, wl_fixed_from_double(500.0), wl_fixed_from_double(400.0));
    pointer_motion(&bg, NULL, 10, wl_fixed_from_double(501.0), wl_fixed_from_double(400.5));
    check("pointer_enter and <2.0px jitter keep background in 10 fps rest",
          !bg.pointer_active && compute_target_fps(&bg, 0.1) == 10);

    pointer_motion(&bg, NULL, 20, wl_fixed_from_double(900.0), wl_fixed_from_double(600.0));
    double t_move = bg.last_pointer_time;
    check(">=2.0px pointer motion wakes immediately to 60 fps active",
          bg.pointer_active && compute_target_fps(&bg, t_move) == 60);

    pointer_leave(&bg, NULL, 30, fake_surf);
    check("pointer_leave immediately drops back to 10 fps rest with zero polling",
          !bg.pointer_inside && !bg.pointer_active && compute_target_fps(&bg, t_move + 0.01) == 10);

    // Hyprland socket2 ambient>> occlusion & DRM DPMS off
    snprintf(bg.output_name, sizeof(bg.output_name), "%s", "eDP-1");
    hypr_handle_event_line(&bg, "ambient>>DP-2,covered");
    bool ignored_other = !bg.occluded;
    hypr_handle_event_line(&bg, "ambient>>eDP-1,covered");
    bool sleeps_covered = bg.occluded && compute_target_fps(&bg, t_move) == -1;
    hypr_handle_event_line(&bg, "ambient>>eDP-1,visible");
    bool wakes_visible = !bg.occluded && bg.need_redraw && compute_target_fps(&bg, t_move + 10.0) == 10;
    hypr_handle_event_line(&bg, "ambient>>eDP-1,locked");
    bool sleeps_locked = bg.occluded && compute_target_fps(&bg, t_move) == -1;
    check("Hyprland socket2 ambient>> covered/locked sleeps (-1) and visible resumes immediately",
          ignored_other && sleeps_covered && wakes_visible && sleeps_locked);

    char drm_dpms_dir[512], conn_dir[768], st_file[1024], dpms_file[1024];
    snprintf(drm_dpms_dir, sizeof(drm_dpms_dir), "%s/drm_dpms", scratch);
    snprintf(conn_dir, sizeof(conn_dir), "%s/card0-eDP-1", drm_dpms_dir);
    mkdir(drm_dpms_dir, 0755);
    mkdir(conn_dir, 0755);
    snprintf(st_file, sizeof(st_file), "%s/status", conn_dir);
    snprintf(dpms_file, sizeof(dpms_file), "%s/dpms", conn_dir);
    write_text_file(st_file, "connected\n");
    write_text_file(dpms_file, "Off\n");
    bool dpms_is_off = om_drm_output_is_dpms_off_at(drm_dpms_dir, "eDP-1");
    write_text_file(dpms_file, "On\n");
    bool dpms_is_on = !om_drm_output_is_dpms_off_at(drm_dpms_dir, "eDP-1");
    check("DRM DPMS header integration detects Off vs On connectors accurately",
          dpms_is_off && dpms_is_on);

    // 5. GPU/CPU Governor: >60Hz panel cap, Intel rc6+rc6p+rc6pp, Asahi agx_stats, AMD busy%, 60->30->20 step-down
    App hi_hz = make_test_app(SCENE_CRYSTAL_DRIFT, "0");
    hi_hz.output_count = 1;
    hi_hz.chosen_output_idx = 0;
    hi_hz.outputs[0].refresh_mhz = 144000; // 144 Hz panel
    int cap_144 = compute_target_fps(&hi_hz, 0.0);
    hi_hz.outputs[0].refresh_mhz = 48000;  // 48 Hz panel
    int cap_48 = compute_target_fps(&hi_hz, 0.0);
    check("auto FPS caps >60Hz panels (144Hz -> 60fps) and respects <60Hz panels (48Hz -> 48fps)",
          cap_144 == 60 && cap_48 == 48);

    // Intel Ivy Bridge rc6 + rc6p + rc6pp mock sysfs
    char ivb_root[512], ivb_card[640], ivb_pwr[768], f1[1024], f2[1024], f3[1024];
    snprintf(ivb_root, sizeof(ivb_root), "%s/gov_ivb", scratch);
    snprintf(ivb_card, sizeof(ivb_card), "%s/card0", ivb_root);
    snprintf(ivb_pwr, sizeof(ivb_pwr), "%s/power", ivb_card);
    mkdir(ivb_root, 0755); mkdir(ivb_card, 0755); mkdir(ivb_pwr, 0755);
    snprintf(f1, sizeof(f1), "%s/rc6_residency_ms", ivb_pwr);
    snprintf(f2, sizeof(f2), "%s/rc6p_residency_ms", ivb_pwr);
    snprintf(f3, sizeof(f3), "%s/rc6pp_residency_ms", ivb_pwr);
    write_text_file(f1, "0\n");
    write_text_file(f2, "1000\n");
    write_text_file(f3, "200\n");
    GpuGovernor gov_ivb;
    governor_init(&gov_ivb, ivb_root);
    governor_prime(&gov_ivb, 0.0, 0.0);
    write_text_file(f2, "2000\n"); // +1000 ms
    write_text_file(f3, "400\n");  // +200 ms -> +1200 ms / 2000 ms = 40% GPU busy (>35%!)
    bool tier_changed_1 = governor_tick(&gov_ivb, 2.0, 0.10);
    int fps_step1 = gov_ivb.active_fps;
    bool slow_step1 = gov_ivb.slow_gpu;
    write_text_file(f2, "3100\n"); // +1100 ms / 2000 ms = 45% GPU busy (>35%!)
    governor_tick(&gov_ivb, 4.0, 0.20);
    int fps_step2 = gov_ivb.active_fps;
    governor_close(&gov_ivb);
    check("Intel rc6+rc6p+rc6pp governor steps active FPS 60 -> 30 -> 20 when GPU > 35% and flags slow_gpu",
          tier_changed_1 && slow_step1 && fps_step1 == 30 && fps_step2 == 20);

    // Asahi agx_stats & AMD gpu_busy_percent
    char agx_root[512], agx_card[640], agx_dev[768], agx_f[1024];
    snprintf(agx_root, sizeof(agx_root), "%s/gov_agx", scratch);
    snprintf(agx_card, sizeof(agx_card), "%s/card1", agx_root);
    snprintf(agx_dev, sizeof(agx_dev), "%s/device", agx_card);
    mkdir(agx_root, 0755); mkdir(agx_card, 0755); mkdir(agx_dev, 0755);
    snprintf(agx_f, sizeof(agx_f), "%s/agx_stats", agx_dev);
    write_text_file(agx_f, "util 12.0\nbusy_ns 1000000000\n");
    GpuGovernor gov_agx;
    governor_init(&gov_agx, agx_root);
    governor_prime(&gov_agx, 0.0, 0.0);
    write_text_file(agx_f, "util 42.0\nbusy_ns 1840000000\n"); // +0.84s / 2.0s = 42% busy
    double agx_pct = 0.0;
    bool agx_ok = governor_sample_gpu(&gov_agx, 2.0, &agx_pct);
    governor_close(&gov_agx);

    char amd_root[512], amd_card[640], amd_dev[768], amd_f[1024];
    snprintf(amd_root, sizeof(amd_root), "%s/gov_amd", scratch);
    snprintf(amd_card, sizeof(amd_card), "%s/card0", amd_root);
    snprintf(amd_dev, sizeof(amd_dev), "%s/device", amd_card);
    mkdir(amd_root, 0755); mkdir(amd_card, 0755); mkdir(amd_dev, 0755);
    snprintf(amd_f, sizeof(amd_f), "%s/gpu_busy_percent", amd_dev);
    write_text_file(amd_f, "39\n");
    GpuGovernor gov_amd;
    governor_init(&gov_amd, amd_root);
    double amd_pct = 0.0;
    bool amd_ok = governor_sample_gpu(&gov_amd, 2.0, &amd_pct);
    governor_close(&gov_amd);
    check("Asahi agx_stats (busy_ns) and AMD gpu_busy_percent sample exact GPU busy %",
          agx_ok && fabs(agx_pct - 42.0) < 1e-4 && amd_ok && fabs(amd_pct - 39.0) < 1e-4);

    // 6. wp_viewport render-scale caps (1440p AC / 1080p battery, low-RAM, or slow GPU) & XRGB8888 selection
    int bw = 0, bh = 0;
    compute_render_buffer_size(2560, 1440, 240, 2, true, true, false, false, false, false, &bw, &bh);
    bool retina_ac_1440p = (bw == 2560 && bh == 1440);
    compute_render_buffer_size(2560, 1440, 240, 2, true, true, false, true, false, false, &bw, &bh);
    bool retina_bat_1080p = (bw == 1920 && bh == 1080);
    compute_render_buffer_size(2560, 1440, 240, 2, true, true, false, false, false, true, &bw, &bh);
    bool retina_slow_1080p = (bw == 1920 && bh == 1080);
    compute_render_buffer_size(1920, 1080, 120, 1, true, true, false, false, false, false, &bw, &bh);
    bool native_1080p_kept = (bw == 1920 && bh == 1080);
    check("wp_viewport caps 5K Retina to 1440p on AC and 1080p on battery/slow GPU while keeping 1080p native",
          retina_ac_1440p && retina_bat_1080p && retina_slow_1080p && native_1080p_kept);

    const EGLint mixed_alphas[3] = { 8, 0, 8 };
    const EGLint only_xrgb[1] = { 0 };
    check("non-preview picks XRGB8888 (EGL_ALPHA_SIZE=0) and preview requires alpha>=8",
          preferred_egl_alpha_size(false) == 0 &&
          preferred_egl_alpha_size(true) == 8 &&
          select_egl_config_index(mixed_alphas, 3, false) == 1 &&
          select_egl_config_index(mixed_alphas, 3, true) == 0 &&
          select_egl_config_index(only_xrgb, 1, true) == -1);

    return g_fail ? 1 : 0;
}
EOF
  cc -O2 -std=gnu11 -Wall -Wextra \
    -I"$ROOT/gl" -I"$ROOT/build" -I"$ROOT/svg" -I"$ROOT/video" \
    "$scratch/gl-unit.c" \
    "$ROOT/build/wlr-layer-shell-unstable-v1.c" \
    "$ROOT/build/xdg-shell.c" \
    "$ROOT/build/fractional-scale-v1.c" \
    "$ROOT/build/viewporter.c" \
    $(pkg-config --cflags --libs egl glesv2 wayland-client wayland-egl) \
    -lm -Wl,--as-needed -o "$scratch/gl-unit" >"$scratch/gl-unit.cc.log" 2>&1
  unit_cc_rc=$?
  [[ -s $scratch/gl-unit.cc.log ]] && cat "$scratch/gl-unit.cc.log" >&2
  assert "C11 GL unit test binary compiles with 0 warnings and 0 errors" test $unit_cc_rc -eq 0 -a ! -s "$scratch/gl-unit.cc.log"

  "$scratch/gl-unit" "$scratch" >"$scratch/gl-unit.out" 2>&1
  unit_rc=$?
  cat "$scratch/gl-unit.out"
  assert "C11 GL unit assertions pass 100%" test $unit_rc -eq 0
fi

# ------------------------------------------------------------ 4. Three.js Mathematical Parity Cross-Check
if node --version >/dev/null 2>&1 && command -v cc >/dev/null; then
  cat >"$scratch/gl-three-dump.c" <<'EOF'
#define OMARCHY_AMBIENT_GL_UNIT_TEST
#include "omarchy-ambient-gl.c"

int main(void) {
    float m[16];
    crystal_compose_matrix(m, 3.25f, -4.5f, -9.75f, 1.2f, -2.3f, 0.7f, 0.55f * 0.8f, 1.35f * 0.8f);
    printf("MAT");
    for (int i = 0; i < 16; i++) printf(" %.8f", m[i]);
    printf("\n");

    float hx = 0.0f, hz = 0.0f;
    signal_ray_ground_hit((Vec3){ 1.4f, 5.6f, 11.0f }, (Vec3){ 0.0f, -0.5f, -10.0f },
                          50.0f, 16.0f / 10.0f, -0.45f, 0.30f, &hx, &hz);
    printf("HIT %.8f %.8f\n", hx, hz);
    return 0;
}
EOF
  cc -O2 -std=gnu11 -I"$ROOT/gl" -I"$ROOT/build" -I"$ROOT/svg" -I"$ROOT/video" \
    "$scratch/gl-three-dump.c" \
    "$ROOT/build/wlr-layer-shell-unstable-v1.c" \
    "$ROOT/build/xdg-shell.c" \
    "$ROOT/build/fractional-scale-v1.c" \
    "$ROOT/build/viewporter.c" \
    $(pkg-config --cflags --libs egl glesv2 wayland-client wayland-egl) \
    -lm -Wl,--as-needed -o "$scratch/gl-three-dump"
  dump_out=$("$scratch/gl-three-dump")

  node --input-type=module - "$ROOT" "$dump_out" <<'EOF' || failures=$((failures + 1))
import { pathToFileURL } from 'node:url'
const root = process.argv[2]
const lines = process.argv[3].trim().split('\n')
const THREE = await import(pathToFileURL(`${root}/web/lib/three/three.module.js`).href)

const cMat = lines[0].split(/\s+/).slice(1).map(Number)
const cHit = lines[1].split(/\s+/).slice(1).map(Number)

const refMat = new THREE.Matrix4().compose(
  new THREE.Vector3(3.25, -4.5, -9.75),
  new THREE.Quaternion().setFromEuler(new THREE.Euler(1.2, -2.3, 0.7, 'XYZ')),
  new THREE.Vector3(0.55 * 0.8, 1.35 * 0.8, 0.55 * 0.8),
)
let maxMatErr = 0
for (let i = 0; i < 16; i++) maxMatErr = Math.max(maxMatErr, Math.abs(cMat[i] - refMat.elements[i]))

const cam = new THREE.PerspectiveCamera(50, 16 / 10, 0.1, 100)
cam.position.set(1.4, 5.6, 11.0)
cam.lookAt(0, -0.5, -10.0)
cam.updateMatrixWorld()
const ray = new THREE.Raycaster()
ray.setFromCamera(new THREE.Vector2(-0.45, 0.30), cam)
const hit = new THREE.Vector3()
ray.ray.intersectPlane(new THREE.Plane(new THREE.Vector3(0, 1, 0), 0), hit)
const hitErr = Math.max(Math.abs(cHit[0] - hit.x), Math.abs(cHit[1] - hit.z))

const ok1 = maxMatErr < 1e-5
const ok2 = hitErr < 1e-4
console.log(`${ok1 ? 'ok  ' : 'FAIL'} C crystal_compose_matrix matches THREE.Matrix4.compose (<1e-5, err=${maxMatErr})`)
console.log(`${ok2 ? 'ok  ' : 'FAIL'} C signal_ray_ground_hit matches THREE.Raycaster + Plane(y=0) (<1e-4, err=${hitErr})`)
process.exit(ok1 && ok2 ? 0 : 1)
EOF
fi

finish_tests
