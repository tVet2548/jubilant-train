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
        if (destRootfsDir.exists()) {
            destRootfsDir.deleteRecursively()
        }
        destRootfsDir.mkdirs()

        val fileName = resolveDisplayName(context, uri)
        val stageFile = File(context.cacheDir, "import_${System.currentTimeMillis()}_$fileName")
        val totalBytes = context.contentResolver.openAssetFileDescriptor(uri, "r")?.use {
            it.length
        } ?: -1L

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

        try {
            onProgress(42)
            val lower = fileName.lowercase()
            when {
                lower.endsWith(".7z") || lower.contains(".7z.") -> {
                    extract7zBundle(stageFile, destRootfsDir) { p ->
                        onProgress(42 + (p * 50) / 100)
                    }
                }
                lower.endsWith(".img.gz") || lower.endsWith(".tar.gz") || lower.endsWith(".tgz") -> {
                    extractGzipRom(stageFile, destRootfsDir) { p ->
                        onProgress(42 + (p * 50) / 100)
                    }
                }
                else -> {
                    // Attempt gzip extraction as default
                    extractGzipRom(stageFile, destRootfsDir) { p ->
                        onProgress(42 + (p * 50) / 100)
                    }
                }
            }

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
        val sysProp = File(rootfsDir, "system/build.prop")
        val shBin = File(rootfsDir, "system/bin/sh")
        if (sysProp.exists() || shBin.exists()) {
            return
        }
        val rawImg = File(rootfsDir, "rootfs.img")
        if (rawImg.exists() && Ext4Extractor.isExt4Image(rawImg)) {
            val tmpImg = File(rootfsDir.parentFile, "unpack_${rootfsDir.name}_${System.currentTimeMillis()}.img")
            rawImg.renameTo(tmpImg)
            try {
                Ext4Extractor.extract(tmpImg, rootfsDir)
                applyPermissionsManifest(rootfsDir)
            } finally {
                tmpImg.delete()
            }
        }
    }

    private fun extract7zBundle(
        archive: File,
        destRootfsDir: File,
        onSubProgress: (Int) -> Unit
    ) {
        val innerImgGz = File(archive.parentFile, "inner_rootfs_${System.currentTimeMillis()}.img.gz")
        var extractedRootfsDirectly = false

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
                        val outFile = File(destRootfsDir, name)
                        outFile.parentFile?.mkdirs()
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
                entry = sz.nextEntry
            }
        }
        innerImgGz.delete()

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
                        val cleanName = curEntry.name.removePrefix("./").removePrefix("/")
                        if (cleanName.isNotEmpty() && !cleanName.contains("..")) {
                            val out = File(destRootfsDir, cleanName)
                            if (curEntry.isDirectory) {
                                out.mkdirs()
                            } else if (curEntry.isSymbolicLink) {
                                out.parentFile?.mkdirs()
                                runCatching {
                                    if (out.exists()) out.delete()
                                    Os.symlink(curEntry.linkName, out.absolutePath)
                                }
                            } else {
                                out.parentFile?.mkdirs()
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
            if (Ext4Extractor.isExt4Image(decompressedImg)) {
                Ext4Extractor.extract(decompressedImg, destRootfsDir) { extPct ->
                    onSubProgress(55 + (extPct * 45) / 100)
                }
                onSubProgress(100)
                return
            }

            // If rooted and image wasn't standard ext4, try kernel loop-mount copy
            if (NativeEngine.nativeCheckRoot()) {
                val mnt = File(gzFile.parentFile, "mnt_${System.currentTimeMillis()}")
                mnt.mkdirs()
                val cmd = "mount -o loop,ro '${decompressedImg.absolutePath}' '${mnt.absolutePath}' && " +
                    "cp -a '${mnt.absolutePath}/.' '${destRootfsDir.absolutePath}/' && " +
                    "umount '${mnt.absolutePath}'"
                val proc = ProcessBuilder("su", "-c", cmd).start()
                val rc = proc.waitFor()
                mnt.deleteRecursively()
                if (rc == 0) {
                    onSubProgress(100)
                    return
                }
            }

            throw IllegalStateException("Unsupported ROM image format inside ${gzFile.name}")
        } finally {
            decompressedImg.delete()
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
        val manifest = File(rootfsDir, "permissions.manifest").takeIf { it.exists() }
            ?: File(rootfsDir, "system/etc/hypervm_permissions.manifest").takeIf { it.exists() }
            ?: return

        manifest.forEachLine { line ->
            if (line.startsWith("#") || line.isBlank()) return@forEachLine
            val parts = line.trim().split(Regex("\\s+"), limit = 6)
            if (parts.size < 6) return@forEachLine
            val type = parts[0]
            val mode = parts[1].toIntOrNull(8) ?: 0b110100100
            val relPath = parts[5].substringBefore(" -> ").trimStart('/')
            val target = File(rootfsDir, relPath)
            if (type == "F" && target.exists()) {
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
        val metaFile = File(rootfsDir, "system/etc/hypervm_profile.json")
        var profileTag = "los16"
        var displayName = fallbackName.substringBefore(".")
        var androidVer = "Android 9"
        var hasGapps = false
        var hasMagisk = true

        if (metaFile.exists()) {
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
        } else if (fallbackName.contains("los18", ignoreCase = true)) {
            profileTag = "los18"
            androidVer = "Android 11"
        } else if (fallbackName.contains("los19", ignoreCase = true)) {
            profileTag = "los19_gapps"
            androidVer = "Android 12L"
            hasGapps = true
        }

        val totalBytes = rootfsDir.walkTopDown().filter { it.isFile }.sumOf { it.length() }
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
