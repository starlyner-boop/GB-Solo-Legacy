#include "exchange_room.h"

#include "solo_convert.h"
#include "solo_gen3.h"
#include "solo_store.h"

#include <string.h>

#include <vector>

namespace solo {

static Store g_store;

void ExchangeRoom::reload() {
    store_load(&g_store);
    store_recover(&g_store);
}

void ExchangeRoom::open(const std::string& message) {
    focus_ = 0;
    selected_[0] = selected_[1] = -1;
    confirming_ = false;
    message_ = message;
    message_ok_ = true;
    reload();
}

bool ExchangeRoom::commit_trade(int a, int b, const RomSet& roms, std::string* error, TradeAnimRequest* anim) {
    reload(); /* relit le fichier : il fait foi */
    Record& ra = g_store.rec[a];
    Record& rb = g_store.rec[b];
    if (ra.state != REC_DEPOSITED || rb.state != REC_DEPOSITED) {
        *error = "One of the two Pok\xC3\xA9mon is no longer available.";
        return false;
    }
    Mon for_a, for_b; /* chaque Pokémon au format du jeu qui le reçoit */
    std::string why;
    if (!convert_mon(rb.mon, b, a, roms, &for_a, &why) || !convert_mon(ra.mon, a, b, roms, &for_b, &why)) {
        *error = "Trade not possible: " + why + ".";
        return false;
    }
    Store next = g_store;
    Record& na = next.rec[a];
    Record& nb = next.rec[b];
    na.state = REC_TRADED;
    na.recv = for_a;
    na.recv_from = b;
    memcpy(na.recv_trainer, rb.trainer, NAME_LENGTH);
    nb.state = REC_TRADED;
    nb.recv = for_b;
    nb.recv_from = a;
    memcpy(nb.recv_trainer, ra.trainer, NAME_LENGTH);
    next.trades[a]++;
    next.trades[b]++;
    if (!store_save(next)) {
        *error = "Could not save the trade (saves folder).";
        return false;
    }
    g_store = next;
    /* Évolutions par échange, montrées dans le jeu de A après l'animation :
     * le Pokémon de B arrive tel quel puis évolue ; celui de A (évolué chez B)
     * est ramené au format de A s'il y existe. */
    *anim = TradeAnimRequest();
    if (game_gen(a) != 3 && game_gen(b) != 3) {
        Mon pre_a, pre_b, back;
        std::string w;
        if (convert_mon(rb.mon, b, a, roms, &pre_a, &w, false)) {
            anim->right_species = (uint8_t)pre_a.species();
            if (pre_a.species() != for_a.species()) {
                anim->evo[0].from = (uint8_t)pre_a.species();
                anim->evo[0].to = (uint8_t)for_a.species();
                memcpy(anim->evo[0].nick, pre_a.nick, NAME_LENGTH);
            }
        }
        if (convert_mon(ra.mon, a, b, roms, &pre_b, &w, false) && pre_b.species() != for_b.species() &&
            convert_mon(for_b, b, a, roms, &back, &w, false)) {
            anim->evo[1].from = (uint8_t)ra.mon.species();
            anim->evo[1].to = (uint8_t)back.species();
            memcpy(anim->evo[1].nick, ra.mon.nick, NAME_LENGTH);
        }
    }
    return true;
}

static std::string mon_title(const GameInfo& gi, int game, const Mon& m) {
    if (m.gen == 3) {
        Mon3 n;
        const Gen3Rom* r = gen3_rom(game, gi.rom, gi.rom_size);
        if (!mon3_unpack(m.data, &n)) return "?";
        const std::string nick = decode3(n.head + 8, 10);
        if (!r) return nick;
        const std::string species = n.egg() ? "Egg" : species3_name(gi.rom, gi.rom_size, *r, n.species());
        return nick == species ? nick : nick + " (" + species + ")";
    }
    std::string nick = decode(m.nick, NAME_LENGTH);
    std::string species = species_name(game, gi.rom, gi.rom_size, (uint8_t)m.species());
    std::string s = nick;
    if (nick != species) s += " (" + species + ")";
    return s;
}

ExchangeRoomAction ExchangeRoom::draw(const GameInfo games[GAME_COUNT], float title_scale, const NavInput& nav) {
    ExchangeRoomAction action;
    RomSet roms;
    for (int g = 0; g < GAME_COUNT; g++) {
        roms.rom[g] = games[g].available ? games[g].rom : nullptr;
        roms.size[g] = games[g].rom_size;
    }

    const int a = selected_[0], b = selected_[1];
    /* Règle de la Capsule Temporelle : de la 2e vers la 1re génération,
     * seulement les Pokémon n°1-151 sans attaque de 2e génération. */
    std::string block;
    if (a >= 0 && b >= 0) {
        std::string why;
        if (!can_trade(g_store.rec[a], a, g_store.rec[b], b, roms, &why))
            block = mon_title(games[a], a, g_store.rec[a].mon) + " cannot go to " + game_display_name(b) + ": " + why + ".";
        else if (!can_trade(g_store.rec[b], b, g_store.rec[a], a, roms, &why))
            block = mon_title(games[b], b, g_store.rec[b].mon) + " cannot go to " + game_display_name(a) + ": " + why + ".";
    }
    /* Boutons du bas : [Trade / Confirm] [Cancel] [Back], ou moins. */
    const bool can_trade = a >= 0 && b >= 0 && block.empty();
    std::vector<int> buttons; /* 0 = trade, 1 = cancel, 2 = back */
    if (can_trade) buttons = {0, 1, 2};
    else if (a >= 0) buttons = {1, 2};
    else buttons = {2};
    if (focus_ >= GAME_COUNT + (int)buttons.size()) focus_ = GAME_COUNT + (int)buttons.size() - 1;

    /* navigation : 2 rangées de 3 emplacements, puis la rangée de boutons */
    /* rangées : Gen 1 (3), Gen 2 (3), Gen 3 (5) */
    static const int kRowStart[3] = {0, GAME_GOLD, GAME_RUBY}, kRowLen[3] = {3, 3, 5};
    auto row_of = [](int g) { return g >= GAME_RUBY ? 2 : g >= GAME_GOLD ? 1 : 0; };
    auto slot = [&](int row, int col) { return kRowStart[row] + (col < kRowLen[row] ? col : kRowLen[row] - 1); };
    if (nav.left) {
        if (focus_ < GAME_COUNT) {
            const int r = row_of(focus_), c = focus_ - kRowStart[r];
            focus_ = kRowStart[r] + (c + kRowLen[r] - 1) % kRowLen[r];
        } else if (focus_ > GAME_COUNT) {
            focus_--;
        }
    }
    if (nav.right) {
        if (focus_ < GAME_COUNT) {
            const int r = row_of(focus_), c = focus_ - kRowStart[r];
            focus_ = kRowStart[r] + (c + 1) % kRowLen[r];
        } else if (focus_ + 1 < GAME_COUNT + (int)buttons.size()) {
            focus_++;
        }
    }
    if (nav.down) {
        if (focus_ < GAME_COUNT) {
            const int r = row_of(focus_);
            focus_ = r < 2 ? slot(r + 1, focus_ - kRowStart[r]) : GAME_COUNT;
        }
    }
    if (nav.up) {
        if (focus_ >= GAME_COUNT) focus_ = GAME_RUBY;
        else if (row_of(focus_) > 0) focus_ = slot(row_of(focus_) - 1, focus_ - kRowStart[row_of(focus_)]);
    }
    if (nav.back) {
        if (a >= 0) {
            selected_[0] = selected_[1] = -1;
            confirming_ = false;
        } else {
            action.back = true;
        }
    }
    auto toggle_slot = [&](int g) {
        if (!games[g].available || g_store.rec[g].state != REC_DEPOSITED || confirming_) return;
        if (selected_[0] == g) {
            selected_[0] = selected_[1];
            selected_[1] = -1;
        } else if (selected_[1] == g) {
            selected_[1] = -1;
        } else if (selected_[0] < 0) {
            selected_[0] = g;
        } else {
            selected_[1] = g;
        }
        message_.clear();
        if (selected_[0] >= 0 && selected_[1] >= 0) focus_ = GAME_COUNT; /* aller au bouton Trade */
    };
    auto press_button = [&](int which) {
        if (which == 2) {
            action.back = true;
        } else if (which == 1) {
            selected_[0] = selected_[1] = -1;
            confirming_ = false;
        } else if (!confirming_) {
            confirming_ = true;
        } else {
            std::string error;
            TradeAnimRequest evo;
            if (commit_trade(a, b, roms, &error, &evo) && (game_gen(a) == 3 || game_gen(b) == 3)) {
                /* pas d'animation pour la 3e génération : le Pokémon attend au comptoir */
                message_ = "Trade done! Collect each Pokémon from the desk in its game.";
                message_ok_ = true;
            } else if (error.empty()) {
                action.start_animation = true;
                action.anim_game = a;
                /* L'animation se joue dans le jeu de A : les deux Pokémon
                 * doivent être au format de A (le sien, et celui de B converti). */
                const Mon& ma = g_store.rec[a].mon;
                const Mon& mb = g_store.rec[a].recv;
                action.anim.left_species = ma.species();
                action.anim.right_species = evo.right_species ? evo.right_species : (uint8_t)mb.species();
                action.anim.evo[0] = evo.evo[0];
                action.anim.evo[1] = evo.evo[1];
                memcpy(action.anim.left_trainer, g_store.rec[a].trainer, NAME_LENGTH);
                memcpy(action.anim.right_trainer, g_store.rec[b].trainer, NAME_LENGTH);
                memcpy(action.anim.left_ot, ma.ot, NAME_LENGTH);
                memcpy(action.anim.right_ot, mb.ot, NAME_LENGTH);
                memcpy(action.anim.left_otid, ma.otid(), 2);
                memcpy(action.anim.right_otid, mb.otid(), 2);
                if (ma.gen == 2) memcpy(action.anim.left_dvs, ma.data + MON2_DVS, 2);
                if (mb.gen == 2) memcpy(action.anim.right_dvs, mb.data + MON2_DVS, 2);
            } else {
                message_ = error;
                message_ok_ = false;
            }
            selected_[0] = selected_[1] = -1;
            confirming_ = false;
        }
    };
    if (nav.accept) {
        if (focus_ < GAME_COUNT) toggle_slot(focus_);
        else press_button(buttons[focus_ - GAME_COUNT]);
    }

    /* --- dessin --- */
    const float k = breath(ImGui::GetTime());
    title_begin(title_scale);
    ImGui::TextUnformatted("Exchange Room");
    title_end();
    ImGui::TextDisabled("Leave a Pok\xC3\xA9mon with a trade receptionist, then pick two of them here.");
    ImGui::Spacing();
    ImGui::Spacing();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float spacing = 26.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float spacing_y = 16.0f;
    const float card_w = (avail - spacing * 4) / 5;
    float card_h = (ImGui::GetContentRegionAvail().y - 150.0f - spacing_y * 2) / 3;
    if (card_h < 120.0f) card_h = 120.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImU32 text_col = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 dim_col = ImGui::GetColorU32(ImGuiCol_TextDisabled);

    for (int g = 0; g < GAME_COUNT; g++) {
        const GameInfo& gi = games[g];
        const Record& r = g_store.rec[g];
        const bool selected = selected_[0] == g || selected_[1] == g;
        const int row = g >= GAME_RUBY ? 2 : g >= GAME_GOLD ? 1 : 0;
        const int col = g - (row == 2 ? GAME_RUBY : row == 1 ? GAME_GOLD : 0);
        const ImVec2 min(origin.x + col * (card_w + spacing), origin.y + row * (card_h + spacing_y));
        const ImVec2 max(min.x + card_w, min.y + card_h);
        dl->AddRectFilled(min, max, solo::card(selected ? 16 : 7), 12.0f);
        if (selected) dl->AddRect(min, max, solo::ink(gi.accent), 12.0f, 0, 2.5f);
        if (focus_ == g) draw_neon(dl, min, max, gi.accent, 12.0f, k);
        if (ImGui::IsMouseHoveringRect(min, max) && ImGui::IsMouseClicked(0)) { /* tap / clic */
            focus_ = g;
            toggle_slot(g);
        }

        float y = min.y + 16.0f;
        auto line = [&](const std::string& t, ImU32 col, float scale) {
            text_centered(dl, min.x, card_w, y, col, t.c_str(), scale);
            y += ImGui::GetFontSize() * scale + 8.0f;
        };
        line(game_display_name(g), solo::ink(gi.accent), 1.1f);
        y += 6.0f;
        if (!gi.available) {
            line("Not installed", dim_col, 1.0f);
        } else if (r.state == REC_DEPOSITED) {
            line(mon_title(gi, g, r.mon), text_col, 1.2f);
            line("Lv. " + std::to_string(r.mon.level()) + "  \xC2\xB7  " + (game_gen(g) == 3 ? decode3(r.trainer, 8) : decode(r.trainer, NAME_LENGTH)), dim_col, 1.0f);
            y = max.y - 34.0f;
            line(selected ? "Selected" : "Ready to trade",
                 selected ? solo::ink(gi.accent) : solo::kGood, 1.0f);
        } else if (r.state == REC_TRADED) {
            line(mon_title(gi, g, r.recv), text_col, 1.2f);
            line(std::string("from ") + (r.recv_from >= 0 ? game_display_name(r.recv_from) : "?"), dim_col, 1.0f);
            y = max.y - 34.0f;
            line("Collect it in game", solo::kWarn, 1.0f);
        } else {
            y = min.y + card_h * 0.45f;
            line("Empty", dim_col, 1.0f);
        }
    }

    /* message + boutons */
    float y = origin.y + 3 * (card_h + spacing_y) + 4.0f;
    std::string info;
    ImU32 info_col = dim_col;
    if (!block.empty()) {
        info = block;
        info_col = solo::kBad;
    } else if (a >= 0 && b >= 0) {
        info = mon_title(games[a], a, g_store.rec[a].mon) + "   \xE2\x86\x94   " + mon_title(games[b], b, g_store.rec[b].mon);
        info_col = text_col;
        if (confirming_) info += "      This trade is final.";
    } else if (!message_.empty()) {
        info = message_;
        info_col = message_ok_ ? solo::kGood : solo::kBad;
    } else {
        info = "Select two Pok\xC3\xA9mon to trade.";
    }
    dl->AddText(ImVec2(origin.x, y), info_col, info.c_str());
    y += ImGui::GetTextLineHeight() + 18.0f;

    float x = origin.x;
    for (size_t i = 0; i < buttons.size(); i++) {
        const char* label = buttons[i] == 0 ? (confirming_ ? "Confirm trade" : "Trade") : buttons[i] == 1 ? "Cancel" : "Back";
        const ImVec2 ts = ImGui::CalcTextSize(label);
        const ImVec2 bmin(x, y), bmax(x + ts.x + 48.0f, y + ts.y + 18.0f);
        const ImVec4 col = buttons[i] == 0 ? ImVec4(0.30f, 0.78f, 0.62f, 1.0f) : ImVec4(0.60f, 0.64f, 0.74f, 1.0f);
        dl->AddRectFilled(bmin, bmax, solo::card(10), 10.0f);
        if (focus_ == GAME_COUNT + (int)i) draw_neon(dl, bmin, bmax, col, 10.0f, k);
        if (ImGui::IsMouseHoveringRect(bmin, bmax) && ImGui::IsMouseClicked(0)) {
            focus_ = GAME_COUNT + (int)i;
            press_button(buttons[i]);
        }
        dl->AddText(ImVec2(x + 24.0f, y + 9.0f), text_col, label);
        x = bmax.x + 22.0f;
    }
    return action;
}

}  // namespace solo
