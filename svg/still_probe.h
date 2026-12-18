// Dimensions of a still from its header, for the size guard before decoding.
//
// gdk_pixbuf_get_file_info() decodes a JPEG or WebP in full to report its
// size (~95 ms for a 2880x1800 theme JPEG on an Ivy Bridge i5), so a guarded
// load decoded every still twice. JPEG, PNG and WebP keep their size in the
// first bytes; any other format, or a header this does not follow, returns
// false and the caller asks gdk-pixbuf as before.
#ifndef OMARCHY_AMBIENT_SVG_STILL_PROBE_H
#define OMARCHY_AMBIENT_SVG_STILL_PROBE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static inline uint32_t om_probe_be16(const uint8_t* p) { return ((uint32_t)p[0] << 8) | p[1]; }
static inline uint32_t om_probe_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static inline uint32_t om_probe_le24(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

// JPEG: the first start-of-frame marker after any number of segments.
static inline bool om_probe_jpeg(FILE* f, int* w, int* h) {
    if (fseek(f, 2, SEEK_SET) != 0) return false;
    for (int guard = 0; guard < 4096; guard++) {
        int c = fgetc(f);
        if (c != 0xFF) return false;
        int m;
        do {
            m = fgetc(f);
        } while (m == 0xFF);
        if (m == EOF) return false;
        // Markers without a length: TEM, RSTn, SOI. EOI or SOS before a frame: no size here.
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) continue;
        if (m == 0xD9 || m == 0xDA) return false;
        uint8_t len_b[2];
        if (fread(len_b, 1, 2, f) != 2) return false;
        uint32_t len = om_probe_be16(len_b);
        if (len < 2) return false;
        bool sof = m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC;
        if (sof) {
            uint8_t b[5];
            if (len < 7 || fread(b, 1, 5, f) != 5) return false;
            *h = (int)om_probe_be16(b + 1);
            *w = (int)om_probe_be16(b + 3);
            return *w > 0 && *h > 0;
        }
        if (fseek(f, (long)len - 2, SEEK_CUR) != 0) return false;
    }
    return false;
}

static inline bool om_still_probe_dims(const char* path, int* w, int* h) {
    *w = *h = 0;
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    uint8_t b[32];
    size_t n = fread(b, 1, sizeof(b), f);
    bool ok = false;
    if (n >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) {
        ok = om_probe_jpeg(f, w, h);
    } else if (n >= 24 && memcmp(b, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(b + 12, "IHDR", 4) == 0) {
        uint32_t pw = om_probe_be32(b + 16), ph = om_probe_be32(b + 20);
        if (pw > 0 && ph > 0 && pw <= INT32_MAX && ph <= INT32_MAX) {
            *w = (int)pw;
            *h = (int)ph;
            ok = true;
        }
    } else if (n >= 30 && memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WEBP", 4) == 0) {
        if (memcmp(b + 12, "VP8 ", 4) == 0 && b[23] == 0x9d && b[24] == 0x01 && b[25] == 0x2a) {
            *w = (int)((b[26] | (b[27] << 8)) & 0x3fff);
            *h = (int)((b[28] | (b[29] << 8)) & 0x3fff);
        } else if (memcmp(b + 12, "VP8L", 4) == 0 && b[20] == 0x2f) {
            uint32_t bits = (uint32_t)b[21] | ((uint32_t)b[22] << 8) | ((uint32_t)b[23] << 16) | ((uint32_t)b[24] << 24);
            *w = (int)(bits & 0x3fff) + 1;
            *h = (int)((bits >> 14) & 0x3fff) + 1;
        } else if (memcmp(b + 12, "VP8X", 4) == 0) {
            *w = (int)om_probe_le24(b + 24) + 1;
            *h = (int)om_probe_le24(b + 27) + 1;
        }
        ok = *w > 0 && *h > 0;
    }
    fclose(f);
    if (!ok) *w = *h = 0;
    return ok;
}

#endif
