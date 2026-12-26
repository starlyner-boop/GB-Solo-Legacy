/*
 * GB Solo Legacy — lanceur multi-versions.
 *
 * Quatre onglets : Library (les jeux installés), Exchange (échanges entre les
 * sauvegardes), Boxes (Legacy Home) et Options. L'apparence et les contrôles
 * sont dans look.h. Toutes les sauvegardes sont regroupées dans un seul dossier
 * "saves/" (à côté de l'exécutable sur PC), avec le fichier des échanges.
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
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>
#if defined(_WIN32)
bool solo_run_and_wait(const std::wstring& exe, const std::wstring& args, const std::wstring& env_name,
                       const std::wstring& env_value);
#endif

#include "cloud.h"
#include "dialog.h"
#include "exchange_room.h"
#include "gba_player.h"
#include "imgui.h"
#include "legacy_home.h"
#include "library.h"
#include "look.h"
#include "mon_icons.h"
#include "platform_sdl.h"
#include "settings.h"
#include "shader.h"
#include "solo_gen1.h"
#include "solo_gen3.h"
#include "solo_npc.h"
#include "solo_store.h"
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
    const char* name;      /* pour --list-games ; le lanceur affiche look::art() */
    GameMainFn main_fn;
    const uint8_t* rom;
    const size_t* rom_size;
    void (*dispatch)(GBContext*, uint16_t);
    void (*dispatch_call)(GBContext*, uint16_t);
};

static SoloGame g_games[] = {
#ifdef PS_HAS_RED
    {solo::GAME_RED, "Pokémon Red Version", red_main, red__rom_data, &red__rom_size, red__gb_dispatch, red__gb_dispatch_call},
#endif
#ifdef PS_HAS_BLUE
    {solo::GAME_BLUE, "Pokémon Blue Version", blue_main, blue__rom_data, &blue__rom_size, blue__gb_dispatch, blue__gb_dispatch_call},
#endif
#ifdef PS_HAS_YELLOW
    {solo::GAME_YELLOW, "Pokémon Yellow Version", yellow_main, yellow__rom_data, &yellow__rom_size, yellow__gb_dispatch, yellow__gb_dispatch_call},
#endif
#ifdef PS_HAS_GOLD
    {solo::GAME_GOLD, "Pokémon Gold Version", gold_main, gold__rom_data, &gold__rom_size, gold__gb_dispatch, gold__gb_dispatch_call},
#endif
#ifdef PS_HAS_SILVER
    {solo::GAME_SILVER, "Pokémon Silver Version", silver_main, silver__rom_data, &silver__rom_size, silver__gb_dispatch, silver__gb_dispatch_call},
#endif
#ifdef PS_HAS_CRYSTAL
    {solo::GAME_CRYSTAL, "Pokémon Crystal Version", crystal_main, crystal__rom_data, &crystal__rom_size, crystal__gb_dispatch, crystal__gb_dispatch_call},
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

/* ------------------------------------------------------------------------ */
/* 3e génération (GBA, recompilée par gba-recomp)                            */
/* ------------------------------------------------------------------------ */
/* Chaque jeu GBA est traduit au build dans dist/GBSoloLegacy/gba/cache ; on le
 * lance avec gba/recomp.exe (sa propre fenêtre), puis on revient au lanceur.
 * La ROM est copiée dans saves/<id>.gba : la sauvegarde <id>.sav s'y crée. */
struct GbaGame {
    const char* id;
    const char* name;
};
static const GbaGame kGba[] = {
    {"ruby", "Ruby"}, {"sapphire", "Sapphire"}, {"emerald", "Emerald"}, {"firered", "FireRed"}, {"leafgreen", "LeafGreen"},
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
/* Bibliothèque : état de chaque partie                                      */
/* ------------------------------------------------------------------------ */
static time_t file_time(const fs::path& path) {
    std::error_code ec;
    const fs::file_time_type ft = fs::last_write_time(path, ec);
    if (ec) return 0;
    return std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now()));
}

/* « Last saved today. », « Last saved December 12. » */
static std::string last_saved(time_t t) {
    static const char* const month[12] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
    if (t == 0) return std::string();
    const time_t now = time(NULL);
    struct tm a = *localtime(&t), b = *localtime(&now);
    const int mon = a.tm_mon, day = a.tm_mday, year = a.tm_year, this_year = b.tm_year;
    for (struct tm* d : {&a, &b}) { /* midi : les changements d'heure ne décalent pas le jour */
        d->tm_hour = 12;
        d->tm_min = d->tm_sec = 0;
        d->tm_isdst = -1;
    }
    const long days = lround(difftime(mktime(&b), mktime(&a)) / 86400.0);
    if (days == 0) return "Last saved today.";
    if (days == 1) return "Last saved yesterday.";
    std::string s = std::string("Last saved ") + month[mon % 12] + " " + std::to_string(day);
    if (year != this_year) s += ", " + std::to_string(1900 + year);
    return s + ".";
}

static int count_bits(const uint8_t* p, int nbits) {
    int n = 0;
    for (int i = 0; i < nbits; i++) n += (p[i / 8] >> (i % 8)) & 1;
    return n;
}

/* Temps de jeu, badges et Pokédex. */
static void read_progress(int game, solo::LibraryGame* out) {
    solo::LibraryGame& s = *out;
    const int gen = solo::game_gen(game);
    if (gen == 3) {
        solo::Sav3 sav;
        if (!solo::read_sav3(solo::sav_path(game), &sav)) return;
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
        return;
    }
    std::vector<uint8_t> sram;
    if (!solo::read_sav(solo::sav_path(game), &sram) || !solo::sram_valid(game, sram.data())) return;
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
}

/* Une partie est enregistrée (même illisible). Un fichier .sav vierge, créé en
 * lançant le jeu sans y sauvegarder, ne compte pas. */
static bool has_save_files(int game) {
    for (const fs::path& f : game_save_files(game)) {
        const std::string ext = f.extension().string();
        if (ext == ".rtc") continue;
        if (ext != ".sav") return true;
        std::FILE* in = std::fopen(f.string().c_str(), "rb");
        if (!in) return true;
        std::vector<uint8_t> d(0x20000);
        d.resize(std::fread(d.data(), 1, d.size(), in));
        std::fclose(in);
        for (uint8_t b : d)
            if (b != 0xFF && b != 0x00) return true;
    }
    return false;
}

static solo::LibraryGame read_library_game(int game, const solo::Store& store) {
    solo::LibraryGame g;
    g.game = game;
    g.trades = store.trades[game];
    g.has_files = has_save_files(game);
    const fs::path path = solo::sav_path(game);
    std::vector<uint8_t> sav;
    if (solo::game_gen(game) == 3) {
        if (std::FILE* f = std::fopen(path.string().c_str(), "rb")) {
            sav.resize(0x20000);
            sav.resize(std::fread(sav.data(), 1, sav.size(), f));
            std::fclose(f);
        }
        g.has_save = gba_trainer(sav, &g.trainer, &g.id);
    } else {
        g.has_save = solo::read_sav(path.string(), &sav) && solo::sram_trainer(game, sav.data(), &g.trainer, &g.id);
    }
    if (g.has_save) {
        g.saved = last_saved(file_time(path));
        read_progress(game, &g);
    }
    auto nick = [](const solo::Mon& m) {
        return solo::look::printable(m.gen == 3 ? solo::decode3(m.data + 8, 10) : solo::decode(m.nick, solo::NAME_LENGTH));
    };
    const solo::Record& r = store.rec[game];
    if (r.state == solo::REC_TRADED) g.ready = nick(r.recv);
    else if (r.state == solo::REC_DEPOSITED) g.deposited = nick(r.mon);
    return g;
}

/* ------------------------------------------------------------------------ */
/* Lanceur : onglets et boucle principale                                    */
/* ------------------------------------------------------------------------ */
enum Tab { TAB_LIBRARY, TAB_EXCHANGE, TAB_BOXES, TAB_OPTIONS, TAB_COUNT };
static const char* const kTabName[TAB_COUNT] = {"Library", "Exchange", "Boxes", "Options"};
static const char* const kTabId[TAB_COUNT] = {"bar.library", "bar.exchange", "bar.boxes", "bar.options"};
static const solo::look::Icon kTabIcon[TAB_COUNT] = {solo::look::I_LIBRARY, solo::look::I_EXCHANGE, solo::look::I_BOX,
                                                     solo::look::I_OPTIONS};

struct LauncherResult {
    enum Kind { QUIT, PLAY, PLAY_GBA, ANIMATE, UNAVAILABLE } kind = QUIT;
    int index = -1;                 /* index dans g_games, ou dans kGba */
    solo::TradeAnimRequest anim;
};

static int g_last_game = -1; /* dernier jeu lancé : choisi au retour dans la bibliothèque */

struct BarAction {
    int tab = -1;
    bool cloud = false, dex = false;
};

/* Barre d'onglets ; à droite, état de la sauvegarde en ligne et Sync Pokédex. */
static BarAction draw_bar(int tab, int deposits) {
    using namespace solo::look;
    BarAction out;
    const float y = kBarH() - kTabH, side = compact ? 52.0f : 32.0f, pad = compact ? 14.0f : 18.0f;
    const Type reg = compact ? kFoot : kSec, bold = compact ? kFootB : kSecB;
    zone(0, make_id(kTabId[tab]));
    /* largeurs d'après le texte en gras : rien ne bouge quand on change d'onglet */
    const float badge_w = deposits > 0 ? 28.0f : 0.0f;
    float w[TAB_COUNT], total = 8.0f + 4.0f * (TAB_COUNT - 1);
    for (int i = 0; i < TAB_COUNT; i++) {
        w[i] = 2 * pad + 22.0f + 8.0f + text_w(bold, kTabName[i]) + (i == TAB_EXCHANGE ? badge_w : 0.0f);
        total += w[i];
    }
    const Rect bar = {compact ? side : (W - total) * 0.5f, y, total, kTabH};
    box(bar, T.tab, 26.0f);
    frame(bar, T.tab_line, 26.0f, 0.5f);
    float x = bar.x + 4.0f;
    for (int i = 0; i < TAB_COUNT; i++) {
        const Rect r = {x, y + 4.0f, w[i], kTabH - 8.0f};
        const Hit h = item(make_id(kTabId[i]), r);
        if (i == tab) box(r, T.tab_on, 22.0f);
        else if (h.hover || h.down) box(r, fade(T.ink, h.down ? 0.12f : 0.06f), 22.0f);
        icon(kTabIcon[i], r.x + pad + 11.0f, r.cy(), T.ink);
        text_in(i == tab ? bold : reg, {r.x + pad + 30.0f, r.y, r.w - 2 * pad - 30.0f, r.h}, LEFT, T.ink, kTabName[i]);
        if (i == TAB_EXCHANGE && deposits > 0) badge(r.r() - pad, r.cy(), deposits);
        if (h.ring) ring(r, 22.0f, true);
        if (h.click) out.tab = i;
        x += w[i] + 4.0f;
    }
    const std::string brand = "GB Solo Legacy";
    const Type bt = {DISPLAY, 18, 22};
    if (!compact && side + text_w(bt, brand) + 12.0f < bar.x) text(bt, side, bar.cy() - 11.0f, T.ink, brand);

    /* de droite à gauche ; sans texte quand la place manque */
    const std::string dex = "Sync Pok\xC3\xA9" "dex", state = solo::cloud_label();
    const float room = W - side - bar.r() - 12.0f;
    const float dex_full = button_w(dex, I_SYNC, kSecB, 14.0f), cloud_full = state.empty() ? 0.0f : button_w(state, I_CLOUD, kFoot, 10.0f);
    const bool cloud_text = !compact && dex_full + cloud_full + 6.0f <= room;
    const bool dex_text = !compact && dex_full + (state.empty() ? 0.0f : 50.0f) <= room;
    float right = W - side;
    const float dw = dex_text ? dex_full : 44.0f;
    if (button(make_id("bar.dex"), {right - dw, y + 4.0f, dw, 44.0f}, dex_text ? dex : "", PLAIN, true, I_SYNC, kSecB)) out.dex = true;
    right -= dw + 6.0f;
    if (!state.empty()) {
        const float cw = cloud_text ? cloud_full : 44.0f;
        const solo::cloud::Status st = solo::cloud::status();
        const bool bad = st.state == solo::cloud::State::Idle && !st.last_ok;
        if (button(make_id("bar.cloud"), {right - cw, y + 4.0f, cw, 44.0f}, cloud_text ? state : "", CLEAR, true,
                   bad ? I_CLOUD_ALERT : I_CLOUD, kFoot))
            out.cloud = true;
    }
    return out;
}

/* La 1re synchronisation peut remplacer des sauvegardes : on attend sa fin. */
static void draw_wait(const char* title) {
    using namespace solo::look;
    const Page p = page(false);
    page_title(p.head, title);
    text_in(kSec, {p.body.x, p.body.cy() - 30.0f, p.body.w, 20.0f}, CENTER, T.ink2, "Syncing your saves\xE2\x80\xA6");
}

/* Test automatisé : PS_LAUNCHER_KEYS="right,ok,wait:20,tap:300:200,shot:a.bmp"
 * joue ces actions (une toutes les 12 images) puis ferme le lanceur.
 * up down left right ok back lb rb lt rt x y erase, text:<texte>, wait:<images>,
 * tap:<x>:<y> et mouse:<x>:<y> (en points), drag:<x0>:<y0>:<x1>:<y1>,
 * pad / keyboard (origine des touches suivantes), shot:<fichier.bmp>. */
class Script {
public:
    Script() {
        const char* s = SDL_getenv("PS_LAUNCHER_KEYS");
        if (!s) return;
        on_ = true;
        std::string cur;
        for (; *s; s++) {
            if (*s == ',') {
                steps_.push_back(cur);
                cur.clear();
            } else {
                cur += *s;
            }
        }
        steps_.push_back(cur);
    }
    bool on() const { return on_; }
    /* Avant look::begin ; false quand tout est joué. */
    bool step(SDL_Window* window, SDL_Renderer* renderer, solo::NavInput* nav) {
        shot_.clear();
        if (!on_) return true;
        if (wait_ > 0) {
            wait_--;
            if (drag_ > 0) {
                drag_--;
                const float k = 1.0f - (float)drag_ / 10.0f;
                pointer(window, renderer, drag_ ? SDL_MOUSEMOTION : SDL_MOUSEBUTTONUP, p_[0] + (p_[2] - p_[0]) * k, p_[1] + (p_[3] - p_[1]) * k);
            }
            return true;
        }
        if (next_ >= steps_.size()) return false;
        const std::string s = steps_[next_++];
        const size_t c = s.find(':');
        const std::string cmd = s.substr(0, c), arg = c == std::string::npos ? "" : s.substr(c + 1);
        wait_ = gap_;
        nav->pad = pad_;
        if (cmd == "wait") wait_ = atoi(arg.c_str());
        else if (cmd == "gap") gap_ = atoi(arg.c_str()), wait_ = 0; /* images entre deux touches */
        else if (cmd == "shot") shot_ = arg, wait_ = 1;
        else if (cmd == "text") nav->text = arg;
        else if (cmd == "pad" || cmd == "keyboard") pad_ = cmd == "pad", wait_ = 0;
        else if (cmd == "mouse" && sscanf(arg.c_str(), "%f:%f", &p_[0], &p_[1]) == 2) pointer(window, renderer, SDL_MOUSEMOTION, p_[0], p_[1], false);
        else if (cmd == "tap" && sscanf(arg.c_str(), "%f:%f", &p_[0], &p_[1]) == 2) p_[2] = p_[0], p_[3] = p_[1], drag_ = 4, pointer(window, renderer, SDL_MOUSEBUTTONDOWN, p_[0], p_[1]);
        else if (cmd == "drag" && sscanf(arg.c_str(), "%f:%f:%f:%f", &p_[0], &p_[1], &p_[2], &p_[3]) == 4) drag_ = 10, wait_ = 40, pointer(window, renderer, SDL_MOUSEBUTTONDOWN, p_[0], p_[1]);
        else {
            const struct { const char* name; bool* v; } keys[] = {
                {"up", &nav->up}, {"down", &nav->down}, {"left", &nav->left}, {"right", &nav->right}, {"ok", &nav->accept},
                {"back", &nav->back}, {"lb", &nav->page_prev}, {"rb", &nav->page_next}, {"lt", &nav->source_prev},
                {"rt", &nav->source_next}, {"x", &nav->whole_box}, {"y", &nav->swap_source}, {"erase", &nav->erase}};
            bool found = false;
            for (const auto& k : keys)
                if (cmd == k.name) *k.v = found = true;
            if (!found) fprintf(stderr, "[TEST] action inconnue : %s\n", s.c_str());
        }
        return true;
    }
    /* Capture demandée pour cette image. */
    const std::string& shot() const { return shot_; }

private:
    static void pointer(SDL_Window* window, SDL_Renderer* renderer, Uint32 type, float x, float y, bool touch = true) {
        int pw = 1, ph = 1, ww = 1, wh = 1;
        SDL_GetRendererOutputSize(renderer, &pw, &ph);
        SDL_GetWindowSize(window, &ww, &wh);
        const int px = (int)(x * solo::look::S * (float)ww / (float)pw), py = (int)(y * solo::look::S * (float)wh / (float)ph);
        SDL_Event ev;
        SDL_zero(ev);
        ev.type = type;
        if (type == SDL_MOUSEMOTION) {
            ev.motion.x = px;
            ev.motion.y = py;
            ev.motion.which = touch ? SDL_TOUCH_MOUSEID : 0;
        } else {
            ev.button.x = px;
            ev.button.y = py;
            ev.button.button = SDL_BUTTON_LEFT;
            ev.button.which = touch ? SDL_TOUCH_MOUSEID : 0;
        }
        solo::look::event(ev);
    }
    bool on_ = false, pad_ = false;
    std::vector<std::string> steps_;
    size_t next_ = 0;
    int wait_ = 30, drag_ = 0, gap_ = 12;
    float p_[4] = {};
    std::string shot_;
};

static void save_screenshot(SDL_Renderer* renderer, const char* path) {
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(renderer, &w, &h);
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (surf && SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888, surf->pixels, surf->pitch) == 0) SDL_SaveBMP(surf, path);
    if (surf) SDL_FreeSurface(surf);
}

/* Clavier, manette et pointeur : événements depuis la dernière image. */
class Input {
public:
    Input() {
        for (int i = 0; i < SDL_NumJoysticks() && !pad_; i++)
            if (SDL_IsGameController(i)) pad_ = SDL_GameControllerOpen(i);
    }
    ~Input() {
        if (pad_) SDL_GameControllerClose(pad_);
    }
    /* Stick maintenu : la répétition a besoin d'images. */
    bool held() const { return stick_dir_ != 0; }
    void poll(solo::OptionsScreen& options, solo::NavInput* nav, bool* quit, bool* reset) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            solo::look::event(ev);
            switch (ev.type) {
                case SDL_QUIT: *quit = true; continue;
                case SDL_CONTROLLERDEVICEADDED:
                    if (!pad_) pad_ = SDL_GameControllerOpen(ev.cdevice.which);
                    continue;
                case SDL_CONTROLLERDEVICEREMOVED:
                    if (pad_ && ev.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad_))) {
                        SDL_GameControllerClose(pad_);
                        pad_ = NULL;
                        stick_dir_ = 0;
                    }
                    continue;
                case SDL_RENDER_DEVICE_RESET: *reset = true; continue;
                case SDL_APP_WILLENTERBACKGROUND: solo::settings_save(g_settings); continue; /* Android */
                default: break;
            }
            if (options.capturing()) capture(options, ev);
            else if (solo::g_text_entry && typing(ev, nav)) continue;
            else keys(ev, nav);
        }
        if (pad_ && !options.capturing()) axes(nav);
    }

private:
    /* Nouvelle touche d'une action (Options > Controls). */
    static void capture(solo::OptionsScreen& options, const SDL_Event& ev) {
        if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
            const SDL_Scancode k = ev.key.keysym.scancode;
            if (k == SDL_SCANCODE_ESCAPE || k == SDL_SCANCODE_AC_BACK) options.cancel_capture();
            else options.capture_key(g_settings, k);
        } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
            if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) options.cancel_capture();
            else options.capture_pad(g_settings, {ev.cbutton.button, -1});
        } else if (ev.type == SDL_CONTROLLERAXISMOTION && ev.caxis.value > 20000 &&
                   (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
            options.capture_pad(g_settings, {-1, ev.caxis.axis});
        }
    }
    /* Une saisie est ouverte : le clavier tape. */
    static bool typing(const SDL_Event& ev, solo::NavInput* nav) {
        if (ev.type == SDL_TEXTINPUT) {
            nav->text += ev.text.text;
            nav->pad = false;
            return true;
        }
        if (ev.type != SDL_KEYDOWN) return false;
        const bool first = !ev.key.repeat;
        nav->pad = false;
        switch (ev.key.keysym.scancode) {
            case SDL_SCANCODE_BACKSPACE: nav->erase = true; break;
            case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_AC_BACK: nav->back |= first; break;
            case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: nav->accept |= first; break;
            case SDL_SCANCODE_UP: nav->up = true; break;
            case SDL_SCANCODE_DOWN: nav->down = true; break;
            case SDL_SCANCODE_LEFT: nav->left = true; break;
            case SDL_SCANCODE_RIGHT: nav->right = true; break;
            case SDL_SCANCODE_TAB: (ev.key.keysym.mod & KMOD_SHIFT ? nav->up : nav->down) = true; break;
            case SDL_SCANCODE_V: /* coller */
                if (ev.key.keysym.mod & KMOD_CTRL) {
                    if (char* clip = SDL_GetClipboardText()) {
                        for (char* c = clip; *c; c++)
                            if ((unsigned char)*c >= 0x20) nav->text += *c;
                        SDL_free(clip);
                    }
                }
                break;
            default: break;
        }
        return true;
    }
    static void keys(const SDL_Event& ev, solo::NavInput* nav) {
        if (ev.type == SDL_KEYDOWN) {
            const bool first = !ev.key.repeat;
            nav->pad = false;
            switch (ev.key.keysym.scancode) {
                case SDL_SCANCODE_UP: case SDL_SCANCODE_W: nav->up = true; break;
                case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: nav->down = true; break;
                case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: nav->left = true; break;
                case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: nav->right = true; break;
                case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: nav->accept |= first; break;
                case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_AC_BACK: nav->back |= first; break;
                case SDL_SCANCODE_Q: case SDL_SCANCODE_PAGEUP: nav->page_prev = true; break;
                case SDL_SCANCODE_E: case SDL_SCANCODE_PAGEDOWN: nav->page_next = true; break;
                case SDL_SCANCODE_C: nav->source_next |= first; break;
                case SDL_SCANCODE_Z: nav->source_prev |= first; break;
                case SDL_SCANCODE_R: nav->whole_box |= first; break;
                default: break;
            }
        } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
            nav->pad = true;
            switch (ev.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: nav->up = true; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: nav->down = true; break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: nav->left = true; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: nav->right = true; break;
                /* comme en jeu (disposition Nintendo) : bouton droit = A = valider, bas = B = retour */
                case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_START: nav->accept = true; break;
                case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_BACK: nav->back = true; break;
                case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: nav->page_prev = true; break;
                case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: nav->page_next = true; break;
                case SDL_CONTROLLER_BUTTON_Y: nav->swap_source = true; break;
                case SDL_CONTROLLER_BUTTON_X: nav->whole_box = true; break;
                default: break;
            }
        }
    }
    /* Gâchettes : un appui = un front ; stick gauche, avec répétition. */
    void axes(solo::NavInput* nav) {
        const bool lt = SDL_GameControllerGetAxis(pad_, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
        const bool rt = SDL_GameControllerGetAxis(pad_, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
        if (lt && !lt_) nav->source_prev = nav->pad = true;
        if (rt && !rt_) nav->source_next = nav->pad = true;
        lt_ = lt;
        rt_ = rt;
        const int x = SDL_GameControllerGetAxis(pad_, SDL_CONTROLLER_AXIS_LEFTX);
        const int y = SDL_GameControllerGetAxis(pad_, SDL_CONTROLLER_AXIS_LEFTY);
        const int dir = x < -22000 ? 1 : x > 22000 ? 2 : y < -22000 ? 3 : y > 22000 ? 4 : 0;
        const Uint32 now = SDL_GetTicks();
        const bool first = dir != stick_dir_;
        stick_dir_ = dir;
        if (!dir || (!first && now < stick_next_)) return;
        stick_next_ = now + (first ? 320 : 120);
        nav->pad = true;
        (dir == 1 ? nav->left : dir == 2 ? nav->right : dir == 3 ? nav->up : nav->down) = true;
    }
    SDL_GameController* pad_ = NULL;
    bool lt_ = false, rt_ = false;
    int stick_dir_ = 0;
    Uint32 stick_next_ = 0;
};

static LauncherResult run_launcher(Tab first_tab, const std::string& message) {
    namespace look = solo::look;
    LauncherResult out;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "[SOLO] SDL_Init: %s\n", SDL_GetError());
        out.kind = LauncherResult::UNAVAILABLE;
        return out;
    }
    int win_w = 1180, win_h = 740;
    look::window_size(&win_w, &win_h);
    SDL_Window* window = SDL_CreateWindow("GB Solo Legacy", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h,
                                          SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        SDL_Quit();
        out.kind = LauncherResult::UNAVAILABLE;
        return out;
    }
    SDL_SetWindowMinimumSize(window, win_w * 2 / 3, win_h * 2 / 3);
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
    look::init(window, renderer);

    /* --- jeux installés --- */
    solo::GameInfo infos[solo::GAME_COUNT];
    solo::RomSet roms;
    for (int i = 0; i < g_game_count; i++) {
        solo::GameInfo& gi = infos[g_games[i].game];
        gi.available = true;
        gi.rom = g_games[i].rom;
        gi.rom_size = *g_games[i].rom_size;
    }
    for (int k = 0; k < kGbaCount; k++) {
        if (!gba_available(k)) continue;
        const std::vector<uint8_t>& rom = gba_rom_data(k);
        solo::GameInfo& gi = infos[solo::GAME_RUBY + k];
        gi.available = !rom.empty();
        gi.rom = rom.data();
        gi.rom_size = rom.size();
    }
    for (int g = 0; g < solo::GAME_COUNT; g++) {
        roms.rom[g] = infos[g].available ? infos[g].rom : nullptr;
        roms.size[g] = infos[g].rom_size;
    }
    solo::mon_icons::open(roms, renderer);

    /* --- onglets --- */
    solo::Library library;
    solo::ExchangeRoom room;
    solo::LegacyHome boxes;
    solo::OptionsScreen options;
    options.set_renderer(renderer);
    int deposits = 0;
    auto refresh = [&]() { /* après un échange, une suppression, une synchronisation... */
        solo::Store store;
        solo::store_load(&store);
        solo::store_recover(&store);
        std::vector<solo::LibraryGame> games;
        deposits = 0;
        for (int g = 0; g < solo::GAME_COUNT; g++) {
            if (!infos[g].available) continue;
            games.push_back(read_library_game(g, store));
            deposits += store.rec[g].state == solo::REC_DEPOSITED;
        }
        library.set_games(games);
    };
    refresh();
    {   /* jeu choisi : le dernier lancé, sinon celui de la sauvegarde la plus récente */
        int pick = g_last_game;
        time_t best = 0;
        for (int g = 0; g < solo::GAME_COUNT && g_last_game < 0; g++) {
            const time_t t = infos[g].available ? file_time(solo::sav_path(g)) : 0;
            if (t > best) best = t, pick = g;
        }
        if (const char* id = SDL_getenv("PS_LAUNCHER_GAME")) pick = solo::game_from_id(id); /* captures */
        if (pick >= 0) library.select(pick);
    }
    solo::Dialog del;
    int del_game = -1;
    auto ask_delete = [&]() {
        const solo::LibraryGame* g = library.current();
        if (!g) return;
        if (solo::cloud::busy()) {
            look::toast("Saves are syncing. Try again in a moment.", false);
            return;
        }
        const std::string name = look::art(g->game).name;
        std::string what = "This save";
        if (g->has_save) {
            char time_[32];
            snprintf(time_, sizeof(time_), "%d:%02d", g->hours, g->minutes);
            what = std::string(time_) + " of play time";
            if (g->badges > 0) what += " and " + std::to_string(g->badges) + (g->badges == 1 ? " badge" : " badges");
        }
        del_game = g->game;
        del.open("Delete your " + name + " save?",
                 what + " will be erased" + (solo::cloud::signed_in() ? ", here and in the cloud." : " from this device.") +
                     " You can\xE2\x80\x99t undo this.",
                 "Delete", look::BAD, name);
    };

    Tab tab = first_tab, want = first_tab;
    bool entered = false;        /* l'onglet a été ouvert */
    bool into = true;            /* le focus va dans le contenu du nouvel onglet */
    bool ready = false;          /* Exchange, Boxes : sauvegardes lues */
    bool running = true, quit = false;
    int downloads = solo::cloud::downloads();
    auto leave = [&]() { /* false : l'onglet pose d'abord une question */
        if (tab == TAB_BOXES && ready) {
            if (!boxes.request_leave()) return false;
            if (boxes.saves_changed()) refresh();
            boxes.close();
        }
        if (tab == TAB_EXCHANGE && ready && room.changed()) refresh();
        if (tab == TAB_OPTIONS) solo::settings_save(g_settings);
        ready = false;
        return true;
    };
    auto go = [&](int t, bool focus_content) {
        if (t == tab) return;
        want = (Tab)t;
        into = focus_content;
        look::wake();
    };
    look::Id focus_later = 0;

    /* captures automatisées (SDL_getenv réutilise le même tampon : on copie) */
    auto env = [](const char* name) {
        const char* v = SDL_getenv(name);
        return std::string(v ? v : "");
    };
    std::string forced = env("PS_LAUNCHER_SCREEN");
    if (forced == "exchange") tab = want = TAB_EXCHANGE;
    if (forced == "legacy" || forced == "boxes") tab = want = TAB_BOXES;
    if (forced == "options" || forced == "shaders" || forced == "delete-all" || forced == "webdav" || forced.rfind("options-", 0) == 0)
        tab = want = TAB_OPTIONS;
    if (forced == "options-display" || forced == "shaders") options.show(solo::OptionsScreen::CAT_DISPLAY);
    if (forced == "options-controls") options.show(solo::OptionsScreen::CAT_CONTROLS);
    if (forced == "options-cloud" || forced == "webdav") options.show(solo::OptionsScreen::CAT_CLOUD);
    if (forced == "options-saves" || forced == "delete-all") options.show(solo::OptionsScreen::CAT_SAVES);
    const std::string shot = env("PS_LAUNCHER_SCREENSHOT"); /* capture l'écran puis quitte */
    int frames = 0, still = 0;
    Script script;
    Input input;
    std::string pending_message = message;

    while (running) {
        solo::NavInput nav;
        bool reset = false;
        input.poll(options, &nav, &quit, &reset);
        if (reset) { /* contexte graphique recréé (Android) */
            look::reset();
            solo::mon_icons::open(roms, renderer);
        }
        if (!script.step(window, renderer, &nav)) running = false;

        look::begin(nav, library.selected());

        /* --- changement d'onglet, fermeture --- */
        bool asked = false; /* l'onglet a posé sa question avant de partir */
        if (want != tab || quit) {
            if (leave()) {
                if (quit) running = false;
                tab = want;
                entered = false;
            } else {
                asked = true;
            }
        }
        if (!entered) {
            entered = true;
            if (tab == TAB_OPTIONS) options.open();
            focus_later = !into ? look::make_id(kTabId[tab])
                          : tab == TAB_LIBRARY ? library.shelf_id()
                          : tab == TAB_EXCHANGE ? room.first_id()
                          : tab == TAB_BOXES ? boxes.first_id()
                                             : options.category_id();
        }
        /* sauvegardes plus récentes reçues du serveur : tout est relu */
        if (downloads != solo::cloud::downloads()) {
            downloads = solo::cloud::downloads();
            if (tab == TAB_BOXES && ready && boxes.dirty())
                look::toast("Newer saves came from the cloud, so your unsaved moves were undone.", false);
            ready = false;
            refresh();
        }
        if (!pending_message.empty()) {
            look::toast(pending_message);
            pending_message.clear();
        }

        const BarAction bar = draw_bar(tab, deposits);
        if (bar.tab >= 0) go(bar.tab, false);
        if (bar.cloud) {
            options.show(solo::OptionsScreen::CAT_CLOUD);
            go(TAB_OPTIONS, true);
        }
        if (bar.dex) {
            if (tab == TAB_BOXES && ready && boxes.dirty()) look::toast("Save your changes before you sync.", false);
            else options.open_dex_sync();
        }

        /* --- contenu de l'onglet --- */
        const bool busy = solo::cloud::busy();
        switch (tab) {
            case TAB_LIBRARY: {
                const solo::Library::Action a = library.draw(busy, "Version " GBSOLO_VERSION);
                if (a == solo::Library::DELETE_SAVE) ask_delete();
                if (a == solo::Library::PLAY) {
                    g_last_game = library.selected();
                    const bool gba = solo::game_gen(g_last_game) == 3;
                    out.kind = gba ? LauncherResult::PLAY_GBA : LauncherResult::PLAY;
                    out.index = gba ? g_last_game - solo::GAME_RUBY : find_game_index(g_last_game);
                    running = false;
                }
                break;
            }
            case TAB_EXCHANGE: {
                if (busy) {
                    draw_wait("Exchange Room");
                    break;
                }
                if (!ready) {
                    room.open();
                    ready = true;
                    if (into) focus_later = room.first_id();
                }
                const solo::ExchangeRoomAction act = room.draw(infos);
                if (act.traded) refresh(); /* pastille de l'onglet */
                if (act.start_animation) {
                    const int idx = find_game_index(act.anim_game);
                    if (idx >= 0) {
                        out.kind = LauncherResult::ANIMATE;
                        out.index = idx;
                        out.anim = act.anim;
                        running = false;
                    }
                }
                break;
            }
            case TAB_BOXES:
                if (busy) {
                    draw_wait("Legacy Home");
                    break;
                }
                if (!ready) {
                    boxes.open(infos, library.selected());
                    ready = true;
                }
                if (boxes.draw()) look::wake(); /* « Save » ou « Don't Save » : on quitte à la prochaine image */
                else if (asked && !boxes.asking()) want = tab, quit = false; /* « Cancel » */
                break;
            default: options.draw(g_settings); break;
        }
        if (focus_later) { /* après le dessin : le contrôle existe */
            look::focus(focus_later);
            focus_later = 0;
        }

        /* --- fenêtres --- */
        if (del.active() && del.draw() == solo::Dialog::CONFIRMED) {
            delete_game_save(del_game);
            refresh();
            look::toast(std::string(look::art(del_game).name) + " save deleted");
        }
        options.windows(g_settings);
        if (options.take_saves_changed()) {
            refresh();
            ready = false; /* Exchange, Boxes : relire les sauvegardes */
        }
        look::menu_draw();

        /* --- touches de tous les onglets --- */
        if (look::top()) {
            if (look::nav.page_prev) go((tab + TAB_COUNT - 1) % TAB_COUNT, true);
            if (look::nav.page_next) go((tab + 1) % TAB_COUNT, true);
            if (look::take_back()) {
                const bool used = (tab == TAB_BOXES && boxes.drop()) || (tab == TAB_EXCHANGE && room.clear_pick()) ||
                                  (tab == TAB_OPTIONS && options.back());
                if (!used && tab == TAB_LIBRARY) quit = true;
                else if (!used) go(TAB_LIBRARY, true);
            }
        }
        if (!forced.empty() && ++frames == 5) { /* captures : fenêtres ouvertes */
            if (forced == "shaders") options.open_browser(g_settings);
            if (forced == "delete-all") options.open_delete_all();
            if (forced == "webdav") options.open_form();
            if (forced == "delete") ask_delete();
            if (forced == "dex") options.open_dex_sync();
            forced.clear();
            frames = 0;
        }
        look::end();

        {   /* aperçu du shader surligné, par-dessus l'image brute */
            std::string preset;
            int rc4[4];
            const void* px = nullptr;
            int pw = 0, ph = 0;
            if (tab == TAB_OPTIONS && look::top() && options.shader_preview(&preset, rc4, &px, &pw, &ph) && !preset.empty()) {
                solo::shader::select(preset);
                const SDL_Rect rect = {rc4[0], rc4[1], rc4[2], rc4[3]};
                solo::shader::present(renderer, px, pw * 4, pw, ph, solo::shader::PIX_ARGB8888, &rect);
            }
        }
        if (!script.shot().empty()) save_screenshot(renderer, script.shot().c_str());
        static int shot_frames = 0;
        if (!shot.empty() && ++shot_frames == 40) {
            save_screenshot(renderer, shot.c_str());
            running = false;
        }
        SDL_RenderPresent(renderer);

        /* rien ne bouge : on attend une action (10 images par seconde, pour
         * suivre la synchronisation et le thème du système) */
        still = look::idle() && !input.held() ? still + 1 : 0;
        if (still > 3 && running && shot.empty() && !script.on()) SDL_WaitEventTimeout(NULL, 100);
    }
    if (tab == TAB_OPTIONS) solo::settings_save(g_settings);

    solo::shader::reset();
    solo::mon_icons::close();
    options.release();
    look::shutdown();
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
    Tab tab = open_exchange ? TAB_EXCHANGE : TAB_LIBRARY;
    std::string message;
    for (;;) {
        if (selected < 0) {
            solo::cloud::start_sync(); /* au démarrage et après chaque partie */
            const LauncherResult res = run_launcher(tab, message);
            tab = TAB_LIBRARY;
            message.clear();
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
                tab = TAB_EXCHANGE;
                message = "Trade complete. Collect each Pokémon at the trade counter in its game.";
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
