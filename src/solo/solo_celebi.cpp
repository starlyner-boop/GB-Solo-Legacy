/*
 * GB Solo Legacy — Celebi en cadeau après la Ligue Pokémon (Or, Argent, Cristal).
 *
 * Équivalent Gen 2 de Marina et Mew (Gen 1), avec un autre PNJ :
 *   1. Une fois la Ligue battue (EVENT_BEAT_ELITE_FOUR), la mère du joueur
 *      appelle sur le Pokégear : un visiteur de la forêt de Jade attend à la
 *      maison. On réutilise l'appel spécial « MOM » du jeu (SPECIALCALL_WORRIED)
 *      en remplaçant son script par le nôtre (en WRAM).
 *   2. Au rez-de-chaussée de la maison, un sage du sanctuaire de la forêt de
 *      Jade attend (objet ajouté à la liste des objets de la carte après
 *      ReadObjectEvents). Il donne Celebi (niv. 30) avec les routines du jeu
 *      (givepoke), puis s'en va.
 *
 * Tout est fait en scripts du jeu écrits en WRAM, dans l'équipe adverse
 * (wOTPartyMons, 420 octets libres hors combat) : le moteur de script lit
 * ses scripts et ses textes à n'importe quelle adresse, la WRAM étant visible
 * quelle que soit la banque de ROM.
 *
 * Drapeaux d'événement inutilisés dans les trois jeux (const_skip de pret) :
 *   59 : Celebi donné ; 60 : appel de la mère reçu.
 */
#include "solo_gen1.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "gbrt_native_patch.h"
}

using namespace solo;

namespace solo {
void gym2_objects_loaded(GBContext* ctx, int game); /* solo_gym2.cpp */
void gym2_objects_kept(GBContext* ctx, int game);
}

namespace {

constexpr int EVENT_BEAT_ELITE_FOUR = 68; /* identique dans Or, Argent et Cristal */
constexpr int EVENT_CELEBI_GIVEN = 59;
constexpr int EVENT_MOM_CALLED = 60;
constexpr uint8_t PLAYERS_HOUSE_GROUP = 24, PLAYERS_HOUSE_1F = 6;
constexpr uint8_t SPECIALCALL_MOM = 7; /* SPECIALCALL_WORRIED : appel de la mère */
constexpr uint8_t CELEBI = 251, CELEBI_LEVEL = 30;
constexpr uint8_t SPRITE_SAGE = 0x3E;
constexpr uint8_t SPRITEMOVEDATA_STANDING_DOWN = 6;
constexpr uint8_t SAGE_X = 2, SAGE_Y = 5; /* sol libre, à l'écart du passage escalier -> porte */
constexpr int MAPOBJECT_LENGTH = 16, NUM_OBJECTS = 16;
constexpr int PHONE_CONTACT_SCRIPT2_BANK = 9; /* puis l'adresse (2 octets) */

/* Codes des commandes de script : Or/Argent et Cristal diffèrent à partir de $50. */
struct Ops {
    uint8_t faceplayer, opentext, writetext, waitbutton, closetext, end, givepoke, setevent, iffalse, disappear, yesorno;
};
const Ops& ops(int game) {
    static const Ops gs = {0x6A, 0x47, 0x4C, 0x53, 0x49, 0x90, 0x2D, 0x33, 0x08, 0x6D, 0x4E};
    static const Ops c = {0x6B, 0x47, 0x4C, 0x54, 0x49, 0x91, 0x2D, 0x33, 0x08, 0x6E, 0x4E};
    return game == GAME_CRYSTAL ? c : gs;
}

bool event(GBContext* ctx, const Symbols2& s, int f) {
    return (gb_read8(ctx, (uint16_t)(s.wEventFlags + f / 8)) >> (f % 8)) & 1;
}
void set_event(GBContext* ctx, const Symbols2& s, int f) {
    const uint16_t a = (uint16_t)(s.wEventFlags + f / 8);
    gb_write8(ctx, a, (uint8_t)(gb_read8(ctx, a) | (1u << (f % 8))));
}
bool in_house(GBContext* ctx, const Symbols2& s) {
    return gb_read8(ctx, s.wMapGroup) == PLAYERS_HOUSE_GROUP && gb_read8(ctx, s.wMapNumber) == PLAYERS_HOUSE_1F;
}
bool celebi_ready(GBContext* ctx, const Symbols2& s) {
    return event(ctx, s, EVENT_BEAT_ELITE_FOUR) && !event(ctx, s, EVENT_CELEBI_GIVEN);
}

void put(GBContext* ctx, uint16_t a, const std::vector<uint8_t>& v) {
    for (size_t i = 0; i < v.size(); i++) gb_write8(ctx, (uint16_t)(a + i), v[i]);
}

/* Petit assembleur de script : adresses en WRAM. */
struct Script {
    std::vector<uint8_t> b;
    void op(uint8_t o) { b.push_back(o); }
    void op_w(uint8_t o, uint16_t w) {
        b.push_back(o);
        b.push_back((uint8_t)w);
        b.push_back((uint8_t)(w >> 8));
    }
};

void player_name(GBContext* ctx, const Symbols2& s, uint8_t out[NAME_LENGTH]) {
    for (int i = 0; i < NAME_LENGTH; i++) out[i] = gb_read8(ctx, (uint16_t)(s.wPlayerName + i));
}

/* --- Le sage et Celebi --------------------------------------------------- */
/* Script et textes du sage en WRAM ; sage = numéro de son objet de carte. */
bool write_sage_script(GBContext* ctx, int game, const Symbols2& s, uint8_t sage) {
    const Ops& o = ops(game);
    const uint16_t base = s.wOTPartyMons;
    /* script (0x30) puis textes : présentation, réception, au revoir, boîte pleine */
    const uint16_t script = base, t_intro = (uint16_t)(base + 0x30), t_recv = (uint16_t)(base + 0x100),
                   t_bye = (uint16_t)(base + 0x128), t_full = (uint16_t)(base + 0x168);
    uint8_t player[NAME_LENGTH];
    player_name(ctx, s, player);

    const std::vector<uint8_t> intro = TextBuilder()
                                           .text("Ah, you must be")
                                           .line("")
                                           .name(player)
                                           .text("!")
                                           .para("I keep the SHRINE")
                                           .line("in ILEX FOREST.")
                                           .para("Last night, a")
                                           .line("#MON came out")
                                           .cont("of the SHRINE.")
                                           .para("It traveled")
                                           .line("through time to")
                                           .cont("meet the new")
                                           .cont("CHAMPION: you!")
                                           .done();
    const std::vector<uint8_t> recv = TextBuilder().name(player).text(" received").line("CELEBI!").done();
    const std::vector<uint8_t> bye = TextBuilder()
                                         .text("Take good care of")
                                         .line("the FOREST's")
                                         .cont("guardian!")
                                         .done();
    const std::vector<uint8_t> full = TextBuilder().text("Oh, your PC BOX")
                                          .line("is full!")
                                          .para("Come back with")
                                          .line("some room.")
                                          .done();
    if (intro.size() > 0xD0 || recv.size() > 0x28 || bye.size() > 0x40 || full.size() > 0x3C) {
        fputs("[SOLO] Celebi : textes trop longs\n", stderr);
        return false;
    }

    Script sc;
    sc.op(o.faceplayer);
    sc.op(o.opentext);
    sc.op_w(o.writetext, t_intro);
    sc.op(o.waitbutton);
    sc.op_w(o.writetext, t_recv);
    sc.op(o.waitbutton);
    sc.op(o.givepoke); /* surnom proposé par le jeu ; équipe pleine : envoyé au PC */
    sc.b.insert(sc.b.end(), {CELEBI, CELEBI_LEVEL, 0 /* objet */, 0 /* dresseur : le joueur */});
    const size_t iffalse_at = sc.b.size();
    sc.op_w(o.iffalse, 0); /* adresse corrigée plus bas */
    sc.op_w(o.setevent, EVENT_CELEBI_GIVEN);
    sc.op_w(o.writetext, t_bye);
    sc.op(o.waitbutton);
    sc.op(o.closetext);
    sc.op(o.disappear);
    sc.op(sage);
    sc.op(o.end);
    const uint16_t full_at = (uint16_t)(script + sc.b.size());
    sc.b[iffalse_at + 1] = (uint8_t)full_at;
    sc.b[iffalse_at + 2] = (uint8_t)(full_at >> 8);
    sc.op_w(o.writetext, t_full);
    sc.op(o.waitbutton);
    sc.op(o.closetext);
    sc.op(o.end);
    if (sc.b.size() > 0x30) {
        fputs("[SOLO] Celebi : script trop long\n", stderr);
        return false;
    }
    put(ctx, script, sc.b);
    put(ctx, t_intro, intro);
    put(ctx, t_recv, recv);
    put(ctx, t_bye, bye);
    put(ctx, t_full, full);
    return true;
}

void inject_sage(GBContext* ctx, int game, const Symbols2& s) {
    const int count = gb_read8(ctx, s.wCurMapObjectEventCount);
    if (count + 1 >= NUM_OBJECTS) return; /* objet 0 : le joueur */
    const uint16_t script = s.wOTPartyMons;
    if (!write_sage_script(ctx, game, s, (uint8_t)(count + 1))) return;
    /* objet de carte (format object_event, précédé du numéro de structure) */
    const uint16_t obj = (uint16_t)(s.wMap1Object + count * MAPOBJECT_LENGTH);
    const uint8_t data[MAPOBJECT_LENGTH] = {
        0xFF,                                   /* pas encore de structure d'objet */
        SPRITE_SAGE,
        (uint8_t)(SAGE_Y + 4), (uint8_t)(SAGE_X + 4),
        SPRITEMOVEDATA_STANDING_DOWN,
        0x00,                                   /* rayon */
        0xFF, 0xFF,                             /* toute la journée */
        0x00,                                   /* palette par défaut, OBJECTTYPE_SCRIPT */
        0x00,                                   /* portée de vue */
        (uint8_t)script, (uint8_t)(script >> 8),
        /* caché par le jeu dès que Celebi est donné (aussi après un rechargement) */
        (uint8_t)EVENT_CELEBI_GIVEN, (uint8_t)(EVENT_CELEBI_GIVEN >> 8),
        0x00, 0x00,
    };
    for (int i = 0; i < MAPOBJECT_LENGTH; i++) gb_write8(ctx, (uint16_t)(obj + i), data[i]);
    gb_write8(ctx, s.wCurMapObjectEventCount, (uint8_t)(count + 1));
    fprintf(stderr, "[SOLO] Celebi : le sage attend dans la maison\n");
}

/* « Continuer » : les objets de la carte viennent de la sauvegarde, pas la
 * WRAM de notre script. Si le sage y est, on réécrit son script. */
void restore_sage(GBContext* ctx, int game, const Symbols2& s) {
    for (int i = 0; i < NUM_OBJECTS - 1; i++) {
        const uint16_t obj = (uint16_t)(s.wMap1Object + i * MAPOBJECT_LENGTH);
        const uint16_t ptr = (uint16_t)(gb_read8(ctx, (uint16_t)(obj + 10)) | (gb_read8(ctx, (uint16_t)(obj + 11)) << 8));
        if (gb_read8(ctx, (uint16_t)(obj + 1)) == SPRITE_SAGE && ptr == s.wOTPartyMons) {
            write_sage_script(ctx, game, s, (uint8_t)(i + 1));
            fprintf(stderr, "[SOLO] Celebi : script du sage restauré\n");
            return;
        }
    }
}

/* --- Appel de la mère ---------------------------------------------------- */
void write_mom_call(GBContext* ctx, int game, const Symbols2& s) {
    const Ops& o = ops(game);
    const uint16_t script = s.wOTPartyMons, text = (uint16_t)(s.wOTPartyMons + 0x10);
    uint8_t player[NAME_LENGTH];
    player_name(ctx, s, player);
    const std::vector<uint8_t> t = TextBuilder()
                                       .text("Hello, ")
                                       .name(player)
                                       .text("?")
                                       .line("It's MOM!")
                                       .para("Congratulations,")
                                       .line("CHAMPION!")
                                       .para("A visitor from")
                                       .line("ILEX FOREST came")
                                       .cont("to the house.")
                                       .para("He says he has a")
                                       .line("gift for you.")
                                       .para("Come home when")
                                       .line("you can, OK?")
                                       .done();
    Script sc;
    sc.op_w(o.writetext, text);
    sc.op(o.end);
    put(ctx, script, sc.b);
    put(ctx, text, t);
    /* le script de l'appel (wCallerContact) pointe désormais sur le nôtre */
    const uint16_t c = (uint16_t)(s.wCallerContact + PHONE_CONTACT_SCRIPT2_BANK);
    gb_write8(ctx, c, 1); /* banque quelconque : le script est en WRAM */
    gb_write8(ctx, (uint16_t)(c + 1), (uint8_t)script);
    gb_write8(ctx, (uint16_t)(c + 2), (uint8_t)(script >> 8));
}

/* --- Assistant du Prof. Orme : 2e et 3e starters (2 et 5 badges de Johto) ---- */
/* Le Prof. Orme appelle (appel spécial SPECIALCALL_ASSISTANT, script remplacé)
 * puis son assistant attend à gauche de la sortie du Centre Pokémon
 * d'Écorcia (2 badges), puis d'Irisia (5 badges). Il propose les starters
 * que le joueur n'a pas, niveau 5, un par un (oui / non).
 * Drapeaux inutilisés communs à Or, Argent et Cristal : 22 / 647 donné,
 * 648 / 671 appel reçu, 1072 + 1246 : starter choisi au 2e badge (1..3). */
constexpr int EV_AIDE_GIVEN2 = 22, EV_AIDE_GIVEN3 = 647, EV_AIDE_CALL2 = 648, EV_AIDE_CALL3 = 671;
constexpr int EV_AIDE_CHOICE_LO = 1072, EV_AIDE_CHOICE_HI = 1246;
constexpr uint8_t SPECIALCALL_ASSISTANT = 3; /* appel du Prof. Orme */
constexpr uint8_t SPRITE_SCIENTIST = 0x3C;
constexpr uint8_t AIDE_LEVEL = 5;
struct AideMap {
    uint8_t group, number, x, y;
    const char* city;
};
constexpr AideMap kAideMap[2] = {{8, 7, 14, 10, "AZALEA TOWN"}, {22, 3, 22, 44, "CIANWOOD CITY"}};
/* Germignon, Héricendre, Kaiminus ; drapeau « reçu du Prof. Orme » du jeu */
constexpr uint8_t kStarters2[3] = {152, 155, 158};
constexpr int kStarterEvent[3] = {29, 27, 28};

int aide_given_event(int stage) { return stage == 2 ? EV_AIDE_GIVEN2 : EV_AIDE_GIVEN3; }
int aide_call_event(int stage) { return stage == 2 ? EV_AIDE_CALL2 : EV_AIDE_CALL3; }
const AideMap& aide_map(int stage) { return kAideMap[stage == 2 ? 0 : 1]; }

int johto_badges(GBContext* ctx, const Symbols2& s) {
    int n = 0;
    for (uint8_t b = gb_read8(ctx, s.wJohtoBadges); b; b &= (uint8_t)(b - 1)) n++;
    return n;
}
int aide_choice(GBContext* ctx, const Symbols2& s) {
    return (event(ctx, s, EV_AIDE_CHOICE_LO) ? 1 : 0) | (event(ctx, s, EV_AIDE_CHOICE_HI) ? 2 : 0);
}
bool aide_open(GBContext* ctx, const Symbols2& s, int stage) {
    if (johto_badges(ctx, s) < (stage == 2 ? 2 : 5) || event(ctx, s, aide_given_event(stage))) return false;
    return stage == 2 || event(ctx, s, EV_AIDE_GIVEN2); /* le 3e après le 2e */
}
std::vector<uint8_t> aide_candidates(GBContext* ctx, const Symbols2& s, int stage) {
    std::vector<uint8_t> out;
    const int chosen = stage == 3 ? aide_choice(ctx, s) : 0;
    for (int i = 0; i < 3; i++)
        if (!event(ctx, s, kStarterEvent[i]) && chosen != i + 1) out.push_back(kStarters2[i]);
    return out;
}
bool on_aide_map(GBContext* ctx, const Symbols2& s, int stage) {
    return gb_read8(ctx, s.wMapGroup) == aide_map(stage).group && gb_read8(ctx, s.wMapNumber) == aide_map(stage).number;
}
int aide_stage_here(GBContext* ctx, const Symbols2& s) {
    for (int stage = 2; stage <= 3; stage++)
        if (on_aide_map(ctx, s, stage) && aide_open(ctx, s, stage) && !aide_candidates(ctx, s, stage).empty()) return stage;
    return 0;
}
int aide_call_due(GBContext* ctx, const Symbols2& s) {
    for (int stage = 2; stage <= 3; stage++)
        if (aide_open(ctx, s, stage) && !event(ctx, s, aide_call_event(stage)) && !on_aide_map(ctx, s, stage) &&
            !aide_candidates(ctx, s, stage).empty())
            return stage;
    return 0;
}

std::string species2_name(GBContext* ctx, int game, uint8_t dex) {
    return species_name(game, ctx->rom, ctx->rom_size, dex);
}

/* Script et textes de l'assistant en WRAM (adresses de texte fixées après coup). */
bool write_aide_script(GBContext* ctx, int game, const Symbols2& s, int stage, uint8_t obj_index) {
    const Ops& o = ops(game);
    const std::vector<uint8_t> cands = aide_candidates(ctx, s, stage);
    if (cands.empty()) return false;
    uint8_t player[NAME_LENGTH];
    player_name(ctx, s, player);
    std::vector<std::vector<uint8_t>> texts;
    auto text = [&](std::vector<uint8_t> t) {
        texts.push_back(std::move(t));
        return (int)texts.size() - 1;
    };
    const int t_intro = text(TextBuilder()
                                 .text("Hi, ")
                                 .name(player)
                                 .text("!")
                                 .para("I'm PROF.ELM's")
                                 .line("AIDE. He wants")
                                 .cont("you to raise one")
                                 .cont("more starter!")
                                 .done());
    std::vector<int> t_offer;
    for (uint8_t sp : cands)
        t_offer.push_back(text(TextBuilder().text("Would you like").line(species2_name(ctx, game, sp) + "?").done()));
    const int t_bye = text(TextBuilder().text("Take good care").line("of it!").done());
    const int t_later = text(TextBuilder().text("Come back if you").line("change your mind!").done());
    const int t_full = text(TextBuilder().text("Your PC BOX is").line("full! Come back").cont("with some room.").done());

    Script sc;
    std::vector<std::pair<size_t, int>> text_fix; /* (position dans le script, texte) */
    std::vector<std::pair<size_t, int>> jump_fix; /* (position, étiquette) */
    std::vector<size_t> labels;
    auto writetext = [&](int t) {
        sc.op_w(o.writetext, 0);
        text_fix.push_back({sc.b.size() - 2, t});
    };
    auto iffalse = [&](int label) {
        sc.op_w(o.iffalse, 0);
        jump_fix.push_back({sc.b.size() - 2, label});
    };
    const int L_FULL = 0;
    labels.assign(1 + cands.size(), 0);
    sc.op(o.faceplayer);
    sc.op(o.opentext);
    writetext(t_intro);
    sc.op(o.waitbutton);
    for (size_t k = 0; k < cands.size(); k++) {
        writetext(t_offer[k]);
        sc.op(o.yesorno);
        iffalse(1 + (int)k); /* non : candidat suivant */
        sc.op(o.givepoke);
        sc.b.insert(sc.b.end(), {cands[k], AIDE_LEVEL, 0, 0});
        iffalse(L_FULL);
        sc.op_w(o.setevent, (uint16_t)aide_given_event(stage));
        sc.op_w(o.setevent, (uint16_t)aide_call_event(stage));
        if (stage == 2) {
            int idx = 0;
            for (int i = 0; i < 3; i++)
                if (kStarters2[i] == cands[k]) idx = i + 1;
            if (idx & 1) sc.op_w(o.setevent, EV_AIDE_CHOICE_LO);
            if (idx & 2) sc.op_w(o.setevent, EV_AIDE_CHOICE_HI);
        }
        writetext(t_bye);
        sc.op(o.waitbutton);
        sc.op(o.closetext);
        sc.op(o.disappear);
        sc.op(obj_index);
        sc.op(o.end);
        labels[1 + k] = sc.b.size();
    }
    writetext(t_later);
    sc.op(o.waitbutton);
    sc.op(o.closetext);
    sc.op(o.end);
    labels[L_FULL] = sc.b.size();
    writetext(t_full);
    sc.op(o.waitbutton);
    sc.op(o.closetext);
    sc.op(o.end);

    const uint16_t base = s.wOTPartyMons;
    size_t pos = sc.b.size();
    std::vector<uint16_t> taddr;
    for (const auto& t : texts) {
        taddr.push_back((uint16_t)(base + pos));
        pos += t.size();
    }
    if (pos > 420) {
        fputs("[SOLO] Starter : script trop long\n", stderr);
        return false;
    }
    for (auto [at, t] : text_fix) {
        sc.b[at] = (uint8_t)taddr[t];
        sc.b[at + 1] = (uint8_t)(taddr[t] >> 8);
    }
    for (auto [at, l] : jump_fix) {
        const uint16_t a = (uint16_t)(base + labels[l]);
        sc.b[at] = (uint8_t)a;
        sc.b[at + 1] = (uint8_t)(a >> 8);
    }
    put(ctx, base, sc.b);
    for (size_t i = 0; i < texts.size(); i++) put(ctx, taddr[i], texts[i]);
    return true;
}

void inject_aide(GBContext* ctx, int game, const Symbols2& s, int stage) {
    const int count = gb_read8(ctx, s.wCurMapObjectEventCount);
    if (count + 1 >= NUM_OBJECTS) return;
    if (!write_aide_script(ctx, game, s, stage, (uint8_t)(count + 1))) return;
    const AideMap& m = aide_map(stage);
    const uint16_t script = s.wOTPartyMons;
    const uint16_t flag = (uint16_t)aide_given_event(stage);
    const uint8_t data[MAPOBJECT_LENGTH] = {
        0xFF, SPRITE_SCIENTIST, (uint8_t)(m.y + 4), (uint8_t)(m.x + 4), SPRITEMOVEDATA_STANDING_DOWN, 0x00,
        0xFF, 0xFF, 0x00, 0x00, (uint8_t)script, (uint8_t)(script >> 8), (uint8_t)flag, (uint8_t)(flag >> 8), 0x00, 0x00,
    };
    const uint16_t obj = (uint16_t)(s.wMap1Object + count * MAPOBJECT_LENGTH);
    for (int i = 0; i < MAPOBJECT_LENGTH; i++) gb_write8(ctx, (uint16_t)(obj + i), data[i]);
    gb_write8(ctx, s.wCurMapObjectEventCount, (uint8_t)(count + 1));
    fprintf(stderr, "[SOLO] Starter : l'assistant attend à %s\n", m.city);
}

/* Objet déjà présent (sauvegarde chargée, retour de combat) : script réécrit. */
void restore_aide(GBContext* ctx, int game, const Symbols2& s, int stage) {
    for (int i = 0; i < NUM_OBJECTS - 1; i++) {
        const uint16_t obj = (uint16_t)(s.wMap1Object + i * MAPOBJECT_LENGTH);
        const uint16_t ptr = (uint16_t)(gb_read8(ctx, (uint16_t)(obj + 10)) | (gb_read8(ctx, (uint16_t)(obj + 11)) << 8));
        if (gb_read8(ctx, (uint16_t)(obj + 1)) == SPRITE_SCIENTIST && ptr == s.wOTPartyMons) {
            write_aide_script(ctx, game, s, stage, (uint8_t)(i + 1));
            return;
        }
    }
}

void write_aide_call(GBContext* ctx, int game, const Symbols2& s, int stage) {
    const Ops& o = ops(game);
    const uint16_t script = s.wOTPartyMons, text = (uint16_t)(s.wOTPartyMons + 0x10);
    uint8_t player[NAME_LENGTH];
    player_name(ctx, s, player);
    const std::vector<uint8_t> t = TextBuilder()
                                       .text("Hello, ")
                                       .name(player)
                                       .text("?")
                                       .line("It's PROF.ELM!")
                                       .para(stage == 2 ? "Two BADGES now!" : "Five BADGES now!")
                                       .line("Great work!")
                                       .para("My AIDE has a")
                                       .line("gift for you.")
                                       .para("He's waiting by")
                                       .line("the #MON CENTER")
                                       .cont(std::string("in ") + aide_map(stage).city + "!")
                                       .done();
    Script sc;
    sc.op_w(o.writetext, text);
    sc.op(o.end);
    put(ctx, script, sc.b);
    put(ctx, text, t);
    const uint16_t c = (uint16_t)(s.wCallerContact + PHONE_CONTACT_SCRIPT2_BANK);
    gb_write8(ctx, c, 1);
    gb_write8(ctx, (uint16_t)(c + 1), (uint8_t)script);
    gb_write8(ctx, (uint16_t)(c + 2), (uint8_t)(script >> 8));
}

void set_call(GBContext* ctx, const Symbols2& s, uint8_t id) {
    gb_write8(ctx, s.wSpecialPhoneCallID, id);
    gb_write8(ctx, (uint16_t)(s.wSpecialPhoneCallID + 1), 0);
}

}  // namespace

/* Après ReadObjectEvents : sage dans la maison, ou appel de la mère ailleurs. */
extern "C" GBNativeStatus solo_objects_loaded(GBNativeCall* call, int game) {
    if (game_gen(game) != 2) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    const Symbols2& s = symbols2(game);
    gym2_objects_loaded(ctx, game); /* revanche des arènes : solo_gym2.cpp */
    /* assistant du Prof. Orme */
    if (const int stage = aide_stage_here(ctx, s)) {
        set_event(ctx, s, aide_call_event(stage)); /* déjà sur place : plus d'appel */
        if (gb_read8(ctx, s.wSpecialPhoneCallID) == SPECIALCALL_ASSISTANT) set_call(ctx, s, 0);
        inject_aide(ctx, game, s, stage);
        return GB_NATIVE_STATUS_OK;
    }
    if (aide_call_due(ctx, s) && gb_read8(ctx, s.wSpecialPhoneCallID) == 0) set_call(ctx, s, SPECIALCALL_ASSISTANT);
    if (!celebi_ready(ctx, s)) return GB_NATIVE_STATUS_OK;
    if (in_house(ctx, s)) {
        /* déjà à la maison : l'appel n'a plus lieu d'être */
        set_event(ctx, s, EVENT_MOM_CALLED);
        if (gb_read8(ctx, s.wSpecialPhoneCallID) == SPECIALCALL_MOM) {
            gb_write8(ctx, s.wSpecialPhoneCallID, 0);
            gb_write8(ctx, (uint16_t)(s.wSpecialPhoneCallID + 1), 0);
        }
        inject_sage(ctx, game, s);
    } else if (!event(ctx, s, EVENT_MOM_CALLED) && gb_read8(ctx, s.wSpecialPhoneCallID) == 0) {
        /* l'appel sonne dès que le joueur se déplace (SpecialCallWhereverYouAre) */
        gb_write8(ctx, s.wSpecialPhoneCallID, SPECIALCALL_MOM);
        gb_write8(ctx, (uint16_t)(s.wSpecialPhoneCallID + 1), 0);
    }
    return GB_NATIVE_STATUS_OK;
}

/* Après RefreshMapSprites (toute mise en place de carte, y compris « Continuer »
 * et le retour de combat, qui ne relisent pas les objets) : nos scripts en WRAM
 * ont pu être effacés (combat : équipe adverse), on les réécrit. */
extern "C" GBNativeStatus solo_objects_kept(GBNativeCall* call, int game) {
    if (game_gen(game) != 2) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    const Symbols2& s = symbols2(game);
    gym2_objects_kept(ctx, game);
    if (celebi_ready(ctx, s) && in_house(ctx, s)) restore_sage(ctx, game, s);
    if (const int stage = aide_stage_here(ctx, s)) restore_aide(ctx, game, s, stage);
    return GB_NATIVE_STATUS_OK;
}

/* Après CheckSpecialPhoneCall : si l'appel de la mère part (retenue), on
 * remplace son script par notre message. */
extern "C" GBNativeStatus solo_phone_check(GBNativeCall* call, int game) {
    if (game_gen(game) != 2) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    const Symbols2& s = symbols2(game);
    if (!ctx->f_c) return GB_NATIVE_STATUS_OK;
    const uint16_t c = (uint16_t)(s.wCallerContact + PHONE_CONTACT_SCRIPT2_BANK);
    /* appel du Prof. Orme déclenché par nous : message de l'assistant */
    const int stage = aide_call_due(ctx, s);
    if (stage && gb_read8(ctx, s.wSpecialPhoneCallID) == SPECIALCALL_ASSISTANT && gb_read8(ctx, c) == s.ElmPhoneCallerScript.bank &&
        (gb_read8(ctx, (uint16_t)(c + 1)) | (gb_read8(ctx, (uint16_t)(c + 2)) << 8)) == s.ElmPhoneCallerScript.addr) {
        write_aide_call(ctx, game, s, stage);
        set_event(ctx, s, aide_call_event(stage));
        set_call(ctx, s, 0);
        fprintf(stderr, "[SOLO] Starter : le Prof. Orme appelle\n");
        return GB_NATIVE_STATUS_OK;
    }
    if (!celebi_ready(ctx, s) || event(ctx, s, EVENT_MOM_CALLED) || in_house(ctx, s)) return GB_NATIVE_STATUS_OK;
    const bool mom_lecture = gb_read8(ctx, c) == s.MomPhoneLectureScript.bank &&
                             (gb_read8(ctx, (uint16_t)(c + 1)) | (gb_read8(ctx, (uint16_t)(c + 2)) << 8)) ==
                                 s.MomPhoneLectureScript.addr;
    if (!mom_lecture) return GB_NATIVE_STATUS_OK;
    write_mom_call(ctx, game, s);
    set_event(ctx, s, EVENT_MOM_CALLED);
    gb_write8(ctx, s.wSpecialPhoneCallID, 0); /* comme « specialphonecall SPECIALCALL_NONE » */
    gb_write8(ctx, (uint16_t)(s.wSpecialPhoneCallID + 1), 0);
    fprintf(stderr, "[SOLO] Celebi : la mère appelle\n");
    return GB_NATIVE_STATUS_OK;
}
