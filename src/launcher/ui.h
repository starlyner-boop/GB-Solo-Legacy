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

/* Halo néon autour d'un rectangle, à la couleur donnée, intensité `k`. */
inline void draw_neon(ImDrawList* dl, ImVec2 min, ImVec2 max, ImVec4 color, float rounding, float k) {
    const int layers = 12;
    for (int i = layers; i >= 1; i--) {
        const float grow = (float)i * 2.2f;
        const float f = 1.0f - (float)i / (float)(layers + 1);
        const float a = k * 0.55f * f * f;
        dl->AddRect(ImVec2(min.x - grow, min.y - grow), ImVec2(max.x + grow, max.y + grow),
                    ImGui::GetColorU32(with_alpha(color, a)), rounding + grow, 0, 2.4f);
    }
    /* tube central, plus blanc quand il est à fond */
    const ImVec4 core(color.x + (1.0f - color.x) * 0.35f * k, color.y + (1.0f - color.y) * 0.35f * k,
                      color.z + (1.0f - color.z) * 0.35f * k, 0.45f + 0.55f * k);
    dl->AddRect(min, max, ImGui::GetColorU32(core), rounding, 0, 2.0f);
}

/* Texte centré horizontalement dans [x0, x0 + w]. */
inline void text_centered(ImDrawList* dl, float x0, float w, float y, ImU32 col, const char* s, float scale = 1.0f) {
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize() * scale;
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, s);
    dl->AddText(font, size, ImVec2(x0 + (w - ts.x) * 0.5f, y), col, s);
}

}  // namespace solo
