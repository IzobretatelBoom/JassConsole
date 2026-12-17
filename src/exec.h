#pragma once
#include <functional>
#include <string>
#include <vector>

// Executes a console command. MUST be called on the game's main thread.
std::wstring ExecuteCommand(const std::wstring& command);

// Handles console-side commands that do not need the game (help/find/vars/...).
// Returns true if the command was handled.
bool HandleLocalCommand(const std::wstring& command, std::wstring& output);

// Applies BlockNatives=... from JassConsole.ini (called at DLL startup).
void ApplyStartupBlocks();

// True if any global is currently being watched with `watch`.
bool HasWatches();
bool EventsEnabled();

// Shared command-line dispatcher used by both the external console and the
// in-game overlay. `execute` runs game commands (on the game thread for the
// overlay, via WndProc for the external console).
struct CommandIO {
    std::function<void(const std::wstring&)> output;
    std::function<void()> clear;
    std::function<void()> hide;
    std::function<std::wstring(const std::wstring&)> execute;
};

void ExecuteConsoleLine(const std::wstring& line, int depth, const CommandIO& io, bool echo);

// Tab-completion candidates (commands, aliases, native names) for a token.
std::vector<std::wstring> CompleteConsoleToken(const std::wstring& prefix);
