#include "jsgl.h"
#include <math.h>

#define GL_UNPACK_FLIP_Y_WEBGL                  0x9240
#define GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL       0x9241
#define GL_CONTEXT_LOST_WEBGL                   0x9242
#define GL_UNPACK_COLORSPACE_CONVERSION_WEBGL   0x9243
#define GL_BROWSER_DEFAULT_WEBGL                0x9244
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT       0x84FF
#define GL_TEXTURE_MAX_ANISOTROPY_EXT           0x84FE
#define GL_HALF_FLOAT_OES                       0x8D61

enum {
    GLOBJ_BUFFER = 1,
    GLOBJ_SHADER = 2,
    GLOBJ_PROGRAM = 3,
    GLOBJ_TEXTURE = 4,
    GLOBJ_FRAMEBUFFER = 5,
    GLOBJ_RENDERBUFFER = 6,
    GLOBJ_VAO = 7,
    GLOBJ_UNIFORM_LOC = 8,
};

typedef struct {
    int32_t id;
    uint16_t kind;
    uint16_t pad;
    uint32_t owner_prog; /* Non-zero for GLOBJ_UNIFORM_LOC */
} JsglGlObj;

struct JsglGlContext {
    int width;
    int height;
    bool unpack_flip_y;
    bool unpack_premultiply_alpha;
    int unpack_alignment;
    int skew_px;
    char *ext_str;
    GLenum synth_error;
    GLuint current_prog;
    GLuint array_buf_bound;
    GLuint draw_fbo;
    uint64_t draw_calls;
    char tripwire_reason[160];
};

static JSClassRef g_gl_obj_cls = NULL;
static JSClassRef g_gl_ctx_cls = NULL;

static void gl_obj_finalize(JSObjectRef obj) {
    JsglGlObj *o = JSObjectGetPrivate(obj);
    free(o);
}

static JSValueRef make_gl_obj_owned(JSContextRef ctx, int32_t id, uint16_t kind, uint32_t owner_prog) {
    if (kind != GLOBJ_UNIFORM_LOC && id == 0) return JSValueMakeNull(ctx);
    if (kind == GLOBJ_UNIFORM_LOC && id < 0) return JSValueMakeNull(ctx);
    JsglGlObj *o = malloc(sizeof(*o));
    o->id = id;
    o->kind = kind;
    o->pad = 0;
    o->owner_prog = owner_prog;
    return JSObjectMake(ctx, g_gl_obj_cls, o);
}

static JSValueRef make_gl_obj(JSContextRef ctx, int32_t id, uint16_t kind) {
    return make_gl_obj_owned(ctx, id, kind, 0);
}

static GLuint unwrap_u32(JSContextRef ctx, JSValueRef v) {
    if (!v || JSValueIsNull(ctx, v) || JSValueIsUndefined(ctx, v)) return 0;
    if (JSValueIsObjectOfClass(ctx, v, g_gl_obj_cls)) {
        JsglGlObj *o = JSObjectGetPrivate((JSObjectRef)v);
        return (o && o->id > 0) ? (GLuint)o->id : 0;
    }
    return 0;
}

static GLuint unwrap_for_delete(JSContextRef ctx, JSValueRef v, uint16_t expected_kind) {
    if (!v || !JSValueIsObjectOfClass(ctx, v, g_gl_obj_cls)) return 0;
    JsglGlObj *o = JSObjectGetPrivate((JSObjectRef)v);
    if (!o || o->kind != expected_kind || o->id <= 0) return 0;
    GLuint id = (GLuint)o->id;
    o->id = 0; /* Immediately invalidate so recycled GLuint names never alias stale wrappers */
    return id;
}

static void wgl_record_error(JsglGlContext *g, GLenum err) {
    if (g && g->synth_error == GL_NO_ERROR) g->synth_error = err;
}

static GLint unwrap_loc_checked(JSContextRef ctx, JsglGlContext *g, JSValueRef v) {
    if (!v || JSValueIsNull(ctx, v) || JSValueIsUndefined(ctx, v)) return -1;
    if (JSValueIsObjectOfClass(ctx, v, g_gl_obj_cls)) {
        JsglGlObj *o = JSObjectGetPrivate((JSObjectRef)v);
        if (o && o->kind == GLOBJ_UNIFORM_LOC) {
            if (g && o->owner_prog != g->current_prog) {
                wgl_record_error(g, GL_INVALID_OPERATION);
                return -1;
            }
            return (GLint)o->id;
        }
    }
    wgl_record_error(g, GL_INVALID_OPERATION);
    return -1;
}

static void wgl_record_tripwire(JsglGlContext *g, const char *reason) {
    if (g && !g->tripwire_reason[0] && reason) {
        snprintf(g->tripwire_reason, sizeof(g->tripwire_reason), "%s", reason);
    }
    jsgl_host_tripwire(reason);
}

static size_t format_channels(GLenum fmt);
static size_t type_bytes(GLenum type);

static size_t wgl_pixel_bpp(GLenum format, GLenum type) {
    switch (type) {
        case GL_UNSIGNED_SHORT_5_6_5:
        case GL_UNSIGNED_SHORT_4_4_4_4:
        case GL_UNSIGNED_SHORT_5_5_5_1: return 2;
        case GL_UNSIGNED_INT_2_10_10_10_REV:
        case GL_UNSIGNED_INT_10F_11F_11F_REV:
        case GL_UNSIGNED_INT_5_9_9_9_REV:
        case GL_UNSIGNED_INT_24_8: return 4;
        case GL_FLOAT_32_UNSIGNED_INT_24_8_REV: return 8;
        default: return format_channels(format) * type_bytes(type);
    }
}

/* Exact required byte length for GLES3 pixel upload, with alignment & overflow checks. */
static bool wgl_required_bytes(GLsizei w, GLsizei h, GLsizei d, GLenum format, GLenum type,
                               int unpack_alignment, size_t *out_bytes) {
    if (w < 0 || h < 0 || d < 0) return false;
    if (w == 0 || h == 0 || d == 0) { *out_bytes = 0; return true; }
    size_t bpp = wgl_pixel_bpp(format, type);
    size_t uw = (size_t)w, uh = (size_t)h, ud = (size_t)d;
    if (uw > SIZE_MAX / bpp) return false;
    size_t row = uw * bpp;
    size_t align = (unpack_alignment == 2 || unpack_alignment == 4 || unpack_alignment == 8) ? (size_t)unpack_alignment : 1;
    size_t padded_row = ((row + align - 1) / align) * align;
    if (padded_row < row) return false;
    /* Last row in the last slice does not require trailing alignment padding */
    size_t total_rows = 0;
    if (uh > SIZE_MAX / ud) return false;
    total_rows = uh * ud;
    if (total_rows == 0) { *out_bytes = 0; return true; }
    if (total_rows - 1 > SIZE_MAX / padded_row) return false;
    size_t prefix = (total_rows - 1) * padded_row;
    if (prefix > SIZE_MAX - row) return false;
    *out_bytes = prefix + row;
    return true;
}

static GLenum normalize_gl_type(GLenum t) {
    if (t == GL_HALF_FLOAT_OES) return GL_HALF_FLOAT;
    return t;
}

static size_t format_channels(GLenum fmt) {
    switch (fmt) {
        case GL_RED: case GL_RED_INTEGER: case GL_ALPHA: case GL_LUMINANCE: case GL_DEPTH_COMPONENT: return 1;
        case GL_RG: case GL_RG_INTEGER: case GL_LUMINANCE_ALPHA: return 2;
        case GL_RGB: case GL_RGB_INTEGER: return 3;
        case GL_RGBA: case GL_RGBA_INTEGER: default: return 4;
    }
}

static size_t type_bytes(GLenum type) {
    switch (type) {
        case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
        case GL_SHORT: case GL_UNSIGNED_SHORT: case GL_HALF_FLOAT: case GL_HALF_FLOAT_OES: return 2;
        case GL_INT: case GL_UNSIGNED_INT: case GL_FLOAT: return 4;
        default: return 1;
    }
}

/* Extract float/int/uint array from either a TypedArray (zero-copy!) or a plain JS Array. */
static bool extract_f32_array(JSContextRef ctx, JSValueRef v, size_t src_off, size_t src_len,
                              const float **out_ptr, float **out_owned, size_t *out_count) {
    *out_ptr = NULL; *out_owned = NULL; *out_count = 0;
    size_t bytes = 0;
    JSTypedArrayType t = kJSTypedArrayTypeNone;
    const void *raw = jsgl_typed_array_ptr(ctx, v, &bytes, &t);
    if (raw && t == kJSTypedArrayTypeFloat32Array) {
        size_t total = bytes / sizeof(float);
        if (src_off > total) return false;
        size_t avail = total - src_off;
        size_t cnt = (src_len > 0 && src_len < avail) ? src_len : avail;
        *out_ptr = ((const float *)raw) + src_off;
        *out_count = cnt;
        return true;
    }
    if (!v || !JSValueIsObject(ctx, v)) return false;
    JSObjectRef obj = (JSObjectRef)v;
    size_t len = (size_t)jsgl_to_u32(ctx, jsgl_get_prop(ctx, obj, "length"));
    if (src_off > len) return false;
    size_t avail = len - src_off;
    size_t cnt = (src_len > 0 && src_len < avail) ? src_len : avail;
    float *buf = malloc((cnt ? cnt : 1) * sizeof(float));
    if (!buf) return false;
    for (size_t i = 0; i < cnt; i++) {
        buf[i] = (float)jsgl_to_f64(ctx, JSObjectGetPropertyAtIndex(ctx, obj, (unsigned)(src_off + i), NULL), 0.0);
    }
    *out_ptr = buf;
    *out_owned = buf;
    *out_count = cnt;
    return true;
}

static bool extract_i32_array(JSContextRef ctx, JSValueRef v, size_t src_off, size_t src_len,
                              const int32_t **out_ptr, int32_t **out_owned, size_t *out_count) {
    *out_ptr = NULL; *out_owned = NULL; *out_count = 0;
    size_t bytes = 0;
    JSTypedArrayType t = kJSTypedArrayTypeNone;
    const void *raw = jsgl_typed_array_ptr(ctx, v, &bytes, &t);
    if (raw && t == kJSTypedArrayTypeInt32Array) {
        size_t total = bytes / sizeof(int32_t);
        if (src_off > total) return false;
        size_t avail = total - src_off;
        size_t cnt = (src_len > 0 && src_len < avail) ? src_len : avail;
        *out_ptr = ((const int32_t *)raw) + src_off;
        *out_count = cnt;
        return true;
    }
    if (!v || !JSValueIsObject(ctx, v)) return false;
    JSObjectRef obj = (JSObjectRef)v;
    size_t len = (size_t)jsgl_to_u32(ctx, jsgl_get_prop(ctx, obj, "length"));
    if (src_off > len) return false;
    size_t avail = len - src_off;
    size_t cnt = (src_len > 0 && src_len < avail) ? src_len : avail;
    int32_t *buf = malloc((cnt ? cnt : 1) * sizeof(int32_t));
    if (!buf) return false;
    for (size_t i = 0; i < cnt; i++) {
        buf[i] = jsgl_to_i32(ctx, JSObjectGetPropertyAtIndex(ctx, obj, (unsigned)(src_off + i), NULL));
    }
    *out_ptr = buf;
    *out_owned = buf;
    *out_count = cnt;
    return true;
}

/* ---- Core WebGL2 Methods ---- */

static JSValueRef wgl_get_context_attributes(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    JSObjectRef a = JSObjectMake(ctx, NULL, NULL);
    jsgl_set_prop(ctx, a, "alpha", JSValueMakeBoolean(ctx, true));
    jsgl_set_prop(ctx, a, "antialias", JSValueMakeBoolean(ctx, false));
    jsgl_set_prop(ctx, a, "depth", JSValueMakeBoolean(ctx, true));
    jsgl_set_prop(ctx, a, "stencil", JSValueMakeBoolean(ctx, false));
    jsgl_set_prop(ctx, a, "premultipliedAlpha", JSValueMakeBoolean(ctx, true));
    jsgl_set_prop(ctx, a, "preserveDrawingBuffer", JSValueMakeBoolean(ctx, false));
    jsgl_set_prop(ctx, a, "powerPreference", jsgl_str(ctx, "default"));
    jsgl_set_prop(ctx, a, "desynchronized", JSValueMakeBoolean(ctx, false));
    return a;
}

static JSValueRef wgl_is_context_lost(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    return JSValueMakeBoolean(ctx, false);
}

static JSValueRef wgl_get_error(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)ac; (void)av; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (g && g->synth_error != GL_NO_ERROR) {
        GLenum err = g->synth_error;
        g->synth_error = GL_NO_ERROR;
        return JSValueMakeNumber(ctx, (double)err);
    }
    return JSValueMakeNumber(ctx, (double)glGetError());
}

static JSValueRef wgl_get_extension(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (!g || ac < 1) return JSValueMakeNull(ctx);
    char *name = jsgl_val_to_cstr(ctx, av[0]);
    const char *exts = g->ext_str ? g->ext_str : "";
    JSValueRef ret = JSValueMakeNull(ctx);

    if (strcmp(name, "EXT_texture_filter_anisotropic") == 0 ||
        strcmp(name, "WEBKIT_EXT_texture_filter_anisotropic") == 0) {
        if (strstr(exts, "GL_EXT_texture_filter_anisotropic")) {
            JSObjectRef o = JSObjectMake(ctx, NULL, NULL);
            jsgl_set_num(ctx, o, "TEXTURE_MAX_ANISOTROPY_EXT", GL_TEXTURE_MAX_ANISOTROPY_EXT);
            jsgl_set_num(ctx, o, "MAX_TEXTURE_MAX_ANISOTROPY_EXT", GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT);
            ret = o;
        }
    } else if (strcmp(name, "EXT_color_buffer_float") == 0) {
        if (strstr(exts, "GL_EXT_color_buffer_float")) ret = JSObjectMake(ctx, NULL, NULL);
    } else if (strcmp(name, "EXT_color_buffer_half_float") == 0) {
        if (strstr(exts, "GL_EXT_color_buffer_half_float") || strstr(exts, "GL_EXT_color_buffer_float"))
            ret = JSObjectMake(ctx, NULL, NULL);
    } else if (strcmp(name, "OES_texture_float_linear") == 0) {
        if (strstr(exts, "GL_OES_texture_float_linear")) ret = JSObjectMake(ctx, NULL, NULL);
    } else if (strcmp(name, "OES_texture_half_float_linear") == 0) {
        if (strstr(exts, "GL_OES_texture_half_float_linear") || strstr(exts, "GL_OES_texture_float_linear"))
            ret = JSObjectMake(ctx, NULL, NULL);
    } else if (strcmp(name, "WEBGL_lose_context") == 0) {
        ret = JSObjectMake(ctx, NULL, NULL);
    } else if (strcmp(name, "KHR_parallel_shader_compile") == 0) {
        if (strstr(exts, "GL_KHR_parallel_shader_compile")) {
            JSObjectRef o = JSObjectMake(ctx, NULL, NULL);
            jsgl_set_num(ctx, o, "COMPLETION_STATUS_KHR", 0x91B1);
            ret = o;
        }
    }
    free(name);
    return ret;
}

static JSValueRef wgl_get_supported_extensions(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    return JSObjectMakeArray(ctx, 0, NULL, NULL);
}

static JSValueRef make_f32_array(JSContextRef ctx, const float *vals, size_t n) {
    JSObjectRef arr = JSObjectMakeTypedArray(ctx, kJSTypedArrayTypeFloat32Array, n, NULL);
    void *ptr = JSObjectGetTypedArrayBytesPtr(ctx, arr, NULL);
    if (ptr && vals) memcpy(ptr, vals, n * sizeof(float));
    return arr;
}

static JSValueRef make_i32_array(JSContextRef ctx, const int32_t *vals, size_t n) {
    JSObjectRef arr = JSObjectMakeTypedArray(ctx, kJSTypedArrayTypeInt32Array, n, NULL);
    void *ptr = JSObjectGetTypedArrayBytesPtr(ctx, arr, NULL);
    if (ptr && vals) memcpy(ptr, vals, n * sizeof(int32_t));
    return arr;
}

static JSValueRef wgl_get_parameter(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 1) return JSValueMakeNull(ctx);
    GLenum p = (GLenum)jsgl_to_u32(ctx, av[0]);
    switch (p) {
        case GL_VERSION:
            return jsgl_str(ctx, "WebGL 2.0 (OpenGL ES 3.0 omarchy-ambient-jsgl)");
        case GL_SHADING_LANGUAGE_VERSION:
            return jsgl_str(ctx, "WebGL GLSL ES 3.00");
        case GL_VENDOR: {
            const char *s = (const char *)glGetString(GL_VENDOR);
            return jsgl_str(ctx, s ? s : "omarchy-ambient");
        }
        case GL_RENDERER: {
            const char *s = (const char *)glGetString(GL_RENDERER);
            return jsgl_str(ctx, s ? s : "GLES3");
        }
        case GL_VIEWPORT:
        case GL_SCISSOR_BOX: {
            GLint v[4] = {0};
            glGetIntegerv(p, v);
            return make_i32_array(ctx, v, 4);
        }
        case GL_MAX_VIEWPORT_DIMS: {
            GLint v[2] = {0};
            glGetIntegerv(p, v);
            return make_i32_array(ctx, v, 2);
        }
        case GL_ALIASED_LINE_WIDTH_RANGE:
        case GL_ALIASED_POINT_SIZE_RANGE:
        case GL_DEPTH_RANGE: {
            GLfloat v[2] = {1.0f, 1.0f};
            glGetFloatv(p, v);
            return make_f32_array(ctx, v, 2);
        }
        case GL_COLOR_CLEAR_VALUE:
        case GL_BLEND_COLOR: {
            GLfloat v[4] = {0};
            glGetFloatv(p, v);
            return make_f32_array(ctx, v, 4);
        }
        case GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT: {
            GLfloat v = 1.0f;
            glGetFloatv(p, &v);
            return JSValueMakeNumber(ctx, (double)v);
        }
        case GL_UNPACK_FLIP_Y_WEBGL: {
            JsglGlContext *g = JSObjectGetPrivate(th);
            return JSValueMakeBoolean(ctx, g ? g->unpack_flip_y : false);
        }
        case GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL: {
            JsglGlContext *g = JSObjectGetPrivate(th);
            return JSValueMakeBoolean(ctx, g ? g->unpack_premultiply_alpha : false);
        }
        default: {
            GLint v = 0;
            glGetIntegerv(p, &v);
            return JSValueMakeNumber(ctx, (double)v);
        }
    }
}

static JSValueRef wgl_get_shader_precision_format(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    GLint range[2] = {127, 127}, prec = 23;
    if (ac >= 2) {
        glGetShaderPrecisionFormat((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]), range, &prec);
    }
    JSObjectRef o = JSObjectMake(ctx, NULL, NULL);
    jsgl_set_num(ctx, o, "rangeMin", range[0]);
    jsgl_set_num(ctx, o, "rangeMax", range[1]);
    jsgl_set_num(ctx, o, "precision", prec);
    return o;
}

/* ---- State & Viewport ---- */

static JSValueRef wgl_viewport(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glViewport(jsgl_to_i32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2]), jsgl_to_i32(ctx, av[3]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_scissor(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glScissor(jsgl_to_i32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2]), jsgl_to_i32(ctx, av[3]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_enable(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glEnable((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_disable(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glDisable((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_clear_color(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glClearColor((GLfloat)jsgl_to_f64(ctx, av[0], 0), (GLfloat)jsgl_to_f64(ctx, av[1], 0),
                              (GLfloat)jsgl_to_f64(ctx, av[2], 0), (GLfloat)jsgl_to_f64(ctx, av[3], 1));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_clear_depth(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glClearDepthf((GLfloat)jsgl_to_f64(ctx, av[0], 1));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_clear_stencil(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glClearStencil(jsgl_to_i32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_clear(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glClear((GLbitfield)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_color_mask(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glColorMask(jsgl_to_bool(ctx, av[0]), jsgl_to_bool(ctx, av[1]), jsgl_to_bool(ctx, av[2]), jsgl_to_bool(ctx, av[3]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_depth_mask(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glDepthMask(jsgl_to_bool(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_depth_func(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glDepthFunc((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_depth_range(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glDepthRangef((GLfloat)jsgl_to_f64(ctx, av[0], 0), (GLfloat)jsgl_to_f64(ctx, av[1], 1));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_stencil_mask(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glStencilMask((GLuint)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_stencil_mask_separate(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glStencilMaskSeparate((GLenum)jsgl_to_u32(ctx, av[0]), (GLuint)jsgl_to_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_stencil_func(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3) glStencilFunc((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), (GLuint)jsgl_to_u32(ctx, av[2]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_stencil_func_separate(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glStencilFuncSeparate((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]), jsgl_to_i32(ctx, av[2]), (GLuint)jsgl_to_u32(ctx, av[3]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_stencil_op(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3) glStencilOp((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]), (GLenum)jsgl_to_u32(ctx, av[2]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_stencil_op_separate(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glStencilOpSeparate((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]), (GLenum)jsgl_to_u32(ctx, av[2]), (GLenum)jsgl_to_u32(ctx, av[3]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_blend_func(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glBlendFunc((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_blend_func_separate(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glBlendFuncSeparate((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]), (GLenum)jsgl_to_u32(ctx, av[2]), (GLenum)jsgl_to_u32(ctx, av[3]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_blend_equation(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glBlendEquation((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_blend_equation_separate(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glBlendEquationSeparate((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_blend_color(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glBlendColor((GLfloat)jsgl_to_f64(ctx, av[0], 0), (GLfloat)jsgl_to_f64(ctx, av[1], 0),
                              (GLfloat)jsgl_to_f64(ctx, av[2], 0), (GLfloat)jsgl_to_f64(ctx, av[3], 0));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_front_face(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glFrontFace((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_cull_face(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glCullFace((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_line_width(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glLineWidth((GLfloat)jsgl_to_f64(ctx, av[0], 1));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_polygon_offset(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glPolygonOffset((GLfloat)jsgl_to_f64(ctx, av[0], 0), (GLfloat)jsgl_to_f64(ctx, av[1], 0));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_pixel_storei(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (!g || ac < 2) return JSValueMakeUndefined(ctx);
    GLenum p = (GLenum)jsgl_to_u32(ctx, av[0]);
    if (p == GL_UNPACK_FLIP_Y_WEBGL) { g->unpack_flip_y = jsgl_to_bool(ctx, av[1]); return JSValueMakeUndefined(ctx); }
    if (p == GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL) { g->unpack_premultiply_alpha = jsgl_to_bool(ctx, av[1]); return JSValueMakeUndefined(ctx); }
    if (p == GL_UNPACK_COLORSPACE_CONVERSION_WEBGL) { return JSValueMakeUndefined(ctx); }
    GLint v = jsgl_to_i32(ctx, av[1]);
    if (p == GL_UNPACK_ROW_LENGTH || p == GL_UNPACK_SKIP_ROWS || p == GL_UNPACK_SKIP_PIXELS ||
        p == GL_UNPACK_IMAGE_HEIGHT || p == GL_UNPACK_SKIP_IMAGES) {
        /* Reject non-zero unpack stride/skip parameters so wgl_required_bytes cannot be bypassed */
        if (v != 0) {
            wgl_record_error(g, GL_INVALID_VALUE);
            return JSValueMakeUndefined(ctx);
        }
    }
    if (p == GL_UNPACK_ALIGNMENT) {
        if (v != 1 && v != 2 && v != 4 && v != 8) {
            wgl_record_error(g, GL_INVALID_VALUE);
            return JSValueMakeUndefined(ctx);
        }
        g->unpack_alignment = v;
    }
    glPixelStorei(p, v);
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_flush(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e; glFlush(); return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_finish(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e; glFinish(); return JSValueMakeUndefined(ctx);
}

/* ---- Buffers & VAOs ---- */

static JSValueRef wgl_create_buffer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    GLuint id = 0; glGenBuffers(1, &id);
    return make_gl_obj(ctx, (int32_t)id, GLOBJ_BUFFER);
}
static JSValueRef wgl_delete_buffer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 1) {
        GLuint id = unwrap_for_delete(ctx, av[0], GLOBJ_BUFFER);
        if (id) {
            if (g && g->array_buf_bound == id) g->array_buf_bound = 0;
            glDeleteBuffers(1, &id);
        }
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_buffer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 2) {
        GLenum target = (GLenum)jsgl_to_u32(ctx, av[0]);
        GLuint id = unwrap_u32(ctx, av[1]);
        if (g && target == GL_ARRAY_BUFFER) g->array_buf_bound = id;
        glBindBuffer(target, id);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_buffer_base(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3) glBindBufferBase((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_u32(ctx, av[1]), unwrap_u32(ctx, av[2]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_buffer_range(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 5) glBindBufferRange((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_u32(ctx, av[1]), unwrap_u32(ctx, av[2]),
                                   (GLintptr)jsgl_to_f64(ctx, av[3], 0), (GLsizeiptr)jsgl_to_f64(ctx, av[4], 0));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_buffer_data(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 3) return JSValueMakeUndefined(ctx);
    GLenum target = (GLenum)jsgl_to_u32(ctx, av[0]);
    GLenum usage = (GLenum)jsgl_to_u32(ctx, av[2]);
    if (JSValueIsNumber(ctx, av[1])) {
        glBufferData(target, (GLsizeiptr)jsgl_to_f64(ctx, av[1], 0), NULL, usage);
        return JSValueMakeUndefined(ctx);
    }
    size_t bytes = 0;
    JSTypedArrayType t = kJSTypedArrayTypeNone;
    const uint8_t *ptr = jsgl_typed_array_ptr(ctx, av[1], &bytes, &t);
    if (!ptr) {
        glBufferData(target, 0, NULL, usage);
        return JSValueMakeUndefined(ctx);
    }
    size_t elem = jsgl_typed_elem_size(t);
    size_t src_off = (ac >= 4) ? (size_t)jsgl_to_u32(ctx, av[3]) * elem : 0;
    size_t src_len = (ac >= 5) ? (size_t)jsgl_to_u32(ctx, av[4]) * elem : 0;
    if (src_off > bytes) src_off = bytes;
    size_t copy = bytes - src_off;
    if (src_len > 0 && src_len < copy) copy = src_len;
    glBufferData(target, (GLsizeiptr)copy, ptr + src_off, usage);
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_buffer_sub_data(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 3) return JSValueMakeUndefined(ctx);
    GLenum target = (GLenum)jsgl_to_u32(ctx, av[0]);
    GLintptr offset = (GLintptr)jsgl_to_f64(ctx, av[1], 0);
    size_t bytes = 0;
    JSTypedArrayType t = kJSTypedArrayTypeNone;
    const uint8_t *ptr = jsgl_typed_array_ptr(ctx, av[2], &bytes, &t);
    if (!ptr) return JSValueMakeUndefined(ctx);
    size_t elem = jsgl_typed_elem_size(t);
    size_t src_off = (ac >= 4) ? (size_t)jsgl_to_u32(ctx, av[3]) * elem : 0;
    size_t src_len = (ac >= 5) ? (size_t)jsgl_to_u32(ctx, av[4]) * elem : 0;
    if (src_off > bytes) src_off = bytes;
    size_t copy = bytes - src_off;
    if (src_len > 0 && src_len < copy) copy = src_len;
    glBufferSubData(target, offset, (GLsizeiptr)copy, ptr + src_off);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef wgl_create_vao(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    GLuint id = 0; glGenVertexArrays(1, &id);
    return make_gl_obj(ctx, (int32_t)id, GLOBJ_VAO);
}
static JSValueRef wgl_delete_vao(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) { GLuint id = unwrap_for_delete(ctx, av[0], GLOBJ_VAO); if (id) glDeleteVertexArrays(1, &id); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_vao(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glBindVertexArray(unwrap_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_enable_vertex_attrib(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glEnableVertexAttribArray(jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_disable_vertex_attrib(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glDisableVertexAttribArray(jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_vertex_attrib_pointer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 6) {
        double off_d = jsgl_to_f64(ctx, av[5], -1.0);
        if (!g || g->array_buf_bound == 0 || !isfinite(off_d) || off_d < 0.0) {
            /* WebGL2 forbids client-side vertex arrays (prevents arbitrary host memory read!) */
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        glVertexAttribPointer(jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]),
                              normalize_gl_type((GLenum)jsgl_to_u32(ctx, av[2])),
                              jsgl_to_bool(ctx, av[3]), jsgl_to_i32(ctx, av[4]),
                              (const void *)(uintptr_t)(int64_t)off_d);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_vertex_attrib_ipointer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 5) {
        double off_d = jsgl_to_f64(ctx, av[4], -1.0);
        if (!g || g->array_buf_bound == 0 || !isfinite(off_d) || off_d < 0.0) {
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        glVertexAttribIPointer(jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]),
                               (GLenum)jsgl_to_u32(ctx, av[2]), jsgl_to_i32(ctx, av[3]),
                               (const void *)(uintptr_t)(int64_t)off_d);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_vertex_attrib_divisor(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glVertexAttribDivisor(jsgl_to_u32(ctx, av[0]), jsgl_to_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_vertex_attrib4f(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 5) glVertexAttrib4f(jsgl_to_u32(ctx, av[0]), (GLfloat)jsgl_to_f64(ctx, av[1], 0),
                                  (GLfloat)jsgl_to_f64(ctx, av[2], 0), (GLfloat)jsgl_to_f64(ctx, av[3], 0), (GLfloat)jsgl_to_f64(ctx, av[4], 1));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_vertex_attrib4fv(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) {
        const float *p = NULL; float *own = NULL; size_t n = 0;
        if (extract_f32_array(ctx, av[1], 0, 4, &p, &own, &n) && n >= 4) glVertexAttrib4fv(jsgl_to_u32(ctx, av[0]), p);
        free(own);
    }
    return JSValueMakeUndefined(ctx);
}

/* ---- Shaders & Programs ---- */

static JSValueRef wgl_create_shader(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 1) return JSValueMakeNull(ctx);
    return make_gl_obj(ctx, (int32_t)glCreateShader((GLenum)jsgl_to_u32(ctx, av[0])), GLOBJ_SHADER);
}
static JSValueRef wgl_delete_shader(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) { GLuint id = unwrap_for_delete(ctx, av[0], GLOBJ_SHADER); if (id) glDeleteShader(id); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_shader_source(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) {
        GLuint id = unwrap_u32(ctx, av[0]);
        char *src = jsgl_val_to_cstr(ctx, av[1]);
        const GLchar *p = src;
        glShaderSource(id, 1, &p, NULL);
        free(src);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_compile_shader(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glCompileShader(unwrap_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_get_shader_parameter(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeNull(ctx);
    GLenum p = (GLenum)jsgl_to_u32(ctx, av[1]);
    GLint v = 0;
    glGetShaderiv(unwrap_u32(ctx, av[0]), p, &v);
    if (p == GL_COMPILE_STATUS || p == GL_DELETE_STATUS) return JSValueMakeBoolean(ctx, v != 0);
    return JSValueMakeNumber(ctx, (double)v);
}
static JSValueRef wgl_get_shader_info_log(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 1) return jsgl_str(ctx, "");
    GLuint id = unwrap_u32(ctx, av[0]);
    GLint len = 0;
    glGetShaderiv(id, GL_INFO_LOG_LENGTH, &len);
    if (len <= 1) return jsgl_str(ctx, "");
    char *buf = malloc((size_t)len + 1);
    glGetShaderInfoLog(id, len, NULL, buf);
    buf[len] = '\0';
    JSValueRef r = jsgl_str(ctx, buf);
    free(buf);
    return r;
}

static JSValueRef wgl_create_program(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    return make_gl_obj(ctx, (int32_t)glCreateProgram(), GLOBJ_PROGRAM);
}
static JSValueRef wgl_delete_program(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 1) {
        GLuint id = unwrap_for_delete(ctx, av[0], GLOBJ_PROGRAM);
        if (id) {
            if (g && g->current_prog == id) g->current_prog = 0;
            glDeleteProgram(id);
        }
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_attach_shader(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glAttachShader(unwrap_u32(ctx, av[0]), unwrap_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_detach_shader(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glDetachShader(unwrap_u32(ctx, av[0]), unwrap_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_link_program(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 1) {
        GLuint pid = unwrap_u32(ctx, av[0]);
        glLinkProgram(pid);
        GLint ok = GL_FALSE;
        glGetProgramiv(pid, GL_LINK_STATUS, &ok);
        if (!ok) wgl_record_tripwire(g, "GLSL program link failed");
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_use_program(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 1) {
        GLuint pid = unwrap_u32(ctx, av[0]);
        if (g) g->current_prog = pid;
        glUseProgram(pid);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_validate_program(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glValidateProgram(unwrap_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_attrib_location(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3) {
        char *n = jsgl_val_to_cstr(ctx, av[2]);
        glBindAttribLocation(unwrap_u32(ctx, av[0]), jsgl_to_u32(ctx, av[1]), n);
        free(n);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_get_program_parameter(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeNull(ctx);
    GLenum p = (GLenum)jsgl_to_u32(ctx, av[1]);
    GLint v = 0;
    glGetProgramiv(unwrap_u32(ctx, av[0]), p, &v);
    if (p == GL_LINK_STATUS || p == GL_VALIDATE_STATUS || p == GL_DELETE_STATUS || p == 0x91B1)
        return JSValueMakeBoolean(ctx, v != 0);
    return JSValueMakeNumber(ctx, (double)v);
}
static JSValueRef wgl_get_program_info_log(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 1) return jsgl_str(ctx, "");
    GLuint id = unwrap_u32(ctx, av[0]);
    GLint len = 0;
    glGetProgramiv(id, GL_INFO_LOG_LENGTH, &len);
    if (len <= 1) return jsgl_str(ctx, "");
    char *buf = malloc((size_t)len + 1);
    glGetProgramInfoLog(id, len, NULL, buf);
    buf[len] = '\0';
    JSValueRef r = jsgl_str(ctx, buf);
    free(buf);
    return r;
}
static JSValueRef wgl_get_attrib_location(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeNumber(ctx, -1);
    char *n = jsgl_val_to_cstr(ctx, av[1]);
    GLint loc = glGetAttribLocation(unwrap_u32(ctx, av[0]), n);
    free(n);
    return JSValueMakeNumber(ctx, (double)loc);
}
static JSValueRef wgl_get_uniform_location(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeNull(ctx);
    GLuint pid = unwrap_u32(ctx, av[0]);
    char *n = jsgl_val_to_cstr(ctx, av[1]);
    GLint loc = glGetUniformLocation(pid, n);
    free(n);
    return make_gl_obj_owned(ctx, loc, GLOBJ_UNIFORM_LOC, pid);
}
static JSValueRef wgl_get_uniform_block_index(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeNumber(ctx, (double)GL_INVALID_INDEX);
    char *n = jsgl_val_to_cstr(ctx, av[1]);
    GLuint idx = glGetUniformBlockIndex(unwrap_u32(ctx, av[0]), n);
    free(n);
    return JSValueMakeNumber(ctx, (double)idx);
}
static JSValueRef wgl_uniform_block_binding(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3) glUniformBlockBinding(unwrap_u32(ctx, av[0]), jsgl_to_u32(ctx, av[1]), jsgl_to_u32(ctx, av[2]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_get_active_attrib(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeNull(ctx);
    char name[256] = {0};
    GLsizei len = 0; GLint size = 0; GLenum type = 0;
    glGetActiveAttrib(unwrap_u32(ctx, av[0]), jsgl_to_u32(ctx, av[1]), sizeof(name), &len, &size, &type, name);
    JSObjectRef o = JSObjectMake(ctx, NULL, NULL);
    jsgl_set_prop(ctx, o, "name", jsgl_str(ctx, name));
    jsgl_set_num(ctx, o, "size", size);
    jsgl_set_num(ctx, o, "type", type);
    return o;
}
static JSValueRef wgl_get_active_uniform(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac < 2) return JSValueMakeNull(ctx);
    char name[256] = {0};
    GLsizei len = 0; GLint size = 0; GLenum type = 0;
    glGetActiveUniform(unwrap_u32(ctx, av[0]), jsgl_to_u32(ctx, av[1]), sizeof(name), &len, &size, &type, name);
    JSObjectRef o = JSObjectMake(ctx, NULL, NULL);
    jsgl_set_prop(ctx, o, "name", jsgl_str(ctx, name));
    jsgl_set_num(ctx, o, "size", size);
    jsgl_set_num(ctx, o, "type", type);
    return o;
}

/* ---- Uniforms ---- */

static JSValueRef wgl_uniform1i(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 2) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform1i(loc, jsgl_to_i32(ctx, av[1])); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform2i(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 3) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform2i(loc, jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2])); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform3i(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 4) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform3i(loc, jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2]), jsgl_to_i32(ctx, av[3])); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform4i(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 5) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform4i(loc, jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2]), jsgl_to_i32(ctx, av[3]), jsgl_to_i32(ctx, av[4])); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform1ui(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 2) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform1ui(loc, jsgl_to_u32(ctx, av[1])); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform1f(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 2) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform1f(loc, (GLfloat)jsgl_to_f64(ctx, av[1], 0)); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform2f(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 3) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform2f(loc, (GLfloat)jsgl_to_f64(ctx, av[1], 0), (GLfloat)jsgl_to_f64(ctx, av[2], 0)); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform3f(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 4) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform3f(loc, (GLfloat)jsgl_to_f64(ctx, av[1], 0), (GLfloat)jsgl_to_f64(ctx, av[2], 0), (GLfloat)jsgl_to_f64(ctx, av[3], 0)); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_uniform4f(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    if (ac >= 5) { GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); if (loc >= 0) glUniform4f(loc, (GLfloat)jsgl_to_f64(ctx, av[1], 0), (GLfloat)jsgl_to_f64(ctx, av[2], 0), (GLfloat)jsgl_to_f64(ctx, av[3], 0), (GLfloat)jsgl_to_f64(ctx, av[4], 0)); }
    return JSValueMakeUndefined(ctx);
}

#define DEF_UNIFORM_FV(N) \
static JSValueRef wgl_uniform##N##fv(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) { \
    (void)fn; (void)e; \
    if (ac < 2) return JSValueMakeUndefined(ctx); \
    GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); \
    if (loc < 0) return JSValueMakeUndefined(ctx); \
    size_t off = ac >= 3 ? (size_t)jsgl_to_u32(ctx, av[2]) : 0; \
    size_t len = ac >= 4 ? (size_t)jsgl_to_u32(ctx, av[3]) : 0; \
    const float *p = NULL; float *own = NULL; size_t cnt = 0; \
    if (extract_f32_array(ctx, av[1], off, len, &p, &own, &cnt) && cnt >= (N)) \
        glUniform##N##fv(loc, (GLsizei)(cnt / (N)), p); \
    free(own); \
    return JSValueMakeUndefined(ctx); \
}
DEF_UNIFORM_FV(1)
DEF_UNIFORM_FV(2)
DEF_UNIFORM_FV(3)
DEF_UNIFORM_FV(4)

#define DEF_UNIFORM_IV(N) \
static JSValueRef wgl_uniform##N##iv(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) { \
    (void)fn; (void)e; \
    if (ac < 2) return JSValueMakeUndefined(ctx); \
    GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); \
    if (loc < 0) return JSValueMakeUndefined(ctx); \
    size_t off = ac >= 3 ? (size_t)jsgl_to_u32(ctx, av[2]) : 0; \
    size_t len = ac >= 4 ? (size_t)jsgl_to_u32(ctx, av[3]) : 0; \
    const int32_t *p = NULL; int32_t *own = NULL; size_t cnt = 0; \
    if (extract_i32_array(ctx, av[1], off, len, &p, &own, &cnt) && cnt >= (N)) \
        glUniform##N##iv(loc, (GLsizei)(cnt / (N)), p); \
    free(own); \
    return JSValueMakeUndefined(ctx); \
}
DEF_UNIFORM_IV(1)
DEF_UNIFORM_IV(2)
DEF_UNIFORM_IV(3)
DEF_UNIFORM_IV(4)

#define DEF_UNIFORM_MAT(N, S) \
static JSValueRef wgl_uniform_mat##N##fv(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) { \
    (void)fn; (void)e; \
    if (ac < 3) return JSValueMakeUndefined(ctx); \
    GLint loc = unwrap_loc_checked(ctx, JSObjectGetPrivate(th), av[0]); \
    if (loc < 0) return JSValueMakeUndefined(ctx); \
    GLboolean tr = jsgl_to_bool(ctx, av[1]); \
    size_t off = ac >= 4 ? (size_t)jsgl_to_u32(ctx, av[3]) : 0; \
    size_t len = ac >= 5 ? (size_t)jsgl_to_u32(ctx, av[4]) : 0; \
    const float *p = NULL; float *own = NULL; size_t cnt = 0; \
    if (extract_f32_array(ctx, av[2], off, len, &p, &own, &cnt) && cnt >= (S)) \
        glUniformMatrix##N##fv(loc, (GLsizei)(cnt / (S)), tr, p); \
    free(own); \
    return JSValueMakeUndefined(ctx); \
}
DEF_UNIFORM_MAT(2, 4)
DEF_UNIFORM_MAT(3, 9)
DEF_UNIFORM_MAT(4, 16)

/* ---- Textures (including Cairo Canvas2D upload + UNPACK_FLIP_Y_WEBGL) ---- */

static void convert_cairo_row_bgra_to_rgba(const uint8_t *row, uint8_t *out, int w, bool premultiply) {
    for (int x = 0; x < w; x++) {
        uint8_t b = row[x * 4 + 0];
        uint8_t g = row[x * 4 + 1];
        uint8_t r = row[x * 4 + 2];
        uint8_t a = row[x * 4 + 3];
        if (!premultiply && a > 0 && a < 255) {
            r = (uint8_t)((r * 255u + a / 2u) / a);
            g = (uint8_t)((g * 255u + a / 2u) / a);
            b = (uint8_t)((b * 255u + a / 2u) / a);
        }
        out[x * 4 + 0] = r;
        out[x * 4 + 1] = g;
        out[x * 4 + 2] = b;
        out[x * 4 + 3] = a;
    }
}

static uint8_t *convert_cairo_bgra_to_rgba(const uint8_t *src, int w, int h, int stride,
                                           bool flip_y, bool premultiply) {
    uint8_t *dst = malloc((size_t)w * (size_t)h * 4);
    if (!dst) return NULL;
    for (int y = 0; y < h; y++) {
        int sy = flip_y ? (h - 1 - y) : y;
        convert_cairo_row_bgra_to_rgba(src + (size_t)sy * (size_t)stride,
                                       dst + (size_t)y * (size_t)w * 4, w, premultiply);
    }
    return dst;
}

/* Strip-streamed Cairo BGRA->RGBA upload using a fixed 64 KiB static scratch buffer (0 heap spike!). */
static void upload_cairo_sub_image2d(JsglGlContext *g, GLenum target, GLint level,
                                     GLint xoff, GLint yoff, GLenum format, GLenum type,
                                     const uint8_t *bgra, int cw, int ch, int stride) {
    if (type != GL_UNSIGNED_BYTE || (format != GL_RGBA && format != GL_RGB)) {
        wgl_record_error(g, GL_INVALID_OPERATION);
        return;
    }
    static uint8_t strip_buf[65536];
    int dst_bpp = (format == GL_RGB) ? 3 : 4;
    int row_bytes = cw * dst_bpp;
    if (row_bytes <= 0) return;
    GLint prev_pbo = 0;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &prev_pbo);
    if (prev_pbo != 0) glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (row_bytes > (int)sizeof(strip_buf)) {
        uint8_t *rgba = convert_cairo_bgra_to_rgba(bgra, cw, ch, stride, g->unpack_flip_y, g->unpack_premultiply_alpha);
        if (rgba) {
            if (format == GL_RGB) {
                for (size_t i = 0; i < (size_t)cw * (size_t)ch; i++) {
                    rgba[i * 3 + 0] = rgba[i * 4 + 0];
                    rgba[i * 3 + 1] = rgba[i * 4 + 1];
                    rgba[i * 3 + 2] = rgba[i * 4 + 2];
                }
            }
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexSubImage2D(target, level, xoff, yoff, cw, ch, format, type, rgba);
            glPixelStorei(GL_UNPACK_ALIGNMENT, g->unpack_alignment);
            free(rgba);
        }
        if (prev_pbo != 0) glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)prev_pbo);
        return;
    }
    int strip_h = (int)sizeof(strip_buf) / row_bytes;
    if (strip_h < 1) strip_h = 1;
    if (strip_h > ch) strip_h = ch;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int y = 0; y < ch; y += strip_h) {
        int chunk = (y + strip_h <= ch) ? strip_h : (ch - y);
        for (int dy = 0; dy < chunk; dy++) {
            int dst_y = y + dy;
            int sy = g->unpack_flip_y ? (ch - 1 - dst_y) : dst_y;
            const uint8_t *srow = bgra + (size_t)sy * (size_t)stride;
            uint8_t *drow = strip_buf + (size_t)dy * (size_t)row_bytes;
            if (format == GL_RGBA) {
                convert_cairo_row_bgra_to_rgba(srow, drow, cw, g->unpack_premultiply_alpha);
            } else {
                for (int x = 0; x < cw; x++) {
                    uint8_t b = srow[x * 4 + 0], gg = srow[x * 4 + 1], r = srow[x * 4 + 2], a = srow[x * 4 + 3];
                    if (!g->unpack_premultiply_alpha && a > 0 && a < 255) {
                        r = (uint8_t)((r * 255u + a / 2u) / a);
                        gg = (uint8_t)((gg * 255u + a / 2u) / a);
                        b = (uint8_t)((b * 255u + a / 2u) / a);
                    }
                    drow[x * 3 + 0] = r; drow[x * 3 + 1] = gg; drow[x * 3 + 2] = b;
                }
            }
        }
        glTexSubImage2D(target, level, xoff, yoff + y, cw, chunk, format, type, strip_buf);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, g->unpack_alignment);
    if (prev_pbo != 0) glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)prev_pbo);
}

/* Flip tightly packed output using source unpack_alignment stride (upload with UNPACK_ALIGNMENT=1). */
static uint8_t *flip_rows_copy_strided(const uint8_t *src, int w, int h, size_t bpp, int unpack_alignment) {
    size_t row_bytes = (size_t)w * bpp;
    size_t align = (unpack_alignment == 2 || unpack_alignment == 4 || unpack_alignment == 8) ? (size_t)unpack_alignment : 1;
    size_t src_stride = ((row_bytes + align - 1) / align) * align;
    uint8_t *dst = malloc(row_bytes * (size_t)h);
    if (!dst) return NULL;
    for (int y = 0; y < h; y++) {
        memcpy(dst + (size_t)y * row_bytes, src + (size_t)(h - 1 - y) * src_stride, row_bytes);
    }
    return dst;
}

static JSValueRef wgl_create_texture(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    GLuint id = 0; glGenTextures(1, &id);
    return make_gl_obj(ctx, (int32_t)id, GLOBJ_TEXTURE);
}
static JSValueRef wgl_delete_texture(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) { GLuint id = unwrap_for_delete(ctx, av[0], GLOBJ_TEXTURE); if (id) glDeleteTextures(1, &id); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_active_texture(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glActiveTexture((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_texture(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glBindTexture((GLenum)jsgl_to_u32(ctx, av[0]), unwrap_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_tex_parameteri(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3) glTexParameteri((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]), jsgl_to_i32(ctx, av[2]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_tex_parameterf(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 3) glTexParameterf((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]), (GLfloat)jsgl_to_f64(ctx, av[2], 0));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_generate_mipmap(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glGenerateMipmap((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_tex_storage2d(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 5) glTexStorage2D((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), (GLenum)jsgl_to_u32(ctx, av[2]),
                                jsgl_to_i32(ctx, av[3]), jsgl_to_i32(ctx, av[4]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_tex_storage3d(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 6) glTexStorage3D((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), (GLenum)jsgl_to_u32(ctx, av[2]),
                                jsgl_to_i32(ctx, av[3]), jsgl_to_i32(ctx, av[4]), jsgl_to_i32(ctx, av[5]));
    return JSValueMakeUndefined(ctx);
}

static JSValueRef wgl_tex_image2d(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (!g || ac < 6) return JSValueMakeUndefined(ctx);
    GLenum target = (GLenum)jsgl_to_u32(ctx, av[0]);
    GLint level = jsgl_to_i32(ctx, av[1]);
    GLint internalformat = jsgl_to_i32(ctx, av[2]);

    /* 6-arg Canvas / ImageData overload: (target, level, internalformat, format, type, source) */
    if (ac == 6) {
        GLenum format = (GLenum)jsgl_to_u32(ctx, av[3]);
        GLenum type = normalize_gl_type((GLenum)jsgl_to_u32(ctx, av[4]));
        if (JSValueIsObject(ctx, av[5])) {
            JsglCanvas2D *c2d = jsgl_canvas2d_from_canvas_obj(ctx, (JSObjectRef)av[5]);
            if (c2d) {
                int cw = 0, ch = 0, stride = 0;
                const uint8_t *bgra = jsgl_canvas2d_get_bgra(c2d, &cw, &ch, &stride);
                if (bgra && cw > 0 && ch > 0) {
                    glTexImage2D(target, level, internalformat, cw, ch, 0, format, type, NULL);
                    upload_cairo_sub_image2d(g, target, level, 0, 0, format, type, bgra, cw, ch, stride);
                    jsgl_canvas2d_mark_uploaded(c2d, jsgl_host_frame_no());
                }
                return JSValueMakeUndefined(ctx);
            }
        }
        return JSValueMakeUndefined(ctx);
    }

    /* 9 or 10-arg TypedArray / null overload */
    if (ac >= 9) {
        GLsizei w = jsgl_to_i32(ctx, av[3]);
        GLsizei h = jsgl_to_i32(ctx, av[4]);
        GLint border = jsgl_to_i32(ctx, av[5]);
        GLenum format = (GLenum)jsgl_to_u32(ctx, av[6]);
        GLenum type = normalize_gl_type((GLenum)jsgl_to_u32(ctx, av[7]));
        if (internalformat == GL_RGBA && type == GL_HALF_FLOAT) internalformat = GL_RGBA16F;
        else if (internalformat == GL_RGBA && type == GL_FLOAT) internalformat = GL_RGBA32F;

        const void *pixels = NULL;
        uint8_t *flipped = NULL;
        if (!JSValueIsNull(ctx, av[8]) && !JSValueIsUndefined(ctx, av[8])) {
            if (JSValueIsObject(ctx, av[8])) {
                JsglCanvas2D *c2d = jsgl_canvas2d_from_canvas_obj(ctx, (JSObjectRef)av[8]);
                if (c2d) {
                    int cw = 0, ch = 0, stride = 0;
                    const uint8_t *bgra = jsgl_canvas2d_get_bgra(c2d, &cw, &ch, &stride);
                    if (bgra && cw > 0 && ch > 0) {
                        glTexImage2D(target, level, internalformat, cw, ch, border, format, type, NULL);
                        upload_cairo_sub_image2d(g, target, level, 0, 0, format, type, bgra, cw, ch, stride);
                        jsgl_canvas2d_mark_uploaded(c2d, jsgl_host_frame_no());
                        return JSValueMakeUndefined(ctx);
                    }
                }
            }
            size_t bytes = 0;
            JSTypedArrayType tt = kJSTypedArrayTypeNone;
            const uint8_t *raw = jsgl_typed_array_ptr(ctx, av[8], &bytes, &tt);
            if (!raw) {
                wgl_record_error(g, GL_INVALID_OPERATION);
                return JSValueMakeUndefined(ctx);
            }
            size_t off = (ac >= 10) ? (size_t)jsgl_to_u32(ctx, av[9]) * jsgl_typed_elem_size(tt) : 0;
            size_t req = 0;
            if (off > bytes || !wgl_required_bytes(w, h, 1, format, type, g->unpack_alignment, &req) ||
                (bytes - off) < req) {
                wgl_record_error(g, GL_INVALID_OPERATION);
                return JSValueMakeUndefined(ctx);
            }
            pixels = raw + off;
            if (g->unpack_flip_y && w > 0 && h > 1) {
                size_t bpp = wgl_pixel_bpp(format, type);
                flipped = flip_rows_copy_strided(pixels, w, h, bpp, g->unpack_alignment);
                if (flipped) pixels = flipped;
            }
        }
        if (flipped) glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(target, level, internalformat, w, h, border, format, type, pixels);
        if (flipped) glPixelStorei(GL_UNPACK_ALIGNMENT, g->unpack_alignment);
        free(flipped);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef wgl_tex_sub_image2d(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (!g || ac < 7) return JSValueMakeUndefined(ctx);
    GLenum target = (GLenum)jsgl_to_u32(ctx, av[0]);
    GLint level = jsgl_to_i32(ctx, av[1]);
    GLint xoff = jsgl_to_i32(ctx, av[2]);
    GLint yoff = jsgl_to_i32(ctx, av[3]);

    if (ac == 7) {
        GLenum format = (GLenum)jsgl_to_u32(ctx, av[4]);
        GLenum type = normalize_gl_type((GLenum)jsgl_to_u32(ctx, av[5]));
        if (JSValueIsObject(ctx, av[6])) {
            JsglCanvas2D *c2d = jsgl_canvas2d_from_canvas_obj(ctx, (JSObjectRef)av[6]);
            if (c2d) {
                int cw = 0, ch = 0, stride = 0;
                const uint8_t *bgra = jsgl_canvas2d_get_bgra(c2d, &cw, &ch, &stride);
                if (bgra && cw > 0 && ch > 0) {
                    upload_cairo_sub_image2d(g, target, level, xoff, yoff, format, type, bgra, cw, ch, stride);
                    jsgl_canvas2d_mark_uploaded(c2d, jsgl_host_frame_no());
                }
            }
        }
        return JSValueMakeUndefined(ctx);
    }
    if (ac >= 9) {
        GLsizei w = jsgl_to_i32(ctx, av[4]);
        GLsizei h = jsgl_to_i32(ctx, av[5]);
        GLenum format = (GLenum)jsgl_to_u32(ctx, av[6]);
        GLenum type = normalize_gl_type((GLenum)jsgl_to_u32(ctx, av[7]));
        if (JSValueIsObject(ctx, av[8])) {
            JsglCanvas2D *c2d = jsgl_canvas2d_from_canvas_obj(ctx, (JSObjectRef)av[8]);
            if (c2d) {
                int cw = 0, ch = 0, stride = 0;
                const uint8_t *bgra = jsgl_canvas2d_get_bgra(c2d, &cw, &ch, &stride);
                if (bgra && cw > 0 && ch > 0) {
                    upload_cairo_sub_image2d(g, target, level, xoff, yoff, format, type, bgra, cw, ch, stride);
                    jsgl_canvas2d_mark_uploaded(c2d, jsgl_host_frame_no());
                }
                return JSValueMakeUndefined(ctx);
            }
        }
        size_t bytes = 0;
        JSTypedArrayType tt = kJSTypedArrayTypeNone;
        const uint8_t *raw = jsgl_typed_array_ptr(ctx, av[8], &bytes, &tt);
        if (!raw) {
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        size_t off = (ac >= 10) ? (size_t)jsgl_to_u32(ctx, av[9]) * jsgl_typed_elem_size(tt) : 0;
        size_t req = 0;
        if (off > bytes || !wgl_required_bytes(w, h, 1, format, type, g->unpack_alignment, &req) ||
            (bytes - off) < req) {
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        const void *pixels = raw + off;
        uint8_t *flipped = NULL;
        if (g->unpack_flip_y && w > 0 && h > 1) {
            size_t bpp = wgl_pixel_bpp(format, type);
            flipped = flip_rows_copy_strided(pixels, w, h, bpp, g->unpack_alignment);
            if (flipped) pixels = flipped;
        }
        if (flipped) glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(target, level, xoff, yoff, w, h, format, type, pixels);
        if (flipped) glPixelStorei(GL_UNPACK_ALIGNMENT, g->unpack_alignment);
        free(flipped);
    }
    return JSValueMakeUndefined(ctx);
}

static JSValueRef wgl_tex_image3d(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (!g || ac < 10) return JSValueMakeUndefined(ctx);
    GLenum target = (GLenum)jsgl_to_u32(ctx, av[0]);
    GLint level = jsgl_to_i32(ctx, av[1]);
    GLint internalformat = jsgl_to_i32(ctx, av[2]);
    GLsizei w = jsgl_to_i32(ctx, av[3]);
    GLsizei h = jsgl_to_i32(ctx, av[4]);
    GLsizei d = jsgl_to_i32(ctx, av[5]);
    GLint border = jsgl_to_i32(ctx, av[6]);
    GLenum format = (GLenum)jsgl_to_u32(ctx, av[7]);
    GLenum type = normalize_gl_type((GLenum)jsgl_to_u32(ctx, av[8]));
    const void *pixels = NULL;
    if (!JSValueIsNull(ctx, av[9]) && !JSValueIsUndefined(ctx, av[9])) {
        size_t bytes = 0;
        JSTypedArrayType tt = kJSTypedArrayTypeNone;
        const uint8_t *raw = jsgl_typed_array_ptr(ctx, av[9], &bytes, &tt);
        if (!raw) {
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        size_t off = (ac >= 11) ? (size_t)jsgl_to_u32(ctx, av[10]) * jsgl_typed_elem_size(tt) : 0;
        size_t req = 0;
        if (off > bytes || !wgl_required_bytes(w, h, d, format, type, g->unpack_alignment, &req) ||
            (bytes - off) < req) {
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        pixels = raw + off;
    }
    glTexImage3D(target, level, internalformat, w, h, d, border, format, type, pixels);
    return JSValueMakeUndefined(ctx);
}

/* ---- Framebuffers & Renderbuffers (FBO 0 == wl_egl_window!) ---- */

static JSValueRef wgl_create_fb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    GLuint id = 0; glGenFramebuffers(1, &id);
    return make_gl_obj(ctx, (int32_t)id, GLOBJ_FRAMEBUFFER);
}
static JSValueRef wgl_delete_fb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) { GLuint id = unwrap_for_delete(ctx, av[0], GLOBJ_FRAMEBUFFER); if (id) glDeleteFramebuffers(1, &id); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_fb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 2) {
        GLenum target = (GLenum)jsgl_to_u32(ctx, av[0]);
        GLuint id = 0;
        if (!JSValueIsNull(ctx, av[1]) && !JSValueIsUndefined(ctx, av[1])) {
            if (!JSValueIsObjectOfClass(ctx, av[1], g_gl_obj_cls)) {
                wgl_record_error(g, GL_INVALID_OPERATION);
                return JSValueMakeUndefined(ctx);
            }
            JsglGlObj *o = JSObjectGetPrivate((JSObjectRef)av[1]);
            if (!o || o->kind != GLOBJ_FRAMEBUFFER || o->id <= 0) {
                /* Reject deleted/mismatched FBO so it never silently binds FBO 0 (live screen)! */
                wgl_record_error(g, GL_INVALID_OPERATION);
                return JSValueMakeUndefined(ctx);
            }
            id = (GLuint)o->id;
        }
        if (g && (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER)) g->draw_fbo = id;
        glBindFramebuffer(target, id);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_fb_texture2d(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 5) glFramebufferTexture2D((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]),
                                      (GLenum)jsgl_to_u32(ctx, av[2]), unwrap_u32(ctx, av[3]), jsgl_to_i32(ctx, av[4]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_fb_renderbuffer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) glFramebufferRenderbuffer((GLenum)jsgl_to_u32(ctx, av[0]), (GLenum)jsgl_to_u32(ctx, av[1]),
                                           (GLenum)jsgl_to_u32(ctx, av[2]), unwrap_u32(ctx, av[3]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_check_fb_status(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    GLenum t = ac >= 1 ? (GLenum)jsgl_to_u32(ctx, av[0]) : GL_FRAMEBUFFER;
    return JSValueMakeNumber(ctx, (double)glCheckFramebufferStatus(t));
}
static JSValueRef wgl_create_rb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)ac; (void)av; (void)e;
    GLuint id = 0; glGenRenderbuffers(1, &id);
    return make_gl_obj(ctx, (int32_t)id, GLOBJ_RENDERBUFFER);
}
static JSValueRef wgl_delete_rb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) { GLuint id = unwrap_for_delete(ctx, av[0], GLOBJ_RENDERBUFFER); if (id) glDeleteRenderbuffers(1, &id); }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_bind_rb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2) glBindRenderbuffer((GLenum)jsgl_to_u32(ctx, av[0]), unwrap_u32(ctx, av[1]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_rb_storage(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 4) {
        GLenum fmt = (GLenum)jsgl_to_u32(ctx, av[1]);
        if (fmt == GL_DEPTH_STENCIL) fmt = GL_DEPTH24_STENCIL8;
        glRenderbufferStorage((GLenum)jsgl_to_u32(ctx, av[0]), fmt, jsgl_to_i32(ctx, av[2]), jsgl_to_i32(ctx, av[3]));
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_rb_storage_ms(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 5) {
        GLenum fmt = (GLenum)jsgl_to_u32(ctx, av[2]);
        if (fmt == GL_DEPTH_STENCIL) fmt = GL_DEPTH24_STENCIL8;
        glRenderbufferStorageMultisample((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), fmt,
                                         jsgl_to_i32(ctx, av[3]), jsgl_to_i32(ctx, av[4]));
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_blit_fb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 10) {
        glBlitFramebuffer(jsgl_to_i32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2]), jsgl_to_i32(ctx, av[3]),
                          jsgl_to_i32(ctx, av[4]), jsgl_to_i32(ctx, av[5]), jsgl_to_i32(ctx, av[6]), jsgl_to_i32(ctx, av[7]),
                          (GLbitfield)jsgl_to_u32(ctx, av[8]), (GLenum)jsgl_to_u32(ctx, av[9]));
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_draw_buffers(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1 && JSValueIsObject(ctx, av[0])) {
        JSObjectRef arr = (JSObjectRef)av[0];
        size_t n = (size_t)jsgl_to_u32(ctx, jsgl_get_prop(ctx, arr, "length"));
        if (n > 16) n = 16;
        GLenum bufs[16];
        for (size_t i = 0; i < n; i++) bufs[i] = (GLenum)jsgl_to_u32(ctx, JSObjectGetPropertyAtIndex(ctx, arr, (unsigned)i, NULL));
        glDrawBuffers((GLsizei)n, bufs);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_invalidate_fb(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 2 && JSValueIsObject(ctx, av[1])) {
        JSObjectRef arr = (JSObjectRef)av[1];
        size_t n = (size_t)jsgl_to_u32(ctx, jsgl_get_prop(ctx, arr, "length"));
        if (n > 16) n = 16;
        GLenum bufs[16];
        for (size_t i = 0; i < n; i++) bufs[i] = (GLenum)jsgl_to_u32(ctx, JSObjectGetPropertyAtIndex(ctx, arr, (unsigned)i, NULL));
        glInvalidateFramebuffer((GLenum)jsgl_to_u32(ctx, av[0]), (GLsizei)n, bufs);
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_read_buffer(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)th; (void)e;
    if (ac >= 1) glReadBuffer((GLenum)jsgl_to_u32(ctx, av[0]));
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_clear_bufferfv(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 3) {
        GLenum buf = (GLenum)jsgl_to_u32(ctx, av[0]);
        size_t need = (buf == GL_COLOR) ? 4 : 1;
        const float *p = NULL; float *own = NULL; size_t cnt = 0;
        size_t off = ac >= 4 ? (size_t)jsgl_to_u32(ctx, av[3]) : 0;
        if (extract_f32_array(ctx, av[2], off, 0, &p, &own, &cnt) && cnt >= need)
            glClearBufferfv(buf, jsgl_to_i32(ctx, av[1]), p);
        else
            wgl_record_error(g, GL_INVALID_VALUE);
        free(own);
    }
    return JSValueMakeUndefined(ctx);
}

/* ---- Draw Calls ---- */

static JSValueRef wgl_draw_arrays(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 3) {
        glDrawArrays((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2]));
        if (g) g->draw_calls++;
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_draw_elements(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 4) {
        double off_d = jsgl_to_f64(ctx, av[3], -1.0);
        GLint ebo = 0;
        glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ebo);
        if (ebo == 0 || !isfinite(off_d) || off_d < 0.0) {
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        glDrawElements((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), (GLenum)jsgl_to_u32(ctx, av[2]),
                       (const void *)(uintptr_t)(int64_t)off_d);
        if (g) g->draw_calls++;
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_draw_arrays_instanced(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 4) {
        glDrawArraysInstanced((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), jsgl_to_i32(ctx, av[2]), jsgl_to_i32(ctx, av[3]));
        if (g) g->draw_calls++;
    }
    return JSValueMakeUndefined(ctx);
}
static JSValueRef wgl_draw_elements_instanced(JSContextRef ctx, JSObjectRef fn, JSObjectRef th, size_t ac, const JSValueRef av[], JSValueRef *e) {
    (void)fn; (void)e;
    JsglGlContext *g = JSObjectGetPrivate(th);
    if (ac >= 5) {
        double off_d = jsgl_to_f64(ctx, av[3], -1.0);
        GLint ebo = 0;
        glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ebo);
        if (ebo == 0 || !isfinite(off_d) || off_d < 0.0) {
            wgl_record_error(g, GL_INVALID_OPERATION);
            return JSValueMakeUndefined(ctx);
        }
        glDrawElementsInstanced((GLenum)jsgl_to_u32(ctx, av[0]), jsgl_to_i32(ctx, av[1]), (GLenum)jsgl_to_u32(ctx, av[2]),
                                (const void *)(uintptr_t)(int64_t)off_d, jsgl_to_i32(ctx, av[4]));
        if (g) g->draw_calls++;
    }
    return JSValueMakeUndefined(ctx);
}

static JSStaticFunction g_wgl_fns[] = {
    { "getContextAttributes", wgl_get_context_attributes, 0 },
    { "isContextLost", wgl_is_context_lost, 0 },
    { "getError", wgl_get_error, 0 },
    { "getExtension", wgl_get_extension, 0 },
    { "getSupportedExtensions", wgl_get_supported_extensions, 0 },
    { "getParameter", wgl_get_parameter, 0 },
    { "getShaderPrecisionFormat", wgl_get_shader_precision_format, 0 },
    { "viewport", wgl_viewport, 0 },
    { "scissor", wgl_scissor, 0 },
    { "enable", wgl_enable, 0 },
    { "disable", wgl_disable, 0 },
    { "clearColor", wgl_clear_color, 0 },
    { "clearDepth", wgl_clear_depth, 0 },
    { "clearStencil", wgl_clear_stencil, 0 },
    { "clear", wgl_clear, 0 },
    { "colorMask", wgl_color_mask, 0 },
    { "depthMask", wgl_depth_mask, 0 },
    { "depthFunc", wgl_depth_func, 0 },
    { "depthRange", wgl_depth_range, 0 },
    { "stencilMask", wgl_stencil_mask, 0 },
    { "stencilMaskSeparate", wgl_stencil_mask_separate, 0 },
    { "stencilFunc", wgl_stencil_func, 0 },
    { "stencilFuncSeparate", wgl_stencil_func_separate, 0 },
    { "stencilOp", wgl_stencil_op, 0 },
    { "stencilOpSeparate", wgl_stencil_op_separate, 0 },
    { "blendFunc", wgl_blend_func, 0 },
    { "blendFuncSeparate", wgl_blend_func_separate, 0 },
    { "blendEquation", wgl_blend_equation, 0 },
    { "blendEquationSeparate", wgl_blend_equation_separate, 0 },
    { "blendColor", wgl_blend_color, 0 },
    { "frontFace", wgl_front_face, 0 },
    { "cullFace", wgl_cull_face, 0 },
    { "lineWidth", wgl_line_width, 0 },
    { "polygonOffset", wgl_polygon_offset, 0 },
    { "pixelStorei", wgl_pixel_storei, 0 },
    { "flush", wgl_flush, 0 },
    { "finish", wgl_finish, 0 },
    { "createBuffer", wgl_create_buffer, 0 },
    { "deleteBuffer", wgl_delete_buffer, 0 },
    { "bindBuffer", wgl_bind_buffer, 0 },
    { "bindBufferBase", wgl_bind_buffer_base, 0 },
    { "bindBufferRange", wgl_bind_buffer_range, 0 },
    { "bufferData", wgl_buffer_data, 0 },
    { "bufferSubData", wgl_buffer_sub_data, 0 },
    { "createVertexArray", wgl_create_vao, 0 },
    { "deleteVertexArray", wgl_delete_vao, 0 },
    { "bindVertexArray", wgl_bind_vao, 0 },
    { "enableVertexAttribArray", wgl_enable_vertex_attrib, 0 },
    { "disableVertexAttribArray", wgl_disable_vertex_attrib, 0 },
    { "vertexAttribPointer", wgl_vertex_attrib_pointer, 0 },
    { "vertexAttribIPointer", wgl_vertex_attrib_ipointer, 0 },
    { "vertexAttribDivisor", wgl_vertex_attrib_divisor, 0 },
    { "vertexAttrib4f", wgl_vertex_attrib4f, 0 },
    { "vertexAttrib4fv", wgl_vertex_attrib4fv, 0 },
    { "createShader", wgl_create_shader, 0 },
    { "deleteShader", wgl_delete_shader, 0 },
    { "shaderSource", wgl_shader_source, 0 },
    { "compileShader", wgl_compile_shader, 0 },
    { "getShaderParameter", wgl_get_shader_parameter, 0 },
    { "getShaderInfoLog", wgl_get_shader_info_log, 0 },
    { "createProgram", wgl_create_program, 0 },
    { "deleteProgram", wgl_delete_program, 0 },
    { "attachShader", wgl_attach_shader, 0 },
    { "detachShader", wgl_detach_shader, 0 },
    { "linkProgram", wgl_link_program, 0 },
    { "useProgram", wgl_use_program, 0 },
    { "validateProgram", wgl_validate_program, 0 },
    { "bindAttribLocation", wgl_bind_attrib_location, 0 },
    { "getProgramParameter", wgl_get_program_parameter, 0 },
    { "getProgramInfoLog", wgl_get_program_info_log, 0 },
    { "getAttribLocation", wgl_get_attrib_location, 0 },
    { "getUniformLocation", wgl_get_uniform_location, 0 },
    { "getUniformBlockIndex", wgl_get_uniform_block_index, 0 },
    { "uniformBlockBinding", wgl_uniform_block_binding, 0 },
    { "getActiveAttrib", wgl_get_active_attrib, 0 },
    { "getActiveUniform", wgl_get_active_uniform, 0 },
    { "uniform1i", wgl_uniform1i, 0 },
    { "uniform2i", wgl_uniform2i, 0 },
    { "uniform3i", wgl_uniform3i, 0 },
    { "uniform4i", wgl_uniform4i, 0 },
    { "uniform1ui", wgl_uniform1ui, 0 },
    { "uniform1f", wgl_uniform1f, 0 },
    { "uniform2f", wgl_uniform2f, 0 },
    { "uniform3f", wgl_uniform3f, 0 },
    { "uniform4f", wgl_uniform4f, 0 },
    { "uniform1fv", wgl_uniform1fv, 0 },
    { "uniform2fv", wgl_uniform2fv, 0 },
    { "uniform3fv", wgl_uniform3fv, 0 },
    { "uniform4fv", wgl_uniform4fv, 0 },
    { "uniform1iv", wgl_uniform1iv, 0 },
    { "uniform2iv", wgl_uniform2iv, 0 },
    { "uniform3iv", wgl_uniform3iv, 0 },
    { "uniform4iv", wgl_uniform4iv, 0 },
    { "uniformMatrix2fv", wgl_uniform_mat2fv, 0 },
    { "uniformMatrix3fv", wgl_uniform_mat3fv, 0 },
    { "uniformMatrix4fv", wgl_uniform_mat4fv, 0 },
    { "createTexture", wgl_create_texture, 0 },
    { "deleteTexture", wgl_delete_texture, 0 },
    { "activeTexture", wgl_active_texture, 0 },
    { "bindTexture", wgl_bind_texture, 0 },
    { "texParameteri", wgl_tex_parameteri, 0 },
    { "texParameterf", wgl_tex_parameterf, 0 },
    { "generateMipmap", wgl_generate_mipmap, 0 },
    { "texStorage2D", wgl_tex_storage2d, 0 },
    { "texStorage3D", wgl_tex_storage3d, 0 },
    { "texImage2D", wgl_tex_image2d, 0 },
    { "texSubImage2D", wgl_tex_sub_image2d, 0 },
    { "texImage3D", wgl_tex_image3d, 0 },
    { "createFramebuffer", wgl_create_fb, 0 },
    { "deleteFramebuffer", wgl_delete_fb, 0 },
    { "bindFramebuffer", wgl_bind_fb, 0 },
    { "framebufferTexture2D", wgl_fb_texture2d, 0 },
    { "framebufferRenderbuffer", wgl_fb_renderbuffer, 0 },
    { "checkFramebufferStatus", wgl_check_fb_status, 0 },
    { "createRenderbuffer", wgl_create_rb, 0 },
    { "deleteRenderbuffer", wgl_delete_rb, 0 },
    { "bindRenderbuffer", wgl_bind_rb, 0 },
    { "renderbufferStorage", wgl_rb_storage, 0 },
    { "renderbufferStorageMultisample", wgl_rb_storage_ms, 0 },
    { "blitFramebuffer", wgl_blit_fb, 0 },
    { "drawBuffers", wgl_draw_buffers, 0 },
    { "invalidateFramebuffer", wgl_invalidate_fb, 0 },
    { "readBuffer", wgl_read_buffer, 0 },
    { "clearBufferfv", wgl_clear_bufferfv, 0 },
    { "drawArrays", wgl_draw_arrays, 0 },
    { "drawElements", wgl_draw_elements, 0 },
    { "drawArraysInstanced", wgl_draw_arrays_instanced, 0 },
    { "drawElementsInstanced", wgl_draw_elements_instanced, 0 },
    { NULL, NULL, 0 }
};

static const struct { const char *name; uint32_t val; } g_wgl_consts[] = {
    { "DEPTH_BUFFER_BIT", GL_DEPTH_BUFFER_BIT }, { "STENCIL_BUFFER_BIT", GL_STENCIL_BUFFER_BIT },
    { "COLOR_BUFFER_BIT", GL_COLOR_BUFFER_BIT }, { "POINTS", GL_POINTS }, { "LINES", GL_LINES },
    { "LINE_LOOP", GL_LINE_LOOP }, { "LINE_STRIP", GL_LINE_STRIP }, { "TRIANGLES", GL_TRIANGLES },
    { "TRIANGLE_STRIP", GL_TRIANGLE_STRIP }, { "TRIANGLE_FAN", GL_TRIANGLE_FAN },
    { "ZERO", 0 }, { "ONE", 1 }, { "SRC_COLOR", GL_SRC_COLOR }, { "ONE_MINUS_SRC_COLOR", GL_ONE_MINUS_SRC_COLOR },
    { "SRC_ALPHA", GL_SRC_ALPHA }, { "ONE_MINUS_SRC_ALPHA", GL_ONE_MINUS_SRC_ALPHA },
    { "DST_ALPHA", GL_DST_ALPHA }, { "ONE_MINUS_DST_ALPHA", GL_ONE_MINUS_DST_ALPHA },
    { "DST_COLOR", GL_DST_COLOR }, { "ONE_MINUS_DST_COLOR", GL_ONE_MINUS_DST_COLOR },
    { "SRC_ALPHA_SATURATE", GL_SRC_ALPHA_SATURATE }, { "CONSTANT_COLOR", GL_CONSTANT_COLOR },
    { "ONE_MINUS_CONSTANT_COLOR", GL_ONE_MINUS_CONSTANT_COLOR }, { "CONSTANT_ALPHA", GL_CONSTANT_ALPHA },
    { "ONE_MINUS_CONSTANT_ALPHA", GL_ONE_MINUS_CONSTANT_ALPHA },
    { "FUNC_ADD", GL_FUNC_ADD }, { "FUNC_SUBTRACT", GL_FUNC_SUBTRACT }, { "FUNC_REVERSE_SUBTRACT", GL_FUNC_REVERSE_SUBTRACT },
    { "MIN", GL_MIN }, { "MAX", GL_MAX },
    { "BLEND", GL_BLEND }, { "CULL_FACE", GL_CULL_FACE }, { "DEPTH_TEST", GL_DEPTH_TEST },
    { "DITHER", GL_DITHER }, { "POLYGON_OFFSET_FILL", GL_POLYGON_OFFSET_FILL },
    { "SAMPLE_ALPHA_TO_COVERAGE", GL_SAMPLE_ALPHA_TO_COVERAGE }, { "SAMPLE_COVERAGE", GL_SAMPLE_COVERAGE },
    { "SCISSOR_TEST", GL_SCISSOR_TEST }, { "STENCIL_TEST", GL_STENCIL_TEST },
    { "FRONT", GL_FRONT }, { "BACK", GL_BACK }, { "FRONT_AND_BACK", GL_FRONT_AND_BACK },
    { "CW", GL_CW }, { "CCW", GL_CCW },
    { "NEVER", GL_NEVER }, { "LESS", GL_LESS }, { "EQUAL", GL_EQUAL }, { "LEQUAL", GL_LEQUAL },
    { "GREATER", GL_GREATER }, { "NOTEQUAL", GL_NOTEQUAL }, { "GEQUAL", GL_GEQUAL }, { "ALWAYS", GL_ALWAYS },
    { "KEEP", GL_KEEP }, { "REPLACE", GL_REPLACE }, { "INCR", GL_INCR }, { "DECR", GL_DECR },
    { "INVERT", GL_INVERT }, { "INCR_WRAP", GL_INCR_WRAP }, { "DECR_WRAP", GL_DECR_WRAP },
    { "BYTE", GL_BYTE }, { "UNSIGNED_BYTE", GL_UNSIGNED_BYTE }, { "SHORT", GL_SHORT },
    { "UNSIGNED_SHORT", GL_UNSIGNED_SHORT }, { "INT", GL_INT }, { "UNSIGNED_INT", GL_UNSIGNED_INT },
    { "FLOAT", GL_FLOAT }, { "HALF_FLOAT", GL_HALF_FLOAT },
    { "UNSIGNED_SHORT_4_4_4_4", GL_UNSIGNED_SHORT_4_4_4_4 }, { "UNSIGNED_SHORT_5_5_5_1", GL_UNSIGNED_SHORT_5_5_5_1 },
    { "UNSIGNED_SHORT_5_6_5", GL_UNSIGNED_SHORT_5_6_5 }, { "UNSIGNED_INT_2_10_10_10_REV", GL_UNSIGNED_INT_2_10_10_10_REV },
    { "UNSIGNED_INT_10F_11F_11F_REV", GL_UNSIGNED_INT_10F_11F_11F_REV },
    { "UNSIGNED_INT_5_9_9_9_REV", GL_UNSIGNED_INT_5_9_9_9_REV }, { "UNSIGNED_INT_24_8", GL_UNSIGNED_INT_24_8 },
    { "FLOAT_32_UNSIGNED_INT_24_8_REV", GL_FLOAT_32_UNSIGNED_INT_24_8_REV },
    { "ARRAY_BUFFER", GL_ARRAY_BUFFER }, { "ELEMENT_ARRAY_BUFFER", GL_ELEMENT_ARRAY_BUFFER },
    { "UNIFORM_BUFFER", GL_UNIFORM_BUFFER }, { "COPY_READ_BUFFER", GL_COPY_READ_BUFFER },
    { "COPY_WRITE_BUFFER", GL_COPY_WRITE_BUFFER }, { "PIXEL_PACK_BUFFER", GL_PIXEL_PACK_BUFFER },
    { "PIXEL_UNPACK_BUFFER", GL_PIXEL_UNPACK_BUFFER },
    { "STATIC_DRAW", GL_STATIC_DRAW }, { "DYNAMIC_DRAW", GL_DYNAMIC_DRAW }, { "STREAM_DRAW", GL_STREAM_DRAW },
    { "STATIC_READ", GL_STATIC_READ }, { "DYNAMIC_READ", GL_DYNAMIC_READ }, { "STREAM_READ", GL_STREAM_READ },
    { "VERTEX_SHADER", GL_VERTEX_SHADER }, { "FRAGMENT_SHADER", GL_FRAGMENT_SHADER },
    { "COMPILE_STATUS", GL_COMPILE_STATUS }, { "LINK_STATUS", GL_LINK_STATUS }, { "VALIDATE_STATUS", GL_VALIDATE_STATUS },
    { "DELETE_STATUS", GL_DELETE_STATUS }, { "ACTIVE_UNIFORMS", GL_ACTIVE_UNIFORMS }, { "ACTIVE_ATTRIBUTES", GL_ACTIVE_ATTRIBUTES },
    { "LOW_FLOAT", GL_LOW_FLOAT }, { "MEDIUM_FLOAT", GL_MEDIUM_FLOAT }, { "HIGH_FLOAT", GL_HIGH_FLOAT },
    { "LOW_INT", GL_LOW_INT }, { "MEDIUM_INT", GL_MEDIUM_INT }, { "HIGH_INT", GL_HIGH_INT },
    { "FLOAT_VEC2", GL_FLOAT_VEC2 }, { "FLOAT_VEC3", GL_FLOAT_VEC3 }, { "FLOAT_VEC4", GL_FLOAT_VEC4 },
    { "INT_VEC2", GL_INT_VEC2 }, { "INT_VEC3", GL_INT_VEC3 }, { "INT_VEC4", GL_INT_VEC4 },
    { "UNSIGNED_INT_VEC2", GL_UNSIGNED_INT_VEC2 }, { "UNSIGNED_INT_VEC3", GL_UNSIGNED_INT_VEC3 }, { "UNSIGNED_INT_VEC4", GL_UNSIGNED_INT_VEC4 },
    { "BOOL", GL_BOOL }, { "BOOL_VEC2", GL_BOOL_VEC2 }, { "BOOL_VEC3", GL_BOOL_VEC3 }, { "BOOL_VEC4", GL_BOOL_VEC4 },
    { "FLOAT_MAT2", GL_FLOAT_MAT2 }, { "FLOAT_MAT3", GL_FLOAT_MAT3 }, { "FLOAT_MAT4", GL_FLOAT_MAT4 },
    { "SAMPLER_2D", GL_SAMPLER_2D }, { "SAMPLER_CUBE", GL_SAMPLER_CUBE }, { "SAMPLER_3D", GL_SAMPLER_3D },
    { "SAMPLER_2D_ARRAY", GL_SAMPLER_2D_ARRAY }, { "SAMPLER_2D_SHADOW", GL_SAMPLER_2D_SHADOW },
    { "INT_SAMPLER_2D", GL_INT_SAMPLER_2D }, { "UNSIGNED_INT_SAMPLER_2D", GL_UNSIGNED_INT_SAMPLER_2D },
    { "TEXTURE_2D", GL_TEXTURE_2D }, { "TEXTURE_CUBE_MAP", GL_TEXTURE_CUBE_MAP },
    { "TEXTURE_3D", GL_TEXTURE_3D }, { "TEXTURE_2D_ARRAY", GL_TEXTURE_2D_ARRAY },
    { "TEXTURE_CUBE_MAP_POSITIVE_X", GL_TEXTURE_CUBE_MAP_POSITIVE_X },
    { "TEXTURE_CUBE_MAP_NEGATIVE_X", GL_TEXTURE_CUBE_MAP_NEGATIVE_X },
    { "TEXTURE_CUBE_MAP_POSITIVE_Y", GL_TEXTURE_CUBE_MAP_POSITIVE_Y },
    { "TEXTURE_CUBE_MAP_NEGATIVE_Y", GL_TEXTURE_CUBE_MAP_NEGATIVE_Y },
    { "TEXTURE_CUBE_MAP_POSITIVE_Z", GL_TEXTURE_CUBE_MAP_POSITIVE_Z },
    { "TEXTURE_CUBE_MAP_NEGATIVE_Z", GL_TEXTURE_CUBE_MAP_NEGATIVE_Z },
    { "TEXTURE0", GL_TEXTURE0 }, { "TEXTURE1", GL_TEXTURE1 }, { "TEXTURE2", GL_TEXTURE2 }, { "TEXTURE3", GL_TEXTURE3 },
    { "TEXTURE_MAG_FILTER", GL_TEXTURE_MAG_FILTER }, { "TEXTURE_MIN_FILTER", GL_TEXTURE_MIN_FILTER },
    { "TEXTURE_WRAP_S", GL_TEXTURE_WRAP_S }, { "TEXTURE_WRAP_T", GL_TEXTURE_WRAP_T }, { "TEXTURE_WRAP_R", GL_TEXTURE_WRAP_R },
    { "TEXTURE_BASE_LEVEL", GL_TEXTURE_BASE_LEVEL }, { "TEXTURE_MAX_LEVEL", GL_TEXTURE_MAX_LEVEL },
    { "TEXTURE_COMPARE_MODE", GL_TEXTURE_COMPARE_MODE }, { "TEXTURE_COMPARE_FUNC", GL_TEXTURE_COMPARE_FUNC },
    { "COMPARE_REF_TO_TEXTURE", GL_COMPARE_REF_TO_TEXTURE },
    { "NEAREST", GL_NEAREST }, { "LINEAR", GL_LINEAR },
    { "NEAREST_MIPMAP_NEAREST", GL_NEAREST_MIPMAP_NEAREST }, { "LINEAR_MIPMAP_NEAREST", GL_LINEAR_MIPMAP_NEAREST },
    { "NEAREST_MIPMAP_LINEAR", GL_NEAREST_MIPMAP_LINEAR }, { "LINEAR_MIPMAP_LINEAR", GL_LINEAR_MIPMAP_LINEAR },
    { "REPEAT", GL_REPEAT }, { "CLAMP_TO_EDGE", GL_CLAMP_TO_EDGE }, { "MIRRORED_REPEAT", GL_MIRRORED_REPEAT },
    { "ALPHA", GL_ALPHA }, { "RGB", GL_RGB }, { "RGBA", GL_RGBA }, { "RED", GL_RED }, { "RG", GL_RG },
    { "LUMINANCE", GL_LUMINANCE }, { "LUMINANCE_ALPHA", GL_LUMINANCE_ALPHA },
    { "RED_INTEGER", GL_RED_INTEGER }, { "RG_INTEGER", GL_RG_INTEGER }, { "RGB_INTEGER", GL_RGB_INTEGER }, { "RGBA_INTEGER", GL_RGBA_INTEGER },
    { "R8", GL_R8 }, { "RG8", GL_RG8 }, { "RGB8", GL_RGB8 }, { "RGBA8", GL_RGBA8 },
    { "SRGB8", GL_SRGB8 }, { "SRGB8_ALPHA8", GL_SRGB8_ALPHA8 },
    { "R16F", GL_R16F }, { "RG16F", GL_RG16F }, { "RGB16F", GL_RGB16F }, { "RGBA16F", GL_RGBA16F },
    { "R32F", GL_R32F }, { "RG32F", GL_RG32F }, { "RGB32F", GL_RGB32F }, { "RGBA32F", GL_RGBA32F },
    { "R11F_G11F_B10F", GL_R11F_G11F_B10F }, { "RGB9_E5", GL_RGB9_E5 },
    { "R8I", GL_R8I }, { "R8UI", GL_R8UI }, { "R16I", GL_R16I }, { "R16UI", GL_R16UI }, { "R32I", GL_R32I }, { "R32UI", GL_R32UI },
    { "RGBA8I", GL_RGBA8I }, { "RGBA8UI", GL_RGBA8UI }, { "RGBA16I", GL_RGBA16I }, { "RGBA16UI", GL_RGBA16UI },
    { "RGBA32I", GL_RGBA32I }, { "RGBA32UI", GL_RGBA32UI },
    { "DEPTH_COMPONENT", GL_DEPTH_COMPONENT }, { "DEPTH_COMPONENT16", GL_DEPTH_COMPONENT16 },
    { "DEPTH_COMPONENT24", GL_DEPTH_COMPONENT24 }, { "DEPTH_COMPONENT32F", GL_DEPTH_COMPONENT32F },
    { "DEPTH_STENCIL", GL_DEPTH_STENCIL }, { "DEPTH24_STENCIL8", GL_DEPTH24_STENCIL8 },
    { "DEPTH32F_STENCIL8", GL_DEPTH32F_STENCIL8 }, { "STENCIL_INDEX8", GL_STENCIL_INDEX8 },
    { "FRAMEBUFFER", GL_FRAMEBUFFER }, { "READ_FRAMEBUFFER", GL_READ_FRAMEBUFFER }, { "DRAW_FRAMEBUFFER", GL_DRAW_FRAMEBUFFER },
    { "RENDERBUFFER", GL_RENDERBUFFER }, { "COLOR_ATTACHMENT0", GL_COLOR_ATTACHMENT0 },
    { "COLOR_ATTACHMENT1", GL_COLOR_ATTACHMENT1 }, { "COLOR_ATTACHMENT2", GL_COLOR_ATTACHMENT2 }, { "COLOR_ATTACHMENT3", GL_COLOR_ATTACHMENT3 },
    { "DEPTH_ATTACHMENT", GL_DEPTH_ATTACHMENT }, { "STENCIL_ATTACHMENT", GL_STENCIL_ATTACHMENT },
    { "DEPTH_STENCIL_ATTACHMENT", GL_DEPTH_STENCIL_ATTACHMENT }, { "FRAMEBUFFER_COMPLETE", GL_FRAMEBUFFER_COMPLETE },
    { "NONE", GL_NONE }, { "BACK", GL_BACK }, { "COLOR", GL_COLOR }, { "DEPTH", GL_DEPTH }, { "STENCIL", GL_STENCIL },
    { "VERSION", GL_VERSION }, { "SHADING_LANGUAGE_VERSION", GL_SHADING_LANGUAGE_VERSION },
    { "VENDOR", GL_VENDOR }, { "RENDERER", GL_RENDERER },
    { "MAX_TEXTURE_SIZE", GL_MAX_TEXTURE_SIZE }, { "MAX_CUBE_MAP_TEXTURE_SIZE", GL_MAX_CUBE_MAP_TEXTURE_SIZE },
    { "MAX_3D_TEXTURE_SIZE", GL_MAX_3D_TEXTURE_SIZE }, { "MAX_ARRAY_TEXTURE_LAYERS", GL_MAX_ARRAY_TEXTURE_LAYERS },
    { "MAX_VERTEX_ATTRIBS", GL_MAX_VERTEX_ATTRIBS }, { "MAX_VERTEX_UNIFORM_VECTORS", GL_MAX_VERTEX_UNIFORM_VECTORS },
    { "MAX_FRAGMENT_UNIFORM_VECTORS", GL_MAX_FRAGMENT_UNIFORM_VECTORS }, { "MAX_VARYING_VECTORS", GL_MAX_VARYING_VECTORS },
    { "MAX_VERTEX_TEXTURE_IMAGE_UNITS", GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS },
    { "MAX_TEXTURE_IMAGE_UNITS", GL_MAX_TEXTURE_IMAGE_UNITS },
    { "MAX_COMBINED_TEXTURE_IMAGE_UNITS", GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS },
    { "MAX_RENDERBUFFER_SIZE", GL_MAX_RENDERBUFFER_SIZE }, { "MAX_VIEWPORT_DIMS", GL_MAX_VIEWPORT_DIMS },
    { "MAX_SAMPLES", GL_MAX_SAMPLES }, { "SAMPLES", GL_SAMPLES }, { "MAX_DRAW_BUFFERS", GL_MAX_DRAW_BUFFERS },
    { "MAX_COLOR_ATTACHMENTS", GL_MAX_COLOR_ATTACHMENTS }, { "MAX_UNIFORM_BUFFER_BINDINGS", GL_MAX_UNIFORM_BUFFER_BINDINGS },
    { "UNIFORM_BUFFER_OFFSET_ALIGNMENT", GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT },
    { "VIEWPORT", GL_VIEWPORT }, { "SCISSOR_BOX", GL_SCISSOR_BOX }, { "COLOR_CLEAR_VALUE", GL_COLOR_CLEAR_VALUE },
    { "ALIASED_LINE_WIDTH_RANGE", GL_ALIASED_LINE_WIDTH_RANGE }, { "ALIASED_POINT_SIZE_RANGE", GL_ALIASED_POINT_SIZE_RANGE },
    { "UNPACK_ALIGNMENT", GL_UNPACK_ALIGNMENT }, { "PACK_ALIGNMENT", GL_PACK_ALIGNMENT },
    { "UNPACK_ROW_LENGTH", GL_UNPACK_ROW_LENGTH }, { "UNPACK_SKIP_ROWS", GL_UNPACK_SKIP_ROWS },
    { "UNPACK_SKIP_PIXELS", GL_UNPACK_SKIP_PIXELS },
    { "UNPACK_FLIP_Y_WEBGL", GL_UNPACK_FLIP_Y_WEBGL },
    { "UNPACK_PREMULTIPLY_ALPHA_WEBGL", GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL },
    { "UNPACK_COLORSPACE_CONVERSION_WEBGL", GL_UNPACK_COLORSPACE_CONVERSION_WEBGL },
    { "BROWSER_DEFAULT_WEBGL", GL_BROWSER_DEFAULT_WEBGL },
    { "CONTEXT_LOST_WEBGL", GL_CONTEXT_LOST_WEBGL },
    { "NO_ERROR", GL_NO_ERROR }, { "INVALID_ENUM", GL_INVALID_ENUM }, { "INVALID_VALUE", GL_INVALID_VALUE },
    { "INVALID_OPERATION", GL_INVALID_OPERATION }, { "OUT_OF_MEMORY", GL_OUT_OF_MEMORY },
    { "INVALID_FRAMEBUFFER_OPERATION", GL_INVALID_FRAMEBUFFER_OPERATION },
};

static JSValueRef gl_ctx_get_prop(JSContextRef ctx, JSObjectRef obj, JSStringRef prop, JSValueRef *exc) {
    (void)exc;
    JsglGlContext *g = JSObjectGetPrivate(obj);
    if (!g) return NULL;
    char name[64];
    JSStringGetUTF8CString(prop, name, sizeof(name));
    if (strcmp(name, "drawingBufferWidth") == 0) return JSValueMakeNumber(ctx, g->width);
    if (strcmp(name, "drawingBufferHeight") == 0) return JSValueMakeNumber(ctx, g->height);
    return NULL;
}

JSObjectRef jsgl_webgl2_create(JSContextRef ctx, int width, int height, JsglGlContext **out_gl) {
    if (!g_gl_obj_cls) {
        JSClassDefinition d = kJSClassDefinitionEmpty;
        d.className = "WebGLObject";
        d.finalize = gl_obj_finalize;
        g_gl_obj_cls = JSClassCreate(&d);
    }
    if (!g_gl_ctx_cls) {
        JSClassDefinition d = kJSClassDefinitionEmpty;
        d.className = "WebGL2RenderingContext";
        d.getProperty = gl_ctx_get_prop;
        d.staticFunctions = g_wgl_fns;
        g_gl_ctx_cls = JSClassCreate(&d);
    }
    JsglGlContext *g = calloc(1, sizeof(*g));
    g->width = width > 0 ? width : 1;
    g->height = height > 0 ? height : 1;
    g->unpack_alignment = 4;
    const char *exts = (const char *)glGetString(GL_EXTENSIONS);
    g->ext_str = strdup(exts ? exts : "");

    JSObjectRef obj = JSObjectMake(ctx, g_gl_ctx_cls, g);
    for (size_t i = 0; i < sizeof(g_wgl_consts) / sizeof(g_wgl_consts[0]); i++) {
        jsgl_set_num(ctx, obj, g_wgl_consts[i].name, (double)g_wgl_consts[i].val);
    }
    if (out_gl) *out_gl = g;
    return obj;
}

void jsgl_webgl2_resize(JsglGlContext *gl, int width, int height) {
    if (!gl) return;
    gl->width = width > 0 ? width : 1;
    gl->height = height > 0 ? height : 1;
}

void jsgl_webgl2_destroy(JsglGlContext *gl) {
    if (!gl) return;
    free(gl->ext_str);
    free(gl);
}

void jsgl_webgl2_set_preview_mask(JsglGlContext *gl, int skew_px) {
    if (gl) gl->skew_px = skew_px;
}

uint64_t jsgl_webgl2_draw_count(JsglGlContext *gl) {
    return gl ? gl->draw_calls : 0;
}

const char *jsgl_webgl2_tripwire_reason(JsglGlContext *gl) {
    return (gl && gl->tripwire_reason[0]) ? gl->tripwire_reason : NULL;
}

/* Pure CPU unit test (zero GL calls — safe on NODE!) */
bool jsgl_webgl2_self_test(void) {
    /* 1. Verify BGRA->RGBA premultiply + Y-flip math */
    uint8_t src[8] = {
        /* row 0: B=10, G=20, R=30, A=255 */ 10, 20, 30, 255,
        /* row 1: B=50, G=100, R=128, A=128 (premultiplied -> unpremul R~255, G~199, B~100) */ 50, 100, 128, 128,
    };
    uint8_t *rgba = convert_cairo_bgra_to_rgba(src, 1, 2, 4, true, false);
    if (!rgba) return false;
    bool ok = (rgba[0] >= 250 && rgba[3] == 128 &&
               rgba[4] == 30 && rgba[5] == 20 && rgba[6] == 10 && rgba[7] == 255);
    free(rgba);
    if (!ok) return false;

    /* 2. Verify wgl_required_bytes alignment, packed bpp, and strided flip */
    size_t req = 0;
    /* 3x2 RGB8 with unpack_alignment=4: row 0 = 9 padded to 12, row 1 = 9 -> 21 bytes */
    if (!wgl_required_bytes(3, 2, 1, GL_RGB, GL_UNSIGNED_BYTE, 4, &req) || req != 21) return false;
    if (wgl_pixel_bpp(GL_RGB, GL_UNSIGNED_SHORT_5_6_5) != 2) return false;
    if (wgl_pixel_bpp(GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV) != 8) return false;
    /* Verify odd-width RGB8 strided flip reads padded row 1 at offset 12, not 9 */
    uint8_t padded_rgb[21] = {0};
    padded_rgb[0] = 1; padded_rgb[1] = 2; padded_rgb[2] = 3;      /* row 0 px 0 */
    padded_rgb[12] = 9; padded_rgb[13] = 8; padded_rgb[14] = 7;   /* row 1 px 0 (aligned to 12!) */
    uint8_t *fl = flip_rows_copy_strided(padded_rgb, 3, 2, 3, 4);
    bool fl_ok = fl && fl[0] == 9 && fl[1] == 8 && fl[2] == 7 && fl[9] == 1 && fl[10] == 2 && fl[11] == 3;
    free(fl);
    if (!fl_ok) return false;
    /* Negative dims must be rejected */
    if (wgl_required_bytes(-1, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, &req)) return false;
    return true;
}
