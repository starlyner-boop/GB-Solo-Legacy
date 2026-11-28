#include "solo_store.h"
#include "solo_gen3.h"

#include <stdlib.h>

#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace solo {

static std::string g_save_dir = ".";

void set_save_dir(const std::string& dir) { g_save_dir = dir; }
const std::string& save_dir() { return g_save_dir; }

std::string sav_path(int game) {
    return (fs::path(g_save_dir) / (std::string(game_id(game)) + ".sav")).string();
}

static std::string store_path() { return (fs::path(g_save_dir) / "exchange.dat").string(); }

static const char* state_name(RecordState s) {
    switch (s) {
        case REC_PENDING_DEPOSIT: return "pending_deposit";
        case REC_DEPOSITED: return "deposited";
        case REC_TRADED: return "traded";
        case REC_PENDING_CLAIM: return "pending_claim";
        default: return "none";
    }
}

static RecordState state_from(const std::string& s) {
    if (s == "pending_deposit") return REC_PENDING_DEPOSIT;
    if (s == "deposited") return REC_DEPOSITED;
    if (s == "traded") return REC_TRADED;
    if (s == "pending_claim") return REC_PENDING_CLAIM;
    return REC_NONE;
}

static std::string to_hex(const uint8_t* p, size_t n) {
    static const char* digits = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) {
        s += digits[p[i] >> 4];
        s += digits[p[i] & 15];
    }
    return s;
}

static bool from_hex(const std::string& s, uint8_t* p, size_t n) {
    if (s.size() != n * 2) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned v = 0;
        if (sscanf(s.c_str() + i * 2, "%2x", &v) != 1) return false;
        p[i] = (uint8_t)v;
    }
    return true;
}

static void write_mon(std::ostream& o, const std::string& prefix, const Mon& m) {
    o << prefix << "data=" << to_hex(m.data, (size_t)m.length()) << "\n";
    o << prefix << "ot=" << to_hex(m.ot, NAME_LENGTH) << "\n";
    o << prefix << "nick=" << to_hex(m.nick, NAME_LENGTH) << "\n";
}

static void read_mon(std::map<std::string, std::string>& kv, const std::string& prefix, Mon* m) {
    const std::string& hex = kv[prefix + "data"];
    /* la longueur donne la génération */
    m->gen = hex.size() == 200 ? 3 : hex.size() == (size_t)PARTYMON2_LENGTH * 2 ? 2 : 1;
    from_hex(hex, m->data, (size_t)m->length());
    from_hex(kv[prefix + "ot"], m->ot, NAME_LENGTH);
    from_hex(kv[prefix + "nick"], m->nick, NAME_LENGTH);
}

bool store_load(Store* store) {
    *store = Store();
    std::ifstream in(store_path());
    if (!in) return true; /* pas encore d'échange */
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    for (int g = 0; g < GAME_COUNT; g++) {
        const std::string p = std::string(game_id(g)) + ".";
        Record& r = store->rec[g];
        store->trades[g] = atoi(kv["stats." + p + "trades"].c_str());
        r.state = state_from(kv[p + "state"]);
        if (!kv[p + "natdex"].empty()) r.natdex = atoi(kv[p + "natdex"].c_str());
        if (!kv[p + "link"].empty()) r.link = atoi(kv[p + "link"].c_str());
        if (r.state == REC_NONE) continue;
        from_hex(kv[p + "trainer"], r.trainer, NAME_LENGTH);
        read_mon(kv, p + "mon.", &r.mon);
        r.recv_from = game_from_id(kv[p + "recv_from"]);
        from_hex(kv[p + "recv_trainer"], r.recv_trainer, NAME_LENGTH);
        read_mon(kv, p + "recv.", &r.recv);
        if (!r.mon.valid()) r.state = REC_NONE; /* fiche corrompue */
    }
    return true;
}

bool store_save(const Store& store) {
    std::ostringstream o;
    o << "# GB Solo Legacy - echanges en attente. Ne pas modifier.\n";
    for (int g = 0; g < GAME_COUNT; g++) {
        if (store.trades[g]) o << "stats." << game_id(g) << ".trades=" << store.trades[g] << "\n";
    }
    for (int g = 0; g < GAME_COUNT; g++) {
        const Record& r = store.rec[g];
        if (r.state == REC_NONE) continue;
        const std::string p = std::string(game_id(g)) + ".";
        o << p << "state=" << state_name(r.state) << "\n";
        if (game_gen(g) == 3) o << p << "natdex=" << r.natdex << "\n" << p << "link=" << r.link << "\n";
        o << p << "trainer=" << to_hex(r.trainer, NAME_LENGTH) << "\n";
        write_mon(o, p + "mon.", r.mon);
        if (r.recv_from >= 0) {
            o << p << "recv_from=" << game_id(r.recv_from) << "\n";
            o << p << "recv_trainer=" << to_hex(r.recv_trainer, NAME_LENGTH) << "\n";
            write_mon(o, p + "recv.", r.recv);
        }
    }
    std::error_code ec;
    fs::create_directories(g_save_dir, ec);
    const std::string tmp = store_path() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << o.str();
        out.flush();
        if (!out) return false;
    }
    fs::rename(tmp, store_path(), ec);
    if (ec) {
        fprintf(stderr, "[SOLO] Impossible d'écrire %s : %s\n", store_path().c_str(), ec.message().c_str());
        return false;
    }
    return true;
}

bool store_recover(Store* store, int live_game, const uint8_t* live_sram) {
    bool changed = false;
    for (int g = 0; g < GAME_COUNT; g++) {
        Record& r = store->rec[g];
        if (r.state != REC_PENDING_DEPOSIT && r.state != REC_PENDING_CLAIM) continue;
        if (game_gen(g) == 3) {
            Sav3 sav;
            if (!read_sav3(sav_path(g), &sav)) continue; /* impossible de trancher : on attend */
            if (r.state == REC_PENDING_DEPOSIT) {
                if (sav3_contains_mon(g, sav, r.mon.data)) r = Record();
                else r.state = REC_DEPOSITED;
            } else {
                if (sav3_contains_mon(g, sav, r.recv.data)) r = Record();
                else r.state = REC_TRADED;
            }
            changed = true;
            continue;
        }
        std::vector<uint8_t> file;
        const uint8_t* sram = nullptr;
        if (g == live_game && live_sram) {
            sram = live_sram;
        } else if (read_sav(sav_path(g), &file) && sram_valid(g, file.data())) {
            sram = file.data();
        }
        if (!sram) continue; /* impossible de trancher : on attend */
        if (r.state == REC_PENDING_DEPOSIT) {
            /* Encore dans la sauvegarde -> le dépôt n'a jamais été validé. */
            if (sram_contains_mon(g, sram, r.mon)) r = Record();
            else r.state = REC_DEPOSITED;
        } else {
            /* Déjà dans la sauvegarde -> la récupération a bien eu lieu. */
            if (sram_contains_mon(g, sram, r.recv)) r = Record();
            else r.state = REC_TRADED;
        }
        changed = true;
    }
    if (changed) store_save(*store);
    return changed;
}

}  // namespace solo
