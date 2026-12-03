#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace settings {
struct Workspace;
using StylePatch = std::vector<std::pair<std::string, std::string>>;

struct Skin {
  std::string id, name;
  bool personal = false;
  // Preserve scalar spelling, including color_format and unfamiliar keys.
  std::map<std::string, std::string> colors, metrics;
  bool operator==(const Skin&) const = default;
};

struct SkinLibrary {
  std::vector<Skin> skins;
  bool operator==(const SkinLibrary&) const = default;
};

SkinLibrary LoadSkins(const Workspace& workspace,
                      std::map<std::string, std::string>& defaults);
void AppendSkinPatch(const SkinLibrary& before,
                     const SkinLibrary& after,
                     StylePatch& patch);
}  // namespace settings
