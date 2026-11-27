#include "solo_convert.h"

#include <string.h>

namespace solo {

namespace {

constexpr uint8_t MAX_GEN1_MOVE = 0xA5; /* STRUGGLE */
constexpr uint8_t BASE_HAPPINESS = 70;

/* Une ROM de la génération demandée (de préférence celle du jeu donné). */
int pick_rom(const RomSet& roms, int preferred, int gen) {
    if (preferred >= 0 && game_gen(preferred) == gen && roms.rom[preferred]) return preferred;
    for (int g = 0; g < GAME_COUNT; g++) {
        if (game_gen(g) == gen && roms.rom[g]) return g;
    }
    return -1;
}

int ceil_sqrt(int v) {
    int s = 0;
    while (s * s < v && s < 255) s++;
    return s;
}

int calc_stat(int base, int dv, int statexp, int level, bool is_hp) {
    const int v = (((base + dv) * 2 + ceil_sqrt(statexp) / 4) * level) / 100;
    return is_hp ? v + level + 10 : v + 5;
}

void put16(uint8_t* p, int v) {
    if (v > 999) v = 999;
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

int get16(const uint8_t* p) { return (p[0] << 8) | p[1]; }

/* DVs : octet 0 = Att/Déf, octet 1 = Vit/Spé ; PV dérivé des bits faibles. */
struct Dvs {
    int hp, atk, def, spd, spc;
};

Dvs read_dvs(const uint8_t* d) {
    Dvs v;
    v.atk = d[0] >> 4;
    v.def = d[0] & 15;
    v.spd = d[1] >> 4;
    v.spc = d[1] & 15;
    v.hp = ((v.atk & 1) << 3) | ((v.def & 1) << 2) | ((v.spd & 1) << 1) | (v.spc & 1);
    return v;
}

/* Statistiques de base Gen 1 : PV, Att, Déf, Vit, Spé, Type1, Type2 */
bool gen1_base(const RomSet& roms, int game, uint8_t dex, uint8_t out[8]) {
    const uint8_t* rom = roms.rom[game];
    size_t off;
    if (dex == 151 && game != GAME_YELLOW) {
        off = rom_offset({0x01, 0x425B}); /* MewBaseStats (Rouge/Bleu) */
    } else {
        off = rom_offset(symbols(game).BaseStats) + (size_t)(dex - 1) * 28u;
    }
    if (off + 9 > roms.size[game] || rom[off] != dex) return false;
    memcpy(out, rom + off + 1, 8); /* hp atk def spd spc type1 type2 catch */
    return true;
}

/* Statistiques de base Gen 2 : PV, Att, Déf, Vit, AttSpé, DéfSpé */
bool gen2_base(const RomSet& roms, int game, uint8_t dex, uint8_t out[6]) {
    const uint8_t* rom = roms.rom[game];
    const size_t off = rom_offset(symbols2(game).BaseData) + (size_t)(dex - 1) * 32u;
    if (off + 7 > roms.size[game] || rom[off] != dex) return false;
    memcpy(out, rom + off + 1, 6);
    return true;
}

uint8_t catch_rate_to_item(const RomSet& roms, int game, uint8_t catch_rate) {
    const uint8_t* rom = roms.rom[game];
    size_t off = rom_offset(symbols2(game).TimeCapsule_CatchRateItems);
    for (int i = 0; i < 32 && off + 1 < roms.size[game]; i++, off += 2) {
        if (rom[off] == 0) break;
        if (rom[off] == catch_rate) return rom[off + 1];
    }
    return catch_rate;
}

}  // namespace

uint8_t mon_dex(const Mon& m, int game, const RomSet& roms) {
    if (m.gen == 2) return m.species();
    const int r = pick_rom(roms, game, 1);
    return r < 0 ? 0 : pokedex_number(r, roms.rom[r], roms.size[r], m.species());
}

bool can_send(const Mon& m, int src_game, int dst_game, std::string* why) {
    if (game_gen(src_game) != 2 || game_gen(dst_game) != 1) return true;
    if (m.species() == 0 || m.species() > 151) {
        if (why) *why = "seuls les Pok\xC3\xA9mon n\xC2\xB0" "1 \xC3\xA0 151 peuvent aller en 1re g\xC3\xA9n\xC3\xA9ration";
        return false;
    }
    for (int i = 0; i < 4; i++) {
        if (m.data[MON2_MOVES + i] > MAX_GEN1_MOVE) {
            if (why) *why = "il conna\xC3\xAEt une attaque de 2e g\xC3\xA9n\xC3\xA9ration";
            return false;
        }
    }
    return true;
}

bool convert_mon(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why) {
    const int sg = game_gen(src_game), dg = game_gen(dst_game);
    if (sg == dg) {
        *out = m;
        return true;
    }
    if (!can_send(m, src_game, dst_game, why)) return false;
    Mon r;
    memcpy(r.ot, m.ot, NAME_LENGTH);
    memcpy(r.nick, m.nick, NAME_LENGTH);
    const uint8_t* s = m.data;
    uint8_t* d = r.data;

    if (sg == 1) { /* ---- Gen 1 -> Gen 2 ---- */
        const int r1 = pick_rom(roms, src_game, 1);
        const int r2 = pick_rom(roms, dst_game, 2);
        if (r1 < 0 || r2 < 0) { if (why) *why = "ROM manquante"; return false; }
        const uint8_t dex = pokedex_number(r1, roms.rom[r1], roms.size[r1], s[0]);
        uint8_t base[6];
        if (dex == 0 || !gen2_base(roms, r2, dex, base)) { if (why) *why = "esp\xC3\xA8" "ce inconnue"; return false; }
        r.gen = 2;
        d[0] = dex;
        d[1] = catch_rate_to_item(roms, r2, s[7]);
        memcpy(d + 2, s + 8, 4);    /* attaques */
        memcpy(d + 6, s + 12, 2);   /* ID dresseur */
        memcpy(d + 8, s + 14, 3);   /* expérience */
        memcpy(d + 11, s + 17, 10); /* EV (stat exp) */
        memcpy(d + 21, s + 27, 2);  /* DVs */
        memcpy(d + 23, s + 29, 4);  /* PP */
        d[27] = BASE_HAPPINESS;
        d[28] = 0;                  /* Pokérus */
        d[29] = d[30] = 0;          /* données de capture */
        const int level = s[33];
        d[31] = (uint8_t)level;
        d[32] = s[4];               /* statut */
        d[33] = 0;
        const Dvs dv = read_dvs(s + 27);
        const int maxhp = calc_stat(base[0], dv.hp, get16(s + 17), level, true);
        int hp = get16(s + 1);
        if (hp > maxhp) hp = maxhp;
        put16(d + 34, hp);
        put16(d + 36, maxhp);
        put16(d + 38, calc_stat(base[1], dv.atk, get16(s + 19), level, false));
        put16(d + 40, calc_stat(base[2], dv.def, get16(s + 21), level, false));
        put16(d + 42, calc_stat(base[3], dv.spd, get16(s + 23), level, false));
        put16(d + 44, calc_stat(base[4], dv.spc, get16(s + 25), level, false));
        put16(d + 46, calc_stat(base[5], dv.spc, get16(s + 25), level, false));
    } else {       /* ---- Gen 2 -> Gen 1 ---- */
        const int r1 = pick_rom(roms, dst_game, 1);
        if (r1 < 0) { if (why) *why = "ROM manquante"; return false; }
        const uint8_t dex = s[0];
        const uint8_t internal = internal_index(r1, roms.rom[r1], roms.size[r1], dex);
        uint8_t base[8];
        if (internal == 0 || !gen1_base(roms, r1, dex, base)) { if (why) *why = "esp\xC3\xA8" "ce inconnue"; return false; }
        r.gen = 1;
        const int level = s[31];
        const Dvs dv = read_dvs(s + 21);
        const int maxhp = calc_stat(base[0], dv.hp, get16(s + 11), level, true);
        int hp = get16(s + 34);
        if (hp > maxhp) hp = maxhp;
        d[0] = internal;
        put16(d + 1, hp);
        d[3] = (uint8_t)level;      /* niveau de boîte */
        d[4] = s[32];               /* statut */
        d[5] = base[5];             /* types */
        d[6] = base[6];
        d[7] = s[1];                /* objet tenu -> taux de capture */
        memcpy(d + 8, s + 2, 4);
        memcpy(d + 12, s + 6, 2);
        memcpy(d + 14, s + 8, 3);
        memcpy(d + 17, s + 11, 10);
        memcpy(d + 27, s + 21, 2);
        memcpy(d + 29, s + 23, 4);
        d[33] = (uint8_t)level;
        put16(d + 34, maxhp);
        put16(d + 36, calc_stat(base[1], dv.atk, get16(s + 13), level, false));
        put16(d + 38, calc_stat(base[2], dv.def, get16(s + 15), level, false));
        put16(d + 40, calc_stat(base[3], dv.spd, get16(s + 17), level, false));
        put16(d + 42, calc_stat(base[4], dv.spc, get16(s + 19), level, false));
    }
    *out = r;
    return true;
}

}  // namespace solo
