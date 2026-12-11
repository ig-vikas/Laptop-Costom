#pragma once
#include "radial.h"
#include <windows.h>

namespace lc {
struct Builtin { const wchar_t* id; const wchar_t* title; };
inline constexpr Builtin builtins[]{
    {L"browser",L"Default browser"},{L"code",L"Visual Studio Code"},{L"terminal",L"Terminal"},
    {L"calculator",L"Calculator"},{L"downloads",L"Downloads"},{L"documents",L"Documents"},
    {L"projects",L"Projects"},{L"screenshots",L"Screenshots"},{L"recordings",L"Screen recordings"},
    {L"taskmanager",L"Task Manager"},{L"bluetooth",L"Bluetooth"},{L"wifi",L"Wi-Fi"},
    {L"display",L"Display settings"},{L"volume",L"Volume mixer"},{L"sound",L"Sound settings"},
    {L"notepad",L"Notepad"},{L"clock",L"Clock"},{L"gaming",L"Game Mode"},
    {L"gamebar",L"Game Bar settings"},{L"calendar",L"Calendar"},{L"settings",L"Windows settings"}
};
std::vector<radial::Entry> sequenceSteps(const radial::Entry& entry);
std::wstring sequenceText(const std::vector<radial::Entry>& steps);
std::wstring validateAction(const radial::Entry& entry);
std::wstring runAction(const radial::Entry& entry);
}
