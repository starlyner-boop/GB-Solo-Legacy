/* GB Solo Legacy — fenêtre de confirmation (voir dialog.h). */
#include "dialog.h"

#include <SDL.h>
#include <ctype.h>
#include <math.h>

#include <algorithm>

namespace solo {

using namespace look;

namespace {
const char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ ";
const int kLetterCount = 27;
int g_frames = 0; /* depuis l'ouverture (tests automatisés) */

std::string upper(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
}  // namespace

void Dialog::open(const std::string& title, const std::string& message, const std::string& ok, Kind kind,
                  const std::string& word, const std::string& other) {
    title_ = title;
    message_ = message;
    ok_ = ok;
    kind_ = kind;
    word_ = upper(word);
    other_ = other;
    typed_.clear();
    active_ = true;
    g_frames = 0;
    if (word_.empty()) return;
    if (const char* t = SDL_getenv("PS_CONFIRM_AUTOTYPE")) typed_ = upper(t); /* tests automatisés */
    text_entry_begin();
}

void Dialog::close() {
    active_ = false;
    if (!word_.empty()) text_entry_end();
}

void text_field(const Rect& r, const std::string& value, const std::string& hint, bool focus, bool background) {
    if (background) box(r, T.fill, 12.0f);
    const Rect in = {r.x + 14.0f, r.y, r.w - 28.0f, r.h};
    const bool caret = focus && fmod((double)SDL_GetTicks() / 1000.0, 1.0) < 0.55;
    /* texte trop long : on montre la fin */
    std::string v = value;
    while (!v.empty() && text_w(kBody, v) > in.w - 4.0f) v.erase(0, 1);
    while (!v.empty() && ((unsigned char)v[0] & 0xC0) == 0x80) v.erase(0, 1);
    if (value.empty()) text_in(kBody, in, LEFT, T.ink2, hint);
    else text(kBody, in.x, r.cy() - 11.0f, T.ink, v);
    if (caret) box({in.x + (value.empty() ? -2.0f : text_w(kBody, v) + 1.0f), r.cy() - 11.0f, 2.0f, 22.0f}, T.ink, 1.0f);
}

Dialog::Result Dialog::draw() {
    if (!active_) return PENDING;
    g_frames++;
    layer_begin(("dialog " + title_).c_str());
    const bool typing = !word_.empty(), match = !typing || typed_ == word_;
    /* téléphone : le clavier couvre le bas de l'écran, donc tout tient en haut */
    const bool flat = compact && typing;
    const Id field = make_id("dialog.word"), b_ok = make_id("dialog.ok"), b_no = make_id("dialog.cancel"), b_other = make_id("dialog.other");
    Result out = PENDING;

    const float pad = flat ? 16.0f : 22.0f;
    const float w = std::min(W - 40.0f, flat ? 700.0f : other_.empty() ? 420.0f : 480.0f), in = w - 2 * pad;
    const float msg = text_wrap(kSec, {0, 0, in, 0}, LEFT, 0, message_, false);
    const std::string help = typing && pad_mode() ? "Up and Down change the letter, Right adds one, Left erases." : "";
    float h = pad + 25.0f + 6.0f + msg + (typing && !flat ? 14.0f + 44.0f : 0.0f) + (help.empty() ? 0.0f : 6.0f + 18.0f) +
              (flat ? 12.0f : 18.0f) + 44.0f + pad;
    const Rect r = {(W - w) * 0.5f, flat ? 8.0f : std::max(8.0f, (H - h) * 0.5f), w, h};
    box({0, 0, W, H}, T.veil, 0.0f);
    shadow(r, 26.0f, 46.0f, 16.0f, 0.4f);
    box(r, T.solid, 26.0f);
    if (T.dark) frame(r, T.line, 26.0f, 0.5f);

    zone(1, typing ? field : 0);
    float y = r.y + pad;
    text_in(kHead, {r.x + pad, y, in, 25.0f}, LEFT, T.ink, title_);
    y += 31.0f;
    text_wrap(kSec, {r.x + pad, y, in, msg}, LEFT, T.ink2, message_);
    y += msg;

    /* boutons, de droite à gauche */
    const float gap = 10.0f;
    float bw = other_.empty() ? (in - gap) * 0.5f : (in - 2 * gap) / 3.0f;
    if (flat) bw = std::max(button_w("Cancel"), button_w(ok_));
    const float by = r.b() - pad - 44.0f;
    const Rect ok = {r.r() - pad - bw, by, bw, 44.0f};
    const Rect no = {other_.empty() ? ok.x - gap - bw : r.x + pad, by, bw, 44.0f};
    if (typing) {
        const Rect f = flat ? Rect{r.x + pad, by, no.x - gap - r.x - pad, 44.0f} : Rect{r.x + pad, y + 14.0f, in, 44.0f};
        default_focus(field);
        const Hit hit = item(field, f, HORIZONTAL | EAGER | (pad_mode() ? VERTICAL : 0));
        if (top()) {
            for (char c : nav.text)
                if ((unsigned char)c >= 0x20 && (unsigned char)c < 0x7F && typed_.size() < 32) typed_ += (char)toupper((unsigned char)c);
            if ((nav.erase || (nav.left && nav.pad)) && !typed_.empty()) typed_.pop_back();
            if (nav.right && nav.pad && typed_.size() < 32) typed_ += 'A';
            if (nav.up || nav.down) {
                if (typed_.empty()) {
                    typed_ += 'A';
                } else {
                    int i = 0;
                    while (i < kLetterCount && kLetters[i] != typed_.back()) i++;
                    typed_.back() = kLetters[((i % kLetterCount) + (nav.down ? 1 : kLetterCount - 1)) % kLetterCount];
                }
            }
        }
        text_field(f, typed_, "Type " + word_ + " to confirm", true);
        if (hit.focus) frame(f, T.ink, 12.0f, 2.0f);
        if (hit.click) {
            SDL_StartTextInput(); /* toucher le champ rouvre le clavier du téléphone */
            if (typed_ == word_) out = CONFIRMED;
        }
        if (!help.empty()) text_in(kNote, {r.x + pad, by - (flat ? 22.0f : 28.0f), in, 18.0f}, LEFT, T.ink2, help);
        if (typed_ == word_ && SDL_getenv("PS_CONFIRM_AUTOTYPE") && g_frames > 20) out = CONFIRMED;
    } else {
        default_focus(b_no);
    }
    if (button(b_no, no, "Cancel")) out = CANCELLED;
    if (!other_.empty() && button(b_other, {no.r() + gap, by, bw, 44.0f}, other_, kind_ == GO ? PLAIN : kind_)) out = OTHER;
    if (button(b_ok, ok, ok_, kind_, match) && match) out = CONFIRMED;
    if (take_back()) out = CANCELLED;
    layer_end();
    if (out != PENDING) close();
    return out;
}

}  // namespace solo
