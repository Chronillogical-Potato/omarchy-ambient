#ifndef OMARCHY_AMBIENT_VDIRECT_EGL_H
#define OMARCHY_AMBIENT_VDIRECT_EGL_H

// Path C of omarchy-ambient-vdirect: the decoded NV12/P010 dmabufs drawn
// with GLES2 into wl_egl_window surfaces, for what Paths A and B cannot show
// (Apple Silicon and other machines without ambient.so or VideoProc, HDR
// outputs without ambient.so, unusual YUV, and the selector's previews).
//
// libEGL.so.1 and libwayland-egl.so.1 are opened with dlopen only when this
// path is chosen, and GLES2 is reached through eglGetProcAddress (libGLESv2
// with dlopen when that comes up short): the binary links none of them, so
// Paths A, B and D never map Mesa.
//
// Planes import as R8 + GR88 (R16 + GR1616 for P010) EGLImages with their
// modifier when EGL_EXT_image_dma_buf_import_modifiers allows it; a driver
// that refuses those gets one NV12 image sampled as GL_TEXTURE_EXTERNAL_OES
// with colour-space and range hints. The shader applies the clip's own
// matrix and range, the cover crop (inside the visible rectangle, so the
// padding rows of 1920x1088 never bleed in), and for previews the slanted
// box of the carousel as a premultiplied alpha mask.

#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define EGL_EGL_PROTOTYPES 0
#define GL_GLES_PROTOTYPES 0
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <wayland-client.h>

#include "vdirect_util.h"

#ifndef EGL_PLATFORM_WAYLAND_KHR
#define EGL_PLATFORM_WAYLAND_KHR 0x31D8
#endif
#ifndef EGL_DRM_RENDER_NODE_FILE_EXT
#define EGL_DRM_RENDER_NODE_FILE_EXT 0x3377
#endif
#ifndef DRM_FORMAT_MOD_INVALID_OM
#define DRM_FORMAT_MOD_INVALID_OM 0x00ffffffffffffffULL
#endif

struct wl_egl_window;

#define OM_VD_EGL_CACHE_MAX 64
#define OM_VD_EGL_HOLDS 4

typedef struct {
    uint32_t fourcc;  // DRMF_NV12 or DRMF_P010
    int w, h;         // the surface's (import) size
    int fd[2];
    uint32_t offset[2], pitch[2];
    uint64_t mod;
} OmVdEglDmabuf;

typedef struct {
    uint32_t key;
    bool used;
    bool external;  // one NV12 image sampled through GL_TEXTURE_EXTERNAL_OES
    uint64_t ino;
    int w, h;
    EGLImageKHR img[2];
    GLuint tex[2];
} OmVdEglImage;

typedef struct {
    void* frame;
    EGLSyncKHR sync;
} OmVdEglHold;

typedef struct {
    struct wl_egl_window* win;
    EGLSurface surf;
    int w, h;
} OmVdEglWin;

typedef struct {
    GLuint prog;
    GLint a_pos, u_y, u_c, u_mat, u_off, u_crop, u_clamp, u_vp, u_skew, u_inset, u_masked;
} OmVdEglProg;

typedef struct OmVdEgl {
    void *lib_egl, *lib_wegl, *lib_gles;
    bool ready;
    // EGL
    PFNEGLGETPROCADDRESSPROC GetProcAddress;
    PFNEGLGETDISPLAYPROC GetDisplay;
    PFNEGLGETPLATFORMDISPLAYPROC GetPlatformDisplay;
    PFNEGLGETPLATFORMDISPLAYEXTPROC GetPlatformDisplayEXT;
    PFNEGLINITIALIZEPROC Initialize;
    PFNEGLTERMINATEPROC Terminate;
    PFNEGLQUERYSTRINGPROC QueryString;
    PFNEGLBINDAPIPROC BindAPI;
    PFNEGLCHOOSECONFIGPROC ChooseConfig;
    PFNEGLCREATECONTEXTPROC CreateContext;
    PFNEGLDESTROYCONTEXTPROC DestroyContext;
    PFNEGLCREATEWINDOWSURFACEPROC CreateWindowSurface;
    PFNEGLDESTROYSURFACEPROC DestroySurface;
    PFNEGLMAKECURRENTPROC MakeCurrent;
    PFNEGLSWAPBUFFERSPROC SwapBuffers;
    PFNEGLSWAPINTERVALPROC SwapInterval;
    PFNEGLGETERRORPROC GetError;
    PFNEGLCREATEIMAGEKHRPROC CreateImageKHR;
    PFNEGLDESTROYIMAGEKHRPROC DestroyImageKHR;
    PFNEGLCREATESYNCKHRPROC CreateSyncKHR;
    PFNEGLDESTROYSYNCKHRPROC DestroySyncKHR;
    PFNEGLCLIENTWAITSYNCKHRPROC ClientWaitSyncKHR;
    PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC SwapBuffersWithDamage;
    PFNEGLQUERYDISPLAYATTRIBEXTPROC QueryDisplayAttribEXT;
    PFNEGLQUERYDEVICESTRINGEXTPROC QueryDeviceStringEXT;
    // wayland-egl
    struct wl_egl_window* (*win_create)(struct wl_surface*, int, int);
    void (*win_destroy)(struct wl_egl_window*);
    void (*win_resize)(struct wl_egl_window*, int, int, int, int);
    // GLES2
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC ImageTargetTexture2DOES;
    PFNGLCREATESHADERPROC CreateShader;
    PFNGLSHADERSOURCEPROC ShaderSource;
    PFNGLCOMPILESHADERPROC CompileShader;
    PFNGLGETSHADERIVPROC GetShaderiv;
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog;
    PFNGLDELETESHADERPROC DeleteShader;
    PFNGLCREATEPROGRAMPROC CreateProgram;
    PFNGLATTACHSHADERPROC AttachShader;
    PFNGLBINDATTRIBLOCATIONPROC BindAttribLocation;
    PFNGLLINKPROGRAMPROC LinkProgram;
    PFNGLGETPROGRAMIVPROC GetProgramiv;
    PFNGLDELETEPROGRAMPROC DeleteProgram;
    PFNGLUSEPROGRAMPROC UseProgram;
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
    PFNGLUNIFORM1IPROC Uniform1i;
    PFNGLUNIFORM1FPROC Uniform1f;
    PFNGLUNIFORM2FPROC Uniform2f;
    PFNGLUNIFORM3FPROC Uniform3f;
    PFNGLUNIFORM4FPROC Uniform4f;
    PFNGLUNIFORMMATRIX3FVPROC UniformMatrix3fv;
    PFNGLGENTEXTURESPROC GenTextures;
    PFNGLDELETETEXTURESPROC DeleteTextures;
    PFNGLBINDTEXTUREPROC BindTexture;
    PFNGLTEXPARAMETERIPROC TexParameteri;
    PFNGLACTIVETEXTUREPROC ActiveTexture;
    PFNGLVIEWPORTPROC Viewport;
    PFNGLCLEARCOLORPROC ClearColor;
    PFNGLCLEARPROC Clear;
    PFNGLDISABLEPROC Disable;
    PFNGLDRAWARRAYSPROC DrawArrays;
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer;
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
    PFNGLGETSTRINGPROC GetString;
    PFNGLGETERRORPROC GetGlError;
    PFNGLFINISHPROC Finish;

    EGLDisplay dpy;
    EGLConfig cfg;
    EGLContext ctx;
    bool alpha;            // the preview's ARGB surfaces
    bool has_modifiers;    // EGL_EXT_image_dma_buf_import_modifiers
    bool has_fence;        // EGL_KHR_fence_sync
    bool has_surfaceless;  // EGL_KHR_surfaceless_context
    bool has_external;     // GL_OES_EGL_image_external
    bool dual_refused;     // R8/GR88 imports failed once: NV12 external from now on
    char vendor[96];
    char node[64];
    OmVdEglProg p2, pext;
    OmVdEglImage cache[OM_VD_EGL_CACHE_MAX];
    int n_cache;
    const void* cache_owner;  // the AVHWFramesContext the cached images belong to
    OmVdEglHold holds[OM_VD_EGL_HOLDS];
    int n_holds;
    EGLSurface last_surf;
} OmVdEgl;

static inline bool om_vd_egl_has_ext(const char* list, const char* ext) {
    if (!list || !ext || !*ext) return false;
    size_t n = strlen(ext);
    for (const char* p = strstr(list, ext); p; p = strstr(p + 1, ext)) {
        bool start = p == list || p[-1] == ' ';
        bool end = p[n] == '\0' || p[n] == ' ';
        if (start && end) return true;
    }
    return false;
}

#define OM_VD_EGL_SYM(lib, field, name)                       \
    do {                                                       \
        *(void**)(&e->field) = dlsym((lib), (name));           \
    } while (0)

static inline void* om_vd_egl_gl_proc(OmVdEgl* e, const char* name) {
    void* p = NULL;
    if (e->GetProcAddress) p = (void*)e->GetProcAddress(name);
    if (!p) {
        if (!e->lib_gles) e->lib_gles = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
        if (e->lib_gles) p = dlsym(e->lib_gles, name);
    }
    return p;
}

// Opens libEGL.so.1 and libwayland-egl.so.1 and finds every entry point.
static inline bool om_vd_egl_load(OmVdEgl* e, char* why, size_t why_sz) {
    if (e->lib_egl) return true;
    e->lib_egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!e->lib_egl) {
        snprintf(why, why_sz, "egl: libEGL.so.1 not available");
        return false;
    }
    e->lib_wegl = dlopen("libwayland-egl.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!e->lib_wegl) {
        snprintf(why, why_sz, "egl: libwayland-egl.so.1 not available");
        return false;
    }
    OM_VD_EGL_SYM(e->lib_egl, GetProcAddress, "eglGetProcAddress");
    OM_VD_EGL_SYM(e->lib_egl, GetDisplay, "eglGetDisplay");
    OM_VD_EGL_SYM(e->lib_egl, GetPlatformDisplay, "eglGetPlatformDisplay");
    OM_VD_EGL_SYM(e->lib_egl, Initialize, "eglInitialize");
    OM_VD_EGL_SYM(e->lib_egl, Terminate, "eglTerminate");
    OM_VD_EGL_SYM(e->lib_egl, QueryString, "eglQueryString");
    OM_VD_EGL_SYM(e->lib_egl, BindAPI, "eglBindAPI");
    OM_VD_EGL_SYM(e->lib_egl, ChooseConfig, "eglChooseConfig");
    OM_VD_EGL_SYM(e->lib_egl, CreateContext, "eglCreateContext");
    OM_VD_EGL_SYM(e->lib_egl, DestroyContext, "eglDestroyContext");
    OM_VD_EGL_SYM(e->lib_egl, CreateWindowSurface, "eglCreateWindowSurface");
    OM_VD_EGL_SYM(e->lib_egl, DestroySurface, "eglDestroySurface");
    OM_VD_EGL_SYM(e->lib_egl, MakeCurrent, "eglMakeCurrent");
    OM_VD_EGL_SYM(e->lib_egl, SwapBuffers, "eglSwapBuffers");
    OM_VD_EGL_SYM(e->lib_egl, SwapInterval, "eglSwapInterval");
    OM_VD_EGL_SYM(e->lib_egl, GetError, "eglGetError");
    OM_VD_EGL_SYM(e->lib_wegl, win_create, "wl_egl_window_create");
    OM_VD_EGL_SYM(e->lib_wegl, win_destroy, "wl_egl_window_destroy");
    OM_VD_EGL_SYM(e->lib_wegl, win_resize, "wl_egl_window_resize");
    if (!e->GetProcAddress || !e->Initialize || !e->QueryString || !e->ChooseConfig || !e->CreateContext ||
        !e->CreateWindowSurface || !e->MakeCurrent || !e->SwapBuffers || !e->win_create || !e->win_destroy ||
        !e->win_resize || !e->BindAPI || !e->DestroySurface) {
        snprintf(why, why_sz, "egl: libEGL or libwayland-egl lacks an entry point");
        return false;
    }
#define GLP(field, name) *(void**)(&e->field) = om_vd_egl_gl_proc(e, name)
    *(void**)(&e->GetPlatformDisplayEXT) = (void*)e->GetProcAddress("eglGetPlatformDisplayEXT");
    *(void**)(&e->CreateImageKHR) = (void*)e->GetProcAddress("eglCreateImageKHR");
    *(void**)(&e->DestroyImageKHR) = (void*)e->GetProcAddress("eglDestroyImageKHR");
    *(void**)(&e->CreateSyncKHR) = (void*)e->GetProcAddress("eglCreateSyncKHR");
    *(void**)(&e->DestroySyncKHR) = (void*)e->GetProcAddress("eglDestroySyncKHR");
    *(void**)(&e->ClientWaitSyncKHR) = (void*)e->GetProcAddress("eglClientWaitSyncKHR");
    *(void**)(&e->SwapBuffersWithDamage) = (void*)e->GetProcAddress("eglSwapBuffersWithDamageKHR");
    if (!e->SwapBuffersWithDamage) *(void**)(&e->SwapBuffersWithDamage) = (void*)e->GetProcAddress("eglSwapBuffersWithDamageEXT");
    *(void**)(&e->QueryDisplayAttribEXT) = (void*)e->GetProcAddress("eglQueryDisplayAttribEXT");
    *(void**)(&e->QueryDeviceStringEXT) = (void*)e->GetProcAddress("eglQueryDeviceStringEXT");
    GLP(ImageTargetTexture2DOES, "glEGLImageTargetTexture2DOES");
    GLP(CreateShader, "glCreateShader");
    GLP(ShaderSource, "glShaderSource");
    GLP(CompileShader, "glCompileShader");
    GLP(GetShaderiv, "glGetShaderiv");
    GLP(GetShaderInfoLog, "glGetShaderInfoLog");
    GLP(DeleteShader, "glDeleteShader");
    GLP(CreateProgram, "glCreateProgram");
    GLP(AttachShader, "glAttachShader");
    GLP(BindAttribLocation, "glBindAttribLocation");
    GLP(LinkProgram, "glLinkProgram");
    GLP(GetProgramiv, "glGetProgramiv");
    GLP(DeleteProgram, "glDeleteProgram");
    GLP(UseProgram, "glUseProgram");
    GLP(GetUniformLocation, "glGetUniformLocation");
    GLP(Uniform1i, "glUniform1i");
    GLP(Uniform1f, "glUniform1f");
    GLP(Uniform2f, "glUniform2f");
    GLP(Uniform3f, "glUniform3f");
    GLP(Uniform4f, "glUniform4f");
    GLP(UniformMatrix3fv, "glUniformMatrix3fv");
    GLP(GenTextures, "glGenTextures");
    GLP(DeleteTextures, "glDeleteTextures");
    GLP(BindTexture, "glBindTexture");
    GLP(TexParameteri, "glTexParameteri");
    GLP(ActiveTexture, "glActiveTexture");
    GLP(Viewport, "glViewport");
    GLP(ClearColor, "glClearColor");
    GLP(Clear, "glClear");
    GLP(Disable, "glDisable");
    GLP(DrawArrays, "glDrawArrays");
    GLP(VertexAttribPointer, "glVertexAttribPointer");
    GLP(EnableVertexAttribArray, "glEnableVertexAttribArray");
    GLP(GetString, "glGetString");
    GLP(GetGlError, "glGetError");
    GLP(Finish, "glFinish");
#undef GLP
    void* need[] = { (void*)e->CreateImageKHR, (void*)e->DestroyImageKHR, (void*)e->ImageTargetTexture2DOES,
                     (void*)e->CreateShader, (void*)e->ShaderSource, (void*)e->CompileShader, (void*)e->GetShaderiv,
                     (void*)e->CreateProgram, (void*)e->AttachShader, (void*)e->BindAttribLocation,
                     (void*)e->LinkProgram, (void*)e->GetProgramiv, (void*)e->UseProgram, (void*)e->GetUniformLocation,
                     (void*)e->Uniform1i, (void*)e->Uniform1f, (void*)e->Uniform2f, (void*)e->Uniform3f,
                     (void*)e->Uniform4f, (void*)e->UniformMatrix3fv, (void*)e->GenTextures, (void*)e->DeleteTextures,
                     (void*)e->BindTexture, (void*)e->TexParameteri, (void*)e->ActiveTexture, (void*)e->Viewport,
                     (void*)e->ClearColor, (void*)e->Clear, (void*)e->Disable, (void*)e->DrawArrays,
                     (void*)e->VertexAttribPointer, (void*)e->EnableVertexAttribArray, (void*)e->GetString,
                     (void*)e->Finish, (void*)e->DeleteShader, (void*)e->DeleteProgram, (void*)e->GetGlError };
    for (size_t i = 0; i < sizeof(need) / sizeof(need[0]); i++) {
        if (!need[i]) {
            snprintf(why, why_sz, "egl: a GLES2 or EGL_KHR_image entry point is missing");
            return false;
        }
    }
    return true;
}

// ------------------------------------------------------------------ Shaders

static const char* const OM_VD_EGL_VS =
    "attribute vec2 a_pos;\n"
    "uniform vec4 u_crop;\n"
    "varying vec2 v_tc;\n"
    "void main() {\n"
    "    vec2 uv = vec2(a_pos.x * 0.5 + 0.5, 0.5 - a_pos.y * 0.5);\n"
    "    v_tc = u_crop.xy + uv * u_crop.zw;\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

// The mask: omarchy-ambient-video's preview shader (om_vd_skew_alpha).
#define OM_VD_EGL_FS_COMMON                                                                                  \
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n" \
    "varying vec2 v_tc;\n"                                                                                   \
    "uniform vec4 u_clamp;\n"                                                                                \
    "uniform vec2 u_vp;\n"                                                                                   \
    "uniform float u_skew;\n"                                                                                \
    "uniform float u_inset;\n"                                                                               \
    "uniform float u_masked;\n"                                                                              \
    "float om_mask() {\n"                                                                                    \
    "    if (u_masked < 0.5) return 1.0;\n"                                                                  \
    "    float y_top = u_vp.y - gl_FragCoord.y;\n"                                                           \
    "    float t = clamp(y_top / max(u_vp.y, 1.0), 0.0, 1.0);\n"                                             \
    "    float k = abs(u_skew);\n"                                                                           \
    "    float l = (u_skew >= 0.0) ? mix(k + u_inset, u_inset, t) : mix(u_inset, k + u_inset, t);\n"         \
    "    float r = (u_skew >= 0.0) ? mix(u_vp.x - u_inset, u_vp.x - k - u_inset, t)\n"                       \
    "                              : mix(u_vp.x - k - u_inset, u_vp.x - u_inset, t);\n"                      \
    "    float mx = smoothstep(l - 0.75, l + 0.75, gl_FragCoord.x) * smoothstep(r + 0.75, r - 0.75, gl_FragCoord.x);\n" \
    "    float my = smoothstep(u_inset - 0.5, u_inset + 0.5, y_top)\n"                                       \
    "             * smoothstep(u_vp.y - u_inset + 0.5, u_vp.y - u_inset - 0.5, y_top);\n"                    \
    "    return mx * my;\n"                                                                                  \
    "}\n"

static const char* const OM_VD_EGL_FS_2PLANE =
    OM_VD_EGL_FS_COMMON
    "uniform sampler2D u_y;\n"
    "uniform sampler2D u_c;\n"
    "uniform mat3 u_mat;\n"
    "uniform vec3 u_off;\n"
    "void main() {\n"
    "    vec2 tc = clamp(v_tc, u_clamp.xy, u_clamp.zw);\n"
    "    vec3 yuv = vec3(texture2D(u_y, tc).r, texture2D(u_c, tc).rg);\n"
    "    vec3 rgb = clamp(u_mat * (yuv - u_off), 0.0, 1.0);\n"
    "    float a = om_mask();\n"
    "    gl_FragColor = vec4(rgb * a, a);\n"
    "}\n";

static const char* const OM_VD_EGL_FS_EXTERNAL =
    "#extension GL_OES_EGL_image_external : require\n" OM_VD_EGL_FS_COMMON
    "uniform samplerExternalOES u_y;\n"
    "void main() {\n"
    "    vec2 tc = clamp(v_tc, u_clamp.xy, u_clamp.zw);\n"
    "    vec3 rgb = texture2D(u_y, tc).rgb;\n"
    "    float a = om_mask();\n"
    "    gl_FragColor = vec4(rgb * a, a);\n"
    "}\n";

static inline GLuint om_vd_egl_shader(OmVdEgl* e, GLenum type, const char* src) {
    GLuint s = e->CreateShader(type);
    if (!s) return 0;
    e->ShaderSource(s, 1, &src, NULL);
    e->CompileShader(s);
    GLint ok = 0;
    e->GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = "";
        if (e->GetShaderInfoLog) e->GetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "omarchy-ambient-vdirect: egl: shader: %s\n", log);
        e->DeleteShader(s);
        return 0;
    }
    return s;
}

static inline bool om_vd_egl_program(OmVdEgl* e, OmVdEglProg* p, const char* fs_src) {
    if (p->prog) return true;
    GLuint vs = om_vd_egl_shader(e, GL_VERTEX_SHADER, OM_VD_EGL_VS);
    GLuint fs = vs ? om_vd_egl_shader(e, GL_FRAGMENT_SHADER, fs_src) : 0;
    if (!vs || !fs) {
        if (vs) e->DeleteShader(vs);
        return false;
    }
    GLuint prog = e->CreateProgram();
    e->AttachShader(prog, vs);
    e->AttachShader(prog, fs);
    e->BindAttribLocation(prog, 0, "a_pos");
    e->LinkProgram(prog);
    e->DeleteShader(vs);
    e->DeleteShader(fs);
    GLint ok = 0;
    e->GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        e->DeleteProgram(prog);
        return false;
    }
    p->prog = prog;
    p->a_pos = 0;
    p->u_y = e->GetUniformLocation(prog, "u_y");
    p->u_c = e->GetUniformLocation(prog, "u_c");
    p->u_mat = e->GetUniformLocation(prog, "u_mat");
    p->u_off = e->GetUniformLocation(prog, "u_off");
    p->u_crop = e->GetUniformLocation(prog, "u_crop");
    p->u_clamp = e->GetUniformLocation(prog, "u_clamp");
    p->u_vp = e->GetUniformLocation(prog, "u_vp");
    p->u_skew = e->GetUniformLocation(prog, "u_skew");
    p->u_inset = e->GetUniformLocation(prog, "u_inset");
    p->u_masked = e->GetUniformLocation(prog, "u_masked");
    return true;
}

// ------------------------------------------------------------------ Display and context

// A display on the compositor's connection, refused on NVIDIA's EGL and on a
// GPU other than the one VAAPI decodes on (when EGL_EXT_device_query names
// it). alpha: ARGB surfaces for the preview's mask.
static inline bool om_vd_egl_init_try(OmVdEgl* e, struct wl_display* wl, const char* va_node, bool alpha, char* why,
                                      size_t why_sz) {
    if (!om_vd_egl_load(e, why, why_sz)) return false;
    e->alpha = alpha;
    if (e->GetPlatformDisplay) e->dpy = e->GetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, wl, NULL);
    if (e->dpy == EGL_NO_DISPLAY && e->GetPlatformDisplayEXT)
        e->dpy = e->GetPlatformDisplayEXT(EGL_PLATFORM_WAYLAND_KHR, wl, NULL);
    if (e->dpy == EGL_NO_DISPLAY && e->GetDisplay) e->dpy = e->GetDisplay((EGLNativeDisplayType)wl);
    EGLint maj = 0, min = 0;
    if (e->dpy == EGL_NO_DISPLAY || !e->Initialize(e->dpy, &maj, &min)) {
        snprintf(why, why_sz, "egl: no EGL display on the Wayland connection");
        e->dpy = EGL_NO_DISPLAY;
        return false;
    }
    const char* vendor = e->QueryString(e->dpy, EGL_VENDOR);
    snprintf(e->vendor, sizeof(e->vendor), "%s", vendor ? vendor : "");
    if (om_vd_egl_vendor_is_nvidia(e->vendor) && !getenv("OMARCHY_AMBIENT_ALLOW_NVIDIA_VAAPI")) {
        snprintf(why, why_sz, "egl: NVIDIA's EGL (%s) is not used here", e->vendor);
        return false;
    }
    const char* exts = e->QueryString(e->dpy, EGL_EXTENSIONS);
    if (!om_vd_egl_has_ext(exts, "EGL_EXT_image_dma_buf_import")) {
        snprintf(why, why_sz, "egl: %s lacks EGL_EXT_image_dma_buf_import", e->vendor);
        return false;
    }
    e->has_modifiers = om_vd_egl_has_ext(exts, "EGL_EXT_image_dma_buf_import_modifiers");
    e->has_fence = om_vd_egl_has_ext(exts, "EGL_KHR_fence_sync") && e->CreateSyncKHR && e->ClientWaitSyncKHR &&
                   e->DestroySyncKHR;
    e->has_surfaceless = om_vd_egl_has_ext(exts, "EGL_KHR_surfaceless_context");
    if (!om_vd_egl_has_ext(exts, "EGL_KHR_swap_buffers_with_damage") &&
        !om_vd_egl_has_ext(exts, "EGL_EXT_swap_buffers_with_damage"))
        e->SwapBuffersWithDamage = NULL;
    // The render node EGL draws on, when the driver tells.
    if (e->QueryDisplayAttribEXT && e->QueryDeviceStringEXT) {
        EGLAttrib dev = 0;
        if (e->QueryDisplayAttribEXT(e->dpy, EGL_DEVICE_EXT, &dev) && dev) {
            const char* n = e->QueryDeviceStringEXT((EGLDeviceEXT)dev, EGL_DRM_RENDER_NODE_FILE_EXT);
            if (n) snprintf(e->node, sizeof(e->node), "%s", n);
        }
        if (e->GetError) e->GetError();  // a driver without the render-node query leaves an error
    }
    if (e->node[0] && va_node && va_node[0]) {
        char a[PATH_MAX], b[PATH_MAX];
        const char* ra = realpath(e->node, a) ? a : e->node;
        const char* rb = realpath(va_node, b) ? b : va_node;
        if (strcmp(ra, rb) != 0) {
            snprintf(why, why_sz, "egl: EGL draws on %s but VAAPI decodes on %s", e->node, va_node);
            return false;
        }
    }
    if (!e->BindAPI(EGL_OPENGL_ES_API)) {
        snprintf(why, why_sz, "egl: no OpenGL ES API");
        return false;
    }
    const EGLint cfg_attr[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                                EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                                EGL_ALPHA_SIZE, alpha ? 8 : 0, EGL_NONE };
    EGLint n = 0;
    if (!e->ChooseConfig(e->dpy, cfg_attr, &e->cfg, 1, &n) || n < 1) {
        snprintf(why, why_sz, "egl: no 8-bit ES2 window config");
        return false;
    }
    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    e->ctx = e->CreateContext(e->dpy, e->cfg, EGL_NO_CONTEXT, ctx_attr);
    if (e->ctx == EGL_NO_CONTEXT) {
        snprintf(why, why_sz, "egl: no ES2 context");
        return false;
    }
    e->ready = true;
    return true;
}

// om_vd_egl_init_try, and on failure the display and context it made go
// again (eglTerminate frees the driver's state). The libraries stay mapped:
// unloading a GL driver mid-process is not safe on every stack, and the
// caller never tries again (Path D from here).
static inline bool om_vd_egl_init(OmVdEgl* e, struct wl_display* wl, const char* va_node, bool alpha, char* why,
                                  size_t why_sz) {
    if (e->ready) return true;
    if (om_vd_egl_init_try(e, wl, va_node, alpha, why, why_sz)) return true;
    if (e->dpy != EGL_NO_DISPLAY) {
        if (e->ctx != EGL_NO_CONTEXT && e->DestroyContext) e->DestroyContext(e->dpy, e->ctx);
        if (e->Terminate) e->Terminate(e->dpy);
    }
    e->ctx = EGL_NO_CONTEXT;
    e->dpy = EGL_NO_DISPLAY;
    e->ready = false;
    return false;
}

// The context current on a window, or on nothing (surfaceless) when there
// is none yet.
static inline bool om_vd_egl_current(OmVdEgl* e, EGLSurface s) {
    if (!e->ready) return false;
    if (s == EGL_NO_SURFACE) {
        if (e->has_surfaceless) return e->MakeCurrent(e->dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, e->ctx);
        if (e->last_surf != EGL_NO_SURFACE) return e->MakeCurrent(e->dpy, e->last_surf, e->last_surf, e->ctx);
        return false;
    }
    e->last_surf = s;
    return e->MakeCurrent(e->dpy, s, s, e->ctx);
}

static inline void om_vd_egl_gl_exts(OmVdEgl* e) {
    const char* gl = (const char*)e->GetString(GL_EXTENSIONS);
    e->has_external = om_vd_egl_has_ext(gl, "GL_OES_EGL_image_external");
}

// ------------------------------------------------------------------ Windows

// A wl_egl_window of bw x bh buffer pixels on the surface, made or resized.
static inline bool om_vd_egl_win_ensure(OmVdEgl* e, OmVdEglWin* w, struct wl_surface* s, int bw, int bh) {
    if (!e->ready || !s || bw <= 0 || bh <= 0) return false;
    if (w->win) {
        if (w->w != bw || w->h != bh) {
            e->win_resize(w->win, bw, bh, 0, 0);
            w->w = bw;
            w->h = bh;
        }
        return true;
    }
    w->win = e->win_create(s, bw, bh);
    if (!w->win) return false;
    w->surf = e->CreateWindowSurface(e->dpy, e->cfg, (EGLNativeWindowType)w->win, NULL);
    if (w->surf == EGL_NO_SURFACE) {
        e->win_destroy(w->win);
        w->win = NULL;
        return false;
    }
    w->w = bw;
    w->h = bh;
    if (om_vd_egl_current(e, w->surf) && e->SwapInterval) e->SwapInterval(e->dpy, 0);  // frame callbacks pace us
    return true;
}

static inline void om_vd_egl_win_destroy(OmVdEgl* e, OmVdEglWin* w) {
    if (w->surf != EGL_NO_SURFACE && e->ready) {
        if (e->last_surf == w->surf) {
            e->MakeCurrent(e->dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            e->last_surf = EGL_NO_SURFACE;
        }
        e->DestroySurface(e->dpy, w->surf);
    }
    if (w->win && e->win_destroy) e->win_destroy(w->win);
    memset(w, 0, sizeof(*w));
    w->surf = EGL_NO_SURFACE;
}

// ------------------------------------------------------------------ Images

static inline void om_vd_egl_image_free(OmVdEgl* e, OmVdEglImage* im) {
    for (int i = 0; i < 2; i++) {
        if (im->tex[i]) e->DeleteTextures(1, &im->tex[i]);
        if (im->img[i] != EGL_NO_IMAGE_KHR && im->img[i]) e->DestroyImageKHR(e->dpy, im->img[i]);
        im->tex[i] = 0;
        im->img[i] = EGL_NO_IMAGE_KHR;
    }
    im->used = false;
}

// Every cached image goes (a surface pool that was recreated, a loop rewind
// on drivers that re-allocate under the same VASurfaceIDs, an unload).
static inline void om_vd_egl_cache_clear(OmVdEgl* e) {
    if (!e->ready) return;
    bool cur = om_vd_egl_current(e, EGL_NO_SURFACE);
    if (cur && e->Finish) e->Finish();
    for (int i = 0; i < e->n_cache; i++) {
        if (!e->cache[i].used) continue;
        if (cur) {
            om_vd_egl_image_free(e, &e->cache[i]);
        } else {
            // No current context: the images go, the texture names die with the context.
            for (int k = 0; k < 2; k++)
                if (e->cache[i].img[k]) e->DestroyImageKHR(e->dpy, e->cache[i].img[k]);
            memset(&e->cache[i], 0, sizeof(e->cache[i]));
        }
    }
    e->n_cache = 0;
    e->cache_owner = NULL;
}

static inline OmVdEglImage* om_vd_egl_cache_find(OmVdEgl* e, uint32_t key) {
    for (int i = 0; i < e->n_cache; i++)
        if (e->cache[i].used && e->cache[i].key == key) return &e->cache[i];
    return NULL;
}

static inline void om_vd_egl_cache_drop(OmVdEgl* e, uint32_t key) {
    OmVdEglImage* im = om_vd_egl_cache_find(e, key);
    if (im && om_vd_egl_current(e, EGL_NO_SURFACE)) om_vd_egl_image_free(e, im);
}

static inline EGLImageKHR om_vd_egl_plane_image(OmVdEgl* e, uint32_t fourcc, int w, int h, int fd, uint32_t offset,
                                                uint32_t pitch, uint64_t mod) {
    EGLint a[32];
    int n = 0;
    a[n++] = EGL_WIDTH; a[n++] = w;
    a[n++] = EGL_HEIGHT; a[n++] = h;
    a[n++] = EGL_LINUX_DRM_FOURCC_EXT; a[n++] = (EGLint)fourcc;
    a[n++] = EGL_DMA_BUF_PLANE0_FD_EXT; a[n++] = fd;
    a[n++] = EGL_DMA_BUF_PLANE0_OFFSET_EXT; a[n++] = (EGLint)offset;
    a[n++] = EGL_DMA_BUF_PLANE0_PITCH_EXT; a[n++] = (EGLint)pitch;
    if (e->has_modifiers && mod != DRM_FORMAT_MOD_INVALID_OM) {
        a[n++] = EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT; a[n++] = (EGLint)(mod & 0xffffffffu);
        a[n++] = EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT; a[n++] = (EGLint)(mod >> 32);
    }
    a[n++] = EGL_NONE;
    return e->CreateImageKHR(e->dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, a);
}

static inline EGLImageKHR om_vd_egl_nv12_image(OmVdEgl* e, const OmVdEglDmabuf* d, int colorspace, int range) {
    EGLint a[48];
    int n = 0;
    a[n++] = EGL_WIDTH; a[n++] = d->w;
    a[n++] = EGL_HEIGHT; a[n++] = d->h;
    a[n++] = EGL_LINUX_DRM_FOURCC_EXT; a[n++] = (EGLint)d->fourcc;
    const EGLint fdk[2] = { EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE1_FD_EXT };
    const EGLint offk[2] = { EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT };
    const EGLint pk[2] = { EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT };
    const EGLint lok[2] = { EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT };
    const EGLint hik[2] = { EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT };
    for (int i = 0; i < 2; i++) {
        a[n++] = fdk[i]; a[n++] = d->fd[i];
        a[n++] = offk[i]; a[n++] = (EGLint)d->offset[i];
        a[n++] = pk[i]; a[n++] = (EGLint)d->pitch[i];
        if (e->has_modifiers && d->mod != DRM_FORMAT_MOD_INVALID_OM) {
            a[n++] = lok[i]; a[n++] = (EGLint)(d->mod & 0xffffffffu);
            a[n++] = hik[i]; a[n++] = (EGLint)(d->mod >> 32);
        }
    }
    int cs = om_vd_resolve_colorspace(colorspace, d->h);
    a[n++] = EGL_YUV_COLOR_SPACE_HINT_EXT;
    a[n++] = cs == OM_VD_COL_SPC_BT2020_NCL || cs == OM_VD_COL_SPC_BT2020_CL ? EGL_ITU_REC2020_EXT
             : cs == OM_VD_COL_SPC_BT709                                      ? EGL_ITU_REC709_EXT
                                                                               : EGL_ITU_REC601_EXT;
    a[n++] = EGL_SAMPLE_RANGE_HINT_EXT;
    a[n++] = range == OM_VD_COL_RANGE_JPEG ? EGL_YUV_FULL_RANGE_EXT : EGL_YUV_NARROW_RANGE_EXT;
    a[n++] = EGL_NONE;
    return e->CreateImageKHR(e->dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, a);
}

static inline GLuint om_vd_egl_texture(OmVdEgl* e, GLenum target, EGLImageKHR img) {
    GLuint t = 0;
    e->GenTextures(1, &t);
    e->BindTexture(target, t);
    e->TexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    e->TexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    e->TexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    e->TexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    while (e->GetGlError() != GL_NO_ERROR) {
    }
    e->ImageTargetTexture2DOES(target, (GLeglImageOES)img);
    if (e->GetGlError() != GL_NO_ERROR) {
        e->DeleteTextures(1, &t);
        return 0;
    }
    return t;
}

// The image of a decoded surface, imported once per surface (key) and kept
// until the cache is cleared. NULL, with why, when the driver refused it.
static inline OmVdEglImage* om_vd_egl_import(OmVdEgl* e, uint32_t key, const OmVdEglDmabuf* d, uint64_t ino,
                                             int colorspace, int range, char* why, size_t why_sz) {
    OmVdEglImage* hit = om_vd_egl_cache_find(e, key);
    if (hit) return hit;
    if (!om_vd_egl_current(e, EGL_NO_SURFACE)) {
        snprintf(why, why_sz, "egl: no current context for an import");
        return NULL;
    }
    if (!e->p2.prog) om_vd_egl_gl_exts(e);
    OmVdEglImage im;
    memset(&im, 0, sizeof(im));
    im.key = key;
    im.ino = ino;
    im.w = d->w;
    im.h = d->h;
    bool p010 = d->fourcc == DRMF_P010;
    if (!e->dual_refused) {
        int cw = (d->w + 1) / 2, ch = (d->h + 1) / 2;
        im.img[0] = om_vd_egl_plane_image(e, p010 ? DRMF_R16 : DRMF_R8, d->w, d->h, d->fd[0], d->offset[0], d->pitch[0],
                                          d->mod);
        im.img[1] = im.img[0] ? om_vd_egl_plane_image(e, p010 ? DRMF_GR1616 : DRMF_GR88, cw, ch, d->fd[1], d->offset[1],
                                                      d->pitch[1], d->mod)
                              : EGL_NO_IMAGE_KHR;
        if (im.img[0] && im.img[1]) {
            im.tex[0] = om_vd_egl_texture(e, GL_TEXTURE_2D, im.img[0]);
            im.tex[1] = im.tex[0] ? om_vd_egl_texture(e, GL_TEXTURE_2D, im.img[1]) : 0;
        }
        if (!im.tex[0] || !im.tex[1]) {
            om_vd_egl_image_free(e, &im);
            e->dual_refused = true;  // the same answer for every surface of this driver
        }
    }
    if (!im.tex[0] && e->has_external && !p010) {
        im.img[0] = om_vd_egl_nv12_image(e, d, colorspace, range);
        if (im.img[0]) im.tex[0] = om_vd_egl_texture(e, GL_TEXTURE_EXTERNAL_OES, im.img[0]);
        if (!im.tex[0]) om_vd_egl_image_free(e, &im);
        else im.external = true;
    }
    if (!im.tex[0]) {
        snprintf(why, why_sz, "egl: %s refused the %s dmabuf (modifier 0x%016llx, EGL error 0x%x)", e->vendor,
                 p010 ? "P010" : "NV12", (unsigned long long)d->mod, e->GetError ? (unsigned)e->GetError() : 0u);
        return NULL;
    }
    im.used = true;
    for (int i = 0; i < e->n_cache; i++) {
        if (!e->cache[i].used) {
            e->cache[i] = im;
            return &e->cache[i];
        }
    }
    if (e->n_cache >= OM_VD_EGL_CACHE_MAX) {
        om_vd_egl_image_free(e, &im);
        snprintf(why, why_sz, "egl: image cache full");
        return NULL;
    }
    e->cache[e->n_cache] = im;
    return &e->cache[e->n_cache++];
}

// ------------------------------------------------------------------ Drawing

typedef struct {
    OmVdRect visible;   // the picture inside the surface (coded size)
    int colorspace, range;
    bool masked;        // the preview's slanted box
    float skew_px, inset_px;  // in buffer pixels
} OmVdEglDraw;

// Draws a cached image cover-cropped into the window and swaps (which
// attaches and commits the surface). The caller requested its frame
// callback and set its viewport before.
static inline bool om_vd_egl_draw(OmVdEgl* e, OmVdEglWin* w, const OmVdEglImage* im, const OmVdEglDraw* d) {
    if (!e->ready || !w->win || !im || !im->used) return false;
    if (!om_vd_egl_current(e, w->surf)) return false;
    OmVdEglProg* p = im->external ? &e->pext : &e->p2;
    if (!om_vd_egl_program(e, p, im->external ? OM_VD_EGL_FS_EXTERNAL : OM_VD_EGL_FS_2PLANE)) return false;
    e->Viewport(0, 0, w->w, w->h);
    e->Disable(GL_BLEND);
    e->UseProgram(p->prog);
    OmVdRect vis = d->visible;
    OmVdRect c = om_vd_cover_crop((int)vis.x, (int)vis.y, (int)lround(vis.w), (int)lround(vis.h), w->w, w->h);
    double tw = im->w > 0 ? im->w : 1, th = im->h > 0 ? im->h : 1;
    e->Uniform4f(p->u_crop, (float)(c.x / tw), (float)(c.y / th), (float)(c.w / tw), (float)(c.h / th));
    // Half a chroma texel inside the visible picture: padding never blends in.
    e->Uniform4f(p->u_clamp, (float)((vis.x + 1.0) / tw), (float)((vis.y + 1.0) / th),
                 (float)((vis.x + vis.w - 1.0) / tw), (float)((vis.y + vis.h - 1.0) / th));
    e->Uniform2f(p->u_vp, (float)w->w, (float)w->h);
    e->Uniform1f(p->u_skew, d->skew_px);
    e->Uniform1f(p->u_inset, d->inset_px);
    e->Uniform1f(p->u_masked, d->masked ? 1.0f : 0.0f);
    e->ActiveTexture(GL_TEXTURE0);
    e->BindTexture(im->external ? GL_TEXTURE_EXTERNAL_OES : GL_TEXTURE_2D, im->tex[0]);
    e->Uniform1i(p->u_y, 0);
    if (!im->external) {
        e->ActiveTexture(GL_TEXTURE1);
        e->BindTexture(GL_TEXTURE_2D, im->tex[1]);
        e->Uniform1i(p->u_c, 1);
        float m[9], off[3], cm[9];
        om_vd_yuv_matrix(om_vd_resolve_colorspace(d->colorspace, (int)vis.h), d->range, m, off);
        for (int r = 0; r < 3; r++)
            for (int k = 0; k < 3; k++) cm[k * 3 + r] = m[r * 3 + k];  // column-major for GLES2
        e->UniformMatrix3fv(p->u_mat, 1, GL_FALSE, cm);
        e->Uniform3f(p->u_off, off[0], off[1], off[2]);
    }
    if (d->masked) {
        e->ClearColor(0, 0, 0, 0);
        e->Clear(GL_COLOR_BUFFER_BIT);
    }
    static const GLfloat quad[8] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    e->VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    e->EnableVertexAttribArray(0);
    e->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    return true;
}

static inline bool om_vd_egl_swap(OmVdEgl* e, OmVdEglWin* w) {
    if (e->SwapBuffersWithDamage) {
        EGLint rect[4] = { 0, 0, w->w, w->h };
        return e->SwapBuffersWithDamage(e->dpy, w->surf, rect, 1);
    }
    return e->SwapBuffers(e->dpy, w->surf);
}

// ------------------------------------------------------------------ Frame holds

// The decoded frame stays referenced until the GPU has read it: a fence
// after its draws (EGL_KHR_fence_sync), or two newer frames without one.
// release(frame, ud) gives each frame back. The newest one (on screen, for
// redraws on reconfigure and snapshots) stays unless `all`.
static inline void om_vd_egl_reap(OmVdEgl* e, bool all, void (*release)(void*, void*), void* ud) {
    int k = 0, n = e->n_holds;
    for (int i = 0; i < n; i++) {
        OmVdEglHold* h = &e->holds[i];
        if (!all && i == n - 1) {
            e->holds[k++] = *h;
            continue;
        }
        bool done = all;
        if (!done && h->sync && e->has_fence)
            done = e->ClientWaitSyncKHR(e->dpy, h->sync, 0, 0) == EGL_CONDITION_SATISFIED_KHR;
        if (!done && !h->sync) done = e->n_holds - i > 2;
        if (done) {
            if (h->sync && e->has_fence) e->DestroySyncKHR(e->dpy, h->sync);
            if (release) release(h->frame, ud);
        } else {
            e->holds[k++] = *h;
        }
    }
    e->n_holds = k;
}

// After the frame's last draw, before its swap.
static inline void om_vd_egl_hold(OmVdEgl* e, void* frame, void (*release)(void*, void*), void* ud) {
    if (e->n_holds >= OM_VD_EGL_HOLDS) {
        // Out of slots: wait (16 ms at most) for the oldest, then let it go.
        OmVdEglHold* h = &e->holds[0];
        if (h->sync && e->has_fence) {
            e->ClientWaitSyncKHR(e->dpy, h->sync, EGL_SYNC_FLUSH_COMMANDS_BIT_KHR, 16000000);
            e->DestroySyncKHR(e->dpy, h->sync);
        } else if (e->Finish) {
            e->Finish();
        }
        if (release) release(h->frame, ud);
        memmove(&e->holds[0], &e->holds[1], (size_t)(e->n_holds - 1) * sizeof(e->holds[0]));
        e->n_holds--;
    }
    EGLSyncKHR s = e->has_fence ? e->CreateSyncKHR(e->dpy, EGL_SYNC_FENCE_KHR, NULL) : NULL;
    if (s == EGL_NO_SYNC_KHR) s = NULL;
    e->holds[e->n_holds++] = (OmVdEglHold){ frame, s };
}

// The frame drawn last (on screen), or NULL.
static inline void* om_vd_egl_newest(const OmVdEgl* e) {
    return e->n_holds > 0 ? e->holds[e->n_holds - 1].frame : NULL;
}

#endif  // OMARCHY_AMBIENT_VDIRECT_EGL_H
