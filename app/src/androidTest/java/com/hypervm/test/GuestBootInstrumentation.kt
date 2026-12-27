package com.hypervm.test

import android.app.Activity
import android.app.Instrumentation
import android.net.Uri
import android.os.Bundle
import android.os.SystemClock
import com.hypervm.core.NativeEngine
import com.hypervm.core.RomExtractor
import com.hypervm.core.StorageManager
import java.io.File

/** Runs the production loader in the unprivileged app process on a disposable CI device. */
class GuestBootInstrumentation : Instrumentation() {
    private var shareInternet = true
    private var romName = "ci-system.img.xz"
    private var bootTimeoutSeconds = 180L

    override fun onCreate(arguments: Bundle) {
        super.onCreate(arguments)
        shareInternet = arguments.getString("shareInternet") != "false"
        romName = arguments.getString("rom") ?: romName
        bootTimeoutSeconds = arguments.getString("bootTimeoutSeconds")?.toLongOrNull()
            ?.coerceIn(60L, 600L) ?: bootTimeoutSeconds
        start()
    }

    override fun onStart() {
        super.onStart()
        val context = targetContext
        val storage = StorageManager(context)
        val reportDir = File(context.filesDir, "guest-boot-report").apply { mkdirs() }
        val frames = storage.getScreenshotsDirectory().canonicalFile
        val results = Bundle()
        var complete = false
        try {
            check(romName in setOf("ci-system.img", "ci-system.img.gz", "ci-system.img.xz")) {
                "Unsupported staged test ROM name"
            }
            val source = File(context.filesDir, romName)
            check(source.isFile) { "No GSI was staged by the runner" }
            val id = "vm_ci_guest"
            val root = storage.getVmDirectory(id)
            sendStatus(0, Bundle().apply { putString("stream", "\nImporting $romName\n") })
            RomExtractor.extractFromUri(context, Uri.fromFile(source), root) {}
            sendStatus(0, Bundle().apply { putString("stream", "\nStarting HyperVM guest\n") })
            check(NativeEngine.nativeStartVm(
                id, root.absolutePath, storage.getLogsDirectory().absolutePath,
                context.applicationInfo.nativeLibraryDir, 2, 2048, 720, 1440, 30,
                "HyperVM", shareInternet, false, false, false, false
            )) { "HyperVM rejected the VM launch" }

            val start = SystemClock.elapsedRealtime()
            var lastSeq = 0L
            var nextCapture = start
            var animationCaptured = false
            var afterBoot = 0L
            var bootSeq = 0L
            while (SystemClock.elapsedRealtime() - start < bootTimeoutSeconds * 1000L) {
                val stats = NativeEngine.nativeGetStats()
                val now = SystemClock.elapsedRealtime()
                val log = NativeEngine.nativeReadBootLog()
                if (afterBoot == 0L && log.contains("[GUEST] Android reported sys.boot_completed=1")) {
                    afterBoot = now
                    bootSeq = stats[2]
                }
                val animation = afterBoot == 0L && log.contains("[GUEST] Boot animation started")
                val name = when {
                    afterBoot > 0 && now - afterBoot >= 3_000L && stats[2] > bootSeq &&
                        (log.contains("[GUEST] Connectivity report end") || now - afterBoot >= 8_000L) ->
                        "after-boot.png"
                    stats[0] != 1L -> "last-before-exit.png"
                    animation && !animationCaptured -> "boot-animation.png"
                    now >= nextCapture -> "frame-${(now - start) / 1000}.png"
                    else -> null
                }
                if (name != null && stats[2] > 0 && (stats[2] != lastSeq || !name.startsWith("frame-"))) {
                    val frame = File(frames, "ci-$name")
                    if (NativeEngine.nativeCaptureScreenshot(frame.absolutePath)) {
                        frame.copyTo(File(reportDir, name), overwrite = true)
                        frame.delete()
                        lastSeq = stats[2]
                        nextCapture = now + 5_000L
                        if (name == "boot-animation.png") animationCaptured = true
                        if (name == "after-boot.png" && stats[0] == 1L) {
                            complete = true
                            break
                        }
                    }
                }
                if (stats[0] != 1L) error("Guest supervisor exited before Android boot finished")
                Thread.sleep(250L)
            }
            check(complete) { "Guest did not report boot completion and publish a frame within $bootTimeoutSeconds seconds" }
            results.putString("stream", "\nHYPERVM_GUEST_BOOT_OK\n")
        } catch (failure: Exception) {
            results.putString("stream", "\nHYPERVM_GUEST_BOOT_FAILED: ${failure.message}\n")
        } finally {
            val lastFrame = File(frames, "ci-final.png")
            if (!complete && NativeEngine.nativeCaptureScreenshot(lastFrame.absolutePath)) {
                lastFrame.copyTo(File(reportDir, "last-frame.png"), overwrite = true)
                lastFrame.delete()
            }
            File(reportDir, "guest.log").writeText(NativeEngine.nativeReadBootLog())
            NativeEngine.nativeStopVm()
            finish(if (complete) Activity.RESULT_OK else Activity.RESULT_CANCELED, results)
        }
    }
}
