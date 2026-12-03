#include "Settings.h"
#include "Trial.h"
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
#include <memory>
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
constexpr int kMinWidth = 710;
constexpr int kLayoutHeight = 560;
constexpr int kMinHeight = 490;
constexpr wchar_t kWindowClass[] = L"WeaselSettings";
constexpr wchar_t kTitle[] = L"小狼毫设置 · 万象个人版 " WEASEL_PRODUCT_VERSION;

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
  StatusText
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
    migrationPending_ = !InspectMigration(workspace_).missing.empty();
    pronunciations_.emplace(workspace_.shared);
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
    auto edit = Control(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL | style, id,
                        page, x, y, width, 28, false, false, WS_EX_CLIENTEDGE);
    SendMessageW(edit, EM_SETLIMITTEXT, limit, 0);
    return edit;
  }

  HWND Button(const wchar_t* text,
              int id,
              int page,
              int x,
              int y,
              int width,
              DWORD style = BS_PUSHBUTTON) {
    return Control(WC_BUTTONW, text, WS_TABSTOP | style, id, page, x, y, width,
                   30);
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

  static LRESULT CALLBACK TabPaintProc(HWND hwnd,
                                       UINT message,
                                       WPARAM wp,
                                       LPARAM lp,
                                       UINT_PTR,
                                       DWORD_PTR data) {
    const auto& self = *reinterpret_cast<Window*>(data);
    if (message == WM_PAINT || message == WM_PRINTCLIENT) {
      PAINTSTRUCT paint{};
      const HDC dc = message == WM_PAINT ? BeginPaint(hwnd, &paint)
                                         : reinterpret_cast<HDC>(wp);
      RECT client;
      GetClientRect(hwnd, &client);
      FillRect(dc, &client, self.Surface());
      const auto font = SelectObject(dc, self.font_);
      for (int i = 0; i < TabCtrl_GetItemCount(hwnd); ++i) {
        RECT bounds{};
        if (TabCtrl_GetItemRect(hwnd, i, &bounds))
          self.DrawTab(dc, bounds, i, GetFocus() == hwnd && i == self.page_);
      }
      SelectObject(dc, font);
      if (message == WM_PAINT)
        EndPaint(hwnd, &paint);
      return 0;
    }
    if (message == WM_ERASEBKGND)
      return TRUE;
    const auto result = DefSubclassProc(hwnd, message, wp, lp);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS ||
        message == WM_ENABLE)
      InvalidateRect(hwnd, nullptr, FALSE);
    return result;
  }

  void Create() {
    tabs_ = Control(WC_TABCONTROLW, L"",
                    WS_TABSTOP | WS_CLIPSIBLINGS | TCS_FIXEDWIDTH, Tabs, -1, 28,
                    18, 390, 36);
    SetWindowSubclass(tabs_, TabPaintProc, 1,
                      reinterpret_cast<DWORD_PTR>(this));
    if (workspace_.isolated)
      Label(L"隔离工作区", -1, -140, 26, 112);
    const wchar_t* pages[] = {L"输入与键位", L"外观", L"词与短语"};
    for (int i = 0; i < std::size(pages); ++i) {
      TCITEMW item{TCIF_TEXT};
      item.pszText = const_cast<wchar_t*>(pages[i]);
      TabCtrl_InsertItem(tabs_, i, &item);
    }

    headings_[0] = Label(L"万象输入", 0, 28, 79, 600, 30);
    inputHelp_ = Label(
        migrationPending_ ? L"部分旧方案缺少源文件。应用前会显示迁移清单。"
        : first_ && draft_.layout < 0
            ? L"先选你平时使用的双拼键位。应用后会启用万象，保留原有方案。"
            : L"变更万象的键位，不影响其他输入方案。",
        0, 28, 151, 640, 25, true);
    auto versionPath = workspace_.shared / L"resource-version.txt";
    std::error_code fileError;
    if (!fs::exists(versionPath, fileError) && !fileError)
      versionPath = workspace_.shared / L"version.txt";
    std::ifstream versionFile(versionPath);
    std::wstring version = L"未知";
    char line[96]{};
    if (versionFile.getline(line, std::size(line))) {
      std::string_view value(line);
      if (value.starts_with("\xef\xbb\xbf"))
        value.remove_prefix(3);
      if (const auto last = value.find_last_not_of(" \t\r");
          last != std::string_view::npos) {
        value = value.substr(0, last + 1);
        try {
          version = Wide(std::string(value));
        } catch (const std::runtime_error&) {
          // A malformed version notice must not prevent editing settings.
        }
      }
    }
    const bool modelPresent = fs::is_regular_file(
        workspace_.shared / L"wanxiang-lts-zh-hans.gram", fileError);
    const auto resources =
        L"资源版本：" + version +
        (modelPresent ? L"  ·  模型文件存在" : L"  ·  模型文件缺失");
    Label(resources.c_str(), 0, 28, 117, 648, 24, true);
    Label(L"输入键位", 0, 28, 207, 132);
    layout_ = Combo(Layout, 0, 172, 202, 255);
    SendMessageW(layout_, CB_SETCUEBANNER, 0,
                 reinterpret_cast<LPARAM>(L"选择你使用的双拼"));
    // This entry point starts in double-pinyin setup. Existing full-pinyin
    // profiles can still be opened and edited like any other daily profile.
    const auto layouts =
        std::size(kLayouts) - (first_ && draft_.layout < 0 ? 1 : 0);
    for (size_t i = 0; i < layouts; ++i)
      Option(layout_, kLayouts[i]);
    Label(L"上下文学习", 0, 28, 265, 132);
    context_ =
        Button(L"启用上下文调频", Context, 0, 172, 259, 300, BS_AUTOCHECKBOX);
    Label(L"学习本机相邻词的选择，在输入时调整排序。", 0, 172, 300, 470, 23,
          true);
    Label(L"关闭后暂停学习，已学习的记录仍会保留。", 0, 172, 327, 470, 23,
          true);

    headings_[1] = Label(L"候选窗口", 1, 28, 79, 330, 30);
    Label(L"候选配色", 1, 28, 132, 128);
    theme_ = Combo(ThemeChoice, 1, 162, 127, 216);
    Label(L"候选字号（磅）", 1, 28, 180, 128);
    fontSize_ = Edit(FontSize, 1, 162, 175, 90, 4, ES_NUMBER);
    Label(L"候选排列", 1, 28, 228, 128);
    orientation_ = Combo(Orientation, 1, 162, 223, 160);
    Option(orientation_, L"横排");
    Option(orientation_, L"竖排");
    Label(L"候选间距", 1, 28, 276, 132);
    spacing_ = Edit(Spacing, 1, 162, 271, 90, 4, ES_NUMBER);
    SetWindowTextW(spacing_,
                   std::to_wstring(draft_.appearance.spacing).c_str());

    headings_[2] = Label(L"万象试打", 1, 412, 79, 270, 30);
    Label(L"上屏结果", 1, 412, 119, 270);
    trialOutput_ = Control(
        L"EDIT", L"",
        WS_TABSTOP | ES_READONLY | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
        TrialOutput, 1, 412, 144, 270, 67, true, false, WS_EX_CLIENTEDGE);
    trialHint_ = Label(L"", 1, 412, 220, 270, 46, true);
    trialInput_ = Control(L"EDIT", L"", WS_TABSTOP | ES_READONLY, TrialInput, 1,
                          412, 267, 270, 30, true, false, WS_EX_CLIENTEDGE);
    SendMessageW(trialInput_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"在这里输入双拼码"));
    ImmAssociateContextEx(trialInput_, nullptr, 0);
    SetWindowSubclass(trialInput_, TrialInputProc, 1,
                      reinterpret_cast<DWORD_PTR>(this));
    SetWindowPos(trialOutput_, trialInput_, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    Label(L"查找词条或编码", 2, 28, 86, 134);
    search_ = Edit(WordSearch, 2, 166, 81, 275, 256);
    count_ =
        Control(L"STATIC", L"", SS_LEFT, WordCount, 2, 459, 86, 223, 24, true);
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
                      -70, kMinWidth - 258, 52, true);
    cancel_ = Button(L"关闭", IDCANCEL, -1, -202, -56, 80);
    apply_ = Button(L"应用", IDOK, -1, -112, -56, 84, BS_DEFPUSHBUTTON);
    busy_ = true;
    SyncControls();
    busy_ = false;
    Fonts();
    Size();
    Page(0);
    Update();
  }

  void SyncControls() {
    Select(layout_, draft_.layout);
    Button_SetCheck(context_, draft_.context ? BST_CHECKED : BST_UNCHECKED);
    SendMessageW(theme_, CB_RESETCONTENT, 0, 0);
    themeOffset_ = draft_.appearance.theme ? 0 : 1;
    if (themeOffset_)
      Option(theme_, L"保留当前自定义配色");
    for (const auto* label : {L"随系统", L"纸白", L"墨夜"})
      Option(theme_, label);
    Select(theme_, draft_.appearance.theme
                       ? static_cast<int>(*draft_.appearance.theme)
                       : 0);
    SetWindowTextW(fontSize_,
                   std::to_wstring(draft_.appearance.points).c_str());
    Select(orientation_, draft_.appearance.horizontal ? 0 : 1);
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
    EnableWindow(edit_, !busy_ && !editing && selected);
    EnableWindow(remove_, !busy_ && !editing && selected);
    EnableWindow(import_, !busy_ && !editing);
    EnableWindow(kind_, !busy_ && !editing);
    EnableWindow(list_, !busy_ && !editing);
    EnableWindow(search_, !busy_ && !editing);
    ShowWindow(edit_, page_ == 2 && !editing ? SW_SHOWNA : SW_HIDE);
    ShowWindow(cancelEdit_, page_ == 2 && editing ? SW_SHOWNA : SW_HIDE);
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
        pronunciations_->Resolve(word);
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
      pronunciations_->Resolve(word);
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
    auto incoming = Import(path, Selection(kind_) == 0, *pronunciations_);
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
      if (message == WM_SETFOCUS && !self.busy_ && self.page_ == 1) {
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
  }

  void Page(int page) {
    if (page_ == 1 && page != 1)
      trial_.Close();
    page_ = page;
    TabCtrl_SetCurSel(tabs_, page_);
    for (const auto& element : elements_)
      ShowWindow(element.hwnd, element.page == -1 || element.page == page_
                                   ? SW_SHOWNA
                                   : SW_HIDE);
    if (page_ == 1)
      TrialAvailability();
    WordActions();
    InvalidateRect(tabs_, nullptr, TRUE);
    InvalidateRect(hwnd_, nullptr, FALSE);
  }

  int Px(int size) const { return MulDiv(size, dpi_, 96); }

  void Fonts() {
    const auto old = font_;
    const auto oldHeading = headingFont_;
    font_ = CreateFontW(-Px(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                        L"Microsoft YaHei UI");
    headingFont_ = CreateFontW(-Px(21), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
                               FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY,
                               0, L"Microsoft YaHei UI");
    for (const auto& element : elements_) {
      const auto font =
          std::ranges::find(headings_, element.hwnd) != headings_.end()
              ? headingFont_
              : font_;
      SendMessageW(element.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font),
                   TRUE);
    }
    TabCtrl_SetItemSize(tabs_, Px(128), Px(32));

    for (auto handle : {old, oldHeading})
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
      const int x = e.x < 0 ? client.right + Px(e.x) : Px(e.x);
      const int y = e.y < 0 ? client.bottom + Px(e.y) : Px(e.y);
      positions = DeferWindowPos(
          positions, e.hwnd, nullptr, x, y,
          Px(e.width) + (e.growX ? extraX : 0),
          e.growY ? std::max(Px(42), Px(e.height) + extraY) : Px(e.height),
          SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (positions)
      EndDeferWindowPos(positions);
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
  bool NeedsSetup() const {
    return migrationPending_ || !profile_.enabled || profile_.draft.layout < 0;
  }

  void Update() {
    EnableWindow(apply_, !busy_ && !editing_ && !invalidAppearance_ &&
                             draft_.layout >= 0 &&
                             (Dirty() || NeedsSetup() || failed_));
    SetWindowTextW(cancel_, Dirty() || editing_ || busy_ ? L"取消" : L"关闭");
    SetWindowTextW(apply_, failed_ ? L"重试" : L"应用");
    if (busy_)
      Status(L"正在编译输入方案和外观，请稍候…");
    else if (editing_)
      Status(L"正在编辑词条。存入草稿或取消编辑后可应用。");
    else if (invalidAppearance_)
      Status(L"字号请输入 8–48；间距请输入 0–60。", true);
    else if (draft_.layout < 0)
      Status(L"请选择输入键位。");
    else if (Dirty() || NeedsSetup())
      Status(L"有待应用的更改。");
    else
      Status(L"设置已是最新。");
  }

  void ReadAppearance() {
    const int selected = Selection(theme_) - themeOffset_;
    draft_.appearance.theme = selected >= 0
                                  ? std::optional(static_cast<Theme>(selected))
                                  : std::nullopt;
    draft_.appearance.horizontal = Selection(orientation_) == 0;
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
    for (const auto& e : elements_)
      if (GetWindowLongPtrW(e.hwnd, GWL_STYLE) & WS_TABSTOP)
        EnableWindow(e.hwnd, !value);
    TrialAvailability();
    WordActions();
    Update();
  }

  void StartApply() {
    if (!IsWindowEnabled(apply_))
      return;
    std::optional<Migration> confirmed;
    auto migration = InspectMigration(workspace_);
    if (!migration.missing.empty()) {
      std::wstring message = L"以下方案缺少源文件，迁移后将停用：\n";
      for (const auto& id : migration.missing)
        message += L"  " + Wide(id) + L"\n";
      message += L"\n迁移后启用（保持可用方案的顺序）：\n";
      for (const auto& id : migration.kept)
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
            result->error =
                L"部署已完成，但无法重新读取设置：" + ErrorText(error);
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

  static bool HighContrast() {
    HIGHCONTRASTW contrast{sizeof(contrast)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast),
                                 &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON);
  }

  HBRUSH Surface() const {
    return HighContrast() ? GetSysColorBrush(COLOR_WINDOW) : paper_;
  }

  void DrawTab(HDC dc, RECT bounds, int page, bool focused) const {
    wchar_t name[32]{};
    TCITEMW tab{TCIF_TEXT};
    tab.pszText = name;
    tab.cchTextMax = static_cast<int>(std::size(name));
    TabCtrl_GetItem(tabs_, page, &tab);
    const bool selected = page == page_;
    const bool highContrast = HighContrast();
    FillRect(dc, &bounds, Surface());
    InflateRect(&bounds, -Px(3), -Px(1));
    if (selected)
      FillRect(dc, &bounds,
               highContrast ? GetSysColorBrush(COLOR_HIGHLIGHT) : ink_);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, highContrast ? GetSysColor(selected ? COLOR_HIGHLIGHTTEXT
                                                         : COLOR_WINDOWTEXT)
                     : selected   ? RGB(255, 254, 250)
                                  : RGB(34, 43, 40));
    DrawTextW(dc, name, -1, &bounds,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (focused) {
      InflateRect(&bounds, -Px(3), -Px(3));
      DrawFocusRect(dc, &bounds);
    }
  }

  LRESULT Handle(UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
      case WM_CREATE:
        paper_ = CreateSolidBrush(RGB(250, 249, 245));
        ink_ = CreateSolidBrush(RGB(38, 52, 46));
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
        trial_.SetActive(LOWORD(wp) != WA_INACTIVE);
        break;
      case WM_SIZE:
        Size();
        InvalidateRect(hwnd_, nullptr, TRUE);
        return 0;
      case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(hwnd_, &paint);
        RECT bounds;
        GetClientRect(hwnd_, &bounds);
        RECT rule{Px(28), bounds.bottom - Px(93), bounds.right - Px(28),
                  bounds.bottom - Px(93) + 1};
        FillRect(dc, &rule, GetSysColorBrush(COLOR_3DLIGHT));
        EndPaint(hwnd_, &paint);
        return 0;
      }
      case WM_ERASEBKGND: {
        RECT bounds;
        GetClientRect(hwnd_, &bounds);
        FillRect(reinterpret_cast<HDC>(wp), &bounds, Surface());
        return 1;
      }
      case WM_SETTINGCHANGE:
      case WM_SYSCOLORCHANGE:
        RedrawWindow(hwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        break;
      case WM_CTLCOLORSTATIC: {
        const HDC dc = reinterpret_cast<HDC>(wp);
        const auto child = reinterpret_cast<HWND>(lp);
        if (child == trialInput_ || child == trialOutput_)
          break;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, HighContrast() ? GetSysColor(COLOR_WINDOWTEXT)
                         : child == status_ && error_ ? RGB(154, 43, 36)
                                                      : RGB(34, 43, 40));
        return reinterpret_cast<LRESULT>(Surface());
      }
      case WM_NOTIFY: {
        auto* notice = reinterpret_cast<NMHDR*>(lp);
        if (notice->hwndFrom == tabs_ && notice->code == TCN_SELCHANGE)
          Page(TabCtrl_GetCurSel(tabs_));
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
          case ThemeChoice:
          case Orientation:
            if (HIWORD(wp) == CBN_SELCHANGE)
              ReadAppearance();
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
        if (workspace_.isolated && page_ == 1 && trial_.CandidateWindow()) {
          const auto path = workspace_.user.parent_path() /
                            (L"trial-frame-" + std::to_wstring(wp) + L".bmp");
          return SaveTrialFrame(hwnd_, trial_.CandidateWindow(), path);
        }
        return 0;
#endif
      case kAppearanceChanged:
        trial_.Restyle(draft_.appearance, profile_.draft.appearance);
        return 0;
      case kDeployed: {
        std::unique_ptr<ApplyResult> result(reinterpret_cast<ApplyResult*>(lp));
        failed_ = !result->error.empty();
        const bool finishFirstRun = !failed_ && first_ && !workspace_.isolated;
        if (!failed_) {
          migrationPending_ = false;
          profile_ = std::move(*result->deployed);
          draft_ = profile_.draft;
          SyncControls();
          if (first_ && SendMessageW(layout_, CB_GETCOUNT, 0, 0) <
                            static_cast<LRESULT>(std::size(kLayouts)))
            Option(layout_, kLayouts[std::size(kLayouts) - 1]);
          first_ = false;
          SetWindowTextW(inputHelp_, L"变更万象的键位，不影响其他输入方案。");
        }
        Busy(false);
        if (finishFirstRun) {
          DestroyWindow(hwnd_);
          return 0;
        }
        if (failed_) {
          Status(L"应用失败。草稿仍可重试。", true);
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
        if (!busy_ &&
            ((!Dirty() && !editing_) ||
             MessageBoxW(hwnd_, L"放弃尚未应用的更改？", kTitle,
                         MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES))
          DestroyWindow(hwnd_);
        return 0;
      case WM_DESTROY:
        trial_.Close();
        DeleteObject(paper_);
        DeleteObject(ink_);
        for (auto font : {font_, headingFont_})
          if (font)
            DeleteObject(font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, message, wp, lp);
  }

  Workspace workspace_;
  bool first_;
  Profile profile_;
  std::optional<Pronunciations> pronunciations_;
  Draft draft_;
  Trial trial_;
  HWND trialInput_{}, trialOutput_{}, trialHint_{};
  HWND hwnd_{}, tabs_{}, status_{}, apply_{}, cancel_{};
  HWND layout_{}, context_{}, theme_{}, fontSize_{}, orientation_{}, spacing_{};
  HWND list_{}, kind_{}, word_{}, code_{}, remove_{}, wordHelp_{}, inputHelp_{};
  std::array<HWND, 3> headings_{};
  HWND search_{}, count_{}, weight_{}, add_{}, edit_{}, cancelEdit_{},
      import_{};
  std::optional<size_t> editing_;
  std::array<std::wstring, 3> addFields_;
  int addKind_ = 0;
  bool refreshingWords_ = false;
  HBRUSH paper_{}, ink_{};
  HFONT font_{}, headingFont_{};
  std::vector<Element> elements_;
  int dpi_ = 96;
  int page_ = 0;
  int themeOffset_ = 0;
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
    RECT rect{0, 0, MulDiv(756, dpi, 96), MulDiv(590, dpi, 96)};
    AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    auto hwnd = CreateWindowExW(WS_EX_CONTROLPARENT, kWindowClass, kTitle,
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                rect.right - rect.left, rect.bottom - rect.top,
                                nullptr, nullptr, instance, &app);
    if (!hwnd)
      throw std::runtime_error("无法打开设置窗口。");
    const int actualDpi = GetDpiForWindow(hwnd);
    RECT desired{0, 0, MulDiv(756, actualDpi, 96), MulDiv(590, actualDpi, 96)};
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
      if (msg.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0 &&
          (msg.wParam == VK_TAB || msg.wParam == VK_PRIOR ||
           msg.wParam == VK_NEXT) &&
          IsWindowEnabled(GetDlgItem(hwnd, Tabs))) {
        auto tab = GetDlgItem(hwnd, Tabs);
        const int delta =
            msg.wParam == VK_PRIOR || GetKeyState(VK_SHIFT) < 0 ? 2 : 1;
        TabCtrl_SetCurSel(tab, (TabCtrl_GetCurSel(tab) + delta) % 3);
        NMHDR notice{tab, Tabs, TCN_SELCHANGE};
        SendMessageW(hwnd, WM_NOTIFY, Tabs, reinterpret_cast<LPARAM>(&notice));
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
