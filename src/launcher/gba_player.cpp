#include "gba_player.h"

#include <SDL.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backends/imgui_impl_sdl2.h"
#include "backends/imgui_impl_sdlrenderer2.h"
#include "imgui.h"
#include "shader.h"

namespace solo {

namespace {

typedef void* (*OpenFn)(const uint8_t*, size_t, const char*, const char*, char*, size_t);
typedef void (*RunFn)(void*, uint16_t);
typedef const uint16_t* (*FbFn)(const void*);
typedef uint32_t (*RateFn)(void);
typedef size_t (*AudioFn)(void*, int16_t*, size_t);
typedef int (*FlushFn)(void*);
typedef void (*CloseFn)(void*);
typedef void (*SetAutosaveFn)(int);

/* registre KEYINPUT (bit à 0 = appuyé) */
enum : uint16_t {
    K_A = 1, K_B = 2, K_SELECT = 4, K_START = 8, K_RIGHT = 16, K_LEFT = 32, K_UP = 64, K_DOWN = 128,
    K_R = 256, K_L = 512,
};
const int kSpeeds[] = {1, 2, 3, 5};
const int kSpeedCount = 4;

/* --- commandes tactiles ---------------------------------------------- */

enum TouchRole { T_NONE, T_DPAD, T_A, T_B, T_L, T_R, T_START, T_SELECT, T_SPEED, T_MENU };

struct Layout {
    float u, dx, dy, dr, ax, ay, bx, by, br, lx, ly, rx, ry, slx, sly, stx, sty, sr, mx, my, spx, spy, tr, pw, ph;
};

Layout make_layout(int w, int h, const SDL_Rect& view) {
    Layout l;
    const float u = (float)(w < h ? w : h);
    l.u = u;
    const float side = (float)(w - view.w) * 0.5f;
    float xl = side * 0.5f;
    if (xl < u * 0.24f) xl = u * 0.24f;
    const float xr = (float)w - xl;
    l.dx = xl; l.dy = h * 0.62f; l.dr = u * 0.19f;
    l.br = u * 0.085f;
    l.ax = xr + u * 0.10f; l.ay = h * 0.57f;
    l.bx = xr - u * 0.10f; l.by = h * 0.71f;
    if (l.ax + l.br > w - 4) { l.ax = w - 4 - l.br; l.bx = l.ax - u * 0.2f; }
    l.pw = u * 0.11f; l.ph = u * 0.045f;  /* gâchettes et Start/Select : pilules */
    l.lx = xl; l.ly = h * 0.28f;
    l.rx = xr; l.ry = h * 0.28f;
    l.sr = u * 0.055f;
    l.slx = xl; l.sly = h * 0.92f;
    l.stx = xr; l.sty = h * 0.92f;
    l.tr = u * 0.06f;
    l.mx = xl; l.my = h * 0.09f;
    l.spx = xr; l.spy = h * 0.09f;
    return l;
}

bool in_circle(float x, float y, float cx, float cy, float r) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r; }
bool in_pill(float x, float y, float cx, float cy, float w, float h) { return fabsf(x - cx) <= w * 1.3f && fabsf(y - cy) <= h * 1.8f; }

TouchRole hit(const Layout& l, float x, float y) {
    if (in_circle(x, y, l.dx, l.dy, l.dr * 1.35f)) return T_DPAD;
    if (in_circle(x, y, l.ax, l.ay, l.br * 1.3f)) return T_A;
    if (in_circle(x, y, l.bx, l.by, l.br * 1.3f)) return T_B;
    if (in_pill(x, y, l.lx, l.ly, l.pw, l.ph)) return T_L;
    if (in_pill(x, y, l.rx, l.ry, l.pw, l.ph)) return T_R;
    if (in_pill(x, y, l.stx, l.sty, l.pw, l.ph)) return T_START;
    if (in_pill(x, y, l.slx, l.sly, l.pw, l.ph)) return T_SELECT;
    if (in_circle(x, y, l.spx, l.spy, l.tr * 1.4f)) return T_SPEED;
    if (in_circle(x, y, l.mx, l.my, l.tr * 1.4f)) return T_MENU;
    return T_NONE;
}

struct Finger {
    SDL_FingerID id;
    float x, y;
    TouchRole role;
    bool active;
};

}  // namespace

/* sauvegarde automatique (solo_autosave.cpp) */
bool autosave_enabled();
void autosave_set(bool on);

bool gba_player_run(const GbaLaunch& g, const Settings& s, std::string* error) {
    /* --- cœur GBA ------------------------------------------------------ */
    void* core = SDL_LoadObject(g.core_lib.c_str());
    if (!core) {
        *error = std::string("GBA core: ") + SDL_GetError();
        return false;
    }
    auto open = (OpenFn)SDL_LoadFunction(core, "gbasolo_open");
    auto run = (RunFn)SDL_LoadFunction(core, "gbasolo_run_frame");
    auto fb = (FbFn)SDL_LoadFunction(core, "gbasolo_framebuffer");
    auto rate = (RateFn)SDL_LoadFunction(core, "gbasolo_audio_rate");
    auto take_audio = (AudioFn)SDL_LoadFunction(core, "gbasolo_take_audio");
    auto flush = (FlushFn)SDL_LoadFunction(core, "gbasolo_flush_save");
    auto close = (CloseFn)SDL_LoadFunction(core, "gbasolo_close");
    auto set_autosave = (SetAutosaveFn)SDL_LoadFunction(core, "gbasolo_set_autosave"); /* facultatif */
    if (!open || !run || !fb || !rate || !take_audio || !flush || !close) {
        *error = "GBA core: missing functions";
        SDL_UnloadObject(core);
        return false;
    }
    /* comptoir d'échange (solo_trade.rs) */
#if defined(_WIN32)
    _putenv_s("GBSOLO_GAME_ID", g.game_id.c_str());
    _putenv_s("GBSOLO_SAVE_DIR", g.save_dir.c_str());
#else
    setenv("GBSOLO_GAME_ID", g.game_id.c_str(), 1);
    setenv("GBSOLO_SAVE_DIR", g.save_dir.c_str(), 1);
#endif
    char err[512] = {0};
    void* gba = open(g.rom.data(), g.rom.size(), g.sav_path.c_str(), g.native_lib.c_str(), err, sizeof(err));
    if (!gba) {
        *error = std::string("GBA: ") + err;
        SDL_UnloadObject(core);
        return false;
    }
    if (set_autosave) set_autosave(autosave_enabled() ? 1 : 0);
    /* menu pause : Reprendre / Shader / Sauvegarde auto / Retour au lanceur */
    enum { M_RESUME, M_SHADER, M_AUTOSAVE, M_QUIT, kMenuItems };
    std::vector<std::string> shaders; /* "" (aucun) + presets, chargés à la 1re ouverture */
    int shader_idx = 0;
    auto shader_cycle = [&](int dir) {
        if (shaders.empty()) {
            shaders.push_back("");
            for (const std::string& p : shader::list_presets()) shaders.push_back(p);
            shader_idx = 0;
            for (size_t k = 0; k < shaders.size(); k++)
                if (shaders[k] == shader::selected()) shader_idx = (int)k;
        }
        const int n = (int)shaders.size();
        shader_idx = ((shader_idx + dir) % n + n) % n;
        shader::select(shaders[shader_idx]);
    };
    auto menu_activate = [&](int i, int dir, bool& paused_, bool& running_) {
        if (i == M_RESUME) {
            if (dir == 0) paused_ = false;
        } else if (i == M_SHADER) {
            shader_cycle(dir == 0 ? 1 : dir);
        } else if (i == M_AUTOSAVE) {
            autosave_set(!autosave_enabled());
            if (set_autosave) set_autosave(autosave_enabled() ? 1 : 0);
        } else if (dir == 0) {
            running_ = false;
        }
    };

    /* --- fenêtre, rendu, son ------------------------------------------- */
#if defined(__ANDROID__)
    const Uint32 wflags = SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_ALLOW_HIGHDPI;
    const int ww = 1280, wh = 720;
#else
    /* taille de fenêtre des Options (settings_apply) */
    const char* fs_env = SDL_getenv("GBSOLO_FULLSCREEN");
    const char* sc_env = SDL_getenv("GBSOLO_WINDOW_SCALE");
    const int wscale = (sc_env && atoi(sc_env) > 0) ? atoi(sc_env) : 4;
    const Uint32 wflags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                          ((fs_env && fs_env[0] == '1') ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    const int ww = 240 * wscale, wh = 160 * wscale;
#endif
    SDL_Window* window = SDL_CreateWindow(g.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh, wflags);
#if !defined(__ANDROID__)
    /* OpenGL : un shader peut être choisi pendant la partie (menu pause) */
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "opengl", SDL_HINT_OVERRIDE);
#endif
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
#if !defined(__ANDROID__)
    SDL_ResetHint(SDL_HINT_RENDER_DRIVER);
    if (window && !renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#endif
    if (!renderer) {
        *error = std::string("GBA window: ") + SDL_GetError();
        if (window) SDL_DestroyWindow(window);
        close(gba);
        SDL_UnloadObject(core);
        return false;
    }
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XBGR1555, SDL_TEXTUREACCESS_STREAMING, 240, 160);
    SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest);

    SDL_AudioSpec want{}, have{};
    want.freq = (int)rate();
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 2048;
    SDL_AudioDeviceID audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (audio) SDL_PauseAudioDevice(audio, 0);
    const Uint32 bytes_per_frame = (Uint32)(want.freq / 60) * 4u;
    /* son en accéléré : file entre ff_low et ff_high (morceaux de ~0,15 s) */
    const Uint32 ff_low = bytes_per_frame * 3, ff_high = ff_low + (Uint32)(want.freq * 15 / 100) * 4u;
    bool ff_drop = false, ff_fade_in = false;

    IMGUI_CHECKVERSION();
    ImGuiContext* ictx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ictx);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    SDL_GameController* pad = nullptr;
    for (int i = 0; i < SDL_NumJoysticks() && !pad; i++)
        if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);

    /* --- boucle --------------------------------------------------------- */
    bool running = true, paused = false;
#if defined(__ANDROID__)
    bool touch_visible = true;
#else
    bool touch_visible = false;
#endif
    int menu_focus = 0;
    int speed = 0;
    Uint32 speed_toast = 0;
    bool prev_up = false, prev_down = false;
    Finger fingers[10] = {};
    uint16_t touch_keys = 0;
    bool touch_turbo_a = false;
    (void)touch_turbo_a;
    unsigned frame = 0;
    std::vector<int16_t> samples(16384);
    const float vol = s.volume / 100.0f;
    const Uint64 freq = SDL_GetPerformanceFrequency();
    const double frame_s = 1.0 / 59.7275;
    Uint64 next = SDL_GetPerformanceCounter();
    bool background = false;

    auto action_down = [&](int a) {
        const Uint8* ks = SDL_GetKeyboardState(nullptr);
        if (s.key[a] >= 0 && ks[s.key[a]]) return true;
        if (pad) {
            if (s.pad[a].button >= 0 && SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)s.pad[a].button)) return true;
            if (s.pad[a].axis >= 0 && SDL_GameControllerGetAxis(pad, (SDL_GameControllerAxis)s.pad[a].axis) > 16000) return true;
        }
        return false;
    };

    /* tests : GBSOLO_GBA_MENU=<n> ouvre le menu pause sur la ligne Shader et
     * avance de n shaders (avec GBSOLO_GBA_SHOT, compté en tours de boucle) */
    unsigned iters = 0;
    if (const char* m = SDL_getenv("GBSOLO_GBA_MENU")) {
        paused = true;
        menu_focus = M_SHADER;
        for (int k = atoi(m); k > 0; k--) shader_cycle(1);
    }

    while (running) {
        iters++;
        int ow = 0, oh = 0;
        SDL_GetRendererOutputSize(renderer, &ow, &oh);
        /* image du jeu : plus grande taille au rapport 3:2 */
        SDL_Rect view;
        {
            const float sc = fminf(ow / 240.0f, oh / 160.0f);
            view.w = (int)(240 * sc);
            view.h = (int)(160 * sc);
            view.x = (ow - view.w) / 2;
            view.y = (oh - view.h) / 2;
        }
        const Layout lay = make_layout(ow, oh, view);
        /* boutons du menu pause, en pixels de sortie (mêmes que le dessin) */
        const float menu_bw = fminf(oh * 0.9f, ow * 0.9f), menu_bh = oh * 0.10f, menu_cx = ow * 0.5f;
        auto menu_rect = [&](int i, ImVec2& mn, ImVec2& mx) {
            mn = ImVec2(menu_cx - menu_bw * 0.5f, oh * 0.35f + i * menu_bh * 1.3f);
            mx = ImVec2(menu_cx + menu_bw * 0.5f, mn.y + menu_bh);
        };
        auto menu_hit = [&](float x, float y) {
            for (int i = 0; i < kMenuItems; i++) {
                ImVec2 mn, mx;
                menu_rect(i, mn, mx);
                if (x >= mn.x && x <= mx.x && y >= mn.y && y <= mx.y) return i;
            }
            return -1;
        };

        bool menu_toggle = false, nav_up = false, nav_down = false, nav_ok = false;
        int nav_dir = 0; /* gauche / droite (shader) */
        int menu_tap = -1, menu_tap_dir = 0;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            switch (ev.type) {
                case SDL_QUIT: running = false; break;
                case SDL_APP_WILLENTERBACKGROUND:
                    background = true;
                    flush(gba);
                    break;
                case SDL_APP_DIDENTERFOREGROUND:
                    background = false;
                    next = SDL_GetPerformanceCounter();
                    break;
                case SDL_CONTROLLERDEVICEADDED:
                    if (!pad) pad = SDL_GameControllerOpen(ev.cdevice.which);
                    break;
                case SDL_KEYDOWN:
                    if (ev.key.keysym.scancode == SDL_SCANCODE_AC_BACK || ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
                        menu_toggle = true;
                        break;
                    }
                    touch_visible = false;
#if !defined(__ANDROID__)
                    /* plein écran : F11 ou Alt+Entrée */
                    if (ev.key.keysym.scancode == SDL_SCANCODE_F11 ||
                        (ev.key.keysym.scancode == SDL_SCANCODE_RETURN && (ev.key.keysym.mod & KMOD_ALT))) {
                        const bool fsn = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
                        SDL_SetWindowFullscreen(window, fsn ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                        break;
                    }
#endif
                    if (paused) {
                        if (ev.key.keysym.scancode == SDL_SCANCODE_UP) nav_up = true;
                        if (ev.key.keysym.scancode == SDL_SCANCODE_DOWN) nav_down = true;
                        if (ev.key.keysym.scancode == SDL_SCANCODE_LEFT) nav_dir = -1;
                        if (ev.key.keysym.scancode == SDL_SCANCODE_RIGHT) nav_dir = 1;
                        if (ev.key.keysym.scancode == SDL_SCANCODE_RETURN) nav_ok = true;
                    }
                    break;
                case SDL_CONTROLLERBUTTONDOWN: {
                    touch_visible = false;
                    const int b = ev.cbutton.button;
                    /* menu : clic du stick gauche (L3), comme dans les jeux Game Boy, ou Guide */
                    if (b == SDL_CONTROLLER_BUTTON_GUIDE || b == SDL_CONTROLLER_BUTTON_LEFTSTICK) menu_toggle = true;
                    if (paused) {
                        if (b == SDL_CONTROLLER_BUTTON_DPAD_UP) nav_up = true;
                        if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) nav_down = true;
                        if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT) nav_dir = -1;
                        if (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) nav_dir = 1;
                        if (b == SDL_CONTROLLER_BUTTON_B) nav_ok = true;     /* A du jeu */
                        if (b == SDL_CONTROLLER_BUTTON_A) menu_toggle = true; /* B du jeu : retour au jeu */
                    }
                    break;
                }
                case SDL_FINGERDOWN:
                case SDL_FINGERUP:
                case SDL_FINGERMOTION: {
                    const float x = ev.tfinger.x * ow, y = ev.tfinger.y * oh;
                    if (ev.type == SDL_FINGERDOWN) {
                        touch_visible = true;
                        if (paused) {
                            /* toucher direct : la souris d'ImGui ne suit pas le doigt
                               de façon fiable ici (coordonnées logiques du lanceur) */
                            const int i = menu_hit(x, y);
                            if (i >= 0) {
                                menu_tap = i;
                                menu_tap_dir = (i == M_SHADER && x < menu_cx - menu_bw * 0.2f) ? -1 : 0;
                            }
                            break;
                        }
                        for (Finger& f : fingers) {
                            if (f.active) continue;
                            f = {ev.tfinger.fingerId, x, y, hit(lay, x, y), true};
                            if (f.role == T_MENU) {
                                menu_toggle = true;
                                f.active = false;
                            } else if (f.role == T_SPEED) {
                                speed = (speed + 1) % kSpeedCount;
                                speed_toast = SDL_GetTicks() + 1500;
                                f.active = false;
                            }
                            break;
                        }
                    } else {
                        for (Finger& f : fingers) {
                            if (!f.active || f.id != ev.tfinger.fingerId) continue;
                            if (ev.type == SDL_FINGERUP) {
                                f.active = false;
                            } else {
                                f.x = x;
                                f.y = y;
                                if (f.role != T_DPAD) {
                                    const TouchRole r = hit(lay, x, y);
                                    f.role = (r == T_SPEED || r == T_MENU || r == T_DPAD) ? T_NONE : r;
                                }
                            }
                        }
                    }
                    break;
                }
                default: break;
            }
        }
        if (menu_toggle) {
            paused = !paused;
            menu_focus = 0;
            for (Finger& f : fingers) f.active = false;
            if (paused) flush(gba);
        }
        if (paused && !menu_toggle && menu_tap >= 0) {
            menu_focus = menu_tap;
            if (menu_tap_dir) nav_dir = menu_tap_dir;
            else nav_ok = true;
        }
        if (paused) {
            if (nav_up) menu_focus = (menu_focus + kMenuItems - 1) % kMenuItems;
            if (nav_down) menu_focus = (menu_focus + 1) % kMenuItems;
            if (nav_ok) menu_activate(menu_focus, 0, paused, running);
            else if (nav_dir && (menu_focus == M_SHADER || menu_focus == M_AUTOSAVE))
                menu_activate(menu_focus, nav_dir, paused, running);
        }

        /* --- touches ---------------------------------------------------- */
        touch_keys = 0;
        for (const Finger& f : fingers) {
            if (!f.active) continue;
            switch (f.role) {
                case T_DPAD: {
                    const float vx = f.x - lay.dx, vy = f.y - lay.dy, len = sqrtf(vx * vx + vy * vy);
                    if (len < lay.dr * 0.18f) break;
                    if (vx / len > 0.38f) touch_keys |= K_RIGHT;
                    if (vx / len < -0.38f) touch_keys |= K_LEFT;
                    if (vy / len < -0.38f) touch_keys |= K_UP;
                    if (vy / len > 0.38f) touch_keys |= K_DOWN;
                    break;
                }
                case T_A: touch_keys |= K_A; break;
                case T_B: touch_keys |= K_B; break;
                case T_L: touch_keys |= K_L; break;
                case T_R: touch_keys |= K_R; break;
                case T_START: touch_keys |= K_START; break;
                case T_SELECT: touch_keys |= K_SELECT; break;
                default: break;
            }
        }
        uint16_t pressed = touch_keys;
        static const struct { int act; uint16_t bit; } kMap[] = {
            {ACT_A, K_A}, {ACT_B, K_B}, {ACT_START, K_START}, {ACT_SELECT, K_SELECT}, {ACT_UP, K_UP},
            {ACT_DOWN, K_DOWN}, {ACT_LEFT, K_LEFT}, {ACT_RIGHT, K_RIGHT}, {ACT_L, K_L}, {ACT_R, K_R},
        };
        if (!paused) {
            for (const auto& m : kMap)
                if (action_down(m.act)) pressed |= m.bit;
            if (pad) { /* croix de la manette et stick gauche, toujours actifs */
                if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP) || SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) < -16000) pressed |= K_UP;
                if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) > 16000) pressed |= K_DOWN;
                if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) < -16000) pressed |= K_LEFT;
                if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) > 16000) pressed |= K_RIGHT;
            }
            /* tir automatique : appuyé 2 images, relâché 2 images */
            const bool turbo_on = (frame / 2) % 2 == 0;
            if (action_down(ACT_TURBO_A) && turbo_on) pressed |= K_A;
            if (action_down(ACT_TURBO_B) && turbo_on) pressed |= K_B;
            /* paliers de vitesse (R2 / L2 par défaut) */
            const bool up = action_down(ACT_SPEED_UP), down = action_down(ACT_SPEED_DOWN);
            if (up && !prev_up && speed + 1 < kSpeedCount) { speed++; speed_toast = SDL_GetTicks() + 1500; }
            if (down && !prev_down && speed > 0) { speed--; speed_toast = SDL_GetTicks() + 1500; }
            prev_up = up;
            prev_down = down;
        }
        const uint16_t keys = (uint16_t)(~pressed & 0x3FF);

        /* --- émulation : rythme de 59,73 images/s, calé sur le son ------ */
        if (!paused && !background) {
            const Uint64 now = SDL_GetPerformanceCounter();
            int todo = 0;
            while (next <= now && todo < 4) {
                next += (Uint64)(frame_s * freq);
                todo++;
            }
            if (next + (Uint64)(frame_s * freq) * 4 < now) next = now; /* trop de retard : on repart */
            const int mult = kSpeeds[speed];
            if (audio && mult == 1) { /* corrige la dérive avec la file audio */
                const Uint32 q = SDL_GetQueuedAudioSize(audio);
                if (q > bytes_per_frame * 6 && todo > 0) todo--;
                if (q < bytes_per_frame * 2) todo++;
            }
            if (mult == 1) ff_drop = ff_fade_in = false;
            for (int i = 0; i < todo * mult; i++) {
                run(gba, keys);
                frame++;
                const size_t n = take_audio(gba, samples.data(), samples.size());
                if (audio && mult == 1) {
                    if (vol < 0.999f)
                        for (size_t k = 0; k < n; k++) samples[k] = (int16_t)(samples[k] * vol);
                    SDL_QueueAudio(audio, samples.data(), (Uint32)(n * sizeof(int16_t)));
                } else if (audio && n >= 2) {
                    /* accéléré : le son garde sa hauteur normale. On garde des
                     * images entières à la suite (~0,15 s) puis on jette jusqu'à
                     * ce que la file redescende, avec un fondu à chaque coupure. */
                    const Uint32 q = SDL_GetQueuedAudioSize(audio);
                    if (ff_drop && q <= ff_low) {
                        ff_drop = false;
                        ff_fade_in = true;
                    }
                    if (!ff_drop) {
                        const bool last = q + (Uint32)(n * sizeof(int16_t)) >= ff_high;
                        const size_t pairs = n / 2;
                        for (size_t k = 0; k < pairs * 2; k++) {
                            const float t = (float)(k / 2) / (float)pairs;
                            const float g = vol * (ff_fade_in ? t : last ? 1.0f - t : 1.0f);
                            samples[k] = (int16_t)(samples[k] * g);
                        }
                        SDL_QueueAudio(audio, samples.data(), (Uint32)(pairs * 2 * sizeof(int16_t)));
                        ff_fade_in = false;
                        if (last) ff_drop = true;
                    }
                }
            }
            if (frame % 120 == 0) flush(gba); /* sauvegarde du jeu -> fichier */
        } else {
            SDL_Delay(10);
        }

        /* --- dessin --------------------------------------------------- */
        const uint16_t* px = fb(gba);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        /* shader RetroArch, sinon affichage direct */
        if (!px || !shader::present(renderer, px, 240 * 2, 240, 160, shader::PIX_XBGR1555, &view)) {
            if (px) SDL_UpdateTexture(tex, nullptr, px, 240 * 2);
            SDL_RenderCopy(renderer, tex, nullptr, &view);
        }

        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        auto text_at = [&](float cx, float cy, float size, ImU32 col, const char* t) {
            const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, t);
            dl->AddText(font, size, ImVec2(cx - ts.x * 0.5f, cy - ts.y * 0.5f), col, t);
        };
        if (touch_visible && !paused) {
            const ImU32 idle = IM_COL32(255, 255, 255, 46), on = IM_COL32(255, 255, 255, 120);
            const ImU32 line = IM_COL32(255, 255, 255, 90), label = IM_COL32(255, 255, 255, 170);
            dl->AddCircle(ImVec2(lay.dx, lay.dy), lay.dr, line, 48, 2.0f);
            const float a = lay.dr * 0.62f, sz = lay.dr * 0.22f;
            const struct { float vx, vy; uint16_t bit; } dirs[4] = {{1, 0, K_RIGHT}, {-1, 0, K_LEFT}, {0, -1, K_UP}, {0, 1, K_DOWN}};
            for (const auto& d : dirs) {
                const ImVec2 tip(lay.dx + d.vx * (a + sz), lay.dy + d.vy * (a + sz));
                const ImVec2 b1(lay.dx + d.vx * (a - sz) - d.vy * sz, lay.dy + d.vy * (a - sz) + d.vx * sz);
                const ImVec2 b2(lay.dx + d.vx * (a - sz) + d.vy * sz, lay.dy + d.vy * (a - sz) - d.vx * sz);
                dl->AddTriangleFilled(tip, b1, b2, (touch_keys & d.bit) ? on : idle);
            }
            dl->AddCircleFilled(ImVec2(lay.ax, lay.ay), lay.br, (touch_keys & K_A) ? on : idle, 40);
            dl->AddCircleFilled(ImVec2(lay.bx, lay.by), lay.br, (touch_keys & K_B) ? on : idle, 40);
            text_at(lay.ax, lay.ay, lay.br, label, "A");
            text_at(lay.bx, lay.by, lay.br, label, "B");
            auto pill = [&](float cx, float cy, uint16_t bit, const char* t) {
                dl->AddRectFilled(ImVec2(cx - lay.pw, cy - lay.ph), ImVec2(cx + lay.pw, cy + lay.ph), (touch_keys & bit) ? on : idle, lay.ph);
                text_at(cx, cy, lay.ph * 1.1f, label, t);
            };
            pill(lay.lx, lay.ly, K_L, "L");
            pill(lay.rx, lay.ry, K_R, "R");
            pill(lay.slx, lay.sly, K_SELECT, "SELECT");
            pill(lay.stx, lay.sty, K_START, "START");
            dl->AddCircle(ImVec2(lay.mx, lay.my), lay.tr, line, 32, 2.0f);
            for (int i = -1; i <= 1; i++)
                dl->AddLine(ImVec2(lay.mx - lay.tr * 0.45f, lay.my + i * lay.tr * 0.3f),
                            ImVec2(lay.mx + lay.tr * 0.45f, lay.my + i * lay.tr * 0.3f), label, 2.5f);
            dl->AddCircle(ImVec2(lay.spx, lay.spy), lay.tr, line, 32, 2.0f);
            char sp[8];
            snprintf(sp, sizeof(sp), "x%d", kSpeeds[speed]);
            text_at(lay.spx, lay.spy, lay.tr * 0.8f, label, sp);
        }
        if (SDL_GetTicks() < speed_toast) {
            char t[32];
            snprintf(t, sizeof(t), "Speed x%d", kSpeeds[speed]);
            text_at(view.x + view.w * 0.5f, view.y + 30.0f, 26.0f, IM_COL32(255, 255, 255, 220), t);
        }
        if (paused) {
            /* menu pause : Reprendre / Retour au lanceur */
            dl->AddRectFilled(ImVec2(0, 0), ImVec2((float)ow, (float)oh), IM_COL32(0, 0, 0, 150));
            const float bh = menu_bh, cx = menu_cx;
            const std::string shader_label = "<  Shader: " + shader::display_name(shader::selected()) + "  >";
            const char* items[kMenuItems] = {"Resume", shader_label.c_str(),
                                             autosave_enabled() ? "Auto-save: On" : "Auto-save: Off", "Quit to launcher"};
            text_at(cx, oh * 0.17f, oh * 0.06f, IM_COL32(255, 255, 255, 255), g.title.c_str());
            text_at(cx, oh * 0.245f, oh * 0.032f, IM_COL32(170, 176, 190, 255), "Save in the game before quitting.");
            for (int i = 0; i < kMenuItems; i++) {
                ImVec2 mn, mx;
                menu_rect(i, mn, mx);
                dl->AddRectFilled(mn, mx, IM_COL32(255, 255, 255, i == menu_focus ? 40 : 16), bh * 0.3f);
                if (i == menu_focus) dl->AddRect(mn, mx, IM_COL32(150, 190, 255, 220), bh * 0.3f, 0, 2.5f);
                /* texte réduit s'il dépasse du bouton (noms de shaders longs) */
                float size = bh * 0.42f;
                const float tw = font->CalcTextSizeA(size, FLT_MAX, 0.0f, items[i]).x;
                if (tw > menu_bw * 0.92f) size *= menu_bw * 0.92f / tw;
                text_at(cx, (mn.y + mx.y) * 0.5f, size, IM_COL32(240, 242, 248, 255), items[i]);
                /* souris (PC) ; le toucher est traité plus haut */
                if (ImGui::GetIO().MouseSource != ImGuiMouseSource_TouchScreen && ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsMouseClicked(0))
                    menu_activate(i, (i == M_SHADER && ImGui::GetIO().MousePos.x < cx - menu_bw * 0.2f) ? -1 : 0, paused, running);
            }
            if (menu_focus == M_SHADER && !shader::last_error().empty())
                text_at(cx, oh * 0.35f + (float)kMenuItems * bh * 1.3f + bh * 0.1f, oh * 0.028f, IM_COL32(255, 150, 140, 255),
                        ("Shader error: " + shader::last_error()).c_str());
            text_at(cx, oh * 0.95f, oh * 0.03f, IM_COL32(150, 156, 170, 255),
                    "Up/Down: choose  \xC2\xB7  Left/Right: change  \xC2\xB7  A: OK  \xC2\xB7  B / L3: back to the game");
        }
        ImGui::Render();
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData());
        /* tests : GBSOLO_GBA_SHOT=<fichier.bmp>[,images] capture puis quitte */
        if (const char* shot = SDL_getenv("GBSOLO_GBA_SHOT")) {
            const char* comma = strchr(shot, ',');
            const unsigned at = comma ? (unsigned)atoi(comma + 1) : 600;
            if ((paused ? iters : frame) >= at) {
                const std::string path = comma ? std::string(shot, comma) : std::string(shot);
                SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888);
                SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, surf->pixels, surf->pitch);
                SDL_SaveBMP(surf, path.c_str());
                SDL_FreeSurface(surf);
                running = false;
            }
        }
        SDL_RenderPresent(renderer);
    }

    /* --- fin ------------------------------------------------------------ */
    close(gba); /* écrit la sauvegarde */
    if (pad) SDL_GameControllerClose(pad);
    if (audio) SDL_CloseAudioDevice(audio);
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext(ictx);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(renderer);
    shader::reset();
    SDL_DestroyWindow(window);
    SDL_UnloadObject(core);
    return true;
}

}  // namespace solo
