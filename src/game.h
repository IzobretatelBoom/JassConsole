#pragma once
#include <windows.h>
#include <string>

namespace game {

void InitMessages();
HWND FindGameWindow();
HWND Window();
bool Hook(HWND wnd);
bool IsReady();

// Executes the command on the game's main thread and waits for the result.
// Returns false if the game window was not found or did not respond in time.
bool Execute(const std::wstring& command, std::wstring& result, DWORD timeoutMs);

} // namespace game
