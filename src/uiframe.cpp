#include "uiframe.h"
#include "jass.h"
#include "terminal.h"
#include "exec.h"
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <vector>

#pragma comment(lib, "advapi32.lib")

namespace uiframe {

static DWORD g_gameUI = 0;
static int g_nextId = 7100;

static DWORD g_panel = 0, g_output = 0;
static DWORD g_overlayUI = 0;
static bool g_overlayVisible = true;
static std::vector<std::string> g_lines;
static std::vector<std::string> g_history;
static size_t g_historyIndex = 0;
static std::string g_lastRecalled;
static bool g_hookInstalled = false;
static DWORD g_trampoline = 0;
static bool g_bypassChatHook = false;
static float g_uiX = 0.32f, g_uiY = 0.30f, g_uiW = 0.36f, g_uiH = 0.30f;
static int g_wrapWidth = 72;
static std::string g_uiColor;
static std::string g_renderedText;
static size_t g_scroll = 0;
static const size_t kMaxHistory = 2000;

static DWORD FloatBits(float f) {
    DWORD d = 0;
    memcpy(&d, &f, 4);
    return d;
}

static std::string ToGameText(const std::string& utf8) {
    if (utf8.empty()) return utf8;
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    if (n <= 0) return utf8;
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), &w[0], n);
    int m = WideCharToMultiByte(CP_ACP, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (m <= 0) return utf8;
    std::string a(m, '\0');
    WideCharToMultiByte(CP_ACP, 0, w.data(), (int)w.size(), &a[0], m, nullptr, nullptr);
    return a;
}

static bool Init() {
    if (!jass::BaseAddress()) return false;
    if (g_gameUI && !IsBadReadPtr((void*)g_gameUI, 4)) return true;
    DWORD p = 0;
    if (!jass::FastCall2(0x300710, 0, 0, p)) return false;
    g_gameUI = p;
    return g_gameUI != 0;
}

static bool LoadFDF(const char* filename) {
    if (!jass::BaseAddress() || !filename || !*filename || !g_gameUI) return false;

    DWORD stringMgr = jass::BaseAddress() + 0xACD214;
    DWORD fdfTable = jass::BaseAddress() + 0xACD264;
    DWORD status = jass::BaseAddress() + 0xA8C804;
    DWORD r = 0;

    __try {
        if (!IsBadReadPtr((void*)(stringMgr + 0x14), 4) &&
            *(DWORD*)(stringMgr + 0x14) < 0xFFFF) {
            jass::FastCall3(0x5CA9B0, stringMgr, 0, 0xFFFF, r);
        }
        if (!IsBadReadPtr((void*)(fdfTable + 0x14), 4) &&
            *(DWORD*)(fdfTable + 0x14) < 0xFFFF) {
            jass::FastCall3(0x5D5650, fdfTable, 0, 0xFFFF, r);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }

    return jass::FastCall4(0x5D8DE0, (DWORD)filename, stringMgr, fdfTable, status, r);
}

static bool Hide(DWORD frame);

static DWORD Create(const char* baseFrame, DWORD parent, int id) {
    if (!baseFrame || !*baseFrame) return 0;
    if (!parent) parent = g_gameUI;
    if (!parent) return 0;
    if (id == 0) id = ++g_nextId;
    DWORD f = 0;
    if (!jass::FastCall5(0x5C9560, (DWORD)baseFrame, parent, 0, 0, (DWORD)id, f))
        return 0;
    if (f) Hide(f);
    return f;
}

static bool SetTextRaw(DWORD frame, const char* text) {
    bool ok = false;
    __try {
        DWORD vt = *(DWORD*)frame;
        DWORD b = jass::BaseAddress();
        DWORD p = frame;
        bool area = false;

        if (vt == b + 0x96F0E8 || vt == b + 0x96F114 ||
            vt == b + 0x959FE0 || vt == b + 0x95A00C) {
            p = *(DWORD*)(frame + 0x1E4);
        } else if (vt == b + 0x96E9B4 || vt == b + 0x96E988 ||
                   vt == b + 0x95A564 || vt == b + 0x95A538) {
            p = frame;
        } else if (vt == b + 0x96EFD4 || vt == b + 0x96EFAC) {
            p = frame;
            area = true;
        } else {
            p = 0;
        }

        if (p) {
            DWORD r = 0;
            if (area)
                ok = jass::FastCall3(0x61E090, p, 0, (DWORD)text, r);
            else
                ok = jass::FastCall3(0x611D40, p, 0, (DWORD)text, r);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    return ok;
}

static bool SetText(DWORD frame, const std::string& utf8) {
    if (!frame) return false;
    std::string text = ToGameText(utf8);
    return SetTextRaw(frame, text.c_str());
}

static bool SetPoint(DWORD frame, int point, float x, float y) {
    if (!frame) return false;
    DWORD r = 0;
    // CLayoutFrame is embedded at +0xB4 for TEXT/BACKDROP/EDITBOX/TEXTAREA frames.
    return jass::FastCall6(0x6061B0, frame + 0xB4, 0, (DWORD)point,
                           FloatBits(x), FloatBits(y), 1, r);
}

static bool ClearPoints(DWORD frame) {
    if (!frame) return false;
    DWORD r = 0;
    return jass::FastCall2(0x606270, frame + 0xB4, 0, r);
}

static bool SetSize(DWORD frame, float width, float height) {
    if (!frame) return false;
    // SetCLayoutFrameWidth/Height take the embedded CLayoutFrame pointer.
    DWORD layout = frame + 0xB4;
    DWORD r = 0;
    if (!jass::FastCall3(0x605D90, layout, 0, FloatBits(width), r)) return false;
    return jass::FastCall3(0x605DB0, layout, 0, FloatBits(height), r);
}

static bool Show(DWORD frame) {
    if (!frame) return false;
    DWORD r = 0;
    return jass::FastCall2(0x5FE690, frame, 0, r);
}

static bool Hide(DWORD frame) {
    if (!frame) return false;
    DWORD r = 0;
    return jass::FastCall2(0x5FE6F0, frame, 0, r);
}

// ------------------------------------------------------------------ overlay

static std::wstring FromGameText(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static std::string ToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string r(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n, nullptr, nullptr);
    return r;
}

static std::wstring FromUtf8(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring r(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n);
    return r;
}

static size_t MaxOverlayLines() {
    int n = (int)((g_uiH * 0.90f) / 0.0165f);
    if (n < 1) n = 1;
    if (n > 40) n = 40;
    return (size_t)n;
}

static void AddOverlayLine(const std::string& line) {
    g_lines.push_back(line);
    if (g_lines.size() > kMaxHistory) {
        size_t drop = g_lines.size() - kMaxHistory;
        g_lines.erase(g_lines.begin(), g_lines.begin() + drop);
        if (g_scroll > drop) g_scroll -= drop;
        else g_scroll = 0;
    }
    // When scrolled back, keep the visible window on the same lines.
    if (g_scroll > 0) ++g_scroll;
}

static void RefreshOverlayText() {
    if (!g_output) return;
    size_t total = g_lines.size();
    size_t vis = MaxOverlayLines();
    size_t maxScroll = (total > vis) ? (total - vis) : 0;
    if (g_scroll > maxScroll) g_scroll = maxScroll;
    size_t end = total - g_scroll;
    size_t start = (end > vis) ? (end - vis) : 0;

    std::string text;
    for (size_t i = start; i < end; ++i) {
        if (i > start) text += "|n";
        text += g_lines[i];
    }
    if (!text.empty() && !g_uiColor.empty())
        text = "|cff" + g_uiColor + text + "|r";
    if (text == g_renderedText) return;
    if (SetText(g_output, text)) g_renderedText = text;
}

void Print(const std::wstring& text) {
    int wrap = g_wrapWidth;
    if (wrap < 10) wrap = 10;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos)
                                                       : text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        while ((int)line.size() > wrap) {
            size_t cut = (size_t)wrap;
            // Do not split a UTF-16 surrogate pair.
            if (cut > 0 && cut < line.size() &&
                line[cut - 1] >= 0xD800 && line[cut - 1] <= 0xDBFF) {
                --cut;
                if (cut == 0) cut = (size_t)wrap;
            }
            AddOverlayLine(ToUtf8(line.substr(0, cut)));
            line.erase(0, cut);
        }
        AddOverlayLine(ToUtf8(line));
        if (nl == std::wstring::npos) break;
        pos = nl + 1;
    }
    RefreshOverlayText();
}

void ScrollLines(int delta) {
    if (!g_output) return;
    long long s = (long long)g_scroll + delta;
    if (s < 0) s = 0;
    size_t total = g_lines.size();
    size_t vis = MaxOverlayLines();
    size_t maxScroll = (total > vis) ? (total - vis) : 0;
    if ((unsigned long long)s > maxScroll) s = (long long)maxScroll;
    g_scroll = (size_t)s;
    RefreshOverlayText();
}

void ScrollPage(int pages) {
    ScrollLines(pages * (int)MaxOverlayLines());
}

void ScrollTop() {
    if (!g_output) return;
    size_t total = g_lines.size();
    size_t vis = MaxOverlayLines();
    g_scroll = (total > vis) ? (total - vis) : 0;
    RefreshOverlayText();
}

void ScrollBottom() {
    g_scroll = 0;
    RefreshOverlayText();
}

bool Visible() {
    return g_overlayVisible && g_output != 0;
}

bool CopyOverlay() {
    std::wstring text;
    for (size_t i = 0; i < g_lines.size(); ++i) {
        if (i) text += L"\r\n";
        text += FromUtf8(g_lines[i]);
    }
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    bool ok = false;
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        void* p = GlobalLock(h);
        if (p) {
            memcpy(p, text.c_str(), bytes);
            GlobalUnlock(h);
            ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

static void EnableLocalFiles() {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Blizzard Entertainment\\Warcraft III",
                        0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        DWORD value = 1;
        RegSetValueExW(key, L"Allow Local Files", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&value), sizeof(value));
        RegCloseKey(key);
    }
}

static std::wstring GameDirectory() {
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path(exe);
    size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? L"" : path.substr(0, slash + 1);
}

static float IniFloat(const wchar_t* key, float def, const std::wstring& ini) {
    wchar_t buf[64] = {0};
    float v = def;
    GetPrivateProfileStringW(L"settings", key, L"", buf, 64, ini.c_str());
    if (buf[0]) v = (float)_wtof(buf);
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return v;
}

static void LoadUiConfig() {
    std::wstring ini = GameDirectory() + L"JassConsole.ini";
    g_uiX = IniFloat(L"UiX", 0.24f, ini);
    g_uiY = IniFloat(L"UiY", 0.44f, ini);
    g_uiW = IniFloat(L"UiWidth", 0.31f, ini);
    g_uiH = IniFloat(L"UiHeight", 0.28f, ini);
    if (g_uiW < 0.05f) g_uiW = 0.05f;
    if (g_uiH < 0.05f) g_uiH = 0.05f;

    g_wrapWidth = (int)GetPrivateProfileIntW(L"settings", L"UiWrapWidth", 72, ini.c_str());
    if (g_wrapWidth < 20) g_wrapWidth = 20;
    if (g_wrapWidth > 300) g_wrapWidth = 300;

    g_uiColor.clear();
    wchar_t cbuf[32] = {0};
    GetPrivateProfileStringW(L"settings", L"UiColor", L"", cbuf, 32, ini.c_str());
    std::wstring c = cbuf;
    bool ok = c.size() == 6;
    for (wchar_t ch : c) if (!iswxdigit(ch)) ok = false;
    if (ok) {
        g_uiColor.resize(6);
        for (int i = 0; i < 6; ++i) g_uiColor[i] = (char)c[i];
    }
}

static void WriteStockToc() {
    std::wstring dir = GameDirectory() + L"JassConsole";
    CreateDirectoryW(dir.c_str(), nullptr);

    // Remove the old custom FDF from the experimental build.
    DeleteFileW((dir + L"\\console.fdf").c_str());

    std::wstring path = dir + L"\\stock.toc";
    const char* data = "UI\\FrameDef\\UI\\EscMenuTemplates.fdf\r\n";
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(h, data, (DWORD)strlen(data), &written, nullptr);
        CloseHandle(h);
    }
}

void Prepare() {
    EnableLocalFiles();
    WriteStockToc();
    LoadUiConfig();
}

static int __cdecl HandleChatHookC(DWORD gameUI);

static int (__cdecl* g_chatHandler)(DWORD) = &HandleChatHookC;

extern "C" void __cdecl HookChat();
__declspec(naked) void __cdecl HookChat() {
    __asm {
        pushad
        pushfd
        mov eax, ecx
        push eax
        call dword ptr [g_chatHandler]
        add esp, 4
        test eax, eax
        jz pass_original
        popfd
        popad
        ret 4
    pass_original:
        popfd
        popad
        jmp dword ptr [g_trampoline]
    }
}

static bool InstallChatHook() {
    if (g_hookInstalled) return true;
    DWORD entry = jass::BaseAddress() + 0x2FC700;
    if (!entry) return false;

    DWORD tramp = (DWORD)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE,
                                      PAGE_EXECUTE_READWRITE);
    if (!tramp) return false;

    BYTE* t = (BYTE*)tramp;
    t[0] = 0x6A; t[1] = 0xFF;               // push -1
    t[2] = 0x68;                             // push imm32 (SEH handler)
    *(DWORD*)(t + 3) = *(DWORD*)(entry + 3);
    t[7] = 0xE9;                             // jmp entry+7
    *(DWORD*)(t + 8) = (entry + 7) - (tramp + 12);

    DWORD oldProtect = 0;
    if (!VirtualProtect((void*)entry, 7, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree((void*)tramp, 0, MEM_RELEASE);
        return false;
    }
    BYTE* e = (BYTE*)entry;
    e[0] = 0xE9;
    *(DWORD*)(e + 1) = (DWORD)&HookChat - (entry + 5);
    e[5] = 0x90;
    e[6] = 0x90;
    VirtualProtect((void*)entry, 7, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (void*)entry, 7);

    g_trampoline = tramp;
    g_hookInstalled = true;
    return true;
}

static void CloseChatEdit(DWORD bar) {
    DWORD edit = 0;
    __try {
        if (bar) edit = *(DWORD*)(bar + 0x1E0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        edit = 0;
    }
    DWORD r = 0;
    if (edit) jass::FastCall4(0x615B50, edit, 0, (DWORD)"", 1, r);
    if (bar) jass::FastCall3(0x341460, bar, 0, 0, r);
}

// Sends a real in-game chat message through the game's chat bar. This works
// even when the external console has focus, unlike synthetic WM_KEYDOWN/WM_CHAR.
bool SendChat(const std::string& utf8) {
    DWORD p = 0;
    if (!jass::FastCall2(0x300710, 0, 0, p) || !p) return false;
    g_gameUI = p;

    if (IsBadReadPtr((void*)(g_gameUI + 0x3FC), 4)) return false;
    DWORD bar = *(DWORD*)(g_gameUI + 0x3FC);
    if (!bar || IsBadReadPtr((void*)(bar + 0x1E0), 4)) return false;
    DWORD edit = *(DWORD*)(bar + 0x1E0);
    if (!edit) return false;

    std::string text = ToGameText(utf8);
    DWORD r = 0;
    if (!jass::FastCall4(0x615B50, edit, 0, (DWORD)text.c_str(), 1, r)) return false;
    if (!jass::FastCall3(0x341460, bar, 0, 1, r)) return false;

    // Run the original send handler directly so ">> ..." is sent as normal
    // chat instead of being treated as a console command by the hook.
    g_bypassChatHook = true;
    bool ok = jass::FastCall3(0x2FC700, g_gameUI, 0, 0, r);
    g_bypassChatHook = false;
    return ok;
}

// Runs one overlay console command and prints its output into the overlay
// (and the log), using the same dispatcher as the external console.
void ExecuteOverlayCommand(const std::wstring& wcmd) {
    size_t a = 0, b = wcmd.size();
    while (a < b && wcmd[a] <= L' ') ++a;
    while (b > a && wcmd[b - 1] <= L' ') --b;
    std::wstring t = wcmd.substr(a, b - a);

    if (t == L"ui off") { SetVisible(false); return; }
    if (t == L"ui on") { SetVisible(true); return; }
    if (t == L"ui clear") { g_lines.clear(); g_scroll = 0; RefreshOverlayText(); return; }
    if (t == L"ui top") { ScrollTop(); return; }
    if (t == L"ui bottom") { ScrollBottom(); return; }
    if (t == L"ui copy") {
        std::wstring msg = CopyOverlay() ? L"overlay copied to clipboard\r\n"
                                         : L"[!] cannot copy to clipboard\r\n";
        Print(msg);
        term::Write(msg);
        return;
    }

    CommandIO io;
    io.output = [](const std::wstring& s) {
        Print(s);
        term::Write(s);
    };
    io.clear = []() {
        g_lines.clear();
        g_scroll = 0;
        RefreshOverlayText();
    };
    io.hide = []() {
        SetVisible(false);
    };
    io.execute = [](const std::wstring& c) -> std::wstring {
        return ExecuteCommand(c);
    };
    ExecuteConsoleLine(wcmd, 0, io, true);
}

static int __cdecl HandleChatHookC(DWORD gameUI) {
    if (!g_output || !gameUI) return 0;
    if (g_bypassChatHook) return 0;

    if (IsBadReadPtr((void*)(gameUI + 0x3FC), 4)) return 0;
    DWORD bar = *(DWORD*)(gameUI + 0x3FC);
    if (!bar) return 0;
    if (IsBadReadPtr((void*)(bar + 0x1DC), 4)) return 0;
    if (*(DWORD*)(bar + 0x1DC) == 0) return 0;

    DWORD textPtr = 0;
    if (!jass::FastCall2(0x341450, bar, 0, textPtr) || !textPtr) return 0;

    const char* s = (const char*)textPtr;
    std::string full = s;
    size_t first = full.find_first_not_of(" \t\r\n");
    size_t last = full.find_last_not_of(" \t\r\n");
    if (first == std::string::npos) full.clear();
    else full = full.substr(first, last - first + 1);

    if (!full.empty() && EventsEnabled() &&
        !(full.size() >= 2 && full[0] == '>' && full[1] == '>')) {
        std::wstring line = L"[event] chat: " + FromGameText(full) + L"\r\n";
        Print(line);
        term::Write(line);
    }

    if (!full.empty()) {
        if (g_history.empty() || g_history.back() != full) {
            g_history.push_back(full);
            if (g_history.size() > 50) g_history.erase(g_history.begin());
        }
        g_historyIndex = g_history.size();
        g_lastRecalled.clear();
    }

    while (*s == ' ' || *s == '\t') ++s;
    if (s[0] != '>' || s[1] != '>') return 0;
    s += 2;
    while (*s == ' ' || *s == '\t') ++s;

    std::string cmd = s;
    while (!cmd.empty() && (cmd.back() == ' ' || cmd.back() == '\t' ||
                            cmd.back() == '\r' || cmd.back() == '\n'))
        cmd.pop_back();

    std::wstring wcmd = FromGameText(cmd);
    term::Write(L"[ui] chat: " + wcmd + L"\r\n");
    ExecuteOverlayCommand(wcmd);

    CloseChatEdit(bar);
    return 1;
}

bool Ensure() {
    if (!Init()) return false;
    if (g_overlayUI == g_gameUI && g_output) return true;

    g_overlayUI = g_gameUI;
    g_panel = g_output = 0;
    g_lines.clear();
    g_renderedText.clear();
    g_scroll = 0;
    g_overlayVisible = true;

    EnableLocalFiles();
    WriteStockToc();
    LoadUiConfig();
    bool fdf = LoadFDF("JassConsole\\stock.toc");

    g_panel = Create("EscMenuControlBackdropTemplate", g_gameUI, 0);
    g_output = Create("EscMenuLabelTextTemplate", g_gameUI, 0);

    if (g_panel) {
        ClearPoints(g_panel);
        SetPoint(g_panel, 0, g_uiX, g_uiY);
        SetSize(g_panel, g_uiW, g_uiH);
        Show(g_panel);
    }
    if (g_output) {
        ClearPoints(g_output);
        SetPoint(g_output, 0,
                 g_uiX + g_uiW * 0.065f,
                 g_uiY - g_uiH * 0.03f);
        SetSize(g_output, g_uiW * 0.87f, g_uiH * 0.90f);
        Show(g_output);
    }
    if (!g_output) {
        static DWORD lastFailLog = 0;
        DWORD now = GetTickCount();
        if (now - lastFailLog > 60000) {
            lastFailLog = now;
            term::Write(L"[ui] in-game overlay failed: cannot create frames. "
                        L"Set 'Allow Local Files'=1 and restart the game once.\r\n");
        }
        return false;
    }

    {
        wchar_t buf[256];
        swprintf_s(buf, L"[ui] frames: ui=0x%08X panel=0x%08X out=0x%08X\r\n",
                   g_gameUI, g_panel, g_output);
        term::Write(buf);
    }

    InstallChatHook();
    SetVisible(true);
    Print(L"=== JASS CONSOLE ===");
    Print(L"Chat: >> command");
    if (!fdf) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            term::Write(L"[ui] warning: FDF was not loaded; restart the game once "
                        L"(Allow Local Files=1).\r\n");
        }
    } else {
        term::Write(L"[ui] in-game overlay ready\r\n");
    }
    return true;
}

bool Initialized() {
    return g_output != 0;
}

void SetVisible(bool visible) {
    g_overlayVisible = visible;
    DWORD frames[2] = {g_panel, g_output};
    for (int i = 0; i < 2; ++i) {
        if (!frames[i]) continue;
        if (visible) Show(frames[i]);
        else Hide(frames[i]);
    }
    if (visible) RefreshOverlayText();
}

void Toggle() {
    SetVisible(!g_overlayVisible);
}

void Refresh() {
    if (g_overlayVisible) SetVisible(true);
}

void Reload() {
    SetVisible(false);
    g_overlayUI = 0;
    g_panel = g_output = 0;
    g_renderedText.clear();
    g_lines.clear();
    Ensure();
}

bool ChatActive() {
    if (!g_gameUI) return false;
    if (IsBadReadPtr((void*)(g_gameUI + 0x3FC), 4)) return false;
    DWORD bar = *(DWORD*)(g_gameUI + 0x3FC);
    if (!bar || IsBadReadPtr((void*)(bar + 0x1DC), 4)) return false;
    return *(DWORD*)(bar + 0x1DC) != 0;
}

bool RecallHistory() {
    if (!g_gameUI || g_history.empty()) return false;
    if (IsBadReadPtr((void*)(g_gameUI + 0x3FC), 4)) return false;
    DWORD bar = *(DWORD*)(g_gameUI + 0x3FC);
    if (!bar || IsBadReadPtr((void*)(bar + 0x1DC), 4)) return false;
    if (*(DWORD*)(bar + 0x1DC) == 0) return false;
    if (IsBadReadPtr((void*)(bar + 0x1E0), 4)) return false;
    DWORD edit = *(DWORD*)(bar + 0x1E0);
    if (!edit) return false;

    DWORD cur = 0;
    if (jass::FastCall2(0x341450, bar, 0, cur) && cur) {
        const char* s = (const char*)cur;
        if (g_lastRecalled != s) g_historyIndex = g_history.size();
    }
    if (g_historyIndex == 0 || g_historyIndex > g_history.size())
        g_historyIndex = g_history.size();
    --g_historyIndex;
    const std::string& text = g_history[g_historyIndex];

    DWORD r = 0;
    jass::FastCall4(0x615B50, edit, 0, (DWORD)text.c_str(), 1, r);
    jass::FastCall3(0x341460, bar, 0, 1, r);
    g_lastRecalled = text;
    return true;
}

} // namespace uiframe
