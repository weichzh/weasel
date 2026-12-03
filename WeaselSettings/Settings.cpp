#include "Settings.h"
#include "PatchYaml.h"
#include "../include/WeaselWorkspace.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <thread>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <sstream>
#include <stdexcept>

namespace settings {
namespace {
constexpr const char* kMain = "wanxiang.custom.yaml";
constexpr const char* kFixed = "weasel_settings_fixed";
constexpr const char* kNames = "weasel_settings_names";
constexpr const char* kMarker = "# WeaselSettings managed word list v1\n";
constexpr std::array kSchemaFiles{
    "wanxiang.custom.yaml", "wanxiang_mixedcode.custom.yaml",
    "wanxiang_reverse.custom.yaml", "wanxiang_abbrev.custom.yaml",
    "wanxiang_phrase.custom.yaml"};

std::optional<std::string> Read(const fs::path& path) {
  if (!fs::exists(path))
    return {};
  if (!fs::is_regular_file(path))
    throw std::runtime_error("不是普通文件：" + Utf8(path.wstring()));
  std::ifstream stream(path, std::ios::binary);
  if (!stream)
    throw std::runtime_error("不能读取：" + Utf8(path.wstring()));
  return std::string(std::istreambuf_iterator<char>(stream), {});
}
std::string Require(const fs::path& path) {
  auto text = Read(path);
  if (!text)
    throw std::runtime_error("找不到：" + Utf8(path.wstring()));
  return std::move(*text);
}
std::string Text(const fs::path& path) {
  return Read(path).value_or("");
}
int Number(std::string_view value, int fallback) {
  int result;
  auto [end, error] =
      std::from_chars(value.data(), value.data() + value.size(), result);
  return error == std::errc{} && end == value.data() + value.size() ? result
                                                                    : fallback;
}
const Node* Patch(const Yaml& doc, std::string_view key) {
  const auto patch = doc.Root().Key("patch");
  return patch ? patch->Path(key) : nullptr;
}

int LayoutOf(std::string_view name) {
  for (int i = 0; i < std::size(kLayouts); ++i)
    if (name == Utf8(kLayouts[i]))
      return i;
  return -1;
}
std::vector<const Node*> LayoutRules(const Yaml& doc,
                                     std::string_view section) {
  auto algebra = Patch(doc, "speller/algebra");
  const auto rules = algebra ? algebra->Key("__patch") : nullptr;
  std::vector<const Node*> result;
  const std::string prefix = "wanxiang_algebra:/" + std::string(section) + "/";
  if (rules && rules->type == YAML_SEQUENCE_START_EVENT)
    for (const auto& rule : rules->children)
      if (rule.value.starts_with(prefix) &&
          LayoutOf(std::string_view(rule.value).substr(prefix.size())) >= 0)
        result.push_back(&rule);
  return result;
}

std::optional<size_t> ContextIndex(const Node* switches) {
  if (switches && switches->type == YAML_SEQUENCE_START_EVENT)
    for (size_t i = 0; i < switches->children.size(); ++i)
      if (Scalar(switches->children[i].Key("name")) == "context_reorder")
        return i;
  return {};
}

std::string ContextKey(size_t index) {
  return "switches/@" + std::to_string(index) + "/reset";
}

struct ContextSetting {
  std::optional<size_t> index;
  bool enabled = false;
};
ContextSetting Context(const Yaml& custom, const Yaml& schema) {
  auto switches = Patch(custom, "switches");
  if (!switches)
    switches = schema.Root().Key("switches");
  auto index = ContextIndex(switches);
  if (!index)
    return {};
  auto reset = Patch(custom, ContextKey(*index));
  if (!reset)
    reset = switches->children[*index].Key("reset");
  return {index, Scalar(reset) == "1"};
}

void SetContext(Yaml& custom, const Yaml& schema, bool enabled) {
  const auto setting = Context(custom, schema);
  if (!setting.index)
    throw std::runtime_error("万象配置没有上下文调频开关。");
  const auto value = enabled ? "1" : "0";
  if (auto switches = Patch(custom, "switches");
      switches && !Patch(custom, ContextKey(*setting.index))) {
    const auto& option = switches->children[*setting.index];
    // Add to an inline sequence map at its own indentation.
    custom.Put(option, "reset", value);
  } else {
    custom.SetPatch(ContextKey(*setting.index), value);
  }
}

bool HasSchema(const Node* list, std::string_view id) {
  return list && list->type == YAML_SEQUENCE_START_EVENT &&
         std::ranges::any_of(list->children, [&](const Node& item) {
           return Scalar(item.Key("schema")) == id;
         });
}

const Node* SchemaList(const Yaml& document) {
  return document.Root().Key("schema_list");
}

bool Enabled(const Yaml& custom, const Yaml& built, const Yaml& shared) {
  if (HasSchema(Patch(custom, "schema_list/+"), "wanxiang"))
    return true;
  if (const auto* list = Patch(custom, "schema_list"))
    return HasSchema(list, "wanxiang");
  if (const auto* list = SchemaList(built))
    return HasSchema(list, "wanxiang");
  return HasSchema(SchemaList(shared), "wanxiang");
}

using SchemaIds = std::vector<std::string>;

bool HasId(const SchemaIds& ids, std::string_view id) {
  return std::ranges::find(ids, id) != ids.end();
}
void AppendIds(SchemaIds& ids, const Node* list) {
  if (!list)
    return;
  if (list->type != YAML_SEQUENCE_START_EVENT)
    throw std::runtime_error("原有方案清单不是列表，不能安全迁移。");
  for (const auto& item : list->children)
    if (auto id = Scalar(item.Key("schema")); !id.empty() && !HasId(ids, id))
      ids.push_back(std::move(id));
}

SchemaIds OriginalIds(const Yaml& custom,
                      const Yaml& built,
                      const Yaml& shared) {
  SchemaIds ids;
  if (auto explicitList = Patch(custom, "schema_list"))
    AppendIds(ids, explicitList);
  else if (auto previous = SchemaList(built))
    AppendIds(ids, previous);
  else
    AppendIds(ids, SchemaList(shared));
  AppendIds(ids, Patch(custom, "schema_list/+"));
  return ids;
}

bool SchemaAvailable(const Workspace& w, const std::string& id) {
  const fs::path resource = Wide(id + ".schema.yaml");
  if (resource != resource.filename() || resource.has_root_path() ||
      id.find_first_of("\\/:") != id.npos)
    throw std::runtime_error("方案标识不能用作文件名：" + id);
  return fs::is_regular_file(w.user / resource) ||
         fs::is_regular_file(w.shared / resource);
}

Migration PlanMigration(const Workspace& w, SchemaIds ids) {
  if (!HasId(ids, "wanxiang"))
    ids.emplace_back("wanxiang");
  Migration plan;
  for (auto& id : ids)
    (SchemaAvailable(w, id) ? plan.kept : plan.missing)
        .push_back(std::move(id));
  return plan;
}

std::string FlowSchemaList(const SchemaIds& ids) {
  std::string list = "[";
  for (const auto& id : ids) {
    if (list.size() != 1)
      list += ", ";
    list += "{schema: " + Quote(id) + "}";
  }
  return list + "]";
}

void Enable(Yaml& custom, const Yaml& shared, const Migration& plan) {
  for (const auto* key : {"schema_list", "schema_list/+"}) {
    for (;;) {
      const auto* list = Patch(custom, key);
      if (!list)
        break;
      const auto item =
          std::ranges::find_if(list->children, [&](const Node& node) {
            return HasId(plan.missing, Scalar(node.Key("schema")));
          });
      if (item == list->children.end())
        break;
      custom.Remove(*list, static_cast<size_t>(item - list->children.begin()));
    }
  }
  if (auto list = Patch(custom, "schema_list")) {
    if (!HasSchema(list, "wanxiang") &&
        !HasSchema(Patch(custom, "schema_list/+"), "wanxiang"))
      custom.Append(*list, "{schema: wanxiang}");
    return;
  }
  SchemaIds fromShared, additions;
  AppendIds(fromShared, SchemaList(shared));
  const auto* append = Patch(custom, "schema_list/+");
  AppendIds(fromShared, append);
  if (fromShared == plan.kept)
    return;
  AppendIds(additions, append);
  SchemaIds base;
  for (const auto& id : plan.kept)
    if (!HasId(additions, id))
      base.push_back(id);
  custom.SetPatch("schema_list", FlowSchemaList(base));
}

std::vector<Word> ReadWords(std::string text,
                            bool fixed,
                            bool import,
                            const Pronunciations* pronunciations = nullptr) {
  if (text.starts_with("\xef\xbb\xbf"))
    text.erase(0, 3);
  Wide(text);  // Reject malformed UTF-8 before modifying the draft.
  if (!import && !text.starts_with(kMarker))
    throw std::runtime_error("同名词库不是设置中心创建的，不能覆盖。");
  std::istringstream stream(text);
  std::string line;
  bool header = false;
  size_t row = 0;
  std::vector<Word> result;
  while (std::getline(stream, line)) {
    ++row;
    if (line.ends_with('\r'))
      line.pop_back();
    if (line == "---" && result.empty()) {
      header = true;
      continue;
    }
    if (line == "..." && header) {
      header = false;
      continue;
    }
    if (header || line.empty() || line.starts_with('#'))
      continue;
    auto first = line.find('\t');
    auto second = first == line.npos ? line.npos : line.find('\t', first + 1);
    if (first == line.npos || second == line.npos)
      throw std::runtime_error("第 " + std::to_string(row) +
                               " 行需要三列：词条、编码、整数权重。");
    Word word{fixed, line.substr(0, first),
              line.substr(first + 1, second - first - 1),
              Number(std::string_view(line).substr(second + 1), -1)};
    try {
      if (pronunciations)
        pronunciations->Resolve(word);
      else
        Validate(word);
    } catch (const std::exception& error) {
      throw std::runtime_error("第 " + std::to_string(row) + " 行：" +
                               error.what());
    }
    result.push_back(std::move(word));
  }
  if (header)
    throw std::runtime_error("词库头缺少结束标记 ...");
  if (import && result.empty())
    throw std::runtime_error("没有可导入的词条。");
  return result;
}

std::vector<Word> Words(const Workspace& w) {
  std::vector<Word> result;
  for (const bool fixed : {true, false}) {
    auto path = w.user / (std::string(fixed ? kFixed : kNames) + ".dict.yaml");
    if (auto text = Read(path))
      for (auto& word : ReadWords(*text, fixed, false))
        result.push_back(std::move(word));
  }
  return result;
}

std::string Dictionary(const Draft& draft,
                       bool fixed,
                       const std::set<std::string>& imports = {}) {
  std::string text =
      std::string(kMarker) + "---\nname: " + (fixed ? kFixed : kNames) +
      "\nversion: '1'\nsort: by_weight\nuse_preset_vocabulary: false\n";
  if (!imports.empty()) {
    text += "import_tables:\n";
    for (const auto& name : imports)
      text += "  - " + Quote(name) + "\n";
  }
  text += "...\n";
  for (const auto& word : draft.words)
    if (word.fixed == fixed)
      text += word.text + "\t" + word.code + "\t" +
              std::to_string(word.weight) + "\n";
  return text;
}

std::string CurrentDictionary(const Yaml& custom,
                              const char* key,
                              const Yaml& schema,
                              const char* baseKey) {
  auto dictionary = Patch(custom, key);
  if (!dictionary)
    dictionary = schema.Root().Path(baseKey);
  auto name = Scalar(dictionary);
  if (name.empty())
    throw std::runtime_error("无法确认原有固定短语词库；未覆盖配置。");
  return name;
}

void AddPack(Yaml& main) {
  for (const auto* key : {"translator/packs", "translator/packs/+"}) {
    if (auto list = Patch(main, key)) {
      if (list->type != YAML_SEQUENCE_START_EVENT)
        throw std::runtime_error("translator/packs 不是列表；未覆盖配置。");
      if (std::ranges::any_of(list->children,
                              [](const Node& n) { return n.value == kNames; }))
        return;
    }
  }
  if (auto direct = Patch(main, "translator/packs"))
    main.Append(*direct, kNames);
  else if (auto add = Patch(main, "translator/packs/+"))
    main.Append(*add, kNames);
  else
    main.SetPatch("translator/packs/+", std::string("[") + kNames + "]");
}

struct Change {
  fs::path path;
  std::optional<std::string> before;
  std::string after;
};

fs::path ConfigFile(fs::path custom) {
  custom.replace_extension();  // foo.custom.yaml -> foo.custom
  custom.replace_extension();  // foo.custom -> foo
  return custom += (custom == L"weasel" || custom == L"default")
                       ? L".yaml"
                       : L".schema.yaml";
}

std::string UnixSecond(fs::file_time_type time) {
  using namespace std::chrono;
  return std::to_string(floor<seconds>(clock_cast<system_clock>(time))
                            .time_since_epoch()
                            .count());
}

std::string SourceStamp(const Yaml& compiled, const fs::path& file) {
  return Scalar(compiled.Root().Path("__build_info/timestamps/" +
                                     Utf8(file.stem().wstring())));
}

bool AppearanceKey(std::string_view key) {
  return key == "style" || key.starts_with("style/") ||
         key == "preset_color_schemes" ||
         key.starts_with("preset_color_schemes/") || key == "weasel_skins" ||
         key.starts_with("weasel_skins/");
}

void VerifyOverrides(const Workspace& w, const Draft& draft) {
  if (draft.overrides.empty())
    return;
  const auto build = w.user / "build";
  std::optional<Yaml> defaults;
  for (const auto& [file, edits] : draft.overrides) {
    const Yaml custom(Text(w.user / file));
    auto config = ConfigFile(file);
    bool active = true;
    if (config != L"weasel.yaml" && config != L"default.yaml") {
      if (!defaults)
        defaults.emplace(Require(build / "default.yaml"));
      active = HasSchema(SchemaList(*defaults),
                         Utf8(config.stem().stem().wstring()));
    }
    const Yaml compiled(active ? Require(build / config) : "");
    for (const auto& [key, value] : edits) {
      const auto* local = Patch(custom, key);
      const auto* effective = compiled.Root().Path(key);
      const auto matches = [&](const Node* node) {
        return node && node->type == YAML_SCALAR_EVENT && node->value == *value;
      };
      // An inactive schema has no current compiled output. For inheritance
      // the compiler resolves includes and schema defaults, not this editor.
      bool ok =
          value ? matches(local) && (!active || matches(effective)) : !local;
      if (!value && active && fs::exists(w.user / file)) {
        const auto stamp = SourceStamp(compiled, file);
        if (!stamp.empty() &&
            stamp != UnixSecond(fs::last_write_time(w.user / file)))
          ok = false;
      }
      if (!ok)
        throw std::runtime_error("部署后读回不匹配：" + Utf8(file.wstring()) +
                                 " · " + key);
    }
  }
}

class PendingChanges {
 public:
  const std::optional<std::string>& Source(const fs::path& path) {
    auto existing = sources_.find(path);
    if (existing != sources_.end())
      return existing->second;
    return sources_.emplace(path, Read(path)).first->second;
  }
  std::string Text(const fs::path& path) { return Source(path).value_or(""); }
  std::string StagedText(const fs::path& path) {
    for (const auto& change : changes)
      if (change.path == path)
        return change.after;
    return Text(path);
  }
  void VerifySource(const fs::path& path) {
    const auto change = std::ranges::find(changes, path, &Change::path);
    const auto actual = Read(path);
    if (change == changes.end() ? actual != Source(path)
                                : actual != change->after)
      throw std::runtime_error("部署期间文件又被修改，请重试：" +
                               Utf8(path.filename().wstring()));
  }
  void Stage(const fs::path& path, std::string after) {
    const auto& before = Source(path);
    auto existing = std::ranges::find(changes, path, &Change::path);
    if (before == after) {
      if (existing != changes.end())
        changes.erase(existing);
    } else if (existing != changes.end())
      existing->after = std::move(after);
    else
      changes.push_back({path, before, std::move(after)});
  }

  std::vector<Change> changes;

 private:
  std::map<fs::path, std::optional<std::string>> sources_;
};

void WaitForNewTimestamp(const fs::path& path) {
  // librime stores input mtimes in whole seconds. A second edit within the
  // same tick would otherwise leave a valid-looking but stale build cache.
  using namespace std::chrono;
  if (fs::is_regular_file(path)) {
    const auto now = fs::file_time_type::clock::now();
    const auto tick = floor<seconds>(fs::last_write_time(path));
    if (tick == floor<seconds>(now))
      std::this_thread::sleep_for(tick + seconds(1) - now);
  }
}

void WriteAtomic(const fs::path& path,
                 const std::string& text,
                 const std::optional<std::string>& expected,
                 bool invalidateCachedConfig) {
  if (invalidateCachedConfig)
    WaitForNewTimestamp(path);
  wchar_t temporary[MAX_PATH];
  if (!GetTempFileNameW(path.parent_path().c_str(), L"wst", 0, temporary))
    throw std::runtime_error("不能在设置目录创建临时文件：" +
                             Utf8(path.wstring()));
  std::ofstream stream(fs::path(temporary), std::ios::binary | std::ios::trunc);
  stream.write(text.data(), static_cast<std::streamsize>(text.size()));
  stream.close();
  try {
    if (Read(path) != expected)
      throw std::runtime_error("配置在应用期间被其他程序修改：" +
                               Utf8(path.filename().wstring()));
  } catch (...) {
    DeleteFileW(temporary);
    throw;
  }
  if (!stream || !MoveFileExW(temporary, path.c_str(),
                              (expected ? MOVEFILE_REPLACE_EXISTING : 0) |
                                  MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(temporary);
    throw std::runtime_error("不能写入：" + Utf8(path.wstring()));
  }
}

std::wstring QuoteArgument(const fs::path& path) {
  auto value = path.wstring();
  const auto last = value.find_last_not_of(L'\\');
  if (last != value.npos)
    value.append(value.size() - last - 1, L'\\');
  return L"\"" + value + L"\"";
}

DWORD Deploy(const Workspace& w, bool appearanceOnly) {
  std::wstring command = QuoteArgument(w.deployer);
  if (w.isolated) {
    command += appearanceOnly ? L" /appearance-to " : L" /deploy-to ";
    command += QuoteArgument(w.shared) + L" " + QuoteArgument(w.user);
  } else {
    command += appearanceOnly ? L" /appearance" : L" /deploy";
  }
  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(w.deployer.c_str(), command.data(), nullptr, nullptr,
                      FALSE, CREATE_NO_WINDOW, nullptr,
                      w.deployer.parent_path().c_str(), &startup, &process))
    throw std::runtime_error("无法启动同目录的 WeaselDeployer.exe（Windows " +
                             std::to_string(GetLastError()) + "）。");
  CloseHandle(process.hThread);
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hProcess);
  return code;
}

std::wstring DeployError(DWORD code) {
  switch (code) {
    case 1:
      return L"部署器忙或无法访问工作区。请等待其他部署结束，再应用。";
    case 2:
      return L"部署器拒绝了工作区参数，请检查共享与用户目录。";
    case 3:
      return L"输入方案编译失败。请检查部署日志和方案配置，再应用。";
    case 4:
      return L"未能应用外观配置。请检查部署日志和 weasel.custom.yaml，再应用。";
    case 5:
      return L"未能确认输入法服务状态。请检查服务是否正常运行，再应用。";
    case 6:
      return L"新外观已发布，但运行中的服务未确认刷新。请检查服务版本后再应用。";
    default:
      return L"部署器异常退出（" + std::to_wstring(code) + L"）。";
  }
}

std::wstring SaveAndDeploy(const Workspace& w,
                           const std::vector<Change>& changes,
                           const std::vector<fs::path>& externalFiles,
                           bool appearanceOnly,
                           const std::function<void()>& verify) {
  size_t written = 0;
  bool appearancePublished = false;
  std::wstring failure;
  try {
    fs::create_directories(w.user);
    // A text editor may have saved in the same second as the preceding
    // compile. Invalidate only a matching cached timestamp, without rewriting
    // (or rolling back) any external content.
    for (const auto& file : externalFiles) {
      const auto path = w.user / file;
      if (appearanceOnly || !fs::exists(path) ||
          std::ranges::find(changes, path, &Change::path) != changes.end())
        continue;
      Yaml cached(Text(w.user / "build" / ConfigFile(file)));
      const auto mtime = fs::last_write_time(path);
      if (SourceStamp(cached, file) == UnixSecond(mtime)) {
        WaitForNewTimestamp(path);
        fs::last_write_time(path, fs::file_time_type::clock::now());
      }
    }
    for (const auto& change : changes) {
      // Appearance always compiles into an empty staging directory.
      WriteAtomic(change.path, change.after, change.before, !appearanceOnly);
      ++written;
    }
    const auto code = Deploy(w, appearanceOnly);
    appearancePublished = appearanceOnly && (code == 0 || code == 6);
    if (code == 0) {
      try {
        verify();
        return {};
      } catch (const std::exception& error) {
        failure = ErrorText(error) +
                  L"\n将还原本次源配置。部署器已经运行，当前编译缓存未回退，请"
                  L"修正后重试。";
      }
    } else {
      failure = DeployError(code);
      if (code >= 3 && code <= 6)
        failure += L"\n本次源设置将还原。";
    }
  } catch (const std::exception& error) {
    failure = ErrorText(error);
  }
  while (written) {
    const auto& change = changes[--written];
    try {
      if (Read(change.path) != std::optional(change.after))
        throw std::runtime_error("concurrent edit");
      if (change.before)
        WriteAtomic(change.path, *change.before, change.after,
                    !appearanceOnly || appearancePublished);
      else if (!DeleteFileW(change.path.c_str()))
        throw std::runtime_error("rollback delete failed");
    } catch (...) {
      failure += L"\n未能还原：" + change.path.wstring();
    }
  }
  return failure;
}
}  // namespace

std::string Utf8(const std::wstring& value) {
  if (value.empty())
    return {};
  const int size = WideCharToMultiByte(
      CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
      static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
  if (size == 0)
    throw std::runtime_error("包含无效的 Unicode 字符。");
  std::string result(size, '\0');
  WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                      static_cast<int>(value.size()), result.data(), size,
                      nullptr, nullptr);
  return result;
}
std::wstring Wide(const std::string& value) {
  if (value.empty())
    return {};
  const int size =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                          static_cast<int>(value.size()), nullptr, 0);
  if (size == 0)
    throw std::runtime_error("文件不是有效的 UTF-8。");
  std::wstring result(size, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                      static_cast<int>(value.size()), result.data(), size);
  return result;
}

std::wstring ErrorText(const std::exception& error) {
  const std::string message = error.what();
  try {
    return Wide(message);
  } catch (const std::runtime_error&) {
    const int length =
        MultiByteToWideChar(CP_ACP, 0, message.data(),
                            static_cast<int>(message.size()), nullptr, 0);
    if (!length)
      return L"无法读取 Windows 错误详情。";
    std::wstring result(length, L'\0');
    MultiByteToWideChar(CP_ACP, 0, message.data(),
                        static_cast<int>(message.size()), result.data(),
                        length);
    return result;
  }
}

fs::path LiveUserDirectory() {
  wchar_t path[MAX_PATH]{};
  DWORD bytes = sizeof(path);
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Rime\\Weasel", L"RimeUserDir",
                   RRF_RT_REG_SZ, nullptr, path, &bytes) == ERROR_SUCCESS &&
      path[0])
    return path;
  if (const auto size =
          ExpandEnvironmentStringsW(L"%AppData%\\Rime", path, MAX_PATH);
      size && size <= MAX_PATH)
    return path;
  throw std::runtime_error("无法读取小狼毫用户目录。");
}

void CheckWorkspace(const Workspace& w) {
  if (!fs::is_regular_file(w.shared / "default.yaml") ||
      !fs::is_regular_file(w.shared / "weasel.yaml"))
    throw std::runtime_error("共享目录缺少 Rime 或小狼毫配置：" +
                             Utf8(w.shared.wstring()));
  const auto user = fs::weakly_canonical(w.user);
  const auto shared = fs::canonical(w.shared);
  if (weasel::PathContains(user, shared) || weasel::PathContains(shared, user))
    throw std::runtime_error("共享目录与用户目录不得重叠。");
  if (w.isolated &&
      !weasel::IsDetachedUserDirectory(w.user, shared, LiveUserDirectory()))
    throw std::runtime_error(
        "隔离工作区不得与真实用户目录重叠，也不能通过链接写入其他位置。");
}

Migration InspectMigration(const Workspace& w) {
  Yaml custom(Text(w.user / "default.custom.yaml"));
  Yaml built(Text(w.user / "build" / "default.yaml"));
  Yaml defaults(Require(w.shared / "default.yaml"));
  return PlanMigration(w, OriginalIds(custom, built, defaults));
}

Profile Load(const Workspace& w) {
  Profile profile;
  auto& draft = profile.draft;
  profile.hasWanxiang = fs::is_regular_file(w.shared / "wanxiang.schema.yaml");
  for (const auto* name : {"default.custom.yaml", "weasel.custom.yaml"})
    profile.customSources.emplace(name, Read(w.user / name));
  if (profile.hasWanxiang) {
    profile.customSources.emplace(kMain, Read(w.user / kMain));
    Yaml main(profile.customSources.at(kMain).value_or(""));
    auto rules = LayoutRules(main, "base");
    if (!rules.empty())
      draft.layout = LayoutOf(rules.front()->value.substr(
          std::string("wanxiang_algebra:/base/").size()));
    Yaml schema(Require(w.shared / "wanxiang.schema.yaml"));
    draft.context = Context(main, schema).enabled;
    Yaml custom(profile.customSources.at("default.custom.yaml").value_or(""));
    Yaml built(Text(w.user / "build" / "default.yaml"));
    Yaml defaults(Require(w.shared / "default.yaml"));
    profile.enabled =
        Enabled(custom, built, defaults) &&
        HasSchema(SchemaList(built), "wanxiang") &&
        fs::is_regular_file(w.user / "build" / "wanxiang.schema.yaml");
    draft.words = Words(w);
  }
  Yaml style(profile.customSources.at("weasel.custom.yaml").value_or(""));
  Yaml builtStyle(Text(w.user / "build" / "weasel.yaml"));
  Yaml personal(Text(w.shared / "personal-style.yaml"));
  Yaml frontend(Require(w.shared / "weasel.yaml"));
  auto get = [&](const char* key) {
    if (auto node = Patch(style, key))
      return Scalar(node);
    if (auto node = builtStyle.Root().Path(key))
      return Scalar(node);
    if (const auto* defaults = personal.Root().Key("defaults"))
      if (auto node = defaults->Path(key))
        return Scalar(node);
    return Scalar(frontend.Root().Path(key));
  };
  auto& appearance = draft.appearance;
  appearance.light = get("style/color_scheme");
  appearance.dark = get("style/color_scheme_dark");
  appearance.library = LoadSkins(w, profile.styleDefaults);
  appearance.points = Number(get("style/font_point"), 14);
  appearance.spacing = Number(get("style/layout/candidate_spacing"), 14);
  appearance.arrangement = get("style/layout/type");
  const bool verticalText = get("style/vertical_text") == "true" ||
                            get("style/text_orientation") == "vertical";
  const bool fullscreen = get("style/fullscreen") == "true";
  if (appearance.arrangement.empty()) {
    appearance.arrangement = verticalText ? "vertical_text"
                             : get("style/horizontal") == "true" ? "horizontal"
                                                                 : "vertical";
    if (fullscreen)
      appearance.arrangement += "+fullscreen";
  } else if (fullscreen && verticalText) {
    appearance.arrangement = "vertical_text+fullscreen";
  }
  appearance.inlinePreedit = get("style/inline_preedit") == "true";
  appearance.pagingOnScroll = get("style/paging_on_scroll") == "true";
  appearance.autoReverse = get("style/vertical_auto_reverse") == "true";
  LoadRimeOptions(w, draft.rime, profile.catalog);
  for (const auto& [file, snapshot] : profile.customSources)
    if (Read(w.user / file) != snapshot)
      throw std::runtime_error("读取期间文件被修改，请重新加载：" +
                               Utf8(file.wstring()));
  for (const auto& schema : profile.catalog.schemas) {
    if (schema.missingSource)
      continue;
    auto file = fs::u8path(schema.id + ".custom.yaml");
    if (!profile.customSources.contains(file))
      profile.customSources.emplace(file, Read(w.user / file));
  }
  return profile;
}

void Validate(const Word& word) {
  const auto text = Wide(word.text);
  if (text.empty() || text.size() > 256 || text.front() == L'#' ||
      text.front() == L' ' || text.back() == L' ' ||
      std::ranges::any_of(text, [](wchar_t c) { return c < 32 || c == 127; }))
    throw std::runtime_error(
        "词条须为 1–256 个字符，不含制表符、换行、首尾空格，且不能以 # 开头。");
  const auto code = Wide(word.code);
  const auto valid = [&word](wchar_t c) {
    if (c >= L'a' && c <= L'z')
      return true;
    return word.fixed ? c == L';'
                      : c == L' ' ||
                            std::wstring_view(L"āáǎàēéěèêīíǐìōóǒòūúǔùüǖǘǚǜńňǹḿ")
                                    .find(c) != std::wstring_view::npos ||
                            (c >= 0x0300 && c <= 0x036f);
  };
  if (code.empty() || code.size() > 160 || code.front() == L' ' ||
      code.back() == L' ' || code.find(L"  ") != code.npos ||
      !std::ranges::all_of(code, valid))
    throw std::runtime_error(
        word.fixed ? "固定短语编码只接受小写字母和分号。"
                   : "请输入小写全拼，可带声调，音节以单空格分隔。");
  if (word.weight < 1 || word.weight > 9999999)
    throw std::runtime_error("权重必须为 1–9999999 的整数。");
}

namespace {
std::string PlainSyllable(const std::string& syllable) {
  constexpr std::wstring_view groups[] = {L"aāáǎà", L"eēéěèê", L"iīíǐì",
                                          L"oōóǒò", L"uūúǔù",  L"vüǖǘǚǜ",
                                          L"nńňǹ",  L"mḿ"};
  std::string result;
  for (auto ch : Wide(syllable)) {
    if (ch >= L'a' && ch <= L'z') {
      result += static_cast<char>(ch);
    } else if (ch >= 0x0300 && ch <= 0x036f) {
      // A few syllables in the Base vocabulary use combining tone marks.
      continue;
    } else {
      const auto group = std::ranges::find_if(
          groups, [ch](auto g) { return g.find(ch) != g.npos; });
      if (group == std::end(groups))
        return {};
      result += static_cast<char>(group->front());
    }
  }
  return result;
}
}  // namespace

Pronunciations::Pronunciations(const fs::path& shared) {
  std::istringstream input(Require(shared / "dicts" / "zi.dict.yaml"));
  std::string row;
  auto record = [](Reading& entry, const std::string& syllable, int weight) {
    if (entry.code.empty() || weight > entry.weight)
      entry = {syllable, weight};
  };
  while (std::getline(input, row)) {
    if (row == "..." || row == "...\r")
      break;
  }
  while (std::getline(input, row)) {
    if (row.ends_with('\r'))
      row.pop_back();
    if (row.empty() || row[0] == '#')
      continue;
    const auto first = row.find('\t');
    const auto second =
        first == row.npos ? row.npos : row.find('\t', first + 1);
    if (second == row.npos)
      continue;
    const auto syllable = row.substr(first + 1, second - first - 1);
    const auto plain = PlainSyllable(syllable);
    if (plain.empty())
      continue;
    syllables_.insert(syllable);
    const int weight = Number(std::string_view(row).substr(second + 1), 0);
    record(byCharacter_[row.substr(0, first) + " " + plain], syllable, weight);
    record(bySound_[plain], syllable, weight);
  }
  if (syllables_.empty())
    throw std::runtime_error("共享目录缺少可用的万象读音表。");
}

void Pronunciations::Resolve(Word& word) const {
  Validate(word);
  if (word.fixed)
    return;
  std::vector<std::string> characters;
  for (size_t pos = 0; pos < word.text.size();) {
    auto end = pos + 1;
    while (end < word.text.size() &&
           (static_cast<unsigned char>(word.text[end]) & 0xc0) == 0x80)
      ++end;
    characters.push_back(word.text.substr(pos, end - pos));
    pos = end;
  }
  auto hasCharacterAlignment =
      characters.size() ==
      1 + static_cast<size_t>(std::ranges::count(word.code, ' '));
  std::istringstream input(word.code);
  std::string syllable, resolved;
  size_t index = 0;
  while (input >> syllable) {
    const auto plain = PlainSyllable(syllable);
    const auto fallback = bySound_.find(plain);
    if (fallback == bySound_.end())
      throw std::runtime_error("万象词库不认识音节：" + syllable);
    if (syllable == plain) {
      const auto exact =
          hasCharacterAlignment
              ? byCharacter_.find(characters[index] + " " + plain)
              : byCharacter_.end();
      if (exact != byCharacter_.end())
        syllable = exact->second.code;
      else if (!syllables_.contains(syllable))
        syllable = fallback->second.code;
    } else if (!syllables_.contains(syllable)) {
      throw std::runtime_error("万象词库没有这个带调音节：" + syllable);
    }
    if (!resolved.empty())
      resolved += ' ';
    resolved += syllable;
    ++index;
  }
  word.code = std::move(resolved);
}

std::vector<Word> Import(const fs::path& path,
                         bool fixed,
                         const Pronunciations& pronunciations) {
  const auto name = path.filename().wstring();
  if (name.size() >= 10 &&
      _wcsicmp(name.c_str() + name.size() - 10, L".dict.yaml") == 0) {
    auto file = Require(path);
    if (file.starts_with("\xef\xbb\xbf"))
      file.erase(0, 3);
    std::istringstream lines(file);
    std::string header, line;
    bool started = false, closed = false;
    while (std::getline(lines, line)) {
      if (line.ends_with('\r'))
        line.pop_back();
      if (!started && (line.empty() || line.starts_with('#')))
        continue;
      if (!started && line != "---")
        break;
      started = true;
      if (line == "...") {
        closed = true;
        break;
      }
      header += line + "\n";
    }
    if (!closed)
      throw std::runtime_error("Rime 词表需要以 --- 和 ... 包住 YAML 头。");
    Yaml config(std::move(header));
    if (Scalar(config.Root().Key("name")).empty())
      throw std::runtime_error("Rime 词表头缺少 name。");
    if (auto columns = config.Root().Key("columns")) {
      if (columns->type != YAML_SEQUENCE_START_EVENT ||
          columns->children.size() != 3 ||
          Scalar(&columns->children[0]) != "text" ||
          Scalar(&columns->children[1]) != "code" ||
          Scalar(&columns->children[2]) != "weight")
        throw std::runtime_error("词表列顺序必须是 text、code、weight。");
    }
    return ReadWords(std::move(file), fixed, true, &pronunciations);
  }
  if (name.size() < 4 || _wcsicmp(name.c_str() + name.size() - 4, L".tsv") != 0)
    throw std::runtime_error("请选择 .tsv 或 .dict.yaml 词表。");
  return ReadWords(Require(path), fixed, true, &pronunciations);
}
void MergeWord(std::vector<Word>& words, Word word) {
  auto match = std::ranges::find_if(words, [&](const Word& existing) {
    return existing.fixed == word.fixed && existing.text == word.text &&
           existing.code == word.code;
  });
  if (match == words.end()) {
    auto position =
        word.fixed ? std::ranges::find_if(
                         words, [](const Word& item) { return !item.fixed; })
                   : words.end();
    words.insert(position, std::move(word));
  } else
    match->weight = word.weight;
}

StylePatch AppearancePatch(const Appearance& draft,
                           const Appearance& original) {
  StylePatch result;
  AppendSkinPatch(original.library, draft.library, result);
  if (draft.light != original.light)
    result.emplace_back("style/color_scheme", draft.light);
  if (draft.dark != original.dark)
    result.emplace_back("style/color_scheme_dark", draft.dark);
  if (draft.arrangement != original.arrangement) {
    result.emplace_back("style/layout/type", draft.arrangement);
    if (original.arrangement == "vertical_text+fullscreen" &&
        draft.arrangement != original.arrangement)
      result.emplace_back("style/fullscreen", "false");
  }
  const auto flag = [&](const char* key, bool oldValue, bool newValue) {
    if (newValue != oldValue)
      result.emplace_back(key, newValue ? "true" : "false");
  };
  flag("style/inline_preedit", original.inlinePreedit, draft.inlinePreedit);
  flag("style/paging_on_scroll", original.pagingOnScroll, draft.pagingOnScroll);
  flag("style/vertical_auto_reverse", original.autoReverse, draft.autoReverse);
  if (draft.points != original.points)
    result.emplace_back("style/font_point", std::to_string(draft.points));
  if (draft.spacing != original.spacing)
    result.emplace_back("style/layout/candidate_spacing",
                        std::to_string(draft.spacing));
  return result;
}

std::wstring Apply(const Workspace& w,
                   const Profile& original,
                   const Draft& draft,
                   const std::optional<Migration>& confirmed) {
  try {
    CheckWorkspace(w);
    if (!fs::is_regular_file(w.deployer))
      return L"找不到同目录的 WeaselDeployer.exe。请恢复部署器后再应用。";
    // Separate workspaces can deploy independently. Normalize the path before
    // deriving the same mutex name in both the Win32 and x64 builds.
    auto pathKey = fs::weakly_canonical(w.user).wstring();
    CharLowerBuffW(pathKey.data(), static_cast<DWORD>(pathKey.size()));
    unsigned long long lockKey = 14695981039346656037ULL;
    for (const auto unit : pathKey)
      lockKey = (lockKey ^ unit) * 1099511628211ULL;
    const auto lockName = L"WeaselSettingsApply." + std::to_wstring(lockKey);
    const auto mutexDeleter = [](void* mutex) { CloseHandle(mutex); };
    std::unique_ptr<void, decltype(mutexDeleter)> processLock(
        CreateMutexW(nullptr, TRUE, lockName.c_str()), mutexDeleter);
    if (!processLock || GetLastError() == ERROR_ALREADY_EXISTS)
      return L"另一窗口正在应用同一工作区，请稍候再试。";
    if (draft.words != original.draft.words && Words(w) != original.draft.words)
      return L"个人词表已在另一处修改。请重新打开设置中心后再合并。";
    PendingChanges pending;
    const bool configureWanxiang = confirmed.has_value() ||
                                   draft.layout != original.draft.layout ||
                                   draft.context != original.draft.context ||
                                   draft.words != original.draft.words;
    const auto stylePatch =
        AppearancePatch(draft.appearance, original.draft.appearance);
    std::map<fs::path, std::vector<std::string>> affected;
    bool hasAppearance = !stylePatch.empty();
    bool fullDeploy = configureWanxiang || draft.rime != original.draft.rime;
    for (const auto& [key, value] : stylePatch)
      affected["weasel.custom.yaml"].push_back(key);
    const auto& previousRime = original.draft.rime;
    auto& global = affected["default.custom.yaml"];
    if (configureWanxiang ||
        previousRime.enabledSchemas != draft.rime.enabledSchemas)
      global.emplace_back("schema_list");
    if (previousRime.pageSize != draft.rime.pageSize)
      global.emplace_back("menu/page_size");
    if (previousRime.menuHotkeys != draft.rime.menuHotkeys)
      global.emplace_back("switcher/hotkeys");
    for (size_t i = 0; i < kRimeSwitchKeys.size(); ++i)
      if (previousRime.switchKeys[i] != draft.rime.switchKeys[i])
        global.emplace_back(std::string("ascii_composer/switch_key/") +
                            kRimeSwitchKeys[i]);
    auto wordsChanged = [&](bool fixed) {
      const auto group = std::views::filter(
          [fixed](const Word& word) { return word.fixed == fixed; });
      return !std::ranges::equal(draft.words | group,
                                 original.draft.words | group);
    };
    const bool setLayout =
        configureWanxiang &&
        (draft.layout != original.draft.layout || !original.enabled);
    const bool setContext =
        configureWanxiang && (draft.context != original.draft.context ||
                              original.draft.layout < 0 || !original.enabled);
    if (setLayout)
      for (size_t i = 0; i < 3; ++i)
        affected[kSchemaFiles[i]].push_back("speller/algebra");
    if (setContext)
      affected[kMain].push_back("switches");
    if (wordsChanged(true)) {
      affected[kMain].push_back("custom_phrase/dictionary");
      affected["wanxiang_phrase.custom.yaml"].push_back(
          "translator/dictionary");
    }
    if (wordsChanged(false))
      affected[kMain].push_back("translator/packs");
    for (const auto& [file, edits] : draft.overrides) {
      if (!original.customSources.contains(file) || file != file.filename())
        throw std::runtime_error("配置文件不属于当前工作区。");
      for (const auto& [key, value] : edits) {
        affected[file].push_back(key);
        if (file == L"weasel.custom.yaml" && AppearanceKey(key))
          hasAppearance = true;
        else
          fullDeploy = true;
      }
    }
    std::vector<fs::path> external;
    for (const auto& [file, before] : original.customSources) {
      const auto& current = pending.Source(w.user / file);
      if (current == before)
        continue;
      external.push_back(file);
      const Yaml latest(current.value_or(""));
      const Yaml previous(before.value_or(""));
      if (file == L"weasel.custom.yaml" &&
          previous.SamePatchEntries(
              latest, [](std::string_view key) { return !AppearanceKey(key); }))
        hasAppearance = true;
      else
        fullDeploy = true;
      if (auto it = affected.find(file);
          it != affected.end() && !it->second.empty()) {
        for (const auto& key : it->second)
          if ((before && !current) || !previous.CanReplay(latest, key)) {
            const auto generic = draft.overrides.find(file);
            return L"文件已在窗口外修改：" + file.wstring() + L" · " +
                   Wide(key) +
                   (generic != draft.overrides.end() &&
                            generic->second.contains(key)
                        ? L"。可选择「放弃该项草稿」保留文件中的设置，或对照文"
                          L"件"
                          L"处理冲突后重试。其他草稿仍保留。"
                        : L"。请撤销该项设置以保留文件中的修改，或对照文件处理"
                          L"冲突后重试。");
          }
      }
    }
    Migration migration;
    Yaml selection(pending.Text(w.user / "default.custom.yaml"));
    if (configureWanxiang) {
      Yaml main(pending.Text(w.user / kMain));
      Yaml phrase(pending.Text(w.user / "wanxiang_phrase.custom.yaml"));
      Yaml schema(Require(w.shared / "wanxiang.schema.yaml"));
      Yaml phraseSchema(Require(w.shared / "wanxiang_phrase.schema.yaml"));

      if (draft.layout < 0 || draft.layout >= std::size(kLayouts))
        return L"请先选择实际使用的输入键位。";
      if (setLayout) {
        const auto layout = Utf8(kLayouts[draft.layout]);
        Yaml algebra(Require(w.shared / "wanxiang_algebra.yaml"));
        for (size_t i = 0; i < kSchemaFiles.size(); ++i) {
          const auto* name = kSchemaFiles[i];
          auto source = pending.Source(w.user / name);
          if (!source)
            source = Read(w.user / "custom" / name);
          Yaml doc(source ? std::move(*source)
                          : Require(w.shared / "custom" / name));
          const char* section = i == 0   ? "base"
                                : i == 1 ? "mixed"
                                : i == 2 ? "reverse"
                                         : nullptr;
          if (section) {
            const auto* group = algebra.Root().Key(section);
            if (!group || (i == 0 && !group->Key(layout)))
              throw std::runtime_error("共享资源不包含所选键位。");
            // The upstream mixed-code table doesn't define every Base layout.
            // Keep its mixed-code behavior with its native full-pinyin branch.
            const auto rule = std::string("wanxiang_algebra:/") + section +
                              "/" + (group->Key(layout) ? layout : "全拼");
            const auto rules = LayoutRules(doc, section);
            if (rules.empty() && i == 0) {
              if (auto existing = Patch(doc, "speller/algebra")) {
                const auto* list = existing->Key("__patch");
                if (!list)
                  throw std::runtime_error(
                      "主方案已有非万象模板的拼写规则，未覆盖原规则。");
                doc.Prepend(*list, Quote(rule));
              } else {
                doc.SetPatch("speller/algebra",
                             "{__patch: [" + Quote(rule) +
                                 ", 'wanxiang_algebra:/26jian']}");
              }
            } else {
              for (size_t remaining = rules.size(); remaining > 0;
                   --remaining) {
                const auto updated = LayoutRules(doc, section);
                if (updated[remaining - 1]->value != rule)
                  doc.Replace(*updated[remaining - 1], Quote(rule));
              }
            }
          }
          if (i == 0)
            main = std::move(doc);
          else if (i == 4)
            phrase = std::move(doc);
          else
            pending.Stage(w.user / name, doc.Text());
        }
      }
      Yaml built(Text(w.user / "build" / "default.yaml"));
      Yaml defaults(Require(w.shared / "default.yaml"));
      const auto previous = OriginalIds(selection, built, defaults);
      migration = PlanMigration(w, previous);
      if (!migration.missing.empty()) {
        if (!confirmed || *confirmed != migration)
          return L"旧方案清单已变化或尚未确认。请在应用前查看并确认迁移。";
        const auto selectionPath = w.user / "default.custom.yaml";
        for (unsigned i = 1;; ++i) {
          const auto suffix = ".weasel-settings-" + std::to_string(i) + ".bak";
          const auto listBackup = w.user / ("schema-list" + suffix + ".yaml");
          const auto fileBackup = w.user / ("default.custom.yaml" + suffix);
          if (pending.Source(listBackup) || pending.Source(fileBackup))
            continue;
          pending.Stage(listBackup,
                        "schema_list: " + FlowSchemaList(previous) + "\n");
          if (const auto& source = pending.Source(selectionPath))
            pending.Stage(fileBackup, *source);
          break;
        }
      }
      if (original.draft.rime.enabledSchemas == draft.rime.enabledSchemas)
        Enable(selection, defaults, migration);
      else if (!HasId(draft.rime.enabledSchemas, "wanxiang"))
        return L"正在修改万象配置。请在方案列表中启用万象，或撤销万象更改。";

      if (setContext)
        SetContext(main, schema, draft.context);

      for (bool fixed : {true, false}) {
        if (!wordsChanged(fixed))
          continue;
        auto path =
            w.user / (std::string(fixed ? kFixed : kNames) + ".dict.yaml");
        if (fixed) {
          std::set<std::string> imports{"custom_phrase"};
          if (const auto& saved = pending.Source(path)) {
            const auto end = saved->find("\n...\n");
            if (end == saved->npos)
              throw std::runtime_error("个人固定短语词库头损坏。");
            Yaml header(saved->substr(0, end));
            if (const auto tables = header.Root().Key("import_tables"))
              for (const auto& entry : tables->children)
                imports.insert(entry.value);
          }
          imports.insert(CurrentDictionary(main, "custom_phrase/dictionary",
                                           schema, "custom_phrase/dictionary"));
          imports.insert(CurrentDictionary(phrase, "translator/dictionary",
                                           phraseSchema,
                                           "translator/dictionary"));
          imports.erase(kFixed);
          main.SetPatch("custom_phrase/dictionary", kFixed);
          phrase.SetPatch("translator/dictionary", kFixed);
          pending.Stage(path, Dictionary(draft, true, imports));
        } else {
          AddPack(main);
          pending.Stage(path, Dictionary(draft, false));
        }
      }

      if (!main.Text().empty())
        pending.Stage(w.user / kMain, main.Text());
      if (!phrase.Text().empty())
        pending.Stage(w.user / "wanxiang_phrase.custom.yaml", phrase.Text());
    }
    StageRimeOptions(w, original.draft.rime, draft.rime, selection);
    if (!selection.Text().empty())
      pending.Stage(w.user / "default.custom.yaml", selection.Text());
    if (!stylePatch.empty()) {
      Yaml style(pending.Text(w.user / "weasel.custom.yaml"));
      for (const auto& [key, value] : stylePatch)
        style.SetPatch(key, Quote(value));
      pending.Stage(w.user / "weasel.custom.yaml", style.Text());
    }
    for (const auto& [file, edits] : draft.overrides) {
      const auto path = w.user / file;
      const auto staged = pending.StagedText(path);
      Yaml doc(staged);
      if (const auto previous = pending.Text(path); previous != staged) {
        const Yaml unedited(previous);
        for (const auto& [key, value] : edits) {
          const auto* local = Patch(doc, key);
          if (!unedited.CanReplay(doc, key) &&
              (value ? !local || local->type != YAML_SCALAR_EVENT ||
                           local->value != *value
                     : local != nullptr))
            throw std::runtime_error("此设置与专用设置页的修改冲突：" + key);
        }
      }
      for (const auto& [key, value] : edits) {
        if (value)
          doc.SetPatch(key, Quote(*value));
        else
          doc.RemovePatch(key, true);
      }
      if (doc.Text() != staged)
        pending.Stage(path, doc.Text());
    }
    const bool appearanceOnly = hasAppearance && !fullDeploy;
    return SaveAndDeploy(w, pending.changes, external, appearanceOnly, [&] {
      for (const auto& [file, before] : original.customSources)
        pending.VerifySource(w.user / file);
      VerifyRimeOptions(w, original.draft.rime, draft.rime);
      VerifyOverrides(w, draft);
      const auto compiled = w.user / "build";
      if (configureWanxiang) {
        Yaml defaultConfig(Require(compiled / "default.yaml"));
        SchemaIds deployedIds;
        AppendIds(deployedIds, SchemaList(defaultConfig));
        if (!HasId(deployedIds, "wanxiang") ||
            (!migration.missing.empty() &&
             original.draft.rime.enabledSchemas == draft.rime.enabledSchemas &&
             deployedIds != migration.kept))
          throw std::runtime_error(
              "部署产物中的方案清单与迁移不一致。请检查是否还有其他方案列表规则"
              "。");
        if (setContext) {
          Yaml compiledSchema(Require(compiled / "wanxiang.schema.yaml"));
          const auto* switches = compiledSchema.Root().Key("switches");
          const auto index = ContextIndex(switches);
          if (!index || Scalar(switches->children[*index].Key("reset")) !=
                            (draft.context ? "1" : "0"))
            throw std::runtime_error(
                "部署产物未采用上下文设置。请检查万象的 switches 自定义规则。");
        }
      }
      if (!stylePatch.empty()) {
        Yaml compiledStyle(Require(compiled / "weasel.yaml"));
        for (const auto& [key, value] : stylePatch)
          if (Scalar(compiledStyle.Root().Path(key)) != value)
            throw std::runtime_error("部署产物未采用外观设置：" + key);
      }
    });
  } catch (const std::exception& error) {
    return ErrorText(error);
  }
}
}  // namespace settings
