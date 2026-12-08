#!/usr/bin/env bash
# Build the Borderlands Android APK (arm64-v8a).
#
# Prerequisites:
#   - ReXGlue v0.10.0 Android-enabled SDK source tree (REXSDK_DIR, or
#     tools/rexglue-sdk-android)
#   - generated/default produced by the host codegen
#   - Android SDK + NDK 29 (ANDROID_HOME, ANDROID_NDK_HOME optional)
#
# Usage: android/build_apk.sh [install]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ANDROID_HOME=${ANDROID_HOME:-/opt/android-sdk}
NDK=${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/29.0.14206865}
BT=${ANDROID_BUILD_TOOLS:-$ANDROID_HOME/build-tools/36.0.0}
JAR=$ANDROID_HOME/platforms/android-36/android.jar
REXSDK=${REXSDK_DIR:-$ROOT/tools/rexglue-sdk-android}
BUILD=$ROOT/build/android
NATIVE=$BUILD/game
STAGE=$BUILD/stage
APK=$BUILD/borderlands.apk
RES=$ROOT/android/app/src/main/res
JOBS=${JOBS:-16}

for f in "$NDK/build/cmake/android.toolchain.cmake" "$JAR" "$BT/aapt2" \
         "$BT/d8" "$BT/zipalign" "$BT/apksigner"; do
    [ -e "$f" ] || { echo "missing: $f" >&2; exit 1; }
done
[ -e "$REXSDK/CMakeLists.txt" ] || { echo "missing ReXGlue SDK: $REXSDK" >&2; exit 1; }
[ -e "$ROOT/generated/default/sources.cmake" ] || {
    echo "generated/default is missing; run codegen first" >&2; exit 1; }

mkdir -p "$NATIVE" "$STAGE/lib/arm64-v8a"

echo "== native build =="
if [ ! -f "$NATIVE/build.ninja" ]; then
    cmake -S "$ROOT/android/app/src/main/cpp" -B "$NATIVE" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=arm64-v8a \
        -DANDROID_PLATFORM=android-29 \
        -DANDROID_STL=c++_shared \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_LIBRARY_OUTPUT_DIRECTORY="$NATIVE/libs" \
        -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$NATIVE/libs" \
        -DREXSDK_DIR="$REXSDK"
fi
cmake --build "$NATIVE" --target main -j"$JOBS"
# libadrenotools hooks for the optional Turnip driver (not linked by main).
cmake --build "$NATIVE" --target main_hook hook_impl file_redirect_hook \
    gsl_alloc_hook -j"$JOBS"

echo "== stage native libraries =="
for name in libmain.so librexruntime.so librexgpu-xenos.so libSDL3.so \
            librex_android_gpu_driver.so; do
    src=$(find "$REXSDK/out/android-arm64" "$NATIVE" -type f -name "$name" | head -1)
    [ -n "$src" ] || { echo "could not find $name in $NATIVE or $REXSDK/out/android-arm64" >&2; exit 1; }
    cp "$src" "$STAGE/lib/arm64-v8a/$name"
    echo "$name <- $src"
done
LIBCXX=$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so
cp "$LIBCXX" "$STAGE/lib/arm64-v8a/"
for name in libmain_hook.so libhook_impl.so libfile_redirect_hook.so libgsl_alloc_hook.so; do
    src=$REXSDK/out/android-arm64/$name
    [ -f "$src" ] || { echo "could not find $src" >&2; exit 1; }
    cp "$src" "$STAGE/lib/arm64-v8a/$name"
done
STRIP=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip
"$STRIP" --strip-unneeded "$STAGE"/lib/arm64-v8a/libmain.so \
    "$STAGE"/lib/arm64-v8a/librexruntime.so \
    "$STAGE"/lib/arm64-v8a/librexgpu-xenos.so \
    "$STAGE"/lib/arm64-v8a/libSDL3.so \
    "$STAGE"/lib/arm64-v8a/librex_android_gpu_driver.so \
    "$STAGE"/lib/arm64-v8a/libmain_hook.so \
    "$STAGE"/lib/arm64-v8a/libhook_impl.so \
    "$STAGE"/lib/arm64-v8a/libfile_redirect_hook.so \
    "$STAGE"/lib/arm64-v8a/libgsl_alloc_hook.so

echo "== java + package =="
rm -rf "$BUILD/classes" "$BUILD/dex" "$BUILD/gen" "$BUILD/res.zip" "$STAGE/classes.dex"
mkdir -p "$BUILD/classes" "$BUILD/dex" "$BUILD/gen"

"$BT/aapt2" compile --dir "$RES" -o "$BUILD/res.zip"
"$BT/aapt2" link -o "$BUILD/base.apk" \
    --manifest "$ROOT/android/app/src/main/AndroidManifest.xml" \
    -I "$JAR" --min-sdk-version 29 --target-sdk-version 36 \
    --java "$BUILD/gen" "$BUILD/res.zip"

SDL_JAVA=$REXSDK/thirdparty/sdl3/android-project/app/src/main/java
javac --release 17 -nowarn -classpath "$JAR" -d "$BUILD/classes" \
    $(find "$SDL_JAVA" "$ROOT/android/app/src/main/java" "$BUILD/gen" -name '*.java')
"$BT/d8" --release --min-api 29 --lib "$JAR" --output "$BUILD/dex" \
    $(find "$BUILD/classes" -name '*.class')
cp "$BUILD/dex/classes.dex" "$STAGE/classes.dex"

cp "$BUILD/base.apk" "$BUILD/unaligned.apk"
(cd "$STAGE" && zip -q -X "$BUILD/unaligned.apk" classes.dex &&
    zip -q -X -0 -r "$BUILD/unaligned.apk" lib)
"$BT/zipalign" -f -P 16 4 "$BUILD/unaligned.apk" "$BUILD/aligned.apk"

if [ -n "${ANDROID_KEYSTORE:-}" ]; then
    "$BT/apksigner" sign \
        --ks "$ANDROID_KEYSTORE" \
        --ks-pass "pass:${ANDROID_KEYSTORE_PASS:?ANDROID_KEYSTORE_PASS is required}" \
        --ks-key-alias "${ANDROID_KEY_ALIAS:?ANDROID_KEY_ALIAS is required}" \
        --key-pass "pass:${ANDROID_KEY_PASS:-$ANDROID_KEYSTORE_PASS}" \
        --out "$APK" "$BUILD/aligned.apk"
else
    KEY=$BUILD/debug.keystore
    if [ ! -f "$KEY" ]; then
        keytool -genkeypair -keystore "$KEY" -storepass android -keypass android \
            -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
            -dname "CN=Android Debug,O=Android,C=US" >/dev/null
    fi
    "$BT/apksigner" sign --ks "$KEY" --ks-pass pass:android --key-pass pass:android \
        --out "$APK" "$BUILD/aligned.apk"
fi
rm -f "$BUILD/unaligned.apk" "$BUILD/aligned.apk" "$BUILD/base.apk"

ls -lh "$APK"
if [ "${1:-}" = "install" ]; then
    adb install -r "$APK"
fi
