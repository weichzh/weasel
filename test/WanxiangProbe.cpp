#include <windows.h>

#include <iostream>
#include <stdexcept>
#include <string>

#include <WeaselPrebuilt.h>

static void Require(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}

static std::string Candidate(RimeApi* api,
                             RimeSessionId session,
                             int page,
                             int index,
                             int expected_page_size = 0) {
  RIME_STRUCT(RimeContext, context);
  Require(api->get_context(session, &context), "missing context");
  std::string text;
  const auto page_size = context.menu.page_size;
  if (context.menu.page_no == page && context.menu.num_candidates > index)
    text = context.menu.candidates[index].text;
  api->free_context(&context);
  Require(!expected_page_size || page_size == expected_page_size,
          "unexpected candidate page size");
  Require(!text.empty(), "unexpected page or missing candidate");
  return text;
}

static void CommitIs(RimeApi* api,
                     RimeSessionId session,
                     const std::string& expected,
                     const char* method) {
  RIME_STRUCT(RimeCommit, commit);
  Require(api->get_commit(session, &commit), "no commit");
  std::string actual = commit.text;
  api->free_commit(&commit);
  Require(actual == expected, "commit differs from original candidate text");
  std::cout << method << ": " << actual << '\n';
}

int main(int argc, char** argv) {
  try {
    Require(argc == 6 || argc == 7,
            "usage: probe DLL SHARED USER STAGING LOGS [switch|layout]");
    const auto mode = argc == 7 ? std::string(argv[6]) : "";
    const auto dll =
        LoadLibraryExA(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    Require(dll != nullptr, "cannot load x64 DLL");
    const auto get_api = reinterpret_cast<decltype(&rime_get_api)>(
        GetProcAddress(dll, "rime_get_api"));
    Require(get_api != nullptr, "missing Rime API");
    auto* api = get_api();
    std::cout << "librime " << api->get_version() << '\n';
    Require(std::string(api->get_version()) == "1.18.0",
            "wrong engine version");
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = argv[2];
    traits.user_data_dir = argv[3];
    traits.staging_dir = argv[4];
    traits.log_dir = argv[5];
    traits.app_name = "rime.wanxiang-isolated";
    traits.distribution_code_name = "Weasel-wanxiang-test";
    traits.distribution_name = "Weasel Wanxiang test";
    traits.distribution_version = "1";
    api->setup(&traits);
    api->deployer_initialize(nullptr);
    weasel::SeedWanxiangPrebuilt(api, argv[2], argv[3], argv[4]);
    Require(api->deploy(), "deployment failed");
    Require(api->deploy_config_file("weasel.yaml", "config_version"),
            "weasel.yaml deployment failed");
    api->initialize(nullptr);
    const auto session = api->create_session();
    Require(session && api->select_schema(session, "wanxiang"),
            "cannot select Wanxiang");

    if (mode == "builtin" || mode == "custom-algebra" || mode == "custom-dict") {
      const bool custom = mode == "custom-algebra";
      const bool dictionary = mode == "custom-dict";
      Require(api->simulate_key_sequence(session, dictionary ? "zzwx" :
                                         custom ? "qqqqhao" : "a"),
              "cannot type layout test");
      auto first = Candidate(api, session, 0, 0);
      Require(!custom || first == u8"你好", "custom algebra was not used");
      Require(!dictionary || first == u8"隔离验收短语", "stale bundled dictionary");
      Require(api->process_key(session, ' ', 0), "cannot commit layout test");
      CommitIs(api, session, first, "layout");
      api->destroy_session(session);
      api->finalize();
      return 0;
    }

    if (mode == "switch") {
      Require(api->simulate_key_sequence(session, "shi"), "full pinyin failed");
      Candidate(api, session, 0, 5, 6);
      api->clear_composition(session);
      Require(api->simulate_key_sequence(session, "/flypy"),
              "cannot type /flypy");
      const auto message = Candidate(api, session, 0, 0);
      Require(message.find(u8"共更新或创建 5 个文件") != std::string::npos,
              message.c_str());
      std::cout << "/flypy: " << message << '\n';
      api->destroy_session(session);
      api->finalize();
      return 0;
    }

    Require(api->simulate_key_sequence(session, "nihc"),
            "Xiaohe ni + hc failed");
    Require(Candidate(api, session, 0, 0) == u8"你好",
            "nihc did not decode to 你好");
    Require(api->process_key(session, ' ', 0), "cannot commit 你好");
    CommitIs(api, session, u8"你好", "nihc");
    if (mode == "layout") {
      Require(api->simulate_key_sequence(session, "ui"), "Xiaohe ui failed");
      Candidate(api, session, 0, 5, 6);
      std::cout << "Base full page: 6 candidates\n";
      api->destroy_session(session);
      api->finalize();
      return 0;
    }

    for (bool by_key : {false, true}) {
      Require(api->simulate_key_sequence(session, "ui="),
              "double pinyin or = failed");
      const auto expected = Candidate(api, session, 1, 1, 4);
      Require(by_key ? api->process_key(session, '2', 0)
                     : api->select_candidate_on_current_page(session, 1),
              "could not select second candidate from second page");
      CommitIs(api, session, expected,
               by_key ? "page 2 key 2" : "page 2 index 1");
    }

    Require(api->simulate_key_sequence(session, "zzwx"),
            "short phrase keys failed");
    Require(Candidate(api, session, 0, 0) == u8"隔离验收短语",
            "personal phrase did not load");
    Require(api->process_key(session, '1', 0), "cannot commit personal phrase");
    CommitIs(api, session, u8"隔离验收短语", "personal phrase");

    api->set_option(session, "s2t", true);
    Require(api->simulate_key_sequence(session, "vsgo"),
            "Xiaohe vs + go failed");
    Require(Candidate(api, session, 0, 0) == u8"中國",
            "bundled OpenCC conversion failed");
    std::cout << u8"OpenCC: 中国 → 中國\n";
    api->clear_composition(session);
    api->destroy_session(session);
    Require(api->sync_user_data(), "cannot export learning data");
    api->join_maintenance_thread();
    api->finalize();
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
