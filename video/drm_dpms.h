#ifndef OMARCHY_AMBIENT_DRM_DPMS_H
#define OMARCHY_AMBIENT_DRM_DPMS_H

// Is a DRM connector blanked (DPMS Off/Standby/Suspend)? Asked before every
// swap by the video and SVG renderers, so Mesa never blocks presenting to a
// connector that is off.
//
// The answer comes from a small cache of open sysfs file descriptors per
// output name: <drm_root>/card*-<output>/{status,dpms} are found once (and
// again after EIO/ENODEV/EBADF when a connector goes away, or every 10 s
// while an output has no connector yet, for hotplug; healthy descriptors are
// kept, never closed and reopened on a timer), then re-read with
// pread(fd, buf, n, 0), which makes
// sysfs regenerate the attribute: no opendir/readdir, no open/close and no
// heap allocation per frame. A cached answer is reused for up to 500 ms per
// output unless the caller forces a fresh read.

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define OM_DRM_CACHE_OUTPUTS     16
#define OM_DRM_CACHE_CONNECTORS  4
#define OM_DRM_REPROBE_SECONDS   10.0
#define OM_DRM_REFRESH_SECONDS   0.5

typedef struct {
    int status_fd;          // -1 when the connector has no readable status
    int status_open_errno;  // why status could not be opened (ENOENT: none)
    int dpms_fd;            // -1 when dpms could not be opened
} OmDrmConnector;

typedef struct {
    bool used;
    char root[256];
    char name[64];
    OmDrmConnector conn[OM_DRM_CACHE_CONNECTORS];
    int n_conn;
    double probed_at;
    double read_at;
    bool has_result;
    bool last_off;
    unsigned long last_use;
} OmDrmCacheEntry;

static inline double om_drm_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);   // vDSO: no syscall
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

// The table lives in a function so a translation unit that never asks
// carries no unused static data.
static inline OmDrmCacheEntry* om_drm_cache_table(void) {
    static OmDrmCacheEntry table[OM_DRM_CACHE_OUTPUTS];
    return table;
}

static inline unsigned long om_drm_cache_tick(void) {
    static unsigned long tick;
    return ++tick;
}

static inline bool om_drm_entry_matches_output(const char* d_name, const char* output_name) {
    if (!d_name || !output_name || !*output_name) return false;
    if (strncmp(d_name, "card", 4) != 0) return false;
    const char* p = d_name + 4;
    if (!isdigit((unsigned char)*p)) return false;
    while (isdigit((unsigned char)*p)) p++;
    if (*p != '-') return false;
    return strcmp(p + 1, output_name) == 0;
}

// Reads a sysfs attribute from offset 0 into out, trimmed. Returns the bytes
// kept (> 0), 0 for an empty value, or -errno.
static inline int om_drm_pread_attr(int fd, char* out, size_t out_sz) {
    if (fd < 0 || !out || out_sz < 2) return -EBADF;
    ssize_t n;
    do {
        n = pread(fd, out, out_sz - 1, 0);
    } while (n < 0 && errno == EINTR);
    if (n < 0) return -errno;
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' ||
                     out[n - 1] == ' '  || out[n - 1] == '\t')) {
        out[--n] = '\0';
    }
    return (int)n;
}

static inline void om_drm_entry_close(OmDrmCacheEntry* e) {
    for (int i = 0; i < e->n_conn; i++) {
        if (e->conn[i].status_fd >= 0) close(e->conn[i].status_fd);
        if (e->conn[i].dpms_fd >= 0) close(e->conn[i].dpms_fd);
        e->conn[i].status_fd = -1;
        e->conn[i].dpms_fd = -1;
    }
    e->n_conn = 0;
    e->has_result = false;
}

// (Re)opens every <root>/card*-<name> connector's status and dpms.
static inline void om_drm_entry_probe(OmDrmCacheEntry* e, double now) {
    om_drm_entry_close(e);
    e->probed_at = now;

    DIR* dir = opendir(e->root);
    if (!dir) return;
    int dfd = dirfd(dir);
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL && e->n_conn < OM_DRM_CACHE_CONNECTORS) {
        if (!om_drm_entry_matches_output(ent->d_name, e->name)) continue;
        char rel[512];
        OmDrmConnector* c = &e->conn[e->n_conn];
        c->status_fd = -1;
        c->status_open_errno = ENOENT;
        c->dpms_fd = -1;
        if (snprintf(rel, sizeof(rel), "%s/status", ent->d_name) < (int)sizeof(rel)) {
            c->status_fd = openat(dfd, rel, O_RDONLY | O_CLOEXEC);
            c->status_open_errno = c->status_fd < 0 ? errno : 0;
        }
        if (snprintf(rel, sizeof(rel), "%s/dpms", ent->d_name) < (int)sizeof(rel)) {
            c->dpms_fd = openat(dfd, rel, O_RDONLY | O_CLOEXEC);
        }
        e->n_conn++;
    }
    closedir(dir);
}

static inline bool om_drm_errno_stale(int err) {
    return err == EIO || err == ENODEV || err == EBADF || err == ENOENT || err == ENXIO;
}

// True ONLY when a connected connector says Off, Standby or Suspend and none
// says On or anything unknown; never false-blocks when sysfs is absent,
// unreadable or ambiguous across GPUs. *stale is set when an fd went bad.
static inline bool om_drm_entry_eval(OmDrmCacheEntry* e, bool* stale) {
    bool saw_off = false;
    bool saw_unknown = false;
    *stale = false;

    for (int i = 0; i < e->n_conn; i++) {
        OmDrmConnector* c = &e->conn[i];
        char buf[64];
        if (c->status_fd >= 0) {
            int r = om_drm_pread_attr(c->status_fd, buf, sizeof(buf));
            if (r > 0) {
                if (strcmp(buf, "disconnected") == 0) continue;
                if (strcmp(buf, "connected") != 0) {
                    saw_unknown = true;
                    continue;
                }
            } else {
                if (r < 0 && om_drm_errno_stale(-r)) *stale = true;
                saw_unknown = true;
                continue;
            }
        } else if (c->status_open_errno != ENOENT) {
            saw_unknown = true;
            continue;
        }

        if (c->dpms_fd < 0) {
            saw_unknown = true;
            continue;
        }
        int r = om_drm_pread_attr(c->dpms_fd, buf, sizeof(buf));
        if (r <= 0) {
            if (r < 0 && om_drm_errno_stale(-r)) *stale = true;
            saw_unknown = true;
            continue;
        }
        if (strcmp(buf, "On") == 0) return false;
        if (strcmp(buf, "Off") == 0 || strcmp(buf, "Standby") == 0 || strcmp(buf, "Suspend") == 0) {
            saw_off = true;
        } else {
            saw_unknown = true;
        }
    }
    return saw_off && !saw_unknown;
}

static inline OmDrmCacheEntry* om_drm_cache_lookup(const char* root, const char* name, bool* fresh) {
    OmDrmCacheEntry* table = om_drm_cache_table();
    OmDrmCacheEntry* victim = NULL;
    *fresh = false;
    for (int i = 0; i < OM_DRM_CACHE_OUTPUTS; i++) {
        OmDrmCacheEntry* e = &table[i];
        if (e->used && strcmp(e->name, name) == 0 && strcmp(e->root, root) == 0) {
            e->last_use = om_drm_cache_tick();
            return e;
        }
        if (!e->used) {
            if (!victim || victim->used) victim = e;
        } else if (!victim || (victim->used && e->last_use < victim->last_use)) {
            victim = e;
        }
    }
    if (strlen(root) >= sizeof(victim->root) || strlen(name) >= sizeof(victim->name)) return NULL;
    if (victim->used) om_drm_entry_close(victim);
    memset(victim, 0, sizeof(*victim));
    victim->used = true;
    snprintf(victim->root, sizeof(victim->root), "%s", root);
    snprintf(victim->name, sizeof(victim->name), "%s", name);
    victim->last_use = om_drm_cache_tick();
    *fresh = true;
    return victim;
}

// OMARCHY_AMBIENT_DRM_DPMS=0 turns the check off; read once per process.
static inline bool om_drm_dpms_disabled(void) {
    static int cached = -1;
    if (cached < 0) {
        const char* enabled = getenv("OMARCHY_AMBIENT_DRM_DPMS");
        cached = enabled && strcmp(enabled, "0") == 0;
    }
    return cached == 1;
}

// force: read sysfs now instead of reusing an answer under 500 ms old.
static inline bool om_drm_output_dpms_query(const char* drm_root, const char* output_name, bool force) {
    if (!drm_root || !*drm_root || !output_name || !*output_name) return false;
    if (om_drm_dpms_disabled()) return false;

    bool fresh = false;
    OmDrmCacheEntry* e = om_drm_cache_lookup(drm_root, output_name, &fresh);
    if (!e) return false;

    double now = om_drm_now();
    bool probed = false;
    if (fresh || (e->n_conn == 0 && now - e->probed_at >= OM_DRM_REPROBE_SECONDS)) {
        om_drm_entry_probe(e, now);
        probed = true;
    } else if (!force && e->has_result && now - e->read_at < OM_DRM_REFRESH_SECONDS) {
        return e->last_off;
    }

    bool stale = false;
    bool off = om_drm_entry_eval(e, &stale);
    if (stale && !probed) {
        om_drm_entry_probe(e, now);
        off = om_drm_entry_eval(e, &stale);
    }
    e->last_off = off;
    e->read_at = now;
    e->has_result = true;
    return off;
}

// Always a fresh read (the connectors under drm_root are still cached).
static inline bool om_drm_output_is_dpms_off_at(const char* drm_root, const char* output_name) {
    return om_drm_output_dpms_query(drm_root, output_name, true);
}

// OMARCHY_AMBIENT_DRM_ROOT, read once per process.
static inline const char* om_drm_default_root(void) {
    static const char* cached;
    if (!cached) {
        const char* root = getenv("OMARCHY_AMBIENT_DRM_ROOT");
        cached = (root && *root) ? root : "/sys/class/drm";
    }
    return cached;
}

// The per-frame check: at most one pread pair per connector every 500 ms.
static inline bool om_drm_output_is_dpms_off(const char* output_name) {
    return om_drm_output_dpms_query(om_drm_default_root(), output_name, false);
}

// For explicit cues (a Hyprland dpms>> event, the periodic recheck of a
// blanked output): skips the 500 ms reuse.
static inline bool om_drm_output_is_dpms_off_force(const char* output_name) {
    return om_drm_output_dpms_query(om_drm_default_root(), output_name, true);
}

#endif // OMARCHY_AMBIENT_DRM_DPMS_H
