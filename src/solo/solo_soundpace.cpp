/*
 * GB Solo Legacy — son à vitesse normale quand le jeu est accéléré (Gen 1 et 2).
 *
 * Le moteur sonore des jeux tourne une fois par image (interruption VBlank) :
 *   Gen 1 : FadeOutAudio puis Audio1/2/3_UpdateMusic (selon la banque audio) ;
 *   Gen 2 : _UpdateSound.
 * En xN, on ne le laisse tourner qu'une image sur N en moyenne : musique et
 * bruitages gardent leur tempo réel. La puce sonore est ralentie d'autant par
 * le runtime (g_solo_audio_slowdown, gbrt.c) : la hauteur reste juste.
 * Le son est alors décalé par rapport au jeu ; les moments où le jeu attend la
 * fin d'un son (fanfare, cri) se jouent à vitesse normale. Retour en x1 : le
 * moteur retourne à chaque image.
 */
#include <stdint.h>

extern "C" {
#include "gbrt.h"
#include "gbrt_native_patch.h"
}

namespace {
uint32_t g_music_acc = 0, g_fade_acc = 0;

/* Laisse passer un appel sur (vitesse / 100) ; les autres rendent la main tout
 * de suite (ret simulé), sans rien changer à l'état du moteur. */
GBNativeReplaceResult pace(GBNativeCall* call, uint32_t& acc) {
    const uint32_t speed = g_solo_audio_slowdown;
    if (speed <= 100u) {
        acc = 0;
        return gb_native_call_original(call);
    }
    acc += 100u;
    if (acc >= speed) {
        acc -= speed;
        return gb_native_call_original(call);
    }
    GBContext* ctx = gb_native_context(call);
    gb_ret(ctx);
    gb_tick(ctx, 16);
    return GB_NATIVE_REPLACE_HANDLED;
}
}  // namespace

extern "C" GBNativeReplaceResult solo_sound_engine(GBNativeCall* call, int game) {
    (void)game;
    return pace(call, g_music_acc);
}

extern "C" GBNativeReplaceResult solo_sound_fade(GBNativeCall* call, int game) {
    (void)game;
    return pace(call, g_fade_acc);
}
