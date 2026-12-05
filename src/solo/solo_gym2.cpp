/*
 * GB Solo Legacy — revanche des arènes (2e génération : Or, Argent, Cristal).
 *
 * Mêmes règles qu'en 1re génération (solo_gym1.cpp) pour les 16 arènes de
 * Johto et Kanto : journaliste près de l'entrée dès que le champion est
 * battu, niveau d'origine ou +5 ... +25 (un palier de plus à chaque victoire),
 * équipes de l'arène renforcées pendant la revanche, argent +20 % par palier.
 *
 * Tout passe par le moteur de script du jeu, scripts écrits en WRAM
 * (wOTPartyMons, libre hors combat ; réécrits après chaque mise en place de
 * la carte, retour de combat compris : RefreshMapSprites) :
 *   - la journaliste : objet ajouté après ReadObjectEvents ; question, menu
 *     des niveaux (loadmenu / verticalmenu), choix copié dans un octet
 *     (writemem) que le crochet de DelayFrame applique (drapeaux des
 *     dresseurs effacés, revanche enregistrée) ;
 *   - le champion, pendant une revanche : son objet devient un « dresseur »
 *     (OBJECTTYPE_TRAINER) dont l'en-tête est en WRAM : TalkToTrainerScript
 *     (en ROM) fait le combat puis appelle notre script d'après-combat. Le
 *     script d'origine (badge, CT) n'est pas rejoué. Revanche finie : type et
 *     script d'origine relus dans les événements de la carte en ROM.
 *
 * État dans la sauvegarde, drapeaux d'événement libres dans Or, Argent et
 * Cristal (bloc $105-$257) : $180 + 3 x arène : plus haut palier battu ;
 * $1B0-$1B4 : arène en revanche + 1 ; $1B5-$1B7 : palier ; $1B8 : revanche
 * en cours ; $1B9 : rien à combattre (drapeau de l'en-tête du champion) ;
 * $1BA : revanche gagnée (félicitations).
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

namespace {

struct Gym2 {
    uint8_t group, num;  /* carte */
    uint8_t cls, tid;    /* champion : classe et numéro (loadtrainer) */
    int leader_event;    /* EVENT_BEAT_<champion> */
    int leader_index;    /* numéro de son objet sur la carte (1..) */
    int trainers[6];     /* drapeaux des dresseurs de l'arène */
    int ntrainers;
    uint8_t jx, jy;      /* case de la journaliste (libre, accessible, près de l'entrée) */
    const char* leader;
};

constexpr int GYM2_COUNT = 16, CLAIR = 7;
constexpr uint8_t BLACKTHORN_2F_GROUP = 5, BLACKTHORN_2F_NUM = 2; /* dresseurs de l'arène de Sandra */

/* Identique dans Or, Argent et Cristal (vérifié sur les désassemblages pret). */
const Gym2 kGyms2[GYM2_COUNT] = {
    {10, 7, 1, 1, 1213, 1, {1019, 1020}, 2, 3, 15, "FALKNER"},
    {8, 5, 3, 1, 1214, 1, {1124, 1340, 1341, 1342}, 4, 3, 15, "BUGSY"},
    {11, 3, 2, 1, 1215, 1, {1197, 1198, 1301, 1302}, 4, 0, 17, "WHITNEY"},
    {4, 7, 4, 1, 1216, 1, {1045, 1046, 1419, 1420}, 4, 3, 17, "MORTY"},
    {22, 5, 7, 1, 1218, 1, {1189, 1191, 1192, 1194}, 4, 3, 16, "CHUCK"},
    {1, 2, 6, 1, 1217, 1, {}, 0, 3, 15, "JASMINE"},
    {2, 2, 5, 1, 1219, 1, {1038, 1039, 1040, 1426, 1427}, 5, 3, 17, "PRYCE"},
    {5, 1, 8, 1, 1220, 1, {1354, 1355, 1356, 1373, 1374}, 5, 3, 17, "CLAIR"},
    {14, 4, 17, 1, 1221, 1, {1067}, 1, 3, 13, "BROCK"},
    {7, 6, 18, 1, 1222, 2, {1017, 1018, 1448}, 3, 3, 15, "MISTY"},
    {12, 11, 19, 1, 1223, 1, {1172, 1175, 1180}, 3, 3, 17, "LT.SURGE"},
    {21, 21, 21, 1, 1224, 1, {1128, 1168, 1210, 1309}, 4, 3, 17, "ERIKA"},
    {17, 8, 26, 1, 1225, 1, {1054, 1154, 1303, 1306}, 4, 3, 17, "JANINE"},
    {25, 4, 35, 1, 1226, 1, {1083, 1092, 1424, 1425}, 4, 7, 17, "SABRINA"},
    {6, 4, 46, 1, 1227, 1, {}, 0, 3, 5, "BLAINE"},
    {23, 4, 64, 1, 1228, 1, {}, 0, 1, 16, "BLUE"},
};

constexpr int MAX_TIER = 5;
constexpr int FLAG_BEST = 0x180, FLAG_ACTIVE_GYM = 0x1B0, FLAG_ACTIVE_TIER = 0x1B5;
constexpr int FLAG_ON = 0x1B8, FLAG_DONE = 0x1B9, FLAG_WON = 0x1BA;

constexpr int MAPOBJECT_LENGTH = 16, NUM_OBJECTS = 16;
constexpr int OBJ_SPRITE = 1, OBJ_TYPE = 8, OBJ_SIGHT = 9, OBJ_SCRIPT = 10;
constexpr uint8_t SPRITE_BEAUTY = 0x2A, SPRITEMOVEDATA_STANDING_DOWN = 6, OBJECTTYPE_TRAINER = 2;
constexpr int SCRIPT_AREA = 420; /* wOTPartyMons : 6 x 48 + 2 x 6 x 11 */

/* Codes des commandes de script : Or/Argent et Cristal diffèrent à partir de $50. */
struct Ops2 {
    uint8_t faceplayer, opentext, writetext, yesorno, iffalse, iftrue, checkevent, clearevent, loadmenu,
        closewindow, verticalmenu, waitbutton, closetext, end, pause, loadmem, writemem;
};
const Ops2& ops2(int game) {
    static const Ops2 gs = {0x6A, 0x47, 0x4C, 0x4E, 0x08, 0x09, 0x31, 0x32, 0x4F,
                            0x50, 0x58, 0x53, 0x49, 0x90, 0x8A, 0x1B, 0x1A};
    static const Ops2 c = {0x6B, 0x47, 0x4C, 0x4E, 0x08, 0x09, 0x31, 0x32, 0x4F,
                           0x50, 0x59, 0x54, 0x49, 0x91, 0x8B, 0x1B, 0x1A};
    return game == GAME_CRYSTAL ? c : gs;
}

/* --- Drapeaux -------------------------------------------------------------- */
bool flag(GBContext* ctx, const Symbols2& s, int i) {
    return (gb_read8(ctx, (uint16_t)(s.wEventFlags + i / 8)) >> (i % 8)) & 1;
}
void set_flag(GBContext* ctx, const Symbols2& s, int i, bool v) {
    const uint16_t a = (uint16_t)(s.wEventFlags + i / 8);
    const uint8_t b = gb_read8(ctx, a);
    gb_write8(ctx, a, v ? (uint8_t)(b | (1u << (i % 8))) : (uint8_t)(b & ~(1u << (i % 8))));
}
int get_bits(GBContext* ctx, const Symbols2& s, int first, int n) {
    int v = 0;
    for (int k = 0; k < n; k++) v |= (flag(ctx, s, first + k) ? 1 : 0) << k;
    return v;
}
void put_bits(GBContext* ctx, const Symbols2& s, int first, int n, int v) {
    for (int k = 0; k < n; k++) set_flag(ctx, s, first + k, (v >> k) & 1);
}

int best(GBContext* ctx, const Symbols2& s, int g) {
    const int v = get_bits(ctx, s, FLAG_BEST + 3 * g, 3);
    return v > MAX_TIER ? MAX_TIER : v;
}
int max_tier(GBContext* ctx, const Symbols2& s, int g) {
    const int t = best(ctx, s, g) + 1;
    return t > MAX_TIER ? MAX_TIER : t;
}
int active_tier(GBContext* ctx, const Symbols2& s, int g) {
    if (!flag(ctx, s, FLAG_ON) || get_bits(ctx, s, FLAG_ACTIVE_GYM, 5) != g + 1) return -1;
    const int t = get_bits(ctx, s, FLAG_ACTIVE_TIER, 3);
    return t > MAX_TIER ? MAX_TIER : t;
}

int gym_of_map(GBContext* ctx, const Symbols2& s, bool with_extra_floor) {
    const uint8_t grp = gb_read8(ctx, s.wMapGroup), num = gb_read8(ctx, s.wMapNumber);
    for (int g = 0; g < GYM2_COUNT; g++)
        if (kGyms2[g].group == grp && kGyms2[g].num == num) return g;
    if (with_extra_floor && grp == BLACKTHORN_2F_GROUP && num == BLACKTHORN_2F_NUM) return CLAIR;
    return -1;
}

/* --- Objets de la carte ---------------------------------------------------- */
uint16_t object(const Symbols2& s, int index) { return (uint16_t)(s.wMap1Object + (index - 1) * MAPOBJECT_LENGTH); }

/* Type et script d'origine de l'objet (événements de la carte en ROM). */
bool rom_object(GBContext* ctx, const Symbols2& s, int index, uint8_t* type, uint8_t* sight, uint16_t* script) {
    const uint8_t bank = gb_read8(ctx, s.wMapScriptsBank);
    const uint16_t ptr = gb_read16(ctx, s.wMapEventsPointer);
    if (ptr < 0x4000 || ptr >= 0x8000) return false;
    const size_t base = (size_t)bank * 0x4000u + (ptr - 0x4000u);
    auto at = [&](size_t o) -> uint8_t { return base + o < ctx->rom_size ? ctx->rom[base + o] : 0; };
    size_t p = 2;              /* remplissage */
    p += 1 + 5 * at(p);        /* warps */
    p += 1 + 8 * at(p);        /* événements de coordonnées */
    p += 1 + 5 * at(p);        /* événements de décor */
    if (index < 1 || index > at(p)) return false;
    const size_t o = p + 1 + 13 * (size_t)(index - 1);
    *type = at(o + 7);
    *sight = at(o + 8);
    *script = (uint16_t)(at(o + 9) | (at(o + 10) << 8));
    return true;
}

/* --- Scripts en WRAM -------------------------------------------------------- */
struct Builder {
    std::vector<uint8_t> b;
    std::vector<std::pair<size_t, int>> fix; /* (position, étiquette) */
    void op(uint8_t o) { b.push_back(o); }
    void byte(uint8_t v) { b.push_back(v); }
    void word(uint16_t v) {
        b.push_back((uint8_t)v);
        b.push_back((uint8_t)(v >> 8));
    }
    void ref(int label) {
        fix.push_back({b.size(), label});
        word(0);
    }
};

enum Label {
    L_J, L_J_NO, L_J_CANCEL, L_J_LUCK, L_HEADER, L_AFTER, L_AFTER_IDLE, L_CMD, L_MENU, L_MENU_DATA,
    T_INTRO, T_WHICH, T_READY, T_BYE, T_CANCELQ, T_CANCELLED, T_LUCK, T_SEEN, T_WIN, T_POST, T_IDLE, L_COUNT
};

struct Layout {
    uint16_t addr[L_COUNT] = {};
    bool ok = false;
};

std::string levels_label(int tier) { return tier == 0 ? "NORMAL" : std::to_string(5 * tier) + " LV UP"; }

/* Construit tous les scripts et textes de l'arène g ; écrit en WRAM. */
Layout write_scripts(GBContext* ctx, int game, const Symbols2& s, int g) {
    const Ops2& o = ops2(game);
    const Gym2& gy = kGyms2[g];
    Layout lay;
    std::vector<std::vector<uint8_t>> blocks(L_COUNT);
    std::vector<std::vector<std::pair<size_t, int>>> fixes(L_COUNT);
    auto finish = [&](int label, Builder& bd) {
        blocks[label] = bd.b;
        fixes[label] = bd.fix;
    };
    /* journaliste */
    {
        Builder j;
        j.op(o.faceplayer);
        j.op(o.opentext);
        j.op(o.checkevent); j.word(FLAG_ON);
        j.op(o.iftrue); j.ref(L_J_CANCEL);
        j.op(o.writetext); j.ref(T_INTRO);
        j.op(o.yesorno);
        j.op(o.iffalse); j.ref(L_J_NO);
        j.op(o.writetext); j.ref(T_WHICH);
        j.op(o.loadmenu); j.ref(L_MENU);
        j.op(o.verticalmenu);
        j.op(o.closewindow);
        j.op(o.iffalse); j.ref(L_J_NO);      /* B : 0 */
        j.op(o.writemem); j.ref(L_CMD);      /* palier + 1 */
        j.op(o.pause); j.byte(2);            /* appliqué par le crochet de DelayFrame */
        j.op(o.writetext); j.ref(T_READY);
        j.op(o.waitbutton);
        j.op(o.closetext);
        j.op(o.end);
        finish(L_J, j);
        Builder no;
        no.op(o.writetext); no.ref(T_BYE);
        no.op(o.waitbutton);
        no.op(o.closetext);
        no.op(o.end);
        finish(L_J_NO, no);
        Builder c;
        c.op(o.writetext); c.ref(T_CANCELQ);
        c.op(o.yesorno);
        c.op(o.iffalse); c.ref(L_J_LUCK);
        c.op(o.loadmem); c.ref(L_CMD); c.byte(0xFF);
        c.op(o.pause); c.byte(2);
        c.op(o.writetext); c.ref(T_CANCELLED);
        c.op(o.waitbutton);
        c.op(o.closetext);
        c.op(o.end);
        finish(L_J_CANCEL, c);
        Builder l;
        l.op(o.writetext); l.ref(T_LUCK);
        l.op(o.waitbutton);
        l.op(o.closetext);
        l.op(o.end);
        finish(L_J_LUCK, l);
    }
    /* champion : en-tête de dresseur, puis script d'après-combat */
    {
        Builder h;
        h.word(FLAG_DONE);
        h.byte(gy.cls);
        h.byte(gy.tid);
        h.ref(T_SEEN);
        h.ref(T_WIN);
        h.word(0); /* texte de défaite */
        h.ref(L_AFTER);
        finish(L_HEADER, h);
        Builder a;
        a.op(o.checkevent); a.word(FLAG_WON);
        a.op(o.iffalse); a.ref(L_AFTER_IDLE);
        a.op(o.clearevent); a.word(FLAG_WON);
        a.op(o.opentext);
        a.op(o.writetext); a.ref(T_POST);
        a.op(o.waitbutton);
        a.op(o.closetext);
        a.op(o.end);
        finish(L_AFTER, a);
        Builder i;
        i.op(o.opentext);
        i.op(o.writetext); i.ref(T_IDLE);
        i.op(o.waitbutton);
        i.op(o.closetext);
        i.op(o.end);
        finish(L_AFTER_IDLE, i);
    }
    blocks[L_CMD] = {0};
    /* menu des niveaux, en haut à droite */
    const int n = max_tier(ctx, s, g) + 1;
    blocks[L_MENU] = {0x40 /* MENU_BACKUP_TILES */, 0, 9, (uint8_t)(2 * n), 19, 0, 0, (uint8_t)n};
    fixes[L_MENU] = {{5, L_MENU_DATA}};
    {
        std::vector<uint8_t> d = {0xC0 /* STATICMENU_CURSOR | NO_TOP_SPACING */, (uint8_t)n};
        for (int k = 0; k < n; k++) {
            std::vector<uint8_t> e = encode(levels_label(k));
            for (uint8_t c : e) {
                d.push_back(c);
                if (c == 0x50) break;
            }
            if (d.back() != 0x50) d.push_back(0x50);
        }
        blocks[L_MENU_DATA] = d;
    }
    /* textes (18 caractères par ligne) ; tout doit tenir dans SCRIPT_AREA avec le
     * menu le plus long (6 niveaux) : textes courts. */
    blocks[T_INTRO] = TextBuilder().text("I'm a reporter!").line("Battle this GYM").cont("again for me?").done();
    blocks[T_WHICH] = TextBuilder().text("Which level?").done();
    blocks[T_READY] = TextBuilder().text("The GYM is ready!").line("Good luck!").done();
    blocks[T_BYE] = TextBuilder().text("See you!").done();
    blocks[T_CANCELQ] = TextBuilder().text("Call off the").line("GYM challenge?").done();
    blocks[T_CANCELLED] = TextBuilder().text("OK! Next time!").done();
    blocks[T_LUCK] = TextBuilder().text("Good luck!").done();
    blocks[T_SEEN] = TextBuilder().text("Back for more?").line("Show me your best!").done();
    blocks[T_WIN] = TextBuilder().text("Well done!").done();
    blocks[T_POST] = TextBuilder().text("Amazing!").done();
    blocks[T_IDLE] = TextBuilder().text("Hi again!").done();

    /* placement */
    uint16_t at = s.wOTPartyMons;
    for (int k = 0; k < L_COUNT; k++) {
        lay.addr[k] = at;
        at = (uint16_t)(at + blocks[k].size());
    }
    if (at - s.wOTPartyMons > SCRIPT_AREA) {
        fprintf(stderr, "[SOLO] Arène : scripts trop longs (%d octets)\n", at - s.wOTPartyMons);
        return lay;
    }
    for (int k = 0; k < L_COUNT; k++) {
        for (auto [pos, label] : fixes[k]) {
            blocks[k][pos] = (uint8_t)lay.addr[label];
            blocks[k][pos + 1] = (uint8_t)(lay.addr[label] >> 8);
        }
        for (size_t i = 0; i < blocks[k].size(); i++) gb_write8(ctx, (uint16_t)(lay.addr[k] + i), blocks[k][i]);
    }
    lay.ok = true;
    return lay;
}

struct State {
    int game = -1, gym = -1;
    Layout lay;
    int won_gym = -1, won_tier = 0; /* champion battu à l'instant (texte de victoire) */
} g_st;

/* Champion : dresseur à notre en-tête (revanche) ou objet d'origine. */
void route_leader(GBContext* ctx, const Symbols2& s, int g, bool ours) {
    const Gym2& gy = kGyms2[g];
    if (gy.leader_index > gb_read8(ctx, s.wCurMapObjectEventCount)) return;
    const uint16_t obj = object(s, gy.leader_index);
    if (ours) {
        if (!g_st.lay.ok) return;
        const uint8_t t = gb_read8(ctx, (uint16_t)(obj + OBJ_TYPE));
        gb_write8(ctx, (uint16_t)(obj + OBJ_TYPE), (uint8_t)((t & 0xF0) | OBJECTTYPE_TRAINER));
        gb_write8(ctx, (uint16_t)(obj + OBJ_SIGHT), 0); /* ne repère pas le joueur */
        gb_write16(ctx, (uint16_t)(obj + OBJ_SCRIPT), g_st.lay.addr[L_HEADER]);
    } else {
        uint8_t type, sight;
        uint16_t script;
        if (!rom_object(ctx, s, gy.leader_index, &type, &sight, &script)) return;
        gb_write8(ctx, (uint16_t)(obj + OBJ_TYPE), type);
        gb_write8(ctx, (uint16_t)(obj + OBJ_SIGHT), sight);
        gb_write16(ctx, (uint16_t)(obj + OBJ_SCRIPT), script);
    }
}

int find_journalist(GBContext* ctx, const Symbols2& s) {
    const int count = gb_read8(ctx, s.wCurMapObjectEventCount);
    for (int i = 1; i <= count && i < NUM_OBJECTS; i++) {
        const uint16_t obj = object(s, i);
        if (gb_read8(ctx, (uint16_t)(obj + OBJ_SPRITE)) == SPRITE_BEAUTY &&
            gb_read16(ctx, (uint16_t)(obj + OBJ_SCRIPT)) == s.wOTPartyMons)
            return i;
    }
    return 0;
}

void add_journalist(GBContext* ctx, const Symbols2& s, int g) {
    const int count = gb_read8(ctx, s.wCurMapObjectEventCount);
    if (count + 1 >= NUM_OBJECTS) return;
    const Gym2& gy = kGyms2[g];
    const uint16_t script = s.wOTPartyMons;
    const uint8_t data[MAPOBJECT_LENGTH] = {
        0xFF, SPRITE_BEAUTY, (uint8_t)(gy.jy + 4), (uint8_t)(gy.jx + 4), SPRITEMOVEDATA_STANDING_DOWN, 0x00,
        0xFF, 0xFF, 0x00, 0x00, (uint8_t)script, (uint8_t)(script >> 8), 0xFF, 0xFF, 0x00, 0x00,
    };
    const uint16_t obj = object(s, count + 1);
    for (int i = 0; i < MAPOBJECT_LENGTH; i++) gb_write8(ctx, (uint16_t)(obj + i), data[i]);
    gb_write8(ctx, s.wCurMapObjectEventCount, (uint8_t)(count + 1));
}

/* Mise en place sur la carte : scripts, journaliste, champion. */
void setup(GBContext* ctx, int game, const Symbols2& s, bool fresh) {
    g_st.gym = -1;
    const int g = gym_of_map(ctx, s, false);
    if (g < 0 || !flag(ctx, s, kGyms2[g].leader_event)) return;
    g_st.game = game;
    g_st.gym = g;
    g_st.lay = write_scripts(ctx, game, s, g);
    if (!g_st.lay.ok) return;
    if (!find_journalist(ctx, s)) add_journalist(ctx, s, g);
    if (active_tier(ctx, s, g) >= 0) route_leader(ctx, s, g, true);
    else if (!fresh) route_leader(ctx, s, g, false); /* objets venus de la sauvegarde */
}

/* --- Équipes renforcées -------------------------------------------------------- */
constexpr int PARTYMON2_LENGTH_ = 48;
constexpr int M_MOVES = 2, M_STATEXP = 11, M_DVS = 21, M_PP = 23, M_LEVEL = 31, M_HP = 34, M_MAXHP = 36;
constexpr int BASE2_SIZE = 32, BASE2_TYPES = 7;
constexpr int MOVE2_LENGTH = 7, MOVE2_PP = 5;

size_t bank_ptr(SoloFar table, uint16_t ptr) { return (size_t)table.bank * 0x4000u + (ptr - 0x4000u); }

struct Rom {
    const uint8_t* p;
    size_t n;
    uint8_t at(size_t o) const { return o < n ? p[o] : 0; }
};

size_t evos_of(const Symbols2& s, const Rom& r, uint8_t sp) {
    const size_t e = rom_offset(s.EvosAttacksPointers) + (size_t)(sp - 1) * 2;
    return bank_ptr(s.EvosAttacksPointers, (uint16_t)(r.at(e) | (r.at(e + 1) << 8)));
}
size_t learnset_of(const Symbols2& s, const Rom& r, uint8_t sp) {
    size_t o = evos_of(s, r, sp);
    for (int guard = 0; guard < 16 && r.at(o) != 0; guard++) o += r.at(o) == 5 ? 4 : 3;
    return o + 1;
}
/* EVOLVE_LEVEL 1, ITEM 2, TRADE 3, HAPPINESS 4, STAT 5 */
uint8_t evolve(const Symbols2& s, const Rom& r, uint8_t sp, int level, bool others) {
    for (int step = 0; step < 3; step++) {
        size_t o = evos_of(s, r, sp);
        uint8_t next = 0;
        for (int guard = 0; guard < 8 && r.at(o) != 0 && !next; guard++) {
            const uint8_t kind = r.at(o);
            if (kind == 1) {
                if (level >= r.at(o + 1)) next = r.at(o + 2);
                o += 3;
            } else if (kind == 5) {
                if (level >= r.at(o + 1)) next = r.at(o + 3);
                o += 4;
            } else {
                if (others) next = r.at(o + 2);
                o += 3;
            }
        }
        if (!next || next > 251) break;
        sp = next;
    }
    return sp;
}

unsigned isqrt_ceil(unsigned v) {
    unsigned x = 0;
    while (x * x < v) x++;
    return x;
}
void write16be(GBContext* ctx, uint16_t a, unsigned v) {
    gb_write8(ctx, a, (uint8_t)(v >> 8));
    gb_write8(ctx, (uint16_t)(a + 1), (uint8_t)v);
}

void write_mon(GBContext* ctx, const Symbols2& s, const Rom& r, int i, uint8_t sp2, int nl, const uint8_t mv[4]);

void scale_mon(GBContext* ctx, const Symbols2& s, const Rom& r, int i, int bonus, bool others) {
    const uint16_t mon = (uint16_t)(s.wOTPartyMons + i * PARTYMON2_LENGTH_);
    const uint8_t sp = gb_read8(ctx, mon);
    const int level = gb_read8(ctx, (uint16_t)(mon + M_LEVEL));
    if (sp == 0 || sp > 251 || level == 0) return;
    const int nl = level + bonus > 100 ? 100 : level + bonus;
    const uint8_t sp2 = evolve(s, r, sp, nl, others);
    const size_t base = rom_offset(s.BaseData) + (size_t)(sp2 - 1) * BASE2_SIZE;
    /* capacités : celles de l'équipe, plus celles apprises entre l'ancien et le nouveau niveau */
    uint8_t mv[4];
    for (int k = 0; k < 4; k++) mv[k] = gb_read8(ctx, (uint16_t)(mon + M_MOVES + k));
    size_t o = learnset_of(s, r, sp2);
    for (int guard = 0; guard < 64 && r.at(o) != 0; guard++, o += 2) {
        const int lv = r.at(o);
        const uint8_t m = r.at(o + 1);
        if (lv <= level || lv > nl) continue;
        bool known = false;
        for (int k = 0; k < 4; k++) known = known || mv[k] == m;
        if (known) continue;
        int slot = -1;
        for (int k = 0; k < 4 && slot < 0; k++)
            if (mv[k] == 0) slot = k;
        if (slot < 0) {
            memmove(mv, mv + 1, 3);
            slot = 3;
        }
        mv[slot] = m;
    }
    write_mon(ctx, s, r, i, sp2, nl, mv);
}

/* Écrit le Pokémon i de l'équipe adverse : espèce, niveau, capacités et PP,
 * statistiques (DV et exp. stat gardés). */
void write_mon(GBContext* ctx, const Symbols2& s, const Rom& r, int i, uint8_t sp2, int nl, const uint8_t mv[4]) {
    const uint16_t mon = (uint16_t)(s.wOTPartyMons + i * PARTYMON2_LENGTH_);
    const size_t base = rom_offset(s.BaseData) + (size_t)(sp2 - 1) * BASE2_SIZE;
    gb_write8(ctx, mon, sp2);
    gb_write8(ctx, (uint16_t)(s.wOTPartySpecies + i), sp2);
    gb_write8(ctx, (uint16_t)(mon + M_LEVEL), (uint8_t)nl);
    for (int k = 0; k < 4; k++) {
        gb_write8(ctx, (uint16_t)(mon + M_MOVES + k), mv[k]);
        const uint8_t pp = mv[k] ? r.at(rom_offset(s.Moves) + (size_t)(mv[k] - 1) * MOVE2_LENGTH + MOVE2_PP) : 0;
        gb_write8(ctx, (uint16_t)(mon + M_PP + k), pp);
    }
    const uint8_t d0 = gb_read8(ctx, (uint16_t)(mon + M_DVS)), d1 = gb_read8(ctx, (uint16_t)(mon + M_DVS + 1));
    const int atk = d0 >> 4, def = d0 & 15, spd = d1 >> 4, spc = d1 & 15;
    const int dv[6] = {(atk & 1) << 3 | (def & 1) << 2 | (spd & 1) << 1 | (spc & 1), atk, def, spd, spc, spc};
    for (int k = 0; k < 6; k++) {
        const int sek = k < 5 ? k : 4; /* Att. et Déf. Spé. : exp. stat Spécial */
        const unsigned se = (unsigned)(gb_read8(ctx, (uint16_t)(mon + M_STATEXP + 2 * sek)) << 8 |
                                       gb_read8(ctx, (uint16_t)(mon + M_STATEXP + 2 * sek + 1)));
        const unsigned b = r.at(base + 1 + k);
        unsigned v = (((b + dv[k]) * 2 + (isqrt_ceil(se) >> 2)) * nl) / 100;
        v += k == 0 ? (unsigned)nl + 10 : 5;
        write16be(ctx, (uint16_t)(mon + M_MAXHP + 2 * k), v);
        if (k == 0) write16be(ctx, (uint16_t)(mon + M_HP), v);
    }
    (void)BASE2_TYPES;
}

/* --- Palier maximal : un Pokémon de plus (voir solo_gym1.cpp) ------------- */
const uint8_t kLegend2[GYM2_COUNT] = {249, 212, 143, 94, 237, 227, 144, 149,
                                      142, 245, 243, 251, 169, 150, 244, 248};
const uint8_t kExtra2[GYM2_COUNT][4] = {
    {18, 22, 164, 85},    /* Vol : Roucarnage, Rapasdepic, Noarfang, Dodrio */
    {214, 123, 127, 168}, /* Insecte : Scarhino, Insécateur, Scarabrute, Migalos */
    {241, 128, 217, 115}, /* Normal : Écrémeuh, Tauros, Ursaring, Kangourex */
    {94, 200, 93, 200},   /* Spectre : Ectoplasma, Feuforêve, Spectrum */
    {68, 106, 107, 62},   /* Combat : Mackogneur, Kicklee, Tygnon, Tartard */
    {208, 227, 82, 205},  /* Acier (pas de dresseurs) */
    {131, 87, 91, 221},   /* Glace : Lokhlass, Lamantine, Crustabri, Cochignon */
    {230, 148, 130, 148}, /* Dragon : Hyporoi, Draco, Léviator */
    {76, 139, 141, 112},  /* Roche */
    {130, 121, 171, 195}, /* Eau : Léviator, Staross, Lanturn, Maraiste */
    {125, 135, 181, 82},  /* Électrik : Élektek, Voltali, Pharamp, Magnéton */
    {45, 71, 182, 189},   /* Plante : Rafflesia, Empiflor, Joliflor, Cotovol */
    {34, 89, 110, 168},   /* Poison : Nidoking, Grotadmorv, Smogogo, Migalos */
    {65, 196, 178, 199},  /* Psy : Alakazam, Mentali, Xatu, Roigada */
    {59, 6, 157, 136},    /* Feu (pas de dresseurs) */
    {130, 103, 59, 65},   /* Blue (pas de dresseurs) */
};

void natural_moves(const Symbols2& s, const Rom& r, uint8_t sp, int level, uint8_t mv[4]) {
    memset(mv, 0, 4);
    size_t o = learnset_of(s, r, sp);
    for (int guard = 0; guard < 64 && r.at(o) != 0; guard++, o += 2) {
        if (r.at(o) > level) continue;
        const uint8_t m = r.at(o + 1);
        bool known = false;
        for (int k = 0; k < 4; k++) known = known || mv[k] == m;
        if (known) continue;
        int slot = -1;
        for (int k = 0; k < 4 && slot < 0; k++)
            if (mv[k] == 0) slot = k;
        if (slot < 0) {
            memmove(mv, mv + 1, 3);
            slot = 3;
        }
        mv[slot] = m;
    }
}

void add_top_tier_mon(GBContext* ctx, const Symbols2& s, const Rom& r, int g, bool leader) {
    const int n = gb_read8(ctx, s.wOTPartyCount);
    if (n < 1 || n > PARTY_LENGTH) return;
    auto level_of = [&](int i) { return (int)gb_read8(ctx, (uint16_t)(s.wOTPartyMons + i * PARTYMON2_LENGTH_ + M_LEVEL)); };
    int strongest = 0, weakest = 0;
    for (int i = 0; i < n; i++) {
        if (level_of(i) > strongest) strongest = level_of(i);
        if (level_of(i) < level_of(weakest)) weakest = i;
    }
    const uint8_t first = gb_read8(ctx, s.wOTPartySpecies);
    const uint8_t sp = leader ? kLegend2[g] : kExtra2[g][(first + n) % 4];
    int slot = weakest;
    if (n < PARTY_LENGTH) {
        slot = n;
        for (int b = 0; b < PARTYMON2_LENGTH_; b++) /* DV, exp. stat, etc. du dernier */
            gb_write8(ctx, (uint16_t)(s.wOTPartyMons + n * PARTYMON2_LENGTH_ + b),
                      gb_read8(ctx, (uint16_t)(s.wOTPartyMons + (n - 1) * PARTYMON2_LENGTH_ + b)));
        gb_write8(ctx, s.wOTPartyCount, (uint8_t)(n + 1));
        gb_write8(ctx, (uint16_t)(s.wOTPartySpecies + n + 1), 0xFF);
    }
    gb_write8(ctx, (uint16_t)(s.wOTPartyMons + slot * PARTYMON2_LENGTH_ + 1), 0); /* pas d'objet */
    const int nl = strongest + 1 > 100 ? 100 : strongest + 1;
    uint8_t mv[4];
    natural_moves(s, r, sp, nl, mv);
    write_mon(ctx, s, r, slot, sp, nl, mv);
    /* surnom = nom de l'espèce (10 caractères, fin $50) */
    const size_t name = rom_offset(s.PokemonNames) + (size_t)(sp - 1) * 10;
    const uint16_t nick = (uint16_t)(s.wOTPartyMonNicknames + slot * 11);
    for (int k = 0; k < 10; k++) gb_write8(ctx, (uint16_t)(nick + k), r.at(name + k));
    gb_write8(ctx, (uint16_t)(nick + 10), 0x50);
    fprintf(stderr, "[SOLO] Arène : palier max, %s n°%d niv. %d\n", leader ? "légendaire" : "renfort", sp, nl);
}

}  // namespace

namespace solo {

/* Après ReadObjectEvents (carte chargée) / RefreshMapSprites (objets gardés). */
void gym2_objects_loaded(GBContext* ctx, int game) {
    if (game_gen(game) == 2 && ctx->rom) setup(ctx, game, symbols2(game), true);
}
void gym2_objects_kept(GBContext* ctx, int game) {
    if (game_gen(game) == 2 && ctx->rom) setup(ctx, game, symbols2(game), false);
}

/* Chaque image : choix fait dans le menu de la journaliste. */
void gym2_frame(GBContext* ctx, int game) {
    if (game_gen(game) != 2 || g_st.gym < 0 || g_st.game != game || !g_st.lay.ok) return;
    const Symbols2& s = symbols2(game);
    const uint16_t cmd_addr = g_st.lay.addr[L_CMD];
    const uint8_t cmd = gb_read8(ctx, cmd_addr);
    if (cmd == 0) return;
    gb_write8(ctx, cmd_addr, 0);
    const int g = g_st.gym;
    if (gym_of_map(ctx, s, false) != g) return;
    if (cmd == 0xFF) { /* revanche annulée */
        for (int k = 0; k < kGyms2[g].ntrainers; k++) set_flag(ctx, s, kGyms2[g].trainers[k], true);
        set_flag(ctx, s, FLAG_ON, false);
        set_flag(ctx, s, FLAG_DONE, true);
        put_bits(ctx, s, FLAG_ACTIVE_GYM, 5, 0);
        route_leader(ctx, s, g, false);
        fprintf(stderr, "[SOLO] Arène : revanche annulée\n");
        return;
    }
    const int tier = cmd - 1;
    if (tier > max_tier(ctx, s, g)) return;
    const Gym2& gy = kGyms2[g];
    for (int k = 0; k < gy.ntrainers; k++) set_flag(ctx, s, gy.trainers[k], false);
    put_bits(ctx, s, FLAG_ACTIVE_GYM, 5, g + 1);
    put_bits(ctx, s, FLAG_ACTIVE_TIER, 3, tier);
    set_flag(ctx, s, FLAG_ON, true);
    set_flag(ctx, s, FLAG_DONE, false);
    set_flag(ctx, s, FLAG_WON, false);
    route_leader(ctx, s, g, true);
    fprintf(stderr, "[SOLO] Arène : revanche contre %s (+%d niveaux)\n", gy.leader, 5 * tier);
}

/* Après ReadTrainerParty : équipes de l'arène +5 niveaux par palier. */
void gym2_trainer_read(GBContext* ctx, int game) {
    const Symbols2& s = symbols2(game);
    const int g = gym_of_map(ctx, s, true);
    if (g < 0 || !ctx->rom) return;
    const int tier = active_tier(ctx, s, g);
    if (tier <= 0) return;
    const Rom r{ctx->rom, ctx->rom_size};
    const int n = gb_read8(ctx, s.wOTPartyCount);
    if (n < 1 || n > PARTY_LENGTH) return;
    for (int i = 0; i < n; i++) scale_mon(ctx, s, r, i, 5 * tier, tier >= 2);
    if (tier >= MAX_TIER) add_top_tier_mon(ctx, s, r, g, gb_read8(ctx, s.wOtherTrainerClass) == kGyms2[g].cls);
    const int n2 = gb_read8(ctx, s.wOTPartyCount);
    const int last = gb_read8(ctx, (uint16_t)(s.wOTPartyMons + (n2 - 1) * PARTYMON2_LENGTH_ + M_LEVEL));
    gb_write8(ctx, s.wCurPartyLevel, (uint8_t)last);
    long money = (long)gb_read8(ctx, s.wEnemyTrainerBaseReward) * last * (100 + 20 * tier) / 100;
    if (money > 999999) money = 999999;
    gb_write8(ctx, s.wBattleReward, (uint8_t)(money >> 16));
    gb_write8(ctx, (uint16_t)(s.wBattleReward + 1), (uint8_t)(money >> 8));
    gb_write8(ctx, (uint16_t)(s.wBattleReward + 2), (uint8_t)money);
    fprintf(stderr, "[SOLO] Arène : équipe +%d niveaux, %ld P\n", 5 * tier, money);
}

/* Après WinTrainerBattle : champion battu pendant une revanche. */
void gym2_trainer_won(GBContext* ctx, int game) {
    const Symbols2& s = symbols2(game);
    const int g = gym_of_map(ctx, s, false);
    if (g < 0) return;
    const int tier = active_tier(ctx, s, g);
    if (tier < 0 || gb_read8(ctx, s.wOtherTrainerClass) != kGyms2[g].cls) return;
    if (tier > best(ctx, s, g)) put_bits(ctx, s, FLAG_BEST + 3 * g, 3, tier);
    /* dresseurs de l'arène hors jeu jusqu'à la prochaine revanche */
    for (int k = 0; k < kGyms2[g].ntrainers; k++) set_flag(ctx, s, kGyms2[g].trainers[k], true);
    set_flag(ctx, s, FLAG_ON, false);
    set_flag(ctx, s, FLAG_DONE, true);
    set_flag(ctx, s, FLAG_WON, true);
    put_bits(ctx, s, FLAG_ACTIVE_GYM, 5, 0);
    route_leader(ctx, s, g, false); /* le script d'après-combat en cours continue */
    g_st.won_gym = g;
    g_st.won_tier = tier;
    fprintf(stderr, "[SOLO] Arène : %s battu à +%d niveaux\n", kGyms2[g].leader, 5 * tier);
}

/* Avant PrintWinLossText, champion d'une revanche battu à l'instant : le texte
 * de victoire de notre en-tête est dans wOTPartyMons, écrasé par l'équipe
 * adverse pendant le combat. Le combat est fini : on y réécrit le texte (celui
 * du palier maximal parle du légendaire) et on y fait pointer le jeu. */
void gym2_win_text(GBContext* ctx, int game) {
    if (game_gen(game) != 2 || g_st.won_gym < 0) return;
    const int g = g_st.won_gym, tier = g_st.won_tier;
    g_st.won_gym = -1;
    const Symbols2& s = symbols2(game);
    static const char* const kMon[GYM2_COUNT] = {"LUGIA", "SCIZOR", "SNORLAX", "GENGAR", "HITMONTOP", "SKARMORY",
                                                 "ARTICUNO", "DRAGONITE", "AERODACTYL", "SUICUNE", "RAIKOU",
                                                 "CELEBI", "CROBAT", "MEWTWO", "ENTEI", "TYRANITAR"};
    static const bool kLegendary[GYM2_COUNT] = {true, false, false, false, false, false, true, false,
                                                false, true, true, true, false, true, true, false};
    uint8_t player[11];
    for (int k = 0; k < 11; k++) player[k] = gb_read8(ctx, (uint16_t)(s.wPlayerName + k));
    TextBuilder t;
    if (tier >= MAX_TIER && kLegendary[g]) {
        t.text("I can't believe").line("you beat my").para(std::string(kMon[g]) + "!").line("You're the real").cont("deal, ").name(player).text("!");
    } else if (tier >= MAX_TIER) {
        t.text("Even my full").line("power wasn't").para("enough... You're").line("incredible,").cont("").name(player).text("!");
    } else {
        t.text("Well done!");
    }
    const std::vector<uint8_t> text = t.done();
    for (size_t k = 0; k < text.size(); k++) gb_write8(ctx, (uint16_t)(s.wOTPartyMons + k), text[k]);
    gb_write8(ctx, s.wWinTextPointer, (uint8_t)s.wOTPartyMons);
    gb_write8(ctx, (uint16_t)(s.wWinTextPointer + 1), (uint8_t)(s.wOTPartyMons >> 8));
}

}  // namespace solo
