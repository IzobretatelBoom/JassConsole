#include "terminal.h"
#include "exec.h"
#include "game.h"
#include "jass.h"
#include "uiframe.h"
#include <string>
#include <vector>
#include <cctype>
#include <algorithm>
#include <cwchar>
#include <map>

namespace term {

static HINSTANCE g_hinst = nullptr;
static HWND g_consoleWnd = nullptr;
static HANDLE g_out = nullptr;
static HANDLE g_in = nullptr;
static HHOOK g_keyboardHook = nullptr;
static HHOOK g_mouseHook = nullptr;
static UINT g_hotkey = VK_F8;
static bool g_hotkeyDown = false;
static UINT g_uiHotkey = VK_F7;
static bool g_uiHotkeyDown = false;
static bool g_historyDown = false;
static bool g_historyConsumed = false;
static bool g_pageUpDown = false;
static bool g_pageDownDown = false;
static std::map<UINT, std::wstring> g_cmdHotkeys;
static std::map<UINT, bool> g_cmdHotkeyDown;
static std::wstring g_logPath;

// Executes one console line (also used by JassConsole.cmd and by script files).
static void RunConsoleLine(const std::wstring& line, int depth, bool echo);

// ------------------------------------------------------------------ utils

static std::wstring TrimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && s[a] <= L' ') ++a;
    while (b > a && s[b - 1] <= L' ') --b;
    return s.substr(a, b - a);
}

static std::wstring LowerW(std::wstring s) {
    for (wchar_t& c : s) c = (wchar_t)towlower(c);
    return s;
}

// Removes a // line comment, but keeps // inside "strings".
static std::wstring StripLineComment(const std::wstring& s) {
    bool inString = false;
    bool escaped = false;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        wchar_t c = s[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (c == L'\\') escaped = true;
            else if (c == L'"') inString = false;
            continue;
        }
        if (c == L'"') {
            inString = true;
            continue;
        }
        if (c == L'/' && s[i + 1] == L'/') return s.substr(0, i);
    }
    return s;
}

static std::wstring Widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static void WriteLogFile(const std::wstring& text) {
    if (g_logPath.empty()) return;
    static bool created = false;
    HANDLE h = CreateFileW(g_logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    if (!created && GetFileSize(h, nullptr) == 0) {
        static const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
        WriteFile(h, bom, 3, &written, nullptr);
        created = true;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string u8(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), &u8[0], n, nullptr, nullptr);
    WriteFile(h, u8.data(), (DWORD)u8.size(), &written, nullptr);
    CloseHandle(h);
}

void Write(const std::wstring& text) {
    if (g_out) {
        DWORD written = 0;
        WriteConsoleW(g_out, text.data(), (DWORD)text.size(), &written, nullptr);
    }
    WriteLogFile(text);
}

static void WriteLogOnly(const std::wstring& text) {
    WriteLogFile(text);
}

// ------------------------------------------------------------------ config

static UINT ParseHotkey(std::wstring s, UINT fallback = VK_F8) {
    for (wchar_t& c : s) c = (wchar_t)towupper(c);
    if (s.size() >= 2 && s[0] == L'F' && iswdigit(s[1])) {
        int n = _wtoi(s.c_str() + 1);
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (s == L"HOME") return VK_HOME;
    if (s == L"END") return VK_END;
    if (s == L"INSERT") return VK_INSERT;
    if (s == L"DELETE") return VK_DELETE;
    if (s == L"PAUSE") return VK_PAUSE;
    if (s == L"TAB") return VK_TAB;
    if (s == L"SCROLL") return VK_SCROLL;
    if (s == L"`" || s == L"~") return VK_OEM_3;
    if (s.size() == 1) {
        SHORT vk = VkKeyScanW(s[0]);
        if (vk != -1) return (UINT)(vk & 0xFF);
    }
    return fallback;
}

static std::wstring ExeDirectory() {
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path(exe);
    size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? L"" : path.substr(0, slash + 1);
}

static void LoadCommandHotkeys(const std::wstring& iniPath) {
    g_cmdHotkeys.clear();
    g_cmdHotkeyDown.clear();
    wchar_t buf[4096] = {0};
    DWORD n = GetPrivateProfileSectionW(L"hotkeys", buf, 4096, iniPath.c_str());
    size_t pos = 0;
    while (pos < n) {
        std::wstring entry(&buf[pos]);
        if (entry.empty()) break;
        pos += entry.size() + 1;
        size_t eq = entry.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = TrimW(entry.substr(0, eq));
        std::wstring val = TrimW(entry.substr(eq + 1));
        if (key.empty() || val.empty()) continue;
        UINT vk = ParseHotkey(key, 0);
        if (!vk) continue;
        if (vk == g_hotkey || vk == g_uiHotkey) continue;
        g_cmdHotkeys[vk] = val;
    }
}

static void LoadConfig() {
    std::wstring dir = ExeDirectory();
    std::wstring iniPath = dir + L"JassConsole.ini";
    g_logPath = dir + L"JassConsole.log";

    if (GetFileAttributesW(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        const char* def =
            "[settings]\n"
            "; Key that shows/hides the console (F1..F12, HOME, END, INSERT, `)\n"
            "Hotkey=F8\n"
            "; Key that shows/hides the in-game overlay\n"
            "UiHotkey=F7\n"
            "; In-game overlay position and size (0..1, origin bottom-left)\n"
            "UiX=0.24\n"
            "UiY=0.44\n"
            "UiWidth=0.31\n"
            "UiHeight=0.28\n"
            "UiWrapWidth=72\n"
            "; Text color RRGGBB (empty = stock)\n"
            "UiColor=\n"
            "; Console font size\n"
            "FontSize=18\n"
            "; 1 = keep the console hidden on game start, 0 = show it immediately\n"
            "StartHidden=1\n"
            "; Natives blocked at startup (comma-separated), e.g. SetDayNightModels\n"
            "; BlockNatives=SetDayNightModels\n"
            "BlockNatives=\n"
            "\n"
            "[hotkeys]\n"
            "; F9=run MyScript\n";
        HANDLE h = CreateFileW(iniPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(h, def, (DWORD)strlen(def), &written, nullptr);
            CloseHandle(h);
        }
    }

    wchar_t buf[64] = {0};
    GetPrivateProfileStringW(L"settings", L"Hotkey", L"F8", buf, 64, iniPath.c_str());
    g_hotkey = ParseHotkey(buf);

    GetPrivateProfileStringW(L"settings", L"UiHotkey", L"F7", buf, 64, iniPath.c_str());
    g_uiHotkey = ParseHotkey(buf, VK_F7);
    LoadCommandHotkeys(iniPath);

    int fontSize = GetPrivateProfileIntW(L"settings", L"FontSize", 18, iniPath.c_str());
    if (fontSize < 10) fontSize = 10;
    if (fontSize > 40) fontSize = 40;

    if (g_out) {
        CONSOLE_FONT_INFOEX fi;
        memset(&fi, 0, sizeof(fi));
        fi.cbSize = sizeof(fi);
        fi.nFont = 0;
        fi.dwFontSize.X = 0;
        fi.dwFontSize.Y = (SHORT)fontSize;
        fi.FontFamily = FF_MODERN;
        fi.FontWeight = FW_NORMAL;
        wcscpy_s(fi.FaceName, L"Consolas");
        SetCurrentConsoleFontEx(g_out, FALSE, &fi);
    }
}

// ------------------------------------------------------------------ window

static void ShowConsole() {
    if (!g_consoleWnd) return;
    ShowWindow(g_consoleWnd, SW_SHOW);
    SetForegroundWindow(g_consoleWnd);
}

static void HideConsole() {
    HWND gw = game::Window();
    if (gw && IsWindow(gw)) SetForegroundWindow(gw);
    if (g_consoleWnd) ShowWindow(g_consoleWnd, SW_HIDE);
}

// ------------------------------------------------------------------ hotkey

static LRESULT CALLBACK LowLevelKeyboard(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        KBDLLHOOKSTRUCT* k = reinterpret_cast<KBDLLHOOKSTRUCT*>(lp);
        bool down = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
        bool up = (wp == WM_KEYUP || wp == WM_SYSKEYUP);
        if (k->vkCode == g_hotkey) {
            // Do not steal the key from other applications.
            HWND fg = GetForegroundWindow();
            HWND gw = game::Window();
            bool ours = (fg == g_consoleWnd) || (gw && fg == gw);
            if (!ours) return CallNextHookEx(g_keyboardHook, code, wp, lp);

            if (down) {
                if (!g_hotkeyDown) {
                    g_hotkeyDown = true;
                    if (IsWindowVisible(g_consoleWnd)) HideConsole();
                    else ShowConsole();
                }
                return 1;
            }
            if (up) {
                g_hotkeyDown = false;
                return 1;
            }
        }
        if (k->vkCode == g_uiHotkey) {
            HWND fg = GetForegroundWindow();
            HWND gw = game::Window();
            bool ours = (fg == g_consoleWnd) || (gw && fg == gw);
            if (!ours) return CallNextHookEx(g_keyboardHook, code, wp, lp);

            if (down) {
                if (!g_uiHotkeyDown) {
                    g_uiHotkeyDown = true;
                    std::wstring ignored;
                    game::Execute(L"__ui_toggle", ignored, 5000);
                }
                return 1;
            }
            if (up) {
                g_uiHotkeyDown = false;
                return 1;
            }
        }
        auto cmdHot = g_cmdHotkeys.find(k->vkCode);
        if (cmdHot != g_cmdHotkeys.end()) {
            HWND fg = GetForegroundWindow();
            HWND gw = game::Window();
            if (gw && fg == gw) {
                if (down) {
                    if (!g_cmdHotkeyDown[k->vkCode]) {
                        g_cmdHotkeyDown[k->vkCode] = true;
                        std::wstring ignored;
                        game::Execute(L"__ui_cmd " + cmdHot->second, ignored, 5000);
                    }
                    return 1;
                }
                if (up) {
                    g_cmdHotkeyDown[k->vkCode] = false;
                    return 1;
                }
            }
        }
        if (k->vkCode == VK_UP) {
            HWND fg = GetForegroundWindow();
            HWND gw = game::Window();
            if (gw && fg == gw) {
                if (down) {
                    if (!g_historyDown) {
                        g_historyDown = true;
                        if (uiframe::ChatActive()) {
                            std::wstring out;
                            if (game::Execute(L"__ui_history", out, 1000) && out == L"1") {
                                g_historyConsumed = true;
                                return 1;
                            }
                        }
                    } else if (g_historyConsumed) {
                        return 1;
                    }
                } else if (up) {
                    bool consumed = g_historyConsumed;
                    g_historyDown = false;
                    g_historyConsumed = false;
                    if (consumed) return 1;
                }
            }
        }
        if (k->vkCode == VK_PRIOR || k->vkCode == VK_NEXT) {
            HWND fg = GetForegroundWindow();
            HWND gw = game::Window();
            if (gw && fg == gw && uiframe::Visible() && !uiframe::ChatActive()) {
                bool pageUp = (k->vkCode == VK_PRIOR);
                bool& held = pageUp ? g_pageUpDown : g_pageDownDown;
                if (down) {
                    if (!held) {
                        held = true;
                        std::wstring ignored;
                        game::Execute(pageUp ? L"__ui_scroll_page 1" : L"__ui_scroll_page -1",
                                     ignored, 1000);
                    }
                    return 1;
                }
                if (up) {
                    held = false;
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(g_keyboardHook, code, wp, lp);
}

static LRESULT CALLBACK LowLevelMouse(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == WM_MOUSEWHEEL) {
        MSLLHOOKSTRUCT* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lp);
        HWND fg = GetForegroundWindow();
        HWND gw = game::Window();
        if (gw && fg == gw && uiframe::Visible() && !uiframe::ChatActive()) {
            int delta = GET_WHEEL_DELTA_WPARAM(ms->mouseData);
            int lines = (delta / WHEEL_DELTA) * 3;
            if (lines != 0) {
                wchar_t cmd[64];
                swprintf_s(cmd, L"__ui_scroll %d", lines);
                std::wstring ignored;
                game::Execute(cmd, ignored, 1000);
            }
            return 1;
        }
    }
    return CallNextHookEx(g_mouseHook, code, wp, lp);
}

static DWORD WINAPI HotkeyThread(LPVOID) {
    g_keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboard, g_hinst, 0);
    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouse, g_hinst, 0);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

// Watches for JassConsole.cmd and executes its lines one by one.
static DWORD WINAPI FileWatcherThread(LPVOID) {
    const std::wstring path = ExeDirectory() + L"JassConsole.cmd";
    for (;;) {
        Sleep(700);
        bool ready = game::Window() && game::IsReady();
        static DWORD readySince = 0;
        if (!ready) readySince = 0;
        else if (!readySince) readySince = GetTickCount();
        if (ready && readySince && GetTickCount() - readySince > 12000 &&
            !uiframe::Initialized()) {
            static DWORD lastUiTry = 0;
            DWORD now = GetTickCount();
            if (now - lastUiTry > 5000) {
                lastUiTry = now;
                std::wstring ignored;
                game::Execute(L"__ui_init", ignored, 10000);
            }
        }
        if (ready) {
            static DWORD lastMapPoll = 0;
            DWORD now = GetTickCount();
            if (now - lastMapPoll > 1000) {
                lastMapPoll = now;
                std::wstring ignored;
                game::Execute(L"__map_poll", ignored, 1500);
            }
        }
        if (ready && HasWatches()) {
            static DWORD lastWatch = 0;
            DWORD now = GetTickCount();
            if (now - lastWatch > 700) {
                lastWatch = now;
                std::wstring ignored;
                game::Execute(L"__ui_watch", ignored, 2000);
            }
        }
        if (ready && uiframe::Initialized()) {
            static DWORD lastUiRefresh = 0;
            DWORD now = GetTickCount();
            if (now - lastUiRefresh > 3000) {
                lastUiRefresh = now;
                std::wstring ignored;
                game::Execute(L"__ui_refresh", ignored, 5000);
            }
        }
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        if (!ready) {
            static DWORD lastNotice = 0;
            DWORD now = GetTickCount();
            if (now - lastNotice > 3000) {
                lastNotice = now;
                WriteLogOnly(L"[watcher] JassConsole.cmd is waiting for a loaded map\r\n");
            }
            continue;
        }

        std::wstring work = path + L".work";
        if (!MoveFileExW(path.c_str(), work.c_str(), MOVEFILE_REPLACE_EXISTING)) continue;

        std::string data;
        HANDLE h = CreateFileW(work.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER sz;
            sz.QuadPart = 0;
            GetFileSizeEx(h, &sz);
            if (sz.QuadPart > 0 && sz.QuadPart < 1024 * 1024) {
                data.resize((size_t)sz.QuadPart);
                DWORD read = 0;
                ReadFile(h, &data[0], (DWORD)data.size(), &read, nullptr);
                data.resize(read);
            }
            CloseHandle(h);
        }
        if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
            (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
            data.erase(0, 3);
        }

        Write(L"\r\n--- JassConsole.cmd ---\r\n");
        std::wstring text = Widen(data);
        size_t pos = 0;
        while (pos < text.size()) {
            size_t nl = text.find(L'\n', pos);
            std::wstring line = (nl == std::wstring::npos) ? text.substr(pos)
                                                           : text.substr(pos, nl - pos);
            pos = (nl == std::wstring::npos) ? text.size() : nl + 1;
            while (!line.empty() && (line.back() == L'\r' || line.back() == L'\n')) line.pop_back();
            line = TrimW(StripLineComment(line));
            if (line.empty() || line[0] == L'#' || line[0] == L';') continue;

            RunConsoleLine(line, 0, true);
        }
        Write(L"--- end ---\r\n");
        DeleteFileW(work.c_str());
    }
    return 0;
}

// ------------------------------------------------------------------ screen

static void ClearScreen() {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(g_out, &info)) return;
    DWORD cells = info.dwSize.X * info.dwSize.Y;
    DWORD written = 0;
    COORD home = {0, 0};
    FillConsoleOutputCharacterW(g_out, L' ', cells, home, &written);
    FillConsoleOutputAttribute(g_out, info.wAttributes, cells, home, &written);
    SetConsoleCursorPosition(g_out, home);
}

// ------------------------------------------------------------------ command dispatch

// One console command. `echo` is true for batch/script lines (the line is shown
// before execution) and false for interactive input (the terminal already
// echoed what the user typed).
static void RunConsoleLine(const std::wstring& line, int depth, bool echo) {
    CommandIO io;
    io.output = [](const std::wstring& s) { Write(s); };
    io.clear = []() { ClearScreen(); };
    io.hide = []() { HideConsole(); };
    io.execute = [](const std::wstring& cmd) -> std::wstring {
        std::wstring result;
        if (!game::Execute(cmd, result, 20000))
            return L"[!] Warcraft III window not found or the game is not responding.\r\n";
        return result;
    };
    ExecuteConsoleLine(line, depth, io, echo);
}

// ------------------------------------------------------------------ input

static std::vector<std::wstring> g_cmdHistory;
static size_t g_cmdHistoryPos = 0;

static void ConsoleOut(const std::wstring& s) {
    if (!g_out || s.empty()) return;
    DWORD written = 0;
    WriteConsoleW(g_out, s.data(), (DWORD)s.size(), &written, nullptr);
}

static void ConsoleChar(wchar_t ch) {
    if (!g_out) return;
    DWORD written = 0;
    WriteConsoleW(g_out, &ch, 1, &written, nullptr);
}

static void RedrawInput(std::wstring& line, const std::wstring& newLine) {
    ConsoleOut(std::wstring(line.size(), L'\b'));
    ConsoleOut(newLine);
    if (newLine.size() < line.size()) {
        std::wstring pad(line.size() - newLine.size(), L' ');
        ConsoleOut(pad);
        ConsoleOut(std::wstring(pad.size(), L'\b'));
    }
    line = newLine;
}

static std::wstring ReadLine() {
    std::wstring line;
    std::wstring draft;
    g_cmdHistoryPos = g_cmdHistory.size();

    struct Completion {
        bool active = false;
        size_t start = 0;
        std::wstring prefix;
        std::vector<std::wstring> cands;
        size_t index = 0;
    } comp;

    for (;;) {
        INPUT_RECORD rec;
        DWORD n = 0;
        if (!ReadConsoleInputW(g_in, &rec, 1, &n)) {
            Sleep(10);
            continue;
        }
        if (n == 0 || rec.EventType != KEY_EVENT) continue;
        KEY_EVENT_RECORD& k = rec.Event.KeyEvent;
        if (!k.bKeyDown) {
            if (k.wVirtualKeyCode == VK_TAB || k.wVirtualKeyCode == VK_UP ||
                k.wVirtualKeyCode == VK_DOWN) {
                // key-up of handled keys
            }
            continue;
        }

        WORD vk = k.wVirtualKeyCode;

        if (vk == VK_RETURN) {
            ConsoleOut(L"\r\n");
            std::wstring stored = TrimW(line);
            if (!stored.empty() && (g_cmdHistory.empty() || g_cmdHistory.back() != stored)) {
                g_cmdHistory.push_back(stored);
                if (g_cmdHistory.size() > 100) g_cmdHistory.erase(g_cmdHistory.begin());
            }
            return line;
        }
        if (vk == VK_BACK) {
            comp.active = false;
            if (!line.empty()) {
                line.pop_back();
                ConsoleOut(L"\b \b");
            }
            continue;
        }
        if (vk == VK_ESCAPE) {
            comp.active = false;
            if (!line.empty()) RedrawInput(line, L"");
            continue;
        }
        if (vk == VK_UP || vk == VK_DOWN) {
            comp.active = false;
            if (g_cmdHistory.empty()) continue;
            if (vk == VK_UP) {
                if (g_cmdHistoryPos == 0) continue;
                if (g_cmdHistoryPos == g_cmdHistory.size()) draft = line;
                --g_cmdHistoryPos;
            } else {
                if (g_cmdHistoryPos >= g_cmdHistory.size()) continue;
                ++g_cmdHistoryPos;
            }
            std::wstring next = (g_cmdHistoryPos == g_cmdHistory.size())
                                    ? draft
                                    : g_cmdHistory[g_cmdHistoryPos];
            RedrawInput(line, next);
            continue;
        }
        if (vk == VK_TAB) {
            size_t start = line.find_last_of(L" \t");
            start = (start == std::wstring::npos) ? 0 : start + 1;
            std::wstring token = line.substr(start);

            bool cycling = comp.active && comp.start == start;
            if (cycling) {
                bool found = false;
                for (const std::wstring& c : comp.cands) {
                    if (c == token) { found = true; break; }
                }
                if (!found) cycling = false;
            }
            if (!cycling) {
                comp.cands = CompleteConsoleToken(token);
                comp.start = start;
                comp.prefix = token;
                comp.index = 0;
                comp.active = true;
                if (comp.cands.empty()) {
                    comp.active = false;
                    ConsoleOut(L"\a");
                    continue;
                }
            } else {
                comp.index = (comp.index + 1) % comp.cands.size();
            }
            std::wstring newLine = line.substr(0, start) + comp.cands[comp.index];
            RedrawInput(line, newLine);
            continue;
        }

        wchar_t ch = k.uChar.UnicodeChar;
        if (ch != 0 && ch >= 0x20 && ch != 0x7F) {
            comp.active = false;
            line.push_back(ch);
            ConsoleChar(ch);
        }
    }
}

static void Banner() {
    Write(L"JASS Console for Warcraft III 1.26\r\n");
    Write(L"Type 'help' for the command list. Press F8 to show/hide this window.\r\n\r\n");
}

// ------------------------------------------------------------------ public

bool Start(HINSTANCE hinst) {
    g_hinst = hinst;
    if (!AllocConsole()) return false;

    g_consoleWnd = GetConsoleWindow();
    SetConsoleTitleW(L"JASS Console - Warcraft III");
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    g_in = GetStdHandle(STD_INPUT_HANDLE);

    // Make sure the console cannot be closed with the X button (it would kill the game).
    if (g_consoleWnd) {
        HMENU menu = GetSystemMenu(g_consoleWnd, FALSE);
        if (menu) DeleteMenu(menu, SC_CLOSE, MF_BYCOMMAND);
    }

    // Larger scrollback buffer.
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(g_out, &info) && info.dwSize.Y < 3000) {
        COORD size = {info.dwSize.X, 3000};
        SetConsoleScreenBufferSize(g_out, size);
    }

    // Custom line editor (history/tab completion): disable cooked input/echo.
    DWORD mode = 0;
    if (GetConsoleMode(g_in, &mode)) {
        mode |= ENABLE_PROCESSED_INPUT;
        mode &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_QUICK_EDIT_MODE);
        SetConsoleMode(g_in, mode);
    }
    mode = 0;
    if (GetConsoleMode(g_out, &mode)) {
        mode |= ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT;
        SetConsoleMode(g_out, mode);
    }

    LoadConfig();
    CreateDirectoryW((ExeDirectory() + L"Scripts").c_str(), nullptr);

    int startHidden = GetPrivateProfileIntW(L"settings", L"StartHidden", 1,
                                            (ExeDirectory() + L"JassConsole.ini").c_str());
    if (startHidden) ShowWindow(g_consoleWnd, SW_HIDE);

    HANDLE hookThread = CreateThread(nullptr, 0, HotkeyThread, nullptr, 0, nullptr);
    if (hookThread) CloseHandle(hookThread);

    HANDLE watcher = CreateThread(nullptr, 0, FileWatcherThread, nullptr, 0, nullptr);
    if (watcher) CloseHandle(watcher);

    Banner();
    return true;
}

void Run() {
    for (;;) {
        Write(L">> ");
        std::wstring line = ReadLine();
        std::wstring cmd = TrimW(StripLineComment(line));
        if (cmd.empty()) continue;
        WriteLogOnly(cmd + L"\r\n");
        RunConsoleLine(cmd, 0, false);
    }
}

} // namespace term
