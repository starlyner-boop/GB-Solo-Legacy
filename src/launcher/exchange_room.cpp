#include "exchange_room.h"

#include "solo_convert.h"
#include "solo_store.h"

#include <string.h>

namespace solo {

static Store g_store;

void ExchangeRoom::reload() {
    store_load(&g_store);
    store_recover(&g_store);
}

void ExchangeRoom::open(const std::string& message) {
    selected_[0] = selected_[1] = -1;
    confirming_ = false;
    message_ = message;
    message_ok_ = true;
    reload();
}

bool ExchangeRoom::commit_trade(int a, int b, const RomSet& roms, std::string* error) {
    reload(); /* relit le fichier : il fait foi */
    Record& ra = g_store.rec[a];
    Record& rb = g_store.rec[b];
    if (ra.state != REC_DEPOSITED || rb.state != REC_DEPOSITED) {
        *error = "Un des deux Pok\xC3\xA9mon n'est plus disponible.";
        return false;
    }
    Mon for_a, for_b; /* chaque Pokémon au format du jeu qui le reçoit */
    std::string why;
    if (!convert_mon(rb.mon, b, a, roms, &for_a, &why) || !convert_mon(ra.mon, a, b, roms, &for_b, &why)) {
        *error = "Ã" "change impossible : " + why + ".";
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
    if (!store_save(next)) {
        *error = "Impossible d'enregistrer l'\xC3\xA9" "change (dossier saves).";
        return false;
    }
    g_store = next;
    return true;
}

static std::string mon_title(const GameInfo& gi, int game, const Mon& m) {
    std::string nick = decode(m.nick, NAME_LENGTH);
    std::string species = species_name(game, gi.rom, gi.rom_size, m.species());
    std::string s = nick;
    if (nick != species) s += " (" + species + ")";
    return s;
}

ExchangeRoomAction ExchangeRoom::draw(const GameInfo games[GAME_COUNT], float title_scale) {
    ExchangeRoomAction action;
    ImGuiIO& io = ImGui::GetIO();

    ImGui::SetWindowFontScale(title_scale);
    ImGui::TextUnformatted("Exchange Room");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextDisabled("D\xC3\xA9pose un Pok\xC3\xA9mon aupr\xC3\xA8s du PNJ \xC2\xAB Cable Club \xC2\xBB d'un Centre Pok\xC3\xA9mon, "
                        "puis choisis ici deux Pok\xC3\xA9mon \xC3\xA0 \xC3\xA9" "changer.");
    ImGui::Spacing();

    RomSet roms;
    for (int g = 0; g < GAME_COUNT; g++) {
        roms.rom[g] = games[g].available ? games[g].rom : nullptr;
        roms.size[g] = games[g].rom_size;
    }

    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float card_w = (avail - spacing * 2) / 3;
    float card_h = (ImGui::GetContentRegionAvail().y - 150.0f - spacing) / 2;
    if (card_h < 170.0f) card_h = 170.0f;
    const ImVec2 origin = ImGui::GetCursorPos();

    for (int g = 0; g < GAME_COUNT; g++) {
        ImGui::SetCursorPos(ImVec2(origin.x + (g % 3) * (card_w + spacing), origin.y + (g / 3) * (card_h + spacing)));
        const GameInfo& gi = games[g];
        const Record& r = g_store.rec[g];
        const bool selectable = gi.available && r.state == REC_DEPOSITED && !confirming_;
        const bool selected = selected_[0] == g || selected_[1] == g;

        ImGui::PushID(g);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 min = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton("slot", ImVec2(card_w, card_h));
        const bool hovered = ImGui::IsItemHovered() && selectable;
        ImVec2 max = ImGui::GetItemRectMax();

        ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_ChildBg];
        if (hovered || selected) bg = ImVec4(0.15f, 0.17f, 0.22f, 1.0f);
        dl->AddRectFilled(min, max, ImGui::GetColorU32(bg), 14.0f);
        dl->AddRectFilled(min, ImVec2(max.x, min.y + 10.0f), ImGui::GetColorU32(gi.accent), 14.0f,
                          ImDrawFlags_RoundCornersTop);
        if (selected) dl->AddRect(min, max, ImGui::GetColorU32(gi.accent), 14.0f, 0, 3.0f);

        float y = min.y + 20.0f;
        auto centered = [&](const std::string& text, ImU32 color, float scale = 1.0f) {
            ImFont* font = ImGui::GetFont();
            const float size = ImGui::GetFontSize() * scale;
            ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, card_w - 24.0f, text.c_str());
            dl->AddText(font, size, ImVec2(min.x + (card_w - ts.x) * 0.5f, y), color, text.c_str(), nullptr,
                        card_w - 24.0f);
            y += ts.y + 8.0f;
        };
        const ImU32 text_col = ImGui::GetColorU32(ImGuiCol_Text);
        const ImU32 dim_col = ImGui::GetColorU32(ImGuiCol_TextDisabled);

        centered(std::string("Version ") + game_display_name(g), ImGui::GetColorU32(gi.accent), 1.1f);
        y += 8.0f;
        if (!gi.available) {
            centered("Version non install\xC3\xA9" "e", dim_col);
        } else if (r.state == REC_DEPOSITED) {
            centered(mon_title(gi, g, r.mon), text_col, 1.25f);
            centered("Niveau " + std::to_string(r.mon.level()), text_col);
            centered("Dresseur : " + decode(r.trainer, NAME_LENGTH), dim_col);
            y = max.y - 40.0f;
            centered(selected ? "S\xC3\xA9lectionn\xC3\xA9" : "Disponible pour un \xC3\xA9" "change",
                     selected ? ImGui::GetColorU32(gi.accent) : IM_COL32(140, 210, 160, 255));
        } else if (r.state == REC_TRADED) {
            centered(mon_title(gi, g, r.recv), text_col, 1.25f);
            centered(std::string("re\xC3\xA7u de la version ") +
                         (r.recv_from >= 0 ? game_display_name(r.recv_from) : "?"),
                     dim_col);
            y = max.y - 64.0f;
            centered("\xC3\x89" "change termin\xC3\xA9 !", IM_COL32(240, 200, 90, 255));
            centered("\xC3\x80 r\xC3\xA9" "cup\xC3\xA9rer au Centre Pok\xC3\xA9mon", dim_col);
        } else {
            y = min.y + card_h * 0.36f;
            centered("Aucun Pok\xC3\xA9mon d\xC3\xA9pos\xC3\xA9", dim_col);
            if (game_gen(g) == 1) {
                centered("PNJ \xC2\xAB Cable Club \xC2\xBB", dim_col);
                centered("d'un Centre Pok\xC3\xA9mon", dim_col);
            } else {
                centered("Centre Troc, 1er \xC3\xA9tage", dim_col);
                centered("d'un Centre Pok\xC3\xA9mon", dim_col);
            }
        }

        if (pressed && selectable) {
            if (selected_[0] == g) {
                selected_[0] = selected_[1];
                selected_[1] = -1;
            } else if (selected_[1] == g) {
                selected_[1] = -1;
            } else if (selected_[0] < 0) {
                selected_[0] = g;
            } else if (selected_[1] < 0) {
                selected_[1] = g;
            } else {
                selected_[1] = g; /* remplace le second choix */
            }
            message_.clear();
        }
        ImGui::PopID();
    }
    ImGui::SetCursorPos(ImVec2(origin.x, origin.y + 2 * (card_h + spacing)));

    const int a = selected_[0], b = selected_[1];
    /* Règle de la Capsule Temporelle : de la 2e vers la 1re génération,
     * seulement les Pokémon n°1-151 sans attaque de 2e génération. */
    std::string block;
    if (a >= 0 && b >= 0) {
        std::string why;
        if (!can_send(g_store.rec[a].mon, a, b, &why))
            block = decode(g_store.rec[a].mon.nick, NAME_LENGTH) + " ne peut pas aller dans " +
                    game_display_name(b) + " : " + why + ".";
        else if (!can_send(g_store.rec[b].mon, b, a, &why))
            block = decode(g_store.rec[b].mon.nick, NAME_LENGTH) + " ne peut pas aller dans " +
                    game_display_name(a) + " : " + why + ".";
    }
    if (!block.empty()) {
        ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.45f, 1.0f), "%s", block.c_str());
    } else if (a >= 0 && b >= 0) {
        const std::string line = mon_title(games[a], a, g_store.rec[a].mon) + "  (" + game_display_name(a) +
                                 ")   \xE2\x86\x94   " + mon_title(games[b], b, g_store.rec[b].mon) + "  (" +
                                 game_display_name(b) + ")";
        ImGui::TextUnformatted(line.c_str());
    } else if (!message_.empty()) {
        ImGui::TextColored(message_ok_ ? ImVec4(0.55f, 0.85f, 0.62f, 1.0f) : ImVec4(0.95f, 0.45f, 0.45f, 1.0f),
                           "%s", message_.c_str());
    } else {
        ImGui::TextDisabled("S\xC3\xA9lectionne deux Pok\xC3\xA9mon d\xC3\xA9pos\xC3\xA9s pour les \xC3\xA9" "changer.");
    }

    ImGui::Spacing();
    if (a >= 0 && b >= 0 && block.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.55f, 0.42f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.65f, 0.50f, 1.0f));
        const char* label = confirming_ ? "Confirmer l'\xC3\xA9" "change" : "Valider l'\xC3\xA9" "change";
        if (ImGui::Button(label, ImVec2(260.0f, 0.0f))) {
            if (!confirming_) {
                confirming_ = true;
            } else {
                std::string error;
                if (commit_trade(a, b, roms, &error)) {
                    action.start_animation = true;
                    action.anim_game = a;
                    /* L'animation se joue dans le jeu de A : les deux Pokémon
                     * doivent être au format de A (le sien, et celui de B converti). */
                    const Mon& ma = g_store.rec[a].mon;  /* envoyé par A */
                    const Mon& mb = g_store.rec[a].recv; /* envoyé par B, format de A */
                    action.anim.left_species = ma.species();
                    action.anim.right_species = mb.species();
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
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("Annuler", ImVec2(140.0f, 0.0f))) {
            selected_[0] = selected_[1] = -1;
            confirming_ = false;
        }
        ImGui::SameLine();
    }
    if (ImGui::Button("Retour", ImVec2(140.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        action.back = true;
    }
    if (confirming_) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.95f, 0.8f, 0.4f, 1.0f), "L'\xC3\xA9" "change est d\xC3\xA9" "finitif.");
    }
    (void)io;
    return action;
}

}  // namespace solo
