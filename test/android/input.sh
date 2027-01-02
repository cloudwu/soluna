#!/bin/sh
# Run the native input handlers on Linux with the NDK declarations.
set -eu
tools=${ANDROID_HOME:?}/ndk/28.2.13676358/toolchains/llvm/prebuilt/linux-x86_64
mkdir -p tmp
work=$(mktemp -d "${TMPDIR:-tmp}/input.XXXXXX")
trap 'rm -rf "$work"' EXIT
# Use the same Lua bytecode and bindings as the Android build.
"$tools/bin/clang" 3rd/lua/onelua.c -lm -o "$work/lua"
"$work/lua" script/lua2c.lua src/lualib/android.lua "$work/android.lua.h"
"$tools/bin/clang" -DMAKE_LIB -c 3rd/lua/onelua.c -o "$work/lua.o"
"$tools/bin/clang" -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections \
	-D__ANDROID__ -D_GNU_SOURCE '-D__INTRODUCED_IN(x)=' '-D__RENAME_IF_FILE_OFFSET64(x)=' \
	-idirafter "$tools/sysroot/usr/include" -Isrc -I3rd -I3rd/lua \
	-I"$work" test/android/input.c "$work/lua.o" -o "$work/input" -pthread -lm
"$work/input"
jar="$ANDROID_HOME/platforms/android-35/android.jar"
javac --release 11 -encoding UTF-8 -cp "$jar" -d "$work" src/platform/android/SolunaActivity.java test/android/InputTest.java
java -ea -cp "$work" org.soluna.InputTest
echo "Android input OK"
