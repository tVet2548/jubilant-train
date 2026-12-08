package com.hypervm.core

import android.content.Context
import java.io.File

/**
 * Convenience entry points backed by [StorageManager] so every component uses
 * `Context.getDataDir()/HyperVM` as the single confined root directory.
 */
object HyperVmPaths {

    const val ROOT_DIR_NAME = StorageManager.ROOT_DIR_NAME

    fun rootDir(context: Context): File =
        StorageManager(context).getRootDirectory()

    fun vmsDir(context: Context): File =
        StorageManager(context).getVmsDirectory()

    fun gappsDir(context: Context): File =
        StorageManager(context).getGappsDirectory()

    fun stagingDir(context: Context): File =
        StorageManager(context).getStagingDirectory()

    fun logsDir(context: Context): File =
        StorageManager(context).getLogsDirectory()

    fun legacyFilesHyperVmVmsDir(context: Context): File =
        File(File(context.filesDir, ROOT_DIR_NAME), "vms")

    fun legacyVmsDir(context: Context): File =
        File(context.filesDir, "vms")

    fun allowedVmRoots(context: Context): List<File> =
        StorageManager(context).allowedVmRoots(includeLegacy = true)
}
