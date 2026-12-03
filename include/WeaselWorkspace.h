#pragma once

#include <windows.h>
#include <filesystem>

namespace weasel {
inline bool PathContains(const std::filesystem::path& parent,
                         const std::filesystem::path& child) {
  auto part = child.begin();
  for (const auto& piece : parent) {
    if (part == child.end() || _wcsicmp(piece.c_str(), part->c_str()) != 0)
      return false;
    ++part;
  }
  return true;
}

// Both the settings editor and the detached deployer can write to this
// directory. Reject overlap and redirected writes before either one starts.
inline bool IsDetachedUserDirectory(const std::filesystem::path& user,
                                    const std::filesystem::path& shared,
                                    const std::filesystem::path& live) {
  namespace fs = std::filesystem;
  if (user.empty())
    return false;
  const auto canonical = fs::weakly_canonical(fs::absolute(user));
  const auto source = fs::canonical(shared);
  const auto overlaps = [](const fs::path& one, const fs::path& other) {
    return PathContains(one, other) || PathContains(other, one);
  };
  const auto overlaps_profile = [&](const fs::path& profile) {
    const auto path = fs::weakly_canonical(fs::absolute(profile));
    return overlaps(canonical, path) || overlaps(source, path);
  };
  wchar_t default_user[MAX_PATH]{};
  const auto size =
      ExpandEnvironmentStringsW(L"%APPDATA%\\Rime", default_user, MAX_PATH);
  if (overlaps(canonical, source) || overlaps_profile(live) ||
      (size && size <= MAX_PATH && overlaps_profile(default_user)))
    return false;
  const auto is_link = [](const fs::path& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES &&
           (attrs & FILE_ATTRIBUTE_REPARSE_POINT);
  };
  for (auto path = fs::absolute(user);; path = path.parent_path()) {
    if (is_link(path))
      return false;
    if (path == path.parent_path())
      break;
  }
  if (fs::exists(canonical)) {
    for (const auto& entry : fs::recursive_directory_iterator(canonical)) {
      auto file = entry.path();
      if (is_link(file)) {
        // librime's "latest" logfile links point to regular files in logs/.
        const auto logs = canonical / L"logs";
        if (file.parent_path() != logs ||
            !fs::is_symlink(entry.symlink_status()) ||
            !fs::is_regular_file(file) ||
            fs::canonical(file).parent_path() != logs)
          return false;
        file = fs::canonical(file);
      }
      if (fs::is_regular_file(file) && fs::hard_link_count(file) != 1)
        return false;
    }
  }
  return true;
}
}  // namespace weasel
