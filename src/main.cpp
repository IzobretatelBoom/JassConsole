#include <windows.h>
#include "exec.h"
#include "game.h"
#include "jass.h"
#include "native_db.h"
#include "terminal.h"
#include "uiframe.h"

static HMODULE g_self = nullptr;

static DWORD WINAPI Worker(LPVOID) {
    jass::Init();
    uiframe::Prepare();
    db::Init();
    ApplyStartupBlocks();
    game::InitMessages();

    term::Start(g_self);

    // Wait for the Warcraft III window (it is usually created before plugins load).
    for (int i = 0; i < 600 && !game::Window(); ++i) {
        HWND wnd = game::FindGameWindow();
        if (wnd && game::Hook(wnd)) break;
        Sleep(100);
    }

    term::Run();
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = hModule;
        DisableThreadLibraryCalls(hModule);

        // Only activate inside Warcraft III.
        if (!GetModuleHandleA("game.dll")) return TRUE;

        HANDLE thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
