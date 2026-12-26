/* GB Solo Legacy — appels à Windows : lancement d'un programme externe (jeux
 * GBA), réglages d'apparence du système, barre de titre sombre.
 * Isolé ici : windows.h définit des macros qui entrent en collision avec les
 * noms des routines des jeux utilisés ailleurs. */
#include <string>

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <SDL.h>
#include <SDL_syswm.h>

bool solo_run_and_wait(const std::wstring& exe, const std::wstring& args, const std::wstring& env_name,
                       const std::wstring& env_value) {
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    SetEnvironmentVariableW(env_name.c_str(), env_value.c_str());
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessW(exe.c_str(), &cmd[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

/* Réglages de Windows : 1 = applications en mode sombre, 2 = animations
 * désactivées, 4 = contraste élevé. */
int solo_ui_flags() {
    int f = 0;
    DWORD light = 1, size = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                     RRF_RT_REG_DWORD, NULL, &light, &size) == ERROR_SUCCESS && light == 0)
        f |= 1;
    BOOL animate = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0) && !animate) f |= 2;
    HIGHCONTRASTW hc;
    ZeroMemory(&hc, sizeof(hc));
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON)) f |= 4;
    return f;
}

/* Barre de titre de la fenêtre, comme le reste de l'écran (Windows 10 20H1 et suivants). */
void solo_dark_title_bar(SDL_Window* window, bool dark) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!window || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS) return;
    typedef HRESULT(WINAPI * SetAttribute)(HWND, DWORD, LPCVOID, DWORD);
    static const SetAttribute set = [] {
        const HMODULE dll = LoadLibraryW(L"dwmapi.dll");
        return dll ? (SetAttribute)(void*)GetProcAddress(dll, "DwmSetWindowAttribute") : (SetAttribute) nullptr;
    }();
    const BOOL on = dark;
    if (set) set(info.info.win.window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof(on));
}
#endif
