#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace borderlands {

// A yield is experimental and only consulted when one of the per-poll CVARs is
// enabled. Keep the spin window bounded even if a runtime value is invalid.
constexpr int32_t kD3D9PollYieldMinInterval = 1;
constexpr int32_t kD3D9PollYieldMaxInterval = 4096;
constexpr int32_t kD3D9PollYieldDefaultInterval = 16;

// Upstream ReXGlue backoff: 50, 100, 200, 400, 800, then a 1000 us cap. Each
// entry is used once per completed busy-spin window.
inline constexpr std::array<int32_t, 6> kD3D9PollYieldBackoffMicros = {
    50, 100, 200, 400, 800, 1000,
};

// Yield burst size after a busy-spin window. The burst is followed by one
// backoff sleep, then a fresh burst on the next busy run.
inline constexpr uint32_t kD3D9PollYieldMaxYields = 16;

inline uint32_t NormalizeD3D9PollYieldInterval(int32_t configured) {
  return static_cast<uint32_t>(
      std::clamp(configured, kD3D9PollYieldMinInterval, kD3D9PollYieldMaxInterval));
}

enum class D3D9PollAction : uint8_t {
  kContinue,
  kYield,
  kSleep,
};

struct D3D9PollDecision {
  D3D9PollAction action = D3D9PollAction::kContinue;
  int32_t sleep_micros = 0;
};

// Per-thread state for one D3D9 poll site. A nonzero result keeps the busy run
// alive and consumes the spin window; a zero result completes the wait and
// resets every field. The counter is bounded by the clamped spin window, so it
// cannot wrap during a long guest busy loop.
class D3D9PollYieldState {
 public:
  D3D9PollDecision OnPoll(bool busy, int32_t configured_interval) {
    if (!busy) {
      Reset();
      return {};
    }

    const uint32_t interval =
        NormalizeD3D9PollYieldInterval(configured_interval);
    if (busy_polls_ < interval) {
      ++busy_polls_;
    }
    if (busy_polls_ < interval) {
      return {};
    }

    if (!in_yield_window_) {
      in_yield_window_ = true;
      yields_in_window_ = 0;
    }
    if (yields_in_window_ < kD3D9PollYieldMaxYields) {
      ++yields_in_window_;
      return {D3D9PollAction::kYield, 0};
    }

    const std::size_t index =
        backoff_index_ < kD3D9PollYieldBackoffMicros.size()
            ? backoff_index_
            : kD3D9PollYieldBackoffMicros.size() - 1;
    const int32_t sleep_micros = kD3D9PollYieldBackoffMicros[index];
    if (backoff_index_ + 1 < kD3D9PollYieldBackoffMicros.size()) {
      ++backoff_index_;
    }
    in_yield_window_ = false;
    yields_in_window_ = 0;
    busy_polls_ = 0;
    return {D3D9PollAction::kSleep, sleep_micros};
  }

  uint32_t yields_in_window() const { return yields_in_window_; }

 private:
  void Reset() {
    busy_polls_ = 0;
    yields_in_window_ = 0;
    in_yield_window_ = false;
    backoff_index_ = 0;
  }

  uint32_t busy_polls_ = 0;
  uint32_t yields_in_window_ = 0;
  bool in_yield_window_ = false;
  uint32_t backoff_index_ = 0;
};

}  // namespace borderlands