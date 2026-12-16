local fs = require "bee.filesystem"
local subprocess = require "bee.subprocess"

local luamake, mode, host, dir, target, project, unsigned, lock = ...
assert(select("#", ...) == (lock == "--locked" and 8 or 7), "Invalid APK build arguments")
assert(unsigned == "0" or unsigned == "1", "Expected -android_unsigned 0 or 1")

local payload = project .. "/package"
local sdk = assert(os.getenv "ANDROID_HOME" or os.getenv "ANDROID_SDK_ROOT", "Set ANDROID_HOME to your Android SDK")
local ndk = sdk .. "/ndk/28.2.13676358"
local tools = sdk .. "/build-tools/35.0.0/"
local llvm = ndk .. "/toolchains/llvm/prebuilt/linux-x86_64"
local jar = sdk .. "/platforms/android-35/android.jar"

local function run(args, cwd)
	local process = assert(subprocess.spawn { args, cwd = cwd, searchPath = true })
	assert(process:wait() == 0, args[1] .. " failed")
end

-- The staging directory and debug key are shared by builds of the same output.
if not lock then
	fs.create_directories(fs.path(dir))
	local process = assert(subprocess.spawn {
		"flock", "--no-fork", "--", dir, luamake, "lua", arg[0],
		luamake, mode, host, dir, target, project, unsigned, "--locked",
		searchPath = true,
	})
	os.exit(process:wait())
end

dir = tostring(fs.relative(fs.path(dir), fs.current_path()))
local apk = tostring(fs.absolute(fs.path(dir .. "/unsigned.apk")))
local aligned = dir .. "/aligned.apk"
local output = tostring(fs.path(target) / "soluna-android.apk")
local resources = dir .. "/resources.zip"

local targets = {
	{ abi = "arm64-v8a", arch = "aarch64", machine = 183 },
	{ abi = "x86_64", arch = "x86_64", machine = 62 },
}

local function check_libraries(root)
	local dir = fs.path(root)
	if not fs.exists(dir) then
		return
	end
	local dirs, machines = {}, {}
	for _, t in ipairs(targets) do
		dirs[(dir / t.abi):string()] = true
		machines[t.machine] = t.abi
	end
	local libraries = {}
	-- Match zip -r, which follows links to ABI directories.
	for path in fs.pairs_r(dir, fs.directory_options.follow_directory_symlink) do
		local name = path:filename():string()
		if name:match("%.so$") then
			assert(name:match("^lib.+%.so$"), "Expected lib<name>.so: " .. path:string())
			assert(dirs[path:parent_path():string()], "Invalid APK library path: " .. path:string())
			assert(name ~= "libsoluna_android.so" and name ~= "libc++_shared.so", "APK build provides " .. name)
			libraries[name] = true
		end
	end
	for name in pairs(libraries) do
		for _, t in ipairs(targets) do
			local path = root .. "/" .. t.abi .. "/" .. name
			assert(fs.exists(fs.path(path)), "Missing " .. t.abi .. " library: " .. path)
			local file <close> = assert(io.open(path, "rb"))
			local header = file:read(20)
			local kind, machine
			if header and #header == 20 and header:sub(1, 6) == "\127ELF\2\1" then
				-- ELF64 little-endian e_type and e_machine at offset 16.
				kind, machine = string.unpack("<I2I2", header, 17)
			end
			assert(kind == 3, "Invalid ELF64 shared library: " .. path)
			if machine ~= t.machine then
				local actual = machines[machine] or "ELF machine " .. machine
				error(("Expected %s library, got %s: %s"):format(t.abi, actual, path))
			end
		end
	end
end

assert(fs.is_regular_file(fs.path(payload .. "/main.game")), "Expected file: " .. payload .. "/main.game")
for _, name in ipairs { "AndroidManifest.xml", "resources.arsc", "classes.dex", "res" } do
	assert(not fs.exists(fs.path(payload .. "/" .. name)), "APK build provides " .. name)
end
check_libraries(payload .. "/lib")

-- Only clean up a directory created by this invocation.
local classes
local n = 0
repeat
	n = n + 1
	classes = dir .. "/classes-" .. n
until fs.create_directory(fs.path(classes))
local activity = dir .. "/activity.jar"
run { "javac", "--release", "11", "-classpath", jar, "-d", classes, "src/platform/android/SolunaActivity.java" }
run { "jar", "cf", activity, "-C", classes, "." }
fs.remove_all(fs.path(classes))
run { tools .. "d8", "--min-api", "29", "--lib", jar, "--output", dir, activity }

run { tools .. "aapt2", "compile", "--dir", project .. "/res", "-o", resources }
run {
	tools .. "aapt2", "link", "-I", jar, "--manifest", project .. "/AndroidManifest.xml",
	"--min-sdk-version", "29", "--target-sdk-version", "35",
	"--version-code", "1", "--version-name", "demo", "-o", apk, resources,
	mode == "debug" and "--debug-mode" or nil,
}

local zip_args = { "zip", "-q", "-0", apk, "classes.dex" }
for _, t in ipairs(targets) do
	local abi, arch = t.abi, t.arch
	local lib = "lib/" .. abi .. "/"
	local runtime = lib .. "libsoluna_android.so"
	local cpp = lib .. "libc++_shared.so"
	local builddir = dir .. "/" .. abi
	run {
		luamake, "-os", "android", "-ndk", ndk .. "/", "-arch", arch,
		"-mode", mode, "-builddir", builddir, "-host_lua_dir", host, "libsoluna_android",
	}
	fs.create_directories(fs.path(dir .. "/" .. lib))
	local strip = llvm .. "/bin/llvm-strip"
	local engine = builddir .. "/bin/libsoluna_android.so"
	if mode == "debug" then
		run { "cp", engine, dir .. "/" .. runtime }
	else
		run { strip, "--strip-unneeded", engine, "-o", dir .. "/" .. runtime }
	end
	local syslib = llvm .. "/sysroot/usr/lib/" .. arch .. "-linux-android/"
	run { strip, "--strip-unneeded", syslib .. "libc++_shared.so", "-o", dir .. "/" .. cpp }
	zip_args[#zip_args + 1] = runtime
	zip_args[#zip_args + 1] = cpp
end
run(zip_args, dir)

-- Add game assets last so zip only writes them once.
run({ "zip", "-q", "-r", "-n", ".so:.png:.webp:.ogg", apk, "." }, payload)

run { tools .. "zipalign", "-P", "16", "-f", "4", apk, aligned }

local function publish(file)
	fs.create_directories(fs.path(target))
	run { "mv", "-fT", "--", file, output }
	print((unsigned == "1" and "Unsigned APK: " or "APK: ") .. output)
end

if unsigned == "1" then
	return publish(aligned)
end

local key = os.getenv "ANDROID_DEBUG_KEYSTORE"
if not key then
	key = dir .. "/debug.keystore"
	if not fs.exists(fs.path(key)) then
		run {
			"keytool", "-genkeypair", "-keystore", key, "-alias", "androiddebugkey",
			"-storepass", "android", "-keypass", "android", "-dname", "CN=Android Debug",
			"-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
		}
	end
end
local signed = dir .. "/signed.apk"
run {
	tools .. "apksigner", "sign", "--ks", key, "--ks-key-alias", "androiddebugkey",
	"--ks-pass", "pass:android", "--key-pass", "pass:android", "--v4-signing-enabled", "false",
	"--out", signed, aligned,
}
run { tools .. "apksigner", "verify", signed }
run { tools .. "zipalign", "-c", "-P", "16", "4", signed }
publish(signed)
