// borderlands - NEW GAME load-failure probe.
// UE3 reference (UnCorSc/FFrame/Bink/movie teardown): https://github.com/DemonRem/UnrealEngine3 (2011 branch).
//
// Logs the arguments of guest sub_82399A08 (the load-failure fatal formatter
// reached before the deliberate `stw r4,3(0)` traps, error codes 118/1423).
// Pure logging: always calls through to the original. Fail-open on any
// unreadable guest memory.
#include <atomic>
#include <cstdint>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/system/xthread.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "ue3_sdk_helpers.h"

// Original entry (always-original body; our REX_HOOK_RAW overrides the weak
// alias at link time).
REX_EXTERN(__imp__sub_82399A08);

// sub_82399918 receives the assembled fatal (r4 = heap message). Dump it so the
// load-failure names its object without guessing from error codes.
REX_EXTERN(__imp__sub_82399918);

// Movie-end feeder activity (BL2 Bink triage): the consumer (sub_8318EAE0)
// only tears down on queue content or the [r31+188]/[r31+196] EOF flags;
// releases of its sem ([r31+52]) come via sub_83187428 (NtReleaseSemaphore,
// 6 call sites) and the wakeup-assist via sub_831871F0 (NtSetEvent on
// [r31+208]!=0). Log both, throttled, to see whether the feeder is dead
// at the freeze (no releases, no assist) or releasing into a stuck queue.
REX_EXTERN(__imp__sub_83187428);
REX_EXTERN(__imp__sub_831871F0);
// Feeder-tail object dump (BL2 movie-end triage): sub_8356CD08 receives the
// feeder object in r3 ([r3+60]->[+0] = released sem). Two live callers:
// 182.cpp:37815 (lr 83560C68, ring-gated) and 204.cpp:37012 (lr 8355D5F8,
// needs [obj+280]!=0 AND global [-27960]!=0 — trial 7 set the global).
// Logging the object words per path shows which side is starved at EOS.
REX_EXTERN(__imp__sub_8356CD08);

namespace {

// Set once the queued movie-stop APC has been delivered from a guest hook.
std::atomic<bool> g_stop_apc_delivered{false};
// Frame whose F1 stream is the post-movie latent-callback wait.
std::atomic<uint32_t> g_movie_stuck_frame{0};
// Set while this host thread is executing the original sub_824D85F8 on guest
// tid 6. The stop APC runs the teardown on the game thread, so the nested
// sub_824D8E20 hook can tell the forced-teardown drain from other callers.
thread_local bool g_in_824d85f8_tid6 = false;

// RAII guard keeping g_in_824d85f8_tid6 scoped to the original call.
class In824D85F8Tid6Scope {
 public:
  explicit In824D85F8Tid6Scope(bool active) : active_(active) {
    if (active_) {
      g_in_824d85f8_tid6 = true;
    }
  }
  ~In824D85F8Tid6Scope() {
    if (active_) {
      g_in_824d85f8_tid6 = false;
    }
  }
  In824D85F8Tid6Scope(const In824D85F8Tid6Scope&) = delete;
  In824D85F8Tid6Scope& operator=(const In824D85F8Tid6Scope&) = delete;

 private:
  bool active_;
};

// === UE3 name resolution (bl_ue3_names, default off) =======================
// GNames is the TArray<FNameEntry*> (Data +0x00, Count +0x04, Max +0x08) that
// FName::StaticInit builds. Guest VA proven from artifacts/gaps/default_image.pe
// (image base 0x82000000, .data RVA 0x1A0CD60):
//   0x823B02EC  lis   r11, 0x83A1           ; r11 = 0x83A10000
//   0x823B02F4  addi  r8, r11, -0x32A0      ; r8 = 0x83A0CD60
//   0x823B0304  stw   r29, -0x32A0(r11)     ; Data  = 0   (0x83A0CD60)
//   0x823B0310  stw   r29, 4(r8)            ; Count = 0   (0x83A0CD64)
//   0x823B0318  stw   r29, 8(r8)            ; Max   = 0   (0x83A0CD68)
//   0x823B0328  li    r3, 13                ; FNameEntry("None") = 8-byte
//   0x823B032C  bl    0x823B5038            ;   header + 5 name bytes
//   0x823B0334  lis   r11, 0x820D
//   0x823B0340  addi  r11, r11, 0x62B0      ; 0x820D62B0 == "None"
//   0x823B0350  addi  r9, r9, 8             ; name copied to entry+0x08
//   0x823B0380  bl    0x823AF518            ; append entry at index 0
// Readers index that TArray by FName.Index and read the entry name at +0x08:
//   0x823B82B0  lis   r11, 0x83A1
//   0x823B82B4  addi  r11, r11, -0x32A0     ; 0x83A0CD60
//   0x823B82B8  lwz   r10, 4(r11)           ; Count bounds check
//   0x823B82C4  lwz   r11, 0(r11)           ; Data
//   0x823B82CC  lwzx  r9, r10, r11          ; Data[index]
//   0x823B00F0  lis   r11, 0x83A1
//   0x823B0118  lwz   r11, -0x32A0(r11)     ; Data
//   0x823B011C  lwzx  r11, r9, r11          ; Data[index]
//   0x823B0130  addi  r3, r11, 8            ; strlen(entry + 0x08)
// 0x824A9B18..0x824A9B34 is a second caller with the same Count/Data/index
// shape. NOTE: this X360 build stores FNameEntry.Name at +0x08 (header =
// packed {index<<1 | bWide, HashNext}); ue3_sdk_helpers.h uses that layout
// because the PC 1.0.35.4705 SDK's wider header does not apply here.
constexpr uint32_t kUe3GNamesVa = 0x83A0CD60u;

borderlands::hooks::CappedLog g_ue3_name_log("ue3_names");

void LogUe3Names(const char* site, uint32_t guest_object, uint32_t guest_frame) {
  if (!REXCVAR_GET(bl_ue3_names)) {
    return;
  }
  if (!g_ue3_name_log()) {
    return;
  }
  REXKRNL_INFO("[borderlands][ue3names] site={} object={} frame={}", site,
               borderlands::ue3::DescribeUObject(guest_object, kUe3GNamesVa),
               borderlands::ue3::DescribeFFrame(guest_frame, kUe3GNamesVa));
}

using borderlands::hooks::ReadGuestCString;
using borderlands::hooks::ReadGuestU32;
using borderlands::hooks::ReadGuestU8;
using borderlands::hooks::WriteGuestU32;

std::string HexGuestBytes(uint32_t start, uint32_t len) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(static_cast<size_t>(len) * 2);
  for (uint32_t i = 0; i < len; ++i) {
    const uint32_t b = ReadGuestU8(start + i);
    if (b == 0xFFFFFFFFu) {
      out += "??";
    } else {
      out.push_back(kHex[(b >> 4) & 0xF]);
      out.push_back(kHex[b & 0xF]);
    }
  }
  return out;
}

std::string PrintableGuestString(uint32_t address, uint32_t max_len) {
  std::string out;
  out.reserve(max_len);
  for (uint32_t i = 0; i < max_len; ++i) {
    const uint32_t b = ReadGuestU8(address + i);
    if (b == 0 || b == 0xFFFFFFFFu) {
      break;
    }
    out.push_back((b >= 0x20u && b < 0x7Fu) ? static_cast<char>(b) : '.');
  }
  return out;
}

}  // namespace

REX_HOOK_RAW(sub_82399A08) {
  const uint32_t r3 = static_cast<uint32_t>(ctx.r3.u64);
  const uint32_t r4 = static_cast<uint32_t>(ctx.r4.u64);
  const uint32_t r5 = static_cast<uint32_t>(ctx.r5.u64);
  const uint32_t r6 = static_cast<uint32_t>(ctx.r6.u64);
  const uint32_t r7 = static_cast<uint32_t>(ctx.r7.u64);
  const uint32_t r8 = static_cast<uint32_t>(ctx.r8.u64);
  const uint32_t r9 = static_cast<uint32_t>(ctx.r9.u64);
  const uint32_t r10 = static_cast<uint32_t>(ctx.r10.u64);
  uint32_t st0 = 0xFFFFFFFFu, st1 = 0xFFFFFFFFu, st2 = 0xFFFFFFFFu, st3 = 0xFFFFFFFFu;
  if (ctx.r1.u32 >= borderlands::hooks::kMinGuestAddress) {
    st0 = ReadGuestU32(ctx.r1.u32 + 0x8);
    st1 = ReadGuestU32(ctx.r1.u32 + 0xC);
    st2 = ReadGuestU32(ctx.r1.u32 + 0x10);
    st3 = ReadGuestU32(ctx.r1.u32 + 0x14);
  }

  static std::atomic<uint32_t> s_logged{0};
  const uint32_t n = s_logged.fetch_add(1, std::memory_order_relaxed) + 1;
  // Load-failure path is rare; keep the first few and then throttle hard.
  if (n <= 6 || n % 50 == 0) {
    std::string s3, s4, s6, s8, s9;
    if (r3 >= borderlands::hooks::kMinGuestAddress) {
      s3 = ReadGuestCString(r3, 128);
    }
    if (r4 >= borderlands::hooks::kMinGuestAddress) {
      s4 = ReadGuestCString(r4, 128);
    }
    if (r6 >= borderlands::hooks::kMinGuestAddress) {
      s6 = ReadGuestCString(r6, 128);
    }
    if (r8 >= borderlands::hooks::kMinGuestAddress) {
      s8 = PrintableGuestString(r8, 96);
    }
    if (r9 >= borderlands::hooks::kMinGuestAddress) {
      s9 = PrintableGuestString(r9, 96);
    }
    REXKRNL_INFO(
        "[borderlands][loadfail] n={} r3={:08X} r4={:08X} code={} r6={:08X} r7={:08X} "
        "r8={:08X} r9={:08X} r10={:08X} st8={:08X} stC={:08X} st10={:08X} st14={:08X} "
        "s3='{}' s4='{}' s6='{}' s8='{}' s9='{}'",
        n, r3, r4, r5, r6, r7, r8, r9, r10, st0, st1, st2, st3, s3, s4, s6, s8, s9);
  }

  __imp__sub_82399A08(ctx, base);
}

REX_HOOK_RAW(sub_82399918) {
  const uint32_t r3 = static_cast<uint32_t>(ctx.r3.u64);
  const uint32_t r4 = static_cast<uint32_t>(ctx.r4.u64);
  const uint32_t r5 = static_cast<uint32_t>(ctx.r5.u64);
  const uint32_t r6 = static_cast<uint32_t>(ctx.r6.u64);

  static std::atomic<uint32_t> s_logged2{0};
  const uint32_t n = s_logged2.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 6 || n % 50 == 0) {
    std::string s3, s4, s6;
    if (r3 >= borderlands::hooks::kMinGuestAddress) {
      s3 = ReadGuestCString(r3, 256);
    }
    if (r4 >= borderlands::hooks::kMinGuestAddress) {
      s4 = ReadGuestCString(r4, 256);
    }
    if (r6 >= borderlands::hooks::kMinGuestAddress) {
      s6 = ReadGuestCString(r6, 128);
    }
    REXKRNL_INFO(
        "[borderlands][loadfail] msg n={} r3={:08X} r4={:08X} code={} r6={:08X} "
        "s3='{}' s4='{}' s6='{}'",
        n, r3, r4, r5, r6, s3, s4, s6);
  }

  __imp__sub_82399918(ctx, base);
}

REX_HOOK_RAW(sub_83187428) {
  // r3 = sem handle (guest), r4 = release count per NtReleaseSemaphore ABI.
  const uint32_t h = static_cast<uint32_t>(ctx.r3.u64);
  const uint32_t inc = static_cast<uint32_t>(ctx.r4.u64);
  static std::atomic<uint32_t> s_rel{0};
  const uint32_t n = s_rel.fetch_add(1, std::memory_order_relaxed) + 1;
  // First few + every 200th: per-frame releases are hot during playback.
  // lr identifies which of the 6 sub_83187428 call sites feeds the Bink
  // consumer (vs other sems) — the EOS fix must target that caller.
  if (n <= 4 || n % 200 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    REXKRNL_INFO("[borderlands][feedrel] n={} tid={} sem={:08X} inc={} lr={:08X}", n, tid,
                 h, inc, lr);
  }
  __imp__sub_83187428(ctx, base);
}

REX_HOOK_RAW(sub_831871F0) {
  // Wakeup-assist path: fires only on the [r31+208]!=0 branch. Any hit here
  // means the game itself tried to kick the consumer.
  const uint32_t h = static_cast<uint32_t>(ctx.r3.u64);
  static std::atomic<uint32_t> s_ev{0};
  const uint32_t n = s_ev.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 8) {
    REXKRNL_INFO("[borderlands][feedev] n={} ev={:08X}", n, h);
  }
  __imp__sub_831871F0(ctx, base);
}

REX_HOOK_RAW(sub_8356CD08) {
  // r3 = feeder object; [r3+60]->[+0] = sem handle released downstream.
  // Dump the EOS-relevant words per caller path (lr tells them apart).
  const uint32_t obj = static_cast<uint32_t>(ctx.r3.u64);
  static std::atomic<uint32_t> s_tail{0};
  const uint32_t n = s_tail.fetch_add(1, std::memory_order_relaxed) + 1;
  // Releases are hot (~32k/movie): first few + every 500th.
  if (n <= 4 || n % 500 == 0) {
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t p60 = ReadGuestU32(obj + 60);
    const uint32_t w280 = ReadGuestU32(obj + 280);
    const uint32_t w200 = ReadGuestU32(obj + 200);
    const uint32_t w196 = ReadGuestU32(obj + 196);
    const uint32_t w12 = ReadGuestU32(obj + 12);
    REXKRNL_INFO(
        "[borderlands][feedtail] n={} tid={} obj={:08X} lr={:08X} [60]={:08X} "
        "[280]={} [200]={} [196]={} [12]={}",
        n, tid, obj, lr, p60, w280, w200, w196, w12);
  }
  __imp__sub_8356CD08(ctx, base);
}

REX_EXTERN(__imp__sub_8355D4B8);
namespace rex::kernel::xboxkrnl {
void BinkNoteMovieObj(uint32_t o);
uint32_t BinkMovieObject();
void BinkQueueStopApc();
bool BinkStopApcPending();
bool BinkIsMegaIntroMovie();
}  // namespace rex::kernel::xboxkrnl
REX_HOOK_RAW(sub_8355D4B8) {
  // r3 = per-movie object (heap). Entry guard needs [r3+280]!=0; the body
  // clears it per pass (36952). Last pre-silence values show what EOS took.
  const uint32_t obj = static_cast<uint32_t>(ctx.r3.u64);
  if (REXCVAR_GET(bl_intro_frameskip)) {
    rex::kernel::xboxkrnl::BinkNoteMovieObj(obj);
    // Synchronous Bink-thread EOS jump: avoids the 5s watchdog race where
    // Bink overwrites [obj+12] back to frame 32+ and plays all 9480 frames.
    const uint32_t v200 = ReadGuestU32(obj + 200);
    const uint32_t v8 = ReadGuestU32(obj + 8);
    const uint32_t v12 = ReadGuestU32(obj + 12);
    if (v200 == 1754380u && v8 >= 100u && v12 != 0xFFFFFFFFu && v12 >= 2u && v12 + 2u < v8) {
      const uint32_t target = v8 - 2u;
      if (WriteGuestU32(obj + 12, target)) {
        static std::atomic<uint32_t> s_sync_skip{0};
        const uint32_t sk = s_sync_skip.fetch_add(1, std::memory_order_relaxed) + 1;
        if (sk <= 4) {
          REXKRNL_INFO("[borderlands][frameskip-sync] n={} obj={:08X} [12] {} -> {} [8]={}",
                       sk, obj, v12, target, v8);
        }
      }
    }
  }
  static std::atomic<uint32_t> s_mov{0};
  const uint32_t n = s_mov.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 500 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    REXKRNL_INFO(
        "[borderlands][feedmov] n={} tid={} obj={:08X} [280]={} [200]={} [196]={} "
        "[12]={} [284]={} [1240]={}",
        n, tid, obj, ReadGuestU32(obj + 280), ReadGuestU32(obj + 200),
        ReadGuestU32(obj + 196), ReadGuestU32(obj + 12), ReadGuestU32(obj + 284),
        ReadGuestU32(obj + 1240));
  }
  __imp__sub_8355D4B8(ctx, base);
}

REX_EXTERN(__imp__sub_831CCE38);
REX_HOOK_RAW(sub_831CCE38) {
  // BinkClose-equivalent destructor. Logs which movie object closes (compare
  // with the feedmov obj, e.g. 0x42FF06E0) and when relative to the freeze.
  const uint32_t obj = static_cast<uint32_t>(ctx.r3.u64);
  static std::atomic<uint32_t> s_close{0};
  const uint32_t n = s_close.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 8) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    REXKRNL_INFO("[borderlands][movieclose] n={} tid={} obj={:08X} lr={:08X}", n, tid, obj,
                 lr);
  }
  __imp__sub_831CCE38(ctx, base);
}

REX_EXTERN(__imp__sub_8355F888);
REX_HOOK_RAW(sub_8355F888) {
  // One level above the movie feeder: the 8355F888 inner pump (FAA8 loop).
  // If this still fires at the freeze, the pump is alive-but-gated (dump its
  // [280]/[12]); if silent, the pump itself exited upstream.
  const uint32_t obj = static_cast<uint32_t>(ctx.r3.u64);
  static std::atomic<uint32_t> s_pump{0};
  const uint32_t n = s_pump.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 500 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    REXKRNL_INFO("[borderlands][pumpup] n={} tid={} r3={:08X} lr={:08X} [280]={} [12]={} "
                 "[1240]={} [28]={}",
                 n, tid, obj, lr, ReadGuestU32(obj + 280), ReadGuestU32(obj + 12),
                 ReadGuestU32(obj + 1240), ReadGuestU32(obj + 28));
  }
  __imp__sub_8355F888(ctx, base);
}

REX_EXTERN(__imp__sub_82575A98);
REX_HOOK_RAW(sub_82575A98) {
  // Game-side streaming tick (calls the 8355F6C8->8355F020->8355D4B8 feeder
  // chain with r3=[r30+72]). Entry log shows whether the game still ticks the
  // movie feeder at the freeze; compare counts vs feedmov (8355D4B8).
  static std::atomic<uint32_t> s_tick{0};
  const uint32_t n = s_tick.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 500 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    const uint32_t r30 = static_cast<uint32_t>(ctx.r4.u64);
    REXKRNL_INFO("[borderlands][movietick] n={} tid={} lr={:08X} r30={:08X} [r30+72]={:08X} "
                 "[r30+84]={}",
                 n, tid, lr, r30, ReadGuestU32(r30 + 72), ReadGuestU32(r30 + 84));
  }
  __imp__sub_82575A98(ctx, base);
}

REX_EXTERN(__imp__sub_8355F388);
REX_HOOK_RAW(sub_8355F388) {
  // Mid-level feeder caller (calls sub_8355D4B8; called by sub_83559618).
  // pumpup (8355F888) and movietick (82575A98) never fired all session, so
  // this is the suspected live path. Throttled entry log + lr.
  static std::atomic<uint32_t> s_mid{0};
  const uint32_t n = s_mid.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 500 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    REXKRNL_INFO("[borderlands][feedmid] n={} tid={} lr={:08X} r3={:08X}", n, tid, lr,
                 static_cast<uint32_t>(ctx.r3.u64));
  }
  __imp__sub_8355F388(ctx, base);
}

REX_EXTERN(__imp__sub_8355D600);
REX_HOOK_RAW(sub_8355D600) {
  // Second direct caller of sub_8355D4B8 (multi-site in 54.cpp + callers in
  // 141/241/69.cpp). Same throttled entry shape as feedmid.
  static std::atomic<uint32_t> s_mid2{0};
  const uint32_t n = s_mid2.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 500 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    REXKRNL_INFO("[borderlands][feedmid2] n={} tid={} lr={:08X} r3={:08X}", n, tid, lr,
                 static_cast<uint32_t>(ctx.r3.u64));
  }
  __imp__sub_8355D600(ctx, base);
}

REX_EXTERN(__imp__sub_8355F6D0);
REX_HOOK_RAW(sub_8355F6D0) {
  // Validation funnel -> sub_8355D600. Entry + lr identifies the live caller
  // (51.cpp sites vs 241/274 cold paths) and whether IT goes silent first.
  static std::atomic<uint32_t> s_mid3{0};
  const uint32_t n = s_mid3.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 500 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    REXKRNL_INFO("[borderlands][feedmid3] n={} tid={} lr={:08X} r3={:08X}", n, tid, lr,
                 static_cast<uint32_t>(ctx.r3.u64));
  }
  __imp__sub_8355F6D0(ctx, base);
}

REX_EXTERN(__imp__sub_83559618);
REX_HOOK_RAW(sub_83559618) {
  // Caller of sub_8355F388 (single site, 169.cpp). Same entry+lr shape.
  static std::atomic<uint32_t> s_mid4{0};
  const uint32_t n = s_mid4.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 500 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    REXKRNL_INFO("[borderlands][feedmid4] n={} tid={} lr={:08X} r3={:08X}", n, tid, lr,
                 static_cast<uint32_t>(ctx.r3.u64));
  }
  __imp__sub_83559618(ctx, base);
}

// TEMP PROBE (BL2 movie-stop handshake, REVERT before release): the movie
// clock loop exits only when global 0x83A096F0 ([-26896] from lis -31839)
// becomes zero. sub_824D85F8 is the only writer that clears it, after
// sub_824D8E20; log entry/exit to see whether EOS ever reaches this stop.
REX_EXTERN(__imp__sub_824D85F8);
REX_HOOK_RAW(sub_824D85F8) {
  constexpr uint32_t kMovieActive = 0x83A096F0u;
  constexpr uint32_t kMovieStopObj = 0x83A0971Cu;
  static std::atomic<uint32_t> s_stop{0};
  const uint32_t n = s_stop.fetch_add(1, std::memory_order_relaxed) + 1;
  auto* th = rex::system::XThread::GetCurrentThread();
  const uint32_t tid = th ? th->thread_id() : 0;
  const uint32_t lr = static_cast<uint32_t>(ctx.lr);
  const uint32_t before = ReadGuestU32(kMovieActive);
  if (n <= 8) {
    REXKRNL_INFO("[borderlands][moviestop] n={} tid={} lr={:08X} enter flag={} obj={:08X}", n,
                 tid, lr, before, ReadGuestU32(kMovieStopObj));
  }
  // Mark the forced-teardown drain on the game thread so the nested
  // sub_824D8E20 hook can clear the movie-active flag for this call only.
  In824D85F8Tid6Scope tid6_scope(tid == 6);
  __imp__sub_824D85F8(ctx, base);
  if (n <= 8) {
    REXKRNL_INFO("[borderlands][moviestop] n={} tid={} exit flag={}", n, tid,
                 ReadGuestU32(kMovieActive));
  }
}

// MAIN MENU -> CLASS SELECT intermittent hang (BL2): the watchdog nudge clears
// 0x83A096F0 so the movie clock loop can exit; sub_824D84B8 then restores 1 and
// queues the stop APC, which runs sub_824D85F8 on tid 6. Inside that teardown,
// sub_824D8E20 -> sub_824D88D8 sees the flag nonzero, takes its enqueue branch
// (+1 and a callback that the dead Bink workers never run), and sub_824D8A68
// waits on that stack counter forever. For this one drain call, clear the flag
// so sub_824D88D8's increment/decrement pair cancels out and the wait returns;
// sub_824D85F8 clears the flag itself immediately afterwards.
REX_EXTERN(__imp__sub_824D8E20);
REX_HOOK_RAW(sub_824D8E20) {
  constexpr uint32_t kMovieActive = 0x83A096F0u;
  const uint32_t flag = ReadGuestU32(kMovieActive);
  const uint32_t movie_obj = rex::kernel::xboxkrnl::BinkMovieObject();
  // Do not gate on stale g_bink_movie_obj (+8 == 0): BinkSetMovieObject only
  // records the first movie object and is never updated for later movies.
  const bool forced_drain = REXCVAR_GET(bl_movie_stop_clear_active_around_drain) &&
                            g_in_824d85f8_tid6 &&
                            rex::kernel::xboxkrnl::BinkStopApcPending() && flag != 0 &&
                            flag != 0xFFFFFFFFu;
  if (!forced_drain) {
    if (g_in_824d85f8_tid6) {
      static std::atomic<uint32_t> s_skip{0};
      const uint32_t sn = s_skip.fetch_add(1, std::memory_order_relaxed) + 1;
      if (sn <= 4) {
        const uint32_t f8 = movie_obj ? ReadGuestU32(movie_obj + 8) : 0xDEADu;
        REXKRNL_INFO(
            "[borderlands][moviestop] skip forced_drain n={} cvar={} apc={} flag={:08X} "
            "obj={:08X} f8={}",
            sn, REXCVAR_GET(bl_movie_stop_clear_active_around_drain) ? 1 : 0,
            rex::kernel::xboxkrnl::BinkStopApcPending() ? 1 : 0, flag, movie_obj, f8);
      }
    }
    __imp__sub_824D8E20(ctx, base);
    return;
  }
  WriteGuestU32(kMovieActive, 0);
  __imp__sub_824D8E20(ctx, base);
  // Restore the in-progress state so sub_824D85F8's own "clear the flag"
  // step still runs on the expected nonzero value.
  WriteGuestU32(kMovieActive, 1);
  static std::atomic<uint32_t> s_clear{0};
  const uint32_t n = s_clear.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n == 1) {
    auto* th = rex::system::XThread::GetCurrentThread();
    REXKRNL_INFO(
        "[borderlands][moviestop] cleared 0x83A096F0 around sub_824D8E20 n={} tid={} "
        "obj={:08X} flag={}",
        n, th ? th->thread_id() : 0, movie_obj, flag);
  }
}

// TEMP REVIVAL (BL2 movie-stop call, REVERT before release): the game never
// calls sub_824D85F8 at EOS. After the movie clock wrapper returns, invoke the
// guest stop function from the movie thread and let it run the normal teardown
// (sub_824D8E20 joins the already-terminated workers, then clears the flag and
// destroys the player object). One hypothesis: the missing stop call is the
// game-side LoadMap completion signal.
REX_EXTERN(__imp__sub_831966C0);
REX_HOOK_RAW(sub_831966C0) {
  static std::atomic<uint32_t> s_wrap{0};
  const uint32_t n = s_wrap.fetch_add(1, std::memory_order_relaxed) + 1;
  const uint32_t w5 = static_cast<uint32_t>(ctx.r5.u64);
  const uint32_t w6 = static_cast<uint32_t>(ctx.r6.u64);
  const uint32_t w7 = static_cast<uint32_t>(ctx.r7.u64);
  const uint32_t w8 = static_cast<uint32_t>(ctx.r8.u64);
  const bool interesting =
      w5 == 0x823CA508u || w6 == 0x823CA508u || w7 == 0x823CA508u || w8 == 0x823CA508u ||
      w5 == 0x8356CD28u || w6 == 0x8356CD28u || w7 == 0x8356CD28u || w8 == 0x8356CD28u;
  if (interesting || n <= 16 || n % 64 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    REXKRNL_INFO("[borderlands][threadwrap] n={} tid={} r3={:08X} r4={:08X} r5={:08X} r6={:08X} "
                 "r7={:08X} r8={:08X} r9={:08X}",
                 n, tid, static_cast<uint32_t>(ctx.r3.u64), static_cast<uint32_t>(ctx.r4.u64),
                 w5, w6, w7, w8, static_cast<uint32_t>(ctx.r9.u64));
  }
  __imp__sub_831966C0(ctx, base);
}

REX_EXTERN(__imp__sub_824D84E0);
REX_HOOK_RAW(sub_824D84E0) {
  static std::atomic<uint32_t> s_start{0};
  const uint32_t n = s_start.fetch_add(1, std::memory_order_relaxed) + 1;
  auto* th = rex::system::XThread::GetCurrentThread();
  const uint32_t tid = th ? th->thread_id() : 0;
  const uint32_t lr = static_cast<uint32_t>(ctx.lr);
  if (n <= 16) {
    REXKRNL_INFO("[borderlands][moviestart] n={} tid={} lr={:08X} flag={} obj={:08X}", n, tid, lr,
                 ReadGuestU32(0x83A096F0u), ReadGuestU32(0x83A0971Cu));
  }
  __imp__sub_824D84E0(ctx, base);
  if (n <= 16) {
    REXKRNL_INFO("[borderlands][moviestart] n={} tid={} returned flag={} obj={:08X}", n, tid,
                 ReadGuestU32(0x83A096F0u), ReadGuestU32(0x83A0971Cu));
  }
}

REX_EXTERN(__imp__sub_82372C20);
REX_HOOK_RAW(sub_82372C20) {
  static std::atomic<uint32_t> s_prod{0};
  const uint32_t n = s_prod.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 8 || n % 100 == 0) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    REXKRNL_INFO("[borderlands][f1prod] n={} tid={} r3={:08X} r4={:08X} r5={:08X} g={:08X}", n,
                 tid, static_cast<uint32_t>(ctx.r3.u64), static_cast<uint32_t>(ctx.r4.u64),
                 static_cast<uint32_t>(ctx.r5.u64), ReadGuestU32(0x839F7714u));
  }
  __imp__sub_82372C20(ctx, base);
}

// TEMP A/B hook disabled: 0x82A29D08 is deliberately unregistered again in the
// tracked manifest, so the generated symbol is not linked. Re-enable only with
// the temporary manifest registration for a fatal-capture run.
#if 0
REX_EXTERN(__imp__sub_82A29D08);
REX_HOOK_RAW(sub_82A29D08) {
  // Virtual accessor called through [object+0x90] (return LR 0x824450D4).
  // Body: [r4+0x18]++ ; [r5] = [r3+0x94]. Log whether the advanced Code and
  // written value are valid at the post-movie script transition.
  const uint32_t obj = static_cast<uint32_t>(ctx.r3.u64);
  const uint32_t frame = static_cast<uint32_t>(ctx.r4.u64);
  const uint32_t out = static_cast<uint32_t>(ctx.r5.u64);
  static std::atomic<uint32_t> s_acc{0};
  const uint32_t n = s_acc.fetch_add(1, std::memory_order_relaxed) + 1;
  auto* th = rex::system::XThread::GetCurrentThread();
  const uint32_t tid = th ? th->thread_id() : 0;
  const uint32_t field94 = ReadGuestU32(obj + 0x94);
  const uint32_t code = ReadGuestU32(frame + 0x18);
  const bool interesting = n <= 8 || (code >= 0x416E9000u && code < 0x416EA000u) ||
                           (field94 >= 0x416E9000u && field94 < 0x416EA000u);
  if (interesting) {
    REXKRNL_INFO("[borderlands][a29d08] n={} tid={} obj={:08X} frame={:08X} out={:08X} "
                 "field94={:08X} code={:08X} outval={:08X}",
                 n, tid, obj, frame, out, field94, code, ReadGuestU32(out));
  }
  __imp__sub_82A29D08(ctx, base);
  if (interesting) {
    REXKRNL_INFO("[borderlands][a29d08] after n={} code={:08X} outval={:08X}", n,
                 ReadGuestU32(frame + 0x18), ReadGuestU32(out));
    REXKRNL_INFO("[borderlands][a29d08] field94 +0={:08X} +4={:08X} +8={:08X} +C={:08X} "
                 "+10={:08X} +14={:08X} +18={:08X} +1C={:08X} +20={:08X} +24={:08X} "
                 "+28={:08X} +2C={:08X} +30={:08X} +34={:08X} +38={:08X} +3C={:08X}",
                 ReadGuestU32(field94 + 0x00), ReadGuestU32(field94 + 0x04),
                 ReadGuestU32(field94 + 0x08), ReadGuestU32(field94 + 0x0C),
                 ReadGuestU32(field94 + 0x10), ReadGuestU32(field94 + 0x14),
                 ReadGuestU32(field94 + 0x18), ReadGuestU32(field94 + 0x1C),
                 ReadGuestU32(field94 + 0x20), ReadGuestU32(field94 + 0x24),
                 ReadGuestU32(field94 + 0x28), ReadGuestU32(field94 + 0x2C),
                 ReadGuestU32(field94 + 0x30), ReadGuestU32(field94 + 0x34),
                 ReadGuestU32(field94 + 0x38), ReadGuestU32(field94 + 0x3C));
    REXKRNL_INFO("[borderlands][a29d08] field94 +40={:08X} +44={:08X} +48={:08X} +4C={:08X} "
                 "+50={:08X} +54={:08X} +58={:08X} +5C={:08X} +60={:08X} +64={:08X} "
                 "+68={:08X} +6C={:08X} +70={:08X} +74={:08X} +78={:08X} +7C={:08X}",
                 ReadGuestU32(field94 + 0x40), ReadGuestU32(field94 + 0x44),
                 ReadGuestU32(field94 + 0x48), ReadGuestU32(field94 + 0x4C),
                 ReadGuestU32(field94 + 0x50), ReadGuestU32(field94 + 0x54),
                 ReadGuestU32(field94 + 0x58), ReadGuestU32(field94 + 0x5C),
                 ReadGuestU32(field94 + 0x60), ReadGuestU32(field94 + 0x64),
                 ReadGuestU32(field94 + 0x68), ReadGuestU32(field94 + 0x6C),
                 ReadGuestU32(field94 + 0x70), ReadGuestU32(field94 + 0x74),
                 ReadGuestU32(field94 + 0x78), ReadGuestU32(field94 + 0x7C));
    REXKRNL_INFO("[borderlands][a29d08] owner +0={:08X} +4={:08X} +8={:08X} +C={:08X} "
                 "+10={:08X} +14={:08X} +18={:08X} +1C={:08X} +20={:08X} +24={:08X} "
                 "+28={:08X} +2C={:08X} +30={:08X} +34={:08X} +38={:08X} +3C={:08X}",
                 ReadGuestU32(obj + 0x00), ReadGuestU32(obj + 0x04),
                 ReadGuestU32(obj + 0x08), ReadGuestU32(obj + 0x0C),
                 ReadGuestU32(obj + 0x10), ReadGuestU32(obj + 0x14),
                 ReadGuestU32(obj + 0x18), ReadGuestU32(obj + 0x1C),
                 ReadGuestU32(obj + 0x20), ReadGuestU32(obj + 0x24),
                 ReadGuestU32(obj + 0x28), ReadGuestU32(obj + 0x2C),
                 ReadGuestU32(obj + 0x30), ReadGuestU32(obj + 0x34),
                 ReadGuestU32(obj + 0x38), ReadGuestU32(obj + 0x3C));
    const uint32_t f94_4 = ReadGuestU32(field94 + 0x04);
    const uint32_t f94_10 = ReadGuestU32(field94 + 0x10);
    const uint32_t f94_28 = ReadGuestU32(field94 + 0x28);
    const uint32_t f94_34 = ReadGuestU32(field94 + 0x34);
    const uint32_t f94_38 = ReadGuestU32(field94 + 0x38);
    const uint32_t own_4 = ReadGuestU32(obj + 0x04);
    const uint32_t own_28 = ReadGuestU32(obj + 0x28);
    const uint32_t own_3C = ReadGuestU32(obj + 0x3C);
    REXKRNL_INFO("[borderlands][a29d08] names f94_4={:08X} '{}' f94_10={:08X} '{}' "
                 "f94_28={:08X} '{}' f94_34={:08X} '{}' f94_38={:08X} '{}' own_4={:08X} '{}' "
                 "own_28={:08X} '{}' own_3C={:08X} '{}'",
                 f94_4, PrintableGuestString(f94_4, 96), f94_10,
                 PrintableGuestString(f94_10, 96), f94_28, PrintableGuestString(f94_28, 96),
                 f94_34, PrintableGuestString(f94_34, 96), f94_38,
                 PrintableGuestString(f94_38, 96), own_4, PrintableGuestString(own_4, 96),
                 own_28, PrintableGuestString(own_28, 96), own_3C,
                 PrintableGuestString(own_3C, 96));
    REXKRNL_INFO("[borderlands][a29d08] hex f94_4={} f94_10={} f94_28={} own_4={} own_3C={}",
                 HexGuestBytes(f94_4, 32), HexGuestBytes(f94_10, 32),
                 HexGuestBytes(f94_28, 32), HexGuestBytes(own_4, 32),
                 HexGuestBytes(own_3C, 32));
  }
}
#endif

REX_EXTERN(__imp__sub_82371E98);
REX_HOOK_RAW(sub_82371E98) {
  // Bytecode dispatch table entry for opcode 4 (also 12/21/24). At entry the
  // dispatcher passes r3=UObject, r4=FFrame, r6=opcode. The handler itself
  // reads token=*(u8*)([FFrame+0x18]-1) and calls sub_82397C50(line 761,
  // "Unknown code token %02X", token). Dump the frame and the bytes around the
  // failing cursor so the owning script function/package can be identified.
  const uint32_t fframe = static_cast<uint32_t>(ctx.r4.u64);
  const uint32_t uobject = static_cast<uint32_t>(ctx.r3.u64);
  const uint32_t cursor = ReadGuestU32(fframe + 0x18);
  const uint32_t token = static_cast<uint32_t>(ctx.r6.u64) & 0xFFu;
  const uint32_t start = cursor >= 24u ? cursor - 24u : 0u;
  const uint32_t len = cursor >= 24u ? 56u : 32u;
  static std::atomic<uint32_t> s_bad{0};
  const uint32_t n = s_bad.fetch_add(1, std::memory_order_relaxed) + 1;
  auto* th = rex::system::XThread::GetCurrentThread();
  const uint32_t tid = th ? th->thread_id() : 0;
  REXKRNL_INFO("[borderlands][f1bad] n={} tid={} fframe={:08X} uobject={:08X} cursor={:08X} "
               "token={} line=761 fmt=820D2AAC bytes={}",
               n, tid, fframe, uobject, cursor, token, HexGuestBytes(start, len));
  REXKRNL_INFO("[borderlands][f1bad] frame +0={:08X} +4={:08X} +8={:08X} +C={:08X} +10={:08X} "
               "+14={:08X} +18={:08X} +1C={:08X} +20={:08X} +24={:08X} +28={:08X} +2C={:08X} "
               "+30={:08X} +34={:08X} +38={:08X} +3C={:08X}",
               ReadGuestU32(fframe + 0x00), ReadGuestU32(fframe + 0x04),
               ReadGuestU32(fframe + 0x08), ReadGuestU32(fframe + 0x0C),
               ReadGuestU32(fframe + 0x10), ReadGuestU32(fframe + 0x14),
               ReadGuestU32(fframe + 0x18), ReadGuestU32(fframe + 0x1C),
               ReadGuestU32(fframe + 0x20), ReadGuestU32(fframe + 0x24),
               ReadGuestU32(fframe + 0x28), ReadGuestU32(fframe + 0x2C),
               ReadGuestU32(fframe + 0x30), ReadGuestU32(fframe + 0x34),
               ReadGuestU32(fframe + 0x38), ReadGuestU32(fframe + 0x3C));
  REXKRNL_INFO("[borderlands][f1bad] object +0={:08X} +4={:08X} +8={:08X} +C={:08X} +10={:08X} "
               "+14={:08X} +18={:08X} +1C={:08X} +20={:08X} +24={:08X} +28={:08X} +2C={:08X} "
               "+30={:08X} +34={:08X} +38={:08X} +3C={:08X}",
               ReadGuestU32(uobject + 0x00), ReadGuestU32(uobject + 0x04),
               ReadGuestU32(uobject + 0x08), ReadGuestU32(uobject + 0x0C),
               ReadGuestU32(uobject + 0x10), ReadGuestU32(uobject + 0x14),
               ReadGuestU32(uobject + 0x18), ReadGuestU32(uobject + 0x1C),
               ReadGuestU32(uobject + 0x20), ReadGuestU32(uobject + 0x24),
               ReadGuestU32(uobject + 0x28), ReadGuestU32(uobject + 0x2C),
               ReadGuestU32(uobject + 0x30), ReadGuestU32(uobject + 0x34),
               ReadGuestU32(uobject + 0x38), ReadGuestU32(uobject + 0x3C));
  const uint32_t node = ReadGuestU32(fframe + 0x10);
  const uint32_t obj4 = ReadGuestU32(uobject + 0x04);
  const uint32_t obj10 = ReadGuestU32(uobject + 0x10);
  const uint32_t obj14 = ReadGuestU32(uobject + 0x14);
  const uint32_t obj28 = ReadGuestU32(uobject + 0x28);
  const uint32_t obj34 = ReadGuestU32(uobject + 0x34);
  const uint32_t obj38 = ReadGuestU32(uobject + 0x38);
  REXKRNL_INFO("[borderlands][f1bad] node={:08X} node_str='{}' obj4={:08X} obj4_str='{}' "
               "obj10={:08X} obj10_str='{}' obj14={:08X} obj14_str='{}' obj28={:08X} "
               "obj28_str='{}' obj34={:08X} obj34_str='{}' obj38={:08X} obj38_str='{}'",
               node, PrintableGuestString(node, 96), obj4, PrintableGuestString(obj4, 96),
               obj10, PrintableGuestString(obj10, 96), obj14, PrintableGuestString(obj14, 96),
               obj28, PrintableGuestString(obj28, 96), obj34, PrintableGuestString(obj34, 96),
               obj38, PrintableGuestString(obj38, 96));
  REXKRNL_INFO("[borderlands][f1bad] node +0={:08X} +4={:08X} +8={:08X} +C={:08X} +10={:08X} "
               "+14={:08X} +18={:08X} +1C={:08X} +20={:08X} +24={:08X} +28={:08X} +2C={:08X} "
               "+30={:08X} +34={:08X} +38={:08X} +3C={:08X}",
               ReadGuestU32(node + 0x00), ReadGuestU32(node + 0x04),
               ReadGuestU32(node + 0x08), ReadGuestU32(node + 0x0C),
               ReadGuestU32(node + 0x10), ReadGuestU32(node + 0x14),
               ReadGuestU32(node + 0x18), ReadGuestU32(node + 0x1C),
               ReadGuestU32(node + 0x20), ReadGuestU32(node + 0x24),
               ReadGuestU32(node + 0x28), ReadGuestU32(node + 0x2C),
               ReadGuestU32(node + 0x30), ReadGuestU32(node + 0x34),
               ReadGuestU32(node + 0x38), ReadGuestU32(node + 0x3C));
  const uint32_t node4 = ReadGuestU32(node + 0x04);
  const uint32_t nodeC = ReadGuestU32(node + 0x0C);
  const uint32_t node3C = ReadGuestU32(node + 0x3C);
  REXKRNL_INFO(
      "[borderlands][f1bad] deref node4={:08X}->{:08X} '{}' nodeC={:08X}->{:08X} '{}' "
      "node3C={:08X}->{:08X} '{}' obj4={:08X}->{:08X} '{}' obj10={:08X}->{:08X} '{}' "
      "obj14={:08X}->{:08X} '{}' obj28={:08X}->{:08X} '{}'",
      node4, ReadGuestU32(node4), PrintableGuestString(ReadGuestU32(node4), 96), nodeC,
      ReadGuestU32(nodeC), PrintableGuestString(ReadGuestU32(nodeC), 96), node3C,
      ReadGuestU32(node3C), PrintableGuestString(ReadGuestU32(node3C), 96), obj4,
      ReadGuestU32(obj4), PrintableGuestString(ReadGuestU32(obj4), 96), obj10,
      ReadGuestU32(obj10), PrintableGuestString(ReadGuestU32(obj10), 96), obj14,
      ReadGuestU32(obj14), PrintableGuestString(ReadGuestU32(obj14), 96), obj28,
      ReadGuestU32(obj28), PrintableGuestString(ReadGuestU32(obj28), 96));
  __imp__sub_82371E98(ctx, base);
}

REX_EXTERN(__imp__sub_82443F40);
REX_HOOK_RAW(sub_82443F40) {
  static std::atomic<uint32_t> s_tick{0};
  const uint32_t n = s_tick.fetch_add(1, std::memory_order_relaxed) + 1;
  // This loop runs millions of times per second; periodic logging here writes
  // megabytes per second from the guest thread and stalls the load. Keep only
  // the first-call samples. Also sample every 2M calls to catch a loop that
  // starts late in the boot.
  const bool sample = n <= 8 || (n % 20000000u) == 0;
  uint32_t obj = 0, state_ptr = 0, state = 0, disp = 0, lr = 0;
  if (sample) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    obj = static_cast<uint32_t>(ctx.r3.u64);
    lr = static_cast<uint32_t>(ctx.lr);
    state_ptr = (obj >= borderlands::hooks::kMinGuestAddress)
                    ? ReadGuestU32(obj + 24)
                    : 0xFFFFFFFFu;
    state = (state_ptr >= borderlands::hooks::kMinGuestAddress &&
             state_ptr != 0xFFFFFFFFu)
                ? ReadGuestU32(state_ptr)
                : 0xFFFFFFFFu;
    const uint32_t k = (state >> 24) & 0xFFu;
    // Runtime jump table base 0x839AD398, indexed by the state byte.
    disp = ReadGuestU32(0x839AD398u + k * 4u);
    REXKRNL_INFO("[borderlands][streamtick] n={} tid={} lr={:08X} obj={:08X} ptr={:08X} "
                 "state={:08X} byte={} disp={:08X} f14={:08X} f10={:08X}",
                 n, tid, lr, obj, state_ptr, state, k, disp, ReadGuestU32(obj + 0x14),
                 ReadGuestU32(obj + 0x10));
  }
  // Async reads queue their completion as a user APC on the calling thread
  // (NtReadFile). If that thread is spinning here, the APC never runs. Deliver
  // any pending APCs once on the game thread. Gated for A/B.
  if (REXCVAR_GET(bl_async_apc_deliver)) {
    static std::atomic<bool> s_async_apc{false};
    auto* th_a = rex::system::XThread::GetCurrentThread();
    if (th_a && th_a->thread_id() == 6 && !s_async_apc.exchange(true)) {
      const uint32_t g = th_a->guest_object();
      const uint32_t flag = g ? ReadGuestU8(g + 0x8Au) : 0xFFFFFFFFu;
      REXKRNL_INFO("[borderlands][asyncapc] delivering tid=6 gobj={:08X} pending={}", g, flag);
      th_a->DeliverAPCs();
      REXKRNL_INFO("[borderlands][asyncapc] delivered tid=6 pending_after={}",
                   g ? ReadGuestU8(g + 0x8Au) : 0xFFFFFFFFu);
      return;
    }
  }
  // The queued movie-stop APC cannot run: the game thread is already spinning
  // here instead of waiting alertably. Deliver it from this thread while it is
  // in a known-good context, then let the loop re-read the frame. Gated for A/B.
  if (rex::kernel::xboxkrnl::BinkStopApcPending() &&
      REXCVAR_GET(bl_movie_stop_apc_deliver)) {
    auto* th = rex::system::XThread::GetCurrentThread();
    if (th && th->thread_id() == 6 && !g_stop_apc_delivered.exchange(true)) {
      REXKRNL_INFO("[borderlands][stopapc] delivering on tid=6 obj={:08X} ptr={:08X}",
                   static_cast<uint32_t>(ctx.r3.u64),
                   ReadGuestU32(static_cast<uint32_t>(ctx.r3.u64) + 24));
      g_movie_stuck_frame.store(static_cast<uint32_t>(ctx.r3.u64));
      th->DeliverAPCs();
      const uint32_t after_ptr = ReadGuestU32(static_cast<uint32_t>(ctx.r3.u64) + 24);
      REXKRNL_INFO("[borderlands][stopapc] delivered after ptr={:08X} byte={}",
                   after_ptr, ReadGuestU32(after_ptr) >> 24);
      return;
    }
  }
  // The movie-stop APC has been delivered but this frame still sits on the
  // latent-callback wait (0x16). The sender would advance the cursor past it;
  // do the same here, once per wait, so the internal sub_82445530 loop is not
  // stuck. Gated for A/B.
  if (g_stop_apc_delivered.load() && g_movie_stuck_frame.load() ==
          static_cast<uint32_t>(ctx.r3.u64) &&
      REXCVAR_GET(bl_movie_f1_wait_skip)) {
    const uint32_t adv_ptr = ReadGuestU32(static_cast<uint32_t>(ctx.r3.u64) + 24);
    if ((ReadGuestU32(adv_ptr) >> 24) == 0x16u) {
      static std::atomic<uint32_t> s_adv{0};
      const uint32_t a = s_adv.fetch_add(1, std::memory_order_relaxed) + 1;
      const bool ok = WriteGuestU32(static_cast<uint32_t>(ctx.r3.u64) + 24, adv_ptr + 1);
      if (a <= 8) {
        auto* th_a = rex::system::XThread::GetCurrentThread();
        REXKRNL_INFO("[borderlands][f1adv] n={} tid={} obj={:08X} ptr={:08X} -> {:08X} ok={}",
                     a, th_a ? th_a->thread_id() : 0, static_cast<uint32_t>(ctx.r3.u64), adv_ptr,
                     adv_ptr + 1, ok);
      }
      return;
    }
  }
  __imp__sub_82443F40(ctx, base);
  if (sample) {
    const uint32_t after_ptr = ReadGuestU32(obj + 24);
    const uint32_t after = (after_ptr >= borderlands::hooks::kMinGuestAddress)
                               ? ReadGuestU32(after_ptr)
                               : 0xFFFFFFFFu;
    REXKRNL_INFO("[borderlands][streamtick] after n={} lr={:08X} ptr={:08X} state={:08X} "
                 "byte={}",
                 n, lr, after_ptr, after, after >> 24);
  }
}

// The movie-stop teardown waits in sub_824D8A68 for a pending-task counter
// (`*r3`) that only the (now exited) Bink workers decrement. With the forced
// EOS those tasks are dead, so clear the counter and skip the wait.
REX_EXTERN(__imp__sub_824D8A68);
REX_HOOK_RAW(sub_824D8A68) {
  const uint32_t counter_ptr = static_cast<uint32_t>(ctx.r3.u64);
  const uint32_t pending = ReadGuestU32(counter_ptr);
  static std::atomic<uint32_t> s_wait{0};
  const uint32_t n = s_wait.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 16) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    REXKRNL_INFO("[borderlands][stopwait] n={} tid={} counter={:08X} pending={}", n, tid,
                 counter_ptr, pending);
  }
  // The movie wait loop also calls this helper every iteration. If the stop
  // APC was queued from the (separate) movie thread, deliver it here on the
  // game thread; the pump hook is only on the other post-movie path.
  if (rex::kernel::xboxkrnl::BinkStopApcPending() &&
      REXCVAR_GET(bl_movie_stop_apc_deliver)) {
    auto* th = rex::system::XThread::GetCurrentThread();
    if (th && th->thread_id() == 6 && !g_stop_apc_delivered.exchange(true)) {
      REXKRNL_INFO("[borderlands][stopapc] delivering from stopwait tid=6 counter={:08X}",
                   counter_ptr);
      th->DeliverAPCs();
      REXKRNL_INFO("[borderlands][stopapc] delivered from stopwait");
    }
  }
  if (pending != 0 && rex::kernel::xboxkrnl::BinkStopApcPending() &&
      REXCVAR_GET(bl_movie_stop_force_pending_done)) {
    static std::atomic<uint32_t> s_force{0};
    const uint32_t f = s_force.fetch_add(1, std::memory_order_relaxed) + 1;
    const bool ok = WriteGuestU32(counter_ptr, 0);
    if (f <= 8) {
      REXKRNL_INFO("[borderlands][stopwait] force n={} pending {} -> 0 ok={}", n, pending, ok);
    }
    return;
  }
  __imp__sub_824D8A68(ctx, base);
}

// The engine's movie-wait loop (sub_82584EF0) blocks the game thread after the
// forced EOS; its internal loop condition never clears. Bypass the entry once
// the movie-stop APC is pending: the movie is already torn down, so the wait
// has nothing left to do.
REX_EXTERN(__imp__sub_82584EF0);
REX_HOOK_RAW(sub_82584EF0) {
  static std::atomic<uint32_t> s_mw{0};
  const uint32_t n = s_mw.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    REXKRNL_INFO("[borderlands][moviewait] n={} tid={} lr={:08X} this={:08X} f1={} pending={}",
                 n, tid, static_cast<uint32_t>(ctx.lr), static_cast<uint32_t>(ctx.r3.u64),
                 ctx.f1.f64, rex::kernel::xboxkrnl::BinkStopApcPending() ? 1 : 0);
  }
  if (REXCVAR_GET(bl_movie_wait_bypass) &&
      rex::kernel::xboxkrnl::BinkStopApcPending()) {
    if (n <= 4) {
      REXKRNL_INFO("[borderlands][moviewait] n={} bypassed", n);
    }
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_82584EF0(ctx, base);
}

// The post-movie F1 consumer (sub_82445530) spins on a latent-callback wait
// (opcode 0x16) whose sender died with the forced movie end. When it is called
// from the frame tick (lr 0x824454C4) after the stop APC was delivered, skip
// the call instead of letting the game thread block on the dead callback.
REX_EXTERN(__imp__sub_82445530);
REX_HOOK_RAW(sub_82445530) {
  const uint32_t frame = static_cast<uint32_t>(ctx.r4.u64);
  const uint32_t code = ReadGuestU32(frame + 24);
  const uint32_t op = ReadGuestU8(code);
  static std::atomic<uint32_t> s_entry{0};
  const uint32_t e = s_entry.fetch_add(1, std::memory_order_relaxed) + 1;
  if (e <= 8) {
    auto* th = rex::system::XThread::GetCurrentThread();
    const uint32_t tid = th ? th->thread_id() : 0;
    REXKRNL_INFO("[borderlands][f1entry] n={} tid={} lr={:08X} frame={:08X} ptr={:08X} byte={}",
                 e, tid, static_cast<uint32_t>(ctx.lr), frame, code, op);
  }
  if (g_stop_apc_delivered.load() && frame != 0 && frame == g_movie_stuck_frame.load() &&
      op == 0x16u && REXCVAR_GET(bl_movie_f1_wait_skip)) {
    static std::atomic<uint32_t> s_skip{0};
    const uint32_t n = s_skip.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 8 || n % 500 == 0) {
      auto* th = rex::system::XThread::GetCurrentThread();
      const uint32_t tid = th ? th->thread_id() : 0;
      REXKRNL_INFO("[borderlands][f1skip] n={} tid={} lr={:08X} frame={:08X} ptr={:08X} byte=16",
                   n, tid, static_cast<uint32_t>(ctx.lr), frame, code);
    }
    return;
  }
  __imp__sub_82445530(ctx, base);
}

REX_EXTERN(__imp__sub_824D84B8);
REX_HOOK_RAW(sub_824D84B8) {
  static std::atomic<uint32_t> s_stopcall{0};
  const uint32_t n = s_stopcall.fetch_add(1, std::memory_order_relaxed) + 1;
  auto* th = rex::system::XThread::GetCurrentThread();
  const uint32_t tid = th ? th->thread_id() : 0;
  WriteGuestU32(0x8397CB78u, 0x8BADF00Du);
  if (n <= 8) {
    REXKRNL_INFO("[borderlands][sentinel] producer slot armed at movie entry tid={}", tid);
  }
  __imp__sub_824D84B8(ctx, base);
  // At boot the startup movie's stop object is null; calling stop there hangs
  // inside sub_824D8E20. Only run the teardown for a real movie player object.
  const uint32_t stop_obj = ReadGuestU32(0x83A0971Cu);
  // The guest stop object can be cleared by the movie thread before this hook
  // runs (race). For MegaIntro, identified by its size field, queue the stop
  // even when the global is already zero; the routine only reads globals.
  if ((stop_obj == 0 || stop_obj == 0xFFFFFFFFu) &&
      !rex::kernel::xboxkrnl::BinkIsMegaIntroMovie()) {
    if (n <= 8) {
      REXKRNL_INFO("[borderlands][stopcall] n={} tid={} skip: no stop object", n, tid);
    }
    return;
  }
  // The diagnostic nudge clears 0x83A096F0 to let the clock loop exit; restore
  // it so sub_824D85F8 takes the full teardown path instead of early-returning.
  const uint32_t flag_after_clock = ReadGuestU32(0x83A096F0u);
  if (flag_after_clock == 0) {
    const bool restored = WriteGuestU32(0x83A096F0u, 1);
    if (n <= 8) {
      REXKRNL_INFO("[borderlands][stopcall] n={} tid={} restore flag 0->1 ok={}", n, tid,
                   restored);
    }
  }
  if (n <= 8) {
    REXKRNL_INFO("[borderlands][stopcall] n={} tid={} queue game-thread APC flag={} obj={:08X}", n,
                 tid, ReadGuestU32(0x83A096F0u), stop_obj);
  }
  rex::kernel::xboxkrnl::BinkQueueStopApc();
  if (n <= 8) {
    REXKRNL_INFO("[borderlands][stopcall] n={} tid={} APC queued flag={}", n, tid,
                 ReadGuestU32(0x83A096F0u));
  }
}

// EXPERIMENT 2026-11-20: partial 0x82A29D08. The generated body also advances
// [FFrame+0x18] by 1; the partial path applies only the result write. The
// full-body A/B (bl_a29d08_full) calls the generated function; it is paired
// with the 0x82382D78 dispatcher registration for the post-wait path.
REX_EXTERN(__imp__sub_82A29D08);
REX_HOOK_RAW(sub_82A29D08) {
  const uint32_t obj = static_cast<uint32_t>(ctx.r3.u64);
  const uint32_t frame = static_cast<uint32_t>(ctx.r4.u64);
  const uint32_t out = static_cast<uint32_t>(ctx.r5.u64);
  if (REXCVAR_GET(bl_a29d08_full)) {
    static std::atomic<uint32_t> s_full{0};
    const uint32_t nf = s_full.fetch_add(1, std::memory_order_relaxed) + 1;
    if (nf <= 8) {
      REXKRNL_INFO("[borderlands][a29d08] full n={} obj={:08X} frame={:08X} out={:08X} code={:08X}",
                   nf, obj, frame, out, ReadGuestU32(frame + 0x18));
      LogUe3Names("a29d08-full", obj, frame);
    }
    __imp__sub_82A29D08(ctx, base);
    if (nf <= 8) {
      REXKRNL_INFO("[borderlands][a29d08] full after n={} code={:08X} outval={:08X}", nf,
                   ReadGuestU32(frame + 0x18), ReadGuestU32(out));
    }
    return;
  }
  const uint32_t field = ReadGuestU32(obj + 0x94);
  const bool ok = WriteGuestU32(out, field);
  static std::atomic<uint32_t> s_n{0};
  const uint32_t n = s_n.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 8) {
    REXKRNL_INFO(
        "[borderlands][a29d08] partial n={} obj={:08X} frame={:08X} out={:08X} field={:08X} "
        "code={:08X} ok={}",
        n, obj, frame, out, field, ReadGuestU32(frame + 0x18), ok ? 1 : 0);
    LogUe3Names("a29d08-partial", obj, frame);
  }
}

// TEMP A/B: first-level opcode 0x04 is a prefix; 0x82382D78 consumes the
// sub-opcode byte and dispatches it through the table at 0x839B0F98. Log the
// pair so the registered dispatcher's target is visible.
REX_EXTERN(__imp__sub_82382D78);
REX_HOOK_RAW(sub_82382D78) {
  static std::atomic<uint32_t> s_d78{0};
  const uint32_t n = s_d78.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 8) {
    const uint32_t frame = static_cast<uint32_t>(ctx.r4.u64);
    const uint32_t code = ReadGuestU32(frame + 0x18);
    const uint32_t sub = ReadGuestU8(code);
    const uint32_t handler = ReadGuestU32(0x839B0F98u + sub * 4u);
    auto* th = rex::system::XThread::GetCurrentThread();
    REXKRNL_INFO("[borderlands][d78] n={} tid={} frame={:08X} code={:08X} sub={} handler={:08X}",
                 n, th ? th->thread_id() : 0, frame, code, sub, handler);
    LogUe3Names("d78", static_cast<uint32_t>(ctx.r3.u64), frame);
  }
  __imp__sub_82382D78(ctx, base);
}
