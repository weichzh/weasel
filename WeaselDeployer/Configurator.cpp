#include "stdafx.h"
#include "WeaselDeployer.h"
#include "Configurator.h"
#include "SwitcherSettingsDialog.h"
#include "UIStyleSettings.h"
#include "UIStyleSettingsDialog.h"
#include "DictManagementDialog.h"
#include <WeaselConstants.h>
#include <WeaselIPC.h>
#include <WeaselIPCData.h>
#include <WeaselUtility.h>
#include <WeaselWorkspace.h>
#pragma warning(disable : 4005)
#include <rime_api.h>
#include <rime_levers_api.h>
#pragma warning(default : 4005)
#include <filesystem>
#include <fstream>
#include <iostream>
#include "PreparedWorkspace.h"
#include <WeaselPrebuilt.h>

namespace {

constexpr int kDictCliUsageError = 2;

bool IsDictCommand(const std::wstring& value, const wchar_t* command) {
  return _wcsicmp(value.c_str(), command) == 0;
}

RimeLeversApi* GetLeversApi() {
  RimeModule* levers = rime_get_api()->find_module("levers");
  if (!levers)
    return nullptr;
  return (RimeLeversApi*)levers->get_api();
}

void PrintDictCliUsage() {
  std::wcerr << L"Usage: WeaselDeployer.exe /dict <command> [arguments]\n"
             << L"Commands:\n"
             << L"  list\n"
             << L"  backup <dict-name>\n"
             << L"  restore <snapshot-file>\n"
             << L"  export <dict-name> <text-file>\n"
             << L"  import <dict-name> <text-file>\n";
}

std::filesystem::path UserDataSyncDir(RimeApi* rime) {
  char dir[MAX_PATH] = {0};
  rime->get_user_data_sync_dir(dir, _countof(dir));
  return std::filesystem::path(u8tow(dir));
}

}  // namespace

static void CreateFileIfNotExist(std::string filename) {
  std::filesystem::path file_path = WeaselUserDataPath() / u8tow(filename);
  DWORD dwAttrib = GetFileAttributes(file_path.c_str());
  if (!(INVALID_FILE_ATTRIBUTES != dwAttrib &&
        0 == (dwAttrib & FILE_ATTRIBUTE_DIRECTORY))) {
    std::wofstream o(file_path.c_str(), std::ios::app);
    o.close();
  }
}
Configurator::Configurator() {
  CreateFileIfNotExist("default.custom.yaml");
  CreateFileIfNotExist("weasel.custom.yaml");
}

static void InitializeDeployer(const std::filesystem::path& shared,
                               const std::filesystem::path& user,
                               const std::filesystem::path& logs,
                               const std::filesystem::path& staging = {}) {
  RIME_STRUCT(RimeTraits, weasel_traits);
  std::string shared_dir = wtou8(shared.wstring());
  std::string user_dir = wtou8(user.wstring());
  weasel_traits.shared_data_dir = shared_dir.c_str();
  weasel_traits.user_data_dir = user_dir.c_str();
  std::string stage = wtou8(staging.wstring());
  if (!stage.empty())
    weasel_traits.staging_dir = stage.c_str();
  weasel_traits.prebuilt_data_dir = weasel_traits.shared_data_dir;
  std::string distribution_name = wtou8(get_weasel_ime_name());
  weasel_traits.distribution_name = distribution_name.c_str();
  weasel_traits.distribution_code_name = WEASEL_CODE_NAME;
  weasel_traits.distribution_version = WEASEL_PRODUCT_VERSION;
  weasel_traits.app_name = "rime.weasel";
  std::string log_dir = wtou8(logs.wstring());
  weasel_traits.log_dir = log_dir.c_str();
  RimeApi* rime_api = rime_get_api();
  assert(rime_api);
  rime_api->setup(&weasel_traits);
  LOG(INFO) << "WeaselDeployer reporting.";
  rime_api->deployer_initialize(NULL);
}

void Configurator::Initialize() {
  InitializeDeployer(WeaselSharedDataPath(), WeaselUserDataPath(),
                     WeaselLogPath());
}

static int DeployConfigs() {
  RimeApi* rime = rime_get_api();
  if (!rime->deploy()) {
    LOG(ERROR) << "Failed to deploy the input schemas.";
    return 3;
  }
  if (!rime->deploy_config_file("weasel.yaml", "config_version")) {
    LOG(ERROR) << "Failed to deploy weasel.yaml.";
    return 4;
  }
  return 0;
}

static int CompileAppearance(const std::filesystem::path& shared,
                             const std::filesystem::path& user,
                             const std::filesystem::path& logs,
                             bool notify_server) {
  namespace fs = std::filesystem;
  // Rime compares config source timestamps at whole-second resolution. A
  // fresh staging directory also keeps the old style readable until success.
  const auto build = user / L"build";
  const auto stage = build / (L".appearance-" + std::to_wstring(GetCurrentProcessId())
                              + L"-" + std::to_wstring(GetTickCount64()));
  try {
    fs::create_directories(build);
    if (!fs::create_directory(stage))
      return 1;
    struct Cleanup {
      const fs::path& path;
      ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{stage};
    InitializeDeployer(shared, user, logs, stage);
    if (!rime_get_api()->deploy_config_file("weasel.yaml", "config_version") ||
        !MoveFileExW((stage / L"weasel.yaml").c_str(), (build / L"weasel.yaml").c_str(),
                     MOVEFILE_REPLACE_EXISTING))
      return 4;
  } catch (const fs::filesystem_error& e) {
    LOG(ERROR) << e.what();
    return 4;
  }
  if (notify_server) {
    weasel::Client client;
    if (client.Connect() && !client.RefreshAppearance())
      return 6;
  }
  return 0;
}

int Configurator::ApplyAppearance() {
  return CompileAppearance(WeaselSharedDataPath(), WeaselUserDataPath(),
                           WeaselLogPath(), true);
}

// Always let native deployment reconcile the prepared cache against the real
// inputs, run installation/user-dictionary upgrades and clean its trash. Only
// this final pass may touch the original profile's mutable state.
static int FinishWorkspace(PreparedWorkspace& stage,
                           const std::filesystem::path& shared,
                           const std::filesystem::path& user,
                           const std::filesystem::path& logs, bool ready) {
  try {
    // Recreate components: their config resolvers bind the staging path at
    // registration, before the first config is opened.
    rime_get_api()->finalize();
    InitializeDeployer(shared, user, logs, stage.Build());
    if (!ready)
      weasel::SeedWanxiangPrebuilt(rime_get_api(), shared, user, stage.Build());
    const int result = DeployConfigs();
    rime_get_api()->finalize();
    if (!result)
      stage.Publish(user);
    return result;
  } catch (const std::filesystem::filesystem_error& e) {
    LOG(ERROR) << e.what();
    return 1;
  }
}

int Configurator::DeployTo(const std::filesystem::path& shared_dir,
                           const std::filesystem::path& user_dir,
                           bool appearance_only, bool prepare_only) {
  namespace fs = std::filesystem;
  try {
    if (!fs::is_regular_file(shared_dir / L"default.yaml") ||
        !fs::is_regular_file(shared_dir / L"weasel.yaml") || user_dir.empty())
      return 2;
    const auto user = fs::weakly_canonical(fs::absolute(user_dir));
    const auto shared = fs::canonical(shared_dir);
    if (!weasel::IsDetachedUserDirectory(user_dir, shared,
                                         WeaselUserDataPath()))
      return 2;
    auto logs = user / L"logs";
    fs::create_directories(logs);
    if (appearance_only)
      return CompileAppearance(shared, user, logs, false);
    InitializeDeployer(shared, user, logs);
    if (prepare_only) {
      auto rime = rime_get_api();
      weasel::SeedWanxiangPrebuilt(rime, shared, user, user / L"build");
      return RIME_API_AVAILABLE(rime, run_task) &&
                     rime->run_task("workspace_update") &&
                     rime->deploy_config_file("weasel.yaml", "config_version")
                 ? 0 : 3;
    }
    PreparedWorkspace stage;
    const bool ready = stage.Prepare(shared, user);
    return FinishWorkspace(stage, shared, user, logs, ready);
  } catch (const PreparedWorkspace::LinkedBuild&) {
    return 2;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

static bool configure_switcher(RimeLeversApi* api,
                               RimeSwitcherSettings* switchcer_settings,
                               bool* reconfigured) {
  RimeCustomSettings* settings = (RimeCustomSettings*)switchcer_settings;
  if (!api->load_settings(settings))
    return false;
  SwitcherSettingsDialog dialog(switchcer_settings);
  if (dialog.DoModal() == IDOK) {
    if (api->save_settings(settings))
      *reconfigured = true;
    return true;
  }
  return false;
}

static bool configure_ui(RimeLeversApi* api,
                         UIStyleSettings* ui_style_settings,
                         bool* reconfigured) {
  RimeCustomSettings* settings = ui_style_settings->settings();
  if (!api->load_settings(settings))
    return false;
  UIStyleSettingsDialog dialog(ui_style_settings);
  if (dialog.DoModal() == IDOK) {
    if (api->save_settings(settings))
      *reconfigured = true;
    return true;
  }
  return false;
}

int Configurator::Run(bool installing) {
  RimeModule* levers = rime_get_api()->find_module("levers");
  if (!levers)
    return 1;
  RimeLeversApi* api = (RimeLeversApi*)levers->get_api();
  if (!api)
    return 1;

  bool reconfigured = false;

  RimeSwitcherSettings* switcher_settings = api->switcher_settings_init();
  UIStyleSettings ui_style_settings;

  bool skip_switcher_settings =
      installing && !api->is_first_run((RimeCustomSettings*)switcher_settings);
  bool skip_ui_style_settings =
      installing && !api->is_first_run(ui_style_settings.settings());

  (skip_switcher_settings ||
   configure_switcher(api, switcher_settings, &reconfigured)) &&
      (skip_ui_style_settings ||
       configure_ui(api, &ui_style_settings, &reconfigured));

  api->custom_settings_destroy((RimeCustomSettings*)switcher_settings);

  if (installing || reconfigured) {
    return UpdateWorkspace(reconfigured);
  }
  return 0;
}

int Configurator::UpdateWorkspace(bool report_errors) {
  PreparedWorkspace stage;
  bool ready = false;
  bool native_in_place = false;
  const auto user = WeaselUserDataPath();
  try {
    ready = stage.Prepare(WeaselSharedDataPath(), user);
  } catch (const PreparedWorkspace::LinkedBuild& link) {
    LOG(WARNING) << "Linked build path " << link.path.u8string()
                 << "; falling back to exclusive native in-place deployment.";
    native_in_place = true;
  } catch (const std::exception& e) {
    LOG(ERROR) << e.what();
    return 1;
  }

  HANDLE hMutex = CreateMutex(NULL, TRUE, L"WeaselDeployerMutex");
  if (!hMutex) {
    LOG(ERROR) << "Error creating WeaselDeployerMutex.";
    return 1;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    LOG(WARNING) << "another deployer process is running; aborting operation.";
    CloseHandle(hMutex);
    if (report_errors) {
      // MessageBox(NULL,
      // L"正在執行另一項部署任務，方纔所做的修改將在輸入法再次啓動後生效。",
      // L"【小狼毫】", MB_OK | MB_ICONINFORMATION);
      MSG_BY_IDS(IDS_STR_DEPLOYING_RESTARTREQ, IDS_STR_WEASEL,
                 MB_OK | MB_ICONINFORMATION);
    }
    return 1;
  }

  weasel::Client client;
  const bool service_was_running = client.Connect();
  if (!service_was_running && GetLastError() != ERROR_FILE_NOT_FOUND) {
    LOG(ERROR) << "Cannot establish whether the input service is running.";
    CloseHandle(hMutex);
    return 5;
  }
  if (service_was_running) {
    LOG(INFO) << "Turning WeaselServer into maintenance mode.";
    if (!client.StartMaintenance()) {
      CloseHandle(hMutex);
      if (client.Connect())
        client.EndMaintenance();
      return 5;
    }
  }

  const int result = native_in_place
                         ? DeployConfigs()
                         : FinishWorkspace(stage, WeaselSharedDataPath(), user,
                                           WeaselLogPath(), ready);

  CloseHandle(hMutex);  // should be closed before resuming service.

  if (client.Connect()) {
    LOG(INFO) << "Resuming service.";
    if (!client.EndMaintenance() && !result)
      return 5;
  } else if (service_was_running && !result) {
    LOG(ERROR)
        << "Deployed the workspace but could not reconnect to WeaselServer.";
    return 5;
  }
  return result;
}

int Configurator::DictManagement() {
  HANDLE hMutex = CreateMutex(NULL, TRUE, L"WeaselDeployerMutex");
  if (!hMutex) {
    LOG(ERROR) << "Error creating WeaselDeployerMutex.";
    return 1;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    LOG(WARNING) << "another deployer process is running; aborting operation.";
    CloseHandle(hMutex);
    // MessageBox(NULL, L"正在執行另一項部署任務，請稍候再試。", L"【小狼毫】",
    // MB_OK | MB_ICONINFORMATION);
    MSG_BY_IDS(IDS_STR_DEPLOYING_WAIT, IDS_STR_WEASEL,
               MB_OK | MB_ICONINFORMATION);
    return 1;
  }

  weasel::Client client;
  if (client.Connect()) {
    LOG(INFO) << "Turning WeaselServer into maintenance mode.";
    client.StartMaintenance();
  }

  {
    RimeApi* rime = rime_get_api();
    if (RIME_API_AVAILABLE(rime, run_task)) {
      rime->run_task("installation_update");  // setup user data sync dir
    }
    DictManagementDialog dlg;
    dlg.DoModal();
  }

  CloseHandle(hMutex);  // should be closed before resuming service.

  if (client.Connect()) {
    LOG(INFO) << "Resuming service.";
    client.EndMaintenance();
  }
  return 0;
}

int Configurator::DictManagement(const std::vector<std::wstring>& args) {
  if (args.empty()) {
    return DictManagement();
  }

  const std::wstring& command = args.front();
  if (IsDictCommand(command, L"help")) {
    PrintDictCliUsage();
    return args.size() == 1 ? 0 : kDictCliUsageError;
  }

  const bool list = IsDictCommand(command, L"list");
  const bool backup = IsDictCommand(command, L"backup");
  const bool restore = IsDictCommand(command, L"restore");
  const bool export_dict = IsDictCommand(command, L"export");
  const bool import_dict = IsDictCommand(command, L"import");

  const size_t expected_args =
      list ? 1 : (backup || restore ? 2 : (export_dict || import_dict ? 3 : 0));
  if (!expected_args || args.size() != expected_args) {
    PrintDictCliUsage();
    return kDictCliUsageError;
  }

  HANDLE hMutex = CreateMutex(NULL, TRUE, L"WeaselDeployerMutex");
  if (!hMutex) {
    LOG(ERROR) << "Error creating WeaselDeployerMutex.";
    return 1;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    LOG(WARNING) << "another deployer process is running; aborting operation.";
    CloseHandle(hMutex);
    return 1;
  }

  weasel::Client client;
  if (client.Connect()) {
    LOG(INFO) << "Turning WeaselServer into maintenance mode.";
    client.StartMaintenance();
  }

  RimeApi* rime = rime_get_api();
  RimeLeversApi* api = GetLeversApi();
  int result = 0;

  if (!api) {
    LOG(ERROR) << "Rime levers module is unavailable.";
    result = 1;
  } else if (RIME_API_AVAILABLE(rime, run_task)) {
    rime->run_task("installation_update");
  }

  if (!result && list) {
    RimeUserDictIterator iter = {0};
    if (!api->user_dict_iterator_init(&iter)) {
      LOG(ERROR) << "Failed to enumerate user dictionaries.";
      result = 1;
    } else {
      while (const char* dict = api->next_user_dict(&iter)) {
        std::wcout << u8tow(dict) << std::endl;
      }
      api->user_dict_iterator_destroy(&iter);
    }
  } else if (!result && backup) {
    const std::string dict_name = wtou8(args[1]);
    if (!api->backup_user_dict(dict_name.c_str())) {
      LOG(ERROR) << "Failed to backup user dictionary: " << dict_name;
      result = 1;
    } else {
      const std::filesystem::path snapshot =
          UserDataSyncDir(rime) / (args[1] + L".userdb.txt");
      std::wcout << snapshot.wstring() << std::endl;
    }
  } else if (!result && restore) {
    const std::string snapshot = wtou8(args[1]);
    if (!api->restore_user_dict(snapshot.c_str())) {
      LOG(ERROR) << "Failed to restore user dictionary: " << snapshot;
      result = 1;
    }
  } else if (!result && export_dict) {
    const std::string dict_name = wtou8(args[1]);
    const std::string text_file = wtou8(args[2]);
    const int count =
        api->export_user_dict(dict_name.c_str(), text_file.c_str());
    if (count < 0) {
      LOG(ERROR) << "Failed to export user dictionary: " << dict_name;
      result = 1;
    } else {
      std::wcout << count << std::endl;
    }
  } else if (!result && import_dict) {
    const std::string dict_name = wtou8(args[1]);
    const std::string text_file = wtou8(args[2]);
    const int count =
        api->import_user_dict(dict_name.c_str(), text_file.c_str());
    if (count < 0) {
      LOG(ERROR) << "Failed to import user dictionary: " << dict_name;
      result = 1;
    } else {
      std::wcout << count << std::endl;
    }
  }

  CloseHandle(hMutex);  // should be closed before resuming service.

  if (client.Connect()) {
    LOG(INFO) << "Resuming service.";
    client.EndMaintenance();
  }
  return result;
}

int Configurator::SyncUserData() {
  HANDLE hMutex = CreateMutex(NULL, TRUE, L"WeaselDeployerMutex");
  if (!hMutex) {
    LOG(ERROR) << "Error creating WeaselDeployerMutex.";
    return 1;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    LOG(WARNING) << "another deployer process is running; aborting operation.";
    CloseHandle(hMutex);
    // MessageBox(NULL, L"正在執行另一項部署任務，請稍候再試。", L"【小狼毫】",
    // MB_OK | MB_ICONINFORMATION);
    MSG_BY_IDS(IDS_STR_DEPLOYING_WAIT, IDS_STR_WEASEL,
               MB_OK | MB_ICONINFORMATION);
    return 1;
  }

  weasel::Client client;
  if (client.Connect()) {
    LOG(INFO) << "Turning WeaselServer into maintenance mode.";
    client.StartMaintenance();
  }

  RimeApi* rime = rime_get_api();
  const bool syncing = rime->sync_user_data();
  if (syncing) {
    rime->join_maintenance_thread();
  } else {
    LOG(ERROR) << "Error syncing user data.";
  }

  CloseHandle(hMutex);  // should be closed before resuming service.

  if (client.Connect()) {
    LOG(INFO) << "Resuming service.";
    client.EndMaintenance();
  }
  return syncing ? 0 : 1;
}
