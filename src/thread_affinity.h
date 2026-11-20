// borderlands - optional game-thread CPU pinning (ff13-lr-recomp lesson).
//
// Off by default. When bl_thread_pin_middle is true, pins the calling thread
// (and, by inheritance, game threads spawned after OnPostInitLogging) to the
// middle CPU cluster (cpus 3-6): skips the prime tier and the little cores.
// Matches the measured ff13 win (title judder gone, battle slow frames cut).
// Android-only effect; other platforms log and no-op.
#pragma once

namespace borderlands {

// Applies the affinity policy selected by bl_thread_pin_middle. Safe to call
// more than once; logs once per process.
void ApplyThreadAffinity();

}  // namespace borderlands
