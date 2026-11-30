/*
 * GB Solo Legacy — boîte pleine au lancer d'une Poké Ball (Gen 1 et Gen 2).
 *
 * Équipe pleine et boîte courante pleine : le jeu refuse la Ball (« The
 * #MON BOX is full! »). Si une autre boîte a de la place, on demande
 * d'abord, dans le combat : « BOX 1 is full! Switch to BOX 2? » OUI / NON.
 * OUI : la boîte change (sans sauvegarde : solo_boxes1.cpp / solo_boxes2.cpp)
 * puis la Ball part normalement. NON : le jeu refuse la Ball comme d'origine.
 *
 * La routine de la Ball (ItemUseBall en Gen 1, PokeBallEffect en Gen 2) est
 * atteinte par une table de sauts depuis un farcall :
 *   Gen 1 : UseItem (farjp UseItem_) -> jp hl ; pile : Bankswitch.Return,
 *           banque, retour vers l'appelant de UseItem ;
 *   Gen 2 : DoItemEffect (farcall _DoItemEffect) -> rst JumpTable ; pile :
 *           retour dans _DoItemEffect, FarCall_hl, banque, retour dans
 *           DoItemEffect.
 * Au premier passage, on rend la main tout de suite et on remplace le retour
 * vers l'appelant par une routine écrite en WRAM (zone de l'équipe adverse,
 * inutilisée en combat sauvage) : question, OUI / NON, puis elle relance la
 * routine de la Ball par le même chemin, avec le même retour (empilé avant le
 * saut : rien ne revient dans la WRAM). Au second passage, on applique la
 * réponse et on laisse faire le jeu.
 */
#include "solo_asm.h"
#include "solo_gen1.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

extern "C" {
#include "gbrt_native_patch.h"
}

namespace solo {
int autobox1_target(GBContext* ctx, int game);                  /* solo_boxes1.cpp */
bool autobox1_switch(GBContext* ctx, int game, int* from, int* to);
int autobox2_target(GBContext* ctx, int game, int* from);       /* solo_boxes2.cpp */
bool autobox2_switch(GBContext* ctx, int game, int* from, int* to);
int autobox2_box_name(GBContext* ctx, int game, int i, uint8_t out[NAME_LENGTH]);
}  // namespace solo

using namespace solo;

namespace {

constexpr uint8_t WILD_BATTLE = 1;
constexpr uint8_t BATTLETYPE_OLD_MAN = 1;                          /* Gen 1 */
constexpr uint8_t BATTLETYPE_TUTORIAL = 3, BATTLETYPE_CONTEST = 6; /* Gen 2 */
constexpr uint8_t TWO_OPTION_MENU = 0x14;                          /* Gen 1 */
constexpr uint8_t OP_PUSH_HL = 0xE5;
constexpr int SCREEN_WIDTH = 20;
constexpr uint16_t RESULT = 0x50, TEXT = 0x60; /* décalages dans la zone de travail */

enum Phase { PH_IDLE, PH_ASKED };
struct Ball {
    int game = -1;
    Phase phase = PH_IDLE;
    uint16_t caller_ret = 0; /* retour vers l'appelant (même aux deux passages) */
} g_ball;

void put(GBContext* ctx, uint16_t a, const std::vector<uint8_t>& v) {
    for (size_t i = 0; i < v.size(); i++) gb_write8(ctx, (uint16_t)(a + i), v[i]);
}

bool near(uint16_t addr, uint16_t routine, uint16_t span) { return addr >= routine && addr < routine + span; }

/* Second passage : la routine en WRAM a posé la question. */
bool second_pass(int game, uint16_t caller_ret) {
    if (g_ball.phase != PH_ASKED || g_ball.game != game || g_ball.caller_ret != caller_ret) return false;
    g_ball.phase = PH_IDLE;
    return true;
}

/* Premier passage traité : retour immédiat, l'appelant reviendra dans la routine. */
GBNativeReplaceResult ask(GBContext* ctx, int game, uint16_t entry_sp, int caller_slot, uint16_t routine) {
    g_ball.game = game;
    g_ball.phase = PH_ASKED;
    g_ball.caller_ret = gb_read16(ctx, (uint16_t)(entry_sp + caller_slot));
    gb_ret(ctx);
    gb_write16(ctx, (uint16_t)(entry_sp + caller_slot), routine);
    gb_tick(ctx, 24);
    return GB_NATIVE_REPLACE_HANDLED;
}

/* --- Gen 1 : ItemUseBall ------------------------------------------------- */
GBNativeReplaceResult ball1(GBNativeCall* call, GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    const uint16_t sp = ctx->sp;
    const uint16_t caller_ret = gb_read16(ctx, (uint16_t)(sp + 4));
    const uint16_t base = (uint16_t)(s.wEnemyMons + PARTYMON_LENGTH);
    if (second_pass(game, caller_ret)) {
        int from, to;
        if (gb_read8(ctx, (uint16_t)(base + RESULT)) == 0) autobox1_switch(ctx, game, &from, &to); /* 0 = OUI */
        return gb_native_call_original(call);
    }
    g_ball.phase = PH_IDLE;
    if (gb_read8(ctx, s.wIsInBattle) != WILD_BATTLE || gb_read8(ctx, s.wBattleType) == BATTLETYPE_OLD_MAN)
        return gb_native_call_original(call);
    if (!near(gb_read16(ctx, sp), s.Bankswitch, 0x20)) return gb_native_call_original(call); /* autre chemin */
    const int to = autobox1_target(ctx, game);
    if (to < 0) return gb_native_call_original(call);
    const int from = gb_read8(ctx, s.wCurrentBoxNum) & 0x7F;

    put(ctx, (uint16_t)(base + TEXT),
        TextBuilder()
            .text("BOX " + std::to_string(from + 1) + " is full!")
            .line("Switch to BOX " + std::to_string(to + 1) + "?")
            .done());
    Asm a;
    a.ld_hl((uint16_t)(base + TEXT));
    a.call(s.PrintText);
    /* OUI / NON comme YesNoChoice, sans sa sauvegarde de l'écran : ItemUseBall
     * recharge ensuite l'écran du combat gardé dans le même tampon */
    a.xor_a();
    a.st_a(s.wTwoOptionMenuID); /* YES_NO_MENU */
    a.ld_hl((uint16_t)(s.wTileMap + 7 * SCREEN_WIDTH + 14));
    a.ld_b(8);
    a.ld_c(15);
    a.ld_a(TWO_OPTION_MENU);
    a.st_a(s.wTextBoxID);
    a.call(s.DisplayTextBoxID);
    a.ld_a_mem(s.wCurrentMenuItem); /* 0 = OUI (B choisit NON) */
    a.st_a((uint16_t)(base + RESULT));
    a.ld_hl(caller_ret);
    a.b.push_back(OP_PUSH_HL);
    a.ld_hl(s.ItemUseBall.addr); /* farjp ItemUseBall */
    a.ld_b(s.ItemUseBall.bank);
    a.jp(s.Bankswitch);
    put(ctx, base, a.b);
    fprintf(stderr, "[SOLO] Boîtes : BOÎTE %d pleine, question (BOÎTE %d ?)\n", from + 1, to + 1);
    return ask(ctx, game, sp, 4, base);
}

/* --- Gen 2 : PokeBallEffect ---------------------------------------------- */
GBNativeReplaceResult ball2(GBNativeCall* call, GBContext* ctx, int game) {
    const Symbols2& s = symbols2(game);
    const uint16_t sp = ctx->sp;
    const uint16_t caller_ret = gb_read16(ctx, (uint16_t)(sp + 6));
    const uint16_t base = s.wOTPartyMons;
    if (second_pass(game, caller_ret)) {
        int from, to;
        if (gb_read8(ctx, (uint16_t)(base + RESULT)) == 0) autobox2_switch(ctx, game, &from, &to); /* 0 = OUI */
        return gb_native_call_original(call);
    }
    g_ball.phase = PH_IDLE;
    const uint8_t type = gb_read8(ctx, s.wBattleType);
    if (gb_read8(ctx, s.wBattleMode) != WILD_BATTLE || gb_read8(ctx, s.wLinkMode) != 0 || type == BATTLETYPE_TUTORIAL ||
        type == BATTLETYPE_CONTEST)
        return gb_native_call_original(call);
    if (!near(gb_read16(ctx, (uint16_t)(sp + 2)), s.FarCall_hl, 0x20) || !near(caller_ret, s.DoItemEffect, 0x10))
        return gb_native_call_original(call); /* autre chemin */
    int from = 0;
    const int to = autobox2_target(ctx, game, &from);
    if (to < 0) return gb_native_call_original(call);

    uint8_t name_from[NAME_LENGTH], name_to[NAME_LENGTH];
    autobox2_box_name(ctx, game, from, name_from);
    const int len_to = autobox2_box_name(ctx, game, to, name_to);
    put(ctx, (uint16_t)(base + TEXT),
        TextBuilder()
            .name(name_from)
            .text(" is full!")
            .line(len_to <= 7 ? "Switch to " : "Go to ") /* 18 caractères par ligne */
            .name(name_to)
            .text("?")
            .done());
    Asm a;
    a.ld_hl((uint16_t)(base + TEXT));
    a.call(s.PrintText);
    a.call(s.YesNoBox); /* retenue = NON */
    a.sbc_a();          /* 0 = OUI, $FF = NON */
    a.st_a((uint16_t)(base + RESULT));
    a.ld_hl(caller_ret);
    a.b.push_back(OP_PUSH_HL);
    a.jp(s.DoItemEffect);
    put(ctx, base, a.b);
    fprintf(stderr, "[SOLO] Boîtes : BOÎTE %d pleine, question (BOÎTE %d ?)\n", from + 1, to + 1);
    return ask(ctx, game, sp, 6, base);
}

}  // namespace

extern "C" GBNativeReplaceResult solo_ball(GBNativeCall* call, int game) {
    GBContext* ctx = gb_native_context(call);
    if (game < 0 || game >= GB_GAME_COUNT || !ctx->eram || ctx->eram_size < SRAM_SIZE)
        return gb_native_call_original(call);
    return game_gen(game) == 1 ? ball1(call, ctx, game) : ball2(call, ctx, game);
}
