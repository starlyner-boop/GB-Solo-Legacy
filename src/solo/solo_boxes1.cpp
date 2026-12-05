/*
 * GB Solo Legacy — boîtes de PC supplémentaires en 1re génération (Rouge, Bleu, Jaune).
 *
 * Le jeu a 12 boîtes (2 banques de SRAM pleines). On en ajoute 7 (19 au total :
 * le jeu n'affiche les numéros de boîte que jusqu'à 19), rangées dans
 * saves/<jeu>.boxes. Le numéro de boîte courante (wCurrentBoxNum, 7 bits)
 * accepte 12..18 : le reste du jeu (dépôt, retrait, « envoyé dans la
 * BOÎTE 15 ») fonctionne tel quel, puisqu'il ne travaille que sur la boîte
 * courante, en WRAM.
 *
 * ChangeBox est remplacé : même question, puis un menu de boîtes en deux pages
 * (1-12, 13-19 ; Gauche/Droite pour changer de page), dessiné directement
 * dans wTileMap et piloté par HandleMenuInput (routine du jeu). Comme pour le
 * PNJ d'échange, une routine écrite en WRAM appelle les routines du jeu puis
 * rappelle ChangeBox entre deux étapes.
 *
 * Ordre des écritures (aucune perte possible si le jeu est coupé entre deux) :
 *   1. <jeu>.boxes : la boîte quittée est rangée dans son emplacement ;
 *   2. .sav : nouvelle boîte courante (et emplacements de la SRAM) ;
 * L'emplacement de la boîte courante n'est jamais relu tant qu'elle est
 * courante : une copie périmée qui y traîne est sans effet.
 *
 * Boîte pleine au lancer d'une Poké Ball (équipe et boîte pleines, le jeu
 * refuserait la Ball) : solo_ball.cpp propose de passer à la boîte suivante
 * qui a de la place ; même échange de boîtes, mais sans sauvegarde.
 */
#include "solo_asm.h"
#include "solo_gen1.h"
#include "solo_store.h"

#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <string>
#include <vector>

extern "C" {
#include "gbrt_native_patch.h"
}

namespace fs = std::filesystem;
using namespace solo;

namespace {

constexpr int SRAM_BOXES = 12;
constexpr int EXTRA_BOXES = 7;
constexpr int TOTAL_BOXES = SRAM_BOXES + EXTRA_BOXES;
constexpr uint8_t BIT_HAS_CHANGED = 0x80;
constexpr uint8_t PAD_A = 0x01, PAD_B = 0x02, PAD_RIGHT = 0x10, PAD_LEFT = 0x20;
constexpr uint8_t T_SPACE = 0x7F, T_BALL = 0x78;
constexpr const char kMagic[8] = {'G', 'B', 'S', 'O', 'L', 'O', 'B', 'X'};

/* --- Zone de travail en WRAM (équipe adverse, libre hors combat) ------- */
struct Ram {
    uint16_t loop, loop_ret, result, step, text;
};
Ram ram_of(const Symbols& s) {
    const uint16_t b = (uint16_t)(s.wEnemyMons + PARTYMON_LENGTH);
    return {b, (uint16_t)(b + 8), (uint16_t)(b + 0x10), (uint16_t)(b + 0x18), (uint16_t)(b + 0x60)};
}

enum Phase { PH_IDLE, PH_ASK, PH_MENU };
struct State {
    int game = -1;
    Phase phase = PH_IDLE;
    int page = 0;
    uint16_t caller_ret = 0; /* retour vers BillsPCChangeBox */
} g;

size_t box_size(const Symbols& s) { return (size_t)(s.wBoxDataEnd - s.wBoxDataStart); }

/* --- Fichier des boîtes supplémentaires --------------------------------- */
std::string boxes_path(int game) { return (fs::path(save_dir()) / (std::string(game_id(game)) + ".boxes")).string(); }

std::vector<uint8_t> empty_box(const Symbols& s) {
    std::vector<uint8_t> b(box_size(s), 0);
    b[1] = 0xFF; /* liste d'espèces vide */
    return b;
}

/* Lit les boîtes supplémentaires ; boîtes vides si le fichier n'existe pas. */
bool load_extra(int game, const Symbols& s, std::vector<std::vector<uint8_t>>* out) {
    out->assign(EXTRA_BOXES, empty_box(s));
    FILE* f = fopen(boxes_path(game).c_str(), "rb");
    if (!f) return true;
    uint8_t head[10];
    bool ok = fread(head, 1, 10, f) == 10 && memcmp(head, kMagic, 8) == 0 && head[8] == 1;
    const int n = ok ? head[9] : 0;
    for (int i = 0; ok && i < n && i < EXTRA_BOXES; i++) ok = fread((*out)[i].data(), 1, box_size(s), f) == box_size(s);
    fclose(f);
    if (!ok) fprintf(stderr, "[SOLO] Boîtes : %s illisible\n", boxes_path(game).c_str());
    return ok;
}

bool save_extra(int game, const std::vector<std::vector<uint8_t>>& boxes) {
    const std::string path = boxes_path(game), tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    uint8_t head[10];
    memcpy(head, kMagic, 8);
    head[8] = 1;
    head[9] = (uint8_t)boxes.size();
    bool ok = fwrite(head, 1, 10, f) == 10;
    for (const auto& b : boxes) ok = ok && fwrite(b.data(), 1, b.size(), f) == b.size();
    ok = (fclose(f) == 0) && ok;
    std::error_code ec;
    if (ok) fs::rename(tmp, path, ec);
    if (!ok || ec) {
        fs::remove(tmp, ec);
        fprintf(stderr, "[SOLO] Boîtes : écriture impossible de %s\n", path.c_str());
        return false;
    }
    return true;
}

/* --- Boîtes de la SRAM (banques 2 et 3) --------------------------------- */
uint8_t* sram_box(GBContext* ctx, const Symbols& s, int i) {
    const int bank = 2 + i / 6;
    return ctx->eram + (size_t)bank * 0x2000 + (size_t)(i % 6) * box_size(s);
}

uint8_t checksum(const uint8_t* p, size_t n) {
    uint8_t sum = 0;
    for (size_t i = 0; i < n; i++) sum = (uint8_t)(sum + p[i]);
    return (uint8_t)~sum;
}

/* Sommes de contrôle des deux banques (CalcCheckSum / CalcIndividualBoxCheckSums). */
void fix_sram_checksums(GBContext* ctx, const Symbols& s) {
    for (int bank = 2; bank <= 3; bank++) {
        uint8_t* base = ctx->eram + (size_t)bank * 0x2000;
        const size_t all = 6 * box_size(s);
        base[all] = checksum(base, all);
        for (int i = 0; i < 6; i++) base[all + 1 + i] = checksum(base + i * box_size(s), box_size(s));
    }
}

void read_wram(GBContext* ctx, uint16_t a, uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; i++) p[i] = gb_read8(ctx, (uint16_t)(a + i));
}
void write_wram(GBContext* ctx, uint16_t a, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; i++) gb_write8(ctx, (uint16_t)(a + i), p[i]);
}

/* Première fois qu'on change de boîte : le jeu vide toutes les boîtes de la SRAM. */
void init_boxes(GBContext* ctx, int game, const Symbols& s) {
    const std::vector<uint8_t> e = empty_box(s);
    for (int i = 0; i < SRAM_BOXES; i++) memcpy(sram_box(ctx, s, i), e.data(), e.size());
    fix_sram_checksums(ctx, s);
    std::error_code ec;
    if (!fs::exists(boxes_path(game), ec)) save_extra(game, std::vector<std::vector<uint8_t>>(EXTRA_BOXES, e));
}

/* Sauvegarde identique à SaveGameData (données principales, boîte courante,
 * équipe), puis écriture du .sav. */
bool save_game(GBContext* ctx, const Symbols& s) {
    gb_write8(ctx, s.wSaveFileStatus, 2);
    uint8_t* sram = ctx->eram;
    read_wram(ctx, s.wPlayerName, sram + SRAM_PLAYER_NAME, NAME_LENGTH);
    read_wram(ctx, s.wMainDataStart, sram + SRAM_MAIN_DATA, (size_t)(s.wMainDataEnd - s.wMainDataStart));
    read_wram(ctx, s.wSpriteDataStart, sram + SRAM_SPRITE_DATA, (size_t)(s.wSpriteDataEnd - s.wSpriteDataStart));
    read_wram(ctx, s.wPartyDataStart, sram + SRAM_PARTY_DATA, (size_t)(s.wPartyDataEnd - s.wPartyDataStart));
    read_wram(ctx, s.wBoxDataStart, sram + SRAM_CUR_BOX_DATA, box_size(s));
    sram[SRAM_TILE_ANIMATIONS] = gb_read8(ctx, s.hTileAnimations);
    sram[SRAM_CHECKSUM] = sram_checksum(sram);
    return gb_context_save_ram(ctx);
}

/* Change de boîte courante : range l'ancienne, charge la nouvelle, sauvegarde. */
/* Sans sauvegarde (changement automatique, voir plus bas) : l'emplacement de
 * la nouvelle boîte garde sa copie (elle reste la vraie si le jeu est coupé
 * sans sauvegarder : le .sav désigne toujours l'ancienne boîte). */
bool switch_box(GBContext* ctx, int game, const Symbols& s, int target, bool save = true) {
    const int cur = gb_read8(ctx, s.wCurrentBoxNum) & 0x7F;
    const size_t n = box_size(s);
    std::vector<uint8_t> current(n);
    read_wram(ctx, s.wBoxDataStart, current.data(), n);
    std::vector<std::vector<uint8_t>> extra;
    if (!load_extra(game, s, &extra)) return false;

    /* 1. la boîte quittée rejoint son emplacement */
    if (cur >= SRAM_BOXES && cur < TOTAL_BOXES) {
        extra[cur - SRAM_BOXES] = current;
        if (!save_extra(game, extra)) return false;
    } else if (cur < SRAM_BOXES) {
        memcpy(sram_box(ctx, s, cur), current.data(), n);
    }
    /* 2. la nouvelle boîte devient la boîte courante */
    std::vector<uint8_t> next;
    if (target < SRAM_BOXES) {
        uint8_t* slot = sram_box(ctx, s, target);
        next.assign(slot, slot + n);
        /* comme le jeu : l'emplacement d'origine est marqué vide */
        if (save) {
            const std::vector<uint8_t> e = empty_box(s);
            memcpy(slot, e.data(), n);
        }
    } else {
        next = extra[target - SRAM_BOXES];
    }
    write_wram(ctx, s.wBoxDataStart, next.data(), n);
    fix_sram_checksums(ctx, s);
    gb_write8(ctx, s.wCurrentBoxNum, (uint8_t)(target | BIT_HAS_CHANGED));
    if (!save) {
        fprintf(stderr, "[SOLO] Boîtes : BOÎTE %d pleine -> BOÎTE %d (automatique)\n", cur + 1, target + 1);
        return true;
    }
    const bool ok = save_game(ctx, s);
    fprintf(stderr, "[SOLO] Boîtes : BOÎTE %d -> BOÎTE %d (%s)\n", cur + 1, target + 1, ok ? "sauvegardé" : "ÉCHEC");
    return ok;
}

/* --- Changement de boîte sans sauvegarde (question au lancer de la Ball) -- */
/* Équipe pleine et boîte courante pleine : le jeu refuserait les Poké Balls.
 * Boîte suivante qui a de la place ; changée sans sauvegarder (la sauvegarde
 * du joueur l'enregistrera ; coupé avant, rien n'a changé). */
struct AutoBox {
    int game = -1, box = -1; /* dernière boîte pleine sans autre boîte libre */
} g_auto;

bool auto_needed(GBContext* ctx, const Symbols& s) {
    return gb_read8(ctx, s.wPartyCount) >= PARTY_LENGTH && gb_read8(ctx, s.wBoxDataStart) >= MONS_PER_BOX;
}

int auto_target(GBContext* ctx, int game, const Symbols& s) {
    const uint8_t num = gb_read8(ctx, s.wCurrentBoxNum);
    const int cur = num & 0x7F;
    if (cur >= TOTAL_BOXES) return -1;
    if (g_auto.game == game && g_auto.box == cur) return -1; /* déjà vu : tout est plein */
    std::vector<std::vector<uint8_t>> extra;
    if (!load_extra(game, s, &extra)) return -1;
    for (int k = 1; k < TOTAL_BOXES; k++) {
        const int i = (cur + k) % TOTAL_BOXES;
        /* boîtes de la SRAM jamais initialisées (aucun changement de boîte) : vides */
        const int count = i < SRAM_BOXES ? ((num & BIT_HAS_CHANGED) ? sram_box(ctx, s, i)[0] : 0)
                                         : extra[i - SRAM_BOXES][0];
        if (count < MONS_PER_BOX) return i;
    }
    g_auto.game = game;
    g_auto.box = cur;
    return -1;
}

/* --- Dessin du menu des boîtes (dans wTileMap) -------------------------- */
void tile(GBContext* ctx, const Symbols& s, int x, int y, uint8_t t) {
    gb_write8(ctx, (uint16_t)(s.wTileMap + y * 20 + x), t);
}
void text_at(GBContext* ctx, const Symbols& s, int x, int y, const std::string& str) {
    const std::vector<uint8_t> e = encode(str);
    for (size_t i = 0; i < e.size() && e[i] != 0x50; i++) tile(ctx, s, x + (int)i, y, e[i]);
}
void border(GBContext* ctx, const Symbols& s, int x, int y, int rows, int cols) {
    tile(ctx, s, x, y, 0x79);
    tile(ctx, s, x + cols + 1, y, 0x7B);
    tile(ctx, s, x, y + rows + 1, 0x7D);
    tile(ctx, s, x + cols + 1, y + rows + 1, 0x7E);
    for (int i = 1; i <= cols; i++) {
        tile(ctx, s, x + i, y, 0x7A);
        tile(ctx, s, x + i, y + rows + 1, 0x7A);
    }
    for (int j = 1; j <= rows; j++) {
        tile(ctx, s, x, y + j, 0x7C);
        tile(ctx, s, x + cols + 1, y + j, 0x7C);
        for (int i = 1; i <= cols; i++) tile(ctx, s, x + i, y + j, T_SPACE);
    }
}
std::string box_name(int i) { return i < 9 ? "BOX " + std::to_string(i + 1) : "BOX" + std::to_string(i + 1); }

void draw_menu(GBContext* ctx, int game, const Symbols& s, int page) {
    const int cur = gb_read8(ctx, s.wCurrentBoxNum) & 0x7F;
    std::vector<std::vector<uint8_t>> extra;
    load_extra(game, s, &extra);
    auto count = [&](int i) -> int {
        if (i == cur) return gb_read8(ctx, s.wBoxDataStart);
        if (i < SRAM_BOXES) return sram_box(ctx, s, i)[0];
        return extra[i - SRAM_BOXES][0];
    };
    /* message en bas, puis boîte courante en haut à gauche, puis la liste */
    border(ctx, s, 0, 12, 4, 18);
    text_at(ctx, s, 1, 14, "Choose a BOX.");
    text_at(ctx, s, 1, 16, "LEFT/RIGHT: PAGE");
    border(ctx, s, 0, 0, 2, 9);
    text_at(ctx, s, 1, 1, page == 0 ? "PAGE 1/2" : "PAGE 2/2");
    text_at(ctx, s, 1, 2, "BOX No." + std::to_string(cur + 1));
    border(ctx, s, 11, 0, 12, 7);
    const int first = page * SRAM_BOXES;
    const int n = page == 0 ? SRAM_BOXES : EXTRA_BOXES;
    for (int k = 0; k < n; k++) {
        text_at(ctx, s, 13, 1 + k, box_name(first + k));
        if (count(first + k) > 0) tile(ctx, s, 18, 1 + k, T_BALL);
    }
    /* paramètres de HandleMenuInput */
    gb_write8(ctx, s.wMenuWatchedKeys, PAD_A | PAD_B | PAD_LEFT | PAD_RIGHT);
    gb_write8(ctx, s.wMaxMenuItem, (uint8_t)(n - 1));
    gb_write8(ctx, s.wTopMenuItemY, 1);
    gb_write8(ctx, s.wTopMenuItemX, 12);
    gb_write8(ctx, s.wMenuWatchMovingOutOfBounds, 0);
    const int item = (cur >= first && cur < first + n) ? cur - first : 0;
    gb_write8(ctx, s.wCurrentMenuItem, (uint8_t)item);
    gb_write8(ctx, s.wLastMenuItem, (uint8_t)item);
}

/* --- Étapes (routines écrites en WRAM) ---------------------------------- */
void commit(GBContext* ctx, const Ram& r, const Asm& a) {
    if (a.b.size() > 0x48) fprintf(stderr, "[SOLO] Boîtes : étape trop longue (%zu)\n", a.b.size());
    write_wram(ctx, r.step, a.b.data(), a.b.size());
}

void step_ask(GBContext* ctx, const Symbols& s, const Ram& r) {
    const std::vector<uint8_t> t = TextBuilder()
                                       .text("When you change a")
                                       .line("#MON BOX, data")
                                       .cont("will be saved.")
                                       .para("Is that okay?")
                                       .done();
    write_wram(ctx, r.text, t.data(), t.size());
    Asm a;
    a.ld_hl(r.text);
    a.call(s.PrintText);
    a.call(s.YesNoChoice);
    a.ld_a_mem(s.wCurrentMenuItem); /* 0 = OUI */
    a.st_a(r.result);
    a.jp(r.loop);
    commit(ctx, r, a);
}

void step_menu(GBContext* ctx, const Symbols& s, const Ram& r) {
    Asm a;
    a.ld_a(1);
    a.st_a(s.hAutoBGTransferEnabled);
    a.call(s.UpdateSprites);
    a.ld_a_mem(s.hUILayoutFlags); /* curseur sur des lignes simples, comme le jeu */
    a.b.insert(a.b.end(), {0xF6, 0x02}); /* or BIT_DOUBLE_SPACED_MENU */
    a.st_a(s.hUILayoutFlags);
    a.call(s.HandleMenuInput);
    a.st_a(r.result); /* touches appuyées */
    a.ld_a_mem(s.wCurrentMenuItem);
    a.st_a((uint16_t)(r.result + 1));
    a.ld_a_mem(s.hUILayoutFlags);
    a.b.insert(a.b.end(), {0xE6, 0xFD}); /* and ~BIT_DOUBLE_SPACED_MENU */
    a.st_a(s.hUILayoutFlags);
    a.jp(r.loop);
    commit(ctx, r, a);
}

/* Retour au menu du PC (comme un « ret » de ChangeBox). */
void step_end(GBContext* ctx, const Ram& r) {
    Asm a;
    a.jp(g.caller_ret);
    commit(ctx, r, a);
    g.phase = PH_IDLE;
}

}  // namespace

extern "C" GBNativeReplaceResult solo_change_box(GBNativeCall* call, int game) {
    if (game_gen(game) != 1) return gb_native_call_original(call);
    GBContext* ctx = gb_native_context(call);
    if (!ctx->eram || ctx->eram_size < SRAM_SIZE) return gb_native_call_original(call);
    const Symbols& s = symbols(game);
    const Ram r = ram_of(s);
    const uint16_t entry_sp = ctx->sp;
    const uint16_t caller_ret = gb_read16(ctx, (uint16_t)(entry_sp + 4));

    if (caller_ret == r.loop_ret && g.game == game && g.phase != PH_IDLE) {
        const uint8_t res = gb_read8(ctx, r.result), item = gb_read8(ctx, (uint16_t)(r.result + 1));
        if (g.phase == PH_ASK) {
            if (res != 0) {
                step_end(ctx, r);
            } else {
                if (!(gb_read8(ctx, s.wCurrentBoxNum) & BIT_HAS_CHANGED)) init_boxes(ctx, game, s);
                g.page = (gb_read8(ctx, s.wCurrentBoxNum) & 0x7F) >= SRAM_BOXES ? 1 : 0;
                g.phase = PH_MENU;
                draw_menu(ctx, game, s, g.page);
                step_menu(ctx, s, r);
            }
        } else if (res & PAD_B) {
            step_end(ctx, r);
        } else if (res & (PAD_LEFT | PAD_RIGHT)) {
            g.page ^= 1;
            draw_menu(ctx, game, s, g.page);
            step_menu(ctx, s, r);
        } else {
            const int target = g.page * SRAM_BOXES + item;
            if (target < TOTAL_BOXES) switch_box(ctx, game, s, target);
            step_end(ctx, r);
        }
        gb_ret(ctx);
    } else {
        /* le joueur a choisi « CHANGER BOÎTE » dans le PC */
        g_auto = AutoBox(); /* les boîtes vont peut-être changer */
        g = State();
        g.game = game;
        g.caller_ret = caller_ret;
        g.phase = PH_ASK;
        Asm loop;
        loop.callfar(s.ChangeBox, s.Bankswitch);
        loop.jp(r.step);
        write_wram(ctx, r.loop, loop.b.data(), loop.b.size());
        step_ask(ctx, s, r);
        gb_ret(ctx);
        /* Bankswitch restaurera la banque puis « reviendra » dans l'étape */
        gb_write16(ctx, (uint16_t)(entry_sp + 4), r.step);
    }
    gb_tick(ctx, 24);
    return GB_NATIVE_REPLACE_HANDLED;
}

namespace solo {

/* Boîte où passer (0 = BOÎTE 1) si l'équipe et la boîte sont pleines et
 * qu'une autre boîte a de la place, sinon -1. */
int autobox1_target(GBContext* ctx, int game) {
    if (game_gen(game) != 1 || !ctx->eram || ctx->eram_size < SRAM_SIZE) return -1;
    const Symbols& s = symbols(game);
    return auto_needed(ctx, s) ? auto_target(ctx, game, s) : -1;
}

/* Fait le changement ; *from / *to : numéros de boîte (0 = BOÎTE 1). */
bool autobox1_switch(GBContext* ctx, int game, int* from, int* to) {
    const int target = autobox1_target(ctx, game);
    if (target < 0) return false;
    const Symbols& s = symbols(game);
    *from = gb_read8(ctx, s.wCurrentBoxNum) & 0x7F;
    *to = target;
    if (!(gb_read8(ctx, s.wCurrentBoxNum) & BIT_HAS_CHANGED)) init_boxes(ctx, game, s);
    return switch_box(ctx, game, s, target, false);
}

/* La sauvegarde est vide, ou c'est celle de la partie en cours (voir
 * save2_allowed). */
bool save1_allowed(GBContext* ctx, int game) {
    if (game_gen(game) != 1 || !ctx->eram || ctx->eram_size < SRAM_SIZE) return false;
    const Symbols& s = symbols(game);
    const uint8_t* sram = ctx->eram;
    if (sram[SRAM_CHECKSUM] != sram_checksum(sram)) return true; /* pas de sauvegarde */
    const uint8_t* id = sram + SRAM_MAIN_DATA + (s.wPlayerID - s.wMainDataStart);
    return id[0] == gb_read8(ctx, s.wPlayerID) && id[1] == gb_read8(ctx, (uint16_t)(s.wPlayerID + 1));
}

bool save_game1(GBContext* ctx, int game) {
    if (game_gen(game) != 1 || !ctx->eram || ctx->eram_size < SRAM_SIZE) return false;
    return save_game(ctx, symbols(game));
}

}  // namespace solo
