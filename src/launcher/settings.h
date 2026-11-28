/* GB Solo Legacy — réglages globaux (touches, taille de fenêtre, volume) et
 * écran Options. Les réglages sont enregistrés dans saves/settings.ini puis
 * appliqués à chaque lancement : préférences du moteur Game Boy
 * (runtime_prefs.ini), input.cfg de gba-recomp et variables d'environnement. */
#pragma once

#include <string>

#include "ui.h"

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
};

void settings_defaults(Settings* s);
void settings_load(Settings* s);
bool settings_save(const Settings& s);

/* À appeler juste avant de lancer un jeu. */
void settings_apply(const Settings& s, bool gba);

class OptionsScreen {
public:
    void open();
    /* Renvoie true quand l'utilisateur quitte l'écran (réglages enregistrés). */
    bool draw(Settings& s, const NavInput& nav, float title_scale);
    bool capturing() const { return capture_ >= 0; }
    /* Fin de capture : touche clavier ou bouton/gâchette de manette. */
    void capture_key(Settings& s, int scancode);
    void capture_pad(Settings& s, PadBind pad);
    void cancel_capture() { capture_ = -1; }

private:
    int row_ = 0;
    int capture_ = -1; /* action en cours de capture */
    double scroll_ = 0.0;
};

}  // namespace solo
