import("core.base.option")
import("personal_msvc")

local boost_name = "boost_1_84_0"
local architectures = {"x86", "x64"}
local boost_libraries = {"atomic", "chrono", "thread", "serialization", "wserialization"}
local rime_files = {"include/rime_api.h", "include/rime_api_deprecated.h",
                    "include/rime_api_stdbool.h", "include/rime_levers_api.h",
                    "lib/rime.lib", "lib/rime.dll"}

function rime_version()
    return assert(io.readfile(path.join(os.projectdir(), "PersonalRelease.props"))
        :match("<LibrimeVersion>%s*([%d.]+)%s*</LibrimeVersion>"), "Missing LibrimeVersion in PersonalRelease.props")
end

function sdk_dist(arch)
    assert(arch == "x86" or arch == "x64", "Dependencies support x86 and x64 only.")
    return path.join(os.projectdir(), "build/sdk", rime_version(), arch, "dist")
end

function boost_root()
    return path.absolute(os.getenv("BOOST_ROOT") or path.join(os.projectdir(), "deps", boost_name),
                         os.projectdir())
end

local function boost_headers_ready(boost)
    local version = io.readfile(path.join(boost, "boost/version.hpp"))
    return version and version:match("#define%s+BOOST_VERSION%s+108400%s")
end

local function boost_libdir(boost, arch)
    local bits = arch == "x64" and "64" or "32"
    local libdir = path.join(boost, "stage/lib")
    for _, name in ipairs(boost_libraries) do
        if not os.isfile(path.join(libdir, "libboost_" .. name .. "-vc143-mt-s-x" .. bits .. "-1_84.lib")) then
            return nil
        end
    end
    return libdir
end

local function sdk_ready(dist)
    for _, file in ipairs(rime_files) do
        if not os.isfile(path.join(dist, file)) then return false end
    end
    return true
end

local function archive(name, url)
    local root = os.projectdir()
    local cached = path.join(root, "deps", name)
    local local_archive = path.join(root, name)
    if os.isfile(local_archive) then return local_archive end
    if os.isfile(cached) then return cached end
    assert(not option.get("offline"), "Missing offline archive: " .. name .. " (place it in the project root or deps/)")
    os.mkdir(path.directory(cached))
    local partial = cached .. ".download"
    os.vrunv("curl.exe", {"-fLSs", "--retry", "2", "-o", partial, url})
    os.mv(partial, cached)
    return cached
end

local function prepare_rime(arch)
    local dist = sdk_dist(arch)
    if sdk_ready(dist) then return end
    local version = rime_version()
    local name = "rime-" .. version .. "-Windows-msvc-" .. arch .. ".7z"
    local file = archive(name, "https://github.com/rime/librime/releases/download/" .. version .. "/" .. name)
    local args = {"-xf", file, "-C", path.directory(dist)}
    for _, member in ipairs(rime_files) do table.insert(args, "dist/" .. member) end
    os.mkdir(path.directory(dist))
    os.vrunv("tar.exe", args)
    assert(sdk_ready(dist), "Incomplete librime SDK in " .. file)
end

local function build_boost(boost, arch)
    local selected = personal_msvc.select_v143()
    local env = selected.envs[arch]
    local b2 = path.join(boost, "b2.exe")
    if not os.isfile(b2) then
        os.vrunv("cmd.exe", {"/d", "/c", ".\\bootstrap.bat", "vc143"}, {
            curdir = boost, envs = selected.envs.x64,
            addenvs = {PATH = path.join(boost, "tools/build/src/engine")}
        })
    end
    -- Boost 1.84's automatic compiler discovery predates VS 2026. Use the
    -- selected compiler and a setup script that pins vcvarsall to v143.
    local configdir = path.join(os.projectdir(), "build/sdk/boost", arch)
    os.mkdir(configdir)
    local setup = path.join(configdir, "vcvars.bat")
    local vcvars = path.join(env.VCInstallDir, "Auxiliary/Build/vcvarsall.bat")
    local compiler = path.join(env.VCToolsInstallDir, "bin/Hostx64", arch, "cl.exe")
    io.writefile(setup, '@call "' .. vcvars .. '" ' .. (arch == "x64" and "amd64" or "amd64_x86")
                        .. " -vcvars_ver=" .. env.VCToolsVersion .. "\r\n")
    local config = path.join(configdir, "project-config.jam")
    io.writefile(config, ('using msvc : 14.3 : "%s" : <setup>"%s" ;\n')
                         :format(compiler:gsub("\\", "/"), setup:gsub("\\", "/")))
    os.vrunv(b2, {"--ignore-site-config", "--user-config=", "--project-config=" .. config,
                  "--build-dir=" .. path.join(configdir, "obj"),
                  "--with-atomic", "--with-chrono", "--with-thread", "--with-serialization",
                  "toolset=msvc-14.3", "architecture=x86", "address-model=" .. (arch == "x64" and "64" or "32"),
                  "variant=release", "threading=multi", "link=static", "runtime-link=static", "stage"},
             {curdir = boost})
    assert(boost_libdir(boost, arch), "Boost.Build did not stage the expected v143 libraries for " .. arch)
end

function prepare(arch)
    local requested = arch and {arch} or architectures
    for _, arch in ipairs(requested) do prepare_rime(arch) end
    local boost = boost_root()
    if not os.isfile(path.join(boost, "boost/version.hpp")) then
        assert(not os.getenv("BOOST_ROOT"), "Boost 1.84.0 headers not found at BOOST_ROOT: " .. boost)
        local file = archive(boost_name .. ".7z", "https://archives.boost.io/release/1.84.0/source/" .. boost_name .. ".7z")
        os.mkdir(path.directory(boost))
        os.vrunv("tar.exe", {"-xf", file, "-C", path.directory(boost)})
    end
    assert(boost_headers_ready(boost), "Expected Boost 1.84.0 at " .. boost)
    for _, arch in ipairs(requested) do
        if not boost_libdir(boost, arch) then build_boost(boost, arch) end
    end
    if arch then return end
    print("Dependencies ready: Boost 1.84.0 (v143), librime %s (x86 and x64)", rime_version())
end

function configure(target)
    local dist = sdk_dist(target:arch())
    local boost = boost_root()
    target:set("includedirs", table.join({boost, path.join(dist, "include")}, target:get("includedirs")))
    target:add("linkdirs", path.join(boost, "stage/lib"), {public = true})
    if target:extraconf("rules", "personal.deps", "rime") then
        target:add("linkdirs", path.join(dist, "lib"), {public = true})
        target:add("links", "rime", {public = true})
    end
end

function check(target)
    local arch = target:arch()
    local boost = boost_root()
    assert(boost_headers_ready(boost) and boost_libdir(boost, arch) and sdk_ready(sdk_dist(arch)),
           "Dependencies missing for " .. arch .. "; run xmake deps [--offline].")
end
