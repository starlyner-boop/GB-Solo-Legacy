#include "exchange_room.h"

#include "mon_icons.h"
#include "solo_convert.h"
#include "solo_gen3.h"
#include "solo_store.h"

#include <string.h>

#include <algorithm>
#include <vector>

namespace solo {

using namespace look;

static Store g_store;

void ExchangeRoom::reload() {
    store_load(&g_store);
    store_recover(&g_store);
}

void ExchangeRoom::open() {
    picked_[0] = picked_[1] = -1;
    changed_ = false;
    scroll_ = Scroll();
    reload();
}

bool ExchangeRoom::clear_pick() {
    if (picked_[0] < 0) return false;
    picked_[0] = picked_[1] = -1;
    return true;
}

Id ExchangeRoom::first_id() const {
    for (int g = 0; g < GAME_COUNT; g++)
        if (g_store.rec[g].state == REC_DEPOSITED) return make_id("ex.row", g);
    return 0;
}

bool ExchangeRoom::commit_trade(int a, int b, const RomSet& roms, std::string* error, TradeAnimRequest* anim) {
    reload(); /* relit le fichier : il fait foi */
    Record& ra = g_store.rec[a];
    Record& rb = g_store.rec[b];
    if (ra.state != REC_DEPOSITED || rb.state != REC_DEPOSITED) {
        *error = "One of the two Pok\xC3\xA9mon is no longer available.";
        return false;
    }
    Mon for_a, for_b; /* chaque Pokémon au format du jeu qui le reçoit */
    std::string why;
    if (!convert_mon(rb.mon, b, a, roms, &for_a, &why) || !convert_mon(ra.mon, a, b, roms, &for_b, &why)) {
        *error = "Trade not possible: " + why + ".";
        return false;
    }
    Store next = g_store;
    Record& na = next.rec[a];
    Record& nb = next.rec[b];
    na.state = REC_TRADED;
    na.recv = for_a;
    na.recv_from = b;
    memcpy(na.recv_trainer, rb.trainer, NAME_LENGTH);
    nb.state = REC_TRADED;
    nb.recv = for_b;
    nb.recv_from = a;
    memcpy(nb.recv_trainer, ra.trainer, NAME_LENGTH);
    next.trades[a]++;
    next.trades[b]++;
    if (!store_save(next)) {
        *error = "Could not save the trade (saves folder).";
        return false;
    }
    g_store = next;
    /* Évolutions par échange, montrées dans le jeu de A après l'animation :
     * le Pokémon de B arrive tel quel puis évolue ; celui de A (évolué chez B)
     * est ramené au format de A s'il y existe. */
    *anim = TradeAnimRequest();
    if (game_gen(a) != 3 && game_gen(b) != 3) {
        Mon pre_a, pre_b, back;
        std::string w;
        if (convert_mon(rb.mon, b, a, roms, &pre_a, &w, false)) {
            anim->right_species = (uint8_t)pre_a.species();
            if (pre_a.species() != for_a.species()) {
                anim->evo[0].from = (uint8_t)pre_a.species();
                anim->evo[0].to = (uint8_t)for_a.species();
                memcpy(anim->evo[0].nick, pre_a.nick, NAME_LENGTH);
            }
        }
        if (convert_mon(ra.mon, a, b, roms, &pre_b, &w, false) && pre_b.species() != for_b.species() &&
            convert_mon(for_b, b, a, roms, &back, &w, false)) {
            anim->evo[1].from = (uint8_t)ra.mon.species();
            anim->evo[1].to = (uint8_t)back.species();
            memcpy(anim->evo[1].nick, ra.mon.nick, NAME_LENGTH);
        }
    }
    return true;
}

/* Surnom, ou nom de l'espèce. */
static std::string mon_name(const Mon& m) { return m.gen == 3 ? decode3(m.data + 8, 10) : decode(m.nick, NAME_LENGTH); }

/* Espèce, si le surnom ne la donne pas déjà. */
static std::string mon_species(const GameInfo& gi, int game, const Mon& m) {
    if (!gi.available || !gi.rom) return "";
    if (m.gen == 3) {
        Mon3 n;
        const Gen3Rom* r = gen3_rom(game, gi.rom, gi.rom_size);
        if (!r || !mon3_unpack(m.data, &n)) return "";
        return n.egg() ? "Egg" : species3_name(gi.rom, gi.rom_size, *r, n.species());
    }
    return species_name(game, gi.rom, gi.rom_size, (uint8_t)m.species());
}

/* Échange confirmé : écrit la fiche, puis prépare l'animation (Gen 1 / 2). */
void ExchangeRoom::trade(int a, int b, const RomSet& roms, ExchangeRoomAction* action) {
    std::string error;
    TradeAnimRequest evo;
    if (!commit_trade(a, b, roms, &error, &evo)) {
        toast(error, false);
        return;
    }
    changed_ = action->traded = true;
    if (game_gen(a) == 3 || game_gen(b) == 3) {
        /* pas d'animation pour la 3e génération : le Pokémon attend au comptoir */
        toast("Trade complete. Collect each Pok\xC3\xA9mon at the trade counter in its game.");
        return;
    }
    action->start_animation = true;
    action->anim_game = a;
    /* L'animation se joue dans le jeu de A : les deux Pokémon doivent être au
     * format de A (le sien, et celui de B converti). */
    const Mon& ma = g_store.rec[a].mon;
    const Mon& mb = g_store.rec[a].recv;
    action->anim.left_species = ma.species();
    action->anim.right_species = evo.right_species ? evo.right_species : (uint8_t)mb.species();
    action->anim.evo[0] = evo.evo[0];
    action->anim.evo[1] = evo.evo[1];
    memcpy(action->anim.left_trainer, g_store.rec[a].trainer, NAME_LENGTH);
    memcpy(action->anim.right_trainer, g_store.rec[b].trainer, NAME_LENGTH);
    memcpy(action->anim.left_ot, ma.ot, NAME_LENGTH);
    memcpy(action->anim.right_ot, mb.ot, NAME_LENGTH);
    memcpy(action->anim.left_otid, ma.otid(), 2);
    memcpy(action->anim.right_otid, mb.otid(), 2);
    if (ma.gen == 2) memcpy(action->anim.left_dvs, ma.data + MON2_DVS, 2);
    if (mb.gen == 2) memcpy(action->anim.right_dvs, mb.data + MON2_DVS, 2);
}

ExchangeRoomAction ExchangeRoom::draw(const GameInfo games[GAME_COUNT]) {
    ExchangeRoomAction action;
    RomSet roms;
    for (int g = 0; g < GAME_COUNT; g++) {
        roms.rom[g] = games[g].available ? games[g].rom : nullptr;
        roms.size[g] = games[g].rom_size;
    }
    const Page p = page();
    page_title(p.head, "Exchange Room", "Trade Pok\xC3\xA9mon you left with a trade receptionist.");

    std::vector<int> waiting, ready;
    for (int g = 0; g < GAME_COUNT; g++) {
        if (g_store.rec[g].state == REC_DEPOSITED) waiting.push_back(g);
        if (g_store.rec[g].state == REC_TRADED) ready.push_back(g);
    }

    /* --- à gauche : Pokémon laissés au comptoir, puis ceux à récupérer --- */
    const float lw = compact ? 300.0f : 380.0f, gap = compact ? 12.0f : 20.0f;
    const Rect list = {p.body.x, p.body.y, lw, p.body.h};
    const Type foot = compact ? kNote : kFoot;
    const std::string help = waiting.empty()
                                 ? "Nothing is waiting. Talk to the trade receptionist in any game to leave a Pok\xC3\xA9mon here."
                                 : "To add one, talk to the trade receptionist in any game.";
    const float rh = row_h() + (compact ? 2.0f : 8.0f), pad = 16.0f;
    const float help_h = text_wrap(foot, {0, 0, lw - 2 * pad, 0}, LEFT, 0, help, false);
    float total = (float)waiting.size() * rh + 8.0f + help_h + 18.0f;
    if (!ready.empty()) total += 18.0f + 10.0f + (float)ready.size() * rh;
    zone(10);
    float y = scroll_begin(scroll_, list, total, 8.0f);
    auto card = [&](const std::vector<int>& rows, bool collect) {
        if (rows.empty()) return;
        box({list.x, y, lw, rh * (float)rows.size()}, T.cell, compact ? 18.0f : 22.0f);
        for (size_t i = 0; i < rows.size(); i++, y += rh) {
            const int g = rows[i];
            const Record& rec = g_store.rec[g];
            const Mon& m = collect ? rec.recv : rec.mon;
            const Rect r = {list.x, y, lw, rh};
            const bool on = !collect && (picked_[0] == g || picked_[1] == g);
            const Id id = make_id(collect ? "ex.ready" : "ex.row", g);
            Hit hit;
            if (!collect) hit = item(id, r);
            row_bg(r, hit, on, i == 0);
            const bool pic = mon_icons::draw(mon_icons::slot_of(g, m), {r.x + 12.0f, r.cy() - 20.0f, 40.0f, 40.0f});
            const float tx = r.x + (pic ? 62.0f : pad), tw = r.r() - tx - (on ? 84.0f : pad);
            const std::string sub = collect ? std::string("Collect it in ") + art(g).name
                                            : "Level " + std::to_string(m.level()) + ", " + art(g).name;
            row_text({tx, r.y, tw, r.h}, printable(mon_name(m)), sub, T.ink, on);
            if (on) {
                icon(I_CHECK, r.r() - 72.0f, r.cy(), T.ink, 18.0f);
                text_in(kFootB, {r.r() - 60.0f, r.y, 46.0f, r.h}, LEFT, T.ink, "Picked");
            }
            if (hit.click) {
                if (picked_[0] == g) {
                    picked_[0] = picked_[1];
                    picked_[1] = -1;
                } else if (picked_[1] == g) {
                    picked_[1] = -1;
                } else if (picked_[0] < 0) {
                    picked_[0] = g;
                } else {
                    if (picked_[1] >= 0) picked_[0] = picked_[1]; /* un 3e choix remplace le plus ancien */
                    picked_[1] = g;
                }
            }
        }
    };
    card(waiting, false);
    y += 8.0f;
    text_wrap(foot, {list.x + pad, y, lw - 2 * pad, help_h}, LEFT, T.ink2, help);
    y += help_h + 18.0f;
    if (!ready.empty()) {
        text(kNoteB, list.x + pad, y - 6.0f, T.ink2, "Ready to collect");
        y += 18.0f + 4.0f;
        card(ready, true);
    }
    scroll_end();

    /* --- à droite : les deux Pokémon choisis --- */
    const int a = picked_[0], b = picked_[1];
    const Rect area = {list.r() + gap, p.body.y, p.body.r() - list.r() - gap, p.body.h};
    const float slot_h = compact ? 158.0f : 300.0f, mid = compact ? 36.0f : 64.0f, mgap = compact ? 8.0f : 12.0f;
    const float msg_h = compact ? 34.0f : 40.0f, btn_h = compact ? 44.0f : 52.0f;
    const float block = slot_h + (compact ? 8.0f : 24.0f) + btn_h + (compact ? 6.0f : 12.0f) + msg_h;
    float sy = area.y + std::max(0.0f, (area.h - block) * 0.5f);
    const float sw = std::min(340.0f, (area.w - mid - 2 * mgap) * 0.5f);
    const float sx = area.x + (area.w - 2 * sw - mid - 2 * mgap) * 0.5f;
    for (int i = 0; i < 2; i++) {
        const Rect r = {sx + (float)i * (sw + mid + 2 * mgap), sy, sw, slot_h};
        const int g = picked_[i];
        if (g < 0) {
            dashed(r, T.line, 22.0f);
            text_in(kSec, r.in(12.0f, 0), CENTER, T.ink2, i == 0 ? "Pick a Pok\xC3\xA9mon" : "Pick another one");
            continue;
        }
        box(r, T.cell, 22.0f);
        const Mon& m = g_store.rec[g].mon;
        const home::Slot s = mon_icons::slot_of(g, m);
        const float pic = compact ? 64.0f : 128.0f;
        const Type name = compact ? Type{SEMI, 18, 22} : Type{SEMI, 22, 28};
        const std::string nick = printable(mon_name(m)), species = printable(mon_species(games[g], g, m));
        const bool two = species != nick && !species.empty();
        const float th = name.lh + (compact ? 18.0f : 20.0f) * (two ? 2.0f : 1.0f);
        const bool has_pic = mon_icons::available() && !s.egg;
        float ty = r.y + (r.h - th - (has_pic ? pic + 6.0f : 0.0f)) * 0.5f;
        if (has_pic) {
            mon_icons::draw_front(s, {r.cx() - pic * 0.5f, ty, pic, pic});
            ty += pic + 6.0f;
        }
        const Rect line = {r.x + 12.0f, ty, r.w - 24.0f, name.lh};
        text_in(name, line, CENTER, T.ink, nick);
        const Type sub = compact ? kNote : kSec;
        ty += name.lh;
        if (two) {
            text_in(sub, {line.x, ty, line.w, sub.lh}, CENTER, T.ink2, species);
            ty += sub.lh;
        }
        text_in(sub, {line.x, ty, line.w, sub.lh}, CENTER, T.ink2,
                "Level " + std::to_string(m.level()) + ", from " + art(g).name);
        if (home::mon_shiny(s)) {
            const float w = text_w(kTinyB, "Shiny") + 20.0f;
            icon(I_SPARK, r.r() - w - 6.0f, r.y + 20.0f, T.ink, 14.0f);
            text(kTinyB, r.r() - w + 4.0f, r.y + 12.0f, T.ink, "Shiny");
        }
    }
    icon(I_EXCHANGE, sx + sw + mgap + mid * 0.5f, sy + slot_h * 0.5f, T.ink, compact ? 28.0f : 40.0f);

    /* règle qui empêche l'échange (Capsule Temporelle, Pokédex...) */
    std::string block_why;
    if (a >= 0 && b >= 0) {
        std::string why;
        if (!can_trade(g_store.rec[a], a, g_store.rec[b], b, roms, &why))
            block_why = mon_name(g_store.rec[a].mon) + " can\xE2\x80\x99t go to " + art(b).name + ": " + why + ".";
        else if (!can_trade(g_store.rec[b], b, g_store.rec[a], a, roms, &why))
            block_why = mon_name(g_store.rec[b].mon) + " can\xE2\x80\x99t go to " + art(a).name + ": " + why + ".";
    }
    const bool ok = a >= 0 && b >= 0 && block_why.empty();
    sy += slot_h + (compact ? 8.0f : 24.0f);
    zone(11);
    const float bw = compact ? 160.0f : 200.0f;
    if (button(make_id("ex.trade"), {area.cx() - bw * 0.5f, sy, bw, btn_h}, "Trade", GO, ok, I_NONE, kBodyB, compact ? 14.0f : 17.0f)) {
        const std::string na = printable(mon_name(g_store.rec[a].mon)), nb = printable(mon_name(g_store.rec[b].mon));
        confirm_.open("Trade " + na + " for " + nb + "?",
                      na + " goes to " + art(b).name + " and " + nb + " goes to " + art(a).name + ". You can\xE2\x80\x99t undo this.",
                      "Trade", GO);
    }
    sy += btn_h + (compact ? 6.0f : 12.0f);
    const Type mt = compact ? kNote : kSec;
    if (!block_why.empty()) text_wrap(mt, {area.x + 8.0f, sy, area.w - 16.0f, msg_h}, CENTER, T.bad, printable(block_why));

    if (confirm_.active() && confirm_.draw() == Dialog::CONFIRMED) {
        trade(a, b, roms, &action);
        picked_[0] = picked_[1] = -1;
    }
    return action;
}

}  // namespace solo
