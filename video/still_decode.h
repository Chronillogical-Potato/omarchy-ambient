#ifndef OMARCHY_AMBIENT_STILL_DECODE_H
#define OMARCHY_AMBIENT_STILL_DECODE_H

#include <math.h>
#include <stdatomic.h>
#include <dlfcn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/buffer.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>

#define OM_STILL_MAX_PIXELS (64LL * 1024LL * 1024LL)
#define OM_STILL_MAX_TEX_DIM 8192

typedef struct {
    uint8_t* rgba;
    int width;
    int height;
    int src_width;
    int src_height;
    bool opaque;
} OmStillImage;

static inline void om_still_buffer_keep(void* opaque, uint8_t* data) {
    (void)opaque;
    (void)data;
}

static inline void om_still_image_free(OmStillImage* img) {
    if (!img) return;
    free(img->rgba);
    memset(img, 0, sizeof(*img));
}

// Premultiply straight RGBA8888 in-place for GL_ONE / GL_ONE_MINUS_SRC_ALPHA blending.
// Fast no-op when img->opaque is true (all alpha == 255).
static inline void om_still_premultiply_rgba(OmStillImage* img) {
    if (!img || !img->rgba || img->opaque || img->width <= 0 || img->height <= 0) return;
    size_t n = (size_t)img->width * (size_t)img->height;
    uint8_t* p = img->rgba;
    for (size_t i = 0; i < n; i++) {
        uint32_t a = p[3];
        if (a == 0) {
            p[0] = 0;
            p[1] = 0;
            p[2] = 0;
        } else if (a < 255) {
            p[0] = (uint8_t)((p[0] * a + 127u) / 255u);
            p[1] = (uint8_t)((p[1] * a + 127u) / 255u);
            p[2] = (uint8_t)((p[2] * a + 127u) / 255u);
        }
        p += 4;
    }
}

static inline int om_still_interrupt_cb(void* opaque) {
    const atomic_bool* cancelled = (const atomic_bool*)opaque;
    return (cancelled && atomic_load(cancelled)) ? 1 : 0;
}

static inline enum AVPixelFormat om_still_normalize_yuvj(enum AVPixelFormat fmt,
                                                         enum AVColorRange* range) {
    switch (fmt) {
        case AV_PIX_FMT_YUVJ420P:
            *range = AVCOL_RANGE_JPEG;
            return AV_PIX_FMT_YUV420P;
        case AV_PIX_FMT_YUVJ422P:
            *range = AVCOL_RANGE_JPEG;
            return AV_PIX_FMT_YUV422P;
        case AV_PIX_FMT_YUVJ444P:
            *range = AVCOL_RANGE_JPEG;
            return AV_PIX_FMT_YUV444P;
        case AV_PIX_FMT_YUVJ440P:
            *range = AVCOL_RANGE_JPEG;
            return AV_PIX_FMT_YUV440P;
        default:
            return fmt;
    }
}

static inline void om_still_apply_colorspace(struct SwsContext* sws, const AVFrame* frame) {
    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get((enum AVPixelFormat)frame->format);
    if (!desc || (desc->flags & AV_PIX_FMT_FLAG_RGB)) return;

    int* inv_table = NULL;
    int* table = NULL;
    int src_range = 0, dst_range = 0, brightness = 0, contrast = 0, saturation = 0;
    if (sws_getColorspaceDetails(sws, &inv_table, &src_range, &table, &dst_range,
                                 &brightness, &contrast, &saturation) < 0) {
        return;
    }
    if (frame->colorspace != AVCOL_SPC_UNSPECIFIED) {
        inv_table = (int*)sws_getCoefficients(frame->colorspace);
    }
    if (frame->color_range != AVCOL_RANGE_UNSPECIFIED) {
        src_range = (frame->color_range == AVCOL_RANGE_JPEG) ? 1 : 0;
    }
    sws_setColorspaceDetails(sws, inv_table, src_range, table, dst_range,
                             brightness, contrast, saturation);
}

static inline bool om_still_rgba_is_opaque(const uint8_t* rgba, int w, int h) {
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; i++) {
        if (rgba[i * 4 + 3] != 255) return false;
    }
    return true;
}

// Worker threads of the still decoder and its scaler. A process that decodes
// a still only around a crossfade (omarchy-ambient-vdirect) defines it to 1
// before including this header: no thread pool, and no glibc malloc arenas
// left behind by threads that ran once.
#ifndef OM_STILL_MAX_THREADS
#define OM_STILL_MAX_THREADS 4
#endif

static inline int om_still_worker_threads(void) {
    if (OM_STILL_MAX_THREADS <= 1) return 1;
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    if (cores > OM_STILL_MAX_THREADS) return OM_STILL_MAX_THREADS;
    if (cores < 1) return 1;
    return (int)cores;
}

// A simple WebP file (one VP8L or VP8 image, no extended header) is decoded
// by libwebp when it can be loaded, and the frame handed on is the one
// FFmpeg's decoder would give, so swscale makes the same picture:
//  - lossless (VP8L): ARGB, 1.7 to 2.8x faster than FFmpeg's VP8L decoder on
//    an Ivy Bridge; lossless decoding has no colour conversion of its own.
//  - lossy (VP8): the decoded Y'CbCr planes (VP8 decoding is bit exact), tagged
//    as FFmpeg tags them (BT.601, limited range), 2.1x faster on the same CPU.
// Files with alpha or animation (VP8X) stay with FFmpeg.
typedef int (*OmWebpGetInfo)(const uint8_t*, size_t, int*, int*);
typedef uint8_t* (*OmWebpDecodeArgbInto)(const uint8_t*, size_t, uint8_t*, size_t, int);
typedef uint8_t* (*OmWebpDecodeYuvInto)(const uint8_t*, size_t, uint8_t*, size_t, int, uint8_t*, size_t, int,
                                        uint8_t*, size_t, int);

// MemAvailable from /proc/meminfo in bytes, or 0 when it cannot be read.
static inline uint64_t om_still_mem_available(void) {
    FILE* f = fopen("/proc/meminfo", "r");
    if (!f) return 0;
    char line[128];
    unsigned long long kb = 0;
    while (fgets(line, sizeof(line), f))
        if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) break;
    fclose(f);
    return (uint64_t)kb * 1024;
}

static inline bool om_still_webp(const char* path, AVFrame* frame) {
    static void* lib;
    static bool tried;
    static OmWebpGetInfo get_info;
    static OmWebpDecodeArgbInto decode_argb;
    static OmWebpDecodeYuvInto decode_yuv;
#ifdef OM_STILL_NO_LIBWEBP
    (void)path;
    (void)frame;
    return false;
#endif
    uint8_t head[16];
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    bool riff = fread(head, 1, sizeof(head), f) == sizeof(head) && !memcmp(head, "RIFF", 4);
    bool lossless = riff && !memcmp(head + 8, "WEBPVP8L", 8);
    bool lossy = riff && !memcmp(head + 8, "WEBPVP8 ", 8);
    if (!lossless && !lossy) {
        fclose(f);
        return false;
    }
    if (!tried) {
        tried = true;
        lib = dlopen("libwebp.so.7", RTLD_NOW | RTLD_LOCAL);
        if (lib) {
            get_info = (OmWebpGetInfo)dlsym(lib, "WebPGetInfo");
            decode_argb = (OmWebpDecodeArgbInto)dlsym(lib, "WebPDecodeARGBInto");
            decode_yuv = (OmWebpDecodeYuvInto)dlsym(lib, "WebPDecodeYUVInto");
        }
    }
    bool ok = false;
    uint8_t* data = NULL;
    long size = 0;
    int w = 0, h = 0;
    if (get_info && (lossless ? decode_argb != NULL : decode_yuv != NULL) && fseek(f, 0, SEEK_END) == 0 &&
        (size = ftell(f)) > 16 && size < (1L << 30) && fseek(f, 0, SEEK_SET) == 0 &&
        (data = (uint8_t*)malloc((size_t)size)) && fread(data, 1, (size_t)size, f) == (size_t)size &&
        get_info(data, (size_t)size, &w, &h) && w > 0 && h > 0 && (int64_t)w * (int64_t)h <= OM_STILL_MAX_PIXELS) {
        if (lossless) {
            // libwebp keeps its own full ARGB copy while it decodes, one more
            // picture than FFmpeg's decoder holds (+70 MB for a 5120x3413
            // still). Only take that while it is a small share of free memory.
            if ((uint64_t)w * (uint64_t)h * 4 * 8 <= om_still_mem_available()) {
                frame->format = AV_PIX_FMT_ARGB;
                frame->width = w;
                frame->height = h;
                ok = av_frame_get_buffer(frame, 0) == 0 &&
                     decode_argb(data, (size_t)size, frame->data[0], (size_t)frame->linesize[0] * (size_t)h,
                                 frame->linesize[0]) != NULL;
            }
        } else {
            // The VP8 decoder works a macroblock row at a time: no extra picture.
            frame->format = AV_PIX_FMT_YUV420P;
            frame->width = w;
            frame->height = h;
            frame->colorspace = AVCOL_SPC_BT470BG;
            frame->color_range = AVCOL_RANGE_MPEG;
            int ch = (h + 1) / 2;
            ok = av_frame_get_buffer(frame, 0) == 0 &&
                 decode_yuv(data, (size_t)size, frame->data[0], (size_t)frame->linesize[0] * (size_t)h,
                            frame->linesize[0], frame->data[1], (size_t)frame->linesize[1] * (size_t)ch,
                            frame->linesize[1], frame->data[2], (size_t)frame->linesize[2] * (size_t)ch,
                            frame->linesize[2]) != NULL;
        }
        if (!ok) av_frame_unref(frame);
    }
    free(data);
    fclose(f);
    return ok;
}

// Decode first frame of a still image (PNG/JPEG/WebP/AVIF/PPM/etc.) to tightly
// packed RGBA8888, enforcing a 64 MP cap, proper NULL-packet EOF flush for
// delayed decoders, cover-crop target sizing, and exact alpha-opacity detection.
static inline bool om_still_decode_file_cancel(const char* path,
                                               int target_w,
                                               int target_h,
                                               OmStillImage* out,
                                               atomic_bool* cancelled) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!path || !*path) return false;

    AVFormatContext* fmt = avformat_alloc_context();
    if (!fmt) return false;
    fmt->interrupt_callback = (AVIOInterruptCB){ om_still_interrupt_cb, cancelled };

    AVDictionary* open_opts = NULL;
    av_dict_set(&open_opts, "protocol_whitelist", "file,pipe", 0);
    int open_rc = avformat_open_input(&fmt, path, NULL, &open_opts);
    av_dict_free(&open_opts);
    if (open_rc < 0) {
        return false;
    }

    int video_stream = -1;
    for (int probe = 0; probe < 2 && video_stream < 0; probe++) {
        if (probe == 1 && avformat_find_stream_info(fmt, NULL) < 0) {
            avformat_close_input(&fmt);
            return false;
        }
        for (unsigned int i = 0; i < fmt->nb_streams; i++) {
            const AVCodecParameters* par = fmt->streams[i]->codecpar;
            if (par->codec_type == AVMEDIA_TYPE_VIDEO && par->codec_id != AV_CODEC_ID_NONE) {
                video_stream = (int)i;
                break;
            }
        }
    }
    if (video_stream < 0) {
        avformat_close_input(&fmt);
        return false;
    }

    const AVCodecParameters* par = fmt->streams[video_stream]->codecpar;
    if (par->width > 0 && par->height > 0 &&
        (int64_t)par->width * (int64_t)par->height > OM_STILL_MAX_PIXELS) {
        avformat_close_input(&fmt);
        return false;
    }

    const AVCodec* codec = avcodec_find_decoder(par->codec_id);
    if (!codec) {
        avformat_close_input(&fmt);
        return false;
    }

    AVCodecContext* dec = NULL;
    AVFrame* frame = NULL;
    AVFrame* rgb = NULL;
    AVPacket* pkt = NULL;
    struct SwsContext* sws = NULL;
    uint8_t* buf = NULL;
    bool ok = false;
    int threads = om_still_worker_threads();

    if (par->codec_id == AV_CODEC_ID_WEBP) {
        frame = av_frame_alloc();
        rgb = av_frame_alloc();
        if (!frame || !rgb) goto cleanup;
        if (om_still_webp(path, frame)) goto decoded;
    }
    dec = avcodec_alloc_context3(codec);
    if (!dec) goto cleanup;
    if (avcodec_parameters_to_context(dec, par) < 0) goto cleanup;
    dec->max_pixels = OM_STILL_MAX_PIXELS;
    dec->thread_count = threads;
    if (avcodec_open2(dec, codec, NULL) < 0) goto cleanup;

    if (!frame) frame = av_frame_alloc();
    if (!rgb) rgb = av_frame_alloc();
    pkt = av_packet_alloc();
    if (!frame || !rgb || !pkt) goto cleanup;

    for (;;) {
        if (om_still_interrupt_cb(cancelled)) goto cleanup;
        if (av_read_frame(fmt, pkt) < 0) break;
        if (pkt->stream_index != video_stream) {
            av_packet_unref(pkt);
            continue;
        }
        int send_rc = avcodec_send_packet(dec, pkt);
        av_packet_unref(pkt);
        if (send_rc == AVERROR(EAGAIN)) {
            if (avcodec_receive_frame(dec, frame) == 0) break;
            continue;
        }
        if (send_rc < 0) break;
        if (avcodec_receive_frame(dec, frame) == 0) break;
    }

    // PNG, AVIF, WebP, and multi-threaded decoders hold frames until flushed with NULL.
    if (frame->width <= 0 || frame->height <= 0) {
        if (avcodec_send_packet(dec, NULL) == 0) {
            while (avcodec_receive_frame(dec, frame) == AVERROR(EAGAIN)) {}
        }
    }

decoded:
    if (om_still_interrupt_cb(cancelled) || frame->width <= 0 || frame->height <= 0) {
        goto cleanup;
    }
    if ((int64_t)frame->width * (int64_t)frame->height > OM_STILL_MAX_PIXELS) {
        goto cleanup;
    }

    int src_w = frame->width;
    int src_h = frame->height;
    int dst_w = src_w;
    int dst_h = src_h;

    // Cover-crop sizing: keep enough resolution so center-cropping to target_w x target_h
    // stays 1:1 sharp without wasting memory decoding e.g. 8K down to a 1080p screen.
    if (target_w > 0 && target_h > 0 && (dst_w > target_w || dst_h > target_h)) {
        double sx = (double)target_w / (double)dst_w;
        double sy = (double)target_h / (double)dst_h;
        double s = sx > sy ? sx : sy;
        if (s < 1.0) {
            dst_w = (int)lrint((double)dst_w * s);
            dst_h = (int)lrint((double)dst_h * s);
        }
    }
    if (dst_w > OM_STILL_MAX_TEX_DIM || dst_h > OM_STILL_MAX_TEX_DIM) {
        double sx = (double)OM_STILL_MAX_TEX_DIM / (double)dst_w;
        double sy = (double)OM_STILL_MAX_TEX_DIM / (double)dst_h;
        double s = sx < sy ? sx : sy;
        dst_w = (int)lrint((double)dst_w * s);
        dst_h = (int)lrint((double)dst_h * s);
    }
    if (dst_w < 1) dst_w = 1;
    if (dst_h < 1) dst_h = 1;

    frame->format = om_still_normalize_yuvj((enum AVPixelFormat)frame->format, &frame->color_range);
    const AVPixFmtDescriptor* src_desc = av_pix_fmt_desc_get((enum AVPixelFormat)frame->format);
    bool may_have_alpha = !src_desc ||
                          ((src_desc->flags & (AV_PIX_FMT_FLAG_ALPHA | AV_PIX_FMT_FLAG_PAL)) != 0);

    sws = sws_alloc_context();
    if (!sws) goto cleanup;
    av_opt_set_int(sws, "srcw", src_w, 0);
    av_opt_set_int(sws, "srch", src_h, 0);
    av_opt_set_int(sws, "src_format", frame->format, 0);
    av_opt_set_int(sws, "dstw", dst_w, 0);
    av_opt_set_int(sws, "dsth", dst_h, 0);
    av_opt_set_int(sws, "dst_format", AV_PIX_FMT_RGBA, 0);
    av_opt_set_int(sws, "sws_flags", SWS_BILINEAR | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INT, 0);
    av_opt_set_int(sws, "threads",
                   ((int64_t)src_w * (int64_t)src_h >= 512LL * 1024LL) ? threads : 1, 0);
    if (sws_init_context(sws, NULL, NULL) < 0) goto cleanup;
    om_still_apply_colorspace(sws, frame);

    // One allocation: the scaler writes straight into the buffer the caller
    // keeps, as tightly packed rows. It is wrapped in a frame that does not
    // own it, since sws_scale_frame() allocates only a frame without buffers.
    // 64-byte alignment suits every SIMD writer, and the tail padding absorbs
    // one that finishes the last row in whole vectors.
    size_t row_bytes = (size_t)dst_w * 4u;
    size_t total_bytes = row_bytes * (size_t)dst_h;
    if (posix_memalign((void**)&buf, 64, (total_bytes + 64u + 63u) & ~(size_t)63u) != 0) {
        buf = NULL;
        goto cleanup;
    }
    rgb->format = AV_PIX_FMT_RGBA;
    rgb->width = dst_w;
    rgb->height = dst_h;
    rgb->buf[0] = av_buffer_create(buf, total_bytes, om_still_buffer_keep, NULL, 0);
    if (!rgb->buf[0]) goto cleanup;
    rgb->data[0] = buf;
    rgb->linesize[0] = (int)row_bytes;
    if (om_still_interrupt_cb(cancelled)) goto cleanup;
    if (sws_scale_frame(sws, rgb, frame) < 0) goto cleanup;
    // A scaler that replaced the buffers it was given is not one this was
    // written for: fail rather than return pixels that were never written.
    if (rgb->data[0] != buf || rgb->linesize[0] != (int)row_bytes) goto cleanup;

    out->rgba = buf;
    out->width = dst_w;
    out->height = dst_h;
    out->src_width = src_w;
    out->src_height = src_h;
    out->opaque = may_have_alpha ? om_still_rgba_is_opaque(buf, dst_w, dst_h) : true;
    buf = NULL;
    ok = true;

cleanup:
    if (sws) sws_freeContext(sws);
    if (pkt) av_packet_free(&pkt);
    if (frame) av_frame_free(&frame);
    if (rgb) av_frame_free(&rgb);
    free(buf);
    if (dec) avcodec_free_context(&dec);
    if (fmt) avformat_close_input(&fmt);
    return ok;
}

static inline bool om_still_decode_file(const char* path,
                                        int target_w,
                                        int target_h,
                                        OmStillImage* out) {
    return om_still_decode_file_cancel(path, target_w, target_h, out, NULL);
}

#endif // OMARCHY_AMBIENT_STILL_DECODE_H
