/* GB Solo Legacy — icônes et sprites de Pokémon dans le lanceur, lus dans une
 * ROM GBA du joueur (Exchange Room, Legacy Home). Un Pokémon chromatique est
 * montré dans ses couleurs. */
#pragma once

#include "look.h"
#include "solo_home.h"

struct SDL_Renderer;

namespace solo {
namespace mon_icons {

/* Choisit la ROM : Rouge Feu, Vert Feuille, Rubis, Saphir, puis Émeraude. */
void open(const RomSet& roms, SDL_Renderer* renderer);
void close(); /* avant de détruire le renderer */
bool available();

/* Icône centrée dans r, agrandie d'un nombre entier de fois (elle a des marges
 * vides et peut dépasser un peu). false s'il n'y a pas d'image. */
bool draw(const home::Slot& s, const look::Rect& r, float alpha = 1.0f);
/* Sprite de face (64 x 64), même principe. */
bool draw_front(const home::Slot& s, const look::Rect& r);

/* Pokémon d'une fiche d'échange. */
home::Slot slot_of(int game, const Mon& mon);

}  // namespace mon_icons
}  // namespace solo
