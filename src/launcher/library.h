/* GB Solo Legacy — onglet Library : la cartouche choisie en grand avec l'état
 * de la partie, et l'étagère de tous les jeux installés. */
#pragma once

#include <string>
#include <vector>

#include "look.h"

namespace solo {

struct LibraryGame {
    int game = 0; /* solo::GAME_* */
    bool has_save = false;
    bool has_files = false; /* des fichiers de sauvegarde existent (lisibles ou non) */
    std::string trainer;
    unsigned id = 0;
    std::string saved; /* « Last saved today. » */
    int hours = 0, minutes = 0;
    int badges = 0, badges_total = 8;
    int dex = 0, dex_total = 151;
    int trades = 0;
    std::string ready;     /* Pokémon à récupérer au comptoir d'échange */
    std::string deposited; /* Pokémon laissé au comptoir, sans échange */
};

class Library {
public:
    enum Action { NONE, PLAY, DELETE_SAVE };
    /* Jeux installés, dans l'ordre de l'étagère. */
    void set_games(const std::vector<LibraryGame>& games);
    void select(int game); /* solo::GAME_* */
    int selected() const { return cur_ < (int)games_.size() ? games_[cur_].game : 0; }
    const LibraryGame* current() const { return cur_ < (int)games_.size() ? &games_[cur_] : nullptr; }
    /* syncing : la synchronisation doit finir avant de lancer un jeu ;
     * version : affichée en bas de l'écran (PC). */
    Action draw(bool syncing, const char* version);
    look::Id shelf_id() const; /* le jeu choisi, sur l'étagère */
    look::Id play_id() const;

private:
    void pick(int index);
    std::vector<LibraryGame> games_;
    int cur_ = 0;
    bool leaving_ = false; /* la cartouche descend, puis le jeu se lance */
    double leave_t0_ = 0, last_click_ = -10;
    int last_clicked_ = -1;
};

}  // namespace solo
