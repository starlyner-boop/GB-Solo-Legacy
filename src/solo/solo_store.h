/*
 * GB Solo Legacy — stockage des échanges (saves/exchange.dat).
 *
 * Une seule fiche par version de jeu. Le fichier est réécrit de façon
 * atomique (fichier temporaire puis renommage) pour qu'un échange concerne
 * toujours les deux fiches à la fois.
 *
 * Cycle de vie d'une fiche :
 *   PENDING_DEPOSIT  le Pokémon va être retiré de la partie (avant sauvegarde)
 *   DEPOSITED        retiré et sauvegardé : il attend un partenaire
 *   TRADED           l'échange est fait dans l'Exchange Room : « recv » attend
 *   PENDING_CLAIM    « recv » vient d'être donné (avant sauvegarde)
 * Les états PENDING_* sont résolus au chargement en regardant si le Pokémon
 * est présent dans la sauvegarde : jamais de clone, jamais de perte.
 */
#pragma once

#include "solo_gen1.h"

#include <string>

namespace solo {

enum RecordState {
    REC_NONE = 0,
    REC_PENDING_DEPOSIT,
    REC_DEPOSITED,
    REC_TRADED,
    REC_PENDING_CLAIM,
};

struct Record {
    RecordState state = REC_NONE;
    uint8_t trainer[NAME_LENGTH] = {};  /* nom du joueur qui a déposé */
    Mon mon;                            /* Pokémon déposé */
    int recv_from = -1;                 /* jeu d'origine du Pokémon reçu */
    uint8_t recv_trainer[NAME_LENGTH] = {};
    Mon recv;                           /* Pokémon à récupérer */
    /* Gen 3, relevé au dépôt : Pokédex National, Machine Réseau (RF/VF) */
    int natdex = 0;
    int link = 1;
};

struct Store {
    Record rec[GAME_COUNT];
    int trades[GAME_COUNT] = {}; /* échanges effectués par jeu (statistiques) */
};

void set_save_dir(const std::string& dir);
const std::string& save_dir();
std::string sav_path(int game); /* <save_dir>/<id>.sav */

bool store_load(Store* store);
bool store_save(const Store& store);

/* Résout les états PENDING_* à partir des fichiers .sav. Si `live_game` est
 * valide, la SRAM `live_sram` (celle du jeu en cours) est utilisée à la
 * place du fichier pour ce jeu. Renvoie true si la fiche a changé. */
bool store_recover(Store* store, int live_game = -1, const uint8_t* live_sram = nullptr);

}  // namespace solo
