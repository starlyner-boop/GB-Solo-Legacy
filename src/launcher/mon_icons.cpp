/* GB Solo Legacy — icônes et sprites de Pokémon (voir mon_icons.h). */
#include "mon_icons.h"

#include <SDL.h>
#include <math.h>

#include <algorithm>
#include <map>
#include <vector>

#include "solo_gen3.h"

namespace solo {
namespace mon_icons {

namespace {
constexpr int kCols = 32, kRows = 32, kIcon = 32, kFront = 64;
RomSet g_roms;
SDL_Renderer* g_renderer = nullptr;
int g_game = -1; /* jeu dont la ROM donne les images */

/* atlas des icônes, rempli à la demande ; clé : espèce * 2 + chromatique */
SDL_Texture* g_atlas = nullptr;
std::map<int, int> g_cell; /* -> case, ou -1 sans image */
int g_next = 0;
/* sprites de face : les derniers affichés (échange : deux à la fois) */
struct Front {
    int key = -1;
    SDL_Texture* tex = nullptr;
    unsigned used = 0;
} g_front[4];
unsigned g_tick = 0;

SDL_Texture* make_texture(int w, int h) {
    SDL_Texture* t = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return nullptr;
    const std::vector<uint8_t> clear((size_t)w * h * 4, 0);
    SDL_UpdateTexture(t, nullptr, clear.data(), w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest); /* pixels nets */
    return t;
}

/* Carré de n x n pixels d'image, centré dans r à l'échelle entière k. */
void blit(SDL_Texture* t, const look::Rect& r, int n, int k, ImVec2 uv0, ImVec2 uv1, float alpha) {
    const float size = (float)(n * k);
    const ImVec2 c = look::px(r.cx(), r.cy());
    const ImVec2 p(floorf(c.x - size * 0.5f + 0.5f), floorf(c.y - size * 0.5f + 0.5f));
    look::dl->AddImage((ImTextureID)t, p, ImVec2(p.x + size, p.y + size), uv0, uv1, look::fade(IM_COL32_WHITE, alpha));
}
}  // namespace

void open(const RomSet& roms, SDL_Renderer* renderer) {
    close();
    g_roms = roms;
    g_renderer = renderer;
    for (int g : {GAME_FIRERED, GAME_LEAFGREEN, GAME_RUBY, GAME_SAPPHIRE, GAME_EMERALD})
        if (g_game < 0 && gen3_rom(g, roms.rom[g], roms.size[g])) g_game = g;
}

void close() {
    if (g_atlas) SDL_DestroyTexture(g_atlas);
    g_atlas = nullptr;
    for (Front& f : g_front) {
        if (f.tex) SDL_DestroyTexture(f.tex);
        f = Front();
    }
    g_cell.clear();
    g_next = 0;
    g_game = -1;
    g_renderer = nullptr;
}

bool available() { return g_game >= 0; }

bool draw(const home::Slot& s, const look::Rect& r, float alpha) {
    if (!available()) return false;
    const int species = home::icon_species(s, g_roms);
    if (species == 0) return false;
    const bool shiny = home::mon_shiny(s);
    const int key = species * 2 + (shiny ? 1 : 0);
    auto it = g_cell.find(key);
    if (it == g_cell.end()) {
        int cell = -1;
        uint8_t rgba[kIcon * kIcon * 4];
        const uint8_t* rom = g_roms.rom[g_game];
        const size_t size = g_roms.size[g_game];
        if (g_next < kCols * kRows && (gen3_icon(g_game, rom, size, (uint16_t)species, rgba, shiny) ||
                                       (shiny && gen3_icon(g_game, rom, size, (uint16_t)species, rgba)))) {
            if (!g_atlas) g_atlas = make_texture(kCols * kIcon, kRows * kIcon);
            if (g_atlas) {
                cell = g_next++;
                const SDL_Rect at = {(cell % kCols) * kIcon, (cell / kCols) * kIcon, kIcon, kIcon};
                SDL_UpdateTexture(g_atlas, &at, rgba, kIcon * 4);
            }
        }
        it = g_cell.emplace(key, cell).first;
    }
    if (it->second < 0) return false;
    const int cell = it->second;
    const ImVec2 uv0((float)(cell % kCols) / kCols, (float)(cell / kCols) / kRows);
    const int k = std::max(1, (int)(std::min(r.w, r.h) * 1.22f * look::S / (float)kIcon));
    blit(g_atlas, r, kIcon, k, uv0, ImVec2(uv0.x + 1.0f / kCols, uv0.y + 1.0f / kRows), alpha);
    return true;
}

bool draw_front(const home::Slot& s, const look::Rect& r) {
    if (!available() || s.egg) return false;
    const int species = home::icon_species(s, g_roms);
    if (species == 0) return false;
    const bool shiny = home::mon_shiny(s);
    const int key = species * 2 + (shiny ? 1 : 0);
    g_tick++;
    Front* f = &g_front[0];
    for (Front& c : g_front) { /* celui-ci, sinon le plus ancien */
        if (c.key == key) {
            f = &c;
            break;
        }
        if (c.used < f->used) f = &c;
    }
    if (f->key != key) {
        uint8_t rgba[kFront * kFront * 4];
        if (!gen3_front_sprite(g_game, g_roms.rom[g_game], g_roms.size[g_game], (uint16_t)species, shiny, rgba)) return false;
        SDL_Texture* t = f->tex ? f->tex : make_texture(kFront, kFront);
        if (!t) return false;
        SDL_UpdateTexture(t, nullptr, rgba, kFront * 4);
        f->tex = t;
        f->key = key;
    }
    f->used = g_tick;
    const int k = std::max(1, (int)(std::min(r.w, r.h) * look::S / (float)kFront + 0.02f));
    blit(f->tex, r, kFront, k, ImVec2(0, 0), ImVec2(1, 1), 1.0f);
    return true;
}

home::Slot slot_of(int game, const Mon& mon) {
    home::Slot s;
    s.used = true;
    s.fmt_game = game;
    s.mon = mon;
    if (mon.gen == 3) {
        Mon3 n;
        s.egg = mon3_unpack(mon.data, &n) && n.egg();
    }
    return s;
}

}  // namespace mon_icons
}  // namespace solo
