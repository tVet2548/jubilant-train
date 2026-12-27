package com.hypervm.core

import android.system.Os
import java.io.File
import java.io.FileOutputStream
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Pure-Kotlin read-only ext4 image extractor so Android rootfs images (.img)
 * can be unpacked completely in userspace on non-rooted devices without loop-mounting.
 */
object Ext4Extractor {

    private const val EXT4_SUPER_MAGIC = 0xEF53
    private const val EXT4_EXTENT_MAGIC = 0xF30A
    private const val EXT4_EXTENTS_FL = 0x80000
    private const val EXT4_FEATURE_INCOMPAT_64BIT = 0x80

    private const val S_IFMT = 0xF000
    private const val S_IFDIR = 0x4000
    private const val S_IFREG = 0x8000
    private const val S_IFLNK = 0xA000

    private data class SuperBlock(
        val inodesCount: Long,
        val blockSize: Int,
        val blocksPerGroup: Long,
        val inodesPerGroup: Long,
        val inodeSize: Int,
        val descSize: Int,
        val has64Bit: Boolean,
        val gdtOffset: Long
    )

    private data class InodeInfo(
        val mode: Int,
        val size: Long,
        val blocksLo: Long,
        val flags: Int,
        val iBlock: ByteArray
    )

    private data class ExtentRun(
        val logicalBlock: Long,
        val physicalBlock: Long,
        val blockCount: Int,
        val uninitialized: Boolean
    )

    fun isExt4Image(imgFile: File): Boolean {
        if (!imgFile.exists() || imgFile.length() < 2048L) return false
        return runCatching {
            RandomAccessFile(imgFile, "r").use { raf ->
                raf.seek(1024L + 0x38L)
                val b0 = raf.read()
                val b1 = raf.read()
                ((b1 shl 8) or b0) == EXT4_SUPER_MAGIC
            }
        }.getOrDefault(false)
    }

    fun extract(imgFile: File, destDir: File, onProgress: (Int) -> Unit = {}) {
        val destPath = destDir.toPath().toAbsolutePath().normalize()
        require(
            !SafeFs.isForbiddenHostPath(destPath) &&
                !java.nio.file.Files.isSymbolicLink(destPath)
        ) {
            "Refusing ext4 extraction into unsafe or symlinked directory: ${destDir.absolutePath}"
        }
        destDir.mkdirs()
        RandomAccessFile(imgFile, "r").use { raf ->
            val sb = readSuperBlock(raf)
            val visitedDirs = HashSet<Long>()
            val totalHint = sb.inodesCount.coerceAtLeast(1000L)
            var processed = 0L

            fun tick() {
                processed++
                if (processed % 200L == 0L) {
                    val pct = ((processed * 90L) / totalHint).toInt().coerceIn(5, 95)
                    onProgress(pct)
                }
            }

            fun visitEntries(dirInode: InodeInfo, visit: (String, Long) -> Unit) {
                val dirBytes = readInodeBytes(raf, sb, dirInode)
                val buf = ByteBuffer.wrap(dirBytes).order(ByteOrder.LITTLE_ENDIAN)
                var pos = 0
                while (pos + 8 <= dirBytes.size) {
                    val entryIno = buf.getInt(pos).toLong() and 0xFFFFFFFFL
                    val recLen = buf.getShort(pos + 4).toInt() and 0xFFFF
                    if (recLen < 8 || pos + recLen > dirBytes.size) break
                    val nameLen = dirBytes[pos + 6].toInt() and 0xFF
                    if (entryIno != 0L && nameLen > 0 && nameLen <= recLen - 8) {
                        val name = String(dirBytes, pos + 8, nameLen, Charsets.UTF_8)
                        if (name != "." && name != ".." && name != "lost+found" &&
                            '/' !in name && '\\' !in name && '\u0000' !in name
                        ) visit(name, entryIno)
                    }
                    pos += recLen
                }
            }

            fun extractDirectory(dirIno: Long, outDir: File, curRelPath: String) {
                if (!visitedDirs.add(dirIno)) return
                val outPath = outDir.toPath().toAbsolutePath().normalize()
                if (java.nio.file.Files.isSymbolicLink(outPath) || !outPath.startsWith(destPath)) return
                outDir.mkdirs()
                val dirInode = readInode(raf, sb, dirIno)
                if ((dirInode.mode and S_IFMT) != S_IFDIR) return

                visitEntries(dirInode) { name, entryIno ->
                    tick()
                    val childInode = readInode(raf, sb, entryIno)
                    val childType = childInode.mode and S_IFMT
                    val entryRel = if (curRelPath.isEmpty()) name else "$curRelPath/$name"
                    val outFile = File(outDir, name)
                    val childPath = outFile.toPath().toAbsolutePath().normalize()
                    if (childPath.startsWith(destPath)) {
                        when (childType) {
                            S_IFDIR -> {
                                extractDirectory(entryIno, outFile, entryRel)
                                applyMode(outFile, childInode.mode)
                            }
                            S_IFLNK -> {
                                val target = readSymlinkTarget(raf, sb, childInode)
                                createSymlinkSafe(outFile, entryRel, target)
                            }
                            S_IFREG -> {
                                writeRegularFile(raf, sb, childInode, outFile)
                                applyMode(outFile, childInode.mode)
                            }
                        }
                    }
                }
            }

            // Some GSIs contain the system partition contents at the filesystem root.
            // Use the final guest path during extraction so relative symlinks are correct.
            var hasSystemDir = false
            var hasBinDir = false
            var hasBuildProp = false
            visitEntries(readInode(raf, sb, 2L)) { name, inode ->
                when (name) {
                    "system" -> hasSystemDir = (readInode(raf, sb, inode).mode and S_IFMT) == S_IFDIR
                    "bin" -> hasBinDir = (readInode(raf, sb, inode).mode and S_IFMT) == S_IFDIR
                    "build.prop" -> hasBuildProp = (readInode(raf, sb, inode).mode and S_IFMT) == S_IFREG
                }
            }
            if (!hasSystemDir && hasBinDir && hasBuildProp) {
                extractDirectory(2L, SafeFs.ensureDirNoFollow(destDir, "system"), "system")
            } else {
                extractDirectory(2L, destDir, "")
            }
            onProgress(100)
        }
    }

    private fun readSuperBlock(raf: RandomAccessFile): SuperBlock {
        val raw = ByteArray(1024)
        raf.seek(1024L)
        raf.readFully(raw)
        val buf = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN)
        val magic = buf.getShort(0x38).toInt() and 0xFFFF
        require(magic == EXT4_SUPER_MAGIC) {
            "Not a valid ext4 filesystem image (magic=0x${magic.toString(16)})"
        }

        val inodesCount = buf.getInt(0x00).toLong() and 0xFFFFFFFFL
        val logBlockSize = buf.getInt(0x18)
        val blockSize = 1024 shl logBlockSize.coerceIn(0, 6)
        val blocksPerGroup = buf.getInt(0x20).toLong() and 0xFFFFFFFFL
        val inodesPerGroup = buf.getInt(0x28).toLong() and 0xFFFFFFFFL
        val revLevel = buf.getInt(0x4C)
        val inodeSize = if (revLevel >= 1) (buf.getShort(0x58).toInt() and 0xFFFF) else 128
        val incompat = buf.getInt(0x60)
        val has64Bit = (incompat and EXT4_FEATURE_INCOMPAT_64BIT) != 0
        val descSize = if (has64Bit) maxOf(32, buf.getShort(0xFE).toInt() and 0xFFFF) else 32
        val gdtOffset = if (blockSize == 1024) 2048L else blockSize.toLong()

        return SuperBlock(
            inodesCount = inodesCount,
            blockSize = blockSize,
            blocksPerGroup = blocksPerGroup,
            inodesPerGroup = inodesPerGroup,
            inodeSize = maxOf(128, inodeSize),
            descSize = descSize,
            has64Bit = has64Bit,
            gdtOffset = gdtOffset
        )
    }

    private fun readInodeTableBlock(raf: RandomAccessFile, sb: SuperBlock, group: Long): Long {
        val desc = ByteArray(sb.descSize)
        raf.seek(sb.gdtOffset + group * sb.descSize)
        raf.readFully(desc)
        val buf = ByteBuffer.wrap(desc).order(ByteOrder.LITTLE_ENDIAN)
        val lo = buf.getInt(0x08).toLong() and 0xFFFFFFFFL
        val hi = if (sb.has64Bit && sb.descSize >= 64) (buf.getInt(0x28).toLong() and 0xFFFFFFFFL) else 0L
        return (hi shl 32) or lo
    }

    private fun readInode(raf: RandomAccessFile, sb: SuperBlock, ino: Long): InodeInfo {
        val group = (ino - 1L) / sb.inodesPerGroup
        val idx = (ino - 1L) % sb.inodesPerGroup
        val tableBlock = readInodeTableBlock(raf, sb, group)
        val offset = tableBlock * sb.blockSize + idx * sb.inodeSize

        val raw = ByteArray(sb.inodeSize)
        raf.seek(offset)
        raf.readFully(raw)
        val buf = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN)

        val mode = buf.getShort(0x00).toInt() and 0xFFFF
        val sizeLo = buf.getInt(0x04).toLong() and 0xFFFFFFFFL
        val blocksLo = buf.getInt(0x1C).toLong() and 0xFFFFFFFFL
        val flags = buf.getInt(0x20)
        val sizeHi = if ((mode and S_IFMT) == S_IFREG) (buf.getInt(0x6C).toLong() and 0xFFFFFFFFL) else 0L
        val fullSize = (sizeHi shl 32) or sizeLo
        val iBlock = raw.copyOfRange(0x28, 0x64)

        return InodeInfo(mode, fullSize, blocksLo, flags, iBlock)
    }

    private fun collectExtents(raf: RandomAccessFile, sb: SuperBlock, nodeBytes: ByteArray, out: MutableList<ExtentRun>) {
        val buf = ByteBuffer.wrap(nodeBytes).order(ByteOrder.LITTLE_ENDIAN)
        val magic = buf.getShort(0).toInt() and 0xFFFF
        if (magic != EXT4_EXTENT_MAGIC) return
        val entries = buf.getShort(2).toInt() and 0xFFFF
        val depth = buf.getShort(6).toInt() and 0xFFFF

        if (depth == 0) {
            for (i in 0 until entries) {
                val off = 12 + i * 12
                if (off + 12 > nodeBytes.size) break
                val eeBlock = buf.getInt(off).toLong() and 0xFFFFFFFFL
                val eeLenRaw = buf.getShort(off + 4).toInt() and 0xFFFF
                val uninit = eeLenRaw > 32768
                val eeLen = if (uninit) eeLenRaw - 32768 else eeLenRaw
                val eeStartHi = buf.getShort(off + 6).toLong() and 0xFFFFL
                val eeStartLo = buf.getInt(off + 8).toLong() and 0xFFFFFFFFL
                val eeStart = (eeStartHi shl 32) or eeStartLo
                out.add(ExtentRun(eeBlock, eeStart, eeLen, uninit))
            }
        } else {
            val childBuf = ByteArray(sb.blockSize)
            for (i in 0 until entries) {
                val off = 12 + i * 12
                if (off + 12 > nodeBytes.size) break
                val leafLo = buf.getInt(off + 4).toLong() and 0xFFFFFFFFL
                val leafHi = buf.getShort(off + 8).toLong() and 0xFFFFL
                val childBlock = (leafHi shl 32) or leafLo
                raf.seek(childBlock * sb.blockSize)
                raf.readFully(childBuf)
                collectExtents(raf, sb, childBuf, out)
            }
        }
    }

    private fun collectLegacyBlocks(raf: RandomAccessFile, sb: SuperBlock, iBlock: ByteArray, out: MutableList<Long>) {
        val buf = ByteBuffer.wrap(iBlock).order(ByteOrder.LITTLE_ENDIAN)
        val ptrsPerBlock = sb.blockSize / 4

        fun readIndirect(blockNum: Long, level: Int) {
            if (blockNum == 0L) {
                var span = 1L
                repeat(level) { span *= ptrsPerBlock }
                repeat(span.toInt().coerceAtMost(65536)) { out.add(0L) }
                return
            }
            val raw = ByteArray(sb.blockSize)
            raf.seek(blockNum * sb.blockSize)
            raf.readFully(raw)
            val ib = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN)
            for (i in 0 until ptrsPerBlock) {
                val ptr = ib.getInt(i * 4).toLong() and 0xFFFFFFFFL
                if (level == 1) {
                    out.add(ptr)
                } else {
                    readIndirect(ptr, level - 1)
                }
            }
        }

        for (i in 0 until 12) {
            out.add(buf.getInt(i * 4).toLong() and 0xFFFFFFFFL)
        }
        val ind1 = buf.getInt(12 * 4).toLong() and 0xFFFFFFFFL
        if (ind1 != 0L) readIndirect(ind1, 1)
        val ind2 = buf.getInt(13 * 4).toLong() and 0xFFFFFFFFL
        if (ind2 != 0L) readIndirect(ind2, 2)
        val ind3 = buf.getInt(14 * 4).toLong() and 0xFFFFFFFFL
        if (ind3 != 0L) readIndirect(ind3, 3)
    }

    private fun streamInodeData(
        raf: RandomAccessFile,
        sb: SuperBlock,
        inode: InodeInfo,
        onChunk: (ByteArray, Int) -> Unit
    ) {
        if (inode.size <= 0L) return
        val blockBuf = ByteArray(sb.blockSize)
        val zeroBuf = ByteArray(sb.blockSize)
        var remaining = inode.size

        if ((inode.flags and EXT4_EXTENTS_FL) != 0) {
            val extents = mutableListOf<ExtentRun>()
            collectExtents(raf, sb, inode.iBlock, extents)
            extents.sortBy { it.logicalBlock }

            var curLogical = 0L
            for (run in extents) {
                if (remaining <= 0L) break
                while (curLogical < run.logicalBlock && remaining > 0L) {
                    val toWrite = minOf(remaining, sb.blockSize.toLong()).toInt()
                    onChunk(zeroBuf, toWrite)
                    remaining -= toWrite
                    curLogical++
                }
                for (b in 0 until run.blockCount) {
                    if (remaining <= 0L) break
                    val toWrite = minOf(remaining, sb.blockSize.toLong()).toInt()
                    if (run.uninitialized || run.physicalBlock == 0L) {
                        onChunk(zeroBuf, toWrite)
                    } else {
                        raf.seek((run.physicalBlock + b) * sb.blockSize)
                        raf.readFully(blockBuf, 0, toWrite)
                        onChunk(blockBuf, toWrite)
                    }
                    remaining -= toWrite
                    curLogical++
                }
            }
            while (remaining > 0L) {
                val toWrite = minOf(remaining, sb.blockSize.toLong()).toInt()
                onChunk(zeroBuf, toWrite)
                remaining -= toWrite
            }
        } else {
            val blocks = mutableListOf<Long>()
            collectLegacyBlocks(raf, sb, inode.iBlock, blocks)
            for (blk in blocks) {
                if (remaining <= 0L) break
                val toWrite = minOf(remaining, sb.blockSize.toLong()).toInt()
                if (blk == 0L) {
                    onChunk(zeroBuf, toWrite)
                } else {
                    raf.seek(blk * sb.blockSize)
                    raf.readFully(blockBuf, 0, toWrite)
                    onChunk(blockBuf, toWrite)
                }
                remaining -= toWrite
            }
        }
    }

    private fun readInodeBytes(raf: RandomAccessFile, sb: SuperBlock, inode: InodeInfo): ByteArray {
        val len = inode.size.coerceIn(0L, 64L * 1024L * 1024L).toInt()
        val out = ByteArray(len)
        var offset = 0
        streamInodeData(raf, sb, inode) { chunk, count ->
            val n = minOf(count, len - offset)
            if (n > 0) {
                System.arraycopy(chunk, 0, out, offset, n)
                offset += n
            }
        }
        return out
    }

    private fun readSymlinkTarget(raf: RandomAccessFile, sb: SuperBlock, inode: InodeInfo): String {
        val usesExtents = (inode.flags and EXT4_EXTENTS_FL) != 0
        if (!usesExtents && inode.blocksLo == 0L && inode.size in 1L..60L) {
            return String(inode.iBlock, 0, inode.size.toInt(), Charsets.UTF_8)
        }
        return String(readInodeBytes(raf, sb, inode), Charsets.UTF_8).trimEnd('\u0000')
    }

    private fun writeRegularFile(
        raf: RandomAccessFile,
        sb: SuperBlock,
        inode: InodeInfo,
        outFile: File
    ) {
        val parent = outFile.parentFile ?: return
        if (java.nio.file.Files.isSymbolicLink(parent.toPath())) return
        parent.mkdirs()
        runCatching { java.nio.file.Files.deleteIfExists(outFile.toPath()) }
        FileOutputStream(outFile).use { fos ->
            streamInodeData(raf, sb, inode) { buf, len ->
                fos.write(buf, 0, len)
            }
        }
    }

    private fun createSymlinkSafe(linkFile: File, relPathInRootfs: String, target: String) {
        if (target.isEmpty()) return
        val safeTarget = SafeFs.sanitizeSymlinkTarget(relPathInRootfs, target) ?: return
        SafeFs.createSymlinkNoFollow(linkFile, safeTarget)
    }

    private fun applyMode(file: File, mode: Int) {
        val perm = mode and 0x1FF
        runCatching {
            Os.chmod(file.absolutePath, perm)
        }.onFailure {
            if ((perm and 0b001001001) != 0) {
                file.setExecutable(true, false)
            }
        }
    }
}
