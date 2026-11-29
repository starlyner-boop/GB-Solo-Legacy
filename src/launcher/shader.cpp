#include "shader.h"

#include <SDL.h>
#if defined(__ANDROID__)
#include <SDL_opengles2.h>
#define SOLO_GLES 1
#define SOLO_APIENTRY GL_APIENTRY
#else
#include <SDL_opengl.h>
#define SOLO_GLES 0
#define SOLO_APIENTRY APIENTRY
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "../third_party/stb_image.h"

namespace fs = std::filesystem;

#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_FRAMEBUFFER_BINDING
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_ARRAY_BUFFER_BINDING
#define GL_ARRAY_BUFFER_BINDING 0x8894
#endif
#ifndef GL_CURRENT_PROGRAM
#define GL_CURRENT_PROGRAM 0x8B8D
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_ACTIVE_ATTRIBUTES
#define GL_ACTIVE_ATTRIBUTES 0x8B89
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_ACTIVE_TEXTURE
#define GL_ACTIVE_TEXTURE 0x84E0
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_MIRRORED_REPEAT
#define GL_MIRRORED_REPEAT 0x8370
#endif
#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER 0x812D
#endif
#ifndef GL_VERTEX_ATTRIB_ARRAY_ENABLED
#define GL_VERTEX_ATTRIB_ARRAY_ENABLED 0x8622
#endif
#ifndef GL_MAX_VERTEX_ATTRIBS
#define GL_MAX_VERTEX_ATTRIBS 0x8869
#endif
#ifndef GL_RGBA32F
#define GL_RGBA32F 0x8814
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT 0x140B
#endif
#ifndef GL_SRGB8_ALPHA8
#define GL_SRGB8_ALPHA8 0x8C43
#endif
#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif
#ifndef GL_LINEAR_MIPMAP_LINEAR
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#endif

namespace solo {
namespace shader {

namespace {

/* --- fonctions OpenGL (chargées par SDL_GL_GetProcAddress) --------------- */

struct GL {
    void(SOLO_APIENTRY* ActiveTexture)(GLenum);
    void(SOLO_APIENTRY* AttachShader)(GLuint, GLuint);
    void(SOLO_APIENTRY* BindBuffer)(GLenum, GLuint);
    void(SOLO_APIENTRY* BindFramebuffer)(GLenum, GLuint);
    void(SOLO_APIENTRY* BindTexture)(GLenum, GLuint);
    GLenum(SOLO_APIENTRY* CheckFramebufferStatus)(GLenum);
    void(SOLO_APIENTRY* CompileShader)(GLuint);
    GLuint(SOLO_APIENTRY* CreateProgram)(void);
    GLuint(SOLO_APIENTRY* CreateShader)(GLenum);
    void(SOLO_APIENTRY* DeleteShader)(GLuint);
    void(SOLO_APIENTRY* Disable)(GLenum);
    void(SOLO_APIENTRY* DisableVertexAttribArray)(GLuint);
    void(SOLO_APIENTRY* DrawArrays)(GLenum, GLint, GLsizei);
    void(SOLO_APIENTRY* Enable)(GLenum);
    void(SOLO_APIENTRY* EnableVertexAttribArray)(GLuint);
    void(SOLO_APIENTRY* FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
    void(SOLO_APIENTRY* GenerateMipmap)(GLenum);
    void(SOLO_APIENTRY* GenFramebuffers)(GLsizei, GLuint*);
    void(SOLO_APIENTRY* GenTextures)(GLsizei, GLuint*);
    void(SOLO_APIENTRY* GetActiveAttrib)(GLuint, GLuint, GLsizei, GLsizei*, GLint*, GLenum*, char*);
    GLint(SOLO_APIENTRY* GetAttribLocation)(GLuint, const char*);
    GLenum(SOLO_APIENTRY* GetError)(void);
    void(SOLO_APIENTRY* GetIntegerv)(GLenum, GLint*);
    void(SOLO_APIENTRY* GetProgramInfoLog)(GLuint, GLsizei, GLsizei*, char*);
    void(SOLO_APIENTRY* GetProgramiv)(GLuint, GLenum, GLint*);
    void(SOLO_APIENTRY* GetShaderInfoLog)(GLuint, GLsizei, GLsizei*, char*);
    void(SOLO_APIENTRY* GetShaderiv)(GLuint, GLenum, GLint*);
    GLint(SOLO_APIENTRY* GetUniformLocation)(GLuint, const char*);
    void(SOLO_APIENTRY* GetVertexAttribiv)(GLuint, GLenum, GLint*);
    GLboolean(SOLO_APIENTRY* IsEnabled)(GLenum);
    void(SOLO_APIENTRY* LinkProgram)(GLuint);
    void(SOLO_APIENTRY* PixelStorei)(GLenum, GLint);
    void(SOLO_APIENTRY* ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
    void(SOLO_APIENTRY* ShaderSource)(GLuint, GLsizei, const char* const*, const GLint*);
    void(SOLO_APIENTRY* TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
    void(SOLO_APIENTRY* TexParameteri)(GLenum, GLenum, GLint);
    void(SOLO_APIENTRY* TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*);
    void(SOLO_APIENTRY* Uniform1f)(GLint, GLfloat);
    void(SOLO_APIENTRY* Uniform1i)(GLint, GLint);
    void(SOLO_APIENTRY* Uniform2f)(GLint, GLfloat, GLfloat);
    void(SOLO_APIENTRY* UniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*);
    void(SOLO_APIENTRY* UseProgram)(GLuint);
    void(SOLO_APIENTRY* VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
    void(SOLO_APIENTRY* Viewport)(GLint, GLint, GLsizei, GLsizei);
};
GL gl;

bool load_gl() {
    bool ok = true;
#define L(name)                                                              \
    *(void**)&gl.name = SDL_GL_GetProcAddress("gl" #name);                    \
    if (!gl.name) *(void**)&gl.name = SDL_GL_GetProcAddress("gl" #name "EXT"); \
    if (!gl.name) ok = false;
    L(ActiveTexture) L(AttachShader) L(BindBuffer) L(BindFramebuffer) L(BindTexture) L(CheckFramebufferStatus)
    L(CompileShader) L(CreateProgram) L(CreateShader) L(DeleteShader) L(Disable) L(DisableVertexAttribArray)
    L(DrawArrays) L(Enable) L(EnableVertexAttribArray) L(FramebufferTexture2D) L(GenerateMipmap) L(GenFramebuffers)
    L(GenTextures) L(GetActiveAttrib) L(GetAttribLocation) L(GetError) L(GetIntegerv) L(GetProgramInfoLog)
    L(GetProgramiv) L(GetShaderInfoLog) L(GetShaderiv) L(GetUniformLocation) L(GetVertexAttribiv) L(IsEnabled)
    L(LinkProgram) L(PixelStorei) L(ReadPixels) L(ShaderSource) L(TexImage2D) L(TexParameteri) L(TexSubImage2D)
    L(Uniform1f) L(Uniform1i) L(Uniform2f) L(UniformMatrix4fv) L(UseProgram) L(VertexAttribPointer) L(Viewport)
#undef L
    return ok;
}

/* --- fichiers ------------------------------------------------------------ */

std::string g_selected;
std::string g_error;

std::string root() {
#if defined(__ANDROID__)
    return "shaders"; /* assets de l'APK */
#else
    char* base = SDL_GetBasePath();
    std::string r = (fs::path(base ? base : "") / "shaders").generic_string();
    if (base) SDL_free(base);
    return r;
#endif
}

bool read_all(const std::string& path, std::string* out) {
    SDL_RWops* rw = SDL_RWFromFile(path.c_str(), "rb");
    if (!rw) return false;
    out->clear();
    char buf[16384];
    size_t n;
    while ((n = SDL_RWread(rw, buf, 1, sizeof(buf))) > 0) out->append(buf, n);
    SDL_RWclose(rw);
    return true;
}

std::string norm(const std::string& p) { return fs::path(p).lexically_normal().generic_string(); }
std::string dir_of(const std::string& p) {
    const size_t s = p.find_last_of('/');
    return s == std::string::npos ? std::string() : p.substr(0, s);
}
std::string join(const std::string& dir, const std::string& rel) {
    std::string r = rel;
    std::replace(r.begin(), r.end(), '\\', '/');
    return norm(dir.empty() ? r : dir + "/" + r);
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

/* --- preset --------------------------------------------------------------- */

enum ScaleType { SCALE_NONE, SCALE_SOURCE, SCALE_VIEWPORT, SCALE_ABSOLUTE };

struct Pass {
    std::string path;
    int linear = -1;  /* -1 = non précisé */
    GLint wrap = GL_CLAMP_TO_EDGE;
    ScaleType stx = SCALE_NONE, sty = SCALE_NONE;
    float sx = 1.0f, sy = 1.0f;
    bool float_fb = false, srgb_fb = false, mipmap = false;
    std::string alias;
    int fcmod = 0;
    /* objets OpenGL */
    GLuint prog = 0, fbo = 0, tex = 0;
    int w = 0, h = 0;
    std::vector<std::pair<GLint, int>> attribs; /* emplacement, 0 = sommet / 1 = coord. / 2 = couleur */
    std::map<std::string, GLint> uni;
    GLint loc(const std::string& n) {
        auto it = uni.find(n);
        if (it != uni.end()) return it->second;
        const GLint l = gl.GetUniformLocation(prog, n.c_str());
        uni[n] = l;
        return l;
    }
};

struct Lut {
    std::string name, path;
    bool linear = false, mipmap = false;
    GLint wrap = GL_CLAMP_TO_EDGE;
    GLuint tex = 0;
    int w = 0, h = 0;
};

struct Param {
    float value = 0.0f;
};

GLint wrap_mode(const std::string& v) {
    if (v == "repeat") return GL_REPEAT;
    if (v == "mirrored_repeat") return GL_MIRRORED_REPEAT;
#if !SOLO_GLES
    if (v == "clamp_to_border") return GL_CLAMP_TO_BORDER;
#endif
    return GL_CLAMP_TO_EDGE;
}

ScaleType scale_type(const std::string& v) {
    if (v == "source") return SCALE_SOURCE;
    if (v == "viewport") return SCALE_VIEWPORT;
    if (v == "absolute") return SCALE_ABSOLUTE;
    return SCALE_NONE;
}

bool truthy(const std::string& v) { return v == "true" || v == "1"; }

/* Lit « clé = valeur » (avec #reference), récursivement. */
bool parse_preset_kv(const std::string& path, std::map<std::string, std::string>* kv, std::string* base_dir, int depth) {
    std::string text;
    if (depth > 8 || !read_all(path, &text)) return false;
    size_t p = 0;
    while (p < text.size()) {
        size_t e = text.find('\n', p);
        if (e == std::string::npos) e = text.size();
        std::string line = trim(text.substr(p, e - p));
        p = e + 1;
        if (line.rfind("#reference", 0) == 0) {
            std::string ref = trim(line.substr(10));
            if (ref.size() >= 2 && ref.front() == '"') ref = ref.substr(1, ref.size() - 2);
            std::string sub_dir;
            if (!parse_preset_kv(join(dir_of(path), ref), kv, &sub_dir, depth + 1)) return false;
            continue;
        }
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (!v.empty() && v[0] == '"') {
            const size_t q = v.find('"', 1);
            v = v.substr(1, q == std::string::npos ? std::string::npos : q - 1);
        } else {
            const size_t c = v.find_first_of("#;");
            if (c != std::string::npos) v = trim(v.substr(0, c));
        }
        /* chemins relatifs au fichier qui les déclare */
        const bool is_path = (k.rfind("shader", 0) == 0 && k != "shaders" && k.find_first_not_of("0123456789", 6) == std::string::npos);
        if (is_path) v = join(dir_of(path), v);
        (*kv)[k] = v;
    }
    /* textures : chemins relatifs eux aussi */
    auto it = kv->find("textures");
    if (it != kv->end()) {
        std::string list = it->second;
        size_t a = 0;
        while (a <= list.size()) {
            size_t b = list.find(';', a);
            if (b == std::string::npos) b = list.size();
            const std::string name = trim(list.substr(a, b - a));
            a = b + 1;
            if (name.empty()) continue;
            auto t = kv->find(name);
            if (t != kv->end() && t->second.find("::") == std::string::npos && kv->find(name + "::resolved") == kv->end()) {
                t->second = join(dir_of(path), t->second);
                (*kv)[name + "::resolved"] = "1";
            }
        }
    }
    *base_dir = dir_of(path);
    return true;
}

/* --- état ----------------------------------------------------------------- */

struct Chain {
    bool loaded = false, failed = false;
    std::string preset;
    SDL_Renderer* renderer = nullptr;
    SDL_GLContext context = nullptr;
    std::vector<Pass> passes;
    std::vector<Lut> luts;
    std::map<std::string, Param> params;
    std::vector<std::string> param_order;
    GLuint orig = 0, stock = 0;
    std::vector<GLuint> history; /* images précédentes (Prev, Prev1..Prev6) */
    int history_len = 0;
    int in_w = 0, in_h = 0;
    unsigned frame = 0;
    std::vector<uint8_t> rgba;
};
Chain g;

std::string shader_log(GLuint obj, bool program) {
    GLint n = 0;
    if (program) gl.GetProgramiv(obj, GL_INFO_LOG_LENGTH, &n);
    else gl.GetShaderiv(obj, GL_INFO_LOG_LENGTH, &n);
    std::string s(n > 1 ? n : 1, '\0');
    if (program) gl.GetProgramInfoLog(obj, (GLsizei)s.size(), nullptr, &s[0]);
    else gl.GetShaderInfoLog(obj, (GLsizei)s.size(), nullptr, &s[0]);
    return s.c_str();
}

/* Version GLSL : la ligne #version doit rester la première. */
std::string version_line(std::string* src) {
    size_t p = 0;
    while (p < src->size()) {
        size_t e = src->find('\n', p);
        if (e == std::string::npos) e = src->size();
        const std::string line = trim(src->substr(p, e - p));
        if (line.rfind("#version", 0) == 0) {
            src->replace(p, e - p, "");
            const int v = atoi(line.c_str() + 8);
#if SOLO_GLES
            if (line.find("es") != std::string::npos) return line + "\n";
            return v >= 130 ? "#version 300 es\n" : "#version 100\n";
#else
            (void)v;
            return line + "\n";
#endif
        }
        p = e + 1;
    }
    return std::string();
}

/* #pragma parameter NOM "Description" défaut min max pas */
void collect_params(const std::string& src) {
    size_t p = 0;
    while ((p = src.find("#pragma parameter", p)) != std::string::npos) {
        size_t e = src.find('\n', p);
        if (e == std::string::npos) e = src.size();
        std::string rest = trim(src.substr(p + 17, e - p - 17));
        p = e;
        const size_t sp = rest.find_first_of(" \t");
        if (sp == std::string::npos) continue;
        const std::string name = rest.substr(0, sp);
        const size_t q2 = rest.rfind('"');
        if (q2 == std::string::npos) continue;
        const float def = (float)atof(rest.c_str() + q2 + 1);
        if (!g.params.count(name)) {
            g.params[name].value = def;
            g.param_order.push_back(name);
        }
    }
}

GLuint compile(const std::string& src_in, std::string* err) {
    std::string src = src_in;
    const std::string ver = version_line(&src);
    std::string common = "#define PARAMETER_UNIFORM\n";
#if SOLO_GLES
    const std::string fprec = "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n";
#else
    const std::string fprec;
#endif
    const std::string vs = ver + "#define VERTEX\n" + common + src;
    const std::string fs_ = ver + "#define FRAGMENT\n" + common + fprec + src;
    GLuint sh[2] = {gl.CreateShader(GL_VERTEX_SHADER), gl.CreateShader(GL_FRAGMENT_SHADER)};
    const std::string* code[2] = {&vs, &fs_};
    for (int i = 0; i < 2; i++) {
        const char* c = code[i]->c_str();
        gl.ShaderSource(sh[i], 1, &c, nullptr);
        gl.CompileShader(sh[i]);
        GLint ok = 0;
        gl.GetShaderiv(sh[i], GL_COMPILE_STATUS, &ok);
        if (!ok) {
            *err = std::string(i ? "fragment" : "vertex") + " shader: " + shader_log(sh[i], false);
            gl.DeleteShader(sh[0]);
            gl.DeleteShader(sh[1]);
            return 0;
        }
    }
    const GLuint prog = gl.CreateProgram();
    gl.AttachShader(prog, sh[0]);
    gl.AttachShader(prog, sh[1]);
    gl.LinkProgram(prog);
    gl.DeleteShader(sh[0]);
    gl.DeleteShader(sh[1]);
    GLint ok = 0;
    gl.GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        *err = "link: " + shader_log(prog, true);
        return 0;
    }
    return prog;
}

void tex_params(GLuint tex, bool linear, GLint wrap, bool mipmap) {
    gl.BindTexture(GL_TEXTURE_2D, tex);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmap ? GL_LINEAR_MIPMAP_LINEAR : linear ? GL_LINEAR : GL_NEAREST);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
}

GLuint new_texture(int w, int h, const void* data) {
    GLuint t = 0;
    gl.GenTextures(1, &t);
    gl.BindTexture(GL_TEXTURE_2D, t);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    tex_params(t, false, GL_CLAMP_TO_EDGE, false);
    return t;
}

void find_attribs(Pass& p) {
    GLint n = 0;
    gl.GetProgramiv(p.prog, GL_ACTIVE_ATTRIBUTES, &n);
    for (GLint i = 0; i < n; i++) {
        char name[128];
        GLint size = 0;
        GLenum type = 0;
        gl.GetActiveAttrib(p.prog, (GLuint)i, sizeof(name), nullptr, &size, &type, name);
        const GLint l = gl.GetAttribLocation(p.prog, name);
        if (l < 0) continue;
        const std::string s = name;
        if (s == "VertexCoord") p.attribs.push_back({l, 0});
        else if (s == "COLOR" || s == "Color") p.attribs.push_back({l, 2});
        else if (s.size() >= 8 && s.compare(s.size() - 8, 8, "TexCoord") == 0) p.attribs.push_back({l, 1});
    }
}

bool load_chain(const std::string& rel) {
    g.passes.clear();
    g.luts.clear();
    g.params.clear();
    g.param_order.clear();
    g.history.clear();
    g.history_len = 0;
    const std::string path = norm(root() + "/" + rel);
    std::map<std::string, std::string> kv;
    std::string base;
    const bool single = rel.size() > 5 && rel.compare(rel.size() - 5, 5, ".glsl") == 0;
    if (single) {
        kv["shaders"] = "1";
        kv["shader0"] = path;
    } else if (!parse_preset_kv(path, &kv, &base, 0)) {
        g_error = "cannot read " + rel;
        return false;
    }
    const int n = atoi(kv["shaders"].c_str());
    if (n <= 0 || n > 26) {
        g_error = "invalid preset: " + rel;
        return false;
    }
    auto get = [&](const std::string& k) -> std::string {
        auto it = kv.find(k);
        return it == kv.end() ? std::string() : it->second;
    };
    std::string all_src;
    for (int i = 0; i < n; i++) {
        Pass p;
        const std::string I = std::to_string(i);
        p.path = get("shader" + I);
        const std::string lin = get("filter_linear" + I);
        if (!lin.empty()) p.linear = truthy(lin) ? 1 : 0;
        p.wrap = wrap_mode(get("wrap_mode" + I));
        const std::string st = get("scale_type" + I);
        p.stx = p.sty = scale_type(st);
        if (!get("scale_type_x" + I).empty()) p.stx = scale_type(get("scale_type_x" + I));
        if (!get("scale_type_y" + I).empty()) p.sty = scale_type(get("scale_type_y" + I));
        const std::string sc = get("scale" + I);
        if (!sc.empty()) p.sx = p.sy = (float)atof(sc.c_str());
        if (!get("scale_x" + I).empty()) p.sx = (float)atof(get("scale_x" + I).c_str());
        if (!get("scale_y" + I).empty()) p.sy = (float)atof(get("scale_y" + I).c_str());
        if (p.stx == SCALE_NONE && p.sty == SCALE_NONE && !sc.empty()) p.stx = p.sty = SCALE_SOURCE;
        p.float_fb = truthy(get("float_framebuffer" + I));
        p.srgb_fb = truthy(get("srgb_framebuffer" + I));
        p.mipmap = truthy(get("mipmap_input" + I));
        p.alias = get("alias" + I);
        p.fcmod = atoi(get("frame_count_mod" + I).c_str());
        std::string src;
        if (!read_all(p.path, &src)) {
            g_error = "cannot read " + p.path;
            return false;
        }
        collect_params(src);
        all_src += src;
        std::string err;
        p.prog = compile(src, &err);
        if (!p.prog) {
            g_error = fs::path(p.path).filename().string() + ": " + err;
            return false;
        }
        find_attribs(p);
        g.passes.push_back(std::move(p));
    }
    /* valeurs des paramètres données par le preset */
    for (auto& [name, prm] : g.params) {
        const std::string v = get(name);
        if (!v.empty()) prm.value = (float)atof(v.c_str());
    }
    /* textures LUT */
    const std::string list = get("textures");
    size_t a = 0;
    while (a < list.size()) {
        size_t b = list.find(';', a);
        if (b == std::string::npos) b = list.size();
        Lut l;
        l.name = trim(list.substr(a, b - a));
        a = b + 1;
        if (l.name.empty()) continue;
        l.path = get(l.name);
        l.linear = truthy(get(l.name + "_linear"));
        l.mipmap = truthy(get(l.name + "_mipmap"));
        l.wrap = wrap_mode(get(l.name + "_wrap_mode"));
        std::string data;
        int ch = 0;
        stbi_uc* px = nullptr;
        if (read_all(l.path, &data))
            px = stbi_load_from_memory((const stbi_uc*)data.data(), (int)data.size(), &l.w, &l.h, &ch, 4);
        if (!px) {
            g_error = "cannot load texture " + l.path;
            return false;
        }
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
#if !SOLO_GLES
        gl.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
#endif
        l.tex = new_texture(l.w, l.h, px);
        stbi_image_free(px);
        if (l.mipmap) gl.GenerateMipmap(GL_TEXTURE_2D);
        tex_params(l.tex, l.linear, l.wrap, l.mipmap);
        g.luts.push_back(l);
    }
    /* images précédentes demandées par le shader ? */
    for (int k = 6; k >= 0 && !g.history_len; k--) {
        const std::string nm = k ? "Prev" + std::to_string(k) + "Texture" : "PrevTexture";
        if (all_src.find(nm) != std::string::npos) g.history_len = k + 1;
    }
    /* passe finale « stock » (si la dernière passe a sa propre échelle) */
    static const char* kStock =
        "#if defined(VERTEX)\n"
        "attribute vec4 VertexCoord; attribute vec4 TexCoord; varying vec2 uv; uniform mat4 MVPMatrix;\n"
        "void main() { gl_Position = MVPMatrix * VertexCoord; uv = TexCoord.xy; }\n"
        "#elif defined(FRAGMENT)\n"
        "varying vec2 uv; uniform sampler2D Texture;\n"
        "void main() { gl_FragColor = texture2D(Texture, uv); }\n"
        "#endif\n";
    if (g.passes.back().stx != SCALE_NONE || g.passes.back().sty != SCALE_NONE) {
        Pass p;
        std::string err;
        p.prog = compile(kStock, &err);
        if (!p.prog) {
            g_error = "stock: " + err;
            return false;
        }
        find_attribs(p);
        g.passes.push_back(std::move(p));
    }
    fprintf(stderr, "[SOLO] Shader %s : %d passe(s), %d texture(s), %d paramètre(s)\n", rel.c_str(), (int)g.passes.size(),
            (int)g.luts.size(), (int)g.params.size());
    return true;
}

/* Taille de sortie d'une passe. */
void pass_size(const Pass& p, int src_w, int src_h, int vp_w, int vp_h, int* w, int* h) {
    auto one = [](ScaleType t, float s, int src, int vp) {
        switch (t) {
            case SCALE_VIEWPORT: return (int)lroundf(vp * s);
            case SCALE_ABSOLUTE: return (int)lroundf(s);
            case SCALE_SOURCE: return (int)lroundf(src * s);
            default: return src;
        }
    };
    *w = one(p.stx, p.sx, src_w, vp_w);
    *h = one(p.sty, p.sy, src_h, vp_h);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
    if (*w > 8192) *w = 8192;
    if (*h > 8192) *h = 8192;
}

void ensure_fbo(Pass& p, int w, int h) {
    if (p.fbo && p.w == w && p.h == h) return;
    if (!p.fbo) {
        gl.GenFramebuffers(1, &p.fbo);
        gl.GenTextures(1, &p.tex);
    }
    p.w = w;
    p.h = h;
    gl.BindTexture(GL_TEXTURE_2D, p.tex);
    gl.BindFramebuffer(GL_FRAMEBUFFER, p.fbo);
    bool done = false;
    if (p.float_fb) {
#if SOLO_GLES
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
#else
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
#endif
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p.tex, 0);
        done = gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
#if !SOLO_GLES
    if (!done && p.srgb_fb) {
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p.tex, 0);
        done = gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
#endif
    if (!done) {
        p.srgb_fb = false;
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p.tex, 0);
    }
    tex_params(p.tex, false, GL_CLAMP_TO_EDGE, false);
}

void to_rgba(const void* pixels, int pitch, int w, int h, PixelFormat fmt) {
    g.rgba.resize((size_t)w * h * 4);
    uint8_t* o = g.rgba.data();
    for (int y = 0; y < h; y++) {
        const uint8_t* row = (const uint8_t*)pixels + (size_t)y * pitch;
        if (fmt == PIX_ARGB8888) {
            const uint32_t* r = (const uint32_t*)row;
            for (int x = 0; x < w; x++, o += 4) {
                const uint32_t c = r[x];
                o[0] = (uint8_t)(c >> 16);
                o[1] = (uint8_t)(c >> 8);
                o[2] = (uint8_t)c;
                o[3] = 255;
            }
        } else {
            const uint16_t* r = (const uint16_t*)row;
            for (int x = 0; x < w; x++, o += 4) {
                const uint16_t c = r[x];
                const int R = c & 31, G = (c >> 5) & 31, B = (c >> 10) & 31;
                o[0] = (uint8_t)((R << 3) | (R >> 2));
                o[1] = (uint8_t)((G << 3) | (G >> 2));
                o[2] = (uint8_t)((B << 3) | (B >> 2));
                o[3] = 255;
            }
        }
    }
}

/* État OpenGL de SDL, rendu tel quel après nos passes. */
struct Saved {
    GLint program = 0, active = 0, fbo = 0, buffer = 0, viewport[4] = {}, unpack = 4, row_length = 0;
    GLint tex[16] = {};
    GLboolean blend = 0, scissor = 0, cull = 0, depth = 0;
#if !SOLO_GLES
    GLboolean srgb = 0;
#endif
    std::vector<GLint> attrib_on;
};

void save_state(Saved& s, int units, int nattr) {
    gl.GetIntegerv(GL_CURRENT_PROGRAM, &s.program);
    gl.GetIntegerv(GL_ACTIVE_TEXTURE, &s.active);
    gl.GetIntegerv(GL_FRAMEBUFFER_BINDING, &s.fbo);
    gl.GetIntegerv(GL_ARRAY_BUFFER_BINDING, &s.buffer);
    gl.GetIntegerv(GL_VIEWPORT, s.viewport);
    gl.GetIntegerv(GL_UNPACK_ALIGNMENT, &s.unpack);
#if !SOLO_GLES
    gl.GetIntegerv(GL_UNPACK_ROW_LENGTH, &s.row_length);
#endif
    for (int u = 0; u < units; u++) {
        gl.ActiveTexture(GL_TEXTURE0 + u);
        gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &s.tex[u]);
    }
    s.blend = gl.IsEnabled(GL_BLEND);
    s.scissor = gl.IsEnabled(GL_SCISSOR_TEST);
    s.cull = gl.IsEnabled(GL_CULL_FACE);
    s.depth = gl.IsEnabled(GL_DEPTH_TEST);
#if !SOLO_GLES
    s.srgb = gl.IsEnabled(GL_FRAMEBUFFER_SRGB);
#endif
    s.attrib_on.assign(nattr, 0);
    for (int i = 0; i < nattr; i++) gl.GetVertexAttribiv((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &s.attrib_on[i]);
}

void restore_state(const Saved& s, int units) {
    for (int i = 0; i < (int)s.attrib_on.size(); i++) {
        if (s.attrib_on[i]) gl.EnableVertexAttribArray((GLuint)i);
        else gl.DisableVertexAttribArray((GLuint)i);
    }
    for (int u = units - 1; u >= 0; u--) {
        gl.ActiveTexture(GL_TEXTURE0 + u);
        gl.BindTexture(GL_TEXTURE_2D, (GLuint)s.tex[u]);
    }
    gl.ActiveTexture((GLenum)s.active);
    gl.UseProgram((GLuint)s.program);
    gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)s.fbo);
    gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)s.buffer);
    gl.Viewport(s.viewport[0], s.viewport[1], s.viewport[2], s.viewport[3]);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, s.unpack);
#if !SOLO_GLES
    gl.PixelStorei(GL_UNPACK_ROW_LENGTH, s.row_length);
#endif
    if (s.blend) gl.Enable(GL_BLEND);
    if (s.scissor) gl.Enable(GL_SCISSOR_TEST);
    if (s.cull) gl.Enable(GL_CULL_FACE);
    if (s.depth) gl.Enable(GL_DEPTH_TEST);
#if !SOLO_GLES
    if (s.srgb) gl.Enable(GL_FRAMEBUFFER_SRGB);
    else gl.Disable(GL_FRAMEBUFFER_SRGB);
#endif
}

bool supported_renderer(SDL_Renderer* r) {
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(r, &info) != 0 || !info.name) return false;
    return !strcmp(info.name, "opengl") || !strcmp(info.name, "opengles2");
}

}  // namespace

/* --- API ------------------------------------------------------------------ */

/* Sélection des presets les plus utilisés du pack libretro (le pack complet
 * reste dans shaders/ pour leurs dépendances). Les presets perso vont dans
 * shaders/custom/ et s'ajoutent à la liste. */
struct Curated {
    const char* rel;
    const char* label;
};
static const Curated kCurated[] = {
    {"crt/zfast-crt.glslp", "CRT - Light (zfast)"},
    {"crt/crt-easymode.glslp", "CRT - Easymode"},
    {"crt/crt-geom.glslp", "CRT - Geom (curved)"},
    {"crt/crt-lottes.glslp", "CRT - Lottes"},
    {"crt/crt-guest-dr-venom.glslp", "CRT - Guest (Dr. Venom)"},
    {"crt/crt-royale.glslp", "CRT - Royale (heavy)"},
    {"handheld/gameboy.glslp", "Game Boy - DMG green screen"},
    {"handheld/lcd-grid-v2-gbc-color.glslp", "LCD - Game Boy Color"},
    {"handheld/lcd-grid-v2-gba-color.glslp", "LCD - Game Boy Advance"},
    {"handheld/zfast-lcd.glslp", "LCD - Light (zfast)"},
    {"handheld/lcd3x.glslp", "LCD - 3x grid"},
    {"interpolation/sharp-bilinear-simple.glslp", "Sharp pixels (bilinear)"},
    {"xbrz/xbrz-freescale.glslp", "Smooth - xBRZ"},
    {"scalefx/scalefx.glslp", "Smooth - ScaleFX"},
};

std::vector<std::string> list_presets() {
    std::vector<std::string> out;
    for (const Curated& c : kCurated) {
#if defined(__ANDROID__)
        SDL_RWops* rw = SDL_RWFromFile((root() + "/" + c.rel).c_str(), "rb");
        if (!rw) continue;
        SDL_RWclose(rw);
#else
        std::error_code ec;
        if (!fs::exists(fs::path(root()) / c.rel, ec)) continue;
#endif
        out.push_back(c.rel);
    }
#if !defined(__ANDROID__)
    std::vector<std::string> custom;
    std::error_code ec;
    const fs::path r = root();
    for (fs::recursive_directory_iterator it(r / "custom", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        if (it->path().extension() != ".glslp") continue;
        custom.push_back(it->path().lexically_relative(r).generic_string());
    }
    std::sort(custom.begin(), custom.end());
    out.insert(out.end(), custom.begin(), custom.end());
#endif
    return out;
}

std::string display_name(const std::string& rel) {
    if (rel.empty()) return "None";
    for (const Curated& c : kCurated)
        if (rel == c.rel) return c.label;
    std::string s = rel;
    if (s.compare(0, 7, "custom/") == 0) s = s.substr(7);
    const size_t dot = s.rfind('.');
    if (dot != std::string::npos) s.resize(dot);
    std::string o;
    for (char c : s) {
        if (c == '/') o += " / ";
        else o += c;
    }
    return o;
}

void select(const std::string& rel) {
    if (rel == g_selected) return;
    g_selected = rel;
    g.loaded = g.failed = false; /* rechargé au prochain affichage */
    g_error.clear();
}

const std::string& selected() { return g_selected; }

std::string last_error() { return g_error; }

void reset() {
    /* le contexte OpenGL disparaît avec le renderer : on oublie les objets */
    const std::string keep = g_selected;
    g = Chain();
    g_selected = keep;
}

bool present(SDL_Renderer* renderer, const void* pixels, int pitch, int w, int h, PixelFormat fmt, const SDL_Rect* vp) {
    if (g_selected.empty() || !renderer || !pixels || !vp || vp->w <= 0 || vp->h <= 0) return false;
    SDL_RenderFlush(renderer); /* le fond (SDL_RenderClear) avant nos passes */
    if (g.renderer != renderer || g.context != SDL_GL_GetCurrentContext()) {
        if (g.renderer) reset();
        if (!supported_renderer(renderer)) {
            g.failed = true;
            g.renderer = renderer;
            g_error = "the game renderer is not OpenGL";
        }
    }
    if (g.failed && g.renderer == renderer) return false;
    if (!g.loaded) {
        g.renderer = renderer;
        g.context = SDL_GL_GetCurrentContext();
        if (!load_gl()) {
            g.failed = true;
            g_error = "OpenGL functions unavailable";
            fprintf(stderr, "[SOLO] Shader : %s\n", g_error.c_str());
            return false;
        }
        GLint max_attr = 8;
        gl.GetIntegerv(GL_MAX_VERTEX_ATTRIBS, &max_attr);
        Saved s;
        save_state(s, 1, max_attr > 16 ? 16 : max_attr);
        g_error.clear();
        const bool ok = load_chain(g_selected);
        restore_state(s, 1);
        if (!ok) {
            g.failed = true;
            fprintf(stderr, "[SOLO] Shader %s : %s\n", g_selected.c_str(), g_error.c_str());
            return false;
        }
        g.loaded = true;
        g.preset = g_selected;
    }

    /* taille de sortie, en pixels réels de la fenêtre */
    int out_w = 0, out_h = 0;
    SDL_GetRendererOutputSize(renderer, &out_w, &out_h);
    float scx = 1.0f, scy = 1.0f;
    SDL_RenderGetScale(renderer, &scx, &scy);
    SDL_Rect rv;
    SDL_RenderGetViewport(renderer, &rv);
    const int vx = (int)lroundf((rv.x + vp->x) * scx), vy = (int)lroundf((rv.y + vp->y) * scy);
    const int vw = (int)lroundf(vp->w * scx), vh = (int)lroundf(vp->h * scy);

    GLint max_attr = 8;
    gl.GetIntegerv(GL_MAX_VERTEX_ATTRIBS, &max_attr);
    const int nattr = max_attr > 16 ? 16 : max_attr;
    const int units = 16;
    Saved saved;
    save_state(saved, units, nattr);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_SCISSOR_TEST);
    gl.Disable(GL_CULL_FACE);
    gl.Disable(GL_DEPTH_TEST);
    gl.BindBuffer(GL_ARRAY_BUFFER, 0);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
#if !SOLO_GLES
    gl.PixelStorei(GL_UNPACK_ROW_LENGTH, 0); /* SDL le laisse à la largeur de ses textures */
#endif

    /* image du jeu -> texture « Orig » (+ historique) */
    to_rgba(pixels, pitch, w, h, fmt);
    gl.ActiveTexture(GL_TEXTURE0);
    if (g.history_len > 0) {
        if (g.history.empty() || g.in_w != w || g.in_h != h) {
            g.history.clear();
            for (int i = 0; i <= g.history_len; i++) g.history.push_back(new_texture(w, h, g.rgba.data()));
            g.in_w = w;
            g.in_h = h;
        }
        /* rotation : la plus ancienne devient l'image courante */
        std::rotate(g.history.rbegin(), g.history.rbegin() + 1, g.history.rend());
        g.orig = g.history[0];
    } else if (!g.orig) {
        g.orig = new_texture(w, h, nullptr);
        g.in_w = g.in_h = 0;
    }
    gl.BindTexture(GL_TEXTURE_2D, g.orig);
    if (g.in_w != w || g.in_h != h) {
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, g.rgba.data());
        g.in_w = w;
        g.in_h = h;
    } else {
        gl.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, g.rgba.data());
    }

    static const GLfloat kVert[16] = {0, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0, 1, 1, 1, 0, 1};
    static const GLfloat kTex[16] = {0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0};
    static const GLfloat kTexFlip[16] = {0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
    static const GLfloat kColor[16] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    static const GLfloat kMvp[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, -1, 0, -1, -1, 0, 1};

    GLuint src_tex = g.orig;
    int src_w = w, src_h = h;
    const int np = (int)g.passes.size();
    for (int i = 0; i < np; i++) {
        Pass& p = g.passes[i];
        const bool last = i == np - 1;
        int ow = vw, oh = vh;
        if (!last) {
            pass_size(p, src_w, src_h, vw, vh, &ow, &oh);
            ensure_fbo(p, ow, oh);
            gl.BindFramebuffer(GL_FRAMEBUFFER, p.fbo);
            gl.Viewport(0, 0, ow, oh);
        } else {
            gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)saved.fbo);
            gl.Viewport(vx, out_h - vy - vh, vw, vh);
        }
#if !SOLO_GLES
        if (!last && p.srgb_fb) gl.Enable(GL_FRAMEBUFFER_SRGB);
        else gl.Disable(GL_FRAMEBUFFER_SRGB);
#endif
        gl.UseProgram(p.prog);
        int unit = 0;
        auto bind = [&](const std::string& name, GLuint tex, int tw, int th, int iw, int ih) {
            const GLint l = p.loc(name + "Texture");
            const GLint ls = p.loc(name + "TextureSize"), li = p.loc(name + "InputSize");
            if (ls >= 0) gl.Uniform2f(ls, (float)tw, (float)th);
            if (li >= 0) gl.Uniform2f(li, (float)iw, (float)ih);
            if (l < 0 || unit >= units) return;
            gl.ActiveTexture(GL_TEXTURE0 + unit);
            gl.BindTexture(GL_TEXTURE_2D, tex);
            gl.Uniform1i(l, unit);
            unit++;
        };
        /* entrée de la passe */
        gl.ActiveTexture(GL_TEXTURE0);
        if (p.mipmap) {
            gl.BindTexture(GL_TEXTURE_2D, src_tex);
            gl.GenerateMipmap(GL_TEXTURE_2D);
        }
        tex_params(src_tex, p.linear == 1, p.wrap, p.mipmap);
        if (p.loc("Texture") >= 0) gl.Uniform1i(p.loc("Texture"), 0);
        unit = 1;
        if (p.loc("TextureSize") >= 0) gl.Uniform2f(p.loc("TextureSize"), (float)src_w, (float)src_h);
        if (p.loc("InputSize") >= 0) gl.Uniform2f(p.loc("InputSize"), (float)src_w, (float)src_h);
        if (p.loc("OutputSize") >= 0) gl.Uniform2f(p.loc("OutputSize"), (float)ow, (float)oh);
        const unsigned fc = p.fcmod > 0 ? g.frame % (unsigned)p.fcmod : g.frame;
        if (p.loc("FrameCount") >= 0) gl.Uniform1i(p.loc("FrameCount"), (GLint)fc);
        if (p.loc("FrameDirection") >= 0) gl.Uniform1i(p.loc("FrameDirection"), 1);
        if (p.loc("MVPMatrix") >= 0) gl.UniformMatrix4fv(p.loc("MVPMatrix"), 1, GL_FALSE, kMvp);
        bind("Orig", g.orig, w, h, w, h);
        /* PassPrevN : sortie de la passe i-N (i-N = -1 : l'image d'origine) */
        for (int k = 1; k <= i + 1 && k <= 8; k++) {
            const int j = i - k;
            if (j < 0) bind("PassPrev" + std::to_string(k), g.orig, w, h, w, h);
            else bind("PassPrev" + std::to_string(k), g.passes[j].tex, g.passes[j].w, g.passes[j].h, g.passes[j].w, g.passes[j].h);
        }
        /* PassN et alias : sorties des passes précédentes */
        for (int j = 0; j < i; j++) {
            const Pass& q = g.passes[j];
            bind("Pass" + std::to_string(j + 1), q.tex, q.w, q.h, q.w, q.h);
            if (!q.alias.empty()) bind(q.alias, q.tex, q.w, q.h, q.w, q.h);
        }
        /* images précédentes */
        for (int k = 0; k < g.history_len && k + 1 < (int)g.history.size(); k++)
            bind(k ? "Prev" + std::to_string(k) : std::string("Prev"), g.history[k + 1], w, h, w, h);
        /* textures LUT */
        for (const Lut& l : g.luts) {
            const GLint loc = p.loc(l.name);
            if (loc < 0 || unit >= units) continue;
            gl.ActiveTexture(GL_TEXTURE0 + unit);
            gl.BindTexture(GL_TEXTURE_2D, l.tex);
            gl.Uniform1i(loc, unit);
            unit++;
        }
        for (const std::string& name : g.param_order) {
            const GLint l = p.loc(name);
            if (l >= 0) gl.Uniform1f(l, g.params[name].value);
        }
        for (auto [l, kind] : p.attribs) {
            gl.EnableVertexAttribArray((GLuint)l);
            gl.VertexAttribPointer((GLuint)l, 4, GL_FLOAT, GL_FALSE, 0,
                                   kind == 0 ? kVert : kind == 2 ? kColor : last ? kTexFlip : kTex);
        }
        gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        for (auto [l, kind] : p.attribs) gl.DisableVertexAttribArray((GLuint)l);
        gl.ActiveTexture(GL_TEXTURE0);
        if (!last) {
            src_tex = p.tex;
            src_w = ow;
            src_h = oh;
        }
    }
    /* test automatisé : capture du résultat */
    if (const char* shot = getenv("GBSOLO_SHADER_SHOT")) {
        const char* at = getenv("GBSOLO_SHADER_SHOT_FRAME");
        if (g.frame == (unsigned)(at ? atoi(at) : 120)) {
            std::vector<uint8_t> px((size_t)vw * vh * 4);
            gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)saved.fbo);
            gl.ReadPixels(vx, out_h - vy - vh, vw, vh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, vw, vh, 32, SDL_PIXELFORMAT_ABGR8888);
            if (s) {
                for (int y = 0; y < vh; y++)
                    memcpy((uint8_t*)s->pixels + (size_t)y * s->pitch, px.data() + (size_t)(vh - 1 - y) * vw * 4, (size_t)vw * 4);
                SDL_SaveBMP(s, shot);
                SDL_FreeSurface(s);
            }
        }
    }
    g.frame++;
    restore_state(saved, units);
    return true;
}

}  // namespace shader
}  // namespace solo

extern "C" bool solo_shader_present_argb(SDL_Renderer* renderer, const void* pixels, int pitch, int w, int h,
                                         const SDL_Rect* viewport) {
    return solo::shader::present(renderer, pixels, pitch, w, h, solo::shader::PIX_ARGB8888, viewport);
}
