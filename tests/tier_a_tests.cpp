// Offline unit tests for the rex-free logic extracted out of the src/ hooks.
//
// These are deliberately dependency-free: no ReXGlue SDK, no guest image, no
// device. Everything exercised here is pure string/address/predicate logic that
// the hooks consult before touching guest memory. Run with tools/run_src_tests.sh.
//
// The guest-memory readers (ReadGuestU32, WalkClassProperties, ...) stay in
// hook_utils.h / ue3_sdk_helpers.h and are NOT covered here; they need a fake
// KernelMemory seam (see docs/AGENTS test tiers).

#include <cstdint>
#include <cstdio>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "cpu_affinity_policy.h"
#include "d3d9_poll_yield.h"
#include "guest_address.h"
#include "guest_strings.h"
#include "hook_predicates.h"

namespace {

int g_passed = 0;
int g_failed = 0;

std::string ShowVal(bool value) { return value ? "true" : "false"; }

std::string ShowVal(std::string_view value) { return "'" + std::string(value) + "'"; }

std::string ShowVal(const char* value) { return ShowVal(std::string_view(value)); }

std::string ShowVal(borderlands::D3D9PollAction action) {
  switch (action) {
    case borderlands::D3D9PollAction::kContinue: return "continue";
    case borderlands::D3D9PollAction::kYield: return "yield";
    case borderlands::D3D9PollAction::kSleep: return "sleep";
  }
  return "<unknown>";
}

template <typename T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>, int> = 0>
std::string ShowVal(T value) {
  return std::to_string(value);
}

template <typename T>
std::string ShowVal(const std::optional<T>& value) {
  return value ? ShowVal(*value) : "<nullopt>";
}

template <typename Actual, typename Expected>
void CheckEq(const Actual& actual, const Expected& expected, const char* actual_expr,
             const char* expected_expr, const char* file, int line) {
  if (actual == expected) {
    ++g_passed;
    return;
  }
  ++g_failed;
  std::fprintf(stderr, "FAIL %s:%d  %s == %s  (got %s, want %s)\n", file, line, actual_expr,
               expected_expr, ShowVal(actual).c_str(), ShowVal(expected).c_str());
}

void CheckTrue(bool value, const char* expr, const char* file, int line) {
  if (value) {
    ++g_passed;
    return;
  }
  ++g_failed;
  std::fprintf(stderr, "FAIL %s:%d  expected true: %s\n", file, line, expr);
}

#define CHECK_EQ(actual, expected) CheckEq((actual), (expected), #actual, #expected, __FILE__, __LINE__)
#define CHECK(expr) CheckTrue((expr), #expr, __FILE__, __LINE__)

// ---------------------------------------------------------------------------
// trim / case-insensitive comparison
// ---------------------------------------------------------------------------

void TestTrimGuestPath() {
  using borderlands::strings::TrimGuestPath;
  CHECK_EQ(TrimGuestPath(""), "");
  CHECK_EQ(TrimGuestPath("   "), "");
  CHECK_EQ(TrimGuestPath(" name.bik "), "name.bik");
  // Guest ANSI strings carry embedded NULs; the trim covers them too.
  const std::string stalled("  name.bik \0", 13);
  CHECK_EQ(TrimGuestPath(stalled), "name.bik");
}

void TestContainsCI() {
  using borderlands::strings::ContainsCI;
  CHECK(ContainsCI(R"(D:\WillowGame\Movies\.bik)", ".bik"));
  CHECK(ContainsCI(R"(D:\WillowGame\Movies\.bik)", ".BIK"));
  CHECK(ContainsCI("menumap", "MENUMAP"));
  CHECK(ContainsCI("abc", ""));
  CHECK_EQ(ContainsCI("ab", "abc"), false);
  // Documents today's breadth: the rewrite gate matches "movies" anywhere in the
  // directory, so Movies2/NotMovies also pass. Tighten only with the gate itself.
  CHECK(ContainsCI(R"(D:\WillowGame\Movies2\.bik)", "movies"));
  CHECK(ContainsCI(R"(D:\NotMovies\.bik)", "movies"));
}

void TestEndsWithCI() {
  using borderlands::strings::EndsWithCI;
  CHECK(EndsWithCI(R"(D:\WillowGame\CookedXbox360\)", "CookedXbox360\\"));
  CHECK(EndsWithCI(R"(D:\WillowGame\cookedxbox360/)", "CookedXbox360/"));
  CHECK(EndsWithCI("abc", ""));
  CHECK_EQ(EndsWithCI("abc", "abcd"), false);
  CHECK_EQ(EndsWithCI("abc", "bc "), false);
}

// ---------------------------------------------------------------------------
// UTF-8 validation of guest strings (xam_content_guard.cpp)
// ---------------------------------------------------------------------------

void TestIsValidUtf8() {
  using borderlands::strings::IsValidUtf8;
  CHECK(IsValidUtf8(""));
  CHECK(IsValidUtf8("Save0001"));
  CHECK(IsValidUtf8("\xC3\xA9"));                  // e acute
  CHECK(IsValidUtf8("\xE2\x82\xAC"));              // euro
  CHECK(IsValidUtf8("\xF0\x9F\x98\x80"));          // emoji
  CHECK(IsValidUtf8(std::string("a\0b", 3)));      // NUL is valid UTF-8

  CHECK_EQ(IsValidUtf8("\xC0\x80"), false);        // overlong 2-byte
  CHECK_EQ(IsValidUtf8("\xE0\x80\xAF"), false);    // overlong 3-byte
  CHECK_EQ(IsValidUtf8("\xED\xA0\x80"), false);    // high surrogate
  CHECK_EQ(IsValidUtf8("\xED\xBF\xBF"), false);    // low surrogate
  CHECK_EQ(IsValidUtf8("\xF4\x90\x80\x80"), false);  // > U+10FFFF
  CHECK_EQ(IsValidUtf8("\xE2\x82"), false);        // truncated
  CHECK_EQ(IsValidUtf8("\x80"), false);            // lone continuation
  CHECK_EQ(IsValidUtf8("\xF8\x88\x80\x80\x80"), false);  // 5-byte lead
  CHECK_EQ(IsValidUtf8("\xFF"), false);
}

void TestHex() {
  using borderlands::strings::Hex;
  CHECK_EQ(Hex(""), "");
  CHECK_EQ(Hex("\xDE\xAD"), "DE AD");
  CHECK_EQ(Hex(std::string("\x00\x0f", 2)), "00 0F");

  const std::string exactly_64(64, 'A');
  CHECK_EQ(Hex(exactly_64).size(), 64u * 3u - 1u);

  const std::string too_long(65, 'A');
  const std::string dumped = Hex(too_long);
  CHECK_EQ(dumped.size(), 64u * 3u - 1u + 4u);  // " ..." suffix
  CHECK_EQ(dumped.substr(dumped.size() - 4), " ...");
}

// ---------------------------------------------------------------------------
// Movie name matching (movies_intro_skip.cpp)
// ---------------------------------------------------------------------------

void TestMovieBasename() {
  using borderlands::strings::MovieBasename;
  CHECK_EQ(MovieBasename(R"(D:\WillowGame\Movies\MegaIntro.bik)"), "MegaIntro");
  CHECK_EQ(MovieBasename("/x/y/startup.BIK"), "startup");
  CHECK_EQ(MovieBasename("  attract.bik  "), "attract");
  CHECK_EQ(MovieBasename("nvidia.bik"), "nvidia");
  CHECK_EQ(MovieBasename("foo.bikx"), "foo.bikx");
  CHECK_EQ(MovieBasename(R"(D:\WillowGame\Movies\)"), "");
}

void TestIsStartupMovieName() {
  using borderlands::strings::IsStartupMovieName;
  for (const char* name :
       {"megaintro", "megaintro_int", "nvidia", "nvidia_int", "startup", "startup_int",
        "2k_logo", "gearbox_logo", "_int"}) {
    CHECK(IsStartupMovieName(name));
  }
  CHECK(IsStartupMovieName("MegaIntro"));
  CHECK(IsStartupMovieName(R"(D:\WillowGame\Movies\NVIDIA_INT.bik)"));
  CHECK(IsStartupMovieName("  gearbox_logo.BIK "));

  // Attract must run for the title/menu transition.
  CHECK_EQ(IsStartupMovieName("Attract"), false);
  CHECK_EQ(IsStartupMovieName(R"(D:\WillowGame\Movies\Attract.bik)"), false);

  // Regression: substring matching on "_int" skipped localized cutscenes.
  CHECK_EQ(IsStartupMovieName("Prologue_INT"), false);
  CHECK_EQ(IsStartupMovieName("MegaIntro2"), false);
  CHECK_EQ(IsStartupMovieName("mega intro"), false);
  CHECK_EQ(IsStartupMovieName(""), false);
}

// ---------------------------------------------------------------------------
// Open-path rewrite (movies_empty_basename_guard.cpp)
// ---------------------------------------------------------------------------

void TestRewriteEmptyMovieBasename() {
  using borderlands::strings::RewriteOpenPath;
  const borderlands::strings::RewritePolicy both{true, true};

  auto rewritten = RewriteOpenPath(R"(D:\WillowGame\Movies\.bik)", both);
  CHECK_EQ(rewritten, std::optional<std::string>(R"(D:\WillowGame\Movies\Attract.bik)"));

  rewritten = RewriteOpenPath("D:/WillowGame/Movies/.bik", both);
  CHECK_EQ(rewritten, std::optional<std::string>("D:/WillowGame/Movies/Attract.bik"));

  // Nested empty basename inside a Movies tree still yields an openable file.
  rewritten = RewriteOpenPath(R"(D:\WillowGame\Movies\Prologue\.bik)", both);
  CHECK_EQ(rewritten, std::optional<std::string>(R"(D:\WillowGame\Movies\Prologue\Attract.bik)"));

  // Gate off, wrong tree, bare basename, unrelated basename.
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\Movies\.bik)", {false, true}),
           std::optional<std::string>{});
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\.bik)", both), std::optional<std::string>{});
  CHECK_EQ(RewriteOpenPath(".bik", both), std::optional<std::string>{});
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\Movies\Foo.bik)", both),
           std::optional<std::string>{});
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\Movies\.bikx)", both),
           std::optional<std::string>{});
  CHECK_EQ(RewriteOpenPath("", both), std::optional<std::string>{});
}

void TestRewriteMenuMap() {
  using borderlands::strings::RewriteOpenPath;
  const borderlands::strings::RewritePolicy both{true, true};

  auto rewritten = RewriteOpenPath(R"(D:\WillowGame\CookedXbox360\MenuMap.umap)", both);
  CHECK_EQ(rewritten,
           std::optional<std::string>(R"(D:\WillowGame\CookedXbox360\Menumap.xxx)"));

  rewritten = RewriteOpenPath("D:/WillowGame/CookedXbox360/MenuMap.umap", both);
  CHECK_EQ(rewritten, std::optional<std::string>("D:/WillowGame/CookedXbox360/Menumap.xxx"));

  // Directory case is preserved; only the basename is re-spelled.
  rewritten = RewriteOpenPath(R"(D:\WillowGame\cookedxbox360\menumap.UMAP)", both);
  CHECK_EQ(rewritten, std::optional<std::string>(R"(D:\WillowGame\cookedxbox360\Menumap.xxx)"));

  // Outside CookedXbox360 the engine path is inserted before the basename.
  rewritten = RewriteOpenPath(R"(D:\WillowGame\MenuMap.umap)", both);
  CHECK_EQ(rewritten, std::optional<std::string>(R"(D:\WillowGame\CookedXbox360\Menumap.xxx)"));
  rewritten = RewriteOpenPath(R"(D:\WillowGame/MenuMap.umap )", both);
  CHECK_EQ(rewritten,
           std::optional<std::string>(R"(D:\WillowGame/CookedXbox360/Menumap.xxx)"));

  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\MenuMap.umap)", {true, false}),
           std::optional<std::string>{});
  // Documents today's behavior: a directory-less open is not rewritten.
  CHECK_EQ(RewriteOpenPath("MenuMap.umap", both), std::optional<std::string>{});
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\ManagerMap.umap)", both),
           std::optional<std::string>{});
}

// ---------------------------------------------------------------------------
// Guest address arithmetic (willow_sdk_layouts.h)
// ---------------------------------------------------------------------------

void TestFieldAddress() {
  using borderlands::FieldAddress;
  uint32_t address = 0;

  CHECK(FieldAddress(0x10000u, 0x0u, address));
  CHECK_EQ(address, 0x10000u);
  CHECK(FieldAddress(0x10000u, 0xFFF0u, address));
  CHECK_EQ(address, 0x1FFF0u);

  CHECK_EQ(FieldAddress(0xFFFFu, 1u, address), false);         // below the guard page
  CHECK_EQ(FieldAddress(0x0u, 0u, address), false);
  CHECK_EQ(FieldAddress(0xFFFFF000u, 0x2000u, address), false);  // would wrap
  CHECK_EQ(FieldAddress(0xFFFFFFFEu, 0x2u, address), false);
  CHECK_EQ(FieldAddress(0x10000u, 0xFFFFFFFFu, address), false);
}

// ---------------------------------------------------------------------------
// CPU pinning policy (thread_affinity.cpp)
// ---------------------------------------------------------------------------

void TestThreadPlacementPolicy() {
  using borderlands::AffinityAction;
  using borderlands::CpuCapacity;
  using borderlands::DecideThreadPlacement;
  using borderlands::LittleCoreMask;
  using borderlands::MatchesThreadPrefix;

  const std::vector<CpuCapacity> cpus = {
      {0, 100}, {1, 200}, {2, 300}, {3, 300},
  };
  CHECK_EQ(LittleCoreMask(cpus, 0xFull), uint64_t{0x1});
  CHECK_EQ(LittleCoreMask(cpus, 0x1ull), uint64_t{0});
  CHECK_EQ(LittleCoreMask({{0, 100}, {1, 100}}, 0x3ull), uint64_t{0});
  CHECK_EQ(LittleCoreMask({{0, 0}, {1, 100}}, 0x3ull), uint64_t{0});

  constexpr std::string_view kLight = "XMA Decoder, Audio Worker, , Vulkan Storage";
  CHECK(MatchesThreadPrefix("XMA Decoder", kLight));
  CHECK(MatchesThreadPrefix("Audio Worker (F8000014)", kLight));
  CHECK(MatchesThreadPrefix("Vulkan Storage", kLight));
  CHECK_EQ(MatchesThreadPrefix("Vulkan Pipelines", kLight), false);
  CHECK_EQ(MatchesThreadPrefix("", kLight), false);

  CHECK(DecideThreadPlacement("XMA Decoder", kLight, 0x1ull, 0xFull) == AffinityAction::kLittle);
  CHECK(DecideThreadPlacement("XMA Decoder", kLight, 0x1ull, 0x1ull) == AffinityAction::kNone);
  CHECK(DecideThreadPlacement("GPU Commands", kLight, 0x1ull, 0xFull) == AffinityAction::kNone);
  CHECK(DecideThreadPlacement("GPU Commands", kLight, 0x1ull, 0x1ull) == AffinityAction::kRestore);
  CHECK(DecideThreadPlacement("XMA Decoder", kLight, 0x0ull, 0xFull) == AffinityAction::kNone);
}

// ---------------------------------------------------------------------------
// D3D9 adaptive busy-poll backoff (d3d9_poll_yield.cpp)
// ---------------------------------------------------------------------------

void TestD3D9AdaptivePollBackoff() {
  using borderlands::D3D9PollAction;
  using borderlands::D3D9PollDecision;
  using borderlands::D3D9PollYieldState;
  using borderlands::NormalizeD3D9PollYieldInterval;
  using borderlands::kD3D9PollYieldBackoffMicros;
  using borderlands::kD3D9PollYieldMaxYields;

  CHECK_EQ(NormalizeD3D9PollYieldInterval(0), 1u);
  CHECK_EQ(NormalizeD3D9PollYieldInterval(-7), 1u);
  CHECK_EQ(NormalizeD3D9PollYieldInterval(16), 16u);
  CHECK_EQ(NormalizeD3D9PollYieldInterval(100000), 4096u);

  // One spin window is interval-1 pure spin calls, then the interval-th busy
  // poll starts the 16-yield burst. The following busy call performs the
  // exponential-backoff sleep.
  auto one_window = [](D3D9PollYieldState& state, int32_t interval)
                         -> borderlands::D3D9PollDecision {
    for (uint32_t i = 0; i < kD3D9PollYieldMaxYields - 1; ++i) {
      CHECK_EQ(state.OnPoll(true, interval).action, D3D9PollAction::kContinue);
    }
    CHECK_EQ(state.OnPoll(true, interval).action, D3D9PollAction::kYield);
    for (uint32_t i = 1; i < kD3D9PollYieldMaxYields; ++i) {
      CHECK_EQ(state.OnPoll(true, interval).action, D3D9PollAction::kYield);
    }
    return state.OnPoll(true, interval);
  };

  D3D9PollYieldState state;
  for (size_t i = 0; i < std::size(kD3D9PollYieldBackoffMicros); ++i) {
    const auto decision = one_window(state, 16);
    CHECK_EQ(decision.action, D3D9PollAction::kSleep);
    CHECK_EQ(decision.sleep_micros, kD3D9PollYieldBackoffMicros[i]);
  }
  // The backoff saturates at the largest interval instead of growing forever.
  CHECK_EQ(one_window(state, 16).sleep_micros, 1000);
  CHECK_EQ(one_window(state, 16).sleep_micros, 1000);

  // A zero result abandons the busy run and restarts from the initial spin
  // window and backoff.
  D3D9PollYieldState reset_state;
  CHECK_EQ(one_window(reset_state, 16).sleep_micros, 50);
  CHECK_EQ(reset_state.OnPoll(false, 16).action, D3D9PollAction::kContinue);
  CHECK_EQ(one_window(reset_state, 16).sleep_micros, 50);

  // Zeroing mid-burst also discards the advanced backoff.
  D3D9PollYieldState mid_burst;
  for (uint32_t i = 0; i < kD3D9PollYieldMaxYields - 1; ++i) {
    mid_burst.OnPoll(true, 16);
  }
  CHECK_EQ(mid_burst.OnPoll(true, 16).action, D3D9PollAction::kYield);
  CHECK_EQ(mid_burst.OnPoll(true, 16).action, D3D9PollAction::kYield);
  CHECK_EQ(mid_burst.OnPoll(false, 16).action, D3D9PollAction::kContinue);
  CHECK_EQ(one_window(mid_burst, 16).sleep_micros, 50);

  // Invalid runtime intervals clamp to a safe bounded window.
  for (int32_t invalid : {0, -1, -7}) {
    D3D9PollYieldState every_poll;
    CHECK_EQ(every_poll.OnPoll(true, invalid).action, D3D9PollAction::kYield);
  }

  // A huge interval clamps to 4096 without overflowing the busy counter.
  D3D9PollYieldState clamped;
  for (uint32_t i = 0; i < 4095; ++i) {
    CHECK_EQ(clamped.OnPoll(true, 100000).action, D3D9PollAction::kContinue);
  }
  CHECK_EQ(clamped.OnPoll(true, 100000).action, D3D9PollAction::kYield);
  for (uint32_t i = 1; i < kD3D9PollYieldMaxYields; ++i) {
    CHECK_EQ(clamped.OnPoll(true, 100000).action, D3D9PollAction::kYield);
  }
  const auto clamped_sleep = clamped.OnPoll(true, 100000);
  CHECK_EQ(clamped_sleep.action, D3D9PollAction::kSleep);
  CHECK_EQ(clamped_sleep.sleep_micros, 50);

  // Hot-reloading a shorter interval mid-spin starts the yield burst on the
  // new boundary without consuming an extra spin or overflowing the counter.
  D3D9PollYieldState reloading;
  CHECK_EQ(reloading.OnPoll(true, 2).action, D3D9PollAction::kContinue);
  CHECK_EQ(reloading.OnPoll(true, 1).action, D3D9PollAction::kYield);
  for (uint32_t i = 1; i < kD3D9PollYieldMaxYields; ++i) {
    CHECK_EQ(reloading.OnPoll(true, 1).action, D3D9PollAction::kYield);
  }
}

// ---------------------------------------------------------------------------
// Movie-stop predicates (load_fail_probe.cpp)
// ---------------------------------------------------------------------------

void TestShouldClearMovieActive() {
  using borderlands::predicates::ShouldClearMovieActive;
  CHECK(ShouldClearMovieActive(true, true, true, 1u));
  CHECK(ShouldClearMovieActive(true, true, true, 3u));

  CHECK_EQ(ShouldClearMovieActive(false, true, true, 1u), false);   // cvar off
  CHECK_EQ(ShouldClearMovieActive(true, false, true, 1u), false);   // not in teardown
  CHECK_EQ(ShouldClearMovieActive(true, true, false, 1u), false);   // no stop APC
  CHECK_EQ(ShouldClearMovieActive(true, true, true, 0u), false);    // already idle
  CHECK_EQ(ShouldClearMovieActive(true, true, true, 0xFFFFFFFFu), false);  // unreadable
}

void TestSyncSkipFrameTarget() {
  using borderlands::predicates::SyncSkipFrameTarget;
  constexpr uint32_t kMarker = 1754380u;

  CHECK_EQ(SyncSkipFrameTarget(kMarker, 9480u, 5u), std::optional<uint32_t>(9478u));
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 100u, 2u), std::optional<uint32_t>(98u));
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 100u, 96u), std::optional<uint32_t>(98u));

  CHECK_EQ(SyncSkipFrameTarget(kMarker + 1u, 9480u, 5u), std::optional<uint32_t>{});  // not MegaIntro
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 99u, 5u), std::optional<uint32_t>{});         // implausible count
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 9480u, 0u), std::optional<uint32_t>{});       // not started
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 9480u, 1u), std::optional<uint32_t>{});
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 100u, 97u), std::optional<uint32_t>(98u));  // last jump
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 100u, 98u), std::optional<uint32_t>{});     // already at EOS

  // Garbage frame counters must not wrap the "already near EOS" test and force a
  // write. Both values are rejected by the unreadable-sentinel/EOS checks.
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 9480u, 0xFFFFFFFFu), std::optional<uint32_t>{});
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 9480u, 0xFFFFFFFEu), std::optional<uint32_t>{});
}

}  // namespace

int main() {
  TestTrimGuestPath();
  TestContainsCI();
  TestEndsWithCI();
  TestIsValidUtf8();
  TestHex();
  TestMovieBasename();
  TestIsStartupMovieName();
  TestRewriteEmptyMovieBasename();
  TestRewriteMenuMap();
  TestFieldAddress();
  TestThreadPlacementPolicy();
  TestD3D9AdaptivePollBackoff();
  TestShouldClearMovieActive();
  TestSyncSkipFrameTarget();

  std::printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
