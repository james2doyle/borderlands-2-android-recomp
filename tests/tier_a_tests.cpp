// Offline unit tests for the rex-free logic extracted out of the src/ hooks.
//
// These are deliberately dependency-free: no ReXGlue SDK, no guest image, no
// device. Everything exercised here is pure string/address/predicate logic that
// the hooks consult before touching guest memory. Run with tools/run_src_tests.sh.
//
// The guest-memory readers (ReadGuestU32, WalkClassProperties, ...) stay in
// hook_utils.h / ue3_sdk_helpers.h and are NOT covered here; they need a fake
// KernelMemory seam (see docs/AGENTS test tiers).

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <thread>
#include <vector>

#include "cpu_affinity_policy.h"
#include "d3d9_poll_yield.h"
#include "guest_address.h"
#include "guest_strings.h"
#include "hook_predicates.h"
#include "rex/graphics/pipeline/shader/published_value.h"
#include "rex/ui/vulkan/pipeline_cache_storage.h"
#include "spirv_cache_format.h"

namespace {

int g_passed = 0;
int g_failed = 0;

std::string ShowVal(bool value) { return value ? "true" : "false"; }

std::string ShowVal(std::string_view value) { return "'" + std::string(value) + "'"; }

std::string ShowVal(const char* value) { return ShowVal(std::string_view(value)); }

std::string ShowVal(borderlands::spirv_cache::Status status) {
  return borderlands::spirv_cache::ToString(status);
}

std::string ShowVal(borderlands::D3D9PollAction action) {
  switch (action) {
    case borderlands::D3D9PollAction::kContinue: return "continue";
    case borderlands::D3D9PollAction::kYield: return "yield";
    case borderlands::D3D9PollAction::kSleep: return "sleep";
  }
  return "<unknown>";
}

std::string ShowVal(rex::ui::vulkan::PipelineCacheFile::Status status) {
  return rex::ui::vulkan::PipelineCacheFile::StatusToString(status);
}

std::string ShowVal(const std::vector<uint8_t>& value) {
  return "<" + std::to_string(value.size()) + " bytes>";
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

void TestPublishedShaderSnapshot() {
  struct TranslationSnapshot {
    bool valid = false;
    std::vector<uint32_t> spirv;
    std::vector<uint32_t> texture_bindings;
    std::vector<uint32_t> sampler_bindings;
    uint64_t texture_layout_id = 0;
    uint64_t sampler_layout_id = 0;
    bool shader_module_prepared = false;
  };
  using Publication = rex::graphics::PublishedValue<TranslationSnapshot>;
  using Status = Publication::Status;

  Publication publication;
  auto initial = publication.Load();
  CHECK_EQ(static_cast<uint8_t>(initial->status), static_cast<uint8_t>(Status::kPending));
  CHECK(!initial->value.has_value());

  std::atomic<bool> start_reader{false};
  std::atomic<bool> stop_reader{false};
  std::atomic<bool> saw_partial_ready{false};
  std::thread reader([&] {
    while (!start_reader.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    while (!stop_reader.load(std::memory_order_acquire)) {
      auto snapshot = publication.Load();
      if (snapshot->status == Status::kReady &&
          (!snapshot->value || !snapshot->value->valid || snapshot->value->spirv.empty() ||
           snapshot->value->texture_bindings.empty() ||
           snapshot->value->sampler_bindings.empty() || !snapshot->value->texture_layout_id ||
           !snapshot->value->sampler_layout_id || !snapshot->value->shader_module_prepared)) {
        saw_partial_ready.store(true, std::memory_order_release);
      }
    }
  });
  start_reader.store(true, std::memory_order_release);
  for (uint32_t i = 0; i < 1000; ++i) {
    TranslationSnapshot private_result;
    private_result.valid = true;
    private_result.spirv = {0x07230203u, i + 1};
    private_result.texture_bindings = {i + 1};
    private_result.sampler_bindings = {i + 2};
    private_result.texture_layout_id = i + 1;
    private_result.sampler_layout_id = i + 2;
    private_result.shader_module_prepared = true;
    publication.Publish(std::move(private_result));
  }
  stop_reader.store(true, std::memory_order_release);
  reader.join();
  CHECK(!saw_partial_ready.load(std::memory_order_acquire));
  auto ready = publication.Load();
  CHECK_EQ(static_cast<uint8_t>(ready->status), static_cast<uint8_t>(Status::kReady));
  CHECK(ready->value.has_value());
  CHECK(ready->value->valid);
  CHECK(!ready->value->spirv.empty());
  CHECK(!ready->value->texture_bindings.empty());
  CHECK(!ready->value->sampler_bindings.empty());
  CHECK(ready->value->shader_module_prepared);

  Publication failed_publication;
  failed_publication.Fail();
  auto failed = failed_publication.Load();
  CHECK_EQ(static_cast<uint8_t>(failed->status), static_cast<uint8_t>(Status::kFailed));
  CHECK(!failed->value.has_value());
  failed_publication.Publish(TranslationSnapshot{});
  CHECK_EQ(static_cast<uint8_t>(failed_publication.Load()->status),
           static_cast<uint8_t>(Status::kFailed));
}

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

// ---------------------------------------------------------------------------
// Persistent translated-SPIR-V cache format (Phase 2.1)
// ---------------------------------------------------------------------------

void TestSpirvCacheFormat() {
  using borderlands::spirv_cache::Deserialize;
  using borderlands::spirv_cache::DeserializeResult;
  using borderlands::spirv_cache::Entry;
  using borderlands::spirv_cache::Load;
  using borderlands::spirv_cache::Save;
  using borderlands::spirv_cache::Serialize;
  using borderlands::spirv_cache::Status;
  using borderlands::spirv_cache::kMaxFileBytes;
  using borderlands::spirv_cache::kMaxRecords;

  constexpr uint64_t kFingerprint = 0x5A5A1234ULL;
  auto MakeEntry = [](uint64_t ucode, uint64_t modification, bool valid) {
    Entry entry;
    entry.ucode_hash = ucode;
    entry.modification_hash = modification;
    entry.binding_mask = valid ? 3u : 0u;
    entry.valid = valid;
    entry.spirv = {0x07230203u, 0x00010000u, 0x00010000u};
    entry.texture_bindings = {0x00, 0x00, 0x00, 0x00};
    entry.sampler_bindings = {0x00, 0x00, 0x00, 0x00};
    return entry;
  };

  std::vector<Entry> entries = {MakeEntry(0x1111, 0x2222, true),
                                MakeEntry(0x3333, 0x4444, false)};
  Status status = Status::kOk;
  std::vector<uint8_t> bytes = Serialize(entries, kFingerprint, &status);
  CHECK(status == Status::kOk);
  CHECK(!bytes.empty());
  CHECK_EQ(bytes.size() % 4, 0u);

  DeserializeResult result = Deserialize(bytes, kFingerprint);
  CHECK(result.status == Status::kOk);
  CHECK_EQ(result.entries.size(), entries.size());
  CHECK_EQ(result.entries[0].ucode_hash, entries[0].ucode_hash);
  CHECK_EQ(result.entries[0].modification_hash, entries[0].modification_hash);
  CHECK_EQ(result.entries[0].binding_mask, entries[0].binding_mask);
  CHECK_EQ(result.entries[0].valid, entries[0].valid);
  CHECK(result.entries[0].spirv == entries[0].spirv);
  CHECK(result.entries[0].texture_bindings == entries[0].texture_bindings);
  CHECK(result.entries[0].sampler_bindings == entries[0].sampler_bindings);
  CHECK_EQ(result.entries[1].ucode_hash, entries[1].ucode_hash);
  CHECK_EQ(result.entries[1].modification_hash, entries[1].modification_hash);
  CHECK_EQ(result.entries[1].binding_mask, entries[1].binding_mask);
  CHECK_EQ(result.entries[1].valid, entries[1].valid);
  CHECK(result.entries[1].spirv == entries[1].spirv);
  CHECK(result.entries[1].texture_bindings == entries[1].texture_bindings);
  CHECK(result.entries[1].sampler_bindings == entries[1].sampler_bindings);
  CHECK_EQ(result.entries.size(), 2u);
  CHECK_EQ(result.header.record_count, entries.size());
  CHECK_EQ(result.header.payload_bytes, bytes.size() - borderlands::spirv_cache::kHeaderBytes);
  CHECK_EQ(result.header.fingerprint, kFingerprint);

  Status fingerprint_status = Deserialize(bytes, 0x5A5A9999ULL).status;
  CHECK(fingerprint_status == Status::kFingerprintMismatch);

  std::vector<uint8_t> corrupt = bytes;
  corrupt[110] ^= 0x01;
  CHECK(Deserialize(corrupt, kFingerprint).status == Status::kCorruptRecord);

  std::vector<uint8_t> truncated = bytes;
  truncated.resize(20);
  CHECK(Deserialize(truncated, kFingerprint).status == Status::kTruncated);

  std::vector<Entry> duplicates = {MakeEntry(1, 1, true), MakeEntry(1, 1, false)};
  Status duplicate_status = Status::kOk;
  Serialize(duplicates, kFingerprint, &duplicate_status);
  CHECK(duplicate_status == Status::kDuplicateRecord);

  Entry huge = MakeEntry(0x5555, 0x6666, true);
  huge.spirv.assign(4200000, 0x07230203);
  Status huge_status = Status::kOk;
  Serialize({huge}, kFingerprint, &huge_status);
  CHECK(huge_status == Status::kTooLargeRecord);

  std::vector<Entry> many(kMaxRecords + 1);
  Status many_status = Status::kOk;
  Serialize(many, kFingerprint, &many_status);
  CHECK(many_status == Status::kTooManyRecords);

  auto dir = std::filesystem::temp_directory_path() / "bl2-spirv-cache-test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  auto big = dir / "big.spirv";
  {
    std::ofstream create(big, std::ios::binary | std::ios::trunc);
  }
  std::filesystem::resize_file(big, kMaxFileBytes + 1);
  std::vector<Entry> loaded;
  std::string error;
  Status load_status = Load(big, kFingerprint, &loaded, &error);
  CHECK(load_status == Status::kTooLargeFile);

  auto path = dir / "cache.spirv";
  {
    std::ofstream old(path, std::ios::binary | std::ios::trunc);
    old.write("old", 3);
  }

  Entry oversized = MakeEntry(0x7777, 0x8888, true);
  oversized.spirv.assign(4200000, 0x07230203);
  Status oversized_save = Save(path, {oversized}, kFingerprint, &error);
  CHECK_EQ(oversized_save, Status::kTooLargeRecord);

  std::ifstream check(path, std::ios::binary);
  std::string contents((std::istreambuf_iterator<char>(check)),
                       std::istreambuf_iterator<char>());
  check.close();
  CHECK(contents == "old");
  CHECK(!std::filesystem::exists(path.string() + ".tmp"));

  Status save_status = Save(path, {MakeEntry(0x9999, 0xAAAA, true)}, kFingerprint, &error);
  CHECK_EQ(save_status, Status::kOk);
  CHECK(!std::filesystem::exists(path.string() + ".tmp"));

  std::vector<Entry> loaded_entries;
  Status load_status2 = Load(path, kFingerprint, &loaded_entries, &error);
  CHECK(load_status2 == Status::kOk);
  CHECK(loaded_entries.size() == 1);
  CHECK(loaded_entries[0].ucode_hash == 0x9999);

  Status wrong_fingerprint = Load(path, 0xDEAD, &loaded_entries, &error);
  CHECK(wrong_fingerprint == Status::kFingerprintMismatch);

  std::filesystem::remove_all(dir);
}

void TestPipelineCacheStorage() {
  using rex::ui::vulkan::PipelineCacheFile;

  PipelineCacheFile::Identity identity;
  identity.api_version = 0x01030000u;
  identity.vendor_id = 0x5143u;
  identity.device_id = 0x0660u;
  identity.driver_version = 0x6802063u;
  const uint8_t uuid[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
  std::memcpy(identity.pipeline_cache_uuid, uuid, sizeof(uuid));
  CHECK(identity.renderer_abi == PipelineCacheFile::Identity::kRendererAbi);

  // Build the payload as a real VkPipelineCacheHeaderVersionOne:
  //   +0  uint32_t headerSize (32)
  //   +4  uint32_t headerVersion (VK_PIPELINE_CACHE_HEADER_VERSION_ONE = 1)
  //   +8  uint32_t vendorID
  //   +12 uint32_t deviceID
  //   +16 uint8_t  pipelineCacheUUID[16]
  // followed by opaque driver data.
  auto build_driver_payload = [&](uint32_t header_version, uint32_t vendor_id,
                                  uint32_t device_id, const uint8_t* payload_uuid,
                                  uint32_t payload_header_size) {
    std::vector<uint8_t> payload;
    auto append_u32 = [&payload](uint32_t value) {
      payload.push_back(uint8_t(value & 0xFF));
      payload.push_back(uint8_t((value >> 8) & 0xFF));
      payload.push_back(uint8_t((value >> 16) & 0xFF));
      payload.push_back(uint8_t((value >> 24) & 0xFF));
    };
    append_u32(payload_header_size);
    append_u32(header_version);
    append_u32(vendor_id);
    append_u32(device_id);
    payload.insert(payload.end(), payload_uuid, payload_uuid + 16);
    payload.insert(payload.end(), 4, 0xAB);  // Opaque driver data.
    return payload;
  };

  PipelineCacheFile::Header header = PipelineCacheFile::MakeHeader(identity);
  PipelineCacheFile::Header ignored_header{};
  std::vector<uint8_t> ignored_payload;
  std::vector<uint8_t> payload =
      build_driver_payload(1 /* VK_PIPELINE_CACHE_HEADER_VERSION_ONE */, identity.vendor_id,
                           identity.device_id, identity.pipeline_cache_uuid,
                           32 /* sizeof(VkPipelineCacheHeaderVersionOne) */);
  std::vector<uint8_t> file = PipelineCacheFile::Build(header, payload);
  CHECK(file.size() == PipelineCacheFile::kHeaderSize + payload.size());
  CHECK(header.renderer_abi == identity.renderer_abi);

  PipelineCacheFile::Header loaded_header{};
  std::vector<uint8_t> loaded_payload;
  CHECK_EQ(PipelineCacheFile::Parse(file, identity, &loaded_header, &loaded_payload),
           PipelineCacheFile::Status::kOk);
  CHECK(loaded_header == header);
  CHECK_EQ(loaded_payload, payload);

  // A payload whose headerVersion is not VK_PIPELINE_CACHE_HEADER_VERSION_ONE
  // is rejected: the file does not even describe a Vulkan 1.0 pipeline cache
  // header, so it must never reach vkCreatePipelineCache.
  {
    std::vector<uint8_t> bad_version_payload = build_driver_payload(
        2 /* not header version one */, identity.vendor_id, identity.device_id,
        identity.pipeline_cache_uuid, 32);
    std::vector<uint8_t> bad_version_file = PipelineCacheFile::Build(header, bad_version_payload);
    CHECK_EQ(PipelineCacheFile::Parse(bad_version_file, identity, &ignored_header,
                                      &ignored_payload),
             PipelineCacheFile::Status::kCorrupt);
  }

  // Vendor / device / UUID / headerSize mismatches inside the driver header
  // are corrupt too (wrong field offsets must not accidentally validate).
  {
    std::vector<uint8_t> bad_vendor = build_driver_payload(
        1, identity.vendor_id + 1, identity.device_id, identity.pipeline_cache_uuid, 32);
    CHECK_EQ(PipelineCacheFile::Parse(PipelineCacheFile::Build(header, bad_vendor), identity,
                                      &ignored_header, &ignored_payload),
             PipelineCacheFile::Status::kCorrupt);
    std::vector<uint8_t> bad_device = build_driver_payload(
        1, identity.vendor_id, identity.device_id + 1, identity.pipeline_cache_uuid, 32);
    CHECK_EQ(PipelineCacheFile::Parse(PipelineCacheFile::Build(header, bad_device), identity,
                                      &ignored_header, &ignored_payload),
             PipelineCacheFile::Status::kCorrupt);
    std::vector<uint8_t> bad_size = build_driver_payload(
        1, identity.vendor_id, identity.device_id, identity.pipeline_cache_uuid, 28);
    CHECK_EQ(PipelineCacheFile::Parse(PipelineCacheFile::Build(header, bad_size), identity,
                                      &ignored_header, &ignored_payload),
             PipelineCacheFile::Status::kCorrupt);
    uint8_t bad_uuid[16];
    std::memcpy(bad_uuid, identity.pipeline_cache_uuid, sizeof(bad_uuid));
    bad_uuid[0] ^= 0xFF;
    std::vector<uint8_t> bad_uuid_payload =
        build_driver_payload(1, identity.vendor_id, identity.device_id, bad_uuid, 32);
    CHECK_EQ(PipelineCacheFile::Parse(PipelineCacheFile::Build(header, bad_uuid_payload), identity,
                                      &ignored_header, &ignored_payload),
             PipelineCacheFile::Status::kCorrupt);
  }

  // A cache file written by a different renderer ABI generation (or an older
  // file format) is an identity mismatch, not reused: its driver data was
  // compiled from SPIR-V and pipeline layouts the current renderer no longer
  // produces.
  {
    PipelineCacheFile::Identity other_abi = identity;
    other_abi.renderer_abi = identity.renderer_abi + 1;
    CHECK_EQ(PipelineCacheFile::Parse(file, other_abi, &ignored_header, &ignored_payload),
             PipelineCacheFile::Status::kIdentityMismatch);
  }

  // Missing identity is rejected without touching the driver.
  PipelineCacheFile::Identity other = identity;
  other.driver_version += 1;
  CHECK_EQ(PipelineCacheFile::Parse(file, other, &ignored_header, &ignored_payload),
           PipelineCacheFile::Status::kIdentityMismatch);

  // Truncated and corrupt payloads are rejected.
  CHECK_EQ(PipelineCacheFile::Parse(std::vector<uint8_t>(file.begin(), file.begin() + 49),
                                    identity, &ignored_header, &ignored_payload),
           PipelineCacheFile::Status::kCorrupt);
  std::vector<uint8_t> corrupt = file;
  corrupt[PipelineCacheFile::kHeaderSize] = 0;
  CHECK_EQ(PipelineCacheFile::Parse(corrupt, identity, &ignored_header, &ignored_payload),
           PipelineCacheFile::Status::kCorrupt);

  // The identity-qualified cache filename encodes the title and the identity
  // (ABI, API version, vendor/device, driver) so a driver or renderer update
  // starts a fresh file instead of recycling stale driver data.
  {
    const std::string name = PipelineCacheFile::CacheFilename(0x5454087Cu, identity);
    CHECK(name == "5454087C.0001-01030000-5143-0660-06802063.vkpipeline_cache");
    std::string tag;
    PipelineCacheFile::AppendIdentity(tag, other);
    CHECK(tag != name.substr(name.find('.') + 1, tag.size()));
  }

  const auto dir = std::filesystem::temp_directory_path() / "bl2-pipeline-cache-test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  const auto path = dir / "cache.bin";
  PipelineCacheFile::Identity missing;
  PipelineCacheFile::Header missing_header{};
  std::vector<uint8_t> missing_payload;
  CHECK_EQ(PipelineCacheFile::Read(path, identity, &missing_header, &missing_payload),
           PipelineCacheFile::Status::kMissing);

  // A file over the hard cap is refused before being read.
  std::ofstream oversized_file(path, std::ios::binary | std::ios::trunc);
  oversized_file.close();
  std::filesystem::resize_file(path, PipelineCacheFile::kMaxBytes + 1);
  CHECK_EQ(PipelineCacheFile::Read(path, identity, &missing_header, &missing_payload),
           PipelineCacheFile::Status::kTooLarge);

  // Atomic writes keep the previous cache in .old and never leave .tmp behind.
  {
    std::ofstream old_file(path, std::ios::binary | std::ios::trunc);
    old_file.write("old", 3);
  }
  CHECK(PipelineCacheFile::WriteAtomically(path, header, payload));
  CHECK(!std::filesystem::exists(path.string() + ".tmp"));
  std::ifstream old_check(path.string() + ".old", std::ios::binary);
  std::string old_contents((std::istreambuf_iterator<char>(old_check)),
                           std::istreambuf_iterator<char>());
  CHECK_EQ(old_contents, "old");

  PipelineCacheFile::Header loaded_after{};
  std::vector<uint8_t> payload_after;
  CHECK_EQ(PipelineCacheFile::Read(path, identity, &loaded_after, &payload_after),
           PipelineCacheFile::Status::kOk);
  CHECK(loaded_after == header);
  CHECK_EQ(payload_after, payload);

  std::filesystem::remove_all(dir);
}

}  // namespace

int main() {
  TestPublishedShaderSnapshot();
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
  TestSpirvCacheFormat();
  TestPipelineCacheStorage();

  std::printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
