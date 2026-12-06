// Minimal stand-in for <rex/cvar.h> used only by the offline ADPF tests.
//
// The tests compile the real performance_hint_android.cpp without the SDK's
// cvar/logging dependencies.  The macro forwards the production default to a
// function-local static, so the default-off test still proves the value written
// in the production source.  tools/run_performance_hint_tests.sh runs the same
// translation unit against the real cvar/logging headers in a syntax-only pass.

#pragma once

#include <cstddef>

namespace rex::cvar {
enum class Lifecycle { kInitOnly, kHotReload, kRequiresRestart };
}  // namespace rex::cvar

// Returns the single boolean storage used by the test build.  The default is
// the production default argument, which keeps the default-off assertion honest.
inline bool& PerfHintTestCvarStorage(bool default_val = false) {
  static bool storage = default_val;
  return storage;
}

#define REXCVAR_DEFINE_BOOL(name, default_val, category, desc)                          \
  bool& FLAGS_##name##_storage_() { return PerfHintTestCvarStorage(default_val); }      \
  [[maybe_unused]] static int _cvar_reg_##name = 0

#define REXCVAR_GET(name) (FLAGS_##name##_storage_())
#define REXCVAR_SET(name, value) (FLAGS_##name##_storage_() = (value))