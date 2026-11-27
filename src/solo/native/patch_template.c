/* GB Solo Legacy — liaison du patch natif pour @ID@ (généré par build.sh). */
#include "gbrt_native_patch.h"

GBNativeReplaceResult solo_cable_club(GBNativeCall* call, int game);
GBNativeReplaceResult solo_play_intro(GBNativeCall* call, int game);

GB_NATIVE_REPLACEMENT(solo_@ID@_cable_club) {
    return solo_cable_club(call, @GAME@);
}

GB_NATIVE_REPLACEMENT(solo_@ID@_play_intro) {
    return solo_play_intro(call, @GAME@);
}
