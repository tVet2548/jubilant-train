package com.hypervm.core

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.system.Os
import org.apache.commons.compress.archivers.sevenz.SevenZFile
import org.apache.commons.compress.archivers.tar.TarArchiveEntry
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream
import org.apache.commons.compress.compressors.gzip.GzipCompressorInputStream
import org.json.JSONObject
import org.tukaani.xz.XZInputStream
import java.io.BufferedInputStream
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream

object RomExtractor {

    data class ExtractedRomInfo(
        val profileTag: String,
        val displayName: String,
        val androidVersion: String,
        val hasGapps: Boolean,
        val hasMagisk: Boolean,
        val sizeMb: Long
    )

    fun resolveDisplayName(context: Context, uri: Uri): String {
        context.contentResolver.query(uri, null, null, null, null)?.use { cursor ->
            val idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
            if (idx >= 0 && cursor.moveToFirst()) {
                return cursor.getString(idx) ?: "rom_bundle.img.gz"
            }
        }
        return uri.lastPathSegment?.substringAfterLast('/') ?: "rom_bundle.img.gz"
    }

    fun extractFromUri(
        context: Context,
        uri: Uri,
        destRootfsDir: File,
        onProgress: (Int) -> Unit
    ): ExtractedRomInfo {
        val storage = StorageManager(context)
        require(SafeFs.isConfinedChild(destRootfsDir, storage.getVmsDirectory())) {
            "Destination VM rootfs must stay strictly inside ${storage.getVmsDirectory().absolutePath}"
        }
        if (destRootfsDir.exists() || java.nio.file.Files.isSymbolicLink(destRootfsDir.toPath())) {
            SafeFs.deleteRecursivelyNoFollow(destRootfsDir, allowedRoots = storage.allowedVmRoots(includeLegacy = true))
        }
        destRootfsDir.mkdirs()

        val rawName = resolveDisplayName(context, uri)
        val fileName = rawName.replace(Regex("[^A-Za-z0-9._-]"), "_").ifBlank { "rom_bundle.img.gz" }
        val stagingRoot = storage.getStagingDirectory()
        val stageFile = File(stagingRoot, "import_${System.currentTimeMillis()}_$fileName")
        val totalBytes = context.contentResolver.openAssetFileDescriptor(uri, "r")?.use {
            it.length
        } ?: -1L

        try {
            onProgress(5)
            context.contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(stageFile).use { out ->
                    val buf = ByteArray(256 * 1024)
                    var copied = 0L
                    while (true) {
                        val read = input.read(buf)
                        if (read <= 0) break
                        out.write(buf, 0, read)
                        copied += read
                        if (totalBytes > 0) {
                            val pct = 5 + ((copied * 35) / totalBytes).toInt().coerceIn(0, 35)
                            onProgress(pct)
                        }
                    }
                }
            } ?: throw IllegalStateException("Cannot open selected ROM file")

            onProgress(42)
            val lower = fileName.lowercase()
            when {
                lower.endsWith(".7z") || lower.contains(".7z.") -> {
                    extract7zBundle(stageFile, destRootfsDir) { p ->
                        onProgress(42 + (p * 50) / 100)
                    }
                }
                lower.endsWith(".img") -> {
                    require(extractDiskImage(stageFile, destRootfsDir) { p ->
                        onProgress(42 + (p * 50) / 100)
                    }) { "Unsupported GSI filesystem (expected ext4)" }
                }
                lower.endsWith(".img.xz") -> {
                    val image = File.createTempFile("gsi_", ".img", stagingRoot)
                    try {
                        XZInputStream(stageFile.inputStream().buffered()).use { input ->
                            image.outputStream().buffered().use { input.copyTo(it) }
                        }
                        require(extractDiskImage(image, destRootfsDir) { p ->
                            onProgress(55 + (p * 37) / 100)
                        }) { "Unsupported GSI filesystem (expected ext4)" }
                    } finally {
                        image.delete()
                    }
                }
                else -> {
                    // Attempt gzip extraction as default
                    extractGzipRom(stageFile, destRootfsDir) { p ->
                        onProgress(42 + (p * 50) / 100)
                    }
                }
            }

            val hasShell = listOf("system/bin/sh", "system/bin/mksh").any { path ->
                runCatching {
                    val shell = SafeFs.resolvePathInsideRootfs(destRootfsDir, path, followFinalSymlink = true)
                    java.nio.file.Files.isRegularFile(shell.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
                }.getOrDefault(false)
            }
            require(hasShell) { "ROM is missing the Android system shell" }
            onProgress(94)
            applyPermissionsManifest(destRootfsDir)
            onProgress(100)

            return readMetadata(destRootfsDir, fileName)
        } finally {
            stageFile.delete()
        }
    }

    /**
     * Self-heals an already-imported VM directory whose rootfs.img was previously stored raw
     * before userspace ext4 extraction was available.
     */
    fun ensureRootfsUnpacked(rootfsDir: File) {
        val rootPath = rootfsDir.toPath().toAbsolutePath().normalize()
        val pathStr = rootPath.toString()
        require(
            !SafeFs.isForbiddenHostPath(rootPath) &&
                !java.nio.file.Files.isSymbolicLink(rootPath) &&
                (pathStr.contains("/HyperVM/vms/") || pathStr.contains("/files/vms/"))
        ) {
            "Refusing to unpack VM image outside confined HyperVM root: ${rootfsDir.absolutePath}"
        }
        val hasSysProp = runCatching {
            val f = SafeFs.resolvePathInsideRootfs(rootfsDir, "system/build.prop")
            java.nio.file.Files.exists(f.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
        }.getOrDefault(false)
        val hasSh = runCatching {
            val f = SafeFs.resolvePathInsideRootfs(rootfsDir, "system/bin/sh")
            java.nio.file.Files.exists(f.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
        }.getOrDefault(false)
        if (hasSysProp || hasSh) {
            return
        }
        val rawImg = File(rootfsDir, "rootfs.img")
        if (!java.nio.file.Files.isSymbolicLink(rawImg.toPath()) &&
            java.nio.file.Files.isRegularFile(rawImg.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS) &&
            Ext4Extractor.isExt4Image(rawImg)
        ) {
            Ext4Extractor.extract(rawImg, rootfsDir)
            applyPermissionsManifest(rootfsDir)
            rawImg.delete()
        }
    }

    private fun extract7zBundle(
        archive: File,
        destRootfsDir: File,
        onSubProgress: (Int) -> Unit
    ) {
        val innerImgGz = File(archive.parentFile, "inner_rootfs_${System.currentTimeMillis()}.img.gz")
        var extractedRootfsDirectly = false

        try {
            SevenZFile.builder().setFile(archive).get().use { sz ->
                var entry = sz.nextEntry
                var count = 0
                while (entry != null) {
                    count++
                    onSubProgress((count % 90).coerceAtLeast(10))
                    if (!entry.isDirectory) {
                        val name = entry.name
                        if (name.endsWith(".img.gz") || name.endsWith(".tar.gz")) {
                            FileOutputStream(innerImgGz).use { out ->
                                val buf = ByteArray(128 * 1024)
                                while (true) {
                                    val r = sz.read(buf)
                                    if (r <= 0) break
                                    out.write(buf, 0, r)
                                }
                            }
                            extractGzipRom(innerImgGz, destRootfsDir) { p ->
                                onSubProgress(50 + p / 2)
                            }
                            extractedRootfsDirectly = true
                            break
                        } else if (!name.endsWith(".apk")) {
                            val cleanName = name.replace('\\', '/').removePrefix("./").removePrefix("/")
                            if (cleanName.isNotEmpty() && !cleanName.contains("..") && cleanName.indexOf('\u0000') < 0) {
                                val parentRel = cleanName.substringBeforeLast('/', "")
                                if (parentRel.isNotEmpty()) {
                                    SafeFs.ensureDirNoFollow(destRootfsDir, parentRel)
                                }
                                val outFile = SafeFs.resolvePathInsideRootfs(destRootfsDir, cleanName)
                                java.nio.file.Files.deleteIfExists(outFile.toPath())
                                FileOutputStream(outFile).use { out ->
                                    val buf = ByteArray(64 * 1024)
                                    while (true) {
                                        val r = sz.read(buf)
                                        if (r <= 0) break
                                        out.write(buf, 0, r)
                                    }
                                }
                                extractedRootfsDirectly = true
                            }
                        }
                    }
                    entry = sz.nextEntry
                }
            }
        } finally {
            innerImgGz.delete()
        }

        if (!extractedRootfsDirectly) {
            throw IllegalStateException("No rootfs payload found inside 7z bundle")
        }
    }

    private fun extractGzipRom(
        gzFile: File,
        destRootfsDir: File,
        onSubProgress: (Int) -> Unit
    ) {
        val decompressedImg = File(gzFile.parentFile, "decompressed_${System.currentTimeMillis()}.img")
        try {
            // Try tar.gz stream first; if not tar magic, stream to .img and open with 7z/debugfs/su
            val isTar = checkIfTarInsideGzip(gzFile)
            if (isTar) {
                TarArchiveInputStream(GzipCompressorInputStream(BufferedInputStream(FileInputStream(gzFile)))).use { tis ->
                    var entry: TarArchiveEntry? = tis.nextEntry
                    var idx = 0
                    while (entry != null) {
                        val curEntry = entry
                        idx++
                        if (idx % 200 == 0) onSubProgress((idx / 40).coerceIn(5, 95))
                        val cleanName = curEntry.name.replace('\\', '/').removePrefix("./").removePrefix("/")
                        if (cleanName.isNotEmpty() && !cleanName.contains("..") && cleanName.indexOf('\u0000') < 0) {
                            val out = runCatching { SafeFs.resolvePathInsideRootfs(destRootfsDir, cleanName) }.getOrNull()
                            if (out != null) {
                                val parentRel = cleanName.substringBeforeLast('/', "")
                                if (curEntry.isDirectory) {
                                    runCatching { SafeFs.ensureDirNoFollow(destRootfsDir, cleanName) }
                                } else if (curEntry.isSymbolicLink) {
                                    if (parentRel.isNotEmpty()) {
                                        runCatching { SafeFs.ensureDirNoFollow(destRootfsDir, parentRel) }
                                    }
                                    val safeTarget = SafeFs.sanitizeSymlinkTarget(cleanName, curEntry.linkName)
                                    if (safeTarget != null) {
                                        SafeFs.createSymlinkNoFollow(out, safeTarget)
                                    }
                                } else {
                                    val safeParent = runCatching { SafeFs.ensureDirNoFollow(destRootfsDir, parentRel) }.getOrNull()
                                    if (safeParent != null) {
                                        java.nio.file.Files.deleteIfExists(out.toPath())
                                        FileOutputStream(out).use { fos ->
                                            tis.copyTo(fos)
                                        }
                                        runCatching {
                                            Os.chmod(out.absolutePath, curEntry.mode and 0x1FF)
                                        }.onFailure {
                                            if ((curEntry.mode and 0b001001001) != 0) {
                                                out.setExecutable(true, false)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        entry = tis.nextEntry
                    }
                }
                onSubProgress(100)
                return
            }

            // Raw ext4 .img inside .img.gz
            val gzTotal = gzFile.length().coerceAtLeast(1L)
            GzipCompressorInputStream(BufferedInputStream(FileInputStream(gzFile))).use { gzin ->
                FileOutputStream(decompressedImg).use { fos ->
                    val buf = ByteArray(256 * 1024)
                    var written = 0L
                    while (true) {
                        val r = gzin.read(buf)
                        if (r <= 0) break
                        fos.write(buf, 0, r)
                        written += r
                        val estPct = ((written * 50) / (gzTotal * 3)).toInt().coerceIn(5, 55)
                        onSubProgress(estPct)
                    }
                }
            }

            // Try userspace Ext4Extractor first (works identically on rooted and non-rooted phones!)
            if (extractDiskImage(decompressedImg, destRootfsDir) { extPct ->
                    onSubProgress(55 + (extPct * 45) / 100)
                }) {
                onSubProgress(100)
                return
            }

            throw IllegalStateException("Unsupported ROM image format inside ${gzFile.name}")
        } finally {
            decompressedImg.delete()
        }
    }

    private fun extractDiskImage(image: File, rootfsDir: File, onProgress: (Int) -> Unit): Boolean {
        if (!SparseGsiImage.isSparse(image)) {
            if (!Ext4Extractor.isExt4Image(image)) return false
            Ext4Extractor.extract(image, rootfsDir, onProgress)
            return true
        }

        val raw = File.createTempFile("gsi_raw_", ".img", image.parentFile)
        try {
            SparseGsiImage.expand(image, raw)
            if (!Ext4Extractor.isExt4Image(raw)) return false
            Ext4Extractor.extract(raw, rootfsDir, onProgress)
            return true
        } finally {
            raw.delete()
        }
    }

    private fun checkIfTarInsideGzip(gzFile: File): Boolean {
        return try {
            GzipCompressorInputStream(BufferedInputStream(FileInputStream(gzFile))).use { gzin ->
                val header = ByteArray(512)
                var readTotal = 0
                while (readTotal < 512) {
                    val r = gzin.read(header, readTotal, 512 - readTotal)
                    if (r <= 0) break
                    readTotal += r
                }
                if (readTotal >= 263) {
                    val ustar = String(header, 257, 5, Charsets.US_ASCII)
                    ustar == "ustar"
                } else {
                    false
                }
            }
        } catch (_: Exception) {
            false
        }
    }

    private fun applyPermissionsManifest(rootfsDir: File) {
        val manifest = listOf("permissions.manifest", "system/etc/hypervm_permissions.manifest")
            .asSequence()
            .mapNotNull { rel -> runCatching { SafeFs.resolvePathInsideRootfs(rootfsDir, rel) }.getOrNull() }
            .firstOrNull { java.nio.file.Files.isRegularFile(it.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS) }
            ?: return

        manifest.forEachLine { line ->
            if (line.startsWith("#") || line.isBlank()) return@forEachLine
            val parts = line.trim().split(Regex("\\s+"), limit = 6)
            if (parts.size < 6) return@forEachLine
            val type = parts[0]
            val mode = parts[1].toIntOrNull(8) ?: 0b110100100
            val relPath = parts[5].substringBefore(" -> ").trimStart('/')
            val target = runCatching { SafeFs.resolvePathInsideRootfs(rootfsDir, relPath) }.getOrNull()
                ?: return@forEachLine
            if (type == "F" &&
                java.nio.file.Files.isRegularFile(target.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
            ) {
                runCatching {
                    Os.chmod(target.absolutePath, mode and 0x1FF)
                }.onFailure {
                    val exec = (mode and 0b001000000) != 0
                    target.setExecutable(exec, false)
                }
            }
        }
    }

    private fun readMetadata(rootfsDir: File, fallbackName: String): ExtractedRomInfo {
        val metaFile = runCatching {
            SafeFs.resolvePathInsideRootfs(rootfsDir, "system/etc/hypervm_profile.json")
        }.getOrNull()
        var profileTag = "los16"
        var displayName = fallbackName.substringBefore(".")
        var androidVer = "Android 9"
        var hasGapps = false
        var hasMagisk = false

        if (metaFile != null &&
            java.nio.file.Files.isRegularFile(metaFile.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
        ) {
            try {
                val json = JSONObject(metaFile.readText())
                profileTag = json.optString("profile", profileTag)
                displayName = json.optString("name", displayName)
                hasGapps = json.optBoolean("has_gapps", false)
                hasMagisk = json.optBoolean("has_magisk", true)
                androidVer = when (profileTag) {
                    "los18" -> "Android 11"
                    "los19_gapps" -> "Android 12L"
                    else -> "Android 9"
                }
            } catch (_: Exception) {
            }
        } else {
            val buildProp = runCatching {
                SafeFs.resolvePathInsideRootfs(rootfsDir, "system/build.prop")
            }.getOrNull()
            val sdk = if (buildProp != null &&
                java.nio.file.Files.isRegularFile(buildProp.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
            ) {
                runCatching {
                    buildProp.useLines { lines ->
                        lines.firstOrNull { it.trim().startsWith("ro.build.version.sdk=") }
                    }?.substringAfter('=')?.trim()?.toIntOrNull()
                }.getOrNull()
            } else null

            when {
                sdk != null && sdk <= 28 -> {
                    profileTag = "los16"
                    androidVer = "Android 9"
                }
                sdk != null && sdk <= 30 -> {
                    profileTag = "los18"
                    androidVer = "Android 11"
                }
                sdk != null && sdk >= 31 -> {
                    profileTag = "los19_gapps"
                    androidVer = "Android 12L"
                }
                fallbackName.contains("los18", ignoreCase = true) -> {
                    profileTag = "los18"
                    androidVer = "Android 11"
                }
                fallbackName.contains("los19", ignoreCase = true) || fallbackName.contains("19.1") -> {
                    profileTag = "los19_gapps"
                    androidVer = "Android 12L"
                }
            }

            hasGapps = listOf(
                "system/priv-app/Phonesky",
                "system/product/priv-app/Phonesky",
                "product/priv-app/Phonesky",
                "system/priv-app/PrebuiltGmsCore",
                "system/product/priv-app/PrebuiltGmsCore",
                "product/priv-app/PrebuiltGmsCore"
            ).any { rel ->
                runCatching {
                    val f = SafeFs.resolvePathInsideRootfs(rootfsDir, rel)
                    java.nio.file.Files.exists(f.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)
                }.getOrDefault(false)
            }
        }

        val totalBytes = SafeFs.calculateDirectorySizeBytesNoFollow(rootfsDir)
        val sizeMb = (totalBytes / (1024L * 1024L)).coerceAtLeast(1L)

        return ExtractedRomInfo(
            profileTag = profileTag,
            displayName = displayName,
            androidVersion = androidVer,
            hasGapps = hasGapps,
            hasMagisk = hasMagisk,
            sizeMb = sizeMb
        )
    }
}
