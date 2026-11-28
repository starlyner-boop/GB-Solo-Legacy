#include "solo_gen1.h"

#include <stdio.h>
#include <string.h>

namespace solo {

static const Symbols kSymbols[3] = {
#include "solo_symbols.inc"
};

static const Symbols2 kSymbols2[3] = {
#include "solo_symbols2.inc"
};

const Symbols& symbols(int game) { return kSymbols[game < GAME_GOLD ? game : 0]; }
const Symbols2& symbols2(int game) { return kSymbols2[game >= GAME_GOLD && game <= GAME_CRYSTAL ? game - GAME_GOLD : 0]; }

const char* game_id(int game) {
    switch (game) {
        case GAME_RED: return "red";
        case GAME_BLUE: return "blue";
        case GAME_YELLOW: return "yellow";
        case GAME_GOLD: return "gold";
        case GAME_SILVER: return "silver";
        case GAME_CRYSTAL: return "crystal";
        case GAME_RUBY: return "ruby";
        case GAME_SAPPHIRE: return "sapphire";
        case GAME_EMERALD: return "emerald";
        case GAME_FIRERED: return "firered";
        case GAME_LEAFGREEN: return "leafgreen";
        default: return "?";
    }
}

const char* game_display_name(int game) {
    switch (game) {
        case GAME_RED: return "Red";
        case GAME_BLUE: return "Blue";
        case GAME_YELLOW: return "Yellow";
        case GAME_GOLD: return "Gold";
        case GAME_SILVER: return "Silver";
        case GAME_CRYSTAL: return "Crystal";
        case GAME_RUBY: return "Ruby";
        case GAME_SAPPHIRE: return "Sapphire";
        case GAME_EMERALD: return "Emerald";
        case GAME_FIRERED: return "FireRed";
        case GAME_LEAFGREEN: return "LeafGreen";
        default: return "?";
    }
}

int game_from_id(const std::string& id) {
    for (int g = 0; g < GAME_COUNT; g++) {
        if (id == game_id(g)) return g;
    }
    return -1;
}

bool same_mon(const Mon& a, const uint8_t* boxmon, const uint8_t* ot, const uint8_t* nick) {
    for (int i = 0; i < a.box_length(); i++) {
        if (a.gen == 1 && i == MON_BOX_LEVEL) continue;
        if (a.data[i] != boxmon[i]) return false;
    }
    return memcmp(a.ot, ot, NAME_LENGTH) == 0 && memcmp(a.nick, nick, NAME_LENGTH) == 0;
}

/* --- Charset ---------------------------------------------------------- */

static int encode_char(uint32_t c) {
    if (c >= 'A' && c <= 'Z') return 0x80 + (int)(c - 'A');
    if (c >= 'a' && c <= 'z') return 0xA0 + (int)(c - 'a');
    if (c >= '0' && c <= '9') return 0xF6 + (int)(c - '0');
    switch (c) {
        case ' ': return 0x7F;
        case '#': return 0x54; /* POKé */
        case 0xE9: return 0xBA; /* é */
        case '\'': return 0xE0;
        case '-': return 0xE3;
        case '?': return 0xE6;
        case '!': return 0xE7;
        case '.': return 0xE8;
        case '/': return 0xF3;
        case ',': return 0xF4;
        case ':': return 0x9C;
        case '(': return 0x9A;
        case ')': return 0x9B;
        default: return 0xE6;  /* ? */
    }
}

std::vector<uint8_t> encode(const std::string& utf8) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i < utf8.size();) {
        uint32_t c = (uint8_t)utf8[i];
        if (c >= 0xC0 && i + 1 < utf8.size()) {
            c = ((c & 0x1F) << 6) | ((uint8_t)utf8[i + 1] & 0x3F);
            i += 2;
        } else {
            i += 1;
        }
        out.push_back((uint8_t)encode_char(c));
    }
    return out;
}

std::string decode(const uint8_t* text, size_t max_len) {
    std::string out;
    for (size_t i = 0; i < max_len; i++) {
        uint8_t c = text[i];
        if (c == 0x50) break;
        if (c >= 0x80 && c <= 0x99) out += (char)('A' + (c - 0x80));
        else if (c >= 0xA0 && c <= 0xB9) out += (char)('a' + (c - 0xA0));
        else if (c >= 0xF6) out += (char)('0' + (c - 0xF6));
        else if (c == 0x7F) out += ' ';
        else if (c == 0xBA) out += "\xC3\xA9";
        else if (c == 0xE0) out += '\'';
        else if (c == 0xE3) out += '-';
        else if (c == 0xE6) out += '?';
        else if (c == 0xE7) out += '!';
        else if (c == 0xE8) out += '.';
        else if (c == 0xEF) out += "\xE2\x99\x82"; /* ♂ */
        else if (c == 0xF5) out += "\xE2\x99\x80"; /* ♀ */
        else if (c == 0xF4) out += ',';
        else if (c == 0xF3) out += '/';
        else if (c == 0x54) out += "POK\xC3\xA9";
        else if (c == 0x9A) out += '(';
        else if (c == 0x9B) out += ')';
        else if (c == 0x9C) out += ':';
        else out += '?';
    }
    return out;
}

TextBuilder& TextBuilder::text(const std::string& s) {
    std::vector<uint8_t> e = encode(s);
    bytes_.insert(bytes_.end(), e.begin(), e.end());
    return *this;
}

TextBuilder& TextBuilder::name(const uint8_t* name11) {
    for (int i = 0; i < NAME_LENGTH && name11[i] != 0x50; i++) {
        /* jamais de caractère de contrôle dans un nom imprimé */
        bytes_.push_back(name11[i] >= 0x60 ? name11[i] : 0xE6);
    }
    return *this;
}

TextBuilder& TextBuilder::line(const std::string& s) {
    bytes_.push_back(0x4F);
    return text(s);
}

TextBuilder& TextBuilder::para(const std::string& s) {
    bytes_.push_back(0x51);
    return text(s);
}

TextBuilder& TextBuilder::cont(const std::string& s) {
    bytes_.push_back(0x55);
    return text(s);
}

std::vector<uint8_t> TextBuilder::finish(uint8_t terminator) {
    std::vector<uint8_t> out = bytes_;
    out.push_back(terminator);
    out.push_back(0x50); /* TX_END */
    return out;
}

std::vector<uint8_t> TextBuilder::done() { return finish(0x57); }
std::vector<uint8_t> TextBuilder::prompt() { return finish(0x58); }

/* --- ROM -------------------------------------------------------------- */

std::string species_name(int game, const uint8_t* rom, size_t rom_size, uint8_t species) {
    if (!rom || species == 0) return "?";
    const SoloFar table = game_gen(game) == 2 ? symbols2(game).PokemonNames : symbols(game).MonsterNames;
    size_t off = rom_offset(table) + (size_t)(species - 1) * 10u;
    if (off + 10 > rom_size) return "?";
    uint8_t buf[11];
    memcpy(buf, rom + off, 10);
    buf[10] = 0x50;
    return decode(buf, 11);
}

uint8_t pokedex_number(int game, const uint8_t* rom, size_t rom_size, uint8_t species) {
    if (!rom || species == 0) return 0;
    size_t off = rom_offset(symbols(game).PokedexOrder) + (size_t)(species - 1);
    if (off >= rom_size) return 0;
    return rom[off];
}

uint8_t internal_index(int game, const uint8_t* rom, size_t rom_size, uint8_t dex) {
    if (!rom || dex == 0) return 0;
    const size_t base = rom_offset(symbols(game).PokedexOrder);
    for (int i = 0; i < 190 && base + i < rom_size; i++) {
        if (rom[base + i] == dex) return (uint8_t)(i + 1);
    }
    return 0;
}

/* --- Sauvegardes ------------------------------------------------------ */

uint8_t sram_checksum(const uint8_t* sram) {
    uint8_t sum = 0;
    for (size_t i = SRAM_GAME_DATA; i < SRAM_CHECKSUM; i++) sum = (uint8_t)(sum + sram[i]);
    return (uint8_t)~sum;
}

bool sram_valid(int game, const uint8_t* sram) {
    if (game_gen(game) == 1) return sram_checksum(sram) == sram[SRAM_CHECKSUM];
    /* Gen 2 : somme 16 bits (petit-boutiste) de sGameData..sGameDataEnd */
    const Symbols2& s = symbols2(game);
    uint16_t sum = 0;
    for (size_t i = sram_bank1(s.sGameData); i < sram_bank1(s.sGameDataEnd); i++) sum = (uint16_t)(sum + sram[i]);
    const size_t c = sram_bank1(s.sChecksum);
    /* une SRAM vide a une somme nulle : on exige aussi un nom de dresseur */
    const uint8_t first = sram[sram_bank1(s.sPlayerData) + (s.wPlayerName - s.wPlayerData)];
    return first >= 0x80 && first < 0xC0 && sum == (uint16_t)(sram[c] | (sram[c + 1] << 8));
}

bool sram_trainer(int game, const uint8_t* sram, std::string* name, unsigned* id) {
    if (!sram_valid(game, sram)) return false;
    const uint8_t* n;
    const uint8_t* i;
    if (game_gen(game) == 1) {
        const Symbols& s = symbols(game);
        n = sram + SRAM_PLAYER_NAME;
        i = sram + SRAM_MAIN_DATA + (s.wPlayerID - s.wMainDataStart);
    } else {
        const Symbols2& s = symbols2(game);
        n = sram + sram_bank1(s.sPlayerData) + (s.wPlayerName - s.wPlayerData);
        i = sram + sram_bank1(s.sPlayerData) + (s.wPlayerID - s.wPlayerData);
    }
    if (name) *name = decode(n, NAME_LENGTH);
    if (id) *id = (unsigned)((i[0] << 8) | i[1]);
    return true;
}

bool read_sav(const std::string& path, std::vector<uint8_t>* out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out->assign(SRAM_SIZE, 0);
    size_t n = fread(out->data(), 1, SRAM_SIZE, f);
    fclose(f);
    return n >= SRAM_CHECKSUM + 1;
}

bool sram_contains_mon(int game, const uint8_t* sram, const Mon& mon) {
    if (game_gen(game) == 2) {
        const Symbols2& s = symbols2(game);
        const uint8_t* data = sram + sram_bank1(s.sPokemonData);
        auto at = [&](uint16_t w) { return data + (w - s.wPokemonData); };
        const int count = *at(s.wPartyCount) > PARTY_LENGTH ? PARTY_LENGTH : *at(s.wPartyCount);
        for (int i = 0; i < count; i++) {
            if (same_mon(mon, at(s.wPartyMons) + i * PARTYMON2_LENGTH, at(s.wPartyMonOTs) + i * NAME_LENGTH,
                         at(s.wPartyMonNicknames) + i * NAME_LENGTH))
                return true;
        }
        return false;
    }
    const Symbols& s = symbols(game);
    /* L'équipe et la boîte courante sont copiées telles quelles depuis la
     * WRAM : on retrouve les mêmes décalages relatifs. */
    const uint8_t* party = sram + SRAM_PARTY_DATA;
    const int count = party[0] > PARTY_LENGTH ? PARTY_LENGTH : party[0];
    for (int i = 0; i < count; i++) {
        const uint8_t* m = party + (s.wPartyMons - s.wPartyDataStart) + i * PARTYMON_LENGTH;
        const uint8_t* ot = party + (s.wPartyMonOT - s.wPartyDataStart) + i * NAME_LENGTH;
        const uint8_t* nick = party + (s.wPartyMonNicks - s.wPartyDataStart) + i * NAME_LENGTH;
        if (same_mon(mon, m, ot, nick)) return true;
    }
    const uint8_t* box = sram + SRAM_CUR_BOX_DATA;
    const int bcount = box[0] > MONS_PER_BOX ? MONS_PER_BOX : box[0];
    for (int i = 0; i < bcount; i++) {
        const uint8_t* m = box + (s.wBoxMons - s.wBoxDataStart) + i * BOXMON_LENGTH;
        const uint8_t* ot = box + (s.wBoxMonOT - s.wBoxDataStart) + i * NAME_LENGTH;
        const uint8_t* nick = box + (s.wBoxMonNicks - s.wBoxDataStart) + i * NAME_LENGTH;
        if (same_mon(mon, m, ot, nick)) return true;
    }
    return false;
}

}  // namespace solo
