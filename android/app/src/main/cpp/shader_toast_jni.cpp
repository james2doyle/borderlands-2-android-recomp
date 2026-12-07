// Shader-progress Toast bridge: the SDK pipeline cache
// (pipeline_cache.cpp, InitializeShaderStorage) calls the weak extern "C"
// borderlands_android_show_toast() when startup shader translation /
// pipeline preload begins (and when it finishes, if it took long enough).
// This libmain.so implementation forwards to
// BorderlandsActivity.showShaderToast(), which posts the Toast to the UI
// thread.
//
// The activity is registered from BorderlandsActivity.onCreate() via
// rex_sdl_register_shader_toast_activity() and released from onDestroy().
// Every step is null/event checked: before registration, after teardown,
// with no JavaVM, or from a thread that cannot attach, the toast is
// silently dropped. Nothing here may crash or stall startup.
#include <jni.h>
#include <mutex>

namespace {

std::mutex g_toast_mutex;
JavaVM* g_toast_vm = nullptr;
jobject g_toast_activity = nullptr;  // global ref, guarded by g_toast_mutex
jmethodID g_show_toast_method = nullptr;

void ClearPendingException(JNIEnv* env) {
  if (env != nullptr && env->ExceptionCheck()) {
    env->ExceptionClear();
  }
}

}  // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_borderlands_recomp_BorderlandsActivity_rex_1sdl_1register_1shader_1toast_1activity(
    JNIEnv* env, jobject thiz) {
  if (env == nullptr || thiz == nullptr) {
    return;
  }
  JavaVM* vm = nullptr;
  if (env->GetJavaVM(&vm) != JNI_OK || vm == nullptr) {
    ClearPendingException(env);
    return;
  }
  jclass activity_class = env->GetObjectClass(thiz);
  if (activity_class == nullptr) {
    ClearPendingException(env);
    return;
  }
  const jmethodID show_toast =
      env->GetMethodID(activity_class, "showShaderToast", "(Ljava/lang/String;)V");
  env->DeleteLocalRef(activity_class);
  if (show_toast == nullptr) {
    ClearPendingException(env);
    return;
  }
  jobject activity = env->NewGlobalRef(thiz);
  if (activity == nullptr) {
    ClearPendingException(env);
    return;
  }

  std::lock_guard<std::mutex> lock(g_toast_mutex);
  if (g_toast_activity != nullptr) {
    env->DeleteGlobalRef(g_toast_activity);
  }
  g_toast_vm = vm;
  g_toast_activity = activity;
  g_show_toast_method = show_toast;
}

JNIEXPORT void JNICALL
Java_com_borderlands_recomp_BorderlandsActivity_rex_1sdl_1unregister_1shader_1toast_1activity(
    JNIEnv* env, jobject /*thiz*/) {
  if (env == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_toast_mutex);
  if (g_toast_activity != nullptr) {
    env->DeleteGlobalRef(g_toast_activity);
  }
  g_toast_vm = nullptr;
  g_toast_activity = nullptr;
  g_show_toast_method = nullptr;
}

// Called by the SDK pipeline cache (librexgpu-xenos.so) via its weak
// reference; exported so the already-loaded libmain.so satisfies it.
__attribute__((visibility("default"))) void borderlands_android_show_toast(const char* message) {
  if (message == nullptr || message[0] == '\0') {
    return;
  }
  // The mutex is held across the JNI call so unregister cannot delete the
  // global reference mid-call. The Java side only posts a runnable to the
  // UI thread and never calls back into native code, so this cannot wedge.
  std::lock_guard<std::mutex> lock(g_toast_mutex);
  if (g_toast_vm == nullptr || g_toast_activity == nullptr || g_show_toast_method == nullptr) {
    return;
  }

  JNIEnv* env = nullptr;
  bool attached = false;
  if (g_toast_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_4) != JNI_OK ||
      env == nullptr) {
    if (g_toast_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || env == nullptr) {
      return;
    }
    attached = true;
  }

  jstring java_message = env->NewStringUTF(message);
  if (java_message != nullptr) {
    env->CallVoidMethod(g_toast_activity, g_show_toast_method, java_message);
    env->DeleteLocalRef(java_message);
  }
  ClearPendingException(env);
  if (attached) {
    g_toast_vm->DetachCurrentThread();
  }
}

}  // extern "C"
