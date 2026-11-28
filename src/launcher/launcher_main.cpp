/*
 * GB Solo Legacy — lanceur multi-versions.
 *
 * Accueil : une carte par version (Rouge, Bleu, Jaune) + l'Exchange Room.
 * Toutes les sauvegardes sont regroupées dans un seul dossier "saves/"
 * (à côté de l'exécutable sur PC), avec le fichier des échanges.
 */
#define SDL_MAIN_HANDLED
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

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>
#if defined(_WIN32)
bool solo_run_and_wait(const std::wstring& exe, const std::wstring& args, const std::wstring& env_name,
                       const std::wstring& env_value);
#endif

#include "exchange_room.h"
#include "platform_sdl.h"
#include "imgui.h"
#include "backends/imgui_impl_sdl2.h"
#include "backends/imgui_impl_sdlrenderer2.h"
#include "solo_gen1.h"
#include "solo_npc.h"
#include "solo_store.h"
#include "settings.h"
#include "ui.h"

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

static const ImVec4 kAccent[solo::GAME_COUNT] = {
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

static int run_game(int index, int argc, char** argv) {
    g_active_dispatch = g_games[index].dispatch;
    g_active_dispatch_call = g_games[index].dispatch_call;
    const int rc = g_games[index].main_fn(argc, argv);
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
static bool gba_available(int k) {
    std::error_code ec;
    return fs::exists(gba_rom_path(k), ec) &&
           (fs::exists(exe_dir() / "gba" / "recomp.exe", ec) || fs::exists(exe_dir() / "gba" / "recomp", ec));
}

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

static CardStatus read_gba_status(int k) {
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
    return st;
}

static void run_gba_game(int k) {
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
    c[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.08f, 0.11f, 1.0f);
    c[ImGuiCol_ChildBg] = ImVec4(0.11f, 0.12f, 0.16f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.20f, 0.22f, 0.28f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.27f, 0.30f, 0.38f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.18f, 0.23f, 1.0f);
    c[ImGuiCol_NavHighlight] = ImVec4(1.0f, 1.0f, 1.0f, 0.85f);
}

static void load_fonts(ImGuiIO& io, float* out_title_scale) {
    *out_title_scale = 1.6f;
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x21FF, 0x2640, 0x2642, 0};
    const char* candidates[] = {
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/system/fonts/Roboto-Regular.ttf",
    };
    for (const char* path : candidates) {
        std::error_code ec;
        if (fs::exists(path, ec)) {
            if (io.Fonts->AddFontFromFileTTF(path, 20.0f, NULL, ranges)) return;
        }
    }
    io.Fonts->AddFontDefault();
    *out_title_scale = 2.0f;
}

/* ------------------------------------------------------------------------ */
/* Écran d'accueil minimaliste                                               */
/* ------------------------------------------------------------------------ */

static solo::Settings g_settings;

enum IconKind { ICON_CARTRIDGE, ICON_EXCHANGE, ICON_OPTIONS };

static void draw_icon(ImDrawList* dl, IconKind kind, ImVec2 c, float r, ImVec4 accent, float alpha) {
    const ImU32 col = ImGui::GetColorU32(solo::with_alpha(accent, alpha));
    if (kind == ICON_EXCHANGE) {
        const float a = r * 0.75f, t = 3.5f;
        dl->AddLine(ImVec2(c.x - a, c.y - r * 0.28f), ImVec2(c.x + a, c.y - r * 0.28f), col, t);
        dl->AddTriangleFilled(ImVec2(c.x + a + 9, c.y - r * 0.28f), ImVec2(c.x + a - 4, c.y - r * 0.28f - 9),
                              ImVec2(c.x + a - 4, c.y - r * 0.28f + 9), col);
        dl->AddLine(ImVec2(c.x + a, c.y + r * 0.28f), ImVec2(c.x - a, c.y + r * 0.28f), col, t);
        dl->AddTriangleFilled(ImVec2(c.x - a - 9, c.y + r * 0.28f), ImVec2(c.x - a + 4, c.y + r * 0.28f - 9),
                              ImVec2(c.x - a + 4, c.y + r * 0.28f + 9), col);
        return;
    }
    if (kind == ICON_OPTIONS) {
        /* engrenage : anneau + 8 dents */
        for (int i = 0; i < 8; i++) {
            const float ang = (float)i * 3.14159265f / 4.0f;
            const ImVec2 d(cosf(ang), sinf(ang));
            dl->AddLine(ImVec2(c.x + d.x * r * 0.55f, c.y + d.y * r * 0.55f),
                        ImVec2(c.x + d.x * r * 0.92f, c.y + d.y * r * 0.92f), col, 7.0f);
        }
        dl->AddCircle(c, r * 0.62f, col, 40, 5.0f);
        dl->AddCircle(c, r * 0.24f, col, 24, 3.5f);
        return;
    }
    /* cartouche */
    const float w = r * 1.35f, h = r * 1.65f;
    const ImVec2 tl(c.x - w * 0.5f, c.y - h * 0.5f), br(c.x + w * 0.5f, c.y + h * 0.5f);
    dl->AddRectFilled(tl, br, IM_COL32(70, 74, 86, (int)(255 * alpha)), 6.0f, ImDrawFlags_RoundCornersBottom);
    dl->AddRectFilled(ImVec2(br.x - w * 0.18f, tl.y), ImVec2(br.x, tl.y + h * 0.10f), IM_COL32(13, 15, 20, 255));
    dl->AddRectFilled(ImVec2(tl.x + w * 0.14f, tl.y + h * 0.18f), ImVec2(br.x - w * 0.14f, tl.y + h * 0.62f), col, 4.0f);
    for (int k = 0; k < 4; k++) {
        const float y = tl.y + h * (0.70f + 0.06f * k);
        dl->AddLine(ImVec2(tl.x + w * 0.22f, y), ImVec2(br.x - w * 0.22f, y), IM_COL32(45, 48, 58, (int)(255 * alpha)), 2.0f);
    }
}

enum Screen { SCREEN_HOME, SCREEN_EXCHANGE, SCREEN_OPTIONS };

struct LauncherResult {
    enum Kind { QUIT, PLAY, PLAY_GBA, ANIMATE, UNAVAILABLE } kind = QUIT;
    int index = -1;                 /* index dans g_games, ou dans kGba */
    solo::TradeAnimRequest anim;
};

struct Tile {
    enum Kind { GB, GBA, EXCHANGE, OPTIONS } kind;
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
static int g_focus_row = 0, g_focus_col = 0;

static LauncherResult run_launcher(Screen initial_screen, const std::string& exchange_message) {
    LauncherResult out;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "[SOLO] SDL_Init: %s\n", SDL_GetError());
        out.kind = LauncherResult::UNAVAILABLE;
        return out;
    }
    SDL_Window* window = SDL_CreateWindow("GB Solo Legacy", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1180, 900,
                                          SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        SDL_Quit();
        out.kind = LauncherResult::UNAVAILABLE;
        return out;
    }
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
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
    load_fonts(io, &title_scale);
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
        for (int k = 0; k < kGbaCount; k++) gba_status[k] = read_gba_status(k);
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
    rows[3].push_back({Tile::OPTIONS, 0, "Options", "Options", "Controls  \xC2\xB7  Window size  \xC2\xB7  Volume",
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
    for (int g = 0; g < solo::GAME_COUNT; g++) {
        if (!infos[g].available) infos[g].accent = kAccent[g];
    }
    solo::OptionsScreen options;
    Screen screen = initial_screen;
    if (const char* forced = SDL_getenv("PS_LAUNCHER_SCREEN")) { /* captures automatisées */
        if (!strcmp(forced, "options")) screen = SCREEN_OPTIONS;
        if (!strcmp(forced, "exchange")) screen = SCREEN_EXCHANGE;
    }
    if (screen == SCREEN_EXCHANGE) room.open(exchange_message);
    if (screen == SCREEN_OPTIONS) options.open();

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
            if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.scancode) {
                    case SDL_SCANCODE_UP: case SDL_SCANCODE_W: nav.up = true; break;
                    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: nav.down = true; break;
                    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: nav.left = true; break;
                    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: nav.right = true; break;
                    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
                        if (!ev.key.repeat) nav.accept = true;
                        break;
                    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE:
                        if (!ev.key.repeat) nav.back = true;
                        break;
                    default: break;
                }
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: nav.up = true; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: nav.down = true; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: nav.left = true; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: nav.right = true; break;
                    case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: nav.accept = true; break;
                    case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: nav.back = true; break;
                    default: break;
                }
            }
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

        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->Pos);
        ImGui::SetNextWindowSize(vp->Size);
        ImGui::Begin("solo", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoScrollWithMouse);

        if (screen == SCREEN_OPTIONS) {
            if (options.draw(g_settings, nav, title_scale)) {
                screen = SCREEN_HOME;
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
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.5f, ImVec2(wp.x + margin, wp.y + 30.0f), text,
                        "GB SOLO LEGACY");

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
                    const bool wide = t.kind == Tile::EXCHANGE || t.kind == Tile::OPTIONS;
                    const float w = wide ? tile * 2 + gap : tile;
                    const float x = wp.x + margin + (wide ? c * (w + gap) : c * (tile + gap));
                    const ImVec2 mn(x, y), mx(x + w, y + th);
                    const bool focus = r == g_focus_row && c == g_focus_col;
                    /* souris : survol = focus, clic = valider */
                    if (ImGui::IsMouseHoveringRect(mn, mx) && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
                        g_focus_row = r;
                        g_focus_col = c;
                    }
                    if (ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0)) {
                        g_focus_row = r;
                        g_focus_col = c;
                        activate = true;
                    }
                    dl->AddRectFilled(mn, mx, IM_COL32(255, 255, 255, focus ? 14 : 5), 16.0f);
                    if (focus) solo::draw_neon(dl, mn, mx, t.accent, 16.0f, k);
                    const IconKind ik = t.kind == Tile::EXCHANGE ? ICON_EXCHANGE : t.kind == Tile::OPTIONS ? ICON_OPTIONS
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
                                            st && st->badge_ready ? IM_COL32(240, 190, 60, 255) : IM_COL32(140, 210, 160, 255));
                    }
                }
                y += th + row_gap;
            }

            /* panneau de détail de la tuile sélectionnée */
            const Tile& sel = grid[g_focus_row][g_focus_col];
            const float py = wp.y + ws.y - 118.0f;
            dl->AddLine(ImVec2(wp.x + margin, py - 14.0f), ImVec2(wp.x + ws.x - margin, py - 14.0f), IM_COL32(255, 255, 255, 18));
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.25f, ImVec2(wp.x + margin, py),
                        ImGui::GetColorU32(sel.accent), sel.full.c_str());
            std::string l1 = sel.subtitle, l2;
            const CardStatus* st = sel.kind == Tile::GB ? &status[sel.index] : sel.kind == Tile::GBA ? &gba_status[sel.index] : nullptr;
            if (st) {
                l1 += "     " + st->save_line;
                if (!st->id_line.empty()) l1 += "  \xC2\xB7  " + st->id_line;
                l2 = st->badge;
            } else if (sel.kind == Tile::EXCHANGE) {
                l2 = waiting ? std::to_string(waiting) + " Pok\xC3\xA9mon waiting for a trade" : "No Pok\xC3\xA9mon waiting";
                if (ready) l2 += "  \xC2\xB7  " + std::to_string(ready) + " ready to collect";
            }
            dl->AddText(ImVec2(wp.x + margin, py + 32.0f), dim, l1.c_str());
            if (!l2.empty()) {
                dl->AddText(ImVec2(wp.x + margin, py + 56.0f),
                            st && st->badge_ready ? IM_COL32(240, 190, 60, 255) : IM_COL32(140, 210, 160, 255), l2.c_str());
            }
            const char* hint = "Arrows / D-pad  move     Enter / A  select     Esc / B  quit";
            const ImVec2 hs = ImGui::CalcTextSize(hint);
            dl->AddText(ImVec2(wp.x + ws.x - margin - hs.x, wp.y + 36.0f), dim, hint);

            if (activate) {
                if (sel.kind == Tile::EXCHANGE) {
                    screen = SCREEN_EXCHANGE;
                    room.open();
                } else if (sel.kind == Tile::OPTIONS) {
                    screen = SCREEN_OPTIONS;
                    options.open();
                } else if (sel.kind == Tile::GBA) {
                    out.kind = LauncherResult::PLAY_GBA;
                    out.index = sel.index;
                    running = false;
                } else {
                    out.kind = LauncherResult::PLAY;
                    out.index = sel.index;
                    running = false;
                }
            }
        }
        ImGui::End();

        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 13, 15, 20, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData());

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

int main(int argc, char* argv[]) {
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
    solo::set_save_dir(g_save_dir);
    if (!user_save_dir) {
        fwd.push_back((char*)"--save-dir");
        fwd.push_back((char*)g_save_dir.c_str());
    }
    fwd.push_back(NULL);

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
        std::vector<char*> extra(fwd.begin() + 1, fwd.end() - 1);
        const bool ok = play_trade_animation(idx, req, argv[0], extra);
        fprintf(stderr, "[SOLO] Animation terminée : %s\n", ok ? "oui" : "non");
        return 0;
    }

    solo::settings_load(&g_settings);
    Screen screen = open_exchange ? SCREEN_EXCHANGE : SCREEN_HOME;
    std::string exchange_message;
    for (;;) {
        if (selected < 0) {
            LauncherResult res = run_launcher(screen, exchange_message);
            screen = SCREEN_HOME;
            exchange_message.clear();
            if (res.kind == LauncherResult::QUIT) return 0;
            if (res.kind == LauncherResult::UNAVAILABLE) {
                fprintf(stderr, "[SOLO] Interface indisponible, utilise --game <id>.\n");
                print_games();
                return 1;
            }
            if (res.kind == LauncherResult::ANIMATE) {
                solo::settings_apply(g_settings, false);
                play_trade_animation(res.index, res.anim, argv[0]);
                screen = SCREEN_EXCHANGE;
                exchange_message = "Trade complete! Talk to the trade receptionist in each game to collect your Pokémon.";
                continue;
            }
            if (res.kind == LauncherResult::PLAY_GBA) {
                solo::settings_apply(g_settings, true);
                run_gba_game(res.index);
                continue;
            }
            selected = res.index;
        }
        solo::settings_apply(g_settings, false);
        fprintf(stderr, "[SOLO] Lancement de %s (sauvegardes : %s)\n", g_games[selected].name, g_save_dir.c_str());
        gb_platform_set_launcher_return_enabled(true);
        int rc = run_game(selected, (int)fwd.size() - 1, fwd.data());
        if (rc == GB_PLATFORM_RETURN_TO_LAUNCHER_EXIT_CODE) {
            selected = -1;
            continue;
        }
        return rc;
    }
}
