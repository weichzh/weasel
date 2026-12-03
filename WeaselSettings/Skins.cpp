#include "Skins.h"

#include "PatchYaml.h"
#include "Settings.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace settings {
namespace {
using Fields = std::map<std::string, std::string>;

Yaml Read(const fs::path& path) {
  if (!fs::exists(path))
    return Yaml("");
  std::ifstream input(path, std::ios::binary);
  if (!input)
    throw std::runtime_error("无法读取皮肤配置：" + Utf8(path.wstring()));
  return Yaml({std::istreambuf_iterator<char>(input), {}});
}

// Slash-key overrides and nested maps use the same path namespace.
void Overlay(const Node& node, const std::string& path, Fields& values) {
  if (node.type == YAML_MAPPING_START_EVENT) {
    for (size_t i = 0; i + 1 < node.children.size(); i += 2) {
      const auto& key = node.children[i].value;
      Overlay(node.children[i + 1], path.empty() ? key : path + "/" + key,
              values);
    }
    return;
  }
  auto descendants = values.lower_bound(path + "/");
  while (descendants != values.end() &&
         descendants->first.starts_with(path + "/"))
    descendants = values.erase(descendants);
  if (node.type == YAML_SCALAR_EVENT)
    values[path] = node.value;
  else
    values.erase(path);
}

constexpr std::string_view kColors = "preset_color_schemes/";
constexpr std::string_view kMetrics = "weasel_skins/";
constexpr std::string_view kPersonal = "weasel_personal_";

bool Metric(std::string_view key) {
  return key == "font_face" || key == "font_point" ||
         key == "label_font_face" || key == "label_font_point" ||
         key == "comment_font_face" || key == "comment_font_point" ||
         key.starts_with("layout/");
}
}  // namespace

SkinLibrary LoadSkins(const Workspace& workspace,
                      std::map<std::string, std::string>& defaults) {
  const auto shared = Read(workspace.shared / L"weasel.yaml");
  const auto personal = Read(workspace.shared / L"personal-style.yaml");
  const auto built = Read(workspace.user / L"build" / L"weasel.yaml");
  const auto custom = Read(workspace.user / L"weasel.custom.yaml");

  Fields values, shipped, user;
  Overlay(shared.Root(), "", shipped);
  if (auto defaults = personal.Root().Key("defaults"))
    Overlay(*defaults, "", shipped);
  values = shipped;
  Overlay(built.Root(), "", values);
  if (auto patch = custom.Root().Key("patch")) {
    Overlay(*patch, "", values);
    Overlay(*patch, "", user);
  }

  SkinLibrary library;
  std::map<std::string, Skin> schemes;
  for (const auto& [path, value] : values) {
    if (path.starts_with("style/") && Metric(path.substr(6)))
      defaults.emplace(path.substr(6), value);
    if (!path.starts_with(kColors))
      continue;
    auto rest = path.substr(kColors.size());
    auto slash = rest.find('/');
    if (slash == std::string::npos || slash == 0)
      continue;
    auto id = rest.substr(0, slash);
    auto& skin = schemes[id];
    skin.id = id;
    if (rest.substr(slash + 1) == "name")
      skin.name = value;
    else
      skin.colors.emplace(rest.substr(slash + 1), value);
  }

  for (auto& [id, skin] : schemes) {
    const auto colorPrefix = std::string(kColors) + id + "/";
    const auto metricPrefix = std::string(kMetrics) + id + "/";
    const auto contains = [&colorPrefix](const Fields& layer) {
      auto it = layer.lower_bound(colorPrefix);
      return it != layer.end() && it->first.starts_with(colorPrefix);
    };
    skin.personal =
        !contains(shipped) && (id.starts_with(kPersonal) || contains(user));
    for (auto it = values.lower_bound(metricPrefix);
         it != values.end() && it->first.starts_with(metricPrefix); ++it)
      if (auto key = it->first.substr(metricPrefix.size()); Metric(key))
        skin.metrics.emplace(key, it->second);
    library.skins.push_back(std::move(skin));
  }
  return library;
}

void AppendSkinPatch(const SkinLibrary& before,
                     const SkinLibrary& after,
                     StylePatch& patch) {
  for (const auto& skin : after.skins) {
    auto found = std::find_if(before.skins.begin(), before.skins.end(),
                              [&](const Skin& s) { return s.id == skin.id; });
    const Skin* old = found == before.skins.end() ? nullptr : &*found;
    if (!skin.personal || (old && !old->personal))
      continue;
    const auto colors = std::string(kColors) + skin.id + "/";
    const auto metrics = std::string(kMetrics) + skin.id + "/";
    if (!old || old->name != skin.name)
      patch.emplace_back(colors + "name", skin.name);
    const auto append = [&](const std::string& prefix, const Fields& fields,
                            const Fields* previous) {
      for (const auto& [key, value] : fields)
        if (!previous || !previous->contains(key) || previous->at(key) != value)
          patch.emplace_back(prefix + key, value);
    };
    append(colors, skin.colors, old ? &old->colors : nullptr);
    append(metrics, skin.metrics, old ? &old->metrics : nullptr);
  }
}
}  // namespace settings
