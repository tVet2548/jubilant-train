package com.hypervm

import android.app.Application
import com.hypervm.core.StorageManager
import java.io.File
import java.io.PrintWriter
import java.io.StringWriter
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

class HyperVmApp : Application() {
    override fun onCreate() {
        super.onCreate()
        val logsDir = StorageManager(this).getLogsDirectory()
        val prevHandler = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, throwable ->
            runCatching {
                val sw = StringWriter()
                throwable.printStackTrace(PrintWriter(sw))
                val ts = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date())
                val report = "[$ts] Uncaught exception on thread ${thread.name}:\n$sw\n"
                File(logsDir, "app_crash_latest.log").writeText(report)
            }
            prevHandler?.uncaughtException(thread, throwable)
        }
    }
}
