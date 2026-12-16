#ifndef OMARCHY_AMBIENT_TRANSCODE_H
#define OMARCHY_AMBIENT_TRANSCODE_H

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

#define OM_TRANSCODE_DEFAULT_CACHE_MB 512
#define OM_TRANSCODE_LOW_RAM_MAX_MIB  2560ULL
#define OM_TRANSCODE_GIF_FPS          20
#define OM_TRANSCODE_GIF_CRF          20

// ------------------------------------------------------------------ System RAM probes

static inline uint64_t om_sys_read_meminfo_kb(const char* field_prefix) {
    FILE* f = fopen("/proc/meminfo", "re");
    if (!f) return 0;
    char line[256];
    size_t plen = strlen(field_prefix);
    uint64_t val_kb = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, field_prefix, plen) == 0) {
            const char* p = line + plen;
            while (*p && isspace((unsigned char)*p)) p++;
            char* endp = NULL;
            unsigned long long parsed = strtoull(p, &endp, 10);
            if (endp != p) val_kb = (uint64_t)parsed;
            break;
        }
    }
    fclose(f);
    return val_kb;
}

static inline uint64_t om_sys_mem_total_kb(void) {
    const char* ov = getenv("OMARCHY_AMBIENT_TEST_MEM_TOTAL_KB");
    if (ov && *ov) {
        char* endp = NULL;
        unsigned long long v = strtoull(ov, &endp, 10);
        if (endp && *endp == '\0' && v > 0) return (uint64_t)v;
    }
    return om_sys_read_meminfo_kb("MemTotal:");
}

static inline uint64_t om_sys_mem_available_kb(void) {
    const char* ov = getenv("OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB");
    if (ov && *ov) {
        char* endp = NULL;
        unsigned long long v = strtoull(ov, &endp, 10);
        if (endp && *endp == '\0' && v > 0) return (uint64_t)v;
    }
    return om_sys_read_meminfo_kb("MemAvailable:");
}

static inline bool om_sys_is_low_ram(void) {
    uint64_t total_kb = om_sys_mem_total_kb();
    return total_kb > 0 && total_kb <= (OM_TRANSCODE_LOW_RAM_MAX_MIB * 1024ULL);
}

// ------------------------------------------------------------------ FNV-1a & FS helpers

static inline uint64_t om_fnv1a64(const char* s) {
    uint64_t h = UINT64_C(14695981039346656037);
    while (*s) {
        h ^= (uint64_t)(unsigned char)*s++;
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static inline bool om_file_is_ready(const char* path) {
    struct stat st;
    return path && *path && stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

static inline bool om_mkdir_p(const char* dir_path) {
    if (!dir_path || !*dir_path) return false;
    char tmp[PATH_MAX];
    if (snprintf(tmp, sizeof(tmp), "%s", dir_path) >= (int)sizeof(tmp)) return false;

    size_t len = strlen(tmp);
    while (len > 1 && tmp[len - 1] == '/') {
        tmp[--len] = '\0';
    }
    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
    return true;
}

static inline bool om_video_cache_dir(char* out, size_t out_sz) {
    if (!out || out_sz < 16) return false;
    const char* ov = getenv("OMARCHY_AMBIENT_VIDEO_CACHE_DIR");
    if (ov && *ov) {
        return snprintf(out, out_sz, "%s", ov) < (int)out_sz;
    }
    const char* xdg = getenv("XDG_CACHE_HOME");
    if (xdg && *xdg) {
        return snprintf(out, out_sz, "%s/omarchy-ambient/video", xdg) < (int)out_sz;
    }
    const char* home = getenv("HOME");
    if (!home || !*home) return false;
    return snprintf(out, out_sz, "%s/.cache/omarchy-ambient/video", home) < (int)out_sz;
}

typedef struct {
    char path[PATH_MAX];
    int64_t mtime_ns;
    off_t size;
} OmCacheEntry;

static inline int om_cache_entry_cmp_mtime(const void* a, const void* b) {
    const OmCacheEntry* la = (const OmCacheEntry*)a;
    const OmCacheEntry* rb = (const OmCacheEntry*)b;
    if (la->mtime_ns < rb->mtime_ns) return -1;
    if (la->mtime_ns > rb->mtime_ns) return 1;
    return strcmp(la->path, rb->path);
}

static inline int64_t om_cache_budget_bytes(void) {
    const char* ov = getenv("OMARCHY_AMBIENT_VIDEO_CACHE_BYTES");
    if (ov && *ov) {
        long long b = strtoll(ov, NULL, 10);
        if (b >= 0) return (int64_t)b;
    }
    const char* ov_mb = getenv("OMARCHY_AMBIENT_VIDEO_CACHE_MB");
    if (ov_mb && *ov_mb) {
        long long mb = strtoll(ov_mb, NULL, 10);
        if (mb >= 0) return (int64_t)mb * 1024LL * 1024LL;
    }
    return (int64_t)OM_TRANSCODE_DEFAULT_CACHE_MB * 1024LL * 1024LL;
}

// Clean up abandoned .part-* files (> 24h) and evict oldest files by mtime
// whenever total cache size exceeds the 512 MiB budget.
static inline void om_transcode_prune_cache(const char* keep_path, const char* input_path) {
    char dir_path[PATH_MAX];
    if (!om_video_cache_dir(dir_path, sizeof(dir_path))) return;

    DIR* dir = opendir(dir_path);
    if (!dir) return;

    int dfd = dirfd(dir);
    time_t now_s = time(NULL);
    OmCacheEntry* entries = NULL;
    size_t count = 0;
    size_t cap = 0;
    int64_t total_bytes = 0;

    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;

        struct stat st;
        if (fstatat(dfd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }
        if (strstr(ent->d_name, ".part-") != NULL) {
            if (now_s > st.st_mtime && (now_s - st.st_mtime) >= 86400) {
                unlinkat(dfd, ent->d_name, 0);
            }
            continue;
        }

        char full[PATH_MAX];
        if (snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name) >= (int)sizeof(full)) {
            continue;
        }
        if (count == cap) {
            size_t next_cap = cap ? cap * 2u : 32u;
            OmCacheEntry* grown = (OmCacheEntry*)realloc(entries, next_cap * sizeof(*entries));
            if (!grown) break;
            entries = grown;
            cap = next_cap;
        }
        snprintf(entries[count].path, sizeof(entries[count].path), "%s", full);
        entries[count].mtime_ns = (int64_t)st.st_mtim.tv_sec * INT64_C(1000000000) +
                                  (int64_t)st.st_mtim.tv_nsec;
        entries[count].size = st.st_size;
        total_bytes += (int64_t)st.st_size;
        count++;
    }
    closedir(dir);

    int64_t budget = om_cache_budget_bytes();
    if (budget > 0 && total_bytes > budget && count > 0) {
        qsort(entries, count, sizeof(*entries), om_cache_entry_cmp_mtime);
        for (size_t i = 0; i < count && total_bytes > budget; i++) {
            if (keep_path && strcmp(entries[i].path, keep_path) == 0) continue;
            if (input_path && strcmp(entries[i].path, input_path) == 0) continue;
            if (unlink(entries[i].path) == 0) {
                total_bytes -= (int64_t)entries[i].size;
            }
        }
    }
    free(entries);
}

static inline int om_transcode_temp_part(const char* target,
                                         const char* suffix,
                                         char* tmp_out,
                                         size_t tmp_sz) {
    if (snprintf(tmp_out, tmp_sz, "%s.part-XXXXXX%s", target, suffix) >= (int)tmp_sz) {
        return -1;
    }
    int fd = mkstemps(tmp_out, (int)strlen(suffix));
    if (fd < 0) return -1;
    close(fd);
    return 0;
}

static inline int64_t om_transcode_elapsed_ms(const struct timespec* start) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)(now.tv_sec - start->tv_sec) * 1000 +
           (int64_t)(now.tv_nsec - start->tv_nsec) / 1000000;
}

// True when stop_fd (a signalfd, or any descriptor that turns readable to
// ask for a stop) has something to read. Nothing is consumed: the caller's
// own loop still reads the signal afterwards.
static inline bool om_transcode_stop_pending(int stop_fd) {
    if (stop_fd < 0) return false;
    struct pollfd pfd = { .fd = stop_fd, .events = POLLIN };
    return poll(&pfd, 1, 0) > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR));
}

// Runs prog with its output collected into err_buf, for at most timeout_ms
// (0: no limit). With stop_fd >= 0 the wait also watches that descriptor:
// the moment it turns readable (SIGTERM/SIGINT through a signalfd) the child
// is killed and the call returns false at once, with *stopped set.
static inline bool om_spawn_run_timeout_ex(const char* prog,
                                           char* const argv[],
                                           int timeout_ms,
                                           int stop_fd,
                                           char* err_buf,
                                           size_t err_sz,
                                           bool* stopped) {
    if (stopped) *stopped = false;
    if (err_buf && err_sz > 0) err_buf[0] = '\0';
    if (om_transcode_stop_pending(stop_fd)) {
        if (stopped) *stopped = true;
        return false;
    }
    int pipefd[2] = { -1, -1 };
    if (pipe2(pipefd, O_CLOEXEC) != 0) return false;

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pipefd[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&fa, pipefd[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&fa, pipefd[0]);
    posix_spawn_file_actions_addclose(&fa, pipefd[1]);

    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    sigset_t empty_mask;
    sigemptyset(&empty_mask);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK);
    posix_spawnattr_setsigmask(&attr, &empty_mask);

    pid_t pid = -1;
    int rc = posix_spawnp(&pid, prog, &fa, &attr, argv, environ);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&fa);
    close(pipefd[1]);
    if (rc != 0) {
        close(pipefd[0]);
        return false;
    }

    fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);

    size_t off = 0;
    bool eof = false;
    bool exited = false;
    int status = -1;

    bool stop_seen = false;
    while (!exited) {
        struct pollfd pfd[2] = { { .fd = eof ? -1 : pipefd[0], .events = POLLIN },
                                 { .fd = stop_fd, .events = POLLIN } };
        int pr = poll(pfd, stop_fd >= 0 ? 2 : 1, 20);
        if (pr > 0 && stop_fd >= 0 && (pfd[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            stop_seen = true;
            break;
        }
        if (pr > 0 && (pfd[0].revents & (POLLIN | POLLHUP))) {
            char buf[2048];
            ssize_t n;
            while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) {
                if (err_buf && err_sz > 1 && off + 1 < err_sz) {
                    size_t copy = (size_t)n;
                    if (off + copy >= err_sz) copy = err_sz - 1 - off;
                    memcpy(err_buf + off, buf, copy);
                    off += copy;
                    err_buf[off] = '\0';
                }
            }
            if (n == 0) eof = true;
        }
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) {
            exited = true;
            break;
        }
        if (w < 0 && errno != EINTR) {
            close(pipefd[0]);
            return false;
        }
        if (timeout_ms > 0 && om_transcode_elapsed_ms(&start) >= timeout_ms) {
            break;
        }
    }

    if (!exited) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        close(pipefd[0]);
        if (stopped) *stopped = stop_seen;
        return false;
    }

    char tail[2048];
    ssize_t n;
    while ((n = read(pipefd[0], tail, sizeof(tail))) > 0) {
        if (err_buf && err_sz > 1 && off + 1 < err_sz) {
            size_t copy = (size_t)n;
            if (off + copy >= err_sz) copy = err_sz - 1 - off;
            memcpy(err_buf + off, tail, copy);
            off += copy;
            err_buf[off] = '\0';
        }
    }
    close(pipefd[0]);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static inline bool om_spawn_run_timeout(const char* prog,
                                        char* const argv[],
                                        int timeout_ms,
                                        char* err_buf,
                                        size_t err_sz) {
    return om_spawn_run_timeout_ex(prog, argv, timeout_ms, -1, err_buf, err_sz, NULL);
}

static inline bool om_resolve_canonical_input(const char* input_path,
                                              char* resolved_out,
                                              size_t resolved_sz,
                                              struct stat* st_out) {
    if (!input_path || !*input_path || !resolved_out || resolved_sz < 2 || !st_out) return false;
    char real_buf[PATH_MAX];
    const char* canon = realpath(input_path, real_buf);
    if (!canon) canon = input_path;
    if (snprintf(resolved_out, resolved_sz, "%s", canon) >= (int)resolved_sz) return false;
    if (stat(resolved_out, st_out) != 0 || !S_ISREG(st_out->st_mode) || st_out->st_size <= 0) {
        return false;
    }
    return true;
}

static inline void om_transcode_gif_target_dims(int* out_max_w, int* out_max_h) {
    if (om_sys_is_low_ram()) {
        *out_max_w = 1280;
        *out_max_h = 720;
    } else {
        *out_max_w = 2560;
        *out_max_h = 1440;
    }
}

static inline bool om_transcode_gif_cache_path(const char* gif_path,
                                               int fps,
                                               int crf,
                                               int max_w,
                                               int max_h,
                                               char* out_mp4,
                                               size_t out_sz) {
    char dir_path[PATH_MAX];
    char canon[PATH_MAX];
    struct stat st;
    if (!om_video_cache_dir(dir_path, sizeof(dir_path))) return false;
    if (!om_mkdir_p(dir_path)) return false;
    if (!om_resolve_canonical_input(gif_path, canon, sizeof(canon), &st)) return false;

    char key[PATH_MAX + 256];
    snprintf(key, sizeof(key), "gif-v1|%s|%lld|%lld|%lld|fps=%d|crf=%d|max=%dx%d",
             canon,
             (long long)st.st_size,
             (long long)st.st_mtim.tv_sec,
             (long long)st.st_mtim.tv_nsec,
             fps, crf, max_w, max_h);
    return snprintf(out_mp4, out_sz, "%s/gif-%016" PRIx64 ".mp4",
                    dir_path, om_fnv1a64(key)) < (int)out_sz;
}

static inline bool om_transcode_poster_cache_path(const char* media_path,
                                                  int max_w,
                                                  char* out_png,
                                                  size_t out_sz) {
    char dir_path[PATH_MAX];
    char canon[PATH_MAX];
    struct stat st;
    if (!om_video_cache_dir(dir_path, sizeof(dir_path))) return false;
    if (!om_mkdir_p(dir_path)) return false;
    if (!om_resolve_canonical_input(media_path, canon, sizeof(canon), &st)) return false;

    char key[PATH_MAX + 256];
    snprintf(key, sizeof(key), "poster-v1|%s|%lld|%lld|%lld|max=%d",
             canon,
             (long long)st.st_size,
             (long long)st.st_mtim.tv_sec,
             (long long)st.st_mtim.tv_nsec,
             max_w);
    return snprintf(out_png, out_sz, "%s/poster-%016" PRIx64 ".png",
                    dir_path, om_fnv1a64(key)) < (int)out_sz;
}

// Cached GIF -> MP4 transcoder:
//   - MemTotal <= 2560 MiB caps to 1280x720, else 2560x1440
//   - fps=20, crf=20, +faststart, -an, yuv420p even dimensions
//   - FNV-1a key on path + size + mtime_ns + params
//   - Atomic .part-XXXXXX.mp4 rename + 512 MiB mtime-LRU eviction
//   - stop_fd (>= 0): a readable descriptor kills ffmpeg at once, the .part
//     file goes, and the call returns false with *stopped set
static inline bool om_transcode_prepare_gif_stop(const char* gif_path,
                                                 int fps,
                                                 int crf,
                                                 int max_w,
                                                 int max_h,
                                                 int stop_fd,
                                                 bool* stopped,
                                                 char* out_mp4,
                                                 size_t out_sz) {
    if (stopped) *stopped = false;
    char cached[PATH_MAX];
    if (!om_transcode_gif_cache_path(gif_path, fps, crf, max_w, max_h, cached, sizeof(cached))) {
        return false;
    }
    if (om_file_is_ready(cached)) {
        // Refresh mtime on cache hit so mtime-LRU keeps hot items
        utimensat(AT_FDCWD, cached, NULL, 0);
        if (snprintf(out_mp4, out_sz, "%s", cached) >= (int)out_sz) return false;
        return true;
    }

    char tmp[PATH_MAX + 32];
    if (om_transcode_temp_part(cached, ".mp4", tmp, sizeof(tmp)) != 0) return false;

    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    int threads = cores > 4 ? 4 : (cores > 1 ? (int)cores : 1);
    char fps_s[16], crf_s[16], threads_s[16], vf[256];
    snprintf(fps_s, sizeof(fps_s), "%d", fps);
    snprintf(crf_s, sizeof(crf_s), "%d", crf);
    snprintf(threads_s, sizeof(threads_s), "%d", threads);
    snprintf(vf, sizeof(vf),
             "fps=%d,scale='min(iw,%d)':'min(ih,%d)':force_original_aspect_ratio=decrease:flags=lanczos,"
             "scale='max(2,trunc(iw/2)*2)':'max(2,trunc(ih/2)*2)',format=yuv420p",
             fps, max_w, max_h);

    char* argv[32];
    int ai = 0;
    argv[ai++] = "ffmpeg";
    argv[ai++] = "-y";
    argv[ai++] = "-v";
    argv[ai++] = "error";
    argv[ai++] = "-nostdin";
    argv[ai++] = "-i";
    argv[ai++] = (char*)gif_path;
    argv[ai++] = "-map";
    argv[ai++] = "0:v:0";
    argv[ai++] = "-vf";
    argv[ai++] = vf;
    argv[ai++] = "-an";
    argv[ai++] = "-c:v";
    argv[ai++] = "libx264";
    argv[ai++] = "-threads";
    argv[ai++] = threads_s;
    argv[ai++] = "-preset";
    argv[ai++] = "veryfast";
    argv[ai++] = "-crf";
    argv[ai++] = crf_s;
    argv[ai++] = "-movflags";
    argv[ai++] = "+faststart";
    argv[ai++] = "-r";
    argv[ai++] = fps_s;
    argv[ai++] = tmp;
    argv[ai]   = NULL;

    char err_log[2048];
    bool halted = false;
    bool ok = om_spawn_run_timeout_ex("ffmpeg", argv, 300000, stop_fd, err_log, sizeof(err_log), &halted);
    if (halted) {
        unlink(tmp);
        if (stopped) *stopped = true;
        return false;
    }
    if (!ok || !om_file_is_ready(tmp) || rename(tmp, cached) != 0) {
        if (err_log[0]) {
            fprintf(stderr, "omarchy-ambient-video: gif transcode failed (%s): %s\n",
                    gif_path, err_log);
        }
        unlink(tmp);
        return false;
    }

    om_transcode_prune_cache(cached, gif_path);
    return snprintf(out_mp4, out_sz, "%s", cached) < (int)out_sz;
}

static inline bool om_transcode_prepare_gif_ex(const char* gif_path,
                                               int fps,
                                               int crf,
                                               int max_w,
                                               int max_h,
                                               char* out_mp4,
                                               size_t out_sz) {
    return om_transcode_prepare_gif_stop(gif_path, fps, crf, max_w, max_h, -1, NULL, out_mp4, out_sz);
}

// The GIF's cached MP4 with the same key as omarchy-ambient-video's, so both
// engines share one copy; interruptible through stop_fd (-1: not).
static inline bool om_transcode_prepare_gif_interruptible(const char* gif_path, int stop_fd, bool* stopped,
                                                          char* out_mp4, size_t out_sz) {
    int max_w = 2560, max_h = 1440;
    om_transcode_gif_target_dims(&max_w, &max_h);
    return om_transcode_prepare_gif_stop(gif_path, OM_TRANSCODE_GIF_FPS, OM_TRANSCODE_GIF_CRF, max_w, max_h,
                                         stop_fd, stopped, out_mp4, out_sz);
}

static inline bool om_transcode_prepare_gif(const char* gif_path, char* out_mp4, size_t out_sz) {
    return om_transcode_prepare_gif_interruptible(gif_path, -1, NULL, out_mp4, out_sz);
}

// Cached 1st-frame PNG poster extractor for videos and GIFs.
static inline bool om_transcode_extract_poster(const char* media_path, char* out_png, size_t out_sz) {
    int max_w = om_sys_is_low_ram() ? 1280 : 2560;
    char cached[PATH_MAX];
    if (!om_transcode_poster_cache_path(media_path, max_w, cached, sizeof(cached))) {
        return false;
    }
    if (om_file_is_ready(cached)) {
        utimensat(AT_FDCWD, cached, NULL, 0);
        if (snprintf(out_png, out_sz, "%s", cached) >= (int)out_sz) return false;
        return true;
    }

    char tmp[PATH_MAX + 32];
    if (om_transcode_temp_part(cached, ".png", tmp, sizeof(tmp)) != 0) return false;

    char vf[128];
    snprintf(vf, sizeof(vf), "scale=w='min(%d,iw)':h=-1", max_w);

    char* argv[24];
    int ai = 0;
    argv[ai++] = "ffmpeg";
    argv[ai++] = "-y";
    argv[ai++] = "-v";
    argv[ai++] = "error";
    argv[ai++] = "-nostdin";
    argv[ai++] = "-i";
    argv[ai++] = (char*)media_path;
    argv[ai++] = "-an";
    argv[ai++] = "-map";
    argv[ai++] = "0:v:0";
    argv[ai++] = "-frames:v";
    argv[ai++] = "1";
    argv[ai++] = "-vf";
    argv[ai++] = vf;
    argv[ai++] = tmp;
    argv[ai]   = NULL;

    char err_log[2048];
    bool ok = om_spawn_run_timeout("ffmpeg", argv, 120000, err_log, sizeof(err_log));
    if (!ok || !om_file_is_ready(tmp) || rename(tmp, cached) != 0) {
        if (err_log[0]) {
            fprintf(stderr, "omarchy-ambient-video: poster extraction failed (%s): %s\n",
                    media_path, err_log);
        }
        unlink(tmp);
        return false;
    }

    om_transcode_prune_cache(cached, media_path);
    return snprintf(out_png, out_sz, "%s", cached) < (int)out_sz;
}

// Content fingerprint for media files that may be copied to a transient
// location (e.g. ~/.local/state/omarchy/current/theme/) with a fresh mtime on
// every theme switch: hashes file size + first 64 KiB + last 64 KiB (~0.05 ms).
static inline bool om_file_content_hash64(const char* path, off_t size, uint64_t* out_hash) {
    if (!path || !*path || size <= 0 || !out_hash) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    uint64_t h = UINT64_C(14695981039346656037);
    uint64_t sz_u = (uint64_t)size;
    for (int i = 0; i < 8; i++) {
        h ^= (sz_u >> (i * 8)) & 0xffu;
        h *= UINT64_C(1099511628211);
    }
    unsigned char buf[65536];
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n <= 0) {
        close(fd);
        return false;
    }
    for (ssize_t i = 0; i < n; i++) {
        h ^= (uint64_t)buf[i];
        h *= UINT64_C(1099511628211);
    }
    if (size > (off_t)sizeof(buf)) {
        off_t tail_off = size - (off_t)sizeof(buf);
        if (pread(fd, buf, sizeof(buf), tail_off) == (ssize_t)sizeof(buf)) {
            for (size_t i = 0; i < sizeof(buf); i++) {
                h ^= (uint64_t)buf[i];
                h *= UINT64_C(1099511628211);
            }
        }
    }
    close(fd);
    *out_hash = h;
    return true;
}

static inline bool om_transcode_downscale_cache_path(const char* media_path,
                                                     int target_w,
                                                     int target_h,
                                                     char* out_mp4,
                                                     size_t out_sz) {
    char dir_path[PATH_MAX];
    char canon[PATH_MAX];
    struct stat st;
    if (target_w < 2 || target_h < 2) return false;
    if (!om_video_cache_dir(dir_path, sizeof(dir_path))) return false;
    if (!om_mkdir_p(dir_path)) return false;
    if (!om_resolve_canonical_input(media_path, canon, sizeof(canon), &st)) return false;

    uint64_t chash = 0;
    char key[PATH_MAX + 256];
    if (om_file_content_hash64(canon, st.st_size, &chash)) {
        snprintf(key, sizeof(key), "downscale-v2|%016" PRIx64 "|%lld|w=%d|h=%d",
                 chash, (long long)st.st_size, target_w, target_h);
    } else {
        snprintf(key, sizeof(key), "downscale-v1|%s|%lld|%lld|%lld|w=%d|h=%d",
                 canon,
                 (long long)st.st_size,
                 (long long)st.st_mtim.tv_sec,
                 (long long)st.st_mtim.tv_nsec,
                 target_w, target_h);
    }
    return snprintf(out_mp4, out_sz, "%s/scale-%016" PRIx64 ".mp4",
                    dir_path, om_fnv1a64(key)) < (int)out_sz;
}

// Cached display-sized H.264 copy for low-RAM machines playing oversized (e.g.
// 4K) loops/intros on a 1080p display: -bf 0 -refs 2 -level 41 keeps the VAAPI
// decode pool tiny (~6 surfaces, ~9 MiB PSS instead of 20 surfaces / ~105 MiB
// PSS + 360 MiB GEM Shmem). Tries hardware VAAPI encode first when a render
// node is supplied, then falls back to software libx264 superfast. With
// stop_fd >= 0, a readable descriptor kills the running ffmpeg at once, skips
// the software retry, removes the .part file and returns false with *stopped.
static inline bool om_transcode_prepare_downscale_stop(const char* media_path,
                                                       int target_w,
                                                       int target_h,
                                                       const char* vaapi_device,
                                                       int stop_fd,
                                                       bool* stopped,
                                                       char* out_mp4,
                                                       size_t out_sz) {
    if (stopped) *stopped = false;
    char cached[PATH_MAX];
    if (!om_transcode_downscale_cache_path(media_path, target_w, target_h, cached, sizeof(cached))) {
        return false;
    }
    if (om_file_is_ready(cached)) {
        utimensat(AT_FDCWD, cached, NULL, 0);
        return snprintf(out_mp4, out_sz, "%s", cached) < (int)out_sz;
    }

    char tmp[PATH_MAX + 32];
    if (om_transcode_temp_part(cached, ".mp4", tmp, sizeof(tmp)) != 0) return false;

    bool ok = false;
    char err_log[2048];
    if (vaapi_device && *vaapi_device) {
        char vf_va[128];
        snprintf(vf_va, sizeof(vf_va), "scale_vaapi=w=%d:h=%d:format=nv12", target_w, target_h);
        char* argv[32];
        int ai = 0;
        argv[ai++] = "ffmpeg";
        argv[ai++] = "-y";
        argv[ai++] = "-v";
        argv[ai++] = "error";
        argv[ai++] = "-nostdin";
        argv[ai++] = "-hwaccel";
        argv[ai++] = "vaapi";
        argv[ai++] = "-hwaccel_device";
        argv[ai++] = (char*)vaapi_device;
        argv[ai++] = "-hwaccel_output_format";
        argv[ai++] = "vaapi";
        argv[ai++] = "-i";
        argv[ai++] = (char*)media_path;
        argv[ai++] = "-an";
        argv[ai++] = "-map";
        argv[ai++] = "0:v:0";
        argv[ai++] = "-vf";
        argv[ai++] = vf_va;
        argv[ai++] = "-c:v";
        argv[ai++] = "h264_vaapi";
        argv[ai++] = "-qp";
        argv[ai++] = "20";
        argv[ai++] = "-bf";
        argv[ai++] = "0";
        argv[ai++] = "-refs";
        argv[ai++] = "2";
        argv[ai++] = "-level";
        argv[ai++] = "41";
        argv[ai++] = "-movflags";
        argv[ai++] = "+faststart";
        argv[ai++] = tmp;
        argv[ai]   = NULL;
        bool halted = false;
        ok = om_spawn_run_timeout_ex("ffmpeg", argv, 60000, stop_fd, err_log, sizeof(err_log), &halted) &&
             om_file_is_ready(tmp);
        if (!ok) unlink(tmp);
        if (halted) {
            if (stopped) *stopped = true;
            return false;
        }
    }

    if (!ok) {
        if (om_transcode_temp_part(cached, ".mp4", tmp, sizeof(tmp)) != 0) return false;
        long cores = sysconf(_SC_NPROCESSORS_ONLN);
        int threads = cores > 4 ? 4 : (cores > 1 ? (int)cores : 1);
        char threads_s[16], vf_sw[128];
        snprintf(threads_s, sizeof(threads_s), "%d", threads);
        snprintf(vf_sw, sizeof(vf_sw), "scale=%d:%d:flags=lanczos,format=yuv420p", target_w, target_h);
        char* argv[32];
        int ai = 0;
        argv[ai++] = "ffmpeg";
        argv[ai++] = "-y";
        argv[ai++] = "-v";
        argv[ai++] = "error";
        argv[ai++] = "-nostdin";
        argv[ai++] = "-i";
        argv[ai++] = (char*)media_path;
        argv[ai++] = "-an";
        argv[ai++] = "-map";
        argv[ai++] = "0:v:0";
        argv[ai++] = "-vf";
        argv[ai++] = vf_sw;
        argv[ai++] = "-c:v";
        argv[ai++] = "libx264";
        argv[ai++] = "-threads";
        argv[ai++] = threads_s;
        argv[ai++] = "-preset";
        argv[ai++] = "superfast";
        argv[ai++] = "-crf";
        argv[ai++] = "19";
        argv[ai++] = "-bf";
        argv[ai++] = "0";
        argv[ai++] = "-refs";
        argv[ai++] = "2";
        argv[ai++] = "-level";
        argv[ai++] = "4.1";
        argv[ai++] = "-movflags";
        argv[ai++] = "+faststart";
        argv[ai++] = tmp;
        argv[ai]   = NULL;
        bool halted = false;
        ok = om_spawn_run_timeout_ex("ffmpeg", argv, 120000, stop_fd, err_log, sizeof(err_log), &halted) &&
             om_file_is_ready(tmp);
        if (halted && stopped) *stopped = true;
    }

    if (!ok || rename(tmp, cached) != 0) {
        unlink(tmp);
        return false;
    }
    om_transcode_prune_cache(cached, media_path);
    return snprintf(out_mp4, out_sz, "%s", cached) < (int)out_sz;
}

static inline bool om_transcode_prepare_downscale(const char* media_path,
                                                  int target_w,
                                                  int target_h,
                                                  const char* vaapi_device,
                                                  char* out_mp4,
                                                  size_t out_sz) {
    return om_transcode_prepare_downscale_stop(media_path, target_w, target_h, vaapi_device, -1, NULL, out_mp4,
                                               out_sz);
}

#endif // OMARCHY_AMBIENT_TRANSCODE_H
