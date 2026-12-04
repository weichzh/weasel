target("WeaselSettings")
  set_kind("binary")
  set_default(false)
  set_languages("c++20")
  add_rules("personal.release", "settings.rime_header")
  if has_config("trial_capture") then
    add_defines("WEASEL_TRIAL_CAPTURE")
  end
  add_deps("WeaselUI")

  add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN", "YAML_DECLARE_STATIC")
  add_includedirs("vendor/libyaml/include")
  add_files("Main.cpp", "SettingIndex.cpp", "Settings.cpp", "Trial.cpp", "CandidatePreview.cpp", "RimeOptions.cpp", "RimePages.cpp", "Skins.cpp", "SkinEditor.cpp", "Yaml.cpp")
  add_files("WeaselSettings.rc", "WeaselSettings.manifest")

  add_files("vendor/libyaml/src/api.c", {
    defines = {'YAML_VERSION_STRING="0.2.5"', "YAML_VERSION_MAJOR=0",
               "YAML_VERSION_MINOR=2", "YAML_VERSION_PATCH=5"}
  })
  add_files("vendor/libyaml/src/reader.c",
            "vendor/libyaml/src/parser.c",
            "vendor/libyaml/src/scanner.c")

  add_ldflags("/SUBSYSTEM:WINDOWS", {force = true})
  add_syslinks("comctl32", "comdlg32", "shell32", "advapi32", "imm32", "ole32",
               "user32", "gdi32", "d2d1", "dwrite", "d3d11", "dxgi", "dcomp", "shcore")
target_end()

target("SettingIndexTest")
  set_kind("binary")
  set_default(false)
  add_tests("unit", {group = "unit"})
  on_test(function(target, opt)
    local work = os.tmpfile()
    os.mkdir(work)
    local status, err = os.execv(target:targetfile(), {work}, {try = true})
    if status ~= 0 then
      opt.errors = err or ("SettingIndexTest exited with " .. tostring(status))
      print("Work directory (kept on failure): " .. work)
      return false
    end
    os.rm(work)
    return true
  end)
  set_languages("c++20")
  add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN", "YAML_DECLARE_STATIC")
  add_includedirs("vendor/libyaml/include")
  add_files("../test/SettingIndexTest.cpp", "SettingIndex.cpp", "Yaml.cpp")
  add_files("vendor/libyaml/src/api.c", {
    defines = {'YAML_VERSION_STRING="0.2.5"', "YAML_VERSION_MAJOR=0",
               "YAML_VERSION_MINOR=2", "YAML_VERSION_PATCH=5"}
  })
  add_files("vendor/libyaml/src/reader.c", "vendor/libyaml/src/parser.c",
            "vendor/libyaml/src/scanner.c")
target_end()
