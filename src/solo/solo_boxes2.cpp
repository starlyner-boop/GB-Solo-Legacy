/*
 * GB Solo Legacy — changement de boîte sans sauvegarde (2e génération).
 *
 * Équipe pleine et boîte courante pleine : le jeu refuse les Poké Balls.
 * solo_ball.cpp propose alors de passer à la boîte suivante qui a de la
 * place ; ce fichier fait le changement.
 *
 * Le jeu, lui, sauvegarde quand on change de boîte. On ne sauvegarde pas :
 *   - sBox (boîte active, copie de travail en SRAM) : la boîte quittée y est
 *     remplacée par la nouvelle ; la boîte quittée est gardée en mémoire et
 *     rangée dans son emplacement à la prochaine sauvegarde du joueur
 *     (crochet après SaveBox) ; jeu coupé ou partie rechargée avant
 *     (LoadBox) : oubliée, comme toute capture non sauvegardée ;
 *   - wCurBox est aussi écrit dans la sauvegarde (sGameData + somme de
 *     contrôle) : au chargement, le jeu recharge sBox depuis l'emplacement
 *     de wCurBox, qui doit désigner la boîte présente dans sBox. Les
 *     emplacements gardent leur contenu sauvegardé : rien d'autre ne change.
 */
#include "solo_gen1.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <map>
#include <vector>

extern "C" {
#include "gbrt_native_patch.h"
}

using namespace solo;

namespace {

constexpr int GEN2_BOXES = 14;
constexpr size_t BOX2_SIZE = 1102, BOX2_STRIDE = 1104; /* 2 octets de remplissage entre les emplacements */
constexpr int BOX_NAME_LENGTH = 9;

/* Boîtes quittées sans sauvegarde : numéro -> contenu (jeu en cours). */
struct Stash {
    int game = -1;
    std::map<int, std::vector<uint8_t>> boxes;
} g_stash;

uint8_t* sram(GBContext* ctx, int bank, uint16_t addr) {
    return ctx->eram + (size_t)bank * 0x2000 + (addr - 0xA000u);
}
uint8_t* active_box(GBContext* ctx, const Symbols2& s) { return sram(ctx, 1, s.sBox); }
uint8_t* box_slot(GBContext* ctx, const Symbols2& s, int i) {
    return i < 7 ? sram(ctx, 2, s.sBox1) + (size_t)i * BOX2_STRIDE : sram(ctx, 3, s.sBox8) + (size_t)(i - 7) * BOX2_STRIDE;
}
/* Copie dans la sauvegarde d'une variable de wPlayerData. */
uint8_t* saved_player(GBContext* ctx, const Symbols2& s, uint16_t w) {
    return sram(ctx, 1, (uint16_t)(s.sPlayerData + (w - s.wPlayerData)));
}

uint16_t game_data_sum(GBContext* ctx, const Symbols2& s) {
    uint16_t sum = 0;
    for (const uint8_t *p = sram(ctx, 1, s.sGameData), *e = sram(ctx, 1, s.sGameDataEnd); p < e; p++)
        sum = (uint16_t)(sum + *p);
    return sum;
}

/* La sauvegarde est valide et c'est celle de la partie en cours. */
bool save_is_ours(GBContext* ctx, const Symbols2& s) {
    const uint8_t* c = sram(ctx, 1, s.sChecksum);
    if ((uint16_t)(c[0] | (c[1] << 8)) != game_data_sum(ctx, s)) return false;
    const uint8_t* id = saved_player(ctx, s, s.wPlayerID);
    return id[0] == gb_read8(ctx, s.wPlayerID) && id[1] == gb_read8(ctx, (uint16_t)(s.wPlayerID + 1));
}

bool ready(GBContext* ctx, int game) {
    return game_gen(game) == 2 && ctx->eram && ctx->eram_size >= SRAM_SIZE;
}

/* Boîte suivante qui a de la place, -1 si inutile ou impossible. */
int auto_target(GBContext* ctx, int game, const Symbols2& s) {
    if (gb_read8(ctx, s.wPartyCount) < PARTY_LENGTH || active_box(ctx, s)[0] < MONS_PER_BOX) return -1;
    const int cur = gb_read8(ctx, s.wCurBox);
    if (cur >= GEN2_BOXES || !save_is_ours(ctx, s)) return -1;
    if (g_stash.game != game) g_stash = Stash{game, {}};
    for (int k = 1; k < GEN2_BOXES; k++) {
        const int i = (cur + k) % GEN2_BOXES;
        if (g_stash.boxes.count(i)) continue; /* quittée pleine, pas encore sauvegardée */
        if (box_slot(ctx, s, i)[0] < MONS_PER_BOX) return i;
    }
    return -1;
}

}  // namespace

namespace solo {

/* Boîte où passer si l'équipe et la boîte sont pleines et qu'une autre boîte
 * a de la place, sinon -1 ; *from : boîte courante. */
int autobox2_target(GBContext* ctx, int game, int* from) {
    if (!ready(ctx, game)) return -1;
    const Symbols2& s = symbols2(game);
    *from = gb_read8(ctx, s.wCurBox);
    return auto_target(ctx, game, s);
}

/* Fait le changement ; *from / *to : numéros de boîte (0 = BOÎTE 1). */
bool autobox2_switch(GBContext* ctx, int game, int* from, int* to) {
    const int target = autobox2_target(ctx, game, from);
    if (target < 0) return false;
    const Symbols2& s = symbols2(game);
    const int cur = *from;
    uint8_t* box = active_box(ctx, s);
    g_stash.boxes[cur].assign(box, box + BOX2_SIZE);
    memcpy(box, box_slot(ctx, s, target), BOX2_SIZE);
    gb_write8(ctx, s.wCurBox, (uint8_t)target);
    *saved_player(ctx, s, s.wCurBox) = (uint8_t)target;
    const uint16_t sum = game_data_sum(ctx, s);
    uint8_t* c = sram(ctx, 1, s.sChecksum);
    c[0] = (uint8_t)sum;
    c[1] = (uint8_t)(sum >> 8);
    *to = target;
    fprintf(stderr, "[SOLO] Boîtes : BOÎTE %d pleine -> BOÎTE %d\n", cur + 1, target + 1);
    return true;
}

/* Nom de boîte (modifiable par le joueur) au format de TextBuilder::name ;
 * renvoie sa longueur. */
int autobox2_box_name(GBContext* ctx, int game, int i, uint8_t out[NAME_LENGTH]) {
    const Symbols2& s = symbols2(game);
    memset(out, 0x50, NAME_LENGTH);
    int n = 0;
    for (; n < BOX_NAME_LENGTH - 1; n++) {
        const uint8_t c = gb_read8(ctx, (uint16_t)(s.wBoxNames + i * BOX_NAME_LENGTH + n));
        if (c == 0x50) break;
        out[n] = c;
    }
    return n;
}

/* La sauvegarde est vide, ou c'est celle de la partie en cours : une
 * sauvegarde automatique ne peut pas écraser celle d'une autre partie (le jeu
 * le demande à la première sauvegarde d'une nouvelle partie). */
bool save2_allowed(GBContext* ctx, int game) {
    if (!ready(ctx, game)) return false;
    const Symbols2& s = symbols2(game);
    const bool valid = *sram(ctx, 1, s.sCheckValue1) == 99 && *sram(ctx, 1, s.sCheckValue2) == 0x7F;
    return !valid || save_is_ours(ctx, s);
}

/* Sauvegarde identique à _SaveGameData (options, joueur, carte, équipe,
 * boîte courante, somme de contrôle, courrier), sans texte, puis écriture du
 * .sav. La copie de secours n'est pas touchée : le jeu la refait à partir de
 * la sauvegarde principale à chaque chargement. */
bool save_game2(GBContext* ctx, int game) {
    if (!ready(ctx, game)) return false;
    const Symbols2& s = symbols2(game);
    auto copy = [&](uint16_t sdst, uint16_t wsrc, uint16_t wend) {
        uint8_t* d = sram(ctx, 1, sdst);
        for (uint16_t a = wsrc; a < wend; a++) *d++ = gb_read8(ctx, a);
    };
    gb_write8(ctx, s.wSaveFileExists, 1);
    /* StageRTCTimeForSave */
    gb_write8(ctx, s.wRTC, gb_read8(ctx, s.wCurDay));
    gb_write8(ctx, (uint16_t)(s.wRTC + 1), gb_read8(ctx, s.hHours));
    gb_write8(ctx, (uint16_t)(s.wRTC + 2), gb_read8(ctx, s.hMinutes));
    gb_write8(ctx, (uint16_t)(s.wRTC + 3), gb_read8(ctx, s.hSeconds));
    /* ValidateSave, SaveOptions, SavePlayerData, SavePokemonData */
    *sram(ctx, 1, s.sCheckValue1) = 99;
    *sram(ctx, 1, s.sCheckValue2) = 0x7F;
    copy(s.sOptions, s.wOptions, s.wOptionsEnd);
    *sram(ctx, 1, s.sOptions) &= (uint8_t)~(1 << 4); /* NO_TEXT_SCROLL */
    copy(s.sPlayerData, s.wPlayerData, s.wPlayerDataEnd);
    copy(s.sCurMapData, s.wCurMapData, s.wCurMapDataEnd);
    copy(s.sPokemonData, s.wPokemonData, s.wPokemonDataEnd);
    /* SaveBox (+ boîtes quittées sans sauvegarde, comme après SaveBox) */
    int cur = gb_read8(ctx, s.wCurBox);
    if (cur >= GEN2_BOXES) {
        cur = 0;
        gb_write8(ctx, s.wCurBox, 0);
        *saved_player(ctx, s, s.wCurBox) = 0;
    }
    memcpy(box_slot(ctx, s, cur), active_box(ctx, s), BOX2_SIZE);
    if (g_stash.game == game) {
        for (const auto& [i, data] : g_stash.boxes)
            if (i != cur && data.size() == BOX2_SIZE) memcpy(box_slot(ctx, s, i), data.data(), BOX2_SIZE);
        g_stash.boxes.clear();
    }
    /* SaveChecksum */
    const uint16_t sum = game_data_sum(ctx, s);
    uint8_t* c = sram(ctx, 1, s.sChecksum);
    c[0] = (uint8_t)sum;
    c[1] = (uint8_t)(sum >> 8);
    /* BackupPartyMonMail */
    memmove(sram(ctx, 0, s.sPartyMailBackup), sram(ctx, 0, s.sPartyMail), (size_t)(s.sPartyMailBackup - s.sPartyMail));
    return gb_context_save_ram(ctx);
}

}  // namespace solo

/* Après SaveBox (toute sauvegarde) : les boîtes quittées rejoignent leur
 * emplacement, avant que le jeu écrive le reste de la sauvegarde. */
extern "C" GBNativeStatus solo_box_saved(GBNativeCall* call, int game) {
    GBContext* ctx = gb_native_context(call);
    if (!ready(ctx, game) || g_stash.game != game || g_stash.boxes.empty()) return GB_NATIVE_STATUS_OK;
    const Symbols2& s = symbols2(game);
    const int cur = gb_read8(ctx, s.wCurBox);
    for (const auto& [i, data] : g_stash.boxes) {
        if (i == cur || data.size() != BOX2_SIZE) continue; /* revenue active : sBox fait foi */
        memcpy(box_slot(ctx, s, i), data.data(), BOX2_SIZE);
        fprintf(stderr, "[SOLO] Boîtes : BOÎTE %d rangée (sauvegarde)\n", i + 1);
    }
    g_stash.boxes.clear();
    return GB_NATIVE_STATUS_OK;
}

/* Après LoadBox : partie chargée (ou boîte changée après une sauvegarde) ;
 * ce qui n'a pas été sauvegardé est oublié. */
extern "C" GBNativeStatus solo_box_loaded(GBNativeCall* call, int game) {
    (void)call;
    if (g_stash.game == game) g_stash.boxes.clear();
    return GB_NATIVE_STATUS_OK;
}
