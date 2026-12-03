#pragma once

#include <filesystem>
#include <system_error>

// A private sibling keeps the two directory renames on the profile's volume.
// Never follow a redirected build directory or overwrite an existing scratch
// directory. Keep the backup if Windows refuses to restore it.
class PreparedWorkspace {
 public:
  using Path = std::filesystem::path;
  struct LinkedBuild {
    Path path;
  };
  Path root;
  Path Build() const { return root / L"profile" / L"build"; }
  bool keep_backup = false;

  ~PreparedWorkspace() {
    if (!root.empty() && !keep_backup) {
      std::error_code ec;
      std::filesystem::remove_all(root, ec);
    }
  }

  bool Prepare(const Path& shared, const Path& user) {
    namespace fs = std::filesystem;
    const auto name = L".weasel-prepare-" +
                      std::to_wstring(GetCurrentProcessId()) + L"-" +
                      std::to_wstring(GetTickCount64());
    auto candidate = user.parent_path() / name;
    std::error_code ec;
    bool external = fs::create_directory(candidate, ec);
    if (!external) {
      // Custom profile roots need not grant write access to their parent.
      candidate = user / name;
      if (!fs::create_directory(candidate))
        throw std::runtime_error("cannot reserve deployment staging directory");
    }
    root = candidate;
    const auto snapshot = root / L"profile";
    fs::create_directories(Build());
    const auto old_build = user / L"build";
    const auto attrs = GetFileAttributesW(old_build.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES &&
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
      throw LinkedBuild{old_build};
    if (fs::exists(old_build)) {
      // Opaque entries in build are retained; a redirected tree cannot safely
      // be replaced: the caller must use native maintenance or refuse it.
      for (const auto& file : fs::recursive_directory_iterator(old_build)) {
        if ((GetFileAttributesW(file.path().c_str()) &
             FILE_ATTRIBUTE_REPARSE_POINT) ||
            (file.is_regular_file() && fs::hard_link_count(file.path()) > 1))
          throw LinkedBuild{file.path()};
        const auto dest = Build() / file.path().lexically_relative(old_build);
        if (file.is_directory())
          fs::create_directory(dest);
        else
          Copy(file.path(), dest);
      }
    }
    if (!external)
      return false;
    for (const auto& entry : fs::directory_iterator(user)) {
      const auto p = entry.path();
      const auto file = p.filename();
      if (file == L"build" || file == L"user.yaml" ||
          file == L"installation.yaml" || file.extension() == L".bak" ||
          file.extension() == L".userdb" || file == L"sync" ||
          file == L"logs" || file == L"trash")
        continue;
      if ((GetFileAttributesW(p.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) ||
          !entry.is_regular_file() || fs::exists(shared / file))
        return false;
      // Flat user resources include imported text/TSV word lists. Never
      // enumerate an unknown directory (it may be a plug-in's live database).
      if (file.extension() == L".yaml" || file.extension() == L".tsv" ||
          file.extension() == L".txt") {
        std::error_code copy_error;
        if (!fs::copy_file(p, snapshot / file, copy_error))
          return false;
        fs::last_write_time(snapshot / file, fs::last_write_time(p));
      }
    }
    wchar_t exe[32768];
    const DWORD len = GetModuleFileNameW(nullptr, exe, _countof(exe));
    if (!len || len == _countof(exe))
      return false;
    std::wstring command = L"\"" + std::wstring(exe) + L"\" /prepare-to \"" +
                           shared.wstring() + L"\" \"" + snapshot.wstring() +
                           L"\"";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
      throw std::system_error(GetLastError(), std::system_category(),
                              "starting preparation worker");
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return code == 0 && fs::is_directory(Build());
  }

  void Publish(const Path& user) {
    namespace fs = std::filesystem;
    const auto build = user / L"build";
    const auto previous = root / L"previous";
    const bool had_build = fs::exists(build);
    if (had_build)
      fs::rename(build, previous);
    try {
      fs::rename(Build(), build);
    } catch (...) {
      if (had_build) {
        keep_backup = true;
        fs::rename(previous, build);
        keep_backup = false;
      }
      throw;
    }
  }

 private:
  static void Copy(const Path& source, const Path& target) {
    std::filesystem::copy_file(source, target);
    std::filesystem::last_write_time(target,
                                     std::filesystem::last_write_time(source));
  }
};
