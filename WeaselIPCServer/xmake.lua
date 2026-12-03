target("WeaselIPCServer")
  set_kind("static")
  if not has_config("upstream") then
    add_deps("native-deps")
    add_rules("personal.deps")
  end
  add_files("./*.cpp")

