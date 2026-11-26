// borderlands - bounded yields for the two measured D3D9 busy-wait polls.
//
// Both hooks always run the original guest function first. The ring poll
// (sub_82E67CD8) and query poll (sub_82E68B08) return nonzero while their caller
// must continue waiting, so only those results consume the thread-local yield
// budget. No guest register or memory is changed by these hooks. After the
// spin window the hooks perform a 16-yield burst and an exponential 50..1000 us
// backoff sleep, then start a fresh bounded window.
#include <chrono>
#include <cstdint>
#include <thread>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/thread.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "d3d9_poll_yield.h"
#include "hook_utils.h"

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

}  // namespace

REX_HOOK_RAW(sub_82E67CD8) {
  if (!REXCVAR_GET(bl_d3d9_ring_poll_yield)) {
    return __imp__sub_82E67CD8(ctx, base);
  }

  __imp__sub_82E67CD8(ctx, base);
  static borderlands::hooks::CappedLog log("d3d9 ring poll");
  MaybeYieldAfterBusyPoll("d3d9 ring poll", g_ring_poll_yield, ctx.r3.u32 != 0,
                          log);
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