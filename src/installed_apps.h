#pragma once
#include <windows.h>
#include "radial.h"
#include <optional>

namespace lc {
struct InstalledApp {std::wstring name,id;};
HRESULT listInstalledApps(std::vector<InstalledApp>& apps);
std::wstring openInstalledApp(const std::wstring& id);
bool editMode(HWND owner,radial::Entry& mode);
std::optional<radial::Entry> chooseInstalledApp(HWND owner,bool adding);
}
