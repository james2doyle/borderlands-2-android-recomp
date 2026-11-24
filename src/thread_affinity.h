// borderlands - optional selective Android thread placement.
//
// Off by default. When bl_thread_placement is true, named light helper threads
// are moved to the slowest CPU cluster reported by sysfs. Critical game,
// renderer, streaming, and pipeline threads are left to the scheduler.
#pragma once

namespace borderlands {

// Starts the placement monitor once. Safe to call more than once; non-Android
// platforms log and no-op.
void ApplyThreadAffinity();

}  // namespace borderlands
