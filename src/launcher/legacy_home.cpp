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
    if (sprite_tex_) SDL_DestroyTexture(sprite_tex_);
}

SDL_Texture* LegacyHome::front_sprite(uint16_t species, bool shiny) {
    if (!renderer_ || !icon_rom_ || species == 0) return nullptr;
    const int key = species * 2 + (shiny ? 1 : 0);
    if (key == sprite_key_) return sprite_tex_;
    sprite_key_ = key;
    uint8_t rgba[64 * 64 * 4];
    if (!gen3_front_sprite(icon_game_, icon_rom_, icon_rom_size_, species, shiny, rgba)) {
        /* Œuf ou espèce inconnue : pas d'image */
        if (sprite_tex_) SDL_DestroyTexture(sprite_tex_);
        sprite_tex_ = nullptr;
        return nullptr;
    }
    if (!sprite_tex_) {
        sprite_tex_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, 64, 64);
        if (!sprite_tex_) return nullptr;
        SDL_SetTextureBlendMode(sprite_tex_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(sprite_tex_, SDL_ScaleModeNearest);
    }
    SDL_UpdateTexture(sprite_tex_, nullptr, rgba, 64 * 4);
    return sprite_tex_;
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
    const bool input_ok = modal_ == M_NONE;
    NavInput in = input_ok ? nav : NavInput();
    if (in.back) {
        if (held_.on) held_ = Held();
        else if (request_leave()) return true;
    }
    auto box_count = [&](int p) { return (int)source_of(m, src_[p]).boxes.size(); };
    if (in.page_prev || in.page_next) {
        const int n = box_count(panel_);
        if (n > 0) box_[panel_] = (box_[panel_] + (in.page_next ? 1 : n - 1)) % n;
    }
    if (in.swap_source || in.source_next) cycle_source(panel_, 1);
    if (in.source_prev) cycle_source(panel_, -1);
    if (in.whole_box && !held_.on) open_move_box(panel_);
    for (int p = 0; p < 2; p++) {
        const int cap = capacity(p);
        if (cursor_[p] >= cap) cursor_[p] = cap > 0 ? cap - 1 : 0;
    }
    {
        const int cols = columns(panel_), cap = capacity(panel_);
        int& c = cursor_[panel_];
        if (in.up && c >= cols) c -= cols;
        if (in.down && c + cols < cap) c += cols;
        if (in.left) {
            if (c % cols > 0) c--;
            else if (panel_ == 1) { /* vers le panneau de gauche, même rangée */
                const int row = c / cols;
                panel_ = 0;
                const int cols0 = columns(0), cap0 = capacity(0);
                cursor_[0] = std::min(row * cols0 + cols0 - 1, cap0 > 0 ? cap0 - 1 : 0);
            }
        }
        if (in.right) {
            if (c % cols < cols - 1 && c + 1 < cap) c++;
            else if (panel_ == 0) {
                const int row = c / cols;
                panel_ = 1;
                const int cols1 = columns(1), cap1 = capacity(1);
                cursor_[1] = std::min(row * cols1, cap1 > 0 ? cap1 - 1 : 0);
            }
        }
        if (in.accept) act(panel_, cursor_[panel_]);
    }

    /* --- dessin --- */
    const float k = breath(ImGui::GetTime());
    title_begin(title_scale);
    ImGui::TextUnformatted("Legacy Home");
    title_end();
    ImGui::TextDisabled("A: pick / drop  \xC2\xB7  Q/E (LB/RB): box  \xC2\xB7  Z/C (LT/RT): save file  \xC2\xB7  R (X): move a whole box  \xC2\xB7  B: back");
    ImGui::Spacing();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 text_col = ImGui::GetColorU32(ImGuiCol_Text), dim_col = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    /* barre de boutons (tactile) : Back, Save, Move box... */
    bool leave = false;
    {
        const ImVec2 bar = ImGui::GetCursorScreenPos();
        float x = bar.x;
        auto button = [&](const char* label, bool enabled, ImVec4 col) {
            const ImVec2 ts = ImGui::CalcTextSize(label);
            const ImVec2 mn(x, bar.y), mx(x + ts.x + 40.0f, bar.y + ts.y + 16.0f);
            dl->AddRectFilled(mn, mx, solo::card(enabled ? 14 : 5), 10.0f);
            dl->AddRect(mn, mx, solo::ink(col), 10.0f, 0, enabled ? 2.0f : 1.0f);
            dl->AddText(ImVec2(x + 20.0f, bar.y + 8.0f), enabled ? ImGui::GetColorU32(ImGuiCol_Text) : ImGui::GetColorU32(ImGuiCol_TextDisabled), label);
            x = mx.x + 14.0f;
            return input_ok && enabled && ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0);
        };
        if (button("Back", true, ImVec4(0.55f, 0.45f, 0.30f, 1.0f)) && request_leave()) leave = true;
        if (button("Save", m.dirty(), ImVec4(0.10f, 0.55f, 0.25f, 1.0f))) save_now();
        if (button("Move box...", true, ImVec4(0.85f, 0.55f, 0.10f, 1.0f))) open_move_box(panel_);
        if (m.dirty()) dl->AddText(ImVec2(x + 6.0f, bar.y + 8.0f), solo::kWarn, "Unsaved changes");
        ImGui::Dummy(ImVec2(1.0f, ImGui::GetTextLineHeight() + 26.0f));
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float avail_w = ImGui::GetContentRegionAvail().x, avail_h = ImGui::GetContentRegionAvail().y;
    const float gap = 28.0f, panel_w = (avail_w - gap) / 2;
    const float line_h = ImGui::GetTextLineHeight();
    const float info_h = line_h * 7 + 48.0f; /* fiche du Pokémon sélectionné */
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
            if (input_ok && ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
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
            if (input_ok && ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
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

    /* --- fiche du Pokémon (comme l'écran de résumé des jeux) --- */
    const float y0 = origin.y + avail_h - info_h;
    const ImVec2 cmn(origin.x, y0), cmx(origin.x + avail_w, y0 + info_h - 8.0f);
    dl->AddRectFilled(cmn, cmx, solo::card(10), 12.0f);
    const home::Slot* show = focused;
    if (held_.on) {
        const home::Source& s = source_of(m, held_.game);
        if (held_.box < (int)s.boxes.size()) show = &s.boxes[held_.box].slots[held_.slot];
    }
    home::MonInfo mi;
    if (show && home::mon_info(*show, m.roms(), &mi)) {
        const float pad = 14.0f, sz = cmx.y - cmn.y - 2 * pad;
        /* sprite de face */
        dl->AddRectFilled(ImVec2(cmn.x + pad, cmn.y + pad), ImVec2(cmn.x + pad + sz, cmn.y + pad + sz), IM_COL32(255, 255, 255, 120), 10.0f);
        if (SDL_Texture* t = mi.egg ? nullptr : front_sprite(home::icon_species(*show, m.roms()), mi.shiny))
            dl->AddImage((ImTextureID)t, ImVec2(cmn.x + pad + 4, cmn.y + pad + 4), ImVec2(cmn.x + pad + sz - 4, cmn.y + pad + sz - 4));
        float x = cmn.x + pad * 2 + sz, y = cmn.y + pad;
        const float col_w = (cmx.x - x - pad) / 3;
        auto line = [&](float cx, float& cy, ImU32 c, const std::string& t) {
            dl->AddText(ImVec2(cx, cy), c, printable(t).c_str());
            cy += line_h + 6.0f;
        };
        /* colonne 1 : identité */
        {
            float cy = y;
            std::string head = mi.species + "   Lv " + std::to_string(mi.level);
            if (mi.gender == 0) head += "   M";
            if (mi.gender == 1) head += "   F";
            line(x, cy, text_col, head);
            if (mi.shiny) dl->AddText(ImVec2(x + ImGui::CalcTextSize(printable(head).c_str()).x + 16.0f, cy - line_h - 6.0f), solo::kWarn, "SHINY");
            if (mi.nick != mi.species) line(x, cy, dim_col, "\"" + mi.nick + "\"");
            char idbuf[32];
            snprintf(idbuf, sizeof(idbuf), "%05u", mi.id);
            line(x, cy, dim_col, "OT " + mi.ot + "   ID " + idbuf);
            line(x, cy, dim_col, "Gen " + std::to_string(mi.gen) + (show->fmt_game >= 0 ? std::string("  \xC2\xB7  ") + game_display_name(show->fmt_game) : ""));
            if (!mi.ability.empty()) line(x, cy, dim_col, "Ability: " + mi.ability);
            if (!mi.nature.empty()) line(x, cy, dim_col, "Nature: " + mi.nature);
        }
        /* colonne 2 : statistiques */
        if (!mi.egg) {
            float cy = y;
            const float cx = x + col_w;
            auto stat = [&](const char* name, const std::string& v) {
                dl->AddText(ImVec2(cx, cy), dim_col, name);
                dl->AddText(ImVec2(cx + col_w * 0.55f, cy), text_col, v.c_str());
                cy += line_h + 6.0f;
            };
            stat("HP", std::to_string(mi.hp) + " / " + std::to_string(mi.max_hp));
            stat("Attack", std::to_string(mi.atk));
            stat("Defense", std::to_string(mi.def));
            if (mi.one_special) {
                stat("Special", std::to_string(mi.spa));
            } else {
                stat("Sp. Atk", std::to_string(mi.spa));
                stat("Sp. Def", std::to_string(mi.spd));
            }
            stat("Speed", std::to_string(mi.spe));
        }
        /* colonne 3 : expérience */
        if (!mi.egg) {
            float cy = y;
            const float cx = x + col_w * 2;
            dl->AddText(ImVec2(cx, cy), dim_col, "Exp. points");
            dl->AddText(ImVec2(cx + col_w * 0.55f, cy), text_col, std::to_string(mi.exp).c_str());
            cy += line_h + 6.0f;
            if (mi.level < 100) {
                dl->AddText(ImVec2(cx, cy), dim_col, "Next Lv.");
                dl->AddText(ImVec2(cx + col_w * 0.55f, cy), text_col, std::to_string(mi.next).c_str());
            }
        } else {
            dl->AddText(ImVec2(x + col_w, y), dim_col, "An Egg: it will hatch in its game.");
        }
        if (held_.on)
            dl->AddText(ImVec2(x + col_w * 2, cmx.y - pad - line_h), text_col, "Moving: choose where to put it (B: cancel)");
    } else {
        dl->AddText(ImVec2(cmn.x + 18.0f, cmn.y + 16.0f), dim_col,
                    "Moves follow the Exchange Room rules between generations. No trade evolution here.");
    }
    if (!message_.empty())
        dl->AddText(ImVec2(cmx.x - 18.0f - ImGui::CalcTextSize(message_.c_str()).x, cmx.y - line_h - 12.0f),
                    message_ok_ ? solo::kGood : solo::kBad, message_.c_str());
    if (modal_ != M_NONE && draw_modal(games, nav)) leave = true;
    return leave;
}

/* --- Enregistrer / quitter ------------------------------------------------- */
void LegacyHome::save_now() {
    std::string err;
    if (mgr_->save(&err)) {
        message_ = "Saved";
        message_ok_ = true;
        changed_ = true;
    } else {
        message_ = err;
        message_ok_ = false;
    }
}

bool LegacyHome::request_leave() {
    if (!mgr_->dirty()) return true;
    modal_ = M_LEAVE;
    modal_focus_ = 0;
    return false;
}

void LegacyHome::open_move_box(int panel) {
    held_ = Held();
    mb_panel_ = panel;
    mb_dst_ = 0;
    for (int k = 0; k < (int)sources_.size(); k++)
        if (sources_[k] == src_[1 - panel]) mb_dst_ = k;
    mb_box_ = box_[1 - panel];
    modal_ = M_MOVE_BOX;
    modal_focus_ = 0;
}

/* Fenêtre au premier plan ; renvoie true pour quitter l'écran. */
bool LegacyHome::draw_modal(const GameInfo games[GAME_COUNT], const NavInput& nav) {
    home::Manager& m = *mgr_;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 wp = vp->Pos, ws = vp->Size;
    dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(0, 0, 0, 150));
    const float lh = ImGui::GetTextLineHeight();
    const float bw = std::min(ws.x - 40.0f, 640.0f), bh = modal_ == M_MOVE_BOX ? lh * 9 + 80.0f : lh * 5 + 60.0f;
    const ImVec2 mn(wp.x + (ws.x - bw) * 0.5f, wp.y + (ws.y - bh) * 0.5f), mx(mn.x + bw, mn.y + bh);
    dl->AddRectFilled(mn, mx, IM_COL32(255, 247, 226, 255), 16.0f);
    dl->AddRect(mn, mx, IM_COL32(150, 100, 20, 220), 16.0f, 0, 2.0f);
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const float k = breath(ImGui::GetTime());
    const ImVec4 accent(0.85f, 0.55f, 0.10f, 1.0f);
    float y = mn.y + 20.0f;

    /* lignes : sélecteurs puis boutons ; focus clavier / manette */
    struct Row {
        std::string label;
        bool selector;
    };
    std::vector<Row> rows;
    std::vector<std::string> buttons;
    if (modal_ == M_MOVE_BOX) {
        const int dst_game = sources_[mb_dst_];
        home::Source& d = source_of(m, dst_game);
        if (mb_box_ >= (int)d.boxes.size()) mb_box_ = 0;
        rows.push_back({dst_game == home::SRC_HOME ? std::string("LEGACY HOME") : std::string(game_display_name(dst_game)), true});
        rows.push_back({d.boxes.empty() ? std::string("No save") : d.boxes[mb_box_].name, true});
        buttons = {"Move", "Cancel"};
    } else {
        buttons = {"Save", "Don't save", "Cancel"};
    }
    const int nrows = (int)rows.size() + 1; /* + rangée de boutons */
    static int button_focus = 0;
    if (nav.up) modal_focus_ = (modal_focus_ + nrows - 1) % nrows;
    if (nav.down) modal_focus_ = (modal_focus_ + 1) % nrows;
    const bool on_buttons = modal_focus_ >= (int)rows.size();
    auto change = [&](int row, int dir) {
        if (row == 0) {
            const int n = (int)sources_.size();
            mb_dst_ = (mb_dst_ + dir + n) % n;
            mb_box_ = 0;
        } else {
            const int n = (int)source_of(m, sources_[mb_dst_]).boxes.size();
            if (n > 0) mb_box_ = (mb_box_ + dir + n) % n;
        }
    };
    if (!on_buttons && (nav.left || nav.right)) change(modal_focus_, nav.right ? 1 : -1);
    if (on_buttons && nav.left) button_focus = (button_focus + (int)buttons.size() - 1) % (int)buttons.size();
    if (on_buttons && nav.right) button_focus = (button_focus + 1) % (int)buttons.size();
    if (button_focus >= (int)buttons.size()) button_focus = 0;
    int pressed = -1;
    if (nav.accept && on_buttons) pressed = button_focus;
    if (nav.back) pressed = (int)buttons.size() - 1; /* Annuler */

    if (modal_ == M_MOVE_BOX) {
        const home::Source& s = source_of(m, src_[mb_panel_]);
        const std::string from = (src_[mb_panel_] == home::SRC_HOME ? std::string("LEGACY HOME") : std::string(game_display_name(src_[mb_panel_]))) +
                                 "  \xC2\xB7  " + (box_[mb_panel_] < (int)s.boxes.size() ? s.boxes[box_[mb_panel_]].name : "");
        text_centered(dl, mn.x, bw, y, text, "Move the whole box", 1.2f);
        y += lh * 1.2f + 8.0f;
        text_centered(dl, mn.x, bw, y, dim, from.c_str());
        y += lh + 18.0f;
        text_centered(dl, mn.x, bw, y, dim, "to:");
        y += lh + 10.0f;
    } else {
        text_centered(dl, mn.x, bw, y, text, "Save your changes?", 1.2f);
        y += lh * 1.2f + 10.0f;
        text_centered(dl, mn.x, bw, y, dim, "Pok\xC3\xA9mon moved since the last save will be written to your saves.");
        y += lh + 22.0f;
    }
    for (int r = 0; r < (int)rows.size(); r++) {
        const ImVec2 rmn(mn.x + 40.0f, y), rmx(mx.x - 40.0f, y + lh + 16.0f);
        dl->AddRectFilled(rmn, rmx, solo::card(12), 10.0f);
        if (modal_focus_ == r) draw_neon(dl, rmn, rmx, accent, 10.0f, k);
        dl->AddText(ImVec2(rmn.x + 14.0f, y + 8.0f), solo::ink(accent), "<");
        dl->AddText(ImVec2(rmx.x - 24.0f, y + 8.0f), solo::ink(accent), ">");
        text_centered(dl, rmn.x, rmx.x - rmn.x, y + 8.0f, text, rows[r].label.c_str());
        if (ImGui::IsMouseHoveringRect(rmn, rmx) && ImGui::IsMouseClicked(0)) {
            modal_focus_ = r;
            change(r, ImGui::GetIO().MousePos.x > (rmn.x + rmx.x) * 0.5f ? 1 : -1);
        }
        y = rmx.y + 10.0f;
    }
    y += 10.0f;
    float tw = 0;
    for (const std::string& b : buttons) tw += ImGui::CalcTextSize(b.c_str()).x + 48.0f + 16.0f;
    float x = mn.x + (bw - tw + 16.0f) * 0.5f;
    for (int i = 0; i < (int)buttons.size(); i++) {
        const ImVec2 ts = ImGui::CalcTextSize(buttons[i].c_str());
        const ImVec2 bmn(x, y), bmx(x + ts.x + 48.0f, y + ts.y + 18.0f);
        dl->AddRectFilled(bmn, bmx, solo::card(16), 10.0f);
        if (on_buttons && button_focus == i) draw_neon(dl, bmn, bmx, accent, 10.0f, k);
        dl->AddText(ImVec2(x + 24.0f, y + 9.0f), text, buttons[i].c_str());
        if (ImGui::IsMouseHoveringRect(bmn, bmx) && ImGui::IsMouseClicked(0)) pressed = i;
        x = bmx.x + 16.0f;
    }

    if (pressed < 0) return false;
    const std::string choice = buttons[pressed];
    modal_ = M_NONE;
    button_focus = 0;
    if (choice == "Move") {
        int moved = 0;
        std::string msg;
        const bool ok = m.move_box(src_[mb_panel_], box_[mb_panel_], sources_[mb_dst_], mb_box_, &moved, &msg);
        message_ = msg;
        message_ok_ = ok;
        /* l'autre panneau montre la destination */
        src_[1 - mb_panel_] = sources_[mb_dst_];
        box_[1 - mb_panel_] = mb_box_;
        return false;
    }
    if (choice == "Save") {
        save_now();
        return message_ok_;
    }
    if (choice == "Don't save") {
        m.discard();
        return true;
    }
    return false; /* Annuler */
}

}  // namespace solo
