#include <WeaselPrebuilt.h>
#include <iostream>
#include <stdexcept>

using namespace weasel::prebuilt;

int wmain(int argc, wchar_t** argv) {
  try {
    if (argc != 5)
      throw std::runtime_error("usage: WanxiangPrebuild DLL SHARED WORK CACHE");
    fs::path work(argv[3]), cache(argv[4]);
    auto dll = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    auto get = dll ? reinterpret_cast<decltype(&rime_get_api)>(
                         GetProcAddress(dll, "rime_get_api")) : nullptr;
    if (!get || strcmp(get()->get_version(), "1.18.0"))
      throw std::runtime_error("expected librime 1.18.0");
    auto* api = get();
    auto shared = fs::path(argv[2]).u8string(), user = work.u8string();
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = shared.c_str();
    traits.user_data_dir = user.c_str();
    traits.log_dir = user.c_str();
    traits.app_name = "rime.prebuild";
    api->setup(&traits);
    api->deployer_initialize(nullptr);
    if (!api->deploy())
      throw std::runtime_error("native deployment failed");
    auto build = work / "build";
    for (auto id : schemas) {
      auto dir = cache / id;
      fs::create_directories(dir);
      std::string name(id);
      auto key = Key(api, id, Read(build / (name + ".schema.yaml")));
      if (key.empty())
        throw std::runtime_error("invalid compiled schema: " + name);
      bool known = false;
      for (auto& entry : fs::directory_iterator(dir))
        if (entry.path().extension() == ".key" && Read(entry.path()) == key)
          known = true;
      if (!known) {
        auto prism = build / (name + ".prism.bin");
        auto bytes = Read(prism);
        if (!PrismHeader(bytes))
          throw std::runtime_error("invalid prism: " + name);
        auto stem = std::to_string(Checksum(bytes));
        fs::copy_file(prism, dir / (stem + ".bin"));
        std::ofstream out(dir / (stem + ".key"), std::ios::binary);
        out << key;
        out.close();
        if (!out)
          throw std::runtime_error("cannot write prism key");
      }
      auto dict = name == "wanxiang_phrase" ? "custom_phrase" : name;
      for (auto suffix : {".table.bin", ".reverse.bin"}) {
        auto file = dict + suffix;
        if (fs::copy_file(build / file, cache / file, fs::copy_options::skip_existing)) {
          std::ofstream crc(cache / (file + ".crc"), std::ios::binary);
          crc << Checksum(Read(build / file));
          crc.close();
          if (!crc)
            throw std::runtime_error("cannot write table checksum");
        }
      }
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
