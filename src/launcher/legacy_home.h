/* GB Solo Legacy — onglet « Boxes » du lanceur (Legacy Home) : deux panneaux
 * côte à côte (stockage hors jeu ou une sauvegarde, puis l'équipe ou une
 * boîte), pour déplacer des Pokémon un par un ou par boîte entière. */
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "dialog.h"
#include "exchange_room.h" /* GameInfo */
#include "look.h"
#include "solo_home.h"

namespace solo {

class LegacyHome {
public:
    /* Relit toutes les sauvegardes. */
    /* `game` : la sauvegarde montrée à gauche, si elle existe. */
    void open(const GameInfo games[GAME_COUNT], int game = -1);
    void close() { mgr_.reset(); }
    bool loaded() const { return mgr_ != nullptr; }
    /* Dessine l'onglet (look.h) ; true quand le joueur a choisi de le quitter
     * dans la fenêtre ouverte par request_leave(). */
    bool draw();
    /* true : rien à enregistrer, on peut quitter. Sinon la question s'ouvre. */
    bool request_leave();
    bool asking() const { return leave_.active(); }
    /* Des Pokémon ont été déplacés sans être enregistrés. */
    bool dirty() const { return mgr_ && mgr_->dirty(); }
    look::Id first_id() const;
    /* Repose le Pokémon pris ; false si aucun ne l'est. */
    bool drop();
    /* Des sauvegardes ont été modifiées depuis l'ouverture. */
    bool saves_changed() const { return changed_; }

private:
    struct Undo {
        int game[2];
        home::Source src[2];
        int count;
    };
    void panel(int p, const look::Rect& r);
    void info(const look::Rect& r, const home::Slot& s);
    void cycle_source(int panel, int dir);
    void cycle_box(int panel, int dir);
    void act(int panel, int slot); /* prendre / poser */
    void remember(int game_a, int game_b);
    void undo();
    void save_now();
    bool move_box_window(); /* true : fermée */
    const home::Slot* held_slot();

    std::unique_ptr<home::Manager> mgr_;
    std::vector<int> sources_; /* SRC_HOME puis les jeux qui ont une sauvegarde */
    int src_[2] = {home::SRC_HOME, home::SRC_HOME};
    int box_[2] = {0, 0};
    int panel_ = 0;         /* dernier panneau utilisé */
    bool in_panel_ = false; /* le focus est dans un panneau */
    struct Held {
        bool on = false;
        int game = 0, box = 0, slot = 0;
    } held_;
    home::Slot shown_; /* Pokémon de la fiche */
    std::vector<Undo> undo_;
    bool details_ = false;
    bool moving_box_ = false;
    int mb_panel_ = 0, mb_dst_ = 0, mb_box_ = 0;
    Dialog leave_;
    bool changed_ = false;
};

}  // namespace solo
