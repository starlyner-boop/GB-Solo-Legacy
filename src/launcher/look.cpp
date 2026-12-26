/* GB Solo Legacy — contrôles du lanceur : entrées, focus, couches, listes,
 * boutons (voir look.h). */
#include "look.h"
#include "look_internal.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <unordered_map>

#include "backends/imgui_impl_sdl2.h"
#include "backends/imgui_impl_sdlrenderer2.h"

#if defined(__ANDROID__)
#include <jni.h>
#elif defined(_WIN32)
int solo_ui_flags(); /* process_win.cpp : 1 = thème sombre, 2 = animations réduites, 4 = contraste élevé */
void solo_dark_title_bar(SDL_Window* window, bool dark);
#endif

namespace solo {

bool g_text_entry = false;
void text_entry_begin() {
    g_text_entry = true;
    SDL_StartTextInput();
}
void text_entry_end() {
    g_text_entry = false;
#if defined(__ANDROID__)
    SDL_StopTextInput();
#endif
}

namespace look {

NavInput nav;

namespace {
SDL_Window* g_window = nullptr;
SDL_Renderer* g_renderer = nullptr;
double g_now = 0.0;
float g_dt = 0.016f;

/* --- Pointeur (souris ou doigt) --- */
struct Pointer {
    float x = -1e6f, y = -1e6f; /* en points */
    float px = -1e6f, py = -1e6f; /* en pixels de la fenêtre */
    float press_x = 0, press_y = 0;
    bool down = false, pressed = false, released = false, touch = false, dragged = false;
    float wheel = 0;
} ptr;
Id g_active = 0; /* contrôle tenu */

/* --- Contrôles de l'image, pour la navigation --- */
struct Item {
    Id id;
    Rect r;
    int zone, layer, flags;
};
struct ZoneInfo {
    int z, layer;
    Id entry, up, down;
};
struct Layer {
    std::string name;
    Id focus = 0, def = 0;
    Rect last; /* dernière position du focus : repli si le contrôle disparaît */
};
std::vector<Item> g_items, g_items_prev;
std::vector<ZoneInfo> g_zones, g_zones_prev;
std::vector<Layer> g_layers(1);
int g_layer = 0, g_top = 0, g_seen = 0, g_zone = 0;
bool g_ring = false, g_pad = false, g_moved = false;
Id g_accept = 0;

std::vector<Rect> g_clip;
Scroll* g_scroll = nullptr;        /* liste en cours de dessin */
Rect g_scroll_view;
Scroll* g_scroll_active = nullptr; /* liste tenue par le doigt */

struct Anim {
    float from, to, value;
    double t0;
    float dur;
};
std::unordered_map<Id, Anim> g_anim;
bool g_busy = false, g_was_busy = false; /* quelque chose bouge */

bool g_reduced = false, g_contrast = false;
double g_next_poll = 0.0;
ImU32 g_room_from = 0, g_floor_from = 0, g_room_to = 0, g_floor_to = 0;
double g_room_t0 = -10.0;

struct Menu {
    bool open = false, drawn = false;
    Id owner = 0, done_owner = 0;
    int done = -1, cur = -1;
    Rect anchor;
    std::vector<MenuItem> items;
    float min_w = 0;
    Scroll scroll;
} g_menu;

struct Toast {
    std::string text;
    bool ok = true;
    double t0 = -100.0;
} g_toast;
constexpr double kToastTime = 4.0;

float ease(float t) { /* départ vif, arrivée douce */
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float u = 1.0f - t;
    return 1.0f - u * u * u * u;
}

int ui_flags() {
    int f = 0;
#if defined(__ANDROID__)
    if (JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv()) {
        if (jobject act = (jobject)SDL_AndroidGetActivity()) {
            jclass cls = env->GetObjectClass(act);
            if (jmethodID m = env->GetStaticMethodID(cls, "uiFlags", "()I")) f = env->CallStaticIntMethod(cls, m);
            if (env->ExceptionCheck()) env->ExceptionClear();
            env->DeleteLocalRef(cls);
            env->DeleteLocalRef(act);
        }
    }
#elif defined(_WIN32)
    f = solo_ui_flags();
#endif
    if (const char* t = SDL_getenv("PS_LAUNCHER_THEME")) f = (f & ~1) | (strcmp(t, "dark") == 0); /* captures */
    return f;
}

bool phone_layout() { /* PS_LAUNCHER_COMPACT=1 : mise en page du téléphone sur PC (captures) */
    static const bool forced = SDL_getenv("PS_LAUNCHER_COMPACT") != nullptr;
#if defined(__ANDROID__)
    return true;
#else
    return forced;
#endif
}

/* Pixels réels par point. */
float wanted_scale(int pw, int ph) {
    float s;
    if (phone_layout()) {
        /* taille d'affichage choisie dans les réglages du téléphone */
        float dpi = 0.0f;
        s = SDL_GetDisplayDPI(0, &dpi, nullptr, nullptr) == 0 && dpi > 0.0f ? dpi / 160.0f : (float)ph / 412.0f;
#if !defined(__ANDROID__)
        s = (float)ph / 412.0f;
#endif
    } else {
        float dpi = 0.0f;
        const int idx = g_window ? SDL_GetWindowDisplayIndex(g_window) : 0;
        s = SDL_GetDisplayDPI(idx < 0 ? 0 : idx, &dpi, nullptr, nullptr) == 0 && dpi > 96.0f ? dpi / 96.0f : 1.0f;
        /* grande fenêtre : l'interface grandit aussi, moins vite */
        const float f = std::min((float)pw / (1180.0f * s), (float)ph / (740.0f * s));
        if (f > 1.0f) s *= 1.0f + (f - 1.0f) * 0.6f;
        s = floorf(s * 40.0f + 0.5f) / 40.0f;
    }
    /* petit écran : la mise en page a besoin de 400 points de haut et de 780 de large */
    s = std::min(s, std::min((float)ph / 400.0f, (float)pw / 780.0f));
    return s < 0.5f ? 0.5f : s;
}

const Item* find_item(const std::vector<Item>& v, Id id) {
    for (const Item& i : v)
        if (i.id == id) return &i;
    return nullptr;
}

const ZoneInfo* find_zone(int z) {
    for (const ZoneInfo& i : g_zones_prev)
        if (i.z == z) return &i;
    return nullptr;
}

/* Contrôle voisin dans une direction. */
void navigate(int dx, int dy) {
    Layer& l = g_layers[g_top];
    const Item* cur = find_item(g_items_prev, l.focus);
    g_moved = true;
    if (!cur) {
        l.focus = l.def ? l.def : g_items_prev.empty() ? 0 : g_items_prev[0].id;
        g_ring = true;
        return;
    }
    const bool was = g_ring;
    g_ring = true;
    if (!was && !(cur->flags & EAGER)) return; /* la 1re flèche montre où l'on est */
    const Rect a = cur->r;
    auto dist = [&](const Rect& b, float* p) {
        *p = dx ? (dx > 0 ? b.x - a.r() : a.x - b.r()) : (dy > 0 ? b.y - a.b() : a.y - b.b());
        const float gap = dx ? std::max(0.0f, std::max(b.y - a.b(), a.y - b.b())) : std::max(0.0f, std::max(b.x - a.r(), a.x - b.r()));
        const float off = dx ? fabsf(b.cy() - a.cy()) : fabsf(b.cx() - a.cx());
        return std::max(0.0f, *p) + gap * (dx ? 6.0f : 2.0f) + off * 0.3f;
    };
    const Item* best = nullptr;
    float score = 1e9f;
    for (const Item& e : g_items_prev) {
        if (e.id == cur->id || (dx && e.zone / 10 != cur->zone / 10)) continue;
        /* haut, bas : pas de saut vers la grille d'à côté */
        if (dy && e.zone != cur->zone && e.zone / 10 == cur->zone / 10 && (e.r.x > a.r() || e.r.r() < a.x)) continue;
        float p;
        const float s = dist(e.r, &p);
        if (p < -6.0f || s >= score) continue;
        score = s;
        best = &e;
    }
    if (!best && dx && (cur->flags & WRAP)) { /* autre bout de la rangée */
        float far_ = 0;
        for (const Item& e : g_items_prev) {
            const float d = (a.cx() - e.r.cx()) * (float)dx;
            if (e.zone / 10 == cur->zone / 10 && (e.flags & WRAP) && d > far_) {
                far_ = d;
                best = &e;
            }
        }
        if (best) l.focus = best->id;
        return;
    }
    if (dy && (!best || best->zone != cur->zone)) {
        const ZoneInfo* z = find_zone(cur->zone);
        const Id to = z ? (dy < 0 ? z->up : z->down) : 0;
        if (to && find_item(g_items_prev, to)) {
            l.focus = to;
            return;
        }
    }
    if (!best) return;
    l.focus = best->id;
    if (best->zone != cur->zone) {
        const ZoneInfo* z = find_zone(best->zone);
        if (z && z->entry && find_item(g_items_prev, z->entry)) l.focus = z->entry;
    }
}

/* L'élément qui a le focus a disparu : le plus proche de sa dernière place. */
void repair_focus() {
    Layer& l = g_layers[g_top];
    if (!l.focus || find_item(g_items_prev, l.focus)) return;
    const Item* best = nullptr;
    float score = 1e9f;
    for (const Item& e : g_items_prev) {
        const float d = hypotf(e.r.cx() - l.last.cx(), e.r.cy() - l.last.cy());
        if (d < score) {
            score = d;
            best = &e;
        }
    }
    l.focus = l.def && find_item(g_items_prev, l.def) ? l.def : best ? best->id : 0;
}
}  // namespace

SDL_Renderer* renderer() { return g_renderer; }

/* ------------------------------------------------------------------------ */
/* Image                                                                     */
/* ------------------------------------------------------------------------ */
void window_size(int* w, int* h) {
    if (const char* e = SDL_getenv("PS_LAUNCHER_SIZE")) /* captures : « 1180x740 » */
        if (sscanf(e, "%dx%d", w, h) == 2) return;
    float dpi = 0.0f;
    const float s = SDL_GetDisplayDPI(0, &dpi, nullptr, nullptr) == 0 && dpi > 96.0f ? dpi / 96.0f : 1.0f;
    *w = (int)((phone_layout() ? 915.0f : 1180.0f) * s);
    *h = (int)((phone_layout() ? 412.0f : 740.0f) * s);
    SDL_Rect ub;
    if (SDL_GetDisplayUsableBounds(0, &ub) == 0) {
        *w = std::min(*w, ub.w * 9 / 10);
        *h = std::min(*h, ub.h * 9 / 10);
    }
}

void init(SDL_Window* window, SDL_Renderer* r) {
    g_window = window;
    g_renderer = r;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetStyle().CircleTessellationMaxError = 0.12f; /* grands arrondis bien ronds */
    ImGui_ImplSDL2_InitForSDLRenderer(window, r);
    ImGui_ImplSDLRenderer2_Init(r);
    S = 0.0f; /* polices chargées à la 1re image */
    g_next_poll = 0.0;
    g_room_to = 0;
    g_layers.assign(1, Layer());
    g_items_prev.clear();
    g_zones_prev.clear();
    g_layer = g_top = g_seen = 0;
    g_active = g_accept = 0;
    g_anim.clear();
    g_menu = Menu();
    g_toast = Toast();
    g_scroll = g_scroll_active = nullptr;
    ptr = Pointer();
}

void shutdown() {
    drop_carts();
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    g_window = nullptr;
    g_renderer = nullptr;
}

void reset() { S = 0.0f; }

void event(const SDL_Event& ev) {
    auto place = [&](int x, int y, Uint32 which) {
        ptr.px = (float)x;
        ptr.py = (float)y;
        ptr.touch = which == SDL_TOUCH_MOUSEID;
    };
    switch (ev.type) {
        case SDL_MOUSEMOTION: place(ev.motion.x, ev.motion.y, ev.motion.which); break;
        case SDL_MOUSEBUTTONDOWN:
            if (ev.button.button != SDL_BUTTON_LEFT) break;
            place(ev.button.x, ev.button.y, ev.button.which);
            ptr.down = ptr.pressed = true;
            break;
        case SDL_MOUSEBUTTONUP:
            if (ev.button.button != SDL_BUTTON_LEFT) break;
            place(ev.button.x, ev.button.y, ev.button.which);
            ptr.down = false;
            ptr.released = true;
            break;
        case SDL_MOUSEWHEEL: ptr.wheel += ev.wheel.preciseY != 0.0f ? ev.wheel.preciseY : (float)ev.wheel.y; break;
        case SDL_WINDOWEVENT:
            if (ev.window.event == SDL_WINDOWEVENT_LEAVE && !ptr.down) ptr.px = ptr.py = -1e6f;
            break;
        default: break;
    }
}

void begin(const NavInput& in, int game) {
    const double t = (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency();
    g_dt = g_now > 0.0 ? (float)std::min(0.1, t - g_now) : 0.016f;
    g_now = t;
    g_busy = false;

    /* taille de l'écran : polices refaites si l'échelle change */
    int pw = 0, ph = 0, ww = 0, wh = 0;
    SDL_GetRendererOutputSize(g_renderer, &pw, &ph);
    SDL_GetWindowSize(g_window, &ww, &wh);
    if (pw < 1 || ph < 1) pw = 1180, ph = 740;
    const float s = wanted_scale(pw, ph);
    const bool small = (float)ph / s < 600.0f || (float)pw / s < 1000.0f;
    if (fabsf(s - S) > 0.001f || small != compact) {
        S = s;
        compact = small;
        ImGui_ImplSDLRenderer2_DestroyFontsTexture();
        load_fonts();
        drop_carts();
    }
    W = (float)pw / S;
    H = (float)ph / S;

    /* thème du système, relu une fois par seconde ; fond : couleur du jeu */
    static bool dark = false;
    if (g_now >= g_next_poll) {
        g_next_poll = g_now + 1.0;
        const int f = ui_flags();
        g_reduced = (f & 2) != 0;
        g_contrast = (f & 4) != 0;
        if (dark != ((f & 1) != 0) || !g_room_to) {
            dark = (f & 1) != 0;
#if defined(_WIN32)
            solo_dark_title_bar(g_window, dark);
#endif
        }
    }
    const ImU32 old_room = T.room, old_floor = T.floor;
    theme_set(dark, art(game).color);
    if (g_contrast) T.ink2 = T.line = T.ink;
    if (T.room != g_room_to || T.floor != g_floor_to) {
        const bool first = g_room_to == 0;
        g_room_to = T.room;
        g_floor_to = T.floor;
        g_room_from = first ? T.room : old_room;
        g_floor_from = first ? T.floor : old_floor;
        g_room_t0 = first ? -10.0 : g_now;
    }
    const float k = g_reduced ? 1.0f : ease((float)((g_now - g_room_t0) / 0.35));
    if (k < 1.0f) g_busy = true;
    T.room = lerp(g_room_from, g_room_to, k);
    T.floor = lerp(g_floor_from, g_floor_to, k);

    ImGui_ImplSDLRenderer2_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::GetIO().DisplaySize = ImVec2((float)pw, (float)ph);
    ImGui::GetIO().DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    ImGui::NewFrame();
    dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2((float)pw, (float)ph), T.room);
    g_clip.assign(1, Rect{0, 0, W, H});

    /* pointeur, en points */
    ptr.x = ww > 0 ? ptr.px * (float)pw / (float)ww / S : ptr.px / S;
    ptr.y = wh > 0 ? ptr.py * (float)ph / (float)wh / S : ptr.py / S;
    if (ptr.pressed) {
        g_ring = false;
        g_active = 0;
        g_scroll_active = nullptr;
        ptr.press_x = ptr.x;
        ptr.press_y = ptr.y;
        ptr.dragged = false;
    }
    if (ptr.down || ptr.wheel != 0.0f) g_busy = true;

    /* clavier, manette */
    nav = in;
    g_accept = 0;
    g_moved = false;
    if (nav.any()) {
        g_pad = nav.pad;
        g_busy = true;
    }
    repair_focus();
    const Item* cur = find_item(g_items_prev, g_layers[g_top].focus);
    const int keep = cur ? cur->flags : 0;
    if (!(keep & HORIZONTAL)) {
        if (nav.left) navigate(-1, 0);
        if (nav.right) navigate(1, 0);
        nav.left = nav.right = false;
    } else if (nav.left || nav.right) {
        g_ring = true;
    }
    if (!(keep & VERTICAL)) {
        if (nav.up) navigate(0, -1);
        if (nav.down) navigate(0, 1);
        nav.up = nav.down = false;
    }
    if (nav.accept) {
        cur = find_item(g_items_prev, g_layers[g_top].focus);
        if (cur && (g_ring || (cur->flags & EAGER))) g_accept = cur->id;
        else if (cur) g_ring = true; /* souris juste avant : on montre d'abord où l'on est */
        nav.accept = false;
    }

    g_items.clear();
    g_zones.clear();
    g_menu.drawn = false;
    g_layer = g_seen = 0;
    g_zone = 0;
    g_layers[0].def = 0;
}

void end() {
    /* message court */
    const double age = g_now - g_toast.t0;
    if (age < kToastTime) {
        g_busy = true;
        const float a = g_reduced ? 1.0f : ease((float)(age / 0.25)) * (float)std::min(1.0, (kToastTime - age) / 0.3);
        const Type& t = compact ? kFootB : kSecB;
        const float tw = std::min(text_w(t, g_toast.text), W - 140.0f), h = compact ? 40.0f : 44.0f, w = tw + 58.0f;
        const Rect r = {(W - w) * 0.5f, H - h - (compact ? 14.0f : 44.0f) + (1.0f - a) * 12.0f, w, h};
        shadow(r, h * 0.5f, 18.0f, 6.0f, 0.28f * a);
        box(r, fade(T.ink, a), h * 0.5f);
        const ImU32 over = T.dark ? IM_COL32(20, 20, 22, 255) : IM_COL32_WHITE;
        icon(g_toast.ok ? I_CHECK : I_ALERT, r.x + 24.0f, r.cy(), fade(over, a), 20.0f);
        text_in(t, {r.x + 40.0f, r.y, tw + 1.0f, h}, LEFT, fade(over, a), g_toast.text);
    }

    /* fin des entrées de cette image */
    if (ptr.released) {
        g_active = 0;
        if (ptr.touch) ptr.px = ptr.py = -1e6f; /* le doigt est levé : plus de survol */
    }
    ptr.pressed = ptr.released = false;
    ptr.wheel = 0.0f;
    if (g_seen != g_top) {
        g_active = 0;
        g_busy = true;
    }
    g_top = g_seen;
    g_layers.resize((size_t)g_top + 1);
    g_items_prev.clear();
    for (const Item& i : g_items)
        if (i.layer == g_top) {
            g_items_prev.push_back(i);
            if (i.id == g_layers[g_top].focus) g_layers[g_top].last = i.r;
        }
    g_zones_prev.clear();
    for (const ZoneInfo& z : g_zones)
        if (z.layer == g_top) g_zones_prev.push_back(z);
    g_was_busy = g_busy;

    ImGui::Render();
    SDL_SetRenderDrawColor(g_renderer, T.room & 255, (T.room >> 8) & 255, (T.room >> 16) & 255, 255);
    SDL_RenderClear(g_renderer);
    ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData());
}

bool idle() { return !g_was_busy && !g_text_entry; }
void wake() { g_busy = true; }
bool pad_mode() { return g_pad; }
bool reduced_motion() { return g_reduced; }

Id make_id(const char* s, int n) {
    ImU32 h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    for (int k = 0; k < 4; k++) h = (h ^ ((unsigned)n >> (k * 8) & 255)) * 16777619u;
    return h ? h : 1;
}

float anim(Id id, float target, float seconds) {
    auto it = g_anim.find(id);
    if (it == g_anim.end() || g_reduced) {
        g_anim[id] = {target, target, target, g_now, seconds};
        return target;
    }
    Anim& a = it->second;
    if (a.to != target) a = {a.value, target, a.value, g_now, seconds};
    const float k = a.dur > 0 ? (float)((g_now - a.t0) / a.dur) : 1.0f;
    a.value = a.from + (a.to - a.from) * ease(k);
    if (k < 1.0f && a.from != a.to) g_busy = true;
    return a.value;
}

void anim_set(Id id, float value) { g_anim[id] = {value, value, value, g_now, 0.0f}; }

/* ------------------------------------------------------------------------ */
/* Contrôles                                                                 */
/* ------------------------------------------------------------------------ */
void clip_push(const Rect& r) {
    const Rect& p = g_clip.back();
    Rect c;
    c.x = std::max(r.x, p.x);
    c.y = std::max(r.y, p.y);
    c.w = std::max(0.0f, std::min(r.r(), p.r()) - c.x);
    c.h = std::max(0.0f, std::min(r.b(), p.b()) - c.y);
    g_clip.push_back(c);
    dl->PushClipRect(px(c.x, c.y), px(c.r(), c.b()), true);
}

void clip_pop() {
    g_clip.pop_back();
    dl->PopClipRect();
}

bool top() { return g_layer == g_top; }

void zone(int z, Id entry, Id up, Id down) {
    g_zone = z;
    g_zones.push_back({z, g_layer, entry, up, down});
}

void focus(Id id) {
    if (g_layer < (int)g_layers.size()) g_layers[g_layer].focus = id;
    g_moved = true;
}
void default_focus(Id id) {
    if (g_layer >= (int)g_layers.size()) return;
    Layer& l = g_layers[g_layer];
    l.def = id;
    if (!l.focus) l.focus = id;
}
bool has_focus(Id id) { return g_layer < (int)g_layers.size() && g_layers[g_layer].focus == id; }

bool take_back() {
    if (!top() || !nav.back) return false;
    nav.back = false;
    return true;
}

void layer_begin(const char* name) {
    g_layer++;
    if (g_layer >= (int)g_layers.size()) g_layers.resize((size_t)g_layer + 1);
    Layer& l = g_layers[g_layer];
    if (l.name != name) {
        l = Layer();
        l.name = name;
    }
    l.def = 0;
    g_seen = std::max(g_seen, g_layer);
}
void layer_end() { g_layer--; }

Hit item(Id id, const Rect& r, int flags) {
    Hit h;
    g_items.push_back({id, r, g_zone, g_layer, flags});
    if (g_layer >= (int)g_layers.size()) return h;
    Layer& l = g_layers[g_layer];
    h.focus = l.focus == id;
    if (!top()) return h;
    h.ring = h.focus && g_ring;
    const bool in = r.has(ptr.x, ptr.y) && g_clip.back().has(ptr.x, ptr.y);
    if (!(flags & DISABLED)) {
        if (ptr.pressed && in) g_active = id;
        h.hover = in && !ptr.touch && (g_active == 0 || g_active == id);
        h.down = g_active == id && in;
        if (ptr.released && g_active == id && in && !ptr.dragged) {
            h.click = true;
            l.focus = id;
            h.focus = true;
        }
        if (g_accept == id) {
            h.click = h.key = true;
            g_accept = 0;
        }
    }
    /* focus au clavier dans une liste : on la fait défiler jusqu'à lui */
    if (g_scroll && h.focus && g_moved) {
        const float top_ = r.y - g_scroll_view.y + g_scroll->y, margin = 10.0f;
        if (top_ - margin < g_scroll->target) g_scroll->target = top_ - margin;
        if (top_ + r.h + margin > g_scroll->target + g_scroll_view.h) g_scroll->target = top_ + r.h + margin - g_scroll_view.h;
    }
    return h;
}

void ring(const Rect& r, float radius, bool inside) {
    if (inside) frame(r.in(1.0f, 1.0f), T.ink, radius - 1.0f, 3.0f);
    else frame(r.in(-6.0f, -6.0f), T.ink, radius + 6.0f, 3.0f);
}

float scroll_begin(Scroll& s, const Rect& view, float content_h, float pad) {
    s.max = std::max(0.0f, content_h - view.h);
    if (top()) {
        const bool in = view.has(ptr.x, ptr.y);
        if (in && ptr.wheel != 0.0f) s.target -= ptr.wheel * 72.0f;
        if (in && ptr.pressed) {
            g_scroll_active = &s;
            s.grab = s.y;
            s.target = s.y;
            s.vel = 0.0f;
            s.drag = false;
        }
        if (g_scroll_active == &s && !ptr.pressed) {
            const float dy = ptr.press_y - ptr.y;
            if (ptr.down) {
                if (!s.drag && s.max > 0.0f && fabsf(dy) > 8.0f) {
                    s.drag = ptr.dragged = true;
                    g_active = 0;
                }
                if (s.drag) {
                    const float y = std::min(s.max, std::max(0.0f, s.grab + dy));
                    s.vel = s.vel * 0.6f + (y - s.y) / std::max(0.004f, g_dt) * 0.4f;
                    s.y = s.target = y;
                }
            } else {
                if (s.drag) s.target = s.y + s.vel * 0.28f; /* élan */
                s.drag = false;
                g_scroll_active = nullptr;
            }
        }
    }
    s.target = std::min(s.max, std::max(0.0f, s.target));
    if (!s.drag) {
        s.y += (s.target - s.y) * (g_reduced ? 1.0f : 1.0f - expf(-g_dt * 13.0f));
        if (fabsf(s.target - s.y) < 0.4f) s.y = s.target;
        else g_busy = true;
    }
    clip_push({view.x - pad, view.y, view.w + 2 * pad, view.h});
    g_scroll = &s;
    g_scroll_view = view;
    return view.y - floorf(s.y * S + 0.5f) / S;
}

void scroll_end() {
    clip_pop();
    Scroll& s = *g_scroll;
    const Rect v = g_scroll_view;
    g_scroll = nullptr;
    if (s.max <= 0.0f) return;
    /* position dans la liste */
    const float h = std::max(32.0f, (v.h - 24.0f) * v.h / (v.h + s.max));
    const float y = v.y + 12.0f + (v.h - 24.0f - h) * (s.y / s.max);
    box({v.r() - 7.0f, y, 4.0f, h}, fade(T.ink, 0.35f), 2.0f);
}

/* ------------------------------------------------------------------------ */
/* Boutons et réglages                                                       */
/* ------------------------------------------------------------------------ */
float button_w(const std::string& label, Icon i, const Type& t, float pad) {
    return text_w(t, label) + 2 * pad + (i ? 22.0f + (label.empty() ? 0.0f : 8.0f) : 0.0f);
}

bool button(Id id, const Rect& r0, const std::string& label, Kind k, bool enabled, Icon i, const Type& t, float radius) {
    const Hit h = item(id, r0, enabled ? 0 : DISABLED);
    const Rect r = h.down ? r0.in(r0.w * 0.012f + 0.5f, 1.0f) : r0;
    ImU32 bg = k == GO ? T.go : k == BAD ? T.destructive : T.fill, fg = k == GO ? T.go_ink : k == BAD ? IM_COL32_WHITE : T.ink;
    if (!enabled) {
        bg = g_layer > 0 ? fade(T.fill, 0.5f) : T.cell; /* visible aussi sur une fenêtre */
        fg = T.ink2;
    }
    if (k != CLEAR) box(r, bg, radius);
    if (h.hover || h.down) box(r, fade(k == GO || k == BAD ? fg : T.ink, h.down ? 0.16f : 0.07f), radius);
    const float tw = text_w(t, label), iw = i ? 22.0f : 0.0f, gap = i && !label.empty() ? 8.0f : 0.0f;
    const float room = r.w - 12.0f - iw - gap, used = std::min(tw, room);
    float x = r.cx() - (iw + gap + used) * 0.5f;
    if (i) icon(i, x + 11.0f, r.cy(), fg);
    text_in(t, {x + iw + gap, r.y, used + 0.5f, r.h}, LEFT, fg, label);
    if (h.ring) ring(r0, radius);
    return h.click;
}

bool toggle(Id id, const Rect& hit, float right, bool on) {
    const Rect r = {right - 51.0f, hit.cy() - 15.5f, 51.0f, 31.0f};
    const Hit h = item(id, hit);
    const float k = anim(id, on ? 1.0f : 0.0f);
    box(r, k >= 1.0f ? T.on : lerp(T.off, T.on, k), 15.5f);
    const Rect knob = {r.x + 2.0f + 20.0f * k, r.y + 2.0f, 27.0f, 27.0f};
    shadow(knob, 13.5f, 2.0f, 1.0f, 0.25f);
    box(knob, IM_COL32_WHITE, 13.5f);
    if (h.ring) ring(r, 15.5f);
    return h.click;
}

bool slider(Id id, const Rect& r, int* v, int lo, int hi, int step) {
    const Hit h = item(id, r, HORIZONTAL);
    const float x0 = r.x + 14.0f, x1 = r.r() - 14.0f;
    int now = *v;
    if (h.focus && top()) {
        if (nav.left) now -= step;
        if (nav.right) now += step;
        nav.left = nav.right = false;
    }
    /* un doigt qui fait défiler la liste ne doit pas changer la valeur */
    if (g_active == id && (ptr.released || (ptr.down && (!ptr.touch || fabsf(ptr.x - ptr.press_x) > 6.0f)))) {
        const float k = (ptr.x - x0) / (x1 - x0);
        now = lo + (int)floorf(k * (float)(hi - lo) / (float)step + 0.5f) * step;
    }
    now = std::min(hi, std::max(lo, now));
    const float k = (float)(now - lo) / (float)(hi - lo), x = x0 + (x1 - x0) * k;
    box({x0, r.cy() - 2.5f, x1 - x0, 5.0f}, fade(T.ink, 0.28f), 2.5f);
    if (x > x0 + 1.0f) box({x0, r.cy() - 2.5f, x - x0, 5.0f}, T.ink, 2.5f);
    const Rect knob = {x - 13.0f, r.cy() - 13.0f, 26.0f, 26.0f};
    shadow(knob, 13.0f, 4.0f, 1.0f, 0.3f);
    box(knob, IM_COL32_WHITE, 13.0f);
    frame(knob, IM_COL32(20, 20, 22, 60), 13.0f, 0.5f);
    if (h.ring) ring(knob, 13.0f);
    const bool changed = now != *v;
    *v = now;
    return changed;
}

static float segment_w(const std::string& s) { return text_w(kSecB, s) + 28.0f; }
float segments_w(const std::vector<std::string>& labels) {
    float w = 4.0f + 2.0f * (float)(labels.size() - 1);
    for (const std::string& s : labels) w += segment_w(s);
    return w;
}
int segments(Id id, float right, float cy, const std::vector<std::string>& labels, int cur) {
    const float w = segments_w(labels);
    const Rect r = {right - w, cy - 22.0f, w, 44.0f};
    box(r, T.fill, 11.0f);
    float x = r.x + 2.0f;
    int picked = -1;
    for (int i = 0; i < (int)labels.size(); i++) {
        const Rect b = {x, r.y + 2.0f, segment_w(labels[i]), 40.0f};
        const Hit h = item(id + (Id)i, b);
        if (i == cur) {
            shadow(b, 9.0f, 3.0f, 1.0f, 0.18f);
            box(b, T.seg_on, 9.0f);
        } else if (h.hover) {
            box(b, fade(T.ink, 0.06f), 9.0f);
        }
        text_in(i == cur ? kSecB : kSec, b, CENTER, T.ink, labels[i]);
        if (h.ring) ring(b, 9.0f);
        if (h.click && i != cur) picked = i;
        x += b.w + 2.0f;
    }
    return picked;
}

void badge(float right, float cy, int n) {
    const std::string s = std::to_string(n);
    const float w = std::max(20.0f, text_w(kTinyB, s) + 12.0f);
    const Rect r = {right - w, cy - 10.0f, w, 20.0f};
    box(r, T.badge, 10.0f);
    text_in(kTinyB, r, CENTER, IM_COL32_WHITE, s);
}

/* ------------------------------------------------------------------------ */
/* Pages et listes                                                           */
/* ------------------------------------------------------------------------ */
Page page(bool subtitle) {
    /* contenu de 1500 points au plus, centré sur un écran très large */
    const float pad = std::max(56.0f, (W - 1500.0f) * 0.5f), top_ = kBarH() + (compact ? 8.0f : 26.0f);
    const float head = !compact && subtitle ? 60.0f : 44.0f, gap = compact ? 8.0f : 18.0f;
    Page p;
    p.head = {pad, top_, W - 2 * pad, head};
    p.body = {pad, top_ + head + gap, W - 2 * pad, H - top_ - head - gap - (compact ? 14.0f : 28.0f)};
    return p;
}

void page_title(const Rect& r, const std::string& title, const std::string& sub, ImU32 sub_col) {
    const Type t = compact ? Type{DISPLAY, 24, 30} : Type{DISPLAY, 34, 40};
    if (compact || sub.empty()) {
        text_in(t, r, LEFT, T.ink, title);
        return;
    }
    text_in(t, {r.x, r.y, r.w, 40.0f}, LEFT, T.ink, title);
    text_in(kSec, {r.x, r.y + 40.0f, r.w, 20.0f}, LEFT, sub_col ? sub_col : T.ink2, sub);
}

float row_h() { return compact ? 48.0f : 56.0f; }

void row_bg(const Rect& r, const Hit& h, bool selected, bool first) {
    if (!first) hline(r.x + 16.0f, r.r(), r.y, T.line);
    const Rect in = {r.x + 5.0f, r.y + 4.0f, r.w - 10.0f, r.h - 7.0f};
    if (selected) box(in, T.fill, 16.0f);
    if (h.hover || h.down) box(in, fade(T.ink, h.down ? 0.10f : 0.05f), 16.0f);
    if (h.ring) ring(in, 16.0f, true);
}

void row_text(const Rect& r, const std::string& label, const std::string& sub, ImU32 col, bool strong) {
    if (sub.empty()) {
        text_in(strong ? kBodyB : kBody, r, LEFT, col, label);
        return;
    }
    const float y = r.cy() - (compact ? 19.0f : 20.0f);
    text_in(strong ? kBodyB : kBody, {r.x, y, r.w, 22.0f}, LEFT, col, label);
    text_in(compact ? kNote : kFoot, {r.x, y + 22.0f, r.w, compact ? 16.0f : 18.0f}, LEFT, T.ink2, sub);
}

/* ------------------------------------------------------------------------ */
/* Menus et messages                                                         */
/* ------------------------------------------------------------------------ */
void menu_open(Id owner, const Rect& anchor, std::vector<MenuItem> items, int cur, float min_w) {
    g_menu.open = true;
    g_menu.owner = owner;
    g_menu.anchor = anchor;
    g_menu.items = std::move(items);
    g_menu.cur = cur;
    g_menu.min_w = min_w;
    g_menu.scroll = Scroll();
    g_menu.done_owner = 0;
    g_busy = true;
}

bool menu_pick(Id owner, int* index) {
    if (!owner || g_menu.done_owner != owner) return false;
    g_menu.done_owner = 0;
    *index = g_menu.done;
    return true;
}

void menu_draw() {
    if (!g_menu.open || g_menu.drawn) return;
    g_menu.drawn = true;
    layer_begin("menu");
    const float row = 44.0f, pad = 6.0f;
    float w = g_menu.min_w;
    for (const MenuItem& m : g_menu.items) w = std::max(w, text_w(kBody, m.label) + 12.0f + 34.0f + 20.0f + 2 * pad);
    w = std::min(w, W - 24.0f);
    const float full = row * (float)g_menu.items.size(), h = std::min(full + 2 * pad, H - 24.0f);
    const Rect a = g_menu.anchor;
    Rect r = {std::min(std::max(12.0f, a.x), W - w - 12.0f), a.b() + 8.0f, w, h};
    if (r.b() > H - 12.0f) r.y = a.y - 8.0f - h >= 12.0f ? a.y - 8.0f - h : H - 12.0f - h;
    shadow(r, 18.0f, 26.0f, 8.0f, 0.32f);
    box(r, T.solid, 18.0f);
    if (T.dark) frame(r, T.line, 18.0f, 0.5f);
    zone(1);
    const Rect view = r.in(pad, pad);
    if (!top()) { /* 1re image : l'élément choisi est visible tout de suite */
        g_menu.scroll.y = g_menu.scroll.target = std::max(0.0f, row * (float)std::max(0, g_menu.cur) - view.h * 0.5f + row * 0.5f);
    }
    float y = scroll_begin(g_menu.scroll, view, full);
    bool close = false;
    for (int i = 0; i < (int)g_menu.items.size(); i++, y += row) {
        const MenuItem& m = g_menu.items[i];
        const Rect b = {view.x, y, view.w, row};
        const Id id = make_id("menu", i);
        if (i == std::max(0, g_menu.cur)) default_focus(id);
        const Hit hit = item(id, b);
        if (b.b() < view.y || b.y > view.b()) continue;
        if (hit.hover || hit.ring || hit.down) box(b, T.fill, 12.0f);
        const ImU32 col = m.danger ? T.bad_solid : T.ink;
        if (i == g_menu.cur) icon(I_CHECK, b.x + 22.0f, b.cy(), T.ink, 20.0f);
        else if (m.icon) icon(m.icon, b.x + 23.0f, b.cy(), col);
        text_in(i == g_menu.cur ? kBodyB : kBody, {b.x + 44.0f, b.y, b.w - 56.0f, row}, LEFT, col, m.label);
        if (hit.ring) ring(b, 12.0f, true);
        if (hit.click) {
            g_menu.done_owner = g_menu.owner;
            g_menu.done = i;
            close = true;
        }
    }
    scroll_end();
    if (take_back()) close = true;
    if (top() && ptr.pressed && !r.has(ptr.x, ptr.y)) close = true;
    if (close) {
        g_menu.open = false;
        g_busy = true;
    }
    layer_end();
}

bool select(Id id, const Rect& r, const std::vector<std::string>& options, int* cur, const Type& t) {
    const Hit h = item(id, r);
    box(r, T.fill, 12.0f);
    if (h.hover || h.down) box(r, fade(T.ink, h.down ? 0.12f : 0.06f), 12.0f);
    const std::string now = *cur >= 0 && *cur < (int)options.size() ? options[*cur] : std::string();
    text_in(t, {r.x + 14.0f, r.y, r.w - 14.0f - 32.0f, r.h}, LEFT, T.ink, now);
    icon(I_DOWN, r.r() - 19.0f, r.cy() + 0.5f, T.ink, 20.0f);
    if (h.ring) ring(r, 12.0f);
    if (h.click) {
        std::vector<MenuItem> items;
        for (const std::string& s : options) items.push_back({s});
        menu_open(id, r, items, *cur, r.w);
    }
    int pick;
    if (menu_pick(id, &pick) && pick != *cur) {
        *cur = pick;
        return true;
    }
    return false;
}

void toast(const std::string& s, bool ok) {
    if (s.empty()) return;
    g_toast.text = s;
    g_toast.ok = ok;
    g_toast.t0 = g_now;
    g_busy = true;
}

}  // namespace look
}  // namespace solo
