option("desktop_tests")
  set_default(false)
  set_showmenu(true)
  set_description("Enable interactive Settings GUI tests")
option_end()

option("package_tests")
  set_default(false)
  set_showmenu(true)
  set_description("Enable release archive and cross-architecture version checks")
option_end()

rule("weasel.test.script")
  on_test(function(target, opt)
    local root = os.projectdir()
    local args = {"-NoProfile", "-File", path.join(root, "test", opt.script .. ".ps1")}
    if opt.binary then
      table.join2(args, {"-Platform", target:arch(),
                        "-BinDir", path.directory(target:dep(opt.binary):targetfile())})
    elseif opt.probe then
      table.join2(args, {"-Platform", target:arch(), "-Probe", target:targetfile()})
    elseif opt.archives then
      local archives = os.getenv("WEASEL_TEST_ARCHIVES")
      if archives then table.join2(args, {"-Archives", path.absolute(archives, root)}) end
    end
    table.join2(args, opt.runargs or {})
    -- Do not invoke a nested build: xmake test holds the project lock.
    local status, err = os.execv(opt.shell or "pwsh", args, {try = true, curdir = root})
    if status ~= 0 then
      opt.errors = err or (opt.script .. " exited with " .. tostring(status))
      return false
    end
    return true
  end)
rule_end()

if is_plat("windows") and (is_arch("x86") or is_arch("x64")) then
  target("SettingsProbe")
    set_kind("binary")
    set_default(false)
    set_languages("c++20")
    add_rules("settings.rime_header")
    add_defines("NOMINMAX", "YAML_DECLARE_STATIC")
    add_includedirs("$(projectdir)/WeaselSettings", "$(projectdir)/WeaselSettings/vendor/libyaml/include")
    add_deps("WeaselUI")
    add_syslinks("d2d1", "dwrite", "d3d11", "dxgi", "dcomp", "shcore", "imm32")
    add_files("$(projectdir)/WeaselSettings/Trial.cpp", "$(projectdir)/test/WeaselSettingsProbe.cpp",
              "$(projectdir)/WeaselSettings/RimeOptions.cpp", "$(projectdir)/WeaselSettings/Skins.cpp",
              "$(projectdir)/WeaselSettings/Settings.cpp", "$(projectdir)/WeaselSettings/Yaml.cpp")
    add_files("$(projectdir)/WeaselSettings/vendor/libyaml/src/api.c", {
      defines = {'YAML_VERSION_STRING="0.2.5"', "YAML_VERSION_MAJOR=0",
                 "YAML_VERSION_MINOR=2", "YAML_VERSION_PATCH=5"}
    })
    add_files("$(projectdir)/WeaselSettings/vendor/libyaml/src/reader.c",
              "$(projectdir)/WeaselSettings/vendor/libyaml/src/parser.c",
              "$(projectdir)/WeaselSettings/vendor/libyaml/src/scanner.c")
  target_end()

  target("AppearanceRefreshProbe")
    set_kind("binary")
    set_default(false)
    add_rules("personal.deps", {rime = true})
    add_deps("RimeWithWeasel", "WeaselUI", "WeaselIPC")
    add_links("imm32", "d2d1", "dwrite", "Shcore")
    add_files("$(projectdir)/test/AppearanceRefreshProbe.cpp")
  target_end()

  target("WanxiangProbe")
    set_kind("binary")
    set_default(false)
    add_rules("settings.rime_header")
    add_files("$(projectdir)/test/WanxiangProbe.cpp")
    if not has_config("upstream") then
      add_rules("weasel.test.script")
      add_tests("integration", {group = "wanxiang", script = "TestWanxiang", probe = true})
    end
  target_end()

  target("SandboxImeSmoke")
    set_kind("binary")
    set_default(false)
    add_files("$(projectdir)/test/SandboxImeSmoke.cpp")
    add_syslinks("oleaut32")
  target_end()

  target("LanguageProfileTests")
    set_kind("phony")
    set_default(false)
    add_rules("weasel.test.script")
    add_tests("unit", {group = "unit", script = "TestWeaselLanguageProfile", shell = "powershell"})
  target_end()

  if not has_config("upstream") then
    target("SettingsTests")
      set_kind("phony")
      set_default(false)
      add_deps("SettingsProbe", "AppearanceRefreshProbe", "WeaselDeployer")
      add_rules("weasel.test.script")
      add_tests("integration", {group = "settings", script = "TestWeaselSettings", binary = "SettingsProbe"})
    target_end()

    target("WanxiangResourceTests")
      set_kind("phony")
      set_default(false)
      add_deps("WeaselDeployer")
      add_rules("weasel.test.script")
      add_tests("update", {group = "wanxiang", script = "TestWanxiangResourceUpdate", binary = "WeaselDeployer"})
    target_end()

    if has_config("desktop_tests") then
      target("SettingsGuiTests")
        set_kind("phony")
        set_default(false)
        add_deps("WeaselSettings", "WeaselDeployer")
        add_rules("weasel.test.script")
        local cases = {basic = {}, trial = {"-Trial"}, split = {"-Split"},
                       display = {"-DisplayOnly"}, search = {"-SearchOnly"}}
        if has_config("trial_capture") then
          cases.capture = {"-Trial", "-TrialCapture"}
          cases["split-capture"] = {"-Split", "-TrialCapture"}
        end
        for name, args in pairs(cases) do
          add_tests(name, {group = "desktop", script = "TestWeaselSettingsGui",
                           binary = "WeaselSettings", runargs = args})
        end
      target_end()
    end

    if has_config("package_tests") then
      target("ReleaseTests")
        set_kind("phony")
        set_default(false)
        add_rules("weasel.test.script")
        add_tests("versions", {group = "release", script = "TestPersonalVersions", archives = true})
      target_end()
    end
  end
end

for _, name in ipairs({"verify", "personal-test"}) do
  task(name)
    set_menu {
      usage = "xmake " .. name .. " [--suite=SUITE] [--arch=x86|x64]",
      description = "Compatibility entry point for Weasel tests",
      options = {
        {nil, "suite", "kv", "settings", "settings, gui, wanxiang, resource-update, versions, sandbox-probe"},
        {nil, "arch", "kv", "x64", "Binary architecture (x64 or x86; versions checks both)"},
        {nil, "trial", "k", nil, "Exercise typing in the isolated Settings GUI"},
        {nil, "trial-capture", "k", nil, "Capture trial frames (requires WEASEL_TRIAL_CAPTURE)"},
        {nil, "split", "k", nil, "Exercise split trial layout in the isolated Settings GUI"},
        {nil, "archives", "kv", nil, "Installer directory for the versions suite"}
      }
    }
    on_run(function()
      import("core.base.option")

      local suite, arch = option.get("suite"), option.get("arch")
      local cases = {
        settings = "SettingsTests/integration",
        wanxiang = "WanxiangProbe/integration",
        ["resource-update"] = "WanxiangResourceTests/update",
        versions = "ReleaseTests/versions"
      }
      local probe = suite == "sandbox-probe" and "SandboxImeSmoke"
      assert(cases[suite] or suite == "gui" or probe, "Unknown suite: %s", suite)
      assert(arch == "x86" or arch == "x64", "Use --arch=x86 or --arch=x64")
      local trial, capture, split = option.get("trial"), option.get("trial-capture"), option.get("split")
      local archives = option.get("archives")
      assert(suite == "gui" or not (trial or capture or split), "Trial options require --suite=gui")
      assert(suite == "versions" or not archives, "--archives requires --suite=versions")
      if archives then archives = path.absolute(archives) end
      os.cd(os.projectdir())
      local envs = {XMAKE_CONFIGDIR = path.absolute("build/config/test-" .. arch)}
      local config = {"f", "-p", "windows", "-a", arch, "-m", "release", "--upstream=n"}
      if suite == "gui" then
        table.insert(config, "--desktop_tests=y")
        table.insert(config, capture and "--trial_capture=y" or "--trial_capture=n")
      elseif suite == "versions" then
        table.insert(config, "--package_tests=y")
        if archives then envs.WEASEL_TEST_ARCHIVES = archives end
      end
      local runopts = {envs = envs}
      os.vrunv(os.programfile(), config, runopts)
      if probe then
        os.vrunv(os.programfile(), {"build", probe}, runopts)
        print("Sandbox bundle probe: %s", path.absolute(path.join("build/windows", arch, "release", probe .. ".exe")))
        return
      end
      if suite == "wanxiang" then
        -- Preserve cold-cache behavior, before xmake test takes its project lock.
        os.execv("pwsh", {"-NoProfile", "-File", "tools/wanxiang/Prepare.ps1", "-Offline", "-BuildIndex"})
      end
      local case = cases[suite]
      if suite == "gui" then
        local variant = capture and (split and "split-capture" or "capture")
                        or (split and "split" or trial and "trial" or "basic")
        case = "SettingsGuiTests/" .. variant
      end
      os.execv(os.programfile(), {"test", case}, runopts)
    end)
  task_end()
end
