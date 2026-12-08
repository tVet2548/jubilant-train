package com.hypervm.data

import android.Manifest
import android.app.ActivityManager
import android.content.Context
import android.content.pm.PackageManager
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.os.StatFs
import android.provider.Settings
import androidx.core.content.ContextCompat
import com.hypervm.core.ContainerEntry
import com.hypervm.core.NativeEngine
import com.hypervm.core.RomExtractor
import com.hypervm.core.SafeFs
import com.hypervm.core.StorageManager
import com.hypervm.model.AppLanguage
import com.hypervm.model.HostResources
import com.hypervm.model.VmInstance
import com.hypervm.model.VmResolution
import com.hypervm.model.VmSettings
import java.nio.file.Files
import java.nio.file.LinkOption
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.util.UUID

class VmRepository(private val context: Context) {

    private val prefs = context.getSharedPreferences("hypervm_prefs", Context.MODE_PRIVATE)
    private val storageManager = StorageManager(context)
    private val vmsRootDir: File
        get() = storageManager.getVmsDirectory()

    fun isOnboardingDone(): Boolean = prefs.getBoolean("onboarding_done", false)

    fun setOnboardingDone(done: Boolean) {
        prefs.edit().putBoolean("onboarding_done", done).apply()
    }

    fun loadSettings(): VmSettings {
        val langCode = prefs.getString("language", AppLanguage.VI.code) ?: AppLanguage.VI.code
        val resName = prefs.getString("resolution", VmResolution.HD_PLUS.name) ?: VmResolution.HD_PLUS.name
        return VmSettings(
            language = if (langCode == "en") AppLanguage.EN else AppLanguage.VI,
            darkMode = prefs.getBoolean("dark_mode", true),
            floatingBallOpacity = prefs.getFloat("ball_opacity", 0.85f),
            cpuCores = prefs.getInt("cpu_cores", 4),
            ramMb = prefs.getInt("ram_mb", 2048),
            antiLagSwap = prefs.getBoolean("anti_lag_swap", true),
            resolution = runCatching { VmResolution.valueOf(resName) }.getOrDefault(VmResolution.HD_PLUS),
            targetFps = prefs.getInt("target_fps", 60),
            guestRootEnabled = prefs.getBoolean("guest_root", true),
            spoofModel = prefs.getString("spoof_model", "Xiaomi 14 Pro") ?: "Xiaomi 14 Pro",
            shareWifi = prefs.getBoolean("share_wifi", true),
            shareCamera = prefs.getBoolean("share_camera", true),
            shareMic = prefs.getBoolean("share_mic", true),
            shareGps = prefs.getBoolean("share_gps", true),
            shareClipboard = prefs.getBoolean("share_clipboard", true)
        )
    }

    fun saveSettings(s: VmSettings) {
        prefs.edit()
            .putString("language", s.language.code)
            .putBoolean("dark_mode", s.darkMode)
            .putFloat("ball_opacity", s.floatingBallOpacity)
            .putInt("cpu_cores", s.cpuCores)
            .putInt("ram_mb", s.ramMb)
            .putBoolean("anti_lag_swap", s.antiLagSwap)
            .putString("resolution", s.resolution.name)
            .putInt("target_fps", s.targetFps)
            .putBoolean("guest_root", s.guestRootEnabled)
            .putString("spoof_model", s.spoofModel)
            .putBoolean("share_wifi", s.shareWifi)
            .putBoolean("share_camera", s.shareCamera)
            .putBoolean("share_mic", s.shareMic)
            .putBoolean("share_gps", s.shareGps)
            .putBoolean("share_clipboard", s.shareClipboard)
            .apply()
    }

    fun loadVms(): List<VmInstance> {
        val raw = prefs.getString("vm_list_json", "[]") ?: "[]"
        val arr = JSONArray(raw)
        val result = mutableListOf<VmInstance>()
        for (i in 0 until arr.length()) {
            val obj = arr.getJSONObject(i)
            val rootfs = obj.getString("rootfsPath")
            val rootfsFile = File(rootfs)
            if (storageManager.isValidVmRootfs(rootfsFile, allowLegacyVmRoots = true)) {
                result.add(
                    VmInstance(
                        id = obj.getString("id"),
                        name = obj.getString("name"),
                        profileTag = obj.optString("profileTag", "los16"),
                        androidVersion = obj.optString("androidVersion", "Android 9"),
                        rootfsPath = rootfs,
                        sizeMb = obj.optLong("sizeMb", 512L),
                        hasGapps = obj.optBoolean("hasGapps", false),
                        hasMagisk = obj.optBoolean("hasMagisk", true),
                        isRunning = false
                    )
                )
            }
        }
        return result
    }

    private fun saveVms(list: List<VmInstance>) {
        val arr = JSONArray()
        list.forEach { vm ->
            arr.put(JSONObject().apply {
                put("id", vm.id)
                put("name", vm.name)
                put("profileTag", vm.profileTag)
                put("androidVersion", vm.androidVersion)
                put("rootfsPath", vm.rootfsPath)
                put("sizeMb", vm.sizeMb)
                put("hasGapps", vm.hasGapps)
                put("hasMagisk", vm.hasMagisk)
            })
        }
        prefs.edit().putString("vm_list_json", arr.toString()).apply()
    }

    fun importRomFromUri(uri: Uri, onProgress: (Int) -> Unit): VmInstance {
        val id = "vm_" + UUID.randomUUID().toString().take(8)
        val rootfsDir = storageManager.getVmDirectory(id)
        val info = RomExtractor.extractFromUri(context, uri, rootfsDir, onProgress)
        val vm = VmInstance(
            id = id,
            name = info.displayName,
            profileTag = info.profileTag,
            androidVersion = info.androidVersion,
            rootfsPath = rootfsDir.absolutePath,
            sizeMb = info.sizeMb,
            hasGapps = info.hasGapps,
            hasMagisk = info.hasMagisk
        )
        val updated = loadVms() + vm
        saveVms(updated)
        return vm
    }

    fun cloneVm(source: VmInstance): VmInstance {
        require(!source.id.contains("..") && !source.id.contains('/') && !source.id.contains('\\')) {
            "Invalid VM identifier"
        }
        val newId = "vm_" + UUID.randomUUID().toString().take(8)
        val srcDir = storageManager.requireContainedVmRootfs(File(source.rootfsPath))
        val dstDir = storageManager.getVmDirectory(newId)
        val allowedRoots = storageManager.allowedVmRoots(includeLegacy = true)
        try {
            SafeFs.copyDirectoryNoFollow(
                srcDir = srcDir,
                dstDir = dstDir,
                allowedDstRoots = listOf(vmsRootDir),
                allowedSrcRoots = allowedRoots
            )
            val sizeMb = (SafeFs.calculateDirectorySizeBytesNoFollow(dstDir) / (1024L * 1024L))
                .coerceAtLeast(1L)
            val copy = source.copy(
                id = newId,
                name = "${source.name} (Copy)",
                rootfsPath = dstDir.absolutePath,
                sizeMb = sizeMb,
                isRunning = false
            )
            saveVms(loadVms() + copy)
            return copy
        } catch (t: Throwable) {
            SafeFs.deleteRecursivelyNoFollow(dstDir, allowedRoots = listOf(vmsRootDir))
            throw t
        }
    }

    fun listContainerEntries(vm: VmInstance, relPath: String): List<ContainerEntry> {
        return SafeFs.listDirectoryNoFollow(
            rootfsDir = File(vm.rootfsPath),
            relPath = relPath,
            allowedRoots = storageManager.allowedVmRoots(includeLegacy = true)
        )
    }

    fun deleteContainerEntry(vm: VmInstance, relPath: String): Boolean {
        return SafeFs.deleteContainerEntryNoFollow(
            rootfsDir = File(vm.rootfsPath),
            relPath = relPath,
            allowedRoots = storageManager.allowedVmRoots(includeLegacy = true)
        )
    }

    fun importFileIntoContainer(vm: VmInstance, relDir: String, uri: Uri): String {
        val rootfsDir = storageManager.requireContainedVmRootfs(File(vm.rootfsPath))
        val destDir = SafeFs.resolveDirectoryInsideRootfs(rootfsDir, relDir)
        val rawName = RomExtractor.resolveDisplayName(context, uri)
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .replace("..", "_")
            .trim('.')
            .ifBlank { "file_${System.currentTimeMillis()}" }
        val targetRel = if (relDir.isBlank() || relDir == ".") rawName else "${relDir.trim('/')}/$rawName"
        val destFile = SafeFs.resolvePathInsideRootfs(rootfsDir, targetRel, followFinalSymlink = false)
        require(!Files.isDirectory(destFile.toPath(), LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(destDir.toPath())) {
            "Target name is an existing directory or symlink"
        }
        val (_, staged) = copyUriToTempFile(uri)
        try {
            destDir.mkdirs()
            Files.deleteIfExists(destFile.toPath())
            staged.copyTo(destFile, overwrite = true)
            return rawName
        } finally {
            staged.delete()
        }
    }

    fun markVmGappsInstalled(vmId: String, newSizeMb: Long) {
        val updated = loadVms().map { vm ->
            if (vm.id == vmId) {
                vm.copy(hasGapps = true, sizeMb = newSizeMb)
            } else {
                vm
            }
        }
        saveVms(updated)
    }

    fun deleteVm(vm: VmInstance) {
        require(!vm.id.contains("..") && !vm.id.contains('/') && !vm.id.contains('\\')) {
            "Invalid VM identifier"
        }
        val targetDir = File(vm.rootfsPath)
        SafeFs.deleteRecursivelyNoFollow(
            target = targetDir,
            allowedRoots = storageManager.allowedVmRoots(includeLegacy = true)
        )
        saveVms(loadVms().filterNot { it.id == vm.id })
    }

    fun copyUriToTempFile(uri: Uri): Pair<String, File> {
        val name = RomExtractor.resolveDisplayName(context, uri)
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .replace("..", "_")
            .ifBlank { "file_${System.currentTimeMillis()}" }
        val tmp = File(storageManager.getStagingDirectory(), "xfer_${System.currentTimeMillis()}_$name")
        context.contentResolver.openInputStream(uri)?.use { input ->
            FileOutputStream(tmp).use { output ->
                input.copyTo(output)
            }
        }
        return name to tmp
    }

    fun queryHostResources(): HostResources {
        val am = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val memInfo = ActivityManager.MemoryInfo()
        am.getMemoryInfo(memInfo)

        val stat = StatFs(context.dataDir.path)
        val bytesToGb = 1024f * 1024f * 1024f

        val hasStorage = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Environment.isExternalStorageManager()
        } else {
            ContextCompat.checkSelfPermission(
                context,
                Manifest.permission.READ_EXTERNAL_STORAGE
            ) == PackageManager.PERMISSION_GRANTED
        }

        val hasWifi = runCatching {
            val cm = context.getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
            val net = cm.activeNetwork
            val caps = if (net != null) cm.getNetworkCapabilities(net) else null
            caps != null && (
                caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ||
                    caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
                )
        }.getOrDefault(false)

        return HostResources(
            freeRamGb = memInfo.availMem / bytesToGb,
            totalRamGb = memInfo.totalMem / bytesToGb,
            freeStorageGb = stat.availableBytes / bytesToGb,
            totalStorageGb = stat.totalBytes / bytesToGb,
            hasRoot = NativeEngine.nativeCheckRoot(),
            hasStoragePermission = hasStorage,
            hasOverlayPermission = Settings.canDrawOverlays(context),
            hasWifiConnected = hasWifi
        )
    }
}
