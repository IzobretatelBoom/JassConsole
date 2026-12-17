#pragma once
#include <windows.h>
#include <string>

namespace term {

bool Start(HINSTANCE hinst);   // creates the console and starts the hotkey thread
void Run();                    // blocking input loop (call from the worker thread)
void Write(const std::wstring& text);

} // namespace term
