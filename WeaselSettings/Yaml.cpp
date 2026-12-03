#include "PatchYaml.h"

#include <map>
#include <stdexcept>

namespace settings {
namespace {
// A patch key can be a complete path or a path prefix with a mapping value
// (e.g. "app_options/cmd.exe": {ascii_mode: true}).
const Node* Descend(const Node& map, std::string_view& path) {
  for (auto length = path.size();;) {
    if (auto value = map.Key(path.substr(0, length))) {
      path.remove_prefix(length == path.size() ? length : length + 1);
      return value;
    }
    if (length == 0 || (length = path.rfind('/', length - 1)) == path.npos)
      return nullptr;
  }
}

std::string KeyText(const std::string& key) {
  return !key.empty() &&
                 key.find_first_not_of(
                     "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ01234"
                     "56789-_./+") == key.npos &&
                 key != "-" && key != "---"
             ? key
             : Quote(key);
}
struct Parser {
  yaml_parser_t parser{};
  yaml_event_t event{};
  std::vector<size_t> offsets;

  explicit Parser(const std::string& text) {
    for (size_t i = 0; i < text.size(); ++i)
      if ((static_cast<unsigned char>(text[i]) & 0xc0) != 0x80)
        offsets.push_back(i);
    offsets.push_back(text.size());
    if (!yaml_parser_initialize(&parser))
      throw std::bad_alloc();
    yaml_parser_set_input_string(
        &parser, reinterpret_cast<const unsigned char*>(text.data()),
        text.size());
  }
  ~Parser() {
    yaml_event_delete(&event);
    yaml_parser_delete(&parser);
  }
  yaml_event_type_t Next() {
    yaml_event_delete(&event);
    if (!yaml_parser_parse(&parser, &event))
      throw std::runtime_error(
          "YAML: " + std::to_string(parser.problem_mark.line + 1) + ": " +
          (parser.problem ? parser.problem : "parse error"));
    return event.type;
  }
  Node Read(unsigned depth = 0) {
    if (depth > 100)
      throw std::runtime_error("YAML 嵌套过深。");
    Node node;
    node.type = event.type;
    node.first = offsets.at(event.start_mark.index);
    node.column = event.start_mark.column;
    if (node.type == YAML_SCALAR_EVENT) {
      const auto& scalar = event.data.scalar;
      node.decorated = scalar.anchor || scalar.tag;
      node.value.assign(reinterpret_cast<const char*>(scalar.value),
                        scalar.length);
    } else if (node.type == YAML_MAPPING_START_EVENT ||
               node.type == YAML_SEQUENCE_START_EVENT) {
      const bool map = node.type == YAML_MAPPING_START_EVENT;
      node.decorated =
          map ? event.data.mapping_start.anchor || event.data.mapping_start.tag
              : event.data.sequence_start.anchor ||
                    event.data.sequence_start.tag;
      node.flow =
          map ? event.data.mapping_start.style == YAML_FLOW_MAPPING_STYLE
              : event.data.sequence_start.style == YAML_FLOW_SEQUENCE_STYLE;
      const auto end = map ? YAML_MAPPING_END_EVENT : YAML_SEQUENCE_END_EVENT;
      while (Next() != end)
        node.children.push_back(Read(depth + 1));
    } else if (node.type != YAML_ALIAS_EVENT) {
      throw std::runtime_error("不支持的 YAML 节点。");
    }
    node.last = offsets.at(event.end_mark.index);
    return node;
  }
};
}  // namespace

const Node* Node::Key(std::string_view key) const {
  if (type != YAML_MAPPING_START_EVENT)
    return nullptr;
  const Node* result = nullptr;
  for (size_t i = 0; i + 1 < children.size(); i += 2) {
    if (children[i].type == YAML_SCALAR_EVENT && children[i].value == key) {
      if (result)
        throw std::runtime_error("YAML 存在重复键：" + std::string(key));
      result = &children[i + 1];
    }
  }
  return result;
}

const Node* Node::Path(std::string_view path) const {
  const Node* node = this;
  do {
    node = Descend(*node, path);
  } while (node && !path.empty());
  return node;
}

std::string Scalar(const Node* node) {
  return node && node->type == YAML_SCALAR_EVENT ? node->value : "";
}

std::string Quote(std::string_view value) {
  std::string result = "\"";
  for (const unsigned char c : value) {
    if (c < 0x20 || c == 0x7f) {
      constexpr char hex[] = "0123456789abcdef";
      result += "\\x";
      result += hex[c >> 4];
      result += hex[c & 15];
    } else {
      if (c == '\\' || c == '"')
        result += '\\';
      result += static_cast<char>(c);
    }
  }
  return result + '"';
}

Yaml::Yaml(std::string source) : text_(std::move(source)) {
  bom_ = text_.starts_with("\xef\xbb\xbf");
  if (bom_)
    text_.erase(0, 3);
  Parse();
}
std::string Yaml::Text() const {
  return bom_ ? "\xef\xbb\xbf" + text_ : text_;
}
bool Yaml::CanReplay(const Yaml& updated, std::string_view key) const {
  // Rime treats each top-level entry under "patch" as one assignment. A
  // mapping assigned to "menu" replaces the whole menu, even when the editor
  // is changing just "menu/page_size". Includes and list operators can also
  // affect a whole branch. Leave those conflicts to the user.
  const auto covers = [](std::string_view parent, std::string_view child) {
    return child.starts_with(parent) &&
           (child.size() == parent.size() || child[parent.size()] == '/');
  };
  return SamePatchEntries(updated, [&](std::string_view path) {
    return covers(path, key) || covers(key, path);
  });
}

bool Yaml::SamePatchEntries(
    const Yaml& updated,
    const std::function<bool(std::string_view)>& include) const {
  using Entries = std::map<std::string, std::string_view>;
  const auto capture = [&](const Yaml& doc, Entries& entries) {
    const auto collect = [&](const Node& map, bool top) {
      if (map.type == YAML_NO_EVENT ||
          (map.type == YAML_SCALAR_EVENT && !map.decorated &&
           (map.value.empty() || map.value == "~" || map.value == "null")))
        return true;
      if (map.type != YAML_MAPPING_START_EVENT || map.decorated)
        return false;
      for (size_t i = 0; i < map.children.size(); i += 2) {
        const auto& name = map.children[i];
        const auto& value = map.children[i + 1];
        if (name.type != YAML_SCALAR_EVENT || name.decorated)
          return false;
        std::string_view path = name.value;
        if (top && path == "patch")
          continue;
        if (auto at = path.find("/__"); at != path.npos)
          path = path.substr(0, at);
        if (path.ends_with("/+") || path.ends_with("/="))
          path.remove_suffix(2);
        if (!top && !path.starts_with("__") && path != "<<" && !include(path))
          continue;
        const auto opaque = [&](const auto& self, const Node& node) -> bool {
          if (node.decorated || node.type == YAML_ALIAS_EVENT)
            return true;
          for (const auto& child : node.children)
            if (self(self, child))
              return true;
          return false;
        };
        if (opaque(opaque, value))
          return false;
        const auto* tail = &value;
        while (!tail->flow && !tail->children.empty())
          tail = &tail->children.back();
        if (!entries
                 .emplace((top ? "root:" : "patch:") + name.value,
                          std::string_view(doc.text_).substr(
                              value.first, tail->last - value.first))
                 .second)
          return false;
      }
      return true;
    };
    if (!collect(doc.root_, true))
      return false;
    const auto* patch = doc.root_.Key("patch");
    return !patch || collect(*patch, false);
  };
  Entries before, after;
  return capture(*this, before) && capture(updated, after) && before == after;
}
void Yaml::Parse() {
  Parser parser(text_);
  parser.Next();
  if (parser.Next() == YAML_STREAM_END_EVENT) {
    root_ = {};
    return;
  }
  parser.Next();
  root_ = parser.Read();
  if (parser.Next() != YAML_DOCUMENT_END_EVENT ||
      parser.Next() != YAML_STREAM_END_EVENT)
    throw std::runtime_error("配置必须只包含一个 YAML 文档。");
}
void Yaml::Edit(size_t begin, size_t end, const std::string& value) {
  text_.replace(begin, end - begin, value);
  Parse();
}
void Yaml::Replace(const Node& node, const std::string& value) {
  if (node.type != YAML_SCALAR_EVENT || node.decorated)
    throw std::runtime_error("设置项不是可替换的标量；没有覆盖原配置。");
  auto prefix =
      node.first == node.last && node.first > 0 && text_[node.first - 1] == ':'
          ? " "
          : "";
  std::string replacement = prefix + value;
  if (node.last > node.first && text_[node.last - 1] == '\n')
    replacement +=
        node.last > 1 && text_[node.last - 2] == '\r' ? "\r\n" : "\n";
  Edit(node.first, node.last, replacement);
}
void Yaml::Put(const Node& map,
               const std::string& key,
               const std::string& value) {
  if (map.type != YAML_MAPPING_START_EVENT)
    throw std::runtime_error("要更新的 YAML 节点不是映射。");
  if (auto old = map.Key(key)) {
    Replace(*old, value);
  } else if (map.flow) {
    if (map.decorated)
      throw std::runtime_error("不能插入带有锚点或标签的行内映射。");
    // Insert before the first entry so a trailing comma stays valid.
    Edit(map.first + 1, map.first + 1,
         KeyText(key) + ": " + value + (map.children.empty() ? "" : ", "));
  } else {
    const auto& first = map.children.front();
    Edit(first.first, first.first,
         KeyText(key) + ": " + value +
             (text_.find("\r\n") == text_.npos ? "\n" : "\r\n") +
             std::string(first.column, ' '));
  }
}
void Yaml::Prepend(const Node& list, const std::string& value) {
  if (list.type != YAML_SEQUENCE_START_EVENT)
    throw std::runtime_error("要更新的 YAML 节点不是列表。");
  if (list.flow) {
    if (list.decorated)
      throw std::runtime_error("不能插入带有锚点或标签的行内列表。");
    Edit(list.first + 1, list.first + 1,
         value + (list.children.empty() ? "" : ", "));
  } else
    Edit(list.first, list.first,
         "- " + value + "\n" + std::string(list.column, ' '));
}
void Yaml::Append(const Node& list, const std::string& value) {
  if (list.type != YAML_SEQUENCE_START_EVENT)
    throw std::runtime_error("要更新的 YAML 节点不是列表。");
  if (list.flow) {
    if (list.children.empty()) {
      if (list.decorated)
        throw std::runtime_error("不能插入带有锚点或标签的行内列表。");
      Edit(list.first + 1, list.first + 1, value);
    } else
      Edit(list.children.back().last, list.children.back().last, ", " + value);
  } else {
    // The block start is the first dash. Appending before the first entry
    // would change scheme priority; insert at the end of the final item line.
    const auto* last = &list.children.back();
    while (!last->flow && !last->children.empty())
      last = &last->children.back();
    size_t end = last->last;
    if (end != 0 && text_[end - 1] != '\n') {
      end = text_.find('\n', end);
      if (end == text_.npos) {
        Edit(text_.size(), text_.size(),
             "\n" + std::string(list.column, ' ') + "- " + value + "\n");
        return;
      }
      ++end;
    }
    Edit(end, end, std::string(list.column, ' ') + "- " + value + "\n");
  }
}
void Yaml::Remove(const Node& list, size_t index) {
  if (list.type != YAML_SEQUENCE_START_EVENT || index >= list.children.size())
    throw std::runtime_error("要更新的 YAML 列表位置无效。");
  const auto& item = list.children[index];
  if (list.flow) {
    auto comma = [&](size_t first, size_t last) {
      for (size_t i = first; i < last; ++i) {
        if (text_[i] == ',')
          return i;
        if (text_[i] == '#') {
          const auto end = text_.find('\n', i);
          if (end >= last)
            break;
          i = end;
        }
      }
      return std::string::npos;
    };
    const bool next = index + 1 < list.children.size();
    if (next || index == 0) {
      const auto sep = comma(
          item.last, next ? list.children[index + 1].first : list.last - 1);
      if (sep == text_.npos)
        Edit(item.first, item.last, "");
      else
        Edit(item.first, sep + 1, text_.substr(item.last, sep - item.last));
    } else {
      const auto sep = comma(list.children[index - 1].last, item.first);
      if (sep == text_.npos)
        throw std::runtime_error("无法定位行内列表的分隔符。");
      Edit(sep, item.last, text_.substr(sep + 1, item.first - sep - 1));
    }
    return;
  }
  // A sequence entry's YAML event starts after the dash (or on a later
  // line). Locate that dash at the sequence's own column.
  auto lineStart = [&](size_t offset) {
    if (offset == 0)
      return size_t{0};
    const auto previous = text_.rfind('\n', offset - 1);
    return previous == text_.npos ? size_t{0} : previous + 1;
  };
  size_t begin = lineStart(item.first);
  const auto prefix = std::string(list.column, ' ') + "-";
  while (text_.compare(begin, prefix.size(), prefix) != 0) {
    if (begin == 0)
      throw std::runtime_error("无法定位块列表的项目。");
    begin = lineStart(begin - 1);
  }
  const auto* last = &item;
  while (!last->flow && !last->children.empty())
    last = &last->children.back();
  const auto lineEnd = last->last > begin && text_[last->last - 1] == '\n'
                           ? last->last
                           : text_.find('\n', last->last);
  const auto end =
      lineEnd >= text_.size()
          ? text_.size()
          : (lineEnd == last->last && text_[lineEnd - 1] == '\n' ? lineEnd
                                                                 : lineEnd + 1);
  if (list.children.size() == 1)
    Edit(begin, end, std::string(list.column + 2, ' ') + "[]\n");
  else
    Edit(begin, end, "");
}

void Yaml::ReplaceSequence(const Node& node, const std::string& value) {
  if (node.type == YAML_SCALAR_EVENT) {
    Replace(node, value);
    return;
  }
  if (node.type != YAML_SEQUENCE_START_EVENT || node.decorated)
    throw std::runtime_error("设置项不是可替换的列表。");
  if (node.flow) {
    Edit(node.first, node.last, value);
  } else {
    const auto* tail = &node;
    while (!tail->flow && !tail->children.empty())
      tail = &tail->children.back();
    // Keep the line break and indentation before the next mapping key.
    Edit(node.first, tail->last,
         value + (tail->last && text_[tail->last - 1] == '\n' ? "\n" : ""));
  }
}

void Yaml::RemovePatch(const std::string& key, bool inheritScalar) {
  auto map = root_.Key("patch");
  const auto* patch = map;
  std::string_view remaining = key;
  const Node* pruneMap = nullptr;
  const Node* pruneValue = nullptr;
  const Node* value = nullptr;
  while (map) {
    if (map->decorated)
      throw std::runtime_error("不能编辑带有锚点或标签的覆盖映射。");
    const auto* nested = Descend(*map, remaining);
    if (!nested)
      return;
    if (remaining.empty()) {
      value = nested;
      if (inheritScalar && value->type != YAML_SCALAR_EVENT)
        throw std::runtime_error("该覆盖不是标量，请在配置文件中编辑。");
      if (map->children.size() == 2 && pruneMap) {
        if (map->decorated || value->decorated ||
            value->type == YAML_ALIAS_EVENT)
          throw std::runtime_error("不能删除带有锚点、标签或别名的覆盖。");
        map = pruneMap;
        value = pruneValue;
      }
      break;
    }
    if (!pruneMap || map->children.size() != 2) {
      pruneMap = map;
      pruneValue = nested;
    }
    map = nested;
  }
  if (!value)
    return;
  if (inheritScalar) {
    bool shadowed = map != patch;
    for (auto slash = key.find('/'); slash != key.npos;
         slash = key.find('/', slash + 1)) {
      const auto ancestor = patch->Key(std::string_view(key).substr(0, slash));
      shadowed |= ancestor && ancestor != value;
    }
    if (shadowed)
      throw std::runtime_error(
          "上级映射整体覆盖了继承值。请在配置文件中将需要"
          "保留的其他项拆成独立路径，再撤销此覆盖：" +
          key);
  }
  if (map->decorated || value->decorated || value->type == YAML_ALIAS_EVENT)
    throw std::runtime_error("不能删除带有锚点、标签或别名的覆盖。");
  size_t i = 1;
  while (&map->children[i] != value)
    i += 2;
  const auto& name = map->children[i - 1];
  if (map->flow) {
    const auto separator = [&](size_t begin, size_t end) {
      for (auto pos = begin; pos < end; ++pos) {
        if (text_[pos] == ',')
          return pos;
        if (text_[pos] == '#') {
          pos = text_.find('\n', pos);
          if (pos >= end)
            break;
        }
      }
      return std::string::npos;
    };
    if (i + 1 < map->children.size() || i == 1) {
      const auto end = i + 1 < map->children.size() ? map->children[i + 1].first
                                                    : map->last - 1;
      const auto comma = separator(value->last, end);
      Edit(name.first, comma == text_.npos ? value->last : comma + 1,
           comma == text_.npos
               ? ""
               : text_.substr(value->last, comma - value->last));
    } else {
      const auto comma = separator(map->children[i - 2].last, name.first);
      if (comma == text_.npos)
        throw std::runtime_error("无法定位覆盖项分隔符。");
      Edit(comma, value->last, text_.substr(comma + 1, name.first - comma - 1));
    }
  } else {
    const auto* tail = value;
    while (!tail->flow && !tail->children.empty())
      tail = &tail->children.back();
    std::string replacement = map->children.size() == 2 ? "{}" : "";
    const bool endedLine = tail->last && text_[tail->last - 1] == '\n';
    if (replacement.empty()) {
      auto end = tail->last;
      if (!endedLine)
        end = text_.find_first_not_of(" \t\r", end);
      if (endedLine || end == text_.npos || text_[end] == '\n') {
        Edit(name.first - name.column,
             endedLine           ? end
             : end == text_.npos ? text_.size()
                                 : end + 1,
             "");
        return;
      }
    }
    if (endedLine)
      replacement +=
          tail->last > 1 && text_[tail->last - 2] == '\r' ? "\r\n" : "\n";
    // Keep the trailing comment and original newline, including on the last
    // key of a block. Empty blocks remain explicit maps, not YAML nulls.
    Edit(name.first, tail->last, replacement);
  }
}

void Yaml::SetPatch(const std::string& key, const std::string& value) {
  const auto member = KeyText(key) + ": " + value;
  if (root_.type == YAML_NO_EVENT) {
    Edit(text_.size(), text_.size(),
         (text_.empty() || text_.back() == '\n' ? "" : "\n") +
             std::string("patch: {") + member + "}\n");
  } else if (root_.type == YAML_SCALAR_EVENT && root_.value.empty()) {
    Replace(root_, "{patch: {" + member + "}}\n");
  } else if (auto patch = root_.Key("patch")) {
    std::string_view remaining = key;
    auto map = patch;
    while (map) {
      if (map->decorated)
        throw std::runtime_error("不能编辑带有锚点或标签的覆盖映射。");
      map = Descend(*map, remaining);
      if (map && remaining.empty()) {
        Replace(*map, value);
        return;
      }
    }
    if (patch->type == YAML_SCALAR_EVENT &&
        (patch->value.empty() || patch->value == "null" || patch->value == "~"))
      Replace(*patch, "{" + member + "}");
    else
      Put(*patch, key, value);
  } else {
    Put(root_, "patch", "{" + member + "}");
  }
}
}  // namespace settings
