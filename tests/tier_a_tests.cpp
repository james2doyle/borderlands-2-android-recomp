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
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>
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
#include "ring_progress_wait.h"
#if defined(__linux__)
#include "ring_progress_wait_linux.h"
#endif
#include "rex/platform/performance_hint.h"
#include "rex/graphics/pipeline/shader/published_value.h"
#include "rex/graphics/pipeline/shader/relaxed_precision_policy.h"
#include "rex/graphics/pipeline/shader/spirv_translation_snapshot.h"
#include "rex/graphics/pipeline/texture/eviction_budget.h"
#include "rex/graphics/vulkan/atalho_direct_eligibility.h"
#include "rex/graphics/vulkan/atalho_depth_scale.h"
#include "rex/graphics/vulkan/atalho_partial_stamp.h"
#include "rex/graphics/vulkan/atalho_swap.h"
#include "rex/graphics/vulkan/atalho_fixed16_eligibility.h"
#include "rex/graphics/vulkan/cache_recovery.h"
#include "rex/graphics/vulkan/descriptor_upload_cache.h"
#include "rex/graphics/vulkan/desenho_breakdown.h"
#include "rex/graphics/vulkan/pipeline_skip_policy.h"
#include "rex/graphics/vulkan/presentation_hold.h"
#include "rex/graphics/vulkan/rt_extent_align.h"
#include "rex/graphics/vulkan/stencil_pass_epoch.h"
#include "rex/graphics/vulkan/transfer_guest_pass.h"
#include "rex/graphics/vulkan/transfer_load_coverage.h"
#include "rex/graphics/vulkan/transfer_skip_eligibility.h"
#include "rex/ui/present_scale.h"
#include "rex/ui/vulkan/pipeline_cache_storage.h"
#include "spirv_cache_format.h"
#include "ue3_system_settings_logic.h"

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

std::string ShowVal(rex::graphics::vulkan::StencilLoadOp op) {
  switch (op) {
    case rex::graphics::vulkan::StencilLoadOp::kLoad: return "load";
    case rex::graphics::vulkan::StencilLoadOp::kDontCare: return "dont_care";
  }
  return "<unknown load op>";
}

std::string ShowVal(rex::graphics::vulkan::StencilStoreOp op) {
  switch (op) {
    case rex::graphics::vulkan::StencilStoreOp::kStore: return "store";
    case rex::graphics::vulkan::StencilStoreOp::kNone: return "none";
    case rex::graphics::vulkan::StencilStoreOp::kDontCare: return "dont_care";
  }
  return "<unknown store op>";
}

std::string ShowVal(rex::graphics::vulkan::StencilPassState state) {
  switch (state) {
    case rex::graphics::vulkan::StencilPassState::kClosed: return "closed";
    case rex::graphics::vulkan::StencilPassState::kStencilInactive: return "inactive";
    case rex::graphics::vulkan::StencilPassState::kStencilActive: return "active";
  }
  return "<unknown stencil state>";
}

std::string ShowVal(rex::ui::vulkan::PipelineCacheFile::Status status) {
  return rex::ui::vulkan::PipelineCacheFile::StatusToString(status);
}

std::string ShowVal(rex::graphics::vulkan::PipelineMissingAction action) {
  switch (action) {
    case rex::graphics::vulkan::PipelineMissingAction::kSkipDraw: return "skip";
    case rex::graphics::vulkan::PipelineMissingAction::kCompileSynchronously: return "sync";
  }
  return "<unknown missing action>";
}

std::string ShowVal(rex::graphics::vulkan::DesenhoBucket bucket) {
  switch (bucket) {
    case rex::graphics::vulkan::DesenhoBucket::kDepthOnly: return "depth_only";
    case rex::graphics::vulkan::DesenhoBucket::kSceneColor: return "scene_color";
    case rex::graphics::vulkan::DesenhoBucket::kPost2d: return "post_2d";
    case rex::graphics::vulkan::DesenhoBucket::kOther: return "other";
    case rex::graphics::vulkan::DesenhoBucket::kCount: return "count";
  }
  return "<unknown desenho bucket>";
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

void TestSpirvTranslationSnapshotPublication() {
  // Mirror of the fields consolidated into the production snapshots
  // (SpirvShader::BindingsSnapshot + VulkanTranslation::TranslationSnapshot).
  // The concrete SpirvShader/VulkanShader types pull in Vulkan/SPIR-V SDK
  // headers that cannot build in this offline harness, so - like
  // TestPublishedShaderSnapshot above - this exercises the exact production
  // publication holder (SpirvTranslationSnapshotPublication) that
  // SpirvShader/VulkanShader readers and writers go through, with encoded
  // binding records standing in for the bitfield structs.
  struct Snapshot {
    bool valid = false;
    uint32_t error_count = 0;
    std::vector<uint8_t> spirv_binary;
    std::vector<uint32_t> texture_bindings;
    std::vector<uint32_t> sampler_bindings;
    uint32_t used_texture_mask = 0;
    uint64_t texture_layout_uid = 0;
    uint64_t sampler_layout_uid = 0;
    bool shader_module_prepared = false;
    uint64_t shader_module = 0;
  };
  using Publication = rex::graphics::SpirvTranslationSnapshotPublication<Snapshot>;

  auto MakeSnapshot = [](uint64_t tag) {
    Snapshot snapshot;
    snapshot.valid = true;
    snapshot.spirv_binary = {uint8_t(tag & 0xFF), uint8_t((tag >> 8) & 0xFF), 0x03, 0x02};
    snapshot.texture_bindings = {uint32_t(tag)};
    snapshot.sampler_bindings = {uint32_t(tag ^ 0x5A5Au)};
    snapshot.used_texture_mask = 0x100u | uint32_t(tag);
    snapshot.texture_layout_uid = tag;
    snapshot.sampler_layout_uid = tag + 1000;
    snapshot.shader_module_prepared = true;
    snapshot.shader_module = tag + 2000;
    return snapshot;
  };
  auto IsConsistentWithTag = [](const Snapshot& snapshot, uint64_t tag) {
    return snapshot.valid && snapshot.error_count == 0 && snapshot.spirv_binary.size() == 4 &&
           snapshot.spirv_binary[0] == uint8_t(tag & 0xFF) &&
           snapshot.spirv_binary[1] == uint8_t((tag >> 8) & 0xFF) &&
           snapshot.texture_bindings.size() == 1 && snapshot.texture_bindings[0] == tag &&
           snapshot.sampler_bindings.size() == 1 &&
           snapshot.sampler_bindings[0] == uint32_t(tag ^ 0x5A5Au) &&
           snapshot.used_texture_mask == (0x100u | uint32_t(tag)) &&
           snapshot.texture_layout_uid == tag && snapshot.sampler_layout_uid == tag + 1000 &&
           snapshot.shader_module_prepared && snapshot.shader_module == tag + 2000;
  };
  // The reader-side defaulting production getters apply when no snapshot is
  // ready: empty bindings/binary, zero mask and layout UIDs, not valid.
  auto ReaderSeesDefaults = [](Publication& publication) {
    const Snapshot* snapshot = publication.ReadyValueOrNull();
    return snapshot == nullptr;
  };

  // Unpublished: pending, not terminal, readers get empty/default state.
  {
    Publication publication;
    CHECK(publication.IsPending());
    CHECK(!publication.IsReady());
    CHECK(!publication.IsFailed());
    CHECK(!publication.IsTerminal());
    CHECK(ReaderSeesDefaults(publication));
    CHECK(publication.Load()->value == std::nullopt);
  }

  // Concurrent publication rounds: the writer builds the snapshot privately
  // field by field (yielding between fields, as a translator/worker would)
  // and publishes once. The reader must only ever observe the pending state
  // or the complete, tag-consistent snapshot - never a ready-but-partial
  // one (valid with empty SPIR-V/bindings, bindings without layout UIDs,
  // a binary without its shader module, and so on).
  for (uint64_t round = 1; round <= 100; ++round) {
    Publication publication;
    std::atomic<bool> stop_reader{false};
    std::atomic<bool> saw_partial_ready{false};
    std::atomic<bool> saw_ready{false};
    std::thread reader([&] {
      while (!stop_reader.load(std::memory_order_acquire)) {
        if (const Snapshot* snapshot = publication.ReadyValueOrNull()) {
          saw_ready.store(true, std::memory_order_release);
          if (!IsConsistentWithTag(*snapshot, round)) {
            saw_partial_ready.store(true, std::memory_order_release);
          }
        } else if (publication.IsFailed()) {
          saw_partial_ready.store(true, std::memory_order_release);
        }
      }
    });

    Snapshot private_result;
    private_result.valid = true;
    std::this_thread::yield();
    private_result.spirv_binary = {uint8_t(round & 0xFF), uint8_t((round >> 8) & 0xFF), 0x03,
                                   0x02};
    std::this_thread::yield();
    private_result.texture_bindings = {uint32_t(round)};
    private_result.sampler_bindings = {uint32_t(round ^ 0x5A5Au)};
    private_result.used_texture_mask = 0x100u | uint32_t(round);
    std::this_thread::yield();
    private_result.texture_layout_uid = round;
    private_result.sampler_layout_uid = round + 1000;
    private_result.shader_module_prepared = true;
    private_result.shader_module = round + 2000;
    CHECK(ReaderSeesDefaults(publication));
    publication.Publish(std::move(private_result));

    while (!saw_ready.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    stop_reader.store(true, std::memory_order_release);
    reader.join();

    CHECK(!saw_partial_ready.load(std::memory_order_acquire));
    CHECK(saw_ready.load(std::memory_order_acquire));
    CHECK(publication.IsReady());
    CHECK(publication.IsTerminal());
    const Snapshot* ready = publication.ReadyValueOrNull();
    CHECK(ready != nullptr);
    CHECK(IsConsistentWithTag(*ready, round));
  }

  // Failed translation: terminal failed snapshot with default/empty reader
  // state, and publication attempts afterwards cannot revive it.
  {
    Publication publication;
    std::atomic<bool> saw_ready{false};
    std::atomic<bool> saw_failed{false};
    std::atomic<bool> stop_reader{false};
    std::thread reader([&] {
      while (!stop_reader.load(std::memory_order_acquire)) {
        if (publication.ReadyValueOrNull()) {
          saw_ready.store(true, std::memory_order_release);
        }
        if (publication.IsFailed()) {
          saw_failed.store(true, std::memory_order_release);
        }
      }
    });
    publication.Fail();
    while (!saw_failed.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    stop_reader.store(true, std::memory_order_release);
    reader.join();

    CHECK(!saw_ready.load(std::memory_order_acquire));
    CHECK(saw_failed.load(std::memory_order_acquire));
    CHECK(publication.IsFailed());
    CHECK(!publication.IsPending());
    CHECK(publication.IsTerminal());
    CHECK(ReaderSeesDefaults(publication));

    publication.Publish(MakeSnapshot(7));
    CHECK(publication.IsFailed());
    CHECK(ReaderSeesDefaults(publication));
    publication.Fail();
    CHECK(publication.IsFailed());
  }

  // Ready wins over a later failure: the published snapshot is immutable.
  {
    Publication publication;
    publication.Publish(MakeSnapshot(42));
    publication.Fail();
    const Snapshot* ready = publication.ReadyValueOrNull();
    CHECK(ready != nullptr);
    CHECK(IsConsistentWithTag(*ready, 42));
    publication.Publish(MakeSnapshot(43));
    ready = publication.ReadyValueOrNull();
    CHECK(ready != nullptr);
    CHECK(IsConsistentWithTag(*ready, 42));
  }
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
// D3D9 ring progress wait (ring_progress_wait.h / d3d9_poll_yield.cpp)
// ---------------------------------------------------------------------------

// Fake sequence: records the pre-poll snapshot the wait is keyed on and whether
// the wait could observe progress without blocking. The 1 ms sleep on a missed
// wait only models a bounded wait that found nothing; no test asserts on timing.
class FakeRingProgressSequence final : public borderlands::RingProgressSequence {
 public:
  explicit FakeRingProgressSequence(uint32_t initial) : value_(initial) {}

  uint32_t load() const override { return value_.load(std::memory_order_seq_cst); }

  bool Wait(uint32_t expected, std::chrono::nanoseconds timeout) override {
    ++wait_calls_;
    last_expected_ = expected;
    last_timeout_ = timeout;
    if (value_.load(std::memory_order_acquire) != expected) {
      ++immediate_wakes_;
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return false;
  }

  void Progress(uint32_t amount = 1) {
    value_.fetch_add(amount, std::memory_order_release);
  }

  int wait_calls() const { return wait_calls_; }
  int immediate_wakes() const { return immediate_wakes_; }
  uint32_t last_expected() const { return last_expected_; }
  std::chrono::nanoseconds last_timeout() const { return last_timeout_; }
  int64_t last_timeout_micros() const {
    return std::chrono::duration_cast<std::chrono::microseconds>(last_timeout_).count();
  }

 private:
  std::atomic<uint32_t> value_;
  int wait_calls_ = 0;
  int immediate_wakes_ = 0;
  uint32_t last_expected_ = 0;
  std::chrono::nanoseconds last_timeout_{};
};

void TestRingProgressWait() {
  using borderlands::D3D9PollAction;
  using borderlands::D3D9PollYieldState;
  using borderlands::RingProgressWaiterRegistration;
  using borderlands::WaitForRingProgress;

  // Immediate progress during the poll that triggers the backoff decision: the
  // wait is keyed on the pre-poll snapshot, sees the new sequence, and returns
  // without blocking. Sixteen busy polls build the yield burst; the next poll
  // is the kSleep decision whose sleep is replaced by this wait.
  {
    FakeRingProgressSequence sequence(10);
    D3D9PollYieldState state;
    for (int i = 0; i < 16; ++i) {
      CHECK_EQ(state.OnPoll(true, 1).action, D3D9PollAction::kYield);
    }
    auto result = WaitForRingProgress(
        state, 1, [&] {
          sequence.Progress(1);
          return true;
        },
        sequence);
    CHECK(result.busy);
    CHECK(result.progressed);
    CHECK(!result.timed_out);
    CHECK_EQ(sequence.wait_calls(), 1);
    CHECK_EQ(sequence.immediate_wakes(), 1);
    CHECK_EQ(sequence.last_expected(), 10u);  // Snapshotted before the poll.
    CHECK_EQ(sequence.last_timeout_micros(), 50);
    CHECK_EQ(result.decision.action, D3D9PollAction::kSleep);
    CHECK_EQ(result.decision.sleep_micros, 50);
  }

  // Progress between the guest's own read-pointer check and the wait: the guest
  // check sees the old value and reports busy, then the GPU publishes progress
  // before the wait. The pre-poll snapshot still catches it instead of sleeping.
  {
    FakeRingProgressSequence sequence(20);
    D3D9PollYieldState state;
    for (int i = 0; i < 16; ++i) {
      CHECK_EQ(state.OnPoll(true, 1).action, D3D9PollAction::kYield);
    }
    bool guest_check_saw_old = false;
    auto result = WaitForRingProgress(
        state, 1, [&] {
          guest_check_saw_old = (sequence.load() == 20u);
          sequence.Progress(1);
          return true;
        },
        sequence);
    CHECK(guest_check_saw_old);
    CHECK(result.busy);
    CHECK(result.progressed);
    CHECK(!result.timed_out);
    CHECK_EQ(sequence.wait_calls(), 1);
    CHECK_EQ(sequence.last_expected(), 20u);
    CHECK_EQ(result.decision.sleep_micros, 50);
  }

  // Bounded timeout: with no progress the wait reports a timeout, not progress,
  // and the bound is the decision's 50 us backoff (not a fixed 1 ms cap).
  {
    FakeRingProgressSequence sequence(30);
    D3D9PollYieldState state;
    for (int i = 0; i < 16; ++i) {
      CHECK_EQ(state.OnPoll(true, 1).action, D3D9PollAction::kYield);
    }
    auto result = WaitForRingProgress(state, 1, [] { return true; }, sequence);
    CHECK(result.busy);
    CHECK(!result.progressed);
    CHECK(result.timed_out);
    CHECK_EQ(sequence.wait_calls(), 1);
    CHECK_EQ(sequence.last_expected(), 30u);
    CHECK_EQ(sequence.last_timeout_micros(), 50);
    CHECK_EQ(result.decision.action, D3D9PollAction::kSleep);
    CHECK_EQ(result.decision.sleep_micros, 50);
  }

  // Each completed backoff advances the decision sequence; the seam must pass
  // that decision's own bound (not a fixed cap) to the wait. The backoff index
  // survives the kSleep reset, so the next window continues at 100, 200, ...
  {
    FakeRingProgressSequence sequence(60);
    D3D9PollYieldState state;
    const int32_t expected[] = {50, 100, 200, 400, 800, 1000, 1000};
    for (int32_t want : expected) {
      bool saw_sleep = false;
      for (int i = 0; i < 40 && !saw_sleep; ++i) {
        auto result = WaitForRingProgress(state, 16, [] { return true; }, sequence);
        if (result.decision.action == D3D9PollAction::kSleep) {
          saw_sleep = true;
          CHECK_EQ(result.decision.sleep_micros, want);
          CHECK_EQ(sequence.last_timeout_micros(), want);
          CHECK(result.timed_out);
        }
      }
      CHECK(saw_sleep);
    }
  }

  // A completed guest wait never blocks or touches the sequence.
  {
    FakeRingProgressSequence sequence(40);
    D3D9PollYieldState state;
    auto result = WaitForRingProgress(state, 1, [] { return false; }, sequence);
    CHECK(!result.busy);
    CHECK(!result.progressed);
    CHECK(!result.timed_out);
    CHECK_EQ(sequence.wait_calls(), 0);
    CHECK_EQ(result.decision.action, D3D9PollAction::kContinue);
  }

  // A zero result mid-yield-window resets the state and never waits, so a stale
  // busy run cannot carry the backoff into the next guest wait.
  {
    FakeRingProgressSequence sequence(45);
    D3D9PollYieldState state;
    for (int i = 0; i < 16; ++i) {
      CHECK_EQ(state.OnPoll(true, 1).action, D3D9PollAction::kYield);
    }
    auto result = WaitForRingProgress(state, 1, [] { return false; }, sequence);
    CHECK(!result.busy);
    CHECK_EQ(sequence.wait_calls(), 0);
    CHECK_EQ(result.decision.action, D3D9PollAction::kContinue);
    CHECK_EQ(state.OnPoll(true, 1).action, D3D9PollAction::kYield);
  }

  // A busy poll in the yield burst yields and never waits; only kSleep is
  // deferred to the progress wait.
  {
    FakeRingProgressSequence sequence(50);
    D3D9PollYieldState state;
    auto result = WaitForRingProgress(
        state, 1, [&] { return true; }, sequence);
    CHECK(result.busy);
    CHECK(!result.progressed);
    CHECK(!result.timed_out);
    CHECK_EQ(sequence.wait_calls(), 0);
    CHECK_EQ(result.decision.action, D3D9PollAction::kYield);
  }

  // Waiter registration increments on construction and decrements on
  // destruction, including early return and exception exits.
  {
    std::atomic<uint32_t> waiters{0};
    {
      RingProgressWaiterRegistration outer(waiters);
      CHECK_EQ(waiters.load(), 1u);
      {
        RingProgressWaiterRegistration inner(waiters);
        CHECK_EQ(waiters.load(), 2u);
      }
      CHECK_EQ(waiters.load(), 1u);
    }
    CHECK_EQ(waiters.load(), 0u);

    auto early_exit = [&]() {
      RingProgressWaiterRegistration registration(waiters);
      CHECK_EQ(waiters.load(), 1u);
      return 7;
    };
    CHECK_EQ(early_exit(), 7);
    CHECK_EQ(waiters.load(), 0u);

    auto throw_exit = [&]() {
      RingProgressWaiterRegistration registration(waiters);
      CHECK_EQ(waiters.load(), 1u);
      throw std::runtime_error("early ring-wait exit");
    };
    bool threw = false;
    try {
      throw_exit();
    } catch (const std::runtime_error&) {
      threw = true;
    }
    CHECK(threw);
    CHECK_EQ(waiters.load(), 0u);
  }

#if defined(__linux__)
  // Exercise the production futex wrapper, not only the injected seam. A missed
  // absolute/relative timeout flag would otherwise turn this 20 ms bound into an
  // effectively unbounded wait. Wake a stuck buggy waiter after recording the
  // failure so the rest of the suite can still finish.
  {
    std::atomic<uint32_t> value{0};
    std::atomic<uint32_t> waiters{0};
    borderlands::LinuxRingProgressSequence sequence(&value, &waiters);
    std::atomic<bool> done{false};
    std::atomic<bool> progressed{true};
    std::thread waiter([&] {
      progressed.store(sequence.Wait(0, std::chrono::milliseconds(20)),
                       std::memory_order_release);
      done.store(true, std::memory_order_release);
    });
    while (waiters.load(std::memory_order_acquire) == 0) {
      std::this_thread::yield();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const bool finished = done.load(std::memory_order_acquire);
    CHECK(finished);
    if (!finished) {
      value.store(1, std::memory_order_release);
      syscall(SYS_futex, reinterpret_cast<void*>(&value), FUTEX_WAKE_PRIVATE, 1,
              nullptr, nullptr, 0);
    }
    waiter.join();
    CHECK_EQ(waiters.load(), 0u);
    if (finished) {
      CHECK(!progressed.load());
    }
  }
#endif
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
// Opt-in FP16 fragment ALU policy (Phase 12.2, spirv_relaxed_precision_ps)
// ---------------------------------------------------------------------------

void TestRelaxedPrecisionPolicy() {
  using namespace rex::graphics::relaxed_precision;

  // Default-off: baseline behaviour is preserved exactly.
  CHECK_EQ(kDefaultEnabled, false);

  // Pixel-only gate: CVAR on + pixel shader (+ whitelisted kind) decorates;
  // CVAR off, vertex shaders and the depth-only fragment shader never do.
  CHECK(ShouldDecorateRelaxedPrecision(true, true, false, OpKind::kFAdd));
  CHECK_EQ(ShouldDecorateRelaxedPrecision(false, true, false, OpKind::kFAdd), false);
  CHECK_EQ(ShouldDecorateRelaxedPrecision(true, false, false, OpKind::kFAdd), false);   // vertex
  CHECK_EQ(ShouldDecorateRelaxedPrecision(true, true, true, OpKind::kFAdd), false);     // depth-only
  CHECK_EQ(ShouldDecorateRelaxedPrecision(false, false, true, OpKind::kFMul), false);

  // Op-kind safety filter: float arithmetic + clamp/min/max/mix/fma
  // extended instructions are eligible; everything else is not.
  for (OpKind kind : {OpKind::kFAdd, OpKind::kFSub, OpKind::kFMul, OpKind::kFNegate, OpKind::kDot,
                      OpKind::kExtInstFma, OpKind::kExtInstFClamp, OpKind::kExtInstFMin,
                      OpKind::kExtInstFMax, OpKind::kExtInstFMix, OpKind::kExtInstNClamp,
                      OpKind::kExtInstNMin, OpKind::kExtInstNMax}) {
    CHECK(IsSafeRelaxedPrecisionOpKind(kind));
    CHECK(ShouldDecorateRelaxedPrecision(true, true, false, kind));
    CHECK_EQ(ShouldDecorateRelaxedPrecision(true, false, false, kind), false);  // still pixel-only
  }
  CHECK_EQ(IsSafeRelaxedPrecisionOpKind(OpKind::kOther), false);
  CHECK_EQ(ShouldDecorateRelaxedPrecision(true, true, false, OpKind::kOther), false);

  // SPIR-V opcode numbers are pinned to the spec values the translator's
  // static_asserts check against its spv::Op enum.
  CHECK_EQ(kOpFAdd, 129u);
  CHECK_EQ(kOpFSub, 131u);
  CHECK_EQ(kOpFMul, 133u);
  CHECK_EQ(kOpFNegate, 127u);
  CHECK_EQ(kOpDot, 148u);
  CHECK_EQ(kOpFDiv, 136u);
  CHECK(KindForSpirvOpcode(kOpFAdd) == OpKind::kFAdd);
  CHECK(KindForSpirvOpcode(kOpFSub) == OpKind::kFSub);
  CHECK(KindForSpirvOpcode(kOpFMul) == OpKind::kFMul);
  CHECK(KindForSpirvOpcode(kOpFNegate) == OpKind::kFNegate);
  CHECK(KindForSpirvOpcode(kOpDot) == OpKind::kDot);

  // Unsafe opcodes stay FP32: division, loads/stores (register file,
  // oDepth, memexport), selects (min/max, predicate state), conversions
  // and bitcasts (address/packing), integer ops and image fetches
  // (texture coordinates/LODs).
  CHECK(KindForSpirvOpcode(kOpFDiv) == OpKind::kOther);
  for (uint32_t opcode : {61u,   // OpLoad
                          62u,   // OpStore
                          169u,  // OpSelect
                          110u,  // OpConvertFToS
                          124u,  // OpBitcast
                          128u,  // OpIAdd
                          87u,   // OpImageSampleImplicitLod
                          79u,   // OpVectorShuffle
                          81u,   // OpCompositeExtract
                          0u}) {
    CHECK(KindForSpirvOpcode(opcode) == OpKind::kOther);
  }

  // GLSL.std.450 entry points: Fma + float clamp/min/max/mix family only.
  CHECK_EQ(kExtInstFma, 50u);
  CHECK_EQ(kExtInstFClamp, 43u);
  CHECK_EQ(kExtInstFMin, 37u);
  CHECK_EQ(kExtInstFMax, 40u);
  CHECK_EQ(kExtInstFMix, 46u);
  CHECK_EQ(kExtInstNClamp, 81u);
  CHECK_EQ(kExtInstNMin, 79u);
  CHECK_EQ(kExtInstNMax, 80u);
  CHECK(KindForGlslExtInstEntry(kExtInstFma) == OpKind::kExtInstFma);
  CHECK(KindForGlslExtInstEntry(kExtInstFClamp) == OpKind::kExtInstFClamp);
  CHECK(KindForGlslExtInstEntry(kExtInstFMin) == OpKind::kExtInstFMin);
  CHECK(KindForGlslExtInstEntry(kExtInstFMax) == OpKind::kExtInstFMax);
  CHECK(KindForGlslExtInstEntry(kExtInstFMix) == OpKind::kExtInstFMix);
  CHECK(KindForGlslExtInstEntry(kExtInstNClamp) == OpKind::kExtInstNClamp);
  CHECK(KindForGlslExtInstEntry(kExtInstNMin) == OpKind::kExtInstNMin);
  CHECK(KindForGlslExtInstEntry(kExtInstNMax) == OpKind::kExtInstNMax);
  // Transcendentals and helpers (FAbs=4, Sin=13, Exp2=29, Log2=30,
  // Sqrt=31) are never safe, nor are unknown entry points.
  for (uint32_t entry : {4u, 13u, 29u, 30u, 31u, 9999u}) {
    CHECK(KindForGlslExtInstEntry(entry) == OpKind::kOther);
  }

  // Fingerprint inclusion: toggling the CVAR changes the component, so
  // the hashed .vkspv fingerprint invalidates and FP32/FP16 cached
  // shaders never mix.
  std::string fingerprint_off = "vkspv:v1;mod=13";
  AppendRelaxedPrecisionFingerprintComponent(fingerprint_off, false);
  CHECK_EQ(fingerprint_off, "vkspv:v1;mod=13;relaxed_precision_ps=0");
  std::string fingerprint_on = "vkspv:v1;mod=13";
  AppendRelaxedPrecisionFingerprintComponent(fingerprint_on, true);
  CHECK_EQ(fingerprint_on, "vkspv:v1;mod=13;relaxed_precision_ps=1");
  CHECK(fingerprint_off != fingerprint_on);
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

    // Cache hygiene: the SPIR-V / ucode / pipeline-description files carry
    // the SAME identity tag, so two devices or drivers sharing one cache
    // directory never quarantine each other's files.
    CHECK(PipelineCacheFile::SpirvCacheFilename(0x5454087Cu, identity) ==
          "5454087C.0001-01030000-5143-0660-06802063.vkspv");
    CHECK(PipelineCacheFile::UcodeCacheFilename(0x5454087Cu, identity) ==
          "5454087C.0001-01030000-5143-0660-06802063.xsh");
    CHECK(PipelineCacheFile::PipelineStorageFilename(0x5454087Cu, identity, false) ==
          "5454087C.0001-01030000-5143-0660-06802063.fbo.vk.xpso");
    CHECK(PipelineCacheFile::PipelineStorageFilename(0x5454087Cu, identity, true) ==
          "5454087C.0001-01030000-5143-0660-06802063.fsi.vk.xpso");
    CHECK(PipelineCacheFile::SpirvCacheFilename(0x5454087Cu, other) !=
          PipelineCacheFile::SpirvCacheFilename(0x5454087Cu, identity));
    // Legacy (pre-tag) names remain the read fallback.
    CHECK(PipelineCacheFile::LegacySpirvCacheFilename(0x5454087Cu) == "5454087C.vkspv");
    CHECK(PipelineCacheFile::LegacyUcodeCacheFilename(0x5454087Cu) == "5454087C.xsh");
    CHECK(PipelineCacheFile::LegacyPipelineStorageFilename(0x5454087Cu, false) ==
          "5454087C.fbo.vk.xpso");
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

// ---------------------------------------------------------------------------
// Guest string edge cases beyond the hook-level behavior above
// ---------------------------------------------------------------------------

void TestGuestStringEdgeCases() {
  using borderlands::strings::BasenameEqualsCI;
  using borderlands::strings::EqualsCI;
  using borderlands::strings::Hex;
  using borderlands::strings::IsValidUtf8;
  using borderlands::strings::MovieBasename;
  using borderlands::strings::RewriteOpenPath;
  using borderlands::strings::RewritePolicy;
  using borderlands::strings::TrimGuestPath;

  CHECK(EqualsCI("", ""));
  CHECK(EqualsCI("AbC", "aBc"));
  CHECK_EQ(EqualsCI("abc", "abcd"), false);
  const std::string with_nul("a\0", 2);
  CHECK_EQ(EqualsCI(with_nul, "a"), false);  // EqualsCI does not trim; lengths differ.

  // Basename match ignores the directory (either separator) and guest padding,
  // but the .bik suffix stays part of the basename.
  CHECK(BasenameEqualsCI(R"(D:\WillowGame\Movies\Attract.BIK)", "attract.bik"));
  CHECK(BasenameEqualsCI("D:/WillowGame/Movies/MegaIntro", "megaintro"));
  CHECK(BasenameEqualsCI(std::string("  name.bik \0", 13), "name.bik"));
  CHECK_EQ(BasenameEqualsCI("Attract.bik", "attract"), false);
  CHECK_EQ(BasenameEqualsCI(R"(D:\Movies\Attract.bik)", "Movies"), false);

  CHECK_EQ(TrimGuestPath("\t\r\n name.bik\n\t"), "name.bik");
  CHECK_EQ(TrimGuestPath("a b"), "a b");  // interior whitespace is kept

  // UTF-8 range boundaries: smallest/largest valid code points per length, and
  // overlong or truncated forms just below them.
  CHECK(IsValidUtf8("\xE0\xA0\x80"));              // U+0800, smallest 3-byte
  CHECK(IsValidUtf8("\xEF\xBF\xBF"));              // U+FFFF
  CHECK(IsValidUtf8("\xF0\x90\x80\x80"));          // U+10000, smallest 4-byte
  CHECK(IsValidUtf8("\xF4\x8F\xBF\xBF"));          // U+10FFFF, largest
  CHECK_EQ(IsValidUtf8("\xC1\xBF"), false);        // overlong U+007F
  CHECK_EQ(IsValidUtf8("\xE0\x9F\xBF"), false);    // overlong U+07FF
  CHECK_EQ(IsValidUtf8("\xF0\x8F\xBF\xBF"), false);  // overlong U+FFFF
  CHECK_EQ(IsValidUtf8("\xF0\x9F\x98"), false);    // truncated 4-byte
  CHECK_EQ(IsValidUtf8("\xC2"), false);            // lead byte at end of string
  CHECK_EQ(IsValidUtf8("\xC2\xC2\x80"), false);    // second byte is not a continuation
  CHECK(IsValidUtf8("ok\xC2\x80ok"));              // U+0080 embedded in ASCII

  CHECK_EQ(Hex("\xFF"), "FF");
  CHECK_EQ(Hex(std::string(63, 'A')).size(), 63u * 3u - 1u);
  CHECK(Hex(std::string(63, 'A')).find("...") == std::string::npos);

  CHECK_EQ(MovieBasename("Movies\\"), "");
  CHECK_EQ(MovieBasename(R"(a\b/c.bik)"), "c");
  CHECK_EQ(MovieBasename(".bik"), "");

  // Rewrites: root-level directory, case-insensitive movie tree, padded input,
  // and CookedXbox360 detection with mixed case or a forward slash.
  const RewritePolicy both{true, true};
  CHECK_EQ(RewriteOpenPath("/MenuMap.umap", both),
           std::optional<std::string>("/CookedXbox360/Menumap.xxx"));
  CHECK_EQ(RewriteOpenPath(R"(D:\Movies\MenuMap.umap)", both),
           std::optional<std::string>(R"(D:\Movies\CookedXbox360\Menumap.xxx)"));
  CHECK_EQ(RewriteOpenPath(R"(D:\MOVIES\.BIK)", both),
           std::optional<std::string>(R"(D:\MOVIES\Attract.bik)"));
  const std::string padded = std::string(R"(D:\WillowGame\Movies\.bik)") + std::string(" \0", 2);
  CHECK_EQ(RewriteOpenPath(padded, both),
           std::optional<std::string>(R"(D:\WillowGame\Movies\Attract.bik)"));
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\COOKEDXBOX360\MenuMap.umap)", both),
           std::optional<std::string>(R"(D:\WillowGame\COOKEDXBOX360\Menumap.xxx)"));
  // An empty basename inside CookedXbox360 is not a movie open: the movie tree gate fails.
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\CookedXbox360\.bik)", both),
           std::optional<std::string>{});
  CHECK_EQ(RewriteOpenPath(R"(D:\WillowGame\Movies\.bik)", {false, false}),
           std::optional<std::string>{});
}

void TestFieldAddressBoundaries() {
  using borderlands::FieldAddress;
  uint32_t address = 0xDEADBEEFu;

  // The largest representable address is accepted; one past it is rejected.
  CHECK(FieldAddress(0xFFFFFFF0u, 0xFu, address));
  CHECK_EQ(address, 0xFFFFFFFFu);
  CHECK_EQ(FieldAddress(0xFFFFFFF0u, 0x10u, address), false);
  CHECK_EQ(FieldAddress(0x10000u, 0xFFFEFFFFu, address), true);
  CHECK_EQ(address, 0xFFFFFFFFu);
  CHECK_EQ(FieldAddress(0x10000u, 0xFFFF0000u, address), false);

  // Base just below the guard boundary is rejected even with a zero offset.
  CHECK_EQ(FieldAddress(0xFFFFu, 0u, address), false);

  // Rejected calls never write the output.
  address = 0xDEADBEEFu;
  CHECK_EQ(FieldAddress(0x0u, 0x10u, address), false);
  CHECK_EQ(address, 0xDEADBEEFu);
  CHECK_EQ(FieldAddress(0xFFFFFFFFu, 0x1u, address), false);
  CHECK_EQ(address, 0xDEADBEEFu);
}

void TestThreadAffinityEdgeCases() {
  using borderlands::CpuCapacity;
  using borderlands::LittleCoreMask;
  using borderlands::MatchesThreadPrefix;

  // Empty CPU list and a single allowed CPU cannot form two clusters.
  CHECK_EQ(LittleCoreMask({}, 0xFFull), uint64_t{0});
  CHECK_EQ(LittleCoreMask({{0, 100}, {1, 300}}, 0x1ull), uint64_t{0});

  // Entries that are out of range or disallowed are ignored, including a
  // zero-capacity disallowed CPU that would otherwise zero the whole result.
  CHECK_EQ(LittleCoreMask({{-1, 50}, {64, 50}, {0, 100}, {1, 200}}, 0x3ull), uint64_t{0x1});
  CHECK_EQ(LittleCoreMask({{0, 100}, {1, 0}, {2, 300}}, 0x5ull), uint64_t{0x1});

  // Several CPUs share the slowest capacity: all of them are little.
  CHECK_EQ(LittleCoreMask({{0, 100}, {1, 100}, {2, 300}}, 0x7ull), uint64_t{0x3});
  // Index 63 is the highest mask bit the policy supports.
  CHECK_EQ(LittleCoreMask({{63, 100}, {0, 300}}, (uint64_t{1} << 63) | 0x1ull),
           uint64_t{1} << 63);

  // Prefix lists tolerate blank entries, padding, and case-sensitive matches.
  constexpr std::string_view kPrefixes = "  Audio Worker  , ,XMA";
  CHECK(MatchesThreadPrefix("Audio Worker", kPrefixes));
  CHECK(MatchesThreadPrefix("XMA", kPrefixes));
  CHECK_EQ(MatchesThreadPrefix("xma decoder", kPrefixes), false);
  CHECK_EQ(MatchesThreadPrefix("XM", kPrefixes), false);  // name shorter than prefix
  CHECK_EQ(MatchesThreadPrefix("anything", ""), false);
  CHECK_EQ(MatchesThreadPrefix("Vulkan", "Vulkan,"), true);
}

void TestSyncSkipFrameTargetBoundaries() {
  using borderlands::predicates::SyncSkipFrameTarget;
  constexpr uint32_t kMarker = 1754380u;

  // Minimum playable frame count and frame index are accepted as sources.
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 100u, 2u), std::optional<uint32_t>(98u));
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 100u, 1u), std::optional<uint32_t>{});

  // Largest legal frame count: the target still lands at frame_count - 2.
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 0xFFFFFFFFu, 2u),
           std::optional<uint32_t>(0xFFFFFFFDu));
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 0xFFFFFFFFu, 0xFFFFFFFDu), std::optional<uint32_t>{});

  // A zero marker or a zero frame count never jumps.
  CHECK_EQ(SyncSkipFrameTarget(0u, 9480u, 5u), std::optional<uint32_t>{});
  CHECK_EQ(SyncSkipFrameTarget(kMarker, 0u, 5u), std::optional<uint32_t>{});
}

void TestSpirvCacheHeaderGates() {
  using borderlands::spirv_cache::Deserialize;
  using borderlands::spirv_cache::Entry;
  using borderlands::spirv_cache::Header;
  using borderlands::spirv_cache::Load;
  using borderlands::spirv_cache::PackHeaderWithHash;
  using borderlands::spirv_cache::Save;
  using borderlands::spirv_cache::Serialize;
  using borderlands::spirv_cache::Status;
  using borderlands::spirv_cache::ToString;
  using borderlands::spirv_cache::UnpackHeader;
  using borderlands::spirv_cache::kHeaderBytes;
  using borderlands::spirv_cache::kMaxRecords;

  constexpr uint64_t kFingerprint = 0x0BADC0DEULL;

  // An empty cache is a valid file: header only, zero records.
  Status status = Status::kIoError;
  std::vector<uint8_t> empty_bytes = Serialize({}, kFingerprint, &status);
  CHECK(status == Status::kOk);
  CHECK_EQ(empty_bytes.size(), kHeaderBytes);
  auto empty_result = Deserialize(empty_bytes, kFingerprint);
  CHECK(empty_result.status == Status::kOk);
  CHECK_EQ(empty_result.entries.size(), 0u);

  // Entries with empty SPIR-V and binding arrays of different sizes round-trip.
  Entry sparse;
  sparse.ucode_hash = 0xABCDu;
  sparse.modification_hash = 0x1234u;
  sparse.binding_mask = 0x8u;
  sparse.valid = false;
  sparse.texture_bindings = {1, 2, 3, 4, 5, 6, 7, 8};
  std::vector<uint8_t> sparse_bytes = Serialize({sparse}, kFingerprint, &status);
  CHECK(status == Status::kOk);
  auto sparse_result = Deserialize(sparse_bytes, kFingerprint);
  CHECK(sparse_result.status == Status::kOk);
  CHECK_EQ(sparse_result.entries.size(), 1u);
  if (!sparse_result.entries.empty()) {
    CHECK(sparse_result.entries[0].spirv.empty());
    CHECK(sparse_result.entries[0].sampler_bindings.empty());
    CHECK(sparse_result.entries[0].texture_bindings == sparse.texture_bindings);
    CHECK_EQ(sparse_result.entries[0].valid, false);
  }

  // Build one valid file, then break it in targeted ways.
  Entry entry;
  entry.ucode_hash = 0x1111u;
  entry.modification_hash = 0x2222u;
  entry.binding_mask = 3u;
  entry.spirv = {0x07230203u, 0x00010000u};
  entry.texture_bindings = {0, 0, 0, 0};
  entry.sampler_bindings = {0, 0, 0, 0};
  std::vector<uint8_t> bytes = Serialize({entry}, kFingerprint, &status);
  CHECK(status == Status::kOk);
  CHECK(Deserialize(bytes, kFingerprint).status == Status::kOk);

  {
    Header header;
    header.magic = {'X', 'P', 'S', 'V'};
    header.fingerprint = kFingerprint;
    CHECK(Deserialize(PackHeaderWithHash(header), kFingerprint).status == Status::kInvalidMagic);
  }
  {
    Header header;
    header.version = 2;
    header.fingerprint = kFingerprint;
    CHECK(Deserialize(PackHeaderWithHash(header), kFingerprint).status ==
          Status::kInvalidVersion);
  }
  {
    // A count above the cap is rejected before any record bytes are inspected.
    Header header;
    header.fingerprint = kFingerprint;
    header.record_count = kMaxRecords + 1u;
    CHECK(Deserialize(PackHeaderWithHash(header), kFingerprint).status ==
          Status::kTooManyRecords);
  }

  // Flipping a fingerprint byte without re-hashing the header is caught by the
  // header hash before the fingerprint comparison runs.
  std::vector<uint8_t> hash_mismatch = bytes;
  hash_mismatch[14] ^= 0x01;
  CHECK(Deserialize(hash_mismatch, kFingerprint).status == Status::kHeaderHashMismatch);

  // A file shorter than the fixed header is truncated, not parsed.
  CHECK(Deserialize(std::vector<uint8_t>(bytes.begin(), bytes.begin() + 55), kFingerprint)
            .status == Status::kTruncated);

  // Dropping the last byte leaves the header's payload size stale.
  std::vector<uint8_t> short_payload = bytes;
  short_payload.pop_back();
  CHECK(Deserialize(short_payload, kFingerprint).status == Status::kUnexpectedSize);

  // Extra bytes that the header does account for are trailing garbage after the
  // last record.
  {
    Header header = UnpackHeader(bytes);
    header.payload_bytes += 4;
    std::vector<uint8_t> trailing = PackHeaderWithHash(header);
    trailing.insert(trailing.end(), bytes.begin() + kHeaderBytes, bytes.end());
    trailing.insert(trailing.end(), 4, 0);
    CHECK(Deserialize(trailing, kFingerprint).status == Status::kUnexpectedSize);
  }

  // The last byte is SPIR-V payload, which the per-record hash does not cover.
  // Only the file-level hash catches it.
  std::vector<uint8_t> payload_flip = bytes;
  payload_flip.back() ^= 0x40;
  auto payload_flip_result = Deserialize(payload_flip, kFingerprint);
  CHECK(payload_flip_result.status == Status::kCorruptRecord);
  CHECK(payload_flip_result.error == "file hash mismatch");

  // Every status has a distinct, human-readable label.
  std::set<std::string> labels;
  for (int i = 0; i <= static_cast<int>(Status::kInvalidSpirv); ++i) {
    const std::string label = ToString(static_cast<Status>(i));
    CHECK(label != "unknown status");
    labels.insert(label);
  }
  CHECK_EQ(labels.size(), static_cast<size_t>(Status::kInvalidSpirv) + 1u);

  // I/O failures are reported as kIoError and leave no partial output behind.
  const auto dir = std::filesystem::temp_directory_path() / "bl2-spirv-cache-gate-test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  std::string error;
  std::vector<Entry> loaded;
  CHECK(Load(dir / "missing.spirv", kFingerprint, &loaded, &error) == Status::kIoError);
  CHECK_EQ(error, "cannot stat file");
  CHECK(Save(dir / "no-such-dir" / "cache.spirv", {entry}, kFingerprint, &error) ==
        Status::kIoError);
  CHECK_EQ(error, "cannot open temp file");
  std::filesystem::remove_all(dir);
}

void TestTransferLoadDontCareCoverage() {
  using rex::graphics::vulkan::DecideTransferLoadDontCare;
  using rex::graphics::vulkan::TransferCoverageRectangle;
  using rex::graphics::vulkan::TransferRectanglesCoverExtent;

  const std::vector<TransferCoverageRectangle> kFull = {{0, 0, 1280, 720}};
  const std::vector<TransferCoverageRectangle> kEmpty;

  // Empty and zero-extent inputs can never qualify.
  CHECK_EQ(TransferRectanglesCoverExtent(kEmpty, 1280, 720), false);
  CHECK_EQ(TransferRectanglesCoverExtent(kFull, 0, 720), false);
  CHECK_EQ(TransferRectanglesCoverExtent(kFull, 1280, 0), false);
  CHECK_EQ(TransferRectanglesCoverExtent(kFull, 0, 0), false);
  CHECK_EQ(DecideTransferLoadDontCare(kEmpty, 1280, 720, false, true, false)
               .color_or_depth,
           false);
  CHECK_EQ(DecideTransferLoadDontCare(kFull, 0, 0, false, true, false).stencil, false);

  // Partial coverage: any missing edge or interior pixel disqualifies.
  CHECK_EQ(TransferRectanglesCoverExtent({{0, 0, 640, 720}}, 1280, 720), false);
  CHECK_EQ(TransferRectanglesCoverExtent({{0, 0, 1280, 719}}, 1280, 720), false);
  CHECK_EQ(TransferRectanglesCoverExtent({{1, 0, 1280, 720}}, 1280, 720), false);
  CHECK_EQ(TransferRectanglesCoverExtent({{0, 1, 1280, 720}}, 1280, 720), false);
  CHECK_EQ(TransferRectanglesCoverExtent({{0, 0, 0, 720}}, 1280, 720), false);

  // Single full-coverage rectangle, including oversized / saturating sizes
  // (clipped in 64-bit, so x + width cannot wrap).
  CHECK(TransferRectanglesCoverExtent(kFull, 1280, 720));
  CHECK(TransferRectanglesCoverExtent({{0, 0, 2000, 1000}}, 1280, 720));
  CHECK(TransferRectanglesCoverExtent({{0, 0, 0xFFFFFFFFu, 720}}, 1280, 720));
  CHECK(TransferRectanglesCoverExtent({{0, 0, 0xFFFFFFFFu, 0xFFFFFFFFu}}, 1280, 720));
  CHECK_EQ(TransferRectanglesCoverExtent({{0xFFFFFFF0u, 0, 100, 100}}, 100, 100), false);

  // Multi-band coverage: vertical bands (out of order) and horizontal bands.
  CHECK(TransferRectanglesCoverExtent(
      {{0, 480, 1280, 240}, {0, 0, 1280, 240}, {0, 240, 1280, 240}}, 1280, 720));
  CHECK(TransferRectanglesCoverExtent({{0, 0, 640, 720}, {640, 0, 640, 720}}, 1280, 720));
  // Rectangles may extend past the right/bottom edge; they clip to the extent.
  CHECK(TransferRectanglesCoverExtent({{0, 0, 50, 100}, {50, 0, 100, 100}}, 100, 100));

  // A one-pixel gap between bands (or a missing corner) disqualifies, even
  // when the summed rectangle areas would reach the extent area.
  CHECK_EQ(TransferRectanglesCoverExtent({{0, 0, 100, 50}, {0, 51, 100, 49}}, 100, 100),
           false);
  CHECK_EQ(TransferRectanglesCoverExtent({{0, 0, 80, 80}, {20, 20, 80, 80}}, 100, 100),
           false);  // Overlap double-counts area; corners stay uncovered.
  CHECK_EQ(TransferRectanglesCoverExtent({{0, 0, 50, 100}, {0, 0, 50, 100}}, 100, 100),
           false);  // Duplicates do not add coverage.

  // Overlapping rectangles whose union really is the whole extent qualify.
  CHECK(TransferRectanglesCoverExtent({{0, 0, 100, 60}, {0, 40, 100, 60}}, 100, 100));
  CHECK(TransferRectanglesCoverExtent({{0, 0, 100, 100}, {0, 0, 100, 100}}, 100, 100));

  // A resolve-clear cutout leaves pixels unwritten by the transfers, so the
  // decision is false even for geometrically full coverage.
  {
    auto decision = DecideTransferLoadDontCare(kFull, 1280, 720, true, true, true);
    CHECK_EQ(decision.color_or_depth, false);
    CHECK_EQ(decision.stencil, false);
  }

  // Stencil: DONT_CARE only when a writing mechanism covers the same rects -
  // the separate stencil-bit draws, or EXT_shader_stencil_export in the main
  // depth draws. With neither, the primary (color/depth) decision still
  // qualifies but stencil must keep LOAD.
  {
    auto by_stencil_bits = DecideTransferLoadDontCare(kFull, 1280, 720, false, true, false);
    CHECK(by_stencil_bits.color_or_depth);
    CHECK(by_stencil_bits.stencil);

    auto by_stencil_export = DecideTransferLoadDontCare(kFull, 1280, 720, false, false, true);
    CHECK(by_stencil_export.color_or_depth);
    CHECK(by_stencil_export.stencil);

    auto not_written = DecideTransferLoadDontCare(kFull, 1280, 720, false, false, false);
    CHECK(not_written.color_or_depth);
    CHECK_EQ(not_written.stencil, false);

    auto partial = DecideTransferLoadDontCare({{0, 0, 10, 10}}, 1280, 720, false, true, true);
    CHECK_EQ(partial.color_or_depth, false);
    CHECK_EQ(partial.stencil, false);
  }
}

void TestTransferRenderAreaAndTightCoverage() {
  using rex::graphics::vulkan::ComputeTransferRenderArea;
  using rex::graphics::vulkan::DecideTransferLoadDontCare;
  using rex::graphics::vulkan::TransferCoverageRectangle;
  using rex::graphics::vulkan::TransferRectanglesCoverExtent;
  using rex::graphics::vulkan::TransferRectanglesCoverRect;
  using rex::graphics::vulkan::TransferRenderArea;

  // Single 1280x720 rect inside a 1280x2048 host extent (the BL2 device
  // probe shape): the tight render area is the rect itself, and against
  // that area - unlike the full extent - it fully qualifies.
  {
    const std::vector<TransferCoverageRectangle> rects = {{0, 0, 1280, 720}};
    const TransferRenderArea area = ComputeTransferRenderArea(rects, 1280, 2048);
    CHECK_EQ(area.x, 0u);
    CHECK_EQ(area.y, 0u);
    CHECK_EQ(area.width, 1280u);
    CHECK_EQ(area.height, 720u);
    CHECK_EQ(TransferRectanglesCoverExtent(rects, 1280, 2048), false);
    CHECK(TransferRectanglesCoverRect(rects, area));
    CHECK(TransferRectanglesCoverRect(rects, 0, 0, 1280, 720));
    const auto decision = DecideTransferLoadDontCare(rects, area, false, false, false);
    CHECK(decision.color_or_depth);
    CHECK_EQ(decision.stencil, false);
    const auto by_stencil_bits =
        DecideTransferLoadDontCare(rects, 0, 0, 1280, 720, false, true, false);
    CHECK(by_stencil_bits.color_or_depth);
    CHECK(by_stencil_bits.stencil);
  }

  // Two rects forming an L-shape: the render area is their union bounding
  // box, but the missing corner means the rects do not cover it.
  {
    const std::vector<TransferCoverageRectangle> rects = {{0, 0, 1280, 360},
                                                          {0, 360, 640, 360}};
    const TransferRenderArea area = ComputeTransferRenderArea(rects, 1280, 2048);
    CHECK_EQ(area.x, 0u);
    CHECK_EQ(area.y, 0u);
    CHECK_EQ(area.width, 1280u);
    CHECK_EQ(area.height, 720u);
    CHECK_EQ(TransferRectanglesCoverRect(rects, area), false);
    const auto decision = DecideTransferLoadDontCare(rects, area, false, true, true);
    CHECK_EQ(decision.color_or_depth, false);
    CHECK_EQ(decision.stencil, false);
  }

  // Offset rect: the render area follows the rect, not the origin, and a
  // render area that is shifted or enlarged relative to the rect fails.
  {
    const std::vector<TransferCoverageRectangle> rects = {{64, 128, 256, 256}};
    const TransferRenderArea area = ComputeTransferRenderArea(rects, 1280, 2048);
    CHECK_EQ(area.x, 64u);
    CHECK_EQ(area.y, 128u);
    CHECK_EQ(area.width, 256u);
    CHECK_EQ(area.height, 256u);
    const auto decision = DecideTransferLoadDontCare(rects, area, false, false, false);
    CHECK(decision.color_or_depth);
    CHECK_EQ(TransferRectanglesCoverRect(rects, 0, 128, 256, 256), false);
    CHECK_EQ(DecideTransferLoadDontCare(rects, 0, 128, 256, 256, false, false, false)
                 .color_or_depth,
             false);
    // A one-pixel gap inside the bounding box also disqualifies.
    const std::vector<TransferCoverageRectangle> gapped = {{64, 128, 256, 128},
                                                           {64, 257, 256, 127}};
    const TransferRenderArea gapped_area = ComputeTransferRenderArea(gapped, 1280, 2048);
    CHECK_EQ(gapped_area.x, 64u);
    CHECK_EQ(gapped_area.y, 128u);
    CHECK_EQ(gapped_area.width, 256u);
    CHECK_EQ(gapped_area.height, 256u);
    CHECK_EQ(DecideTransferLoadDontCare(gapped, gapped_area, false, true, true)
                 .color_or_depth,
             false);
    // A resolve-clear cutout still disqualifies against the tight area.
    const auto cutout = DecideTransferLoadDontCare(rects, area, true, true, true);
    CHECK_EQ(cutout.color_or_depth, false);
    CHECK_EQ(cutout.stencil, false);
  }

  // Rectangles extending past the host extent clamp cleanly, including
  // saturating sizes (no 32-bit wrap in x + width / y + height).
  {
    const std::vector<TransferCoverageRectangle> past_edge = {{1200, 700, 200, 100}};
    const TransferRenderArea area = ComputeTransferRenderArea(past_edge, 1280, 720);
    CHECK_EQ(area.x, 1200u);
    CHECK_EQ(area.y, 700u);
    CHECK_EQ(area.width, 80u);
    CHECK_EQ(area.height, 20u);
    CHECK(DecideTransferLoadDontCare(past_edge, area, false, false, false).color_or_depth);

    const std::vector<TransferCoverageRectangle> oversized = {{0, 0, 2000, 1000}};
    const TransferRenderArea oversized_area =
        ComputeTransferRenderArea(oversized, 1280, 720);
    CHECK_EQ(oversized_area.x, 0u);
    CHECK_EQ(oversized_area.y, 0u);
    CHECK_EQ(oversized_area.width, 1280u);
    CHECK_EQ(oversized_area.height, 720u);
    CHECK(
        DecideTransferLoadDontCare(oversized, oversized_area, false, false, false)
            .color_or_depth);

    const std::vector<TransferCoverageRectangle> saturating = {
        {0, 0, 0xFFFFFFFFu, 0xFFFFFFFFu}};
    const TransferRenderArea saturating_area =
        ComputeTransferRenderArea(saturating, 1280, 2048);
    CHECK_EQ(saturating_area.width, 1280u);
    CHECK_EQ(saturating_area.height, 2048u);
    CHECK(
        DecideTransferLoadDontCare(saturating, saturating_area, false, false, false)
            .color_or_depth);

    // A rect starting past the extent contributes nothing: fall back to
    // the full extent, where it (correctly) does not qualify.
    const std::vector<TransferCoverageRectangle> outside = {{0xFFFFFFF0u, 0, 100, 100}};
    const TransferRenderArea outside_area = ComputeTransferRenderArea(outside, 100, 100);
    CHECK_EQ(outside_area.x, 0u);
    CHECK_EQ(outside_area.y, 0u);
    CHECK_EQ(outside_area.width, 100u);
    CHECK_EQ(outside_area.height, 100u);
    CHECK_EQ(DecideTransferLoadDontCare(outside, outside_area, false, true, true)
                 .color_or_depth,
             false);
  }

  // Empty and degenerate inputs fall back to the full extent and never
  // qualify against it.
  {
    const std::vector<TransferCoverageRectangle> empty;
    const TransferRenderArea empty_area = ComputeTransferRenderArea(empty, 1280, 2048);
    CHECK_EQ(empty_area.x, 0u);
    CHECK_EQ(empty_area.y, 0u);
    CHECK_EQ(empty_area.width, 1280u);
    CHECK_EQ(empty_area.height, 2048u);
    CHECK_EQ(DecideTransferLoadDontCare(empty, empty_area, false, true, false)
                 .color_or_depth,
             false);

    const std::vector<TransferCoverageRectangle> degenerate = {{0, 0, 0, 720},
                                                               {10, 10, 100, 0}};
    const TransferRenderArea degenerate_area =
        ComputeTransferRenderArea(degenerate, 1280, 2048);
    CHECK_EQ(degenerate_area.x, 0u);
    CHECK_EQ(degenerate_area.y, 0u);
    CHECK_EQ(degenerate_area.width, 1280u);
    CHECK_EQ(degenerate_area.height, 2048u);
    CHECK_EQ(DecideTransferLoadDontCare(degenerate, degenerate_area, false, true, false)
                 .color_or_depth,
             false);

    const std::vector<TransferCoverageRectangle> rects = {{0, 0, 1280, 720}};
    const TransferRenderArea zero_area = ComputeTransferRenderArea(rects, 0, 720);
    CHECK_EQ(zero_area.x, 0u);
    CHECK_EQ(zero_area.y, 0u);
    CHECK_EQ(zero_area.width, 0u);
    CHECK_EQ(zero_area.height, 720u);
    CHECK_EQ(DecideTransferLoadDontCare(rects, zero_area, false, true, false)
                 .color_or_depth,
             false);
  }

  // Multiple rects (out of order) whose union really is their bounding
  // box qualify against the tight area.
  {
    const std::vector<TransferCoverageRectangle> bands = {{64, 256, 256, 128},
                                                          {64, 128, 256, 128}};
    const TransferRenderArea area = ComputeTransferRenderArea(bands, 1280, 2048);
    CHECK_EQ(area.x, 64u);
    CHECK_EQ(area.y, 128u);
    CHECK_EQ(area.width, 256u);
    CHECK_EQ(area.height, 256u);
    CHECK(DecideTransferLoadDontCare(bands, area, false, false, false).color_or_depth);
    CHECK_EQ(TransferRectanglesCoverExtent(bands, 1280, 2048), false);

    const std::vector<TransferCoverageRectangle> halves = {{0, 360, 1280, 360},
                                                           {0, 0, 1280, 360}};
    const TransferRenderArea halves_area = ComputeTransferRenderArea(halves, 1280, 2048);
    CHECK_EQ(halves_area.x, 0u);
    CHECK_EQ(halves_area.y, 0u);
    CHECK_EQ(halves_area.width, 1280u);
    CHECK_EQ(halves_area.height, 720u);
    CHECK(
        DecideTransferLoadDontCare(halves, halves_area, false, true, false).stencil);
  }
}

// ---------------------------------------------------------------------------
// Skipping ownership-transfer copies whose layouts mismatch
// (transfer_skip_eligibility.h, gpu_transfer_skip_layout_mismatch)
// ---------------------------------------------------------------------------

void TestTransferSkipEligibility() {
  using rex::graphics::vulkan::LayoutsMatch;
  using rex::graphics::vulkan::ShouldSkipLayoutMismatchTransfer;
  using rex::graphics::vulkan::TransferLayoutKey;

  const TransferLayoutKey base{16, 1, false, false, 5};
  CHECK(LayoutsMatch(base, base));
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, base, false, false), false);

  // Format-only difference: the transfer shader reinterprets bits at a
  // matched layout, so this must still transfer.
  TransferLayoutKey fmt_only = base;
  fmt_only.format = 7;
  CHECK(LayoutsMatch(base, fmt_only));
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, fmt_only, false, false), false);

  // Pitch / MSAA / bpp / depth mismatches cannot carry the dest's picture.
  TransferLayoutKey pitch = base;
  pitch.pitch_tiles = 13;
  CHECK_EQ(LayoutsMatch(base, pitch), false);
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, pitch, false, false), true);

  TransferLayoutKey msaa = base;
  msaa.msaa_samples = 4;
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, msaa, false, false), true);
  // MSAA view pairs (D3D9 clear path) are exempt.
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, msaa, true, false), false);

  TransferLayoutKey wide = base;
  wide.is_64bpp = true;
  wide.pitch_tiles = 32;
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, wide, false, false), true);

  TransferLayoutKey depth = base;
  depth.is_depth = true;
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, depth, false, false), true);

  // A float32 host-depth source feeding this dest blocks the skip: that
  // reinterpretation copy must run even when layouts mismatch.
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, pitch, false, true), false);
  CHECK_EQ(ShouldSkipLayoutMismatchTransfer(base, pitch, true, true), false);
}

// ---------------------------------------------------------------------------
// Merging native-format transfers into the upcoming guest render pass
// (transfer_guest_pass.h, gpu_transfer_merge_guest_pass)
// ---------------------------------------------------------------------------

void TestTransferGuestPassEligibility() {
  using rex::graphics::vulkan::CanMergeTransferIntoGuestPass;
  using rex::graphics::vulkan::TransferGuestPassEligibilityInput;

  // Opaque render-target identities. Guest slots: [depth, color0..color3].
  constexpr uint64_t kDepthRt = 100;
  constexpr uint64_t kColor0Rt = 101;
  constexpr uint64_t kColor1Rt = 102;
  constexpr uint64_t kExternalRt = 900;

  const std::array<uint64_t, 5> kGuestDepthAndColor0 = {kDepthRt, kColor0Rt, 0, 0, 0};
  const std::array<uint64_t, 5> kGuestColorOnly = {0, kColor0Rt, kColor1Rt, 0, 0};
  const std::array<uint64_t, 1> kExternalSource = {kExternalRt};
  const std::array<uint64_t, 1> kEmpty = {0};
  const std::array<uint64_t, 1> kColor0Source = {kColor0Rt};
  const std::array<uint64_t, 1> kDepthHostSource = {kDepthRt};

  auto BaseInput = [] {
    TransferGuestPassEligibilityInput input;
    input.merge_enabled = true;
    input.use_dynamic_rendering = true;
    input.guest_pass_available = true;
    input.native_transfer_format = true;
    input.dest_pitch_tiles_at_32bpp = 16;
    input.guest_pitch_tiles_at_32bpp = 16;
    return input;
  };

  // Matching color attachment: color0 dest is a guest attachment, native
  // format, same MSAA/pitch, external source -> merge.
  {
    auto input = BaseInput();
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK(CanMergeTransferIntoGuestPass(input));
  }

  // Matching depth attachment: depth dest (native by definition),
  // external source -> merge.
  {
    auto input = BaseInput();
    input.dest_id = kDepthRt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK(CanMergeTransferIntoGuestPass(input));
  }

  // Color1 dest in a two-color guest pass -> merge; the sampled source
  // being the *other* external RT is fine.
  {
    auto input = BaseInput();
    input.dest_id = kColor1Rt;
    input.guest_attachment_ids = kGuestColorOnly;
    input.sampled_source_ids = kExternalSource;
    input.sampled_host_depth_source_ids = kExternalSource;
    CHECK(CanMergeTransferIntoGuestPass(input));
  }

  // Feature off -> never merge.
  {
    auto input = BaseInput();
    input.merge_enabled = false;
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // Dynamic rendering off -> never merge (classic pass path).
  {
    auto input = BaseInput();
    input.use_dynamic_rendering = false;
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // No upcoming guest framebuffer -> never merge.
  {
    auto input = BaseInput();
    input.guest_pass_available = false;
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // Non-native transfer format (e.g. R16G16B16A16_FLOAT drawn but
  // R16G16B16A16_UINT transferred) -> rejected: the guest attachment
  // view cannot be used for the transfer.
  {
    auto input = BaseInput();
    input.native_transfer_format = false;
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // Destination is not an upcoming guest attachment -> rejected.
  {
    auto input = BaseInput();
    input.dest_id = kExternalRt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }
  {
    auto input = BaseInput();
    input.dest_id = 0;  // no destination identity at all
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // MSAA / pitch mismatch with the upcoming guest framebuffer -> rejected.
  {
    auto input = BaseInput();
    input.dest_id = kColor0Rt;
    input.dest_msaa_samples = 2;  // guest is 1x (0)
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }
  {
    auto input = BaseInput();
    input.dest_id = kColor0Rt;
    input.guest_pitch_tiles_at_32bpp = 32;  // dest pitch is 16
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // Hazard guard: a transfer source that is also a guest attachment
  // (the color0 dest itself, or any other guest slot) -> rejected.
  // Sampling it SHADER_READ_ONLY while bound as an attachment in the
  // same pass would be a feedback loop.
  {
    auto input = BaseInput();
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kColor0Source;  // source == destination
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }
  {
    auto input = BaseInput();
    input.dest_id = kColor1Rt;
    input.guest_attachment_ids = kGuestColorOnly;
    input.sampled_source_ids = kColor0Source;  // other guest attachment
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // Hazard guard: a sampled host_depth_source that is a guest
  // attachment -> rejected (texture mode; the copy mode below is the
  // only exemption, and callers exclude it from this span).
  {
    auto input = BaseInput();
    input.dest_id = kDepthRt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    input.sampled_host_depth_source_ids = kDepthHostSource;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);
  }

  // Host-depth-store needed but not yet dispatched -> rejected; once
  // the pre-pass compute has run (PerformTransfersAndResolveClears
  // dispatches it before any transfer pass) -> merge. In copy mode
  // (host_depth_source == dest) the sampled-host-depth span stays
  // empty because the shader reads the EDRAM buffer copy, so aliasing
  // the destination there is not a feedback hazard.
  {
    auto input = BaseInput();
    input.dest_id = kDepthRt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kExternalSource;
    input.host_depth_store_needed = true;
    input.host_depth_store_already_dispatched = false;
    CHECK_EQ(CanMergeTransferIntoGuestPass(input), false);

    input.host_depth_store_already_dispatched = true;
    CHECK(CanMergeTransferIntoGuestPass(input));
  }

  // No sources at all (and zero ids, which the caller never adds for a
  // null host_depth_source) -> nothing can alias the guest pass.
  {
    auto input = BaseInput();
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = kEmpty;
    input.sampled_host_depth_source_ids = kEmpty;
    CHECK(CanMergeTransferIntoGuestPass(input));
  }
  {
    const std::array<uint64_t, 2> zero_and_external = {0, kExternalRt};
    auto input = BaseInput();
    input.dest_id = kColor0Rt;
    input.guest_attachment_ids = kGuestDepthAndColor0;
    input.sampled_source_ids = zero_and_external;
    CHECK(CanMergeTransferIntoGuestPass(input));
  }
}

// ---------------------------------------------------------------------------
// Stencil DONT_CARE guest-pass epochs (stencil_pass_epoch.h,
// gpu_stencil_dont_care, Candidate 4)
// ---------------------------------------------------------------------------

void TestStencilPassEpoch() {
  using rex::graphics::vulkan::DecideInitialStencilPassOps;
  using rex::graphics::vulkan::StencilLoadOp;
  using rex::graphics::vulkan::StencilPassEpoch;
  using rex::graphics::vulkan::StencilPassInitialInput;
  using rex::graphics::vulkan::StencilPassState;
  using rex::graphics::vulkan::StencilPassNeedsReenter;
  using rex::graphics::vulkan::StencilStoreOp;
  using rex::graphics::vulkan::StoreOpNoneSupported;

  // VK_ATTACHMENT_STORE_OP_NONE is core with dynamic rendering (Vulkan
  // 1.3) and exposed by VK_KHR_dynamic_rendering below 1.3; either fact
  // alone makes it usable (the caller still gates on dynamic rendering
  // being active for the pass).
  CHECK_EQ(StoreOpNoneSupported(true, true), true);
  CHECK_EQ(StoreOpNoneSupported(true, false), true);
  CHECK_EQ(StoreOpNoneSupported(false, true), true);
  CHECK_EQ(StoreOpNoneSupported(false, false), false);

  auto AllGatesInput = [] {
    StencilPassInitialInput input;
    input.gpu_stencil_dont_care = true;
    input.use_dynamic_rendering = true;
    input.store_op_none_supported = true;
    input.has_stencil_attachment = true;
    input.force_stencil_load_store = false;
    return input;
  };

  // Every gate passes: inactive epoch, DONT_CARE load + NONE store (never
  // DONT_CARE store, which could clobber sysmem stencil on tile GPUs).
  {
    const auto decision = DecideInitialStencilPassOps(AllGatesInput());
    CHECK_EQ(decision.load_op, StencilLoadOp::kDontCare);
    CHECK_EQ(decision.store_op, StencilStoreOp::kNone);
    CHECK_EQ(decision.state, StencilPassState::kStencilInactive);
    CHECK(decision.stencil_inactive());
  }

  // Default (everything off) and each single gate failing independently:
  // legacy LOAD + STORE in the active epoch.
  {
    const auto decision = DecideInitialStencilPassOps(StencilPassInitialInput{});
    CHECK_EQ(decision.load_op, StencilLoadOp::kLoad);
    CHECK_EQ(decision.store_op, StencilStoreOp::kStore);
    CHECK_EQ(decision.state, StencilPassState::kStencilActive);
    CHECK(!decision.stencil_inactive());
  }
  {
    auto input = AllGatesInput();
    input.gpu_stencil_dont_care = false;  // CVAR off (the default)
    const auto decision = DecideInitialStencilPassOps(input);
    CHECK_EQ(decision.load_op, StencilLoadOp::kLoad);
    CHECK_EQ(decision.store_op, StencilStoreOp::kStore);
    CHECK_EQ(decision.state, StencilPassState::kStencilActive);
  }
  {
    auto input = AllGatesInput();
    input.use_dynamic_rendering = false;  // classic render-pass path
    CHECK_EQ(DecideInitialStencilPassOps(input).state, StencilPassState::kStencilActive);
    CHECK_EQ(DecideInitialStencilPassOps(input).store_op, StencilStoreOp::kStore);
  }
  {
    auto input = AllGatesInput();
    input.store_op_none_supported = false;  // no STORE_OP_NONE: never risk sysmem stencil
    CHECK_EQ(DecideInitialStencilPassOps(input).load_op, StencilLoadOp::kLoad);
    CHECK_EQ(DecideInitialStencilPassOps(input).store_op, StencilStoreOp::kStore);
    CHECK_EQ(DecideInitialStencilPassOps(input).state, StencilPassState::kStencilActive);
  }
  {
    auto input = AllGatesInput();
    input.has_stencil_attachment = false;  // color-only pass: ops are moot, epoch is active
    CHECK_EQ(DecideInitialStencilPassOps(input).state, StencilPassState::kStencilActive);
  }
  {
    auto input = AllGatesInput();
    input.force_stencil_load_store = true;  // re-entry / known stencil touch
    CHECK_EQ(DecideInitialStencilPassOps(input).load_op, StencilLoadOp::kLoad);
    CHECK_EQ(DecideInitialStencilPassOps(input).store_op, StencilStoreOp::kStore);
    CHECK_EQ(DecideInitialStencilPassOps(input).state, StencilPassState::kStencilActive);
  }

  // Exhaustive gate combinations: inactive iff cvar && dynamic &&
  // store_op_none && has_stencil && !force, and the store op is never
  // DONT_CARE under any combination.
  for (uint32_t mask = 0; mask < 32; ++mask) {
    StencilPassInitialInput input;
    input.gpu_stencil_dont_care = (mask & 1u) != 0;
    input.use_dynamic_rendering = (mask & 2u) != 0;
    input.store_op_none_supported = (mask & 4u) != 0;
    input.has_stencil_attachment = (mask & 8u) != 0;
    input.force_stencil_load_store = (mask & 16u) != 0;
    const bool expect_inactive = input.gpu_stencil_dont_care && input.use_dynamic_rendering &&
                                 input.store_op_none_supported &&
                                 input.has_stencil_attachment &&
                                 !input.force_stencil_load_store;
    const auto decision = DecideInitialStencilPassOps(input);
    CHECK_EQ(decision.stencil_inactive(), expect_inactive);
    CHECK_EQ(decision.load_op,
             expect_inactive ? StencilLoadOp::kDontCare : StencilLoadOp::kLoad);
    CHECK_EQ(decision.store_op,
             expect_inactive ? StencilStoreOp::kNone : StencilStoreOp::kStore);
    CHECK(decision.store_op != StencilStoreOp::kDontCare);
  }

  // Re-entry predicate truth table: re-enter iff open && inactive &&
  // the upcoming work touches stencil. Nothing else re-enters.
  for (bool open : {false, true}) {
    for (StencilPassState state :
         {StencilPassState::kClosed, StencilPassState::kStencilInactive,
          StencilPassState::kStencilActive}) {
      for (bool touches : {false, true}) {
        CHECK_EQ(StencilPassNeedsReenter(open, state, touches),
                 open && state == StencilPassState::kStencilInactive && touches);
      }
    }
  }

  // Fresh epoch: closed, never needs re-entry even for a stencil draw
  // (a fresh entry decides its epoch directly from the draw instead).
  {
    StencilPassEpoch epoch;
    CHECK_EQ(epoch.state(), StencilPassState::kClosed);
    CHECK_EQ(epoch.open(), false);
    CHECK_EQ(epoch.stencil_inactive(), false);
    CHECK_EQ(epoch.stencil_active(), false);
    CHECK_EQ(epoch.NeedsReenterForDraw(true), false);
    CHECK_EQ(epoch.NeedsReenterForDraw(false), false);
    CHECK_EQ(epoch.NeedsReenterForStencilTouch(true), false);
    // Marking a closed pass "re-entered" must not count as a re-entry or
    // phantom-open it.
    CHECK_EQ(epoch.MarkReenteredStencilActive(), false);
    CHECK_EQ(epoch.state(), StencilPassState::kClosed);
  }

  // Inactive epoch lifecycle: non-stencil draws stay in the pass, the
  // first stencil draw (or stencil clear/touch) requires re-entry, and
  // after re-entry the pass is active for the rest of its life.
  {
    StencilPassEpoch epoch;
    const auto decision = epoch.DecideAndEnter(AllGatesInput());
    CHECK_EQ(decision.state, StencilPassState::kStencilInactive);
    CHECK_EQ(epoch.state(), StencilPassState::kStencilInactive);
    CHECK(epoch.open());
    CHECK(epoch.stencil_inactive());

    CHECK_EQ(epoch.NeedsReenterForDraw(false), false);
    CHECK_EQ(epoch.NeedsReenterForDraw(false), false);
    CHECK_EQ(epoch.NeedsReenterForDraw(true), true);
    CHECK_EQ(epoch.NeedsReenterForStencilTouch(true), true);
    CHECK_EQ(epoch.NeedsReenterForStencilTouch(false), false);

    CHECK_EQ(epoch.MarkReenteredStencilActive(), true);
    CHECK_EQ(epoch.state(), StencilPassState::kStencilActive);
    CHECK(epoch.stencil_active());
    CHECK_EQ(epoch.NeedsReenterForDraw(true), false);
    CHECK_EQ(epoch.NeedsReenterForStencilTouch(true), false);
    // A second mark is not another re-entry.
    CHECK_EQ(epoch.MarkReenteredStencilActive(), false);

    epoch.OnPassEnded();
    CHECK_EQ(epoch.state(), StencilPassState::kClosed);
    CHECK_EQ(epoch.NeedsReenterForDraw(true), false);
  }

  // A pass entered active (CVAR off, forced, or classic path) never
  // needs re-entry, and ending it returns to closed.
  {
    StencilPassEpoch epoch;
    auto input = AllGatesInput();
    input.force_stencil_load_store = true;
    epoch.DecideAndEnter(input);
    CHECK_EQ(epoch.state(), StencilPassState::kStencilActive);
    CHECK_EQ(epoch.NeedsReenterForDraw(true), false);
    CHECK_EQ(epoch.MarkReenteredStencilActive(), false);
    epoch.OnPassEnded();
    CHECK_EQ(epoch.open(), false);

    epoch.OnPassEntered(StencilPassState::kStencilActive);  // classic render pass
    CHECK(epoch.open());
    CHECK(epoch.stencil_active());
    CHECK_EQ(epoch.NeedsReenterForDraw(true), false);
    epoch.OnPassEntered(StencilPassState::kClosed);  // transfer/swap pass took over
    CHECK_EQ(epoch.state(), StencilPassState::kClosed);
  }

  // Shadow-pass shape: a whole pass of non-stencil draws stays inactive
  // until it ends; the next pass's first draw uses stencil, so it enters
  // active directly (force) with no re-entry counted.
  {
    StencilPassEpoch epoch;
    uint32_t reentries = 0;
    epoch.DecideAndEnter(AllGatesInput());
    for (int i = 0; i < 8; ++i) {
      if (epoch.NeedsReenterForDraw(false)) {
        ++reentries;
        CHECK(epoch.MarkReenteredStencilActive());
      }
    }
    CHECK_EQ(reentries, 0u);
    CHECK(epoch.stencil_inactive());
    epoch.OnPassEnded();

    auto input = AllGatesInput();
    input.force_stencil_load_store = true;  // first draw of the new pass uses stencil
    epoch.DecideAndEnter(input);
    CHECK(epoch.stencil_active());
    CHECK_EQ(epoch.NeedsReenterForDraw(true), false);
    CHECK_EQ(reentries, 0u);
  }

  // Mixed-pass shape: inactive entry, a run of non-stencil draws, then
  // exactly one re-entry at the first stencil draw; later stencil draws
  // stay in the now-active pass.
  {
    StencilPassEpoch epoch;
    uint32_t reentries = 0;
    epoch.DecideAndEnter(AllGatesInput());
    const bool draws_use_stencil[] = {false, false, true, true, false, true};
    for (bool use_stencil : draws_use_stencil) {
      if (epoch.NeedsReenterForDraw(use_stencil)) {
        ++reentries;
        CHECK(epoch.MarkReenteredStencilActive());
      }
    }
    CHECK_EQ(reentries, 1u);
    CHECK(epoch.stencil_active());
    epoch.OnPassEnded();
    CHECK_EQ(epoch.state(), StencilPassState::kClosed);
  }
}

// ---------------------------------------------------------------------------
// Combat descriptor-memo sizing + constant-upload ring cache
// (descriptor_upload_cache.h, vulkan_descriptor_memo_capacity /
// vulkan_constant_dedup_cache, Phase 8.2)
// ---------------------------------------------------------------------------

void TestDescriptorUploadCache() {
  using namespace rex::graphics::vulkan;

  // --- Memo capacity resolution: <= 0 is exactly the legacy config. ---
  const TextureDescriptorMemoConfig legacy = ResolveTextureDescriptorMemoConfig(0);
  CHECK_EQ(legacy.capacity, kLegacyTextureDescriptorMemoCapacity);
  CHECK_EQ(legacy.buckets, kLegacyTextureDescriptorMemoBuckets);
  CHECK_EQ(legacy.expanded, false);
  CHECK(ResolveTextureDescriptorMemoConfig(-1) == legacy);
  CHECK(ResolveTextureDescriptorMemoConfig(-100000) == legacy);

  // Expanded sizes clamp to [legacy, max] and scale buckets at >= 2x entries
  // (next power of two), preserving the legacy open-addressing load factor.
  const TextureDescriptorMemoConfig expanded = ResolveTextureDescriptorMemoConfig(4096);
  CHECK_EQ(expanded.capacity, 4096u);
  CHECK_EQ(expanded.buckets, 8192u);
  CHECK_EQ(expanded.expanded, true);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(512).capacity, 512u);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(512).buckets, 1024u);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(513).buckets, 2048u);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(1000).capacity, 1000u);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(1000).buckets, 2048u);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(8192).capacity, 8192u);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(8192).buckets, 16384u);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(100000).capacity,
           kMaxTextureDescriptorMemoCapacity);
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(100000).buckets, 16384u);
  // A positive request below the legacy floor still resolves to the floor.
  CHECK_EQ(ResolveTextureDescriptorMemoConfig(1).capacity,
           kLegacyTextureDescriptorMemoCapacity);
  CHECK_EQ(TextureDescriptorMemoBucketsForCapacity(512), 1024u);
  CHECK_EQ(TextureDescriptorMemoBucketsForCapacity(1025), 4096u);

  // Bucket tables are only usable at non-zero power-of-two sizes.
  CHECK_EQ(TextureDescriptorMemoBucketsValid(0), false);
  CHECK_EQ(TextureDescriptorMemoBucketsValid(3), false);
  CHECK_EQ(TextureDescriptorMemoBucketsValid(1000), false);
  CHECK_EQ(TextureDescriptorMemoBucketsValid(1024), true);
  CHECK_EQ(TextureDescriptorMemoBucketsValid(16384), true);

  // Reset is needed on frame/config change, not on identical sizing.
  CHECK_EQ(TextureDescriptorMemoNeedsReset(legacy, 1024, legacy), false);
  CHECK_EQ(TextureDescriptorMemoNeedsReset(legacy, 1024, expanded), true);
  CHECK_EQ(TextureDescriptorMemoNeedsReset(expanded, 8192, expanded), false);
  // Empty (never-sized) bucket table counts as needing a reset even at the
  // legacy capacity, matching the first-frame memo build.
  CHECK_EQ(TextureDescriptorMemoNeedsReset(legacy, 0, legacy), true);

  // --- Constant-upload ring cache (production instantiation shape). ---
  struct FakeInfo {
    uint64_t buffer = 0;
    uint64_t offset = 0;
    uint64_t range = 0;
    bool operator==(const FakeInfo&) const = default;
  };
  // 3 slots so round-robin eviction is observable; production uses
  // kConstantUploadRingCacheSlots (16) at 768-byte Fetch / System sizes.
  using Ring = ConstantUploadRingCache<FakeInfo, 3, 16>;
  auto contents = [](uint8_t seed) {
    std::array<uint8_t, 16> bytes;
    bytes.fill(seed);
    return bytes;
  };
  const auto a = contents(0xA0);
  const auto b = contents(0xB0);
  const auto c = contents(0xC0);
  const auto d = contents(0xD0);
  const FakeInfo info_a{0x1100, 0, 768};
  const FakeInfo info_b{0x1100, 768, 768};
  const FakeInfo info_c{0x2200, 0, 768};
  const FakeInfo info_d{0x2200, 768, 768};

  Ring ring;
  CHECK_EQ(ring.Find(a.data()), -1);
  CHECK_EQ(ring.Store(a.data(), info_a), 0u);
  CHECK_EQ(ring.Find(a.data()), 0);
  CHECK(ring.slot(0).valid);
  CHECK(ring.slot(0).info == info_a);

  // The combat pattern the single-entry dedup misses: A uploads, B uploads,
  // then A again - the ring still holds A (with its original allocation).
  CHECK_EQ(ring.Store(b.data(), info_b), 1u);
  CHECK_EQ(ring.Find(a.data()), 0);
  CHECK_EQ(ring.Find(b.data()), 1);
  CHECK(ring.slot(ring.Find(a.data())).info == info_a);
  CHECK(ring.slot(ring.Find(b.data())).info == info_b);

  // Byte-exact keys: a one-byte difference in any field is a miss (the
  // production contents change with even one fetch slot or one System
  // field), so a hit can never serve stale constants.
  auto a_last_byte_differs = a;
  a_last_byte_differs.back() ^= 0x01;
  CHECK_EQ(ring.Find(a_last_byte_differs.data()), -1);
  auto a_first_byte_differs = a;
  a_first_byte_differs.front() ^= 0x80;
  CHECK_EQ(ring.Find(a_first_byte_differs.data()), -1);

  // Round-robin replacement evicts the oldest entry once full.
  CHECK_EQ(ring.Store(c.data(), info_c), 2u);
  CHECK_EQ(ring.Find(a.data()), 0);
  CHECK_EQ(ring.Store(d.data(), info_d), 0u);
  CHECK_EQ(ring.Find(a.data()), -1);
  CHECK_EQ(ring.Find(b.data()), 1);
  CHECK_EQ(ring.Find(c.data()), 2);
  CHECK_EQ(ring.Find(d.data()), 0);
  CHECK(ring.slot(0).info == info_d);

  // Stored contents are copies: mutating the caller's buffer afterwards
  // does not corrupt the slot (production passes register-file memory).
  auto mutable_b = b;
  CHECK_EQ(ring.Find(mutable_b.data()), 1);
  mutable_b.fill(0xFF);
  CHECK_EQ(ring.Find(b.data()), 1);
  CHECK_EQ(ring.Find(mutable_b.data()), -1);

  // Frame reset (production: frame_current_ change / dedup off / pool
  // clear) invalidates every slot and restarts replacement at slot 0, so
  // no allocation handle can be served in a later frame.
  ring.Reset();
  CHECK_EQ(ring.Find(b.data()), -1);
  CHECK_EQ(ring.slot(1).valid, false);
  CHECK_EQ(ring.Store(b.data(), info_b), 0u);
  CHECK_EQ(ring.Find(b.data()), 0);

  // Production slot counts/sizes stay sane.
  CHECK_EQ(kConstantUploadRingCacheSlots, 16u);
  using ProductionFetchRing = ConstantUploadRingCache<FakeInfo, kConstantUploadRingCacheSlots,
                                                      sizeof(uint32_t) * 6 * 32>;
  ProductionFetchRing fetch_ring;
  std::array<uint8_t, sizeof(uint32_t) * 6 * 32> fetch{};
  fetch.fill(0x5A);
  fetch_ring.Store(fetch.data(), info_a);
  CHECK_EQ(fetch_ring.Find(fetch.data()), 0);
  fetch[0] ^= 0x01;
  CHECK_EQ(fetch_ring.Find(fetch.data()), -1);
}

// ---------------------------------------------------------------------------
// Atalho direct-to-texture imageStore (atalho_direct_eligibility.h,
// gpu_atalho_direct_texture)
// ---------------------------------------------------------------------------

void TestAtalhoDirectEligibility() {
  using rex::graphics::vulkan::AtalhoDirectEligibilityInput;
  using rex::graphics::vulkan::AtalhoDirectEstado;
  using rex::graphics::vulkan::AtalhoDirectStorageUsageInput;
  using rex::graphics::vulkan::CanAtalhoDirectTexture;
  using rex::graphics::vulkan::ShouldAddAtalhoStorageUsage;

  auto BaseInput = [] {
    AtalhoDirectEligibilityInput input;
    input.cvar_enabled = true;
    input.format_supports_storage_image = true;
    input.texture_exists = true;
    input.texture_has_storage_usage = true;
    input.has_storage_view = true;
    input.estado = AtalhoDirectEstado::kBom;
    input.dest_base = 0x1F5F8000u;
    input.texture_base = 0x1F5F8000u;
    input.resolve_width = 1280;
    input.resolve_height = 720;
    input.resolve_host_width = 1280;
    input.resolve_host_height = 720;
    input.texture_width = 1280;
    input.texture_height = 720;
    input.texture_host_width = 1280;
    input.texture_host_height = 720;
    input.texture_mip_max_level = 0;
    input.texture_mip_levels = 1;
    input.texture_array_layers = 1;
    input.texture_is_2d = true;
    input.texture_is_single_layer = true;
    input.texture_is_tiled = true;
    input.dest_is_partial_rect = false;
    input.blit_scaling_mismatch = false;
    return input;
  };
  auto Rejects = [](AtalhoDirectEligibilityInput input) {
    CHECK_EQ(CanAtalhoDirectTexture(input), false);
  };

  // Exact whole-texture 1:1 match with every precondition -> direct.
  CHECK(CanAtalhoDirectTexture(BaseInput()));

  // Feature/format/existence gates.
  {
    auto input = BaseInput();
    input.cvar_enabled = false;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.format_supports_storage_image = false;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_exists = false;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_has_storage_usage = false;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.has_storage_view = false;
    Rejects(input);
  }

  // Only a proven (kBom) destination may be written directly: unknown
  // (first frame / forced take) and poisoned (kRuim) fall back.
  {
    auto input = BaseInput();
    input.estado = AtalhoDirectEstado::kDesconhecido;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.estado = AtalhoDirectEstado::kRuim;
    Rejects(input);
  }

  // Base-address and partial-rectangle gates: the shader writes at
  // the origin, so any offset or sub-rectangle cannot be direct.
  {
    auto input = BaseInput();
    input.dest_base = 0;
    input.texture_base = 0;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_base = 0x1F5F9000u;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.dest_is_partial_rect = true;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.blit_scaling_mismatch = true;
    Rejects(input);
  }

  // Exact guest and host size match, both axes, no zero extents.
  {
    auto input = BaseInput();
    input.resolve_width = 0;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.resolve_width = 640;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.resolve_height = 360;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_width = 2560;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_height = 719;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.resolve_host_width = 2560;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_host_height = 1440;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.resolve_host_height = 0;
    Rejects(input);
  }

  // Single-layer 2D, base mip only, tiled (mirrors PlanAtalho).
  {
    auto input = BaseInput();
    input.texture_mip_max_level = 1;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_mip_levels = 2;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_array_layers = 2;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_is_2d = false;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_is_single_layer = false;
    Rejects(input);
  }
  {
    auto input = BaseInput();
    input.texture_is_tiled = false;
    Rejects(input);
  }

  // --- Storage-usage creation gate (the Turnip/UBWC guard) ---
  // The gate is shape-only: no atalho-tracking/kBom state is an input,
  // so a persistent RT texture created on frame 1 (before its base
  // reaches kBom) gets storage usage. Block-compressed (DXT/BC) and
  // mipmapped textures are the ones kept on the usual usage flags.
  auto BaseStorageInput = [] {
    AtalhoDirectStorageUsageInput input;
    input.cvar_enabled = true;
    input.texture_block_compressed = false;
    input.format_supports_storage_image = true;
    input.texture_base = 0x1F5F8000u;
    input.texture_mip_max_level = 0;
    input.texture_array_layers = 1;
    input.texture_is_2d = true;
    input.texture_is_single_layer = true;
    input.texture_is_tiled = true;
    input.texture_scaled_resolve = false;
    input.texture_signed_separate = false;
    return input;
  };
  auto RejectsStorage = [](AtalhoDirectStorageUsageInput input) {
    CHECK_EQ(ShouldAddAtalhoStorageUsage(input), false);
  };

  CHECK(ShouldAddAtalhoStorageUsage(BaseStorageInput()));
  {
    auto input = BaseStorageInput();
    input.cvar_enabled = false;  // default-off: never add storage usage
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_block_compressed = true;  // DXT/BC world texture
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.format_supports_storage_image = false;
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_base = 0;
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_mip_max_level = 3;
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_array_layers = 6;  // cube / stacked layers
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_is_2d = false;
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_is_single_layer = false;
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_is_tiled = false;
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_scaled_resolve = true;
    RejectsStorage(input);
  }
  {
    auto input = BaseStorageInput();
    input.texture_signed_separate = true;
    RejectsStorage(input);
  }
}

// ---------------------------------------------------------------------------
// Fixed-point RGBA16 atalho resolves (atalho_fixed16_eligibility.h,
// gpu_atalho_rgba16f, Phase 8.1a)
// ---------------------------------------------------------------------------

void TestAtalhoFixed16Eligibility() {
  using rex::graphics::vulkan::AtalhoExpFactor;
  using rex::graphics::vulkan::AtalhoFixed16EligibilityInput;
  using rex::graphics::vulkan::Fixed16ComponentToGuestValue;
  using rex::graphics::vulkan::Fixed16Dest26SampledValue;
  using rex::graphics::vulkan::PlanAtalhoFixed16;
  using rex::graphics::vulkan::QuantizeGuestValueToUnorm16;
  using rex::graphics::vulkan::kAtalhoFixed16DestFormat;
  using rex::graphics::vulkan::kAtalhoFixed16RtFormat;
  using rex::graphics::vulkan::kAtalhoFloat16DestFormat;

  // Verified xenos enum values (include/rex/graphics/xenos.h): rt 5 is
  // the signed fixed-point k_16_16_16_16 (the FLOAT render target is
  // 7), dest 26 is fixed k_16_16_16_16, dest 32 is k_16_16_16_16_FLOAT.
  CHECK_EQ(kAtalhoFixed16RtFormat, 5u);
  CHECK_EQ(kAtalhoFixed16DestFormat, 26u);
  CHECK_EQ(kAtalhoFloat16DestFormat, 32u);

  auto BaseInput = [] {
    AtalhoFixed16EligibilityInput input;
    input.cvar_enabled = true;
    input.rt_format = kAtalhoFixed16RtFormat;
    input.dest_format = kAtalhoFixed16DestFormat;
    input.source_is_uint16x4 = true;
    input.image_store_enabled = true;
    input.dest_host_is_unorm16 = true;
    input.sfloat_pipeline_available = true;
    input.unorm16_pipeline_available = true;
    return input;
  };
  auto Mode = [](const AtalhoFixed16EligibilityInput& input) {
    return uint32_t(PlanAtalhoFixed16(input));
  };

  // Measured combat resolves: rt 5 -> dest 26 (UNORM16 host) -> mode 6,
  // and the SFLOAT-fallback host format -> mode 5.
  CHECK_EQ(Mode(BaseInput()), 6u);
  {
    auto input = BaseInput();
    input.dest_host_is_unorm16 = false;
    input.dest_host_is_sfloat = true;
    CHECK_EQ(Mode(input), 5u);
  }
  // rt 5 -> dest 32 (half-float texture): unclamped SFLOAT store, mode 2.
  {
    auto input = BaseInput();
    input.dest_format = kAtalhoFloat16DestFormat;
    input.dest_host_is_unorm16 = false;
    input.dest_host_is_sfloat = true;
    CHECK_EQ(Mode(input), 2u);
  }

  // Default-off CVAR preserves the legacy rejection for every combo.
  {
    auto input = BaseInput();
    input.cvar_enabled = false;
    CHECK_EQ(Mode(input), 0u);
    input.dest_format = kAtalhoFloat16DestFormat;
    input.dest_host_is_unorm16 = false;
    input.dest_host_is_sfloat = true;
    CHECK_EQ(Mode(input), 0u);
  }
  // Depth, non-fixed render targets (incl. the FLOAT rt 7, which the
  // legacy path already handles), and non-26/32 destinations (incl.
  // EXPAND 29) are never admitted by this predicate.
  {
    auto input = BaseInput();
    input.is_depth = true;
    CHECK_EQ(Mode(input), 0u);
  }
  for (uint32_t rt : {0u, 6u, 7u, 10u, 12u}) {
    auto input = BaseInput();
    input.rt_format = rt;
    CHECK_EQ(Mode(input), 0u);
  }
  for (uint32_t dest : {0u, 6u, 7u, 21u, 29u, 31u}) {
    auto input = BaseInput();
    input.dest_format = dest;
    CHECK_EQ(Mode(input), 0u);
  }
  // The fixed bits must come through the UINT transfer view and
  // take the imageStore path.
  {
    auto input = BaseInput();
    input.source_is_uint16x4 = false;
    CHECK_EQ(Mode(input), 0u);
  }
  {
    auto input = BaseInput();
    input.image_store_enabled = false;
    CHECK_EQ(Mode(input), 0u);
  }
  // Odin3 regression (borderlands_120.log, gpu_atalho_rgba16f=true):
  // 328x184 rt 5 -> dest 26 bias -5 and 640x360 rt 5 -> dest 32
  // bias 0 still logged "formato do render target". Root cause was
  // the removed copy_dest_endian==kNone gate: 16-bit-per-channel
  // resolves carry k8in16/k8in32, which only orders guest-RAM bytes
  // in the normal copy - the imageStore atalho writes a host-format
  // Vulkan image directly (as the legacy rt 7 -> dest 32 path,
  // which never consults the field, always did). PlanAtalhoFixed16
  // therefore takes no endian input; the exact measured combos
  // (biases ride exp_factor host-side, not this predicate) admit:
  {
    auto input = BaseInput();  // dest 26, UNORM16 host (328x184, bias -5)
    CHECK_EQ(Mode(input), 6u);
    input.dest_host_is_unorm16 = false;
    input.dest_host_is_sfloat = true;  // dest 26, SFLOAT fallback host
    CHECK_EQ(Mode(input), 5u);
    input.dest_format = kAtalhoFloat16DestFormat;  // dest 32 (640x360, bias 0)
    CHECK_EQ(Mode(input), 2u);
  }
  // Pipeline availability gates each host-format variant.
  {
    auto input = BaseInput();
    input.unorm16_pipeline_available = false;
    CHECK_EQ(Mode(input), 0u);
  }
  {
    auto input = BaseInput();
    input.dest_host_is_unorm16 = false;
    input.dest_host_is_sfloat = true;
    input.sfloat_pipeline_available = false;
    CHECK_EQ(Mode(input), 0u);
  }
  {
    auto input = BaseInput();
    input.dest_format = kAtalhoFloat16DestFormat;
    input.dest_host_is_unorm16 = false;
    input.dest_host_is_sfloat = true;
    input.sfloat_pipeline_available = false;
    CHECK_EQ(Mode(input), 0u);
  }
  // A destination host format that is neither UNORM16 nor SFLOAT16
  // (e.g. UNORM8) is never admitted.
  {
    auto input = BaseInput();
    input.dest_host_is_unorm16 = false;
    CHECK_EQ(Mode(input), 0u);
  }

  // Exponent-bias scaling: exact powers of two, including the
  // measured bloom bias -5 (ldexp(val, -5) = val/32).
  CHECK_EQ(AtalhoExpFactor(0), 1.0f);
  CHECK_EQ(AtalhoExpFactor(-5), 1.0f / 32.0f);
  CHECK_EQ(AtalhoExpFactor(5), 32.0f);
  CHECK_EQ(AtalhoExpFactor(-1), 0.5f);
  CHECK_EQ(AtalhoExpFactor(1), 2.0f);

  // Fixed16 decode mirrors the resolve copy shader:
  // max(int16 * (32/32767), -1).
  CHECK_EQ(Fixed16ComponentToGuestValue(0), 0.0f);
  CHECK(std::fabs(Fixed16ComponentToGuestValue(32767) - 32.0f) < 1e-3f);
  CHECK(std::fabs(Fixed16ComponentToGuestValue(1024) - 1.0f) < 1e-3f);
  CHECK(std::fabs(Fixed16ComponentToGuestValue(512) - 0.5f) < 1e-3f);
  CHECK_EQ(Fixed16ComponentToGuestValue(-32768), -1.0f);
  CHECK_EQ(Fixed16ComponentToGuestValue(-1024), -1.0f);

  // dest-26 UNORM16 quantization: trunc(clamp(v,0,1)*65535 + 0.5).
  CHECK_EQ(QuantizeGuestValueToUnorm16(0.0f), uint16_t(0));
  CHECK_EQ(QuantizeGuestValueToUnorm16(1.0f), uint16_t(65535));
  CHECK_EQ(QuantizeGuestValueToUnorm16(0.5f), uint16_t(32768));
  CHECK_EQ(QuantizeGuestValueToUnorm16(0.25f), uint16_t(16384));
  CHECK_EQ(QuantizeGuestValueToUnorm16(-1.0f), uint16_t(0));
  CHECK_EQ(QuantizeGuestValueToUnorm16(2.0f), uint16_t(65535));

  // End to end dest-26 sampled values (decode -> exp -> quantize):
  // full-scale with the measured bias -5 lands at 1.0, a mid-scale
  // component at bias 0 saturates through the [0,1] clamp, and a
  // negative component clamps to the -1 FMax floor then to 0.
  CHECK(std::fabs(Fixed16Dest26SampledValue(32767, -5) - 1.0f) < 1e-3f);
  CHECK(std::fabs(Fixed16Dest26SampledValue(16384, 0) - 1.0f) < 1e-3f);
  CHECK(std::fabs(Fixed16Dest26SampledValue(32767, 0) - 1.0f) < 1e-3f);
  CHECK(std::fabs(Fixed16Dest26SampledValue(1024, -5) - (1.0f / 32.0f)) < 1e-4f);
  CHECK_EQ(Fixed16Dest26SampledValue(-1024, 0), 0.0f);
  CHECK_EQ(Fixed16Dest26SampledValue(-32768, -5), 0.0f);
  CHECK_EQ(Fixed16Dest26SampledValue(0, -5), 0.0f);
}

// ---------------------------------------------------------------------------
// 16-pixel render-target extent padding (rt_extent_align.h,
// gpu_rt_align_16, Phase 12.1)
// ---------------------------------------------------------------------------

void TestRenderTargetExtentAlign16() {
  using rex::graphics::vulkan::AlignRenderTargetExtent16;
  using rex::graphics::vulkan::RenderTargetExtent16;

  // Generous device limits (real maxImageDimension2D / maxFramebuffer*
  // values are far above every extent exercised here).
  constexpr uint32_t kMax = 16384;

  auto Expect = [](RenderTargetExtent16 actual, uint32_t expected_width,
                   uint32_t expected_height) {
    CHECK_EQ(actual.width, expected_width);
    CHECK_EQ(actual.height, expected_height);
  };

  // CVAR off: passthrough, even for extents that are not 16-aligned.
  Expect(AlignRenderTargetExtent16(360, 1824, kMax, kMax, false), 360, 1824);
  Expect(AlignRenderTargetExtent16(680, 968, kMax, kMax, false), 680, 968);
  Expect(AlignRenderTargetExtent16(1, 1, kMax, kMax, false), 1, 1);
  Expect(AlignRenderTargetExtent16(1280, 2048, kMax, kMax, false), 1280, 2048);

  // Already 16-aligned extents are unchanged when the CVAR is on.
  Expect(AlignRenderTargetExtent16(1280, 2048, kMax, kMax, true), 1280, 2048);
  Expect(AlignRenderTargetExtent16(16, 16, kMax, kMax, true), 16, 16);

  // The four real non-16-aligned 4x MSAA targets from the [rt-align] probe
  // on the Borderlands 2 MAIN MENU.
  Expect(AlignRenderTargetExtent16(360, 1824, kMax, kMax, true), 368, 1824);
  Expect(AlignRenderTargetExtent16(680, 968, kMax, kMax, true), 688, 976);
  Expect(AlignRenderTargetExtent16(440, 1496, kMax, kMax, true), 448, 1504);
  Expect(AlignRenderTargetExtent16(200, 3280, kMax, kMax, true), 208, 3280);

  // Max-limit clamping: the padded extent never exceeds the max, and the
  // dimension whose aligned size fits is still padded.
  // Width clamps below its aligned size (368) but stays above the original.
  Expect(AlignRenderTargetExtent16(360, 1824, 363, kMax, true), 363, 1824);
  // Height clamps below its aligned size (976) but stays above the original.
  Expect(AlignRenderTargetExtent16(680, 968, kMax, 970, true), 688, 970);
  // A max exactly at the aligned size still allows full padding.
  Expect(AlignRenderTargetExtent16(360, 968, 368, 976, true), 368, 976);
  // A max equal to the original size leaves that dimension unpadded (never
  // shrunk below min(value, max)) while the other dimension still pads.
  Expect(AlignRenderTargetExtent16(360, 968, 360, kMax, true), 360, 976);
  // An original already above the max clamps to min(value, max) per axis.
  Expect(AlignRenderTargetExtent16(2000, 2000, 1024, 512, true), 1024, 512);
  Expect(AlignRenderTargetExtent16(361, 1824, 360, kMax, true), 360, 1824);
  // A zero max means no limit was supplied: padding is not clamped to zero.
  Expect(AlignRenderTargetExtent16(360, 1824, 0, 0, true), 368, 1824);

  // Zero dimensions pass through unchanged on either axis, CVAR on or off.
  Expect(AlignRenderTargetExtent16(0, 720, kMax, kMax, true), 0, 720);
  Expect(AlignRenderTargetExtent16(1280, 0, kMax, kMax, true), 1280, 0);
  Expect(AlignRenderTargetExtent16(0, 0, kMax, kMax, true), 0, 0);
  Expect(AlignRenderTargetExtent16(0, 17, kMax, kMax, false), 0, 17);
  Expect(AlignRenderTargetExtent16(0, 17, kMax, kMax, true), 0, 17);
}

// ADPF frame-work helpers (Phase 6.5): the pure budget/work arithmetic the
// Vulkan command processor brackets a guest frame with.  Session/lifecycle
// behavior lives in tests/performance_hint_tests.cpp.
void TestPerformanceHintFrameWorkHelpers() {
  // 85% of the default 33.33 ms (30 FPS) budget leaves presenter headroom.
  CHECK_EQ(rex::platform::kPerformanceHintDefaultFrameBudgetNs,
           static_cast<int64_t>(33'333'333));
  CHECK_EQ(rex::platform::PerformanceHintTargetWorkNs(33'333'333),
           static_cast<int64_t>(28'333'333));
  CHECK_EQ(rex::platform::PerformanceHintTargetWorkNs(16'666'667),
           static_cast<int64_t>(14'166'666));
  CHECK_EQ(rex::platform::PerformanceHintTargetWorkNs(0), static_cast<int64_t>(0));
  CHECK_EQ(rex::platform::PerformanceHintTargetWorkNs(-1), static_cast<int64_t>(0));

  // Only a strictly increasing, started bracket yields a sample.
  CHECK_EQ(rex::platform::PerformanceHintFrameWorkNs(100, 250),
           static_cast<int64_t>(150));
  CHECK_EQ(rex::platform::PerformanceHintFrameWorkNs(0, 250), static_cast<int64_t>(0));
  CHECK_EQ(rex::platform::PerformanceHintFrameWorkNs(250, 250), static_cast<int64_t>(0));
  CHECK_EQ(rex::platform::PerformanceHintFrameWorkNs(250, 100), static_cast<int64_t>(0));

  // Host (non-Android) build: the stub never enables hints; the Android
  // build returns the default-off CVAR here.
  CHECK(!rex::platform::PerformanceHintEnabled());
}

// ---------------------------------------------------------------------------
// Warm-boot presentation hold (presentation_hold.h,
// vulkan_hold_present_while_creating)
// ---------------------------------------------------------------------------

void TestPresentationHoldPolicy() {
  using rex::graphics::vulkan::PresentationHoldInput;
  using rex::graphics::vulkan::ShouldHoldPresentWhileCreating;

  // Feature on (default) + creating: hold. Feature on + idle: present.
  CHECK(ShouldHoldPresentWhileCreating(PresentationHoldInput{true, true, false}));
  CHECK(ShouldHoldPresentWhileCreating(PresentationHoldInput{true, true, true}));
  CHECK(!ShouldHoldPresentWhileCreating(PresentationHoldInput{true, false, false}));
  // Feature off: never hold, even while creating (legacy behaviour).
  CHECK(!ShouldHoldPresentWhileCreating(PresentationHoldInput{false, true, false}));
  CHECK(!ShouldHoldPresentWhileCreating(PresentationHoldInput{false, false, false}));
  // Pending-pipeline frame alone does not extend this hold (handled by
  // ShouldHoldIncompleteFrame under async modes).
  CHECK(!ShouldHoldPresentWhileCreating(PresentationHoldInput{true, false, true}));
  // Default-constructed input holds while creating (feature default on).
  PresentationHoldInput input;
  input.creating_pipelines = true;
  CHECK(ShouldHoldPresentWhileCreating(input));
}

// ---------------------------------------------------------------------------
// Async pipeline-miss skip policy (Phase 2.6 cold-cache glyph loss)
// ---------------------------------------------------------------------------

void TestPipelineSkipPolicy() {
  using rex::graphics::vulkan::DecidePipelineMissingAction;
  using rex::graphics::vulkan::FoundPipelineNeedsSyncCreate;
  using rex::graphics::vulkan::PipelineMissingAction;
  using rex::graphics::vulkan::PipelineSkipPolicyInput;
  using rex::graphics::vulkan::ShouldHoldIncompleteFrame;

  // Args: never_skip_persistent, async_compilation, never_blocks,
  // memexport, has_depth_attachment, depth_test_enabled, depth_write_enabled.
  auto decide = [](bool never_skip_persistent, bool async_compilation, bool never_blocks,
                   bool memexport, bool has_depth_attachment, bool depth_test_enabled,
                   bool depth_write_enabled) {
    PipelineSkipPolicyInput input;
    input.cvar_enabled = never_skip_persistent;
    input.async_shader_compilation = async_compilation;
    input.never_blocks = never_blocks;
    input.memexport_writes_possible = memexport;
    input.has_depth_attachment = has_depth_attachment;
    input.depth_test_enabled = depth_test_enabled;
    input.depth_write_enabled = depth_write_enabled;
    return DecidePipelineMissingAction(input);
  };

  // No async skipping configured: misses already compile synchronously,
  // whatever the draw shape (default behaviour is preserved).
  CHECK_EQ(decide(true, false, false, false, false, false, false),
           PipelineMissingAction::kCompileSynchronously);
  CHECK_EQ(decide(true, false, false, true, false, false, false),
           PipelineMissingAction::kCompileSynchronously);
  CHECK_EQ(decide(false, false, false, false, true, true, true),
           PipelineMissingAction::kCompileSynchronously);

  // Phase 2.6 never-blocks mode: transient 3D scene draws (depth
  // attachment bound AND depth test/write enabled) may be skipped and
  // the frame held; persistent-risk draws must not.
  // 3D opaque scene draw: test + write on.
  CHECK_EQ(decide(true, true, true, false, true, true, true), PipelineMissingAction::kSkipDraw);
  // 3D transparent scene draw: test on, write off.
  CHECK_EQ(decide(true, false, true, false, true, true, false), PipelineMissingAction::kSkipDraw);
  // Depth write on (test off) with an attachment still counts as a
  // depth-using scene draw.
  CHECK_EQ(decide(true, true, true, false, true, false, true), PipelineMissingAction::kSkipDraw);
  // Memexport writes guest memory: dropping the draw loses the write.
  CHECK_EQ(decide(true, true, true, true, true, true, true),
           PipelineMissingAction::kCompileSynchronously);
  CHECK_EQ(decide(true, true, true, true, false, false, false),
           PipelineMissingAction::kCompileSynchronously);
  // Color-only no-attachment 2D/UI/font-atlas draws may resolve into a
  // guest-cached texture; one skip permanently blanks those glyphs.
  CHECK_EQ(decide(true, true, true, false, false, false, false),
           PipelineMissingAction::kCompileSynchronously);
  // No attachment stays persistent-risk even if RB_DEPTHCONTROL has
  // test/write bits set.
  CHECK_EQ(decide(true, true, true, false, false, true, true),
           PipelineMissingAction::kCompileSynchronously);
  // Scaleform/UE3 UI with a D24S8 attachment still bound (stencil
  // clipping/masking) but z_enable == z_write_enable == false: pure 2D
  // glyph/post draws. Attachment presence alone must not classify
  // these transient - one cold-cache skip permanently blanks glyphs.
  CHECK_EQ(decide(true, true, true, false, true, false, false),
           PipelineMissingAction::kCompileSynchronously);

  // Placeholder mode (async on, never-blocks off) skips draws the same
  // way, so the same protection applies there.
  CHECK_EQ(decide(true, true, false, false, true, true, true), PipelineMissingAction::kSkipDraw);
  CHECK_EQ(decide(true, true, false, false, true, false, false),
           PipelineMissingAction::kCompileSynchronously);
  CHECK_EQ(decide(true, true, false, true, true, true, true),
           PipelineMissingAction::kCompileSynchronously);

  // CVAR off: exact legacy behaviour (any async miss may skip).
  CHECK_EQ(decide(false, true, true, false, false, false, false), PipelineMissingAction::kSkipDraw);
  CHECK_EQ(decide(false, true, true, true, true, true, true), PipelineMissingAction::kSkipDraw);
  CHECK_EQ(decide(false, true, false, false, true, false, false), PipelineMissingAction::kSkipDraw);

  // Swap hold predicate: only when async skipping is on, incomplete
  // frames are hidden, and this frame actually used placeholder or
  // pending work.
  CHECK(ShouldHoldIncompleteFrame(true, true, true, false, true));
  CHECK(ShouldHoldIncompleteFrame(true, false, true, true, false));
  CHECK(ShouldHoldIncompleteFrame(false, true, true, true, true));
  CHECK(!ShouldHoldIncompleteFrame(true, true, true, false, false));
  CHECK(!ShouldHoldIncompleteFrame(false, false, true, true, true));
  CHECK(!ShouldHoldIncompleteFrame(true, true, false, false, true));   // hold disabled
  CHECK(!ShouldHoldIncompleteFrame(true, true, false, true, false));   // hold disabled

  // Found-pipeline sync-create decision (Phase 2.6 patch 69): a
  // persistent-risk draw whose existing pipeline entry has no ready
  // real pipeline yet (null handle, still pending, or placeholder)
  // must sync-create on the command thread instead of re-queueing
  // async and skipping the draw. Ready entries and legacy transient
  // draws keep the async queue/skip behaviour.
  CHECK(FoundPipelineNeedsSyncCreate(true, false));
  CHECK(!FoundPipelineNeedsSyncCreate(true, true));
  CHECK(!FoundPipelineNeedsSyncCreate(false, false));
  CHECK(!FoundPipelineNeedsSyncCreate(false, true));
}

void TestTextureEvictionBudget() {
  using rex::graphics::ComputeTextureEvictionBudget;
  using rex::graphics::IsTextureProtectedFromEviction;
  using rex::graphics::kTextureEvictionUnbounded;

  constexpr uint64_t kSoftLimit = 400;
  constexpr uint64_t kHardLimit = 800;
  constexpr uint32_t kSoftBudget = 8;
  constexpr uint32_t kHardBudget = 32;

  // Legacy unbounded: a zero soft budget disables budgeting entirely,
  // whatever the pressure (the cache loop's own break conditions and
  // lifetime rule still apply, exactly as before).
  CHECK_EQ(ComputeTextureEvictionBudget(0, kSoftLimit, kHardLimit, 0, kHardBudget),
           kTextureEvictionUnbounded);
  CHECK_EQ(ComputeTextureEvictionBudget(401, kSoftLimit, kHardLimit, 0, kHardBudget),
           kTextureEvictionUnbounded);
  CHECK_EQ(ComputeTextureEvictionBudget(100000, kSoftLimit, kHardLimit, 0, kHardBudget),
           kTextureEvictionUnbounded);
  CHECK_EQ(ComputeTextureEvictionBudget(100000, kSoftLimit, kHardLimit, 0, 0),
           kTextureEvictionUnbounded);

  // At or below the soft limit: no evictions this pass.
  CHECK_EQ(ComputeTextureEvictionBudget(0, kSoftLimit, kHardLimit, kSoftBudget, kHardBudget),
           uint64_t{0});
  CHECK_EQ(ComputeTextureEvictionBudget(399, kSoftLimit, kHardLimit, kSoftBudget, kHardBudget),
           uint64_t{0});
  CHECK_EQ(ComputeTextureEvictionBudget(kSoftLimit, kSoftLimit, kHardLimit, kSoftBudget,
                                        kHardBudget),
           uint64_t{0});

  // Between soft and hard (hard limit itself is not yet exceeded): the
  // small steady-state soft budget.
  CHECK_EQ(ComputeTextureEvictionBudget(401, kSoftLimit, kHardLimit, kSoftBudget, kHardBudget),
           uint64_t{kSoftBudget});
  CHECK_EQ(ComputeTextureEvictionBudget(600, kSoftLimit, kHardLimit, kSoftBudget, kHardBudget),
           uint64_t{kSoftBudget});
  CHECK_EQ(ComputeTextureEvictionBudget(kHardLimit, kSoftLimit, kHardLimit, kSoftBudget,
                                        kHardBudget),
           uint64_t{kSoftBudget});

  // Above the hard limit: the larger emergency drain.
  CHECK_EQ(ComputeTextureEvictionBudget(801, kSoftLimit, kHardLimit, kSoftBudget, kHardBudget),
           uint64_t{kHardBudget});
  CHECK_EQ(ComputeTextureEvictionBudget(100000, kSoftLimit, kHardLimit, kSoftBudget, kHardBudget),
           uint64_t{kHardBudget});

  // A zero hard budget falls back to the soft budget, and a hard budget
  // smaller than the soft budget never shrinks the emergency drain.
  CHECK_EQ(ComputeTextureEvictionBudget(801, kSoftLimit, kHardLimit, kSoftBudget, 0),
           uint64_t{kSoftBudget});
  CHECK_EQ(ComputeTextureEvictionBudget(801, kSoftLimit, kHardLimit, 100, kHardBudget),
           uint64_t{100});

  // Misconfigured limits (hard < soft): the hard check runs first, so
  // pressure past the hard limit still gets the emergency drain.
  CHECK_EQ(ComputeTextureEvictionBudget(900, 1000, kHardLimit, kSoftBudget, kHardBudget),
           uint64_t{kHardBudget});

  // Current/previous-frame protection.
  CHECK(IsTextureProtectedFromEviction(5, 5));        // current frame
  CHECK(IsTextureProtectedFromEviction(4, 5));        // previous frame
  CHECK_EQ(IsTextureProtectedFromEviction(3, 5), false);  // older
  CHECK_EQ(IsTextureProtectedFromEviction(0, 5), false);  // much older
  // Usage ahead of the current clock is in-flight work the completion
  // clock has not reached; it must not be retired either.
  CHECK(IsTextureProtectedFromEviction(6, 5));

  // current_frame == 0 has no previous frame and must not underflow-wrap:
  // frame 0 itself is current (protected), frame 0 stays protected as
  // the previous frame of frame 1, and unprotected from frame 2 on.
  CHECK(IsTextureProtectedFromEviction(0, 0));
  CHECK(IsTextureProtectedFromEviction(0, 1));
  CHECK_EQ(IsTextureProtectedFromEviction(0, 2), false);
  CHECK(IsTextureProtectedFromEviction(5, 0));  // ahead of clock 0

  // Top of the range: previous-frame arithmetic must not wrap there either.
  CHECK(IsTextureProtectedFromEviction(~uint64_t{0}, ~uint64_t{0}));
  CHECK(IsTextureProtectedFromEviction(~uint64_t{0} - 1, ~uint64_t{0}));
  CHECK_EQ(IsTextureProtectedFromEviction(0, ~uint64_t{0}), false);
}

// ---------------------------------------------------------------------------
// Vulkan cache safe-start recovery + compaction (Phase 2.7)
// ---------------------------------------------------------------------------

void TestCacheRecoverySafeStart() {
  namespace cr = rex::graphics::vulkan::cache_recovery;
  using cr::CacheFileRecoveryKind;
  using cr::StartupDecisionKind;

  auto write_text = [](const std::filesystem::path& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
  };
  auto read_text = [](const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  };

  const auto dir = std::filesystem::temp_directory_path() / "bl2-cache-recovery-test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  const std::filesystem::path spirv_file = dir / "5454087C.vkspv";
  const std::filesystem::path xsh_file = dir / "5454087C.xsh";
  auto observe_suspects = [&] {
    std::vector<cr::SuspectCacheFile> suspects;
    for (const auto& file : {spirv_file, xsh_file}) {
      suspects.push_back(cr::SuspectCacheFile{file, cr::FileExists(file),
                                              cr::FileExists(cr::OldPathFor(file))});
    }
    return suspects;
  };

  // Suspect classification: only the persistent cache files, never the
  // `.old` snapshots, markers or scratch files.
  CHECK(cr::IsSuspectCacheFilename(spirv_file));
  CHECK(cr::IsSuspectCacheFilename(xsh_file));
  CHECK(cr::IsSuspectCacheFilename(dir / "5454087C.fbo.vk.xpso"));
  CHECK(cr::IsSuspectCacheFilename(dir / "5454087C.0001.vkpipeline_cache"));
  // Identity-tagged filenames (cache hygiene) stay suspect-classified.
  CHECK(cr::IsSuspectCacheFilename(
      dir / "5454087C.0001-01030000-5143-0660-06802063.vkspv"));
  CHECK(cr::IsSuspectCacheFilename(
      dir / "5454087C.0001-01030000-5143-0660-06802063.xsh"));
  CHECK(cr::IsSuspectCacheFilename(
      dir / "5454087C.0001-01030000-5143-0660-06802063.fbo.vk.xpso"));
  CHECK_EQ(cr::IsSuspectCacheFilename(cr::OldPathFor(spirv_file)), false);
  CHECK_EQ(cr::IsSuspectCacheFilename(dir / cr::kStartupPendingFilename), false);
  CHECK_EQ(cr::IsSuspectCacheFilename(dir / "notes.txt"), false);

  // Clean first launch: neither marker exists (fresh directory or a
  // pre-marker legacy cache). Nothing is quarantined or restored; a
  // pending marker is written for this run.
  {
    const auto observation = cr::ObserveStartupMarkers(dir);
    CHECK_EQ(observation.pending_present, false);
    CHECK_EQ(observation.ok_present, false);
    const auto decision = cr::DecideStartupRecovery(observation);
    CHECK_EQ(static_cast<int>(decision.kind), static_cast<int>(StartupDecisionKind::kFirstLaunch));
    CHECK_EQ(decision.previous_run_crashed, false);

    write_text(spirv_file, "legacy-spirv");
    write_text(cr::OldPathFor(spirv_file), "legacy-old");
    const auto plan = cr::PlanStartupRecovery(dir, observation, observe_suspects());
    CHECK_EQ(plan.previous_run_crashed, false);
    CHECK(plan.pending_marker_to_clear.empty());
    CHECK_EQ(plan.files.size(), 2u);
    for (const auto& entry : plan.files) {
      CHECK_EQ(static_cast<int>(entry.kind), static_cast<int>(CacheFileRecoveryKind::kKeep));
    }
    const auto execution = cr::ExecuteRecoveryPlan(plan);
    CHECK_EQ(execution.quarantined, 0u);
    CHECK_EQ(execution.restored, 0u);
    CHECK_EQ(execution.errors, 0u);
    CHECK_EQ(read_text(spirv_file), "legacy-spirv");

    CHECK(cr::WriteStartupPending(dir));
    CHECK(cr::FileExists(dir / cr::kStartupPendingFilename));
  }

  // Milestone tracker: reports completion exactly once, on the Nth
  // presented frame, and never without a pending marker.
  {
    cr::StartupMilestoneTracker tracker(3);
    CHECK_EQ(tracker.NotePresentedFrame(), false);  // Not begun.
    tracker.Begin(true);
    CHECK_EQ(tracker.NotePresentedFrame(), false);  // Frame 1.
    CHECK_EQ(tracker.NotePresentedFrame(), false);  // Frame 2.
    CHECK_EQ(tracker.NotePresentedFrame(), true);   // Frame 3: milestone.
    CHECK(tracker.complete());
    CHECK_EQ(tracker.NotePresentedFrame(), false);  // Exactly once.
    CHECK_EQ(tracker.NotePresentedFrame(), false);
    CHECK_EQ(tracker.presented_frames(), 3u);

    cr::StartupMilestoneTracker no_marker(1);
    no_marker.Begin(false);
    CHECK_EQ(no_marker.NotePresentedFrame(), false);
    CHECK_EQ(no_marker.complete(), false);
    CHECK_EQ(no_marker.presented_frames(), 0u);
  }

  // Normal launch after a clean run: the milestone replaced pending with
  // ok, so the next launch keeps every cache file.
  {
    CHECK(cr::MarkStartupComplete(dir));
    CHECK_EQ(cr::FileExists(dir / cr::kStartupPendingFilename), false);
    CHECK(cr::FileExists(dir / cr::kStartupOkFilename));

    const auto observation = cr::ObserveStartupMarkers(dir);
    const auto decision = cr::DecideStartupRecovery(observation);
    CHECK_EQ(static_cast<int>(decision.kind), static_cast<int>(StartupDecisionKind::kCleanLaunch));
    const auto plan = cr::PlanStartupRecovery(dir, observation, observe_suspects());
    CHECK_EQ(plan.previous_run_crashed, false);
    for (const auto& entry : plan.files) {
      CHECK_EQ(static_cast<int>(entry.kind), static_cast<int>(CacheFileRecoveryKind::kKeep));
    }
    CHECK_EQ(read_text(spirv_file), "legacy-spirv");
  }

  // Crash before the milestone: pending survives. The suspect `.vkspv`
  // is quarantined and the known-good `.old` restored over it (copied,
  // so the rollback survives a repeated crash); the `.xsh` with no
  // `.old` is quarantined cold.
  {
    write_text(spirv_file, "poison-spirv");
    write_text(xsh_file, "poison-xsh");
    CHECK(cr::WriteStartupPending(dir));

    const auto observation = cr::ObserveStartupMarkers(dir);
    CHECK(observation.pending_present);
    const auto decision = cr::DecideStartupRecovery(observation);
    CHECK_EQ(static_cast<int>(decision.kind),
             static_cast<int>(StartupDecisionKind::kPreviousRunDied));
    CHECK(decision.previous_run_crashed);

    const auto plan = cr::PlanStartupRecovery(dir, observation, observe_suspects());
    CHECK_EQ(plan.files.size(), 2u);
    CHECK_EQ(static_cast<int>(plan.files[0].kind),
             static_cast<int>(CacheFileRecoveryKind::kRestoreOld));
    CHECK(plan.files[0].old_file == cr::OldPathFor(spirv_file));
    CHECK(plan.files[0].quarantine_file.filename() == "5454087C.vkspv.quarantine");
    CHECK_EQ(static_cast<int>(plan.files[1].kind),
             static_cast<int>(CacheFileRecoveryKind::kQuarantineColdStart));

    const auto execution = cr::ExecuteRecoveryPlan(plan);
    CHECK_EQ(execution.quarantined, 2u);
    CHECK_EQ(execution.restored, 1u);
    CHECK_EQ(execution.errors, 0u);
    CHECK_EQ(read_text(spirv_file), "legacy-old");
    CHECK(cr::FileExists(cr::OldPathFor(spirv_file)));  // Copy, not move.
    CHECK_EQ(read_text(dir / "5454087C.vkspv.quarantine"), "poison-spirv");
    CHECK_EQ(read_text(dir / "5454087C.xsh.quarantine"), "poison-xsh");
    CHECK_EQ(cr::FileExists(xsh_file), false);  // Cold start for `.xsh`.
    CHECK_EQ(cr::FileExists(dir / cr::kStartupPendingFilename), false);  // Cleared.

    // Repeated crash with no `.old` left for the restored file: after a
    // second poisoned run the still-present `.old` restores again, and
    // once it is gone the file is quarantined cold instead.
    write_text(spirv_file, "poison-again");
    CHECK(cr::WriteStartupPending(dir));
    const auto second_plan =
        cr::PlanStartupRecovery(dir, cr::ObserveStartupMarkers(dir), observe_suspects());
    CHECK_EQ(static_cast<int>(second_plan.files[0].kind),
             static_cast<int>(CacheFileRecoveryKind::kRestoreOld));
    CHECK(second_plan.files[0].quarantine_file.filename() == "5454087C.vkspv.quarantine.1");
    const auto second_execution = cr::ExecuteRecoveryPlan(second_plan);
    CHECK_EQ(second_execution.restored, 1u);
    CHECK_EQ(read_text(spirv_file), "legacy-old");

    std::error_code ec;
    std::filesystem::remove(cr::OldPathFor(spirv_file), ec);
    write_text(spirv_file, "poison-final");
    CHECK(cr::WriteStartupPending(dir));
    const auto third_plan =
        cr::PlanStartupRecovery(dir, cr::ObserveStartupMarkers(dir), observe_suspects());
    CHECK_EQ(static_cast<int>(third_plan.files[0].kind),
             static_cast<int>(CacheFileRecoveryKind::kQuarantineColdStart));
    const auto third_execution = cr::ExecuteRecoveryPlan(third_plan);
    CHECK_EQ(third_execution.quarantined, 1u);
    CHECK_EQ(third_execution.restored, 0u);
    CHECK_EQ(cr::FileExists(spirv_file), false);
    CHECK_EQ(read_text(dir / "5454087C.vkspv.quarantine.2"), "poison-final");
  }

  // Pending wins over a stale ok marker: a run that died while marking
  // the milestone is still treated as crashed.
  {
    write_text(spirv_file, "suspect");
    CHECK(cr::WriteStartupPending(dir));
    const auto observation = cr::StartupObservation{true, true};
    const auto decision = cr::DecideStartupRecovery(observation);
    CHECK_EQ(static_cast<int>(decision.kind),
             static_cast<int>(StartupDecisionKind::kPreviousRunDied));
  }

  // Snapshot helper: copies the current file to `.old` via tmp+rename and
  // is a no-op for a missing file.
  {
    write_text(spirv_file, "snapshot-me");
    CHECK(cr::SnapshotOldFor(spirv_file));
    CHECK_EQ(read_text(cr::OldPathFor(spirv_file)), "snapshot-me");
    CHECK_EQ(cr::FileExists(cr::TmpPathFor(cr::OldPathFor(spirv_file))), false);
    CHECK_EQ(cr::SnapshotOldFor(dir / "missing.vkspv"), false);
  }

  std::filesystem::remove_all(dir);
}

void TestCacheRecoveryCompaction() {
  namespace cr = rex::graphics::vulkan::cache_recovery;

  struct Record {
    uint64_t key;
    uint32_t tag;
    size_t bytes;
  };
  auto key_fn = [](const Record& record) { return record.key; };
  auto size_fn = [](const Record& record) { return record.bytes; };
  const cr::CompactionLimits generous{1024 * 1024, 1024, 1024};

  // Last valid record per key wins, ordered by last occurrence; the
  // earlier duplicate is dropped.
  {
    const std::vector<Record> records = {{1, 10, 8}, {2, 20, 8}, {1, 11, 8}, {3, 30, 8}};
    const auto compacted = cr::CompactLastWins(records, key_fn, size_fn, generous);
    CHECK_EQ(compacted.dropped_duplicates, 1u);
    CHECK_EQ(compacted.dropped_oversized, 0u);
    CHECK_EQ(compacted.dropped_over_cap, 0u);
    CHECK_EQ(compacted.records.size(), 3u);
    CHECK_EQ(compacted.records[0].key, uint64_t{2});
    CHECK_EQ(compacted.records[1].key, uint64_t{1});
    CHECK_EQ(compacted.records[1].tag, 11u);  // Last record for key 1.
    CHECK_EQ(compacted.records[2].key, uint64_t{3});
  }

  // An oversized last record is invalid: it is dropped without shadowing
  // the earlier valid record for the same key.
  {
    const std::vector<Record> records = {{1, 10, 8}, {2, 20, 8}, {1, 11, 4096}};
    const auto compacted = cr::CompactLastWins(records, key_fn, size_fn, generous);
    CHECK_EQ(compacted.dropped_oversized, 1u);
    CHECK_EQ(compacted.dropped_duplicates, 0u);
    CHECK_EQ(compacted.records.size(), 2u);
    CHECK_EQ(compacted.records[0].tag, 10u);  // Earlier valid record kept.
    CHECK_EQ(compacted.records[1].tag, 20u);
  }

  // Hard record-count cap: the oldest survivors are dropped first.
  {
    const cr::CompactionLimits limits{1024 * 1024, 1024, 2};
    const std::vector<Record> records = {{1, 10, 8}, {2, 20, 8}, {3, 30, 8}};
    const auto compacted = cr::CompactLastWins(records, key_fn, size_fn, limits);
    CHECK_EQ(compacted.dropped_over_cap, 1u);
    CHECK_EQ(compacted.records.size(), 2u);
    CHECK_EQ(compacted.records[0].key, uint64_t{2});
    CHECK_EQ(compacted.records[1].key, uint64_t{3});
  }

  // Hard file-byte cap: drop oldest until the survivors fit.
  {
    const cr::CompactionLimits limits{20, 1024, 1024};
    const std::vector<Record> records = {{1, 10, 8}, {2, 20, 8}, {3, 30, 8}};
    const auto compacted = cr::CompactLastWins(records, key_fn, size_fn, limits);
    CHECK_EQ(compacted.dropped_over_cap, 1u);
    CHECK_EQ(compacted.records.size(), 2u);
    CHECK_EQ(compacted.records[0].key, uint64_t{2});
  }

  // No duplicates and within caps: identity compaction.
  {
    const std::vector<Record> records = {{1, 10, 8}, {2, 20, 8}};
    const auto compacted = cr::CompactLastWins(records, key_fn, size_fn, generous);
    CHECK_EQ(compacted.dropped_duplicates, 0u);
    CHECK_EQ(compacted.dropped_oversized, 0u);
    CHECK_EQ(compacted.dropped_over_cap, 0u);
    CHECK_EQ(compacted.records.size(), 2u);
    CHECK_EQ(compacted.records[0].tag, 10u);
    CHECK_EQ(compacted.records[1].tag, 20u);
  }

  // Empty input stays empty.
  {
    const auto compacted =
        cr::CompactLastWins(std::vector<Record>{}, key_fn, size_fn, generous);
    CHECK(compacted.records.empty());
    CHECK_EQ(compacted.dropped_duplicates, 0u);
  }

  // Pair keys (the `.vkspv` ucode+modification shape): dedup must work
  // without std::hash<std::pair>.
  {
    const std::vector<Record> records = {{1, 10, 8}, {2, 20, 8}, {1, 11, 8}};
    const auto compacted = cr::CompactLastWins(
        records,
        [](const Record& record) {
          return std::make_pair(record.key, uint64_t{record.tag % 2u});
        },
        size_fn, generous);
    CHECK_EQ(compacted.dropped_duplicates, 0u);  // (1,0) vs (1,1) differ.
    CHECK_EQ(compacted.records.size(), 3u);

    const auto deduped = cr::CompactLastWins(
        records,
        [](const Record& record) { return std::make_pair(record.key, uint64_t{7}); },
        size_fn, generous);
    CHECK_EQ(deduped.dropped_duplicates, 1u);
    CHECK_EQ(deduped.records.size(), 2u);
    CHECK_EQ(deduped.records[1].tag, 11u);
  }
}

// ---------------------------------------------------------------------------
// gpu_atalho_partial_stamp_only decision (atalho_partial_stamp.h)
// ---------------------------------------------------------------------------

void TestAtalhoPartialStampDecision() {
  using namespace rex::graphics::vulkan;

  auto decide = [](bool cvar, int kind, bool watch, bool parts, bool filled) {
    AtalhoPartialStampInput input;
    input.cvar_enabled = cvar;
    input.plan_kind = kind;
    input.any_watch_only = watch;
    input.has_parts = parts;
    input.image_filled = filled;
    return ShouldStampOnlyPartialAtalho(input);
  };

  // Inventory icon pattern: kind2 (partial coverage), one pooled 128x128
  // part, no watch-only resolves, host image filled by an earlier load.
  CHECK(decide(true, 2, false, true, true));
  // CVAR off preserves the historic load+stamp path.
  CHECK(!decide(false, 2, false, true, true));
  // Kind1 (full coverage) and kind0 (no plan) never route through stamp-only.
  CHECK(!decide(true, 1, false, true, true));
  CHECK(!decide(true, 0, false, true, true));
  // Watch-only parts carry pixels only in guest memory: the load must run.
  CHECK(!decide(true, 2, true, true, true));
  // No pooled parts to stamp.
  CHECK(!decide(true, 2, false, false, true));
  // Never-filled host image has no resident base content to keep.
  CHECK(!decide(true, 2, false, true, false));
}

// ---------------------------------------------------------------------------
// Depth resolve shortcut scale (atalho_depth_scale.h)
// ---------------------------------------------------------------------------

void TestAtalhoDepthScale() {
  using namespace rex::graphics::vulkan;

  // D24S8 (0) -> k_24_8 (22): both sides hold [0, 1] directly.
  CHECK_EQ(GetAtalhoDepthScale(0, 22, true), 1.0f);
  // D24FS8 (1) -> k_24_8_FLOAT (23): the host image holds guest [0, 2) as
  // [0, 1), so the value the game reads back must be doubled.
  CHECK_EQ(GetAtalhoDepthScale(1, 23, true), 2.0f);
  // Mixed formats reinterpret the 24 stored bits, which no scale reproduces:
  // 0 sends them to the normal resolve.
  CHECK_EQ(GetAtalhoDepthScale(1, 22, true), 0.0f);
  CHECK_EQ(GetAtalhoDepthScale(0, 23, true), 0.0f);
  // Not depth textures.
  CHECK_EQ(GetAtalhoDepthScale(0, 6, true), 0.0f);
  CHECK_EQ(GetAtalhoDepthScale(1, 36, true), 0.0f);
  // CVAR off keeps the historic unscaled copy for every accepted pair.
  CHECK_EQ(GetAtalhoDepthScale(1, 23, false), 1.0f);
  CHECK_EQ(GetAtalhoDepthScale(1, 22, false), 1.0f);
  CHECK_EQ(GetAtalhoDepthScale(0, 23, false), 1.0f);
  CHECK_EQ(GetAtalhoDepthScale(0, 6, false), 0.0f);
}

// ---------------------------------------------------------------------------
// Resolve shortcut red/blue order (atalho_swap.h)
// ---------------------------------------------------------------------------

void TestAtalhoSwapRedBlue() {
  using namespace rex::graphics::vulkan;
  // Frontbuffer: k_8_8_8_8, swap=1, endian none. Keeps the tuned inversion.
  CHECK(!GetAtalhoSwapRedBlue(true, true, 0, true));
  CHECK(GetAtalhoSwapRedBlue(false, true, 0, true));
  // Ordinary k_8_8_8_8 render-to-texture (8-in-32): copy_dest_swap as is.
  CHECK(!GetAtalhoSwapRedBlue(false, true, 2, true));
  CHECK(GetAtalhoSwapRedBlue(true, true, 2, true));
  // Other formats and the CVAR being off never invert.
  CHECK(GetAtalhoSwapRedBlue(true, false, 0, true));
  CHECK(!GetAtalhoSwapRedBlue(false, false, 0, true));
  CHECK(GetAtalhoSwapRedBlue(true, true, 0, false));
}

// ---------------------------------------------------------------------------
// present_scale sizing helper (rex/ui/present_scale.h)
// ---------------------------------------------------------------------------

void TestPresentScaleExtent() {
  using namespace rex::ui;

  // Default 100% is identity and never changes dimensions.
  auto full = ComputePresentScaleExtent(3200, 1440, 100);
  CHECK_EQ(full.width, 3200u);
  CHECK_EQ(full.height, 1440u);
  auto full_odd = ComputePresentScaleExtent(2001, 1125, 100);
  CHECK_EQ(full_odd.width, 2001u);
  CHECK_EQ(full_odd.height, 1125u);
  auto full_zero = ComputePresentScaleExtent(0, 0, 100);
  CHECK_EQ(full_zero.width, 0u);
  CHECK_EQ(full_zero.height, 0u);

  // Launcher steps: 75% and 50% of the 3200x1440 test panel.
  auto p75 = ComputePresentScaleExtent(3200, 1440, 75);
  CHECK_EQ(p75.width, 2400u);
  CHECK_EQ(p75.height, 1080u);
  auto p50 = ComputePresentScaleExtent(3200, 1440, 50);
  CHECK_EQ(p50.width, 1600u);
  CHECK_EQ(p50.height, 720u);

  // Odin3 landscape window 1920x1080.
  auto o75 = ComputePresentScaleExtent(1920, 1080, 75);
  CHECK_EQ(o75.width, 1440u);
  CHECK_EQ(o75.height, 810u);
  auto o50 = ComputePresentScaleExtent(1920, 1080, 50);
  CHECK_EQ(o50.width, 960u);
  CHECK_EQ(o50.height, 540u);

  // Sanitizer mirrors ConfigStore.sanitizePresentScalePct.
  CHECK_EQ(SanitizePresentScalePercent(100), 100u);
  CHECK_EQ(SanitizePresentScalePercent(75), 75u);
  CHECK_EQ(SanitizePresentScalePercent(50), 50u);
  CHECK_EQ(SanitizePresentScalePercent(88), 100u);
  CHECK_EQ(SanitizePresentScalePercent(87), 75u);
  CHECK_EQ(SanitizePresentScalePercent(80), 75u);
  CHECK_EQ(SanitizePresentScalePercent(63), 75u);
  CHECK_EQ(SanitizePresentScalePercent(62), 50u);
  CHECK_EQ(SanitizePresentScalePercent(37), 50u);
  CHECK_EQ(SanitizePresentScalePercent(36), 100u);
  CHECK_EQ(SanitizePresentScalePercent(0), 100u);
  CHECK_EQ(SanitizePresentScalePercent(-25), 100u);
  CHECK_EQ(SanitizePresentScalePercent(200), 100u);

  // Hand-edited percentages sanitize before scaling; invalid steps keep native size.
  auto snap = ComputePresentScaleExtent(3200, 1440, 87);
  CHECK_EQ(snap.width, 2400u);
  CHECK_EQ(snap.height, 1080u);
  auto fallback = ComputePresentScaleExtent(2001, 1125, 36);
  CHECK_EQ(fallback.width, 2001u);
  CHECK_EQ(fallback.height, 1125u);

  // Hand-edited odd dimensions round to nearest and stay >= 1 px.
  auto odd = ComputePresentScaleExtent(2001, 1125, 75);
  CHECK_EQ(odd.width, 1501u);
  CHECK_EQ(odd.height, 844u);
  auto odd50 = ComputePresentScaleExtent(2001, 1125, 50);
  CHECK_EQ(odd50.width, 1001u);
  CHECK_EQ(odd50.height, 563u);
  auto tiny = ComputePresentScaleExtent(1, 1, 50);
  CHECK_EQ(tiny.width, 1u);
  CHECK_EQ(tiny.height, 1u);
  // Zero dimensions stay zero rather than scaling to 1 unexpectedly.
  auto zero = ComputePresentScaleExtent(0, 1080, 75);
  CHECK_EQ(zero.width, 0u);
  CHECK_EQ(zero.height, 1080u);
}

// ---------------------------------------------------------------------------
// gpu_desenho_breakdown bucket classification (desenho_breakdown.h)
// ---------------------------------------------------------------------------

void TestDesenhoBreakdownClassification() {
  using namespace rex::graphics::vulkan;

  // Attachment bits mirror RenderPassKey::depth_and_color_used:
  // bit 0 = depth, bits 1..4 = color 0..3.
  constexpr uint32_t kDepth = 0b00001u;
  constexpr uint32_t kColor0 = 0b00010u;
  constexpr uint32_t kColor1 = 0b00100u;

  auto classify = [](uint32_t used, uint32_t width, uint32_t height,
                     bool memexport = false, bool cpu_vs = false) {
    DesenhoClassificationInput input;
    input.depth_and_color_used = used;
    input.width = width;
    input.height = height;
    input.memexport_writes_possible = memexport;
    input.cpu_unclipped_vs = cpu_vs;
    return ClassifyDesenhoBucket(input);
  };

  // Bucket indices double as array indexes in the command processor.
  CHECK_EQ(size_t(DesenhoBucket::kDepthOnly), 0u);
  CHECK_EQ(size_t(DesenhoBucket::kSceneColor), 1u);
  CHECK_EQ(size_t(DesenhoBucket::kPost2d), 2u);
  CHECK_EQ(size_t(DesenhoBucket::kOther), 3u);
  CHECK_EQ(size_t(DesenhoBucket::kCount), 4u);
  CHECK_EQ(kDesenhoSceneMinPixels, 640u * 360u);

  // Shadow / depth-only: depth attachment, no color, at any extent
  // (864x864 and 1344x1344 depth tiles, 1280x720 depth prepass).
  CHECK_EQ(classify(kDepth, 864, 864), DesenhoBucket::kDepthOnly);
  CHECK_EQ(classify(kDepth, 1344, 1344), DesenhoBucket::kDepthOnly);
  CHECK_EQ(classify(kDepth, 1280, 720), DesenhoBucket::kDepthOnly);
  CHECK_EQ(classify(kDepth, 64, 64), DesenhoBucket::kDepthOnly);

  // Main scene color: color + depth above the 640x360 floor.
  CHECK_EQ(classify(kDepth | kColor0, 1280, 720), DesenhoBucket::kSceneColor);
  CHECK_EQ(classify(kDepth | kColor0, 1920, 1080), DesenhoBucket::kSceneColor);
  CHECK_EQ(classify(kDepth | kColor0 | kColor1, 1280, 720), DesenhoBucket::kSceneColor);
  // Boundary: exactly 640x360 is still a small post target; one pixel
  // column more crosses into scene territory.
  CHECK_EQ(classify(kDepth | kColor0, 641, 360), DesenhoBucket::kSceneColor);
  CHECK_EQ(classify(kDepth | kColor0, 640, 360), DesenhoBucket::kPost2d);

  // Post-process / half-res / bloom: color-only at any size, and
  // small color + depth targets (640x360, 328x184 chains).
  CHECK_EQ(classify(kColor0, 1280, 720), DesenhoBucket::kPost2d);
  CHECK_EQ(classify(kColor0, 640, 360), DesenhoBucket::kPost2d);
  CHECK_EQ(classify(kColor0, 328, 184), DesenhoBucket::kPost2d);
  CHECK_EQ(classify(kColor1, 1280, 720), DesenhoBucket::kPost2d);
  CHECK_EQ(classify(kDepth | kColor0, 328, 184), DesenhoBucket::kPost2d);

  // Other: no attachments, memexport-capable (even on a scene-shaped
  // pass), and CPU-unclipped draws (even depth-only ones). Memexport
  // and CPU-unclipped win over every attachment combination.
  CHECK_EQ(classify(0, 1280, 720), DesenhoBucket::kOther);
  CHECK_EQ(classify(kDepth | kColor0, 1280, 720, true), DesenhoBucket::kOther);
  CHECK_EQ(classify(kDepth, 864, 864, true), DesenhoBucket::kOther);
  CHECK_EQ(classify(kDepth | kColor0, 1280, 720, false, true), DesenhoBucket::kOther);
  CHECK_EQ(classify(kDepth, 864, 864, false, true), DesenhoBucket::kOther);
  CHECK_EQ(classify(kColor0, 640, 360, true, true), DesenhoBucket::kOther);

  // Other: unknown target extent (no framebuffer), whatever attaches.
  CHECK_EQ(classify(kDepth | kColor0, 0, 720), DesenhoBucket::kOther);
  CHECK_EQ(classify(kDepth | kColor0, 1280, 0), DesenhoBucket::kOther);
  CHECK_EQ(classify(kDepth, 0, 0), DesenhoBucket::kOther);

  // Pixel math is 64-bit: 65536x65537 pixels wraps below the scene
  // floor in 32 bits but is a scene-sized target in 64 bits.
  CHECK_EQ(classify(kDepth | kColor0, 65536, 65537), DesenhoBucket::kSceneColor);

  // Window counters: per-bucket draws, segments, CPU-unclipped draws,
  // totals, defensive out-of-range bucket, and reset.
  DesenhoBreakdownCounters counters;
  CHECK_EQ(counters.total_draws(), 0u);
  CHECK_EQ(counters.passes, 0u);
  CHECK_EQ(counters.cpu_vs_draws, 0u);
  counters.Record(DesenhoBucket::kDepthOnly, false, true);    // segment 1
  counters.Record(DesenhoBucket::kDepthOnly, false, false);   // same segment
  counters.Record(DesenhoBucket::kSceneColor, false, true);   // segment 2
  counters.Record(DesenhoBucket::kSceneColor, false, false);
  counters.Record(DesenhoBucket::kPost2d, false, true);       // segment 3
  counters.Record(DesenhoBucket::kOther, true, true);         // segment 4, CPU VS
  counters.Record(DesenhoBucket::kOther, true, false);        // CPU VS, same segment
  CHECK_EQ(counters.draws[size_t(DesenhoBucket::kDepthOnly)], 2u);
  CHECK_EQ(counters.draws[size_t(DesenhoBucket::kSceneColor)], 2u);
  CHECK_EQ(counters.draws[size_t(DesenhoBucket::kPost2d)], 1u);
  CHECK_EQ(counters.draws[size_t(DesenhoBucket::kOther)], 2u);
  CHECK_EQ(counters.total_draws(), 7u);
  CHECK_EQ(counters.passes, 4u);
  CHECK_EQ(counters.cpu_vs_draws, 2u);
  // An out-of-range bucket folds into kOther instead of indexing blindly.
  counters.Record(static_cast<DesenhoBucket>(99), false, false);
  CHECK_EQ(counters.draws[size_t(DesenhoBucket::kOther)], 3u);
  CHECK_EQ(counters.total_draws(), 8u);
  counters.Reset();
  CHECK_EQ(counters.total_draws(), 0u);
  CHECK_EQ(counters.passes, 0u);
  CHECK_EQ(counters.cpu_vs_draws, 0u);
  for (const uint64_t bucket_draws : counters.draws) {
    CHECK_EQ(bucket_draws, 0u);
  }
}

// ---------------------------------------------------------------------------
// UE3 GSystemSettings overrides (ue3_system_settings_logic.h)
// ---------------------------------------------------------------------------

void TestUe3SystemSettingsOverrides() {
  namespace ue3 = borderlands::ue3_system_settings;

  // Verified layout: FSystemSettings at 0x83A1F130 inside the global whose
  // base (r3 for sub_824ED050) is 0x83A1F12C.
  CHECK_EQ(ue3::kGlobalBase, 0x83A1F12Cu);
  CHECK_EQ(ue3::kApplyNewSettingsAddress, 0x824ED050u);
  CHECK_EQ(ue3::kDetailModeAddress, 0x83A1F130u);
  CHECK_EQ(ue3::kMaxDrawDistanceScaleAddress, 0x83A1F134u);
  CHECK_EQ(ue3::kMotionBlurAddress, 0x83A1F164u);
  CHECK_EQ(ue3::kDepthOfFieldAddress, 0x83A1F16Cu);
  CHECK_EQ(ue3::kAmbientOcclusionAddress, 0x83A1F170u);
  CHECK_EQ(ue3::kBloomAddress, 0x83A1F174u);
  CHECK_EQ(ue3::kAllowLightShaftsAddress, 0x83A1F178u);
  CHECK_EQ(ue3::kDistortionAddress, 0x83A1F17Cu);
  CHECK_EQ(ue3::kFogVolumesAddress, 0x83A1F190u);
  CHECK_EQ(ue3::kParticleLodBiasAddress, 0x83A1F1A0u);
  CHECK_EQ(ue3::kFoliageDrawRadiusMultiplierAddress, 0x83A1F4A8u);
  CHECK_EQ(ue3::kDynamicShadowsAddress, 0x83A1F4E0u);
  CHECK_EQ(ue3::kStaticDecalsAddress, 0x83A1F144u);
  CHECK_EQ(ue3::kDynamicDecalsAddress, 0x83A1F148u);
  CHECK_EQ(ue3::kUnbatchedDecalsAddress, 0x83A1F14Cu);
  CHECK_EQ(ue3::kDecalCullDistanceScaleAddress, 0x83A1F150u);
  CHECK_EQ(ue3::kDynamicLightsAddress, 0x83A1F154u);
  CHECK_EQ(ue3::kShSecondaryLightingAddress, 0x83A1F15Cu);
  CHECK_EQ(ue3::kFilteredDistortionAddress, 0x83A1F180u);
  CHECK_EQ(ue3::kLensFlaresAddress, 0x83A1F18Cu);
  CHECK_EQ(ue3::kSkeletalMeshLodBiasAddress, 0x83A1F19Cu);
  CHECK_EQ(ue3::kAllowRadialBlurAddress, 0x83A1F1ACu);
  CHECK_EQ(ue3::kAllowSubsurfaceScatteringAddress, 0x83A1F1B0u);
  CHECK_EQ(ue3::kHighPrecisionGBuffersAddress, 0x83A1F1BCu);
  CHECK_EQ(ue3::kViewDistanceAddress, 0x83A1F1D0u);
  CHECK_EQ(ue3::kNumberOfDecalsAddress, 0x83A1F1E8u);
  CHECK_EQ(ue3::kMaxAnisotropyAddress, 0x83A1F4A0u);
  CHECK_EQ(ue3::kTextureQualityAddress, 0x83A1F4ACu);
  CHECK_EQ(ue3::kMaxShadowResolutionAddress, 0x83A1F4F4u);
  CHECK_EQ(ue3::kHardwareShadowFilteringAddress, 0x83A1F508u);
  CHECK_EQ(ue3::kForegroundShadowsOnWorldAddress, 0x83A1F50Cu);
  CHECK_EQ(ue3::kWholeSceneDominantShadowsAddress, 0x83A1F514u);
  CHECK_EQ(ue3::kShadowDistanceMultiplierAddress, 0x83A1F55Cu);
  CHECK_EQ(ue3::kShadowCascadesAddress, 0x83A1F560u);
  CHECK_EQ(ue3::kLightEnvironmentShadowsAddress, 0x83A1F4E4u);
  CHECK_EQ(ue3::kMotionBlurOffset, 52u);
  CHECK_EQ(ue3::kDepthOfFieldOffset, 60u);
  CHECK_EQ(ue3::kAmbientOcclusionOffset, 64u);
  CHECK_EQ(ue3::kBloomOffset, 68u);
  CHECK_EQ(ue3::kAllowLightShaftsOffset, 72u);
  CHECK_EQ(ue3::kDistortionOffset, 76u);
  CHECK_EQ(ue3::kFogVolumesOffset, 96u);
  CHECK_EQ(ue3::kParticleLodBiasOffset, 112u);

  const auto find_value = [](const ue3::OverridePlan& plan, uint32_t address,
                             uint32_t expected) {
    const auto write = ue3::FindWrite(plan, address);
    CHECK(write.has_value());
    if (write) {
      CHECK_EQ(write->address, address);
      CHECK_EQ(write->value, expected);
    }
  };

  // All-default sentinels -> no writes, game defaults untouched.
  {
    const ue3::SettingsValues defaults;
    CHECK_EQ(defaults.draw_distance_percent, 0);
    CHECK_EQ(defaults.detail_mode, -1);
    CHECK_EQ(defaults.dynamic_shadows, -1);
    CHECK_EQ(defaults.post_processing, -1);
    CHECK_EQ(defaults.particle_lod_bias, -1);
    CHECK_EQ(defaults.motion_blur, -1);
    CHECK_EQ(defaults.depth_of_field, -1);
    CHECK_EQ(defaults.ambient_occlusion, -1);
    CHECK_EQ(defaults.bloom, -1);
    CHECK_EQ(defaults.allow_light_shafts, -1);
    CHECK_EQ(defaults.distortion, -1);
    CHECK_EQ(defaults.fog_volumes, -1);
    CHECK_EQ(defaults.filtered_distortion, -1);
    CHECK_EQ(defaults.lens_flares, -1);
    CHECK_EQ(defaults.allow_radial_blur, -1);
    CHECK_EQ(defaults.allow_subsurface_scattering, -1);
    CHECK_EQ(defaults.dynamic_lights, -1);
    CHECK_EQ(defaults.light_environment_shadows, -1);
    CHECK_EQ(defaults.sh_secondary_lighting, -1);
    CHECK_EQ(defaults.static_decals, -1);
    CHECK_EQ(defaults.dynamic_decals, -1);
    CHECK_EQ(defaults.unbatched_decals, -1);
    CHECK_EQ(defaults.foreground_shadows_on_world, -1);
    CHECK_EQ(defaults.hardware_shadow_filtering, -1);
    CHECK_EQ(defaults.whole_scene_dominant_shadows, -1);
    CHECK_EQ(defaults.high_precision_gbuffers, -1);
    CHECK_EQ(defaults.texture_quality, -1);
    CHECK_EQ(defaults.view_distance, -1);
    CHECK_EQ(defaults.max_anisotropy, -1);
    CHECK_EQ(defaults.shadow_cascades, -1);
    CHECK_EQ(defaults.max_shadow_resolution, -1);
    CHECK_EQ(defaults.shadow_distance_multiplier_percent, 0);
    CHECK_EQ(defaults.number_of_decals, -1);
    CHECK_EQ(defaults.decal_cull_distance_scale_percent, 0);
    CHECK_EQ(defaults.skeletal_mesh_lod_bias, -99);
    const auto plan = ue3::PlanOverrides(defaults);
    CHECK(plan.empty());
    CHECK_EQ(plan.size, 0u);
    CHECK_EQ(ue3::PlanOverrides(0, -1, -1).size, 0u);
    CHECK_EQ(ue3::PlanOverrides(0, -1, -1, -1, -1).size, 0u);
  }

  // Draw distance 60% -> 0.60f bits at MaxDrawDistanceScale, and at
  // FoliageDrawRadiusMultiplier when foliage scaling is on (the default);
  // the foliage write disappears when scaling is opted out.
  {
    const auto plan = ue3::PlanOverrides(60, -1, -1);
    CHECK_EQ(plan.size, 2u);
    find_value(plan, 0x83A1F134u, 0x3F19999Au);  // 0.60f IEEE-754
    find_value(plan, 0x83A1F4A8u, 0x3F19999Au);

    const auto no_foliage = ue3::PlanOverrides(
        ue3::SettingsValues{60, -1, -1, /*scale_foliage=*/false});
    CHECK_EQ(no_foliage.size, 1u);
    find_value(no_foliage, 0x83A1F134u, 0x3F19999Au);
    CHECK(!ue3::FindWrite(no_foliage, 0x83A1F4A8u).has_value());

    // Sentinel 0 alone never writes a draw-distance/foliage pair.
    CHECK(!ue3::FindWrite(ue3::PlanOverrides(0, -1, -1), 0x83A1F134u).has_value());
  }

  // Draw-distance clamping to 25..150 percent.
  CHECK_EQ(ue3::ClampDrawDistancePercent(10), 25);
  CHECK_EQ(ue3::ClampDrawDistancePercent(25), 25);
  CHECK_EQ(ue3::ClampDrawDistancePercent(100), 100);
  CHECK_EQ(ue3::ClampDrawDistancePercent(150), 150);
  CHECK_EQ(ue3::ClampDrawDistancePercent(300), 150);
  find_value(ue3::PlanOverrides(10, -1, -1), 0x83A1F134u, 0x3E800000u);   // 0.25f
  find_value(ue3::PlanOverrides(300, -1, -1), 0x83A1F134u, 0x3FC00000u);  // 1.50f
  find_value(ue3::PlanOverrides(100, -1, -1), 0x83A1F4A8u, 0x3F800000u);  // 1.00f

  // DetailMode: 0 writes 0 (Low is a real override, not the sentinel),
  // -1 writes nothing; in-range values pass through, out-of-range clamps.
  find_value(ue3::PlanOverrides(0, 0, -1), 0x83A1F130u, 0u);
  CHECK(!ue3::FindWrite(ue3::PlanOverrides(0, -1, -1), 0x83A1F130u).has_value());
  find_value(ue3::PlanOverrides(0, 1, -1), 0x83A1F130u, 1u);  // Medium
  find_value(ue3::PlanOverrides(0, 2, -1), 0x83A1F130u, 2u);  // High
  find_value(ue3::PlanOverrides(0, 3, -1), 0x83A1F130u, 3u);  // Ultra
  find_value(ue3::PlanOverrides(0, 99, -1), 0x83A1F130u, 3u);  // clamped

  // DynamicShadows UBOOL: 0=Off and 1=On both write, -1 writes nothing.
  find_value(ue3::PlanOverrides(0, -1, 0), 0x83A1F4E0u, 0u);
  find_value(ue3::PlanOverrides(0, -1, 1), 0x83A1F4E0u, 1u);
  CHECK(!ue3::FindWrite(ue3::PlanOverrides(0, -1, -1), 0x83A1F4E0u).has_value());
  find_value(ue3::PlanOverrides(0, -1, 7), 0x83A1F4E0u, 1u);  // normalized to UBOOL

  // Post-processing UBOOLs: 0=Off/Reduced and 1=On both write all 7
  // verified fields, -1 (the sentinel) writes nothing.
  {
    const uint32_t kPostProcessingAddresses[] = {0x83A1F164u, 0x83A1F16Cu, 0x83A1F170u,
                                                 0x83A1F174u, 0x83A1F178u, 0x83A1F17Cu,
                                                 0x83A1F190u};
    const auto off = ue3::PlanOverrides(0, -1, -1, 0, -1);
    CHECK_EQ(off.size, 7u);
    for (const uint32_t address : kPostProcessingAddresses) {
      find_value(off, address, 0u);
    }

    const auto on = ue3::PlanOverrides(0, -1, -1, 1, -1);
    CHECK_EQ(on.size, 7u);
    for (const uint32_t address : kPostProcessingAddresses) {
      find_value(on, address, 1u);
    }

    // Any other non-negative value normalizes to the On UBOOL.
    const auto normalized = ue3::PlanOverrides(0, -1, -1, 7, -1);
    CHECK_EQ(normalized.size, 7u);
    for (const uint32_t address : kPostProcessingAddresses) {
      find_value(normalized, address, 1u);
    }

    const auto sentinel = ue3::PlanOverrides(0, -1, -1, -1, -1);
    CHECK(sentinel.empty());
    for (const uint32_t address : kPostProcessingAddresses) {
      CHECK(!ue3::FindWrite(sentinel, address).has_value());
      CHECK(!ue3::FindWrite(ue3::PlanOverrides(0, -1, -1), address).has_value());
    }
  }

  // Per-effect post-processing CVARs: each writes only its own verified
  // field, normalizes nonzero to UBOOL 1, and leaves -1 at the fallback.
  struct PostEffectCase {
    int32_t ue3::SettingsValues::*field;
    uint32_t address;
    const char* name;
  };
  const PostEffectCase kPostEffects[] = {
      {&ue3::SettingsValues::motion_blur, ue3::kMotionBlurAddress, "MotionBlur"},
      {&ue3::SettingsValues::depth_of_field, ue3::kDepthOfFieldAddress, "DepthOfField"},
      {&ue3::SettingsValues::ambient_occlusion, ue3::kAmbientOcclusionAddress,
       "AmbientOcclusion"},
      {&ue3::SettingsValues::bloom, ue3::kBloomAddress, "Bloom"},
      {&ue3::SettingsValues::allow_light_shafts, ue3::kAllowLightShaftsAddress,
       "bAllowLightShafts"},
      {&ue3::SettingsValues::distortion, ue3::kDistortionAddress, "Distortion"},
      {&ue3::SettingsValues::fog_volumes, ue3::kFogVolumesAddress, "FogVolumes"},
  };
  for (const PostEffectCase& effect : kPostEffects) {
    ue3::SettingsValues values;
    values.*(effect.field) = 0;
    const auto off = ue3::PlanOverrides(values);
    CHECK_EQ(off.size, 1u);
    find_value(off, effect.address, 0u);

    values.*(effect.field) = 1;
    const auto on = ue3::PlanOverrides(values);
    CHECK_EQ(on.size, 1u);
    find_value(on, effect.address, 1u);

    values.*(effect.field) = 7;
    const auto normalized = ue3::PlanOverrides(values);
    CHECK_EQ(normalized.size, 1u);
    find_value(normalized, effect.address, 1u);

    values.*(effect.field) = -1;
    CHECK(ue3::PlanOverrides(values).empty());
  }

  // Per-effect values override the legacy aggregate fallback field by field;
  // fields still at -1 inherit the aggregate value.
  {
    ue3::SettingsValues values;
    values.post_processing = 0;
    values.bloom = 1;
    const auto plan = ue3::PlanOverrides(values);
    CHECK_EQ(plan.size, 7u);
    find_value(plan, ue3::kMotionBlurAddress, 0u);
    find_value(plan, ue3::kDepthOfFieldAddress, 0u);
    find_value(plan, ue3::kAmbientOcclusionAddress, 0u);
    find_value(plan, ue3::kBloomAddress, 1u);
    find_value(plan, ue3::kAllowLightShaftsAddress, 0u);
    find_value(plan, ue3::kDistortionAddress, 0u);
    find_value(plan, ue3::kFogVolumesAddress, 0u);

    values.post_processing = 1;
    values.distortion = 0;
    const auto mixed = ue3::PlanOverrides(values);
    CHECK_EQ(mixed.size, 7u);
    find_value(mixed, ue3::kBloomAddress, 1u);
    find_value(mixed, ue3::kDistortionAddress, 0u);
    find_value(mixed, ue3::kFogVolumesAddress, 1u);

    // With no aggregate fallback, only explicitly set per-effect fields write.
    ue3::SettingsValues sparse;
    sparse.motion_blur = 0;
    sparse.fog_volumes = 7;
    const auto sparse_plan = ue3::PlanOverrides(sparse);
    CHECK_EQ(sparse_plan.size, 2u);
    find_value(sparse_plan, ue3::kMotionBlurAddress, 0u);
    find_value(sparse_plan, ue3::kFogVolumesAddress, 1u);
    CHECK(!ue3::FindWrite(sparse_plan, ue3::kBloomAddress).has_value());
  }

  // Additional verified per-effect booleans (independent of the legacy
  // post_processing fallback).
  struct ExtraBoolCase {
    int32_t ue3::SettingsValues::*field;
    uint32_t address;
  };
  const ExtraBoolCase kExtraBools[] = {
      {&ue3::SettingsValues::filtered_distortion, ue3::kFilteredDistortionAddress},
      {&ue3::SettingsValues::lens_flares, ue3::kLensFlaresAddress},
      {&ue3::SettingsValues::allow_radial_blur, ue3::kAllowRadialBlurAddress},
      {&ue3::SettingsValues::allow_subsurface_scattering,
       ue3::kAllowSubsurfaceScatteringAddress},
      {&ue3::SettingsValues::dynamic_lights, ue3::kDynamicLightsAddress},
      {&ue3::SettingsValues::light_environment_shadows,
       ue3::kLightEnvironmentShadowsAddress},
      {&ue3::SettingsValues::sh_secondary_lighting, ue3::kShSecondaryLightingAddress},
      {&ue3::SettingsValues::static_decals, ue3::kStaticDecalsAddress},
      {&ue3::SettingsValues::dynamic_decals, ue3::kDynamicDecalsAddress},
      {&ue3::SettingsValues::unbatched_decals, ue3::kUnbatchedDecalsAddress},
      {&ue3::SettingsValues::foreground_shadows_on_world,
       ue3::kForegroundShadowsOnWorldAddress},
      {&ue3::SettingsValues::hardware_shadow_filtering,
       ue3::kHardwareShadowFilteringAddress},
      {&ue3::SettingsValues::whole_scene_dominant_shadows,
       ue3::kWholeSceneDominantShadowsAddress},
      {&ue3::SettingsValues::high_precision_gbuffers,
       ue3::kHighPrecisionGBuffersAddress},
  };
  for (const ExtraBoolCase& effect : kExtraBools) {
    ue3::SettingsValues values;
    values.*(effect.field) = 0;
    const auto off = ue3::PlanOverrides(values);
    CHECK_EQ(off.size, 1u);
    find_value(off, effect.address, 0u);

    values.*(effect.field) = 1;
    const auto on = ue3::PlanOverrides(values);
    CHECK_EQ(on.size, 1u);
    find_value(on, effect.address, 1u);

    values.*(effect.field) = 7;
    const auto normalized = ue3::PlanOverrides(values);
    CHECK_EQ(normalized.size, 1u);
    find_value(normalized, effect.address, 1u);

    values.*(effect.field) = -1;
    CHECK(ue3::PlanOverrides(values).empty());
  }

  // Verified quality stops: clamped integers and percentage-scaled floats.
  {
    ue3::SettingsValues values;
    values.texture_quality = 0;
    find_value(ue3::PlanOverrides(values), ue3::kTextureQualityAddress, 0u);
    values.texture_quality = 99;
    find_value(ue3::PlanOverrides(values), ue3::kTextureQualityAddress, 2u);

    values = {};
    values.view_distance = 0;
    find_value(ue3::PlanOverrides(values), ue3::kViewDistanceAddress, 0u);
    values.view_distance = 3;
    find_value(ue3::PlanOverrides(values), ue3::kViewDistanceAddress, 3u);
    values.view_distance = 99;
    find_value(ue3::PlanOverrides(values), ue3::kViewDistanceAddress, 3u);

    values = {};
    values.max_anisotropy = 1;
    find_value(ue3::PlanOverrides(values), ue3::kMaxAnisotropyAddress, 1u);
    values.max_anisotropy = 99;
    find_value(ue3::PlanOverrides(values), ue3::kMaxAnisotropyAddress, 16u);
    values.max_anisotropy = 0;  // non-sentinel, clamps to 1
    find_value(ue3::PlanOverrides(values), ue3::kMaxAnisotropyAddress, 1u);

    values = {};
    values.shadow_cascades = 1;
    find_value(ue3::PlanOverrides(values), ue3::kShadowCascadesAddress, 1u);
    values.shadow_cascades = 4;
    find_value(ue3::PlanOverrides(values), ue3::kShadowCascadesAddress, 4u);
    values.shadow_cascades = 99;
    find_value(ue3::PlanOverrides(values), ue3::kShadowCascadesAddress, 4u);

    values = {};
    values.max_shadow_resolution = 128;
    find_value(ue3::PlanOverrides(values), ue3::kMaxShadowResolutionAddress, 128u);
    values.max_shadow_resolution = 1024;
    find_value(ue3::PlanOverrides(values), ue3::kMaxShadowResolutionAddress, 1024u);
    values.max_shadow_resolution = 9999;
    find_value(ue3::PlanOverrides(values), ue3::kMaxShadowResolutionAddress, 4096u);

    values = {};
    values.number_of_decals = 0;
    find_value(ue3::PlanOverrides(values), ue3::kNumberOfDecalsAddress, 0u);
    values.number_of_decals = 2;
    find_value(ue3::PlanOverrides(values), ue3::kNumberOfDecalsAddress, 2u);
    values.number_of_decals = 99;
    find_value(ue3::PlanOverrides(values), ue3::kNumberOfDecalsAddress, 2u);

    values = {};
    values.shadow_distance_multiplier_percent = 150;
    find_value(ue3::PlanOverrides(values), ue3::kShadowDistanceMultiplierAddress,
               ue3::FloatBits(1.50f));
    values.shadow_distance_multiplier_percent = 5;
    find_value(ue3::PlanOverrides(values), ue3::kShadowDistanceMultiplierAddress,
               ue3::FloatBits(0.10f));
    values.shadow_distance_multiplier_percent = 900;
    find_value(ue3::PlanOverrides(values), ue3::kShadowDistanceMultiplierAddress,
               ue3::FloatBits(4.00f));
    values.shadow_distance_multiplier_percent = 0;  // sentinel
    CHECK(ue3::PlanOverrides(values).empty());

    values = {};
    values.decal_cull_distance_scale_percent = 60;
    find_value(ue3::PlanOverrides(values), ue3::kDecalCullDistanceScaleAddress,
               ue3::FloatBits(0.60f));
    values.decal_cull_distance_scale_percent = 900;
    find_value(ue3::PlanOverrides(values), ue3::kDecalCullDistanceScaleAddress,
               ue3::FloatBits(4.00f));
    values.decal_cull_distance_scale_percent = 0;  // sentinel
    CHECK(ue3::PlanOverrides(values).empty());

    values = {};
    values.skeletal_mesh_lod_bias = -2;
    find_value(ue3::PlanOverrides(values), ue3::kSkeletalMeshLodBiasAddress,
               0xFFFFFFFEu);
    values.skeletal_mesh_lod_bias = 2;
    find_value(ue3::PlanOverrides(values), ue3::kSkeletalMeshLodBiasAddress, 2u);
    values.skeletal_mesh_lod_bias = 99;
    find_value(ue3::PlanOverrides(values), ue3::kSkeletalMeshLodBiasAddress, 2u);
    values.skeletal_mesh_lod_bias = -99;  // sentinel
    CHECK(ue3::PlanOverrides(values).empty());
  }

  // ParticleLODBias: 0=High, 1=Medium, 2=Low all write; -1 writes nothing;
  // out-of-range values clamp to 0..2.
  find_value(ue3::PlanOverrides(0, -1, -1, -1, 0), 0x83A1F1A0u, 0u);  // High
  find_value(ue3::PlanOverrides(0, -1, -1, -1, 1), 0x83A1F1A0u, 1u);  // Medium
  find_value(ue3::PlanOverrides(0, -1, -1, -1, 2), 0x83A1F1A0u, 2u);  // Low
  CHECK(!ue3::FindWrite(ue3::PlanOverrides(0, -1, -1, -1, -1), 0x83A1F1A0u).has_value());
  CHECK(!ue3::FindWrite(ue3::PlanOverrides(0, -1, -1), 0x83A1F1A0u).has_value());
  find_value(ue3::PlanOverrides(0, -1, -1, -1, 99), 0x83A1F1A0u, 2u);  // clamped
  CHECK_EQ(ue3::PlanOverrides(0, -1, -1, -1, 0).size, 1u);
  CHECK_EQ(ue3::PlanOverrides(0, -1, -1, -1, 2).size, 1u);

  // Combined plan: every field overridden -> all four writes, no extras.
  {
    const auto plan = ue3::PlanOverrides(80, 2, 0);
    CHECK_EQ(plan.size, 4u);
    find_value(plan, 0x83A1F130u, 2u);
    find_value(plan, 0x83A1F134u, ue3::FloatBits(0.80f));
    find_value(plan, 0x83A1F4A8u, ue3::FloatBits(0.80f));
    find_value(plan, 0x83A1F4E0u, 0u);
    CHECK(!ue3::FindWrite(plan, 0x83A1F12Cu).has_value());  // global base is not a field
  }

  // Combined 12-write plan: draw distance (x2 with foliage) + detail +
  // shadows + 7 post-processing + particle LOD, in ascending-address order.
  {
    const auto plan = ue3::PlanOverrides(80, 2, 0, 0, 2);
    CHECK_EQ(plan.size, 12u);
    CHECK_EQ(plan.writes.size(), 40u);
    find_value(plan, 0x83A1F130u, 2u);
    find_value(plan, 0x83A1F134u, ue3::FloatBits(0.80f));
    find_value(plan, 0x83A1F164u, 0u);  // MotionBlur
    find_value(plan, 0x83A1F16Cu, 0u);  // DepthOfField
    find_value(plan, 0x83A1F170u, 0u);  // AmbientOcclusion
    find_value(plan, 0x83A1F174u, 0u);  // Bloom
    find_value(plan, 0x83A1F178u, 0u);  // bAllowLightShafts
    find_value(plan, 0x83A1F17Cu, 0u);  // Distortion
    find_value(plan, 0x83A1F190u, 0u);  // FogVolumes
    find_value(plan, 0x83A1F1A0u, 2u);  // ParticleLODBias (Low)
    find_value(plan, 0x83A1F4A8u, ue3::FloatBits(0.80f));
    find_value(plan, 0x83A1F4E0u, 0u);
    for (std::size_t i = 1; i < plan.size; ++i) {
      CHECK(plan[i - 1].address < plan[i].address);
    }

    // Same combined plan via SettingsValues, post-processing On, particle
    // Medium, and the foliage write opted out (11 writes).
    const ue3::SettingsValues values{80, 2, 0, /*scale_foliage=*/false,
                                     /*post_processing=*/1, /*particle_lod_bias=*/1};
    const auto no_foliage = ue3::PlanOverrides(values);
    CHECK_EQ(no_foliage.size, 11u);
    find_value(no_foliage, 0x83A1F164u, 1u);
    find_value(no_foliage, 0x83A1F190u, 1u);
    find_value(no_foliage, 0x83A1F1A0u, 1u);
    CHECK(!ue3::FindWrite(no_foliage, 0x83A1F4A8u).has_value());

    // Combined plan using per-effect values instead of the aggregate fallback
    // stays in ascending address order with 12 writes.
    ue3::SettingsValues per_effect;
    per_effect.draw_distance_percent = 80;
    per_effect.detail_mode = 2;
    per_effect.dynamic_shadows = 0;
    per_effect.particle_lod_bias = 2;
    per_effect.motion_blur = 1;
    per_effect.depth_of_field = 1;
    per_effect.ambient_occlusion = 1;
    per_effect.bloom = 0;
    per_effect.allow_light_shafts = 1;
    per_effect.distortion = 0;
    per_effect.fog_volumes = 1;
    const auto per_effect_plan = ue3::PlanOverrides(per_effect);
    CHECK_EQ(per_effect_plan.size, 12u);
    find_value(per_effect_plan, 0x83A1F164u, 1u);
    find_value(per_effect_plan, 0x83A1F174u, 0u);
    find_value(per_effect_plan, 0x83A1F17Cu, 0u);
    find_value(per_effect_plan, 0x83A1F190u, 1u);
    for (std::size_t i = 1; i < per_effect_plan.size; ++i) {
      CHECK(per_effect_plan[i - 1].address < per_effect_plan[i].address);
    }
  }

  // Full 35-write plan covering every exposed verified override, in ascending order.
  {
    ue3::SettingsValues values;
    values.draw_distance_percent = 80;
    values.detail_mode = 2;
    values.dynamic_shadows = 0;
    values.particle_lod_bias = 2;
    values.motion_blur = 1;
    values.depth_of_field = 1;
    values.ambient_occlusion = 1;
    values.bloom = 0;
    values.allow_light_shafts = 1;
    values.distortion = 0;
    values.fog_volumes = 1;
    values.filtered_distortion = 0;
    values.lens_flares = 1;
    values.allow_radial_blur = 0;
    values.allow_subsurface_scattering = 1;
    values.dynamic_lights = 1;
    values.light_environment_shadows = 0;
    values.sh_secondary_lighting = 1;
    values.static_decals = 1;
    values.dynamic_decals = 0;
    values.unbatched_decals = 1;
    values.foreground_shadows_on_world = 0;
    values.hardware_shadow_filtering = 1;
    values.whole_scene_dominant_shadows = 0;
    values.high_precision_gbuffers = 1;
    values.texture_quality = 2;
    values.view_distance = 3;
    values.max_anisotropy = 16;
    values.shadow_cascades = 4;
    values.max_shadow_resolution = 2048;
    values.shadow_distance_multiplier_percent = 150;
    values.number_of_decals = 2;
    values.decal_cull_distance_scale_percent = 80;
    values.skeletal_mesh_lod_bias = -1;
    const auto full = ue3::PlanOverrides(values);
    CHECK_EQ(full.size, 35u);
    for (std::size_t i = 1; i < full.size; ++i) {
      CHECK(full[i - 1].address < full[i].address);
    }
    find_value(full, ue3::kStaticDecalsAddress, 1u);
    find_value(full, ue3::kDecalCullDistanceScaleAddress,
               ue3::FloatBits(0.80f));
    find_value(full, ue3::kFilteredDistortionAddress, 0u);
    find_value(full, ue3::kSkeletalMeshLodBiasAddress, 0xFFFFFFFFu);
    find_value(full, ue3::kMaxAnisotropyAddress, 16u);
    find_value(full, ue3::kTextureQualityAddress, 2u);
    find_value(full, ue3::kShadowDistanceMultiplierAddress,
               ue3::FloatBits(1.50f));
    find_value(full, ue3::kShadowCascadesAddress, 4u);
  }
}

}  // namespace

int main() {
  TestPublishedShaderSnapshot();
  TestSpirvTranslationSnapshotPublication();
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
  TestRingProgressWait();
  TestShouldClearMovieActive();
  TestSyncSkipFrameTarget();
  TestRelaxedPrecisionPolicy();
  TestSpirvCacheFormat();
  TestPipelineCacheStorage();
  TestGuestStringEdgeCases();
  TestFieldAddressBoundaries();
  TestThreadAffinityEdgeCases();
  TestSyncSkipFrameTargetBoundaries();
  TestSpirvCacheHeaderGates();
  TestTransferLoadDontCareCoverage();
  TestTransferRenderAreaAndTightCoverage();
  TestTransferSkipEligibility();
  TestTransferGuestPassEligibility();
  TestStencilPassEpoch();
  TestDescriptorUploadCache();
  TestAtalhoDirectEligibility();
  TestAtalhoFixed16Eligibility();
  TestRenderTargetExtentAlign16();
  TestPerformanceHintFrameWorkHelpers();
  TestPipelineSkipPolicy();
  TestPresentationHoldPolicy();
  TestTextureEvictionBudget();
  TestCacheRecoverySafeStart();
  TestCacheRecoveryCompaction();
  TestDesenhoBreakdownClassification();
  TestAtalhoPartialStampDecision();
  TestAtalhoSwapRedBlue();
  TestAtalhoDepthScale();
  TestPresentScaleExtent();
  TestUe3SystemSettingsOverrides();

  std::printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
