#include "SkinEditor.h"

#include "Settings.h"

#include <commctrl.h>
#include <commdlg.h>
#include <WeaselStyleColor.h>
#include <algorithm>
#include <charconv>
#include <cstdio>

namespace settings {
namespace {
enum { kName = 100, kField, kValue, kPicker };
enum class Kind { Color, Font, Number };

struct Field {
  std::string key;
  std::wstring label;
  Kind kind;
};

struct Editor {
  Skin skin;
  const std::map<std::string, std::string>& defaults;
  std::vector<Field> fields;
  int field = 0;
  std::wstring initial;
  COLORREF customColors[16]{};
};

constexpr std::pair<const char*, const wchar_t*> kMetrics[] = {
    {"font_face", L"候选字体"},
    {"font_point", L"候选字号"},
    {"label_font_face", L"序号字体"},
    {"label_font_point", L"序号字号"},
    {"comment_font_face", L"注释字体"},
    {"comment_font_point", L"注释字号"},
    {"layout/corner_radius", L"窗口圆角"},
    {"layout/hilited_corner_radius", L"高亮圆角"},
    {"layout/border", L"边框宽度"},
    {"layout/margin_x", L"水平边距"},
    {"layout/margin_y", L"垂直边距"},
    {"layout/candidate_spacing", L"候选间距"},
    {"layout/spacing", L"预编辑区间距"},
    {"layout/hilite_spacing", L"高亮间距"},
    {"layout/hilite_padding_x", L"高亮水平内边距"},
    {"layout/hilite_padding_y", L"高亮垂直内边距"},
    {"layout/shadow_radius", L"阴影半径"},
    {"layout/shadow_offset_x", L"阴影水平偏移"},
    {"layout/shadow_offset_y", L"阴影垂直偏移"},
    {"layout/min_width", L"最小宽度"},
    {"layout/max_width", L"最大宽度"},
    {"layout/min_height", L"最小高度"},
    {"layout/max_height", L"最大高度"},
    {"layout/baseline", L"基线"},
    {"layout/linespacing", L"行距"},
};
constexpr const wchar_t* kColorLabels[] = {
    L"窗口背景",       L"窗口阴影",       L"上一页",       L"下一页",
    L"预编辑文字",     L"候选文字",       L"候选背景",     L"窗口边框",
    L"高亮预编辑文字", L"高亮预编辑背景", L"高亮候选文字", L"高亮候选背景",
    L"高亮候选阴影",   L"高亮预编辑阴影", L"候选阴影",     L"候选边框",
    L"高亮候选边框",   L"序号",           L"高亮序号",     L"注释",
    L"高亮注释",       L"高亮标记",
};

std::string Value(const Editor& editor, const Field& field) {
  const auto& values =
      field.kind == Kind::Color ? editor.skin.colors : editor.skin.metrics;
  if (auto it = values.find(field.key); it != values.end())
    return it->second;
  if (field.kind == Kind::Color)
    return {};
  const auto inherited = [&](const std::string& key) -> const std::string* {
    auto it = editor.defaults.find(key);
    return it == editor.defaults.end() ? nullptr : &it->second;
  };
  if (auto value = inherited(field.key))
    return *value;
  if (field.key == "layout/corner_radius" ||
      field.key == "layout/hilited_corner_radius") {
    if (auto value = inherited("layout/round_corner"))
      return *value;
  } else if (field.key == "layout/border") {
    if (auto value = inherited("layout/border_width"))
      return *value;
  } else if (field.key.starts_with("layout/hilite_padding_")) {
    if (auto value = inherited("layout/hilite_padding"))
      return *value;
  } else if (field.key.starts_with("label_") ||
             field.key.starts_with("comment_")) {
    const auto primary = field.kind == Kind::Font ? "font_face" : "font_point";
    if (auto it = editor.skin.metrics.find(primary);
        it != editor.skin.metrics.end())
      return it->second;
    if (auto value = inherited(primary))
      return *value;
  }
  return {};
}

weasel::ColorFormat Format(const Skin& skin) {
  auto it = skin.colors.find("color_format");
  if (it != skin.colors.end()) {
    if (it->second == "argb")
      return weasel::COLOR_ARGB;
    if (it->second == "rgba")
      return weasel::COLOR_RGBA;
  }
  return weasel::COLOR_ABGR;
}

std::wstring Input(HWND dialog, int id) {
  HWND control = GetDlgItem(dialog, id);
  std::wstring value(GetWindowTextLengthW(control) + 1, L'\0');
  value.resize(
      GetWindowTextW(control, value.data(), static_cast<int>(value.size())));
  return value;
}

void ShowField(HWND dialog, Editor& editor) {
  const auto& field = editor.fields[editor.field];
  editor.initial = Wide(Value(editor, field));
  SetDlgItemTextW(dialog, kValue, editor.initial.c_str());
  SendDlgItemMessageW(dialog, kValue, EM_SETCUEBANNER, TRUE,
                      reinterpret_cast<LPARAM>(L"继承默认值"));
  SetDlgItemTextW(dialog, kPicker,
                  field.kind == Kind::Font ? L"选择字体…" : L"选择颜色…");
  EnableWindow(GetDlgItem(dialog, kPicker), field.kind != Kind::Number);
}

bool StoreField(HWND dialog, Editor& editor) {
  const auto input = Input(dialog, kValue);
  if (input == editor.initial)
    return true;
  auto value = Utf8(input);
  const auto& field = editor.fields[editor.field];
  bool valid = !value.empty();
  if (field.kind == Kind::Color) {
    unsigned int color;
    valid = weasel::ParseColorValue(value, Format(editor.skin), &color);
  } else if (field.kind == Kind::Number) {
    int number;
    auto [end, error] =
        std::from_chars(value.data(), value.data() + value.size(), number);
    valid =
        error == std::errc{} && end == value.data() + value.size() &&
        number >= -4096 && number <= 4096 &&
        (!field.key.ends_with("font_point") || (number >= 0 && number <= 200));
  }
  if (!valid) {
    MessageBoxW(dialog,
                field.kind == Kind::Color
                    ? L"请输入当前配色格式的颜色值，或使用颜色选择器。"
                : field.kind == Kind::Font
                    ? L"请输入字体名称，或使用字体选择器。"
                    : L"请输入有效的整数。字号范围为 0–200。",
                L"无法保存此项", MB_OK | MB_ICONWARNING);
    SetFocus(GetDlgItem(dialog, kValue));
    return false;
  }
  (field.kind == Kind::Color ? editor.skin.colors
                             : editor.skin.metrics)[field.key] =
      std::move(value);
  editor.initial = input;
  return true;
}

void Pick(HWND dialog, Editor& editor) {
  const auto& field = editor.fields[editor.field];
  if (field.kind == Kind::Color) {
    const auto format = Format(editor.skin);
    unsigned int old = 0xffffffff;
    weasel::ParseColorValue(Utf8(Input(dialog, kValue)), format, &old);
    CHOOSECOLORW choice{};
    choice.lStructSize = sizeof(choice);
    choice.hwndOwner = dialog;
    choice.rgbResult = old & 0xffffff;
    choice.lpCustColors = editor.customColors;
    choice.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorW(&choice))
      return;
    unsigned int color = (old & 0xff000000) | choice.rgbResult;
    if (format == weasel::COLOR_ARGB)
      color = weasel::ARGB2ABGR(color);
    else if (format == weasel::COLOR_RGBA)
      color = (weasel::ARGB2ABGR(color) << 8) | (old >> 24);
    wchar_t buffer[11];
    swprintf_s(buffer, L"0x%08x", color);
    SetDlgItemTextW(dialog, kValue, buffer);
  } else if (field.kind == Kind::Font) {
    const auto pointKey = field.key.substr(0, field.key.size() - 4) + "point";
    const auto pointValue = Value(editor, {pointKey, {}, Kind::Number});
    int points = 12;
    if (auto [end, error] = std::from_chars(
            pointValue.data(), pointValue.data() + pointValue.size(), points);
        error != std::errc{} || end != pointValue.data() + pointValue.size() ||
        points <= 0 || points > 200)
      points = 12;
    auto face = Input(dialog, kValue);
    if (auto comma = face.find(L','); comma != std::wstring::npos)
      face.resize(comma);
    LOGFONTW font{};
    wcsncpy_s(font.lfFaceName, face.c_str(), _TRUNCATE);
    auto dc = GetDC(dialog);
    font.lfHeight = -MulDiv(points, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(dialog, dc);
    CHOOSEFONTW choice{};
    choice.lStructSize = sizeof(choice);
    choice.hwndOwner = dialog;
    choice.lpLogFont = &font;
    choice.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOSCRIPTSEL |
                   CF_NOSTYLESEL | CF_LIMITSIZE;
    choice.nSizeMin = 1;
    choice.nSizeMax = 200;
    if (!ChooseFontW(&choice))
      return;
    SetDlgItemTextW(dialog, kValue, font.lfFaceName);
    editor.skin.metrics[pointKey] =
        std::to_string((choice.iPointSize + 5) / 10);
  }
}

HWND Control(HWND dialog,
             const wchar_t* klass,
             const wchar_t* text,
             DWORD style,
             int id,
             RECT position) {
  MapDialogRect(dialog, &position);
  const auto control = CreateWindowExW(
      0, klass, text, WS_CHILD | WS_VISIBLE | style, position.left,
      position.top, position.right - position.left,
      position.bottom - position.top, dialog,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
      GetModuleHandleW(nullptr), nullptr);
  SendMessageW(control, WM_SETFONT, SendMessageW(dialog, WM_GETFONT, 0, 0),
               FALSE);
  return control;
}

INT_PTR CALLBACK Dialog(HWND dialog, UINT message, WPARAM param, LPARAM data) {
  auto* editor =
      reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog, DWLP_USER));
  if (message == WM_INITDIALOG) {
    editor = reinterpret_cast<Editor*>(data);
    SetWindowLongPtrW(dialog, DWLP_USER, data);
    SetWindowTextW(dialog,
                   editor->skin.personal ? L"编辑个人皮肤" : L"另存为个人皮肤");
    Control(dialog, L"STATIC", L"皮肤名称", 0, -1, {10, 13, 52, 24});
    Control(dialog, L"EDIT", Wide(editor->skin.name).c_str(),
            WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, kName, {56, 10, 228, 25});
    Control(dialog, L"STATIC", L"外观项目", 0, -1, {10, 36, 52, 47});
    auto combo = Control(dialog, L"COMBOBOX", L"",
                         WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, kField,
                         {56, 33, 228, 185});
    for (const auto& field : editor->fields)
      SendMessageW(combo, CB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(field.label.c_str()));
    SendMessageW(combo, CB_SETCURSEL, 0, 0);
    Control(dialog, L"STATIC", L"项目值", 0, -1, {10, 59, 52, 70});
    Control(dialog, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
            kValue, {56, 56, 167, 71});
    Control(dialog, L"BUTTON", L"", WS_TABSTOP, kPicker, {172, 55, 228, 72});
    Control(dialog, L"BUTTON", editor->skin.personal ? L"保存" : L"另存为个人",
            WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, {106, 88, 170, 106});
    Control(dialog, L"BUTTON", L"取消", WS_TABSTOP, IDCANCEL,
            {176, 88, 228, 106});
    ShowField(dialog, *editor);
    SendMessageW(dialog, DM_SETDEFID, IDOK, 0);
    SetFocus(GetDlgItem(dialog, kName));
    return FALSE;
  }
  if (message == WM_CLOSE) {
    EndDialog(dialog, IDCANCEL);
    return TRUE;
  }
  if (message != WM_COMMAND)
    return FALSE;
  switch (LOWORD(param)) {
    case kField:
      if (HIWORD(param) == CBN_SELCHANGE) {
        const auto next =
            SendDlgItemMessageW(dialog, kField, CB_GETCURSEL, 0, 0);
        if (next != CB_ERR && StoreField(dialog, *editor)) {
          editor->field = static_cast<int>(next);
          ShowField(dialog, *editor);
        } else {
          SendDlgItemMessageW(dialog, kField, CB_SETCURSEL, editor->field, 0);
        }
      }
      return TRUE;
    case kPicker:
      Pick(dialog, *editor);
      return TRUE;
    case IDOK: {
      auto name = Input(dialog, kName);
      const auto first = name.find_first_not_of(L" \t\r\n");
      if (first == std::wstring::npos) {
        MessageBoxW(dialog, L"请输入皮肤名称。", L"无法保存皮肤",
                    MB_OK | MB_ICONWARNING);
        SetFocus(GetDlgItem(dialog, kName));
        return TRUE;
      }
      if (StoreField(dialog, *editor)) {
        editor->skin.name = Utf8(
            name.substr(first, name.find_last_not_of(L" \t\r\n") - first + 1));
        EndDialog(dialog, IDOK);
      }
      return TRUE;
    }
    case IDCANCEL:
      EndDialog(dialog, IDCANCEL);
      return TRUE;
  }
  return FALSE;
}
}  // namespace

bool EditSkin(HWND owner,
              SkinLibrary& draft,
              std::string& selectedId,
              const std::map<std::string, std::string>& defaults) {
  auto found =
      std::find_if(draft.skins.begin(), draft.skins.end(),
                   [&](const Skin& skin) { return skin.id == selectedId; });
  if (found == draft.skins.end())
    return false;
  Editor editor{*found, defaults};
  if (editor.skin.name.empty())
    editor.skin.name = editor.skin.id;
  if (!editor.skin.personal)
    editor.skin.name += "（个人）";
  for (const auto& [key, label] : kMetrics)
    editor.fields.push_back({key, label,
                             std::string_view(key).ends_with("font_face")
                                 ? Kind::Font
                                 : Kind::Number});
  const auto& colors = weasel::GetColorKeys();
  static_assert(std::size(kColorLabels) ==
                std::tuple_size_v<std::remove_cvref_t<decltype(colors)>>);
  for (size_t i = 0; i < colors.size(); ++i)
    editor.fields.push_back(
        {colors[i], std::wstring(L"颜色 · ") + kColorLabels[i], Kind::Color});

  // A standard DLGTEMPLATE is followed by menu, class, title, and font.
  alignas(DWORD) struct {
    DLGTEMPLATE dialog;
    WORD menu, windowClass, title, points;
    wchar_t font[13];
  } spec{{WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER |
              DS_SETFONT,
          0, 0, 0, 0, 238, 115},
         0,
         0,
         0,
         10,
         L"Segoe UI"};
  const auto result =
      DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &spec.dialog, owner,
                              Dialog, reinterpret_cast<LPARAM>(&editor));
  if (result == -1)
    throw std::runtime_error("无法打开皮肤编辑器。");
  if (result != IDOK)
    return false;
  if (editor.skin.personal) {
    *found = std::move(editor.skin);
  } else {
    unsigned int number = 1;
    do {
      editor.skin.id = "weasel_personal_" + std::to_string(number++);
    } while (std::any_of(
        draft.skins.begin(), draft.skins.end(),
        [&](const Skin& skin) { return skin.id == editor.skin.id; }));
    editor.skin.personal = true;
    selectedId = editor.skin.id;
    draft.skins.push_back(std::move(editor.skin));
    std::ranges::sort(draft.skins, {}, &Skin::id);
  }
  return true;
}
}  // namespace settings
