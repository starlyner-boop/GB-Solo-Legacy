#include "solo_convert.h"
#include "solo_gen3.h"

#include <stdio.h>
#include <stdlib.h>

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

/* ---- 3e génération ------------------------------------------------------ */

const uint16_t kItems23[][2] = {
#include "solo_items23.inc"
};

uint16_t item2_to_3(uint8_t i, bool* ok) {
    *ok = true;
    if (i == 0) return 0;
    for (auto& p : kItems23)
        if (p[0] == i) return p[1];
    *ok = false;
    return 0;
}

uint8_t item3_to_2(uint16_t i, bool* ok) {
    *ok = true;
    if (i == 0) return 0;
    for (auto& p : kItems23)
        if (p[1] == i) return (uint8_t)p[0];
    *ok = false;
    return 0;
}

/* Une ROM Gen 3 utilisable (de préférence celle du jeu donné). */
struct Rom3 {
    const uint8_t* rom = nullptr;
    size_t size = 0;
    const Gen3Rom* r = nullptr;
};

Rom3 pick3(const RomSet& roms, int preferred) {
    Rom3 out;
    for (int pass = 0; pass < 2; pass++) {
        for (int g = GAME_RUBY; g <= GAME_LEAFGREEN; g++) {
            if (pass == 0 && g != preferred) continue;
            if (const Gen3Rom* r = gen3_rom(g, roms.rom[g], roms.size[g])) {
                out.rom = roms.rom[g];
                out.size = roms.size[g];
                out.r = r;
                return out;
            }
        }
    }
    return out;
}

bool gen3_shiny(uint32_t pid, uint32_t otid) {
    return ((otid & 0xFFFF) ^ (otid >> 16) ^ (pid >> 16) ^ (pid & 0xFFFF)) < 8;
}
int gen3_unown(uint32_t pid) {
    return (int)((((pid >> 24) & 3) << 6 | ((pid >> 16) & 3) << 4 | ((pid >> 8) & 3) << 2 | (pid & 3)) % 28);
}
/* sexe : 0 mâle, 1 femelle, -1 sans sexe / fixe */
int gen3_gender(uint32_t pid, uint8_t ratio) {
    if (ratio == 0 || ratio >= 254) return -1;
    return (pid & 0xFF) < ratio ? 1 : 0;
}
bool gen2_shiny(const Dvs& d) {
    return d.def == 10 && d.spd == 10 && d.spc == 10 && (d.atk & 2);
}
int gen2_unown(const Dvs& d) {
    return (((d.atk & 6) << 5) | ((d.def & 6) << 3) | ((d.spd & 6) << 1) | ((d.spc & 6) >> 1)) / 10;
}
int gen2_gender(const Dvs& d, uint8_t ratio) {
    if (ratio == 0 || ratio >= 0xFE) return -1;
    return (d.atk << 4) < ratio ? 1 : 0;
}

/* Rapport des sexes Gen 2 (BaseData + 13) */
uint8_t gen2_gender_ratio(const RomSet& roms, int game, uint8_t dex) {
    const size_t o = rom_offset(symbols2(game).BaseData) + (size_t)(dex - 1) * 32u + 13u;
    return o < roms.size[game] ? roms.rom[game][o] : 0xFF;
}

std::string gen2_name(const uint8_t* n) { return decode(n, NAME_LENGTH); }
void gen2_put_name(uint8_t* dst, const std::string& s) {
    std::vector<uint8_t> e = encode(s);
    memset(dst, 0x50, NAME_LENGTH);
    for (size_t i = 0; i < e.size() && i < 10 && e[i] != 0x50; i++) dst[i] = e[i];
}

uint32_t xorshift(uint32_t* s) {
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s;
}

bool gen2_to_3(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why, bool evolve) {
    const int r2 = pick_rom(roms, src_game, 2);
    const Rom3 r3 = pick3(roms, dst_game);
    if (r2 < 0 || !r3.r) { if (why) *why = "missing ROM"; return false; }
    const uint8_t* s = m.data;
    const uint8_t dex = s[0];
    const uint16_t species = species3_from_national(r3.rom, *r3.r, dex);
    if (species == 0) { if (why) *why = "unknown species"; return false; }
    bool ok;
    const uint16_t item = item2_to_3(s[MON2_ITEM], &ok);
    if (!ok) { if (why) *why = "it holds an item that doesn't exist in Gen 3"; return false; }
    const uint8_t* base = species3_base(r3.rom, *r3.r, species);

    /* Personnalité : on garde sexe, chromatisme et lettre de Zarbi. */
    const Dvs dv = read_dvs(s + MON2_DVS);
    const uint32_t tid = (uint32_t)get16(s + MON2_OTID), otid = tid; /* SID = 0 */
    const bool shiny = gen2_shiny(dv);
    const int gender = gen2_gender(dv, gen2_gender_ratio(roms, r2, dex));
    const int letter = dex == 201 ? gen2_unown(dv) : -1;
    uint32_t seed = 0x9E3779B9u;
    for (int i = 0; i < 48; i++) seed = seed * 31 + s[i];
    if (seed == 0) seed = 1;
    uint32_t pid = 0;
    bool found = false;
    for (int tries = 0; tries < 4000000 && !found; tries++) {
        const uint32_t lo = xorshift(&seed) & 0xFFFF;
        uint32_t hi = xorshift(&seed) & 0xFFFF;
        if (shiny) hi = (tid ^ lo ^ (xorshift(&seed) & 7)) & 0xFFFF;
        pid = (hi << 16) | lo;
        if (gen3_shiny(pid, otid) != shiny) continue;
        if (gender >= 0 && gen3_gender(pid, base[16]) != gender) continue;
        if (letter >= 0 && gen3_unown(pid) != letter) continue;
        found = true;
    }
    if (!found) { if (why) *why = "no matching personality"; return false; }

    Mon3 n;
    memset(&n, 0, sizeof(n));
    Mon3::wr32(n.head, pid);
    Mon3::wr32(n.head + 4, otid);
    const std::string nick = gen2_name(m.nick);
    const std::string sp2 = species_name(r2, roms.rom[r2], roms.size[r2], dex);
    const std::string nick3 = nick == sp2 ? species3_name(r3.rom, r3.size, *r3.r, species) : nick;
    std::vector<uint8_t> e = encode3(nick3, 10);
    memcpy(n.head + 8, e.data(), 10);
    n.head[18] = 2;    /* anglais */
    n.head[19] = 0x02; /* hasSpecies */
    e = encode3(gen2_name(m.ot), 7);
    memcpy(n.head + 20, e.data(), 7);
    /* croissance */
    n.set_species(species);
    n.set_item(item);
    const int level = s[MON2_LEVEL];
    uint32_t exp = ((uint32_t)s[8] << 16) | (s[9] << 8) | s[10];
    if (level3_from_exp(r3.rom, *r3.r, species, exp) != level) exp = exp3_for_level(r3.rom, *r3.r, species, level);
    Mon3::wr32(n.sub[0] + 4, exp);
    uint8_t bonuses = 0;
    for (int i = 0; i < 4; i++) {
        Mon3::wr16(n.sub[1] + i * 2, s[MON2_MOVES + i]);
        n.sub[1][8 + i] = s[23 + i] & 0x3F;
        bonuses |= (uint8_t)((s[23 + i] >> 6) << (2 * i));
    }
    n.sub[0][8] = bonuses;
    n.sub[0][9] = s[27]; /* bonheur */
    /* EV : expérience de stat = EV² (même contribution aux statistiques) */
    int ev[6];
    const int se[6] = {get16(s + 11), get16(s + 13), get16(s + 15), get16(s + 17), get16(s + 19), get16(s + 19)};
    int total = 0;
    for (int i = 0; i < 6; i++) total += ev[i] = ceil_sqrt(se[i]);
    for (int i = 0; i < 6; i++) n.sub[2][i] = (uint8_t)(total > 510 ? ev[i] * 510 / total : ev[i]);
    /* divers */
    n.sub[3][0] = s[28];   /* Pokérus */
    n.sub[3][1] = 0xFF;    /* lieu : rencontre fatidique */
    const int games3[5] = {2, 1, 3, 4, 5}; /* Rubis, Saphir, Émeraude, RF, VF */
    const uint16_t origins = (uint16_t)((level & 0x7F) | (games3[dst_game - GAME_RUBY] << 7) | (4 << 11) |
                                        ((s[30] & 0x80) ? 0x8000 : 0));
    Mon3::wr16(n.sub[3] + 2, origins);
    const int iv[6] = {dv.hp * 2 + 1, dv.atk * 2 + 1, dv.def * 2 + 1, dv.spd * 2 + 1, dv.spc * 2 + 1, dv.spc * 2 + 1};
    uint32_t ivw = 0;
    for (int i = 0; i < 6; i++) ivw |= (uint32_t)iv[i] << (5 * i);
    if (base[23] != 0) ivw |= (pid & 1) << 31; /* second talent */
    Mon3::wr32(n.sub[3] + 4, ivw);
    if (dex == 151) Mon3::wr32(n.sub[3] + 8, 0x80000000u); /* Mew : obéissance (rencontre fatidique) */
    /* état de combat */
    n.tail[5] = 0xFF; /* pas de lettre */
    const int hp2 = get16(s + MON2_HP), max2 = get16(s + 36);
    mon3_recalc(&n, r3.rom, *r3.r);
    const int max3 = Mon3::rd16(n.tail + 8);
    int hp3 = max2 > 0 ? hp2 * max3 / max2 : max3;
    if (hp2 > 0 && hp3 == 0) hp3 = 1;
    Mon3::wr16(n.tail + 6, (uint16_t)hp3);
    if (evolve) mon3_trade_evolve(&n, r3.rom, r3.size, *r3.r);

    Mon r;
    r.gen = 3;
    mon3_pack(n, r.data);
    memcpy(r.nick, n.head + 8, 10);
    r.nick[10] = 0xFF;
    memcpy(r.ot, n.head + 20, 7);
    memset(r.ot + 7, 0xFF, 4);
    *out = r;
    return true;
}

bool gen3_to_2(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why) {
    const Rom3 r3 = pick3(roms, src_game);
    const int r2 = pick_rom(roms, dst_game, 2);
    if (r2 < 0 || !r3.r) { if (why) *why = "missing ROM"; return false; }
    Mon3 n;
    if (!mon3_unpack(m.data, &n)) { if (why) *why = "damaged data"; return false; }
    const uint16_t species = n.species();
    const uint16_t dex = species3_national(r3.rom, *r3.r, species);
    uint8_t base[6];
    if (dex == 0 || dex > 251 || !gen2_base(roms, r2, (uint8_t)dex, base)) { if (why) *why = "unknown species"; return false; }

    const bool shiny = gen3_shiny(n.pid(), n.otid());
    const int gender = gen3_gender(n.pid(), species3_base(r3.rom, *r3.r, species)[16]);
    const int letter = dex == 201 ? gen3_unown(n.pid()) : -1;
    const uint8_t ratio2 = gen2_gender_ratio(roms, r2, (uint8_t)dex);
    /* DVs les plus proches de IV/2 qui gardent sexe, chromatisme et lettre */
    const int want[4] = {n.iv(1) / 2, n.iv(2) / 2, n.iv(3) / 2, (n.iv(4) + n.iv(5)) / 4};
    int best = -1, best_score = 1 << 30;
    for (int v = 0; v < 65536; v++) {
        Dvs d;
        d.atk = v >> 12;
        d.def = (v >> 8) & 15;
        d.spd = (v >> 4) & 15;
        d.spc = v & 15;
        if (gen2_shiny(d) != shiny) continue;
        if (gender >= 0 && gen2_gender(d, ratio2) != gender) continue;
        if (letter >= 0 && gen2_unown(d) != letter) continue;
        const int score = abs(d.atk - want[0]) + abs(d.def - want[1]) + abs(d.spd - want[2]) + abs(d.spc - want[3]);
        if (score < best_score) {
            best_score = score;
            best = v;
        }
    }
    if (best < 0) { if (why) *why = "no matching DVs"; return false; }

    Mon r;
    r.gen = 2;
    uint8_t* d = r.data;
    d[0] = (uint8_t)dex;
    bool ok;
    d[MON2_ITEM] = item3_to_2(n.item(), &ok);
    for (int i = 0; i < 4; i++) d[MON2_MOVES + i] = (uint8_t)n.move(i);
    put16(d + MON2_OTID, (int)(n.otid() & 0xFFFF));
    uint32_t exp = n.exp();
    if (exp > 0xFFFFFF) exp = 0xFFFFFF;
    d[8] = (uint8_t)(exp >> 16);
    d[9] = (uint8_t)(exp >> 8);
    d[10] = (uint8_t)exp;
    const int spc_ev = n.ev(4) > n.ev(5) ? n.ev(4) : n.ev(5);
    const int evs[5] = {n.ev(0), n.ev(1), n.ev(2), n.ev(3), spc_ev};
    for (int i = 0; i < 5; i++) {
        const int se = evs[i] * evs[i];
        d[11 + i * 2] = (uint8_t)(se >> 8);
        d[12 + i * 2] = (uint8_t)se;
    }
    d[MON2_DVS] = (uint8_t)(best >> 8);
    d[MON2_DVS + 1] = (uint8_t)best;
    for (int i = 0; i < 4; i++) d[23 + i] = (uint8_t)((n.pp(i) & 0x3F) | (((n.pp_bonuses() >> (2 * i)) & 3) << 6));
    d[27] = n.friendship();
    d[28] = n.sub[3][0];
    d[29] = d[30] = 0;
    const int level = n.level();
    d[MON2_LEVEL] = (uint8_t)level;
    d[32] = d[33] = 0;
    const Dvs dv = read_dvs(d + MON2_DVS);
    const int se[5] = {get16(d + 11), get16(d + 13), get16(d + 15), get16(d + 17), get16(d + 19)};
    const int maxhp = calc_stat(base[0], dv.hp, se[0], level, true);
    const int hp3 = Mon3::rd16(n.tail + 6), max3 = Mon3::rd16(n.tail + 8);
    int hp = max3 > 0 ? hp3 * maxhp / max3 : maxhp;
    if (hp3 > 0 && hp == 0) hp = 1;
    put16(d + MON2_HP, hp);
    put16(d + 36, maxhp);
    put16(d + 38, calc_stat(base[1], dv.atk, se[1], level, false));
    put16(d + 40, calc_stat(base[2], dv.def, se[2], level, false));
    put16(d + 42, calc_stat(base[3], dv.spd, se[3], level, false));
    put16(d + 44, calc_stat(base[4], dv.spc, se[4], level, false));
    put16(d + 46, calc_stat(base[5], dv.spc, se[4], level, false));
    const std::string nick = decode3(n.head + 8, 10);
    const std::string sp3 = species3_name(r3.rom, r3.size, *r3.r, species);
    gen2_put_name(r.nick, nick == sp3 ? species_name(r2, roms.rom[r2], roms.size[r2], (uint8_t)dex) : nick);
    gen2_put_name(r.ot, decode3(n.head + 20, 7));
    *out = r;
    return true;
}

bool convert3(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why, bool evolve) {
    const int sg = game_gen(src_game), dg = game_gen(dst_game);
    if (sg == 3 && dg == 3) {
        const Rom3 r3 = pick3(roms, dst_game);
        Mon3 n;
        if (!r3.r || !mon3_unpack(m.data, &n)) { if (why) *why = "missing ROM"; return false; }
        *out = m;
        if (evolve && mon3_trade_evolve(&n, r3.rom, r3.size, *r3.r)) {
            mon3_pack(n, out->data);
            memcpy(out->nick, n.head + 8, 10);
        }
        return true;
    }
    if (sg == 2 && dg == 3) return gen2_to_3(m, src_game, dst_game, roms, out, why, evolve);
    if (sg == 3 && dg == 2) return gen3_to_2(m, src_game, dst_game, roms, out, why);
    if (why) *why = "Gen 1 and Gen 3 games can't trade together";
    return false;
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
        if (why) *why = "only Pok\xC3\xA9mon #1-151 can go to the 1st generation";
        return false;
    }
    for (int i = 0; i < 4; i++) {
        if (m.data[MON2_MOVES + i] > MAX_GEN1_MOVE) {
            if (why) *why = "it knows a 2nd generation move";
            return false;
        }
    }
    return true;
}

namespace {

/* ---- Évolution par échange, 1re et 2e génération ---------------------------
 * Règles du jeu qui reçoit (comme après un échange par câble, Capsule
 * Temporelle comprise) : Gen 1 : Kadabra, Machopeur, Gravalanch, Spectrum ;
 * Gen 2 : les mêmes, plus avec l'objet tenu (consommé) Têtarte / Ramoloss
 * (Roche Royale), Onix / Insécateur (Peau Métal), Hypocéan (Écaille Draco),
 * Porygon (Améliorator) ; Pierre Stase : pas d'évolution. Statistiques
 * recalculées (PV : + la différence), surnom d'origine remplacé par le nom de
 * la nouvelle espèce, capacité apprise au niveau actuel si une place est libre. */
constexpr uint8_t EVO_ITEM1 = 2, EVO_TRADE = 3, EVO_STAT2 = 5, EVERSTONE2 = 0x70;

struct RomView {
    const uint8_t* p;
    size_t n;
    uint8_t at(size_t o) const { return o < n ? p[o] : 0; }
};
size_t far_ptr(const RomView& r, SoloFar table, size_t entry) {
    const uint16_t ptr = (uint16_t)(r.at(entry) | (r.at(entry + 1) << 8));
    if (ptr < 0x4000 || ptr >= 0x8000) return (size_t)-1;
    return (size_t)table.bank * 0x4000u + (ptr - 0x4000u);
}

/* Capacité apprise exactement au niveau (liste niveau, capacité ; fin 0) :
 * ajoutée dans une case libre, PP du tableau des capacités. */
void learn_at_level(const RomView& r, size_t learnset, int level, uint8_t* moves, uint8_t* pp, size_t moves_table,
                    int move_len) {
    for (size_t o = learnset; o != (size_t)-1 && r.at(o) != 0 && o < learnset + 128; o += 2) {
        if (r.at(o) != level) continue;
        const uint8_t mv = r.at(o + 1);
        int slot = -1;
        bool known = false;
        for (int k = 0; k < 4; k++) {
            known = known || moves[k] == mv;
            if (moves[k] == 0 && slot < 0) slot = k;
        }
        if (known || slot < 0) continue;
        moves[slot] = mv;
        pp[slot] = r.at(moves_table + (size_t)(mv - 1) * move_len + 5);
    }
}

bool trade_evolve1(Mon* m, int game, const RomSet& roms) {
    if (!roms.rom[game]) return false;
    const RomView r{roms.rom[game], roms.size[game]};
    const Symbols& s = symbols(game);
    uint8_t* d = m->data;
    const uint8_t sp = d[0];
    if (sp == 0) return false;
    size_t o = far_ptr(r, s.EvosMovesPointerTable, rom_offset(s.EvosMovesPointerTable) + (size_t)(sp - 1) * 2);
    if (o == (size_t)-1) return false;
    const int level = d[MON_LEVEL];
    uint8_t next = 0;
    for (int guard = 0; guard < 8 && r.at(o) != 0; guard++) {
        const uint8_t kind = r.at(o);
        if (kind == EVO_TRADE && !next && level >= r.at(o + 1)) next = r.at(o + 2);
        o += kind == EVO_ITEM1 ? 4 : 3;
    }
    if (!next) return false;
    const uint8_t dex = pokedex_number(game, r.p, r.n, next);
    uint8_t base[8];
    if (dex == 0 || !gen1_base(roms, game, dex, base)) return false;
    const bool default_name = decode(m->nick, NAME_LENGTH) == species_name(game, r.p, r.n, sp);
    d[0] = next;
    d[5] = base[5];
    d[6] = base[6];
    const Dvs dv = read_dvs(d + 27);
    const int old_max = get16(d + 34);
    const int maxhp = calc_stat(base[0], dv.hp, get16(d + 17), level, true);
    int hp = get16(d + MON_HP);
    if (hp > 0) hp += maxhp - old_max;
    if (hp > maxhp) hp = maxhp;
    if (hp < 0) hp = 0;
    put16(d + MON_HP, hp);
    put16(d + 34, maxhp);
    for (int k = 0; k < 4; k++) put16(d + 36 + 2 * k, calc_stat(base[1 + k], k == 0 ? dv.atk : k == 1 ? dv.def : k == 2 ? dv.spd : dv.spc, get16(d + 19 + 2 * k), level, false));
    /* capacités de la nouvelle espèce (sa liste suit ses évolutions) */
    size_t o2 = far_ptr(r, s.EvosMovesPointerTable, rom_offset(s.EvosMovesPointerTable) + (size_t)(next - 1) * 2);
    if (o2 != (size_t)-1) {
        for (int guard = 0; guard < 8 && r.at(o2) != 0; guard++) o2 += r.at(o2) == EVO_ITEM1 ? 4 : 3;
        learn_at_level(r, o2 + 1, level, d + 8, d + 29, rom_offset(s.Moves), 6);
    }
    if (default_name) gen2_put_name(m->nick, species_name(game, r.p, r.n, next));
    return true;
}

bool trade_evolve2(Mon* m, int game, const RomSet& roms) {
    if (!roms.rom[game]) return false;
    const RomView r{roms.rom[game], roms.size[game]};
    const Symbols2& s = symbols2(game);
    uint8_t* d = m->data;
    const uint8_t sp = d[0], item = d[MON2_ITEM];
    if (sp == 0 || sp > 251 || item == EVERSTONE2) return false;
    auto evos = [&](uint8_t species) {
        return far_ptr(r, s.EvosAttacksPointers, rom_offset(s.EvosAttacksPointers) + (size_t)(species - 1) * 2);
    };
    size_t o = evos(sp);
    if (o == (size_t)-1) return false;
    uint8_t next = 0;
    bool uses_item = false;
    for (int guard = 0; guard < 8 && r.at(o) != 0; guard++) {
        const uint8_t kind = r.at(o);
        if (kind == EVO_TRADE && !next && (r.at(o + 1) == 0xFF || r.at(o + 1) == item)) {
            next = r.at(o + 2);
            uses_item = r.at(o + 1) != 0xFF;
        }
        o += kind == EVO_STAT2 ? 4 : 3;
    }
    if (!next || next > 251) return false;
    uint8_t base[6];
    if (!gen2_base(roms, game, next, base)) return false;
    const bool default_name = decode(m->nick, NAME_LENGTH) == species_name(game, r.p, r.n, sp);
    d[0] = next;
    if (uses_item) d[MON2_ITEM] = 0;
    const int level = d[MON2_LEVEL];
    const Dvs dv = read_dvs(d + MON2_DVS);
    const int old_max = get16(d + 36);
    const int maxhp = calc_stat(base[0], dv.hp, get16(d + 11), level, true);
    int hp = get16(d + 34);
    if (hp > 0) hp += maxhp - old_max;
    if (hp > maxhp) hp = maxhp;
    if (hp < 0) hp = 0;
    put16(d + 34, hp);
    put16(d + 36, maxhp);
    put16(d + 38, calc_stat(base[1], dv.atk, get16(d + 13), level, false));
    put16(d + 40, calc_stat(base[2], dv.def, get16(d + 15), level, false));
    put16(d + 42, calc_stat(base[3], dv.spd, get16(d + 17), level, false));
    put16(d + 44, calc_stat(base[4], dv.spc, get16(d + 19), level, false));
    put16(d + 46, calc_stat(base[5], dv.spc, get16(d + 19), level, false));
    size_t o2 = evos(next);
    if (o2 != (size_t)-1) {
        for (int guard = 0; guard < 8 && r.at(o2) != 0; guard++) o2 += r.at(o2) == EVO_STAT2 ? 4 : 3;
        learn_at_level(r, o2 + 1, level, d + MON2_MOVES, d + 23, rom_offset(s.Moves), 7);
    }
    if (default_name) gen2_put_name(m->nick, species_name(game, r.p, r.n, next));
    return true;
}

bool convert12(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why);

}  // namespace

bool convert_mon(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why, bool evolve) {
    const int sg = game_gen(src_game), dg = game_gen(dst_game);
    if (sg == 3 || dg == 3) return convert3(m, src_game, dst_game, roms, out, why, evolve);
    if (!convert12(m, src_game, dst_game, roms, out, why)) return false;
    if (evolve) {
        const int r = pick_rom(roms, dst_game, dg);
        if (r >= 0 && (dg == 1 ? trade_evolve1(out, r, roms) : trade_evolve2(out, r, roms)))
            fprintf(stderr, "[SOLO] Échange : évolution (espèce %d)\n", out->data[0]);
    }
    return true;
}

namespace {
bool convert12(const Mon& m, int src_game, int dst_game, const RomSet& roms, Mon* out, std::string* why) {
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
        if (r1 < 0 || r2 < 0) { if (why) *why = "missing ROM"; return false; }
        const uint8_t dex = pokedex_number(r1, roms.rom[r1], roms.size[r1], s[0]);
        uint8_t base[6];
        if (dex == 0 || !gen2_base(roms, r2, dex, base)) { if (why) *why = "unknown species"; return false; }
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
        if (r1 < 0) { if (why) *why = "missing ROM"; return false; }
        const uint8_t dex = s[0];
        const uint8_t internal = internal_index(r1, roms.rom[r1], roms.size[r1], dex);
        uint8_t base[8];
        if (internal == 0 || !gen1_base(roms, r1, dex, base)) { if (why) *why = "unknown species"; return false; }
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
}  // namespace

bool complete_party_mon(Mon* m, int game, const RomSet& roms) {
    uint8_t* d = m->data;
    if (m->gen == 3) {
        const Rom3 r3 = pick3(roms, game);
        Mon3 n;
        memset(d + BOXMON3_LENGTH, 0, PARTYMON3_LENGTH - BOXMON3_LENGTH);
        if (!r3.r || !mon3_unpack(d, &n)) return false;
        mon3_recalc(&n, r3.rom, *r3.r);
        Mon3::wr16(n.tail + 6, Mon3::rd16(n.tail + 8)); /* PV au maximum */
        n.tail[5] = 0xFF;                                 /* pas de lettre */
        mon3_pack(n, d);
        return true;
    }
    if (m->gen == 2) {
        const int r2 = pick_rom(roms, game, 2);
        uint8_t base[6];
        if (r2 < 0 || d[0] == 0 || d[0] > 251 || !gen2_base(roms, r2, d[0], base)) return false;
        const int level = d[MON2_LEVEL];
        const Dvs dv = read_dvs(d + MON2_DVS);
        const int maxhp = calc_stat(base[0], dv.hp, get16(d + 11), level, true);
        d[32] = d[33] = 0; /* statut */
        put16(d + 34, maxhp);
        put16(d + 36, maxhp);
        put16(d + 38, calc_stat(base[1], dv.atk, get16(d + 13), level, false));
        put16(d + 40, calc_stat(base[2], dv.def, get16(d + 15), level, false));
        put16(d + 42, calc_stat(base[3], dv.spd, get16(d + 17), level, false));
        put16(d + 44, calc_stat(base[4], dv.spc, get16(d + 19), level, false));
        put16(d + 46, calc_stat(base[5], dv.spc, get16(d + 19), level, false));
        return true;
    }
    const int r1 = pick_rom(roms, game, 1);
    if (r1 < 0) return false;
    const uint8_t dex = pokedex_number(r1, roms.rom[r1], roms.size[r1], d[0]);
    uint8_t base[8];
    if (dex == 0 || !gen1_base(roms, r1, dex, base)) return false;
    const int level = d[MON_BOX_LEVEL];
    const Dvs dv = read_dvs(d + 27);
    const int maxhp = calc_stat(base[0], dv.hp, get16(d + 17), level, true);
    int hp = get16(d + MON_HP);
    if (hp > maxhp) hp = maxhp;
    put16(d + MON_HP, hp);
    d[MON_LEVEL] = (uint8_t)level;
    put16(d + 34, maxhp);
    put16(d + 36, calc_stat(base[1], dv.atk, get16(d + 19), level, false));
    put16(d + 38, calc_stat(base[2], dv.def, get16(d + 21), level, false));
    put16(d + 40, calc_stat(base[3], dv.spd, get16(d + 23), level, false));
    put16(d + 42, calc_stat(base[4], dv.spc, get16(d + 25), level, false));
    return true;
}

bool can_trade(const Record& src, int sg_game, const Record& dst, int dg_game, const RomSet& roms, std::string* why) {
    const int sg = game_gen(sg_game), dg = game_gen(dg_game);
    if (sg != 3 && dg != 3) return can_send(src.mon, sg_game, dg_game, why);
    if (sg == 1 || dg == 1) {
        if (why) *why = "Gen 1 and Gen 3 games can't trade together";
        return false;
    }
    const Rom3 r3 = pick3(roms, sg == 3 ? sg_game : dg_game);
    if (!r3.r) { if (why) *why = "missing Gen 3 ROM"; return false; }
    /* espèce au format Gen 3 et numéro national */
    uint16_t species = 0;
    bool egg = false;
    Mon3 n;
    if (sg == 3) {
        if (!mon3_unpack(src.mon.data, &n)) { if (why) *why = "damaged data"; return false; }
        species = n.species();
        egg = n.egg();
    } else {
        species = species3_from_national(r3.rom, *r3.r, src.mon.data[0]);
    }
    const uint16_t national = species3_national(r3.rom, *r3.r, species);
    if (sg == 3 && dg == 2) {
        if (egg) { if (why) *why = "an Egg can't go to Gen 2"; return false; }
        if (national == 0 || national > 251) { if (why) *why = "only Pok\xC3\xA9mon #1-251 can go to Gen 2"; return false; }
        for (int i = 0; i < 4; i++)
            if (n.move(i) > 251) { if (why) *why = "it knows a Gen 3 move"; return false; }
        bool ok;
        item3_to_2(n.item(), &ok);
        if (!ok) { if (why) *why = "it holds an item that doesn't exist in Gen 2"; return false; }
        if (national == 201 && gen3_unown(n.pid()) >= 26) { if (why) *why = "this Unown form doesn't exist in Gen 2"; return false; }
        return true;
    }
    if (sg == 2) {
        bool ok;
        item2_to_3(src.mon.data[MON2_ITEM], &ok);
        if (!ok) { if (why) *why = "it holds an item that doesn't exist in Gen 3"; return false; }
    }
    /* le jeu Gen 3 qui reçoit : son Pokédex régional sans le National */
    if (!dst.natdex) {
        if (game_frlg(dg_game) && national > 151) {
            if (why) *why = std::string(game_display_name(dg_game)) + " needs the National Pok\xC3\xA9" "dex for it";
            return false;
        }
        if (!game_frlg(dg_game) && species3_hoenn(r3.rom, *r3.r, species) > 202) {
            if (why) *why = std::string(game_display_name(dg_game)) + " needs the National Pok\xC3\xA9" "dex for it";
            return false;
        }
    }
    /* Rouge Feu / Vert Feuille <-> Rubis / Saphir / Émeraude : Machine Réseau */
    if (sg == 3 && game_frlg(sg_game) != game_frlg(dg_game)) {
        const Record& fr = game_frlg(sg_game) ? src : dst;
        const int frg = game_frlg(sg_game) ? sg_game : dg_game;
        if (!fr.link) {
            if (why) *why = std::string(game_display_name(frg)) + " must fix the Network Machine on One Island first";
            return false;
        }
    }
    return true;
}

}  // namespace solo
