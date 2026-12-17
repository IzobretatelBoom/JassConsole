#include "exec.h"
#include "jass.h"
#include "native_db.h"
#include "terminal.h"
#include "uiframe.h"
#include <windows.h>
#include <string>
#include <vector>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <cwctype>
#include <cwchar>

namespace {

std::wstring Widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string Narrow(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string r(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n, nullptr, nullptr);
    return r;
}

std::string Lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

static DWORD UjapiCStr(const std::string& s) {
    if (s.empty()) return 0;
    DWORD sid = jass::MakeString(s.c_str());
    return sid ? jass::CStrFromId(sid) : 0;
}

enum { VT_NULL = 0, VT_INT, VT_REAL, VT_STR };
enum { FMT_INT = 0, FMT_BOOL, FMT_HEX, FMT_REAL, FMT_STR };

struct Value {
    int type = VT_NULL;
    int fmt = FMT_INT;
    long long i = 0;
    float f = 0.0f;
    DWORD sid = 0;
    std::string raw; // raw UTF-8 string for values built off the game thread
};

struct ExecError {
    std::string msg;
    explicit ExecError(std::string m) : msg(std::move(m)) {}
};

std::map<std::string, Value> g_vars;

struct WatchItem {
    std::string name;
    int index = -1;
    std::wstring label;
    std::wstring last;
    bool valid = false;
};
std::vector<WatchItem> g_watches;
std::map<std::string, std::string> g_aliases; // lowercase name -> UTF-8 expansion
bool g_events = false;

struct BlockInfo {
    std::string name;
    DWORD addr;
    BYTE saved[3];
    DWORD oldProtect;
};
std::map<std::string, BlockInfo> g_blocks;

static bool BlockNative(const std::string& name, std::wstring& out) {
    const db::NativeDef* d = db::FindNative(name);
    if (!d) {
        out = L"[!] native not found: " + Widen(name);
        if (!GetModuleHandleA("UjAPI.dll"))
            out += L" (UjAPI.dll is not loaded; only game.dll natives are available)";
        else
            out += L" (block only works on native functions, not map script functions)";
        out += L"\r\n";
        return false;
    }
    std::string key = Lower(d->name);
    if (g_blocks.find(key) != g_blocks.end()) {
        out = L"[!] already blocked: " + Widen(d->name) + L"\r\n";
        return false;
    }
    DWORD addr = jass::BaseAddress() + d->rva;
    if (!addr) {
        out = L"[!] cannot patch " + Widen(d->name) + L"\r\n";
        return false;
    }

    DWORD oldProtect = 0;
    if (!VirtualProtect((void*)addr, 3, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        out = L"[!] VirtualProtect failed for " + Widen(d->name) + L"\r\n";
        return false;
    }

    BlockInfo bi;
    bi.name = d->name;
    bi.addr = addr;
    bi.oldProtect = oldProtect;
    memcpy(bi.saved, (void*)addr, 3);

    BYTE patch[3] = {0x31, 0xC0, 0xC3}; // xor eax,eax; ret
    memcpy((void*)addr, patch, 3);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, 3);

    DWORD tmp = 0;
    VirtualProtect((void*)addr, 3, oldProtect, &tmp);
    g_blocks[key] = bi;

    wchar_t buf[160];
    std::wstring wname = Widen(d->name);
    swprintf_s(buf, L"blocked %s (0x%08X)\r\n", wname.c_str(), addr);
    out = buf;
    return true;
}

static bool UnblockNative(const std::string& name, std::wstring& out) {
    std::string key = Lower(name);
    auto it = g_blocks.find(key);
    if (it == g_blocks.end()) {
        out = L"[!] not blocked: " + Widen(name) + L"\r\n";
        return false;
    }
    BlockInfo& bi = it->second;
    DWORD oldProtect = 0;
    if (!VirtualProtect((void*)bi.addr, 3, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        out = L"[!] VirtualProtect failed\r\n";
        return false;
    }
    memcpy((void*)bi.addr, bi.saved, 3);
    FlushInstructionCache(GetCurrentProcess(), (void*)bi.addr, 3);
    DWORD tmp = 0;
    VirtualProtect((void*)bi.addr, 3, bi.oldProtect, &tmp);

    wchar_t buf[160];
    std::wstring wname = Widen(bi.name);
    swprintf_s(buf, L"unblocked %s\r\n", wname.c_str());
    out = buf;
    g_blocks.erase(it);
    return true;
}

static std::wstring ListBlocked() {
    if (g_blocks.empty()) return L"no blocked functions\r\n";
    std::wstring out = L"blocked functions:\r\n";
    for (auto& kv : g_blocks) {
        wchar_t buf[160];
        std::wstring wname = Widen(kv.second.name);
        swprintf_s(buf, L"  %s  (0x%08X)\r\n", wname.c_str(), kv.second.addr);
        out += buf;
    }
    return out;
}

static std::wstring UnblockAll() {
    if (g_blocks.empty()) return L"no blocked functions\r\n";
    for (auto& kv : g_blocks) {
        BlockInfo& bi = kv.second;
        DWORD oldProtect = 0;
        if (VirtualProtect((void*)bi.addr, 3, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            memcpy((void*)bi.addr, bi.saved, 3);
            FlushInstructionCache(GetCurrentProcess(), (void*)bi.addr, 3);
            DWORD tmp = 0;
            VirtualProtect((void*)bi.addr, 3, bi.oldProtect, &tmp);
        }
    }
    g_blocks.clear();
    return L"all functions unblocked\r\n";
}

// Symbol value types: 4=int, 5=real, 6=string, 7=handle, 8=bool.
// Array types are 9..0xD and store elements of type (arrayType - 5).
static int DecodeSymbolValue(DWORD type, DWORD raw, Value& out, std::wstring& err) {
    switch (type) {
    case 4:
        out.type = VT_INT; out.fmt = FMT_INT; out.i = (long long)(int)raw;
        return 1;
    case 5: {
        out.type = VT_REAL; out.fmt = FMT_REAL;
        memcpy(&out.f, &raw, 4);
        return 1;
    }
    case 6:
        out.type = VT_STR; out.fmt = FMT_STR; out.sid = raw; out.i = (long long)raw;
        return 1;
    case 7:
        out.type = VT_INT; out.fmt = FMT_HEX; out.i = (long long)raw;
        return 1;
    case 8:
        out.type = VT_INT; out.fmt = FMT_BOOL; out.i = (raw != 0);
        return 1;
    }
    wchar_t buf[96];
    swprintf_s(buf, L"global has unsupported type 0x%X", type);
    err = buf;
    return -1;
}

// Returns the VM pointer or 0. Sets err on VM fault.
static DWORD GetVmInstance(std::wstring& err) {
    DWORD G = *(DWORD*)(jass::BaseAddress() + 0xAB65F4);
    DWORD idx = G ? *(DWORD*)(G + 8) : 0;
    DWORD vm = 0;
    if (!jass::CallEcxInt(0x449D10, idx, vm) || !vm) { err = L"no JASS instance"; return 0; }
    return vm;
}

// Returns the symbol-table entry for a global, or 0. Sets err on VM fault.
static DWORD GetSymbolTable(std::wstring& err) {
    DWORD vm = GetVmInstance(err);
    if (!vm) return 0;
    if (IsBadReadPtr((void*)(vm + 0x285C), 4)) { err = L"bad JASS instance"; return 0; }
    DWORD table = *(DWORD*)(vm + 0x285C);
    if (!table) { err = L"no script symbol table"; return 0; }
    return table;
}

static DWORD GetFunctionTable(std::wstring& err) {
    DWORD vm = GetVmInstance(err);
    if (!vm) return 0;
    if (IsBadReadPtr((void*)(vm + 0x2884), 4)) { err = L"bad JASS instance"; return 0; }
    DWORD table = *(DWORD*)(vm + 0x2884);
    if (!table) { err = L"no script function table"; return 0; }
    return table;
}

static DWORD FindGlobalEntryInTable(DWORD table, const std::string& name, std::wstring& err) {
    DWORD entry = 0;
    if (!jass::CallEcx1Int(0x42D560, table, (DWORD)name.c_str(), entry)) {
        err = L"symbol lookup fault"; return 0;
    }
    if (!entry || IsBadReadPtr((void*)entry, 0x24)) return 0;
    return entry;
}

static DWORD FindGlobalEntry(const std::string& name, std::wstring& err) {
    DWORD table = GetSymbolTable(err);
    if (!table) return 0;
    return FindGlobalEntryInTable(table, name, err);
}

struct RawSymbol {
    std::string name;
    DWORD type = 0;
    DWORD raw = 0;
};

// Walks a VM hash table: table+0x1C buckets, table+0x24 mask, bucket entry
// 12 bytes (head in +8), node +0x14 name, +0x18 type/FuncAddr.
static bool WalkTable(DWORD table, std::vector<RawSymbol>& out, size_t limit,
                      std::wstring& err) {
    out.clear();
    DWORD buckets = 0, mask = 0;
    if (IsBadReadPtr((void*)(table + 0x1C), 8)) {
        err = L"bad script symbol table";
        return false;
    }
    buckets = *(DWORD*)(table + 0x1C);
    mask = *(DWORD*)(table + 0x24);
    if (!buckets || mask > 0x100000) {
        err = L"unsupported symbol table layout";
        return false;
    }
    for (DWORD i = 0; i <= mask && out.size() < limit; ++i) {
        BYTE* b = (BYTE*)(buckets + i * 12);
        if (IsBadReadPtr(b, 12)) {
            err = L"bad symbol bucket";
            return false;
        }
        DWORD base = *(DWORD*)(b + 0);
        DWORD head = *(DWORD*)(b + 8);
        DWORD node = head;
        int guard = 0;
        while (node && guard++ < 10000 && out.size() < limit) {
            BYTE* e = (BYTE*)node;
            if (IsBadReadPtr(e, 0x24)) break;
            DWORD namePtr = *(DWORD*)(e + 0x14);
            DWORD type = *(DWORD*)(e + 0x18);
            // Bucket field0 is the offset base for the link field (observed 4,
            // so the next-node pointer lives at node+8).
            DWORD linkOff = (base <= 0x20) ? (base + 4) : 8;
            if (linkOff + 4 > 0x24) linkOff = 8;
            DWORD next = *(DWORD*)(e + linkOff);
            if (namePtr && !IsBadReadPtr((void*)namePtr, 1)) {
                char nb[256];
                int k = 0;
                const char* p = (const char*)namePtr;
                while (k < 255 && !IsBadReadPtr((void*)(p + k), 1) && p[k]) {
                    nb[k] = p[k];
                    ++k;
                }
                nb[k] = 0;
                if (k > 0) {
                    RawSymbol rs;
                    rs.name.assign(nb, (size_t)k);
                    rs.type = type;
                    rs.raw = *(DWORD*)(e + 0x20);
                    out.push_back(rs);
                }
            }
            node = next;
        }
    }
    return true;
}

static bool WalkSymbolTable(std::vector<RawSymbol>& out, size_t limit, std::wstring& err) {
    DWORD table = GetSymbolTable(err);
    if (!table) return false;
    return WalkTable(table, out, limit, err);
}

static bool WalkFunctionTable(std::vector<RawSymbol>& out, size_t limit, std::wstring& err) {
    DWORD table = GetFunctionTable(err);
    if (!table) return false;
    return WalkTable(table, out, limit, err);
}

// index < 0 means a plain scalar read; index >= 0 reads an array element.
static int LookupGlobalFromEntry(DWORD entry, const std::string& name, int index,
                                 Value& out, std::wstring& err) {
    DWORD type = *(DWORD*)(entry + 0x18);
    DWORD raw = *(DWORD*)(entry + 0x20);

    if (type >= 9 && type <= 0xD) {
        if (index < 0) {
            err = L"global '" + Widen(name) + L"' is an array; use " + Widen(name) + L"[index]";
            return -1;
        }
        DWORD elemRaw = 0;
        if (raw) {
            // JassArray: +0 vtable, +4 capacity (dwords), +8 size, +0xC data, +0x10 growth quantum.
            if (IsBadReadPtr((void*)raw, 0x14)) {
                err = L"bad array object for '" + Widen(name) + L"'";
                return -1;
            }
            DWORD size = *(DWORD*)(raw + 8);
            DWORD data = *(DWORD*)(raw + 0xC);
            if ((DWORD)index < size && data) {
                if (IsBadReadPtr((void*)(data + (DWORD)index * 4), 4)) {
                    err = L"bad array data for '" + Widen(name) + L"'";
                    return -1;
                }
                elemRaw = *(DWORD*)(data + (DWORD)index * 4);
            }
        }
        return DecodeSymbolValue(type - 5, elemRaw, out, err);
    }

    if (index >= 0) {
        err = L"global '" + Widen(name) + L"' is not an array";
        return -1;
    }
    return DecodeSymbolValue(type, raw, out, err);
}

static int LookupGlobal(const std::string& name, int index, Value& out, std::wstring& err) {
    DWORD entry = FindGlobalEntry(name, err);
    if (!entry) return err.empty() ? 0 : -1;
    return LookupGlobalFromEntry(entry, name, index, out, err);
}

static const wchar_t* SymbolTypeName(DWORD type) {
    switch (type) {
    case 4: return L"integer";
    case 5: return L"real";
    case 6: return L"string";
    case 7: return L"handle";
    case 8: return L"boolean";
    default: return L"value";
    }
}

static int EncodeSymbolValue(DWORD type, const Value& v, DWORD& raw, std::wstring& err) {
    switch (type) {
    case 4:
        if (v.type != VT_INT) { err = L"expected integer"; return -1; }
        raw = (DWORD)v.i;
        return 1;
    case 5: {
        float f = 0.0f;
        if (v.type == VT_REAL) f = v.f;
        else if (v.type == VT_INT) f = (float)v.i;
        else if (v.type == VT_NULL) f = 0.0f;
        else { err = L"expected real"; return -1; }
        memcpy(&raw, &f, 4);
        return 1;
    }
    case 6:
        if (v.type == VT_STR) {
            DWORD sid = v.sid;
            if (!sid) sid = jass::MakeString(v.raw.c_str());
            raw = sid;
            return 1;
        }
        if (v.type == VT_NULL) { raw = 0; return 1; }
        err = L"expected string";
        return -1;
    case 7:
        if (v.type == VT_INT) { raw = (DWORD)v.i; return 1; }
        if (v.type == VT_NULL) { raw = 0; return 1; }
        err = L"expected handle";
        return -1;
    case 8:
        if (v.type == VT_INT) { raw = v.i ? 1 : 0; return 1; }
        if (v.type == VT_NULL) { raw = 0; return 1; }
        err = L"expected boolean";
        return -1;
    }
    err = L"unsupported symbol type";
    return -1;
}

static int AssignGlobal(const std::string& name, int index, const Value& v, std::wstring& err) {
    DWORD entry = FindGlobalEntry(name, err);
    if (!entry) {
        if (err.empty()) err = L"unknown global '" + Widen(name) + L"'";
        return -1;
    }
    DWORD type = *(DWORD*)(entry + 0x18);
    DWORD raw = *(DWORD*)(entry + 0x20);

    if (type >= 9 && type <= 0xD) {
        if (index < 0) {
            err = L"global '" + Widen(name) + L"' is an array; use " + Widen(name) + L"[index]";
            return -1;
        }
        if (!raw) {
            err = L"array '" + Widen(name) + L"' is not allocated yet";
            return -1;
        }
        if (IsBadReadPtr((void*)raw, 0x14)) {
            err = L"bad array object for '" + Widen(name) + L"'";
            return -1;
        }
        DWORD size = *(DWORD*)(raw + 8);
        DWORD data = *(DWORD*)(raw + 0xC);
        if ((DWORD)index >= size || !data) {
            wchar_t buf[128];
            swprintf_s(buf, L"array index out of range for '%s' (size %u)",
                       Widen(name).c_str(), (unsigned)size);
            err = buf;
            return -1;
        }
        if (IsBadReadPtr((void*)(data + (DWORD)index * 4), 4)) {
            err = L"bad array data for '" + Widen(name) + L"'";
            return -1;
        }
        DWORD enc = 0;
        if (EncodeSymbolValue(type - 5, v, enc, err) != 1) {
            err = L"type mismatch for '" + Widen(name) + L"[]': " + err +
                  L" (array element is " + SymbolTypeName(type - 5) + L")";
            return -1;
        }
        *(DWORD*)(data + (DWORD)index * 4) = enc;
        return 1;
    }

    if (index >= 0) {
        err = L"global '" + Widen(name) + L"' is not an array";
        return -1;
    }
    DWORD enc = 0;
    if (EncodeSymbolValue(type, v, enc, err) != 1) {
        err = L"type mismatch for '" + Widen(name) + L"': " + err +
              L" (global is " + SymbolTypeName(type) + L")";
        return -1;
    }
    *(DWORD*)(entry + 0x20) = enc;
    return 1;
}

std::wstring FormatValue(const Value& v) {
    wchar_t buf[96];
    switch (v.fmt) {
    case FMT_BOOL:
        return v.i ? L"true" : L"false";
    case FMT_HEX:
        swprintf_s(buf, L"0x%08X", (unsigned)v.i);
        return buf;
    case FMT_REAL:
        swprintf_s(buf, L"%g", (double)v.f);
        return buf;
    case FMT_STR: {
        std::string t;
        if (v.sid) {
            if (jass::StringText(v.sid, t)) return L"\"" + Widen(t) + L"\"";
        } else {
            return L"\"" + Widen(v.raw) + L"\"";
        }
        swprintf_s(buf, L"<string #%u>", (unsigned)v.sid);
        return buf;
    }
    default:
        if (v.type == VT_NULL) return L"null";
        swprintf_s(buf, L"%lld", v.i);
        return buf;
    }
}

static const wchar_t* ArrayTypeName(DWORD type) {
    switch (type) {
    case 9: return L"integer array";
    case 0xA: return L"real array";
    case 0xB: return L"string array";
    case 0xC: return L"handle array";
    case 0xD: return L"boolean array";
    default: return L"array";
    }
}

static std::wstring ListGlobalsText(const std::string& prefix) {
    std::vector<RawSymbol> syms;
    std::wstring err;
    if (!WalkSymbolTable(syms, 50000, err)) return L"[!] " + err + L"\r\n";

    std::string pre = Lower(Trim(prefix));
    std::vector<RawSymbol> filtered;
    for (const RawSymbol& rs : syms) {
        if (rs.type < 4 || rs.type > 0xD) continue;
        if (!pre.empty() && Lower(rs.name).rfind(pre, 0) != 0) continue;
        filtered.push_back(rs);
    }
    std::sort(filtered.begin(), filtered.end(), [](const RawSymbol& a, const RawSymbol& b) {
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });

    if (filtered.empty()) {
        return pre.empty() ? L"no globals found\r\n"
                           : (L"no globals matching '" + Widen(pre) + L"'\r\n");
    }

    size_t limit = pre.empty() ? 200 : 500;
    wchar_t buf[128];
    swprintf_s(buf, L"globals: %u\r\n", (unsigned)filtered.size());
    std::wstring out = buf;
    size_t shown = 0;
    for (const RawSymbol& rs : filtered) {
        if (shown++ >= limit) {
            out += L"  ...\r\n";
            break;
        }
        if (rs.type >= 9 && rs.type <= 0xD) {
            DWORD size = 0;
            if (rs.raw && !IsBadReadPtr((void*)rs.raw, 0x10))
                size = *(DWORD*)(rs.raw + 8);
            swprintf_s(buf, L" [%u]", (unsigned)size);
            out += L"  " + Widen(rs.name) + L" : " + ArrayTypeName(rs.type) + buf + L"\r\n";
        } else {
            Value v;
            std::wstring derr;
            if (DecodeSymbolValue(rs.type, rs.raw, v, derr) == 1) {
                out += L"  " + Widen(rs.name) + L" = " + FormatValue(v) +
                       L"  (" + SymbolTypeName(rs.type) + L")\r\n";
            } else {
                out += L"  " + Widen(rs.name) + L"  (" + SymbolTypeName(rs.type) + L")\r\n";
            }
        }
    }
    return out;
}

static std::wstring ListFunctionsText(const std::string& prefix) {
    std::vector<RawSymbol> syms;
    std::wstring err;
    if (!WalkFunctionTable(syms, 50000, err)) return L"[!] " + err + L"\r\n";

    std::string pre = Lower(Trim(prefix));
    std::vector<std::string> names;
    for (const RawSymbol& rs : syms) {
        if (!pre.empty() && Lower(rs.name).rfind(pre, 0) != 0) continue;
        names.push_back(rs.name);
    }
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        return _stricmp(a.c_str(), b.c_str()) < 0;
    });
    names.erase(std::unique(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        return _stricmp(a.c_str(), b.c_str()) == 0;
    }), names.end());

    if (names.empty()) {
        return pre.empty() ? L"no functions found\r\n"
                           : (L"no functions matching '" + Widen(pre) + L"'\r\n");
    }

    size_t limit = pre.empty() ? 200 : 500;
    wchar_t buf[128];
    swprintf_s(buf, L"functions: %u\r\n", (unsigned)names.size());
    std::wstring out = buf;
    size_t shown = 0;
    for (const std::string& n : names) {
        if (shown++ >= limit) {
            out += L"  ...\r\n";
            break;
        }
        out += L"  " + Widen(n) + L"\r\n";
    }
    return out;
}

static bool ParseWatchToken(const std::string& token, std::string& name, int& index,
                            std::wstring& label) {
    std::string s = Trim(token);
    if (s.empty()) return false;
    index = -1;
    size_t lb = s.find('[');
    if (lb != std::string::npos) {
        if (s.back() != ']' || lb + 1 >= s.size()) return false;
        name = s.substr(0, lb);
        std::string idxs = s.substr(lb + 1, s.size() - lb - 2);
        if (idxs.empty()) return false;
        char* end = nullptr;
        long v = strtol(idxs.c_str(), &end, 10);
        if (!end || *end || v < 0 || v > 8191) return false;
        index = (int)v;
    } else {
        name = s;
    }
    if (name.empty()) return false;
    label = Widen(name);
    if (index >= 0) label += L"[" + std::to_wstring(index) + L"]";
    return true;
}

static std::wstring WatchAdd(const std::string& arg) {
    std::string a = Trim(arg);
    if (a.empty()) return L"[!] usage: watch <global> [global2 ...]\r\n";
    std::wstring out;
    size_t pos = 0;
    while (pos < a.size()) {
        while (pos < a.size() && (unsigned char)a[pos] <= ' ') ++pos;
        size_t start = pos;
        while (pos < a.size() && (unsigned char)a[pos] > ' ') ++pos;
        if (pos == start) break;
        std::string token = a.substr(start, pos - start);
        std::string name;
        int index = -1;
        std::wstring label;
        if (!ParseWatchToken(token, name, index, label)) {
            out += L"[!] bad watch target: " + Widen(token) + L"\r\n";
            continue;
        }
        Value v;
        std::wstring gerr;
        int r = LookupGlobal(name, index, v, gerr);
        if (r != 1) {
            if (r == 0) out += L"[!] unknown global: " + label + L"\r\n";
            else out += L"[!] " + gerr + L"\r\n";
            continue;
        }
        std::wstring val = FormatValue(v);
        bool found = false;
        for (WatchItem& w : g_watches) {
            if (w.name == name && w.index == index) {
                w.last = val;
                w.valid = true;
                found = true;
                break;
            }
        }
        if (!found) {
            WatchItem w;
            w.name = name;
            w.index = index;
            w.label = label;
            w.last = val;
            w.valid = true;
            g_watches.push_back(w);
        }
        out += L"watch: " + label + L" = " + val + L"\r\n";
    }
    return out;
}

static std::wstring WatchList() {
    if (g_watches.empty()) return L"no watched globals\r\n";
    std::wstring out = L"watched globals:\r\n";
    for (const WatchItem& w : g_watches) {
        out += L"  " + w.label + L" = " +
               (w.valid ? w.last : std::wstring(L"[not found]")) + L"\r\n";
    }
    return out;
}

static std::wstring WatchRemove(const std::string& arg) {
    std::string a = Trim(arg);
    if (a.empty()) return L"[!] usage: unwatch <global> [global2 ...]\r\n";
    std::wstring out;
    size_t pos = 0;
    while (pos < a.size()) {
        while (pos < a.size() && (unsigned char)a[pos] <= ' ') ++pos;
        size_t start = pos;
        while (pos < a.size() && (unsigned char)a[pos] > ' ') ++pos;
        if (pos == start) break;
        std::string token = a.substr(start, pos - start);
        std::string name;
        int index = -1;
        std::wstring label;
        if (!ParseWatchToken(token, name, index, label)) {
            out += L"[!] bad watch target: " + Widen(token) + L"\r\n";
            continue;
        }
        bool removed = false;
        for (size_t i = 0; i < g_watches.size();) {
            if (g_watches[i].name == name && g_watches[i].index == index) {
                g_watches.erase(g_watches.begin() + i);
                removed = true;
            } else {
                ++i;
            }
        }
        out += removed ? (L"unwatched " + label + L"\r\n")
                       : (L"[!] not watched: " + label + L"\r\n");
    }
    return out;
}

static std::wstring WatchClear() {
    if (g_watches.empty()) return L"no watched globals\r\n";
    g_watches.clear();
    return L"all watches cleared\r\n";
}

static std::wstring PollWatches() {
    std::wstring out;
    if (g_watches.empty()) return out;
    std::wstring terr;
    DWORD table = GetSymbolTable(terr);
    if (!table) return out;

    for (WatchItem& w : g_watches) {
        Value v;
        std::wstring gerr;
        DWORD entry = FindGlobalEntryInTable(table, w.name, gerr);
        int r = entry ? LookupGlobalFromEntry(entry, w.name, w.index, v, gerr)
                      : (gerr.empty() ? 0 : -1);
        if (r == 1) {
            std::wstring cur = FormatValue(v);
            if (!w.valid || cur != w.last) {
                w.valid = true;
                w.last = cur;
                out += L"[watch] " + w.label + L" = " + cur + L"\r\n";
            }
        } else if (w.valid) {
            w.valid = false;
            out += L"[watch] " + w.label + L" = [not found]\r\n";
        }
    }
    return out;
}

static bool BuildUjapiCall(const std::vector<Value>& args, std::string& sig, std::string& params) {
    sig.clear();
    params.clear();
    for (size_t i = 0; i < args.size(); ++i) {
        const Value& v = args[i];
        char t;
        if (v.type == VT_REAL) t = 'R';
        else if (v.type == VT_STR) t = 'S';
        else if (v.type == VT_INT && v.fmt == FMT_BOOL) t = 'B';
        else if (v.type == VT_INT && v.fmt == FMT_HEX) t = 'H';
        else if (v.type == VT_INT) t = 'I';
        else if (v.type == VT_NULL) t = 'H';
        else return false;

        sig += t;
        if (i) params += ',';
        char buf[64];
        switch (t) {
        case 'R':
            snprintf(buf, sizeof(buf), "%.9g", (double)v.f);
            params += buf;
            break;
        case 'B':
            params += (v.i ? "1" : "0");
            break;
        case 'S': {
            std::string text;
            if (v.sid) jass::StringText(v.sid, text);
            else text = v.raw;
            params += text;
            break;
        }
        case 'I':
        case 'H':
        default:
            params += std::to_string((long long)v.i);
            break;
        }
    }
    return true;
}

class Parser {
public:
    explicit Parser(const std::string& src) : s(src) {}

    std::wstring Run() {
        try {
            if (!jass::GameReady())
                throw ExecError("game is not ready: map is not loaded");
            for (;;) {
                skipWs();
                if (eof()) break;
                if (peek() == ';') { ++p; continue; }

                if (peek() == '$') {
                    size_t save = p;
                    ++p;
                    std::string name = readVarName();
                    skipWs();
                    if (peek() == '=') {
                        ++p;
                        Value v = parseExpr();
                        g_vars[name] = v;
                        out += L"$" + Widen(name) + L" = " + FormatValue(v) + L"\r\n";
                        continue;
                    }
                    p = save;
                }

                if (tryAssignment()) continue;

                lastVoid = false;
                Value v = parseExpr();
                if (!lastVoid) out += L"= " + FormatValue(v) + L"\r\n";
            }
        } catch (ExecError& e) {
            out += L"[!] " + Widen(e.msg) + L"\r\n";
        } catch (...) {
            out += L"[!] unknown execution error\r\n";
        }
        return out;
    }

private:
    const std::string& s;
    size_t p = 0;
    bool lastVoid = true;
    std::wstring out;

    bool eof() const { return p >= s.size(); }
    char peek() const { return p < s.size() ? s[p] : (char)0; }

    void skipWs() {
        for (;;) {
            while (p < s.size() && ((unsigned char)s[p] <= ' ')) ++p;
            if (p + 1 < s.size() && s[p] == '/' && s[p + 1] == '/') {
                while (p < s.size() && s[p] != '\n') ++p;
                continue;
            }
            if (p + 1 < s.size() && s[p] == '/' && s[p + 1] == '*') {
                p += 2;
                while (p + 1 < s.size() && !(s[p] == '*' && s[p + 1] == '/')) ++p;
                if (p + 1 < s.size()) p += 2;
                continue;
            }
            break;
        }
    }

    void expect(char c, const char* what) {
        if (peek() != c) {
            std::string m = "expected '";
            m += c;
            m += "' ";
            m += what;
            throw ExecError(m);
        }
        ++p;
    }

    std::string readIdent() {
        if (!(isalpha((unsigned char)peek()) || peek() == '_'))
            throw ExecError("expected an identifier");
        size_t start = p;
        while (p < s.size() && (isalnum((unsigned char)s[p]) || s[p] == '_')) ++p;
        return s.substr(start, p - start);
    }

    // Console/script variables may also be positional: $1, $2, ...
    std::string readVarName() {
        if (!(isalnum((unsigned char)peek()) || peek() == '_'))
            throw ExecError("expected a variable name");
        size_t start = p;
        while (p < s.size() && (isalnum((unsigned char)s[p]) || s[p] == '_')) ++p;
        return s.substr(start, p - start);
    }

    // Handles:
    //   global = expr
    //   global[index] = expr
    //   set global expr
    //   set global[index] = expr
    bool tryAssignment() {
        size_t save = p;
        bool setForm = false;
        if (isalpha((unsigned char)peek()) || peek() == '_') {
            size_t start = p;
            std::string first = readIdent();
            if (Lower(first) == "set" && p < s.size() && (unsigned char)s[p] <= ' ') {
                skipWs();
                if (!(isalpha((unsigned char)peek()) || peek() == '_')) {
                    p = save;
                    return false;
                }
                setForm = true;
            } else {
                p = start;
            }
        } else {
            return false;
        }

        if (!setForm) {
            // Cheap look-ahead: only treat this as an assignment if there is a
            // top-level '=' after the identifier (and optional [index]).
            size_t q = p;
            while (q < s.size() && (isalnum((unsigned char)s[q]) || s[q] == '_')) ++q;
            while (q < s.size() && (unsigned char)s[q] <= ' ') ++q;
            if (q < s.size() && s[q] == '[') {
                int depth = 0;
                bool closed = false;
                for (; q < s.size(); ++q) {
                    if (s[q] == '[') ++depth;
                    else if (s[q] == ']' && --depth == 0) { ++q; closed = true; break; }
                }
                if (!closed) return false;
                while (q < s.size() && (unsigned char)s[q] <= ' ') ++q;
            }
            if (q >= s.size() || s[q] != '=') return false;
        }

        std::string name = readIdent();
        skipWs();
        int index = -1;
        if (peek() == '[') {
            ++p;
            Value iv = parseIndexExpr();
            skipWs();
            expect(']', "after array index");
            if (iv.type != VT_INT)
                throw ExecError("array index must be an integer");
            if (iv.i < 0)
                throw ExecError("array index must be non-negative");
            if (iv.i > 8191)
                throw ExecError("array index out of range (0..8191)");
            index = (int)iv.i;
        }
        skipWs();

        if (!setForm) {
            if (peek() != '=') {
                p = save;
                return false;
            }
            ++p;
        } else if (peek() == '=') {
            ++p;
        }

        Value v = parseExpr();
        std::wstring gerr;
        if (AssignGlobal(name, index, v, gerr) != 1)
            throw ExecError(Narrow(gerr));

        std::wstring label = Widen(name);
        if (index >= 0) label += L"[" + std::to_wstring(index) + L"]";
        out += label + L" = " + FormatValue(v) + L"\r\n";
        return true;
    }

    Value parseExpr() {
        skipWs();
        char c = peek();
        if (c == '(') {
            ++p;
            Value v = parseExpr();
            skipWs();
            expect(')', "after expression");
            return v;
        }
        if (c == '"') return parseString();
        if (c == '\'') return parseFourCC();
        if (c == '$') {
            ++p;
            std::string n = readVarName();
            auto it = g_vars.find(n);
            if (it == g_vars.end())
                throw ExecError("variable $" + n + " is not defined");
            return it->second;
        }
        if (c == '-' || c == '.' || isdigit((unsigned char)c)) return parseNumber();
        if (isalpha((unsigned char)c) || c == '_') {
            std::string name = readIdent();
            skipWs();
            if (peek() == '(') return parseCall(name);

            int index = -1;
            if (peek() == '[') {
                ++p;
                Value iv = parseIndexExpr();
                skipWs();
                expect(']', "after array index");
                if (iv.type != VT_INT)
                    throw ExecError("array index must be an integer");
                if (iv.i < 0)
                    throw ExecError("array index must be non-negative");
                if (iv.i > 8191)
                    throw ExecError("array index out of range (0..8191)");
                index = (int)iv.i;
            }

            std::string low = Lower(name);
            if (low == "true")  { Value v; v.type = VT_INT; v.fmt = FMT_BOOL; v.i = 1; return v; }
            if (low == "false") { Value v; v.type = VT_INT; v.fmt = FMT_BOOL; v.i = 0; return v; }
            if (low == "null")  { return Value(); }
            const db::ConstDef* cdef = db::FindConst(name);
            if (cdef) {
                if (index >= 0)
                    throw ExecError("'" + name + "' is a constant, not an array");
                Value v;
                if (cdef->kind == 1) { v.type = VT_REAL; v.fmt = FMT_REAL; v.f = (float)cdef->val; }
                else { v.type = VT_INT; v.fmt = FMT_INT; v.i = (long long)cdef->val; }
                return v;
            }
            {
                Value gv;
                std::wstring gerr;
                int gr = LookupGlobal(name, index, gv, gerr);
                if (gr == 1) return gv;
                if (gr < 0) throw ExecError(Narrow(gerr));
            }
            throw ExecError("unknown function or constant '" + name + "'. Try: find " + name);
        }
        throw ExecError("expected a value");
    }

    Value parseIndexAtom() {
        skipWs();
        if (peek() == '(') {
            ++p;
            Value v = parseIndexExpr();
            skipWs();
            expect(')', "after index expression");
            return v;
        }
        return parseExpr();
    }

    Value indexArith(const Value& a, char op, const Value& b) {
        bool an = (a.type == VT_INT || a.type == VT_REAL);
        bool bn = (b.type == VT_INT || b.type == VT_REAL);
        if (!an || !bn)
            throw ExecError("array index arithmetic requires numbers");
        if (a.type == VT_INT && b.type == VT_INT) {
            long long x = a.i, y = b.i;
            if ((op == '/' || op == '%') && y == 0)
                throw ExecError("division by zero in array index");
            long long r = 0;
            switch (op) {
            case '+': r = x + y; break;
            case '-': r = x - y; break;
            case '*': r = x * y; break;
            case '/': r = x / y; break;
            default:  r = x % y; break;
            }
            Value v; v.type = VT_INT; v.fmt = FMT_INT; v.i = r;
            return v;
        }
        double x = (a.type == VT_REAL) ? (double)a.f : (double)a.i;
        double y = (b.type == VT_REAL) ? (double)b.f : (double)b.i;
        if ((op == '/' || op == '%') && y == 0.0)
            throw ExecError("division by zero in array index");
        double r = 0;
        switch (op) {
        case '+': r = x + y; break;
        case '-': r = x - y; break;
        case '*': r = x * y; break;
        case '/': r = x / y; break;
        default:  r = fmod(x, y); break;
        }
        Value v; v.type = VT_REAL; v.fmt = FMT_REAL; v.f = (float)r;
        return v;
    }

    Value parseIndexMul() {
        Value v = parseIndexAtom();
        for (;;) {
            skipWs();
            char op = peek();
            if (op != '*' && op != '/' && op != '%') break;
            ++p;
            Value r = parseIndexAtom();
            v = indexArith(v, op, r);
        }
        return v;
    }

    Value parseIndexExpr() {
        Value v = parseIndexMul();
        for (;;) {
            skipWs();
            char op = peek();
            if (op != '+' && op != '-') break;
            ++p;
            Value r = parseIndexMul();
            v = indexArith(v, op, r);
        }
        return v;
    }

    Value parseNumber() {
        size_t start = p;
        bool neg = false;
        if (peek() == '-') { neg = true; ++p; }
        bool isReal = false;

        if (p + 1 < s.size() && s[p] == '0' && (s[p + 1] == 'x' || s[p + 1] == 'X')) {
            p += 2;
            size_t hs = p;
            while (p < s.size() && isxdigit((unsigned char)s[p])) ++p;
            if (hs == p) throw ExecError("bad hex number");
            std::string digits = s.substr(hs, p - hs);
            unsigned long long v = strtoull(digits.c_str(), nullptr, 16);
            Value val; val.type = VT_INT; val.fmt = FMT_INT;
            val.i = neg ? -(long long)v : (long long)v;
            return val;
        }

        while (p < s.size() && isdigit((unsigned char)s[p])) ++p;
        if (peek() == '.') { isReal = true; ++p; while (p < s.size() && isdigit((unsigned char)s[p])) ++p; }
        if (peek() == 'e' || peek() == 'E') {
            isReal = true; ++p;
            if (peek() == '+' || peek() == '-') ++p;
            while (p < s.size() && isdigit((unsigned char)s[p])) ++p;
        }

        std::string text = s.substr(start, p - start);
        if (text.empty() || text == "-") throw ExecError("bad number");
        Value v;
        if (isReal) {
            v.type = VT_REAL; v.fmt = FMT_REAL;
            v.f = (float)atof(text.c_str());
        } else {
            v.type = VT_INT; v.fmt = FMT_INT;
            v.i = _strtoi64(text.c_str(), nullptr, 10);
        }
        return v;
    }

    Value parseString() {
        expect('"', "at the beginning of a string");
        std::string r;
        for (;;) {
            if (eof()) throw ExecError("unterminated string");
            char c = s[p++];
            if (c == '"') break;
            if (c == '\\') {
                if (eof()) throw ExecError("unterminated string");
                char e = s[p++];
                switch (e) {
                case 'n': r += '\n'; break;
                case 'r': r += '\r'; break;
                case 't': r += '\t'; break;
                case '\\': r += '\\'; break;
                case '"': r += '"'; break;
                default: r += e; break;
                }
            } else {
                r += c;
            }
        }
        Value v;
        v.type = VT_STR;
        v.fmt = FMT_STR;
        v.sid = jass::MakeString(r.c_str());
        return v;
    }

    Value parseFourCC() {
        expect('\'', "at the beginning of fourcc");
        std::string code;
        if (p + 4 > s.size()) throw ExecError("fourcc must contain 4 characters");
        for (int i = 0; i < 4; ++i) code += s[p++];
        expect('\'', "at the end of fourcc");
        unsigned v = ((unsigned char)code[0] << 24) |
                     ((unsigned)code[1] << 16) |
                     ((unsigned)code[2] << 8) |
                     (unsigned char)code[3];
        Value val; val.type = VT_INT; val.fmt = FMT_INT; val.i = (long long)(int)v;
        return val;
    }

    DWORD toArg(const Value& v, char t, float* realSlot) {
        switch (t) {
        case 'R':
            if (v.type == VT_REAL) { *realSlot = v.f; return (DWORD)realSlot; }
            if (v.type == VT_INT) { *realSlot = (float)v.i; return (DWORD)realSlot; }
            if (v.type == VT_NULL) { *realSlot = 0.0f; return (DWORD)realSlot; }
            break;
        case 'S':
            if (v.type == VT_STR) {
                DWORD sid = v.sid;
                if (!sid) sid = jass::MakeString(v.raw.c_str());
                if (!sid) return 0;
                DWORD cs = jass::CStrFromId(sid);
                if (!cs) throw ExecError("failed to resolve string");
                return cs;
            }
            if (v.type == VT_NULL) return 0;
            break;
        case 'I': case 'B': case 'C': case 'H':
            if (v.type == VT_INT) return (DWORD)v.i;
            if (v.type == VT_NULL) return 0;
            if (v.type == VT_REAL) return (DWORD)(int)v.f;
            break;
        }
        throw ExecError(std::string("wrong argument type (expected ") + t + ")");
    }

    DWORD callInt(unsigned rva, DWORD* args, int argc) {
        DWORD r = 0;
        if (!jass::CallInt(rva, args, argc, r))
            throw ExecError("native call raised an access violation (wrong arguments?)");
        return r;
    }

    Value invokeBuiltin(const std::string& name, std::vector<Value>& args) {
        std::string low = Lower(name);
        if (!args.empty()) throw ExecError(name + "() takes no arguments");
        if (low == "lp") {
            DWORD lp = 0;
            if (!jass::CallInt(0x3BBB60, nullptr, 0, lp) || !lp)
                throw ExecError("GetLocalPlayer() returned null");
            Value v; v.type = VT_INT; v.fmt = FMT_HEX; v.i = (long long)lp; return v;
        }
        if (low == "sel") {
            DWORD u = 0;
            if (!jass::SelectedUnit(u))
                throw ExecError("no unit selected (select a unit in game first)");
            Value v; v.type = VT_INT; v.fmt = FMT_HEX; v.i = (long long)u; return v;
        }
        throw ExecError("unknown built-in " + name + "()");
    }

    Value parseCall(const std::string& name) {
        expect('(', "after function name");
        std::vector<Value> args;
        skipWs();
        if (peek() == ')') {
            ++p;
        } else {
            for (;;) {
                args.push_back(parseExpr());
                skipWs();
                if (peek() == ',') { ++p; continue; }
                if (peek() == ')') { ++p; break; }
                throw ExecError("expected ',' or ')'");
            }
        }

        std::string low = Lower(name);
        if (low == "lp" || low == "sel") {
            lastVoid = false;
            return invokeBuiltin(name, args);
        }

        const db::NativeDef* def = db::FindNative(name);
        if (!def) {
            // Not a native: try a map-script function without arguments (ExecuteFunc).
            if (args.empty()) {
                DWORD sid = jass::MakeString(name.c_str());
                DWORD cs = sid ? jass::CStrFromId(sid) : 0;
                if (cs) {
                    DWORD a[1] = {cs};
                    DWORD r = 0;
                    if (!jass::CallInt(0x3D3F30 /* ExecuteFunc */, a, 1, r))
                        throw ExecError("ExecuteFunc raised an access violation");
                    lastVoid = true;
                    return Value();
                }
            } else {
                const db::NativeDef* callFn = db::FindNative("CallFunction");
                if (!callFn)
                    throw ExecError("script function '" + name +
                        "' takes arguments; install/launch UjAPI to call it directly as name(...)");
                std::string sig, params;
                if (!BuildUjapiCall(args, sig, params))
                    throw ExecError("cannot build argument signature for " + name);
                DWORD a[3] = {UjapiCStr(name), UjapiCStr(sig), UjapiCStr(params)};
                DWORD r = 0;
                if (!jass::CallInt(callFn->rva, a, 3, r))
                    throw ExecError("CallFunction raised an access violation");
                lastVoid = false;
                Value v; v.type = VT_INT; v.fmt = FMT_INT; v.i = (long long)(int)r;
                return v;
            }
            throw ExecError("unknown function '" + name + "'. Try: find " + name);
        }
        if ((int)args.size() != (int)def->argc)
            throw ExecError(std::string("wrong argument count, expected: ") + def->name + def->sig);

        if (def->argc > 12)
            throw ExecError(std::string("too many arguments for native: ") + def->name);

        DWORD argv[12] = {0};
        float realArgs[12] = {0};
        for (int i = 0; i < def->argc; ++i)
            argv[i] = toArg(args[i], (char)def->types[i], &realArgs[i]);

        if (def->ret == 0) {
            callInt(def->rva, argv, def->argc);
            lastVoid = true;
            return Value();
        }

        lastVoid = false;
        Value v;
        if (def->ret == 'R') {
            // JASS natives return 32-bit floats in EAX (not in ST0).
            DWORD bits = callInt(def->rva, argv, def->argc);
            v.type = VT_REAL; v.fmt = FMT_REAL;
            memcpy(&v.f, &bits, 4);
            return v;
        }
        DWORD r = callInt(def->rva, argv, def->argc);
        switch (def->ret) {
        case 'S':
            v.type = VT_STR; v.fmt = FMT_STR; v.sid = r; v.i = (long long)r;
            break;
        case 'B':
            v.type = VT_INT; v.fmt = FMT_BOOL; v.i = (r != 0);
            break;
        case 'H':
            v.type = VT_INT; v.fmt = FMT_HEX; v.i = (long long)r;
            break;
        default:
            v.type = VT_INT; v.fmt = FMT_INT; v.i = (long long)r;
            break;
        }
        return v;
    }
};

std::wstring HelpText() {
    return
        L"Commands:\r\n"
        L"  help [name]    - this help / show signature of a native or constant\r\n"
        L"  find <text>    - search natives by name\r\n"
        L"  globals [prefix] - list map/Blizzard globals with values\r\n"
        L"  funcs [prefix] - list script functions\r\n"
        L"  run <file> [args...] - run a script file (Scripts\\; aliases: exec, include, load, source)\r\n"
        L"  scripts        - list available script files\r\n"
        L"  ujapi          - UjAPI status / version\r\n"
        L"  script <file> [args...] - run a real .j script via UjAPI (ScriptMain(args))\r\n"
        L"  callfunc ...   - call JASS function with args via UjAPI\r\n"
        L"  callnative ... - call native by name via UjAPI\r\n"
        L"  say <text>     - send a message to the game chat (real chat input)\r\n"
        L"  block <name>   - block a native (returns immediately)\r\n"
        L"  unblock <name> - restore a blocked native\r\n"
        L"  blocked        - list blocked natives\r\n"
        L"  unblockall     - restore all blocked natives\r\n"
        L"  vars           - list variables\r\n"
        L"  unset $name    - delete a variable\r\n"
        L"  reset          - delete all variables\r\n"
        L"  watch <global> - live value monitor in overlay (unwatch/unwatchall)\r\n"
        L"  alias <name> = <command> - command alias saved in ini (unalias)\r\n"
        L"  events on|off  - log chat input to overlay\r\n"
        L"  clear/cls      - clear console / overlay\r\n"
        L"  hide           - hide console or overlay (F8 / F7 shows it again)\r\n"
        L"  F7             - show/hide the in-game console overlay\r\n"
        L"  in-game input  - press Enter in game, type: >> command\r\n"
        L"  overlay         - ui off/on/clear/copy/top/bottom, wheel/PageUp/PageDown scroll\r\n"
        L"  chat Up        - recall the last message/command in chat\r\n"
        L"  console         - Up/Down history, Tab completion\r\n"
        L"\r\n"
        L"Argument types: I - integer, R - real, B - true/false, S - string (\"...\"),\r\n"
        L"  H* - handle, 'xxxx' - fourcc, $name - variable ($1..$N in run scripts).\r\n"
        L"Map functions without arguments are called by name: MyFunc()\r\n"
        L"With UjAPI, map functions with arguments work as normal calls: MyFunc(1, 2)\r\n"
        L"Map globals are read by name: bj_PI, udg_Score, gg_trg_xxx\r\n"
        L"Write globals: udg_Score = 100, udg_Arr[2] = 5, set udg_Score 100\r\n"
        L"Global arrays are read by index: bj_FORCE_PLAYER[0], udg_Arr[i+1]\r\n"
        L"  (index may be an integer expression: + - * / % and parentheses)\r\n"
        L"\r\n"
        L"Examples:\r\n"
        L"  Player(0)\r\n"
        L"  GetPlayerState(Player(0), PLAYER_STATE_RESOURCE_GOLD)\r\n"
        L"  $u = sel()\r\n"
        L"  SetUnitPosition($u, 0, 0)\r\n"
        L"  GetUnitState($u, UNIT_STATE_LIFE)\r\n"
        L"  DisplayTextToPlayer(lp(), 0, 0, \"hello\")\r\n"
        L"  udg_Gold = 1000\r\n"
        L"  watch udg_Gold bj_PI\r\n";
}

std::wstring HelpFor(const std::string& name) {
    std::wstring out;
    if (const db::NativeDef* d = db::FindNative(name)) {
        out += L"function " + Widen(d->name) + L" " + Widen(d->sig) + L"\r\n";
        wchar_t buf[64];
        swprintf_s(buf, L"  address: game.dll+0x%X\r\n  arguments: ", d->rva);
        out += buf;
        if (d->argc == 0) out += L"none";
        for (int i = 0; i < d->argc; ++i) {
            if (i) out += L", ";
            out += (wchar_t)d->types[i];
        }
        out += L"\r\n";
        return out;
    }
    if (const db::ConstDef* c = db::FindConst(name)) {
        out += L"constant " + Widen(c->name) + L" = ";
        wchar_t buf[64];
        if (c->kind == 1) swprintf_s(buf, L"%g", c->val);
        else swprintf_s(buf, L"%lld", (long long)c->val);
        out += buf;
        out += L"\r\n";
        return out;
    }
    out += L"[!] not found: " + Widen(name) + L"\r\n";
    return out;
}

std::wstring FindList(const std::string& sub) {
    std::vector<const db::NativeDef*> v;
    db::FindSubstr(sub, v, 40);
    std::wstring out;
    wchar_t buf[64];
    swprintf_s(buf, L"found (showing %d):\r\n", (int)v.size());
    out += buf;
    for (const db::NativeDef* d : v) {
        out += L"  " + Widen(d->name) + L" " + Widen(d->sig) + L"\r\n";
    }
    if (v.empty()) out += L"  nothing\r\n";
    return out;
}

static std::string TrimQuotes(std::string s) {
    s = Trim(s);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
        s = s.substr(1, s.size() - 2);
    return s;
}

static std::wstring UjApiInfo() {
    HMODULE m = GetModuleHandleA("UjAPI.dll");
    if (!m) {
        return L"[!] UjAPI.dll is not loaded. Launch the game through UjAPILauncher.exe.\r\n";
    }
    wchar_t buf[256];
    swprintf_s(buf, L"UjAPI.dll loaded at 0x%08X\r\n", (DWORD)m);
    std::wstring out = buf;

    auto getString = [&](const char* name) -> std::string {
        const db::NativeDef* d = db::FindNative(name);
        if (!d) return std::string();
        DWORD r = 0;
        if (!jass::CallInt(d->rva, nullptr, 0, r) || !r) return std::string();
        std::string s;
        jass::StringText(r, s);
        return s;
    };

    std::string ver = getString("GetUjAPIVersion");
    std::string game = getString("GetGameVersion");
    if (!ver.empty()) out += L"  UjAPI version: " + Widen(ver) + L"\r\n";
    if (!game.empty()) out += L"  game version: " + Widen(game) + L"\r\n";
    out += L"  use: script <file> [args...], callfunc <name> <sig> <params>, callnative <name> <params>\r\n";
    return out;
}

static std::vector<std::string> SplitQuotedArgs(const std::string& s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (unsigned char)s[i] <= ' ') ++i;
        if (i >= s.size()) break;
        std::string token;
        if (s[i] == '"') {
            ++i;
            bool esc = false;
            while (i < s.size()) {
                char c = s[i++];
                if (esc) {
                    switch (c) {
                    case 'n': token += '\n'; break;
                    case 'r': token += '\r'; break;
                    case 't': token += '\t'; break;
                    default: token += c; break;
                    }
                    esc = false;
                } else if (c == '\\') {
                    esc = true;
                } else if (c == '"') {
                    break;
                } else {
                    token += c;
                }
            }
        } else {
            while (i < s.size() && (unsigned char)s[i] > ' ') token += s[i++];
        }
        out.push_back(token);
    }
    return out;
}

static bool FileExistsA(const std::string& s) {
    DWORD a = GetFileAttributesA(s.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string ExeDirA() {
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path(exe);
    size_t slash = path.find_last_of(L"\\/");
    return Narrow((slash == std::wstring::npos) ? L"" : path.substr(0, slash + 1));
}

static bool IsAbsPathA(const std::string& p) {
    return (!p.empty() && (p[0] == '\\' || p[0] == '/')) ||
           (p.size() >= 2 && p[1] == ':');
}

static std::string ResolveJassFile(const std::string& name) {
    if (FileExistsA(name)) return name;
    std::vector<std::string> candidates;
    if (name.find('.') == std::string::npos) {
        candidates.push_back(name + ".j");
        candidates.push_back("Scripts\\" + name + ".j");
        candidates.push_back(name + ".jass");
        candidates.push_back("Scripts\\" + name + ".jass");
    } else {
        candidates.push_back("Scripts\\" + name);
        candidates.push_back(name);
    }
    for (const std::string& c : candidates) {
        if (FileExistsA(c)) return c;
    }
    // Also search next to war3.exe when the process working directory differs.
    std::string dir = ExeDirA();
    for (const std::string& c : candidates) {
        if (FileExistsA(dir + c)) return c;
    }
    return name;
}

static bool ReadScriptFile(const std::string& path, std::string& data, std::wstring& err) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f && !IsAbsPathA(path)) {
        // Try relative to the game executable directory.
        f.clear();
        std::string alt = ExeDirA() + path;
        f.open(alt.c_str(), std::ios::binary);
    }
    if (!f) {
        err = L"cannot open script file";
        return false;
    }
    f.seekg(0, std::ios::end);
    std::streamoff sz = f.tellg();
    if (sz < 0 || sz > 4 * 1024 * 1024) {
        err = L"script file is too large (limit 4 MB)";
        return false;
    }
    f.seekg(0, std::ios::beg);
    data.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
        (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF)
        data.erase(0, 3);
    return true;
}

static bool ScriptEntry(const std::string& code, std::string& name,
                        std::vector<std::string>& types) {
    const char* names[] = {"ScriptMain", "Main", "main"};
    size_t pos = std::string::npos;
    for (const char* n : names) {
        std::string needle = std::string("function ") + n + " takes";
        pos = code.find(needle);
        if (pos != std::string::npos) {
            name = n;
            break;
        }
    }
    if (pos == std::string::npos) return false;

    size_t takes = code.find("takes", pos);
    size_t returns = code.find("returns", takes);
    if (takes == std::string::npos || returns == std::string::npos) return false;
    std::string list = code.substr(takes + 5, returns - (takes + 5));

    types.clear();
    size_t start = 0;
    while (start < list.size()) {
        size_t comma = list.find(',', start);
        std::string part = (comma == std::string::npos)
            ? list.substr(start) : list.substr(start, comma - start);
        size_t a = part.find_first_not_of(" \t\r\n");
        size_t b = part.find_last_not_of(" \t\r\n");
        if (a != std::string::npos) {
            part = part.substr(a, b - a + 1);
            if (part != "nothing") {
                size_t sp = part.find_first_of(" \t");
                std::string type = (sp == std::string::npos) ? part : part.substr(0, sp);
                types.push_back(type);
            }
        }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return true;
}

static bool JassArgLiteral(const std::string& type, const std::string& token,
                           std::string& out) {
    if (type == "integer") {
        if (token.size() == 6 && token.front() == '\'' && token.back() == '\'') {
            out = token;
            return true;
        }
        char* end = nullptr;
        long long v = _strtoi64(token.c_str(), &end, 0);
        if (!end || *end) return false;
        out = std::to_string(v);
        return true;
    }
    if (type == "real") {
        char* end = nullptr;
        double v = strtod(token.c_str(), &end);
        if (!end || *end) return false;
        char buf[64];
        snprintf(buf, sizeof(buf), "%.9g", v);
        out = buf;
        if (out.find('.') == std::string::npos && out.find('e') == std::string::npos)
            out += ".0";
        return true;
    }
    if (type == "boolean") {
        if (token == "true" || token == "1") { out = "true"; return true; }
        if (token == "false" || token == "0") { out = "false"; return true; }
        return false;
    }
    if (type == "string") {
        out = "\"";
        for (char c : token) {
            if (c == '\\' || c == '"') out += '\\';
            out += c;
        }
        out += '"';
        return true;
    }
    return false;
}

static bool StartJassFile(const std::string& relPath, std::wstring& out) {
    std::wstring wpath = Widen(relPath);
    bool exists = GetFileAttributesW(wpath.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!exists && !IsAbsPathA(relPath)) {
        std::wstring alt = Widen(ExeDirA() + relPath);
        if (GetFileAttributesW(alt.c_str()) != INVALID_FILE_ATTRIBUTES) exists = true;
    }
    if (!exists) {
        out = L"[!] script file not found: " + wpath + L"\r\n";
        return false;
    }
    const db::NativeDef* d = db::FindNative("RunJassScriptSimple");
    if (!d) {
        out = L"[!] RunJassScriptSimple is unavailable: UjAPI.dll is not loaded.\r\n";
        return false;
    }
    DWORD cs = UjapiCStr(relPath);
    if (!cs) {
        out = L"[!] failed to create string argument\r\n";
        return false;
    }
    DWORD args[1] = {cs};
    DWORD thread = 0;
    if (!jass::CallInt(d->rva, args, 1, thread)) {
        out = L"[!] RunJassScriptSimple raised an access violation\r\n";
        return false;
    }
    if (!thread) {
        out = L"[!] UjAPI could not compile or start the script: " + wpath +
              L" (check JASS syntax/types)\r\n";
        return false;
    }
    wchar_t buf[160];
    swprintf_s(buf, L"started JASS thread 0x%08X: %s\r\n", thread, wpath.c_str());
    out = buf;
    return true;
}

static std::wstring RunJassScript(const std::string& arg) {
    if (!db::FindNative("RunJassScriptSimple"))
        return L"[!] RunJassScriptSimple is unavailable: UjAPI.dll is not loaded.\r\n";

    std::vector<std::string> tokens = SplitQuotedArgs(arg);
    if (tokens.empty()) return L"[!] usage: script <file.j> [args...]\r\n";

    std::string file = TrimQuotes(tokens[0]);
    std::vector<std::string> scriptArgs(tokens.begin() + 1, tokens.end());
    std::string path = ResolveJassFile(file);
    if (path.empty()) return L"[!] script file not specified\r\n";

    std::string code;
    std::wstring err;
    if (!ReadScriptFile(path, code, err))
        return L"[!] " + err + L": " + Widen(path) + L"\r\n";

    std::string entry;
    std::vector<std::string> types;
    bool hasEntry = ScriptEntry(code, entry, types);

    if (!hasEntry) {
        if (!scriptArgs.empty())
            return L"[!] " + Widen(path) + L": no ScriptMain/Main function found.\r\n";
        return StartJassFile(path, err) ? std::wstring(err) : err;
    }

    if (entry == "main") {
        if (!scriptArgs.empty())
            return L"[!] " + Widen(path) + L": lowercase main() takes no arguments; "
                    L"use ScriptMain(...) or Main(...).\r\n";
        return StartJassFile(path, err) ? std::wstring(err) : err;
    }

    if (scriptArgs.size() != types.size()) {
        wchar_t buf[256];
        swprintf_s(buf, L"[!] %s: expected %d argument(s), got %d\r\n",
                   Widen(path).c_str(), (int)types.size(), (int)scriptArgs.size());
        return buf;
    }

    if (code.find("function main takes") != std::string::npos) {
        return L"[!] " + Widen(path) + L": remove the old main() function; "
                L"the console adds it for ScriptMain/Main.\r\n";
    }

    std::string callArgs;
    for (size_t i = 0; i < types.size(); ++i) {
        std::string lit;
        if (!JassArgLiteral(types[i], scriptArgs[i], lit)) {
            wchar_t buf[256];
            swprintf_s(buf, L"[!] %s: unsupported argument type '%s' for '%s'\r\n",
                       Widen(path).c_str(), Widen(types[i]).c_str(),
                       Widen(scriptArgs[i]).c_str());
            return buf;
        }
        if (i) callArgs += ", ";
        callArgs += lit;
    }

    std::string wrapper = code;
    wrapper += "\r\nfunction main takes nothing returns nothing\r\n";
    wrapper += "    call " + entry + "(" + callArgs + ")\r\n";
    wrapper += "endfunction\r\n";

    std::wstring gameDirW;
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    gameDirW = exe;
    size_t slash = gameDirW.find_last_of(L"\\/");
    gameDirW = (slash == std::wstring::npos) ? L"" : gameDirW.substr(0, slash + 1);
    std::wstring dirW = gameDirW + L"JassConsole";
    CreateDirectoryW(dirW.c_str(), nullptr);

    static unsigned seq = 0;
    char rel[128];
    snprintf(rel, sizeof(rel), "JassConsole\\__script_run_%u.j", ++seq);
    std::wstring absW = dirW + L"\\" + Widen(std::string(rel).substr(12));
    std::ofstream out(absW.c_str(), std::ios::binary | std::ios::trunc);
    if (!out) return L"[!] cannot write temporary script file\r\n";
    out.write(wrapper.data(), (std::streamsize)wrapper.size());
    out.close();

    std::wstring msg;
    if (!StartJassFile(rel, msg)) return msg;
    wchar_t buf[128];
    swprintf_s(buf, L" (%s)", entry == "ScriptMain" ? L"ScriptMain" : L"Main");
    return msg + buf;
}

static std::wstring CallJassFunction(const std::string& arg) {
    const db::NativeDef* d = db::FindNative("CallFunction");
    if (!d)
        return L"[!] CallFunction is unavailable: UjAPI.dll is not loaded.\r\n";

    std::string t = Trim(arg);
    size_t p1 = t.find(' ');
    if (p1 == std::string::npos) return L"[!] usage: callfunc <name> <sig> <params>\r\n";
    std::string name = t.substr(0, p1);
    std::string rest = Trim(t.substr(p1 + 1));
    size_t p2 = rest.find(' ');
    std::string sig = (p2 == std::string::npos) ? rest : rest.substr(0, p2);
    std::string params = (p2 == std::string::npos) ? std::string() : Trim(rest.substr(p2 + 1));
    name = TrimQuotes(name);
    sig = TrimQuotes(sig);
    params = TrimQuotes(params);
    if (name.empty())
        return L"[!] usage: callfunc <name> <sig> <params>\r\n";

    DWORD a[3] = {UjapiCStr(name), UjapiCStr(sig), UjapiCStr(params)};
    DWORD r = 0;
    if (!jass::CallInt(d->rva, a, 3, r))
        return L"[!] CallFunction raised an access violation\r\n";
    wchar_t buf[128];
    swprintf_s(buf, L"= %d\r\n", (int)r);
    return buf;
}

static std::wstring CallJassNative(const std::string& arg) {
    const db::NativeDef* d = db::FindNative("CallNative");
    if (!d)
        return L"[!] CallNative is unavailable: UjAPI.dll is not loaded.\r\n";

    std::string t = Trim(arg);
    size_t p1 = t.find(' ');
    if (p1 == std::string::npos) return L"[!] usage: callnative <name> <params>\r\n";
    std::string name = t.substr(0, p1);
    std::string params = Trim(t.substr(p1 + 1));
    name = TrimQuotes(name);
    params = TrimQuotes(params);

    DWORD a[2] = {UjapiCStr(name), UjapiCStr(params)};
    DWORD r = 0;
    if (!jass::CallInt(d->rva, a, 2, r))
        return L"[!] CallNative raised an access violation\r\n";
    wchar_t buf[128];
    swprintf_s(buf, L"= %d\r\n", (int)r);
    return buf;
}

static std::wstring SayMessage(const std::string& text) {
    if (text.empty()) return L"[!] usage: say <text>\r\n";

    // Real chat goes through the game's chat bar. It needs a loaded map;
    // in the main menu there is no chat bar.
    if (!uiframe::SendChat(text))
        return L"[!] say: chat is not available (load a map first)\r\n";

    return L"say: sent\r\n";
}

// ------------------------------------------------------------------ script files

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
static std::wstring StripLineCommentW(const std::wstring& s) {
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

static std::wstring ScriptDirW() {
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path(exe);
    size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? L"" : path.substr(0, slash + 1);
}

// ------------------------------------------------------------------ aliases

static std::wstring ConsoleIniPath() {
    return ScriptDirW() + L"JassConsole.ini";
}

static void LoadAliases() {
    g_aliases.clear();
    wchar_t buf[8192] = {0};
    DWORD n = GetPrivateProfileSectionW(L"aliases", buf, 8192, ConsoleIniPath().c_str());
    size_t pos = 0;
    while (pos < n) {
        std::wstring entry(&buf[pos]);
        if (entry.empty()) break;
        pos += entry.size() + 1;
        size_t eq = entry.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring k = TrimW(entry.substr(0, eq));
        std::wstring v = TrimW(entry.substr(eq + 1));
        if (k.empty() || v.empty()) continue;
        g_aliases[Lower(Narrow(k))] = Narrow(v);
    }
}

static bool SaveAliasIni(const std::string& keyLower, const std::string& value, bool remove) {
    std::wstring ini = ConsoleIniPath();
    std::wstring wkey = Widen(keyLower);
    if (remove)
        return WritePrivateProfileStringW(L"aliases", wkey.c_str(), nullptr, ini.c_str()) != 0;
    std::wstring wval = Widen(value);
    return WritePrivateProfileStringW(L"aliases", wkey.c_str(), wval.c_str(), ini.c_str()) != 0;
}

static std::wstring AliasListText(const std::string& only) {
    std::string key = Lower(Trim(only));
    if (!key.empty()) {
        auto it = g_aliases.find(key);
        if (it == g_aliases.end()) return L"[!] alias not found: " + Widen(key) + L"\r\n";
        return Widen(it->first) + L" = " + Widen(it->second) + L"\r\n";
    }
    if (g_aliases.empty()) return L"no aliases\r\n";
    std::wstring out = L"aliases:\r\n";
    for (const auto& kv : g_aliases)
        out += L"  " + Widen(kv.first) + L" = " + Widen(kv.second) + L"\r\n";
    return out;
}

static std::wstring AliasCommand(const std::string& arg) {
    std::string a = Trim(arg);
    if (a.empty()) return AliasListText("");
    size_t pos = 0;
    while (pos < a.size() && (unsigned char)a[pos] > ' ') ++pos;
    std::string name = Lower(a.substr(0, pos));
    std::string rest = Trim(a.substr(pos));
    if (rest.empty()) return AliasListText(name);
    if (rest[0] == '=') rest = Trim(rest.substr(1));
    if (name.empty() || rest.empty()) return L"[!] usage: alias <name> = <command>\r\n";
    g_aliases[name] = rest;
    std::wstring out = L"alias " + Widen(name) + L" = " + Widen(rest) + L"\r\n";
    if (!SaveAliasIni(name, rest, false)) out += L"[!] failed to save alias to JassConsole.ini\r\n";
    return out;
}

static std::wstring UnaliasCommand(const std::string& arg) {
    std::string name = Lower(Trim(arg));
    if (name.empty()) return L"[!] usage: unalias <name>\r\n";
    auto it = g_aliases.find(name);
    if (it == g_aliases.end()) return L"[!] alias not found: " + Widen(name) + L"\r\n";
    g_aliases.erase(it);
    std::wstring out = L"alias removed: " + Widen(name) + L"\r\n";
    if (!SaveAliasIni(name, "", true)) out += L"[!] failed to update JassConsole.ini\r\n";
    return out;
}

static std::wstring ExpandAliasLine(const std::wstring& line) {
    std::wstring cur = line;
    for (int depth = 0; depth < 8; ++depth) {
        size_t sp = cur.find_first_of(L" \t");
        std::wstring first = (sp == std::wstring::npos) ? cur : cur.substr(0, sp);
        std::string key = Lower(Narrow(first));
        auto it = g_aliases.find(key);
        if (it == g_aliases.end()) break;
        std::wstring rest = (sp == std::wstring::npos) ? L"" : cur.substr(sp);
        cur = Widen(it->second) + rest;
    }
    return cur;
}

static bool FileExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static bool HasExtensionW(const std::wstring& name) {
    size_t slash = name.find_last_of(L"\\/");
    size_t dot = name.find_last_of(L'.');
    return dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash);
}

static bool IsScriptFileName(const std::wstring& name) {
    static const wchar_t* exts[] = {L".jass", L".j", L".txt", L".cmd", L".jc"};
    std::wstring low = LowerW(name);
    for (const wchar_t* e : exts) {
        size_t n = wcslen(e);
        if (low.size() >= n && low.compare(low.size() - n, n, e) == 0) return true;
    }
    return false;
}

static std::wstring ResolveScriptPath(const std::wstring& name, std::vector<std::wstring>& tried) {
    std::wstring dir = ScriptDirW();
    bool absolute = (!name.empty() && (name[0] == L'\\' || name[0] == L'/')) ||
                    (name.size() >= 2 && name[1] == L':');

    std::vector<std::wstring> bases;
    if (absolute) {
        bases.push_back(name);
    } else {
        bool hasSep = name.find_first_of(L"\\/") != std::wstring::npos;
        if (hasSep) {
            bases.push_back(name);                        // relative path as typed
            bases.push_back(dir + name);                  // relative to the game root
            bases.push_back(dir + L"Scripts\\" + name);   // relative to Scripts
        } else {
            bases.push_back(dir + L"Scripts\\" + name);   // designated scripts folder first
            bases.push_back(dir + name);                  // game root
        }
    }

    std::vector<std::wstring> suffixes;
    if (HasExtensionW(name)) {
        suffixes.push_back(L"");
    } else {
        suffixes.push_back(L"");
        suffixes.push_back(L".jass");
        suffixes.push_back(L".j");
        suffixes.push_back(L".txt");
        suffixes.push_back(L".cmd");
        suffixes.push_back(L".jc");
    }

    for (const std::wstring& base : bases) {
        for (const std::wstring& suffix : suffixes) {
            std::wstring path = base + suffix;
            tried.push_back(path);
            if (FileExistsW(path)) return path;
        }
    }
    return L"";
}

static bool ReadTextFileW(const std::wstring& path, std::wstring& text, std::wstring& err) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err = L"cannot open file";
        return false;
    }

    LARGE_INTEGER size;
    size.QuadPart = 0;
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 || size.QuadPart > 4 * 1024 * 1024) {
        CloseHandle(h);
        err = L"file is too large (limit 4 MB)";
        return false;
    }

    std::string data;
    data.resize((size_t)size.QuadPart);
    DWORD read = 0;
    if (!data.empty() && !ReadFile(h, &data[0], (DWORD)data.size(), &read, nullptr)) {
        CloseHandle(h);
        err = L"read error";
        return false;
    }
    CloseHandle(h);
    data.resize(read);

    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
        (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
        data.erase(0, 3);
    }

    // UTF-16 LE / BE
    if (data.size() >= 2 && (unsigned char)data[0] == 0xFF && (unsigned char)data[1] == 0xFE) {
        data.erase(0, 2);
        text.assign(reinterpret_cast<const wchar_t*>(data.data()), data.size() / 2);
        return true;
    }
    if (data.size() >= 2 && (unsigned char)data[0] == 0xFE && (unsigned char)data[1] == 0xFF) {
        data.erase(0, 2);
        text.clear();
        text.reserve(data.size() / 2);
        for (size_t i = 0; i + 1 < data.size(); i += 2) {
            unsigned lo = (unsigned char)data[i];
            unsigned hi = (unsigned char)data[i + 1];
            text.push_back((wchar_t)((hi << 8) | lo));
        }
        return true;
    }

    if (data.empty()) {
        text.clear();
        return true;
    }

    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), (int)data.size(), nullptr, 0);
    UINT codepage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (n <= 0) {
        codepage = CP_ACP;
        flags = 0;
        n = MultiByteToWideChar(codepage, flags, data.data(), (int)data.size(), nullptr, 0);
    }
    if (n <= 0) {
        err = L"cannot decode text";
        return false;
    }
    text.resize(n);
    MultiByteToWideChar(codepage, flags, data.data(), (int)data.size(), &text[0], n);
    return true;
}

static std::wstring ListScriptsText() {
    std::wstring dir = ScriptDirW() + L"Scripts\\";
    std::wstring out = L"Scripts folder: " + dir + L"\r\n";

    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring n = fd.cFileName;
            if (IsScriptFileName(n)) names.push_back(n);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(names.begin(), names.end());

    if (names.empty()) {
        out += L"  (no scripts; create *.jass files there)\r\n";
    } else {
        for (const std::wstring& n : names) out += L"  " + n + L"\r\n";
    }
    out += L"Run: run <name>\r\n";
    return out;
}

// Recognizes "run <file>" and its aliases. A bare word (without an argument)
// is not treated as a script command, so map functions named "run" still work.
static bool ParseScriptCommand(const std::wstring& line, std::wstring& arg) {
    static const wchar_t* names[] = {L"run", L"exec", L"include", L"load", L"source"};
    std::wstring low = LowerW(line);
    for (const wchar_t* n : names) {
        size_t len = wcslen(n);
        if (low.size() > len && low.compare(0, len, n) == 0 && iswspace(low[len])) {
            arg = TrimW(line.substr(len + 1));
            return !arg.empty();
        }
    }
    return false;
}

struct VarSnapshot {
    std::map<std::string, Value> saved;
    static bool IsPositional(const std::string& k) {
        if (k == "argc") return true;
        if (k.empty()) return false;
        for (char c : k) if (!isdigit((unsigned char)c)) return false;
        return true;
    }
};

static void PushScriptArgs(const std::vector<std::string>& args, VarSnapshot& snap) {
    for (auto it = g_vars.begin(); it != g_vars.end();) {
        if (VarSnapshot::IsPositional(it->first)) {
            snap.saved[it->first] = it->second;
            it = g_vars.erase(it);
        } else {
            ++it;
        }
    }
    Value argc;
    argc.type = VT_INT;
    argc.fmt = FMT_INT;
    argc.i = (long long)args.size();
    g_vars["argc"] = argc;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        Value v;
        // Fourcc arguments ('hfoo') become integer IDs, like in JASS syntax.
        if (a.size() == 6 && a[0] == '\'' && a[5] == '\'') {
            unsigned c0 = (unsigned char)a[1];
            unsigned c1 = (unsigned char)a[2];
            unsigned c2 = (unsigned char)a[3];
            unsigned c3 = (unsigned char)a[4];
            v.type = VT_INT;
            v.fmt = FMT_INT;
            v.i = (long long)(int)((c0 << 24) | (c1 << 16) | (c2 << 8) | c3);
        } else {
            v.type = VT_STR;
            v.fmt = FMT_STR;
            v.raw = a;
        }
        g_vars[std::to_string(i + 1)] = v;
    }
}

static void PopScriptArgs(VarSnapshot& snap) {
    for (auto it = g_vars.begin(); it != g_vars.end();) {
        if (VarSnapshot::IsPositional(it->first)) it = g_vars.erase(it);
        else ++it;
    }
    for (auto& kv : snap.saved) g_vars[kv.first] = kv.second;
}

static void RunScriptFile(const std::wstring& fileArg, const std::vector<std::string>& args,
                          int depth, const CommandIO& io) {
    auto out = [&](const std::wstring& s) { if (io.output) io.output(s); };
    if (depth > 8) {
        out(L"[!] script nesting is too deep (max 8)\r\n");
        return;
    }

    std::vector<std::wstring> tried;
    std::wstring path = ResolveScriptPath(fileArg, tried);
    if (path.empty()) {
        out(L"[!] script not found: " + fileArg + L"\r\n");
        out(L"    searched:\r\n");
        size_t shown = 0;
        for (const std::wstring& p : tried) {
            if (shown++ >= 12) {
                out(L"      ...\r\n");
                break;
            }
            out(L"      " + p + L"\r\n");
        }
        out(L"    use 'scripts' to list files in the Scripts folder\r\n");
        return;
    }

    std::wstring text, err;
    if (!ReadTextFileW(path, text, err)) {
        out(L"[!] cannot read script " + path + L": " + err + L"\r\n");
        return;
    }

    VarSnapshot snap;
    PushScriptArgs(args, snap);

    out(L"--- script: " + path + L" ---\r\n");
    bool lineEcho = true;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find_first_of(L"\r\n", pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos)
                                                       : text.substr(pos, nl - pos);
        if (nl == std::wstring::npos) {
            pos = text.size();
        } else if (text[nl] == L'\r' && nl + 1 < text.size() && text[nl + 1] == L'\n') {
            pos = nl + 2;
        } else {
            pos = nl + 1;
        }

        std::wstring t = TrimW(StripLineCommentW(line));
        if (t.empty() || t[0] == L'#' || t[0] == L';') continue;
        std::wstring lt = LowerW(t);
        if (lt.rfind(L"@echo off", 0) == 0 && (lt.size() == 9 || lt[9] <= L' ')) {
            lineEcho = false;
            continue;
        }
        if (lt.rfind(L"@echo on", 0) == 0 && (lt.size() == 8 || lt[8] <= L' ')) {
            lineEcho = true;
            continue;
        }
        ExecuteConsoleLine(line, depth + 1, io, lineEcho);
    }
    out(L"--- end: " + path + L" ---\r\n");
    PopScriptArgs(snap);
}

static void RunScriptCommand(const std::wstring& arg, int depth, const CommandIO& io) {
    auto out = [&](const std::wstring& s) { if (io.output) io.output(s); };
    std::vector<std::string> tokens = SplitQuotedArgs(Narrow(arg));
    if (tokens.empty()) {
        out(L"[!] usage: run <file> [args...]\r\n");
        return;
    }
    std::wstring file = Widen(tokens[0]);
    std::vector<std::string> args(tokens.begin() + 1, tokens.end());
    RunScriptFile(file, args, depth, io);
}

} // namespace

bool HasWatches() { return !g_watches.empty(); }
bool EventsEnabled() { return g_events; }

void ApplyStartupBlocks() {
    LoadAliases();

    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path(exe);
    size_t slash = path.find_last_of(L"\\/");
    path = (slash == std::wstring::npos) ? L"JassConsole.ini"
                                          : path.substr(0, slash + 1) + L"JassConsole.ini";

    wchar_t buf[2048] = {0};
    GetPrivateProfileStringW(L"settings", L"BlockNatives", L"", buf, 2048, path.c_str());
    std::wstring s = buf;
    size_t pos = 0;
    while (pos < s.size()) {
        while (pos < s.size() &&
               (s[pos] == L',' || s[pos] == L';' || s[pos] == L' ' ||
                s[pos] == L'\t' || s[pos] == L'\r' || s[pos] == L'\n'))
            ++pos;
        size_t start = pos;
        while (pos < s.size() &&
               !(s[pos] == L',' || s[pos] == L';' || s[pos] == L' ' ||
                 s[pos] == L'\t' || s[pos] == L'\r' || s[pos] == L'\n'))
            ++pos;
        if (pos > start) {
            std::wstring token = s.substr(start, pos - start);
            std::wstring msg;
            BlockNative(Narrow(token), msg);
        }
    }
}

std::wstring ExecuteCommand(const std::wstring& command) {
    std::string u8 = Narrow(command);
    std::string t = Trim(u8);
    std::string low = Lower(t);

    if (low == "vars") {
        std::wstring out;
        if (g_vars.empty()) return L"no variables\r\n";
        for (auto& kv : g_vars) {
            out += L"$" + Widen(kv.first) + L" = " + FormatValue(kv.second) + L"\r\n";
        }
        return out;
    }
    if (low.rfind("unset ", 0) == 0) {
        std::string name = Trim(t.substr(6));
        if (!name.empty() && name[0] == '$') name = name.substr(1);
        if (g_vars.erase(name)) return L"variable $" + Widen(name) + L" deleted\r\n";
        return L"[!] variable $" + Widen(name) + L" not found\r\n";
    }
    if (low == "reset") {
        g_vars.clear();
        return L"all variables cleared\r\n";
    }
    if (low == "ujapi") {
        return UjApiInfo();
    }
    if (low == "watch") {
        return WatchList();
    }
    if (low.rfind("watch ", 0) == 0) {
        return WatchAdd(Trim(t.substr(6)));
    }
    if (low == "unwatch") {
        return L"[!] usage: unwatch <global> [global2 ...]\r\n";
    }
    if (low.rfind("unwatch ", 0) == 0) {
        return WatchRemove(Trim(t.substr(8)));
    }
    if (low == "unwatchall") {
        return WatchClear();
    }
    if (low == "globals") {
        return ListGlobalsText("");
    }
    if (low.rfind("globals ", 0) == 0) {
        return ListGlobalsText(Trim(t.substr(8)));
    }
    if (low == "funcs") {
        return ListFunctionsText("");
    }
    if (low.rfind("funcs ", 0) == 0) {
        return ListFunctionsText(Trim(t.substr(6)));
    }
    if (low == "alias") {
        return AliasListText("");
    }
    if (low.rfind("alias ", 0) == 0) {
        return AliasCommand(Trim(t.substr(6)));
    }
    if (low == "unalias") {
        return L"[!] usage: unalias <name>\r\n";
    }
    if (low.rfind("unalias ", 0) == 0) {
        return UnaliasCommand(Trim(t.substr(8)));
    }
    if (low == "events") {
        return g_events ? L"events: on\r\n" : L"events: off\r\n";
    }
    if (low.rfind("events ", 0) == 0) {
        std::string a = Lower(Trim(t.substr(7)));
        if (a == "on" || a == "1" || a == "true") g_events = true;
        else if (a == "off" || a == "0" || a == "false") g_events = false;
        else return L"[!] usage: events [on|off]\r\n";
        return g_events ? L"events: on\r\n" : L"events: off\r\n";
    }
    if (low.rfind("script ", 0) == 0) {
        return RunJassScript(Trim(t.substr(7)));
    }
    if (low == "script") {
        return L"[!] usage: script <file.j> [args...]\r\n";
    }
    if (low.rfind("callfunc ", 0) == 0) {
        return CallJassFunction(Trim(t.substr(9)));
    }
    if (low.rfind("callnative ", 0) == 0) {
        return CallJassNative(Trim(t.substr(11)));
    }
    if (low.rfind("say ", 0) == 0) {
        return SayMessage(Trim(t.substr(4)));
    }
    if (low == "say") {
        return L"[!] usage: say <text>\r\n";
    }
    if (low.rfind("block ", 0) == 0) {
        std::wstring msg;
        BlockNative(Trim(t.substr(6)), msg);
        return msg;
    }
    if (low.rfind("unblock ", 0) == 0) {
        std::wstring msg;
        UnblockNative(Trim(t.substr(8)), msg);
        return msg;
    }
    if (low == "blocked") {
        return ListBlocked();
    }
    if (low == "unblockall") {
        return UnblockAll();
    }
    if (low.rfind("__ui_scroll_page ", 0) == 0) {
        uiframe::ScrollPage(atoi(t.substr(17).c_str()));
        return std::wstring();
    }
    if (low.rfind("__ui_scroll ", 0) == 0) {
        uiframe::ScrollLines(atoi(t.substr(12).c_str()));
        return std::wstring();
    }
    if (low == "__ui_scroll_top") {
        uiframe::ScrollTop();
        return std::wstring();
    }
    if (low == "__ui_scroll_bottom") {
        uiframe::ScrollBottom();
        return std::wstring();
    }
    if (low == "__ui_cmd") {
        return L"[!] usage: __ui_cmd <command>\r\n";
    }
    if (low.rfind("__ui_cmd ", 0) == 0) {
        uiframe::ExecuteOverlayCommand(Widen(Trim(t.substr(9))));
        return std::wstring();
    }
    if (low == "__ui_init") {
        uiframe::Ensure();
        return std::wstring();
    }
    if (low == "__ui_toggle") {
        if (uiframe::Ensure()) uiframe::Toggle();
        return std::wstring();
    }
    if (low == "__ui_refresh") {
        if (uiframe::Initialized()) uiframe::Refresh();
        return std::wstring();
    }
    if (low == "__map_poll") {
        static DWORD lastTable = 0;
        std::wstring err;
        DWORD table = GetSymbolTable(err);
        if (table && lastTable && table != lastTable) {
            g_vars.clear();
            g_watches.clear();
            std::wstring msg = L"[map] map changed: console variables and watches cleared\r\n";
            if (uiframe::Initialized()) uiframe::Print(msg);
            term::Write(msg);
        }
        if (table) lastTable = table;
        return std::wstring();
    }
    if (low == "__ui_watch") {
        std::wstring w = PollWatches();
        if (!w.empty() && uiframe::Initialized()) uiframe::Print(w);
        return std::wstring();
    }
    if (low == "__ui_reload") {
        uiframe::Reload();
        return std::wstring();
    }
    if (low == "__ui_history") {
        return uiframe::RecallHistory() ? L"1" : L"0";
    }
    Parser ps(u8);
    return ps.Run();
}

bool HandleLocalCommand(const std::wstring& command, std::wstring& output) {
    std::string t = Trim(Narrow(command));
    std::string low = Lower(t);
    if (low == "help" || low == "?" || low == "commands") {
        output = HelpText();
        return true;
    }
    if (low.rfind("help ", 0) == 0) {
        output = HelpFor(Trim(t.substr(5)));
        return true;
    }
    if (low.rfind("find ", 0) == 0) {
        output = FindList(Trim(t.substr(5)));
        return true;
    }
    return false;
}

void ExecuteConsoleLine(const std::wstring& rawLine, int depth, const CommandIO& io, bool echo) {
    std::wstring line = TrimW(StripLineCommentW(rawLine));
    if (line.empty() || line[0] == L'#' || line[0] == L';') return;
    if (echo && io.output) io.output(L">> " + line + L"\r\n");
    line = ExpandAliasLine(line);

    std::wstring scriptArg;
    if (ParseScriptCommand(line, scriptArg)) {
        RunScriptCommand(scriptArg, depth, io);
        return;
    }

    std::wstring low = LowerW(line);
    if (low == L"scripts") {
        if (io.output) io.output(ListScriptsText());
        return;
    }

    std::wstring local;
    if (HandleLocalCommand(line, local)) {
        if (io.output) io.output(local);
        return;
    }

    if (low == L"clear" || low == L"cls") {
        if (io.clear) io.clear();
        return;
    }
    if (low == L"hide" || low == L"exit" || low == L"quit") {
        if (io.hide) io.hide();
        return;
    }

    if (io.execute) {
        std::wstring result = io.execute(line);
        if (io.output && !result.empty()) io.output(result);
    }
}

std::vector<std::wstring> CompleteConsoleToken(const std::wstring& prefix) {
    std::vector<std::wstring> out;
    if (prefix.empty()) return out;
    auto starts = [&](const std::wstring& s) {
        if (s.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i)
            if (towlower(s[i]) != towlower(prefix[i])) return false;
        return true;
    };
    auto add = [&](const std::wstring& w) {
        for (const std::wstring& e : out)
            if (_wcsicmp(e.c_str(), w.c_str()) == 0) return;
        out.push_back(w);
    };

    static const wchar_t* cmds[] = {
        L"help", L"find", L"run", L"exec", L"include", L"load", L"source",
        L"scripts", L"script", L"callfunc", L"callnative", L"say",
        L"block", L"unblock", L"blocked", L"unblockall",
        L"vars", L"unset", L"reset", L"clear", L"cls", L"hide", L"exit", L"quit",
        L"ujapi", L"watch", L"unwatch", L"unwatchall",
        L"alias", L"unalias", L"set", L"globals", L"funcs", L"events", L"ui"
    };
    for (const wchar_t* c : cmds) {
        std::wstring w = c;
        if (starts(w)) add(w);
    }
    for (const auto& kv : g_aliases) {
        std::wstring w = Widen(kv.first);
        if (starts(w)) add(w);
    }
    std::vector<const db::NativeDef*> natives;
    db::FindPrefix(Narrow(prefix), natives, 80);
    for (const db::NativeDef* d : natives) {
        std::wstring w = Widen(d->name);
        if (starts(w)) add(w);
    }
    return out;
}
