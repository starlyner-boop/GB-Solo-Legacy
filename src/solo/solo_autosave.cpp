/*
 * GB Solo Legacy — sauvegarde automatique à chaque changement de carte
 * (1re et 2e générations ; la 3e est dans gba-recomp, solo_trade.rs).
 *
 * Option (saves/settings.ini, « autosave »), modifiable dans le menu du jeu.
 * La sauvegarde est faite au premier moment où le joueur pourrait lui-même
 * ouvrir le menu START et sauvegarder sur la nouvelle carte (debout, aucun
 * script en cours) : même contenu que la sauvegarde du jeu, écrit d'un coup
 * en natif (pas de texte, pas d'attente). Une Poké Ball s'affiche un instant
 * en bas à gauche.
 *
 * Une sauvegarde d'une autre partie (nouvelle partie commencée par-dessus)
 * n'est jamais écrasée : il faut d'abord sauvegarder soi-même, comme le jeu le
 * demande.
 */
#include "solo_gen1.h"

#include <stdio.h>
#include <stdlib.h>

extern "C" {
#include "gbrt_native_patch.h"
}

namespace solo {

bool save1_allowed(GBContext* ctx, int game);
bool save_game1(GBContext* ctx, int game);
bool save2_allowed(GBContext* ctx, int game);
bool save_game2(GBContext* ctx, int game);

namespace {

int g_enabled = -1;                  /* -1 : lire GBSOLO_AUTOSAVE */
void (*g_persist)(bool) = nullptr;   /* enregistre le choix (lanceur) */
int g_icon = 0;                      /* images restantes de l'icône */
int g_game = -1;
int g_last_map = -1;                 /* carte de la dernière sauvegarde (ou du chargement) */

constexpr int ICON_FRAMES = 75;      /* ~1,2 s, dont 0,5 s de fondu */
constexpr int ICON_FADE = 30;

/* Carte courante ; première vue (partie chargée) : retenue sans sauvegarder.
 * Renvoie vrai si on vient d'en changer. */
bool map_changed(int game, int map) {
    if (g_game != game) {
        g_game = game;
        g_last_map = -1;
    }
    if (g_last_map < 0) {
        g_last_map = map;
        /* tests : GBSOLO_TEST_AUTOSAVE=1 sauvegarde dès la première occasion */
        return getenv("GBSOLO_TEST_AUTOSAVE") != nullptr;
    }
    return map != g_last_map;
}

void done(int game, int map, bool ok) {
    g_last_map = map;
    if (ok) g_icon = ICON_FRAMES;
    fprintf(stderr, "[SOLO] Sauvegarde auto (%s, carte %d) : %s\n", game_id(game), map, ok ? "ok" : "ÉCHEC");
}

}  // namespace

bool autosave_enabled() {
    if (g_enabled < 0) {
        const char* v = getenv("GBSOLO_AUTOSAVE");
        g_enabled = (v && *v == '1') ? 1 : 0;
    }
    return g_enabled == 1;
}

void autosave_init(bool on) { g_enabled = on ? 1 : 0; }

void autosave_set(bool on) {
    g_enabled = on ? 1 : 0;
    /* lu par la 3e génération au lancement d'un jeu */
#if defined(_WIN32)
    _putenv_s("GBSOLO_AUTOSAVE", on ? "1" : "0");
#else
    setenv("GBSOLO_AUTOSAVE", on ? "1" : "0", 1);
#endif
    if (g_persist) g_persist(on);
}

void autosave_set_persist(void (*fn)(bool)) { g_persist = fn; }

/* Avant JoypadOverworld (boucle du monde, joueur arrêté). busy : un dialogue
 * à nous est en préparation. */
void autosave_check1(GBContext* ctx, int game, bool busy) {
    if (!autosave_enabled() || game_gen(game) != 1) return;
    const Symbols& s = symbols(game);
    const int map = gb_read8(ctx, s.wCurMap);
    if (!map_changed(game, map) || busy) return;
    /* le joueur a la main : pas de déplacement simulé, pas de combat ni de
     * téléportation en attente (le jeu les traite avant la touche START) */
    if (gb_read8(ctx, s.wJoyIgnore) != 0 || (gb_read8(ctx, s.wStatusFlags5) & 0x80) || gb_read8(ctx, s.wCurOpponent) ||
        gb_read8(ctx, s.wIsInBattle) || (gb_read8(ctx, s.wStatusFlags3) & 0x08) || (gb_read8(ctx, s.wStatusFlags6) & 0x18))
        return;
    if (!save1_allowed(ctx, game)) {
        g_last_map = map;
        return;
    }
    done(game, map, save_game1(ctx, game));
}

/* Avant CheckMenuOW (le jeu ne l'appelle que quand START peut ouvrir le menu). */
void autosave_check2(GBContext* ctx, int game) {
    if (!autosave_enabled() || game_gen(game) != 2) return;
    const Symbols2& s = symbols2(game);
    const int map = (gb_read8(ctx, s.wMapGroup) << 8) | gb_read8(ctx, s.wMapNumber);
    if (!map_changed(game, map)) return;
    /* menu START sans SAUVER : liaison, Concours de Capture */
    if (gb_read8(ctx, s.wLinkMode) || (gb_read8(ctx, s.wStatusFlags2) & 0x04) || gb_read8(ctx, s.wBattleMode)) return;
    if (!save2_allowed(ctx, game)) {
        g_last_map = map;
        return;
    }
    done(game, map, save_game2(ctx, game));
}

/* --- Icône : Poké Ball en bas à gauche de l'image du jeu ----------------- */

void autosave_show_icon() { g_icon = ICON_FRAMES; }

/* Dessine l'icône dans une image ARGB8888 (stride en pixels). */
void autosave_draw_icon(uint32_t* px, int stride, int w, int h) {
    if (g_icon <= 0 || !px) return;
    const int alpha = g_icon >= ICON_FADE ? 256 : g_icon * 256 / ICON_FADE;
    g_icon--;
    static const char* const kBall[12] = {
        "....KKKK....",
        "..KKRRRRKK..",
        ".KRRHRRRRRK.",
        ".KRHRRRRRRK.",
        "KRRRRKKRRRRK",
        "KKKKKWWKKKKK",
        "KKKKKWWKKKKK",
        "KWWWWKKWWWWK",
        ".KWWWWWWWWK.",
        ".KWWWWWWWSK.",
        "..KKWWWWKK..",
        "....KKKK....",
    };
    const int x0 = 3, y0 = h - 15;
    if (y0 < 0 || x0 + 12 > w) return;
    for (int y = 0; y < 12; y++)
        for (int x = 0; x < 12; x++) {
            uint32_t c;
            switch (kBall[y][x]) {
                case 'K': c = 0x181818; break;
                case 'R': c = 0xE83828; break;
                case 'H': c = 0xFF9888; break; /* reflet */
                case 'W': c = 0xF8F8F8; break;
                case 'S': c = 0xB8B8C0; break; /* ombre */
                default: continue;
            }
            uint32_t& d = px[(y0 + y) * stride + x0 + x];
            const uint32_t r = (((c >> 16) & 0xFF) * alpha + ((d >> 16) & 0xFF) * (256 - alpha)) >> 8;
            const uint32_t g = (((c >> 8) & 0xFF) * alpha + ((d >> 8) & 0xFF) * (256 - alpha)) >> 8;
            const uint32_t b = ((c & 0xFF) * alpha + (d & 0xFF) * (256 - alpha)) >> 8;
            d = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
}

}  // namespace solo

using namespace solo;

/* Crochet (2e génération) : remplace CheckMenuOW, puis appelle l'original. */
extern "C" GBNativeReplaceResult solo_menu_ow(GBNativeCall* call, int game) {
    autosave_check2(gb_native_context(call), game);
    return gb_native_call_original(call);
}
