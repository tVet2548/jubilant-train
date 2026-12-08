package com.hypervm.model

import com.hypervm.core.ContainerEntry

enum class AppLanguage(val code: String) {
    VI("vi"),
    EN("en")
}

enum class VmResolution(val width: Int, val height: Int) {
    HD_PLUS(720, 1440),
    QHD_PLUS(1440, 2880)
}

enum class AppRoute {
    ONBOARDING,
    DASHBOARD,
    VM_RUNNER,
    SETTINGS
}

enum class MindTheGappsTarget(
    val profileKey: String,
    val versionKey: String,
    val androidVersion: String,
    val displayTitle: String,
    val sdkLevel: Int,
    val repoSlug: String,
    val assetPrefix: String,
    val gmsVersionProp: String
) {
    ANDROID_9(
        profileKey = "los16",
        versionKey = "9.0.0",
        androidVersion = "Android 9 (Pie)",
        displayTitle = "MindTheGApps 9.0 (ARM64)",
        sdkLevel = 28,
        repoSlug = "MindTheGapps/9.0.0-arm64",
        assetPrefix = "MindTheGapps-9.0.0-arm64",
        gmsVersionProp = "9.0"
    ),
    ANDROID_11(
        profileKey = "los18",
        versionKey = "11.0.0",
        androidVersion = "Android 11",
        displayTitle = "MindTheGApps 11.0 (ARM64)",
        sdkLevel = 30,
        repoSlug = "MindTheGapps/11.0.0-arm64",
        assetPrefix = "MindTheGapps-11.0.0-arm64",
        gmsVersionProp = "11.0"
    ),
    ANDROID_12L(
        profileKey = "los19_gapps",
        versionKey = "12.1.0",
        androidVersion = "Android 12L",
        displayTitle = "MindTheGApps 12.1 (ARM64)",
        sdkLevel = 32,
        repoSlug = "MindTheGapps/12.1.0-arm64",
        assetPrefix = "MindTheGapps-12.1.0-arm64",
        gmsVersionProp = "12.1"
    )
}

data class VmSettings(
    val language: AppLanguage = AppLanguage.VI,
    val darkMode: Boolean = true,
    val floatingBallOpacity: Float = 0.85f,
    val cpuCores: Int = 4,
    val ramMb: Int = 2048,
    val antiLagSwap: Boolean = true,
    val resolution: VmResolution = VmResolution.HD_PLUS,
    val targetFps: Int = 60,
    val guestRootEnabled: Boolean = true,
    val spoofModel: String = "Xiaomi 14 Pro",
    val shareWifi: Boolean = true,
    val shareCamera: Boolean = true,
    val shareMic: Boolean = true,
    val shareGps: Boolean = true,
    val shareClipboard: Boolean = true
)

data class VmInstance(
    val id: String,
    val name: String,
    val profileTag: String,
    val androidVersion: String,
    val rootfsPath: String,
    val sizeMb: Long,
    val hasGapps: Boolean,
    val hasMagisk: Boolean,
    val isRunning: Boolean = false
)

data class HostResources(
    val freeRamGb: Float = 2.4f,
    val totalRamGb: Float = 6.0f,
    val freeStorageGb: Float = 42.0f,
    val totalStorageGb: Float = 128.0f,
    val hasRoot: Boolean = false,
    val hasStoragePermission: Boolean = false,
    val hasOverlayPermission: Boolean = false,
    val hasWifiConnected: Boolean = false
)

data class RomImportState(
    val isImporting: Boolean = false,
    val progressPercent: Int = 0,
    val currentFileName: String = "",
    val completedVmId: String? = null,
    val errorMessage: String? = null
)

data class GappsModUiState(
    val isVisible: Boolean = false,
    val targetVm: VmInstance? = null,
    val selectedTarget: MindTheGappsTarget = MindTheGappsTarget.ANDROID_9,
    val isBusy: Boolean = false,
    val progressPercent: Int = 0,
    val statusText: String = "",
    val releaseFileName: String = "",
    val releaseSizeMb: Long = 0L,
    val cachedZipPath: String? = null,
    val errorMessage: String? = null
)

data class ContainerExplorerUiState(
    val isVisible: Boolean = false,
    val vm: VmInstance? = null,
    val currentRelPath: String = "",
    val entries: List<ContainerEntry> = emptyList(),
    val isLoading: Boolean = false,
    val errorMessage: String? = null
)
