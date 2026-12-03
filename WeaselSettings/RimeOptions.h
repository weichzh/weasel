#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace settings {
struct Workspace;
class Yaml;

inline constexpr std::array kRimeSwitchKeys{"Shift_L", "Shift_R", "Control_L",
                                            "Control_R", "Caps_Lock"};
struct RimeOptions {
  std::vector<std::string> enabledSchemas;
  std::optional<std::vector<std::string>> menuHotkeys;
  std::array<std::optional<std::string>, kRimeSwitchKeys.size()> switchKeys;
  std::optional<int> pageSize;
  bool operator==(const RimeOptions&) const = default;
};

struct RimeBinding {
  std::string when, accept, action, source;
};
struct RimeSchema {
  std::string id, name;
  std::optional<int> pageSize;
  std::vector<RimeBinding> bindings;
  bool missingSource = false;
  std::string lightScheme, darkScheme, layout;
};
struct RimeCatalog {
  std::vector<RimeSchema> schemas;
  int defaultPageSize = 5;
  std::vector<std::string> inheritedMenuHotkeys;
  std::vector<std::string> effectiveMenuHotkeys;
  std::array<std::string, kRimeSwitchKeys.size()> effectiveSwitchKeys;
  std::array<std::string, kRimeSwitchKeys.size()> inheritedSwitchKeys;
};

void LoadRimeOptions(const Workspace&, RimeOptions&, RimeCatalog&);
void StageRimeOptions(const Workspace&,
                      const RimeOptions& before,
                      const RimeOptions& after,
                      Yaml& defaultCustom);
void VerifyRimeOptions(const Workspace&,
                       const RimeOptions& before,
                       const RimeOptions& after);
}  // namespace settings
