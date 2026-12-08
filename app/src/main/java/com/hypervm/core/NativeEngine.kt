package com.hypervm.core

import android.view.Surface
import java.io.File

object NativeEngine {
    @Volatile
    var isLoaded: Boolean = false
        private set

    @Volatile
    var loadError: String? = null
        private set

    init {
        try {
            System.loadLibrary("hypervm_engine")
            isLoaded = true
        } catch (t: Throwable) {
            isLoaded = false
            loadError = t.message ?: t.javaClass.simpleName
        }
    }

    private external fun jniCheckRoot(): Boolean

    fun nativeCheckRoot(): Boolean {
        if (isLoaded) {
            return runCatching { jniCheckRoot() }.getOrElse { checkRootFallback() }
        }
        return checkRootFallback()
    }

    private fun checkRootFallback(): Boolean {
        val paths = arrayOf(
            "/system/bin/su",
            "/system/xbin/su",
            "/sbin/su",
            "/debug_ramdisk/su",
            "/data/adb/magisk/magisk64"
        )
        return paths.any { runCatching { File(it).canExecute() }.getOrDefault(false) }
    }

    fun nativeStartVm(
        vmId: String,
        rootfsPath: String,
        logsDir: String,
        nativeLibDir: String,
        cpuCores: Int,
        ramMb: Int,
        antiLagSwap: Boolean,
        width: Int,
        height: Int,
        fps: Int,
        rootEnabled: Boolean,
        spoofModel: String,
        shareWifi: Boolean,
        shareCam: Boolean,
        shareMic: Boolean,
        shareGps: Boolean,
        shareClip: Boolean
    ): Boolean {
        if (!isLoaded) return false
        return runCatching {
            jniStartVm(
                vmId, rootfsPath, logsDir, nativeLibDir, cpuCores, ramMb, antiLagSwap,
                width, height, fps, rootEnabled, spoofModel,
                shareWifi, shareCam, shareMic, shareGps, shareClip
            )
        }.getOrDefault(false)
    }

    fun nativeStopVm(): Boolean = if (isLoaded) runCatching { jniStopVm() }.getOrDefault(true) else true

    fun nativeAttachSurface(surface: Surface) {
        if (isLoaded) runCatching { jniAttachSurface(surface) }
    }

    fun nativeDetachSurface() {
        if (isLoaded) runCatching { jniDetachSurface() }
    }

    fun nativeSendTouch(action: Int, pointerId: Int, x: Int, y: Int, pressure: Int) {
        if (isLoaded) runCatching { jniSendTouch(action, pointerId, x, y, pressure) }
    }

    fun nativeSendKey(linuxKeyCode: Int, pressed: Boolean) {
        if (isLoaded) runCatching { jniSendKey(linuxKeyCode, pressed) }
    }

    fun nativeSetRootEnabled(enabled: Boolean): Boolean =
        if (isLoaded) runCatching { jniSetRootEnabled(enabled) }.getOrDefault(false) else false

    fun nativePushFile(hostFile: String, guestRelDest: String): Boolean =
        if (isLoaded) runCatching { jniPushFile(hostFile, guestRelDest) }.getOrDefault(false) else false

    fun nativeInstallApk(hostApkPath: String): Boolean =
        if (isLoaded) runCatching { jniInstallApk(hostApkPath) }.getOrDefault(false) else false

    fun nativeCaptureScreenshot(outPpmPath: String): Boolean =
        if (isLoaded) runCatching { jniCaptureScreenshot(outPpmPath) }.getOrDefault(false) else false

    fun nativeGetStats(): LongArray =
        if (isLoaded) runCatching { jniGetStats() }.getOrElse { longArrayOf(0, -1, 0, 0, 0) }
        else longArrayOf(0, -1, 0, 0, 0)

    fun nativeGetBootLogPath(): String =
        if (isLoaded) runCatching { jniGetBootLogPath() }.getOrDefault("") else ""

    fun nativeReadBootLog(): String =
        if (isLoaded) runCatching { jniReadBootLog() }.getOrElse { "Native engine load failed: $loadError" }
        else "Native engine load failed: $loadError"

    private external fun jniStartVm(
        vmId: String,
        rootfsPath: String,
        logsDir: String,
        nativeLibDir: String,
        cpuCores: Int,
        ramMb: Int,
        antiLagSwap: Boolean,
        width: Int,
        height: Int,
        fps: Int,
        rootEnabled: Boolean,
        spoofModel: String,
        shareWifi: Boolean,
        shareCam: Boolean,
        shareMic: Boolean,
        shareGps: Boolean,
        shareClip: Boolean
    ): Boolean

    private external fun jniStopVm(): Boolean
    private external fun jniAttachSurface(surface: Surface)
    private external fun jniDetachSurface()
    private external fun jniSendTouch(action: Int, pointerId: Int, x: Int, y: Int, pressure: Int)
    private external fun jniSendKey(linuxKeyCode: Int, pressed: Boolean)
    private external fun jniSetRootEnabled(enabled: Boolean): Boolean
    private external fun jniPushFile(hostFile: String, guestRelDest: String): Boolean
    private external fun jniInstallApk(hostApkPath: String): Boolean
    private external fun jniCaptureScreenshot(outPpmPath: String): Boolean
    private external fun jniGetStats(): LongArray
    private external fun jniGetBootLogPath(): String
    private external fun jniReadBootLog(): String
}
