/*
 * GB Solo Legacy — taux de Pokémon chromatiques réglable (2e génération).
 *
 * Réglage du lanceur (Options > Shiny rate) transmis par GBSOLO_SHINY_RATE :
 * 0 = taux du jeu (1/8192), sinon 1 sauvage sur N devient chromatique.
 *
 * (Ce crochet fait aussi le changement de boîte automatique : solo_boxes2.cpp.)
 *
 * Crochet « post » sur LoadEnemyMon : la routine du jeu a déjà tiré les DV et
 * calculé les stats du Pokémon sauvage. Si le tirage tombe, on remplace ses
 * DV par une combinaison chromatique (Défense, Vitesse, Spécial = 10 ;
 * Attaque parmi 2, 3, 6, 7, 10, 11, 14, 15) et on recalcule ses stats avec
 * la formule du jeu (sauvage : pas d'expérience de stat).
 * Exclus : combats de dresseurs, liens, Pokémon errants (Entei, Raikou,
 * Suicune : DV mémorisés), tutoriel de capture et Zarbi (lettre liée aux DV).
 */
#include "solo_gen1.h"

#include <stdint.h>
#include <stdlib.h>
#include <time.h>

extern "C" {
#include "gbrt_native_patch.h"
}

using namespace solo;

namespace solo {
void autobox2_quiet(GBContext* ctx, int game); /* solo_boxes2.cpp */
}

namespace {

constexpr uint8_t WILD_BATTLE = 1;
constexpr uint8_t BATTLETYPE_TUTORIAL = 3;
constexpr uint8_t BATTLETYPE_ROAMING = 5;
constexpr uint8_t BATTLETYPE_FORCESHINY = 7;
constexpr uint8_t UNOWN = 201;

uint32_t g_rng = 0;

uint32_t next_random() {
    if (!g_rng) g_rng = (uint32_t)time(NULL) * 2654435761u ^ 0x9E3779B9u;
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

int shiny_rate() {
    const char* v = getenv("GBSOLO_SHINY_RATE");
    const int n = v ? atoi(v) : 0;
    return n > 0 ? n : 0;
}

bool is_shiny(uint8_t atkdef, uint8_t spdspc) {
    const uint8_t atk = atkdef >> 4;
    return (atkdef & 0x0F) == 10 && spdspc == 0xAA && (atk & 2);
}

void write16be(GBContext* ctx, uint16_t a, unsigned v) {
    gb_write8(ctx, a, (uint8_t)(v >> 8));
    gb_write8(ctx, (uint16_t)(a + 1), (uint8_t)v);
}

}  // namespace

extern "C" GBNativeStatus solo_enemy_loaded(GBNativeCall* call, int game) {
    if (game_gen(game) != 2) return GB_NATIVE_STATUS_OK;
    /* combat sauvage ou cadeau, équipe et boîte pleines : boîte suivante */
    autobox2_quiet(gb_native_context(call), game);
    const int rate = shiny_rate();
    if (rate <= 0) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    const Symbols2& s = symbols2(game);
    if (gb_read8(ctx, s.wBattleMode) != WILD_BATTLE || gb_read8(ctx, s.wLinkMode) != 0) return GB_NATIVE_STATUS_OK;
    const uint8_t type = gb_read8(ctx, s.wBattleType);
    if (type == BATTLETYPE_ROAMING || type == BATTLETYPE_TUTORIAL || type == BATTLETYPE_FORCESHINY)
        return GB_NATIVE_STATUS_OK;
    if (gb_read8(ctx, s.wEnemyMonSpecies) == UNOWN) return GB_NATIVE_STATUS_OK;
    if (is_shiny(gb_read8(ctx, s.wEnemyMonDVs), gb_read8(ctx, (uint16_t)(s.wEnemyMonDVs + 1)))) return GB_NATIVE_STATUS_OK;
    if (next_random() % (uint32_t)rate != 0) return GB_NATIVE_STATUS_OK;

    static const uint8_t kAtk[8] = {2, 3, 6, 7, 10, 11, 14, 15};
    const uint8_t atk = kAtk[next_random() % 8], def = 10, spd = 10, spc = 10;
    gb_write8(ctx, s.wEnemyMonDVs, (uint8_t)(atk << 4 | def));
    gb_write8(ctx, (uint16_t)(s.wEnemyMonDVs + 1), (uint8_t)(spd << 4 | spc));

    /* stats : ((base + DV) * 2 * niveau) / 100 + 5 ; PV : ... + niveau + 10 */
    const unsigned level = gb_read8(ctx, s.wEnemyMonLevel);
    const uint8_t hp_dv = (uint8_t)((atk & 1) << 3 | (def & 1) << 2 | (spd & 1) << 1 | (spc & 1));
    const uint8_t dv[6] = {hp_dv, atk, def, spd, spc, spc}; /* PV, Att, Déf, Vit, Att.Spé, Déf.Spé */
    unsigned stat[6];
    for (int i = 0; i < 6; i++) {
        const unsigned base = gb_read8(ctx, (uint16_t)(s.wBaseStats + i));
        stat[i] = (base + dv[i]) * 2 * level / 100 + (i == 0 ? level + 10 : 5);
    }
    /* wEnemyMonMaxHP puis Attaque, Défense, Vitesse, Att.Spé, Déf.Spé (2 octets chacun) */
    for (int i = 0; i < 6; i++) write16be(ctx, (uint16_t)(s.wEnemyMonMaxHP + i * 2), stat[i]);
    write16be(ctx, s.wEnemyMonHP, stat[0]);
    return GB_NATIVE_STATUS_OK;
}
