// Touch gamepad JNI bridges -> rex_sdl_set_touch_gamepad_state() (SDK touch
// device, user 0). Taps/keyevents never reach guest XamInput without physical
// pads.
//
//   * TouchControlsView::nativeSetTouchState -- full Xbox 360 pad (both sticks,
//     LT/RT, LB/RB, D-pad, A/B/X/Y, Back/Start) from the touch overlay, with
//     per-pointer tracking in TouchControlsView.java.
//   * BorderlandsActivity::rex_sdl_set_touch_gamepad_state -- legacy A/START
//     path used by key events and tools/title_watch.py; the activity merges it
//     into TouchControlsView.setExternalButtons() so the two paths do not
//     overwrite each other.
//
// Java call order is the SDK order: buttons, left_x, left_y, right_x,
// right_y, left_trigger, right_trigger.
//
// Button bits are XInput (X_INPUT_GAMEPAD_*): D-pad 0x0001..0x0008, START
// 0x0010, BACK 0x0020, L3 0x0040, R3 0x0080, LB 0x0100, RB 0x0200, A 0x1000,
// B 0x2000, X 0x4000, Y 0x8000. Sticks are -32768..32767, triggers 0..255.
#include <chrono>
#include <cstdint>
#include <jni.h>
#include <mutex>
#include <unistd.h>
#include <rex/core/performance_baseline.h>
#include <rex/input/sdl/sdl_input_driver.h>
#include <rex/logging.h>
#include "borderlands_cvars.h"

// bl_touch_input_log (default off): log every touch pad state change of both
// JNI paths as one full snapshot, with t_ms measured from the first logged
// state, so a session can be replayed deterministically on the device through
// the mnk_mode keybinds (tools/touch_log_to_adb.py). Identical states are
// dropped, so the log only carries transitions.
namespace {

struct TouchPadSnapshot {
  uint16_t buttons = 0;
  int16_t lx = 0, ly = 0, rx = 0, ry = 0;
  uint8_t lt = 0, rt = 0;
  bool operator==(const TouchPadSnapshot&) const = default;
};

std::mutex g_touch_log_mutex;
bool g_touch_log_active = false;
TouchPadSnapshot g_prev_touch{};
std::chrono::steady_clock::time_point g_touch_t0{};

void SetTouchPad(jint buttons, jint left_x, jint left_y, jint right_x, jint right_y,
                 jint left_trigger, jint right_trigger) {
  rex::core::GetPerformanceBaseline().NoteInput();
  const auto btn = static_cast<uint16_t>(buttons);
  const auto lx = static_cast<int16_t>(left_x);
  const auto ly = static_cast<int16_t>(left_y);
  const auto rx = static_cast<int16_t>(right_x);
  const auto ry = static_cast<int16_t>(right_y);
  const auto lt = static_cast<uint8_t>(left_trigger);
  const auto rt = static_cast<uint8_t>(right_trigger);

  rex_sdl_set_touch_gamepad_state(btn, lx, ly, rx, ry, lt, rt);

  if (REXCVAR_GET(bl_touch_input_log)) {
    std::lock_guard<std::mutex> lock(g_touch_log_mutex);
    const TouchPadSnapshot cur{btn, lx, ly, rx, ry, lt, rt};
    const auto now = std::chrono::steady_clock::now();
    if (!g_touch_log_active) {
      g_touch_log_active = true;
      g_touch_t0 = now;
      g_prev_touch = cur;
      REXKRNL_INFO("[borderlands][touch] t_ms=0 btn={:04X} lx={} ly={} rx={} ry={} lt={} rt={}",
                   btn, lx, ly, rx, ry, lt, rt);
    } else if (!(cur == g_prev_touch)) {
      g_prev_touch = cur;
      const auto t_ms =
          std::chrono::duration_cast<std::chrono::milliseconds>(now - g_touch_t0).count();
      REXKRNL_INFO("[borderlands][touch] t_ms={} btn={:04X} lx={} ly={} rx={} ry={} lt={} rt={}",
                   t_ms, btn, lx, ly, rx, ry, lt, rt);
    }
  } else if (g_touch_log_active) {
    std::lock_guard<std::mutex> lock(g_touch_log_mutex);
    g_touch_log_active = false;
  }
}

}  // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_borderlands_recomp_TouchControlsView_nativeSetTouchState(JNIEnv* env, jclass clazz,
                                                                   jint buttons, jint left_x,
                                                                   jint left_y, jint right_x,
                                                                   jint right_y, jint left_trigger,
                                                                   jint right_trigger) {
  (void)env;
  (void)clazz;
  SetTouchPad(buttons, left_x, left_y, right_x, right_y, left_trigger, right_trigger);
}

extern "C" JNIEXPORT void JNICALL
Java_com_borderlands_recomp_BorderlandsActivity_rex_1sdl_1set_1touch_1gamepad_1state(
    JNIEnv* env, jclass clazz, jshort buttons, jshort left_x, jshort left_y, jshort right_x,
    jshort right_y, jbyte left_trigger, jbyte right_trigger) {
  (void)env;
  (void)clazz;
  SetTouchPad(buttons, left_x, left_y, right_x, right_y, left_trigger, right_trigger);
}

extern "C" JNIEXPORT void JNICALL
Java_com_borderlands_recomp_BorderlandsActivity_pgoChdir(JNIEnv* env, jclass clazz,
                                                         jstring path) {
  (void)clazz;
  const char* native_path = env->GetStringUTFChars(path, nullptr);
  if (native_path != nullptr) {
    ::chdir(native_path);
    env->ReleaseStringUTFChars(path, native_path);
  }
}

extern "C" JNIEXPORT void JNICALL
Java_com_borderlands_recomp_BorderlandsActivity_rex_1sdl_1note_1input_1event(
    JNIEnv* env, jclass clazz) {
  (void)env;
  (void)clazz;
  rex::core::GetPerformanceBaseline().NoteInput();
}
