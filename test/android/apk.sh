#!/bin/sh
# Run from the repository root with the Android build tools and unzip installed.
set -eu
lm=bin/luamake-bin/bin/linux/luamake
ndk=${ANDROID_HOME:?}/ndk/28.2.13676358
mkdir -p tmp
work=$(mktemp -d tmp/apk.XXXXXX)
trap 'rm -rf "$work"' EXIT
project="$work/test game"
cp -r test/android/sample "$project"
cp -r test/extlua.lua test/extlua "$project/package/"

extension() {
	lib="$project/package/lib/$1"
	mkdir -p "$lib"
	"$lm" -os android -ndk "$ndk/" -arch "$2" -builddir "$work/$1" libsample
	cp "$work/$1/bin/libsample.so" "$lib/"
}

apk() {
	"$lm" -builddir "$work/build" -bindir "$work/bin" -apkdir "$work" -android_unsigned 1 "$@" apk
}

reject() {
	if apk -android_project "$project" > "$work/log" 2>&1; then
		echo "Unexpected success for $1" >&2
		exit 1
	fi
	grep -Fq "$1" "$work/log" || { cat "$work/log"; exit 1; }
	echo "Rejected $1"
}

rm "$project/package/main.game"
mkdir "$project/package/main.game"
reject "Expected file: $project/package/main.game"
rmdir "$project/package/main.game"
cp test/extlua.game "$project/package/main.game"

extension arm64-v8a aarch64
extension x86_64 x86_64
# Test both a linked ABI directory and a regular one.
mv "$project/package/lib/arm64-v8a" "$work/linked"
ln -s "$PWD/$work/linked" "$project/package/lib/arm64-v8a"
# Use compressible contents to check that media files are stored by extension.
for ext in png webp ogg; do
	cp test/extlua.lua "$project/package/media.$ext"
done
apk -android_project "$project"
for ext in png webp ogg; do
	unzip -lv "$work/soluna-android.apk" "media.$ext" | grep -q Stored
done
for abi in arm64-v8a x86_64; do
	path="lib/$abi/libsample.so"
	unzip -p "$work/soluna-android.apk" "$path" | cmp - "$project/package/$path"
	mv "$project/package/$path" "$work/saved.so"
	reject "Missing $abi library: $project/package/$path"
	mv "$work/saved.so" "$project/package/$path"
done
cp "$project/package/lib/arm64-v8a/libsample.so" "$project/package/lib/x86_64/"
reject "Expected x86_64 library, got arm64-v8a: $project/package/lib/x86_64/libsample.so"
printf 'invalid' > "$project/package/lib/x86_64/libsample.so"
reject "Invalid ELF64 shared library: $project/package/lib/x86_64/libsample.so"
mv "$project/package/lib/arm64-v8a" "$project/package/lib/arm64"
rm "$project/package/lib/x86_64/libsample.so"
reject lib/arm64/libsample.so
mv "$project/package/lib/arm64" "$project/package/lib/arm64-v8a"
mv "$project/package/lib/arm64-v8a/libsample.so" "$project/package/lib/arm64-v8a/sample.so"
reject lib/arm64-v8a/sample.so

# Switch back to the default sample in the same output directory.
apk
unzip -p "$work/soluna-android.apk" main.game | cmp - test/android/sample/package/main.game
unzip -p "$work/soluna-android.apk" main.lua | cmp - test/android/sample/package/main.lua
if unzip -Z1 "$work/soluna-android.apk" | grep -Eq 'libsample\.so|^extlua\.lua$'; then
	echo "Stale game files in APK" >&2
	exit 1
fi

# Debug APKs must keep the engine's DWARF sections for native debugging.
apk -mode debug
for abi in arm64-v8a x86_64; do
	unzip -p "$work/soluna-android.apk" "lib/$abi/libsoluna_android.so" > "$work/engine.so"
	"$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" -SW "$work/engine.so" | grep -F '.debug_info '
done
"$ANDROID_HOME/build-tools/35.0.0/aapt2" dump badging "$work/soluna-android.apk" | grep -Fx application-debuggable
