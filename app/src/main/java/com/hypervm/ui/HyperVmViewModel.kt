package com.hypervm.ui

import android.app.Application
import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import android.os.Environment
import android.provider.Settings
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.hypervm.R
import com.hypervm.core.NativeEngine
import com.hypervm.data.VmRepository
import com.hypervm.model.AppLanguage
import com.hypervm.model.AppRoute
import com.hypervm.model.HostResources
import com.hypervm.model.RomImportState
import com.hypervm.model.VmInstance
import com.hypervm.model.VmSettings
import com.hypervm.service.FloatingVmService
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import java.io.File
import java.util.Locale

class HyperVmViewModel(application: Application) : AndroidViewModel(application) {

    private val repo = VmRepository(application)

    private val _route = MutableStateFlow(
        if (repo.isOnboardingDone()) AppRoute.DASHBOARD else AppRoute.ONBOARDING
    )
    val route: StateFlow<AppRoute> = _route.asStateFlow()

    private val _settings = MutableStateFlow(repo.loadSettings())
    val settings: StateFlow<VmSettings> = _settings.asStateFlow()

    private val _vms = MutableStateFlow<List<VmInstance>>(emptyList())
    val vms: StateFlow<List<VmInstance>> = _vms.asStateFlow()

    private val _activeVm = MutableStateFlow<VmInstance?>(null)
    val activeVm: StateFlow<VmInstance?> = _activeVm.asStateFlow()

    private val _hostResources = MutableStateFlow(HostResources())
    val hostResources: StateFlow<HostResources> = _hostResources.asStateFlow()

    private val _importState = MutableStateFlow(RomImportState())
    val importState: StateFlow<RomImportState> = _importState.asStateFlow()

    private val _toastMessage = MutableStateFlow<String?>(null)
    val toastMessage: StateFlow<String?> = _toastMessage.asStateFlow()

    private val _bootLogPath = MutableStateFlow("")
    val bootLogPath: StateFlow<String> = _bootLogPath.asStateFlow()

    private val _bootLogText = MutableStateFlow("")
    val bootLogText: StateFlow<String> = _bootLogText.asStateFlow()

    private val _showBootErrorBanner = MutableStateFlow(false)
    val showBootErrorBanner: StateFlow<Boolean> = _showBootErrorBanner.asStateFlow()

    private val _guestFramesReady = MutableStateFlow(false)
    val guestFramesReady: StateFlow<Boolean> = _guestFramesReady.asStateFlow()

    private val _vmUptimeSec = MutableStateFlow(0L)
    val vmUptimeSec: StateFlow<Long> = _vmUptimeSec.asStateFlow()

    private var bootStartElapsedMs: Long = 0L

    init {
        viewModelScope.launch(Dispatchers.IO) {
            runCatching { _vms.value = repo.loadVms() }
            var tick = 0
            while (true) {
                if (tick % 3 == 0) {
                    runCatching { refreshHostResources() }
                }
                if (_activeVm.value != null) {
                    val stats = NativeEngine.nativeGetStats()
                    if (stats.size >= 5) {
                        val isRunning = stats[0] == 1L
                        val frameSeq = stats[2]
                        val uptimeSec = stats[3]
                        val unexpectedExit = stats[4] == 1L
                        val wallElapsedSec = if (bootStartElapsedMs > 0L) {
                            (System.currentTimeMillis() - bootStartElapsedMs) / 1000L
                        } else {
                            uptimeSec
                        }
                        _vmUptimeSec.value = wallElapsedSec
                        _guestFramesReady.value = frameSeq > 0L && isRunning && !unexpectedExit

                        if (frameSeq > 0L && isRunning && !unexpectedExit) {
                            _showBootErrorBanner.value = false
                        } else if (unexpectedExit || (!isRunning && wallElapsedSec >= 2L) || (frameSeq == 0L && wallElapsedSec >= 45L)) {
                            _showBootErrorBanner.value = true
                        }
                    }
                } else {
                    _guestFramesReady.value = false
                    _vmUptimeSec.value = 0L
                    _showBootErrorBanner.value = false
                }
                tick++
                delay(1000L)
            }
        }
    }

    fun navigate(target: AppRoute) {
        _route.value = target
    }

    fun refreshHostResources() {
        _hostResources.value = repo.queryHostResources()
    }

    fun updateSettings(transform: (VmSettings) -> VmSettings) {
        val updated = transform(_settings.value)
        _settings.value = updated
        repo.saveSettings(updated)
        if (_activeVm.value != null) {
            NativeEngine.nativeSetRootEnabled(updated.guestRootEnabled)
        }
    }

    fun setLanguage(lang: AppLanguage) {
        updateSettings { it.copy(language = lang) }
    }

    fun toggleDarkMode() {
        updateSettings { it.copy(darkMode = !it.darkMode) }
    }

    fun completeOnboarding() {
        repo.setOnboardingDone(true)
        _route.value = AppRoute.DASHBOARD
    }

    fun importLocalRom(uri: Uri) {
        if (_importState.value.isImporting) return
        _importState.value = RomImportState(isImporting = true, progressPercent = 2)

        viewModelScope.launch(Dispatchers.IO) {
            runCatching {
                repo.importRomFromUri(uri) { pct ->
                    _importState.update { it.copy(progressPercent = pct) }
                }
            }.onSuccess { newVm ->
                _vms.value = repo.loadVms()
                _importState.value = RomImportState(
                    isImporting = false,
                    progressPercent = 100,
                    completedVmId = newVm.id
                )
            }.onFailure { err ->
                _importState.value = RomImportState(
                    isImporting = false,
                    progressPercent = 0,
                    errorMessage = err.message ?: "Import failed"
                )
            }
        }
    }

    fun resetImportBanner() {
        _importState.value = RomImportState()
    }

    fun startVm(vm: VmInstance) {
        val app = getApplication<Application>()
        val cfg = _settings.value
        val nativeDir = app.applicationInfo.nativeLibraryDir

        viewModelScope.launch(Dispatchers.IO) {
            _showBootErrorBanner.value = false
            bootStartElapsedMs = System.currentTimeMillis()
            runCatching {
                com.hypervm.core.RomExtractor.ensureRootfsUnpacked(File(vm.rootfsPath))
            }
            val started = NativeEngine.nativeStartVm(
                vm.id,
                vm.rootfsPath,
                nativeDir,
                cfg.cpuCores,
                cfg.ramMb,
                cfg.antiLagSwap,
                cfg.resolution.width,
                cfg.resolution.height,
                cfg.targetFps,
                cfg.guestRootEnabled,
                cfg.spoofModel,
                cfg.shareCamera,
                cfg.shareMic,
                cfg.shareGps,
                cfg.shareClipboard
            )
            _bootLogPath.value = NativeEngine.nativeGetBootLogPath()
            if (started) {
                _vms.value = _vms.value.map {
                    it.copy(isRunning = (it.id == vm.id))
                }
                _activeVm.value = vm.copy(isRunning = true)
                _route.value = AppRoute.VM_RUNNER
            } else {
                _activeVm.value = vm.copy(isRunning = false)
                _showBootErrorBanner.value = true
                _bootLogText.value = NativeEngine.nativeReadBootLog()
                _route.value = AppRoute.VM_RUNNER
            }
        }
    }

    fun stopActiveVm() {
        val app = getApplication<Application>()
        app.startService(Intent(app, FloatingVmService::class.java).apply {
            action = FloatingVmService.ACTION_HIDE_ALL
        })
        viewModelScope.launch(Dispatchers.IO) {
            NativeEngine.nativeStopVm()
            bootStartElapsedMs = 0L
            _showBootErrorBanner.value = false
            _activeVm.value = null
            _vms.value = _vms.value.map { it.copy(isRunning = false) }
            _route.value = AppRoute.DASHBOARD
        }
    }

    fun refreshBootLog() {
        viewModelScope.launch(Dispatchers.IO) {
            val path = NativeEngine.nativeGetBootLogPath()
            _bootLogPath.value = path
            var text = NativeEngine.nativeReadBootLog()
            if (text.isBlank() && path.isNotBlank()) {
                val f = File(path)
                if (f.exists() && f.canRead()) {
                    text = runCatching { f.readText() }.getOrDefault("")
                }
            }
            _bootLogText.value = text
        }
    }

    fun exportAndShareBootLog(context: android.content.Context, onPrepared: (Intent) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            val vmId = _activeVm.value?.id ?: "unknown"
            val nativePath = NativeEngine.nativeGetBootLogPath()
            val content = NativeEngine.nativeReadBootLog().ifBlank {
                if (nativePath.isNotBlank()) runCatching { File(nativePath).readText() }.getOrDefault("")
                else ""
            }.ifBlank { "No boot log recorded yet for $vmId." }

            val cacheLogsDir = File(context.cacheDir, "logs").apply { mkdirs() }
            val exportFile = File(cacheLogsDir, "boot_${vmId}_latest.log")
            exportFile.writeText(content)

            val uri = androidx.core.content.FileProvider.getUriForFile(
                context,
                "${context.packageName}.fileprovider",
                exportFile
            )
            val shareIntent = Intent(Intent.ACTION_SEND).apply {
                type = "text/plain"
                putExtra(Intent.EXTRA_SUBJECT, "HyperVM Boot Log ($vmId)")
                putExtra(Intent.EXTRA_TEXT, content.takeLast(8000))
                putExtra(Intent.EXTRA_STREAM, uri)
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }
            onPrepared(Intent.createChooser(shareIntent, "HyperVM Boot Log"))
        }
    }

    fun enterFloatingWindow() {
        val app = getApplication<Application>()
        if (!Settings.canDrawOverlays(app)) {
            val locale = Locale(_settings.value.language.code)
            val cfg = Configuration(app.resources.configuration).apply { setLocale(locale) }
            val localizedRes = app.createConfigurationContext(cfg).resources
            _toastMessage.value = localizedRes.getString(R.string.msg_overlay_required)
            return
        }
        val intent = Intent(app, FloatingVmService::class.java).apply {
            action = FloatingVmService.ACTION_SHOW_MINI_WINDOW
            putExtra(FloatingVmService.EXTRA_OPACITY, _settings.value.floatingBallOpacity)
        }
        app.startForegroundService(intent)
        _route.value = AppRoute.DASHBOARD
    }

    fun cloneVm(vm: VmInstance, onDone: (String) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            repo.cloneVm(vm)
            _vms.value = repo.loadVms()
            onDone(vm.name)
        }
    }

    fun deleteVm(vm: VmInstance, onDone: (String) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            if (_activeVm.value?.id == vm.id) {
                NativeEngine.nativeStopVm()
                _activeVm.value = null
            }
            repo.deleteVm(vm)
            _vms.value = repo.loadVms()
            onDone(vm.name)
        }
    }

    fun captureScreenshot(onSaved: (String) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            val picDir = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_PICTURES)
                ?: getApplication<Application>().filesDir
            val outDir = File(picDir, "HyperVM").apply { mkdirs() }
            val outFile = File(outDir, "HyperVM_${System.currentTimeMillis()}.ppm")
            if (NativeEngine.nativeCaptureScreenshot(outFile.absolutePath)) {
                onSaved(outFile.absolutePath)
            }
        }
    }

    fun pushFileOrInstallApk(uri: Uri, onResult: (String, Boolean) -> Unit) {
        viewModelScope.launch(Dispatchers.IO) {
            val (name, tempFile) = repo.copyUriToTempFile(uri)
            try {
                if (name.lowercase().endsWith(".apk")) {
                    NativeEngine.nativeInstallApk(tempFile.absolutePath)
                    onResult(name, true)
                } else {
                    NativeEngine.nativePushFile(
                        tempFile.absolutePath,
                        "storage/emulated/0/Download/$name"
                    )
                    onResult(name, false)
                }
            } finally {
                tempFile.delete()
            }
        }
    }

    fun showToast(msg: String) {
        _toastMessage.value = msg
    }

    fun clearToast() {
        _toastMessage.value = null
    }
}
