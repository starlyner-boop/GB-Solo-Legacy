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

enum PhoneKind { CALL_MOM, CALL_STARTER2, CALL_STARTER3, CALL_HM, CALL_GYMWIN, CALL_LEAGUE, CALL_LEAGUE2, CALL_JESSWIN };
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

void phone_check(GBContext* ctx, int game, const Symbols& s, const RamLayout& ram) {
    if (g_phone.pending) return;
    if (gb_read8(ctx, s.wJoyIgnore) || gb_read8(ctx, s.wCurOpponent)) return;
    if (gb_read8(ctx, s.wStatusFlags5) & 0x80) return; /* déplacement scripté */
    if (gym_pending_win() >= 0) {
        g_phone.kind = CALL_GYMWIN;
    } else if (jessica_win_pending()) {
        g_phone.kind = CALL_JESSWIN;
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
        phone_check(ctx, game, s, layout(s));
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

bool is_jessica(GBContext* ctx, const Symbols& s, int i) {
    return gb_read8(ctx, (uint16_t)(s.wSpriteStateData1 + i * 16)) == JESS_SPRITE &&
           gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 4)) == JESS_Y + 4 &&
           gb_read8(ctx, (uint16_t)(s.wSpriteStateData2 + i * 16 + 5)) == JESS_X + 4;
}

/* Jessica attend au labo : combat à faire ou Évoli à donner. */
bool jessica_waits(GBContext* ctx, const Symbols& s) {
    return (event_set(ctx, s, FLAG_LEAGUE_CALL) && !event_set(ctx, s, FLAG_JESSICA)) || gift_pending(ctx, s) ||
           second_event(ctx, s);
}

/* Après LoadMapHeader : Jessica dans le labo (ou déjà là au retour du combat). */
void jessica_inject(GBContext* ctx, const Symbols& s, const RamLayout& ram) {
    if (gb_read8(ctx, s.wCurMap) != MAP_OAKS_LAB || !event_set(ctx, s, FLAG_LEAGUE_CALL)) return;
    const uint8_t n = gb_read8(ctx, s.wNumSprites);
    int idx = 0;
    for (uint8_t i = 1; i <= n; i++)
        if (is_jessica(ctx, s, i)) idx = i;
    if (!idx && !jessica_waits(ctx, s)) return; /* plus rien à faire : elle est partie */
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
    if (text_id > 30) return;
    if (!idx) {
        if (n >= 15) return;
        idx = n + 1;
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData1 + idx * 16), JESS_SPRITE);
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 4), (uint8_t)(JESS_Y + 4));
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 5), (uint8_t)(JESS_X + 4));
        gb_write8(ctx, (uint16_t)(s.wSpriteStateData2 + idx * 16 + 6), 0xFF); /* STAY */
        gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2), 0xD0);   /* face vers le bas */
        gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2), 0);
        gb_write8(ctx, (uint16_t)(s.wMapSpriteExtraData + (idx - 1) * 2 + 1), 0);
        gb_write8(ctx, s.wNumSprites, (uint8_t)idx);
    }
    gb_write8(ctx, (uint16_t)(s.wMapSpriteData + (idx - 1) * 2 + 1), text_id);
    const uint16_t table = (uint16_t)(ram.loop + AIDE_TABLE); /* l'assistant n'est jamais dans le labo */
    const uint16_t orig = gb_read16(ctx, s.wCurMapTextPtr);
    if (orig == table) return;
    for (int i = 0; i < 2 * (text_id - 1); i++)
        gb_write8(ctx, (uint16_t)(table + i), gb_read8(ctx, (uint16_t)(orig + i)));
    const uint16_t script = (uint16_t)(table + 2 * text_id);
    gb_write16(ctx, (uint16_t)(table + 2 * (text_id - 1)), script);
    gb_write8(ctx, script, 0xF6); /* TX_SCRIPT_CABLE_CLUB_RECEPTIONIST */
    gb_write16(ctx, s.wCurMapTextPtr, table);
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

void gym1_leader_beaten_in_rematch(GBContext* ctx, int game, int g, int tier) {
    const Symbols& s = symbols(game);
    if (g != GYM_VIRIDIAN) gym_route_leader(ctx, s, layout(s), g, false); /* Giovanni : reste chez nous */
    g_gym.won_gym = g;
    g_gym.won_tier = gym1_best(ctx, game, g);
    if (tier >= GYM1_MAX_TIER) g_gym.win_msg = g; /* le champion parle au retour sur la carte */
}

}  // namespace solo
