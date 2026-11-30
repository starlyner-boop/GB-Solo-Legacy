/*
 * GB Solo Legacy — conversion des Pokémon entre générations (règles de la
 * Capsule Temporelle de Pokémon Or/Argent/Cristal).
 *
 *  - Gen 1 -> Gen 2 : toujours possible. L'octet de taux de capture devient
 *    l'objet tenu (avec la table de la Capsule Temporelle), bonheur = 70,
 *    statistiques recalculées (Attaque Spé. / Défense Spé.).
 *  - Gen 2 -> Gen 1 : uniquement les Pokémon n°1 à 151, sans attaque de 2e
 *    génération. L'objet tenu devient l'octet de taux de capture.
 */
#pragma once

#include "solo_gen1.h"
#include "solo_store.h"

#include <string>

namespace solo {

struct RomSet {
    const uint8_t* rom[GAME_COUNT] = {};
    size_t size[GAME_COUNT] = {};
};

/* Règles complètes d'un échange : Capsule Temporelle (Gen 2 -> 1), règles
 * Gen 3 (Pokédex du jeu qui reçoit, Machine Réseau de Rouge Feu / Vert
 * Feuille) et conversion Gen 2 <-> Gen 3. Le Pokémon est src.mon. */
bool can_trade(const Record& src, int src_game, const Record& dst, int dst_game, const RomSet& roms, std::string* why);

/* Peut-on envoyer ce Pokémon (au format de src_game) vers dst_game ? */
bool can_send(const Mon& m, int src_game, int dst_game, std::string* why);

/* Convertit m (format de src_game) au format de dst_game. evolve = false :
 * pas d'évolution par échange (Legacy Home : seul l'Exchange Room fait évoluer). */
bool convert_mon(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why,
                 bool evolve = true);

/* Pokémon lu dans une boîte (format court) : recalcule la partie « équipe »
 * (niveau, PV, statistiques) avec les données de la ROM. PV au maximum en
 * Gen 2 et 3 (les boîtes ne les gardent pas), plafonnés en Gen 1. */
bool complete_party_mon(Mon* m, int game, const RomSet& roms);

/* Numéro de Pokédex d'un Pokémon, quelle que soit sa génération. */
uint8_t mon_dex(const Mon& m, int game, const RomSet& roms);

}  // namespace solo
