#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <yaml.h>

namespace settings {
struct Node {
  yaml_event_type_t type = YAML_NO_EVENT;
  size_t first = 0;
  size_t last = 0;
  size_t column = 0;
  bool flow = false;
  bool decorated = false;
  std::string value;
  std::vector<Node> children;
  const Node* Key(std::string_view key) const;
  const Node* Path(std::string_view path) const;
};

// Parse spans, then replace only the owned value or insert an entry. Unknown
// YAML, including comments, stays byte-for-byte intact.
class Yaml {
 public:
  explicit Yaml(std::string source);
  const Node& Root() const { return root_; }
  std::string Text() const;
  bool CanReplay(const Yaml& updated, std::string_view key) const;
  // Compare selected top-level patch assignments, including directives that
  // can affect them. Opaque structures are never assumed equivalent.
  bool SamePatchEntries(
      const Yaml& updated,
      const std::function<bool(std::string_view)>& include) const;
  void Replace(const Node& node, const std::string& value);
  void Put(const Node& map, const std::string& key, const std::string& value);
  void Prepend(const Node& list, const std::string& value);
  void Remove(const Node& list, size_t index);
  void Append(const Node& list, const std::string& value);
  void ReplaceSequence(const Node& node, const std::string& value);
  void RemovePatch(const std::string& key, bool inheritScalar = false);
  void SetPatch(const std::string& key, const std::string& value);

 private:
  void Edit(size_t begin, size_t end, const std::string& value);
  void Parse();
  std::string text_;
  Node root_;
  bool bom_ = false;
};

std::string Quote(std::string_view value);
std::string Scalar(const Node* node);
}  // namespace settings
