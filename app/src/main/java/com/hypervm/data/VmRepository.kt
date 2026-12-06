package com.hypervm.data

import android.Manifest
import android.app.ActivityManager
import android.content.Context
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.os.StatFs
import android.provider.Settings
import androidx.core.content.ContextCompat
import com.hypervm.core.NativeEngine
import com.hypervm.core.RomExtractor
import com.hypervm.model.AppLanguage
import com.hypervm.model.HostResources
import com.hypervm.model.VmInstance
import com.hypervm.model.VmResolution
import com.hypervm.model.VmSettings
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.util.UUID

class VmRepository(private val context: Context) {

    private val prefs = context.getSharedPreferences("hypervm_prefs", Context.MODE_PRIVATE)
    private val vmsRootDir = File(context.filesDir, "vms").apply { mkdirs() }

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
            if (File(rootfs).exists()) {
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
        val rootfsDir = File(vmsRootDir, id)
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
        val newId = "vm_" + UUID.randomUUID().toString().take(8)
        val dstDir = File(vmsRootDir, newId)
        File(source.rootfsPath).copyRecursively(dstDir, overwrite = true)
        val copy = source.copy(
            id = newId,
            name = "${source.name} (Copy)",
            rootfsPath = dstDir.absolutePath,
            isRunning = false
        )
        saveVms(loadVms() + copy)
        return copy
    }

    fun deleteVm(vm: VmInstance) {
        File(vm.rootfsPath).deleteRecursively()
        saveVms(loadVms().filterNot { it.id == vm.id })
    }

    fun copyUriToTempFile(uri: Uri): Pair<String, File> {
        val name = RomExtractor.resolveDisplayName(context, uri)
        val tmp = File(context.cacheDir, "xfer_${System.currentTimeMillis()}_$name")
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

        val stat = StatFs(Environment.getDataDirectory().path)
        val bytesToGb = 1024f * 1024f * 1024f

        val hasStorage = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Environment.isExternalStorageManager()
        } else {
            ContextCompat.checkSelfPermission(
                context,
                Manifest.permission.READ_EXTERNAL_STORAGE
            ) == PackageManager.PERMISSION_GRANTED
        }

        return HostResources(
            freeRamGb = memInfo.availMem / bytesToGb,
            totalRamGb = memInfo.totalMem / bytesToGb,
            freeStorageGb = stat.availableBytes / bytesToGb,
            totalStorageGb = stat.totalBytes / bytesToGb,
            hasRoot = NativeEngine.nativeCheckRoot(),
            hasStoragePermission = hasStorage,
            hasOverlayPermission = Settings.canDrawOverlays(context)
        )
    }
}
