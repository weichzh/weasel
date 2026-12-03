#pragma once

#include "Settings.h"

#include <WeaselUI.h>
#include <rime_api.h>

namespace settings {
class Trial {
 public:
  Trial() = default;
  ~Trial();
  Trial(const Trial&) = delete;
  Trial& operator=(const Trial&) = delete;

  bool Available(const Workspace& workspace) const;
  void Open(const Workspace& workspace, HWND owner, HWND input, HWND output);
  void Close();
  bool Key(int key, int modifiers = 0);
  void Cancel();
  void Restyle(const Appearance& draft, const Appearance& original);
  void Reposition();
  void SetActive(bool active);
#ifdef WEASEL_TRIAL_CAPTURE
  HWND CandidateWindow() { return ui_.hwnd(); }
#endif

 private:
  void Update();

  weasel::UI ui_;
  fs::path temporary_;
  HMODULE dll_{};
  RimeApi* api_{};
  RimeSessionId session_{};
  HWND owner_{}, input_{}, output_{};
  bool active_ = false;
  std::wstring committed_;
};
}  // namespace settings
