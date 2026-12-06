// borderlands - bounded yields and event-driven ring waits for the two measured
// D3D9 busy-wait polls.
//
// Both hooks always run the original guest function first. The ring poll
// (sub_82E67CD8) and query poll (sub_82E68B08) return nonzero while their caller
// must continue waiting, so only those results consume the thread-local yield
// budget. No guest register or memory is changed by these hooks. After the
// spin window the hooks perform a 16-yield burst and an exponential 50..1000 us
// backoff; the ring gate defers the backoff to a progress wait, the query gate
// keeps the sleep, then start a fresh bounded window.
//
// With bl_d3d9_ring_poll_yield, the ring poll's backoff sleep is replaced by a
// bounded wait for the GPU command processor to publish a new read-pointer value
// (rex_cp_rptr_seq in librexgpu-xenos.so). The sequence is sampled before the
// original guest poll, so progress during the poll - including after the guest's
// own read-pointer check - is not slept through. The query poll keeps its fixed
// backoff sleep. When the sequence cannot be resolved (non-Linux, an older/other
// plugin build, or the symbols are not exported) the ring hook falls back to the
// original bounded sleep.
#include <chrono>
#include <cstdint>
#include <thread>

#if defined(__linux__)
#include <atomic>
#include <dlfcn.h>
#include <mutex>
#endif

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/thread.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "d3d9_poll_yield.h"
#include "hook_utils.h"
#include "ring_progress_wait.h"
#if defined(__linux__)
#include "ring_progress_wait_linux.h"
#endif

REX_EXTERN(__imp__sub_82E67CD8);
REX_EXTERN(__imp__sub_82E68B08);

namespace {

thread_local borderlands::D3D9PollYieldState g_ring_poll_yield;
thread_local borderlands::D3D9PollYieldState g_query_poll_yield;

void MaybeYieldAfterBusyPoll(const char* site, borderlands::D3D9PollYieldState& state,
                             bool busy, borderlands::hooks::CappedLog& log) {
  const auto decision = state.OnPoll(
      busy, REXCVAR_GET(bl_d3d9_poll_yield_interval));
  switch (decision.action) {
    case borderlands::D3D9PollAction::kYield:
      rex::thread::MaybeYield();
      if (log()) {
        REXKRNL_INFO(
            "[borderlands] {}: busy-poll yield {}/{}", site,
            state.yields_in_window(), borderlands::kD3D9PollYieldMaxYields);
      }
      break;
    case borderlands::D3D9PollAction::kSleep:
      if (log()) {
        REXKRNL_INFO(
            "[borderlands] {}: backoff sleep {} us after the {}-yield burst",
            site, decision.sleep_micros, borderlands::kD3D9PollYieldMaxYields);
      }
      std::this_thread::sleep_for(
          std::chrono::microseconds(decision.sleep_micros));
      break;
    case borderlands::D3D9PollAction::kContinue:
      break;
  }
}

#if defined(__linux__)

constexpr const char* kRingProgressLibrary = "librexgpu-xenos.so";
constexpr const char* kRingProgressSequenceSymbol = "rex_cp_rptr_seq";
constexpr const char* kRingProgressWaitersSymbol = "rex_cp_rptr_waiters";

struct RingProgressLinks {
  std::atomic<uint32_t>* sequence = nullptr;
  std::atomic<uint32_t>* waiters = nullptr;
};

// Resolves the read-pointer publication and waiter count from the already-loaded
// GPU plugin. RTLD_NOLOAD never maps a new object; a second copy would have its
// own sequence and counters, so the lookup deliberately refuses to load the
// plugin if it is not already resident. The runtime keeps the plugin loaded for
// the process lifetime, so closing our NOLOAD reference does not unload it or
// invalidate the returned pointers.
RingProgressLinks LoadRingProgressLinks() {
  RingProgressLinks links;
  void* handle = dlopen(kRingProgressLibrary, RTLD_NOW | RTLD_NOLOAD | RTLD_LOCAL);
  if (!handle) {
    return links;
  }
  links.sequence = static_cast<std::atomic<uint32_t>*>(
      dlsym(handle, kRingProgressSequenceSymbol));
  links.waiters = static_cast<std::atomic<uint32_t>*>(
      dlsym(handle, kRingProgressWaitersSymbol));
  if (!links.sequence || !links.waiters) {
    dlclose(handle);
    return RingProgressLinks{};
  }
  dlclose(handle);
  return links;
}

borderlands::RingProgressSequence* CreateRingProgressSequence() {
  const RingProgressLinks links = LoadRingProgressLinks();
  if (!links.sequence || !links.waiters) {
    return nullptr;
  }
  // Leaked on purpose: the process and its plugin outlive static destruction,
  // which avoids exit-order issues. The adapter owns only raw atomic addresses.
  return new borderlands::LinuxRingProgressSequence(links.sequence, links.waiters);
}

borderlands::RingProgressSequence* GetRingProgressSequence() {
  static std::atomic<borderlands::RingProgressSequence*> sequence{nullptr};
  if (auto* cached = sequence.load(std::memory_order_acquire)) {
    return cached;
  }
  static std::mutex mutex;
  std::lock_guard<std::mutex> lock(mutex);
  if (auto* cached = sequence.load(std::memory_order_acquire)) {
    return cached;
  }
  auto* created = CreateRingProgressSequence();
  // A null result is retried on the next backoff decision; the plugin is loaded
  // before the game can render, so this normally resolves on the first call.
  sequence.store(created, std::memory_order_release);
  return created;
}

#else  // !defined(__linux__)

borderlands::RingProgressSequence* GetRingProgressSequence() {
  // No futex wait outside Linux: the ring hook keeps the old bounded sleep.
  return nullptr;
}

#endif  // defined(__linux__)

}  // namespace

REX_HOOK_RAW(sub_82E67CD8) {
  if (!REXCVAR_GET(bl_d3d9_ring_poll_yield)) {
    return __imp__sub_82E67CD8(ctx, base);
  }

  static borderlands::hooks::CappedLog log("d3d9 ring poll");
  if (borderlands::RingProgressSequence* sequence = GetRingProgressSequence()) {
    // The seam snapshots the sequence before invoking the original poll, so
    // progress during the poll is not missed, and replaces only the kSleep
    // action's fixed backoff with a wait bounded by that decision's backoff.
    const auto result = borderlands::WaitForRingProgress(
        g_ring_poll_yield, REXCVAR_GET(bl_d3d9_poll_yield_interval),
        [&] {
          __imp__sub_82E67CD8(ctx, base);
          return ctx.r3.u32 != 0;
        },
        *sequence);
    switch (result.decision.action) {
      case borderlands::D3D9PollAction::kYield:
        rex::thread::MaybeYield();
        if (log()) {
          REXKRNL_INFO(
              "[borderlands] d3d9 ring poll: busy-poll yield {}/{}",
              g_ring_poll_yield.yields_in_window(), borderlands::kD3D9PollYieldMaxYields);
        }
        break;
      case borderlands::D3D9PollAction::kSleep:
        if (log()) {
          if (result.progressed) {
            REXKRNL_INFO(
                "[borderlands] d3d9 ring poll: read-pointer progress published within "
                "{} us; no backoff sleep",
                result.decision.sleep_micros);
          } else {
            REXKRNL_INFO(
                "[borderlands] d3d9 ring poll: ring progress wait did not observe "
                "progress within {} us; resuming without a fixed backoff sleep",
                result.decision.sleep_micros);
          }
        }
        break;
      case borderlands::D3D9PollAction::kContinue:
        break;
    }
    return;
  }

  // The plugin does not expose the progress sequence (non-Linux, an older/other
  // plugin build, or the symbols are not exported). Keep the original bounded
  // backoff sleep rather than regressing to an unbounded wait.
  __imp__sub_82E67CD8(ctx, base);
  MaybeYieldAfterBusyPoll("d3d9 ring poll", g_ring_poll_yield, ctx.r3.u32 != 0, log);
}

REX_HOOK_RAW(sub_82E68B08) {
  if (!REXCVAR_GET(bl_d3d9_query_poll_yield)) {
    return __imp__sub_82E68B08(ctx, base);
  }

  __imp__sub_82E68B08(ctx, base);
  static borderlands::hooks::CappedLog log("d3d9 query poll");
  MaybeYieldAfterBusyPoll("d3d9 query poll", g_query_poll_yield, ctx.r3.u32 != 0,
                          log);
}