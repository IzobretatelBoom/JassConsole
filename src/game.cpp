#include "game.h"
#include "exec.h"
#include "jass.h"
#include <cstring>

namespace game {

static UINT g_msgExec = 0;
static UINT g_msgReady = 0;
static WNDPROC g_origProc = nullptr;
static HWND g_gameWnd = nullptr;

void InitMessages() {
    if (!g_msgExec) g_msgExec = RegisterWindowMessageW(L"JassConsole.Exec.v2");
    if (!g_msgReady) g_msgReady = RegisterWindowMessageW(L"JassConsole.Ready.v2");
}

HWND Window() { return g_gameWnd; }

static BOOL CALLBACK EnumProc(HWND hwnd, LPARAM lParam) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;

    char cls[128] = {0};
    GetClassNameA(hwnd, cls, sizeof(cls));
    if (strcmp(cls, "Warcraft III") != 0) return TRUE;

    *reinterpret_cast<HWND*>(lParam) = hwnd;
    return FALSE;
}

HWND FindGameWindow() {
    HWND found = nullptr;
    EnumWindows(EnumProc, (LPARAM)&found);
    return found;
}

struct CommandBox {
    std::wstring command;
    std::wstring result;
};

static LRESULT CALLBACK GameWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_msgExec) {
        CommandBox* box = reinterpret_cast<CommandBox*>(lp);
        if (box) {
            box->result = ExecuteCommand(box->command);
        }
        return 0;
    }
    if (msg == g_msgReady) {
        bool* out = reinterpret_cast<bool*>(lp);
        if (out) *out = jass::GameReady();
        return 0;
    }
    return CallWindowProcW(g_origProc, hwnd, msg, wp, lp);
}

bool Hook(HWND wnd) {
    if (!wnd) return false;
    if (g_gameWnd == wnd && g_origProc) return true;

    g_origProc = (WNDPROC)SetWindowLongW(wnd, GWLP_WNDPROC, (LONG)GameWndProc);
    if (!g_origProc) return false;
    g_gameWnd = wnd;
    return true;
}

bool Execute(const std::wstring& command, std::wstring& result, DWORD timeoutMs) {
    if (!g_msgExec) InitMessages();
    if (!g_gameWnd || !IsWindow(g_gameWnd)) {
        HWND found = FindGameWindow();
        if (!found) return false;
        if (!Hook(found)) return false;
    }

    // Heap boxes are intentionally leaked if the game thread does not respond
    // in time, because it may still process the queued message afterwards.
    CommandBox* box = new CommandBox;
    box->command = command;

    DWORD_PTR out = 0;
    LRESULT lr = SendMessageTimeoutW(g_gameWnd, g_msgExec, 0, (LPARAM)box,
                                     SMTO_ABORTIFHUNG | SMTO_BLOCK, timeoutMs, &out);

    if (lr == 0) {
        // Do not free: the game thread may still touch this box.
        return false;
    }
    result = std::move(box->result);
    delete box;
    return true;
}

bool IsReady() {
    if (!g_msgReady) InitMessages();
    if (!g_gameWnd || !IsWindow(g_gameWnd)) {
        HWND found = FindGameWindow();
        if (!found) return false;
        if (!Hook(found)) return false;
    }
    bool ready = false;
    DWORD_PTR out = 0;
    LRESULT ok = SendMessageTimeoutW(g_gameWnd, g_msgReady, 0, (LPARAM)&ready,
                                     SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &out);
    return ok != 0 && ready;
}

} // namespace game
