#include "RimeOptions.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <map>
#include <stdexcept>

#include "PatchYaml.h"
#include "Settings.h"

namespace settings {
namespace {
constexpr auto kMenuKeys = "switcher/hotkeys";
constexpr auto kPageSize = "menu/page_size";
constexpr auto kSchemas = "schema_list";

Yaml Read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    if (!fs::exists(path))
      return Yaml("");
    throw std::runtime_error("无法读取 Rime 配置。");
  }
  return Yaml({std::istreambuf_iterator<char>(in), {}});
}

const Node* Patch(const Yaml& doc, std::string_view key) {
  const auto* patch = doc.Root().Key("patch");
  return patch ? patch->Path(key) : nullptr;
}

std::optional<int> Count(const Node* node) {
  auto value = Scalar(node);
  int n = 0;
  const auto [end, ec] =
      std::from_chars(value.data(), value.data() + value.size(), n);
  if (ec == std::errc{} && end == value.data() + value.size() && n > 0)
    return n;
  return {};
}

using Strings = std::vector<std::string>;
Strings Items(const Node* node, const char* member = nullptr) {
  Strings result;
  if (node && node->type == YAML_SEQUENCE_START_EVENT)
    for (const auto& item : node->children) {
      auto value = Scalar(member ? item.Key(member) : &item);
      if (!value.empty())
        result.push_back(std::move(value));
    }
  return result;
}

std::string SwitchPath(size_t i) {
  return std::string("ascii_composer/switch_key/") + kRimeSwitchKeys[i];
}

const Node* Effective(const Yaml& built, const Yaml& shared, const char* key) {
  const auto* node = built.Root().Path(key);
  return node ? node : shared.Root().Path(key);
}

std::string Flow(const Node& node) {
  if (node.decorated || node.type == YAML_ALIAS_EVENT)
    throw std::runtime_error("方案列表使用了锚点、标签或别名，无法安全重排。");
  if (node.type == YAML_SCALAR_EVENT)
    return Quote(node.value);
  const bool map = node.type == YAML_MAPPING_START_EVENT;
  std::string result = map ? "{" : "[";
  for (size_t i = 0; i < node.children.size(); ++i) {
    if (i)
      result += map && i % 2 ? ": " : ", ";
    result += Flow(node.children[i]);
  }
  return result + (map ? "}" : "]");
}

void SetSequence(Yaml& doc, const std::string& key, const std::string& value) {
  if (const auto* previous = Patch(doc, key))
    doc.ReplaceSequence(*previous, value);
  else
    doc.SetPatch(key, value);
}

bool HasSchema(const Workspace& w, const std::string& id) {
  if (id.empty() || !std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
      }))
    return false;
  const auto file = fs::u8path(id + ".schema.yaml");
  return fs::is_regular_file(w.user / file) ||
         fs::is_regular_file(w.shared / file);
}

void CheckListPatch(const Yaml& custom, std::string_view key, bool append) {
  const auto check = [&](const auto& self, const Node* node,
                         const std::string& prefix) -> void {
    if (!node || node->type != YAML_MAPPING_START_EVENT)
      return;
    for (size_t i = 0; i < node->children.size(); i += 2) {
      const auto path = prefix + Scalar(&node->children[i]);
      if (path.starts_with(std::string(key) + "/") &&
          !(append && path == std::string(key) + "/+"))
        throw std::runtime_error("该列表存在逐项补丁，不能安全替换。");
      if (std::string(key).starts_with(path + "/"))
        self(self, &node->children[i + 1], path + "/");
    }
  };
  check(check, custom.Root().Key("patch"), "");
}

std::vector<RimeBinding> Bindings(const Node& root, const std::string& source) {
  const auto* list = root.Path("key_binder/bindings");
  std::vector<RimeBinding> result;
  if (list && list->type == YAML_SEQUENCE_START_EVENT)
    for (const auto& item : list->children) {
      auto accept = Scalar(item.Key("accept"));
      if (accept.empty())
        continue;
      std::string action;
      for (auto verb : {"send", "send_sequence", "toggle", "set_option",
                        "unset_option", "select"}) {
        if (auto value = item.Key(verb)) {
          action = std::string(verb) + ": " + Scalar(value);
          break;
        }
      }
      result.push_back({Scalar(item.Key("when")), std::move(accept),
                        std::move(action), source});
    }
  for (auto key :
       {"selector/bindings", "selector/linear/bindings",
        "selector/vertical/bindings", "selector/vertical/linear/bindings"}) {
    const auto* map = root.Path(key);
    if (!map || map->type != YAML_MAPPING_START_EVENT)
      continue;
    for (size_t i = 0; i + 1 < map->children.size(); i += 2) {
      if (map->children[i].value.starts_with("__") ||
          map->children[i + 1].type != YAML_SCALAR_EVENT)
        continue;
      result.push_back(
          {key, map->children[i].value, map->children[i + 1].value, source});
    }
  }
  return result;
}
}  // namespace

void LoadRimeOptions(const Workspace& w,
                     RimeOptions& options,
                     RimeCatalog& catalog) {
  const auto custom = Read(w.user / "default.custom.yaml");
  const auto built = Read(w.user / "build" / "default.yaml");
  const auto shared = Read(w.shared / "default.yaml");
  options = {};
  catalog = {};
  const auto* list = Patch(custom, kSchemas);
  auto requested = Items(list ? list : shared.Root().Path(kSchemas), "schema");
  for (auto& id : Items(Patch(custom, "schema_list/+"), "schema"))
    requested.push_back(std::move(id));
  if (const auto* deployed = built.Root().Path(kSchemas)) {
    auto& enabled = options.enabledSchemas;
    enabled = Items(deployed, "schema");
    // An unavailable scheme can be absent from the deployed list. Keep the
    // configured entry visible so removing it remains an explicit edit.
    for (auto it = requested.rbegin(); it != requested.rend(); ++it) {
      if (HasSchema(w, *it) ||
          std::find(enabled.begin(), enabled.end(), *it) != enabled.end())
        continue;
      auto next = enabled.end();
      for (auto following = requested.rbegin(); following != it; ++following) {
        const auto position =
            std::find(enabled.begin(), enabled.end(), *following);
        if (position != enabled.end())
          next = position;
      }
      enabled.insert(next, *it);
    }
  } else {
    options.enabledSchemas = std::move(requested);
  }
  if (const auto* keys = Patch(custom, kMenuKeys);
      keys && keys->type == YAML_SEQUENCE_START_EVENT)
    options.menuHotkeys = Items(keys);
  catalog.inheritedMenuHotkeys =
      Items(options.menuHotkeys ? shared.Root().Path(kMenuKeys)
                                : Effective(built, shared, kMenuKeys));
  catalog.effectiveMenuHotkeys = Items(Effective(built, shared, kMenuKeys));
  if (!built.Root().Path(kMenuKeys) && options.menuHotkeys)
    catalog.effectiveMenuHotkeys = *options.menuHotkeys;
  options.pageSize = Count(Patch(custom, kPageSize));
  catalog.defaultPageSize =
      Count(Effective(built, shared, kPageSize)).value_or(5);
  if (!built.Root().Path(kPageSize) && options.pageSize)
    catalog.defaultPageSize = *options.pageSize;
  for (size_t i = 0; i < kRimeSwitchKeys.size(); ++i) {
    const auto key = SwitchPath(i);
    catalog.inheritedSwitchKeys[i] =
        Scalar(Patch(custom, key) ? shared.Root().Path(key)
                                  : Effective(built, shared, key.c_str()));
    auto value = Scalar(Patch(custom, key));
    if (!value.empty())
      options.switchKeys[i] = value;
    const auto* effective = built.Root().Path(key);
    catalog.effectiveSwitchKeys[i] =
        effective
            ? Scalar(effective)
            : options.switchKeys[i].value_or(Scalar(shared.Root().Path(key)));
  }

  std::map<std::string, fs::path> sources;
  for (const auto& dir : {w.shared, w.user}) {
    if (!fs::is_directory(dir))
      continue;
    for (const auto& file : fs::directory_iterator(dir)) {
      const auto u8 = file.path().filename().u8string();
      const std::string name(u8.begin(), u8.end());
      constexpr std::string_view suffix = ".schema.yaml";
      if (file.is_regular_file() && name.ends_with(suffix))
        sources[name.substr(0, name.size() - suffix.size())] = file.path();
    }
  }
  for (const auto& id : options.enabledSchemas)
    sources.try_emplace(id);
  for (const auto& [id, path] : sources) {
    const auto source = path.empty() ? Yaml("") : Read(path);
    const auto file = fs::u8path(id + ".schema.yaml");
    const auto deployed =
        HasSchema(w, id) ? Read(w.user / "build" / file) : Yaml("");
    const auto compiled = deployed.Root().type != YAML_NO_EVENT;
    auto name = Scalar(deployed.Root().Path("schema/name"));
    if (name.empty())
      name = Scalar(source.Root().Path("schema/name"));
    auto count =
        compiled ? Count(deployed.Root().Path(kPageSize)) : std::nullopt;
    if (compiled && !count)
      count = catalog.defaultPageSize;
    auto bindingSource = [&](const fs::path& p) {
      const auto u8 = p.filename().u8string();
      return std::string(u8.begin(), u8.end());
    };
    auto bindings = Bindings(source.Root(), bindingSource(path));
    if (compiled) {
      auto rows = Bindings(deployed.Root(), "build/" + id + ".schema.yaml");
      for (auto& row : rows) {
        const auto match = std::find_if(
            bindings.begin(), bindings.end(), [&](const auto& raw) {
              return raw.when == row.when && raw.accept == row.accept &&
                     raw.action == row.action;
            });
        if (match != bindings.end())
          row.source = match->source;
      }
      bindings = std::move(rows);
    }
    catalog.schemas.push_back({id, name.empty() ? id : name, count,
                               std::move(bindings), path.empty()});
    if (compiled) {
      auto& schema = catalog.schemas.back();
      const auto& config = deployed.Root();
      schema.lightScheme = Scalar(config.Path("style/color_scheme"));
      schema.darkScheme = Scalar(config.Path("style/color_scheme_dark"));
      schema.layout = Scalar(config.Path("style/layout/type"));
      if (schema.layout.empty() && config.Path("style/horizontal"))
        schema.layout = Scalar(config.Path("style/horizontal")) == "true"
                            ? "horizontal"
                            : "vertical";
    }
  }
}

void StageRimeOptions(const Workspace& w,
                      const RimeOptions& before,
                      const RimeOptions& after,
                      Yaml& custom) {
  if (before.enabledSchemas != after.enabledSchemas) {
    if (after.enabledSchemas.empty())
      throw std::runtime_error("至少启用一个输入方案。");
    CheckListPatch(custom, kSchemas, true);
    const auto built = Read(w.user / "build" / "default.yaml");
    const auto shared = Read(w.shared / "default.yaml");
    std::map<std::string, const Node*> entries;
    for (const auto* list :
         {shared.Root().Path(kSchemas), built.Root().Path(kSchemas),
          Patch(custom, kSchemas), Patch(custom, "schema_list/+")})
      if (list && list->type == YAML_SEQUENCE_START_EVENT)
        for (const auto& item : list->children)
          entries[Scalar(item.Key("schema"))] = &item;
    std::string list = "[";
    Strings seen;
    for (const auto& id : after.enabledSchemas) {
      if ((!HasSchema(w, id) &&
           std::find(before.enabledSchemas.begin(), before.enabledSchemas.end(),
                     id) == before.enabledSchemas.end()) ||
          std::find(seen.begin(), seen.end(), id) != seen.end())
        throw std::runtime_error("输入方案不存在或重复：" + id);
      if (!seen.empty())
        list += ", ";
      seen.push_back(id);
      const auto entry = entries.find(id);
      list += entry == entries.end() ? "{schema: " + Quote(id) + "}"
                                     : Flow(*entry->second);
    }
    custom.RemovePatch("schema_list/+");
    SetSequence(custom, kSchemas, list + "]");
  }
  if (before.menuHotkeys != after.menuHotkeys) {
    CheckListPatch(custom, kMenuKeys, false);
    if (!after.menuHotkeys) {
      custom.RemovePatch(kMenuKeys);
    } else {
      std::string list = "[";
      Strings seen;
      for (const auto& key : *after.menuHotkeys) {
        if (key.empty() || key.find_first_of(" \t\r\n") != key.npos ||
            std::find(seen.begin(), seen.end(), key) != seen.end())
          throw std::runtime_error("方案菜单快捷键为空、含空白或重复。");
        if (!seen.empty())
          list += ", ";
        seen.push_back(key);
        list += Quote(key);
      }
      SetSequence(custom, kMenuKeys, list + "]");
    }
  }
  for (size_t i = 0; i < kRimeSwitchKeys.size(); ++i) {
    if (before.switchKeys[i] == after.switchKeys[i])
      continue;
    if (after.switchKeys[i])
      custom.SetPatch(SwitchPath(i), Quote(*after.switchKeys[i]));
    else
      custom.RemovePatch(SwitchPath(i));
  }
  if (before.pageSize != after.pageSize) {
    if (!after.pageSize)
      custom.RemovePatch(kPageSize);
    else if (*after.pageSize < 1 || *after.pageSize > 10)
      throw std::runtime_error("候选数必须在 1 到 10 之间。");
    else
      custom.SetPatch(kPageSize, std::to_string(*after.pageSize));
  }
}

void VerifyRimeOptions(const Workspace& w,
                       const RimeOptions& before,
                       const RimeOptions& after) {
  if (before == after)
    return;
  const auto built = Read(w.user / "build" / "default.yaml");
  const auto shared = Read(w.shared / "default.yaml");
  const auto custom = Read(w.user / "default.custom.yaml");
  const auto check = [&](bool ok, const std::string& key) {
    if (!ok)
      throw std::runtime_error("部署后读回不匹配：" + key);
  };
  check(built.Root().type == YAML_MAPPING_START_EVENT, "build/default.yaml");
  const auto verify = [&](const std::string& key, const auto& override,
                          const auto& read) {
    const auto* deployed = built.Root().Path(key);
    const auto* inherited = shared.Root().Path(key);
    check(override ? deployed && read(deployed) == *override
                   : !Patch(custom, key) && read(deployed) == read(inherited),
          key);
  };
  if (before.enabledSchemas != after.enabledSchemas) {
    const auto* deployed = built.Root().Path(kSchemas);
    const auto effective = Items(deployed, "schema");
    auto expected = after.enabledSchemas;
    std::erase_if(expected, [&](const auto& id) {
      return !HasSchema(w, id) && std::find(effective.begin(), effective.end(),
                                            id) == effective.end();
    });
    check(deployed && effective == expected &&
              Items(Patch(custom, kSchemas), "schema") == after.enabledSchemas,
          kSchemas);
  }
  if (before.menuHotkeys != after.menuHotkeys)
    verify(kMenuKeys, after.menuHotkeys,
           [](const Node* node) { return Items(node); });
  if (before.pageSize != after.pageSize)
    verify(kPageSize, after.pageSize,
           [](const Node* node) { return Count(node).value_or(5); });
  for (size_t i = 0; i < kRimeSwitchKeys.size(); ++i)
    if (before.switchKeys[i] != after.switchKeys[i])
      verify(SwitchPath(i), after.switchKeys[i], Scalar);
}
}  // namespace settings
