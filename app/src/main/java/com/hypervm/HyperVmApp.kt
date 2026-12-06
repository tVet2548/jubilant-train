package com.hypervm

import android.app.Application
import android.os.Environment
import java.io.File
import java.io.PrintWriter
import java.io.StringWriter
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

class HyperVmApp : Application() {
    override fun onCreate() {
        super.onCreate()
        val prevHandler = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, throwable ->
            runCatching {
                val sw = StringWriter()
                throwable.printStackTrace(PrintWriter(sw))
                val ts = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date())
                val report = "[$ts] Uncaught exception on thread ${thread.name}:\n$sw\n"
                File(filesDir, "app_crash_latest.log").writeText(report)
                val extDir = File(
                    Environment.getExternalStorageDirectory(),
                    "HyperVM/logs"
                )
                if (extDir.exists() || extDir.mkdirs()) {
                    File(extDir, "app_crash_latest.log").writeText(report)
                }
            }
            prevHandler?.uncaughtException(thread, throwable)
        }
    }
}
