#include <windows.h>
#include <RimeWithWeasel.h>
#include <WeaselWorkspace.h>
#include <fstream>
#include <iostream>
#include <process.h>

// Run only on a freshly deployed, detached probe_letters fixture.
int wmain(int argc, wchar_t** argv) {
  if (argc != 4 || !weasel::IsDetachedUserDirectory(
                       argv[2], argv[1], WeaselUserDataPath()))
    return 2;
  const fs::path user(argv[2]);
  const auto shared = fs::path(argv[1]).u8string();
  const auto profile = user.u8string();
  const auto logs = (user / "logs").u8string();
  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = shared.c_str();
  traits.user_data_dir = profile.c_str();
  traits.prebuilt_data_dir = shared.c_str();
  traits.log_dir = logs.c_str();
  traits.app_name = "rime.refresh-probe";
  weasel::UI ui;
  RimeWithWeaselHandler handler(&ui, &traits);
  handler.Initialize();
  wchar_t info[WEASEL_IPC_BUFFER_LENGTH] = L"session.client_app=probe.exe\n.\n";
  std::wstring response;
  auto receive = [&](std::wstring& line) {
    response += line;
    return true;
  };
  const auto session = handler.AddSession(info, receive);
  if (!session || !handler.ProcessKeyEvent({'j', 0}, session, receive) ||
      !ui.status().composing)
    return 3;

  const int points = ui.style().font_point + 3;
  std::ofstream(user / "weasel.custom.yaml")
      << "patch:\n  style/font_point: " << points << "\n";
  const auto quoted = [](const wchar_t* arg) {
    return L"\"" + std::wstring(arg) + L"\"";
  };
  if (_wspawnl(_P_WAIT, argv[3], quoted(argv[3]).c_str(), L"/appearance-to",
               quoted(argv[1]).c_str(), quoted(argv[2]).c_str(), nullptr))
    return 4;
  if (!handler.RefreshAppearance() || ui.style().font_point != points ||
      handler.FindSession(session) != session)
    return 5;
  response.clear();
  handler.ProcessKeyEvent({}, session, receive);
  if (!ui.status().composing || response.find(L"\nstyle=") == response.npos)
    return 6;
  handler.ProcessKeyEvent({' ', 0}, session, receive);
  if (response.find(L"commit=甲") == response.npos)
    return 7;
  handler.Finalize();
  std::cout << "Refresh preserved session and pending candidate; updated font: "
            << points << "\n";
}
