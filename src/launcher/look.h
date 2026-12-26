/* GB Solo Legacy — apparence du lanceur : couleurs, polices, icônes,
 * cartouches et contrôles, partagés par tous les écrans.
 *
 * Mesures en points : S pixels réels par point (taille logique d'un écran de
 * PC à 100 %, ou dp d'Android). Les fonctions de dessin convertissent ; texte et
 * formes sont tracés en pixels réels, donc nets à toute échelle.
 *
 * Contrôles en mode immédiat : item() enregistre un rectangle et s'occupe du
 * pointeur (souris, doigt) et du focus (clavier, manette). Les flèches vont au
 * contrôle le plus proche dans la direction, sans code propre à chaque écran.
 * Un menu ou une fenêtre ouvre une couche : seule la couche du dessus reçoit
 * les entrées. */
#pragma once

#include <string>
#include <vector>

#include "imgui.h"

struct SDL_Renderer;
struct SDL_Window;
union SDL_Event;

namespace solo {

/* Une frappe de navigation (clavier ou manette), déjà en « fronts ». */
struct NavInput {
    bool up = false, down = false, left = false, right = false;
    bool accept = false; /* Entrée / A */
    bool back = false;   /* Échap / B */
    /* onglet précédent / suivant (Q/E, LB/RB) ; dans Legacy Home : boîte.
     * Autre sauvegarde (Z/C, LT/RT, Y), déplacer toute la boîte (R, X) */
    bool page_prev = false, page_next = false, swap_source = false, whole_box = false;
    bool source_prev = false, source_next = false;
    /* saisie de texte : caractères tapés, effacement */
    std::string text;
    bool erase = false;
    bool pad = false; /* vient d'une manette */
    bool any() const {
        return up || down || left || right || accept || back || page_prev || page_next || swap_source || whole_box ||
               source_prev || source_next || erase || !text.empty();
    }
};

/* Une saisie de texte est ouverte : le clavier tape au lieu de naviguer. */
extern bool g_text_entry;
void text_entry_begin(); /* clavier à l'écran sur Android */
void text_entry_end();

namespace look {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    float r() const { return x + w; }
    float b() const { return y + h; }
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    Rect in(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    bool has(float px, float py) const { return px >= x && px < r() && py >= y && py < b(); }
};

/* --- Écran et couleurs ------------------------------------------------------- */
extern float S, W, H; /* pixels par point ; taille de l'écran en points */
extern bool compact;  /* mise en page de téléphone */

struct Theme {
    bool dark = false;
    ImU32 ink, ink2, line, cell, fill, solid;     /* textes, séparateurs, cartes, boutons, fenêtres */
    ImU32 go, go_ink, bad, bad_solid, destructive, badge; /* action principale, danger (page, fenêtre), pastille */
    ImU32 tab, tab_line, tab_on;                  /* barre d'onglets */
    ImU32 off, on, seg_on, veil;                  /* commutateur, segment choisi, voile */
    ImU32 room, floor;                            /* fond et étagère : couleur du jeu choisi */
};
extern Theme T;
ImU32 fade(ImU32 c, float a); /* même couleur, alpha multiplié */

/* --- Jeux --------------------------------------------------------------------- */
struct GameArt {
    const char* name;     /* « Red » */
    const char* platform; /* « Game Boy, 1996 » */
    ImU32 color;
    bool clear; /* coque translucide */
};
const GameArt& art(int game); /* solo::GAME_* */

/* --- Image -------------------------------------------------------------------- */
/* Taille conseillée de la fenêtre du lanceur, en pixels réels. */
void window_size(int* w, int* h);
void init(SDL_Window* window, SDL_Renderer* renderer); /* contexte Dear ImGui, polices */
void shutdown();                                       /* avant de détruire le renderer */
void reset();                                          /* textures perdues (Android) : tout est refait */
/* Événement SDL : pointeur et molette. */
void event(const SDL_Event& ev);
/* Début d'image. `game` : jeu qui donne sa couleur au fond. */
void begin(const NavInput& nav, int game);
void end(); /* dessine l'image (sans SDL_RenderPresent) */
/* Rien ne bouge à l'écran : la boucle peut attendre un événement. */
bool idle();
void wake(); /* il faut encore une image tout de suite (animation) */
extern ImDrawList* dl;
extern NavInput nav; /* ce qui reste à traiter dans cette image */
bool pad_mode();     /* dernière entrée : une manette */
bool reduced_motion();

/* Valeur animée vers `target` en `seconds` (accélération douce). */
typedef ImU32 Id;
Id make_id(const char* s, int n = 0);
float anim(Id id, float target, float seconds = 0.25f);
void anim_set(Id id, float value); /* repart de cette valeur */

/* --- Texte -------------------------------------------------------------------- */
enum Face { REG, SEMI, DISPLAY }; /* système, système demi-gras, Montserrat ExtraBold */
struct Type {
    Face face;
    float size, lh; /* corps et hauteur de ligne */
};
constexpr Type kBody = {REG, 17, 22}, kBodyB = {SEMI, 17, 22}, kSec = {REG, 15, 20}, kSecB = {SEMI, 15, 20},
               kFoot = {REG, 14, 19}, kFootB = {SEMI, 14, 19}, kNote = {REG, 13, 18}, kNoteB = {SEMI, 13, 18},
               kTiny = {REG, 12, 16}, kTinyB = {SEMI, 12, 16}, kHead = {SEMI, 20, 25};
enum Align { LEFT, CENTER, RIGHT };
float text_w(const Type& t, const std::string& s);
/* y : haut de la ligne */
void text(const Type& t, float x, float y, ImU32 col, const std::string& s);
/* une ligne centrée en hauteur dans r, abrégée par « … » si elle est trop longue */
void text_in(const Type& t, const Rect& r, Align a, ImU32 col, const std::string& s);
/* plusieurs lignes ; renvoie la hauteur (draw = false : mesure seulement) */
float text_wrap(const Type& t, const Rect& r, Align a, ImU32 col, const std::string& s, bool draw = true);
/* ♀ / ♂ remplacés par F / M si la police ne les a pas */
std::string printable(std::string s);

/* --- Formes ------------------------------------------------------------------- */
ImVec2 px(float x, float y); /* point -> pixel réel */
void box(const Rect& r, ImU32 col, float radius);
void frame(const Rect& r, ImU32 col, float radius, float thickness);
void dashed(const Rect& r, ImU32 col, float radius);
void shadow(const Rect& r, float radius, float blur, float dy, float alpha);
void hline(float x0, float x1, float y, ImU32 col);
void image(ImTextureID tex, const Rect& r, ImVec2 uv0 = ImVec2(0, 0), ImVec2 uv1 = ImVec2(1, 1), ImU32 tint = IM_COL32_WHITE);
void clip_push(const Rect& r);
void clip_pop();

enum Icon {
    I_NONE, I_LIBRARY, I_EXCHANGE, I_BOX, I_OPTIONS, I_CLOUD, I_CLOUD_ALERT, I_SYNC, I_MORE, I_TRASH, I_PREV, I_NEXT,
    I_DOWN, I_CHECK, I_GAME, I_SCREEN, I_BALL, I_DISK, I_ALERT, I_SPARK, I_COUNT
};
void icon(Icon i, float cx, float cy, ImU32 col, float size = 22.0f);

/* Cartouche d'un jeu, large de `w` points ; (x, y) = coin en haut à gauche. */
float cart_h(int game, float w);
void cart(int game, float x, float y, float w, float alpha = 1.0f);
void cart_shadow(int game, float x, float y, float w, float alpha = 1.0f);

/* --- Contrôles ---------------------------------------------------------------- */
enum {
    DISABLED = 1,   /* visible et atteignable, mais sans effet */
    HORIZONTAL = 2, /* gauche / droite réservés au contrôle */
    VERTICAL = 4,   /* haut / bas réservés au contrôle */
    EAGER = 8,      /* sélection déjà visible : la 1re touche agit tout de suite */
    WRAP = 16       /* gauche / droite reviennent à l'autre bout de la rangée */
};
struct Hit {
    bool hover = false, down = false, focus = false, ring = false, click = false;
    bool key = false; /* click vient du clavier ou de la manette */
    explicit operator bool() const { return click; }
};
Hit item(Id id, const Rect& r, int flags = 0);
void ring(const Rect& r, float radius, bool inside = false);

/* Zone des prochains contrôles. En venant d'une autre zone, le focus va à
 * `entry` s'il est donné ; `up` et `down` : où mènent haut et bas en sortant.
 * Gauche / droite ne quittent pas un groupe de zones (z / 10). */
void zone(int z, Id entry = 0, Id up = 0, Id down = 0);
void focus(Id id);            /* place le focus dans la couche courante */
void default_focus(Id id);    /* seulement si la couche n'en a pas */
bool has_focus(Id id);
bool top();                   /* la couche courante reçoit les entrées */
bool take_back();             /* Retour, une seule fois, si la couche est au-dessus */
void layer_begin(const char* name);
void layer_end();

struct Scroll {
    float y = 0, target = 0, max = 0, vel = 0, grab = 0;
    bool drag = false;
};
/* Contenu défilant : à dessiner à partir de l'ordonnée renvoyée. */
float scroll_begin(Scroll& s, const Rect& view, float content_h, float pad = 0.0f);
void scroll_end();

enum Kind { PLAIN, GO, BAD, CLEAR };
float button_w(const std::string& label, Icon i = I_NONE, const Type& t = kBodyB, float pad = 20.0f);
bool button(Id id, const Rect& r, const std::string& label, Kind k = PLAIN, bool enabled = true, Icon i = I_NONE,
            const Type& t = kBodyB, float radius = 14.0f);
bool toggle(Id id, const Rect& hit, float right, bool on);       /* commutateur ; `hit` : toute la ligne */
bool slider(Id id, const Rect& r, int* v, int lo, int hi, int step);
int segments(Id id, float right, float cy, const std::vector<std::string>& labels, int cur); /* -1 ou le choix */
float segments_w(const std::vector<std::string>& labels);
void badge(float right, float cy, int n);

/* Choix dans une liste : bouton qui ouvre un menu ; true quand *cur change. */
bool select(Id id, const Rect& r, const std::vector<std::string>& options, int* cur, const Type& t = kBodyB);

/* Page d'un onglet : titre et boutons, puis contenu. */
constexpr float kTabH = 52.0f;
inline float kBarH() { return (compact ? 10.0f : 14.0f) + kTabH; } /* bas de la barre d'onglets */
struct Page {
    Rect head, body;
};
Page page(bool subtitle = true);
void page_title(const Rect& r, const std::string& title, const std::string& sub = std::string(), ImU32 sub_col = 0);
/* Lignes d'une liste (carte T.cell, coins de 22 points). */
float row_h();
void row_bg(const Rect& r, const Hit& h, bool selected, bool first);
void row_text(const Rect& r, const std::string& label, const std::string& sub, ImU32 col, bool strong = false);

struct MenuItem {
    std::string label;
    Icon icon = I_NONE;
    bool danger = false;
};
void menu_open(Id owner, const Rect& anchor, std::vector<MenuItem> items, int cur = -1, float min_w = 0);
bool menu_pick(Id owner, int* index); /* choix fait depuis la dernière image */
/* À la fin de l'écran ; dans une fenêtre qui ouvre des menus, avant layer_end(). */
void menu_draw();

/* Message court en bas de l'écran. */
void toast(const std::string& s, bool ok = true);

}  // namespace look
}  // namespace solo
