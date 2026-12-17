#include "jass.h"

namespace jass {

static unsigned g_base = 0;

// Offsets for Warcraft III 1.26.0.6401 (game.dll)
static const unsigned OFF_MAKE_STRING   = 0x3BAA20; // ecx = const char* -> string id
static const unsigned OFF_GET_SUBSYSTEM = 0x449D10; // ecx = string manager index -> subsystem
static const unsigned OFF_STRING_MGR    = 0xAB65F4; // global: string manager
static const unsigned OFF_GET_LOCAL_PL = 0x3BBB60;
static const unsigned OFF_CREATE_GROUP  = 0x3D2900;
static const unsigned OFF_DESTROY_GROUP = 0x3C3FA0;
static const unsigned OFF_ENUM_SELECTED = 0x3CE590;
static const unsigned OFF_FIRST_OF_GROUP= 0x3C4460;

typedef DWORD(__cdecl* F0)();
typedef DWORD(__cdecl* F1)(DWORD);
typedef DWORD(__cdecl* F2)(DWORD, DWORD);
typedef DWORD(__cdecl* F3)(DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F4)(DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F5)(DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F6)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F7)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F8)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F9)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F10)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F11)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__cdecl* F12)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);

extern "C" DWORD __cdecl CallEcxRaw(DWORD fn, DWORD arg);
__declspec(naked) DWORD __cdecl CallEcxRaw(DWORD fn, DWORD arg) {
    __asm {
        mov ecx, [esp+8]
        mov eax, [esp+4]
        jmp eax
    }
}

extern "C" DWORD __cdecl CallEcx1Raw(DWORD fn, DWORD ecxArg, DWORD arg);
__declspec(naked) DWORD __cdecl CallEcx1Raw(DWORD fn, DWORD ecxArg, DWORD arg) {
    __asm {
        mov eax, [esp+4]
        mov ecx, [esp+8]
        push dword ptr [esp+12]
        call eax
        ret
    }
}
static DWORD CallIntRaw(unsigned rva, const DWORD* a, int n) {
    DWORD fn = g_base + rva;
    switch (n) {
    case 0:  return ((F0)fn)();
    case 1:  return ((F1)fn)(a[0]);
    case 2:  return ((F2)fn)(a[0], a[1]);
    case 3:  return ((F3)fn)(a[0], a[1], a[2]);
    case 4:  return ((F4)fn)(a[0], a[1], a[2], a[3]);
    case 5:  return ((F5)fn)(a[0], a[1], a[2], a[3], a[4]);
    case 6:  return ((F6)fn)(a[0], a[1], a[2], a[3], a[4], a[5]);
    case 7:  return ((F7)fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
    case 8:  return ((F8)fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
    case 9:  return ((F9)fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]);
    case 10: return ((F10)fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]);
    case 11: return ((F11)fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10]);
    case 12: return ((F12)fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11]);
    }
    return 0;
}

bool Init() {
    g_base = (unsigned)(DWORD)GetModuleHandleA("game.dll");
    return g_base != 0;
}

unsigned BaseAddress() { return g_base; }

bool CallInt(unsigned rva, const DWORD* args, int argc, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = CallIntRaw(rva, args, argc);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool CallEcxInt(unsigned rva, DWORD arg, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = CallEcxRaw(g_base + rva, arg);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool CallEcx1Int(unsigned rva, DWORD ecxArg, DWORD arg, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = CallEcx1Raw(g_base + rva, ecxArg, arg);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

typedef DWORD(__fastcall* FC2)(DWORD, DWORD);
typedef DWORD(__fastcall* FC3)(DWORD, DWORD, DWORD);
typedef DWORD(__fastcall* FC4)(DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__fastcall* FC5)(DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(__fastcall* FC6)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);

extern "C" DWORD __cdecl RawFastCall2(DWORD fn, DWORD a1, DWORD a2);
__declspec(naked) DWORD __cdecl RawFastCall2(DWORD, DWORD, DWORD) {
    __asm {
        mov eax, [esp+4]
        mov ecx, [esp+8]
        mov edx, [esp+12]
        call eax
        ret
    }
}

extern "C" DWORD __cdecl RawFastCall3(DWORD fn, DWORD a1, DWORD a2, DWORD a3);
__declspec(naked) DWORD __cdecl RawFastCall3(DWORD, DWORD, DWORD, DWORD) {
    __asm {
        mov eax, [esp+4]
        mov ecx, [esp+8]
        mov edx, [esp+12]
        push dword ptr [esp+16]
        call eax
        ret
    }
}

extern "C" DWORD __cdecl RawFastCall4(DWORD fn, DWORD a1, DWORD a2, DWORD a3, DWORD a4);
__declspec(naked) DWORD __cdecl RawFastCall4(DWORD, DWORD, DWORD, DWORD, DWORD) {
    __asm {
        mov eax, [esp+4]
        mov ecx, [esp+8]
        mov edx, [esp+12]
        push dword ptr [esp+20]
        push dword ptr [esp+20]
        call eax
        ret
    }
}

extern "C" DWORD __cdecl RawFastCall5(DWORD fn, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5);
__declspec(naked) DWORD __cdecl RawFastCall5(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD) {
    __asm {
        mov eax, [esp+4]
        mov ecx, [esp+8]
        mov edx, [esp+12]
        push dword ptr [esp+24]
        push dword ptr [esp+24]
        push dword ptr [esp+24]
        call eax
        ret
    }
}

extern "C" DWORD __cdecl RawFastCall6(DWORD fn, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD a6);
__declspec(naked) DWORD __cdecl RawFastCall6(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD) {
    __asm {
        mov eax, [esp+4]
        mov ecx, [esp+8]
        mov edx, [esp+12]
        push dword ptr [esp+28]
        push dword ptr [esp+28]
        push dword ptr [esp+28]
        push dword ptr [esp+28]
        call eax
        ret
    }
}

bool FastCall2(unsigned rva, DWORD a1, DWORD a2, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = RawFastCall2(g_base + rva, a1, a2);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool FastCall3(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = RawFastCall3(g_base + rva, a1, a2, a3);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool FastCall4(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = RawFastCall4(g_base + rva, a1, a2, a3, a4);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool FastCall5(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = RawFastCall5(g_base + rva, a1, a2, a3, a4, a5);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool FastCall6(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD a6, DWORD& out) {
    if (!g_base) return false;
    __try {
        out = RawFastCall6(g_base + rva, a1, a2, a3, a4, a5, a6);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

DWORD MakeString(const char* utf8) {
    if (!g_base || !utf8) return 0;
    DWORD r = 0;
    __try {
        r = CallEcxRaw(g_base + OFF_MAKE_STRING, (DWORD)utf8);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        r = 0;
    }
    return r;
}

DWORD CStrFromId(DWORD id) {
    if (!g_base || !id) return 0;
    DWORD r = 0;
    __try {
        DWORD mgr = *(DWORD*)(g_base + OFF_STRING_MGR);
        if (!mgr) return 0;
        DWORD idx = *(DWORD*)(mgr + 8);
        DWORD subsystem = CallEcxRaw(g_base + OFF_GET_SUBSYSTEM, idx);
        if (!subsystem) return 0;
        DWORD pool = *(DWORD*)(subsystem + 0x2874);
        if (!pool) return 0;
        DWORD count = *(DWORD*)(pool + 4);
        DWORD arr = *(DWORD*)(pool + 8);
        if (!arr || id >= count) return 0;
        r = arr + id * 16;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        r = 0;
    }
    return r;
}

bool StringText(DWORD id, std::string& out) {
    if (!id) { out.clear(); return true; }
    static char buf[65536];
    bool ok = false;
    __try {
        DWORD cs = CStrFromId(id);
        if (cs) {
            DWORD impl = *(DWORD*)(cs + 8);
            if (impl) {
                const char* p = *(const char**)(impl + 0x1C);
                if (p) {
                    size_t i = 0;
                    while (p[i] && i + 1 < sizeof(buf)) { buf[i] = p[i]; ++i; }
                    buf[i] = 0;
                    ok = true;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    if (ok) out.assign(buf);
    else out.clear();
    return ok;
}

bool GameReady() {
    DWORD lp = 0;
    if (!CallInt(OFF_GET_LOCAL_PL, nullptr, 0, lp)) return false;
    return lp != 0;
}

bool SelectedUnit(DWORD& out) {
    out = 0;
    DWORD lp = 0;
    if (!CallInt(OFF_GET_LOCAL_PL, nullptr, 0, lp) || !lp) return false;
    DWORD group = 0;
    if (!CallInt(OFF_CREATE_GROUP, nullptr, 0, group) || !group) return false;
    DWORD enumArgs[3] = { group, lp, 0 };
    DWORD tmp = 0;
    bool ok = CallInt(OFF_ENUM_SELECTED, enumArgs, 3, tmp);
    DWORD firstArgs[1] = { group };
    if (ok) ok = CallInt(OFF_FIRST_OF_GROUP, firstArgs, 1, out);
    DWORD destroyArgs[1] = { group };
    CallInt(OFF_DESTROY_GROUP, destroyArgs, 1, tmp);
    return ok && out != 0;
}

} // namespace jass
