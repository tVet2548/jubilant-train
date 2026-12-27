package com.hypervm.core

import android.content.Context
import java.io.File
import java.nio.file.Files
import java.nio.file.LinkOption

/**
 * Manages the isolated internal HyperVM storage tree rooted at [Context.getDataDir]`/HyperVM`.
 *
 * Ensures all VM rootfs images, clones, MindTheGApps archives, staging scratch files, and logs
 * remain strictly confined inside the app's private data directory and can never escape into
 * external host directories such as `/sdcard` or `Download`.
 */
class StorageManager(context: Context) {

    private val appContext: Context = context.applicationContext ?: context

    /**
     * Creates (if absent) and returns the root [File] directory `<dataDir>/HyperVM`.
     */
    fun getRootDirectory(): File {
        val dir = File(appContext.dataDir, ROOT_DIR_NAME)
        if (!dir.exists()) {
            dir.mkdirs()
        }
        return dir
    }

    /**
     * Creates (if absent) and returns the root directory path string for `<dataDir>/HyperVM`.
     */
    fun getRootDirectoryPath(): String = getRootDirectory().absolutePath

    fun getVmsDirectory(): File = ensureSubDirectory("vms")

    fun getGappsDirectory(): File = ensureSubDirectory("gapps")

    fun getStagingDirectory(): File = ensureSubDirectory("staging")

    fun getLogsDirectory(): File = ensureSubDirectory("logs")

    fun getScreenshotsDirectory(): File =
        SafeFs.ensureDirNoFollow(appContext.filesDir.canonicalFile, "HyperVM/screenshots")

    /**
     * Resolves and validates a specific VM container directory inside `<dataDir>/HyperVM/vms/<vmId>`.
     */
    fun getVmDirectory(vmId: String): File {
        val safeId = sanitizeSegment(vmId)
        val candidate = File(getVmsDirectory(), safeId)
        require(SafeFs.isConfinedChild(candidate, getVmsDirectory())) {
            "VM directory escapes secure internal HyperVM root: $vmId"
        }
        return candidate
    }

    /**
     * Resolves a relative path safely inside [getRootDirectory], rejecting any symlink or `..`
     * traversal that attempts to leave `<dataDir>/HyperVM`.
     */
    fun resolveInsideHyperVm(relativePath: String): File {
        return SafeFs.resolvePathInsideRootfs(
            rootfsDir = getRootDirectory(),
            relPath = relativePath,
            followFinalSymlink = false
        )
    }

    /**
     * Checks whether [target] is strictly confined within `<dataDir>/HyperVM` (or, when
     * [allowLegacyVmRoots] is enabled, an app-private legacy `filesDir` VM root for migration/cleanup).
     */
    fun isStrictlyContained(target: File, allowLegacyVmRoots: Boolean = false): Boolean {
        val roots = if (allowLegacyVmRoots) {
            listOf(getRootDirectory()) + legacyVmRoots()
        } else {
            listOf(getRootDirectory())
        }
        return SafeFs.isConfinedChild(target, roots)
    }

    /**
     * Verifies that a VM rootfs directory sits strictly inside an allowed internal HyperVM VM root,
     * is not a symlink itself, and is a real directory.
     */
    fun isValidVmRootfs(rootfsDir: File, allowLegacyVmRoots: Boolean = true): Boolean {
        val roots = allowedVmRoots(allowLegacyVmRoots)
        if (!SafeFs.isConfinedChild(rootfsDir, roots)) return false
        val p = rootfsDir.toPath().toAbsolutePath().normalize()
        return Files.isDirectory(p, LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(p)
    }

    fun requireContainedVmRootfs(rootfsDir: File, allowLegacyVmRoots: Boolean = true): File {
        require(SafeFs.isConfinedChild(rootfsDir, allowedVmRoots(allowLegacyVmRoots))) {
            "VM image must reside strictly inside ${getRootDirectoryPath()}"
        }
        return rootfsDir
    }

    fun allowedVmRoots(includeLegacy: Boolean = true): List<File> =
        if (includeLegacy) listOf(getVmsDirectory()) + legacyVmRoots()
        else listOf(getVmsDirectory())

    fun legacyVmRoots(): List<File> = listOf(
        File(File(appContext.filesDir, ROOT_DIR_NAME), "vms"),
        File(appContext.filesDir, "vms")
    )

    private fun ensureSubDirectory(name: String): File {
        require(name in SafeFs.AccessPolicy.ALLOWED_HYPERVM_SUBDIRS) {
            "Unsupported HyperVM subdirectory: $name"
        }
        val root = getRootDirectory()
        require(!Files.isSymbolicLink(root.toPath())) {
            "HyperVM root directory cannot be a symlink"
        }
        val sub = File(root, name)
        if (Files.isSymbolicLink(sub.toPath())) {
            throw SecurityException("HyperVM subdirectory $name cannot be a symlink")
        }
        if (!sub.exists()) {
            sub.mkdirs()
        }
        require(SafeFs.isConfinedChild(sub, root) && Files.isDirectory(sub.toPath(), LinkOption.NOFOLLOW_LINKS)) {
            "HyperVM subdirectory $name failed confinement check"
        }
        return sub
    }

    private fun sanitizeSegment(raw: String): String {
        val cleaned = raw.trim().replace(Regex("[^A-Za-z0-9._-]"), "_")
        require(cleaned.isNotEmpty() && cleaned != "." && cleaned != ".." && !cleaned.contains("..")) {
            "Invalid HyperVM directory identifier: $raw"
        }
        return cleaned
    }

    companion object {
        const val ROOT_DIR_NAME = "HyperVM"
    }
}
