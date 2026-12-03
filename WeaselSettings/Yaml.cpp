#include "PatchYaml.h"

#include <stdexcept>

namespace settings {
namespace {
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
  if (auto direct = Key(path))
    return direct;
  const auto slash = path.find('/');
  if (slash != path.npos)
    if (auto nested = Key(path.substr(0, slash)))
      return nested->Path(path.substr(slash + 1));
  return nullptr;
}

std::string Scalar(const Node* node) {
  return node && node->type == YAML_SCALAR_EVENT ? node->value : "";
}

std::string Quote(std::string_view value) {
  std::string result = "\"";
  for (const char c : value) {
    if (c == '\\' || c == '"')
      result += '\\';
    result += c;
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
  Edit(node.first, node.last, prefix + value);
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
         key + ": " + value + (map.children.empty() ? "" : ", "));
  } else {
    const auto& first = map.children.front();
    Edit(first.first, first.first,
         key + ": " + value + "\n" + std::string(first.column, ' '));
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

void Yaml::SetPatch(const std::string& key, const std::string& value) {
  if (root_.type == YAML_NO_EVENT) {
    Edit(text_.size(), text_.size(),
         (text_.empty() || text_.back() == '\n' ? "" : "\n") +
             std::string("patch: {") + key + ": " + value + "}\n");
  } else if (root_.type == YAML_SCALAR_EVENT && root_.value.empty()) {
    Replace(root_, "{patch: {" + key + ": " + value + "}}\n");
  } else if (auto patch = root_.Key("patch")) {
    if (auto old = patch->Path(key))
      Replace(*old, value);
    else if (patch->type == YAML_SCALAR_EVENT &&
             (patch->value.empty() || patch->value == "null" ||
              patch->value == "~"))
      Replace(*patch, "{" + key + ": " + value + "}");
    else
      Put(*patch, key, value);
  } else {
    Put(root_, "patch", "{" + key + ": " + value + "}");
  }
}
}  // namespace settings
