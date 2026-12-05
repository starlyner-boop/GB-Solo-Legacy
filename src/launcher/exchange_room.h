/* GB Solo Legacy — écran « Exchange Room » du lanceur. */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>

#include "imgui.h"
#include "solo_gen1.h"
#include "solo_convert.h"
#include "solo_npc.h"
#include "ui.h"

namespace solo {

struct GameInfo {
    bool available = false;      /* compilé dans l'exécutable */
    const char* name = "";       /* « Pokémon Version Rouge » */
    ImVec4 accent;
    const uint8_t* rom = nullptr;
    size_t rom_size = 0;
};

struct ExchangeRoomAction {
    bool back = false;
    bool start_animation = false;
    int anim_game = -1;          /* jeu qui joue l'animation */
    TradeAnimRequest anim;
};

class ExchangeRoom {
public:
    void open(const std::string& message = std::string());
    /* Dessine l'écran dans la fenêtre ImGui courante. */
    ExchangeRoomAction draw(const GameInfo games[GAME_COUNT], float title_scale, const NavInput& nav);

private:
    void reload();
    bool commit_trade(int a, int b, const RomSet& roms, std::string* error, TradeAnimRequest* anim);

    int focus_ = 0;
    int selected_[2] = {-1, -1};
    bool confirming_ = false;
    std::string message_;
    bool message_ok_ = true;
};

}  // namespace solo
