#pragma once
#include "Settings.h"

namespace settings {
struct SettingEntry {
  std::wstring scope, title;
  fs::path file;
  std::string key;
  std::optional<std::string> effective, fallback, custom;
  bool scalar = true, overridden = false;
  int page = -1;
};
std::vector<SettingEntry> DiscoverSettings(const Workspace&, const Profile&);
std::optional<std::string> ReadCustomSource(const fs::path&);
}  // namespace settings
