#include "RimePages.h"

#include <shellapi.h>
#include <algorithm>
#include <memory>
#include <sstream>

#include "RimeOptions.h"
#include "Settings.h"
#include "SettingsTheme.h"

namespace settings {
namespace {
enum Id {
  Schemes = 1,
  Toggle,
  Up,
  Down,
  MenuLabel,
  MenuEdit,
  MenuReset,
  KeyLabel,
  KeyChoice,
  BindingLabel,
  BindingSchema,
  BindingRows,
  System,
  SwitchLabel,
};
constexpr const wchar_t* kClass = L"Weasel.RimeOptionsPage";
constexpr const char* kActions[] = {"noop", "inline_ascii", "commit_text",
                                    "commit_code", "clear"};
constexpr const wchar_t* kActionNames[] = {
    L"不切换", L"在编码区输入英文", L"提交候选后切换", L"提交原始编码后切换",
    L"清空编码后切换"};
constexpr const wchar_t* kKeyNames[] = {L"左 Shift", L"右 Shift", L"左 Ctrl",
                                        L"右 Ctrl", L"Caps Lock"};

struct Page {
  HWND window{};
  RimePage kind;
  RimeOptions& options;
  const RimeCatalog& catalog;
  std::function<void()> dirty;
  bool syncing = false;
  std::vector<std::string> rows;
  HFONT font{};

  HWND Item(int id) const { return GetDlgItem(window, id); }
  LRESULT Msg(int id, UINT msg, WPARAM w = 0, LPARAM l = 0) const {
    return SendMessageW(Item(id), msg, w, l);
  }
  void Add(int id,
           const wchar_t* cls,
           const wchar_t* label,
           DWORD styles,
           DWORD ex = 0) const {
    CreateWindowExW(
        ex, cls, label, WS_CHILD | WS_VISIBLE | styles, 0, 0, 0, 0, window,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
  }
  void Init() const {
    if (kind == RimePage::Schemas) {
      Add(Schemes, L"LISTBOX", L"",
          WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
              LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | WS_BORDER);
      Add(Toggle, L"BUTTON", L"启用", WS_TABSTOP | BS_OWNERDRAW);
      Add(Up, L"BUTTON", L"上移", WS_TABSTOP | BS_OWNERDRAW);
      Add(Down, L"BUTTON", L"下移", WS_TABSTOP | BS_OWNERDRAW);
      return;
    }
    Add(MenuLabel, L"STATIC",
        L"方案菜单快捷键（空格分隔，例如 Control+grave F4）", 0);
    Add(MenuEdit, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL | WS_BORDER);
    Add(MenuReset, L"BUTTON", L"恢复继承", WS_TABSTOP | BS_OWNERDRAW);
    Add(SwitchLabel, L"STATIC", L"中英文切换键", 0);
    for (int i = 0; i < static_cast<int>(kRimeSwitchKeys.size()); ++i) {
      Add(KeyLabel + 20 * i, L"STATIC", kKeyNames[i], 0);
      Add(KeyChoice + 20 * i, L"COMBOBOX", L"",
          WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST);
    }
    Add(System, L"BUTTON", L"Windows 键盘设置", WS_TABSTOP | BS_OWNERDRAW);
    Add(BindingLabel, L"STATIC", L"方案按键绑定（只读）", 0);
    Add(BindingSchema, L"COMBOBOX", L"",
        WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST);
    Add(BindingRows, L"EDIT", L"",
        WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY |
            WS_BORDER);
  }

  void Layout(int w, int h) const {
    const auto dpi = GetDpiForWindow(window);
    const auto px = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
    w = MulDiv(w, 96, dpi);
    h = MulDiv(h, 96, dpi);
    const auto place = [&](int id, int x, int y, int width, int height) {
      MoveWindow(Item(id), px(x), px(y), px(std::max(0, width)),
                 px(std::max(0, height)), TRUE);
    };
    if (kind == RimePage::Schemas) {
      place(Schemes, 0, 0, w, h - 40);
      place(Toggle, 0, h - 32, 86, 32);
      place(Up, 94, h - 32, 72, 32);
      place(Down, 174, h - 32, 72, 32);
      return;
    }
    place(MenuLabel, 0, 2, w, 20);
    place(MenuEdit, 0, 24, w - 98, 32);
    place(MenuReset, w - 90, 24, 90, 32);
    place(SwitchLabel, 0, 68, w, 22);
    const int half = w / 2;
    for (int i = 0; i < static_cast<int>(kRimeSwitchKeys.size()); ++i) {
      const int x = i % 2 * half;
      const int y = 92 + i / 2 * 36;
      place(KeyLabel + 20 * i, x, y + 4, 74, 22);
      place(KeyChoice + 20 * i, x + 76, y, half - 84, 180);
    }
    place(System, half, 164, half - 8, 32);
    place(BindingLabel, 0, 208, w, 20);
    place(BindingSchema, 0, 232, w, 190);
    place(BindingRows, 0, 268, w, h - 268);
  }

  void SetFont(HFONT value, BOOL redraw) {
    font = value;
    for (auto child = GetWindow(window, GW_CHILD); child;
         child = GetWindow(child, GW_HWNDNEXT))
      SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    if (kind == RimePage::Shortcuts) {
      const auto dpi = GetDpiForWindow(window);
      const auto field = MulDiv(26, dpi, 96);
      const auto margin = MulDiv(6, dpi, 96);
      for (int i = 0; i < static_cast<int>(kRimeSwitchKeys.size()); ++i)
        Msg(KeyChoice + 20 * i, CB_SETITEMHEIGHT, -1, field);
      Msg(BindingSchema, CB_SETITEMHEIGHT, -1, field);
      for (int id : {MenuEdit, BindingRows})
        Msg(id, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
            MAKELPARAM(margin, margin));
    }
    if (kind == RimePage::Schemas && font) {
      const auto list = Item(Schemes);
      const auto dc = GetDC(list);
      if (dc) {
        const auto old = SelectObject(dc, font);
        TEXTMETRICW metrics{};
        if (GetTextMetricsW(dc, &metrics)) {
          const auto padding = MulDiv(10, GetDpiForWindow(window), 96);
          Msg(Schemes, LB_SETITEMHEIGHT, 0, metrics.tmHeight + padding);
        }
        SelectObject(dc, old);
        ReleaseDC(list, dc);
      }
    }
    if (redraw)
      RedrawWindow(window, nullptr, nullptr,
                   RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
  }

  bool Missing(const std::string& id) const {
    const auto schema =
        std::find_if(catalog.schemas.begin(), catalog.schemas.end(),
                     [&](const auto& s) { return s.id == id; });
    return schema == catalog.schemas.end() || schema->missingSource;
  }

  void UpdateButtons() const {
    const auto row = Msg(Schemes, LB_GETCURSEL);
    const auto count = static_cast<LRESULT>(options.enabledSchemas.size());
    const bool enabled = row >= 0 && row < count;
    SetWindowTextW(Item(Toggle), enabled ? L"停用" : L"启用");
    EnableWindow(Item(Toggle), row >= 0 &&
                                   static_cast<size_t>(row) < rows.size() &&
                                   (enabled ? count > 1 : !Missing(rows[row])));
    EnableWindow(Item(Up), enabled && row > 0);
    EnableWindow(Item(Down), enabled && row + 1 < count);
  }

  void ShowBindings() const {
    const auto row = Msg(BindingSchema, CB_GETCURSEL);
    std::wstring text;
    if (row >= 0 && static_cast<size_t>(row) < catalog.schemas.size()) {
      for (const auto& binding : catalog.schemas[row].bindings) {
        text += Wide(binding.accept + " → " + binding.action +
                     (binding.when.empty() ? "" : " (" + binding.when + ")") +
                     "  ·  " + binding.source) +
                L"\r\n";
      }
      if (text.empty())
        text = catalog.schemas[row].missingSource ? L"缺少方案文件"
                                                  : L"没有可读取的按键绑定。";
    }
    SetWindowTextW(Item(BindingRows), text.c_str());
  }

  void Sync(const std::string& focus = {}) {
    syncing = true;
    if (kind == RimePage::Schemas) {
      const auto active = Msg(Schemes, LB_GETCURSEL);
      const auto selected = focus.empty() && active >= 0 &&
                                    static_cast<size_t>(active) < rows.size()
                                ? rows[active]
                                : focus;
      rows = options.enabledSchemas;
      for (const auto& schema : catalog.schemas)
        if (std::find(rows.begin(), rows.end(), schema.id) == rows.end())
          rows.push_back(schema.id);
      Msg(Schemes, LB_RESETCONTENT);
      int selectedRow = 0;
      for (size_t i = 0; i < rows.size(); ++i) {
        const auto& id = rows[i];
        if (id == selected)
          selectedRow = static_cast<int>(i);
        const auto schema =
            std::find_if(catalog.schemas.begin(), catalog.schemas.end(),
                         [&](const auto& s) { return s.id == id; });
        const auto name = schema == catalog.schemas.end() ? id : schema->name;
        const auto row =
            Wide((i < options.enabledSchemas.size() ? "✓  " : "     ") + name +
                 (name == id ? "" : "  ·  " + id) +
                 (schema == catalog.schemas.end() || schema->missingSource
                      ? "  ·  缺少方案文件"
                      : ""));
        Msg(Schemes, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
      }
      Msg(Schemes, LB_SETCURSEL, selectedRow);
      UpdateButtons();
    } else {
      std::string keys;
      for (const auto& key : options.menuHotkeys
                                 ? *options.menuHotkeys
                                 : catalog.inheritedMenuHotkeys) {
        if (!keys.empty())
          keys += " ";
        keys += key;
      }
      SetWindowTextW(Item(MenuEdit), Wide(keys).c_str());
      EnableWindow(Item(MenuReset), options.menuHotkeys.has_value());
      for (int i = 0; i < static_cast<int>(kRimeSwitchKeys.size()); ++i) {
        const int id = KeyChoice + 20 * i;
        Msg(id, CB_RESETCONTENT);
        auto inherited = std::wstring(L"继承");
        const auto& action = catalog.inheritedSwitchKeys[i];
        if (!action.empty()) {
          const auto known = std::find(std::begin(kActions), std::end(kActions), action);
          inherited += L" · ";
          inherited += known == std::end(kActions) ? Wide(action)
                                                   : kActionNames[known - kActions];
        }
        Msg(id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(inherited.c_str()));
        int chosen = 0;
        for (int j = 0; j < static_cast<int>(std::size(kActions)); ++j) {
          Msg(id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kActionNames[j]));
          if (options.switchKeys[i] == kActions[j])
            chosen = j + 1;
        }
        if (!chosen && options.switchKeys[i]) {
          const auto custom = Wide(*options.switchKeys[i]);
          chosen = static_cast<int>(Msg(
              id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(custom.c_str())));
        }
        Msg(id, CB_SETCURSEL, chosen);
      }
      const auto active = Msg(BindingSchema, CB_GETCURSEL);
      Msg(BindingSchema, CB_RESETCONTENT);
      for (const auto& schema : catalog.schemas) {
        auto name = Wide(schema.name +
                         (schema.name == schema.id ? "" : " · " + schema.id));
        Msg(BindingSchema, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(name.c_str()));
      }
      Msg(BindingSchema, CB_SETCURSEL, active >= 0 ? active : 0);
      ShowBindings();
    }
    syncing = false;
  }

  void Command(int id, int code) {
    if (syncing)
      return;
    if (kind == RimePage::Schemas) {
      if (id == Schemes) {
        UpdateButtons();
        return;
      }
      const auto row = Msg(Schemes, LB_GETCURSEL);
      if (code != BN_CLICKED || row < 0 ||
          static_cast<size_t>(row) >= rows.size())
        return;
      const auto focus = rows[row];
      auto& enabled = options.enabledSchemas;
      const auto n = static_cast<LRESULT>(enabled.size());
      if (id == Toggle && row >= n && !Missing(focus))
        enabled.push_back(focus);
      else if (id == Toggle && row < n && n > 1)
        enabled.erase(enabled.begin() + row);
      else if (id == Up && row > 0 && row < n)
        std::swap(enabled[row], enabled[row - 1]);
      else if (id == Down && row + 1 < n)
        std::swap(enabled[row], enabled[row + 1]);
      else
        return;
      Sync(focus);
      dirty();
      return;
    }
    if (id == BindingSchema && code == CBN_SELCHANGE) {
      ShowBindings();
    } else if (id == MenuEdit && code == EN_CHANGE) {
      const auto len = GetWindowTextLengthW(Item(MenuEdit));
      std::wstring text(len + 1, L'\0');
      GetWindowTextW(Item(MenuEdit), text.data(), len + 1);
      text.resize(len);
      std::wistringstream words(text);
      std::vector<std::string> keys;
      for (std::wstring key; words >> key;)
        keys.push_back(Utf8(key));
      options.menuHotkeys = std::move(keys);
      EnableWindow(Item(MenuReset), TRUE);
      dirty();
    } else if (id == MenuReset && code == BN_CLICKED) {
      options.menuHotkeys.reset();
      Sync();
      dirty();
    } else if (id == System && code == BN_CLICKED) {
      const auto result = ShellExecuteW(window, L"open", L"ms-settings:typing",
                                        nullptr, nullptr, SW_SHOWNORMAL);
      if (reinterpret_cast<INT_PTR>(result) <= 32)
        MessageBoxW(window, L"无法打开 Windows 键盘设置。", L"快捷键",
                    MB_OK | MB_ICONWARNING);
    } else if (code == CBN_SELCHANGE && id >= KeyChoice &&
               (id - KeyChoice) % 20 == 0) {
      const auto i = (id - KeyChoice) / 20;
      const auto choice = Msg(id, CB_GETCURSEL);
      if (i >= static_cast<int>(kRimeSwitchKeys.size()) || choice < 0 ||
          choice > static_cast<LRESULT>(std::size(kActions)))
        return;
      if (choice == 0)
        options.switchKeys[i].reset();
      else
        options.switchKeys[i] = kActions[choice - 1];
      dirty();
    }
  }
};

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto* page = reinterpret_cast<Page*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    auto* owner = static_cast<std::unique_ptr<Page>*>(
        reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    page = owner->release();
    page->window = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(page));
  }
  if (page) {
    switch (msg) {
      case WM_CREATE:
        page->Init();
        page->SetFont(reinterpret_cast<HFONT>(
                          SendMessageW(GetParent(hwnd), WM_GETFONT, 0, 0)),
                      FALSE);
        page->Sync();
        return 0;
      case WM_SIZE:
        page->Layout(LOWORD(lp), HIWORD(lp));
        return 0;
      case WM_SETFONT:
        page->SetFont(reinterpret_cast<HFONT>(wp), LOWORD(lp));
        return 0;
      case WM_GETFONT:
        return reinterpret_cast<LRESULT>(page->font);
      case WM_ERASEBKGND: {
        RECT bounds{};
        GetClientRect(hwnd, &bounds);
        const auto brush = reinterpret_cast<HBRUSH>(
            SendMessageW(GetParent(hwnd), WM_CTLCOLORSTATIC, wp,
                         reinterpret_cast<LPARAM>(hwnd)));
        FillRect(reinterpret_cast<HDC>(wp), &bounds,
                 brush ? brush : GetSysColorBrush(COLOR_BTNFACE));
        return 1;
      }
      case WM_DRAWITEM:
        if (const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
            item.CtlType == ODT_BUTTON) {
          DrawSecondaryAction(item);
          return TRUE;
        }
        return SendMessageW(GetParent(hwnd), msg, wp, lp);
      case WM_CTLCOLORSTATIC:
        if (reinterpret_cast<HWND>(lp) != page->Item(BindingRows))
          return SendMessageW(GetParent(hwnd), msg, wp, lp);
        break;
      case WM_COMMAND:
        page->Command(LOWORD(wp), HIWORD(wp));
        return 0;
      case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        delete page;
        break;
    }
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}
}  // namespace

HWND CreateRimePage(HWND parent,
                    RimePage kind,
                    RimeOptions& options,
                    const RimeCatalog& catalog,
                    std::function<void()> dirty) {
  const auto module = GetModuleHandleW(nullptr);
  WNDCLASSW cls{};
  cls.lpfnWndProc = Proc;
  cls.hInstance = module;
  cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  cls.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
  cls.lpszClassName = kClass;
  if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return nullptr;
  auto page = std::make_unique<Page>(
      Page{nullptr, kind, options, catalog, std::move(dirty)});
  return CreateWindowExW(WS_EX_CONTROLPARENT, kClass, L"",
                         WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0,
                         parent, nullptr, module, &page);
}

void SyncRimePage(HWND window) {
  if (auto* page =
          reinterpret_cast<Page*>(GetWindowLongPtrW(window, GWLP_USERDATA)))
    page->Sync();
}
}  // namespace settings
