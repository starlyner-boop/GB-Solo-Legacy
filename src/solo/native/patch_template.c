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

GBNativeStatus solo_map_loaded(GBNativeCall* call, int game);

GB_NATIVE_HOOK(solo_@ID@_map_loaded) {
    return solo_map_loaded(call, @GAME@);
}

GBNativeReplaceResult solo_overworld(GBNativeCall* call, int game);

GBNativeStatus solo_enemy_loaded(GBNativeCall* call, int game);

GB_NATIVE_HOOK(solo_@ID@_enemy_loaded) {
    return solo_enemy_loaded(call, @GAME@);
}

GB_NATIVE_REPLACEMENT(solo_@ID@_overworld) {
    return solo_overworld(call, @GAME@);
}

GBNativeReplaceResult solo_change_box(GBNativeCall* call, int game);

GB_NATIVE_REPLACEMENT(solo_@ID@_change_box) {
    return solo_change_box(call, @GAME@);
}

GBNativeStatus solo_objects_loaded(GBNativeCall* call, int game);
GBNativeStatus solo_phone_check(GBNativeCall* call, int game);
GBNativeStatus solo_objects_kept(GBNativeCall* call, int game);

GB_NATIVE_HOOK(solo_@ID@_objects_kept) {
    return solo_objects_kept(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_objects_loaded) {
    return solo_objects_loaded(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_phone_check) {
    return solo_phone_check(call, @GAME@);
}

GBNativeStatus solo_enemy_hud(GBNativeCall* call, int game);
GBNativeStatus solo_frame(GBNativeCall* call, int game);
GBNativeReplaceResult solo_ball(GBNativeCall* call, int game);
GBNativeStatus solo_front_checked(GBNativeCall* call, int game);
GBNativeStatus solo_trainer_read(GBNativeCall* call, int game);
GBNativeStatus solo_trainer_won(GBNativeCall* call, int game);
GBNativeStatus solo_box_saved(GBNativeCall* call, int game);
GBNativeStatus solo_box_loaded(GBNativeCall* call, int game);

GB_NATIVE_HOOK(solo_@ID@_enemy_hud) {
    return solo_enemy_hud(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_frame) {
    return solo_frame(call, @GAME@);
}

GB_NATIVE_REPLACEMENT(solo_@ID@_ball) {
    return solo_ball(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_front) {
    return solo_front_checked(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_trainer_read) {
    return solo_trainer_read(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_trainer_won) {
    return solo_trainer_won(call, @GAME@);
}

GBNativeReplaceResult solo_victory(GBNativeCall* call, int game);

GB_NATIVE_REPLACEMENT(solo_@ID@_victory) {
    return solo_victory(call, @GAME@);
}

GBNativeReplaceResult solo_palette_cmd(GBNativeCall* call, int game);

GB_NATIVE_REPLACEMENT(solo_@ID@_palette_cmd) {
    return solo_palette_cmd(call, @GAME@);
}

GBNativeReplaceResult solo_item_in_bag(GBNativeCall* call, int game);
GBNativeReplaceResult solo_menu_ow(GBNativeCall* call, int game);

GB_NATIVE_REPLACEMENT(solo_@ID@_menu_ow) {
    return solo_menu_ow(call, @GAME@);
}

GB_NATIVE_REPLACEMENT(solo_@ID@_item_in_bag) {
    return solo_item_in_bag(call, @GAME@);
}

GBNativeReplaceResult solo_win_text(GBNativeCall* call, int game);

GB_NATIVE_REPLACEMENT(solo_@ID@_win_text) {
    return solo_win_text(call, @GAME@);
}

GBNativeReplaceResult solo_sound_engine(GBNativeCall* call, int game);
GBNativeReplaceResult solo_sound_fade(GBNativeCall* call, int game);

GB_NATIVE_REPLACEMENT(solo_@ID@_sound_engine) {
    return solo_sound_engine(call, @GAME@);
}

GB_NATIVE_REPLACEMENT(solo_@ID@_sound_fade) {
    return solo_sound_fade(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_box_saved) {
    return solo_box_saved(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_box_loaded) {
    return solo_box_loaded(call, @GAME@);
}

GBNativeStatus solo_video_pre(GBNativeCall* call, int game);
GBNativeStatus solo_video_post(GBNativeCall* call, int game);

GB_NATIVE_HOOK(solo_@ID@_video_pre) {
    return solo_video_pre(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_video_post) {
    return solo_video_post(call, @GAME@);
}

GBNativeStatus solo_map_view(GBNativeCall* call, int game);
GBNativeStatus solo_tileset_loaded(GBNativeCall* call, int game);
GBNativeStatus solo_block_map(GBNativeCall* call, int game);
GBNativeStatus solo_pair_pre(GBNativeCall* call, int game);
GBNativeStatus solo_pair_post(GBNativeCall* call, int game);
GBNativeStatus solo_front_tile(GBNativeCall* call, int game);
GBNativeStatus solo_gbpal(GBNativeCall* call, int game);

GB_NATIVE_HOOK(solo_@ID@_gbpal) {
    return solo_gbpal(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_front_tile) {
    return solo_front_tile(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_pair_pre) {
    return solo_pair_pre(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_pair_post) {
    return solo_pair_post(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_map_view) {
    return solo_map_view(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_tileset_loaded) {
    return solo_tileset_loaded(call, @GAME@);
}

GB_NATIVE_HOOK(solo_@ID@_block_map) {
    return solo_block_map(call, @GAME@);
}
