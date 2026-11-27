/* GB Solo Legacy — lancement d'un programme externe (jeux GBA).
 * Isolé ici : windows.h définit des macros qui entrent en collision avec les
 * noms des routines des jeux utilisés ailleurs. */
#include <string>

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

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
#endif
