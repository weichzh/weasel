#include <windows.h>

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "Settings.h"
#include "Trial.h"
#include "PatchYaml.h"
#include "rime_api.h"
#include <WeaselRimeStyle.h>

using namespace settings;

void Check(bool ok, const char* detail) {
  if (!ok)
    throw std::runtime_error(detail);
}
void Write(const fs::path& path, const std::string& data) {
  std::ofstream stream(path, std::ios::binary);
  stream << data;
  Check(bool(stream), "fixture write failed");
}
std::string Read(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  Check(bool(stream), "missing file");
  return {std::istreambuf_iterator<char>(stream), {}};
}
void Candidate(RimeApi* api,
               RimeSessionId session,
               const char* keys,
               const char* expected) {
  api->clear_composition(session);
  Check(api->simulate_key_sequence(session, keys), keys);
  RIME_STRUCT(RimeContext, context);
  Check(api->get_context(session, &context), "no Rime context");
  bool found = false;
  for (int i = 0; i < context.menu.num_candidates; ++i)
    if (std::string_view(context.menu.candidates[i].text) == expected)
      found = true;
  api->free_context(&context);
  Check(found, expected);
  std::cout << keys << " -> " << expected << '\n';
}

void Engine(const Workspace& w, bool contextOn, bool withWords) {
  auto dll = LoadLibraryExW((w.deployer.parent_path() / "rime.dll").c_str(),
                            nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  Check(dll != nullptr, "missing rime.dll");
  auto get = reinterpret_cast<decltype(&rime_get_api)>(
      GetProcAddress(dll, "rime_get_api"));
  Check(get != nullptr, "missing Rime API");
  auto* api = get();
  Check(std::string_view(api->get_version()) == "1.18.0", "wrong Rime version");
  const auto shared = Utf8(w.shared.wstring());
  const auto user = Utf8(w.user.wstring());
  const auto log = Utf8((w.user / "logs").wstring());
  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = shared.c_str();
  traits.user_data_dir = user.c_str();
  traits.log_dir = log.c_str();
  traits.app_name = "rime.settings-probe";
  api->setup(&traits);
  api->initialize(nullptr);
  const auto session = api->create_session();
  Check(session != 0, "missing session");
  char schema[128]{};
  Check(api->get_current_schema(session, schema, sizeof(schema)) &&
            std::string_view(schema) == "wanxiang_english",
        "old selected schema lost");
  Check(api->select_schema(session, "wanxiang"), "Wanxiang not enabled");
  Check(bool(api->get_option(session, "context_reorder")) == contextOn,
        "context option readback failed");
  if (withWords) {
    Candidate(api, session, "nihc", "你好");
    Candidate(api, session, "yx", "隔离邮箱");
    Candidate(api, session, "wawffh", "瓦纹坊");
    Candidate(api, session, "hhhhh", "哈哈哈哈哈");
    Candidate(api, session, "zzold", "原有短语");
  }
  api->destroy_session(session);
  api->finalize();
}

void ApplyOrThrow(const Workspace& w,
                  const Profile& profile,
                  const Draft& draft,
                  const std::optional<Migration>& migration = {}) {
  auto result = Apply(w, profile, draft, migration);
  if (!result.empty())
    throw std::runtime_error(Utf8(result));
}

void ScopedOverrides(Workspace w) {
  w.user += L"-scopes";
  CheckWorkspace(w);
  Check(fs::create_directory(w.user), "scoped probe needs a new directory");
  const fs::path frontend = "weasel.custom.yaml";
  const fs::path letters = "probe_letters.custom.yaml";
  const fs::path symbols = "probe_symbols.custom.yaml";
  const std::string count = "menu/page_size";
  const std::string app = "app_options/cmd.exe/ascii_mode";
  Yaml multiline(
      "patch:\r\n  tooltip: |\r\n    原文\r\n  unknown: 1 # keep\r\n");
  multiline.SetPatch("tooltip", Quote("新\n说明"));
  Check(Scalar(multiline.Root().Path("patch/tooltip")) == "新\n说明" &&
            multiline.Text().ends_with("\r\n  unknown: 1 # keep\r\n"),
        "replacing a multiline scalar damaged the following entry");
  Yaml shadow("patch: {menu: {page_size: 8, other: 1}}");
  bool refused = false;
  try {
    shadow.RemovePatch(count, true);
  } catch (const std::runtime_error&) {
    refused = true;
  }
  Check(refused && shadow.Text() == "patch: {menu: {page_size: 8, other: 1}}",
        "nested map replacement silently hid an inherited value");
  const auto compiled = [&](const fs::path& file, const std::string& key) {
    Yaml doc(Read(w.user / "build" / file));
    return Scalar(doc.Root().Path(key));
  };
  Write(w.user / "default.custom.yaml",
        "patch: {schema_list: [{schema: probe_letters}]}\n");
  // A partially flattened path is common in hand-written patches.
  Write(w.user / frontend,
        "patch:\n  app_options/cmd.exe: {ascii_mode: true}"
        " # existing app\n  keep: preserved\n");
  auto source = Load(w);
  auto draft = source.draft;
  draft.appearance.points++;
  draft.overrides[frontend]["style/font_face"] = "Font #1";
  ApplyOrThrow(w, source, draft);
  Check(!fs::exists(w.user / "build/default.yaml") &&
            compiled("weasel.yaml", "style/font_face") == "Font #1",
        "generic and dedicated style edits did not refresh together");
  source = Load(w);
  const auto fontPatch = Read(w.user / frontend);
  auto externalFont = fontPatch;
  externalFont.replace(externalFont.find("Font #1"), 7, "Font #2");
  Write(w.user / frontend, externalFont);
  ApplyOrThrow(w, source, source.draft);
  Check(!fs::exists(w.user / "build/default.yaml") &&
            compiled("weasel.yaml", "style/font_face") == "Font #2",
        "style-only edits saved outside the draft should only refresh "
        "appearance");

  source = Load(w);
  draft = source.draft;
  draft.overrides[frontend][app] = "false";
  ApplyOrThrow(w, source, draft);
  Check(fs::is_regular_file(w.user / "build/default.yaml") &&
            compiled("weasel.yaml", app) == "false" &&
            compiled("weasel.yaml", "app_options/conhost.exe/ascii_mode") ==
                "true" &&
            Read(w.user / frontend).find("# existing app") != std::string::npos,
        "per-application behavior needs full deployment");

  source = Load(w);
  draft = source.draft;
  draft.rime.pageSize = 6;
  draft.overrides[letters][count] = "9";
  draft.overrides[symbols][count] = "7";
  const std::string externalRules =
      "\xef\xbb\xbf# personal rules\r\npatch:\r\n"
      "  speller/algebra: [derive/a/b/] # preserve this raw rule\r\n";
  Write(w.user / letters, externalRules);
  ApplyOrThrow(w, source, draft);
  auto saved = Load(w);
  Check(
      saved.draft.overrides.empty() && saved.draft.rime.pageSize == 6 &&
          saved.customSources.at(letters) == Read(w.user / letters) &&
          compiled("probe_letters.schema.yaml", count) == "9" &&
          compiled("default.yaml", count) == "6" &&
          !fs::exists(w.user / "build/probe_symbols.schema.yaml") &&
          Read(w.user / symbols).find("7") != std::string::npos &&
          Read(w.user / letters)
              .starts_with("\xef\xbb\xbf# personal rules\r\n") &&
          Read(w.user / letters)
                  .find("speller/algebra: [derive/a/b/]"
                        " # preserve this raw rule\r\n") != std::string::npos,
      "global, active and inactive schema overrides or external merge failed");

  draft = saved.draft;
  draft.overrides[letters][count] = std::nullopt;
  draft.overrides[frontend][app] = std::nullopt;
  const auto oldFrontend = Read(w.user / frontend);
  for (const auto& conflicting : std::vector<std::string>{
           "patch: {menu/page_size: 8}\n", "patch: {menu: {page_size: 8}}\n",
           *saved.customSources.at(letters) + "  menu/page_size/child: 8\n"}) {
    Write(w.user / letters, conflicting);
    const auto error = Apply(w, saved, draft);
    Check(error.find(L"menu/page_size") != error.npos &&
              error.find(L"放弃该项草稿") != error.npos &&
              Read(w.user / letters) == conflicting &&
              Read(w.user / frontend) == oldFrontend,
          "conflicting key, parent or child did not stop the entire apply");
  }
  Write(w.user / letters, *saved.customSources.at(letters));
  ApplyOrThrow(w, saved, draft);
  Check(compiled("probe_letters.schema.yaml", count) == "6" &&
            compiled("weasel.yaml", app) == "true" &&
            Read(w.user / letters) == externalRules &&
            Read(w.user / frontend).find("app_options") == std::string::npos,
        "removing an override did not restore effective inherited values");

  // Reproduce two saves in one Rime timestamp tick deterministically.
  source = Load(w);
  draft = source.draft;
  draft.appearance.points++;
  const auto tick = fs::last_write_time(w.user / letters);
  const std::string external = "patch: {menu/page_size: 4} # saved in editor\n";
  Write(w.user / letters, external);
  fs::last_write_time(w.user / letters, tick);
  ApplyOrThrow(w, source, draft);
  Check(Read(w.user / letters) == external &&
            compiled("probe_letters.schema.yaml", count) == "4",
        "style-only draft ignored pending external schema changes");

  Workspace retry = w;
  retry.user += L"-retry";
  CheckWorkspace(retry);
  Check(fs::create_directory(retry.user), "retry probe needs a new directory");
  Write(retry.user / "default.custom.yaml",
        "patch: {schema_list: [{schema: probe_letters}]}\n");
  Write(retry.user / "logs", "blocks deployment");
  source = Load(retry);
  draft = source.draft;
  draft.overrides[frontend][app] = "false";
  Check(!Apply(retry, source, draft).empty() &&
            !fs::exists(retry.user / frontend),
        "failed deployment did not restore the scoped override");
  fs::remove(retry.user / "logs");
  ApplyOrThrow(retry, source, draft);
  const Yaml retried(Read(retry.user / "build/weasel.yaml"));
  Check(Scalar(retried.Root().Path(app)) == "false", "retry lost scoped edit");
  std::cout << "Passed: scoped deployment, external merge/conflicts, "
               "inheritance and retry\n";
}

int wmain(int argc, wchar_t** argv) {
  try {
    if (argc == 2 && std::wstring_view(argv[1]) == L"/placement") {
      weasel::UI ui;
      ui.style().font_face = L"Segoe UI";
      ui.style().font_point = 14;
      ui.style().shadow_radius = 8;
      ui.style().shadow_offset_y = 3;
      ui.status().composing = true;
      ui.ctx().preedit.str = L"n";
      RECT work{};
      Check(SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0), "work area");
      RECT caret{work.left + 100, work.top + 100, work.left + 101,
                 work.top + 120};
      ui.UpdateInputPosition(caret);
      Check(ui.Create(nullptr), "candidate window");
      ui.Refresh();
      ui.UpdateInputPosition(caret);
      RECT before{}, after{};
      Check(GetWindowRect(ui.hwnd(), &before) && before.bottom > before.top,
            "initial candidate bounds");
      ui.ctx().preedit.str += L"i";
      ui.Refresh();
      Check(GetWindowRect(ui.hwnd(), &after) && before.top == after.top,
            "refresh moved candidate window at unchanged caret");
      std::cout << "Candidate window stayed at y=" << after.top << "\n";
      return 0;
    }
    if (argc == 5 && std::wstring_view(argv[4]) == L"/trial") {
      Workspace w{argv[1], argv[2], argv[3], true};
      Trial trial;
      Check(trial.Available(w), "missing trial indices");
      HWND output = CreateWindowW(L"EDIT", L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                                  nullptr, nullptr, nullptr);
      Check(output != nullptr, "missing output control");
      trial.Open(w, output, nullptr, output);
      for (char key : std::string("nihc "))
        Check(trial.Key(key), "trial input failed");
      wchar_t commit[16]{};
      GetWindowTextW(output, commit, 16);
      Check(std::wstring_view(commit) == L"你好", "wrong trial candidate");
      trial.Close();
      DestroyWindow(output);
      std::cout << "Passed: trial typed with deployed Wanxiang indices\n";
      return 0;
    }
    if (argc == 5 && std::wstring_view(argv[4]) == L"/generic") {
      Workspace w{argv[1], argv[2], argv[3], true};
      CheckWorkspace(w);
      Check(!fs::exists(w.user), "probe needs a new directory");
      fs::create_directories(w.user);
      const auto selection = w.user / "default.custom.yaml";
      const std::string originalList =
          "patch:\n  schema_list: [{schema: probe_letters}] # keep this list\n";
      Write(selection, originalList);
      const auto initial = Load(w);
      Check(!initial.hasWanxiang, "generic shared directory contains Wanxiang");
      auto draft = initial.draft;
      draft.appearance.points = draft.appearance.points == 18 ? 19 : 18;
      ApplyOrThrow(w, initial, draft);
      Check(Read(selection) == originalList &&
                !fs::exists(w.user / "wanxiang.custom.yaml") &&
                Load(w).draft == draft,
            "appearance touched scheme settings");
      for (const auto& file : fs::directory_iterator(w.user / "build"))
        Check(file.path().filename() == "weasel.yaml",
              "appearance-only apply built scheme data");
      const Yaml compiled(Read(w.user / "build" / "weasel.yaml"));
      Check(Scalar(compiled.Root().Path("style/font_point")) ==
                std::to_string(draft.appearance.points),
            "appearance not deployed");
      const auto again = Load(w);
      ++draft.appearance.points;
      const auto start = std::chrono::steady_clock::now();
      ApplyOrThrow(w, again, draft);
      std::cout << "Consecutive appearance apply: "
                << std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start).count()
                << " ms\n";
      const Yaml refreshed(Read(w.user / "build" / "weasel.yaml"));
      Check(Scalar(refreshed.Root().Path("style/font_point")) ==
                std::to_string(draft.appearance.points),
            "consecutive appearance edit did not take effect");
      std::cout << "Passed: appearance-only deployment without Wanxiang\n";
      const auto before = Load(w);
      draft = before.draft;
      auto& a = draft.appearance;
      auto skin = a.library.skins.front();
      skin.id = "weasel_personal_1";
      skin.name = "测试：个人 #1";
      skin.personal = true;
      skin.metrics["layout/corner_radius"] = "17";
      skin.metrics["font_point"] = "21";
      skin.colors["color_format"] = "argb";
      skin.colors["back_color"] = "0xff123456";
      a.library.skins.push_back(skin);
      std::ranges::sort(a.library.skins, {}, &Skin::id);
      a.dark = skin.id;
      a.arrangement = "horizontal";
      a.pagingOnScroll = true;
      draft.rime.pageSize = 6;
      draft.rime.menuHotkeys = std::vector<std::string>{"F4", "Control+grave"};
      draft.rime.switchKeys[0] = "commit_code";
      draft.rime.enabledSchemas.insert(draft.rime.enabledSchemas.begin(),
                                       "probe_symbols");
      ApplyOrThrow(w, before, draft);
      const auto edited = Load(w);
      Check(edited.draft == draft && edited.catalog.defaultPageSize == 6,
            "generic options or skin failed to reopen");
      auto dll = LoadLibraryExW((w.deployer.parent_path() / "rime.dll").c_str(),
                                nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      Check(dll != nullptr, "missing deployer runtime");
      auto get = reinterpret_cast<decltype(&rime_get_api)>(
          GetProcAddress(dll, "rime_get_api"));
      auto* api = get();
      RimeConfig config{};
      Check(api->config_load_string(
                &config, Read(w.user / "build" / "weasel.yaml").c_str()),
            "cannot load compiled style");
      weasel::UIStyle light, dark;
      weasel::RimeStyleReader reader(api);
      reader.Load(&config, light, true, draft.appearance.light);
      reader.Load(&config, dark, true, skin.id);
      Check(light.font_point == draft.appearance.points &&
                dark.font_point == 21 && dark.round_corner_ex == 17 &&
                static_cast<unsigned>(dark.back_color) == 0xff563412 &&
                dark.layout_type == light.layout_type && dark.paging_on_scroll,
            "runtime skin resolution differs from deployed selection");
      api->config_close(&config);
      FreeLibrary(dll);
      auto inherited = edited.draft;
      inherited.rime.menuHotkeys.reset();
      inherited.rime.switchKeys[0].reset();
      inherited.rime.pageSize.reset();
      ApplyOrThrow(w, edited, inherited);
      Check(Load(w).draft == inherited &&
                Read(selection).find("menu/page_size") == std::string::npos,
            "inherit left an override");
      std::cout << "Passed: named personal skin with dark-mode metrics, scheme "
                   "ordering, menu keys, page size and inheritance\n";
      ScopedOverrides(w);
      return 0;
    }
    Check(argc == 4, "usage: SettingsProbe SHARED USER DEPLOYER");
    Workspace w{argv[1], argv[2], argv[3], true};
    CheckWorkspace(w);
    Check(!fs::exists(w.user), "probe needs a new directory");
    const auto original = Load(w);
    Check(original.draft.layout == -1 && !original.draft.context &&
              !fs::exists(w.user),
          "loading first run wrote data or chose a layout");

    fs::create_directories(w.user);
    const auto list = w.user / "default.custom.yaml";
    const auto main = w.user / "wanxiang.custom.yaml";
    const auto style = w.user / "weasel.custom.yaml";
    const auto legacy = w.user / "legacy_fixed.dict.yaml";
    const std::string preserved = "  menu/page_size: 6 # 现有偏好\n";
    const std::string oldSelection =
        "\xef\xbb\xbf"
        "patch:\n  schema_list:\n    - schema: luna_pinyin # 旧安装独有\n"
        "    - schema: wanxiang_english # 可用的旧选择\n"
        "  menu/page_size: 6 # 其他未知设置\n";
    Write(list, oldSelection);
    Write(w.user / "user.yaml",
          "var:\n  previously_selected_schema: wanxiang_english\n");
    Write(main,
          "patch:\n  speller/algebra:\n    __patch:\n"
          "      - wanxiang_algebra:/base/全拼 # 自己的注释\n"
          "      - wanxiang_algebra:/26jian\n" +
              preserved + "  custom_phrase/dictionary: legacy_fixed\n");
    Write(legacy,
          "---\nname: legacy_fixed\nversion: '1'\n...\n原有短语\tzzold\t80\n");
    Write(style,
          "patch: {style/layout/margin_x: 17, style/font_point: 16} # "
          "既有外观\n");
    const auto source = w.user / "import.tsv";
    Write(source, "隔离邮箱\tyx\t300\n");

    const auto prior = Load(w);
    const Pronunciations pronunciations(w.shared);
    auto draft = prior.draft;
    draft.layout = 0;
    draft.context = true;
    draft.appearance.light = "ink";
    draft.appearance.dark = "ink";
    draft.appearance.points = 18;
    draft.appearance.arrangement = "vertical";
    draft.appearance.spacing = 19;
    for (auto& word : Import(source, true, pronunciations))
      MergeWord(draft.words, std::move(word));
    const auto native = w.user / "imports.dict.yaml";
    Write(native,
          "---\nname: imports\ncolumns: [text, code, weight]\n"
          "...\n瓦纹坊\twa wen fang\t5000\n");
    for (auto& word : Import(native, false, pronunciations))
      MergeWord(draft.words, std::move(word));
    MergeWord(draft.words, {true, "隔离邮箱", "yx", 700});
    Check(draft.words.size() == 2 && draft.words.front().weight == 700,
          "import merge failed");
    const auto malformed = w.user / "invalid.tsv";
    Write(malformed, "邮箱\tyx\t100\n坏行\t0\t100\n");
    bool rejected = false;
    try {
      Import(malformed, true, pronunciations);
    } catch (...) {
      rejected = true;
    }
    Check(rejected, "invalid import was accepted");

    auto noDeployer = w;
    noDeployer.deployer = w.user / "missing.exe";
    const auto untouched = Read(main);
    Check(!Apply(noDeployer, prior, draft).empty() && untouched == Read(main),
          "missing deployer changed source");
    const auto migration = InspectMigration(w);
    Check(migration.missing == std::vector<std::string>{"luna_pinyin"} &&
              migration.kept ==
                  std::vector<std::string>{"wanxiang_english", "wanxiang"},
          "migration preview did not classify missing and usable schemas");
    Check(!Apply(w, prior, draft).empty() && Read(list) == oldSelection &&
              !fs::exists(w.user / "build"),
          "migration without consent changed settings");
    ApplyOrThrow(w, prior, draft, migration);
    const auto deployed = Load(w);
    draft.rime.enabledSchemas = migration.kept;
    Check(deployed.enabled && deployed.draft == draft,
          "saved state differs from draft");
    Check(Read(main).find(preserved) != std::string::npos,
          "unrelated patch was changed");
    const auto migrated = Read(list);
    Check(
        migrated.find("luna_pinyin") == migrated.npos &&
            migrated.find("wanxiang_english # 可用的旧选择") <
                migrated.find("{schema: wanxiang}") &&
            migrated.find("menu/page_size: 6 # 其他未知设置") != migrated.npos,
        "usable schema order or unrelated YAML lost during migration");
    Check(
        Read(w.user / "default.custom.yaml.weasel-settings-1.bak") ==
                oldSelection &&
            Read(w.user / "schema-list.weasel-settings-1.bak.yaml")
                    .find("luna_pinyin") != std::string::npos,
        "migration did not save an exact copy of the original list and patch");
    Check(Read(legacy).find("原有短语") != std::string::npos,
          "legacy dictionary changed");
    Check(Read(style).find("# 既有外观") != std::string::npos,
          "existing style comment lost");

    Yaml compiled(Read(w.user / "build" / "weasel.yaml"));
    for (const auto& [key, value] :
         AppearancePatch(draft.appearance, prior.draft.appearance))
      Check(Scalar(compiled.Root().Path(key)) == value, key.c_str());
    Check(Scalar(compiled.Root().Path("style/layout/margin_x")) == "17",
          "unrelated style lost");
    Engine(w, true, true);

    Workspace blocked = w;
    blocked.user = w.user.parent_path() / "blocked";
    fs::create_directories(blocked.user);
    Write(blocked.user / "logs", "blocking fixture");
    const auto blockedProfile = Load(blocked);
    auto blockedDraft = blockedProfile.draft;
    blockedDraft.layout = 1;
    const auto failure = Apply(blocked, blockedProfile, blockedDraft);
    Check(failure.find(L"部署器忙或无法访问工作区") != failure.npos &&
              !fs::exists(blocked.user / "wanxiang.custom.yaml") &&
              Read(blocked.user / "logs") == "blocking fixture",
          "real deployer failure did not restore staged settings");

    auto later = deployed.draft;
    later.context = false;
    later.words.clear();
    // The engine test explicitly switched schemes; preserve that new selection
    // during Apply, then select English again for the next default-session
    // probe.
    const Yaml selected(Read(w.user / "user.yaml"));
    ApplyOrThrow(w, deployed, later);
    const Yaml reloadedSelection(Read(w.user / "user.yaml"));
    Check(Scalar(reloadedSelection.Root().Path(
              "var/previously_selected_schema")) ==
              Scalar(selected.Root().Path("var/previously_selected_schema")),
          "apply changed active selection");
    Check(Load(w).draft == later,
          "second apply did not remove entries or switch context off");
    Write(w.user / "user.yaml",
          "var:\n  previously_selected_schema: wanxiang_english\n");
    Engine(w, false, false);
    std::cout << "Passed: isolated Settings + real deployer + real engine\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
