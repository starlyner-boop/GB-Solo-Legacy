/*
 * GB Solo Legacy — PNJ d'échange du Centre Pokémon (patch natif).
 *
 * Le PNJ « Cable Club » de chaque Centre Pokémon appelle CableClubNPC via
 * callfar (Bankswitch). Notre remplacement ne dessine rien lui-même : il fait
 * exécuter au jeu ses PROPRES routines (PrintText, YesNoChoice,
 * DisplayPartyMenu, RemovePokemon, PlayCry...) en écrivant une petite routine
 * dans une zone de WRAM inutilisée hors combat (équipe adverse, à partir du
 * 2e Pokémon), puis en redirigeant l'adresse de retour de Bankswitch vers
 * elle.
 *
 * La routine rappelle CableClubNPC (même chemin callfar) à chaque étape :
 * on reconnaît ces rappels à l'adresse de retour sur la pile, ce qui permet
 * au code natif de décider de l'étape suivante (texte, menu, retrait,
 * sauvegarde...). La dernière étape saute vers AfterDisplayingTextID, comme
 * le ferait le jeu à la fin d'un dialogue.
 *
 *   pile à l'entrée de CableClubNPC : [sp]   retour dans Bankswitch
 *                                      [sp+2] banque sauvegardée (push af)
 *                                      [sp+4] retour de l'appelant
 */
#include "solo_npc.h"

#include "solo_asm.h"
#include "solo_gen1.h"
#include "solo_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "gbrt_native_patch.h"
#include "platform_sdl.h"
}

/* Génération 2 : solo_npc2.cpp */
GBNativeReplaceResult solo2_trade_desk(GBNativeCall* call, int game);
GBNativeReplaceResult solo2_play_intro(GBNativeCall* call, int game);

namespace solo {
namespace {

/* --- Zone de travail en WRAM ------------------------------------------ */
/* wEnemyMon2 .. fin de wEnemyMonNicks : 352 octets libres hors combat
 * (wEnemyMon1 partage sa place avec les données de pêche de la carte). */
struct RamLayout {
    uint16_t loop;      /* callfar CableClubNPC ; jp step */
    uint16_t loop_ret;  /* adresse de retour poussée par ce callfar */
    uint16_t result;    /* résultat de la dernière étape */
    uint16_t step;      /* code de l'étape courante (72 octets max) */
    uint16_t text;      /* texte de l'étape courante (256 octets max) */
};

RamLayout layout(const Symbols& s) {
    const uint16_t base = (uint16_t)(s.wEnemyMons + PARTYMON_LENGTH);
    return {base, (uint16_t)(base + 8), (uint16_t)(base + 0x10), (uint16_t)(base + 0x18),
            (uint16_t)(base + 0x60)};
}

constexpr size_t STEP_MAX = 0x48;
constexpr size_t TEXT_MAX = 0x100;

void write_block(GBContext* ctx, uint16_t addr, const std::vector<uint8_t>& bytes) {
    for (size_t i = 0; i < bytes.size(); i++) gb_write8(ctx, (uint16_t)(addr + i), bytes[i]);
}

void read_block(GBContext* ctx, uint16_t addr, uint8_t* out, size_t n) {
    for (size_t i = 0; i < n; i++) out[i] = gb_read8(ctx, (uint16_t)(addr + i));
}

void write_bytes(GBContext* ctx, uint16_t addr, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; i++) gb_write8(ctx, (uint16_t)(addr + i), p[i]);
}

/* --- Dialogue ---------------------------------------------------------- */

enum Phase {
    PH_IDLE,
    PH_ASK_DEPOSIT,
    PH_CHOOSE,
    PH_DEPOSIT_REMOVED,
    PH_ASK_TAKEBACK,
    PH_CLAIM_INTRO,
    PH_CLAIM_GIVEN,
};

struct Npc {
    int game = -1;
    Phase phase = PH_IDLE;
    bool first_step = false;
    int deposit_index = -1;
    uint8_t party_count_before = 0;
};

Npc g_npc;

class Session {
public:
    Session(GBContext* ctx, int game) : ctx_(ctx), game_(game), s_(symbols(game)), ram_(layout(s_)) {}

    /* Écrit la boucle d'appel une fois pour toutes. */
    void install_loop() {
        Asm a;
        a.callfar(s_.CableClubNPC, s_.Bankswitch);
        a.jp(ram_.step);
        write_block(ctx_, ram_.loop, a.b);
    }

    uint8_t result() const { return gb_read8(ctx_, ram_.result); }

    /* Préambule commun : au tout premier pas, on sauvegarde l'écran comme le
     * fait la garderie (RestoreScreenTiles... en a besoin après le menu). */
    void begin_step(Asm& a, const std::vector<uint8_t>& text) {
        if (g_npc.first_step) {
            a.call(s_.SaveScreenTilesToBuffer2);
            g_npc.first_step = false;
        }
        write_text(text);
    }

    void step_text(const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.jp(ram_.loop);
        commit(a);
    }

    void step_yes_no(const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.call(s_.YesNoChoice);
        a.ld_a_mem(s_.wCurrentMenuItem); /* 0 = OUI */
        a.st_a(ram_.result);
        a.jp(ram_.loop);
        commit(a);
    }

    void step_party_menu(const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.xor_a();
        a.st_a(s_.wUpdateSpritesEnabled);
        a.st_a(s_.wPartyMenuTypeOrMessageID);
        a.st_a(s_.wMenuItemToSwap);
        a.call(s_.DisplayPartyMenu);
        a.push_af();
        a.call(s_.GBPalWhiteOutWithDelay3);
        a.call(s_.RestoreScreenTilesAndReloadTilePatterns);
        a.call(s_.LoadGBPal);
        a.pop_af();
        a.ld_a(0xFF);
        a.jr_c(3);                      /* annulé : résultat $FF */
        a.ld_a_mem(s_.wWhichPokemon);   /* 3 octets */
        a.st_a(ram_.result);
        a.jp(ram_.loop);
        commit(a);
    }

    void step_remove_then_text(int index, const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.xor_a();
        a.st_a(s_.wRemoveMonFromBox);
        a.ld_a((uint8_t)index);
        a.st_a(s_.wWhichPokemon);
        a.call(s_.RemovePokemon);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.jp(ram_.loop);
        commit(a);
    }

    void step_cry_then_text(uint8_t species, const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.ld_a(species);
        a.call(s_.PlayCry);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.jp(ram_.loop);
        commit(a);
    }

    /* Dernier texte puis fin normale du dialogue. */
    void step_end(const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.jp(s_.AfterDisplayingTextID);
        commit(a);
        g_npc.phase = PH_IDLE;
    }

    const RamLayout& ram() const { return ram_; }

private:
    void write_text(const std::vector<uint8_t>& text) {
        std::vector<uint8_t> t = text;
        if (t.size() > TEXT_MAX) { /* ne devrait jamais arriver */
            t.resize(TEXT_MAX);
            t[TEXT_MAX - 2] = 0x57;
            t[TEXT_MAX - 1] = 0x50;
        }
        write_block(ctx_, ram_.text, t);
    }

    void commit(const Asm& a) {
        if (a.b.size() > STEP_MAX) fprintf(stderr, "[SOLO] étape trop longue (%zu)\n", a.b.size());
        write_block(ctx_, ram_.step, a.b);
    }

    GBContext* ctx_;
    int game_;
    const Symbols& s_;
    RamLayout ram_;
};

/* --- Accès aux données de la partie en cours -------------------------- */

uint8_t party_count(GBContext* ctx, const Symbols& s) { return gb_read8(ctx, s.wPartyCount); }

Mon read_party_mon(GBContext* ctx, const Symbols& s, int i) {
    Mon m;
    read_block(ctx, (uint16_t)(s.wPartyMons + i * PARTYMON_LENGTH), m.data, PARTYMON_LENGTH);
    read_block(ctx, (uint16_t)(s.wPartyMonOT + i * NAME_LENGTH), m.ot, NAME_LENGTH);
    read_block(ctx, (uint16_t)(s.wPartyMonNicks + i * NAME_LENGTH), m.nick, NAME_LENGTH);
    return m;
}

void set_dex_flags(GBContext* ctx, int game, const Symbols& s, uint8_t species) {
    const uint8_t dex = pokedex_number(game, ctx->rom, ctx->rom_size, species);
    if (dex == 0 || dex > 151) return;
    const uint16_t byte = (uint16_t)((dex - 1) / 8);
    const uint8_t bit = (uint8_t)(1u << ((dex - 1) % 8));
    gb_write8(ctx, (uint16_t)(s.wPokedexOwned + byte), gb_read8(ctx, (uint16_t)(s.wPokedexOwned + byte)) | bit);
    gb_write8(ctx, (uint16_t)(s.wPokedexSeen + byte), gb_read8(ctx, (uint16_t)(s.wPokedexSeen + byte)) | bit);
}

void add_to_party(GBContext* ctx, int game, const Symbols& s, const Mon& m) {
    const uint8_t n = party_count(ctx, s);
    gb_write8(ctx, (uint16_t)(s.wPartySpecies + n), m.species());
    gb_write8(ctx, (uint16_t)(s.wPartySpecies + n + 1), 0xFF);
    write_bytes(ctx, (uint16_t)(s.wPartyMons + n * PARTYMON_LENGTH), m.data, PARTYMON_LENGTH);
    write_bytes(ctx, (uint16_t)(s.wPartyMonOT + n * NAME_LENGTH), m.ot, NAME_LENGTH);
    write_bytes(ctx, (uint16_t)(s.wPartyMonNicks + n * NAME_LENGTH), m.nick, NAME_LENGTH);
    gb_write8(ctx, s.wPartyCount, (uint8_t)(n + 1));
    set_dex_flags(ctx, game, s, m.species());
}

void add_to_box(GBContext* ctx, int game, const Symbols& s, const Mon& m) {
    const uint8_t n = gb_read8(ctx, s.wBoxDataStart);
    uint8_t box[BOXMON_LENGTH];
    memcpy(box, m.data, BOXMON_LENGTH);
    box[MON_BOX_LEVEL] = m.level(); /* comme le PC le fait au dépôt */
    gb_write8(ctx, (uint16_t)(s.wBoxSpecies + n), m.species());
    gb_write8(ctx, (uint16_t)(s.wBoxSpecies + n + 1), 0xFF);
    write_bytes(ctx, (uint16_t)(s.wBoxMons + n * BOXMON_LENGTH), box, BOXMON_LENGTH);
    write_bytes(ctx, (uint16_t)(s.wBoxMonOT + n * NAME_LENGTH), m.ot, NAME_LENGTH);
    write_bytes(ctx, (uint16_t)(s.wBoxMonNicks + n * NAME_LENGTH), m.nick, NAME_LENGTH);
    gb_write8(ctx, s.wBoxDataStart, (uint8_t)(n + 1));
    set_dex_flags(ctx, game, s, m.species());
}

/* Sauvegarde identique à SaveGameData (SaveMainData + boîte + équipe),
 * puis écriture immédiate du .sav sur le disque. */
bool save_game(GBContext* ctx, const Symbols& s) {
    if (!ctx->eram || ctx->eram_size < SRAM_SIZE) return false;
    gb_write8(ctx, s.wSaveFileStatus, 2);
    uint8_t* sram = ctx->eram;
    read_block(ctx, s.wPlayerName, sram + SRAM_PLAYER_NAME, NAME_LENGTH);
    read_block(ctx, s.wMainDataStart, sram + SRAM_MAIN_DATA, (size_t)(s.wMainDataEnd - s.wMainDataStart));
    read_block(ctx, s.wSpriteDataStart, sram + SRAM_SPRITE_DATA, (size_t)(s.wSpriteDataEnd - s.wSpriteDataStart));
    read_block(ctx, s.wPartyDataStart, sram + SRAM_PARTY_DATA, (size_t)(s.wPartyDataEnd - s.wPartyDataStart));
    read_block(ctx, s.wBoxDataStart, sram + SRAM_CUR_BOX_DATA, (size_t)(s.wBoxDataEnd - s.wBoxDataStart));
    sram[SRAM_TILE_ANIMATIONS] = gb_read8(ctx, s.hTileAnimations);
    sram[SRAM_CHECKSUM] = sram_checksum(sram);
    const bool ok = gb_context_save_ram(ctx);
    fprintf(stderr, "[SOLO] Sauvegarde automatique %s\n", ok ? "OK" : "ÉCHOUÉE");
    return ok;
}

/* --- Textes -------------------------------------------------------------- */

std::vector<uint8_t> t_come_again() { return TextBuilder().text("Please come again!").done(); }
std::vector<uint8_t> t_visit_room() {
    return TextBuilder().text("Visit the EXCHANGE").line("ROOM to trade!").done();
}
std::vector<uint8_t> t_out_of_order() {
    return TextBuilder().text("Sorry! The trade").line("desk is out of").cont("order today.").done();
}
std::vector<uint8_t> t_saved(const uint8_t* player) {
    return TextBuilder().name(player).text(" saved").line("the game!").done();
}

/* --- Étapes ------------------------------------------------------------- */

void start_claim(Session& ses, GBContext* ctx, int game, const Symbols& s, Store& store) {
    Record& r = store.rec[game];
    const bool party_full = party_count(ctx, s) >= PARTY_LENGTH;
    const bool box_full = gb_read8(ctx, s.wBoxDataStart) >= MONS_PER_BOX;
    if (party_full && box_full) {
        ses.step_end(TextBuilder()
                         .text("Your party and PC")
                         .line("BOX are full!")
                         .para("Make room, then")
                         .line("come back.")
                         .done());
        return;
    }
    r.state = REC_PENDING_CLAIM;
    if (!store_save(store)) {
        r.state = REC_TRADED;
        ses.step_end(t_out_of_order());
        return;
    }
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    TextBuilder t;
    t.name(player).text(" received").line("").name(r.recv.nick).text("!");
    if (party_full) {
        add_to_box(ctx, game, s, r.recv);
        t.para("It was sent to").line("the PC BOX.");
    } else {
        add_to_party(ctx, game, s, r.recv);
    }
    g_npc.phase = PH_CLAIM_GIVEN;
    ses.step_cry_then_text(r.recv.species(), t.prompt());
}

void begin_dialogue(Session& ses, GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    g_npc = Npc();
    g_npc.game = game;
    g_npc.first_step = true;
    ses.install_loop();

    Store store;
    store_load(&store);
    store_recover(&store, game, ctx->eram);
    const Record& r = store.rec[game];

    switch (r.state) {
        case REC_DEPOSITED:
            g_npc.phase = PH_ASK_TAKEBACK;
            ses.step_yes_no(TextBuilder()
                                .text("Your ")
                                .name(r.mon.nick)
                                .text(" is")
                                .line("waiting for a")
                                .cont("trade partner.")
                                .para("Do you want it")
                                .line("back?")
                                .done());
            break;
        case REC_TRADED:
            g_npc.phase = PH_CLAIM_INTRO;
            ses.step_text(TextBuilder()
                              .text("Welcome back!")
                              .para("The trade with")
                              .line("")
                              .name(r.recv_trainer)
                              .text(" is done!")
                              .prompt());
            break;
        case REC_NONE:
            g_npc.phase = PH_ASK_DEPOSIT;
            ses.step_yes_no(TextBuilder()
                                .text("Welcome to the")
                                .line("SOLO TRADE DESK!")
                                .para("I can hold one")
                                .line("#MON until a")
                                .cont("player in another")
                                .cont("game trades for")
                                .cont("it.")
                                .para("Want to leave a")
                                .line("#MON for trade?")
                                .done());
            break;
        default:
            ses.step_end(t_out_of_order());
            break;
    }
    (void)s;
}

void resume_dialogue(Session& ses, GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    const uint8_t res = ses.result();
    Store store;
    store_load(&store);
    Record& r = store.rec[game];

    if (g_npc.game != game) g_npc.phase = PH_IDLE;

    switch (g_npc.phase) {
        case PH_ASK_DEPOSIT: {
            if (res != 0) {
                ses.step_end(t_come_again());
                return;
            }
            if (party_count(ctx, s) < 2) {
                ses.step_end(TextBuilder().text("You can't leave").line("your last #MON!").done());
                return;
            }
            g_npc.phase = PH_CHOOSE;
            ses.step_party_menu(TextBuilder().text("Which #MON do").line("you want to trade?").done());
            return;
        }
        case PH_CHOOSE: {
            const uint8_t count = party_count(ctx, s);
            if (res == 0xFF || res >= count) {
                ses.step_end(t_come_again());
                return;
            }
            bool other_healthy = false;
            for (int i = 0; i < count; i++) {
                if (i != res && read_party_mon(ctx, s, i).hp() > 0) other_healthy = true;
            }
            if (!other_healthy) {
                ses.step_end(TextBuilder().text("You need another").line("healthy #MON!").done());
                return;
            }
            if (r.state != REC_NONE) { /* sécurité : une seule fiche par jeu */
                ses.step_end(t_out_of_order());
                return;
            }
            r = Record();
            r.state = REC_PENDING_DEPOSIT;
            read_block(ctx, s.wPlayerName, r.trainer, NAME_LENGTH);
            r.mon = read_party_mon(ctx, s, res);
            if (!store_save(store)) {
                ses.step_end(t_out_of_order());
                return;
            }
            g_npc.deposit_index = res;
            g_npc.party_count_before = count;
            g_npc.phase = PH_DEPOSIT_REMOVED;
            ses.step_remove_then_text(res, TextBuilder()
                                               .text("I'll look after")
                                               .line("")
                                               .name(r.mon.nick)
                                               .text(" until")
                                               .cont("a trade is made!")
                                               .prompt());
            return;
        }
        case PH_DEPOSIT_REMOVED: {
            if (r.state != REC_PENDING_DEPOSIT || party_count(ctx, s) + 1 != g_npc.party_count_before) {
                ses.step_end(t_out_of_order());
                return;
            }
            if (!save_game(ctx, s)) {
                ses.step_end(t_out_of_order()); /* résolu au prochain chargement */
                return;
            }
            r.state = REC_DEPOSITED;
            store_save(store);
            uint8_t player[NAME_LENGTH];
            read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
            ses.step_end(TextBuilder()
                             .name(player)
                             .text(" saved")
                             .line("the game!")
                             .para("Visit the EXCHANGE")
                             .line("ROOM to trade!")
                             .done());
            return;
        }
        case PH_ASK_TAKEBACK: {
            if (res != 0 || r.state != REC_DEPOSITED) {
                ses.step_end(t_visit_room());
                return;
            }
            /* Reprendre son Pokémon = « échange » avec soi-même. */
            r.state = REC_TRADED;
            r.recv = r.mon;
            r.recv_from = game;
            memcpy(r.recv_trainer, r.trainer, NAME_LENGTH);
            start_claim(ses, ctx, game, s, store);
            return;
        }
        case PH_CLAIM_INTRO: {
            if (r.state != REC_TRADED) {
                ses.step_end(t_out_of_order());
                return;
            }
            start_claim(ses, ctx, game, s, store);
            return;
        }
        case PH_CLAIM_GIVEN: {
            if (r.state != REC_PENDING_CLAIM || !save_game(ctx, s)) {
                ses.step_end(t_out_of_order());
                return;
            }
            r = Record();
            store_save(store);
            uint8_t player[NAME_LENGTH];
            read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
            ses.step_end(t_saved(player));
            return;
        }
        default:
            ses.step_end(t_come_again());
            return;
    }
}

/* --- Animation d'échange (Exchange Room) ------------------------------ */

TradeAnimRequest g_anim;

uint16_t anim_signal_ret(const Symbols& s) {
    /* adresse de retour après le second callfar de la routine d'animation */
    Asm a;
    a.call(s.GBPalNormal);
    a.call(s.LoadFontTilePatterns);
    a.call(s.LoadTextBoxTilePatterns);
    a.call(s.LoadHpBarAndStatusTilePatterns);
    a.callfar(s.InternalClockTradeAnim, s.Bankswitch);
    a.callfar(s.PlayIntro, s.Bankswitch);
    return (uint16_t)(layout(s).loop + a.b.size());
}

}  // namespace

void request_trade_animation(const TradeAnimRequest& req) {
    g_anim = req;
    g_anim.active = true;
    g_anim.finished = false;
}

bool trade_animation_finished() { return g_anim.finished; }

void clear_trade_animation() { g_anim = TradeAnimRequest(); }

const TradeAnimRequest& current_trade_animation() { return g_anim; }
void mark_trade_animation_finished() { g_anim.finished = true; }

}  // namespace solo

using namespace solo;

extern "C" GBNativeReplaceResult solo_cable_club(GBNativeCall* call, int game) {
    GBContext* ctx = gb_native_context(call);
    if (game < 0 || game >= GAME_COUNT) return gb_native_call_original(call);
    if (game_gen(game) == 2) return solo2_trade_desk(call, game);
    Session ses(ctx, game);
    const uint16_t entry_sp = ctx->sp;
    const uint16_t caller_ret = gb_read16(ctx, (uint16_t)(entry_sp + 4));

    if (caller_ret == ses.ram().loop_ret) {
        /* Rappel depuis notre routine : étape suivante. */
        resume_dialogue(ses, ctx, game);
        gb_ret(ctx);
    } else {
        /* Le joueur vient de parler au PNJ. */
        begin_dialogue(ses, ctx, game);
        gb_ret(ctx);
        /* Bankswitch restaurera la banque puis « reviendra » dans l'étape. */
        gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
    }
    gb_tick(ctx, 24);
    return GB_NATIVE_REPLACE_HANDLED;
}

extern "C" GBNativeReplaceResult solo_play_intro(GBNativeCall* call, int game) {
    if (!g_anim.active || game < 0 || game >= GAME_COUNT) return gb_native_call_original(call);
    if (game_gen(game) == 2) return solo2_play_intro(call, game);
    GBContext* ctx = gb_native_context(call);
    const Symbols& s = symbols(game);
    const RamLayout ram = layout(s);
    const uint16_t entry_sp = ctx->sp;
    const uint16_t caller_ret = gb_read16(ctx, (uint16_t)(entry_sp + 4));

    if (caller_ret == anim_signal_ret(s)) {
        /* L'animation est terminée : retour au lanceur. */
        g_anim.finished = true;
        gb_platform_request_exit(GB_PLATFORM_EXIT_RETURN_TO_LAUNCHER);
        gb_ret(ctx);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }

    /* Données lues par InternalClockTradeAnim. */
    gb_write8(ctx, s.wTradedPlayerMonSpecies, g_anim.left_species);
    gb_write8(ctx, s.wTradedEnemyMonSpecies, g_anim.right_species);
    write_bytes(ctx, s.wPlayerName, g_anim.left_trainer, NAME_LENGTH);
    write_bytes(ctx, s.wLinkEnemyTrainerName, g_anim.right_trainer, NAME_LENGTH);
    write_bytes(ctx, s.wTradedPlayerMonOT, g_anim.left_ot, NAME_LENGTH);
    write_bytes(ctx, s.wTradedPlayerMonOTID, g_anim.left_otid, 2);
    write_bytes(ctx, s.wTradedEnemyMonOT, g_anim.right_ot, NAME_LENGTH);
    write_bytes(ctx, s.wTradedEnemyMonOTID, g_anim.right_otid, 2);

    Asm a;
    a.call(s.GBPalNormal);
    a.call(s.LoadFontTilePatterns);
    a.call(s.LoadTextBoxTilePatterns);
    a.call(s.LoadHpBarAndStatusTilePatterns);
    a.callfar(s.InternalClockTradeAnim, s.Bankswitch);
    a.callfar(s.PlayIntro, s.Bankswitch); /* signal de fin */
    a.call(s.DelayFrame);                 /* attente de la fermeture */
    a.jr(-5);
    write_block(ctx, ram.loop, a.b);

    gb_ret(ctx);
    gb_write16(ctx, (uint16_t)(entry_sp + 4), ram.loop);
    gb_tick(ctx, 24);
    return GB_NATIVE_REPLACE_HANDLED;
}
