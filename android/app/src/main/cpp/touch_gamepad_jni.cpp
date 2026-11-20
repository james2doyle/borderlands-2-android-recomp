// Touch gamepad JNI bridges -> rex_sdl_set_touch_gamepad_state() (SDK touch
// device, user 0). Taps/keyevents never reach guest XamInput without physical
// pads.
//
//   * TouchControlsView::nativeSetTouchState -- full Xbox 360 pad (sticks,
//     triggers, bumpers, D-pad, A/B/X/Y, Back/Start) from the touch overlay.
//   * BorderlandsActivity::rex_sdl_set_touch_gamepad_state -- legacy minimal
//     A/START buttons, kept working alongside the full pad.
#include <jni.h>
#include <rex/input/sdl/sdl_input_driver.h>

extern "C" JNIEXPORT void JNICALL
Java_com_borderlands_recomp_TouchControlsView_nativeSetTouchState(JNIEnv* env, jclass clazz,
                                                                   jint buttons, jint left_x,
                                                                   jint left_y, jint right_x,
                                                                   jint right_y, jint left_trigger,
                                                                   jint right_trigger) {
  (void)env;
  (void)clazz;
  rex_sdl_set_touch_gamepad_state(uint16_t(buttons), int16_t(left_x), int16_t(left_y), int16_t(right_x),
                                  int16_t(right_y), uint8_t(left_trigger), uint8_t(right_trigger));
}

extern "C" JNIEXPORT void JNICALL
Java_com_borderlands_recomp_BorderlandsActivity_rex_1sdl_1set_1touch_1gamepad_1state(
    JNIEnv* env, jclass clazz, jshort buttons, jshort lx, jshort ly, jshort rx, jshort ry,
    jbyte lt, jbyte rt) {
  (void)env;
  (void)clazz;
  rex_sdl_set_touch_gamepad_state(uint16_t(buttons), int16_t(lx), int16_t(ly), int16_t(rx),
                                  int16_t(ry), uint8_t(lt), uint8_t(rt));
}
