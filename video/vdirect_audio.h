#ifndef OMARCHY_AMBIENT_VDIRECT_AUDIO_H
#define OMARCHY_AMBIENT_VDIRECT_AUDIO_H

// Sound for omarchy-ambient-vdirect, without libmpv and without linking any
// audio library. Nothing here runs for a muted clip or one without an audio
// stream: no dlopen, no thread, no socket, no allocation.
//
// A clip played with sound gets:
//   - its own demuxer of the original file (audio stream only, every other
//     stream discarded), so the video's display-sized or GIF copies, its
//     packet cache and its seeks stay as they are;
//   - FFmpeg's built-in decoder for the track and libswresample, into
//     48 kHz stereo float (F32LE interleaved);
//   - a lock-free single-producer/single-consumer ring (OmVdAudioRing): the
//     engine's main loop fills it, PipeWire's realtime thread drains it;
//   - libpipewire-0.3.so.0, opened with dlopen only then (RTLD_LOCAL), one
//     pw_thread_loop and one pw_stream (Audio/Playback/Music, F32, autoconnect,
//     mapped buffers, realtime process callback), created inactive.
//
// Sync: every decoded sample has a place on the video's presentation
// timeline (the caller passes the pass's offset and first timestamp, and the
// monotonic clock base). The pump (om_vd_audio_pump) writes a sample into
// the ring only when it will be heard when its frame is shown: late audio is
// dropped, early audio waits behind silence. The stream is corked
// (pw_stream_set_active false) and the ring flushed whenever the video stops
// (pause, occlusion, battery, a still, an unload); a loop rewind starts the
// next pass in step with the video's and flushes what the ring holds past
// the end of the old one.
//
// Define OM_VD_AUDIO_RING_ONLY to get the ring alone (no FFmpeg, no
// PipeWire): the unit tests do. OM_VD_HAVE_PIPEWIRE (set by the Makefile
// when the libpipewire-0.3 headers exist; headers only, nothing is linked)
// enables the PipeWire output; without it every unmuted clip reports that
// PipeWire is unavailable.

#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define OM_VD_AUDIO_RATE 48000
#define OM_VD_AUDIO_CHANNELS 2
#define OM_VD_AUDIO_FRAME_BYTES ((uint32_t)(sizeof(float) * OM_VD_AUDIO_CHANNELS))
// 256 KiB: 32768 stereo float frames, 0.68 s at 48 kHz.
#define OM_VD_AUDIO_RING_BYTES (256u * 1024u)
#define OM_VD_AUDIO_RING_MIN_BYTES (64u * 1024u)
#define OM_VD_AUDIO_TARGET_S 0.25   // how far ahead of the ear the ring is kept
#define OM_VD_AUDIO_TOLERANCE_S 0.045
#define OM_VD_AUDIO_LATENCY_S 0.03  // the graph's own latency when PipeWire does not say

// OMARCHY_AMBIENT_SETTING_AUDIO as the sources write it: on, true or 1.
static inline bool om_vd_audio_setting_on(const char* v) {
    return v && (!strcasecmp(v, "on") || !strcasecmp(v, "true") || !strcmp(v, "1"));
}

// Where the producer should put the next stage frame relative to the ring:
// < 0 drop that many frames (late), > 0 that many frames of silence first
// (early), 0 push now. ahead_s: how long until the ring's next frame is
// heard; due_s: how long until the stage frame should be heard.
static inline long om_vd_audio_sync_frames(double ahead_s, double due_s, double tolerance_s) {
    double d = due_s - ahead_s;
    if (d < -tolerance_s) return -(long)ceil(-d * OM_VD_AUDIO_RATE);
    if (d > tolerance_s) return (long)floor(d * OM_VD_AUDIO_RATE);
    return 0;
}

// ------------------------------------------------------------------ SPSC ring

// Positions are free-running frame counters (wrapping uint32): occupancy is
// head - tail. The producer owns head, the consumer owns tail. A flush is a
// request the consumer applies at its next pop (it moves tail up to the head
// the producer saw when it asked), so neither side ever writes the other's
// counter; until then the producer treats the flushed frames as gone
// (om_vd_aring_pending) but does not overwrite them (om_vd_aring_space).
typedef struct {
    float* data;                 // cap * OM_VD_AUDIO_CHANNELS samples
    uint32_t cap;                // frames, a power of two
    _Atomic uint32_t head;       // next frame the producer writes
    _Atomic uint32_t tail;       // next frame the consumer reads
    _Atomic uint64_t flush;          // generation << 32 | head at the request
    _Atomic uint32_t flush_applied;  // the last generation the consumer applied
    uint32_t flush_gen;              // the producer's last requested generation
    _Atomic uint64_t underruns;  // frames of silence the consumer filled in
} OmVdAudioRing;

static inline uint32_t om_vd_aring_pow2_frames(size_t bytes) {
    if (bytes < OM_VD_AUDIO_RING_MIN_BYTES) bytes = OM_VD_AUDIO_RING_MIN_BYTES;
    uint32_t want = (uint32_t)(bytes / OM_VD_AUDIO_FRAME_BYTES), cap = 1;
    while (cap < want && cap < (1u << 30)) cap <<= 1;
    return cap;
}

static inline bool om_vd_aring_init(OmVdAudioRing* r, size_t bytes) {
    memset(r, 0, sizeof(*r));
    uint32_t cap = om_vd_aring_pow2_frames(bytes);
    r->data = calloc((size_t)cap * OM_VD_AUDIO_CHANNELS, sizeof(float));
    if (!r->data) return false;
    r->cap = cap;
    return true;
}

static inline void om_vd_aring_free(OmVdAudioRing* r) {
    free(r->data);
    memset(r, 0, sizeof(*r));
}

// Producer: frames queued that will still be heard (a pending flush counts
// as done). Only a flush the consumer has not applied yet is looked at, so
// a position from hours ago never compares against today's tail.
static inline uint32_t om_vd_aring_pending(const OmVdAudioRing* r) {
    uint32_t head = atomic_load_explicit(&r->head, memory_order_relaxed);
    uint32_t applied = atomic_load_explicit(&r->flush_applied, memory_order_acquire);
    uint32_t tail = atomic_load_explicit(&r->tail, memory_order_acquire);
    if (r->flush_gen != applied) {
        uint32_t pos = (uint32_t)atomic_load_explicit(&r->flush, memory_order_relaxed);
        if ((int32_t)(pos - tail) > 0) tail = pos;  // both within one ring of head
    }
    return head - tail;
}

// Producer: frames that can be written now without touching unread ones.
static inline uint32_t om_vd_aring_space(const OmVdAudioRing* r) {
    if (!r->cap) return 0;
    uint32_t head = atomic_load_explicit(&r->head, memory_order_relaxed);
    uint32_t tail = atomic_load_explicit(&r->tail, memory_order_acquire);
    return r->cap - (head - tail);
}

// Producer: copies up to n interleaved frames in (NULL: silence). Returns how many.
static inline uint32_t om_vd_aring_push(OmVdAudioRing* r, const float* src, uint32_t n) {
    uint32_t space = om_vd_aring_space(r);
    if (n > space) n = space;
    if (!n) return 0;
    uint32_t head = atomic_load_explicit(&r->head, memory_order_relaxed);
    uint32_t at = head & (r->cap - 1);
    uint32_t first = r->cap - at < n ? r->cap - at : n;
    float* dst = r->data + (size_t)at * OM_VD_AUDIO_CHANNELS;
    if (src) memcpy(dst, src, (size_t)first * OM_VD_AUDIO_FRAME_BYTES);
    else memset(dst, 0, (size_t)first * OM_VD_AUDIO_FRAME_BYTES);
    if (n > first) {
        if (src) memcpy(r->data, src + (size_t)first * OM_VD_AUDIO_CHANNELS, (size_t)(n - first) * OM_VD_AUDIO_FRAME_BYTES);
        else memset(r->data, 0, (size_t)(n - first) * OM_VD_AUDIO_FRAME_BYTES);
    }
    atomic_store_explicit(&r->head, head + n, memory_order_release);
    return n;
}

// Producer: everything written so far is dropped (applied by the next pop).
static inline void om_vd_aring_flush(OmVdAudioRing* r) {
    uint32_t head = atomic_load_explicit(&r->head, memory_order_relaxed);
    if (++r->flush_gen == 0) r->flush_gen = 1;  // generation 0 means "never asked"
    atomic_store_explicit(&r->flush, ((uint64_t)r->flush_gen << 32) | head, memory_order_release);
}

// Consumer (PipeWire's realtime thread): up to n frames out, after applying
// a flush the producer asked for. Never blocks, never allocates.
static inline uint32_t om_vd_aring_pop(OmVdAudioRing* r, float* dst, uint32_t n) {
    if (!r->cap) return 0;
    uint32_t tail = atomic_load_explicit(&r->tail, memory_order_relaxed);
    uint64_t fl = atomic_load_explicit(&r->flush, memory_order_acquire);
    uint32_t gen = (uint32_t)(fl >> 32), pos = (uint32_t)fl;
    uint32_t applied = atomic_load_explicit(&r->flush_applied, memory_order_relaxed);
    bool apply = gen != applied;
    if (apply && (int32_t)(pos - tail) > 0) tail = pos;
    uint32_t head = atomic_load_explicit(&r->head, memory_order_acquire);
    uint32_t avail = head - tail;
    if (n > avail) n = avail;
    if (n) {
        uint32_t at = tail & (r->cap - 1);
        uint32_t first = r->cap - at < n ? r->cap - at : n;
        memcpy(dst, r->data + (size_t)at * OM_VD_AUDIO_CHANNELS, (size_t)first * OM_VD_AUDIO_FRAME_BYTES);
        if (n > first)
            memcpy(dst + (size_t)first * OM_VD_AUDIO_CHANNELS, r->data, (size_t)(n - first) * OM_VD_AUDIO_FRAME_BYTES);
    }
    atomic_store_explicit(&r->tail, tail + n, memory_order_release);
    if (apply) atomic_store_explicit(&r->flush_applied, gen, memory_order_release);  // after the tail it moved
    return n;
}

#ifndef OM_VD_AUDIO_RING_ONLY

#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <time.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>

#ifdef OM_VD_HAVE_PIPEWIRE
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#endif


enum { OM_VD_AUDIO_OFF = 0, OM_VD_AUDIO_MUTED = 1, OM_VD_AUDIO_PIPEWIRE = 2 };
// Why om_vd_audio_start failed: the codec (libmpv may play it), the output
// (PipeWire: later clips need not ask again), or this file's stream.
enum { OM_VD_AUDIO_ERR_NONE = 0, OM_VD_AUDIO_ERR_CODEC = 1, OM_VD_AUDIO_ERR_OUTPUT = 2, OM_VD_AUDIO_ERR_STREAM = 3 };

typedef struct OmVdAudio OmVdAudio;

#ifdef OM_VD_HAVE_PIPEWIRE
// libpipewire's entry points, resolved with dlsym: their types come from the
// headers, no symbol of the library is ever referenced at link time.
typedef struct {
    void* lib;
    __typeof__(pw_init)* init;
    __typeof__(pw_thread_loop_new)* thread_loop_new;
    __typeof__(pw_thread_loop_get_loop)* thread_loop_get_loop;
    __typeof__(pw_thread_loop_start)* thread_loop_start;
    __typeof__(pw_thread_loop_stop)* thread_loop_stop;
    __typeof__(pw_thread_loop_destroy)* thread_loop_destroy;
    __typeof__(pw_thread_loop_lock)* thread_loop_lock;
    __typeof__(pw_thread_loop_unlock)* thread_loop_unlock;
    __typeof__(pw_thread_loop_signal)* thread_loop_signal;
    __typeof__(pw_thread_loop_timed_wait)* thread_loop_timed_wait;
    __typeof__(pw_properties_new)* properties_new;
    __typeof__(pw_stream_new_simple)* stream_new_simple;
    __typeof__(pw_stream_connect)* stream_connect;
    __typeof__(pw_stream_destroy)* stream_destroy;
    __typeof__(pw_stream_dequeue_buffer)* stream_dequeue_buffer;
    __typeof__(pw_stream_queue_buffer)* stream_queue_buffer;
    __typeof__(pw_stream_set_active)* stream_set_active;
    __typeof__(pw_stream_flush)* stream_flush;            // optional
    __typeof__(pw_stream_get_time_n)* stream_get_time_n;  // optional
} OmVdPwApi;
#endif

struct OmVdAudio {
    // Decode (main thread only)
    AVFormatContext* fmt;
    AVCodecContext* dec;
    SwrContext* swr;
    AVPacket* pkt;
    AVFrame* frm;
    int as;
    AVRational tb;
    int in_rate, in_fmt;
    AVChannelLayout in_layout;
    bool eof;          // this pass's packets are all decoded: waits for the video's rewind
    float* stage;      // converted frames not in the ring yet
    int stage_cap, stage_n, stage_pos;
    double stage_raw;  // file time of stage[stage_pos]
    double next_raw;   // file time after the last converted frame
    char codec[32];
    // Output
    OmVdAudioRing ring;
    bool ring_ready;
    bool active;  // the stream is uncorked
    bool live;    // a connected stream exists
    int state;    // OM_VD_AUDIO_*
#ifdef OM_VD_HAVE_PIPEWIRE
    OmVdPwApi pw;
    struct pw_thread_loop* loop;
    struct pw_stream* stream;
    _Atomic int pw_state;  // enum pw_stream_state, set by the loop thread
    _Atomic bool pw_error;
#endif
    char err[160];
};

static inline const char* om_vd_audio_state_name(int s) {
    return s == OM_VD_AUDIO_PIPEWIRE ? "pipewire" : s == OM_VD_AUDIO_MUTED ? "muted" : "off";
}

// ------------------------------------------------------------------ Decode

static inline void om_vd_audio_decoder_close(OmVdAudio* a) {
    if (a->dec) avcodec_free_context(&a->dec);
    if (a->swr) swr_free(&a->swr);
    if (a->pkt) av_packet_free(&a->pkt);
    if (a->frm) av_frame_free(&a->frm);
    if (a->fmt) avformat_close_input(&a->fmt);
    av_channel_layout_uninit(&a->in_layout);
    free(a->stage);
    a->stage = NULL;
    a->stage_cap = a->stage_n = a->stage_pos = 0;
    a->as = -1;
    a->eof = false;
}

// Whether `path`'s best audio stream has a decoder in the FFmpeg this
// engine links. codec: its name ("" without an audio stream).
static inline bool om_vd_audio_codec_ok(AVFormatContext* fmt, char* codec, size_t codec_sz) {
    if (codec && codec_sz) codec[0] = '\0';
    int as = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (as < 0) return false;
    enum AVCodecID id = fmt->streams[as]->codecpar->codec_id;
    if (codec && codec_sz) snprintf(codec, codec_sz, "%s", avcodec_get_name(id));
    return avcodec_find_decoder(id) != NULL;
}

// Opens the audio of `path` (its own demuxer). seek_raw > 0: from there.
// Sets *codec_err when the stream exists but nothing here decodes it.
static inline bool om_vd_audio_decoder_open(OmVdAudio* a, const char* path, double seek_raw, bool* codec_err) {
    if (codec_err) *codec_err = false;
    om_vd_audio_decoder_close(a);
    AVDictionary* opts = NULL;
    av_dict_set(&opts, "protocol_whitelist", "file", 0);
    int rc = avformat_open_input(&a->fmt, path, NULL, &opts);
    av_dict_free(&opts);
    if (rc < 0) {
        snprintf(a->err, sizeof(a->err), "cannot open the audio of the clip");
        return false;
    }
    if (av_find_best_stream(a->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0) < 0 &&
        avformat_find_stream_info(a->fmt, NULL) < 0) {
        snprintf(a->err, sizeof(a->err), "cannot read the audio stream info");
        om_vd_audio_decoder_close(a);
        return false;
    }
    a->as = av_find_best_stream(a->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (a->as < 0) {
        snprintf(a->err, sizeof(a->err), "no audio stream");
        om_vd_audio_decoder_close(a);
        return false;
    }
    AVStream* st = a->fmt->streams[a->as];
    for (unsigned i = 0; i < a->fmt->nb_streams; i++)
        if ((int)i != a->as) a->fmt->streams[i]->discard = AVDISCARD_ALL;  // the video is read by the other demuxer
    snprintf(a->codec, sizeof(a->codec), "%s", avcodec_get_name(st->codecpar->codec_id));
    const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec) {
        if (codec_err) *codec_err = true;
        snprintf(a->err, sizeof(a->err), "no decoder for the %s audio here", a->codec);
        om_vd_audio_decoder_close(a);
        return false;
    }
    a->dec = avcodec_alloc_context3(codec);
    a->pkt = av_packet_alloc();
    a->frm = av_frame_alloc();
    if (!a->dec || !a->pkt || !a->frm || avcodec_parameters_to_context(a->dec, st->codecpar) < 0) {
        snprintf(a->err, sizeof(a->err), "out of memory");
        om_vd_audio_decoder_close(a);
        return false;
    }
    a->dec->pkt_timebase = st->time_base;
    a->dec->thread_count = 1;
    if (avcodec_open2(a->dec, codec, NULL) < 0) {
        if (codec_err) *codec_err = true;
        snprintf(a->err, sizeof(a->err), "cannot open the %s audio decoder", a->codec);
        om_vd_audio_decoder_close(a);
        return false;
    }
    a->tb = st->time_base;
    a->next_raw = st->start_time != AV_NOPTS_VALUE ? (double)st->start_time * av_q2d(st->time_base) : 0.0;
    if (seek_raw > 0) {
        int64_t ts = (int64_t)(seek_raw / av_q2d(a->tb));
        if (av_seek_frame(a->fmt, a->as, ts, AVSEEK_FLAG_BACKWARD) >= 0) a->next_raw = seek_raw;
    }
    a->stage_raw = a->next_raw;
    return true;
}

// Back to the first packet for the video's next pass.
static inline bool om_vd_audio_decoder_rewind(OmVdAudio* a) {
    if (!a->fmt || !a->dec) return false;
    AVStream* st = a->fmt->streams[a->as];
    int64_t start = st->start_time != AV_NOPTS_VALUE ? st->start_time : 0;
    if (av_seek_frame(a->fmt, a->as, start, AVSEEK_FLAG_BACKWARD) < 0 &&
        av_seek_frame(a->fmt, -1, 0, AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_BYTE) < 0)
        return false;
    avcodec_flush_buffers(a->dec);
    if (a->swr) swr_init(a->swr);  // drops the resampler's delay line
    a->next_raw = (double)start * av_q2d(st->time_base);
    a->stage_n = a->stage_pos = 0;
    a->stage_raw = a->next_raw;
    a->eof = false;
    return true;
}

static inline bool om_vd_audio_swr_for(OmVdAudio* a, const AVFrame* f) {
    if (a->swr && a->in_rate == f->sample_rate && a->in_fmt == f->format &&
        !av_channel_layout_compare(&a->in_layout, &f->ch_layout))
        return true;
    swr_free(&a->swr);
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    AVChannelLayout in = { 0 };
    if (f->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC || av_channel_layout_check(&f->ch_layout) != 1)
        av_channel_layout_default(&in, f->ch_layout.nb_channels > 0 ? f->ch_layout.nb_channels : 2);
    else if (av_channel_layout_copy(&in, &f->ch_layout) < 0)
        return false;
    int rc = swr_alloc_set_opts2(&a->swr, &stereo, AV_SAMPLE_FMT_FLT, OM_VD_AUDIO_RATE, &in,
                                 (enum AVSampleFormat)f->format, f->sample_rate, 0, NULL);
    if (rc < 0 || swr_init(a->swr) < 0) {
        av_channel_layout_uninit(&in);
        swr_free(&a->swr);
        return false;
    }
    av_channel_layout_uninit(&a->in_layout);
    a->in_layout = in;
    a->in_rate = f->sample_rate;
    a->in_fmt = f->format;
    return true;
}

// Converts one decoded frame onto the stage (after what is left there).
static inline bool om_vd_audio_stage_frame(OmVdAudio* a, AVFrame* f) {
    if (!om_vd_audio_swr_for(a, f)) return false;
    if (a->stage_pos > 0) {  // keep the unread rest at the front
        int left = a->stage_n - a->stage_pos;
        if (left > 0)
            memmove(a->stage, a->stage + (size_t)a->stage_pos * OM_VD_AUDIO_CHANNELS,
                    (size_t)left * OM_VD_AUDIO_FRAME_BYTES);
        a->stage_n = left > 0 ? left : 0;
        a->stage_pos = 0;
    }
    int out = swr_get_out_samples(a->swr, f->nb_samples);
    if (out <= 0) return true;
    if (a->stage_n + out > a->stage_cap) {
        int cap = a->stage_n + out + 1024;
        float* grown = realloc(a->stage, (size_t)cap * OM_VD_AUDIO_FRAME_BYTES);
        if (!grown) return false;
        a->stage = grown;
        a->stage_cap = cap;
    }
    uint8_t* dst = (uint8_t*)(a->stage + (size_t)a->stage_n * OM_VD_AUDIO_CHANNELS);
    int got = swr_convert(a->swr, &dst, out, (const uint8_t**)f->extended_data, f->nb_samples);
    if (got < 0) return false;
    int64_t ts = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
    double raw = ts != AV_NOPTS_VALUE ? (double)ts * av_q2d(a->tb) : a->next_raw;
    if (a->stage_n == 0) a->stage_raw = raw;
    a->stage_n += got;
    a->next_raw = raw + (double)f->nb_samples / (f->sample_rate > 0 ? f->sample_rate : OM_VD_AUDIO_RATE);
    return true;
}

// Decodes until something is on the stage, or the pass ends (a->eof).
// False on a hard error (the audio is given up, the video plays on).
static inline bool om_vd_audio_decode_more(OmVdAudio* a) {
    for (int guard = 0; guard < 256 && !a->eof && a->stage_n - a->stage_pos <= 0; guard++) {
        int r = avcodec_receive_frame(a->dec, a->frm);
        if (r == 0) {
            bool ok = om_vd_audio_stage_frame(a, a->frm);
            av_frame_unref(a->frm);
            if (!ok) return false;
            continue;
        }
        if (r == AVERROR_EOF) {
            a->eof = true;
            break;
        }
        if (r != AVERROR(EAGAIN)) return false;
        r = av_read_frame(a->fmt, a->pkt);
        if (r < 0) {
            avcodec_send_packet(a->dec, NULL);  // drain the decoder, then eof
            continue;
        }
        if (a->pkt->stream_index == a->as) {
            int sr = avcodec_send_packet(a->dec, a->pkt);
            if (sr < 0 && sr != AVERROR(EAGAIN) && sr != AVERROR_INVALIDDATA) {
                av_packet_unref(a->pkt);
                return false;
            }
        }
        av_packet_unref(a->pkt);
    }
    return true;
}

// ------------------------------------------------------------------ Sync

// Fills the ring up to OM_VD_AUDIO_TARGET_S ahead, in step with the video.
// now/clock_base: the engine's monotonic clock and presentation base;
// pass_offset/pass_first: the loop clock's mapping of this pass (timeline =
// offset + raw - first); latency_s: what the graph adds after the ring.
// Returns false when the audio failed for good.
static inline bool om_vd_audio_fill(OmVdAudio* a, double now, double clock_base, double pass_offset, double pass_first,
                                    double latency_s) {
    if (!a->dec || !a->ring_ready) return true;
    uint32_t target = (uint32_t)(OM_VD_AUDIO_TARGET_S * OM_VD_AUDIO_RATE);
    for (int guard = 0; guard < 512; guard++) {
        uint32_t pending = om_vd_aring_pending(&a->ring);
        if (pending >= target || om_vd_aring_space(&a->ring) == 0) break;
        if (a->stage_n - a->stage_pos <= 0) {
            if (!om_vd_audio_decode_more(a)) return false;
            if (a->stage_n - a->stage_pos <= 0) break;  // eof: waits for the video's rewind
        }
        double ahead = (double)pending / OM_VD_AUDIO_RATE + latency_s;
        double due = clock_base + pass_offset + (a->stage_raw - pass_first) - now;
        long sync = om_vd_audio_sync_frames(ahead, due, OM_VD_AUDIO_TOLERANCE_S);
        uint32_t room = target - pending;
        if (sync < 0) {
            long left = a->stage_n - a->stage_pos;
            long drop = -sync < left ? -sync : left;
            a->stage_pos += (int)drop;
            a->stage_raw += (double)drop / OM_VD_AUDIO_RATE;
            continue;
        }
        if (sync > 0) {
            uint32_t n = (uint32_t)sync < room ? (uint32_t)sync : room;
            if (!om_vd_aring_push(&a->ring, NULL, n)) break;
            continue;
        }
        uint32_t left = (uint32_t)(a->stage_n - a->stage_pos);
        uint32_t n = left < room ? left : room;
        n = om_vd_aring_push(&a->ring, a->stage + (size_t)a->stage_pos * OM_VD_AUDIO_CHANNELS, n);
        if (!n) break;
        a->stage_pos += (int)n;
        a->stage_raw += (double)n / OM_VD_AUDIO_RATE;
    }
    return true;
}

// ------------------------------------------------------------------ PipeWire

#ifdef OM_VD_HAVE_PIPEWIRE

static void om_vd_pw_process(void* data) {
    OmVdAudio* a = data;
    struct pw_buffer* b = a->pw.stream_dequeue_buffer(a->stream);
    if (!b) return;
    struct spa_buffer* buf = b->buffer;
    float* dst = buf->datas[0].data;
    if (!dst) {
        a->pw.stream_queue_buffer(a->stream, b);
        return;
    }
    uint32_t n = buf->datas[0].maxsize / OM_VD_AUDIO_FRAME_BYTES;
    if (b->requested && b->requested < n) n = (uint32_t)b->requested;
    uint32_t got = om_vd_aring_pop(&a->ring, dst, n);
    if (got < n) {
        memset(dst + (size_t)got * OM_VD_AUDIO_CHANNELS, 0, (size_t)(n - got) * OM_VD_AUDIO_FRAME_BYTES);
        atomic_fetch_add_explicit(&a->ring.underruns, n - got, memory_order_relaxed);
    }
    buf->datas[0].chunk->offset = 0;
    buf->datas[0].chunk->stride = (int32_t)OM_VD_AUDIO_FRAME_BYTES;
    buf->datas[0].chunk->size = n * OM_VD_AUDIO_FRAME_BYTES;
    a->pw.stream_queue_buffer(a->stream, b);
}

static void om_vd_pw_state_changed(void* data, enum pw_stream_state old, enum pw_stream_state state,
                                   const char* error) {
    OmVdAudio* a = data;
    atomic_store(&a->pw_state, (int)state);
    if (state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED) atomic_store(&a->pw_error, true);
    a->pw.thread_loop_signal(a->loop, false);
}

static const struct pw_stream_events om_vd_pw_events = {
    PW_VERSION_STREAM_EVENTS,
    .state_changed = om_vd_pw_state_changed,
    .process = om_vd_pw_process,
};

static inline bool om_vd_pw_load(OmVdAudio* a, const char* lib) {
    if (a->pw.lib) return true;
    void* h = dlopen(lib, RTLD_LAZY | RTLD_LOCAL);
    if (!h) {
        snprintf(a->err, sizeof(a->err), "%s cannot be loaded", lib);
        return false;
    }
#define OM_VD_PW_SYM(field, name, required)                                    \
    do {                                                                       \
        *(void**)(&a->pw.field) = dlsym(h, name);                              \
        if ((required) && !a->pw.field) {                                      \
            snprintf(a->err, sizeof(a->err), "%s lacks %s", lib, name);        \
            dlclose(h);                                                        \
            memset(&a->pw, 0, sizeof(a->pw));                                  \
            return false;                                                      \
        }                                                                      \
    } while (0)
    OM_VD_PW_SYM(init, "pw_init", true);
    OM_VD_PW_SYM(thread_loop_new, "pw_thread_loop_new", true);
    OM_VD_PW_SYM(thread_loop_get_loop, "pw_thread_loop_get_loop", true);
    OM_VD_PW_SYM(thread_loop_start, "pw_thread_loop_start", true);
    OM_VD_PW_SYM(thread_loop_stop, "pw_thread_loop_stop", true);
    OM_VD_PW_SYM(thread_loop_destroy, "pw_thread_loop_destroy", true);
    OM_VD_PW_SYM(thread_loop_lock, "pw_thread_loop_lock", true);
    OM_VD_PW_SYM(thread_loop_unlock, "pw_thread_loop_unlock", true);
    OM_VD_PW_SYM(thread_loop_signal, "pw_thread_loop_signal", true);
    OM_VD_PW_SYM(thread_loop_timed_wait, "pw_thread_loop_timed_wait", true);
    OM_VD_PW_SYM(properties_new, "pw_properties_new", true);
    OM_VD_PW_SYM(stream_new_simple, "pw_stream_new_simple", true);
    OM_VD_PW_SYM(stream_connect, "pw_stream_connect", true);
    OM_VD_PW_SYM(stream_destroy, "pw_stream_destroy", true);
    OM_VD_PW_SYM(stream_dequeue_buffer, "pw_stream_dequeue_buffer", true);
    OM_VD_PW_SYM(stream_queue_buffer, "pw_stream_queue_buffer", true);
    OM_VD_PW_SYM(stream_set_active, "pw_stream_set_active", true);
    OM_VD_PW_SYM(stream_flush, "pw_stream_flush", false);
    OM_VD_PW_SYM(stream_get_time_n, "pw_stream_get_time_n", false);
#undef OM_VD_PW_SYM
    a->pw.lib = h;
    a->pw.init(NULL, NULL);
    return true;
}

// Tears the stream and its thread down. libpipewire stays mapped (it is not
// safe to dlclose once initialised); nothing of it runs any more.
static inline void om_vd_pw_close(OmVdAudio* a) {
    if (a->loop) a->pw.thread_loop_stop(a->loop);
    if (a->stream) a->pw.stream_destroy(a->stream);
    if (a->loop) a->pw.thread_loop_destroy(a->loop);
    a->stream = NULL;
    a->loop = NULL;
    a->live = a->active = false;
}

static inline bool om_vd_pw_open(OmVdAudio* a, const char* lib) {
    if (a->live) return true;
    if (!om_vd_pw_load(a, lib)) return false;
    atomic_store(&a->pw_state, (int)PW_STREAM_STATE_UNCONNECTED);
    atomic_store(&a->pw_error, false);
    a->loop = a->pw.thread_loop_new("omarchy-ambient-audio", NULL);
    if (!a->loop) {
        snprintf(a->err, sizeof(a->err), "PipeWire thread loop failed");
        return false;
    }
    struct pw_properties* props = a->pw.properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Music",
        PW_KEY_APP_NAME, "omarchy-ambient", PW_KEY_NODE_NAME, "omarchy-ambient-vdirect",
        PW_KEY_NODE_LATENCY, "1024/48000", NULL);
    a->stream = a->pw.stream_new_simple(a->pw.thread_loop_get_loop(a->loop), "omarchy-ambient video", props,
                                        &om_vd_pw_events, a);
    if (!a->stream) {
        snprintf(a->err, sizeof(a->err), "PipeWire stream could not be created");
        om_vd_pw_close(a);
        return false;
    }
    uint8_t pod[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(pod, sizeof(pod));
    struct spa_audio_info_raw info;
    memset(&info, 0, sizeof(info));
    info.format = SPA_AUDIO_FORMAT_F32;
    info.rate = OM_VD_AUDIO_RATE;
    info.channels = OM_VD_AUDIO_CHANNELS;
    info.position[0] = SPA_AUDIO_CHANNEL_FL;
    info.position[1] = SPA_AUDIO_CHANNEL_FR;
    const struct spa_pod* params[1] = { spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info) };
    int rc = a->pw.stream_connect(a->stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                                  (enum pw_stream_flags)(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS |
                                                         PW_STREAM_FLAG_RT_PROCESS | PW_STREAM_FLAG_INACTIVE),
                                  params, 1);
    if (rc < 0) {
        snprintf(a->err, sizeof(a->err), "PipeWire is not running (connect: %s)", strerror(-rc));
        om_vd_pw_close(a);
        return false;
    }
    if (a->pw.thread_loop_start(a->loop) < 0) {
        snprintf(a->err, sizeof(a->err), "PipeWire thread did not start");
        om_vd_pw_close(a);
        return false;
    }
    // Connected (paused, as created inactive) in a few ms, or refused. A
    // session manager still starting (the stream stays connecting) is waited
    // for at most 1 s here, then left to link on its own.
    a->pw.thread_loop_lock(a->loop);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        int st = atomic_load(&a->pw_state);
        if (atomic_load(&a->pw_error) || st == PW_STREAM_STATE_PAUSED || st == PW_STREAM_STATE_STREAMING) break;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        if ((double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-9 >= 1.0) break;
        a->pw.thread_loop_timed_wait(a->loop, 1);
    }
    bool ok = !atomic_load(&a->pw_error);
    a->pw.thread_loop_unlock(a->loop);
    if (!ok) {
        snprintf(a->err, sizeof(a->err), "PipeWire refused the stream");
        om_vd_pw_close(a);
        return false;
    }
    a->live = true;
    a->active = false;
    return true;
}

static inline void om_vd_pw_set_active(OmVdAudio* a, bool on) {
    if (!a->live || a->active == on) return;
    a->pw.thread_loop_lock(a->loop);
    a->pw.stream_set_active(a->stream, on);
    if (!on && a->pw.stream_flush) a->pw.stream_flush(a->stream, false);  // what the graph queued goes too
    a->pw.thread_loop_unlock(a->loop);
    a->active = on;
}

static inline double om_vd_pw_latency(OmVdAudio* a) {
    if (!a->live || !a->pw.stream_get_time_n) return OM_VD_AUDIO_LATENCY_S;
    struct pw_time t;
    memset(&t, 0, sizeof(t));
    if (a->pw.stream_get_time_n(a->stream, &t, sizeof(t)) < 0 || !t.rate.denom || t.delay <= 0)
        return OM_VD_AUDIO_LATENCY_S;
    double lat = (double)t.delay * (double)t.rate.num / (double)t.rate.denom;
    return lat > 0 && lat < 0.5 ? lat : OM_VD_AUDIO_LATENCY_S;
}

#endif  // OM_VD_HAVE_PIPEWIRE

// ------------------------------------------------------------------ Engine-facing

// The library om_vd_audio_start dlopens (OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB overrides it).
static inline const char* om_vd_audio_lib(void) {
    const char* e = getenv("OMARCHY_AMBIENT_VDIRECT_PIPEWIRE_LIB");
    return e && *e ? e : "libpipewire-0.3.so.0";
}

// Opens the clip's audio and the output, corked. *err_kind says why not.
static inline bool om_vd_audio_start(OmVdAudio* a, const char* path, double seek_raw, int* err_kind) {
    if (err_kind) *err_kind = OM_VD_AUDIO_ERR_NONE;
    a->err[0] = '\0';
    bool codec_err = false;
    if (!om_vd_audio_decoder_open(a, path, seek_raw, &codec_err)) {
        if (err_kind) *err_kind = codec_err ? OM_VD_AUDIO_ERR_CODEC : OM_VD_AUDIO_ERR_STREAM;
        return false;
    }
    if (!a->ring_ready) {
        if (!om_vd_aring_init(&a->ring, OM_VD_AUDIO_RING_BYTES)) {
            snprintf(a->err, sizeof(a->err), "out of memory");
            om_vd_audio_decoder_close(a);
            if (err_kind) *err_kind = OM_VD_AUDIO_ERR_OUTPUT;
            return false;
        }
        a->ring_ready = true;
    }
#ifdef OM_VD_HAVE_PIPEWIRE
    if (!om_vd_pw_open(a, om_vd_audio_lib())) {
        om_vd_audio_decoder_close(a);
        if (err_kind) *err_kind = OM_VD_AUDIO_ERR_OUTPUT;
        return false;
    }
#else
    snprintf(a->err, sizeof(a->err), "built without the PipeWire headers");
    om_vd_audio_decoder_close(a);
    if (err_kind) *err_kind = OM_VD_AUDIO_ERR_OUTPUT;
    return false;
#endif
    a->state = OM_VD_AUDIO_PIPEWIRE;
    return true;
}

// Cork (false) or uncork (true). Corking flushes the ring: a resume starts
// from where the video is then, never with what was queued before.
static inline void om_vd_audio_set_active(OmVdAudio* a, bool on) {
    if (a->state != OM_VD_AUDIO_PIPEWIRE || a->active == on) return;
    if (!on && a->ring_ready) om_vd_aring_flush(&a->ring);
#ifdef OM_VD_HAVE_PIPEWIRE
    om_vd_pw_set_active(a, on);
#else
    a->active = on;
#endif
}

static inline double om_vd_audio_latency(OmVdAudio* a) {
#ifdef OM_VD_HAVE_PIPEWIRE
    return om_vd_pw_latency(a);
#else
    (void)a;
    return OM_VD_AUDIO_LATENCY_S;
#endif
}

// The audio is gone for good (decoder error, a new clip without sound):
// the stream is corked, the decoder closed; the output stays for a later clip.
static inline void om_vd_audio_stop(OmVdAudio* a, int state) {
    om_vd_audio_set_active(a, false);
    om_vd_audio_decoder_close(a);
    a->state = state;
}

// Everything, before an exec or an exit: the realtime thread stops first.
static inline void om_vd_audio_shutdown(OmVdAudio* a) {
#ifdef OM_VD_HAVE_PIPEWIRE
    if (a->live) om_vd_pw_close(a);
#endif
    om_vd_audio_decoder_close(a);
    if (a->ring_ready) om_vd_aring_free(&a->ring);
    a->ring_ready = false;
}

#endif  // OM_VD_AUDIO_RING_ONLY

#endif
