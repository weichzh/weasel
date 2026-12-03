#pragma once

#include <windows.h>
#include "Skins.h"

namespace settings {
// Cancel leaves both arguments untouched. Save selects the personal skin.
bool EditSkin(HWND owner,
              SkinLibrary& draft,
              std::string& selectedId,
              const std::map<std::string, std::string>& defaults);
}  // namespace settings
