package com.hypervm.core

import android.os.Environment
import android.system.Os
import android.system.OsConstants
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.nio.file.Files
import java.nio.file.LinkOption
import java.nio.file.Path

data class ContainerEntry(
    val name: String,
    val relPath: String,
    val isDirectory: Boolean,
    val isSymlink: Boolean,
    val symlinkTarget: String? = null,
    val isBlockedExternalLink: Boolean = false,
    val sizeBytes: Long = 0L
)

/**
 * Symlink-safe, mount-boundary-safe, and path-confined filesystem helpers for VM rootfs trees.
 *
 * Kotlin's standard [File.deleteRecursively], [File.copyRecursively], and [File.walkTopDown]
 * follow POSIX symlinks (via stat() instead of lstat()). Because Android VM rootfs trees contain
 * symlinks such as `/sdcard -> /storage/emulated/0` or `/system/product -> /product`, following
 * symlinks on the host would traverse, copy, or delete external directories like `Download`.
 * Every VM storage, file explorer, clone, and delete operation must go through [SafeFs].
 */
object SafeFs {

    object AccessPolicy {
        val ALLOWED_HYPERVM_SUBDIRS = setOf(
            "vms",
            "gapps",
            "staging",
            "logs",
            "screenshots"
        )

        val FORBIDDEN_HOST_PREFIXES = listOf(
            "/sdcard",
            "/storage",
            "/mnt",
            "/data/media",
            "/data/local",
            "/data/user_de",
            "/system",
            "/vendor",
            "/product",
            "/apex",
            "/oem",
            "/odm",
            "/sbin",
            "/proc",
            "/sys",
            "/dev"
        )

        val FORBIDDEN_SYMLINK_GUEST_PREFIXES = listOf(
            "/data/media",
            "/data/local/tmp",
            "/data/user/",
            "/data/user_de/",
            "/data/app/",
            "/mnt/media_rw",
            "/mnt/pass_through",
            "/mnt/installer",
            "/mnt/androidwritable",
            "/mnt/expand",
            "/mnt/asec",
            "/mnt/obb"
        )
    }

    fun isForbiddenHostPath(path: Path): Boolean {
        val norm = path.toAbsolutePath().normalize().toString()
        if (norm == "/" || norm.indexOf('\u0000') >= 0) return true
        if (AccessPolicy.FORBIDDEN_HOST_PREFIXES.any { prefix ->
                norm == prefix || norm.startsWith("$prefix/")
            }
        ) {
            return true
        }
        val extRoot = runCatching {
            Environment.getExternalStorageDirectory().canonicalFile.toPath().normalize().toString()
        }.getOrNull()
        if (!extRoot.isNullOrBlank() && (norm == extRoot || norm.startsWith("$extRoot/"))) {
            return true
        }
        val dlRoot = runCatching {
            Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS)
                .canonicalFile.toPath().normalize().toString()
        }.getOrNull()
        if (!dlRoot.isNullOrBlank() && (norm == dlRoot || norm.startsWith("$dlRoot/"))) {
            return true
        }
        return false
    }

    fun isConfinedChild(target: File, confinedRoot: File): Boolean =
        isConfinedChild(target, listOf(confinedRoot))

    /**
     * Checks whether [target] resolves strictly to a child directory/file inside one of
     * [allowedRoots] (never an allowed root itself, never `/`, and never external directories
     * such as `/sdcard` or `Download`), with no symlinks along the relative path.
     */
    fun isConfinedChild(target: File, allowedRoots: List<File>): Boolean {
        if (allowedRoots.isEmpty()) return false
        val rawPath = target.path
        if (rawPath.isBlank() || rawPath.indexOf('\u0000') >= 0) return false

        val targetPath = target.toPath().toAbsolutePath().normalize()
        if (Files.isSymbolicLink(targetPath) || isForbiddenHostPath(targetPath)) return false

        val targetParent = target.parentFile ?: return false
        val canonParent: Path = runCatching { targetParent.canonicalFile.toPath().normalize() }
            .getOrElse { targetParent.toPath().toAbsolutePath().normalize() }
        val canonTarget = canonParent.resolve(target.name).normalize()

        if (isForbiddenHostPath(canonTarget)) return false

        return allowedRoots.any { root ->
            val rootPath = root.toPath().toAbsolutePath().normalize()
            if (Files.isSymbolicLink(rootPath) || isForbiddenHostPath(rootPath)) {
                return@any false
            }
            val canonRoot: Path = runCatching { root.canonicalFile.toPath().normalize() }
                .getOrElse { rootPath }
            if (isForbiddenHostPath(canonRoot)) return@any false
            if (canonTarget == canonRoot || !canonTarget.startsWith(canonRoot) || canonTarget.nameCount <= canonRoot.nameCount) {
                return@any false
            }
            // Ensure no intermediate component inside the allowed root is a symlink.
            val rel = canonRoot.relativize(canonTarget)
            var walk = canonRoot
            for (i in 0 until rel.nameCount) {
                walk = walk.resolve(rel.getName(i))
                if (Files.isSymbolicLink(walk)) return@any false
            }
            true
        }
    }

    private fun resolveSymlinkAnchoredInsideRoot(rootNorm: Path, linkPath: Path, rawTarget: String): Path {
        require(rawTarget.isNotBlank() && rawTarget.indexOf('\u0000') < 0) {
            "Empty or NUL symlink target"
        }
        val cleanRaw = rawTarget.replace('\\', '/')
        require(AccessPolicy.FORBIDDEN_SYMLINK_GUEST_PREFIXES.none { p ->
            cleanRaw == p.trimEnd('/') || cleanRaw.startsWith(p)
        }) {
            "Symlink points to forbidden host storage ($rawTarget)"
        }
        val rewritten = when {
            cleanRaw == "/sdcard" || cleanRaw == "/sdcard/" ||
                cleanRaw == "/storage/emulated/0" || cleanRaw == "/storage/emulated/0/" ||
                cleanRaw == "/storage/self/primary" || cleanRaw == "/storage/self/primary/" ||
                cleanRaw == "/mnt/sdcard" || cleanRaw == "/mnt/sdcard/" -> "/storage/emulated/0"
            cleanRaw.startsWith("/sdcard/") ->
                "/storage/emulated/0/" + cleanRaw.removePrefix("/sdcard/")
            cleanRaw.startsWith("/storage/self/primary/") ->
                "/storage/emulated/0/" + cleanRaw.removePrefix("/storage/self/primary/")
            cleanRaw.startsWith("/mnt/sdcard/") ->
                "/storage/emulated/0/" + cleanRaw.removePrefix("/mnt/sdcard/")
            else -> cleanRaw
        }
        val resolved = if (rewritten.startsWith("/")) {
            // Guest-absolute symlink target MUST stay anchored to rootNorm, NEVER host '/'!
            rootNorm.resolve(rewritten.trimStart('/')).normalize()
        } else {
            linkPath.parent.resolve(rewritten).normalize()
        }
        require(resolved.startsWith(rootNorm)) {
            "Symlink points outside container rootfs ($rawTarget)"
        }
        return resolved
    }

    /**
     * Resolves a relative path inside [rootfsDir] segment-by-segment without EVER escaping
     * [rootfsDir] through guest-absolute or `..` symlinks (e.g. `sdcard` or `system/product`).
     */
    fun resolvePathInsideRootfs(
        rootfsDir: File,
        relPath: String,
        followFinalSymlink: Boolean = false
    ): File {
        val clean = relPath.replace('\\', '/').trimStart('/')
        require(clean.isNotEmpty()) { "Empty relative path inside rootfs" }

        val rootPath = rootfsDir.toPath().toAbsolutePath().normalize()
        require(!Files.isSymbolicLink(rootPath) && !isForbiddenHostPath(rootPath)) {
            "Invalid container rootfs"
        }
        val canonRoot = runCatching { rootfsDir.canonicalFile.toPath().normalize() }.getOrElse { rootPath }
        require(!isForbiddenHostPath(canonRoot)) { "Forbidden container rootfs" }

        var current = rootPath
        val segments = clean.split('/').filter { it.isNotEmpty() && it != "." }
        require(segments.isNotEmpty()) { "Invalid relative path inside rootfs: $relPath" }

        var depth = 0
        for (i in segments.indices) {
            val seg = segments[i]
            require(seg != "..") { "Path traversal forbidden: $relPath" }

            var next = current.resolve(seg).normalize()
            require(next.startsWith(rootPath)) { "Escaped rootfs boundary: $relPath" }

            val shouldResolveLink = (i < segments.lastIndex || followFinalSymlink) && Files.isSymbolicLink(next)
            if (shouldResolveLink) {
                var hop = 0
                while (Files.isSymbolicLink(next)) {
                    depth++
                    hop++
                    require(depth <= 16 && hop <= 8) { "Symlink loop inside rootfs at $relPath" }
                    val rawTarget = runCatching { Os.readlink(next.toString()) }.getOrNull()
                        ?: throw IllegalArgumentException("Unreadable symlink inside rootfs: $relPath")
                    next = resolveSymlinkAnchoredInsideRoot(rootPath, next, rawTarget)
                }
            }
            current = next
        }

        require(current.startsWith(rootPath)) { "Resolved path escaped rootfs: $current" }
        val parentCanon = runCatching { current.parent.toFile().canonicalFile.toPath().normalize() }
            .getOrElse { current.parent }
        require(parentCanon.startsWith(canonRoot)) {
            "Resolved parent escaped canonical container root"
        }
        return current.toFile()
    }

    /**
     * Resolves a directory inside [rootfsDir] for safe container browsing, returning [rootfsDir]
     * for empty/`.` paths and refusing symlinks or mountpoints pointing outside [rootfsDir].
     */
    fun resolveDirectoryInsideRootfs(rootfsDir: File, relPath: String): File {
        val clean = relPath.replace('\\', '/').trim('/')
        if (clean.isEmpty() || clean == ".") {
            val rootPath = rootfsDir.toPath().toAbsolutePath().normalize()
            require(
                Files.isDirectory(rootPath, LinkOption.NOFOLLOW_LINKS) &&
                    !Files.isSymbolicLink(rootPath) &&
                    !isForbiddenHostPath(rootPath)
            ) {
                "Invalid container root directory"
            }
            return rootfsDir
        }
        val resolved = resolvePathInsideRootfs(rootfsDir, clean, followFinalSymlink = true)
        val rp = resolved.toPath().toAbsolutePath().normalize()
        require(Files.isDirectory(rp, LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(rp)) {
            "Target is not an accessible container directory: $relPath"
        }
        val rootDev = runCatching { Os.lstat(rootfsDir.absolutePath).st_dev }.getOrNull()
        val dirDev = runCatching { Os.lstat(resolved.absolutePath).st_dev }.getOrNull()
        if (rootDev != null && dirDev != null) {
            require(rootDev == dirDev) { "Refusing to cross mount boundary into $relPath" }
        }
        val canonRoot = runCatching { rootfsDir.canonicalFile.toPath().normalize() }
            .getOrElse { rootfsDir.toPath().toAbsolutePath().normalize() }
        val canonDir = runCatching { resolved.canonicalFile.toPath().normalize() }.getOrElse { rp }
        require(canonDir.startsWith(canonRoot) && !isForbiddenHostPath(canonDir)) {
            "Directory escapes confined container root: $relPath"
        }
        return resolved
    }

    /**
     * Lists entries inside a container directory without EVER following host-escaping symlinks
     * or reading external directories like Download.
     */
    fun listDirectoryNoFollow(
        rootfsDir: File,
        relPath: String,
        allowedRoots: List<File>
    ): List<ContainerEntry> {
        require(isConfinedChild(rootfsDir, allowedRoots)) {
            "Container directory is outside allowed HyperVM root"
        }
        val targetDir = resolveDirectoryInsideRootfs(rootfsDir, relPath)
        val baseRel = relPath.replace('\\', '/').trim('/').let { if (it == ".") "" else it }
        val rootPath = rootfsDir.toPath().toAbsolutePath().normalize()
        val rootDev = runCatching { Os.lstat(rootfsDir.absolutePath).st_dev }.getOrNull()

        val children = targetDir.listFiles() ?: return emptyList()
        return children.map { child ->
            val cp = child.toPath().toAbsolutePath().normalize()
            val entryRel = if (baseRel.isEmpty()) child.name else "$baseRel/${child.name}"
            if (Files.isSymbolicLink(cp)) {
                val rawTarget = runCatching { Os.readlink(child.absolutePath) }.getOrNull()
                val internalTargetDir = if (rawTarget != null) {
                    runCatching {
                        val anchored = resolveSymlinkAnchoredInsideRoot(rootPath, cp, rawTarget)
                        val isRealDir = Files.isDirectory(anchored, LinkOption.NOFOLLOW_LINKS) &&
                            !Files.isSymbolicLink(anchored)
                        val sameDev = rootDev == null ||
                            runCatching { Os.lstat(anchored.toString()).st_dev == rootDev }.getOrDefault(false)
                        isRealDir && sameDev
                    }.getOrDefault(false)
                } else {
                    false
                }
                ContainerEntry(
                    name = child.name,
                    relPath = entryRel,
                    isDirectory = internalTargetDir,
                    isSymlink = true,
                    symlinkTarget = rawTarget,
                    isBlockedExternalLink = !internalTargetDir,
                    sizeBytes = 0L
                )
            } else {
                val isDir = Files.isDirectory(cp, LinkOption.NOFOLLOW_LINKS)
                val size = if (isDir) {
                    0L
                } else {
                    runCatching { Os.lstat(child.absolutePath).st_size.coerceAtLeast(0L) }
                        .getOrElse { child.length().coerceAtLeast(0L) }
                }
                ContainerEntry(
                    name = child.name,
                    relPath = entryRel,
                    isDirectory = isDir,
                    isSymlink = false,
                    symlinkTarget = null,
                    isBlockedExternalLink = false,
                    sizeBytes = size
                )
            }
        }.sortedWith(compareByDescending<ContainerEntry> { it.isDirectory }.thenBy { it.name.lowercase() })
    }

    /**
     * Deletes a single file, symlink, or directory strictly inside [rootfsDir], never unlinking the
     * container root itself and never following symlinks into external directories.
     */
    fun deleteContainerEntryNoFollow(
        rootfsDir: File,
        relPath: String,
        allowedRoots: List<File>
    ): Boolean {
        require(isConfinedChild(rootfsDir, allowedRoots)) {
            "Container root is outside allowed HyperVM directory"
        }
        val clean = relPath.replace('\\', '/').trim('/')
        if (clean.isEmpty() || clean == ".") return false

        val target = resolvePathInsideRootfs(rootfsDir, clean, followFinalSymlink = false)
        return deleteRecursivelyNoFollow(target, allowedRoots = listOf(rootfsDir))
    }

    /**
     * Rewrites dangerous host-pointing absolute symlinks inside a VM rootfs to rootfs-relative
     * targets, or returns `null` if the symlink attempts to escape the container rootfs into host
     * directories (`/sdcard`, `/data/media`, excessive `..`, NUL bytes, etc.).
     */
    fun sanitizeSymlinkTarget(relPathInRootfs: String, rawTarget: String): String? {
        if (rawTarget.isBlank() || rawTarget.indexOf('\u0000') >= 0) return null
        val cleanRel = relPathInRootfs.replace('\\', '/').trim('/')
        val cleanTarget = rawTarget.replace('\\', '/')

        if (AccessPolicy.FORBIDDEN_SYMLINK_GUEST_PREFIXES.any { prefix ->
                val p = prefix.trimEnd('/')
                cleanTarget == p || cleanTarget.startsWith("$p/")
            }
        ) {
            return null
        }

        val parentSegments = cleanRel.split('/').filter { it.isNotEmpty() && it != "." }
            .let { if (it.isNotEmpty()) it.dropLast(1) else emptyList() }
        val parentDepth = parentSegments.size
        val upPrefix = "../".repeat(parentDepth)

        // Rewrite container storage & IPC symlinks so host reads never dereference real `/sdcard` or `/data`.
        val externalStorageRewrite: String? = when {
            cleanTarget == "/sdcard" || cleanTarget == "/sdcard/" ||
                cleanTarget == "/storage/emulated/0" || cleanTarget == "/storage/emulated/0/" ||
                cleanTarget == "/storage/self/primary" || cleanTarget == "/storage/self/primary/" ||
                cleanTarget == "/mnt/sdcard" || cleanTarget == "/mnt/sdcard/" -> "${upPrefix}storage/emulated/0"
            cleanTarget.startsWith("/sdcard/") ->
                "${upPrefix}storage/emulated/0/" + cleanTarget.removePrefix("/sdcard/").trimStart('/')
            cleanTarget.startsWith("/storage/emulated/0/") ->
                "${upPrefix}storage/emulated/0/" + cleanTarget.removePrefix("/storage/emulated/0/").trimStart('/')
            cleanTarget.startsWith("/storage/self/primary/") ->
                "${upPrefix}storage/emulated/0/" + cleanTarget.removePrefix("/storage/self/primary/").trimStart('/')
            cleanTarget.startsWith("/mnt/sdcard/") ->
                "${upPrefix}storage/emulated/0/" + cleanTarget.removePrefix("/mnt/sdcard/").trimStart('/')
            cleanTarget == "/data/hypervm/fb0.shm" -> "${upPrefix}data/hypervm/fb0.shm"
            cleanTarget.startsWith("/data/hypervm/") ->
                "${upPrefix}data/hypervm/" + cleanTarget.removePrefix("/data/hypervm/").trimStart('/')
            else -> null
        }
        val candidate = externalStorageRewrite ?: cleanTarget

        if (candidate.startsWith("/")) {
            // Guest-absolute symlink target inside rootfs: verify normalized segments never escape `/`.
            var depth = 0
            for (seg in candidate.split('/')) {
                when (seg) {
                    "", "." -> Unit
                    ".." -> {
                        depth--
                        if (depth < 0) return null
                    }
                    else -> depth++
                }
            }
            return candidate
        }

        // Relative symlink: verify `..` never climbs above rootfs root (`depth < 0`).
        var depth = parentDepth
        for (seg in candidate.split('/')) {
            when (seg) {
                "", "." -> Unit
                ".." -> {
                    depth--
                    if (depth < 0) return null
                }
                else -> depth++
            }
        }
        return candidate
    }

    /**
     * Safely ensures directory [relDir] inside [rootDir] exists segment-by-segment without following
     * or overwriting any symbolic link.
     */
    fun ensureDirNoFollow(rootDir: File, relDir: String): File {
        val rootPath = rootDir.toPath().toAbsolutePath().normalize()
        require(!Files.isSymbolicLink(rootPath) && !isForbiddenHostPath(rootPath)) {
            "Invalid confined directory root: ${rootDir.absolutePath}"
        }
        if (!Files.exists(rootPath, LinkOption.NOFOLLOW_LINKS)) {
            rootDir.mkdirs()
        }
        val clean = relDir.replace('\\', '/').trim('/')
        if (clean.isEmpty() || clean == ".") {
            require(Files.isDirectory(rootPath, LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(rootPath)) {
                "Confined root is not a real directory: ${rootDir.absolutePath}"
            }
            return rootDir
        }
        var cur = rootPath
        for (seg in clean.split('/')) {
            if (seg.isEmpty() || seg == ".") continue
            require(seg != ".." && seg.indexOf('\u0000') < 0) {
                "Path traversal forbidden in ensureDirNoFollow: $relDir"
            }
            cur = cur.resolve(seg).normalize()
            require(cur.startsWith(rootPath)) { "Directory escaped rootfs: $relDir" }
            if (Files.isSymbolicLink(cur)) {
                throw SecurityException("Refusing to traverse symlink directory component: $cur")
            }
            if (!Files.exists(cur, LinkOption.NOFOLLOW_LINKS)) {
                cur.toFile().mkdir()
            }
            require(Files.isDirectory(cur, LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(cur)) {
                "Expected directory component at $cur"
            }
        }
        return cur.toFile()
    }

    /**
     * Unlinks any symlink at [linkFile] and creates a symlink to [target] safely without following
     * existing links.
     */
    fun createSymlinkNoFollow(linkFile: File, target: String) {
        if (target.isEmpty() || target.indexOf('\u0000') >= 0) return
        val parent = linkFile.parentFile
        if (parent != null) {
            if (Files.isSymbolicLink(parent.toPath())) return
            parent.mkdirs()
        }
        runCatching {
            Files.deleteIfExists(linkFile.toPath())
            Os.symlink(target, linkFile.absolutePath)
        }
    }

    fun deleteRecursivelyNoFollow(target: File, confinedRoot: File): Boolean =
        deleteRecursivelyNoFollow(
            target = target,
            allowedRoots = listOf(confinedRoot)
        )

    /**
     * Recursively deletes [target] without EVER dereferencing symlinks or crossing mountpoints.
     * Refuses to delete anything unless [allowedRoots] is non-empty and [target] is strictly
     * confined inside one of [allowedRoots].
     */
    fun deleteRecursivelyNoFollow(target: File, allowedRoots: List<File>): Boolean {
        if (allowedRoots.isEmpty() || !isConfinedChild(target, allowedRoots)) {
            return false
        }

        val rootPath = target.toPath().toAbsolutePath().normalize()
        if (isForbiddenHostPath(rootPath)) {
            return false
        }
        if (!Files.exists(rootPath, LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(rootPath)) {
            return true
        }
        if (Files.isSymbolicLink(rootPath)) {
            return runCatching { Files.deleteIfExists(rootPath) }.getOrDefault(false)
        }

        val rootDev: Long? = runCatching { Os.lstat(target.absolutePath).st_dev }.getOrNull()
        val canonRoot: Path = runCatching { target.canonicalFile.toPath().normalize() }
            .getOrElse { rootPath }
        if (isForbiddenHostPath(canonRoot)) {
            return false
        }

        fun deleteEntry(entry: File): Boolean {
            val p = entry.toPath().toAbsolutePath().normalize()
            if (!p.startsWith(rootPath) || isForbiddenHostPath(p)) return false

            // CRITICAL: always unlink symlinks immediately without ever descending into targets.
            if (Files.isSymbolicLink(p)) {
                return runCatching { Files.deleteIfExists(p) || entry.delete() }.getOrDefault(false)
            }

            if (Files.isDirectory(p, LinkOption.NOFOLLOW_LINKS)) {
                val entryDev = runCatching { Os.lstat(entry.absolutePath).st_dev }.getOrNull()
                if (rootDev != null && entryDev != null && entryDev != rootDev) {
                    // Do not cross filesystem/bind-mount boundaries.
                    return false
                }
                val entryCanon = runCatching { entry.canonicalFile.toPath().normalize() }.getOrElse { p }
                if (!entryCanon.startsWith(canonRoot) || isForbiddenHostPath(entryCanon)) {
                    return false
                }
                val children = entry.listFiles()
                if (children != null) {
                    for (child in children) {
                        deleteEntry(child)
                    }
                }
            }

            return runCatching { Files.deleteIfExists(p) || entry.delete() }.getOrDefault(false)
        }

        return deleteEntry(target)
    }

    /**
     * Recursively copies [srcDir] to an isolated [dstDir] without EVER following symlinks,
     * preserving symlinks as symlinks (and sanitizing host storage links), preserving POSIX file
     * permissions, and skipping transient runtime sockets/FIFOs/device nodes.
     */
    fun copyDirectoryNoFollow(srcDir: File, dstDir: File, confinedRoot: File) {
        copyDirectoryNoFollow(
            srcDir = srcDir,
            dstDir = dstDir,
            allowedDstRoots = listOf(confinedRoot)
        )
    }

    fun copyDirectoryNoFollow(
        srcDir: File,
        dstDir: File,
        allowedDstRoots: List<File>,
        allowedSrcRoots: List<File> = emptyList()
    ) {
        val srcPath = srcDir.toPath().toAbsolutePath().normalize()
        val dstPath = dstDir.toPath().toAbsolutePath().normalize()

        require(allowedDstRoots.isNotEmpty()) {
            "Destination allowed roots must be specified for container clone"
        }
        require(!isForbiddenHostPath(srcPath) && !isForbiddenHostPath(dstPath)) {
            "Refusing clone across external or system storage paths"
        }
        require(Files.exists(srcPath, LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(srcPath)) {
            "Source VM rootfs does not exist or is a symlink: ${srcDir.absolutePath}"
        }
        require(Files.isDirectory(srcPath, LinkOption.NOFOLLOW_LINKS)) {
            "Source VM rootfs is not a directory: ${srcDir.absolutePath}"
        }
        if (allowedSrcRoots.isNotEmpty()) {
            require(isConfinedChild(srcDir, allowedSrcRoots)) {
                "Source VM directory must reside inside HyperVM"
            }
        }
        require(srcPath != dstPath && !dstPath.startsWith(srcPath) && !srcPath.startsWith(dstPath)) {
            "Destination directory overlaps source directory"
        }
        require(isConfinedChild(dstDir, allowedDstRoots)) {
            "Destination VM directory must reside inside HyperVM/vms"
        }

        if (Files.exists(dstPath, LinkOption.NOFOLLOW_LINKS) || Files.isSymbolicLink(dstPath)) {
            deleteRecursivelyNoFollow(dstDir, allowedDstRoots)
        }
        dstDir.mkdirs()

        val canonSrcRoot: Path = runCatching { srcDir.canonicalFile.toPath().normalize() }.getOrElse { srcPath }
        val rootDev: Long? = runCatching { Os.lstat(srcDir.absolutePath).st_dev }.getOrNull()
        val buf = ByteArray(64 * 1024)

        fun copyEntry(src: File, dst: File, relPath: String) {
            val sp = src.toPath().toAbsolutePath().normalize()
            if (!sp.startsWith(srcPath) || isForbiddenHostPath(sp)) return

            if (Files.isSymbolicLink(sp)) {
                val rawTarget = runCatching { Os.readlink(src.absolutePath) }.getOrNull() ?: return
                val safeTarget = sanitizeSymlinkTarget(relPath, rawTarget) ?: return
                createSymlinkNoFollow(dst, safeTarget)
                return
            }

            val st = runCatching { Os.lstat(src.absolutePath) }.getOrNull()
            val ftype = st?.let { it.st_mode and OsConstants.S_IFMT }

            when (ftype) {
                OsConstants.S_IFDIR -> {
                    if (rootDev != null && st.st_dev != rootDev) {
                        return
                    }
                    val entryCanon = runCatching { src.canonicalFile.toPath().normalize() }.getOrElse { sp }
                    if (!entryCanon.startsWith(canonSrcRoot) || isForbiddenHostPath(entryCanon)) {
                        return
                    }
                    if (Files.isSymbolicLink(dst.toPath())) return
                    dst.mkdirs()
                    src.listFiles()?.forEach { child ->
                        val childRel = if (relPath.isEmpty()) child.name else "$relPath/${child.name}"
                        copyEntry(child, File(dst, child.name), childRel)
                    }
                    runCatching { Os.chmod(dst.absolutePath, st.st_mode and 0x1FF) }
                }

                OsConstants.S_IFREG -> {
                    val dstParent = dst.parentFile ?: return
                    if (Files.isSymbolicLink(dstParent.toPath())) return
                    dstParent.mkdirs()
                    Files.deleteIfExists(dst.toPath())
                    FileInputStream(src).use { input ->
                        FileOutputStream(dst).use { output ->
                            while (true) {
                                val n = input.read(buf)
                                if (n <= 0) break
                                output.write(buf, 0, n)
                            }
                        }
                    }
                    runCatching { Os.chmod(dst.absolutePath, st.st_mode and 0x1FF) }
                }

                null -> {
                    if (Files.isDirectory(sp, LinkOption.NOFOLLOW_LINKS)) {
                        if (Files.isSymbolicLink(dst.toPath())) return
                        dst.mkdirs()
                        src.listFiles()?.forEach { child ->
                            val childRel = if (relPath.isEmpty()) child.name else "$relPath/${child.name}"
                            copyEntry(child, File(dst, child.name), childRel)
                        }
                    } else if (Files.isRegularFile(sp, LinkOption.NOFOLLOW_LINKS)) {
                        val dstParent = dst.parentFile ?: return
                        if (Files.isSymbolicLink(dstParent.toPath())) return
                        dstParent.mkdirs()
                        Files.deleteIfExists(dst.toPath())
                        FileInputStream(src).use { input ->
                            FileOutputStream(dst).use { output ->
                                while (true) {
                                    val n = input.read(buf)
                                    if (n <= 0) break
                                    output.write(buf, 0, n)
                                }
                            }
                        }
                    }
                }

                else -> {
                    // Skip sockets, FIFOs, char/block devices cleanly (recreated at runtime).
                }
            }
        }

        srcDir.listFiles()?.forEach { child ->
            copyEntry(child, File(dstDir, child.name), child.name)
        }
    }

    /**
     * Computes directory size in bytes without following symlinks or crossing mountpoints.
     */
    fun calculateDirectorySizeBytesNoFollow(rootDir: File): Long {
        val rootPath = rootDir.toPath().toAbsolutePath().normalize()
        if (isForbiddenHostPath(rootPath) ||
            !Files.exists(rootPath, LinkOption.NOFOLLOW_LINKS) ||
            Files.isSymbolicLink(rootPath) ||
            !Files.isDirectory(rootPath, LinkOption.NOFOLLOW_LINKS)
        ) {
            return 0L
        }

        val rootDev: Long? = runCatching { Os.lstat(rootDir.absolutePath).st_dev }.getOrNull()
        var total = 0L

        fun walk(dir: File) {
            val children = dir.listFiles() ?: return
            for (child in children) {
                val cp = child.toPath()
                if (Files.isSymbolicLink(cp)) continue

                val st = runCatching { Os.lstat(child.absolutePath) }.getOrNull()
                if (st != null) {
                    val ftype = st.st_mode and OsConstants.S_IFMT
                    if (ftype == OsConstants.S_IFDIR) {
                        if (rootDev == null || st.st_dev == rootDev) {
                            walk(child)
                        }
                    } else if (ftype == OsConstants.S_IFREG) {
                        total += st.st_size.coerceAtLeast(0L)
                    }
                } else if (Files.isDirectory(cp, LinkOption.NOFOLLOW_LINKS)) {
                    walk(child)
                } else if (Files.isRegularFile(cp, LinkOption.NOFOLLOW_LINKS)) {
                    total += child.length().coerceAtLeast(0L)
                }
            }
        }

        walk(rootDir)
        return total
    }
}
