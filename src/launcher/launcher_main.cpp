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
    {solo::GAME_RED, "Pokémon Version Rouge", "Game Boy · 1996", kAccent[0], red_main, red__rom_data, &red__rom_size, red__gb_dispatch, red__gb_dispatch_call},
#endif
#ifdef PS_HAS_BLUE
    {solo::GAME_BLUE, "Pokémon Version Bleue", "Game Boy · 1996", kAccent[1], blue_main, blue__rom_data, &blue__rom_size, blue__gb_dispatch, blue__gb_dispatch_call},
#endif
#ifdef PS_HAS_YELLOW
    {solo::GAME_YELLOW, "Pokémon Version Jaune", "Game Boy Color · 1998", kAccent[2], yellow_main, yellow__rom_data,
     &yellow__rom_size, yellow__gb_dispatch, yellow__gb_dispatch_call},
#endif
#ifdef PS_HAS_GOLD
    {solo::GAME_GOLD, "Pokémon Version Or", "Game Boy Color · 2000", kAccent[3], gold_main, gold__rom_data, &gold__rom_size,
     gold__gb_dispatch, gold__gb_dispatch_call},
#endif
#ifdef PS_HAS_SILVER
    {solo::GAME_SILVER, "Pokémon Version Argent", "Game Boy Color · 2000", kAccent[4], silver_main, silver__rom_data,
     &silver__rom_size, silver__gb_dispatch, silver__gb_dispatch_call},
#endif
#ifdef PS_HAS_CRYSTAL
    {solo::GAME_CRYSTAL, "Pokémon Version Cristal", "Game Boy Color · 2001", kAccent[5], crystal_main, crystal__rom_data,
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
    strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M", localtime(&t));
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
        st.save_line = "Sauvegarde : " + trainer + " · " + file_date(path);
        char buf[32];
        snprintf(buf, sizeof(buf), "ID dresseur : %05u", id);
        st.id_line = buf;
    } else {
        st.save_line = "Nouvelle partie";
    }
    const solo::Record& r = store.rec[g.game];
    if (r.state == solo::REC_TRADED) {
        st.badge = "Échange prêt : " + solo::decode(r.recv.nick, solo::NAME_LENGTH) + " t'attend !";
        st.badge_ready = true;
    } else if (r.state == solo::REC_DEPOSITED) {
        st.badge = "En attente d'échange : " + solo::decode(r.mon.nick, solo::NAME_LENGTH);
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
    {"ruby", "Rubis", "Pokémon · GBA · 2003", ImVec4(0.80f, 0.16f, 0.28f, 1.0f)},
    {"sapphire", "Saphir", "Pokémon · GBA · 2003", ImVec4(0.18f, 0.38f, 0.82f, 1.0f)},
    {"emerald", "Émeraude", "Pokémon · GBA · 2005", ImVec4(0.14f, 0.64f, 0.42f, 1.0f)},
    {"firered", "Rouge Feu", "Pokémon · GBA · 2004", ImVec4(0.92f, 0.42f, 0.14f, 1.0f)},
    {"leafgreen", "Vert Feuille", "Pokémon · GBA · 2004", ImVec4(0.40f, 0.72f, 0.24f, 1.0f)},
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
        st.save_line = "Sauvegarde : " + trainer + " · " + file_date(sav);
        char buf[32];
        snprintf(buf, sizeof(buf), "ID dresseur : %05u", id);
        st.id_line = buf;
    } else {
        st.save_line = "Nouvelle partie";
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

static void draw_centered(ImDrawList* dl, ImVec2 min, float width, float y, ImU32 color, const std::string& text) {
    ImVec2 ts = ImGui::CalcTextSize(text.c_str());
    dl->AddText(ImVec2(min.x + (width - ts.x) * 0.5f, y), color, text.c_str());
}

/* Carte cliquable. Renvoie true si activée. */
static bool draw_card(int index, const char* name, const char* subtitle, ImVec4 accent, bool selected, float width,
                      float height, const CardStatus* st, bool exchange_icon) {
    ImGui::PushID(index);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 min = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton("card", ImVec2(width, height));
    bool hovered = ImGui::IsItemHovered();
    bool focused = ImGui::IsItemFocused();
    ImVec2 max = ImGui::GetItemRectMax();

    ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_ChildBg];
    if (hovered || selected || focused) bg = ImVec4(0.15f, 0.17f, 0.22f, 1.0f);
    dl->AddRectFilled(min, max, ImGui::GetColorU32(bg), 14.0f);
    dl->AddRectFilled(min, ImVec2(max.x, min.y + 10.0f), ImGui::GetColorU32(accent), 14.0f, ImDrawFlags_RoundCornersTop);
    if (selected || focused) dl->AddRect(min, max, ImGui::GetColorU32(accent), 14.0f, 0, 3.0f);

    ImVec2 center(min.x + width * 0.5f, min.y + (height > 320.0f ? height * 0.33f : height * 0.20f));
    float r = (width < height ? width : height) * (height > 320.0f ? 0.2f : 0.13f);
    if (exchange_icon) {
        /* deux flèches qui se croisent */
        const ImU32 col = ImGui::GetColorU32(accent);
        dl->AddCircle(center, r, col, 48, 4.0f);
        const float a = r * 0.55f;
        dl->AddLine(ImVec2(center.x - a, center.y - a * 0.35f), ImVec2(center.x + a, center.y - a * 0.35f), col, 4.0f);
        dl->AddTriangleFilled(ImVec2(center.x + a + 8, center.y - a * 0.35f), ImVec2(center.x + a - 4, center.y - a * 0.35f - 9),
                              ImVec2(center.x + a - 4, center.y - a * 0.35f + 9), col);
        dl->AddLine(ImVec2(center.x + a, center.y + a * 0.35f), ImVec2(center.x - a, center.y + a * 0.35f), col, 4.0f);
        dl->AddTriangleFilled(ImVec2(center.x - a - 8, center.y + a * 0.35f), ImVec2(center.x - a + 4, center.y + a * 0.35f - 9),
                              ImVec2(center.x - a + 4, center.y + a * 0.35f + 9), col);
    } else {
        /* Cartouche de jeu générique, à la couleur de la version */
        const float w = r * 1.5f, h = r * 1.8f;
        const ImVec2 tl(center.x - w * 0.5f, center.y - h * 0.5f);
        const ImVec2 br(center.x + w * 0.5f, center.y + h * 0.5f);
        dl->AddRectFilled(tl, br, IM_COL32(70, 74, 86, 255), 6.0f, ImDrawFlags_RoundCornersBottom);
        /* encoche du haut */
        dl->AddRectFilled(ImVec2(br.x - w * 0.18f, tl.y), ImVec2(br.x, tl.y + h * 0.10f), IM_COL32(18, 20, 28, 255));
        /* étiquette */
        dl->AddRectFilled(ImVec2(tl.x + w * 0.14f, tl.y + h * 0.18f), ImVec2(br.x - w * 0.14f, tl.y + h * 0.62f),
                          ImGui::GetColorU32(accent), 4.0f);
        /* stries de prise en main */
        for (int k = 0; k < 4; k++) {
            const float y = tl.y + h * (0.70f + 0.06f * k);
            dl->AddLine(ImVec2(tl.x + w * 0.22f, y), ImVec2(br.x - w * 0.22f, y), IM_COL32(45, 48, 58, 255), 2.0f);
        }
    }

    const bool compact = height <= 320.0f;
    const bool has_badge = st && !st->badge.empty();
    float y = min.y + (compact ? height * (has_badge ? 0.36f : 0.43f) : height * 0.58f);
    draw_centered(dl, min, width, y, ImGui::GetColorU32(ImGuiCol_Text), name);
    y += ImGui::GetTextLineHeight() + 4.0f;
    /* carte basse avec notification : pas de sous-titre, pour laisser la place */
    if (!(compact && has_badge)) draw_centered(dl, min, width, y, ImGui::GetColorU32(ImGuiCol_TextDisabled), subtitle);

    if (st) {
        const float line_h = ImGui::GetTextLineHeight();
        float by = max.y - line_h - 14.0f;
        if (!st->id_line.empty()) {
            draw_centered(dl, min, width, by, ImGui::GetColorU32(ImGuiCol_TextDisabled), st->id_line);
            by -= line_h + 4.0f;
        }
        draw_centered(dl, min, width, by, st->has_save ? IM_COL32(140, 210, 160, 255) : ImGui::GetColorU32(ImGuiCol_TextDisabled),
                      st->save_line);
        if (!st->badge.empty()) {
            by -= line_h + 12.0f;
            ImVec2 ts = ImGui::CalcTextSize(st->badge.c_str());
            if (ts.x > width - 20.0f) ts.x = width - 20.0f;
            ImVec2 bmin(min.x + (width - ts.x) * 0.5f - 8.0f, by - 3.0f);
            ImVec2 bmax(bmin.x + ts.x + 16.0f, by + line_h + 3.0f);
            dl->AddRectFilled(bmin, bmax, st->badge_ready ? IM_COL32(240, 190, 60, 255) : IM_COL32(60, 66, 82, 255), 8.0f);
            dl->PushClipRect(bmin, bmax, true);
            dl->AddText(ImVec2(bmin.x + 8.0f, by), st->badge_ready ? IM_COL32(25, 22, 10, 255) : IM_COL32(220, 225, 235, 255),
                        st->badge.c_str());
            dl->PopClipRect();
        }
    }
    ImGui::PopID();
    return pressed;
}

enum Screen { SCREEN_HOME, SCREEN_EXCHANGE };

struct LauncherResult {
    enum Kind { QUIT, PLAY, PLAY_GBA, ANIMATE, UNAVAILABLE } kind = QUIT;
    int index = -1;                 /* index dans g_games */
    solo::TradeAnimRequest anim;
};

static LauncherResult run_launcher(int initial_index, Screen initial_screen, const std::string& exchange_message) {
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
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.IniFilename = NULL;
    float title_scale = 1.6f;
    load_fonts(io, &title_scale);
    apply_style();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    /* Cartes : les jeux puis l'Exchange Room. */
    std::vector<int> gba_cards; /* jeux GBA traduits et présents */
    for (int k = 0; k < kGbaCount; k++) {
        if (gba_available(k)) gba_cards.push_back(k);
    }
    const int exchange_card = g_game_count;
    const int gba_first = g_game_count + 1;
    const int card_count = gba_first + (int)gba_cards.size();
    auto gba_of = [&](int i) { return (i >= gba_first && i < card_count) ? gba_cards[i - gba_first] : -1; };
    int selected = (initial_index >= 0 && initial_index < card_count) ? initial_index : 0;
    bool running = true;
    Screen screen = initial_screen;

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

    std::vector<CardStatus> status(g_game_count);
    std::vector<CardStatus> gba_status(kGbaCount);
    auto refresh_status = [&]() {
        solo::Store store;
        solo::store_load(&store);
        solo::store_recover(&store);
        for (int i = 0; i < g_game_count; i++) status[i] = read_card_status(g_games[i], store);
        for (int k = 0; k < kGbaCount; k++) gba_status[k] = read_gba_status(k);
    };
    refresh_status();
    if (screen == SCREEN_EXCHANGE) room.open(exchange_message);

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            if (ev.type == SDL_QUIT) running = false;
        }
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->Pos);
        ImGui::SetNextWindowSize(vp->Size);
        ImGui::Begin("solo", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

        if (screen == SCREEN_EXCHANGE) {
            solo::ExchangeRoomAction act = room.draw(infos, title_scale);
            if (act.back) {
                screen = SCREEN_HOME;
                refresh_status();
            } else if (act.start_animation) {
                int idx = find_game_index(act.anim_game);
                if (idx >= 0) {
                    out.kind = LauncherResult::ANIMATE;
                    out.index = idx;
                    out.anim = act.anim;
                    running = false;
                } else {
                    room.open("Échange enregistré !");
                }
            }
        } else {
            ImGui::SetWindowFontScale(title_scale);
            ImGui::TextUnformatted("GB Solo Legacy");
            ImGui::SetWindowFontScale(1.0f);
            ImGui::TextDisabled("Choisis ta version, ou ouvre l'Exchange Room pour échanger des Pokémon entre tes parties.");
            ImGui::Spacing();

            /* Trois rangées (1re, 2e, 3e génération) + l'Exchange Room à droite. */
            const float spacing = ImGui::GetStyle().ItemSpacing.x;
            const float avail = ImGui::GetContentRegionAvail().x;
            const float ex_w = (avail - spacing * 3) / 4;
            const float left_w = avail - ex_w - spacing;
            const float label_h = ImGui::GetTextLineHeight() + 8.0f;
            float row_h = (ImGui::GetContentRegionAvail().y - 90.0f - 3 * label_h - 2 * spacing) / 3;
            if (row_h < 170.0f) row_h = 170.0f;
            const ImVec2 origin = ImGui::GetCursorPos();
            auto card_at = [&](int i, float x, float y, float w, float h) {
                ImGui::SetCursorPos(ImVec2(x, y));
                bool activated;
                const int k = gba_of(i);
                if (i == exchange_card) {
                    CardStatus ex;
                    int waiting = 0;
                    for (const CardStatus& st : status) {
                        if (!st.badge.empty() && !st.badge_ready) waiting++;
                    }
                    ex.save_line = waiting ? std::to_string(waiting) + " Pokémon en attente" : "Aucun Pokémon en attente";
                    ex.has_save = waiting > 0;
                    activated = draw_card(i, "Exchange Room", "Échanges entre parties", kExchangeAccent, selected == i, w, h,
                                          &ex, true);
                } else if (k >= 0) {
                    activated = draw_card(i, kGba[k].name, kGba[k].subtitle, kGba[k].accent, selected == i, w, h,
                                          &gba_status[k], false);
                } else {
                    activated = draw_card(i, g_games[i].name, g_games[i].subtitle, g_games[i].accent, selected == i, w, h,
                                          &status[i], false);
                }
                if (activated) {
                    if (selected == i || ImGui::IsMouseDoubleClicked(0)) {
                        if (i == exchange_card) {
                            screen = SCREEN_EXCHANGE;
                            room.open();
                        } else if (k >= 0) {
                            out.kind = LauncherResult::PLAY_GBA;
                            out.index = k;
                            running = false;
                        } else {
                            out.kind = LauncherResult::PLAY;
                            out.index = i;
                            running = false;
                        }
                    }
                    selected = i;
                }
                if (ImGui::IsItemFocused()) selected = i;
            };
            static const char* kRowNames[3] = {"PREMIÈRE GÉNÉRATION", "DEUXIÈME GÉNÉRATION", "TROISIÈME GÉNÉRATION"};
            for (int gen = 1; gen <= 3; gen++) {
                const float y = origin.y + (gen - 1) * (label_h + row_h + spacing);
                ImGui::SetCursorPos(ImVec2(origin.x, y));
                ImGui::TextDisabled("%s", kRowNames[gen - 1]);
                std::vector<int> row;
                if (gen < 3) {
                    for (int i = 0; i < g_game_count; i++)
                        if (solo::game_gen(g_games[i].game) == gen) row.push_back(i);
                } else {
                    for (int i = gba_first; i < card_count; i++) row.push_back(i);
                }
                const int n = (int)row.size() < 3 ? 3 : (int)row.size();
                const float w = (left_w - spacing * (n - 1)) / n;
                for (size_t c = 0; c < row.size(); c++) card_at(row[c], origin.x + c * (w + spacing), y + label_h, w, row_h);
                if (row.empty()) {
                    ImGui::SetCursorPos(ImVec2(origin.x, y + label_h + row_h * 0.4f));
                    ImGui::TextDisabled("Aucune ROM de cette génération dans le dossier Roms.");
                }
            }
            card_at(exchange_card, origin.x + left_w + spacing, origin.y + label_h, ex_w,
                    3 * row_h + 2 * spacing + 2 * label_h);
            ImGui::SetCursorPos(ImVec2(origin.x, origin.y + 3 * (label_h + row_h) + spacing * 3));

            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && !io.NavActive) selected = (selected + card_count - 1) % card_count;
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && !io.NavActive) selected = (selected + 1) % card_count;

            ImGui::Spacing();
            const bool is_exchange = selected == exchange_card;
            const int sel_gba = gba_of(selected);
            const ImVec4 accent = is_exchange ? kExchangeAccent : sel_gba >= 0 ? kGba[sel_gba].accent : g_games[selected].accent;
            const bool light_accent = !is_exchange && sel_gba < 0 && g_games[selected].game == solo::GAME_YELLOW;
            ImGui::PushStyleColor(ImGuiCol_Button, accent);
            ImGui::PushStyleColor(ImGuiCol_Text, light_accent || is_exchange ? ImVec4(0.08f, 0.08f, 0.10f, 1.0f)
                                                                              : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            std::string play = is_exchange ? std::string("Ouvrir l'Exchange Room")
                               : sel_gba >= 0 ? std::string("Jouer — Pokémon ") + kGba[sel_gba].name
                                              : std::string("Jouer — ") + g_games[selected].name;
            bool go = ImGui::Button(play.c_str(), ImVec2(380.0f, 0.0f));
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
            if (ImGui::Button("Quitter", ImVec2(140.0f, 0.0f))) running = false;
            ImGui::SameLine();
            ImGui::TextDisabled("Entrée : valider  ·  Échap : quitter");

            if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) go = true;
            if (go) {
                if (is_exchange) {
                    screen = SCREEN_EXCHANGE;
                    room.open();
                } else if (sel_gba >= 0) {
                    out.kind = LauncherResult::PLAY_GBA;
                    out.index = sel_gba;
                    running = false;
                } else {
                    out.kind = LauncherResult::PLAY;
                    out.index = selected;
                    running = false;
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                running = false;
            }
        }
        ImGui::End();

        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 18, 20, 28, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData());

        /* Test automatisé : PS_LAUNCHER_SCREENSHOT=fichier.bmp capture l'écran puis quitte. */
        static int frame_counter = 0;
        const char* shot = SDL_getenv("PS_LAUNCHER_SCREENSHOT");
        if (shot && ++frame_counter == 10) {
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

    int last = 0;
    Screen screen = open_exchange ? SCREEN_EXCHANGE : SCREEN_HOME;
    std::string exchange_message;
    for (;;) {
        if (selected < 0) {
            LauncherResult res = run_launcher(last, screen, exchange_message);
            screen = SCREEN_HOME;
            exchange_message.clear();
            if (res.kind == LauncherResult::QUIT) return 0;
            if (res.kind == LauncherResult::UNAVAILABLE) {
                fprintf(stderr, "[SOLO] Interface indisponible, utilise --game <id>.\n");
                print_games();
                return 1;
            }
            if (res.kind == LauncherResult::ANIMATE) {
                play_trade_animation(res.index, res.anim, argv[0]);
                screen = SCREEN_EXCHANGE;
                last = g_game_count; /* carte Exchange Room */
                exchange_message = "Échange terminé ! Parle au PNJ « Cable Club » de chaque partie pour récupérer ton Pokémon.";
                continue;
            }
            if (res.kind == LauncherResult::PLAY_GBA) {
                run_gba_game(res.index);
                last = 0;
                continue;
            }
            selected = res.index;
        }
        last = selected;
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
