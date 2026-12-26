#include "solo_gen3.h"

#include "oklab.h"

#include <math.h>
#include <algorithm>
#include <stdio.h>
#include <string.h>

namespace solo {

/* Symboles pret (branche symbols) : pokeruby_rev2, pokesapphire, pokeemerald,
 * pokefirered, pokeleafgreen. */
static const Gen3Rom kRoms[5] = {
    {"AXVE", 2, 0x081f7184, 0x081fec30, 0x081fdf90, 0x081fc52e, 0x081fc1f8, 0x08203b80, false},
    {"AXPE", 0, 0x081f70fc, 0x081feba8, 0x081fdf08, 0x081fc4a6, 0x081fc170, 0x08203af8, false},
    {"BPEE", 0, 0x083185c8, 0x083203cc, 0x0831f72c, 0x0831dc82, 0x0831d94c, 0x0832531c, false},
    {"BPRE", 0, 0x08245ee0, 0x08254784, 0x08253ae4, 0x08251fee, 0x08251cb8, 0x08259754, true},
    {"BPGE", 0, 0x08245ebc, 0x08254760, 0x08253ac0, 0x08251fca, 0x08251c94, 0x08259734, true},
};

constexpr uint16_t NUM_SPECIES3 = 412;
constexpr uint16_t ITEM_EVERSTONE = 195;

const Gen3Rom* gen3_rom(int game, const uint8_t* rom, size_t size) {
    if (game < GAME_RUBY || game > GAME_LEAFGREEN || !rom || size < 0x01000000) return nullptr;
    const Gen3Rom& r = kRoms[game - GAME_RUBY];
    if (memcmp(rom + 0xAC, r.code, 4) != 0 || rom[0xBC] != r.version) return nullptr;
    return &r;
}

static size_t off(uint32_t addr) { return (size_t)(addr - 0x08000000u); }

/* --- Chiffrement ------------------------------------------------------ */

/* Place de chaque bloc (Growth, Attacks, EVs, Misc) selon personnalité % 24 :
 * la même table que GetSubstruct dans les jeux. */
static const uint8_t kOrder[24][4] = {
    {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1},
    {1, 0, 2, 3}, {1, 0, 3, 2}, {2, 0, 1, 3}, {3, 0, 1, 2}, {2, 0, 3, 1}, {3, 0, 2, 1},
    {1, 2, 0, 3}, {1, 3, 0, 2}, {2, 1, 0, 3}, {3, 1, 0, 2}, {2, 3, 0, 1}, {3, 2, 0, 1},
    {1, 2, 3, 0}, {1, 3, 2, 0}, {2, 1, 3, 0}, {3, 1, 2, 0}, {2, 3, 1, 0}, {3, 2, 1, 0},
};

bool mon3_unpack(const uint8_t* raw, Mon3* m) {
    memcpy(m->head, raw, 32);
    memcpy(m->tail, raw + 80, 20);
    const uint32_t key = m->pid() ^ m->otid();
    const uint8_t* ord = kOrder[m->pid() % 24];
    uint16_t sum = 0;
    for (int block = 0; block < 4; block++) {
        uint8_t* s = m->sub[block];
        for (int w = 0; w < 3; w++) {
            const uint32_t v = Mon3::rd32(raw + 32 + ord[block] * 12 + w * 4) ^ key;
            Mon3::wr32(s + w * 4, v);
            sum = (uint16_t)(sum + (v & 0xFFFF) + (v >> 16));
        }
    }
    return sum == Mon3::rd16(raw + 28);
}

void mon3_pack(const Mon3& m, uint8_t* raw) {
    memcpy(raw, m.head, 32);
    memcpy(raw + 80, m.tail, 20);
    const uint32_t key = m.pid() ^ m.otid();
    const uint8_t* ord = kOrder[m.pid() % 24];
    uint16_t sum = 0;
    for (int block = 0; block < 4; block++) {
        const uint8_t* s = m.sub[block];
        for (int w = 0; w < 3; w++) {
            const uint32_t v = Mon3::rd32(s + w * 4);
            sum = (uint16_t)(sum + (v & 0xFFFF) + (v >> 16));
            Mon3::wr32(raw + 32 + ord[block] * 12 + w * 4, v ^ key);
        }
    }
    Mon3::wr16(raw + 28, sum);
}

uint16_t mon3_species(const uint8_t* raw) {
    Mon3 m;
    if (!mon3_unpack(raw, &m)) return 0;
    return m.species();
}

/* --- Texte ------------------------------------------------------------ */

std::string decode3(const uint8_t* t, size_t n) {
    std::string s;
    for (size_t i = 0; i < n && t[i] != 0xFF; i++) {
        const uint8_t c = t[i];
        if (c >= 0xBB && c <= 0xD4) s += (char)('A' + (c - 0xBB));
        else if (c >= 0xD5 && c <= 0xEE) s += (char)('a' + (c - 0xD5));
        else if (c >= 0xA1 && c <= 0xAA) s += (char)('0' + (c - 0xA1));
        else if (c == 0x00) s += ' ';
        else if (c == 0x1B) s += "\xC3\xA9";
        else if (c == 0xAB) s += '!';
        else if (c == 0xAC) s += '?';
        else if (c == 0xAD) s += '.';
        else if (c == 0xAE) s += '-';
        else if (c == 0xB0) s += "\xE2\x80\xA6";
        else if (c == 0xB4) s += '\'';
        else if (c == 0xB5) s += "\xE2\x99\x82";
        else if (c == 0xB6) s += "\xE2\x99\x80";
        else if (c == 0xB8) s += ',';
        else if (c == 0xBA) s += '/';
        else if (c == 0xF0) s += ':';
        else s += '?';
    }
    return s;
}

std::vector<uint8_t> encode3(const std::string& u, size_t n) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i < u.size() && out.size() < n;) {
        const unsigned char c = (unsigned char)u[i];
        uint8_t b = 0xAC;
        size_t adv = 1;
        if (c >= 'A' && c <= 'Z') b = (uint8_t)(0xBB + (c - 'A'));
        else if (c >= 'a' && c <= 'z') b = (uint8_t)(0xD5 + (c - 'a'));
        else if (c >= '0' && c <= '9') b = (uint8_t)(0xA1 + (c - '0'));
        else if (c == ' ') b = 0x00;
        else if (c == '!') b = 0xAB;
        else if (c == '?') b = 0xAC;
        else if (c == '.') b = 0xAD;
        else if (c == '-') b = 0xAE;
        else if (c == '\'') b = 0xB4;
        else if (c == ',') b = 0xB8;
        else if (c == '/') b = 0xBA;
        else if (c == ':') b = 0xF0;
        else if (u.compare(i, 2, "\xC3\xA9") == 0) { b = 0x1B; adv = 2; }
        else if (u.compare(i, 3, "\xE2\x99\x82") == 0) { b = 0xB5; adv = 3; }
        else if (u.compare(i, 3, "\xE2\x99\x80") == 0) { b = 0xB6; adv = 3; }
        else if (u.compare(i, 3, "\xE2\x80\xA6") == 0) { b = 0xB0; adv = 3; }
        else if (c >= 0x80) { adv = 1; while (i + adv < u.size() && ((unsigned char)u[i + adv] & 0xC0) == 0x80) adv++; }
        out.push_back(b);
        i += adv;
    }
    while (out.size() < n) out.push_back(0xFF);
    return out;
}

/* --- Tables de la ROM -------------------------------------------------- */

std::string species3_name(const uint8_t* rom, size_t size, const Gen3Rom& r, uint16_t species) {
    if (species == 0 || species >= NUM_SPECIES3) return "?";
    const size_t o = off(r.species_names) + (size_t)species * 11u;
    if (o + 11 > size) return "?";
    return decode3(rom + o, 11);
}

uint16_t species3_national(const uint8_t* rom, const Gen3Rom& r, uint16_t species) {
    if (species == 0 || species >= NUM_SPECIES3) return 0;
    return Mon3::rd16(rom + off(r.to_national) + (size_t)(species - 1) * 2u);
}

uint16_t species3_from_national(const uint8_t* rom, const Gen3Rom& r, uint16_t national) {
    for (uint16_t s = 1; s < NUM_SPECIES3; s++)
        if (species3_national(rom, r, s) == national) return s;
    return 0;
}

uint16_t species3_hoenn(const uint8_t* rom, const Gen3Rom& r, uint16_t species) {
    if (species == 0 || species >= NUM_SPECIES3) return 0;
    return Mon3::rd16(rom + off(r.to_hoenn) + (size_t)(species - 1) * 2u);
}

const uint8_t* species3_base(const uint8_t* rom, const Gen3Rom& r, uint16_t species) {
    if (species >= NUM_SPECIES3) species = 0;
    return rom + off(r.base_stats) + (size_t)species * 28u;
}

uint32_t exp3_for_level(const uint8_t* rom, const Gen3Rom& r, uint16_t species, int level) {
    const int growth = species3_base(rom, r, species)[19] % 6;
    if (level < 1) level = 1;
    if (level > 100) level = 100;
    return Mon3::rd32(rom + off(r.exp_tables) + ((size_t)growth * 101 + (size_t)level) * 4u);
}

int level3_from_exp(const uint8_t* rom, const Gen3Rom& r, uint16_t species, uint32_t exp) {
    int level = 1;
    while (level < 100 && exp3_for_level(rom, r, species, level + 1) <= exp) level++;
    return level;
}

void mon3_recalc(Mon3* m, const uint8_t* rom, const Gen3Rom& r) {
    const uint16_t sp = m->species();
    const uint8_t* b = species3_base(rom, r, sp);
    const int level = level3_from_exp(rom, r, sp, m->exp());
    const int nature = (int)(m->pid() % 25);
    int st[6];
    for (int i = 0; i < 6; i++) {
        const int v = (2 * b[i] + m->iv(i) + m->ev(i) / 4) * level / 100;
        if (i == 0) {
            st[i] = species3_national(rom, r, sp) == 292 ? 1 : v + level + 10; /* Munja */
        } else {
            int s = v + 5;
            /* nature : stat augmentée = nature/5, diminuée = nature%5 (Att Déf Vit AttSpé DéfSpé) */
            if (nature / 5 != nature % 5) {
                if (nature / 5 == i - 1) s = s * 110 / 100;
                if (nature % 5 == i - 1) s = s * 90 / 100;
            }
            st[i] = s;
        }
    }
    const int old_max = Mon3::rd16(m->tail + 8);
    int hp = Mon3::rd16(m->tail + 6);
    /* comme le jeu : les PV gagnés à l'évolution / au changement de niveau s'ajoutent */
    hp += st[0] - old_max;
    if (old_max == 0) hp = st[0];
    if (hp < 0) hp = 0;
    if (hp > st[0]) hp = st[0];
    m->tail[4] = (uint8_t)level;
    Mon3::wr16(m->tail + 6, (uint16_t)hp);
    for (int i = 0; i < 6; i++) Mon3::wr16(m->tail + 8 + i * 2, (uint16_t)st[i]);
}

bool mon3_trade_evolve(Mon3* m, const uint8_t* rom, size_t size, const Gen3Rom& r) {
    if (m->egg() || m->item() == ITEM_EVERSTONE) return false;
    const uint16_t sp = m->species();
    if (sp == 0 || sp >= NUM_SPECIES3) return false;
    for (int i = 0; i < 5; i++) {
        const uint8_t* e = rom + off(r.evolutions) + ((size_t)sp * 5 + i) * 8u;
        const uint16_t method = Mon3::rd16(e), param = Mon3::rd16(e + 2), target = Mon3::rd16(e + 4);
        const bool ok = (method == 5) || (method == 6 && param == m->item()); /* EVO_TRADE, EVO_TRADE_ITEM */
        if (!ok || target == 0 || target >= NUM_SPECIES3) continue;
        /* surnom par défaut -> nouveau nom d'espèce */
        const bool default_name = decode3(m->head + 8, 10) == species3_name(rom, size, r, sp);
        m->set_species(target);
        if (method == 6) m->set_item(0);
        if (default_name) {
            const std::vector<uint8_t> n = encode3(species3_name(rom, size, r, target), 10);
            memcpy(m->head + 8, n.data(), 10);
        }
        mon3_recalc(m, rom, r);
        return true;
    }
    return false;
}

/* --- Icônes de boîte ------------------------------------------------------ */
static bool shiny_icon_colors(int game, const uint8_t* rom, size_t size, uint16_t species, const int used[16],
                              uint8_t colors[16][3]);

/* gMonIconTable (440 pointeurs vers 2 images 4 bpp de 32 x 32),
 * gMonIconPaletteIndices (440 octets), gMonIconPalettes (3 x 16 couleurs). */
bool gen3_icon(int game, const uint8_t* rom, size_t size, uint16_t species, uint8_t rgba[32 * 32 * 4], bool shiny) {
    struct IconAddrs {
        uint32_t table, indices, palettes;
    };
    static const IconAddrs kIcons[5] = {
        {0x083bbd3c, 0x083bc41c, 0x08e966d8}, /* Rubis rév. 2 */
        {0x083bbd78, 0x083bc458, 0x08e966d8}, /* Saphir */
        {0x0857bca8, 0x0857c388, 0x08dde1f8}, /* Émeraude */
        {0x083d37a0, 0x083d3e80, 0x083d3740}, /* Rouge Feu 1.0 */
        {0x083d35dc, 0x083d3cbc, 0x083d357c}, /* Vert Feuille 1.0 */
    };
    if (game < GAME_RUBY || game >= GAME_COUNT || !gen3_rom(game, rom, size) || species >= 440) return false;
    const IconAddrs& a = kIcons[game - GAME_RUBY];
    auto at = [&](uint32_t addr, size_t len) -> const uint8_t* {
        const size_t off = addr - 0x08000000u;
        return addr >= 0x08000000u && off + len <= size ? rom + off : nullptr;
    };
    const uint8_t* ptr = at(a.table + species * 4u, 4);
    const uint8_t* pal_i = at(a.indices + species, 1);
    if (!ptr || !pal_i || *pal_i > 2) return false;
    const uint8_t* img = at(Mon3::rd32(ptr), 0x200);
    const uint8_t* pal = at(a.palettes + *pal_i * 32u, 32);
    if (!img || !pal) return false;
    uint8_t colors[16][3];
    for (int c = 0; c < 16; c++) {
        const uint16_t col = Mon3::rd16(pal + c * 2);
        for (int k = 0; k < 3; k++) colors[c][k] = (uint8_t)(((col >> (5 * k)) & 31) * 255 / 31);
    }
    if (shiny) {
        int used[16] = {}; /* couleurs utilisées par l'icône */
        for (int i = 0; i < 0x200; i++) {
            used[img[i] & 15]++;
            used[img[i] >> 4]++;
        }
        if (!shiny_icon_colors(game, rom, size, species, used, colors)) return false;
    }
    for (int ty = 0; ty < 4; ty++) {
        for (int tx = 0; tx < 4; tx++) {
            const uint8_t* tile = img + (ty * 4 + tx) * 32;
            for (int y = 0; y < 8; y++) {
                for (int x = 0; x < 8; x++) {
                    const uint8_t b = tile[y * 4 + x / 2];
                    const int c = (x & 1) ? b >> 4 : b & 15;
                    uint8_t* px = rgba + ((ty * 8 + y) * 32 + tx * 8 + x) * 4;
                    memcpy(px, colors[c], 3);
                    px[3] = c == 0 ? 0 : 255;
                }
            }
        }
    }
    return true;
}

/* --- Sprites de face et talents ------------------------------------------- */
namespace {
struct PicAddrs {
    uint32_t front, pal, shiny, abilities;
};
const PicAddrs kPics[5] = {
    {0x081e836c, 0x081ea5cc, 0x081eb38c, 0x081fa260}, /* Rubis rév. 2 */
    {0x081e82e4, 0x081ea544, 0x081eb304, 0x081fa1d8}, /* Saphir */
    {0x0830a18c, 0x08303678, 0x08304438, 0x0831b6db}, /* Émeraude */
    {0x082350ac, 0x0823730c, 0x082380cc, 0x0824fc40}, /* Rouge Feu 1.0 */
    {0x08235088, 0x082372e8, 0x082380a8, 0x0824fc1c}, /* Vert Feuille 1.0 */
};

/* Décompression LZ77 (BIOS GBA, type 0x10). */
bool lz77(const uint8_t* rom, size_t size, uint32_t addr, std::vector<uint8_t>* out) {
    if (addr < 0x08000000u) return false;
    size_t p = addr - 0x08000000u;
    if (p + 4 > size || rom[p] != 0x10) return false;
    const size_t len = rom[p + 1] | (rom[p + 2] << 8) | (rom[p + 3] << 16);
    if (len == 0 || len > 0x10000) return false;
    p += 4;
    out->clear();
    while (out->size() < len) {
        if (p >= size) return false;
        const uint8_t flags = rom[p++];
        for (int bit = 7; bit >= 0 && out->size() < len; bit--) {
            if (flags & (1 << bit)) {
                if (p + 2 > size) return false;
                const int n = (rom[p] >> 4) + 3, disp = (((rom[p] & 15) << 8) | rom[p + 1]) + 1;
                p += 2;
                if ((size_t)disp > out->size()) return false;
                for (int k = 0; k < n && out->size() < len; k++) out->push_back((*out)[out->size() - disp]);
            } else {
                if (p >= size) return false;
                out->push_back(rom[p++]);
            }
        }
    }
    return true;
}
}  // namespace

bool gen3_front_sprite(int game, const uint8_t* rom, size_t size, uint16_t species, bool shiny, uint8_t rgba[64 * 64 * 4]) {
    if (game < GAME_RUBY || game >= GAME_COUNT || !gen3_rom(game, rom, size) || species == 0 || species >= 440) return false;
    const PicAddrs& a = kPics[game - GAME_RUBY];
    auto rd = [&](uint32_t addr) -> uint32_t {
        const size_t off = addr - 0x08000000u;
        return addr >= 0x08000000u && off + 4 <= size ? Mon3::rd32(rom + off) : 0;
    };
    std::vector<uint8_t> img, pal;
    if (!lz77(rom, size, rd(a.front + species * 8u), &img) || img.size() < 0x800) return false;
    if (!lz77(rom, size, rd((shiny ? a.shiny : a.pal) + species * 8u), &pal) || pal.size() < 32) return false;
    for (int ty = 0; ty < 8; ty++)
        for (int tx = 0; tx < 8; tx++)
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++) {
                    const uint8_t b = img[(ty * 8 + tx) * 32 + y * 4 + x / 2];
                    const int c = (x & 1) ? b >> 4 : b & 15;
                    const uint16_t col = Mon3::rd16(pal.data() + c * 2);
                    uint8_t* px = rgba + ((ty * 8 + y) * 64 + tx * 8 + x) * 4;
                    px[0] = (uint8_t)((col & 31) * 255 / 31);
                    px[1] = (uint8_t)(((col >> 5) & 31) * 255 / 31);
                    px[2] = (uint8_t)(((col >> 10) & 31) * 255 / 31);
                    px[3] = c == 0 ? 0 : 255;
                }
    return true;
}

/* Icône chromatique : les jeux n'en ont pas (3 palettes communes à toutes les
 * espèces). On associe les couleurs de l'icône à celles du sprite de face
 * (transport optimal : couleurs proches et surfaces comparables), puis chaque
 * couleur suit le passage de la palette normale à la palette chromatique. */
static bool shiny_icon_colors(int game, const uint8_t* rom, size_t size, uint16_t species, const int used[16],
                              uint8_t colors[16][3]) {
    const PicAddrs& pa = kPics[game - GAME_RUBY];
    auto rd = [&](uint32_t addr) -> uint32_t {
        const size_t off = addr - 0x08000000u;
        return addr >= 0x08000000u && off + 4 <= size ? Mon3::rd32(rom + off) : 0;
    };
    std::vector<uint8_t> img, normal, shiny;
    if (!lz77(rom, size, rd(pa.front + species * 8u), &img) || img.size() < 0x800) return false;
    if (!lz77(rom, size, rd(pa.pal + species * 8u), &normal) || normal.size() < 32) return false;
    if (!lz77(rom, size, rd(pa.shiny + species * 8u), &shiny) || shiny.size() < 32) return false;
    int count[16] = {};
    for (int i = 0; i < 0x800; i++) {
        count[img[i] & 15]++;
        count[img[i] >> 4]++;
    }
    auto lab = [](const uint8_t* p) {
        const uint16_t c = Mon3::rd16(p);
        return to_oklab((uint8_t)((c & 31) * 255 / 31), (uint8_t)(((c >> 5) & 31) * 255 / 31),
                        (uint8_t)(((c >> 10) & 31) * 255 / 31));
    };
    auto chroma = [](const OkLab& c) { return sqrtf(c.a * c.a + c.b * c.b); };
    auto ramp = [](float v, float lo, float hi) { return v <= lo ? 0.0f : v >= hi ? 1.0f : (v - lo) / (hi - lo); };
    OkLab in[16], from[16], to[16];
    float ma[16] = {}, mb[16] = {}, sa = 0.0f, sb = 0.0f; /* part de surface de chaque couleur */
    for (int i = 1; i < 16; i++) {
        in[i] = to_oklab(colors[i][0], colors[i][1], colors[i][2]);
        from[i] = lab(normal.data() + i * 2);
        to[i] = lab(shiny.data() + i * 2);
        sa += ma[i] = (float)used[i];
        sb += mb[i] = count[i] < 4 ? 0.0f : (float)count[i];
    }
    if (sa <= 0.0f || sb <= 0.0f) return false;
    /* Sinkhorn « souple » : les surfaces comptent, sans être imposées */
    const float eps = 0.0025f, lam = 0.012f, power = lam / (lam + eps);
    float kern[16][16] = {}, u[16], v[16];
    for (int i = 1; i < 16; i++) {
        u[i] = v[i] = 1.0f;
        ma[i] /= sa;
        mb[i] /= sb;
        for (int j = 1; j < 16; j++) {
            const float dl = (in[i].l - from[j].l) * 0.55f, da = in[i].a - from[j].a, db = in[i].b - from[j].b;
            kern[i][j] = expf(-(dl * dl + da * da + db * db) / eps) + 1e-12f;
        }
    }
    for (int it = 0; it < 60; it++) {
        for (int i = 1; i < 16; i++) {
            float s = 0.0f;
            for (int j = 1; j < 16; j++) s += kern[i][j] * v[j];
            u[i] = ma[i] > 0.0f ? powf(ma[i] / s, power) : 0.0f;
        }
        for (int j = 1; j < 16; j++) {
            float s = 0.0f;
            for (int i = 1; i < 16; i++) s += kern[i][j] * u[i];
            v[j] = mb[j] > 0.0f && s > 0.0f ? powf(mb[j] / s, power) : 0.0f;
        }
    }
    for (int i = 1; i < 16; i++) {
        if (used[i] == 0) continue;
        const float ci = chroma(in[i]);
        OkLab sum;
        float total = 0.0f;
        for (int j = 1; j < 16; j++) {
            float w = kern[i][j] * v[j];
            w *= w; /* surtout la meilleure association */
            if (w <= 0.0f) continue;
            const OkLab &f = from[j], &t = to[j];
            const float cf = chroma(f);
            /* couleur vive : teinte du chromatique, saturation à l'échelle de l'icône ;
             * gris ou blanc : simple décalage */
            const float k = std::min(1.5f, ci / std::max(cf, 0.02f)), tint = ramp(cf, 0.02f, 0.06f);
            OkLab o;
            o.l = in[i].l + (t.l - f.l);
            o.a = (t.a * k) * tint + (in[i].a + t.a - f.a) * (1.0f - tint);
            o.b = (t.b * k) * tint + (in[i].b + t.b - f.b) * (1.0f - tint);
            /* couleur inchangée dans le sprite : inchangée dans l'icône */
            const float dl = t.l - f.l, da = t.a - f.a, db = t.b - f.b;
            const float change = ramp(sqrtf(dl * dl + da * da + db * db), 0.01f, 0.07f);
            sum.l += w * (in[i].l + (o.l - in[i].l) * change);
            sum.a += w * (in[i].a + (o.a - in[i].a) * change);
            sum.b += w * (in[i].b + (o.b - in[i].b) * change);
            total += w;
        }
        if (total <= 0.0f) continue;
        from_oklab({sum.l / total, sum.a / total, sum.b / total}, colors[i]);
    }
    return true;
}

std::string gen3_ability_name(int game, const uint8_t* rom, size_t size, uint16_t species, int ability_bit) {
    const Gen3Rom* r = game >= GAME_RUBY && game < GAME_COUNT ? gen3_rom(game, rom, size) : nullptr;
    if (!r) return "";
    const uint8_t* b = species3_base(rom, *r, species);
    if (!b) return "";
    int ab = b[22 + (ability_bit & 1)];
    if (ab == 0) ab = b[22];
    const size_t off = kPics[game - GAME_RUBY].abilities - 0x08000000u + (size_t)ab * 13;
    if (ab == 0 || off + 13 > size) return "";
    return decode3(rom + off, 13);
}

/* --- Sauvegardes -------------------------------------------------------- */

bool read_sav3(const std::string& path, Sav3* out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> d(SAV3_SIZE, 0xFF);
    const size_t n = fread(d.data(), 1, d.size(), f);
    fclose(f);
    if (n < 0x1C000) return false;
    int best = -1;
    uint32_t best_index = 0;
    for (int slot = 0; slot < 2; slot++) {
        const uint8_t* f0 = d.data() + (size_t)slot * 0xE000 + 0xFF4;
        if (Mon3::rd32(f0 + 4) != 0x08012025u) continue;
        const uint32_t idx = Mon3::rd32(f0 + 8);
        if (best < 0 || idx > best_index) {
            best = slot;
            best_index = idx;
        }
    }
    if (best < 0) return false;
    out->sb1.assign(3968 * 4, 0);
    out->sb2.assign(3884, 0);
    out->pc.assign(3968 * 9, 0);
    int found = 0;
    for (int sec = 0; sec < 14; sec++) {
        const uint8_t* s = d.data() + (size_t)best * 0xE000 + (size_t)sec * 0x1000;
        if (Mon3::rd32(s + 0xFF8) != 0x08012025u) continue;
        const int id = Mon3::rd16(s + 0xFF4);
        if (id == 0) memcpy(out->sb2.data(), s, 3884);
        else if (id <= 4) memcpy(out->sb1.data() + (id - 1) * 3968, s, 3968);
        else if (id <= 13) memcpy(out->pc.data() + (id - 5) * 3968, s, id == 13 ? 2000 : 3968);
        else continue;
        found++;
    }
    return found == 14;
}

bool sav3_contains_mon(int game, const Sav3& sav, const uint8_t* raw) {
    const uint32_t pid = Mon3::rd32(raw), otid = Mon3::rd32(raw + 4);
    auto same = [&](const uint8_t* p) { return Mon3::rd32(p) == pid && Mon3::rd32(p + 4) == otid && (pid | otid) != 0; };
    const size_t team = game_frlg(game) ? 0x34 : 0x234;
    const uint32_t count = Mon3::rd32(sav.sb1.data() + team);
    for (uint32_t i = 0; i < count && i < 6; i++)
        if (same(sav.sb1.data() + team + 4 + i * PARTYMON3_LENGTH)) return true;
    for (int i = 0; i < 14 * 30; i++)
        if (same(sav.pc.data() + 4 + (size_t)i * BOXMON3_LENGTH)) return true;
    return false;
}

}  // namespace solo
