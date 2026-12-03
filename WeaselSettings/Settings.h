#pragma once

#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace settings {
namespace fs = std::filesystem;

struct Workspace {
  fs::path shared;
  fs::path user;
  fs::path deployer;
  bool isolated = false;
};

enum class Theme { System, Paper, Ink };
struct Appearance {
  std::optional<Theme> theme;
  int points = 14;
  bool horizontal = true;
  int spacing = 14;
  bool operator==(const Appearance&) const = default;
};

struct Word {
  bool fixed = true;
  std::string text;
  std::string code;
  int weight = 100;
  bool operator==(const Word&) const = default;
};

struct Draft {
  int layout = -1;
  bool context = false;
  Appearance appearance;
  std::vector<Word> words;
  bool operator==(const Draft&) const = default;
};

struct Migration {
  std::vector<std::string> missing;
  std::vector<std::string> kept;
  bool operator==(const Migration&) const = default;
};

struct Profile {
  Draft draft;
  bool enabled = false;
};

inline constexpr const wchar_t* kLayouts[] = {
    L"小鹤双拼", L"自然码",   L"微软双拼", L"搜狗双拼", L"智能ABC", L"紫光双拼",
    L"拼音加加", L"国标双拼", L"首道双拼", L"自然龙",   L"汉心龙",  L"乱序17",
    L"蓝天双拼", L"大牛双拼", L"万象双拼", L"全拼"};

std::string Utf8(const std::wstring& value);
std::wstring Wide(const std::string& value);
std::wstring ErrorText(const std::exception& error);
fs::path LiveUserDirectory();
void CheckWorkspace(const Workspace& workspace);
Profile Load(const Workspace& workspace);
Migration InspectMigration(const Workspace& workspace);
class Pronunciations {
 public:
  explicit Pronunciations(const fs::path& shared);
  void Resolve(Word& word) const;

 private:
  struct Reading {
    std::string code;
    int weight = 0;
  };
  std::unordered_set<std::string> syllables_;
  std::unordered_map<std::string, Reading> byCharacter_;
  std::unordered_map<std::string, Reading> bySound_;
};
std::vector<Word> Import(const fs::path& path,
                         bool fixed,
                         const Pronunciations& pronunciations);
void MergeWord(std::vector<Word>& words, Word word);
void Validate(const Word& word);

// Build the same style overrides for Apply and the in-memory trial preview.
using StylePatch = std::vector<std::pair<std::string, std::string>>;
StylePatch AppearancePatch(const Appearance& draft, const Appearance& original);

// Empty result means deployment succeeded. Failed deployment retains the draft.
std::wstring Apply(const Workspace& workspace,
                   const Profile& original,
                   const Draft& draft,
                   const std::optional<Migration>& confirmed = {});
}  // namespace settings
