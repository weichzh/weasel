set_project("weasel")

set_xmakever("2.9.4")
set_defaultmode("release")

option("upstream")
  set_default(false)
  set_showmenu(true)
  set_description("Build the historical upstream edition")
option_end()

option("trial_capture")
  set_default(false)
  set_showmenu(true)
  set_description("Enable trial screenshots in WeaselSettings")
option_end()

if not has_config("upstream") then
  set_default(false)
  target("native-deps")
    set_kind("phony")
    set_policy("build.fence", true)
    on_build(function(target)
      import("personal_deps", {rootdir = path.join(os.projectdir(), "tools/xmake")})
      personal_deps.prepare(target:arch())
    end)
  target_end()
end

set_languages("c++17")
set_runtimes("MT")  -- 设置运行时库为静态链接，避免/MD与/MT冲突
add_defines("UNICODE", "_UNICODE")
add_defines("WINDOWS")
add_defines("MSVC")
add_defines(
  "VERSION_MAJOR=" .. (os.getenv("VERSION_MAJOR") or "0"),
  "VERSION_MINOR=" .. (os.getenv("VERSION_MINOR") or "0"),
  "VERSION_PATCH=" .. (os.getenv("VERSION_PATCH") or "0"),
  "PRODUCT_VERSION=" .. (os.getenv("PRODUCT_VERSION") or "0.0.0.0")
)

add_includedirs("$(projectdir)/include", "$(projectdir)/include/wtl")
add_cxflags("/utf-8")
add_cxxflags("/EHsc")

includes("tools/xmake/deps.lua")

if not has_config("upstream") then
  set_toolchains("personal.v143")
else
  -- IPC still uses the Boost installation supplied to the legacy build.
  local boost_root = os.getenv("BOOST_ROOT")
  if boost_root then
    add_includedirs(boost_root)
    add_linkdirs(path.join(boost_root, "stage", "lib"))
  end

  -- Xmake's MSVC toolchain supplies the Windows SDK and ATL include/lib paths.
  if is_arch("x64") then
    add_linkdirs("$(projectdir)/lib64")
  elseif is_arch("x86") then
    add_linkdirs("$(projectdir)/lib")
  end
end

add_links("atls", "shell32", "advapi32", "gdi32", "user32", "uuid", "ole32")

includes("WeaselIPC", "WeaselUI", "WeaselTSF")

if is_arch("x64") or is_arch("x86") then
  includes("RimeWithWeasel", "WeaselIPCServer", "WeaselServer", "WeaselDeployer", "WeaselSettings")
end

if is_arch("x86") then
  includes("WeaselSetup")
end

if not has_config("upstream") then
  target("personal-programs")
    set_default(true)
    set_kind("phony")
    add_deps("WeaselSettings", "WeaselTSF", "WeaselDeployer", "WeaselServer")
    if is_arch("x86") then
      add_deps("WeaselSetup")
    end
  target_end()
end

includes("tools/xmake/package.lua", "tools/xmake/tests.lua")

if is_mode("debug") then
  includes("test/TestWeaselIPC")
  includes("test/TestResponseParser")
else
  set_optimize("fastest")
  add_cxflags("/GL")
  add_ldflags("/LTCG", "/INCREMENTAL:NO", {force = true})
end

-- The personal binaries use the same version as MSBuild.
rule("personal.release")
  on_load(function(target)
    local props = io.readfile(path.join(os.projectdir(), "PersonalRelease.props"))
    local version = assert(props:match("<PersonalVersion>(%d+%.%d+%.%d+)</PersonalVersion>"),
                           "Missing PersonalVersion in PersonalRelease.props")
    target:add("defines", "WEASEL_PERSONAL", "WEASEL_PERSONAL_VERSION=" .. version,
               "WEASEL_PERSONAL_FILE_VERSION=" .. version .. ".0",
               "WEASEL_PERSONAL_FIXED_VERSION=" .. version:gsub("%.", ",") .. ",0")
  end)
rule_end()

-- Settings uses the pinned header declarations, but loads librime at runtime.
rule("settings.rime_header")
  on_load(function(target)
    local props = io.readfile(path.join(os.projectdir(), "PersonalRelease.props"))
    local rime = assert(props:match("<LibrimeVersion>([%d.]+)</LibrimeVersion>"),
                        "Missing LibrimeVersion in PersonalRelease.props")
    local sdk = path.join(os.projectdir(), "third_party", "librime", rime, "include")
    target:set("includedirs", table.join(sdk, target:get("includedirs")))
    target:data_set("settings.rime_header", path.join(sdk, "rime_api.h"))
  end)
  before_build(function(target)
    local header = target:data("settings.rime_header")
    assert(os.isfile(header), "Cannot build %s: missing SDK header %s", target:name(), header)
  end)
rule_end()

rule("subcmd")
  on_load(function(target)
    target:add("ldflags", "/SUBSYSTEM:CONSOLE")
  end)
rule("subwin")
  on_load(function(target)
    target:add("ldflags", "/SUBSYSTEM:WINDOWS")
  end)

rule("add_rcfiles")
  on_load(function(target)
    target:add("files", path.join(target:scriptdir(), "*.rc"),
      {defines = {"VERSION_MAJOR=" .. (os.getenv("VERSION_MAJOR") or "0"),
      "VERSION_MINOR=" .. (os.getenv("VERSION_MINOR") or "0"),
      "VERSION_PATCH=" .. (os.getenv("VERSION_PATCH") or "0"),
      "FILE_VERSION=" .. (os.getenv("FILE_VERSION") or "\"0.0.0.0\""),
      "PRODUCT_VERSION=" .. (os.getenv("PRODUCT_VERSION") or "\"0.0.0.0\"")
    }})
  end)
rule("use_weaselconstants")
  on_load(function(target)
    function check_include_weasel_constants_in_dir(dir)
      local files = os.files(path.join(dir, "**.h"))
      table.join2(files, os.files(path.join(dir, "**.cpp")))
      for _, file in ipairs(files) do
        local content = io.readfile(file)
        if content:find('#include%s+"WeaselConstants%.h"') or content:find('#include%s+<WeaselConstants%.h>') then
          return true
        end
      end
      return false
    end
    if check_include_weasel_constants_in_dir(target:scriptdir()) then
      target:add("rcflags", {
        "/dVERSION_MAJOR=" .. (os.getenv("VERSION_MAJOR") or "0"),
        "/dVERSION_MINOR=" .. (os.getenv("VERSION_MINOR") or "0"),
        "/dVERSION_PATCH=" .. (os.getenv("VERSION_PATCH") or "0"),
        "/dFILE_VERSION=" .. (os.getenv("FILE_VERSION") or "\"0.0.0.0\""),
        "/dPRODUCT_VERSION=" .. (os.getenv("PRODUCT_VERSION") or "\"0.0.0.0\"")
      })
    end
  end)
