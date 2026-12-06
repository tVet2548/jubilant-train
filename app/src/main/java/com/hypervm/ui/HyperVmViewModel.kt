package com.hypervm.ui

import android.app.Application
import android.content.Intent
import android.net.Uri
import android.os.Environment
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.hypervm.core.NativeEngine
import com.hypervm.data.VmRepository
import com.hypervm.model.AppLanguage
import com.hypervm.model.AppRoute
import com.hypervm.model.HostResources
import com.hypervm.model.RomImportState
import com.hypervm.model.VmInstance
import com.hypervm.model.VmResolution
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

class HyperVmViewModel(application: Application) : AndroidViewModel(application) {

    private val repo = VmRepository(application)

    private val _route = MutableStateFlow(
        if (repo.isOnboardingDone()) AppRoute.DASHBOARD else AppRoute.ONBOARDING
    )
    val route: StateFlow<AppRoute> = _route.asStateFlow()

    private val _settings = MutableStateFlow(repo.loadSettings())
    val settings: StateFlow<VmSettings> = _settings.asStateFlow()

    private val _vms = MutableStateFlow(repo.loadVms())
    val vms: StateFlow<List<VmInstance>> = _vms.asStateFlow()

    private val _activeVm = MutableStateFlow<VmInstance?>(null)
    val activeVm: StateFlow<VmInstance?> = _activeVm.asStateFlow()

    private val _hostResources = MutableStateFlow(repo.queryHostResources())
    val hostResources: StateFlow<HostResources> = _hostResources.asStateFlow()

    private val _importState = MutableStateFlow(RomImportState())
    val importState: StateFlow<RomImportState> = _importState.asStateFlow()

    private val _toastMessage = MutableStateFlow<String?>(null)
    val toastMessage: StateFlow<String?> = _toastMessage.asStateFlow()

    init {
        viewModelScope.launch(Dispatchers.IO) {
            while (true) {
                refreshHostResources()
                delay(3000L)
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
            if (started) {
                _vms.value = _vms.value.map {
                    it.copy(isRunning = (it.id == vm.id))
                }
                _activeVm.value = vm.copy(isRunning = true)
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
            _activeVm.value = null
            _vms.value = _vms.value.map { it.copy(isRunning = false) }
            _route.value = AppRoute.DASHBOARD
        }
    }

    fun enterFloatingWindow() {
        val app = getApplication<Application>()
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
