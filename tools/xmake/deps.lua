for _, name in ipairs({"deps", "personal-deps"}) do
  task(name)
      set_menu {
          usage = "xmake " .. name .. " [--offline]",
          description = "Prepare Boost and librime for x86 and x64",
          options = {{nil, "offline", "k", nil, "Use only cached dependencies and local archives"}}
      }
      on_run(function()
          import("personal_deps")
          personal_deps.prepare()
      end)
  task_end()
end

rule("personal.deps")
    on_load(function(target)
        import("personal_deps")
        personal_deps.configure(target)
    end)
    before_build(function(target)
        import("personal_deps")
        personal_deps.check(target)
    end)
rule_end()

toolchain("personal.v143")
    set_kind("standalone")
    set_runtimes("MT", "MTd", "MD", "MDd")
    on_check(function(toolchain)
        import("personal_msvc")
        local selected = personal_msvc.select_v143()
        local env = assert(selected.envs[toolchain:arch()], "Weasel builds support x86 and x64 only.")
        toolchain:config_set("vs", selected.year)
        toolchain:config_set("vcvars", env)
        toolchain:config_set("vs_toolset", env.VCToolsVersion)
        toolchain:config_set("vs_sdkver", env.WindowsSDKVersion)
        return true
    end)
    on_load(function(toolchain)
        import("load", {rootdir = path.join(os.programdir(), "toolchains/msvc"), alias = "load_msvc"})
        load_msvc(toolchain)
    end)
toolchain_end()
