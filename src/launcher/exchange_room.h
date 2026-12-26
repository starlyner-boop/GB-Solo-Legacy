/* GB Solo Legacy — onglet « Exchange » du lanceur (Exchange Room) : échange
 * entre deux Pokémon laissés à la réceptionniste dans les jeux. */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>

#include "dialog.h"
#include "look.h"
#include "solo_convert.h"
#include "solo_gen1.h"
#include "solo_npc.h"

namespace solo {

struct GameInfo {
    bool available = false;      /* installé */
    const uint8_t* rom = nullptr;
    size_t rom_size = 0;
};

struct ExchangeRoomAction {
    bool traded = false;         /* un échange vient d'être fait */
    bool start_animation = false;
    int anim_game = -1;          /* jeu qui joue l'animation */
    TradeAnimRequest anim;
};

class ExchangeRoom {
public:
    void open();
    /* Dessine l'onglet (look.h). */
    ExchangeRoomAction draw(const GameInfo games[GAME_COUNT]);
    /* Annule le choix en cours ; false s'il n'y en a pas. */
    bool clear_pick();
    /* Des échanges ont été faits depuis l'ouverture (bibliothèque à rafraîchir). */
    bool changed() const { return changed_; }
    look::Id first_id() const;

private:
    void reload();
    bool commit_trade(int a, int b, const RomSet& roms, std::string* error, TradeAnimRequest* anim);
    void trade(int a, int b, const RomSet& roms, ExchangeRoomAction* action);

    int picked_[2] = {-1, -1};
    bool changed_ = false;
    Dialog confirm_;
    look::Scroll scroll_;
};

}  // namespace solo
