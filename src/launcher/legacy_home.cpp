/* GB Solo Legacy — écran « Legacy Home » (voir legacy_home.h). */
#include "legacy_home.h"

#include "imgui.h"
#include "solo_gen3.h"

#include <SDL.h>

#include <algorithm>
#include <string.h>
#include <utility>

namespace solo {

constexpr int ATLAS_COLS = 24, ATLAS_ROWS = 20, ICON = 32;

LegacyHome::~LegacyHome() {
    if (atlas_) SDL_DestroyTexture(atlas_);
}

bool LegacyHome::icon(uint16_t species, float uv[4]) {
    if (species == 0 || !renderer_ || !icon_rom_) return false;
    auto it = icon_cell_.find(species);
    int cell;
    if (it != icon_cell_.end()) {
        cell = it->second;
    } else {
        cell = -1;
        uint8_t rgba[ICON * ICON * 4];
        if (next_cell_ < ATLAS_COLS * ATLAS_ROWS && gen3_icon(icon_game_, icon_rom_, icon_rom_size_, species, rgba)) {
            if (!atlas_) {
                atlas_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, ATLAS_COLS * ICON,
                                           ATLAS_ROWS * ICON);
                if (atlas_) {
                    std::vector<uint8_t> clear((size_t)ATLAS_COLS * ICON * ATLAS_ROWS * ICON * 4, 0);
                    SDL_UpdateTexture(atlas_, nullptr, clear.data(), ATLAS_COLS * ICON * 4);
                    SDL_SetTextureBlendMode(atlas_, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(atlas_, SDL_ScaleModeNearest); /* pixels nets */
                }
            }
            if (atlas_) {
                cell = next_cell_++;
                const SDL_Rect r = {(cell % ATLAS_COLS) * ICON, (cell / ATLAS_COLS) * ICON, ICON, ICON};
                SDL_UpdateTexture(atlas_, &r, rgba, ICON * 4);
            }
        }
        icon_cell_[species] = cell;
    }
    if (cell < 0) return false;
    uv[0] = (float)((cell % ATLAS_COLS) * ICON) / (ATLAS_COLS * ICON);
    uv[1] = (float)((cell / ATLAS_COLS) * ICON) / (ATLAS_ROWS * ICON);
    uv[2] = uv[0] + 1.0f / ATLAS_COLS;
    uv[3] = uv[1] + 1.0f / ATLAS_ROWS;
    return true;
}

void LegacyHome::open(const GameInfo games[GAME_COUNT], SDL_Renderer* renderer) {
    if (renderer != renderer_ && atlas_) {
        SDL_DestroyTexture(atlas_);
        atlas_ = nullptr;
        icon_cell_.clear();
        next_cell_ = 0;
    }
    renderer_ = renderer;
    /* icônes : Rouge Feu, Vert Feuille, Rubis, Saphir, puis Émeraude */
    icon_game_ = -1;
    icon_rom_ = nullptr;
    for (int g : {GAME_FIRERED, GAME_LEAFGREEN, GAME_RUBY, GAME_SAPPHIRE, GAME_EMERALD}) {
        if (icon_game_ >= 0 || !games[g].available || !games[g].rom) continue;
        if (!gen3_rom(g, games[g].rom, games[g].rom_size)) continue;
        icon_game_ = g;
        icon_rom_ = games[g].rom;
        icon_rom_size_ = games[g].rom_size;
    }
    RomSet roms;
    for (int g = 0; g < GAME_COUNT; g++) {
        roms.rom[g] = games[g].available ? games[g].rom : nullptr;
        roms.size[g] = games[g].rom_size;
    }
    mgr_ = std::make_unique<home::Manager>(roms);
    sources_.assign(1, home::SRC_HOME);
    for (int g = 0; g < GAME_COUNT; g++)
        if (games[g].available && mgr_->game(g).error.empty()) sources_.push_back(g);
    src_[0] = home::SRC_HOME;
    src_[1] = sources_.size() > 1 ? sources_[1] : home::SRC_HOME;
    box_[0] = 0;
    box_[1] = 0;
    cursor_[0] = cursor_[1] = 0;
    panel_ = 0;
    held_ = Held();
    message_.clear();
    changed_ = false;
    const home::Source& h = mgr_->home();
    if (!h.error.empty()) {
        message_ = "Legacy Home storage: " + h.error;
        message_ok_ = false;
    }
}

static home::Source& source_of(home::Manager& m, int g) { return g == home::SRC_HOME ? m.home() : m.game(g); }

/* La police du lanceur n'a pas ♀ / ♂ (Nidoran) : NIDORAN F / NIDORAN M. */
static std::string printable(std::string s) {
    for (const auto& [from, to] : {std::pair<const char*, const char*>{"\xE2\x99\x80", " F"}, {"\xE2\x99\x82", " M"}}) {
        for (size_t p; (p = s.find(from)) != std::string::npos;) s.replace(p, strlen(from), to);
    }
    return s;
}

int LegacyHome::capacity(int panel) {
    const home::Source& s = source_of(*mgr_, src_[panel]);
    if (box_[panel] >= (int)s.boxes.size()) return 0;
    return (int)s.boxes[box_[panel]].slots.size();
}

int LegacyHome::columns(int panel) {
    const int n = capacity(panel);
    return n == 6 ? 3 : n == 20 ? 5 : 6;
}

void LegacyHome::cycle_source(int panel, int dir) {
    int i = 0;
    for (int k = 0; k < (int)sources_.size(); k++)
        if (sources_[k] == src_[panel]) i = k;
    const int n = (int)sources_.size();
    src_[panel] = sources_[(i + dir + n) % n];
    box_[panel] = 0;
    cursor_[panel] = 0;
}

void LegacyHome::act(int panel, int slot) {
    home::Source& s = source_of(*mgr_, src_[panel]);
    if (box_[panel] >= (int)s.boxes.size()) return;
    const home::Box& b = s.boxes[box_[panel]];
    if (!held_.on) {
        if (slot < (int)b.slots.size() && b.slots[slot].used) {
            held_.on = true;
            held_.game = src_[panel];
            held_.box = box_[panel];
            held_.slot = slot;
            message_.clear();
        }
        return;
    }
    if (held_.game == src_[panel] && held_.box == box_[panel] && held_.slot == slot) { /* reposé au même endroit */
        held_ = Held();
        return;
    }
    std::string msg;
    const bool ok = mgr_->move(held_.game, held_.box, held_.slot, src_[panel], box_[panel], slot, &msg);
    message_ = msg;
    message_ok_ = ok;
    if (ok) changed_ = true;
    held_ = Held();
}

bool LegacyHome::draw(const GameInfo games[GAME_COUNT], float title_scale, const NavInput& nav) {
    if (!mgr_) open(games, renderer_);
    home::Manager& m = *mgr_;

    /* --- clavier / manette --- */
    if (nav.back) {
        if (held_.on) held_ = Held();
        else return true;
    }
    auto box_count = [&](int p) { return (int)source_of(m, src_[p]).boxes.size(); };
    if (nav.page_prev || nav.page_next) {
        const int n = box_count(panel_);
        if (n > 0) box_[panel_] = (box_[panel_] + (nav.page_next ? 1 : n - 1)) % n;
    }
    if (nav.swap_source) cycle_source(panel_, 1);
    if (nav.whole_box && !held_.on) {
        int moved = 0;
        std::string msg;
        const bool ok = m.move_box(src_[panel_], box_[panel_], src_[1 - panel_], box_[1 - panel_], &moved, &msg);
        message_ = msg;
        message_ok_ = ok;
        if (moved > 0) changed_ = true;
    }
    for (int p = 0; p < 2; p++) {
        const int cap = capacity(p);
        if (cursor_[p] >= cap) cursor_[p] = cap > 0 ? cap - 1 : 0;
    }
    {
        const int cols = columns(panel_), cap = capacity(panel_);
        int& c = cursor_[panel_];
        if (nav.up && c >= cols) c -= cols;
        if (nav.down && c + cols < cap) c += cols;
        if (nav.left) {
            if (c % cols > 0) c--;
            else if (panel_ == 1) { /* vers le panneau de gauche, même rangée */
                const int row = c / cols;
                panel_ = 0;
                const int cols0 = columns(0), cap0 = capacity(0);
                cursor_[0] = std::min(row * cols0 + cols0 - 1, cap0 > 0 ? cap0 - 1 : 0);
            }
        }
        if (nav.right) {
            if (c % cols < cols - 1 && c + 1 < cap) c++;
            else if (panel_ == 0) {
                const int row = c / cols;
                panel_ = 1;
                const int cols1 = columns(1), cap1 = capacity(1);
                cursor_[1] = std::min(row * cols1, cap1 > 0 ? cap1 - 1 : 0);
            }
        }
        if (nav.accept) act(panel_, cursor_[panel_]);
    }

    /* --- dessin --- */
    const float k = breath(ImGui::GetTime());
    title_begin(title_scale);
    ImGui::TextUnformatted("Legacy Home");
    title_end();
    ImGui::TextDisabled(
        "Arrows: move  \xC2\xB7  A: pick / drop  \xC2\xB7  Q/E (LB/RB): box  \xC2\xB7  C (Y): save  \xC2\xB7  R (X): move whole box  \xC2\xB7  B: back");
    ImGui::Spacing();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 text_col = ImGui::GetColorU32(ImGuiCol_Text), dim_col = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float avail_w = ImGui::GetContentRegionAvail().x, avail_h = ImGui::GetContentRegionAvail().y;
    const float gap = 28.0f, panel_w = (avail_w - gap) / 2;
    const float line_h = ImGui::GetTextLineHeight();
    const float info_h = line_h * 2 + 30.0f;
    const ImVec4 home_accent(0.85f, 0.55f, 0.10f, 1.0f);

    const home::Slot* focused = nullptr;
    for (int p = 0; p < 2; p++) {
        home::Source& s = source_of(m, src_[p]);
        const float x0 = origin.x + p * (panel_w + gap);
        float y = origin.y;
        const ImVec4 accent = src_[p] == home::SRC_HOME ? home_accent : games[src_[p]].accent;
        /* en-têtes : source et boîte, avec flèches cliquables */
        auto header = [&](const std::string& label, int which) {
            const ImVec2 mn(x0, y), mx(x0 + panel_w, y + line_h + 14.0f);
            dl->AddRectFilled(mn, mx, solo::card(p == panel_ ? 14 : 8), 10.0f);
            dl->AddText(ImVec2(x0 + 14.0f, y + 7.0f), solo::ink(accent), "<");
            dl->AddText(ImVec2(mx.x - 24.0f, y + 7.0f), solo::ink(accent), ">");
            text_centered(dl, x0, panel_w, y + 7.0f, which == 0 ? solo::ink(accent) : text_col, label.c_str());
            if (ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
                panel_ = p;
                const bool right = ImGui::GetIO().MousePos.x > x0 + panel_w / 2;
                if (which == 0) cycle_source(p, right ? 1 : -1);
                else {
                    const int n = (int)s.boxes.size();
                    if (n > 0) box_[p] = (box_[p] + (right ? 1 : n - 1)) % n;
                }
            }
            y = mx.y + 8.0f;
        };
        header(src_[p] == home::SRC_HOME ? std::string("LEGACY HOME") : std::string(game_display_name(src_[p])), 0);
        if (!s.error.empty() || s.boxes.empty()) {
            dl->AddText(ImVec2(x0 + 14.0f, y + 10.0f), dim_col, s.error.empty() ? "No save" : s.error.c_str());
            continue;
        }
        if (box_[p] >= (int)s.boxes.size()) box_[p] = 0;
        const home::Box& b = s.boxes[box_[p]];
        int used = 0;
        for (const home::Slot& sl : b.slots) used += sl.used;
        header(b.name + "   (" + std::to_string(used) + "/" + std::to_string(b.slots.size()) + ")", 1);
        /* grille */
        const int cap = (int)b.slots.size(), cols = columns(p), rows = (cap + cols - 1) / cols;
        const float cell_gap = 8.0f;
        const float grid_h = avail_h - (y - origin.y) - info_h - 10.0f;
        const float cw = (panel_w - cell_gap * (cols - 1)) / cols;
        float ch = (grid_h - cell_gap * (rows - 1)) / rows;
        if (ch > cw * 1.05f) ch = cw * 1.05f; /* place pour l'icône et le nom */
        if (ch < line_h * 2 + 12.0f) ch = line_h * 2 + 12.0f;
        for (int i = 0; i < cap; i++) {
            const int r = i / cols, c = i % cols;
            const ImVec2 mn(x0 + c * (cw + cell_gap), y + r * (ch + cell_gap)), mx(mn.x + cw, mn.y + ch);
            const home::Slot& sl = b.slots[i];
            const bool is_held = held_.on && held_.game == src_[p] && held_.box == box_[p] && held_.slot == i;
            dl->AddRectFilled(mn, mx, solo::card(sl.used ? 12 : 4), 8.0f);
            if (is_held) dl->AddRect(mn, mx, solo::ink(accent), 8.0f, 0, 3.0f);
            if (p == panel_ && i == cursor_[p]) {
                draw_neon(dl, mn, mx, accent, 8.0f, k);
                if (sl.used) focused = &sl;
            }
            if (ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
                panel_ = p;
                cursor_[p] = i;
                act(p, i);
            }
            if (sl.used) {
                std::string label = printable(home::mon_label(sl, m.roms()));
                std::string lv;
                const size_t cut = label.find("  Lv");
                if (cut != std::string::npos) {
                    lv = "Lv " + label.substr(cut + 4);
                    label = label.substr(0, cut);
                }
                ImGui::PushClipRect(mn, mx, true);
                /* nom trop long pour la case : texte réduit */
                const float tw = ImGui::CalcTextSize(label.c_str()).x;
                const float fit = tw > cw - 8.0f ? std::max(0.62f, (cw - 8.0f) / tw) : 1.0f;
                float uv[4];
                const float text_h = line_h * 2 + 4.0f;
                float isz = ch - text_h - 6.0f; /* icône au-dessus du nom, multiple de 32 si possible */
                if (isz > cw - 8.0f) isz = cw - 8.0f;
                if (isz >= 64.0f) isz = (float)((int)isz / 32 * 32);
                if (isz >= 16.0f && icon(home::icon_species(sl, m.roms()), uv)) {
                    const float ix = mn.x + (cw - isz) * 0.5f, iy = mn.y + 4.0f;
                    dl->AddImage((ImTextureID)atlas_, ImVec2(ix, iy), ImVec2(ix + isz, iy + isz), ImVec2(uv[0], uv[1]),
                                 ImVec2(uv[2], uv[3]));
                    text_centered(dl, mn.x, cw, iy + isz + 2.0f, is_held ? solo::ink(accent) : text_col, label.c_str(), fit);
                    text_centered(dl, mn.x, cw, iy + isz + line_h + 4.0f, dim_col, lv.c_str());
                } else {
                    text_centered(dl, mn.x, cw, mn.y + ch * 0.5f - line_h, is_held ? solo::ink(accent) : text_col, label.c_str(), fit);
                    text_centered(dl, mn.x, cw, mn.y + ch * 0.5f + 2.0f, dim_col, lv.c_str());
                }
                ImGui::PopClipRect();
            }
        }
    }

    /* --- barre d'informations --- */
    float y = origin.y + avail_h - info_h;
    std::string info;
    ImU32 col = dim_col;
    if (held_.on) {
        const home::Source& s = source_of(m, held_.game);
        if (held_.box < (int)s.boxes.size()) {
            info = "Moving " + printable(home::mon_label(s.boxes[held_.box].slots[held_.slot], m.roms())) + "  \xE2\x86\x92  choose where to put it (B: cancel)";
            col = text_col;
        }
    } else if (focused) {
        info = printable(home::mon_details(*focused, m.roms()));
        col = text_col;
    }
    dl->AddText(ImVec2(origin.x, y), col, info.c_str());
    if (!message_.empty())
        dl->AddText(ImVec2(origin.x, y + line_h + 10.0f), message_ok_ ? solo::kGood : solo::kBad, message_.c_str());
    else
        dl->AddText(ImVec2(origin.x, y + line_h + 10.0f), dim_col,
                    "Moves follow the Exchange Room rules between generations. No trade evolution here.");
    return false;
}

}  // namespace solo
