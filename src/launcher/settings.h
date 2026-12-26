/* GB Solo Legacy — réglages globaux (touches, taille de fenêtre, volume) et
 * onglet Options. Les réglages sont enregistrés dans saves/settings.ini puis
 * appliqués à chaque lancement : préférences du moteur Game Boy
 * (runtime_prefs.ini), input.cfg de gba-recomp et variables d'environnement. */
#pragma once

#include <string>
#include <vector>

#include "cloud.h"
#include "dialog.h"
#include "look.h"

struct SDL_Renderer;
struct SDL_Texture;

namespace solo {

enum Action {
    ACT_A, ACT_B, ACT_START, ACT_SELECT, ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT,
    ACT_L, ACT_R, ACT_TURBO_A, ACT_TURBO_B, ACT_SPEED_UP, ACT_SPEED_DOWN,
    ACT_COUNT
};

struct PadBind {
    int button = -1; /* SDL_GameControllerButton */
    int axis = -1;   /* SDL_GameControllerAxis (gâchettes) */
};

enum WindowSize { WIN_SMALL, WIN_MEDIUM, WIN_LARGE, WIN_HUGE, WIN_FULLSCREEN, WIN_COUNT };

struct Settings {
    int volume = 100;          /* 0..100 */
    int window = WIN_LARGE;
    int key[ACT_COUNT];        /* SDL_Scancode, -1 = aucune */
    PadBind pad[ACT_COUNT];
    std::string shader;        /* preset RetroArch (relatif à shaders/), "" = aucun */
    int shiny = 0;             /* taux de chromatiques (index de kShinyRate), 0 = jeu d'origine */
    bool autosave = false;     /* sauvegarde automatique à chaque changement de carte */
};

void settings_defaults(Settings* s);
void settings_load(Settings* s);
bool settings_save(const Settings& s);

/* À appeler juste avant de lancer un jeu. */
void settings_apply(const Settings& s, bool gba);

/* Supprime toutes les sauvegardes de cet appareil (et en ligne si connecté). */
void delete_all_saves();

/* État de la sauvegarde en ligne, en deux mots ("" si aucun serveur). */
std::string cloud_label();

class OptionsScreen {
public:
    enum Category { CAT_GAME, CAT_DISPLAY, CAT_CONTROLS, CAT_CLOUD, CAT_SAVES, CATEGORY_COUNT };
    ~OptionsScreen();
    void open(); /* on arrive sur l'onglet */
    void show(Category c);
    /* renderer du lanceur : image d'aperçu des shaders */
    void set_renderer(SDL_Renderer* renderer) { renderer_ = renderer; }
    void release(); /* avant de détruire le renderer */
    /* Dessine l'onglet (look.h) ; les réglages changent tout de suite dans s. */
    void draw(Settings& s);
    /* Ferme la page des shaders ; false s'il n'y a rien à fermer. */
    bool back();
    look::Id category_id() const;

    /* Fenêtres, dessinées par-dessus n'importe quel onglet. */
    void windows(Settings& s);
    void open_dex_sync();
    void open_delete_all();
    void open_form(); /* serveur WebDAV */
    void open_browser(const Settings& s);

    /* Aperçu du shader surligné dans la liste, en pixels réels (à dessiner par
     * le lanceur après l'interface, avec shader::present). */
    bool shader_preview(std::string* preset, int rect[4], const void** pixels, int* w, int* h) const;
    /* Choix d'une touche : clavier, bouton ou gâchette de manette. */
    bool capturing() const { return capture_ >= 0; }
    void capture_key(Settings& s, int scancode);
    void capture_pad(Settings& s, PadBind pad);
    void cancel_capture() { capture_ = -1; }
    /* Des sauvegardes ont été modifiées ou supprimées (une seule fois). */
    bool take_saves_changed() {
        const bool c = saves_changed_;
        saves_changed_ = false;
        return c;
    }

private:
    void draw_form();
    void draw_browser(Settings& s);
    /* aperçu : dernière image d'un jeu Game Boy (saves/shader_preview.bin), sinon une image de test */
    void load_preview_frame();

    Category cat_ = CAT_GAME;
    look::Scroll scroll_, list_;
    float content_h_ = 0; /* hauteur de la page, mesurée à l'image précédente */
    int capture_ = -1;    /* action en cours de capture */
    enum { ASK_DELETE, ASK_DEX, ASK_DISCONNECT } what_ = ASK_DELETE;
    Dialog confirm_;
    bool saves_changed_ = false;

    bool form_ = false;      /* fenêtre WebDAV ouverte */
    bool form_wait_ = false; /* connexion lancée depuis la fenêtre */
    cloud::Config form_cfg_;

    bool browser_ = false; /* page des shaders */
    std::vector<std::string> presets_;
    int pick_ = 0;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* frame_tex_ = nullptr;
    std::vector<uint32_t> frame_;
    int frame_w_ = 0, frame_h_ = 0;
    bool frame_real_ = false, preview_on_ = false;
    std::string preview_preset_;
    int preview_rect_[4] = {};
};

}  // namespace solo
