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
  target_end()

  target("SandboxImeSmoke")
    set_kind("binary")
    set_default(false)
    add_files("$(projectdir)/test/SandboxImeSmoke.cpp")
    add_syslinks("oleaut32")
  target_end()
end

for _, name in ipairs({"verify", "personal-test"}) do
  task(name)
    set_menu {
      usage = "xmake " .. name .. " [--suite=SUITE] [--arch=x86|x64]",
      description = "Run Weasel tests against existing Xmake release binaries",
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
      local scripts = {
        settings = "TestWeaselSettings",
        gui = "TestWeaselSettingsGui",
        wanxiang = "TestWanxiang",
        ["resource-update"] = "TestWanxiangResourceUpdate",
        versions = "TestPersonalVersions"
      }
      local script = scripts[suite]
      local probe = suite == "sandbox-probe" and "SandboxImeSmoke"
      assert(script or probe, "Unknown suite: %s", suite)
      assert(arch == "x86" or arch == "x64", "Use --arch=x86 or --arch=x64")
      local trial, capture, split = option.get("trial"), option.get("trial-capture"), option.get("split")
      local archives = option.get("archives")
      assert(suite == "gui" or not (trial or capture or split), "Trial options require --suite=gui")
      assert(suite == "versions" or not archives, "--archives requires --suite=versions")
      if archives then archives = path.absolute(archives) end

      os.cd(os.projectdir())
      if probe then
        local opt = {envs = {XMAKE_CONFIGDIR = path.absolute("build/config/test-" .. arch)}}
        os.vrunv(os.programfile(), {"f", "-p", "windows", "-a", arch, "-m", "release"}, opt)
        os.vrunv(os.programfile(), {"build", probe}, opt)
      end
      if not script then
        print("Sandbox bundle probe: %s", path.absolute(path.join("build/windows", arch, "release", probe .. ".exe")))
        return
      end

      local args = {"-NoProfile", "-File", path.absolute("test/" .. script .. ".ps1")}
      if suite == "versions" then
        if archives then table.join2(args, {"-Archives", archives}) end
      else
        table.join2(args, {"-Platform", arch})
      end
      if trial or capture then table.insert(args, "-Trial") end
      if capture then table.insert(args, "-TrialCapture") end
      if split then table.insert(args, "-Split") end
      os.execv("pwsh", args)
    end)
  task_end()
end
