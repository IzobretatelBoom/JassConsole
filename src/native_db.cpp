#include "native_db.h"
#include "natives_generated.h"
#include "ujapi_generated.h"
#include <windows.h>
#include <unordered_map>
#include <cctype>
#include <vector>

namespace db {

namespace {

std::string lower(const std::string& s) {
    std::string r(s);
    for (char& c : r) c = (char)tolower((unsigned char)c);
    return r;
}

std::unordered_map<std::string, const NativeDef*> g_nativeMap;
std::unordered_map<std::string, const ConstDef*> g_constMap;
std::unordered_map<std::string, const NativeDef*> g_ujapiMap;
std::vector<NativeDef> g_ujapiCopy;
std::vector<std::string> g_nativeLower;
std::vector<std::string> g_ujapiLower;
bool g_inited = false;
bool g_ujapiLoaded = false;

} // namespace

void InitUjApi() {
    if (g_ujapiLoaded) return;
    HMODULE ujapi = GetModuleHandleA("UjAPI.dll");
    HMODULE game = GetModuleHandleA("game.dll");
    if (!ujapi || !game) return;

    DWORD ujapiBase = (DWORD)ujapi;
    DWORD gameBase = (DWORD)game;

    g_ujapiCopy.clear();
    g_ujapiCopy.reserve(g_ujapiNativeCount);
    g_ujapiLower.clear();
    g_ujapiLower.reserve(g_ujapiNativeCount);
    for (int i = 0; i < g_ujapiNativeCount; ++i) {
        NativeDef d = g_ujapiNatives[i];
        // CallInt() adds game.dll's base; store the final absolute address
        // relative to it (unsigned wrap is intentional).
        d.rva = (unsigned)(ujapiBase + d.rva - gameBase);
        g_ujapiCopy.push_back(d);
        g_ujapiLower.push_back(lower(d.name));
    }

    g_ujapiMap.reserve(g_ujapiCopy.size() * 2);
    for (size_t i = 0; i < g_ujapiCopy.size(); ++i) {
        g_ujapiMap.emplace(g_ujapiLower[i], &g_ujapiCopy[i]);
    }
    g_ujapiLoaded = true;
}

void Init() {
    if (g_inited) return;
    g_inited = true;
    g_nativeLower.reserve(g_nativeCount);
    g_nativeMap.reserve(g_nativeCount * 2);
    for (int i = 0; i < g_nativeCount; ++i) {
        g_nativeLower.push_back(lower(g_natives[i].name));
        g_nativeMap.emplace(g_nativeLower.back(), &g_natives[i]);
    }
    g_constMap.reserve(g_constCount * 2);
    for (int i = 0; i < g_constCount; ++i) {
        g_constMap.emplace(lower(g_consts[i].name), &g_consts[i]);
    }
    InitUjApi();
}

const NativeDef* FindNative(const std::string& name) {
    if (!g_inited) Init();
    if (!g_ujapiLoaded) InitUjApi();
    std::string key = lower(name);
    auto uit = g_ujapiMap.find(key);
    if (uit != g_ujapiMap.end()) return uit->second;
    auto it = g_nativeMap.find(key);
    return it == g_nativeMap.end() ? nullptr : it->second;
}

const ConstDef* FindConst(const std::string& name) {
    if (!g_inited) Init();
    auto it = g_constMap.find(lower(name));
    return it == g_constMap.end() ? nullptr : it->second;
}

void FindSubstr(const std::string& sub, std::vector<const NativeDef*>& out, int limit) {
    if (!g_inited) Init();
    std::string p = lower(sub);
    for (int i = 0; i < g_nativeCount && (int)out.size() < limit; ++i) {
        if (g_nativeLower[i].find(p) != std::string::npos) out.push_back(&g_natives[i]);
    }
    if (!g_ujapiLoaded) InitUjApi();
    for (size_t i = 0; i < g_ujapiCopy.size() && (int)out.size() < limit; ++i) {
        if (g_ujapiLower[i].find(p) != std::string::npos) out.push_back(&g_ujapiCopy[i]);
    }
}

void FindPrefix(const std::string& prefix, std::vector<const NativeDef*>& out, int limit) {
    if (!g_inited) Init();
    std::string p = lower(prefix);
    for (int i = 0; i < g_nativeCount && (int)out.size() < limit; ++i) {
        if (g_nativeLower[i].rfind(p, 0) == 0) out.push_back(&g_natives[i]);
    }
    if (!g_ujapiLoaded) InitUjApi();
    for (size_t i = 0; i < g_ujapiCopy.size() && (int)out.size() < limit; ++i) {
        if (g_ujapiLower[i].rfind(p, 0) == 0) out.push_back(&g_ujapiCopy[i]);
    }
}

} // namespace db
