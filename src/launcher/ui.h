/* GB Solo Legacy — petits outils d'interface : navigation et effet néon. */
#pragma once

#include <math.h>

#include <string>

#include "imgui.h"

namespace solo {

/* Une frappe de navigation (clavier ou manette), déjà en « fronts ». */
struct NavInput {
    bool up = false, down = false, left = false, right = false;
    bool accept = false; /* Entrée / A */
    bool back = false;   /* Échap / B */
    /* Legacy Home : boîte précédente / suivante (Q/E, LB/RB), autre sauvegarde
     * (C, Y), déplacer toute la boîte (R, X) */
    bool page_prev = false, page_next = false, swap_source = false, whole_box = false;
    bool source_prev = false, source_next = false; /* L2 / R2 (Z / C au clavier) */
    /* saisie de texte (fenêtre de confirmation) : caractères tapés, effacement */
    std::string text;
    bool erase = false;
};

/* Une saisie de texte est ouverte : le clavier tape au lieu de naviguer. */
extern bool g_text_entry;

/* Respiration « breath » : s'allume vite, s'éteint lentement. 0..1 */
inline float breath(double t) {
    const double period = 2.2;
    const double p = fmod(t, period) / period;
    const double attack = 0.10;
    double v = p < attack ? p / attack : exp(-(p - attack) * 3.2);
    return (float)(0.18 + 0.82 * v);
}

inline ImVec4 with_alpha(ImVec4 c, float a) { return ImVec4(c.x, c.y, c.z, a); }

/* Thème clair : fond jaune #FFD33E, encre brun foncé, cartes crème. */
constexpr ImU32 kInk = IM_COL32(42, 30, 12, 255);
constexpr ImU32 kGood = IM_COL32(20, 115, 55, 255);
constexpr ImU32 kWarn = IM_COL32(165, 80, 0, 255);
constexpr ImU32 kBad = IM_COL32(185, 40, 30, 255);
/* carte crème ; `a` = ancienne intensité (5 = repos ... 22 = sélection) */
inline ImU32 card(int a) {
    int v = 70 + a * 7;
    if (v > 235) v = 235;
    return IM_COL32(255, 250, 236, v);
}
/* couleur d'accent assombrie, lisible sur le jaune */
inline ImU32 ink(ImVec4 c) { return ImGui::GetColorU32(ImVec4(c.x * 0.55f, c.y * 0.55f, c.z * 0.55f, c.w)); }

/* Polices rastérisées à la résolution réelle de l'écran : une police normale
 * (20 px logiques) et une grande pour les titres (32 px logiques). Le texte
 * agrandi prend la grande police pour rester net. */
extern ImFont* g_font_big;
constexpr float kFontPx = 18.0f, kFontBigPx = 32.0f;

inline ImFont* font_for(float size) {
    return (g_font_big && size > ImGui::GetFontSize() * 1.05f) ? g_font_big : ImGui::GetFont();
}

/* Titre d'écran (taille title_scale x police normale). */
inline void title_begin(float title_scale) {
    if (g_font_big) {
        ImGui::PushFont(g_font_big);
        ImGui::SetWindowFontScale(title_scale * kFontPx / kFontBigPx);
    } else {
        ImGui::SetWindowFontScale(title_scale);
    }
}
inline void title_end() {
    ImGui::SetWindowFontScale(1.0f);
    if (g_font_big) ImGui::PopFont();
}

/* Sélection : simple contour foncé (pas de halo). */
inline void draw_neon(ImDrawList* dl, ImVec2 min, ImVec2 max, ImVec4 color, float rounding, float k) {
    (void)color;
    (void)k;
    dl->AddRect(ImVec2(min.x - 4.0f, min.y - 4.0f), ImVec2(max.x + 4.0f, max.y + 4.0f), kInk, rounding + 4.0f, 0, 3.0f);
}

/* Texte centré horizontalement dans [x0, x0 + w]. */
inline void text_centered(ImDrawList* dl, float x0, float w, float y, ImU32 col, const char* s, float scale = 1.0f) {
    const float size = ImGui::GetFontSize() * scale;
    ImFont* font = font_for(size);
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, s);
    dl->AddText(font, size, ImVec2(x0 + (w - ts.x) * 0.5f, y), col, s);
}

}  // namespace solo
