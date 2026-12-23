// Preloaded into a program so its first window becomes live content: a layer
// surface stretched over one output, either behind every window and never
// taking keyboard focus (a background), or over everything with the keyboard
// to itself (a screensaver).
//
// It builds on gtk4-layer-shell's preload (vendor/gtk4-layer-shell) and adds
// what a background needs that the stock preload lacks:
//
//   OMARCHY_AMBIENT_OUTPUT     name of the output to cover (eDP-1, DP-2, ...);
//                              unset means the compositor's choice
//   OMARCHY_AMBIENT_NAMESPACE  layer namespace, omarchy-ambient by default
//   OMARCHY_AMBIENT_LAYER      bottom (default), background, top or overlay
//   OMARCHY_AMBIENT_KEYBOARD   none (default), exclusive or on_demand
//   OMARCHY_AMBIENT_RECT       x,y,width,height in logical pixels: a box at that
//                              place on the output instead of all of it, as the
//                              selector's live preview of an HTML scene is
//   OMARCHY_AMBIENT_FPS_LABEL  1: the frame rate is shown over the program while the
//                              selector's F is on (omarchy-ambient layer sets it;
//                              the web host, which shows its own, does not)
//
// SDL 3 also exports every toplevel it creates through xdg-foreign, which a
// layer surface cannot be, and the compositor then drops the connection. The
// export is answered with a stub here so SDL programs (emulators, games) run.
//
// Programs like SDL and mpv also inhibit idle while they show something. Live
// content must not keep the screen awake, hold off the screensaver or the
// lock, so idle inhibitors are answered with a stub as well. So is text input:
// SDL enables it whenever it gets the keyboard, which wakes the input method,
// and Hyprland takes the input method's reply for user activity. That ended a
// screensaver each time a program in it took the keyboard.
//
// The output handed to the compositor must be one the program bound itself:
// the compositor names it in wl_surface.enter, and a program like mpv crashes
// on an output it never saw. So the program's own output binds are recorded,
// and a private bind is only used to learn which global carries the name.

#define _GNU_SOURCE
#include "fps_label.h"
#include "layer-surface.h"
#include "libwayland-shim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-client.h>

#define MAX_OUTPUTS 32

struct output_search {
    const char* name;
    uint32_t found; // the matching output's global name, 0 if none
    struct wl_output* bound[MAX_OUTPUTS];
    uint32_t globals[MAX_OUTPUTS];
    int count;
};

// The outputs the program bound, by global name.
struct program_output {
    uint32_t global;
    struct wl_proxy* proxy;
};

static struct output_search search;
static struct program_output program_outputs[MAX_OUTPUTS];
static int program_output_count = 0;
static bool searching = false;
static bool forwarding_bind = false;
static bool created = false;

static void output_geometry(void* data, struct wl_output* output, int32_t x, int32_t y, int32_t width_mm,
                            int32_t height_mm, int32_t subpixel, const char* make, const char* model,
                            int32_t transform) {
    (void)data, (void)output, (void)x, (void)y, (void)width_mm, (void)height_mm, (void)subpixel, (void)make,
        (void)model, (void)transform;
}

static void output_mode(void* data, struct wl_output* output, uint32_t flags, int32_t width, int32_t height,
                        int32_t refresh) {
    (void)data, (void)output, (void)flags, (void)width, (void)height, (void)refresh;
}

static void output_done(void* data, struct wl_output* output) {
    (void)data, (void)output;
}

static void output_scale(void* data, struct wl_output* output, int32_t factor) {
    (void)data, (void)output, (void)factor;
}

static void output_name(void* data, struct wl_output* output, const char* name) {
    struct output_search* self = data;
    for (int i = 0; i < self->count; i++) {
        if (self->bound[i] == output && !self->found && strcmp(name, self->name) == 0) {
            self->found = self->globals[i];
        }
    }
}

static void output_description(void* data, struct wl_output* output, const char* description) {
    (void)data, (void)output, (void)description;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

static void registry_global(void* data, struct wl_registry* registry, uint32_t id, const char* interface,
                            uint32_t version) {
    struct output_search* self = data;
    // Output names arrived in wl_output version 4.
    if (strcmp(interface, wl_output_interface.name) == 0 && version >= 4 && self->count < MAX_OUTPUTS) {
        struct wl_output* output = wl_registry_bind(registry, id, &wl_output_interface, 4);
        wl_output_add_listener(output, &output_listener, self);
        self->globals[self->count] = id;
        self->bound[self->count++] = output;
    }
}

static void registry_global_remove(void* data, struct wl_registry* registry, uint32_t id) {
    (void)data, (void)registry, (void)id;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

// Learns which global is the named output from private binds on a private
// queue, which the program never sees, then hands back the program's own
// proxy for that global.
static struct wl_output* find_output(struct wl_display* display, const char* name) {
    struct wl_event_queue* queue = wl_display_create_queue(display);
    struct wl_display* wrapper = wl_proxy_create_wrapper(display);
    wl_proxy_set_queue((struct wl_proxy*)wrapper, queue);

    searching = true;
    search.name = name;
    struct wl_registry* registry = wl_display_get_registry(wrapper);
    wl_registry_add_listener(registry, &registry_listener, &search);
    wl_display_roundtrip_queue(display, queue); // globals, and the binds they cause
    wl_display_roundtrip_queue(display, queue); // the bound outputs' names
    searching = false;

    for (int i = 0; i < search.count; i++) {
        wl_output_release(search.bound[i]);
    }
    wl_registry_destroy(registry);
    wl_proxy_wrapper_destroy(wrapper);
    wl_event_queue_destroy(queue);

    if (!search.found) {
        fprintf(stderr, "omarchy-ambient-layer: no output named %s, using the compositor's choice\n", name);
        return NULL;
    }
    for (int i = 0; i < program_output_count; i++) {
        if (program_outputs[i].global == search.found) {
            return (struct wl_output*)program_outputs[i].proxy;
        }
    }
    fprintf(stderr, "omarchy-ambient-layer: the program never bound %s, using the compositor's choice\n", name);
    return NULL;
}

// wl_registry.bind of a wl_output: forward it, and remember which global the
// program's proxy stands for.
static bool record_output_bind(void* data, struct wl_proxy* proxy, uint32_t opcode,
                               const struct wl_interface* created_interface, uint32_t created_version, uint32_t flags,
                               union wl_argument* args, struct wl_proxy** ret_proxy) {
    (void)data;
    if (searching || forwarding_bind || !created_interface || strcmp(created_interface->name, wl_output_interface.name) != 0) {
        return false;
    }

    forwarding_bind = true;
    *ret_proxy = wl_proxy_marshal_array_flags(proxy, opcode, created_interface, created_version, flags, args);
    forwarding_bind = false;

    if (*ret_proxy && program_output_count < MAX_OUTPUTS) {
        program_outputs[program_output_count++] = (struct program_output){args[0].u, *ret_proxy};
    }
    return true;
}

static const char* env_or(const char* name, const char* fallback) {
    const char* value = getenv(name);
    return value && *value ? value : fallback;
}

static enum zwlr_layer_shell_v1_layer layer_from_env(void) {
    const char* layer = env_or("OMARCHY_AMBIENT_LAYER", "bottom");
    if (strcmp(layer, "background") == 0) return ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
    if (strcmp(layer, "top") == 0) return ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    if (strcmp(layer, "overlay") == 0) return ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    return ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
}

static enum zwlr_layer_surface_v1_keyboard_interactivity keyboard_from_env(void) {
    const char* keyboard = env_or("OMARCHY_AMBIENT_KEYBOARD", "none");
    if (strcmp(keyboard, "exclusive") == 0) return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
    if (strcmp(keyboard, "on_demand") == 0) return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
    return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
}

static struct geom_size_t no_preferred_size(struct layer_surface_t* surface) {
    (void)surface;
    return (struct geom_size_t){0};
}

// A box from OMARCHY_AMBIENT_RECT, read once; zero width when unset or malformed.
static struct {
    int x, y, width, height;
} rect;

static bool rect_from_env(void) {
    const char* value = getenv("OMARCHY_AMBIENT_RECT");
    char end;
    if (!value || sscanf(value, "%d,%d,%d,%d%c", &rect.x, &rect.y, &rect.width, &rect.height, &end) != 4 ||
        rect.x < 0 || rect.y < 0 || rect.width <= 0 || rect.height <= 0) {
        rect.width = 0;
        return false;
    }
    return true;
}

static struct geom_size_t rect_size(struct layer_surface_t* surface) {
    (void)surface;
    return (struct geom_size_t){rect.width, rect.height};
}

// The frame rate over a program that shows none: its frames are the commits of
// its window. The objects are this library's own, on a queue of their own.
static struct {
    OmFpsLabel label;
    struct layer_surface_t* layer;
    struct wl_surface* parent;
    struct wl_display* display;
    struct wl_event_queue* queue;
    struct wl_compositor* compositor;
    struct wl_subcompositor* subcompositor;
    struct wl_shm* shm;
} fps;

static void fps_global(void* data, struct wl_registry* registry, uint32_t id, const char* interface, uint32_t version) {
    (void)data;
    if (strcmp(interface, wl_compositor_interface.name) == 0 && version >= 3) {
        fps.compositor = wl_registry_bind(registry, id, &wl_compositor_interface, 3);
    } else if (strcmp(interface, wl_subcompositor_interface.name) == 0) {
        fps.subcompositor = wl_registry_bind(registry, id, &wl_subcompositor_interface, 1);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        fps.shm = wl_registry_bind(registry, id, &wl_shm_interface, 1);
    }
}

static const struct wl_registry_listener fps_listener = {.global = fps_global, .global_remove = registry_global_remove};

static void fps_watch(struct wl_surface* parent, struct layer_surface_t* layer) {
    fps.display = libwayland_shim_proxy_get_display((struct wl_proxy*)parent);
    fps.queue = wl_display_create_queue(fps.display);
    struct wl_display* wrapper = wl_proxy_create_wrapper(fps.display);
    wl_proxy_set_queue((struct wl_proxy*)wrapper, fps.queue);
    struct wl_registry* registry = wl_display_get_registry(wrapper);
    wl_registry_add_listener(registry, &fps_listener, NULL);
    wl_display_roundtrip_queue(fps.display, fps.queue);
    wl_registry_destroy(registry);
    wl_proxy_wrapper_destroy(wrapper);
    fps.layer = layer;
    fps.parent = parent;
}

// By its id: Mesa draws through a wrapper of the window's proxy.
static bool fps_is_parent(struct wl_proxy* proxy) {
    return fps.parent && wl_proxy_get_id(proxy) == wl_proxy_get_id((struct wl_proxy*)fps.parent);
}

static bool count_commit(void* data, struct wl_proxy* proxy, uint32_t opcode, const struct wl_interface* created_interface,
                         uint32_t created_version, uint32_t flags, union wl_argument* args, struct wl_proxy** ret_proxy) {
    (void)data, (void)opcode, (void)created_interface, (void)created_version, (void)flags, (void)args, (void)ret_proxy;
    if (fps_is_parent(proxy)) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        wl_display_dispatch_queue_pending(fps.display, fps.queue);
        om_fps_label_frame(&fps.label, fps.compositor, fps.subcompositor, fps.shm, fps.parent,
                           fps.layer->last_layer_configured_size.height, (double)now.tv_sec + (double)now.tv_nsec / 1e9);
    }
    return false;
}

// The label goes before the window it is on.
static bool forget_surface(void* data, struct wl_proxy* proxy, uint32_t opcode, const struct wl_interface* created_interface,
                           uint32_t created_version, uint32_t flags, union wl_argument* args, struct wl_proxy** ret_proxy) {
    (void)data, (void)opcode, (void)created_interface, (void)created_version, (void)flags, (void)args, (void)ret_proxy;
    if (fps_is_parent(proxy)) {
        fps.parent = NULL;
        om_fps_label_drop(&fps.label);
    }
    return false;
}

static struct layer_surface_t* make_background(struct wl_surface* wl_surface) {
    // Only the program's first window becomes the background; any later one
    // (a dialog, a second window) stays an ordinary window.
    if (created) {
        return NULL;
    }
    created = true;

    struct layer_surface_t* self = malloc(sizeof(struct layer_surface_t));
    *self = layer_surface_make();
    self->get_preferred_size = no_preferred_size;
    layer_surface_set_name_space(self, env_or("OMARCHY_AMBIENT_NAMESPACE", "omarchy-ambient"));
    layer_surface_set_layer(self, layer_from_env());
    if (rect_from_env()) {
        self->get_preferred_size = rect_size;
        layer_surface_set_anchor(self, (struct geom_edges_t){.left = true, .top = true});
        layer_surface_set_margin(self, (struct geom_edges_t){.left = rect.x, .top = rect.y});
    } else {
        layer_surface_set_anchor(self, (struct geom_edges_t){.left = true, .right = true, .top = true, .bottom = true});
    }
    layer_surface_set_exclusive_zone(self, -1);
    layer_surface_set_keyboard_mode(self, keyboard_from_env());

    const char* output = getenv("OMARCHY_AMBIENT_OUTPUT");
    if (output && *output) {
        layer_surface_set_output(self, find_output(libwayland_shim_proxy_get_display((struct wl_proxy*)wl_surface), output));
    }
    if (!rect.width && strcmp(env_or("OMARCHY_AMBIENT_FPS_LABEL", "0"), "1") == 0) {
        fps_watch(wl_surface, self);
    }
    return self;
}

// zxdg_exporter_v2.export_toplevel: hand back a stub zxdg_exported_v2 that
// never gets a handle, as a compositor without xdg-foreign would. The same
// stub answers zwp_idle_inhibit_manager_v1.create_inhibitor and
// zwp_text_input_manager_v3.get_text_input, so neither reaches the compositor.
static bool stub_object(void* data, struct wl_proxy* proxy, uint32_t opcode, const struct wl_interface* created_interface,
                        uint32_t created_version, uint32_t flags, union wl_argument* args, struct wl_proxy** ret_proxy) {
    (void)data, (void)opcode, (void)flags, (void)args;
    *ret_proxy = libwayland_shim_create_client_proxy(proxy, created_interface, created_version, NULL, NULL, NULL);
    return true;
}

// Hooks match requests by interface name, so the interface needs no more
// than that.
static const struct wl_interface zxdg_exporter_v2_interface = {.name = "zxdg_exporter_v2"};
#define ZXDG_EXPORTER_V2_EXPORT_TOPLEVEL 1
static const struct wl_interface zwp_idle_inhibit_manager_v1_interface = {.name = "zwp_idle_inhibit_manager_v1"};
#define ZWP_IDLE_INHIBIT_MANAGER_V1_CREATE_INHIBITOR 1
static const struct wl_interface zwp_text_input_manager_v3_interface = {.name = "zwp_text_input_manager_v3"};
#define ZWP_TEXT_INPUT_MANAGER_V3_GET_TEXT_INPUT 1

__attribute__((constructor)) static void setup(void) {
    layer_surface_install_hook(make_background);
    libwayland_shim_install_request_hook(&zxdg_exporter_v2_interface, ZXDG_EXPORTER_V2_EXPORT_TOPLEVEL, stub_object, NULL);
    libwayland_shim_install_request_hook(&zwp_idle_inhibit_manager_v1_interface,
                                         ZWP_IDLE_INHIBIT_MANAGER_V1_CREATE_INHIBITOR, stub_object, NULL);
    libwayland_shim_install_request_hook(&zwp_text_input_manager_v3_interface, ZWP_TEXT_INPUT_MANAGER_V3_GET_TEXT_INPUT,
                                         stub_object, NULL);
    if (strcmp(env_or("OMARCHY_AMBIENT_FPS_LABEL", "0"), "1") == 0) {
        libwayland_shim_install_request_hook(&wl_surface_interface, WL_SURFACE_COMMIT, count_commit, NULL);
        libwayland_shim_install_request_hook(&wl_surface_interface, WL_SURFACE_DESTROY, forget_surface, NULL);
    }
    libwayland_shim_install_request_hook(&wl_registry_interface, WL_REGISTRY_BIND, record_output_bind, NULL);
}
