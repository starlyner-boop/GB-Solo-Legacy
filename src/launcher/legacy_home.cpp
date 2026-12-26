/* GB Solo Legacy — onglet « Boxes » (voir legacy_home.h). */
#include "legacy_home.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "mon_icons.h"
#include "solo_gen3.h"

namespace solo {

using namespace look;

namespace {
constexpr size_t kUndoSteps = 20;

home::Source& source_of(home::Manager& m, int g) { return g == home::SRC_HOME ? m.home() : m.game(g); }

std::string source_name(int g) { return g == home::SRC_HOME ? "Storage" : art(g).name; }

/* « PARTY », « BOX 3 » -> « Party », « Box 3 » ; les noms donnés par le joueur ne changent pas. */
std::string box_name(const home::Box& b) {
    if (b.name == "PARTY") return "Party";
    if (b.name.rfind("BOX ", 0) == 0) return "Box " + b.name.substr(4);
    return printable(b.name);
}

std::string box_title(const home::Box& b) {
    int used = 0;
    for (const home::Slot& s : b.slots) used += s.used;
    return box_name(b) + " (" + std::to_string(used) + "/" + std::to_string(b.slots.size()) + ")";
}

/* Les messages du gestionnaire commencent par une minuscule. */
std::string sentence(std::string s) {
    if (!s.empty()) s[0] = (char)toupper((unsigned char)s[0]);
    return s;
}

Id cell_id(int panel, int slot) { return make_id("box.cell", panel * 100 + slot); }
}  // namespace

void LegacyHome::open(const GameInfo games[GAME_COUNT], int game) {
    RomSet roms;
    for (int g = 0; g < GAME_COUNT; g++) {
        roms.rom[g] = games[g].available ? games[g].rom : nullptr;
        roms.size[g] = games[g].rom_size;
    }
    mgr_ = std::make_unique<home::Manager>(roms);
    sources_.assign(1, home::SRC_HOME);
    for (int g = 0; g < GAME_COUNT; g++)
        if (games[g].available && mgr_->game(g).error.empty()) sources_.push_back(g);
    /* à gauche une sauvegarde, à droite le stockage */
    src_[0] = sources_.size() > 1 ? sources_[1] : home::SRC_HOME;
    for (int g : sources_)
        if (g != home::SRC_HOME && g == game) src_[0] = g;
    src_[1] = home::SRC_HOME;
    box_[0] = box_[1] = 0;
    panel_ = 0;
    in_panel_ = false;
    held_ = Held();
    shown_ = home::Slot();
    undo_.clear();
    details_ = moving_box_ = false;
    changed_ = false;
    const home::Source& h = mgr_->home();
    if (!h.error.empty()) toast("Storage boxes: " + h.error, false);
}

bool LegacyHome::request_leave() {
    held_ = Held();
    if (!mgr_ || !mgr_->dirty()) return true;
    if (!leave_.active())
        leave_.open("Save your changes?", "The Pok\xC3\xA9mon you moved will be written to your saves.", "Save", GO, "", "Don\xE2\x80\x99t Save");
    return false;
}

Id LegacyHome::first_id() const { return cell_id(0, 0); }

bool LegacyHome::drop() {
    if (!held_.on) return false;
    held_ = Held();
    return true;
}

const home::Slot* LegacyHome::held_slot() {
    if (!held_.on) return nullptr;
    const home::Source& s = source_of(*mgr_, held_.game);
    if (held_.box >= (int)s.boxes.size() || held_.slot >= (int)s.boxes[held_.box].slots.size()) return nullptr;
    const home::Slot& sl = s.boxes[held_.box].slots[held_.slot];
    return sl.used ? &sl : nullptr;
}

void LegacyHome::cycle_source(int panel, int dir) {
    int i = 0;
    for (int k = 0; k < (int)sources_.size(); k++)
        if (sources_[k] == src_[panel]) i = k;
    const int n = (int)sources_.size();
    src_[panel] = sources_[(i + dir + n) % n];
    box_[panel] = 0;
}

void LegacyHome::cycle_box(int panel, int dir) {
    const int n = (int)source_of(*mgr_, src_[panel]).boxes.size();
    if (n > 0) box_[panel] = (box_[panel] + dir + n) % n;
}

void LegacyHome::remember(int a, int b) {
    if (undo_.size() >= kUndoSteps) undo_.erase(undo_.begin());
    Undo u;
    u.count = a == b ? 1 : 2;
    u.game[0] = a;
    u.game[1] = b;
    u.src[0] = source_of(*mgr_, a);
    if (u.count == 2) u.src[1] = source_of(*mgr_, b);
    undo_.push_back(std::move(u));
}

void LegacyHome::undo() {
    if (undo_.empty()) return;
    Undo& u = undo_.back();
    for (int i = 0; i < u.count; i++) source_of(*mgr_, u.game[i]) = std::move(u.src[i]);
    undo_.pop_back();
    held_ = Held();
}

void LegacyHome::act(int panel, int slot) {
    home::Source& s = source_of(*mgr_, src_[panel]);
    if (box_[panel] >= (int)s.boxes.size()) return;
    const home::Box& b = s.boxes[box_[panel]];
    if (!held_.on) {
        if (slot < (int)b.slots.size() && b.slots[slot].used) held_ = {true, src_[panel], box_[panel], slot};
        return;
    }
    if (held_.game == src_[panel] && held_.box == box_[panel] && held_.slot == slot) { /* reposé au même endroit */
        held_ = Held();
        return;
    }
    remember(held_.game, src_[panel]);
    std::string msg;
    if (!mgr_->move(held_.game, held_.box, held_.slot, src_[panel], box_[panel], slot, &msg)) {
        undo_.pop_back();
        toast(sentence(printable(msg)) + ".", false);
    }
    held_ = Held();
}

void LegacyHome::save_now() {
    std::string err;
    if (mgr_->save(&err)) {
        toast("Saved");
        undo_.clear();
        changed_ = true;
    } else {
        toast(sentence(err), false);
    }
}

/* ------------------------------------------------------------------------ */
/* Dessin                                                                    */
/* ------------------------------------------------------------------------ */
void LegacyHome::panel(int p, const Rect& r) {
    home::Manager& m = *mgr_;
    box(r, T.cell, compact ? 18.0f : 22.0f);
    const Rect in = compact ? Rect{r.x + 10.0f, r.y + 6.0f, r.w - 20.0f, r.h - 16.0f} : r.in(14.0f, 14.0f);
    const float hh = compact ? 40.0f : 44.0f, gap = compact ? 4.0f : 6.0f;
    auto touched = [&](Id id) {
        if (!has_focus(id)) return;
        panel_ = p;
        in_panel_ = true;
    };

    /* en-tête : boîte précédente, sauvegarde, boîte, boîte suivante */
    zone(20);
    const Id b_prev = make_id("box.prev", p), b_next = make_id("box.next", p), b_src = make_id("box.src", p), b_box = make_id("box.box", p);
    const float inner = in.w - 2 * (hh + gap) - gap, sw = floorf(inner * 0.45f);
    const Type ht = compact ? kFootB : kSecB;
    if (button(b_prev, {in.x, in.y, hh, hh}, "", CLEAR, true, I_PREV)) cycle_box(p, -1);
    {
        std::vector<std::string> names;
        int cur = 0;
        for (int k = 0; k < (int)sources_.size(); k++) {
            names.push_back(source_name(sources_[k]));
            if (sources_[k] == src_[p]) cur = k;
        }
        if (look::select(b_src, {in.x + hh + gap, in.y, sw, hh}, names, &cur, ht)) {
            src_[p] = sources_[cur];
            box_[p] = 0;
        }
    }
    home::Source& s = source_of(m, src_[p]);
    if (box_[p] >= (int)s.boxes.size()) box_[p] = 0;
    {
        std::vector<std::string> names;
        for (const home::Box& b : s.boxes) names.push_back(box_title(b));
        look::select(b_box, {in.x + hh + gap + sw + gap, in.y, inner - sw, hh}, names, &box_[p], ht);
    }
    if (button(b_next, {in.r() - hh, in.y, hh, hh}, "", CLEAR, true, I_NEXT)) cycle_box(p, 1);
    for (Id id : {b_prev, b_src, b_box, b_next}) touched(id);

    if (!s.error.empty() || s.boxes.empty()) {
        text_wrap(kSec, {in.x + 12.0f, in.y + hh + 24.0f, in.w - 24.0f, 0}, CENTER, T.ink2,
                  s.error.empty() ? "This save has no box." : sentence(s.error) + ".");
        return;
    }

    /* grille : toujours 6 colonnes, cases de même taille pour toutes les boîtes */
    zone(21 + p);
    const home::Box& b = s.boxes[box_[p]];
    const float gy = in.y + hh + (compact ? 4.0f : 12.0f);
    const float cw = (in.w - 5 * gap) / 6.0f, ch = (in.b() - gy - 4 * gap) / 5.0f, round = compact ? 10.0f : 12.0f;
    int clicked = -1;
    for (int i = 0; i < (int)b.slots.size() && i < 30; i++) {
        const Rect c = {in.x + (float)(i % 6) * (cw + gap), gy + (float)(i / 6) * (ch + gap), cw, ch};
        const home::Slot& sl = b.slots[i];
        const Id id = cell_id(p, i);
        const Hit hit = item(id, c);
        const bool held = held_.on && held_.game == src_[p] && held_.box == box_[p] && held_.slot == i;
        touched(id);
        box(c, sl.used ? T.fill : fade(T.fill, 0.55f), round);
        if (hit.hover || hit.down) box(c, fade(T.ink, hit.down ? 0.12f : 0.07f), round);
        if (sl.used) {
            if ((hit.hover || hit.ring || hit.click) && !held_.on) shown_ = sl;
            if (!mon_icons::draw(sl, c, held ? 0.55f : 1.0f)) { /* pas de ROM GBA : le nom */
                std::string label = printable(home::mon_label(sl, m.roms())), lv;
                const size_t cut = label.find("  Lv");
                if (cut != std::string::npos) {
                    lv = "Lv " + label.substr(cut + 4);
                    label.resize(cut);
                }
                text_in(kTiny, {c.x + 2.0f, c.cy() - 16.0f, c.w - 4.0f, 16.0f}, CENTER, T.ink, label);
                text_in(kTiny, {c.x + 2.0f, c.cy(), c.w - 4.0f, 16.0f}, CENTER, T.ink2, lv);
            }
            if (home::mon_shiny(sl)) icon(I_SPARK, c.r() - (compact ? 9.0f : 11.0f), c.y + (compact ? 9.0f : 11.0f), T.ink, compact ? 11.0f : 13.0f);
        } else if (held_.on && (hit.hover || hit.ring)) { /* aperçu : où il sera posé */
            if (const home::Slot* h = held_slot()) mon_icons::draw(*h, c, 0.45f);
        }
        if (held) frame(c, T.ink, round, 3.0f);
        if (hit.ring) ring(c, round);
        if (hit.click) clicked = i;
    }
    if (clicked >= 0) act(p, clicked);
}

/* Fiche d'un Pokémon, comme l'écran de résumé des jeux. */
void LegacyHome::info(const Rect& r, const home::Slot& s) {
    home::MonInfo mi;
    if (!home::mon_info(s, mgr_->roms(), &mi)) return;
    const Rect pic = {r.x, r.y, r.h < 110.0f ? r.h : 128.0f, r.h < 110.0f ? r.h : 128.0f};
    box(pic, T.fill, 14.0f);
    if (!mon_icons::draw_front(s, pic.in(2.0f, 2.0f))) mon_icons::draw(s, pic.in(12.0f, 12.0f));
    const float x = pic.r() + 18.0f, lh = 21.0f, w = r.r() - x;
    const float c1 = w * 0.36f, c2 = w * 0.30f, c3 = w - c1 - c2;
    auto pair = [&](float px_, float y, float pw, const char* name, const std::string& v) {
        text(kFoot, px_, y, T.ink2, name);
        text_in(kFootB, {px_ + 92.0f, y, pw - 100.0f, 19.0f}, LEFT, T.ink, v);
    };
    /* identité */
    std::string head = printable(mi.species);
    float y = r.y;
    text(kBodyB, x, y, T.ink, head);
    float hx = x + text_w(kBodyB, head) + 10.0f;
    std::string lv = mi.egg ? "" : "Level " + std::to_string(mi.level) + (mi.gender == 0 ? ", male" : mi.gender == 1 ? ", female" : "");
    text(kSec, hx, y + 1.0f, T.ink2, lv);
    hx += text_w(kSec, lv) + 12.0f;
    if (mi.shiny) {
        icon(I_SPARK, hx + 7.0f, y + 11.0f, T.ink, 15.0f);
        text(kSecB, hx + 18.0f, y + 1.0f, T.ink, "Shiny");
    }
    y += 26.0f;
    char id[16];
    snprintf(id, sizeof(id), "%05u", mi.id);
    if (mi.egg) {
        text(kFoot, x, y, T.ink2, "It will hatch in its game.");
        return;
    }
    if (mi.nick != mi.species) pair(x, y, c1, "Nickname", printable(mi.nick)), y += lh;
    pair(x, y, c1, "Trainer", printable(mi.ot) + ", ID " + id);
    y += lh;
    pair(x, y, c1, "From", "Generation " + std::to_string(mi.gen) +
                               (s.fmt_game >= 0 ? std::string(", ") + art(s.fmt_game).name : std::string()));
    /* talent, nature, expérience */
    y = r.y + 2.0f;
    const float x2 = x + c1;
    if (!mi.ability.empty()) pair(x2, y, c2, "Ability", mi.ability), y += lh;
    if (!mi.nature.empty()) pair(x2, y, c2, "Nature", mi.nature), y += lh;
    pair(x2, y, c2, "Exp. points", std::to_string(mi.exp));
    y += lh;
    if (mi.level < 100) pair(x2, y, c2, "Next level", std::to_string(mi.next));
    /* statistiques, sur deux colonnes */
    const float x3 = x2 + c2, half = c3 * 0.5f;
    auto stat = [&](int col, int row, const char* name, int v) {
        text(kFoot, x3 + half * (float)col, r.y + 2.0f + lh * (float)row, T.ink2, name);
        text(kFootB, x3 + half * (float)col + 62.0f, r.y + 2.0f + lh * (float)row, T.ink, std::to_string(v));
    };
    stat(0, 0, "HP", mi.max_hp);
    stat(0, 1, "Attack", mi.atk);
    stat(0, 2, "Defense", mi.def);
    if (mi.one_special) {
        stat(1, 0, "Special", mi.spa);
        stat(1, 1, "Speed", mi.spe);
    } else {
        stat(1, 0, "Sp. Atk", mi.spa);
        stat(1, 1, "Sp. Def", mi.spd);
        stat(1, 2, "Speed", mi.spe);
    }
}

bool LegacyHome::draw() {
    if (!mgr_) return false;
    home::Manager& m = *mgr_;
    const bool windows = leave_.active() || moving_box_ || details_;

    /* raccourcis : boîte (Q/E, LB/RB) et sauvegarde (Z/C, LT/RT, Y) du panneau,
     * boîte entière (R, X) */
    if (!windows && top()) {
        if (in_panel_ && (nav.page_prev || nav.page_next)) {
            cycle_box(panel_, nav.page_next ? 1 : -1);
            nav.page_prev = nav.page_next = false;
        }
        if (nav.swap_source || nav.source_next) cycle_source(panel_, 1);
        if (nav.source_prev) cycle_source(panel_, -1);
    }
    bool open_move = !windows && top() && nav.whole_box;
    in_panel_ = false;

    /* --- titre et boutons --- */
    const Page p = page();
    const Type bt = compact ? kSecB : kBodyB;
    const float bpad = compact ? 14.0f : 20.0f;
    const home::Slot* held = held_slot();
    if (!held) held_ = Held();
    if (held) shown_ = *held;
    float bx = p.head.r();
    auto action = [&](const char* id, const char* label, Kind k, bool on) {
        const float w = button_w(label, I_NONE, bt, bpad);
        bx -= w;
        const bool hit = button(make_id(id), {bx, p.head.y + (p.head.h - 44.0f) * 0.5f, w, 44.0f}, label, k, on, I_NONE, bt);
        bx -= compact ? 8.0f : 12.0f;
        return hit;
    };
    zone(10);
    if (action("box.save", "Save Changes", GO, m.dirty())) save_now();
    if (action("box.move", "Move Box\xE2\x80\xA6", PLAIN, true)) open_move = true;
    if (compact && action("box.details", "Details", PLAIN, shown_.used)) details_ = true;
    if (!undo_.empty() && action("box.undo", "Undo", PLAIN, true)) {
        undo();
        held = nullptr;
    }
    const Rect tr = {p.head.x, p.head.y, bx - p.head.x, p.head.h};
    home::MonInfo mi;
    if (held && home::mon_info(*held, m.roms(), &mi)) {
        const std::string t = printable(mi.species) + (mi.egg ? "" : ", level " + std::to_string(mi.level));
        const char* s = "Choose an empty space to drop it.";
        if (compact) {
            text_in(kBodyB, {tr.x, tr.y, tr.w, 22.0f}, LEFT, T.ink, t);
            text_in(kNote, {tr.x, tr.y + 23.0f, tr.w, 18.0f}, LEFT, T.ink2, s);
        } else {
            page_title(tr, t, s);
        }
    } else {
        page_title(tr, "Legacy Home", "Move Pok\xC3\xA9mon between your saves and 100 storage boxes.");
    }

    /* --- panneaux --- */
    const float card_h = compact ? 0.0f : 118.0f, gap = compact ? 12.0f : 20.0f;
    const float ph = p.body.h - (card_h > 0.0f ? card_h + 14.0f : 0.0f), pw = (p.body.w - gap) * 0.5f;
    panel(0, {p.body.x, p.body.y, pw, ph});
    panel(1, {p.body.x + pw + gap, p.body.y, pw, ph});

    /* --- fiche --- */
    if (card_h > 0.0f) {
        const Rect card = {p.body.x, p.body.b() - card_h, p.body.w, card_h};
        box(card, T.cell, 22.0f);
        if (shown_.used) info(card.in(14.0f, 12.0f), shown_);
        else
            text_in(kSec, card.in(20.0f, 0), LEFT, T.ink2,
                    "Pick a Pok\xC3\xA9mon to see its details. Moves follow the trade rules between generations.");
    }

    /* --- fenêtres --- */
    if (open_move && !held_.on) {
        mb_panel_ = panel_;
        mb_dst_ = 0;
        for (int k = 0; k < (int)sources_.size(); k++)
            if (sources_[k] == src_[1 - panel_]) mb_dst_ = k;
        mb_box_ = box_[1 - panel_];
        moving_box_ = true;
        wake();
    }
    if (moving_box_ && move_box_window()) moving_box_ = false;
    if (details_) {
        layer_begin("details");
        const float w = std::min(W - 40.0f, 780.0f), h = 16.0f + 128.0f + 14.0f + 44.0f + 16.0f;
        const Rect r = {(W - w) * 0.5f, (H - h) * 0.5f, w, h};
        box({0, 0, W, H}, T.veil, 0.0f);
        shadow(r, 26.0f, 46.0f, 16.0f, 0.4f);
        box(r, T.solid, 26.0f);
        if (T.dark) frame(r, T.line, 26.0f, 0.5f);
        info({r.x + 16.0f, r.y + 16.0f, r.w - 32.0f, 128.0f}, shown_);
        zone(1);
        const Id close = make_id("details.close");
        default_focus(close);
        if (button(close, {r.r() - 16.0f - 120.0f, r.b() - 16.0f - 44.0f, 120.0f, 44.0f}, "Close") || take_back()) details_ = false;
        layer_end();
    }
    if (leave_.active()) {
        const Dialog::Result a = leave_.draw();
        if (a == Dialog::OTHER) {
            m.discard();
            undo_.clear();
            return true;
        }
        if (a == Dialog::CONFIRMED) {
            save_now();
            return !m.dirty();
        }
    }
    return false;
}

/* Déplacer une boîte entière : destination, puis Move. */
bool LegacyHome::move_box_window() {
    home::Manager& m = *mgr_;
    bool closed = false;
    layer_begin("move box");
    const float pad = compact ? 18.0f : 22.0f, w = std::min(W - 40.0f, 440.0f), in = w - 2 * pad;
    const home::Source& from = source_of(m, src_[mb_panel_]);
    const std::string from_name = source_name(src_[mb_panel_]) + ", " +
                                  (box_[mb_panel_] < (int)from.boxes.size() ? box_title(from.boxes[box_[mb_panel_]]) : "no box");
    const float h = pad + 25.0f + 4.0f + 20.0f + 14.0f + 44.0f + 10.0f + 44.0f + 18.0f + 44.0f + pad;
    const Rect r = {(W - w) * 0.5f, (H - h) * 0.5f, w, h};
    box({0, 0, W, H}, T.veil, 0.0f);
    shadow(r, 26.0f, 46.0f, 16.0f, 0.4f);
    box(r, T.solid, 26.0f);
    if (T.dark) frame(r, T.line, 26.0f, 0.5f);
    float y = r.y + pad;
    const float x = r.x + pad;
    text_in(kHead, {x, y, in, 25.0f}, LEFT, T.ink, "Move a Whole Box");
    y += 29.0f;
    text_in(kSec, {x, y, in, 20.0f}, LEFT, T.ink2, "From " + from_name + " to:");
    y += 34.0f;
    zone(1);
    std::vector<std::string> names;
    for (int g : sources_) names.push_back(source_name(g));
    const Id b_src = make_id("mb.src");
    default_focus(b_src);
    if (look::select(b_src, {x, y, in, 44.0f}, names, &mb_dst_)) mb_box_ = 0;
    y += 54.0f;
    const home::Source& to = source_of(m, sources_[mb_dst_]);
    if (mb_box_ >= (int)to.boxes.size()) mb_box_ = 0;
    names.clear();
    for (const home::Box& b : to.boxes) names.push_back(box_title(b));
    look::select(make_id("mb.box"), {x, y, in, 44.0f}, names, &mb_box_);
    y += 62.0f;
    const float bw = (in - 10.0f) * 0.5f;
    if (button(make_id("mb.no"), {x, y, bw, 44.0f}, "Cancel") || take_back()) closed = true;
    const bool same = sources_[mb_dst_] == src_[mb_panel_] && mb_box_ == box_[mb_panel_];
    if (button(make_id("mb.ok"), {x + bw + 10.0f, y, bw, 44.0f}, "Move", GO, !same && !to.boxes.empty())) {
        remember(src_[mb_panel_], sources_[mb_dst_]);
        int moved = 0;
        std::string msg;
        const bool ok = m.move_box(src_[mb_panel_], box_[mb_panel_], sources_[mb_dst_], mb_box_, &moved, &msg);
        if (moved == 0) {
            undo_.pop_back();
            const std::string none = "0 moved, then stopped: ";
            if (msg.rfind(none, 0) == 0) msg = msg.substr(none.size()) + ". Nothing moved";
        }
        toast(sentence(printable(msg)) + ".", ok && moved > 0 && msg.find("stopped") == std::string::npos);
        /* l'autre panneau montre la destination */
        src_[1 - mb_panel_] = sources_[mb_dst_];
        box_[1 - mb_panel_] = mb_box_;
        closed = true;
    }
    menu_draw();
    layer_end();
    return closed;
}

}  // namespace solo
