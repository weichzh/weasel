#pragma once

#include <windows.h>
#include <functional>

namespace settings {
struct RimeOptions;
struct RimeCatalog;

enum class RimePage { Schemas, Shortcuts };
HWND CreateRimePage(HWND parent,
                    RimePage,
                    RimeOptions&,
                    const RimeCatalog&,
                    std::function<void()> dirty);
void SyncRimePage(HWND);
}  // namespace settings
