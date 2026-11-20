// borderlands - project-side intro-movie skip.
//
// Hooks the guest movie playlist/state machine (sub_8244E4B8) and reports the
// pre-open startup/intro movie as finished (r3 = 0) without ever opening or
// decoding it. The Bink handle ([88]) stays NULL, so the movie-end teardown
// (Bink close, slot-semaphore release path) is never entered for the skipped
// movie; the legitimate timer-driven advance still runs.
//
// Fail-open: any ambiguity calls the original. Attract must never match.
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"

// Original entry (always-original body; our REX_HOOK_RAW overrides the weak
// alias at link time).
REX_EXTERN(__imp__sub_8244E4B8);

namespace {

using borderlands::hooks::ReadGuestCString;
using borderlands::hooks::ReadGuestU32;

// Exact startup-movie names, compared after stripping directory and .bik.
// Do not go back to a substring match such as "_int": localized cutscenes
// (for example Prologue_INT) would match and be skipped.
constexpr std::array<std::string_view, 9> kStartupMovieNames = {
    "megaintro", "megaintro_int", "nvidia", "nvidia_int", "startup",
    "startup_int", "2k_logo",     "gearbox_logo", "_int",
};

std::string_view MovieBasename(std::string_view name) {
  name = borderlands::hooks::TrimGuestPath(name);
  const size_t slash = name.find_last_of("\\/");
  if (slash != std::string_view::npos) {
    name = name.substr(slash + 1);
  }
  if (borderlands::hooks::EndsWithCI(name, ".bik")) {
    name.remove_suffix(4);
  }
  return name;
}

bool IsStartupMovieName(std::string_view name) {
  const std::string_view basename = MovieBasename(name);
  // Attract is a deliberate menu movie; skipping it stalls the title.
  if (borderlands::hooks::EqualsCI(basename, "attract")) {
    return false;
  }
  for (const std::string_view candidate : kStartupMovieNames) {
    if (borderlands::hooks::EqualsCI(basename, candidate)) {
      return true;
    }
  }
  return false;
}

// True when this playlist tick is the unopened startup/intro movie.
bool IsIntroSkipTarget(uint32_t movie_obj, std::string* out_name) {
  // [88] Bink handle: never intercept a live decode.
  if (ReadGuestU32(movie_obj + 88) != 0) {
    return false;
  }
  // [240]/[244]: fully idle, no pause transition in flight.
  if (ReadGuestU32(movie_obj + 240) != 0 || ReadGuestU32(movie_obj + 244) != 0) {
    return false;
  }
  // Playlist index [148] == 0: first entry (startup position).
  if (ReadGuestU32(movie_obj + 148) != 0) {
    return false;
  }
  // Entry name match: entry = u32[136] + [148]*28, [entry+12] = heap char*.
  const uint32_t entry_base = ReadGuestU32(movie_obj + 136);
  if (entry_base == 0 || entry_base == 0xFFFFFFFFu) {
    return false;
  }
  const uint32_t entry = entry_base;  // [148] == 0 here.
  const uint32_t name_ptr = ReadGuestU32(entry + 12);
  if (name_ptr == 0 || name_ptr == 0xFFFFFFFFu) {
    return false;
  }
  std::string name = ReadGuestCString(name_ptr, 64);
  if (out_name) {
    *out_name = name;
  }
  return IsStartupMovieName(name);
}

}  // namespace

REX_HOOK_RAW(sub_8244E4B8) {
  const uint32_t movie_obj = static_cast<uint32_t>(ctx.r3.u64);
  if (!REXCVAR_GET(bl_intro_skip) || movie_obj < borderlands::hooks::kMinGuestAddress) {
    __imp__sub_8244E4B8(ctx, base);
    return;
  }

  static std::atomic<uint32_t> s_eval{0};
  static std::atomic<uint32_t> s_eval_logged{0};
  const uint32_t eval = s_eval.fetch_add(1, std::memory_order_relaxed) + 1;

  std::string movie_name;
  const bool match = IsIntroSkipTarget(movie_obj, &movie_name);

  // One-shot identity log (first hits) so a log run confirms the gate.
  // TEMP (BL2 end-stall triage): also every 2000th eval uncapped — proves the
  // game is still polling at the freeze (cheap: ~1 line/min at 30/s).
  if (eval <= 4 || eval % 500 == 0) {
    const uint32_t logged = s_eval_logged.fetch_add(1, std::memory_order_relaxed) + 1;
    if (logged <= 8 || eval % 2000 == 0) {
      REXKRNL_INFO(
          "[borderlands][introskip] eval n={} call={} obj={:08X} match={} name='{}' "
          "h88={:08X} f240={:08X} f244={:08X} idx={}",
          logged, eval, movie_obj, match ? 1 : 0, movie_name, ReadGuestU32(movie_obj + 88),
          ReadGuestU32(movie_obj + 240), ReadGuestU32(movie_obj + 244),
          ReadGuestU32(movie_obj + 148));
    }
  }

  if (match) {
    // Throttled: first 2 + every 500th (pre-open ticks run 30/s while
    // skipped, so uncapped logging would evict the buffer).
    static std::atomic<uint32_t> s_skipped{0};
    const uint32_t skipped = s_skipped.fetch_add(1, std::memory_order_relaxed) + 1;
    if (skipped <= 2 || skipped % 500 == 0) {
      REXKRNL_INFO("[borderlands][introskip] SKIP n={} movie='{}' obj={:08X}", skipped, movie_name,
                   movie_obj);
    }
    // Finished/idle: AB88 stores [248]=0 and skips its progress block.
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_8244E4B8(ctx, base);
}
