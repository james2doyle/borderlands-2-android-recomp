// Host tests for the Android Performance Hint (ADPF) session state machine.
//
// The production entry points are exercised through a fake NDK API seam on
// Linux.  Nothing here needs an Android device, libandroid.so, or the guest:
// the tests drive the same state transitions the Android build will use
// (session create/update/report/close, thread registration, activity
// generation, and the one-second retry backoff) with a fake clock.
//
// Run with tools/run_performance_hint_tests.sh.

#include <rex/platform/performance_hint.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <thread>
#include <vector>

#include <sys/syscall.h>
#include <unistd.h>

namespace {

using rex::platform::detail::APerformanceHintManager;
using rex::platform::detail::APerformanceHintSession;
using rex::platform::detail::PerformanceHintApi;

int64_t CurrentTid() { return static_cast<int64_t>(::syscall(SYS_gettid)); }

int g_failures = 0;
int g_checks = 0;

#define CHECK(condition)                                                             \
  do {                                                                               \
    ++g_checks;                                                                      \
    if (!(condition)) {                                                              \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);             \
      ++g_failures;                                                                  \
    }                                                                                \
  } while (false)

#define CHECK_EQ(actual, expected)                                                    \
  do {                                                                               \
    ++g_checks;                                                                      \
    const auto actual_value = (actual);                                               \
    const auto expected_value = (expected);                                           \
    if (!(actual_value == expected_value)) {                                          \
      std::printf("  FAIL %s:%d: %s == %s (got %lld, want %lld)\n", __FILE__,         \
                  __LINE__, #actual, #expected, static_cast<long long>(actual_value), \
                  static_cast<long long>(expected_value));                           \
      ++g_failures;                                                                  \
    }                                                                                \
  } while (false)

// ---------------------------------------------------------------------------
// Fake NDK API
// ---------------------------------------------------------------------------

}  // namespace

namespace rex::platform::detail {
struct APerformanceHintManager {};
struct APerformanceHintSession {
  int id = 0;
  int64_t target_ns = 0;
  std::vector<int32_t> threads;
  bool closed = false;
};
}  // namespace rex::platform::detail

namespace {

struct FakeLog {
  int get_manager_calls = 0;
  int create_calls = 0;
  int update_calls = 0;
  int report_calls = 0;
  int report_successes = 0;
  int set_threads_calls = 0;
  int close_calls = 0;
  int null_session_calls = 0;
  // Any call directed at a session that was already closed is a bug: the
  // implementation must reset before reporting.
  int use_after_close = 0;
  int fail_create = 0;
  int fail_update = 0;
  int fail_report = 0;
  int fail_set_threads = 0;

  std::vector<std::vector<int32_t>> created_threads;
  std::vector<int64_t> created_targets;
  std::vector<int64_t> updated_targets;
  std::vector<int64_t> reported_work;
  std::vector<std::vector<int32_t>> set_threads_lists;
  std::vector<APerformanceHintSession*> sessions;
  int next_session_id = 0;
  APerformanceHintManager manager;
};

FakeLog* g_log = nullptr;
int64_t g_now_ns = 0;

int64_t FakeNow() { return g_now_ns; }

APerformanceHintManager* FakeGetManager() {
  ++g_log->get_manager_calls;
  return &g_log->manager;
}

APerformanceHintSession* FakeCreateSession(APerformanceHintManager*, const int32_t* threads,
                                           size_t thread_count, int64_t target_ns) {
  ++g_log->create_calls;
  if (g_log->fail_create > 0) {
    --g_log->fail_create;
    return nullptr;
  }
  auto* session = new APerformanceHintSession();
  session->id = ++g_log->next_session_id;
  session->target_ns = target_ns;
  session->threads.assign(threads, threads + thread_count);
  g_log->created_threads.push_back(session->threads);
  g_log->created_targets.push_back(target_ns);
  g_log->sessions.push_back(session);
  return session;
}

int FakeUpdateTarget(APerformanceHintSession* session, int64_t target_ns) {
  ++g_log->update_calls;
  if (session == nullptr) {
    ++g_log->null_session_calls;
    return -1;
  }
  auto* fake = session;
  if (fake->closed) {
    ++g_log->use_after_close;
    return -1;
  }
  if (g_log->fail_update > 0) {
    --g_log->fail_update;
    return -1;
  }
  fake->target_ns = target_ns;
  g_log->updated_targets.push_back(target_ns);
  return 0;
}

int FakeReportActual(APerformanceHintSession* session, int64_t work_ns) {
  ++g_log->report_calls;
  if (session == nullptr) {
    ++g_log->null_session_calls;
    return -1;
  }
  auto* fake = session;
  if (fake->closed) {
    ++g_log->use_after_close;
    return -1;
  }
  if (g_log->fail_report > 0) {
    --g_log->fail_report;
    return -1;
  }
  ++g_log->report_successes;
  g_log->reported_work.push_back(work_ns);
  return 0;
}

int FakeSetThreads(APerformanceHintSession* session, const int32_t* threads,
                   size_t thread_count) {
  ++g_log->set_threads_calls;
  auto* fake = session;
  if (fake->closed) {
    ++g_log->use_after_close;
    return -1;
  }
  if (g_log->fail_set_threads > 0) {
    --g_log->fail_set_threads;
    return -1;
  }
  fake->threads.assign(threads, threads + thread_count);
  g_log->set_threads_lists.push_back(fake->threads);
  return 0;
}

void FakeCloseSession(APerformanceHintSession* session) {
  ++g_log->close_calls;
  auto* fake = session;
  fake->closed = true;
}

PerformanceHintApi MakeApi(bool has_set_threads) {
  PerformanceHintApi api{};
  api.get_manager = &FakeGetManager;
  api.create_session = &FakeCreateSession;
  api.update_target = &FakeUpdateTarget;
  api.report_actual = &FakeReportActual;
  api.set_threads = has_set_threads ? &FakeSetThreads : nullptr;
  api.close_session = &FakeCloseSession;
  return api;
}

FakeLog g_log_storage;
PerformanceHintApi g_api;

bool SameThreadList(const std::vector<int32_t>& actual,
                    std::initializer_list<int32_t> expected) {
  auto actual_sorted = actual;
  std::sort(actual_sorted.begin(), actual_sorted.end());
  std::vector<int32_t> expected_sorted(expected);
  std::sort(expected_sorted.begin(), expected_sorted.end());
  return actual_sorted == expected_sorted;
}

// Out-of-range accessors keep a failed implementation's diagnostic an
// assertion instead of an out-of-bounds abort.
const std::vector<int32_t>& CreatedThreads(size_t index) {
  static const std::vector<int32_t> kEmpty;
  return index < g_log->created_threads.size() ? g_log->created_threads[index] : kEmpty;
}

int64_t CreatedTarget(size_t index) {
  return index < g_log->created_targets.size() ? g_log->created_targets[index] : 0;
}

int64_t UpdatedTarget(size_t index) {
  return index < g_log->updated_targets.size() ? g_log->updated_targets[index] : 0;
}

int64_t ReportedWork(size_t index) {
  return index < g_log->reported_work.size() ? g_log->reported_work[index] : 0;
}

const std::vector<int32_t>& SetThreadsList(size_t index) {
  static const std::vector<int32_t> kEmpty;
  return index < g_log->set_threads_lists.size() ? g_log->set_threads_lists[index] : kEmpty;
}

APerformanceHintSession* Session(size_t index) {
  return index < g_log->sessions.size() ? g_log->sessions[index] : nullptr;
}

// Installs a fresh fake API, clears all production state, and registers the
// calling (test) thread so the first session has a deterministic member.
void Begin(bool has_set_threads, bool register_thread = true) {
  g_log_storage = FakeLog{};
  g_log = &g_log_storage;
  g_api = MakeApi(has_set_threads);
  rex::platform::testing::InstallApi(&g_api);
  rex::platform::testing::SetClock(FakeNow);
  g_now_ns = 1'000'000'000'000'000'000LL;
  if (register_thread) {
    rex::platform::AddPerformanceHintThread();
  }
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

void DefaultOffDoesNotTouchApi() {
  Begin(/*has_set_threads=*/true);
  // The production CVAR default is false; do not enable it here.
  rex::platform::ReportFrameWork(1'000'000, 16'000'000);

  CHECK_EQ(g_log->get_manager_calls, 0);
  CHECK_EQ(g_log->create_calls, 0);
  CHECK_EQ(g_log->report_calls, 0);
  CHECK_EQ(g_log->close_calls, 0);
  CHECK(g_log->sessions.empty());
  CHECK_EQ(rex::platform::testing::Warnings(), 0);
}

void AbsentApiIsBounded() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::InstallApi(nullptr);  // simulate missing libandroid symbols
  rex::platform::testing::SetEnabled(true);

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->get_manager_calls, 0);
  CHECK_EQ(g_log->create_calls, 0);
  CHECK_EQ(g_log->report_calls, 0);
  CHECK_EQ(rex::platform::testing::Warnings(), 1);

  rex::platform::ReportFrameWork(2'000'000, 16'000'000);
  CHECK_EQ(rex::platform::testing::Warnings(), 1);  // latched, not per frame
  CHECK_EQ(g_log->create_calls, 0);
}

void DisabledDoesNotReport() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->report_calls, 1);

  const int creates = g_log->create_calls;
  const int reports = g_log->report_calls;
  rex::platform::testing::SetEnabled(false);
  rex::platform::ReportFrameWork(2'000'000, 16'000'000);

  CHECK_EQ(g_log->create_calls, creates);
  CHECK_EQ(g_log->report_calls, reports);
  CHECK_EQ(g_log->update_calls, 0);
}

void NoThreadsDoesNotUseANullSession() {
  Begin(/*has_set_threads=*/true, /*register_thread=*/false);
  rex::platform::testing::SetEnabled(true);

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);

  CHECK_EQ(g_log->create_calls, 0);
  CHECK_EQ(g_log->update_calls, 0);
  CHECK_EQ(g_log->report_calls, 0);
  CHECK_EQ(g_log->null_session_calls, 0);
}

void NonPositiveDurationsDoNoWork() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);

  rex::platform::ReportFrameWork(0, 16'000'000);
  rex::platform::ReportFrameWork(-1, 16'000'000);
  rex::platform::ReportFrameWork(1'000'000, 0);
  rex::platform::ReportFrameWork(1'000'000, -1);

  CHECK_EQ(g_log->get_manager_calls, 0);
  CHECK_EQ(g_log->create_calls, 0);
  CHECK_EQ(g_log->update_calls, 0);
  CHECK_EQ(g_log->report_calls, 0);
  CHECK_EQ(g_log->close_calls, 0);
}

void CreatesReportsAndUpdatesTarget() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);
  const int32_t main_tid = static_cast<int32_t>(CurrentTid());

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->created_threads.size(), static_cast<size_t>(1));
  CHECK(SameThreadList(CreatedThreads(0), {main_tid}));
  CHECK_EQ(CreatedTarget(0), static_cast<int64_t>(16'000'000));
  CHECK_EQ(g_log->report_calls, 1);
  CHECK_EQ(g_log->report_successes, 1);
  CHECK_EQ(g_log->reported_work.size(), static_cast<size_t>(1));
  CHECK_EQ(ReportedWork(0), static_cast<int64_t>(1'000'000));
  CHECK_EQ(g_log->close_calls, 0);

  // Same target and threads: reuse the session, no target update.
  rex::platform::ReportFrameWork(2'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->update_calls, 0);
  CHECK_EQ(g_log->report_calls, 2);
  CHECK_EQ(g_log->report_successes, 2);

  // Changed target: update in place and keep the session.
  rex::platform::ReportFrameWork(3'000'000, 20'000'000);
  CHECK_EQ(g_log->update_calls, 1);
  CHECK_EQ(g_log->updated_targets.size(), static_cast<size_t>(1));
  CHECK_EQ(UpdatedTarget(0), static_cast<int64_t>(20'000'000));
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->report_calls, 3);
  CHECK_EQ(g_log->close_calls, 0);
}

void Api14UpdatesThreadsWithoutRecreating() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);
  const int32_t main_tid = static_cast<int32_t>(CurrentTid());

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);
  CHECK(SameThreadList(CreatedThreads(0), {main_tid}));

  std::atomic<int32_t> helper_tid{-1};
  std::atomic<bool> registered{false};
  std::atomic<bool> exit_worker{false};
  std::thread helper([&] {
    helper_tid = static_cast<int32_t>(CurrentTid());
    rex::platform::AddPerformanceHintThread();
    registered.store(true, std::memory_order_release);
    while (!exit_worker.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  });
  while (!registered.load(std::memory_order_acquire)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->set_threads_calls, 1);
  CHECK_EQ(g_log->set_threads_lists.size(), static_cast<size_t>(1));
  CHECK(SameThreadList(SetThreadsList(0), {main_tid, helper_tid.load()}));
  CHECK_EQ(g_log->create_calls, 1); // API 14 reuses the session
  CHECK_EQ(g_log->close_calls, 0);

  exit_worker.store(true, std::memory_order_release);
  helper.join();
  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->set_threads_calls, 2);
  CHECK_EQ(g_log->set_threads_lists.size(), static_cast<size_t>(2));
  CHECK(SameThreadList(SetThreadsList(1), {main_tid}));
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->close_calls, 0);
  CHECK_EQ(g_log->use_after_close, 0);
}

void Api13RecreatesOnThreadChange() {
  Begin(/*has_set_threads=*/false);
  rex::platform::testing::SetEnabled(true);
  const int32_t main_tid = static_cast<int32_t>(CurrentTid());

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->set_threads_calls, 0);

  std::atomic<int32_t> helper_tid{-1};
  std::atomic<bool> registered{false};
  std::atomic<bool> exit_worker{false};
  std::thread helper([&] {
    helper_tid = static_cast<int32_t>(CurrentTid());
    rex::platform::AddPerformanceHintThread();
    registered.store(true, std::memory_order_release);
    while (!exit_worker.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  });
  while (!registered.load(std::memory_order_acquire)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->set_threads_calls, 0); // API 13 has no setThreads
  CHECK_EQ(g_log->create_calls, 2); // recreate to pick up the new thread
  CHECK(SameThreadList(CreatedThreads(1), {main_tid, helper_tid.load()}));
  CHECK_EQ(g_log->close_calls, 1);

  exit_worker.store(true, std::memory_order_release);
  helper.join();
  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 3);
  CHECK(SameThreadList(CreatedThreads(2), {main_tid}));
  CHECK_EQ(g_log->close_calls, 2);
  CHECK_EQ(g_log->use_after_close, 0);
}

void PauseResumeDiscardsFirstSample() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  const int reports = g_log->report_calls;
  CHECK_EQ(reports, 1);
  CHECK_EQ(g_log->create_calls, 1);

  rex::platform::SetPerformanceHintActive(false);
  rex::platform::ReportFrameWork(2'000'000, 16'000'000);
  CHECK_EQ(g_log->report_calls, reports); // pause discards the transition sample
  CHECK_EQ(g_log->close_calls, 1);        // and closes the session

  rex::platform::ReportFrameWork(3'000'000, 16'000'000);
  CHECK_EQ(g_log->report_calls, reports); // still paused: no report
  CHECK_EQ(g_log->close_calls, 1);

  rex::platform::SetPerformanceHintActive(true);
  rex::platform::ReportFrameWork(4'000'000, 16'000'000);
  CHECK_EQ(g_log->report_calls, reports); // first post-resume sample is discarded

  rex::platform::ReportFrameWork(5'000'000, 16'000'000);
  CHECK_EQ(g_log->report_calls, reports + 1);
  CHECK_EQ(g_log->create_calls, 2); // fresh session after the lifecycle transition
  CHECK_EQ(g_log->close_calls, 1);
  CHECK_EQ(g_log->use_after_close, 0);
}

void CreationFailureRetriesAfterOneSecond() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);
  g_log->fail_create = 1;

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->report_calls, 0);
  CHECK_EQ(g_log->report_successes, 0);
  CHECK_EQ(g_log->close_calls, 0);
  CHECK(rex::platform::testing::Warnings() >= 1);
  const int warnings = rex::platform::testing::Warnings();

  g_now_ns += 999'999'999;
  rex::platform::ReportFrameWork(2'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1); // still backing off
  CHECK_EQ(g_log->report_calls, 0);
  CHECK_EQ(rex::platform::testing::Warnings(), warnings); // no warning spam

  g_now_ns += 1; // exactly one second after the failed attempt
  rex::platform::ReportFrameWork(3'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 2);
  CHECK_EQ(g_log->report_calls, 1);
  CHECK_EQ(g_log->report_successes, 1);
  CHECK_EQ(g_log->close_calls, 0);
}

void TargetUpdateFailureResetsWithoutFalseSuccess() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);
  CHECK_EQ(g_log->report_calls, 1);
  APerformanceHintSession* const first = Session(0);
  CHECK(first != nullptr);

  g_log->fail_update = 1;
  g_now_ns += 1'000'000'000;
  rex::platform::ReportFrameWork(2'000'000, 20'000'000);
  CHECK_EQ(g_log->update_calls, 1);
  CHECK_EQ(g_log->report_calls, 1); // no report after the failed update
  CHECK_EQ(g_log->close_calls, 1);
  CHECK(first == nullptr || first->closed);
  CHECK_EQ(g_log->use_after_close, 0);
  CHECK_EQ(g_log->create_calls, 1); // not recreated during the backoff

  rex::platform::ReportFrameWork(3'000'000, 20'000'000);
  CHECK_EQ(g_log->report_calls, 1);
  CHECK_EQ(g_log->create_calls, 1);

  g_now_ns += 1'000'000'000;
  rex::platform::ReportFrameWork(4'000'000, 20'000'000);
  CHECK_EQ(g_log->create_calls, 2);
  CHECK_EQ(CreatedTarget(1), static_cast<int64_t>(20'000'000));
  APerformanceHintSession* const second = Session(1);
  CHECK(second != nullptr);
  CHECK(second != first);
  if (second) {
    CHECK(!second->closed);
  }
  CHECK_EQ(g_log->report_calls, 2);
  CHECK_EQ(g_log->report_successes, 2);
  CHECK_EQ(g_log->use_after_close, 0);
}

void ReportFailureResetsAndRecreates() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->report_successes, 1);
  APerformanceHintSession* const first = Session(0);
  CHECK(first != nullptr);

  g_log->fail_report = 1;
  rex::platform::ReportFrameWork(2'000'000, 16'000'000);
  CHECK_EQ(g_log->report_calls, 2); // one attempted, one failed
  CHECK_EQ(g_log->report_successes, 1);
  CHECK_EQ(g_log->close_calls, 1);
  CHECK(first == nullptr || first->closed);
  CHECK_EQ(g_log->use_after_close, 0);
  CHECK_EQ(g_log->create_calls, 1);

  rex::platform::ReportFrameWork(3'000'000, 16'000'000);
  CHECK_EQ(g_log->report_calls, 2); // backing off
  CHECK_EQ(g_log->create_calls, 1);

  g_now_ns += 1'000'000'000;
  rex::platform::ReportFrameWork(4'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 2);
  APerformanceHintSession* const second = Session(1);
  CHECK(second != nullptr);
  CHECK(second != first);
  if (second) {
    CHECK(!second->closed);
  }
  CHECK_EQ(g_log->report_calls, 3);
  CHECK_EQ(g_log->report_successes, 2);
  CHECK_EQ(g_log->use_after_close, 0);
}

void SetThreadsFailureRecreates() {
  Begin(/*has_set_threads=*/true);
  rex::platform::testing::SetEnabled(true);
  const int32_t main_tid = static_cast<int32_t>(CurrentTid());

  rex::platform::ReportFrameWork(1'000'000, 16'000'000);
  CHECK_EQ(g_log->create_calls, 1);

  std::atomic<int32_t> helper_tid{-1};
  std::atomic<bool> registered{false};
  std::atomic<bool> exit_worker{false};
  std::thread helper([&] {
    helper_tid = static_cast<int32_t>(CurrentTid());
    rex::platform::AddPerformanceHintThread();
    registered.store(true, std::memory_order_release);
    while (!exit_worker.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  });
  while (!registered.load(std::memory_order_acquire)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  g_log->fail_set_threads = 1;
  rex::platform::ReportFrameWork(2'000'000, 16'000'000);
  CHECK_EQ(g_log->set_threads_calls, 1);
  CHECK_EQ(g_log->create_calls, 2);
  CHECK_EQ(g_log->close_calls, 1);
  CHECK_EQ(g_log->created_threads.size(), static_cast<size_t>(2));
  CHECK(SameThreadList(CreatedThreads(1), {main_tid, helper_tid.load()}));
  CHECK_EQ(g_log->report_calls, 2);
  CHECK_EQ(g_log->use_after_close, 0);

  g_log->fail_set_threads = 0;
  g_now_ns += 1'000'000'000;
  rex::platform::ReportFrameWork(3'000'000, 16'000'000);
  // The recreation already installed the current thread list, so recovery
  // needs neither setThreads nor another create.
  CHECK_EQ(g_log->set_threads_calls, 1);
  CHECK_EQ(g_log->create_calls, 2);
  CHECK_EQ(g_log->report_calls, 3);
  CHECK_EQ(g_log->use_after_close, 0);

  exit_worker.store(true, std::memory_order_release);
  helper.join();
}

// ---------------------------------------------------------------------------
// Runner
// ---------------------------------------------------------------------------

struct TestCase {
  const char* name;
  void (*fn)();
};

constexpr TestCase kTests[] = {
    {"default_off_does_not_touch_api", DefaultOffDoesNotTouchApi},
    {"absent_api_is_bounded", AbsentApiIsBounded},
    {"disabled_does_not_report", DisabledDoesNotReport},
    {"no_threads_does_not_use_a_null_session", NoThreadsDoesNotUseANullSession},
    {"nonpositive_durations_do_no_work", NonPositiveDurationsDoNoWork},
    {"creates_reports_and_updates_target", CreatesReportsAndUpdatesTarget},
    {"api14_updates_threads_without_recreating", Api14UpdatesThreadsWithoutRecreating},
    {"api13_recreates_on_thread_change", Api13RecreatesOnThreadChange},
    {"pause_resume_discards_first_sample", PauseResumeDiscardsFirstSample},
    {"creation_failure_retries_after_one_second", CreationFailureRetriesAfterOneSecond},
    {"target_update_failure_resets_without_false_success",
     TargetUpdateFailureResetsWithoutFalseSuccess},
    {"report_failure_resets_and_recreates", ReportFailureResetsAndRecreates},
    {"set_threads_failure_recreates", SetThreadsFailureRecreates},
};

}  // namespace

int main() {
  for (const auto& test : kTests) {
    const int failures_before = g_failures;
    std::printf("[ TEST ] %s ... ", test.name);
    std::fflush(stdout);
    test.fn();
    if (g_failures == failures_before) {
      std::printf("PASS\n");
    } else {
      std::printf("FAIL\n");
    }
  }

  std::printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}