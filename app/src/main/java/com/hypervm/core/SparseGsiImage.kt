package com.hypervm.core

import java.io.File
import java.io.RandomAccessFile

/** Expands an Android sparse system image without requiring a mounted block device. */
internal object SparseGsiImage {
    private const val MAGIC = 0xed26ff3aL
    private const val MAX_IMAGE_BYTES = 32L * 1024 * 1024 * 1024

    private fun RandomAccessFile.u16(): Int = java.lang.Short.reverseBytes(readShort()).toInt() and 0xffff
    private fun RandomAccessFile.u32(): Long = Integer.reverseBytes(readInt()).toLong() and 0xffffffffL

    fun isSparse(image: File): Boolean = RandomAccessFile(image, "r").use {
        it.length() >= 4 && it.u32() == MAGIC
    }

    fun expand(image: File, raw: File) {
        RandomAccessFile(image, "r").use { input ->
            RandomAccessFile(raw, "rw").use { output ->
                require(input.u32() == MAGIC && input.u16() == 1) { "Unsupported Android sparse image" }
                input.u16() // minor version
                val headerSize = input.u16()
                val chunkHeaderSize = input.u16()
                val blockSize = input.u32()
                val totalBlocks = input.u32()
                val totalChunks = input.u32()
                input.u32() // optional image checksum
                require(headerSize >= 28 && chunkHeaderSize >= 12 && blockSize > 0 &&
                    blockSize % 4 == 0L && totalBlocks in 1..(MAX_IMAGE_BYTES / blockSize) &&
                    headerSize <= input.length() &&
                    totalChunks <= (input.length() - headerSize) / chunkHeaderSize
                ) { "Invalid Android sparse image header" }

                input.seek(headerSize.toLong())
                output.setLength(0)
                var writtenBlocks = 0L
                val buffer = ByteArray(256 * 1024)
                var index = 0L
                while (index++ < totalChunks) {
                    val chunkStart = input.filePointer
                    val type = input.u16()
                    input.u16() // reserved
                    val blocks = input.u32()
                    val chunkSize = input.u32()
                    require(blocks <= totalBlocks - writtenBlocks && chunkSize >= chunkHeaderSize &&
                        chunkSize <= input.length() - chunkStart
                    ) { "Invalid Android sparse image chunk" }
                    val payloadSize = chunkSize - chunkHeaderSize
                    var bytes = blocks * blockSize
                    input.seek(chunkStart + chunkHeaderSize)
                    when (type) {
                        0xcac1 -> {
                            require(payloadSize == bytes) { "Wrong raw chunk length" }
                            while (bytes > 0) {
                                val count = minOf(bytes, buffer.size.toLong()).toInt()
                                input.readFully(buffer, 0, count)
                                output.write(buffer, 0, count)
                                bytes -= count
                            }
                        }
                        0xcac2 -> {
                            require(payloadSize == 4L) { "Wrong fill chunk length" }
                            val pattern = ByteArray(4)
                            input.readFully(pattern)
                            for (i in buffer.indices) buffer[i] = pattern[i % 4]
                            while (bytes > 0) {
                                val count = minOf(bytes, buffer.size.toLong()).toInt()
                                output.write(buffer, 0, count)
                                bytes -= count
                            }
                        }
                        0xcac3 -> {
                            require(payloadSize == 0L) { "Wrong empty chunk length" }
                            output.seek(output.filePointer + bytes)
                        }
                        0xcac4 -> {
                            require(blocks == 0L && payloadSize == 4L) { "Wrong checksum chunk length" }
                            input.u32() // optional checksum; the ext4 reader consumes the expanded data
                        }
                        else -> throw IllegalArgumentException("Unsupported Android sparse image chunk")
                    }
                    writtenBlocks += blocks
                }
                require(writtenBlocks == totalBlocks) { "Android sparse image is incomplete" }
                output.setLength(totalBlocks * blockSize)
            }
        }
    }
}
