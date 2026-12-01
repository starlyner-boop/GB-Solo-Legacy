/*
 * GB Solo Legacy — revanche des arènes, 1re génération (solo_gym1.cpp).
 */
#pragma once

#include <stdint.h>

#include "gbrt.h"

namespace solo {

struct Gym1 {
    uint8_t map;            /* numéro de carte */
    uint8_t opp;            /* OPP_<champion> = classe + 200 */
    int leader_event;       /* EVENT_BEAT_<champion> */
    int trainer_first, trainer_count; /* EVENT_BEAT_<arène>_GYM_TRAINER_0.. */
    uint8_t jx, jy;         /* case de la journaliste (libre, près de l'entrée) */
    const char* leader;     /* nom affiché */
};

constexpr int GYM1_COUNT = 8;
constexpr int GYM1_MAX_TIER = 5; /* +25 niveaux */

const Gym1& gym1(int g);
int gym1_here(GBContext* ctx, int game);                 /* arène de la carte courante, -1 sinon */
bool gym1_leader_beaten(GBContext* ctx, int game, int g);
int gym1_best(GBContext* ctx, int game, int g);           /* plus haut palier battu (0-5) */
int gym1_max_tier(GBContext* ctx, int game, int g);       /* plus haut palier choisissable */
int gym1_active_tier(GBContext* ctx, int game, int g);    /* revanche en cours, -1 sinon */
bool gym1_start(GBContext* ctx, int game, int g, int tier); /* vrai : faire réapparaître Giovanni */
void gym1_stop(GBContext* ctx, int game);
uint8_t gym1_giovanni_toggle(int game);

}  // namespace solo
