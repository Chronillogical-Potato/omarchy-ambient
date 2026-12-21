#include "jsgl.h"

#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>

#ifdef OM_VD_HAVE_PIPEWIRE
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#endif

/*
 * jsgl_audio.c — Lazy-dlopen PipeWire 5-Node Real-Time Web Audio Synth.
 *
 * - ZERO link dependency on libpipewire (lazy dlopen("libpipewire-0.3.so.0")
 *   only when JS creates an AudioContext and starts sound; 0 KiB / 0 threads
 *   on wallpapers!).
 * - Supports OscillatorNode (sine/triangle/PolyBLEP square/sawtooth),
 *   AudioBufferSourceNode + AudioBuffer, BiquadFilterNode (LP/HP/BP/Notch),
 *   GainNode (setValueAtTime, linearRampToValueAtTime, exponentialRampToValueAtTime),
 *   and stereo 48 kHz F32 AudioDestinationNode with soft-clipper.
 * - Fixed-size 128-node pool with automatic one-shot voice reaping and
 *   pure-CPU unit test.
 */

#define AUDIO_SR        48000
#define AUDIO_MAX_NODES 128
#define AUDIO_MAX_EVS   8

enum {
    ANODE_NONE = 0,
    ANODE_DEST = 1,
    ANODE_GAIN = 2,
    ANODE_OSC  = 3,
    ANODE_BUF  = 4,
    ANODE_BIQ  = 5,
};

enum {
    OSC_SINE = 0,
    OSC_TRI  = 1,
    OSC_SQR  = 2,
    OSC_SAW  = 3,
};

enum {
    BIQ_LP = 0,
    BIQ_HP = 1,
    BIQ_BP = 2,
    BIQ_NOTCH = 3,
};

enum {
    PEV_SET = 1,
    PEV_LIN = 2,
    PEV_EXP = 3,
};

typedef struct {
    int kind;
    uint64_t frame;
    float value;
} ParamEv;

typedef struct {
    float cur;
    ParamEv evs[AUDIO_MAX_EVS];
    int ev_count;
} AudioParamState;

typedef struct {
    float *samples;
    size_t length;
    int sample_rate;
    _Atomic int refcnt;
} JsglPcmBuf;

typedef struct {
    int kind;
    bool alive;
    int out_idx; /* Index of downstream node (0 == destination) */

    /* Oscillator */
    int osc_type;
    double phase;
    AudioParamState freq;
    bool started;
    bool stopped;
    uint64_t start_frame;
    uint64_t stop_frame;

    /* BufferSource */
    JsglPcmBuf *pcm;
    double buf_pos;
    bool loop;

    /* Gain */
    AudioParamState gain;

    /* Biquad (RBJ DF-II-T) */
    int biq_type;
    AudioParamState biq_freq;
    AudioParamState biq_q;
    float b0, b1, b2, a1, a2;
    float z1, z2;
    float last_f, last_q;
    int last_bt;

    /* Per-block accumulation buffer (512 max) */
    float mix[512];
} AudioNode;

typedef struct {
    pthread_mutex_t mtx;
    AudioNode nodes[AUDIO_MAX_NODES];
    _Atomic uint64_t rendered_frames;
    bool running;
    bool allow_audio;
    bool pw_tried;
    bool pw_ok;
    JsglPcmBuf *retire[64];
    int retire_cnt;
#ifdef OM_VD_HAVE_PIPEWIRE
    void *pw_lib;
    void (*pw_init)(int *, char ***);
    struct pw_thread_loop *(*pw_thread_loop_new)(const char *, const struct spa_dict *);
    struct pw_loop *(*pw_thread_loop_get_loop)(struct pw_thread_loop *);
    int (*pw_thread_loop_start)(struct pw_thread_loop *);
    void (*pw_thread_loop_stop)(struct pw_thread_loop *);
    void (*pw_thread_loop_destroy)(struct pw_thread_loop *);
    struct pw_properties *(*pw_properties_new)(const char *, ...);
    struct pw_stream *(*pw_stream_new_simple)(struct pw_loop *, const char *, struct pw_properties *,
                                              const struct pw_stream_events *, void *);
    int (*pw_stream_connect)(struct pw_stream *, enum pw_direction, uint32_t, enum pw_stream_flags,
                             const struct spa_pod **, uint32_t);
    void (*pw_stream_destroy)(struct pw_stream *);
    struct pw_buffer *(*pw_stream_dequeue_buffer)(struct pw_stream *);
    int (*pw_stream_queue_buffer)(struct pw_stream *, struct pw_buffer *);
    struct pw_thread_loop *loop;
    struct pw_stream *stream;
#endif
} JsglAudioEngine;

static JsglAudioEngine g_audio;
static bool g_audio_inited = false;

static void pcm_unref(JsglPcmBuf *b) {
    if (b && atomic_fetch_sub(&b->refcnt, 1) == 1) {
        free(b->samples);
        free(b);
    }
}

/* ---- Param evaluation ---- */

static void param_init(AudioParamState *p, float v) {
    p->cur = v;
    p->ev_count = 0;
}

static void param_add(AudioParamState *p, int kind, uint64_t frame, float val) {
    if (p->ev_count >= AUDIO_MAX_EVS) {
        memmove(&p->evs[0], &p->evs[1], (AUDIO_MAX_EVS - 1) * sizeof(ParamEv));
        p->ev_count = AUDIO_MAX_EVS - 1;
    }
    p->evs[p->ev_count++] = (ParamEv){ kind, frame, val };
}

static float param_eval(AudioParamState *p, uint64_t frame) {
    if (p->ev_count == 0) return p->cur;
    float v = p->cur;
    uint64_t prev_f = 0;
    float prev_v = v;
    for (int i = 0; i < p->ev_count; i++) {
        ParamEv *ev = &p->evs[i];
        if (frame >= ev->frame) {
            v = ev->value;
            prev_f = ev->frame;
            prev_v = v;
        } else {
            if (ev->kind == PEV_LIN && ev->frame > prev_f) {
                float t = (float)(frame - prev_f) / (float)(ev->frame - prev_f);
                v = prev_v + (ev->value - prev_v) * t;
            } else if (ev->kind == PEV_EXP && ev->frame > prev_f && prev_v > 1e-6f && ev->value > 1e-6f) {
                float t = (float)(frame - prev_f) / (float)(ev->frame - prev_f);
                v = prev_v * powf(ev->value / prev_v, t);
            }
            break;
        }
    }
    return v;
}

/* ---- PolyBLEP + RBJ Biquad + Soft-Clipper ---- */

static inline float polyblep(double t, double dt) {
    if (t < dt) {
        double x = t / dt;
        return (float)(x + x - x * x - 1.0);
    } else if (t > 1.0 - dt) {
        double x = (t - 1.0) / dt;
        return (float)(x * x + x + x + 1.0);
    }
    return 0.0f;
}

static void biquad_update(AudioNode *n, float freq, float q) {
    if (freq < 20.0f) freq = 20.0f;
    if (freq > AUDIO_SR * 0.45f) freq = AUDIO_SR * 0.45f;
    if (q < 0.05f) q = 0.05f;
    if (fabsf(freq - n->last_f) < 0.5f && fabsf(q - n->last_q) < 0.01f && n->biq_type == n->last_bt) return;
    n->last_f = freq; n->last_q = q; n->last_bt = n->biq_type;

    float w0 = 2.0f * (float)M_PI * freq / (float)AUDIO_SR;
    float cw = cosf(w0), sw = sinf(w0);
    float alpha = sw / (2.0f * q);
    float b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
    switch (n->biq_type) {
        case BIQ_HP:
            b0 = (1.0f + cw) * 0.5f; b1 = -(1.0f + cw); b2 = (1.0f + cw) * 0.5f;
            a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
            break;
        case BIQ_BP:
            b0 = alpha; b1 = 0.0f; b2 = -alpha;
            a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
            break;
        case BIQ_NOTCH:
            b0 = 1.0f; b1 = -2.0f * cw; b2 = 1.0f;
            a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
            break;
        case BIQ_LP:
        default:
            b0 = (1.0f - cw) * 0.5f; b1 = 1.0f - cw; b2 = (1.0f - cw) * 0.5f;
            a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha;
            break;
    }
    n->b0 = b0 / a0; n->b1 = b1 / a0; n->b2 = b2 / a0;
    n->a1 = a1 / a0; n->a2 = a2 / a0;
}

static inline float soft_clip(float x) {
    if (!isfinite(x)) return 0.0f;
    if (x < -3.0f) return -1.0f;
    if (x >  3.0f) return  1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

static void pcm_retire_locked(JsglPcmBuf *b) {
    if (!b) return;
    if (g_audio.retire_cnt < 64) {
        g_audio.retire[g_audio.retire_cnt++] = b;
    } else {
        /* Fallback only if main thread never drained 64 retired buffers */
        pcm_unref(b);
    }
}

static void pcm_drain_retired_main(void) {
    JsglPcmBuf *local[64];
    int cnt = 0;
    pthread_mutex_lock(&g_audio.mtx);
    cnt = g_audio.retire_cnt;
    for (int i = 0; i < cnt; i++) local[i] = g_audio.retire[i];
    g_audio.retire_cnt = 0;
    pthread_mutex_unlock(&g_audio.mtx);
    for (int i = 0; i < cnt; i++) pcm_unref(local[i]);
}

/* Render `nframes` (<= 512) mono -> interleaved stereo float32 */
static void audio_render_block(float *stereo_out, uint32_t nframes, bool rt_trylock) {
    if (nframes > 512) nframes = 512;
    uint64_t f0 = atomic_load_explicit(&g_audio.rendered_frames, memory_order_relaxed);

    if (rt_trylock) {
        if (pthread_mutex_trylock(&g_audio.mtx) != 0) {
            memset(stereo_out, 0, (size_t)nframes * 2 * sizeof(float));
            atomic_fetch_add_explicit(&g_audio.rendered_frames, nframes, memory_order_relaxed);
            return;
        }
    } else {
        pthread_mutex_lock(&g_audio.mtx);
    }
    for (int i = 0; i < AUDIO_MAX_NODES; i++) {
        if (g_audio.nodes[i].alive) memset(g_audio.nodes[i].mix, 0, nframes * sizeof(float));
    }

    /* Pass 1: Source nodes (Oscillator & BufferSource) */
    for (int i = 1; i < AUDIO_MAX_NODES; i++) {
        AudioNode *n = &g_audio.nodes[i];
        if (!n->alive || !n->started) continue;
        if (n->kind == ANODE_OSC) {
            if (n->stopped && f0 >= n->stop_frame) {
                n->alive = false;
                continue;
            }
            int dst = n->out_idx;
            if (dst < 0 || dst >= AUDIO_MAX_NODES || !g_audio.nodes[dst].alive) continue;
            float *out = g_audio.nodes[dst].mix;
            for (uint32_t s = 0; s < nframes; s++) {
                uint64_t f = f0 + s;
                if (f < n->start_frame) continue;
                if (n->stopped && f >= n->stop_frame) { n->alive = false; break; }
                float freq = param_eval(&n->freq, f);
                if (!isfinite(freq) || freq < 1.0f) freq = 1.0f;
                if (freq > (float)AUDIO_SR * 0.48f) freq = (float)AUDIO_SR * 0.48f;
                double dt = (double)freq / (double)AUDIO_SR;
                double ph = n->phase;
                if (!isfinite(ph) || ph < 0.0 || ph >= 1.0) ph = 0.0;
                float y = 0.0f;
                switch (n->osc_type) {
                    case OSC_SINE: y = sinf((float)(ph * 2.0 * M_PI)); break;
                    case OSC_TRI:  y = (float)(4.0 * fabs(ph - 0.5) - 1.0); break;
                    case OSC_SQR:
                        y = (ph < 0.5 ? 1.0f : -1.0f) + polyblep(ph, dt) - polyblep(fmod(ph + 0.5, 1.0), dt);
                        break;
                    case OSC_SAW:
                        y = (float)(2.0 * ph - 1.0) - polyblep(ph, dt);
                        break;
                }
                ph += dt;
                if (ph >= 1.0) ph -= floor(ph);
                n->phase = ph;
                out[s] += y;
            }
        } else if (n->kind == ANODE_BUF) {
            if (!n->pcm || (n->stopped && f0 >= n->stop_frame)) {
                pcm_retire_locked(n->pcm); n->pcm = NULL; n->alive = false;
                continue;
            }
            int dst = n->out_idx;
            if (dst < 0 || dst >= AUDIO_MAX_NODES || !g_audio.nodes[dst].alive) continue;
            float *out = g_audio.nodes[dst].mix;
            double ratio = (double)n->pcm->sample_rate / (double)AUDIO_SR;
            for (uint32_t s = 0; s < nframes; s++) {
                uint64_t f = f0 + s;
                if (f < n->start_frame) continue;
                if (n->stopped && f >= n->stop_frame) { pcm_retire_locked(n->pcm); n->pcm = NULL; n->alive = false; break; }
                size_t idx = (size_t)n->buf_pos;
                if (idx >= n->pcm->length) {
                    if (n->loop && n->pcm->length > 0) {
                        n->buf_pos = fmod(n->buf_pos, (double)n->pcm->length);
                        idx = (size_t)n->buf_pos;
                    } else {
                        pcm_retire_locked(n->pcm); n->pcm = NULL; n->alive = false;
                        break;
                    }
                }
                float sv = n->pcm->samples[idx];
                if (isfinite(sv)) out[s] += sv;
                n->buf_pos += ratio;
            }
        }
    }

    /* Pass 2: Biquad filters -> downstream (with NaN/Inf & denormal guard) */
    for (int i = 1; i < AUDIO_MAX_NODES; i++) {
        AudioNode *n = &g_audio.nodes[i];
        if (!n->alive || n->kind != ANODE_BIQ) continue;
        int dst = n->out_idx;
        if (dst < 0 || dst >= AUDIO_MAX_NODES || !g_audio.nodes[dst].alive) continue;
        float *out = g_audio.nodes[dst].mix;
        biquad_update(n, param_eval(&n->biq_freq, f0), param_eval(&n->biq_q, f0));
        if (!isfinite(n->z1) || !isfinite(n->z2)) { n->z1 = 0.0f; n->z2 = 0.0f; }
        for (uint32_t s = 0; s < nframes; s++) {
            float x = isfinite(n->mix[s]) ? n->mix[s] : 0.0f;
            float y = n->b0 * x + n->z1;
            n->z1 = n->b1 * x - n->a1 * y + n->z2;
            n->z2 = n->b2 * x - n->a2 * y;
            if (fabsf(n->z1) < 1e-20f) n->z1 = 0.0f;
            if (fabsf(n->z2) < 1e-20f) n->z2 = 0.0f;
            if (!isfinite(y)) { y = 0.0f; n->z1 = 0.0f; n->z2 = 0.0f; }
            out[s] += y;
        }
    }

    /* Pass 3: Gain nodes -> downstream (2 passes handle Gain -> MasterGain -> Dest) */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 1; i < AUDIO_MAX_NODES; i++) {
            AudioNode *n = &g_audio.nodes[i];
            if (!n->alive || n->kind != ANODE_GAIN) continue;
            bool to_dest = (n->out_idx == 0);
            if ((pass == 0 && to_dest) || (pass == 1 && !to_dest)) continue;
            int dst = n->out_idx;
            if (dst < 0 || dst >= AUDIO_MAX_NODES || !g_audio.nodes[dst].alive) continue;
            float *out = g_audio.nodes[dst].mix;
            for (uint32_t s = 0; s < nframes; s++) {
                float gv = param_eval(&n->gain, f0 + s);
                if (!isfinite(gv)) gv = 0.0f;
                if (gv > 16.0f) gv = 16.0f;
                if (gv < -16.0f) gv = -16.0f;
                out[s] += n->mix[s] * gv;
            }
        }
    }

    /* Write soft-clipped stereo output from destination node 0 */
    float *dest = g_audio.nodes[0].mix;
    for (uint32_t s = 0; s < nframes; s++) {
        float y = soft_clip(dest[s]);
        stereo_out[s * 2 + 0] = y;
        stereo_out[s * 2 + 1] = y;
    }

    /* Reap orphaned one-shot Gain/Biquad nodes when pool gets busy */
    int live_cnt = 0;
    for (int i = 1; i < AUDIO_MAX_NODES; i++) if (g_audio.nodes[i].alive) live_cnt++;
    if (live_cnt > AUDIO_MAX_NODES * 3 / 4) {
        bool has_in[AUDIO_MAX_NODES] = {0};
        for (int i = 1; i < AUDIO_MAX_NODES; i++) {
            if (g_audio.nodes[i].alive && g_audio.nodes[i].out_idx > 0 && g_audio.nodes[i].out_idx < AUDIO_MAX_NODES)
                has_in[g_audio.nodes[i].out_idx] = true;
        }
        for (int i = 1; i < AUDIO_MAX_NODES; i++) {
            if (g_audio.nodes[i].alive && (g_audio.nodes[i].kind == ANODE_GAIN || g_audio.nodes[i].kind == ANODE_BIQ) && !has_in[i]) {
                g_audio.nodes[i].alive = false;
            }
        }
    }

    pthread_mutex_unlock(&g_audio.mtx);
    atomic_fetch_add_explicit(&g_audio.rendered_frames, nframes, memory_order_relaxed);
}

/* ---- Lazy PipeWire Stream Backend (Zero Link Dependency) ---- */

#ifdef OM_VD_HAVE_PIPEWIRE
static void jsgl_pw_process(void *data) {
    (void)data;
    struct pw_buffer *b = g_audio.pw_stream_dequeue_buffer(g_audio.stream);
    if (!b) return;
    struct spa_buffer *sb = b->buffer;
    float *dst = sb->datas[0].data;
    if (!dst) { g_audio.pw_stream_queue_buffer(g_audio.stream, b); return; }
    uint32_t max_frames = sb->datas[0].maxsize / (2 * sizeof(float));
    uint32_t n = (b->requested && b->requested < max_frames) ? (uint32_t)b->requested : max_frames;
    /* Slice arbitrarily large PipeWire graph quantums (e.g. 1024/2048 on Asahi DSP) in <=512 blocks */
    uint32_t done = 0;
    while (done < n) {
        uint32_t chunk = (n - done) > 512 ? 512 : (n - done);
        audio_render_block(dst + (size_t)done * 2, chunk, true);
        done += chunk;
    }
    sb->datas[0].chunk->offset = 0;
    sb->datas[0].chunk->stride = (int32_t)(2 * sizeof(float));
    sb->datas[0].chunk->size = n * 2 * sizeof(float);
    g_audio.pw_stream_queue_buffer(g_audio.stream, b);
}

static const struct pw_stream_events g_pw_events = {
    PW_VERSION_STREAM_EVENTS,
    .process = jsgl_pw_process,
};
#endif

static void audio_ensure_started(void) {
    if (!g_audio.allow_audio || g_audio.pw_tried) return;
    g_audio.pw_tried = true;
#ifdef OM_VD_HAVE_PIPEWIRE
    void *h = dlopen("libpipewire-0.3.so.0", RTLD_LAZY | RTLD_LOCAL);
    if (!h) return;
#define LOAD_PW(sym) do { *(void **)(&g_audio.sym) = dlsym(h, #sym); if (!g_audio.sym) { dlclose(h); return; } } while (0)
    LOAD_PW(pw_init);
    LOAD_PW(pw_thread_loop_new);
    LOAD_PW(pw_thread_loop_get_loop);
    LOAD_PW(pw_thread_loop_start);
    LOAD_PW(pw_thread_loop_stop);
    LOAD_PW(pw_thread_loop_destroy);
    LOAD_PW(pw_properties_new);
    LOAD_PW(pw_stream_new_simple);
    LOAD_PW(pw_stream_connect);
    LOAD_PW(pw_stream_destroy);
    LOAD_PW(pw_stream_dequeue_buffer);
    LOAD_PW(pw_stream_queue_buffer);
#undef LOAD_PW
    g_audio.pw_lib = h;
    g_audio.pw_init(NULL, NULL);
    g_audio.loop = g_audio.pw_thread_loop_new("jsgl-audio", NULL);
    if (!g_audio.loop) return;
    struct pw_properties *props = g_audio.pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio",
        PW_KEY_MEDIA_CATEGORY, "Playback",
        PW_KEY_MEDIA_ROLE, "Game",
        PW_KEY_APP_NAME, "omarchy-ambient-jsgl",
        PW_KEY_NODE_LATENCY, "512/48000",
        NULL);
    g_audio.stream = g_audio.pw_stream_new_simple(
        g_audio.pw_thread_loop_get_loop(g_audio.loop),
        "omarchy-ambient-jsgl", props, &g_pw_events, NULL);
    if (!g_audio.stream) return;

    uint8_t pod_buf[512];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(pod_buf, sizeof(pod_buf));
    struct spa_audio_info_raw info = {
        .format = SPA_AUDIO_FORMAT_F32,
        .rate = AUDIO_SR,
        .channels = 2,
        .position = { SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR },
    };
    const struct spa_pod *params[1];
    params[0] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info);
    if (g_audio.pw_stream_connect(g_audio.stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                                  PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS,
                                  params, 1) == 0 &&
        g_audio.pw_thread_loop_start(g_audio.loop) == 0) {
        g_audio.pw_ok = true;
        g_audio.running = true;
    }
#endif
}

/* ---- Native JS Bindings for AudioContext & 5 Nodes ---- */

static int alloc_node(int kind) {
    pcm_drain_retired_main();
    pthread_mutex_lock(&g_audio.mtx);
    int idx = -1;
    for (int i = 1; i < AUDIO_MAX_NODES; i++) {
        if (!g_audio.nodes[i].alive) {
            memset(&g_audio.nodes[i], 0, sizeof(AudioNode));
            g_audio.nodes[i].kind = kind;
            g_audio.nodes[i].alive = true;
            g_audio.nodes[i].out_idx = -1;
            param_init(&g_audio.nodes[i].gain, 1.0f);
            param_init(&g_audio.nodes[i].freq, 440.0f);
            param_init(&g_audio.nodes[i].biq_freq, 1000.0f);
            param_init(&g_audio.nodes[i].biq_q, 1.0f);
            idx = i;
            break;
        }
    }
    pthread_mutex_unlock(&g_audio.mtx);
    return idx;
}

static JSValueRef na_current_time(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    uint64_t f = atomic_load_explicit(&g_audio.rendered_frames, memory_order_relaxed);
    return JSValueMakeNumber(ctx, (double)f / (double)AUDIO_SR);
}

static JSValueRef na_resume(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    audio_ensure_started();
    return JSValueMakeUndefined(ctx);
}

static JSValueRef na_create_node(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    int kind = ac >= 1 ? jsgl_to_i32(ctx, av[0]) : ANODE_GAIN;
    return JSValueMakeNumber(ctx, (double)alloc_node(kind));
}

static JSValueRef na_connect(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeUndefined(ctx);
    int src = jsgl_to_i32(ctx, av[0]);
    int dst = jsgl_to_i32(ctx, av[1]);
    if (src > 0 && src < AUDIO_MAX_NODES && dst >= -1 && dst < AUDIO_MAX_NODES) {
        pthread_mutex_lock(&g_audio.mtx);
        if (g_audio.nodes[src].alive) g_audio.nodes[src].out_idx = dst;
        pthread_mutex_unlock(&g_audio.mtx);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef na_set_type(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeUndefined(ctx);
    int id = jsgl_to_i32(ctx, av[0]);
    char *t = jsgl_val_to_cstr(ctx, av[1]);
    if (id > 0 && id < AUDIO_MAX_NODES) {
        pthread_mutex_lock(&g_audio.mtx);
        AudioNode *n = &g_audio.nodes[id];
        if (n->kind == ANODE_OSC) {
            if (strcmp(t, "triangle") == 0) n->osc_type = OSC_TRI;
            else if (strcmp(t, "square") == 0) n->osc_type = OSC_SQR;
            else if (strcmp(t, "sawtooth") == 0) n->osc_type = OSC_SAW;
            else n->osc_type = OSC_SINE;
        } else if (n->kind == ANODE_BIQ) {
            if (strcmp(t, "highpass") == 0) n->biq_type = BIQ_HP;
            else if (strcmp(t, "bandpass") == 0) n->biq_type = BIQ_BP;
            else if (strcmp(t, "notch") == 0) n->biq_type = BIQ_NOTCH;
            else n->biq_type = BIQ_LP;
        }
        pthread_mutex_unlock(&g_audio.mtx);
    }
    free(t);
    return JSValueMakeUndefined(ctx);
}

static AudioParamState *find_param(AudioNode *n, int pkind) {
    if (n->kind == ANODE_GAIN) return &n->gain;
    if (n->kind == ANODE_OSC) return &n->freq;
    if (n->kind == ANODE_BIQ) return (pkind == 1) ? &n->biq_q : &n->biq_freq;
    return NULL;
}

static JSValueRef na_param(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 5) return JSValueMakeUndefined(ctx);
    int id = jsgl_to_i32(ctx, av[0]);
    int pkind = jsgl_to_i32(ctx, av[1]);
    int op = jsgl_to_i32(ctx, av[2]); /* 0=immediate, 1=setAt, 2=linRamp, 3=expRamp */
    double vald = jsgl_to_f64(ctx, av[3], 0.0);
    double when_s = jsgl_to_f64(ctx, av[4], 0.0);
    if (!isfinite(vald) || !isfinite(when_s)) return JSValueMakeUndefined(ctx);
    if (when_s < 0.0) when_s = 0.0;
    if (when_s > 86400.0) when_s = 86400.0;
    float val = (float)vald;
    if (id > 0 && id < AUDIO_MAX_NODES) {
        pthread_mutex_lock(&g_audio.mtx);
        if (g_audio.nodes[id].alive) {
            AudioParamState *ps = find_param(&g_audio.nodes[id], pkind);
            if (ps) {
                if (op == 0) { ps->cur = val; ps->ev_count = 0; }
                else {
                    uint64_t fr = when_s > 0.0 ? (uint64_t)llround(when_s * AUDIO_SR) : 0;
                    param_add(ps, op, fr, val);
                }
            }
        }
        pthread_mutex_unlock(&g_audio.mtx);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef na_set_buffer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 3) return JSValueMakeUndefined(ctx);
    int id = jsgl_to_i32(ctx, av[0]);
    size_t bytes = 0;
    const void *raw = jsgl_typed_array_ptr(ctx, av[1], &bytes, NULL);
    int sr = jsgl_to_i32(ctx, av[2]);
    if (sr <= 0 || sr > 192000) sr = AUDIO_SR;
    if (id > 0 && id < AUDIO_MAX_NODES && raw && bytes >= sizeof(float) && bytes <= (16u << 20)) {
        JsglPcmBuf *b = calloc(1, sizeof(*b));
        float *samples = malloc(bytes);
        if (!b || !samples) { free(b); free(samples); return JSValueMakeUndefined(ctx); }
        b->length = bytes / sizeof(float);
        b->sample_rate = sr;
        atomic_init(&b->refcnt, 1);
        memcpy(samples, raw, bytes);
        b->samples = samples;
        JsglPcmBuf *old = NULL;
        pthread_mutex_lock(&g_audio.mtx);
        if (g_audio.nodes[id].alive && g_audio.nodes[id].kind == ANODE_BUF) {
            old = g_audio.nodes[id].pcm;
            g_audio.nodes[id].pcm = b;
            g_audio.nodes[id].buf_pos = 0.0;
        } else {
            old = b;
        }
        pthread_mutex_unlock(&g_audio.mtx);
        pcm_unref(old);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef na_start_stop(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 3) return JSValueMakeUndefined(ctx);
    int id = jsgl_to_i32(ctx, av[0]);
    int is_stop = jsgl_to_i32(ctx, av[1]);
    double when_s = jsgl_to_f64(ctx, av[2], 0.0);
    if (!isfinite(when_s) || when_s < 0.0) when_s = 0.0;
    if (when_s > 86400.0) when_s = 86400.0;
    if (!is_stop) audio_ensure_started();
    if (id > 0 && id < AUDIO_MAX_NODES) {
        uint64_t fr = when_s > 0.0 ? (uint64_t)llround(when_s * AUDIO_SR) : 0;
        pthread_mutex_lock(&g_audio.mtx);
        if (g_audio.nodes[id].alive) {
            if (is_stop) { g_audio.nodes[id].stopped = true; g_audio.nodes[id].stop_frame = fr; }
            else { g_audio.nodes[id].started = true; g_audio.nodes[id].start_frame = fr; }
        }
        pthread_mutex_unlock(&g_audio.mtx);
    }
    return JSValueMakeUndefined(ctx);
}

static const char *JSGL_AUDIO_JS =
"(function(G){\n"
"  class _AP {\n"
"    constructor(id, pk, def){ this._id=id; this._pk=pk; this._v=def; }\n"
"    get value(){ return this._v; }\n"
"    set value(v){ this._v=+v||0; if (this._id>=0) __jsgl_a_param(this._id, this._pk, 0, this._v, 0); }\n"
"    setValueAtTime(v, t){ this._v=+v||0; if (this._id>=0) __jsgl_a_param(this._id, this._pk, 1, this._v, +t||0); return this; }\n"
"    linearRampToValueAtTime(v, t){ this._v=+v||0; if (this._id>=0) __jsgl_a_param(this._id, this._pk, 2, this._v, +t||0); return this; }\n"
"    exponentialRampToValueAtTime(v, t){ this._v=+v||0; if (this._id>=0) __jsgl_a_param(this._id, this._pk, 3, this._v, +t||0); return this; }\n"
"    setTargetAtTime(v, t, tc){ this._v=+v||0; if (this._id>=0) __jsgl_a_param(this._id, this._pk, 2, this._v, (+t||0)+Math.max(0.01,(+tc||0)*2)); return this; }\n"
"    setValueCurveAtTime(vals, t, dur){ if (vals && vals.length) { this._v=+vals[vals.length-1]||0; if (this._id>=0) __jsgl_a_param(this._id, this._pk, 2, this._v, (+t||0)+(+dur||0)); } return this; }\n"
"    cancelScheduledValues(){ return this; }\n"
"    cancelAndHoldAtTime(){ return this; }\n"
"  }\n"
"  class _AN {\n"
"    constructor(id){ this._id=id; }\n"
"    connect(dst){ if (dst && typeof dst._id === 'number') __jsgl_a_conn(this._id, dst._id); return dst || this; }\n"
"    disconnect(){ __jsgl_a_conn(this._id, -1); }\n"
"  }\n"
"  G.AudioContext = class AudioContext {\n"
"    constructor(){ this.state='running'; this.sampleRate=48000; this.destination=new _AN(0); }\n"
"    get currentTime(){ return __jsgl_a_time(); }\n"
"    resume(){ __jsgl_a_resume(); this.state='running'; return Promise.resolve(); }\n"
"    suspend(){ this.state='suspended'; return Promise.resolve(); }\n"
"    close(){ this.state='closed'; return Promise.resolve(); }\n"
"    createGain(){ const id=__jsgl_a_new(2); const n=new _AN(id); n.gain=new _AP(id,0,1); return n; }\n"
"    createPeriodicWave(real, imag){ return { _real: real, _imag: imag }; }\n"
"    createOscillator(){\n"
"      const id=__jsgl_a_new(3); const n=new _AN(id); n._t='sine';\n"
"      n.frequency=new _AP(id,0,440); n.detune=new _AP(-1,0,0);\n"
"      Object.defineProperty(n,'type',{ get(){return this._t;}, set(v){ this._t=String(v); __jsgl_a_type(id, this._t); } });\n"
"      n.setPeriodicWave = (w) => { n._t='custom'; __jsgl_a_type(id, 'triangle'); };\n"
"      n.start = (t=0) => __jsgl_a_ss(id, 0, +t||0);\n"
"      n.stop  = (t=0) => __jsgl_a_ss(id, 1, +t||0);\n"
"      return n;\n"
"    }\n"
"    createBiquadFilter(){\n"
"      const id=__jsgl_a_new(5); const n=new _AN(id); n._t='lowpass';\n"
"      n.frequency=new _AP(id,0,1000); n.Q=new _AP(id,1,1); n.gain=new _AP(-1,0,0); n.detune=new _AP(-1,0,0);\n"
"      Object.defineProperty(n,'type',{ get(){return this._t;}, set(v){ this._t=String(v); __jsgl_a_type(id, this._t); } });\n"
"      return n;\n"
"    }\n"
"    createBuffer(ch, len, sr){\n"
"      const nc = Math.max(1, ch|0), nlen = Math.max(1, len|0);\n"
"      const chs = Array.from({length: nc}, () => new Float32Array(nlen));\n"
"      return { numberOfChannels: nc, length: nlen, sampleRate: sr||48000, duration: nlen/(sr||48000), _data: chs[0], getChannelData(i){ return chs[i|0] || chs[0]; } };\n"
"    }\n"
"    createBufferSource(){\n"
"      const id=__jsgl_a_new(4); const n=new _AN(id); n._buf=null;\n"
"      n.loop=false; n.loopStart=0; n.loopEnd=0; n.playbackRate=new _AP(-1,0,1); n.detune=new _AP(-1,0,0);\n"
"      Object.defineProperty(n,'buffer',{ get(){return this._buf;}, set(b){ this._buf=b; if(b && b._data) __jsgl_a_buf(id, b._data, b.sampleRate||48000); } });\n"
"      n.start = (t=0) => __jsgl_a_ss(id, 0, +t||0);\n"
"      n.stop  = (t=0) => __jsgl_a_ss(id, 1, +t||0);\n"
"      return n;\n"
"    }\n"
"    _pass(){ const id=__jsgl_a_new(2); const n=new _AN(id); __jsgl_a_param(id,0,0,1,0); return n; }\n"
"    createConvolver(){ const n=this._pass(); n.buffer=null; n.normalize=true; return n; }\n"
"    createDynamicsCompressor(){ const n=this._pass(); n.threshold=new _AP(-1,0,-24); n.knee=new _AP(-1,0,30); n.ratio=new _AP(-1,0,12); n.attack=new _AP(-1,0,0.003); n.release=new _AP(-1,0,0.25); n.reduction=0; return n; }\n"
"    createDelay(maxD){ const n=this._pass(); n.delayTime=new _AP(-1,0,0); return n; }\n"
"    createStereoPanner(){ const n=this._pass(); n.pan=new _AP(-1,0,0); return n; }\n"
"    createWaveShaper(){ const n=this._pass(); n.curve=null; n.oversample='none'; return n; }\n"
"    createChannelMerger(){ return this._pass(); }\n"
"    createChannelSplitter(){ return this._pass(); }\n"
"    createAnalyser(){ const n=this._pass(); n.fftSize=2048; n.frequencyBinCount=1024; n.getByteFrequencyData=a=>{}; n.getByteTimeDomainData=a=>{}; n.getFloatFrequencyData=a=>{}; return n; }\n"
"  };\n"
"  G.webkitAudioContext = G.AudioContext;\n"
"})(globalThis);\n";

void jsgl_audio_init(JSContextRef ctx, bool allow_audio) {
    if (!g_audio_inited) {
        memset(&g_audio, 0, sizeof(g_audio));
        pthread_mutex_init(&g_audio.mtx, NULL);
        g_audio.nodes[0].kind = ANODE_DEST;
        g_audio.nodes[0].alive = true;
        g_audio_inited = true;
    }
    g_audio.allow_audio = allow_audio;
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    jsgl_set_fn(ctx, global, "__jsgl_a_time", na_current_time);
    jsgl_set_fn(ctx, global, "__jsgl_a_resume", na_resume);
    jsgl_set_fn(ctx, global, "__jsgl_a_new", na_create_node);
    jsgl_set_fn(ctx, global, "__jsgl_a_conn", na_connect);
    jsgl_set_fn(ctx, global, "__jsgl_a_type", na_set_type);
    jsgl_set_fn(ctx, global, "__jsgl_a_param", na_param);
    jsgl_set_fn(ctx, global, "__jsgl_a_buf", na_set_buffer);
    jsgl_set_fn(ctx, global, "__jsgl_a_ss", na_start_stop);

    JSStringRef sc = JSStringCreateWithUTF8CString(JSGL_AUDIO_JS);
    JSValueRef exc = NULL;
    JSEvaluateScript(ctx, sc, NULL, NULL, 1, &exc);
    JSStringRelease(sc);
    if (exc) jsgl_log_exception(ctx, exc, "audio-init");
}

void jsgl_audio_shutdown(void) {
    if (!g_audio_inited) return;
#ifdef OM_VD_HAVE_PIPEWIRE
    if (g_audio.loop) {
        g_audio.pw_thread_loop_stop(g_audio.loop);
        if (g_audio.stream) g_audio.pw_stream_destroy(g_audio.stream);
        g_audio.pw_thread_loop_destroy(g_audio.loop);
        g_audio.loop = NULL;
        g_audio.stream = NULL;
    }
    /* Keep libpipewire mapped after pw_init() — SPA plugins/TLS hooks dangle on dlclose(). */
#endif
    pcm_drain_retired_main();
    pthread_mutex_lock(&g_audio.mtx);
    for (int i = 1; i < AUDIO_MAX_NODES; i++) {
        if (g_audio.nodes[i].pcm) { pcm_unref(g_audio.nodes[i].pcm); g_audio.nodes[i].pcm = NULL; }
        g_audio.nodes[i].alive = false;
    }
    pthread_mutex_unlock(&g_audio.mtx);
}

/* Pure CPU unit test: renders a real PolyBLEP sawtooth -> lowpass -> gain ramp block with zero PipeWire */
bool jsgl_audio_self_test(JSContextRef ctx) {
    jsgl_audio_init(ctx, false);
    g_audio.pw_tried = true; /* Prevent opening real PipeWire stream during headless self-test */
    const char *sc =
        "(function(){\n"
        "  const ac = new AudioContext();\n"
        "  const osc = ac.createOscillator(); osc.type = 'sawtooth'; osc.frequency.setValueAtTime(220, 0);\n"
        "  const pw = ac.createPeriodicWave(new Float32Array([0,1]), new Float32Array([0,0]));\n"
        "  const osc2 = ac.createOscillator(); osc2.setPeriodicWave(pw); osc2.frequency.setTargetAtTime(330, 0, 0.01);\n"
        "  const conv = ac.createConvolver(); const comp = ac.createDynamicsCompressor();\n"
        "  const flt = ac.createBiquadFilter(); flt.type = 'lowpass'; flt.frequency.setValueAtTime(1200, 0);\n"
        "  const gn = ac.createGain(); gn.gain.setValueAtTime(0.5, 0); gn.gain.exponentialRampToValueAtTime(0.05, 0.01);\n"
        "  osc.connect(flt).connect(conv).connect(comp).connect(gn).connect(ac.destination);\n"
        "  osc2.connect(gn); osc2.start(0); osc2.stop(0.02);\n"
        "  osc.start(0); osc.stop(0.02);\n"
        "  const buf = ac.createBuffer(1, 256, 48000);\n"
        "  const ch = buf.getChannelData(0); for (let i = 0; i < 256; i++) ch[i] = 0.1 * Math.sin(i * 0.2);\n"
        "  const bs = ac.createBufferSource(); bs.buffer = buf; bs.connect(ac.destination); bs.start(0);\n"
        "  /* NaN/Inf resilience check */\n"
        "  const bad = ac.createGain(); bad.gain.value = Infinity; bad.connect(ac.destination); bad.disconnect();\n"
        "})();\n";
    JSStringRef code = JSStringCreateWithUTF8CString(sc);
    JSValueRef exc = NULL;
    JSEvaluateScript(ctx, code, NULL, NULL, 1, &exc);
    JSStringRelease(code);
    if (exc) { jsgl_log_exception(ctx, exc, "audio_self_test"); return false; }

    float stereo[256 * 2];
    audio_render_block(stereo, 256, false);
    float peak = 0.0f;
    for (int i = 0; i < 512; i++) {
        if (!isfinite(stereo[i]) || fabsf(stereo[i]) > 1.0f) return false;
        if (fabsf(stereo[i]) > peak) peak = fabsf(stereo[i]);
    }
    jsgl_audio_shutdown();
    g_audio.pw_tried = false;
    return peak > 0.05f;
}
