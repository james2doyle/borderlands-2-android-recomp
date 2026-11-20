#!/usr/bin/env bash
# Fetch the Android-enabled ReXGlue v0.10.0 source tree used by this port.
#
# The tree is the `sdk/` directory of Gabrick75/fh2-recompiled at a pinned
# commit: upstream ReXGlue v0.10.0 (c94f5eb) plus the Android arm64 platform
# layer and ARM memory barriers in the code generator (BSD-3-Clause). Its
# third-party submodules are fetched with that repository's own script.
#
# Usage: android/fetch_sdk.sh
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST=${REXSDK_DIR:-$ROOT/tools/rexglue-sdk-android}
REPO=https://github.com/Gabrick75/fh2-recompiled.git
COMMIT=6f88eeca7782fe8d894462e4f40156485fc9c350

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

echo "== cloning reference SDK =="
git clone --no-checkout --filter=blob:none "$REPO" "$TMP/fh2"
git -C "$TMP/fh2" fetch --depth 1 origin "$COMMIT"
git -C "$TMP/fh2" checkout --detach FETCH_HEAD

echo "== fetching ReXGlue third-party sources (large download) =="
python3 "$TMP/fh2/tools/fetch_thirdparty.py"

echo "== installing SDK into $DEST =="
rm -rf "$DEST"
cp -a "$TMP/fh2/sdk" "$DEST"
du -sh "$DEST"
echo "OK: $DEST"
