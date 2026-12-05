#include "confirm.h"

#include <SDL.h>
#include <ctype.h>

namespace solo {

bool g_text_entry = false;

namespace {
const char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ ";
const int kLetterCount = 27;

std::string upper(const std::string& s) {
    std::string o = s;
    for (char& c : o) c = (char)toupper((unsigned char)c);
    return o;
}
}  // namespace

void TypedConfirm::open(const std::string& title, const std::string& message, const std::string& word,
                        const std::string& ok_label) {
    title_ = title;
    ok_label_ = ok_label;
    message_ = message;
    word_ = upper(word);
    typed_.clear();
    focus_ = 0;
    active_ = true;
    g_text_entry = true;
    if (const char* t = SDL_getenv("PS_CONFIRM_AUTOTYPE")) typed_ = upper(t); /* tests automatisés */
    SDL_StartTextInput(); /* clavier à l'écran sur Android */
}

void TypedConfirm::close() {
    active_ = false;
    g_text_entry = false;
#if defined(__ANDROID__)
    SDL_StopTextInput();
#endif
}

int TypedConfirm::draw(const NavInput& nav) {
    if (!active_) return 0;
    /* --- saisie --- */
    for (char c : nav.text) {
        if ((unsigned char)c < 0x20 || (unsigned char)c >= 0x7F) continue;
        if (typed_.size() < 32) typed_ += (char)toupper((unsigned char)c);
    }
    if (nav.erase || nav.left) {
        if (!typed_.empty()) typed_.pop_back();
    }
    if (nav.right && typed_.size() < 32) typed_ += 'A';
    if (nav.up || nav.down) {
        if (typed_.empty()) typed_ += 'A';
        else {
            char& c = typed_.back();
            int i = 0;
            while (i < kLetterCount && kLetters[i] != c) i++;
            if (i == kLetterCount) i = 0;
            c = kLetters[(i + (nav.down ? 1 : kLetterCount - 1)) % kLetterCount];
        }
    }
    const bool match = typed_ == word_;
    int result = 0;
    if (nav.back) result = -1;
    if (nav.accept && match) result = 1;
    if (match && SDL_getenv("PS_CONFIRM_AUTOTYPE") && ImGui::GetFrameCount() > 20) result = 1;

    /* --- dessin --- */
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 wp = vp->Pos, ws = vp->Size;
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 danger = solo::kBad;
    dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(0, 0, 0, 180));
    const float bw = ws.x < 720.0f ? ws.x - 40.0f : 680.0f, bh = 360.0f;
#if defined(__ANDROID__)
    /* le clavier à l'écran couvre le bas : fenêtre en haut, centrée */
    const ImVec2 mn(wp.x + (ws.x - bw) * 0.5f, wp.y + 12.0f), mx(mn.x + bw, mn.y + bh);
#else
    const ImVec2 mn(wp.x + (ws.x - bw) * 0.5f, wp.y + (ws.y - bh) * 0.5f), mx(mn.x + bw, mn.y + bh);
#endif
    dl->AddRectFilled(mn, mx, IM_COL32(255, 247, 226, 255), 16.0f);
    dl->AddRect(mn, mx, IM_COL32(185, 40, 30, 220), 16.0f, 0, 2.0f);
    text_centered(dl, mn.x, bw, mn.y + 26.0f, danger, title_.c_str(), 1.25f);
    /* message sur plusieurs lignes ('\n') */
    float y = mn.y + 72.0f;
    size_t p = 0;
    while (p <= message_.size()) {
        size_t e = message_.find('\n', p);
        if (e == std::string::npos) e = message_.size();
        const std::string line = message_.substr(p, e - p);
        text_centered(dl, mn.x, bw, y, dim, line.c_str());
        y += ImGui::GetFontSize() + 6.0f;
        p = e + 1;
    }
    y += 8.0f;
    const std::string ask = "Type  " + word_ + "  to confirm:";
    text_centered(dl, mn.x, bw, y, text, ask.c_str());
    y += ImGui::GetFontSize() + 14.0f;
    /* champ de saisie */
    const float fw = bw - 120.0f, fh = ImGui::GetFontSize() * 1.4f + 18.0f;
    const ImVec2 fmn(mn.x + 60.0f, y), fmx(fmn.x + fw, y + fh);
    dl->AddRectFilled(fmn, fmx, solo::card(12), 10.0f);
    draw_neon(dl, fmn, fmx, match ? ImVec4(0.95f, 0.42f, 0.38f, 1.0f) : ImVec4(0.55f, 0.62f, 0.78f, 1.0f), 10.0f,
              breath(ImGui::GetTime()) * 0.8f);
    const bool blink = fmod(ImGui::GetTime(), 1.0) < 0.55;
    const std::string shown = typed_ + (blink ? "_" : " ");
    text_centered(dl, fmn.x, fw, fmn.y + 9.0f, text, shown.c_str(), 1.4f);
    y = fmx.y + 22.0f;
    /* boutons */
    const char* labels[2] = {ok_label_.c_str(), "Cancel"};
    const float gw = (bw - 120.0f - 20.0f) * 0.5f, gh = ImGui::GetFontSize() + 22.0f;
    for (int i = 0; i < 2; i++) {
        const ImVec2 bmn(mn.x + 60.0f + i * (gw + 20.0f), y), bmx(bmn.x + gw, y + gh);
        const bool enabled = i == 1 || match;
        dl->AddRectFilled(bmn, bmx, solo::card(enabled ? 16 : 5), 10.0f);
        if (i == 0 && match) draw_neon(dl, bmn, bmx, ImVec4(0.95f, 0.42f, 0.38f, 1.0f), 10.0f, breath(ImGui::GetTime()));
        text_centered(dl, bmn.x, gw, bmn.y + 11.0f, enabled ? (i == 0 ? danger : text) : dim, labels[i]);
        if (ImGui::IsMouseHoveringRect(bmn, bmx, false) && ImGui::IsMouseClicked(0)) {
            if (i == 1) result = -1;
            else if (match) result = 1;
        }
    }
    y += gh + 14.0f;
    text_centered(dl, mn.x, bw, y, dim, "Enter / A  confirm     Esc / B  cancel     Pad: Up/Down letter, Right next, Left erase");
    /* toucher le champ : rouvre le clavier du téléphone */
    if (ImGui::IsMouseHoveringRect(fmn, fmx, false) && ImGui::IsMouseClicked(0)) SDL_StartTextInput();
    if (result != 0) close();
    return result;
}

}  // namespace solo
