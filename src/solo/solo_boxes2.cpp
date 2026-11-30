/*
 * GB Solo Legacy — changement de boîte automatique (2e génération).
 *
 * Équipe pleine et boîte courante pleine : le jeu refuse les Poké Balls (et
 * les Pokémon offerts). On passe à la boîte suivante qui a de la place :
 *   - quand Léo appelle après la capture qui a rempli la boîte (son appel
 *     « BOÎTE pleine » du jeu : LoadCallerScript, script remplacé par le nôtre
 *     qui annonce la nouvelle boîte) ;
 *   - sinon, sans message, au début d'un combat sauvage ou d'un cadeau
 *     (LoadEnemyMon, appelé par les deux : crochet de solo_shiny.cpp).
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
#include <string>
#include <vector>

extern "C" {
#include "gbrt_native_patch.h"
}

using namespace solo;

namespace {

constexpr int GEN2_BOXES = 14;
constexpr size_t BOX2_SIZE = 1102, BOX2_STRIDE = 1104; /* 2 octets de remplissage entre les emplacements */
constexpr int BOX_NAME_LENGTH = 9;
constexpr uint8_t TRAINER_BATTLE = 2;
constexpr int MAPOBJECT_LENGTH = 16, NUM_OBJECTS = 16;
constexpr int PHONE_CONTACT_SCRIPT2_BANK = 9; /* puis l'adresse (2 octets) */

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

bool switch_box(GBContext* ctx, int game, const Symbols2& s, int* from, int* to) {
    const int target = auto_target(ctx, game, s);
    if (target < 0) return false;
    const int cur = gb_read8(ctx, s.wCurBox);
    uint8_t* box = active_box(ctx, s);
    g_stash.boxes[cur].assign(box, box + BOX2_SIZE);
    memcpy(box, box_slot(ctx, s, target), BOX2_SIZE);
    gb_write8(ctx, s.wCurBox, (uint8_t)target);
    *saved_player(ctx, s, s.wCurBox) = (uint8_t)target;
    const uint16_t sum = game_data_sum(ctx, s);
    uint8_t* c = sram(ctx, 1, s.sChecksum);
    c[0] = (uint8_t)sum;
    c[1] = (uint8_t)(sum >> 8);
    *from = cur;
    *to = target;
    fprintf(stderr, "[SOLO] Boîtes : BOÎTE %d pleine -> BOÎTE %d (automatique)\n", cur + 1, target + 1);
    return true;
}

/* Nom de boîte (modifiable par le joueur) au format de TextBuilder::name. */
void box_name(GBContext* ctx, const Symbols2& s, int i, uint8_t out[NAME_LENGTH]) {
    memset(out, 0x50, NAME_LENGTH);
    for (int k = 0; k < BOX_NAME_LENGTH - 1; k++) {
        const uint8_t c = gb_read8(ctx, (uint16_t)(s.wBoxNames + i * BOX_NAME_LENGTH + k));
        if (c == 0x50) break;
        out[k] = c;
    }
}

/* wOTPartyMons sert aussi aux scripts du sage et de l'assistant (PNJ ajoutés) :
 * libre si aucun objet de la carte n'y renvoie. */
bool wram_script_area_free(GBContext* ctx, const Symbols2& s) {
    for (int i = 0; i < NUM_OBJECTS - 1; i++) {
        const uint16_t obj = (uint16_t)(s.wMap1Object + i * MAPOBJECT_LENGTH);
        const uint16_t ptr = (uint16_t)(gb_read8(ctx, (uint16_t)(obj + 10)) | (gb_read8(ctx, (uint16_t)(obj + 11)) << 8));
        if (gb_read8(ctx, (uint16_t)(obj + 1)) != 0 && ptr >= s.wOTPartyMons && ptr < s.wOTPartyMons + 420) return false;
    }
    return true;
}

/* Codes writetext / end (Or/Argent et Cristal diffèrent à partir de $50). */
void write_bill_call(GBContext* ctx, int game, const Symbols2& s, int from, int to) {
    const uint8_t op_writetext = 0x4C, op_end = game == GAME_CRYSTAL ? 0x91 : 0x90;
    const uint16_t script = s.wOTPartyMons, text = (uint16_t)(s.wOTPartyMons + 0x10);
    uint8_t player[NAME_LENGTH], name_from[NAME_LENGTH], name_to[NAME_LENGTH];
    for (int i = 0; i < NAME_LENGTH; i++) player[i] = gb_read8(ctx, (uint16_t)(s.wPlayerName + i));
    box_name(ctx, s, from, name_from);
    box_name(ctx, s, to, name_to);
    const std::vector<uint8_t> t = TextBuilder()
                                       .text("Hi, ")
                                       .name(player)
                                       .text("?")
                                       .line("It's me, BILL!")
                                       .para("That last #MON")
                                       .line("you sent filled")
                                       .cont("")
                                       .name(name_from)
                                       .text(" up.")
                                       .para("So I switched you")
                                       .line("to ")
                                       .name(name_to)
                                       .text("!")
                                       .para("Keep on catching!")
                                       .done();
    const uint8_t sc[4] = {op_writetext, (uint8_t)text, (uint8_t)(text >> 8), op_end};
    for (int i = 0; i < 4; i++) gb_write8(ctx, (uint16_t)(script + i), sc[i]);
    for (size_t i = 0; i < t.size(); i++) gb_write8(ctx, (uint16_t)(text + i), t[i]);
    const uint16_t c = (uint16_t)(s.wCallerContact + PHONE_CONTACT_SCRIPT2_BANK);
    gb_write8(ctx, c, 1); /* banque quelconque : le script est en WRAM */
    gb_write8(ctx, (uint16_t)(c + 1), (uint8_t)script);
    gb_write8(ctx, (uint16_t)(c + 2), (uint8_t)(script >> 8));
}

}  // namespace

namespace solo {

/* Au début d'un combat sauvage ou d'un cadeau (après LoadEnemyMon). */
void autobox2_quiet(GBContext* ctx, int game) {
    if (!ready(ctx, game)) return;
    const Symbols2& s = symbols2(game);
    if (gb_read8(ctx, s.wBattleMode) == TRAINER_BATTLE || gb_read8(ctx, s.wLinkMode) != 0) return;
    int from, to;
    switch_box(ctx, game, s, &from, &to);
}

}  // namespace solo

/* Après LoadCallerScript : l'appel « BOÎTE pleine » de Léo annonce la
 * nouvelle boîte (sinon, appel d'origine). */
extern "C" GBNativeStatus solo_caller_loaded(GBNativeCall* call, int game) {
    GBContext* ctx = gb_native_context(call);
    if (!ready(ctx, game)) return GB_NATIVE_STATUS_OK;
    const Symbols2& s = symbols2(game);
    const uint16_t c = (uint16_t)(s.wCallerContact + PHONE_CONTACT_SCRIPT2_BANK);
    const bool bill = gb_read8(ctx, c) == s.BillPhoneCallerScript.bank &&
                      (gb_read8(ctx, (uint16_t)(c + 1)) | (gb_read8(ctx, (uint16_t)(c + 2)) << 8)) ==
                          s.BillPhoneCallerScript.addr;
    if (!bill || !wram_script_area_free(ctx, s)) return GB_NATIVE_STATUS_OK;
    int from, to;
    if (switch_box(ctx, game, s, &from, &to)) write_bill_call(ctx, game, s, from, to);
    return GB_NATIVE_STATUS_OK;
}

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
