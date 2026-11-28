/*
 * GB Solo Legacy — shaders RetroArch (format GLSL : presets .glslp et .glsl).
 *
 * Les jeux dessinent normalement leur image avec SDL_Renderer. Quand un
 * shader est choisi dans les Options, SDL utilise son moteur OpenGL
 * (OpenGL ES sur Android) et l'image du jeu passe par les passes du preset
 * avant d'être affichée ; le menu ImGui est ensuite dessiné par-dessus.
 *
 * Pris en charge : passes multiples (scale_type source/viewport/absolute,
 * filter_linear, wrap_mode, float/srgb_framebuffer, mipmap_input, alias,
 * frame_count_mod), textures LUT (PNG), #pragma parameter et leurs valeurs
 * dans le preset, OrigTexture, PassPrevN, PrevN (images précédentes).
 * Les formats Cg (.cgp) et Slang (.slangp) ne sont pas pris en charge.
 *
 * Les shaders sont dans le dossier shaders/ à côté de l'exécutable (le build
 * y télécharge libretro/glsl-shaders) ; sur Android, dans les assets de
 * l'APK avec un fichier shaders/index.txt qui en donne la liste.
 */
#pragma once

#include <string>
#include <vector>

struct SDL_Renderer;
struct SDL_Rect;

namespace solo {
namespace shader {

enum PixelFormat { PIX_ARGB8888, PIX_XBGR1555 };

/* Presets disponibles (chemins relatifs à shaders/, triés). */
std::vector<std::string> list_presets();
/* « crt/crt-geom.glslp » -> « crt / crt-geom » */
std::string display_name(const std::string& rel);

/* Preset utilisé par les prochains jeux ("" = aucun). */
void select(const std::string& rel);
const std::string& selected();

/* Dessine l'image du jeu dans `viewport` (coordonnées du renderer) avec le
 * shader choisi. false = pas de shader / indisponible : l'appelant dessine
 * normalement. À appeler après SDL_RenderClear, avant l'interface. */
bool present(SDL_Renderer* renderer, const void* pixels, int pitch, int w, int h, PixelFormat fmt,
             const SDL_Rect* viewport);

/* Le renderer va être détruit (fin de partie) : oublie les objets OpenGL. */
void reset();

/* Message de la dernière erreur de chargement ("" si OK). */
std::string last_error();

}  // namespace shader
}  // namespace solo

/* Crochet passé au runtime Game Boy (gb_platform_set_present_hook). */
extern "C" bool solo_shader_present_argb(SDL_Renderer* renderer, const void* pixels, int pitch, int w, int h,
                                         const SDL_Rect* viewport);
