#ifndef OMARCHY_AMBIENT_DRM_DPMS_H
#define OMARCHY_AMBIENT_DRM_DPMS_H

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
#include <unistd.h>

static inline bool om_drm_read_attr_at(int dir_fd, const char* rel_path, char* out, size_t out_sz) {
    if (dir_fd < 0 || !rel_path || !out || out_sz < 2) return false;
    int fd = openat(dir_fd, rel_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;

    ssize_t n;
    do {
        n = read(fd, out, out_sz - 1);
    } while (n < 0 && errno == EINTR);
    close(fd);

    if (n <= 0) return false;
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' ||
                     out[n - 1] == ' '  || out[n - 1] == '\t')) {
        out[--n] = '\0';
    }
    return n > 0;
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

// Fast uncached check scanning <drm_root>/card*-<output_name>/dpms.
// Returns true ONLY when explicitly "Off", "Standby", or "Suspend" and no
// active matching connector reports "On" or an unknown state. Never false-blocks
// when sysfs is absent, unreadable, or ambiguous across GPUs.
static inline bool om_drm_output_is_dpms_off_at(const char* drm_root, const char* output_name) {
    if (!drm_root || !*drm_root || !output_name || !*output_name) return false;

    const char* enabled = getenv("OMARCHY_AMBIENT_DRM_DPMS");
    if (enabled && strcmp(enabled, "0") == 0) return false;

    DIR* dir = opendir(drm_root);
    if (!dir) return false;

    int dfd = dirfd(dir);
    bool saw_off = false;
    bool saw_unknown = false;
    struct dirent* ent;

    while ((ent = readdir(dir)) != NULL) {
        if (!om_drm_entry_matches_output(ent->d_name, output_name)) continue;

        char rel[512];
        char status[64];
        if (snprintf(rel, sizeof(rel), "%s/status", ent->d_name) >= (int)sizeof(rel)) continue;
        if (om_drm_read_attr_at(dfd, rel, status, sizeof(status))) {
            if (strcmp(status, "disconnected") == 0) continue;
            if (strcmp(status, "connected") != 0) {
                saw_unknown = true;
                continue;
            }
        } else if (errno != ENOENT) {
            saw_unknown = true;
            continue;
        }

        char dpms[64];
        if (snprintf(rel, sizeof(rel), "%s/dpms", ent->d_name) >= (int)sizeof(rel) ||
            !om_drm_read_attr_at(dfd, rel, dpms, sizeof(dpms))) {
            saw_unknown = true;
            continue;
        }

        if (strcmp(dpms, "On") == 0) {
            closedir(dir);
            return false;
        }
        if (strcmp(dpms, "Off") == 0 ||
            strcmp(dpms, "Standby") == 0 ||
            strcmp(dpms, "Suspend") == 0) {
            saw_off = true;
        } else {
            saw_unknown = true;
        }
    }

    closedir(dir);
    return saw_off && !saw_unknown;
}

static inline bool om_drm_output_is_dpms_off(const char* output_name) {
    const char* root = getenv("OMARCHY_AMBIENT_DRM_ROOT");
    if (!root || !*root) root = "/sys/class/drm";
    return om_drm_output_is_dpms_off_at(root, output_name);
}

#endif // OMARCHY_AMBIENT_DRM_DPMS_H
