#ifndef OMARCHY_AMBIENT_JSGL_H
#define OMARCHY_AMBIENT_JSGL_H

#define _GNU_SOURCE

#include <JavaScriptCore/JavaScript.h>
#include <JavaScriptCore/JSTypedArray.h>
#include <GLES3/gl32.h>
#include <cairo/cairo.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    JSGL_JIT_AUTO = 0,
    JSGL_JIT_OFF = 1,
    JSGL_JIT_BASELINE = 2,
    JSGL_JIT_DFG = 3,
} JsglJitMode;

typedef struct JsglCanvas2D JsglCanvas2D;
typedef struct JsglGlContext JsglGlContext;
typedef struct JsglApp JsglApp;

typedef struct {
    char *from;
    char *to;
} JsglImportMapEntry;

typedef struct {
    char *base_dir;
    char *ambient_web_dir;
    char *html_path;
    JsglImportMapEntry *imports;
    size_t import_count;
    size_t import_cap;
    char *title;
    char *inline_css;
} JsglPage;

/* ---- JSC helper utilities ---- */

static inline char *jsgl_val_to_cstr(JSContextRef ctx, JSValueRef val) {
    if (!val || JSValueIsUndefined(ctx, val) || JSValueIsNull(ctx, val))
        return strdup("");
    JSStringRef s = JSValueToStringCopy(ctx, val, NULL);
    if (!s) return strdup("");
    size_t max_sz = JSStringGetMaximumUTF8CStringSize(s);
    char *buf = malloc(max_sz ? max_sz : 1);
    if (buf) JSStringGetUTF8CString(s, buf, max_sz);
    JSStringRelease(s);
    return buf ? buf : strdup("");
}

static inline JSValueRef jsgl_str(JSContextRef ctx, const char *s) {
    JSStringRef js = JSStringCreateWithUTF8CString(s ? s : "");
    JSValueRef v = JSValueMakeString(ctx, js);
    JSStringRelease(js);
    return v;
}

static inline double jsgl_to_f64(JSContextRef ctx, JSValueRef val, double fallback) {
    if (!val || JSValueIsUndefined(ctx, val) || JSValueIsNull(ctx, val))
        return fallback;
    JSValueRef exc = NULL;
    double d = JSValueToNumber(ctx, val, &exc);
    if (exc || d != d) return fallback;
    return d;
}

static inline int32_t jsgl_to_i32(JSContextRef ctx, JSValueRef val) {
    double d = jsgl_to_f64(ctx, val, 0.0);
    if (!isfinite(d) || d == 0.0) return 0;
    double t = trunc(d);
    double m = fmod(t, 4294967296.0);
    if (m < 0.0) m += 4294967296.0;
    if (m >= 2147483648.0) m -= 4294967296.0;
    return (int32_t)m;
}

static inline uint32_t jsgl_to_u32(JSContextRef ctx, JSValueRef val) {
    double d = jsgl_to_f64(ctx, val, 0.0);
    if (!isfinite(d) || d == 0.0) return 0;
    double t = trunc(d);
    double m = fmod(t, 4294967296.0);
    if (m < 0.0) m += 4294967296.0;
    return (uint32_t)m;
}

static inline bool jsgl_to_bool(JSContextRef ctx, JSValueRef val) {
    return val ? JSValueToBoolean(ctx, val) : false;
}

static inline void jsgl_set_prop(JSContextRef ctx, JSObjectRef obj, const char *name, JSValueRef val) {
    JSStringRef k = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(ctx, obj, k, val, kJSPropertyAttributeNone, NULL);
    JSStringRelease(k);
}

static inline void jsgl_set_num(JSContextRef ctx, JSObjectRef obj, const char *name, double v) {
    jsgl_set_prop(ctx, obj, name, JSValueMakeNumber(ctx, v));
}

static inline void jsgl_set_fn(JSContextRef ctx, JSObjectRef obj, const char *name, JSObjectCallAsFunctionCallback cb) {
    JSStringRef k = JSStringCreateWithUTF8CString(name);
    JSObjectRef fn = JSObjectMakeFunctionWithCallback(ctx, k, cb);
    JSObjectSetProperty(ctx, obj, k, fn, kJSPropertyAttributeNone, NULL);
    JSStringRelease(k);
}

static inline JSValueRef jsgl_get_prop(JSContextRef ctx, JSObjectRef obj, const char *name) {
    JSStringRef k = JSStringCreateWithUTF8CString(name);
    JSValueRef v = JSObjectGetProperty(ctx, obj, k, NULL);
    JSStringRelease(k);
    return v;
}

/* Zero-copy extraction of TypedArray / ArrayBuffer raw bytes + byte length. */
static inline const void *jsgl_typed_array_ptr(JSContextRef ctx, JSValueRef val, size_t *out_bytes, JSTypedArrayType *out_type) {
    if (out_bytes) *out_bytes = 0;
    if (out_type) *out_type = kJSTypedArrayTypeNone;
    if (!val || !JSValueIsObject(ctx, val)) return NULL;
    JSObjectRef obj = (JSObjectRef)val;
    JSValueRef exc = NULL;
    JSTypedArrayType t = JSValueGetTypedArrayType(ctx, val, &exc);
    if (exc || t == kJSTypedArrayTypeNone) return NULL;
    if (out_type) *out_type = t;
    if (t == kJSTypedArrayTypeArrayBuffer) {
        size_t len = JSObjectGetArrayBufferByteLength(ctx, obj, &exc);
        void *ptr = JSObjectGetArrayBufferBytesPtr(ctx, obj, &exc);
        if (exc || !ptr) return NULL;
        if (out_bytes) *out_bytes = len;
        return ptr;
    }
    size_t len = JSObjectGetTypedArrayByteLength(ctx, obj, &exc);
    size_t off = JSObjectGetTypedArrayByteOffset(ctx, obj, &exc);
    uint8_t *base = (uint8_t *)JSObjectGetTypedArrayBytesPtr(ctx, obj, &exc);
    if (exc || !base) return NULL;
    if (out_bytes) *out_bytes = len;
    return base + off;
}

static inline size_t jsgl_typed_elem_size(JSTypedArrayType t) {
    switch (t) {
        case kJSTypedArrayTypeInt8Array:
        case kJSTypedArrayTypeUint8Array:
        case kJSTypedArrayTypeUint8ClampedArray: return 1;
        case kJSTypedArrayTypeInt16Array:
        case kJSTypedArrayTypeUint16Array: return 2;
        case kJSTypedArrayTypeInt32Array:
        case kJSTypedArrayTypeUint32Array:
        case kJSTypedArrayTypeFloat32Array: return 4;
        case kJSTypedArrayTypeFloat64Array:
        case kJSTypedArrayTypeBigInt64Array:
        case kJSTypedArrayTypeBigUint64Array: return 8;
        default: return 1;
    }
}

/* ---- WebGL2 -> GLES 3.0 subsystem (jsgl_webgl2.c) ---- */
JSObjectRef jsgl_webgl2_create(JSContextRef ctx, int width, int height, JsglGlContext **out_gl);
void jsgl_webgl2_resize(JsglGlContext *gl, int width, int height);
void jsgl_webgl2_destroy(JsglGlContext *gl);
void jsgl_webgl2_set_preview_mask(JsglGlContext *gl, int skew_px);
uint64_t jsgl_webgl2_draw_count(JsglGlContext *gl);
const char *jsgl_webgl2_tripwire_reason(JsglGlContext *gl);
bool jsgl_webgl2_self_test(void);

/* ---- Canvas 2D subsystem (jsgl_canvas2d.c) ---- */
void jsgl_canvas2d_init_globals(JSContextRef ctx);
JSObjectRef jsgl_canvas2d_create_context(JSContextRef ctx, JSObjectRef canvas_obj, int width, int height);
JsglCanvas2D *jsgl_canvas2d_from_canvas_obj(JSContextRef ctx, JSObjectRef canvas_obj);
const uint8_t *jsgl_canvas2d_get_bgra(JsglCanvas2D *c2d, int *out_w, int *out_h, int *out_stride);
void jsgl_canvas2d_mark_uploaded(JsglCanvas2D *c2d, uint64_t frame_no);
size_t jsgl_canvas2d_sweep(uint64_t frame_no);
void jsgl_canvas2d_sync_size(JSContextRef ctx, JSObjectRef canvas_obj, JsglCanvas2D *c2d);
bool jsgl_canvas2d_self_test(JSContextRef ctx);

/* ---- HTML + Local ES-Module Loader (jsgl_esm.c) ---- */
char *jsgl_read_file_all(const char *path, size_t *out_len);
char *jsgl_esm_transform(const char *src, size_t src_len, size_t *out_len);
bool jsgl_page_load_and_run(JSContextRef ctx, JsglPage *page, const char *html_path, const char *ambient_web_dir, char *err_buf, size_t err_sz);
bool jsgl_page_probe(JSContextRef ctx, const char *html_path, const char *ambient_web_dir, bool allow_vibes_audio, char *reason_buf, size_t reason_sz);
void jsgl_dom_set_inner_html(JSContextRef ctx, JSObjectRef elem, const char *html);
void jsgl_page_free(JsglPage *page);
bool jsgl_esm_self_test(JSContextRef ctx);

/* ---- Isolated Web Worker pthread subsystem (jsgl_worker.c) ---- */
int jsgl_worker_init(JSContextRef ctx, double t0_ms);
void jsgl_worker_drain(JSContextRef ctx);
void jsgl_worker_shutdown_all(JSContextRef ctx);
bool jsgl_worker_self_test(JSContextRef ctx);

/* ---- Dirty-Checked Cairo/Pango HUD Overlay (jsgl_hud.c) ---- */
void jsgl_hud_composite(JSContextRef ctx, const void *theme_ptr, int buf_w, int buf_h, int logical_w, int logical_h, int top_inset);
bool jsgl_hud_on_pointer_motion(double x, double y);
bool jsgl_hud_on_pointer_click(JSContextRef ctx, double x, double y);
void jsgl_hud_invalidate(void);
void jsgl_hud_destroy(JSContextRef ctx);

/* ---- Lazy PipeWire 5-Node Web Audio Synth (jsgl_audio.c) ---- */
void jsgl_audio_init(JSContextRef ctx, bool allow_audio);
void jsgl_audio_shutdown(void);
bool jsgl_audio_self_test(JSContextRef ctx);

/* ---- Main/Host hooks callable from WebGL/Canvas ---- */
void jsgl_host_on_canvas_resize(int width, int height);
void jsgl_host_tripwire(const char *reason);
uint64_t jsgl_host_frame_no(void);
void jsgl_host_note_native_churn(size_t bytes);
void jsgl_log_exception(JSContextRef ctx, JSValueRef exc, const char *where);
double jsgl_now_ms(void);

#ifdef __cplusplus
}
#endif

#endif /* OMARCHY_AMBIENT_JSGL_H */
