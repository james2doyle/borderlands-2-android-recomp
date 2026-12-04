#!/usr/bin/env bash
# Build, locally sign, and publish a bring-your-own-ISO release APK to GitHub Releases.
#
# Usage:
#   ANDROID_HOME=/opt/android-sdk \
#   ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 \
#   ANDROID_KEYSTORE=/path/to/release.jks \
#   ANDROID_KEYSTORE_PASS=... \
#   ANDROID_KEY_ALIAS=borderlands \
#   bash android/release_apk.sh v1.0.0
set -euo pipefail

TAG="${1:?Usage: android/release_apk.sh <tag> (e.g. v1.0.0)}"
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

export ANDROID_KEYSTORE="${ANDROID_KEYSTORE:-$ROOT/release.jks}"
export ANDROID_KEY_ALIAS="${ANDROID_KEY_ALIAS:-borderlands}"
if [ ! -f "$ANDROID_KEYSTORE" ]; then
    echo "error: keystore not found at $ANDROID_KEYSTORE" >&2
    exit 1
fi
if [ -z "${ANDROID_KEYSTORE_PASS:-}" ]; then
    read -rsp "Keystore password for $ANDROID_KEYSTORE: " ANDROID_KEYSTORE_PASS
    echo
    export ANDROID_KEYSTORE_PASS
fi

bash tools/run_java_tests.sh
sh scripts/check-publish.sh --all

bash android/build_apk.sh

OUT_DIR=$(mktemp -d)
trap 'rm -rf "$OUT_DIR"' EXIT

APK_NAME="borderlands-${TAG}-android-arm64.apk"
cp build/android/borderlands.apk "$OUT_DIR/$APK_NAME"
(cd "$OUT_DIR" && sha256sum "$APK_NAME" > "${APK_NAME}.sha256")
SHA256=$(awk '{print $1}' "$OUT_DIR/${APK_NAME}.sha256")

NOTES=$(cat <<EOF
Android arm64 APK for *Borderlands 2* (Xbox 360, ReXGlue 0.10.0).

**Bring your own game \`.iso\`:** This APK contains the recompiled game code and none of the game's data. On first launch, tap **Select .iso File** and pick your legally dumped Xbox 360 *Borderlands 2* \`.iso\` (Title ID \`0x5454087C\`, \`default.xex\` SHA-256 \`0C30B8D4…\`).

\`${APK_NAME}\` sha256: \`${SHA256}\`
EOF
)

if gh release view "$TAG" >/dev/null 2>&1; then
    gh release upload "$TAG" "$OUT_DIR/$APK_NAME" "$OUT_DIR/${APK_NAME}.sha256" --clobber
else
    gh release create "$TAG" "$OUT_DIR/$APK_NAME" "$OUT_DIR/${APK_NAME}.sha256" \
        --title "$TAG" \
        --notes "$NOTES"
fi
