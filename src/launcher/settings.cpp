#include "settings.h"
#include "shader.h"
#include "cloud.h"
#include "solo_dexsync.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "solo_store.h"
#include "shader.h"

namespace fs = std::filesystem;

namespace solo {

namespace {

const char* kActionLabel[ACT_COUNT] = {
    "A", "B", "Start", "Select", "Up", "Down", "Left", "Right",
    "L (GBA)", "R (GBA)", "Auto-fire A", "Auto-fire B", "Speed up", "Speed down",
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
const char* kWindowLabel[WIN_COUNT] = {"Small", "Medium", "Large", "Huge", "Fullscreen"};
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

/* --- Écran Options ----------------------------------------------------------- */

namespace {
constexpr int ROW_VOLUME = 0;
constexpr int ROW_WINDOW = 1;
constexpr int ROW_SHADER = 2;      /* shader RetroArch */
constexpr int ROW_SHINY = 3;       /* taux de chromatiques */
constexpr int ROW_AUTOSAVE = 4;    /* sauvegarde automatique au changement de carte */
constexpr int ROW_CLOUD = 5;       /* sauvegarde en ligne : connexion / synchroniser */
constexpr int ROW_CLOUD_OUT = 6;   /* se déconnecter */
constexpr int ROW_DEXSYNC = 7;     /* synchroniser les Pokédex */
constexpr int ROW_DELETE_ALL = 8;  /* supprimer toutes les sauvegardes */
constexpr int ROW_FIRST_ACTION = 9;

bool cloud_online(const cloud::Status& cs) {
    return cs.state == cloud::State::Idle || cs.state == cloud::State::Syncing || cs.state == cloud::State::Conflict;
}
constexpr int ROW_RESET = ROW_FIRST_ACTION + ACT_COUNT;
constexpr int ROW_BACK = ROW_RESET + 1;
constexpr int ROW_COUNT = ROW_BACK + 1;

/* La synchro du Pokédex est sur l'écran d'accueil ; la taille de fenêtre
 * n'a pas de sens sur Android (plein écran). */
bool row_visible(int r) {
#if defined(__ANDROID__)
    if (r == ROW_WINDOW) return false;
#endif
    return r != ROW_DEXSYNC;
}
int step_row(int r, int dir) {
    do r = (r + dir + ROW_COUNT) % ROW_COUNT;
    while (!row_visible(r));
    return r;
}
}  // namespace

void OptionsScreen::cloud_action(const cloud::Status& cs) {
    if (cs.state == cloud::State::Idle && !form_) {
        cloud::start_sync();
        return;
    }
    if (cs.state == cloud::State::Syncing || cs.state == cloud::State::Connecting) return;
    /* formulaire WebDAV, prérempli */
    form_ = true;
    form_row_ = 0;
    form_wait_ = false;
    form_cfg_ = cloud::config();
    if (form_cfg_.url.empty()) form_cfg_.url = "https://";
    g_text_entry = true;
    SDL_StartTextInput(); /* clavier à l'écran sur Android */
}

/* Formulaire de connexion WebDAV : adresse, utilisateur, mot de passe. */
void OptionsScreen::draw_webdav(const NavInput& nav, float title_scale) {
    const cloud::Status cs = cloud::status();
    auto close_form = [&]() {
        form_ = false;
        g_text_entry = false;
#if defined(__ANDROID__)
        SDL_StopTextInput();
#endif
    };
    /* connexion réussie : on referme */
    if (form_wait_ && cs.state != cloud::State::Connecting) {
        form_wait_ = false;
        if (cs.last_ok) {
            close_form();
            return;
        }
    }
    const bool waiting = cs.state == cloud::State::Connecting;
    bool do_connect = false;
    if (!waiting) {
        if (nav.up) form_row_ = (form_row_ + 4) % 5;
        if (nav.down) form_row_ = (form_row_ + 1) % 5;
        std::string* field = form_row_ == 0 ? &form_cfg_.url : form_row_ == 1 ? &form_cfg_.user
                           : form_row_ == 2 ? &form_cfg_.password : nullptr;
        if (field) {
            for (char c : nav.text)
                if ((unsigned char)c >= 0x20 && field->size() < 512) *field += c;
            if (nav.erase && !field->empty()) {
                /* efface un caractère UTF-8 entier */
                size_t n = field->size() - 1;
                while (n > 0 && ((unsigned char)(*field)[n] & 0xC0) == 0x80) n--;
                field->resize(n);
            }
        }
        if (nav.accept) {
            if (form_row_ < 2) form_row_++;
            else if (form_row_ == 4) {
                close_form();
                return;
            } else do_connect = true;
        }
        if (nav.back) {
            close_form();
            return;
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wpos = ImGui::GetWindowPos(), wsize = ImGui::GetWindowSize();
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    title_begin(title_scale);
    ImGui::TextUnformatted("Cloud saves (WebDAV)");
    title_end();
    ImGui::TextDisabled("Nextcloud, ownCloud, Synology/QNAP NAS, Koofr, Yandex Disk...  \xC2\xB7  Ctrl+V: paste  \xC2\xB7  "
                        "Up/Down: field  \xC2\xB7  Esc/B: cancel");
    const float x0 = wpos.x + ImGui::GetStyle().WindowPadding.x;
    const float width = wsize.x - 2 * ImGui::GetStyle().WindowPadding.x;
    float y = wpos.y + ImGui::GetCursorPosY() + 24.0f;
    const char* labels[3] = {"WebDAV address", "User name", "Password (an app password is best)"};
    const char* hints[3] = {"e.g. https://cloud.example.com/remote.php/dav/files/me/", "", ""};
    const float fh = ImGui::GetFontSize() + 22.0f;
    const bool blink = fmod(ImGui::GetTime(), 1.0) < 0.55;
    for (int i = 0; i < 3; i++) {
        dl->AddText(ImVec2(x0 + 4.0f, y), dim, labels[i]);
        y += ImGui::GetFontSize() + 8.0f;
        const ImVec2 mn(x0, y), mx(x0 + width, y + fh);
        dl->AddRectFilled(mn, mx, solo::card(form_row_ == i ? 14 : 7), 10.0f);
        if (form_row_ == i) draw_neon(dl, mn, mx, ImVec4(0.55f, 0.62f, 0.78f, 1.0f), 10.0f, breath(ImGui::GetTime()) * 0.8f);
        std::string v = i == 0 ? form_cfg_.url : i == 1 ? form_cfg_.user : std::string(form_cfg_.password.size(), '*');
        if (form_row_ == i && blink && !waiting) v += "_";
        /* champ trop long : on montre la fin */
        while (!v.empty() && ImGui::CalcTextSize(v.c_str()).x > width - 36.0f) v.erase(0, 1);
        dl->AddText(ImVec2(x0 + 16.0f, y + 11.0f), text, v.c_str());
        if (i == 0 && hints[0][0] && form_row_ == 0)
            dl->AddText(ImVec2(x0 + 4.0f, y + fh + 4.0f), dim, hints[0]);
        if (!waiting && ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
            form_row_ = i;
            SDL_StartTextInput();
        }
        y += fh + (i == 0 ? 34.0f : 18.0f);
    }
    /* boutons */
    y += 8.0f;
    const char* bl[2] = {waiting ? "Connecting..." : "Connect", "Cancel"};
    const float bw = (width - 20.0f) * 0.5f;
    for (int i = 0; i < 2; i++) {
        const ImVec2 mn(x0 + i * (bw + 20.0f), y), mx(mn.x + bw, y + fh);
        const bool focus = form_row_ == 3 + i;
        dl->AddRectFilled(mn, mx, solo::card(focus ? 16 : 7), 10.0f);
        if (focus) draw_neon(dl, mn, mx, ImVec4(0.30f, 0.62f, 0.96f, 1.0f), 10.0f, breath(ImGui::GetTime()));
        text_centered(dl, mn.x, bw, mn.y + 11.0f, text, bl[i]);
        if (!waiting && ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
            if (i == 0) do_connect = true;
            else {
                close_form();
                return;
            }
        }
    }
    y += fh + 22.0f;
    if (!cs.message.empty() && (form_wait_ || waiting || !cs.last_ok))
        dl->AddText(ImVec2(x0 + 4.0f, y), cs.last_ok ? solo::kGood : solo::kBad,
                    cs.message.c_str());
    y += 40.0f;
    dl->AddText(ImVec2(x0 + 4.0f, y), dim,
                "Saves go to the GBSoloLegacy folder at this address. The password stays on this device"
#if defined(_WIN32)
                " (encrypted with your Windows account)."
#else
                "."
#endif
    );
    if (do_connect && !waiting) {
        form_wait_ = true;
        cloud::connect(form_cfg_);
    }
}

void OptionsScreen::open() {
    row_ = 0;
    capture_ = -1;
    scroll_ = 0.0;
    picker_ = false;
    saves_changed_ = false;
    notice_.clear();
    presets_ = shader::list_presets();
}

void OptionsScreen::debug_open(const std::string& what) {
    Settings s;
    settings_load(&s);
    if (what == "shaders") open_picker(s);
    if (what == "delete-all") open_delete_all(cloud::status());
    if (what == "dex-sync") open_dex_sync();
    if (what == "webdav") cloud_action(cloud::status());
}

void OptionsScreen::open_picker(const Settings& s) {
    if (presets_.empty()) return;
    picker_ = true;
    pick_ = 0;
    for (int k = 0; k < (int)presets_.size(); k++)
        if (presets_[k] == s.shader) pick_ = k + 1;
    pick_scroll_ = 0.0;
}

void OptionsScreen::open_delete_all(const cloud::Status& cs) {
    confirm_what_ = CONFIRM_DELETE;
    confirm_.open("Delete ALL saves?",
                  cloud_online(cs) ? "Every game save and the Exchange Room will be erased\n"
                                     "on this device AND on your cloud server.\nThis cannot be undone."
                                   : "Every game save and the Exchange Room will be erased\n"
                                     "from this device. This cannot be undone.",
                  "DELETE ALL");
}

void OptionsScreen::open_dex_sync() {
    const DexSyncResult r = dex_sync(false);
    if (r.saves < 2) {
        notice_dex_ = "Needs at least 2 saves";
        return;
    }
    if (r.changed == 0) {
        notice_dex_ = "Already in sync";
        return;
    }
    confirm_what_ = CONFIRM_DEX;
    confirm_.open("Sync all Pok\xC3\xA9" "dex?",
                  std::string("Every Pok\xC3\xA9mon caught or seen in one of your ") + std::to_string(r.saves) +
                      " saves will be\nmarked as caught or seen in all the others (each game up to\n"
                      "its own Pok\xC3\xA9" "dex: 151, 251 or 386). " + std::to_string(r.changed) +
                      " saves will change.\nThis cannot be undone.",
                  "SYNC");
}

void OptionsScreen::cycle_shader(Settings& s, int dir) {
    const int n = (int)presets_.size();
    if (n == 0) return;
    int i = -1; /* -1 = aucun */
    for (int k = 0; k < n; k++)
        if (presets_[k] == s.shader) i = k;
    i += dir;
    if (i < -1) i = n - 1;
    if (i >= n) i = -1;
    s.shader = i < 0 ? std::string() : presets_[i];
}

/* Liste de tous les shaders : haut/bas, gauche/droite = page, Entrée choisit. */
void OptionsScreen::draw_picker(Settings& s, const NavInput& nav, float title_scale) {
    const int n = (int)presets_.size() + 1; /* + « None » */
    if (nav.up) pick_ = (pick_ + n - 1) % n;
    if (nav.down) pick_ = (pick_ + 1) % n;
    if (nav.left) pick_ = pick_ >= 10 ? pick_ - 10 : 0;
    if (nav.right) pick_ = pick_ + 10 < n ? pick_ + 10 : n - 1;
    bool choose = nav.accept;
    if (nav.back) {
        picker_ = false;
        preview_on_ = false;
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wpos = ImGui::GetWindowPos(), wsize = ImGui::GetWindowSize();
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    title_begin(title_scale);
    ImGui::TextUnformatted("Shader");
    title_end();
    ImGui::TextDisabled("%d RetroArch presets  \xC2\xB7  Up/Down: move  \xC2\xB7  Left/Right: page  \xC2\xB7  Enter/A: choose  \xC2\xB7  Esc/B: back",
                        n - 1);
    const float row_h = ImGui::GetTextLineHeight() + 12.0f;
    const float x0 = wpos.x + ImGui::GetStyle().WindowPadding.x;
    const float full = wsize.x - 2 * ImGui::GetStyle().WindowPadding.x;
    const float width = full * 0.42f; /* liste à gauche, aperçu à droite */
    const float top = wpos.y + ImGui::GetCursorPosY() + 10.0f;
    {
        /* aperçu du shader surligné sur une image de jeu */
        if (frame_.empty()) load_preview_frame();
        const float px0 = x0 + width + 40.0f, pw = full - width - 40.0f;
        const float ph_max = wsize.y - (top - wpos.y) - 90.0f;
        float w = pw, h = pw * frame_h_ / (float)(frame_w_ ? frame_w_ : 1);
        if (h > ph_max) {
            h = ph_max;
            w = h * frame_w_ / (float)(frame_h_ ? frame_h_ : 1);
        }
        const float ix = px0 + (pw - w) * 0.5f, iy = top;
        dl->AddRectFilled(ImVec2(ix - 6, iy - 6), ImVec2(ix + w + 6, iy + h + 6), IM_COL32(20, 16, 8, 255), 8.0f);
        if (frame_tex_) dl->AddImage((ImTextureID)frame_tex_, ImVec2(ix, iy), ImVec2(ix + w, iy + h));
        preview_on_ = true;
        preview_preset_ = pick_ == 0 ? std::string() : presets_[pick_ - 1];
        preview_rect_[0] = (int)ix;
        preview_rect_[1] = (int)iy;
        preview_rect_[2] = (int)w;
        preview_rect_[3] = (int)h;
        const std::string cap = shader::display_name(preview_preset_) +
                                (frame_real_ ? "   \xC2\xB7   last game frame" : "   \xC2\xB7   sample image (play a Game Boy game to preview on it)");
        dl->AddText(ImVec2(ix, iy + h + 14.0f), dim, cap.c_str());
        const std::string err = shader::last_error();
        if (!preview_preset_.empty() && !err.empty())
            dl->AddText(ImVec2(ix, iy + h + 14.0f + ImGui::GetTextLineHeight() + 6.0f), solo::kBad, err.c_str());
    }
    const float visible = wsize.y - (top - wpos.y) - 30.0f;
    const double target = (pick_ + 1) * row_h - visible * 0.5;
    const double max_scroll = (n + 1) * row_h - visible;
    const double want = target < 0 ? 0 : (target > max_scroll ? (max_scroll > 0 ? max_scroll : 0) : target);
    pick_scroll_ += (want - pick_scroll_) * 0.3;
    dl->PushClipRect(ImVec2(x0 - 30, top - 2), ImVec2(x0 + width + 30, top + visible + 30), true);
    for (int i = 0; i < n; i++) {
        const float y = top + i * row_h - (float)pick_scroll_;
        if (y < top - row_h * 2 || y > top + visible + row_h) continue;
        const std::string rel = i == 0 ? std::string() : presets_[i - 1];
        const ImVec2 rmin(x0, y), rmax(x0 + width, y + row_h - 4.0f);
        if (y >= top - 4.0f && y + row_h <= top + visible + 30.0f && ImGui::IsMouseHoveringRect(rmin, rmax) &&
            ImGui::IsMouseClicked(0)) {
            pick_ = i;
            choose = true;
        }
        if (i == pick_) {
            dl->AddRectFilled(rmin, rmax, solo::card(10), 8.0f);
            draw_neon(dl, rmin, rmax, ImVec4(0.55f, 0.62f, 0.78f, 1.0f), 8.0f, breath(ImGui::GetTime()) * 0.8f);
        }
        const bool current = rel == s.shader;
        std::string label = shader::display_name(rel);
        if (current) label += "   (current)";
        dl->AddText(ImVec2(x0 + 24.0f, y + 6.0f), current ? solo::kGood : (i == pick_ ? text : dim),
                    label.c_str());
    }
    dl->PopClipRect();
    if (choose) {
        s.shader = pick_ == 0 ? std::string() : presets_[pick_ - 1];
        picker_ = false;
        preview_on_ = false;
    }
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

OptionsScreen::~OptionsScreen() {
    if (frame_tex_) SDL_DestroyTexture(frame_tex_);
}

bool OptionsScreen::shader_preview(std::string* preset, int rect[4], const void** pixels, int* w, int* h) const {
    if (!picker_ || !preview_on_ || frame_.empty()) return false;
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

bool OptionsScreen::draw(Settings& s, const NavInput& nav_in, float title_scale) {
    const cloud::Status cs = cloud::status();
    if (!picker_) preview_on_ = false;
    NavInput nav = nav_in;
    if (picker_) {
        draw_picker(s, nav, title_scale);
        return false;
    }
    if (confirm_.active()) {
        const int r = confirm_.draw(nav);
        if (r == 1 && confirm_what_ == CONFIRM_DEX) {
            const DexSyncResult d = dex_sync(true);
            saves_changed_ = true;
            notice_dex_ = !d.error.empty() ? d.error
                                           : std::to_string(d.changed) + " saves updated (" + std::to_string(d.caught) +
                                                 " caught, " + std::to_string(d.seen) + " seen)";
        } else if (r == 1) {
            const bool online = cloud::signed_in();
            delete_all_saves();
            saves_changed_ = true;
            notice_ = online ? "Deleted (this device + cloud server)" : "Deleted from this device";
        }
        nav = NavInput(); /* la fenêtre garde le clavier ; l'écran est dessiné dessous */
    }
    if (form_) {
        draw_webdav(nav, title_scale);
        return false;
    }
    if (capture_ < 0) {
        if (!row_visible(row_)) row_ = step_row(row_, 1);
        if (nav.up) row_ = step_row(row_, -1);
        if (nav.down) row_ = step_row(row_, 1);
        if (row_ == ROW_VOLUME && (nav.left || nav.right)) {
            s.volume += nav.right ? 10 : -10;
            if (s.volume < 0) s.volume = 0;
            if (s.volume > 100) s.volume = 100;
        }
        if (row_ == ROW_WINDOW && (nav.left || nav.right)) {
            s.window = (s.window + (nav.right ? 1 : WIN_COUNT - 1)) % WIN_COUNT;
        }
        if (row_ == ROW_SHADER && (nav.left || nav.right)) cycle_shader(s, nav.right ? 1 : -1);
        if (row_ == ROW_SHINY && (nav.left || nav.right)) {
            s.shiny = (s.shiny + (nav.right ? 1 : SHINY_COUNT - 1)) % SHINY_COUNT;
        }
        if (row_ == ROW_AUTOSAVE && (nav.left || nav.right || nav.accept)) s.autosave = !s.autosave;
        if (row_ == ROW_CLOUD && nav.right && cs.state == cloud::State::Idle) { /* modifier le serveur */
            form_ = true;
            cloud_action(cloud::Status());
        }
        if (nav.accept) {
            if (row_ == ROW_SHADER) open_picker(s);
            else if (row_ == ROW_DELETE_ALL) open_delete_all(cs);
            else if (row_ == ROW_DEXSYNC) open_dex_sync();
            else if (row_ == ROW_CLOUD) cloud_action(cs);
            else if (row_ == ROW_CLOUD_OUT) cloud::disconnect();
            else if (row_ >= ROW_FIRST_ACTION && row_ < ROW_RESET) capture_ = row_ - ROW_FIRST_ACTION;
            else if (row_ == ROW_RESET) settings_defaults(&s);
            else if (row_ == ROW_BACK) {
                settings_save(s);
                return true;
            }
        }
        if (nav.back) {
            settings_save(s);
            return true;
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wpos = ImGui::GetWindowPos();
    const ImVec2 wsize = ImGui::GetWindowSize();
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImVec4 accent(0.55f, 0.62f, 0.78f, 1.0f);

    title_begin(title_scale);
    ImGui::TextUnformatted("Options");
    title_end();
    ImGui::TextDisabled(capture_ >= 0 ? "Press a key or a controller button... (Esc to cancel)"
                                      : "Up/Down: move  ·  Left/Right: change  ·  Enter/A: rebind  ·  Esc/B: back");

    const float row_h = ImGui::GetTextLineHeight() + 14.0f;
    const float width = wsize.x - 2 * ImGui::GetStyle().WindowPadding.x;
    const float x0 = wpos.x + ImGui::GetStyle().WindowPadding.x;
    const float top = wpos.y + ImGui::GetCursorPosY() + 10.0f;
    const float visible = wsize.y - (top - wpos.y) - 30.0f;
    /* défilement doux pour garder la ligne courante visible */
    const double target = (row_ + 1) * row_h - visible * 0.5;
    const double max_scroll = (ROW_COUNT + 1) * row_h - visible;
    double want = target < 0 ? 0 : (target > max_scroll ? (max_scroll > 0 ? max_scroll : 0) : target);
    scroll_ += (want - scroll_) * 0.25;

    dl->PushClipRect(ImVec2(x0 - 30, top - 30), ImVec2(x0 + width + 30, top + visible + 30), true);
    int tapped = -1; /* écran tactile / souris : ligne touchée */
    float tap_x = 0.0f;
    const float col_label = x0 + 24.0f, col_key = x0 + width * 0.45f, col_pad = x0 + width * 0.72f;
    int pos = 0; /* rang à l'écran (lignes cachées sautées) */
    for (int r = 0; r < ROW_COUNT; r++) {
        if (!row_visible(r)) continue;
        /* une ligne d'en-tête « KEYBOARD / CONTROLLER » avant les touches */
        const float y = top + (pos++ + (r >= ROW_FIRST_ACTION ? 1 : 0)) * row_h - (float)scroll_;
        if (r == ROW_FIRST_ACTION) {
            dl->AddText(ImVec2(col_key, y - row_h * 0.55f), dim, "KEYBOARD");
            dl->AddText(ImVec2(col_pad, y - row_h * 0.55f), dim, "CONTROLLER");
        }
        const ImVec2 rmin(x0, y), rmax(x0 + width, y + row_h - 6.0f);
        if (capture_ < 0 && !confirm_.active() && y >= top - 4.0f && y + row_h <= top + visible + 30.0f && ImGui::IsMouseHoveringRect(rmin, rmax) &&
            ImGui::IsMouseClicked(0)) {
            tapped = r;
            tap_x = ImGui::GetIO().MousePos.x;
        }
        if (r == row_) {
            dl->AddRectFilled(rmin, rmax, solo::card(10), 8.0f);
            draw_neon(dl, rmin, rmax, accent, 8.0f, breath(ImGui::GetTime()) * 0.8f);
        }
        const float ty = y + 7.0f;
        std::string label, v1, v2;
        if (r == ROW_VOLUME) {
            label = "Volume";
            v1 = "<  " + std::to_string(s.volume) + "%  >";
        } else if (r == ROW_WINDOW) {
            label = "Window size";
            v1 = std::string("<  ") + kWindowLabel[s.window] + "  >";
        } else if (r == ROW_SHADER) {
            label = "Shader (RetroArch)";
            if (presets_.empty()) {
                v1 = "No shaders installed";
            } else {
                v1 = "<  " + shader::display_name(s.shader) + "  >";
                v2 = "Enter: browse all " + std::to_string(presets_.size());
            }
        } else if (r == ROW_AUTOSAVE) {
            label = "Auto-save";
            v1 = s.autosave ? "<  On  >" : "<  Off  >";
            v2 = "Saves on every map change (also in the game menu)";
        } else if (r == ROW_SHINY) {
            label = "Shiny rate";
            v1 = std::string("<  ") + kShinyLabel[s.shiny] + "  >";
            v2 = "Wild Pok\xC3\xA9mon, Gen 2 and 3";
        } else if (r == ROW_DEXSYNC) {
            label = "Sync Pok\xC3\xA9" "dex";
            v1 = !notice_dex_.empty() ? notice_dex_ : "Share caught / seen between all saves";
        } else if (r == ROW_DELETE_ALL) {
            label = "Delete all saves";
            v1 = !notice_.empty() ? notice_ : cloud_online(cs) ? "This device + cloud server" : "This device";
        } else if (r == ROW_CLOUD) {
            label = "Cloud saves (WebDAV)";
            switch (cs.state) {
                case cloud::State::NotConfigured: v1 = "Set up a server"; break;
                case cloud::State::Connecting: v1 = "Connecting..."; break;
                case cloud::State::Syncing: v1 = "Syncing..."; break;
                case cloud::State::Conflict: v1 = "Waiting for your choice"; break;
                default: v1 = cs.server + "  \xC2\xB7  Sync now  (Right: edit)"; break;
            }
            if (!cs.message.empty()) v2 = cs.message;
        } else if (r == ROW_CLOUD_OUT) {
            label = "Disconnect cloud server";
            if (cs.state == cloud::State::NotConfigured) v1 = "-";
        } else if (r < ROW_RESET) {
            const int a = r - ROW_FIRST_ACTION;
            label = kActionLabel[a];
            if (capture_ == a) {
                v1 = "...";
                v2 = "...";
            } else {
                v1 = key_label(s.key[a]);
                v2 = pad_label(s.pad[a]);
            }
        } else if (r == ROW_RESET) {
            label = "Reset to defaults";
        } else {
            label = "Back";
        }
        dl->AddText(ImVec2(col_label, ty), r == row_ ? text : IM_COL32(70, 52, 20, 255), label.c_str());
        if (!v1.empty()) dl->AddText(ImVec2(col_key, ty), text, v1.c_str());
        if (!v2.empty()) dl->AddText(ImVec2(col_pad, ty), text, v2.c_str());
    }
    dl->PopClipRect();
    if (tapped >= 0) {
        row_ = tapped;
        if (tapped == ROW_SHADER) {
            open_picker(s);
        } else if (tapped == ROW_DELETE_ALL) {
            open_delete_all(cs);
        } else if (tapped == ROW_DEXSYNC) {
            open_dex_sync();
        } else if (tapped == ROW_AUTOSAVE) {
            s.autosave = !s.autosave;
        } else if (tapped == ROW_VOLUME || tapped == ROW_WINDOW || tapped == ROW_SHINY) {
            /* moitié gauche de la valeur : diminuer, moitié droite : augmenter */
            const bool up = tap_x >= col_key + 70.0f;
            if (tapped == ROW_VOLUME) {
                s.volume += up ? 10 : -10;
                if (s.volume < 0) s.volume = 0;
                if (s.volume > 100) s.volume = 100;
            } else if (tapped == ROW_SHINY) {
                s.shiny = (s.shiny + (up ? 1 : SHINY_COUNT - 1)) % SHINY_COUNT;
            } else {
                s.window = (s.window + (up ? 1 : WIN_COUNT - 1)) % WIN_COUNT;
            }
        } else if (tapped == ROW_CLOUD) {
            cloud_action(cs);
        } else if (tapped == ROW_CLOUD_OUT) {
            cloud::disconnect();
        } else if (tapped == ROW_RESET) {
            settings_defaults(&s);
        } else if (tapped == ROW_BACK) {
            settings_save(s);
            return true;
        } else {
            capture_ = tapped - ROW_FIRST_ACTION;
        }
    }
    return false;
}

}  // namespace solo
