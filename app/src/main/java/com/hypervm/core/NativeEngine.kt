package com.hypervm.core

import android.view.Surface

object NativeEngine {
    init {
        System.loadLibrary("hypervm_engine")
    }

    external fun nativeCheckRoot(): Boolean

    external fun nativeStartVm(
        vmId: String,
        rootfsPath: String,
        nativeLibDir: String,
        cpuCores: Int,
        ramMb: Int,
        antiLagSwap: Boolean,
        width: Int,
        height: Int,
        fps: Int,
        rootEnabled: Boolean,
        spoofModel: String,
        shareCam: Boolean,
        shareMic: Boolean,
        shareGps: Boolean,
        shareClip: Boolean
    ): Boolean

    external fun nativeStopVm(): Boolean

    external fun nativeAttachSurface(surface: Surface)

    external fun nativeDetachSurface()

    external fun nativeSendTouch(
        action: Int,
        pointerId: Int,
        x: Int,
        y: Int,
        pressure: Int
    )

    external fun nativeSendKey(linuxKeyCode: Int, pressed: Boolean)

    external fun nativeSetRootEnabled(enabled: Boolean): Boolean

    external fun nativePushFile(hostFile: String, guestRelDest: String): Boolean

    external fun nativeInstallApk(hostApkPath: String): Boolean

    external fun nativeCaptureScreenshot(outPpmPath: String): Boolean

    /** Returns [running(0/1), pid, frameSeq, uptimeSec, unexpectedExit(0/1)] */
    external fun nativeGetStats(): LongArray

    external fun nativeGetBootLogPath(): String

    external fun nativeReadBootLog(): String
}
