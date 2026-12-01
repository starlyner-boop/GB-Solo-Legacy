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
 * anglais (hiragana $C0-$DF, vides dans la police des versions USA/Europe).
 *
 * Le jeu restaure ensuite l'écran depuis des copies faites avant (menus du
 * combat) et recharge parfois la police : l'icône disparaîtrait. Crochet
 * « post » sur DelayFrame (chaque image) : tant que la barre adverse est à
 * l'écran telle qu'on l'a vue (nom, cadre), on remet la tuile et l'icône.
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
constexpr int HUD_X = 1, HUD_Y = 1, SCREEN_WIDTH = 20, HUD_WIDTH = 12;
constexpr uint8_t FIRST_FREE_TILE = 0xC0, LAST_FREE_TILE = 0xDF;

/* 8x8, couleur 3 (noir) sur 0 (blanc) : dessus plein, bouton au centre. */
constexpr uint8_t kBall[8] = {0x3C, 0x7E, 0xE7, 0xDB, 0x99, 0x81, 0x42, 0x3C};

/* Barre adverse affichée avec l'icône : ligne du nom, cadre (lignes 0, 3 et
 * case (1, 2)) tels qu'après son dessin ; le niveau / statut et les PV
 * changent pendant le combat, on ne les compare pas. */
struct Icon {
    int game = -1;
    bool active = false;
    uint8_t row0[HUD_WIDTH], row3[HUD_WIDTH], frame12 = 0;
} g_icon;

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

uint16_t at(uint16_t tilemap, int x, int y) { return (uint16_t)(tilemap + y * SCREEN_WIDTH + x); }

/* Pose l'icône si la case est vide (ou porte déjà une Poké Ball). */
void place(GBContext* ctx, uint16_t tilemap) {
    const uint8_t cur = gb_read8(ctx, at(tilemap, HUD_X, HUD_Y));
    if (cur != T_SPACE && (cur < FIRST_FREE_TILE || cur > LAST_FREE_TILE)) return; /* case occupée */
    const uint8_t t = ball_tile(ctx);
    if (t && cur != t) gb_write8(ctx, at(tilemap, HUD_X, HUD_Y), t);
}

void remember(GBContext* ctx, int game, uint16_t tilemap) {
    g_icon.game = game;
    g_icon.active = true;
    for (int x = 0; x < HUD_WIDTH; x++) {
        g_icon.row0[x] = gb_read8(ctx, at(tilemap, x, 0));
        g_icon.row3[x] = gb_read8(ctx, at(tilemap, x, 3));
    }
    g_icon.frame12 = gb_read8(ctx, at(tilemap, 1, 2));
}

bool hud_still_shown(GBContext* ctx, uint16_t tilemap) {
    for (int x = 0; x < HUD_WIDTH; x++)
        if (gb_read8(ctx, at(tilemap, x, 0)) != g_icon.row0[x] || gb_read8(ctx, at(tilemap, x, 3)) != g_icon.row3[x])
            return false;
    return gb_read8(ctx, at(tilemap, 1, 2)) == g_icon.frame12;
}

bool wild_battle(GBContext* ctx, int game) {
    if (game_gen(game) == 1) return gb_read8(ctx, symbols(game).wIsInBattle) == WILD_BATTLE;
    const Symbols2& s = symbols2(game);
    return gb_read8(ctx, s.wBattleMode) == WILD_BATTLE && gb_read8(ctx, s.wLinkMode) == 0;
}

uint16_t tilemap_of(int game) { return game_gen(game) == 1 ? symbols(game).wTileMap : symbols2(game).wTilemap; }

bool valid(GBContext* ctx, int game) { return game >= 0 && game < GB_GAME_COUNT && ctx->rom && ctx->vram; }

}  // namespace

extern "C" GBNativeStatus solo_enemy_hud(GBNativeCall* call, int game) {
    GBContext* ctx = gb_native_context(call);
    if (!valid(ctx, game)) return GB_NATIVE_STATUS_OK;
    g_icon.active = false;
    if (!wild_battle(ctx, game)) return GB_NATIVE_STATUS_OK;
    uint8_t dex;
    uint16_t flags;
    if (game_gen(game) == 1) {
        const Symbols& s = symbols(game);
        dex = pokedex_number(game, ctx->rom, ctx->rom_size, gb_read8(ctx, s.wEnemyMonSpecies2));
        flags = s.wPokedexOwned;
        if (dex > 151) return GB_NATIVE_STATUS_OK;
    } else {
        const Symbols2& s = symbols2(game);
        dex = gb_read8(ctx, s.wTempEnemyMonSpecies);
        flags = s.wPokedexCaught;
        if (dex > 251) return GB_NATIVE_STATUS_OK;
    }
    if (!dex_flag(ctx, flags, dex)) return GB_NATIVE_STATUS_OK;
    const uint16_t tilemap = tilemap_of(game);
    place(ctx, tilemap);
    remember(ctx, game, tilemap);
    return GB_NATIVE_STATUS_OK;
}

/* Après DelayFrame : l'icône reste tant que la barre adverse est à l'écran. */
namespace solo {
void gym2_frame(GBContext* ctx, int game); /* solo_gym2.cpp */
}

extern "C" GBNativeStatus solo_frame(GBNativeCall* call, int game) {
    if (game_gen(game) == 2) gym2_frame(gb_native_context(call), game); /* choix de la journaliste */
    if (!g_icon.active || g_icon.game != game) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    if (!valid(ctx, game) || !wild_battle(ctx, game)) {
        g_icon.active = false; /* combat fini */
        return GB_NATIVE_STATUS_OK;
    }
    const uint16_t tilemap = tilemap_of(game);
    if (hud_still_shown(ctx, tilemap)) place(ctx, tilemap);
    return GB_NATIVE_STATUS_OK;
}
