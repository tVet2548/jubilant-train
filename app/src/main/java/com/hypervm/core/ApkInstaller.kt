package com.hypervm.core

import android.content.Context
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.system.Os
import com.hypervm.model.VmInstance
import java.io.File
import java.io.FileOutputStream
import java.nio.file.Files

data class ApkInstallResult(
    val appLabel: String,
    val packageName: String,
    val installedLive: Boolean
)

/**
 * Safely stages an APK chosen inside HyperVM into `HyperVM/staging`, validates its Android
 * manifest strictly read-only, and installs it into the selected VM (immediately if the VM
 * is running, or queued into `/data/hypervm/apk_queue` for automatic `pm install` on next boot).
 * Never installs or modifies anything on the host phone!
 */
object ApkInstaller {

    @Suppress("DEPRECATION")
    fun installApkForVm(
        context: Context,
        vm: VmInstance,
        uri: Uri,
        isVmRunning: Boolean
    ): ApkInstallResult {
        val rawName = RomExtractor.resolveDisplayName(context, uri)
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .replace("..", "_")
            .ifBlank { "app_${System.currentTimeMillis()}.apk" }
        require(rawName.lowercase().endsWith(".apk")) {
            "Vui lòng chọn đúng file .apk để cài đặt vào máy ảo"
        }

        val storage = StorageManager(context)
        val rootfsDir = File(vm.rootfsPath)
        require(storage.isValidVmRootfs(rootfsDir, allowLegacyVmRoots = true)) {
            "Thư mục máy ảo không nằm trong vùng HyperVM hợp lệ"
        }

        val stagedApk = File(
            storage.getStagingDirectory(),
            "apk_${System.currentTimeMillis()}_$rawName"
        )

        try {
            context.contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(stagedApk).use { output ->
                    input.copyTo(output, bufferSize = 128 * 1024)
                }
            } ?: throw IllegalStateException("Không thể đọc file APK đã chọn")

            require(stagedApk.length() > 1024L) { "File APK không hợp lệ hoặc trống" }

            // Read APK archive info read-only (does NOT install on host device)
            val pm = context.packageManager
            val pkgInfo = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                pm.getPackageArchiveInfo(
                    stagedApk.absolutePath,
                    PackageManager.PackageInfoFlags.of(0L)
                )
            } else {
                pm.getPackageArchiveInfo(stagedApk.absolutePath, 0)
            } ?: throw IllegalStateException("File không phải gói APK Android hợp lệ")

            val pkgName = pkgInfo.packageName ?: rawName.removeSuffix(".apk")
            val appInfo = pkgInfo.applicationInfo
            val appLabel = if (appInfo != null) {
                appInfo.sourceDir = stagedApk.absolutePath
                appInfo.publicSourceDir = stagedApk.absolutePath
                runCatching { appInfo.loadLabel(pm).toString() }.getOrDefault(pkgName)
            } else {
                pkgName
            }.ifBlank { pkgName }

            if (isVmRunning) {
                val installed = NativeEngine.nativeInstallApk(stagedApk.absolutePath)
                if (installed) {
                    return ApkInstallResult(
                        appLabel = appLabel,
                        packageName = pkgName,
                        installedLive = true
                    )
                }
            }

            // Stage cleanly into VM's `/data/hypervm/apk_queue/` so boot script runs `pm install -r -d`
            val safeFileName = pkgName.replace(Regex("[^A-Za-z0-9._-]"), "_") + ".apk"
            val queueDest = SafeFs.resolvePathInsideRootfs(
                rootfsDir,
                "data/hypervm/apk_queue/$safeFileName"
            )
            queueDest.parentFile?.mkdirs()
            Files.deleteIfExists(queueDest.toPath())
            stagedApk.copyTo(queueDest, overwrite = true)
            runCatching { Os.chmod(queueDest.absolutePath, 0b110100100) }

            return ApkInstallResult(
                appLabel = appLabel,
                packageName = pkgName,
                installedLive = false
            )
        } finally {
            runCatching { Files.deleteIfExists(stagedApk.toPath()) }
        }
    }
}
