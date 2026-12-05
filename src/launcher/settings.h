/* GB Solo Legacy — réglages globaux (touches, taille de fenêtre, volume) et
 * écran Options. Les réglages sont enregistrés dans saves/settings.ini puis
 * appliqués à chaque lancement : préférences du moteur Game Boy
 * (runtime_prefs.ini), input.cfg de gba-recomp et variables d'environnement. */
#pragma once

#include <string>
#include <vector>

#include "ui.h"
#include "cloud.h"
#include "confirm.h"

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

class OptionsScreen {
public:
    ~OptionsScreen();
    void open();
    /* renderer du lanceur : image d'aperçu des shaders */
    void set_renderer(SDL_Renderer* renderer) { renderer_ = renderer; }
    /* Aperçu du shader surligné dans la liste (à dessiner par le lanceur après
     * l'interface, avec shader::present). false si la liste n'est pas ouverte. */
    bool shader_preview(std::string* preset, int rect[4], const void** pixels, int* w, int* h) const;
    /* captures automatisées : « shaders » (liste), « delete-all » (confirmation) */
    void debug_open(const std::string& what);
    /* Renvoie true quand l'utilisateur quitte l'écran (réglages enregistrés). */
    bool draw(Settings& s, const NavInput& nav, float title_scale);
    bool capturing() const { return capture_ >= 0; }
    /* Une saisie de texte (confirmation) est ouverte. */
    bool typing() const { return confirm_.active() || form_; }
    /* Les sauvegardes ont été supprimées depuis l'ouverture (accueil à rafraîchir). */
    bool saves_changed() const { return saves_changed_; }
    /* Fin de capture : touche clavier ou bouton/gâchette de manette. */
    void capture_key(Settings& s, int scancode);
    void capture_pad(Settings& s, PadBind pad);
    void cancel_capture() { capture_ = -1; }

private:
    void cloud_action(const cloud::Status& cs);
    void draw_webdav(const NavInput& nav, float title_scale);
    bool form_ = false;     /* formulaire WebDAV ouvert */
    int form_row_ = 0;      /* 0 adresse, 1 utilisateur, 2 mot de passe, 3 Connect, 4 Cancel */
    cloud::Config form_cfg_;
    bool form_wait_ = false; /* connexion lancée depuis le formulaire */
    void draw_picker(Settings& s, const NavInput& nav, float title_scale);
    void cycle_shader(Settings& s, int dir);
    void open_picker(const Settings& s);
    void open_delete_all(const cloud::Status& cs);
    void open_dex_sync();
    enum { CONFIRM_DELETE, CONFIRM_DEX } confirm_what_ = CONFIRM_DELETE;
    std::string notice_dex_;
    TypedConfirm confirm_;
    /* aperçu des shaders : dernière image d'un jeu Game Boy (saves/shader_preview.bin), sinon une image de test */
    void load_preview_frame();
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* frame_tex_ = nullptr;
    std::vector<uint32_t> frame_;
    int frame_w_ = 0, frame_h_ = 0;
    bool frame_real_ = false;
    bool preview_on_ = false;
    std::string preview_preset_;
    int preview_rect_[4] = {};
    bool saves_changed_ = false;
    std::string notice_;
    bool picker_ = false;
    std::vector<std::string> presets_;
    int pick_ = 0;
    double pick_scroll_ = 0.0;
    int row_ = 0;
    int capture_ = -1; /* action en cours de capture */
    double scroll_ = 0.0;
};

}  // namespace solo
