#include "settings.h"
#include "shader.h"
#include "cloud.h"
#include "solo_dexsync.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "solo_store.h"
#include "version.h"

namespace fs = std::filesystem;

namespace solo {

namespace {

const char* kActionLabel[ACT_COUNT] = {
    "A", "B", "Start", "Select", "Up", "Down", "Left", "Right",
    "L (GBA)", "R (GBA)", "Auto-Fire A", "Auto-Fire B", "Speed Up", "Speed Down",
};
const char* kActionId[ACT_COUNT] = {
    "a", "b", "start", "select", "up", "down", "left", "right",
    "l", "r", "turbo_a", "turbo_b", "speed_up", "speed_down",
};
/* Nom de l'action dans le moteur Game Boy (nullptr = pas d'équivalent). */
const char* kGbAction[ACT_COUNT] = {
    "a", "b", "start", "select", "up", "down", "left", "right",
    nullptr, nullptr, "save_state", "load_state", "fast_forward", "toggle_max_speed",
};
/* Nom du bouton dans input.cfg de gba-recomp (nullptr = ligne solo.*). */
const char* kGbaButton[ACT_COUNT] = {
    "a", "b", "start", "select", "up", "down", "left", "right",
    "l", "r", nullptr, nullptr, nullptr, nullptr,
};
const char* kWindowLabel[WIN_COUNT] = {"Small", "Medium", "Large", "Huge", "Full Screen"};
const int kGbScale[WIN_COUNT] = {3, 4, 5, 6, 5};
const int kGbaScale[WIN_COUNT] = {2, 3, 4, 5, 4};
/* Pokémon sauvages chromatiques : 1 sur N (0 = taux du jeu, 1/8192) */
constexpr int SHINY_COUNT = 6;
const int kShinyRate[SHINY_COUNT] = {0, 4096, 1024, 512, 100, 50};
const char* kShinyLabel[SHINY_COUNT] = {"Original (1/8192)", "1/4096", "1/1024", "1/512", "1/100", "1/50"};

fs::path settings_path() { return fs::path(save_dir()) / "settings.ini"; }

/* Nom de touche compris par gba-recomp, ou nullptr. */
const char* gba_key_name(int sc) {
    static char buf[2];
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) {
        buf[0] = (char)('A' + (sc - SDL_SCANCODE_A));
        buf[1] = 0;
        return buf;
    }
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) {
        buf[0] = (char)('1' + (sc - SDL_SCANCODE_1));
        buf[1] = 0;
        return buf;
    }
    switch (sc) {
        case SDL_SCANCODE_0: return "0";
        case SDL_SCANCODE_UP: return "Up";
        case SDL_SCANCODE_DOWN: return "Down";
        case SDL_SCANCODE_LEFT: return "Left";
        case SDL_SCANCODE_RIGHT: return "Right";
        case SDL_SCANCODE_RETURN: return "Enter";
        case SDL_SCANCODE_SPACE: return "Space";
        case SDL_SCANCODE_TAB: return "Tab";
        case SDL_SCANCODE_BACKSPACE: return "Backspace";
        case SDL_SCANCODE_LSHIFT: return "LeftShift";
        case SDL_SCANCODE_RSHIFT: return "RightShift";
        case SDL_SCANCODE_GRAVE: return "Backquote";
        case SDL_SCANCODE_LCTRL: return "LeftCtrl";
        case SDL_SCANCODE_RCTRL: return "RightCtrl";
        case SDL_SCANCODE_LALT: return "LeftAlt";
        case SDL_SCANCODE_COMMA: return "Comma";
        case SDL_SCANCODE_PERIOD: return "Period";
        case SDL_SCANCODE_SLASH: return "Slash";
        case SDL_SCANCODE_SEMICOLON: return "Semicolon";
        case SDL_SCANCODE_MINUS: return "Minus";
        case SDL_SCANCODE_EQUALS: return "Equal";
        default: return nullptr;
    }
}

/* Nom gilrs (gba-recomp) d'un bouton/gâchette SDL, ou nullptr. */
const char* gba_pad_name(PadBind p) {
    if (p.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) return "LeftTrigger2";
    if (p.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) return "RightTrigger2";
    switch (p.button) {
        case SDL_CONTROLLER_BUTTON_A: return "South";
        case SDL_CONTROLLER_BUTTON_B: return "East";
        case SDL_CONTROLLER_BUTTON_X: return "West";
        case SDL_CONTROLLER_BUTTON_Y: return "North";
        case SDL_CONTROLLER_BUTTON_BACK: return "Select";
        case SDL_CONTROLLER_BUTTON_START: return "Start";
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "LeftTrigger";
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "RightTrigger";
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "LeftThumb";
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "RightThumb";
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return "DPadUp";
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "DPadDown";
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "DPadLeft";
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "DPadRight";
        default: return nullptr;
    }
}

std::string key_label(int sc) {
    if (sc < 0) return "-";
    const char* n = SDL_GetScancodeName((SDL_Scancode)sc);
    return (n && n[0]) ? n : "?";
}

std::string pad_label(PadBind p) {
    if (p.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) return "LT";
    if (p.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) return "RT";
    switch (p.button) {
        case SDL_CONTROLLER_BUTTON_A: return "A";
        case SDL_CONTROLLER_BUTTON_B: return "B";
        case SDL_CONTROLLER_BUTTON_X: return "X";
        case SDL_CONTROLLER_BUTTON_Y: return "Y";
        case SDL_CONTROLLER_BUTTON_BACK: return "View";
        case SDL_CONTROLLER_BUTTON_START: return "Menu";
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "LB";
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "RB";
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "L3";
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "R3";
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return "D-pad up";
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "D-pad down";
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "D-pad left";
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "D-pad right";
        case -1: return "-";
        default: return "Button " + std::to_string(p.button);
    }
}

/* Réécrit runtime_prefs.ini du moteur Game Boy en ne touchant qu'à nos clés. */
void write_gb_prefs(const Settings& s) {
    char* pref = SDL_GetPrefPath("gbrecompiled", "runtime");
    if (!pref) return;
    const fs::path path = fs::path(pref) / "runtime_prefs.ini";
    SDL_free(pref);

    std::vector<std::string> ours;
    char line[128];
    for (int a = 0; a < ACT_COUNT; a++) {
        if (!kGbAction[a]) continue;
        if (s.key[a] >= 0) {
            snprintf(line, sizeof(line), "keyboard.%s.0=key:%d", kGbAction[a], s.key[a]);
            ours.push_back(line);
        }
        if (s.pad[a].axis >= 0) {
            snprintf(line, sizeof(line), "controller.%s.0=axis:%d:+", kGbAction[a], s.pad[a].axis);
            ours.push_back(line);
        } else if (s.pad[a].button >= 0) {
            snprintf(line, sizeof(line), "controller.%s.0=button:%d", kGbAction[a], s.pad[a].button);
            ours.push_back(line);
        }
    }
    snprintf(line, sizeof(line), "audio.volume_percent=%d", s.volume);
    ours.push_back(line);

    auto is_ours = [&](const std::string& l) {
        if (l.rfind("audio.volume_percent=", 0) == 0) return true;
        for (int a = 0; a < ACT_COUNT; a++) {
            if (!kGbAction[a]) continue;
            if (l.rfind(std::string("keyboard.") + kGbAction[a] + ".0=", 0) == 0) return true;
            if (l.rfind(std::string("controller.") + kGbAction[a] + ".0=", 0) == 0) return true;
        }
        return false;
    };
    std::vector<std::string> lines;
    {
        std::ifstream in(path);
        std::string l;
        while (std::getline(in, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (!is_ours(l)) lines.push_back(l);
        }
    }
    std::ofstream out(path, std::ios::trunc);
    for (const auto& l : lines) out << l << "\n";
    for (const auto& l : ours) out << l << "\n";
}

/* Écrit input.cfg de gba-recomp (manette active + nos touches). */
void write_gba_input(const Settings& s, const Settings& defaults) {
    const char* appdata = getenv("APPDATA");
    if (!appdata) return;
    const fs::path dir = fs::path(appdata) / "gba-recomp";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream out(dir / "input.cfg", std::ios::trunc);
    out << "# Written by GB Solo Legacy (Options). Edit from the launcher.\n";
    out << "device = gamepad\n";
    for (int a = 0; a < ACT_COUNT; a++) {
        const char* key = gba_key_name(s.key[a]);
        if (!key) key = gba_key_name(defaults.key[a]);
        const char* pad = gba_pad_name(s.pad[a]);
        if (!pad) pad = gba_pad_name(defaults.pad[a]);
        if (kGbaButton[a]) {
            if (key) out << "key." << kGbaButton[a] << " = " << key << "\n";
            if (pad) out << "pad." << kGbaButton[a] << " = " << pad << "\n";
        } else {
            if (key) out << "solo." << kActionId[a] << ".key = " << key << "\n";
            if (pad) out << "solo." << kActionId[a] << ".pad = " << pad << "\n";
        }
    }
}

void set_env(const char* name, const std::string& value) {
#if defined(_WIN32)
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

}  // namespace

void settings_defaults(Settings* s) {
    *s = Settings();
    const int keys[ACT_COUNT] = {
        SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_RETURN, SDL_SCANCODE_BACKSPACE,
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
        SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_C, SDL_SCANCODE_V,
        SDL_SCANCODE_TAB, SDL_SCANCODE_GRAVE,
    };
    const int buttons[ACT_COUNT] = {
        SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT,
        SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
        SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_X, -1, -1,
    };
    for (int a = 0; a < ACT_COUNT; a++) {
        s->key[a] = keys[a];
        s->pad[a].button = buttons[a];
        s->pad[a].axis = -1;
    }
    s->pad[ACT_SPEED_UP].axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    s->pad[ACT_SPEED_DOWN].axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT;
}

void settings_load(Settings* s) {
    settings_defaults(s);
    std::ifstream in(settings_path());
    std::string l;
    int controls = 1;
    while (std::getline(in, l)) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
        const int n = atoi(v.c_str());
        if (k == "controls") controls = n;
        else if (k == "shader") s->shader = v;
        else if (k == "volume") s->volume = n < 0 ? 0 : n > 100 ? 100 : n;
        else if (k == "window") s->window = (n >= 0 && n < WIN_COUNT) ? n : WIN_LARGE;
        else if (k == "shiny") s->shiny = (n >= 0 && n < SHINY_COUNT) ? n : 0;
        else if (k == "autosave") s->autosave = n != 0;
        for (int a = 0; a < ACT_COUNT; a++) {
            const std::string id = kActionId[a];
            if (k == "key." + id) s->key[a] = n;
            else if (k == "pad." + id) s->pad[a].button = n;
            else if (k == "axis." + id) s->pad[a].axis = n;
        }
    }
    /* v1.0.10 : tirs automatiques A/B échangés entre X et Y (anciens réglages par défaut) */
    if (controls < 2 && s->pad[ACT_TURBO_A].button == SDL_CONTROLLER_BUTTON_X &&
        s->pad[ACT_TURBO_B].button == SDL_CONTROLLER_BUTTON_Y) {
        s->pad[ACT_TURBO_A].button = SDL_CONTROLLER_BUTTON_Y;
        s->pad[ACT_TURBO_B].button = SDL_CONTROLLER_BUTTON_X;
    }
}

bool settings_save(const Settings& s) {
    std::error_code ec;
    fs::create_directories(save_dir(), ec);
    std::ofstream out(settings_path(), std::ios::trunc);
    if (!out) return false;
    out << "# GB Solo Legacy settings\n";
    out << "controls=2\n";
    out << "volume=" << s.volume << "\n";
    out << "window=" << s.window << "\n";
    out << "shader=" << s.shader << "\n";
    out << "shiny=" << s.shiny << "\n";
    out << "autosave=" << (s.autosave ? 1 : 0) << "\n";
    for (int a = 0; a < ACT_COUNT; a++) {
        out << "key." << kActionId[a] << "=" << s.key[a] << "\n";
        out << "pad." << kActionId[a] << "=" << s.pad[a].button << "\n";
        out << "axis." << kActionId[a] << "=" << s.pad[a].axis << "\n";
    }
    return (bool)out;
}

void settings_apply(const Settings& s, bool gba) {
    Settings defaults;
    settings_defaults(&defaults);
    write_gb_prefs(s);
    write_gba_input(s, defaults);
    set_env("GBSOLO_VOLUME", std::to_string(s.volume));
    set_env("GBSOLO_WINDOW_SCALE", std::to_string(gba ? kGbaScale[s.window] : kGbScale[s.window]));
    set_env("GBSOLO_FULLSCREEN", s.window == WIN_FULLSCREEN ? "1" : "0");
    set_env("GBSOLO_SHINY_RATE", std::to_string(kShinyRate[s.shiny < 0 || s.shiny >= SHINY_COUNT ? 0 : s.shiny]));
    set_env("GBSOLO_AUTOSAVE", s.autosave ? "1" : "0");
    autosave_init(s.autosave);
    /* shaders : SDL dessine avec OpenGL (OpenGL ES sur Android) */
    shader::select(s.shader);
#if !defined(__ANDROID__)
    set_env("SDL_RENDER_DRIVER", s.shader.empty() ? "" : "opengl");
#endif
}

void delete_all_saves() {
    std::error_code ec;
    std::vector<fs::path> victims;
    for (const auto& e : fs::directory_iterator(save_dir(), ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string n = e.path().filename().string();
        const std::string ext = e.path().extension().string();
        if (n == "exchange.dat" || ext == ".sav" || ext == ".rtc" || ext == ".boxes" || ext.rfind(".state", 0) == 0) victims.push_back(e.path());
    }
    for (const fs::path& p : victims) fs::remove(p, ec);
    cloud::forget({}, true);
}

/* --- Onglet Options ----------------------------------------------------------- */

using namespace look;

namespace {
const char* kCategory[] = {"Game", "Display", "Controls", "Cloud", "Saves"};
const Icon kCategoryIcon[] = {I_LIBRARY, I_SCREEN, I_GAME, I_CLOUD, I_DISK};

/* Lignes d'une carte, de haut en bas. */
struct Rows {
    Rect card; /* x, largeur et haut de la carte */
    float y;
    int n = 0;
    Rows(float x, float top_, float w, int count) : card{x, top_, w, row_h() * (float)count}, y(top_) {
        box(card, T.cell, compact ? 18.0f : 22.0f);
    }
    Rect next() {
        const Rect r = {card.x, y, card.w, row_h()};
        y += r.h;
        n++;
        return r;
    }
    /* ligne avec un réglage à droite */
    Rect setting(const std::string& label, const std::string& sub, float right_w) {
        const Rect r = next();
        if (n > 1) hline(r.x + 16.0f, r.r(), r.y, T.line);
        row_text({r.x + 16.0f, r.y, r.w - 44.0f - right_w, r.h}, label, sub, T.ink);
        return r;
    }
    /* ligne qui est un bouton ; `value` à droite */
    bool action(Id id, const std::string& label, const std::string& sub, bool danger = false, const std::string& value = "",
                bool chevron = false) {
        const Rect r = next();
        const Hit h = item(id, r);
        row_bg(r, h, false, n == 1);
        const float right = r.r() - (chevron ? 40.0f : 16.0f), vw = value.empty() ? 0.0f : std::min(text_w(kSec, value) + 2.0f, r.w * 0.5f);
        row_text({r.x + 16.0f, r.y, right - vw - 16.0f - r.x - 16.0f, r.h}, label, sub, danger ? T.bad : T.ink);
        if (vw > 0.0f) text_in(kSec, {right - vw, r.y, vw, r.h}, RIGHT, T.ink2, value);
        if (chevron) icon(I_NEXT, r.r() - 24.0f, r.cy(), T.ink2, 18.0f);
        return h.click;
    }
};

float foot(float x, float y, float w, const std::string& s, ImU32 col = 0) {
    const Type t = compact ? kNote : kFoot;
    return text_wrap(t, {x + 16.0f, y + 8.0f, w - 32.0f, 0}, LEFT, col ? col : T.ink2, s) + 8.0f;
}

std::string cloud_text(const cloud::Status& cs) {
    switch (cs.state) {
        case cloud::State::NotConfigured: return "";
        case cloud::State::Connecting: return "Connecting\xE2\x80\xA6";
        case cloud::State::Syncing: return "Syncing\xE2\x80\xA6";
        default: return cs.last_ok ? "Saves synced" : "Not synced";
    }
}
}  // namespace

std::string cloud_label() { return cloud_text(cloud::status()); }

OptionsScreen::~OptionsScreen() { release(); }

void OptionsScreen::release() {
    if (frame_tex_) SDL_DestroyTexture(frame_tex_);
    frame_tex_ = nullptr;
}

void OptionsScreen::open() {
    browser_ = false;
    capture_ = -1;
    if (presets_.empty()) presets_ = shader::list_presets();
}

void OptionsScreen::show(Category c) {
    if (c != cat_) scroll_ = Scroll();
    cat_ = c;
    browser_ = false;
}

Id OptionsScreen::category_id() const { return make_id("opt.cat", cat_); }

bool OptionsScreen::back() {
    if (!browser_) return false;
    browser_ = false;
    focus(make_id("opt.shader"));
    return true;
}

void OptionsScreen::draw(Settings& s) {
    preview_on_ = false;
    if (browser_) {
        draw_browser(s);
        return;
    }
    const Page p = page(false);
    page_title(p.head, "Options");
    /* --- catégories --- */
    const float lw = compact ? 200.0f : 260.0f, gap = compact ? 12.0f : 20.0f;
    Category want = cat_;
    zone(10, category_id());
    {
        Rows rows(p.body.x, p.body.y, lw, CATEGORY_COUNT);
        for (int i = 0; i < CATEGORY_COUNT; i++) {
            const Rect r = rows.next();
            const Hit h = item(make_id("opt.cat", i), r, EAGER);
            row_bg(r, h, i == cat_, i == 0);
            icon(kCategoryIcon[i], r.x + 27.0f, r.cy(), T.ink);
            text_in(i == cat_ ? kBodyB : kBody, {r.x + 50.0f, r.y, r.w - 60.0f, r.h}, LEFT, T.ink, kCategory[i]);
            if (h.click || h.ring) want = (Category)i; /* clavier : la page suit le focus */
        }
    }
    /* --- réglages de la catégorie --- */
    const Rect pane = {p.body.x + lw + gap, p.body.y, p.body.w - lw - gap, p.body.h};
    zone(11);
    const float y0 = scroll_begin(scroll_, pane, content_h_, 8.0f);
    float y = y0;
    const float x = pane.x, w = pane.w;
    const cloud::Status cs = cloud::status();
    switch (cat_) {
        case CAT_GAME: {
            Rows rows(x, y, w, 3);
            Rect r = rows.setting("Auto-Save", "Saves each time you change map", 60.0f);
            if (toggle(make_id("opt.auto"), r, r.r() - 16.0f, s.autosave)) s.autosave = !s.autosave;
            const float sw = compact ? 180.0f : 220.0f;
            r = rows.setting("Volume", "", sw + 60.0f);
            slider(make_id("opt.vol"), {r.r() - 16.0f - 54.0f - sw, r.y, sw, r.h}, &s.volume, 0, 100, 5);
            text_in(kSec, {r.r() - 66.0f, r.y, 50.0f, r.h}, RIGHT, T.ink2, std::to_string(s.volume) + "%");
            r = rows.setting("Shiny Odds", "Wild Pok\xC3\xA9mon in generations 2 and 3", 200.0f);
            std::vector<std::string> odds(kShinyLabel, kShinyLabel + SHINY_COUNT);
            const float oh = compact ? 40.0f : 44.0f;
            look::select(make_id("opt.shiny"), {r.r() - 12.0f - 196.0f, r.cy() - oh * 0.5f, 196.0f, oh}, odds, &s.shiny, kSecB);
            y = rows.y;
            break;
        }
        case CAT_DISPLAY: {
#if defined(__ANDROID__)
            const bool window = false; /* toujours en plein écran */
#else
            const bool window = true;
#endif
            Rows rows(x, y, w, window ? 2 : 1);
            if (rows.action(make_id("opt.shader"), "Shader", "Makes the picture look like a real screen", false,
                            presets_.empty() ? "None installed" : shader::display_name(s.shader), !presets_.empty()) &&
                !presets_.empty())
                open_browser(s);
            if (window) {
                const std::vector<std::string> sizes(kWindowLabel, kWindowLabel + WIN_COUNT);
                const Rect r = rows.setting("Window Size", "", segments_w(sizes));
                const int k = segments(make_id("opt.window"), r.r() - 10.0f, r.cy(), sizes, s.window);
                if (k >= 0) s.window = k;
            }
            y = rows.y;
            break;
        }
        case CAT_CONTROLS: {
#if defined(__ANDROID__)
            const bool keys = false; /* téléphone : manette seulement */
#else
            const bool keys = true;
#endif
            const float cw = compact ? 104.0f : 120.0f;
            {
                const float hx = x + w - 16.0f - cw;
                text_in(kNote, {hx, y, cw, 26.0f}, CENTER, T.ink2, "Controller");
                if (keys) text_in(kNote, {hx - 8.0f - cw, y, cw, 26.0f}, CENTER, T.ink2, "Keyboard");
                y += 26.0f;
            }
            Rows rows(x, y, w, ACT_COUNT);
            for (int a = 0; a < ACT_COUNT; a++) {
                const Rect r = rows.next();
                const Hit h = item(make_id("opt.bind", a), r);
                row_bg(r, h, false, a == 0);
                text_in(kBody, {r.x + 16.0f, r.y, r.w * 0.5f, r.h}, LEFT, T.ink, kActionLabel[a]);
                float cx = r.r() - 16.0f - cw;
                for (int k = 0; k < (keys ? 2 : 1); k++, cx -= cw + 8.0f) {
                    const Rect chip = {cx, r.cy() - 16.0f, cw, 32.0f};
                    box(chip, T.fill, 9.0f);
                    text_in(kSec, chip.in(6.0f, 0), CENTER, T.ink, k == 0 ? pad_label(s.pad[a]) : key_label(s.key[a]));
                }
                if (h.click) capture_ = a;
            }
            y = rows.y + (compact ? 10.0f : 16.0f);
            Rows reset(x, y, w, 1);
            if (reset.action(make_id("opt.reset"), "Reset to Defaults", "")) {
                Settings d;
                settings_defaults(&d);
                for (int a = 0; a < ACT_COUNT; a++) {
                    s.key[a] = d.key[a];
                    s.pad[a] = d.pad[a];
                }
                toast("Controls reset");
            }
            y = reset.y;
            y += foot(x, y, w, keys ? "Choose an action, then press the new key or controller button." : "Choose an action, then press the new controller button.");
            break;
        }
        case CAT_CLOUD: {
            if (cs.state == cloud::State::NotConfigured) {
                Rows rows(x, y, w, 1);
                if (rows.action(make_id("opt.server"), "Set Up a Server\xE2\x80\xA6", "Nextcloud, ownCloud, Synology, QNAP, Koofr, Yandex Disk")) open_form();
                y = rows.y;
                y += foot(x, y, w, "Keeps your saves on your own WebDAV server. They sync when the launcher opens and after each game.");
                if (!cs.message.empty()) y += foot(x, y, w, cs.message, cs.last_ok ? T.ink2 : T.bad);
                break;
            }
            const bool idle_ = cs.state == cloud::State::Idle;
            Rows rows(x, y, w, 5);
            Rect r = rows.setting("Status", cs.message, 150.0f);
            text_in(kSec, {r.r() - 16.0f - 150.0f, r.y, 150.0f, r.h}, RIGHT, idle_ && !cs.last_ok ? T.bad : T.ink2, cloud_text(cs));
            r = rows.setting("Server", "", w * 0.5f);
            text_in(kSec, {r.x + r.w * 0.4f, r.y, r.w * 0.6f - 16.0f, r.h}, RIGHT, T.ink2, cs.server);
            if (rows.action(make_id("opt.sync"), "Sync Now", "") && idle_) cloud::start_sync();
            if (rows.action(make_id("opt.server"), "Edit Server\xE2\x80\xA6", "") && idle_) open_form();
            if (rows.action(make_id("opt.off"), "Disconnect Server\xE2\x80\xA6", "", true)) {
                what_ = ASK_DISCONNECT;
                confirm_.open("Disconnect the server?", "Your saves stay on this device and on the server, but stop syncing.", "Disconnect", BAD);
            }
            y = rows.y;
            y += foot(x, y, w, "Your saves sync when the launcher opens and after each game.");
            break;
        }
        default: {
            Rows rows(x, y, w, 2);
            if (rows.action(make_id("opt.dex"), "Sync Pok\xC3\xA9" "dex\xE2\x80\xA6", "Share caught and seen Pok\xC3\xA9mon between all your saves")) open_dex_sync();
            if (rows.action(make_id("opt.delete"), "Delete All Saves\xE2\x80\xA6", "", true)) open_delete_all();
            y = rows.y;
            y += foot(x, y, w, "GB Solo Legacy " GBSOLO_VERSION);
            break;
        }
    }
    content_h_ = y - y0 + (scroll_.max > 0.0f || y - y0 > pane.h ? 8.0f : 0.0f);
    scroll_end();
    if (want != cat_) {
        cat_ = want;
        scroll_ = Scroll();
        content_h_ = 0.0f;
        wake();
    }
}

/* --- Fenêtres (sur n'importe quel onglet) ------------------------------------- */
/* Pendant une synchronisation, les fichiers changent : on attend. */
static bool saves_syncing() {
    if (!cloud::busy()) return false;
    toast("Saves are syncing. Try again in a moment.", false);
    return true;
}

void OptionsScreen::open_delete_all() {
    if (saves_syncing()) return;
    what_ = ASK_DELETE;
    confirm_.open("Delete all saves?",
                  std::string("Every game save and the Exchange Room will be erased") +
                      (cloud::signed_in() ? ", here and in the cloud" : " from this device") + ". You can\xE2\x80\x99t undo this.",
                  "Delete All", BAD, "DELETE ALL");
}

void OptionsScreen::open_dex_sync() {
    if (saves_syncing()) return;
    const DexSyncResult r = dex_sync(false);
    if (r.saves < 2) {
        toast("Sync Pok\xC3\xA9" "dex needs at least 2 saves.", false);
        return;
    }
    if (r.changed == 0) {
        toast("Every Pok\xC3\xA9" "dex is already in sync.");
        return;
    }
    what_ = ASK_DEX;
    confirm_.open("Sync every Pok\xC3\xA9" "dex?",
                  "Pok\xC3\xA9mon caught or seen in one save will count in all " + std::to_string(r.saves) +
                      " saves, up to each game\xE2\x80\x99s own Pok\xC3\xA9" "dex. " + std::to_string(r.changed) +
                      (r.changed == 1 ? " save" : " saves") + " will change. You can\xE2\x80\x99t undo this.",
                  "Sync", GO, "SYNC");
}

void OptionsScreen::windows(Settings& s) {
    (void)s;
    if (confirm_.active() && confirm_.draw() == Dialog::CONFIRMED) {
        if (what_ == ASK_DEX) {
            const DexSyncResult d = dex_sync(true);
            saves_changed_ = true;
            if (!d.error.empty()) toast(d.error, false);
            else
                toast(std::to_string(d.changed) + (d.changed == 1 ? " save updated: " : " saves updated: ") + std::to_string(d.caught) +
                      " caught, " + std::to_string(d.seen) + " seen");
        } else if (what_ == ASK_DELETE) {
            const bool online = cloud::signed_in();
            delete_all_saves();
            saves_changed_ = true;
            toast(online ? "All saves deleted, here and in the cloud" : "All saves deleted");
        } else {
            cloud::disconnect();
        }
    }
    if (form_) draw_form();
    if (capture_ >= 0) { /* touche à choisir : les événements vont à capture_key / capture_pad */
        layer_begin("capture");
        const float w = 380.0f, h = 22.0f + 25.0f + 6.0f + 40.0f + 18.0f + 44.0f + 22.0f;
        const Rect r = {(W - w) * 0.5f, (H - h) * 0.5f, w, h};
        box({0, 0, W, H}, T.veil, 0.0f);
        shadow(r, 26.0f, 46.0f, 16.0f, 0.4f);
        box(r, T.solid, 26.0f);
        if (T.dark) frame(r, T.line, 26.0f, 0.5f);
        text_in(kHead, {r.x + 22.0f, r.y + 22.0f, w - 44.0f, 25.0f}, CENTER, T.ink, std::string("New control for ") + kActionLabel[capture_]);
        text_wrap(kSec, {r.x + 22.0f, r.y + 53.0f, w - 44.0f, 40.0f}, CENTER, T.ink2,
#if defined(__ANDROID__)
                  "Press a button on your controller."
#else
                  "Press a key, or a button on your controller. Esc cancels."
#endif
        );
        const Id no = make_id("capture.no");
        default_focus(no);
        zone(1);
        if (button(no, {r.cx() - 80.0f, r.b() - 66.0f, 160.0f, 44.0f}, "Cancel") || take_back()) capture_ = -1;
        layer_end();
    }
}

/* --- Connexion au serveur WebDAV --------------------------------------------- */
void OptionsScreen::open_form() {
    form_ = true;
    form_wait_ = false;
    form_cfg_ = cloud::config();
    if (form_cfg_.url.empty()) form_cfg_.url = "https://";
    text_entry_begin();
}

void OptionsScreen::draw_form() {
    const cloud::Status cs = cloud::status();
    auto close_form = [&]() {
        form_ = false;
        text_entry_end();
    };
    /* connexion réussie : on referme */
    if (form_wait_ && cs.state != cloud::State::Connecting) {
        form_wait_ = false;
        if (cs.last_ok) {
            close_form();
            toast("Connected to " + cs.server);
            return;
        }
    }
    const bool waiting = cs.state == cloud::State::Connecting;
    bool do_connect = false;
    layer_begin("webdav");
    /* téléphone : le clavier couvre le bas de l'écran, donc tout tient en haut */
    const float w = std::min(W - 40.0f, 680.0f), pad = compact ? 12.0f : 22.0f, in = w - 2 * pad, fg = compact ? 6.0f : 10.0f;
    std::string note = "Saves go to the GBSoloLegacy folder at this address. The password stays on this device"
#if defined(_WIN32)
                       ", encrypted with your Windows account."
#else
                       "."
#endif
        ;
    const bool failed = !waiting && !cs.message.empty() && !cs.last_ok;
    if (failed) note = cs.message;
    const Type nt = compact ? kNote : kFoot;
    const float nh = text_wrap(nt, {0, 0, in, 0}, LEFT, 0, note, false);
    const float h = pad + 44.0f + fg + 3 * 44.0f + 2 * fg + 10.0f + nh + pad;
    const Rect r = {(W - w) * 0.5f, compact ? 6.0f : (H - h) * 0.5f, w, h};
    box({0, 0, W, H}, T.veil, 0.0f);
    shadow(r, 26.0f, 46.0f, 16.0f, 0.4f);
    box(r, T.solid, compact ? 22.0f : 26.0f);
    if (T.dark) frame(r, T.line, compact ? 22.0f : 26.0f, 0.5f);
    float y = r.y + pad;
    const float x = r.x + pad;

    const Id ids[3] = {make_id("dav.url"), make_id("dav.user"), make_id("dav.pass")};
    zone(1, 0, 0, ids[0]);
    const float bw = compact ? 124.0f : 140.0f;
    if (button(make_id("dav.no"), {x, y, 100.0f, 44.0f}, "Cancel") || take_back()) {
        layer_end();
        close_form();
        return;
    }
    text_in(compact ? kBodyB : kHead, {x + 110.0f, y, in - 220.0f - (bw - 100.0f), 44.0f}, CENTER, T.ink, "Cloud Server");
    if (button(make_id("dav.ok"), {x + in - bw, y, bw, 44.0f}, waiting ? "Connecting\xE2\x80\xA6" : "Connect", GO, !waiting)) do_connect = true;
    y += 44.0f + fg;

    zone(2);
    const char* labels[3] = {"Address", "User name", "Password"};
    const char* hints[3] = {"https://cloud.example.com/remote.php/dav/files/me/", "", "An app password is best"};
    std::string* values[3] = {&form_cfg_.url, &form_cfg_.user, &form_cfg_.password};
    default_focus(ids[0]);
    int next = -1;
    for (int i = 0; i < 3; i++, y += 44.0f + fg) {
        const Rect f = {x, y, in, 44.0f};
        const Hit hit = item(ids[i], f, HORIZONTAL | EAGER);
        const bool on = hit.focus && top() && !waiting;
        std::string& v = *values[i];
        if (on) {
            for (char c : nav.text)
                if ((unsigned char)c >= 0x20 && v.size() < 512) v += c;
            if (nav.erase && !v.empty()) { /* un caractère UTF-8 entier */
                size_t n = v.size() - 1;
                while (n > 0 && ((unsigned char)v[n] & 0xC0) == 0x80) n--;
                v.resize(n);
            }
        }
        std::string shown = v;
        if (i == 2) {
            shown.clear();
            for (size_t k = 0; k < v.size(); k++) shown += "\xE2\x80\xA2";
        }
        box(f, T.fill, 12.0f);
        text_in(kSec, {f.x + 14.0f, f.y, 86.0f, f.h}, LEFT, T.ink2, labels[i]);
        text_field({f.x + 92.0f, f.y, f.w - 92.0f, f.h}, shown, on ? hints[i] : "", on, false);
        if (hit.focus && !waiting) frame(f, T.ink, 12.0f, 2.0f);
        if (hit.click) {
            SDL_StartTextInput(); /* rouvre le clavier du téléphone */
            if (hit.key && i < 2) next = i + 1;
            else if (hit.key) do_connect = true;
        }
    }
    if (next >= 0) focus(ids[next]);
    y += 10.0f - fg;
    text_wrap(nt, {x, y, in, nh}, LEFT, failed ? T.bad_solid : T.ink2, note);
    layer_end();
    if (do_connect && !waiting) {
        form_wait_ = true;
        cloud::connect(form_cfg_);
    }
}

/* --- Choix du shader ----------------------------------------------------------- */
void OptionsScreen::open_browser(const Settings& s) {
    if (presets_.empty()) return;
    browser_ = true;
    pick_ = 0;
    for (int k = 0; k < (int)presets_.size(); k++)
        if (presets_[k] == s.shader) pick_ = k + 1;
    list_ = Scroll();
    focus(make_id("shader", pick_));
}

/* La liste à gauche, l'aperçu du shader surligné à droite ; choisir ne ferme
 * pas la page : Retour revient aux options. */
void OptionsScreen::draw_browser(Settings& s) {
    const Page p = page(false);
    const Id b_back = make_id("shader.back");
    zone(12, 0, 0, make_id("shader", pick_));
    if (button(b_back, {p.head.x, p.head.y, 44.0f, 44.0f}, "", PLAIN, true, I_PREV)) {
        back();
        return;
    }
    page_title({p.head.x + 58.0f, p.head.y, p.head.w - 58.0f, p.head.h}, "Shader");
    const int n = (int)presets_.size() + 1; /* + « None » */
    const float lw = compact ? 300.0f : 380.0f, gap = compact ? 12.0f : 24.0f, rh = compact ? 44.0f : 48.0f;
    const Rect list = {p.body.x, p.body.y, lw, std::min(p.body.h, rh * (float)n)};
    box(list, T.cell, compact ? 18.0f : 22.0f);
    zone(11);
    float y = scroll_begin(list_, list, rh * (float)n);
    for (int i = 0; i < n; i++, y += rh) {
        const Rect r = {list.x, y, lw, rh};
        const Hit h = item(make_id("shader", i), r, EAGER);
        if (h.focus && top()) pick_ = i;
        if (r.b() < list.y || r.y > list.b()) continue;
        const std::string rel = i == 0 ? std::string() : presets_[i - 1];
        const bool on = rel == s.shader;
        row_bg(r, h, i == pick_, i == 0);
        text_in(on ? kBodyB : kBody, {r.x + 16.0f, r.y, r.w - 60.0f, r.h}, LEFT, T.ink, shader::display_name(rel));
        if (on) icon(I_CHECK, r.r() - 26.0f, r.cy(), T.ink, 20.0f);
        if (h.click) s.shader = rel;
    }
    scroll_end();

    /* aperçu : dessiné par le lanceur après l'interface (shader_preview) */
    if (frame_.empty()) load_preview_frame();
    preview_preset_ = pick_ == 0 ? std::string() : presets_[pick_ - 1];
    const std::string err = shader::last_error();
    const bool bad = !preview_preset_.empty() && !err.empty();
    const Type ct = compact ? kNote : kFoot;
    const Rect area = {list.r() + gap, p.body.y, p.body.r() - list.r() - gap, p.body.h - ct.lh - 10.0f};
    float w = area.w - 12.0f, h = w * (float)frame_h_ / (float)std::max(1, frame_w_);
    if (h > area.h - 12.0f) {
        h = area.h - 12.0f;
        w = h * (float)frame_w_ / (float)std::max(1, frame_h_);
    }
    const Rect pic = {area.x + (area.w - w) * 0.5f, area.y + 6.0f, w, h};
    box(pic.in(-6.0f, -6.0f), IM_COL32(12, 12, 14, 255), 10.0f);
    if (frame_tex_) image((ImTextureID)frame_tex_, pic);
    text_in(ct, {area.x, pic.b() + 12.0f, area.w, ct.lh}, CENTER, bad ? T.bad : T.ink2,
            bad ? err : frame_real_ ? "Your last Game Boy picture" : "Sample picture. Play a Game Boy game to see yours here.");
    preview_on_ = true;
    preview_rect_[0] = (int)floorf(pic.x * S + 0.5f);
    preview_rect_[1] = (int)floorf(pic.y * S + 0.5f);
    preview_rect_[2] = (int)floorf(pic.w * S + 0.5f);
    preview_rect_[3] = (int)floorf(pic.h * S + 0.5f);
}

void OptionsScreen::capture_key(Settings& s, int scancode) {
    if (capture_ < 0) return;
    s.key[capture_] = scancode;
    capture_ = -1;
}

void OptionsScreen::capture_pad(Settings& s, PadBind pad) {
    if (capture_ < 0) return;
    s.pad[capture_] = pad;
    capture_ = -1;
}

bool OptionsScreen::shader_preview(std::string* preset, int rect[4], const void** pixels, int* w, int* h) const {
    if (!browser_ || !preview_on_ || frame_.empty()) return false;
    *preset = preview_preset_;
    for (int i = 0; i < 4; i++) rect[i] = preview_rect_[i];
    *pixels = frame_.data();
    *w = frame_w_;
    *h = frame_h_;
    return true;
}

/* Image d'aperçu : la dernière image d'un jeu Game Boy (enregistrée en
 * quittant le jeu), sinon un petit paysage de test 160 x 144. */
void OptionsScreen::load_preview_frame() {
    frame_real_ = false;
    frame_.clear();
    const std::string path = (fs::path(save_dir()) / "shader_preview.bin").string();
    if (FILE* f = fopen(path.c_str(), "rb")) {
        uint8_t head[12];
        if (fread(head, 1, 12, f) == 12 && memcmp(head, "GBSPRV1\0", 8) == 0) {
            const int w = head[8] | (head[9] << 8), h = head[10] | (head[11] << 8);
            if (w > 0 && h > 0 && w <= 512 && h <= 512) {
                frame_.resize((size_t)w * h);
                if (fread(frame_.data(), 4, frame_.size(), f) == frame_.size()) {
                    frame_w_ = w;
                    frame_h_ = h;
                    frame_real_ = true;
                } else {
                    frame_.clear();
                }
            }
        }
        fclose(f);
    }
    if (frame_.empty()) {
        frame_w_ = 160;
        frame_h_ = 144;
        frame_.assign(160 * 144, 0);
        for (int y = 0; y < 144; y++) {
            for (int x = 0; x < 160; x++) {
                uint32_t c;
                if (y < 64) c = 0xFF000000u | ((uint32_t)(120 + y) << 16) | ((uint32_t)(170 + y / 2) << 8) | 248; /* ciel */
                else if (x >= 64 && x < 96) c = ((x / 4 + y / 4) & 1) ? 0xFFD8C890u : 0xFFCCB880u;    /* chemin */
                else c = (((x / 8) + (y / 8)) & 1) ? 0xFF58A848u : 0xFF489838u;                       /* herbe */
                if (y >= 40 && y < 64 && x >= 110 && x < 150) c = (y < 48) ? 0xFFC04030u : 0xFFF0E8D8u; /* maison */
                const int dx = x - 40, dy = y - 100;
                if (dx * dx + dy * dy < 14 * 14) c = dy < -1 ? 0xFFE83828u : dy > 1 ? 0xFFF8F8F8u : 0xFF202020u; /* Poké Ball */
                if (dx * dx + dy * dy < 4 * 4) c = 0xFFF8F8F8u;
                frame_[y * 160 + x] = c;
            }
        }
    }
    if (frame_tex_) SDL_DestroyTexture(frame_tex_);
    frame_tex_ = nullptr;
    if (renderer_) {
        frame_tex_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, frame_w_, frame_h_);
        if (frame_tex_) {
            SDL_UpdateTexture(frame_tex_, nullptr, frame_.data(), frame_w_ * 4);
            SDL_SetTextureScaleMode(frame_tex_, SDL_ScaleModeNearest);
        }
    }
}

}  // namespace solo
