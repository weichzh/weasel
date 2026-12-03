#include "CandidatePreview.h"
#include "PatchYaml.h"

#include <WeaselRimeStyle.h>
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>

namespace settings {
namespace {
constexpr UINT kUpdateScrollbars = WM_APP + 0x36a;

std::string Read(const fs::path& path) {
  if (!fs::exists(path))
    return {};
  std::ifstream input(path, std::ios::binary);
  if (!input)
    throw std::runtime_error("无法读取预览配置：" + Utf8(path.wstring()));
  return {std::istreambuf_iterator<char>(input), {}};
}

// Rime patch maps may contain slash-separated keys at any level.
const Node* Find(const Node* node, std::string_view path) {
  if (!node || node->type != YAML_MAPPING_START_EVENT)
    return nullptr;
  for (size_t i = 0; i + 1 < node->children.size(); i += 2) {
    const auto& key = node->children[i].value;
    if (key == path)
      return &node->children[i + 1];
    if (path.size() > key.size() && path.starts_with(key) &&
        path[key.size()] == '/')
      if (auto found =
              Find(&node->children[i + 1], path.substr(key.size() + 1)))
        return found;
  }
  return nullptr;
}

struct StyleConfig {
  Yaml frontend, personal, built, custom;
  std::map<std::string, std::string> draft;
  std::string cached;
  explicit StyleConfig(const Workspace& w, const StylePatch& patch)
      : frontend(Read(w.shared / L"weasel.yaml")),
        personal(Read(w.shared / L"personal-style.yaml")),
        built(Read(w.user / L"build" / L"weasel.yaml")),
        custom(Read(w.user / L"weasel.custom.yaml")) {
    for (const auto& [key, value] : patch)
      draft[key] = value;
  }
  bool Get(const char* key, std::string& value) const {
    if (auto it = draft.find(key); it != draft.end()) {
      value = it->second;
      return true;
    }
    const Node* layers[] = {custom.Root().Key("patch"), &built.Root(),
                            personal.Root().Key("defaults"), &frontend.Root()};
    for (auto layer : layers) {
      if (auto node = Find(layer, key)) {
        if (node->type != YAML_SCALAR_EVENT)
          return false;
        value = node->value;
        return true;
      }
    }
    return false;
  }
};
StyleConfig& Config(RimeConfig* config) {
  return *static_cast<StyleConfig*>(config->ptr);
}
Bool GetString(RimeConfig* config, const char* key, char* out, size_t size) {
  std::string value;
  if (!Config(config).Get(key, value) || !size || value.size() >= size)
    return False;
  std::memcpy(out, value.c_str(), value.size() + 1);
  return True;
}
const char* GetCString(RimeConfig* config, const char* key) {
  auto& source = Config(config);
  return source.Get(key, source.cached) ? source.cached.c_str() : nullptr;
}
Bool GetInt(RimeConfig* config, const char* key, int* out) {
  std::string value;
  if (!Config(config).Get(key, value))
    return False;
  auto [end, error] =
      std::from_chars(value.data(), value.data() + value.size(), *out);
  return error == std::errc{} && end == value.data() + value.size();
}
Bool GetBool(RimeConfig* config, const char* key, Bool* out) {
  std::string value;
  if (!Config(config).Get(key, value))
    return False;
  if (value == "true" || value == "True" || value == "1")
    *out = True;
  else if (value == "false" || value == "False" || value == "0")
    *out = False;
  else
    return False;
  return True;
}

bool DarkMode() {
  DWORD light = 1, size = sizeof(light);
  RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  return !light;
}
}  // namespace

CandidatePreview::~CandidatePreview() {
  Close();
}

void CandidatePreview::Open(HWND parent, const RECT& bounds) {
  Close();
  host_ = CreateWindowExW(0, L"STATIC", L"",
                          WS_CHILD | WS_CLIPCHILDREN | WS_HSCROLL | WS_VSCROLL,
                          bounds.left, bounds.top, bounds.right - bounds.left,
                          bounds.bottom - bounds.top, parent, nullptr,
                          GetModuleHandleW(nullptr), nullptr);
  if (!host_ ||
      !SetWindowSubclass(host_, HostProc, 1,
                         reinterpret_cast<DWORD_PTR>(this)) ||
      !ui_.CreateEmbedded(host_) ||
      !SetWindowSubclass(ui_.hwnd(), PanelProc, 1,
                         reinterpret_cast<DWORD_PTR>(this))) {
    Close();
    throw std::runtime_error("无法创建候选窗预览。");
  }
}

void CandidatePreview::Restyle(const Workspace& workspace,
                               const StylePatch& patch,
                               const std::string& previewSchemeId) {
  if (!host_)
    return;
  StyleConfig source(workspace, patch);
  RimeConfig config{&source};
  RimeApi api{};
  api.config_get_string = GetString;
  api.config_get_cstring = GetCString;
  api.config_get_int = GetInt;
  api.config_get_bool = GetBool;
  weasel::UIStyle style;
  std::string color = previewSchemeId;
  if (color.empty() && DarkMode())
    source.Get("style/color_scheme_dark", color);
  weasel::RimeStyleReader(&api).Load(&config, style, true, color);
  style.click_to_capture = false;
  ui_.style() = std::move(style);
  weasel::Context context;
  context.preedit.str = L"shi jie";
  context.cinfo.candies = {weasel::Text(L"世界"), weasel::Text(L"时节"),
                           weasel::Text(L"使节")};
  context.cinfo.labels = {weasel::Text(L"1"), weasel::Text(L"2"),
                          weasel::Text(L"3")};
  context.cinfo.comments = {weasel::Text(L"shì jiè"), weasel::Text(L""),
                            weasel::Text(L"")};
  context.cinfo.highlighted = 0;
  context.cinfo.is_last_page = true;
  weasel::Status status;
  status.composing = true;
  ui_.ctx() = std::move(context);
  ui_.status() = std::move(status);
  ui_.Refresh();
  UpdateScrollbars();
}
void CandidatePreview::Move(const RECT& bounds) {
  if (host_) {
    MoveWindow(host_, bounds.left, bounds.top, bounds.right - bounds.left,
               bounds.bottom - bounds.top, TRUE);
    UpdateScrollbars();
  }
}
void CandidatePreview::Show(bool visible) {
  if (!host_)
    return;
  ShowWindow(host_, visible ? SW_SHOWNA : SW_HIDE);
  if (visible)
    ui_.Show();
  else
    ui_.Hide();
}
LRESULT CALLBACK CandidatePreview::HostProc(HWND hwnd,
                                            UINT message,
                                            WPARAM wParam,
                                            LPARAM lParam,
                                            UINT_PTR,
                                            DWORD_PTR data) {
  auto* self = reinterpret_cast<CandidatePreview*>(data);
  switch (message) {
    case WM_SIZE:
    case kUpdateScrollbars:
      self->UpdateScrollbars();
      break;
    case WM_HSCROLL:
    case WM_VSCROLL:
      self->Scroll(message == WM_HSCROLL ? SB_HORZ : SB_VERT, LOWORD(wParam));
      return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
      SCROLLINFO vertical{sizeof(vertical), SIF_RANGE | SIF_PAGE};
      GetScrollInfo(hwnd, SB_VERT, &vertical);
      const bool horizontal = message == WM_MOUSEHWHEEL ||
                              (GET_KEYSTATE_WPARAM(wParam) & MK_SHIFT) ||
                              vertical.nMax < static_cast<int>(vertical.nPage);
      const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
      self->Scroll(horizontal ? SB_HORZ : SB_VERT, 0,
                   message == WM_MOUSEHWHEEL ? -delta : delta);
      return 0;
    }
    case WM_NCDESTROY:
      RemoveWindowSubclass(hwnd, HostProc, 1);
      break;
  }
  return DefSubclassProc(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK CandidatePreview::PanelProc(HWND hwnd,
                                             UINT message,
                                             WPARAM wParam,
                                             LPARAM lParam,
                                             UINT_PTR,
                                             DWORD_PTR data) {
  auto* self = reinterpret_cast<CandidatePreview*>(data);
  if (message == WM_WINDOWPOSCHANGED) {
    auto* position = reinterpret_cast<WINDOWPOS*>(lParam);
    if (!(position->flags & SWP_NOSIZE) && self->host_)
      PostMessageW(self->host_, kUpdateScrollbars, 0, 0);
  } else if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) {
    return SendMessageW(self->host_, message, wParam, lParam);
  } else if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, PanelProc, 1);
  }
  return DefSubclassProc(hwnd, message, wParam, lParam);
}

void CandidatePreview::UpdateScrollbars() {
  if (!host_ || !ui_.hwnd() || updating_)
    return;
  updating_ = true;
  RECT panel{};
  GetWindowRect(ui_.hwnd(), &panel);
  const int width = panel.right - panel.left;
  const int height = panel.bottom - panel.top;
  // Updating either scrollbar may change the available client rectangle.
  for (int pass = 0; pass != 3; ++pass) {
    RECT client{};
    GetClientRect(host_, &client);
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE};
    info.nMin = 0;
    info.nMax = (std::max)(0, width - 1);
    info.nPage = (std::max)(0L, client.right - client.left);
    SetScrollInfo(host_, SB_HORZ, &info, TRUE);
    GetClientRect(host_, &client);
    info.nMax = (std::max)(0, height - 1);
    info.nPage = (std::max)(0L, client.bottom - client.top);
    SetScrollInfo(host_, SB_VERT, &info, TRUE);
  }
  SetWindowPos(ui_.hwnd(), nullptr, -GetScrollPos(host_, SB_HORZ),
               -GetScrollPos(host_, SB_VERT), 0, 0,
               SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  updating_ = false;
}

void CandidatePreview::Scroll(int bar, int command, int wheel) {
  SCROLLINFO info{sizeof(info), SIF_ALL};
  if (!GetScrollInfo(host_, bar, &info))
    return;
  int position = info.nPos;
  const int line = MulDiv(32, GetDpiForWindow(host_), 96);
  if (wheel) {
    position -= MulDiv(wheel, line * 3, WHEEL_DELTA);
  } else {
    switch (command) {
      case SB_LINEUP:
        position -= line;
        break;
      case SB_LINEDOWN:
        position += line;
        break;
      case SB_PAGEUP:
        position -= static_cast<int>(info.nPage);
        break;
      case SB_PAGEDOWN:
        position += static_cast<int>(info.nPage);
        break;
      case SB_THUMBPOSITION:
      case SB_THUMBTRACK:
        position = info.nTrackPos;
        break;
      case SB_TOP:
        position = info.nMin;
        break;
      case SB_BOTTOM:
        position = info.nMax;
        break;
      default:
        return;
    }
  }
  info.fMask = SIF_POS;
  info.nPos = position;
  SetScrollInfo(host_, bar, &info, TRUE);
  SetWindowPos(ui_.hwnd(), nullptr, -GetScrollPos(host_, SB_HORZ),
               -GetScrollPos(host_, SB_VERT), 0, 0,
               SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void CandidatePreview::Close() {
  ui_.Destroy(true);
  if (host_)
    DestroyWindow(host_);
  host_ = nullptr;
}
}  // namespace settings
