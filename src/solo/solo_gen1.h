/*
 * GB Solo Legacy — outils partagés (lanceur + patchs natifs).
 *
 * Structures de données des Pokémon de 1re génération (Rouge/Bleu/Jaune) et
 * de 2e génération (Or/Argent/Cristal), versions USA/Europe ; tables des
 * adresses (générées depuis les symboles pret), jeu de caractères et
 * lecture des sauvegardes.
 */
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace solo {

enum Game {
    GAME_RED = 0, GAME_BLUE = 1, GAME_YELLOW = 2,
    GAME_GOLD = 3, GAME_SILVER = 4, GAME_CRYSTAL = 5,
    GAME_RUBY = 6, GAME_SAPPHIRE = 7, GAME_EMERALD = 8, GAME_FIRERED = 9, GAME_LEAFGREEN = 10,
    GAME_COUNT = 11
};
constexpr int GB_GAME_COUNT = 6; /* jeux Game Boy (Gen 1 et 2) */

inline int game_gen(int game) { return game >= GAME_RUBY ? 3 : game >= GAME_GOLD ? 2 : 1; }
const char* game_id(int game);           /* "red", ..., "crystal" */
const char* game_display_name(int game); /* "Rouge", ..., "Cristal" */
int game_from_id(const std::string& id); /* -1 si inconnu */

struct SoloFar {
    uint8_t bank;
    uint16_t addr;
};

/* Adresses Gen 1 */
struct Symbols {
#define SOLO_SYMBOL_FIELDS
#include "solo_symbols.inc"
#undef SOLO_SYMBOL_FIELDS
};
/* Adresses Gen 2 */
struct Symbols2 {
#define SOLO_SYMBOL_FIELDS
#include "solo_symbols2.inc"
#undef SOLO_SYMBOL_FIELDS
};

const Symbols& symbols(int game);   /* game Gen 1 */
const Symbols2& symbols2(int game); /* game Gen 2 */

inline size_t rom_offset(SoloFar far) {
    return far.bank == 0 ? far.addr : (size_t)far.bank * 0x4000u + (far.addr - 0x4000u);
}
/* Offset dans la SRAM (fichier .sav) d'une adresse de la banque 1. */
inline size_t sram_bank1(uint16_t addr) { return 0x2000u + (addr - 0xA000u); }

constexpr int NAME_LENGTH = 11;
constexpr int PARTY_LENGTH = 6;
constexpr int MONS_PER_BOX = 20;
constexpr int PARTYMON_LENGTH = 44;   /* Gen 1 */
constexpr int BOXMON_LENGTH = 33;     /* Gen 1 */
constexpr int PARTYMON2_LENGTH = 48;  /* Gen 2 */
constexpr int BOXMON2_LENGTH = 32;    /* Gen 2 */

/* Offsets Gen 1 */
constexpr int MON_SPECIES = 0;
constexpr int MON_HP = 1;
constexpr int MON_BOX_LEVEL = 3;
constexpr int MON_OTID = 12;
constexpr int MON_DVS = 27;
constexpr int MON_LEVEL = 33;
/* Offsets Gen 2 */
constexpr int MON2_ITEM = 1;
constexpr int MON2_MOVES = 2;
constexpr int MON2_OTID = 6;
constexpr int MON2_DVS = 21;
constexpr int MON2_LEVEL = 31;
constexpr int MON2_HP = 34;

constexpr uint8_t EGG_SPECIES = 0xFD; /* dans la liste d'espèces Gen 2 */

/* Un Pokémon complet, au format de sa génération. */
uint16_t mon3_species(const uint8_t* raw); /* solo_gen3.cpp */

struct Mon {
    uint8_t data[100] = {}; /* Gen 3 : format « party » de 100 octets, chiffré */
    uint8_t ot[NAME_LENGTH] = {};
    uint8_t nick[NAME_LENGTH] = {};
    uint8_t gen = 1;

    int length() const { return gen == 3 ? 100 : gen == 2 ? PARTYMON2_LENGTH : PARTYMON_LENGTH; }
    int box_length() const { return gen == 3 ? 80 : gen == 2 ? BOXMON2_LENGTH : BOXMON_LENGTH; }
    /* Gen 1 : index interne ; Gen 2 : numéro de Pokédex ; Gen 3 : index interne */
    uint16_t species() const { return gen == 3 ? mon3_species(data) : data[0]; }
    uint8_t level() const { return gen == 3 ? data[84] : gen == 2 ? data[MON2_LEVEL] : data[MON_LEVEL]; }
    uint16_t hp() const {
        if (gen == 3) return (uint16_t)(data[86] | (data[87] << 8));
        const int o = gen == 2 ? MON2_HP : MON_HP;
        return (uint16_t)((data[o] << 8) | data[o + 1]);
    }
    const uint8_t* otid() const { return data + (gen == 3 ? 4 : gen == 2 ? MON2_OTID : MON_OTID); }
    bool valid() const { return species() != 0 && (gen == 3 || species() != 0xFF); }
};

/* Deux Pokémon sont « le même » si leurs données de boîte, leur DO et leur
 * surnom sont identiques (Gen 1 : l'octet de niveau de boîte est ignoré). */
bool same_mon(const Mon& a, const uint8_t* boxmon, const uint8_t* ot, const uint8_t* nick);

/* --- Jeu de caractères (identique en Gen 1 et Gen 2 pour l'essentiel) --- */

std::vector<uint8_t> encode(const std::string& utf8);
std::string decode(const uint8_t* text, size_t max_len);

class TextBuilder {
public:
    TextBuilder() { bytes_.push_back(0x00); /* TX_START */ }
    TextBuilder& text(const std::string& s);
    TextBuilder& name(const uint8_t* name11);
    TextBuilder& line(const std::string& s = "");
    TextBuilder& para(const std::string& s = "");
    TextBuilder& cont(const std::string& s = "");
    std::vector<uint8_t> done();
    std::vector<uint8_t> prompt();
private:
    std::vector<uint8_t> finish(uint8_t terminator);
    std::vector<uint8_t> bytes_;
};

/* --- Données de la ROM ------------------------------------------------ */

/* Nom d'espèce (index interne en Gen 1, numéro de Pokédex en Gen 2). */
std::string species_name(int game, const uint8_t* rom, size_t rom_size, uint8_t species);
/* Gen 1 : numéro de Pokédex d'un index interne (0 si inconnu). */
uint8_t pokedex_number(int game, const uint8_t* rom, size_t rom_size, uint8_t species);
/* Gen 1 : index interne d'un numéro de Pokédex (0 si inconnu). */
uint8_t internal_index(int game, const uint8_t* rom, size_t rom_size, uint8_t dex);

/* --- Fichiers de sauvegarde (.sav, 32 Ko) ---------------------------- */

constexpr size_t SRAM_SIZE = 0x8000;
/* Gen 1 */
constexpr size_t SRAM_GAME_DATA = 0x2598;
constexpr size_t SRAM_PLAYER_NAME = 0x2598;
constexpr size_t SRAM_MAIN_DATA = 0x25A3;
constexpr size_t SRAM_SPRITE_DATA = 0x2D2C;
constexpr size_t SRAM_PARTY_DATA = 0x2F2C;
constexpr size_t SRAM_CUR_BOX_DATA = 0x30C0;
constexpr size_t SRAM_TILE_ANIMATIONS = 0x3522;
constexpr size_t SRAM_CHECKSUM = 0x3523;

uint8_t sram_checksum(const uint8_t* sram); /* Gen 1 */
bool sram_valid(int game, const uint8_t* sram);
bool read_sav(const std::string& path, std::vector<uint8_t>* out);

/* Nom et numéro de dresseur d'une sauvegarde valide. */
bool sram_trainer(int game, const uint8_t* sram, std::string* name, unsigned* id);

/* Cherche un Pokémon dans l'équipe (et la boîte courante en Gen 1). */
bool sram_contains_mon(int game, const uint8_t* sram, const Mon& mon);

/* --- Sauvegarde automatique au changement de carte (solo_autosave.cpp) --- */
bool autosave_enabled();
void autosave_init(bool on);                 /* réglage du lanceur, sans l'enregistrer */
void autosave_set(bool on);                  /* menu du jeu : change et enregistre */
void autosave_set_persist(void (*fn)(bool)); /* enregistrement du réglage */
void autosave_show_icon();
/* Poké Ball par-dessus l'image du jeu (ARGB8888, stride en pixels). */
void autosave_draw_icon(uint32_t* px, int stride, int w, int h);

}  // namespace solo
