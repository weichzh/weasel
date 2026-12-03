-- Shared toolset selection for the native targets and Boost.Build.
import("core.base.semver")
import("detect.sdks.find_vstudio")

function is_v143(version)
    local minor = tonumber((version or ""):match("^14%.(%d+)"))
    return minor and minor >= 30 and minor <= 44
end

function select_v143()
    if _selected then return _selected end
    local vswhere = path.join(os.getenv("ProgramFiles(x86)"), "Microsoft Visual Studio/Installer/vswhere.exe")
    assert(os.isfile(vswhere), "Install Visual Studio C++ Build Tools with v143, ATL and Windows SDK.")
    local instances = os.iorunv(vswhere, {"-products", "*", "-prerelease", "-property", "installationPath"})
    local versions = {}
    for _, instance in ipairs(instances:split("\n", {plain = true})) do
        for _, dir in ipairs(os.dirs(path.join(instance:trim(), "VC/Tools/MSVC/*"))) do
            local version = path.filename(dir)
            if is_v143(version) then versions[version] = true end
        end
    end
    local candidates = table.keys(versions)
    table.sort(candidates, function (a, b) return semver.compare(a, b) > 0 end)

    for _, version in ipairs(candidates) do
        local installs = find_vstudio({toolset = version}) or {}
        local years = table.keys(installs)
        table.sort(years, function (a, b) return tonumber(a) > tonumber(b) end)
        for _, year in ipairs(years) do
            local envs = installs[year].vcvarsall or {}
            local function usable(arch)
                local env = envs[arch]
                if not env or not is_v143(env.VCToolsVersion) or not env.VCToolsInstallDir
                    or not env.PATH or not env.INCLUDE or not env.LIB then return false end
                local tools = env.VCToolsInstallDir
                return os.isfile(path.join(tools, "bin/Hostx64", arch, "cl.exe"))
                    and os.isfile(path.join(tools, "atlmfc/lib", arch, "atls.lib"))
            end
            if usable("x86") and usable("x64") then
                _selected = {year = year, envs = envs}
                return _selected
            end
        end
    end
    raise("Install the MSVC v143 x86/x64 toolset, matching ATL and Windows SDK (v145 is not supported).")
end
