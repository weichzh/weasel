target("WeaselIPCServer")
  set_kind("static")
  if has_config("personal") then
    add_rules("personal.deps")
  end
  add_files("./*.cpp")

