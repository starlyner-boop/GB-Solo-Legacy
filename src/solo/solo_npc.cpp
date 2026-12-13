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
#include "solo_gym1.h"
#include "solo_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <deque>
#include <functional>
#include <string>

extern "C" {
#include "gbrt_native_patch.h"
#include "platform_sdl.h"
}

/* Génération 2 : solo_npc2.cpp */
GBNativeReplaceResult solo2_trade_desk(GBNativeCall* call, int game);
GBNativeReplaceResult solo2_play_intro(GBNativeCall* call, int game);

namespace solo {
void autosave_check1(GBContext* ctx, int game, bool busy); /* solo_autosave.cpp */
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
constexpr size_t TEXT_MAX = 0xF0;
/* Fin de la zone (base + 0x150) : table de textes de la maison de Red
 * quand Marina y est (3 pointeurs + 1 octet de script). */
constexpr uint16_t MARINA_TABLE = 0x150;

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

    /* Donne un Pokémon par la routine du jeu (message et Pokédex compris). */
    void step_give(uint8_t species, uint8_t level) {
        Asm a;
        if (g_npc.first_step) {
            a.call(s_.SaveScreenTilesToBuffer2);
            g_npc.first_step = false;
        }
        a.ld_b(species);
        a.ld_c(level);
        a.call(s_.GivePokemon);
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

    /* Texte, puis écran noir (la suite du dialogue enlève le PNJ dans le noir). */
    void step_text_then_black(const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.call(s_.GBFadeOutToBlack);
        a.jp(ram_.loop);
        commit(a);
    }
    /* Retour de l'image ; end : fin du dialogue (fermeture comme le jeu). */
    void step_fade_in(bool end) {
        Asm a;
        a.call(s_.GBFadeInFromBlack);
        if (end) {
            a.jp(s_.CloseTextDisplay);
            g_npc.phase = PH_IDLE;
        } else {
            a.jp(ram_.loop);
        }
        commit(a);
    }

    /* Étape écrite par l'appelant (elle finit par jp loop ou par une fin du jeu). */
    void step_code(const Asm& a) { commit(a); }

    /* Texte puis menu déjà dessiné dans wTileMap (HandleMenuInput, lignes
     * simples) ; résultat : touches, puis élément choisi. */
    void step_menu(const std::vector<uint8_t>& text) {
        Asm a;
        begin_step(a, text);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.ld_a(1);
        a.st_a(s_.hAutoBGTransferEnabled);
        a.call(s_.UpdateSprites);
        a.ld_a_mem(s_.hUILayoutFlags);
        a.b.insert(a.b.end(), {0xF6, 0x02}); /* or BIT_DOUBLE_SPACED_MENU */
        a.st_a(s_.hUILayoutFlags);
        a.call(s_.HandleMenuInput);
        a.st_a(ram_.result);
        a.ld_a_mem(s_.wCurrentMenuItem);
        a.st_a((uint16_t)(ram_.result + 1));
        a.ld_a_mem(s_.hUILayoutFlags);
        a.b.insert(a.b.end(), {0xE6, 0xFD}); /* and ~BIT_DOUBLE_SPACED_MENU */
        a.st_a(s_.hUILayoutFlags);
        a.jp(ram_.loop);
        commit(a);
    }

    /* Dernier texte après un menu : écran d'avant le dialogue restauré
     * (sauvegardé au premier pas), routine du jeu facultative avant. */
    void step_end_restore(const std::vector<uint8_t>& text, const SoloFar* before = nullptr) {
        Asm a;
        write_text(text);
        a.call(s_.LoadScreenTilesFromBuffer2);
        if (before) a.callfar(*before, s_.Bankswitch);
        a.ld_hl(ram_.text);
        a.call(s_.PrintText);
        a.jp(s_.AfterDisplayingTextID);
        commit(a);
        g_npc.phase = PH_IDLE;
    }

    const RamLayout& ram() const { return ram_; }
    int game() const { return game_; }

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


/* --- Marina : Mew offert à 100 Pokémon capturés (Rouge, Bleu, Jaune) ---------------- */

constexpr uint8_t MAP_REDS_HOUSE_1F = 0x25;
constexpr uint8_t SPRITE_COOLTRAINER_F = 0x06;
constexpr uint8_t SPECIES_MEW = 0x15;
constexpr uint8_t MEW_LEVEL = 5;
constexpr int MARINA_EVENT = 20;      /* bit inutilisé des événements de Bourg Palette */
constexpr uint8_t MARINA_X = 2, MARINA_Y = 4;
constexpr uint8_t MARINA_TEXT_ID = 3; /* après la mère (1) et la télé (2) */

bool marina_given(GBContext* ctx, const Symbols& s) {
    return gb_read8(ctx, (uint16_t)(s.wEventFlags + MARINA_EVENT / 8)) & (1u << (MARINA_EVENT % 8));
}

int owned_count(GBContext* ctx, const Symbols& s) {
    int n = 0;
    for (int i = 0; i < 151; i++) n += (gb_read8(ctx, (uint16_t)(s.wPokedexOwned + i / 8)) >> (i % 8)) & 1;
    return n;
}

bool in_reds_house(GBContext* ctx, const Symbols& s) { return gb_read8(ctx, s.wCurMap) == MAP_REDS_HOUSE_1F; }

enum MarinaPhase { MA_IDLE, MA_TALK, MA_GIVING };
struct Marina {
    MarinaPhase phase = MA_IDLE;
    size_t next = 0;
};
Marina g_marina;

std::vector<std::vector<uint8_t>> marina_intro(const uint8_t* player) {
    std::vector<std::vector<uint8_t>> t;
    t.push_back(TextBuilder()
                    .text("Oh! You must be")
                    .line("")
                    .name(player)
                    .text("!")
                    .para("I'm MARINA, PROF.")
                    .line("OAK's assistant.")
                    .cont("I came all the")
                    .cont("way from JOHTO!")
                    .prompt());
    t.push_back(TextBuilder()
                    .text("Your mom and I")
                    .line("were just talking")
                    .cont("about you!")
                    .para("The PROF. checked")
                    .line("your #DEX...")
                    .para("100 #MON")
                    .line("caught! That's")
                    .cont("incredible!")
                    .prompt());
    t.push_back(TextBuilder()
                    .text("To celebrate, the")
                    .line("PROF. and I want")
                    .cont("you to have a")
                    .cont("very special")
                    .cont("#MON.")
                    .para("Nobody has ever")
                    .line("owned one...")
                    .para("It's said to hold")
                    .line("the genes of")
                    .cont("every #MON.")
                    .para("It's MEW!")
                    .prompt());
    return t;
}

void marina_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    g_npc.first_step = true;
    if (marina_given(ctx, s)) {
        g_marina.phase = MA_IDLE;
        ses.step_end(TextBuilder()
                         .text("Take good care of")
                         .line("MEW!")
                         .para("I'll tell the")
                         .line("PROF. all about")
                         .cont("you when I'm back")
                         .cont("in JOHTO!")
                         .done());
        return;
    }
    g_marina.phase = MA_TALK;
    g_marina.next = 1;
    ses.step_text(marina_intro(player)[0]);
}

void marina_resume(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    if (g_marina.phase == MA_TALK) {
        const auto intro = marina_intro(player);
        if (g_marina.next < intro.size()) {
            ses.step_text(intro[g_marina.next++]);
            return;
        }
        if (gb_read8(ctx, s.wPartyCount) >= PARTY_LENGTH) {
            g_marina.phase = MA_IDLE;
            ses.step_end(TextBuilder()
                             .text("Oh, but your")
                             .line("party is full!")
                             .para("Make some room")
                             .line("and come back to")
                             .cont("see me. I'll wait")
                             .cont("right here!")
                             .done());
            return;
        }
        g_marina.phase = MA_GIVING;
        ses.step_give(SPECIES_MEW, MEW_LEVEL);
        return;
    }
    if (g_marina.phase == MA_GIVING) {
        /* Mew de distribution : dresseur d'origine « GF », ID 22796 ($590C).
         * Il est le dernier de l'équipe (on ne le donne que s'il y a de la place). */
        const uint8_t n = gb_read8(ctx, s.wPartyCount);
        if (n > 0 && gb_read8(ctx, (uint16_t)(s.wPartySpecies + n - 1)) == SPECIES_MEW) {
            const std::vector<uint8_t> gf = encode("GF");
            uint8_t ot[NAME_LENGTH];
            memset(ot, 0x50, NAME_LENGTH);
            memcpy(ot, gf.data(), gf.size() < NAME_LENGTH - 1 ? gf.size() : NAME_LENGTH - 1);
            write_bytes(ctx, (uint16_t)(s.wPartyMonOT + (n - 1) * NAME_LENGTH), ot, NAME_LENGTH);
            const uint16_t mon = (uint16_t)(s.wPartyMons + (n - 1) * PARTYMON_LENGTH);
            gb_write8(ctx, (uint16_t)(mon + MON_OTID), 0x59);
            gb_write8(ctx, (uint16_t)(mon + MON_OTID + 1), 0x0C);
        }
        const uint16_t f = (uint16_t)(s.wEventFlags + MARINA_EVENT / 8);
        gb_write8(ctx, f, (uint8_t)(gb_read8(ctx, f) | (1u << (MARINA_EVENT % 8))));
        g_marina.phase = MA_IDLE;
        ses.step_end(TextBuilder()
                         .text("MEW looks happy")
                         .line("with you!")
                         .para("PROF.OAK will be")
                         .line("so proud. Keep up")
                         .cont("the good work!")
                         .done());
        return;
    }
    ses.step_end(t_come_again());
}

/* Après LoadMapHeader : ajoute Marina à la maison de Red si le palier est
 * atteint (le jeu charge ensuite son sprite comme pour tout PNJ). */
void marina_inject(GBContext* ctx, const Symbols& s, const RamLayout& ram) {
    if (!in_reds_house(ctx, s) || marina_given(ctx, s) || owned_count(ctx, s) < 100) return;
    if (gb_read8(ctx, s.wStatusFlags4) & (1u << 5)) return; /* retour de combat : données intactes */
    const uint8_t n = gb_read8(ctx, s.wNumSprites);
    if (n >= 15) return;
    for (uint8_t i = 1; i <= n; i++) /* déjà là ? */
        if (gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16)) == SPRITE_COOLTRAINER_F) return;
    const uint8_t idx = (uint8_t)(n + 1);
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16), SPRITE_COOLTRAINER_F); /* image */
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 4), (uint8_t)(MARINA_Y + 4));
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 5), (uint8_t)(MARINA_X + 4));
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 6), 0xFF); /* STAY */
    gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2), 0xD3);   /* face à droite (la mère) */
    gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2 + 1), MARINA_TEXT_ID);
    gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2), 0);
    gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2 + 1), 0);
    gb_write8(ctx, s.wNumSprites, idx);
    /* table de textes : celle de la carte + Marina (script Cable Club -> notre patch) */
    const uint16_t table = (uint16_t)(ram.loop + MARINA_TABLE);
    const uint16_t orig = gb_read16(ctx, s.wCurMapTextPtr);
    for (int i = 0; i < 2 * (MARINA_TEXT_ID - 1); i++)
        gb_write8(ctx, (uint16_t)(table + i), gb_read8(ctx, (uint16_t)(orig + i)));
    const uint16_t script = (uint16_t)(table + 2 * MARINA_TEXT_ID);
    gb_write16(ctx, (uint16_t)(table + 2 * (MARINA_TEXT_ID - 1)), script);
    gb_write8(ctx, script, 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
    gb_write16(ctx, s.wCurMapTextPtr, table);
    fprintf(stderr, "[SOLO] Marina est dans la maison (%d Pokémon capturés)\n", owned_count(ctx, s));
}


/* --- Appel de la mère : guide le joueur vers Marina ---------------------- */

constexpr int PHONE_EVENT = 21;        /* bit inutilisé : appel déjà reçu */
/* > nombre de PNJ, hors textes spéciaux ; (id - 1) * 2 < $100 : même décalage
 * pour Rouge/Bleu (calcul sur 8 bits) et Jaune (calcul sur 16 bits) */
constexpr uint8_t PHONE_TEXT_ID = 0x40;
constexpr uint16_t PHONE_ROUTINE = 0x140; /* fin de la zone de texte (textes < 0xE0) */
constexpr uint16_t PHONE_PTR = 0x158;     /* pointeur de texte, puis octet de script */

enum PhoneKind { CALL_MOM, CALL_STARTER2, CALL_STARTER3, CALL_HM, CALL_GYMWIN, CALL_LEAGUE, CALL_LEAGUE2, CALL_JESSWIN,
                 CALL_QUEST };
struct Phone {
    bool pending = false;     /* message programmé, pas encore affiché */
    uint16_t saved_text_ptr = 0;
    PhoneKind kind = CALL_MOM;
};
Phone g_phone;

bool event_set(GBContext* ctx, const Symbols& s, int ev) {
    return gb_read8(ctx, (uint16_t)(s.wEventFlags + ev / 8)) & (1u << (ev % 8));
}
void set_event(GBContext* ctx, const Symbols& s, int ev) {
    const uint16_t a = (uint16_t)(s.wEventFlags + ev / 8);
    gb_write8(ctx, a, (uint8_t)(gb_read8(ctx, a) | (1u << (ev % 8))));
}

/* Au début d'un tour de la boucle du monde (JoypadOverworld) : si le palier
 * vient d'être atteint, on fait afficher le message par DisplayTextID au
 * retour de la fonction, comme une conversation normale. */
bool starter_call_due(GBContext* ctx, const Symbols& s, int stage);

int gym_pending_win(); /* plus bas, avec g_gym */
int league_call_due(GBContext* ctx, int game, const Symbols& s);
bool jessica_win_pending();
bool quest_due(GBContext* ctx, int game, const Symbols& s);

void phone_check(GBContext* ctx, int game, const Symbols& s, const RamLayout& ram) {
    if (g_phone.pending) return;
    if (gb_read8(ctx, s.wJoyIgnore) || gb_read8(ctx, s.wCurOpponent)) return;
    if (gb_read8(ctx, s.wStatusFlags5) & 0x80) return; /* déplacement scripté */
    if (gym_pending_win() >= 0) {
        g_phone.kind = CALL_GYMWIN;
    } else if (jessica_win_pending()) {
        g_phone.kind = CALL_JESSWIN;
    } else if (quest_due(ctx, game, s)) {
        g_phone.kind = CALL_QUEST;
    } else if (const int lc = league_call_due(ctx, game, s)) {
        g_phone.kind = lc == 1 ? CALL_LEAGUE : CALL_LEAGUE2;
    } else if (starter_call_due(ctx, s, 2)) {
        g_phone.kind = CALL_STARTER2;
    } else if (starter_call_due(ctx, s, 3)) {
        g_phone.kind = CALL_STARTER3;
    } else if (!in_reds_house(ctx, s) && !event_set(ctx, s, PHONE_EVENT) && !marina_given(ctx, s) &&
               owned_count(ctx, s) >= 100) {
        g_phone.kind = CALL_MOM;
    } else {
        return;
    }
    const uint16_t ptr = (uint16_t)(ram.loop + PHONE_PTR);
    gb_write16(ctx, ptr, (uint16_t)(ptr + 2));
    gb_write8(ctx, (uint16_t)(ptr + 2), 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
    g_phone.saved_text_ptr = gb_read16(ctx, s.wCurMapTextPtr);
    /* DisplayTextID calcule le décalage sur 8 bits (sla e) : ((id - 1) * 2) & $FF */
    gb_write16(ctx, s.wCurMapTextPtr, (uint16_t)(ptr - ((2 * (PHONE_TEXT_ID - 1)) & 0xFF)));
    const uint16_t sp = ctx->sp;
    Asm a;
    a.ld_a(PHONE_TEXT_ID);
    a.b.push_back(0xE0); /* ldh [hSpriteIndex], a */
    a.b.push_back(0x8C);
    a.call(s.DisplayTextID);
    a.jp(gb_read16(ctx, sp));
    write_block(ctx, (uint16_t)(ram.loop + PHONE_ROUTINE), a.b);
    gb_write16(ctx, sp, (uint16_t)(ram.loop + PHONE_ROUTINE));
    g_phone.pending = true;
}

void starter_phone_show(Session& ses, GBContext* ctx, const Symbols& s, int stage);
void hm_begin(Session& ses);
void gym_win_message(Session& ses, GBContext* ctx, const Symbols& s);
void jessica_phone_show(Session& ses, GBContext* ctx, const Symbols& s, int what);
bool jessica_session();
void jessica_resume(Session& ses, GBContext* ctx, const Symbols& s);
void jessica_inject(GBContext* ctx, const Symbols& s, const RamLayout& ram);
bool jessica_talking(GBContext* ctx, const Symbols& s);
void jessica_begin(Session& ses, GBContext* ctx, const Symbols& s);
void quest_phone_show(Session& ses, GBContext* ctx, const Symbols& s);
bool quest_session();
void quest_resume(Session& ses);
bool quest_talking(GBContext* ctx, int game, const Symbols& s);
void quest_begin(Session& ses, GBContext* ctx, const Symbols& s);
void quest_inject(GBContext* ctx, int game, const Symbols& s, const RamLayout& ram);
void quest_reset();
bool quest_engage(GBContext* ctx, int game, const Symbols& s, const RamLayout& ram);
void quest_test_warp(GBContext* ctx, const Symbols& s);
void quest_apply_warp(GBContext* ctx, const Symbols& s);
void quest_trace_pos(GBContext* ctx, const Symbols& s);

/* Texte de la carte redirigé vers notre script (même mécanique que l'appel :
 * DisplayTextID(PHONE_TEXT_ID) -> réceptionniste du Cable Club -> nous). */
void arm_phone_text(GBContext* ctx, const Symbols& s, const RamLayout& ram) {
    const uint16_t ptr = (uint16_t)(ram.loop + PHONE_PTR);
    gb_write16(ctx, ptr, (uint16_t)(ptr + 2));
    gb_write8(ctx, (uint16_t)(ptr + 2), 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
    g_phone.saved_text_ptr = gb_read16(ctx, s.wCurMapTextPtr);
    /* DisplayTextID calcule le décalage sur 8 bits (sla e) : ((id - 1) * 2) & $FF */
    gb_write16(ctx, s.wCurMapTextPtr, (uint16_t)(ptr - ((2 * (PHONE_TEXT_ID - 1)) & 0xFF)));
}

void phone_show(Session& ses, GBContext* ctx, const Symbols& s) {
    gb_write16(ctx, s.wCurMapTextPtr, g_phone.saved_text_ptr);
    g_phone.pending = false;
    if (g_phone.kind == CALL_HM) {
        hm_begin(ses);
        return;
    }
    if (g_phone.kind == CALL_GYMWIN) {
        gym_win_message(ses, ctx, s);
        return;
    }
    if (g_phone.kind == CALL_QUEST) {
        quest_phone_show(ses, ctx, s);
        return;
    }
    if (g_phone.kind == CALL_LEAGUE || g_phone.kind == CALL_LEAGUE2 || g_phone.kind == CALL_JESSWIN) {
        jessica_phone_show(ses, ctx, s, g_phone.kind == CALL_LEAGUE ? 1 : g_phone.kind == CALL_LEAGUE2 ? 2 : 0);
        return;
    }
    if (g_phone.kind != CALL_MOM) {
        starter_phone_show(ses, ctx, s, g_phone.kind == CALL_STARTER2 ? 2 : 3);
        return;
    }
    set_event(ctx, s, PHONE_EVENT);
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    g_npc.first_step = true;
    ses.step_end(TextBuilder()
                     .text("...Ring! Ring!")
                     .para("Oh! It's a call")
                     .line("from MOM!")
                     .para("MOM: ")
                     .name(player)
                     .text("?")
                     .line("It's me!")
                     .para("Someone came all")
                     .line("the way to meet")
                     .cont("you, dear!")
                     .para("She's waiting at")
                     .line("home. Come back")
                     .cont("soon, OK?")
                     .para("...Click!")
                     .done());
}

/* --- CS avec la touche A : Coupe, Surf, Force ------------------------------ */
/* Comme en 2e génération : A devant un arbre coupable, de l'eau ou un rocher
 * propose la CS si le badge est obtenu et qu'un Pokémon de l'équipe la
 * connaît. Après IsSpriteOrSignInFrontOfPlayer (appelée seulement quand A est
 * pressé dans la boucle du monde), on redirige le texte vers notre dialogue,
 * puis OUI lance la CS par les mêmes routines que le menu Pokémon. */
enum HmKind { HM_CUT, HM_SURF, HM_STRENGTH };
enum HmPhase { HM_IDLE, HM_ASK, HM_SURF_CHECK, HM_SURF_USE };
struct Hm {
    HmPhase phase = HM_IDLE;
    HmKind kind = HM_CUT;
    int mon = 0;
} g_hm;

constexpr uint8_t MOVE_CUT = 0x0F, MOVE_SURF = 0x39, MOVE_STRENGTH = 0x46;
constexpr uint8_t ITEM_SURFBOARD = 0x07;
constexpr int MON_MOVES = 8;
constexpr uint8_t TILESET_OVERWORLD = 0, TILESET_DOJO = 5, TILESET_GYM = 7, TILESET_SHIP_PORT = 14;
constexpr uint8_t kWaterTilesets[] = {0, 3, 5, 7, 13, 14, 17, 22, 23}; /* WaterTilesets du jeu */
constexpr uint8_t TILE_CUT_TREE = 0x3D, TILE_GYM_CUT_TREE = 0x50, TILE_WATER = 0x14;
constexpr uint8_t TILE_SHORE = 0x32, TILE_SAFARI_SHORE = 0x48;
constexpr int BADGE_CASCADE = 1, BADGE_RAINBOW = 3, BADGE_SOUL = 4;
constexpr uint8_t BIT_STRENGTH_ACTIVE = 0, BIT_SURF_ALLOWED = 1;
constexpr uint8_t SURF_STATE_SURFING = 2;
/* wMiscFlags : la boucle du monde n'affiche pas le dialogue dans ces cas */
constexpr uint8_t BIT_SEEN_BY_TRAINER = 0, BIT_TURNING = 2;

uint8_t boulder_sprite(int game) { return game == GAME_YELLOW ? 0x49 : 0x3F; }

int party_mon_with_move(GBContext* ctx, const Symbols& s, uint8_t move) {
    const int n = gb_read8(ctx, s.wPartyCount);
    for (int i = 0; i < n && i < PARTY_LENGTH; i++)
        for (int m = 0; m < 4; m++)
            if (gb_read8(ctx, (uint16_t)(s.wPartyMons + i * PARTYMON_LENGTH + MON_MOVES + m)) == move) return i;
    return -1;
}

bool water_in_front(GBContext* ctx, const Symbols& s) {
    const uint8_t ts = gb_read8(ctx, s.wCurMapTileset), tile = gb_read8(ctx, s.wTileInFrontOfPlayer);
    bool ok = false;
    for (uint8_t w : kWaterTilesets) ok = ok || ts == w;
    if (!ok) return false;
    if (tile == TILE_WATER) return true;
    /* rives (comme Jaune : ni au quai de Carmin, ni dans les arènes et le Dojo) */
    return ts != TILESET_SHIP_PORT && ts != TILESET_GYM && ts != TILESET_DOJO &&
           (tile == TILE_SHORE || tile == TILE_SAFARI_SHORE);
}

/* Ce qu'il y a devant le joueur et si la CS peut servir ; *mon : qui la connaît. */
bool hm_detect(GBContext* ctx, int game, const Symbols& s, HmKind* kind, int* mon) {
    const uint8_t text = gb_read8(ctx, s.hTextID);
    const uint8_t badges = gb_read8(ctx, s.wObtainedBadges);
    const uint8_t flags = gb_read8(ctx, s.wStatusFlags1);
    int badge;
    uint8_t move;
    if (text == 0) {
        const uint8_t ts = gb_read8(ctx, s.wCurMapTileset), tile = gb_read8(ctx, s.wTileInFrontOfPlayer);
        if ((ts == TILESET_OVERWORLD && tile == TILE_CUT_TREE) || (ts == TILESET_GYM && tile == TILE_GYM_CUT_TREE)) {
            *kind = HM_CUT, badge = BADGE_CASCADE, move = MOVE_CUT;
        } else if (gb_read8(ctx, s.wWalkBikeSurfState) != SURF_STATE_SURFING && water_in_front(ctx, s)) {
            *kind = HM_SURF, badge = BADGE_SOUL, move = MOVE_SURF;
        } else {
            return false;
        }
    } else if (text <= gb_read8(ctx, s.wNumSprites) &&
               gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + text * 16)) == boulder_sprite(game) &&
               !(flags & (1u << BIT_STRENGTH_ACTIVE))) {
        *kind = HM_STRENGTH, badge = BADGE_RAINBOW, move = MOVE_STRENGTH;
    } else {
        return false;
    }
    if (!(badges & (1u << badge))) return false;
    *mon = party_mon_with_move(ctx, s, move);
    return *mon >= 0;
}

void hm_begin(Session& ses) {
    g_npc.first_step = true;
    g_hm.phase = HM_ASK;
    switch (g_hm.kind) {
        case HM_CUT:
            ses.step_yes_no(TextBuilder().text("This tree can be").line("CUT!").cont("Want to use CUT?").done());
            break;
        case HM_SURF:
            ses.step_yes_no(TextBuilder().text("The water is calm.").line("Want to SURF?").done());
            break;
        case HM_STRENGTH:
            ses.step_yes_no(
                TextBuilder().text("This requires").line("STRENGTH to move!").cont("Want to use it?").done());
            break;
    }
}

/* Comme le menu Pokémon avant une CS : Pokémon choisi, espèce, surnom. */
void hm_select_mon(GBContext* ctx, const Symbols& s, int mon) {
    gb_write8(ctx, s.wWhichPokemon, (uint8_t)mon);
    gb_write8(ctx, s.wCurPartySpecies, gb_read8(ctx, (uint16_t)(s.wPartySpecies + mon)));
    for (int i = 0; i < NAME_LENGTH; i++)
        gb_write8(ctx, (uint16_t)(s.wNameBuffer + i),
                  gb_read8(ctx, (uint16_t)(s.wPartyMonNicks + mon * NAME_LENGTH + i)));
}

/* Retour à la carte comme le menu Pokémon (.goBackToMap). */
void back_to_map(Asm& a, const Symbols& s) {
    a.call(s.GBPalWhiteOutWithDelay3);
    a.call(s.RestoreScreenTilesAndReloadTilePatterns);
    a.jp(s.CloseTextDisplay);
}

void hm_resume(Session& ses, GBContext* ctx, const Symbols& s) {
    const uint8_t res = ses.result();
    Asm a;
    switch (g_hm.phase) {
        case HM_IDLE:
            a.jp(s.CloseTextDisplay);
            break;
        case HM_ASK:
            if (res != 0) { /* NON */
                g_hm.phase = HM_IDLE;
                a.jp(s.CloseTextDisplay);
                break;
            }
            hm_select_mon(ctx, s, g_hm.mon);
            if (g_hm.kind == HM_CUT) {
                g_hm.phase = HM_IDLE;
                a.callfar(s.UsedCut, s.Bankswitch);
                a.jp(s.CloseTextDisplay);
            } else if (g_hm.kind == HM_STRENGTH) {
                g_hm.phase = HM_IDLE;
                a.callfar(s.PrintStrengthText, s.Bankswitch);
                back_to_map(a, s);
            } else {
                g_hm.phase = HM_SURF_CHECK; /* Piste cyclable, courant des îles Écume */
                a.callfar(s.IsSurfingAllowed, s.Bankswitch);
                a.ld_a_mem(s.wStatusFlags1);
                a.st_a(ses.ram().result);
                a.jp(ses.ram().loop);
            }
            break;
        case HM_SURF_CHECK: {
            const uint8_t f = gb_read8(ctx, s.wStatusFlags1);
            gb_write8(ctx, s.wStatusFlags1, (uint8_t)(f & ~(1u << BIT_SURF_ALLOWED)));
            if (!(res & (1u << BIT_SURF_ALLOWED))) { /* le jeu a dit pourquoi */
                g_hm.phase = HM_IDLE;
                a.jp(s.AfterDisplayingTextID);
                break;
            }
            g_hm.phase = HM_SURF_USE;
            a.ld_a(ITEM_SURFBOARD);
            a.st_a(s.wCurItem);
            a.st_a(s.wPseudoItemID);
            a.call(s.UseItem);
            a.ld_a_mem(s.wActionResultOrTookBattleTurn);
            a.st_a(ses.ram().result);
            a.jp(ses.ram().loop);
            break;
        }
        case HM_SURF_USE:
            g_hm.phase = HM_IDLE;
            if (res) back_to_map(a, s);
            else a.jp(s.AfterDisplayingTextID); /* refus du jeu, déjà affiché */
            break;
    }
    ses.step_code(a);
}

/* --- Revanche des arènes : la journaliste et le champion -------------------- */
/* (règles et état : solo_gym1.cpp) La journaliste est ajoutée après
 * LoadMapHeader dans chaque arène dont le champion est battu, avec le texte
 * GYM_TEXT_ID ; pendant une revanche, l'entrée du champion dans la table de
 * textes renvoie aussi vers notre script (Cable Club). La table est
 * reconstruite à chaque chargement de la carte, retour de combat compris
 * (les combats de dresseurs écrasent la zone de travail). */
constexpr uint8_t GYM_TEXT_ID = 30;    /* au-delà des textes des arènes */
constexpr uint16_t GYM_TABLE = 0x100;  /* 30 pointeurs + 1 octet de script, avant +0x140 */
constexpr uint8_t SPRITE_BEAUTY = 0x0F; /* la journaliste */
constexpr uint8_t PAD_A_BUTTON = 0x01, PAD_B_BUTTON = 0x02;
constexpr uint8_t T_BLANK = 0x7F;

enum GymPhase { GP_IDLE, GP_ASK, GP_MENU, GP_CANCEL_ASK };
struct GymNpc {
    int game = -1, gym = -1;
    GymPhase phase = GP_IDLE;
    int won_gym = -1, won_tier = 0; /* dernière revanche gagnée (félicitations) */
    int win_msg = -1;               /* champion battu au palier maximal : message à afficher */
    uint8_t orig[2 * GYM_TEXT_ID] = {}; /* entrées d'origine de la table de textes */
} g_gym;

int gym_pending_win() { return g_gym.win_msg; }

std::string levels_label(int tier) { return tier == 0 ? "NORMAL" : std::to_string(5 * tier) + " LV UP"; }

uint16_t gym_table(const RamLayout& ram) { return (uint16_t)(ram.loop + GYM_TABLE); }

/* Arène de Jadielle : Giovanni part après sa défaite (le jeu le cache). Une
 * fois la Ligue battue (au moins une équipe au Panthéon ; le drapeau du
 * Maître est remis à zéro à chaque entrée au Panthéon), il revient à sa place ;
 * la revanche se choisit auprès de la journaliste, comme ailleurs. Son texte
 * passe toujours par notre script dans cette arène : le texte d'origine
 * d'après-défaite le ferait repartir. */
constexpr int GYM_VIRIDIAN = 7;
bool league_beaten(GBContext* ctx, const Symbols& s) { return gb_read8(ctx, s.wNumHoFTeams) != 0; }
bool giovanni_hosts(GBContext* ctx, const Symbols& s, int g) { return g == GYM_VIRIDIAN && league_beaten(ctx, s); }
void giovanni_unhide(GBContext* ctx, int game, const Symbols& s) {
    const uint8_t t = gym1_giovanni_toggle(game);
    const uint16_t a = (uint16_t)(s.wToggleableObjectFlags + t / 8);
    gb_write8(ctx, a, (uint8_t)(gb_read8(ctx, a) & ~(1u << (t % 8))));
}

/* Numéro du PNJ (1..) du champion de l'arène g, 0 s'il n'est pas sur la carte. */
int gym_leader_sprite(GBContext* ctx, const Symbols& s, int g) {
    const uint8_t n = gb_read8(ctx, s.wNumSprites);
    for (uint8_t i = 1; i <= n; i++)
        if (gb_read8(ctx, (uint16_t)(s.wMapSpriteExtraData + (i - 1) * 2)) == gym1(g).opp) return i;
    return 0;
}
bool is_journalist(GBContext* ctx, const Symbols& s, int g, int i) {
    return gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16)) == SPRITE_BEAUTY &&
           gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 4)) == gym1(g).jy + 4 &&
           gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 5)) == gym1(g).jx + 4;
}

/* Entrée de la table pour le texte du champion : notre script (revanche) ou l'origine. */
void gym_route_leader(GBContext* ctx, const Symbols& s, const RamLayout& ram, int g, bool ours) {
    const int leader = gym_leader_sprite(ctx, s, g);
    if (!leader || gb_read16(ctx, s.wCurMapTextPtr) != gym_table(ram)) return;
    const uint8_t text = gb_read8(ctx, (uint16_t)(s.wMapSpriteData + (leader - 1) * 2 + 1));
    if (text == 0 || text >= GYM_TEXT_ID) return;
    const uint16_t entry = (uint16_t)(gym_table(ram) + 2 * (text - 1));
    if (ours) {
        gb_write16(ctx, entry, (uint16_t)(gym_table(ram) + 2 * GYM_TEXT_ID));
    } else {
        gb_write8(ctx, entry, g_gym.orig[2 * (text - 1)]);
        gb_write8(ctx, (uint16_t)(entry + 1), g_gym.orig[2 * (text - 1) + 1]);
    }
}

/* Après LoadMapHeader : journaliste dans l'arène, table de textes. */
void gym_inject(GBContext* ctx, int game, const Symbols& s, const RamLayout& ram) {
    const int g = gym1_here(ctx, game);
    if (g < 0 || !gym1_leader_beaten(ctx, game, g)) {
        g_gym.gym = -1;
        return;
    }
    if (giovanni_hosts(ctx, s, g)) giovanni_unhide(ctx, game, s);
    const uint8_t n = gb_read8(ctx, s.wNumSprites);
    int idx = 0;
    for (uint8_t i = 1; i <= n; i++) /* déjà là (retour de combat : PNJ gardés) ? */
        if (is_journalist(ctx, s, g, i)) idx = i;
    if (!idx) {
        if (n >= 15) return;
        idx = n + 1;
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16), SPRITE_BEAUTY);
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 4), (uint8_t)(gym1(g).jy + 4));
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 5), (uint8_t)(gym1(g).jx + 4));
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 6), 0xFF); /* STAY */
        gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2), 0xD0);   /* face vers le bas */
        gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2), 0);
        gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2 + 1), 0);
        gb_write8(ctx, s.wNumSprites, (uint8_t)idx);
    }
    if (idx) gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2 + 1), GYM_TEXT_ID);
    /* table : celle de l'arène (rechargée par LoadMapHeader) + nos entrées */
    const uint16_t table = gym_table(ram);
    const uint16_t orig = gb_read16(ctx, s.wCurMapTextPtr);
    if (orig != table || g_gym.gym != g || g_gym.game != game)
        for (int i = 0; i < 2 * GYM_TEXT_ID; i++) g_gym.orig[i] = gb_read8(ctx, (uint16_t)(orig + i));
    for (int i = 0; i < 2 * (GYM_TEXT_ID - 1); i++) gb_write8(ctx, (uint16_t)(table + i), g_gym.orig[i]);
    const uint16_t script = (uint16_t)(table + 2 * GYM_TEXT_ID);
    gb_write16(ctx, (uint16_t)(table + 2 * (GYM_TEXT_ID - 1)), script);
    gb_write8(ctx, script, 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
    gb_write16(ctx, s.wCurMapTextPtr, table);
    g_gym.game = game;
    g_gym.gym = g;
    if (gym1_active_tier(ctx, game, g) >= 0 || g == GYM_VIRIDIAN) gym_route_leader(ctx, s, ram, g, true);
}

void gym_border(GBContext* ctx, const Symbols& s, int x, int y, int rows, int cols) {
    auto t = [&](int cx, int cy, uint8_t v) { gb_write8(ctx, (uint16_t)(s.wTileMap + cy * 20 + cx), v); };
    t(x, y, 0x79);
    t(x + cols + 1, y, 0x7B);
    t(x, y + rows + 1, 0x7D);
    t(x + cols + 1, y + rows + 1, 0x7E);
    for (int i = 1; i <= cols; i++) {
        t(x + i, y, 0x7A);
        t(x + i, y + rows + 1, 0x7A);
    }
    for (int j = 1; j <= rows; j++) {
        t(x, y + j, 0x7C);
        t(x + cols + 1, y + j, 0x7C);
        for (int i = 1; i <= cols; i++) t(x + i, y + j, T_BLANK);
    }
}

/* Menu des niveaux en haut à droite (NORMAL, 5 LV UP ...). */
void gym_draw_menu(GBContext* ctx, const Symbols& s, int max_tier) {
    const int n = max_tier + 1;
    gym_border(ctx, s, 10, 0, n, 8);
    for (int k = 0; k < n; k++) {
        const std::vector<uint8_t> e = encode(levels_label(k));
        for (size_t i = 0; i < e.size() && e[i] != 0x50; i++)
            gb_write8(ctx, (uint16_t)(s.wTileMap + (1 + k) * 20 + 12 + (int)i), e[i]);
    }
    gb_write8(ctx, s.wMenuWatchedKeys, PAD_A_BUTTON | PAD_B_BUTTON);
    gb_write8(ctx, s.wMaxMenuItem, (uint8_t)(n - 1));
    gb_write8(ctx, s.wTopMenuItemY, 1);
    gb_write8(ctx, s.wTopMenuItemX, 11);
    gb_write8(ctx, s.wMenuWatchMovingOutOfBounds, 0);
    gb_write8(ctx, s.wCurrentMenuItem, (uint8_t)(n - 1));
    gb_write8(ctx, s.wLastMenuItem, (uint8_t)(n - 1));
}

std::vector<uint8_t> t_come_back() { return TextBuilder().text("Come back anytime!").done(); }

/* Champion battu au palier maximal : il parle dès le retour sur la carte.
 * Ceux qui alignent un vrai légendaire en parlent. */
void gym_win_message(Session& ses, GBContext* ctx, const Symbols& s) {
    static const char* const kMon[GYM1_COUNT] = {"AERODACTYL", "LAPRAS", "ZAPDOS", "VENUSAUR",
                                                 "GENGAR", "MEWTWO", "MOLTRES", "RHYDON"};
    static const bool kLegendary[GYM1_COUNT] = {false, false, true, false, false, true, true, false};
    const int g = g_gym.win_msg;
    g_gym.win_msg = -1;
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    g_npc.first_step = true;
    TextBuilder t;
    if (g >= 0 && g < GYM1_COUNT && kLegendary[g]) {
        t.text(std::string(gym1(g).leader) + ": I can't")
            .line("believe you beat")
            .cont("my " + std::string(kMon[g]) + "!")
            .para("You're the real")
            .line("deal, ")
            .name(player)
            .text("!");
    } else {
        t.text(std::string(g >= 0 && g < GYM1_COUNT ? gym1(g).leader : "LEADER") + ": Even")
            .line("my full power")
            .cont("wasn't enough...")
            .para("You're incredible,")
            .line("")
            .name(player)
            .text("!");
    }
    ses.step_end(t.done());
}

/* Combat de revanche contre le champion (sans son script d'origine), lancé
 * par le jeu à la fin du dialogue (wCurOpponent). */
void gym_leader_battle(GBContext* ctx, const Symbols& s, int g, int who) {
    const uint16_t extra = (uint16_t)(s.wMapSpriteExtraData + (who - 1) * 2);
    gb_write8(ctx, s.wCurOpponent, gym1(g).opp);
    gb_write8(ctx, s.wEnemyMonOrTrainerClass, gym1(g).opp);
    gb_write8(ctx, s.wTrainerNo, gb_read8(ctx, (uint16_t)(extra + 1)));
    gb_write8(ctx, s.wGymLeaderNo, (uint8_t)(g + 1)); /* musique de champion */
}

void gym_begin(Session& ses, GBContext* ctx, int game, const Symbols& s) {
    g_npc.first_step = true;
    g_gym.phase = GP_IDLE;
    const int g = gym1_here(ctx, game);
    const int who = gb_read8(ctx, s.wSpriteIndex);
    const int active = g >= 0 ? gym1_active_tier(ctx, game, g) : -1;
    if (g == GYM_VIRIDIAN && who == gym_leader_sprite(ctx, s, g) && active < 0) {
        /* Giovanni de retour, sans revanche en cours : renvoie à la journaliste */
        ses.step_end(TextBuilder()
                         .text("GIOVANNI: So, you")
                         .line("came back...")
                         .para("Talk to the")
                         .line("reporter if you")
                         .cont("want a rematch.")
                         .done());
        return;
    }
    if (g >= 0 && who == gym_leader_sprite(ctx, s, g) && active >= 0) {
        /* le champion : combat de revanche (sans son script d'origine) */
        gym_leader_battle(ctx, s, g, who);
        ses.step_end(TextBuilder()
                         .text(std::string(gym1(g).leader) + ":")
                         .line("Back for more?")
                         .para("Show me how strong")
                         .line("you've become!")
                         .done());
        return;
    }
    if (g < 0 || !is_journalist(ctx, s, g, who)) {
        ses.step_end(t_come_back());
        return;
    }
    if (active >= 0) {
        g_gym.phase = GP_CANCEL_ASK;
        ses.step_yes_no(TextBuilder()
                            .text("The match is on!")
                            .line(active == 0 ? std::string("Normal levels.") : std::to_string(5 * active) + " levels up!")
                            .para("Do you want to")
                            .line("call it off?")
                            .done());
        return;
    }
    TextBuilder t;
    if (g_gym.won_gym == g && g_gym.won_tier > 0) {
        t.text("What a battle!").line("Front page news!").para("");
    }
    t.text("I'm a reporter for").line("#MON WEEKLY.").para("Will you battle").line("this GYM again").cont("for my article?");
    g_gym.phase = GP_ASK;
    ses.step_yes_no(t.done());
}

void gym_resume(Session& ses, GBContext* ctx, int game, const Symbols& s) {
    const int g = gym1_here(ctx, game);
    const uint8_t res = ses.result();
    if (g < 0) {
        g_gym.phase = GP_IDLE;
        ses.step_end(t_come_back());
        return;
    }
    switch (g_gym.phase) {
        case GP_ASK:
            if (res != 0) {
                g_gym.phase = GP_IDLE;
                ses.step_end(t_come_back());
                return;
            }
            g_gym.phase = GP_MENU;
            gym_draw_menu(ctx, s, gym1_max_tier(ctx, game, g));
            ses.step_menu(TextBuilder().text("Which level?").done());
            return;
        case GP_MENU: {
            g_gym.phase = GP_IDLE;
            const int tier = gb_read8(ctx, (uint16_t)(ses.ram().result + 1));
            if ((res & PAD_B_BUTTON) || tier > gym1_max_tier(ctx, game, g)) {
                ses.step_end_restore(t_come_back());
                return;
            }
            const bool show_leader = gym1_start(ctx, game, g, tier);
            gym_route_leader(ctx, s, layout(s), g, true);
            if (show_leader) gb_write8(ctx, s.wToggleableObjectIndex, gym1_giovanni_toggle(game));
            TextBuilder t;
            t.text("Great! The GYM is").line("ready for you!");
            if (tier == 0) {
                t.para("Same levels as").line("before.");
            } else {
                t.para("Everyone is").line(std::to_string(5 * tier) + " levels up,").cont("and prize money").cont("is up " + std::to_string(20 * tier) + " percent!");
            }
            t.para("Good luck!");
            ses.step_end_restore(t.done(), show_leader ? &s.ShowObject : nullptr);
            return;
        }
        case GP_CANCEL_ASK:
            g_gym.phase = GP_IDLE;
            if (res == 0) {
                gym1_stop(ctx, game);
                gym_route_leader(ctx, s, layout(s), g, false);
                ses.step_end(TextBuilder().text("OK! Maybe next").line("time.").done());
            } else {
                ses.step_end(TextBuilder().text("Good luck!").done());
            }
            return;
        case GP_IDLE:
            ses.step_end(t_come_back());
            return;
    }
}

/* --- Assistant du Prof. Chen : 2e et 3e starters (badges 2 et 5) -------------- */
/* Après le 2e badge (Ondine), l'assistant appelle puis attend devant le Centre
 * Pokémon d'Azuria ; après le 5e (Koga), devant celui de Parmanie. Il propose
 * les starters que le joueur n'a pas encore (niveau 5), un par un.
 * Drapeaux inutilisés des événements de Bourg Palette : 16/17 starter donné
 * (badge 2 / badge 5), 18/19 appel reçu, 22-23 et 27-28 : starter choisi
 * (1 Bulbizarre, 2 Salamèche, 3 Carapuce ; 0 aucun). */
constexpr int EV_GIVEN2 = 16, EV_GIVEN3 = 17, EV_CALL2 = 18, EV_CALL3 = 19;
constexpr int EV_CHOICE2 = 22, EV_CHOICE3 = 27;
constexpr uint8_t MAP_CERULEAN = 0x03, MAP_FUCHSIA = 0x07;
constexpr uint8_t SPRITE_COOLTRAINER_M = 0x07; /* dans les sprites chargés des deux villes */
constexpr uint8_t STARTER_LEVEL = 5;
constexpr uint8_t kStarters[3] = {0x99 /* Bulbizarre */, 0xB0 /* Salamèche */, 0xB1 /* Carapuce */};
constexpr uint16_t AIDE_TABLE = 0x100; /* table de textes de la ville (textes < 0xA0 pendant l'échange) */
constexpr uint16_t NPC_SCRIPT = 0x3E; /* PNJ ajoutés : octet de script dans cette table (après 31 pointeurs) */

int stage_badge(int stage) { return stage == 2 ? 1 : 4; } /* bit de wObtainedBadges */
uint8_t stage_map(int stage) { return stage == 2 ? MAP_CERULEAN : MAP_FUCHSIA; }
int given_event(int stage) { return stage == 2 ? EV_GIVEN2 : EV_GIVEN3; }

int read_choice(GBContext* ctx, const Symbols& s, int stage) {
    const int ev = stage == 2 ? EV_CHOICE2 : EV_CHOICE3;
    return (event_set(ctx, s, ev) ? 1 : 0) | (event_set(ctx, s, ev + 1) ? 2 : 0);
}
void write_choice(GBContext* ctx, const Symbols& s, int stage, int choice) {
    const int ev = stage == 2 ? EV_CHOICE2 : EV_CHOICE3;
    if (choice & 1) set_event(ctx, s, ev);
    if (choice & 2) set_event(ctx, s, ev + 1);
}

bool stage_open(GBContext* ctx, const Symbols& s, int stage) {
    return (gb_read8(ctx, s.wObtainedBadges) >> stage_badge(stage)) & 1 && !event_set(ctx, s, given_event(stage));
}

/* Starters proposés : les trois, sans celui du joueur ni celui déjà offert. */
std::vector<uint8_t> starter_candidates(GBContext* ctx, const Symbols& s, int stage) {
    const uint8_t own = gb_read8(ctx, s.wPlayerStarter); /* Pikachu dans Jaune */
    const int other = read_choice(ctx, s, stage == 2 ? 3 : 2);
    std::vector<uint8_t> out;
    for (int i = 0; i < 3; i++)
        if (kStarters[i] != own && other != i + 1) out.push_back(kStarters[i]);
    return out;
}

bool starter_call_due(GBContext* ctx, const Symbols& s, int stage) {
    return stage_open(ctx, s, stage) && !event_set(ctx, s, stage == 2 ? EV_CALL2 : EV_CALL3) &&
           gb_read8(ctx, s.wCurMap) != stage_map(stage) && !starter_candidates(ctx, s, stage).empty();
}

/* Sur la carte de l'assistant, starter déjà donné : il est encore là jusqu'à
 * ce que le joueur quitte la ville (aucun réceptionniste dans ces villes). */
bool aide_done_here(GBContext* ctx, const Symbols& s) {
    for (int stage = 2; stage <= 3; stage++)
        if (gb_read8(ctx, s.wCurMap) == stage_map(stage) && event_set(ctx, s, given_event(stage))) return true;
    return false;
}

int aide_stage_here(GBContext* ctx, const Symbols& s) {
    for (int stage = 2; stage <= 3; stage++)
        if (gb_read8(ctx, s.wCurMap) == stage_map(stage) && stage_open(ctx, s, stage) &&
            !starter_candidates(ctx, s, stage).empty())
            return stage;
    return 0;
}

void starter_phone_show(Session& ses, GBContext* ctx, const Symbols& s, int stage) {
    set_event(ctx, s, stage == 2 ? EV_CALL2 : EV_CALL3);
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    g_npc.first_step = true;
    ses.step_end(TextBuilder()
                     .text("...Ring! Ring!")
                     .para("It's PROF.OAK's")
                     .line("AIDE!")
                     .para("AIDE: Hi, ")
                     .name(player)
                     .text("!")
                     .line(stage == 2 ? "Two BADGES now!" : "Five BADGES now!")
                     .para("I have a gift")
                     .line("for you. Meet me")
                     .cont("by the #MON")
                     .cont(stage == 2 ? "CENTER in CERULEAN" : "CENTER in FUCHSIA")
                     .cont("CITY!")
                     .para("...Click!")
                     .done());
}

/* Après LoadMapHeader : l'assistant devant le Centre Pokémon. */
void aide_inject(GBContext* ctx, const Symbols& s, const RamLayout& ram) {
    const int stage = aide_stage_here(ctx, s);
    if (!stage) return;
    const uint8_t x = 18, y = stage == 2 ? 18 : 28; /* à gauche de la sortie du Centre */
    const uint8_t n = gb_read8(ctx, s.wNumSprites);
    int idx = 0;
    for (uint8_t i = 1; i <= n; i++) /* déjà là (retour de combat) ? */
        if (gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16)) == SPRITE_COOLTRAINER_M &&
            gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 4)) == y + 4 &&
            gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 5)) == x + 4)
            idx = i;
    /* numéro de texte libre : après ceux des PNJ et des panneaux de la ville */
    uint8_t text_id = 0;
    for (uint8_t i = 1; i <= n; i++) {
        if ((int)i == idx) continue;
        const uint8_t t = gb_read8(ctx, (uint16_t)(s.wMapSpriteData + (i - 1) * 2 + 1));
        if (t > text_id) text_id = t;
    }
    for (uint8_t i = 0; i < gb_read8(ctx, s.wNumSigns); i++) {
        const uint8_t t = gb_read8(ctx, (uint16_t)(s.wSignTextIDs + i));
        if (t > text_id) text_id = t;
    }
    text_id++;
    if (text_id > 30) return; /* table + script avant le message de la mère (+0x140) */
    if (!idx) {
        if (n >= 15) return;
        idx = n + 1;
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16), SPRITE_COOLTRAINER_M);
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 4), (uint8_t)(y + 4));
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 5), (uint8_t)(x + 4));
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 6), 0xFF); /* STAY */
        gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2), 0xD0);   /* face vers le bas */
        gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2), 0);
        gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2 + 1), 0);
        gb_write8(ctx, s.wNumSprites, (uint8_t)idx);
    }
    gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2 + 1), text_id);
    /* table de textes : celle de la ville + l'assistant (script Cable Club -> notre patch) */
    const uint16_t table = (uint16_t)(ram.loop + AIDE_TABLE);
    uint16_t orig = gb_read16(ctx, s.wCurMapTextPtr);
    if (orig == table) return; /* déjà redirigée (retour de combat : table intacte ?) */
    for (int i = 0; i < 2 * (text_id - 1); i++)
        gb_write8(ctx, (uint16_t)(table + i), gb_read8(ctx, (uint16_t)(orig + i)));
    const uint16_t script = (uint16_t)(table + 2 * text_id);
    gb_write16(ctx, (uint16_t)(table + 2 * (text_id - 1)), script);
    gb_write8(ctx, script, 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
    gb_write16(ctx, s.wCurMapTextPtr, table);
    fprintf(stderr, "[SOLO] Starter : l'assistant attend (badge %d)\n", stage == 2 ? 2 : 5);
}

enum AidePhase { AI_IDLE, AI_INTRO, AI_OFFER, AI_GIVING };
struct Aide {
    AidePhase phase = AI_IDLE;
    int stage = 0;
    size_t offer = 0;      /* candidat proposé */
    uint8_t party_before = 0, box_before = 0;
} g_aide;

std::vector<uint8_t> aide_offer_text(GBContext* ctx, int game, uint8_t species) {
    return TextBuilder()
        .text("Would you like")
        .line(species_name(game, ctx->rom, ctx->rom_size, species) + "?")
        .done();
}

void aide_begin(Session& ses, GBContext* ctx, const Symbols& s, int stage) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    g_npc.first_step = true;
    g_aide = Aide();
    g_aide.stage = stage;
    g_aide.phase = AI_INTRO;
    ses.step_text(TextBuilder()
                      .text("Hi, ")
                      .name(player)
                      .text("!")
                      .para("PROF.OAK saw your")
                      .line("BADGES. He wants")
                      .cont("you to raise")
                      .cont("another starter!")
                      .prompt());
}

void aide_resume(Session& ses, GBContext* ctx, int game, const Symbols& s) {
    const std::vector<uint8_t> cands = starter_candidates(ctx, s, g_aide.stage);
    const uint8_t res = ses.result();
    switch (g_aide.phase) {
        case AI_INTRO:
            g_aide.phase = AI_OFFER;
            g_aide.offer = 0;
            if (cands.empty()) break;
            ses.step_yes_no(aide_offer_text(ctx, game, cands[0]));
            return;
        case AI_OFFER: {
            if (g_aide.offer >= cands.size()) break;
            if (res != 0) { /* non : le suivant */
                if (++g_aide.offer < cands.size()) {
                    ses.step_yes_no(aide_offer_text(ctx, game, cands[g_aide.offer]));
                    return;
                }
                g_aide.phase = AI_IDLE;
                ses.step_end(TextBuilder().text("Come back if you").line("change your mind!").done());
                return;
            }
            g_aide.party_before = gb_read8(ctx, s.wPartyCount);
            g_aide.box_before = gb_read8(ctx, s.wBoxDataStart);
            if (g_aide.party_before >= PARTY_LENGTH && g_aide.box_before >= MONS_PER_BOX) {
                g_aide.phase = AI_IDLE;
                ses.step_end(TextBuilder().text("Your party and PC").line("BOX are full!").para("Make room, then").line("come back.").done());
                return;
            }
            g_aide.phase = AI_GIVING;
            ses.step_give(cands[g_aide.offer], STARTER_LEVEL);
            return;
        }
        case AI_GIVING: {
            const bool got = gb_read8(ctx, s.wPartyCount) > g_aide.party_before || gb_read8(ctx, s.wBoxDataStart) > g_aide.box_before;
            g_aide.phase = AI_IDLE;
            if (got && g_aide.offer < cands.size()) {
                const uint8_t sp = cands[g_aide.offer];
                for (int i = 0; i < 3; i++)
                    if (kStarters[i] == sp) write_choice(ctx, s, g_aide.stage, i + 1);
                set_event(ctx, s, given_event(g_aide.stage));
                set_event(ctx, s, g_aide.stage == 2 ? EV_CALL2 : EV_CALL3);
                ses.step_end(TextBuilder().text("Take good care").line("of it!").done());
            } else {
                ses.step_end(t_come_again());
            }
            return;
        }
        default: break;
    }
    g_aide.phase = AI_IDLE;
    ses.step_end(t_come_again());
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

uint16_t g_anim_end_ret = 0; /* adresse de retour du callfar PlayIntro de fin */

/* Numéro de son Gen 1 : position de l'en-tête dans SFX_Headers_1 (3 octets). */
uint8_t sound_id(const Symbols& s, SoloFar header) { return (uint8_t)((header.addr - s.SFX_Headers_1.addr) / 3); }

/* Routine d'animation en WRAM : musique d'échange, animation du jeu, puis les
 * évolutions (textes et animation d'évolution du jeu), et enfin le signal de
 * fin (callfar PlayIntro). Les données (textes text_far, surnoms) suivent le
 * code. */
std::vector<uint8_t> build_anim1(const Symbols& s, uint16_t base, const TradeAnimRequest& q, uint16_t* end_ret) {
    auto text_far = [](std::vector<uint8_t>& d, SoloFar t) {
        d.push_back(0x17); /* TX_FAR */
        d.push_back((uint8_t)(t.addr & 0xFF));
        d.push_back((uint8_t)(t.addr >> 8));
        d.push_back(t.bank);
        d.push_back(0x50); /* text_end */
    };
    std::vector<uint8_t> data;
    text_far(data, s._IsEvolvingText);
    text_far(data, s._EvolvedText);
    text_far(data, s._IntoText);
    for (const auto& ev : q.evo) data.insert(data.end(), ev.nick, ev.nick + NAME_LENGTH);
    Asm a;
    for (int pass = 0; pass < 2; pass++) {
        const uint16_t d = (uint16_t)(base + (pass ? a.b.size() : 0));
        a = Asm();
        a.call(s.GBPalNormal);
        a.call(s.LoadFontTilePatterns);
        a.call(s.LoadTextBoxTilePatterns);
        a.call(s.LoadHpBarAndStatusTilePatterns);
        /* musique de l'échange (comme le Cable Club avant l'animation) */
        a.ld_c(s.Music_SafariZone.bank);
        a.ld_a(sound_id(s, s.Music_SafariZone));
        a.call(s.PlayMusic);
        a.callfar(s.InternalClockTradeAnim, s.Bankswitch);
        for (int k = 0; k < 2; k++) {
            const auto& ev = q.evo[k];
            if (!ev.from || !ev.to) continue;
            a.ld_a(ev.from);
            a.st_a(s.wEvoOldSpecies);
            a.ld_a(ev.to);
            a.st_a(s.wEvoNewSpecies);
            a.ld_a(1);
            a.st_a(s.wForceEvolution); /* pas d'annulation avec B */
            a.ld_hl((uint16_t)(d + 15 + k * NAME_LENGTH));
            a.ld_de(s.wStringBuffer);
            a.ld_bc(NAME_LENGTH);
            a.call(s.CopyData);
            a.call(s.ClearScreen);
            a.ld_hl(d);
            a.call(s.PrintText); /* « What? KADABRA is evolving! » */
            a.ld_c(50);
            a.call(s.DelayFrames);
            a.ld_a(0xFF);
            a.st_a(s.wUpdateSpritesEnabled);
            a.call(s.ClearSprites);
            a.callfar(s.EvolveMon, s.Bankswitch);
            a.ld_hl((uint16_t)(d + 5));
            a.call(s.PrintText); /* « KADABRA evolved » */
            a.ld_a(ev.to);
            a.st_a(s.wNamedObjectIndex);
            a.call(s.GetMonName);
            a.ld_hl((uint16_t)(d + 10));
            a.call(s.PrintText_NoCreatingTextBox); /* « into ALAKAZAM! » */
            a.ld_a(sound_id(s, s.SFX_Get_Item2_1));
            a.call(s.PlaySoundWaitForCurrent);
            a.call(s.WaitForSoundToFinish);
            a.ld_c(40);
            a.call(s.DelayFrames);
        }
        a.callfar(s.PlayIntro, s.Bankswitch); /* signal de fin */
        *end_ret = (uint16_t)(base + a.b.size());
        a.call(s.DelayFrame); /* attente de la fermeture */
        a.jr(-5);
    }
    a.b.insert(a.b.end(), data.begin(), data.end());
    return a.b;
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

    if (game_gen(game) == 1 && g_hm.phase != HM_IDLE && caller_ret == ses.ram().loop_ret) {
        /* CS avec la touche A : étape suivante */
        hm_resume(ses, ctx, symbols(game));
        gb_ret(ctx);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && jessica_session() && caller_ret == ses.ram().loop_ret) {
        /* Jessica : suite du don de l'Évoli */
        jessica_resume(ses, ctx, symbols(game));
        gb_ret(ctx);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && quest_session() && caller_ret == ses.ram().loop_ret) {
        /* enquête de Céladopole : étape suivante */
        quest_resume(ses);
        gb_ret(ctx);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && g_phone.pending && caller_ret != ses.ram().loop_ret) {
        /* appel de la mère : un seul message */
        ses.install_loop();
        phone_show(ses, ctx, symbols(game));
        gb_ret(ctx);
        gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && gym1_here(ctx, game) >= 0) {
        /* revanche des arènes : la journaliste ou le champion */
        if (caller_ret == ses.ram().loop_ret) {
            gym_resume(ses, ctx, game, symbols(game));
            gb_ret(ctx);
        } else {
            ses.install_loop();
            gym_begin(ses, ctx, game, symbols(game));
            gb_ret(ctx);
            gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
        }
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && caller_ret != ses.ram().loop_ret && jessica_talking(ctx, symbols(game))) {
        /* Jessica, au labo du Prof. Chen */
        ses.install_loop();
        jessica_begin(ses, ctx, symbols(game));
        gb_ret(ctx);
        gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && caller_ret != ses.ram().loop_ret && quest_talking(ctx, game, symbols(game))) {
        /* enquête de Céladopole : l'infirmière ou le voleur */
        ses.install_loop();
        quest_begin(ses, ctx, symbols(game));
        gb_ret(ctx);
        gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && (aide_stage_here(ctx, symbols(game)) || g_aide.phase != AI_IDLE) &&
        !in_reds_house(ctx, symbols(game))) {
        /* assistant du Prof. Chen : même mécanique, autre dialogue */
        if (caller_ret == ses.ram().loop_ret) {
            aide_resume(ses, ctx, game, symbols(game));
            gb_ret(ctx);
        } else {
            ses.install_loop();
            aide_begin(ses, ctx, symbols(game), aide_stage_here(ctx, symbols(game)));
            gb_ret(ctx);
            gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
        }
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && caller_ret != ses.ram().loop_ret && aide_done_here(ctx, symbols(game))) {
        /* assistant après le don : il dit au revoir (il part quand on quitte la ville) */
        ses.install_loop();
        g_npc.first_step = true;
        ses.step_end(TextBuilder()
                         .text("Take good care of")
                         .line("your new #MON!")
                         .para("PROF.OAK will be")
                         .line("happy to hear it!")
                         .done());
        gb_ret(ctx);
        gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }
    if (game_gen(game) == 1 && in_reds_house(ctx, symbols(game))) {
        /* Marina : même mécanique que le réceptionniste, autre dialogue */
        if (caller_ret == ses.ram().loop_ret) {
            marina_resume(ses, ctx, symbols(game));
            gb_ret(ctx);
        } else {
            ses.install_loop();
            marina_begin(ses, ctx, symbols(game));
            gb_ret(ctx);
            gb_write16(ctx, (uint16_t)(entry_sp + 4), ses.ram().step);
        }
        gb_tick(ctx, 24);
        return GB_NATIVE_REPLACE_HANDLED;
    }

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

    if (g_anim_end_ret && caller_ret == g_anim_end_ret) {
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

    const std::vector<uint8_t> code = build_anim1(s, ram.loop, g_anim, &g_anim_end_ret);
    if (code.size() > MARINA_TABLE) { /* ne devrait pas arriver : sans les évolutions */
        TradeAnimRequest q = g_anim;
        q.evo[0] = q.evo[1] = TradeAnimRequest::Evo();
        write_block(ctx, ram.loop, build_anim1(s, ram.loop, q, &g_anim_end_ret));
    } else {
        write_block(ctx, ram.loop, code);
    }

    gb_ret(ctx);
    gb_write16(ctx, (uint16_t)(entry_sp + 4), ram.loop);
    gb_tick(ctx, 24);
    return GB_NATIVE_REPLACE_HANDLED;
}

extern "C" GBNativeStatus solo_map_loaded(GBNativeCall* call, int game) {
    if (game_gen(game) != 1) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    const Symbols& s = symbols(game);
    g_phone.pending = false; /* nouvelle carte : table de textes d'origine rechargée */
    g_hm.phase = HM_IDLE;
    marina_inject(ctx, s, layout(s));
    aide_inject(ctx, s, layout(s));
    gym_inject(ctx, game, s, layout(s));
    jessica_inject(ctx, s, layout(s));
    quest_reset();
    quest_inject(ctx, game, s, layout(s));
    return GB_NATIVE_STATUS_OK;
}

extern "C" GBNativeReplaceResult solo_overworld(GBNativeCall* call, int game) {
    if (game_gen(game) == 1) {
        GBContext* ctx = gb_native_context(call);
        const Symbols& s = symbols(game);
        autosave_check1(ctx, game, g_phone.pending || g_hm.phase != HM_IDLE);
        if (g_phone.pending && g_phone.kind == CALL_HM) {
            /* question de CS préparée au tour précédent mais pas affichée :
             * table de textes d'origine, la prochaine pression de A recommence */
            gb_write16(ctx, s.wCurMapTextPtr, g_phone.saved_text_ptr);
            g_phone.pending = false;
        }
        quest_test_warp(ctx, s);
        quest_apply_warp(ctx, s);
        quest_trace_pos(ctx, s);
        if (!quest_engage(ctx, game, s, layout(s))) phone_check(ctx, game, s, layout(s));
    }
    return gb_native_call_original(call);
}

/* Après IsSpriteOrSignInFrontOfPlayer (A pressé dans la boucle du monde) :
 * arbre coupable, eau ou rocher devant le joueur -> question de la CS. */
extern "C" GBNativeStatus solo_front_checked(GBNativeCall* call, int game) {
    if (game < 0 || game >= GAME_COUNT || game_gen(game) != 1) return GB_NATIVE_STATUS_OK;
    if (g_phone.pending || g_hm.phase != HM_IDLE) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    const Symbols& s = symbols(game);
    /* le joueur vient de se tourner ou un dresseur l'a vu : DisplayTextID ne
     * sera pas appelé (le jeu ignore cet appui sur A), on ne propose rien */
    if (gb_read8(ctx, s.wMiscFlags) & ((1u << BIT_TURNING) | (1u << BIT_SEEN_BY_TRAINER))) return GB_NATIVE_STATUS_OK;
    HmKind kind;
    int mon;
    if (!hm_detect(ctx, game, s, &kind, &mon)) return GB_NATIVE_STATUS_OK;
    arm_phone_text(ctx, s, layout(s));
    g_phone.kind = CALL_HM;
    g_phone.pending = true;
    g_hm.phase = HM_IDLE;
    g_hm.kind = kind;
    g_hm.mon = mon;
    gb_write8(ctx, s.hTextID, PHONE_TEXT_ID); /* la boucle du monde appelle DisplayTextID */
    fprintf(stderr, "[SOLO] CS : %s proposée\n", kind == HM_CUT ? "COUPE" : kind == HM_SURF ? "SURF" : "FORCE");
    return GB_NATIVE_STATUS_OK;
}

namespace solo {

/* Revanche gagnée (solo_gym1.cpp) : la table redonne son texte au champion
 * (elle est aussi reconstruite au retour sur la carte) ; la journaliste
 * félicitera le joueur. */
namespace {
/* --- Jessica (Rouge / Bleu / Jaune) -----------------------------------------
 * 1er événement : les 4 premières arènes battues au palier maximal -> appel de
 * la Ligue -> Jessica au labo du Prof. Chen (case 6,8), équipe niveau 50 ; si
 * on gagne, elle donne un Évoli niveau 5.
 * 2e événement : Jessica battue et les 8 arènes battues au palier 3 ou plus
 * (3 étoiles) -> nouvel appel -> revanche au labo, équipe niveau 70 ; si on
 * gagne, un second Évoli niveau 5.
 * Drapeaux libres : $7C0 / $7C1 appel et victoire (1er), $7C2 / $7C3 (2e),
 * $7C4 / $7C5 Évoli reçu (1er / 2e). */
constexpr uint8_t MAP_OAKS_LAB = 0x28, JESS_SPRITE = 0x06 /* SPRITE_COOLTRAINER_F */, JESS_X = 6, JESS_Y = 8;
constexpr int FLAG_LEAGUE_CALL = 0x7C0, FLAG_JESSICA = 0x7C1, FLAG_LEAGUE_CALL2 = 0x7C2, FLAG_JESSICA2 = 0x7C3,
              FLAG_EEVEE = 0x7C4, FLAG_EEVEE2 = 0x7C5;
constexpr uint8_t OPP_JESSICA = 200 + 0x20; /* classe COOLTRAINER_F */
constexpr uint8_t EEVEE = 0x66, EEVEE_LEVEL = 5;

enum JessPhase { JP_IDLE, JP_GIFT, JP_GIVING };
struct Jessica {
    int win_msg = 0; /* 1 : après le 1er combat (Évoli), 2 : après le 2e */
    JessPhase phase = JP_IDLE;
    uint8_t party_before = 0, box_before = 0;
} g_jess;

bool jessica_win_pending() {
    static bool test_done = false; /* tests automatisés : juste après une victoire (1 ou 2) */
    if (!test_done) {
        test_done = true;
        if (const char* e = getenv("GBSOLO_TEST_JESSWIN")) g_jess.win_msg = atoi(e);
    }
    return g_jess.win_msg != 0;
}
bool jessica_session() { return g_jess.phase != JP_IDLE; }

bool second_event(GBContext* ctx, const Symbols& s) {
    return event_set(ctx, s, FLAG_LEAGUE_CALL2) && !event_set(ctx, s, FLAG_JESSICA2);
}
/* Évoli à donner : drapeau « reçu » correspondant, 0 si aucun. */
int gift_flag(GBContext* ctx, const Symbols& s) {
    if (event_set(ctx, s, FLAG_JESSICA) && !event_set(ctx, s, FLAG_EEVEE)) return FLAG_EEVEE;
    if (event_set(ctx, s, FLAG_JESSICA2) && !event_set(ctx, s, FLAG_EEVEE2)) return FLAG_EEVEE2;
    return 0;
}
bool gift_pending(GBContext* ctx, const Symbols& s) { return gift_flag(ctx, s) != 0; }

/* Appel de la Ligue à passer : 1 (1er événement), 2 (2e), 0 sinon. */
int league_call_due(GBContext* ctx, int game, const Symbols& s) {
    if (gb_read8(ctx, s.wCurMap) == MAP_OAKS_LAB) return 0;
    if (!event_set(ctx, s, FLAG_LEAGUE_CALL)) {
        for (int g = 0; g < 4; g++)
            if (gym1_best(ctx, game, g) < GYM1_MAX_TIER) return 0;
        return 1;
    }
    if (event_set(ctx, s, FLAG_JESSICA) && !event_set(ctx, s, FLAG_LEAGUE_CALL2)) {
        for (int g = 0; g < GYM1_COUNT; g++)
            if (gym1_best(ctx, game, g) < 3) return 0;
        return 2;
    }
    return 0;
}

bool npc_is(GBContext* ctx, const Symbols& s, int i, uint8_t sprite, uint8_t x, uint8_t y) {
    return gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16)) == sprite &&
           gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 4)) == y + 4 &&
           gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 5)) == x + 4;
}
bool is_jessica(GBContext* ctx, const Symbols& s, int i) { return npc_is(ctx, s, i, JESS_SPRITE, JESS_X, JESS_Y); }

/* Jessica attend au labo : combat à faire ou Évoli à donner. */
bool jessica_waits(GBContext* ctx, const Symbols& s) {
    return (event_set(ctx, s, FLAG_LEAGUE_CALL) && !event_set(ctx, s, FLAG_JESSICA)) || gift_pending(ctx, s) ||
           second_event(ctx, s);
}

/* PNJ posé dans l'emplacement idx (case x, y ; direction de carte D0..D3). */
void place_npc_slot(GBContext* ctx, const Symbols& s, int idx, uint8_t sprite, uint8_t x, uint8_t y, uint8_t facing) {
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16), sprite);
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 4), (uint8_t)(y + 4));
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 5), (uint8_t)(x + 4));
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 6), 0xFF); /* STAY */
    /* position à l'écran (InitializeSpriteScreenPosition) : sinon celle du
     * précédent occupant de l'emplacement, le temps qu'il bouge */
    const uint8_t py = gb_read8(ctx, s.wYCoord), px = gb_read8(ctx, s.wXCoord);
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16 + 4), (uint8_t)(((y + 4 - py) << 4) - 4));
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16 + 6), (uint8_t)((x + 4 - px) << 4));
    static const uint8_t kFacing[4] = {0x0, 0x4, 0x8, 0xC}; /* D0 bas, D1 haut, D2 gauche, D3 droite */
    gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16 + 9), kFacing[facing & 3]);
    gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2), facing);
    gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2), 0);
    gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2 + 1), 0);
}

/* Après LoadMapHeader : PNJ ajouté à la carte (ou déjà là au retour d'un
 * combat), son texte redirigé vers notre script. want = il doit être là. */
int inject_npc(GBContext* ctx, const Symbols& s, const RamLayout& ram, uint8_t sprite, uint8_t x, uint8_t y,
               uint8_t facing, bool want, int hint = 0) {
    const uint8_t n = gb_read8(ctx, s.wNumSprites);
    int idx = 0;
    for (uint8_t i = 1; i <= n; i++)
        if (npc_is(ctx, s, i, sprite, x, y)) idx = i;
    /* déjà ajouté mais déplacé (dresseur venu vers nous), au retour d'un combat */
    if (!idx && hint > 0 && hint <= n && gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + hint * 16)) == sprite)
        idx = hint;
    if (!idx && !want) return 0; /* plus rien à faire : il est parti */
    uint8_t text_id = 0;
    for (uint8_t i = 1; i <= n; i++) {
        if ((int)i == idx) continue;
        const uint8_t t = gb_read8(ctx, (uint16_t)(s.wMapSpriteData + (i - 1) * 2 + 1));
        if (t > text_id) text_id = t;
    }
    for (uint8_t i = 0; i < gb_read8(ctx, s.wNumSigns); i++) {
        const uint8_t t = gb_read8(ctx, (uint16_t)(s.wSignTextIDs + i));
        if (t > text_id) text_id = t;
    }
    text_id++;
    if (text_id > 30) return 0;
    if (!idx) {
        if (n >= 15) return 0;
        idx = n + 1;
        place_npc_slot(ctx, s, idx, sprite, x, y, facing);
        gb_write8(ctx, s.wNumSprites, (uint8_t)idx);
    }
    gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2 + 1), text_id);
    /* l'assistant n'est jamais dans le labo, à Céladopole ni à la Grotte Taupiqueur.
     * Octet de script à place fixe : plusieurs PNJ peuvent être ajoutés à la carte. */
    const uint16_t table = (uint16_t)(ram.loop + AIDE_TABLE);
    const uint16_t script = (uint16_t)(table + NPC_SCRIPT);
    const uint16_t orig = gb_read16(ctx, s.wCurMapTextPtr);
    if (orig != table) {
        for (int i = 0; i < 2 * (text_id - 1); i++)
            gb_write8(ctx, (uint16_t)(table + i), gb_read8(ctx, (uint16_t)(orig + i)));
        gb_write8(ctx, script, 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
        gb_write16(ctx, s.wCurMapTextPtr, table);
    }
    gb_write16(ctx, (uint16_t)(table + 2 * (text_id - 1)), script);
    return idx;
}

void jessica_inject(GBContext* ctx, const Symbols& s, const RamLayout& ram) {
    if (gb_read8(ctx, s.wCurMap) != MAP_OAKS_LAB || !event_set(ctx, s, FLAG_LEAGUE_CALL)) return;
    inject_npc(ctx, s, ram, JESS_SPRITE, JESS_X, JESS_Y, 0xD0 /* face vers le bas */, jessica_waits(ctx, s));
}

bool jessica_talking(GBContext* ctx, const Symbols& s) {
    if (gb_read8(ctx, s.wCurMap) != MAP_OAKS_LAB || !event_set(ctx, s, FLAG_LEAGUE_CALL)) return false;
    const int who = gb_read8(ctx, s.wSpriteIndex);
    return who > 0 && is_jessica(ctx, s, who);
}

void start_jessica_battle(GBContext* ctx, const Symbols& s) {
    gb_write8(ctx, s.wCurOpponent, OPP_JESSICA);
    gb_write8(ctx, s.wEnemyMonOrTrainerClass, OPP_JESSICA);
    gb_write8(ctx, s.wTrainerNo, 1);
    gb_write8(ctx, s.wGymLeaderNo, 0);
}

void jessica_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    g_npc.first_step = true;
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    if (second_event(ctx, s)) {
        start_jessica_battle(ctx, s);
        ses.step_end(TextBuilder()
                         .text("JESSICA: You beat")
                         .line("all 8 GYMS, and")
                         .cont("at 3 stars too!")
                         .para("I've trained hard")
                         .line("since our battle.")
                         .para("This time, I")
                         .line("won't hold back!")
                         .done());
        return;
    }
    if (!event_set(ctx, s, FLAG_JESSICA)) {
        start_jessica_battle(ctx, s);
        ses.step_end(TextBuilder()
                         .text("JESSICA: So you're")
                         .line("")
                         .name(player)
                         .text("?")
                         .para("You beat 4 GYM")
                         .line("LEADERS at their")
                         .cont("full strength?")
                         .para("I can't believe a")
                         .line("nobody like you")
                         .cont("pulled that off!")
                         .para("Show me what")
                         .line("you've got!")
                         .done());
        return;
    }
    if (gift_pending(ctx, s)) { /* équipe et boîte étaient pleines */
        g_jess.phase = JP_GIFT;
        ses.step_text(TextBuilder().text("JESSICA: Here's").line("the EEVEE I").cont("promised you!").prompt());
        return;
    }
    if (event_set(ctx, s, FLAG_JESSICA2)) {
        ses.step_end(TextBuilder().text("JESSICA: Go show").line("the LEAGUE what").cont("you've got!").done());
        return;
    }
    ses.step_end(TextBuilder().text("JESSICA: You're").line("the real deal.").para("See you at the").line("#MON LEAGUE!").done());
}

/* Suite du don de l'Évoli (après step_text / step_give). */
void jessica_resume(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    switch (g_jess.phase) {
        case JP_GIFT:
            g_jess.party_before = gb_read8(ctx, s.wPartyCount);
            g_jess.box_before = gb_read8(ctx, s.wBoxDataStart);
            if (g_jess.party_before >= PARTY_LENGTH && g_jess.box_before >= MONS_PER_BOX) {
                g_jess.phase = JP_IDLE;
                ses.step_end(TextBuilder().text("Your party and PC").line("BOX are full!").para("Make room, then").line("come back to me!").done());
                return;
            }
            g_jess.phase = JP_GIVING;
            ses.step_give(EEVEE, EEVEE_LEVEL);
            return;
        case JP_GIVING: {
            const bool got = gb_read8(ctx, s.wPartyCount) > g_jess.party_before ||
                             gb_read8(ctx, s.wBoxDataStart) > g_jess.box_before;
            g_jess.phase = JP_IDLE;
            if (got) {
                if (const int f = gift_flag(ctx, s)) set_event(ctx, s, f);
                ses.step_end(TextBuilder()
                                 .text("Take good care")
                                 .line("of EEVEE!")
                                 .para("I'll be watching")
                                 .line("you, ")
                                 .name(player)
                                 .text("!")
                                 .done());
            } else {
                ses.step_end(TextBuilder().text("Come back to me").line("for your EEVEE!").done());
            }
            return;
        }
        default:
            break;
    }
    g_jess.phase = JP_IDLE;
    ses.step_end(TextBuilder().text("See you!").done());
}

/* Appels de la Ligue (what = 1 ou 2), ou mots de Jessica après sa défaite (0). */
void jessica_phone_show(Session& ses, GBContext* ctx, const Symbols& s, int what) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    g_npc.first_step = true;
    if (what == 1) {
        set_event(ctx, s, FLAG_LEAGUE_CALL);
        ses.step_end(TextBuilder()
                         .text("...Ring! Ring!")
                         .para("This is the")
                         .line("#MON LEAGUE")
                         .cont("office!")
                         .para("")
                         .name(player)
                         .text(", please")
                         .line("go to PROF.OAK's")
                         .cont("LAB right away!")
                         .para("Someone there")
                         .line("wants to meet you!")
                         .done());
        return;
    }
    if (what == 2) {
        set_event(ctx, s, FLAG_LEAGUE_CALL2);
        ses.step_end(TextBuilder()
                         .text("...Ring! Ring!")
                         .para("#MON LEAGUE")
                         .line("office again!")
                         .para("JESSICA heard you")
                         .line("beat all 8 GYMS!")
                         .para("She's waiting at")
                         .line("PROF.OAK's LAB")
                         .cont("for a rematch!")
                         .done());
        return;
    }
    const int which = g_jess.win_msg;
    g_jess.win_msg = 0;
    if (which == 2) {
        g_jess.phase = JP_GIFT;
        ses.step_text(TextBuilder()
                          .text("JESSICA: Amazing!")
                          .line("I gave it my all!")
                          .para("You're ready for")
                          .line("the LEAGUE,")
                          .cont("")
                          .name(player)
                          .text("!")
                          .para("Take another")
                          .line("EEVEE as a")
                          .cont("parting gift!")
                          .prompt());
        return;
    }
    g_jess.phase = JP_GIFT;
    ses.step_text(TextBuilder()
                      .text("JESSICA: I can't")
                      .line("believe it...")
                      .para("You really are")
                      .line("the real deal!")
                      .para("Here, take this")
                      .line("EEVEE as proof")
                      .cont("of our battle!")
                      .prompt());
}


/* --- Arc NEXUS « L'Ombre du Réseau » (Rouge / Bleu / Jaune) ----------------
 * Prologue (Céladopole) : les 8 arènes battues au palier maximal et le 2e Évoli
 * de Jessica reçu -> appel du Prof. Chen. Un individu louche attend à droite du
 * Centre Pokémon (case 44,9) et nous envoie balader. L'infirmière (texte 1 du
 * Centre redirigé) soigne l'équipe ; pendant le soin, le Pokémon le plus
 * faible disparaît : il est gardé dans <save_dir>/<id>.stolen (écrit AVANT le
 * drapeau « volé » : la sauvegarde du jeu reste la référence, un fichier sans
 * drapeau est ignoré). Confronté, l'individu se bat (Porygon 60, Pikachu 63),
 * rend le Pokémon, marmonne « VERMILION... DIGLETT's CAVE... » et s'enfuit ;
 * le Prof. Chen nous envoie à la Grotte Taupiqueur.
 *
 * Chapitre 1 (Grotte Taupiqueur) : HACKER ALPHA garde l'entrée côté Route 11
 * et nous arrête dès qu'on entre ; en entrant dans la grotte, description des
 * écrans, câbles et générateurs ; HACKER BETA nous arrête près de la sortie de
 * la Route 11 (x <= 29, y >= 28) puis s'enfuit ; un terminal caché (12,24,
 * « ACCESS DENIED » avant) contient les données des Pokémon volés, le fichier
 * PROJECT P-ZERO et la vidéo du voleur.
 *
 * Les hackers (et le voleur) ont le sprite et le portrait dessinés par
 * l'utilisateur (solo_hacker_gfx.inc) : tuiles du sprite remplacées en VRAM
 * tant qu'elles sont celles d'origine (DelayFrame), portrait après
 * _LoadTrainerPic. Sprites d'origine : MIDDLE_AGED_MAN à Céladopole (dans le
 * jeu de sprites de la ville en R/B/J, utilisé par personne d'autre), ROCKET
 * dans la grotte.
 *
 * Drapeaux libres : $7C6 appel reçu, $7C7 Pokémon volé, $7C8 voleur battu,
 * $7C9 Pokémon rendu, $7CA piste de la grotte, $7CB Alpha battu, $7CC Bêta
 * battu, $7CD grotte décrite, $7CE fichiers P-ZERO lus (fin du chapitre 1).
 *
 * Chapitre 2 (labo oublié de Carmin) : en sortant de la grotte, le Prof. Chen
 * appelle (signaux près du port). Le bâtiment sans porte en haut à droite de
 * Carmin (blocs 10-11, 0-1) reçoit une porte (bloc $37 -> $7C, case 21,3) et
 * un 10e passage vers la salle aux ordinateurs du labo de Cramois'Île
 * (CINNABAR_LAB_METRONOME_ROOM), vidée de ses scientifiques quand on y entre
 * depuis Carmin (wLastMap) ; ses sorties ramènent devant la porte. OPERATEUR
 * RESEAU (hacker) et SCIENTIFIQUE RENEGAT ; les PC (textes 3 et 4) gardent les
 * documents P-ZERO (le chercheur, le Porygon piégé dans le réseau des Centres).
 * $7CF appel de Carmin, $7D0 labo décrit, $7D1 opérateur battu, $7D2
 * scientifique battu, $7D3 documents lus (fin du chapitre 2).
 *
 * Dresseurs « à vue » (Alpha, Bêta, l'opérateur, le scientifique) : quand le
 * joueur entre dans leur zone, bulle « ! » puis ils marchent jusqu'à lui
 * (EmotionBubble et MoveSprite du jeu, lancés au retour de JoypadOverworld),
 * puis leur dialogue de défi. Les PNJ de l'arc sont suivis par leur indice. */
#include "solo_hacker_gfx.inc"
#include "solo_porygon_gfx.inc"

constexpr uint8_t MAP_CELADON_CITY = 0x06, MAP_CELADON_POKECENTER = 0x85, MAP_DIGLETT_ROUTE11 = 0x55,
                  MAP_DIGLETTS_CAVE = 0xC5, MAP_VERMILION_CITY = 0x05, MAP_FORGOTTEN_LAB = 0xA9;
/* Chapitres 3 à 5 : la Centrale, puis le Cyberespace (les deux Souterrains, entrés
 * par le portail de la Centrale : wLastMap = Centrale), et le labo du Prof. Chen. */
constexpr uint8_t MAP_POWER_PLANT = 0x53, MAP_CYBER_PATH = 0x77 /* Souterrain nord-sud */,
                  MAP_CYBER_CORE = 0x79 /* Souterrain ouest-est */, MAP_ROUTE_10 = 0x15, MAP_PALLET_TOWN = 0x00;
constexpr uint8_t OPP_GLITCH0 = 200 + 0x2B; /* classe RIVAL3 : musique du combat final */
constexpr uint8_t OPP_QUEST = 200 + 0x08;     /* classe SUPER_NERD (nom et portrait remplacés) */
constexpr uint8_t OPP_SCIENTIST = 200 + 0x1C; /* classe SCIENTIST (nom remplacé) */
constexpr uint8_t NURSE_TEXT_ID = 1;
constexpr int FLAG_OAK_CELADON = 0x7C6, FLAG_STOLEN = 0x7C7, FLAG_THIEF_BEATEN = 0x7C8, FLAG_MON_BACK = 0x7C9,
              FLAG_DIGLETT_LEAD = 0x7CA, FLAG_ALPHA_BEATEN = 0x7CB, FLAG_BETA_BEATEN = 0x7CC, FLAG_CAVE_SEEN = 0x7CD,
              FLAG_PZERO = 0x7CE, FLAG_OAK_VERMILION = 0x7CF, FLAG_LAB_SEEN = 0x7D0, FLAG_OPERATOR_BEATEN = 0x7D1,
              FLAG_SCIENTIST_BEATEN = 0x7D2, FLAG_LAB_DOCS = 0x7D3, FLAG_OAK_PLANT = 0x7D4, FLAG_PLANT_SEEN = 0x7D5,
              FLAG_VOLT_BEATEN = 0x7D6, FLAG_PIXEL_BEATEN = 0x7D7, FLAG_PROXY_BEATEN = 0x7D8,
              FLAG_GLITCH_BEATEN = 0x7D9, FLAG_PORTAL = 0x7DA, FLAG_CYBER_SEEN = 0x7DB, FLAG_FIREWALL_BEATEN = 0x7DC,
              FLAG_ANTIVIRUS_BEATEN = 0x7DD, FLAG_CORE_SEEN = 0x7DE, FLAG_CHIEF_BEATEN = 0x7DF,
              FLAG_GLITCH0_BEATEN = 0x7E0, FLAG_EPILOGUE = 0x7E1;

/* PNJ de l'arc */
enum QuestNpc {
    QN_THIEF, QN_ALPHA, QN_BETA, QN_TERMINAL, QN_OPERATOR, QN_SCIENTIST,
    QN_VOLT, QN_PIXEL, QN_PROXY, QN_GLITCH, QN_MACHINE, /* Centrale : l'un après l'autre, même emplacement */
    QN_FIREWALL, QN_ANTIVIRUS, QN_CHIEF, QN_PORYGON, QN_COUNT
};
enum NpcGfx : uint8_t { GFX_NONE, GFX_HACKER, GFX_PORYGON }; /* tuiles remplacées (ROCKET / FAIRY) */
struct QuestNpcDef {
    uint8_t map, x, y, facing;
    uint8_t gfx;
    uint8_t zx0, zy0, zx1, zy1; /* zone où il nous voit (zx1 = 0 : aucune) */
};
const QuestNpcDef kQuestNpcs[QN_COUNT] = {
    {MAP_CELADON_CITY, 44, 9, 0xD0, GFX_HACKER, 0, 0, 0, 0},       /* voleur, à droite du Centre, face vers le bas */
    {MAP_DIGLETT_ROUTE11, 4, 5, 0xD0, GFX_HACKER, 1, 5, 6, 6},     /* Alpha, devant l'échelle de la grotte */
    {MAP_DIGLETTS_CAVE, 26, 30, 0xD3, GFX_HACKER, 22, 28, 29, 33}, /* Bêta, face à droite (vers la Route 11) */
    {MAP_DIGLETTS_CAVE, 12, 24, 0xD0, GFX_NONE, 0, 0, 0, 0},       /* terminal, dans un recoin */
    {MAP_FORGOTTEN_LAB, 3, 5, 0xD0, GFX_HACKER, 1, 6, 5, 7},       /* opérateur, face à l'entrée */
    {MAP_FORGOTTEN_LAB, 6, 3, 0xD2, GFX_NONE, 1, 2, 5, 3},         /* scientifique, au fond, face à gauche */
    {MAP_POWER_PLANT, 1, 24, 0xD3, GFX_HACKER, 2, 24, 6, 25},      /* VOLT : couloir après l'entrée */
    {MAP_POWER_PLANT, 7, 19, 0xD2, GFX_HACKER, 2, 19, 6, 21},      /* PIXEL : salle de gauche */
    {MAP_POWER_PLANT, 19, 11, 0xD2, GFX_HACKER, 16, 10, 21, 11},   /* PROXY : couloir du milieu */
    {MAP_POWER_PLANT, 9, 2, 0xD0, GFX_HACKER, 6, 3, 12, 3},        /* GLITCH : passage du haut */
    {MAP_POWER_PLANT, 6, 8, 0xD0, GFX_NONE, 0, 0, 0, 0},           /* la machine, salle d'Électhor */
    {MAP_CYBER_PATH, 3, 28, 0xD0, GFX_PORYGON, 2, 29, 5, 34},      /* FIREWALL */
    {MAP_CYBER_PATH, 4, 14, 0xD0, GFX_PORYGON, 2, 15, 5, 20},      /* ANTIVIRUS */
    {MAP_CYBER_CORE, 38, 3, 0xD2, GFX_NONE, 28, 1, 37, 5},         /* chef de NEXUS (scientifique) */
    {MAP_CYBER_CORE, 44, 3, 0xD2, GFX_PORYGON, 0, 0, 0, 0},        /* PORYGON enchaîné */
};
uint8_t npc_sprite(int game, QuestNpc n) {
    switch (n) {
        case QN_THIEF: return 0x0A; /* SPRITE_MIDDLE_AGED_MAN : dans le jeu de sprites de Céladopole (R/B/J) */
        case QN_TERMINAL: return game == GAME_YELLOW ? 0x4B : 0x41; /* SPRITE_POKEDEX */
        case QN_SCIENTIST:
        case QN_CHIEF: return 0x20;                         /* SPRITE_SCIENTIST */
        case QN_MACHINE: return game == GAME_YELLOW ? 0x4B : 0x41; /* SPRITE_POKEDEX */
        case QN_FIREWALL:
        case QN_ANTIVIRUS:
        case QN_PORYGON: return 0x38;                       /* SPRITE_FAIRY, tuiles de PORYGON */
        default: return 0x18;                               /* SPRITE_ROCKET */
    }
}
/* Indice (wSpriteStateData) de chaque PNJ de l'arc sur la carte, 0 : absent.
 * Suivi par l'indice : un dresseur qui a marché vers nous n'est plus à sa case. */
uint8_t g_npc_idx[QN_COUNT] = {};
bool quest_npc_is(GBContext* ctx, int game, const Symbols& s, int i, QuestNpc n) {
    return i > 0 && g_npc_idx[n] == i && gb_read8(ctx, s.wCurMap) == kQuestNpcs[n].map &&
           gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16)) == npc_sprite(game, n);
}

/* Combats de l'arc */
enum QuestBattle {
    QB_NONE, QB_THIEF, QB_ALPHA, QB_BETA, QB_OPERATOR, QB_SCIENTIST,
    QB_VOLT, QB_PIXEL, QB_PROXY, QB_GLITCH, QB_FIREWALL, QB_ANTIVIRUS, QB_CHIEF, QB_GLITCH0
};
enum QuestPic : uint8_t { PIC_CLASS, PIC_HACKER, PIC_GLITCH }; /* portrait : celui de la classe, du hacker, brouillé */
struct QuestTeam {
    const char* name;
    int count;
    uint8_t dex[6];
    int lv[6];
    int flag;
    uint8_t opp;    /* classe du dresseur (musique, IA) */
    uint8_t pic;    /* portrait */
    bool boss;      /* musique des champions d'arène */
    bool weak_last; /* dernier Pokémon affaibli (Mewtwo « prototype raté ») */
};
const QuestTeam kQuestTeams[] = {
    {"", 0, {}, {}, 0, 0, PIC_CLASS, false, false},
    {"SHADY MAN", 2, {137, 25}, {60, 63}, FLAG_THIEF_BEATEN, OPP_QUEST, PIC_HACKER, false, false}, /* Porygon, Pikachu */
    {"HACKER ALPHA", 3, {82, 101, 137}, {61, 62, 60}, FLAG_ALPHA_BEATEN, OPP_QUEST, PIC_HACKER, false, false},
    {"HACKER BETA", 3, {26, 101, 125}, {64, 63, 64}, FLAG_BETA_BEATEN, OPP_QUEST, PIC_HACKER, false, false},
    {"NET OPERATOR", 3, {125, 82, 137}, {65, 66, 65}, FLAG_OPERATOR_BEATEN, OPP_QUEST, PIC_HACKER, false, false},
    {"RENEGADE SCI", 3, {137, 51, 65}, {67, 66, 67}, FLAG_SCIENTIST_BEATEN, OPP_SCIENTIST, PIC_CLASS, false, false},
    /* Raichu, Élektek, Électrode, Électhor */
    {"CMDR. VOLT", 4, {26, 125, 101, 145}, {68, 69, 68, 70}, FLAG_VOLT_BEATEN, OPP_QUEST, PIC_HACKER, true, false},
    /* Porygon, Alakazam, Staross, Mewtwo (clone raté) */
    {"CMDR. PIXEL", 4, {137, 65, 121, 150}, {68, 69, 69, 71}, FLAG_PIXEL_BEATEN, OPP_QUEST, PIC_HACKER, true, true},
    /* Persian, Grodoudou, Ectoplasma, Noadkoko */
    {"CMDR. PROXY", 4, {53, 40, 94, 103}, {68, 68, 69, 71}, FLAG_PROXY_BEATEN, OPP_QUEST, PIC_HACKER, true, false},
    /* Ectoplasma, Staross, Magnéton, Porygon */
    {"CMDR. GLITCH", 4, {94, 121, 82, 137}, {69, 69, 70, 72}, FLAG_GLITCH_BEATEN, OPP_QUEST, PIC_HACKER, true, false},
    /* Magnéton, Électrode, Porygon */
    {"FIREWALL", 3, {82, 101, 137}, {72, 73, 73}, FLAG_FIREWALL_BEATEN, OPP_QUEST, PIC_GLITCH, false, false},
    /* Alakazam, Staross, Porygon */
    {"ANTIVIRUS", 3, {65, 121, 137}, {74, 74, 75}, FLAG_ANTIVIRUS_BEATEN, OPP_QUEST, PIC_GLITCH, false, false},
    /* Porygon, Alakazam, Magnéton, Électhor, Ectoplasma, Mewtwo */
    {"NEXUS CHIEF", 6, {137, 65, 82, 145, 94, 150}, {78, 78, 79, 79, 80, 80}, FLAG_CHIEF_BEATEN, OPP_SCIENTIST,
     PIC_CLASS, true, false},
    /* Porygon, Magnéton, Alakazam, Électhor, Ectoplasma, Mewtwo */
    {"GLITCH-0", 6, {137, 82, 65, 145, 94, 150}, {82, 82, 83, 83, 84, 85}, FLAG_GLITCH0_BEATEN, OPP_GLITCH0,
     PIC_GLITCH, false, false},
};

/* Dialogues déclenchés tout seuls (mécanique des appels) */
enum QuestDue {
    QD_NONE, QD_OAK, QD_WIN, QD_CAVE, QD_ENGAGE, QD_OAK2, QD_LAB,
    QD_OAK3, QD_PLANT, QD_CYBER, QD_CORE, QD_EPILOGUE
};

using QuestStep = std::function<void(Session&)>;
struct Quest {
    std::deque<QuestStep> steps;  /* étapes restantes du dialogue en cours */
    QuestBattle battle = QB_NONE; /* combat de l'arc en cours */
    QuestBattle won = QB_NONE;    /* combat gagné : le vaincu parle au retour sur la carte */
    QuestDue due = QD_NONE;       /* dialogue programmé par phone_check */
    uint16_t nurse_orig = 0;      /* table de textes d'origine du Centre */
    int engaged = -1;             /* dresseur arrivé jusqu'à nous : son défi est à lancer */
    bool in_lab = false;          /* salle du labo de Cramois'Île entrée depuis Carmin */
    bool lab_exit = false;        /* sortie du labo : on ressort devant sa porte à Carmin */
    bool in_cyber = false;        /* Souterrain nord-sud entré par le portail : Cyberespace */
    bool in_core = false;         /* Souterrain ouest-est entré depuis le Cyberespace : le cœur */
    bool boss = false;            /* combat avec la musique des champions : wGymLeaderNo à remettre */
    bool epi_tried = false;       /* épilogue proposé sur cette carte (équipe et boîte pleines) */
} g_quest;

bool quest_session() { return !g_quest.steps.empty(); }
void quest_reset() {
    g_quest.engaged = -1;
    g_quest.steps.clear();
    g_quest.battle = QB_NONE; /* combat perdu : on est ressorti ailleurs */
}

void quest_resume(Session& ses) {
    if (g_quest.steps.empty()) {
        ses.step_end(TextBuilder().text("...").done());
        return;
    }
    QuestStep st = std::move(g_quest.steps.front());
    g_quest.steps.pop_front();
    st(ses);
}
/* Dernier texte du dialogue. */
void quest_end(Session& ses, const std::vector<uint8_t>& text) {
    g_quest.steps.clear();
    ses.step_end(text);
}
void hide_quest_npc(GBContext* ctx, int game, const Symbols& s, QuestNpc n);
void plant_refill(GBContext* ctx, int game, const Symbols& s, int idx);
/* Texte (à finir par prompt), écran noir ; dans le noir le PNJ n (ou personne :
 * QN_COUNT) disparaît, puis l'image revient et le dialogue continue ou finit.
 * À la Centrale, le PNJ suivant (commandant, puis la machine) prend sa place. */
void quest_text_vanish(Session& ses, GBContext* ctx, const std::vector<uint8_t>& text, QuestNpc n) {
    ses.step_text_then_black(text);
    g_quest.steps.push_front([ctx, n](Session& ses) {
        const Symbols& s = symbols(ses.game());
        if (n != QN_COUNT) {
            const int idx = g_npc_idx[n];
            hide_quest_npc(ctx, ses.game(), s, n);
            if (idx && gb_read8(ctx, s.wCurMap) == MAP_POWER_PLANT) plant_refill(ctx, ses.game(), s, idx);
        }
        const bool end = g_quest.steps.empty();
        ses.step_fade_in(end);
    });
}

void start_quest_battle(GBContext* ctx, const Symbols& s, QuestBattle b) {
    g_quest.battle = b;
    g_quest.boss = kQuestTeams[b].boss;
    gb_write8(ctx, s.wCurOpponent, kQuestTeams[b].opp);
    gb_write8(ctx, s.wEnemyMonOrTrainerClass, kQuestTeams[b].opp);
    gb_write8(ctx, s.wTrainerNo, 1);
    gb_write8(ctx, s.wGymLeaderNo, kQuestTeams[b].boss ? 1 : 0); /* 1 : musique des champions */
}

/* Téléportation à la fin du dialogue (comme le script de M. Fuji) : la boucle du
 * monde suit le warp n de la carte map ; wLastMap = carte des sorties LAST_MAP. */
/* Téléportation par script. hWarpDestinationMap est en HRAM, partagée avec le
 * moteur de texte : écrite pendant un dialogue, elle serait écrasée avant que la
 * boucle du monde ne l'utilise. On la garde donc ici et on l'écrit au prochain
 * JoypadOverworld (quest_apply_warp), juste avant le test du bit. */
struct PendingWarp { bool on = false; uint8_t map = 0, warp = 0, last = 0; };
PendingWarp g_pending_warp;
void quest_warp(GBContext*, const Symbols&, uint8_t map, uint8_t warp, uint8_t last) {
    g_pending_warp = {true, map, warp, last};
}
void quest_apply_warp(GBContext* ctx, const Symbols& s) {
    if (!g_pending_warp.on) return;
    g_pending_warp.on = false;
    gb_write8(ctx, s.hWarpDestinationMap, g_pending_warp.map);
    gb_write8(ctx, s.wDestinationWarpID, g_pending_warp.warp);
    gb_write8(ctx, s.wLastMap, g_pending_warp.last);
    gb_write8(ctx, s.wStatusFlags3, (uint8_t)(gb_read8(ctx, s.wStatusFlags3) | 0x08)); /* BIT_WARP_FROM_CUR_SCRIPT */
}

/* Le PNJ s'en va : envoyé hors de la carte (le jeu ne le dessine plus et ne le
 * heurte plus : image $FF). Son numéro de sprite reste : InitMapSprites (après
 * chaque texte) lit la planche de chaque PNJ, et un numéro 0 lui ferait copier
 * n'importe quoi en VRAM, jusque sur les tuiles de la carte. */
void hide_quest_npc(GBContext* ctx, int game, const Symbols& s, QuestNpc n) {
    const uint8_t count = gb_read8(ctx, s.wNumSprites);
    for (uint8_t i = 1; i <= count; i++) {
        if (!quest_npc_is(ctx, game, s, i, n)) continue;
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16 + 2), 0xFF); /* image cachée */
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 4), 0);    /* case (-4, -4) */
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 5), 0);
    }
}


bool npc_wanted(GBContext* ctx, const Symbols& s, QuestNpc n);
void place_npc_slot(GBContext* ctx, const Symbols& s, int idx, uint8_t sprite, uint8_t x, uint8_t y, uint8_t facing);
uint8_t npc_sprite(int game, QuestNpc n);
void plant_refill(GBContext* ctx, int game, const Symbols& s, int idx) {
    for (int n = QN_VOLT; n <= QN_MACHINE; n++) {
        if (!npc_wanted(ctx, s, (QuestNpc)n)) continue;
        for (int m = QN_VOLT; m <= QN_MACHINE; m++)
            if (g_npc_idx[m] == idx) g_npc_idx[m] = 0;
        const QuestNpcDef& d = kQuestNpcs[n];
        place_npc_slot(ctx, s, idx, npc_sprite(game, (QuestNpc)n), d.x, d.y, d.facing);
        g_npc_idx[n] = (uint8_t)idx;
        return;
    }
}

/* --- Pokémon volé : fichier à côté de la sauvegarde ------------------------ */
std::string stolen_path(int game) {
    std::string p = sav_path(game);
    if (p.size() > 4 && p.compare(p.size() - 4, 4, ".sav") == 0) p.resize(p.size() - 4);
    return p + ".stolen";
}
bool stolen_write(int game, const Mon& m) {
    const std::string p = stolen_path(game);
    FILE* f = fopen(p.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(m.data, 1, PARTYMON_LENGTH, f) == (size_t)PARTYMON_LENGTH &&
              fwrite(m.ot, 1, NAME_LENGTH, f) == (size_t)NAME_LENGTH &&
              fwrite(m.nick, 1, NAME_LENGTH, f) == (size_t)NAME_LENGTH;
    ok = fclose(f) == 0 && ok;
    fprintf(stderr, "[SOLO] Céladopole : Pokémon volé gardé dans %s (%s)\n", p.c_str(), ok ? "OK" : "ÉCHEC");
    return ok;
}
bool stolen_read(int game, Mon* m) {
    FILE* f = fopen(stolen_path(game).c_str(), "rb");
    if (!f) return false;
    *m = Mon();
    const bool ok = fread(m->data, 1, PARTYMON_LENGTH, f) == (size_t)PARTYMON_LENGTH &&
                    fread(m->ot, 1, NAME_LENGTH, f) == (size_t)NAME_LENGTH &&
                    fread(m->nick, 1, NAME_LENGTH, f) == (size_t)NAME_LENGTH;
    fclose(f);
    return ok && m->valid();
}

/* Tests automatiques : GBSOLO_TEST_WARP=carte,warp,wLastMap (décimal) téléporte
 * le joueur une fois, au premier tour de la boucle du monde. */
void quest_test_warp(GBContext* ctx, const Symbols& s) {
    /* "carte,warp,précédente[;carte,warp,précédente]" : la 2e téléportation part de la 1re carte */
    static int step = 0;
    if (step >= 2) return;
    const char* e = getenv("GBSOLO_TEST_WARP");
    int m[2] = {-1, -1}, w[2] = {0, 0}, l[2] = {0, 0};
    const int n = e ? sscanf(e, "%d,%d,%d;%d,%d,%d", &m[0], &w[0], &l[0], &m[1], &w[1], &l[1]) : 0;
    if (n < 3 || (step == 1 && (n < 6 || gb_read8(ctx, s.wCurMap) != m[0]))) {
        if (n < 6) step = 2;
        return;
    }
    fprintf(stderr, "[SOLO] test : téléportation vers la carte %d (warp %d)\n", m[step], w[step]);
    quest_warp(ctx, s, (uint8_t)m[step], (uint8_t)w[step], (uint8_t)l[step]);
    step++;
}

/* Débogage (GBSOLO_TRACE_POS=1) : chaque changement de case dans le journal. */
void quest_trace_pos(GBContext* ctx, const Symbols& s) {
    static int on = -1, last = -1;
    if (on < 0) on = getenv("GBSOLO_TRACE_POS") != nullptr;
    if (!on) return;
    const int map = gb_read8(ctx, s.wCurMap), x = gb_read8(ctx, s.wXCoord), y = gb_read8(ctx, s.wYCoord);
    const int key = map << 16 | y << 8 | x;
    if (key == last) return;
    last = key;
    fprintf(stderr, "[POS] carte %d x=%d y=%d cyber=%d coeur=%d sprites=%d\n", map, x, y, g_quest.in_cyber,
            g_quest.in_core, gb_read8(ctx, s.wNumSprites));
}

/* --- Qui est là, et quand ---------------------------------------------------- */
bool npc_wanted(GBContext* ctx, const Symbols& s, QuestNpc n) {
    switch (n) {
        case QN_THIEF: return event_set(ctx, s, FLAG_OAK_CELADON) && !event_set(ctx, s, FLAG_MON_BACK);
        case QN_ALPHA: return event_set(ctx, s, FLAG_DIGLETT_LEAD) && !event_set(ctx, s, FLAG_PZERO);
        case QN_BETA: return event_set(ctx, s, FLAG_DIGLETT_LEAD) && !event_set(ctx, s, FLAG_BETA_BEATEN);
        case QN_TERMINAL: return event_set(ctx, s, FLAG_DIGLETT_LEAD);
        case QN_OPERATOR:
        case QN_SCIENTIST: return g_quest.in_lab && !event_set(ctx, s, FLAG_LAB_DOCS);
        /* Centrale : 14 objets sur 15 places, donc un seul PNJ à la fois */
        case QN_VOLT: return event_set(ctx, s, FLAG_OAK_PLANT) && !event_set(ctx, s, FLAG_VOLT_BEATEN);
        case QN_PIXEL: return event_set(ctx, s, FLAG_VOLT_BEATEN) && !event_set(ctx, s, FLAG_PIXEL_BEATEN);
        case QN_PROXY: return event_set(ctx, s, FLAG_PIXEL_BEATEN) && !event_set(ctx, s, FLAG_PROXY_BEATEN);
        case QN_GLITCH: return event_set(ctx, s, FLAG_PROXY_BEATEN) && !event_set(ctx, s, FLAG_GLITCH_BEATEN);
        case QN_MACHINE: return event_set(ctx, s, FLAG_GLITCH_BEATEN);
        case QN_FIREWALL: return g_quest.in_cyber && !event_set(ctx, s, FLAG_FIREWALL_BEATEN);
        case QN_ANTIVIRUS: return g_quest.in_cyber && !event_set(ctx, s, FLAG_ANTIVIRUS_BEATEN);
        case QN_CHIEF:
        case QN_PORYGON: return g_quest.in_core && !event_set(ctx, s, FLAG_GLITCH0_BEATEN);
        default: return false;
    }
}
bool nurse_redirected(GBContext* ctx, const Symbols& s) {
    return event_set(ctx, s, FLAG_OAK_CELADON) && !event_set(ctx, s, FLAG_MON_BACK);
}

bool oak_celadon_due(GBContext* ctx, int game, const Symbols& s) {
    if (event_set(ctx, s, FLAG_OAK_CELADON) || !event_set(ctx, s, FLAG_EEVEE2)) return false;
    for (int g = 0; g < GYM1_COUNT; g++)
        if (gym1_best(ctx, game, g) < GYM1_MAX_TIER) return false;
    return true;
}

/* Au début d'un tour de la boucle du monde : dialogue à lancer tout seul ? */
bool quest_due(GBContext* ctx, int game, const Symbols& s) {
    g_quest.due = QD_NONE;
    const uint8_t map = gb_read8(ctx, s.wCurMap);
    const bool lead = event_set(ctx, s, FLAG_DIGLETT_LEAD);
    if (g_quest.won != QB_NONE)
        g_quest.due = QD_WIN;
    else if (g_quest.engaged >= 0)
        g_quest.due = QD_ENGAGE;
    else if (oak_celadon_due(ctx, game, s))
        g_quest.due = QD_OAK;
    else if (map == MAP_DIGLETTS_CAVE && lead && !event_set(ctx, s, FLAG_CAVE_SEEN))
        g_quest.due = QD_CAVE;
    else if (event_set(ctx, s, FLAG_PZERO) && !event_set(ctx, s, FLAG_OAK_VERMILION) && map != MAP_DIGLETTS_CAVE &&
             map != MAP_DIGLETT_ROUTE11)
        g_quest.due = QD_OAK2;
    else if (map == MAP_FORGOTTEN_LAB && g_quest.in_lab && !event_set(ctx, s, FLAG_LAB_SEEN))
        g_quest.due = QD_LAB;
    else if (event_set(ctx, s, FLAG_LAB_DOCS) && !event_set(ctx, s, FLAG_OAK_PLANT) && map != MAP_FORGOTTEN_LAB)
        g_quest.due = QD_OAK3;
    else if (map == MAP_POWER_PLANT && event_set(ctx, s, FLAG_OAK_PLANT) && !event_set(ctx, s, FLAG_PLANT_SEEN))
        g_quest.due = QD_PLANT;
    else if (map == MAP_CYBER_PATH && g_quest.in_cyber && !event_set(ctx, s, FLAG_CYBER_SEEN))
        g_quest.due = QD_CYBER;
    else if (map == MAP_CYBER_CORE && g_quest.in_core && !event_set(ctx, s, FLAG_CORE_SEEN))
        g_quest.due = QD_CORE;
    else if (map == MAP_OAKS_LAB && event_set(ctx, s, FLAG_GLITCH0_BEATEN) && !event_set(ctx, s, FLAG_EPILOGUE) &&
             !g_quest.epi_tried)
        g_quest.due = QD_EPILOGUE;
    return g_quest.due != QD_NONE;
}

/* --- Carte : PNJ ajoutés, infirmière redirigée --------------------------------- */
/* Texte id de la carte redirigé vers notre script, dans la table en WRAM
 * (partagée avec inject_npc). Faux si la table d'origine était déjà remplacée. */
bool redirect_text(GBContext* ctx, const Symbols& s, const RamLayout& ram, uint8_t id) {
    const uint16_t table = (uint16_t)(ram.loop + AIDE_TABLE);
    const uint16_t script = (uint16_t)(table + NPC_SCRIPT);
    const uint16_t orig = gb_read16(ctx, s.wCurMapTextPtr);
    if (orig == table) {
        gb_write16(ctx, (uint16_t)(table + 2 * (id - 1)), script);
        return false;
    }
    uint8_t count = 0; /* textes de la carte (PNJ et panneaux) */
    for (uint8_t i = 1; i <= gb_read8(ctx, s.wNumSprites); i++) {
        const uint8_t t = gb_read8(ctx, (uint16_t)(s.wMapSpriteData + (i - 1) * 2 + 1));
        if (t > count) count = t;
    }
    for (uint8_t i = 0; i < gb_read8(ctx, s.wNumSigns); i++) {
        const uint8_t t = gb_read8(ctx, (uint16_t)(s.wSignTextIDs + i));
        if (t > count) count = t;
    }
    if (count < id || count > 30) return false;
    for (int i = 0; i < 2 * count; i++) gb_write8(ctx, (uint16_t)(table + i), gb_read8(ctx, (uint16_t)(orig + i)));
    gb_write16(ctx, (uint16_t)(table + 2 * (id - 1)), script);
    gb_write8(ctx, script, 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
    gb_write16(ctx, s.wCurMapTextPtr, table);
    return true;
}

/* Le joueur de l'entrée côté Route 11 (objet 1) s'inquiète pendant l'arc. */
constexpr uint8_t GAMBLER_TEXT_ID = 1;
constexpr int QN_GAMBLER = QN_COUNT + 1;
constexpr int QN_LABPC = QN_COUNT + 2; /* PC du labo oublié (panneaux 3 et 4) */
bool gambler_worried(GBContext* ctx, const Symbols& s) { return event_set(ctx, s, FLAG_DIGLETT_LEAD); }

/* Labo oublié : porte et passage à Carmin, salle vidée, retour devant la porte. */
constexpr uint8_t LAB_DOOR_X = 21, LAB_DOOR_Y = 3;
constexpr uint8_t LAB_PC_TEXT1 = 3, LAB_PC_TEXT2 = 4; /* clavier et écran du PC de la salle */
bool lab_door_open(GBContext* ctx, const Symbols& s) { return event_set(ctx, s, FLAG_OAK_VERMILION); }

void lab_map_loaded(GBContext* ctx, const Symbols& s, const RamLayout& ram, uint8_t map) {
    if (map == MAP_FORGOTTEN_LAB) {
        g_quest.in_lab = lab_door_open(ctx, s) && gb_read8(ctx, s.wLastMap) == MAP_VERMILION_CITY;
        if (!g_quest.in_lab) return;
        gb_write8(ctx, s.wNumSprites, 0); /* plus de scientifiques de Cramois'Île */
        const uint8_t nw = gb_read8(ctx, s.wNumberOfWarps);
        for (uint8_t i = 0; i < nw && i < 32; i++) { /* sorties : vers Carmin */
            gb_write8(ctx, (uint16_t)(s.wWarpEntries + i * 4 + 2), 0);
            gb_write8(ctx, (uint16_t)(s.wWarpEntries + i * 4 + 3), MAP_VERMILION_CITY);
        }
        g_quest.lab_exit = true;
        return;
    }
    g_quest.in_lab = false;
    if (map != MAP_VERMILION_CITY) {
        g_quest.lab_exit = false;
        return;
    }
    if (g_quest.lab_exit) { /* devant la porte (le jeu fait ensuite le pas de sortie) */
        g_quest.lab_exit = false;
        const uint8_t w = gb_read8(ctx, s.wCurMapWidth);
        gb_write16(ctx, s.wCurrentTileBlockMapViewPointer,
                   (uint16_t)(s.wOverworldMap + 7 + w + (w + 6) * (LAB_DOOR_Y >> 1) + (LAB_DOOR_X >> 1)));
        gb_write8(ctx, s.wYCoord, LAB_DOOR_Y);
        gb_write8(ctx, s.wXCoord, LAB_DOOR_X);
        gb_write8(ctx, s.wYBlockCoord, LAB_DOOR_Y & 1);
        gb_write8(ctx, s.wXBlockCoord, LAB_DOOR_X & 1);
    }
    if (!lab_door_open(ctx, s)) return;
    const uint8_t nw = gb_read8(ctx, s.wNumberOfWarps);
    if (nw >= 32) return;
    const uint16_t e = (uint16_t)(s.wWarpEntries + nw * 4);
    gb_write8(ctx, e, LAB_DOOR_Y);
    gb_write8(ctx, (uint16_t)(e + 1), LAB_DOOR_X);
    gb_write8(ctx, (uint16_t)(e + 2), 0); /* 1re entrée de la salle */
    gb_write8(ctx, (uint16_t)(e + 3), MAP_FORGOTTEN_LAB);
    gb_write8(ctx, s.wNumberOfWarps, (uint8_t)(nw + 1));
}

/* Sorties du Cyberespace. Souterrain nord-sud : warp 0 en haut (5,4), warp 1 en
 * bas (2,41) ; ouest-est : warp 0 à l'ouest (2,5), warp 1 à l'est (47,2).
 * Entrée (y, x, warp d'arrivée, carte) ; une sortie fermée est envoyée en (0,0). */
void set_warp(GBContext* ctx, const Symbols& s, int i, uint8_t y, uint8_t x, uint8_t dest_warp, uint8_t dest_map) {
    if (i >= gb_read8(ctx, s.wNumberOfWarps)) return;
    const uint16_t e = (uint16_t)(s.wWarpEntries + i * 4);
    gb_write8(ctx, e, y);
    gb_write8(ctx, (uint16_t)(e + 1), x);
    gb_write8(ctx, (uint16_t)(e + 2), dest_warp);
    gb_write8(ctx, (uint16_t)(e + 3), dest_map);
}
bool guardians_beaten(GBContext* ctx, const Symbols& s) {
    return event_set(ctx, s, FLAG_FIREWALL_BEATEN) && event_set(ctx, s, FLAG_ANTIVIRUS_BEATEN);
}
void cyber_warps(GBContext* ctx, const Symbols& s) {
    const uint8_t map = gb_read8(ctx, s.wCurMap);
    if (map == MAP_CYBER_PATH && g_quest.in_cyber) {
        if (guardians_beaten(ctx, s)) set_warp(ctx, s, 0, 4, 5, 0, MAP_CYBER_CORE); /* vers le cœur */
        else set_warp(ctx, s, 0, 0, 0, 0, MAP_CYBER_CORE);                          /* fermé */
        set_warp(ctx, s, 1, 41, 2, 0, MAP_POWER_PLANT);                              /* retour à la Centrale */
    } else if (map == MAP_CYBER_CORE && g_quest.in_core) {
        set_warp(ctx, s, 0, 5, 2, 0, MAP_CYBER_PATH); /* retour en haut du Cyberespace */
        set_warp(ctx, s, 1, 0, 0, 0, MAP_CYBER_PATH); /* fermé */
    }
}
/* Pokémon sauvages du Cyberespace : (niveau, espèce interne) x 10, du plus courant au plus rare. */
const uint8_t kCyberWild[20] = {70, 0xAA, 68, 0x36, 68, 0x06, 70, 0x8D, 73, 0xAA,
                                71, 0x36, 72, 0x06, 72, 0x4C, 75, 0x8D, 76, 0x4C};
void cyber_map_loaded(GBContext* ctx, const Symbols& s, uint8_t map) {
    const bool via_portal = event_set(ctx, s, FLAG_PORTAL) && gb_read8(ctx, s.wLastMap) == MAP_POWER_PLANT;
    g_quest.in_cyber = map == MAP_CYBER_PATH && via_portal;
    g_quest.in_core = map == MAP_CYBER_CORE && via_portal && guardians_beaten(ctx, s);
    if (map == MAP_POWER_PLANT && gb_read8(ctx, s.wLastMap) == MAP_POWER_PLANT)
        gb_write8(ctx, s.wLastMap, MAP_ROUTE_10); /* revenu du Cyberespace : sorties vers la Route 10 */
    if (!g_quest.in_cyber && !g_quest.in_core) return;
    gb_write8(ctx, s.wNumSprites, 0);
    cyber_warps(ctx, s);
    if (g_quest.in_cyber) { /* après LoadWildData (appelé par LoadMapHeader) */
        gb_write8(ctx, s.wGrassRate, 25);
        for (int i = 0; i < 20; i++) gb_write8(ctx, (uint16_t)(s.wGrassMons + i), kCyberWild[i]);
    } else {
        gb_write8(ctx, s.wGrassRate, 0);
    }
}
bool cyber_view(GBContext* ctx, const Symbols& s) {
    const uint8_t map = gb_read8(ctx, s.wCurMap);
    return (map == MAP_CYBER_PATH && g_quest.in_cyber) || (map == MAP_CYBER_CORE && g_quest.in_core);
}
/* Après LoadGBPal (à chaque tour de la boucle du monde) : couleurs inversées dans le Cyberespace. */
void quest_gbpal(GBContext* ctx, const Symbols& s) {
    if (!cyber_view(ctx, s) || gb_read8(ctx, s.wIsInBattle)) return;
    if (gb_read8(ctx, 0xFF47) == 0xE4) gb_write8(ctx, 0xFF47, 0x1B);
}

/* Après LoadTileBlockMap : la porte du labo dans la carte de Carmin. */
void quest_block_map(GBContext* ctx, const Symbols& s) {
    if (gb_read8(ctx, s.wCurMap) != MAP_VERMILION_CITY || !lab_door_open(ctx, s)) return;
    const uint8_t w = gb_read8(ctx, s.wCurMapWidth);
    const uint16_t a = (uint16_t)(s.wOverworldMap + (LAB_DOOR_Y / 2 + 3) * (w + 6) + (LAB_DOOR_X / 2 + 3));
    if (gb_read8(ctx, a) == 0x37) gb_write8(ctx, a, 0x7C); /* mur -> mur avec porte (à droite) */
}

void quest_inject(GBContext* ctx, int game, const Symbols& s, const RamLayout& ram) {
    const uint8_t map = gb_read8(ctx, s.wCurMap);
    lab_map_loaded(ctx, s, ram, map);
    cyber_map_loaded(ctx, s, map);
    g_quest.epi_tried = false;
    if (g_quest.boss) { /* combat de boss perdu : plus de musique des champions */
        g_quest.boss = false;
        gb_write8(ctx, s.wGymLeaderNo, 0);
    }
    static int last_map = -1;
    const bool same_map = last_map == map;
    last_map = map;
    for (int n = 0; n < QN_COUNT; n++) {
        const QuestNpcDef& d = kQuestNpcs[n];
        const int hint = same_map ? g_npc_idx[n] : 0;
        g_npc_idx[n] = 0;
        if (d.map == map)
            g_npc_idx[n] = (uint8_t)inject_npc(ctx, s, ram, npc_sprite(game, (QuestNpc)n), d.x, d.y, d.facing,
                                               npc_wanted(ctx, s, (QuestNpc)n), hint);
    }
    if (map == MAP_FORGOTTEN_LAB && g_quest.in_lab) {
        redirect_text(ctx, s, ram, LAB_PC_TEXT1);
        redirect_text(ctx, s, ram, LAB_PC_TEXT2);
    }
    if (map == MAP_DIGLETT_ROUTE11 && gambler_worried(ctx, s)) redirect_text(ctx, s, ram, GAMBLER_TEXT_ID);
    if (map != MAP_CELADON_POKECENTER || !nurse_redirected(ctx, s)) return;
    const uint16_t orig = gb_read16(ctx, s.wCurMapTextPtr);
    if (redirect_text(ctx, s, ram, NURSE_TEXT_ID)) g_quest.nurse_orig = orig;
}

/* PNJ de l'arc à qui le joueur parle (QN_COUNT : l'infirmière, -1 : personne). */
int quest_talking_to(GBContext* ctx, int game, const Symbols& s) {
    const int who = gb_read8(ctx, s.wSpriteIndex);
    if (who <= 0) return -1;
    if (gb_read8(ctx, s.wCurMap) == MAP_CELADON_POKECENTER)
        return who == NURSE_TEXT_ID && nurse_redirected(ctx, s) ? QN_COUNT : -1;
    const bool our_table = gb_read16(ctx, s.wCurMapTextPtr) == (uint16_t)(layout(s).loop + AIDE_TABLE);
    if (gb_read8(ctx, s.wCurMap) == MAP_DIGLETT_ROUTE11 && who == GAMBLER_TEXT_ID && gambler_worried(ctx, s) &&
        our_table)
        return QN_GAMBLER;
    if (gb_read8(ctx, s.wCurMap) == MAP_FORGOTTEN_LAB && g_quest.in_lab && our_table &&
        (who == LAB_PC_TEXT1 || who == LAB_PC_TEXT2))
        return QN_LABPC;
    for (int n = 0; n < QN_COUNT; n++)
        if (npc_wanted(ctx, s, (QuestNpc)n) && quest_npc_is(ctx, game, s, who, (QuestNpc)n)) return n;
    /* labo oublié : l'opérateur et le scientifique restent jusqu'à la sortie,
     * même une fois les fichiers lus (sinon : textes d'origine de la carte) */
    if (gb_read8(ctx, s.wCurMap) == MAP_FORGOTTEN_LAB && g_quest.in_lab)
        for (QuestNpc n : {QN_OPERATOR, QN_SCIENTIST})
            if (quest_npc_is(ctx, game, s, who, n)) return n;
    return -1;
}
bool quest_talking(GBContext* ctx, int game, const Symbols& s) { return quest_talking_to(ctx, game, s) >= 0; }

/* --- Dresseurs à vue ------------------------------------------------------------- */
/* Prêt à nous arrêter : présent, pas encore battu, et sa scène d'arrivée vue. */
bool engage_ready(GBContext* ctx, const Symbols& s, QuestNpc n) {
    if (!npc_wanted(ctx, s, n)) return false;
    switch (n) {
        case QN_ALPHA: return !event_set(ctx, s, FLAG_ALPHA_BEATEN);
        case QN_BETA: return event_set(ctx, s, FLAG_CAVE_SEEN) && !event_set(ctx, s, FLAG_BETA_BEATEN);
        case QN_OPERATOR: return event_set(ctx, s, FLAG_LAB_SEEN) && !event_set(ctx, s, FLAG_OPERATOR_BEATEN);
        case QN_SCIENTIST: return event_set(ctx, s, FLAG_LAB_SEEN) && !event_set(ctx, s, FLAG_SCIENTIST_BEATEN);
        case QN_VOLT:
        case QN_PIXEL:
        case QN_PROXY:
        case QN_GLITCH: return event_set(ctx, s, FLAG_PLANT_SEEN); /* présent = pas encore battu */
        case QN_FIREWALL:
        case QN_ANTIVIRUS: return event_set(ctx, s, FLAG_CYBER_SEEN);
        case QN_CHIEF: return event_set(ctx, s, FLAG_CORE_SEEN) && !event_set(ctx, s, FLAG_CHIEF_BEATEN);
        default: return false;
    }
}

struct Engage {
    int npc = -1;   /* dresseur en route vers nous */
    int frames = 0; /* sécurité : marche bloquée */
} g_engage;
constexpr uint16_t ENGAGE_CODE = 0x60; /* zone de texte : libre hors dialogue */
constexpr uint16_t ENGAGE_LIST = 0xC0;

/* Direction de (fx,fy) vers (tx,ty) voisin : facing de sprite (0/4/8/C) et code de carte (D0..D3). */
void face_toward(int fx, int fy, int tx, int ty, uint8_t* sprite_facing, uint8_t* map_facing) {
    if (ty > fy) { *sprite_facing = 0x0; *map_facing = 0xD0; }
    else if (ty < fy) { *sprite_facing = 0x4; *map_facing = 0xD1; }
    else if (tx < fx) { *sprite_facing = 0x8; *map_facing = 0xD2; }
    else { *sprite_facing = 0xC; *map_facing = 0xD3; }
}

/* Appelé au début de JoypadOverworld. Vrai : la boucle d'appels attend (dresseur en marche). */
bool quest_engage(GBContext* ctx, int game, const Symbols& s, const RamLayout& ram) {
    if (g_engage.npc >= 0) {
        g_engage.frames++;
        if ((gb_read8(ctx, s.wStatusFlags5) & 1) && g_engage.frames < 600) return true;
        const int n = g_engage.npc;
        g_engage.npc = -1;
        if (gb_read8(ctx, s.wStatusFlags5) & 1) { /* bloqué en chemin : on arrête là */
            gb_write8(ctx, s.wStatusFlags5, (uint8_t)(gb_read8(ctx, s.wStatusFlags5) & ~1));
            if (g_npc_idx[n]) gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + g_npc_idx[n] * 16 + 6), 0xFF);
        }
        const int i = g_npc_idx[n];
        if (i && quest_npc_is(ctx, game, s, i, (QuestNpc)n)) {
            const int nx = gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 5)) - 4;
            const int ny = gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 4)) - 4;
            uint8_t sf, mf;
            face_toward(nx, ny, gb_read8(ctx, s.wXCoord), gb_read8(ctx, s.wYCoord), &sf, &mf);
            gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16 + 9), sf);
            gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (i - 1) * 2), mf); /* garde cette direction */
        }
        gb_write8(ctx, s.wJoyIgnore, 0);
        g_quest.engaged = n;
        return false; /* phone_check lance le défi */
    }
    if (g_phone.pending || gb_read8(ctx, s.wJoyIgnore) || gb_read8(ctx, s.wCurOpponent)) return false;
    if (gb_read8(ctx, s.wStatusFlags5) & 0x81) return false; /* déplacement scripté */
    if (quest_session() || g_quest.engaged >= 0 || g_quest.won != QB_NONE) return false;
    const uint8_t map = gb_read8(ctx, s.wCurMap);
    const int px = gb_read8(ctx, s.wXCoord), py = gb_read8(ctx, s.wYCoord);
    for (int n = 0; n < QN_COUNT; n++) {
        const QuestNpcDef& d = kQuestNpcs[n];
        if (d.map != map || !d.zx1) continue;
        if (px < d.zx0 || px > d.zx1 || py < d.zy0 || py > d.zy1) continue;
        const int i = g_npc_idx[n];
        if (!i || !quest_npc_is(ctx, game, s, i, (QuestNpc)n) || !engage_ready(ctx, s, (QuestNpc)n)) continue;
        const int nx = gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 5)) - 4;
        const int ny = gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 4)) - 4;
        const int dx = px - nx, dy = py - ny;
        if (!dx && !dy) continue;
        /* d'abord à la verticale, puis à l'horizontale ; arrêt sur la case voisine */
        int vert = (dy < 0 ? -dy : dy) - (dx == 0 ? 1 : 0);
        int horiz = (dx < 0 ? -dx : dx) - (dx != 0 ? 1 : 0);
        if (vert < 0) vert = 0;
        std::vector<uint8_t> list;
        for (int k = 0; k < vert && list.size() < 30; k++) list.push_back(dy > 0 ? 0x00 : 0x40);
        for (int k = 0; k < horiz && list.size() < 30; k++) list.push_back(dx > 0 ? 0xC0 : 0x80);
        const bool walk = !list.empty();
        list.push_back(0xFF);
        write_block(ctx, (uint16_t)(ram.loop + ENGAGE_LIST), list);
        Asm a;
        a.ld_a((uint8_t)i);
        a.st_a(s.wEmotionBubbleSpriteIndex);
        a.xor_a(); /* EXCLAMATION_BUBBLE */
        a.st_a(s.wWhichEmotionBubble);
        a.callfar(s.EmotionBubble, s.Bankswitch);
        if (walk) {
            a.ld_a((uint8_t)i);
            a.b.push_back(0xE0); /* ldh [hSpriteIndex], a */
            a.b.push_back(0x8C);
            a.ld_de((uint16_t)(ram.loop + ENGAGE_LIST));
            a.call(s.MoveSprite);
        }
        const uint16_t sp = ctx->sp;
        a.jp(gb_read16(ctx, sp));
        write_block(ctx, (uint16_t)(ram.loop + ENGAGE_CODE), a.b);
        gb_write16(ctx, sp, (uint16_t)(ram.loop + ENGAGE_CODE)); /* au retour de JoypadOverworld */
        gb_write8(ctx, s.wJoyIgnore, 0xFF);
        uint8_t sf, mf; /* le joueur se tourne vers lui */
        face_toward(px, py, nx, ny, &sf, &mf);
        if (dx && dy) face_toward(px, py, nx, py, &sf, &mf); /* il arrivera de côté */
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + 9), sf);
        g_engage.npc = n;
        g_engage.frames = 0;
        fprintf(stderr, "[SOLO] Arc NEXUS : dresseur %d nous a vus (%d pas)\n", n, (int)list.size() - 1);
        return true;
    }
    return false;
}

/* --- Graphismes du hacker ---------------------------------------------------- */
/* Après DelayFrame : tuiles du sprite des hackers, si la VRAM contient celles
 * du sprite d'origine (chargées par le jeu : carte, retour de menu ou de texte). */
void quest_frame(GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    if (!ctx->vram || !ctx->rom || gb_read8(ctx, s.wIsInBattle)) return;
    const uint8_t map = gb_read8(ctx, s.wCurMap);
    if (map != MAP_CELADON_CITY && map != MAP_DIGLETT_ROUTE11 && map != MAP_DIGLETTS_CAVE &&
        map != MAP_FORGOTTEN_LAB && map != MAP_POWER_PLANT && map != MAP_CYBER_PATH && map != MAP_CYBER_CORE)
        return;
    const uint8_t count = gb_read8(ctx, s.wNumSprites);
    for (uint8_t i = 1; i <= count && i < 16; i++) {
        const uint8_t* gfx = nullptr;
        for (int n = 0; n < QN_COUNT && !gfx; n++) {
            if (kQuestNpcs[n].gfx == GFX_NONE || !quest_npc_is(ctx, game, s, i, (QuestNpc)n)) continue;
            gfx = kQuestNpcs[n].gfx == GFX_HACKER ? kHackerSprite : kPorygonSprite;
        }
        if (!gfx) continue;
        const uint8_t slot = gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 0x0E));
        const uint8_t pic = gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16));
        if (slot < 2 || slot > 10 || pic == 0) continue;
        const size_t e = rom_offset(s.SpriteSheetPointerTable) + (size_t)(pic - 1) * 4;
        if (e + 4 > ctx->rom_size) continue;
        const uint16_t ptr = (uint16_t)(ctx->rom[e] | ctx->rom[e + 1] << 8);
        const size_t src = (size_t)ctx->rom[e + 3] * 0x4000u + (ptr - 0x4000u);
        if (ptr < 0x4000 || src + 0x180 > ctx->rom_size) continue;
        uint8_t* still = ctx->vram + (slot - 1) * 0xC0;
        if (memcmp(still, ctx->rom + src, 0xC0) == 0) memcpy(still, gfx, 0xC0);
        if (gb_read8(ctx, s.wFontLoaded) & 1) continue; /* moitié haute occupée par la police */
        uint8_t* walk = ctx->vram + 0x800 + (slot - 1) * 0xC0;
        if (memcmp(walk, ctx->rom + src + 0xC0, 0xC0) == 0) memcpy(walk, gfx + 0xC0, 0xC0);
    }
}

/* Portrait du hacker (49 tuiles en colonnes, vFrontPic). _LoadTrainerPic finit
 * par des sauts (jp) : on guette sa dernière étape, CopyVideoData vers vFrontPic
 * de 49 tuiles, pendant un combat de l'arc et hors Pokémon adverse
 * (wEnemyMonSpecies2 = classe + 200, ou 0 au retour du dresseur en fin de combat). */
uint8_t g_pic_pending = PIC_CLASS;
void quest_video_pre(GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    const uint16_t hl = (uint16_t)(ctx->h << 8 | ctx->l);
    const uint8_t sp2 = gb_read8(ctx, s.wEnemyMonSpecies2);
    g_pic_pending = PIC_CLASS;
    if (ctx->vram && hl == 0x9000 && ctx->c == 49 && g_quest.battle != QB_NONE &&
        gb_read8(ctx, s.wCurOpponent) == kQuestTeams[g_quest.battle].opp && (sp2 == 0 || sp2 >= 200))
        g_pic_pending = kQuestTeams[g_quest.battle].pic;
}
void quest_video_post(GBContext* ctx) {
    const uint8_t pic = g_pic_pending;
    g_pic_pending = PIC_CLASS;
    if (pic == PIC_CLASS) return;
    uint8_t* v = ctx->vram + 0x1000;
    memcpy(v, kHackerPic, sizeof(kHackerPic));
    if (pic != PIC_GLITCH) return;
    /* programme brouillé : tuiles inversées, décalées ou échangées, toujours les mêmes */
    for (int t = 0; t < 49; t++) {
        uint8_t* p = v + t * 16;
        const int k = (t * 5 + t / 7) % 9;
        if (k == 0 || k == 4) {
            for (int b = 0; b < 16; b++) p[b] = (uint8_t)~p[b];
        } else if (k == 2) {
            for (int b = 0; b < 16; b++) p[b] = (uint8_t)(p[b] << 3 | p[b] >> 5);
        } else if (k == 7 && t + 7 < 49) {
            uint8_t tmp[16];
            memcpy(tmp, p, 16);
            memcpy(p, v + (t + 7) * 16, 16);
            memcpy(v + (t + 7) * 16, tmp, 16);
        }
    }
}

/* --- Décors de la Grotte Taupiqueur ---------------------------------------------
 * Câbles au sol, générateurs et ordinateurs cassés (dessins : solo_cave_gfx.inc),
 * visibles dès que la piste de la grotte est connue. Après LoadCurrentMapView,
 * les tuiles des cases décorées sont remplacées dans wTileMap (l'écran que le
 * jeu recopie en VRAM, et où il lit les collisions) ; leurs motifs sont écrits
 * dans des numéros de tuiles que la carte n'utilise pas (réécrits après
 * ReloadMapData / ReloadTilesetTilePatterns, remis d'origine en quittant la grotte : la maison
 * de la Route 11 a le même jeu de tuiles). Écran : le joueur est en (8,8). */
#include "solo_cave_gfx.inc"

struct CaveDecoPos {
    uint8_t x, y, piece; /* case de la carte (16x16) */
};
const CaveDecoPos kCaveDecos[] = {
    /* sortie Route 11 : générateur, câble jusqu'à un ordinateur cassé près de BETA */
    {37, 33, DECO_GEN}, {36, 33, DECO_H}, {35, 33, DECO_H}, {34, 33, DECO_UR}, {34, 32, DECO_V},
    {34, 31, DECO_DL}, {33, 31, DECO_H}, {32, 31, DECO_H}, {31, 31, DECO_H}, {30, 31, DECO_H},
    {29, 31, DECO_H}, {28, 31, DECO_H}, {27, 31, DECO_H}, {26, 31, DECO_SPARK}, {25, 31, DECO_PC},
    /* le recoin du terminal */
    {13, 24, DECO_PC}, {12, 25, DECO_MESS},
    /* plus haut, côté Route 2 */
    {9, 14, DECO_GEN}, {8, 14, DECO_H}, {7, 14, DECO_H}, {6, 14, DECO_SPARK},
};
bool g_cave_tiles = false; /* motifs des décors en VRAM */
constexpr uint8_t CAVE_FLOOR_TILE = 0x20; /* sol de la grotte, sous chaque décor */

bool cave_deco_on(GBContext* ctx, const Symbols& s) {
    return gb_read8(ctx, s.wCurMap) == MAP_DIGLETTS_CAVE && event_set(ctx, s, FLAG_DIGLETT_LEAD);
}
void cave_write_tiles(GBContext* ctx) {
    if (!ctx->vram) return;
    for (size_t k = 0; k < sizeof(kCaveDecoTileIds); k++)
        memcpy(ctx->vram + 0x1000 + kCaveDecoTileIds[k] * 16, kCaveDecoTiles + k * 16, 16);
    g_cave_tiles = true;
}
/* Motifs d'origine du jeu de tuiles chargé (wTilesetBank:wTilesetGfxPtr). */
void cave_restore_tiles(GBContext* ctx, const Symbols& s) {
    g_cave_tiles = false;
    if (!ctx->vram || !ctx->rom) return;
    const uint16_t ptr = gb_read16(ctx, s.wTilesetGfxPtr);
    if (ptr < 0x4000 || ptr >= 0x8000) return;
    const size_t base = (size_t)gb_read8(ctx, s.wTilesetBank) * 0x4000u + (ptr - 0x4000u);
    for (size_t k = 0; k < sizeof(kCaveDecoTileIds); k++) {
        const size_t src = base + kCaveDecoTileIds[k] * 16u;
        if (src + 16 <= ctx->rom_size) memcpy(ctx->vram + 0x1000 + kCaveDecoTileIds[k] * 16, ctx->rom + src, 16);
    }
}

void quest_map_view(GBContext* ctx, const Symbols& s) {
    if (!cave_deco_on(ctx, s)) {
        if (g_cave_tiles) cave_restore_tiles(ctx, s);
        return;
    }
    cave_write_tiles(ctx);
    /* En marche, AdvancePlayerSprite redessine la vue au 1er pas (wWalkCounter = 7)
     * mais ne met wXCoord/wYCoord à jour qu'à la fin du pas : on ajoute le pas. */
    int px = gb_read8(ctx, s.wXCoord), py = gb_read8(ctx, s.wYCoord);
    if (gb_read8(ctx, s.wWalkCounter) == 7) {
        py += (int8_t)gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + 3)); /* YStepVector du joueur */
        px += (int8_t)gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + 5)); /* XStepVector */
    }
    const int ox = 2 * px - 8, oy = 2 * py - 8;
    for (const CaveDecoPos& d : kCaveDecos)
        for (int k = 0; k < 4; k++) {
            const int tx = 2 * d.x + (k & 1) - ox, ty = 2 * d.y + (k >> 1) - oy;
            if (tx < 0 || tx >= 20 || ty < 0 || ty >= 18) continue;
            /* uniquement sur le sol nu (tuile 0x20) : un décor mal placé ne
             * doit jamais rendre un rocher franchissable */
            const uint16_t at = (uint16_t)(s.wTileMap + ty * 20 + tx);
            if (gb_read8(ctx, at) == CAVE_FLOOR_TILE) gb_write8(ctx, at, kCaveDecoQuads[d.piece][k]);
        }
}
/* Les bords de l'estrade de la grotte sont des paires de tuiles interdites
 * (sol 0x20 / sol bas 0x05, CheckForTilePairCollisions). Sous un câble, la tuile
 * en bas à gauche n'est plus 0x20 : on rend 0x20 au test, le temps de l'appel. */
bool cave_deco_floor(uint8_t t) {
    for (int k = 0; k < DECO_GEN; k++)
        if (kCaveDecoQuads[k][2] == t) return true;
    return false;
}
int g_pair_saved = -1; /* tuile sous le joueur remise après le test */
void quest_pair_check(GBContext* ctx, const Symbols& s, bool post) {
    const uint16_t under = (uint16_t)(s.wTileMap + 9 * 20 + 8);
    if (post) {
        if (g_pair_saved >= 0) gb_write8(ctx, under, (uint8_t)g_pair_saved);
        g_pair_saved = -1;
        return;
    }
    g_pair_saved = -1;
    if (!cave_deco_on(ctx, s)) return;
    const uint8_t t = gb_read8(ctx, under);
    if (cave_deco_floor(t)) {
        g_pair_saved = t;
        gb_write8(ctx, under, CAVE_FLOOR_TILE);
    }
    if (cave_deco_floor(gb_read8(ctx, s.wTileInFrontOfPlayer))) gb_write8(ctx, s.wTileInFrontOfPlayer, CAVE_FLOOR_TILE);
}
/* Après GetTileAndCoordsInFrontOfPlayer (appelé dans CheckForJumpingAndTilePairCollisions,
 * qui enchaîne sans appel sur CheckForTilePairCollisions2) : la case devant, vue comme du sol. */
void quest_front_tile(GBContext* ctx, const Symbols& s) {
    if (cave_deco_on(ctx, s) && cave_deco_floor(gb_read8(ctx, s.wTileInFrontOfPlayer)))
        gb_write8(ctx, s.wTileInFrontOfPlayer, CAVE_FLOOR_TILE);
}

void quest_tileset_loaded(GBContext* ctx, const Symbols& s) {
    if (cave_deco_on(ctx, s)) cave_write_tiles(ctx);
    else g_cave_tiles = false; /* jeu de tuiles rechargé en entier */
}

/* --- L'infirmière : soin, puis le Pokémon le plus faible disparaît --------- */
void nurse_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    if (event_set(ctx, s, FLAG_STOLEN)) {
        quest_end(ses, TextBuilder()
                           .text("Oh no, oh no...")
                           .line("I'm so sorry!")
                           .para("Your #MON is")
                           .line("still missing!")
                           .para("That stranger who")
                           .line("lurks outside...")
                           .cont("It must be him!")
                           .para("Please, get your")
                           .line("#MON back!")
                           .done());
        return;
    }
    if (party_count(ctx, s) < 2) {
        quest_end(ses, TextBuilder()
                           .text("Welcome to our")
                           .line("#MON CENTER!")
                           .para("I'm sorry, our")
                           .line("healing machine")
                           .cont("is acting strange")
                           .cont("today...")
                           .para("Please come back")
                           .line("later!")
                           .done());
        return;
    }
    const int game = ses.game();
    ses.step_text(TextBuilder()
                      .text("Welcome to our")
                      .line("#MON CENTER!")
                      .para("Oh, you're")
                      .line("")
                      .name(player)
                      .text("?")
                      .cont("PROF.OAK said")
                      .cont("you'd come.")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("Our healing")
                          .line("machine has been")
                          .cont("acting strange")
                          .cont("lately...")
                          .para("I really don't")
                          .line("understand what's")
                          .cont("going on.")
                          .para("Let me try to")
                          .line("heal your #MON!")
                          .prompt());
    });
    /* le soin, par les routines du Centre (soin, animation, musique de la carte) */
    g_quest.steps.push_back([&s](Session& ses) {
        Asm a;
        ses.begin_step(a, TextBuilder().text("OK. I'll need").line("your #MON.").done());
        a.ld_hl(ses.ram().text);
        a.call(s.PrintText);
        a.callfar(s.HealParty, s.Bankswitch);
        a.callfar(s.AnimateHealingMachine, s.Bankswitch);
        a.xor_a();
        a.st_a(s.wAudioFadeOutControl);
        a.ld_a_mem(s.wAudioSavedROMBank);
        a.st_a(s.wAudioROMBank);
        a.ld_a_mem(s.wMapMusicSoundID);
        a.st_a(s.wLastMusicSoundID);
        a.st_a(s.wNewSoundID);
        a.call(s.PlaySound);
        a.jp(ses.ram().loop);
        ses.step_code(a);
    });
    /* une Poké Ball disparaît : le plus faible de l'équipe */
    g_quest.steps.push_back([ctx, &s, game](Session& ses) {
        const int n = party_count(ctx, s);
        int weakest = n - 1;
        for (int i = n - 1; i >= 0; i--)
            if (gb_read8(ctx, (uint16_t)(s.wPartyMons + i * PARTYMON_LENGTH + MON_LEVEL)) <
                gb_read8(ctx, (uint16_t)(s.wPartyMons + weakest * PARTYMON_LENGTH + MON_LEVEL)))
                weakest = i;
        const Mon m = read_party_mon(ctx, s, weakest);
        if (n < 2 || !stolen_write(game, m)) {
            quest_end(ses, TextBuilder()
                               .text("Thank you for")
                               .line("waiting.")
                               .para("We hope to see")
                               .line("you again!")
                               .done());
            return;
        }
        set_event(ctx, s, FLAG_STOLEN); /* elle reste paniquée jusqu'au retour du Pokémon */
        ses.step_remove_then_text(weakest, TextBuilder()
                                               .text("...Huh?!")
                                               .para("")
                                               .name(m.nick)
                                               .text("'s")
                                               .line("# BALL vanished")
                                               .cont("from the machine!")
                                               .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("Oh no! I'm so,")
                          .line("so sorry!")
                          .para("I don't know what")
                          .line("happened...")
                          .para("Here are the rest")
                          .line("of your #MON.")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        quest_end(ses, TextBuilder()
                           .text("Come to think of")
                           .line("it...")
                           .para("A strange person")
                           .line("has been hanging")
                           .cont("around outside")
                           .cont("for a few days.")
                           .para("Could it be...?")
                           .done());
    });
}

/* --- Le voleur de Céladopole ------------------------------------------------- */
/* Voleur battu : il rend le Pokémon, marmonne, s'enfuit ; appel du Prof. Chen. */
void thief_give_back(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    const int game = ses.game();
    Mon m;
    const bool have = stolen_read(game, &m);
    if (have) {
        if (party_count(ctx, s) < PARTY_LENGTH) {
            add_to_party(ctx, game, s, m);
        } else if (gb_read8(ctx, s.wBoxDataStart) < MONS_PER_BOX) {
            add_to_box(ctx, game, s, m);
        } else {
            quest_end(ses, TextBuilder()
                               .text("SHADY MAN: Tch!")
                               .para("Your party and")
                               .line("your BOX are full!")
                               .para("Make some room,")
                               .line("then come back!")
                               .done());
            return;
        }
    }
    set_event(ctx, s, FLAG_MON_BACK);
    remove(stolen_path(game).c_str());
    fprintf(stderr, "[SOLO] Céladopole : Pokémon rendu (%s)\n", have ? "OK" : "fichier absent");
    TextBuilder t;
    t.text("SHADY MAN: Ugh...").line("Fine! Take it!");
    if (have) t.para("").name(player).text(" got").line("").name(m.nick).text(" back!");
    ses.step_text(t.prompt());
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("SHADY MAN: ...")
                          .para("...VERMILION...")
                          .para("...DIGLETT's")
                          .line("CAVE...")
                          .prompt());
    });
    g_quest.steps.push_back([ctx](Session& ses) {
        quest_text_vanish(ses, ctx, TextBuilder().text("The SHADY MAN").line("ran away!").prompt(), QN_THIEF);
    });
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        uint8_t player[NAME_LENGTH];
        read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
        ses.step_text(TextBuilder()
                          .text("...Ring! Ring!")
                          .para("PROF.OAK: ")
                          .name(player)
                          .text("!")
                          .line("I heard what")
                          .cont("happened!")
                          .para("That man must use")
                          .line("PORYGON to hack")
                          .cont("the #MON")
                          .cont("CENTER's system!")
                          .para("That's how he")
                          .line("stole your")
                          .cont("#MON!")
                          .prompt());
    });
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        set_event(ctx, s, FLAG_DIGLETT_LEAD);
        quest_end(ses, TextBuilder()
                           .text("He mumbled about")
                           .line("DIGLETT's CAVE?")
                           .para("Then go and")
                           .line("search DIGLETT's")
                           .cont("CAVE!")
                           .para("Be careful!")
                           .para("...Click!")
                           .done());
    });
}

void thief_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    if (!event_set(ctx, s, FLAG_STOLEN)) {
        quest_end(ses, TextBuilder()
                           .text("Hey! What are you")
                           .line("looking at?")
                           .para("Get lost, kid!")
                           .done());
        return;
    }
    if (event_set(ctx, s, FLAG_THIEF_BEATEN)) { /* Pokémon pas encore rendu (pas de place) */
        thief_give_back(ses, ctx, s);
        return;
    }
    ses.step_text(TextBuilder()
                      .text("...!")
                      .para("How did you figure")
                      .line("out it was me?!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_THIEF);
        quest_end(ses, TextBuilder()
                           .text("Heh! You'll never")
                           .line("see that #MON")
                           .cont("again!")
                           .done());
    });
}

/* --- Chapitre 1 : la Grotte Taupiqueur ----------------------------------------- */
void alpha_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("HACKER ALPHA:")
                      .line("Hey! Stop right")
                      .cont("there!")
                      .para("This cave is")
                      .line("off-limits!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_ALPHA);
        quest_end(ses, TextBuilder()
                           .text("You're the kid who")
                           .line("beat our agent in")
                           .cont("CELADON?")
                           .para("Our network will")
                           .line("crush you!")
                           .done());
    });
}

void cave_description(Session& ses) {
    quest_end(ses, TextBuilder()
                       .text("What's this...?")
                       .para("Broken screens")
                       .line("and cables run")
                       .cont("along the rock")
                       .cont("walls!")
                       .para("Generators hum,")
                       .line("powered by")
                       .cont("MAGNEMITE and")
                       .cont("MAGNETON!")
                       .done());
}

void beta_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("HACKER BETA: Halt!")
                      .para("How did you get")
                      .line("past ALPHA?!")
                      .para("Nobody gets near")
                      .line("our server room!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_BETA);
        quest_end(ses, TextBuilder()
                           .text("Initiating")
                           .line("defense protocol!")
                           .done());
    });
}

/* --- Chapitre 2 : le labo oublié de Carmin ------------------------------------ */
void oak_vermilion_call(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    set_event(ctx, s, FLAG_OAK_VERMILION);
    fprintf(stderr, "[SOLO] Arc NEXUS : chapitre 2 (labo oublié de Carmin)\n");
    quest_end(ses, TextBuilder()
                       .text("...Ring! Ring!")
                       .para("PROF.OAK: ")
                       .name(player)
                       .text("!")
                       .line("That P-ZERO file")
                       .cont("you found...")
                       .para("I've picked up")
                       .line("strange signals")
                       .cont("in VERMILION,")
                       .cont("near the port!")
                       .para("An old warehouse")
                       .line("that was sealed")
                       .cont("for years...")
                       .para("Its door is open")
                       .line("again. Please be")
                       .cont("careful!")
                       .para("...Click!")
                       .done());
}

void lab_description(Session& ses) {
    quest_end(ses, TextBuilder()
                       .text("What is this")
                       .line("place...?")
                       .para("Old machines hum")
                       .line("in the dark.")
                       .para("Someone has been")
                       .line("working here")
                       .cont("in secret!")
                       .done());
}

void operator_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("NET OPERATOR:")
                      .line("Intruder alert!")
                      .para("You've been")
                      .line("tracking us since")
                      .cont("CELADON, huh?")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_OPERATOR);
        quest_end(ses, TextBuilder()
                           .text("Connection")
                           .line("established...")
                           .para("Prepare to be")
                           .line("disconnected!")
                           .done());
    });
}

void scientist_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("SCIENTIST: So you")
                      .line("made it this far.")
                      .para("These files are")
                      .line("not for children!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_SCIENTIST);
        quest_end(ses, TextBuilder()
                           .text("I won't let you")
                           .line("ruin his work!")
                           .done());
    });
}

/* Les PC de la salle : les documents P-ZERO, une fois les deux gardiens battus. */
void lab_pc_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    if (!event_set(ctx, s, FLAG_OPERATOR_BEATEN) || !event_set(ctx, s, FLAG_SCIENTIST_BEATEN)) {
        quest_end(ses, TextBuilder()
                           .text("The PC is on.")
                           .para("LOGIN REQUIRED.")
                           .line("ACCESS DENIED.")
                           .done());
        return;
    }
    if (event_set(ctx, s, FLAG_LAB_DOCS)) {
        quest_end(ses, TextBuilder()
                           .text("PROJECT P-ZERO")
                           .line("logs. Nothing")
                           .cont("new...")
                           .done());
        return;
    }
    ses.step_text(TextBuilder()
                      .text("PROJECT P-ZERO")
                      .line("Research log 01")
                      .para("A young")
                      .line("researcher wanted")
                      .cont("to heal #MON")
                      .cont("from afar...")
                      .para("...through the PC")
                      .line("transfer system")
                      .cont("of every #MON")
                      .cont("CENTER!")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("Research log 07")
                          .para("Test failed.")
                          .para("A PORYGON was")
                          .line("sent into the")
                          .cont("network...")
                          .para("It never came")
                          .line("back out.")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("Research log 13")
                          .para("PORYGON is still")
                          .line("alive, trapped in")
                          .cont("the network of")
                          .cont("every #MON")
                          .cont("CENTER!")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("Last log")
                          .para("The researcher")
                          .line("became obsessed...")
                          .para("...and now leads")
                          .line("the hackers!")
                          .prompt());
    });
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        set_event(ctx, s, FLAG_LAB_DOCS);
        fprintf(stderr, "[SOLO] Arc NEXUS : chapitre 2 terminé (documents P-ZERO)\n");
        quest_end(ses, TextBuilder()
                           .text("There's a note:")
                           .para("NEXT: POWER PLANT")
                           .done());
    });
}

/* --- Chapitre 3 : NEXUS à la Centrale ---------------------------------------------- */
void oak_plant_call(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    set_event(ctx, s, FLAG_OAK_PLANT);
    fprintf(stderr, "[SOLO] Arc NEXUS : chapitre 3 (Centrale)\n");
    quest_end(ses, TextBuilder()
                       .text("...Ring! Ring!")
                       .para("PROF.OAK: ")
                       .name(player)
                       .text("!")
                       .line("The POWER PLANT")
                       .cont("on ROUTE 10...")
                       .para("It was shut down")
                       .line("years ago, but it")
                       .cont("is draining huge")
                       .cont("amounts of power!")
                       .para("The hackers call")
                       .line("themselves NEXUS.")
                       .para("That must be")
                       .line("their base!")
                       .para("Please, be very")
                       .line("careful!")
                       .para("...Click!")
                       .done());
}

void plant_description(Session& ses) {
    ses.step_text(TextBuilder()
                      .text("The POWER PLANT")
                      .line("is humming again!")
                      .para("Cables run along")
                      .line("every wall...")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        quest_end(ses, TextBuilder()
                           .text("LOUDSPEAKER:")
                           .line("Intruder alert!")
                           .para("We are NEXUS!")
                           .line("We will free all")
                           .cont("digital #MON")
                           .cont("from humans!")
                           .para("Commanders! Stop")
                           .line("that kid!")
                           .done());
    });
}

void volt_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("VOLT: So you're")
                      .line("the brat who beat")
                      .cont("our hackers!")
                      .para("I'm VOLT, one of")
                      .line("NEXUS's four")
                      .cont("commanders!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_VOLT);
        quest_end(ses, TextBuilder()
                           .text("Feel the power")
                           .line("of this PLANT!")
                           .done());
    });
}
void pixel_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("PIXEL: Every")
                      .line("#MON in a PC is")
                      .cont("a prisoner of")
                      .cont("data!")
                      .para("Let me show you")
                      .line("our prototype:")
                      .cont("a cloned #MON!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_PIXEL);
        quest_end(ses, TextBuilder()
                           .text("Rendering your")
                           .line("defeat...")
                           .done());
    });
}
void proxy_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("PROXY: I route")
                      .line("all of NEXUS's")
                      .cont("traffic.")
                      .para("And your")
                      .line("connection ends")
                      .cont("right here!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_PROXY);
        quest_end(ses, TextBuilder()
                           .text("Request denied!")
                           .done());
    });
}
void glitch_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("GLITCH: Heh heh...")
                      .line("I'm the bug in")
                      .cont("the system!")
                      .para("Nobody gets near")
                      .line("the boss's")
                      .cont("machine!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_GLITCH);
        quest_end(ses, TextBuilder()
                           .text("Let's crash")
                           .line("together!")
                           .done());
    });
}

/* La machine : quatre commandants battus, puis le portail vers le Cyberespace. */
void machine_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    if (event_set(ctx, s, FLAG_GLITCH0_BEATEN)) {
        quest_end(ses, TextBuilder()
                           .text("The machine is")
                           .line("silent now.")
                           .done());
        return;
    }
    if (event_set(ctx, s, FLAG_PORTAL)) {
        ses.step_text(TextBuilder()
                          .text("The portal is")
                          .line("still flickering!")
                          .para("PORYGON is still")
                          .line("trapped inside...")
                          .prompt());
    } else {
        ses.step_text(TextBuilder()
                          .text("A huge machine,")
                          .line("wired to every")
                          .cont("generator...")
                          .para("???: So you made")
                          .line("it this far.")
                          .prompt());
        g_quest.steps.push_back([](Session& ses) {
            ses.step_text(TextBuilder()
                              .text("A man in a lab")
                              .line("coat steps out of")
                              .cont("the shadows!")
                              .para("NEXUS CHIEF: I am")
                              .line("the leader of")
                              .cont("NEXUS.")
                              .prompt());
        });
        g_quest.steps.push_back([](Session& ses) {
            ses.step_text(TextBuilder()
                              .text("Years ago, I sent")
                              .line("my PORYGON into")
                              .cont("the network...")
                              .para("It never came")
                              .line("back. This")
                              .cont("machine will")
                              .cont("free it!")
                              .prompt());
        });
        g_quest.steps.push_back([](Session& ses) {
            ses.step_text(TextBuilder()
                              .text("The machine whirs")
                              .line("louder and")
                              .cont("louder...")
                              .para("CHIEF: What?!")
                              .line("The portal is")
                              .cont("unstable!")
                              .prompt());
        });
    }
    g_quest.steps.push_back([ctx](Session& ses) { /* téléportation à la fermeture du texte */
        const Symbols& s = symbols(ses.game());
        set_event(ctx, s, FLAG_PORTAL);
        fputs("[SOLO] Arc NEXUS : chapitre 4 (Cyberespace)\n", stderr);
        quest_warp(ctx, s, MAP_CYBER_PATH, 1, MAP_POWER_PLANT);
        quest_end(ses, TextBuilder()
                           .text("A blinding light!")
                           .para("You were pulled")
                           .line("into the portal!")
                           .done());
    });
}

/* --- Chapitre 4 : le Cyberespace ------------------------------------------------------ */
void cyber_description(Session& ses) {
    ses.step_text(TextBuilder()
                      .text("Where is this...?")
                      .para("Lines of light")
                      .line("stretch into the")
                      .cont("distance...")
                      .para("This is the")
                      .line("network itself!")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        quest_end(ses, TextBuilder()
                           .text("CHIEF's VOICE:")
                           .line("PORYGON is at the")
                           .cont("core of the")
                           .cont("network!")
                           .para("Its guardians")
                           .line("won't let you")
                           .cont("through, kid!")
                           .done());
    });
}
void firewall_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("FIREWALL:")
                      .line("INTRUDER")
                      .cont("DETECTED.")
                      .para("ACCESS DENIED.")
                      .line("BLOCKING ALL")
                      .cont("PORTS.")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_FIREWALL);
        quest_end(ses, TextBuilder()
                           .text("COUNTERMEASURES")
                           .line("ENGAGED.")
                           .done());
    });
}
void antivirus_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("ANTIVIRUS:")
                      .line("SCANNING...")
                      .para("THREAT FOUND.")
                      .line("STARTING")
                      .cont("QUARANTINE.")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_ANTIVIRUS);
        quest_end(ses, TextBuilder()
                           .text("DELETING THREAT.")
                           .done());
    });
}

/* --- Chapitre 5 : la Vérité, au cœur du réseau ------------------------------------ */
void core_description(Session& ses) {
    quest_end(ses, TextBuilder()
                       .text("At the end of the")
                       .line("light...")
                       .para("A PORYGON, bound")
                       .line("by chains of red")
                       .cont("data!")
                       .done());
}
void chief_challenge(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("CHIEF: You came")
                      .line("all the way here?")
                      .para("PORYGON is mine")
                      .line("to save!")
                      .cont("Stand aside!")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_CHIEF);
        quest_end(ses, TextBuilder()
                           .text("Behold the power")
                           .line("I built!")
                           .done());
    });
}
void glitch0_battle(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("WARNING.")
                      .line("SECURITY BREACH.")
                      .para("GLITCH-0: I AM")
                      .line("THE GUARDIAN OF")
                      .cont("THIS NETWORK.")
                      .prompt());
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        start_quest_battle(ctx, s, QB_GLITCH0);
        quest_end(ses, TextBuilder()
                           .text("ALL INTRUDERS")
                           .line("WILL BE DELETED.")
                           .done());
    });
}
void chief_truth(Session& ses, GBContext* ctx, const Symbols& s) {
    ses.step_text(TextBuilder()
                      .text("CHIEF: I lost...?")
                      .para("Look at the")
                      .line("chains... They're")
                      .cont("even stronger!")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("Every hack...")
                          .line("Every stolen")
                          .cont("#MON...")
                          .para("They only made")
                          .line("its prison")
                          .cont("stronger!")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("PORYGON is held")
                          .line("by an old test")
                          .cont("program...")
                          .para("...MY program.")
                          .line("I built its cage")
                          .cont("myself...")
                          .para("The CHIEF falls")
                          .line("to his knees...")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("CHIEF: Wait...")
                          .line("That signal...")
                          .para("GLITCH-0! My old")
                          .line("security AI...")
                          .cont("It has gone")
                          .cont("rogue!")
                          .prompt());
    });
    g_quest.steps.push_back([ctx, &s](Session& ses) { glitch0_battle(ses, ctx, s); });
}
void glitch0_won(Session& ses, GBContext* ctx) {
    ses.step_text(TextBuilder()
                      .text("GLITCH-0: SYSTEM")
                      .line("FAILURE...")
                      .cont("SHUTTING DOWN...")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("The chains around")
                          .line("PORYGON vanished!")
                          .para("PORYGON slowly")
                          .line("floats toward")
                          .cont("you...")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("CHIEF: ...")
                          .line("Thank you.")
                          .para("I'll shut the")
                          .line("network down for")
                          .cont("good.")
                          .para("Take care of it")
                          .line("for me, kid.")
                          .prompt());
    });
    g_quest.steps.push_back([ctx](Session& ses) {
        const Symbols& s = symbols(ses.game());
        hide_quest_npc(ctx, ses.game(), s, QN_CHIEF);
        hide_quest_npc(ctx, ses.game(), s, QN_PORYGON);
        gb_write8(ctx, s.wStatusFlags7, (uint8_t)(gb_read8(ctx, s.wStatusFlags7) & ~0x02)); /* musique */
        fputs("[SOLO] Arc NEXUS : GLITCH-0 battu, épilogue au labo\n", stderr);
        quest_warp(ctx, s, MAP_OAKS_LAB, 0, MAP_PALLET_TOWN);
        quest_end(ses, TextBuilder()
                           .text("The network fades")
                           .line("into light...")
                           .done());
    });
}

/* --- Épilogue : au labo du Prof. Chen, PORYGON choisit le joueur ------------------ */
constexpr uint8_t PORYGON_SPECIES = 0xAA, PORYGON_LEVEL = 70;
struct Epilogue {
    int party_before = 0, box_before = 0;
} g_epi;
/* PORYGON unique : Triplattaque, Soin, Ultralaser, Adaptation ; DV 10 partout
 * (chromatique une fois transféré en 2e génération) et stats recalculées. */
void customize_porygon(GBContext* ctx, const Symbols& s, uint16_t mon, bool party) {
    static const uint8_t kMoves[4] = {0xA1, 0x69, 0x3F, 0xA0};
    static const uint8_t kPP[4] = {10, 20, 5, 30};
    for (int k = 0; k < 4; k++) {
        gb_write8(ctx, (uint16_t)(mon + 8 + k), kMoves[k]);
        gb_write8(ctx, (uint16_t)(mon + 29 + k), kPP[k]);
    }
    gb_write8(ctx, (uint16_t)(mon + 27), 0xAA); /* Attaque 10, Défense 10 */
    gb_write8(ctx, (uint16_t)(mon + 28), 0xAA); /* Vitesse 10, Spécial 10 (PV : 0) */
    if (!party) return;
    /* niveau 70, sans expérience de stats : PV 171, Att 103, Déf 117, Vit 75, Spé 124 */
    static const uint16_t kStats[5] = {171, 103, 117, 75, 124};
    gb_write8(ctx, (uint16_t)(mon + 1), kStats[0] >> 8);
    gb_write8(ctx, (uint16_t)(mon + 2), kStats[0] & 0xFF);
    for (int k = 0; k < 5; k++) {
        gb_write8(ctx, (uint16_t)(mon + 34 + 2 * k), (uint8_t)(kStats[k] >> 8));
        gb_write8(ctx, (uint16_t)(mon + 35 + 2 * k), (uint8_t)(kStats[k] & 0xFF));
    }
}
void epilogue_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    g_quest.epi_tried = true;
    ses.step_text(TextBuilder()
                      .text("PROF.OAK: ")
                      .name(player)
                      .text("!")
                      .line("You're back!")
                      .para("And this #MON")
                      .line("came with you...")
                      .cont("A PORYGON?")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("Incredible...")
                          .para("This PORYGON")
                          .line("refuses to go")
                          .cont("back into the")
                          .cont("network.")
                          .para("It seems it has")
                          .line("chosen you.")
                          .prompt());
    });
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        g_epi.party_before = gb_read8(ctx, s.wPartyCount);
        g_epi.box_before = gb_read8(ctx, s.wBoxDataStart);
        if (g_epi.party_before >= PARTY_LENGTH && g_epi.box_before >= MONS_PER_BOX) {
            quest_end(ses, TextBuilder()
                               .text("Oh! Your party and")
                               .line("your BOX are full!")
                               .para("Make some room,")
                               .line("then come back!")
                               .done());
            return;
        }
        ses.step_text(TextBuilder().text("PORYGON jumped").line("into a # BALL!").prompt());
        g_quest.steps.push_back([](Session& ses) { ses.step_give(PORYGON_SPECIES, PORYGON_LEVEL); });
        g_quest.steps.push_back([ctx, &s](Session& ses) {
            const int pc = gb_read8(ctx, s.wPartyCount), bc = gb_read8(ctx, s.wBoxDataStart);
            if (pc > g_epi.party_before)
                customize_porygon(ctx, s, (uint16_t)(s.wPartyMons + (pc - 1) * PARTYMON_LENGTH), true);
            else if (bc > g_epi.box_before)
                customize_porygon(ctx, s, (uint16_t)(s.wBoxMons + (bc - 1) * BOXMON_LENGTH), false);
            else {
                quest_end(ses, TextBuilder().text("...").done());
                return;
            }
            set_event(ctx, s, FLAG_EPILOGUE);
            fprintf(stderr, "[SOLO] Arc NEXUS : terminé, PORYGON niv. 70 donné\n");
            quest_end(ses, TextBuilder()
                               .text("PORYGON was freed")
                               .line("from the network!")
                               .para("PROF.OAK: Take")
                               .line("good care of it,")
                               .cont("won't you?")
                               .done());
        });
    });
}

/* Le vaincu parle au retour sur la carte. */
void quest_win_show(Session& ses, GBContext* ctx, const Symbols& s, QuestBattle b) {
    const int game = ses.game();
    switch (b) {
        case QB_VOLT:
            ses.step_text(TextBuilder()
                              .text("VOLT: My circuits")
                              .line("are fried?!")
                              .para("PIXEL won't go")
                              .line("easy on you!")
                              .prompt());
            g_quest.steps.push_back([ctx](Session& ses) {
                quest_text_vanish(ses, ctx, TextBuilder().text("VOLT ran off!").prompt(), QN_VOLT);
            });
            return;
        case QB_PIXEL:
            ses.step_text(TextBuilder()
                              .text("PIXEL: My")
                              .line("prototype... a")
                              .cont("failed clone")
                              .cont("after all.")
                              .para("PROXY is waiting")
                              .line("for you ahead!")
                              .prompt());
            g_quest.steps.push_back([ctx](Session& ses) {
                quest_text_vanish(ses, ctx, TextBuilder().text("PIXEL ran off!").prompt(), QN_PIXEL);
            });
            return;
        case QB_PROXY:
            ses.step_text(TextBuilder()
                              .text("PROXY: Request...")
                              .line("timed out...")
                              .para("GLITCH guards the")
                              .line("boss's machine!")
                              .prompt());
            g_quest.steps.push_back([ctx](Session& ses) {
                quest_text_vanish(ses, ctx, TextBuilder().text("PROXY ran off!").prompt(), QN_PROXY);
            });
            return;
        case QB_GLITCH:
            ses.step_text(TextBuilder()
                              .text("GLITCH: Fatal")
                              .line("error?!")
                              .para("Fine... Go see the")
                              .line("machine. The boss")
                              .cont("is waiting.")
                              .prompt());
            g_quest.steps.push_back([ctx](Session& ses) {
                quest_text_vanish(ses, ctx, TextBuilder().text("GLITCH ran off!").prompt(), QN_GLITCH);
            });
            g_quest.steps.push_back([](Session& ses) {
                quest_end(ses, TextBuilder()
                                   .text("A loud hum comes")
                                   .line("from the room")
                                   .cont("with the bird")
                                   .cont("statue...")
                                   .done());
            });
            return;
        case QB_FIREWALL:
        case QB_ANTIVIRUS: {
            const QuestNpc n = b == QB_FIREWALL ? QN_FIREWALL : QN_ANTIVIRUS;
            ses.step_text(b == QB_FIREWALL ? TextBuilder()
                                                 .text("FIREWALL: PORT")
                                                 .line("OPEN... CONNECTION")
                                                 .cont("LOST...")
                                                 .prompt()
                                           : TextBuilder()
                                                 .text("ANTIVIRUS: SCAN")
                                                 .line("FAILED... SELF-")
                                                 .cont("DELETING...")
                                                 .prompt());
            g_quest.steps.push_back([ctx, n](Session& ses) {
                quest_text_vanish(ses, ctx, TextBuilder().text("It dissolved into").line("data!").prompt(), n);
            });
            if (guardians_beaten(ctx, s)) {
                cyber_warps(ctx, s);
                g_quest.steps.push_back([](Session& ses) {
                    quest_end(ses, TextBuilder()
                                       .text("The path to the")
                                       .line("core is open!")
                                       .done());
                });
            }
            return;
        }
        case QB_CHIEF: chief_truth(ses, ctx, s); return;
        case QB_GLITCH0: glitch0_won(ses, ctx); return;
        default: break;
    }
    if (b == QB_THIEF) {
        thief_give_back(ses, ctx, s);
        return;
    }
    if (b == QB_OPERATOR) {
        quest_end(ses, TextBuilder()
                           .text("NET OPERATOR:")
                           .line("My connection...")
                           .cont("lost?!")
                           .para("The doc will")
                           .line("stop you!")
                           .done());
        return;
    }
    if (b == QB_SCIENTIST) {
        quest_end(ses, TextBuilder()
                           .text("SCIENTIST: ...")
                           .para("He only wanted")
                           .line("to help #MON...")
                           .para("Read the files.")
                           .line("You'll see.")
                           .done());
        return;
    }
    if (b == QB_ALPHA) {
        quest_end(ses, TextBuilder()
                           .text("HACKER ALPHA:")
                           .line("Impossible! My")
                           .cont("data... corrupted!")
                           .para("Hmph! Go ahead.")
                           .line("You'll never get")
                           .cont("past BETA!")
                           .done());
        return;
    }
    ses.step_text(TextBuilder()
                      .text("HACKER BETA: Our")
                      .line("firewall...")
                      .cont("broken?!")
                      .para("I have to warn")
                      .line("the boss!")
                      .prompt());
    g_quest.steps.push_back([ctx](Session& ses) {
        quest_text_vanish(ses, ctx, TextBuilder().text("HACKER BETA").line("ran away!").prompt(), QN_BETA);
    });
    g_quest.steps.push_back([](Session& ses) {
        quest_end(ses, TextBuilder()
                           .text("A faint glow comes")
                           .line("from a hidden")
                           .cont("nook of the cave.")
                           .done());
    });
}

/* Le terminal caché : données volées, PROJECT P-ZERO, vidéo du voleur. */
void terminal_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    if (!event_set(ctx, s, FLAG_ALPHA_BEATEN) || !event_set(ctx, s, FLAG_BETA_BEATEN)) {
        quest_end(ses, TextBuilder()
                           .text("A hidden terminal!")
                           .para("The screen says:")
                           .line("ACCESS DENIED.")
                           .done());
        return;
    }
    if (event_set(ctx, s, FLAG_PZERO)) {
        quest_end(ses, TextBuilder()
                           .text("The screen shows")
                           .line("the PROJECT P-ZERO")
                           .cont("file...")
                           .para("Nothing more can")
                           .line("be read.")
                           .done());
        return;
    }
    ses.step_text(TextBuilder()
                      .text("A secret terminal")
                      .line("in the rock!")
                      .para("It holds data on")
                      .line("dozens of #MON")
                      .cont("stolen all across")
                      .cont("KANTO!")
                      .prompt());
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("One file is named:")
                          .para("PROJECT P-ZERO")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("...!")
                          .para("A video starts on")
                          .line("the screen!")
                          .para("It's the man from")
                          .line("CELADON!")
                          .prompt());
    });
    g_quest.steps.push_back([](Session& ses) {
        ses.step_text(TextBuilder()
                          .text("If you're watching")
                          .line("this, you've gone")
                          .cont("further than")
                          .cont("anyone else.")
                          .prompt());
    });
    g_quest.steps.push_back([ctx, &s](Session& ses) {
        set_event(ctx, s, FLAG_PZERO);
        fprintf(stderr, "[SOLO] Arc NEXUS : chapitre 1 terminé (P-ZERO)\n");
        quest_end(ses, TextBuilder()
                           .text("But you still")
                           .line("don't understand")
                           .cont("what's really")
                           .cont("going on.")
                           .para("...The video cut")
                           .line("out!")
                           .done());
    });
}

void quest_begin(Session& ses, GBContext* ctx, const Symbols& s) {
    g_npc.first_step = true;
    g_quest.steps.clear();
    switch (quest_talking_to(ctx, ses.game(), s)) {
        case QN_COUNT: nurse_begin(ses, ctx, s); return;
        case QN_THIEF: thief_begin(ses, ctx, s); return;
        case QN_ALPHA:
            if (!event_set(ctx, s, FLAG_ALPHA_BEATEN)) {
                alpha_challenge(ses, ctx, s);
            } else {
                quest_end(ses, TextBuilder()
                                   .text("HACKER ALPHA:").line("Grr...")
                                   .para("The boss will hear")
                                   .line("about this!")
                                   .done());
            }
            return;
        case QN_BETA: beta_challenge(ses, ctx, s); return;
        case QN_TERMINAL: terminal_begin(ses, ctx, s); return;
        case QN_OPERATOR:
            if (!event_set(ctx, s, FLAG_OPERATOR_BEATEN)) operator_challenge(ses, ctx, s);
            else quest_end(ses, TextBuilder().text("NET OPERATOR:").line("Signal lost...").done());
            return;
        case QN_SCIENTIST:
            if (!event_set(ctx, s, FLAG_SCIENTIST_BEATEN)) scientist_challenge(ses, ctx, s);
            else
                quest_end(ses, TextBuilder()
                                   .text("SCIENTIST:")
                                   .line("Read the files.")
                                   .cont("You'll understand.")
                                   .done());
            return;
        case QN_LABPC: lab_pc_begin(ses, ctx, s); return;
        case QN_VOLT: volt_challenge(ses, ctx, s); return;
        case QN_PIXEL: pixel_challenge(ses, ctx, s); return;
        case QN_PROXY: proxy_challenge(ses, ctx, s); return;
        case QN_GLITCH: glitch_challenge(ses, ctx, s); return;
        case QN_MACHINE: machine_begin(ses, ctx, s); return;
        case QN_FIREWALL: firewall_challenge(ses, ctx, s); return;
        case QN_ANTIVIRUS: antivirus_challenge(ses, ctx, s); return;
        case QN_CHIEF:
            if (!event_set(ctx, s, FLAG_CHIEF_BEATEN)) chief_challenge(ses, ctx, s);
            else glitch0_battle(ses, ctx, s); /* revanche après une défaite contre GLITCH-0 */
            return;
        case QN_PORYGON:
            if (event_set(ctx, s, FLAG_CHIEF_BEATEN)) {
                glitch0_battle(ses, ctx, s);
            } else {
                quest_end(ses, TextBuilder()
                                   .text("PORYGON is bound")
                                   .line("by chains of")
                                   .cont("data...")
                                   .para("It looks at you")
                                   .line("in silence.")
                                   .done());
            }
            return;
        case QN_GAMBLER:
            quest_end(ses, TextBuilder()
                               .text("Oh my...")
                               .line("Those people...")
                               .para("Whatever they're")
                               .line("up to, it can't")
                               .cont("be good.")
                               .para("Be careful out")
                               .line("there, kid...")
                               .done());
            return;
        default: quest_end(ses, TextBuilder().text("...").done()); return;
    }
}

/* Dialogue lancé par phone_check (appel, vaincu, hackers qui nous arrêtent). */
void quest_phone_show(Session& ses, GBContext* ctx, const Symbols& s) {
    g_npc.first_step = true;
    g_quest.steps.clear();
    const QuestDue due = g_quest.due;
    g_quest.due = QD_NONE;
    switch (due) {
        case QD_WIN: {
            const QuestBattle b = g_quest.won;
            g_quest.won = QB_NONE;
            quest_win_show(ses, ctx, s, b);
            return;
        }
        case QD_ENGAGE: {
            const int n = g_quest.engaged;
            g_quest.engaged = -1;
            switch (n) {
                case QN_ALPHA: alpha_challenge(ses, ctx, s); return;
                case QN_BETA: beta_challenge(ses, ctx, s); return;
                case QN_OPERATOR: operator_challenge(ses, ctx, s); return;
                case QN_SCIENTIST: scientist_challenge(ses, ctx, s); return;
                case QN_VOLT: volt_challenge(ses, ctx, s); return;
                case QN_PIXEL: pixel_challenge(ses, ctx, s); return;
                case QN_PROXY: proxy_challenge(ses, ctx, s); return;
                case QN_GLITCH: glitch_challenge(ses, ctx, s); return;
                case QN_FIREWALL: firewall_challenge(ses, ctx, s); return;
                case QN_ANTIVIRUS: antivirus_challenge(ses, ctx, s); return;
                case QN_CHIEF: chief_challenge(ses, ctx, s); return;
                default: quest_end(ses, TextBuilder().text("...").done()); return;
            }
        }
        case QD_CAVE:
            set_event(ctx, s, FLAG_CAVE_SEEN);
            cave_description(ses);
            return;
        case QD_OAK2: oak_vermilion_call(ses, ctx, s); return;
        case QD_LAB:
            set_event(ctx, s, FLAG_LAB_SEEN);
            lab_description(ses);
            return;
        case QD_OAK3: oak_plant_call(ses, ctx, s); return;
        case QD_PLANT:
            set_event(ctx, s, FLAG_PLANT_SEEN);
            plant_description(ses);
            return;
        case QD_CYBER:
            set_event(ctx, s, FLAG_CYBER_SEEN);
            cyber_description(ses);
            return;
        case QD_CORE:
            set_event(ctx, s, FLAG_CORE_SEEN);
            core_description(ses);
            return;
        case QD_EPILOGUE: epilogue_begin(ses, ctx, s); return;
        case QD_OAK: break;
        default: quest_end(ses, TextBuilder().text("...").done()); return;
    }
    uint8_t player[NAME_LENGTH];
    read_block(ctx, s.wPlayerName, player, NAME_LENGTH);
    set_event(ctx, s, FLAG_OAK_CELADON);
    quest_end(ses, TextBuilder()
                       .text("...Ring! Ring!")
                       .para("PROF.OAK: Hello,")
                       .line("")
                       .name(player)
                       .text("!")
                       .para("Something odd")
                       .line("happened at the")
                       .cont("CELADON #MON")
                       .cont("CENTER.")
                       .para("Could you go and")
                       .line("look into it?")
                       .para("...Click!")
                       .done());
}

}  // namespace
}  // namespace solo

namespace solo {
/* Combat contre Jessica (solo_gym1.cpp : équipe et victoire). */
bool jessica_battle(GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    return game_gen(game) == 1 && gb_read8(ctx, s.wCurMap) == MAP_OAKS_LAB &&
           gb_read8(ctx, s.wCurOpponent) == OPP_JESSICA;
}
int jessica_level(GBContext* ctx, int game) { return second_event(ctx, symbols(game)) ? 70 : 50; }
void jessica_won(GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    if (second_event(ctx, s)) {
        set_event(ctx, s, FLAG_JESSICA2);
        g_jess.win_msg = 2;
    } else {
        set_event(ctx, s, FLAG_JESSICA);
        g_jess.win_msg = 1;
    }
}

/* Combats de l'arc NEXUS (solo_gym1.cpp : ReadTrainer et victoire). */
void custom_team_dex(GBContext* ctx, int game, const uint8_t* dex, const int* lv, int count, const char* name);
bool quest_battle_team(GBContext* ctx, int game) {
    if (game_gen(game) != 1 || g_quest.battle == QB_NONE ||
        gb_read8(ctx, symbols(game).wCurOpponent) != kQuestTeams[g_quest.battle].opp)
        return false;
    const QuestTeam& t = kQuestTeams[g_quest.battle];
    custom_team_dex(ctx, game, t.dex, t.lv, t.count, t.name);
    if (t.weak_last) { /* clone raté : stats aux trois quarts */
        const Symbols& s = symbols(game);
        const uint16_t m = (uint16_t)(s.wEnemyMons + (t.count - 1) * PARTYMON_LENGTH);
        static const int kOff[6] = {1, 34, 36, 38, 40, 42}; /* PV, PV max, Att, Déf, Vit, Spé */
        for (int k = 0; k < 6; k++) {
            const uint16_t a = (uint16_t)(m + kOff[k]);
            const int v = (gb_read8(ctx, a) << 8 | gb_read8(ctx, (uint16_t)(a + 1))) * 3 / 4;
            gb_write8(ctx, a, (uint8_t)(v >> 8));
            gb_write8(ctx, (uint16_t)(a + 1), (uint8_t)(v & 0xFF));
        }
    }
    return true;
}
bool quest_battle_won(GBContext* ctx, int game) {
    if (game_gen(game) != 1 || g_quest.battle == QB_NONE ||
        gb_read8(ctx, symbols(game).wCurOpponent) != kQuestTeams[g_quest.battle].opp)
        return false;
    const Symbols& s = symbols(game);
    set_event(ctx, s, kQuestTeams[g_quest.battle].flag);
    if (g_quest.boss) gb_write8(ctx, s.wGymLeaderNo, 0);
    g_quest.boss = false;
    if (g_quest.battle == QB_GLITCH0) /* classe RIVAL3 : le jeu coupe la musique de la carte */
        gb_write8(ctx, s.wStatusFlags7, (uint8_t)(gb_read8(ctx, s.wStatusFlags7) & ~0x02));
    g_quest.won = g_quest.battle;
    g_quest.battle = QB_NONE;
    return true;
}
void quest_frame_hook(GBContext* ctx, int game) {
    if (game >= 0 && game < GAME_COUNT && game_gen(game) == 1) quest_frame(ctx, game);
}
void quest_map_view_hook(GBContext* ctx, int game) {
    if (game >= 0 && game < GAME_COUNT && game_gen(game) == 1) quest_map_view(ctx, symbols(game));
}
void quest_block_map_hook(GBContext* ctx, int game) {
    if (game >= 0 && game < GAME_COUNT && game_gen(game) == 1) quest_block_map(ctx, symbols(game));
}
void quest_pair_hook(GBContext* ctx, int game, bool post) {
    if (game >= 0 && game < GAME_COUNT && game_gen(game) == 1) quest_pair_check(ctx, symbols(game), post);
}
void quest_front_hook(GBContext* ctx, int game) {
    if (game >= 0 && game < GAME_COUNT && game_gen(game) == 1) quest_front_tile(ctx, symbols(game));
}
void quest_gbpal_hook(GBContext* ctx, int game) {
    if (game >= 0 && game < GAME_COUNT && game_gen(game) == 1) quest_gbpal(ctx, symbols(game));
}
void quest_tileset_hook(GBContext* ctx, int game) {
    if (game >= 0 && game < GAME_COUNT && game_gen(game) == 1) quest_tileset_loaded(ctx, symbols(game));
}
void quest_video_hook(GBContext* ctx, int game, bool post) {
    if (game < 0 || game >= GAME_COUNT || game_gen(game) != 1) return;
    if (post) quest_video_post(ctx);
    else quest_video_pre(ctx, game);
}

void gym1_leader_beaten_in_rematch(GBContext* ctx, int game, int g, int tier) {
    const Symbols& s = symbols(game);
    if (g != GYM_VIRIDIAN) gym_route_leader(ctx, s, layout(s), g, false); /* Giovanni : reste chez nous */
    g_gym.won_gym = g;
    g_gym.won_tier = gym1_best(ctx, game, g);
    if (tier >= GYM1_MAX_TIER) g_gym.win_msg = g; /* le champion parle au retour sur la carte */
}

}  // namespace solo

/* Gen 1 : avant / après CopyVideoData -> portrait du hacker en combat. */
extern "C" GBNativeStatus solo_video_pre(GBNativeCall* call, int game) {
    solo::quest_video_hook(gb_native_context(call), game, false);
    return GB_NATIVE_STATUS_OK;
}
extern "C" GBNativeStatus solo_video_post(GBNativeCall* call, int game) {
    solo::quest_video_hook(gb_native_context(call), game, true);
    return GB_NATIVE_STATUS_OK;
}

/* Gen 1 : après LoadCurrentMapView / ReloadMapData / ReloadTilesetTilePatterns -> décors de la grotte. */
extern "C" GBNativeStatus solo_map_view(GBNativeCall* call, int game) {
    solo::quest_map_view_hook(gb_native_context(call), game);
    return GB_NATIVE_STATUS_OK;
}
/* Gen 1 : autour de CheckForJumpingAndTilePairCollisions / CheckForTilePairCollisions2 -> bords de l'estrade sous les câbles. */
extern "C" GBNativeStatus solo_pair_pre(GBNativeCall* call, int game) {
    solo::quest_pair_hook(gb_native_context(call), game, false);
    return GB_NATIVE_STATUS_OK;
}
extern "C" GBNativeStatus solo_pair_post(GBNativeCall* call, int game) {
    solo::quest_pair_hook(gb_native_context(call), game, true);
    return GB_NATIVE_STATUS_OK;
}
extern "C" GBNativeStatus solo_front_tile(GBNativeCall* call, int game) {
    solo::quest_front_hook(gb_native_context(call), game);
    return GB_NATIVE_STATUS_OK;
}
/* Gen 1 : après LoadGBPal -> couleurs du Cyberespace. */
extern "C" GBNativeStatus solo_gbpal(GBNativeCall* call, int game) {
    solo::quest_gbpal_hook(gb_native_context(call), game);
    return GB_NATIVE_STATUS_OK;
}
/* Gen 1 : après LoadTileBlockMap -> porte du labo oublié à Carmin. */
extern "C" GBNativeStatus solo_block_map(GBNativeCall* call, int game) {
    solo::quest_block_map_hook(gb_native_context(call), game);
    return GB_NATIVE_STATUS_OK;
}
extern "C" GBNativeStatus solo_tileset_loaded(GBNativeCall* call, int game) {
    solo::quest_tileset_hook(gb_native_context(call), game);
    return GB_NATIVE_STATUS_OK;
}
