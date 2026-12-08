#include <android/native_window_jni.h>
#include <jni.h>
#include <memory>
#include <string>

#include "vm_engine.h"

namespace {

std::unique_ptr<hypervm::VmEngine> g_engine;

hypervm::VmEngine& Engine() {
    if (!g_engine) {
        g_engine = std::make_unique<hypervm::VmEngine>();
    }
    return *g_engine;
}

std::string JStringToStd(JNIEnv* env, jstring jstr) {
    if (!jstr) return "";
    const char* chars = env->GetStringUTFChars(jstr, nullptr);
    std::string out(chars ? chars : "");
    if (chars) env->ReleaseStringUTFChars(jstr, chars);
    return out;
}

} // namespace

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_hypervm_core_NativeEngine_jniCheckRoot(JNIEnv*, jobject) {
    return Engine().CheckHostRoot() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_hypervm_core_NativeEngine_jniStartVm(
    JNIEnv* env, jobject,
    jstring vmId, jstring rootfsPath, jstring logsDir, jstring nativeLibDir,
    jint cpuCores, jint ramMb, jboolean antiLagSwap,
    jint width, jint height, jint fps,
    jboolean rootEnabled, jstring spoofModel,
    jboolean shareWifi, jboolean shareCam, jboolean shareMic, jboolean shareGps, jboolean shareClip
) {
    hypervm::VmLaunchConfig cfg;
    cfg.vm_id = JStringToStd(env, vmId);
    cfg.rootfs_path = JStringToStd(env, rootfsPath);
    cfg.logs_dir = JStringToStd(env, logsDir);
    cfg.native_lib_dir = JStringToStd(env, nativeLibDir);
    cfg.cpu_cores = static_cast<uint32_t>(cpuCores);
    cfg.ram_mb = static_cast<uint32_t>(ramMb);
    cfg.anti_lag_swap = (antiLagSwap == JNI_TRUE);
    cfg.width = static_cast<uint32_t>(width);
    cfg.height = static_cast<uint32_t>(height);
    cfg.fps = static_cast<uint32_t>(fps);
    cfg.root_enabled = (rootEnabled == JNI_TRUE);
    cfg.spoof_model = JStringToStd(env, spoofModel);
    cfg.share_wifi = (shareWifi == JNI_TRUE);
    cfg.share_camera = (shareCam == JNI_TRUE);
    cfg.share_mic = (shareMic == JNI_TRUE);
    cfg.share_gps = (shareGps == JNI_TRUE);
    cfg.share_clipboard = (shareClip == JNI_TRUE);

    return Engine().StartVm(cfg) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_hypervm_core_NativeEngine_jniStopVm(JNIEnv*, jobject) {
    return Engine().StopVm() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_hypervm_core_NativeEngine_jniAttachSurface(JNIEnv* env, jobject, jobject surface) {
    if (surface != nullptr) {
        ANativeWindow* win = ANativeWindow_fromSurface(env, surface);
        Engine().Graphics().AttachWindow(win);
        if (win) ANativeWindow_release(win);
    }
}

JNIEXPORT void JNICALL
Java_com_hypervm_core_NativeEngine_jniDetachSurface(JNIEnv*, jobject) {
    Engine().Graphics().DetachWindow();
}

JNIEXPORT void JNICALL
Java_com_hypervm_core_NativeEngine_jniSendTouch(
    JNIEnv*, jobject, jint action, jint pointerId, jint x, jint y, jint pressure
) {
    Engine().Input().SendTouch(
        static_cast<hypervm::TouchAction>(action), pointerId, x, y, pressure
    );
}

JNIEXPORT void JNICALL
Java_com_hypervm_core_NativeEngine_jniSendKey(
    JNIEnv*, jobject, jint linuxKeyCode, jboolean pressed
) {
    Engine().Input().SendKey(linuxKeyCode, pressed == JNI_TRUE);
}

JNIEXPORT jboolean JNICALL
Java_com_hypervm_core_NativeEngine_jniSetRootEnabled(JNIEnv*, jobject, jboolean enabled) {
    return Engine().SetGuestRootEnabled(enabled == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_hypervm_core_NativeEngine_jniPushFile(
    JNIEnv* env, jobject, jstring hostFile, jstring guestRelDest
) {
    return Engine().PushFileToGuest(
        JStringToStd(env, hostFile), JStringToStd(env, guestRelDest)
    ) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_hypervm_core_NativeEngine_jniInstallApk(JNIEnv* env, jobject, jstring hostApkPath) {
    return Engine().InstallApkInGuest(JStringToStd(env, hostApkPath)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_hypervm_core_NativeEngine_jniCaptureScreenshot(
    JNIEnv* env, jobject, jstring outPpmPath
) {
    uint32_t w = 0, h = 0;
    return Engine().CaptureScreenshot(JStringToStd(env, outPpmPath), &w, &h) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jlongArray JNICALL
Java_com_hypervm_core_NativeEngine_jniGetStats(JNIEnv* env, jobject) {
    const auto st = Engine().GetStats();
    jlong values[5] = {
        st.running ? 1L : 0L,
        static_cast<jlong>(st.container_pid),
        static_cast<jlong>(st.frame_seq),
        static_cast<jlong>(st.uptime_sec),
        st.unexpected_exit ? 1L : 0L
    };
    jlongArray arr = env->NewLongArray(5);
    if (arr != nullptr) {
        env->SetLongArrayRegion(arr, 0, 5, values);
    }
    return arr;
}

JNIEXPORT jstring JNICALL
Java_com_hypervm_core_NativeEngine_jniGetBootLogPath(JNIEnv* env, jobject) {
    return env->NewStringUTF(Engine().GetLatestLogPath().c_str());
}

JNIEXPORT jstring JNICALL
Java_com_hypervm_core_NativeEngine_jniReadBootLog(JNIEnv* env, jobject) {
    return env->NewStringUTF(Engine().ReadLatestLogTail().c_str());
}

} // extern "C"
