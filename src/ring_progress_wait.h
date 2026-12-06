#pragma once

// Replaces the fixed backoff sleep in the D3D9 ring-poll hook with a bounded
// wait for the GPU command processor to publish a new read-pointer value.
//
// The sequence is published by librexgpu-xenos.so every time the read-pointer
// copy in guest memory advances. The D3D9 hooks live in libmain.so, so the
// adapter in d3d9_poll_yield.cpp resolves the symbols dynamically; this header
// has no SDK or platform dependency and is covered by the rex-free tier A tests.
//
// The guest poll returns nonzero while the caller must keep waiting. The caller
// snapshots the sequence before invoking the original guest poll and waits for
// the sequence to change only when the guest is still busy after the poll. That
// ordering is what makes progress between the guest's own read-pointer check and
// the wait observable instead of slept through.

#include <atomic>
#include <chrono>
#include <cstdint>

#include "d3d9_poll_yield.h"

namespace borderlands {

// Abstraction over the read-pointer publication sequence. The production
// implementation is the Linux/futex adapter in d3d9_poll_yield.cpp; tests inject
// a fake so the ordering and timeout mapping are verified without a device.
class RingProgressSequence {
 public:
  RingProgressSequence() = default;
  RingProgressSequence(const RingProgressSequence&) = delete;
  RingProgressSequence& operator=(const RingProgressSequence&) = delete;
  virtual ~RingProgressSequence() = default;

  // Current published sequence value.
  virtual uint32_t load() const = 0;

  // Blocks until load() != expected or timeout expires. Returns true if the
  // sequence changed. Must not miss progress that lands after the last load and
  // before blocking: re-check before sleeping and/or use the waiter count so the
  // publisher can wake the waiter.
  virtual bool Wait(uint32_t expected, std::chrono::nanoseconds timeout) = 0;
};

struct RingProgressWaitResult {
  bool busy = false;           // The guest poll still reported a nonzero result.
  bool progressed = false;     // The sequence changed before the wait expired.
  bool timed_out = false;      // The wait expired without progress.
  D3D9PollDecision decision{};  // The spin/yield decision taken after the poll.
};

// Runs the original guest poll between the sequence snapshot and the wait. The
// snapshot is taken before the poll so progress made during the poll - including
// after the guest's own read-pointer check - is observed by the wait rather than
// slept through. A zero result completes the wait and never blocks. The spin/yield
// decision is the same D3D9PollYieldState the hook already uses; only its kSleep
// action is deferred to the progress wait, using the decision's own bound.
template <class Poll, class Sequence>
RingProgressWaitResult WaitForRingProgress(D3D9PollYieldState& state, int32_t interval,
                                          Poll&& poll, Sequence& sequence) {
  const uint32_t seen = sequence.load();
  const bool busy = static_cast<bool>(poll());
  const D3D9PollDecision decision = state.OnPoll(busy, interval);

  RingProgressWaitResult result;
  result.busy = busy;
  result.decision = decision;
  if (busy && decision.action == D3D9PollAction::kSleep) {
    result.progressed = sequence.Wait(seen, std::chrono::microseconds(decision.sleep_micros));
    result.timed_out = !result.progressed;
  }
  return result;
}

// RAII registration in the GPU plugin's waiter count. The publisher only issues
// the futex wake when this count is nonzero, so the increment must happen before
// the wait and the decrement on every exit. Destruction runs on normal return,
// timeout, and exceptions, so early exits cannot leak a waiter.
class RingProgressWaiterRegistration {
 public:
  explicit RingProgressWaiterRegistration(std::atomic<uint32_t>& waiters)
      : waiters_(&waiters) {
    waiters_->fetch_add(1, std::memory_order_seq_cst);
  }

  ~RingProgressWaiterRegistration() {
    if (waiters_) {
      waiters_->fetch_sub(1, std::memory_order_seq_cst);
    }
  }

  RingProgressWaiterRegistration(const RingProgressWaiterRegistration&) = delete;
  RingProgressWaiterRegistration& operator=(const RingProgressWaiterRegistration&) = delete;
  RingProgressWaiterRegistration(RingProgressWaiterRegistration&&) = delete;
  RingProgressWaiterRegistration& operator=(RingProgressWaiterRegistration&&) = delete;

 private:
  std::atomic<uint32_t>* waiters_;
};

}  // namespace borderlands