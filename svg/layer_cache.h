// Rasterized-layer cache for omarchy-ambient-svg.
//
// librsvg takes most of the engine's start: on an Ivy Bridge i5 a scene like
// kyoto-nocturne spends ~1.3 s in rsvg_handle_render_layer at 1080p, and every
// start (login, theme switch, monitor change, screensaver) renders the same
// layers again. The rasterizer child keeps what it wrote to the memfd in a
// file named for everything the pixels depend on, and a later start with the
// same inputs copies that file into the memfd instead of rendering: the
// parent reads the very same bytes.
//
// The key covers the SVG after the theme expanded it, the theme stylesheet,
// the scene's real path, the canvas parameters, the memfd format, the engine
// binary and every shared library loaded in the process (device, inode, size
// and mtime, so a librsvg, cairo, pixman or freetype update invalidates it).
// Scenes whose pixels can depend on anything else are never cached: text
// (installed fonts) and external references (href/url()/@import to files).
#ifndef OMARCHY_AMBIENT_SVG_LAYER_CACHE_H
#define OMARCHY_AMBIENT_SVG_LAYER_CACHE_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define OM_LAYER_CACHE_MAGIC "OMSVGC01"
#define OM_LAYER_CACHE_EXT ".omsvg"
#define OM_LAYER_CACHE_TMP_PREFIX ".tmp-"
#define OM_LAYER_CACHE_DEFAULT_MB 128
#define OM_LAYER_CACHE_MAX_FILES 16
#define OM_LAYER_CACHE_STALE_TMP_S 600

typedef struct {
    uint64_t a, b;
    bool ok; // false: the scene's pixels depend on something the key cannot see
} OmLayerKey;

typedef struct {
    char magic[8];
    uint64_t a, b;
    uint64_t len; // bytes of memfd content before this trailer
} OmLayerCacheTrailer;

static inline void om_layer_key_init(OmLayerKey* k) {
    k->a = 0xcbf29ce484222325ULL; // FNV-1a offset basis
    k->b = 0x9e3779b97f4a7c15ULL;
    k->ok = true;
}

static inline void om_layer_key_mix(OmLayerKey* k, const void* data, size_t n) {
    const uint8_t* s = (const uint8_t*)data;
    uint64_t a = k->a, b = k->b;
    for (size_t i = 0; i < n; i++) {
        a = (a ^ s[i]) * 0x100000001b3ULL;
        b = (b + s[i] + 1u) * 0xff51afd7ed558ccdULL;
        b ^= b >> 29;
    }
    // The length too, so consecutive fields cannot slide into each other.
    uint64_t len = (uint64_t)n;
    for (int i = 0; i < 8; i++) {
        uint8_t c = (uint8_t)(len >> (i * 8));
        a = (a ^ c) * 0x100000001b3ULL;
        b = (b + c + 1u) * 0xff51afd7ed558ccdULL;
        b ^= b >> 29;
    }
    k->a = a;
    k->b = b;
}

static inline void om_layer_key_mix_str(OmLayerKey* k, const char* s) {
    om_layer_key_mix(k, s ? s : "", s ? strlen(s) : 0);
}

static inline void om_layer_key_mix_file_id(OmLayerKey* k, const char* path) {
    struct stat st;
    if (!path || stat(path, &st) != 0) {
        k->ok = false;
        return;
    }
    int64_t id[6] = { (int64_t)st.st_dev, (int64_t)st.st_ino, (int64_t)st.st_size,
                      (int64_t)st.st_mtim.tv_sec, (int64_t)st.st_mtim.tv_nsec,
                      (int64_t)st.st_ctim.tv_sec };
    om_layer_key_mix_str(k, path);
    om_layer_key_mix(k, id, sizeof(id));
}

static inline int om_layer_key_lib_cb(struct dl_phdr_info* info, size_t size, void* data) {
    (void)size;
    OmLayerKey* k = (OmLayerKey*)data;
    const char* name = info->dlpi_name;
    // The main program has no name here; the vDSO has no file.
    if (!name || !*name || strncmp(name, "linux-vdso", 10) == 0 || strncmp(name, "linux-gate", 10) == 0) {
        return 0;
    }
    om_layer_key_mix_file_id(k, name);
    return 0;
}

// The engine binary and every shared object it has loaded.
static inline void om_layer_key_mix_code(OmLayerKey* k) {
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) {
        k->ok = false;
        return;
    }
    exe[n] = '\0';
    om_layer_key_mix_file_id(k, exe);
    dl_iterate_phdr(om_layer_key_lib_cb, k);
}

// Snapshot the engine binary and loaded shared objects once on the main thread
// before any worker thread (such as parallel still decoding) can dlopen extra
// libraries and perturb dl_iterate_phdr between cold and warm runs (#121).
static inline bool om_layer_code_digest(OmLayerKey* out) {
    om_layer_key_init(out);
    om_layer_key_mix_code(out);
    return out->ok;
}

static inline void om_layer_key_mix_code_digest(OmLayerKey* k, const OmLayerKey* code_digest) {
    if (code_digest) {
        if (!code_digest->ok) {
            k->ok = false;
            return;
        }
        uint64_t pair[2] = { code_digest->a, code_digest->b };
        om_layer_key_mix(k, pair, sizeof(pair));
    } else {
        om_layer_key_mix_code(k);
    }
}

// After `at`, skip blanks and an optional quote; true when the reference that
// follows points outside the document (anything but "#id" or a data: URI).
static inline bool om_layer_ref_is_external(const char* at, const char* end) {
    while (at < end && (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r')) at++;
    if (at < end && (*at == '"' || *at == '\'')) at++;
    while (at < end && (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r')) at++;
    if (at >= end) return false;
    if (*at == '#') return false;
    if (end - at >= 5 && strncasecmp(at, "data:", 5) == 0) return false;
    return true;
}

static inline bool om_layer_has_external_ref(const char* s, size_t n, const char* needle) {
    size_t nl = strlen(needle);
    const char* end = s + n;
    const char* p = s;
    while ((p = (const char*)memmem(p, (size_t)(end - p), needle, nl)) != NULL) {
        p += nl;
        if (om_layer_ref_is_external(p, end)) return true;
    }
    return false;
}

// Whether the rendered pixels of this SVG text depend only on the text itself
// (plus the theme stylesheet and the code), so that it can be cached.
static inline bool om_layer_svg_self_contained(const char* s, size_t n) {
    if (memmem(s, n, "<text", 5) || memmem(s, n, ":text", 5)) return false;
    if (memmem(s, n, "@import", 7)) return false;
    // href="..." and xlink:href="..." both end in href=
    if (om_layer_has_external_ref(s, n, "href=")) return false;
    if (om_layer_has_external_ref(s, n, "url(")) return false;
    return true;
}

static inline void om_layer_key_hex(const OmLayerKey* k, char out[33]) {
    snprintf(out, 33, "%016llx%016llx", (unsigned long long)k->a, (unsigned long long)k->b);
}

// Where the cache lives: OMARCHY_AMBIENT_SVG_CACHE_DIR, else beside the video
// cache. OMARCHY_AMBIENT_SVG_CACHE=0 turns it off. False when there is none.
static inline bool om_layer_cache_dir(char* out, size_t out_sz) {
    const char* off = getenv("OMARCHY_AMBIENT_SVG_CACHE");
    if (off && strcmp(off, "0") == 0) return false;
    const char* ov = getenv("OMARCHY_AMBIENT_SVG_CACHE_DIR");
    if (ov && *ov) return snprintf(out, out_sz, "%s", ov) < (int)out_sz;
    const char* xdg = getenv("XDG_CACHE_HOME");
    if (xdg && *xdg) return snprintf(out, out_sz, "%s/omarchy-ambient/svg", xdg) < (int)out_sz;
    const char* home = getenv("HOME");
    if (!home || !*home) return false;
    return snprintf(out, out_sz, "%s/.cache/omarchy-ambient/svg", home) < (int)out_sz;
}

static inline bool om_layer_cache_mkdirs(const char* dir) {
    char tmp[PATH_MAX];
    if (snprintf(tmp, sizeof(tmp), "%s", dir) >= (int)sizeof(tmp)) return false;
    for (char* p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (mkdir(tmp, 0700) != 0 && errno != EEXIST) return false;
        *p = '/';
    }
    if (mkdir(tmp, 0700) != 0 && errno != EEXIST) return false;
    struct stat st;
    return lstat(tmp, &st) == 0 && S_ISDIR(st.st_mode);
}

// Copies len bytes of `in` from offset 0 to `out` at its current offset.
static inline bool om_layer_copy_fd(int out, int in, uint64_t len) {
    off_t off = 0;
    while ((uint64_t)off < len) {
        size_t want = (size_t)(len - (uint64_t)off);
        if (want > (1u << 30)) want = 1u << 30;
        ssize_t n = sendfile(out, in, &off, want);
        if (n < 0 && errno == EINTR) continue;
        if (n > 0) continue;
        // sendfile refused (or ended early): finish with pread/write.
        char buf[1 << 16];
        while ((uint64_t)off < len) {
            size_t chunk = sizeof(buf);
            if ((uint64_t)chunk > len - (uint64_t)off) chunk = (size_t)(len - (uint64_t)off);
            ssize_t r = pread(in, buf, chunk, off);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) return false;
            const char* p = buf;
            ssize_t left = r;
            while (left > 0) {
                ssize_t w = write(out, p, (size_t)left);
                if (w < 0 && errno == EINTR) continue;
                if (w <= 0) return false;
                p += w;
                left -= w;
            }
            off += r;
        }
    }
    return true;
}

// On a hit, memfd holds exactly what the rasterizer wrote for this key.
static inline bool om_layer_cache_load(const char* dir, const OmLayerKey* k, int memfd) {
    if (!dir || !k->ok) return false;
    char hex[33], path[PATH_MAX];
    om_layer_key_hex(k, hex);
    if (snprintf(path, sizeof(path), "%s/%s" OM_LAYER_CACHE_EXT, dir, hex) >= (int)sizeof(path)) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat st;
    OmLayerCacheTrailer tr;
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
              st.st_size >= (off_t)sizeof(tr) &&
              pread(fd, &tr, sizeof(tr), st.st_size - (off_t)sizeof(tr)) == (ssize_t)sizeof(tr) &&
              memcmp(tr.magic, OM_LAYER_CACHE_MAGIC, 8) == 0 && tr.a == k->a && tr.b == k->b &&
              tr.len + sizeof(tr) == (uint64_t)st.st_size;
    if (ok) ok = om_layer_copy_fd(memfd, fd, tr.len);
    if (ok) {
        futimens(fd, NULL); // most recently used, for eviction
    } else {
        // Leave nothing half copied for the rasterizer to append to.
        if (ftruncate(memfd, 0) != 0) {}
        lseek(memfd, 0, SEEK_SET);
    }
    close(fd);
    return ok;
}

typedef struct {
    char name[64];
    int64_t mtime_ns;
    off_t size;
} OmLayerCacheEntry;

static inline int om_layer_cache_entry_newest_first(const void* x, const void* y) {
    const OmLayerCacheEntry* a = (const OmLayerCacheEntry*)x;
    const OmLayerCacheEntry* b = (const OmLayerCacheEntry*)y;
    if (a->mtime_ns != b->mtime_ns) return a->mtime_ns > b->mtime_ns ? -1 : 1;
    return strcmp(a->name, b->name);
}

static inline int64_t om_layer_cache_budget(void) {
    const char* ov = getenv("OMARCHY_AMBIENT_SVG_CACHE_MB");
    if (ov && *ov) {
        long long mb = strtoll(ov, NULL, 10);
        if (mb >= 0) return (int64_t)mb * 1024 * 1024;
    }
    return (int64_t)OM_LAYER_CACHE_DEFAULT_MB * 1024 * 1024;
}

// Keeps the newest files within the budget (the newest one always) and drops
// temporary files a killed writer left behind. Only regular files with this
// cache's own names are ever removed, and never through a symlink.
static inline void om_layer_cache_prune(const char* dir) {
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd < 0) return;
    DIR* d = fdopendir(dfd);
    if (!d) {
        close(dfd);
        return;
    }
    OmLayerCacheEntry ents[64];
    int n = 0;
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        size_t len = strlen(e->d_name);
        size_t ext = strlen(OM_LAYER_CACHE_EXT);
        if (len <= ext || len >= sizeof(ents[0].name) || strcmp(e->d_name + len - ext, OM_LAYER_CACHE_EXT) != 0) continue;
        struct stat st;
        if (fstatat(dfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode)) continue;
        if (strncmp(e->d_name, OM_LAYER_CACHE_TMP_PREFIX, strlen(OM_LAYER_CACHE_TMP_PREFIX)) == 0) {
            if (now.tv_sec - st.st_mtim.tv_sec > OM_LAYER_CACHE_STALE_TMP_S) unlinkat(dfd, e->d_name, 0);
            continue;
        }
        if (n >= (int)(sizeof(ents) / sizeof(ents[0]))) {
            continue;
        }
        snprintf(ents[n].name, sizeof(ents[n].name), "%s", e->d_name);
        ents[n].mtime_ns = (int64_t)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
        ents[n].size = st.st_size;
        n++;
    }
    qsort(ents, (size_t)n, sizeof(ents[0]), om_layer_cache_entry_newest_first);
    int64_t budget = om_layer_cache_budget(), used = 0;
    for (int i = 0; i < n; i++) {
        used += ents[i].size;
        if (i > 0 && (used > budget || i >= OM_LAYER_CACHE_MAX_FILES)) unlinkat(dfd, ents[i].name, 0);
    }
    closedir(d);
}

// Keeps what memfd holds under this key. Best effort: any failure leaves the
// cache as it was.
static inline void om_layer_cache_store(const char* dir, const OmLayerKey* k, int memfd) {
    if (!dir || !k->ok) return;
    struct stat st;
    if (fstat(memfd, &st) != 0 || st.st_size <= 0) return;
    if ((int64_t)st.st_size > om_layer_cache_budget()) return;
    if (!om_layer_cache_mkdirs(dir)) return;

    char hex[33], path[PATH_MAX], tmp[PATH_MAX];
    om_layer_key_hex(k, hex);
    if (snprintf(path, sizeof(path), "%s/%s" OM_LAYER_CACHE_EXT, dir, hex) >= (int)sizeof(path)) return;
    if (snprintf(tmp, sizeof(tmp), "%s/" OM_LAYER_CACHE_TMP_PREFIX "%d-%s" OM_LAYER_CACHE_EXT,
                 dir, (int)getpid(), hex) >= (int)sizeof(tmp)) return;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return;

    OmLayerCacheTrailer tr;
    memset(&tr, 0, sizeof(tr));
    memcpy(tr.magic, OM_LAYER_CACHE_MAGIC, 8);
    tr.a = k->a;
    tr.b = k->b;
    tr.len = (uint64_t)st.st_size;
    bool ok = om_layer_copy_fd(fd, memfd, tr.len) &&
              write(fd, &tr, sizeof(tr)) == (ssize_t)sizeof(tr);
    if (close(fd) != 0) ok = false;
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return;
    }
    om_layer_cache_prune(dir);
}

#endif
