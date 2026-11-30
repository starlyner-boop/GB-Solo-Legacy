/*
 * GB Solo Legacy — Legacy Home : les Pokémon de toutes les sauvegardes (équipe
 * et boîtes de PC) et 100 boîtes de stockage hors jeu (saves/home.dat).
 *
 * Chaque sauvegarde est lue entièrement (Gen 1 : 12 boîtes + 7 dans
 * <jeu>.boxes ; Gen 2 : 14 boîtes ; Gen 3 : 14 boîtes de 30), puis réécrite
 * après chaque déplacement, sommes de contrôle comprises. Une copie de chaque
 * fichier est faite avant sa première modification (saves/backup/...).
 *
 * Règles de déplacement : celles de l'Exchange Room entre générations
 * (Capsule Temporelle, Pokédex du jeu qui reçoit), sans évolution par
 * échange ; un Pokémon arrivé dans un jeu y est marqué capturé.
 */
#pragma once

#include "solo_convert.h"
#include "solo_gen1.h"

#include <string>
#include <vector>

namespace solo {
namespace home {

constexpr int HOME_BOXES = 100;
constexpr int HOME_BOX_SIZE = 30;
constexpr int SRC_HOME = -1; /* « jeu » des boîtes de stockage */

struct Slot {
    bool used = false;
    bool egg = false;
    int fmt_game = -1; /* jeu dont le Pokémon a le format (Gen 1, 2 ou 3) */
    Mon mon;           /* format « équipe » complet */
};

struct Box {
    std::string name;
    bool party = false;
    bool compact = false; /* Gen 1 / 2 et équipe : liste sans trous */
    std::vector<Slot> slots;
};

/* Une sauvegarde (ou le stockage hors jeu) chargée en mémoire. */
struct Source {
    int game = SRC_HOME;
    bool loaded = false;
    std::string error;      /* pourquoi elle n'a pas pu être lue */
    std::vector<Box> boxes; /* jeux : [0] = équipe, puis les boîtes */
    std::vector<uint8_t> raw;
    /* Gen 3 : emplacement des sections de l'emplacement de sauvegarde le plus récent */
    size_t sec_off[14] = {};
};

/* Espèce Gen 3 (index interne) pour l'icône d'un Pokémon de n'importe quelle
 * génération ; 412 = Œuf, 0 si inconnue. */
uint16_t icon_species(const Slot& s, const RomSet& roms);

/* Nom affiché d'un Pokémon (« PIKACHU Nv. 25 », surnom entre parenthèses). */
std::string mon_label(const Slot& s, const RomSet& roms);
/* Détails : espèce, niveau, dresseur d'origine, ID. */
std::string mon_details(const Slot& s, const RomSet& roms);

class Manager {
public:
    explicit Manager(const RomSet& roms) : roms_(roms) {}
    /* (Re)lit le stockage et une sauvegarde. */
    Source& home();
    Source& game(int g);
    void reload_all();

    /* Déplace un Pokémon. dst_slot < 0 : premier emplacement libre. Les
     * fichiers sont écrits (destination puis source). */
    bool move(int src_game, int src_box, int src_slot, int dst_game, int dst_box, int dst_slot, std::string* msg);
    /* Déplace toute une boîte (s'arrête au premier refus ; *moved = nombre déplacé). */
    bool move_box(int src_game, int src_box, int dst_game, int dst_box, int* moved, std::string* msg);
    const RomSet& roms() const { return roms_; }

private:
    Source& src(int g) { return g == SRC_HOME ? home() : game(g); }
    bool write(Source& s, std::string* err);
    bool place(Source& dst, int box, int slot, const Slot& m, int* placed, std::string* why);
    RomSet roms_;
    Source home_;
    Source games_[GAME_COUNT];
    std::string backup_dir_;
};

}  // namespace home
}  // namespace solo
