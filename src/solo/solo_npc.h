/* GB Solo Legacy — PNJ d'échange et animation d'échange (patchs natifs). */
#pragma once

#include <stdint.h>

namespace solo {

/* Demande d'animation d'échange pour le prochain jeu lancé : à son
 * démarrage, l'intro est remplacée par l'animation classique du jeu
 * (InternalClockTradeAnim), puis le jeu rend la main au lanceur. */
struct TradeAnimRequest {
    bool active = false;
    bool finished = false;
    uint8_t left_species = 0;   /* Pokémon envoyé par le joueur de gauche */
    uint8_t right_species = 0;  /* Pokémon reçu en retour */
    uint8_t left_trainer[11] = {};
    uint8_t right_trainer[11] = {};
    uint8_t left_ot[11] = {};       /* DO affiché sur la fiche du Pokémon */
    uint8_t right_ot[11] = {};
    uint8_t left_otid[2] = {};
    uint8_t right_otid[2] = {};
    uint8_t left_dvs[2] = {};       /* Gen 2 : couleurs / chromatique */
    uint8_t right_dvs[2] = {};
    /* Évolutions par échange montrées après l'animation (espèces au format du
     * jeu qui joue l'animation ; from = 0 : aucune). */
    struct Evo {
        uint8_t from = 0, to = 0;
        uint8_t nick[11] = {};
    } evo[2];
};

void request_trade_animation(const TradeAnimRequest& req);
bool trade_animation_finished();
void clear_trade_animation();
const TradeAnimRequest& current_trade_animation();
void mark_trade_animation_finished();

}  // namespace solo
