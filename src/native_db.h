#pragma once
#include <string>
#include <vector>

namespace db {

struct NativeDef {
    const char* name;
    const char* sig;
    unsigned rva;
    unsigned char argc;
    signed char ret;        // 0 = void, otherwise 'I','R','B','S','C','H'
    unsigned char types[12];
};

struct ConstDef {
    const char* name;
    double val;
    unsigned char kind;     // 0 = int, 1 = real
};

extern const NativeDef g_natives[];
extern const int g_nativeCount;
extern const ConstDef g_consts[];
extern const int g_constCount;

void Init();
void InitUjApi();                                  // add UjAPI.dll natives if loaded
const NativeDef* FindNative(const std::string& name);   // case-insensitive
const ConstDef* FindConst(const std::string& name);     // case-insensitive
void FindSubstr(const std::string& sub, std::vector<const NativeDef*>& out, int limit);
void FindPrefix(const std::string& prefix, std::vector<const NativeDef*>& out, int limit);

} // namespace db
