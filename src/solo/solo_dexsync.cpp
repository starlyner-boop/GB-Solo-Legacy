/*
 * GB Solo Legacy — synchronisation des Pokédex (voir solo_dexsync.h).
 *
 * Drapeaux du Pokédex : 1 bit par numéro national, bit (n-1)%8 de l'octet
 * (n-1)/8, dans les trois générations.
 *   Gen 1 : wPokedexOwned / wPokedexSeen (19 octets) dans les données
 *           principales ; somme de contrôle 8 bits (SRAM_CHECKSUM).
 *   Gen 2 : wPokedexCaught / wPokedexSeen (32 octets) dans sPokemonData ;
 *           somme 16 bits de sGameData..sGameDataEnd. La copie de secours
 *           est réécrite par le jeu au chargement suivant.
 *   Gen 3 : SaveBlock2 +0x28 (capturés) et +0x5C (vus), 52 octets ; les vus
 *           sont recopiés deux fois dans SaveBlock1 (contrôle anti-triche
 *           du jeu). On modifie l'emplacement de sauvegarde le plus récent,
 *           section par section, avec leur somme de contrôle.
 */
#include "solo_dexsync.h"

#include "solo_gen1.h"
#include "solo_gen3.h"
#include "solo_store.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace solo {
namespace {

constexpr int DEX_MAX = 386;
constexpr int FLAG_BYTES = 52; /* 386 bits arrondis */

struct Flags {
    uint8_t owned[FLAG_BYTES] = {};
    uint8_t seen[FLAG_BYTES] = {};
};

bool get(const uint8_t* f, int n) { return (f[(n - 1) / 8] >> ((n - 1) % 8)) & 1; }
void set(uint8_t* f, int n) { f[(n - 1) / 8] = (uint8_t)(f[(n - 1) / 8] | (1u << ((n - 1) % 8))); }

int dex_size(int game) { return game_gen(game) == 1 ? 151 : game_gen(game) == 2 ? 251 : 386; }

bool read_file(const fs::path& p, std::vector<uint8_t>* out) {
    FILE* f = fopen(p.string().c_str(), "rb");
    if (!f) return false;
    out->clear();
    uint8_t buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out->insert(out->end(), buf, buf + n);
    fclose(f);
    return true;
}

/* Écriture atomique : fichier temporaire puis remplacement. */
bool write_file(const fs::path& p, const std::vector<uint8_t>& data) {
    const fs::path tmp = p.string() + ".dexsync.tmp";
    FILE* f = fopen(tmp.string().c_str(), "wb");
    if (!f) return false;
    const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    if (fclose(f) != 0 || !ok) {
        std::error_code ec;
        fs::remove(tmp, ec);
        return false;
    }
    std::error_code ec;
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

/* --- Un jeu : emplacement des drapeaux dans le fichier ------------------ */
struct Target {
    int game = -1;
    fs::path path;
    std::vector<uint8_t> data;
    /* Gen 1/2 : décalage des drapeaux dans le fichier */
    size_t owned_off = 0, seen_off = 0;
    /* Gen 3 : sections de l'emplacement le plus récent */
    size_t sb2_off = 0;              /* section 0 */
    size_t sb1_off[4] = {};          /* sections 1..4 */
    size_t seen1 = 0, seen2 = 0;     /* copies des vus dans SaveBlock1 */
    Flags before;
};

uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

/* Somme de contrôle d'une section Gen 3. */
uint16_t sec3_checksum(const uint8_t* data, size_t size) {
    uint32_t sum = 0;
    for (size_t i = 0; i + 4 <= size; i += 4) sum += rd32(data + i);
    return (uint16_t)((sum >> 16) + (sum & 0xFFFF));
}

/* Octet de SaveBlock1 → position dans le fichier. */
size_t sb1_file(const Target& t, size_t off) { return t.sb1_off[off / 3968] + off % 3968; }

bool load_gb(Target& t) {
    if (t.data.size() < SRAM_CHECKSUM + 1 || !sram_valid(t.game, t.data.data())) return false;
    if (game_gen(t.game) == 1) {
        const Symbols& y = symbols(t.game);
        t.owned_off = SRAM_MAIN_DATA + (y.wPokedexOwned - y.wMainDataStart);
        t.seen_off = SRAM_MAIN_DATA + (y.wPokedexSeen - y.wMainDataStart);
    } else {
        const Symbols2& y = symbols2(t.game);
        t.owned_off = sram_bank1(y.sPokemonData) + (y.wPokedexCaught - y.wPokemonData);
        t.seen_off = sram_bank1(y.sPokemonData) + (y.wPokedexSeen - y.wPokemonData);
    }
    const int bytes = (dex_size(t.game) + 7) / 8;
    memcpy(t.before.owned, t.data.data() + t.owned_off, bytes);
    memcpy(t.before.seen, t.data.data() + t.seen_off, bytes);
    /* bits au-delà du dernier numéro : ignorés */
    for (int n = dex_size(t.game) + 1; n <= bytes * 8; n++) {
        t.before.owned[(n - 1) / 8] &= (uint8_t)~(1u << ((n - 1) % 8));
        t.before.seen[(n - 1) / 8] &= (uint8_t)~(1u << ((n - 1) % 8));
    }
    return true;
}

bool load_gba(Target& t) {
    if (t.data.size() < 0x1C000) return false;
    int best = -1;
    uint32_t best_index = 0;
    for (int slot = 0; slot < 2; slot++) {
        const uint8_t* f0 = t.data.data() + (size_t)slot * 0xE000 + 0xFF4;
        if (rd32(f0 + 4) != 0x08012025u) continue;
        const uint32_t idx = rd32(f0 + 8);
        if (best < 0 || idx > best_index) {
            best = slot;
            best_index = idx;
        }
    }
    if (best < 0) return false;
    bool have[5] = {};
    for (int sec = 0; sec < 14; sec++) {
        const size_t off = (size_t)best * 0xE000 + (size_t)sec * 0x1000;
        const uint8_t* s = t.data.data() + off;
        if (rd32(s + 0xFF8) != 0x08012025u) continue;
        const int id = rd16(s + 0xFF4);
        const size_t size = id == 0 ? 3884 : 3968;
        if (id > 4) continue;
        if (sec3_checksum(s, size) != rd16(s + 0xFF6)) return false; /* section abîmée : on n'y touche pas */
        if (id == 0) t.sb2_off = off;
        else t.sb1_off[id - 1] = off;
        have[id] = true;
    }
    for (bool h : have)
        if (!h) return false;
    const bool frlg = game_frlg(t.game), em = t.game == GAME_EMERALD;
    t.seen1 = frlg ? 0x5F8 : em ? 0x988 : 0x938;
    t.seen2 = frlg ? 0x3A18 : em ? 0x3B24 : 0x3A8C;
    memcpy(t.before.owned, t.data.data() + t.sb2_off + 0x28, FLAG_BYTES);
    memcpy(t.before.seen, t.data.data() + t.sb2_off + 0x5C, FLAG_BYTES);
    /* 386 bits : les 6 derniers bits du dernier octet ne servent pas */
    t.before.owned[FLAG_BYTES - 1] &= 0x03;
    t.before.seen[FLAG_BYTES - 1] &= 0x03;
    return true;
}

/* Écrit les nouveaux drapeaux et recalcule les sommes de contrôle. */
void store(Target& t, const Flags& f) {
    uint8_t* d = t.data.data();
    if (game_gen(t.game) <= 2) {
        for (int n = 1; n <= dex_size(t.game); n++) {
            if (get(f.owned, n)) set(d + t.owned_off, n);
            if (get(f.seen, n)) set(d + t.seen_off, n);
        }
        if (game_gen(t.game) == 1) {
            d[SRAM_CHECKSUM] = sram_checksum(d);
        } else {
            const Symbols2& s = symbols2(t.game);
            uint16_t sum = 0;
            for (size_t i = sram_bank1(s.sGameData); i < sram_bank1(s.sGameDataEnd); i++) sum = (uint16_t)(sum + d[i]);
            const size_t c = sram_bank1(s.sChecksum);
            d[c] = (uint8_t)sum;
            d[c + 1] = (uint8_t)(sum >> 8);
        }
        return;
    }
    for (int n = 1; n <= DEX_MAX; n++) {
        if (get(f.owned, n)) set(d + t.sb2_off + 0x28, n);
        if (get(f.seen, n)) {
            set(d + t.sb2_off + 0x5C, n);
            /* les copies de 52 octets ne chevauchent pas deux sections */
            set(d + sb1_file(t, t.seen1), n);
            set(d + sb1_file(t, t.seen2), n);
        }
    }
    auto fix = [&](size_t off, size_t size) {
        const uint16_t c = sec3_checksum(d + off, size);
        d[off + 0xFF6] = (uint8_t)c;
        d[off + 0xFF7] = (uint8_t)(c >> 8);
    };
    fix(t.sb2_off, 3884);
    for (size_t off : t.sb1_off) fix(off, 3968);
}

}  // namespace

DexSyncResult dex_sync(bool apply) {
    DexSyncResult res;
    std::vector<Target> targets;
    Flags all;
    for (int g = 0; g < GAME_COUNT; g++) {
        Target t;
        t.game = g;
        t.path = sav_path(g);
        std::error_code ec;
        if (!fs::is_regular_file(t.path, ec) || !read_file(t.path, &t.data)) continue;
        if (!(game_gen(g) == 3 ? load_gba(t) : load_gb(t))) continue;
        for (int n = 1; n <= dex_size(g); n++) {
            if (get(t.before.owned, n)) {
                set(all.owned, n);
                set(all.seen, n);
            }
            if (get(t.before.seen, n)) set(all.seen, n);
        }
        targets.push_back(std::move(t));
    }
    res.saves = (int)targets.size();
    for (int n = 1; n <= DEX_MAX; n++) {
        res.caught += get(all.owned, n);
        res.seen += get(all.seen, n);
    }
    for (Target& t : targets) {
        bool differs = false;
        for (int n = 1; n <= dex_size(t.game) && !differs; n++)
            differs = (get(all.owned, n) && !get(t.before.owned, n)) || (get(all.seen, n) && !get(t.before.seen, n));
        if (!differs) continue;
        res.changed++;
        if (!apply) continue;
        store(t, all);
        if (!write_file(t.path, t.data)) {
            res.error = std::string("Could not write ") + game_id(t.game) + ".sav";
            fprintf(stderr, "[SOLO] Pokédex : écriture impossible de %s\n", t.path.string().c_str());
        } else {
            fprintf(stderr, "[SOLO] Pokédex synchronisé : %s\n", game_id(t.game));
        }
    }
    return res;
}

}  // namespace solo
