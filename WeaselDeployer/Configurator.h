#pragma once

#include <filesystem>
#include <string>
#include <vector>

class UIStyleSettings;

class Configurator {
 public:
  explicit Configurator();

  void Initialize();
  // Deploy a detached profile, without entering maintenance on the live IME.
  static int DeployTo(const std::filesystem::path& shared_dir,
                      const std::filesystem::path& user_dir,
                      bool appearance_only = false, bool prepare_only = false);
  static int ApplyAppearance();
  int Run(bool installing);
  int UpdateWorkspace(bool report_errors = false);
  int DictManagement();
  int DictManagement(const std::vector<std::wstring>& args);
  int SyncUserData();
};
