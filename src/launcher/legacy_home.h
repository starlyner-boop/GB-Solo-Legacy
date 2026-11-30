/* GB Solo Legacy — écran « Legacy Home » du lanceur : deux panneaux côte à
 * côte (stockage hors jeu ou une sauvegarde, puis l'équipe ou une boîte),
 * pour déplacer des Pokémon un par un ou par boîte entière. */
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "exchange_room.h" /* GameInfo */
#include "solo_home.h"
#include "ui.h"

struct SDL_Renderer;
struct SDL_Texture;

namespace solo {

class LegacyHome {
public:
    ~LegacyHome();
    /* renderer : pour l'atlas des icônes (lues dans la ROM de Rouge Feu, sinon Rubis...) */
    void open(const GameInfo games[GAME_COUNT], SDL_Renderer* renderer);
    /* true quand l'utilisateur quitte l'écran */
    bool draw(const GameInfo games[GAME_COUNT], float title_scale, const NavInput& nav);
    /* des sauvegardes ont été modifiées depuis l'ouverture */
    bool saves_changed() const { return changed_; }

private:
    void cycle_source(int panel, int dir);
    void act(int panel, int slot); /* prendre / poser */
    /* fenêtres : déplacer une boîte, quitter sans enregistrer */
    void open_move_box(int panel);
    bool draw_modal(const GameInfo games[GAME_COUNT], const NavInput& nav); /* true : quitter l'écran */
    bool request_leave();                                                    /* true : quitter tout de suite */
    void save_now();
    int capacity(int panel);
    int columns(int panel);
    /* Icône de l'espèce (index Gen 3) dans l'atlas ; false si indisponible. */
    bool icon(uint16_t species, float uv[4]);
    /* Sprite de face du Pokémon affiché dans la fiche (texture 64 x 64). */
    SDL_Texture* front_sprite(uint16_t species, bool shiny);

    std::unique_ptr<home::Manager> mgr_;
    std::vector<int> sources_; /* SRC_HOME puis les jeux qui ont une sauvegarde */
    int src_[2] = {home::SRC_HOME, home::SRC_HOME};
    int box_[2] = {0, 0};
    int cursor_[2] = {0, 0};
    int panel_ = 0;
    struct Held {
        bool on = false;
        int game = 0, box = 0, slot = 0;
    } held_;
    enum Modal { M_NONE, M_MOVE_BOX, M_LEAVE } modal_ = M_NONE;
    int mb_panel_ = 0, mb_dst_ = 0, mb_box_ = 0, modal_focus_ = 0;
    std::string message_;
    bool message_ok_ = true;
    bool changed_ = false;
    /* icônes : atlas de 24 x 20 cases de 32 x 32, rempli à la demande */
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* atlas_ = nullptr;
    int icon_game_ = -1;
    const uint8_t* icon_rom_ = nullptr;
    size_t icon_rom_size_ = 0;
    std::map<uint16_t, int> icon_cell_; /* espèce -> case (-1 : pas d'icône) */
    int next_cell_ = 0;
    SDL_Texture* sprite_tex_ = nullptr;
    int sprite_key_ = -1; /* espèce * 2 + chromatique */
};

}  // namespace solo
