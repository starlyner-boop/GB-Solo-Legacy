/*
 * GB Solo Legacy — lecteur GBA intégré au lanceur.
 *
 * Sur Android (et sur PC pour les tests), les jeux GBA tournent dans le
 * processus du lanceur : le cœur GBA (libgbasolo, src/gba_android) est piloté
 * image par image et le lanceur gère l'écran, le son, le clavier, la manette
 * et les commandes tactiles avec SDL.
 */
#pragma once

#include "settings.h"

#include <string>
#include <vector>

namespace solo {

struct GbaLaunch {
    std::string game_id;     /* "emerald", ... (comptoir d'échange) */
    std::string title;       /* « Pokémon Emerald » */
    std::vector<uint8_t> rom;
    std::string sav_path;    /* <saves>/<id>.sav */
    std::string save_dir;
    std::string core_lib;    /* libgbasolo.so / gbasolo.dll */
    std::string native_lib;  /* traduction : libgba_<id>.so */
};

/* Joue jusqu'à ce que le joueur quitte. false + message en cas d'erreur. */
bool gba_player_run(const GbaLaunch& g, const Settings& s, std::string* error);

}  // namespace solo
