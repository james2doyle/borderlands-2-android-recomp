#pragma once

// Linux/futex implementation of RingProgressSequence. Kept separate from the
// dynamic plugin lookup so the actual wait can be exercised by tier A tests.

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "ring_progress_wait.h"

namespace borderlands {

class LinuxRingProgressSequence final : public RingProgressSequence {
 public:
  LinuxRingProgressSequence(std::atomic<uint32_t>* sequence, std::atomic<uint32_t>* waiters)
      : sequence_(sequence), waiters_(waiters) {}

  uint32_t load() const override { return sequence_->load(std::memory_order_seq_cst); }

  bool Wait(uint32_t expected, std::chrono::nanoseconds timeout) override {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
      if (load() != expected) return true;
      if (std::chrono::steady_clock::now() >= deadline) return false;

      // Register before re-checking: progress between the first load and the
      // futex call must not be lost, and the publisher must see the waiter
      // before deciding not to wake.
      RingProgressWaiterRegistration registration(*waiters_);
      if (load() != expected) return true;

      const auto remaining = deadline - std::chrono::steady_clock::now();
      if (remaining <= std::chrono::nanoseconds::zero()) return false;

      // FUTEX_WAIT_PRIVATE takes a relative timeout unless
      // FUTEX_WAIT_ABSOLUTE is explicitly set. Recompute the remaining steady-
      // clock bound after spurious wakes instead of passing an absolute epoch.
      timespec relative_deadline{};
      const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(remaining);
      relative_deadline.tv_sec = static_cast<time_t>(seconds.count());
      relative_deadline.tv_nsec = static_cast<long>(
          std::chrono::duration_cast<std::chrono::nanoseconds>(remaining - seconds).count());

      while (true) {
        const long result = syscall(SYS_futex, reinterpret_cast<void*>(sequence_),
                                    FUTEX_WAIT_PRIVATE, expected, &relative_deadline, nullptr, 0);
        if (result == 0) break;
        if (errno == EINTR || errno == EAGAIN || errno == ETIMEDOUT) break;
        return false;
      }

      if (load() != expected) return true;
      if (std::chrono::steady_clock::now() >= deadline) return false;
      // Spurious wake or a wake that did not carry progress: re-register and
      // wait again with a freshly computed relative bound.
    }
  }

 private:
  std::atomic<uint32_t>* sequence_;
  std::atomic<uint32_t>* waiters_;
};

}  // namespace borderlands
