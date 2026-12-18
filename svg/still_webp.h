// A simple opaque WebP still decoded by libwebp straight into a GdkPixbuf.
//
// gdk-pixbuf hands WebP to its loader (glycin's sandboxed process on current
// gdk-pixbuf, webp-pixbuf-loader before it), and both end in libwebp: a
// 5120x2880 theme WebP took 392 ms that way on a 2015 Broadwell i5 and 93 ms
// through libwebp itself, the same bytes. Only the simple formats come this
// way: a lossy "VP8 " file, or a lossless "VP8L" one that says it uses no
// alpha. Neither can carry EXIF orientation, an ICC profile or animation, so
// gdk-pixbuf has nothing more to apply. Anything else (VP8X, alpha, another
// format, libwebp missing) returns NULL and the caller asks gdk-pixbuf.
//
// libwebp is opened at run time, as the video engine's still decoder does:
// gdk-pixbuf's own loader already pulls it in where WebP stills work at all.
#ifndef OMARCHY_AMBIENT_SVG_STILL_WEBP_H
#define OMARCHY_AMBIENT_SVG_STILL_WEBP_H

#include <dlfcn.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (*OmSvgWebpGetInfo)(const uint8_t*, size_t, int*, int*);
typedef uint8_t* (*OmSvgWebpDecodeRgbInto)(const uint8_t*, size_t, uint8_t*, size_t, int);

// Is this the head of a lossy WebP, or of a lossless one with no alpha?
static inline bool om_webp_simple_opaque(const uint8_t* b, size_t n) {
    if (n < 25 || memcmp(b, "RIFF", 4) != 0 || memcmp(b + 8, "WEBP", 4) != 0) return false;
    if (memcmp(b + 12, "VP8 ", 4) == 0) return true;
    if (memcmp(b + 12, "VP8L", 4) == 0 && b[20] == 0x2f) {
        uint32_t bits = (uint32_t)b[21] | ((uint32_t)b[22] << 8) | ((uint32_t)b[23] << 16) | ((uint32_t)b[24] << 24);
        return ((bits >> 28) & 1u) == 0;  // alpha_is_used
    }
    return false;
}

static inline uint64_t om_webp_mem_available(void) {
    FILE* f = fopen("/proc/meminfo", "r");
    if (!f) return 0;
    char line[128];
    unsigned long long kb = 0;
    while (fgets(line, sizeof(line), f))
        if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) break;
    fclose(f);
    return (uint64_t)kb * 1024;
}

static void om_webp_pixbuf_free(guchar* pixels, gpointer data) {
    (void)data;
    free(pixels);
}

// The still at path as an RGB GdkPixbuf laid out as gdk-pixbuf lays one out
// (rows padded to 4 bytes), or NULL. max_pixels bounds what is decoded.
static inline GdkPixbuf* om_webp_load_pixbuf(const char* path, int64_t max_pixels) {
    static bool tried;
    static OmSvgWebpGetInfo get_info;
    static OmSvgWebpDecodeRgbInto decode_rgb;
    if (!path) return NULL;
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t head[32];
    size_t got = fread(head, 1, sizeof(head), f);
    if (!om_webp_simple_opaque(head, got)) {
        fclose(f);
        return NULL;
    }
    if (!tried) {
        tried = true;
        void* lib = dlopen("libwebp.so.7", RTLD_NOW | RTLD_LOCAL);
        if (lib) {
            get_info = (OmSvgWebpGetInfo)dlsym(lib, "WebPGetInfo");
            decode_rgb = (OmSvgWebpDecodeRgbInto)dlsym(lib, "WebPDecodeRGBInto");
        }
    }
    GdkPixbuf* out = NULL;
    uint8_t* data = NULL;
    uint8_t* pixels = NULL;
    long size = 0;
    int w = 0, h = 0;
    if (get_info && decode_rgb && fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 32 && size < (1L << 30) &&
        fseek(f, 0, SEEK_SET) == 0 && (data = (uint8_t*)malloc((size_t)size)) &&
        fread(data, 1, (size_t)size, f) == (size_t)size && get_info(data, (size_t)size, &w, &h) && w > 0 && h > 0 &&
        (int64_t)w * (int64_t)h <= max_pixels &&
        // A lossless picture is decoded through libwebp's own full ARGB copy
        // (+52 MB for 5120x2560); only while that is a small share of free
        // memory, as the video engine's still decoder does.
        (memcmp(head + 12, "VP8L", 4) != 0 || (uint64_t)w * (uint64_t)h * 4u * 8u <= om_webp_mem_available())) {
        size_t stride = ((size_t)w * 3u + 3u) & ~(size_t)3u;
        size_t bytes = stride * (size_t)h;
        pixels = (uint8_t*)malloc(bytes);
        if (pixels && decode_rgb(data, (size_t)size, pixels, bytes, (int)stride)) {
            out = gdk_pixbuf_new_from_data(pixels, GDK_COLORSPACE_RGB, FALSE, 8, w, h, (int)stride,
                                           om_webp_pixbuf_free, NULL);
        }
        if (!out) free(pixels);
    }
    free(data);
    fclose(f);
    return out;
}

#endif
