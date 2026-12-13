/*
 * GB Solo Legacy — lanceur multi-versions.
 *
 * Accueil : une carte par version (Rouge, Bleu, Jaune) + l'Exchange Room.
 * Toutes les sauvegardes sont regroupées dans un seul dossier "saves/"
 * (à côté de l'exécutable sur PC), avec le fichier des échanges.
 */
#if !defined(__ANDROID__)
#define SDL_MAIN_HANDLED /* Android : main devient SDL_main, appelé par SDLActivity */
#endif
extern "C" {
#ifdef PS_HAS_RED
#include "red.h"
extern const uint8_t red__rom_data[];
extern const size_t red__rom_size;
void red__gb_dispatch(GBContext* ctx, uint16_t addr);
void red__gb_dispatch_call(GBContext* ctx, uint16_t addr);
#endif
#ifdef PS_HAS_BLUE
#include "blue.h"
extern const uint8_t blue__rom_data[];
extern const size_t blue__rom_size;
void blue__gb_dispatch(GBContext* ctx, uint16_t addr);
void blue__gb_dispatch_call(GBContext* ctx, uint16_t addr);
#endif
#ifdef PS_HAS_YELLOW
#include "yellow.h"
extern const uint8_t yellow__rom_data[];
extern const size_t yellow__rom_size;
void yellow__gb_dispatch(GBContext* ctx, uint16_t addr);
void yellow__gb_dispatch_call(GBContext* ctx, uint16_t addr);
#endif
#ifdef PS_HAS_GOLD
#include "gold.h"
extern const uint8_t gold__rom_data[];
extern const size_t gold__rom_size;
void gold__gb_dispatch(GBContext* ctx, uint16_t addr);
void gold__gb_dispatch_call(GBContext* ctx, uint16_t addr);
#endif
#ifdef PS_HAS_SILVER
#include "silver.h"
extern const uint8_t silver__rom_data[];
extern const size_t silver__rom_size;
void silver__gb_dispatch(GBContext* ctx, uint16_t addr);
void silver__gb_dispatch_call(GBContext* ctx, uint16_t addr);
#endif
#ifdef PS_HAS_CRYSTAL
#include "crystal.h"
extern const uint8_t crystal__rom_data[];
extern const size_t crystal__rom_size;
void crystal__gb_dispatch(GBContext* ctx, uint16_t addr);
void crystal__gb_dispatch_call(GBContext* ctx, uint16_t addr);
#endif
}

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>
#if defined(_WIN32)
bool solo_run_and_wait(const std::wstring& exe, const std::wstring& args, const std::wstring& env_name,
                       const std::wstring& env_value);
#endif

#include "exchange_room.h"
#include "legacy_home.h"
#include "solo_dexsync.h"
#include "platform_sdl.h"
#include "imgui.h"
#include "backends/imgui_impl_sdl2.h"
#include "backends/imgui_impl_sdlrenderer2.h"
#include "solo_gen1.h"
#include "solo_npc.h"
#include "solo_store.h"
#include "solo_gen3.h"
#include "settings.h"
#include "ui.h"
#include "gba_player.h"
#include "cloud.h"
#include "confirm.h"
#include "../third_party/stb_image.h"
#include "shader.h"
#include "version.h"

#if defined(__ANDROID__)
/* Point d'entrée appelé par SDLActivity : seul symbole exporté de libmain.so
 * (tout le reste est compilé en -fvisibility=hidden). */
extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char* argv[]);
#endif

namespace fs = std::filesystem;

typedef int (*GameMainFn)(int argc, char* argv[]);

struct SoloGame {
    int game;              /* solo::GAME_* */
    const char* name;      /* nom affiché */
    const char* subtitle;
    ImVec4 accent;
    GameMainFn main_fn;
    const uint8_t* rom;
    const size_t* rom_size;
    void (*dispatch)(GBContext*, uint16_t);
    void (*dispatch_call)(GBContext*, uint16_t);
};

static const ImVec4 kAccent[solo::GB_GAME_COUNT] = {
    ImVec4(0.86f, 0.20f, 0.20f, 1.0f),
    ImVec4(0.22f, 0.42f, 0.88f, 1.0f),
    ImVec4(0.96f, 0.78f, 0.16f, 1.0f),
    ImVec4(0.85f, 0.66f, 0.22f, 1.0f),
    ImVec4(0.70f, 0.74f, 0.80f, 1.0f),
    ImVec4(0.40f, 0.72f, 0.92f, 1.0f),
};
static const ImVec4 kExchangeAccent(0.30f, 0.78f, 0.62f, 1.0f);

static SoloGame g_games[] = {
#ifdef PS_HAS_RED
    {solo::GAME_RED, "Pokémon Red Version", "Game Boy · 1996", kAccent[0], red_main, red__rom_data, &red__rom_size, red__gb_dispatch, red__gb_dispatch_call},
#endif
#ifdef PS_HAS_BLUE
    {solo::GAME_BLUE, "Pokémon Blue Version", "Game Boy · 1996", kAccent[1], blue_main, blue__rom_data, &blue__rom_size, blue__gb_dispatch, blue__gb_dispatch_call},
#endif
#ifdef PS_HAS_YELLOW
    {solo::GAME_YELLOW, "Pokémon Yellow Version", "Game Boy Color · 1998", kAccent[2], yellow_main, yellow__rom_data,
     &yellow__rom_size, yellow__gb_dispatch, yellow__gb_dispatch_call},
#endif
#ifdef PS_HAS_GOLD
    {solo::GAME_GOLD, "Pokémon Gold Version", "Game Boy Color · 2000", kAccent[3], gold_main, gold__rom_data, &gold__rom_size,
     gold__gb_dispatch, gold__gb_dispatch_call},
#endif
#ifdef PS_HAS_SILVER
    {solo::GAME_SILVER, "Pokémon Silver Version", "Game Boy Color · 2000", kAccent[4], silver_main, silver__rom_data,
     &silver__rom_size, silver__gb_dispatch, silver__gb_dispatch_call},
#endif
#ifdef PS_HAS_CRYSTAL
    {solo::GAME_CRYSTAL, "Pokémon Crystal Version", "Game Boy Color · 2001", kAccent[5], crystal_main, crystal__rom_data,
     &crystal__rom_size, crystal__gb_dispatch, crystal__gb_dispatch_call},
#endif
};
static const int g_game_count = (int)(sizeof(g_games) / sizeof(g_games[0]));

static std::string g_save_dir;

/* ------------------------------------------------------------------------ */
/* Routage du code compilé                                                   */
/* ------------------------------------------------------------------------ */
/* Le runtime exécute le jeu via gb_dispatch()/gb_dispatch_call(). Chaque jeu
 * généré avec --prefixed-symbols fournit les siens (red__gb_dispatch...) :
 * on les branche sur le jeu actif, sinon le runtime retomberait sur
 * l'interpréteur (version faible de gb_dispatch). */
static void (*g_active_dispatch)(GBContext*, uint16_t) = NULL;
static void (*g_active_dispatch_call)(GBContext*, uint16_t) = NULL;

extern "C" void gb_dispatch(GBContext* ctx, uint16_t addr) {
    if (g_active_dispatch) {
        g_active_dispatch(ctx, addr);
    } else {
        ctx->pc = addr;
        gb_interpret(ctx, addr);
    }
}

extern "C" void gb_dispatch_call(GBContext* ctx, uint16_t addr) {
    if (g_active_dispatch_call) g_active_dispatch_call(ctx, addr);
    else ctx->pc = addr;
}

/* Dernière image affichée par un jeu Game Boy : sert d'aperçu aux shaders. */
static std::vector<uint32_t> g_last_frame;
static int g_last_w = 0, g_last_h = 0;

extern "C" bool solo_capture_present(SDL_Renderer* renderer, const void* pixels, int pitch, int w, int h,
                                     const SDL_Rect* viewport) {
    if (pixels && w > 0 && h > 0 && w <= 512 && h <= 512) {
        g_last_frame.resize((size_t)w * h);
        for (int y = 0; y < h; y++)
            memcpy(g_last_frame.data() + (size_t)y * w, (const uint8_t*)pixels + (size_t)y * pitch, (size_t)w * 4);
        g_last_w = w;
        g_last_h = h;
    }
    return !solo::shader::selected().empty() && solo_shader_present_argb(renderer, pixels, pitch, w, h, viewport);
}

static void save_last_frame() {
    if (g_last_frame.empty()) return;
    const std::string path = (fs::path(g_save_dir) / "shader_preview.bin").string();
    if (FILE* f = fopen(path.c_str(), "wb")) {
        const uint8_t head[12] = {'G', 'B', 'S', 'P', 'R', 'V', '1', 0, (uint8_t)g_last_w, (uint8_t)(g_last_w >> 8),
                                  (uint8_t)g_last_h, (uint8_t)(g_last_h >> 8)};
        fwrite(head, 1, 12, f);
        fwrite(g_last_frame.data(), 4, g_last_frame.size(), f);
        fclose(f);
    }
    g_last_frame.clear();
}

static void autosave_menu(void);
static void autosave_overlay(uint32_t* px, int stride, int w, int h);

static int run_game(int index, int argc, char** argv) {
    g_active_dispatch = g_games[index].dispatch;
    g_active_dispatch_call = g_games[index].dispatch_call;
    /* shader RetroArch choisi dans les Options (settings_apply) ; l'image est
     * aussi gardée pour l'aperçu des shaders */
    gb_platform_set_present_hook(solo_capture_present);
    /* sauvegarde automatique : option dans le menu du jeu, Poké Ball à l'écran */
    gb_platform_set_frame_overlay_hook(autosave_overlay);
    gb_platform_set_menu_extra_hook(autosave_menu);
    const int rc = g_games[index].main_fn(argc, argv);
    gb_platform_set_present_hook(NULL);
    gb_platform_set_frame_overlay_hook(NULL);
    gb_platform_set_menu_extra_hook(NULL);
    save_last_frame();
    solo::shader::reset();
    g_active_dispatch = NULL;
    g_active_dispatch_call = NULL;
    return rc;
}

static int find_game_index(int solo_game) {
    for (int i = 0; i < g_game_count; i++) {
        if (g_games[i].game == solo_game) return i;
    }
    return -1;
}

/* ------------------------------------------------------------------------ */
/* Sauvegardes                                                               */
/* ------------------------------------------------------------------------ */

static std::string resolve_save_dir(void) {
#if defined(__ANDROID__)
    char* pref = SDL_GetPrefPath("GBSoloLegacy", "saves");
#else
    char* pref = SDL_GetBasePath();
#endif
    fs::path dir = pref ? fs::path(pref) : fs::current_path();
    if (pref) SDL_free(pref);
#if !defined(__ANDROID__)
    dir /= "saves";
#endif
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir.lexically_normal().string();
}

struct CardStatus {
    bool has_save = false;
    std::string save_line;   /* « Sauvegarde : NOM · date » */
    std::string id_line;     /* « ID dresseur : 12345 » */
    std::string badge;      /* notification d'échange */
    bool badge_ready = false;
};

static std::string file_date(const fs::path& path) {
    std::error_code ec;
    auto ftime = fs::last_write_time(path, ec);
    auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ftime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    time_t t = std::chrono::system_clock::to_time_t(sys);
    char buf[64];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", localtime(&t));
    return buf;
}

static CardStatus read_card_status(const SoloGame& g, const solo::Store& store) {
    CardStatus st;
    std::vector<uint8_t> sram;
    const std::string path = solo::sav_path(g.game);
    std::string trainer;
    unsigned id = 0;
    if (solo::read_sav(path, &sram) && solo::sram_trainer(g.game, sram.data(), &trainer, &id)) {
        st.has_save = true;
        st.save_line = "Save: " + trainer + " · " + file_date(path);
        char buf[32];
        snprintf(buf, sizeof(buf), "Trainer ID: %05u", id);
        st.id_line = buf;
    } else {
        st.save_line = "New game";
    }
    const solo::Record& r = store.rec[g.game];
    if (r.state == solo::REC_TRADED) {
        st.badge = "Trade ready: " + solo::decode(r.recv.nick, solo::NAME_LENGTH) + " is waiting!";
        st.badge_ready = true;
    } else if (r.state == solo::REC_DEPOSITED) {
        st.badge = "Waiting for trade: " + solo::decode(r.mon.nick, solo::NAME_LENGTH);
    }
    return st;
}

/* ------------------------------------------------------------------------ */
/* 3e génération (GBA, recompilée par gba-recomp)                            */
/* ------------------------------------------------------------------------ */
/* Chaque jeu GBA est traduit au build dans dist/GBSoloLegacy/gba/cache ; on le
 * lance avec gba/recomp.exe (sa propre fenêtre), puis on revient au lanceur.
 * La ROM est copiée dans saves/<id>.gba : la sauvegarde <id>.sav s'y crée. */
struct GbaGame {
    const char* id;
    const char* name;
    const char* subtitle;
    ImVec4 accent;
};
static const GbaGame kGba[] = {
    {"ruby", "Ruby", "Pokémon · GBA · 2003", ImVec4(0.80f, 0.16f, 0.28f, 1.0f)},
    {"sapphire", "Sapphire", "Pokémon · GBA · 2003", ImVec4(0.18f, 0.38f, 0.82f, 1.0f)},
    {"emerald", "Emerald", "Pokémon · GBA · 2005", ImVec4(0.14f, 0.64f, 0.42f, 1.0f)},
    {"firered", "FireRed", "Pokémon · GBA · 2004", ImVec4(0.92f, 0.42f, 0.14f, 1.0f)},
    {"leafgreen", "LeafGreen", "Pokémon · GBA · 2004", ImVec4(0.40f, 0.72f, 0.24f, 1.0f)},
};
static const int kGbaCount = (int)(sizeof(kGba) / sizeof(kGba[0]));

static fs::path exe_dir() {
    char* base = SDL_GetBasePath();
    fs::path p = base ? fs::path(base) : fs::current_path();
    if (base) SDL_free(base);
    return p;
}
static fs::path gba_rom_path(int k) { return fs::path(g_save_dir) / (std::string(kGba[k].id) + ".gba"); }
#if defined(__ANDROID__)
/* Android : ROM et traduction sont dans l'APK (assets/gba/<id>.gba, libgba_<id>.so) */
static std::string gba_asset(int k) { return std::string("gba/") + kGba[k].id + ".gba"; }
static bool gba_available(int k) {
    SDL_RWops* rw = SDL_RWFromFile(gba_asset(k).c_str(), "rb");
    if (rw) SDL_RWclose(rw);
    return rw != nullptr;
}
#else
static bool gba_available(int k) {
    std::error_code ec;
    return fs::exists(gba_rom_path(k), ec) &&
           (fs::exists(exe_dir() / "gba" / "recomp.exe", ec) || fs::exists(exe_dir() / "gba" / "recomp", ec));
}
#endif

/* Sauvegarde Gen 3 : 2 emplacements de 14 sections de 4 Ko ; la section 0
 * contient le nom (7 car., charset du jeu) et l'ID dresseur (16 bits bas). */
static bool gba_trainer(const std::vector<uint8_t>& sav, std::string* name, unsigned* id) {
    if (sav.size() < 0x1C000) return false;
    long best = -1;
    uint32_t best_index = 0;
    for (int slot = 0; slot < 2; slot++) {
        for (int sec = 0; sec < 14; sec++) {
            const size_t off = (size_t)slot * 0xE000 + (size_t)sec * 0x1000;
            const uint8_t* f = sav.data() + off + 0xFF4;
            const uint32_t sig = f[4] | (f[5] << 8) | (f[6] << 16) | ((uint32_t)f[7] << 24);
            const uint16_t sid = (uint16_t)(f[0] | (f[1] << 8));
            const uint32_t idx = f[8] | (f[9] << 8) | (f[10] << 16) | ((uint32_t)f[11] << 24);
            if (sig == 0x08012025u && sid == 0 && (best < 0 || idx > best_index)) {
                best = (long)off;
                best_index = idx;
            }
        }
    }
    if (best < 0) return false;
    const uint8_t* d = sav.data() + best;
    std::string n;
    for (int i = 0; i < 7 && d[i] != 0xFF; i++) {
        const uint8_t c = d[i];
        if (c >= 0xBB && c <= 0xD4) n += (char)('A' + (c - 0xBB));
        else if (c >= 0xD5 && c <= 0xEE) n += (char)('a' + (c - 0xD5));
        else if (c >= 0xA1 && c <= 0xAA) n += (char)('0' + (c - 0xA1));
        else if (c == 0x00) n += ' ';
        else n += '?';
    }
    if (n.empty()) return false;
    if (name) *name = n;
    if (id) *id = (unsigned)(d[0x0A] | (d[0x0B] << 8));
    return true;
}

static CardStatus read_gba_status(int k, const solo::Store& store) {
    CardStatus st;
    const fs::path sav = fs::path(g_save_dir) / (std::string(kGba[k].id) + ".sav");
    std::vector<uint8_t> data;
    if (std::FILE* f = std::fopen(sav.string().c_str(), "rb")) {
        data.resize(0x20000);
        data.resize(std::fread(data.data(), 1, data.size(), f));
        std::fclose(f);
    }
    std::string trainer;
    unsigned id = 0;
    if (gba_trainer(data, &trainer, &id)) {
        st.has_save = true;
        st.save_line = "Save: " + trainer + " · " + file_date(sav);
        char buf[32];
        snprintf(buf, sizeof(buf), "Trainer ID: %05u", id);
        st.id_line = buf;
    } else {
        st.save_line = "New game";
    }
    const solo::Record& r = store.rec[solo::GAME_RUBY + k];
    if (r.state == solo::REC_TRADED) {
        st.badge = "Trade ready: " + solo::decode3(r.recv.nick, 10) + " is waiting!";
        st.badge_ready = true;
    } else if (r.state == solo::REC_DEPOSITED) {
        st.badge = "Waiting for trade: " + solo::decode3(r.mon.nick, 10);
    }
    return st;
}

/* Fichiers de sauvegarde d'un jeu présents dans saves/ (« red.sav », « crystal.rtc »...). */
static std::vector<fs::path> game_save_files(int game) {
    std::vector<fs::path> out;
    const std::string prefix = std::string(solo::game_id(game)) + ".";
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(g_save_dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string n = e.path().filename().string();
        const std::string ext = e.path().extension().string();
        if (n.rfind(prefix, 0) == 0 && (ext == ".sav" || ext == ".rtc" || ext == ".boxes" || ext.rfind(".state", 0) == 0)) out.push_back(e.path());
    }
    return out;
}

/* Supprime la sauvegarde d'un jeu (ici et en ligne) et sa fiche d'échange. */
static void delete_game_save(int game) {
    const std::string id = solo::game_id(game);
    std::vector<std::string> names = {id + ".sav", id + ".rtc", id + ".boxes"};
    std::error_code ec;
    for (const fs::path& f : game_save_files(game)) {
        fs::remove(f, ec);
        if (ec) fprintf(stderr, "[SOLO] %s : %s\n", f.string().c_str(), ec.message().c_str());
    }
    solo::Store store;
    solo::store_load(&store);
    store.rec[game] = solo::Record(); /* Pokémon déposé / reçu par cette partie */
    store.trades[game] = 0;
    solo::store_save(store);
    solo::cloud::forget(names, false);
    fprintf(stderr, "[SOLO] Sauvegarde supprimée : %s (%s, reste %d fichier(s))\n", id.c_str(), g_save_dir.c_str(),
            (int)game_save_files(game).size());
}

/* ROM GBA en mémoire (pour l'Exchange Room : noms, statistiques, évolutions) */
static const std::vector<uint8_t>& gba_rom_data(int k) {
    static std::vector<uint8_t> roms[5];
    if (roms[k].empty()) {
#if defined(__ANDROID__)
        if (SDL_RWops* rw = SDL_RWFromFile(gba_asset(k).c_str(), "rb")) {
            const Sint64 n = SDL_RWsize(rw);
            roms[k].resize(n > 0 ? (size_t)n : 0);
            if (n > 0) roms[k].resize(SDL_RWread(rw, roms[k].data(), 1, (size_t)n));
            SDL_RWclose(rw);
        }
#endif
        if (roms[k].empty())
        if (std::FILE* f = std::fopen(gba_rom_path(k).string().c_str(), "rb")) {
            roms[k].resize(0x02000000);
            roms[k].resize(std::fread(roms[k].data(), 1, roms[k].size(), f));
            std::fclose(f);
        }
    }
    return roms[k];
}

static solo::Settings g_settings; /* réglages (Options) */

/* Sauvegarde automatique : le choix fait dans le menu d'un jeu est enregistré
 * tout de suite dans settings.ini. */
static void autosave_persist(bool on) {
    g_settings.autosave = on;
    solo::settings_save(g_settings);
}
static void autosave_menu(void) {
    bool on = solo::autosave_enabled();
    if (ImGui::Checkbox("Auto-save on map change", &on)) solo::autosave_set(on);
}
static void autosave_overlay(uint32_t* px, int stride, int w, int h) { solo::autosave_draw_icon(px, stride, w, h); }

#if !defined(__ANDROID__)
/* SHA-256 (nom de la traduction dans le cache de gba-recomp). */
static std::string sha256_hex(const std::vector<uint8_t>& data) {
    static const uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98,
        0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
        0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8,
        0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
        0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
        0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::vector<uint8_t> m(data);
    const uint64_t bits = (uint64_t)data.size() * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; i--) m.push_back((uint8_t)(bits >> (i * 8)));
    auto rotr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = ((uint32_t)m[off + i * 4] << 24) | ((uint32_t)m[off + i * 4 + 1] << 16) | ((uint32_t)m[off + i * 4 + 2] << 8) |
                   m[off + i * 4 + 3];
        for (int i = 16; i < 64; i++) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t t1 = hh + S1 + ((e & f) ^ (~e & g)) + K[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t t2 = S0 + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    char out[65];
    for (int i = 0; i < 8; i++) snprintf(out + i * 8, 9, "%08x", h[i]);
    return out;
}

/* Traduction préparée au build pour ce jeu GBA, ou "". */
static std::string gba_translation_dll(int k) {
    const std::vector<uint8_t>& rom = gba_rom_data(k);
    if (rom.empty()) return std::string();
    const std::string name = sha256_hex(rom) + ".dll";
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(exe_dir() / "gba" / "cache", ec)) {
        const fs::path p = e.path() / name;
        if (e.is_directory(ec) && fs::exists(p, ec)) return p.string();
    }
    return std::string();
}
#endif

static void run_gba_game(int k) {
    /* Android (et PC avec GBSOLO_EMBEDDED_GBA=<traduction.dll>, pour les tests) :
     * lecteur intégré, le cœur GBA tourne dans le processus du lanceur. */
    const char* embedded = getenv("GBSOLO_EMBEDDED_GBA");
#if defined(__ANDROID__)
    embedded = "";
#else
    /* lecteur intégré (shaders, même menu que sur Android) avec la traduction
     * déjà préparée (gba/cache/t*\/<sha256 de la ROM>.dll) ; recomp.exe sinon
     * (traduction absente, ou GBSOLO_GBA_RECOMP=1) */
    static std::string embedded_dll;
    if (!embedded && !getenv("GBSOLO_GBA_RECOMP")) {
        embedded_dll = gba_translation_dll(k);
        if (!embedded_dll.empty() && fs::exists(exe_dir() / "gba" / "gbasolo.dll")) embedded = embedded_dll.c_str();
    }
#endif
    if (embedded) {
        solo::GbaLaunch g;
        g.game_id = kGba[k].id;
        g.title = std::string("Pok\xC3\xA9mon ") + kGba[k].name;
        g.rom = gba_rom_data(k);
        g.sav_path = (fs::path(g_save_dir) / (g.game_id + ".sav")).string();
        g.save_dir = g_save_dir;
#if defined(__ANDROID__)
        g.core_lib = "libgbasolo.so";
        g.native_lib = "libgba_" + g.game_id + ".so";
#else
        g.core_lib = (exe_dir() / "gba" / "gbasolo.dll").string();
        g.native_lib = embedded;
#endif
        std::string error;
        if (!solo::gba_player_run(g, g_settings, &error)) {
            fprintf(stderr, "[SOLO] %s\n", error.c_str());
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "GB Solo Legacy", error.c_str(), nullptr);
        }
        /* shader choisi dans le menu pause : gardé pour les prochains jeux */
        if (solo::shader::selected() != g_settings.shader) {
            g_settings.shader = solo::shader::selected();
            solo::settings_save(g_settings);
        }
        return;
    }
    /* comptoir d'échange (gba-recomp, solo_trade.rs) */
#if defined(_WIN32)
    _putenv_s("GBSOLO_GAME_ID", kGba[k].id);
    _putenv_s("GBSOLO_SAVE_DIR", g_save_dir.c_str());
#else
    setenv("GBSOLO_GAME_ID", kGba[k].id, 1);
    setenv("GBSOLO_SAVE_DIR", g_save_dir.c_str(), 1);
#endif
    const fs::path dir = exe_dir() / "gba";
    const fs::path cache = dir / "cache";
    const fs::path rom = gba_rom_path(k);
    fprintf(stderr, "[SOLO] Lancement de Pokémon %s (GBA)\n", kGba[k].name);
#if defined(_WIN32)
    const std::wstring exe = (dir / "recomp.exe").wstring();
    if (!solo_run_and_wait(exe, L"play \"" + rom.wstring() + L"\"", L"GBA_RECOMP_CACHE", cache.wstring()))
        fprintf(stderr, "[SOLO] Impossible de lancer %ls\n", exe.c_str());
#else
    setenv("GBA_RECOMP_CACHE", cache.string().c_str(), 1);
    const std::string cmd = "\"" + (dir / "recomp").string() + "\" play \"" + rom.string() + "\"";
    if (system(cmd.c_str()) != 0) fprintf(stderr, "[SOLO] %s a échoué\n", cmd.c_str());
#endif
    /* le menu de recomp a pu changer la sauvegarde automatique */
    solo::Settings now;
    solo::settings_load(&now);
    g_settings.autosave = now.autosave;
}

/* ------------------------------------------------------------------------ */
/* Interface                                                                 */
/* ------------------------------------------------------------------------ */

static void apply_style(void) {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.0f;
    s.ChildRounding = 14.0f;
    s.FrameRounding = 10.0f;
    s.WindowPadding = ImVec2(28.0f, 24.0f);
    s.FramePadding = ImVec2(16.0f, 10.0f);
    s.ItemSpacing = ImVec2(14.0f, 14.0f);
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 0.0f;
    ImVec4* c = s.Colors;
    const ImVec4 ink(0.165f, 0.118f, 0.047f, 1.0f), cream(1.0f, 0.98f, 0.925f, 0.85f);
    c[ImGuiCol_Text] = ink;
    c[ImGuiCol_TextDisabled] = ImVec4(ink.x, ink.y, ink.z, 0.62f);
    c[ImGuiCol_WindowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f); /* fond jaune + motif dessinés dessous */
    c[ImGuiCol_ChildBg] = cream;
    c[ImGuiCol_PopupBg] = ImVec4(1.0f, 0.97f, 0.89f, 1.0f);
    c[ImGuiCol_FrameBg] = cream;
    c[ImGuiCol_Button] = cream;
    c[ImGuiCol_ButtonHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.95f);
    c[ImGuiCol_ButtonActive] = ImVec4(1.0f, 0.95f, 0.80f, 1.0f);
    c[ImGuiCol_Separator] = ImVec4(ink.x, ink.y, ink.z, 0.25f);
    c[ImGuiCol_NavHighlight] = ink;
}

ImFont* solo::g_font_big = NULL;

/* Fichiers de l'interface (police, motif) : dossier ui/ à côté de l'exe,
 * ou assets/ui de l'APK. */
static bool read_ui_file(const char* name, std::string* out) {
#if defined(__ANDROID__)
    const std::string path = std::string("ui/") + name;
#else
    char* base = SDL_GetBasePath();
    const std::string path = std::string(base ? base : "") + "ui/" + name;
    if (base) SDL_free(base);
#endif
    SDL_RWops* rw = SDL_RWFromFile(path.c_str(), "rb");
    if (!rw) return false;
    out->clear();
    char buf[16384];
    size_t n;
    while ((n = SDL_RWread(rw, buf, 1, sizeof(buf))) > 0) out->append(buf, n);
    SDL_RWclose(rw);
    return !out->empty();
}

/* --- Fond : jaune #FFD33E et motif qui défile en diagonale, en boucle --- */
namespace backdrop {
constexpr float kMotifW = 58.0f;           /* largeur du motif (px logiques) */
constexpr float kDx = 100.0f, kDy = 70.0f;  /* pas de la grille, rangées décalées */
constexpr float kSpeed = 16.0f;            /* px logiques par seconde */
const ImU32 kTint = IM_COL32(232, 170, 0, 140);

static std::vector<uint8_t> g_src; /* masque RGBA d'origine */
static int g_sw = 0, g_sh = 0;
static bool g_tried = false;
static SDL_Texture* g_tex = NULL;
static float g_tex_scale = 0.0f;
static int g_tw = 0, g_th = 0;

static void destroy() {
    if (g_tex) SDL_DestroyTexture(g_tex);
    g_tex = NULL;
    g_tex_scale = 0.0f;
}

/* texture du motif à la taille exacte à l'écran (rééchantillonnage 4x4) */
static void build(SDL_Renderer* renderer, float scale) {
    destroy();
    g_tex_scale = scale;
    if (!g_tried) {
        g_tried = true;
        std::string png;
        int n = 0;
        if (read_ui_file("motif.png", &png)) {
            unsigned char* px = stbi_load_from_memory((const unsigned char*)png.data(), (int)png.size(), &g_sw, &g_sh, &n, 4);
            if (px) {
                g_src.assign(px, px + (size_t)g_sw * g_sh * 4);
                stbi_image_free(px);
            }
        }
    }
    if (g_src.empty()) return;
    g_tw = (int)(kMotifW * scale + 0.5f);
    g_th = (int)((float)g_tw * g_sh / g_sw + 0.5f);
    if (g_tw < 1 || g_th < 1) return;
    std::vector<uint8_t> dst((size_t)g_tw * g_th * 4);
    const float sx = (float)g_sw / g_tw, sy = (float)g_sh / g_th;
    auto alpha_at = [&](float x, float y) {
        x = x < 0 ? 0 : (x > g_sw - 1 ? g_sw - 1 : x);
        y = y < 0 ? 0 : (y > g_sh - 1 ? g_sh - 1 : y);
        const int x0 = (int)x, y0 = (int)y;
        const int x1 = x0 + 1 < g_sw ? x0 + 1 : x0, y1 = y0 + 1 < g_sh ? y0 + 1 : y0;
        const float fx = x - x0, fy = y - y0;
        auto a = [&](int xx, int yy) { return (float)g_src[((size_t)yy * g_sw + xx) * 4 + 3]; };
        return (a(x0, y0) * (1 - fx) + a(x1, y0) * fx) * (1 - fy) + (a(x0, y1) * (1 - fx) + a(x1, y1) * fx) * fy;
    };
    for (int y = 0; y < g_th; y++)
        for (int x = 0; x < g_tw; x++) {
            float acc = 0.0f;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) acc += alpha_at((x + (i + 0.5f) / 4) * sx - 0.5f, (y + (j + 0.5f) / 4) * sy - 0.5f);
            uint8_t* d = &dst[((size_t)y * g_tw + x) * 4];
            d[0] = d[1] = d[2] = 255;
            d[3] = (uint8_t)(acc / 16.0f + 0.5f);
        }
    g_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, g_tw, g_th);
    if (!g_tex) return;
    SDL_UpdateTexture(g_tex, NULL, dst.data(), g_tw * 4);
    SDL_SetTextureBlendMode(g_tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(g_tex, SDL_ScaleModeLinear);
}

static void draw(SDL_Renderer* renderer, float scale, ImVec2 size, double t) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), size, IM_COL32(255, 211, 62, 255));
    if (fabsf(scale - g_tex_scale) > 0.01f) build(renderer, scale);
    if (!g_tex) return;
    const float w = (float)g_tw / scale, h = (float)g_th / scale;
    /* période : kDx en x, deux rangées en y -> boucle parfaite */
    const float px = kDx, py = 2.0f * kDy;
    const float ox = fmodf((float)fmod(t * kSpeed, (double)px), px);
    const float oy = fmodf((float)fmod(t * kSpeed, (double)py), py);
    const int rows = (int)(size.y / kDy) + 4, cols = (int)(size.x / kDx) + 4;
    for (int r = 0; r < rows; r++) {
        const float y = r * kDy + oy - py;
        const float shift = (r & 1) ? kDx * 0.5f : 0.0f;
        for (int c = 0; c < cols; c++) {
            float x = c * kDx + shift + ox - px;
            /* calé sur les pixels réels : motif net */
            const float sx = roundf(x * scale) / scale, sy = roundf(y * scale) / scale;
            dl->AddImage((ImTextureID)g_tex, ImVec2(sx, sy), ImVec2(sx + w, sy + h), ImVec2(0, 0), ImVec2(1, 1), kTint);
            /* entre deux motifs : un point huit fois plus petit, couleur du motif */
            dl->AddCircleFilled(ImVec2(x + w * 0.5f + kDx * 0.5f, y + h * 0.5f), kMotifW * 0.0625f, kTint, 16);
        }
    }
}
}  // namespace backdrop

/* Polices rastérisées à `scale` x leur taille logique (pixels réels de l'écran),
 * affichées à leur taille logique (ImFont::Scale) : texte net à toute échelle. */
static void load_fonts(ImGuiIO& io, float scale, float* out_title_scale) {
    *out_title_scale = 1.6f;
    solo::g_font_big = NULL;
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x21FF, 0x2640, 0x2642, 0};
    const char* regular[] = {
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/system/fonts/Roboto-Regular.ttf",
    };
    const char* bold[] = {
        "C:\\Windows\\Fonts\\segoeuisb.ttf",
        "/system/fonts/Roboto-Medium.ttf",
        "/system/fonts/GoogleSans-Medium.ttf",
    };
    auto exists = [](const char* p) {
        std::error_code ec;
        return fs::exists(p, ec);
    };
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    /* police du lanceur : Montserrat ExtraBold (SIL OFL), livrée dans ui/ */
    {
        std::string data;
        if (read_ui_file("Montserrat-ExtraBold.ttf", &data)) {
            ImFont* fonts[2] = {NULL, NULL};
            const float px[2] = {solo::kFontPx, solo::kFontBigPx};
            for (int i = 0; i < 2; i++) {
                void* mem = ImGui::MemAlloc(data.size()); /* libéré par l'atlas */
                memcpy(mem, data.data(), data.size());
                fonts[i] = io.Fonts->AddFontFromMemoryTTF(mem, (int)data.size(), px[i] * scale, &cfg, ranges);
                if (fonts[i]) fonts[i]->Scale = 1.0f / scale;
            }
            if (fonts[0] && fonts[1]) {
                solo::g_font_big = fonts[1];
                return;
            }
            io.Fonts->Clear();
        }
    }
    ImFont* body = NULL;
    const char* body_path = NULL;
    for (const char* path : regular) {
        if (exists(path) && (body = io.Fonts->AddFontFromFileTTF(path, solo::kFontPx * scale, &cfg, ranges))) {
            body_path = path;
            break;
        }
    }
    if (!body) {
        io.Fonts->AddFontDefault();
        *out_title_scale = 2.0f;
        return;
    }
    body->Scale = 1.0f / scale;
    const char* big_path = body_path;
    for (const char* path : bold) {
        if (exists(path)) {
            big_path = path;
            break;
        }
    }
    solo::g_font_big = io.Fonts->AddFontFromFileTTF(big_path, solo::kFontBigPx * scale, &cfg, ranges);
    if (solo::g_font_big) solo::g_font_big->Scale = 1.0f / scale;
}

/* Échelle de l'interface : pixels réels par pixel logique. */
static float ui_scale(SDL_Window* window, SDL_Renderer* renderer) {
#if defined(__ANDROID__)
    (void)window;
    int pw = 0, ph = 0;
    SDL_GetRendererOutputSize(renderer, &pw, &ph);
    return ph > 0 ? ph / 820.0f : 1.0f;
#else
    (void)renderer;
    float ddpi = 0.0f;
    const int idx = window ? SDL_GetWindowDisplayIndex(window) : 0;
    if (SDL_GetDisplayDPI(idx < 0 ? 0 : idx, &ddpi, NULL, NULL) != 0 || ddpi <= 0.0f) return 1.0f;
    const float s = ddpi / 96.0f;
    return s < 1.0f ? 1.0f : s;
#endif
}

/* ------------------------------------------------------------------------ */
/* Écran d'accueil minimaliste                                               */
/* ------------------------------------------------------------------------ */


enum IconKind { ICON_CARTRIDGE, ICON_EXCHANGE, ICON_OPTIONS, ICON_HOME, ICON_DEX };

static void draw_icon(ImDrawList* dl, IconKind kind, ImVec2 c, float r, ImVec4 accent, float alpha) {
    const ImU32 col = ImGui::GetColorU32(solo::with_alpha(accent, alpha));
    if (kind == ICON_DEX) {
        /* Pokédex : livre ouvert, deux flèches qui se croisent */
        const float w = r * 0.95f, h = r * 0.75f, t = r * 0.10f;
        dl->AddRect(ImVec2(c.x - w, c.y - h), ImVec2(c.x + w, c.y + h), col, r * 0.15f, 0, t);
        dl->AddLine(ImVec2(c.x, c.y - h), ImVec2(c.x, c.y + h), col, t);
        dl->AddTriangleFilled(ImVec2(c.x - w * 0.15f, c.y - h * 0.35f), ImVec2(c.x - w * 0.55f, c.y - h * 0.6f),
                              ImVec2(c.x - w * 0.55f, c.y - h * 0.1f), col);
        dl->AddTriangleFilled(ImVec2(c.x + w * 0.15f, c.y + h * 0.35f), ImVec2(c.x + w * 0.55f, c.y + h * 0.1f),
                              ImVec2(c.x + w * 0.55f, c.y + h * 0.6f), col);
        return;
    }
    if (kind == ICON_HOME) {
        /* deux boîtes de stockage empilées, avec poignée */
        const float w = r * 0.95f, h = r * 0.52f, t = r * 0.10f;
        for (int i = 0; i < 2; i++) {
            const float y0 = c.y - h * 1.05f + i * h * 1.1f;
            dl->AddRect(ImVec2(c.x - w, y0), ImVec2(c.x + w, y0 + h), col, r * 0.12f, 0, t);
            dl->AddLine(ImVec2(c.x - w * 0.28f, y0 + h * 0.42f), ImVec2(c.x + w * 0.28f, y0 + h * 0.42f), col, t);
        }
        return;
    }
    if (kind == ICON_EXCHANGE) {
        /* deux capsules en diagonale dans un cercle de deux flèches (sens horaire) */
        const ImVec4 bg(0.07f, 0.08f, 0.10f, 1.0f);
        auto mix = [&](float k) {
            return ImGui::GetColorU32(ImVec4(bg.x + (accent.x - bg.x) * k, bg.y + (accent.y - bg.y) * k,
                                             bg.z + (accent.z - bg.z) * k, 1.0f));
        };
        const ImU32 dark = mix(alpha), light = mix(alpha * 0.62f);
        const float PI = 3.14159265f, R = r * 1.0f, th = r * 0.13f;
        auto arrow_arc = [&](float a0, float a1) { /* a0 -> a1 en radians, sens horaire à l'écran */
            dl->PathArcTo(c, R, a0, a1, 32);
            dl->PathStroke(mix(alpha * 0.8f), 0, th);
            const ImVec2 e(c.x + cosf(a1) * R, c.y + sinf(a1) * R);
            const ImVec2 t(-sinf(a1), cosf(a1)), n(cosf(a1), sinf(a1)); /* tangente, normale */
            const float len = r * 0.34f, half = r * 0.24f;
            dl->AddTriangleFilled(ImVec2(e.x + t.x * len, e.y + t.y * len), ImVec2(e.x + n.x * half, e.y + n.y * half),
                                  ImVec2(e.x - n.x * half, e.y - n.y * half), dark);
        };
        arrow_arc(-PI * 0.17f, PI * 0.62f);  /* de droite vers le bas-gauche */
        arrow_arc(PI * 0.83f, PI * 1.62f);   /* de gauche vers le haut-droite */
        const ImVec2 u(0.545f, -0.839f), v(0.839f, 0.545f); /* axe des capsules, perpendiculaire */
        const float off = r * 0.30f, L = r * 0.34f, w = r * 0.20f, g = r * 0.035f;
        auto half_capsule = [&](ImVec2 cc, float sgn, ImU32 col) {
            const ImVec2 a(cc.x + u.x * sgn * g, cc.y + u.y * sgn * g), b(cc.x + u.x * sgn * L, cc.y + u.y * sgn * L);
            const ImVec2 q[4] = {ImVec2(a.x + v.x * w, a.y + v.y * w), ImVec2(b.x + v.x * w, b.y + v.y * w),
                                 ImVec2(b.x - v.x * w, b.y - v.y * w), ImVec2(a.x - v.x * w, a.y - v.y * w)};
            dl->AddConvexPolyFilled(q, 4, col);
            dl->AddCircleFilled(b, w, col, 20);
        };
        const ImVec2 cl(c.x - v.x * off, c.y - v.y * off), cr(c.x + v.x * off, c.y + v.y * off);
        half_capsule(cl, 1.0f, dark);
        half_capsule(cl, -1.0f, light);
        half_capsule(cr, 1.0f, light);
        half_capsule(cr, -1.0f, dark);
        return;
    }
    if (kind == ICON_OPTIONS) {
        /* deux engrenages (grand en bas à gauche, petit en haut à droite), couleur opaque pour que
         * les dents et le disque se recouvrent sans double transparence */
        const ImVec4 bg(0.07f, 0.08f, 0.10f, 1.0f);
        const ImU32 solid = ImGui::GetColorU32(ImVec4(bg.x + (accent.x - bg.x) * alpha, bg.y + (accent.y - bg.y) * alpha,
                                                      bg.z + (accent.z - bg.z) * alpha, 1.0f));
        const ImU32 hole = ImGui::GetColorU32(bg);
        const float m = r * 2.1f / 92.0f * 5.6f, theta = -0.72f, d = m * 17.0f / 2.0f;
        const ImVec2 c1(c.x - 16.5f / 5.6f * m, c.y + 14.3f / 5.6f * m);
        const ImVec2 c2(c1.x + cosf(theta) * d, c1.y + sinf(theta) * d);
        auto gear = [&](ImVec2 gc, int n, float angle) {
            const float rp = m * n / 2, ro = rp + 0.8f * m, rr = rp - 1.0f * m, step = 6.2831853f / n;
            dl->AddCircleFilled(gc, rr + 0.5f, solid, 48);
            for (int i = 0; i < n; i++) {
                const float a = angle + i * step;
                const float an[4] = {a - step * 0.28f, a - step * 0.12f, a + step * 0.12f, a + step * 0.28f};
                const float rad[4] = {rr, ro, ro, rr};
                ImVec2 q[4];
                for (int k = 0; k < 4; k++) q[k] = ImVec2(gc.x + cosf(an[k]) * rad[k], gc.y + sinf(an[k]) * rad[k]);
                dl->AddConvexPolyFilled(q, 4, solid);
            }
            dl->AddCircleFilled(gc, rp * 0.42f, hole, 32);
        };
        gear(c1, 9, theta);
        gear(c2, 8, theta + 3.14159265f + 3.14159265f / 8.0f);
        return;
    }
    /* cartouche */
    const float w = r * 1.35f, h = r * 1.65f;
    const ImVec2 tl(c.x - w * 0.5f, c.y - h * 0.5f), br(c.x + w * 0.5f, c.y + h * 0.5f);
    dl->AddRectFilled(tl, br, IM_COL32(70, 74, 86, (int)(255 * alpha)), 6.0f, ImDrawFlags_RoundCornersBottom);
    dl->AddRectFilled(ImVec2(tl.x + w * 0.14f, tl.y + h * 0.18f), ImVec2(br.x - w * 0.14f, tl.y + h * 0.62f), col, 4.0f);
    for (int k = 0; k < 4; k++) {
        const float y = tl.y + h * (0.70f + 0.06f * k);
        dl->AddLine(ImVec2(tl.x + w * 0.22f, y), ImVec2(br.x - w * 0.22f, y), IM_COL32(45, 48, 58, (int)(255 * alpha)), 2.0f);
    }
}

enum Screen { SCREEN_HOME, SCREEN_EXCHANGE, SCREEN_OPTIONS, SCREEN_LEGACY };

struct LauncherResult {
    enum Kind { QUIT, PLAY, PLAY_GBA, ANIMATE, UNAVAILABLE } kind = QUIT;
    int index = -1;                 /* index dans g_games, ou dans kGba */
    solo::TradeAnimRequest anim;
};

struct Tile {
    enum Kind { GB, GBA, EXCHANGE, OPTIONS, LEGACY, DEXSYNC } kind;
    int index;
    std::string name;     /* court, sous l'icône */
    std::string full;     /* complet, dans le panneau de détail */
    const char* subtitle;
    ImVec4 accent;
};

/* « Pokémon Red Version » -> « Red » */
static std::string short_name(const std::string& full) {
    std::string s = full;
    const std::string pre = "Pok\xC3\xA9mon ", suf = " Version";
    if (s.rfind(pre, 0) == 0) s = s.substr(pre.size());
    if (s.size() > suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0) s.resize(s.size() - suf.size());
    return s;
}

/* Position mémorisée entre deux ouvertures du lanceur. */
/* ------------------------------------------------------------------------ */
/* Statistiques d'une partie (panneau de droite)                             */
/* ------------------------------------------------------------------------ */
struct GameStats {
    bool has_save = false;
    int hours = 0, minutes = 0;
    int badges = 0, badges_total = 8;
    int trades = 0;
    int dex = 0, dex_total = 151;
};

static int count_bits(const uint8_t* p, int nbits) {
    int n = 0;
    for (int i = 0; i < nbits; i++) n += (p[i / 8] >> (i % 8)) & 1;
    return n;
}

static const std::vector<uint8_t>& gba_rom_data(int k);

static GameStats read_game_stats(int game, const solo::Store& store) {
    GameStats s;
    s.trades = store.trades[game];
    const int gen = solo::game_gen(game);
    if (gen == 3) {
        solo::Sav3 sav;
        if (!solo::read_sav3(solo::sav_path(game), &sav)) return s;
        s.has_save = true;
        s.hours = solo::Mon3::rd16(sav.sb2.data() + 0x0E);
        s.minutes = sav.sb2[0x10];
        const bool frlg = solo::game_frlg(game), em = game == solo::GAME_EMERALD;
        const uint8_t* flags = sav.sb1.data() + (frlg ? 0x0EE0 : em ? 0x1270 : 0x1220);
        auto flag = [&](int f) { return (flags[f / 8] >> (f % 8)) & 1; };
        const int badge0 = frlg ? 0x820 : em ? 0x867 : 0x807;
        for (int i = 0; i < 8; i++) s.badges += flag(badge0 + i);
        const bool natdex = flag(frlg ? 0x840 : em ? 0x896 : 0x836);
        const uint8_t* owned = sav.sb2.data() + 0x28;
        if (natdex) {
            s.dex_total = 386;
            s.dex = count_bits(owned, 386);
        } else if (frlg) {
            s.dex_total = 151;
            s.dex = count_bits(owned, 151);
        } else {
            /* Pokédex de Hoenn : 202 espèces, repérées par la table de la ROM */
            s.dex_total = 202;
            const std::vector<uint8_t>& rom = gba_rom_data(game - solo::GAME_RUBY);
            const solo::Gen3Rom* r = solo::gen3_rom(game, rom.data(), rom.size());
            for (int n = 1; n <= 386 && r; n++) {
                if (!((owned[(n - 1) / 8] >> ((n - 1) % 8)) & 1)) continue;
                const uint16_t sp = solo::species3_from_national(rom.data(), *r, (uint16_t)n);
                const uint16_t h = solo::species3_hoenn(rom.data(), *r, sp);
                if (h >= 1 && h <= 202) s.dex++;
            }
        }
        return s;
    }
    std::vector<uint8_t> sram;
    if (!solo::read_sav(solo::sav_path(game), &sram) || !solo::sram_valid(game, sram.data())) return s;
    s.has_save = true;
    if (gen == 1) {
        const solo::Symbols& y = solo::symbols(game);
        auto main = [&](uint16_t w) { return sram.data() + solo::SRAM_MAIN_DATA + (w - y.wMainDataStart); };
        s.hours = *main(y.wPlayTimeHours);
        s.minutes = *main(y.wPlayTimeMinutes);
        s.badges = count_bits(main(y.wObtainedBadges), 8);
        s.dex = count_bits(main(y.wPokedexOwned), 151);
    } else {
        const solo::Symbols2& y = solo::symbols2(game);
        auto player = [&](uint16_t w) { return sram.data() + solo::sram_bank1(y.sPlayerData) + (w - y.wPlayerData); };
        auto pokemon = [&](uint16_t w) { return sram.data() + solo::sram_bank1(y.sPokemonData) + (w - y.wPokemonData); };
        s.hours = (player(y.wGameTimeHours)[0] << 8) | player(y.wGameTimeHours)[1];
        s.minutes = *player(y.wGameTimeMinutes);
        s.badges = count_bits(player(y.wJohtoBadges), 8) + count_bits(player(y.wKantoBadges), 8);
        s.badges_total = 16;
        s.dex = count_bits(pokemon(y.wPokedexCaught), 251);
        s.dex_total = 251;
    }
    return s;
}

static int g_focus_row = 0, g_focus_col = 0;
/* jeu ouvert dans le panneau de droite (avant de le lancer) */
static bool g_panel_open = false;
static GameStats g_panel_stats;
static bool g_panel_deletable = false; /* des fichiers de sauvegarde existent */
static bool g_force_ask_delete = false;  /* captures automatisées */

static LauncherResult run_launcher(Screen initial_screen, const std::string& exchange_message) {
    LauncherResult out;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "[SOLO] SDL_Init: %s\n", SDL_GetError());
        out.kind = LauncherResult::UNAVAILABLE;
        return out;
    }
    /* fenêtre à la taille logique 1180 x 900, en pixels réels (écran à 125 %...) */
    int win_w = 1180, win_h = 900;
    {
        const float s0 = ui_scale(NULL, NULL);
        win_w = (int)(win_w * s0);
        win_h = (int)(win_h * s0);
        SDL_Rect ub;
        if (SDL_GetDisplayUsableBounds(0, &ub) == 0) {
            if (win_w > ub.w * 9 / 10) win_w = ub.w * 9 / 10;
            if (win_h > ub.h * 9 / 10) win_h = ub.h * 9 / 10;
        }
    }
    SDL_Window* window = SDL_CreateWindow("GB Solo Legacy", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h,
                                          SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        SDL_Quit();
        out.kind = LauncherResult::UNAVAILABLE;
        return out;
    }
#if !defined(__ANDROID__)
    /* OpenGL : l'aperçu des shaders (Options > Shader) passe par les mêmes passes que les jeux */
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "opengl", SDL_HINT_OVERRIDE);
#endif
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#if !defined(__ANDROID__)
    SDL_ResetHint(SDL_HINT_RENDER_DRIVER);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#endif
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        SDL_DestroyWindow(window);
        SDL_Quit();
        out.kind = LauncherResult::UNAVAILABLE;
        return out;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = NULL; /* navigation gérée par nous (clavier + manette) */
    float title_scale = 1.6f;
    float font_scale = ui_scale(window, renderer);
    load_fonts(io, font_scale, &title_scale);
    apply_style();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    SDL_GameController* pad = NULL;
    for (int i = 0; i < SDL_NumJoysticks() && !pad; i++) {
        if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);
    }

    /* --- tuiles --- */
    std::vector<CardStatus> status(g_game_count);
    std::vector<CardStatus> gba_status(kGbaCount);
    int waiting = 0, ready = 0;
    auto refresh_status = [&]() {
        solo::Store store;
        solo::store_load(&store);
        solo::store_recover(&store);
        waiting = ready = 0;
        for (int i = 0; i < g_game_count; i++) {
            status[i] = read_card_status(g_games[i], store);
            if (status[i].badge_ready) ready++;
            else if (!status[i].badge.empty()) waiting++;
        }
        for (int k = 0; k < kGbaCount; k++) {
            gba_status[k] = read_gba_status(k, store);
            if (gba_status[k].badge_ready) ready++;
            else if (!gba_status[k].badge.empty()) waiting++;
        }
    };
    refresh_status();

    std::vector<std::vector<Tile>> rows(4);
    const char* row_names[4] = {"FIRST GENERATION", "SECOND GENERATION", "THIRD GENERATION", ""};
    for (int i = 0; i < g_game_count; i++) {
        const int gen = solo::game_gen(g_games[i].game);
        rows[gen - 1].push_back({Tile::GB, i, short_name(g_games[i].name), g_games[i].name, g_games[i].subtitle,
                                 g_games[i].accent});
    }
    for (int k = 0; k < kGbaCount; k++) {
        if (gba_available(k))
            rows[2].push_back({Tile::GBA, k, kGba[k].name, std::string("Pok\xC3\xA9mon ") + kGba[k].name, kGba[k].subtitle,
                               kGba[k].accent});
    }
    rows[3].push_back({Tile::EXCHANGE, 0, "Exchange Room", "Exchange Room", "Trade Pok\xC3\xA9mon between your saves",
                       kExchangeAccent});
    rows[3].push_back({Tile::LEGACY, 0, "Legacy Home", "Legacy Home",
                       "Move Pok\xC3\xA9mon between your saves and 100 storage boxes", ImVec4(0.85f, 0.55f, 0.10f, 1.0f)});
    rows[3].push_back({Tile::DEXSYNC, 0, "Sync Pok\xC3\xA9" "dex", "Sync Pok\xC3\xA9" "dex",
                       "Share caught / seen Pok\xC3\xA9mon between all your saves", ImVec4(0.20f, 0.55f, 0.75f, 1.0f)});
    rows[3].push_back({Tile::OPTIONS, 0, "Options", "Options", "Controls  \xC2\xB7  Window  \xC2\xB7  Shaders  \xC2\xB7  Cloud saves",
                       ImVec4(0.62f, 0.66f, 0.76f, 1.0f)});
    /* on retire les rangées vides (aucune ROM de cette génération) */
    std::vector<std::vector<Tile>> grid;
    std::vector<const char*> grid_names;
    for (int r = 0; r < 4; r++) {
        if (rows[r].empty()) continue;
        grid.push_back(rows[r]);
        grid_names.push_back(row_names[r]);
    }
    if (g_focus_row >= (int)grid.size()) g_focus_row = 0;
    if (g_focus_col >= (int)grid[g_focus_row].size()) g_focus_col = 0;

    solo::ExchangeRoom room;
    solo::GameInfo infos[solo::GAME_COUNT];
    for (int i = 0; i < g_game_count; i++) {
        solo::GameInfo& gi = infos[g_games[i].game];
        gi.available = true;
        gi.name = g_games[i].name;
        gi.accent = g_games[i].accent;
        gi.rom = g_games[i].rom;
        gi.rom_size = *g_games[i].rom_size;
    }
    for (int k = 0; k < kGbaCount; k++) {
        solo::GameInfo& gi = infos[solo::GAME_RUBY + k];
        gi.accent = kGba[k].accent;
        if (!gba_available(k)) continue;
        const std::vector<uint8_t>& rom = gba_rom_data(k);
        gi.available = !rom.empty();
        gi.name = kGba[k].name;
        gi.rom = rom.data();
        gi.rom_size = rom.size();
    }
    for (int g = 0; g < solo::GB_GAME_COUNT; g++) {
        if (!infos[g].available) infos[g].accent = kAccent[g];
    }
    solo::OptionsScreen options;
    options.set_renderer(renderer);
    solo::LegacyHome legacy;
    Screen screen = initial_screen;
    if (const char* forced = SDL_getenv("PS_LAUNCHER_SCREEN")) { /* captures automatisées */
        if (!strcmp(forced, "options") || !strcmp(forced, "shaders") || !strcmp(forced, "delete-all") || !strcmp(forced, "webdav")) screen = SCREEN_OPTIONS;
        if (!strcmp(forced, "exchange")) screen = SCREEN_EXCHANGE;
        if (!strcmp(forced, "legacy")) {
            screen = SCREEN_LEGACY;
            legacy.open(infos, renderer);
        }
        if (!strcmp(forced, "panel-delete")) g_force_ask_delete = true;
        if ((!strcmp(forced, "panel") || !strcmp(forced, "panel-delete")) && !grid.empty() && grid[0][0].kind == Tile::GB) {
            solo::Store store;
            solo::store_load(&store);
            g_focus_row = 0;
            g_focus_col = grid[0].size() > 1 ? 1 : 0;
            g_panel_stats = read_game_stats(g_games[grid[0][g_focus_col].index].game, store);
            g_panel_deletable = !game_save_files(g_games[grid[0][g_focus_col].index].game).empty();
            g_panel_open = true;
        }
    }
    if (screen == SCREEN_EXCHANGE) room.open(exchange_message);
    if (screen == SCREEN_OPTIONS) {
        options.open();
        if (const char* forced = SDL_getenv("PS_LAUNCHER_SCREEN")) options.debug_open(forced);
    }

    bool running = true;
    Uint32 stick_next = 0;
    int stick_dir = 0;
    while (running) {
        solo::NavInput nav;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            if (ev.type == SDL_QUIT) running = false;
            if (ev.type == SDL_CONTROLLERDEVICEADDED && !pad) pad = SDL_GameControllerOpen(ev.cdevice.which);
            /* capture d'une touche dans Options */
            if (screen == SCREEN_OPTIONS && options.capturing()) {
                if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                    if (ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE) options.cancel_capture();
                    else options.capture_key(g_settings, ev.key.keysym.scancode);
                } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) options.cancel_capture();
                    else options.capture_pad(g_settings, {ev.cbutton.button, -1});
                } else if (ev.type == SDL_CONTROLLERAXISMOTION && ev.caxis.value > 20000 &&
                           (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
                            ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
                    options.capture_pad(g_settings, {-1, ev.caxis.axis});
                }
                continue;
            }
            if (solo::g_text_entry) { /* fenêtre de confirmation : le clavier tape */
                if (ev.type == SDL_TEXTINPUT) {
                    nav.text += ev.text.text;
                    continue;
                }
                if (ev.type == SDL_KEYDOWN) {
                    switch (ev.key.keysym.scancode) {
                        case SDL_SCANCODE_BACKSPACE: nav.erase = true; break;
                        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_AC_BACK: if (!ev.key.repeat) nav.back = true; break;
                        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: if (!ev.key.repeat) nav.accept = true; break;
                        case SDL_SCANCODE_UP: nav.up = true; break;
                        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_TAB: nav.down = true; break;
                        case SDL_SCANCODE_V: /* coller */
                            if (ev.key.keysym.mod & KMOD_CTRL) {
                                if (char* clip = SDL_GetClipboardText()) {
                                    for (char* c = clip; *c; c++)
                                        if ((unsigned char)*c >= 0x20) nav.text += *c;
                                    SDL_free(clip);
                                }
                            }
                            break;
                        default: break;
                    }
                    continue;
                }
            }
            if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.scancode) {
                    case SDL_SCANCODE_UP: case SDL_SCANCODE_W: nav.up = true; break;
                    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: nav.down = true; break;
                    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: nav.left = true; break;
                    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: nav.right = true; break;
                    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
                        if (!ev.key.repeat) nav.accept = true;
                        break;
                    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_AC_BACK:
                        if (!ev.key.repeat) nav.back = true;
                        break;
                    case SDL_SCANCODE_Q: case SDL_SCANCODE_PAGEUP: nav.page_prev = true; break;
                    case SDL_SCANCODE_E: case SDL_SCANCODE_PAGEDOWN: nav.page_next = true; break;
                    case SDL_SCANCODE_C: if (!ev.key.repeat) nav.source_next = true; break;
                    case SDL_SCANCODE_Z: if (!ev.key.repeat) nav.source_prev = true; break;
                    case SDL_SCANCODE_R: if (!ev.key.repeat) nav.whole_box = true; break;
                    default: break;
                }
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: nav.up = true; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: nav.down = true; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: nav.left = true; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: nav.right = true; break;
                    /* comme en jeu (disposition Nintendo) : bouton droit = A = valider, bas = B = retour */
                    case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_START: nav.accept = true; break;
                    case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_BACK: nav.back = true; break;
                    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: nav.page_prev = true; break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: nav.page_next = true; break;
                    case SDL_CONTROLLER_BUTTON_Y: nav.swap_source = true; break;
                    case SDL_CONTROLLER_BUTTON_X: nav.whole_box = true; break;
                    default: break;
                }
            }
        }
        /* gâchettes L2 / R2 (axes) : un appui = un front montant */
        if (pad && !(screen == SCREEN_OPTIONS && options.capturing())) {
            static bool lt_was = false, rt_was = false;
            const bool lt = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
            const bool rt = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
            if (lt && !lt_was) nav.source_prev = true;
            if (rt && !rt_was) nav.source_next = true;
            lt_was = lt;
            rt_was = rt;
        }
        /* stick gauche, avec répétition */
        if (pad && !(screen == SCREEN_OPTIONS && options.capturing())) {
            const int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
            const int y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
            int dir = 0;
            if (x < -22000) dir = 1; else if (x > 22000) dir = 2; else if (y < -22000) dir = 3; else if (y > 22000) dir = 4;
            const Uint32 now = SDL_GetTicks();
            if (dir != stick_dir) stick_next = now;
            stick_dir = dir;
            if (dir && now >= stick_next) {
                stick_next = now + (stick_next == now ? 320 : 120);
                if (dir == 1) nav.left = true; if (dir == 2) nav.right = true;
                if (dir == 3) nav.up = true; if (dir == 4) nav.down = true;
            }
        }

        /* L'interface est conçue en pixels logiques (écran de PC à 100 %). On la
         * dessine sur une surface logique agrandie par SDL à la résolution réelle
         * (téléphone : 820 px logiques de haut ; PC : échelle d'affichage de
         * Windows). Formes et texte sont tracés en pixels réels : rendu net.
         * SDL convertit aussi souris et touchers dans ces coordonnées. */
        const float scale = ui_scale(window, renderer);
        {
            int pw = 0, ph = 0;
            SDL_GetRendererOutputSize(renderer, &pw, &ph);
            if (pw > 0 && ph > 0)
                SDL_RenderSetLogicalSize(renderer, (int)(pw / scale + 0.5f), (int)(ph / scale + 0.5f));
        }
        if (fabsf(scale - font_scale) > 0.01f) { /* autre écran, rotation... */
            font_scale = scale;
            ImGui_ImplSDLRenderer2_DestroyFontsTexture();
            io.Fonts->Clear();
            load_fonts(io, font_scale, &title_scale);
        }
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        {
            int lw = 0, lh = 0;
            SDL_RenderGetLogicalSize(renderer, &lw, &lh);
            if (lw > 0) {
                io.DisplaySize = ImVec2((float)lw, (float)lh);
                io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
            }
#if !defined(__ANDROID__)
            /* le backend lit aussi la position globale de la souris (pixels réels) */
            if (SDL_GetMouseFocus() == window) {
                int mx = 0, my = 0;
                SDL_GetMouseState(&mx, &my);
                float lx = 0.0f, ly = 0.0f;
                SDL_RenderWindowToLogical(renderer, mx, my, &lx, &ly);
                io.AddMousePosEvent(lx, ly);
            }
#endif
        }
        ImGui::NewFrame();
        backdrop::draw(renderer, scale, io.DisplaySize, ImGui::GetTime());
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->Pos);
        ImGui::SetNextWindowSize(vp->Size);
        ImGui::Begin("solo", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoScrollWithMouse);

        if (screen == SCREEN_OPTIONS) {
            if (options.draw(g_settings, nav, title_scale)) {
                screen = SCREEN_HOME;
                if (options.saves_changed()) {
                    refresh_status();
                    g_panel_open = false;
                }
            }
        } else if (screen == SCREEN_LEGACY) {
            if (legacy.draw(infos, title_scale, nav)) {
                screen = SCREEN_HOME;
                if (legacy.saves_changed()) {
                    refresh_status();
                    g_panel_open = false;
                }
            }
        } else if (screen == SCREEN_EXCHANGE) {
            solo::ExchangeRoomAction act = room.draw(infos, title_scale, nav);
            if (act.back) {
                screen = SCREEN_HOME;
                refresh_status();
            } else if (act.start_animation) {
                const int idx = find_game_index(act.anim_game);
                if (idx >= 0) {
                    out.kind = LauncherResult::ANIMATE;
                    out.index = idx;
                    out.anim = act.anim;
                    running = false;
                } else {
                    room.open("Trade saved!");
                }
            }
        } else {
            /* --- navigation dans la grille --- */
            const int nrows = (int)grid.size();
            /* sauvegarde en ligne : un conflit bloque l'accueil jusqu'au choix */
            const solo::cloud::Status cst = solo::cloud::status();
            static int conflict_next = 0, conflict_focus = 0;
            bool conflict_pick = false;
            if (cst.state != solo::cloud::State::Conflict) conflict_next = 0;
            const bool in_conflict = cst.state == solo::cloud::State::Conflict && conflict_next < (int)cst.conflicts.size();
            if (in_conflict) {
                if (nav.left || nav.right) conflict_focus ^= 1;
                if (nav.accept) conflict_pick = true;
                nav = solo::NavInput();
            }
            /* suppression d'une sauvegarde : fenêtre de confirmation par-dessus */
            static solo::TypedConfirm del_confirm;
            static int del_game = -1;
            static int panel_focus = 0; /* 0 = jouer, 1 = supprimer la sauvegarde */
            /* synchro des Pokédex : confirmation écrite, comme la suppression */
            static solo::TypedConfirm dex_confirm;
            static std::string dex_notice;
            if (dex_confirm.active()) {
                const int r = dex_confirm.draw(nav);
                if (r == 1) {
                    const solo::DexSyncResult d = solo::dex_sync(true);
                    dex_notice = !d.error.empty() ? d.error
                                                  : std::to_string(d.changed) + " saves updated (" + std::to_string(d.caught) +
                                                        " caught, " + std::to_string(d.seen) + " seen)";
                    refresh_status();
                }
                nav = solo::NavInput();
            }
            const bool modal = del_confirm.active() || dex_confirm.active();
            if (del_confirm.active()) {
                const int r = del_confirm.draw(nav);
                if (r == 1 && del_game >= 0) {
                    delete_game_save(del_game);
                    refresh_status();
                    solo::Store store;
                    solo::store_load(&store);
                    g_panel_stats = read_game_stats(del_game, store);
                    g_panel_deletable = !game_save_files(del_game).empty();
                    panel_focus = 0;
                }
                nav = solo::NavInput();
            }
            /* panneau ouvert : A lance le jeu (ou supprime), haut/bas choisit, B le referme */
            bool launch = false, ask_delete = false;
            if (!g_panel_open) panel_focus = 0;
            if (g_panel_open) {
                if ((nav.up || nav.down) && g_panel_deletable) panel_focus ^= 1;
                else if (nav.accept) (panel_focus == 0 ? launch : ask_delete) = true;
                else if (nav.back || nav.left || nav.right) g_panel_open = false;
                nav = solo::NavInput();
            }
            if (nav.up || nav.down) {
                const float frac = grid[g_focus_row].size() > 1
                                       ? (float)g_focus_col / (float)(grid[g_focus_row].size() - 1) : 0.0f;
                g_focus_row = (g_focus_row + (nav.down ? 1 : nrows - 1)) % nrows;
                const int n = (int)grid[g_focus_row].size();
                g_focus_col = (int)(frac * (n - 1) + 0.5f);
            }
            if (nav.left) g_focus_col = (g_focus_col + (int)grid[g_focus_row].size() - 1) % (int)grid[g_focus_row].size();
            if (nav.right) g_focus_col = (g_focus_col + 1) % (int)grid[g_focus_row].size();
            if (nav.back) running = false;

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
            const float margin = 56.0f;
            const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
            const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);

            /* titre */
            dl->AddText(solo::font_for(ImGui::GetFontSize() * 1.5f), ImGui::GetFontSize() * 1.5f, ImVec2(wp.x + margin, wp.y + 30.0f), text,
                        "GB SOLO LEGACY");
            /* version installée, en bas à droite */
            {
                const char* ver = "v" GBSOLO_VERSION;
                const ImVec2 vs = ImGui::CalcTextSize(ver);
                dl->AddText(ImVec2(wp.x + ws.x - margin - vs.x, wp.y + ws.y - 40.0f - vs.y), dim, ver);
            }

            /* grille */
            const float tile = 116.0f, gap = 20.0f, label_h = 28.0f, row_gap = 14.0f;
            float y = wp.y + 92.0f;
            const float k = solo::breath(ImGui::GetTime());
            bool activate = nav.accept;
            for (int r = 0; r < nrows; r++) {
                if (grid_names[r][0]) {
                    dl->AddText(ImVec2(wp.x + margin, y), dim, grid_names[r]);
                    y += label_h;
                } else {
                    y += 10.0f;
                }
                const float th = grid_names[r][0] ? tile : 84.0f; /* rangée Exchange / Options plus basse */
                for (int c = 0; c < (int)grid[r].size(); c++) {
                    const Tile& t = grid[r][c];
                    const bool wide = t.kind == Tile::EXCHANGE || t.kind == Tile::OPTIONS || t.kind == Tile::LEGACY ||
                                      t.kind == Tile::DEXSYNC;
                    const float w = wide ? tile * 2 + gap : tile;
                    const float x = wp.x + margin + (wide ? c * (w + gap) : c * (tile + gap));
                    const ImVec2 mn(x, y), mx(x + w, y + th);
                    const bool focus = r == g_focus_row && c == g_focus_col;
                    /* souris : survol = focus, clic = valider */
                    if (!modal && !g_panel_open && ImGui::IsMouseHoveringRect(mn, mx) && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
                        g_focus_row = r;
                        g_focus_col = c;
                    }
                    if (!modal && ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
                        if (g_panel_open && r == g_focus_row && c == g_focus_col) launch = true;
                        g_panel_open = false;
                        g_focus_row = r;
                        g_focus_col = c;
                        if (!launch) activate = true;
                    }
                    dl->AddRectFilled(mn, mx, solo::card(focus ? 14 : 5), 16.0f);
                    if (focus) solo::draw_neon(dl, mn, mx, t.accent, 16.0f, k);
                    const IconKind ik = t.kind == Tile::EXCHANGE ? ICON_EXCHANGE : t.kind == Tile::OPTIONS ? ICON_OPTIONS
                                      : t.kind == Tile::LEGACY ? ICON_HOME
                                      : t.kind == Tile::DEXSYNC ? ICON_DEX
                                                                                                          : ICON_CARTRIDGE;
                    if (th < tile) { /* tuile basse : icône à gauche, texte à droite */
                        draw_icon(dl, ik, ImVec2(x + 56.0f, y + th * 0.5f), th * 0.26f, t.accent, focus ? 1.0f : 0.55f);
                        dl->AddText(ImVec2(x + 100.0f, y + th * 0.5f - ImGui::GetFontSize() * 0.5f), focus ? text : dim,
                                    t.name.c_str());
                    } else {
                        draw_icon(dl, ik, ImVec2(x + w * 0.5f, y + tile * 0.40f), tile * 0.22f, t.accent, focus ? 1.0f : 0.55f);
                        solo::text_centered(dl, x, w, y + tile * 0.74f, focus ? text : dim, t.name.c_str());
                    }
                    /* pastille de notification */
                    const CardStatus* st = t.kind == Tile::GB ? &status[t.index] : t.kind == Tile::GBA ? &gba_status[t.index] : nullptr;
                    if ((st && st->badge_ready) || (t.kind == Tile::EXCHANGE && waiting > 0)) {
                        dl->AddCircleFilled(ImVec2(mx.x - 14.0f, mn.y + 14.0f), 6.0f,
                                            st && st->badge_ready ? solo::kWarn : solo::kGood);
                    }
                }
                y += th + row_gap;
            }

            /* panneau de détail de la tuile sélectionnée */
            const Tile& sel = grid[g_focus_row][g_focus_col];
            const float py = wp.y + ws.y - 118.0f;
            dl->AddLine(ImVec2(wp.x + margin, py - 14.0f), ImVec2(wp.x + ws.x - margin, py - 14.0f), IM_COL32(42, 30, 12, 60));
            dl->AddText(solo::font_for(ImGui::GetFontSize() * 1.25f), ImGui::GetFontSize() * 1.25f, ImVec2(wp.x + margin, py),
                        solo::ink(sel.accent), sel.full.c_str());
            std::string l1 = sel.subtitle, l2;
            const CardStatus* st = sel.kind == Tile::GB ? &status[sel.index] : sel.kind == Tile::GBA ? &gba_status[sel.index] : nullptr;
            if (st) {
                l1 += "     " + st->save_line;
                if (!st->id_line.empty()) l1 += "  \xC2\xB7  " + st->id_line;
                l2 = st->badge;
            } else if (sel.kind == Tile::DEXSYNC) {
                l2 = dex_notice;
            } else if (sel.kind == Tile::EXCHANGE) {
                l2 = waiting ? std::to_string(waiting) + " Pok\xC3\xA9mon waiting for a trade" : "No Pok\xC3\xA9mon waiting";
                if (ready) l2 += "  \xC2\xB7  " + std::to_string(ready) + " ready to collect";
            }
            dl->AddText(ImVec2(wp.x + margin, py + 32.0f), dim, l1.c_str());
            if (!l2.empty()) {
                dl->AddText(ImVec2(wp.x + margin, py + 56.0f),
                            st && st->badge_ready ? solo::kWarn : solo::kGood, l2.c_str());
            }
            {   /* état de la sauvegarde en ligne, sous le titre */
                const char* cl = nullptr;
                ImU32 cc = dim;
                if (cst.state == solo::cloud::State::Syncing) cl = "Cloud: syncing...";
                else if (cst.state == solo::cloud::State::Conflict) cl = "Cloud: waiting for your choice";
                else if ((cst.state == solo::cloud::State::Idle || cst.state == solo::cloud::State::NotConfigured) &&
                         !cst.message.empty()) {
                    cl = cst.message.c_str();
                    cc = cst.last_ok ? solo::kGood : solo::kBad;
                }
                if (cl) dl->AddText(ImVec2(wp.x + margin, wp.y + 66.0f), cc, cl);
            }
            const char* hint = "Arrows / D-pad  move     Enter / A  select     Esc / B  quit";
            const ImVec2 hs = ImGui::CalcTextSize(hint);
            dl->AddText(ImVec2(wp.x + ws.x - margin - hs.x, wp.y + 36.0f), dim, hint);

            /* --- panneau de droite : statistiques de la partie --- */
            if (g_panel_open && (sel.kind == Tile::GB || sel.kind == Tile::GBA)) {
                const float pw = 360.0f;
                const ImVec2 pmn(wp.x + ws.x - margin - pw, wp.y + 92.0f), pmx(wp.x + ws.x - margin, py - 34.0f);
                dl->AddRectFilled(pmn, pmx, solo::card(8), 16.0f);
                dl->AddRect(pmn, pmx, ImGui::GetColorU32(solo::with_alpha(sel.accent, 0.45f)), 16.0f, 0, 1.5f);
                float ly = pmn.y + 24.0f;
                const float lx = pmn.x + 28.0f, rx = pmx.x - 28.0f;
                dl->AddText(solo::font_for(ImGui::GetFontSize() * 1.4f), ImGui::GetFontSize() * 1.4f, ImVec2(lx, ly), solo::ink(sel.accent),
                            sel.name.c_str());
                ly += ImGui::GetFontSize() * 1.4f + 6.0f;
                dl->AddText(ImVec2(lx, ly), dim, sel.subtitle);
                ly += 44.0f;
                const GameStats& gs = g_panel_stats;
                auto row = [&](const char* label, const std::string& value, float frac) {
                    dl->AddText(ImVec2(lx, ly), dim, label);
                    const ImVec2 vs = ImGui::CalcTextSize(value.c_str());
                    dl->AddText(ImVec2(rx - vs.x, ly), text, value.c_str());
                    ly += ImGui::GetFontSize() + 8.0f;
                    if (frac >= 0.0f) { /* barre de progression */
                        dl->AddRectFilled(ImVec2(lx, ly), ImVec2(rx, ly + 5.0f), solo::card(16), 3.0f);
                        if (frac > 0.0f)
                            dl->AddRectFilled(ImVec2(lx, ly), ImVec2(lx + (rx - lx) * (frac > 1.0f ? 1.0f : frac), ly + 5.0f),
                                              solo::ink(sel.accent), 3.0f);
                        ly += 5.0f;
                    }
                    ly += 22.0f;
                };
                if (gs.has_save) {
                    char buf[64];
                    snprintf(buf, sizeof(buf), "%dh %02dm", gs.hours, gs.minutes);
                    row("Play time", buf, -1.0f);
                    snprintf(buf, sizeof(buf), "%d / %d", gs.badges, gs.badges_total);
                    row("Badges", buf, (float)gs.badges / (float)gs.badges_total);
                    row("Trades", std::to_string(gs.trades), -1.0f);
                    snprintf(buf, sizeof(buf), "%d / %d  (%d%%)", gs.dex, gs.dex_total, gs.dex * 100 / gs.dex_total);
                    row("Poké" "dex", buf, (float)gs.dex / (float)gs.dex_total);
                } else {
                    dl->AddText(ImVec2(lx, ly), dim, "No save yet: a new adventure awaits!");
                    ly += 40.0f;
                }
                /* bouton Play */
                const char* label = gs.has_save ? "Continue" : "New game";
                const ImVec2 ts = ImGui::CalcTextSize(label);
                const ImVec2 bmn(lx, pmx.y - 28.0f - ts.y - 22.0f), bmx(rx, pmx.y - 28.0f);
                dl->AddRectFilled(bmn, bmx, solo::card(14), 12.0f);
                if (panel_focus == 0) solo::draw_neon(dl, bmn, bmx, sel.accent, 12.0f, k);
                solo::text_centered(dl, bmn.x, bmx.x - bmn.x, bmn.y + 11.0f, text, label);
                if (!modal && ImGui::IsMouseHoveringRect(bmn, bmx) && ImGui::IsMouseClicked(0)) launch = true;
                /* bouton Supprimer la sauvegarde, au-dessus */
                if (g_panel_deletable) {
                    const ImVec2 dmn(lx, bmn.y - 14.0f - ts.y - 16.0f), dmx(rx, bmn.y - 14.0f);
                    dl->AddRectFilled(dmn, dmx, solo::card(panel_focus == 1 ? 14 : 6), 10.0f);
                    if (panel_focus == 1) solo::draw_neon(dl, dmn, dmx, ImVec4(0.95f, 0.42f, 0.38f, 1.0f), 10.0f, k);
                    solo::text_centered(dl, dmn.x, dmx.x - dmn.x, dmn.y + 8.0f,
                                        panel_focus == 1 ? solo::kBad : dim, "Delete save");
                    if (!modal && ImGui::IsMouseHoveringRect(dmn, dmx) && ImGui::IsMouseClicked(0)) ask_delete = true;
                }
                const char* back = g_panel_deletable ? "A  select     Up/Down  choose     B  back" : "A  play     B  back";
                const ImVec2 bs = ImGui::CalcTextSize(back);
                dl->AddText(ImVec2(rx - bs.x, bmx.y + 6.0f), dim, back);
            }
            if (launch && solo::cloud::busy()) launch = false; /* attendre la fin de la synchro */
            if (g_force_ask_delete) {
                ask_delete = true;
                g_force_ask_delete = false;
            }
            if (ask_delete && g_panel_open && (sel.kind == Tile::GB || sel.kind == Tile::GBA)) {
                launch = false;
                del_game = sel.kind == Tile::GBA ? solo::GAME_RUBY + sel.index : g_games[sel.index].game;
                std::string word = sel.name;
                for (char& ch : word) ch = (char)toupper((unsigned char)ch);
                const bool online = solo::cloud::signed_in();
                del_confirm.open("Delete this save?",
                                 "Your " + sel.full + " save will be erased\n" +
                                     (online ? "on this device AND on your cloud server." : "from this device.") +
                                     "\nThis cannot be undone.",
                                 word);
            }
            if (in_conflict && !modal) { /* fenêtre de choix par-dessus l'accueil */
                const solo::cloud::Conflict& c = cst.conflicts[conflict_next];
                dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(0, 0, 0, 170));
                const float bw = 640.0f, bh = 300.0f;
                const ImVec2 mn(wp.x + (ws.x - bw) * 0.5f, wp.y + (ws.y - bh) * 0.5f), mx(mn.x + bw, mn.y + bh);
                dl->AddRectFilled(mn, mx, IM_COL32(255, 247, 226, 255), 16.0f);
                dl->AddRect(mn, mx, IM_COL32(42, 30, 12, 200), 16.0f, 0, 2.0f);
                std::string title = c.file + " changed on both devices";
                solo::text_centered(dl, mn.x, bw, mn.y + 28.0f, text, title.c_str(), 1.2f);
                solo::text_centered(dl, mn.x, bw, mn.y + 70.0f, dim, "Which save do you want to keep? The other one is replaced.");
                const char* labels[2] = {"This device", "Cloud"};
                const std::string dates[2] = {c.local_date, c.remote_date};
                for (int i = 0; i < 2; i++) {
                    const ImVec2 bmn(mn.x + 40.0f + i * (bw - 80.0f) * 0.5f + (i ? 10.0f : 0.0f), mn.y + 130.0f);
                    const ImVec2 bmx(bmn.x + (bw - 80.0f) * 0.5f - 10.0f, bmn.y + 110.0f);
                    dl->AddRectFilled(bmn, bmx, solo::card(i == conflict_focus ? 22 : 8), 12.0f);
                    if (i == conflict_focus) solo::draw_neon(dl, bmn, bmx, ImVec4(0.43f, 0.59f, 0.90f, 1.0f), 12.0f, k);
                    solo::text_centered(dl, bmn.x, bmx.x - bmn.x, bmn.y + 26.0f, text, labels[i], 1.15f);
                    solo::text_centered(dl, bmn.x, bmx.x - bmn.x, bmn.y + 64.0f, dim, dates[i].c_str());
                    if (ImGui::IsMouseHoveringRect(bmn, bmx) && ImGui::IsMouseClicked(0)) {
                        conflict_focus = i;
                        conflict_pick = true;
                    }
                }
                if (conflict_pick) {
                    solo::cloud::resolve(conflict_next, conflict_focus == 0);
                    conflict_next++;
                    conflict_focus = 0;
                }
                launch = false;
                activate = false;
            }
            if (launch) {
                g_panel_open = false;
                if (sel.kind == Tile::GBA) {
                    out.kind = LauncherResult::PLAY_GBA;
                    out.index = sel.index;
                    running = false;
                } else if (sel.kind == Tile::GB) {
                    out.kind = LauncherResult::PLAY;
                    out.index = sel.index;
                    running = false;
                }
            }

            if (activate && !launch) {
                if (sel.kind == Tile::DEXSYNC) {
                    const solo::DexSyncResult r = solo::dex_sync(false);
                    if (r.saves < 2) {
                        dex_notice = "Needs at least 2 saves";
                    } else if (r.changed == 0) {
                        dex_notice = "Already in sync";
                    } else {
                        dex_notice.clear();
                        dex_confirm.open("Sync all Pok\xC3\xA9" "dex?",
                                         std::string("Every Pok\xC3\xA9mon caught or seen in one of your ") + std::to_string(r.saves) +
                                             " saves will be\nmarked as caught or seen in all the others (each game up to\n"
                                             "its own Pok\xC3\xA9" "dex: 151, 251 or 386). " + std::to_string(r.changed) +
                                             " saves will change.\nThis cannot be undone.",
                                         "SYNC", "Sync");
                    }
                } else if (sel.kind == Tile::LEGACY) {
                    screen = SCREEN_LEGACY;
                    legacy.open(infos, renderer);
                } else if (sel.kind == Tile::EXCHANGE) {
                    screen = SCREEN_EXCHANGE;
                    room.open();
                } else if (sel.kind == Tile::OPTIONS) {
                    screen = SCREEN_OPTIONS;
                    options.open();
                } else {
                    /* un jeu : on ouvre le panneau de statistiques */
                    solo::Store store;
                    solo::store_load(&store);
                    const int game = sel.kind == Tile::GBA ? solo::GAME_RUBY + sel.index : g_games[sel.index].game;
                    g_panel_stats = read_game_stats(game, store);
                    g_panel_deletable = !game_save_files(game).empty();
                    g_panel_open = true;
                }
            }
        }
        ImGui::End();

        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 255, 211, 62, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData());
        if (screen == SCREEN_OPTIONS) { /* aperçu du shader surligné, par-dessus l'image brute */
            std::string preset;
            int rc4[4];
            const void* px = nullptr;
            int pw = 0, ph = 0;
            if (options.shader_preview(&preset, rc4, &px, &pw, &ph) && !preset.empty()) {
                solo::shader::select(preset);
                const SDL_Rect rect = {rc4[0], rc4[1], rc4[2], rc4[3]};
                solo::shader::present(renderer, px, pw * 4, pw, ph, solo::shader::PIX_ARGB8888, &rect);
            }
        }

        /* Test automatisé : PS_LAUNCHER_SCREENSHOT=fichier.bmp capture l'écran puis quitte. */
        static int frame_counter = 0;
        const char* shot = SDL_getenv("PS_LAUNCHER_SCREENSHOT");
        if (shot && ++frame_counter == 30) {
            int w = 0, h = 0;
            SDL_GetRendererOutputSize(renderer, &w, &h);
            SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
            if (surf && SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888, surf->pixels, surf->pitch) == 0) {
                SDL_SaveBMP(surf, shot);
            }
            if (surf) SDL_FreeSurface(surf);
            running = false;
        }
        SDL_RenderPresent(renderer);
    }

    if (pad) SDL_GameControllerClose(pad);
    backdrop::destroy();
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return out;
}

static int find_game_by_id(const char* id) {
    const int g = solo::game_from_id(id);
    return g < 0 ? -1 : find_game_index(g);
}

static void print_games(void) {
    fprintf(stderr, "Versions disponibles :\n");
    for (int i = 0; i < g_game_count; i++) fprintf(stderr, "  %s\t%s\n", solo::game_id(g_games[i].game), g_games[i].name);
}

/* Joue l'animation d'échange classique dans le jeu `index`. */
static bool play_trade_animation(int index, const solo::TradeAnimRequest& req, const char* argv0,
                                 const std::vector<char*>& extra = {}) {
    const std::string anim_dir = (fs::path(g_save_dir) / ".animation").string();
    std::error_code ec;
    fs::create_directories(anim_dir, ec);
    std::vector<char*> args;
    args.push_back((char*)argv0);
    args.push_back((char*)"--save-dir"); /* la vraie sauvegarde n'est jamais touchée */
    args.push_back((char*)anim_dir.c_str());
    for (char* e : extra) args.push_back(e);
    args.push_back(NULL);
    solo::request_trade_animation(req);
    gb_platform_set_launcher_return_enabled(true);
    fprintf(stderr, "[SOLO] Animation d'échange (%s)\n", g_games[index].name);
    run_game(index, (int)args.size() - 1, args.data());
    const bool finished = solo::trade_animation_finished();
    solo::clear_trade_animation();
    return finished;
}

#if defined(__ANDROID__) && defined(SOLO_DEBUG_RED)
/* ------------------------------------------------------------------------ */
/* APK de débogage (SOLO_DEBUG_RED) : Rouge seul, journal dans Download,      */
/* trace en cas de plantage (adresses relatives à libmain.so).               */
/* ------------------------------------------------------------------------ */
#include <csignal>
#include <ctime>
#include <dlfcn.h>
#include <fcntl.h>
#include <ucontext.h>
#include <unistd.h>
namespace debugred {
static int g_log_fd = 2;
static void put(const char* s) { if (write(g_log_fd, s, strlen(s)) < 0) {} }
static void put_hex(uint64_t v) {
    char b[19] = "0x";
    for (int i = 0; i < 16; i++) b[2 + i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 15];
    b[18] = 0;
    put(b);
}
static void put_addr(const char* label, uint64_t a) {
    put(label);
    put_hex(a);
    Dl_info info;
    if (a && dladdr((void*)a, &info) && info.dli_fname) {
        put("  ");
        const char* slash = strrchr(info.dli_fname, '/');
        put(slash ? slash + 1 : info.dli_fname);
        put("+");
        put_hex(a - (uint64_t)info.dli_fbase);
        if (info.dli_sname) { put(" "); put(info.dli_sname); }
    }
    put("\n");
}
static void on_crash(int sig, siginfo_t* si, void* uc_void) {
    put("\n[CRASH] signal ");
    char n[8];
    snprintf(n, sizeof(n), "%d", sig);
    put(n);
    put_addr(" adresse fautive ", (uint64_t)si->si_addr);
#if defined(__aarch64__)
    const ucontext_t* uc = (const ucontext_t*)uc_void;
    put_addr("pc ", uc->uc_mcontext.pc);
    put_addr("lr ", uc->uc_mcontext.regs[30]);
    put_addr("sp ", uc->uc_mcontext.sp);
    /* pile d'appels : chaîne des pointeurs de cadre (x29) */
    uint64_t fp = uc->uc_mcontext.regs[29];
    for (int i = 0; i < 40 && fp && (fp & 7) == 0; i++) {
        const uint64_t* frame = (const uint64_t*)fp;
        const uint64_t next = frame[0], ret = frame[1];
        put_addr("  #", ret);
        if (next <= fp) break;
        fp = next;
    }
#else
    (void)uc_void;
#endif
    put("[CRASH] fin\n");
    signal(sig, SIG_DFL);
    raise(sig);
}
static void install(const std::string& save_dir) {
    char name[64];
    const time_t now = time(nullptr);
    strftime(name, sizeof(name), "GBSolo_log_%Y%m%d_%H%M%S.txt", localtime(&now));
    const std::string paths[] = {std::string("/storage/emulated/0/Download/") + name,
                                 std::string("/sdcard/Download/") + name, save_dir + "/" + name};
    for (const std::string& path : paths) {
        const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) continue;
        dup2(fd, 2);
        dup2(fd, 1);
        g_log_fd = fd;
        setvbuf(stderr, nullptr, _IONBF, 0);
        setvbuf(stdout, nullptr, _IONBF, 0);
        fprintf(stderr, "[DEBUG] GB Solo Legacy %s, journal : %s\n", GBSOLO_VERSION, path.c_str());
        break;
    }
    Dl_info info;
    if (dladdr((void*)&install, &info)) put_addr("[DEBUG] libmain chargée, install = ", (uint64_t)(void*)&install);
    static uint8_t alt_stack[64 * 1024]; /* débordement de pile : le gestionnaire a sa propre pile */
    stack_t ss = {};
    ss.ss_sp = alt_stack;
    ss.ss_size = sizeof(alt_stack);
    sigaltstack(&ss, nullptr);
    struct sigaction sa = {};
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) sigaction(sig, &sa, nullptr);
}
/* Sauvegarde de test (assets/debug/red.sav) copiée si le jeu n'en a pas encore. */
static void seed_save(const std::string& save_dir) {
    const std::string dst = save_dir + "/red.sav";
    std::error_code ec;
    if (fs::exists(dst, ec)) return;
    SDL_RWops* rw = SDL_RWFromFile("debug/red.sav", "rb");
    if (!rw) { fprintf(stderr, "[DEBUG] pas de sauvegarde de test dans l'APK\n"); return; }
    std::vector<uint8_t> data((size_t)SDL_RWsize(rw));
    data.resize(SDL_RWread(rw, data.data(), 1, data.size()));
    SDL_RWclose(rw);
    if (std::FILE* f = std::fopen(dst.c_str(), "wb")) {
        std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
        fprintf(stderr, "[DEBUG] sauvegarde de test installée (%zu octets)\n", data.size());
    }
}
} // namespace debugred
#endif

int main(int argc, char* argv[]) {
#if defined(_WIN32)
    /* Écran à 125 % / 150 % : sans ça Windows étire la fenêtre comme une image (flou). */
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
    int selected = -1;
    bool user_save_dir = false;
    bool open_exchange = false;
    std::vector<char*> fwd;
    fwd.push_back(argv[0]);

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--list-games")) {
            print_games();
            return 0;
        }
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            fprintf(stderr, "Usage : %s [--game red|blue|yellow] [--exchange] [options du runtime...]\n", argv[0]);
            print_games();
            return 0;
        }
        if (!strcmp(argv[i], "--game") && i + 1 < argc) {
            selected = find_game_by_id(argv[++i]);
            if (selected < 0) {
                fprintf(stderr, "Version inconnue : %s\n", argv[i]);
                print_games();
                return 1;
            }
            continue;
        }
        if (!strcmp(argv[i], "--exchange")) {
            open_exchange = true;
            continue;
        }
        if (!strcmp(argv[i], "--save-dir") && i + 1 < argc) {
            user_save_dir = true;
            g_save_dir = argv[i + 1];
        }
        fwd.push_back(argv[i]);
    }

    if (!user_save_dir) g_save_dir = resolve_save_dir();
#if defined(__ANDROID__) && defined(SOLO_DEBUG_RED)
    debugred::install(g_save_dir);
    debugred::seed_save(g_save_dir);
    selected = find_game_by_id("red");
    /* à chaque lancement : en haut du Cyberespace, devant l'entrée du Cœur */
    setenv("GBSOLO_TEST_WARP", "83,0,21;119,0,83", 1);
    setenv("GBSOLO_TRACE_POS", "1", 1);
#endif
    solo::set_save_dir(g_save_dir);
    solo::cloud::init(g_save_dir);
    if (!user_save_dir) {
        fwd.push_back((char*)"--save-dir");
        fwd.push_back((char*)g_save_dir.c_str());
    }
    fwd.push_back(NULL);

    /* Développement : PS_TEST_GBA=<id> lance directement un jeu GBA. */
    if (const char* gba_id = getenv("PS_TEST_GBA")) {
        for (int k = 0; k < kGbaCount; k++)
            if (!strcmp(kGba[k].id, gba_id)) run_gba_game(k);
        return 0;
    }
    /* Développement : PS_TEST_TRADE_ANIM=<jeu> joue l'animation puis quitte
     * (les options du runtime, ex. --dump-frames, sont transmises). */
    if (const char* test_game = getenv("PS_TEST_TRADE_ANIM")) {
        const int idx = find_game_by_id(test_game);
        if (idx < 0) return 1;
        solo::TradeAnimRequest req;
        req.left_species = 0x99;  /* Bulbizarre */
        req.right_species = 0x54; /* Pikachu */
        std::vector<uint8_t> a = solo::encode("RED"), b = solo::encode("BLUE");
        memset(req.left_trainer, 0x50, sizeof(req.left_trainer));
        memset(req.right_trainer, 0x50, sizeof(req.right_trainer));
        memcpy(req.left_trainer, a.data(), a.size());
        memcpy(req.right_trainer, b.data(), b.size());
        memcpy(req.left_ot, req.left_trainer, sizeof(req.left_ot));
        memcpy(req.right_ot, req.right_trainer, sizeof(req.right_ot));
        req.left_otid[0] = 0x30; req.left_otid[1] = 0x39;   /* 12345 */
        req.right_otid[0] = 0xD4; req.right_otid[1] = 0x31; /* 54321 */
        if (getenv("PS_TEST_TRADE_EVO")) { /* Kadabra reçu, qui évolue en Alakazam */
            const bool gen2 = solo::game_gen(g_games[idx].game) == 2;
            req.right_species = gen2 ? 64 : 0x26;
            req.evo[0].from = req.right_species;
            req.evo[0].to = gen2 ? 65 : 0x95;
            std::vector<uint8_t> n = solo::encode("KADABRA");
            memset(req.evo[0].nick, 0x50, sizeof(req.evo[0].nick));
            memcpy(req.evo[0].nick, n.data(), n.size());
        }
        std::vector<char*> extra(fwd.begin() + 1, fwd.end() - 1);
        const bool ok = play_trade_animation(idx, req, argv[0], extra);
        fprintf(stderr, "[SOLO] Animation terminée : %s\n", ok ? "oui" : "non");
        return 0;
    }

    solo::settings_load(&g_settings);
    solo::autosave_set_persist(autosave_persist);
    Screen screen = open_exchange ? SCREEN_EXCHANGE : SCREEN_HOME;
    std::string exchange_message;
    for (;;) {
        if (selected < 0) {
            solo::cloud::start_sync(); /* au démarrage et après chaque partie */
            LauncherResult res = run_launcher(screen, exchange_message);
            screen = SCREEN_HOME;
            exchange_message.clear();
            if (res.kind == LauncherResult::QUIT) {
                solo::cloud::wait();
                return 0;
            }
            if (res.kind == LauncherResult::UNAVAILABLE) {
                fprintf(stderr, "[SOLO] Interface indisponible, utilise --game <id>.\n");
                print_games();
                return 1;
            }
            if (res.kind == LauncherResult::ANIMATE) {
                solo::settings_apply(g_settings, false);
                solo::cloud::set_playing(true);
                play_trade_animation(res.index, res.anim, argv[0]);
                solo::cloud::set_playing(false);
                screen = SCREEN_EXCHANGE;
                exchange_message = "Trade complete! Talk to the trade receptionist in each game to collect your Pokémon.";
                continue;
            }
            if (res.kind == LauncherResult::PLAY_GBA) {
                solo::settings_apply(g_settings, true);
                solo::cloud::set_playing(true);
                run_gba_game(res.index);
                solo::cloud::set_playing(false);
                continue;
            }
            selected = res.index;
        }
        solo::settings_apply(g_settings, false);
        fprintf(stderr, "[SOLO] Lancement de %s (sauvegardes : %s)\n", g_games[selected].name, g_save_dir.c_str());
#if defined(__ANDROID__) && defined(SOLO_DEBUG_RED)
        gb_platform_set_launcher_return_enabled(false); /* pas de lanceur */
#else
        gb_platform_set_launcher_return_enabled(true);
#endif
        solo::cloud::set_playing(true);
        int rc = run_game(selected, (int)fwd.size() - 1, fwd.data());
        solo::cloud::set_playing(false);
        if (rc == GB_PLATFORM_RETURN_TO_LAUNCHER_EXIT_CODE) {
            selected = -1;
            continue;
        }
        solo::cloud::wait();
        return rc;
    }
}
