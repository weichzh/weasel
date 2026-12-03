target("RimeWithWeasel")
  set_kind("static")
  if not has_config("upstream") then
    add_deps("native-deps")
    add_rules("personal.release", "personal.deps")
    -- Server and Deployer share one runtime copy per architecture.
    after_build(function(target)
      import("personal_deps", {rootdir = path.join(os.projectdir(), "tools/xmake")})
      local sdk = personal_deps.sdk_dist(target:arch())
      os.cp(path.join(sdk, "lib", "rime.dll"), target:targetdir())
    end)
  end
  add_files("./*.cpp")
  add_rules("use_weaselconstants")

