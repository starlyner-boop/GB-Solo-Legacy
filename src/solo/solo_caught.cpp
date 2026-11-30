/*
 * GB Solo Legacy — icône « déjà capturé » en combat sauvage (Gen 1 et Gen 2).
 *
 * Comme dans les jeux récents : une petite Poké Ball sous le nom du Pokémon
 * sauvage si son espèce est marquée « capturée » dans le Pokédex de la partie
 * (celui que Sync Pokédex complète avec les autres sauvegardes).
 *
 * Crochet « post » sur la routine qui dessine la barre adverse
 * (DrawEnemyHUDAndHPBar en Gen 1, DrawEnemyHUD en Gen 2) : la routine vient
 * de vider puis redessiner la zone ; la case (1, 1), sous le nom et à gauche
 * du niveau, reste vide. On y pose une tuile de la police inutilisée en
 * anglais (hiragana $C0-$DF, vides dans la police des versions USA/Europe),
 * redessinée à chaque fois : le jeu recharge parfois la police, la tuile
 * redevient alors vide jusqu'au prochain dessin de la barre.
 */
#include "solo_gen1.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern "C" {
#include "gbrt_native_patch.h"
}

using namespace solo;

namespace {

constexpr uint8_t WILD_BATTLE = 1;
constexpr uint8_t T_SPACE = 0x7F;
constexpr int HUD_X = 1, HUD_Y = 1, SCREEN_WIDTH = 20;
constexpr uint8_t FIRST_FREE_TILE = 0xC0, LAST_FREE_TILE = 0xDF;

/* 8x8, couleur 3 (noir) sur 0 (blanc) : dessus plein, bouton au centre. */
constexpr uint8_t kBall[8] = {0x3C, 0x7E, 0xE7, 0xDB, 0x99, 0x81, 0x42, 0x3C};

uint8_t* tile_data(GBContext* ctx, uint8_t t) {
    /* tuiles $80-$FF du fond : $8800-$8FFF (banque 0 de la VRAM) */
    return ctx->vram + 0x0800 + (size_t)(t - 0x80) * 16;
}

/* Tuile libre (vide, ou déjà notre Poké Ball), réécrite ; 0 si aucune. */
uint8_t ball_tile(GBContext* ctx) {
    if (!ctx->vram) return 0;
    uint8_t ball[16];
    for (int r = 0; r < 8; r++) ball[2 * r] = ball[2 * r + 1] = kBall[r];
    static const uint8_t blank[16] = {0};
    for (int t = LAST_FREE_TILE; t >= FIRST_FREE_TILE; t--) {
        uint8_t* p = tile_data(ctx, (uint8_t)t);
        if (memcmp(p, ball, 16) == 0) return (uint8_t)t;
        if (memcmp(p, blank, 16) == 0) {
            memcpy(p, ball, 16);
            return (uint8_t)t;
        }
    }
    return 0;
}

bool dex_flag(GBContext* ctx, uint16_t flags, uint8_t dex) {
    if (dex == 0) return false;
    return (gb_read8(ctx, (uint16_t)(flags + (dex - 1) / 8)) >> ((dex - 1) % 8)) & 1;
}

void place(GBContext* ctx, uint16_t tilemap) {
    const uint16_t at = (uint16_t)(tilemap + HUD_Y * SCREEN_WIDTH + HUD_X);
    if (gb_read8(ctx, at) != T_SPACE) return; /* case occupée : on n'y touche pas */
    const uint8_t t = ball_tile(ctx);
    if (t) gb_write8(ctx, at, t);
}

}  // namespace

extern "C" GBNativeStatus solo_enemy_hud(GBNativeCall* call, int game) {
    GBContext* ctx = gb_native_context(call);
    if (game < 0 || game >= GB_GAME_COUNT || !ctx->rom) return GB_NATIVE_STATUS_OK;
    if (game_gen(game) == 1) {
        const Symbols& s = symbols(game);
        if (gb_read8(ctx, s.wIsInBattle) != WILD_BATTLE) return GB_NATIVE_STATUS_OK;
        const uint8_t dex = pokedex_number(game, ctx->rom, ctx->rom_size, gb_read8(ctx, s.wEnemyMonSpecies2));
        if (dex > 151 || !dex_flag(ctx, s.wPokedexOwned, dex)) return GB_NATIVE_STATUS_OK;
        place(ctx, s.wTileMap);
    } else {
        const Symbols2& s = symbols2(game);
        if (gb_read8(ctx, s.wBattleMode) != WILD_BATTLE || gb_read8(ctx, s.wLinkMode) != 0) return GB_NATIVE_STATUS_OK;
        const uint8_t dex = gb_read8(ctx, s.wTempEnemyMonSpecies);
        if (dex > 251 || !dex_flag(ctx, s.wPokedexCaught, dex)) return GB_NATIVE_STATUS_OK;
        place(ctx, s.wTilemap);
    }
    return GB_NATIVE_STATUS_OK;
}
