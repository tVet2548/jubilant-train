package com.hypervm.model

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
    val hasOverlayPermission: Boolean = false
)

data class RomImportState(
    val isImporting: Boolean = false,
    val progressPercent: Int = 0,
    val currentFileName: String = "",
    val completedVmId: String? = null,
    val errorMessage: String? = null
)
