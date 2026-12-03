#include "../WeaselSettings/SettingIndex.h"
#include <windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace settings {
std::string Utf8(const std::wstring& s) {
  if (s.empty())
    return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0,
                              nullptr, nullptr);
  std::string out(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n,
                      nullptr, nullptr);
  return out;
}
std::wstring Wide(const std::string& s) {
  if (s.empty())
    return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring out(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
  return out;
}
}  // namespace settings
using namespace settings;
void Write(const fs::path& p, const std::string& s) {
  fs::create_directories(p.parent_path());
  std::ofstream f(p, std::ios::binary);
  f << s;
  if (!f)
    throw std::runtime_error("fixture write failed");
}
int main(int argc, char** argv) {
  if (argc != 2)
    return 2;
  try {
    fs::path root = fs::u8path(argv[1]);
    Workspace w{root / "shared", root / "user", {}, true};
    Write(w.shared / "default.yaml",
          "config_version: 1\nmenu: {page_size: 5}\nschema_list: [{schema: "
          "demo}]\n");
    Write(w.user / "build/default.yaml",
          "menu: {page_size: 7}\nschema_list: [{schema: demo}]\n__build_info: "
          "hidden\n");
    Write(w.shared / "weasel.yaml",
          "app_options:\n  app.exe: {ascii_mode: true}\nstyle: {font_point: "
          "12}\n");
    Write(w.user / "weasel.yaml",
          "app_options:\n  app.exe: {ascii_mode: true}\nstyle: {font_point: "
          "15}\n");
    Write(w.shared / "demo.schema.yaml",
          "schema: {schema_id: demo, name: Demo, version: 1, icon: old.ico, "
          "dependencies: [base]}\nplugin: {enabled: true, rules: [a]}\n");
    Write(w.user / "build/demo.schema.yaml",
          "schema: {icon: built.ico, dependencies: [base]}\n");
    Profile p;
    p.customSources["default.custom.yaml"] =
        "patch:\n  menu/page_size: 8\n  schema_list/+: [{schema: other}]\n";
    p.customSources["weasel.custom.yaml"] =
        "patch:\n  app_options/app.exe/ascii_mode: false\n  style: "
        "{font_point: 17}\n";
    p.customSources["demo.custom.yaml"] =
        "patch:\n  plugin/enabled: false\n  plugin/rules/@0: b\n  schema/icon: "
        "custom.ico\n  schema/dependencies/+: [extra]\n";
    auto rows = DiscoverSettings(w, p);
    auto find = [&](const char* file, const char* key) -> const SettingEntry& {
      for (const auto& row : rows)
        if (row.file == file && row.key == key)
          return row;
      throw std::runtime_error(std::string("missing ") + file + " " + key);
    };
    auto require = [](bool ok) {
      if (!ok)
        throw std::runtime_error("assertion failed");
    };
    auto& size = find("default.custom.yaml", "menu/page_size");
    require(size.fallback == "5" && size.effective == "7" &&
            size.custom == "8" && size.overridden && size.page == 5);
    require(find("default.custom.yaml", "schema_list").overridden &&
            !find("default.custom.yaml", "schema_list").scalar);
    require(!find("default.custom.yaml", "schema_list/+").scalar &&
            find("default.custom.yaml", "schema_list/+").page == 0);
    require(
        find("weasel.custom.yaml", "app_options/app.exe/ascii_mode").scope ==
        L"应用 · app.exe");
    auto& font = find("weasel.custom.yaml", "style/font_point");
    require(font.fallback == "15" && font.custom == "17" && font.overridden &&
            font.page == 1);
    require(find("demo.custom.yaml", "plugin/enabled").custom == "false");
    require(!find("demo.custom.yaml", "plugin/rules/@0").scalar &&
            find("demo.custom.yaml", "plugin/rules").overridden);
    const auto& icon = find("demo.custom.yaml", "schema/icon");
    require(icon.fallback == "old.ico" && icon.effective == "built.ico" &&
            icon.custom == "custom.ico" && icon.overridden && icon.scalar &&
            icon.title == L"方案图标");
    require(!find("demo.custom.yaml", "schema/dependencies").scalar &&
            find("demo.custom.yaml", "schema/dependencies").overridden &&
            !find("demo.custom.yaml", "schema/dependencies/+").scalar);
    find("weasel.custom.yaml", "style/fullscreen");
    for (const auto& row : rows)
      require(row.key != "config_version" && row.key != "schema/schema_id" &&
              row.key != "schema/name" && row.key != "schema/version" &&
              !row.key.starts_with("__"));
    std::cout << "SettingIndex isolation checks passed\n";
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
