#include "SettingIndex.h"
#include "PatchYaml.h"

#include <algorithm>
#include <fstream>

namespace settings {
std::optional<std::string> ReadCustomSource(const fs::path& path) {
  if (!fs::exists(path))
    return {};
  std::ifstream stream(path, std::ios::binary);
  if (!stream)
    throw std::runtime_error("不能读取：" + Utf8(path.wstring()));
  return std::string(std::istreambuf_iterator<char>(stream), {});
}
namespace {
struct Name {
  const char* key;
  const wchar_t* title;
};
const Name names[] = {
    {"menu/page_size", L"每页候选数 · 候选数量"},
    {"schema_list", L"启用方案与顺序"},
    {"switcher/hotkeys", L"方案菜单快捷键"},
    {"key_binder/bindings", L"按键绑定"},
    {"speller/algebra", L"拼写规则"},
    {"switches", L"方案开关"},
    {"translator/dictionary", L"翻译器词典"},
    {"punctuator/half_shape", L"半角标点"},
    {"global_ascii", L"全局中英文状态"},
    {"show_notifications_time", L"通知时长（毫秒）"},
    {"show_notifications", L"状态通知"},
    {"style/font_point", L"基础字号"},
    {"style/font_face", L"候选字体"},
    {"style/inline_preedit", L"应用内显示编码"},
    {"style/paging_on_scroll", L"滚轮翻页"},
    {"style/color_scheme", L"浅色皮肤"},
    {"style/color_scheme_dark", L"深色皮肤"},
    {"style/vertical_auto_reverse", L"向上展开时反转候选顺序"},
    {"style/layout/candidate_spacing", L"基础候选间距"},
    {"style/layout/type", L"候选排列"},
    {"style/horizontal", L"横向排列候选"},
    {"style/fullscreen", L"全屏候选窗口"},
    {"style/vertical_text", L"竖排文字"},
    {"style/text_orientation", L"文字方向"},
    {"translator/packs", L"翻译器词包"},
    {"schema/icon", L"方案图标"},
    {"schema/dependencies", L"方案依赖"},
    {"style/antialias_mode", L"字体抗锯齿"},
    {"style/ascii_tip_follow_cursor", L"英文提示跟随光标"},
    {"style/label_font_face", L"标签字体"},
    {"style/comment_font_face", L"注释字体"},
    {"style/label_font_point", L"标签字号"},
    {"style/comment_font_point", L"注释字号"},
    {"style/candidate_abbreviate_length", L"候选文字截断长度"},
    {"style/click_to_capture", L"点击候选窗截图"},
    {"style/preedit_type", L"预编辑显示方式"},
    {"style/display_tray_icon", L"显示托盘图标"},
    {"style/label_format", L"候选标签格式"},
    {"style/mark_text", L"高亮标记"},
    {"style/hover_type", L"鼠标悬停效果"},
    {"style/vertical_text_left_to_right", L"竖排文字从左向右"},
    {"style/vertical_text_with_wrap", L"竖排文字换行"},
    {"style/layout/align_type", L"候选对齐方式"},
    {"style/layout/max_width", L"候选窗最大宽度"},
    {"style/layout/min_width", L"候选窗最小宽度"},
    {"style/layout/max_height", L"候选窗最大高度"},
    {"style/layout/min_height", L"候选窗最小高度"},
    {"style/layout/border_width", L"边框宽度"},
    {"style/layout/margin_x", L"水平边距"},
    {"style/layout/margin_y", L"垂直边距"},
    {"style/layout/spacing", L"编码与候选间距"},
    {"style/layout/hilite_spacing", L"高亮内容间距"},
    {"style/layout/hilite_padding", L"高亮内边距"},
    {"style/layout/round_corner", L"高亮圆角"},
    {"style/layout/corner_radius", L"窗口圆角"},
    {"style/layout/shadow_radius", L"阴影半径"},
    {"style/layout/shadow_offset_x", L"阴影水平偏移"},
    {"style/layout/shadow_offset_y", L"阴影垂直偏移"},
    {"style/layout/linespacing", L"行距"},
    {"style/layout/baseline", L"文字基线"},
};
using Entries = std::map<std::string, SettingEntry>;
bool Metadata(const std::string& key) {
  return key == "config_version" || key == "schema/schema_id" ||
         key == "schema/name" || key == "schema/version" ||
         key == "installation" || key.starts_with("installation/");
}
void Walk(const Node& map,
          const std::string& prefix,
          Entries& rows,
          int layer) {
  if (map.type != YAML_MAPPING_START_EVENT)
    return;
  for (size_t i = 0; i + 1 < map.children.size(); i += 2) {
    auto& name = map.children[i].value;
    if (name.empty() || name.starts_with("__"))
      continue;
    auto key = prefix.empty() ? name : prefix + "/" + name;
    if (Metadata(key))
      continue;
    auto& n = map.children[i + 1];
    if (n.type == YAML_MAPPING_START_EVENT && !n.children.empty()) {
      Walk(n, key, rows, layer);
      continue;
    }
    auto& row = rows[key];
    if (layer == 2)
      row.overridden = true;
    // A structural value in any layer must never be offered as a scalar edit.
    if (n.type != YAML_SCALAR_EVENT)
      row.scalar = false;
    if (n.type == YAML_SCALAR_EVENT)
      (layer == 2   ? row.custom
       : layer == 1 ? row.effective
                    : row.fallback) = n.value;
  }
}
}  // namespace
std::vector<SettingEntry> DiscoverSettings(const Workspace& w,
                                           const Profile& p) {
  std::vector<SettingEntry> result;
  for (auto& [file, before] : p.customSources) {
    auto base = Utf8(file.filename().wstring());
    base.resize(base.size() - std::string_view(".custom.yaml").size());
    bool global = base == "default", frontend = base == "weasel";
    auto source =
        fs::u8path(base + ((global || frontend) ? ".yaml" : ".schema.yaml"));
    auto label = global     ? L"Rime 全局"
                 : frontend ? L"小狼毫"
                            : L"方案 · " + Wide(base);
    Entries rows;
    auto local = w.user / source;
    Yaml defaults(
        ReadCustomSource(fs::exists(local) ? local : w.shared / source)
            .value_or(""));
    Walk(defaults.Root(), "", rows, 0);
    Yaml compiled(ReadCustomSource(w.user / "build" / source).value_or(""));
    Walk(compiled.Root(), "", rows, 1);
    Yaml custom(before.value_or(""));
    if (auto patch = custom.Root().Key("patch"))
      Walk(*patch, "", rows, 2);
    for (auto& n : names) {
      std::string key = n.key;
      if (key == "menu/page_size" && !frontend)
        rows.try_emplace(key);
      if (global && (key == "schema_list" || key == "switcher/hotkeys" ||
                     key == "key_binder/bindings")) {
        auto& row = rows[key];
        row.scalar = false;
      }
      if (frontend &&
          (key.starts_with("style/") || key == "show_notifications_time" ||
           key == "show_notifications" || key == "global_ascii"))
        rows.try_emplace(key);
      if (auto it = rows.find(key); it != rows.end())
        it->second.title = n.title;
    }
    if (global)
      for (const auto* name : kRimeSwitchKeys)
        rows.try_emplace(std::string("ascii_composer/switch_key/") + name);
    // Patches such as schema_list/+ and bindings/@0 modify a list rather
    // than an independently editable scalar. Keep both the list and patch
    // visible, without offering the partial operation to the scalar editor.
    for (auto& [key, row] : rows) {
      if (!row.overridden)
        continue;
      auto slash = key.find('/');
      while (slash != std::string::npos) {
        auto parent = rows.find(key.substr(0, slash));
        if (parent != rows.end() && !parent->second.scalar) {
          parent->second.overridden = true;
          row.scalar = false;
          break;
        }
        slash = key.find('/', slash + 1);
      }
    }
    for (auto& [key, row] : rows) {
      if (Metadata(key))
        continue;
      row.scope = label;
      row.file = file;
      row.key = key;
      if (frontend && key.starts_with("app_options/")) {
        auto end = key.find('/', 12);
        if (end != key.npos)
          row.scope = L"应用 · " + Wide(key.substr(12, end - 12));
        if (key.ends_with("/ascii_mode"))
          row.title = L"默认英文输入";
      }
      if (global && key == "menu/page_size")
        row.page = 5;
      if (global && (key == "schema_list" || key.starts_with("schema_list/")))
        row.page = 0;
      if (global &&
          (key == "switcher/hotkeys" || key.starts_with("switcher/hotkeys/") ||
           key.starts_with("ascii_composer/switch_key/")))
        row.page = 3;
      if (frontend &&
          (key == "style/color_scheme" || key == "style/color_scheme_dark" ||
           key == "style/font_point" ||
           key == "style/layout/candidate_spacing" ||
           key.starts_with("preset_color_schemes/")))
        row.page = 1;
      if (frontend &&
          (key == "style/inline_preedit" ||
           key == "style/vertical_auto_reverse" ||
           key == "style/paging_on_scroll" || key == "style/layout/type" ||
           key == "style/horizontal" || key == "style/fullscreen" ||
           key == "style/vertical_text"))
        row.page = 5;
      result.push_back(std::move(row));
    }
  }
  return result;
}
}  // namespace settings
