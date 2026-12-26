/* GB Solo Legacy — onglet Library (voir library.h). */
#include "library.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "solo_gen1.h"

namespace solo {

using namespace look;

namespace {
double now() { return (double)SDL_GetTicks64() / 1000.0; }
const char* kGeneration[3] = {"Generation 1", "Generation 2", "Generation 3"};
Id game_id_of(int game) { return make_id("lib.game", game); }

/* touche + effet, en bas de l'écran (PC) */
float hint(float x, float y, const char* key, const char* what, bool draw) {
    const float kw = text_w(kNoteB, key), ww = text_w(kNote, what);
    if (draw) {
        text(kNoteB, x, y, T.ink, key);
        text(kNote, x + kw + 6.0f, y, T.ink2, what);
    }
    return kw + 6.0f + ww;
}
}  // namespace

void Library::set_games(const std::vector<LibraryGame>& games) {
    const int keep = games_.empty() ? -1 : selected();
    games_ = games;
    cur_ = std::min(cur_, std::max(0, (int)games_.size() - 1));
    if (keep >= 0) select(keep);
}

void Library::select(int game) {
    for (int i = 0; i < (int)games_.size(); i++)
        if (games_[i].game == game) cur_ = i;
}

Id Library::play_id() const { return make_id("lib.play"); }

Id Library::shelf_id() const { return games_.empty() ? 0 : game_id_of(selected()); }

void Library::pick(int index) {
    if (index == cur_) return;
    cur_ = index;
    anim_set(make_id("lib.rise"), 0.0f); /* la nouvelle cartouche monte */
}

Library::Action Library::draw(bool syncing, const char* version) {
    Action out = NONE;
    if (games_.empty()) {
        const Page p = page();
        page_title(p.head, "No Game Installed", "Build GB Solo Legacy with at least one of your own ROMs.");
        return out;
    }
    const float hint_h = compact ? 0.0f : 32.0f;
    const float shelf_h = compact ? 104.0f : 182.0f, cart_area = compact ? 66.0f : 104.0f;
    const float shelf_y = H - hint_h - shelf_h;
    /* l'étagère : le bas de l'écran, d'une couleur plus soutenue */
    dl->AddRectFilled(px(0, shelf_y + cart_area), px(W, H), T.floor);

    /* --- la cartouche choisie, en grand --- */
    const LibraryGame& g = games_[cur_];
    const GameArt& ga = art(g.game);
    const bool gba = game_gen(g.game) == 3;
    const float side = std::max(0.0f, (W - 1500.0f) * 0.5f);
    const float x0 = side + (compact ? 60.0f : 56.0f), x1 = W - side - (compact ? 64.0f : 72.0f);
    const float col = compact ? 200.0f : 400.0f, y0 = kBarH(), y1 = shelf_y;
    {
        float k = 1.0f;
        const Id rise = make_id("lib.rise");
        k = anim(rise, 1.0f, 0.35f);
        float cw = compact ? (gba ? 196.0f : 134.0f) : (gba ? 370.0f : 248.0f);
        const float room = y1 - y0 - (compact ? 14.0f : 44.0f);
        if (cart_h(g.game, cw) > room) cw *= room / cart_h(g.game, cw);
        else if (!compact) cw *= std::min(1.25f, std::max(1.0f, room / 416.0f)); /* grande fenêtre */
        const float ch = cart_h(g.game, cw);
        float cx = x1 - col * 0.5f - cw * 0.5f, cy = (y0 + y1 - ch) * 0.5f + (1.0f - k) * 40.0f, a = k;
        if (leaving_) {
            const float t = std::min(1.0f, (float)((now() - leave_t0_) / 0.4));
            cy += t * t * (H - cy);
        }
        cart_shadow(g.game, cx, cy, cw, a);
        cart(g.game, cx, cy, cw, a);
    }
    /* l'étagère passe devant la cartouche qui descend */
    if (leaving_) dl->AddRectFilled(px(0, shelf_y + cart_area), px(W, H), T.floor);

    /* --- état de la partie --- */
    const float tw = x1 - col - (compact ? 20.0f : 32.0f) - x0;
    const Type title = compact ? Type{DISPLAY, 42, 42} : Type{DISPLAY, 76, 76};
    const Type sec = compact ? kFoot : kSec, label = compact ? kTiny : kFoot;
    const Type value = compact ? Type{SEMI, 16, 20} : Type{SEMI, 20, 26};
    const float bh = compact ? 46.0f : 52.0f;
    /* hauteur du bloc, pour le centrer */
    float h = sec.lh + (compact ? 0.0f : 4.0f) + title.lh + (compact ? 4.0f : 12.0f) + sec.lh + bh;
    if (g.has_save) h += compact ? 10.0f + label.lh + value.lh + 12.0f : 26.0f + label.lh + value.lh + 28.0f + 28.0f;
    else h += compact ? 14.0f : 28.0f;
    float y = y0 + (y1 - y0 - h) * 0.5f;
    text(sec, x0, y, T.ink2, ga.platform);
    y += sec.lh + (compact ? 0.0f : 4.0f);
    text(title, x0 - (compact ? 1.0f : 3.0f), y, T.ink, ga.name);
    y += title.lh + (compact ? 4.0f : 12.0f);
    if (g.has_save) {
        char id[16];
        snprintf(id, sizeof(id), "%05u", g.id);
        text_in(sec, {x0, y, tw, sec.lh}, LEFT, T.ink2, g.trainer + ", ID " + id + ". " + g.saved);
        y += sec.lh + (compact ? 10.0f : 26.0f);
        float x = x0;
        char v[48];
        auto stat = [&](const char* name, const std::string& val, float extra) {
            text(label, x, y, T.ink2, name);
            text(value, x, y + label.lh, T.ink, val);
            return std::max(extra, std::max(text_w(label, name), text_w(value, val)));
        };
        const float gap = compact ? 24.0f : 36.0f, below = y + label.lh + value.lh + 6.0f;
        snprintf(v, sizeof(v), "%d:%02d", g.hours, g.minutes);
        x += stat("Play time", v, 0) + gap;
        snprintf(v, sizeof(v), "%d of %d", g.badges, g.badges_total);
        const float bx = x;
        x += stat("Badges", v, compact ? 0.0f : 100.0f) + gap;
        if (!compact)
            for (int i = 0; i < g.badges_total; i++) { /* une pastille par badge */
                const Rect d = {bx + (float)(i % 8) * 13.0f, below + (float)(i / 8) * 13.0f, 9.0f, 9.0f};
                if (i < g.badges) box(d, T.ink, 4.5f);
                else frame(d, T.ink, 4.5f, 1.5f);
            }
        snprintf(v, sizeof(v), "%d of %d", g.dex, g.dex_total);
        const float dx = x;
        x += stat("Pok\xC3\xA9" "dex", v, compact ? 0.0f : 120.0f) + gap;
        if (!compact) {
            const Rect m = {dx, below, 120.0f, 9.0f};
            const float k = std::min(1.0f, (float)g.dex / (float)std::max(1, g.dex_total));
            if (g.dex > 0) box({m.x, m.y, std::max(9.0f, m.w * k), m.h}, T.ink, 4.5f);
            frame(m, T.ink, 4.5f, 1.5f);
        }
        stat("Trades", std::to_string(g.trades), 0);
        y += label.lh + value.lh + (compact ? 12.0f : 28.0f + 28.0f);
    } else {
        text_in(sec, {x0, y, tw, sec.lh}, LEFT, T.ink2,
                g.has_files ? "This save can't be read." : "No save yet. Your adventure starts here.");
        y += sec.lh + (compact ? 14.0f : 28.0f);
    }

    /* --- boutons --- */
    const Id play = play_id(), more = make_id("lib.more");
    const Type bt = compact ? kBodyB : Type{SEMI, 19, 24};
    zone(10, play, make_id("bar.library"), game_id_of(g.game));
    const Rect pr = {x0, y, compact ? 156.0f : 176.0f, bh};
    bool launch = button(play, pr, syncing ? "Syncing\xE2\x80\xA6" : g.has_save ? "Continue" : "New Game", GO, !syncing, I_NONE, bt,
                         compact ? 15.0f : 17.0f);
    float nx = pr.r() + 10.0f;
    if (g.has_files) {
        const Rect mr = {nx, y, bh, bh};
        if (button(more, mr, "", PLAIN, true, I_MORE, kBodyB, compact ? 15.0f : 17.0f))
            menu_open(more, mr, {{"Delete Save\xE2\x80\xA6", I_TRASH, true}}, -1, 260.0f);
        nx = mr.r() + 10.0f;
    }
    int item_ = 0;
    if (menu_pick(more, &item_)) out = DELETE_SAVE;
    if (!g.ready.empty() || !g.deposited.empty()) {
        const std::string s = !g.ready.empty() ? g.ready + " is waiting at the trade counter" : g.deposited + " is ready to trade";
        icon(I_BALL, nx + 19.0f, y + bh * 0.5f, T.ink);
        const Type t = compact ? kFootB : kSecB;
        const Rect r = {nx + 38.0f, y, x0 + tw - nx - 38.0f, bh};
        if (text_w(t, s) <= r.w) {
            text_in(t, r, LEFT, T.ink, s);
        } else { /* deux lignes */
            const float hh = text_wrap(t, r, LEFT, 0, s, false);
            text_wrap(t, {r.x, y + (bh - hh) * 0.5f, r.w, hh}, LEFT, T.ink, s);
        }
    }

    /* --- étagère --- */
    int count[3] = {};
    for (const LibraryGame& e : games_) count[game_gen(e.game) - 1]++;
    float gb_w = compact ? 48.0f : 74.0f, gba_w = compact ? 64.0f : 92.0f, gap = compact ? 6.0f : 12.0f, gen_gap = compact ? 18.0f : 34.0f;
    const float margin = compact ? 52.0f : 32.0f;
    float total = -gen_gap;
    for (int n = 0; n < 3; n++)
        if (count[n]) total += gen_gap + (float)count[n] * (n == 2 ? gba_w : gb_w) + (float)(count[n] - 1) * gap;
    const float fit = std::min(1.0f, (W - 2 * margin) / total); /* fenêtre étroite */
    gb_w *= fit;
    gba_w *= fit;
    gap *= fit;
    gen_gap *= fit;
    float x = (W - total * fit) * 0.5f;
    zone(20, game_id_of(g.game), play);
    const Type name = compact ? kTiny : kFoot, name_on = compact ? kTinyB : kFootB;
    const float name_h = compact ? 20.0f : 24.0f, name_y = shelf_y + cart_area + (compact ? 6.0f : 10.0f);
    int last_gen = 0, next = cur_;
    for (int i = 0; i < (int)games_.size(); i++) {
        const LibraryGame& e = games_[i];
        const int gen = game_gen(e.game);
        const float w = gen == 3 ? gba_w : gb_w;
        if (gen != last_gen) {
            if (last_gen) x += gen_gap - gap;
            if (!compact) text(kNote, x + 2.0f, name_y + name_h + 8.0f, T.ink2, kGeneration[gen - 1]);
            last_gen = gen;
        }
        const Rect r = {x, shelf_y, w, cart_area + (name_y - shelf_y - cart_area) + name_h};
        const Id id = game_id_of(e.game);
        const Hit hit = item(id, r, EAGER | WRAP);
        if (hit.ring && i != cur_) next = i; /* clavier, manette : le jeu suit le focus */
        if (hit.click) {
            const bool twice = last_clicked_ == i && now() - last_click_ < 0.45;
            last_clicked_ = i;
            last_click_ = now();
            if (i == cur_ && (hit.key || twice)) launch = true;
            next = i;
        }
        const bool on = i == cur_;
        const float up = anim(id, on ? 1.0f : hit.hover ? 0.25f : 0.0f) * (compact ? 8.0f : 14.0f), ch = cart_h(e.game, w);
        cart(e.game, x, shelf_y + cart_area - ch - up, w);
        const std::string label_ = art(e.game).name;
        const float nw = std::min(w + gap, std::max(w, text_w(name_on, label_) + 10.0f));
        const Rect nr = {x + (w - nw) * 0.5f, name_y, nw, name_h};
        if (on) box(nr, T.ink, compact ? 8.0f : 9.0f);
        text_in(on ? name_on : name, nr, CENTER, on ? (T.dark ? IM_COL32(20, 20, 22, 255) : IM_COL32_WHITE) : T.ink, label_);
        if (!e.ready.empty()) badge(x + w + 5.0f, shelf_y + cart_area - ch - up + 4.0f, 1);
        if (hit.ring) ring({x, shelf_y + cart_area - ch - up, w, ch + up + name_y - shelf_y - cart_area + name_h}, 10.0f);
        x += w + gap;
    }
    if (next != cur_ && !leaving_) pick(next);

    /* --- touches (PC) --- */
    if (!compact) {
        const bool p = pad_mode();
        const char* keys[3][2] = {{p ? "D-pad" : "\xE2\x86\x90 \xE2\x86\x92", "Choose a game"},
                                  {p ? "B" : "Enter", g.has_save ? "Continue" : "Play"},
                                  {p ? "LB / RB" : "Q / E", "Change tab"}};
        float w = 2 * 26.0f;
        for (auto& k : keys) w += hint(0, 0, k[0], k[1], false);
        float hx = (W - w) * 0.5f;
        const float hy = H - 14.0f - 18.0f;
        for (auto& k : keys) hx += hint(hx, hy, k[0], k[1], true) + 26.0f;
        text_in(kNote, {W - 32.0f - 120.0f, hy, 120.0f, 18.0f}, RIGHT, T.ink2, version);
    }

    /* --- lancement : la cartouche descend, puis le jeu démarre --- */
    if (launch && !syncing && !leaving_) {
        leaving_ = true;
        leave_t0_ = now();
    }
    if (leaving_) {
        wake();
        if (reduced_motion() || now() - leave_t0_ > 0.42) {
            leaving_ = false;
            out = PLAY;
        }
    }
    return out;
}

}  // namespace solo
