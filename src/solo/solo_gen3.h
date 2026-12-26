/*
 * GB Solo Legacy — Pokémon de 3e génération (Rubis, Saphir, Émeraude,
 * Rouge Feu, Vert Feuille, versions USA).
 *
 * Format « party » de 100 octets : 32 octets d'en-tête, 48 octets de
 * sous-structures chiffrées (personnalité ^ ID dresseur, ordre selon
 * personnalité % 24), puis 20 octets d'état de combat.
 */
#pragma once

#include "solo_gen1.h"

#include <string>
#include <vector>

namespace solo {

constexpr int PARTYMON3_LENGTH = 100;
constexpr int BOXMON3_LENGTH = 80;
constexpr size_t SAV3_SIZE = 0x20000;

/* Adresses des tables de la ROM (symboles pret). */
struct Gen3Rom {
    char code[5];
    uint8_t version;
    uint32_t species_names, base_stats, exp_tables, to_national, to_hoenn, evolutions;
    bool frlg;
};
/* nullptr si la ROM chargée n'est pas la révision attendue */
const Gen3Rom* gen3_rom(int game, const uint8_t* rom, size_t size);
inline bool game_frlg(int game) { return game == GAME_FIRERED || game == GAME_LEAFGREEN; }

/* Vue déchiffrée d'un Pokémon. sub[0..3] = croissance, attaques, EV, divers. */
struct Mon3 {
    uint8_t head[32];
    uint8_t sub[4][12];
    uint8_t tail[20];

    uint32_t pid() const { return rd32(head); }
    uint32_t otid() const { return rd32(head + 4); }
    uint16_t species() const { return rd16(sub[0]); }
    void set_species(uint16_t s) { wr16(sub[0], s); }
    uint16_t item() const { return rd16(sub[0] + 2); }
    void set_item(uint16_t i) { wr16(sub[0] + 2, i); }
    uint32_t exp() const { return rd32(sub[0] + 4); }
    uint8_t pp_bonuses() const { return sub[0][8]; }
    uint8_t friendship() const { return sub[0][9]; }
    uint16_t move(int i) const { return rd16(sub[1] + i * 2); }
    uint8_t pp(int i) const { return sub[1][8 + i]; }
    uint8_t ev(int i) const { return sub[2][i]; } /* PV Att Déf Vit AttSpé DéfSpé */
    uint32_t ivword() const { return rd32(sub[3] + 4); }
    int iv(int i) const { return (int)((ivword() >> (5 * i)) & 31); }
    bool egg() const { return (ivword() >> 30) & 1; }
    int ability_bit() const { return (int)(ivword() >> 31); }
    uint8_t level() const { return tail[4]; }

    static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
    static uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
    static void wr16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
    static void wr32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
};

bool mon3_unpack(const uint8_t* raw, Mon3* out); /* false si somme de contrôle fausse */
void mon3_pack(const Mon3& m, uint8_t* raw);     /* chiffre + somme de contrôle */
uint16_t mon3_species(const uint8_t* raw);       /* 0 si illisible */

/* Texte (jeu de caractères Gen 3, anglais). */
std::string decode3(const uint8_t* text, size_t max_len);
std::vector<uint8_t> encode3(const std::string& utf8, size_t max_len); /* complété par 0xFF */

/* Tables de la ROM */
std::string species3_name(const uint8_t* rom, size_t size, const Gen3Rom& r, uint16_t species);
uint16_t species3_national(const uint8_t* rom, const Gen3Rom& r, uint16_t species);
uint16_t species3_from_national(const uint8_t* rom, const Gen3Rom& r, uint16_t national);
uint16_t species3_hoenn(const uint8_t* rom, const Gen3Rom& r, uint16_t species);
/* Base stats (28 octets) : PV Att Déf Vit AttSpé DéfSpé, ..., sexe @16, croissance @19, talents @22-23 */
const uint8_t* species3_base(const uint8_t* rom, const Gen3Rom& r, uint16_t species);
int level3_from_exp(const uint8_t* rom, const Gen3Rom& r, uint16_t species, uint32_t exp);
uint32_t exp3_for_level(const uint8_t* rom, const Gen3Rom& r, uint16_t species, int level);
/* Recalcule niveau, PV max et statistiques (PV courants plafonnés). */
void mon3_recalc(Mon3* m, const uint8_t* rom, const Gen3Rom& r);
/* Évolution par échange (avec ou sans objet). true si le Pokémon a évolué. */
bool mon3_trade_evolve(Mon3* m, const uint8_t* rom, size_t size, const Gen3Rom& r);

/* Icône de boîte (32 x 32, 1re image) d'une espèce (index interne ; 412 = Œuf),
 * lue dans la ROM : RGBA, couleur 0 transparente. false si la ROM n'est pas
 * une révision connue. */
constexpr uint16_t SPECIES3_EGG = 412;
bool gen3_icon(int game, const uint8_t* rom, size_t size, uint16_t species, uint8_t rgba[32 * 32 * 4], bool shiny = false);
/* Sprite de face (64 x 64, palette normale ou chromatique), lu dans la ROM. */
bool gen3_front_sprite(int game, const uint8_t* rom, size_t size, uint16_t species, bool shiny, uint8_t rgba[64 * 64 * 4]);
/* Nom du talent (bit de talent 0 / 1) d'une espèce ; "" si inconnu. */
std::string gen3_ability_name(int game, const uint8_t* rom, size_t size, uint16_t species, int ability_bit);

/* Sauvegardes */
struct Sav3 {
    std::vector<uint8_t> sb1, sb2, pc; /* blocs reconstitués depuis les sections */
};
bool read_sav3(const std::string& path, Sav3* out);
bool sav3_contains_mon(int game, const Sav3& sav, const uint8_t* raw100);

}  // namespace solo
