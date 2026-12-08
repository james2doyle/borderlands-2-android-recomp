#!/usr/bin/env bash
# Run offline Java unit tests for the Android launcher, XDVDFS extractor, and config store.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

javac --release 17 -d "$TMP" \
    "$ROOT/android/app/src/main/java/com/borderlands/recomp/XdvdfsExtractor.java" \
    "$ROOT/android/app/src/main/java/com/borderlands/recomp/ConfigStore.java" \
    "$ROOT/android/app/src/main/java/com/borderlands/recomp/TurnipDriverManager.java" \
    "$ROOT/android/app/src/main/java/com/borderlands/recomp/GpuSupport.java" \
    "$ROOT/tests/XdvdfsExtractorTest.java" \
    "$ROOT/tests/ConfigStoreTest.java" \
    "$ROOT/tests/TurnipDriverManagerTest.java" \
    "$ROOT/tests/GpuSupportTest.java"

java -cp "$TMP" XdvdfsExtractorTest
java -cp "$TMP" ConfigStoreTest
java -cp "$TMP" TurnipDriverManagerTest
java -cp "$TMP" GpuSupportTest
