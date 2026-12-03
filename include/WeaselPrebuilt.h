#pragma once

#include <windows.h>
#include <rime_api.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace weasel {
namespace prebuilt {
namespace fs = std::filesystem;
inline constexpr const char* schemas[] = {"wanxiang", "wanxiang_mixedcode",
    "wanxiang_reverse", "wanxiang_abbrev", "wanxiang_phrase", "wanxiang_english"};

inline std::string Read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  auto size = in.tellg();
  if (size <= 0)
    return {};
  std::string bytes(static_cast<size_t>(size), '\0');
  in.seekg(0);
  if (!in.read(bytes.data(), bytes.size()))
    return {};
  return bytes;
}

// librime 1.18.0 ChecksumComputer(0): reflected CRC32 with initial
// remainder zero (not the usual 0xffffffff), final XOR 0xffffffff.
inline uint32_t Checksum(const std::string& bytes) {
  static const auto table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      auto n = i;
      for (int bit = 0; bit < 8; ++bit)
        n = (n >> 1) ^ ((n & 1) ? 0xedb88320u : 0);
      t[i] = n;
    }
    return t;
  }();
  uint32_t crc = 0;
  for (unsigned char c : bytes)
    crc = table[(crc ^ c) & 255] ^ (crc >> 8);
  return ~crc;
}

// BuildPrism in the pinned engine uses only the primary dictionary's
// syllabary and the ordered, resolved speller/algebra list. Preserve each
// scalar byte-for-byte; never infer compatibility from a layout label.
inline std::string Key(RimeApi* api, const char* id, const std::string& yaml) {
  RimeConfig cfg{};
  if (yaml.empty() || !api->config_load_string(&cfg, yaml.c_str()))
    return {};
  struct Close {
    RimeApi* api;
    RimeConfig* cfg;
    ~Close() { api->config_close(cfg); }
  } close{api, &cfg};
  auto dict = api->config_get_cstring(&cfg, "translator/dictionary");
  auto prism = api->config_get_cstring(&cfg, "translator/prism");
  if (!dict || std::string(prism ? prism : dict) != id)
    return {};
  std::string key = std::string(dict) + "\n";
  for (size_t i = 0; i < api->config_list_size(&cfg, "speller/algebra"); ++i) {
    const auto path = "speller/algebra/@" + std::to_string(i);
    auto value = api->config_get_cstring(&cfg, path.c_str());
    if (!value)
      return {};
    key += std::to_string(strlen(value)) + ":" + value;
  }
  return key;
}

inline bool PrismHeader(const std::string& bytes) {
  return bytes.size() >= 128 && !memcmp(bytes.data(), "Rime::Prism/5.0", 16);
}

inline void SeedTable(const fs::path& source, const fs::path& dest) {
  if (fs::exists(dest) || !fs::is_regular_file(source))
    return;
  wchar_t temp[MAX_PATH]{};
  if (!GetTempFileNameW(dest.parent_path().c_str(), L"wtb", 0, temp))
    return;
  if (!CopyFileW(source.c_str(), temp, FALSE) ||
      Read(source.wstring() + L".crc") != std::to_string(Checksum(Read(temp))) ||
      !MoveFileExW(temp, dest.c_str(), 0))
    DeleteFileW(temp);
}

inline void Select(RimeApi* api, const fs::path& cache, const fs::path& build,
                   const char* id) {
  auto variants = cache / id;
  if (!fs::is_directory(variants))
    return;
  std::string file = std::string(id) + ".schema.yaml";
  if (!api->deploy_config_file(file.c_str(), "schema/version"))
    return;
  auto yaml = Read(build / file);
  if (yaml.empty())
    return;
  auto dest = build / (std::string(id) + ".prism.bin");
  uint32_t crc = Checksum(yaml);
  std::array<char, 40> header{};
  std::ifstream existing(dest, std::ios::binary);
  if (existing.read(header.data(), header.size()) &&
      !memcmp(header.data(), "Rime::Prism/5.0", 16) &&
      !memcmp(header.data() + 36, &crc, sizeof(crc)))
    return;  // Native deploy validates the current dictionary checksum.
  existing.close();
  auto key = Key(api, id, yaml);
  if (key.empty())
    return;
  for (const auto& entry : fs::directory_iterator(variants)) {
    if (entry.path().extension() != ".key" || Read(entry.path()) != key)
      continue;
    auto blob = entry.path();
    blob.replace_extension(".bin");
    auto bytes = Read(blob);
    if (!PrismHeader(bytes) || std::to_string(Checksum(bytes)) != blob.stem().string())
      return;
    // Native deploy still validates the untouched dictionary checksum. Bind
    // this compatible prism to the local schema (including local timestamps).
    memcpy(bytes.data() + 36, &crc, sizeof(crc));
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(build.c_str(), L"wpr", 0, temp))
      return;
    std::ofstream out(fs::path(temp), std::ios::binary);
    out.write(bytes.data(), bytes.size());
    out.close();
    if (!out || !MoveFileExW(temp, dest.c_str(), MOVEFILE_REPLACE_EXISTING))
      DeleteFileW(temp);
    return;
  }
}
}  // namespace prebuilt

// Called under the maintenance lock, after deployer_initialize, immediately
// before ordinary deploy(). Cache absence or a miss never substitutes for it.
inline void SeedWanxiangPrebuilt(RimeApi* api, const std::filesystem::path& shared,
                                 const std::filesystem::path& user,
                                 const std::filesystem::path& build) {
  namespace fs = std::filesystem;
  const auto cache = shared / "wanxiang-prebuilt-v1";
  try {
    if (strcmp(api->get_version(), "1.18.0") || !fs::is_directory(cache))
      return;
    fs::create_directories(build);
    if (GetFileAttributesW(build.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
      return;
    for (auto id : prebuilt::schemas) {
      std::string dict = !strcmp(id, "wanxiang_phrase") ? "custom_phrase" : id;
      for (auto suffix : {".table.bin", ".reverse.bin"}) {
        auto name = dict + suffix;
        prebuilt::SeedTable(cache / name, build / name);
      }
      // Do not run ConfigFileUpdate on a user's replacement schema as a side
      // effect of probing an inactive bundled layout.
      if (!fs::exists(user / (std::string(id) + ".schema.yaml")))
        prebuilt::Select(api, cache, build, id);
    }
  } catch (const fs::filesystem_error&) {
    // Native deployment diagnoses real workspace failures and rebuilds misses.
  }
}
}  // namespace weasel
