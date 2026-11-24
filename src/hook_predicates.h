// borderlands - rex-free gates for the movie-stop diagnostics in
// load_fail_probe.cpp.
//
// Extracted so the decisions can be tested offline (tests/tier_a_tests.cpp);
// the probe itself still owns the guest reads and the writes.
#pragma once

#include <cstdint>
#include <optional>

namespace borderlands::predicates {

// load_fail_probe.cpp sub_824D8E20: clear 0x83A096F0 for this one forced
// teardown drain on tid 6, then restore it. A zero or unreadable flag means the
// guest already finished (or the read failed), so leave it alone.
inline bool ShouldClearMovieActive(bool enabled, bool in_teardown, bool stop_apc_pending,
                                   uint32_t movie_active_flag) {
  return enabled && in_teardown && stop_apc_pending && movie_active_flag != 0 &&
         movie_active_flag != 0xFFFFFFFFu;
}

// load_fail_probe.cpp sub_8355D4B8: MegaIntro end-of-stream frame jump.
// [200] is the MegaIntro marker; [8] the frame count, [12] the current frame.
inline constexpr uint32_t kMegaIntroMarker = 1754380u;
inline constexpr uint32_t kMinFrameCountForJump = 100u;
inline constexpr uint32_t kMinFrameForJump = 2u;

// Returns the frame index to store into [12], or nullopt to leave the movie
// alone. Only jumps forward to frame_count - 2, and only while the current
// frame is still meaningfully before EOS.
inline std::optional<uint32_t> SyncSkipFrameTarget(uint32_t marker, uint32_t frame_count,
                                                   uint32_t current_frame) {
  if (marker != kMegaIntroMarker || frame_count < kMinFrameCountForJump ||
      current_frame == 0xFFFFFFFFu) {
    return std::nullopt;
  }
  if (current_frame < kMinFrameForJump) {
    return std::nullopt;
  }
  // Compare by subtraction: current_frame + 2 can wrap for a garbage counter.
  if (current_frame >= frame_count - 2u) {
    return std::nullopt;
  }
  return frame_count - 2u;
}

}  // namespace borderlands::predicates
