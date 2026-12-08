package com.hypervm.core

import android.content.Context
import android.net.Uri
import android.system.Os
import com.hypervm.model.MindTheGappsTarget
import com.hypervm.model.VmInstance
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.nio.file.Files
import java.util.zip.ZipFile

data class GappsReleaseInfo(
    val target: MindTheGappsTarget,
    val tagName: String,
    val assetName: String,
    val downloadUrl: String,
    val sizeBytes: Long
)

data class GappsPatchResult(
    val archiveName: String,
    val filesCopied: Int,
    val permissionXmls: Int,
    val updatedSizeMb: Long
)

/**
 * Queries official MindTheGApps GitHub releases matching Android 9 (`los16`), Android 11 (`los18`),
 * or Android 12L (`los19`), downloads the exact arm64 zip strictly into `HyperVM/gapps/`,
 * and safely patches (`mod`) it directly into the VM's isolated rootfs image.
 */
object MindTheGappsManager {

    private const val CONNECT_TIMEOUT_MS = 20_000
    private const val READ_TIMEOUT_MS = 60_000

    fun detectTargetForVm(vm: VmInstance): MindTheGappsTarget {
        val rootfs = File(vm.rootfsPath)
        val buildProp = runCatching { SafeFs.resolvePathInsideRootfs(rootfs, "system/build.prop") }.getOrNull()
        if (buildProp != null &&
            Files.isRegularFile(buildProp.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
        ) {
            val sdkLine = runCatching {
                buildProp.useLines { lines ->
                    lines.firstOrNull { it.trim().startsWith("ro.build.version.sdk=") }
                }
            }.getOrNull()
            val sdk = sdkLine?.substringAfter('=')?.trim()?.toIntOrNull()
            if (sdk != null) {
                return when {
                    sdk <= 28 -> MindTheGappsTarget.ANDROID_9
                    sdk <= 30 -> MindTheGappsTarget.ANDROID_11
                    else -> MindTheGappsTarget.ANDROID_12L
                }
            }
        }

        val tag = vm.profileTag.lowercase()
        val ver = vm.androidVersion.lowercase()
        return when {
            tag.contains("los16") || ver.contains("9") -> MindTheGappsTarget.ANDROID_9
            tag.contains("los18") || ver.contains("11") -> MindTheGappsTarget.ANDROID_11
            else -> MindTheGappsTarget.ANDROID_12L
        }
    }

    fun getCachedZip(context: Context, target: MindTheGappsTarget): File? {
        val dir = HyperVmPaths.gappsDir(context)
        val matches = dir.listFiles { file ->
            file.isFile &&
                file.name.endsWith(".zip", ignoreCase = true) &&
                file.name.contains(target.versionKey, ignoreCase = true) &&
                file.length() > 1024L * 1024L
        } ?: return null
        return matches.maxByOrNull { it.lastModified() }
    }

    fun fetchLatestReleaseInfo(target: MindTheGappsTarget): GappsReleaseInfo {
        val apiUrl = "https://api.github.com/repos/${target.repoSlug}/releases"
        val conn = (URL(apiUrl).openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = CONNECT_TIMEOUT_MS
            readTimeout = READ_TIMEOUT_MS
            setRequestProperty("User-Agent", "HyperVM-Android/1.0")
            setRequestProperty("Accept", "application/vnd.github+json")
        }

        val code = conn.responseCode
        val body = try {
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            stream?.bufferedReader()?.use { it.readText() }.orEmpty()
        } finally {
            conn.disconnect()
        }

        if (code !in 200..299) {
            throw IllegalStateException("GitHub API trả về mã lỗi $code cho ${target.repoSlug}")
        }

        val releases = org.json.JSONArray(body)
        for (i in 0 until releases.length()) {
            val rel = releases.getJSONObject(i)
            val tagName = rel.optString("tag_name", target.versionKey)
            val assets = rel.optJSONArray("assets") ?: continue
            // Prefer exact MindTheGapps-<version>-arm64*.zip
            for (j in 0 until assets.length()) {
                val asset = assets.getJSONObject(j)
                val name = asset.optString("name", "")
                if (name.startsWith(target.assetPrefix, ignoreCase = true) &&
                    name.endsWith(".zip", ignoreCase = true)
                ) {
                    return GappsReleaseInfo(
                        target = target,
                        tagName = tagName,
                        assetName = name,
                        downloadUrl = asset.getString("browser_download_url"),
                        sizeBytes = asset.optLong("size", 0L)
                    )
                }
            }
            // Fallback to any arm64 zip in that release
            for (j in 0 until assets.length()) {
                val asset = assets.getJSONObject(j)
                val name = asset.optString("name", "")
                if (name.contains("arm64", ignoreCase = true) &&
                    name.endsWith(".zip", ignoreCase = true)
                ) {
                    return GappsReleaseInfo(
                        target = target,
                        tagName = tagName,
                        assetName = name,
                        downloadUrl = asset.getString("browser_download_url"),
                        sizeBytes = asset.optLong("size", 0L)
                    )
                }
            }
        }
        throw IllegalStateException("Không tìm thấy gói ZIP cho ${target.repoSlug}")
    }

    fun downloadPackage(
        context: Context,
        release: GappsReleaseInfo,
        onProgress: (percent: Int, downloadedBytes: Long, totalBytes: Long) -> Unit
    ): File {
        val gappsRoot = HyperVmPaths.gappsDir(context)
        val safeName = release.assetName.replace('/', '_').replace("..", "_")
        val finalFile = File(gappsRoot, safeName)
        if (finalFile.exists() && finalFile.length() > 1024L * 1024L &&
            (release.sizeBytes <= 0L || finalFile.length() == release.sizeBytes)
        ) {
            onProgress(100, finalFile.length(), finalFile.length())
            return finalFile
        }

        val partFile = File(gappsRoot, "$safeName.part")
        Files.deleteIfExists(partFile.toPath())

        try {
            var currentUrl = release.downloadUrl
            var conn: HttpURLConnection? = null
            for (redirect in 0..5) {
                val c = (URL(currentUrl).openConnection() as HttpURLConnection).apply {
                    instanceFollowRedirects = false
                    connectTimeout = CONNECT_TIMEOUT_MS
                    readTimeout = 120_000
                    setRequestProperty("User-Agent", "HyperVM-Android/1.0")
                }
                val rc = c.responseCode
                if (rc in listOf(301, 302, 303, 307, 308)) {
                    val loc = c.getHeaderField("Location")
                    c.disconnect()
                    require(!loc.isNullOrBlank()) { "Redirect URL trống" }
                    currentUrl = loc
                    continue
                }
                conn = c
                break
            }

            val activeConn = conn ?: throw IllegalStateException("Quá nhiều chuyển hướng khi tải MindTheGApps")
            try {
                if (activeConn.responseCode !in 200..299) {
                    throw IllegalStateException("Tải thất bại (HTTP ${activeConn.responseCode})")
                }
                val total = activeConn.contentLengthLong.takeIf { it > 0L } ?: release.sizeBytes
                BufferedInputStream(activeConn.inputStream).use { input ->
                    FileOutputStream(partFile).use { output ->
                        val buf = ByteArray(128 * 1024)
                        var downloaded = 0L
                        var lastPct = -1
                        while (true) {
                            val read = input.read(buf)
                            if (read <= 0) break
                            output.write(buf, 0, read)
                            downloaded += read
                            if (total > 0L) {
                                val pct = ((downloaded * 100L) / total).toInt().coerceIn(0, 99)
                                if (pct != lastPct) {
                                    lastPct = pct
                                    onProgress(pct, downloaded, total)
                                }
                            }
                        }
                    }
                }
            } finally {
                activeConn.disconnect()
            }

            require(partFile.length() > 1024L * 1024L) { "File tải về không hợp lệ hoặc bị gián đoạn" }
            Files.deleteIfExists(finalFile.toPath())
            if (!partFile.renameTo(finalFile)) {
                partFile.copyTo(finalFile, overwrite = true)
                Files.deleteIfExists(partFile.toPath())
            }
            onProgress(100, finalFile.length(), finalFile.length())
            return finalFile
        } catch (t: Throwable) {
            runCatching { Files.deleteIfExists(partFile.toPath()) }
            throw t
        }
    }

    fun importLocalZip(
        context: Context,
        uri: Uri,
        target: MindTheGappsTarget
    ): File {
        val displayName = RomExtractor.resolveDisplayName(context, uri)
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .replace("..", "_")
            .ifBlank { "${target.assetPrefix}-local.zip" }
        require(displayName.endsWith(".zip", ignoreCase = true)) {
            "Vui lòng chọn đúng file MindTheGApps định dạng .zip"
        }

        // Check obvious version mismatch from filename when specified
        val lower = displayName.lowercase()
        val mismatched = when (target) {
            MindTheGappsTarget.ANDROID_9 -> lower.contains("11.0") || lower.contains("12.1") || lower.contains("13.0") || lower.contains("14.0")
            MindTheGappsTarget.ANDROID_11 -> lower.contains("9.0") || lower.contains("12.1") || lower.contains("13.0") || lower.contains("14.0")
            MindTheGappsTarget.ANDROID_12L -> lower.contains("9.0") || lower.contains("11.0") || lower.contains("13.0") || lower.contains("14.0")
        }
        require(!mismatched) {
            "File $displayName không khớp phiên bản ${target.androidVersion}. Cần bản ${target.assetPrefix}."
        }

        val dest = File(HyperVmPaths.gappsDir(context), "${target.versionKey}_$displayName")
        val tmp = File(HyperVmPaths.stagingDir(context), "gapps_import_${System.currentTimeMillis()}.zip")
        try {
            context.contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(tmp).use { output ->
                    input.copyTo(output, bufferSize = 128 * 1024)
                }
            } ?: throw IllegalStateException("Không thể đọc file zip đã chọn")

            // Verify zip has system/ payload
            ZipFile(tmp).use { zf ->
                val hasSystemPayload = zf.entries().asSequence().any { entry ->
                    !entry.isDirectory && entry.name.replace('\\', '/').trimStart('/').startsWith("system/")
                }
                require(hasSystemPayload) { "File zip không đúng cấu trúc MindTheGApps (thiếu thư mục system/)" }
            }

            Files.deleteIfExists(dest.toPath())
            if (!tmp.renameTo(dest)) {
                tmp.copyTo(dest, overwrite = true)
            }
            return dest
        } finally {
            runCatching { Files.deleteIfExists(tmp.toPath()) }
        }
    }

    /**
     * Patches the MindTheGApps archive directly into [vm]'s isolated rootfs inside `HyperVM/vms`,
     * resolving all guest symlinks safely inside rootfs so host phone files are never touched.
     */
    fun patchGappsIntoVmImage(
        context: Context,
        vm: VmInstance,
        gappsZip: File,
        target: MindTheGappsTarget,
        onProgress: (percent: Int, currentStep: String) -> Unit
    ): GappsPatchResult {
        val storage = StorageManager(context)
        val rootfsDir = File(vm.rootfsPath)
        require(storage.isValidVmRootfs(rootfsDir, allowLegacyVmRoots = true)) {
            "Đường dẫn máy ảo không nằm trong vùng HyperVM an toàn"
        }
        require(gappsZip.exists() && gappsZip.length() > 1024L * 1024L && !Files.isSymbolicLink(gappsZip.toPath())) {
            "Không tìm thấy gói MindTheGApps hợp lệ"
        }

        var filesCopied = 0
        var permissionXmls = 0
        val buf = ByteArray(128 * 1024)

        onProgress(5, "Đang kiểm tra gói ${gappsZip.name}...")
        ZipFile(gappsZip).use { zf ->
            val payloadEntries = zf.entries().asSequence().filter { entry ->
                val clean = entry.name.replace('\\', '/').trimStart('/')
                clean.indexOf('\u0000') < 0 &&
                    !clean.contains("..") &&
                    !entry.isDirectory &&
                    (clean.startsWith("system/") ||
                        clean.startsWith("product/") ||
                        clean.startsWith("system_ext/")) &&
                    !clean.startsWith("system/addon.d/")
            }.toList()

            require(payloadEntries.isNotEmpty()) {
                "Gói ${gappsZip.name} không chứa dữ liệu GApps hợp lệ"
            }

            val rootPath = rootfsDir.toPath()
            val hasSysProduct = java.nio.file.Files.exists(
                rootPath.resolve("system/product"),
                java.nio.file.LinkOption.NOFOLLOW_LINKS
            ) || java.nio.file.Files.isSymbolicLink(rootPath.resolve("system/product"))
            val hasSysExt = java.nio.file.Files.exists(
                rootPath.resolve("system/system_ext"),
                java.nio.file.LinkOption.NOFOLLOW_LINKS
            ) || java.nio.file.Files.isSymbolicLink(rootPath.resolve("system/system_ext"))

            val total = payloadEntries.size.coerceAtLeast(1)
            payloadEntries.forEachIndexed { idx, entry ->
                val rawClean = entry.name.replace('\\', '/').trimStart('/')
                val relPath = when {
                    rawClean.startsWith("system/") -> rawClean
                    rawClean.startsWith("product/") -> {
                        if (hasSysProduct) "system/$rawClean" else rawClean
                    }
                    rawClean.startsWith("system_ext/") -> {
                        if (hasSysExt) "system/$rawClean" else rawClean
                    }
                    else -> rawClean
                }

                val parentRel = relPath.substringBeforeLast('/', "")
                if (parentRel.isNotEmpty()) {
                    SafeFs.ensureDirNoFollow(rootfsDir, parentRel)
                }
                val destFile = SafeFs.resolvePathInsideRootfs(rootfsDir, relPath)
                Files.deleteIfExists(destFile.toPath())

                zf.getInputStream(entry).use { input ->
                    FileOutputStream(destFile).use { output ->
                        while (true) {
                            val r = input.read(buf)
                            if (r <= 0) break
                            output.write(buf, 0, r)
                        }
                    }
                }

                val isExec = relPath.endsWith(".sh") ||
                    relPath.contains("/bin/") ||
                    relPath.contains("/xbin/")
                runCatching {
                    Os.chmod(destFile.absolutePath, if (isExec) 0b111101101 else 0b110100100)
                }

                if ((relPath.contains("/etc/permissions/") ||
                        relPath.contains("/etc/default-permissions/") ||
                        relPath.contains("/etc/sysconfig/")) &&
                    relPath.endsWith(".xml")
                ) {
                    permissionXmls++
                }
                filesCopied++

                if (idx % 20 == 0 || idx == total - 1) {
                    val pct = 10 + ((idx + 1) * 80) / total
                    onProgress(pct, "Đang mod ${destFile.name} ($filesCopied/$total)...")
                }
            }
        }

        onProgress(93, "Đang cập nhật cấu hình Google Play & quyền GApps...")
        patchGappsPropsAndMetadata(rootfsDir, target, gappsZip.name)

        onProgress(97, "Đang tính lại dung lượng image...")
        val updatedSizeMb = (SafeFs.calculateDirectorySizeBytesNoFollow(rootfsDir) / (1024L * 1024L))
            .coerceAtLeast(1L)

        onProgress(100, "Đã mod ${target.displayTitle} thành công!")
        return GappsPatchResult(
            archiveName = gappsZip.name,
            filesCopied = filesCopied,
            permissionXmls = permissionXmls,
            updatedSizeMb = updatedSizeMb
        )
    }

    private fun patchGappsPropsAndMetadata(
        rootfsDir: File,
        target: MindTheGappsTarget,
        archiveName: String
    ) {
        val buildProp = SafeFs.resolvePathInsideRootfs(rootfsDir, "system/build.prop")
        if (buildProp.exists() && !Files.isSymbolicLink(buildProp.toPath())) {
            val lines = buildProp.readLines().toMutableList()
            fun upsert(key: String, value: String) {
                val idx = lines.indexOfFirst { it.trim().startsWith("$key=") }
                if (idx >= 0) lines[idx] = "$key=$value" else lines.add("$key=$value")
            }
            upsert("ro.setupwizard.mode", "OPTIONAL")
            upsert("ro.com.google.gmsversion", target.gmsVersionProp)
            upsert("setupwizard.feature.baseline_setupwizard_enabled", "true")
            buildProp.writeText(lines.joinToString("\n") + "\n")
            runCatching { Os.chmod(buildProp.absolutePath, 0b110100100) }
        }

        SafeFs.ensureDirNoFollow(rootfsDir, "system/etc")
        val profileFile = SafeFs.resolvePathInsideRootfs(rootfsDir, "system/etc/hypervm_profile.json")
        if (Files.isSymbolicLink(profileFile.toPath())) {
            Files.deleteIfExists(profileFile.toPath())
        }
        val json = if (profileFile.exists()) {
            runCatching { JSONObject(profileFile.readText()) }.getOrElse { JSONObject() }
        } else {
            JSONObject()
        }
        json.put("has_gapps", true)
        json.put("gapps_package", archiveName)
        json.put("gapps_sdk", target.sdkLevel)
        profileFile.writeText(json.toString(2))
        runCatching { Os.chmod(profileFile.absolutePath, 0b110100100) }
    }
}
