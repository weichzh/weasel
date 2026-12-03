for _, name in ipairs({"dist", "personal-build"}) do
  task(name)
    set_menu {
      usage = "xmake " .. name .. " [--offline] [--compile-only | --data-only]",
      description = "Build Weasel, or only its Wanxiang resource update",
      options = {
        {nil, "offline", "k", nil, "Use cached dependencies and Wanxiang assets"},
        {nil, "compile-only", "k", nil, "Build both architectures without preparing data"},
        {nil, "data-only", "k", nil, "Package Wanxiang data without compiling programs"}
      }
    }
    on_run(function()
      import("core.base.option")
      import("lib.detect.find_tool")
      local compile, data = option.get("compile-only"), option.get("data-only")
      assert(not (compile and data), "Choose --compile-only or --data-only")
      os.cd(os.projectdir())
      local bin = path.absolute("build/windows")
      if not data then
        local args = {"deps"}
        if option.get("offline") then table.insert(args, "--offline") end
        os.execv(os.programfile(), args)
        for _, arch in ipairs({"x86", "x64"}) do
          -- Keep release packaging independent of the developer's active configuration.
          local opt = {envs = {XMAKE_CONFIGDIR = path.absolute("build/config/" .. arch)}}
          os.execv(os.programfile(), {"f", "-p", "windows", "-a", arch, "-m", "release",
                                     "--upstream=n"}, opt)
          os.execv(os.programfile(), {"build", "personal-programs"}, opt)
        end
      end
      if compile then return end

      local nsis = assert(find_tool("makensis", {check = "/VERSION", paths = {"$(env PATH)", path.join(os.getenv("ProgramFiles(x86)"), "NSIS/Bin")}}),
                          "Install NSIS 3 and add makensis to PATH")
      local args = {"-NoProfile", "-File", "tools/wanxiang/Prepare.ps1"}
      if option.get("offline") then table.insert(args, "-Offline") end
      local shared = os.iorunv("pwsh", args):trim()
      local data_version = io.readfile(path.join(shared, "resource-version.txt")):trim()
      local archives = path.absolute("output/archives")
      os.mkdir(archives)
      if not data then
        local version = assert(io.readfile("PersonalRelease.props"):match("<PersonalVersion>([%d.]+)</PersonalVersion>"))
        os.execv(nsis.program, {"/V2", "/DWEASEL_PERSONAL_DATA=" .. shared,
                 "/DPERSONAL_BIN64=" .. path.join(bin, "x64/release"),
                 "/DPERSONAL_BIN32=" .. path.join(bin, "x86/release"),
                 "/DWEASEL_VERSION=" .. version, "/DPRODUCT_VERSION=" .. version, "output/install.nsi"})
      end
      os.execv(nsis.program, {"/V2", "/DWEASEL_PERSONAL_DATA=" .. shared, "tools/wanxiang/DataUpdate.nsi"})
      os.cp(path.join(shared, "wanxiang-lts-zh-hans.gram"), archives)
      print("Wanxiang %s: %s", data_version, archives)
    end)
  task_end()
end
