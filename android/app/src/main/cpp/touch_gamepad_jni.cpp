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
#include <cstdint>
#include <jni.h>
#include <rex/input/sdl/sdl_input_driver.h>

namespace {

void SetTouchPad(jint buttons, jint left_x, jint left_y, jint right_x, jint right_y,
                 jint left_trigger, jint right_trigger) {
  rex_sdl_set_touch_gamepad_state(
      static_cast<uint16_t>(buttons), static_cast<int16_t>(left_x), static_cast<int16_t>(left_y),
      static_cast<int16_t>(right_x), static_cast<int16_t>(right_y),
      static_cast<uint8_t>(left_trigger), static_cast<uint8_t>(right_trigger));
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
