// Minimal stand-in for <rex/logging.h> used only by the offline ADPF tests.
//
// Counts warn/info calls so the tests can assert the implementation logs
// failures once instead of per frame.

#pragma once

namespace rex::perf_hint_test_log {
inline int& Warnings() {
  static int count = 0;
  return count;
}

inline int& Infos() {
  static int count = 0;
  return count;
}
}  // namespace rex::perf_hint_test_log

#define REXLOG_WARN(...) ++rex::perf_hint_test_log::Warnings()
#define REXLOG_INFO(...) ++rex::perf_hint_test_log::Infos()
#define REXLOG_ERROR(...) ++rex::perf_hint_test_log::Warnings()
#define REXLOG_DEBUG(...) ((void)0)
#define REXLOG_TRACE(...) ((void)0)