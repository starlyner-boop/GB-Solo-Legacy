#include "settings.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "solo_store.h"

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
        SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y, -1, -1,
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
    while (std::getline(in, l)) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
        const int n = atoi(v.c_str());
        if (k == "volume") s->volume = n < 0 ? 0 : n > 100 ? 100 : n;
        else if (k == "window") s->window = (n >= 0 && n < WIN_COUNT) ? n : WIN_LARGE;
        for (int a = 0; a < ACT_COUNT; a++) {
            const std::string id = kActionId[a];
            if (k == "key." + id) s->key[a] = n;
            else if (k == "pad." + id) s->pad[a].button = n;
            else if (k == "axis." + id) s->pad[a].axis = n;
        }
    }
}

bool settings_save(const Settings& s) {
    std::error_code ec;
    fs::create_directories(save_dir(), ec);
    std::ofstream out(settings_path(), std::ios::trunc);
    if (!out) return false;
    out << "# GB Solo Legacy settings\n";
    out << "volume=" << s.volume << "\n";
    out << "window=" << s.window << "\n";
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
}

/* --- Écran Options ----------------------------------------------------------- */

namespace {
constexpr int ROW_VOLUME = 0;
constexpr int ROW_WINDOW = 1;
constexpr int ROW_FIRST_ACTION = 2;
constexpr int ROW_RESET = ROW_FIRST_ACTION + ACT_COUNT;
constexpr int ROW_BACK = ROW_RESET + 1;
constexpr int ROW_COUNT = ROW_BACK + 1;
}  // namespace

void OptionsScreen::open() {
    row_ = 0;
    capture_ = -1;
    scroll_ = 0.0;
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

bool OptionsScreen::draw(Settings& s, const NavInput& nav, float title_scale) {
    if (capture_ < 0) {
        if (nav.up) row_ = (row_ + ROW_COUNT - 1) % ROW_COUNT;
        if (nav.down) row_ = (row_ + 1) % ROW_COUNT;
        if (row_ == ROW_VOLUME && (nav.left || nav.right)) {
            s.volume += nav.right ? 10 : -10;
            if (s.volume < 0) s.volume = 0;
            if (s.volume > 100) s.volume = 100;
        }
        if (row_ == ROW_WINDOW && (nav.left || nav.right)) {
            s.window = (s.window + (nav.right ? 1 : WIN_COUNT - 1)) % WIN_COUNT;
        }
        if (nav.accept) {
            if (row_ >= ROW_FIRST_ACTION && row_ < ROW_RESET) capture_ = row_ - ROW_FIRST_ACTION;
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

    ImGui::SetWindowFontScale(title_scale);
    ImGui::TextUnformatted("Options");
    ImGui::SetWindowFontScale(1.0f);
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
    const float col_label = x0 + 24.0f, col_key = x0 + width * 0.45f, col_pad = x0 + width * 0.72f;
    for (int r = 0; r < ROW_COUNT; r++) {
        /* une ligne d'en-tête « KEYBOARD / CONTROLLER » avant les touches */
        const float y = top + (r + (r >= ROW_FIRST_ACTION ? 1 : 0)) * row_h - (float)scroll_;
        if (r == ROW_FIRST_ACTION) {
            dl->AddText(ImVec2(col_key, y - row_h * 0.55f), dim, "KEYBOARD");
            dl->AddText(ImVec2(col_pad, y - row_h * 0.55f), dim, "CONTROLLER");
        }
        const ImVec2 rmin(x0, y), rmax(x0 + width, y + row_h - 6.0f);
        if (r == row_) {
            dl->AddRectFilled(rmin, rmax, IM_COL32(255, 255, 255, 10), 8.0f);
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
        dl->AddText(ImVec2(col_label, ty), r == row_ ? text : IM_COL32(200, 204, 214, 255), label.c_str());
        if (!v1.empty()) dl->AddText(ImVec2(col_key, ty), text, v1.c_str());
        if (!v2.empty()) dl->AddText(ImVec2(col_pad, ty), text, v2.c_str());
    }
    dl->PopClipRect();
    return false;
}

}  // namespace solo
