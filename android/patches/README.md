# Android SDK patches

These patches apply to the pinned ReXGlue 0.10.0 Android tree fetched by
`android/fetch_sdk.sh` (`Gabrick75/fh2-recompiled`, commit
`6f88eeca7782fe8d894462e4f40156485fc9c350`). `fetch_sdk.sh` replaces
`tools/rexglue-sdk-android`, so reapply them after every fetch. Use
`--fuzz=0` so context drift fails loudly.

## Runtime hardening (apply in this order)

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
for p in \
  rexglue-android-thread-name \
  rexglue-android-profile-settings \
  rexglue-android-save-rename \
  rexglue-android-critical-section-warn; do
  patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 < "android/patches/$p.patch"
  patch --forward --fuzz=0 -d "$sdk" -p1 < "android/patches/$p.patch"
done
```

- `rexglue-android-thread-name.patch` — skip the host-side guest-thread rename
  on Android. The `std::string` temporary in `PosixThread::SetName` corrupted a
  Scudo heap chunk shortly after first present in the BioShock 1 port.
- `rexglue-android-profile-settings.patch` — persist INT32/INT64/FLOAT/DOUBLE
  profile settings (constructors plus scalar serialization), and make profile
  saves fail soft on an unwritable content directory or a null host file.
- `rexglue-android-save-rename.patch` — in
  `NtSetInformationFile(XFileRenameInformation)`, strip a leading `\??\` and
  resolve `ObDosDevices` (`0xFFFFFFFD`) relative targets against the source
  file's directory. This is the `Save.tmp` -> `DLContentInfo.pkg` commit path.
- `rexglue-android-critical-section-warn.patch` — report contended
  `RtlEnterCriticalSection` and cross-thread / zero-count
  `RtlLeaveCriticalSection` instead of aborting the guest.

All four were built, installed, and reached `MAIN MENU` via
`tools/reach_menu.sh` on device `30c1f958` (2026-11-20). The game was
force-stopped after each validation. Save/profile behavior itself is not yet
exercised because the current overlay only exposes A/START navigation.

## Other patches

- `turnip-native-bc1-rebind.patch` — Turnip BC1 upload rebind workaround. Apply
  only to a compatible pre-workaround SDK; see `android/README.md`.
- `present-rb-swap-turnip.patch` — diagnostic swap-shader R/B compensation
  toggle for the M53 blue-hue triage; not part of the runtime hardening set.
