/*
 * GB Solo Legacy — revanche des arènes (1re génération : Rouge, Bleu, Jaune).
 *
 * Une journaliste attend dans chaque arène dont le champion est battu
 * (dialogue : solo_npc.cpp). Elle propose de refaire l'arène à un niveau
 * choisi : d'origine, +5, +10 ... +25. Le premier palier bonus (+5) est
 * ouvert d'office, chaque victoire contre le champion ouvre le suivant.
 *
 * Revanche acceptée : les dresseurs de l'arène redeviennent combattables
 * (leurs drapeaux « battu » sont effacés) et le champion se bat de nouveau
 * quand on lui parle (son texte est redirigé vers notre dialogue, qui lance
 * le combat sans son script d'origine : pas de CT ni d'événements rejoués).
 * Pendant la revanche, chaque équipe lue par ReadTrainer dans cette arène
 * prend +5 niveaux par palier (niveau 100 au plus) : évolutions par niveau,
 * et par pierre ou échange à partir de +10 ; capacités recalculées comme le
 * jeu (capacités de base + apprises jusqu'au niveau), le coup spécial du
 * champion est gardé ; statistiques recalculées ; argent +20 % par palier.
 * Victoire contre le champion (TrainerBattleVictory) : palier suivant ouvert,
 * revanche terminée. Défaite : la revanche reste en cours.
 *
 * État dans la sauvegarde, drapeaux d'événement libres communs aux trois jeux
 * (bloc $790-$800, entre Sylphe SARL et le Manoir) :
 *   $7A0 + 3 x arène : plus haut palier battu (0-5) ;
 *   $7B8-$7BB : arène en revanche + 1 (0 = aucune) ; $7BC-$7BE : son palier.
 */
#include "solo_gym1.h"

#include "solo_gen1.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern "C" {
#include "gbrt_native_patch.h"
}

namespace solo {

int jessica_level(GBContext* ctx, int game); /* solo_npc.cpp : 50, ou 70 au 2e événement */

const Gym1 kGyms1[GYM1_COUNT] = {
    {0x36, 200 + 0x22, 119, 114, 1, 2, 10, "BROCK"},
    {0x41, 200 + 0x23, 191, 186, 2, 2, 12, "MISTY"},
    {0x5C, 200 + 0x24, 359, 354, 3, 7, 14, "LT.SURGE"},
    {0x86, 200 + 0x25, 425, 426, 7, 7, 15, "ERIKA"},
    {0x9D, 200 + 0x26, 601, 602, 6, 2, 15, "KOGA"},
    {0xB2, 200 + 0x28, 865, 866, 7, 7, 16, "SABRINA"},
    {0xA6, 200 + 0x27, 665, 666, 7, 19, 16, "BLAINE"},
    {0x2D, 200 + 0x1D, 81, 82, 8, 19, 16, "GIOVANNI"},
};

const Gym1& gym1(int g) { return kGyms1[g]; }

namespace {

constexpr int FLAG_TIERS = 0x7A0, FLAG_ACTIVE_GYM = 0x7B8, FLAG_ACTIVE_TIER = 0x7BC;
constexpr int VIRIDIAN = 7;

bool flag(GBContext* ctx, const Symbols& s, int i) {
    return (gb_read8(ctx, (uint16_t)(s.wEventFlags + i / 8)) >> (i % 8)) & 1;
}
void set_flag(GBContext* ctx, const Symbols& s, int i, bool v) {
    const uint16_t a = (uint16_t)(s.wEventFlags + i / 8);
    const uint8_t b = gb_read8(ctx, a);
    gb_write8(ctx, a, v ? (uint8_t)(b | (1u << (i % 8))) : (uint8_t)(b & ~(1u << (i % 8))));
}
int get_bits(GBContext* ctx, const Symbols& s, int first, int n) {
    int v = 0;
    for (int k = 0; k < n; k++) v |= (flag(ctx, s, first + k) ? 1 : 0) << k;
    return v;
}
void put_bits(GBContext* ctx, const Symbols& s, int first, int n, int v) {
    for (int k = 0; k < n; k++) set_flag(ctx, s, first + k, (v >> k) & 1);
}

/* --- Données du jeu en ROM ------------------------------------------------ */
constexpr int MON_TYPE1 = 5, MON_CATCH = 7, MON_MOVES = 8, MON_STATEXP = 17, MON_DVS = 27, MON_PP = 29;
constexpr int MON_MAXHP = 34;
constexpr int BASE_DATA_SIZE = 28, BASE_TYPE1 = 6, BASE_CATCH = 8, BASE_MOVES = 15;
constexpr int MOVE_LENGTH = 6, MOVE_PP = 5;
constexpr uint8_t EVOLVE_LEVEL = 1, EVOLVE_ITEM = 2, EVOLVE_TRADE = 3;

struct Rom {
    const uint8_t* p;
    size_t n;
    uint8_t at(size_t o) const { return o < n ? p[o] : 0; }
};
size_t bank_ptr(SoloFar table, uint16_t ptr) { return (size_t)table.bank * 0x4000u + (ptr - 0x4000u); }

/* Données de base (Pokédex n) ; 0 si absentes (Mew de Rouge/Bleu, à part). */
size_t base_of(int game, const Symbols& s, const Rom& r, uint8_t species) {
    const uint8_t dex = pokedex_number(game, r.p, r.n, species);
    if (dex == 0 || dex > 151 || (dex == 151 && game != GAME_YELLOW)) return 0;
    return rom_offset(s.BaseStats) + (size_t)(dex - 1) * BASE_DATA_SIZE;
}
/* Évolutions puis capacités apprises de l'espèce (index interne). */
size_t evos_of(const Symbols& s, const Rom& r, uint8_t species) {
    const size_t e = rom_offset(s.EvosMovesPointerTable) + (size_t)(species - 1) * 2;
    return bank_ptr(s.EvosMovesPointerTable, (uint16_t)(r.at(e) | (r.at(e + 1) << 8)));
}
size_t learnset_of(const Symbols& s, const Rom& r, uint8_t species) {
    size_t o = evos_of(s, r, species);
    for (int guard = 0; guard < 16 && r.at(o) != 0; guard++)
        o += r.at(o) == EVOLVE_ITEM ? 4 : 3;
    return o + 1;
}

uint8_t evolve(const Symbols& s, const Rom& r, uint8_t species, int level, bool stones_and_trades) {
    for (int step = 0; step < 3; step++) {
        size_t o = evos_of(s, r, species);
        uint8_t next = 0;
        for (int guard = 0; guard < 8 && r.at(o) != 0 && !next; guard++) {
            const uint8_t kind = r.at(o);
            if (kind == EVOLVE_LEVEL) {
                if (level >= r.at(o + 1)) next = r.at(o + 2);
                o += 3;
            } else if (kind == EVOLVE_ITEM) {
                if (stones_and_trades && level >= r.at(o + 2)) next = r.at(o + 3);
                o += 4;
            } else {
                if (stones_and_trades && level >= r.at(o + 1)) next = r.at(o + 2);
                o += 3;
            }
        }
        if (!next) break;
        species = next;
    }
    return species;
}

/* Capacités naturelles au niveau donné (comme WriteMonMoves). */
void natural_moves(int game, const Symbols& s, const Rom& r, uint8_t species, int level, uint8_t out[4]) {
    memset(out, 0, 4);
    const size_t base = base_of(game, s, r, species);
    if (base)
        for (int k = 0; k < 4; k++) out[k] = r.at(base + BASE_MOVES + k);
    size_t o = learnset_of(s, r, species);
    for (int guard = 0; guard < 64 && r.at(o) != 0; guard++, o += 2) {
        if (r.at(o) > level) continue;
        const uint8_t mv = r.at(o + 1);
        bool known = false;
        for (int k = 0; k < 4; k++) known = known || out[k] == mv;
        if (known) continue;
        int slot = -1;
        for (int k = 0; k < 4 && slot < 0; k++)
            if (out[k] == 0) slot = k;
        if (slot < 0) {
            memmove(out, out + 1, 3);
            slot = 3;
        }
        out[slot] = mv;
    }
}
bool knows_naturally(int game, const Symbols& s, const Rom& r, uint8_t species, int level, uint8_t mv) {
    const size_t base = base_of(game, s, r, species);
    if (base)
        for (int k = 0; k < 4; k++)
            if (r.at(base + BASE_MOVES + k) == mv) return true;
    size_t o = learnset_of(s, r, species);
    for (int guard = 0; guard < 64 && r.at(o) != 0; guard++, o += 2)
        if (r.at(o) <= level && r.at(o + 1) == mv) return true;
    return false;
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

void write_mon(GBContext* ctx, int game, const Symbols& s, const Rom& r, int i, uint8_t sp2, int nl,
               const uint8_t moves[4]);

/* Un Pokémon de l'équipe adverse, +bonus niveaux. */
void scale_mon(GBContext* ctx, int game, const Symbols& s, const Rom& r, int i, int bonus, bool stones) {
    const uint16_t mon = (uint16_t)(s.wEnemyMons + i * PARTYMON_LENGTH);
    const uint8_t sp = gb_read8(ctx, mon);
    const int level = gb_read8(ctx, (uint16_t)(mon + MON_LEVEL));
    if (!base_of(game, s, r, sp)) return;
    const int nl = level + bonus > 100 ? 100 : level + bonus;
    const uint8_t sp2 = evolve(s, r, sp, nl, stones);
    const size_t base = base_of(game, s, r, sp2);
    if (!base) return;

    uint8_t old_moves[4], moves[4];
    for (int k = 0; k < 4; k++) old_moves[k] = gb_read8(ctx, (uint16_t)(mon + MON_MOVES + k));
    natural_moves(game, s, r, sp2, nl, moves);
    for (int k = 0; k < 4; k++) /* coup spécial (champions) : gardé à sa place */
        if (old_moves[k] && !knows_naturally(game, s, r, sp, level, old_moves[k])) moves[k] = old_moves[k];
    write_mon(ctx, game, s, r, i, sp2, nl, moves);
}

/* Écrit le Pokémon i de l'équipe adverse : espèce, niveau, types, capacités
 * et PP, statistiques (DV et exp. stat gardés). */
void write_mon(GBContext* ctx, int game, const Symbols& s, const Rom& r, int i, uint8_t sp2, int nl,
               const uint8_t moves[4]) {
    const uint16_t mon = (uint16_t)(s.wEnemyMons + i * PARTYMON_LENGTH);
    const size_t base = base_of(game, s, r, sp2);
    if (!base) return;
    gb_write8(ctx, mon, sp2);
    gb_write8(ctx, (uint16_t)(s.wEnemyPartyCount + 1 + i), sp2);
    gb_write8(ctx, (uint16_t)(mon + MON_BOX_LEVEL), (uint8_t)nl);
    gb_write8(ctx, (uint16_t)(mon + MON_LEVEL), (uint8_t)nl);
    gb_write8(ctx, (uint16_t)(mon + MON_TYPE1), r.at(base + BASE_TYPE1));
    gb_write8(ctx, (uint16_t)(mon + MON_TYPE1 + 1), r.at(base + BASE_TYPE1 + 1));
    gb_write8(ctx, (uint16_t)(mon + MON_CATCH), r.at(base + BASE_CATCH));
    for (int k = 0; k < 4; k++) {
        gb_write8(ctx, (uint16_t)(mon + MON_MOVES + k), moves[k]);
        const uint8_t pp = moves[k] ? r.at(rom_offset(s.Moves) + (size_t)(moves[k] - 1) * MOVE_LENGTH + MOVE_PP) : 0;
        gb_write8(ctx, (uint16_t)(mon + MON_PP + k), pp);
    }
    /* statistiques : (((base + DV) x 2 + ceil(sqrt(exp. stat)) / 4) x niv) / 100 + 5 ; PV + niv + 10 */
    const uint8_t d0 = gb_read8(ctx, (uint16_t)(mon + MON_DVS)), d1 = gb_read8(ctx, (uint16_t)(mon + MON_DVS + 1));
    const int atk = d0 >> 4, def = d0 & 15, spd = d1 >> 4, spc = d1 & 15;
    const int dv[5] = {(atk & 1) << 3 | (def & 1) << 2 | (spd & 1) << 1 | (spc & 1), atk, def, spd, spc};
    for (int k = 0; k < 5; k++) {
        const unsigned se = (unsigned)(gb_read8(ctx, (uint16_t)(mon + MON_STATEXP + 2 * k)) << 8 |
                                       gb_read8(ctx, (uint16_t)(mon + MON_STATEXP + 2 * k + 1)));
        const unsigned b = r.at(base + 1 + k);
        unsigned v = (((b + dv[k]) * 2 + (isqrt_ceil(se) >> 2)) * nl) / 100;
        v += k == 0 ? (unsigned)nl + 10 : 5;
        write16be(ctx, (uint16_t)(mon + MON_MAXHP + 2 * k), v);
        if (k == 0) write16be(ctx, (uint16_t)(mon + MON_HP), v);
    }
}

/* --- Palier maximal : un Pokémon de plus ------------------------------------
 * Champion : un (semi-)légendaire de son type ; dresseurs : un Pokémon fort du
 * type de l'arène (choisi selon l'équipe). Niveau : le plus fort de l'équipe + 1.
 * Équipe pleine : il remplace le plus faible. Numéros du Pokédex. */
const uint8_t kLegend1[GYM1_COUNT] = {142, 131, 145, 3, 94, 150, 146, 112};
const uint8_t kExtra1[GYM1_COUNT][4] = {
    {76, 139, 141, 112}, /* Roche : Grolem, Amonistar, Kabutops, Rhinoféros */
    {130, 121, 91, 134}, /* Eau : Léviator, Staross, Crustabri, Aquali */
    {26, 125, 135, 82},  /* Électrik : Raichu, Élektek, Voltali, Magnéton */
    {45, 71, 103, 114},  /* Plante : Rafflesia, Empiflor, Noadkoko, Saquedeneu */
    {34, 31, 89, 110},   /* Poison : Nidoking, Nidoqueen, Grotadmorv, Smogogo */
    {65, 97, 80, 122},   /* Psy : Alakazam, Hypnomade, Flagadoss, M. Mime */
    {59, 6, 38, 136},    /* Feu : Arcanin, Dracaufeu, Feunard, Pyroli */
    {51, 34, 105, 28},   /* Sol : Triopikeur, Nidoking, Ossatueur, Sablaireau */
};

uint8_t internal_of(int game, const Rom& r, int dex) {
    for (int sp = 1; sp <= 190; sp++)
        if (pokedex_number(game, r.p, r.n, (uint8_t)sp) == dex) return (uint8_t)sp;
    return 0;
}

/* Ajoute (ou met à la place du plus faible) le Pokémon du palier maximal. */
void add_top_tier_mon(GBContext* ctx, int game, const Symbols& s, const Rom& r, int g, bool leader) {
    const int n = gb_read8(ctx, s.wEnemyPartyCount);
    if (n < 1 || n > PARTY_LENGTH) return;
    int strongest = 0, weakest = 0;
    for (int i = 0; i < n; i++) {
        const int lv = gb_read8(ctx, (uint16_t)(s.wEnemyMons + i * PARTYMON_LENGTH + MON_LEVEL));
        if (lv > strongest) strongest = lv;
        if (lv < gb_read8(ctx, (uint16_t)(s.wEnemyMons + weakest * PARTYMON_LENGTH + MON_LEVEL))) weakest = i;
    }
    const int first = gb_read8(ctx, (uint16_t)(s.wEnemyPartyCount + 1));
    const uint8_t sp = internal_of(game, r, leader ? kLegend1[g] : kExtra1[g][(first + n) % 4]);
    if (!sp || !base_of(game, s, r, sp)) return;
    int slot = weakest;
    if (n < PARTY_LENGTH) {
        slot = n;
        for (int b = 0; b < PARTYMON_LENGTH; b++) /* DV, exp. stat, etc. du dernier */
            gb_write8(ctx, (uint16_t)(s.wEnemyMons + n * PARTYMON_LENGTH + b),
                      gb_read8(ctx, (uint16_t)(s.wEnemyMons + (n - 1) * PARTYMON_LENGTH + b)));
        gb_write8(ctx, s.wEnemyPartyCount, (uint8_t)(n + 1));
        gb_write8(ctx, (uint16_t)(s.wEnemyPartyCount + 2 + n), 0xFF);
    }
    const int nl = strongest + 1 > 100 ? 100 : strongest + 1;
    uint8_t moves[4];
    natural_moves(game, s, r, sp, nl, moves);
    write_mon(ctx, game, s, r, slot, sp, nl, moves);
    fprintf(stderr, "[SOLO] Arène : palier max, %s n°%d niv. %d\n", leader ? "légendaire" : "renfort", sp, nl);
}

/* --- Étoiles des paliers sur la carte de dresseur (Rouge / Bleu / Jaune) ---
 * Juste avant la palette de la carte (RunPaletteCommand, SET_PAL_TRAINER_CARD),
 * les badges sont déjà dans wTileMap. À côté du numéro de chaque badge, trois
 * cases libres : une petite étoile par palier battu (deux par case) ; les cinq
 * paliers : une grosse étoile entre deux paires de petites. Motifs écrits dans
 * les tuiles $70-$72 (noms des champions effacés, inutilisés). */
constexpr uint8_t SET_PAL_TRAINER_CARD = 0x0D, STAR_TILE = 0x70;
const uint8_t kStarTiles[3 * 16] = {0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0xE0, 0xE0, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x44, 0x44, 0xEE, 0xEE, 0xAA, 0xAA, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x10, 0x10, 0x10, 0xFE, 0xFE, 0x7C, 0x7C, 0x38, 0x38, 0x6C, 0x6C, 0xC6, 0xC6, 0x00, 0x00};

void draw_badge_stars(GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    if (!ctx->vram) return;
    for (int b = 0; b < 3 * 16; b++) /* tuiles $70-$72 : vChars2 ($9000 + n x 16) */
        ctx->vram[0x1000 + (STAR_TILE & 0x7F) * 16 + b] = kStarTiles[b];
    for (int g = 0; g < GYM1_COUNT; g++) {
        const int best = gym1_best(ctx, game, g);
        if (best <= 0) continue;
        const int row = g < 4 ? 11 : 14, x = 2 + 4 * (g % 4);
        uint8_t t[3] = {0, 0, 0};
        if (best >= GYM1_MAX_TIER) {
            t[0] = STAR_TILE + 1; t[1] = STAR_TILE + 2; t[2] = STAR_TILE + 1;
        } else {
            for (int k = 0; k < 3; k++) {
                const int n = best - 2 * k; /* étoiles restantes pour cette case */
                if (n >= 2) t[k] = STAR_TILE + 1;
                else if (n == 1) t[k] = STAR_TILE;
            }
        }
        for (int k = 0; k < 3; k++)
            if (t[k]) gb_write8(ctx, (uint16_t)(s.wTileMap + row * 20 + x + 1 + k), t[k]);
    }
}

int bcd_get(GBContext* ctx, uint16_t a, int n);
void bcd_put(GBContext* ctx, uint16_t a, int n, int v);

/* Équipe imposée : n Pokémon (numéros du Pokédex) aux niveaux donnés, nom
 * affiché à la place de la classe ; argent = base x niveau du dernier. */
void custom_team(GBContext* ctx, int game, const Symbols& s, const Rom& r, const uint8_t* dex, const int* lv, int count,
                 const char* name) {
    const int n = gb_read8(ctx, s.wEnemyPartyCount);
    if (n < 1 || count < 1 || count > PARTY_LENGTH) return;
    for (int i = 1; i < count; i++) /* données (DV...) du premier */
        for (int b = 0; b < PARTYMON_LENGTH; b++)
            gb_write8(ctx, (uint16_t)(s.wEnemyMons + i * PARTYMON_LENGTH + b), gb_read8(ctx, (uint16_t)(s.wEnemyMons + b)));
    gb_write8(ctx, s.wEnemyPartyCount, (uint8_t)count);
    gb_write8(ctx, (uint16_t)(s.wEnemyPartyCount + 1 + count), 0xFF);
    for (int i = 0; i < count; i++) {
        const uint8_t sp = internal_of(game, r, dex[i]);
        if (!sp) continue;
        uint8_t moves[4];
        natural_moves(game, s, r, sp, lv[i], moves);
        write_mon(ctx, game, s, r, i, sp, lv[i], moves);
    }
    const int last = lv[count - 1];
    gb_write8(ctx, s.wCurEnemyLevel, (uint8_t)last);
    long money = (long)bcd_get(ctx, s.wTrainerBaseMoney, 2) * last;
    if (money > 999999) money = 999999;
    bcd_put(ctx, s.wAmountMoneyWon, 3, (int)money);
    const std::vector<uint8_t> nm = encode(name);
    size_t k = 0;
    for (; k < nm.size() && k < 12; k++) gb_write8(ctx, (uint16_t)(s.wTrainerName + k), nm[k]);
    gb_write8(ctx, (uint16_t)(s.wTrainerName + k), 0x50);
    fprintf(stderr, "[SOLO] %s : %d Pokémon, niv. %d max\n", name, count, last);
}

/* Équipe de Jessica : 6 Pokémon variés, niveau 50 au 1er événement (le niveau
 * du joueur + 5 était beaucoup trop fort), 70 au 2e (choix de l'utilisateur). */
void jessica_team(GBContext* ctx, int game, const Symbols& s, const Rom& r) {
    static const uint8_t kDex[6] = {130, 65, 59, 143, 135, 149}; /* Léviator, Alakazam, Arcanin, Ronflex, Voltali, Dracolosse */
    const int nl = jessica_level(ctx, game);
    const int lv[6] = {nl, nl, nl, nl, nl, nl};
    custom_team(ctx, game, s, r, kDex, lv, 6, "JESSICA");
}

int bcd_get(GBContext* ctx, uint16_t a, int n) {
    int v = 0;
    for (int k = 0; k < n; k++) {
        const uint8_t b = gb_read8(ctx, (uint16_t)(a + k));
        v = v * 100 + (b >> 4) * 10 + (b & 15);
    }
    return v;
}
void bcd_put(GBContext* ctx, uint16_t a, int n, int v) {
    for (int k = n - 1; k >= 0; k--) {
        const int two = v % 100;
        v /= 100;
        gb_write8(ctx, (uint16_t)(a + k), (uint8_t)((two / 10) << 4 | (two % 10)));
    }
}

}  // namespace

/* Équipe imposée (arc NEXUS, solo_npc.cpp). */
void custom_team_dex(GBContext* ctx, int game, const uint8_t* dex, const int* lv, int count, const char* name) {
    if (!ctx->rom) return;
    custom_team(ctx, game, symbols(game), Rom{ctx->rom, ctx->rom_size}, dex, lv, count, name);
}

/* --- État des revanches (drapeaux de la sauvegarde) ------------------------ */

int gym1_here(GBContext* ctx, int game) {
    if (game_gen(game) != 1) return -1;
    const uint8_t map = gb_read8(ctx, symbols(game).wCurMap);
    for (int g = 0; g < GYM1_COUNT; g++)
        if (kGyms1[g].map == map) return g;
    return -1;
}

bool gym1_leader_beaten(GBContext* ctx, int game, int g) { return flag(ctx, symbols(game), kGyms1[g].leader_event); }

int gym1_best(GBContext* ctx, int game, int g) {
    const int v = get_bits(ctx, symbols(game), FLAG_TIERS + 3 * g, 3);
    return v > GYM1_MAX_TIER ? GYM1_MAX_TIER : v;
}
/* Plus haut palier qu'on peut choisir (+5 ouvert d'office). */
int gym1_max_tier(GBContext* ctx, int game, int g) {
    const int t = gym1_best(ctx, game, g) + 1;
    return t > GYM1_MAX_TIER ? GYM1_MAX_TIER : t;
}

/* Palier de la revanche en cours dans l'arène g, -1 si aucune. */
int gym1_active_tier(GBContext* ctx, int game, int g) {
    const Symbols& s = symbols(game);
    if (get_bits(ctx, s, FLAG_ACTIVE_GYM, 4) != g + 1) return -1;
    const int t = get_bits(ctx, s, FLAG_ACTIVE_TIER, 3);
    return t > GYM1_MAX_TIER ? GYM1_MAX_TIER : t;
}

/* Revanche acceptée : dresseurs de nouveau combattables, état enregistré.
 * Renvoie vrai s'il faut faire réapparaître le champion (Giovanni). */
bool gym1_start(GBContext* ctx, int game, int g, int tier) {
    const Symbols& s = symbols(game);
    const Gym1& gy = kGyms1[g];
    for (int k = 0; k < gy.trainer_count; k++) set_flag(ctx, s, gy.trainer_first + k, false);
    put_bits(ctx, s, FLAG_ACTIVE_GYM, 4, g + 1);
    put_bits(ctx, s, FLAG_ACTIVE_TIER, 3, tier);
    fprintf(stderr, "[SOLO] Arène : revanche contre %s (+%d niveaux)\n", gy.leader, 5 * tier);
    return g == VIRIDIAN;
}

void gym1_stop(GBContext* ctx, int game) {
    const Symbols& s = symbols(game);
    /* fin du défi (victoire ou annulation) : dresseurs de l'arène de nouveau
     * « battus », jusqu'à la prochaine revanche */
    const int a = get_bits(ctx, s, FLAG_ACTIVE_GYM, 4);
    if (a >= 1 && a <= GYM1_COUNT)
        for (int k = 0; k < kGyms1[a - 1].trainer_count; k++) set_flag(ctx, s, kGyms1[a - 1].trainer_first + k, true);
    put_bits(ctx, s, FLAG_ACTIVE_GYM, 4, 0);
    put_bits(ctx, s, FLAG_ACTIVE_TIER, 3, 0);
}

/* TOGGLE_VIRIDIAN_GYM_GIOVANNI (pret : commentaires en hexadécimal) */
uint8_t gym1_giovanni_toggle(int game) { return game == GAME_YELLOW ? 0x31 : 0x32; }

}  // namespace solo

using namespace solo;

namespace solo {
void gym1_leader_beaten_in_rematch(GBContext* ctx, int game, int g, int tier); /* solo_npc.cpp */
bool jessica_battle(GBContext* ctx, int game);                                 /* solo_npc.cpp */
int jessica_level(GBContext* ctx, int game);
void jessica_won(GBContext* ctx, int game);
bool quest_battle_team(GBContext* ctx, int game); /* solo_npc.cpp : arc NEXUS */
bool quest_battle_won(GBContext* ctx, int game);
void gym2_trainer_read(GBContext* ctx, int game);                    /* solo_gym2.cpp */
void gym2_trainer_won(GBContext* ctx, int game);
}

/* Après ReadTrainer : pendant une revanche, équipes de l'arène +5 niveaux par palier. */
extern "C" GBNativeStatus solo_trainer_read(GBNativeCall* call, int game) {
    if (game < 0 || game >= GB_GAME_COUNT) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    if (game_gen(game) == 2) {
        gym2_trainer_read(ctx, game);
        return GB_NATIVE_STATUS_OK;
    }
    if (ctx->rom && jessica_battle(ctx, game)) {
        jessica_team(ctx, game, symbols(game), Rom{ctx->rom, ctx->rom_size});
        return GB_NATIVE_STATUS_OK;
    }
    if (ctx->rom && quest_battle_team(ctx, game)) return GB_NATIVE_STATUS_OK;
    const int g = gym1_here(ctx, game);
    if (g < 0 || !ctx->rom) return GB_NATIVE_STATUS_OK;
    const int tier = gym1_active_tier(ctx, game, g);
    if (tier <= 0) return GB_NATIVE_STATUS_OK;
    const Symbols& s = symbols(game);
    const Rom r{ctx->rom, ctx->rom_size};
    const int n = gb_read8(ctx, s.wEnemyPartyCount);
    if (n < 1 || n > PARTY_LENGTH) return GB_NATIVE_STATUS_OK;
    for (int i = 0; i < n; i++) scale_mon(ctx, game, s, r, i, 5 * tier, tier >= 2);
    if (tier >= GYM1_MAX_TIER)
        add_top_tier_mon(ctx, game, s, r, g, gb_read8(ctx, s.wCurOpponent) == kGyms1[g].opp);
    /* argent : base x niveau du dernier Pokémon, +20 % par palier */
    const int n2 = gb_read8(ctx, s.wEnemyPartyCount);
    const int last = gb_read8(ctx, (uint16_t)(s.wEnemyMons + (n2 - 1) * PARTYMON_LENGTH + MON_LEVEL));
    gb_write8(ctx, s.wCurEnemyLevel, (uint8_t)last);
    long money = (long)bcd_get(ctx, s.wTrainerBaseMoney, 2) * last * (100 + 20 * tier) / 100;
    if (money > 999999) money = 999999;
    bcd_put(ctx, s.wAmountMoneyWon, 3, (int)money);
    fprintf(stderr, "[SOLO] Arène : équipe +%d niveaux, %ld P\n", 5 * tier, money);
    return GB_NATIVE_STATUS_OK;
}

/* Après TrainerBattleVictory : champion battu pendant une revanche -> palier suivant. */
extern "C" GBNativeStatus solo_trainer_won(GBNativeCall* call, int game) {
    if (game < 0 || game >= GB_GAME_COUNT) return GB_NATIVE_STATUS_OK;
    GBContext* ctx = gb_native_context(call);
    if (game_gen(game) == 2) {
        gym2_trainer_won(ctx, game);
        return GB_NATIVE_STATUS_OK;
    }
    if (jessica_battle(ctx, game)) {
        jessica_won(ctx, game);
        return GB_NATIVE_STATUS_OK;
    }
    if (quest_battle_won(ctx, game)) return GB_NATIVE_STATUS_OK;
    const int g = gym1_here(ctx, game);
    if (g < 0) return GB_NATIVE_STATUS_OK;
    const int tier = gym1_active_tier(ctx, game, g);
    const Symbols& s = symbols(game);
    if (tier < 0 || gb_read8(ctx, s.wCurOpponent) != kGyms1[g].opp) return GB_NATIVE_STATUS_OK;
    if (tier > gym1_best(ctx, game, g)) put_bits(ctx, s, FLAG_TIERS + 3 * g, 3, tier);
    gym1_stop(ctx, game);
    gb_write8(ctx, s.wGymLeaderNo, 0);
    gym1_leader_beaten_in_rematch(ctx, game, g, tier);
    fprintf(stderr, "[SOLO] Arène : %s battu à +%d niveaux\n", kGyms1[g].leader, 5 * tier);
    return GB_NATIVE_STATUS_OK;
}

/* Victoire contre un dresseur, au début d'une routine appelée seulement après
 * une victoire (Gen 1 : PrintEndBattleText, Gen 2 : PlayVictoryMusic). Les
 * routines de victoire elles-mêmes ne sont atteintes que par « jp z » : le
 * recompilateur en fait un saut interne et un crochet posé dessus ne part jamais. */
extern "C" GBNativeReplaceResult solo_victory(GBNativeCall* call, int game) {
    (void)solo_trainer_won(call, game);
    return gb_native_call_original(call);
}

namespace solo {
void gym2_win_text(GBContext* ctx, int game); /* solo_gym2.cpp */
}

/* Gen 1 : avant IsItemInBag. L'arène de Cramois'Île n'est ouverte que si la
 * CLÉ SECRÈTE est dans le Sac (CinnabarIslandDefaultScript) : Auguste battu,
 * elle reste ouverte pour les revanches, clé ou pas (rangée au PC, perdue...). */
extern "C" GBNativeReplaceResult solo_item_in_bag(GBNativeCall* call, int game) {
    constexpr uint8_t MAP_CINNABAR_ISLAND = 0x08, SECRET_KEY = 0x2B;
    constexpr int BLAINE = 6;
    GBContext* ctx = gb_native_context(call);
    if (game < 0 || game >= GB_GAME_COUNT || game_gen(game) != 1 || ctx->b != SECRET_KEY ||
        gb_read8(ctx, symbols(game).wCurMap) != MAP_CINNABAR_ISLAND || !gym1_leader_beaten(ctx, game, BLAINE))
        return gb_native_call_original(call);
    /* « dans le Sac » : b = quantité, a = b, Z effacé (comme and a) */
    ctx->b = 1;
    ctx->a = 1;
    ctx->f_z = 0;
    ctx->f_n = 0;
    ctx->f_h = 1;
    ctx->f_c = 0;
    gb_pack_flags(ctx);
    gb_ret(ctx);
    gb_tick(ctx, 24);
    return GB_NATIVE_REPLACE_HANDLED;
}

/* Gen 1 : avant RunPaletteCommand ; carte de dresseur -> étoiles des paliers. */
extern "C" GBNativeReplaceResult solo_palette_cmd(GBNativeCall* call, int game) {
    GBContext* ctx = gb_native_context(call);
    if (game >= 0 && game < GB_GAME_COUNT && game_gen(game) == 1 && ctx->b == SET_PAL_TRAINER_CARD)
        draw_badge_stars(ctx, game);
    return gb_native_call_original(call);
}

/* Gen 2 : avant PrintWinLossText (texte du dresseur battu, dans le combat). */
extern "C" GBNativeReplaceResult solo_win_text(GBNativeCall* call, int game) {
    if (game >= 0 && game < GB_GAME_COUNT) gym2_win_text(gb_native_context(call), game);
    return gb_native_call_original(call);
}
