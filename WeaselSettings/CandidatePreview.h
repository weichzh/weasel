#pragma once

#include "Settings.h"
#include <WeaselUI.h>

namespace settings {
// The rectangle is in the parent's client coordinates. The host clips the
// real WeaselUI child, so large candidate layouts never cover other controls.
class CandidatePreview {
 public:
  CandidatePreview() = default;
  ~CandidatePreview();
  CandidatePreview(const CandidatePreview&) = delete;
  CandidatePreview& operator=(const CandidatePreview&) = delete;

  void Open(HWND parent, const RECT& bounds);
  void Restyle(const Workspace& workspace,
               const StylePatch& patch,
               const std::string& previewSchemeId = {});
  void Move(const RECT& bounds);
  void Show(bool visible);
  void Close();
  HWND Host() const { return host_; }

 private:
  static LRESULT CALLBACK HostProc(HWND hwnd,
                                   UINT message,
                                   WPARAM wParam,
                                   LPARAM lParam,
                                   UINT_PTR id,
                                   DWORD_PTR data);
  static LRESULT CALLBACK PanelProc(HWND hwnd,
                                    UINT message,
                                    WPARAM wParam,
                                    LPARAM lParam,
                                    UINT_PTR id,
                                    DWORD_PTR data);
  void UpdateScrollbars();
  void Scroll(int bar, int command, int wheel = 0);

  HWND host_{};
  bool updating_ = false;
  weasel::UI ui_;
};
}  // namespace settings
