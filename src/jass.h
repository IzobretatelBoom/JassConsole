#pragma once
#include <windows.h>
#include <string>

// All functions in this namespace MUST be called from the game's main thread
// (the thread that owns the Warcraft III window). War3 1.26 keeps the JASS VM
// state in thread-local storage; calling natives from other threads crashes.
namespace jass {

bool Init();                       // locate game.dll
bool GameReady();                  // true when a map is loaded (GetLocalPlayer != null)
bool CallInt(unsigned rva, const DWORD* args, int argc, DWORD& out);
bool CallEcxInt(unsigned rva, DWORD arg, DWORD& out);
bool CallEcx1Int(unsigned rva, DWORD ecxArg, DWORD arg, DWORD& out);
// __fastcall helpers: ECX = a1, EDX = a2, remaining arguments on the stack.
bool FastCall2(unsigned rva, DWORD a1, DWORD a2, DWORD& out);
bool FastCall3(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD& out);
bool FastCall4(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD& out);
bool FastCall5(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD& out);
bool FastCall6(unsigned rva, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD a6, DWORD& out);
DWORD MakeString(const char* utf8);        // C string -> JASS string id
DWORD CStrFromId(DWORD id);                // JASS string id -> CString* used by natives
bool StringText(DWORD id, std::string& out);
bool SelectedUnit(DWORD& out);             // first selected unit of local player

unsigned BaseAddress();

} // namespace jass
