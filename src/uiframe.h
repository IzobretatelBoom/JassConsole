#pragma once
#include <string>
#include <windows.h>

namespace uiframe {

// Called on the game's main thread.
void Prepare();                    // enable local files / write FDF TOC early
bool Ensure();                     // create/refresh overlay frames; idempotent
bool Initialized();
void SetVisible(bool visible);
bool Visible();
void Toggle();
void Refresh();
void Reload();
void Print(const std::wstring& text);
void ExecuteOverlayCommand(const std::wstring& wcmd);
bool SendChat(const std::string& utf8);
bool ChatActive();
bool RecallHistory();
void ScrollLines(int delta);
void ScrollPage(int pages);
void ScrollTop();
void ScrollBottom();
bool CopyOverlay();

} // namespace uiframe
