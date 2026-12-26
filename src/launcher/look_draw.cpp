/* GB Solo Legacy — dessin du lanceur : couleurs, polices, icônes, cartouches
 * (voir look.h). */
#include "look.h"
#include "look_internal.h"

#include <SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <map>

#include "solo_gen1.h"

/* Copie privée de stb_truetype : noms des jeux sur les cartouches. */
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

namespace solo {
namespace look {

float S = 1.0f, W = 1180.0f, H = 740.0f;
bool compact = false;
Theme T;
ImDrawList* dl = nullptr;

/* ------------------------------------------------------------------------ */
/* Couleurs                                                                  */
/* ------------------------------------------------------------------------ */
namespace {
struct Lab {
    float l, a, b;
};
float to_linear(float c) { return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
float to_srgb(float c) {
    c = c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
    return c < 0.0f ? 0.0f : c > 1.0f ? 1.0f : c;
}
Lab oklab(ImU32 c) {
    const float r = to_linear((c & 255) / 255.0f), g = to_linear(((c >> 8) & 255) / 255.0f),
                b = to_linear(((c >> 16) & 255) / 255.0f);
    const float l = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
            1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
            0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}
ImU32 rgb(Lab c) {
    float l = c.l + 0.3963377774f * c.a + 0.2158037573f * c.b;
    float m = c.l - 0.1055613458f * c.a - 0.0638541728f * c.b;
    float s = c.l - 0.0894841775f * c.a - 1.2914855480f * c.b;
    l *= l * l;
    m *= m * m;
    s *= s * s;
    const float r = 4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
    const float g = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
    const float b = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;
    return IM_COL32((int)(to_srgb(r) * 255.0f + 0.5f), (int)(to_srgb(g) * 255.0f + 0.5f), (int)(to_srgb(b) * 255.0f + 0.5f), 255);
}
constexpr ImU32 hex(uint32_t c) { return IM_COL32((c >> 16) & 255, (c >> 8) & 255, c & 255, 255); }
constexpr ImU32 white(float a) { return IM_COL32(255, 255, 255, (int)(a * 255.0f + 0.5f)); }
constexpr ImU32 black(float a) { return IM_COL32(0, 0, 0, (int)(a * 255.0f + 0.5f)); }
}  // namespace

/* Mélange dans l'espace OKLab : `k` de a, le reste de b. */
ImU32 mix(ImU32 a, ImU32 b, float k) {
    const Lab x = oklab(a), y = oklab(b);
    return rgb({x.l * k + y.l * (1 - k), x.a * k + y.a * (1 - k), x.b * k + y.b * (1 - k)});
}

ImU32 fade(ImU32 c, float a) {
    const int v = (int)(((c >> 24) & 255) * a + 0.5f);
    return (c & 0x00FFFFFFu) | ((ImU32)(v < 0 ? 0 : v > 255 ? 255 : v) << 24);
}

ImU32 lerp(ImU32 a, ImU32 b, float t) {
    ImU32 o = 0;
    for (int s = 0; s < 32; s += 8) {
        const float x = (float)((a >> s) & 255), y = (float)((b >> s) & 255);
        o |= (ImU32)(int)(x + (y - x) * t + 0.5f) << s;
    }
    return o;
}

const GameArt& art(int game) {
    static const GameArt kArt[GAME_COUNT] = {
        {"Red", "Game Boy, 1996", hex(0xd8322f), false},
        {"Blue", "Game Boy, 1996", hex(0x2f62d9), false},
        {"Yellow", "Game Boy Color, 1998", hex(0xf2c21a), false},
        {"Gold", "Game Boy Color, 2000", hex(0xc9962e), false},
        {"Silver", "Game Boy Color, 2000", hex(0x9aa5b5), false},
        {"Crystal", "Game Boy Color, 2001", hex(0x4fb3df), true},
        {"Ruby", "Game Boy Advance, 2003", hex(0xc42343), true},
        {"Sapphire", "Game Boy Advance, 2003", hex(0x2b57c4), true},
        {"Emerald", "Game Boy Advance, 2005", hex(0x1f9d63), true},
        {"FireRed", "Game Boy Advance, 2004", hex(0xe2622a), false},
        {"LeafGreen", "Game Boy Advance, 2004", hex(0x6fae35), false},
    };
    return kArt[game < 0 || game >= GAME_COUNT ? 0 : game];
}

void theme_set(bool dark, ImU32 game) {
    Theme t;
    t.dark = dark;
    t.ink = dark ? hex(0xffffff) : hex(0x141416);
    t.ink2 = dark ? white(0.80f) : fade(hex(0x141416), 0.78f);
    t.line = dark ? white(0.18f) : fade(hex(0x141416), 0.16f);
    t.cell = dark ? black(0.26f) : white(0.62f);
    t.fill = dark ? white(0.14f) : fade(hex(0x141416), 0.09f);
    t.solid = dark ? hex(0x262629) : hex(0xffffff);
    t.go = dark ? hex(0xffd33e) : hex(0x141416);
    t.go_ink = dark ? hex(0x1f1600) : hex(0xffd33e);
    t.bad = dark ? hex(0xffc9c4) : hex(0x94140f); /* lisible sur le fond de tous les jeux */
    t.bad_solid = dark ? hex(0xff9c94) : hex(0xb3201a);
    t.destructive = hex(0xc92a22);
    t.badge = hex(0xd8302a);
    t.tab = dark ? fade(hex(0x1e1e20), 0.45f) : white(0.55f);
    t.tab_line = dark ? white(0.16f) : white(0.70f);
    t.tab_on = dark ? white(0.24f) : hex(0xffffff);
    t.off = dark ? hex(0x5a5a60) : hex(0xb9b9bf);
    t.on = dark ? hex(0x30d158) : hex(0x248a3d);
    t.seg_on = dark ? hex(0x636366) : hex(0xffffff);
    t.veil = black(0.45f);
    t.room = dark ? mix(game, hex(0x0c0c10), 0.42f) : mix(game, hex(0xfafafa), 0.34f);
    t.floor = dark ? mix(game, hex(0x0c0c10), 0.25f) : mix(game, hex(0xfafafa), 0.50f);
    T = t;
}

/* ------------------------------------------------------------------------ */
/* Polices                                                                   */
/* ------------------------------------------------------------------------ */
/* Dear ImGui mesure une police de l'ascendante à la descendante ; le corps
 * (comme en CSS) est plus petit : `ratio` les convertit. */
namespace {
struct FontFile {
    std::string data;
    float ratio = 1.2f;
    float drop = 0.0f; /* centre des capitales, sous le centre de la ligne (en corps) */
};
FontFile g_file[3];     /* REG, SEMI, DISPLAY */
bool g_fake_semi = false; /* pas de demi-gras sur ce système : texte tracé deux fois */
struct Baked {
    Face face;
    float size;
    ImFont* font;
};
std::vector<Baked> g_baked;
stbtt_fontinfo g_label_font;
bool g_label_ok = false;

bool read_file(const std::string& path, std::string* out) {
    SDL_RWops* rw = SDL_RWFromFile(path.c_str(), "rb");
    if (!rw) return false;
    out->clear();
    char buf[16384];
    size_t n;
    while ((n = SDL_RWread(rw, buf, 1, sizeof(buf))) > 0) out->append(buf, n);
    SDL_RWclose(rw);
    return !out->empty();
}

/* Fichiers du lanceur : dossier ui/ à côté de l'exe, ou assets/ui de l'APK. */
std::string ui_path(const char* name) {
#if defined(__ANDROID__)
    return std::string("ui/") + name;
#else
    char* base = SDL_GetBasePath();
    const std::string p = std::string(base ? base : "") + "ui/" + name;
    if (base) SDL_free(base);
    return p;
#endif
}

bool measure(FontFile* f) {
    stbtt_fontinfo info;
    const unsigned char* d = (const unsigned char*)f->data.data();
    const int off = f->data.size() > 12 ? stbtt_GetFontOffsetForIndex(d, 0) : -1;
    if (off < 0 || !stbtt_InitFont(&info, d, off)) {
        f->data.clear();
        return false;
    }
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
    const float em = stbtt_ScaleForMappingEmToPixels(&info, 1.0f);
    f->ratio = (float)(asc - desc) * em;
    int x0 = 0, y0 = 0, x1 = 0, cap = 0;
    if (stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &cap)) f->drop = ((float)(asc + desc) - (float)cap) * 0.5f * em;
    return true;
}

void load_files() {
    static bool done = false;
    if (done) return;
    done = true;
    const char* regular[] = {"C:\\Windows\\Fonts\\segoeui.ttf", "/system/fonts/Roboto-Regular.ttf",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                             "/System/Library/Fonts/Supplemental/Arial.ttf"};
    const char* semi[] = {"C:\\Windows\\Fonts\\seguisb.ttf", "/system/fonts/Roboto-Medium.ttf",
                          "/system/fonts/Roboto-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                          "/System/Library/Fonts/Supplemental/Arial Bold.ttf"};
    if (read_file(ui_path("Montserrat-ExtraBold.ttf"), &g_file[DISPLAY].data)) measure(&g_file[DISPLAY]);
    for (const char* p : regular)
        if (g_file[REG].data.empty() && read_file(p, &g_file[REG].data)) measure(&g_file[REG]);
    for (const char* p : semi)
        if (g_file[SEMI].data.empty() && read_file(p, &g_file[SEMI].data)) measure(&g_file[SEMI]);
    if (g_file[REG].data.empty()) g_file[REG] = g_file[DISPLAY];
    if (g_file[SEMI].data.empty()) {
        g_file[SEMI] = g_file[REG];
        g_fake_semi = true;
    }
    if (g_file[DISPLAY].data.empty()) g_file[DISPLAY] = g_file[SEMI];
    const unsigned char* d = (const unsigned char*)g_file[DISPLAY].data.data();
    g_label_ok = !g_file[DISPLAY].data.empty() && stbtt_InitFont(&g_label_font, d, stbtt_GetFontOffsetForIndex(d, 0));
}
}  // namespace

void load_fonts() {
    load_files();
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    g_baked.clear();
    static const ImWchar latin[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x2193, 0x2640, 0x2642, 0};
    static const ImWchar titles[] = {0x0020, 0x007E, 0x00E9, 0x00E9, 0};
    const std::vector<float> reg = compact ? std::vector<float>{12, 13, 14, 15, 17} : std::vector<float>{13, 14, 15, 17};
    const std::vector<float> semi =
        compact ? std::vector<float>{12, 13, 14, 15, 16, 17, 18, 20} : std::vector<float>{12, 13, 14, 15, 17, 19, 20, 22};
    const std::vector<float> disp = compact ? std::vector<float>{24, 42} : std::vector<float>{18, 34, 76};
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleV = 1;
    auto bake = [&](Face face, const std::vector<float>& sizes) {
        FontFile& f = g_file[face];
        for (float z : sizes) {
            if (f.data.empty()) break;
            const float px = floorf(z * f.ratio * S + 0.5f);
            cfg.OversampleH = px < 48.0f ? 2 : 1;
            ImFont* font = io.Fonts->AddFontFromMemoryTTF((void*)f.data.data(), (int)f.data.size(), px, &cfg,
                                                          face == DISPLAY ? titles : latin);
            if (font) g_baked.push_back({face, z, font});
        }
    };
    bake(REG, reg);
    bake(SEMI, semi);
    bake(DISPLAY, disp);
    if (g_baked.empty()) g_baked.push_back({REG, 13, io.Fonts->AddFontDefault()});
}

/* Police préparée pour ce style : la taille exacte, sinon la plus proche au-dessus. */
static ImFont* font_for(const Type& t, float* size_px) {
    const Baked* best = nullptr;
    for (const Baked& b : g_baked) {
        if (b.face != t.face) continue;
        if (!best || (b.size >= t.size && (best->size < t.size || b.size < best->size)) ||
            (best->size < t.size && b.size > best->size))
            best = &b;
    }
    if (!best) best = &g_baked[0];
    *size_px = fabsf(best->size - t.size) < 0.01f ? best->font->FontSize : t.size * g_file[t.face].ratio * S;
    return best->font;
}

float text_w(const Type& t, const std::string& s) {
    float z;
    ImFont* f = font_for(t, &z);
    return f->CalcTextSizeA(z, FLT_MAX, 0.0f, s.c_str(), s.c_str() + s.size()).x / S;
}

void text(const Type& t, float x, float y, ImU32 col, const std::string& s) {
    if (s.empty()) return;
    float z;
    ImFont* f = font_for(t, &z);
    /* capitales centrées dans la ligne, quelle que soit la police du système */
    const float mid = (y + t.lh * 0.5f - g_file[t.face].drop * t.size) * S;
    const ImVec2 p(floorf(x * S + 0.5f), floorf(mid - z * 0.5f + 0.5f));
    dl->AddText(f, z, p, col, s.c_str(), s.c_str() + s.size());
    if (g_fake_semi && t.face == SEMI) dl->AddText(f, z, ImVec2(p.x + (S > 1.5f ? 1.0f : 0.5f), p.y), col, s.c_str(), s.c_str() + s.size());
}

void text_in(const Type& t, const Rect& r, Align a, ImU32 col, const std::string& s) {
    std::string v = s;
    float w = text_w(t, v);
    if (w > r.w + 0.5f) {
        const std::string dots = "\xE2\x80\xA6";
        while (!v.empty() && w > r.w) {
            size_t n = v.size() - 1;
            while (n > 0 && ((unsigned char)v[n] & 0xC0) == 0x80) n--;
            v.resize(n);
            while (!v.empty() && v.back() == ' ') v.pop_back();
            w = text_w(t, v + dots);
        }
        v += dots;
    }
    const float x = a == LEFT ? r.x : a == CENTER ? r.x + (r.w - w) * 0.5f : r.r() - w;
    text(t, x, r.cy() - t.lh * 0.5f, col, v);
}

float text_wrap(const Type& t, const Rect& r, Align a, ImU32 col, const std::string& s, bool draw) {
    float y = r.y;
    std::string line;
    auto flush = [&]() {
        if (draw) {
            const float w = a == LEFT ? 0.0f : text_w(t, line);
            text(t, a == LEFT ? r.x : a == CENTER ? r.x + (r.w - w) * 0.5f : r.r() - w, y, col, line);
        }
        y += t.lh;
        line.clear();
    };
    size_t p = 0;
    while (p <= s.size()) {
        size_t e = p;
        while (e < s.size() && s[e] != ' ' && s[e] != '\n') e++;
        const std::string word = s.substr(p, e - p);
        const std::string next = line.empty() ? word : line + " " + word;
        if (!line.empty() && text_w(t, next) > r.w) {
            flush();
            line = word;
        } else {
            line = next;
        }
        if (e >= s.size()) break;
        if (s[e] == '\n') flush();
        p = e + 1;
    }
    if (!line.empty()) flush();
    return y - r.y;
}

/* Lu dans les fichiers : appelé aussi avant la première image, sans police chargée. */
static bool has_sign(ImWchar code) {
    load_files();
    for (Face face : {REG, SEMI}) {
        stbtt_fontinfo info;
        const unsigned char* d = (const unsigned char*)g_file[face].data.data();
        if (g_file[face].data.empty() || !stbtt_InitFont(&info, d, stbtt_GetFontOffsetForIndex(d, 0)) ||
            !stbtt_FindGlyphIndex(&info, code))
            return false;
    }
    return true;
}

std::string printable(std::string s) {
    static const struct {
        const char* from;
        ImWchar code;
        const char* to;
    } kSigns[] = {{"\xE2\x99\x80", 0x2640, " F"}, {"\xE2\x99\x82", 0x2642, " M"}};
    for (const auto& k : kSigns) {
        if (has_sign(k.code)) continue;
        for (size_t p; (p = s.find(k.from)) != std::string::npos;) s.replace(p, strlen(k.from), k.to);
    }
    return s;
}

/* ------------------------------------------------------------------------ */
/* Formes                                                                    */
/* ------------------------------------------------------------------------ */
static float snap(float v) { return floorf(v * S + 0.5f); }

ImVec2 px(float x, float y) { return ImVec2(x * S, y * S); }

void box(const Rect& r, ImU32 col, float radius) {
    if (r.w <= 0 || r.h <= 0) return;
    dl->AddRectFilled(ImVec2(snap(r.x), snap(r.y)), ImVec2(snap(r.r()), snap(r.b())), col, radius * S);
}

void frame(const Rect& r, ImU32 col, float radius, float thickness) {
    /* trait à l'intérieur du rectangle ; au moins un pixel réel */
    const float th = std::max(1.0f, floorf(thickness * S + 0.5f)), k = th * 0.5f;
    dl->AddRect(ImVec2(snap(r.x) + k, snap(r.y) + k), ImVec2(snap(r.r()) - k, snap(r.b()) - k), col, radius * S - k, 0, th);
}

void dashed(const Rect& r, ImU32 col, float radius) {
    /* contour en tirets : on suit le périmètre arrondi */
    std::vector<ImVec2> p;
    const float k = 1.0f, x0 = r.x + k, y0 = r.y + k, x1 = r.r() - k, y1 = r.b() - k, q = radius - k;
    auto corner = [&](float cx, float cy, float a0) {
        for (int i = 0; i <= 12; i++) {
            const float a = (a0 + 90.0f * (float)i / 12.0f) * 3.14159265f / 180.0f;
            p.push_back(ImVec2((cx + cosf(a) * q) * S, (cy + sinf(a) * q) * S));
        }
    };
    corner(x0 + q, y0 + q, 180);
    corner(x1 - q, y0 + q, 270);
    corner(x1 - q, y1 - q, 0);
    corner(x0 + q, y1 - q, 90);
    p.push_back(p[0]);
    float total = 0;
    for (size_t i = 1; i < p.size(); i++) total += hypotf(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
    const int n = std::max(8, (int)(total / (12.0f * S)));
    const float step = total / (float)n;
    float pos = 0;
    std::vector<ImVec2> run;
    for (size_t i = 1; i < p.size(); i++) {
        const ImVec2 a = p[i - 1], b = p[i];
        const float len = hypotf(b.x - a.x, b.y - a.y);
        float done = 0;
        while (done < len - 0.001f) {
            const float in = fmodf(pos, step);
            const bool on = in < step * 0.55f;
            const float adv = std::min(len - done, (on ? step * 0.55f : step) - in + 0.001f);
            const ImVec2 s0(a.x + (b.x - a.x) * done / len, a.y + (b.y - a.y) * done / len);
            done += adv;
            pos += adv;
            const ImVec2 s1(a.x + (b.x - a.x) * done / len, a.y + (b.y - a.y) * done / len);
            if (on) {
                if (run.empty()) run.push_back(s0);
                run.push_back(s1);
            } else if (run.size() > 1) {
                dl->AddPolyline(run.data(), (int)run.size(), col, 0, 2.0f * S);
                run.clear();
            }
        }
    }
    if (run.size() > 1) dl->AddPolyline(run.data(), (int)run.size(), col, 0, 2.0f * S);
}

void shadow(const Rect& r, float radius, float blur, float dy, float alpha) {
    /* ombre floue : rectangles emboîtés, de plus en plus petits ; à mi-chemin
     * (le bord de r), la moitié de l'ombre */
    const int n = std::min(48, std::max(8, (int)(blur * S * 0.9f)));
    const float inner = std::min(blur, std::min(r.w, r.h) * 0.45f);
    float left = 1.0f; /* part encore visible du fond */
    for (int i = 0; i < n; i++) {
        const float k = (float)(i + 1) / (float)n, e = blur - (blur + inner) * k;
        const float want = 1.0f - alpha * (k * k * (3.0f - 2.0f * k)); /* fond visible à ce niveau */
        const float a = 1.0f - want / left;
        left = want;
        box({r.x - e, r.y - e + dy, r.w + 2 * e, r.h + 2 * e}, black(a), std::max(2.0f, radius + e));
    }
}

void hline(float x0, float x1, float y, ImU32 col) {
    const float py = snap(y), th = std::max(1.0f, floorf(S * 0.75f + 0.25f));
    dl->AddRectFilled(ImVec2(snap(x0), py), ImVec2(snap(x1), py + th), col);
}

void image(ImTextureID tex, const Rect& r, ImVec2 uv0, ImVec2 uv1, ImU32 tint) {
    dl->AddImage(tex, ImVec2(snap(r.x), snap(r.y)), ImVec2(snap(r.r()), snap(r.b())), uv0, uv1, tint);
}

/* ------------------------------------------------------------------------ */
/* Icônes : tracés de 24 x 24, trait de 1,8, extrémités rondes                */
/* ------------------------------------------------------------------------ */
namespace {
struct Stroke {
    std::vector<ImVec2> p;
    bool closed = false;
};
struct Shape {
    std::vector<Stroke> strokes;
    float width = 1.8f;
};

/* Arc SVG : extrémités -> centre et angles. */
void arc_to(std::vector<ImVec2>& p, float rx, float ry, bool large, bool sweep, ImVec2 to) {
    const ImVec2 from = p.back();
    const float dx = (from.x - to.x) * 0.5f, dy = (from.y - to.y) * 0.5f;
    const float lam = dx * dx / (rx * rx) + dy * dy / (ry * ry);
    if (lam > 1.0f) {
        rx *= sqrtf(lam);
        ry *= sqrtf(lam);
    }
    float num = rx * rx * ry * ry - rx * rx * dy * dy - ry * ry * dx * dx;
    const float den = rx * rx * dy * dy + ry * ry * dx * dx;
    float k = den > 0 ? sqrtf(std::max(0.0f, num / den)) : 0.0f;
    if (large == sweep) k = -k;
    const float cx_ = k * rx * dy / ry, cy_ = -k * ry * dx / rx;
    const float cx = cx_ + (from.x + to.x) * 0.5f, cy = cy_ + (from.y + to.y) * 0.5f;
    const float a0 = atan2f((dy - cy_) / ry, (dx - cx_) / rx);
    float a1 = atan2f((-dy - cy_) / ry, (-dx - cx_) / rx) - a0;
    if (sweep && a1 < 0) a1 += 6.2831853f;
    if (!sweep && a1 > 0) a1 -= 6.2831853f;
    const int n = std::max(4, (int)(fabsf(a1) * 6.0f));
    for (int i = 1; i < n; i++) {
        const float a = a0 + a1 * (float)i / (float)n;
        p.push_back(ImVec2(cx + cosf(a) * rx, cy + sinf(a) * ry));
    }
    p.push_back(to);
}

/* Commandes utilisées par nos icônes : M L H V A Z, et « O cx cy r » (cercle). */
Shape parse(const char* d, float width) {
    Shape s;
    s.width = width;
    Stroke cur;
    ImVec2 at(0, 0), start(0, 0);
    char cmd = 0;
    auto num = [&]() {
        while (*d == ' ' || *d == ',') d++;
        char* e = nullptr;
        const float v = strtof(d, &e);
        d = e && e != d ? e : d + 1;
        return v;
    };
    auto finish = [&]() {
        if (cur.p.size() > 1) s.strokes.push_back(cur);
        cur = Stroke();
    };
    while (*d) {
        while (*d == ' ' || *d == ',') d++;
        if (!*d) break;
        if (isalpha((unsigned char)*d)) cmd = *d++;
        const bool rel = cmd >= 'a';
        const ImVec2 o = rel ? at : ImVec2(0, 0);
        switch (cmd & ~0x20) {
            case 'M':
                finish();
                at.x = o.x + num();
                at.y = o.y + num();
                start = at;
                cur.p.push_back(at);
                cmd = rel ? 'l' : 'L';
                break;
            case 'L':
                at.x = o.x + num();
                at.y = o.y + num();
                cur.p.push_back(at);
                break;
            case 'H':
                at.x = o.x + num();
                cur.p.push_back(at);
                break;
            case 'V':
                at.y = o.y + num();
                cur.p.push_back(at);
                break;
            case 'A': {
                const float rx = num(), ry = num();
                num(); /* rotation : jamais utilisée */
                const bool large = num() != 0.0f, sweep = num() != 0.0f;
                const float x = o.x + num(), y = o.y + num();
                arc_to(cur.p, rx, ry, large, sweep, ImVec2(x, y));
                at = ImVec2(x, y);
                break;
            }
            case 'O': {
                finish();
                const float cx = num(), cy = num(), r = num();
                for (int i = 0; i < 32; i++) {
                    const float a = 6.2831853f * (float)i / 32.0f;
                    cur.p.push_back(ImVec2(cx + cosf(a) * r, cy + sinf(a) * r));
                }
                cur.closed = true;
                finish();
                break;
            }
            case 'Z':
                cur.closed = true;
                finish();
                at = start;
                break;
            default: d++; break;
        }
    }
    finish();
    return s;
}

const Shape& shape(Icon i) {
    static const struct {
        const char* d;
        float width;
    } kPath[I_COUNT] = {
        {"", 1.8f},
        {"M5 3h14v14.5L16.5 21h-9L5 17.5zM8 7h8v6H8zM9 17h6", 1.8f},
        {"M4 9h15l-4-4M20 15H5l4 4", 1.8f},
        {"M3.5 4h17v5h-17zM5 9v11h14V9M10 13h4", 1.8f},
        {"M4 7h9M17 7h3M4 17h3M11 17h9O15 7 2.2O9 17 2.2", 1.8f},
        {"M7 18.5a4.5 4.5 0 0 1 -.4 -9A6 6 0 0 1 18 11a3.8 3.8 0 0 1 -.5 7.5zM9.5 13.5l2 2 3.5 -3.7", 1.8f},
        {"M7 18.5a4.5 4.5 0 0 1 -.4 -9A6 6 0 0 1 18 11a3.8 3.8 0 0 1 -.5 7.5zM12 9.8v3.2M12 15.6h.01", 1.8f},
        {"M4.5 11a7.8 7.8 0 0 1 13.8 -3.8L20 9M20 4.5V9h-4.5M19.5 13a7.8 7.8 0 0 1 -13.8 3.8L4 15M4 19.5V15h4.5", 1.8f},
        {"M5 12h.01M12 12h.01M19 12h.01", 3.4f},
        {"M4.5 6.5h15M9 6.5V4h6v2.5M6.5 6.5l1 13.5h9l1 -13.5M10 10.5v6M14 10.5v6", 1.8f},
        {"M14.5 5.5L8 12l6.5 6.5", 2.0f},
        {"M9.5 5.5L16 12l-6.5 6.5", 2.0f},
        {"M7 9.8l5 5 5 -5", 2.0f},
        {"M5 12.8l4.4 4.4L19 7.4", 2.2f},
        {"M7 7h10a5 5 0 0 1 4.9 6l-.7 3.4a2.7 2.7 0 0 1 -4.7 1L15 15.5H9l-1.5 1.9a2.7 2.7 0 0 1 -4.7 -1L2.1 13A5 5 0 0 1 7 7z"
         "M7.5 9.5v3.5M5.75 11.25h3.5M16 11.25h.01",
         1.8f},
        {"M3.5 5h17v11h-17zM12 16v4M8.5 20h7", 1.8f},
        {"O12 12 8.5M3.5 12h6M14.5 12h6O12 12 2.5", 1.8f},
        {"M5 4h11l3 3v13H5zM8.5 4v5h6V4M8 20v-6h8v6", 1.8f},
        {"O12 12 8.5M12 7.5v5.2M12 16.2h.01", 1.8f},
        {"", 1.8f},
    };
    static std::vector<Shape> cache;
    if (cache.empty())
        for (const auto& k : kPath) cache.push_back(parse(k.d, k.width));
    return cache[i];
}
}  // namespace

void icon(Icon i, float cx, float cy, ImU32 col, float size) {
    const float k = size / 24.0f * S, ox = cx * S - 12.0f * k, oy = cy * S - 12.0f * k;
    auto at = [&](float x, float y) { return ImVec2(ox + x * k, oy + y * k); };
    if (i == I_SPARK) { /* étoile à quatre branches : Pokémon chromatique */
        const float in = 2.7f;
        const ImVec2 v[4] = {at(12, 1), at(12 + in, 12), at(12, 23), at(12 - in, 12)};
        const ImVec2 h[4] = {at(1, 12), at(12, 12 - in), at(23, 12), at(12, 12 + in)};
        const ImVec2 c[4] = {at(12 - 4.4f, 12), at(12, 12 - 4.4f), at(12 + 4.4f, 12), at(12, 12 + 4.4f)};
        dl->AddConvexPolyFilled(v, 4, col);
        dl->AddConvexPolyFilled(h, 4, col);
        dl->AddConvexPolyFilled(c, 4, col);
        return;
    }
    const Shape& s = shape(i);
    const float th = std::max(1.0f, s.width * k);
    std::vector<ImVec2> p;
    for (const Stroke& st : s.strokes) {
        p.clear();
        for (const ImVec2& q : st.p) p.push_back(at(q.x, q.y));
        const float len = p.size() == 2 ? hypotf(p[1].x - p[0].x, p[1].y - p[0].y) : th;
        if (len < th * 0.2f) { /* point */
            dl->AddCircleFilled(p[0], th * (s.width > 3.0f ? 0.5f : 0.62f), col, 16);
            continue;
        }
        dl->AddPolyline(p.data(), (int)p.size(), col, st.closed ? ImDrawFlags_Closed : 0, th);
        if (!st.closed && th >= 2.0f) {
            dl->AddCircleFilled(p.front(), th * 0.5f, col, 12);
            dl->AddCircleFilled(p.back(), th * 0.5f, col, 12);
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Cartouches                                                                */
/* ------------------------------------------------------------------------ */
/* Dessin original, calculé à la taille exacte en pixels réels : couverture de
 * chaque pixel d'après sa distance au contour. Unités : 114 x 128 (Game Boy)
 * ou 114 x 72 (Game Boy Advance). */
namespace {
struct Paint { /* couleur accumulée, alpha prémultiplié */
    float r = 0, g = 0, b = 0, a = 0;
    void over(ImU32 c, float k) {
        const float sa = ((c >> 24) & 255) / 255.0f * k, inv = 1.0f - sa;
        r = (c & 255) / 255.0f * sa + r * inv;
        g = ((c >> 8) & 255) / 255.0f * sa + g * inv;
        b = ((c >> 16) & 255) / 255.0f * sa + b * inv;
        a = sa + a * inv;
    }
};
/* distance signée à un rectangle aux coins arrondis (haut, bas) */
float sd_box(float x, float y, float x0, float y0, float x1, float y1, float r_top, float r_bot) {
    const float r = y < (y0 + y1) * 0.5f ? r_top : r_bot;
    const float qx = fabsf(x - (x0 + x1) * 0.5f) - (x1 - x0) * 0.5f + r, qy = fabsf(y - (y0 + y1) * 0.5f) - (y1 - y0) * 0.5f + r;
    return hypotf(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;
}
float sd_poly(float x, float y, std::initializer_list<ImVec2> pts) { /* polygone convexe, sens horaire à l'écran */
    float d = -1e9f;
    const ImVec2* p = pts.begin();
    const size_t n = pts.size();
    for (size_t i = 0; i < n; i++) {
        const ImVec2 a = p[i], b = p[(i + 1) % n];
        const float ex = b.x - a.x, ey = b.y - a.y, l = hypotf(ex, ey);
        d = std::max(d, ((x - a.x) * ey - (y - a.y) * ex) / l);
    }
    return d;
}

/* Nom du jeu, en blanc sur l'étiquette. */
void draw_label(std::vector<Paint>& img, int w, int h, float k, const char* name, float x, float base, float size) {
    if (!g_label_ok) return;
    const float sc = stbtt_ScaleForMappingEmToPixels(&g_label_font, size * k);
    float pen = x * k;
    for (const char* c = name; *c; c++) {
        int adv = 0, lsb = 0, x0, y0, x1, y1;
        stbtt_GetCodepointHMetrics(&g_label_font, *c, &adv, &lsb);
        const float fx = pen - floorf(pen), fy = base * k - floorf(base * k);
        stbtt_GetCodepointBitmapBoxSubpixel(&g_label_font, *c, sc, sc, fx, fy, &x0, &y0, &x1, &y1);
        const int gw = x1 - x0, gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            std::vector<unsigned char> bmp((size_t)gw * gh);
            stbtt_MakeCodepointBitmapSubpixel(&g_label_font, bmp.data(), gw, gh, gw, sc, sc, fx, fy, *c);
            for (int j = 0; j < gh; j++)
                for (int i = 0; i < gw; i++) {
                    const int px_ = (int)floorf(pen) + x0 + i, py_ = (int)floorf(base * k) + y0 + j;
                    if (px_ >= 0 && py_ >= 0 && px_ < w && py_ < h && bmp[(size_t)j * gw + i])
                        img[(size_t)py_ * w + px_].over(IM_COL32_WHITE, bmp[(size_t)j * gw + i] / 255.0f);
                }
        }
        pen += (float)(adv + (c[1] ? stbtt_GetCodepointKernAdvance(&g_label_font, c[0], c[1]) : 0)) * sc;
    }
}

std::vector<uint8_t> render_cart(int game, int w, int h) {
    const GameArt& g = art(game);
    const int gen = game_gen(game);
    const bool wide = gen == 3;
    const float k = (float)w / 114.0f;
    const ImU32 dark = mix(g.color, IM_COL32(0, 0, 0, 255), 0.62f), lite = mix(g.color, IM_COL32_WHITE, 0.62f);
    const float lx = wide ? 13.0f : 15.0f, ly = wide ? 13.0f : 29.0f, la = wide ? 88.0f : 84.0f, lb = wide ? 42.0f : 74.0f;
    std::vector<Paint> img((size_t)w * h);
    auto cov = [&](float d) { return std::min(1.0f, std::max(0.0f, 0.5f - d * k)); };
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            const float x = ((float)i + 0.5f) / k, y = ((float)j + 0.5f) / k;
            Paint& p = img[(size_t)j * w + i];
            float d;
            if (wide) {
                d = std::min(sd_box(x, y, 0, 0, 114, 66, 8, 6), sd_box(x, y, 16, 50, 98, 72, 0, 0));
            } else {
                /* encoche en haut à droite ; coin droit de l'encoche non arrondi */
                const float body = std::min(sd_box(x, y, 0, 0, 114, 128, 7, 7), sd_box(x, y, 60, 7, 114, 60, 0, 0));
                d = std::max(body, -sd_box(x, y, 98, -20, 134, 7, 0, 0));
            }
            const float in = cov(d);
            if (in <= 0.0f) continue;
            p.over(fade(g.color, g.clear ? 0.78f : 1.0f), in);
            /* contour */
            p.over(dark, in * (1.0f - cov(d + 0.75f)));
            /* nervures et repère */
            if (wide) {
                p.over(dark, cov(sd_box(x, y, 14.75f, 5.25f, 99.25f, 7.75f, 1.25f, 1.25f)));
            } else {
                for (float q : {9.0f, 14.0f, 19.0f})
                    if (fabsf(y - q) < 3.0f) p.over(dark, cov(sd_box(x, y, 14, q - 1, 100, q + 1, 0, 0)));
                if (y > 110.0f) p.over(dark, cov(sd_poly(x, y, {ImVec2(50, 113), ImVec2(64, 113), ImVec2(57, 121)})));
            }
            /* étiquette */
            const float lab = cov(sd_box(x, y, lx, ly, lx + la, ly + lb, 5, 5));
            if (lab <= 0.0f) continue;
            p.over(dark, lab);
            if (gen == 1) {
                const float dd = hypotf(x - (lx + la * 0.5f), y - (ly + lb * 1.02f));
                p.over(lite, lab * cov(dd - lb * 0.62f));
                p.over(g.color, lab * cov(dd - lb * 0.4f));
            } else if (gen == 2) {
                const float bx = lx, by = ly + lb, rx = lx + la;
                p.over(lite, lab * cov(sd_poly(x, y, {ImVec2(bx, by), ImVec2(rx, ly + lb * 0.36f), ImVec2(rx, by)})));
                p.over(g.color, lab * cov(sd_poly(x, y, {ImVec2(bx, by), ImVec2(rx, ly + lb * 0.7f), ImVec2(rx, by)})));
            } else {
                const float rx = lx + la, by = ly + lb;
                /* sous le nom, qui reste sur le fond sombre */
                p.over(lite, lab * cov(sd_poly(x, y, {ImVec2(lx + la * 0.34f, by), ImVec2(lx + la * 0.66f, ly + lb * 0.52f),
                                                      ImVec2(rx, ly + lb * 0.86f), ImVec2(rx, by)})));
                p.over(g.color, lab * cov(sd_poly(x, y, {ImVec2(lx + la * 0.66f, ly + lb * 0.52f), ImVec2(rx, ly + lb * 0.86f),
                                                         ImVec2(rx, by), ImVec2(lx + la * 0.74f, by)})));
            }
        }
    }
    draw_label(img, w, h, k, g.name, lx + 6.0f, ly + (wide ? 16.0f : 20.0f), strlen(g.name) > 7 ? 13.0f : 16.0f);
    std::vector<uint8_t> out((size_t)w * h * 4);
    for (size_t n = 0; n < img.size(); n++) {
        const Paint& p = img[n];
        const float inv = p.a > 0.0f ? 255.0f / p.a : 0.0f;
        out[n * 4] = (uint8_t)std::min(255.0f, p.r * inv + 0.5f);
        out[n * 4 + 1] = (uint8_t)std::min(255.0f, p.g * inv + 0.5f);
        out[n * 4 + 2] = (uint8_t)std::min(255.0f, p.b * inv + 0.5f);
        out[n * 4 + 3] = (uint8_t)(p.a * 255.0f + 0.5f);
    }
    return out;
}

std::map<std::pair<int, int>, SDL_Texture*> g_carts; /* (jeu, largeur en pixels) */

SDL_Texture* cart_texture(int game, int w) {
    const auto key = std::make_pair(game, w);
    const auto it = g_carts.find(key);
    if (it != g_carts.end()) return it->second;
    const int h = (int)(cart_h(game, (float)w) + 0.5f);
    SDL_Texture* t = SDL_CreateTexture(renderer(), SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (t) {
        const std::vector<uint8_t> img = render_cart(game, w, h);
        SDL_UpdateTexture(t, nullptr, img.data(), w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    }
    g_carts[key] = t;
    return t;
}
}  // namespace

void drop_carts() {
    for (auto& [k, t] : g_carts)
        if (t) SDL_DestroyTexture(t);
    g_carts.clear();
}

float cart_h(int game, float w) { return w * (game_gen(game) == 3 ? 72.0f : 128.0f) / 114.0f; }

void cart(int game, float x, float y, float w, float alpha) {
    const int pw = std::max(8, (int)(w * S + 0.5f));
    SDL_Texture* t = cart_texture(game, pw);
    if (!t) return;
    int tw = 0, th = 0;
    SDL_QueryTexture(t, nullptr, nullptr, &tw, &th);
    const ImVec2 p(floorf(x * S + 0.5f), floorf(y * S + 0.5f));
    dl->AddImage((ImTextureID)t, p, ImVec2(p.x + (float)tw, p.y + (float)th), ImVec2(0, 0), ImVec2(1, 1),
                 fade(IM_COL32_WHITE, alpha));
}

void cart_shadow(int game, float x, float y, float w, float alpha) {
    shadow({x, y, w, cart_h(game, w)}, 8.0f, 22.0f, 18.0f, 0.3f * alpha);
}

}  // namespace look
}  // namespace solo
