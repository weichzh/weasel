#include "Trial.h"

#include <WeaselRimeStyle.h>
#include <objbase.h>
#include <stdexcept>

namespace settings {
namespace {
constexpr auto kSchema = "wanxiang";
constexpr auto kSchemaFile = L"wanxiang.schema.yaml";

fs::path CreateTrialDirectory() {
  GUID id{};
  wchar_t name[40]{};
  if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, std::size(name)))
    throw std::runtime_error("无法为试打创建临时目录。");
  auto path =
      fs::temp_directory_path() /
      (L"WeaselTrial-" + std::to_wstring(GetCurrentProcessId()) + L"-" + name);
  if (!fs::create_directory(path))
    throw std::runtime_error("无法为试打创建临时目录。");
  return path;
}

struct Config {
  RimeApi* api;
  RimeConfig data{};
  ~Config() {
    if (data.ptr)
      api->config_close(&data);
  }
};
}  // namespace

Trial::~Trial() {
  Close();
}

bool Trial::Available(const Workspace& workspace) const {
  std::error_code ec;
  const auto compiled = workspace.user / L"build";
  return fs::is_regular_file(compiled / kSchemaFile, ec) &&
         fs::is_regular_file(compiled / L"wanxiang.prism.bin", ec) &&
         fs::is_regular_file(compiled / L"wanxiang.table.bin", ec) &&
         fs::is_regular_file(compiled / L"weasel.yaml", ec);
}

void Trial::Open(const Workspace& workspace,
                 HWND owner,
                 HWND input,
                 HWND output) {
  if (session_ || !Available(workspace))
    return;
  try {
    if (!dll_) {
      dll_ = LoadLibraryExW(
          (workspace.deployer.parent_path() / L"rime.dll").c_str(), nullptr,
          LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    }
    const auto getApi = dll_ ? reinterpret_cast<decltype(&rime_get_api)>(
                                   GetProcAddress(dll_, "rime_get_api"))
                             : nullptr;
    auto* api = getApi ? getApi() : nullptr;
    if (!RIME_API_AVAILABLE(api, change_page))
      throw std::runtime_error("找不到支持试打的同目录 rime.dll。");

    temporary_ = CreateTrialDirectory();
    const auto compiled = workspace.user / L"build";
    const auto staging = temporary_ / L"build";
    fs::create_directory(staging);
    // Rime looks for compiled configs in staging first. Use private copies
    // there; the separate prebuilt resolver reads the deployed dictionary bins.
    for (const auto& file : fs::directory_iterator(compiled))
      if (file.is_regular_file() && file.path().extension() == L".yaml")
        fs::copy_file(file.path(), staging / file.path().filename());
    const auto shared = Utf8(workspace.shared.wstring());
    const auto user = Utf8(temporary_.wstring());
    const auto prebuilt = Utf8(compiled.wstring());
    const auto stage = Utf8(staging.wstring());
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = shared.c_str();
    traits.user_data_dir = user.c_str();
    traits.prebuilt_data_dir = prebuilt.c_str();
    traits.staging_dir = stage.c_str();
    traits.log_dir = "";
    traits.min_log_level = 2;
    traits.app_name = "rime.weasel-trial";
    traits.distribution_code_name = "Weasel";
    traits.distribution_name = "Weasel trial";
    traits.distribution_version = "1";
    api->setup(&traits);
    api->initialize(&traits);
    api_ = api;
    session_ = api_->create_session();
    if (!session_ || !api_->select_schema(session_, kSchema))
      throw std::runtime_error("无法载入已部署的万象，请重新应用输入键位。");
    api_->set_option(session_, "ascii_mode", False);
    api_->set_option(session_, "inline_preedit", False);
    api_->set_option(session_, "soft_cursor", True);
    owner_ = owner;
    input_ = input;
    output_ = output;
    active_ = GetForegroundWindow() == owner_;
    ui_.SetCallback([this](size_t* selected, size_t* hovered, bool* next,
                           bool* scrollDown) {
      if (!active_ || GetForegroundWindow() != owner_)
        return;
      if (selected)
        api_->select_candidate_on_current_page(session_, *selected);
      else if (hovered)
        api_->highlight_candidate_on_current_page(session_, *hovered);
      else if (next || scrollDown)
        api_->change_page(session_, !(next ? *next : *scrollDown));
      Update();
    });
  } catch (...) {
    Close();
    throw;
  }
}

void Trial::Close() {
  ui_.Destroy(true);
  ui_.ctx().clear();
  ui_.SetCallback({});
  if (session_)
    api_->destroy_session(session_);
  if (api_)
    api_->finalize();
  session_ = 0;
  api_ = nullptr;
  if (dll_) {
    FreeLibrary(dll_);
    dll_ = nullptr;
  }
  committed_.clear();
  if (input_)
    SetWindowTextW(input_, L"");
  if (output_)
    SetWindowTextW(output_, L"");
  owner_ = input_ = output_ = nullptr;
  active_ = false;
  if (!temporary_.empty()) {
    std::error_code ec;
    fs::remove_all(temporary_, ec);
    temporary_.clear();
  }
}

void Trial::Restyle(const Appearance& draft, const Appearance& original) {
  if (!session_)
    return;
  Config base{api_};
  if (!api_->config_open("weasel", &base.data))
    throw std::runtime_error("无法载入已部署的小狼毫外观。");
  for (const auto& [key, value] : AppearancePatch(draft, original))
    api_->config_set_string(&base.data, key.c_str(), value.c_str());
  weasel::UIStyle style;
  weasel::RimeStyleReader reader(api_);
  reader.Load(&base.data, style, true);
  Config schema{api_};
  if (api_->schema_open(kSchema, &schema.data)) {
    reader.Load(&schema.data, style, false);
    char color[256]{};
    if (api_->config_get_string(&schema.data, "style/color_scheme", color,
                                sizeof(color))) {
      const auto preset = std::string("preset_color_schemes/") + color;
      RimeConfigIterator iter{};
      if (api_->config_begin_map(&iter, &schema.data, preset.c_str())) {
        reader.LoadColor(&schema.data, style, color);
        api_->config_end(&iter);
      } else {
        reader.LoadColor(&base.data, style, color);
      }
    }
  }
  // Preedit lives in the candidate window, not in an external application.
  style.inline_preedit = false;
  style.click_to_capture = false;
  const int wrapWidth = 360;
  style.max_width =
      style.max_width > 0 ? (std::min)(style.max_width, wrapWidth) : wrapWidth;
  ui_.style() = std::move(style);
  if (ui_.IsShown())
    ui_.Refresh();
}

bool Trial::Key(int key, int modifiers) {
  if (!session_)
    return false;
  const bool handled = api_->process_key(session_, key, modifiers);
  Update();
  return handled;
}

void Trial::Cancel() {
  if (!session_)
    return;
  api_->clear_composition(session_);
  ui_.Hide();
  ui_.ctx().clear();
}

void Trial::SetActive(bool active) {
  active_ = active;
  if (!active)
    ui_.Hide();
  else if (session_)
    Update();
}

void Trial::Reposition() {
  if (!ui_.hwnd())
    return;
  RECT anchor{};
  GetWindowRect(input_, &anchor);
  ui_.UpdateInputPosition(anchor);
}

void Trial::Update() {
  RIME_STRUCT(RimeCommit, commit);
  if (api_->get_commit(session_, &commit)) {
    committed_ += weasel::WidenRimeText(commit.text);
    api_->free_commit(&commit);
    SetWindowTextW(output_, committed_.c_str());
    SendMessageW(output_, EM_SETSEL, committed_.size(), committed_.size());
    SendMessageW(output_, EM_SCROLLCARET, 0, 0);
  }
  RIME_STRUCT(RimeStatus, engineStatus);
  bool composing = false;
  if (api_->get_status(session_, &engineStatus)) {
    composing = engineStatus.is_composing;
    api_->free_status(&engineStatus);
  }
  RIME_STRUCT(RimeContext, source);
  weasel::Context context;
  if (composing && api_->get_context(session_, &source)) {
    context = weasel::ProjectRimeContext(source);
    api_->free_context(&source);
  }
  if (!active_ || context.empty()) {
    ui_.Hide();
    ui_.ctx().clear();
    return;
  }
  weasel::Status status;
  status.composing = true;
  if (!ui_.hwnd() && !ui_.CreateOwned(owner_))
    throw std::runtime_error("无法打开试打候选窗口。");
  Reposition();
  ui_.Update(context, status);
  ui_.Show();
}
}  // namespace settings
