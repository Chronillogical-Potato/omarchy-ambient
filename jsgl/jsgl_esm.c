#include "jsgl.h"
#include <libxml/HTMLparser.h>
#include <libxml/tree.h>
#include <ctype.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---- Growable string buffer ---- */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

static void sb_init(StrBuf *sb, size_t initial) {
    sb->cap = initial > 64 ? initial : 64;
    sb->data = malloc(sb->cap);
    sb->len = 0;
    if (sb->data) sb->data[0] = '\0';
}

static void sb_reserve(StrBuf *sb, size_t add) {
    if (sb->len + add + 1 <= sb->cap) return;
    size_t ncap = sb->cap ? sb->cap * 2 : 256;
    while (ncap < sb->len + add + 1) ncap *= 2;
    char *p = realloc(sb->data, ncap);
    if (!p) return;
    sb->data = p;
    sb->cap = ncap;
}

static void sb_append_n(StrBuf *sb, const char *s, size_t n) {
    if (!n) return;
    sb_reserve(sb, n);
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static void sb_append(StrBuf *sb, const char *s) {
    if (s) sb_append_n(sb, s, strlen(s));
}

static void sb_append_c(StrBuf *sb, char c) {
    sb_reserve(sb, 1);
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
}

static void sb_append_js_str(StrBuf *sb, const char *s) {
    sb_append_c(sb, '"');
    for (; s && *s; s++) {
        if (*s == '\\' || *s == '"') { sb_append_c(sb, '\\'); sb_append_c(sb, *s); }
        else if (*s == '\n') sb_append(sb, "\\n");
        else if (*s == '\r') sb_append(sb, "\\r");
        else sb_append_c(sb, *s);
    }
    sb_append_c(sb, '"');
}

char *jsgl_read_file_all(const char *path, size_t *out_len) {
    if (out_len) *out_len = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    struct stat st;
    if (fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > 64 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    size_t sz = (size_t)st.st_size;
    char *buf = malloc(sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, sz, f);
    fclose(f);
    buf[got] = '\0';
    if (out_len) *out_len = got;
    return buf;
}

/* ---- Local ES-Module static transformer ---- */

static bool is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '$';
}

static void skip_ws_and_comments(const char *s, size_t len, size_t *pos) {
    while (*pos < len) {
        char c = s[*pos];
        if (isspace((unsigned char)c)) { (*pos)++; continue; }
        if (c == '/' && *pos + 1 < len && s[*pos + 1] == '/') {
            *pos += 2;
            while (*pos < len && s[*pos] != '\n') (*pos)++;
            continue;
        }
        if (c == '/' && *pos + 1 < len && s[*pos + 1] == '*') {
            *pos += 2;
            while (*pos + 1 < len && !(s[*pos] == '*' && s[*pos + 1] == '/')) (*pos)++;
            if (*pos + 1 < len) *pos += 2;
            continue;
        }
        break;
    }
}

static bool match_kw(const char *s, size_t len, size_t pos, const char *kw) {
    size_t klen = strlen(kw);
    if (pos + klen > len) return false;
    if (memcmp(s + pos, kw, klen) != 0) return false;
    if (pos + klen < len && is_ident_char(s[pos + klen])) return false;
    return true;
}

static bool read_quoted(const char *s, size_t len, size_t *pos, char *out, size_t out_sz) {
    skip_ws_and_comments(s, len, pos);
    if (*pos >= len || (s[*pos] != '\'' && s[*pos] != '"')) return false;
    char q = s[(*pos)++];
    size_t j = 0;
    while (*pos < len && s[*pos] != q) {
        if (s[*pos] == '\\' && *pos + 1 < len) (*pos)++;
        if (j + 1 < out_sz) out[j++] = s[*pos];
        (*pos)++;
    }
    if (*pos < len && s[*pos] == q) (*pos)++;
    out[j] = '\0';
    return true;
}

/* Emit named specifiers inside `{ ... }` for:
 * mode 0 = import destructuring (`orig as alias` -> `orig: alias`)
 * mode 1 = local export (`local as exp` -> `exp: local`)
 * mode 2 = re-export from module `__m` (`orig as exp` -> `exp: __m.orig`)
 */
static void emit_specifier_list(StrBuf *out, const char *inner, size_t inner_len, int mode) {
    size_t p = 0;
    bool first = true;
    while (p < inner_len) {
        skip_ws_and_comments(inner, inner_len, &p);
        if (p >= inner_len) break;
        if (inner[p] == ',') { p++; continue; }
        size_t a_start = p;
        while (p < inner_len && is_ident_char(inner[p])) p++;
        size_t a_len = p - a_start;
        if (a_len == 0) { p++; continue; }

        skip_ws_and_comments(inner, inner_len, &p);
        size_t b_start = a_start, b_len = a_len;
        if (match_kw(inner, inner_len, p, "as")) {
            p += 2;
            skip_ws_and_comments(inner, inner_len, &p);
            b_start = p;
            while (p < inner_len && is_ident_char(inner[p])) p++;
            b_len = p - b_start;
        }
        if (!first) sb_append(out, ", ");
        first = false;
        if (mode == 0) {
            sb_append_n(out, inner + a_start, a_len);
            if (b_start != a_start) {
                sb_append(out, ": ");
                sb_append_n(out, inner + b_start, b_len);
            }
        } else if (mode == 1) {
            sb_append_n(out, inner + b_start, b_len);
            sb_append(out, ": ");
            sb_append_n(out, inner + a_start, a_len);
        } else {
            sb_append_n(out, inner + b_start, b_len);
            sb_append(out, ": __m.");
            sb_append_n(out, inner + a_start, a_len);
        }
        skip_ws_and_comments(inner, inner_len, &p);
        if (p < inner_len && inner[p] == ',') p++;
    }
}

char *jsgl_esm_transform(const char *src, size_t src_len, size_t *out_len) {
    StrBuf out, deferred_exports;
    sb_init(&out, src_len + 512);
    sb_init(&deferred_exports, 256);

    sb_append(&out, "(function(__exports, __jsgl_import){\n\"use strict\";\n");

    size_t i = 0;
    bool at_stmt_start = true;
    int tmp_id = 0;

    while (i < src_len) {
        char c = src[i];

        /* Skip line comments */
        if (c == '/' && i + 1 < src_len && src[i + 1] == '/') {
            size_t start = i;
            i += 2;
            while (i < src_len && src[i] != '\n') i++;
            sb_append_n(&out, src + start, i - start);
            continue;
        }
        /* Skip block comments */
        if (c == '/' && i + 1 < src_len && src[i + 1] == '*') {
            size_t start = i;
            i += 2;
            while (i + 1 < src_len && !(src[i] == '*' && src[i + 1] == '/')) i++;
            if (i + 1 < src_len) i += 2;
            sb_append_n(&out, src + start, i - start);
            continue;
        }
        /* Skip quoted strings */
        if (c == '\'' || c == '"' || c == '`') {
            char q = c;
            size_t start = i++;
            int tpl_depth = 0;
            while (i < src_len) {
                if (src[i] == '\\' && i + 1 < src_len) { i += 2; continue; }
                if (q != '`' && src[i] == '\n') { break; }
                if (q == '`' && src[i] == '$' && i + 1 < src_len && src[i + 1] == '{') {
                    tpl_depth++; i += 2; continue;
                }
                if (q == '`' && tpl_depth > 0) {
                    if (src[i] == '{') tpl_depth++;
                    else if (src[i] == '}') tpl_depth--;
                    i++;
                    continue;
                }
                if (src[i] == q) { i++; break; }
                i++;
            }
            sb_append_n(&out, src + start, i - start);
            at_stmt_start = false;
            continue;
        }

        if (at_stmt_start && !isspace((unsigned char)c)) {
            /* Top-level `import ...` */
            if (match_kw(src, src_len, i, "import")) {
                size_t p = i + 6;
                skip_ws_and_comments(src, src_len, &p);
                /* Ignore dynamic `import(...)` or `import.meta` */
                if (p < src_len && src[p] != '(' && src[p] != '.') {
                    char spec[512] = {0};
                    if (src[p] == '\'' || src[p] == '"') {
                        /* import 'spec' */
                        if (read_quoted(src, src_len, &p, spec, sizeof(spec))) {
                            skip_ws_and_comments(src, src_len, &p);
                            if (p < src_len && src[p] == ';') p++;
                            sb_append(&out, "__jsgl_import(");
                            sb_append_js_str(&out, spec);
                            sb_append(&out, ");");
                            i = p;
                            at_stmt_start = true;
                            continue;
                        }
                    } else if (src[p] == '*') {
                        /* import * as NS from 'spec' */
                        p++;
                        skip_ws_and_comments(src, src_len, &p);
                        if (match_kw(src, src_len, p, "as")) {
                            p += 2;
                            skip_ws_and_comments(src, src_len, &p);
                            size_t ns_s = p;
                            while (p < src_len && is_ident_char(src[p])) p++;
                            size_t ns_l = p - ns_s;
                            skip_ws_and_comments(src, src_len, &p);
                            if (match_kw(src, src_len, p, "from")) {
                                p += 4;
                                if (read_quoted(src, src_len, &p, spec, sizeof(spec))) {
                                    skip_ws_and_comments(src, src_len, &p);
                                    if (p < src_len && src[p] == ';') p++;
                                    sb_append(&out, "const ");
                                    sb_append_n(&out, src + ns_s, ns_l);
                                    sb_append(&out, " = __jsgl_import(");
                                    sb_append_js_str(&out, spec);
                                    sb_append(&out, ");");
                                    i = p;
                                    at_stmt_start = true;
                                    continue;
                                }
                            }
                        }
                    } else if (src[p] == '{') {
                        /* import { ... } from 'spec' */
                        size_t b_s = ++p;
                        while (p < src_len && src[p] != '}') p++;
                        size_t b_l = p - b_s;
                        if (p < src_len && src[p] == '}') p++;
                        skip_ws_and_comments(src, src_len, &p);
                        if (match_kw(src, src_len, p, "from")) {
                            p += 4;
                            if (read_quoted(src, src_len, &p, spec, sizeof(spec))) {
                                skip_ws_and_comments(src, src_len, &p);
                                if (p < src_len && src[p] == ';') p++;
                                sb_append(&out, "const { ");
                                emit_specifier_list(&out, src + b_s, b_l, 0);
                                sb_append(&out, " } = __jsgl_import(");
                                sb_append_js_str(&out, spec);
                                sb_append(&out, ");");
                                i = p;
                                at_stmt_start = true;
                                continue;
                            }
                        }
                    } else if (is_ident_char(src[p])) {
                        /* import def [, { ... } | * as ns] from 'spec' */
                        size_t d_s = p;
                        while (p < src_len && is_ident_char(src[p])) p++;
                        size_t d_l = p - d_s;
                        skip_ws_and_comments(src, src_len, &p);
                        size_t b_s = 0, b_l = 0;
                        bool has_named = false;
                        if (p < src_len && src[p] == ',') {
                            p++;
                            skip_ws_and_comments(src, src_len, &p);
                            if (p < src_len && src[p] == '{') {
                                has_named = true;
                                b_s = ++p;
                                while (p < src_len && src[p] != '}') p++;
                                b_l = p - b_s;
                                if (p < src_len && src[p] == '}') p++;
                            }
                        }
                        skip_ws_and_comments(src, src_len, &p);
                        if (match_kw(src, src_len, p, "from")) {
                            p += 4;
                            if (read_quoted(src, src_len, &p, spec, sizeof(spec))) {
                                skip_ws_and_comments(src, src_len, &p);
                                if (p < src_len && src[p] == ';') p++;
                                char tmp[32];
                                snprintf(tmp, sizeof(tmp), "__m%d", ++tmp_id);
                                sb_append(&out, "const ");
                                sb_append(&out, tmp);
                                sb_append(&out, " = __jsgl_import(");
                                sb_append_js_str(&out, spec);
                                sb_append(&out, "), ");
                                sb_append_n(&out, src + d_s, d_l);
                                sb_append(&out, " = ");
                                sb_append(&out, tmp);
                                sb_append(&out, ".default");
                                if (has_named) {
                                    sb_append(&out, ", { ");
                                    emit_specifier_list(&out, src + b_s, b_l, 0);
                                    sb_append(&out, " } = ");
                                    sb_append(&out, tmp);
                                }
                                sb_append(&out, ";");
                                i = p;
                                at_stmt_start = true;
                                continue;
                            }
                        }
                    }
                }
            }

            /* Top-level `export ...` */
            if (match_kw(src, src_len, i, "export")) {
                size_t p = i + 6;
                skip_ws_and_comments(src, src_len, &p);
                char spec[512] = {0};

                if (p < src_len && src[p] == '{') {
                    size_t b_s = ++p;
                    while (p < src_len && src[p] != '}') p++;
                    size_t b_l = p - b_s;
                    if (p < src_len && src[p] == '}') p++;
                    skip_ws_and_comments(src, src_len, &p);
                    if (match_kw(src, src_len, p, "from")) {
                        p += 4;
                        if (read_quoted(src, src_len, &p, spec, sizeof(spec))) {
                            skip_ws_and_comments(src, src_len, &p);
                            if (p < src_len && src[p] == ';') p++;
                            sb_append(&out, "((__m)=>Object.assign(__exports, { ");
                            emit_specifier_list(&out, src + b_s, b_l, 2);
                            sb_append(&out, " }))(__jsgl_import(");
                            sb_append_js_str(&out, spec);
                            sb_append(&out, "));");
                            i = p;
                            at_stmt_start = true;
                            continue;
                        }
                    } else {
                        if (p < src_len && src[p] == ';') p++;
                        sb_append(&out, "Object.assign(__exports, { ");
                        emit_specifier_list(&out, src + b_s, b_l, 1);
                        sb_append(&out, " });");
                        i = p;
                        at_stmt_start = true;
                        continue;
                    }
                } else if (p < src_len && src[p] == '*') {
                    p++;
                    skip_ws_and_comments(src, src_len, &p);
                    if (match_kw(src, src_len, p, "from")) {
                        p += 4;
                        if (read_quoted(src, src_len, &p, spec, sizeof(spec))) {
                            skip_ws_and_comments(src, src_len, &p);
                            if (p < src_len && src[p] == ';') p++;
                            sb_append(&out, "Object.assign(__exports, __jsgl_import(");
                            sb_append_js_str(&out, spec);
                            sb_append(&out, "));");
                            i = p;
                            at_stmt_start = true;
                            continue;
                        }
                    }
                } else if (match_kw(src, src_len, p, "default")) {
                    p += 7;
                    sb_append(&out, "__exports.default = ");
                    i = p;
                    at_stmt_start = false;
                    continue;
                } else if (match_kw(src, src_len, p, "const") || match_kw(src, src_len, p, "let") ||
                           match_kw(src, src_len, p, "var") || match_kw(src, src_len, p, "function") ||
                           match_kw(src, src_len, p, "class") || match_kw(src, src_len, p, "async")) {
                    /* Strip `export `, record declared identifier for deferred export at module end */
                    size_t decl_p = p;
                    while (decl_p < src_len && is_ident_char(src[decl_p])) decl_p++;
                    skip_ws_and_comments(src, src_len, &decl_p);
                    if (match_kw(src, src_len, decl_p, "function")) {
                        decl_p += 8;
                        skip_ws_and_comments(src, src_len, &decl_p);
                    }
                    if (decl_p < src_len && src[decl_p] == '*') { decl_p++; skip_ws_and_comments(src, src_len, &decl_p); }
                    size_t name_s = decl_p;
                    while (decl_p < src_len && is_ident_char(src[decl_p])) decl_p++;
                    if (decl_p > name_s) {
                        sb_append(&deferred_exports, "__exports.");
                        sb_append_n(&deferred_exports, src + name_s, decl_p - name_s);
                        sb_append(&deferred_exports, " = ");
                        sb_append_n(&deferred_exports, src + name_s, decl_p - name_s);
                        sb_append(&deferred_exports, ";\n");
                    }
                    i = p;
                    at_stmt_start = false;
                    continue;
                }
            }
        }

        if (c == ';' || c == '\n') { at_stmt_start = true; }
        else if (!isspace((unsigned char)c)) { at_stmt_start = false; }

        sb_append_c(&out, c);
        i++;
    }

    sb_append(&out, "\n");
    if (deferred_exports.len > 0) sb_append_n(&out, deferred_exports.data, deferred_exports.len);
    sb_append(&out, "return __exports;\n})");
    free(deferred_exports.data);

    if (out_len) *out_len = out.len;
    return out.data;
}

/* ---- Local path resolver with realpath confinement ---- */

typedef struct {
    JsglPage *page;
    char *current_dir;
} JsglImportCtx;

static char *dirname_dup(const char *path) {
    const char *slash = strrchr(path, '/');
    if (!slash) return strdup(".");
    if (slash == path) return strdup("/");
    return strndup(path, (size_t)(slash - path));
}

static bool path_is_within(const char *child, const char *root) {
    if (!child || !root) return false;
    size_t rlen = strlen(root);
    if (strncmp(child, root, rlen) != 0) return false;
    return child[rlen] == '\0' || child[rlen] == '/';
}

static bool is_allowed_vibes_three_spec(const char *spec) {
    return strcmp(spec, "../three.min.js") == 0 ||
           strcmp(spec, "../../shared/three.min.js") == 0 ||
           strcmp(spec, "./three.min.js") == 0 ||
           strcmp(spec, "three.min.js") == 0;
}

static bool realpath_matches_allowed_vibes_three(const JsglPage *page, const char *real) {
    if (!real) return false;
    const char *omarchy = getenv("OMARCHY_PATH");
    if (!omarchy || !omarchy[0]) omarchy = "/usr/share/omarchy";
    const char *home = getenv("HOME");

    char cands[5][PATH_MAX];
    int n = 0;
    if (page->base_dir && page->base_dir[0]) {
        snprintf(cands[n++], PATH_MAX, "%s/../three.min.js", page->base_dir);
        snprintf(cands[n++], PATH_MAX, "%s/../../shared/three.min.js", page->base_dir);
    }
    snprintf(cands[n++], PATH_MAX, "%s/default/games/vibes/three.min.js", omarchy);
    if (home && home[0]) {
        snprintf(cands[n++], PATH_MAX, "%s/Games/vibes/three.min.js", home);
    }
    for (int i = 0; i < n; i++) {
        char *allowed = realpath(cands[i], NULL);
        if (allowed) {
            bool match = (strcmp(real, allowed) == 0);
            free(allowed);
            if (match) return true;
        }
    }
    return false;
}

static char *resolve_specifier(JsglPage *page, const char *from_dir, const char *raw_spec) {
    if (!raw_spec || !raw_spec[0]) return NULL;
    const char *spec = raw_spec;

    /* Reject remote URLs outright — zero network access by design */
    if (strncmp(spec, "http://", 7) == 0 || strncmp(spec, "https://", 8) == 0 ||
        strncmp(spec, "//", 2) == 0 || strncmp(spec, "data:", 5) == 0) {
        return NULL;
    }

    /* 1. Check importmap exact match */
    for (size_t i = 0; i < page->import_count; i++) {
        if (strcmp(spec, page->imports[i].from) == 0) {
            spec = page->imports[i].to;
            break;
        }
    }
    if (strncmp(spec, "http://", 7) == 0 || strncmp(spec, "https://", 8) == 0 ||
        strncmp(spec, "//", 2) == 0) {
        return NULL;
    }

    char candidate[PATH_MAX];
    bool ambient_req = false;
    bool vibes_three_req = is_allowed_vibes_three_spec(spec);

    if (strncmp(spec, "/_ambient/", 10) == 0 && page->ambient_web_dir) {
        const char *rel = spec + 10;
        if (strncmp(rel, "three/", 6) == 0) {
            snprintf(candidate, sizeof(candidate), "%s/lib/%s", page->ambient_web_dir, rel);
        } else {
            snprintf(candidate, sizeof(candidate), "%s/%s", page->ambient_web_dir, rel);
        }
        ambient_req = true;
    } else if (spec[0] == '/') {
        snprintf(candidate, sizeof(candidate), "%s%s", page->base_dir, spec);
    } else {
        snprintf(candidate, sizeof(candidate), "%s/%s", from_dir ? from_dir : page->base_dir, spec);
    }

    char *real = realpath(candidate, NULL);
    if (!real && vibes_three_req) {
        const char *omarchy = getenv("OMARCHY_PATH");
        if (!omarchy || !omarchy[0]) omarchy = "/usr/share/omarchy";
        char sys_three[PATH_MAX];
        snprintf(sys_three, sizeof(sys_three), "%s/default/games/vibes/three.min.js", omarchy);
        real = realpath(sys_three, NULL);
    }
    if (!real) return NULL;

    /* ALWAYS enforce strict realpath containment — zero bypasses */
    bool ok = false;
    char *amb_real = page->ambient_web_dir ? realpath(page->ambient_web_dir, NULL) : NULL;
    char *from_real = from_dir ? realpath(from_dir, NULL) : NULL;
    bool from_is_ambient = (amb_real && from_real && path_is_within(from_real, amb_real));
    if (ambient_req || from_is_ambient) {
        ok = amb_real && path_is_within(real, amb_real);
    } else {
        char *root_real = realpath(page->base_dir, NULL);
        ok = root_real && path_is_within(real, root_real);
        free(root_real);
        if (!ok && vibes_three_req) {
            ok = realpath_matches_allowed_vibes_three(page, real);
        }
    }
    free(amb_real);
    free(from_real);

    if (!ok) {
        free(real);
        return NULL;
    }
    return real;
}

static JSClassRef g_imp_fn_cls = NULL;

static void imp_ctx_finalize(JSObjectRef obj) {
    JsglImportCtx *ic = JSObjectGetPrivate(obj);
    if (ic) {
        free(ic->current_dir);
        free(ic);
    }
}

static JSValueRef eval_esm_file(JSContextRef ctx, JsglPage *page, const char *canon_path, JSValueRef *exc);

static JSValueRef imp_call(JSContextRef ctx, JSObjectRef fn, JSObjectRef this_obj,
                           size_t argc, const JSValueRef argv[], JSValueRef *exc) {
    (void)this_obj;
    JsglImportCtx *ic = JSObjectGetPrivate(fn);
    if (!ic || argc < 1) return JSValueMakeUndefined(ctx);
    char *spec = jsgl_val_to_cstr(ctx, argv[0]);
    char *resolved = resolve_specifier(ic->page, ic->current_dir, spec);
    if (!resolved) {
        char msg[512];
        snprintf(msg, sizeof(msg), "jsgl: cannot resolve module '%s' from '%s'", spec, ic->current_dir);
        free(spec);
        JSValueRef args[1] = { jsgl_str(ctx, msg) };
        *exc = JSObjectMakeError(ctx, 1, args, NULL);
        return JSValueMakeUndefined(ctx);
    }
    free(spec);
    JSValueRef mod = eval_esm_file(ctx, ic->page, resolved, exc);
    free(resolved);
    return mod;
}

static JSObjectRef make_importer_for_dir(JSContextRef ctx, JsglPage *page, const char *dir) {
    if (!g_imp_fn_cls) {
        JSClassDefinition def = kJSClassDefinitionEmpty;
        def.className = "JsglImporter";
        def.callAsFunction = imp_call;
        def.finalize = imp_ctx_finalize;
        g_imp_fn_cls = JSClassCreate(&def);
    }
    JsglImportCtx *ic = calloc(1, sizeof(*ic));
    ic->page = page;
    ic->current_dir = strdup(dir ? dir : page->base_dir);
    return JSObjectMake(ctx, g_imp_fn_cls, ic);
}

static JSValueRef eval_esm_source_into(JSContextRef ctx, JsglPage *page, const char *src, size_t src_len,
                                       const char *dir, const char *source_url, JSObjectRef exports_obj,
                                       JSValueRef *exc) {
    size_t tlen = 0;
    char *wrapped = jsgl_esm_transform(src, src_len, &tlen);
    if (!wrapped) return JSValueMakeUndefined(ctx);
    JSStringRef code = JSStringCreateWithUTF8CString(wrapped);
    JSStringRef url = JSStringCreateWithUTF8CString(source_url ? source_url : "<module>");
    free(wrapped);

    JSValueRef factory = JSEvaluateScript(ctx, code, NULL, url, 1, exc);
    JSStringRelease(code);
    JSStringRelease(url);
    if (*exc || !factory || !JSValueIsObject(ctx, factory)) {
        return JSValueMakeUndefined(ctx);
    }
    JSObjectRef imp_fn = make_importer_for_dir(ctx, page, dir);
    JSValueRef call_args[2] = { exports_obj, imp_fn };
    return JSObjectCallAsFunction(ctx, (JSObjectRef)factory, NULL, 2, call_args, exc);
}

static JSValueRef eval_esm_source(JSContextRef ctx, JsglPage *page, const char *src, size_t src_len,
                                  const char *dir, const char *source_url, JSValueRef *exc) {
    JSObjectRef exports_obj = JSObjectMake(ctx, NULL, NULL);
    return eval_esm_source_into(ctx, page, src, src_len, dir, source_url, exports_obj, exc);
}

static JSValueRef eval_esm_file(JSContextRef ctx, JsglPage *page, const char *canon_path, JSValueRef *exc) {
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSValueRef cache_v = jsgl_get_prop(ctx, global, "__jsgl_modules");
    JSObjectRef cache = NULL;
    if (cache_v && JSValueIsObject(ctx, cache_v)) {
        cache = (JSObjectRef)cache_v;
    } else {
        cache = JSObjectMake(ctx, NULL, NULL);
        jsgl_set_prop(ctx, global, "__jsgl_modules", cache);
    }

    JSStringRef key = JSStringCreateWithUTF8CString(canon_path);
    if (JSObjectHasProperty(ctx, cache, key)) {
        JSValueRef existing = JSObjectGetProperty(ctx, cache, key, exc);
        JSStringRelease(key);
        return existing;
    }

    size_t flen = 0;
    char *src = jsgl_read_file_all(canon_path, &flen);
    if (!src) {
        JSStringRelease(key);
        char msg[512];
        snprintf(msg, sizeof(msg), "jsgl: cannot read module '%s'", canon_path);
        JSValueRef args[1] = { jsgl_str(ctx, msg) };
        *exc = JSObjectMakeError(ctx, 1, args, NULL);
        return JSValueMakeUndefined(ctx);
    }

    /* Populate cache BEFORE evaluation so circular imports never recurse forever */
    JSObjectRef exports_obj = JSObjectMake(ctx, NULL, NULL);
    JSObjectSetProperty(ctx, cache, key, exports_obj, kJSPropertyAttributeNone, NULL);

    char *dir = dirname_dup(canon_path);
    JSValueRef mod = eval_esm_source_into(ctx, page, src, flen, dir, canon_path, exports_obj, exc);
    free(dir);
    free(src);
    if (*exc) {
        JSObjectDeleteProperty(ctx, cache, key, NULL);
    }
    JSStringRelease(key);
    return *exc ? JSValueMakeUndefined(ctx) : (mod ? mod : (JSValueRef)exports_obj);
}

/* ---- Parse <script type="importmap"> using JSC's native JSON.parse ---- */

static void parse_importmap(JSContextRef ctx, JsglPage *page, const char *json_text) {
    JSStringRef js = JSStringCreateWithUTF8CString(json_text);
    JSValueRef parsed = JSValueMakeFromJSONString(ctx, js);
    JSStringRelease(js);
    if (!parsed || !JSValueIsObject(ctx, parsed)) return;
    JSValueRef imp_v = jsgl_get_prop(ctx, (JSObjectRef)parsed, "imports");
    if (!imp_v || !JSValueIsObject(ctx, imp_v)) return;
    JSObjectRef imp = (JSObjectRef)imp_v;
    JSPropertyNameArrayRef names = JSObjectCopyPropertyNames(ctx, imp);
    size_t count = JSPropertyNameArrayGetCount(names);
    for (size_t i = 0; i < count; i++) {
        JSStringRef k = JSPropertyNameArrayGetNameAtIndex(names, i);
        JSValueRef v = JSObjectGetProperty(ctx, imp, k, NULL);
        if (JSValueIsString(ctx, v)) {
            if (page->import_count >= page->import_cap) {
                page->import_cap = page->import_cap ? page->import_cap * 2 : 8;
                page->imports = realloc(page->imports, page->import_cap * sizeof(*page->imports));
            }
            size_t ksz = JSStringGetMaximumUTF8CStringSize(k);
            char *kbuf = malloc(ksz ? ksz : 1);
            JSStringGetUTF8CString(k, kbuf, ksz);
            page->imports[page->import_count].from = kbuf;
            page->imports[page->import_count].to = jsgl_val_to_cstr(ctx, v);
            page->import_count++;
        }
    }
    JSPropertyNameArrayRelease(names);
}

/* ---- Walk libxml2 HTML DOM, populate JS document tree & collect scripts ---- */

typedef struct {
    char *type;
    char *src;
    char *inline_code;
} JsglScriptTag;

typedef struct {
    JsglScriptTag *items;
    size_t count;
    size_t cap;
    StrBuf css;
    char *title;
} HtmlWalkOut;

static bool is_js_script_type(const char *type) {
    if (!type || !type[0]) return true;
    /* Strip leading/trailing whitespace and optional MIME parameters (;charset=...) */
    while (*type && isspace((unsigned char)*type)) type++;
    const char *end = type;
    while (*end && *end != ';' && !isspace((unsigned char)*end)) end++;
    size_t len = (size_t)(end - type);
    if (len == 0) return true;
    static const char *const js_types[] = {
        "module", "importmap",
        "text/javascript", "application/javascript",
        "text/ecmascript", "application/ecmascript",
        "text/x-javascript", "application/x-javascript",
        "text/x-ecmascript", "application/x-ecmascript",
        "text/jscript", "text/livescript",
    };
    for (size_t i = 0; i < sizeof(js_types) / sizeof(js_types[0]); i++) {
        if (strlen(js_types[i]) == len && strncasecmp(type, js_types[i], len) == 0)
            return true;
    }
    return false;
}

static void walk_add_script(HtmlWalkOut *w, const char *type, const char *src, const char *code) {
    if (w->count >= w->cap) {
        w->cap = w->cap ? w->cap * 2 : 8;
        w->items = realloc(w->items, w->cap * sizeof(*w->items));
    }
    w->items[w->count].type = type ? strdup(type) : strdup("");
    w->items[w->count].src = src ? strdup(src) : NULL;
    w->items[w->count].inline_code = code ? strdup(code) : NULL;
    w->count++;
}

static void populate_js_dom(JSContextRef ctx, xmlNode *node, JSObjectRef parent_js, HtmlWalkOut *out) {
    bool has_elem_sib = false;
    for (xmlNode *s = node; s; s = s->next) {
        if (s->type == XML_ELEMENT_NODE) { has_elem_sib = true; break; }
    }
    for (xmlNode *cur = node; cur; cur = cur->next) {
        if (cur->type == XML_ELEMENT_NODE) {
            const char *tag = (const char *)cur->name;
            if (strcasecmp(tag, "script") == 0) {
                xmlChar *type = xmlGetProp(cur, (const xmlChar *)"type");
                bool is_js = is_js_script_type((const char *)type);
                if (is_js) {
                    xmlChar *src = xmlGetProp(cur, (const xmlChar *)"src");
                    xmlChar *content = xmlNodeGetContent(cur);
                    walk_add_script(out, (const char *)type, (const char *)src, (const char *)content);
                    if (type) xmlFree(type);
                    if (src) xmlFree(src);
                    if (content) xmlFree(content);
                    continue;
                }
                if (type) xmlFree(type);
                /* Non-JS <script type="application/json"> etc. is an HTML5 data block:
                 * fall through to attach it to the DOM so getElementById().textContent works. */
            }
            if (strcasecmp(tag, "style") == 0) {
                xmlChar *content = xmlNodeGetContent(cur);
                if (content) {
                    sb_append(&out->css, (const char *)content);
                    sb_append_c(&out->css, '\n');
                    xmlFree(content);
                }
                continue;
            }
            if (strcasecmp(tag, "title") == 0 && !out->title) {
                xmlChar *content = xmlNodeGetContent(cur);
                if (content) {
                    out->title = strdup((const char *)content);
                    JSValueRef doc_v = jsgl_get_prop(ctx, JSContextGetGlobalObject(ctx), "document");
                    if (doc_v && JSValueIsObject(ctx, doc_v)) {
                        jsgl_set_prop(ctx, (JSObjectRef)doc_v, "title", jsgl_str(ctx, out->title));
                    }
                    xmlFree(content);
                }
                continue;
            }

            JSObjectRef elem_js = NULL;
            if (strcasecmp(tag, "html") == 0) {
                populate_js_dom(ctx, cur->children, parent_js, out);
                continue;
            }
            if (strcasecmp(tag, "head") == 0) {
                JSValueRef doc_v = jsgl_get_prop(ctx, JSContextGetGlobalObject(ctx), "document");
                JSValueRef head_v = doc_v && JSValueIsObject(ctx, doc_v) ? jsgl_get_prop(ctx, (JSObjectRef)doc_v, "head") : NULL;
                elem_js = (head_v && JSValueIsObject(ctx, head_v)) ? (JSObjectRef)head_v : parent_js;
                populate_js_dom(ctx, cur->children, elem_js, out);
                continue;
            }
            if (strcasecmp(tag, "body") == 0) {
                JSValueRef doc_v = jsgl_get_prop(ctx, JSContextGetGlobalObject(ctx), "document");
                JSValueRef body_v = doc_v && JSValueIsObject(ctx, doc_v) ? jsgl_get_prop(ctx, (JSObjectRef)doc_v, "body") : NULL;
                elem_js = (body_v && JSValueIsObject(ctx, body_v)) ? (JSObjectRef)body_v : parent_js;
            } else if (parent_js) {
                /* Call document.createElement(tag) and copy attributes */
                JSValueRef doc_v = jsgl_get_prop(ctx, JSContextGetGlobalObject(ctx), "document");
                if (doc_v && JSValueIsObject(ctx, doc_v)) {
                    JSValueRef create_v = jsgl_get_prop(ctx, (JSObjectRef)doc_v, "createElement");
                    if (create_v && JSValueIsObject(ctx, create_v)) {
                        JSValueRef a[1] = { jsgl_str(ctx, tag) };
                        JSValueRef el = JSObjectCallAsFunction(ctx, (JSObjectRef)create_v, (JSObjectRef)doc_v, 1, a, NULL);
                        if (el && JSValueIsObject(ctx, el)) {
                            elem_js = (JSObjectRef)el;
                            for (xmlAttr *attr = cur->properties; attr; attr = attr->next) {
                                xmlChar *val = xmlNodeListGetString(cur->doc, attr->children, 1);
                                JSValueRef set_a = jsgl_get_prop(ctx, elem_js, "setAttribute");
                                if (set_a && JSValueIsObject(ctx, set_a)) {
                                    JSValueRef sa[2] = { jsgl_str(ctx, (const char *)attr->name), jsgl_str(ctx, val ? (const char *)val : "") };
                                    JSObjectCallAsFunction(ctx, (JSObjectRef)set_a, elem_js, 2, sa, NULL);
                                }
                                if (val) xmlFree(val);
                            }
                            JSValueRef app_v = jsgl_get_prop(ctx, parent_js, "appendChild");
                            if (app_v && JSValueIsObject(ctx, app_v)) {
                                JSValueRef aa[1] = { elem_js };
                                JSObjectCallAsFunction(ctx, (JSObjectRef)app_v, parent_js, 1, aa, NULL);
                            }
                        }
                    }
                }
            }
            populate_js_dom(ctx, cur->children, elem_js ? elem_js : parent_js, out);
        } else if ((cur->type == XML_TEXT_NODE || cur->type == XML_CDATA_SECTION_NODE) && parent_js && cur->content) {
            /* Append non-empty text into parent.textContent */
            const char *txt = (const char *)cur->content;
            bool all_ws = true;
            for (const char *t = txt; *t; t++) {
                if (!isspace((unsigned char)*t)) { all_ws = false; break; }
            }
            if (!all_ws) {
                if (has_elem_sib) {
                    /* Preserve exact inline text/element interleaving (e.g., <p><span class="key">Space</span> to play</p>) */
                    JSValueRef doc_v = jsgl_get_prop(ctx, JSContextGetGlobalObject(ctx), "document");
                    JSValueRef create_v = (doc_v && JSValueIsObject(ctx, doc_v)) ? jsgl_get_prop(ctx, (JSObjectRef)doc_v, "createElement") : NULL;
                    JSValueRef app_v = jsgl_get_prop(ctx, parent_js, "appendChild");
                    if (create_v && JSValueIsObject(ctx, create_v) && app_v && JSValueIsObject(ctx, app_v)) {
                        JSValueRef a[1] = { jsgl_str(ctx, "#text") };
                        JSValueRef tn = JSObjectCallAsFunction(ctx, (JSObjectRef)create_v, (JSObjectRef)doc_v, 1, a, NULL);
                        if (tn && JSValueIsObject(ctx, tn)) {
                            jsgl_set_prop(ctx, (JSObjectRef)tn, "textContent", jsgl_str(ctx, txt));
                            JSValueRef aa[1] = { tn };
                            JSObjectCallAsFunction(ctx, (JSObjectRef)app_v, parent_js, 1, aa, NULL);
                        }
                    }
                } else {
                    JSValueRef prev_v = jsgl_get_prop(ctx, parent_js, "textContent");
                    char *prev = jsgl_val_to_cstr(ctx, prev_v);
                    StrBuf combined;
                    sb_init(&combined, strlen(prev) + strlen(txt) + 2);
                    sb_append(&combined, prev);
                    sb_append(&combined, txt);
                    jsgl_set_prop(ctx, parent_js, "textContent", jsgl_str(ctx, combined.data));
                    free(combined.data);
                    free(prev);
                }
            }
        }
    }
}

bool jsgl_page_load_and_run(JSContextRef ctx, JsglPage *page, const char *html_path,
                            const char *ambient_web_dir, char *err_buf, size_t err_sz) {
    memset(page, 0, sizeof(*page));
    char *real_html = realpath(html_path, NULL);
    if (!real_html) {
        snprintf(err_buf, err_sz, "cannot resolve html path: %s", html_path);
        return false;
    }
    page->html_path = real_html;
    page->base_dir = dirname_dup(real_html);
    page->ambient_web_dir = ambient_web_dir ? (realpath(ambient_web_dir, NULL) ?: strdup(ambient_web_dir)) : NULL;

    size_t hlen = 0;
    char *html = jsgl_read_file_all(real_html, &hlen);
    if (!html) {
        snprintf(err_buf, err_sz, "cannot read html file: %s", real_html);
        return false;
    }

    htmlDocPtr doc = htmlReadMemory(html, (int)hlen, real_html, "UTF-8",
                                    HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_NONET);
    free(html);
    if (!doc) {
        snprintf(err_buf, err_sz, "libxml2 failed to parse html: %s", real_html);
        return false;
    }

    HtmlWalkOut walk;
    memset(&walk, 0, sizeof(walk));
    sb_init(&walk.css, 256);

    xmlNode *root = xmlDocGetRootElement(doc);
    populate_js_dom(ctx, root, NULL, &walk);
    xmlFreeDoc(doc);

    page->title = walk.title;
    page->inline_css = walk.css.data;

    /* Pass 1: parse importmaps first */
    for (size_t i = 0; i < walk.count; i++) {
        if (strcasecmp(walk.items[i].type, "importmap") == 0 && walk.items[i].inline_code) {
            parse_importmap(ctx, page, walk.items[i].inline_code);
        }
    }

    /* Pass 2: execute classic and module scripts in document order */
    bool ok = true;
    for (size_t i = 0; i < walk.count && ok; i++) {
        JsglScriptTag *st = &walk.items[i];
        if (strcasecmp(st->type, "importmap") == 0) continue;
        bool is_module = (strcasecmp(st->type, "module") == 0);
        JSValueRef exc = NULL;

        if (st->src && st->src[0]) {
            char *resolved = resolve_specifier(page, page->base_dir, st->src);
            if (!resolved) {
                snprintf(err_buf, err_sz, "cannot resolve script src='%s'", st->src);
                ok = false;
                break;
            }
            if (is_module) {
                eval_esm_file(ctx, page, resolved, &exc);
            } else {
                size_t slen = 0;
                char *code_s = jsgl_read_file_all(resolved, &slen);
                if (!code_s) {
                    snprintf(err_buf, err_sz, "cannot read script '%s'", resolved);
                    free(resolved);
                    ok = false;
                    break;
                }
                JSStringRef code = JSStringCreateWithUTF8CString(code_s);
                JSStringRef url = JSStringCreateWithUTF8CString(resolved);
                free(code_s);
                JSEvaluateScript(ctx, code, NULL, url, 1, &exc);
                JSStringRelease(code);
                JSStringRelease(url);
            }
            free(resolved);
        } else if (st->inline_code && st->inline_code[0]) {
            if (is_module) {
                eval_esm_source(ctx, page, st->inline_code, strlen(st->inline_code), page->base_dir, page->html_path, &exc);
            } else {
                JSStringRef code = JSStringCreateWithUTF8CString(st->inline_code);
                JSStringRef url = JSStringCreateWithUTF8CString(page->html_path);
                JSEvaluateScript(ctx, code, NULL, url, 1, &exc);
                JSStringRelease(code);
                JSStringRelease(url);
            }
        }
        if (exc) {
            char *es = jsgl_val_to_cstr(ctx, exc);
            snprintf(err_buf, err_sz, "JS exception in %s: %s", st->src ? st->src : page->html_path, es);
            free(es);
            jsgl_log_exception(ctx, exc, st->src ? st->src : "inline-script");
            ok = false;
        }
    }

    for (size_t i = 0; i < walk.count; i++) {
        free(walk.items[i].type);
        free(walk.items[i].src);
        free(walk.items[i].inline_code);
    }
    free(walk.items);
    return ok;
}

void jsgl_dom_set_inner_html(JSContextRef ctx, JSObjectRef elem, const char *html) {
    if (!ctx || !elem) return;
    /* Clear existing children and textContent */
    jsgl_set_prop(ctx, elem, "children", JSObjectMakeArray(ctx, 0, NULL, NULL));
    jsgl_set_prop(ctx, elem, "textContent", jsgl_str(ctx, ""));
    if (!html || !html[0]) return;

    size_t hlen = strlen(html);
    char *wrapped = malloc(hlen + 64);
    if (!wrapped) return;
    snprintf(wrapped, hlen + 64, "<!doctype html><html><body><div>%s</div></body></html>", html);
    htmlDocPtr doc = htmlReadMemory(wrapped, (int)strlen(wrapped), "innerHTML", "UTF-8",
                                    HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_NONET);
    free(wrapped);
    if (!doc) return;

    /* Find the wrapper <div> inside <body> and populate its children into elem */
    xmlNode *root = xmlDocGetRootElement(doc);
    xmlNode *wrap_div = NULL;
    for (xmlNode *n = root ? root->children : NULL; n; n = n->next) {
        if (n->type == XML_ELEMENT_NODE && strcasecmp((const char *)n->name, "body") == 0) {
            for (xmlNode *c = n->children; c; c = c->next) {
                if (c->type == XML_ELEMENT_NODE && strcasecmp((const char *)c->name, "div") == 0) {
                    wrap_div = c;
                    break;
                }
            }
        }
    }
    if (wrap_div) {
        HtmlWalkOut walk;
        memset(&walk, 0, sizeof(walk));
        sb_init(&walk.css, 16);
        populate_js_dom(ctx, wrap_div->children, elem, &walk);
        for (size_t i = 0; i < walk.count; i++) {
            free(walk.items[i].type);
            free(walk.items[i].src);
            free(walk.items[i].inline_code);
        }
        free(walk.items);
        free(walk.css.data);
        free(walk.title);
    }
    xmlFreeDoc(doc);
}

void jsgl_page_free(JsglPage *page) {
    if (!page) return;
    free(page->base_dir);
    free(page->ambient_web_dir);
    free(page->html_path);
    free(page->title);
    free(page->inline_css);
    for (size_t i = 0; i < page->import_count; i++) {
        free(page->imports[i].from);
        free(page->imports[i].to);
    }
    free(page->imports);
    memset(page, 0, sizeof(*page));
}

/* ---- Gate A: Headless static preflight probe (pure CPU, no Wayland/EGL) ---- */

static bool probe_scan_html_tags(xmlNode *node, HtmlWalkOut *out, char *reason, size_t rsz) {
    for (xmlNode *cur = node; cur; cur = cur->next) {
        if (cur->type != XML_ELEMENT_NODE) continue;
        const char *tag = (const char *)cur->name;
        if (strcasecmp(tag, "img") == 0 || strcasecmp(tag, "video") == 0 ||
            strcasecmp(tag, "audio") == 0 || strcasecmp(tag, "iframe") == 0 ||
            strcasecmp(tag, "object") == 0 || strcasecmp(tag, "embed") == 0) {
            snprintf(reason, rsz, "unsupported HTML media/frame tag <%s>", tag);
            return false;
        }
        if (strcasecmp(tag, "input") == 0 || strcasecmp(tag, "select") == 0 ||
            strcasecmp(tag, "textarea") == 0) {
            snprintf(reason, rsz, "unsupported HTML form control <%s>", tag);
            return false;
        }
        if (strcasecmp(tag, "link") == 0) {
            xmlChar *href = xmlGetProp(cur, (const xmlChar *)"href");
            if (href) {
                const char *h = (const char *)href;
                if (strncmp(h, "http://", 7) == 0 || strncmp(h, "https://", 8) == 0 || strncmp(h, "//", 2) == 0) {
                    snprintf(reason, rsz, "remote stylesheet/link '%s'", h);
                    xmlFree(href);
                    return false;
                }
                xmlFree(href);
            }
        }
        if (strcasecmp(tag, "script") == 0) {
            xmlChar *type = xmlGetProp(cur, (const xmlChar *)"type");
            if (is_js_script_type((const char *)type)) {
                xmlChar *src = xmlGetProp(cur, (const xmlChar *)"src");
                xmlChar *content = xmlNodeGetContent(cur);
                walk_add_script(out, (const char *)type, (const char *)src, (const char *)content);
                if (src) xmlFree(src);
                if (content) xmlFree(content);
            }
            if (type) xmlFree(type);
            continue;
        }
        if (!probe_scan_html_tags(cur->children, out, reason, rsz)) return false;
    }
    return true;
}

static bool is_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_' || c == '$';
}

static bool probe_scan_js_tokens(const char *src, size_t len, bool is_library,
                                 bool allow_vibes_audio, char *reason, size_t rsz) {
    /* Library bundles like three.module.js / three.min.js contain unused loader helpers
     * (fetch, Image, AudioContext, Worker) that are never invoked unless page code calls them. */
    if (is_library) return true;

    size_t i = 0;
    while (i < len) {
        char c = src[i];
        /* Skip line comment */
        if (c == '/' && i + 1 < len && src[i + 1] == '/') {
            i += 2;
            while (i < len && src[i] != '\n') i++;
            continue;
        }
        /* Skip block comment */
        if (c == '/' && i + 1 < len && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < len && !(src[i] == '*' && src[i + 1] == '/')) i++;
            i += (i + 1 < len) ? 2 : 1;
            continue;
        }
        /* Scan string literals for unsupported HTML media/frame tags (e.g. innerHTML='<img...>') */
        if (c == '\'' || c == '"' || c == '`') {
            char q = c;
            i++;
            size_t str_start = i;
            while (i < len && src[i] != q) {
                if (src[i] == '\\' && i + 1 < len) { i += 2; continue; }
                if (q != '`' && (src[i] == '\n' || src[i] == '\r')) break;
                i++;
            }
            size_t slen = i - str_start;
            for (size_t k = 0; k + 4 < slen; k++) {
                if (src[str_start + k] == '<') {
                    const char *t = src + str_start + k + 1;
                    size_t rem = slen - k - 1;
                    if ((rem >= 4 && strncasecmp(t, "img", 3) == 0 && (isspace((unsigned char)t[3]) || t[3] == '>' || t[3] == '/')) ||
                        (rem >= 6 && strncasecmp(t, "video", 5) == 0 && (isspace((unsigned char)t[5]) || t[5] == '>' || t[5] == '/')) ||
                        (rem >= 6 && strncasecmp(t, "audio", 5) == 0 && (isspace((unsigned char)t[5]) || t[5] == '>' || t[5] == '/')) ||
                        (rem >= 7 && strncasecmp(t, "iframe", 6) == 0 && (isspace((unsigned char)t[6]) || t[6] == '>' || t[6] == '/')) ||
                        (rem >= 6 && strncasecmp(t, "input", 5) == 0 && (isspace((unsigned char)t[5]) || t[5] == '>' || t[5] == '/')) ||
                        (rem >= 7 && strncasecmp(t, "select", 6) == 0 && (isspace((unsigned char)t[6]) || t[6] == '>' || t[6] == '/')) ||
                        (rem >= 9 && strncasecmp(t, "textarea", 8) == 0 && (isspace((unsigned char)t[8]) || t[8] == '>' || t[8] == '/'))) {
                        snprintf(reason, rsz, "uses unsupported media/frame/form tag in HTML string");
                        return false;
                    }
                }
            }
            if (i < len) i++;
            continue;
        }
        /* Identifier token */
        if (is_ident_start(c)) {
            size_t start = i;
            i++;
            while (i < len && is_ident_char(src[i])) i++;
            size_t tlen = i - start;
            /* Check if preceded by '.' and identify the receiver (window/self/globalThis/THREE) */
            bool is_prop = false;
            bool is_global_or_three = false;
            size_t p = start;
            while (p > 0 && isspace((unsigned char)src[p - 1])) p--;
            if (p > 0 && src[p - 1] == '.') {
                is_prop = true;
                size_t r_end = p - 1;
                while (r_end > 0 && isspace((unsigned char)src[r_end - 1])) r_end--;
                size_t r_start = r_end;
                while (r_start > 0 && is_ident_char(src[r_start - 1])) r_start--;
                size_t rlen = r_end - r_start;
                if ((rlen == 6 && memcmp(src + r_start, "window", 6) == 0) ||
                    (rlen == 4 && memcmp(src + r_start, "self", 4) == 0) ||
                    (rlen == 10 && memcmp(src + r_start, "globalThis", 10) == 0) ||
                    (rlen == 5 && memcmp(src + r_start, "THREE", 5) == 0)) {
                    is_global_or_three = true;
                }
            }

            /* Peek next non-space char */
            size_t nxt = i;
            while (nxt < len && isspace((unsigned char)src[nxt])) nxt++;
            char nc = (nxt < len) ? src[nxt] : 0;

            if (!is_prop || is_global_or_three) {
                if (tlen == 5 && memcmp(src + start, "fetch", 5) == 0 && nc == '(') {
                    snprintf(reason, rsz, "uses unsupported fetch()");
                    return false;
                }
                if (tlen == 14 && memcmp(src + start, "XMLHttpRequest", 14) == 0) {
                    snprintf(reason, rsz, "uses unsupported XMLHttpRequest");
                    return false;
                }
                if (tlen == 9 && memcmp(src + start, "WebSocket", 9) == 0) {
                    snprintf(reason, rsz, "uses unsupported WebSocket");
                    return false;
                }
                if (tlen == 12 && memcmp(src + start, "SharedWorker", 12) == 0) {
                    snprintf(reason, rsz, "uses unsupported SharedWorker");
                    return false;
                }
                if (tlen == 9 && memcmp(src + start, "indexedDB", 9) == 0) {
                    snprintf(reason, rsz, "uses unsupported indexedDB");
                    return false;
                }
                if (tlen == 5 && memcmp(src + start, "Image", 5) == 0 && nc == '(') {
                    snprintf(reason, rsz, "uses unsupported Image()");
                    return false;
                }
                if (tlen == 5 && memcmp(src + start, "Audio", 5) == 0 && nc == '(') {
                    snprintf(reason, rsz, "uses unsupported Audio()");
                    return false;
                }
                if (tlen == 13 && memcmp(src + start, "TextureLoader", 13) == 0) {
                    snprintf(reason, rsz, "uses unsupported TextureLoader");
                    return false;
                }
                if (tlen == 10 && memcmp(src + start, "GLTFLoader", 10) == 0) {
                    snprintf(reason, rsz, "uses unsupported GLTFLoader");
                    return false;
                }
                if (!is_prop && tlen == 6 && memcmp(src + start, "import", 6) == 0 && nc == '(') {
                    snprintf(reason, rsz, "uses unsupported dynamic import()");
                    return false;
                }
                if (!allow_vibes_audio &&
                    ((tlen == 12 && memcmp(src + start, "AudioContext", 12) == 0) ||
                     (tlen == 18 && memcmp(src + start, "webkitAudioContext", 18) == 0))) {
                    snprintf(reason, rsz, "uses AudioContext when audio disabled");
                    return false;
                }
            }
            if (is_prop && tlen == 13 && memcmp(src + start, "createElement", 13) == 0 && nc == '(') {
                /* Reject document.createElement('img'|'video'|'audio'|'iframe') */
                size_t qpos = nxt + 1;
                while (qpos < len && isspace((unsigned char)src[qpos])) qpos++;
                if (qpos < len && (src[qpos] == '\'' || src[qpos] == '"')) {
                    char qc = src[qpos++];
                    size_t es = qpos;
                    while (qpos < len && src[qpos] != qc && qpos - es < 16) qpos++;
                    size_t elen = qpos - es;
                    if ((elen == 3 && strncasecmp(src + es, "img", 3) == 0) ||
                        (elen == 5 && strncasecmp(src + es, "video", 5) == 0) ||
                        (elen == 5 && strncasecmp(src + es, "audio", 5) == 0) ||
                        (elen == 6 && strncasecmp(src + es, "iframe", 6) == 0) ||
                        (elen == 5 && strncasecmp(src + es, "input", 5) == 0) ||
                        (elen == 6 && strncasecmp(src + es, "select", 6) == 0) ||
                        (elen == 8 && strncasecmp(src + es, "textarea", 8) == 0)) {
                        snprintf(reason, rsz, "uses unsupported createElement('%.*s')", (int)elen, src + es);
                        return false;
                    }
                }
            }
            continue;
        }
        i++;
    }
    return true;
}

typedef struct {
    char **paths;
    size_t count;
    size_t cap;
} ProbeVisited;

static bool probe_visited_has(const ProbeVisited *v, const char *p) {
    for (size_t i = 0; i < v->count; i++) {
        if (strcmp(v->paths[i], p) == 0) return true;
    }
    return false;
}

static void probe_visited_add(ProbeVisited *v, const char *p) {
    if (v->count >= v->cap) {
        v->cap = v->cap ? v->cap * 2 : 16;
        v->paths = realloc(v->paths, v->cap * sizeof(char *));
    }
    v->paths[v->count++] = strdup(p);
}

static bool probe_check_esm_source(JSContextRef ctx, JsglPage *page, ProbeVisited *vis,
                                   const char *src, size_t src_len, const char *dir,
                                   const char *source_url, bool is_library,
                                   bool allow_vibes_audio, char *reason, size_t rsz) {
    if (!probe_scan_js_tokens(src, src_len, is_library, allow_vibes_audio, reason, rsz)) {
        return false;
    }
    size_t tlen = 0;
    char *wrapped = jsgl_esm_transform(src, src_len, &tlen);
    if (!wrapped) {
        snprintf(reason, rsz, "ESM transform failed for %s", source_url);
        return false;
    }

    JSStringRef code = JSStringCreateWithUTF8CString(wrapped);
    JSStringRef url = JSStringCreateWithUTF8CString(source_url);
    JSValueRef exc = NULL;
    bool syn = JSCheckScriptSyntax(ctx, code, url, 1, &exc);
    JSStringRelease(code);
    JSStringRelease(url);
    if (!syn || exc) {
        char *es = exc ? jsgl_val_to_cstr(ctx, exc) : strdup("syntax error");
        snprintf(reason, rsz, "syntax check failed in %s: %s", source_url, es);
        free(es);
        free(wrapped);
        return false;
    }

    /* Recursively verify every __jsgl_import("...") target resolves inside jail */
    const char *p = wrapped;
    const char *needle = "__jsgl_import(\"";
    size_t nlen = strlen(needle);
    bool ok = true;
    while (ok && (p = strstr(p, needle)) != NULL) {
        p += nlen;
        const char *end = strchr(p, '"');
        if (!end) break;
        char *spec = strndup(p, (size_t)(end - p));
        p = end + 1;
        char *resolved = resolve_specifier(page, dir, spec);
        if (!resolved) {
            snprintf(reason, rsz, "unresolvable or out-of-jail module import '%s'", spec);
            free(spec);
            ok = false;
            break;
        }
        free(spec);
        if (!probe_visited_has(vis, resolved)) {
            probe_visited_add(vis, resolved);
            size_t flen = 0;
            char *msrc = jsgl_read_file_all(resolved, &flen);
            if (!msrc) {
                snprintf(reason, rsz, "cannot read module '%s'", resolved);
                free(resolved);
                ok = false;
                break;
            }
            bool child_lib = (page->ambient_web_dir && path_is_within(resolved, page->ambient_web_dir)) ||
                             realpath_matches_allowed_vibes_three(page, resolved);
            char *mdir = dirname_dup(resolved);
            ok = probe_check_esm_source(ctx, page, vis, msrc, flen, mdir, resolved,
                                        child_lib, allow_vibes_audio, reason, rsz);
            free(mdir);
            free(msrc);
        }
        free(resolved);
    }

    free(wrapped);
    return ok;
}

bool jsgl_page_probe(JSContextRef ctx, const char *html_path, const char *ambient_web_dir,
                     bool allow_vibes_audio, char *reason_buf, size_t reason_sz) {
    JsglPage page;
    memset(&page, 0, sizeof(page));
    char *real_html = realpath(html_path, NULL);
    if (!real_html) {
        snprintf(reason_buf, reason_sz, "cannot resolve html path: %s", html_path);
        return false;
    }
    page.html_path = real_html;
    page.base_dir = dirname_dup(real_html);
    page.ambient_web_dir = ambient_web_dir ? (realpath(ambient_web_dir, NULL) ?: strdup(ambient_web_dir)) : NULL;

    size_t hlen = 0;
    char *html = jsgl_read_file_all(real_html, &hlen);
    if (!html) {
        snprintf(reason_buf, reason_sz, "cannot read html file: %s", real_html);
        jsgl_page_free(&page);
        return false;
    }

    htmlDocPtr doc = htmlReadMemory(html, (int)hlen, real_html, "UTF-8",
                                    HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_NONET);
    free(html);
    if (!doc) {
        snprintf(reason_buf, reason_sz, "libxml2 parse failed");
        jsgl_page_free(&page);
        return false;
    }

    HtmlWalkOut walk;
    memset(&walk, 0, sizeof(walk));
    sb_init(&walk.css, 64);
    bool ok = probe_scan_html_tags(xmlDocGetRootElement(doc), &walk, reason_buf, reason_sz);
    xmlFreeDoc(doc);

    if (ok && walk.count == 0) {
        snprintf(reason_buf, reason_sz, "page has no <script> tags");
        ok = false;
    }

    /* Parse importmaps */
    for (size_t i = 0; ok && i < walk.count; i++) {
        if (strcasecmp(walk.items[i].type, "importmap") == 0 && walk.items[i].inline_code) {
            parse_importmap(ctx, &page, walk.items[i].inline_code);
        }
    }

    ProbeVisited vis = {0};
    for (size_t i = 0; ok && i < walk.count; i++) {
        JsglScriptTag *st = &walk.items[i];
        if (strcasecmp(st->type, "importmap") == 0) continue;
        bool is_module = (strcasecmp(st->type, "module") == 0);
        if (st->src && st->src[0]) {
            char *resolved = resolve_specifier(&page, page.base_dir, st->src);
            if (!resolved) {
                snprintf(reason_buf, reason_sz, "cannot resolve script src='%s'", st->src);
                ok = false;
                break;
            }
            bool is_lib = (page.ambient_web_dir && path_is_within(resolved, page.ambient_web_dir)) ||
                          realpath_matches_allowed_vibes_three(&page, resolved);
            size_t slen = 0;
            char *src = jsgl_read_file_all(resolved, &slen);
            if (!src) {
                snprintf(reason_buf, reason_sz, "cannot read script '%s'", resolved);
                free(resolved);
                ok = false;
                break;
            }
            if (is_module) {
                char *mdir = dirname_dup(resolved);
                ok = probe_check_esm_source(ctx, &page, &vis, src, slen, mdir, resolved,
                                            is_lib, allow_vibes_audio, reason_buf, reason_sz);
                free(mdir);
            } else {
                ok = probe_scan_js_tokens(src, slen, is_lib, allow_vibes_audio, reason_buf, reason_sz);
                if (ok) {
                    JSStringRef code = JSStringCreateWithUTF8CString(src);
                    JSStringRef url = JSStringCreateWithUTF8CString(resolved);
                    JSValueRef exc = NULL;
                    if (!JSCheckScriptSyntax(ctx, code, url, 1, &exc) || exc) {
                        snprintf(reason_buf, reason_sz, "syntax error in %s", resolved);
                        ok = false;
                    }
                    JSStringRelease(code);
                    JSStringRelease(url);
                }
            }
            free(src);
            free(resolved);
        } else if (st->inline_code && st->inline_code[0]) {
            if (is_module) {
                ok = probe_check_esm_source(ctx, &page, &vis, st->inline_code, strlen(st->inline_code),
                                            page.base_dir, page.html_path, false, allow_vibes_audio,
                                            reason_buf, reason_sz);
            } else {
                ok = probe_scan_js_tokens(st->inline_code, strlen(st->inline_code), false,
                                          allow_vibes_audio, reason_buf, reason_sz);
                if (ok) {
                    JSStringRef code = JSStringCreateWithUTF8CString(st->inline_code);
                    JSStringRef url = JSStringCreateWithUTF8CString(page.html_path);
                    JSValueRef exc = NULL;
                    if (!JSCheckScriptSyntax(ctx, code, url, 1, &exc) || exc) {
                        snprintf(reason_buf, reason_sz, "syntax error in inline script");
                        ok = false;
                    }
                    JSStringRelease(code);
                    JSStringRelease(url);
                }
            }
        }
    }

    for (size_t i = 0; i < vis.count; i++) free(vis.paths[i]);
    free(vis.paths);
    for (size_t i = 0; i < walk.count; i++) {
        free(walk.items[i].type);
        free(walk.items[i].src);
        free(walk.items[i].inline_code);
    }
    free(walk.items);
    free(walk.css.data);
    free(walk.title);
    jsgl_page_free(&page);
    return ok;
}

bool jsgl_esm_self_test(JSContextRef ctx) {
    /* 1. Transform synthetic ESM with named/aliased imports & exports */
    const char *sample =
        "import * as NS from 'mod_a';\n"
        "import { foo as bar, baz } from 'mod_b';\n"
        "export const answer = 42;\n"
        "export { answer as ans };\n";
    size_t len = 0;
    char *t = jsgl_esm_transform(sample, strlen(sample), &len);
    bool ok = t &&
              strstr(t, "const NS = __jsgl_import(\"mod_a\");") &&
              strstr(t, "const { foo: bar, baz } = __jsgl_import(\"mod_b\");") &&
              strstr(t, "Object.assign(__exports, { ans: answer });") &&
              strstr(t, "__exports.answer = answer;");
    free(t);
    if (!ok) return false;

    /* 2. Security: module jail escape MUST be rejected */
    {
        JsglPage p;
        memset(&p, 0, sizeof(p));
        p.base_dir = realpath(".", NULL);
        p.ambient_web_dir = realpath("web", NULL);
        char *esc1 = resolve_specifier(&p, p.base_dir, "/_ambient/../../../../../../etc/passwd");
        char *esc2 = resolve_specifier(&p, p.base_dir, "../../../../../../etc/passwd");
        char *esc3 = resolve_specifier(&p, p.base_dir, "https://example.com/evil.js");
        char *esc4 = resolve_specifier(&p, p.base_dir, "../../../../../../etc/three.min.js");
        jsgl_page_free(&p);
        if (esc1 || esc2 || esc3 || esc4) {
            free(esc1); free(esc2); free(esc3); free(esc4);
            fprintf(stderr, "esm_self_test: jail escape NOT blocked!\n");
            return false;
        }
    }

    /* 3. Circular import must terminate without stack overflow */
    {
        char tmpdir[] = "/tmp/jsgl-circ-XXXXXX";
        if (mkdtemp(tmpdir)) {
            char pa[PATH_MAX], pb[PATH_MAX];
            snprintf(pa, sizeof(pa), "%s/a.js", tmpdir);
            snprintf(pb, sizeof(pb), "%s/b.js", tmpdir);
            FILE *fa = fopen(pa, "w");
            FILE *fb = fopen(pb, "w");
            if (fa && fb) {
                fputs("import { b } from './b.js'; export const a = 1; export const gotB = b;\n", fa);
                fputs("import { a } from './a.js'; export const b = 2;\n", fb);
            }
            if (fa) fclose(fa);
            if (fb) fclose(fb);
            JsglPage p;
            memset(&p, 0, sizeof(p));
            p.base_dir = realpath(tmpdir, NULL);
            JSValueRef exc = NULL;
            JSValueRef mod = eval_esm_file(ctx, &p, pa, &exc);
            jsgl_page_free(&p);
            unlink(pa); unlink(pb); rmdir(tmpdir);
            if (exc || !mod || !JSValueIsObject(ctx, mod)) return false;
            if (jsgl_to_i32(ctx, jsgl_get_prop(ctx, (JSObjectRef)mod, "a")) != 1) return false;
        }
    }

    /* 4. Gate A --probe: must pass crystal-drift & signal-field, reject fetch/SharedWorker */
    {
        struct stat st;
        if (stat("sources/crystal-drift/index.html", &st) == 0 && stat("web/lib/three/three.module.js", &st) == 0) {
            char *wdir = realpath("web", NULL);
            char reason[256] = {0};
            bool pass_cd = jsgl_page_probe(ctx, "sources/crystal-drift/index.html", wdir, false, reason, sizeof(reason));
            if (!pass_cd) {
                fprintf(stderr, "esm_self_test: probe rejected crystal-drift: %s\n", reason);
                free(wdir);
                return false;
            }
            bool pass_sf = jsgl_page_probe(ctx, "sources/signal-field/index.html", wdir, false, reason, sizeof(reason));
            if (!pass_sf) {
                fprintf(stderr, "esm_self_test: probe rejected signal-field: %s\n", reason);
                free(wdir);
                return false;
            }
            /* Synthetic page using fetch() must be rejected */
            char tmpdir[] = "/tmp/jsgl-probe-XXXXXX";
            if (mkdtemp(tmpdir)) {
                char ph[PATH_MAX];
                snprintf(ph, sizeof(ph), "%s/index.html", tmpdir);
                FILE *fh = fopen(ph, "w");
                if (fh) {
                    fputs("<html><body><script>fetch('data.json').then(r=>r.json());</script></body></html>", fh);
                    fclose(fh);
                }
                bool pass_bad = jsgl_page_probe(ctx, ph, wdir, false, reason, sizeof(reason));
                unlink(ph); rmdir(tmpdir);
                if (pass_bad) {
                    fprintf(stderr, "esm_self_test: probe failed to reject fetch()\n");
                    free(wdir);
                    return false;
                }
            }
            free(wdir);
        }
    }

    /* 5. Actually evaluate real web/lib/three/three.module.js (+ three.core.js) if present */
    struct stat st;
    if (stat("web/lib/three/three.module.js", &st) == 0) {
        JsglPage p;
        memset(&p, 0, sizeof(p));
        p.base_dir = realpath("web/lib/three", NULL);
        p.ambient_web_dir = realpath("web", NULL);
        char *canon = realpath("web/lib/three/three.module.js", NULL);
        JSValueRef exc = NULL;
        JSValueRef mod = eval_esm_file(ctx, &p, canon, &exc);
        free(canon);
        jsgl_page_free(&p);
        if (exc || !mod || !JSValueIsObject(ctx, mod)) {
            jsgl_log_exception(ctx, exc, "esm_self_test(three.module.js)");
            return false;
        }
        JSValueRef wgl = jsgl_get_prop(ctx, (JSObjectRef)mod, "WebGLRenderer");
        JSValueRef im = jsgl_get_prop(ctx, (JSObjectRef)mod, "InstancedMesh");
        if (!wgl || !JSValueIsObject(ctx, wgl) || !im || !JSValueIsObject(ctx, im)) {
            return false;
        }
    }
    return true;
}
