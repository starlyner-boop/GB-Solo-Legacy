/*
 * GB Solo Legacy — Legacy Home (voir solo_home.h).
 *
 * Formats des boîtes :
 *   Gen 1 : nombre, 21 espèces (fin $FF), 20 x 33 octets, 20 DO, 20 surnoms
 *           (1122 octets). Boîtes 1-6 / 7-12 en SRAM (banques 2 / 3, sommes
 *           de contrôle par banque), boîte courante dans les données
 *           principales, boîtes 13-19 dans <jeu>.boxes.
 *   Gen 2 : nombre, 21 espèces (Œuf = $FD), 20 x 32 octets, 20 DO,
 *           20 surnoms (1102 octets), sans somme de contrôle. Boîtes 1-7 /
 *           8-14 en SRAM (banques 2 / 3, emplacements tous les 1104
 *           octets : 2 de remplissage), boîte courante dans sBox.
 *   Gen 3 : PC = boîte courante (u32), 14 x 30 Pokémon de 80 octets (0 =
 *           vide), noms (9 octets), fonds ; sections 5 à 13 de la sauvegarde.
 */
#include "solo_home.h"

#include "solo_gen3.h"
#include "solo_store.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <filesystem>

namespace fs = std::filesystem;

namespace solo {
namespace home {
namespace {

constexpr size_t BOX1_SIZE = 1122;
/* Gen 2 : les emplacements de boîte en SRAM ont 2 octets de remplissage */
constexpr size_t BOX2_STRIDE = 1104;
constexpr int GEN1_SRAM_BOXES = 12, GEN1_EXTRA_BOXES = 7;
constexpr int GEN2_BOXES = 14, GEN3_BOXES = 14, GEN3_BOX_SIZE = 30;
constexpr size_t PC3_BOXES_OFF = 4, PC3_NAMES_OFF = 4 + 14 * 30 * 80;
constexpr uint8_t MAIL_FIRST = 0x9E, MAIL_LAST = 0xBD; /* Gen 2 */
constexpr char kHomeMagic[8] = {'G', 'B', 'S', 'H', 'O', 'M', 'E', '1'};
constexpr char kBoxesMagic[8] = {'G', 'B', 'S', 'O', 'L', 'O', 'B', 'X'};

uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
void wr32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

bool read_file(const std::string& path, std::vector<uint8_t>* out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    uint8_t buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out->insert(out->end(), buf, buf + n);
    fclose(f);
    return true;
}

bool write_file(const std::string& path, const std::vector<uint8_t>& d) {
    const std::string tmp = path + ".home.tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(d.data(), 1, d.size(), f) == d.size();
    ok = (fclose(f) == 0) && ok;
    std::error_code ec;
    if (ok) fs::rename(tmp, path, ec);
    if (!ok || ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

std::string home_path() { return (fs::path(save_dir()) / "home.dat").string(); }
std::string boxes_path(int game) { return (fs::path(save_dir()) / (std::string(game_id(game)) + ".boxes")).string(); }

/* --- Pokédex : capturé (et vu) dans le jeu qui reçoit ---------------------- */
void set_bit(uint8_t* flags, int n) { flags[(n - 1) / 8] = (uint8_t)(flags[(n - 1) / 8] | (1u << ((n - 1) % 8))); }

/* --- Boîtes Gen 1 / Gen 2 (format liste) --------------------------------- */
void read_list_box(const uint8_t* p, int game, const RomSet& roms, int capacity, int monlen, std::vector<Slot>* out) {
    const int gen = game_gen(game);
    int n = p[0];
    if (n > capacity) n = 0; /* boîte jamais initialisée : vide */
    const uint8_t* species = p + 1;
    const uint8_t* mons = p + 1 + capacity + 1;
    const uint8_t* ots = mons + capacity * monlen;
    const uint8_t* nicks = ots + capacity * NAME_LENGTH;
    out->assign(capacity, Slot());
    for (int i = 0; i < n; i++) {
        Slot& s = (*out)[i];
        s.used = true;
        s.fmt_game = game;
        s.mon.gen = (uint8_t)gen;
        memcpy(s.mon.data, mons + i * monlen, monlen);
        memcpy(s.mon.ot, ots + i * NAME_LENGTH, NAME_LENGTH);
        memcpy(s.mon.nick, nicks + i * NAME_LENGTH, NAME_LENGTH);
        s.egg = gen == 2 && species[i] == EGG_SPECIES;
        if (monlen < s.mon.length()) complete_party_mon(&s.mon, game, roms);
    }
}

void write_list_box(uint8_t* p, const std::vector<Slot>& slots, int capacity, int monlen) {
    const size_t size = 1 + (capacity + 1) + capacity * (monlen + 2 * NAME_LENGTH);
    memset(p, 0, size);
    uint8_t* species = p + 1;
    uint8_t* mons = p + 1 + capacity + 1;
    uint8_t* ots = mons + capacity * monlen;
    uint8_t* nicks = ots + capacity * NAME_LENGTH;
    int n = 0;
    for (const Slot& s : slots) {
        if (!s.used) continue;
        Mon m = s.mon;
        if (m.gen == 1) m.data[MON_BOX_LEVEL] = m.data[MON_LEVEL]; /* niveau de boîte */
        species[n] = s.egg ? EGG_SPECIES : m.data[0];
        memcpy(mons + n * monlen, m.data, monlen);
        memcpy(ots + n * NAME_LENGTH, m.ot, NAME_LENGTH);
        memcpy(nicks + n * NAME_LENGTH, m.nick, NAME_LENGTH);
        n++;
    }
    p[0] = (uint8_t)n;
    species[n] = 0xFF;
}

Box make_box(const std::string& name, bool party, bool compact, std::vector<Slot> slots) {
    Box b;
    b.name = name;
    b.party = party;
    b.compact = compact;
    b.slots = std::move(slots);
    return b;
}

std::string box_label(int i) { return "BOX " + std::to_string(i + 1); }

/* --- Gen 1 ------------------------------------------------------------------ */
size_t g1_main(const Symbols& y, uint16_t w) { return SRAM_MAIN_DATA + (w - y.wMainDataStart); }
size_t g1_party(const Symbols& y, uint16_t w) { return SRAM_PARTY_DATA + (w - y.wPartyDataStart); }
size_t g1_bank_box(int i) { return (size_t)(2 + i / 6) * 0x2000 + (size_t)(i % 6) * BOX1_SIZE; }

bool load_gen1(Source& s, const RomSet& roms) {
    const int g = s.game;
    const Symbols& y = symbols(g);
    const uint8_t* d = s.raw.data();
    /* équipe : nombre, 7 espèces, 6 x 44, DO, surnoms */
    std::vector<Slot> party;
    {
        const uint8_t* p = d + g1_party(y, y.wPartyCount);
        std::vector<uint8_t> tmp(1 + 7 + 6 * 44 + 12 * NAME_LENGTH);
        memcpy(tmp.data(), p, tmp.size());
        read_list_box(tmp.data(), g, roms, PARTY_LENGTH, PARTYMON_LENGTH, &party);
    }
    s.boxes.push_back(make_box("PARTY", true, true, party));
    const uint8_t curnum = d[g1_main(y, y.wCurrentBoxNum)];
    const int cur = curnum & 0x7F;
    const bool changed = curnum & 0x80;
    std::vector<uint8_t> extra(GEN1_EXTRA_BOXES * BOX1_SIZE, 0);
    for (int i = 0; i < GEN1_EXTRA_BOXES; i++) extra[i * BOX1_SIZE + 1] = 0xFF;
    std::vector<uint8_t> f;
    if (read_file(boxes_path(g), &f) && f.size() >= 10 && memcmp(f.data(), kBoxesMagic, 8) == 0) {
        const size_t n = f[9] < GEN1_EXTRA_BOXES ? f[9] : GEN1_EXTRA_BOXES;
        if (f.size() >= 10 + n * BOX1_SIZE) memcpy(extra.data(), f.data() + 10, n * BOX1_SIZE);
    }
    for (int i = 0; i < GEN1_SRAM_BOXES + GEN1_EXTRA_BOXES; i++) {
        std::vector<Slot> slots;
        const uint8_t* p = nullptr;
        if (i == cur) p = d + SRAM_CUR_BOX_DATA;
        else if (i < GEN1_SRAM_BOXES) p = changed ? d + g1_bank_box(i) : nullptr;
        else p = extra.data() + (i - GEN1_SRAM_BOXES) * BOX1_SIZE;
        if (p) read_list_box(p, g, roms, MONS_PER_BOX, BOXMON_LENGTH, &slots);
        else slots.assign(MONS_PER_BOX, Slot());
        s.boxes.push_back(make_box(box_label(i), false, true, slots));
    }
    return true;
}

uint8_t gen1_checksum(const uint8_t* p, size_t n) {
    uint8_t sum = 0;
    for (size_t i = 0; i < n; i++) sum = (uint8_t)(sum + p[i]);
    return (uint8_t)~sum;
}

bool save_gen1(Source& s, std::string* err) {
    const int g = s.game;
    const Symbols& y = symbols(g);
    uint8_t* d = s.raw.data();
    std::vector<uint8_t> party(1 + 7 + 6 * 44 + 12 * NAME_LENGTH);
    write_list_box(party.data(), s.boxes[0].slots, PARTY_LENGTH, PARTYMON_LENGTH);
    memcpy(d + g1_party(y, y.wPartyCount), party.data(), party.size());
    uint8_t& curnum = d[g1_main(y, y.wCurrentBoxNum)];
    const int cur = curnum & 0x7F;
    curnum |= 0x80; /* boîtes de la SRAM initialisées (comme au 1er changement de boîte) */
    std::vector<uint8_t> extra(10 + GEN1_EXTRA_BOXES * BOX1_SIZE, 0);
    memcpy(extra.data(), kBoxesMagic, 8);
    extra[8] = 1;
    extra[9] = GEN1_EXTRA_BOXES;
    for (int i = 0; i < GEN1_SRAM_BOXES + GEN1_EXTRA_BOXES; i++) {
        uint8_t* p = i == cur ? d + SRAM_CUR_BOX_DATA
                     : i < GEN1_SRAM_BOXES ? d + g1_bank_box(i)
                                           : extra.data() + 10 + (i - GEN1_SRAM_BOXES) * BOX1_SIZE;
        write_list_box(p, s.boxes[1 + i].slots, MONS_PER_BOX, BOXMON_LENGTH);
        if (i == cur && i >= GEN1_SRAM_BOXES) /* emplacement de la boîte courante : copie (jamais relue) */
            write_list_box(extra.data() + 10 + (i - GEN1_SRAM_BOXES) * BOX1_SIZE, s.boxes[1 + i].slots, MONS_PER_BOX, BOXMON_LENGTH);
        if (i == cur && i < GEN1_SRAM_BOXES) write_list_box(d + g1_bank_box(i), s.boxes[1 + i].slots, MONS_PER_BOX, BOXMON_LENGTH);
    }
    for (int bank = 2; bank <= 3; bank++) {
        uint8_t* base = d + (size_t)bank * 0x2000;
        const size_t all = 6 * BOX1_SIZE;
        base[all] = gen1_checksum(base, all);
        for (int i = 0; i < 6; i++) base[all + 1 + i] = gen1_checksum(base + i * BOX1_SIZE, BOX1_SIZE);
    }
    d[SRAM_CHECKSUM] = sram_checksum(d);
    /* .boxes d'abord : en cas de coupure, une copie en trop plutôt qu'un Pokémon perdu */
    if (!write_file(boxes_path(g), extra) || !write_file(sav_path(g), s.raw)) {
        *err = std::string("could not write ") + game_id(g) + " save";
        return false;
    }
    return true;
}

void dex_gen1(Source& s, const RomSet& roms, const Slot& m) {
    const Symbols& y = symbols(s.game);
    const uint8_t dex = pokedex_number(s.game, roms.rom[s.game], roms.size[s.game], (uint8_t)m.mon.species());
    if (dex == 0 || dex > 151) return;
    set_bit(s.raw.data() + g1_main(y, y.wPokedexOwned), dex);
    set_bit(s.raw.data() + g1_main(y, y.wPokedexSeen), dex);
}

/* --- Gen 2 ------------------------------------------------------------------ */
size_t g2_pokemon(const Symbols2& y, uint16_t w) { return sram_bank1(y.sPokemonData) + (w - y.wPokemonData); }
size_t g2_player(const Symbols2& y, uint16_t w) { return sram_bank1(y.sPlayerData) + (w - y.wPlayerData); }
size_t g2_bank_box(const Symbols2& y, int i) {
    const uint16_t base = i < 7 ? y.sBox1 : y.sBox8;
    return (size_t)(i < 7 ? 2 : 3) * 0x2000 + (base - 0xA000) + (size_t)(i % 7) * BOX2_STRIDE;
}

bool load_gen2(Source& s, const RomSet& roms) {
    const int g = s.game;
    const Symbols2& y = symbols2(g);
    const uint8_t* d = s.raw.data();
    std::vector<Slot> party;
    {
        std::vector<uint8_t> tmp(1 + 7 + 6 * PARTYMON2_LENGTH + 12 * NAME_LENGTH);
        memcpy(tmp.data(), d + g2_pokemon(y, y.wPartyCount), tmp.size());
        read_list_box(tmp.data(), g, roms, PARTY_LENGTH, PARTYMON2_LENGTH, &party);
    }
    s.boxes.push_back(make_box("PARTY", true, true, party));
    const int cur = d[g2_player(y, y.wCurBox)] % GEN2_BOXES;
    for (int i = 0; i < GEN2_BOXES; i++) {
        std::vector<Slot> slots;
        const uint8_t* p = i == cur ? d + sram_bank1(y.sBox) : d + g2_bank_box(y, i);
        read_list_box(p, g, roms, MONS_PER_BOX, BOXMON2_LENGTH, &slots);
        const std::string name = decode(d + g2_player(y, y.wBoxNames) + i * 9, 9);
        const bool blank = name.find_first_not_of(' ') == std::string::npos;
        s.boxes.push_back(make_box(blank ? box_label(i) : name, false, true, slots));
    }
    return true;
}

bool save_gen2(Source& s, std::string* err) {
    const int g = s.game;
    const Symbols2& y = symbols2(g);
    uint8_t* d = s.raw.data();
    std::vector<uint8_t> party(1 + 7 + 6 * PARTYMON2_LENGTH + 12 * NAME_LENGTH);
    write_list_box(party.data(), s.boxes[0].slots, PARTY_LENGTH, PARTYMON2_LENGTH);
    memcpy(d + g2_pokemon(y, y.wPartyCount), party.data(), party.size());
    const int cur = d[g2_player(y, y.wCurBox)] % GEN2_BOXES;
    for (int i = 0; i < GEN2_BOXES; i++) {
        write_list_box(d + g2_bank_box(y, i), s.boxes[1 + i].slots, MONS_PER_BOX, BOXMON2_LENGTH);
        if (i == cur) write_list_box(d + sram_bank1(y.sBox), s.boxes[1 + i].slots, MONS_PER_BOX, BOXMON2_LENGTH);
    }
    uint16_t sum = 0;
    for (size_t i = sram_bank1(y.sGameData); i < sram_bank1(y.sGameDataEnd); i++) sum = (uint16_t)(sum + d[i]);
    d[sram_bank1(y.sChecksum)] = (uint8_t)sum;
    d[sram_bank1(y.sChecksum) + 1] = (uint8_t)(sum >> 8);
    if (!write_file(sav_path(g), s.raw)) {
        *err = std::string("could not write ") + game_id(g) + " save";
        return false;
    }
    return true;
}

void dex_gen2(Source& s, const Slot& m) {
    const Symbols2& y = symbols2(s.game);
    const int dex = m.mon.data[0];
    if (m.egg || dex < 1 || dex > 251) return;
    set_bit(s.raw.data() + g2_pokemon(y, y.wPokedexCaught), dex);
    set_bit(s.raw.data() + g2_pokemon(y, y.wPokedexSeen), dex);
}

/* --- Gen 3 ------------------------------------------------------------------ */
size_t sec_size(int id) { return id == 0 ? 3884 : id == 13 ? 2000 : 3968; }
uint16_t sec_checksum(const uint8_t* p, size_t n) {
    uint32_t sum = 0;
    for (size_t i = 0; i + 4 <= n; i += 4) sum += rd32(p + i);
    return (uint16_t)((sum >> 16) + (sum & 0xFFFF));
}
size_t team_off(int game) { return game_frlg(game) ? 0x34 : 0x234; }
/* octet de SaveBlock1 (sections 1-4) ou du PC (sections 5-13) -> position dans le fichier */
size_t sb1_at(const Source& s, size_t off) { return s.sec_off[1 + off / 3968] + off % 3968; }
size_t pc_at(const Source& s, size_t off) { return s.sec_off[5 + off / 3968] + off % 3968; }

/* Pokédex National obtenu (FLAG_SYS_NATIONAL_DEX, dans SaveBlock1) */
bool national_dex(const Source& s) {
    const bool frlg = game_frlg(s.game), em = s.game == GAME_EMERALD;
    const size_t flags = frlg ? 0xEE0 : em ? 0x1270 : 0x1220, flag = frlg ? 0x840 : em ? 0x896 : 0x836;
    return (s.raw[sb1_at(s, flags + flag / 8)] >> (flag % 8)) & 1;
}

bool load_gen3(Source& s, const RomSet& roms) {
    const int g = s.game;
    if (s.raw.size() < 0x1C000) return false;
    int best = -1;
    uint32_t best_index = 0;
    for (int slot = 0; slot < 2; slot++) {
        const uint8_t* f0 = s.raw.data() + (size_t)slot * 0xE000 + 0xFF4;
        if (rd32(f0 + 4) != 0x08012025u) continue;
        if (best < 0 || rd32(f0 + 8) > best_index) {
            best = slot;
            best_index = rd32(f0 + 8);
        }
    }
    if (best < 0) return false;
    bool have[14] = {};
    for (int sec = 0; sec < 14; sec++) {
        const size_t off = (size_t)best * 0xE000 + (size_t)sec * 0x1000;
        const uint8_t* p = s.raw.data() + off;
        if (rd32(p + 0xFF8) != 0x08012025u) continue;
        const int id = rd16(p + 0xFF4);
        if (id > 13 || sec_checksum(p, sec_size(id)) != rd16(p + 0xFF6)) return false;
        s.sec_off[id] = off;
        have[id] = true;
    }
    for (bool h : have)
        if (!h) return false;
    /* un Pokémon peut chevaucher deux sections : lecture octet par octet */
    auto load_mon = [&](bool party_area, size_t off, int len, Slot* out) {
        Mon m;
        m.gen = 3;
        for (int k = 0; k < len; k++) m.data[k] = s.raw[party_area ? sb1_at(s, off + k) : pc_at(s, off + k)];
        if (rd32(m.data) == 0 && rd32(m.data + 4) == 0) return; /* vide */
        Mon3 n;
        if (!mon3_unpack(m.data, &n) || n.species() == 0) return;
        if (len < PARTYMON3_LENGTH && !complete_party_mon(&m, g, roms)) return;
        memcpy(m.nick, n.head + 8, 10);
        m.nick[10] = 0xFF;
        memcpy(m.ot, n.head + 20, 7);
        memset(m.ot + 7, 0xFF, 4);
        out->used = true;
        out->egg = n.egg();
        out->fmt_game = g;
        out->mon = m;
    };
    std::vector<Slot> party(PARTY_LENGTH);
    const uint32_t count = rd32(&s.raw[sb1_at(s, team_off(g))]);
    for (uint32_t i = 0; i < count && i < PARTY_LENGTH; i++)
        load_mon(true, team_off(g) + 4 + i * PARTYMON3_LENGTH, PARTYMON3_LENGTH, &party[i]);
    s.boxes.push_back(make_box("PARTY", true, true, party));
    for (int b = 0; b < GEN3_BOXES; b++) {
        std::vector<Slot> slots(GEN3_BOX_SIZE);
        for (int i = 0; i < GEN3_BOX_SIZE; i++)
            load_mon(false, PC3_BOXES_OFF + (size_t)(b * GEN3_BOX_SIZE + i) * BOXMON3_LENGTH, BOXMON3_LENGTH, &slots[i]);
        uint8_t name[9];
        for (int k = 0; k < 9; k++) name[k] = s.raw[pc_at(s, PC3_NAMES_OFF + b * 9 + k)];
        const std::string n = decode3(name, 9);
        const bool blank = n.find_first_not_of(' ') == std::string::npos;
        s.boxes.push_back(make_box(blank ? box_label(b) : n, false, false, slots));
    }
    return true;
}

bool save_gen3(Source& s, std::string* err) {
    const int g = s.game;
    uint8_t* d = s.raw.data();
    /* équipe, compactée */
    uint32_t n = 0;
    for (const Slot& sl : s.boxes[0].slots) {
        if (!sl.used) continue;
        for (int k = 0; k < PARTYMON3_LENGTH; k++) d[sb1_at(s, team_off(g) + 4 + n * PARTYMON3_LENGTH + k)] = sl.mon.data[k];
        n++;
    }
    for (uint32_t i = n; i < PARTY_LENGTH; i++)
        for (int k = 0; k < PARTYMON3_LENGTH; k++) d[sb1_at(s, team_off(g) + 4 + i * PARTYMON3_LENGTH + k)] = 0;
    uint8_t cnt[4];
    wr32(cnt, n);
    for (int k = 0; k < 4; k++) d[sb1_at(s, team_off(g) + k)] = cnt[k];
    for (int b = 0; b < GEN3_BOXES; b++) {
        for (int i = 0; i < GEN3_BOX_SIZE; i++) {
            const Slot& sl = s.boxes[1 + b].slots[i];
            const size_t off = PC3_BOXES_OFF + (size_t)(b * GEN3_BOX_SIZE + i) * BOXMON3_LENGTH;
            for (int k = 0; k < BOXMON3_LENGTH; k++) d[pc_at(s, off + k)] = sl.used ? sl.mon.data[k] : 0;
        }
    }
    for (int id = 0; id < 14; id++) {
        const size_t off = s.sec_off[id];
        const uint16_t c = sec_checksum(d + off, sec_size(id));
        d[off + 0xFF6] = (uint8_t)c;
        d[off + 0xFF7] = (uint8_t)(c >> 8);
    }
    if (!write_file(sav_path(g), s.raw)) {
        *err = std::string("could not write ") + game_id(g) + " save";
        return false;
    }
    return true;
}

void dex_gen3(Source& s, const RomSet& roms, const Slot& m) {
    Mon3 n;
    const Gen3Rom* r = roms.rom[s.game] ? gen3_rom(s.game, roms.rom[s.game], roms.size[s.game]) : nullptr;
    if (!r || m.egg || !mon3_unpack(m.mon.data, &n)) return;
    const int nat = species3_national(roms.rom[s.game], *r, n.species());
    if (nat < 1 || nat > 386) return;
    uint8_t* sb2 = s.raw.data() + s.sec_off[0];
    set_bit(sb2 + 0x28, nat);
    set_bit(sb2 + 0x5C, nat);
    const bool frlg = game_frlg(s.game), em = s.game == GAME_EMERALD;
    const size_t seen1 = frlg ? 0x5F8 : em ? 0x988 : 0x938, seen2 = frlg ? 0x3A18 : em ? 0x3B24 : 0x3A8C;
    for (size_t base : {seen1, seen2}) {
        const size_t at = sb1_at(s, base + (nat - 1) / 8);
        s.raw[at] = (uint8_t)(s.raw[at] | (1u << ((nat - 1) % 8)));
    }
}

/* --- Stockage hors jeu ------------------------------------------------------ */
constexpr size_t HOME_ENTRY = 4 + 100 + 2 * NAME_LENGTH;

void load_home_store(Source& s) {
    s.boxes.clear();
    for (int b = 0; b < HOME_BOXES; b++) s.boxes.push_back(make_box(box_label(b), false, false, std::vector<Slot>(HOME_BOX_SIZE)));
    std::vector<uint8_t> f;
    if (!read_file(home_path(), &f)) return; /* pas encore de stockage */
    if (f.size() < 12 || memcmp(f.data(), kHomeMagic, 8) != 0) {
        s.error = "home.dat is damaged";
        return;
    }
    const int nb = rd16(&f[8]), ns = rd16(&f[10]);
    for (int b = 0; b < nb && b < HOME_BOXES; b++) {
        for (int i = 0; i < ns && i < HOME_BOX_SIZE; i++) {
            const size_t at = 12 + ((size_t)b * ns + i) * HOME_ENTRY;
            if (at + HOME_ENTRY > f.size() || !f[at]) continue;
            Slot& sl = s.boxes[b].slots[i];
            sl.used = true;
            sl.egg = f[at + 1];
            sl.fmt_game = (int8_t)f[at + 2];
            sl.mon.gen = f[at + 3];
            memcpy(sl.mon.data, &f[at + 4], 100);
            memcpy(sl.mon.ot, &f[at + 104], NAME_LENGTH);
            memcpy(sl.mon.nick, &f[at + 104 + NAME_LENGTH], NAME_LENGTH);
        }
    }
}

bool save_home_store(const Source& s, std::string* err) {
    std::vector<uint8_t> f(12 + (size_t)HOME_BOXES * HOME_BOX_SIZE * HOME_ENTRY, 0);
    memcpy(f.data(), kHomeMagic, 8);
    f[8] = HOME_BOXES;
    f[10] = HOME_BOX_SIZE;
    for (int b = 0; b < HOME_BOXES; b++) {
        for (int i = 0; i < HOME_BOX_SIZE; i++) {
            const Slot& sl = s.boxes[b].slots[i];
            if (!sl.used) continue;
            const size_t at = 12 + ((size_t)b * HOME_BOX_SIZE + i) * HOME_ENTRY;
            f[at] = 1;
            f[at + 1] = sl.egg;
            f[at + 2] = (uint8_t)(int8_t)sl.fmt_game;
            f[at + 3] = sl.mon.gen;
            memcpy(&f[at + 4], sl.mon.data, 100);
            memcpy(&f[at + 104], sl.mon.ot, NAME_LENGTH);
            memcpy(&f[at + 104 + NAME_LENGTH], sl.mon.nick, NAME_LENGTH);
        }
    }
    if (!write_file(home_path(), f)) {
        *err = "could not write home.dat";
        return false;
    }
    return true;
}

bool holds_mail(const Slot& m) {
    if (m.mon.gen == 2) return m.mon.data[MON2_ITEM] >= MAIL_FIRST && m.mon.data[MON2_ITEM] <= MAIL_LAST;
    if (m.mon.gen == 3) {
        Mon3 n;
        return mon3_unpack(m.mon.data, &n) && n.item() >= 121 && n.item() <= 132;
    }
    return false;
}

}  // namespace

/* --- Icônes ---------------------------------------------------------------------- */
uint16_t icon_species(const Slot& s, const RomSet& roms) {
    if (!s.used) return 0;
    if (s.egg) return SPECIES3_EGG;
    if (s.mon.gen == 3) {
        Mon3 n;
        return mon3_unpack(s.mon.data, &n) ? (n.egg() ? SPECIES3_EGG : n.species()) : 0;
    }
    /* Gen 1 / 2 : numéro national, puis index interne Gen 3 */
    int national = 0;
    if (s.mon.gen == 2) {
        national = s.mon.data[0];
    } else {
        for (int k = 0; k < GAME_COUNT && !national; k++)
            if (game_gen(k) == 1 && roms.rom[k]) national = pokedex_number(k, roms.rom[k], roms.size[k], s.mon.data[0]);
    }
    if (national <= 0) return 0;
    for (int k = GAME_RUBY; k < GAME_COUNT; k++) {
        if (!roms.rom[k]) continue;
        const Gen3Rom* r = gen3_rom(k, roms.rom[k], roms.size[k]);
        if (r) return species3_from_national(roms.rom[k], *r, (uint16_t)national);
    }
    return national <= 251 ? (uint16_t)national : 0; /* n° 1-251 : même index en Gen 3 */
}

/* --- Fiche ----------------------------------------------------------------------- */
namespace {
int be16(const uint8_t* p) { return (p[0] << 8) | p[1]; }
uint32_t be24(const uint8_t* p) { return ((uint32_t)p[0] << 16) | (p[1] << 8) | p[2]; }
const char* kNatures[25] = {"Hardy", "Lonely", "Brave", "Adamant", "Naughty", "Bold", "Docile", "Relaxed", "Impish",
                            "Lax", "Timid", "Hasty", "Serious", "Jolly", "Naive", "Modest", "Mild", "Quiet", "Bashful",
                            "Rash", "Calm", "Gentle", "Sassy", "Careful", "Quirky"};
/* Une ROM Gen 3 reconnue (Rouge Feu d'abord), pour les tables partagées. */
int gen3_rom_game(const RomSet& roms) {
    for (int g : {GAME_FIRERED, GAME_LEAFGREEN, GAME_RUBY, GAME_SAPPHIRE, GAME_EMERALD})
        if (roms.rom[g] && gen3_rom(g, roms.rom[g], roms.size[g])) return g;
    return -1;
}
}  // namespace

bool mon_shiny(const Slot& s) {
    if (!s.used || s.egg) return false;
    const uint8_t* d = s.mon.data;
    if (s.mon.gen == 3) {
        const uint32_t x = Mon3::rd32(d) ^ Mon3::rd32(d + 4); /* personnalité et ID complet du dresseur */
        return ((x >> 16) ^ (x & 0xFFFF)) < 8;
    }
    const uint8_t* dv = d + (s.mon.gen == 2 ? MON2_DVS : MON_DVS);
    return (dv[0] & 0x2F) == 0x2A && dv[1] == 0xAA; /* Déf., Vit., Spé. = 10 et Att. = 2, 3, 6, 7, 10, 11, 14 ou 15 */
}

bool mon_info(const Slot& s, const RomSet& roms, MonInfo* o) {
    if (!s.used) return false;
    *o = MonInfo();
    o->shiny = mon_shiny(s);
    o->gen = s.mon.gen;
    o->egg = s.egg;
    std::string label = mon_label(s, roms);
    const size_t cut = label.find("  Lv");
    o->species = cut != std::string::npos ? label.substr(0, cut) : label;
    const uint8_t* d = s.mon.data;
    const int g3 = gen3_rom_game(roms);
    uint16_t sp3 = icon_species(s, roms);
    if (s.mon.gen == 3) {
        Mon3 n;
        if (!mon3_unpack(d, &n)) return false;
        o->nick = decode3(n.head + 8, 10);
        o->ot = decode3(n.head + 20, 7);
        o->id = (unsigned)(n.otid() & 0xFFFF);
        o->level = n.level();
        o->hp = Mon3::rd16(n.tail + 6);
        o->max_hp = Mon3::rd16(n.tail + 8);
        o->atk = Mon3::rd16(n.tail + 10);
        o->def = Mon3::rd16(n.tail + 12);
        o->spe = Mon3::rd16(n.tail + 14);
        o->spa = Mon3::rd16(n.tail + 16);
        o->spd = Mon3::rd16(n.tail + 18);
        o->exp = n.exp();
        o->nature = kNatures[n.pid() % 25];
        const int game = s.fmt_game >= GAME_RUBY && roms.rom[s.fmt_game] ? s.fmt_game : g3;
        if (game >= 0) {
            const Gen3Rom* r = gen3_rom(game, roms.rom[game], roms.size[game]);
            if (r && !n.egg()) {
                o->ability = gen3_ability_name(game, roms.rom[game], roms.size[game], n.species(), n.ability_bit());
                const uint8_t* b = species3_base(roms.rom[game], *r, n.species());
                if (b) {
                    const uint8_t ratio = b[16];
                    o->gender = ratio == 0xFF ? -1 : ratio == 0xFE ? 1 : ratio == 0 ? 0 : ((n.pid() & 0xFF) < ratio ? 1 : 0);
                }
            }
        }
    } else {
        o->nick = decode(s.mon.nick, NAME_LENGTH);
        o->ot = decode(s.mon.ot, NAME_LENGTH);
        o->id = (unsigned)((s.mon.otid()[0] << 8) | s.mon.otid()[1]);
        o->level = s.mon.level();
        if (s.mon.gen == 1) {
            o->hp = be16(d + MON_HP);
            o->max_hp = be16(d + 34);
            o->atk = be16(d + 36);
            o->def = be16(d + 38);
            o->spe = be16(d + 40);
            o->spa = o->spd = be16(d + 42);
            o->one_special = true;
            o->exp = be24(d + 14);
        } else {
            o->hp = be16(d + 34);
            o->max_hp = be16(d + 36);
            o->atk = be16(d + 38);
            o->def = be16(d + 40);
            o->spe = be16(d + 42);
            o->spa = be16(d + 44);
            o->spd = be16(d + 46);
            o->exp = be24(d + 8);
        }
    }
    /* expérience pour le niveau suivant : tables de croissance Gen 3 (les mêmes en Gen 1 / 2) */
    if (g3 >= 0 && sp3 && sp3 != SPECIES3_EGG && o->level > 0 && o->level < 100) {
        const Gen3Rom* r = gen3_rom(g3, roms.rom[g3], roms.size[g3]);
        if (r) {
            const uint32_t need = exp3_for_level(roms.rom[g3], *r, sp3, o->level + 1);
            o->next = need > o->exp ? need - o->exp : 0;
        }
    }
    return true;
}

/* --- Noms ---------------------------------------------------------------------- */
std::string mon_label(const Slot& s, const RomSet& roms) {
    if (!s.used) return "";
    const int g = s.fmt_game;
    if (s.mon.gen == 3) {
        Mon3 n;
        if (!mon3_unpack(s.mon.data, &n)) return "?";
        if (n.egg()) return "EGG";
        /* ROM Gen 3 : celle du jeu d'origine, sinon n'importe laquelle */
        int rg = -1;
        const Gen3Rom* r = nullptr;
        for (int k = GAME_RUBY - 1; k < GAME_COUNT && !r; k++) {
            const int cand = k < GAME_RUBY ? g : k;
            if (cand < GAME_RUBY || !roms.rom[cand]) continue;
            r = gen3_rom(cand, roms.rom[cand], roms.size[cand]);
            rg = cand;
        }
        const std::string sp = r ? species3_name(roms.rom[rg], roms.size[rg], *r, n.species()) : "#" + std::to_string(n.species());
        return sp + "  Lv" + std::to_string(n.level());
    }
    if (s.egg) return "EGG";
    int rg = g;
    if (rg < 0 || !roms.rom[rg] || game_gen(rg) != s.mon.gen) {
        rg = -1;
        for (int k = 0; k < GAME_COUNT; k++)
            if (roms.rom[k] && game_gen(k) == s.mon.gen) { rg = k; break; }
    }
    const std::string sp = rg >= 0 ? species_name(rg, roms.rom[rg], roms.size[rg], (uint8_t)s.mon.species()) : "?";
    return sp + "  Lv" + std::to_string(s.mon.level());
}

std::string mon_details(const Slot& s, const RomSet& roms) {
    if (!s.used) return "";
    std::string nick, ot;
    unsigned id = 0;
    if (s.mon.gen == 3) {
        nick = decode3(s.mon.nick, 10);
        ot = decode3(s.mon.ot, 7);
        id = (unsigned)(s.mon.data[4] | (s.mon.data[5] << 8));
    } else {
        nick = decode(s.mon.nick, NAME_LENGTH);
        ot = decode(s.mon.ot, NAME_LENGTH);
        id = (unsigned)((s.mon.otid()[0] << 8) | s.mon.otid()[1]);
    }
    char buf[160];
    snprintf(buf, sizeof(buf), "%s  \xC2\xB7  %s  \xC2\xB7  OT %s  ID %05u  \xC2\xB7  Gen %d (%s)", mon_label(s, roms).c_str(),
             nick.c_str(), ot.c_str(), id, s.mon.gen, s.fmt_game >= 0 ? game_display_name(s.fmt_game) : "?");
    return buf;
}

/* --- Manager ----------------------------------------------------------------------- */
Source& Manager::home() {
    if (!home_.loaded) {
        home_ = Source();
        home_.game = SRC_HOME;
        load_home_store(home_);
        home_.loaded = true;
    }
    return home_;
}

Source& Manager::game(int g) {
    Source& s = games_[g];
    if (s.loaded) return s;
    s = Source();
    s.game = g;
    s.loaded = true;
    if (!read_file(sav_path(g), &s.raw)) {
        s.error = "no save";
        return s;
    }
    bool ok;
    if (game_gen(g) == 3) {
        ok = load_gen3(s, roms_);
    } else {
        ok = s.raw.size() >= SRAM_SIZE && sram_valid(g, s.raw.data());
        if (ok) ok = game_gen(g) == 1 ? load_gen1(s, roms_) : load_gen2(s, roms_);
    }
    if (!ok) {
        s.boxes.clear();
        s.error = "no valid save";
    }
    return s;
}

void Manager::reload_all() {
    home_.loaded = false;
    for (Source& s : games_) s.loaded = false;
}

bool Manager::write(Source& s, std::string* err) {
    /* copie de sécurité avant la 1re modification de chaque fichier */
    if (backup_dir_.empty()) {
        char stamp[32];
        const time_t t = time(nullptr);
        strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", localtime(&t));
        backup_dir_ = (fs::path(save_dir()) / "backup" / (std::string("legacy-home-") + stamp)).string();
    }
    std::error_code ec;
    fs::create_directories(backup_dir_, ec);
    std::vector<std::string> files;
    if (s.game == SRC_HOME) files.push_back(home_path());
    else {
        files.push_back(sav_path(s.game));
        if (game_gen(s.game) == 1) files.push_back(boxes_path(s.game));
    }
    for (const std::string& f : files) {
        const fs::path dst = fs::path(backup_dir_) / fs::path(f).filename();
        if (fs::exists(f, ec) && !fs::exists(dst, ec)) fs::copy_file(f, dst, ec);
    }
    if (s.game == SRC_HOME) return save_home_store(s, err);
    if (game_gen(s.game) == 3) return save_gen3(s, err);
    return game_gen(s.game) == 1 ? save_gen1(s, err) : save_gen2(s, err);
}

/* Place m (déjà au bon format) dans dst. */
bool Manager::place(Source& dst, int box, int slot, const Slot& m, int* placed, std::string* why) {
    Box& b = dst.boxes[box];
    int target = -1;
    if (!b.compact && slot >= 0 && slot < (int)b.slots.size() && !b.slots[slot].used) target = slot;
    for (int i = 0; target < 0 && i < (int)b.slots.size(); i++)
        if (!b.slots[i].used) target = i;
    if (target < 0) {
        *why = b.party ? "the party is full" : "this box is full";
        return false;
    }
    b.slots[target] = m;
    *placed = target;
    return true;
}

bool Manager::move(int src_game, int src_box, int src_slot, int dst_game, int dst_box, int dst_slot, std::string* msg) {
    Source& a = src(src_game);
    Source& b = src(dst_game);
    if (!a.error.empty() || !b.error.empty()) {
        *msg = "this save can't be read";
        return false;
    }
    if (src_box < 0 || src_box >= (int)a.boxes.size() || dst_box < 0 || dst_box >= (int)b.boxes.size()) return false;
    Box& from = a.boxes[src_box];
    if (src_slot < 0 || src_slot >= (int)from.slots.size() || !from.slots[src_slot].used) {
        *msg = "this slot is empty";
        return false;
    }
    const Slot orig = from.slots[src_slot];

    /* règles */
    if (from.party && src_game != SRC_HOME) {
        int others = 0;
        for (int i = 0; i < (int)from.slots.size(); i++)
            if (i != src_slot && from.slots[i].used && !from.slots[i].egg) others++;
        if (others == 0 && !(src_game == dst_game && dst_box == src_box)) {
            *msg = "you can't remove the last Pok\xC3\xA9mon of the party";
            return false;
        }
    }
    if (holds_mail(orig) && !(src_game == dst_game)) {
        *msg = "remove the MAIL first";
        return false;
    }
    Slot moved = orig;
    if (dst_game != SRC_HOME && game_gen(dst_game) != orig.mon.gen) {
        if (orig.egg) {
            *msg = "an Egg can't change generation";
            return false;
        }
        Mon out;
        std::string why;
        Record r;
        r.mon = orig.mon;
        Record dummy;
        if (game_gen(dst_game) == 3) dummy.natdex = national_dex(b);
        if (!can_trade(r, orig.fmt_game, dummy, dst_game, roms_, &why) ||
            !convert_mon(orig.mon, orig.fmt_game, dst_game, roms_, &out, &why, false)) {
            *msg = "can't go to " + std::string(game_display_name(dst_game)) + ": " + why;
            return false;
        }
        moved.mon = out;
        moved.fmt_game = dst_game;
    } else if (dst_game != SRC_HOME) {
        moved.fmt_game = dst_game;
    }
    /* état d'avant, pour annuler si la destination refuse */
    const std::vector<Slot> from_before = from.slots, to_before = b.boxes[dst_box].slots;
    from.slots[src_slot] = Slot();
    if (from.compact) { /* liste sans trous */
        std::vector<Slot> rest;
        for (const Slot& s : from.slots)
            if (s.used) rest.push_back(s);
        rest.resize(from.slots.size());
        from.slots = rest;
    }
    int placed = -1;
    std::string why;
    if (!place(b, dst_box, dst_slot, moved, &placed, &why)) {
        from.slots = from_before;
        b.boxes[dst_box].slots = to_before;
        *msg = why;
        return false;
    }
    if (dst_game != SRC_HOME) {
        if (game_gen(dst_game) == 1) dex_gen1(b, roms_, moved);
        else if (game_gen(dst_game) == 2) dex_gen2(b, moved);
        else dex_gen3(b, roms_, moved);
    }
    a.dirty = b.dirty = true;
    if (&a != &b) b.gained = true;
    *msg = mon_label(moved, roms_) + " moved";
    return true;
}

bool Manager::dirty() const {
    if (home_.dirty) return true;
    for (const Source& s : games_)
        if (s.dirty) return true;
    return false;
}

bool Manager::save(std::string* err) {
    std::vector<Source*> order;
    for (int pass = 0; pass < 2; pass++) { /* d'abord ceux qui ont reçu des Pokémon */
        if (home_.dirty && home_.gained == (pass == 0)) order.push_back(&home_);
        for (Source& s : games_)
            if (s.dirty && s.gained == (pass == 0)) order.push_back(&s);
    }
    for (Source* s : order) {
        if (!write(*s, err)) return false;
        s->dirty = s->gained = false;
    }
    return true;
}

bool Manager::move_box(int src_game, int src_box, int dst_game, int dst_box, int* moved, std::string* msg) {
    *moved = 0;
    if (src_game == dst_game && src_box == dst_box) {
        *msg = "choose another box on the other side";
        return false;
    }
    for (;;) {
        Source& a = src(src_game);
        if (src_box >= (int)a.boxes.size()) return false;
        int first = -1;
        for (int i = 0; i < (int)a.boxes[src_box].slots.size() && first < 0; i++)
            if (a.boxes[src_box].slots[i].used) first = i;
        if (first < 0) {
            *msg = std::to_string(*moved) + " Pok\xC3\xA9mon moved";
            return true;
        }
        std::string m;
        if (!move(src_game, src_box, first, dst_game, dst_box, -1, &m)) {
            *msg = std::to_string(*moved) + " moved, then stopped: " + m;
            return *moved > 0;
        }
        (*moved)++;
    }
}

}  // namespace home
}  // namespace solo
