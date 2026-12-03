#include "Settings.h"
#include "SettingsTheme.h"
#include "SettingIndex.h"
#include "PatchYaml.h"
#include <set>
#include "Trial.h"
#include "CandidatePreview.h"
#include "SkinEditor.h"
#include "RimePages.h"
#include "WeaselConstants.h"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <imm.h>
#include <objbase.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>

#ifdef WEASEL_TRIAL_CAPTURE
#include "../test/WeaselTrialCapture.h"
#endif

using namespace settings;

namespace {
constexpr UINT kDeployed = WM_APP + 1;
constexpr UINT kAppearanceChanged = WM_APP + 2;
constexpr UINT kFocusSearch = WM_APP + 4;
constexpr UINT_PTR kWatchCustomFiles = 1;
constexpr int kRailWidth = 150;
constexpr int kMinWidth = 710 + kRailWidth;
constexpr int kLayoutHeight = 560;
constexpr int kMinHeight = 490;
constexpr int kPageTitleY = 72;
constexpr int kPageSegmentsY = 114;
constexpr std::array kPageTitles{L"输入方案", L"外观", L"词与短语", L"快捷键",
                                 L"搜索设置"};
constexpr wchar_t kWindowClass[] = L"WeaselSettings";
constexpr wchar_t kTitle[] = L"小狼毫设置 " WEASEL_PRODUCT_VERSION;

class ComApartment {
 public:
  ComApartment() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
      throw std::runtime_error("无法初始化候选窗口所需的 COM。");
  }
  ~ComApartment() { CoUninitialize(); }
};

struct ApplyResult {
  std::wstring error;
  std::optional<Profile> deployed;
};

enum Id {
  Tabs = 100,
  Layout,
  Context,
  ThemeChoice,
  FontSize,
  Orientation,
  Spacing,
  WordsList,
  WordKind,
  WordText,
  WordCode,
  Add,
  Remove,
  ImportFile,
  TrialInput,
  TrialOutput,
  WordSearch,
  WordWeight,
  EditWord,
  CancelWordEdit,
  WordCount,
  StatusText,
  DarkTheme,
  EditLight,
  EditDark,
  ToWanxiang,
  ToSchemas,
  SkinTab,
  PrefTab,
  Inline,
  Scroll,
  Reverse,
  PageCount,
  CheckCounts,
  PreviewMode,
  Diagnostics,
  Changes,
  Query,
  Scope,
  Results,
  ScalarValue,
  StageValue,
  RemoveValue,
  OpenSource,
  OnlyCustom,
  GoSetting,
  NewApp,
  DetailEmpty,
  UnstageValue,
  ViewEffective,
  AppName = 211,
  SourcePath = 221,
  SourceTextBox,
  SourceHint,
  InsertPatch,
  SourceSaveHint,
  DetailOverride = 231,
  DetailPending,
  DetailEffective,
  DetailScope,
  DetailFile
};

struct Element {
  HWND hwnd;
  int page;
  int x, y, width, height;
  bool growX, growY;
};

class Window {
 public:
  Window(Workspace workspace, bool first)
      : workspace_(std::move(workspace)), first_(first) {
    CheckWorkspace(workspace_);
    profile_ = Load(workspace_);
    first_ = first_ && profile_.hasWanxiang;
    migrationPending_ = first_ && !InspectMigration(workspace_).missing.empty();
    draft_ = profile_.draft;
  }

  static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    auto self =
        reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<Window*>(
          reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
      self->hwnd_ = hwnd;
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self)
      return DefWindowProcW(hwnd, message, wp, lp);
    try {
      return self->Handle(message, wp, lp);
    } catch (const std::exception& e) {
      if (message == WM_CREATE)
        return -1;
      self->Status(ErrorText(e), true);
      return 0;
    }
  }

 private:
  HWND Control(const wchar_t* klass,
               const wchar_t* text,
               DWORD style,
               int id,
               int page,
               int x,
               int y,
               int width,
               int height,
               bool growX = false,
               bool growY = false,
               DWORD extended = 0) {
    auto child = CreateWindowExW(
        extended, klass, text, WS_CHILD | style, 0, 0, 0, 0, hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
    if (!child)
      throw std::runtime_error("无法创建设置控件。");
    elements_.push_back({child, page, x, y, width, height, growX, growY});
    return child;
  }

  HWND Label(const wchar_t* text,
             int page,
             int x,
             int y,
             int width,
             int height = 24,
             bool growX = false) {
    return Control(L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, page, x, y, width,
                   height, growX);
  }

  HWND Combo(int id, int page, int x, int y, int width) {
    auto combo =
        Control(WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                id, page, x, y, width, 260);
    return combo;
  }

  HWND
  Edit(int id, int page, int x, int y, int width, int limit, DWORD style = 0) {
    auto edit =
        Control(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | style,
                id, page, x, y, width, 32);
    SendMessageW(edit, EM_SETLIMITTEXT, limit, 0);
    return edit;
  }

  HWND Button(const wchar_t* text,
              int id,
              int page,
              int x,
              int y,
              int width,
              DWORD style = BS_OWNERDRAW) {
    return Control(WC_BUTTONW, text, WS_TABSTOP | style, id, page, x, y, width,
                   32);
  }

  static void Option(HWND combo, const wchar_t* label) {
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
  }
  static void Select(HWND combo, int index) {
    SendMessageW(combo, CB_SETCURSEL, index, 0);
  }
  static int Selection(HWND combo) {
    return static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
  }

  static std::wstring TextOf(HWND item) {
    std::wstring text(GetWindowTextLengthW(item) + 1, L'\0');
    text.resize(
        GetWindowTextW(item, text.data(), static_cast<int>(text.size())));
    return text;
  }

  RECT SearchBounds() const {
    // Share the navigation row edges and align the icon with the title.
    return {Px(10), Px(69), Px(kRailWidth - 10), Px(99)};
  }

  RECT SearchEditBounds() const {
    auto bounds = SearchBounds();
    bounds.left += Px(28);
    bounds.right -= Px(7);
    if (!GetWindowTextLengthW(query_))
      bounds.right -= Px(40);
    const HDC dc = GetDC(query_);
    const auto oldFont = SelectObject(dc, font_);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, oldFont);
    ReleaseDC(query_, dc);
    bounds.top += (bounds.bottom - bounds.top - metrics.tmHeight) / 2;
    bounds.bottom = bounds.top + metrics.tmHeight;
    return bounds;
  }

  void DrawSearch(HDC dc) const {
    const auto box = SearchBounds();
    const bool hc = theme::HighContrast();
    const bool enabled = IsWindowEnabled(query_);
    const bool focused = enabled && GetFocus() == query_;
    const auto outline =
        hc ? GetSysColor(enabled ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT)
           : RGB(171, 188, 178);
    const auto ink =
        hc ? outline : enabled ? RGB(68, 88, 77) : RGB(116, 127, 121);
    const int saved = SaveDC(dc);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, hc ? GetSysColor(COLOR_WINDOW) : RGB(255, 255, 255));
    SetDCPenColor(dc, outline);
    RoundRect(dc, box.left, box.top, box.right, box.bottom, Px(10), Px(10));

    const int x = box.left + Px(7);
    const int y = box.top + (box.bottom - box.top - Px(14)) / 2;
    const auto pen = CreatePen(PS_SOLID, Px(1), ink);
    SelectObject(dc, pen);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, x, y, x + Px(11), y + Px(11));
    MoveToEx(dc, x + Px(9), y + Px(9), nullptr);
    LineTo(dc, x + Px(14), y + Px(14));

    if (!focused && !GetWindowTextLengthW(query_)) {
      RECT hint = box;
      hint.right -= Px(8);
      SelectObject(dc, hintFont_);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, hc ? ink : RGB(91, 107, 98));
      DrawTextW(dc, L"Ctrl+F", -1, &hint, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    if (focused) {
      RECT line{box.left + Px(4), box.bottom - Px(3),
                box.right - Px(4), box.bottom - 1};
      SetDCBrushColor(dc, hc ? GetSysColor(COLOR_HIGHLIGHT) : RGB(28, 108, 75));
      FillRect(dc, &line, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    RestoreDC(dc, saved);
    DeleteObject(pen);
  }

  static LRESULT CALLBACK SearchProc(HWND h,
                                     UINT message,
                                     WPARAM w,
                                     LPARAM l,
                                     UINT_PTR,
                                     DWORD_PTR data) {
    auto& self = *reinterpret_cast<Window*>(data);
    if (h == self.query_) {
      if (message == WM_IME_STARTCOMPOSITION)
        self.queryComposing_ = true;
      if (message == WM_IME_ENDCOMPOSITION || message == WM_KILLFOCUS)
        self.queryComposing_ = false;
      if (message == WM_SETFOCUS || message == WM_KILLFOCUS ||
          message == WM_ENABLE) {
        const auto result = DefSubclassProc(h, message, w, l);
        const auto box = self.SearchBounds();
        InvalidateRect(self.hwnd_, &box, FALSE);
        return result;
      }
      if (self.queryComposing_ &&
          (w == VK_RETURN || w == VK_ESCAPE || w == VK_DOWN)) {
        // Let the native EDIT/IME handle candidate selection and dismissal.
        if (message == WM_GETDLGCODE)
          return DefSubclassProc(h, message, w, l) | DLGC_WANTMESSAGE;
        if (message == WM_KEYDOWN)
          return DefSubclassProc(h, message, w, l);
      }
    }
    try {
      if (message == WM_LBUTTONDOWN && self.page_ != 6)
        self.Page(6);
      if (self.page_ == 6 && (w == VK_RETURN || w == VK_ESCAPE)) {
        if (message == WM_GETDLGCODE)
          return DLGC_WANTMESSAGE;
        if (message == WM_KEYDOWN) {
          if (w == VK_ESCAPE) {
            self.Page(self.previousPage_);
            SetFocus(self.tabs_);
          } else if (const auto e = self.SelectedEntry(); e && e->page >= 0) {
            SendMessageW(self.hwnd_, WM_COMMAND, GoSetting, 0);
          } else {
            SetFocus(self.results_);
          }
          return 0;
        }
      }
      if (h == self.query_ && message == WM_GETDLGCODE && w == VK_DOWN)
        return DLGC_WANTMESSAGE;
      if (h == self.query_ && message == WM_KEYDOWN && w == VK_DOWN) {
        if (self.page_ != 6)
          self.Page(6);
        SetFocus(self.results_);
        return 0;
      }
    } catch (const std::exception& error) {
      self.Status(ErrorText(error), true);
    }
    return DefSubclassProc(h, message, w, l);
  }

  void CreateSearch() {
    query_ = Control(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, Query, -1, 0,
                     0, 0, 0);
    SetWindowSubclass(query_, SearchProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SendMessageW(query_, EM_SETCUEBANNER, FALSE,
                 reinterpret_cast<LPARAM>(L"搜索设置"));
    Label(L"筛选范围", 6, 28, 119, 82);
    scope_ = Combo(Scope, 6, 114, 113, 283);
    Button(L"仅看文件覆盖", OnlyCustom, 6, 411, 113, 124, BS_AUTOCHECKBOX);
    Button(L"添加应用规则…", NewApp, 6, -164, 113, 136);
    results_ =
        Control(L"LISTBOX", L"",
                WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                    LBS_NOINTEGRALHEIGHT,
                Results, 6, 28, 153, 654, 138, true, true, WS_EX_CLIENTEDGE);
    SetWindowSubclass(results_, SearchProc, 1,
                      reinterpret_cast<DWORD_PTR>(this));
    detailEmpty_ = Control(L"STATIC", L"没有匹配的设置。请换个关键词或放宽筛选范围。",
                           SS_LEFT, DetailEmpty, 6, 28, -260, 654, 24, true);
    constexpr std::array names{L"覆盖值", L"待应用", L"生效值", L"目标作用域",
                               L"目标文件"};
    for (int i = 0; i < static_cast<int>(names.size()); ++i) {
      const int y = -260 + i * 24;
      detailLabels_[i] = Label(names[i], 6, 28, y, 84, 22);
      detailValues_[i] = Control(L"EDIT", L"", WS_TABSTOP | ES_READONLY |
                                ES_AUTOHSCROLL, DetailOverride + i, 6,
                                116, y, 566, 22, true);
    }
    scalar_ = Edit(ScalarValue, 6, 28, -133, 161, 4096);
    SendMessageW(scalar_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"输入覆盖值"));
    Button(L"存入草稿", StageValue, 6, 199, -134, 88);
    Button(L"移除覆盖", RemoveValue, 6, 297, -134, 92);
    Button(L"前往专用页", GoSetting, 6, 399, -134, 110);
    Button(L"放弃该项草稿", UnstageValue, 6, 399, -134, 114);
    Button(L"查看生效配置…", ViewEffective, 6, 28, -134, 149);
    Button(L"在配置文件中编辑…", OpenSource, 6, -193, -134, 165);
  }

  using EntryId = std::pair<fs::path, std::string>;
  static EntryId Identity(const SettingEntry& e) { return {e.file, e.key}; }

  const SettingEntry* SelectedEntry() const {
    const auto i = SendMessageW(results_, LB_GETCURSEL, 0, 0);
    return i >= 0 && static_cast<size_t>(i) < visible_.size()
               ? &entries_[visible_[i]]
               : nullptr;
  }

  void LoadIndex() {
    const auto selected = SelectedEntry();
    const auto id = selected ? Identity(*selected) : EntryId{};
    Profile indexProfile = profile_;
    for (const auto& [file, source] : external_)
      indexProfile.customSources[file] = source;
    std::vector<SettingEntry> entries;
    try {
      entries = DiscoverSettings(workspace_, indexProfile);
    } catch (const std::exception& error) {
      if (external_.empty())
        throw;
      entries = DiscoverSettings(workspace_, profile_);
      Status(L"无法读取已保存的配置：" + ErrorText(error), true);
    }
    for (const auto& e : newApps_)
      if (!std::ranges::any_of(entries, [&](const auto& row) {
            return Identity(e) == Identity(row);
          }))
        entries.push_back(e);
    entries_ = std::move(entries);
    std::set<std::wstring> scopes;
    for (const auto& e : entries_)
      scopes.insert(e.scope);
    const auto previous = TextOf(scope_);
    SendMessageW(scope_, CB_RESETCONTENT, 0, 0);
    Option(scope_, L"所有作用域");
    for (const auto& s : scopes)
      Option(scope_, s.c_str());
    SelectScope(previous);
    Filter(id);
  }

  void SelectScope(const std::wstring& scope) {
    const auto pos = SendMessageW(scope_, CB_FINDSTRINGEXACT, -1,
                                  reinterpret_cast<LPARAM>(scope.c_str()));
    Select(scope_, pos < 0 ? 0 : static_cast<int>(pos));
  }

  void Filter(std::optional<EntryId> preferred = {}) {
    if (!preferred)
      if (const auto e = SelectedEntry())
        preferred = Identity(*e);
    auto query = TextOf(query_);
    CharLowerBuffW(query.data(), static_cast<DWORD>(query.size()));
    std::wistringstream input(query);
    const std::vector<std::wstring> terms{
        std::istream_iterator<std::wstring, wchar_t>(input), {}};
    const auto scope = TextOf(scope_);
    const auto scoped = Selection(scope_) > 0;
    const auto onlyCustom = Button_GetCheck(GetDlgItem(hwnd_, OnlyCustom));
    SendMessageW(results_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(results_, LB_RESETCONTENT, 0, 0);
    visible_.clear();
    const auto dc = GetDC(results_);
    const auto font = SelectObject(dc, font_);
    int extent = 0, selection = 0;
    for (size_t i = 0; i < entries_.size(); ++i) {
      const auto& e = entries_[i];
      if ((scoped && e.scope != scope) || (onlyCustom && !e.overridden))
        continue;
      auto line = (e.title.empty() ? L"" : e.title + L"   ") + Wide(e.key) +
                  (scoped ? L"" : L"   ·   " + e.scope);
      auto searchable = line + L" " + e.file.wstring() + L" " + e.scope;
      CharLowerBuffW(searchable.data(), static_cast<DWORD>(searchable.size()));
      if (!std::ranges::all_of(terms, [&](const auto& term) {
            return searchable.find(term) != searchable.npos;
          }))
        continue;
      if (preferred && *preferred == Identity(e))
        selection = static_cast<int>(visible_.size());
      visible_.push_back(i);
      SIZE measure{};
      GetTextExtentPoint32W(dc, line.c_str(), static_cast<int>(line.size()),
                            &measure);
      extent = std::max(extent, static_cast<int>(measure.cx));
      SendMessageW(results_, LB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(line.c_str()));
    }
    SelectObject(dc, font);
    ReleaseDC(results_, dc);
    SendMessageW(results_, LB_SETHORIZONTALEXTENT, extent + Px(8), 0);
    SendMessageW(results_, LB_SETCURSEL, selection, 0);
    SendMessageW(results_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(results_, nullptr, TRUE);
    Detail();
  }

  static bool InlineEditable(const SettingEntry& entry) {
    const bool appMode = entry.file == L"weasel.custom.yaml" &&
                         entry.key.starts_with("app_options/") &&
                         entry.key.ends_with("/ascii_mode");
    return entry.scalar && entry.page < 0 &&
           (appMode || entry.key.find_first_not_of(
                           "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXY"
                           "Z0123456789-_. /") == std::string::npos);
  }
  static std::wstring OneLine(const std::string& value) {
    if (value.empty())
      return L"（空字符串）";
    auto line = Wide(value);
    std::ranges::replace(line, L'\r', L' ');
    std::ranges::replace(line, L'\n', L' ');
    return line;
  }

  std::wstring PendingValue(const SettingEntry& e) const {
    if (auto file = draft_.overrides.find(e.file);
        file != draft_.overrides.end())
      if (auto it = file->second.find(e.key); it != file->second.end())
        return it->second ? OneLine(*it->second) : L"移除覆盖";
    if (e.page < 0)
      return L"—";
    if (e.file == L"weasel.custom.yaml") {
      auto patch =
          AppearancePatch(draft_.appearance, profile_.draft.appearance);
      if (auto it =
              std::ranges::find(patch, e.key, &StylePatch::value_type::first);
          it != patch.end())
        return OneLine(it->second);
      return L"—";
    }
    const auto& before = profile_.draft.rime;
    const auto& after = draft_.rime;
    auto join = [](const std::vector<std::string>& values) {
      std::string result;
      for (const auto& value : values) {
        if (!result.empty())
          result += ", ";
        result += value;
      }
      return OneLine(result);
    };
    if (e.key == "menu/page_size" && before.pageSize != after.pageSize)
      return after.pageSize ? std::to_wstring(*after.pageSize) : L"移除覆盖";
    if (e.key == "schema_list" && before.enabledSchemas != after.enabledSchemas)
      return join(after.enabledSchemas);
    if (e.key == "switcher/hotkeys" && before.menuHotkeys != after.menuHotkeys)
      return after.menuHotkeys ? join(*after.menuHotkeys) : L"移除覆盖";
    for (size_t i = 0; i < kRimeSwitchKeys.size(); ++i)
      if (e.key ==
              std::string("ascii_composer/switch_key/") + kRimeSwitchKeys[i] &&
          before.switchKeys[i] != after.switchKeys[i])
        return after.switchKeys[i] ? OneLine(*after.switchKeys[i])
                                   : L"移除覆盖";
    return L"—";
  }

  void Detail() {
    const auto e = SelectedEntry();
    const bool simple = e && InlineEditable(*e) && !busy_;
    EnableWindow(scalar_, simple);
    EnableWindow(GetDlgItem(hwnd_, StageValue), simple);
    EnableWindow(GetDlgItem(hwnd_, OpenSource), e && !busy_);
    EnableWindow(GetDlgItem(hwnd_, GoSetting), e && e->page >= 0 && !busy_);
    std::array<std::wstring, 5> fields;
    std::wstring value;
    bool staged = false, removing = false;
    if (e) {
      fields[0] = e->custom ? OneLine(*e->custom)
                            : e->overridden ? L"见配置文件" : L"无";
      fields[1] = PendingValue(*e);
      if (external_.contains(e->file))
        fields[1] += L"   （文件已保存，待部署）";
      fields[2] = e->effective  ? OneLine(*e->effective)
               : !e->scalar  ? L"结构化设置"
               : e->fallback ? L"未部署 · 源默认值 " + OneLine(*e->fallback)
                             : L"未找到已部署值";
      fields[3] = e->scope;
      fields[4] = e->file.wstring();
      value = Wide(
          e->custom.value_or(e->effective.value_or(e->fallback.value_or(""))));
      if (const auto file = draft_.overrides.find(e->file);
          file != draft_.overrides.end())
        if (const auto it = file->second.find(e->key);
            it != file->second.end()) {
          staged = true;
          removing = !it->second.has_value();
          value = Wide(it->second.value_or(""));
        }
    }
    EnableWindow(GetDlgItem(hwnd_, RemoveValue),
                 simple && e->overridden && !removing);
    ShowWindow(scalar_, page_ == 6 && simple ? SW_SHOWNA : SW_HIDE);
    ShowWindow(GetDlgItem(hwnd_, StageValue),
               page_ == 6 && simple ? SW_SHOWNA : SW_HIDE);
    ShowWindow(GetDlgItem(hwnd_, RemoveValue),
               page_ == 6 && simple ? SW_SHOWNA : SW_HIDE);
    ShowWindow(GetDlgItem(hwnd_, GoSetting),
               page_ == 6 && e && e->page >= 0 ? SW_SHOWNA : SW_HIDE);
    const auto unstage = GetDlgItem(hwnd_, UnstageValue);
    if (page_ == 6 && simple && !staged && GetFocus() == unstage)
      SetFocus(scalar_);
    ShowWindow(unstage, page_ == 6 && simple && staged ? SW_SHOWNA : SW_HIDE);
    const auto view = GetDlgItem(hwnd_, ViewEffective);
    ShowWindow(view, page_ == 6 && e && !e->scalar ? SW_SHOWNA : SW_HIDE);
    EnableWindow(view, e && !e->scalar && !busy_ &&
                           fs::is_regular_file(workspace_.user / L"build" /
                                               SourceFile(*e)));
    ShowWindow(detailEmpty_, page_ == 6 && !e ? SW_SHOWNA : SW_HIDE);
    for (size_t i = 0; i < fields.size(); ++i) {
      SetWindowTextW(detailValues_[i], fields[i].c_str());
      const int show = page_ == 6 && e ? SW_SHOWNA : SW_HIDE;
      ShowWindow(detailLabels_[i], show);
      ShowWindow(detailValues_[i], show);
    }
    SetWindowTextW(scalar_, value.c_str());
    SendMessageW(scalar_, EM_SETMODIFY, FALSE, 0);
  }

  void StageEntry(bool remove) {
    const auto e = SelectedEntry();
    if (!e || !InlineEditable(*e))
      return;
    const auto value = Utf8(TextOf(scalar_));
    if (!remove) {
      unsigned number = 0;
      const auto [end, err] =
          std::from_chars(value.data(), value.data() + value.size(), number);
      const bool nonnegative = err == std::errc{} &&
                               end == value.data() + value.size() &&
                               number <= INT_MAX;
      if (e->key == "menu/page_size" &&
          (!nonnegative || number < 1 || number > 10))
        throw std::runtime_error("每页候选数请输入 1–10。");
      if (e->key == "show_notifications_time" && !nonnegative)
        throw std::runtime_error("通知时长请输入非负整数（毫秒）。");
      const auto boolean = [](const auto& v) {
        return v == "true" || v == "false";
      };
      if ((e->key.ends_with("/ascii_mode") || e->key == "global_ascii" ||
           boolean(e->custom) || boolean(e->effective) ||
           boolean(e->fallback)) &&
          !boolean(value))
        throw std::runtime_error("布尔设置请输入 true 或 false。");
    }
    auto& edits = draft_.overrides[e->file];
    if ((remove && !e->overridden) || (!remove && e->custom == value))
      edits.erase(e->key);
    else
      edits[e->key] = remove ? std::nullopt : std::optional(value);
    if (edits.empty())
      draft_.overrides.erase(e->file);
    Detail();
    Update();
  }

  void UnstageEntry() {
    if (const auto e = SelectedEntry())
      if (auto file = draft_.overrides.find(e->file);
          file != draft_.overrides.end()) {
        file->second.erase(e->key);
        if (file->second.empty())
          draft_.overrides.erase(file);
        Detail();
        Update();
      }
  }
  void ExternalChanges() {
    decltype(external_) changed;
    for (const auto& [file, before] : profile_.customSources) {
      auto source = ReadCustomSource(workspace_.user / file);
      if (source != before)
        changed.emplace(file, std::move(source));
    }
    if (changed == external_)
      return;
    external_ = std::move(changed);
    Update();
    if (page_ == 6) {
      const auto edited = SendMessageW(scalar_, EM_GETMODIFY, 0, 0) != 0;
      const auto text = edited ? TextOf(scalar_) : std::wstring{};
      const auto e = SelectedEntry();
      const auto id = e ? Identity(*e) : EntryId{};
      LoadIndex();
      if (const auto current = SelectedEntry(); edited && current &&
                                                id == Identity(*current) &&
                                                InlineEditable(*current)) {
        SetWindowTextW(scalar_, text.c_str());
        SendMessageW(scalar_, EM_SETMODIFY, TRUE, 0);
      }
    } else {
      visible_.clear();
      entries_.clear();
    }
  }

  static INT_PTR CALLBACK AppDialog(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) {
      SetWindowLongPtrW(h, DWLP_USER, l);
      SendDlgItemMessageW(h, AppName, EM_SETLIMITTEXT, 255, 0);
      return TRUE;
    }
    if (m != WM_COMMAND)
      return FALSE;
    if (LOWORD(w) == IDOK) {
      auto name = TextOf(GetDlgItem(h, AppName));
      CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
      if (!name.ends_with(L".exe") || name.size() <= 4 ||
          name.front() == L' ' ||
          name.find_first_of(L"<>:\"/\\|?*") != name.npos ||
          std::ranges::any_of(name, [](wchar_t c) { return c < L' '; })) {
        MessageBoxW(h, L"请输入程序文件名，例如 notepad.exe。", L"应用规则",
                    MB_OK | MB_ICONWARNING);
        return TRUE;
      }
      *reinterpret_cast<std::wstring*>(GetWindowLongPtrW(h, DWLP_USER)) = name;
    } else if (LOWORD(w) != IDCANCEL) {
      return FALSE;
    }
    EndDialog(h, LOWORD(w));
    return TRUE;
  }

  void NewApplication() {
    std::wstring name;
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(210), hwnd_,
                        AppDialog, reinterpret_cast<LPARAM>(&name)) != IDOK)
      return;
    const auto scope = L"应用 · " + name;
    const auto key = "app_options/" + Utf8(name) + "/ascii_mode";
    const EntryId target{L"weasel.custom.yaml", key};
    if (!std::ranges::any_of(
            entries_, [&](const auto& e) { return Identity(e) == target; })) {
      newApps_.push_back({scope,
                          L"默认英文输入",
                          target.first,
                          key,
                          {},
                          std::string("false")});
      draft_.overrides[target.first][key] = "true";
      LoadIndex();
    }
    SelectScope(scope);
    Button_SetCheck(GetDlgItem(hwnd_, OnlyCustom), BST_UNCHECKED);
    SetWindowTextW(query_, L"");
    Filter(target);
    SetFocus(scalar_);
    Update();
  }

  struct SourceEditor {
    fs::path path;
    std::string key;
    std::optional<std::string> original;
    std::string example;
    HFONT font{};
    bool readOnly = false;
    ~SourceEditor() {
      if (font)
        DeleteObject(font);
    }
  };

  static std::string NormalizeNewlines(std::string_view text,
                                       std::vector<size_t>* offsets = nullptr) {
    std::string result;
    for (size_t i = 0; i < text.size(); ++i) {
      if (offsets)
        offsets->push_back(i);
      if (text[i] == '\r') {
        result += '\n';
        if (i + 1 < text.size() && text[i + 1] == '\n')
          ++i;
      } else {
        result += text[i];
      }
    }
    if (offsets)
      offsets->push_back(text.size());
    return result;
  }

  static std::wstring EditNewlines(std::string_view text) {
    auto normalized = Wide(NormalizeNewlines(text));
    std::wstring result;
    for (auto c : normalized) {
      if (c == L'\n')
        result += L'\r';
      result += c;
    }
    return result;
  }

  // The Win32 edit control uses CRLF. Restore untouched source spans exactly,
  // including a BOM and mixed line endings, before writing back to disk.
  static std::string SourceText(std::string_view original, std::wstring text) {
    const auto bom = original.starts_with("\xef\xbb\xbf");
    if (bom)
      original.remove_prefix(3);
    std::vector<size_t> offsets;
    const auto before = NormalizeNewlines(original, &offsets);
    const auto after = NormalizeNewlines(Utf8(text));
    size_t prefix = 0, suffix = 0;
    while (prefix < std::min(before.size(), after.size()) &&
           before[prefix] == after[prefix])
      ++prefix;
    while (suffix < std::min(before.size(), after.size()) - prefix &&
           before[before.size() - 1 - suffix] ==
               after[after.size() - 1 - suffix])
      ++suffix;
    std::string result = bom ? "\xef\xbb\xbf" : "";
    result += original.substr(0, offsets[prefix]);
    const bool crlf = original.find("\r\n") != original.npos;
    for (auto c : std::string_view(after).substr(
             prefix, after.size() - prefix - suffix)) {
      if (c == '\n' && crlf)
        result += '\r';
      result += c;
    }
    result += original.substr(offsets[before.size() - suffix]);
    return result;
  }

  static std::string PatchExample(const Node& node) {
    if (node.type == YAML_SCALAR_EVENT) {
      auto encoded = Quote(node.value);
      for (size_t i = 0; i < encoded.size(); ++i) {
        std::string_view escaped;
        switch (encoded[i]) {
          case '\r':
            escaped = "\\r";
            break;
          case '\n':
            escaped = "\\n";
            break;
          case '\t':
            escaped = "\\t";
            break;
        }
        if (!escaped.empty())
          encoded.replace(i++, 1, escaped);
      }
      return encoded;
    }
    const bool mapping = node.type == YAML_MAPPING_START_EVENT;
    if (!mapping && node.type != YAML_SEQUENCE_START_EVENT)
      throw std::runtime_error(
          "示例包含 YAML 别名，请从方案源文件复制完整规则。");
    std::string result(1, mapping ? '{' : '[');
    for (size_t i = 0; i < node.children.size(); ++i) {
      if (i)
        result += ", ";
      result += PatchExample(node.children[i]);
      if (mapping) {
        result += ": ";
        result += PatchExample(node.children[++i]);
      }
    }
    return result + (mapping ? '}' : ']');
  }

  static std::wstring SourceFile(const SettingEntry& entry) {
    auto file = entry.file.wstring();
    file.resize(file.size() - std::wstring_view(L".custom.yaml").size());
    return file + (file == L"default" || file == L"weasel" ? L".yaml"
                                                           : L".schema.yaml");
  }

  std::string ExampleValue(const SettingEntry& entry) const {
    const auto name = SourceFile(entry);
    for (const auto& path :
         {workspace_.user / L"build" / name, workspace_.user / name,
          workspace_.shared / name}) {
      if (auto source = ReadCustomSource(path)) {
        Yaml doc(std::move(*source));
        if (const auto node = doc.Root().Path(entry.key))
          return PatchExample(*node);
      }
    }
    return entry.scalar
               ? Quote(entry.effective.value_or(entry.fallback.value_or("")))
               : "[]";
  }

  static std::string PatchLocation(const Node& patch, const std::string& key) {
    if (patch.Path(key))
      return key;
    const auto prefix = key + "/";
    for (size_t i = 0; i + 1 < patch.children.size(); i += 2)
      if (patch.children[i].type == YAML_SCALAR_EVENT &&
          patch.children[i].value.starts_with(prefix))
        return patch.children[i].value;
    return {};
  }
  static void LocateKey(HWND edit,
                        const Node& patch,
                        std::string_view key,
                        std::string_view source) {
    for (size_t i = 0; i + 1 < patch.children.size(); i += 2) {
      const auto& part = patch.children[i];
      if (part.value == key) {
        const auto start = EditNewlines(source.substr(0, part.first)).size();
        const auto end = EditNewlines(source.substr(0, part.last)).size();
        SendMessageW(edit, EM_SETSEL, start, end);
        SendMessageW(edit, EM_SCROLLCARET, 0, 0);
        return;
      }
    }
    for (size_t slash = key.find('/'); slash != key.npos;
         slash = key.find('/', slash + 1))
      if (const auto child = patch.Key(key.substr(0, slash));
          child && child->Path(key.substr(slash + 1))) {
        LocateKey(edit, *child, key.substr(slash + 1), source);
        return;
      }
  }

  static void SaveSource(const SourceEditor& editor, const std::string& text) {
    if (ReadCustomSource(editor.path) != editor.original)
      throw std::runtime_error(
          "文件已在别处修改。请先复制你的修改，再关闭并重新打开文件以合并。");
    Yaml checked(text);
    fs::create_directories(editor.path.parent_path());
    wchar_t temp[MAX_PATH];
    if (!GetTempFileNameW(editor.path.parent_path().c_str(), L"wsy", 0, temp))
      throw std::runtime_error("无法创建配置文件的临时副本。");
    try {
      std::ofstream stream(fs::path(temp), std::ios::binary | std::ios::trunc);
      stream.write(text.data(), static_cast<std::streamsize>(text.size()));
      stream.close();
      if (!stream)
        throw std::runtime_error("无法写入配置文件的临时副本。");
      if (ReadCustomSource(editor.path) != editor.original)
        throw std::runtime_error(
            "文件已在别处修改。请先复制你的修改，再关闭并重新打开文件以合并。");
      if (!MoveFileExW(temp, editor.path.c_str(),
                       MOVEFILE_WRITE_THROUGH |
                           (editor.original ? MOVEFILE_REPLACE_EXISTING : 0)))
        throw std::runtime_error("无法保存配置文件。");
    } catch (...) {
      DeleteFileW(temp);
      throw;
    }
  }

  static INT_PTR CALLBACK SourceDialog(HWND h, UINT m, WPARAM w, LPARAM l) {
    try {
      const auto edit = GetDlgItem(h, SourceTextBox);
      if (m == WM_INITDIALOG) {
        SetWindowLongPtrW(h, DWLP_USER, l);
        auto& editor = *reinterpret_cast<SourceEditor*>(l);
        SetWindowTextW(h,
                       (L"编辑 " + editor.path.filename().wstring()).c_str());
        SetDlgItemTextW(h, SourcePath, editor.path.c_str());
        SendMessageW(edit, EM_SETLIMITTEXT, 0, 0);
        LOGFONTW font{};
        const auto dialogFont =
            reinterpret_cast<HFONT>(SendMessageW(edit, WM_GETFONT, 0, 0));
        if (GetObjectW(dialogFont, sizeof(font), &font)) {
          wcscpy_s(font.lfFaceName, L"Consolas");
          font.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
          editor.font = CreateFontIndirectW(&font);
          if (editor.font)
            SendMessageW(edit, WM_SETFONT,
                         reinterpret_cast<WPARAM>(editor.font), FALSE);
        }
        std::string_view source =
            editor.original ? std::string_view(*editor.original) : "";
        if (source.starts_with("\xef\xbb\xbf"))
          source.remove_prefix(3);
        SetWindowTextW(edit, EditNewlines(source).c_str());
        SetFocus(edit);
        EnableWindow(GetDlgItem(h, InsertPatch), !editor.example.empty());
        try {
          const Yaml doc{std::string(source)};
          if (editor.readOnly) {
            SendMessageW(edit, EM_SETREADONLY, TRUE, 0);
            SetDlgItemTextW(h, SourceHint,
                            (L"部署产物（只读）：" + Wide(editor.key)).c_str());
            ShowWindow(GetDlgItem(h, IDOK), SW_HIDE);
            ShowWindow(GetDlgItem(h, InsertPatch), SW_HIDE);
            ShowWindow(GetDlgItem(h, SourceSaveHint), SW_HIDE);
            SetDlgItemTextW(h, IDCANCEL, L"关闭");
            LocateKey(edit, doc.Root(), editor.key, source);
            return FALSE;
          }
          const auto patch = doc.Root().Key("patch");
          const auto location =
              patch ? PatchLocation(*patch, editor.key) : std::string{};
          const bool exists = !location.empty();
          const auto hint =
              exists ? L"已定位：" + Wide(location)
              : editor.example.empty()
                  ? L"尚无覆盖。请参照方案源文件添加：" + Wide(editor.key)
                  : L"尚无覆盖。可插入补丁，再按需修改。";
          SetDlgItemTextW(h, SourceHint, hint.c_str());
          if (exists)
            LocateKey(edit, *patch, location, source);
        } catch (const std::exception&) {
          SetDlgItemTextW(h, SourceHint, L"文件无法解析。可在这里修正后保存。");
        }
        return FALSE;
      }
      if (m != WM_COMMAND)
        return FALSE;
      const auto& editor =
          *reinterpret_cast<SourceEditor*>(GetWindowLongPtrW(h, DWLP_USER));
      if (editor.readOnly) {
        if (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL) {
          EndDialog(h, IDCANCEL);
          return TRUE;
        }
        return FALSE;
      }
      if (LOWORD(w) == InsertPatch) {
        Yaml doc(SourceText(editor.original.value_or(""), TextOf(edit)));
        if (const auto patch = doc.Root().Key("patch");
            patch && !PatchLocation(*patch, editor.key).empty())
          throw std::runtime_error("编辑区已有这个键，未插入重复的补丁。");
        doc.SetPatch(editor.key, editor.example);
        auto text = doc.Text();
        if (text.starts_with("\xef\xbb\xbf"))
          text.erase(0, 3);
        SetWindowTextW(edit, EditNewlines(text).c_str());
        SetFocus(edit);
        LocateKey(edit, *doc.Root().Key("patch"), editor.key, text);
        SetDlgItemTextW(h, SourceHint,
                        (L"已插入：" + Wide(editor.key)).c_str());
        EnableWindow(GetDlgItem(h, InsertPatch), FALSE);
        return TRUE;
      }
      if (LOWORD(w) != IDOK && LOWORD(w) != IDCANCEL)
        return FALSE;
      const auto text = SourceText(editor.original.value_or(""), TextOf(edit));
      if (text != editor.original.value_or("")) {
        if (LOWORD(w) == IDOK) {
          SaveSource(editor, text);
        } else if (MessageBoxW(h, L"放弃未保存的文件修改？", L"编辑配置文件",
                               MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) !=
                   IDYES) {
          return TRUE;
        }
      }
      EndDialog(h, LOWORD(w));
      return TRUE;
    } catch (const std::exception& error) {
      MessageBoxW(h, ErrorText(error).c_str(), L"编辑配置文件",
                  MB_OK | MB_ICONWARNING);
      if (m == WM_INITDIALOG)
        EndDialog(h, IDCANCEL);
      return TRUE;
    }
  }

  void EditFile() {
    const auto entry = SelectedEntry();
    if (!entry)
      return;
    SourceEditor editor{workspace_.user / entry->file, entry->key};
    editor.original = ReadCustomSource(editor.path);
    try {
      const Yaml doc(editor.original.value_or(""));
      const auto patch = doc.Root().Key("patch");
      if (!patch || PatchLocation(*patch, editor.key).empty())
        editor.example = ExampleValue(*entry);
    } catch (const std::exception&) {
      // A malformed file or a source without a self-contained example can
      // still be repaired by hand.
    }
    const auto result =
        DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(220), hwnd_,
                        SourceDialog, reinterpret_cast<LPARAM>(&editor));
    if (result == -1)
      throw std::runtime_error("无法打开配置文件编辑窗口。");
    ExternalChanges();
  }

  void ViewCompiled() {
    if (const auto entry = SelectedEntry()) {
      SourceEditor editor{workspace_.user / L"build" / SourceFile(*entry),
                          entry->key};
      editor.original = ReadCustomSource(editor.path);
      if (!editor.original)
        throw std::runtime_error("没有这一作用域的部署产物。");
      editor.readOnly = true;
      if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(220),
                          hwnd_, SourceDialog,
                          reinterpret_cast<LPARAM>(&editor)) == -1)
        throw std::runtime_error("无法打开生效配置。");
    }
  }
  void Create() {
    brand_ = Label(L"小狼毫", -1, 16, 24, 120, 32);
    CreateSearch();
    tabs_ = Control(L"LISTBOX", L"",
                    WS_TABSTOP | LBS_NOTIFY | LBS_HASSTRINGS |
                        LBS_OWNERDRAWFIXED | LBS_NOINTEGRALHEIGHT,
                    Tabs, -1, 10, 117, 130, 170);
    for (int i = 0; i < 4; ++i)
      SendMessageW(tabs_, LB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(kPageTitles[i]));
    pageTitle_ = Label(L"", -1, 28, kPageTitleY, 130, 32);
    diagnostics_ = Button(L"配置与诊断", Diagnostics, -1, 12, -57, 126);
    auto rimePage = [&](RimePage kind, int page, int y, int height) {
      auto handle = CreateRimePage(hwnd_, kind, draft_.rime, profile_.catalog,
                                   [this] { Update(); });
      if (!handle)
        throw std::runtime_error("无法创建 Rime 设置页面。");
      elements_.push_back({handle, page, 28, y, 654, height, true, true});
      return handle;
    };
    Button(L"方案列表", ToSchemas, -4, 28, kPageSegmentsY, 96, BS_OWNERDRAW);
    Button(L"万象键位与学习", ToWanxiang, -4, 124, kPageSegmentsY, 144, BS_OWNERDRAW);
    schemas_ = rimePage(RimePage::Schemas, 0, 162, 281);
    shortcuts_ = rimePage(RimePage::Shortcuts, 3, 114, 333);
    inputHelp_ =
        Label(!profile_.hasWanxiang ? L"未安装万象方案。"
              : first_ ? L"先选你平时使用的双拼键位，应用后即可启用万象。"
                       : L"键位和上下文学习只作用于万象。",
              4, 28, 162, 630);
    Label(L"输入键位", 4, 28, 207, 132);
    layout_ = Combo(Layout, 4, 172, 202, 255);
    SendMessageW(layout_, CB_SETCUEBANNER, 0,
                 reinterpret_cast<LPARAM>(L"选择你使用的双拼"));
    // This entry point starts in double-pinyin setup. Existing full-pinyin
    // profiles can still be opened and edited like any other daily profile.
    const auto layouts =
        std::size(kLayouts) - (first_ && draft_.layout < 0 ? 1 : 0);
    for (size_t i = 0; i < layouts; ++i)
      Option(layout_, kLayouts[i]);
    Label(L"上下文学习", 4, 28, 265, 132);
    context_ =
        Button(L"启用上下文调频", Context, 4, 172, 259, 300, BS_AUTOCHECKBOX);
    Label(L"学习本机相邻词的选择，在输入时调整排序。", 4, 172, 300, 470, 23,
          true);
    Label(L"关闭后暂停学习，已学习的记录仍会保留。", 4, 172, 327, 470, 23,
          true);

    Button(L"皮肤", SkinTab, -2, 28, kPageSegmentsY, 92, BS_OWNERDRAW);
    Button(L"显示偏好", PrefTab, -2, 120, kPageSegmentsY, 110, BS_OWNERDRAW);
    Label(L"浅色模式", 1, 28, 187, 90);
    theme_ = Combo(ThemeChoice, 1, 148, 181, 145);
    Button(L"编辑…", EditLight, 1, 300, 180, 76);
    Label(L"深色模式", 1, 28, 235, 90);
    darkTheme_ = Combo(DarkTheme, 1, 148, 229, 145);
    Button(L"编辑…", EditDark, 1, 300, 228, 76);
    Label(L"基础字号（磅）", 1, 28, 302, 114);
    fontSize_ = Edit(FontSize, 1, 148, 296, 100, 4, ES_NUMBER);
    Label(L"基础候选间距", 1, 28, 345, 114);
    spacing_ = Edit(Spacing, 1, 148, 339, 100, 4, ES_NUMBER);
    appearanceHint_ = Label(L"皮肤若指定了字号或间距，优先使用皮肤值。", 1, 28, 387, 348, 52);
    Label(L"候选排列", 5, 28, 164, 120);
    orientation_ = Combo(Orientation, 5, 154, 158, 196);
    for (auto text : {L"横排", L"竖排", L"竖排文字", L"横排 · 全屏",
                      L"竖排 · 全屏", L"竖排文字 · 全屏"})
      Option(orientation_, text);
    Label(L"每页候选数", 5, 28, 193, 122);
    pageCount_ = Combo(PageCount, 5, 154, 187, 196);
    Option(pageCount_, L"继承 Rime 默认");
    for (int i = 1; i <= 10; ++i)
      Option(pageCount_, std::to_wstring(i).c_str());
    Button(L"查看方案生效值…", CheckCounts, 5, 153, 226, 198);
    inline_ =
        Button(L"在应用内显示编码", Inline, 5, 28, 284, 280, BS_AUTOCHECKBOX);
    scroll_ =
        Button(L"滚轮切换候选页", Scroll, 5, 28, 325, 280, BS_AUTOCHECKBOX);
    reverse_ = Button(L"向上展开时反转候选顺序", Reverse, 5, 28, 366, 310,
                      BS_AUTOCHECKBOX);
    Label(L"候选窗预览", -2, 401, 80, 165, 24);
    previewMode_ = Combo(PreviewMode, -2, 575, 74, 108);
    Option(previewMode_, L"浅色");
    Option(previewMode_, L"深色");
    Select(previewMode_, 0);
    preview_.Open(hwnd_, {0, 0, 1, 1});
    const int trialPage = profile_.hasWanxiang ? -2 : -3;
    Label(L"万象试打", trialPage, 401, 285, 140);
    trialInput_ =
        Control(L"EDIT", L"", WS_TABSTOP | ES_READONLY, TrialInput, trialPage,
                401, 315, 281, 28, true, false, WS_EX_CLIENTEDGE);
    trialHint_ = Label(L"", trialPage, 401, 354, 281, 38, true);
    trialOutput_ = Control(L"EDIT", L"",
                           WS_TABSTOP | ES_READONLY | ES_MULTILINE | WS_VSCROLL,
                           TrialOutput, trialPage, 401, 399, 281, 44, true,
                           false, WS_EX_CLIENTEDGE);
    SendMessageW(trialInput_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"在这里输入双拼码"));
    ImmAssociateContextEx(trialInput_, nullptr, 0);
    SetWindowSubclass(trialInput_, TrialInputProc, 1,
                      reinterpret_cast<DWORD_PTR>(this));
    SetWindowPos(trialOutput_, trialInput_, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    wordsUnavailable_ = Label(
        L"此处管理万象的个人词表。当前工作区未安装万象方案。", 2, 28, 118, 640);
    search_ = Edit(WordSearch, 2, 166, 72, 275, 256);
    SendMessageW(search_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"查找词条、编码或读音"));
    count_ =
        Control(L"STATIC", L"", SS_LEFT, WordCount, 2, 459, 80, 223, 24, true);
    Label(L"词类", 2, 28, 127, 120);
    kind_ = Combo(WordKind, 2, 28, 151, 120);
    Option(kind_, L"固定短语");
    Option(kind_, L"按读音输入");
    Select(kind_, 0);
    Label(L"词条", 2, 160, 127, 180);
    word_ = Edit(WordText, 2, 160, 151, 180, 256);
    Label(L"输入码 / 读音", 2, 352, 127, 160);
    code_ = Edit(WordCode, 2, 352, 151, 160, 160);
    Label(L"权重", 2, 524, 127, 72);
    weight_ = Edit(WordWeight, 2, 524, 151, 72, 16);
    for (auto field : {word_, code_, weight_})
      SetWindowSubclass(field, WordFieldProc, 1,
                        reinterpret_cast<DWORD_PTR>(this));
    SetWindowTextW(weight_, std::to_wstring(Word{}.weight).c_str());
    add_ = Button(L"添加", Add, 2, 606, 150, 76);
    wordHelp_ = Label(L"", 2, 28, 190, 654, 24, true);
    list_ =
        Control(WC_LISTVIEWW, L"",
                WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                    LVS_NOSORTHEADER,
                WordsList, 2, 28, 223, 654, 180, true, true, WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(
        list_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    const wchar_t* columns[] = {L"词类", L"词条", L"输入码 / 读音", L"权重"};
    for (int i = 0; i < std::size(columns); ++i) {
      LVCOLUMNW column{LVCF_TEXT};
      column.pszText = const_cast<wchar_t*>(columns[i]);
      ListView_InsertColumn(list_, i, &column);
    }
    edit_ = Button(L"编辑所选", EditWord, 2, 28, -145, 94);
    remove_ = Button(L"移除所选", Remove, 2, 132, -145, 94);
    import_ = Button(L"导入词表…", ImportFile, 2, 236, -145, 108);
    cancelEdit_ = Button(L"取消编辑", CancelWordEdit, 2, 28, -145, 94);
    Label(L"导入支持 UTF-8 TSV 或 Rime 词库", 2, 359, -140, 323, 24, true);
    WordHelp();

    status_ = Control(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, StatusText, -1, 28,
                      -70, kMinWidth - kRailWidth - 410, 52, true);
    Button(L"更改明细", Changes, -1, -358, -56, 97);
    cancel_ = Button(L"关闭", IDCANCEL, -1, -247, -56, 80);
    apply_ = Button(L"应用", IDOK, -1, -153, -56, 125, BS_OWNERDRAW);
    busy_ = true;
    SyncControls();
    busy_ = false;
    Fonts();
    Size();
    Page(first_ ? 4 : 0);
    SetTimer(hwnd_, kWatchCustomFiles, 1000, nullptr);
    Update();
  }

  void SyncControls() {
    Select(layout_, draft_.layout);
    Button_SetCheck(context_, draft_.context ? BST_CHECKED : BST_UNCHECKED);
    skinIds_.clear();
    for (const auto& skin : draft_.appearance.library.skins)
      skinIds_.push_back(skin.id);
    for (const auto& id : {draft_.appearance.light, draft_.appearance.dark})
      if (std::ranges::find(skinIds_, id) == skinIds_.end())
        skinIds_.push_back(id);
    for (auto combo : {theme_, darkTheme_}) {
      SendMessageW(combo, CB_RESETCONTENT, 0, 0);
      for (const auto& id : skinIds_) {
        auto it =
            std::ranges::find(draft_.appearance.library.skins, id, &Skin::id);
        Option(combo, id.empty()
                          ? L"跟随浅色"
                          : Wide(it == draft_.appearance.library.skins.end()
                                     ? id
                                     : it->name)
                                .c_str());
      }
      const auto& id =
          combo == theme_ ? draft_.appearance.light : draft_.appearance.dark;
      Select(combo, static_cast<int>(std::ranges::find(skinIds_, id) -
                                     skinIds_.begin()));
    }
    SetWindowTextW(fontSize_,
                   std::to_wstring(draft_.appearance.points).c_str());
    SetWindowTextW(spacing_,
                   std::to_wstring(draft_.appearance.spacing).c_str());
    auto it = std::ranges::find(arrangements_, draft_.appearance.arrangement);
    Select(orientation_, it == arrangements_.end()
                             ? -1
                             : static_cast<int>(it - arrangements_.begin()));
    Select(pageCount_, draft_.rime.pageSize.value_or(0));
    Button_SetCheck(inline_, draft_.appearance.inlinePreedit);
    Button_SetCheck(scroll_, draft_.appearance.pagingOnScroll);
    Button_SetCheck(reverse_, draft_.appearance.autoReverse);
    SyncRimePage(schemas_);
    SyncRimePage(shortcuts_);
    RefreshWords();
  }

  void WordHelp() {
    SetWindowTextW(
        wordHelp_,
        Selection(kind_) == 1
            ? L"输入无声调全拼，音节用空格隔开，例如「李小明」→ li xiao ming。"
            : L"输入平时直接敲的固定码，例如「邮箱」→ yx。");
  }

  std::optional<size_t> SelectedWord() const {
    LVITEMW item{LVIF_PARAM, ListView_GetNextItem(list_, -1, LVNI_SELECTED)};
    if (item.iItem < 0 || !ListView_GetItem(list_, &item))
      return {};
    return static_cast<size_t>(item.lParam);
  }

  void WordActions() {
    const bool editing = editing_.has_value();
    const bool selected = SelectedWord().has_value();
    EnableWindow(layout_, profile_.hasWanxiang && !busy_);
    EnableWindow(context_, profile_.hasWanxiang && !busy_);
    EnableWindow(add_, profile_.hasWanxiang && !busy_);
    EnableWindow(edit_, !busy_ && !editing && selected);
    EnableWindow(remove_, !busy_ && !editing && selected);
    EnableWindow(import_, profile_.hasWanxiang && !busy_ && !editing);
    EnableWindow(kind_, !busy_ && !editing);
    EnableWindow(list_, !busy_ && !editing);
    EnableWindow(search_, !busy_ && !editing);
    ShowWindow(edit_, page_ == 2 && profile_.hasWanxiang && !editing ? SW_SHOWNA
                                                                     : SW_HIDE);
    ShowWindow(cancelEdit_, page_ == 2 && profile_.hasWanxiang && editing
                                ? SW_SHOWNA
                                : SW_HIDE);
    SetWindowTextW(add_, editing ? L"存入草稿" : L"添加");
  }

  void RefreshWords(std::optional<size_t> selected = {}) {
    const auto query = TextOf(search_);
    const auto matches = [&query](const std::wstring& text) {
      return query.empty() ||
             FindNLSStringEx(
                 LOCALE_NAME_USER_DEFAULT,
                 FIND_FROMSTART | NORM_IGNORECASE | NORM_IGNORENONSPACE,
                 text.c_str(), -1, query.c_str(), -1, nullptr, nullptr, nullptr,
                 0) >= 0;
    };
    refreshingWords_ = true;
    SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list_);
    int visible = 0;
    for (size_t index = 0; index < draft_.words.size(); ++index) {
      const auto& word = draft_.words[index];
      auto text = Wide(word.text);
      auto code = Wide(word.code);
      if (!matches(text) && !matches(code))
        continue;
      LVITEMW item{LVIF_TEXT | LVIF_PARAM, visible};
      item.pszText =
          const_cast<wchar_t*>(word.fixed ? L"固定短语" : L"按读音输入");
      item.lParam = static_cast<LPARAM>(index);
      if (ListView_InsertItem(list_, &item) < 0)
        break;
      auto weight = std::to_wstring(word.weight);
      ListView_SetItemText(list_, visible, 1, text.data());
      ListView_SetItemText(list_, visible, 2, code.data());
      ListView_SetItemText(list_, visible, 3, weight.data());
      if (selected == index) {
        ListView_SetItemState(list_, visible, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list_, visible, FALSE);
      }
      ++visible;
    }
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
    refreshingWords_ = false;
    // WM_SETREDRAW(TRUE) adds WS_VISIBLE even on a hidden tab.
    if (page_ != 2)
      ShowWindow(list_, SW_HIDE);
    else
      InvalidateRect(list_, nullptr, TRUE);
    const auto count = std::to_wstring(visible) + L" / " +
                       std::to_wstring(draft_.words.size()) + L" 条";
    SetWindowTextW(count_, count.c_str());
    WordActions();
  }

  void BeginWordEdit() {
    if (editing_)
      return;
    const auto selected = SelectedWord();
    if (!selected)
      return;
    editing_ = selected;
    addKind_ = Selection(kind_);
    addFields_ = {TextOf(word_), TextOf(code_), TextOf(weight_)};
    const auto& entry = draft_.words[*selected];
    Select(kind_, entry.fixed ? 0 : 1);
    SetWindowTextW(word_, Wide(entry.text).c_str());
    SetWindowTextW(code_, Wide(entry.code).c_str());
    SetWindowTextW(weight_, std::to_wstring(entry.weight).c_str());
    WordActions();
    WordHelp();
    Update();
    SetFocus(word_);
    SendMessageW(word_, EM_SETSEL, 0, -1);
  }

  void EndWordEdit() {
    const auto selected = editing_;
    editing_.reset();
    Select(kind_, addKind_);
    SetWindowTextW(word_, addFields_[0].c_str());
    SetWindowTextW(code_, addFields_[1].c_str());
    SetWindowTextW(weight_, addFields_[2].c_str());
    RefreshWords(selected);
    WordHelp();
    Update();
    SetFocus(list_);
  }

  Pronunciations& Readings() {
    if (!pronunciations_)
      pronunciations_.emplace(workspace_.shared);
    return *pronunciations_;
  }

  void AddWord() {
    Word word{Selection(kind_) == 0, Utf8(TextOf(word_)), Utf8(TextOf(code_))};
    const auto weight = Utf8(TextOf(weight_));
    const auto parsed = std::from_chars(
        weight.data(), weight.data() + weight.size(), word.weight);
    if (parsed.ec != std::errc{} || parsed.ptr != weight.data() + weight.size())
      throw std::runtime_error("权重必须为 1–9999999 的整数。");
    if (editing_) {
      auto& original = draft_.words[*editing_];
      if (word.text == original.text && word.code == original.code)
        Validate(
            word);  // A weight-only edit preserves the stored pronunciation.
      else
        Readings().Resolve(word);
      for (const auto& other : draft_.words) {
        if (&other != &original && word.fixed == other.fixed &&
            word.text == other.text && word.code == other.code)
          throw std::runtime_error(
              "已有相同词类、词条和编码的记录，未替换原词条。");
      }
      const bool changed = original != word;
      original = std::move(word);
      EndWordEdit();
      if (changed)
        Status(L"已存入草稿，点击「应用」后生效。");
    } else {
      Readings().Resolve(word);
      MergeWord(draft_.words, std::move(word));
      RefreshWords();
      SetWindowTextW(word_, L"");
      SetWindowTextW(code_, L"");
      SetWindowTextW(weight_, std::to_wstring(Word{}.weight).c_str());
      SetFocus(word_);
      Update();
    }
  }

  static LRESULT CALLBACK WordFieldProc(HWND hwnd,
                                        UINT message,
                                        WPARAM wp,
                                        LPARAM lp,
                                        UINT_PTR,
                                        DWORD_PTR data) {
    const auto& self = *reinterpret_cast<Window*>(data);
    if (self.editing_ && (wp == VK_ESCAPE || wp == VK_RETURN)) {
      if (message == WM_GETDLGCODE && lp)
        return DefSubclassProc(hwnd, message, wp, lp) | DLGC_WANTMESSAGE;
      if (message == WM_KEYDOWN) {
        SendMessageW(self.hwnd_, WM_COMMAND,
                     wp == VK_ESCAPE ? CancelWordEdit : Add, 0);
        return 0;
      }
    }
    return DefSubclassProc(hwnd, message, wp, lp);
  }

  void ImportWords() {
    if (editing_)
      return;
    wchar_t path[MAX_PATH]{};
    OPENFILENAMEW chooser{sizeof(chooser)};
    chooser.hwndOwner = hwnd_;
    chooser.lpstrFilter = L"词表（*.tsv; *.dict.yaml）\0*.tsv;*.dict.yaml\0";
    chooser.lpstrFile = path;
    chooser.nMaxFile = MAX_PATH;
    chooser.lpstrTitle =
        Selection(kind_) == 0 ? L"导入固定短语" : L"导入按读音输入的词条";
    chooser.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&chooser)) {
      if (const auto error = CommDlgExtendedError())
        throw std::runtime_error("无法打开词表文件选择器（" +
                                 std::to_string(error) + "）。");
      return;
    }
    auto incoming = Import(path, Selection(kind_) == 0, Readings());
    for (auto& word : incoming)
      MergeWord(draft_.words, std::move(word));
    RefreshWords();
    Update();
    Status(L"已合并 " + std::to_wstring(incoming.size()) +
           L" 条到草稿。应用后生效。");
  }

  static LRESULT CALLBACK TrialInputProc(HWND hwnd,
                                         UINT message,
                                         WPARAM wp,
                                         LPARAM lp,
                                         UINT_PTR,
                                         DWORD_PTR data) {
    auto& self = *reinterpret_cast<Window*>(data);
    try {
      if (message == WM_GETDLGCODE && lp &&
          reinterpret_cast<const MSG*>(lp)->wParam != VK_TAB)
        return DLGC_WANTMESSAGE;
      if (message == WM_SETFOCUS && !self.busy_ && self.AppearancePage()) {
        self.trial_.Open(self.workspace_, self.hwnd_, hwnd, self.trialOutput_);
        self.trial_.Restyle(self.draft_.appearance,
                            self.profile_.draft.appearance);
      }
      if (message == WM_KEYDOWN) {
        int key = 0;
        switch (wp) {
          case VK_ESCAPE:
            self.trial_.Cancel();
            return 0;
          case VK_BACK:
            key = 0xff08;
            break;
          case VK_RETURN:
            key = 0xff0d;
            break;
          case VK_PRIOR:
            key = 0xff55;
            break;
          case VK_NEXT:
            key = 0xff56;
            break;
          case VK_LEFT:
            key = 0xff51;
            break;
          case VK_UP:
            key = 0xff52;
            break;
          case VK_RIGHT:
            key = 0xff53;
            break;
          case VK_DOWN:
            key = 0xff54;
            break;
          case VK_HOME:
            key = 0xff50;
            break;
          case VK_END:
            key = 0xff57;
            break;
          case VK_DELETE:
            key = 0xffff;
            break;
        }
        if (key) {
          const int modifiers = (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) |
                                (GetKeyState(VK_CONTROL) < 0 ? 4 : 0);
          self.trial_.Key(key, modifiers);
          return 0;
        }
      }
      if (message == WM_CHAR) {
        if (wp >= 0x20 && wp < 0x7f)
          self.trial_.Key(static_cast<int>(wp));
        return 0;
      }
    } catch (const std::exception& e) {
      self.trial_.Close();
      self.Status(ErrorText(e), true);
      return 0;
    }
    return DefSubclassProc(hwnd, message, wp, lp);
  }

  void TrialAvailability() {
    const bool available = trial_.Available(workspace_);
    SetWindowTextW(trialHint_, available
                                   ? L"按标签选词，- / = 翻页\nEsc 取消当前输入"
                                   : L"请先选择双拼键位，\n应用后再试打。");
    EnableWindow(trialInput_, available && !busy_);
    const bool visible = AppearancePage() && profile_.hasWanxiang && available;
    ShowWindow(trialInput_, visible ? SW_SHOWNA : SW_HIDE);
    ShowWindow(trialOutput_, visible ? SW_SHOWNA : SW_HIDE);
    Size();
  }

  bool AppearancePage() const { return page_ == 1 || page_ == 5; }
  int MainPage() const { return page_ == 4 ? 0 : page_ == 5 ? 1 : page_; }
  void Restyle() {
    if (!AppearancePage())
      return;
    const auto& a = draft_.appearance;
    const auto& id =
        Selection(previewMode_) == 1 && !a.dark.empty() ? a.dark : a.light;
    preview_.Restyle(workspace_, AppearancePatch(a, profile_.draft.appearance),
                     id);
    trial_.Restyle(a, profile_.draft.appearance);
  }
  void Page(int page) {
    if (AppearancePage() && page != 1 && page != 5)
      trial_.Close();
    if (page == 6 && page_ != 6)
      previousPage_ = page_;
    page_ = page;
    SetWindowTextW(pageTitle_, kPageTitles[page == 6 ? 4 : MainPage()]);
    if (page == 6 && entries_.empty())
      LoadIndex();
    SendMessageW(tabs_, LB_SETCURSEL, page == 6 ? -1 : MainPage(), 0);
    for (auto id : {SkinTab, PrefTab, ToSchemas, ToWanxiang})
      InvalidateRect(GetDlgItem(hwnd_, id), nullptr, TRUE);
    for (const auto& element : elements_)
      ShowWindow(element.hwnd,
                 element.page == -1 || element.page == page_ ||
                         (element.page == -4 && MainPage() == 0) ||
                         (element.page == -2 && AppearancePage())
                     ? SW_SHOWNA
                     : SW_HIDE);
    if (page_ == 2) {
      for (const auto& e : elements_)
        if (e.page == 2)
          ShowWindow(e.hwnd,
                     (e.hwnd == wordsUnavailable_) != profile_.hasWanxiang
                         ? SW_SHOWNA
                         : SW_HIDE);
    }
    if (page_ == 6)
      Detail();
    preview_.Show(AppearancePage());
    if (AppearancePage()) {
      TrialAvailability();
      Restyle();
    }
    EnableWindow(GetDlgItem(hwnd_, ToWanxiang), profile_.hasWanxiang && !busy_);
    WordActions();
    InvalidateRect(tabs_, nullptr, TRUE);
    InvalidateRect(hwnd_, nullptr, TRUE);
  }

  int Px(int size) const { return MulDiv(size, dpi_, 96); }

  void Fonts() {
    const auto old = font_;
    const auto oldHeading = headingFont_;
    const auto oldHint = hintFont_;
    hintFont_ = CreateFontW(-Px(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                            L"Microsoft YaHei UI");
    font_ = CreateFontW(-Px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                        L"Microsoft YaHei UI");
    headingFont_ = CreateFontW(-Px(19), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
                               FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY,
                               0, L"Microsoft YaHei UI");
    for (const auto& element : elements_) {
      const auto font =
          element.hwnd == brand_ || element.hwnd == pageTitle_
              ? headingFont_
          : (element.hwnd == trialHint_ || element.hwnd == status_ ||
             element.hwnd == count_ || element.hwnd == inputHelp_ ||
             element.hwnd == wordHelp_ || element.hwnd == appearanceHint_ ||
             element.hwnd == diagnostics_)
              ? hintFont_
              : font_;
      SendMessageW(element.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font),
                   TRUE);
      wchar_t klass[32]{};
      GetClassNameW(element.hwnd, klass, 32);
      if (!wcscmp(klass, WC_COMBOBOXW))
        SendMessageW(element.hwnd, CB_SETITEMHEIGHT, -1, Px(26));
      if (!wcscmp(klass, L"Edit"))
        SendMessageW(element.hwnd, EM_SETMARGINS,
                     EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     element.hwnd == query_ ? 0 : MAKELPARAM(Px(6), Px(6)));
    }
    SendMessageW(tabs_, LB_SETITEMHEIGHT, 0, Px(40));
    SendMessageW(results_, LB_SETITEMHEIGHT, 0, Px(26));

    for (auto handle : {old, oldHeading, oldHint})
      if (handle)
        DeleteObject(handle);
  }

  void Size() {
    if (!tabs_)
      return;
    RECT client;
    GetClientRect(hwnd_, &client);
    const auto extraX = std::max(0L, client.right - Px(kMinWidth));
    const int extraY = client.bottom - Px(kLayoutHeight);
    auto positions = BeginDeferWindowPos(static_cast<int>(elements_.size()));
    for (const auto& e : elements_) {
      if (e.hwnd == query_) {
        const auto edit = SearchEditBounds();
        positions = DeferWindowPos(positions, e.hwnd, nullptr, edit.left,
                                   edit.top, edit.right - edit.left,
                                   edit.bottom - edit.top,
                                   SWP_NOZORDER | SWP_NOACTIVATE);
        continue;
      }
      const bool rail =
          e.hwnd == tabs_ || e.hwnd == brand_ || e.hwnd == diagnostics_;
      const int x =
          e.x < 0 ? client.right + Px(e.x) : Px(e.x + (rail ? 0 : kRailWidth));
      const int y =
          e.y < 0 ? client.bottom + Px(e.y)
          : rail  ? Px(e.y)
                  : Px((e.hwnd == trialHint_ &&
                                !(GetWindowLongPtrW(trialInput_, GWL_STYLE) &
                                  WS_VISIBLE)
                            ? 315
                            : e.y) -
                       52);
      positions = DeferWindowPos(
          positions, e.hwnd, nullptr, x, y,
          Px(e.width) + (e.growX ? extraX : 0),
          e.growY ? std::max(Px(42), Px(e.height + 52) + extraY) : Px(e.height),
          SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (positions)
      EndDeferWindowPos(positions);
    preview_.Move({Px(kRailWidth + 401), Px(68), client.right - Px(28),
                   profile_.hasWanxiang ? Px(218) : client.bottom - Px(110)});
    trial_.Reposition();
    if (list_) {
      ListView_SetColumnWidth(list_, 0, Px(124));
      ListView_SetColumnWidth(list_, 1, Px(234) + extraX / 2);
      ListView_SetColumnWidth(list_, 2, Px(188) + extraX / 2);
      ListView_SetColumnWidth(list_, 3, Px(75));
    }
  }

  void Status(const std::wstring& message, bool error = false) {
    error_ = error;
    SetWindowTextW(status_, message.c_str());
    InvalidateRect(status_, nullptr, TRUE);
  }

  bool Dirty() const { return draft_ != profile_.draft || invalidAppearance_; }
  bool WanxiangChanged() const {
    return draft_.layout != profile_.draft.layout ||
           draft_.context != profile_.draft.context ||
           draft_.words != profile_.draft.words;
  }
  bool NeedsSetup() const {
    return first_ && draft_.layout >= 0 && (!Dirty() || WanxiangChanged()) &&
           (!profile_.enabled || migrationPending_);
  }

  std::vector<std::wstring> ChangesPending() const {
    std::vector<std::wstring> changes;
    const auto& old = profile_.draft;
    const auto& now = draft_.appearance;
    const auto& was = old.appearance;
    auto skinName = [&](const std::string& id) {
      const auto it = std::ranges::find(now.library.skins, id, &Skin::id);
      return id.empty()
                 ? std::wstring(L"跟随浅色")
                 : Wide(it != now.library.skins.end() && !it->name.empty()
                            ? it->name
                            : id);
    };
    for (const auto& skin : now.library.skins) {
      const auto it = std::ranges::find(was.library.skins, skin.id, &Skin::id);
      if (it == was.library.skins.end() || skin != *it)
        changes.push_back(L"个人皮肤：" + skinName(skin.id));
    }
    if (now.light != was.light)
      changes.push_back(L"浅色皮肤：" + skinName(now.light));
    if (now.dark != was.dark)
      changes.push_back(L"深色皮肤：" + skinName(now.dark));
    if (now.points != was.points)
      changes.push_back(L"基础字号：" + std::to_wstring(now.points) + L" 磅");
    if (now.spacing != was.spacing)
      changes.push_back(L"基础候选间距：" + std::to_wstring(now.spacing));
    if (now.arrangement != was.arrangement)
      changes.push_back(L"候选排列：" + TextOf(orientation_));
    if (now.inlinePreedit != was.inlinePreedit)
      changes.push_back(L"应用内编码显示");
    if (now.pagingOnScroll != was.pagingOnScroll)
      changes.push_back(L"滚轮翻页");
    if (now.autoReverse != was.autoReverse)
      changes.push_back(L"向上展开时的候选顺序");
    if (draft_.rime.enabledSchemas != old.rime.enabledSchemas)
      changes.push_back(L"启用方案与顺序");
    if (draft_.rime.pageSize != old.rime.pageSize)
      changes.push_back(L"每页候选数：" +
                        (draft_.rime.pageSize
                             ? std::to_wstring(*draft_.rime.pageSize)
                             : L"继承 Rime 默认"));
    if (draft_.rime.menuHotkeys != old.rime.menuHotkeys)
      changes.push_back(L"方案菜单快捷键");
    if (draft_.rime.switchKeys != old.rime.switchKeys)
      changes.push_back(L"中英文切换键");
    if (draft_.layout != old.layout || NeedsSetup())
      changes.push_back(L"万象输入键位");
    if (draft_.context != old.context)
      changes.push_back(L"万象上下文学习");
    if (draft_.words != old.words)
      changes.push_back(L"万象个人词表");
    for (auto& [file, edits] : draft_.overrides)
      for (auto& [key, value] : edits)
        changes.push_back(file.wstring() + L" · " + Wide(key) + L"：" +
                          (value ? Wide(*value) : L"撤销覆盖"));
    for (const auto& [file, source] : external_)
      changes.push_back(L"已在文件中保存，待部署：" + file.wstring());
    return changes;
  }
  std::wstring ChangeSummary() const {
    std::wstring text;
    for (const auto& name : ChangesPending()) {
      if (!text.empty())
        text += L"\r\n";
      text += name;
    }
    return text.empty() ? L"没有待应用的更改。" : text;
  }
  void DiagnosticsDialog() {
    std::wstring details = L"共享目录：" + workspace_.shared.wstring() +
                           L"\n用户目录：" + workspace_.user.wstring();
    std::ifstream stream(workspace_.shared / "resource-version.txt");
    std::string ver;
    if (std::getline(stream, ver))
      details += L"\n资源版本：" + Wide(ver);
    if (profile_.hasWanxiang)
      details +=
          fs::is_regular_file(workspace_.shared / "wanxiang-lts-zh-hans.gram")
              ? L"\n万象语言模型：已安装"
              : L"\n万象语言模型：缺少模型文件";
    details += L"\n部署器：" + workspace_.deployer.wstring();
    const auto logs = workspace_.isolated
                          ? workspace_.user / L"logs"
                          : fs::temp_directory_path() / L"rime.weasel";
    const TASKDIALOG_BUTTON buttons[] = {{101, L"打开用户目录"},
                                         {102, L"打开日志目录"}};
    TASKDIALOGCONFIG dlg{sizeof(dlg)};
    dlg.hwndParent = hwnd_;
    dlg.pszWindowTitle = L"配置与诊断";
    dlg.pszContent = details.c_str();
    dlg.cButtons = 2;
    dlg.pButtons = buttons;
    dlg.dwCommonButtons = TDCBF_CLOSE_BUTTON;
    int selected = 0;
    TaskDialogIndirect(&dlg, &selected, nullptr, nullptr);
    if (selected == 101 || selected == 102) {
      auto path = selected == 101 ? workspace_.user : logs;
      if (!fs::is_directory(path))
        Status(L"该目录尚未创建。", true);
      else if (reinterpret_cast<INT_PTR>(
                   ShellExecuteW(hwnd_, L"open", path.c_str(), nullptr, nullptr,
                                 SW_SHOWNORMAL)) <= 32)
        Status(L"无法打开所选目录。", true);
    }
  }
  void Update() {
    EnableWindow(
        apply_, !busy_ && !editing_ && !invalidAppearance_ &&
                    (!WanxiangChanged() || draft_.layout >= 0) &&
                    (Dirty() || !external_.empty() || NeedsSetup() || failed_));
    SetWindowTextW(cancel_, Dirty() || editing_ || busy_ ? L"取消" : L"关闭");
    const auto pending = (Dirty() || NeedsSetup() || !external_.empty())
                             ? ChangesPending().size()
                             : 0;
    const auto action = failed_ ? L"重试"
                        : pending
                            ? L"应用 " + std::to_wstring(pending) + L" 项更改"
                            : L"应用";
    SetWindowTextW(apply_, action.c_str());
    EnableWindow(GetDlgItem(hwnd_, Changes),
                 !busy_ && (Dirty() || !external_.empty() || NeedsSetup()));
    if (busy_)
      Status(L"正在应用设置…");
    else if (editing_)
      Status(L"正在编辑词条。存入草稿或取消编辑后可应用。");
    else if (invalidAppearance_)
      Status(L"字号请输入 8–48；间距请输入 0–60。", true);
    else if ((WanxiangChanged() || (first_ && !Dirty())) && draft_.layout < 0)
      Status(L"请选择输入键位。");
    else if (!external_.empty())
      Status(Dirty() ? L"草稿和已保存的文件待应用。"
                     : L"配置文件已保存，点击应用后部署。");
    else if (Dirty() || NeedsSetup())
      Status(L"有 " + std::to_wstring(pending) + L" 项未应用。");
    else
      Status(L"没有待应用的更改");
  }

  void ReadAppearance() {
    const int selected = Selection(theme_);
    if (selected >= 0)
      draft_.appearance.light = skinIds_[selected];
    if (Selection(darkTheme_) >= 0)
      draft_.appearance.dark = skinIds_[Selection(darkTheme_)];
    if (Selection(orientation_) >= 0)
      draft_.appearance.arrangement = arrangements_[Selection(orientation_)];
    auto read = [](HWND input, int min, int max,
                   int original) -> std::optional<int> {
      auto text = TextOf(input);
      if (text == std::to_wstring(original))
        return original;
      if (text.empty() || !std::ranges::all_of(text, [](wchar_t c) {
            return c >= L'0' && c <= L'9';
          }))
        return {};
      int value = _wtoi(text.c_str());
      return value >= min && value <= max ? std::optional(value) : std::nullopt;
    };
    auto size = read(fontSize_, 8, 48, profile_.draft.appearance.points);
    auto spacing = read(spacing_, 0, 60, profile_.draft.appearance.spacing);
    invalidAppearance_ = !size || !spacing;
    SetWindowTextW(appearanceHint_, !size ? L"字号请输入 8–48 之间的整数。" :
                   !spacing ? L"间距请输入 0–60 之间的整数。" :
                   L"皮肤若指定了字号或间距，优先使用皮肤值。");
    if (size)
      draft_.appearance.points = *size;
    if (spacing)
      draft_.appearance.spacing = *spacing;
    SendMessageW(hwnd_, kAppearanceChanged, 0, 0);
    Update();
  }

  void Busy(bool value) {
    if (value)
      trial_.Close();
    busy_ = value;
    EnableWindow(schemas_, !value);
    EnableWindow(shortcuts_, !value);
    for (const auto& e : elements_)
      if (GetWindowLongPtrW(e.hwnd, GWL_STYLE) & WS_TABSTOP)
        EnableWindow(e.hwnd, !value);
    TrialAvailability();
    WordActions();
    Update();
  }

  void StartApply() {
    ExternalChanges();
    if (!IsWindowEnabled(apply_))
      return;
    std::optional<Migration> confirmed;
    auto migration = NeedsSetup() || WanxiangChanged()
                         ? InspectMigration(workspace_)
                         : Migration{};
    if (NeedsSetup())
      confirmed = migration;
    if (!migration.missing.empty()) {
      std::wstring message = L"以下方案缺少源文件，迁移后将停用：\n";
      for (const auto& id : migration.missing)
        message += L"  " + Wide(id) + L"\n";
      message += L"\n迁移后启用（保持可用方案的顺序）：\n";
      const auto& enabled =
          draft_.rime.enabledSchemas != profile_.draft.rime.enabledSchemas
              ? draft_.rime.enabledSchemas
              : migration.kept;
      for (const auto& id : enabled)
        message += L"  " + Wide(id) + L"\n";
      message +=
          L"\n原清单将备份到用户目录。补齐旧方案源文件后可恢复。确认迁移并应用"
          L"？";
      if (MessageBoxW(hwnd_, message.c_str(), L"确认迁移输入方案",
                      MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES)
        return;
      confirmed = std::move(migration);
    }
    auto workspace = workspace_;
    auto profile = profile_;
    auto draft = draft_;
    auto hwnd = hwnd_;
    auto result = std::make_unique<ApplyResult>();
    Busy(true);
    try {
      std::thread worker([workspace, profile, draft, confirmed, hwnd,
                          result = std::move(result)]() mutable {
        result->error = settings::Apply(workspace, profile, draft, confirmed);
        if (result->error.empty()) {
          try {
            result->deployed = Load(workspace);
          } catch (const std::exception& error) {
            result->error = L"设置已应用，但无法重新读取：" + ErrorText(error);
          }
        }
        if (PostMessageW(hwnd, kDeployed, 0,
                         reinterpret_cast<LPARAM>(result.get())))
          result.release();
      });
      worker.detach();
    } catch (...) {
      Busy(false);
      throw;
    }
  }

  HBRUSH Surface() const {
    return theme::HighContrast() ? GetSysColorBrush(COLOR_WINDOW) : paper_;
  }

  void DrawAction(const DRAWITEMSTRUCT& item) const {
    const bool list = item.CtlType == ODT_LISTBOX;
    const bool nav = list && item.hwndItem == tabs_;
    const bool mainButton = !list && GetParent(item.hwndItem) == hwnd_;
    const bool segment =
        mainButton && (item.CtlID == SkinTab || item.CtlID == PrefTab ||
                       item.CtlID == ToSchemas || item.CtlID == ToWanxiang);
    const bool primary = item.hwndItem == apply_;
    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    if (!list && !segment && (!primary || disabled)) {
      const bool quietDetail = mainButton &&
          (item.CtlID == RemoveValue || item.CtlID == UnstageValue ||
           item.CtlID == GoSetting || item.CtlID == ViewEffective ||
           item.CtlID == OpenSource);
      if (item.hwndItem == diagnostics_)
        theme::DrawSecondary(item, true, RGB(241, 245, 242));
      else if (quietDetail)
        theme::DrawSecondary(item, true);
      else
        DrawSecondaryAction(item);
      return;
    }
    const bool checked = (item.CtlID == SkinTab && page_ == 1) ||
                         (item.CtlID == PrefTab && page_ == 5) ||
                         (item.CtlID == ToSchemas && page_ == 0) ||
                         (item.CtlID == ToWanxiang && page_ == 4);
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const bool active = !disabled && (segment ? checked : list ? pressed : true);
    const bool hc = theme::HighContrast();
    const COLORREF bg =
        hc ? GetSysColor(active ? COLOR_HIGHLIGHT : COLOR_WINDOW)
        : (list || segment)
            ? (active ? RGB(214, 233, 222)
                      : (nav || segment ? RGB(241, 245, 242) : RGB(255, 255, 255)))
        : pressed ? RGB(23, 66, 49)
                  : RGB(37, 91, 68);
    const int saved = SaveDC(item.hDC);
    RECT rect = item.rcItem;
    SetDCBrushColor(item.hDC, bg);
    if (list || segment) {
      FillRect(item.hDC, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    } else {
      FillRect(item.hDC, &rect, Surface());
      SelectObject(item.hDC, GetStockObject(DC_BRUSH));
      SelectObject(item.hDC, GetStockObject(DC_PEN));
      SetDCPenColor(item.hDC, bg);
      RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, Px(12),
                Px(12));
    }
    SetTextColor(item.hDC,
                 hc ? GetSysColor(disabled ? COLOR_GRAYTEXT
                                  : active ? COLOR_HIGHLIGHTTEXT
                                           : COLOR_WINDOWTEXT)
                 : disabled          ? RGB(92, 102, 96)
                 : (list || segment) ? RGB(35, 57, 46)
                                     : RGB(255, 255, 255));
    SetBkMode(item.hDC, TRANSPARENT);
    std::wstring text;
    if (list && item.itemID != UINT(-1)) {
      const auto n = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);
      if (n >= 0) {
        text.resize(n + 1);
        SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID,
                     reinterpret_cast<LPARAM>(text.data()));
      }
    } else if (!list) {
      text = TextOf(item.hwndItem);
    }
    rect.left += list ? Px(nav ? 14 : 8) : 0;
    if (const auto font = SendMessageW(item.hwndItem, WM_GETFONT, 0, 0))
      SelectObject(item.hDC, reinterpret_cast<HFONT>(font));
    DrawTextW(item.hDC, text.c_str(), -1, &rect,
              DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER |
                  (list ? DT_LEFT : DT_CENTER));
    theme::DrawFocus(item);
    RestoreDC(item.hDC, saved);
  }

  LRESULT Handle(UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
      case WM_DRAWITEM:
        if (const auto type = reinterpret_cast<DRAWITEMSTRUCT*>(lp)->CtlType;
            type == ODT_LISTBOX || type == ODT_BUTTON) {
          DrawAction(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));
          return TRUE;
        }
        break;
      case WM_CTLCOLORLISTBOX:
        if (reinterpret_cast<HWND>(lp) == tabs_)
          return reinterpret_cast<LRESULT>(
              theme::HighContrast() ? GetSysColorBrush(COLOR_WINDOW) : railBrush_);
        break;
      case WM_CREATE:
        paper_ = CreateSolidBrush(RGB(255, 255, 255));
        railBrush_ = CreateSolidBrush(RGB(241, 245, 242));
        dpi_ = GetDpiForWindow(hwnd_);
        Create();
        return 0;
      case WM_GETMINMAXINFO: {
        RECT rect{0, 0, Px(kMinWidth), Px(kMinHeight)};
        AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi_);
        auto info = reinterpret_cast<MINMAXINFO*>(lp);
        info->ptMinTrackSize = {rect.right - rect.left, rect.bottom - rect.top};
        return 0;
      }
      case WM_DPICHANGED: {
        dpi_ = HIWORD(wp);
        Fonts();
        auto* rect = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd_, nullptr, rect->left, rect->top,
                     rect->right - rect->left, rect->bottom - rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        Size();
        return 0;
      }
      case WM_MOVE:
        trial_.Reposition();
        return 0;
      case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && apply_ && !busy_)
          ExternalChanges();
        trial_.SetActive(LOWORD(wp) != WA_INACTIVE);
        break;
      case WM_TIMER:
        if (wp == kWatchCustomFiles && !busy_ && IsWindowEnabled(hwnd_))
          ExternalChanges();
        return 0;
      case WM_SIZE:
        Size();
        InvalidateRect(hwnd_, nullptr, TRUE);
        return 0;
      case WM_LBUTTONDOWN: {
        const auto box = SearchBounds();
        const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (query_ && IsWindowEnabled(query_) && PtInRect(&box, point)) {
          if (page_ != 6)
            Page(6);
          SetFocus(query_);
          return 0;
        }
        break;
      }
      case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(hwnd_, &paint);
        RECT bounds;
        GetClientRect(hwnd_, &bounds);
        RECT rule{Px(kRailWidth + 14), bounds.bottom - Px(86),
                  bounds.right - Px(14), bounds.bottom - Px(86) + 1};
        FillRect(dc, &rule, GetSysColorBrush(COLOR_3DLIGHT));
        if (query_)
          DrawSearch(dc);
        EndPaint(hwnd_, &paint);
        return 0;
      }
      case WM_ERASEBKGND: {
        RECT bounds;
        GetClientRect(hwnd_, &bounds);
        FillRect(reinterpret_cast<HDC>(wp), &bounds, Surface());
        bounds.right = Px(kRailWidth);
        FillRect(reinterpret_cast<HDC>(wp), &bounds,
                 theme::HighContrast() ? Surface() : railBrush_);
        return 1;
      }
      case WM_SETTINGCHANGE:
      case WM_SYSCOLORCHANGE:
        RedrawWindow(hwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        break;
      case WM_CTLCOLOREDIT:
      case WM_CTLCOLORSTATIC: {
        const HDC dc = reinterpret_cast<HDC>(wp);
        const auto child = reinterpret_cast<HWND>(lp);
        if (child == query_) {
          const bool hc = theme::HighContrast();
          SetBkColor(dc, hc ? GetSysColor(COLOR_WINDOW) : RGB(255, 255, 255));
          SetTextColor(dc, hc ? GetSysColor(COLOR_WINDOWTEXT) : RGB(34, 43, 40));
          return reinterpret_cast<LRESULT>(
              hc ? GetSysColorBrush(COLOR_WINDOW) : paper_);
        }
        if (message == WM_CTLCOLOREDIT)
          break;
        if (child == trialInput_ || child == trialOutput_)
          break;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, theme::HighContrast() ? GetSysColor(COLOR_WINDOWTEXT)
                         : ((child == status_ && error_) ||
                            (child == appearanceHint_ && invalidAppearance_))
                             ? RGB(154, 43, 36)
                             : RGB(34, 43, 40));
        return reinterpret_cast<LRESULT>(
            child == brand_ && !theme::HighContrast() ? railBrush_ : Surface());
      }
      case WM_NOTIFY: {
        auto* notice = reinterpret_cast<NMHDR*>(lp);
        if (notice->hwndFrom == list_ && notice->code == LVN_GETEMPTYMARKUP) {
          auto* empty = reinterpret_cast<NMLVEMPTYMARKUP*>(lp);
          empty->dwFlags = EMF_CENTERED;
          wcscpy_s(empty->szMarkup,
                   draft_.words.empty()
                       ? L"还没有词条。在上方添加第一条，或导入词表。"
                       : L"没有匹配的词条。试试其他词或编码。");
          return TRUE;
        }
        if (notice->hwndFrom == list_ && edit_) {
          if (notice->code == LVN_ITEMCHANGED && !refreshingWords_)
            WordActions();
          else if (notice->code == NM_DBLCLK ||
                   (notice->code == LVN_KEYDOWN &&
                    reinterpret_cast<NMLVKEYDOWN*>(lp)->wVKey == VK_F2))
            BeginWordEdit();
        }
        return 0;
      }
      case WM_COMMAND:
        if (!apply_ || busy_)
          return 0;
        switch (LOWORD(wp)) {
          case Tabs:
            if (HIWORD(wp) == LBN_SELCHANGE)
              Page(static_cast<int>(SendMessageW(tabs_, LB_GETCURSEL, 0, 0)));
            break;
          case Query:
            if (HIWORD(wp) == EN_CHANGE) {
              const auto edit = SearchEditBounds();
              SetWindowPos(query_, nullptr, edit.left, edit.top, edit.right - edit.left,
                           edit.bottom - edit.top, SWP_NOZORDER | SWP_NOACTIVATE);
              const auto box = SearchBounds();
              InvalidateRect(hwnd_, &box, FALSE);
              if (page_ != 6)
                Page(6);
              Filter();
            }
            break;
          case Scope:
            if (HIWORD(wp) == CBN_SELCHANGE)
              Filter();
            break;
          case OnlyCustom:
            Filter();
            break;
          case Results:
            if (HIWORD(wp) == LBN_SELCHANGE)
              Detail();
            break;
          case GoSetting:
            if (const auto e = SelectedEntry(); e && e->page >= 0) {
              const auto key = e->key;
              Page(e->page);
              HWND target = theme_;
              if (page_ == 0 || page_ == 3)
                target = GetNextDlgTabItem(page_ == 0 ? schemas_ : shortcuts_,
                                           nullptr, FALSE);
              else if (key == "style/font_point")
                target = fontSize_;
              else if (key == "style/layout/candidate_spacing")
                target = spacing_;
              else if (key == "style/color_scheme_dark")
                target = darkTheme_;
              else if (key == "menu/page_size")
                target = pageCount_;
              else if (key == "style/inline_preedit")
                target = inline_;
              else if (key == "style/vertical_auto_reverse")
                target = reverse_;
              else if (key == "style/paging_on_scroll")
                target = scroll_;
              else if (page_ == 5)
                target = orientation_;
              SetFocus(target);
              if (target == fontSize_ || target == spacing_)
                SendMessageW(target, EM_SETSEL, 0, -1);
            }
            break;
          case StageValue:
            StageEntry(false);
            break;
          case RemoveValue:
            StageEntry(true);
            break;
          case UnstageValue:
            UnstageEntry();
            break;
          case ViewEffective:
            ViewCompiled();
            break;
          case OpenSource:
            EditFile();
            break;
          case NewApp:
            NewApplication();
            break;
          case IDCANCEL:
            SendMessageW(hwnd_, WM_CLOSE, 0, 0);
            break;
          case IDOK:
            StartApply();
            break;
          case Layout:
            if (HIWORD(wp) == CBN_SELCHANGE) {
              draft_.layout = Selection(layout_);
              Update();
            }
            break;
          case Context:
            draft_.context = Button_GetCheck(context_) == BST_CHECKED;
            Update();
            break;
          case ToWanxiang:
            Page(4);
            break;
          case ToSchemas:
            Page(0);
            break;
          case SkinTab:
            Page(1);
            break;
          case PrefTab:
            Page(5);
            break;
          case PreviewMode:
            if (HIWORD(wp) == CBN_SELCHANGE)
              Restyle();
            break;
          case DarkTheme:
          case ThemeChoice:
          case Orientation:
            if (HIWORD(wp) == CBN_SELCHANGE)
              ReadAppearance();
            break;
          case EditLight:
          case EditDark: {
            const bool dark = LOWORD(wp) == EditDark;
            auto id = dark && !draft_.appearance.dark.empty()
                          ? draft_.appearance.dark
                          : draft_.appearance.light;
            auto defaults = profile_.styleDefaults;
            defaults["font_point"] = std::to_string(draft_.appearance.points);
            defaults["layout/candidate_spacing"] =
                std::to_string(draft_.appearance.spacing);
            if (EditSkin(hwnd_, draft_.appearance.library, id, defaults)) {
              (dark ? draft_.appearance.dark : draft_.appearance.light) = id;
              busy_ = true;
              SyncControls();
              busy_ = false;
              Select(previewMode_, dark ? 1 : 0);
              Restyle();
              Update();
            }
            break;
          }
          case Inline:
          case Scroll:
          case Reverse:
            draft_.appearance.inlinePreedit =
                Button_GetCheck(inline_) == BST_CHECKED;
            draft_.appearance.pagingOnScroll =
                Button_GetCheck(scroll_) == BST_CHECKED;
            draft_.appearance.autoReverse =
                Button_GetCheck(reverse_) == BST_CHECKED;
            Restyle();
            Update();
            break;
          case PageCount:
            if (HIWORD(wp) == CBN_SELCHANGE) {
              int n = Selection(pageCount_);
              draft_.rime.pageSize = n ? std::optional(n) : std::nullopt;
              Update();
            }
            break;
          case CheckCounts: {
            auto message = L"全局每页候选数：" +
                           std::to_wstring(profile_.catalog.defaultPageSize) +
                           L"\n";
            for (const auto& schema : profile_.catalog.schemas)
              if (std::ranges::find(profile_.draft.rime.enabledSchemas,
                                    schema.id) !=
                  profile_.draft.rime.enabledSchemas.end()) {
                message += L"\n" + Wide(schema.name) + L"：" +
                           (schema.pageSize ? std::to_wstring(*schema.pageSize)
                                            : L"尚无部署值");
                if (!schema.lightScheme.empty())
                  message += L" · 浅色：" + Wide(schema.lightScheme);
                if (!schema.darkScheme.empty())
                  message += L" · 深色：" + Wide(schema.darkScheme);
                if (!schema.layout.empty())
                  message += L" · 排列：" + Wide(schema.layout);
              }
            MessageBoxW(hwnd_, message.c_str(), L"方案候选数与样式覆盖", MB_OK);
            break;
          }
          case Diagnostics:
            DiagnosticsDialog();
            break;
          case Changes:
            MessageBoxW(hwnd_, ChangeSummary().c_str(), L"待应用的更改", MB_OK);
            break;
          case FontSize:
          case Spacing:
            if (HIWORD(wp) == EN_CHANGE)
              ReadAppearance();
            break;
          case WordKind:
            if (HIWORD(wp) == CBN_SELCHANGE)
              WordHelp();
            break;
          case WordText:
          case WordCode:
          case WordWeight:
            if (editing_ && error_ && HIWORD(wp) == EN_CHANGE)
              Update();
            break;
          case WordSearch:
            if (HIWORD(wp) == EN_CHANGE)
              RefreshWords(SelectedWord());
            break;
          case EditWord:
            BeginWordEdit();
            break;
          case CancelWordEdit:
            if (editing_)
              EndWordEdit();
            break;
          case Add:
            AddWord();
            break;
          case Remove: {
            const auto selected = SelectedWord();
            if (!editing_ && selected) {
              draft_.words.erase(draft_.words.begin() + *selected);
              RefreshWords();
              Update();
              SetFocus(list_);
            }
            break;
          }
          case ImportFile:
            ImportWords();
            break;
        }
        return 0;
#ifdef WEASEL_TRIAL_CAPTURE
      case WM_APP + 3:
        if (workspace_.isolated && AppearancePage() &&
            trial_.CandidateWindow()) {
          const auto path = workspace_.user.parent_path() /
                            (L"trial-frame-" + std::to_wstring(wp) + L".bmp");
          return SaveTrialFrame(hwnd_, trial_.CandidateWindow(), path);
        }
        return 0;
#endif
      case kFocusSearch:
        if (page_ != 6)
          Page(6);
        SetFocus(query_);
        SendMessageW(query_, EM_SETSEL, 0, -1);
        return 0;
      case kAppearanceChanged:
        Restyle();
        return 0;
      case kDeployed: {
        std::unique_ptr<ApplyResult> result(reinterpret_cast<ApplyResult*>(lp));
        failed_ = !result->error.empty();
        const bool finishFirstRun = !failed_ && first_ &&
                                    result->deployed->enabled &&
                                    !workspace_.isolated;
        if (!failed_) {
          migrationPending_ = false;
          profile_ = std::move(*result->deployed);
          external_.clear();
          if (page_ != 6) {
            entries_.clear();
            visible_.clear();
          }
          draft_ = profile_.draft;
          SyncControls();
          if (first_ && SendMessageW(layout_, CB_GETCOUNT, 0, 0) <
                            static_cast<LRESULT>(std::size(kLayouts)))
            Option(layout_, kLayouts[std::size(kLayouts) - 1]);
          first_ = false;
          SetWindowTextW(inputHelp_, L"变更万象的键位，不影响其他输入方案。");
        }
        Busy(false);
        if (!failed_ && page_ == 6)
          LoadIndex();
        else if (page_ == 6)
          Detail();
        if (finishFirstRun) {
          DestroyWindow(hwnd_);
          return 0;
        }
        if (failed_) {
          Status(Dirty() ? L"应用失败。草稿仍可重试。" : L"部署失败，可重试。",
                 true);
          MessageBoxW(hwnd_, result->error.c_str(), L"未能应用设置",
                      MB_OK | MB_ICONWARNING);
          SetFocus(apply_);
        } else {
          Status(L"已应用。");
          SetFocus(cancel_);
        }
        return 0;
      }
      case WM_CLOSE:
        if (!busy_) {
          const auto prompt = Dirty() || editing_ ? L"放弃尚未应用的草稿？"
                              : !external_.empty()
                                  ? L"配置文件已保存，但尚未部署。关闭窗口？"
                                  : nullptr;
          if (!prompt ||
              MessageBoxW(hwnd_, prompt, kTitle,
                          MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES)
            DestroyWindow(hwnd_);
        }
        return 0;
      case WM_DESTROY:
        preview_.Close();
        trial_.Close();
        DeleteObject(paper_);
        DeleteObject(railBrush_);
        for (auto font : {font_, headingFont_, hintFont_})
          if (font)
            DeleteObject(font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, message, wp, lp);
  }

  bool queryComposing_{};
  HWND query_{}, scope_{}, results_{}, scalar_{}, detailEmpty_{};
  std::array<HWND, 5> detailLabels_{}, detailValues_{};
  std::vector<SettingEntry> entries_;
  std::vector<size_t> visible_;
  std::map<fs::path, std::optional<std::string>> external_;
  std::vector<SettingEntry> newApps_;
  Workspace workspace_;
  bool first_;
  Profile profile_;
  std::optional<Pronunciations> pronunciations_;
  Draft draft_;
  Trial trial_;
  HWND wordsUnavailable_{}, trialInput_{}, trialOutput_{}, trialHint_{};
  HWND hwnd_{}, tabs_{}, status_{}, apply_{}, cancel_{};
  HWND layout_{}, context_{}, theme_{}, fontSize_{}, orientation_{}, spacing_{};
  HWND list_{}, kind_{}, word_{}, code_{}, remove_{}, wordHelp_{}, inputHelp_{};
  HWND pageTitle_{}, diagnostics_{};
  HWND search_{}, count_{}, weight_{}, add_{}, edit_{}, cancelEdit_{},
      import_{};
  std::optional<size_t> editing_;
  std::array<std::wstring, 3> addFields_;
  int addKind_ = 0;
  bool refreshingWords_ = false;
  HBRUSH paper_{}, railBrush_{};
  HWND brand_{}, appearanceHint_{};
  HFONT font_{}, headingFont_{}, hintFont_{};
  std::vector<Element> elements_;
  int dpi_ = 96;
  int page_ = 0, previousPage_ = 0;
  CandidatePreview preview_;
  std::vector<std::string> skinIds_;
  static constexpr std::array<std::string_view, 6> arrangements_{
      "horizontal",          "vertical",
      "vertical_text",       "horizontal+fullscreen",
      "vertical+fullscreen", "vertical_text+fullscreen"};
  HWND schemas_{}, shortcuts_{}, darkTheme_{}, previewMode_{}, inline_{},
      scroll_{}, reverse_{}, pageCount_{};
  bool migrationPending_ = false;
  bool busy_ = false;
  bool failed_ = false;
  bool error_ = false;
  bool invalidAppearance_ = false;
};

struct Arguments {
  Workspace workspace;
  bool first = false;
};

Arguments Parse() {
  wchar_t executable[MAX_PATH]{};
  const auto length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
  if (length == 0 || length == MAX_PATH)
    throw std::runtime_error("无法定位设置中心所在目录。");
  const auto root = fs::path(executable).parent_path();
  Arguments options{{root / L"data", {}, root / L"WeaselDeployer.exe", false}};
  int argc = 0;
  const auto localFree = [](wchar_t** p) { LocalFree(p); };
  std::unique_ptr<wchar_t*, decltype(localFree)> argv(
      CommandLineToArgvW(GetCommandLineW(), &argc), localFree);
  if (!argv)
    throw std::bad_alloc();
  const auto arg = argv.get();
  for (int i = 1; i < argc; ++i) {
    if (_wcsicmp(arg[i], L"/first-run") == 0 && !options.first) {
      options.first = true;
    } else if (_wcsicmp(arg[i], L"/workspace") == 0 &&
               !options.workspace.isolated && i + 2 < argc && arg[i + 1][0] &&
               arg[i + 2][0]) {
      options.workspace.isolated = true;
      options.workspace.shared = fs::weakly_canonical(fs::absolute(arg[++i]));
      options.workspace.user = fs::absolute(arg[++i]).lexically_normal();
    } else {
      throw std::runtime_error(
          "用法：WeaselSettings.exe [/first-run] [/workspace \"共享目录\" "
          "\"用户目录\"]");
    }
  }
  if (!options.workspace.isolated)
    options.workspace.user = LiveUserDirectory();
  return options;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  try {
    ComApartment com;
    auto args = Parse();
    Window app(std::move(args.workspace), args.first);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_TAB_CLASSES |
                                                        ICC_LISTVIEW_CLASSES |
                                                        ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    WNDCLASSW klass{};
    klass.lpfnWndProc = Window::Proc;
    klass.hInstance = instance;
    klass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    klass.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    klass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    klass.lpszClassName = kWindowClass;
    RegisterClassW(&klass);
    const int dpi = GetDpiForSystem();
    RECT rect{0, 0, MulDiv(910, dpi, 96), MulDiv(590, dpi, 96)};
    AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    auto hwnd = CreateWindowExW(WS_EX_CONTROLPARENT, kWindowClass, kTitle,
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                rect.right - rect.left, rect.bottom - rect.top,
                                nullptr, nullptr, instance, &app);
    if (!hwnd)
      throw std::runtime_error("无法打开设置窗口。");
    const int actualDpi = GetDpiForWindow(hwnd);
    RECT desired{0, 0, MulDiv(910, actualDpi, 96), MulDiv(590, actualDpi, 96)};
    AdjustWindowRectExForDpi(&desired, WS_OVERLAPPEDWINDOW, FALSE, 0,
                             actualDpi);
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                        &monitor)) {
      const auto& work = monitor.rcWork;
      const int width =
          std::min(desired.right - desired.left, work.right - work.left);
      const int height =
          std::min(desired.bottom - desired.top, work.bottom - work.top);
      SetWindowPos(hwnd, nullptr,
                   work.left + (work.right - work.left - width) / 2,
                   work.top + (work.bottom - work.top - height) / 2, width,
                   height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ShowWindow(hwnd, show);
    SetFocus(GetDlgItem(hwnd, args.first ? Layout : Tabs));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
      if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
          msg.hwnd == GetDlgItem(hwnd, ScalarValue) &&
          IsWindowEnabled(msg.hwnd)) {
        SendMessageW(hwnd, WM_COMMAND, StageValue, 0);
      } else if (msg.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0 &&
                 msg.wParam == 'F' &&
                 IsWindowEnabled(GetDlgItem(hwnd, Query))) {
        SendMessageW(hwnd, kFocusSearch, 0, 0);
      } else if (msg.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0 &&
                 (msg.wParam == VK_TAB || msg.wParam == VK_PRIOR ||
                  msg.wParam == VK_NEXT) &&
                 IsWindowEnabled(GetDlgItem(hwnd, Tabs))) {
        auto tab = GetDlgItem(hwnd, Tabs);
        const int delta =
            msg.wParam == VK_PRIOR || GetKeyState(VK_SHIFT) < 0
                ? static_cast<int>(SendMessageW(tab, LB_GETCOUNT, 0, 0)) - 1
                : 1;
        const int selected =
            static_cast<int>(SendMessageW(tab, LB_GETCURSEL, 0, 0));
        const int count =
            static_cast<int>(SendMessageW(tab, LB_GETCOUNT, 0, 0));
        SendMessageW(tab, LB_SETCURSEL,
                     selected < 0 ? (delta == 1 ? 0 : count - 1)
                                  : (selected + delta) % count,
                     0);
        SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(Tabs, LBN_SELCHANGE),
                     reinterpret_cast<LPARAM>(tab));
        SetFocus(tab);
      } else if (!IsDialogMessageW(hwnd, &msg)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
    }
    return 0;
  } catch (const std::exception& e) {
    MessageBoxW(nullptr, ErrorText(e).c_str(), kTitle, MB_OK | MB_ICONERROR);
    return 2;
  }
}
