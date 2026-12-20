#include "jsgl.h"

#include <errno.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <pthread.h>
#include <stdatomic.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

#define JSGL_MAX_WORKERS 4
#define JSGL_CLONE_MAX_DEPTH 32
#define JSGL_CLONE_MAX_NODES 65536

/* ---- Binary structuredClone (primitives, Arrays, plain Objects, ArrayBuffers, TypedArrays) ---- */

enum {
    SC_UNDEF = 0,
    SC_NULL = 1,
    SC_BOOL = 2,
    SC_F64 = 3,
    SC_STR = 4,
    SC_ARR = 5,
    SC_OBJ = 6,
    SC_ARRAYBUF = 7,
    SC_TYPEDARR = 8,
};

typedef struct {
    void *data;
    size_t byte_len;
} ScBuf;

typedef struct JsglCloneMsg {
    uint8_t *wire;
    size_t wire_len;
    size_t wire_cap;
    ScBuf *bufs;
    size_t buf_count;
    size_t buf_cap;
    size_t node_count;
    bool is_error;
    char *err_msg;
    struct JsglCloneMsg *next;
} JsglCloneMsg;

static void sc_msg_free(JsglCloneMsg *m) {
    if (!m) return;
    free(m->wire);
    for (size_t i = 0; i < m->buf_count; i++) free(m->bufs[i].data);
    free(m->bufs);
    free(m->err_msg);
    free(m);
}

static bool sc_write(JsglCloneMsg *m, const void *src, size_t n) {
    if (m->wire_len + n > m->wire_cap) {
        size_t nc = m->wire_cap ? m->wire_cap * 2 : 256;
        while (nc < m->wire_len + n) nc *= 2;
        uint8_t *nw = realloc(m->wire, nc);
        if (!nw) return false;
        m->wire = nw;
        m->wire_cap = nc;
    }
    memcpy(m->wire + m->wire_len, src, n);
    m->wire_len += n;
    return true;
}

static bool sc_write_u8(JsglCloneMsg *m, uint8_t v) { return sc_write(m, &v, 1); }
static bool sc_write_u32(JsglCloneMsg *m, uint32_t v) { return sc_write(m, &v, 4); }
static bool sc_write_f64(JsglCloneMsg *m, double v) { return sc_write(m, &v, 8); }

static int32_t sc_add_buf(JsglCloneMsg *m, const void *src, size_t byte_len) {
    if (m->buf_count >= m->buf_cap) {
        size_t nc = m->buf_cap ? m->buf_cap * 2 : 8;
        ScBuf *nb = realloc(m->bufs, nc * sizeof(*nb));
        if (!nb) return -1;
        m->bufs = nb;
        m->buf_cap = nc;
    }
    void *copy = malloc(byte_len ? byte_len : 1);
    if (!copy) return -1;
    if (src && byte_len > 0) memcpy(copy, src, byte_len);
    int32_t idx = (int32_t)m->buf_count;
    m->bufs[m->buf_count].data = copy;
    m->bufs[m->buf_count].byte_len = byte_len;
    m->buf_count++;
    return idx;
}

static bool sc_encode_val(JSContextRef ctx, JSValueRef v, JsglCloneMsg *m, int depth) {
    if (depth > JSGL_CLONE_MAX_DEPTH || ++m->node_count > JSGL_CLONE_MAX_NODES)
        return sc_write_u8(m, SC_UNDEF);
    if (!v || JSValueIsUndefined(ctx, v)) return sc_write_u8(m, SC_UNDEF);
    if (JSValueIsNull(ctx, v)) return sc_write_u8(m, SC_NULL);
    if (JSValueIsBoolean(ctx, v)) {
        return sc_write_u8(m, SC_BOOL) && sc_write_u8(m, JSValueToBoolean(ctx, v) ? 1 : 0);
    }
    if (JSValueIsNumber(ctx, v)) {
        return sc_write_u8(m, SC_F64) && sc_write_f64(m, JSValueToNumber(ctx, v, NULL));
    }
    if (JSValueIsString(ctx, v)) {
        char *s = jsgl_val_to_cstr(ctx, v);
        uint32_t len = (uint32_t)strlen(s);
        bool ok = sc_write_u8(m, SC_STR) && sc_write_u32(m, len) && (len == 0 || sc_write(m, s, len));
        free(s);
        return ok;
    }
    if (!JSValueIsObject(ctx, v)) return sc_write_u8(m, SC_UNDEF);

    JSValueRef exc = NULL;
    JSTypedArrayType tt = JSValueGetTypedArrayType(ctx, v, &exc);
    if (!exc && tt != kJSTypedArrayTypeNone) {
        size_t bytes = 0;
        const void *ptr = jsgl_typed_array_ptr(ctx, v, &bytes, NULL);
        int32_t bidx = sc_add_buf(m, ptr, bytes);
        if (bidx < 0) return false;
        if (tt == kJSTypedArrayTypeArrayBuffer) {
            return sc_write_u8(m, SC_ARRAYBUF) && sc_write_u32(m, (uint32_t)bidx);
        }
        return sc_write_u8(m, SC_TYPEDARR) && sc_write_u8(m, (uint8_t)tt) && sc_write_u32(m, (uint32_t)bidx);
    }

    JSObjectRef obj = (JSObjectRef)v;
    if (JSValueIsArray(ctx, v)) {
        uint32_t len = jsgl_to_u32(ctx, jsgl_get_prop(ctx, obj, "length"));
        if (!sc_write_u8(m, SC_ARR) || !sc_write_u32(m, len)) return false;
        for (uint32_t i = 0; i < len; i++) {
            JSValueRef elem = JSObjectGetPropertyAtIndex(ctx, obj, i, NULL);
            if (!sc_encode_val(ctx, elem, m, depth + 1)) return false;
        }
        return true;
    }

    /* Plain object: serialize own enumerable properties */
    JSPropertyNameArrayRef names = JSObjectCopyPropertyNames(ctx, obj);
    uint32_t count = (uint32_t)JSPropertyNameArrayGetCount(names);
    if (!sc_write_u8(m, SC_OBJ) || !sc_write_u32(m, count)) {
        JSPropertyNameArrayRelease(names);
        return false;
    }
    bool ok = true;
    for (uint32_t i = 0; i < count && ok; i++) {
        JSStringRef k = JSPropertyNameArrayGetNameAtIndex(names, i);
        size_t ksz = JSStringGetMaximumUTF8CStringSize(k);
        char *kb = malloc(ksz ? ksz : 1);
        JSStringGetUTF8CString(k, kb, ksz);
        uint32_t klen = (uint32_t)strlen(kb);
        JSValueRef pv = JSObjectGetProperty(ctx, obj, k, NULL);
        ok = sc_write_u32(m, klen) && (klen == 0 || sc_write(m, kb, klen)) &&
             sc_encode_val(ctx, pv, m, depth + 1);
        free(kb);
    }
    JSPropertyNameArrayRelease(names);
    return ok;
}

typedef struct {
    const uint8_t *p;
    size_t len;
    size_t pos;
    JsglCloneMsg *msg;
} ScReader;

static bool sc_read(ScReader *r, void *dst, size_t n) {
    if (r->pos + n > r->len) return false;
    memcpy(dst, r->p + r->pos, n);
    r->pos += n;
    return true;
}

static void sc_free_deallocator(void *bytes, void *ctx) {
    (void)ctx;
    free(bytes);
}

static JSValueRef sc_decode_val(JSContextRef ctx, ScReader *r, int depth) {
    if (depth > JSGL_CLONE_MAX_DEPTH) return JSValueMakeUndefined(ctx);
    uint8_t tag = 0;
    if (!sc_read(r, &tag, 1)) return JSValueMakeUndefined(ctx);
    switch (tag) {
        case SC_UNDEF: return JSValueMakeUndefined(ctx);
        case SC_NULL:  return JSValueMakeNull(ctx);
        case SC_BOOL: {
            uint8_t b = 0;
            if (!sc_read(r, &b, 1)) return JSValueMakeUndefined(ctx);
            return JSValueMakeBoolean(ctx, b != 0);
        }
        case SC_F64: {
            double d = 0;
            if (!sc_read(r, &d, 8)) return JSValueMakeUndefined(ctx);
            return JSValueMakeNumber(ctx, d);
        }
        case SC_STR: {
            uint32_t len = 0;
            if (!sc_read(r, &len, 4) || r->pos + len > r->len) return JSValueMakeUndefined(ctx);
            char *s = malloc(len + 1);
            if (!s) return JSValueMakeUndefined(ctx);
            if (len > 0) memcpy(s, r->p + r->pos, len);
            s[len] = '\0';
            r->pos += len;
            JSValueRef v = jsgl_str(ctx, s);
            free(s);
            return v;
        }
        case SC_ARRAYBUF: {
            uint32_t bidx = 0;
            if (!sc_read(r, &bidx, 4) || bidx >= r->msg->buf_count) return JSValueMakeUndefined(ctx);
            void *ptr = r->msg->bufs[bidx].data;
            size_t blen = r->msg->bufs[bidx].byte_len;
            r->msg->bufs[bidx].data = NULL; /* Transfer ownership zero-copy to receiver JSC VM */
            JSValueRef exc = NULL;
            JSObjectRef ab = JSObjectMakeArrayBufferWithBytesNoCopy(ctx, ptr, blen, sc_free_deallocator, NULL, &exc);
            if (exc || !ab) { free(ptr); return JSValueMakeUndefined(ctx); }
            return ab;
        }
        case SC_TYPEDARR: {
            uint8_t tt = 0;
            uint32_t bidx = 0;
            if (!sc_read(r, &tt, 1) || !sc_read(r, &bidx, 4) || bidx >= r->msg->buf_count)
                return JSValueMakeUndefined(ctx);
            void *ptr = r->msg->bufs[bidx].data;
            size_t blen = r->msg->bufs[bidx].byte_len;
            r->msg->bufs[bidx].data = NULL; /* Zero-copy handoff */
            JSValueRef exc = NULL;
            JSObjectRef ab = JSObjectMakeArrayBufferWithBytesNoCopy(ctx, ptr, blen, sc_free_deallocator, NULL, &exc);
            if (exc || !ab) { free(ptr); return JSValueMakeUndefined(ctx); }
            size_t esz = jsgl_typed_elem_size((JSTypedArrayType)tt);
            size_t count = esz ? (blen / esz) : 0;
            JSObjectRef ta = JSObjectMakeTypedArrayWithArrayBufferAndOffset(ctx, (JSTypedArrayType)tt, ab, 0, count, &exc);
            return (!exc && ta) ? (JSValueRef)ta : JSValueMakeUndefined(ctx);
        }
        case SC_ARR: {
            uint32_t len = 0;
            if (!sc_read(r, &len, 4)) return JSValueMakeUndefined(ctx);
            JSObjectRef arr = JSObjectMakeArray(ctx, 0, NULL, NULL);
            for (uint32_t i = 0; i < len && r->pos < r->len; i++) {
                JSValueRef elem = sc_decode_val(ctx, r, depth + 1);
                JSObjectSetPropertyAtIndex(ctx, arr, i, elem, NULL);
            }
            return arr;
        }
        case SC_OBJ: {
            uint32_t count = 0;
            if (!sc_read(r, &count, 4)) return JSValueMakeUndefined(ctx);
            JSObjectRef obj = JSObjectMake(ctx, NULL, NULL);
            for (uint32_t i = 0; i < count && r->pos < r->len; i++) {
                uint32_t klen = 0;
                if (!sc_read(r, &klen, 4) || r->pos + klen > r->len) break;
                char *kb = malloc(klen + 1);
                if (!kb) break;
                if (klen > 0) memcpy(kb, r->p + r->pos, klen);
                kb[klen] = '\0';
                r->pos += klen;
                JSValueRef pv = sc_decode_val(ctx, r, depth + 1);
                jsgl_set_prop(ctx, obj, kb, pv);
                free(kb);
            }
            return obj;
        }
        default: return JSValueMakeUndefined(ctx);
    }
}

/* ---- Worker Thread Runtime ---- */

typedef struct JsglWorker {
    pthread_t thread;
    bool thread_started;
    pthread_mutex_t mtx;
    pthread_cond_t cv;
    JsglCloneMsg *in_head, *in_tail;
    JsglCloneMsg *out_head, *out_tail;
    _Atomic int refs;             /* 1 for JS wrapper + 1 for running thread; last to 0 frees w */
    _Atomic bool stop_requested;  /* Set ONLY by main thread terminate()/shutdown_all() */
    _Atomic bool closing;         /* Set by worker self.close() or init error; drain still delivers queued msgs */
    char *script_code;
    char *source_url;
    JSObjectRef main_obj;         /* Protected on main ctx until terminated/shutdown */
    struct JsglWorker *next;
} JsglWorker;

static _Atomic int g_worker_efd = -1;
static JsglWorker *g_workers_head = NULL;
static _Atomic int g_active_workers = 0;
static JSClassRef g_worker_cls = NULL;
static double g_worker_t0_ms = 0.0;

static void worker_unref(JsglWorker *w) {
    if (!w) return;
    if (atomic_fetch_sub(&w->refs, 1) == 1) {
        JsglCloneMsg *m = w->in_head;
        JsglCloneMsg *o = w->out_head;
        while (m) { JsglCloneMsg *nx = m->next; sc_msg_free(m); m = nx; }
        while (o) { JsglCloneMsg *nx = o->next; sc_msg_free(o); o = nx; }
        pthread_cond_destroy(&w->cv);
        pthread_mutex_destroy(&w->mtx);
        free(w->script_code);
        free(w->source_url);
        free(w);
    }
}

static void wake_main_loop(void) {
    int efd = atomic_load_explicit(&g_worker_efd, memory_order_relaxed);
    if (efd >= 0) {
        uint64_t one = 1;
        if (write(efd, &one, sizeof(one)) < 0) {}
    }
}

static void worker_push_out(JsglWorker *w, JsglCloneMsg *m) {
    pthread_mutex_lock(&w->mtx);
    m->next = NULL;
    if (w->out_tail) w->out_tail->next = m;
    else w->out_head = m;
    w->out_tail = m;
    pthread_mutex_unlock(&w->mtx);
    wake_main_loop();
}

static void worker_push_error(JsglWorker *w, const char *err_text) {
    JsglCloneMsg *m = calloc(1, sizeof(*m));
    if (!m) return;
    m->is_error = true;
    m->err_msg = strdup(err_text ? err_text : "Worker error");
    worker_push_out(w, m);
}

/* Worker-side global hooks (isolated VM, zero GL/DOM/Canvas access) */
static _Thread_local JsglWorker *tls_worker = NULL;

static JSValueRef w_native_post_message(JSContextRef ctx, JSObjectRef fn, JSObjectRef th,
                                        size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    JsglWorker *w = tls_worker;
    if (!w || atomic_load(&w->stop_requested) || atomic_load(&w->closing) || ac < 1)
        return JSValueMakeUndefined(ctx);
    JsglCloneMsg *m = calloc(1, sizeof(*m));
    if (!m) return JSValueMakeUndefined(ctx);
    if (!sc_encode_val(ctx, av[0], m, 0)) {
        sc_msg_free(m);
        return JSValueMakeUndefined(ctx);
    }
    worker_push_out(w, m);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef w_native_perf_now(JSContextRef ctx, JSObjectRef fn, JSObjectRef th,
                                    size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    return JSValueMakeNumber(ctx, jsgl_now_ms() - g_worker_t0_ms);
}

static JSValueRef w_native_close(JSContextRef ctx, JSObjectRef fn, JSObjectRef th,
                                 size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    if (tls_worker) atomic_store(&tls_worker->closing, true);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef w_native_log(JSContextRef ctx, JSObjectRef fn, JSObjectRef th,
                               size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    for (size_t i = 0; i < ac; i++) {
        char *s = jsgl_val_to_cstr(ctx, av[i]);
        fprintf(stderr, "%s%s", i ? " " : "[jsgl-worker] ", s);
        free(s);
    }
    fprintf(stderr, "\n");
    return JSValueMakeUndefined(ctx);
}

static const char *JSGL_WORKER_BOOT_JS =
"(function(G){\n"
"  G.self = G; G.globalThis = G;\n"
"  G.performance = { now: __w_now, timeOrigin: Date.now() };\n"
"  G.console = { log: __w_log, warn: __w_log, error: __w_log, info: __w_log, debug: function(){} };\n"
"  G.postMessage = __w_postMessage;\n"
"  G.close = __w_close;\n"
"  G.onmessage = null;\n"
"  const _listeners = [];\n"
"  G.addEventListener = function(t, fn){ if (t === 'message' && typeof fn === 'function') _listeners.push(fn); };\n"
"  G.removeEventListener = function(t, fn){ if (t === 'message') { const i = _listeners.indexOf(fn); if (i >= 0) _listeners.splice(i, 1); } };\n"
"  G.__w_deliver = function(data){\n"
"    const ev = { type: 'message', data: data };\n"
"    if (typeof G.onmessage === 'function') G.onmessage(ev);\n"
"    for (const fn of _listeners.slice()) fn(ev);\n"
"  };\n"
"  G.setTimeout = function(fn){ if (typeof fn === 'function') fn(); return 0; };\n"
"  G.clearTimeout = function(){};\n"
"})(globalThis);\n";

static void *worker_thread_main(void *arg) {
    JsglWorker *w = (JsglWorker *)arg;
    tls_worker = w;

    /* Dedicated isolated JSContextGroup + JSGlobalContext (thread-safe per JSC C API) */
    JSContextGroupRef grp = JSContextGroupCreate();
    JSGlobalContextRef ctx = JSGlobalContextCreateInGroup(grp, NULL);
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    jsgl_set_fn(ctx, global, "__w_postMessage", w_native_post_message);
    jsgl_set_fn(ctx, global, "__w_now", w_native_perf_now);
    jsgl_set_fn(ctx, global, "__w_close", w_native_close);
    jsgl_set_fn(ctx, global, "__w_log", w_native_log);

    JSStringRef boot = JSStringCreateWithUTF8CString(JSGL_WORKER_BOOT_JS);
    JSValueRef exc = NULL;
    JSEvaluateScript(ctx, boot, NULL, NULL, 1, &exc);
    JSStringRelease(boot);

    if (!exc && w->script_code) {
        JSStringRef sc = JSStringCreateWithUTF8CString(w->script_code);
        JSStringRef url = JSStringCreateWithUTF8CString(w->source_url ? w->source_url : "blob:worker");
        JSEvaluateScript(ctx, sc, NULL, url, 1, &exc);
        JSStringRelease(sc);
        JSStringRelease(url);
    }
    if (exc) {
        char *es = jsgl_val_to_cstr(ctx, exc);
        jsgl_log_exception(ctx, exc, "worker-init");
        worker_push_error(w, es);
        free(es);
        atomic_store(&w->closing, true);
    }

    JSObjectRef deliver_fn = (JSObjectRef)jsgl_get_prop(ctx, global, "__w_deliver");
    int processed = 0;
    bool idle_trimmed = false;

    while (!atomic_load(&w->stop_requested) && !atomic_load(&w->closing)) {
        pthread_mutex_lock(&w->mtx);
        if (!w->in_head && !atomic_load(&w->stop_requested) && !atomic_load(&w->closing)) {
            if (!idle_trimmed && processed > 0) {
                /* Wait 200ms; if still idle (e.g. checkmate finished sculpting all 78 jobs), compact heap! */
                struct timespec ts;
                clock_gettime(CLOCK_REALTIME, &ts);
                ts.tv_nsec += 200000000L;
                if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
                int rc = pthread_cond_timedwait(&w->cv, &w->mtx, &ts);
                if (rc == ETIMEDOUT && !w->in_head && !atomic_load(&w->stop_requested) && !atomic_load(&w->closing)) {
                    pthread_mutex_unlock(&w->mtx);
                    JSGarbageCollect(ctx);
#ifdef __GLIBC__
                    malloc_trim(0);
#endif
                    idle_trimmed = true;
                    continue;
                }
            } else {
                pthread_cond_wait(&w->cv, &w->mtx);
            }
        }
        JsglCloneMsg *msg = w->in_head;
        if (msg) {
            w->in_head = msg->next;
            if (!w->in_head) w->in_tail = NULL;
            msg->next = NULL;
        }
        pthread_mutex_unlock(&w->mtx);

        if (!msg) continue;
        idle_trimmed = false;

        ScReader r = { .p = msg->wire, .len = msg->wire_len, .pos = 0, .msg = msg };
        JSValueRef data = sc_decode_val(ctx, &r, 0);
        sc_msg_free(msg);

        JSValueRef mexc = NULL;
        JSValueRef a[1] = { data };
        JSObjectCallAsFunction(ctx, deliver_fn, NULL, 1, a, &mexc);
        if (mexc) {
            char *es = jsgl_val_to_cstr(ctx, mexc);
            jsgl_log_exception(ctx, mexc, "worker-onmessage");
            worker_push_error(w, es);
            free(es);
        }

        processed++;
        if ((processed & 7) == 0) {
            /* Keep SculptLib marching-cubes scratch grids bounded under ~16 MiB */
            JSGarbageCollect(ctx);
        }
    }

    JSGlobalContextRelease(ctx);
    JSContextGroupRelease(grp);
#ifdef __GLIBC__
    malloc_trim(0);
#endif
    tls_worker = NULL;
    atomic_fetch_sub(&g_active_workers, 1);
    worker_unref(w);
    return NULL;
}

/* ---- Main-thread JS Worker object ---- */

static void worker_terminate_impl(JSContextRef main_ctx, JsglWorker *w) {
    if (!w) return;
    bool was = atomic_exchange(&w->stop_requested, true);
    if (!was) {
        pthread_mutex_lock(&w->mtx);
        pthread_cond_broadcast(&w->cv);
        pthread_mutex_unlock(&w->mtx);
        if (w->thread_started) {
            /* Non-blocking detach: thread owns its own refcount and frees w safely on exit */
            pthread_detach(w->thread);
            w->thread_started = false;
        }
        if (w->main_obj && main_ctx) {
            JSValueUnprotect(main_ctx, w->main_obj);
            w->main_obj = NULL;
        }
    }
    /* Free any remaining queued messages */
    pthread_mutex_lock(&w->mtx);
    JsglCloneMsg *m = w->in_head; w->in_head = w->in_tail = NULL;
    JsglCloneMsg *o = w->out_head; w->out_head = w->out_tail = NULL;
    pthread_mutex_unlock(&w->mtx);
    while (m) { JsglCloneMsg *nx = m->next; sc_msg_free(m); m = nx; }
    while (o) { JsglCloneMsg *nx = o->next; sc_msg_free(o); o = nx; }
}

static JSValueRef main_worker_post_message(JSContextRef ctx, JSObjectRef fn, JSObjectRef th,
                                           size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglWorker *w = JSObjectGetPrivate(th);
    if (!w || atomic_load(&w->stop_requested) || atomic_load(&w->closing) || ac < 1)
        return JSValueMakeUndefined(ctx);
    JsglCloneMsg *m = calloc(1, sizeof(*m));
    if (!m) return JSValueMakeUndefined(ctx);
    if (!sc_encode_val(ctx, av[0], m, 0)) {
        sc_msg_free(m);
        return JSValueMakeUndefined(ctx);
    }
    pthread_mutex_lock(&w->mtx);
    m->next = NULL;
    if (w->in_tail) w->in_tail->next = m;
    else w->in_head = m;
    w->in_tail = m;
    pthread_cond_signal(&w->cv);
    pthread_mutex_unlock(&w->mtx);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef main_worker_terminate(JSContextRef ctx, JSObjectRef fn, JSObjectRef th,
                                        size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)ac; (void)av; (void)e;
    JsglWorker *w = JSObjectGetPrivate(th);
    worker_terminate_impl(ctx, w);
    return JSValueMakeUndefined(ctx);
}

static void main_worker_finalize(JSObjectRef obj) {
    JsglWorker *w = JSObjectGetPrivate(obj);
    if (!w) return;
    /* Unlink from g_workers_head */
    JsglWorker **pp = &g_workers_head;
    while (*pp) {
        if (*pp == w) { *pp = w->next; break; }
        pp = &(*pp)->next;
    }
    worker_terminate_impl(NULL, w);
    worker_unref(w);
}

static JSStaticFunction g_worker_fns[] = {
    { "postMessage", main_worker_post_message, 0 },
    { "terminate", main_worker_terminate, 0 },
    { NULL, NULL, 0 }
};

static JSObjectRef main_worker_construct(JSContextRef ctx, JSObjectRef ctor, size_t ac,
                                         const JSValueRef av[], JSValueRef *exc) {
    (void)ctor;
    if (ac < 1) {
        JSValueRef a[1] = { jsgl_str(ctx, "Worker requires a script URL") };
        *exc = JSObjectMakeError(ctx, 1, a, NULL);
        return NULL;
    }
    if (atomic_load(&g_active_workers) >= JSGL_MAX_WORKERS) {
        JSValueRef a[1] = { jsgl_str(ctx, "Worker pool limit reached") };
        *exc = JSObjectMakeError(ctx, 1, a, NULL);
        return NULL;
    }

    char *url = jsgl_val_to_cstr(ctx, av[0]);
    char *code = NULL;
    if (strncmp(url, "blob:ambient://", 15) == 0) {
        /* Look up in JS globalThis.__jsgl_blobs Map */
        JSObjectRef global = JSContextGetGlobalObject(ctx);
        JSValueRef lookup_fn = jsgl_get_prop(ctx, global, "__jsgl_get_blob");
        if (lookup_fn && JSValueIsObject(ctx, lookup_fn)) {
            JSValueRef la[1] = { av[0] };
            JSValueRef res = JSObjectCallAsFunction(ctx, (JSObjectRef)lookup_fn, NULL, 1, la, NULL);
            if (res && JSValueIsString(ctx, res)) code = jsgl_val_to_cstr(ctx, res);
        }
    }
    if (!code) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Worker: unsupported or missing URL '%s'", url);
        free(url);
        JSValueRef a[1] = { jsgl_str(ctx, msg) };
        *exc = JSObjectMakeError(ctx, 1, a, NULL);
        return NULL;
    }

    JsglWorker *w = calloc(1, sizeof(*w));
    if (!w) {
        free(code);
        free(url);
        JSValueRef a[1] = { jsgl_str(ctx, "Worker: out of memory") };
        *exc = JSObjectMakeError(ctx, 1, a, NULL);
        return NULL;
    }
    pthread_mutex_init(&w->mtx, NULL);
    pthread_cond_init(&w->cv, NULL);
    atomic_init(&w->refs, 1); /* JS wrapper ref */
    atomic_init(&w->stop_requested, false);
    atomic_init(&w->closing, false);
    w->script_code = code;
    w->source_url = url;

    JSObjectRef obj = JSObjectMake(ctx, g_worker_cls, w);
    jsgl_set_prop(ctx, obj, "onmessage", JSValueMakeNull(ctx));
    jsgl_set_prop(ctx, obj, "onerror", JSValueMakeNull(ctx));
    w->main_obj = obj;
    JSValueProtect(ctx, obj);

    w->next = g_workers_head;
    g_workers_head = w;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 2 * 1024 * 1024); /* 2 MiB stack for deep JSC/SDF recursion */
    atomic_fetch_add(&w->refs, 1); /* Thread ref */
    atomic_fetch_add(&g_active_workers, 1);
    if (pthread_create(&w->thread, &attr, worker_thread_main, w) == 0) {
        w->thread_started = true;
    } else {
        atomic_fetch_sub(&g_active_workers, 1);
        atomic_fetch_sub(&w->refs, 1);
        atomic_store(&w->stop_requested, true);
        JSValueUnprotect(ctx, obj);
        w->main_obj = NULL;
    }
    pthread_attr_destroy(&attr);
    return obj;
}

int jsgl_worker_init(JSContextRef ctx, double t0_ms) {
    g_worker_t0_ms = t0_ms;
    int efd = atomic_load(&g_worker_efd);
    if (efd < 0) {
        efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        atomic_store(&g_worker_efd, efd);
    }
    if (!g_worker_cls) {
        JSClassDefinition def = kJSClassDefinitionEmpty;
        def.className = "Worker";
        def.finalize = main_worker_finalize;
        def.staticFunctions = g_worker_fns;
        g_worker_cls = JSClassCreate(&def);
    }
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSObjectRef ctor = JSObjectMakeConstructor(ctx, g_worker_cls, main_worker_construct);
    jsgl_set_prop(ctx, global, "Worker", ctor);
    return efd;
}

void jsgl_worker_drain(JSContextRef ctx) {
    int efd = atomic_load_explicit(&g_worker_efd, memory_order_relaxed);
    if (efd >= 0) {
        uint64_t dummy = 0;
        while (read(efd, &dummy, sizeof(dummy)) > 0) {}
    }
    for (JsglWorker *w = g_workers_head; w; w = w->next) {
        if (!w->main_obj) continue;
        pthread_mutex_lock(&w->mtx);
        JsglCloneMsg *batch = w->out_head;
        w->out_head = w->out_tail = NULL;
        pthread_mutex_unlock(&w->mtx);

        while (batch) {
            JsglCloneMsg *m = batch;
            batch = m->next;
            m->next = NULL;
            if (atomic_load(&w->stop_requested) || !w->main_obj) {
                sc_msg_free(m);
                continue;
            }
            if (m->is_error) {
                JSValueRef onerr = jsgl_get_prop(ctx, w->main_obj, "onerror");
                if (onerr && JSValueIsObject(ctx, onerr)) {
                    JSObjectRef ev = JSObjectMake(ctx, NULL, NULL);
                    jsgl_set_prop(ctx, ev, "type", jsgl_str(ctx, "error"));
                    jsgl_set_prop(ctx, ev, "message", jsgl_str(ctx, m->err_msg ? m->err_msg : "Worker error"));
                    JSValueRef a[1] = { ev };
                    JSObjectCallAsFunction(ctx, (JSObjectRef)onerr, w->main_obj, 1, a, NULL);
                }
                sc_msg_free(m);
                continue;
            }
            ScReader r = { .p = m->wire, .len = m->wire_len, .pos = 0, .msg = m };
            JSValueRef data = sc_decode_val(ctx, &r, 0);
            sc_msg_free(m);

            JSValueRef onmsg = jsgl_get_prop(ctx, w->main_obj, "onmessage");
            if (onmsg && JSValueIsObject(ctx, onmsg)) {
                JSObjectRef ev = JSObjectMake(ctx, NULL, NULL);
                jsgl_set_prop(ctx, ev, "type", jsgl_str(ctx, "message"));
                jsgl_set_prop(ctx, ev, "data", data);
                JSValueRef a[1] = { ev };
                JSValueRef exc = NULL;
                JSObjectCallAsFunction(ctx, (JSObjectRef)onmsg, w->main_obj, 1, a, &exc);
                if (exc) jsgl_log_exception(ctx, exc, "worker.onmessage");
            }
        }
        /* If worker self-closed/errored and drained its final messages, release wrapper protection */
        if (atomic_load(&w->closing) && !w->out_head && w->main_obj) {
            worker_terminate_impl(ctx, w);
        }
    }
}

void jsgl_worker_shutdown_all(JSContextRef ctx) {
    for (JsglWorker *w = g_workers_head; w; w = w->next) {
        worker_terminate_impl(ctx, w);
    }
    /* Keep g_worker_efd open (O_CLOEXEC) while any detached worker might still call wake_main_loop(). */
    if (atomic_load(&g_active_workers) == 0) {
        int efd = atomic_exchange(&g_worker_efd, -1);
        if (efd >= 0) close(efd);
    }
}

bool jsgl_worker_self_test(JSContextRef ctx) {
    int efd = jsgl_worker_init(ctx, jsgl_now_ms());
    if (efd < 0) return false;
    const char *test_js =
        "globalThis.__w_ok = false;\n"
        "const b = new Blob([\n"
        "  'onmessage = e => { const a = new Int8Array(e.data.b); const f = new Float32Array([a[0]*2, a[1]*3]); postMessage({ sum: a[0]+a[1], f, t: performance.now() }, [f.buffer]); };'\n"
        "]);\n"
        "const u = URL.createObjectURL(b);\n"
        "const w = new Worker(u);\n"
        "w.onmessage = e => { if (e.data.sum === 7 && e.data.f instanceof Float32Array && e.data.f[0] === 6 && e.data.f[1] === 12) globalThis.__w_ok = true; w.terminate(); };\n"
        "w.postMessage({ b: new Int8Array([3, 4]) });\n";
    JSStringRef sc = JSStringCreateWithUTF8CString(test_js);
    JSValueRef exc = NULL;
    JSEvaluateScript(ctx, sc, NULL, NULL, 1, &exc);
    JSStringRelease(sc);
    if (exc) { jsgl_log_exception(ctx, exc, "worker_self_test"); return false; }

    double t0 = jsgl_now_ms();
    bool ok = false;
    while (jsgl_now_ms() - t0 < 2000.0) {
        jsgl_worker_drain(ctx);
        if (jsgl_to_bool(ctx, jsgl_get_prop(ctx, JSContextGetGlobalObject(ctx), "__w_ok"))) {
            ok = true;
            break;
        }
        usleep(5000);
    }
    jsgl_worker_shutdown_all(ctx);
    return ok;
}
