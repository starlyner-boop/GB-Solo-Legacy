/* GB Solo Legacy — partie privée de look.h (look.cpp et look_draw.cpp). */
#pragma once

#include "look.h"

namespace solo {
namespace look {

SDL_Renderer* renderer();
void theme_set(bool dark, ImU32 game_color);
void load_fonts(); /* pour S et compact actuels */
void drop_carts(); /* textures des cartouches */
ImU32 mix(ImU32 a, ImU32 b, float k);  /* OKLab : k de a, 1 - k de b */
ImU32 lerp(ImU32 a, ImU32 b, float t); /* t = 0 : a, 1 : b */

}  // namespace look
}  // namespace solo
